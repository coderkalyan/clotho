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
using crv::Status;

// SplitMix64; any source of uniform 64-bit words does.
struct Random {
  std::uint64_t state = 1;
  std::uint64_t operator()() {
    state += 0x9e3779b97f4a7c15u;
    std::uint64_t mixed = (state ^ (state >> 30)) * 0xbf58476d1ce4e5b9u;
    mixed = (mixed ^ (mixed >> 27)) * 0x94d049bb133111ebu;
    return mixed ^ (mixed >> 31);
  }
};

crv::Solver solver_for(Builder &m) {
  crv::Finished finished = m.finish();
  CHECK(finished.model && finished.error.empty());
  std::optional<crv::Solver> solver = crv::Solver::make(*finished.model);
  CHECK(solver);
  return std::move(*solver);
}

// rand bit [7:0] len;  rand bit [1:0] kind;  bit [7:0] max_len;
// constraint c { kind == 0 -> len < 4;  len <= max_len; }
void example_and_statuses() {
  Builder m;
  const Expr len = m.variable(8).expr;
  const Expr kind = m.variable(2).expr;
  const Expr max_len = m.variable(8).expr;
  const Expr short_len = m.less(len, m.constant(8, 4));
  const crv::BlockId when_short = m.block();
  const crv::BlockId bounded = m.block();
  const Expr implication = m.implies(m.equal(kind, m.constant(2, 0)), short_len);
  CHECK(m.constraint(when_short, implication).index == 0);
  CHECK(m.constraint(bounded, m.less_equal(len, max_len)).index == 1);
  CHECK(m.error() == nullptr);
  crv::Solver solver = solver_for(m);

  Random random;
  const std::array<std::uint8_t, 2> enabled{1, 1};
  std::array<crv::Value, 3> values{crv::random_value, crv::random_value,
                                   crv::known(10)};
  for (int call = 0; call < 100; ++call) {
    const crv::SolveResult result = solver.solve(values, enabled, random);
    CHECK(result.status == Status::Solved && result.values.size() == 3);
    const auto x = result.values;
    CHECK(x[2] == 10 && x[0] <= 10 && x[1] < 4 && (x[1] != 0 || x[0] < 4));
  }

  // len is 5 although kind is 0.
  values = {crv::known(5), crv::known(0), crv::known(10)};
  CHECK(solver.solve(values, enabled, random).status == Status::NoSolution);
  // The constraint that says so is disabled.
  const std::array<std::uint8_t, 2> only_second{0, 1};
  CHECK(solver.solve(values, only_second, random).status == Status::Solved);

  values = {crv::random_value, crv::random_value, crv::error_value};
  const crv::SolveResult invalid = solver.solve(values, enabled, random);
  CHECK(invalid.status == Status::InvalidConstraint);
  CHECK(invalid.constraint.index == 1 && invalid.values.empty());
  CHECK(solver.error() == nullptr);

  // Arguments that do not fit the model, after which the solver stays unusable.
  const std::array<crv::Value, 1> too_few{crv::random_value};
  CHECK(solver.solve(too_few, enabled, random).status == Status::InternalError);
  CHECK(std::strstr(solver.error(), "wrong number of values") != nullptr);
  values = {crv::random_value, crv::random_value, crv::known(10)};
  CHECK(solver.solve(values, enabled, random).status == Status::InternalError);

  // A moved-from solver says so.
  const crv::Solver moved = std::move(solver);
  CHECK(solver.solve(values, enabled, random).status == Status::InternalError);
  CHECK(std::strcmp(solver.error(), "there is no solver") == 0);
}

// The source may change the arguments, which are read before it is first called.
void arguments_are_copied() {
  Builder m;
  const Expr x = m.variable(8).expr;
  const Expr limit = m.variable(8).expr;
  m.constraint(m.block(), m.less(x, limit));
  crv::Solver solver = solver_for(m);
  std::array<crv::Value, 2> values{crv::random_value, crv::known(4)};
  std::array<std::uint8_t, 1> enabled{1};
  Random words;
  auto random = [&] {
    values = {crv::known(9), crv::known(0)};
    enabled = {0};
    return words();
  };
  const crv::SolveResult result = solver.solve(values, enabled, random);
  CHECK(result.status == Status::Solved);
  CHECK(result.values[0] < 4 && result.values[1] == 4);
}

