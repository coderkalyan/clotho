// SPDX-License-Identifier: MIT

//! [`weighted`] on models whose probabilities follow by hand.

use super::weighted;
use crate::model::{DistItem, Expr, Model, ModelBuilder};
use crate::request::{Request, Value};
use crate::width::Width;

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

/// The variables of `widths` bits, and a model that `build` constrains.
fn model<const N: usize>(
    widths: [u32; N],
    build: impl FnOnce(&mut ModelBuilder, [Expr; N]),
) -> Model {
    let mut m = ModelBuilder::new();
    let variables = widths.map(|bits| m.variable(width(bits)).expr());
    build(&mut m, variables);
    m.finish()
}

fn constant(m: &mut ModelBuilder, like: Expr, value: u64) -> Expr {
    let width = m.width(like);
    m.constant(width, value)
}

/// `expr == value`.
fn is(m: &mut ModelBuilder, expr: Expr, value: u64) -> Expr {
    let value = constant(m, expr, value);
    m.equal(expr, value)
}

fn require(m: &mut ModelBuilder, expr: Expr) {
    let block = m.block();
    m.constraint(block, expr);
}

/// `value := weight`, both expressions.
fn item_of(m: &mut ModelBuilder, expr: Expr, value: Expr, weight: Expr) -> DistItem {
    DistItem::Matching {
        matches: m.equal(expr, value),
        weight,
        bounds: (value, value),
        each: false,
    }
}

/// `value := weight`.
fn item(m: &mut ModelBuilder, expr: Expr, value: u64, weight: u64) -> DistItem {
    let value = constant(m, expr, value);
    let weight = m.constant(width(32), weight);
    item_of(m, expr, value, weight)
}

/// `[low:high] := weight`, or `:/ weight` with `divided`.
fn range(
    m: &mut ModelBuilder,
    expr: Expr,
    (low, high): (u64, u64),
    weight: u64,
    divided: bool,
) -> DistItem {
    DistItem::Matching {
        matches: m.inside(expr, std::slice::from_ref(&(low..=high))),
        weight: m.constant(width(32), weight),
        bounds: (constant(m, expr, low), constant(m, expr, high)),
        each: !divided,
    }
}

/// `if (guard) expr dist {value := weight, ...}`.
fn dist(m: &mut ModelBuilder, guard: Option<Expr>, expr: Expr, items: &[(u64, u64)]) {
    let items: Vec<DistItem> = (items.iter())
        .map(|&(value, weight)| item(m, expr, value, weight))
        .collect();
    let block = m.block();
    m.dist(block, guard, expr, &items);
}

/// The probability of each solution of a call with all variables random.
fn solutions(model: &Model) -> Vec<(Vec<u64>, f64)> {
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    weighted(model, request)
}

/// The probability that a solution has `of`.
fn probability(solutions: &[(Vec<u64>, f64)], of: impl Fn(&[u64]) -> bool) -> f64 {
    let with = solutions.iter().filter(|(values, _)| of(values));
    with.map(|&(_, p)| p).sum()
}

/// Panics unless the solutions of `model` are these, with these probabilities.
fn assert_solutions(model: Model, expected: &[(&[u64], f64)]) {
    let solutions = solutions(&model);
    assert_eq!(solutions.len(), expected.len(), "{solutions:?}");
    for ((values, p), &(want, share)) in solutions.iter().zip(expected) {
        assert_eq!(values, want);
        assert!((p - share).abs() < 1e-9, "{values:?}: {p}, not {share}");
    }
}

#[track_caller]
fn assert_probability(solutions: &[(Vec<u64>, f64)], share: f64, of: impl Fn(&[u64]) -> bool) {
    let p = probability(solutions, of);
    assert!((p - share).abs() < 1e-9, "{p}, not {share}");
}

