// SPDX-License-Identifier: MIT

//! [`Solver::solve`] against the enumeration of [`reference`](crate::reference), the
//! distribution of its results, and [`Uniform`].

use std::collections::BTreeMap;

use super::*;
use crate::budget::{SPLIT_LIMIT, with_limits_divided};
use crate::model::{Expr, Model, ModelBuilder};
use crate::plan::split::tests::values_below;
use crate::plan::tests::{Chains, draws_from_a_selector};
use crate::prepare::GroupPlan;
use crate::random::{Choose, Uniform};
use crate::reference::{Answer, One, Problem, SplitMix64, answer, require};
use crate::request::{Link, Part, Request, Value};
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
                    unproven += 1;
                    break;
                }
                (result, _) => panic!("{result:?} where {expected:?}\n{description}"),
            }
        }
    }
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
fn assert_uniform(model: Model, name: &str) -> f64 {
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
        let count = counts.get_mut(drawn);
        *count.unwrap_or_else(|| panic!("{name}: {drawn:?} is no solution")) += 1;
    }
    assert_even(&counts, draws, name)
}

/// Tests with Pearson's chi-square that the `draws` counted are spread evenly, and
/// returns the standard normal value that the statistic corresponds to.
fn assert_even(counts: &BTreeMap<Vec<u64>, u32>, draws: usize, name: &str) -> f64 {
    let expected = draws as f64 / counts.len() as f64;
    let statistic: f64 = counts
        .values()
        .map(|&count| (f64::from(count) - expected).powi(2) / expected)
        .sum();
    // The Wilson-Hilferty approximation of the value that a chi-square variable
    // exceeds with probability 1e-6, which is 4.753 standard deviations of a normal
    // one.
    let freedom = (counts.len() - 1) as f64;
    let spread = 2.0 / (9.0 * freedom);
    let limit = freedom * (1.0 - spread + 4.753 * spread.sqrt()).powi(3);
    assert!(statistic < limit, "{name}: {statistic} exceeds {limit}");
    ((statistic / freedom).cbrt() - (1.0 - spread)) / spread.sqrt()
}

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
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

/// `(x & (x - 1)) == 0`: `x` is a power of two or 0, which a value drawn from its
/// whole set almost never is.
fn power_of_two_or_zero(m: &mut ModelBuilder, x: Expr, bits: u32) -> Expr {
    let one = m.constant(width(bits), 1);
    let below = m.subtract(x, one);
    let and = m.and(x, below);
    let zero = m.constant(width(bits), 0);
    m.equal(and, zero)
}

