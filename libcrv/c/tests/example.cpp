// SPDX-License-Identifier: MIT

// An example of crv.hpp, and the test of the C interface: it exits with a message and
// status 1 if a check fails, and otherwise prints nothing.

#include "crv.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#define CHECK(condition)                                                               \
  do {                                                                                 \
    if (!(condition)) {                                                                \
      std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);             \
      std::exit(1);                                                                    \
    }                                                                                  \
  } while (false)

namespace {

using crv::Builder;
using crv::Expr;

using Bytes = std::vector<std::uint8_t>;

// The bytes of the model of a builder of crv.h, which is freed.
Bytes finished(CrvBuilder *builder) {
  CrvBytes bytes{};
  CHECK(crv_builder_finish(builder, &bytes));
  Bytes result(bytes.data, bytes.data + bytes.length);
  crv_bytes_free(bytes);
  crv_builder_free(builder);
  return result;
}

// A method of the wrapper and the call of crv.h that it stands for, applied to two
// variables.
struct Case {
  Expr (*apply)(Builder &, Expr, Expr);
  CrvExpr (*direct)(CrvBuilder *, CrvExpr, CrvExpr);
  std::uint32_t x_width, y_width;
};

#define OPERATION(x_width, y_width, wrapped, direct)                                   \
  Case {                                                                               \
    [](Builder &m, [[maybe_unused]] Expr x, [[maybe_unused]] Expr y) {                 \
      return m.wrapped;                                                                \
    },                                                                                 \
        [](CrvBuilder *b, [[maybe_unused]] CrvExpr x, [[maybe_unused]] CrvExpr y) {    \
          return direct;                                                               \
        },                                                                             \
        x_width, y_width                                                               \
  }
#define BINARY(name, number, x_width, y_width)                                         \
  OPERATION(x_width, y_width, name(x, y), crv_builder_binary(b, number, x, y))

void operators() {
  static const crv::Range ranges[] = {{0, 1}, {10, 12}};
  static const crv::SignedRange signed_ranges[] = {{-6, -4}};
  static const std::uint64_t entries[] = {5, 6, 7, 8};
  const Case cases[] = {
      BINARY(add, CRV_BINARY_ADD, 4, 4),
      BINARY(subtract, CRV_BINARY_SUBTRACT, 4, 4),
      BINARY(multiply, CRV_BINARY_MULTIPLY, 4, 4),
      BINARY(divide_unsigned, CRV_BINARY_DIVIDE_UNSIGNED, 4, 4),
      BINARY(remainder_unsigned, CRV_BINARY_REMAINDER_UNSIGNED, 4, 4),
      BINARY(divide_signed, CRV_BINARY_DIVIDE_SIGNED, 4, 4),
      BINARY(remainder_signed, CRV_BINARY_REMAINDER_SIGNED, 4, 4),
      BINARY(and_, CRV_BINARY_AND, 4, 4),
      BINARY(or_, CRV_BINARY_OR, 4, 4),
      BINARY(xor_, CRV_BINARY_XOR, 4, 4),
      BINARY(shift_left, CRV_BINARY_SHIFT_LEFT, 4, 8),
      BINARY(shift_right, CRV_BINARY_SHIFT_RIGHT, 4, 8),
      BINARY(shift_right_signed, CRV_BINARY_SHIFT_RIGHT_SIGNED, 4, 8),
      BINARY(concat, CRV_BINARY_CONCAT, 4, 8),
      BINARY(equal, CRV_BINARY_EQUAL, 4, 4),
      BINARY(not_equal, CRV_BINARY_NOT_EQUAL, 4, 4),
      BINARY(less, CRV_BINARY_LESS, 4, 4),
      BINARY(less_signed, CRV_BINARY_LESS_SIGNED, 4, 4),
      BINARY(less_equal, CRV_BINARY_LESS_EQUAL, 4, 4),
      BINARY(less_equal_signed, CRV_BINARY_LESS_EQUAL_SIGNED, 4, 4),
      BINARY(logical_and, CRV_BINARY_LOGICAL_AND, 1, 1),
      BINARY(logical_or, CRV_BINARY_LOGICAL_OR, 1, 1),
      BINARY(implies, CRV_BINARY_IMPLIES, 1, 1),
      BINARY(equivalent, CRV_BINARY_EQUIVALENT, 1, 1),
      OPERATION(4, 4, not_(x), crv_builder_unary(b, CRV_UNARY_NOT, x)),
      OPERATION(1, 1, logical_not(x), crv_builder_unary(b, CRV_UNARY_LOGICAL_NOT, x)),
      OPERATION(4, 4, zero_extend(x, 6),
                crv_builder_resize(b, CRV_RESIZE_ZERO_EXTEND, x, 6)),
      OPERATION(4, 4, sign_extend(x, 6),
                crv_builder_resize(b, CRV_RESIZE_SIGN_EXTEND, x, 6)),
      OPERATION(4, 4, truncate(x, 2),
                crv_builder_resize(b, CRV_RESIZE_TRUNCATE, x, 2)),
      OPERATION(1, 4, select(x, y, m.constant(4, 2)),
                crv_builder_select(b, x, y, crv_builder_constant(b, 4, 2))),
      OPERATION(4, 4, inside(x, ranges), crv_builder_inside(b, x, ranges, 2)),
      OPERATION(4, 4, inside_signed(x, signed_ranges),
                crv_builder_inside_signed(b, x, signed_ranges, 1)),
      OPERATION(2, 4, table(x, 4, entries), crv_builder_table(b, x, 4, entries, 4)),
      OPERATION(4, 4, count_ones(x, 3), crv_builder_count_ones(b, x, 3)),
      OPERATION(4, 4, unique(std::array{x, y}),
                crv_builder_unique(b, std::array{x, y}.data(), 2)),
      OPERATION(4, 4, sum(4, std::array{x, y, x}),
                crv_builder_sum(b, 4, std::array{x, y, x}.data(), 3)),
  };
  for (const Case &row : cases) {
    Builder m;
    const Expr x = m.variable(row.x_width).expr;
    const Expr y = m.variable(row.y_width).expr;
    const Expr result = row.apply(m, x, y);
    CrvBuilder *raw = crv_builder_new();
    const CrvExpr raw_x = crv_builder_variable(raw, row.x_width).expr;
    const CrvExpr raw_y = crv_builder_variable(raw, row.y_width).expr;
    const CrvExpr raw_result = row.direct(raw, raw_x, raw_y);
    if (m.error() != nullptr) {
      std::fprintf(stderr, "case %td: %s\n", &row - cases, m.error());
    }
    const crv::Finished wrapped = m.finish();
    if (result.number != raw_result.number || wrapped.model != finished(raw)) {
      std::fprintf(stderr, "case %td differs from crv.h\n", &row - cases);
      std::exit(1);
    }
  }
}

// Variables, constants, blocks and constraints give the same model as the calls of
// crv.h, also in a builder that has finished one before.
void model() {
  static const crv::Range values[] = {{3, 9}};
  CrvBuilder *raw = crv_builder_new();
  const CrvExpr raw_len = crv_builder_variable_in(raw, 8, values, 1).expr;
  const CrvExpr raw_max = crv_builder_variable(raw, 8).expr;
  const std::uint32_t raw_first = crv_builder_block(raw);
  const std::uint32_t raw_second = crv_builder_block(raw);
  const CrvExpr four = crv_builder_constant(raw, 8, 4);
  crv_builder_constraint(
      raw, raw_second, crv_builder_binary(raw, CRV_BINARY_LESS, raw_len, four));
  crv_builder_constraint(
      raw, raw_first,
      crv_builder_binary(raw, CRV_BINARY_LESS_EQUAL, raw_len, raw_max));
  const Bytes expected = finished(raw);

  Builder m;
  for (int round = 0; round < 2; ++round) {
    const crv::Variable len = m.variable_in(8, values);
    const crv::Variable max_len = m.variable(8);
    CHECK(len.index == 0 && max_len.index == 1);
    const crv::BlockId first = m.block();
    const crv::BlockId second = m.block();
    CHECK(first.index == 0 && second.index == 1);
    CHECK(m.constraint(second, m.less(len.expr, m.constant(8, 4))).index == 0);
    CHECK(m.constraint(first, m.less_equal(len.expr, max_len.expr)).index == 1);
    CHECK(m.error() == nullptr);
    const crv::Finished finished = m.finish();
    CHECK(finished.model == expected && finished.error.empty());
  }
}

std::string first_error(Builder &m) {
  crv::Finished finished = m.finish();
  CHECK(!finished.model);
  return finished.error;
}

// The message of a mistake, after which the builder keeps failing.
template <class Mistake> std::string broken_by(Mistake mistake) {
  Builder m;
  CHECK(m.error() == nullptr);
  mistake(m);
  CHECK(m.error() != nullptr);
  const std::string message = m.error();
  CHECK(m.variable(1).expr.number == 0);
  CHECK(m.error() == message);
  CHECK(first_error(m) == message);
  CHECK(first_error(m) == message);
  return message;
}

void errors() {
  CHECK(broken_by([](Builder &m) {
          m.add(m.variable(4).expr, m.variable(8).expr);
          // The first mistake is the one reported.
          m.variable(65);
        }) == "`add`, operand 1: width 8 where 4 is required");
  CHECK(broken_by([](Builder &m) { m.variable(65); }) ==
        "`variable`: width 65 is not from 1 to 64");
  CHECK(broken_by([](Builder &m) { m.constraint(m.block(), Expr{7}); }) ==
        "`constraint`, operand 0: no expression has the number 7");
  CHECK(broken_by([](Builder &m) {
          m.constraint(crv::BlockId{2}, m.constant(1, 1));
        }) == "`constraint`: no block has the number 2");

  CrvBuilder *raw = crv_builder_new();
  const CrvExpr x = crv_builder_variable(raw, 1).expr;
  crv_builder_binary(raw, 1000, x, x);
  CrvBytes bytes{};
  CHECK(!crv_builder_finish(raw, &bytes));
  CHECK(std::string(reinterpret_cast<char *>(bytes.data), bytes.length) ==
        "`binary`: no operator has the number 1000");
  crv_bytes_free(bytes);
  crv_builder_free(raw);

  CrvBuilder *null_array = crv_builder_new();
  crv_builder_unique(null_array, nullptr, 2);
  CHECK(std::strcmp(crv_builder_error(null_array), "a null array of 2 elements") == 0);
  crv_builder_free(null_array);

  Builder m;
  const Builder moved = std::move(m);
  CHECK(std::strcmp(m.error(), "there is no builder") == 0);
  CHECK(first_error(m) == "there is no builder");
}

} // namespace

int main() {
  model();
  operators();
  errors();
}
