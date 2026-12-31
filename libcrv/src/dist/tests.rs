// SPDX-License-Identifier: MIT

//! `dist` (18.5.3) through [`Solver`](crate::Solver): the distributions that the LRM
//! fixes, the calls that are refused, and random problems against the enumeration of
//! [`weighted`].

use std::collections::BTreeMap;

use crate::model::{DistItem, Expr, Model, ModelBuilder};
use crate::reference::{One, SplitMix64, require, weighted};
use crate::request::{Cause, Link, Part, Request, Value};
use crate::solver::{SolveError, Solver};
use crate::width::Width;

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

/// Builds a distribution on an expression, with constant weights of 32 bits.
struct Items<'a> {
    m: &'a mut ModelBuilder,
    expr: Expr,
    items: Vec<DistItem>,
}

impl Items<'_> {
    fn number(&mut self, value: u64) -> Expr {
        let width = self.m.width(self.expr);
        self.m.constant(width, value)
    }

    fn weight(&mut self, value: u64) -> Expr {
        self.m.constant(width(32), value)
    }

    /// `value := weight`.
    fn value(mut self, value: u64, weight: u64) -> Self {
        let value = self.number(value);
        let weight = self.weight(weight);
        self.items.push(self.m.value_item(self.expr, value, weight));
        self
    }

    /// `[low:high] := weight`, or `:/ weight` with `divided`.
    fn range(mut self, low: u64, high: u64, weight: u64, divided: bool) -> Self {
        let weight = self.weight(weight);
        let (low, high) = (self.number(low), self.number(high));
        let item = self
            .m
            .range_item(self.expr, [low, high], weight, false, !divided);
        self.items.push(item);
        self
    }

    fn otherwise(mut self, weight: u64) -> Self {
        let weight = self.weight(weight);
        self.items.push(self.m.default_item(weight));
        self
    }

    fn require(self) {
        let block = self.m.block();
        self.m.dist(block, &[], self.expr, &self.items);
    }
}

fn dist(m: &mut ModelBuilder, expr: Expr) -> Items<'_> {
    Items {
        m,
        expr,
        items: Vec::new(),
    }
}

/// Draws `draws` calls of the model and tests with Pearson's chi-square that each
/// combination comes out with its probability, and no other.
fn assert_distribution(
    name: &str,
    model: Model,
    values: &[Value],
    expected: &[(Vec<u64>, f64)],
    draws: u32,
) {
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
    for _ in 0..draws {
        let drawn = solver.solve(request, &mut random);
        let drawn = drawn.unwrap_or_else(|error| panic!("{name}: {error}"));
        let Some(drawn) = drawn else {
            assert!(expected.is_empty(), "{name}: no solution");
            return;
        };
        *counts.entry(drawn.values.to_vec()).or_default() += 1;
    }
    assert!(
        !expected.is_empty(),
        "{name}: {counts:?}, but there is no solution"
    );
    for drawn in counts.keys() {
        let listed = expected.iter().any(|(values, _)| values == drawn);
        assert!(listed, "{name}: {drawn:?} cannot come out");
    }
    let statistic: f64 = expected
        .iter()
        .map(|(values, probability)| {
            let mean = f64::from(draws) * probability;
            let count = counts.get(values).copied().unwrap_or(0);
            (f64::from(count) - mean).powi(2) / mean
        })
        .sum();
    // As in the tests of `solver`: a failure by chance has probability 1e-6.
    let freedom = (expected.len() - 1).max(1) as f64;
    let spread = 2.0 / (9.0 * freedom);
    let limit = freedom * (1.0 - spread + 4.753 * spread.sqrt()).powi(3);
    assert!(
        statistic < limit,
        "{name}: {statistic} exceeds {limit}: {counts:?}"
    );
}

/// Each listed tuple of values with its probability.
fn table(rows: &[(&[u64], f64)]) -> Vec<(Vec<u64>, f64)> {
    let rows = rows.iter();
    rows.map(|&(values, p)| (values.to_vec(), p)).collect()
}

/// The model that `make` constrains over one random variable of `bits` bits, with
/// the probability of each value of it.
fn one(name: &str, bits: u32, make: fn(&mut ModelBuilder, Expr), expected: &[(u64, f64)]) {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(bits)).expr();
    make(&mut m, x);
    let expected: Vec<_> = expected.iter().map(|&(v, p)| (vec![v], p)).collect();
    assert_distribution(name, m.finish(), &[Value::Random], &expected, 20_000);
}

#[test]
fn weights_choose_items_and_share_ranges() {
    one(
        "weights select items",
        32,
        |m, x| {
            dist(m, x)
                .value(100, 1)
                .value(200, 2)
                .range(300, 300, 5, true)
                .require()
        },
        &[(100, 0.125), (200, 0.25), (300, 0.625)],
    );
    one(
        "`:=` weighs each value",
        32,
        |m, x| dist(m, x).range(100, 102, 1, false).value(103, 1).require(),
        &[(100, 0.25), (101, 0.25), (102, 0.25), (103, 0.25)],
    );
    one(
        "`:/` weighs the range",
        32,
        |m, x| {
            dist(m, x)
                .range(100, 102, 1, true)
                .range(103, 103, 1, true)
                .require()
        },
        &[(100, 1. / 6.), (101, 1. / 6.), (102, 1. / 6.), (103, 0.5)],
    );
    one(
        "shares of two items add",
        32,
        |m, x| dist(m, x).range(100, 102, 1, false).value(101, 1).require(),
        &[(100, 0.25), (101, 0.5), (102, 0.25)],
    );
    one(
        "a weight of 0 takes nothing from another item",
        32,
        |m, x| {
            dist(m, x)
                .range(100, 100, 0, true)
                .range(100, 102, 1, true)
                .require()
        },
        &[(100, 1. / 3.), (101, 1. / 3.), (102, 1. / 3.)],
    );
    one(
        "a weight is unsigned",
        8,
        |m, x| {
            dist(m, x)
                .value(0, u64::from(u32::MAX))
                .value(1, 1)
                .require()
        },
        &[(0, 1.0)],
    );
}

#[test]
fn other_constraints_leave_an_item_its_weight() {
    one(
        "an excluded item",
        32,
        |m, x| {
            dist(m, x)
                .value(100, 1)
                .value(200, 4)
                .value(300, 3)
                .require();
            let excluded = m.constant(width(32), 200);
            let other = m.not_equal(x, excluded);
            require(m, other);
        },
        &[(100, 0.25), (300, 0.75)],
    );
    let above_seven = |m: &mut ModelBuilder, x: Expr| {
        let seven = m.constant(width(32), 7);
        let above = m.less(seven, x);
        require(m, above);
    };
    let mut m = ModelBuilder::new();
    let x = m.variable(width(32)).expr();
    above_seven(&mut m, x);
    dist(&mut m, x)
        .range(0, 9, 1, false)
        .value(20, 10)
        .require();
    let expected = [(vec![8], 0.25), (vec![9], 0.25), (vec![20], 0.5)];
    let values = [Value::Random];
    assert_distribution("part of a range", m.finish(), &values, &expected, 20_000);
    let mut m = ModelBuilder::new();
    let x = m.variable(width(32)).expr();
    above_seven(&mut m, x);
    dist(&mut m, x).range(0, 9, 1, false).value(9, 2).require();
    let expected = [(vec![8], 5. / 12.), (vec![9], 7. / 12.)];
    assert_distribution("part of an overlap", m.finish(), &values, &expected, 20_000);
    one(
        "nothing is left",
        8,
        |m, x| {
            dist(m, x).value(1, 1000).value(3, 1).require();
            let two = m.constant(width(8), 2);
            let is = m.equal(x, two);
            require(m, is);
        },
        &[],
    );
    one(
        "the improbable value is the only one",
        8,
        |m, x| {
            dist(m, x).value(1, 1_000_000).value(3, 1).require();
            let three = m.constant(width(8), 3);
            let is = m.equal(x, three);
            require(m, is);
        },
        &[(3, 1.0)],
    );
}

/// A `dist` sets the probability of an item only; within one, the solutions are
/// equally likely (18.5.9), so x has as many shares as there are values of y above
/// it.
#[test]
fn within_an_item_the_solutions_are_equally_likely() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(2)).expr());
    let less = m.less(x, y);
    require(&mut m, less);
    dist(&mut m, x).range(0, 3, 1, false).require();
    let pairs = [(0, 1), (0, 2), (0, 3), (1, 2), (1, 3), (2, 3)];
    let expected: Vec<_> = pairs.map(|(x, y)| (vec![x, y], 1.0 / 6.0)).to_vec();
    let values = [Value::Random; 2];
    assert_distribution("x < y", m.finish(), &values, &expected, 6000);
}

