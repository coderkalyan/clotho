// SPDX-License-Identifier: MIT

//! Distributions against enumeration: the frequencies of whole calls, and the choice
//! of an item.

use std::collections::BTreeMap;

use super::*;
use crate::model::{BlockId, DistItem, DistRange, ModelBuilder, Per};
use crate::reference::{Answer, SplitMix64, answer};
use crate::solver::{SolveError, Solver};

/// The probability of each of `solutions` after the distributions from `next` on have
/// taken their turns, in the order of the model: of each, an item by weight among
/// those with a value that a solution has, then one of those values, and at the end
/// one of the solutions that are left.
fn weighted(
    model: &Model,
    enabled: &[bool],
    solutions: &[Vec<u64>],
    next: usize,
) -> BTreeMap<Vec<u64>, f64> {
    let Some(dist) = model.dists().get(next) else {
        let each = 1.0 / solutions.len() as f64;
        return solutions.iter().map(|s| (s.clone(), each)).collect();
    };
    let mut all = BTreeMap::new();
    // Those for which the condition holds and those for which it does not, each with
    // its share of all solutions.
    let holds = |solution: &Vec<u64>| {
        enabled[model.block(dist.constraint).index()]
            && dist
                .guard
                .is_none_or(|guard| value_of(model, guard, solution) == Some(1))
    };
    let (under, rest): (Vec<_>, Vec<_>) = solutions.iter().cloned().partition(holds);
    let share = |part: &[Vec<u64>]| part.len() as f64 / solutions.len() as f64;
    if !rest.is_empty() {
        for (solution, probability) in weighted(model, enabled, &rest, next + 1) {
            *all.entry(solution).or_default() += share(&rest) * probability;
        }
    }
    if under.is_empty() {
        return all;
    }
    let mut by_value: BTreeMap<u64, Vec<Vec<u64>>> = BTreeMap::new();
    for solution in &under {
        let value = value_of(model, dist.expr, solution).expect("a member");
        by_value.entry(value).or_default().push(solution.clone());
    }
    let width = model.width(dist.expr);
    let sign = if dist.signed {
        1 << (width.bits() - 1)
    } else {
        0
    };
    let of = |expr: Expr| value_of(model, expr, &under[0]).expect("known");
    let within = |value: u64, low: Expr, high: Expr| {
        (of(low) ^ sign..=of(high) ^ sign).contains(&(value ^ sign))
    };
    let mut items = Vec::new();
    for item in &dist.items {
        let weight = of(item.weight) as f64;
        let members: Vec<u64> = by_value
            .keys()
            .copied()
            .filter(|&value| match item.bounds {
                Some((low, high)) => within(value, low, high),
                None => dist.items.iter().all(|other| {
                    other
                        .bounds
                        .is_none_or(|(low, high)| !within(value, low, high))
                }),
            })
            .collect();
        let size = match item.bounds {
            Some((low, high)) if item.per_value => {
                ((of(high) ^ sign) + 1).saturating_sub(of(low) ^ sign) as f64
            }
            _ => 1.0,
        };
        if weight > 0.0 && !members.is_empty() {
            items.push((weight * size, members));
        }
    }
    let total: f64 = items.iter().map(|&(weight, _)| weight).sum();
    for (weight, members) in items {
        for value in &members {
            let chosen = weight / total / members.len() as f64;
            for (solution, probability) in weighted(model, enabled, &by_value[value], next + 1) {
                *all.entry(solution).or_default() += share(&under) * chosen * probability;
            }
        }
    }
    all
}

/// Calls `solve` many times with every variable random and compares how often each
/// solution comes out with the enumeration.
fn check(model: Model, enabled: &[bool]) {
    const CALLS: u32 = 40_000;
    let values = vec![Value::Random; model.variables().len()];
    let request = Request {
        values: &values,
        enabled,
    };
    let Answer::Solutions(solutions) = answer(&model, request) else {
        panic!("a valid problem");
    };
    let expected = weighted(&model, enabled, &solutions, 0);
    let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
    let mut solver = Solver::new(model);
    let mut generator = SplitMix64(3);
    let mut random = move || generator.next();
    for _ in 0..CALLS {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        assert!(!solution.approximate);
        *counts.entry(solution.to_vec()).or_default() += 1;
    }
    for values in counts.keys() {
        assert!(expected.contains_key(values), "{values:?} is not expected");
    }
    let chi_square: f64 = expected
        .iter()
        .map(|(values, probability)| {
            let mean = probability * f64::from(CALLS);
            let count = f64::from(counts.get(values).copied().unwrap_or(0));
            (count - mean) * (count - mean) / mean
        })
        .sum();
    let freedom = (expected.len() - 1) as f64;
    let limit = freedom + 5.0 * (2.0 * freedom).sqrt() + 10.0;
    assert!(chi_square < limit, "{chi_square} with {freedom} degrees");
}

