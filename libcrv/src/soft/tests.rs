// SPDX-License-Identifier: MIT

//! The examples of 18.5.13 and what follows from its rules.

use super::*;
use crate::budget::Budget;
use crate::model::{BlockId, DistItem, DistRange, ModelBuilder, Per, Variable};
use crate::reference::One;
use crate::reference::SplitMix64;
use crate::reference::settle;
use crate::settle::Open;
use crate::solver::SolveError;
use crate::width::Width;

struct Problem {
    m: ModelBuilder,
    block: BlockId,
}

fn problem() -> Problem {
    let mut m = ModelBuilder::new();
    let block = m.block();
    Problem { m, block }
}

impl Problem {
    fn variable(&mut self, bits: u32) -> Variable {
        self.m.variable(Width::new(bits).unwrap())
    }

    fn number(&mut self, like: Expr, value: u64) -> Expr {
        self.m.constant(self.m.width(like), value)
    }

    fn is(&mut self, variable: Variable, value: u64) -> Expr {
        let number = self.number(variable.expr(), value);
        self.m.equal(variable.expr(), number)
    }

    fn soft(&mut self, expr: Expr) {
        self.m.soft(self.block, None, expr);
    }

    fn single(&mut self, like: Expr, value: u64) -> DistItem {
        let value = self.number(like, value);
        DistItem {
            range: DistRange::Values {
                low: value,
                high: value,
            },
            weight: self.m.constant(Width::new(32).unwrap(), 1),
            per: Per::Value,
        }
    }

    fn solver(self) -> One {
        One::new(self.m.finish())
    }
}

/// The solutions that 400 calls give, with all variables random but those given.
fn solutions(solver: &mut One, known: &[Option<u64>]) -> Vec<Vec<u64>> {
    let values: Vec<Value> = known
        .iter()
        .map(|value| value.map_or(Value::Random, Value::Known))
        .collect();
    let enabled = vec![true; solver.model().blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut generator = SplitMix64(1);
    let mut random = move || generator.next();
    let mut found = Vec::new();
    for _ in 0..400 {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        assert!(!solution.approximate.any());
        found.push(solution.to_vec());
    }
    found.sort_unstable();
    found.dedup();
    found
}

/// `soft length inside {32, 1024}; soft mode -> length == 1024;` with `length` given.
#[test]
fn a_call_overrides_soft_defaults() {
    let mut p = problem();
    let mode = p.variable(1);
    let length = p.variable(11);
    let sizes = p.m.inside(length.expr(), &[32..=32, 1024..=1024]);
    p.soft(sizes);
    let full = p.is(length, 1024);
    let implies = p.m.implies(mode.expr(), full);
    p.soft(implies);
    let mut solver = p.solver();
    assert_eq!(solutions(&mut solver, &[None, Some(1512)]), [[0, 1512]]);
    assert_eq!(solutions(&mut solver, &[None, None]).len(), 3);
}

/// `soft x > 10; soft x < 100;` below `soft x inside {[5:9]}` of a derived class.
#[test]
fn a_later_soft_constraint_has_priority() {
    let mut p = problem();
    let x = p.variable(8);
    let ten = p.number(x.expr(), 10);
    let hundred = p.number(x.expr(), 100);
    let above = p.m.less(ten, x.expr());
    let below = p.m.less(x.expr(), hundred);
    let small = p.m.inside(x.expr(), &[5..=9, 0..=0]);
    for constraint in [above, below, small] {
        p.soft(constraint);
    }
    // The last one stays, and of the first two the one that agrees with it.
    let found = solutions(&mut p.solver(), &[None]);
    assert_eq!(found, [[0], [5], [6], [7], [8], [9]]);
}

/// Without contradiction, soft constraints are as hard ones, and alone they never
/// fail a call.
#[test]
fn soft_constraints_alone_never_fail() {
    let mut p = problem();
    let x = p.variable(3);
    let two = p.is(x, 2);
    let five = p.is(x, 5);
    p.soft(two);
    p.soft(five);
    let never = p.m.constant(Width::BOOLEAN, 0);
    p.soft(never);
    assert_eq!(solutions(&mut p.solver(), &[None]), [[5]]);
}

/// `disable soft x` discards the constraints of lower priority on `x`, so of the three
/// of 18.5.13.2 only `x inside {1, 2}` is left.
#[test]
fn disable_soft_discards_constraints_of_lower_priority() {
    let mut p = problem();
    let x = p.variable(8);
    let three = p.is(x, 3);
    p.soft(three);
    p.m.disable_soft(p.block, None, &[x]);
    let among = p.m.inside(x.expr(), std::slice::from_ref(&(1..=2)));
    p.soft(among);
    assert_eq!(solutions(&mut p.solver(), &[None]), [[1], [2]]);
}

/// The class `C` of 18.5.13.2: `p -> soft q` mentions `q` and not `p`.
#[test]
fn a_condition_is_not_mentioned() {
    for (disabled_p, disabled_q, expected) in [
        (false, false, 1),
        (true, false, 1),
        (false, true, 4),
        (true, true, 4),
    ] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let [p, q] = [(); 2].map(|()| m.variable(Width::BOOLEAN));
        m.soft(block, Some(p.expr()), q.expr());
        let not_p = m.logical_not(p.expr());
        let either = m.logical_or(not_p, q.expr());
        m.soft(block, None, either);
        if disabled_p {
            m.disable_soft(block, None, &[p]);
        }
        if disabled_q {
            m.disable_soft(block, None, &[q]);
        }
        let mut solver = One::new(m.finish());
        // Kept, they leave `p -> q`, three solutions; without `c_2`, `p -> q` still
        // holds by `c_1`.
        let found = solutions(&mut solver, &[None, None]);
        let count = if expected == 1 { 3 } else { 4 };
        assert_eq!(found.len(), count, "{disabled_p} {disabled_q}: {found:?}");
    }
}