#[test]
fn default_holds_what_no_item_matches() {
    let sixteenths: Vec<_> = (0..16).map(|v| (v, 1. / 16.)).collect();
    one(
        "on both sides of a range",
        4,
        |m, x| dist(m, x).otherwise(1).range(4, 11, 1, true).require(),
        &sixteenths,
    );
    one(
        "not the value of a weight of 0",
        2,
        |m, x| dist(m, x).value(0, 0).otherwise(1).require(),
        &[(1, 1. / 3.), (2, 1. / 3.), (3, 1. / 3.)],
    );
    one(
        "a range of which little is left",
        4,
        |m, x| {
            dist(m, x).range(0, 0, 1, true).otherwise(1).require();
            let two = m.constant(width(4), 2);
            let below = m.less(x, two);
            require(m, below);
        },
        &[(0, 0.5), (1, 0.5)],
    );
    one(
        "no value",
        1,
        |m, x| dist(m, x).value(0, 1).value(1, 1).otherwise(8).require(),
        &[(0, 0.5), (1, 0.5)],
    );
}

#[test]
fn a_range_of_all_values_of_64_bits_has_its_size() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(64)).expr();
    dist(&mut m, x)
        .range(0, u64::MAX, 1, false)
        .value(0, 1)
        .require();
    let mut solver = One::new(m.finish());
    let mut source = SplitMix64(2);
    let mut random = move || source.next();
    let request = Request {
        values: &[Value::Random],
        enabled: &[true],
    };
    let mut high = 0;
    for _ in 0..1000 {
        let drawn = solver.solve(request, &mut random).unwrap().unwrap();
        high += u32::from(drawn.values[0] >= 1 << 63);
    }
    // Half of them; 0 by the other item alone would leave none.
    assert!((420..580).contains(&high), "{high}");
}

/// What an item matches and what `:=` counts are given apart, and a default covers
/// only the values that it is said to: `[0:3] := 1` that matches 2 and 3 alone, beside
/// a default of weight 4 for the values below 6.
#[test]
fn an_item_matches_what_the_caller_says() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(3)).expr();
    let [zero, two, three, six] = [0, 2, 3, 6].map(|v| m.constant(width(3), v));
    let [one, four] = [1, 4].map(|w| m.constant(width(32), w));
    let range = DistItem::Range {
        matches: m.in_range(x, two, three, false),
        low: zero,
        high: three,
        weight: one,
        signed: false,
        each: true,
    };
    let other = DistItem::Default {
        within: m.less(x, six),
        weight: four,
    };
    let block = m.block();
    m.dist(block, &[], x, &[range, other]);
    let expected = [2, 3].map(|v| (vec![v], 0.25));
    let mut expected = expected.to_vec();
    expected.extend([0, 1, 4, 5].map(|v| (vec![v], 0.125)));
    assert_distribution("apart", m.finish(), &[Value::Random], &expected, 20_000);
}

/// A bound that only `:=` counts with is one of the constraint as much as what the
/// item matches.
#[test]
fn an_error_in_a_bound_that_nothing_compares_is_one_of_the_constraint() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(3)).expr();
    let high = m.variable(width(3)).expr();
    let range = DistItem::Range {
        matches: m.constant(width(1), 1),
        low: m.constant(width(3), 0),
        high,
        weight: m.constant(width(32), 1),
        signed: false,
        each: true,
    };
    let block = m.block();
    m.dist(block, &[], x, &[range]);
    let values = [Value::Random, Value::Error(Cause::Invalid)];
    assert!(matches!(
        call(m.finish(), &values),
        Err(SolveError::InvalidConstraint { .. })
    ));
}

/// The values of `x` of 3 bits, each with its probability.
fn odds(odds: &[(u64, f64)]) -> Vec<(Vec<u64>, f64)> {
    odds.iter().map(|&(x, p)| (vec![x], p)).collect()
}

/// An item of `range` with the weight 1 for each value and the given match.
fn counted(m: &mut ModelBuilder, matches: Expr, [low, high]: [u64; 2]) -> DistItem {
    let [low, high] = [low, high].map(|v| m.constant(width(3), v));
    DistItem::Range {
        matches,
        low,
        high,
        weight: m.constant(width(32), 1),
        signed: false,
        each: true,
    }
}

/// `[5:2]` has no value, whatever the caller says it matches: alone there is no
/// solution, and beside a default the default covers all values.
#[test]
fn a_reversed_range_has_no_value() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(3)).expr();
    let always = m.constant(width(1), 1);
    let range = counted(&mut m, always, [5, 2]);
    let block = m.block();
    m.dist(block, &[], x, &[range]);
    assert_distribution("alone", m.finish(), &[Value::Random], &[], 1);

    let mut m = ModelBuilder::new();
    let x = m.variable(width(3)).expr();
    let always = m.constant(width(1), 1);
    let range = counted(&mut m, always, [5, 2]);
    let weight = m.constant(width(32), 1);
    let other = m.default_item(weight);
    let block = m.block();
    m.dist(block, &[], x, &[range, other]);
    let expected: Vec<_> = (0..8).map(|x| (x, 0.125)).collect();
    assert_distribution(
        "default",
        m.finish(),
        &[Value::Random],
        &odds(&expected),
        20_000,
    );
}

/// `[1:-2] :/ 5`, a signed range, has no value either: `x dist {[1:-2] :/ 5, 3 := 1,
/// default :/ 1}` is 3 in half of the calls.
#[test]
fn a_reversed_signed_range_has_no_value() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(3)).expr();
    let [low, high, three] = [1, 6, 3].map(|v| m.constant(width(3), v));
    let [one, five] = [1, 5].map(|w| m.constant(width(32), w));
    let range = DistItem::Range {
        matches: m.constant(width(1), 1),
        low,
        high,
        weight: five,
        signed: true,
        each: false,
    };
    let value = m.value_item(x, three, one);
    let other = m.default_item(one);
    let block = m.block();
    m.dist(block, &[], x, &[range, value, other]);
    let mut expected: Vec<_> = [0, 1, 2, 4, 5, 6, 7].map(|x| (x, 1. / 14.)).to_vec();
    expected.push((3, 0.5));
    let values = [Value::Random];
    assert_distribution("signed", m.finish(), &values, &odds(&expected), 20_000);
}

/// `hi inside {3, 6}; x dist {[5:hi] := 1, 0 := 1}`: with `hi` 3 the range is empty
/// and `x` is 0, with `hi` 6 it is 5, 6 or 0.
#[test]
fn a_random_bound_can_leave_a_range_empty() {
    let mut m = ModelBuilder::new();
    let [x, hi] = [(); 2].map(|()| m.variable(width(3)).expr());
    let either = m.inside(hi, &[3..=3, 6..=6]);
    require(&mut m, either);
    let [zero, five] = [0, 5].map(|v| m.constant(width(3), v));
    let one = m.constant(width(32), 1);
    // The range as the caller would compare it, but for `hi` 3, where it says more
    // than a range that is empty has.
    let [from, to] = [m.less_equal(five, x), m.less_equal(x, hi)];
    let three = m.constant(width(3), 3);
    let reversed = m.equal(hi, three);
    let below = m.or(to, reversed);
    let range = DistItem::Range {
        matches: m.and(from, below),
        low: five,
        high: hi,
        weight: one,
        signed: false,
        each: true,
    };
    let value = m.value_item(x, zero, one);
    let block = m.block();
    m.dist(block, &[], x, &[range, value]);
    // The solutions without weighing have `hi` 3 once and 6 three times.
    let expected = table(&[
        (&[0, 3], 0.25),
        (&[0, 6], 0.25),
        (&[5, 6], 0.25),
        (&[6, 6], 0.25),
    ]);
    let values = [Value::Random; 2];
    assert_distribution("bound", m.finish(), &values, &expected, 20_000);
}

/// What an item matches need not read a random variable: an item that always or
/// never holds, also a lone default, soft or not.
#[test]
fn a_match_that_reads_no_random_variable_is_followed() {
    let all: Vec<_> = (0..8).map(|x| (x, 0.125)).collect();
    let uniform = |name: &str, m: ModelBuilder, values: &[Value]| {
        let expected = all.iter().map(|&(x, p)| {
            let mut drawn = vec![x];
            drawn.extend(values[1..].iter().map(|value| match *value {
                Value::Known(value) => value,
                _ => 0,
            }));
            (drawn, p)
        });
        assert_distribution(
            name,
            m.finish(),
            values,
            &expected.collect::<Vec<_>>(),
            8000,
        );
    };

    let mut m = ModelBuilder::new();
    let x = m.variable(width(3)).expr();
    let always = m.constant(width(1), 1);
    let range = counted(&mut m, always, [0, 7]);
    let block = m.block();
    m.dist(block, &[], x, &[range]);
    uniform("range", m, &[Value::Random]);

    for soft in [false, true] {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(3)).expr();
        let weight = m.constant(width(32), 1);
        let other = m.default_item(weight);
        let block = m.block();
        match soft {
            false => m.dist(block, &[], x, &[other]),
            true => m.soft_dist(block, &[], x, &[other], &[0]),
        };
        uniform("default", m, &[Value::Random]);
    }

    // Beside `2 := 1`, an item that never matches and one that a state says holds for
    // every value or for none.
    for state in [0, 1] {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(3)).expr();
        let on = m.variable(width(1)).expr();
        let [two, four] = [2, 4].map(|v| m.constant(width(3), v));
        let weight = m.constant(width(32), 1);
        let never = DistItem::Value {
            matches: m.constant(width(1), 0),
            value: four,
            weight,
        };
        let held = DistItem::Value {
            matches: on,
            value: four,
            weight,
        };
        let two = m.value_item(x, two, weight);
        let block = m.block();
        m.dist(block, &[], x, &[never, two, held]);
        let expected: Vec<_> = match state {
            0 => vec![(vec![2, 0], 1.)],
            _ => (0..8)
                .map(|x| (vec![x, 1], if x == 2 { 9. / 16. } else { 1. / 16. }))
                .collect(),
        };
        let values = [Value::Random, Value::Known(state)];
        assert_distribution("beside", m.finish(), &values, &expected, 8000);
    }
}

