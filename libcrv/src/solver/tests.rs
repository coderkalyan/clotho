// SPDX-License-Identifier: MIT

//! [`Solver::solve`] against the enumeration of [`reference`](crate::reference), the
//! distribution of its results, and [`Uniform`].

use std::collections::BTreeMap;

use super::*;
use crate::model::{Model, ModelBuilder};
use crate::random::{Choose, Uniform};
use crate::reference::{Answer, Problem, SplitMix64, answer};
use crate::request::{Request, Value};
use crate::width::Width;

/// A random source with a fixed seed.
fn seeded(seed: u64) -> impl FnMut() -> u64 {
    let mut generator = SplitMix64(seed);
    move || generator.next()
}

/// The result of one call, with its own copy of the values.
fn solve(solver: &mut Solver, request: Request, seed: u64) -> Result<Option<Vec<u64>>, SolveError> {
    let mut random = seeded(seed);
    solver
        .solve(request, &mut random)
        .map(|values| values.map(<[u64]>::to_vec))
}

/// A call may end with [`SolveError::LimitReached`] instead of `None` if there is no
/// solution and narrowing does not prove it, but never if there is a solution: these
/// problems are small enough for plain draws to find one.
#[test]
fn random_problems_give_solutions_of_the_reference() {
    let mut unproven = 0;
    for number in 0..1000 {
        let problem = Problem::generate(number);
        let description = &problem.description;
        let expected = answer(&problem.model, problem.request());
        let mut solver = Solver::new(problem.model.clone());
        for seed in 0..3 {
            match (solve(&mut solver, problem.request(), seed), &expected) {
                (Err(SolveError::InvalidConstraint(found)), Answer::Invalid(id)) => {
                    assert_eq!(found, *id, "{description}");
                }
                (Ok(None), Answer::Solutions(solutions)) => {
                    assert!(solutions.is_empty(), "there are solutions\n{description}");
                }
                (Ok(Some(values)), Answer::Solutions(solutions)) => {
                    // The solutions have the known values, and 0 for those in error.
                    assert!(
                        solutions.contains(&values),
                        "{values:?} is no solution\n{description}"
                    );
                }
                (Err(SolveError::LimitReached), Answer::Solutions(solutions))
                    if solutions.is_empty() =>
                {
                    unproven += 1;
                }
                (result, _) => panic!("{result:?} where {expected:?}\n{description}"),
            }
        }
    }
    println!("{unproven} calls without a solution ended at the limit of work");
}

#[test]
fn the_same_seed_gives_the_same_values() {
    for number in 0..200 {
        let problem = Problem::generate(number);
        let mut solver = Solver::new(problem.model.clone());
        let first = solve(&mut solver, problem.request(), 7);
        // Other calls in between, with all variables random and all constraints off.
        let values = vec![Value::Random; problem.values.len()];
        let enabled = vec![false; problem.enabled.len()];
        let other = Request {
            values: &values,
            enabled: &enabled,
        };
        for seed in 0..3 {
            solve(&mut solver, other, seed).expect("nothing to violate");
        }
        let description = &problem.description;
        let again = solve(&mut solver, problem.request(), 7);
        assert_eq!(format!("{first:?}"), format!("{again:?}"), "{description}");
        let mut fresh = Solver::new(problem.model.clone());
        let again = solve(&mut fresh, problem.request(), 7);
        assert_eq!(format!("{first:?}"), format!("{again:?}"), "{description}");
    }
}

/// Draws from a model with every variable random, at least 100 times per solution, and
/// tests with Pearson's chi-square that the solutions are equally likely.
fn assert_uniform(model: Model, name: &str) {
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.constraints().count()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let Answer::Solutions(solutions) = answer(&model, request) else {
        panic!("{name}: no constraint is invalid");
    };
    let draws = 100 * solutions.len();
    let mut counts: BTreeMap<Vec<u64>, u32> = solutions
        .iter()
        .map(|solution| (solution.clone(), 0))
        .collect();
    let mut solver = Solver::new(model);
    let mut random = seeded(1);
    for _ in 0..draws {
        let drawn = solver.solve(request, &mut random).expect("a small problem");
        let drawn = drawn.expect("there are solutions");
        let count = counts.get_mut(drawn);
        *count.unwrap_or_else(|| panic!("{name}: {drawn:?} is no solution")) += 1;
    }
    let expected = draws as f64 / solutions.len() as f64;
    let statistic: f64 = counts
        .values()
        .map(|&count| (f64::from(count) - expected).powi(2) / expected)
        .sum();
    // The Wilson-Hilferty approximation of the value that a chi-square variable
    // exceeds with probability 1e-6, which is 4.753 standard deviations of a normal
    // one.
    let freedom = (solutions.len() - 1) as f64;
    let spread = 2.0 / (9.0 * freedom);
    let limit = freedom * (1.0 - spread + 4.753 * spread.sqrt()).powi(3);
    assert!(statistic < limit, "{name}: {statistic} exceeds {limit}");
}

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

