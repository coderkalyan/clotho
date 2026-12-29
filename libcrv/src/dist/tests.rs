// SPDX-License-Identifier: MIT

//! `dist` (18.5.3) through [`Solver`](crate::Solver): the distributions that the LRM
//! fixes, the calls that are refused, and random problems against the enumeration of
//! [`weighted`].

use std::collections::BTreeMap;

use crate::model::{DistItem, Expr, Model, ModelBuilder};
use crate::reference::{One, SplitMix64, require, weighted};
use crate::request::{Link, Part, Request, Value};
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
        let matches = self.m.equal(self.expr, value);
        let weight = self.weight(weight);
        self.items.push(DistItem::Matching {
            matches,
            weight,
            bounds: (value, value),
            each: false,
        });
        self
    }

    /// `[low:high] := weight`, or `:/ weight` with `divided`.
    fn range(mut self, low: u64, high: u64, weight: u64, divided: bool) -> Self {
        let matches = self
            .m
            .inside(self.expr, std::slice::from_ref(&(low..=high)));
        let weight = self.weight(weight);
        let bounds = (self.number(low), self.number(high));
        self.items.push(DistItem::Matching {
            matches,
            weight,
            bounds,
            each: !divided,
        });
        self
    }

    fn otherwise(mut self, weight: u64) -> Self {
        let weight = self.weight(weight);
        let within = self.m.constant(width(1), 1);
        self.items.push(DistItem::Default { weight, within });
        self
    }

    /// `default :/ weight`, standing for values from `low` to `high` only.
    fn otherwise_within(mut self, low: u64, high: u64, weight: u64) -> Self {
        let weight = self.weight(weight);
        let within = self
            .m
            .inside(self.expr, std::slice::from_ref(&(low..=high)));
        self.items.push(DistItem::Default { weight, within });
        self
    }

    fn require(self) {
        let block = self.m.block();
        self.m.dist(block, None, self.expr, &self.items);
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
        *counts.entry(drawn.to_vec()).or_default() += 1;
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
        high += u32::from(drawn[0] >= 1 << 63);
    }
    // Half of them; 0 by the other item alone would leave none.
    assert!((420..580).contains(&high), "{high}");
}

/// `[low:high] := 1` with bounds from state variables, or a signed range.
fn bounded(m: &mut ModelBuilder, x: Expr, low: Expr, high: Expr, signed: bool) -> DistItem {
    let (above, below) = match signed {
        true => (m.less_equal_signed(low, x), m.less_equal_signed(x, high)),
        false => (m.less_equal(low, x), m.less_equal(x, high)),
    };
    let matches = m.logical_and(above, below);
    let weight = m.constant(width(32), 1);
    DistItem::Matching {
        matches,
        weight,
        bounds: (low, high),
        each: true,
    }
}

#[test]
fn signed_ranges_and_state_bounds() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(4)).expr();
    let [low, high] = [-2i64, 1].map(|v| m.constant(width(4), v as u64 & 15));
    let signed = bounded(&mut m, x, low, high, true);
    let five = m.constant(width(4), 5);
    let matches = m.equal(x, five);
    let weight = m.constant(width(32), 4);
    let block = m.block();
    let items = [
        signed,
        DistItem::Matching {
            matches,
            weight,
            bounds: (five, five),
            each: false,
        },
    ];
    m.dist(block, None, x, &items);
    let expected = [(14, 0.125), (15, 0.125), (0, 0.125), (1, 0.125), (5, 0.5)];
    let expected: Vec<_> = expected.iter().map(|&(v, p)| (vec![v], p)).collect();
    assert_distribution("signed", m.finish(), &[Value::Random], &expected, 20_000);

    let mut m = ModelBuilder::new();
    let [x, low, high] = [(); 3].map(|()| m.variable(width(8)).expr());
    let range = bounded(&mut m, x, low, high, false);
    let block = m.block();
    let nine = m.constant(width(8), 9);
    let matches = m.equal(x, nine);
    let weight = m.constant(width(32), 4);
    let items = [
        range,
        DistItem::Matching {
            matches,
            weight,
            bounds: (nine, nine),
            each: false,
        },
    ];
    m.dist(block, None, x, &items);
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
            DistItem::Matching {
                matches: m.equal(x, value),
                weight: weights[v as usize],
                bounds: (value, value),
                each: false,
            }
        })
        .collect();
    let block = m.block();
    m.dist(block, None, x, &items);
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
    m.dist(block, Some(enable), x, &items);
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

/// The model over 1-bit variables that `make` constrains, each with `[0 := a, 1 := b]`,
/// with the probability of each combination.
fn connected(
    name: &str,
    weights: &[[u64; 2]],
    make: fn(&mut ModelBuilder, &[Expr]),
    expected: &[(&[u64], f64)],
) {
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = weights
        .iter()
        .map(|_| m.variable(width(1)).expr())
        .collect();
    make(&mut m, &x);
    for (&v, &[zero, one]) in x.iter().zip(weights) {
        dist(&mut m, v).value(0, zero).value(1, one).require();
    }
    let values = vec![Value::Random; x.len()];
    assert_distribution(name, m.finish(), &values, &table(expected), 20_000);
}

#[test]
fn connected_distributions_all_have_their_weights() {
    // Not both 0.
    let some: fn(&mut ModelBuilder, &[Expr]) = |m, x| {
        let either = m.or(x[0], x[1]);
        require(m, either);
    };
    let expected: &[(&[u64], f64)] = &[(&[0, 1], 0.25), (&[1, 0], 0.25), (&[1, 1], 0.5)];
    connected("both", &[[1, 3]; 2], some, expected);
    // Both weights only with 0 for `x = 0, y = 1`, so they are released.
    let ordered: fn(&mut ModelBuilder, &[Expr]) = |m, x| {
        let ordered = m.less_equal(x[0], x[1]);
        require(m, ordered);
    };
    let third = 1. / 3.;
    let expected: &[(&[u64], f64)] = &[(&[0, 0], third), (&[0, 1], third), (&[1, 1], third)];
    connected("forced", &[[1, 1]; 2], ordered, expected);
    // Three, with an even number of ones.
    let parity: fn(&mut ModelBuilder, &[Expr]) = |m, x| {
        let two = m.xor(x[0], x[1]);
        let three = m.xor(two, x[2]);
        let even = m.logical_not(three);
        require(m, even);
    };
    let expected: &[(&[u64], f64)] = &[
        (&[0, 0, 0], 0.125),
        (&[0, 1, 1], 0.125),
        (&[1, 0, 1], 0.375),
        (&[1, 1, 0], 0.375),
    ];
    connected("three", &[[1, 3], [1, 1], [1, 1]], parity, expected);
    let quarters: &[(&[u64], f64)] = &[
        (&[0, 0, 0], 0.25),
        (&[0, 1, 1], 0.25),
        (&[1, 0, 1], 0.25),
        (&[1, 1, 0], 0.25),
    ];
    connected("even", &[[1, 1]; 3], parity, quarters);
}