/// A state guard inside a random one: false, it removes the distribution with its
/// errors (18.5.12); true, the distribution weighs under the random one.
#[test]
fn a_state_guard_inside_a_random_one() {
    let build = || {
        let mut m = ModelBuilder::new();
        let [x, g] = [(); 2].map(|()| m.variable(width(1)).expr());
        let [on, w] = [(); 2].map(|()| m.variable(width(1)).expr());
        let one = m.constant(width(1), 1);
        let item = m.value_item(x, one, w);
        let either = m.inside(g, std::slice::from_ref(&(0..=1)));
        require(&mut m, either);
        let block = m.block();
        m.dist(block, &[g, on], x, &[item]);
        m.finish()
    };
    let values = |on, w| [Value::Random, Value::Random, Value::Known(on), w];
    assert_eq!(
        call(build(), &values(0, Value::Error(Cause::Invalid))),
        Ok(true)
    );
    // Three solutions of `x` and `g` without weighing, and `x` is 1 where `g` is.
    let expected = table(&[
        (&[0, 0, 1, 1], 1. / 3.),
        (&[1, 0, 1, 1], 1. / 3.),
        (&[1, 1, 1, 1], 1. / 3.),
    ]);
    let on = values(1, Value::Known(1));
    assert_distribution("on", build(), &on, &expected, 6000);
}

/// `if (k == 0) ; else if (k == 1) x dist { 1 := 1 };` where `k` is then fixed: narrowing
/// decides the guards of the distribution.
#[test]
fn guards_that_narrowing_decides() {
    let mut m = ModelBuilder::new();
    let [k, x, want] = [(); 3].map(|()| m.variable(width(2)).expr());
    let same = m.equal(k, want);
    require(&mut m, same);
    let zero = m.constant(width(2), 0);
    let one = m.constant(width(2), 1);
    let first = m.equal(k, zero);
    let second = m.equal(k, one);
    let other = m.logical_not(first);
    let items = dist(&mut m, x).value(1, 1).value(2, 3).items;
    let block = m.block();
    m.dist(block, &[other, second], x, &items);
    let values = [Value::Random, Value::Random, Value::Known(1)];
    let expected = table(&[(&[1, 1, 1], 0.25), (&[1, 2, 1], 0.75)]);
    assert_distribution("decided", m.finish(), &values, &expected, 4000);
}

/// The weights of a distribution whose random condition is 0 are not read (18.5.6):
/// they do not have `y` chosen before the distributions that apply.
#[test]
fn weights_of_a_distribution_that_does_not_apply() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(2)).expr());
    let zero = m.constant(width(2), 0);
    let one = m.constant(width(2), 1);
    let positive = m.not_equal(y, zero);
    require(&mut m, positive);
    let at_most = m.less_equal(x, y);
    require(&mut m, at_most);
    let first = m.equal(y, one);
    let other = m.logical_not(first);
    // `x == 0` for each `y`, `x == 1` for `y == 3` alone.
    let three = m.constant(width(2), 3);
    let is_one = m.equal(x, one);
    let at_three = m.equal(y, three);
    let only = m.implies(is_one, at_three);
    require(&mut m, only);
    let below = m.inside(x, std::slice::from_ref(&(0..=1)));
    require(&mut m, below);
    let weighed_by_y = vec![m.value_item(x, zero, y)];
    let items = dist(&mut m, x).value(0, 1).value(1, 3).items;
    let block = m.block();
    m.dist(block, &[first], x, &weighed_by_y);
    m.dist(block, &[other], x, &items);
    // One solution with `y == 1` of four: the other three are 3 to 1 for `x == 1`.
    let expected = table(&[
        (&[0, 1], 0.25),
        (&[1, 3], 0.5625),
        (&[0, 2], 0.09375),
        (&[0, 3], 0.09375),
    ]);
    let values = [Value::Random; 2];
    assert_distribution("unread", m.finish(), &values, &expected, 8000);
}

/// A model read from its bytes keeps each guard of a distribution.
#[test]
fn bytes_keep_the_guards_of_a_distribution() {
    let mut m = ModelBuilder::new();
    let [x, g, on] = [(); 3].map(|()| m.variable(width(1)).expr());
    let items = dist(&mut m, x).value(1, 1).items;
    let block = m.block();
    m.dist(block, &[g, on], x, &items);
    let model = m.finish();
    let bytes = model.to_bytes();
    assert_eq!(Model::from_bytes(&bytes).to_bytes(), bytes);
}

/// `[low:high] := 1` with bounds from state variables, or a signed range.
fn bounded(m: &mut ModelBuilder, x: Expr, low: Expr, high: Expr, signed: bool) -> DistItem {
    let weight = m.constant(width(32), 1);
    m.range_item(x, [low, high], weight, signed, true)
}

#[test]
fn signed_ranges_and_state_bounds() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(4)).expr();
    let [low, high] = [-2i64, 1].map(|v| m.constant(width(4), v as u64 & 15));
    let signed = bounded(&mut m, x, low, high, true);
    let five = m.constant(width(4), 5);
    let weight = m.constant(width(32), 4);
    let block = m.block();
    let items = [signed, m.value_item(x, five, weight)];
    m.dist(block, &[], x, &items);
    let expected = [(14, 0.125), (15, 0.125), (0, 0.125), (1, 0.125), (5, 0.5)];
    let expected: Vec<_> = expected.iter().map(|&(v, p)| (vec![v], p)).collect();
    assert_distribution("signed", m.finish(), &[Value::Random], &expected, 20_000);

    let mut m = ModelBuilder::new();
    let [x, low, high] = [(); 3].map(|()| m.variable(width(8)).expr());
    let range = bounded(&mut m, x, low, high, false);
    let block = m.block();
    let nine = m.constant(width(8), 9);
    let weight = m.constant(width(32), 4);
    let items = [range, m.value_item(x, nine, weight)];
    m.dist(block, &[], x, &items);
    let model = m.finish();
    let call = |low, high| [Value::Random, Value::Known(low), Value::Known(high)];
    let with = |values: &[(u64, f64)], low, high| -> Vec<(Vec<u64>, f64)> {
        let each = values.iter();
        each.map(|&(v, p)| (vec![v, low, high], p)).collect()
    };
    let narrow = [(0, 0.125), (1, 0.125), (2, 0.125), (3, 0.125), (9, 0.5)];
    let values = call(0, 3);
    assert_distribution("four", model.clone(), &values, &with(&narrow, 0, 3), 20_000);
    let empty = with(&[(9, 1.0)], 5, 2);
    assert_distribution("reversed", model, &call(5, 2), &empty, 1000);
}

#[test]
fn weights_come_from_the_values_of_the_call() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let weights = [(); 2].map(|()| m.variable(width(8)).expr());
    let items: Vec<DistItem> = (0..2)
        .map(|v| {
            let value = m.constant(width(8), v);
            m.value_item(x, value, weights[v as usize])
        })
        .collect();
    let block = m.block();
    m.dist(block, &[], x, &items);
    let model = m.finish();
    for (first, second, one) in [(1, 0, 0.0), (0, 1, 1.0), (1, 3, 0.75)] {
        let values = [Value::Random, Value::Known(first), Value::Known(second)];
        let expected: Vec<_> = [(0, 1.0 - one), (1, one)]
            .iter()
            .filter(|&&(_, p)| p > 0.0)
            .map(|&(v, p)| (vec![v, first, second], p))
            .collect();
        assert_distribution("state weights", model.clone(), &values, &expected, 4000);
    }
}

#[test]
fn a_distribution_under_a_state_condition_applies_while_it_holds() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(2)).expr();
    let enable = m.variable(width(1)).expr();
    let mut items = dist(&mut m, x).value(0, 3).value(1, 1).items;
    let block = m.block();
    m.dist(block, &[enable], x, &items);
    items.clear();
    let model = m.finish();
    let with = |enable: u64, values: &[(u64, f64)]| -> Vec<(Vec<u64>, f64)> {
        values.iter().map(|&(v, p)| (vec![v, enable], p)).collect()
    };
    let on = [Value::Random, Value::Known(1)];
    let expected = with(1, &[(0, 0.75), (1, 0.25)]);
    assert_distribution("condition true", model.clone(), &on, &expected, 20_000);
    let off = [Value::Random, Value::Known(0)];
    let expected = with(0, &[(0, 0.25), (1, 0.25), (2, 0.25), (3, 0.25)]);
    assert_distribution("condition false", model, &off, &expected, 20_000);
}

