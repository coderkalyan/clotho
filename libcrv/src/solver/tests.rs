// SPDX-License-Identifier: MIT

//! [`Solver::solve`] against the enumeration of [`reference`](crate::reference), the
//! distribution of its results, and [`Uniform`].

use std::collections::BTreeMap;
use std::sync::atomic::{AtomicU32, Ordering::Relaxed};

use super::*;
use crate::budget::with_limits_divided;
use crate::model::{Expr, Model, ModelBuilder};
use crate::random::{Choose, Uniform};
use crate::reference::{Answer, One, Problem, SplitMix64, answer, for_seeds, require};
use crate::request::{Request, Value};
use crate::width::Width;

/// A random source with a fixed seed.
fn seeded(seed: u64) -> impl FnMut() -> u64 {
    let mut generator = SplitMix64(seed);
    move || generator.next()
}

/// The result of one call, with its own copy of the values.
fn solve(solver: &mut One, request: Request, seed: u64) -> Result<Option<Vec<u64>>, SolveError> {
    let mut random = seeded(seed);
    solver
        .solve(request, &mut random)
        .map(|values| values.map(|values| values.to_vec()))
}

/// A call may end with [`SolveError::LimitReached`] instead of `None` if there is no
/// solution and narrowing does not prove it, but never if there is a solution: these
/// problems are small enough for plain draws to find one.
#[test]
fn random_problems_give_solutions_of_the_reference() {
    let unproven = AtomicU32::new(0);
    for_seeds(0..1000, |number| {
        let problem = Problem::generate(number);
        let description = &problem.description;
        let expected = answer(&problem.model, problem.request());
        let mut solver = One::new(problem.model.clone());
        for seed in 0..3 {
            match (solve(&mut solver, problem.request(), seed), &expected) {
                (Err(SolveError::InvalidConstraint { part, constraint }), Answer::Invalid(id)) => {
                    assert_eq!((part, constraint), (0, *id), "{description}");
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
                    // Another seed would only spend the limit again.
                    unproven.fetch_add(1, Relaxed);
                    break;
                }
                (result, _) => panic!("{result:?} where {expected:?}\n{description}"),
            }
        }
    });
    let unproven = unproven.into_inner();
    println!("{unproven} problems without a solution ended at the limit of work");
}

#[test]
fn the_same_seed_gives_the_same_values() {
    for number in 0..200 {
        let problem = Problem::generate(number);
        let mut solver = One::new(problem.model.clone());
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
        let mut fresh = One::new(problem.model.clone());
        let again = solve(&mut fresh, problem.request(), 7);
        assert_eq!(format!("{first:?}"), format!("{again:?}"), "{description}");
    }
}