/// `a` a power of two or 0 and `a <= b`, drawn by a split, which is made anew in
/// every call: what a solver has done before does not change what it draws.
#[test]
fn a_split_group_is_drawn_alike_by_a_used_solver_and_a_new_one() {
    let mut m = ModelBuilder::new();
    let [a, b] = [(); 2].map(|()| m.variable(width(32)).expr());
    let power = power_of_two_or_zero(&mut m, a, 32);
    require(&mut m, power);
    let at_most = m.less_equal(a, b);
    require(&mut m, at_most);
    let model = m.finish();
    let (values, enabled) = all_random(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut used = One::new(model.clone());
    let mut random = seeded(1);
    // The same words, for solvers that have done nothing.
    let mut twin = seeded(1);
    let solve = |solver: &mut One, random: &mut _| {
        let drawn = solver.solve(request, random).expect("within the limit");
        drawn.expect("there are solutions").to_vec()
    };
    for _ in 0..5 {
        let drawn = solve(&mut used, &mut random);
        assert!(model.accepts(&drawn), "{drawn:?}");
        assert_eq!(solve(&mut One::new(model.clone()), &mut twin), drawn);
    }
}

/// Calls a new solver of `model` with every variable random, 200 times for each of
/// three seeds. All but at most `gave_up` of the calls have to give a solution, the
/// others end at the limit of work. `class` of the solutions has to come out as often
/// as `solutions`, the number of solutions in each class, says.
fn assert_classes(
    name: &str,
    model: Model,
    gave_up: u32,
    class: impl Fn(&[u64]) -> usize,
    solutions: &[u64],
) {
    let (values, enabled) = all_random(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model.clone());
    let mut counts = vec![0u32; solutions.len()];
    let calls = 200;
    for seed in 0..3 {
        let mut random = seeded(seed);
        for _ in 0..calls {
            let drawn = match solver.solve(request, &mut random) {
                Ok(drawn) => drawn.expect("there are solutions"),
                Err(SolveError::LimitReached) => continue,
                Err(error) => panic!("{name}: {error}"),
            };
            assert!(model.accepts(drawn), "{name}: {drawn:?}");
            counts[class(drawn)] += 1;
        }
    }
    let drawn: u32 = counts.iter().sum();
    assert!(3 * calls - drawn <= gave_up, "{name}: {drawn} calls drew");
    let all: u64 = solutions.iter().sum();
    for (&count, &solutions) in counts.iter().zip(solutions) {
        let share = solutions as f64 / all as f64;
        let expected = f64::from(drawn) * share;
        // Five standard deviations.
        let allowed = 5.0 * (expected * (1.0 - share)).sqrt();
        assert!(
            (f64::from(count) - expected).abs() <= allowed,
            "{name}: {counts:?}"
        );
    }
}

/// `low <= x && x <= high` on 32 bits.
fn between(m: &mut ModelBuilder, x: Expr, low: u64, high: u64) -> Expr {
    let low = m.constant(width(32), low);
    let high = m.constant(width(32), high);
    let above = m.less_equal(low, x);
    let below = m.less_equal(x, high);
    m.logical_and(above, below)
}

/// Constraints on a single value or bit pattern among 2^32, in one of the ways that
/// testbenches write them: values drawn one by one almost never satisfy them.
#[test]
fn a_few_values_of_a_wide_variable_are_found() {
    let word = width(32);

    let mut m = ModelBuilder::new();
    let a = m.variable(word).expr();
    let [one, eight] = [1, 8].map(|value| m.constant(word, value));
    let is_one = m.equal(a, one);
    let is_eight = m.equal(a, eight);
    let either = m.logical_or(is_one, is_eight);
    require(&mut m, either);
    let class = |v: &[u64]| usize::from(v[0] == 8);
    assert_classes("a == 1 || a == 8", m.finish(), 0, class, &[1, 1]);

    let mut m = ModelBuilder::new();
    let a = m.variable(word).expr();
    let first = between(&mut m, a, 0x1000, 0x1fff);
    let second = between(&mut m, a, 0x8000_0000, 0x8000_00ff);
    let either = m.logical_or(first, second);
    require(&mut m, either);
    let class = |v: &[u64]| usize::from(v[0] >= 0x8000_0000);
    assert_classes("two address ranges", m.finish(), 0, class, &[0x1000, 0x100]);

    let mut m = ModelBuilder::new();
    let [a, b] = [(); 2].map(|()| m.variable(word).expr());
    let zero = m.constant(word, 0);
    let ten = m.constant(word, 10);
    let is_zero = m.equal(a, zero);
    let small = m.less(b, ten);
    let either = m.logical_or(is_zero, small);
    require(&mut m, either);
    // The ten small values of `b` with every `a`, and the other values of `b` with 0.
    let class = |v: &[u64]| usize::from(v[1] < 10);
    let solutions = [(1 << 32) - 10, 10 << 32];
    assert_classes("a == 0 || b < 10", m.finish(), 0, class, &solutions);

    // Splitting does not reach all 35,960 values with four ones within its share of
    // the work, so that a few calls end at the limit.
    for (name, ones, gave_up) in [("$onehot(a)", 1, 0), ("$countones(a) == 4", 4, 100)] {
        let mut m = ModelBuilder::new();
        let a = m.variable(word).expr();
        let count = m.count_ones(a, word);
        let wanted = m.constant(word, ones);
        let equal = m.equal(count, wanted);
        require(&mut m, equal);
        // By the number of ones in the low half.
        let choose = |n: u64, k: u64| (0..k).fold(1, |all, i| all * (n - i) / (i + 1));
        let solutions: Vec<u64> = (0..=ones)
            .map(|low| choose(16, low) * choose(16, ones - low))
            .collect();
        let class = |v: &[u64]| (v[0] & 0xffff).count_ones() as usize;
        assert_classes(name, m.finish(), gave_up, class, &solutions);
    }

    let mut m = ModelBuilder::new();
    let a = m.variable(word).expr();
    let power = power_of_two_or_zero(&mut m, a, 32);
    require(&mut m, power);
    // 0, and the powers by the byte that has the one.
    let class = |v: &[u64]| match v[0] {
        0 => 0,
        power => 1 + power.trailing_zeros() as usize / 8,
    };
    assert_classes("(a & (a - 1)) == 0", m.finish(), 0, class, &[1, 8, 8, 8, 8]);
}

/// `(v0 == 3 || v1 == 4) && (v1 == 3 || v2 == 4) && ...` over 8 variables of 4 bits.
#[test]
fn a_chain_of_alternatives_is_solved() {
    let mut m = ModelBuilder::new();
    let v: Vec<Expr> = (0..8).map(|_| m.variable(width(4)).expr()).collect();
    let [three, four] = [3, 4].map(|value| m.constant(width(4), value));
    for pair in v.windows(2) {
        let first = m.equal(pair[0], three);
        let second = m.equal(pair[1], four);
        let either = m.logical_or(first, second);
        require(&mut m, either);
    }
    // The number of ways to complete the chain from each value of one variable,
    // from the last variable back to the first.
    let mut ways = [1u64; 16];
    for _ in 0..7 {
        let all: u64 = ways.iter().sum();
        ways = std::array::from_fn(|value| if value == 3 { all } else { ways[4] });
    }
    let others = ways.iter().sum::<u64>() - ways[3];
    let class = |v: &[u64]| usize::from(v[0] == 3);
    assert_classes("alternatives", m.finish(), 0, class, &[others, ways[3]]);
}

/// A flag or a kind that says which of a few small ranges a wide variable is in.
#[test]
fn alternatives_of_an_if_else_are_weighted_by_their_values() {
    let word = width(32);
    for as_select in [false, true] {
        let mut m = ModelBuilder::new();
        let flag = m.variable(width(1)).expr();
        let a = m.variable(word).expr();
        let ten = m.constant(word, 10);
        let top = m.constant(word, 0xffff_fff0);
        let low = m.less(a, ten);
        let high = m.less(top, a);
        let either = if as_select {
            m.select(flag, low, high)
        } else {
            let first = m.logical_and(flag, low);
            let not = m.logical_not(flag);
            let second = m.logical_and(not, high);
            m.logical_or(first, second)
        };
        require(&mut m, either);
        // 15 values with the flag 0, 10 with 1.
        let class = |v: &[u64]| v[0] as usize;
        assert_classes("m ? a < 10 : a > ...", m.finish(), 0, class, &[15, 10]);
    }

    let mut m = ModelBuilder::new();
    let kind = m.variable(width(2)).expr();
    let a = m.variable(word).expr();
    let ranges = [(0, 9), (100, 199), (5000, 5000)];
    let mut any = m.constant(width(1), 0);
    for (number, (low, high)) in ranges.into_iter().enumerate() {
        let number = m.constant(width(2), number as u64);
        let is = m.equal(kind, number);
        let within = between(&mut m, a, low, high);
        let both = m.logical_and(is, within);
        any = m.logical_or(any, both);
    }
    require(&mut m, any);
    let class = |v: &[u64]| v[0] as usize;
    assert_classes("three kinds", m.finish(), 0, class, &[10, 100, 1]);
}

/// A product that splitting cannot narrow and whose trial never hits, so that it takes
/// all the work of splitting that it gets, and then three powers of two or 0, each a
/// group of its own in the same component, as `zero` connects them. A try of a power
/// almost never hits: each has to be split too.
#[test]
fn every_group_of_a_component_gets_its_share_of_splitting() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(33)).expr();
    let zero = m.variable(width(32)).expr();
    let none = m.constant(width(32), 0);
    let is_zero = m.equal(zero, none);
    require(&mut m, is_zero);
    let low = m.truncate(x, width(12));
    let low = m.zero_extend(low, width(14));
    let square = m.multiply(low, low);
    let wanted = m.constant(width(14), 2820);
    let offset = m.truncate(zero, width(14));
    let wanted = m.add(wanted, offset);
    let equal = m.equal(square, wanted);
    require(&mut m, equal);
    let twelve = m.constant(width(32), 12);
    let high = m.shift_right(x, twelve);
    let high = m.truncate(high, width(15));
    let listed: Vec<_> = (0..64).map(|n| 512 * n + 200..=512 * n + 224).collect();
    let within = m.inside(high, &listed);
    require(&mut m, within);
    for _ in 0..3 {
        let power = m.variable(width(32)).expr();
        let one = m.constant(width(32), 1);
        let below = m.subtract(power, one);
        let and = m.and(power, below);
        let equal = m.equal(and, zero);
        require(&mut m, equal);
    }
    let model = m.finish();
    let (values, enabled) = all_random(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model.clone());
    let mut random = seeded(1);
    for _ in 0..50 {
        let drawn = solver
            .solve(request, &mut random)
            .expect("within the limit");
        let drawn = drawn.expect("there are solutions");
        assert!(model.accepts(drawn), "{drawn:?}");
    }
}