#[test]
fn a_distribution_on_an_expression_and_linked_variables() {
    let mut m = ModelBuilder::new();
    let [a, b] = [(); 2].map(|()| m.variable(width(2)).expr());
    let [wide_a, wide_b] = [a, b].map(|v| m.zero_extend(v, width(3)));
    let sum = m.add(wide_a, wide_b);
    dist(&mut m, sum).value(0, 1).value(3, 1).require();
    let expected = [
        (vec![0, 0], 0.5),
        (vec![0, 3], 0.125),
        (vec![1, 2], 0.125),
        (vec![2, 1], 0.125),
        (vec![3, 0], 0.125),
    ];
    let values = [Value::Random; 2];
    assert_distribution("of a sum", m.finish(), &values, &expected, 20_000);

    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(4)).expr());
    let [wide_x, wide_y] = [x, y].map(|v| m.zero_extend(v, width(5)));
    let sum = m.add(wide_x, wide_y);
    let sixteen = m.constant(width(5), 16);
    let is = m.equal(sum, sixteen);
    require(&mut m, is);
    dist(&mut m, x)
        .value(0, 4)
        .value(1, 1)
        .value(2, 3)
        .require();
    let expected = [(vec![1, 15], 0.25), (vec![2, 14], 0.75)];
    assert_distribution(
        "an item without a partner",
        m.finish(),
        &values,
        &expected,
        20_000,
    );

    // The number of solutions for a value does not change its probability.
    let mut m = ModelBuilder::new();
    let x = m.variable(width(1)).expr();
    let y = m.variable(width(2)).expr();
    let is_zero = m.logical_not(x);
    let zero = m.constant(width(2), 0);
    let y_is_zero = m.equal(y, zero);
    let implied = m.implies(is_zero, y_is_zero);
    require(&mut m, implied);
    dist(&mut m, x).value(0, 1).value(1, 1).require();
    let mut expected = vec![(vec![0, 0], 0.5)];
    expected.extend((0..4).map(|y| (vec![1, y], 0.125)));
    assert_distribution("uneven", m.finish(), &values, &expected, 20_000);
}

#[test]
fn distributions_of_unconnected_variables_are_independent() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(8)).expr());
    dist(&mut m, x).value(1, 1).value(2, 3).require();
    dist(&mut m, y).value(7, 1).value(9, 1).require();
    let expected = [
        (vec![1, 7], 0.125),
        (vec![1, 9], 0.125),
        (vec![2, 7], 0.375),
        (vec![2, 9], 0.375),
    ];
    let values = [Value::Random; 2];
    assert_distribution("two", m.finish(), &values, &expected, 20_000);
}

/// What a call of the model gives, with every constraint in force.
fn call(model: Model, values: &[Value]) -> Result<bool, SolveError> {
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values,
        enabled: &enabled,
    };
    let mut source = SplitMix64(3);
    let mut random = move || source.next();
    let mut solver = One::new(model);
    Ok(solver.solve(request, &mut random)?.is_some())
}

/// The distributions whose weights a call of the model, with every constraint in
/// force, names as only roughly followed.
fn weights(model: Model, values: &[Value]) -> Vec<usize> {
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values,
        enabled: &enabled,
    };
    let mut source = SplitMix64(3);
    let mut random = move || source.next();
    let mut solver = One::new(model);
    let drawn = solver.solve(request, &mut random);
    let drawn = drawn.expect("no error").expect("a solution");
    let weights = drawn.weights.iter();
    let mut weights: Vec<usize> = weights.map(|each| each.constraint.index()).collect();
    weights.sort_unstable();
    weights
}

/// Whether a call of the model, with every constraint in force, gives values that are
/// marked approximate.
fn approximate(model: Model, values: &[Value]) -> bool {
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values,
        enabled: &enabled,
    };
    let mut source = SplitMix64(3);
    let mut random = move || source.next();
    let mut solver = One::new(model);
    let drawn = solver.solve(request, &mut random);
    drawn
        .expect("no error")
        .expect("a solution")
        .approximate
        .is_some()
}

/// Two distributions that constraints connect take their items by the product of
/// their weights, and the call says so.
#[test]
fn connected_distributions_take_the_product_of_their_weights() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(8)).expr());
    let same = m.equal(x, y);
    require(&mut m, same);
    dist(&mut m, x).value(0, 3).value(1, 1).require();
    dist(&mut m, y).value(0, 3).value(1, 1).require();
    let model = m.finish();
    let values = [Value::Random; 2];
    let expected = table(&[(&[0, 0], 0.9), (&[1, 1], 0.1)]);
    assert!(approximate(model.clone(), &values));
    assert_distribution("same", model, &values, &expected, 20_000);
}

/// A combination of items without a solution is not taken, also where many of them
/// have none: `x < y` over three ranges each.
#[test]
fn combinations_without_a_solution_are_left_out() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(4)).expr());
    let below = m.less(x, y);
    require(&mut m, below);
    for v in [x, y] {
        dist(&mut m, v)
            .range(0, 3, 1, true)
            .range(4, 7, 2, true)
            .range(8, 11, 3, true)
            .require();
    }
    let model = m.finish();
    let enabled = vec![true; model.blocks()];
    let values = [Value::Random; 2];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let expected = weighted(&model, request);
    assert_distribution("x < y", model, &values, &expected, 20_000);
}

/// A distribution that a condition of another one reads keeps its weights, and the
/// call is exact.
#[test]
fn a_distribution_that_another_reads_keeps_its_weights() {
    let mut m = ModelBuilder::new();
    let kind = m.variable(width(1)).expr();
    let len = m.variable(width(2)).expr();
    dist(&mut m, kind).value(0, 1).value(1, 9).require();
    let items = dist(&mut m, len).value(0, 1).value(1, 1).items;
    let block = m.block();
    m.dist(block, &[kind], len, &items);
    let model = m.finish();
    let values = [Value::Random; 2];
    let mut expected = table(&[(&[1, 0], 0.45), (&[1, 1], 0.45)]);
    expected.extend((0..4).map(|len| (vec![0, len], 0.025)));
    assert!(!approximate(model.clone(), &values));
    assert!(weights(model.clone(), &values).is_empty());
    assert_distribution("kind", model, &values, &expected, 20_000);
}

/// Distributions that read each other have their items chosen together.
#[test]
fn distributions_that_read_each_other_are_approximate() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(1)).expr());
    for (guard, v) in [(y, x), (x, y)] {
        let items = dist(&mut m, v).value(0, 1).value(1, 9).items;
        let block = m.block();
        m.dist(block, &[guard], v, &items);
    }
    let model = m.finish();
    let values = [Value::Random; 2];
    assert!(approximate(model.clone(), &values));
    assert!(!weights(model.clone(), &values).is_empty());
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let expected = weighted(&model, request);
    assert_distribution("circle", model, &values, &expected, 20_000);
}

/// An expression that is not random is only tested for membership, which also a
/// random bound takes part in.
#[test]
fn a_distribution_on_a_state_only_tests_membership() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(3)).expr();
    let y = m.variable(width(3)).expr();
    let five = m.constant(width(3), 5);
    let weight = m.constant(width(32), 9);
    let single = m.value_item(x, y, weight);
    let mut range = bounded(&mut m, x, y, five, false);
    if let DistItem::Range { each, .. } = &mut range {
        *each = false;
    }
    let block = m.block();
    m.dist(block, &[], x, &[single, range]);
    let expected: Vec<_> = (0..6).map(|y| (vec![5, y], 1. / 6.)).collect();
    let values = [Value::Known(5), Value::Random];
    assert_distribution("state", m.finish(), &values, &expected, 6000);
}

/// An error in a weight fails the call also where another item matches, so that
/// settling never comes to it; not so under a condition that is false.
#[test]
fn an_error_in_any_item_is_one_of_the_constraint() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let [w, c] = [8, 1].map(|bits| m.variable(width(bits)).expr());
    let mut items = dist(&mut m, x).value(7, 1).items;
    let eight = m.constant(width(8), 8);
    items.push(m.value_item(x, eight, w));
    let block = m.block();
    m.dist(block, &[c], x, &items);
    let model = m.finish();
    let values = |c| {
        [
            Value::Known(7),
            Value::Error(Cause::Invalid),
            Value::Known(c),
        ]
    };
    match call(model.clone(), &values(1)) {
        Err(SolveError::InvalidConstraint {
            part: 0,
            constraint,
        }) => {
            assert_eq!(constraint.index(), 0)
        }
        other => panic!("{other:?}"),
    }
    assert_eq!(call(model, &values(0)), Ok(true));
}

