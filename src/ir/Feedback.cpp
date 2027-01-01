#include "Feedback.h"

#include <algorithm>
#include <cassert>
#include <charconv>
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
    Planner(const Ir&                         ir,
            const std::function<bool(Index)>& may_end_run,
            const std::function<bool(Index)>& hosts_gen,
            const std::function<bool(Index)>& may_drop,
            bool                              entry_counted)
      : ir_(ir)
      , may_end_run_(may_end_run)
      , hosts_gen_(hosts_gen)
      , may_drop_(may_drop)
      , entry_counted_(entry_counted) {}

    BodyLayout run() {
        Exits      top;
        const Flow start = entry_counted_ ? Flow(probe(Index{ 0 }, ProbeKind::Entry)) : std::nullopt;
        walk(ir_.root(), start, top);
        std::ranges::sort(out_.probes, {}, [](const Probe& p) { return std::tuple(p.inst, p.kind, p.edge); });
        std::ranges::sort(out_.sites, {}, &BranchSite::inst);
        std::ranges::sort(out_.reach, {}, &std::pair<Index, Expr>::first);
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
        // In an `attempt` body the count may be unknown here (step); what encloses the
        // region takes it.
        if (!reach && attempts_ != 0 && !region.empty()) {
            return probe(region.back(), ProbeKind::After);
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
        const Flow tested = walk(ir_.region(lp.cond), tests, inner);
        // In an `attempt` body a test can leave before it decides.
        const Flow exits = add(attempts_ != 0 ? tested : tests, cont, -1);
        assert(exits && "a loop's tests are known once its entries and continues are");
        for (auto& [label, f] : inner.disables) {
            ex.disable(label, f);
        }
        out_.sites.push_back(BranchSite{ .inst = i, .kind = BranchKind::Loop, .edges = { cont, *exits } });
        return add(exits, inner.brk);
    }

    // The count reaching the jump `i`, which where it goes to needs. An `attempt` body can
    // leave it unknown.
    Flow at_jump(Index i, const Flow& reach) {
        return reach || attempts_ == 0 ? reach : Flow(probe(i, ProbeKind::Reach));
    }

    // A write that a force can drop: edge 0 performs it, edge 1 skips it. Neither holds an
    // instruction of `ir_`, and what the code generator adds while performing it is reached as
    // often as edge 0.
    Flow dropping_write(Index i, Flow reach, Exits& ex) {
        const ExtraSlice regions[2] = {};
        Flow             fall       = branch(i, BranchKind::Cond, std::move(reach), regions, 1, ex);
        if (hosts_gen_(i)) {
            out_.reach.emplace_back(i, out_.sites.back().edges[0]);
        }
        if (may_end_run_(i)) {
            return probe(i, ProbeKind::After);
        }
        return fall;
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
            case Inst::Tag::Attempt:
                ++attempts_;
                walk(ir_.region(ir_.extra_data<AttemptInfo>(p.extra).body), std::move(reach), ex);
                --attempts_;
                // A body that a failed check left goes on here too.
                return probe(i, ProbeKind::After);
            case Inst::Tag::Break:
                ex.brk = add(ex.brk, at_jump(i, reach));
                return Expr{};
            case Inst::Tag::Continue:
                ex.cont = add(ex.cont, at_jump(i, reach));
                return Expr{};
            case Inst::Tag::Disable:
                ex.disable(p.label, at_jump(i, reach));
                return Expr{};
            default:
                if (may_drop_(i)) {
                    return dropping_write(i, std::move(reach), ex);
                }
                if (ends_body(ir_.tag(i))) {
                    return Expr{};
                }
                // A branch the code generator may add here derives its common edge
                // from the executions reaching the instruction.
                if (hosts_gen_(i)) {
                    if (!reach) {
                        reach = probe(i, ProbeKind::Reach);
                    }
                    out_.reach.emplace_back(i, *reach);
                }
                // In an `attempt` body a check can leave at any instruction. The count after one is
                // left unknown, for what needs it to probe.
                if (tag_info(ir_.tag(i)).suspends || may_end_run_(i)) {
                    return probe(i, ProbeKind::After);
                }
                if (attempts_ != 0) {
                    return std::nullopt;
                }
                return reach;
        }
    }

    const Ir&                         ir_;
    const std::function<bool(Index)>& may_end_run_;
    const std::function<bool(Index)>& hosts_gen_;
    const std::function<bool(Index)>& may_drop_;
    BodyLayout                        out_;
    const bool                        entry_counted_;
    // How many `attempt` bodies enclose the instruction being walked.
    uint32_t attempts_ = 0;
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

