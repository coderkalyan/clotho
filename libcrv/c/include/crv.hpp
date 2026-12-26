// SPDX-License-Identifier: MIT

// C++20 interface of libcrv, over crv.h. It uses neither exceptions nor RTTI. The
// methods are those of the Rust library, where each operator is described; `not`,
// `and`, `or` and `xor` are keywords of C++ and have an underscore appended.

#ifndef CRV_HPP
#define CRV_HPP

#include "crv.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace crv {

// An expression of the Builder that returned it.
using Expr = CrvExpr;
// The position of the variable's value in a call, and the variable as an operand.
using Variable = CrvVariable;

// A group of constraints; its number is the position of its flag in a call.
struct BlockId {
  std::uint32_t index;
};

// A constraint, as an invalid one is reported.
struct ConstraintId {
  std::uint32_t index;
};

// One item of a distribution: `[low:high] := weight`, `[low:high] :/ weight` or
// `default :/ weight`. A single value is a range with `low` equal to `high`.
using DistItem = CrvDistItem;
inline DistItem per_value(Expr low, Expr high, Expr weight) {
  return {CRV_DIST_KIND_PER_VALUE, low, high, weight};
}
inline DistItem per_range(Expr low, Expr high, Expr weight) {
  return {CRV_DIST_KIND_PER_RANGE, low, high, weight};
}
inline DistItem default_item(Expr weight) {
  return {CRV_DIST_KIND_DEFAULT, {}, {}, weight};
}

using Range = CrvRange;
using SignedRange = CrvSignedRange;

// What a call says about one variable.
using Value = CrvValue;
inline constexpr Value random_value{CRV_VALUE_KIND_RANDOM, 0};
inline constexpr Value error_value{CRV_VALUE_KIND_ERROR, 0};
constexpr Value known(std::uint64_t value) { return {CRV_VALUE_KIND_KNOWN, value}; }

enum class Status : std::uint32_t {
  Solved = CRV_STATUS_SOLVED,
  NoSolution = CRV_STATUS_NO_SOLUTION,
  InvalidConstraint = CRV_STATUS_INVALID_CONSTRAINT,
  LimitReached = CRV_STATUS_LIMIT_REACHED,
  InternalError = CRV_STATUS_INTERNAL_ERROR,
  CircularOrder = CRV_STATUS_CIRCULAR_ORDER,
  InvalidDisable = CRV_STATUS_INVALID_DISABLE,
};

// A model that a Solver has been given.
struct ModelId {
  std::uint32_t index;
};

// Makes a variable of a part the same as one of an earlier part or an earlier one of
// its own; see crv.h.
using Link = CrvLink;
// One of the models that a call solves together, with the call's values for it. It
// refers to the arrays, which have to be there during the call.
using Part = CrvPart;
// What a randc variable keeps between calls, {} before its first draw, and the variable
// of a call that it belongs to: {part, variable, &state}.
using CycleState = CrvCycleState;
using Cycle = CrvCycle;

// `values` has one element per variable of the model and `enabled` one per block.
inline Part part(ModelId model, std::span<const Value> values,
                 std::span<const std::uint8_t> enabled,
                 std::span<const Link> links = {}) {
  return {model.index,    values.data(),  values.size(), enabled.data(),
          enabled.size(), links.data(),   links.size()};
}

struct SolveResult {
  Status status;
  // The part with the invalid constraint, the circular order or the invalid
  // `disable soft`, for those statuses.
  std::uint32_t part;
  // The invalid constraint of that part, for that status.
  ConstraintId constraint;
  // If solved, one value per variable of each part, those of the first part first,
  // valid until the next call on the solver.
  std::span<const std::uint64_t> values;
  // For a circular order, a block of that part with an ordering on the cycle; for an
  // invalid `disable soft`, the block that has it.
  BlockId block;
  // If solved, why the values may be drawn with other probabilities than asked
  // for, as crv_solver_approximate_cause says it: 0 if they are exact. They are legal
  // in any case.
  std::uint32_t approximate;
};