#[test]
fn parts_and_bytes_keep_distributions() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let _ = m.variable(width(8));
    dist(&mut m, x)
        .value(1, 1)
        .range(4, 5, 2, false)
        .otherwise(3)
        .require();
    let model = m.finish();
    let bytes = model.to_bytes();
    assert_eq!(Model::from_bytes(&bytes).to_bytes(), bytes);

    let mut solver = Solver::new();
    let id = solver.add(model);
    let values = [Value::Random; 2];
    let mut source = SplitMix64(4);
    let mut random = move || source.next();
    let link = |variable, other| Link {
        variable,
        part: 0,
        other,
    };
    let part = |links| Part {
        model: id,
        values: &values,
        enabled: &[true],
        links,
        priority: &[],
        member: None,
        borrowed: &[],
    };
    let apart = [part(&[]), part(&[])];
    assert!(solver.solve(&apart, &mut random).unwrap().is_some());
    let links = [link(0, 0)];
    let shared = [part(&[]), part(&links)];
    let drawn = solver.solve(&shared, &mut random).unwrap().unwrap();
    assert!(drawn.approximate.is_some());
    assert_eq!(drawn.values[0], drawn.values[2]);

    // The bytes keep that a range is signed and that its weight is of each value: `y`
    // is one of -2 to 1 in half of the calls together, and 5 in the other half.
    let mut m = ModelBuilder::new();
    let y = m.variable(width(8)).expr();
    let [low, high, five] = [254, 1, 5].map(|value| m.constant(width(8), value));
    let [one, four] = [1, 4].map(|weight| m.constant(width(32), weight));
    let items = [
        m.range_item(y, [low, high], one, true, true),
        m.value_item(y, five, four),
    ];
    let block = m.block();
    m.dist(block, &[], y, &items);
    let model = Model::from_bytes(&m.finish().to_bytes());
    let mut expected = table(&[(&[5], 0.5)]);
    expected.extend([254, 255, 0, 1].map(|value| (vec![value], 0.125)));
    assert_distribution("signed", model, &[Value::Random], &expected, 4000);
}

/// A random weight takes the values that it has in the solutions without weighing:
/// `w == 0` leaves `x` one value and every other `w` two.
#[test]
fn a_random_weight_is_as_likely_as_without_the_distribution() {
    let mut m = ModelBuilder::new();
    let [x, w] = [(); 2].map(|()| m.variable(width(2)).expr());
    let [zero, one] = [0, 1].map(|v| m.constant(width(2), v));
    let mut item = |value, weight| m.value_item(x, value, weight);
    let items = [item(zero, w), item(one, one)];
    let block = m.block();
    m.dist(block, &[], x, &items);
    let expected = table(&[
        (&[1, 0], 1. / 7.),
        (&[0, 1], 1. / 7.),
        (&[1, 1], 1. / 7.),
        (&[0, 2], 4. / 21.),
        (&[1, 2], 2. / 21.),
        (&[0, 3], 3. / 14.),
        (&[1, 3], 1. / 14.),
    ]);
    let values = [Value::Random; 2];
    assert_distribution("weight", m.finish(), &values, &expected, 40_000);
}

/// `mode -> x dist {0 := 1, 1 := 3}`: the weights do not change how often the
/// condition holds.
#[test]
fn a_random_condition_holds_as_often_as_without_the_distribution() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(2)).expr();
    let mode = m.variable(width(1)).expr();
    let items = dist(&mut m, x).value(0, 1).value(1, 3).items;
    let block = m.block();
    m.dist(block, &[mode], x, &items);
    let mut expected = table(&[(&[0, 1], 1. / 12.), (&[1, 1], 0.25)]);
    expected.extend((0..4).map(|x| (vec![x, 0], 1. / 6.)));
    let values = [Value::Random; 2];
    assert_distribution("condition", m.finish(), &values, &expected, 20_000);
}

/// `x dist {y := 1, 3 := 3}`: `y` is as without the distribution.
#[test]
fn a_random_value_of_an_item_is_drawn_first() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(2)).expr());
    let three = m.constant(width(2), 3);
    let items = [(y, 1), (three, 3)].map(|(value, weight)| item_at(&mut m, x, value, weight));
    let block = m.block();
    m.dist(block, &[], x, &items);
    let mut expected = table(&[(&[3, 3], 1. / 7.)]);
    for y in 0..3 {
        expected.push((vec![y, y], 1. / 14.));
        expected.push((vec![3, y], 3. / 14.));
    }
    let values = [Value::Random; 2];
    assert_distribution("value", m.finish(), &values, &expected, 20_000);
}

/// Values of random variables that leave a weight or a bound undefined are no
/// solution, also where another item matches (18.3).
#[test]
fn a_random_weight_is_defined() {
    let mut m = ModelBuilder::new();
    let [x, w] = [(); 2].map(|()| m.variable(width(2)).expr());
    let [one, two] = [1, 2].map(|v| m.constant(width(2), v));
    let quotient = m.divide_unsigned(two, w);
    let items = [(one, quotient), (two, one)].map(|(value, weight)| m.value_item(x, value, weight));
    let block = m.block();
    m.dist(block, &[], x, &items);
    // 2 / w is 2 for w == 1, 1 for w == 2 and 0 for w == 3, which leaves x == 2.
    let expected = table(&[
        (&[1, 1], 0.4 * 2. / 3.),
        (&[2, 1], 0.4 / 3.),
        (&[1, 2], 0.2),
        (&[2, 2], 0.2),
        (&[2, 3], 0.2),
    ]);
    let values = [Value::Random; 2];
    assert_distribution("undefined", m.finish(), &values, &expected, 20_000);
}

/// `if ((2 / w) != 0) x dist {1 := 1}`: `w == 0` is no solution, and `w == 3` leaves
/// `x` free.
#[test]
fn a_random_condition_is_defined() {
    let mut m = ModelBuilder::new();
    let [x, w] = [(); 2].map(|()| m.variable(width(2)).expr());
    let [zero, two] = [0, 2].map(|v| m.constant(width(2), v));
    let quotient = m.divide_unsigned(two, w);
    let condition = m.not_equal(quotient, zero);
    let items = dist(&mut m, x).value(1, 1).items;
    let block = m.block();
    m.dist(block, &[condition], x, &items);
    let sixth = 1. / 6.;
    let mut expected = table(&[(&[1, 1], sixth), (&[1, 2], sixth)]);
    expected.extend((0..4).map(|x| (vec![x, 3], sixth)));
    let values = [Value::Random; 2];
    assert_distribution("undefined", m.finish(), &values, &expected, 12_000);
}

/// A problem over a few narrow variables with one distribution, on a variable or a
/// sum, and constraints that exclude values or link variables.
fn random_problem(seed: u64) -> (Model, Vec<Value>, String) {
    let mut random = SplitMix64(seed);
    let mut below = move |n: u64| random.below(n);
    let bits = 2 + below(2) as u32;
    let word = width(bits);
    let mut m = ModelBuilder::new();
    let variables: Vec<Expr> = (0..2 + below(2)).map(|_| m.variable(word).expr()).collect();
    let mut text = format!("seed {seed}, {bits} bits, {} variables", variables.len());
    let top = word.max_value() + 1;
    // The condition of the `?:`s below that is state.
    let state = m.variable(width(1)).expr();
    let any = |m: &mut ModelBuilder, below: &mut dyn FnMut(u64) -> u64| {
        let v = variables[below(variables.len() as u64) as usize];
        if below(2) == 0 {
            v
        } else {
            m.constant(word, below(top))
        }
    };
    for _ in 0..below(3) {
        let v = variables[below(variables.len() as u64) as usize];
        let (a, b) = (any(&mut m, &mut below), any(&mut m, &mut below));
        let kind = below(5);
        let constraint = match kind {
            0 => m.less(v, a),
            1 => m.not_equal(v, a),
            2 => {
                let sum = m.add(v, a);
                m.equal(sum, b)
            }
            3 => {
                let first = m.equal(v, a);
                let second = m.less(b, v);
                m.implies(first, second)
            }
            _ => m.less_equal(a, v),
        };
        text += &format!("; constraint {kind} {v:?} {a:?} {b:?}");
        require(&mut m, constraint);
    }
    // Now and then `part` is one arm of `?:`, whose condition is state, so that the
    // other arm is not read, or random.
    let selected = |m: &mut ModelBuilder, below: &mut dyn FnMut(u64) -> u64, part: Expr| {
        if below(6) != 0 {
            return (part, String::new());
        }
        let other = variables[below(variables.len() as u64) as usize];
        let condition = match below(3) {
            0 => {
                let v = variables[below(variables.len() as u64) as usize];
                m.truncate(v, width(1))
            }
            _ => state,
        };
        let (then, otherwise) = match below(2) {
            0 => (part, other),
            _ => (other, part),
        };
        let text = format!(" ({condition:?} ? {then:?} : {otherwise:?})");
        (m.select(condition, then, otherwise), text)
    };
    let expr = match below(3) {
        0 => m.add(variables[0], variables[1]),
        _ => variables[0],
    };
    let (expr, chosen) = selected(&mut m, &mut below, expr);
    text += &chosen;
    // A constant, or now and then a random variable.
    let number =
        |m: &mut ModelBuilder, below: &mut dyn FnMut(u64) -> u64, value: u64| match below(8) {
            0 => {
                let v = variables[below(variables.len() as u64) as usize];
                (v, format!("{v:?}"))
            }
            _ => (m.constant(word, value), value.to_string()),
        };
    let mut items = Vec::new();
    for _ in 0..1 + below(3) {
        let low = below(top);
        let high = low + below(top - low);
        let weight = below(4);
        let divided = below(2) == 0;
        let (low, first) = number(&mut m, &mut below, low);
        let (high, last) = number(&mut m, &mut below, high);
        let (weight, weighs) = number(&mut m, &mut below, weight);
        let (low, under) = selected(&mut m, &mut below, low);
        let (high, over) = selected(&mut m, &mut below, high);
        let (weight, among) = selected(&mut m, &mut below, weight);
        text += &format!("{under}{over}{among}");
        items.push(m.range_item(expr, [low, high], weight, false, !divided));
        text += &format!("; [{first}:{last}] {weighs} divided {divided}");
    }
    if below(3) == 0 {
        let weight = below(4);
        let (weight, weighs) = number(&mut m, &mut below, weight);
        items.push(m.default_item(weight));
        text += &format!("; default {weighs}");
    }
    let guard = (below(6) == 0).then(|| {
        let v = variables[below(variables.len() as u64) as usize];
        text += &format!("; if {v:?}");
        m.truncate(v, width(1))
    });
    let guard = guard.map(|guard| {
        let v = variables[below(variables.len() as u64) as usize];
        let other = m.truncate(v, width(1));
        match below(3) {
            0 => m.select(state, guard, other),
            _ => guard,
        }
    });
    let block = m.block();
    m.dist(block, guard.as_slice(), expr, &items);
    // Now and then a second distribution, which can read what the first weighs and
    // the other way around.
    if below(3) == 0 {
        let v = variables[1];
        let items: Vec<DistItem> = (0..2)
            .map(|_| {
                let value = below(top);
                let (value, at) = number(&mut m, &mut below, value);
                let weight = below(4);
                let (weight, weighs) = number(&mut m, &mut below, weight);
                let (weight, among) = selected(&mut m, &mut below, weight);
                text += &format!("; second {at} {weighs}{among}");
                m.value_item(v, value, weight)
            })
            .collect();
        m.dist(block, &[], v, &items);
    }
    let mut values = vec![Value::Random; variables.len()];
    let known = below(2);
    values.push(Value::Known(known));
    text += &format!("; state {known}");
    (m.finish(), values, text)
}