/// `x <= y` with 1:1 on `x`. With `y = 0` a little more likely than `x = 0` the
/// weights cannot be met and are released. With it a little less likely they can, by
/// less than the arithmetic tells apart, and the call reaches its limit.
#[test]
fn weights_that_are_off_by_rounding() {
    for (weights, expected) in [
        ([2_000_000_001, 2_000_000_000], (10, 0)),
        ([2_000_000_000, 2_000_000_001], (0, 10)),
    ] {
        let mut m = ModelBuilder::new();
        let x = [(); 2].map(|()| m.variable(width(1)).expr());
        let below = m.less_equal(x[0], x[1]);
        require(&mut m, below);
        dist(&mut m, x[0]).value(0, 1).value(1, 1).require();
        dist(&mut m, x[1])
            .value(0, weights[0])
            .value(1, weights[1])
            .require();
        let values = [Value::Random; 2];
        assert_eq!(solved(m.finish(), &values, 10), expected);
    }
}

/// Each item is then chosen by its weight alone, among the combinations that have a
/// solution.
#[test]
fn weights_that_cannot_all_be_met_are_released() {
    let same: fn(&mut ModelBuilder, &[Expr]) = |m, x| {
        let same = m.equal(x[0], x[1]);
        require(m, same);
    };
    let expected: &[(&[u64], f64)] = &[(&[0, 0], 0.5), (&[1, 1], 0.5)];
    connected("same", &[[3, 1], [1, 3]], same, expected);
    let differ: fn(&mut ModelBuilder, &[Expr]) = |m, x| {
        let differ = m.not_equal(x[0], x[1]);
        require(m, differ);
    };
    let expected: &[(&[u64], f64)] = &[(&[0, 1], 0.75), (&[1, 0], 0.25)];
    connected("differ", &[[1, 1], [1, 3]], differ, expected);
    let chain: fn(&mut ModelBuilder, &[Expr]) = |m, x| {
        let same = m.equal(x[1], x[2]);
        require(m, same);
        let either = m.or(x[0], x[1]);
        require(m, either);
    };
    let third = 1. / 3.;
    let expected: &[(&[u64], f64)] = &[
        (&[0, 1, 1], third),
        (&[1, 0, 0], third),
        (&[1, 1, 1], third),
    ];
    connected("three", &[[1, 1], [1, 3], [3, 1]], chain, expected);
}

/// `x == y`, which `x = 1` cannot have although nothing shows it: with that left in,
/// the weights look like they cannot be met. No call releases them on that.
#[test]
fn an_unproven_combination_releases_nothing() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(1)).expr());
    let z = m.variable(width(32)).expr();
    let same = m.equal(x, y);
    require(&mut m, same);
    // No square is 5 modulo 2^32.
    let square = m.multiply(z, z);
    let five = m.constant(width(32), 5);
    let is = m.equal(square, five);
    let implied = m.implies(x, is);
    require(&mut m, implied);
    dist(&mut m, x).value(0, 1).value(1, 3).require();
    dist(&mut m, y).value(0, 3).value(1, 1).require();
    assert_eq!(solved(m.finish(), &[Value::Random; 3], 40), (0, 40));
}

#[test]
fn connected_distributions_that_exclude_nothing_are_independent() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(1)).expr());
    let sum = m.variable(width(2)).expr();
    let [wide_x, wide_y] = [x, y].map(|v| m.zero_extend(v, width(2)));
    let added = m.add(wide_x, wide_y);
    let is = m.equal(sum, added);
    require(&mut m, is);
    dist(&mut m, x).value(0, 1).value(1, 3).require();
    dist(&mut m, y).value(0, 1).value(1, 1).require();
    let expected = table(&[
        (&[0, 0, 0], 0.125),
        (&[0, 1, 1], 0.125),
        (&[1, 0, 1], 0.375),
        (&[1, 1, 2], 0.375),
    ]);
    let values = [Value::Random; 3];
    assert_distribution("sum", m.finish(), &values, &expected, 20_000);
}

#[test]
fn connected_distributions_with_random_weights_and_conditions() {
    // The weight of `x = 0` is `w`, which leaves `x = y = 1` if it is 0.
    let mut m = ModelBuilder::new();
    let [x, y, w] = [(); 3].map(|()| m.variable(width(1)).expr());
    let same = m.equal(x, y);
    require(&mut m, same);
    let [zero, one] = [0, 1].map(|v| m.constant(width(1), v));
    let items = [(zero, w), (one, one)].map(|(value, weight)| DistItem::Matching {
        matches: m.equal(x, value),
        weight,
        bounds: (value, value),
        each: false,
    });
    let block = m.block();
    m.dist(block, None, x, &items);
    dist(&mut m, y).value(0, 1).value(1, 1).require();
    let third = 1. / 3.;
    let expected = table(&[
        (&[1, 1, 0], third),
        (&[0, 0, 1], third),
        (&[1, 1, 1], third),
    ]);
    let values = [Value::Random; 3];
    assert_distribution("weight", m.finish(), &values, &expected, 20_000);

    // Where the condition is false, `y` alone has weights. It is still 1:1 over
    // all solutions, which moves some of them to where the condition is false.
    let mut m = ModelBuilder::new();
    let [x, y, mode] = [(); 3].map(|()| m.variable(width(1)).expr());
    let same = m.equal(x, y);
    require(&mut m, same);
    let items = dist(&mut m, x).value(0, 1).value(1, 3).items;
    let block = m.block();
    m.dist(block, Some(mode), x, &items);
    dist(&mut m, y).value(0, 1).value(1, 1).require();
    let model = m.finish();
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let expected = weighted(&model, request);
    assert_distribution("condition", model, &values, &expected, 20_000);
}