/// The two examples of 18.5.3 with another constraint.
#[test]
fn the_items_that_are_left_keep_their_ratio() {
    let unequal = model([9], |m, [x]| {
        dist(m, None, x, &[(100, 1), (200, 2), (300, 5)]);
        let not = is(m, x, 200);
        let not = m.logical_not(not);
        require(m, not);
    });
    assert_solutions(unequal, &[(&[100], 1.0 / 6.0), (&[300], 5.0 / 6.0)]);

    let whole = model([7], |m, [x]| {
        let items = [range(m, x, (100, 102), 1, false), item(m, x, 103, 1)];
        let block = m.block();
        m.dist(block, None, x, &items);
        let bound = constant(m, x, 101);
        let above = m.less(bound, x);
        require(m, above);
    });
    assert_solutions(whole, &[(&[102], 0.75), (&[103], 0.25)]);
}

/// A value that two items match has both shares (18.5.3).
#[test]
fn a_value_of_two_items_has_both_shares() {
    let overlap = model([2], |m, [x]| {
        let items = [range(m, x, (0, 1), 1, false), range(m, x, (1, 2), 1, false)];
        let block = m.block();
        m.dist(block, None, x, &items);
    });
    assert_solutions(overlap, &[(&[0], 0.25), (&[1], 0.5), (&[2], 0.25)]);
}

#[test]
fn a_condition_keeps_the_share_of_its_solutions() {
    // g == 0 has 4 solutions and g == 1 has 2.
    let guarded = model([1, 2], |m, [g, x]| {
        dist(m, Some(g), x, &[(0, 1), (1, 9)]);
    });
    let s = solutions(&guarded);
    assert_probability(&s, 1.0 / 3.0, |v| v[0] == 1);
    assert_probability(&s, 0.3, |v| v == [1, 1]);
    assert_probability(&s, 1.0 / 6.0, |v| v == [0, 3]);
}

#[test]
fn a_random_weight_is_as_likely_as_its_solutions() {
    let weighed = model([1, 2], |m, [x, w]| {
        let zero = constant(m, x, 0);
        let one = constant(m, x, 1);
        let weight = m.constant(width(2), 1);
        let items = [item_of(m, x, zero, w), item_of(m, x, one, weight)];
        let block = m.block();
        m.dist(block, None, x, &items);
    });
    let s = solutions(&weighed);
    assert_probability(&s, 1.0 / 7.0, |v| v[1] == 0);
    assert_probability(&s, 23.0 / 42.0, |v| v[0] == 0);
}

/// Each distribution reads the other's expression.
#[test]
fn distributions_that_read_each_other_are_both_met() {
    let weights = model([1, 1], |m, [x, y]| {
        for (expr, weight, other) in [(x, y, 1), (y, x, 2)] {
            let zero = constant(m, expr, 0);
            let one = constant(m, expr, 1);
            let constant = m.constant(width(1), 1);
            let items = if other == 1 {
                [
                    item_of(m, expr, zero, weight),
                    item_of(m, expr, one, constant),
                ]
            } else {
                let two = m.constant(width(2), other);
                let weight = m.zero_extend(weight, width(2));
                [item_of(m, expr, zero, weight), item_of(m, expr, one, two)]
            };
            let block = m.block();
            m.dist(block, None, expr, &items);
        }
    });
    assert_solutions(weights, &[(&[0, 1], 0.4), (&[1, 0], 0.2), (&[1, 1], 0.4)]);

    let conditions = model([1, 1], |m, [x, y]| {
        dist(m, Some(y), x, &[(0, 1), (1, 9)]);
        dist(m, Some(x), y, &[(0, 1), (1, 9)]);
    });
    assert_solutions(
        conditions,
        &[
            (&[0, 0], 0.25),
            (&[0, 1], 3.0 / 44.0),
            (&[1, 0], 3.0 / 44.0),
            (&[1, 1], 27.0 / 44.0),
        ],
    );
}

#[test]
fn a_distribution_written_twice_weighs_once() {
    let twice = model([1], |m, [x]| {
        dist(m, None, x, &[(0, 1), (1, 3)]);
        dist(m, None, x, &[(0, 1), (1, 3)]);
    });
    assert_solutions(twice, &[(&[0], 0.25), (&[1], 0.75)]);
}

