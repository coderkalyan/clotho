// SPDX-License-Identifier: MIT

// C++20 interface of libcrv, over crv.h. It uses neither exceptions nor RTTI. The
// methods are those of the Rust library, where each operator is described; `not`,
// `and`, `or` and `xor` are keywords of C++ and have an underscore appended.

#ifndef CRV_HPP
#define CRV_HPP

#include "crv.h"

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
using Expr = crv_expr;
// The position of the variable's value in a call, and the variable as an operand.
using Variable = crv_variable;

// A group of constraints; its number is the position of its flag in a call.
struct BlockId {
  std::uint32_t index;
};

// A constraint.
struct ConstraintId {
  std::uint32_t index;
};

using Range = crv_range;
using SignedRange = crv_signed_range;
using List = crv_list;
using ListOperation = crv_list_operation;

// One item of a distribution; see crv_builder_dist. `value := weight` is
// value_item(), a range with `:/` range_item() and one with `:=` each_item().
// `matches` is whether the expression matches the item.
using DistItem = crv_dist_item;
constexpr DistItem value_item(Expr matches, Expr value, Expr weight) {
  return {CRV_DIST_KIND_VALUE, matches, value, value, weight};
}
constexpr DistItem range_item(Expr matches, Expr low, Expr high, Expr weight,
                              bool is_signed = false) {
  return {is_signed ? CRV_DIST_KIND_SIGNED_RANGE : CRV_DIST_KIND_RANGE, matches, low, high,
          weight};
}
constexpr DistItem each_item(Expr matches, Expr low, Expr high, Expr weight,
                             bool is_signed = false) {
  return {is_signed ? CRV_DIST_KIND_SIGNED_RANGE_EACH : CRV_DIST_KIND_RANGE_EACH, matches,
          low, high, weight};
}
// `within` is whether the expression has a value that the default can cover.
constexpr DistItem default_item(Expr within, Expr weight) {
  return {CRV_DIST_KIND_DEFAULT, within, {}, {}, weight};
}

// What a call says about one variable.
using Value = crv_value;
inline constexpr Value random_value{CRV_VALUE_KIND_RANDOM, 0};
inline constexpr Value error_value{CRV_VALUE_KIND_ERROR, 0};
inline constexpr Value missing_value{CRV_VALUE_KIND_MISSING, 0};
constexpr Value known(std::uint64_t value) { return {CRV_VALUE_KIND_KNOWN, value}; }

enum class Status : std::uint32_t {
  Solved = CRV_STATUS_SOLVED,
  NoSolution = CRV_STATUS_NO_SOLUTION,
  InvalidConstraint = CRV_STATUS_INVALID_CONSTRAINT,
  InternalError = CRV_STATUS_INTERNAL_ERROR,
  CircularOrder = CRV_STATUS_CIRCULAR_ORDER,
};

// A model that a Solver has been given.
struct ModelId {
  std::uint32_t index;
};

// Makes a variable of a part the same as one of an earlier part or an earlier one of
// its own; see crv.h.
using Link = crv_link;
// A constraint of one part of a call.
using PartConstraint = crv_constraint;
// One of the models that a call solves together, with the call's values for it. It
// refers to the arrays, which have to be there during the call.
using Part = crv_part;

// `values` has one element per variable of the model and `enabled` one per block.
// `priority` comes before the priorities of its soft constraints (crv_part), which no
// two of a call may share.
inline Part part(ModelId model, std::span<const Value> values,
                 std::span<const std::uint8_t> enabled, std::span<const Link> links,
                 std::span<const std::uint32_t> priority) {
  Part made{};
  made.model = model.index;
  made.values = values.data();
  made.value_count = values.size();
  made.enabled = enabled.data();
  made.enabled_count = enabled.size();
  made.links = links.data();
  made.link_count = links.size();
  made.priority = priority.data();
  made.priority_count = priority.size();
  return made;
}

// Which list of an earlier part a list of this one takes the members of.
using Borrowed = crv_borrowed;

// `made` with these lists taking the members of lists of earlier parts (crv_borrowed).
// The part refers to the array, which has to be there during the call.
inline Part borrowing(Part made, std::span<const Borrowed> borrowed) {
  made.borrowed = borrowed.data();
  made.borrowed_count = borrowed.size();
  return made;
}

// `made` as a member of list `list` of the earlier part `owner` of its solve: its outputs
// are one element of what that list combines (crv_part::member).
inline Part member(Part made, std::uint32_t owner, std::uint32_t list) {
  made.member = true;
  made.member_part = owner;
  made.member_list = list;
  return made;
}