/// Two items each on two variables of 16 bits under `x != y`: how many solutions
/// each of the four choices has would take counting 2^32 combinations.
#[test]
fn connected_distributions_that_cannot_be_counted_reach_the_limit() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(16)).expr());
    let below = m.not_equal(x, y);
    require(&mut m, below);
    for x in [x, y] {
        dist(&mut m, x)
            .range(0, 999, 1, false)
            .range(1000, 65535, 1, false)
            .require();
    }
    let solved = call(m.finish(), &[Value::Random; 2]);
    // The error names the first of them.
    let Err(SolveError::LimitReached {
        dist: Some((0, dist)),
    }) = solved
    else {
        panic!("{solved:?}");
    };
    assert_eq!(dist.index(), 1);
}

/// An expression that is not random is only tested for membership, which also a
/// random bound takes part in.
#[test]
fn a_distribution_on_a_state_only_tests_membership() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(3)).expr();
    let y = m.variable(width(3)).expr();
    let five = m.constant(width(3), 5);
    let single = DistItem::Matching {
        matches: m.equal(x, y),
        weight: m.constant(width(32), 9),
        bounds: (y, y),
        each: false,
    };
    let mut range = bounded(&mut m, x, y, five, false);
    if let DistItem::Matching { each, .. } = &mut range {
        *each = false;
    }
    let block = m.block();
    m.dist(block, None, x, &[single, range]);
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
    items.push(DistItem::Matching {
        matches: m.equal(x, eight),
        weight: w,
        bounds: (eight, eight),
        each: false,
    });
    let block = m.block();
    m.dist(block, Some(c), x, &items);
    let model = m.finish();
    let values = |c| [Value::Known(7), Value::Error, Value::Known(c)];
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
    };
    let apart = [part(&[]), part(&[])];
    assert!(solver.solve(&apart, &mut random).unwrap().is_some());
    // The two distributions are then on one variable.
    let links = [link(0, 0)];
    let shared = [part(&[]), part(&links)];
    let drawn = solver.solve(&shared, &mut random).unwrap().unwrap();
    assert_eq!(drawn[0], drawn[2]);
}

/// A random weight takes the values that it has in the solutions without weighing:
/// `w == 0` leaves `x` one value and every other `w` two.
#[test]
fn a_random_weight_is_as_likely_as_without_the_distribution() {
    let mut m = ModelBuilder::new();
    let [x, w] = [(); 2].map(|()| m.variable(width(2)).expr());
    let [zero, one] = [0, 1].map(|v| m.constant(width(2), v));
    let item = |m: &mut ModelBuilder, value, weight| DistItem::Matching {
        matches: m.equal(x, value),
        weight,
        bounds: (value, value),
        each: false,
    };
    let items = [item(&mut m, zero, w), item(&mut m, one, one)];
    let block = m.block();
    m.dist(block, None, x, &items);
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
    m.dist(block, Some(mode), x, &items);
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
    let items = [(y, 1), (three, 3)].map(|(value, weight)| DistItem::Matching {
        matches: m.equal(x, value),
        weight: m.constant(width(32), weight),
        bounds: (value, value),
        each: false,
    });
    let block = m.block();
    m.dist(block, None, x, &items);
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
    let items = [(one, quotient), (two, one)].map(|(value, weight)| DistItem::Matching {
        matches: m.equal(x, value),
        weight,
        bounds: (value, value),
        each: false,
    });
    let block = m.block();
    m.dist(block, None, x, &items);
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
    m.dist(block, Some(condition), x, &items);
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
    let expr = match below(3) {
        0 => m.add(variables[0], variables[1]),
        _ => variables[0],
    };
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
        let above = m.less_equal(low, expr);
        let under = m.less_equal(expr, high);
        items.push(DistItem::Matching {
            matches: m.logical_and(above, under),
            weight,
            bounds: (low, high),
            each: !divided,
        });
        text += &format!("; [{first}:{last}] {weighs} divided {divided}");
    }
    if below(3) == 0 {
        let weight = below(4);
        let (weight, weighs) = number(&mut m, &mut below, weight);
        // What the default may stand for: everything, or the values up to a
        // bound.
        let within = match below(2) {
            0 => m.constant(width(1), 1),
            _ => {
                let bound = m.constant(word, below(top));
                text += &format!("; within {bound:?}");
                m.less_equal(expr, bound)
            }
        };
        items.push(DistItem::Default { weight, within });
        text += &format!("; default {weighs}");
    }
    let guard = (below(6) == 0).then(|| {
        let v = variables[below(variables.len() as u64) as usize];
        text += &format!("; if {v:?}");
        m.truncate(v, width(1))
    });
    let block = m.block();
    m.dist(block, guard, expr, &items);
    let values = vec![Value::Random; variables.len()];
    (m.finish(), values, text)
}

