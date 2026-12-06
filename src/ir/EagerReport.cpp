// describe_eager: the `--stat=eager` report (docs/design/eager-values.md). For
// each module unit, which values a combinational process stores that its readers
// need only on some paths. A report only: nothing here changes the design.

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "Analysis.h"
#include "Design.h"
#include "Ir.h"

namespace clotho::ir {
namespace {

// ---------------------------------------------------------------------------
// Guards
//
// A guard says on which paths a value is needed. It is a disjunction of terms;
// a term is a conjunction of literals; a literal says that one condition of the
// body (named by `key`) takes a value in `mask`. A condition has `dom` possible
// values: a predicate has three (false, true, unknown), because a ternary
// operator merges its arms when the predicate is x or z (LRM 11.4.11), so an
// unknown predicate needs both arms; a switch has one per arm and a default.
// Keeping the unknown value is what makes the guard exact for 4-state values.
//
// The empty term is true, and no term is false. A guard that outgrows its bounds
// becomes true: every consequence of "needed" is the conservative one.

constexpr uint32_t kMaxTerms = 32;
constexpr uint32_t kMaxLits  = 128;
constexpr uint32_t kMaxDom   = 64;

struct Lit {
    uint32_t key;
    uint8_t  dom;
    uint64_t mask;

    bool operator==(const Lit&) const = default;
};

using Term = std::vector<Lit>; // sorted by key, one literal per key, no full mask

struct Guard {
    std::vector<Term> terms;

    [[nodiscard]] bool is_false() const {
        return terms.empty();
    }
    [[nodiscard]] bool is_true() const {
        return std::ranges::any_of(terms, [](const Term& t) { return t.empty(); });
    }
};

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

// ---------------------------------------------------------------------------
// One body

// The value of a predicate: definitely false, definitely true, unknown.
constexpr uint8_t  kPredDom   = 3;
constexpr uint64_t kPredFalse = 1;
constexpr uint64_t kPredTrue  = 2;
constexpr uint64_t kPredX     = 4;

// Keys: a predicate by its value index, a switch by its own index.
constexpr uint32_t pred_key(Index i) {
    return static_cast<uint32_t>(i) * 2;
}
constexpr uint32_t switch_key(Index i) {
    return static_cast<uint32_t>(i) * 2 + 1;
}

struct BodyScan {
    // Canonical local signals stored by a blocking store / by a nonblocking one.
    std::vector<uint32_t> writes;
    std::vector<uint32_t> nb_writes;
    // Every instruction is a pure value op, a load, a store, a select or a
    // structured control op, and no store has a root other than a signal or a
    // frame local.
    bool comb_shape = true;
    bool has_loop   = false;
    // Per canonical signal: the guard under which the body needs the loads of it,
    // and how many loads there are.
    ankerl::unordered_dense::map<uint32_t, Guard>    need;
    ankerl::unordered_dense::map<uint32_t, uint32_t> loads;
    // Signals the body reads some way a guard cannot describe: through a side
    // table, or as a place used by something but a load, a store or a select.
    std::vector<uint32_t> uncond;
    uint32_t              insts = 0;
};

class Scanner {
public:
    explicit Scanner(const std::vector<uint32_t>& canon)
      : canon_(canon) {}

    void scan(const Ir& ir, BodyScan& out) {
        const uint32_t n = ir.inst_count();
        out.insts        = n;
        path_guard(ir, n);
        need_.assign(n, g_false());
        shape_and_places(ir, out);
        propagate(ir, n);
        for (uint32_t k = 0; k < n; ++k) {
            const auto i = static_cast<Index>(k);
            if (ir.tag(i) != Inst::Tag::Load || need_[k].is_false()) {
                continue;
            }
            const Index root = lvalue_root(ir, ir.payload(i).unary).root;
            if (ir.tag(root) != Inst::Tag::Signal) {
                continue;
            }
            const uint32_t h = canon_[static_cast<uint32_t>(ir.payload(root).signal)];
            auto [it, fresh] = out.need.try_emplace(h, g_false());
            it->second       = g_or(std::move(it->second), need_[k]);
            ++out.loads[h];
        }
    }

private:
    // The guard of the path to each instruction: every enclosing cond arm, switch
    // arm and lazy select arm. Loops, named blocks and the rest add nothing.
    void path_guard(const Ir& ir, uint32_t n) {
        pg_.assign(n, g_false());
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
            for (const Index i : f.region) {
                ++steps;
                assert(steps <= n && "an instruction is in one region");
                pg_[static_cast<uint32_t>(i)] = f.guard;
                const Inst::Payload& p        = ir.payload(i);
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
            case Inst::Tag::Store:
            case Inst::Tag::StoreNb:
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
            const bool store = t == Inst::Tag::Store || t == Inst::Tag::StoreNb;
            if (store) {
                const Index root = lvalue_root(ir, ir.payload(i).binary.l).root;
                if (ir.tag(root) == Inst::Tag::Signal) {
                    const uint32_t h = canon_[static_cast<uint32_t>(ir.payload(root).signal)];
                    (t == Inst::Tag::StoreNb ? out.nb_writes : out.writes).push_back(h);
                } else if (ir.tag(root) != Inst::Tag::Local) {
                    out.comb_shape = false;
                }
                if (t == Inst::Tag::StoreNb) {
                    out.comb_shape = false;
                }
            } else if (t != Inst::Tag::Load && t != Inst::Tag::MemberSelect && !tag_info(t).pure) {
                out.comb_shape = false;
            }
            ir.for_each_operand(i, [&](Index op) {
                if (ir.tag(op) != Inst::Tag::Signal && select_base(ir, op) == kNoIndex) {
                    return;
                }
                const bool place = (t == Inst::Tag::Load && op == ir.payload(i).unary) ||
                                   (store && op == ir.payload(i).binary.l) || op == select_base(ir, i);
                if (!place) {
                    const Index root = lvalue_root(ir, op).root;
                    if (ir.tag(root) == Inst::Tag::Signal) {
                        out.uncond.push_back(canon_[static_cast<uint32_t>(ir.payload(root).signal)]);
                    }
                }
            });
        }
    }

