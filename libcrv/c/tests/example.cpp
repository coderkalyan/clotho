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
using crv::Status;

using Bytes = std::vector<std::uint8_t>;

// The bytes of the model of a builder of crv.h, which is freed.
Bytes finished(crv_builder *builder) {
  crv_bytes bytes{};
  CHECK(crv_builder_finish(builder, &bytes));
  Bytes result(bytes.data, bytes.data + bytes.length);
  crv_bytes_free(bytes);
  crv_builder_free(builder);
  return result;
}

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
    const crv::Part part = crv::part(model, values, enabled, {}, {});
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

// b - a <= 3 at 32 bits, which tries almost never hit.
void approximate() {
  Builder m;
  const Expr a = m.variable(32).expr;
  const Expr b = m.variable(32).expr;
  m.constraint(m.block(), m.less_equal(m.subtract(b, a), m.constant(32, 3)));
  One solver = solver_for(m);
  Random random;
  const std::array<crv::Value, 2> values{crv::random_value, crv::random_value};
  const std::array<std::uint8_t, 1> enabled{1};
  const crv::SolveResult result = solver.solve(values, enabled, random);
  CHECK(result.status == Status::Solved && result.approximate);
  const auto x = result.values;
  CHECK(static_cast<std::uint32_t>(x[1] - x[0]) <= 3);
  CHECK(result.constraints.size() == 1 && result.constraints[0].constraint == 0);
}

// A method of the wrapper and the call of crv.h that it stands for, applied to two
// variables.
struct Case {
  Expr (*apply)(Builder &, Expr, Expr);
  crv_expr (*direct)(crv_builder *, crv_expr, crv_expr);
  std::uint32_t x_width, y_width;
};