/// Draws from a model with every variable random, at least 100 times per solution, and
/// tests with Pearson's chi-square that the solutions are equally likely.
fn assert_uniform(model: Model, name: &str) {
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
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
    let mut solver = One::new(model);
    let mut random = seeded(1);
    for _ in 0..draws {
        let drawn = solver.solve(request, &mut random).expect("a small problem");
        let drawn = drawn.expect("there are solutions");
        let count = counts.get_mut(drawn.values);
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

/// Cases that values drawn one by one almost never satisfy: a product of two 32-bit
/// variables with a given value, and a sum of many values with a large total. Each call finds a solution within the limit of work.
#[test]
fn products_and_large_sums_are_solved() {
    let word = width(32);
    let mut products = Vec::new();
    for value in [100, 101] {
        let mut m = ModelBuilder::new();
        let [x, y] = [(); 2].map(|()| m.variable(word).expr());
        let times = m.multiply(x, y);
        let wanted = m.constant(word, value);
        let equal = m.equal(times, wanted);
        require(&mut m, equal);
        products.push(m.finish());
    }
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = (0..16).map(|_| m.variable(word).expr()).collect();
    let most = m.constant(word, 100_000);
    for &each in &x {
        let at_most = m.less_equal(each, most);
        require(&mut m, at_most);
    }
    let sum = m.sum(word, &x);
    let equal = m.equal(sum, most);
    require(&mut m, equal);
    let sums = m.finish();
    for model in products.into_iter().chain([sums]) {
        let values = vec![Value::Random; model.variables().len()];
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let mut solver = One::new(model);
        let mut random = seeded(1);
        for _ in 0..100 {
            let drawn = solver
                .solve(request, &mut random)
                .expect("within the limit");
            let drawn = drawn.expect("there are solutions").to_vec();
            assert!(solver.model().accepts(&drawn), "{drawn:?}");
        }
    }
}

/// `a` a power of two or 0, which values drawn one by one almost never are, and
/// `a <= b`: drawn by a split, also as the first step of `solve a before b`. So no
/// call is approximate, `a` has each of its 33 values equally often, and a solver
/// that has kept the split draws what a new one does.
#[test]
fn a_split_group_is_drawn_exactly_and_the_same_from_a_kept_split() {
    for ordered in [false, true] {
        let word = width(32);
        let mut m = ModelBuilder::new();
        let [a, b] = [(); 2].map(|()| m.variable(word));
        let one = m.constant(word, 1);
        let below = m.subtract(a.expr(), one);
        let and = m.and(a.expr(), below);
        let zero = m.constant(word, 0);
        let power = m.equal(and, zero);
        let block = m.block();
        m.constraint(block, power);
        let at_most = m.less_equal(a.expr(), b.expr());
        m.constraint(block, at_most);
        if ordered {
            m.solve_before(block, &[a], &[b]);
        }
        let model = m.finish();
        let request = Request {
            values: &[Value::Random; 2],
            enabled: &[true],
        };
        let mut kept = One::new(model.clone());
        let mut random = seeded(1);
        // The same words, for solvers that have kept nothing.
        let mut twin = seeded(1);
        let mut counts = BTreeMap::new();
        // Without the order, a value of `a` has as many solutions as there are values
        // of `b` from it on, so only the ordered draws are counted.
        let draws = if ordered { 1650 } else { 20 };
        let solve = |solver: &mut One, random: &mut _| {
            let drawn = solver.solve(request, random).expect("within the limit");
            let drawn = drawn.expect("there are solutions");
            assert!(!drawn.approximate.any());
            drawn.to_vec()
        };
        for call in 0..draws {
            let drawn = solve(&mut kept, &mut random);
            assert!(model.accepts(&drawn), "{drawn:?}");
            if call < 5 {
                assert_eq!(solve(&mut One::new(model.clone()), &mut twin), drawn);
            }
            *counts.entry(drawn[0]).or_insert(0u32) += 1;
        }
        if ordered {
            assert_eq!(counts.len(), 33);
            let expected = f64::from(draws) / 33.0;
            let statistic: f64 = counts
                .values()
                .map(|&count| (f64::from(count) - expected).powi(2) / expected)
                .sum();
            // Exceeded by a chi-square variable of 32 degrees of freedom once in 10^6.
            assert!(statistic < 90.0, "{statistic}");
        }
    }
}

/// Sorted arrays of 32-bit values: tries of values drawn one by one hit once in the
/// factorial of the length, but the chain is drawn in one.
#[test]
fn sorted_arrays_are_drawn_without_a_miss() {
    for length in [8, 16, 32] {
        for strict in [false, true] {
            let mut m = ModelBuilder::new();
            let x: Vec<Expr> = (0..length).map(|_| m.variable(width(32)).expr()).collect();
            for pair in x.windows(2) {
                let ordered = if strict {
                    m.less(pair[0], pair[1])
                } else {
                    m.less_equal(pair[0], pair[1])
                };
                require(&mut m, ordered);
            }
            let values = vec![Value::Random; length];
            let enabled = vec![true; length - 1];
            let request = Request {
                values: &values,
                enabled: &enabled,
            };
            let mut solver = One::new(m.finish());
            let mut random = seeded(1);
            let mut sum = 0.0;
            for _ in 0..200 {
                let drawn = solver
                    .solve(request, &mut random)
                    .expect("within the limit");
                let drawn = drawn.expect("there are solutions");
                assert!(!drawn.approximate.any());
                let drawn = drawn.to_vec();
                assert!(solver.model().accepts(&drawn), "{drawn:?}");
                sum += drawn[length / 2] as f64;
            }
            // The value in the middle of sorted uniform values is near the middle of
            // the range.
            let mean = sum / 200.0 / f64::from(u32::MAX);
            assert!((0.45..0.65).contains(&mean), "{length}: {mean}");
        }
    }
}

/// Planning proves that five 2-bit values cannot all differ. A call returns that
/// proof although another component, which was made first, reaches the limit of work.
#[test]
fn a_proof_from_planning_comes_before_drawing() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| {
        let factor = m.variable(width(32)).expr();
        m.zero_extend(factor, width(64))
    });
    let product = m.multiply(x, y);
    let target = m.constant(width(64), 1_073_741_789 * 1_073_741_827);
    let equal = m.equal(product, target);
    require(&mut m, equal);
    let few: Vec<_> = (0..5).map(|_| m.variable(width(2)).expr()).collect();
    let unique = m.unique(&few);
    require(&mut m, unique);
    let model = m.finish();
    let (values, enabled) = all_random(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let result = solve(&mut One::new(model), request, 1);
    assert_eq!(result, Ok(None));
}

#[test]
fn solutions_of_two_groups_are_equally_likely() {
    let mut m = ModelBuilder::new();
    let [a, b, c, d] = [(); 4].map(|()| m.variable(width(2)).expr());
    let first = m.less(a, b);
    let second = m.not_equal(c, d);
    require(&mut m, first);
    require(&mut m, second);
    assert_uniform(m.finish(), "a < b, c != d");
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
    require(&mut m, constraint);
    assert_uniform(m.finish(), "kind == 0 -> len < 2");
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

fn all_random(model: &Model) -> (Vec<Value>, Vec<bool>) {
    let values = vec![Value::Random; model.variables().len()];
    (values, vec![true; model.blocks()])
}

/// The results of 64 calls with every variable random.
fn draws_of(model: Model) -> Vec<Vec<u64>> {
    let (values, enabled) = all_random(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut random = seeded(2);
    (0..64)
        .map(|_| {
            let drawn = solver.solve(request, &mut random).expect("plain draws hit");
            drawn.expect("there are solutions").to_vec()
        })
        .collect()
}

/// A set of 2^64 values is counted and drawn from correctly (18.3).
#[test]
fn every_bit_of_a_wide_variable_varies() {
    let mut m = ModelBuilder::new();
    m.variable(width(64));
    let draws = draws_of(m.finish());
    let ones = draws.iter().fold(0, |ones, values| ones | values[0]);
    let always = draws
        .iter()
        .fold(u64::MAX, |always, values| always & values[0]);
    assert_eq!((ones, always), (u64::MAX, 0));
}

/// The combinations of two wide variables are more than a `u128` holds.
#[test]
fn wide_variables_can_differ() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(64)).expr());
    let differ = m.not_equal(x, y);
    require(&mut m, differ);
    for values in draws_of(m.finish()) {
        assert_ne!(values[0], values[1]);
    }
}

