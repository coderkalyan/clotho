// SPDX-License-Identifier: MIT

// An example of crv.hpp, and the test of the C interface: it exits with a message and
// status 1 if a check fails, and otherwise prints nothing.

#include "crv.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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

// One operator applied to two variables, to see that each method takes operands of
// the widths of its operator and gives a result of the width of its operator.
struct Case {
  Expr (*apply)(Builder &, Expr, Expr);
  std::uint32_t a_width, b_width, width;
};

#define BINARY(name, a_width, width)                                                   \
  Case { [](Builder &m, Expr x, Expr y) { return m.name(x, y); }, a_width, a_width, width }
#define OTHER(a_width, b_width, width, ...)                                            \
  Case {                                                                               \
    [](Builder &m, [[maybe_unused]] Expr x, [[maybe_unused]] Expr y) {                 \
      return __VA_ARGS__;                                                              \
    },                                                                                 \
        a_width, b_width, width                                                        \
  }

void operators() {
  const Case cases[] = {
      BINARY(add, 4, 4),
      BINARY(subtract, 4, 4),
      BINARY(multiply, 4, 4),
      BINARY(divide_unsigned, 4, 4),
      BINARY(remainder_unsigned, 4, 4),
      BINARY(divide_signed, 4, 4),
      BINARY(remainder_signed, 4, 4),
      BINARY(and_, 4, 4),
      BINARY(or_, 4, 4),
      BINARY(xor_, 4, 4),
      BINARY(shift_left, 4, 4),
      BINARY(shift_right, 4, 4),
      BINARY(shift_right_signed, 4, 4),
      BINARY(concat, 4, 8),
      BINARY(equal, 4, 1),
      BINARY(not_equal, 4, 1),
      BINARY(less, 4, 1),
      BINARY(less_signed, 4, 1),
      BINARY(less_equal, 4, 1),
      BINARY(less_equal_signed, 4, 1),
      BINARY(logical_and, 1, 1),
      BINARY(logical_or, 1, 1),
      BINARY(implies, 1, 1),
      BINARY(equivalent, 1, 1),
      OTHER(4, 4, 4, m.not_(x)),
      OTHER(1, 1, 1, m.logical_not(x)),
      OTHER(4, 4, 6, m.zero_extend(x, 6)),
      OTHER(4, 4, 6, m.sign_extend(x, 6)),
      OTHER(4, 4, 2, m.truncate(x, 2)),
      OTHER(1, 4, 4, m.select(x, m.constant(4, 2), y)),
      OTHER(4, 4, 1,
            m.inside(x, std::array{crv::Range{0, 1}, crv::Range{10, 12}})),
      OTHER(4, 4, 1,
            m.inside_signed(x, std::array{crv::SignedRange{-6, -4}})),
      OTHER(2, 4, 4, m.table(x, 4, std::array<std::uint64_t, 4>{5, 6, 7, 8})),
      OTHER(4, 4, 3, m.count_ones(x, 3)),
      OTHER(4, 4, 1, m.unique(std::array{x, y})),
      OTHER(4, 4, 4, m.sum(4, std::array{x, y, x})),
  };
  for (const Case &row : cases) {
    Builder m;
    const Expr a = m.variable(row.a_width).expr;
    const Expr b = m.variable(row.b_width).expr;
    const Expr result = m.variable(row.width).expr;
    m.constraint(m.block(), m.equal(row.apply(m, a, b), result));
    if (m.error() != nullptr) {
      std::fprintf(stderr, "case %td: %s\n", &row - cases, m.error());
    }
    CHECK(m.finish().model);
  }
}

// Two blocks, two constraints and a variable with declared values give the bytes of a
// model.
void model() {
  Builder m;
  const Expr len = m.variable_in(8, std::array{crv::Range{3, 9}}).expr;
  const Expr max_len = m.variable(8).expr;
  const crv::BlockId first = m.block();
  const crv::BlockId second = m.block();
  CHECK(m.constraint(first, m.less(len, m.constant(8, 4))).index == 0);
  CHECK(m.constraint(second, m.less_equal(len, max_len)).index == 1);
  CHECK(m.error() == nullptr);
  const crv::Finished finished = m.finish();
  CHECK(finished.model && !finished.model->empty() && finished.error.empty());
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
