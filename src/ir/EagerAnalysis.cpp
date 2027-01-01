// The demand analysis behind `--stat=eager` and `sink_eager`
// (docs/design/comb-logic.md).

#include "EagerAnalysis.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "Analysis.h"
#include "Design.h"
#include "Ir.h"

namespace clotho::ir::eager {
namespace {

constexpr uint32_t kMaxTerms = 32;
constexpr uint32_t kMaxLits  = 128;

Guard g_true() {
    return Guard{ .terms = { Term{} } };
}

Guard g_false() {
    return Guard{};
}

uint64_t full_mask(uint8_t dom) {
    return dom >= 64 ? ~uint64_t{ 0 } : (uint64_t{ 1 } << dom) - 1;
}

Guard g_lit(uint32_t key, uint8_t dom, uint64_t mask) {
    mask &= full_mask(dom);
    if (mask == 0) {
        return g_false();
    }
    if (mask == full_mask(dom)) {
        return g_true();
    }
    return Guard{ .terms = { Term{ Lit{ .key = key, .dom = dom, .mask = mask } } } };
}

enum class Conj : uint8_t { Term, False, TooBig };

// The conjunction of two terms, false when a condition has no value left.
Conj and_terms(const Term& a, const Term& b, Term& out) {
    out.clear();
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        if (j == b.size() || (i < a.size() && a[i].key < b[j].key)) {
            out.push_back(a[i++]);
        } else if (i == a.size() || b[j].key < a[i].key) {
            out.push_back(b[j++]);
        } else {
            Lit l = a[i];
            assert(l.dom == b[j].dom && "a condition has one domain");
            l.mask &= b[j].mask;
            if (l.mask == 0) {
                return Conj::False;
            }
            out.push_back(l);
            ++i;
            ++j;
        }
    }
    return out.size() <= kMaxLits ? Conj::Term : Conj::TooBig;
}

// Whether every path that satisfies `narrow` satisfies `wide`: each literal of
// `wide` is implied by the one `narrow` has on that condition.
bool implies(const Term& narrow, const Term& wide) {
    size_t i = 0;
    for (const Lit& w : wide) {
        while (i < narrow.size() && narrow[i].key < w.key) {
            ++i;
        }
        if (i == narrow.size() || narrow[i].key != w.key || (narrow[i].mask & ~w.mask) != 0) {
            return false;
        }
    }
    return true;
}

// Absorb terms another term covers, and merge two terms that differ in the mask
// of exactly one condition (their union, dropped when it is every value). Both
// shrink the guard without changing the paths it names; the merge is what makes
// "both arms of an if" and "every arm of a case" come out true.
void normalize(Guard& g) {
    bool changed = true;
    for (uint32_t round = 0; changed && round < 64; ++round) {
        changed = false;
        for (size_t a = 0; a < g.terms.size() && !changed; ++a) {
            for (size_t b = a + 1; b < g.terms.size() && !changed; ++b) {
                Term&       ta = g.terms[a];
                const Term& tb = g.terms[b];
                if (implies(ta, tb)) {
                    g.terms.erase(g.terms.begin() + static_cast<std::ptrdiff_t>(a));
                    changed = true;
                } else if (implies(tb, ta)) {
                    g.terms.erase(g.terms.begin() + static_cast<std::ptrdiff_t>(b));
                    changed = true;
                } else if (ta.size() == tb.size()) {
                    size_t diff = ta.size();
                    bool   same = true;
                    for (size_t k = 0; k < ta.size() && same; ++k) {
                        if (ta[k].key != tb[k].key) {
                            same = false;
                        } else if (ta[k].mask != tb[k].mask) {
                            if (diff != ta.size()) {
                                same = false;
                            }
                            diff = k;
                        }
                    }
                    if (same && diff != ta.size()) {
                        ta[diff].mask |= tb[diff].mask;
                        if (ta[diff].mask == full_mask(ta[diff].dom)) {
                            ta.erase(ta.begin() + static_cast<std::ptrdiff_t>(diff));
                        }
                        g.terms.erase(g.terms.begin() + static_cast<std::ptrdiff_t>(b));
                        changed = true;
                    }
                }
            }
        }
        if (g.is_true()) {
            g = g_true();
            return;
        }
    }
    if (g.terms.size() > kMaxTerms) {
        g = g_true();
    }
}

Guard g_and(const Guard& a, const Guard& b) {
    if (a.is_false() || b.is_false()) {
        return g_false();
    }
    Guard out;
    Term  t;
    for (const Term& x : a.terms) {
        for (const Term& y : b.terms) {
            const Conj c = and_terms(x, y, t);
            if (c == Conj::TooBig) {
                return g_true();
            }
            if (c == Conj::False) {
                continue;
            }
            out.terms.push_back(t);
            if (out.terms.size() > 4 * kMaxTerms) {
                return g_true();
            }
        }
    }
    normalize(out);
    return out;
}

Guard g_or(Guard a, const Guard& b) {
    a.terms.insert(a.terms.end(), b.terms.begin(), b.terms.end());
    normalize(a);
    return a;
}

class Scanner {
public:
    Scanner(const Unit& u, const std::vector<uint32_t>& canon)
      : u_(u)
      , canon_(canon) {}