/// A problem with two or three distributions on a few narrow variables that
/// constraints connect, some with a random condition or weight and with items that
/// share values.
fn random_linked_problem(seed: u64) -> (Model, String) {
    let mut random = SplitMix64(seed);
    let mut below = move |n: u64| random.below(n);
    let bits = 1 + below(2) as u32;
    let word = width(bits);
    let top = word.max_value() + 1;
    let mut m = ModelBuilder::new();
    let variables: Vec<Expr> = (0..2 + below(2)).map(|_| m.variable(word).expr()).collect();
    let mut text = format!("seed {seed}, {bits} bits, {} variables", variables.len());
    let count = variables.len() as u64;
    for _ in 0..1 + below(2) {
        let [a, b] = [(); 2].map(|()| variables[below(count) as usize]);
        let kind = below(4);
        let constraint = match kind {
            0 => m.less_equal(a, b),
            1 => m.not_equal(a, b),
            2 => {
                let sum = m.add(a, b);
                let value = m.constant(word, below(top));
                m.not_equal(sum, value)
            }
            _ => {
                let first = m.equal(a, b);
                let second = variables[below(count) as usize];
                let value = m.constant(word, below(top));
                let is = m.equal(second, value);
                m.logical_or(first, is)
            }
        };
        text += &format!("; constraint {kind} {a:?} {b:?}");
        require(&mut m, constraint);
    }
    for _ in 0..2 + below(2) {
        let expr = variables[below(count) as usize];
        let mut items = Vec::new();
        text += &format!("; dist {expr:?}");
        for _ in 0..1 + below(3) {
            let low = below(top);
            let high = low + below(top - low);
            // A constant, or now and then a variable.
            let (weight, weighs) = if below(10) == 0 {
                let v = variables[below(count) as usize];
                (v, format!("{v:?}"))
            } else {
                let value = 1 + below(3);
                (m.constant(width(32), value), value.to_string())
            };
            let divided = below(2) == 0;
            let [low_expr, high_expr] = [low, high].map(|v| m.constant(word, v));
            let above = m.less_equal(low_expr, expr);
            let under = m.less_equal(expr, high_expr);
            items.push(DistItem::Matching {
                matches: m.logical_and(above, under),
                weight,
                bounds: (low_expr, high_expr),
                each: !divided,
            });
            text += &format!(" [{low}:{high}] {weighs} divided {divided}");
        }
        let guard = (below(6) == 0).then(|| {
            let v = variables[below(count) as usize];
            text += &format!(" if {v:?}");
            m.truncate(v, width(1))
        });
        let block = m.block();
        m.dist(block, guard, expr, &items);
    }
    (m.finish(), text)
}

#[test]
fn random_linked_problems_have_the_probabilities_of_the_reference() {
    let mut limited = Vec::new();
    for seed in 0..600 {
        let (model, text) = random_linked_problem(seed);
        let values = vec![Value::Random; model.variables().len()];
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let expected = weighted(&model, request);
        let mut solver = One::new(model.clone());
        let first = solver.solve(request, &mut SplitMix64(1));
        if matches!(first, Err(SolveError::LimitReached { .. })) {
            limited.push(seed);
            continue;
        }
        let draws = (40 * expected.len() as u32).clamp(400, 4000);
        assert_distribution(&text, model, &values, &expected, draws);
    }
    assert!(limited.len() < 6, "the limit in {limited:?}");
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
    m.dist(block, None, x, &items);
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
        assert_eq!(drawn.expect("no limit").expect("x == 0")[0], 0);
    }
}

/// How many of `calls` calls give a solution, and how many end at the limit.
fn solved(model: Model, values: &[Value], calls: u32) -> (u32, u32) {
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut source = SplitMix64(7);
    let mut random = move || source.next();
    let (mut ok, mut limit) = (0, 0);
    for _ in 0..calls {
        match solver.solve(request, &mut random) {
            Ok(Some(_)) => ok += 1,
            Err(SolveError::LimitReached { .. }) => limit += 1,
            other => panic!("{other:?}"),
        }
    }
    (ok, limit)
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
        assert_eq!(solved(m.finish(), &[Value::Random], 100), (100, 0));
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
        let (ok, _) = solved(m.finish(), &[Value::Random], 100);
        assert!(ok >= most - 5, "{ok} of 100");
    }
}

/// Narrowing a large component takes all of the work, and the first value is still
/// tried.
#[test]
fn a_large_component_is_solved() {
    type Order = fn(&mut ModelBuilder, Expr, Expr) -> Expr;
    let chain: Order = |m, a, b| m.less_equal(a, b);
    let differ: Order = |m, a, b| m.not_equal(a, b);
    for (length, order) in [(9000, chain), (30_000, differ)] {
        let mut m = ModelBuilder::new();
        let a: Vec<Expr> = (0..length).map(|_| m.variable(width(32)).expr()).collect();
        for pair in a.windows(2) {
            let ordered = order(&mut m, pair[0], pair[1]);
            require(&mut m, ordered);
        }
        dist(&mut m, a[0])
            .value(1, 1)
            .range(2, 9, 3, false)
            .require();
        let values = vec![Value::Random; a.len()];
        assert_eq!(solved(m.finish(), &values, 2), (2, 0));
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
    // Switched on, it connects them and excludes nothing.
    let expected: Vec<_> = expected
        .into_iter()
        .map(|(mut v, p)| {
            v[2] = 1;
            (v, p)
        })
        .collect();
    assert_distribution("on", model, &values(1), &expected, 20_000);
}

/// Once a component without a distribution reaches the limit, the ones after it are
/// not drawn: they take no random words.
#[test]
fn the_limit_stops_a_call_without_distributions() {
    let words = |components: usize| {
        let mut m = ModelBuilder::new();
        let mut variables = 0;
        for _ in 0..components {
            let [y, z] = [(); 2].map(|()| m.variable(width(32)).expr());
            let [wide_y, wide_z] = [y, z].map(|e| m.zero_extend(e, width(64)));
            let product = m.multiply(wide_y, wide_z);
            let prime = m.constant(width(64), 4_294_967_291);
            let is = m.equal(product, prime);
            require(&mut m, is);
            let two = m.constant(width(32), 2);
            for factor in [y, z] {
                let above = m.less(two, factor);
                require(&mut m, above);
            }
            variables += 2;
        }
        let model = m.finish();
        let enabled = vec![true; model.blocks()];
        let values = vec![Value::Random; variables];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let mut source = SplitMix64(7);
        let mut taken = 0u64;
        let mut random = || {
            taken += 1;
            source.next()
        };
        let mut solver = One::new(model);
        let drawn = solver.solve(request, &mut random).map(|_| ());
        assert!(matches!(drawn, Err(SolveError::LimitReached { .. })));
        taken
    };
    assert_eq!(words(4), words(1));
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
            DistItem::Matching {
                matches: m.equal(x, value),
                weight: weight.unwrap_or_else(|| m.constant(width(4), 1)),
                bounds: (value, value),
                each: false,
            }
        });
        let block = m.block();
        m.dist(block, condition, x, &items);
        let values = vec![Value::Random; 6 + usize::from(decided)];
        assert_eq!(solved(m.finish(), &values, 40), (40, 0));
    }
}

/// An item that matches `value` with the weight `weight`, expressions of the widths of
/// `expr` and of any width.
fn weighing(m: &mut ModelBuilder, expr: Expr, value: Expr, weight: Expr) -> DistItem {
    DistItem::Matching {
        matches: m.equal(expr, value),
        weight,
        bounds: (value, value),
        each: false,
    }
}