void limit_reached() {
  Builder m;
  const Expr x = m.zero_extend(m.variable(32).expr, 64);
  const Expr y = m.zero_extend(m.variable(32).expr, 64);
  // The two prime factors, in either order, so neither draws nor searches find them.
  const Expr target = m.constant(64, 1073741789ull * 1073741827ull);
  m.constraint(m.block(), m.equal(m.multiply(x, y), target));
  crv::Solver solver = solver_for(m);
  Random random;
  const std::array<crv::Value, 2> values{crv::random_value, crv::random_value};
  const std::array<std::uint8_t, 1> enabled{1};
  CHECK(solver.solve(values, enabled, random).status == Status::LimitReached);
}

// One operator applied to two known values, to see that each method reaches the
// operator of its name.
struct Case {
  Expr (*apply)(Builder &, Expr, Expr);
  std::uint32_t a_width, b_width;
  std::uint64_t a, b;
  std::uint32_t width;
  std::uint64_t expected;
};

#define BINARY(name, a_width, a, b, width, expected)                                   \
  Case {                                                                               \
    [](Builder &m, Expr x, Expr y) { return m.name(x, y); }, a_width, a_width, a, b,   \
        width, expected                                                                \
  }
#define OTHER(a_width, b_width, a, b, width, expected, ...)                            \
  Case {                                                                               \
    [](Builder &m, [[maybe_unused]] Expr x, [[maybe_unused]] Expr y) {                 \
      return __VA_ARGS__;                                                              \
    },                                                                                 \
        a_width, b_width, a, b, width, expected                                        \
  }

void operators() {
  // 11 is -5 as a signed number of 4 bits.
  const Case cases[] = {
      BINARY(add, 4, 11, 3, 4, 14),
      BINARY(subtract, 4, 11, 3, 4, 8),
      BINARY(multiply, 4, 11, 3, 4, 1),
      BINARY(divide_unsigned, 4, 11, 3, 4, 3),
      BINARY(remainder_unsigned, 4, 11, 3, 4, 2),
      BINARY(divide_signed, 4, 11, 3, 4, 15),
      BINARY(remainder_signed, 4, 11, 3, 4, 14),
      BINARY(and_, 4, 11, 3, 4, 3),
      BINARY(or_, 4, 11, 3, 4, 11),
      BINARY(xor_, 4, 11, 3, 4, 8),
      BINARY(shift_left, 4, 11, 3, 4, 8),
      BINARY(shift_right, 4, 11, 3, 4, 1),
      BINARY(shift_right_signed, 4, 11, 3, 4, 15),
      BINARY(concat, 4, 11, 3, 8, 0xb3),
      BINARY(equal, 4, 11, 3, 1, 0),
      BINARY(not_equal, 4, 11, 3, 1, 1),
      BINARY(less, 4, 11, 3, 1, 0),
      BINARY(less_signed, 4, 11, 3, 1, 1),
      BINARY(less_equal, 4, 11, 3, 1, 0),
      BINARY(less_equal_signed, 4, 11, 3, 1, 1),
      BINARY(logical_and, 1, 1, 1, 1, 1),
      BINARY(logical_and, 1, 1, 0, 1, 0),
      BINARY(logical_or, 1, 1, 0, 1, 1),
      BINARY(logical_or, 1, 0, 0, 1, 0),
      BINARY(implies, 1, 0, 0, 1, 1),
      BINARY(implies, 1, 1, 0, 1, 0),
      BINARY(equivalent, 1, 0, 0, 1, 1),
      BINARY(equivalent, 1, 0, 1, 1, 0),
      OTHER(4, 4, 11, 0, 4, 4, m.not_(x)),
      OTHER(1, 1, 1, 0, 1, 0, m.logical_not(x)),
      OTHER(4, 4, 11, 0, 6, 11, m.zero_extend(x, 6)),
      OTHER(4, 4, 11, 0, 6, 59, m.sign_extend(x, 6)),
      OTHER(4, 4, 11, 0, 2, 3, m.truncate(x, 2)),
      OTHER(1, 4, 0, 9, 4, 9, m.select(x, m.constant(4, 2), y)),
      OTHER(4, 4, 11, 0, 1, 1,
            m.inside(x, std::array{crv::Range{0, 1}, crv::Range{10, 12}})),
      OTHER(4, 4, 11, 0, 1, 1,
            m.inside_signed(x, std::array{crv::SignedRange{-6, -4}})),
      OTHER(2, 4, 3, 0, 4, 8, m.table(x, 4, std::array<std::uint64_t, 4>{5, 6, 7, 8})),
      OTHER(4, 4, 11, 0, 3, 3, m.count_ones(x, 3)),
      OTHER(4, 4, 11, 11, 1, 0, m.unique(std::array{x, y})),
      OTHER(4, 4, 11, 3, 4, 9, m.sum(4, std::array{x, y, x})),
  };
  Random random;
  for (const Case &row : cases) {
    Builder m;
    const Expr a = m.variable(row.a_width).expr;
    const Expr b = m.variable(row.b_width).expr;
    const Expr result = m.variable(row.width).expr;
    m.constraint(m.block(), m.equal(row.apply(m, a, b), result));
    crv::Solver solver = solver_for(m);
    const std::array<crv::Value, 3> values{crv::known(row.a), crv::known(row.b),
                                           crv::random_value};
    const std::array<std::uint8_t, 1> enabled{1};
    const crv::SolveResult solved = solver.solve(values, enabled, random);
    CHECK(solved.status == Status::Solved);
    if (solved.values[2] != row.expected) {
      std::fprintf(stderr, "case %td\n", &row - cases);
    }
    CHECK(solved.values[2] == row.expected);
  }
}

