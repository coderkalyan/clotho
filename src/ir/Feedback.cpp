#include "Feedback.h"

#include <algorithm>
#include <cassert>
#include <cinttypes>
#include <cstdio>
#include <optional>
#include <tuple>
#include <utility>

#include "Analysis.h"

namespace clotho::ir::feedback {

namespace {

// The count of executions reaching a point, as a sum of counters; nullopt where
// nothing before it in the body gives that count (the start of a body).
using Flow = std::optional<Expr>;

Expr add(const Expr& a, const Expr& b, int64_t sign = 1) {
    Expr   out;
    size_t i = 0;
    size_t j = 0;
    while (i < a.size() || j < b.size()) {
        if (j == b.size() || (i < a.size() && a[i].slot < b[j].slot)) {
            out.push_back(a[i++]);
        } else if (i == a.size() || b[j].slot < a[i].slot) {
            out.push_back(Term{ .slot = b[j].slot, .coeff = sign * b[j].coeff });
            ++j;
        } else {
            const int64_t c = a[i].coeff + sign * b[j].coeff;
            if (c != 0) {
                out.push_back(Term{ .slot = a[i].slot, .coeff = c });
            }
            ++i;
            ++j;
        }
    }
    return out;
}

Flow add(const Flow& a, const Flow& b, int64_t sign = 1) {
    if (!a || !b) {
        return std::nullopt;
    }
    return add(*a, *b, sign);
}

// Where flow leaves a region other than by falling off its end: `break` and
// `continue` (to the innermost loop) and a lexical `disable` (to the end of the
// block with that label). A `return`, an abort and the end of the run take flow
// out of the body, which needs no account.
struct Exits {
    Flow                                   brk  = Expr{};
    Flow                                   cont = Expr{};
    std::vector<std::pair<uint32_t, Flow>> disables;

    void disable(uint32_t label, const Flow& f) {
        for (auto& [l, sum] : disables) {
            if (l == label) {
                sum = add(sum, f);
                return;
            }
        }
        disables.emplace_back(label, f);
    }

    Flow take_disables(uint32_t label) {
        for (size_t k = 0; k < disables.size(); ++k) {
            if (disables[k].first == label) {
                Flow f = std::move(disables[k].second);
                disables.erase(disables.begin() + static_cast<ptrdiff_t>(k));
                return f;
            }
        }
        return Expr{};
    }
};

// Places a body's probes and states every edge's count. One walk of the regions in
// execution order carries the count reaching each point: an edge with no probe is
// what reaches its branch less its other edges, and a loop's exit is its tests less
// its continues. Where the count is not known (the start of a body), a branch
// counts all of its edges and a loop its entries; after an op that can park or end
// the run, a probe counts the executions that went on.
class Planner {
public:
    Planner(const Ir& ir, const std::function<bool(Index)>& may_end_run)
      : ir_(ir)
      , may_end_run_(may_end_run) {}

    BodyLayout run() {
        Exits top;
        walk(ir_.root(), std::nullopt, top);
        std::ranges::sort(out_.probes, {}, [](const Probe& p) { return std::tuple(p.inst, p.kind, p.edge); });
        std::ranges::sort(out_.sites, {}, &BranchSite::inst);
        return std::move(out_);
    }

private:
    Expr probe(Index i, ProbeKind kind, uint32_t edge = 0) {
        const auto slot = static_cast<uint32_t>(out_.probes.size());
        out_.probes.push_back(Probe{ .inst = i, .kind = kind, .edge = edge, .slot = slot });
        return Expr{ Term{ .slot = slot, .coeff = 1 } };
    }

    Flow walk(std::span<const Index> region, Flow reach, Exits& ex) {
        for (const Index i : region) {
            reach = step(i, std::move(reach), ex);
        }
        return reach;
    }