/// `expr dist {value := weight, ...}` under `guard`, in a block of its own, with
/// constant values.
fn weigh_values(m: &mut ModelBuilder, guard: Option<Expr>, expr: Expr, values: &[(u64, Expr)]) {
    let items: Vec<DistItem> = values
        .iter()
        .map(|&(value, weight)| {
            let value = m.constant(m.width(expr), value);
            weighing(m, expr, value, weight)
        })
        .collect();
    let block = m.block();
    m.dist(block, guard, expr, &items);
}

/// Models in which a distribution is on what another one reads: its condition, a
/// weight or a bound, itself or through a constraint.
fn chain(number: u32) -> Model {
    let mut m = ModelBuilder::new();
    let [one, three, seven, nine] = [1, 3, 7, 9].map(|v| m.constant(width(32), v));
    match number {
        // `g dist {0 := 1, 1 := 9}; if (g) x dist {1, 2}`
        0 => {
            let g = m.variable(width(1)).expr();
            let x = m.variable(width(4)).expr();
            weigh_values(&mut m, None, g, &[(0, one), (1, nine)]);
            weigh_values(&mut m, Some(g), x, &[(1, one), (2, one)]);
        }
        // `k dist {0 := 1, 1 := 9}; if (k == 1) x dist {7}`
        1 => {
            let k = m.variable(width(1)).expr();
            let x = m.variable(width(4)).expr();
            weigh_values(&mut m, None, k, &[(0, one), (1, nine)]);
            let unit = m.constant(width(1), 1);
            let is = m.equal(k, unit);
            weigh_values(&mut m, Some(is), x, &[(7, one)]);
        }
        // `n dist {1 := 9, 7 := 1}; at dist {[0:n] :/ 1}`
        2 => {
            let n = m.variable(width(3)).expr();
            let at = m.variable(width(3)).expr();
            weigh_values(&mut m, None, n, &[(1, nine), (7, one)]);
            let zero = m.constant(width(3), 0);
            let below = m.less_equal(at, n);
            let items = [DistItem::Matching {
                matches: below,
                weight: one,
                bounds: (zero, n),
                each: false,
            }];
            let block = m.block();
            m.dist(block, None, at, &items);
        }
        // `k dist {0, 1, 2, 3 := 7}; x dist {0 := k, 1 := 1}`
        3 => {
            let k = m.variable(width(2)).expr();
            let x = m.variable(width(1)).expr();
            weigh_values(&mut m, None, k, &[(0, one), (1, one), (2, one), (3, seven)]);
            let wide = m.zero_extend(k, width(32));
            weigh_values(&mut m, None, x, &[(0, wide), (1, one)]);
        }
        // `x dist {0 := 1, 1 := 9}; x == w; y dist {0 := w, 1 := 1}`
        4 => {
            let [x, w, y] = [(); 3].map(|()| m.variable(width(1)).expr());
            weigh_values(&mut m, None, x, &[(0, one), (1, nine)]);
            let same = m.equal(x, w);
            require(&mut m, same);
            let wide = m.zero_extend(w, width(32));
            weigh_values(&mut m, None, y, &[(0, wide), (1, one)]);
        }
        // Three, each the condition of the next, the middle one with a random weight.
        _ => {
            let [a, b, c, w] = [(); 4].map(|()| m.variable(width(1)).expr());
            weigh_values(&mut m, None, a, &[(0, one), (1, three)]);
            let wide = m.zero_extend(w, width(32));
            weigh_values(&mut m, Some(a), b, &[(0, wide), (1, three)]);
            weigh_values(&mut m, Some(b), c, &[(0, one), (1, seven)]);
        }
    }
    m.finish()
}

#[test]
fn a_distribution_that_another_reads_keeps_its_weights() {
    for number in 0..6 {
        let model = chain(number);
        let values = vec![Value::Random; model.variables().len()];
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let expected = weighted(&model, request);
        let draws = (400 * expected.len() as u32).min(20_000);
        assert_distribution(&format!("chain {number}"), model, &values, &expected, draws);
    }
}

/// `g dist {0 := 1, 1 := 9}; if (g) x dist {1, 2}` with a wide `x`, which hardly any
/// draw without the weights of `g` gives a `g` of 1.
#[test]
fn the_condition_of_a_wide_distribution_keeps_its_weights() {
    let mut m = ModelBuilder::new();
    let g = m.variable(width(1)).expr();
    let x = m.variable(width(32)).expr();
    let [one, nine] = [1, 9].map(|v| m.constant(width(32), v));
    weigh_values(&mut m, None, g, &[(0, one), (1, nine)]);
    weigh_values(&mut m, Some(g), x, &[(1, one), (2, one)]);
    let values = [Value::Random; 2];
    let enabled = [true; 2];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(m.finish());
    let mut random = SplitMix64(5);
    let mut ones = 0;
    for _ in 0..2000 {
        let solved = solver.solve(request, &mut random);
        ones += u32::from(solved.expect("no limit").expect("a solution")[0] == 1);
    }
    assert!((1730..1870).contains(&ones), "{ones} of 2000");
}

/// `dist {1 := 1, 5 := 3}` on each of several variables that constraints connect,
/// whose values have to be found for them to be tried together.
#[test]
fn connected_distributions_on_wide_variables_are_drawn() {
    for (bits, count, sorted) in [(10, 2, true), (10, 4, false), (32, 3, true)] {
        let mut m = ModelBuilder::new();
        let x: Vec<Expr> = (0..count).map(|_| m.variable(width(bits)).expr()).collect();
        for pair in x.windows(2) {
            let linked = if sorted {
                m.less_equal(pair[0], pair[1])
            } else {
                m.not_equal(pair[0], pair[1])
            };
            require(&mut m, linked);
        }
        for &x in &x {
            dist(&mut m, x).value(1, 1).value(5, 3).require();
        }
        let values = vec![Value::Random; x.len()];
        // Two values cannot make more than two neighbors differ all the way.
        assert_eq!(
            solved(m.finish(), &values, 20),
            (20, 0),
            "{bits} {count} {sorted}"
        );
    }
}