void declared_values() {
  Builder m;
  const crv::Variable x = m.variable_in(4, std::array{crv::Range{3, 3}});
  CHECK(x.index == 0);
  crv::Solver solver = solver_for(m);
  Random random;
  const std::array<crv::Value, 1> values{crv::random_value};
  const crv::SolveResult result = solver.solve(values, {}, random);
  CHECK(result.status == Status::Solved && result.values[0] == 3);
}

std::string first_error(Builder &m) {
  crv::Finished finished = m.finish();
  CHECK(!finished.model);
  return finished.error;
}

void errors() {
  Builder m;
  const Expr narrow = m.variable(4).expr;
  const Expr wide = m.variable(8).expr;
  CHECK(m.error() == nullptr);
  m.add(narrow, wide);
  // The error is there after the call that made it, and later ones do not replace it.
  const std::string mismatch = "`add`, operand 1: width 8 where 4 is required";
  CHECK(m.error() == mismatch);
  m.variable(65);
  CHECK(m.error() == mismatch);
  CHECK(first_error(m) == mismatch);

  // finish left the builder empty, so it can be used again.
  CHECK(m.error() == nullptr);
  const Expr bad = m.variable(65).expr;
  m.constraint(m.block(), m.equal(bad, m.constant(4, 100)));
  CHECK(first_error(m) == "`variable`: width 65 is not from 1 to 64");

  m.constraint(m.block(), Expr{7});
  CHECK(first_error(m) == "`constraint`, operand 0: no expression has the number 7");

  m.constraint(crv::BlockId{2}, m.constant(1, 1));
  CHECK(first_error(m) == "`constraint`: no block has the number 2");

  CrvBuilder *raw = crv_builder_new();
  const CrvExpr x = crv_builder_variable(raw, 1).expr;
  crv_builder_binary(raw, 1000, x, x);
  CrvBytes bytes{};
  CHECK(!crv_builder_finish(raw, &bytes));
  CHECK(std::string(reinterpret_cast<char *>(bytes.data), bytes.length) ==
        "`binary`: no operator has the number 1000");
  crv_bytes_free(bytes);
  crv_builder_free(raw);

  // A panic: the builder keeps failing. An error before it is still the first.
  for (const bool earlier : {false, true}) {
    CrvBuilder *broken = crv_builder_new();
    if (earlier) {
      crv_builder_variable(broken, 65);
    }
    const std::string expected = earlier
                                     ? "`variable`: width 65 is not from 1 to 64"
                                     : "a null array of 2 elements";
    crv_builder_unique(broken, nullptr, 2);
    CHECK(crv_builder_variable(broken, 1).expr.number == 0);
    for (int call = 0; call < 2; ++call) {
      CHECK(crv_builder_error(broken) == expected);
      CHECK(!crv_builder_finish(broken, &bytes));
      CHECK(std::string(reinterpret_cast<char *>(bytes.data), bytes.length) ==
            expected);
      crv_bytes_free(bytes);
    }
    crv_builder_free(broken);
  }

  const Builder moved = std::move(m);
  CHECK(std::strcmp(m.error(), "there is no builder") == 0);
  CHECK(first_error(m) == "there is no builder");

  const std::array<std::uint8_t, 3> junk{1, 2, 3};
  CHECK(!crv::Solver::make(junk));
  CHECK(!crv::Solver::make({}));
}

} // namespace

int main() {
  example_and_statuses();
  arguments_are_copied();
  limit_reached();
  operators();
  declared_values();
  errors();
}
