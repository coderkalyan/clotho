// A recompile of the whole design within a run (docs/design/TIERING.md, "Swapping
// code").

#include "ir/TierUp.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <map>
#include <mutex>

#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/ExecutionEngine/Orc/Core.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/ErrorHandling.h>
#include <llvm/Support/Format.h>
#include <llvm/Support/Process.h>
#include <llvm/Support/SmallVectorMemoryBuffer.h>
#include <llvm/Support/ThreadPool.h>
#include <llvm/Support/Threading.h>
#include <llvm/Support/raw_ostream.h>

#include "ir/Timing.h"

namespace clotho::ir {

namespace {

// Every function a module of the recompile defines for others, by symbol: the ones
// a function of the first compilation of the same name is patched to.
std::vector<std::string> defined_functions(const llvm::Module& m) {
    std::vector<std::string> names;
    for (const llvm::Function& f : m) {
        if (!f.isDeclaration() && !f.hasLocalLinkage() && !f.hasAvailableExternallyLinkage()) {
            names.push_back(f.getName().str());
        }
    }
    return names;
}

} // namespace

TierUp::TierUp(llvm::orc::LLJIT&                  jit,
               llvm::orc::JITTargetMachineBuilder target,
               RecompileInputs                    inputs,
               const feedback::Map&               map,
               const SimulationConfig&            config)
  : jit_(jit)
  , target_(std::move(target))
  , inputs_(std::move(inputs))
  , map_(map)
  , after_(*config.tier_up_after)
  , stress_(config.tier_up_stress)
  , stats_(stat_on(config.stats, Stat::TierUp))
  , jobs_(config.compile_jobs)
  , o3_(config.o3) {}

std::unique_ptr<TierUp> TierUp::create(llvm::orc::LLJIT&                  jit,
                                       llvm::orc::JITTargetMachineBuilder target,
                                       RecompileInputs                    inputs,
                                       const feedback::Map&               map,
                                       const SimulationConfig&            config) {
    // A swap writes an x86-64 `jmp rel32` over each function's entry in memory the
    // JIT mapped itself (JITLink's in-process mapper, ELF).
    const llvm::Triple& triple = jit.getTargetTriple();
    if (triple.getArch() != llvm::Triple::x86_64 || !triple.isOSBinFormatELF()) {
        llvm::errs() << "--tier-up: swapping code needs an x86-64 ELF host, not " << triple.str() << "\n";
        return nullptr;
    }
    std::unique_ptr<TierUp> t(new TierUp(jit, std::move(target), std::move(inputs), map, config));
    for (const feedback::Owner& owner : map.owners) {
        auto addr = jit.lookup(owner.symbol);
        if (!addr) {
            llvm::errs() << "tier-up: '" << owner.symbol << "': " << llvm::toString(addr.takeError()) << "\n";
            return nullptr;
        }
        t->counters_.push_back(addr->toPtr<const uint64_t*>());
    }
    return t;
}

TierUp::~TierUp() {
    cancel_.store(true, std::memory_order_relaxed);
    if (thread_.joinable()) {
        thread_.join();
    }
    if (stats_ && stress_ && state_ == State::Installed) {
        llvm::errs() << "tier-up: " << alternations_ << " alternations\n";
    }
}

int32_t TierUp::step(void* self) {
    TierUp& t = *static_cast<TierUp*>(self);
    ++t.steps_;
    switch (t.state_) {
        case State::Waiting:
            if (t.steps_ < t.after_) {
                return 0;
            }
            t.start();
            if (!t.stress_ && std::getenv("CLOTHO_TIER_SYNC") == nullptr) {
                return 0;
            }
            break; // compiled on the spot: install below
        case State::Compiling:
            if (!t.done_.load(std::memory_order_acquire)) {
                return 0;
            }
            t.thread_.join();
            break;
        case State::Installed:
            // Under stress the compilations alternate at boundaries 1, 2, 4, 8, ...
            // steps apart: early boundaries densely, and some at every scale of a
            // long run, while a swap (every function patched) stays rare.
            if (!t.stress_ || t.steps_ < t.next_alternation_) {
                return 0;
            }
            t.next_alternation_ = t.steps_ + (uint64_t{ 1 } << std::min<uint64_t>(t.alternations_, 63));
            t.set_patched(!t.patched_);
            ++t.alternations_;
            return 1;
        case State::Off:
            return 0;
    }
    if (!t.error_.empty()) {
        // A bug, not a reason to stop: the first compilation runs on.
        llvm::errs() << "tier-up: " << t.error_ << "\n";
        t.state_ = State::Off;
        return 0;
    }
    t.set_patched(true);
    t.state_            = State::Installed;
    t.next_alternation_ = t.steps_ + 1;
    if (t.stats_) {
        llvm::errs() << "tier-up: " << t.functions_ << " functions recompiled in "
                     << llvm::format("%.1f", t.compile_ms_) << " ms, " << t.patches_.size() << " patched after step "
                     << t.steps_ << ", " << t.coro_kept_ << " coroutine parts kept\n";
    }
    return 1;
}

void TierUp::start() {
    // The counters as the run left them: the sim thread writes them, so the
    // compile reads this copy.
    profile_ = feedback::read_profile(map_, counters_);
    if (stress_ || std::getenv("CLOTHO_TIER_SYNC") != nullptr) {
        compile();
        return;
    }
    state_  = State::Compiling;
    thread_ = std::thread([this] {
        compile();
        done_.store(true, std::memory_order_release);
    });
}

void TierUp::compile() {
    const auto               t0      = std::chrono::steady_clock::now();
    const feedback::Weights  weights =
      std::getenv("CLOTHO_TIER_NOWEIGHTS") != nullptr ? feedback::Weights{} : feedback::weights_of(map_, profile_);
    std::vector<std::string> counters;
    for (const feedback::Owner& owner : map_.owners) {
        counters.push_back(owner.symbol);
    }
    // The run's pipeline, laid out by the profile: its weights and ext-TSP block
    // placement. Process-global options, so no other compile may overlap this one:
    // the design finished compiling before the run started, and a recompile runs
    // alone.
    if (!select_codegen(o3_, !weights.bodies.empty())) {
        error_ = "this LLVM lacks a code generation option the recompile sets";
        return;
    }
    auto jd = jit_.createJITDylib("clotho.recompile");
    if (!jd) {
        error_ = llvm::toString(jd.takeError());
        return;
    }
    // What the copies do not define -- every global, the runtime -- is the first
    // compilation's, hidden symbols included (Backend::run exports them hidden).
    jd->addToLinkOrder(jit_.getMainJITDylib(), llvm::orc::JITDylibLookupFlags::MatchAllSymbols);

    // One module per task, as the first compilation does: a context and a target
    // machine each, and ORC links concurrently.
    const size_t                          n = inputs_.bitcode.size();
    std::vector<std::vector<std::string>> names(n);
    std::vector<CoroFrames>               frames(n);
    std::mutex                            error_mu;
    const auto                            fail = [&](std::string message) {
        const std::lock_guard<std::mutex> lock(error_mu);
        if (error_.empty()) {
            error_ = std::move(message);
        }
    };
    const auto compile_module = [&](size_t i) {
        if (cancel_.load(std::memory_order_relaxed)) {
            return;
        }
        const ModuleBitcode& unit = inputs_.bitcode[i];
        auto                 tm   = target_.createTargetMachine();
        if (!tm) {
            fail(llvm::toString(tm.takeError()));
            return;
        }
        llvm::LLVMContext           ctx;
        const llvm::MemoryBufferRef buf(llvm::StringRef(unit.bytes.data(), unit.bytes.size()), unit.name);
        auto                        parsed = llvm::parseBitcodeFile(buf, ctx);
        if (!parsed) {
            fail("'" + unit.name + "': " + llvm::toString(parsed.takeError()));
            return;
        }
        llvm::Module& m = **parsed;
        apply_profile(m, weights);
        make_whole_copy(m, counters);
        if (!optimize_module(m, o3_, &frames[i])) {
            fail("'" + unit.name + "': optimize failed");
            return;
        }
        if (llvm::verifyModule(m, &llvm::errs())) {
            fail("'" + unit.name + "': fails verification");
            return;
        }
        if (const char* dump = std::getenv("CLOTHO_DUMP_COPY")) {
            std::error_code      ec;
            llvm::raw_fd_ostream os(std::string(dump) + "/" + unit.name + ".ll", ec);
            m.print(os, nullptr);
        }
        names[i]    = defined_functions(m);
        auto object = generate_object(m, **tm);
        if (!object) {
            fail("'" + unit.name + "': " + llvm::toString(object.takeError()));
            return;
        }
        if (const char* dump = std::getenv("CLOTHO_DUMP_COPY")) {
            std::error_code      ec;
            llvm::raw_fd_ostream os(std::string(dump) + "/" + unit.name + ".o", ec);
            os.write(object->data(), object->size());
        }
        if (auto err =
              jit_.addObjectFile(*jd,
                                 std::make_unique<llvm::SmallVectorMemoryBuffer>(
                                   std::move(*object), unit.name + ".recompile", /*RequiresNullTerminator=*/false))) {
            fail("'" + unit.name + "': " + llvm::toString(std::move(err)));
        }
    };
    {
        llvm::DefaultThreadPool pool(llvm::hardware_concurrency(jobs_));
        for (size_t i = 0; i < n; ++i) {
            pool.async([&, i] { compile_module(i); });
        }
        pool.wait();
    }
    if (!error_.empty() || cancel_.load(std::memory_order_relaxed)) {
        return;
    }

    // Pair each function of the first compilation with its copy. A coroutine part
    // is paired only where both compilations' frames are known to agree, since
    // live frames the first compilation made go on in the copy; otherwise those
    // frames finish in the first compilation's code, and new ones (made by the
    // copy's ramp) run in the copy's.
    llvm::orc::ExecutionSession& es = jit_.getExecutionSession();
    llvm::orc::SymbolLookupSet   wanted;
    std::vector<std::string>     order;
    for (size_t i = 0; i < n; ++i) {
        for (const std::string& name : names[i]) {
            if (const auto it = frames[i].parts.find(name); it != frames[i].parts.end()) {
                const auto old_it = inputs_.frames[i].parts.find(name);
                if (it->second == 0 || old_it == inputs_.frames[i].parts.end() || old_it->second != it->second) {
                    ++coro_kept_;
                    continue;
                }
            }
            wanted.add(jit_.mangleAndIntern(name), llvm::orc::SymbolLookupFlags::WeaklyReferencedSymbol);
            order.push_back(name);
        }
        functions_ += names[i].size();
    }
    const auto lookup = [&](llvm::orc::JITDylib& in) {
        return es.lookup(llvm::orc::makeJITDylibSearchOrder(&in, llvm::orc::JITDylibLookupFlags::MatchAllSymbols),
                         wanted);
    };
    auto old_syms = lookup(jit_.getMainJITDylib());
    if (!old_syms) {
        error_ = llvm::toString(old_syms.takeError());
        return;
    }
    auto new_syms = lookup(*jd);
    if (!new_syms) {
        error_ = llvm::toString(new_syms.takeError());
        return;
    }
    for (const std::string& name : order) {
        const auto key    = jit_.mangleAndIntern(name);
        const auto old_it = old_syms->find(key);
        const auto new_it = new_syms->find(key);
        if (old_it == old_syms->end() || new_it == new_syms->end()) {
            continue;
        }
        auto* const    from  = old_it->second.getAddress().toPtr<uint8_t*>();
        const uint64_t to    = new_it->second.getAddress().getValue();
        const int64_t  delta = static_cast<int64_t>(to) - static_cast<int64_t>(reinterpret_cast<uintptr_t>(from) + 5);
        // A function starts 16-aligned, so its slot has room for the jump even when
        // the body is shorter; both compilations live in one reservation, so rel32
        // reaches.
        if (reinterpret_cast<uintptr_t>(from) % 16 != 0 || delta < INT32_MIN || delta > INT32_MAX) {
            error_ = "cannot patch '" + name + "' to jump to its copy";
            return;
        }
        Patch p;
        p.at           = from;
        p.jump[0]      = 0xE9;
        const auto rel = static_cast<int32_t>(delta);
        std::memcpy(&p.jump[1], &rel, sizeof(rel));
        std::memcpy(p.original.data(), from, p.original.size());
        patches_.push_back(p);
    }
    // In address order, so each code page is made writable once.
    std::ranges::sort(patches_, {}, &Patch::at);
    if (std::getenv("CLOTHO_TIER_RANGES") != nullptr && !patches_.empty()) {
        uintptr_t lo = UINTPTR_MAX, hi = 0;
        for (const Patch& p : patches_) {
            int32_t rel;
            std::memcpy(&rel, &p.jump[1], sizeof(rel));
            const uintptr_t to = reinterpret_cast<uintptr_t>(p.at) + 5 + rel;
            lo                 = std::min(lo, to);
            hi                 = std::max(hi, to);
        }
        fprintf(stderr,
                "RANGES old %lx %lx new %lx %lx\n",
                (unsigned long)reinterpret_cast<uintptr_t>(patches_.front().at),
                (unsigned long)reinterpret_cast<uintptr_t>(patches_.back().at),
                (unsigned long)lo,
                (unsigned long)hi);
    }
    compile_ms_ = ms_since(t0);
}

void TierUp::set_patched(bool on) {
    // The pages of the first compilation's code are read-execute; each is made
    // writable for the moment it is patched. No function of the design runs: the
    // sim thread is here, at a time-step boundary.
    const auto page    = static_cast<uintptr_t>(llvm::sys::Process::getPageSizeEstimate());
    const auto protect = [&](uintptr_t at, unsigned flags) {
        llvm::sys::MemoryBlock block(reinterpret_cast<void*>(at), page);
        if (const std::error_code ec = llvm::sys::Memory::protectMappedMemory(block, flags)) {
            llvm::report_fatal_error(llvm::Twine("tier-up: cannot change code protection: ") + ec.message());
        }
    };
    constexpr unsigned rx   = llvm::sys::Memory::MF_READ | llvm::sys::Memory::MF_EXEC;
    constexpr unsigned rwx  = rx | llvm::sys::Memory::MF_WRITE;
    uintptr_t          open = 0; // the page now writable, or 0
    for (const Patch& p : patches_) {
        const auto first = reinterpret_cast<uintptr_t>(p.at) & ~(page - 1);
        const auto last  = (reinterpret_cast<uintptr_t>(p.at) + p.jump.size() - 1) & ~(page - 1);
        if (first != open) {
            if (open != 0) {
                protect(open, rx);
            }
            protect(first, rwx);
            open = first;
        }
        if (last != first) {
            protect(last, rwx);
        }
        std::memcpy(p.at, on ? p.jump.data() : p.original.data(), p.jump.size());
        if (last != first) {
            protect(last, rx);
        }
        llvm::sys::Memory::InvalidateInstructionCache(p.at, p.jump.size());
    }
    if (open != 0) {
        protect(open, rx);
    }
    patched_ = on;
}

} // namespace clotho::ir
