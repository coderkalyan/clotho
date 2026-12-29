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

// One item of a distribution; see crv_builder_dist. `value := weight` and a range
// with `:/` are matching(), a range with `:=` is each_of().
using DistItem = crv_dist_item;
constexpr DistItem matching(Expr matches, Expr weight, Expr value) {
  return {CRV_DIST_KIND_MATCHING, matches, weight, value, value};
}
constexpr DistItem matching(Expr matches, Expr weight, Expr low, Expr high) {
  return {CRV_DIST_KIND_MATCHING, matches, weight, low, high};
}
constexpr DistItem each_of(Expr matches, Expr weight, Expr low, Expr high) {
  return {CRV_DIST_KIND_EACH_OF, matches, weight, low, high};
}
constexpr DistItem default_item(Expr within, Expr weight) {
  return {CRV_DIST_KIND_DEFAULT, within, weight, {}, {}};
}

// What a call says about one variable.
using Value = crv_value;
inline constexpr Value random_value{CRV_VALUE_KIND_RANDOM, 0};
inline constexpr Value error_value{CRV_VALUE_KIND_ERROR, 0};
constexpr Value known(std::uint64_t value) { return {CRV_VALUE_KIND_KNOWN, value}; }

enum class Status : std::uint32_t {
  Solved = CRV_STATUS_SOLVED,
  NoSolution = CRV_STATUS_NO_SOLUTION,
  InvalidConstraint = CRV_STATUS_INVALID_CONSTRAINT,
  LimitReached = CRV_STATUS_LIMIT_REACHED,
  InternalError = CRV_STATUS_INTERNAL_ERROR,
};

// A model that a Solver has been given.
struct ModelId {
  std::uint32_t index;
};

// Makes a variable of a part the same as one of an earlier part or an earlier one of
// its own; see crv.h.
using Link = crv_link;
// One of the models that a call solves together, with the call's values for it. It
// refers to the arrays, which have to be there during the call.
using Part = crv_part;

// `values` has one element per variable of the model and `enabled` one per block.
inline Part part(ModelId model, std::span<const Value> values,
                 std::span<const std::uint8_t> enabled,
                 std::span<const Link> links = {}) {
  return {model.index,    values.data(),  values.size(), enabled.data(),
          enabled.size(), links.data(),   links.size()};
}

// A constraint of a part of a call.
using ConstraintRef = crv_constraint_ref;

struct SolveResult {
  Status status;
  // The part with the invalid constraint for InvalidConstraint, and for
  // LimitReached that of the distribution whose draw ran out of work, or
  // UINT32_MAX if none did.
  std::uint32_t part;
  // That constraint of the part, its index UINT32_MAX if none did.
  ConstraintId constraint;
  // If solved, one value per variable of each part, those of the first part first,
  // valid until the next call on the solver.
  std::span<const std::uint64_t> values;
  // If solved, the soft constraints that the call left out (18.5.13), by part and number;
  // valid until the next call on the solver.
  std::span<const ConstraintRef> left_out;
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
  case CRV_STATUS_LIMIT_REACHED:
    return Status::LimitReached;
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
  // `condition`, under `guard` if given, unless it contradicts what is hard or a soft
  // constraint made later.
  ConstraintId soft(BlockId block, std::optional<Expr> guard, Expr condition) {
    return {crv_builder_soft(get(), block.index, guard ? &*guard : nullptr, condition)};
  }
  // `disable soft` for each of `variables`: leaves out the soft constraints made before,
  // and those of earlier parts, that read one of them.
  ConstraintId disable_soft(BlockId block, std::optional<Expr> guard,
                            std::span<const Expr> variables) {
    return {crv_builder_disable_soft(get(), block.index, guard ? &*guard : nullptr,
                                     variables.data(), variables.size())};
  }
  // `value dist { items }` while the block is enabled and `guard`, if given, holds.
  ConstraintId dist(BlockId block, std::optional<Expr> guard, Expr value,
                    std::span<const DistItem> items) {
    return {crv_builder_dist(get(), block.index, guard ? &*guard : nullptr, value,
                             items.data(), items.size())};
  }
  ConstraintId soft_dist(BlockId block, std::optional<Expr> guard, Expr value,
                         std::span<const DistItem> items) {
    return {crv_builder_soft_dist(get(), block.index, guard ? &*guard : nullptr, value,
                                  items.data(), items.size())};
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
    crv_solver_solve(handle_.get(), parts.data(), parts.size(), next<Random>, state(random),
                     &result);
    std::span<const std::uint64_t> solution;
    if (result.values != nullptr) {
      solution = {result.values, result.value_count};
    }
    std::span<const ConstraintRef> left_out;
    if (result.left_out != nullptr) {
      left_out = {result.left_out, result.left_out_count};
    }
    return {detail::status(result.status), result.part, {result.constraint}, solution, left_out};
  }

  // Calls `visit(block, variable)` for each variable that a constraint of an enabled block of
  // `model` can depend on in a call that gives its variables `values` (crv_solver_reach).
  // `enabled` has a flag for each block. `visit` must not throw. False if the solver cannot be
  // used.
  template <class Visit>
  bool reach(ModelId model, std::span<const Value> values, std::span<const std::uint8_t> enabled,
             bool absorb, Visit visit) {
    return crv_solver_reach(
        handle_.get(), model.index, values.data(), values.size(), enabled.data(), enabled.size(),
        absorb,
        [](void *context, std::uint32_t block, std::uint32_t variable) noexcept {
          (*static_cast<Visit *>(context))(block, variable);
        },
        &visit);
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
  std::unique_ptr<crv_solver, detail::Free> handle_;
};

} // namespace crv

#endif // CRV_HPP