    void scan(const Ir& ir, BodyScan& out) {
        const uint32_t n = ir.inst_count();
        out.insts        = n;
        path_guard(ir, n);
        need_.assign(n, g_false());
        need_true_.assign(n, 0);
        shape_and_places(ir, out);
        propagate(ir, n);
        for (uint32_t k = 0; k < n; ++k) {
            const auto i = static_cast<Index>(k);
            if (ir.tag(i) != Inst::Tag::Load || (need_true_[k] == 0 && need_[k].is_false())) {
                continue;
            }
            const Index root = lvalue_root(ir, ir.payload(i).unary).root;
            if (ir.tag(root) != Inst::Tag::Signal) {
                continue;
            }
            const uint32_t h = canon_[static_cast<uint32_t>(ir.payload(root).signal)];
            auto [it, fresh] = out.need.try_emplace(h, g_false());
            it->second       = g_or(std::move(it->second), need_of(k));
            ++out.loads[h];
        }
    }

private:
    // The guard of the path to each instruction: every enclosing cond arm, switch
    // arm and lazy select arm. Loops, named blocks and the rest add nothing.
    void path_guard(const Ir& ir, uint32_t n) {
        // Instructions of one region share its guard, stored once.
        pg_.clear();
        pg_of_.assign(n, 0);
        struct Frame {
            std::span<const Index> region;
            Guard                  guard;
        };
        std::vector<Frame> work;
        work.push_back({ ir.root(), g_true() });
        // Each instruction is in exactly one region, so the walk is bounded by n.
        uint32_t steps = 0;
        while (!work.empty()) {
            Frame f = std::move(work.back());
            work.pop_back();
            const auto slot = static_cast<uint32_t>(pg_.size());
            pg_.push_back(f.guard);
            for (const Index i : f.region) {
                ++steps;
                assert(steps <= n && "an instruction is in one region");
                pg_of_[static_cast<uint32_t>(i)] = slot;
                const Inst::Payload& p           = ir.payload(i);
                switch (ir.tag(i)) {
                    case Inst::Tag::Cond: {
                        const Regions r = ir.extra_data<Regions>(p.op_extra.extra);
                        work.push_back(
                          { ir.region(r.then_), g_and(f.guard, g_lit(pred_key(p.op_extra.op), kPredDom, kPredTrue)) });
                        work.push_back(
                          { ir.region(r.else_),
                            g_and(f.guard, g_lit(pred_key(p.op_extra.op), kPredDom, kPredFalse | kPredX)) });
                        break;
                    }
                    case Inst::Tag::SelectLazy: {
                        const SelectLazy s = ir.extra_data<SelectLazy>(p.op_extra.extra);
                        work.push_back(
                          { ir.region(s.then_), g_and(f.guard, g_lit(pred_key(p.op_extra.op), kPredDom, kPredTrue)) });
                        work.push_back(
                          { ir.region(s.else_),
                            g_and(f.guard, g_lit(pred_key(p.op_extra.op), kPredDom, kPredFalse | kPredX)) });
                        break;
                    }
                    case Inst::Tag::Switch: {
                        const SwitchInfo             info      = ir.extra_data<SwitchInfo>(p.op_extra.extra);
                        const std::span<const Index> arm_words = ir.region(info.arms);
                        constexpr uint32_t           arm_len   = sizeof(SwitchArm) / sizeof(uint32_t);
                        const uint32_t               arms      = static_cast<uint32_t>(arm_words.size()) / arm_len;
                        const bool                   fits      = arms + 1 <= kMaxDom;
                        for (uint32_t a = 0; a < arms; ++a) {
                            const auto arm = ir.extra_data<SwitchArm>(
                              static_cast<ExtraIndex>(static_cast<uint32_t>(info.arms.start) + a * arm_len));
                            work.push_back(
                              { ir.region(arm.body),
                                fits ? g_and(f.guard,
                                             g_lit(switch_key(i), static_cast<uint8_t>(arms + 1), uint64_t{ 1 } << a))
                                     : f.guard });
                        }
                        work.push_back(
                          { ir.region(info.default_),
                            fits ? g_and(f.guard,
                                         g_lit(switch_key(i), static_cast<uint8_t>(arms + 1), uint64_t{ 1 } << arms))
                                 : f.guard });
                        break;
                    }
                    case Inst::Tag::Loop: {
                        const LoopInfo l = ir.extra_data<LoopInfo>(p.extra);
                        work.push_back({ ir.region(l.cond), f.guard });
                        work.push_back({ ir.region(l.body), f.guard });
                        work.push_back({ ir.region(l.step), f.guard });
                        break;
                    }
                    case Inst::Tag::NamedBlock: {
                        const BlockInfo b = ir.extra_data<BlockInfo>(p.extra);
                        work.push_back({ ir.region(b.body), f.guard });
                        break;
                    }
                    case Inst::Tag::Attempt:
                        work.push_back({ ir.region(ir.extra_data<AttemptInfo>(p.extra).body), f.guard });
                        break;
                    default:
                        break;
                }
            }
        }
    }