#[test]
fn wide_variables_can_be_ordered() {
    let mut m = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| m.variable(width(64)).expr());
    let first = m.less(a, b);
    let second = m.less(b, c);
    require(&mut m, first);
    require(&mut m, second);
    for values in draws_of(m.finish()) {
        assert!(values[0] < values[1] && values[1] < values[2], "{values:?}");
    }
}

/// Narrowing proves this one, so the answer is that there is no solution rather than
/// that the limit of work was reached.
#[test]
fn disjoint_values_cannot_be_equal() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let y = m.variable(width(8)).expr();
    let low = m.inside(x, std::slice::from_ref(&(0..=3)));
    let high = m.inside(y, std::slice::from_ref(&(8..=11)));
    let equal = m.equal(x, y);
    require(&mut m, low);
    require(&mut m, high);
    require(&mut m, equal);
    let model = m.finish();
    let (values, enabled) = all_random(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let result = solve(&mut One::new(model), request, 1);
    assert!(matches!(result, Ok(None)), "{result:?}");
}

/// Two long lists without a common value: the sets that narrowing works with can
/// overlap, and drawing finds that there is nothing to draw.
#[test]
fn long_lists_without_a_common_value_have_no_solution() {
    let mut m = ModelBuilder::new();
    let even: Vec<_> = (0..100).map(|n| 2 * n * 1000..=2 * n * 1000).collect();
    let odd: Vec<_> = (0..100)
        .map(|n| (2 * n + 1) * 1000..=(2 * n + 1) * 1000)
        .collect();
    let x = m.variable_in(width(32), &even).expr();
    let listed = m.inside(x, &odd);
    require(&mut m, listed);
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random],
        enabled: &[true],
    };
    assert_eq!(solve(&mut solver, request, 1), Ok(None));
}