BodyLayout layout_body(const Ir&                         ir,
                       const std::function<bool(Index)>& may_end_run,
                       const std::function<bool(Index)>& hosts_gen,
                       const std::function<bool(Index)>& may_drop,
                       bool                              entry_counted) {
    return Planner(ir, may_end_run, hosts_gen, may_drop, entry_counted).run();
}

Profile read_profile(const Map& map, std::span<const uint64_t* const> arrays) {
    assert(arrays.size() == map.owners.size() && "an array per owner");
    Profile profile;
    profile.counts.reserve(map.owners.size());
    for (size_t o = 0; o < map.owners.size(); ++o) {
        const Owner&           owner  = map.owners[o];
        std::vector<uint64_t>& counts = profile.counts.emplace_back(arrays[o], arrays[o] + owner.counters);
        for (const Body& body : owner.bodies) {
            if (body.entry_from < 0) {
                continue;
            }
            const Probe* entry = find_probe(body.layout.probes, Index{ 0 }, ProbeKind::Entry, 0);
            assert(entry != nullptr && "a body counted outside has an Entry probe");
            counts[body.base + entry->slot] = counts[static_cast<size_t>(body.entry_from)];
        }
    }
    return profile;
}

const Expr* find_reach(const BodyLayout& layout, Index inst) {
    const auto it = std::ranges::lower_bound(layout.reach, inst, {}, &std::pair<Index, Expr>::first);
    return it != layout.reach.end() && it->first == inst ? &it->second : nullptr;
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

std::vector<std::vector<uint64_t>> edge_counts(const BodyLayout& layout, std::span<const uint64_t> counters) {
    assert(counters.size() == layout.probes.size() && "one counter per probe");
    std::vector<std::vector<uint64_t>> out;
    out.reserve(layout.sites.size());
    for (const BranchSite& site : layout.sites) {
        std::vector<uint64_t>& edges = out.emplace_back();
        edges.reserve(site.edges.size());
        for (const Expr& e : site.edges) {
            edges.push_back(evaluate(e, counters));
        }
    }
    return out;
}

uint64_t fingerprint(const BodyLayout& layout) {
    // FNV-1a over what the counters mean: each probe's place and each reported
    // branch's place, kind and edge count.
    uint64_t   h   = 0xcbf29ce484222325ull;
    const auto mix = [&](uint64_t v) {
        for (int k = 0; k < 8; ++k) {
            h ^= (v >> (8 * k)) & 0xff;
            h *= 0x100000001b3ull;
        }
    };
    for (const Probe& p : layout.probes) {
        mix(static_cast<uint32_t>(p.inst));
        mix((static_cast<uint64_t>(p.kind) << 32) | p.edge);
        mix(p.slot);
    }
    for (const BranchSite& s : layout.sites) {
        mix(static_cast<uint32_t>(s.inst));
        mix((static_cast<uint64_t>(s.kind) << 32) | s.edges.size());
    }
    return h;
}

std::string format_report(const Map& map, const Profile& profile) {
    assert(profile.counts.size() == map.owners.size() && "a profile is read for every owner");
    std::string out = "clotho-feedback 0\n";
    for (size_t o = 0; o < map.owners.size(); ++o) {
        const Owner&                 owner  = map.owners[o];
        const std::vector<uint64_t>& counts = profile.counts[o];
        // What the run paid: how many counters the owner's code bumps, and how many
        // times. An Entry slot is a copy of a counter that is bumped already.
        uint64_t probes     = owner.counters;
        uint64_t increments = 0;
        for (const uint64_t n : counts) {
            increments += n;
        }
        for (const Body& body : owner.bodies) {
            if (body.entry_from >= 0) {
                --probes;
                increments -= counts[body.base + find_probe(body.layout.probes, Index{ 0 }, ProbeKind::Entry, 0)->slot];
            }
        }
        out += "owner " + owner.symbol + " probes " + std::to_string(probes) + " increments " +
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
            for (size_t g = 0; g < body.gen.size(); ++g) {
                const GenSite& site  = body.gen[g];
                const uint64_t taken = counts[site.slot];
                out += "    " + body.gen_where[g] + " change taken " + std::to_string(taken) + " not ";
                // The rest of the executions reaching the instruction (an upper bound
                // when a guard can skip the branch).
                const Expr* reach = find_reach(body.layout, site.inst);
                if (reach == nullptr) {
                    out += "?\n";
                    continue;
                }
                const uint64_t all = evaluate(*reach, mine);
                out += std::to_string(all > taken ? all - taken : 0) + "\n";
            }
        }
    }
    return out;
}

