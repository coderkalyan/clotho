// A recompile of the design's thunk entries and dispatchers within a run
// (docs/design/TIERING.md, "Swapping code").

#include "ir/TierUp.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string_view>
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
               const SimulationConfig&            config,
               const stability::Layout&           layout)
  : jit_(jit)
  , target_(std::move(target))
  , map_(map)
  , after_(*config.tier_up_after)
  , stress_(config.tier_up_stress)
  , stats_(stat_on(config.stats, Stat::TierUp))
  , jobs_(config.compile_jobs)
  , spec_apply_(std::getenv("CLOTHO_SPEC_APPLY") != nullptr)
  , spec_layout_(layout) {}

std::unique_ptr<TierUp> TierUp::create(llvm::orc::LLJIT&                  jit,
                                       llvm::orc::JITTargetMachineBuilder target,
                                       std::vector<ModuleBitcode>         bitcode,
                                       std::vector<SwapEntry>             entries,
                                       const feedback::Map&               map,
                                       const SimulationConfig&            config,
                                       spec::Design                       spec,
                                       const stability::Layout&           layout) {
    std::unique_ptr<TierUp> t(new TierUp(jit, std::move(target), map, config, layout));
    t->bitcode_       = std::move(bitcode);
    t->entries_       = std::move(entries);
    t->spec_design_   = std::move(spec);
    if (t->spec_design_.on) {
        spec::set_fire_handler(&TierUp::on_fire, t.get());
        spec::set_watch_handler(&TierUp::on_watch, t.get());
        t->spec_watched_.assign(t->spec_design_.sites.size(), 0);
    }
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
    if (spec_design_.on) {
        spec::set_fire_handler(nullptr, nullptr);
        spec::set_watch_handler(nullptr, nullptr);
        // Watch mode: the slots some compare saw change, as CLOTHO_SPEC_EXCLUDE reads them.
        if (spec_plan_.watch) {
            // Each slot with the first step a compare saw it differ.
            std::map<std::string, uint64_t> keys;
            for (uint32_t s = 0; s < spec_watched_.size(); ++s) {
                if (spec_watched_[s] != 0) {
                    for (const uint32_t r : spec_plan_.rows.at(s)) {
                        const stability::Key& k = spec_layout_.keys[spec_layout_.rows[r].key];
                        const auto [it, fresh]  = keys.try_emplace(k.unit + " " + k.signal, spec_watched_[s]);
                        it->second              = std::min(it->second, spec_watched_[s]);
                    }
                }
            }
            if (const char* const out = std::getenv("CLOTHO_SPEC_WATCH_OUT"); out != nullptr) {
                std::ofstream os(out);
                std::ofstream steps(std::string(out) + ".steps");
                for (const auto& [k, step] : keys) {
                    os << k << "\n";
                    steps << step << " " << k << "\n";
                }
            }
            llvm::errs() << "tier-up: watch saw " << spec_watch_calls_ << " differing stores to " << keys.size()
                         << " slots\n";
        }
        if (stats_) {
            llvm::errs() << "tier-up: speculation fired " << spec_fires_ << " times";
            if (spec_fires_ != 0) {
                llvm::errs() << ", first at site " << spec_first_fire_ << " in step " << spec_fire_step_;
            }
            llvm::errs() << "\n";
        }
    }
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
    // Guard experiment: the plan reads instance state, so here on the sim thread.
    if (spec_design_.on) {
        plan_spec_sites();
    }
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
        if (spec_design_.on) {
            spec::Stats s;
            spec::resolve(m, spec_plan_, s);
            const std::lock_guard<std::mutex> lock(error_mu);
            spec_stats_.loads += s.loads;
            spec_stats_.loads_kept += s.loads_kept;
            spec_stats_.sunk += s.sunk;
            spec_stats_.guarded += s.guarded;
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
    // Guard experiment: the assumed values must still hold, as no guard saw the
    // writes between the plan and now.
    if (spec_design_.on && !check_spec_values()) {
        llvm::errs() << "tier-up: a speculated value changed before the install; not installed\n";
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
        if (spec_design_.on) {
            llvm::errs() << "tier-up: speculation " << spec_plan_.value.size() << " sites, " << spec_stats_.loads
                         << " loads replaced (" << spec_stats_.loads_kept << " kept), " << spec_stats_.sunk
                         << " sunk store compares, " << spec_stats_.guarded << " staging compares"
                         << (spec_plan_.guards ? "" : " (guards off)") << "\n";
        }
    }
}

void TierUp::alternate() {
    if (spec_reverted_) {
        return;
    }
    on_new_ = !on_new_;
    for (const auto& [slot, e] : swapped_) {
        slot->entry = on_new_ ? new_[e] : old_[e];
    }
    ++alternations_;
}

std::vector<const uint8_t*> TierUp::site_addresses(uint32_t site) {
    const spec::Site&           s = spec_design_.sites[site];
    std::vector<const uint8_t*> out;
    const auto                  lookup = [&](const std::string& name) -> const uint8_t* {
        if (name.empty()) {
            return nullptr;
        }
        auto addr = jit_.lookup(name);
        if (!addr) {
            llvm::consumeError(addr.takeError());
            return nullptr;
        }
        return addr->toPtr<const uint8_t*>();
    };
    if (s.records == spec::kAbsolute) {
        const uint8_t* const base = lookup(s.global);
        if (base == nullptr) {
            return {};
        }
        out.push_back(base + s.off);
        return out;
    }
    for (const std::string& record : spec_design_.record_groups[s.records]) {
        const uint8_t* const rec = lookup(record);
        if (rec == nullptr) {
            return {};
        }
        const uint8_t* base = nullptr;
        std::memcpy(&base, rec + s.ctx_off, sizeof base);
        if (base == nullptr) {
            return {};
        }
        out.push_back(base + s.off);
    }
    return out;
}

llvm::APInt TierUp::read_value(const uint8_t* addr, uint32_t bits) const {
    std::vector<uint64_t> words((bits + 63) / 64, 0);
    std::memcpy(words.data(), addr, (bits + 7) / 8);
    return llvm::APInt(bits, words);
}

// Which sites assume a value. A slot (a stability layout row) is a candidate when
// the oracle (CLOTHO_SPEC_ORACLE, a step-exact stability report) saw it last change
// before CLOTHO_SPEC_CUT, or CLOTHO_SPEC_FORCE ("<unit> <signal>;...") names it.
// A candidate is dropped when a write no compare covers can reach it, or a sunk
// store of a dispatcher row can (the rows after it run on); a site speculates when
// every slot it reaches is a candidate and holds one value in every instance; a
// covered write whose site does not speculate drops its slots, to a fixed point.
void TierUp::plan_spec_sites() {
    const char* const mode = std::getenv("CLOTHO_SPEC_MODE");
    if (mode != nullptr && std::string_view(mode) == "none") {
        return;
    }
    spec_plan_.guards               = mode == nullptr || std::string_view(mode) != "noguard";
    spec_plan_.watch                = mode != nullptr && std::string_view(mode) == "watch";
    spec_plan_.exit_model           = std::getenv("CLOTHO_SPEC_EXIT") != nullptr;
    const stability::Layout& layout = spec_layout_;
    auto                     table  = jit_.lookup(stability::kStatesSymbol);
    if (!table) {
        llvm::errs() << "tier-up: " << llvm::toString(table.takeError()) << "\n";
        return;
    }
    const auto* const bases = table->toPtr<const uint8_t* const*>();
    struct Span {
        const uint8_t* lo;
        const uint8_t* hi;
        uint32_t       row;
    };
    std::vector<Span> spans;
    for (uint32_t r = 0; r < layout.rows.size(); ++r) {
        const stability::Row& row = layout.rows[r];
        const uint8_t* const  lo  = bases[row.state] + row.offset;
        spans.push_back({ lo, lo + row.bytes, r });
    }
    std::ranges::sort(spans, {}, &Span::lo);
    const auto row_of = [&](const uint8_t* a) -> int64_t {
        auto it = std::ranges::upper_bound(spans, a, {}, &Span::lo);
        if (it == spans.begin()) {
            return -1;
        }
        --it;
        return a < it->hi ? static_cast<int64_t>(it->row) : -1;
    };

    // Candidates by key.
    std::unordered_map<std::string, uint32_t> key_index;
    for (uint32_t k = 0; k < layout.keys.size(); ++k) {
        key_index.emplace(layout.keys[k].unit + " " + layout.keys[k].signal, k);
    }
    std::vector<uint8_t> stable_key(layout.keys.size(), 0);
    const uint64_t       cut =
      std::getenv("CLOTHO_SPEC_CUT") != nullptr ? std::strtoull(std::getenv("CLOTHO_SPEC_CUT"), nullptr, 10) : 0;
    if (const char* const oracle = std::getenv("CLOTHO_SPEC_ORACLE"); oracle != nullptr) {
        std::ifstream in(oracle);
        std::string   line;
        while (std::getline(in, line)) {
            std::istringstream ls(line);
            std::string        unit, signal, w1, w3, w5, w7, last;
            uint64_t           n1 = 0, n3 = 0;
            std::string        stable;
            if (!(ls >> unit >> signal >> w1 >> n1 >> w3 >> n3 >> w5 >> stable >> w7 >> last) || w1 != "instances") {
                continue;
            }
            const auto it = key_index.find(unit + " " + signal);
            if (it != key_index.end() && (last == "never" || std::strtoull(last.c_str(), nullptr, 10) < cut)) {
                stable_key[it->second] = 1;
            }
        }
    }
    if (const char* const force = std::getenv("CLOTHO_SPEC_FORCE"); force != nullptr) {
        std::istringstream fs(force);
        std::string        item;
        while (std::getline(fs, item, ';')) {
            if (const auto it = key_index.find(item); it != key_index.end()) {
                stable_key[it->second] = 1;
            } else {
                llvm::errs() << "tier-up: CLOTHO_SPEC_FORCE: no key '" << item << "'\n";
            }
        }
    }
    std::vector<uint8_t> excluded(layout.keys.size(), 0);
    if (const char* const exclude = std::getenv("CLOTHO_SPEC_EXCLUDE"); exclude != nullptr) {
        std::ifstream in(exclude);
        std::string   line;
        while (std::getline(in, line)) {
            if (const auto it = key_index.find(line); it != key_index.end()) {
                excluded[it->second] = 1;
            }
        }
    }
    // CLOTHO_SPEC_LIVE: each slot from this run's own sampler (`--stability`), as a
    // product would select: no sample saw it change since CLOTHO_SPEC_CUT.
    const bool live = std::getenv("CLOTHO_SPEC_LIVE") != nullptr;
    if (live && spec_sampler_ == nullptr) {
        llvm::errs() << "tier-up: CLOTHO_SPEC_LIVE needs --stability; no speculation\n";
        return;
    }
    std::vector<uint8_t> cand(layout.rows.size(), 0);
    for (uint32_t r = 0; r < layout.rows.size(); ++r) {
        const uint32_t k = layout.rows[r].key;
        if (live) {
            const std::optional<uint64_t> t = spec_sampler_->last_change_time(r);
            cand[r]                         = (!t.has_value() || *t < cut) && excluded[k] == 0;
        } else {
            cand[r] = stable_key[k] != 0 && excluded[k] == 0;
        }
    }

    // Every site's slots, and its value when all its instances agree.
    const size_t                             n = spec_design_.sites.size();
    std::vector<std::vector<const uint8_t*>> addrs(n);
    std::vector<std::vector<uint32_t>>       rows(n);
    std::vector<uint8_t>                     placed(n, 0), agree(n, 0);
    std::vector<llvm::APInt>                 value(n);
    for (uint32_t s = 0; s < n; ++s) {
        addrs[s] = site_addresses(s);
        if (addrs[s].empty()) {
            continue;
        }
        placed[s] = 1;
        agree[s]  = 1;
        for (const uint8_t* const a : addrs[s]) {
            const int64_t r = row_of(a);
            if (r < 0) {
                agree[s] = 0; // storage the layout does not sample: never speculated
                continue;
            }
            rows[s].push_back(static_cast<uint32_t>(r));
            const llvm::APInt v = read_value(a, spec_design_.sites[s].bits);
            if (a == addrs[s].front()) {
                value[s] = v;
            } else if (v != value[s]) {
                agree[s] = 0;
            }
        }
    }
    // Static slots: every write stores the constant the slot holds now, or nothing
    // writes it after initialization. They need no profile and no guard: no write
    // can move them.
    std::vector<uint8_t> static_row(layout.rows.size(), 1);
    for (const spec::Write& w : spec_design_.writes) {
        if (!placed[w.site]) {
            continue;
        }
        const bool same = w.constant && agree[w.site] != 0 && w.value.getBitWidth() == value[w.site].getBitWidth() &&
                          w.value == value[w.site];
        if (!same) {
            for (const uint32_t r : rows[w.site]) {
                static_row[r] = 0;
            }
        }
    }
    // CLOTHO_SPEC_CLASS: `static` speculates on static slots only, `dynamic` on the rest.
    if (const char* const cls = std::getenv("CLOTHO_SPEC_CLASS"); cls != nullptr) {
        const bool want_static = std::string_view(cls) == "static";
        for (uint32_t r = 0; r < layout.rows.size(); ++r) {
            cand[r] = want_static ? static_row[r] : (cand[r] != 0 && static_row[r] == 0);
        }
    }
    size_t unplaced = 0;
    for (const spec::Write& w : spec_design_.writes) {
        if (!placed[w.site]) {
            ++unplaced;
            continue;
        }
        const bool drop = w.kind == spec::WriteKind::Unguarded || (!w.swapped && !w.once) ||
                          (w.kind == spec::WriteKind::Sunk && w.multi_row);
        if (drop) {
            for (const uint32_t r : rows[w.site]) {
                if (static_row[r] == 0) {
                    cand[r] = 0;
                }
            }
        }
    }
    if (unplaced != 0) {
        llvm::errs() << "tier-up: " << unplaced << " writes reach storage the plan cannot place; no speculation\n";
        return;
    }
    const auto speculates = [&](uint32_t s) {
        return placed[s] && agree[s] && !rows[s].empty() &&
               std::ranges::all_of(rows[s], [&](uint32_t r) { return cand[r] != 0; });
    };
    for (bool changed = true; changed;) {
        changed = false;
        for (const spec::Write& w : spec_design_.writes) {
            if (w.kind != spec::WriteKind::Unguarded && !speculates(w.site)) {
                for (const uint32_t r : rows[w.site]) {
                    changed |= cand[r] != 0;
                    cand[r] = 0;
                }
            }
        }
    }
    for (uint32_t s = 0; s < n; ++s) {
        if (speculates(s)) {
            spec_plan_.value.emplace(s, value[s]);
            spec_plan_.rows.emplace(s, rows[s]);
            spec_addrs_.emplace(s, addrs[s]);
        }
    }
    if (stats_) {
        size_t ncand = 0, nstatic = 0, cand_static = 0;
        for (uint32_t r = 0; r < cand.size(); ++r) {
            ncand += cand[r];
            nstatic += static_row[r];
            cand_static += cand[r] != 0 && static_row[r] != 0;
        }
        llvm::errs() << "tier-up: speculation plan: " << ncand << " of " << layout.rows.size() << " slots ("
                     << cand_static << " static; " << nstatic << " static in all), " << spec_plan_.value.size()
                     << " of " << n << " sites\n";
    }
}

bool TierUp::check_spec_values() {
    for (const auto& [site, addrs] : spec_addrs_) {
        for (const uint8_t* const a : addrs) {
            if (read_value(a, spec_design_.sites[site].bits) != spec_plan_.value.at(site)) {
                return false;
            }
        }
    }
    return true;
}

// Synchronous, inside the design's code: the drain reads a slot's entry on every
// dispatch, so the next activation of anything runs the first compilation.
void TierUp::on_fire(void* self, uint32_t site) {
    TierUp& t = *static_cast<TierUp*>(self);
    if (t.spec_fires_++ == 0) {
        t.spec_first_fire_ = site;
        t.spec_fire_step_  = t.steps_;
        // Which slot fired, its assumed value and what each instance holds now
        // (after a sunk store, the new value; at a staging, still the old one).
        if (std::getenv("CLOTHO_SPEC_DEBUG") != nullptr) {
            const spec::Site& s = t.spec_design_.sites[site];
            llvm::errs() << "tier-up: fire at site " << site << " ("
                         << (s.records == spec::kAbsolute ? s.global : "records " + std::to_string(s.records)) << " +"
                         << s.off << ", i" << s.bits << "), assumed "
                         << llvm::toString(t.spec_plan_.value.at(site), 16, false) << ", holds";
            for (const uint8_t* const a : t.spec_addrs_.at(site)) {
                llvm::errs() << " " << llvm::toString(t.read_value(a, s.bits), 16, false);
            }
            for (const uint32_t r : t.spec_plan_.rows.at(site)) {
                const stability::Key& k = t.spec_layout_.keys[t.spec_layout_.rows[r].key];
                llvm::errs() << " [" << k.unit << " " << k.signal << "]";
            }
            llvm::errs() << "\n";
        }
    }
    if (t.spec_reverted_) {
        return;
    }
    for (const auto& [slot, e] : t.swapped_) {
        slot->entry = t.old_[e];
    }
    t.spec_reverted_ = true;
}

void TierUp::on_watch(void* self, uint32_t site) {
    TierUp& t = *static_cast<TierUp*>(self);
    ++t.spec_watch_calls_;
    if (t.spec_watched_[site] == 0) {
        t.spec_watched_[site] = t.steps_;
    }
}

} // namespace clotho::ir