#[test]
fn random_problems_have_the_probabilities_of_the_reference() {
    let mut unsolvable = 0;
    for seed in 0..300 {
        let (model, values, text) = random_problem(seed);
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let expected = weighted(&model, request);
        unsolvable += u32::from(expected.is_empty());
        let draws = (40 * expected.len() as u32).clamp(400, 4000);
        assert_distribution(&text, model, &values, &expected, draws);
    }
    assert!(
        (10..150).contains(&unsolvable),
        "{unsolvable} without a solution"
    );
}

/// No value from 1 to 200 has a solution, which narrowing does not show: one proof
/// for the item takes it out, where one for each value would take more work than
/// there is.
#[test]
fn an_item_without_a_solution_is_given_up_at_once() {
    let mut m = ModelBuilder::new();
    let [x, a, b] = [(); 3].map(|()| m.variable(width(8)).expr());
    let items = dist(&mut m, x).value(0, 1).range(1, 200, 1, false).items;
    let block = m.block();
    m.dist(block, &[], x, &items);
    let zero = m.constant(width(8), 0);
    let positive = m.not_equal(x, zero);
    let [hundred, one] = [100, 1].map(|v| m.constant(width(8), v));
    let sum = m.add(a, b);
    let difference = m.subtract(a, b);
    let is_sum = m.equal(sum, hundred);
    let is_difference = m.equal(difference, one);
    for constraint in [is_sum, is_difference] {
        let implied = m.implies(positive, constraint);
        require(&mut m, implied);
    }
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random; 3],
        enabled: &[true; 3],
    };
    let mut source = SplitMix64(5);
    let mut random = move || source.next();
    for _ in 0..100 {
        let drawn = solver.solve(request, &mut random);
        assert_eq!(drawn.expect("no error").expect("x == 0").values[0], 0);
    }
}

/// How many of `calls` calls are marked approximate; each has to give a solution.
fn approximate_calls(model: Model, values: &[Value], calls: u32) -> u32 {
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut source = SplitMix64(7);
    let mut random = move || source.next();
    let mut roughly = 0;
    for _ in 0..calls {
        let drawn = solver.solve(request, &mut random);
        let drawn = drawn.expect("no error").expect("a solution");
        roughly += u32::from(drawn.approximate.is_some());
    }
    roughly
}

/// `dist {[0:max] := 1}` on `expr`: every value of it that has a solution is as
/// likely.
fn any_value(m: &mut ModelBuilder, expr: Expr) {
    let max = m.width(expr).max_value();
    dist(m, expr).range(0, max, 1, false).require();
}

/// Expressions of which few values have a solution, and narrowing does not show which:
/// a value without one is refuted by trying every combination of the variables.
#[test]
fn values_without_a_solution_are_refuted_by_enumeration() {
    type Make = fn(&mut ModelBuilder, Expr) -> Expr;
    let problems: [(u32, u32, Make); 2] = [
        (6, 12, |m, v| {
            let v = m.zero_extend(v, width(12));
            m.multiply(v, v)
        }),
        (4, 8, |m, v| {
            let low = m.zero_extend(v, width(8));
            let signed = m.sign_extend(v, width(8));
            m.multiply(low, signed)
        }),
    ];
    for (bits, wide, make) in problems {
        let mut m = ModelBuilder::new();
        let v = m.variable(width(bits)).expr();
        let expr = make(&mut m, v);
        assert_eq!(m.width(expr), width(wide));
        any_value(&mut m, expr);
        assert_eq!(approximate_calls(m.finish(), &[Value::Random], 100), 0);
    }
}

/// A variable that nothing connects to another once an item is chosen is drawn like
/// any other: one try after the next, and not one value after the next.
#[test]
fn a_variable_alone_is_drawn_by_its_plan() {
    type Make = fn(&mut ModelBuilder, Expr);
    let sparse: [(u32, Make, u32); 3] = [
        (
            32,
            |m, x| {
                let one = m.constant(width(32), 1);
                let zero = m.constant(width(32), 0);
                let lower = m.subtract(x, one);
                let shared = m.and(x, lower);
                let is = m.equal(shared, zero);
                require(m, is);
            },
            100,
        ),
        (
            32,
            |m, x| {
                let ones = m.count_ones(x, width(8));
                let one = m.constant(width(8), 1);
                let is = m.equal(ones, one);
                require(m, is);
            },
            100,
        ),
        (
            32,
            |m, x| {
                let divisor = m.constant(width(32), 100_000);
                let seven = m.constant(width(32), 7);
                let rest = m.remainder_unsigned(x, divisor);
                let is = m.equal(rest, seven);
                require(m, is);
            },
            75,
        ),
    ];
    for (bits, make, most) in sparse {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(bits)).expr();
        make(&mut m, x);
        any_value(&mut m, x);
        // As many as with `inside` in place of the distribution.
        let roughly = approximate_calls(m.finish(), &[Value::Random], 100);
        assert!(roughly <= most + 5, "{roughly} of 100");
    }
}

/// Narrowing a large component takes all of the work, and an item still gets a try:
/// such a call is as rarely approximate as with `inside` in place of the `dist`.
#[test]
fn a_large_component_is_solved() {
    type Order = fn(&mut ModelBuilder, Expr, Expr) -> Expr;
    let chain: Order = |m, a, b| m.less_equal(a, b);
    let differ: Order = |m, a, b| m.not_equal(a, b);
    for (length, order) in [(9000, chain), (30_000, differ)] {
        let problem = |weigh: bool| {
            let mut m = ModelBuilder::new();
            let a: Vec<Expr> = (0..length).map(|_| m.variable(width(32)).expr()).collect();
            for pair in a.windows(2) {
                let ordered = order(&mut m, pair[0], pair[1]);
                require(&mut m, ordered);
            }
            if weigh {
                let items = dist(&mut m, a[0]).value(1, 1).range(2, 9, 3, false);
                items.require();
            } else {
                let inside = m.inside(a[0], std::slice::from_ref(&(1..=9)));
                require(&mut m, inside);
            }
            m.finish()
        };
        let values = vec![Value::Random; length];
        let plain = approximate_calls(problem(false), &values, 2);
        assert!(approximate_calls(problem(true), &values, 2) <= plain);
    }
}

/// A constraint that a state switches off connects nothing.
#[test]
fn distributions_that_a_call_does_not_connect_are_drawn() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(4)).expr());
    let mode = m.variable(width(1)).expr();
    dist(&mut m, x).value(1, 1).value(2, 3).require();
    dist(&mut m, y).value(5, 1).value(6, 3).require();
    let ordered = m.less(x, y);
    let implied = m.implies(mode, ordered);
    require(&mut m, implied);
    let model = m.finish();
    let values = |mode| [Value::Random, Value::Random, Value::Known(mode)];
    let expected: Vec<_> = [(1, 5, 1.), (1, 6, 3.), (2, 5, 3.), (2, 6, 9.)]
        .iter()
        .map(|&(x, y, parts)| (vec![x, y, 0], parts / 16.))
        .collect();
    assert_distribution("off", model.clone(), &values(0), &expected, 20_000);
    assert!(approximate(model, &values(1)));
}