    // Whether an instruction's result is used whenever it runs, whatever its
    // users do with it: a store, a control op, anything with an effect.
    static bool is_root(Inst::Tag t) {
        switch (t) {
            case Inst::Tag::Load:
            case Inst::Tag::MemberSelect:
            case Inst::Tag::SelectLazy:
                return false;
            case Inst::Tag::Cond:
            case Inst::Tag::Switch:
            case Inst::Tag::Loop:
            case Inst::Tag::NamedBlock:
            case Inst::Tag::Break:
            case Inst::Tag::Continue:
                return true;
            default:
                return !tag_info(t).pure;
        }
    }

    void shape_and_places(const Ir& ir, BodyScan& out) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto      i = static_cast<Index>(k);
            const Inst::Tag t = ir.tag(i);
            if (t == Inst::Tag::Loop) {
                out.has_loop = true;
            }
            // A blocking or plain nonblocking write of a value. One with intra-assignment timing, a
            // nonblocking one that a force can hold and a copy are effects outside the shape, and
            // their places count as reads.
            const std::optional<ResolvedWrite> w     = u_.write_of(ir, i);
            const bool                         store = w && (w->blocking_value() || w->plain_nonblocking());
            // A write that can be dropped (LRM 10.6.2) reads what says so.
            if (w && w->hold) {
                w->hold->for_each_state([&](Signal s) { out.uncond.push_back(canon_[static_cast<uint32_t>(s)]); });
            }
            if (store) {
                const bool  nb   = w->when == WriteWhen::Nba;
                const Index root = lvalue_root(ir, w->place).root;
                if (ir.tag(root) == Inst::Tag::Signal) {
                    const uint32_t h = canon_[static_cast<uint32_t>(ir.payload(root).signal)];
                    (nb ? out.nb_writes : out.writes).push_back(h);
                } else if (ir.tag(root) != Inst::Tag::Local) {
                    out.comb_shape = false;
                }
                if (nb) {
                    out.comb_shape = false;
                }
            } else if (t != Inst::Tag::Load && t != Inst::Tag::MemberSelect && !tag_info(t).pure) {
                out.comb_shape = false;
            }
            ir.for_each_operand(i, [&](Index op) {
                if (ir.tag(op) != Inst::Tag::Signal && select_base(ir, op) == kNoIndex) {
                    return;
                }
                const bool place = (t == Inst::Tag::Load && op == ir.payload(i).unary) || (store && op == w->place) ||
                                   op == select_base(ir, i);
                if (!place) {
                    const Index root = lvalue_root(ir, op).root;
                    if (ir.tag(root) == Inst::Tag::Signal) {
                        out.uncond.push_back(canon_[static_cast<uint32_t>(ir.payload(root).signal)]);
                    }
                }
            });
        }
    }

    // The guard under which an instruction's result is used; "always" is kept as
    // a flag, since most values in a body are, and a guard is a vector of vectors.
    const Guard& need_of(uint32_t k) const {
        static const Guard always = g_true();
        return need_true_[k] != 0 ? always : need_[k];
    }

    void need_add(Index i, const Guard& g) {
        const auto k = static_cast<uint32_t>(i);
        if (need_true_[k] != 0 || g.is_false()) {
            return;
        }
        if (g.is_true()) {
            need_true_[k] = 1;
            need_[k]      = Guard{};
            return;
        }
        need_[k] = g_or(std::move(need_[k]), g);
        if (need_[k].is_true()) {
            need_true_[k] = 1;
            need_[k]      = Guard{};
        }
    }

    // Users come after their operands in creation order, a region-bearing
    // instruction after its regions, so one reverse sweep sees every user of a
    // value before the value.
    void propagate(const Ir& ir, uint32_t n) {
        for (uint32_t k = n; k-- > 0;) {
            const auto   i = static_cast<Index>(k);
            const Guard& g = is_root(ir.tag(i)) ? pg_[pg_of_[k]] : need_of(k);
            if (g.is_false()) {
                continue;
            }
            const Inst::Payload& p = ir.payload(i);
            switch (ir.tag(i)) {
                case Inst::Tag::Select: {
                    const Select s = ir.extra_data<Select>(p.op_extra.extra);
                    need_add(p.op_extra.op, g);
                    need_add(s.a, g_and(g, g_lit(select_key(p.op_extra.op), kPredDom, kPredTrue | kPredX)));
                    need_add(s.b, g_and(g, g_lit(select_key(p.op_extra.op), kPredDom, kPredFalse | kPredX)));
                    continue;
                }
                case Inst::Tag::SelectLazy: {
                    const SelectLazy s = ir.extra_data<SelectLazy>(p.op_extra.extra);
                    need_add(p.op_extra.op, g);
                    need_add(s.then_val, g_and(g, g_lit(pred_key(p.op_extra.op), kPredDom, kPredTrue)));
                    need_add(s.else_val, g_and(g, g_lit(pred_key(p.op_extra.op), kPredDom, kPredFalse | kPredX)));
                    continue;
                }
                case Inst::Tag::Loop: {
                    need_add(ir.extra_data<LoopInfo>(p.extra).pred, g);
                    continue;
                }
                default:
                    break;
            }
            ir.for_each_operand(i, [&](Index op) { need_add(op, g); });
        }
    }

    const Unit&                  u_;
    const std::vector<uint32_t>& canon_;
    std::vector<Guard>           pg_;
    std::vector<uint32_t>        pg_of_;
    std::vector<Guard>           need_;
    std::vector<uint8_t>         need_true_;
};