// The bytes of a model, or why the builder cannot be used.
struct Finished {
  std::optional<std::vector<std::uint8_t>> model;
  std::string error;
};

namespace detail {

struct Free {
  void operator()(CrvBuilder *builder) const { crv_builder_free(builder); }
  void operator()(CrvSolver *solver) const { crv_solver_free(solver); }
};

// No `default`, so that a compiler reports a status that is missing here.
inline Status status(CrvStatus status) {
  switch (status) {
  case CRV_STATUS_SOLVED:
    return Status::Solved;
  case CRV_STATUS_NO_SOLUTION:
    return Status::NoSolution;
  case CRV_STATUS_INVALID_CONSTRAINT:
    return Status::InvalidConstraint;
  case CRV_STATUS_LIMIT_REACHED:
    return Status::LimitReached;
  case CRV_STATUS_CIRCULAR_ORDER:
    return Status::CircularOrder;
  case CRV_STATUS_INVALID_DISABLE:
    return Status::InvalidDisable;
  case CRV_STATUS_INTERNAL_ERROR:
    break;
  }
  return Status::InternalError;
}

} // namespace detail

// Makes a model. A wrong argument breaks the builder: later calls do nothing, finish
// gives the message, and error() tells after which call it arose.
class Builder {
public:
  Builder() : handle_(crv_builder_new()) {}

  Variable variable(std::uint32_t width) {
    return crv_builder_variable(get(), width);
  }
  Variable variable_in(std::uint32_t width, std::span<const Range> ranges) {
    return crv_builder_variable_in(get(), width, ranges.data(), ranges.size());
  }
  Expr constant(std::uint32_t width, std::uint64_t value) {
    return crv_builder_constant(get(), width, value);
  }
  BlockId block() { return {crv_builder_block(get())}; }
  // `condition` has to hold while the block is enabled.
  ConstraintId constraint(BlockId block, Expr condition) {
    return {crv_builder_constraint(get(), block.index, condition)};
  }

  Expr not_(Expr value) { return unary(CRV_UNARY_NOT, value); }
  Expr logical_not(Expr value) { return unary(CRV_UNARY_LOGICAL_NOT, value); }

  Expr add(Expr l, Expr r) { return binary(CRV_BINARY_ADD, l, r); }
  Expr subtract(Expr l, Expr r) { return binary(CRV_BINARY_SUBTRACT, l, r); }
  Expr multiply(Expr l, Expr r) { return binary(CRV_BINARY_MULTIPLY, l, r); }
  Expr divide_unsigned(Expr l, Expr r) {
    return binary(CRV_BINARY_DIVIDE_UNSIGNED, l, r);
  }
  Expr remainder_unsigned(Expr l, Expr r) {
    return binary(CRV_BINARY_REMAINDER_UNSIGNED, l, r);
  }
  Expr divide_signed(Expr l, Expr r) { return binary(CRV_BINARY_DIVIDE_SIGNED, l, r); }
  Expr remainder_signed(Expr l, Expr r) {
    return binary(CRV_BINARY_REMAINDER_SIGNED, l, r);
  }
  Expr and_(Expr l, Expr r) { return binary(CRV_BINARY_AND, l, r); }
  Expr or_(Expr l, Expr r) { return binary(CRV_BINARY_OR, l, r); }
  Expr xor_(Expr l, Expr r) { return binary(CRV_BINARY_XOR, l, r); }
  Expr shift_left(Expr value, Expr amount) {
    return binary(CRV_BINARY_SHIFT_LEFT, value, amount);
  }
  Expr shift_right(Expr value, Expr amount) {
    return binary(CRV_BINARY_SHIFT_RIGHT, value, amount);
  }
  Expr shift_right_signed(Expr value, Expr amount) {
    return binary(CRV_BINARY_SHIFT_RIGHT_SIGNED, value, amount);
  }
  Expr concat(Expr high, Expr low) { return binary(CRV_BINARY_CONCAT, high, low); }
  Expr equal(Expr l, Expr r) { return binary(CRV_BINARY_EQUAL, l, r); }
  Expr not_equal(Expr l, Expr r) { return binary(CRV_BINARY_NOT_EQUAL, l, r); }
  Expr less(Expr l, Expr r) { return binary(CRV_BINARY_LESS, l, r); }
  Expr less_signed(Expr l, Expr r) { return binary(CRV_BINARY_LESS_SIGNED, l, r); }
  Expr less_equal(Expr l, Expr r) { return binary(CRV_BINARY_LESS_EQUAL, l, r); }
  Expr less_equal_signed(Expr l, Expr r) {
    return binary(CRV_BINARY_LESS_EQUAL_SIGNED, l, r);
  }
  Expr logical_and(Expr l, Expr r) { return binary(CRV_BINARY_LOGICAL_AND, l, r); }
  Expr logical_or(Expr l, Expr r) { return binary(CRV_BINARY_LOGICAL_OR, l, r); }
  Expr implies(Expr l, Expr r) { return binary(CRV_BINARY_IMPLIES, l, r); }
  Expr equivalent(Expr l, Expr r) { return binary(CRV_BINARY_EQUIVALENT, l, r); }