#[test]
fn weights_that_can_be_met_are() {
    let ordered = model([1, 1], |m, [a, b]| {
        let order = m.less_equal(a, b);
        require(m, order);
        dist(m, None, a, &[(0, 1), (1, 1)]);
        dist(m, None, b, &[(0, 1), (1, 3)]);
    });
    assert_solutions(ordered, &[(&[0, 0], 0.25), (&[0, 1], 0.25), (&[1, 1], 0.5)]);

    // Among the distributions that meet both, the closest to uniform.
    let five = model([1, 2], |m, [a, b]| {
        dist(m, None, a, &[(0, 1), (1, 1)]);
        dist(m, None, b, &[(0, 1), (1, 1), (2, 1)]);
        let (first, second) = (is(m, a, 1), is(m, b, 2));
        let both = m.logical_and(first, second);
        let not = m.logical_not(both);
        require(m, not);
    });
    let twelfth = 1.0 / 12.0;
    assert_solutions(
        five,
        &[
            (&[0, 0], twelfth),
            (&[0, 1], twelfth),
            (&[0, 2], 1.0 / 3.0),
            (&[1, 0], 0.25),
            (&[1, 1], 0.25),
        ],
    );
}

/// Both weights 1:1 under `a <= b` leave `a < b` no probability, so both are
/// released; a third distribution is not.
#[test]
fn distributions_in_a_conflict_are_released() {
    let model = model([1, 1, 1], |m, [a, b, c]| {
        let order = m.less_equal(a, b);
        require(m, order);
        dist(m, None, a, &[(0, 1), (1, 1)]);
        dist(m, None, b, &[(0, 1), (1, 1)]);
        dist(m, None, c, &[(0, 1), (1, 3)]);
    });
    let s = solutions(&model);
    for pair in [[0, 0], [0, 1], [1, 1]] {
        assert_probability(&s, 1.0 / 3.0, |v| v[..2] == pair);
    }
    assert_probability(&s, 0.75, |v| v[2] == 1);
}

#[test]
fn a_single_item_each_leaves_the_solutions_uniform() {
    let ranges = model([7, 7], |m, [a, b]| {
        let less = m.less(a, b);
        require(m, less);
        for x in [a, b] {
            let items = [range(m, x, (0, 99), 1, false)];
            let block = m.block();
            m.dist(block, None, x, &items);
        }
    });
    let s = solutions(&ranges);
    assert_eq!(s.len(), 4950);
    assert!(s.iter().all(|&(_, p)| (p - 1.0 / 4950.0).abs() < 1e-12));
}

/// `if (g) x dist {1, 2}` leaves the weights on `g` as they are.
#[test]
fn a_distribution_that_another_one_reads_keeps_its_weights() {
    let model = model([1, 3], |m, [g, x]| {
        dist(m, None, g, &[(0, 1), (1, 9)]);
        dist(m, Some(g), x, &[(1, 1), (2, 1)]);
    });
    assert_probability(&solutions(&model), 0.9, |v| v[0] == 1);
}

#[test]
fn a_condition_on_what_a_distribution_is_on() {
    let model = model([3, 1], |m, [len, x]| {
        let items = [
            range(m, len, (0, 3), 1, true),
            range(m, len, (4, 7), 3, true),
        ];
        let block = m.block();
        m.dist(block, None, len, &items);
        let two = constant(m, len, 2);
        let short = m.less(len, two);
        dist(m, Some(short), x, &[(0, 1), (1, 1)]);
    });
    let s = solutions(&model);
    assert_probability(&s, 1.0 / 16.0, |v| v[0] == 2);
    assert_probability(&s, 3.0 / 16.0, |v| v[0] == 4);

    let either = model_of_either();
    let s = solutions(&either);
    assert_probability(&s, 0.25, |v| v[1] == 0);
}

