#pragma once

// Profile feedback: what a run observes about the code it executes, recorded
// against Clotho IR so any tier or code generator can produce and consume it
// (docs/design/feedback.md).
//
// The split is the one every profile-guided compiler makes: the generated code
// bumps raw counters (probes), and a map built at compile time says what each
// counter means. Here the map is keyed by IR, never by machine code or LLVM IR: a
// site is (owner, body, instruction index). The IR is frozen and `flatten` keeps
// instruction indices, so a key is the same in every instance of a definition and
// in every compilation of it.
//
// Today the only feedback is branch directions. Not every edge has a probe:
// control flow is structured, so most edges are the difference of counts the
// body already has (flow conservation), and the map states every edge's count as
// a sum of counters.

#include <compare>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "Ir.h"

namespace clotho::ir::feedback {

// A branch instruction the feedback reports, and the meaning of its edges.
enum class BranchKind : uint8_t {
    // `cond` (an `if`, a link of a case chain): edge 0 the then region, 1 the else.
    Cond,
    // A `cond` the frontend marks unlikely: a check that fails rarely by
    // construction (a violation, a failed bound). Edges as `Cond`.
    Check,
    // `select_lazy` (`&&`, `||`, `->`, a `?:` with an unsafe arm): 0 then, 1 else.
    Select,
    // `loop`: 0 the predicate held and the body runs, 1 it failed and the loop
    // exits. Entering the body of a do-while before its first test, and leaving by
    // `break`, are not edges of the test.
    Loop,
    // `switch`: edge k < arms is arm k, edge `arms` the default region.
    Switch,
};

// What a probe counts.
enum class ProbeKind : uint8_t {
    // Edge `edge` of the branch at `inst`.
    Edge,
    // Executions that continue past `inst`: an op that can park (it resumed, and no
    // `kill` or `disable` ended the activation there), or a call that can end the
    // run (it returned and the run goes on).
    After,
    // Arrivals at the end of the named block `inst`, which a remote `disable` can
    // reach from outside the block's own flow.
    BlockEnd,
    // Entries to the loop `inst`, where the flow before it is not known.
    LoopEntry,
};

// One counter of a body, and the point in the code that bumps it.
struct Probe {
    Index     inst = Index{ 0 };
    ProbeKind kind = ProbeKind::Edge;
    uint32_t  edge = 0;
    // Body-relative counter index.
    uint32_t slot = 0;
};

// A count as a sum of a body's counters, each with a coefficient.
struct Term {
    uint32_t slot  = 0;
    int64_t  coeff = 0;
};
using Expr = std::vector<Term>;

// One reported branch of a body: the count of each edge.
struct BranchSite {
    Index             inst = Index{ 0 };
    BranchKind        kind = BranchKind::Cond;
    std::vector<Expr> edges;
};

// Where a body's probes go and what its branches' edges come to. A pure function
// of the body (and of which calls can end the run), so every instance and every
// compilation of it agree.
struct BodyLayout {
    // Sorted by (inst, kind, edge).
    std::vector<Probe> probes;
    // In instruction order.
    std::vector<BranchSite> sites;
};

// Lay out `ir`'s probes. `may_end_run(i)` says whether the call `i` can end the run
// (a callee that reaches `$finish`), after which its caller does not go on.
BodyLayout layout_body(const Ir& ir, const std::function<bool(Index)>& may_end_run);

// The probe of `kind` at `inst` (edge `edge`), or null when there is none.
const Probe* find_probe(std::span<const Probe> probes, Index inst, ProbeKind kind, uint32_t edge = 0);

// The value of `e` for a body whose counters are `counters`.
uint64_t evaluate(const Expr& e, std::span<const uint64_t> counters);

// A body of an owner: a process or a subroutine, by an ordinal local to the owner.
struct BodyKey {
    enum class Kind : uint8_t { Process, Function };
    Kind     kind    = Kind::Process;
    uint32_t ordinal = 0;

    auto operator<=>(const BodyKey&) const = default;
};

struct Body {
    BodyKey key;
    // Where the body is, "<file>:<line>:<col>".
    std::string where;
    // Owner-relative index of its first counter.
    uint32_t   base = 0;
    BodyLayout layout;
    // Where each site is, parallel to `layout.sites`.
    std::vector<std::string> site_where;
};

// The unit of storage: one array of 64-bit counters, named by `symbol`, shared by
// every instance whose code the owner holds.
struct Owner {
    std::string       symbol;
    uint32_t          counters = 0;
    std::vector<Body> bodies;
};

// What every counter of a compiled design means.
struct Map {
    std::vector<Owner> owners;
};

// The counters of one run, parallel to `Map::owners` and each owner's counters.
struct Profile {
    std::vector<std::vector<uint64_t>> counts;
};

// The human-readable report of `profile` (see docs/design/feedback.md, "Report").
std::string format_report(const Map& map, const Profile& profile);

} // namespace clotho::ir::feedback