/// `x` in one of 20 ranges of 10,750 values, written as a choice of comparisons. The
/// plan almost never hits, but once in its trial, which says far too little about its
/// hit rate to stop splitting early: every call is solved by the split.
#[test]
fn one_hit_in_the_trial_does_not_stop_splitting() {
    let mut ranges = SplitMix64(19);
    let mut m = ModelBuilder::new();
    let x = m.variable(width(32)).expr();
    let mut any = m.constant(width(1), 0);
    let part = (1 << 32) / 20;
    for at in 0..20 {
        let low = at * part + ranges.next() % (part - 10_750);
        let within = between(&mut m, x, low, low + 10_749);
        any = m.logical_or(any, within);
    }
    require(&mut m, any);
    let model = m.finish();
    let (values, enabled) = all_random(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model.clone());
    let mut random = seeded(1);
    for _ in 0..50 {
        let drawn = solver
            .solve(request, &mut random)
            .expect("within the limit");
        let drawn = drawn.expect("there are solutions");
        assert!(model.accepts(drawn), "{drawn:?}");
    }
}

/// `a > b && b > a` and `x * x == 7` on 32 bits have no solution, which neither
/// narrowing nor splitting proves: the call ends at the limit of work.
#[test]
fn problems_without_a_solution_give_none() {
    let word = width(32);
    let mut m = ModelBuilder::new();
    let [a, b] = [(); 2].map(|()| m.variable(word).expr());
    for (less, more) in [(a, b), (b, a)] {
        let ordered = m.less(less, more);
        require(&mut m, ordered);
    }
    let circle = m.finish();
    let mut m = ModelBuilder::new();
    let x = m.variable(word).expr();
    let square = m.multiply(x, x);
    let seven = m.constant(word, 7);
    let equal = m.equal(square, seven);
    require(&mut m, equal);
    for model in [circle, m.finish()] {
        let (values, enabled) = all_random(&model);
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let result = solve(&mut One::new(model), request, 1);
        assert!(
            matches!(result, Ok(None) | Err(SolveError::LimitReached)),
            "{result:?}"
        );
    }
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

/// Forty terms with a total of 1000 have more than 2^128 ways to be cut.
#[test]
fn a_sum_with_more_ways_than_a_number_holds_is_solved() {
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
        let values = solve(&mut solver, request, seed)
            .expect("cut")
            .expect("solutions");
        assert!(solver.model().accepts(&values));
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

/// Each `x` has one `y` for which the product is right, if `x` is odd, so plain draws
/// hit a solution with probability 2^-65. A solver that finds one is right too, but
/// there is one, so `None` is not.
#[test]
fn problem_beyond_plain_draws_reaches_the_limit() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(64)).expr();
    let y = m.variable(width(64)).expr();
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
/// they need more than one group may spend.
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
        assert!(solution.chunks(2).all(|pair| pair[0] < pair[1]));
    });
}

/// 3000 values below `y`: splitting takes much work, which leaves the draws what
/// they have without it, so that every call is solved.
#[test]
fn what_splitting_takes_is_not_taken_from_the_draws() {
    let model = values_below(3000);
    let (values, enabled) = all_random(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model.clone());
    let mut random = seeded(1);
    for _ in 0..20 {
        let drawn = solver
            .solve(request, &mut random)
            .expect("within the limit");
        let drawn = drawn.expect("there are solutions");
        assert!(model.accepts(drawn), "{drawn:?}");
    }
}