/// The plan of the combination that is drawn has its own share of splitting, beside
/// what proving that there are combinations took: `z` is a power of 2 above `x`,
/// which takes splitting to hit.
#[test]
fn the_drawn_combination_has_its_own_splitting() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(3)).expr());
    let z = m.variable(width(24)).expr();
    let ordered = m.less_equal(x, y);
    require(&mut m, ordered);
    let one = m.constant(width(24), 1);
    let less = m.subtract(z, one);
    let both = m.and(z, less);
    let zero = m.constant(width(24), 0);
    let power = m.equal(both, zero);
    require(&mut m, power);
    let wide = m.zero_extend(x, width(24));
    let above = m.less(wide, z);
    require(&mut m, above);
    for v in [x, y] {
        dist(&mut m, v).range(0, 7, 1, false).require();
    }
    assert_eq!(solved(m.finish(), &[Value::Random; 3], 30), (30, 0));
}

/// `x && y -> z * z == 5`, which has no solution and nothing proves it: the weights
/// can be met without `x = y = 1`, but a table that gives it a part has nothing to
/// show for that, and no other table is taken.
#[test]
fn a_combination_without_a_solution_found_has_no_part() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(1)).expr());
    let z = m.variable(width(32)).expr();
    let square = m.multiply(z, z);
    let five = m.constant(width(32), 5);
    let is = m.equal(square, five);
    let both = m.and(x, y);
    let implied = m.implies(both, is);
    require(&mut m, implied);
    for v in [x, y] {
        dist(&mut m, v).value(0, 1).value(1, 1).require();
    }
    assert_eq!(solved(m.finish(), &[Value::Random; 3], 20), (0, 20));
}

/// Distributions that read each other are refused, whatever the call draws: the
/// examples of the ruling, by weights and by conditions, through constraints, and
/// three in a ring.
#[test]
fn distributions_that_read_each_other_are_drawn_together() {
    for number in 0..4 {
        let mut m = ModelBuilder::new();
        let [x, y, z, w] = [(); 4].map(|()| m.variable(width(1)).expr());
        let [one, two] = [1, 2].map(|v| m.constant(width(32), v));
        let [wide_x, wide_y, wide_z, wide_w] = [x, y, z, w].map(|v| m.zero_extend(v, width(32)));
        match number {
            // `x dist {0 := y, 1 := 1}; y dist {0 := x, 1 := 2}`
            0 => {
                weigh_values(&mut m, None, x, &[(0, wide_y), (1, one)]);
                weigh_values(&mut m, None, y, &[(0, wide_x), (1, two)]);
            }
            // `if (y) x dist {..}; if (x) y dist {..}`
            1 => {
                weigh_values(&mut m, Some(y), x, &[(0, one), (1, two)]);
                weigh_values(&mut m, Some(x), y, &[(0, one), (1, two)]);
            }
            // `w == y; z == x; x dist {0 := w, ..}; y dist {0 := z, ..}`
            2 => {
                let first = m.equal(w, y);
                require(&mut m, first);
                let second = m.equal(z, x);
                require(&mut m, second);
                weigh_values(&mut m, None, x, &[(0, wide_w), (1, one)]);
                weigh_values(&mut m, None, y, &[(0, wide_z), (1, two)]);
            }
            _ => {
                weigh_values(&mut m, None, x, &[(0, wide_z), (1, one)]);
                weigh_values(&mut m, None, y, &[(0, wide_x), (1, one)]);
                weigh_values(&mut m, None, z, &[(0, wide_y), (1, one)]);
            }
        }
        let model = m.finish();
        let values = [Value::Random; 4];
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let expected = weighted(&model, request);
        let draws = (100 * expected.len() as u32).min(20_000);
        assert_distribution(&format!("cycle {number}"), model, &values, &expected, draws);
    }
}

/// `x <= y; w <= x; v <= y` with `w` a weight of `x` and `v` one of `y`: what each
/// reads is connected to the other only through its own expression.
#[test]
fn own_weights_on_linked_variables_are_no_cycle() {
    let mut m = ModelBuilder::new();
    let [x, y, w, v] = [(); 4].map(|()| m.variable(width(2)).expr());
    for (low, high) in [(x, y), (w, x), (v, y)] {
        let ordered = m.less_equal(low, high);
        require(&mut m, ordered);
    }
    let one = m.constant(width(32), 1);
    for (expr, weight) in [(x, w), (y, v)] {
        let weight = m.zero_extend(weight, width(32));
        weigh_values(&mut m, None, expr, &[(2, weight), (3, one)]);
    }
    assert_eq!(solved(m.finish(), &[Value::Random; 4], 40), (40, 0));
}

