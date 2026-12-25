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
};

struct SolveResult {
  Status status;
  // The invalid constraint, for that status, or for a circular order the number of
  // a block with an ordering on the cycle.
  ConstraintId constraint;
  // If solved, one value per variable, valid until the next call on the solver.
  std::span<const std::uint64_t> values;
};

// The bytes of a model, or the message of the first error.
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
  case CRV_STATUS_INTERNAL_ERROR:
    break;
  }
  return Status::InternalError;
}

} // namespace detail

// Makes a model. A wrong operand does not stop it: finish reports the first error,
// and error() tells after which call it arose.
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

  // The first error, or null. The text is valid until finish.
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

// Draws values that satisfy the constraints of a model. One thread at a time.
class Solver {
public:
  // Empty if the bytes are not those of a model.
  static std::optional<Solver> make(std::span<const std::uint8_t> model) {
    CrvSolver *handle = crv_solver_new(model.data(), model.size());
    if (handle == nullptr) {
      return std::nullopt;
    }
    return Solver(handle);
  }

  // `values` has one element per variable and `enabled` one per block. `random`
  // returns 64 uniform random bits. It must not use the solver, and an exception
  // from it ends the program.
  template <class Random>
  SolveResult solve(std::span<const Value> values,
                    std::span<const std::uint8_t> enabled, Random &&random) {
    using Source = std::remove_reference_t<Random>;
    // `noexcept`: an exception must not unwind through the library.
    auto next = [](void *state) noexcept -> std::uint64_t {
      return (*static_cast<Source *>(state))();
    };
    void *state = const_cast<void *>(static_cast<const void *>(std::addressof(random)));
    CrvResult result;
    crv_solver_solve(handle_.get(), values.data(), values.size(), enabled.data(),
                     enabled.size(), next, state, &result);
    std::span<const std::uint64_t> solution;
    if (result.values != nullptr) {
      solution = {result.values, values.size()};
    }
    return {detail::status(result.status), {result.constraint}, solution};
  }

  // Why the solver cannot be used, or null if it can.
  const char *error() const { return crv_solver_error(handle_.get()); }

private:
  explicit Solver(CrvSolver *handle) : handle_(handle) {}

  std::unique_ptr<CrvSolver, detail::Free> handle_;
};

} // namespace crv

#endif // CRV_HPP