/// Two values are drawn for `x + y == z` and the third is computed, so no try misses
/// at any width.
#[test]
fn an_equation_of_a_sum_never_misses() {
    for bits in [8, 32, 64] {
        let mut m = ModelBuilder::new();
        let [x, y, z] = [(); 3].map(|()| m.variable(width(bits)).expr());
        let sum = m.add(x, y);
        let equal = m.equal(sum, z);
        require(&mut m, equal);
        let mut solver = One::new(m.finish());
        let request = Request {
            values: &[Value::Random; 3],
            enabled: &[true],
        };
        let mut words = seeded(u64::from(bits));
        let mut used = 0;
        for _ in 0..100 {
            let mut random = || {
                used += 1;
                words()
            };
            let values = solver
                .solve(request, &mut random)
                .unwrap()
                .unwrap()
                .to_vec();
            assert!(solver.model().accepts(&values));
        }
        // Each of the two draws takes one word, or rarely more to stay exact.
        assert!(used < 210, "{used} words at {bits} bits");
    }
}

#[test]
fn more_distinct_values_than_there_are_have_no_solution() {
    let mut m = ModelBuilder::new();
    let x: Vec<_> = (0..5).map(|_| m.variable(width(2)).expr()).collect();
    let unique = m.unique(&x);
    require(&mut m, unique);
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random; 5],
        enabled: &[true],
    };
    assert_eq!(solve(&mut solver, request, 1), Ok(None));
}

/// Forty terms with a total of 1000 have more than 2^128 combinations, so that no
/// table is built for them. There are solutions, so `None` is wrong.
#[test]
fn a_sum_beyond_the_table_is_never_without_solution() {
    let mut m = ModelBuilder::new();
    let x: Vec<_> = (0..40).map(|_| m.variable(width(16)).expr()).collect();
    let wide: Vec<_> = x.iter().map(|&x| m.zero_extend(x, width(32))).collect();
    let sum = m.sum(width(32), &wide);
    let total = m.constant(width(32), 1000);
    let equal = m.equal(sum, total);
    require(&mut m, equal);
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random; 40],
        enabled: &[true],
    };
    for seed in 0..20 {
        match solve(&mut solver, request, seed) {
            Ok(Some(values)) => assert!(solver.model().accepts(&values)),
            // Without a table only one term is computed, and the others rarely add
            // up to at most the total.
            other => assert_eq!(other, Err(SolveError::LimitReached)),
        }
    }
}

/// Three 64-bit terms can wrap, so the total of 10 is modulo 2^64 and the values are
/// not bounded by it.
#[test]
fn a_wide_sum_that_wraps_takes_large_values() {
    let mut m = ModelBuilder::new();
    let x: Vec<_> = (0..3).map(|_| m.variable(width(64)).expr()).collect();
    let sum = m.sum(width(64), &x);
    let ten = m.constant(width(64), 10);
    let equal = m.equal(sum, ten);
    require(&mut m, equal);
    let draws = draws_of(m.finish());
    for values in &draws {
        let total = values.iter().fold(0u64, |total, &v| total.wrapping_add(v));
        assert_eq!(total, 10, "{values:?}");
    }
    assert!(draws.iter().flatten().any(|&value| value > 10));
}

#[test]
fn wide_variables_can_be_unique() {
    let mut m = ModelBuilder::new();
    let x: Vec<_> = (0..3).map(|_| m.variable(width(64)).expr()).collect();
    let unique = m.unique(&x);
    require(&mut m, unique);
    for values in draws_of(m.finish()) {
        let [a, b, c] = values[..] else {
            panic!("three values, not {values:?}");
        };
        assert!(a != b && a != c && b != c, "{values:?}");
    }
}