class Counts final : public HandleMapper {
public:
    explicit Counts(std::vector<uint32_t>& count)
      : count_(count) {}

    uint32_t map(HandleFamily family, uint32_t handle) override {
        if (family == HandleFamily::Signal || family == HandleFamily::Layout) {
            ++count_[handle];
        }
        return handle;
    }

private:
    std::vector<uint32_t>& count_;
};

bool body_dumps(const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        if (ir.tag(static_cast<Index>(k)) == Inst::Tag::DumpVars) {
            return true;
        }
    }
    return false;
}

} // namespace

uint8_t UnitDemand::process_need(uint32_t k) const {
    if (comb[k] == 0 || body[k].writes.empty()) {
        return kAlways;
    }
    uint8_t strongest = kUnread;
    for (const uint32_t h : body[k].writes) {
        strongest = std::max(strongest, tracked[h] != 0 ? cls[h] : kAlways);
    }
    return strongest;
}

// A reader whose own results are conditional needs only conditionally whatever it
// reads, and one whose results nothing needs, nothing.
uint8_t UnitDemand::read_need(uint32_t h, uint32_t k) const {
    const auto& w = writers[h];
    if (!w.empty() && w[0] == k) {
        return kUnread;
    }
    uint8_t    need = std::ranges::find(body[k].uncond, h) != body[k].uncond.end() ? kAlways : kUnread;
    const auto it   = body[k].need.find(h);
    if (it != body[k].need.end() && !it->second.is_false()) {
        const uint8_t pn = process_need(k);
        if (pn == kAlways) {
            need = std::max(need, it->second.is_true() ? kAlways : kCond);
        } else if (pn == kCond) {
            need = std::max(need, kCond);
        }
    }
    return need;
}