/// An item that matches `value` with the constant weight `weight`.
fn item_at(m: &mut ModelBuilder, expr: Expr, value: Expr, weight: u64) -> DistItem {
    DistItem::Matching {
        matches: m.equal(expr, value),
        weight: m.constant(width(32), weight),
        bounds: (value, value),
        each: false,
    }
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
    m.dist(block, None, x, &items);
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
    m.dist(block, None, x, &items);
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

/// Two distributions under one random condition, on variables that a constraint
/// links, do not read each other.
#[test]
fn distributions_under_one_random_condition_are_drawn_together() {
    for otherwise in [false, true] {
        let mut m = ModelBuilder::new();
        let mode = m.variable(width(1)).expr();
        let [x, y] = [(); 2].map(|()| m.variable(width(2)).expr());
        let [one, three] = [1, 3].map(|v| m.constant(width(32), v));
        weigh_values(&mut m, Some(mode), x, &[(1, one), (3, three)]);
        let ordered = m.less_equal(x, y);
        let guarded = m.implies(mode, ordered);
        require(&mut m, guarded);
        let other = m.logical_not(mode);
        let guard = if otherwise { other } else { mode };
        weigh_values(&mut m, Some(guard), y, &[(1, one), (3, three)]);
        let model = m.finish();
        let values = [Value::Random; 3];
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let expected = weighted(&model, request);
        assert_distribution("one condition", model, &values, &expected, 20_000);
    }
}

/// Alike distributions on variables under `unique` or a bound on their sum, which
/// are drawn by how many have each item.
#[test]
fn alike_distributions_have_the_probabilities_of_the_reference() {
    let mut random = SplitMix64(11);
    let mut below = move |n: u64| random.below(n);
    for problem in 0..150 {
        let unique = problem % 2 == 0;
        let mut m = ModelBuilder::new();
        let count = 2 + below(2) as usize;
        let word = width(3);
        let variables: Vec<Expr> = (0..count).map(|_| m.variable(word).expr()).collect();
        if unique {
            let c = m.unique(&variables);
            require(&mut m, c);
        } else {
            let wide: Vec<Expr> = (variables.iter())
                .map(|&x| m.zero_extend(x, width(8)))
                .collect();
            let total = m.sum(width(8), &wide);
            let bound = m.constant(width(8), 1 + below(20));
            let c = if below(2) == 0 {
                m.less(total, bound)
            } else {
                m.less(bound, total)
            };
            require(&mut m, c);
        }
        // Two or three ranges that share no value, with the same weights for all.
        let first = below(5);
        let second = first + 1 + below(6 - first);
        let ends = [(0, first), (first + 1, second), (second + 1, 7)];
        let items = 2 + below(2) as usize;
        let weights: Vec<u64> = (0..items).map(|_| 1 + below(8)).collect();
        for &x in &variables {
            let mut builder = dist(&mut m, x);
            for (&(low, high), &weight) in ends.iter().zip(&weights) {
                builder = builder.range(low, high, weight, true);
            }
            builder.require();
        }
        let model = m.finish();
        let values = vec![Value::Random; count];
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let expected = weighted(&model, request);
        // The bound on the statistic holds only where every outcome is expected a
        // few times.
        let least = expected.iter().map(|e| e.1).fold(1.0, f64::min);
        if least * 6000.0 < 2.0 {
            continue;
        }
        let draws = ((2.0 / least).ceil() as u32).max(1000);
        let text = format!("problem {problem}: {count}, unique {unique}, {weights:?}, {ends:?}");
        assert_distribution(&text, model, &values, &expected, draws);
    }
}

/// `default` stands only for what it may (18.5.3): the listed value has half the
/// weight, the others that `within` allows share the other half, and the rest
/// never come out.
#[test]
fn a_default_stands_only_for_its_values() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(3)).expr();
    dist(&mut m, x)
        .value(0, 1)
        .otherwise_within(0, 3, 1)
        .require();
    let sixth = 1.0 / 6.0;
    let expected = table(&[(&[0], 0.5), (&[1], sixth), (&[2], sixth), (&[3], sixth)]);
    assert_distribution("within", m.finish(), &[Value::Random], &expected, 6000);
}

/// `count` bits of `x` from `low`, as a front end reads a field.
fn field(m: &mut ModelBuilder, x: Expr, low: u64, count: u32) -> Expr {
    let by = m.constant(width(8), low);
    let moved = m.shift_right(x, by);
    m.truncate(moved, width(count))
}

/// Distributions on fields of one variable, which choose their items on their own
/// unless a constraint ties their bits.
#[test]
fn distributions_on_fields_have_the_probabilities_of_the_reference() {
    let mut random = SplitMix64(23);
    let mut below = move |n: u64| random.below(n);
    for problem in 0..200 {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(6)).expr();
        let y = m.variable(width(2)).expr();
        let fields: Vec<Expr> = (0..3).map(|at| field(&mut m, x, 2 * at, 2)).collect();
        // A constraint on the whole variable, on one field, between two fields, on
        // a field and the other variable, or none.
        let tie = below(5);
        let bound = 1 + below(60);
        let one = below(3) as usize;
        let c = match tie {
            0 => {
                let bound = m.constant(width(6), bound);
                Some(m.less(x, bound))
            }
            1 => {
                let not = m.constant(width(2), below(4));
                Some(m.not_equal(fields[one], not))
            }
            2 => Some(m.less_equal(fields[one], fields[(one + 1) % 3])),
            3 => Some(m.not_equal(fields[one], y)),
            _ => None,
        };
        if let Some(c) = c {
            require(&mut m, c);
        }
        let count = 2 + below(2) as usize;
        let mut weights = Vec::new();
        for &expr in &fields[..count] {
            let first = below(3);
            let weight = 1 + below(5);
            let other = below(5);
            weights.push((first, weight, other));
            dist(&mut m, expr)
                .range(0, first, weight, true)
                .otherwise(other)
                .require();
        }
        let model = m.finish();
        let values = vec![Value::Random; 2];
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let expected = weighted(&model, request);
        let least = expected.iter().map(|e| e.1).fold(1.0, f64::min);
        if least * 8000.0 < 2.0 {
            continue;
        }
        let draws = ((2.0 / least).ceil() as u32).max(1000);
        let text = format!("problem {problem}: tie {tie} {bound} {one}, {weights:?}");
        assert_distribution(&text, model, &values, &expected, draws);
    }
}

/// Every bit of a wide vector with its own distribution, far more combinations of
/// items than a table holds.
#[test]
fn a_distribution_on_each_bit_is_drawn() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(32)).expr();
    for at in 0..32 {
        let bit = field(&mut m, x, at, 1);
        dist(&mut m, bit).value(0, 1).value(1, 3).require();
    }
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random],
        enabled: &[true; 32],
    };
    let mut source = SplitMix64(4);
    let mut random = move || source.next();
    let mut ones = 0u32;
    for _ in 0..200 {
        let drawn = solver.solve(request, &mut random).expect("no limit");
        ones += (drawn.expect("a solution")[0] as u32).count_ones();
    }
    // 6400 bits, 3/4 of them ones, to within 6 standard deviations.
    assert!(ones.abs_diff(4800) < 210, "{ones}");
}

/// Compares the draws of `model`, every variable random, with the reference.
fn matches_reference(name: &str, model: Model, draws: u32) {
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let expected = weighted(&model, request);
    assert_distribution(name, model, &values, &expected, draws);
}

/// A distribution whose condition is false is not read, so random values that leave
/// its weight undefined are solutions (18.3), also where connected distributions are
/// drawn from a table.
#[test]
fn an_undefined_weight_under_a_false_condition_excludes_nothing() {
    let mut m = ModelBuilder::new();
    let g = m.variable(width(1)).expr();
    let d = m.variable(width(2)).expr();
    let x = m.variable(width(1)).expr();
    let y = m.variable(width(1)).expr();
    let same = m.equal(x, y);
    require(&mut m, same);
    let three = m.constant(width(2), 3);
    let weight = m.divide_unsigned(three, d);
    let weight = m.zero_extend(weight, width(32));
    let one = m.constant(width(32), 1);
    weigh_values(&mut m, Some(g), x, &[(0, weight), (1, one)]);
    weigh_values(&mut m, None, y, &[(0, one), (1, one)]);
    matches_reference("undefined under false", m.finish(), 40_000);
}

