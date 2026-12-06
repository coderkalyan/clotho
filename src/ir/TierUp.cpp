// A recompile of the design's thunk entries and dispatchers within a run
// (docs/design/TIERING.md, "Swapping code").

#include "ir/TierUp.h"

#include <chrono>
#include <cstdlib>
#include <map>
#include <mutex>
#include <unordered_map>

#include <llvm/Bitcode/BitcodeReader.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Support/Format.h>
#include <llvm/Support/SmallVectorMemoryBuffer.h>
#include <llvm/Support/ThreadPool.h>
#include <llvm/Support/Threading.h>
#include <llvm/Support/raw_ostream.h>

#include "ir/Timing.h"

namespace clotho::ir {

TierUp::TierUp(llvm::orc::LLJIT&                  jit,
               llvm::orc::JITTargetMachineBuilder target,
               const feedback::Map&               map,
               const SimulationConfig&            config)
  : jit_(jit)
  , target_(std::move(target))
  , map_(map)
  , after_(*config.tier_up_after)
  , stress_(config.tier_up_stress)
  , stats_(stat_on(config.stats, Stat::TierUp))
  , jobs_(config.compile_jobs)
  , spec_apply_(std::getenv("CLOTHO_SPEC_APPLY") != nullptr) {}

std::unique_ptr<TierUp> TierUp::create(llvm::orc::LLJIT&                  jit,
                                       llvm::orc::JITTargetMachineBuilder target,
                                       std::vector<ModuleBitcode>         bitcode,
                                       std::vector<SwapEntry>             entries,
                                       const feedback::Map&               map,
                                       const SimulationConfig&            config) {
    std::unique_ptr<TierUp> t(new TierUp(jit, std::move(target), map, config));
    t->bitcode_       = std::move(bitcode);
    t->entries_       = std::move(entries);
    const auto lookup = [&](const std::string& name) -> void* {
        auto addr = jit.lookup(name);
        if (!addr) {
            llvm::errs() << "tier-up: '" << name << "': " << llvm::toString(addr.takeError()) << "\n";
            return nullptr;
        }
        return addr->toPtr<void*>();
    };
    struct WakeTable {
        Slot*    slots;
        uint64_t count;
    };
    const auto* const wake = static_cast<const WakeTable*>(lookup(kSwapWakeSymbol));
    if (wake == nullptr) {
        return nullptr;
    }
    t->slots_   = wake->slots;
    t->n_slots_ = wake->count;
    for (const SwapEntry& e : t->entries_) {
        void* const addr = lookup(e.symbol);
        if (addr == nullptr) {
            return nullptr;
        }
        t->old_.push_back(addr);
    }
    for (const feedback::Owner& owner : map.owners) {
        const auto* const counts = static_cast<const uint64_t*>(lookup(owner.symbol));
        if (counts == nullptr) {
            return nullptr;
        }
        t->counters_.push_back(counts);
    }
    return t;
}

TierUp::~TierUp() {
    // A compile the run no longer needs: the modules not yet started are skipped.
    cancel_.store(true, std::memory_order_relaxed);
    if (const char* const ctl = std::getenv("CLOTHO_PERF_CTL"); ctl != nullptr && state_ == State::Installed) {
        if (std::FILE* const f = std::fopen(ctl, "w")) {
            std::fputs("disable\n", f);
            std::fclose(f);
        }
    }
    if (thread_.joinable()) {
        thread_.join();
    }
    if (stats_ && stress_ && state_ == State::Installed) {
        llvm::errs() << "tier-up: " << alternations_ << " alternations\n";
    }
    if (stats_ && state_ == State::Installed) {
        const double   ms    = std::chrono::duration<double, std::milli>(last_t_ - install_t_).count();
        const uint64_t steps = steps_ - install_steps_;
        llvm::errs() << "tier-up: after install " << steps << " steps in " << llvm::format("%.1f", ms) << " ms, "
                     << llvm::format("%.1f", steps != 0 ? ms * 1e6 / static_cast<double>(steps) : 0.0)
                     << " ns/step\n";
    }
}

void TierUp::step(void* self) {
    TierUp& t = *static_cast<TierUp*>(self);
    ++t.steps_;
    switch (t.state_) {
        case State::Installed:
            t.last_t_ = std::chrono::steady_clock::now();
            break;
        default:
            break;
    }
    switch (t.state_) {
        case State::Waiting:
            if (t.steps_ >= t.after_) {
                t.start();
            }
            break;
        case State::Compiling:
            if (t.done_.load(std::memory_order_acquire)) {
                t.thread_.join();
                t.install();
            }
            break;
        case State::Installed:
            if (t.stress_) {
                t.alternate();
            }
            break;
        case State::Off:
            break;
    }
}

void TierUp::start() {
    // The counters as the run left them: the sim thread writes them, so the
    // compile reads this copy.
    profile_ = feedback::read_profile(map_, counters_);
    // CLOTHO_SPEC_SYNC (proof of concept): compile here and install at this
    // boundary, so both arms of an A/B swap at the same step.
    if (stress_ || std::getenv("CLOTHO_SPEC_SYNC") != nullptr) {
        compile();
        install();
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
    const feedback::Weights  weights = feedback::weights_of(map_, profile_);
    std::vector<std::string> counters;
    for (const feedback::Owner& owner : map_.owners) {
        counters.push_back(owner.symbol);
    }
    // Process-global options, so no other compile may overlap this one: the design
    // finished compiling before the run started, and a recompile runs alone.
    // Proof of concept: CLOTHO_SPEC_BASELINE recompiles with the baseline pipeline
    // and code generation in place of LLVM O3 mode's.
    const bool                         o3     = std::getenv("CLOTHO_SPEC_BASELINE") == nullptr;
    llvm::orc::JITTargetMachineBuilder target = target_;
    target.setCodeGenOptLevel(o3 ? llvm::CodeGenOptLevel::Aggressive : llvm::CodeGenOptLevel::None);
    if (!select_codegen(o3, !weights.bodies.empty())) {
        error_ = "this LLVM cannot generate code as LLVM O3 mode does";
        return;
    }
    auto jd = jit_.createJITDylib("clotho.swap");
    if (!jd) {
        error_ = llvm::toString(jd.takeError());
        return;
    }
    // Whatever the copies do not define is the first compilation's, hidden symbols
    // included: a unit's exported globals are hidden (Backend::run).
    jd->addToLinkOrder(jit_.getMainJITDylib(), llvm::orc::JITDylibLookupFlags::MatchAllSymbols);

    std::map<std::string, std::vector<std::string>> by_module;
    for (const SwapEntry& e : entries_) {
        by_module[e.module].push_back(e.symbol);
    }
    // One unit per task, as the first compilation does: a context and a target
    // machine each, and ORC links concurrently.
    std::mutex  error_mu;
    const auto  fail = [&](std::string message) {
        const std::lock_guard<std::mutex> lock(error_mu);
        if (error_.empty()) {
            error_ = std::move(message);
        }
    };
    const auto compile_unit = [&](const ModuleBitcode& unit, const std::vector<std::string>& entries) {
        if (cancel_.load(std::memory_order_relaxed)) {
            return;
        }
        auto tm = target.createTargetMachine();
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
        make_swap_copy(m, entries, counters);
        // After the copy drops what the entries do not reach, so the count is of
        // the code that swaps.
        if (spec_apply_) {
            SpecStats s;
            apply_speculation(m, s);
            const std::lock_guard<std::mutex> lock(error_mu);
            spec_.loads += s.loads;
            spec_.conflicts += s.conflicts;
            spec_.pairs += s.pairs;
            spec_.pairs_skipped += s.pairs_skipped;
        }
        if (!optimize_module(m, o3)) {
            fail("'" + unit.name + "': optimize failed");
            return;
        }
        if (llvm::verifyModule(m, &llvm::errs())) {
            fail("'" + unit.name + "': fails verification");
            return;
        }
        // Proof of concept: write the optimized copy of the units whose name holds
        // CLOTHO_SPEC_DUMP_UNIT into the directory CLOTHO_SPEC_DUMP.
        if (const char* dir = std::getenv("CLOTHO_SPEC_DUMP"), *want = std::getenv("CLOTHO_SPEC_DUMP_UNIT");
            dir != nullptr && want != nullptr && unit.name.find(want) != std::string::npos) {
            std::error_code      ec;
            llvm::raw_fd_ostream os(std::string(dir) + "/" + unit.name + (spec_apply_ ? ".B.ll" : ".A.ll"), ec);
            if (!ec) {
                m.print(os, nullptr);
            }
        }
        auto object = generate_object(m, **tm);
        if (!object) {
            fail("'" + unit.name + "': " + llvm::toString(object.takeError()));
            return;
        }
        if (auto err = jit_.addObjectFile(*jd,
                                          std::make_unique<llvm::SmallVectorMemoryBuffer>(
                                            std::move(*object), unit.name + ".swap", /*RequiresNullTerminator=*/false))) {
            fail("'" + unit.name + "': " + llvm::toString(std::move(err)));
        }
    };
    {
        llvm::DefaultThreadPool pool(llvm::hardware_concurrency(jobs_));
        for (const ModuleBitcode& unit : bitcode_) {
            if (const auto it = by_module.find(unit.name); it != by_module.end()) {
                pool.async([&, it] { compile_unit(unit, it->second); });
            }
        }
        pool.wait();
    }
    if (!error_.empty() || cancel_.load(std::memory_order_relaxed)) {
        return;
    }
    new_.reserve(entries_.size());
    for (const SwapEntry& e : entries_) {
        auto addr = jit_.lookup(*jd, e.symbol);
        if (!addr) {
            error_ = "'" + e.symbol + "': " + llvm::toString(addr.takeError());
            return;
        }
        new_.push_back(addr->toPtr<void*>());
    }
    compile_ms_ = ms_since(t0);
}

void TierUp::install() {
    if (!error_.empty()) {
        // A bug, not a reason to stop: the first compilation runs on.
        llvm::errs() << "tier-up: " << error_ << "\n";
        state_ = State::Off;
        return;
    }
    std::unordered_map<void*, size_t> index_of;
    for (size_t e = 0; e < old_.size(); ++e) {
        index_of.emplace(old_[e], e);
    }
    for (uint64_t s = 0; s < n_slots_; ++s) {
        const auto it = index_of.find(slots_[s].entry);
        if (it != index_of.end()) {
            swapped_.emplace_back(&slots_[s], it->second);
            slots_[s].entry = new_[it->second];
        }
    }
    on_new_ = true;
    state_  = State::Installed;
    install_t_     = std::chrono::steady_clock::now();
    last_t_        = install_t_;
    install_steps_ = steps_;
    // Proof of concept: `perf stat|record -D -1 --control fifo:<CLOTHO_PERF_CTL>`
    // counts from the install on.
    if (const char* const ctl = std::getenv("CLOTHO_PERF_CTL"); ctl != nullptr) {
        if (std::FILE* const f = std::fopen(ctl, "w")) {
            std::fputs("enable\n", f);
            std::fclose(f);
        }
    }
    if (stats_) {
        llvm::errs() << "tier-up: " << entries_.size() << " entries compiled in " << llvm::format("%.1f", compile_ms_)
                     << " ms, installed after step " << steps_ << " in " << swapped_.size() << " slots\n";
        if (spec_apply_) {
            llvm::errs() << "tier-up: speculation replaced " << spec_.loads << " loads (" << spec_.conflicts
                         << " conflicts), " << spec_.pairs << " store pairs (" << spec_.pairs_skipped << " skipped)\n";
        }
    }
}

void TierUp::alternate() {
    on_new_ = !on_new_;
    for (const auto& [slot, e] : swapped_) {
        slot->entry = on_new_ ? new_[e] : old_[e];
    }
    ++alternations_;
}

} // namespace clotho::ir
