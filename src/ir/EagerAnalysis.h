// The demand analysis behind `--stat=eager` and `sink_eager`
// (docs/design/eager-values.md): which values a combinational process stores that
// the readers need only on some paths, and under what guard.

#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "Design.h"
#include "Ir.h"

namespace clotho::ir::eager {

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

constexpr uint32_t kMaxDom = 64;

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

// The value of a predicate: definitely false, definitely true, unknown.
constexpr uint8_t  kPredDom   = 3;
constexpr uint64_t kPredFalse = 1;
constexpr uint64_t kPredTrue  = 2;
constexpr uint64_t kPredX     = 4;

// What a literal's condition is, and the instruction that computes it. A key names
// a condition by the instruction index of its value in the body the guard belongs
// to, times four, plus its kind: the predicate of a cond or a lazy select, the
// instruction of a switch, or the predicate of a `?:`. Kept apart because the
// first admits only a definite value (an unknown predicate takes the else side,
// LRM 12.4) and the last needs both arms for an unknown one (LRM 11.4.11).
enum class KeyKind : uint8_t { Pred = 0, Switch = 1, Select = 2 };

constexpr uint32_t make_key(Index i, KeyKind kind) {
    return static_cast<uint32_t>(i) * 4 + static_cast<uint32_t>(kind);
}
constexpr uint32_t pred_key(Index i) {
    return make_key(i, KeyKind::Pred);
}
constexpr uint32_t switch_key(Index i) {
    return make_key(i, KeyKind::Switch);
}
constexpr uint32_t select_key(Index i) {
    return make_key(i, KeyKind::Select);
}
constexpr KeyKind key_kind(uint32_t key) {
    return static_cast<KeyKind>(key & 3);
}
constexpr Index key_value(uint32_t key) {
    return static_cast<Index>(key / 4);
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

// What a value needs: nothing, only on some paths, or whenever its readers run.
inline constexpr uint8_t kUnread = 0, kCond = 1, kAlways = 2;

// The demand of one module unit, per canonical signal handle and per process.
struct UnitDemand {
    std::vector<uint32_t> canon;
    std::vector<BodyScan> body;
    // A process is a combinational node: an always process with a static,
    // level-only sensitivity list and a pure body.
    std::vector<uint8_t> comb;
    // A signal whose demand is followed (a candidate or a child-driven signal),
    // its class, and whether a child instance's port is bound to it.
    std::vector<uint8_t>               tracked;
    std::vector<uint8_t>               cls;
    std::vector<uint8_t>               child_bound;
    std::vector<std::vector<uint32_t>> writers;
    // Per canonical signal, the processes that load it or read it in a way a guard
    // does not describe, in ascending order. Everything that asks who reads a
    // signal goes through this, not through a sweep of every process.
    std::vector<std::vector<uint32_t>> readers;
    // Internal signals the report does not follow.
    uint32_t other = 0;

    // What a process's results are needed for: the strongest need of any signal
    // it writes. A process with an effect beyond its stores, or a store the
    // analysis does not follow, is needed whenever it runs.
    [[nodiscard]] uint8_t process_need(uint32_t k) const;
    // What reader `k` makes of signal `h`: nothing, a conditional need, or an
    // unconditional one.
    [[nodiscard]] uint8_t read_need(uint32_t h, uint32_t k) const;
};

// What the whole design says about a unit's signals, which no unit sees alone.
struct Scope {
    // A dump reads every signal; nothing is analysed when the design has one.
    bool dumps = false;
    // Names other units import: read or written from outside their unit.
    ankerl::unordered_dense::set<std::string> imported;
    std::vector<uint8_t>                      is_vif;
};

Scope scope_of(const Design& design);

// The demand of module unit `ui`. `design` after alias_copies,
// remove_unread_processes and prune_self_waits.
UnitDemand analyze_unit(const Design& design, uint32_t ui, const Scope& scope);

} // namespace clotho::ir::eager