    // A branch whose edge k runs `regions[k]`; `derived` is the edge left without a
    // probe when the count reaching the branch is known.
    Flow branch(Index i, BranchKind kind, Flow reach, std::span<const ExtraSlice> regions, size_t derived, Exits& ex) {
        std::vector<Expr> edges(regions.size());
        Expr              counted;
        for (size_t e = 0; e < regions.size(); ++e) {
            if (!reach || e != derived) {
                edges[e] = probe(i, ProbeKind::Edge, static_cast<uint32_t>(e));
                counted  = add(counted, edges[e]);
            }
        }
        if (reach) {
            edges[derived] = add(*reach, counted, -1);
        }
        Flow fall = Expr{};
        for (size_t e = 0; e < regions.size(); ++e) {
            fall = add(fall, walk(ir_.region(regions[e]), edges[e], ex));
        }
        out_.sites.push_back(BranchSite{ .inst = i, .kind = kind, .edges = std::move(edges) });
        return fall;
    }

    Flow loop(Index i, Flow reach, Exits& ex) {
        const auto lp      = ir_.extra_data<LoopInfo>(ir_.payload(i).extra);
        const Expr entries = reach ? std::move(*reach) : probe(i, ProbeKind::LoopEntry);
        const Expr cont    = probe(i, ProbeKind::Edge, 0);
        Exits      inner;
        const Flow body_in = lp.bottom_test != 0 ? add(cont, entries) : cont;
        const Flow body    = walk(ir_.region(lp.body), body_in, inner);
        const Flow stepped = walk(ir_.region(lp.step), add(body, inner.cont), inner);
        // The test runs on entry (unless the loop tests at the bottom) and after each step.
        const Flow tests = lp.bottom_test != 0 ? stepped : add(entries, stepped);
        walk(ir_.region(lp.cond), tests, inner);
        const Flow exits = add(tests, cont, -1);
        assert(exits && "a loop's tests are known once its entries and continues are");
        for (auto& [label, f] : inner.disables) {
            ex.disable(label, f);
        }
        out_.sites.push_back(BranchSite{ .inst = i, .kind = BranchKind::Loop, .edges = { cont, *exits } });
        return add(exits, inner.brk);
    }

    Flow step(Index i, Flow reach, Exits& ex) {
        const Inst::Payload& p = ir_.payload(i);
        switch (ir_.tag(i)) {
            case Inst::Tag::Cond: {
                const auto       regs       = ir_.extra_data<Regions>(p.op_extra.extra);
                const ExtraSlice regions[2] = { regs.then_, regs.else_ };
                return branch(
                  i, regs.unlikely != 0 ? BranchKind::Check : BranchKind::Cond, std::move(reach), regions, 1, ex);
            }
            case Inst::Tag::SelectLazy: {
                const auto       sel        = ir_.extra_data<SelectLazy>(p.op_extra.extra);
                const ExtraSlice regions[2] = { sel.then_, sel.else_ };
                return branch(i, BranchKind::Select, std::move(reach), regions, 1, ex);
            }
            case Inst::Tag::Switch: {
                const auto              info    = ir_.extra_data<SwitchInfo>(p.op_extra.extra);
                constexpr auto          arm_len = sizeof(SwitchArm) / sizeof(uint32_t);
                const auto              n_arms  = ir_.region(info.arms).size() / arm_len;
                std::vector<ExtraSlice> regions;
                regions.reserve(n_arms + 1);
                for (size_t a = 0; a < n_arms; ++a) {
                    const auto at = static_cast<ExtraIndex>(static_cast<uint32_t>(info.arms.start) +
                                                            static_cast<uint32_t>(a * arm_len));
                    regions.push_back(ir_.extra_data<SwitchArm>(at).body);
                }
                regions.push_back(info.default_);
                return branch(i, BranchKind::Switch, std::move(reach), regions, n_arms, ex);
            }
            case Inst::Tag::Loop:
                return loop(i, std::move(reach), ex);
            case Inst::Tag::NamedBlock: {
                const auto bi   = ir_.extra_data<BlockInfo>(p.extra);
                const Flow fall = walk(ir_.region(bi.body), std::move(reach), ex);
                const Flow dis  = ex.take_disables(bi.label);
                // A remote `disable` lands at a park inside the block and leaves for its
                // end from there, which no flow here accounts for.
                return bi.remote != 0 ? probe(i, ProbeKind::BlockEnd) : add(fall, dis);
            }
            case Inst::Tag::Break:
                ex.brk = add(ex.brk, reach);
                return Expr{};
            case Inst::Tag::Continue:
                ex.cont = add(ex.cont, reach);
                return Expr{};
            case Inst::Tag::Disable:
                ex.disable(p.label, reach);
                return Expr{};
            case Inst::Tag::Ret:
            case Inst::Tag::RetVoid:
            case Inst::Tag::DisableAbort:
            case Inst::Tag::Finish:
                return Expr{};
            default:
                if (tag_info(ir_.tag(i)).suspends || may_end_run_(i)) {
                    return probe(i, ProbeKind::After);
                }
                return reach;
        }
    }