    void need_add(Index i, const Guard& g) {
        Guard& n = need_[static_cast<uint32_t>(i)];
        if (!g.is_false()) {
            n = g_or(std::move(n), g);
        }
    }

    // Users come after their operands in creation order, a region-bearing
    // instruction after its regions, so one reverse sweep sees every user of a
    // value before the value.
    void propagate(const Ir& ir, uint32_t n) {
        for (uint32_t k = n; k-- > 0;) {
            const auto i = static_cast<Index>(k);
            Guard      g = is_root(ir.tag(i)) ? pg_[k] : need_[k];
            if (g.is_false()) {
                continue;
            }
            const Inst::Payload& p = ir.payload(i);
            switch (ir.tag(i)) {
                case Inst::Tag::Select: {
                    const Select s = ir.extra_data<Select>(p.op_extra.extra);
                    need_add(p.op_extra.op, g);
                    need_add(s.a, g_and(g, g_lit(pred_key(p.op_extra.op), kPredDom, kPredTrue | kPredX)));
                    need_add(s.b, g_and(g, g_lit(pred_key(p.op_extra.op), kPredDom, kPredFalse | kPredX)));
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

    const std::vector<uint32_t>& canon_;
    std::vector<Guard>           pg_;
    std::vector<Guard>           need_;
};

// ---------------------------------------------------------------------------
// One unit

struct Totals {
    uint32_t cond = 0, always = 0, unread = 0, clocked = 0, child = 0, other = 0;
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

void report_unit(const Design&                                    design,
                 uint32_t                                         ui,
                 const ankerl::unordered_dense::set<std::string>& imported,
                 Totals&                                          total,
                 std::string&                                     out) {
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
                (void)f.fn.ir.rebased(counts);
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
    Scanner               scanner(canon);
    for (uint32_t k = 0; k < np; ++k) {
        const Process& p = u.processes[k];
        scanner.scan(p.ir, body[k]);
        bool ok = body[k].comb_shape && body[k].nb_writes.empty() && p.activation == Activation::Always &&
                  !p.wait_events.empty();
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
    constexpr uint8_t    kUnread = 0, kCond = 1, kAlways = 2;
    std::vector<uint8_t> tracked(n, 0), cls(n, kUnread);
    Totals               here;
    for (uint32_t h = 0; h < n; ++h) {
        const UnitSignal& s = u.signals[h];
        if (s.import != kLocal || s.alias != kLocal || s.dead || s.info.dir != SignalInfo::Direction::Internal ||
            imported.contains(s.info.name) || fn_named[h] != 0 || monitored[h] != 0) {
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
            ++here.other;
        }
    }
    // What a process's results are needed for: the strongest need of any signal it
    // writes. A process with an effect beyond its stores, or a store the report
    // does not follow, is needed whenever it runs.
    const auto process_need = [&](uint32_t k) -> uint8_t {
        if (comb[k] == 0 || body[k].writes.empty()) {
            return kAlways;
        }
        uint8_t strongest = kUnread;
        for (const uint32_t h : body[k].writes) {
            strongest = std::max(strongest, tracked[h] != 0 ? cls[h] : kAlways);
        }
        return strongest;
    };
    // What reader `k` makes of signal `h`: nothing, a conditional need, or an
    // unconditional one. A reader whose own results are conditional needs only
    // conditionally whatever it reads, and one whose results nothing needs, nothing.
    const auto read_need = [&](uint32_t h, uint32_t k) -> uint8_t {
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
    };
    for (uint32_t round = 0, changed = 1; changed != 0; ++round) {
        assert(round <= 2 * n + 2 && "demand only rises, so the sweeps are bounded");
        changed = 0;
        for (uint32_t h = 0; h < n; ++h) {
            if (tracked[h] == 0) {
                continue;
            }
            uint8_t need = observed[h] != 0 ? kAlways : kUnread;
            for (uint32_t k = 0; k < np && need < kAlways; ++k) {
                need = std::max(need, read_need(h, k));
            }
            if (need > cls[h]) {
                cls[h]  = need;
                changed = 1;
            }
        }
    }

    std::string lines;
    for (uint32_t h = 0; h < n; ++h) {
        if (tracked[h] == 0) {
            continue;
        }
        const UnitSignal& s = u.signals[h];
        if (cls[h] == kAlways) {
            ++here.always;
            continue;
        }
        if (cls[h] == kUnread) {
            ++here.unread;
            if (child_bound[h] == 0) {
                lines += std::format("eager:   unread {}  producer {} insts, loop={}\n",
                                     s.info.name,
                                     body[writers[h][0]].insts,
                                     body[writers[h][0]].has_loop ? 1 : 0);
            }
            continue;
        }
        bool     only_comb = true, chain = false;
        uint32_t terms = 0, sites = 0, procs = 0;
        for (uint32_t k = 0; k < np; ++k) {
            if (read_need(h, k) == kUnread) {
                continue;
            }
            ++procs;
            sites += body[k].loads.at(h);
            terms     = std::max(terms, static_cast<uint32_t>(body[k].need.at(h).terms.size()));
            only_comb = only_comb && comb[k] != 0;
            chain     = chain || process_need(k) == kCond;
        }
        if (child_bound[h] != 0) {
            ++here.child;
            lines += std::format("eager:   cond-child {}  sites {} in {} process(es), guard {} term(s)\n",
                                 s.info.name,
                                 sites,
                                 procs,
                                 terms);
            continue;
        }
        ++(only_comb ? here.cond : here.clocked);
        lines +=
          std::format("eager:   {} {}  producer {} insts, loop={}, sites {} in {} process(es), guard {} term(s), "
                      "chain={}\n",
                      only_comb ? "cond" : "cond-clocked",
                      s.info.name,
                      body[writers[h][0]].insts,
                      body[writers[h][0]].has_loop ? 1 : 0,
                      sites,
                      procs,
                      terms,
                      chain ? 1 : 0);
    }

    out += std::format("eager: unit {}: {} conditional, {} always, {} unread, {} clocked-conditional, {} child-bound "
                       "conditional, {} not analysed\n",
                       u.def_name,
                       here.cond,
                       here.always,
                       here.unread,
                       here.clocked,
                       here.child,
                       here.other);
    out += lines;
    total.cond += here.cond;
    total.always += here.always;
    total.unread += here.unread;
    total.clocked += here.clocked;
    total.child += here.child;
    total.other += here.other;
}

} // namespace

std::string describe_eager(const Design& design) {
    for (const Unit& u : design.units) {
        for (const Process& p : u.processes) {
            if (body_dumps(p.ir)) {
                return "eager: not reported, the design dumps and a dump reads every signal\n";
            }
        }
        for (const UnitFunction& f : u.functions) {
            if (f.import == kLocal && body_dumps(f.fn.ir)) {
                return "eager: not reported, the design dumps and a dump reads every signal\n";
            }
        }
    }
    ankerl::unordered_dense::set<std::string> imported;
    for (const Unit& u : design.units) {
        for (const Import& imp : u.imports) {
            if (imp.kind != Import::Kind::Port) {
                imported.insert(imp.member);
            }
        }
    }
    std::vector<uint8_t> is_vif(design.units.size(), 0);
    for (const UnitId v : design.vif_units) {
        is_vif[static_cast<uint32_t>(v)] = 1;
    }
    std::string out;
    Totals      total;
    for (uint32_t ui = 0; ui < design.units.size(); ++ui) {
        if (design.units[ui].kind == UnitKind::Module && is_vif[ui] == 0) {
            report_unit(design, ui, imported, total, out);
        }
    }
    out += std::format("eager: design: {} conditional, {} always, {} unread, {} clocked-conditional, {} child-bound "
                       "conditional, {} not analysed\n",
                       total.cond,
                       total.always,
                       total.unread,
                       total.clocked,
                       total.child,
                       total.other);
    return out;
}

} // namespace clotho::ir