// A part of Call::solve, which also has a key and the variables that are sizes
// (crv_part). The parts of one solve differ in their keys.
inline Part call_part(ModelId model, std::span<const Value> values,
                      std::span<const std::uint8_t> enabled, std::uint64_t key,
                      std::span<const std::uint32_t> sizes, std::span<const Link> links,
                      std::span<const std::uint32_t> priority) {
  Part made = part(model, values, enabled, links, priority);
  made.key = key;
  made.sizes = sizes.data();
  made.size_count = sizes.size();
  return made;
}

// A soft constraint of a call and what became of it.
using Soft = crv_soft;

struct SolveResult {
  Status status;
  // The part with the invalid constraint or the circular order, for those statuses.
  std::uint32_t part;
  // The invalid constraint of that part, for that status.
  ConstraintId constraint;
  // If solved, one value per variable of each part, those of the first part first,
  // valid until the next call on the solver.
  std::span<const std::uint64_t> values;
  // If solved, whether the exact draws ran out of work: the values are then legal, but
  // only roughly as likely as the others, and can be far from it (crv_result).
  bool approximate;
  // The distributions whose weights are only roughly followed (crv_result), valid
  // until the next call on the solver.
  std::span<const PartConstraint> weights;
  // The constraints that an approximate solution is due to (crv_result), valid until
  // the next call on the solver.
  std::span<const PartConstraint> constraints;
  // What became of the soft constraints (crv_result), valid until the next call on the
  // solver.
  std::span<const Soft> soft;
  // For a circular order, a block of that part with an ordering on the circle.
  BlockId block;
  // If solved, whether the call as a whole was too hard, so that later groups of
  // variables have lost weights, orderings or soft constraints (crv_result).
  bool past_limit;
};

// The bytes of a model, or why the builder cannot be used.
struct Finished {
  std::optional<std::vector<std::uint8_t>> model;
  std::string error;
};

