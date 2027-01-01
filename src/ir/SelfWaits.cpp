// prune_self_waits: take out of an always procedure's event control the
// variables that only its own blocking assignments change.

#include <cstdint>
#include <string>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "Design.h"
#include "Ir.h"

namespace clotho::ir {
namespace {

// Writers::by entries that are not a process index.
constexpr uint32_t kUnwritten = UINT32_MAX;
constexpr uint32_t kForeign   = UINT32_MAX - 1;

// How a unit's bodies write each storage, indexed by the storage's handle (an
// alias's target): kUnwritten, the index of the one process whose blocking
// stores are its only writes, or kForeign.
struct Writers {
    std::vector<uint32_t> by;

    void store(uint32_t h, uint32_t proc) {
        by[h] = by[h] == kUnwritten || by[h] == proc ? proc : kForeign;
    }
    void other(uint32_t h) {
        by[h] = kForeign;
    }
};

// Counts every Signal and Layout handle a body names, through Ir::rebased, whose
// switch lists every tag, so a handle a side table carries (a wait edge, a
// $readmem target, a virtual interface member) is seen however a new tag
// carries it.
class Mentions final : public HandleMapper {
public:
    explicit Mentions(std::vector<uint32_t>& total)
      : total_(total) {}

    uint32_t map(HandleFamily family, uint32_t handle) override {
        if ((family == HandleFamily::Signal || family == HandleFamily::Layout) && total_[handle]++ == 0) {
            touched.push_back(handle);
        }
        return handle;
    }

    std::vector<uint32_t> touched;

private:
    std::vector<uint32_t>& total_;
};

// Scratch of a unit's signal count, all zero between bodies.
struct Scratch {
    std::vector<uint32_t> direct;
    std::vector<uint32_t> total;

    void reset(size_t n) {
        direct.assign(n, 0);
        total.assign(n, 0);
    }
};

// Record into `w` how body `ir` writes the unit's storage. A use of a signal is a
// read only as a Load's place or as the base of a select that is itself so used;
// the target of a blocking write of a value is a write by `proc` (kForeign for a function body,
// whose callers are not known here); every other use, and every handle a side
// table names, is kForeign. A whitelist: an unclassified use loses a pruning,
// never a wake. `canon` maps a handle to its storage's.
template<typename Canon>
void scan_writes(const Unit& u, const Ir& ir, uint32_t proc, const Canon& canon, Scratch& s, Writers& w) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        const auto      i = static_cast<Index>(k);
        const Inst::Tag t = ir.tag(i);
        if (t == Inst::Tag::Signal) {
            ++s.direct[static_cast<uint32_t>(ir.payload(i).signal)];
        }
        if (t == Inst::Tag::Load) {
            continue;
        }
        const std::optional<Write> write  = write_form_of(ir, i);
        const Index                stored = write && write->blocking_value() ? write->place : kNoIndex;
        ir.for_each_operand(i, [&](Index op) {
            if (op == select_base(ir, i)) {
                return;
            }
            const Index root = lvalue_root(ir, op).root;
            if (ir.tag(root) != Inst::Tag::Signal) {
                return;
            }
            const uint32_t h = canon(static_cast<uint32_t>(ir.payload(root).signal));
            if (op == stored && proc != kForeign) {
                w.store(h, proc);
            } else {
                w.other(h);
            }
        });
    }
    // A handle named more often than by its Signal instructions is in a side
    // table too.
    Mentions mentions(s.total);
    u.visit_handles(ir, mentions);
    for (const uint32_t h : mentions.touched) {
        if (s.total[h] > s.direct[h]) {
            w.other(canon(h));
        }
        s.total[h]  = 0;
        s.direct[h] = 0;
    }
}

// The procedures the rule applies to: an `always` with a hoisted event control.
// A continuous assignment, port copy, gate or always_comb is `self_start`: a
// continuous assignment's update is an event of its own after the evaluation
// (LRM 10.3.2, 4.9.1), so it can wake its own process, and always_comb's list
// already leaves out what it writes (LRM 9.2.2.2.1).
bool eligible(const Process& p) {
    return p.activation == Activation::Always && !p.self_start && !p.wait_events.empty();
}

uint32_t storage_of(const Unit& u, uint32_t h) {
    return u.signals[h].alias == kLocal ? h : u.signals[h].alias;
}

// A storage the rule may take out of a list: the unit's own variable, not a port,
// whose storage the parent's connection shares, and not a named event.
bool prunable(const Unit& u, uint32_t storage) {
    const UnitSignal& s = u.signals[storage];
    return s.import == kLocal && s.info.dir == SignalInfo::Direction::Internal && !s.info.is_event;
}

} // namespace

