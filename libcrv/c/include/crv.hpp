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
struct Expr {
  std::uint32_t number;
};

struct Variable {
  // The position of its value in the values of a call, from 0.
  std::uint32_t index;
  // The variable as an operand.
  Expr expr;
};

// A constraint; its number is the position of its flag in a call.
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
};

struct SolveResult {
  Status status;
  // The invalid constraint, for that status.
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

static_assert(sizeof(Expr) == sizeof(std::uint32_t) && std::is_standard_layout_v<Expr>);
inline const std::uint32_t *numbers(std::span<const Expr> operands) {
  return reinterpret_cast<const std::uint32_t *>(operands.data());
}

} // namespace detail

// Makes a model. A wrong operand does not stop it: finish reports the first error.
class Builder {
public:
  Builder() : handle_(crv_builder_new()) {}

  Variable variable(std::uint32_t width) {
    return wrap(crv_builder_variable(get(), width));
  }
  Variable variable_in(std::uint32_t width, std::span<const Range> ranges) {
    return wrap(crv_builder_variable_in(get(), width, ranges.data(), ranges.size()));
  }
  Expr constant(std::uint32_t width, std::uint64_t value) {
    return {crv_builder_constant(get(), width, value)};
  }
  ConstraintId constraint(Expr condition) {
    return {crv_builder_constraint(get(), condition.number)};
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
    return {crv_builder_select(get(), condition.number, then.number,
                               otherwise.number)};
  }
  Expr inside(Expr value, std::span<const Range> ranges) {
    return {crv_builder_inside(get(), value.number, ranges.data(), ranges.size())};
  }
  Expr inside_signed(Expr value, std::span<const SignedRange> ranges) {
    return {crv_builder_inside_signed(get(), value.number, ranges.data(),
                                      ranges.size())};
  }
  Expr table(Expr index, std::uint32_t width, std::span<const std::uint64_t> entries) {
    return {crv_builder_table(get(), index.number, width, entries.data(),
                              entries.size())};
  }
  Expr count_ones(Expr value, std::uint32_t width) {
    return {crv_builder_count_ones(get(), value.number, width)};
  }
  Expr unique(std::span<const Expr> operands) {
    return {crv_builder_unique(get(), detail::numbers(operands), operands.size())};
  }
  Expr sum(std::uint32_t width, std::span<const Expr> operands) {
    return {
        crv_builder_sum(get(), width, detail::numbers(operands), operands.size())};
  }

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
  static Variable wrap(CrvVariable variable) {
    return {variable.index, {variable.expr}};
  }
  Expr unary(CrvUnary op, Expr value) {
    return {crv_builder_unary(get(), op, value.number)};
  }
  Expr binary(CrvBinary op, Expr left, Expr right) {
    return {crv_builder_binary(get(), op, left.number, right.number)};
  }
  Expr resize(CrvResize op, Expr value, std::uint32_t width) {
    return {crv_builder_resize(get(), op, value.number, width)};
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

  // `random` returns 64 uniform random bits. It must not use the solver.
  template <class Random>
  SolveResult solve(std::span<const Value> values,
                    std::span<const std::uint8_t> enabled, Random &&random) {
    using Source = std::remove_reference_t<Random>;
    auto next = [](void *state) -> std::uint64_t {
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
    return {static_cast<Status>(result.status), {result.constraint}, solution};
  }

  // Why the solver can only be destroyed, or null if it can be used.
  const char *panic_message() const { return crv_solver_panic_message(handle_.get()); }

private:
  explicit Solver(CrvSolver *handle) : handle_(handle) {}

  std::unique_ptr<CrvSolver, detail::Free> handle_;
};

} // namespace crv

#endif // CRV_HPP
