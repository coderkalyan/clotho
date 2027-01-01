// remove_unread_processes: delete the processes of a unit whose results nothing
// reads (docs/design/modular-compilation.md, "Unread logic").

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "Analysis.h"
#include "Design.h"
#include "Ir.h"

namespace clotho::ir {
namespace {

// Counts every signal handle a body names, through Ir::rebased, whose switch
// lists every tag: a handle in a side table (a wait edge, a $readmem target, a
// virtual interface member) is seen however a new tag carries it.
class Mentions final : public HandleMapper {
public:
    Mentions(std::vector<uint32_t>& count, std::vector<uint32_t>& touched)
      : count_(count)
      , touched_(touched) {}

    uint32_t map(HandleFamily family, uint32_t handle) override {
        if ((family == HandleFamily::Signal || family == HandleFamily::Layout) && count_[handle]++ == 0) {
            touched_.push_back(handle);
        }
        return handle;
    }

private:
    std::vector<uint32_t>& count_;
    std::vector<uint32_t>& touched_;
};

// One body's signal uses, in the unit's handles.
struct BodyUses {
    // Signals the body reads: loaded, named by a side table, or used as a place
    // by anything but a load, a store's target or a select of one.
    std::vector<uint32_t> reads;
    // Local signals the body writes, and the subset it writes with a nonblocking
    // assignment.
    std::vector<uint32_t> writes;
    std::vector<uint32_t> nb_writes;
    // Signals the process waits on (its wait list); filled by the caller.
    std::vector<uint32_t> waits;
    // Whether the body's only effects are those stores: every other
    // instruction is a pure value op (TagInfo::pure) and no loop can keep it
    // from finishing.
    bool store_only = true;
};

class Scanner {
public:
    explicit Scanner(const Unit& u)
      : u_(u)
      , total_(u.signals.size(), 0)
      , direct_(u.signals.size(), 0) {}

    void scan(const Ir& ir, BodyUses& out) {
        out.reads.clear();
        out.writes.clear();
        out.nb_writes.clear();
        out.waits.clear();
        out.store_only = true;
        bool held      = false;
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto      i = static_cast<Index>(k);
            const Inst::Tag t = ir.tag(i);
            if (t == Inst::Tag::Signal) {
                ++direct_[static_cast<uint32_t>(ir.payload(i).signal)];
            }
            // The place of a blocking or plain nonblocking write of a value, or of a blocking copy of
            // a struct or array. Any other write is an effect of its own, and its place a read.
            const std::optional<ResolvedWrite> w      = u_.write_of(ir, i);
            const bool                         stored = w && (w->blocking_store() || w->plain_nonblocking());
            held                                      = held || (w && w->hold);
            const Index                target = stored ? w->place : kNoIndex;
            if (t == Inst::Tag::Load) {
                read_root(ir, ir.payload(i).unary, out);
            } else if (target != kNoIndex) {
                const Index root = lvalue_root(ir, target).root;
                if (ir.tag(root) == Inst::Tag::Signal &&
                    u_.signals[static_cast<uint32_t>(ir.payload(root).signal)].import == kLocal) {
                    out.writes.push_back(static_cast<uint32_t>(ir.payload(root).signal));
                    if (w->when == WriteWhen::Nba) {
                        out.nb_writes.push_back(static_cast<uint32_t>(ir.payload(root).signal));
                    }
                } else if (ir.tag(root) != Inst::Tag::Local) {
                    out.store_only = false;
                }
            } else if ((!tag_info(t).pure && t != Inst::Tag::MemberSelect) || t == Inst::Tag::Loop) {
                // A member select only names a place, like the other selects.
                out.store_only = false;
            }
            ir.for_each_operand(i, [&](Index op) {
                const Inst::Tag ot = ir.tag(op);
                if (ot != Inst::Tag::Signal && select_base(ir, op) == kNoIndex) {
                    return;
                }
                const bool place =
                  (t == Inst::Tag::Load && op == ir.payload(i).unary) || op == target || op == select_base(ir, i);
                if (!place) {
                    read_root(ir, op, out);
                }
            });
        }
        // Whatever names a signal other than a Signal instruction is a read.
        // Only a body with an impure op or a write that can be held can have one: no pure
        // op, Load or other assignment carries a handle of its own.
        if (!out.store_only || held) {
            Mentions mentions(total_, touched_);
            u_.visit_handles(ir, mentions);
            for (const uint32_t h : touched_) {
                if (total_[h] > direct_[h]) {
                    out.reads.push_back(h);
                }
                total_[h] = 0;
            }
            touched_.clear();
        }
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto i = static_cast<Index>(k);
            if (ir.tag(i) == Inst::Tag::Signal) {
                direct_[static_cast<uint32_t>(ir.payload(i).signal)] = 0;
            }
        }
    }

private:
    static void read_root(const Ir& ir, Index place, BodyUses& out) {
        const Index root = lvalue_root(ir, place).root;
        if (ir.tag(root) == Inst::Tag::Signal) {
            out.reads.push_back(static_cast<uint32_t>(ir.payload(root).signal));
        }
    }