#define OPERATION(x_width, y_width, wrapped, direct)                                   \
  Case {                                                                               \
    [](Builder &m, [[maybe_unused]] Expr x, [[maybe_unused]] Expr y) {                 \
      return m.wrapped;                                                                \
    },                                                                                 \
        [](crv_builder *b, [[maybe_unused]] crv_expr x, [[maybe_unused]] crv_expr y) {    \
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
    crv_builder *raw = crv_builder_new();
    const crv_expr raw_x = crv_builder_variable(raw, row.x_width).expr;
    const crv_expr raw_y = crv_builder_variable(raw, row.y_width).expr;
    const crv_expr raw_result = row.direct(raw, raw_x, raw_y);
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
  crv_builder *raw = crv_builder_new();
  const crv_expr raw_len = crv_builder_variable_in(raw, 8, values, 1).expr;
  const crv_expr raw_max = crv_builder_variable(raw, 8).expr;
  const std::uint32_t raw_first = crv_builder_block(raw);
  const std::uint32_t raw_second = crv_builder_block(raw);
  const crv_expr four = crv_builder_constant(raw, 8, 4);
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
      crv::part(*first, object_values, enabled, {}, {}),
      crv::part(*second, site_values, enabled, links, {})};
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
  const crv::Part unknown = crv::part(crv::ModelId{2}, object_values, enabled, {}, {});
  CHECK(solver.solve({&unknown, 1}, random).status == Status::InternalError);
  CHECK(std::strcmp(solver.error(), "no model has the number 2") == 0);
  CHECK(!solver.add(object));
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
  crv_builder *raw = crv_builder_new();
  const crv_expr x = crv_builder_variable(raw, 1).expr;
  crv_builder_binary(raw, 1000, x, x);
  crv_bytes bytes{};
  CHECK(!crv_builder_finish(raw, &bytes));
  CHECK(std::string(reinterpret_cast<char *>(bytes.data), bytes.length) ==
        "`binary`: no operator has the number 1000");
  crv_bytes_free(bytes);
  crv_builder_free(raw);

  crv_builder *null_array = crv_builder_new();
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

// rand bit [3:0] x, w;  rand bit signed [3:0] s;  bit on;
// constraint c { if (on) x dist {1 := 1, [4:5] := 1, [8:11] :/ 1}; }
void distributions() {
    Builder    m;
    const Expr x       = m.variable(4).expr;
    const Expr w       = m.variable(4).expr;
    const Expr on      = m.variable(1).expr;
    const auto number  = [&](std::uint64_t value) { return m.constant(4, value); };
    const Expr          one     = number(1);
    const auto          from    = [&](Expr v, std::uint64_t low, std::uint64_t high) {
        const crv::Range range[] = { { low, high } };
        return m.inside(v, range);
    };
    const crv::DistItem items[] = {
        crv::value_item(m.equal(x, one), one, one),
        crv::each_item(from(x, 4, 5), number(4), number(5), one),
        crv::range_item(from(x, 8, 11), number(8), number(11), one),
    };
    CHECK(m.dist(m.block(), { &on, 1 }, x, items).index == 0);
    // The same with a default, and a weight that reads the first.
    const crv::DistItem weighted[] = { crv::value_item(m.equal(w, one), one, x),
                                       crv::default_item(m.constant(1, 1), one) };
    CHECK(m.dist(m.block(), {}, w, weighted).index == 1);
    // constraint d { s dist {[-2:1] := 1, 5 := 4}; }
    const Expr          s       = m.variable(4).expr;
    const crv::DistItem signs[] = {
        crv::each_item(m.any_of(std::array{ from(s, 14, 15), from(s, 0, 1) }), number(14), one, one, true),
        crv::value_item(m.equal(s, number(5)), number(5), number(4))
    };
    CHECK(m.dist(m.block(), {}, s, signs).index == 2);
    CHECK(m.error() == nullptr);
    One                               solver = solver_for(m);
    Random                            random;
    std::array<crv::Value, 4>         values{ crv::random_value, crv::random_value, crv::known(1), crv::random_value };
    const std::array<std::uint8_t, 3> first{ 1, 0, 1 };
    int                               counts[16] = {};
    int                               signed_counts[16] = {};
    for (int call = 0; call < 400; ++call) {
        const crv::SolveResult result = solver.solve(values, first, random);
        CHECK(result.status == Status::Solved);
        ++counts[result.values[0]];
        ++signed_counts[result.values[3]];
    }
    // 1/8 for each of -2 to 1, which are 14, 15, 0 and 1 unsigned, and 1/2 for 5.
    CHECK(signed_counts[14] > 25 && signed_counts[15] > 25 && signed_counts[0] > 25 && signed_counts[1] > 25);
    CHECK(signed_counts[5] > 150 && signed_counts[5] < 250);
    CHECK(signed_counts[14] + signed_counts[15] + signed_counts[0] + signed_counts[1] + signed_counts[5] == 400);
    // 1/4, 1/4 and 1/4 for 1, 4 and 5; 1/16 for each of 8 to 11.
    CHECK(counts[1] > 60 && counts[4] > 60 && counts[5] > 60 && counts[8] < 60);
    CHECK(counts[1] + counts[4] + counts[5] + counts[8] + counts[9] + counts[10] + counts[11] == 400);
    const std::array<std::uint8_t, 3> both{ 1, 1, 1 };
    // The second reads `x` in a weight, so the first comes first and keeps its weights.
    const crv::SolveResult read = solver.solve(values, both, random);
    CHECK(read.status == Status::Solved && !read.approximate && read.weights.empty());

    // Two distributions whose variables a constraint connects are chosen together.
    Builder            both_ways;
    const Expr         a      = both_ways.variable(1).expr;
    const Expr         b      = both_ways.variable(1).expr;
    const crv::BlockId joined = both_ways.block();
    both_ways.constraint(joined, both_ways.equal(a, b));
    for (const Expr each : { a, b }) {
        const Expr          zero  = both_ways.constant(1, 0);
        const Expr          unit  = both_ways.constant(1, 1);
        const crv::DistItem two[] = { crv::value_item(both_ways.equal(each, zero), zero, unit),
                                      crv::value_item(both_ways.equal(each, unit), unit, unit) };
        both_ways.dist(joined, {}, each, two);
    }
    One                               pair = solver_for(both_ways);
    const std::array<crv::Value, 2>   two_random{ crv::random_value, crv::random_value };
    const std::array<std::uint8_t, 1> enabled{ 1 };
    const crv::SolveResult            roughly = pair.solve(two_random, enabled, random);
    CHECK(roughly.status == Status::Solved && roughly.approximate);
    CHECK(roughly.weights.size() == 2 && roughly.constraints.empty());

    Builder             wrong;
    const Expr          y = wrong.variable(4).expr;
    const crv::DistItem item{ 7, y, y, y, y };
    wrong.dist(wrong.block(), {}, y, { &item, 1 });
    CHECK(wrong.error() != nullptr);
}

// The size of an array is chosen with `ack dist {0 := 1, 1 := 1}` beside
// `if (ack) size == 2; else size == 3;`, and the next solve takes its item.
static void sizes() {
    Builder             m;
    const Expr          ack     = m.variable(1).expr;
    const Expr          size    = m.variable(4).expr;
    const Expr          element = m.variable(4).expr;
    const Expr          zero    = m.constant(1, 0);
    const Expr          one     = m.constant(1, 1);
    const Expr          weight  = m.constant(4, 1);
    const crv::DistItem items[] = { crv::value_item(m.equal(ack, zero), zero, weight),
                                    crv::value_item(m.equal(ack, one), one, weight) };
    const crv::BlockId  chosen  = m.block();
    m.dist(chosen, {}, ack, items);
    const Expr two   = m.equal(size, m.constant(4, 2));
    const Expr three = m.equal(size, m.constant(4, 3));
    m.constraint(chosen, m.select(ack, two, three));
    m.constraint(m.block(), m.equal(element, size));
    One    solver = solver_for(m);
    Random random;
    for (int k = 0; k < 20; ++k) {
        crv::Call                          call;
        std::array<crv::Value, 3>          values{ crv::random_value, crv::random_value, crv::random_value };
        const std::array<std::uint8_t, 2>  first{ 1, 0 };
        const std::array<std::uint8_t, 2>  all{ 1, 1 };
        const std::array<std::uint32_t, 1> sized{ 1 };
        const std::array<crv::Part, 1>     round{ crv::call_part(solver.model, values, first, 0, sized, {}, {}) };
        const crv::SolveResult             chose = call.solve(solver.solver, round, random);
        CHECK(chose.status == Status::Solved);
        const std::uint64_t taken = chose.values[0];
        values[1]                 = crv::known(chose.values[1]);
        const std::array<crv::Part, 1> last{ crv::call_part(solver.model, values, all, 0, {}, {}, {}) };
        const crv::SolveResult         done = call.solve(solver.solver, last, random);
        CHECK(done.status == Status::Solved && done.values[0] == taken);
    }
}

// `soft x == 1; soft x == 2;` keeps the stronger one; a soft constraint that reads a
// missing value is discarded.
static void soft_constraints() {
    Builder                            m;
    const Expr                         x       = m.variable(4).expr;
    const Expr                         element = m.variable(4).expr;
    const crv::BlockId                 block   = m.block();
    const std::array<std::uint32_t, 1> low{ 0 };
    const std::array<std::uint32_t, 1> high{ 1 };
    const std::array<std::uint32_t, 1> highest{ 2 };
    m.soft(block, {}, m.equal(x, m.constant(4, 1)), high);
    m.soft(block, {}, m.equal(x, m.constant(4, 2)), low);
    m.soft(block, {}, m.equal(x, element), highest);
    CHECK(m.error() == nullptr);
    One                              solver = solver_for(m);
    Random                           random;
    const std::array<crv::Value, 2>  values{ crv::random_value, crv::missing_value };
    const std::array<std::uint8_t, 1> enabled{ 1 };
    const crv::SolveResult           result = solver.solve(values, enabled, random);
    CHECK(result.status == Status::Solved && result.values[0] == 1);
    CHECK(result.soft.size() == 3 && result.soft[0].constraint == 2);
    CHECK(result.soft[0].outcome == CRV_SOFT_OUTCOME_MISSING);
    CHECK(result.soft[1].outcome == CRV_SOFT_OUTCOME_KEPT);
    CHECK(result.soft[2].outcome == CRV_SOFT_OUTCOME_CONFLICT);

    // `disable soft x` above all of them discards what reads `x`.
    Builder                  d;
    const crv::Variable      v = d.variable(4);
    const Expr               y = v.expr;
    const crv::BlockId       b = d.block();
    const std::array<crv::Variable, 1> operands{ v };
    d.soft(b, {}, d.equal(y, d.constant(4, 1)), low);
    d.disable_soft(b, {}, operands, high);
    CHECK(d.error() == nullptr);
    One                              disabled = solver_for(d);
    const std::array<crv::Value, 1>  only{ crv::random_value };
    const crv::SolveResult           free = disabled.solve(only, enabled, random);
    CHECK(free.status == Status::Solved);
    CHECK(free.soft.size() == 1 && free.soft[0].outcome == CRV_SOFT_OUTCOME_DISABLED);
}

// `d.sum() == total` over an array of two elements: the class's part has the list, and a
// part for each element gives it its output.
static void lists() {
  Builder owner;
  const Expr total = owner.variable(4).expr;
  const Expr present = owner.constant(1, 1);
  const crv::List sum = owner.list(CRV_LIST_OPERATION_SUM, 4, present, {});
  owner.constraint(owner.block(), owner.equal(sum.expr, total));
  Builder element;
  CHECK(element.output(element.variable(4).expr) == 0);

  crv::Solver solver;
  const std::vector<std::uint8_t> owner_model = model_of(owner);
  const std::vector<std::uint8_t> element_model = model_of(element);
  const crv::ModelId owner_id = solver.add(owner_model).value();
  const crv::ModelId element_id = solver.add(element_model).value();
  const std::array<std::uint8_t, 1> enabled{1};
  const std::array<crv::Value, 1> wanted{crv::known(9)};
  const std::array<crv::Value, 1> random_element{crv::random_value};
  const crv::Part owner_part = crv::part(owner_id, wanted, enabled, {}, {});
  const crv::Part of_element =
      crv::member(crv::part(element_id, random_element, {}, {}, {}), 0, sum.index);
  const std::array<crv::Part, 3> parts{owner_part, of_element, of_element};
  Random random;
  const crv::SolveResult result = solver.solve(parts, random);
  CHECK(result.status == Status::Solved);
  CHECK(((result.values[1] + result.values[2]) & 15) == 9);

  // A walk from the constraint reaches the elements.
  std::array<int, 3> reached{};
  CHECK(solver.reach(parts, false, [&](std::uint32_t, std::uint32_t, std::uint32_t part,
                                       std::uint32_t) { ++reached[part]; }));
  CHECK(reached[0] == 0 && reached[1] == 1 && reached[2] == 1);

  // Later parts read elements without giving them again: of list 1 of part 3, by list 0
  // of part 5, and of list 0 of part 0, by list 1 of part 6.
  Builder lender;
  const Expr there = lender.constant(1, 1);
  const crv::List none = lender.list(CRV_LIST_OPERATION_SUM, 4, there, {});
  const crv::List odd = lender.list(CRV_LIST_OPERATION_SUM, 4, there, {});
  const Expr zero = lender.constant(4, 0);
  lender.constraint(lender.block(), lender.equal(none.expr, zero));
  lender.constraint(lender.block(), lender.equal(odd.expr, lender.variable(4).expr));
  Builder first;
  const crv::List same = first.list(CRV_LIST_OPERATION_SUM, 4, first.constant(1, 1), {});
  first.constraint(first.block(), first.equal(same.expr, first.variable(4).expr));
  Builder second;
  const Expr ready = second.constant(1, 1);
  const crv::List unused = second.list(CRV_LIST_OPERATION_SUM, 4, ready, {});
  const crv::List again = second.list(CRV_LIST_OPERATION_SUM, 4, ready, {});
  second.constraint(second.block(), second.equal(unused.expr, second.constant(4, 0)));
  second.constraint(second.block(), second.equal(again.expr, second.variable(4).expr));
  const std::vector<std::uint8_t> lender_model = model_of(lender);
  const std::vector<std::uint8_t> first_model = model_of(first);
  const std::vector<std::uint8_t> second_model = model_of(second);
  const crv::ModelId lender_id = solver.add(lender_model).value();
  const crv::ModelId first_id = solver.add(first_model).value();
  const crv::ModelId second_id = solver.add(second_model).value();
  const std::array<std::uint8_t, 2> both_on{1, 1};
  const std::array<crv::Value, 1> anything{crv::random_value};
  const std::array<crv::Value, 1> five{crv::known(5)};
  const std::array<crv::Borrowed, 1> from_lender{{{same.index, 3, odd.index}}};
  const std::array<crv::Borrowed, 1> from_owner{{{again.index, 0, sum.index}}};
  const std::array<crv::Part, 7> three{
      owner_part,
      of_element,
      of_element,
      crv::part(lender_id, anything, both_on, {}, {}),
      crv::member(crv::part(element_id, five, {}, {}, {}), 3, odd.index),
      crv::borrowing(crv::part(first_id, anything, enabled, {}, {}), from_lender),
      crv::borrowing(crv::part(second_id, anything, both_on, {}, {}), from_owner)};
  const crv::SolveResult shared = solver.solve(three, random);
  CHECK(shared.status == Status::Solved);
  CHECK(shared.values[5] == 5);
  CHECK(shared.values[6] == 9);
}

// rand bit s;  rand bit [31:0] d;
// constraint c { s -> d == 0;  solve s before d; }
static void orderings() {
    Builder             m;
    const crv::Variable s     = m.variable(1);
    const crv::Variable d     = m.variable(32);
    const crv::BlockId  block = m.block();
    m.constraint(block, m.implies(s.expr, m.equal(d.expr, m.constant(32, 0))));
    m.solve_before(block, { &s, 1 }, { &d, 1 });
    One solver = solver_for(m);

    Random                            random;
    const std::array<std::uint8_t, 1> enabled{ 1 };
    const std::array<crv::Value, 2>   values{ crv::random_value, crv::random_value };
    int                               set = 0;
    for (int call = 0; call < 200; ++call) {
        const crv::SolveResult result = solver.solve(values, enabled, random);
        CHECK(result.status == Status::Solved && !result.approximate);
        set += result.values[0] == 1;
        CHECK(result.values[0] == 0 || result.values[1] == 0);
    }
    // Half of the calls, where without the ordering it would be one of 2^32 + 1.
    CHECK(set > 60 && set < 140);

    // `solve d before s;` as well makes a circle.
    Builder             circle;
    const crv::Variable a = circle.variable(1);
    const crv::Variable b = circle.variable(1);
    circle.block();
    const crv::BlockId second = circle.block();
    circle.solve_before(second, { &a, 1 }, { &b, 1 });
    circle.solve_before(second, { &b, 1 }, { &a, 1 });
    One                               failing = solver_for(circle);
    const std::array<std::uint8_t, 2> both{ 1, 1 };
    const crv::SolveResult            result = failing.solve(values, both, random);
    CHECK(result.status == Status::CircularOrder && result.part == 0 && result.block.index == 1);
}

int main() {
  model();
  example_and_statuses();
  arguments_are_copied();
  parts();
  approximate();
  operators();
  declared_values();
  errors();
  distributions();
  sizes();
  soft_constraints();
  lists();
  orderings();
}