#[test]
fn solutions_of_a_chain_are_equally_likely() {
    let mut m = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| m.variable(width(3)).expr());
    let first = m.less(a, b);
    let second = m.less(b, c);
    m.constraint(first);
    m.constraint(second);
    assert_uniform(m.finish().unwrap(), "a < b < c");
}

#[test]
fn solutions_of_an_equation_are_equally_likely() {
    let mut m = ModelBuilder::new();
    let [x, y, z] = [(); 3].map(|()| m.variable(width(3)).expr());
    let both = m.and(y, z);
    let equal = m.equal(x, both);
    m.constraint(equal);
    assert_uniform(m.finish().unwrap(), "x == y & z");
}

#[test]
fn solutions_of_two_groups_are_equally_likely() {
    let mut m = ModelBuilder::new();
    let [a, b, c, d] = [(); 4].map(|()| m.variable(width(2)).expr());
    let first = m.less(a, b);
    let second = m.not_equal(c, d);
    m.constraint(first);
    m.constraint(second);
    assert_uniform(m.finish().unwrap(), "a < b, c != d");
}

#[test]
fn solutions_with_sparse_values_are_equally_likely() {
    let mut m = ModelBuilder::new();
    let a = m
        .variable_in(width(4), &[1..=1, 3..=3, 9..=9, 12..=12])
        .expr();
    let b = m.variable(width(4)).expr();
    let below = m.less(b, a);
    m.constraint(below);
    assert_uniform(m.finish().unwrap(), "b < a, a sparse");
}

#[test]
fn solutions_of_an_implication_are_equally_likely() {
    let mut m = ModelBuilder::new();
    let kind = m.variable(width(2)).expr();
    let len = m.variable(width(3)).expr();
    let zero = m.constant(width(2), 0);
    let two = m.constant(width(3), 2);
    let is_zero = m.equal(kind, zero);
    let short = m.less(len, two);
    let constraint = m.implies(is_zero, short);
    m.constraint(constraint);
    assert_uniform(m.finish().unwrap(), "kind == 0 -> len < 2");
}

/// Gives the words of a script in order.
fn scripted(words: &[u64]) -> impl FnMut() -> u64 {
    let mut words = words.iter().copied();
    move || words.next().expect("no more words than scripted")
}

/// Draws below `count` from exactly these words.
fn below(count: u128, words: &[u64]) -> u64 {
    let mut used = 0;
    let mut script = scripted(words);
    let mut source = || {
        used += 1;
        script()
    };
    let value = Uniform::new(&mut source).below(count);
    assert_eq!(used, words.len(), "words used for count {count}");
    value
}

/// Multiply and reject: a word `x` gives the high 64 bits of `x * count`, and is
/// rejected if the low 64 bits are below `2^64 mod count`.
#[test]
fn uniform_values_are_exact() {
    assert_eq!(below(1, &[]), 0);
    assert_eq!(below(2, &[0]), 0);
    assert_eq!(below(2, &[u64::MAX]), 1);
    // 2^64 mod 3 is 1, so only the word 0 is rejected among these.
    assert_eq!(below(3, &[0, 0x5555_5555_5555_5556]), 1);
    assert_eq!(below(3, &[u64::MAX]), 2);
    // 2^64 mod (2^63 + 1) is 2^63 - 1: the low bits of 0 and 2 are below it.
    let large = (1 << 63) + 1;
    assert_eq!(below(large, &[0, 2, 3]), 1);
    assert_eq!(below(large, &[1]), 0);
    assert_eq!(below(large, &[u64::MAX]), 1 << 63);
    // 2^64 mod (2^64 - 1) is 1.
    assert_eq!(below(u128::from(u64::MAX), &[0, 1]), 0);
    assert_eq!(below(u128::from(u64::MAX), &[u64::MAX]), u64::MAX - 1);
    // All 2^64 values: the word itself.
    for word in [0, 1, 0x0123_4567_89ab_cdef, u64::MAX] {
        assert_eq!(below(1 << 64, &[word]), word);
    }
}

/// Each `x` has one `y` for which the product is right, if `x` is odd, so plain draws
/// hit a solution with probability 2^-65.
#[test]
fn problem_beyond_plain_draws_reaches_the_limit() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(64)).expr();
    let y = m.variable(width(64)).expr();
    let product = m.multiply(x, y);
    let target = m.constant(width(64), 1_073_741_789 * 1_073_741_827);
    let equal = m.equal(product, target);
    m.constraint(equal);
    let mut solver = Solver::new(m.finish().unwrap());
    let request = Request {
        values: &[Value::Random; 2],
        enabled: &[true],
    };
    let result = solve(&mut solver, request, 1);
    assert!(
        matches!(result, Err(SolveError::LimitReached)),
        "{result:?}"
    );
}
