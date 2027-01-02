#include "ir/Waits.h"

#include <algorithm>
#include <cstdint>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "ir/Ir.h"

namespace clotho::ir {
namespace {

// Whether instruction `i` parks the thread by itself, whatever it calls. `suspend` counts even
// though its target may be another thread.
bool parks_directly(const Ir& ir, Index i) {
    const Inst::Tag t = ir.tag(i);
    if (tag_info(t).calls) {
        return false;
    }
    // LRM 9.3.2. Only `join_none` goes on without waiting.
    if (t == Inst::Tag::Fork) {
        return ir.extra_data<ForkInfo>(ir.payload(i).extra).kind != ForkKind::JoinNone;
    }

    return tag_info(t).suspends || stop_of(ir, i) == Stop::Suspend;
}

// LRM 13.5, 9.3.2: a caller waits where its callee does. A fork child's waits are not its
// parent's, and an exported task that a DPI import reaches ends the run if it waits.
constexpr EdgeKind kWaitsWithCallee = EdgeKind::Direct | EdgeKind::VirtualAll;

// The instructions of the body with sites `sites` that can park its thread.
std::vector<Index> body_parks(const Ir&                 ir,
                              std::span<const CallSite> sites,
                              const CallGraph&          calls,
                              const std::vector<bool>&  fn_parks) {
    std::vector<Index> out;
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        if (parks_directly(ir, static_cast<Index>(k))) {
            out.push_back(static_cast<Index>(k));
        }
    }
    const size_t direct = out.size();
    for (const CallSite& site : sites) {
        if (intersects(site.kind, kWaitsWithCallee) && std::ranges::any_of(calls.targets(site), [&](FunctionId f) {
                return fn_parks[static_cast<uint32_t>(f)];
            })) {
            out.push_back(site.at);
        }
    }
    if (out.size() != direct) {
        std::ranges::sort(out);
        out.erase(std::ranges::unique(out).begin(), out.end());
    }

    return out;
}

constexpr uint32_t kNoLoop = UINT32_MAX;

// The order in which the body's instructions are written, region by region, and the loops
// around each.
struct Order {
    explicit Order(const Ir& ir);

    // Whether instruction `i` is inside loop `l`.
    bool inside(uint32_t l, Index i) const {
        uint32_t at = loop[static_cast<uint32_t>(i)];
        while (at != kNoLoop && at != l) {
            at = parent[at];
        }

        return at == l;
    }

    // Whether what `def` makes has to be kept across the wait `w` for `use`. A loop around the
    // wait runs what comes before it again after it.
    bool carried(Index def, Index w, Index use) const {
        const uint32_t d = pos[static_cast<uint32_t>(def)];
        const uint32_t p = pos[static_cast<uint32_t>(w)];
        const uint32_t u = pos[static_cast<uint32_t>(use)];
        if (d < p && p < u) {
            return true;
        }
        uint32_t l = loop[static_cast<uint32_t>(w)];
        while (l != kNoLoop && !inside(l, use)) {
            l = parent[l];
        }
        if (l == kNoLoop) {
            return false;
        }

        return inside(l, def) ? d > p && u < p : d < u;
    }