/// `g || k; g dist; k dist {0 := 1, 1 := 3}; if (g) x dist`.
fn model_of_either() -> Model {
    model([1, 1, 1], |m, [g, k, x]| {
        let either = m.logical_or(g, k);
        require(m, either);
        dist(m, None, g, &[(0, 1), (1, 1)]);
        dist(m, None, k, &[(0, 1), (1, 3)]);
        dist(m, Some(g), x, &[(0, 1), (1, 1)]);
    })
}

/// `x <= y` under `mode` cannot have both weights, which leaves `mode` the share of
/// its solutions.
#[test]
fn a_conflict_under_a_condition() {
    let model = model([1, 2, 2], |m, [mode, x, y]| {
        dist(m, Some(mode), x, &[(1, 1), (3, 3)]);
        dist(m, Some(mode), y, &[(1, 1), (3, 3)]);
        let order = m.less_equal(x, y);
        let order = m.implies(mode, order);
        require(m, order);
    });
    let s = solutions(&model);
    assert_probability(&s, 3.0 / 19.0, |v| v[0] == 1);
    for pair in [[1, 1], [1, 3], [3, 3]] {
        assert!(probability(&s, |v| v[0] == 1 && v[1..] == pair) > 0.0);
    }
}

/// `c == a; c dist {v}; y dist {0 := v, 1 := 1}; a dist {0 := 1, 1 := 9}`.
#[test]
fn an_item_links_what_it_compares() {
    let model = model([1, 1, 1, 1], |m, [a, c, v, y]| {
        let same = m.equal(c, a);
        require(m, same);
        let weight = m.constant(width(1), 1);
        let items = [item_of(m, c, v, weight)];
        let block = m.block();
        m.dist(block, None, c, &items);
        let (zero, one) = (constant(m, y, 0), constant(m, y, 1));
        let items = [item_of(m, y, zero, v), item_of(m, y, one, weight)];
        let block = m.block();
        m.dist(block, None, y, &items);
        dist(m, None, a, &[(0, 1), (1, 9)]);
    });
    assert_probability(&solutions(&model), 0.9, |v| v[0] == 1);
}

/// `x dist {[0:n] :/ 1, 3 :/ 1}` leaves `n` as likely as its solutions are.
#[test]
fn a_random_bound_is_as_likely_as_its_solutions() {
    let model = model([2, 2], |m, [x, n]| {
        let weight = m.constant(width(32), 1);
        let zero = constant(m, x, 0);
        let below = m.less_equal(x, n);
        let three = constant(m, x, 3);
        let items = [
            DistItem::Matching {
                matches: below,
                weight,
                bounds: (zero, n),
                each: false,
            },
            item_of(m, x, three, weight),
        ];
        let block = m.block();
        m.dist(block, None, x, &items);
    });
    // x takes 0..=n and 3: 2, 3, 4 and 4 values.
    assert_probability(&solutions(&model), 2.0 / 13.0, |v| v[1] == 0);
}

/// A distribution on a state expression only constrains, whatever it reads.
#[test]
fn a_distribution_on_a_state_changes_no_shares() {
    let model = model([1, 1, 1], |m, [x, y, s]| {
        let same = m.equal(x, y);
        require(m, same);
        let items = [item(m, x, 0, 1), range(m, x, (0, 1), 1, false)];
        let block = m.block();
        m.dist(block, None, x, &items);
        let weight = m.constant(width(32), 1);
        let items = [
            item_of(m, s, y, weight),
            DistItem::Default {
                weight,
                within: m.constant(width(1), 1),
            },
        ];
        let block = m.block();
        m.dist(block, None, s, &items);
    });
    let values = [Value::Random, Value::Random, Value::Known(1)];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    assert_probability(&weighted(&model, request), 2.0 / 3.0, |v| v[0] == 0);
}