/// `x * x` with given low 14 bits, and the other bits of `x` in one of many ranges:
/// halving the set of `x` narrows the product no further, so that a split would cost
/// more for each solution than the plan does. No try of the trial hits, so that the
/// split is made with all it may take. Every call finds a solution.
#[test]
fn a_split_that_costs_more_than_the_plan_is_not_kept() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(33)).expr();
    let low = m.truncate(x, width(12));
    let low = m.zero_extend(low, width(14));
    let square = m.multiply(low, low);
    let wanted = m.constant(width(14), 2820);
    let equal = m.equal(square, wanted);
    require(&mut m, equal);
    let twelve = m.constant(width(32), 12);
    let high = m.shift_right(x, twelve);
    let high = m.truncate(high, width(15));
    let listed: Vec<_> = (0..64).map(|n| 512 * n + 200..=512 * n + 224).collect();
    let within = m.inside(high, &listed);
    require(&mut m, within);
    let model = m.finish();
    let (values, enabled) = all_random(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let component = &Layout::new(&model, request).components[0];
    let prepared = prepare(&model, request, component, &mut Scratch::default());
    let Prepared::Ready(ready) = prepared else {
        panic!("there are solutions");
    };
    assert!(matches!(ready.groups[..], [GroupPlan::Plain(_)]));
    // What narrowing took, far below what splitting takes.
    assert!(ready.work < SPLIT_LIMIT / 10, "{}", ready.work);
    let mut solver = One::new(model.clone());
    let mut random = seeded(1);
    for _ in 0..200 {
        let drawn = solver
            .solve(request, &mut random)
            .expect("within the limit");
        let drawn = drawn.expect("there are solutions");
        assert!(model.accepts(drawn), "{drawn:?}");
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
    let found = solver.solve(request, &mut seeded(1));
    assert!(matches!(found, Ok(None)));
}

/// Each value of `m` leads to a circle of comparisons, which only splitting the values
/// of `m` can tell, as the rules would not get to the end of a circle.
#[test]
fn circles_in_the_parts_of_a_split_leave_no_solution() {
    let mut m = ModelBuilder::new();
    let condition = m.variable(width(1)).expr();
    let [a, b, c, d] = [(); 4].map(|()| m.variable(width(32)).expr());
    let otherwise = m.logical_not(condition);
    for (guard, low, high) in [
        (condition, a, b),
        (condition, b, a),
        (otherwise, c, d),
        (otherwise, d, c),
    ] {
        let less = m.less(low, high);
        let under = m.implies(guard, less);
        require(&mut m, under);
    }
    let request = Request {
        values: &[Value::Random; 5],
        enabled: &[true; 4],
    };
    let mut solver = One::new(m.finish());
    let found = solver.solve(request, &mut seeded(1));
    assert!(matches!(found, Ok(None)), "{found:?}");
}

/// A further constraint on each element, from its index and its value.
type OnElement = fn(&mut ModelBuilder, Expr, Expr) -> Expr;

/// `foreach (a[i]) g -> (i > 0 -> a[i] > a[i-1])` over `n` elements of `bits` bits,
/// with `>=` if not `strict`, as the simulator describes it: a model of the class,
/// then one part of the body's model for each iteration, in which `a[i-1]` is linked
/// to the iteration before, and is an error in the first.
struct Sorted {
    solver: Solver,
    class: ModelId,
    body: ModelId,
    values: Vec<[Value; 4]>,
    links: Vec<[Link; 1]>,
}

impl Sorted {
    fn new(n: usize, bits: u32, strict: bool, signed: bool, extra: Option<OnElement>) -> Sorted {
        let mut solver = Solver::new();
        let class = solver.add(ModelBuilder::new().finish());
        let mut m = ModelBuilder::new();
        let guard = m.variable(width(1)).expr();
        let i = m.variable(width(32)).expr();
        let here = m.variable(width(bits)).expr();
        let before = m.variable(width(bits)).expr();
        let zero = m.constant(width(32), 0);
        let later = m.less_signed(zero, i);
        let order = match (strict, signed) {
            (true, false) => m.less(before, here),
            (false, false) => m.less_equal(before, here),
            (true, true) => m.less_signed(before, here),
            (false, true) => m.less_equal_signed(before, here),
        };
        let order = m.implies(later, order);
        let guarded = m.implies(guard, order);
        let block = m.block();
        m.constraint(block, guarded);
        if let Some(extra) = extra {
            let extra = extra(&mut m, i, here);
            m.constraint(block, extra);
        }
        let body = solver.add(m.finish());
        let values = (0..n).map(|k| {
            let before = if k == 0 { Value::Error } else { Value::Random };
            let k = Value::Known(k as u64);
            [Value::Known(1), k, Value::Random, before]
        });
        // Part 0 is the class, so iteration `k` is part `k + 1`.
        let links = (0..n).map(|part| {
            [Link {
                variable: 3,
                part,
                other: 2,
            }]
        });
        Sorted {
            solver,
            class,
            body,
            values: values.collect(),
            links: links.collect(),
        }
    }

    /// The elements of one call.
    fn solve(&mut self, random: &mut impl RandomSource) -> Result<Option<Vec<u64>>, SolveError> {
        let mut parts = vec![Part {
            model: self.class,
            values: &[],
            enabled: &[],
            links: &[],
        }];
        let iterations = self.values.iter().zip(&self.links).enumerate();
        parts.extend(iterations.map(|(k, (values, links))| Part {
            model: self.body,
            values,
            enabled: &[true],
            links: if k == 0 { &[] } else { links },
        }));
        let found = self.solver.solve(&parts, random)?;
        Ok(found.map(|values| values.chunks(4).map(|part| part[2]).collect()))
    }
}

/// Sorted arrays that arrive one element per part are solved, at any width and in
/// either order of the numbers, also where one element has a bound of its own.
#[test]
fn sorted_arrays_of_linked_parts_are_solved() {
    let mut random = seeded(1);
    let bounded: OnElement = |m, i, here| {
        let middle = m.constant(width(32), 8);
        let middle = m.equal(i, middle);
        let thousand = m.constant(width(32), 1000);
        let below = m.less(here, thousand);
        m.implies(middle, below)
    };
    for (n, bits, strict, signed, extra) in [
        (100, 8, true, false, None),
        (100, 16, false, true, None),
        (100, 32, true, false, None),
        (100, 32, true, true, None),
        (1000, 32, true, false, None),
        (16, 32, true, false, Some(bounded)),
        (100, 32, false, false, Some(bounded)),
    ] {
        let mut sorted = Sorted::new(n, bits, strict, signed, extra);
        let sign = if signed { 1u64 << (bits - 1) } else { 0 };
        for _ in 0..3 {
            let found = sorted.solve(&mut random).expect("within the limit");
            let found = found.expect("there are solutions");
            let ordered = found.windows(2).all(|two| {
                let (before, here) = (two[0] ^ sign, two[1] ^ sign);
                before < here || !strict && before == here
            });
            assert!(ordered, "{n} of {bits} bits: {found:?}");
            assert!(extra.is_none() || found[8] < 1000, "{found:?}");
        }
    }
}

/// 256 values of 8 bits can be in strict order in one way, and 257 in none.
#[test]
fn a_sorted_array_fills_its_width_or_has_no_solution() {
    let mut random = seeded(1);
    let all = Sorted::new(256, 8, true, false, None).solve(&mut random);
    assert_eq!(all, Ok(Some((0..256).collect())));
    let more = Sorted::new(257, 8, true, false, None).solve(&mut random);
    assert_eq!(more, Ok(None));
}

/// A guard that the call gives as false leaves the elements free.
#[test]
fn a_false_guard_makes_no_chain() {
    let mut random = seeded(1);
    let mut sorted = Sorted::new(16, 32, true, false, None);
    for values in &mut sorted.values {
        values[0] = Value::Known(0);
    }
    let found = sorted.solve(&mut random).expect("within the limit");
    let found = found.expect("there are solutions");
    assert!(!found.is_sorted(), "{found:?}");
}

/// Sorted arrays of 4 elements below 12, of which the third is not 5, all equally
/// likely.
#[test]
fn sorted_arrays_of_linked_parts_are_equally_likely() {
    let extra: OnElement = |m, i, here| {
        let two = m.constant(width(32), 2);
        let third = m.equal(i, two);
        let five = m.constant(width(8), 5);
        let other = m.not_equal(here, five);
        let other = m.implies(third, other);
        let twelve = m.constant(width(8), 12);
        let below = m.less(here, twelve);
        m.logical_and(below, other)
    };
    let mut counts = BTreeMap::new();
    for a in 0..12 {
        for b in a + 1..12 {
            for c in (b + 1..12).filter(|&c| c != 5) {
                for d in c + 1..12 {
                    counts.insert(vec![a, b, c, d], 0);
                }
            }
        }
    }
    let draws = 100 * counts.len();
    let mut random = seeded(1);
    let mut sorted = Sorted::new(4, 8, true, false, Some(extra));
    for _ in 0..draws {
        let found = sorted.solve(&mut random).expect("within the limit");
        let found = found.expect("there are solutions");
        *counts.get_mut(&found).expect("a solution") += 1;
    }
    assert_even(&counts, draws, "sorted arrays");
}

/// Chains of 32-bit variables beside equalities that compute a member, or bounds on
/// all from one variable, are solved: a member stays computed where drawing it in
/// order would seldom meet the equality, while the other members are drawn in order.
#[test]
fn chains_beside_computed_members_are_solved() {
    type Build = fn(&mut ModelBuilder, &[Expr]) -> Vec<Expr>;
    let cases: [(&[u32], Build); 3] = [
        (&[32, 32, 32, 4], |m, x| {
            let l = m.zero_extend(x[3], width(32));
            let sum = m.add(x[0], l);
            vec![
                m.less(x[0], x[1]),
                m.less_equal(x[1], x[2]),
                m.equal(x[1], sum),
            ]
        }),
        // 30 sorted elements, the last of which is the one before plus 4 bits.
        (
            &[
                32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 32,
                32, 32, 32, 32, 32, 32, 32, 32, 32, 4,
            ],
            |m, x| {
                let l = m.zero_extend(x[30], width(32));
                let sum = m.add(x[28], l);
                let mut all: Vec<Expr> = x[..30]
                    .windows(2)
                    .map(|two| m.less_equal(two[0], two[1]))
                    .collect();
                all.push(m.equal(x[29], sum));
                all
            },
        ),
        // `lo` and `hi`, then 30 sorted elements between them.
        (&[32; 32], |m, x| {
            let mut all = Vec::new();
            for &each in &x[2..] {
                all.push(m.less_equal(x[0], each));
                all.push(m.less_equal(each, x[1]));
            }
            all.extend(x[2..].windows(2).map(|two| m.less(two[0], two[1])));
            all
        }),
    ];
    for (number, (widths, constrain)) in cases.into_iter().enumerate() {
        let mut m = ModelBuilder::new();
        let x: Vec<Expr> = widths
            .iter()
            .map(|&bits| m.variable(width(bits)).expr())
            .collect();
        for constraint in constrain(&mut m, &x) {
            require(&mut m, constraint);
        }
        let model = m.finish();
        let (values, enabled) = all_random(&model);
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let mut solver = One::new(model);
        let mut random = seeded(1);
        for _ in 0..3 {
            let found = solver.solve(request, &mut random);
            assert!(matches!(found, Ok(Some(_))), "case {number}: {found:?}");
        }
    }
}

/// More sorted elements than a choice keeps in a list: 65 values below 66, which
/// leave out one of them, each equally often.
#[test]
fn many_sorted_elements_leave_out_each_value_equally_often() {
    let extra: OnElement = |m, _, here| {
        let top = m.constant(width(8), 66);
        m.less(here, top)
    };
    let mut counts: BTreeMap<Vec<u64>, u32> = (0..66).map(|left| (vec![left], 0)).collect();
    let draws = 100 * counts.len();
    let mut random = seeded(1);
    let mut sorted = Sorted::new(65, 8, true, false, Some(extra));
    for _ in 0..draws {
        let found = sorted.solve(&mut random).expect("within the limit");
        let found = found.expect("there are solutions");
        let left = (0..66).find(|value| !found.contains(value));
        let left = vec![left.expect("one value left out")];
        *counts.get_mut(&left).expect("a value") += 1;
    }
    assert_even(&counts, draws, "65 sorted elements");
}

/// 32 regions of 4 bytes each, sorted by their start, none over the next: the starts
/// are drawn in order and the ends computed from them.
#[test]
fn sorted_regions_of_one_size_are_solved() {
    let mut m = ModelBuilder::new();
    let regions: Vec<[Expr; 2]> = (0..32)
        .map(|_| [(); 2].map(|()| m.variable(width(32)).expr()))
        .collect();
    let size = m.constant(width(32), 4);
    for (number, &[start, end]) in regions.iter().enumerate() {
        let past = m.add(start, size);
        let constraint = m.equal(end, past);
        require(&mut m, constraint);
        if let Some(&[next, _]) = regions.get(number + 1) {
            let sorted = m.less(start, next);
            require(&mut m, sorted);
            let apart = m.less_equal(end, next);
            require(&mut m, apart);
        }
    }
    let model = m.finish();
    let (values, enabled) = all_random(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut random = seeded(1);
    for _ in 0..3 {
        let found = solver.solve(request, &mut random);
        assert!(matches!(found, Ok(Some(_))), "{found:?}");
    }
}

/// A 4 x 4 square of values from 1 to 4, rows and columns and, with `boxed`, boxes
/// all different, as the simulator describes a `foreach` over the pairs: a model of
/// the class with the elements, then one part per pair, whose model has a guard that
/// is true and the two elements, each linked to the class's. Every call is solved,
/// which plain draws almost never do.
#[test]
fn grids_of_linked_pairs_are_solved() {
    for boxed in [false, true] {
        let cell = |at: usize| (at / 4, at % 4, (at / 8, at % 4 / 2));
        let pairs: Vec<(usize, usize)> = (0..16)
            .flat_map(|first| (first + 1..16).map(move |next| (first, next)))
            .filter(|&(first, next)| {
                let (a, b) = (cell(first), cell(next));
                a.0 == b.0 || a.1 == b.1 || boxed && a.2 == b.2
            })
            .collect();
        let mut solver = Solver::new();
        let mut class = ModelBuilder::new();
        for _ in 0..16 {
            let element = class.variable(width(32)).expr();
            let listed = class.inside(element, std::slice::from_ref(&(1..=4)));
            let block = class.block();
            class.constraint(block, listed);
        }
        let class = solver.add(class.finish());
        let mut m = ModelBuilder::new();
        let guard = m.variable(width(1)).expr();
        let [a, b] = [(); 2].map(|()| m.variable(width(32)).expr());
        let apart = m.not_equal(a, b);
        let apart = m.implies(guard, apart);
        let block = m.block();
        m.constraint(block, apart);
        let pair = solver.add(m.finish());
        let links: Vec<[Link; 2]> = pairs
            .iter()
            .map(|&(first, next)| {
                [(1, first), (2, next)].map(|(variable, other)| Link {
                    variable,
                    part: 0,
                    other,
                })
            })
            .collect();
        let values = [Value::Random; 16];
        let enabled = [true; 16];
        let of_pair = [Value::Known(1), Value::Random, Value::Random];
        let mut parts = vec![Part {
            model: class,
            values: &values,
            enabled: &enabled,
            links: &[],
        }];
        parts.extend(links.iter().map(|links| Part {
            model: pair,
            values: &of_pair,
            enabled: &[true],
            links,
        }));
        let mut random = seeded(1);
        for _ in 0..50 {
            let found = solver.solve(&parts, &mut random).expect("within the limit");
            let found = found.expect("there are solutions");
            let square = &found[..16];
            assert!(square.iter().all(|value| (1..=4).contains(value)));
            for &(first, next) in &pairs {
                assert_ne!(square[first], square[next], "{square:?}");
            }
        }
    }
}

/// Products by an even factor, constant or state, at the widths that testbenches use.
/// `addr == index * factor; addr < 256` has 256 solutions, as with the shift that the
/// factor contains: the multiples of `2^k` below 256, each with `2^k` indices. Every
/// call is solved and they are equally likely.
#[test]
fn even_factors_are_solved_evenly_at_32_and_64_bits() {
    for bits in [32, 64] {
        let top = width(bits).max_value();
        for (factor, state) in [(4, false), (12, false), (top - 7, false), (40, true)] {
            let mut m = ModelBuilder::new();
            let [addr, index, scale] = [(); 3].map(|()| m.variable(width(bits)).expr());
            let by = if state {
                scale
            } else {
                m.constant(width(bits), factor)
            };
            let product = m.multiply(index, by);
            let equal = m.equal(addr, product);
            require(&mut m, equal);
            let bound = m.constant(width(bits), 256);
            let below = m.less(addr, bound);
            require(&mut m, below);
            let model = m.finish();
            let values = [Value::Random, Value::Random, Value::Known(factor)];
            let request = Request {
                values: &values,
                enabled: &[true, true],
            };
            let mut solver = One::new(model);
            let mut random = seeded(1);
            let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
            let draws = 100 * 256;
            for _ in 0..draws {
                let drawn = solver
                    .solve(request, &mut random)
                    .expect("within the limit");
                let drawn = drawn.expect("there are solutions");
                assert_eq!(drawn[0], drawn[1].wrapping_mul(factor) & top, "{drawn:?}");
                assert!(drawn[0] < 256, "{drawn:?}");
                *counts.entry(drawn[..2].to_vec()).or_default() += 1;
            }
            assert_eq!(counts.len(), 256, "{bits} bits by {factor}");
            assert_even(&counts, draws, &format!("{bits} bits by {factor}"));
        }
    }
}

/// Constraints with a product by an even number, over `v` or over `v` and `w`, at
/// `bits` bits. A constant that does not fit is the largest that does.
fn even_factor_form(form: usize, bits: u32) -> Model {
    let mut m = ModelBuilder::new();
    let word = width(bits);
    let v = m.variable(word).expr();
    let number = |m: &mut ModelBuilder, value: u64| m.constant(word, value.min(word.max_value()));
    let times = |m: &mut ModelBuilder, x: Expr, factor: u64| {
        let factor = number(m, factor);
        m.multiply(x, factor)
    };
    let is = |m: &mut ModelBuilder, x: Expr, value: u64| {
        let value = number(m, value);
        m.equal(x, value)
    };
    let below = |m: &mut ModelBuilder, x: Expr, value: u64| {
        let value = number(m, value);
        m.less(x, value)
    };
    let constraints = match form {
        0..=5 => {
            let product = times(&mut m, v, [2, 2, 2, 6, 3, 4][form]);
            vec![match form {
                0 => is(&mut m, product, 14),
                1 => below(&mut m, product, 14),
                2 => {
                    let one = number(&mut m, 1);
                    let sum = m.add(product, one);
                    is(&mut m, sum, 15)
                }
                3 => is(&mut m, product, 42),
                4 => {
                    let one = number(&mut m, 1);
                    let shifted = m.shift_left(product, one);
                    is(&mut m, shifted, 42)
                }
                _ => {
                    let max = word.max_value();
                    let range = 100.min(max)..=200.min(max);
                    m.inside(product, std::slice::from_ref(&range))
                }
            }]
        }
        _ => {
            let w = m.variable(word).expr();
            let product = times(&mut m, v, 12);
            vec![m.equal(w, product), below(&mut m, w, 1200)]
        }
    };
    for constraint in constraints {
        require(&mut m, constraint);
    }
    m.finish()
}

/// At every width: up to 6 bits each solution of the reference is as likely as each
/// other, and above that every call is solved.
#[test]
fn products_by_even_constants_are_solved_at_every_width() {
    for bits in 1..=64 {
        for form in 0..7 {
            let model = even_factor_form(form, bits);
            let values = vec![Value::Random; model.variables().len()];
            let enabled = vec![true; model.blocks()];
            let request = Request {
                values: &values,
                enabled: &enabled,
            };
            let name = format!("form {form} at {bits} bits");
            if bits <= 6 {
                let Answer::Solutions(solutions) = answer(&model, request) else {
                    panic!("{name}: no constraint is invalid");
                };
                if solutions.len() > 1 {
                    assert_uniform(model, &name);
                    continue;
                }
                let mut solver = One::new(model);
                let drawn = solver.solve(request, &mut seeded(1)).unwrap();
                assert_eq!(drawn, solutions.first().map(Vec::as_slice), "{name}");
                continue;
            }
            let mut solver = One::new(model);
            let mut random = seeded(1);
            let checked = even_factor_form(form, bits);
            for _ in 0..50 {
                let drawn = solver.solve(request, &mut random).expect(&name);
                let drawn = drawn.expect(&name);
                assert!(checked.accepts(drawn), "{name}: {drawn:?}");
            }
        }
    }
}

/// `v * (3 << 32) == 5 * (3 << 32); v < 2^40` at 64 bits has 256 solutions: only the
/// bits of `v` from 32 to 39 are free, and no other value of the lost ones is drawn.
#[test]
fn a_bound_of_the_operand_holds_for_the_drawn_bits() {
    let word = width(64);
    let mut m = ModelBuilder::new();
    let v = m.variable(word).expr();
    let factor = m.constant(word, 3 << 32);
    let product = m.multiply(v, factor);
    let value = m.constant(word, 15 << 32);
    let equal = m.equal(product, value);
    require(&mut m, equal);
    let top = m.constant(word, 1 << 40);
    let below = m.less(v, top);
    require(&mut m, below);
    let model = m.finish();
    let values = [Value::Random];
    let request = Request {
        values: &values,
        enabled: &[true, true],
    };
    let mut solver = One::new(model);
    let mut random = seeded(1);
    let draws = 100 * 256;
    let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
    for _ in 0..draws {
        let drawn = solver
            .solve(request, &mut random)
            .expect("within the limit");
        let drawn = drawn.expect("there are solutions");
        assert_eq!((drawn[0] & 0xffff_ffff, drawn[0] >> 40), (5, 0));
        *counts.entry(drawn.to_vec()).or_default() += 1;
    }
    assert_eq!(counts.len(), 256);
    assert_even(&counts, draws, "a bounded operand");
}

/// Every product leaves its factor 64 values apart, in one set of connected
/// variables. Narrowing may go on for the ranges that this adds, but not so long that
/// no work is left to draw with.
#[test]
fn many_sets_of_many_ranges_leave_work_for_the_draws() {
    let mut m = ModelBuilder::new();
    let mut x = Vec::new();
    let mut b = Vec::new();
    for _ in 0..400 {
        x.push(m.variable(width(32)).expr());
        b.push(m.variable(width(6)).expr());
    }
    for (&x, &b) in x.iter().zip(&b) {
        let factor = m.constant(width(32), 447036550);
        let product = m.multiply(x, factor);
        let extended = m.zero_extend(b, width(32));
        let equal = m.equal(product, extended);
        require(&mut m, equal);
    }
    let apart = m.constant(width(32), 12345);
    for two in x.windows(2) {
        let sum = m.add(two[0], two[1]);
        let differ = m.not_equal(sum, apart);
        require(&mut m, differ);
    }
    let mixed = m.xor(b[0], b[1]);
    let eight = m.constant(width(6), 8);
    let below = m.less(mixed, eight);
    require(&mut m, below);
    let model = m.finish();
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut random = seeded(1);
    for call in 0..10 {
        let drawn = solver
            .solve(request, &mut random)
            .expect("within the limit");
        assert!(drawn.is_some(), "call {call}");
    }
}

/// Bounds on a product at 32 bits, which leave the factor more values apart than a
/// set holds ranges: every call is solved, and the solutions are equally likely.
/// `v * 3 < 300` has 300 and `v * 12 < 192` has 192, four for each product.
/// `v * 12 + 5 < 197` has four more, those where the sum wraps to 1.
#[test]
fn bounded_products_are_solved_evenly_at_32_bits() {
    for (factor, added, below, solutions) in
        [(3, 0, 300, 300), (12, 0, 192, 192), (12, 5, 197, 196)]
    {
        let word = width(32);
        let mut m = ModelBuilder::new();
        let v = m.variable(word).expr();
        let factor_of = m.constant(word, factor);
        let product = m.multiply(v, factor_of);
        let added_to = m.constant(word, added);
        let sum = m.add(product, added_to);
        let bound = m.constant(word, below);
        let constraint = m.less(sum, bound);
        require(&mut m, constraint);
        let model = m.finish();
        let values = [Value::Random];
        let request = Request {
            values: &values,
            enabled: &[true],
        };
        let mut solver = One::new(model);
        let mut random = seeded(1);
        let draws = 100 * solutions;
        let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
        for _ in 0..draws {
            let drawn = solver
                .solve(request, &mut random)
                .expect("within the limit");
            let drawn = drawn.expect("there are solutions");
            let value = (drawn[0].wrapping_mul(factor) + added) & word.max_value();
            assert!(value < below, "{drawn:?}");
            *counts.entry(drawn.to_vec()).or_default() += 1;
        }
        let name = format!("v * {factor} + {added} < {below}");
        assert_eq!(counts.len(), solutions, "{name}");
        assert_even(&counts, draws, &name);
    }
}

/// Computing `v` from a drawn `v << 2` would save a few values of 2^43, and leave
/// `v` for splitting to halve last: it never gets to the value that the rest needs.
#[test]
fn a_drawn_value_that_saves_little_is_not_computed_from() {
    let mut m = ModelBuilder::new();
    let width = |bits| Width::new(bits).unwrap();
    let v = m.variable(width(44)).expr();
    let a = m.variable(width(20)).expr();
    let b = m.variable(width(16)).expr();
    let two = m.constant(width(44), 2);
    let shifted = m.shift_left(v, two);
    let same = m.equal(v, shifted);
    let most = m.constant(width(44), 9_675_435_011_857);
    let below = m.less_equal(v, most);
    let low_a = m.truncate(a, width(16));
    let sum = m.add(b, low_a);
    let factor = m.constant(width(16), 42_194);
    let product = m.multiply(sum, factor);
    let limit = m.constant(width(16), 15_029);
    let small = m.less(product, limit);
    let low_v = m.truncate(v, width(16));
    let bits = m.and(b, low_v);
    let total = m.add(product, bits);
    let limit = m.constant(width(16), 8_176);
    let smaller = m.less(total, limit);
    for constraint in [same, below, small, smaller] {
        require(&mut m, constraint);
    }
    let mut solver = One::new(m.finish());
    let values = [Value::Random; 3];
    let request = Request {
        values: &values,
        enabled: &[true; 4],
    };
    for seed in 0..30 {
        let solved = solve(&mut solver, request, seed);
        assert!(matches!(solved, Ok(Some(_))), "seed {seed}: {solved:?}");
    }
}

/// `a * b == 64` at 32 bits has `2^31` solutions for each number of trailing zeros
/// of `a` from 0 to 6, `b` having as many lost bits.
#[test]
fn the_factors_of_a_product_come_out_uniformly() {
    let mut m = ModelBuilder::new();
    let width = Width::new(32).unwrap();
    let [a, b] = [(); 2].map(|()| m.variable(width).expr());
    let product = m.multiply(a, b);
    let constant = m.constant(width, 64);
    let equal = m.equal(product, constant);
    require(&mut m, equal);
    let mut solver = One::new(m.finish());
    let values = [Value::Random; 2];
    let request = Request {
        values: &values,
        enabled: &[true],
    };
    let mut random = seeded(1);
    let mut zeros = BTreeMap::new();
    for _ in 0..7000 {
        let solved = solver.solve(request, &mut random);
        let values = solved.expect("no limit").expect("a solution");
        assert_eq!((values[0] as u32).wrapping_mul(values[1] as u32), 64);
        *zeros
            .entry(vec![values[0].trailing_zeros().into()])
            .or_default() += 1;
    }
    assert_eq!(zeros.len(), 7);
    assert_even(&zeros, 7000, "trailing zeros of a");
}
/// `v + u inside [1:3]; x inside [2:3]; y inside [0:1]; c || ((v + u + x / y) << 1) <
/// 9`: the shift has few values although nothing requires it to be defined, which it
/// is not for `y == 0`. Two of five solutions have that.
#[test]
fn an_undefined_node_with_few_values_is_not_drawn() {
    let mut m = ModelBuilder::new();
    let width = Width::new(8).unwrap();
    let [v, u, x, y] = [(); 4].map(|()| m.variable(width).expr());
    let c = m.variable(Width::BOOLEAN).expr();
    let sum = m.add(v, u);
    let quotient = m.divide_unsigned(x, y);
    let total = m.add(sum, quotient);
    let one = m.constant(width, 1);
    let shifted = m.shift_left(total, one);
    let nine = m.constant(width, 9);
    let small = m.less(shifted, nine);
    let either = m.logical_or(c, small);
    let mut constraints = vec![either];
    for (expr, range) in [(sum, 1..=3), (x, 2..=3), (y, 0..=1)] {
        constraints.push(m.inside(expr, std::slice::from_ref(&range)));
    }
    for constraint in constraints {
        require(&mut m, constraint);
    }
    let mut solver = One::new(m.finish());
    let values = [Value::Random; 5];
    let request = Request {
        values: &values,
        enabled: &[true; 4],
    };
    let mut random = seeded(1);
    let mut zero = 0;
    for _ in 0..4000 {
        let solved = solver.solve(request, &mut random);
        let values = solved.expect("no limit").expect("a solution");
        zero += u32::from(values[3] == 0);
    }
    assert!((1400..1800).contains(&zero), "{zero} of 4000 with y == 0");
}

/// `c || (v + u) * (x / y) < 9` with the same ranges: the product has few values and
/// is not required to be defined, so no factor of it is computed from it.
#[test]
fn an_undefined_product_is_not_factored() {
    let mut m = ModelBuilder::new();
    let width = Width::new(8).unwrap();
    let [v, u, x, y] = [(); 4].map(|()| m.variable(width).expr());
    let c = m.variable(Width::BOOLEAN).expr();
    let sum = m.add(v, u);
    let quotient = m.divide_unsigned(x, y);
    let product = m.multiply(sum, quotient);
    let nine = m.constant(width, 9);
    let small = m.less(product, nine);
    let either = m.logical_or(c, small);
    let mut constraints = vec![either];
    for (expr, range) in [(sum, 1..=3), (x, 2..=3), (y, 0..=1)] {
        constraints.push(m.inside(expr, std::slice::from_ref(&range)));
    }
    for constraint in constraints {
        require(&mut m, constraint);
    }
    let mut solver = One::new(m.finish());
    let values = [Value::Random; 5];
    let request = Request {
        values: &values,
        enabled: &[true; 4],
    };
    let mut random = seeded(1);
    let mut zero = 0;
    for _ in 0..4000 {
        let solved = solver.solve(request, &mut random);
        let values = solved.expect("no limit").expect("a solution");
        zero += u32::from(values[3] == 0);
    }
    // `y == 0` needs `c`: 3 * 256 * 2 solutions of them. With `y == 1`, as many have
    // `c`, and 5 * 256 more have a small product.
    let share = 1536.0 / (3072.0 + 5.0 * 256.0);
    let expected = 4000.0 * share;
    assert!(
        (f64::from(zero) - expected).abs() < 160.0,
        "{zero} of 4000 with y == 0, expected {expected}"
    );
}

/// Random chains whose plans draw from a selector, with parts that are not understood
/// under `!` and before an `else`, against the enumeration of their solutions.
#[test]
fn chains_of_conditions_are_drawn_evenly() {
    let (mut checked, mut largest) = (0, f64::MIN);
    for seed in 0..1000 {
        let model = Chains::model(seed);
        if !draws_from_a_selector(&model) {
            continue;
        }
        let (values, enabled) = all_random(&model);
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        // A division by the constant 0 can make a constraint invalid.
        let Answer::Solutions(solutions) = answer(&model, request) else {
            continue;
        };
        if !(2..=64).contains(&solutions.len()) {
            continue;
        }
        checked += 1;
        largest = assert_uniform(model, &format!("chain {seed}")).max(largest);
    }
    println!("{checked} chains, largest z {largest:.2}");
    assert!(checked > 100, "{checked}");
}

/// Where the chain of `opcodes` gets its values of `x` from.
#[derive(Clone, Copy, Debug, PartialEq)]
enum Opcodes {
    /// `if (op == 0) x == 0; else if (op == 1) x == 16; ...`
    Chain,
    /// `op == k -> x == 16 * k`, one constraint each.
    Implications,
    /// `if (op == 0) op < arms + 1; else if (op == k) x == k; ... else x inside
    /// {5, 6};` and `op == 0 -> x inside {5, 6};`
    Guarded,
    /// The same with `x inside {5, 6}` as the first arm.
    Listed,
    /// `op == k -> x inside [1000 * k : 1000 * k + 7]; op == 0 -> x < 4`
    Ranges,
    /// An arm `x < y`, one `op == 3 && mode`, and `y != z`.
    Mixed,
}

/// A chain of `arms` values of a 16-bit `op` that each say what `x` is.
fn opcodes(shape: Opcodes, arms: u64, bits: u32) -> Model {
    use Opcodes::*;
    let mut m = ModelBuilder::new();
    let op = m.variable(width(16)).expr();
    let x = m.variable(width(bits)).expr();
    let [y, z] = [(); 2].map(|()| m.variable(width(bits)).expr());
    let mode = m.variable(width(1)).expr();
    let guarded = matches!(shape, Guarded | Listed);
    let bound = m.constant(width(16), arms + u64::from(guarded));
    let below = m.less(op, bound);
    require(&mut m, below);
    let is: Vec<Expr> = (0..arms)
        .map(|k| {
            let k = m.constant(width(16), k);
            m.equal(op, k)
        })
        .collect();
    let (low, high) = (5, 6);
    let listed = m.inside(x, std::slice::from_ref(&(low..=high)));
    let values: Vec<Expr> = (0..arms)
        .map(|k| match shape {
            Chain | Implications | Mixed => {
                let value = m.constant(width(bits), 16 * k);
                m.equal(x, value)
            }
            Guarded | Listed => {
                let value = m.constant(width(bits), k);
                m.equal(x, value)
            }
            Ranges => m.inside(x, std::slice::from_ref(&(1000 * k..=1000 * k + 7))),
        })
        .collect();
    match shape {
        Implications | Ranges => {
            for (&is, &value) in is.iter().zip(&values) {
                let constraint = m.implies(is, value);
                require(&mut m, constraint);
            }
            if shape == Ranges {
                let four = m.constant(width(bits), 4);
                let small = m.less(x, four);
                let odd = m.constant(width(16), 1);
                let first = m.equal(op, odd);
                let constraint = m.implies(first, small);
                let low = m.constant(width(bits), 1000);
                let above = m.less_equal(low, x);
                let other = m.not(first);
                let constraint = m.logical_or(constraint, above);
                let constraint = m.logical_or(constraint, other);
                require(&mut m, constraint);
            }
        }
        _ => {
            let mut chain = match shape {
                Guarded | Listed => listed,
                _ => m.constant(Width::BOOLEAN, 1),
            };
            for k in (1..arms as usize).rev() {
                let (mut condition, mut then) = (is[k], values[k]);
                if shape == Mixed && k == 2 {
                    then = m.less(x, y);
                }
                if shape == Mixed && k == 3 {
                    condition = m.logical_and(condition, mode);
                }
                chain = m.select(condition, then, chain);
            }
            let first = match shape {
                Guarded => below,
                Listed => listed,
                _ => values[0],
            };
            chain = m.select(is[0], first, chain);
            require(&mut m, chain);
            if guarded {
                let constraint = m.implies(is[0], listed);
                require(&mut m, constraint);
            }
            if shape == Mixed {
                let differ = m.not_equal(y, z);
                require(&mut m, differ);
            }
        }
    }
    m.finish()
}

/// Instruction generators write what an operand may be for each opcode. Every call
/// finds a solution, at any number of opcodes (#1190).
#[test]
fn long_chains_over_an_opcode_are_solved() {
    use Opcodes::*;
    for (shape, bits) in [
        (Chain, 32),
        (Implications, 32),
        (Guarded, 16),
        (Listed, 32),
        (Ranges, 32),
        (Mixed, 32),
    ] {
        for arms in [100, 200, 500] {
            let model = opcodes(shape, arms, bits);
            let (values, enabled) = all_random(&model);
            let request = Request {
                values: &values,
                enabled: &enabled,
            };
            let mut solver = One::new(model.clone());
            let mut random = seeded(1);
            // With `op` from state, the chain is the arm of that opcode.
            let mut state = values.clone();
            state[0] = Value::Known(7);
            let request_of_state = Request {
                values: &state,
                enabled: &enabled,
            };
            let drawn = solver.solve(request_of_state, &mut random);
            let drawn = drawn
                .expect("within the limit")
                .expect("there are solutions");
            assert!(model.accepts(drawn), "{shape:?}, {arms}: {drawn:?}");
            for call in 0..200 {
                let drawn = solver.solve(request, &mut random);
                let drawn = drawn.unwrap_or_else(|error| {
                    panic!("{shape:?} with {arms} arms, call {call}: {error}")
                });
                let drawn = drawn.expect("there are solutions");
                assert!(model.accepts(drawn), "{shape:?}, {arms}: {drawn:?}");
            }
        }
    }
}