/// The draw without the distribution has to hit that `x` matches an item, a
/// disjunction that narrowing does not turn into a set of values. Among constraints
/// on a wide variable, its plan would hardly ever. So the values that some item
/// allows are required first, where the distribution is known to apply.
#[test]
fn a_random_weight_on_a_wide_variable_is_drawn() {
    for decided in [false, true] {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(32)).expr();
        let w = m.variable(width(4)).expr();
        let others: Vec<Expr> = (0..4).map(|_| m.variable(width(32)).expr()).collect();
        for &other in &others {
            let below = m.less(x, other);
            require(&mut m, below);
        }
        let condition = decided.then(|| {
            let g = m.variable(width(1)).expr();
            require(&mut m, g);
            g
        });
        let items = [(5, Some(w)), (100, None), (70_000, None)].map(|(value, weight)| {
            let value = m.constant(width(32), value);
            let weight = weight.unwrap_or_else(|| m.constant(width(4), 1));
            m.value_item(x, value, weight)
        });
        let block = m.block();
        m.dist(block, condition.as_slice(), x, &items);
        let values = vec![Value::Random; 6 + usize::from(decided)];
        assert_eq!(approximate_calls(m.finish(), &values, 40), 0);
    }
}

/// An item for `value` with the constant weight `weight`.
fn item_at(m: &mut ModelBuilder, expr: Expr, value: Expr, weight: u64) -> DistItem {
    let weight = m.constant(width(32), weight);
    m.value_item(expr, value, weight)
}

/// An item that is a variable does not make any of its values more likely: they are
/// as likely as their solutions, and the weights choose among what is left (18.5.3,
/// 18.5.9).
#[test]
fn a_random_item_is_as_likely_as_its_solutions() {
    // `x dist {y := 3, 0 := 1}`: y is 0 with one solution and each other with two.
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(2)).expr());
    let zero = m.constant(width(2), 0);
    let items = [item_at(&mut m, x, y, 3), item_at(&mut m, x, zero, 1)];
    let block = m.block();
    m.dist(block, &[], x, &items);
    let mut expected = vec![(vec![0, 0], 1.0 / 7.0)];
    for v in 1..4 {
        expected.push((vec![v, v], 3.0 / 14.0));
        expected.push((vec![0, v], 1.0 / 14.0));
    }
    expected.sort_by(|a, b| a.0.cmp(&b.0));
    let values = [Value::Random; 2];
    assert_distribution("random item", m.finish(), &values, &expected, 20_000);

    // `x dist {y := 3, z := 1}` leaves `y == z` as likely as `inside {y, z}` does.
    let mut m = ModelBuilder::new();
    let [x, y, z] = [(); 3].map(|()| m.variable(width(2)).expr());
    let items = [item_at(&mut m, x, y, 3), item_at(&mut m, x, z, 1)];
    let block = m.block();
    m.dist(block, &[], x, &items);
    let model = m.finish();
    let enabled = vec![true; model.blocks()];
    let values = [Value::Random; 3];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let expected = weighted(&model, request);
    let same: f64 = (expected.iter())
        .filter(|(v, _)| v[1] == v[2])
        .map(|&(_, p)| p)
        .sum();
    assert!((same - 1.0 / 7.0).abs() < 1e-9, "{same}");
    assert_distribution("two random items", model, &values, &expected, 20_000);
}

/// `a[i] dist { a[i-1] := 9, [0:3] :/ 4 }` for `i` from 1, written from the last
/// element to the first: each repeats the one before it in 10 of 13 calls.
#[test]
fn a_chain_of_distributions_is_chosen_in_order() {
    const LENGTH: usize = 4;
    let mut m = ModelBuilder::new();
    let a = [(); LENGTH].map(|()| m.variable(width(2)).expr());
    for i in (1..LENGTH).rev() {
        let items = dist(&mut m, a[i]).range(0, 3, 4, true).items;
        let before = item_at(&mut m, a[i], a[i - 1], 9);
        let block = m.block();
        m.dist(block, &[], a[i], &[before, items[0]]);
    }
    let expected: Vec<(Vec<u64>, f64)> = (0..4_u64.pow(LENGTH as u32))
        .map(|number| {
            let values: Vec<u64> = (0..LENGTH).map(|i| number >> (2 * i) & 3).collect();
            let steps = values.windows(2);
            let p = steps.map(|pair| if pair[0] == pair[1] { 10. } else { 1. } / 13.);
            let p = p.product::<f64>() / 4.;
            (values, p)
        })
        .collect();
    let values = [Value::Random; LENGTH];
    assert_distribution("chain", m.finish(), &values, &expected, 100_000);
}

/// The call fails for an error in any item, so [`Solver::reach`] reports what each
/// item reads, also where another one matches; with `absorb` only what can change
/// whether the constraint holds (LRM_NOTES 272).
#[test]
fn reach_reports_what_only_a_distribution_reads() {
    // `x dist { a := 0, 5 := 1 }`, and `mode dist { 0 := 1, a := 1 }` with `mode` 0.
    for on_mode in [false, true] {
        let mut m = ModelBuilder::new();
        let [x, a] = [(); 2].map(|()| m.variable(width(8)).expr());
        let five = m.constant(width(8), 5);
        let zero = m.constant(width(8), 0);
        let item = |m: &mut ModelBuilder, value, weight| {
            let weight = m.constant(width(32), weight);
            m.value_item(x, value, weight)
        };
        let items = match on_mode {
            false => [item(&mut m, a, 0), item(&mut m, five, 1)],
            true => [item(&mut m, zero, 1), item(&mut m, a, 1)],
        };
        let block = m.block();
        m.dist(block, &[], x, &items);
        let mut solver = Solver::new();
        let id = solver.add(m.finish());
        let x_value = match on_mode {
            false => Value::Random,
            true => Value::Known(0),
        };
        let mut reached = Vec::new();
        let values = [x_value, Value::Random];
        let part = [Part {
            model: id,
            values: &values,
            enabled: &[true],
            links: &[],
            priority: &[],
            member: None,
            borrowed: &[],
        }];
        solver.reach(&part, false, |at| reached.push(at.variable));
        assert!(reached.contains(&1), "on_mode {on_mode}: {reached:?}");
        // Neither an item of weight 0 nor one beside an item that `mode` matches can
        // change whether the constraint holds.
        reached.clear();
        solver.reach(&part, true, |at| reached.push(at.variable));
        assert!(
            !reached.contains(&1),
            "absorb, on_mode {on_mode}: {reached:?}"
        );
    }
}

/// Every variable whose error fails a call is one that [`Solver::reach`] reports
/// while it is random.
#[test]
fn reach_reports_every_variable_whose_error_fails_a_call() {
    let mut failing_calls = 0;
    for seed in 0..600 {
        let (model, values, text) = random_problem(seed);
        for at in 0..values.len() {
            let mut failing = values.clone();
            failing[at] = Value::Error(Cause::Invalid);
            let failed = call(model.clone(), &failing);
            if !matches!(failed, Err(SolveError::InvalidConstraint { .. })) {
                continue;
            }
            failing_calls += 1;
            failing[at] = Value::Random;
            let enabled = vec![true; model.blocks()];
            let mut solver = Solver::new();
            let id = solver.add(model.clone());
            let mut reached = false;
            let part = [Part {
                model: id,
                values: &failing,
                enabled: &enabled,
                links: &[],
                priority: &[],
                member: None,
                borrowed: &[],
            }];
            solver.reach(&part, false, |found| reached |= found.variable == at);
            assert!(reached, "seed {seed}, variable {at}: {text}");
        }
    }
    assert!(failing_calls > 0);
}

/// An error anywhere in a distribution fails the call, also where the rest of the
/// Boolean is decided without it: in a bound that the other bound of the range rules
/// out, in the weight of an item that a known value does not match, and in an
/// expression that no item reads.
#[test]
fn an_error_is_seen_beside_what_decides_the_boolean() {
    type Build = fn(&mut ModelBuilder, Expr, Expr) -> (Expr, Vec<DistItem>);
    let bound: Build = |m, x, error| {
        let (low, weight) = (m.constant(width(8), 5), m.constant(width(8), 1));
        let item = m.range_item(x, [low, error], weight, false, true);
        (x, vec![item])
    };
    let weight: Build = |m, x, error| {
        let value = m.constant(width(8), 5);
        let item = m.value_item(x, value, error);
        (x, vec![item])
    };
    let unread: Build = |m, _, error| {
        let weight = m.constant(width(8), 1);
        (error, vec![m.default_item(weight)])
    };
    for (name, build) in [("bound", bound), ("weight", weight), ("unread", unread)] {
        let mut m = ModelBuilder::new();
        let [x, error] = [(); 2].map(|()| m.variable(width(8)).expr());
        let (expr, items) = build(&mut m, x, error);
        let block = m.block();
        m.dist(block, &[], expr, &items);
        let failed = call(m.finish(), &[Value::Known(1), Value::Error(Cause::Invalid)]);
        assert!(
            matches!(failed, Err(SolveError::InvalidConstraint { .. })),
            "{name}: {failed:?}"
        );
    }
}

/// An item that every value matches leaves the distribution its items to choose.
#[test]
fn an_item_of_all_values_is_chosen() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    dist(&mut m, x)
        .range(0, 255, 1, false)
        .value(7, 256)
        .require();
    let expected: Vec<_> = (0..256)
        .map(|v| (vec![v], if v == 7 { 0.501953125 } else { 1. / 512. }))
        .collect();
    assert_distribution("all", m.finish(), &[Value::Random], &expected, 200_000);
}

