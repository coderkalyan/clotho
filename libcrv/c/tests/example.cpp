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

std::vector<std::uint8_t> model_of(Builder &m) {
  crv::Finished finished = m.finish();
  CHECK(finished.model && finished.error.empty());
  return *finished.model;
}

// A solver of one model, to call with the values and flags of that one part.
struct One {
  crv::Solver solver;
  crv::ModelId model;

  template <class Random>
  crv::SolveResult solve(std::span<const crv::Value> values,
                         std::span<const std::uint8_t> enabled, Random &&random) {
    const crv::Part part = crv::part(model, values, enabled);
    return solver.solve({&part, 1}, random);
  }
  const char *error() const { return solver.error(); }
};

One solver_for(Builder &m) {
  crv::Solver solver;
  const std::optional<crv::ModelId> model = solver.add(model_of(m));
  CHECK(model && model->index == 0);
  return {std::move(solver), *model};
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
  One solver = solver_for(m);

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
  const One moved = std::move(solver);
  CHECK(solver.solve(values, enabled, random).status == Status::InternalError);
  CHECK(std::strcmp(solver.error(), "there is no solver") == 0);
}

// The source may change the arguments, which are read before it is first called.
void arguments_are_copied() {
  Builder m;
  const Expr x = m.variable(8).expr;
  const Expr limit = m.variable(8).expr;
  m.constraint(m.block(), m.less(x, limit));
  One solver = solver_for(m);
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
  One solver = solver_for(m);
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
    One solver = solver_for(m);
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
  One solver = solver_for(m);
  Random random;
  const std::array<crv::Value, 1> values{crv::random_value};
  const crv::SolveResult result = solver.solve(values, {}, random);
  CHECK(result.status == Status::Solved && result.values[0] == 3);
}

// A class with `rand bit [7:0] x; constraint c { x < 100; }`, and the constraint
// `x > 90 && y == x + 1` of a call site, where `y` is its own.
void parts() {
  Builder m;
  const Expr x = m.variable(8).expr;
  m.constraint(m.block(), m.less(x, m.constant(8, 100)));
  const std::vector<std::uint8_t> object = model_of(m);
  const Expr y = m.variable(8).expr;
  const Expr own_x = m.variable(8).expr;
  const crv::BlockId with = m.block();
  m.constraint(with, m.less(m.constant(8, 90), own_x));
  m.constraint(with, m.equal(y, m.add(own_x, m.constant(8, 1))));
  const std::vector<std::uint8_t> site = model_of(m);

  crv::Solver solver;
  const std::optional<crv::ModelId> first = solver.add(object);
  const std::optional<crv::ModelId> second = solver.add(site);
  CHECK(first && second && second->index == 1);
  const std::array<crv::Value, 1> object_values{crv::random_value};
  std::array<crv::Value, 2> site_values{crv::random_value, crv::error_value};
  const std::array<std::uint8_t, 1> enabled{1};
  // The second variable of the site is the first of the object.
  const std::array<crv::Link, 1> links{crv::Link{1, 0, 0}};
  const std::array<crv::Part, 2> call{
      crv::part(*first, object_values, enabled),
      crv::part(*second, site_values, enabled, links)};
  Random random;
  for (int i = 0; i < 100; ++i) {
    const crv::SolveResult result = solver.solve(call, random);
    CHECK(result.status == Status::Solved && result.values.size() == 3);
    const auto v = result.values;
    CHECK(v[0] > 90 && v[0] < 100 && v[1] == v[0] + 1 && v[2] == v[0]);
  }
  site_values[0] = crv::error_value;
  const crv::SolveResult invalid = solver.solve(call, random);
  CHECK(invalid.status == Status::InvalidConstraint);
  CHECK(invalid.part == 1 && invalid.constraint.index == 1);

  // A number that the solver did not give.
  const crv::Part unknown = crv::part(crv::ModelId{2}, object_values, enabled);
  CHECK(solver.solve({&unknown, 1}, random).status == Status::InternalError);
  CHECK(std::strcmp(solver.error(), "no model has the number 2") == 0);
  CHECK(!solver.add(object));
}