    const Unit&           u_;
    std::vector<uint32_t> total_;
    std::vector<uint32_t> direct_;
    std::vector<uint32_t> touched_;
};

bool body_dumps(const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        if (ir.tag(static_cast<Index>(k)) == Inst::Tag::DumpVars) {
            return true;
        }
    }
    return false;
}

// Clears `removable` for every removable process on a cycle of wakes among
// removable processes. Each such body finishes, but together they can wake one
// another forever in one time step, and deleting them would end a run the LRM
// does not end: an update made in the NBA region reaches only processes waiting
// at their event controls (4.5), so a cycle through a nonblocking assignment wakes
// around forever. A cycle of blocking assignments may also end, by a schedule that
// suspends a body before its event control (4.7); the project keeps those too,
// rather than depend on that reading. Edge P -> Q: P stores into a signal Q waits
// on. A body's own blocking store is no edge to itself, since it is not waiting
// while it runs (9.4.2); its own nonblocking store is. `canon` maps a handle to
// its storage's.
template<class Canon>
void keep_wake_cycles(const std::vector<BodyUses>& body,
                      std::vector<uint8_t>&        removable,
                      uint32_t                     nsig,
                      Canon&&                      canon) {
    const auto                         np = static_cast<uint32_t>(body.size());
    std::vector<std::vector<uint32_t>> waiters(nsig);
    for (uint32_t k = 0; k < np; ++k) {
        if (removable[k] != 0) {
            for (const uint32_t h : body[k].waits) {
                waiters[canon(h)].push_back(k);
            }
        }
    }
    std::vector<std::vector<uint32_t>> succ(np);
    std::vector<uint8_t>               self(np, 0);
    for (uint32_t k = 0; k < np; ++k) {
        if (removable[k] == 0) {
            continue;
        }
        for (const uint32_t h : body[k].writes) {
            for (const uint32_t q : waiters[canon(h)]) {
                if (q != k) {
                    succ[k].push_back(q);
                }
            }
        }
        for (const uint32_t h : body[k].nb_writes) {
            for (const uint32_t q : waiters[canon(h)]) {
                if (q == k) {
                    self[k] = 1;
                }
            }
        }
    }

    // Tarjan's strongly connected components, iterative.
    constexpr uint32_t                         unvisited = UINT32_MAX;
    std::vector<uint32_t>                      index(np, unvisited), low(np, 0), stack;
    std::vector<uint8_t>                       on_stack(np, 0);
    std::vector<std::pair<uint32_t, uint32_t>> frames; // (node, next successor)
    uint32_t                                   next_index = 0;
    for (uint32_t root = 0; root < np; ++root) {
        if (removable[root] == 0 || index[root] != unvisited) {
            continue;
        }
        frames.emplace_back(root, 0);
        index[root] = low[root] = next_index++;
        stack.push_back(root);
        on_stack[root] = 1;
        while (!frames.empty()) {
            auto& [v, e] = frames.back();
            if (e < succ[v].size()) {
                const uint32_t w = succ[v][e++];
                if (index[w] == unvisited) {
                    index[w] = low[w] = next_index++;
                    stack.push_back(w);
                    on_stack[w] = 1;
                    frames.emplace_back(w, 0);
                } else if (on_stack[w] != 0) {
                    low[v] = std::min(low[v], index[w]);
                }
                continue;
            }
            const uint32_t done = v;
            frames.pop_back();
            if (!frames.empty()) {
                low[frames.back().first] = std::min(low[frames.back().first], low[done]);
            }
            if (low[done] != index[done]) {
                continue;
            }
            // `done` roots a component: everything above it on the stack.
            size_t first = stack.size();
            while (stack[first - 1] != done) {
                --first;
            }
            --first;
            const bool cyclic = stack.size() - first > 1 || self[done] != 0;
            for (size_t i = first; i < stack.size(); ++i) {
                on_stack[stack[i]] = 0;
                if (cyclic) {
                    removable[stack[i]] = 0;
                }
            }
            stack.resize(first);
        }
    }
}

} // namespace