/// `x == y[0]; y dist {lower half :/ 1, upper half :/ 3}; x dist {0 := y >> 1, 1 :=
/// 1}` over `bits` bits of `y`.
fn fed_by_its_link(bits: u32) -> Model {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(1)).expr();
    let y = m.variable(width(bits)).expr();
    let low = m.truncate(y, width(1));
    let same = m.equal(x, low);
    require(&mut m, same);
    let top = (1 << bits) - 1;
    let half = top / 2;
    dist(&mut m, y)
        .range(0, half, 1, false)
        .range(half + 1, top, 3, false)
        .require();
    let one = m.constant(width(32), 1);
    let by = m.constant(width(bits), 1);
    let shifted = m.shift_right(y, by);
    let weight = m.zero_extend(shifted, width(32));
    weigh_values(&mut m, None, x, &[(0, weight), (1, one)]);
    m.finish()
}

/// The draws of `calls` in which the first variable is 0.
fn zeros_of_x(model: Model, values: &[Value], calls: u32) -> u32 {
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut source = SplitMix64(3);
    let mut random = move || source.next();
    let drawn = (0..calls).filter(|_| {
        let drawn = solver.solve(request, &mut random);
        drawn.expect("no limit").expect("a solution")[0] == 0
    });
    drawn.count() as u32
}

/// Past the number of values of the inputs that a table is made over, the call ends
/// in the limit: it never leaves weights out.
#[test]
fn inputs_past_a_table_reach_the_limit() {
    // With 64 values of the weight, `x == 0` as often as `w / (w + 1)` is on average
    // over `w = y >> 1`.
    let values = [Value::Random; 2];
    let zeros = zeros_of_x(fed_by_its_link(7), &values, 2000);
    assert!(zeros > 1850, "{zeros} of 2000");
    let solved = call(fed_by_its_link(8), &values);
    assert!(
        matches!(solved, Err(SolveError::LimitReached { .. })),
        "{solved:?}"
    );
}

/// Distributions with the same items but for weights of 0 in different places are
/// not alike.
#[test]
fn weights_of_zero_make_distributions_differ() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(2)).expr());
    let c = m.unique(&[x, y]);
    require(&mut m, c);
    for (variable, weights) in [(x, [1, 3, 0, 0]), (y, [0, 0, 1, 3])] {
        dist(&mut m, variable)
            .range(0, 1, weights[0], true)
            .range(2, 3, weights[1], true)
            .range(0, 2, weights[2], true)
            .range(3, 3, weights[3], true)
            .require();
    }
    matches_reference("weights of zero", m.finish(), 40_000);
}

/// A large ratio of weights is no conflict: `x dist {0 := 1, v := 2, 0 := 1}; x dist
/// {0 := K, 1 := 3}` can be met for every `K` above 3.
#[test]
fn a_large_ratio_of_weights_releases_nothing() {
    for k in [1000, 100_000, 10_000_000, 4_000_000_000] {
        let mut m = ModelBuilder::new();
        let v = m.variable(width(1)).expr();
        let x = m.variable(width(1)).expr();
        let [one, two, three, k_weight] = [1, 2, 3, k].map(|w| m.constant(width(32), w));
        let zero = m.constant(width(1), 0);
        let items = [
            weighing(&mut m, x, zero, one),
            weighing(&mut m, x, v, two),
            weighing(&mut m, x, zero, one),
        ];
        let block = m.block();
        m.dist(block, None, x, &items);
        weigh_values(&mut m, None, x, &[(0, k_weight), (1, three)]);
        matches_reference(&format!("K {k}"), m.finish(), 40_000);
    }
}

/// A bound computed from the variable it limits and another, which an earlier stage
/// would fix: past the values of the inputs that a table is made over, no stages
/// keep the ratios.
#[test]
fn an_input_of_several_variables_ties_them() {
    let mut m = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| m.variable(width(4)).expr());
    let same = m.equal(b, c);
    require(&mut m, same);
    let one = m.constant(width(32), 1);
    let block = m.block();
    let items = [weighing(&mut m, b, c, one)];
    m.dist(block, None, b, &items);
    let product = m.multiply(a, b);
    let zero = m.constant(width(4), 0);
    let below = m.less_equal(a, product);
    let items = [DistItem::Matching {
        matches: below,
        weight: one,
        bounds: (zero, product),
        each: false,
    }];
    let block = m.block();
    m.dist(block, None, a, &items);
    let solved = call(m.finish(), &[Value::Random; 3]);
    assert!(
        matches!(solved, Err(SolveError::LimitReached { .. })),
        "{solved:?}"
    );
}

/// `y dist {[0:y] := 1}; x dist {0 := y & 3, 1 := 1}`: the first reads `y` itself,
/// which no stage may fix before the second, whose ratios are among solutions with
/// the same `y & 3` only.
#[test]
fn an_input_that_is_more_than_anothers_ties_them() {
    let mut m = ModelBuilder::new();
    let y = m.variable(width(8)).expr();
    let x = m.variable(width(1)).expr();
    let one = m.constant(width(32), 1);
    let zero = m.constant(width(8), 0);
    let below = m.less_equal(zero, y);
    let items = [DistItem::Matching {
        matches: below,
        weight: one,
        bounds: (zero, y),
        each: false,
    }];
    let block = m.block();
    m.dist(block, None, y, &items);
    let low = m.truncate(y, width(2));
    let weight = m.zero_extend(low, width(32));
    let bit = m.truncate(y, width(1));
    let tied = m.equal(x, bit);
    require(&mut m, tied);
    weigh_values(&mut m, None, x, &[(0, weight), (1, one)]);
    let solved = call(m.finish(), &[Value::Random; 2]);
    assert!(
        matches!(solved, Err(SolveError::LimitReached { .. })),
        "{solved:?}"
    );
}
