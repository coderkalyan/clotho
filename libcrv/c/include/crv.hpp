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

// A constraint.
struct ConstraintId {
  std::uint32_t index;
};

using Range = CrvRange;
using SignedRange = CrvSignedRange;

// The bytes of a model, or why the builder cannot be used.
struct Finished {
  std::optional<std::vector<std::uint8_t>> model;
  std::string error;
};

namespace detail {

struct Free {
  void operator()(CrvBuilder *builder) const { crv_builder_free(builder); }
};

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

} // namespace crv

#endif // CRV_HPP