void prune_self_waits(Design& design) {
    std::vector<uint8_t> is_vif(design.units.size(), 0);
    for (const Design::VifUnit& v : design.vif_units) {
        is_vif[static_cast<uint32_t>(v.unit)] = 1;
    }

    // Per module unit, the storages some eligible process both waits on and
    // stores into, and every name of them: only those can be pruned, so only
    // their names need the design-wide question of who else writes them.
    std::vector<std::vector<uint8_t>>         wanted(design.units.size());
    ankerl::unordered_dense::set<std::string> wanted_names;
    for (uint32_t ui = 0; ui < design.units.size(); ++ui) {
        const Unit& u = design.units[ui];
        if (u.kind != UnitKind::Module || is_vif[ui] != 0) {
            continue;
        }
        std::vector<uint8_t>& want = wanted[ui];
        bool                  any  = false;
        for (const Process& p : u.processes) {
            if (!eligible(p)) {
                continue;
            }
            for (uint32_t k = 0; k < p.ir.inst_count(); ++k) {
                const auto i = static_cast<Index>(k);
                const std::optional<Write> w = write_form_of(p.ir, i);
                if (!w || !w->blocking_value()) {
                    continue;
                }
                const Index root = lvalue_root(p.ir, w->place).root;
                if (p.ir.tag(root) != Inst::Tag::Signal) {
                    continue;
                }
                const uint32_t h = storage_of(u, static_cast<uint32_t>(p.ir.payload(root).signal));
                for (const WaitEvent& e : p.wait_events) {
                    if (storage_of(u, static_cast<uint32_t>(e.signal)) == h && prunable(u, h)) {
                        want.resize(u.signals.size(), 0);
                        want[h] = 1;
                        any     = true;
                    }
                }
            }
        }
        if (!any) {
            continue;
        }
        for (uint32_t h = 0; h < u.signals.size(); ++h) {
            if (u.signals[h].import == kLocal && want[storage_of(u, h)] != 0) {
                wanted_names.insert(u.signals[h].info.name);
            }
        }
    }
    if (wanted_names.empty()) {
        return;
    }

    // The wanted names another unit writes through an import, by unit-relative
    // name: a name rather than a (unit, handle) pair because resolving an import
    // needs the instance tree, and sharing a name with a written member of an
    // unrelated unit only costs a pruning. A layout import (a virtual interface's
    // member) may be written through any handle at run time, so it counts as
    // written.
    ankerl::unordered_dense::set<std::string> written_outside;
    Scratch                                   scratch;
    Writers                                   w;
    const auto                                same = [](uint32_t h) { return h; };
    for (const Unit& u : design.units) {
        bool any = false;
        for (const UnitSignal& s : u.signals) {
            if (s.import == kLocal || !wanted_names.contains(u.imports[s.import].member)) {
                continue;
            }
            const Import::Kind kind = u.imports[s.import].kind;
            if (kind == Import::Kind::Representative) {
                written_outside.insert(u.imports[s.import].member);
            }
            any = any || kind == Import::Kind::Member;
        }
        if (!any) {
            continue;
        }
        scratch.reset(u.signals.size());
        w.by.assign(u.signals.size(), kUnwritten);
        for (const Process& p : u.processes) {
            scan_writes(u, p.ir, kForeign, same, scratch, w);
        }
        for (const UnitFunction& f : u.functions) {
            if (f.import == kLocal) {
                scan_writes(u, f.fn.ir, kForeign, same, scratch, w);
            }
        }
        for (uint32_t h = 0; h < u.signals.size(); ++h) {
            const UnitSignal& s = u.signals[h];
            if (s.import != kLocal && w.by[h] != kUnwritten && u.imports[s.import].kind == Import::Kind::Member) {
                written_outside.insert(u.imports[s.import].member);
            }
        }
    }

    for (uint32_t ui = 0; ui < design.units.size(); ++ui) {
        if (wanted[ui].empty()) {
            continue;
        }
        Unit&      u     = design.units[ui];
        const auto n     = static_cast<uint32_t>(u.signals.size());
        const auto canon = [&](uint32_t h) { return storage_of(u, h); };

        scratch.reset(n);
        w.by.assign(n, kUnwritten);
        // PreInit applies declaration initializers before any process starts, and
        // its stores make no events (LRM 6.8, 10.5): no waiter can see them.
        for (uint32_t k = 0; k < u.processes.size(); ++k) {
            if (u.processes[k].activation != Activation::PreInit) {
                scan_writes(u, u.processes[k].ir, k, canon, scratch, w);
            }
        }
        for (const UnitFunction& f : u.functions) {
            if (f.import == kLocal) {
                scan_writes(u, f.fn.ir, kForeign, canon, scratch, w);
            }
        }
        // A child port bound to a signal can write it (an inout, ref or output
        // port, a driver's contribution).
        for (const ChildSlot& c : u.children) {
            const Unit& cu = design.unit(c.unit);
            for (uint32_t b = 0; b < c.bindings.size(); ++b) {
                if (cu.bound_ports[b].kind == BoundPort::Kind::Signal) {
                    w.other(canon(c.bindings[b]));
                }
            }
        }
        for (uint32_t h = 0; h < n; ++h) {
            if (u.signals[h].import == kLocal && written_outside.contains(u.signals[h].info.name)) {
                w.other(canon(h));
            }
        }

        for (uint32_t k = 0; k < u.processes.size(); ++k) {
            Process& p = u.processes[k];
            if (!eligible(p)) {
                continue;
            }
            // LRM 9.4.2: a process waits only from when it reaches its event
            // control. A variable only this process's blocking assignments change
            // changes only while the process runs, never while it waits there, so
            // listing it wakes nothing.
            std::vector<WaitEvent> kept;
            for (const WaitEvent& e : p.wait_events) {
                const uint32_t h = canon(static_cast<uint32_t>(e.signal));
                if (wanted[ui][h] == 0 || w.by[h] != k) {
                    kept.push_back(e);
                }
            }
            // A list of nothing but such variables never fires. An empty list
            // would mean no event control at all, a process that loops (LRM
            // 9.2.2.1), so the list stays as it is.
            if (!kept.empty() && kept.size() != p.wait_events.size()) {
                p.wait_events = std::move(kept);
            }
        }
    }
}

} // namespace clotho::ir