void cycles() {
  // randc bit [1:0] x, y; constraint x != y;
  Builder m;
  const Expr x = m.variable(2).expr;
  const Expr y = m.variable(2).expr;
  m.constraint(m.block(), m.not_equal(x, y));
  crv::Solver solver;
  const std::optional<crv::ModelId> id = solver.add(model_of(m));
  CHECK(id);
  const std::array<crv::Value, 2> values{crv::random_value, crv::random_value};
  const std::array<std::uint8_t, 1> enabled{1};
  const crv::Part part = crv::part(*id, values, enabled);
  std::array<crv::CycleState, 2> state{};
  const std::array<crv::Cycle, 2> kept{crv::Cycle{0, 0, &state[0]},
                                       crv::Cycle{0, 1, &state[1]}};
  Random random;
  unsigned seen = 0;
  for (int i = 0; i < 4; ++i) {
    const crv::SolveResult result = solver.cycle({&part, 1}, kept, random);
    CHECK(result.status == Status::Solved && result.values.size() == 2);
    CHECK(result.values[0] != result.values[1]);
    CHECK((seen & 1U << result.values[0]) == 0);
    seen |= 1U << result.values[0];
    CHECK(state[0].used[0] == seen && state[0].permitted != 0);
  }

  // Without a constraint, a cycle of 1000 values takes each once.
  crv::CycleState free{};
  std::vector<bool> taken(1000);
  Random words;
  const auto next = [](void *source) noexcept -> std::uint64_t {
    return (*static_cast<Random *>(source))();
  };
  for (int i = 0; i < 1000; ++i) {
    const std::uint64_t ordinal = crv_cycle_next(&free, 1000, next, &words);
    CHECK(ordinal < 1000 && !taken[ordinal]);
    taken[ordinal] = true;
  }
  CHECK(free.used[0] == 1000 && free.permitted == 0);
}

// A class with `soft x == 3; soft y == 5;`, and a call site with `soft x == 4;
// disable soft y if on;`: the later one wins, and `y` is free while `on` is 1.
void soft_constraints() {
  Builder m;
  const crv::Variable x = m.variable(8);
  const crv::Variable y = m.variable(8);
  const crv::BlockId block = m.block();
  m.soft(block, m.equal(x.expr, m.constant(8, 3)));
  m.soft(block, m.equal(y.expr, m.constant(8, 5)));
  const std::vector<std::uint8_t> object = model_of(m);
  const crv::Variable site_x = m.variable(8);
  const crv::Variable site_y = m.variable(8);
  const crv::Variable on = m.variable(1);
  const crv::BlockId with = m.block();
  m.soft(with, m.equal(site_x.expr, m.constant(8, 4)));
  m.disable_soft(with, std::array{site_y}, on.expr);
  const std::vector<std::uint8_t> site = model_of(m);

  crv::Solver solver;
  const std::optional<crv::ModelId> first = solver.add(object);
  const std::optional<crv::ModelId> second = solver.add(site);
  CHECK(first && second);
  const std::array<crv::Value, 2> object_values{crv::random_value, crv::random_value};
  std::array<crv::Value, 3> site_values{crv::random_value, crv::random_value,
                                        crv::known(0)};
  const std::array<std::uint8_t, 1> enabled{1};
  const std::array<crv::Link, 2> links{crv::Link{0, 0, 0}, crv::Link{1, 0, 1}};
  const std::array<crv::Part, 2> call{
      crv::part(*first, object_values, enabled),
      crv::part(*second, site_values, enabled, links)};
  Random random;
  crv::SolveResult result = solver.solve(call, random);
  CHECK(result.status == Status::Solved && !result.approximate);
  CHECK(result.values[0] == 4 && result.values[1] == 5);
  site_values[2] = crv::known(1);
  int others = 0;
  for (int i = 0; i < 100; ++i) {
    result = solver.solve(call, random);
    CHECK(result.status == Status::Solved && result.values[0] == 4);
    others += result.values[1] != 5;
  }
  CHECK(others > 90);
  site_values[2] = crv::error_value;
  result = solver.solve(call, random);
  CHECK(result.status == Status::InvalidDisable);
  CHECK(result.part == 1 && result.block.index == 0 && result.values.empty());

  // A soft distribution gives way to a hard constraint.
  const crv::Variable z = m.variable(8);
  const crv::BlockId hard = m.block();
  const Expr seven = m.constant(8, 7);
  const std::array items{crv::per_value(seven, seven, m.constant(8, 1))};
  m.soft_dist(hard, z.expr, items);
  m.constraint(hard, m.less(z.expr, seven));
  One one = solver_for(m);
  const std::array<crv::Value, 1> random_z{crv::random_value};
  result = one.solve(random_z, enabled, random);
  CHECK(result.status == Status::Solved && result.values[0] < 7);
}

// `x dist {[0:3] := 1, 7 := 4}`, where 7 is half of the weight, and a signed one
// under a guard with a default.
void distributions() {
  Builder m;
  const Expr x = m.variable(8).expr;
  const Expr y = m.variable(4).expr;
  const Expr wanted = m.variable(1).expr;
  const crv::BlockId block = m.block();
  const Expr one = m.constant(8, 1);
  const Expr seven = m.constant(8, 7);
  const std::array items{
      crv::per_value(m.constant(8, 0), m.constant(8, 3), one),
      crv::per_value(seven, seven, m.constant(8, 4))};
  CHECK(m.dist(block, x, items).index == 0);
  // y is in -2..-1 three times out of four, while `wanted` is 1.
  const std::array signed_items{
      crv::per_range(m.constant(4, 14), m.constant(4, 15), m.constant(8, 3)),
      crv::default_item(one)};
  CHECK(m.dist_signed(block, y, signed_items, wanted).index == 1);
  CHECK(m.error() == nullptr);
  One solver = solver_for(m);
  const std::array<crv::Value, 3> values{crv::random_value, crv::random_value,
                                         crv::known(1)};
  const std::array<std::uint8_t, 1> enabled{1};
  Random random;
  int sevens = 0;
  int negative = 0;
  for (int call = 0; call < 2000; ++call) {
    const crv::SolveResult result = solver.solve(values, enabled, random);
    CHECK(result.status == Status::Solved && !result.approximate);
    CHECK(result.values[0] <= 3 || result.values[0] == 7);
    sevens += result.values[0] == 7;
    negative += result.values[1] >= 14;
  }
  CHECK(sevens > 900 && sevens < 1100);
  CHECK(negative > 1400 && negative < 1600);
}

