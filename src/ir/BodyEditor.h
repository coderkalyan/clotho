// BodyEditor: extend a built process body, for the passes over a unit that
// rewrite what a process does (sink_eager). A built `Ir` is immutable; the editor
// copies its columns, appends instructions, and builds the body again. Every
// instruction the body had keeps its index, so what a pass learned about it
// (a guard's literals name instruction indices) stays true of the edited body.

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "Ir.h"

namespace clotho::ir {

class BodyEditor {
public:
    // `pool` is the design's, for the constants the edit makes.
    BodyEditor(const Ir& body, InternPool& pool);

    // Copy value `v` of `src` into the body, with everything it computes from,
    // when that is a pure expression over constants and loads of whole signals
    // (the comparisons, logical and bitwise operators, reductions, width
    // conversions, concatenation and replication). Returns the copy's index, or
    // nothing and no change when `v` is anything else. The signals the copy loads
    // are added to `loaded`.
    [[nodiscard]] std::optional<Index> copy_value(const Ir& src, Index v, std::vector<Signal>& loaded);

    // `a && b` and `a || b` of two 1-bit predicates, as new instructions.
    Index logic_and(Index a, Index b);
    Index logic_or(Index a, Index b);

    // The value of a whole signal, `!a`, as new instructions.
    Index load_signal(Signal s);
    Index logic_not(Index a);
    // `$isunknown(a)`, a definite 1-bit.
    Index is_unknown(Index a);

    // `value === key`: a definite 1-bit, 1 only when `value`, `width` bits wide and
    // 4-state or not, is exactly `key`.
    Index case_equal(Index value, uint32_t width, bool four_state, uint64_t key);

    // The body with every statement it had run only when predicate `open` is a
    // definite 1 (LRM 12.4): the copied instructions, then `flag = 1`, then one
    // `cond` around the original statements. `flag` is a 1-bit signal that starts
    // at 0 and says the process has been activated. Ends the edit.
    [[nodiscard]] Ir guard(Index open, Signal flag) &&;

    // The body with `flag = 1` before the statements it had. Ends the edit.
    [[nodiscard]] Ir prefixed(Signal flag) &&;

private:
    std::array<Index, 3> set_flag(Signal flag);
    Index                emit(Inst::Tag tag, const Inst::Payload& payload, SourceLoc loc);

    const Ir*                  base_;
    InternPool*                pool_;
    std::vector<Inst::Tag>     tags_;
    std::vector<Inst::Payload> payloads_;
    std::vector<SourceLoc>     locs_;
    std::vector<uint32_t>      extra_;
    // The instructions appended so far, in the order they run.
    std::vector<Index> added_;
    // A value of a source body, by (body, index), already copied.
    struct Key {
        const Ir* ir;
        uint32_t  index;
        bool      operator==(const Key&) const = default;
    };
    struct KeyHash {
        size_t operator()(const Key& k) const {
            return std::hash<const void*>{}(k.ir) * 31 + k.index;
        }
    };
    ankerl::unordered_dense::map<Key, Index, KeyHash> copied_;
};

} // namespace clotho::ir