/// However large the ratio of two weights, it is no conflict.
#[test]
fn a_large_ratio_of_weights_is_met() {
    let model = model([1, 1, 1], |m, [a, v, q]| {
        let same = m.equal(v, a);
        require(m, same);
        dist(m, None, a, &[(0, 1), (1, u64::from(u32::MAX))]);
        let weight = m.constant(width(32), 1);
        let below = m.less_equal(q, v);
        let items = [DistItem::Matching {
            matches: below,
            weight,
            bounds: (constant(m, q, 0), v),
            each: true,
        }];
        let block = m.block();
        m.dist(block, None, q, &items);
    });
    let p = probability(&solutions(&model), |v| v[0] == 0);
    let expected = 1.0 / (1.0 + f64::from(u32::MAX));
    assert!((p / expected - 1.0).abs() < 1e-6, "{p}");
}

/// Both weights can be met, but only if the range is never chosen for 0.
#[test]
fn a_way_that_the_weights_leave_nothing() {
    let model = model([1], |m, [x]| {
        let items = [
            item(m, x, 0, 1),
            item(m, x, 1, 1),
            item(m, x, 1, 1),
            range(m, x, (0, 1), 1, true),
        ];
        let block = m.block();
        m.dist(block, None, x, &items);
        dist(m, None, x, &[(0, 1), (1, 3)]);
    });
    assert_solutions(model, &[(&[0], 0.25), (&[1], 0.75)]);
}

/// Two distributions whose items share values, against a solution by hand: the
/// probability of a solution is in proportion to the product, over the
/// distributions, of the sum of one factor for each item that it matches. With
/// `r` the factor of `0` over that of `[0:1]`, symmetry and the share 1/3 of `0`
/// give `r / (2r + 3) = 1/3`, so `r = 3`.
#[test]
fn overlapping_items_of_two_distributions() {
    let model = model([1, 1], |m, [x, y]| {
        let either = m.or(x, y);
        require(m, either);
        for x in [x, y] {
            let items = [item(m, x, 0, 1), range(m, x, (0, 1), 1, false)];
            let block = m.block();
            m.dist(block, None, x, &items);
        }
    });
    assert_solutions(
        model,
        &[
            (&[0, 1], 4.0 / 9.0),
            (&[1, 0], 4.0 / 9.0),
            (&[1, 1], 1.0 / 9.0),
        ],
    );
}

#[test]
fn a_random_condition_and_random_weights_alone() {
    // c -> x dist {0 := 3, 1 := 1}: c == 0 has 4 solutions, c == 1 has 2.
    let guarded = model([1, 2], |m, [c, x]| {
        dist(m, Some(c), x, &[(0, 3), (1, 1)]);
    });
    assert_solutions(
        guarded,
        &[
            (&[0, 0], 1.0 / 6.0),
            (&[0, 1], 1.0 / 6.0),
            (&[0, 2], 1.0 / 6.0),
            (&[0, 3], 1.0 / 6.0),
            (&[1, 0], 0.25),
            (&[1, 1], 1.0 / 12.0),
        ],
    );

    // Both weights are the same, so the solutions are uniform.
    let same = model([1, 1], |m, [x, y]| {
        let one = m.constant(width(2), 1);
        let wide = m.zero_extend(y, width(2));
        let weight = m.add(wide, one);
        let (zero, one) = (constant(m, x, 0), constant(m, x, 1));
        let items = [item_of(m, x, zero, weight), item_of(m, x, one, weight)];
        let block = m.block();
        m.dist(block, None, x, &items);
    });
    assert!(
        solutions(&same)
            .iter()
            .all(|&(_, p)| (p - 0.25).abs() < 1e-9)
    );
}

/// Large weights in a small ratio count as that ratio.
#[test]
fn only_the_ratio_of_large_weights_counts() {
    let model = model([1], |m, [x]| {
        let large = 1 << 30;
        let items = [item(m, x, 0, large), item(m, x, 1, 3 * large)];
        let block = m.block();
        m.dist(block, None, x, &items);
    });
    let values = [Value::Random];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    assert_eq!(
        weighted(&model, request),
        [(vec![0], 0.25), (vec![1], 0.75)]
    );
}