struct Problem {
    m: ModelBuilder,
    block: BlockId,
}

fn problem() -> Problem {
    let mut m = ModelBuilder::new();
    let block = m.block();
    Problem { m, block }
}

fn width(bits: u32) -> Width {
    Width::new(bits).unwrap()
}

impl Problem {
    fn variable(&mut self, bits: u32) -> Expr {
        self.m.variable(width(bits)).expr()
    }

    fn number(&mut self, like: Expr, value: u64) -> Expr {
        self.m.constant(self.m.width(like), value)
    }

    fn item(&mut self, like: Expr, low: u64, high: u64, weight: u64, per: Per) -> DistItem {
        let (low, high) = (self.number(like, low), self.number(like, high));
        DistItem {
            range: DistRange::Values { low, high },
            weight: self.m.constant(width(32), weight),
            per,
        }
    }

    fn default(&mut self, weight: u64) -> DistItem {
        DistItem {
            range: DistRange::Default,
            weight: self.m.constant(width(32), weight),
            per: Per::Range,
        }
    }

    fn dist(&mut self, guard: Option<Expr>, expr: Expr, items: &[DistItem]) {
        self.m.dist(self.block, guard, expr, items);
    }

    fn constraint(&mut self, expr: Expr) {
        self.m.constraint(self.block, expr);
    }

    fn check(self) {
        let model = self.m.finish().unwrap();
        let enabled = vec![true; model.blocks()];
        check(model, &enabled);
    }
}

/// The examples of 18.5.3: a value that is left out leaves the weights of the others,
/// and a range keeps its whole weight while any of its values is possible.
#[test]
fn an_item_keeps_its_weight_while_a_value_is_possible() {
    let mut p = problem();
    let x = p.variable(9);
    let items = [
        p.item(x, 100, 100, 1, Per::Value),
        p.item(x, 200, 200, 2, Per::Value),
        p.item(x, 300, 300, 5, Per::Value),
    ];
    p.dist(None, x, &items);
    let not_200 = p.number(x, 200);
    let differs = p.m.not_equal(x, not_200);
    p.constraint(differs);
    p.check();

    let mut p = problem();
    let x = p.variable(8);
    let items = [
        p.item(x, 100, 102, 1, Per::Value),
        p.item(x, 103, 103, 1, Per::Value),
    ];
    p.dist(None, x, &items);
    let bound = p.number(x, 101);
    let above = p.m.less(bound, x);
    p.constraint(above);
    p.check();
}

#[test]
fn weights_of_one_value_in_two_items_add_up() {
    let mut p = problem();
    let x = p.variable(8);
    let items = [
        p.item(x, 100, 101, 1, Per::Range),
        p.item(x, 101, 102, 1, Per::Range),
        p.item(x, 100, 100, 0, Per::Range),
    ];
    p.dist(None, x, &items);
    p.check();
}

#[test]
fn a_default_weighs_every_value_that_is_not_listed() {
    let mut p = problem();
    let x = p.variable(3);
    let items = [
        p.item(x, 1, 2, 3, Per::Range),
        p.item(x, 4, 4, 0, Per::Value),
        p.default(1),
    ];
    p.dist(None, x, &items);
    p.check();
}

/// The condition holds as often as with `inside`, and the weights apply only under it.
#[test]
fn weights_do_not_change_how_often_their_condition_holds() {
    let mut p = problem();
    let g = p.variable(1);
    let x = p.variable(2);
    let items = [
        p.item(x, 0, 0, 3, Per::Value),
        p.item(x, 1, 3, 1, Per::Value),
    ];
    p.dist(Some(g), x, &items);
    p.check();

    let mut p = problem();
    let g = p.variable(1);
    let x = p.variable(2);
    let items = [
        p.item(x, 0, 0, 1, Per::Value),
        p.item(x, 1, 1, 3, Per::Value),
    ];
    p.dist(Some(g), x, &items);
    p.check();
}