std::string format_profile(const Map& map, const Profile& profile) {
    assert(profile.counts.size() == map.owners.size() && "a profile is read for every owner");
    std::string out = "clotho-profile 0\n";
    char        hex[32];
    for (size_t o = 0; o < map.owners.size(); ++o) {
        const Owner& owner = map.owners[o];
        for (const Body& body : owner.bodies) {
            const bool process = body.key.kind == BodyKey::Kind::Process;
            std::snprintf(hex, sizeof(hex), "%016" PRIx64, fingerprint(body.layout));
            out += "body " + owner.symbol + (process ? " process " : " function ") + std::to_string(body.key.ordinal) +
                   " " + hex + " " + std::to_string(body.layout.probes.size());
            for (size_t k = 0; k < body.layout.probes.size(); ++k) {
                out += " " + std::to_string(profile.counts[o][body.base + k]);
            }
            out += "\n";
            for (const GenSite& g : body.gen) {
                out += "gen " + std::to_string(static_cast<uint32_t>(g.inst)) + " " + std::to_string(g.ordinal) + " " +
                       std::to_string(profile.counts[o][g.slot]) + "\n";
            }
        }
    }
    return out;
}

std::optional<SavedProfile> parse_profile(std::string_view text, std::string& error) {
    SavedProfile saved;
    SavedBody*   last    = nullptr;
    size_t       line_no = 0;
    const auto   fail    = [&](const std::string& why) {
        error = "line " + std::to_string(line_no) + ": " + why;
        return std::nullopt;
    };
    while (!text.empty()) {
        const size_t           eol  = text.find('\n');
        const std::string_view line = text.substr(0, eol);
        text.remove_prefix(eol == std::string_view::npos ? text.size() : eol + 1);
        ++line_no;
        std::vector<std::string_view> tok;
        for (size_t at = 0; at < line.size();) {
            const size_t end = std::min(line.find(' ', at), line.size());
            if (end > at) {
                tok.push_back(line.substr(at, end - at));
            }
            at = end + 1;
        }
        if (tok.empty()) {
            continue;
        }
        if (line_no == 1) {
            if (tok.size() != 2 || tok[0] != "clotho-profile" || tok[1] != "0") {
                return fail("not a clotho-profile 0 file");
            }
            continue;
        }
        const auto number = [](std::string_view s, int base, uint64_t& v) {
            const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v, base);
            return ec == std::errc{} && p == s.data() + s.size();
        };
        uint64_t ordinal = 0;
        uint64_t fp      = 0;
        uint64_t n       = 0;
        if (tok[0] == "gen") {
            uint64_t inst  = 0;
            uint64_t taken = 0;
            if (last == nullptr || tok.size() != 4 || !number(tok[1], 10, inst) || !number(tok[2], 10, ordinal) ||
                !number(tok[3], 10, taken)) {
                return fail("not a gen line of a body");
            }
            last->gen[std::pair(static_cast<uint32_t>(inst), static_cast<uint32_t>(ordinal))] = taken;
            continue;
        }
        if (tok.size() < 6 || tok[0] != "body" || (tok[2] != "process" && tok[2] != "function") ||
            !number(tok[3], 10, ordinal) || !number(tok[4], 16, fp) || !number(tok[5], 10, n) || tok.size() != 6 + n) {
            return fail("not a body line");
        }
        SavedBody body{ .fingerprint = fp, .counts = std::vector<uint64_t>(n) };
        for (size_t k = 0; k < n; ++k) {
            if (!number(tok[6 + k], 10, body.counts[k])) {
                return fail("a count is not a number");
            }
        }
        const BodyKey key{ .kind    = tok[2] == "process" ? BodyKey::Kind::Process : BodyKey::Kind::Function,
                           .ordinal = static_cast<uint32_t>(ordinal) };
        const auto [bit, fresh] = saved.bodies.emplace(std::pair(std::string(tok[1]), key), std::move(body));
        if (!fresh) {
            return fail("a body appears twice");
        }
        last = &bit->second;
    }
    if (line_no == 0) {
        error = "empty";
        return std::nullopt;
    }
    return saved;
}