    std::vector<uint32_t> pos;    // by instruction
    std::vector<uint32_t> loop;   // by instruction, the innermost loop around it or kNoLoop
    std::vector<uint32_t> parent; // by loop, the loop around it or kNoLoop
};

Order::Order(const Ir& ir)
  : pos(ir.inst_count(), 0)
  , loop(ir.inst_count(), kNoLoop) {
    struct Frame {
        std::span<const Index> insts;
        uint32_t               loop;
    };
    uint32_t           next = 0;
    std::vector<Frame> stack{ { ir.root(), kNoLoop } };
    // The regions of one instruction, in the order they run.
    std::vector<Frame> regions;
    while (!stack.empty()) {
        if (stack.back().insts.empty()) {
            stack.pop_back();
            continue;
        }
        const Index    i               = stack.back().insts.front();
        const uint32_t in              = stack.back().loop;
        stack.back().insts             = stack.back().insts.subspan(1);
        pos[static_cast<uint32_t>(i)]  = next++;
        loop[static_cast<uint32_t>(i)] = in;

        const Inst::Payload& p   = ir.payload(i);
        const auto           add = [&](ExtraSlice r, uint32_t l) { regions.push_back({ ir.region(r), l }); };
        regions.clear();
        switch (ir.tag(i)) {
            case Inst::Tag::Cond: {
                const auto r = ir.extra_data<Regions>(p.op_extra.extra);
                add(r.then_, in);
                add(r.else_, in);
                break;
            }
            case Inst::Tag::SelectLazy: {
                const auto s = ir.extra_data<SelectLazy>(p.op_extra.extra);
                add(s.then_, in);
                add(s.else_, in);
                break;
            }
            case Inst::Tag::Switch: {
                const auto info  = ir.extra_data<SwitchInfo>(p.op_extra.extra);
                const auto words = ir.region(info.arms);
                for (size_t a = 0; a < words.size(); a += sizeof(SwitchArm) / sizeof(uint32_t)) {
                    const auto at = static_cast<ExtraIndex>(static_cast<uint32_t>(info.arms.start) + a);
                    add(ir.extra_data<SwitchArm>(at).body, in);
                }
                add(info.default_, in);
                break;
            }
            case Inst::Tag::Loop: {
                const auto l  = ir.extra_data<LoopInfo>(p.extra);
                const auto id = static_cast<uint32_t>(parent.size());
                parent.push_back(in);
                add(l.cond, id);
                add(l.body, id);
                add(l.step, id);
                break;
            }
            case Inst::Tag::NamedBlock:
                add(ir.extra_data<BlockInfo>(p.extra).body, in);
                break;
            case Inst::Tag::Attempt:
                add(ir.extra_data<AttemptInfo>(p.extra).body, in);
                break;
            default:
                break;
        }
        stack.insert(stack.end(), regions.rbegin(), regions.rend());
    }
}

// Storage that belongs to one activation of the process: a frame local, an `automatic` variable
// of a block, or a temporary the compiler made. A variable that an `initial` declares is a
// static signal like any other.
bool is_process_local(const Module& m, const Ir& ir, Index root) {
    if (ir.tag(root) == Inst::Tag::Local) {
        return true;
    }
    if (ir.tag(root) != Inst::Tag::Signal) {
        return false;
    }
    const SignalInfo& s = m.signals()[static_cast<uint32_t>(ir.payload(root).signal)];

    return s.automatic || (s.loc == SourceLoc{ 0 } && !s.is_net && !s.is_event && s.const_data == Ref::Invalid);
}

// Whether the value instruction `i` gives is the same wherever it is computed, so that nothing
// has to keep it.
bool recomputable(Inst::Tag t) {
    return t == Inst::Tag::Constant || t == Inst::Tag::Signal || t == Inst::Tag::Local;
}

// Whether the body `ir` of a process, parking at `w`, may need after it a value or local that it
// had before. True unless shown not.
bool live_across_wait(const Module& m, const Ir& ir, Index w) {
    const Order order(ir);

    struct Access {
        std::vector<Index> reads;
        std::vector<Index> writes;
    };
    // By signal, or by local index with the top bit set.
    ankerl::unordered_dense::map<uint32_t, Access> locals;
    bool                                           live = false;
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        const auto      i     = static_cast<Index>(k);
        const Inst::Tag t     = ir.tag(i);
        const Index     base  = select_base(ir, i);
        const Index     write = t == Inst::Tag::Store || t == Inst::Tag::AggCopy ? written_place(ir, i) : kNoIndex;
        const auto      use   = [&](Index op) {
            if (!recomputable(ir.tag(op))) {
                live = live || order.carried(op, w, i);
            }
            if (op == base) {
                return; // the select stands for its base
            }
            const Index root = lvalue_root(ir, op).root;
            if (!is_process_local(m, ir, root)) {
                return;
            }
            const uint32_t key = ir.tag(root) == Inst::Tag::Local ? (ir.payload(root).local.index | 0x8000'0000u)
                                                                  : static_cast<uint32_t>(ir.payload(root).signal);
            Access&        a   = locals[key];
            if (op != write) {
                a.reads.push_back(i);
            }
            if (t != Inst::Tag::Load) {
                a.writes.push_back(i);
            }
        };
        ir.for_each_operand(i, use);
        if (t == Inst::Tag::Wait) {
            // Ir::for_each_operand leaves out the handle a virtual interface wait parks through.
            for (const WaitEdge& e : ir.wait_edges(ir.payload(i).extra)) {
                if (e.inst != kNoWaitHandle) {
                    use(e.inst);
                }
            }
        }
        if (live) {
            return true;
        }
    }

    return std::ranges::any_of(locals, [&](const auto& local) {
        const Access& a = local.second;
        return std::ranges::any_of(a.reads, [&](Index r) {
            return std::ranges::any_of(a.writes, [&](Index d) { return order.carried(d, w, r); });
        });
    });
}

} // namespace

void find_waits(const Module& m, const CallGraph& calls, DesignFacts& facts) {
    const size_t nfn = m.function_count();

    std::vector<bool>       fn_parks(nfn, false);
    std::vector<FunctionId> seeds;
    for (size_t f = 0; f < nfn; ++f) {
        const Ir& ir = m.function(static_cast<FunctionId>(f)).ir;
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            if (parks_directly(ir, static_cast<Index>(k))) {
                seeds.push_back(static_cast<FunctionId>(f));
                break;
            }
        }
    }
    if (!seeds.empty()) {
        fn_parks = calls.reached_by(seeds, kWaitsWithCallee);
    }
    for (size_t f = 0; f < nfn; ++f) {
        const auto id            = static_cast<FunctionId>(f);
        facts.functions[f].parks = body_parks(m.function(id).ir, calls.sites(id), calls, fn_parks);
    }

    for (size_t k = 0; k < m.processes().size(); ++k) {
        const Process& p  = m.processes()[k];
        ProcessFacts&  pf = facts.processes[k];
        pf.body.parks     = body_parks(p.ir, calls.sites(p), calls, fn_parks);
        // LRM 9.2.2, 9.4.2. The leading event list of an `always` is a wait with no instruction.
        const bool   head  = p.activation == Activation::Always && !p.wait_events.empty();
        const size_t count = pf.body.parks.size() + (head ? 1 : 0);
        if (count == 0) {
            pf.wait_sites  = WaitSites::Never;
            pf.live_across = false;
        } else if (count > 1) {
            pf.wait_sites  = WaitSites::Several;
            pf.live_across = true;
        } else if (head) {
            // Each activation starts at the head with its locals new.
            pf.wait_sites  = WaitSites::One;
            pf.live_across = false;
        } else {
            const Index w  = pf.body.parks.front();
            pf.wait_sites  = tag_info(p.ir.tag(w)).calls ? WaitSites::InCallee : WaitSites::One;
            pf.live_across = live_across_wait(m, p.ir, w);
        }
    }
}

} // namespace clotho::ir