void remove_unread_processes(Design& design) {
    // $dumpvars reads every signal it dumps, and the whole-design form is the
    // only one Clotho implements.
    for (const Unit& u : design.units) {
        for (const Process& p : u.processes) {
            if (body_dumps(p.ir)) {
                return;
            }
        }
        for (const UnitFunction& f : u.functions) {
            if (f.import == kLocal && body_dumps(f.fn.ir)) {
                return;
            }
        }
    }

    // The members other units name, by unit-relative name, read or written: a
    // name rather than a resolved handle because resolving an import needs the
    // instance tree, and a name shared with an unrelated member only keeps
    // that member.
    ankerl::unordered_dense::set<std::string> imported;
    for (const Unit& u : design.units) {
        for (const Import& imp : u.imports) {
            if (imp.kind != Import::Kind::Port) {
                imported.insert(imp.member);
            }
        }
    }
    std::vector<uint8_t> is_vif(design.units.size(), 0);
    for (const Design::VifUnit& v : design.vif_units) {
        is_vif[static_cast<uint32_t>(v.unit)] = 1;
    }

    BodyUses              uses;
    std::vector<uint8_t>  live_sig;
    std::vector<uint32_t> work;
    for (uint32_t ui = 0; ui < design.units.size(); ++ui) {
        Unit& u = design.units[ui];
        if (u.kind != UnitKind::Module || is_vif[ui] != 0) {
            continue;
        }
        const auto n  = static_cast<uint32_t>(u.signals.size());
        const auto np = static_cast<uint32_t>(u.processes.size());
        // A copy alias names its target's storage.
        const auto canon = [&](uint32_t h) { return u.signals[h].alias == kLocal ? h : u.signals[h].alias; };
        live_sig.assign(n, 0);
        work.clear();
        const auto mark = [&](uint32_t h) {
            h = canon(h);
            if (live_sig[h] == 0) {
                live_sig[h] = 1;
                work.push_back(h);
            }
        };

        // Roots: what something outside the unit's processes can read: a port, a
        // member another unit names, and another instance's storage, which a copy
        // alias of a bound port (alias_copies) lets a local name write.
        for (uint32_t h = 0; h < n; ++h) {
            const UnitSignal& s = u.signals[h];
            if (s.import != kLocal || s.info.dir != SignalInfo::Direction::Internal || imported.contains(s.info.name)) {
                mark(h);
            }
        }
        for (const ChildSlot& c : u.children) {
            const Unit& cu = design.unit(c.unit);
            for (uint32_t b = 0; b < c.bindings.size(); ++b) {
                if (cu.bound_ports[b].kind == BoundPort::Kind::Signal) {
                    mark(c.bindings[b]);
                }
            }
        }
        for (const AssertionMonitor& m : u.monitors) {
            mark(static_cast<uint32_t>(m.clock));
        }
        Scanner scanner(u);
        for (const UnitFunction& f : u.functions) {
            if (f.import != kLocal) {
                continue;
            }
            // A function may be called from anywhere; everything it names is
            // read, stores included.
            scanner.scan(f.fn.ir, uses);
            for (const uint32_t h : uses.reads) {
                mark(h);
            }
            for (const uint32_t h : uses.writes) {
                mark(h);
            }
        }

        std::vector<uint8_t> flushes(np, 0);
        for (const UnitDisableTarget& t : u.disable_targets) {
            if (t.import == kLocal && t.flush_proc != Module::no_flush_proc) {
                flushes[t.flush_proc] = 1;
            }
        }
        // Each process's uses, and whether it is removable by itself: an initial
        // block, or an always block that waits on something or is a continuous
        // assignment, whose only effect is storing. Such a body always finishes;
        // what can keep a time step from ending is a set of them waking one
        // another, which keep_wake_cycles keeps. Which region a body runs in
        // (reactive_home) and what thread it is to the functions it calls
        // (caller_kind) do not matter to a body with no effect.
        std::vector<BodyUses> body(np);
        std::vector<uint8_t>  removable(np, 0);
        for (uint32_t k = 0; k < np; ++k) {
            const Process& p = u.processes[k];
            BodyUses&      b = body[k];
            scanner.scan(p.ir, b);
            for (const WaitEvent& w : p.wait_events) {
                if (w.handle == kNoWaitHandle) {
                    b.reads.push_back(static_cast<uint32_t>(w.signal));
                    b.waits.push_back(static_cast<uint32_t>(w.signal));
                } else {
                    b.store_only = false;
                }
            }
            removable[k] = b.store_only && flushes[k] == 0 &&
                           (p.activation == Activation::Initial ||
                            (p.activation == Activation::Always && (!p.wait_events.empty() || p.self_start)));
        }
        keep_wake_cycles(body, removable, n, canon);

        // Per removable process, its reads (CSR) and, per signal, the removable
        // processes storing into it. Every other process is live from the start.
        std::vector<uint8_t>               live_proc(np, 0);
        std::vector<uint32_t>              read_off(np + 1, 0);
        std::vector<uint32_t>              read_sig;
        std::vector<std::vector<uint32_t>> writers(n);
        for (uint32_t k = 0; k < np; ++k) {
            const BodyUses& b = body[k];
            if (removable[k] != 0) {
                read_sig.insert(read_sig.end(), b.reads.begin(), b.reads.end());
                for (const uint32_t h : b.writes) {
                    writers[canon(h)].push_back(k);
                }
            } else {
                live_proc[k] = 1;
                for (const uint32_t h : b.reads) {
                    mark(h);
                }
            }
            read_off[k + 1] = static_cast<uint32_t>(read_sig.size());
        }

        while (!work.empty()) {
            const uint32_t s = work.back();
            work.pop_back();
            for (const uint32_t k : writers[s]) {
                if (live_proc[k] != 0) {
                    continue;
                }
                live_proc[k] = 1;
                for (uint32_t r = read_off[k]; r < read_off[k + 1]; ++r) {
                    mark(read_sig[r]);
                }
            }
        }

        std::vector<uint8_t> drop(np, 0);
        bool                 any = false;
        for (uint32_t k = 0; k < np; ++k) {
            drop[k] = live_proc[k] == 0 ? 1 : 0;
            any     = any || drop[k] != 0;
        }
        if (any) {
            remove_processes(u, drop);
        }

        // Signals the deletion left with no reader and no name: no remaining
        // process or function names them (through an alias either), nothing
        // outside the unit reaches them, and no alias takes its storage from
        // them. They lose their storage (UnitSignal::dead).
        std::vector<uint32_t> named(n, 0), touched;
        Mentions              mentions(named, touched);
        for (const Process& p : u.processes) {
            u.visit_handles(p.ir, mentions);
            for (const WaitEvent& w : p.wait_events) {
                if (w.handle == kNoWaitHandle) {
                    ++named[static_cast<uint32_t>(w.signal)];
                }
            }
        }
        for (const UnitFunction& f : u.functions) {
            if (f.import == kLocal) {
                u.visit_handles(f.fn.ir, mentions);
            }
        }
        std::vector<uint8_t> keep(n, 0);
        for (uint32_t h = 0; h < n; ++h) {
            if (named[h] != 0 || live_sig[canon(h)] != 0) {
                keep[h]        = 1;
                keep[canon(h)] = 1;
            }
            if (u.signals[h].alias != kLocal) {
                keep[u.signals[h].alias] = 1;
            }
        }
        for (uint32_t h = 0; h < n; ++h) {
            UnitSignal& s = u.signals[h];
            s.dead        = keep[h] == 0 && s.import == kLocal && s.alias == kLocal &&
                     s.info.dir == SignalInfo::Direction::Internal && !imported.contains(s.info.name);
        }
    }
}

} // namespace clotho::ir