/// The number of values of the other variables does not matter.
#[test]
fn the_other_variables_are_uniform_for_each_value() {
    let mut p = problem();
    let x = p.variable(1);
    let y = p.variable(4);
    let items = [p.item(x, 0, 1, 1, Per::Value)];
    p.dist(None, x, &items);
    let zero = p.number(x, 0);
    let five = p.number(y, 5);
    let is_zero = p.m.equal(x, zero);
    let is_five = p.m.equal(y, five);
    let implies = p.m.implies(is_zero, is_five);
    p.constraint(implies);
    p.check();
}

/// Narrowing leaves `a` and `b` independent here, but the weights are on their sum.
#[test]
fn weights_on_an_expression_join_its_variables() {
    let mut p = problem();
    let a = p.variable(2);
    let b = p.variable(2);
    let wide = width(3);
    let (a3, b3) = (p.m.zero_extend(a, wide), p.m.zero_extend(b, wide));
    let sum = p.m.add(a3, b3);
    let items = [
        p.item(sum, 0, 0, 9, Per::Value),
        p.item(sum, 1, 7, 1, Per::Value),
    ];
    p.dist(None, sum, &items);
    p.check();
}

#[test]
fn independent_distributions_each_apply() {
    let mut p = problem();
    let x = p.variable(2);
    let y = p.variable(2);
    let items = [
        p.item(x, 0, 0, 3, Per::Value),
        p.item(x, 1, 2, 1, Per::Value),
    ];
    p.dist(None, x, &items);
    let items = [
        p.item(y, 1, 1, 1, Per::Value),
        p.item(y, 3, 3, 4, Per::Value),
    ];
    p.dist(None, y, &items);
    p.check();
}

#[test]
fn signed_bounds() {
    let mut p = problem();
    let x = p.variable(3);
    // -2 to 1, and 2 to 3.
    let items = [
        p.item(x, 6, 1, 1, Per::Value),
        p.item(x, 2, 3, 3, Per::Range),
    ];
    p.m.dist_signed(p.block, None, x, &items);
    p.check();
}

#[test]
fn a_disabled_block_has_no_weights() {
    let mut p = problem();
    let x = p.variable(2);
    let items = [
        p.item(x, 0, 0, 9, Per::Value),
        p.item(x, 1, 3, 1, Per::Value),
    ];
    p.dist(None, x, &items);
    let model = p.m.finish().unwrap();
    check(model, &[false]);
}

/// `x dist { [low:low + 1] := weight, 3 := 1 }` with `low` and `weight` given.
#[test]
fn weights_and_bounds_from_the_call() {
    let mut p = problem();
    let x = p.variable(2);
    let low = p.variable(2);
    let high = p.variable(2);
    let weight = p.variable(4);
    let first = DistItem {
        range: DistRange::Values { low, high },
        weight,
        per: Per::Value,
    };
    let last = p.item(x, 3, 3, 1, Per::Value);
    p.dist(None, x, &[first, last]);
    let mut solver = Solver::new(p.m.finish().unwrap());
    let mut generator = SplitMix64(4);
    let mut random = move || generator.next();
    let known = |low: u64, high: u64, weight: u64| {
        [
            Value::Random,
            Value::Known(low),
            Value::Known(high),
            Value::Known(weight),
        ]
    };
    let mut count = |values: &[Value]| {
        let request = Request {
            values,
            enabled: &[true],
        };
        let mut counts = [0u32; 4];
        for _ in 0..8000 {
            let solution = solver.solve(request, &mut random).unwrap().unwrap();
            counts[solution[0] as usize] += 1;
        }
        counts
    };
    // Weights 3 and 3 on 0 and 1, and 1 on 3.
    let counts = count(&known(0, 1, 3));
    assert_eq!(counts[2], 0);
    assert!((3200..3650).contains(&counts[0]), "{counts:?}");
    assert!((950..1350).contains(&counts[3]), "{counts:?}");
    // A weight of 0 leaves only the other item, as an empty range does.
    assert_eq!(count(&known(0, 1, 0)), [0, 0, 0, 8000]);
    assert_eq!(count(&known(2, 1, 9)), [0, 0, 0, 8000]);
}