    const Ir&                         ir_;
    const std::function<bool(Index)>& may_end_run_;
    BodyLayout                        out_;
};

const char* kind_name(BranchKind k) {
    switch (k) {
        case BranchKind::Cond:
            return "cond";
        case BranchKind::Check:
            return "check";
        case BranchKind::Select:
            return "select";
        case BranchKind::Loop:
            return "loop";
        case BranchKind::Switch:
            return "switch";
    }
    return "?";
}

void append_edge(std::string& out, const BranchSite& s, size_t e, uint64_t n) {
    char label[32];
    switch (s.kind) {
        case BranchKind::Cond:
        case BranchKind::Check:
        case BranchKind::Select:
            std::snprintf(label, sizeof(label), "%s", e == 0 ? "then" : "else");
            break;
        case BranchKind::Loop:
            std::snprintf(label, sizeof(label), "%s", e == 0 ? "continue" : "exit");
            break;
        case BranchKind::Switch:
            if (e + 1 == s.edges.size()) {
                std::snprintf(label, sizeof(label), "default");
            } else {
                std::snprintf(label, sizeof(label), "arm%zu", e);
            }
            break;
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), " %s %" PRIu64, label, n);
    out += buf;
}

} // namespace

BodyLayout layout_body(const Ir& ir, const std::function<bool(Index)>& may_end_run) {
    return Planner(ir, may_end_run).run();
}

const Probe* find_probe(std::span<const Probe> probes, Index inst, ProbeKind kind, uint32_t edge) {
    const auto key = std::tuple(inst, kind, edge);
    const auto it =
      std::ranges::lower_bound(probes, key, {}, [](const Probe& p) { return std::tuple(p.inst, p.kind, p.edge); });
    return it != probes.end() && std::tuple(it->inst, it->kind, it->edge) == key ? &*it : nullptr;
}

uint64_t evaluate(const Expr& e, std::span<const uint64_t> counters) {
    int64_t sum = 0;
    for (const Term& t : e) {
        assert(t.slot < counters.size() && "a term names a counter of its body");
        sum += t.coeff * static_cast<int64_t>(counters[t.slot]);
    }
    // Every edge count is what the run did, so a negative one is a flow the layout
    // does not account for.
    assert(sum >= 0 && "a derived edge count is not negative");
    return static_cast<uint64_t>(sum);
}

std::string format_report(const Map& map, const Profile& profile) {
    assert(profile.counts.size() == map.owners.size() && "a profile is read for every owner");
    std::string out = "clotho-feedback 0\n";
    for (size_t o = 0; o < map.owners.size(); ++o) {
        const Owner&                 owner  = map.owners[o];
        const std::vector<uint64_t>& counts = profile.counts[o];
        // What the run paid: how many probes the owner's code has, and how many times
        // they were bumped.
        uint64_t increments = 0;
        for (const uint64_t n : counts) {
            increments += n;
        }
        out += "owner " + owner.symbol + " probes " + std::to_string(owner.counters) + " increments " +
               std::to_string(increments) + "\n";
        for (const Body& body : owner.bodies) {
            const bool process = body.key.kind == BodyKey::Kind::Process;
            out += "  " + std::string(process ? "process " : "function ") + std::to_string(body.key.ordinal) + " " +
                   body.where + "\n";
            const std::span<const uint64_t> mine = std::span(counts).subspan(body.base, body.layout.probes.size());
            for (size_t s = 0; s < body.layout.sites.size(); ++s) {
                const BranchSite& site = body.layout.sites[s];
                out += "    " + body.site_where[s] + " " + kind_name(site.kind);
                for (size_t e = 0; e < site.edges.size(); ++e) {
                    append_edge(out, site, e, evaluate(site.edges[e], mine));
                }
                out += "\n";
            }
        }
    }
    return out;
}

} // namespace clotho::ir::feedback