Scope scope_of(const Design& design) {
    Scope scope;
    for (const Unit& u : design.units) {
        for (const Process& p : u.processes) {
            scope.dumps = scope.dumps || body_dumps(p.ir);
        }
        for (const UnitFunction& f : u.functions) {
            scope.dumps = scope.dumps || (f.import == kLocal && body_dumps(f.fn.ir));
        }
        for (const Import& imp : u.imports) {
            if (imp.kind != Import::Kind::Port) {
                scope.imported.insert(imp.member);
            }
        }
    }
    scope.is_vif.assign(design.units.size(), 0);
    for (const Design::VifUnit& v : design.vif_units) {
        scope.is_vif[static_cast<uint32_t>(v.unit)] = 1;
    }
    return scope;
}

UnitDemand analyze_unit(const Design& design, uint32_t ui, const Scope& scope) {
    const Unit&           u  = design.units[ui];
    const auto            n  = static_cast<uint32_t>(u.signals.size());
    const auto            np = static_cast<uint32_t>(u.processes.size());
    std::vector<uint32_t> canon(n);
    for (uint32_t h = 0; h < n; ++h) {
        canon[h] = u.signals[h].alias == kLocal ? h : u.signals[h].alias;
    }

    // Everything a function names, and everything a monitor or a child's bound
    // port reaches, is read in a way a guard does not describe.
    std::vector<uint32_t> fn_named(n, 0);
    {
        Counts counts(fn_named);
        for (const UnitFunction& f : u.functions) {
            if (f.import == kLocal) {
                u.visit_handles(f.fn.ir, counts);
            }
        }
    }
    std::vector<uint8_t> child_bound(n, 0);
    for (const ChildSlot& c : u.children) {
        const Unit& cu = design.unit(c.unit);
        for (uint32_t b = 0; b < c.bindings.size(); ++b) {
            if (cu.bound_ports[b].kind == BoundPort::Kind::Signal) {
                child_bound[canon[c.bindings[b]]] = 1;
            }
        }
    }
    std::vector<uint8_t> monitored(n, 0);
    for (const AssertionMonitor& m : u.monitors) {
        monitored[canon[static_cast<uint32_t>(m.clock)]] = 1;
    }

    // Each process: what it needs of which signal, and whether it is a comb node.
    std::vector<BodyScan> body(np);
    std::vector<uint8_t>  comb(np, 0);
    Scanner               scanner(u, canon);
    for (uint32_t k = 0; k < np; ++k) {
        const Process& p = u.processes[k];
        scanner.scan(p.ir, body[k]);
        bool ok = body[k].comb_shape && body[k].nb_writes.empty() && p.activation == Activation::Always &&
                  !p.wait_events.empty() && !p.event_net;
        for (const WaitEvent& w : p.wait_events) {
            ok = ok && w.edge == Edge::Any && w.handle == kNoWaitHandle && w.inst == kNoWaitHandle;
        }
        if (ok) {
            // Read set within the sensitivity, a signal the body writes itself
            // excepted (it reads it after writing it).
            for (const auto& [h, g] : body[k].need) {
                const bool self = std::ranges::find(body[k].writes, h) != body[k].writes.end();
                const bool sens = std::ranges::any_of(
                  p.wait_events, [&](const WaitEvent& w) { return canon[static_cast<uint32_t>(w.signal)] == h; });
                ok = ok && (self || sens);
            }
            for (const uint32_t h : body[k].uncond) {
                const bool self = std::ranges::find(body[k].writes, h) != body[k].writes.end();
                const bool sens = std::ranges::any_of(
                  p.wait_events, [&](const WaitEvent& w) { return canon[static_cast<uint32_t>(w.signal)] == h; });
                ok = ok && (self || sens);
            }
        }
        comb[k] = ok ? 1 : 0;
    }

    // Writers per signal, and the signals something observes without reading: a
    // process that waits on one and never loads it.
    std::vector<std::vector<uint32_t>> writers(n);
    std::vector<uint8_t>               observed(n, 0);
    for (uint32_t k = 0; k < np; ++k) {
        for (const uint32_t h : body[k].writes) {
            writers[h].push_back(k);
        }
        for (const uint32_t h : body[k].nb_writes) {
            writers[h].push_back(k);
        }
        for (const WaitEvent& w : u.processes[k].wait_events) {
            const uint32_t h = canon[static_cast<uint32_t>(w.signal)];
            if (!body[k].need.contains(h) && std::ranges::find(body[k].uncond, h) == body[k].uncond.end() &&
                std::ranges::find(body[k].writes, h) == body[k].writes.end()) {
                observed[h] = 1;
            }
        }
    }

    // The signals whose demand is followed: a candidate is a value of the unit,
    // written by one combinational node and named by nothing a guard cannot
    // describe; a child-driven signal is one a child instance writes, which the
    // parent only reads. Every other signal a process writes counts as needed.
    std::vector<uint8_t> tracked(n, 0), cls(n, kUnread);
    uint32_t             other = 0;
    for (uint32_t h = 0; h < n; ++h) {
        const UnitSignal& s = u.signals[h];
        if (s.import != kLocal || s.alias != kLocal || s.dead || s.info.dir != SignalInfo::Direction::Internal ||
            scope.imported.contains(s.info.name) || fn_named[h] != 0 || monitored[h] != 0) {
            continue;
        }
        auto& w = writers[h];
        std::ranges::sort(w);
        w.erase(std::unique(w.begin(), w.end()), w.end());
        const bool driven_by_child = child_bound[h] != 0 && w.empty();
        const bool comb_value      = child_bound[h] == 0 && w.size() == 1 && comb[w[0]] != 0;
        if (driven_by_child || comb_value) {
            tracked[h] = 1;
        } else {
            ++other;
        }
    }

    std::vector<std::vector<uint32_t>> readers(n);
    for (uint32_t k = 0; k < np; ++k) {
        for (const auto& [h, g] : body[k].need) {
            readers[h].push_back(k);
        }
        for (const uint32_t h : body[k].uncond) {
            if (!body[k].need.contains(h)) {
                readers[h].push_back(k);
            }
        }
    }
    for (auto& r : readers) {
        std::ranges::sort(r);
        r.erase(std::unique(r.begin(), r.end()), r.end());
    }

    UnitDemand d{ .canon       = std::move(canon),
                  .body        = std::move(body),
                  .comb        = std::move(comb),
                  .tracked     = std::move(tracked),
                  .cls         = std::move(cls),
                  .child_bound = std::move(child_bound),
                  .writers     = std::move(writers),
                  .readers     = std::move(readers),
                  .other       = other };
    for (uint32_t round = 0, changed = 1; changed != 0; ++round) {
        assert(round <= 2 * n + 2 && "demand only rises, so the sweeps are bounded");
        changed = 0;
        for (uint32_t h = 0; h < n; ++h) {
            if (d.tracked[h] == 0) {
                continue;
            }
            uint8_t need = observed[h] != 0 ? kAlways : kUnread;
            for (const uint32_t k : d.readers[h]) {
                need = std::max(need, d.read_need(h, k));
                if (need == kAlways) {
                    break;
                }
            }
            if (need > d.cls[h]) {
                d.cls[h] = need;
                changed  = 1;
            }
        }
    }
    return d;
}

} // namespace clotho::ir::eager