/// As many variables as there are values, so that each value comes once.
#[test]
fn sixteen_unique_nibbles_take_every_value() {
    let mut m = ModelBuilder::new();
    let x: Vec<_> = (0..16).map(|_| m.variable(width(4)).expr()).collect();
    let unique = m.unique(&x);
    require(&mut m, unique);
    for mut values in draws_of(m.finish()) {
        values.sort_unstable();
        assert_eq!(values, (0..16).collect::<Vec<_>>());
    }
}

/// A count above 2^64 takes two words, of which the first is the high one, and takes
/// others if they are not below it.
#[test]
fn wide_uniform_values_are_exact() {
    let count = 3 << 63;
    let wide = |words: &[u64]| {
        let mut source = scripted(words);
        Uniform::new(&mut source).below_wide(count)
    };
    assert_eq!(wide(&[0, 7]), 7);
    assert_eq!(wide(&[1 << 63, 5]), 1 << 64 | 5);
    assert_eq!(wide(&[1 << 63, u64::MAX, 0, 9]), 9);
    // The first pair is the count itself.
    assert_eq!(wide(&[1 << 63, 1 << 63, 0, 9]), 9);
    assert_eq!(wide(&[1 << 63, (1 << 63) - 1]), count - 1);
}

/// The only solutions are the two prime factors in either order, so plain draws hit
/// one with probability 2^-63. A solver that finds one is right too, but
/// there is one, so `None` is not.
#[test]
fn problem_beyond_plain_draws_reaches_the_limit() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| {
        let factor = m.variable(width(32)).expr();
        m.zero_extend(factor, width(64))
    });
    let product = m.multiply(x, y);
    let number = 1_073_741_789 * 1_073_741_827;
    let target = m.constant(width(64), number);
    let equal = m.equal(product, target);
    require(&mut m, equal);
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random; 2],
        enabled: &[true],
    };
    let result = solve(&mut solver, request, 1);
    match result {
        Err(SolveError::LimitReached) => {}
        Ok(Some(values)) => assert_eq!(values[0].wrapping_mul(values[1]), number),
        other => panic!("{other:?}"),
    }
}

/// Disabling a block drops all its constraints and no others, and an invalid one is
/// reported by its own number.
#[test]
fn blocks_switch_their_constraints_together() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(4)).expr();
    let limit = m.variable(width(4)).expr();
    let (low, high) = (m.block(), m.block());
    let (three, nine) = (m.constant(width(4), 3), m.constant(width(4), 9));
    let above = m.less(three, x);
    m.constraint(high, above);
    let below = m.less(x, limit);
    m.constraint(low, below);
    let small = m.less(x, nine);
    m.constraint(low, small);
    let mut solver = One::new(m.finish());
    let call = |solver: &mut One, limit: Value, enabled: [bool; 2]| {
        let request = Request {
            values: &[Value::Random, limit],
            enabled: &enabled,
        };
        solve(solver, request, 0).map(|values| values.map(|values| values[0]))
    };
    let five = Value::Known(5);
    assert_eq!(call(&mut solver, five, [true, true]), Ok(Some(4)));
    assert_eq!(call(&mut solver, Value::Known(2), [true, true]), Ok(None));
    assert!(
        call(&mut solver, Value::Known(2), [true, false])
            .unwrap()
            .unwrap()
            < 2
    );
    let invalid = call(&mut solver, Value::Error, [true, true]).unwrap_err();
    assert!(
        matches!(invalid, SolveError::InvalidConstraint { part: 0, constraint } if constraint.index() == 1)
    );
    assert!(
        call(&mut solver, Value::Error, [false, true])
            .unwrap()
            .unwrap()
            > 3
    );
}