/// `soft x == 5; soft x dist {5, 8}` gives 5; a `disable soft x` before the second
/// gives 5 and 8.
#[test]
fn a_soft_dist_is_kept_by_its_values() {
    for disable in [false, true] {
        let mut p = problem();
        let x = p.variable(8);
        let five = p.is(x, 5);
        p.soft(five);
        if disable {
            p.m.disable_soft(p.block, None, &[x]);
        }
        let items = [p.single(x.expr(), 5), p.single(x.expr(), 8)];
        p.m.soft_dist(p.block, None, x.expr(), &items);
        let found = solutions(&mut p.solver(), &[None]);
        let expected: &[u64] = if disable { &[5, 8] } else { &[5] };
        assert_eq!(found, expected.iter().map(|&v| vec![v]).collect::<Vec<_>>());
    }
}

/// Ruling Q7: `soft x == 1; soft x dist {0, 1}` keeps both, and `soft x == 1;
/// soft x dist {0}` drops the first.
#[test]
fn a_dist_of_higher_priority_overrides() {
    for (values, expected) in [(&[0, 1][..], 1), (&[0][..], 0)] {
        let mut p = problem();
        let x = p.variable(2);
        let one = p.is(x, 1);
        p.soft(one);
        let items: Vec<DistItem> = values.iter().map(|&v| p.single(x.expr(), v)).collect();
        p.m.soft_dist(p.block, None, x.expr(), &items);
        assert_eq!(solutions(&mut p.solver(), &[None]), [[expected]]);
    }
}

/// `if (g) disable soft x` with a random `g` makes the constraint `soft (g || x == 5)`:
/// 17 solutions. With `g` known it is a condition. A disabled block has neither.
#[test]
fn a_disable_soft_under_a_condition() {
    let mut p = problem();
    let g = p.variable(1);
    let x = p.variable(4);
    let five = p.is(x, 5);
    p.soft(five);
    let other = p.m.block();
    p.m.disable_soft(other, Some(g.expr()), &[x]);
    let mut solver = p.solver();
    let found = solutions(&mut solver, &[None, None]);
    assert_eq!(found.len(), 17, "{found:?}");
    assert_eq!(solutions(&mut solver, &[Some(0), None]), [[0, 5]]);
    assert_eq!(solutions(&mut solver, &[Some(1), None]).len(), 16);
    let request = Request {
        values: &[Value::Random; 2],
        enabled: &[true, false],
    };
    let solution = solver.solve(request, &mut || 0).unwrap().unwrap();
    assert_eq!(solution[1], 5);
    let request = Request {
        values: &[Value::Error, Value::Random],
        enabled: &[true, true],
    };
    let result = solver.solve(request, &mut || 0).map(|_| ());
    assert_eq!(
        result,
        Err(SolveError::InvalidDisable {
            part: 0,
            block: other
        })
    );
}

