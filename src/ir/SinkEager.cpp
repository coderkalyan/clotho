// sink_eager: a combinational process whose values its readers need only under a
// guard computes them only when the guard holds (docs/design/eager-values.md,
// "Sinking").

#include <algorithm>
#include <bit>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "BodyEditor.h"
#include "Design.h"
#include "EagerAnalysis.h"
#include "Ir.h"

namespace clotho::ir {
namespace {

using namespace eager;

// The processes that read a value of process `k`, whatever they make of it.
std::vector<std::vector<uint32_t>> successors(const UnitDemand& d) {
    const auto                         np = static_cast<uint32_t>(d.body.size());
    std::vector<std::vector<uint32_t>> succ(np);
    for (uint32_t k = 0; k < np; ++k) {
        for (const uint32_t h : d.body[k].writes) {
            for (uint32_t r = 0; r < np; ++r) {
                const BodyScan& b = d.body[r];
                if (r != k && (b.need.contains(h) || std::ranges::find(b.uncond, h) != b.uncond.end())) {
                    succ[k].push_back(r);
                }
            }
        }
    }
    return succ;
}

// Every process reachable from `from` through `succ`, `from` included.
std::vector<uint8_t> reachable(const std::vector<std::vector<uint32_t>>& succ, uint32_t from) {
    std::vector<uint8_t>  seen(succ.size(), 0);
    std::vector<uint32_t> work{ from };
    seen[from] = 1;
    while (!work.empty()) {
        const uint32_t k = work.back();
        work.pop_back();
        for (const uint32_t r : succ[k]) {
            if (seen[r] == 0) {
                seen[r] = 1;
                work.push_back(r);
            }
        }
    }
    return seen;
}

class UnitSinker {
public:
    UnitSinker(Unit& u, const UnitDemand& d, InternPool& pool)
      : u_(u)
      , d_(d)
      , pool_(pool)
      , np_(static_cast<uint32_t>(u.processes.size()))
      , succ_(successors(d))
      , gate_(np_, kNoGate)
      , ran_(np_, kNoFlag) {}

    // Gate every process that can be gated, consumers before producers, and name
    // the signals each one computes under its gate.
    uint32_t run(std::string* names) {
        std::vector<uint8_t> settled(np_, 0);
        uint32_t             gated    = 0;
        bool                 progress = true;
        while (progress) {
            progress = false;
            for (uint32_t k = 0; k < np_; ++k) {
                if (settled[k] != 0 || d_.process_need(k) != kCond) {
                    continue;
                }
                if (!readers_settled(k, settled)) {
                    continue;
                }
                settled[k] = 1;
                progress   = true;
                if (sink(k)) {
                    ++gated;
                    if (names != nullptr) {
                        *names += std::format("eager:   gated {}\n", signal_names(k));
                    }
                }
            }
        }
        return gated;
    }

private:
    static constexpr uint32_t kNoGate = UINT32_MAX;

    // Whether every process that reads what `k` computes conditionally has been
    // decided, since its gate is part of `k`'s.
    bool readers_settled(uint32_t k, const std::vector<uint8_t>& settled) const {
        for (const uint32_t h : d_.body[k].writes) {
            if (d_.cls[h] != kCond) {
                continue;
            }
            for (uint32_t r = 0; r < np_; ++r) {
                if (d_.read_need(h, r) != kUnread && d_.process_need(r) == kCond && settled[r] == 0) {
                    return false;
                }
            }
        }
        return true;
    }

    std::string signal_names(uint32_t k) const {
        std::string           out;
        std::vector<uint32_t> seen;
        for (const uint32_t h : d_.body[k].writes) {
            if (d_.cls[h] == kCond && std::ranges::find(seen, h) == seen.end()) {
                seen.push_back(h);
                out += (out.empty() ? "" : ", ") + u_.signals[h].info.name;
            }
        }
        return out;
    }

    // The test a predicate literal stands for. An `if` or `&&` predicate is needed
    // when it is a definite 1. A `?:` predicate is needed for its first arm unless
    // it is definitely 0 and for its second unless it is definitely 1, which is
    // true or unknown, and false or unknown (LRM 11.4.11). A literal of any other
    // set has no test here, and dropping it only makes the condition true more often.
    std::optional<Index> predicate_test(BodyEditor& ed, const Ir& src, const Lit& l, std::vector<Signal>& loaded) {
        const bool select = key_kind(l.key) == KeyKind::Select;
        if (l.mask != kPredTrue && !(select && (l.mask == (kPredTrue | kPredX) || l.mask == (kPredFalse | kPredX)))) {
            return std::nullopt;
        }
        const std::optional<Index> value = ed.copy_value(src, key_value(l.key), loaded);
        if (!value || l.mask == kPredTrue) {
            return value;
        }
        const Index side = l.mask == (kPredTrue | kPredX) ? *value : ed.logic_not(*value);
        return ed.logic_or(side, ed.is_unknown(*value));
    }

