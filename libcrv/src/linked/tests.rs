// SPDX-License-Identifier: MIT

//! Linked distributions: each value's frequency against the probability that its
//! distribution asks for.

use crate::model::{BlockId, DistItem, DistRange, Expr, ModelBuilder, Per};
use crate::reference::SplitMix64;
use crate::request::{Request, Value};
use crate::solver::Solver;
use crate::width::Width;

const CALLS: u32 = 40_000;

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
    fn variable(&mut self, bits: u32) -> Expr {
        self.m.variable(Width::new(bits).unwrap()).expr()
    }

    /// `expr dist { v := weights[v] }`.
    fn dist(&mut self, expr: Expr, weights: &[u64]) {
        let width = self.m.width(expr);
        let items: Vec<DistItem> = (0..)
            .zip(weights)
            .map(|(value, &weight)| {
                let value = self.m.constant(width, value);
                DistItem {
                    range: DistRange::Values {
                        low: value,
                        high: value,
                    },
                    weight: self.m.constant(Width::new(32).unwrap(), weight),
                    per: Per::Value,
                }
            })
            .collect();
        self.m.dist(self.block, None, expr, &items);
    }

    fn constraint(&mut self, expr: Expr) {
        self.m.constraint(self.block, expr);
    }
}

/// Solves many times. Returns how often each value of each variable came out, as a
/// share, and the share of calls marked approximate.
fn shares(p: Problem, variables: usize) -> (Vec<Vec<f64>>, f64) {
    let mut solver = Solver::new(p.m.finish().unwrap());
    let mut generator = SplitMix64(11);
    let mut random = move || generator.next();
    let values = vec![Value::Random; variables];
    let request = Request {
        values: &values,
        enabled: &[true],
    };
    let mut counts = vec![vec![0u32; 16]; variables];
    let mut approximate = 0;
    for _ in 0..CALLS {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        approximate += u32::from(solution.approximate);
        for (counts, &value) in counts.iter_mut().zip(solution.iter()) {
            counts[value as usize] += 1;
        }
        let values = solution.to_vec();
        assert!(solver.model().accepts(&values));
    }
    let share = |count: u32| f64::from(count) / f64::from(CALLS);
    let counts = counts.into_iter();
    (
        counts.map(|c| c.into_iter().map(share).collect()).collect(),
        share(approximate),
    )
}

/// Checks that each variable has the shares that its weights ask for.
#[track_caller]
fn assert_weights(found: &[Vec<f64>], weights: &[&[u64]]) {
    for (found, weights) in found.iter().zip(weights) {
        let total: u64 = weights.iter().sum();
        for (value, &weight) in weights.iter().enumerate() {
            let expected = weight as f64 / total as f64;
            let found = found[value];
            assert!(
                (found - expected).abs() < 0.015,
                "value {value}: {found}, not {expected}"
            );
        }
    }
}

/// Ruling Q5: with `x == y`, 3:1 on both is met by both, and 3:1 and 1:3 cannot be,
/// which marks the call where the first choice leaves out an item of the second.
#[test]
fn equal_variables() {
    for (other, met) in [([3, 1], true), ([1, 3], false)] {
        let mut p = problem();
        let (x, y) = (p.variable(1), p.variable(1));
        p.dist(x, &[3, 1]);
        p.dist(y, &other);
        let equal = p.m.equal(x, y);
        p.constraint(equal);
        let (found, approximate) = shares(p, 2);
        if met {
            assert_weights(&found, &[&[3, 1], &[3, 1]]);
            assert_eq!(approximate, 0.0);
        } else {
            assert_weights(&found, &[&[3, 1], &[3, 1]]);
            assert_eq!(approximate, 1.0);
        }
    }
}

#[test]
fn ordered_and_different_variables() {
    let mut p = problem();
    let (x, y) = (p.variable(2), p.variable(2));
    let (low, high): (&[u64], &[u64]) = (&[4, 3, 2, 1], &[1, 2, 3, 4]);
    p.dist(x, low);
    p.dist(y, high);
    let ordered = p.m.less_equal(x, y);
    p.constraint(ordered);
    let (found, approximate) = shares(p, 2);
    assert_weights(&found, &[low, high]);
    assert_eq!(approximate, 0.0);

    let mut p = problem();
    let (x, y) = (p.variable(2), p.variable(2));
    p.dist(x, &[5, 1, 1, 1]);
    p.dist(y, &[1, 1, 1, 5]);
    let different = p.m.not_equal(x, y);
    p.constraint(different);
    let (found, approximate) = shares(p, 2);
    assert_weights(&found, &[&[5, 1, 1, 1], &[1, 1, 1, 5]]);
    assert_eq!(approximate, 0.0);
}

/// Three distributions, on values that must all differ.
#[test]
fn three_distributions() {
    let mut p = problem();
    let variables = [(); 3].map(|()| p.variable(2));
    let weights: [&[u64]; 3] = [&[2, 1, 1, 1], &[1, 2, 1, 1], &[1, 1, 2, 1]];
    for (&variable, weights) in variables.iter().zip(weights) {
        p.dist(variable, weights);
    }
    let differ = p.m.unique(&variables);
    p.constraint(differ);
    let (found, approximate) = shares(p, 3);
    assert_weights(&found, &weights);
    assert_eq!(approximate, 0.0);
}

/// Every combination occurs although a third variable joins the two, and nothing is
/// marked.
#[test]
fn distributions_that_are_not_linked() {
    let mut p = problem();
    let [x, y, z] = [(); 3].map(|()| p.variable(2));
    p.dist(x, &[3, 1]);
    p.dist(y, &[1, 3]);
    for part in [x, y] {
        let below = p.m.less_equal(part, z);
        p.constraint(below);
    }
    let (found, approximate) = shares(p, 3);
    assert_weights(&found, &[&[3, 1], &[1, 3]]);
    assert_eq!(approximate, 0.0);
}

/// Too many combinations to fit: the call is marked only where an earlier choice has
/// left out an item of a later distribution.
#[test]
fn large_distributions_are_marked_only_when_something_is_left_out() {
    for (limit, expected) in [(511, false), (20, true)] {
        let mut p = problem();
        let (x, y) = (p.variable(8), p.variable(8));
        let ranges = |p: &mut Problem, expr: Expr| {
            let items: Vec<DistItem> = [(0, 9), (10, 255)]
                .into_iter()
                .map(|(low, high)| {
                    let width = Width::new(8).unwrap();
                    DistItem {
                        range: DistRange::Values {
                            low: p.m.constant(width, low),
                            high: p.m.constant(width, high),
                        },
                        weight: p.m.constant(width, 1),
                        per: Per::Range,
                    }
                })
                .collect();
            p.m.dist(p.block, None, expr, &items);
        };
        ranges(&mut p, x);
        ranges(&mut p, y);
        let wide = Width::new(9).unwrap();
        let (a, b) = (p.m.zero_extend(x, wide), p.m.zero_extend(y, wide));
        let sum = p.m.add(a, b);
        let limit = p.m.constant(wide, limit);
        let below = p.m.less(sum, limit);
        p.constraint(below);
        let mut solver = Solver::new(p.m.finish().unwrap());
        let mut generator = SplitMix64(12);
        let mut random = move || generator.next();
        let request = Request {
            values: &[Value::Random; 2],
            enabled: &[true],
        };
        let mut marked = 0;
        for _ in 0..200 {
            let solution = solver.solve(request, &mut random).unwrap().unwrap();
            marked += u32::from(solution.approximate);
        }
        assert_eq!(marked > 0, expected, "{marked}");
    }
}