/// `x == y` with `y`'s weight read from `w`: `x` is chosen first and forces `y`, so
/// that the weights are not met together, and the call says so.
#[test]
fn connected_distributions_of_different_stages_are_approximate() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(1)).expr());
    let w = m.variable(width(4)).expr();
    let same = m.equal(x, y);
    require(&mut m, same);
    let nine = m.constant(width(4), 9);
    let fixed = m.equal(w, nine);
    require(&mut m, fixed);
    dist(&mut m, x).value(0, 3).value(1, 1).require();
    let zero = m.constant(width(1), 0);
    let one = m.constant(width(1), 1);
    let items = [
        {
            let weight = m.constant(width(4), 1);
            m.value_item(y, zero, weight)
        },
        m.value_item(y, one, w),
    ];
    let block = m.block();
    m.dist(block, &[], y, &items);
    assert!(approximate(m.finish(), &[Value::Random; 3]));
}

/// `q == 9; x dist {1 := (sel ? p : q), 3 := 1}; p dist {0 := x, 1 := 1};` with `sel`
/// 0: `x` does not read `p`, so it is chosen first, and is 1 in 9 of 10 calls.
#[test]
fn an_arm_that_is_not_selected_orders_nothing() {
    let mut m = ModelBuilder::new();
    let [sel, p, q, x] = [1, 2, 4, 2].map(|bits| m.variable(width(bits)).expr());
    let nine = m.constant(width(4), 9);
    let fixed = m.equal(q, nine);
    require(&mut m, fixed);
    let narrow = m.zero_extend(p, width(4));
    let weight = m.select(sel, narrow, q);
    let [one, three] = [1, 3].map(|v| m.constant(width(2), v));
    let items = [m.value_item(x, one, weight), {
        let weight = m.constant(width(4), 1);
        m.value_item(x, three, weight)
    }];
    let block = m.block();
    m.dist(block, &[], x, &items);
    let zero = m.constant(width(2), 0);
    let items = [m.value_item(p, zero, x), {
        let weight = m.constant(width(2), 1);
        m.value_item(p, one, weight)
    }];
    m.dist(block, &[], p, &items);
    // `p` is 0 as often as `x` among `x` and 1.
    let expected = table(&[
        (&[0, 0, 9, 1], 0.9 / 2.),
        (&[0, 1, 9, 1], 0.9 / 2.),
        (&[0, 0, 9, 3], 0.1 * 3. / 4.),
        (&[0, 1, 9, 3], 0.1 / 4.),
    ]);
    let values = [Value::Known(0), Value::Random, Value::Random, Value::Random];
    assert_distribution("arm", m.finish(), &values, &expected, 20_000);
}

/// `if (10 / n > 0) if (g) x dist {...};` with a state `n` of 0 is an error whatever
/// `g` is, and the guards in the other order only read the first where `g` holds.
#[test]
fn guards_count_as_nested_ifs_do() {
    for (order, g, fails) in [
        (false, 0, true),
        (false, 1, true),
        (true, 0, false),
        (true, 1, true),
    ] {
        let mut m = ModelBuilder::new();
        let [x, n, on] = [(); 3].map(|()| m.variable(width(4)).expr());
        let ten = m.constant(width(4), 10);
        let quotient = m.divide_unsigned(ten, n);
        let zero = m.constant(width(4), 0);
        let divides = m.not_equal(quotient, zero);
        let chosen = m.truncate(on, width(1));
        let guards = if order {
            [chosen, divides]
        } else {
            [divides, chosen]
        };
        let [value, weight] = [1, 1].map(|v| m.constant(width(4), v));
        let items = [m.value_item(x, value, weight)];
        let block = m.block();
        m.dist(block, &guards, x, &items);
        let mut solver = One::new(m.finish());
        let request = Request {
            values: &[Value::Random, Value::Known(0), Value::Known(g)],
            enabled: &[true],
        };
        let mut source = SplitMix64(1);
        let solved = solver.solve(request, &mut move || source.next());
        assert_eq!(solved.is_err(), fails, "{order} {g}");
    }
}

/// Where 32 combinations in a row have no solution, the items are chosen one
/// distribution after another, each among those left by the ones before: the first
/// keeps its weights, and the call says so. Independent choices would give each of
/// the two solutions half of the calls.
#[test]
fn items_without_a_solution_together_are_chosen_one_after_another() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(8)).expr());
    let differ = m.not_equal(x, y);
    require(&mut m, differ);
    for v in [x, y] {
        dist(&mut m, v).value(0, 1_000_000).value(1, 1).require();
    }
    let model = m.finish();
    let values = [Value::Random; 2];
    assert!(approximate(model.clone(), &values));
    assert_distribution("x != y", model, &values, &table(&[(&[0, 1], 1.0)]), 2000);
}

/// `a[i] dist {a[i-1] := 9, default :/ 1}` costs about the square of the length: past
/// the work limit the weights are dropped, and the call says so.
#[test]
fn weights_dropped_at_the_work_limit_mark_the_call() {
    let chain = |length: usize| {
        let mut m = ModelBuilder::new();
        let a: Vec<Expr> = (0..length).map(|_| m.variable(width(8)).expr()).collect();
        for pair in a.windows(2) {
            let nine = m.constant(width(32), 9);
            let one = m.constant(width(32), 1);
            let items = [m.value_item(pair[1], pair[0], nine), m.default_item(one)];
            let block = m.block();
            m.dist(block, &[], pair[1], &items);
        }
        (m.finish(), vec![Value::Random; length])
    };
    let (short, values) = chain(20);
    assert!(!approximate(short, &values));
    let (long, values) = chain(500);
    assert!(!weights(long.clone(), &values).is_empty());
    assert!(approximate(long, &values));
}

/// Distributions on separate fields of one variable are chosen independently, which
/// is exact, and nothing is said; a constraint that connects the fields makes their
/// weights rough, and so do fields that overlap.
#[test]
fn distributions_on_separate_fields_are_exact() {
    let build = |shift: u64, high_items: [u64; 2], connected: bool| {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(8)).expr();
        let low = m.truncate(x, width(4));
        let by = m.constant(width(8), shift);
        let shifted = m.shift_right(x, by);
        let high = m.truncate(shifted, width(4));
        if connected {
            let other = m.not_equal(low, high);
            require(&mut m, other);
        }
        dist(&mut m, low).value(1, 1).value(2, 3).require();
        let [first, second] = high_items;
        dist(&mut m, high)
            .value(first, 1)
            .value(second, 1)
            .require();
        m.finish()
    };
    let values = [Value::Random];
    assert_eq!(
        weights(build(4, [4, 5], false), &values),
        Vec::<usize>::new()
    );
    assert_eq!(weights(build(4, [4, 5], true), &values).len(), 2);
    // `x[5:2]` overlaps `x[3:0]` in two bits.
    assert_eq!(weights(build(2, [4, 8], false), &values).len(), 2);
    let expected = [
        (vec![0x41], 0.125),
        (vec![0x51], 0.125),
        (vec![0x42], 0.375),
        (vec![0x52], 0.375),
    ];
    assert_distribution(
        "fields",
        build(4, [4, 5], false),
        &values,
        &expected,
        20_000,
    );
}

/// Items with constant values and weights that are tests of the value for a set are
/// one set in the constraint: the weights and the values that may be drawn are those
/// of the items, and the model is read back from its bytes.
#[test]
fn items_that_are_sets_are_one_set_in_the_constraint() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let mut item = |ranges: &[std::ops::RangeInclusive<u64>], value: u64, weight: u64| {
        let matches = m.inside(x, ranges);
        let value = m.constant(width(8), value);
        let weight = m.constant(width(32), weight);
        m.value_item(x, value, weight);
        DistItem::Value {
            matches,
            value,
            weight,
        }
    };
    // The two that weigh overlap in 2, and the last has no weight.
    let items = [
        item(&[1..=1, 2..=2], 1, 1),
        item(&[2..=2, 9..=9], 2, 3),
        item(&[50..=55, 56..=60], 50, 0),
    ];
    let block = m.block();
    m.dist(block, &[], x, &items);
    let model = m.finish();
    let bytes = model.to_bytes();
    assert_eq!(Model::from_bytes(&bytes).to_bytes(), bytes);
    let expected = [(vec![1], 0.125), (vec![2], 0.5), (vec![9], 0.375)];
    assert_distribution("sets", model, &[Value::Random], &expected, 20_000);
}

/// Bits that an arithmetic right shift leaves out, and those of an arm of `?:` that
/// a condition on state does not select, are not weighed.
#[test]
fn bits_that_are_not_read_connect_nothing() {
    let build = |shift: u64| {
        let mut m = ModelBuilder::new();
        let [x, s] = [8, 1].map(|bits| m.variable(width(bits)).expr());
        let by = m.constant(width(8), shift);
        let shifted = m.shift_right_signed(x, by);
        let low = m.truncate(x, width(4));
        let other = m.constant(width(4), 0);
        let selected = m.select(s, low, other);
        dist(&mut m, shifted).value(0, 1).value(255, 3).require();
        dist(&mut m, selected).value(0, 1).value(1, 1).require();
        m.finish()
    };
    let values = [Value::Random, Value::Known(1)];
    assert_eq!(weights(build(4), &values), Vec::<usize>::new());
    // Shifted by 2, both read bits 2 and 3.
    assert_eq!(weights(build(2), &values).len(), 2);
}
