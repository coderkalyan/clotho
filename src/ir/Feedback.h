#pragma once

// Profile feedback: what a run observes about the code it executes, recorded
// against Clotho IR so any tier or code generator can produce and consume it
// (docs/design/feedback.md).
//
// The split is the one every profile-guided compiler makes: the generated code
// bumps raw counters, and a map built at compile time says what each counter
// means. Here the map is keyed by IR, never by machine code or LLVM IR: a site is
// (owner, body, instruction index). The IR is frozen and `flatten` keeps
// instruction indices, so a key is the same in every instance of a definition and
// in every compilation of it.
//
// Today the only feedback is branch directions: one counter per edge of each
// data-dependent branch.

#include <compare>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "Ir.h"

namespace clotho::ir::feedback {

// A branch instruction the feedback counts, and the meaning of its edges.
enum class BranchKind : uint8_t {
    // `cond` (an `if`, a link of a case chain): edge 0 the then region, 1 the else.
    Cond,
    // `select_lazy` (`&&`, `||`, `->`, a `?:` with an unsafe arm): 0 then, 1 else.
    Select,
    // `loop`: 0 the predicate held and the body runs, 1 it failed and the loop
    // exits. Entering the body of a do-while before its first test, and leaving by
    // `break`, are not edges of the test.
    Loop,
    // `switch`: edge k < arms is arm k, edge `arms` the default region.
    Switch,
};

// One counted branch of a body.
struct BranchSite {
    Index      inst = Index{ 0 };
    BranchKind kind = BranchKind::Cond;
    // Body-relative index of its first edge counter; its edges follow.
    uint32_t first = 0;
    uint32_t edges = 0;
};

// The counted branches of `ir`, in instruction order, their counters numbered
// from 0. A pure function of the body, so every instance and every compilation
// of it agree. A `cond` the frontend marks unlikely is a check rare by
// construction (a violation, a failed bound) and is not counted.
std::vector<BranchSite> branch_sites(const Ir& ir);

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
    uint32_t                base = 0;
    std::vector<BranchSite> sites;
    // Where each site is, parallel to `sites`.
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

// The site of `inst` in `sites` (sorted by instruction), or null when that
// instruction is not counted.
const BranchSite* find_site(std::span<const BranchSite> sites, Index inst);

// The human-readable report of `profile` (see docs/design/feedback.md, "Report").
std::string format_report(const Map& map, const Profile& profile);

} // namespace clotho::ir::feedback