/// A thousand groups that share nothing, each of which needs little work: together
/// they need more than one group may spend, and none gives up its exact tries.
#[test]
fn a_call_does_not_run_out_of_work_for_having_many_groups() {
    let mut builder = ModelBuilder::new();
    let block = builder.block();
    for _ in 0..1000 {
        let a = builder.variable(width(8)).expr();
        let b = builder.variable(width(8)).expr();
        let below = builder.less(a, b);
        builder.constraint(block, below);
    }
    let model = builder.finish();
    let (values, enabled) = all_random(&model);
    let mut solver = One::new(model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    with_limits_divided(200, || {
        let mut random = seeded(0);
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        assert!(!solution.approximate.any());
        assert!(solution.values.chunks(2).all(|pair| pair[0] < pair[1]));
    });
}

/// Sorted arrays of 64-bit values, of 16 strictly or weakly ordered words beside a
/// `unique` that shares one of them, and with one word equal to a variable declared
/// after them: each is drawn as a chain.
#[test]
fn chains_are_drawn_whole_beside_other_constraints() {
    for (bits, strict, unique, equal) in [
        (64, true, false, false),
        (64, false, false, false),
        (16, true, true, false),
        (16, false, false, true),
    ] {
        let mut m = ModelBuilder::new();
        let x: Vec<Expr> = (0..16).map(|_| m.variable(width(bits)).expr()).collect();
        let mut constraints = 0;
        for pair in x.windows(2) {
            let ordered = match strict {
                true => m.less(pair[0], pair[1]),
                false => m.less_equal(pair[0], pair[1]),
            };
            require(&mut m, ordered);
            constraints += 1;
        }
        let mut variables = 16;
        if unique {
            let [y, z] = [(); 2].map(|()| m.variable(width(bits)).expr());
            let distinct = m.unique(&[x[0], y, z]);
            require(&mut m, distinct);
            (variables, constraints) = (variables + 2, constraints + 1);
        }
        if equal {
            let y = m.variable(width(bits)).expr();
            let same = m.equal(x[8], y);
            require(&mut m, same);
            (variables, constraints) = (variables + 1, constraints + 1);
        }
        let values = vec![Value::Random; variables];
        let enabled = vec![true; constraints];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let mut solver = One::new(m.finish());
        let mut random = seeded(1);
        for _ in 0..20 {
            let drawn = solver.solve(request, &mut random);
            let drawn = drawn.expect("within the limit").expect("solutions");
            assert!(!drawn.approximate.any(), "{bits} {strict} {unique} {equal}");
            let drawn = drawn.to_vec();
            assert!(solver.model().accepts(&drawn), "{drawn:?}");
        }
    }
}
/// 0 shifted by anything is 0, which proves `(0 << s) != 0` without trying the values
/// of `s`.
#[test]
fn zero_shifted_is_zero() {
    let mut m = ModelBuilder::new();
    let s = m.variable(width(32)).expr();
    let zero = m.constant(width(32), 0);
    let shifted = m.shift_left(zero, s);
    let set = m.not_equal(shifted, zero);
    require(&mut m, set);
    let request = Request {
        values: &[Value::Random],
        enabled: &[true],
    };
    let mut solver = One::new(m.finish());
    let mut random = seeded(1);
    let found = solver.solve(request, &mut random);
    assert!(matches!(found, Ok(None)));
}

/// `a * b == b ^ 456 ^ 680` and `a * b == b & (b + b)` of 10 bits have no solution,
/// which narrowing and the search do not find within the limit but splitting does,
/// with `a` and `b` solved before a third variable: the ordering keeps the proof.
#[test]
fn an_ordering_keeps_a_proof_that_there_is_no_solution() {
    let mut m = ModelBuilder::new();
    let [a, b] = [(); 2].map(|()| m.variable(width(10)));
    let c = m.variable(width(2));
    let product = m.multiply(a.expr(), b.expr());
    let k = m.constant(width(10), 456);
    let flipped = m.xor(b.expr(), k);
    let l = m.constant(width(10), 680);
    let other = m.xor(flipped, l);
    let first = m.equal(product, other);
    require(&mut m, first);
    let twice = m.add(b.expr(), b.expr());
    let common = m.and(b.expr(), twice);
    let second = m.equal(product, common);
    require(&mut m, second);
    let wide = m.zero_extend(c.expr(), width(10));
    let below = m.less_equal(wide, a.expr());
    require(&mut m, below);
    let block = m.block();
    m.solve_before(block, &[a, b], &[c]);
    let model = m.finish();
    let (values, enabled) = all_random(&model);
    let mut solver = One::new(model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    assert_eq!(solve(&mut solver, request, 0), Ok(None));
}
