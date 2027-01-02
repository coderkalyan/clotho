#include "ir/ListWrites.h"

#include <algorithm>
#include <cstdint>
#include <optional>

#include "ir/Ir.h"
#include "ir/Uses.h"

namespace clotho::ir {
namespace {

// What one body may change, its callees aside.
struct Writes {
    std::vector<uint32_t> signals;
    // Holds a blocking `->`.
    bool triggers = false;
};

// The place `i` writes only after the process has stopped running: the target of a
// nonblocking or delayed assignment.
Index deferred_target(const Ir& ir, Index i) {
    switch (ir.tag(i)) {
        case Inst::Tag::StoreNb:
            return ir.payload(i).binary.l;
        case Inst::Tag::StoreNbDelay:
        case Inst::Tag::StoreNbEvent:
        case Inst::Tag::StoreNbGated:
        case Inst::Tag::StoreInertialDelay:
            return ir.payload(i).op_extra.op;
        default:
            return kNoIndex;
    }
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

// The place that a copy only reads.
Index copy_source(const Ir& ir, Index i) {
    switch (ir.tag(i)) {
        case Inst::Tag::AggCopy:
            return ir.extra_data<AggCopyInfo>(ir.payload(i).op_extra.extra).src;
        case Inst::Tag::ContainerCopy:
            return ir.payload(i).binary.r;
        case Inst::Tag::QueueAppendRange:
            return ir.extra_data<QueueSliceInfo>(ir.payload(i).op_extra.extra).src;
        default:
            return kNoIndex;
    }
}

class Scanner {
public:
    explicit Scanner(const Module& m)
      : slots_(m.vif_slots)
      , side_(m.signals().size(), LayoutNames::Skip) {}

    Writes scan(const Ir& ir) {
        Writes out;
        // No operation that only reads carries a handle of its own.
        bool side_tables = false;
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto      i = static_cast<Index>(k);
            const Inst::Tag t = ir.tag(i);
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
        if (side_tables) {
            const std::vector<uint32_t>& named = side_.of(ir);
            out.signals.insert(out.signals.end(), named.begin(), named.end());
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
    SideTableSignals            side_;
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