namespace detail {

struct Free {
  void operator()(crv_builder *builder) const { crv_builder_free(builder); }
  void operator()(crv_solver *solver) const { crv_solver_free(solver); }
  void operator()(crv_call *call) const { crv_call_free(call); }
};

// No `default`, so that a compiler reports a status that is missing here.
inline Status status(crv_status status) {
  switch (status) {
  case CRV_STATUS_SOLVED:
    return Status::Solved;
  case CRV_STATUS_NO_SOLUTION:
    return Status::NoSolution;
  case CRV_STATUS_INVALID_CONSTRAINT:
    return Status::InvalidConstraint;
  case CRV_STATUS_CIRCULAR_ORDER:
    return Status::CircularOrder;
  case CRV_STATUS_INTERNAL_ERROR:
    break;
  }
  return Status::InternalError;
}

inline SolveResult solve_result(const crv_result &result) {
  std::span<const std::uint64_t> solution;
  if (result.values != nullptr) {
    solution = {result.values, result.value_count};
  }
  std::span<const PartConstraint> constraints;
  if (result.constraints != nullptr) {
    constraints = {result.constraints, result.constraint_count};
  }
  std::span<const PartConstraint> weights;
  if (result.weights != nullptr) {
    weights = {result.weights, result.weight_count};
  }
  std::span<const Soft> soft;
  if (result.soft != nullptr) {
    soft = {result.soft, result.soft_count};
  }
  return {status(result.status), result.part, {result.constraint}, solution,
          result.approximate, weights, constraints, soft, {result.block}, result.past_limit};
}

// A function object or function pointer `random` as the library calls it. `noexcept`:
// an exception must not unwind through the library.
template <class Random> std::uint64_t next(void *state) noexcept {
  return (*static_cast<std::remove_reference_t<Random> *>(state))();
}
template <class Random> void *state(Random &random) {
  return const_cast<void *>(static_cast<const void *>(std::addressof(random)));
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
  // `value dist { items }` while the block is enabled and the `guards`, the conditions
  // of the `if`s around it with the outermost first, hold (crv_builder_dist).
  ConstraintId dist(BlockId block, std::span<const Expr> guards, Expr value,
                    std::span<const DistItem> items) {
    return {crv_builder_dist(get(), block.index, guards.data(), guards.size(), value,
                             items.data(), items.size())};
  }
  // As constraint and dist, for a soft constraint with a priority (crv_builder_soft).
  ConstraintId soft(BlockId block, std::span<const Expr> guards, Expr condition,
                    std::span<const std::uint32_t> priority) {
    return {crv_builder_soft(get(), block.index, guards.data(), guards.size(), condition,
                             priority.data(), priority.size())};
  }
  ConstraintId soft_dist(BlockId block, std::span<const Expr> guards, Expr value,
                         std::span<const DistItem> items,
                         std::span<const std::uint32_t> priority) {
    return {crv_builder_soft_dist(get(), block.index, guards.data(), guards.size(), value,
                                  items.data(), items.size(), priority.data(),
                                  priority.size())};
  }
  ConstraintId disable_soft(BlockId block, std::span<const Expr> guards,
                            std::span<const Variable> operands,
                            std::span<const std::uint32_t> priority) {
    return {crv_builder_disable_soft(get(), block.index, guards.data(), guards.size(),
                                     operands.data(), operands.size(), priority.data(),
                                     priority.size())};
  }
  // `solve before`: while `block` is enabled, the variables of `before` are solved
  // before those of `after`. It changes how likely each solution is, never which
  // values are solutions (crv_builder_solve_before).
  void solve_before(BlockId block, std::span<const Variable> before,
                    std::span<const Variable> after) {
    crv_builder_solve_before(get(), block.index, before.data(), before.size(), after.data(),
                             after.size());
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
  // Whether `value` is from `low` to `high`, a range member of a set
  // (crv_builder_in_range).
  Expr in_range(Expr value, Expr low, Expr high, bool is_signed) {
    return crv_builder_in_range(get(), value, low, high, is_signed);
  }
  // Whether any of the members of a set holds, of which there is at least one
  // (crv_builder_any_of).
  Expr any_of(std::span<const Expr> members) {
    return crv_builder_any_of(get(), members.data(), members.size());
  }
  Expr inside(Expr value, std::span<const Range> ranges) {
    return crv_builder_inside(get(), value, ranges.data(), ranges.size());
  }
  Expr inside_signed(Expr value, std::span<const SignedRange> ranges) {
    return crv_builder_inside_signed(get(), value, ranges.data(), ranges.size());
  }
  // `value` where every condition is 1, and else undefined (crv_builder_defined_where).
  Expr defined_where(std::span<const Expr> conditions, Expr value) {
    return crv_builder_defined_where(get(), conditions.data(), conditions.size(), value);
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
  // A list, whose members are the outputs of parts of a solve (crv_builder_list).
  List list(ListOperation operation, std::uint32_t width, Expr present,
            std::span<const Expr> operands) {
    return crv_builder_list(get(), operation, width, present, operands.data(), operands.size());
  }
  // A list on the members of `other` (crv_builder_list_over).
  List list_over(const List &other, ListOperation operation, std::uint32_t width, Expr present,
                 std::span<const Expr> operands) {
    return crv_builder_list_over(get(), other.index, operation, width, present, operands.data(),
                                 operands.size());
  }
  std::uint32_t output(Expr value) { return crv_builder_output(get(), value); }

  // Why the builder cannot be used, or null if it can. The text is valid while the
  // builder lives.
  const char *error() const { return crv_builder_error(handle_.get()); }

  // Leaves the builder empty.
  Finished finish() {
    crv_bytes bytes{};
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
  crv_builder *get() { return handle_.get(); }
  Expr unary(crv_unary op, Expr value) { return crv_builder_unary(get(), op, value); }
  Expr binary(crv_binary op, Expr left, Expr right) {
    return crv_builder_binary(get(), op, left, right);
  }
  Expr resize(crv_resize op, Expr value, std::uint32_t width) {
    return crv_builder_resize(get(), op, value, width);
  }

  std::unique_ptr<crv_builder, detail::Free> handle_;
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
    crv_result result;
    crv_solver_solve(handle_.get(), parts.data(), parts.size(), detail::next<Random>,
                     detail::state(random), &result);
    return detail::solve_result(result);
  }

  // Calls `visit(part, block, variable_part, variable)` for each variable that a constraint
  // of an enabled block can depend on in a call that gives the parts these values
  // (crv_solver_reach). The parts have no links. `visit` must not throw. False if the solver
  // cannot be used.
  template <class Visit>
  bool reach(std::span<const Part> parts, bool absorb, Visit visit) {
    return crv_solver_reach(
        handle_.get(), parts.data(), parts.size(), absorb,
        [](void *context, std::uint32_t part, std::uint32_t block, std::uint32_t variable_part,
           std::uint32_t variable) noexcept {
          (*static_cast<Visit *>(context))(part, block, variable_part, variable);
        },
        &visit);
  }

  // Why the solver cannot be used, or null if it can.
  const char *error() const { return crv_solver_error(handle_.get()); }

private:
  friend class Call;
  std::unique_ptr<crv_solver, detail::Free> handle_;
};

// What the solves of one group of parts with random array sizes share
// (crv_call_solve). One thread at a time. Parts without such sizes need none.
class Call {
public:
  Call() : handle_(crv_call_new()) {}

  // One solve of the call, always with the same solver. The parts have their `key`
  // and `sizes`; otherwise as Solver::solve.
  template <class Random>
  SolveResult solve(Solver &solver, std::span<const Part> parts, Random &&random) {
    crv_result result;
    crv_call_solve(handle_.get(), solver.handle_.get(), parts.data(), parts.size(),
                   detail::next<Random>, detail::state(random), &result);
    return detail::solve_result(result);
  }

private:
  std::unique_ptr<crv_call, detail::Free> handle_;
};

} // namespace crv

#endif // CRV_HPP
