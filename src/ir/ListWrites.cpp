#include "ir/ListWrites.h"

#include <algorithm>
#include <cstdint>
#include <optional>

#include "ir/Ir.h"

namespace clotho::ir {
namespace {

// What one body may change, its callees aside.
struct Writes {
    std::vector<uint32_t> signals;
    // Holds a blocking `->`.
    bool triggers = false;
};

// Counts the signals a body names, its side tables included.
class Mentions final : public HandleMapper {
public:
    explicit Mentions(std::vector<uint32_t>& count)
      : count_(count) {}

    uint32_t map(HandleFamily family, uint32_t handle) override {
        if (family == HandleFamily::Signal && count_[handle]++ == 0) {
            touched.push_back(handle);
        }
        return handle;
    }

    std::vector<uint32_t> touched;

private:
    std::vector<uint32_t>& count_;
};

// The place `i` writes only after the process has stopped running: the target of a
// nonblocking or delayed assignment. That of a nonblocking copy of a whole container with no
// delay or event control is counted as written now, which only keeps processes apart.
Index deferred_target(const Ir& ir, Index i) {
    const std::optional<Write> w = write_form_of(ir, i);
    if (!w || w->when == WriteWhen::Now || (w->when == WriteWhen::Nba && w->source != WriteSource::Value)) {
        return kNoIndex;
    }
    return w->place;
}

// select_base, and the element select of an associative array, which lvalue_root does not walk.
Index base_of(const Ir& ir, Index i) {
    return ir.tag(i) == Inst::Tag::AssocSelect ? ir.payload(i).op_extra.op : select_base(ir, i);
}

// Whether `t` only reads the places it takes.
bool only_reads(Inst::Tag t) {
    switch (t) {
        case Inst::Tag::Load:
        case Inst::Tag::ContainerSize:
        case Inst::Tag::AggEq:
        case Inst::Tag::AssocExists:
        case Inst::Tag::FormatP:
            return true;
        default:
            return tag_info(t).pure;
    }
}

// The place that a copy only reads. A move changes its source, so it is not one.
Index copy_source(const Ir& ir, Index i) {
    if (const std::optional<Write> w = write_form_of(ir, i)) {
        const bool copies = w->source == WriteSource::CopyAggregate || w->source == WriteSource::CopyContainer;
        return w->when == WriteWhen::Now && copies ? w->value : kNoIndex;
    }
    return ir.tag(i) == Inst::Tag::QueueAppendRange
             ? ir.extra_data<QueueSliceInfo>(ir.payload(i).op_extra.extra).src
             : kNoIndex;
}

class Scanner {
public:
    explicit Scanner(const Module& m)
      : slots_(m.vif_slots)
      , total_(m.signals().size(), 0)
      , direct_(m.signals().size(), 0) {}

    Writes scan(const Ir& ir) {
        Writes out;
        // No operation that only reads carries a handle of its own.
        bool side_tables = false;
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto      i = static_cast<Index>(k);
            const Inst::Tag t = ir.tag(i);
            if (t == Inst::Tag::Signal) {
                ++direct_[static_cast<uint32_t>(ir.payload(i).signal)];
            }
            out.triggers = out.triggers || t == Inst::Tag::EventTrigger;
            if (only_reads(t)) {
                continue;
            }
            side_tables = true;
            // A whitelist of the uses that change nothing now: any other may write.
            const Index source = copy_source(ir, i);
            const Index later = deferred_target(ir, i);
            ir.for_each_operand(i, [&](Index op) {
                if (op == base_of(ir, i) || op == source || op == later) {
                    return;
                }
                Index root = op;
                for (Index base = base_of(ir, root); base != kNoIndex; base = base_of(ir, root)) {
                    root = base;
                }
                if (ir.tag(root) == Inst::Tag::Signal) {
                    out.signals.push_back(static_cast<uint32_t>(ir.payload(root).signal));
                } else if (ir.tag(root) == Inst::Tag::IfaceSignal) {
                    // The member of whichever instance the handle refers to.
                    const uint32_t slot = ir.extra_data<IfaceMember>(ir.payload(root).op_extra.extra).slot;
                    if (slot != kNoVifSlot) {
                        for (const VifSlot::Target& t : slots_[slot].targets) {
                            out.signals.push_back(static_cast<uint32_t>(t.signal));
                        }
                    }
                }
            });
        }
        // A signal named more often than by its Signal instructions is in a side table too.
        if (side_tables) {
            Mentions mentions(total_);
            (void)ir.rebased(mentions);
            for (const uint32_t h : mentions.touched) {
                if (total_[h] > direct_[h]) {
                    out.signals.push_back(h);
                }
                total_[h] = 0;
            }
        }
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto i = static_cast<Index>(k);
            if (ir.tag(i) == Inst::Tag::Signal) {
                direct_[static_cast<uint32_t>(ir.payload(i).signal)] = 0;
            }
        }
        sort_unique(out.signals);
        return out;
    }

private:
    static void sort_unique(std::vector<uint32_t>& v) {
        std::ranges::sort(v);
        const auto dup = std::ranges::unique(v);
        v.erase(dup.begin(), dup.end());
    }

    const std::vector<VifSlot>& slots_;
    std::vector<uint32_t>       total_;
    std::vector<uint32_t>       direct_;
};

} // namespace

std::vector<bool> writes_own_list(const Module& m, const CallGraph& calls, const std::vector<bool>& candidates) {
    const auto        procs = m.processes();
    std::vector<bool> out(procs.size(), false);

    Scanner                            scanner(m);
    std::vector<std::optional<Writes>> functions(m.function_count());
    BodyWalk                           walk(calls, EdgeKind::Calls | EdgeKind::DpiExport);
    for (uint32_t k = 0; k < procs.size(); ++k) {
        if (!candidates[k]) {
            continue;
        }
        const Process& p = procs[k];
        const bool     list_has_event =
          std::ranges::any_of(p.wait_events, [&](const WaitEvent& w) { return m.signal(w.signal).is_event; });
        const auto hits = [&](const Writes& w) {
            return (w.triggers && list_has_event) || std::ranges::any_of(p.wait_events, [&](const WaitEvent& e) {
                       return std::ranges::binary_search(w.signals, static_cast<uint32_t>(e.signal));
                   });
        };
        bool found = hits(scanner.scan(p.ir));
        if (!found) {
            walk.from(calls.sites(p), [&](FunctionId f) {
                std::optional<Writes>& writes = functions[static_cast<uint32_t>(f)];
                if (!writes) {
                    writes = scanner.scan(m.function(f).ir);
                }
                found = hits(*writes);
                return !found;
            });
        }
        out[k] = found;
    }

    return out;
}

} // namespace clotho::ir