  Expr zero_extend(Expr value, std::uint32_t width) {
    return resize(CRV_RESIZE_ZERO_EXTEND, value, width);
  }
  Expr sign_extend(Expr value, std::uint32_t width) {
    return resize(CRV_RESIZE_SIGN_EXTEND, value, width);
  }
  Expr truncate(Expr value, std::uint32_t width) {
    return resize(CRV_RESIZE_TRUNCATE, value, width);
  }

  Expr select(Expr condition, Expr then, Expr otherwise) {
    return crv_builder_select(get(), condition, then, otherwise);
  }
  Expr inside(Expr value, std::span<const Range> ranges) {
    return crv_builder_inside(get(), value, ranges.data(), ranges.size());
  }
  Expr inside_signed(Expr value, std::span<const SignedRange> ranges) {
    return crv_builder_inside_signed(get(), value, ranges.data(), ranges.size());
  }
  Expr table(Expr index, std::uint32_t width, std::span<const std::uint64_t> entries) {
    return crv_builder_table(get(), index, width, entries.data(), entries.size());
  }
  Expr count_ones(Expr value, std::uint32_t width) {
    return crv_builder_count_ones(get(), value, width);
  }
  Expr unique(std::span<const Expr> operands) {
    return crv_builder_unique(get(), operands.data(), operands.size());
  }
  Expr sum(std::uint32_t width, std::span<const Expr> operands) {
    return crv_builder_sum(get(), width, operands.data(), operands.size());
  }

  // `solve before`: while `block` is enabled, the variables of `before` are solved
  // before those of `after`. It changes how likely each solution is, never which
  // values are solutions.
  void solve_before(BlockId block, std::span<const Variable> before,
                    std::span<const Variable> after) {
    crv_builder_solve_before(get(), block.index, before.data(), before.size(),
                             after.data(), after.size());
  }

  // `expr dist { items }`, under `guard` if there is one.
  ConstraintId dist(BlockId block, Expr expr, std::span<const DistItem> items,
                    std::optional<Expr> guard = std::nullopt) {
    return {crv_builder_dist(get(), block.index, guard ? &*guard : nullptr, expr,
                             items.data(), items.size())};
  }
  ConstraintId dist_signed(BlockId block, Expr expr, std::span<const DistItem> items,
                           std::optional<Expr> guard = std::nullopt) {
    return {crv_builder_dist_signed(get(), block.index, guard ? &*guard : nullptr, expr,
                                    items.data(), items.size())};
  }