/// The share of calls in which `event` holds, with all variables random.
fn share(solver: &mut Solver, variables: usize, event: impl Fn(&[u64]) -> bool) -> f64 {
    let mut generator = SplitMix64(6);
    let mut random = move || generator.next();
    let values = vec![Value::Random; variables];
    let enabled = vec![true; solver.model().blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut count = 0;
    for _ in 0..40_000 {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        assert!(!solution.approximate);
        count += u32::from(event(&solution));
    }
    f64::from(count) / 40_000.0
}

#[track_caller]
fn assert_close(found: f64, expected: f64) {
    assert!((found - expected).abs() < 0.015, "{found}, not {expected}");
}

/// Which of the two variables is ordered before the other.
#[derive(Clone, Copy)]
enum Order {
    None,
    FirstBefore,
    SecondBefore,
}

/// `x dist {0 := w, 1 := 1}` with 2-bit `w`: a random weight is as likely as without
/// the weights, unless an order says otherwise, and with `x` first it has none.
#[test]
fn a_random_weight_puts_no_order_on_the_variables() {
    for (order, w_is_0, x_is_0) in [
        (Order::None, 1.0 / 7.0, 23.0 / 42.0),
        (Order::FirstBefore, 0.25, 23.0 / 48.0),
        (Order::SecondBefore, 0.125, 0.5),
    ] {
        let mut p = problem();
        let w = p.m.variable(width(2));
        let x = p.m.variable(Width::BOOLEAN);
        let zero = p.number(x.expr(), 0);
        let first = DistItem {
            range: DistRange::Values {
                low: zero,
                high: zero,
            },
            weight: w.expr(),
            per: Per::Value,
        };
        let second = p.item(x.expr(), 1, 1, 1, Per::Value);
        p.dist(None, x.expr(), &[first, second]);
        match order {
            Order::None => {}
            Order::FirstBefore => p.m.solve_before(p.block, &[w], &[x]),
            Order::SecondBefore => p.m.solve_before(p.block, &[x], &[w]),
        }
        let mut solver = Solver::new(p.m.finish().unwrap());
        assert_close(share(&mut solver, 2, |v| v[0] == 0), w_is_0);
        assert_close(share(&mut solver, 2, |v| v[1] == 0), x_is_0);
    }
}

/// `if (g) x dist {0 := 1, 1 := 9}` with 2-bit `x`, with orders, and with
/// `g == (x < 2)`, which `x` alone fixes.
#[test]
fn a_condition_solved_later_leaves_membership_unless_the_value_fixes_it() {
    for (order, fixed, g_holds, one) in [
        (Order::None, false, 1.0 / 3.0, 0.9),
        (Order::FirstBefore, false, 0.25, 0.5),
        (Order::SecondBefore, false, 0.5, 0.9),
        (Order::FirstBefore, true, 0.5, 0.9),
    ] {
        let mut p = problem();
        let x = p.m.variable(width(2));
        let g = p.m.variable(Width::BOOLEAN);
        let items = [
            p.item(x.expr(), 0, 0, 1, Per::Value),
            p.item(x.expr(), 1, 1, 9, Per::Value),
        ];
        p.dist(Some(g.expr()), x.expr(), &items);
        if fixed {
            let two = p.number(x.expr(), 2);
            let below = p.m.less(x.expr(), two);
            let same = p.m.equal(g.expr(), below);
            p.constraint(same);
        }
        match order {
            Order::None => {}
            Order::FirstBefore => p.m.solve_before(p.block, &[x], &[g]),
            Order::SecondBefore => p.m.solve_before(p.block, &[g], &[x]),
        }
        let mut solver = Solver::new(p.m.finish().unwrap());
        assert_close(share(&mut solver, 2, |v| v[1] == 1), g_holds);
        // Among the calls with `g`, those with `x == 1`.
        let both = share(&mut solver, 2, |v| v[1] == 1 && v[0] == 1);
        assert_close(both / g_holds, one);
    }
}

/// A weight that cannot be evaluated makes the constraint invalid, also under a random
/// condition, unless a known condition removes it. An expression that is not random is
/// only tested for membership in the values of nonzero weight.
#[test]
fn weight_errors_and_fixed_expressions() {
    let mut p = problem();
    let x = p.variable(2);
    let weight = p.variable(4);
    let guard = p.variable(1);
    let first = DistItem {
        range: DistRange::Values {
            low: p.number(x, 0),
            high: p.number(x, 0),
        },
        weight,
        per: Per::Value,
    };
    let second = p.item(x, 1, 1, 0, Per::Value);
    p.dist(Some(guard), x, &[first, second]);
    let mut solver = Solver::new(p.m.finish().unwrap());
    let mut solved = |values: &[Value]| {
        let request = Request {
            values,
            enabled: &[true],
        };
        solver
            .solve(request, &mut || 0)
            .map(|solution| solution.is_some())
    };
    let random_guard = [Value::Random, Value::Error, Value::Random];
    assert!(matches!(
        solved(&random_guard),
        Err(SolveError::InvalidConstraint(_))
    ));
    assert_eq!(
        solved(&[Value::Random, Value::Error, Value::Known(0)]),
        Ok(true)
    );
    for (x, member) in [(0, true), (1, false), (2, false)] {
        let fixed = [Value::Known(x), Value::Known(3), Value::Known(1)];
        assert_eq!(solved(&fixed), Ok(member), "{x}");
    }
}

/// `x` is solved before `g`, which is 1 exactly if `a * a + x != 2`. For `x == 0` that
/// always holds, as no square is 2 modulo 4, so the weights should act; neither
/// narrowing nor the search can show it, and the call says so.
#[test]
fn an_undecided_condition_after_the_expression_is_approximate() {
    let mut p = problem();
    let x = p.m.variable(Width::BOOLEAN);
    let g = p.m.variable(Width::BOOLEAN);
    let a = p.variable(32);
    let square = p.m.multiply(a, a);
    let wide = p.m.zero_extend(x.expr(), width(32));
    let sum = p.m.add(square, wide);
    let two = p.number(sum, 2);
    let differs = p.m.not_equal(sum, two);
    let same = p.m.equal(g.expr(), differs);
    p.constraint(same);
    let items = [
        p.item(x.expr(), 0, 0, 1, Per::Value),
        p.item(x.expr(), 1, 1, 9, Per::Value),
    ];
    p.dist(Some(g.expr()), x.expr(), &items);
    p.m.solve_before(p.block, &[x], &[g]);
    let mut solver = Solver::new(p.m.finish().unwrap());
    let mut generator = SplitMix64(8);
    let mut random = move || generator.next();
    let request = Request {
        values: &[Value::Random; 3],
        enabled: &[true],
    };
    for _ in 0..20 {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        // With `x == 1` the condition is free, and nothing is approximate.
        assert_eq!(solution.approximate, solution[0] == 0);
    }
}

#[test]
fn weights_of_0_alone_leave_no_value() {
    let mut p = problem();
    let x = p.variable(2);
    let items = [p.item(x, 0, 3, 0, Per::Value)];
    p.dist(None, x, &items);
    let mut solver = Solver::new(p.m.finish().unwrap());
    let request = Request {
        values: &[Value::Random],
        enabled: &[true],
    };
    let result = solver.solve(request, &mut || 0);
    assert_eq!(result.map(|values| values.is_some()), Ok(false));
}

/// Two distributions on variables that constrain each other are taken one after the
/// other, which the call says.
#[test]
fn linked_distributions_are_legal_and_approximate() {
    let mut p = problem();
    let x = p.variable(2);
    let y = p.variable(2);
    let items = [
        p.item(x, 0, 0, 3, Per::Value),
        p.item(x, 1, 3, 1, Per::Value),
    ];
    p.dist(None, x, &items);
    let items = [
        p.item(y, 0, 0, 1, Per::Value),
        p.item(y, 1, 3, 1, Per::Value),
    ];
    p.dist(None, y, &items);
    let ordered = p.m.less_equal(x, y);
    p.constraint(ordered);
    let mut solver = Solver::new(p.m.finish().unwrap());
    let mut generator = SplitMix64(5);
    let mut random = move || generator.next();
    let request = Request {
        values: &[Value::Random; 2],
        enabled: &[true],
    };
    for _ in 0..100 {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        assert!(solution.approximate);
        let values = solution.to_vec();
        assert!(solver.model().accepts(&values));
    }
}

/// Every index below the sum is taken by the position whose share it is in.
#[test]
fn an_item_is_chosen_by_weight() {
    struct Fixed(u64);
    impl crate::random::Choose for Fixed {
        fn below(&mut self, count: u128) -> u64 {
            assert_eq!(count, 6);
            self.0
        }
    }
    let weights = [1u128, 2, 3];
    let taken: Vec<usize> = (0..6)
        .map(|index| crate::steps::pick(&mut Fixed(index), weights.into_iter()))
        .collect();
    assert_eq!(taken, [0, 1, 1, 2, 2, 2]);
}