    // The test an arm of a switch stands for: the selector is one of the arm's
    // keys. Not the default, which is every other value, nor a key that carries
    // x or z bits.
    std::optional<Index> switch_test(BodyEditor& ed, const Ir& src, const Lit& l, std::vector<Signal>& loaded) {
        if (std::popcount(l.mask) != 1) {
            return std::nullopt;
        }
        const uint32_t arm_index = static_cast<uint32_t>(std::countr_zero(l.mask));
        if (arm_index + 1 >= l.dom) {
            return std::nullopt;
        }
        const Index          sw   = key_value(l.key);
        const Inst::Payload& p    = src.payload(sw);
        const SwitchInfo     info = src.extra_data<SwitchInfo>(p.op_extra.extra);
        if (info.sel_width == 0 || info.sel_width > 63) {
            return std::nullopt;
        }
        constexpr uint32_t arm_len = sizeof(SwitchArm) / sizeof(uint32_t);
        const auto         arm     = src.extra_data<SwitchArm>(
          static_cast<ExtraIndex>(static_cast<uint32_t>(info.arms.start) + arm_index * arm_len));
        const std::span<const Index> words = src.region(arm.keys);
        if (words.empty()) {
            return std::nullopt;
        }
        const std::optional<Index> selector = ed.copy_value(src, p.op_extra.op, loaded);
        if (!selector) {
            return std::nullopt;
        }
        std::optional<Index> any;
        for (size_t w = 0; w + 1 < words.size(); w += 2) {
            const uint64_t key = static_cast<uint64_t>(words[w]) | (static_cast<uint64_t>(words[w + 1]) << 32);
            if ((key >> info.sel_width) != 0) {
                return std::nullopt;
            }
            const Index eq = ed.case_equal(*selector, info.sel_width, info.sel_four != 0, key);
            any            = any ? ed.logic_or(*any, eq) : eq;
        }
        return any;
    }

    // The condition under which reader `r` needs signal `h`, copied into `ed`: the
    // positive tests of each term of the guard, so a weaker condition than the
    // guard (every dropped literal only makes it true more often) that never fails
    // to hold when the guard does. Nothing when the reader's need has no test to
    // copy, which is a need whenever the reader runs.
    std::optional<Index> condition(BodyEditor& ed, uint32_t h, uint32_t r, std::vector<Signal>& loaded) {
        const Guard&         g   = d_.body[r].need.at(h);
        const Ir&            src = u_.processes[r].ir;
        std::optional<Index> any;
        for (const Term& term : g.terms) {
            std::optional<Index> all;
            for (const Lit& l : term) {
                const std::optional<Index> test = key_kind(l.key) == KeyKind::Switch
                                                    ? switch_test(ed, src, l, loaded)
                                                    : predicate_test(ed, src, l, loaded);
                if (test) {
                    all = all ? ed.logic_and(*all, *test) : *test;
                }
            }
            // A reader that is itself needed only under its own gate needs the value
            // only then too.
            if (d_.process_need(r) == kCond) {
                if (gate_[r] == kNoGate) {
                    return std::nullopt;
                }
                const std::optional<Index> outer = ed.copy_value(src, static_cast<Index>(gate_[r]), loaded);
                if (!outer) {
                    return std::nullopt;
                }
                all = all ? ed.logic_and(*all, *outer) : *outer;
            }
            if (!all) {
                return std::nullopt;
            }
            any = any ? ed.logic_or(*any, *all) : *all;
        }
        return any;
    }

    // The signal that says process `r` has been activated, if it has one.
    static constexpr Signal kNoFlag = static_cast<Signal>(UINT32_MAX);