  // `soft guard -> condition`; a constraint made later has a higher priority.
  ConstraintId soft(BlockId block, Expr condition,
                    std::optional<Expr> guard = std::nullopt) {
    return {crv_builder_soft(get(), block.index, guard ? &*guard : nullptr, condition)};
  }
  ConstraintId soft_dist(BlockId block, Expr expr, std::span<const DistItem> items,
                         std::optional<Expr> guard = std::nullopt) {
    return {crv_builder_soft_dist(get(), block.index, guard ? &*guard : nullptr, expr,
                                  items.data(), items.size())};
  }
  ConstraintId soft_dist_signed(BlockId block, Expr expr,
                                std::span<const DistItem> items,
                                std::optional<Expr> guard = std::nullopt) {
    return {crv_builder_soft_dist_signed(get(), block.index,
                                         guard ? &*guard : nullptr, expr,
                                         items.data(), items.size())};
  }
  // `disable soft` of each of `variables`.
  void disable_soft(BlockId block, std::span<const Variable> variables,
                    std::optional<Expr> guard = std::nullopt) {
    crv_builder_disable_soft(get(), block.index, guard ? &*guard : nullptr,
                             variables.data(), variables.size());
  }

  // Why the builder cannot be used, or null if it can. The text is valid while the
  // builder lives.
  const char *error() const { return crv_builder_error(handle_.get()); }

  // Leaves the builder empty.
  Finished finish() {
    CrvBytes bytes{};
    const bool ok = crv_builder_finish(get(), &bytes);
    Finished finished;
    if (ok) {
      finished.model.emplace(bytes.data, bytes.data + bytes.length);
    } else {
      finished.error.assign(reinterpret_cast<const char *>(bytes.data), bytes.length);
    }
    crv_bytes_free(bytes);
    return finished;
  }

private:
  CrvBuilder *get() { return handle_.get(); }
  Expr unary(CrvUnary op, Expr value) { return crv_builder_unary(get(), op, value); }
  Expr binary(CrvBinary op, Expr left, Expr right) {
    return crv_builder_binary(get(), op, left, right);
  }
  Expr resize(CrvResize op, Expr value, std::uint32_t width) {
    return crv_builder_resize(get(), op, value, width);
  }

  std::unique_ptr<CrvBuilder, detail::Free> handle_;
};

// Draws values that satisfy the constraints of models. One thread at a time.
class Solver {
public:
  Solver() : handle_(crv_solver_new()) {}

  // Empty if the solver cannot be used; error() says why. Bytes that are not those of
  // a model make it so.
  std::optional<ModelId> add(std::span<const std::uint8_t> model) {
    ModelId id{};
    if (!crv_solver_add(handle_.get(), model.data(), model.size(), &id.index)) {
      return std::nullopt;
    }
    return id;
  }

  // Solves the parts together. `random` is a function object or a function pointer
  // that returns 64 uniform random bits. It must not use the solver, and an exception
  // from it ends the program.
  template <class Random>
  SolveResult solve(std::span<const Part> parts, Random &&random) {
    CrvResult result;
    crv_solver_solve(handle_.get(), parts.data(), parts.size(), next<Random>, state(random),
                     &result);
    return of(result, result.approximate ? crv_solver_approximate_cause(handle_.get()) : 0);
  }

  // Draws the next values of the cycles of randc variables, which are solved before the
  // others, and updates them (crv_solver_cycle). `random` as for `solve`.
  template <class Random>
  SolveResult cycle(std::span<const Part> parts, std::span<const Cycle> cycles,
                    Random &&random) {
    CrvResult result;
    crv_solver_cycle(handle_.get(), parts.data(), parts.size(), cycles.data(), cycles.size(),
                     next<Random>, state(random), &result);
    return of(result, 0);
  }

  // Why the solver cannot be used, or null if it can.
  const char *error() const { return crv_solver_error(handle_.get()); }

private:
  // `noexcept`: an exception must not unwind through the library.
  template <class Random> static std::uint64_t next(void *state) noexcept {
    return (*static_cast<std::remove_reference_t<Random> *>(state))();
  }
  template <class Random> static void *state(Random &random) {
    return const_cast<void *>(static_cast<const void *>(std::addressof(random)));
  }
  static SolveResult of(const CrvResult &result, std::uint32_t approximate) {
    return {detail::status(result.status),
            result.part,
            {result.constraint},
            {result.values, result.value_count},
            {result.block},
            approximate};
  }

  std::unique_ptr<CrvSolver, detail::Free> handle_;
};

} // namespace crv

#endif // CRV_HPP