/// The weights of a soft `dist` apply only where its `disable soft` does not.
#[test]
fn a_disable_soft_under_a_condition_takes_the_weights() {
    let mut p = problem();
    let g = p.variable(1);
    let x = p.variable(2);
    let items = [p.single(x.expr(), 0), p.single(x.expr(), 1)];
    p.m.soft_dist(p.block, None, x.expr(), &items);
    p.m.disable_soft(p.block, Some(g.expr()), &[x]);
    let found = solutions(&mut p.solver(), &[None, None]);
    // Both values of the distribution without `g`, all four with it.
    assert_eq!(found, [[0, 0], [0, 1], [1, 0], [1, 1], [1, 2], [1, 3]]);
}

/// `disable soft x` counts a use of `x` in a weight; a discarded constraint is not
/// evaluated.
#[test]
fn what_a_disable_soft_discards() {
    let mut p = problem();
    let w = p.variable(2);
    let x = p.variable(2);
    let mut item = p.single(x.expr(), 0);
    item.weight = w.expr();
    p.m.soft_dist(p.block, None, x.expr(), &[item]);
    let zero = p.number(x.expr(), 0);
    let quotient = p.m.divide_unsigned(x.expr(), zero);
    let error = p.m.equal(quotient, x.expr());
    p.soft(error);
    p.m.disable_soft(p.block, None, &[w]);
    p.m.disable_soft(p.block, None, &[x]);
    assert_eq!(solutions(&mut p.solver(), &[Some(1), None]).len(), 4);
}

/// A constraint that can be neither kept nor refuted within the work is dropped, and
/// the call says so.
#[test]
fn an_undecided_soft_constraint_is_dropped() {
    let mut p = problem();
    let x = p.variable(32);
    let y = p.variable(32);
    let square = p.m.multiply(x.expr(), x.expr());
    let other = p.m.multiply(y.expr(), y.expr());
    let sum = p.m.add(square, other);
    // A sum of two squares is never 3 modulo 4, which nothing here can prove.
    let three = p.number(x.expr(), 3);
    let never = p.m.equal(sum, three);
    p.soft(never);
    let mut solver = p.solver();
    let request = Request {
        values: &[Value::Random; 2],
        enabled: &[true],
    };
    let mut generator = SplitMix64(1);
    let mut random = move || generator.next();
    let solution = solver.solve(request, &mut random).unwrap().unwrap();
    assert!(solution.approximate.any());
}

/// Testing in chunks keeps what testing one at a time keeps.
#[test]
fn chunks_keep_what_one_at_a_time_keeps() {
    let mut generator = SplitMix64(7);
    let width = Width::new(3).unwrap();
    for _ in 0..200 {
        let mut p = problem();
        let [a, b] = [(); 2].map(|()| p.m.variable(width).expr());
        for _ in 0..6 {
            let number = p.m.constant(width, generator.next() % 8);
            let variable = if generator.next().is_multiple_of(2) {
                a
            } else {
                b
            };
            let constraint = match generator.next() % 3 {
                0 => p.m.equal(variable, number),
                1 => p.m.less(variable, number),
                _ => p.m.less(a, b),
            };
            p.soft(constraint);
        }
        let model = p.m.finish();
        let request = Request {
            values: &[Value::Random; 2],
            enabled: &[true],
        };
        let Ok(Some((values, Open { soft, .. }))) = settle(&model, request) else {
            panic!("only soft constraints");
        };
        let mut one_at_a_time = Vec::new();
        let within: Vec<Expr> = (0..model.nodes().len())
            .map(|index| model.expression(index))
            .collect();
        let mut selection = Selection {
            model: &model,
            values: &values,
            within: &within,
            constraints: Vec::new(),
            kept: Vec::new(),
            approximate: false,
            budget: Budget::default(),
        };
        for &(id, expr) in soft.iter().rev() {
            if selection.test(&[expr]) == Some(true) {
                selection.constraints.push(expr);
                one_at_a_time.push((id, expr));
            }
        }
        // All values are random, so every expression of the model is too.
        let (mut together, approximate) = kept(&model, &values, &within, &[], &soft);
        together.sort_unstable_by_key(|(id, _)| id.index());
        one_at_a_time.sort_unstable_by_key(|(id, _)| id.index());
        assert!(!approximate);
        assert_eq!(together, one_at_a_time);
    }
}