// `s -> d == 0` in a class, and `solve s before d` at a call site, which makes `s` 1
// in half of the calls instead of in one of the 9 solutions.
void solve_before() {
  Builder m;
  const crv::Variable s = m.variable(1);
  const crv::Variable d = m.variable(3);
  m.constraint(m.block(), m.implies(s.expr, m.equal(d.expr, m.constant(3, 0))));
  const std::vector<std::uint8_t> object = model_of(m);
  const crv::Variable site_s = m.variable(1);
  const crv::Variable site_d = m.variable(3);
  const crv::BlockId with = m.block();
  m.solve_before(with, std::array{site_s}, std::array{site_d});
  const std::vector<std::uint8_t> site = model_of(m);
  const crv::Variable x = m.variable(1);
  const crv::BlockId circle = m.block();
  m.block();
  m.solve_before(circle, std::array{x}, std::array{x});
  const std::vector<std::uint8_t> circular = model_of(m);

  crv::Solver solver;
  const std::optional<crv::ModelId> first = solver.add(object);
  const std::optional<crv::ModelId> second = solver.add(site);
  const std::optional<crv::ModelId> third = solver.add(circular);
  CHECK(first && second && third);
  const std::array<crv::Value, 2> values{crv::random_value, crv::random_value};
  const std::array<std::uint8_t, 1> enabled{1};
  const std::array<crv::Link, 2> links{crv::Link{0, 0, 0}, crv::Link{1, 0, 1}};
  const std::array<crv::Part, 2> call{
      crv::part(*first, values, enabled),
      crv::part(*second, values, enabled, links)};
  Random random;
  std::uint64_t ones = 0;
  for (int i = 0; i < 1000; ++i) {
    const crv::SolveResult result = solver.solve(call, random);
    CHECK(result.status == Status::Solved && !result.approximate);
    ones += result.values[0];
  }
  CHECK(ones > 400 && ones < 600);

  const std::array<crv::Value, 1> one_value{crv::random_value};
  const std::array<std::uint8_t, 2> both{1, 1};
  const std::array<crv::Part, 2> broken{call[0],
                                        crv::part(*third, one_value, both)};
  const crv::SolveResult result = solver.solve(broken, random);
  CHECK(result.status == Status::CircularOrder);
  CHECK(result.part == 1 && result.block.index == 0 && result.values.empty());
  CHECK(solver.error() == nullptr);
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
  CHECK(broken_by([](Builder &m) { m.disable_soft(crv::BlockId{3}, {}); }) ==
        "`disable_soft`: no block has the number 3");
  CHECK(broken_by([](Builder &m) {
          m.dist(crv::BlockId{5}, m.variable(8).expr, {});
        }) == "`dist`: no block has the number 5");
  CHECK(broken_by([](Builder &m) {
          const crv::BlockId block = m.block();
          const Expr z = m.variable(8).expr;
          const std::array<crv::DistItem, 1> unknown{crv::DistItem{9, z, z, z}};
          m.dist(block, z, unknown);
        }) == "`dist`: no operator has the number 9");
  CHECK(broken_by([](Builder &m) { m.solve_before(crv::BlockId{0}, {}, {}); }) ==
        "`solve_before`: no block has the number 0");
  CHECK(broken_by([](Builder &m) {
          m.solve_before(m.block(), {}, std::array{crv::Variable{3, {0}}});
        }) == "`solve_before`, operand 0: no variable has the number 3");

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

  const std::array<std::uint8_t, 3> junk{1, 2, 3};
  crv::Solver solver;
  const char *unreadable = "not a model written by this version of the library";
  CHECK(!solver.add(junk));
  CHECK(std::strcmp(solver.error(), unreadable) == 0);
  crv::Solver other;
  CHECK(!other.add({}));
  CHECK(std::strcmp(other.error(), unreadable) == 0);
}

} // namespace

int main() {
  example_and_statuses();
  arguments_are_copied();
  parts();
  cycles();
  solve_before();
  distributions();
  soft_constraints();
  limit_reached();
  operators();
  declared_values();
  errors();
}
