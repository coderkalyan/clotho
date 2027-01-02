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

#include <array>
#include <compare>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Ir.h"

namespace clotho::ir {

// Whether control never falls past `tag`: it returns from the body or ends the run. Of the
// opcodes that can leave a body, a `disable` goes to the end of a block that may be inside it,
// a remote one can fall through, and `$exit` in design code does nothing.
constexpr bool ends_body(Inst::Tag tag) {
    return tag_info(tag).leaves_body && tag != Inst::Tag::Disable && tag != Inst::Tag::DisableRemote &&
           tag != Inst::Tag::ProgramExit;
}

} // namespace clotho::ir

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
    // `kill` or `disable` ended the activation there), a call that can end the
    // run (it returned and the run goes on), the end of a region in an
    // `attempt` body (no check left the body) or an `attempt`.
    After,
    // Arrivals at the end of the named block `inst`, which a remote `disable` can
    // reach from outside the block's own flow.
    BlockEnd,
    // Entries to the loop `inst`, where the flow before it is not known.
    LoopEntry,
    // Executions reaching `inst`, where the flow before it is not known and a
    // branch the code generator adds at `inst` needs it (GenSite).
    Reach,
    // Executions of the body, counted outside it (`Body::entry_from`): nothing in
    // the body bumps this slot, and read_profile fills it.
    Entry,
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
    // The executions reaching each instruction that can host a GenSite, sorted.
    std::vector<std::pair<Index, Expr>> reach;
};

// Lay out `ir`'s probes. `may_end_run(i)` says whether the call `i` can end the run
// (a callee that reaches `$finish`), after which its caller does not go on.
// `hosts_gen(i)` says whether the code generator can add a branch at `i` (a GenSite),
// whose count of executions reaching `i` the layout then states. `may_drop(i)` says whether
// `i` is a write that the code generator runs only where nothing holds its variable (LRM
// 10.6): it is a branch whose first edge performs it. With
// `entry_counted`, the body's executions are counted outside it, as an `Entry`
// probe, so its start is a point whose count is known.
BodyLayout layout_body(const Ir&                         ir,
                       const std::function<bool(Index)>& may_end_run,
                       const std::function<bool(Index)>& hosts_gen,
                       const std::function<bool(Index)>& may_drop,
                       bool                              entry_counted = false);

// The executions reaching `inst` in `layout`, or null when it records none.
const Expr* find_reach(const BodyLayout& layout, Index inst);

// A branch the code generator adds while lowering `inst` on a fact the design's
// activity decides (a store's value changed, a wake bucket's edge happened), the
// `ordinal`th it adds there. Only its taken edge has a probe; the other is the
// executions reaching `inst` less that, exact when the branch runs once per
// execution of `inst` and an upper bound when a guard can skip it.
struct GenSite {
    Index    inst    = Index{ 0 };
    uint32_t ordinal = 0;
    // Owner-relative counter index of the taken edge.
    uint32_t slot = 0;
};

// The probe of `kind` at `inst` (edge `edge`), or null when there is none.
const Probe* find_probe(std::span<const Probe> probes, Index inst, ProbeKind kind, uint32_t edge = 0);

// The value of `e` for a body whose counters are `counters`.
uint64_t evaluate(const Expr& e, std::span<const uint64_t> counters);

// Every site's edge counts for a body whose counters are `counters`, parallel to
// `layout.sites`.
std::vector<std::vector<uint64_t>> edge_counts(const BodyLayout& layout, std::span<const uint64_t> counters);

// What a saved profile is checked against: changes whenever the body's probes or
// reported branches do, so counters saved from another version of a body are
// never read as this one's.
uint64_t fingerprint(const BodyLayout& layout);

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
    // The branches the code generator added, as it lowered them, and where each is.
    std::vector<GenSite>     gen;
    std::vector<std::string> gen_where;
    // With an `Entry` probe: the owner-relative counter that counts the body's
    // executions (the activations of the thunk group that runs it, which runs
    // every member from its start), copied into the Entry slot by read_profile.
    int64_t entry_from = -1;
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

// The counters of one run, parallel to `Map::owners` and each owner's counters,
// each body's `Entry` slot filled.
struct Profile {
    std::vector<std::vector<uint64_t>> counts;
};

// The profile of the counter arrays `arrays` (parallel to `map.owners`, each
// `owner.counters` long), as the code left them.
Profile read_profile(const Map& map, std::span<const uint64_t* const> arrays);

// The human-readable report of `profile` (see docs/design/feedback.md, "Report").
std::string format_report(const Map& map, const Profile& profile);

// The raw counters of a run, by owner and body, for a later compilation of the same
// design (`--feedback-save`, `--feedback-use`):
//
//   clotho-profile 0
//   body <owner symbol> <process|function> <ordinal> <fingerprint, hex> <n> <count> ...
//   gen <inst> <ordinal> <taken count>           (the body above's GenSites)
std::string format_profile(const Map& map, const Profile& profile);

// One body's counters as saved.
struct SavedBody {
    uint64_t              fingerprint = 0;
    std::vector<uint64_t> counts;
    // Taken counts of its GenSites, by (inst, ordinal).
    std::map<std::pair<uint32_t, uint32_t>, uint64_t> gen;
};

// A saved profile, by owner symbol and body.
struct SavedProfile {
    std::map<std::pair<std::string, BodyKey>, SavedBody> bodies;
};

// Read a format_profile text; nullopt, with the reason in `error`, when it is not one.
std::optional<SavedProfile> parse_profile(std::string_view text, std::string& error);

// What a profile says one body's branches did, for a compilation that lays the body
// out by it: each reported branch's edge counts by instruction, and each GenSite's
// taken and not-taken counts by (instruction, ordinal).
struct BodyWeights {
    std::map<uint32_t, std::vector<uint64_t>>                        sites;
    std::map<std::pair<uint32_t, uint32_t>, std::array<uint64_t, 2>> gen;
};

// The weights of every profiled body, by owner symbol and body key.
struct Weights {
    std::map<std::pair<std::string, BodyKey>, BodyWeights> bodies;
};

// The weights of a run's counters (an in-process recompile).
Weights weights_of(const Map& map, const Profile& profile);

// The weights a saved body gives a body laid out as `layout`; nullopt when the
// body changed since it was saved (its fingerprint differs).
std::optional<BodyWeights> weights_of(const BodyLayout& layout, const SavedBody& saved);

// The weights a saved profile gives the bodies of `map`, and how many it has a use for.
struct SavedWeights {
    Weights  weights;
    uint32_t used    = 0;
    uint32_t stale   = 0; // changed since
    uint32_t missing = 0; // not in the profile
};
SavedWeights weights_of(const Map& map, const SavedProfile& saved);

} // namespace clotho::ir::feedback