namespace {

// A GenSite's taken and not-taken counts, the latter the executions reaching its
// instruction less the taken ones (an upper bound when a guard can skip the
// branch); nullopt when the layout does not count what reaches it.
std::optional<std::array<uint64_t, 2>> gen_counts(const BodyLayout&         layout,
                                                  Index                     inst,
                                                  uint64_t                  taken,
                                                  std::span<const uint64_t> counters) {
    const Expr* reach = find_reach(layout, inst);
    if (reach == nullptr) {
        return std::nullopt;
    }
    const uint64_t all = evaluate(*reach, counters);
    return std::array<uint64_t, 2>{ taken, all > taken ? all - taken : 0 };
}

} // namespace

Weights weights_of(const Map& map, const Profile& profile) {
    assert(profile.counts.size() == map.owners.size() && "a profile is read for every owner");
    Weights w;
    for (size_t o = 0; o < map.owners.size(); ++o) {
        const Owner&                    owner  = map.owners[o];
        const std::span<const uint64_t> counts = profile.counts[o];
        for (const Body& body : owner.bodies) {
            const std::span<const uint64_t> mine = counts.subspan(body.base, body.layout.probes.size());
            BodyWeights&                    bw   = w.bodies[std::pair(owner.symbol, body.key)];
            const auto                      e    = edge_counts(body.layout, mine);
            for (size_t s = 0; s < body.layout.sites.size(); ++s) {
                bw.sites[static_cast<uint32_t>(body.layout.sites[s].inst)] = e[s];
            }
            for (const GenSite& g : body.gen) {
                if (const auto c = gen_counts(body.layout, g.inst, counts[g.slot], mine)) {
                    bw.gen[std::pair(static_cast<uint32_t>(g.inst), g.ordinal)] = *c;
                }
            }
        }
    }
    return w;
}

std::optional<BodyWeights> weights_of(const BodyLayout& layout, const SavedBody& saved) {
    if (saved.fingerprint != fingerprint(layout) || saved.counts.size() != layout.probes.size()) {
        return std::nullopt;
    }
    BodyWeights bw;
    const auto  e = edge_counts(layout, saved.counts);
    for (size_t s = 0; s < layout.sites.size(); ++s) {
        bw.sites[static_cast<uint32_t>(layout.sites[s].inst)] = e[s];
    }
    for (const auto& [key, taken] : saved.gen) {
        if (const auto c = gen_counts(layout, static_cast<Index>(key.first), taken, saved.counts)) {
            bw.gen[key] = *c;
        }
    }
    return bw;
}

SavedWeights weights_of(const Map& map, const SavedProfile& saved) {
    SavedWeights w;
    for (const Owner& owner : map.owners) {
        for (const Body& body : owner.bodies) {
            const auto key = std::pair(owner.symbol, body.key);
            const auto it  = saved.bodies.find(key);
            if (it == saved.bodies.end()) {
                ++w.missing;
            } else if (std::optional<BodyWeights> of = weights_of(body.layout, it->second)) {
                ++w.used;
                w.weights.bodies.emplace(key, std::move(*of));
            } else {
                ++w.stale;
            }
        }
    }
    return w;
}

} // namespace clotho::ir::feedback