    bool sink(uint32_t k) {
        // The processes that read what `k` computes conditionally. A reader the
        // process cannot see the whole of keeps it eager: an edge-triggered or impure
        // reader may sample the value when the guard does not hold.
        std::vector<uint32_t> readers;
        for (const uint32_t h : d_.body[k].writes) {
            if (d_.cls[h] != kCond) {
                continue;
            }
            for (uint32_t r = 0; r < np_; ++r) {
                if (d_.read_need(h, r) == kUnread) {
                    continue;
                }
                if (d_.comb[r] == 0) {
                    return false;
                }
                if (std::ranges::find(readers, r) == readers.end()) {
                    readers.push_back(r);
                }
            }
        }
        BodyEditor           ed(u_.processes[k].ir, pool_);
        std::vector<Signal>  loaded;
        std::optional<Index> total;
        for (const uint32_t h : d_.body[k].writes) {
            if (d_.cls[h] != kCond) {
                continue;
            }
            for (const uint32_t r : readers) {
                if (d_.read_need(h, r) == kUnread) {
                    continue;
                }
                const std::optional<Index> c = condition(ed, h, r, loaded);
                if (!c) {
                    return false;
                }
                total = total ? ed.logic_or(*total, *c) : *c;
            }
        }
        if (!total) {
            return false;
        }
        // The condition reads signals that must not depend on this process, or
        // sinking would close a loop that is not in the design.
        const std::vector<uint8_t> downstream = reachable(succ_, k);
        for (const Signal s : loaded) {
            const uint32_t h = d_.canon[static_cast<uint32_t>(s)];
            for (uint32_t q = 0; q < np_; ++q) {
                if (downstream[q] != 0 && std::ranges::find(d_.body[q].writes, h) != d_.body[q].writes.end()) {
                    return false;
                }
            }
        }
        // Until a reader has been activated the process computes as it always did.
        // The reader may not run before something triggers it, and a reader that is
        // not self-starting (an `always @*` does not run at time zero, LRM 9.2.2.2)
        // may have nothing but this process's value changing to trigger it. Once it
        // has run, the changes of a value it does not need cannot change what it
        // computes. The flag only ever goes from 0 to 1, so a reader that has just
        // set it and a process that has not yet seen it differ by a run too many.
        const auto                               base = static_cast<uint32_t>(u_.signals.size());
        std::vector<std::pair<uint32_t, Signal>> fresh;
        Index                                    open = *total;
        for (const uint32_t r : readers) {
            if (u_.processes[r].self_start) {
                continue;
            }
            Signal flag = ran_[r];
            if (flag == kNoFlag) {
                const auto it = std::ranges::find(fresh, r, &std::pair<uint32_t, Signal>::first);
                if (it != fresh.end()) {
                    flag = it->second;
                } else {
                    flag = static_cast<Signal>(base + fresh.size());
                    fresh.emplace_back(r, flag);
                }
            }
            open = ed.logic_or(open, ed.logic_not(ed.load_signal(flag)));
        }
        const auto self_flag = static_cast<Signal>(base + fresh.size());

        // Commit.
        for (uint32_t n = 0; n <= fresh.size(); ++n) {
            u_.signals.push_back(
              UnitSignal{ .info = SignalInfo{ .name = std::format("eager$ran{}", n < fresh.size() ? fresh[n].first : k),
                                              .type = pool_.bit_type },
                          .scoped = false });
        }
        Process& p = u_.processes[k];
        gate_[k]   = static_cast<uint32_t>(*total);
        ran_[k]    = self_flag;
        p.ir       = std::move(ed).guard(open, self_flag);
        for (const Signal s : loaded) {
            const bool waits = std::ranges::any_of(p.wait_events, [&](const WaitEvent& w) { return w.signal == s; });
            if (!waits) {
                p.wait_events.push_back(WaitEvent{ .signal = s, .edge = Edge::Any });
            }
        }
        for (const auto& [r, flag] : fresh) {
            ran_[r]            = flag;
            u_.processes[r].ir = BodyEditor(u_.processes[r].ir, pool_).prefixed(flag);
        }
        return true;
    }

    Unit&                              u_;
    const UnitDemand&                  d_;
    InternPool&                        pool_;
    uint32_t                           np_;
    std::vector<std::vector<uint32_t>> succ_;
    // The value of a gated process's gate, an instruction of its edited body.
    std::vector<uint32_t> gate_;
    // The flag of each process that has one: set at every activation.
    std::vector<Signal> ran_;
};

} // namespace

void sink_eager(Design& design, std::string* report) {
    const Scope scope = scope_of(design);
    if (scope.dumps) {
        return;
    }
    for (uint32_t ui = 0; ui < design.units.size(); ++ui) {
        if (design.units[ui].kind != UnitKind::Module || scope.is_vif[ui] != 0) {
            continue;
        }
        const UnitDemand d = analyze_unit(design, ui, scope);
        std::string      names;
        UnitSinker       sinker(design.units[ui], d, *design.pool);
        const uint32_t   gated = sinker.run(report != nullptr ? &names : nullptr);
        if (report != nullptr) {
            *report += std::format("eager: sink unit {}: {} process(es) gated\n", design.units[ui].def_name, gated);
            *report += names;
        }
    }
}

} // namespace clotho::ir
