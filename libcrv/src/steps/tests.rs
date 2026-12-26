// SPDX-License-Identifier: MIT

//! Solving in steps against enumeration: the exact distribution of one try of a
//! step, the search for completions, and the frequencies of whole calls.

use crate::reference::settle;
use crate::settle::Open;
use std::collections::BTreeMap;

use super::*;
use crate::budget::{Budget, DRAW_LIMIT, FINAL_LIMIT, with_limits_divided};
use crate::model::{DistItem, DistRange, ModelBuilder, Per, Variable};
use crate::plan::tests::{Decisions, check_tree, walk};
use crate::prepare::FirstStep;
use crate::random::Uniform;
use crate::reference::{Answer, One, Problem, SplitMix64, answer, group_solutions};
use crate::search::{Found, groups_of, search};
use crate::solver::SolveError;
use crate::width::Width;

fn narrow(model: &Model, request: Request) -> Option<Narrowed> {
    let Ok(Some((values, Open { constraints, .. }))) = settle(model, request) else {
        return None;
    };
    Narrowed::new(model, &values, &constraints, &mut Budget::default())
}

/// Checks every try of the step that solves `step` first: it takes each tuple that
/// some solution of the group has with the same probability, and nothing else. Then
/// checks the step after each such tuple, of one further variable.
fn check_step(
    model: &Model,
    narrowed: &Narrowed,
    group: &Group,
    step: &[Expr],
    description: &str,
) -> usize {
    let solutions = group_solutions(model, narrowed, group);
    let at = |variable| {
        let found = group.variables.iter().position(|&v| v == variable);
        found.expect("a variable of the group")
    };
    let mut completable: Vec<Vec<u64>> = solutions
        .iter()
        .map(|solution| step.iter().map(|&v| solution[at(v)]).collect())
        .collect();
    completable.sort_unstable();
    completable.dedup();

    let checks = step_group(model, narrowed, group, step.to_vec());
    let mut buffer = vec![None; model.nodes().len()];
    let Some(plan) = Plan::new(model, narrowed, &checks) else {
        assert!(completable.is_empty(), "{description}");
        return 0;
    };
    let Some(bound) = plan.bound().filter(|&bound| bound <= 10_000) else {
        return 0;
    };
    let rest: Vec<Expr> = (group.variables.iter())
        .copied()
        .filter(|v| !step.contains(v))
        .collect();
    let mut solution = vec![0; model.variables().len()];
    let mut taken = BTreeMap::new();
    let tree = walk(|decisions: &mut Decisions| {
        let mut drawing = Drawing {
            model,
            heights: &[],
            inexact: Approximation::default(),
            choose: decisions,
            work: Budget::default(),
            buffer: &mut buffer,
            solution: &mut solution,
            gave_up: None,
        };
        let next = drawing.candidate(narrowed, &plan, &rest, true)?;
        let tuple: Vec<u64> = plan.values(drawing.buffer).collect();
        taken.insert(tuple.clone(), next);
        Some(tuple)
    });
    let Some(tree) = tree else {
        return 0;
    };
    // `candidate` keeps a tuple whose search gave up, so with no limit on the search
    // every tuple that is taken is completable.
    if let Err(problem) = check_tree(&tree, &completable, bound) {
        panic!("{problem}\nstep {step:?} of {group:?}\n{description}");
    }
    let mut checked = 1;
    if rest.len() >= 2 {
        for (tuple, next) in taken {
            for later in groups_of(model, &next, &rest) {
                let fixed = |v: Expr| {
                    let at = step.iter().position(|&s| s == v);
                    at.map(|at| tuple[at])
                };
                assert!(later.variables.iter().all(|&v| fixed(v).is_none()));
                checked += check_step(model, &next, &later, &later.variables[..1], description);
            }
        }
    }
    checked
}

#[test]
fn every_completable_tuple_of_a_step_is_equally_likely() {
    let mut checked = 0;
    for seed in 0..600 {
        let problem = Problem::generate(seed);
        let Some(narrowed) = narrow(&problem.model, problem.request()) else {
            continue;
        };
        for group in narrowed.groups(&problem.model) {
            if group.variables.len() < 2 {
                continue;
            }
            let mut random = SplitMix64(seed);
            let mut step: Vec<Expr> = (group.variables.iter())
                .copied()
                .filter(|_| random.next().is_multiple_of(2))
                .collect();
            if step.is_empty() || step.len() == group.variables.len() {
                step = vec![group.variables[0]];
            }
            checked += check_step(
                &problem.model,
                &narrowed,
                &group,
                &step,
                &problem.description,
            );
        }
    }
    println!("{checked} steps checked");
    assert!(checked > 100);
}

#[test]
fn the_search_for_a_completion_is_exact() {
    let (mut yes, mut no) = (0, 0);
    for seed in 0..600 {
        let problem = Problem::generate(seed);
        let model = &problem.model;
        let Some(narrowed) = narrow(model, problem.request()) else {
            continue;
        };
        for group in narrowed.groups(model) {
            let solutions = group_solutions(model, &narrowed, &group);
            let variable = group.variables[0];
            let set = narrowed.domain(variable).values.clone();
            for index in 0..set.count().min(16) as u64 {
                let value = set.nth(index);
                let mut next = narrowed.clone();
                let only = Domain::only(model.width(variable), Some(value));
                let found = next
                    .require(model, variable, &only, &mut Budget::default())
                    .map_or(Some(false), |()| {
                        match search(model, &next, &group.variables, &mut Budget::default()) {
                            Found::Solution(_) => Some(true),
                            Found::None => Some(false),
                            Found::Unknown => None,
                        }
                    });
                let expected = solutions.iter().any(|solution| solution[0] == value);
                assert_eq!(found, Some(expected), "{value}\n{}", problem.description);
                if expected {
                    yes += 1;
                } else {
                    no += 1;
                }
            }
        }
    }
    assert!(yes > 100 && no > 0, "{yes} {no}");
}

/// The probability of each solution with the steps of `heights`: in each step, the
/// tuples that the solutions left have are equally likely.
pub(crate) fn expected(
    solutions: &[Vec<u64>],
    heights: &[usize],
    below: usize,
) -> BTreeMap<Vec<u64>, f64> {
    let mut all = BTreeMap::new();
    if below == 0 {
        for solution in solutions {
            all.insert(solution.clone(), 1.0 / solutions.len() as f64);
        }
        return all;
    }
    let mut tuples: BTreeMap<Vec<u64>, Vec<Vec<u64>>> = BTreeMap::new();
    for solution in solutions {
        let tuple = (solution.iter().zip(heights))
            .filter(|&(_, &height)| height + 1 == below || (below == 1 && height == 0))
            .map(|(&value, _)| value)
            .collect();
        tuples.entry(tuple).or_default().push(solution.clone());
    }
    let count = tuples.len() as f64;
    for left in tuples.into_values() {
        for (solution, probability) in expected(&left, heights, below - 1) {
            all.insert(solution, probability / count);
        }
    }
    all
}

/// Whether `solve` gives each solution of `request` as often as the steps of
/// `heights`, one per variable, say, and says that the values are exact.
fn check_frequencies(model: Model, request: Request, heights: &[usize]) {
    const CALLS: u32 = 40_000;
    let Answer::Solutions(solutions) = answer(&model, request) else {
        panic!("a valid problem");
    };
    let top = heights.iter().max().expect("variables") + 1;
    let expected = expected(&solutions, heights, top);
    let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
    let mut solver = One::new(model);
    let mut generator = SplitMix64(1);
    let mut random = move || generator.next();
    for _ in 0..CALLS {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        assert!(!solution.approximate.any());
        *counts.entry(solution.to_vec()).or_default() += 1;
    }
    assert!(counts.keys().all(|values| expected.contains_key(values)));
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

fn width(bits: u32) -> Width {
    Width::new(bits).unwrap()
}

/// A request in which every variable is random and every block enabled.
fn call(model: &Model) -> (Vec<Value>, Vec<bool>) {
    let values = vec![Value::Random; model.variables().len()];
    (values, vec![true; model.blocks()])
}

fn check_all_random(model: Model, heights: &[usize]) {
    let (values, enabled) = call(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    check_frequencies(model, request, heights);
}

/// `s -> d == 0` with `s` before `d` (Table 18-2), with a narrow `d`.
fn implication() -> (ModelBuilder, [Variable; 2]) {
    let mut m = ModelBuilder::new();
    let s = m.variable(Width::BOOLEAN);
    let d = m.variable(width(3));
    let zero = m.constant(width(3), 0);
    let is_zero = m.equal(d.expr(), zero);
    let implies = m.implies(s.expr(), is_zero);
    let block = m.block();
    m.constraint(block, implies);
    (m, [s, d])
}

#[test]
fn the_first_variable_is_uniform_over_its_values() {
    let (mut m, [s, d]) = implication();
    let block = m.block();
    m.solve_before(block, &[s], &[d]);
    check_all_random(m.finish(), &[1, 0]);
}

#[test]
fn a_disabled_ordering_changes_nothing() {
    let (mut m, [s, d]) = implication();
    let block = m.block();
    m.solve_before(block, &[s], &[d]);
    let model = m.finish();
    let values = [Value::Random; 2];
    let request = Request {
        values: &values,
        enabled: &[true, false],
    };
    check_frequencies(model, request, &[0, 0]);
}

/// `a <= b <= c` with `a` before `b` before `c`, and `d` before `c`, which is solved
/// with `b`, as late as it can be.
fn chain() -> (Model, [Variable; 4]) {
    let mut m = ModelBuilder::new();
    let v = [(); 4].map(|()| m.variable(width(2)));
    let [a, b, c, d] = v;
    let block = m.block();
    for (low, high) in [(a, b), (b, c), (d, c)] {
        let ordered = m.less_equal(low.expr(), high.expr());
        m.constraint(block, ordered);
    }
    m.solve_before(block, &[a], &[b]);
    m.solve_before(block, &[b, d], &[c]);
    (m.finish(), v)
}

#[test]
fn a_partial_order_solves_each_variable_as_late_as_it_can() {
    check_all_random(chain().0, &[2, 1, 0, 1]);
}

/// With `b` given, `a` is not ordered before `c`, and only `d` before `c` is left.
#[test]
fn a_variable_that_is_not_random_passes_no_order_on() {
    let model = chain().0;
    let values = [Value::Random, Value::Known(2), Value::Random, Value::Random];
    let request = Request {
        values: &values,
        enabled: &[true],
    };
    check_frequencies(model, request, &[0, 0, 0, 1]);
}

/// `a -> b; b -> c` with `a` before `b` before `c`, the orderings in a block each.
/// The probabilities of `a` and `b` for the orderings and variables of a call.
#[test]
fn orderings_of_disabled_blocks_and_fixed_variables_do_not_count() {
    let mut m = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| m.variable(Width::BOOLEAN));
    let [o1, o2, constraints] = [(); 3].map(|()| m.block());
    for (from, to) in [(a, b), (b, c)] {
        let implies = m.implies(from.expr(), to.expr());
        m.constraint(constraints, implies);
    }
    m.solve_before(o1, &[a], &[b]);
    m.solve_before(o2, &[b], &[c]);
    let mut solver = One::new(m.finish());
    let mut generator = SplitMix64(2);
    let mut random = move || generator.next();
    let all = [Value::Random; 3];
    for (enabled, expected_a, expected_b) in [
        ([true, true, true], 0.5, 0.75),
        ([true, false, true], 0.5, 2.0 / 3.0),
        ([false, false, true], 0.25, 0.5),
    ] {
        let request = Request {
            values: &all,
            enabled: &enabled,
        };
        let mut ones = [0u32; 2];
        for _ in 0..40_000 {
            let solution = solver.solve(request, &mut random).unwrap().unwrap();
            ones[0] += solution[0] as u32;
            ones[1] += solution[1] as u32;
        }
        for (count, expected) in ones.into_iter().zip([expected_a, expected_b]) {
            let found = f64::from(count) / 40_000.0;
            assert!((found - expected).abs() < 0.015, "{enabled:?}: {found}");
        }
    }
}

/// `a -> c` with `b` given: the legal values of `a` and `c` are equally likely.
#[test]
fn a_chain_through_a_fixed_variable_is_solved_together() {
    let mut m = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| m.variable(Width::BOOLEAN));
    let block = m.block();
    let implies = m.implies(a.expr(), c.expr());
    m.constraint(block, implies);
    m.solve_before(block, &[a], &[b]);
    m.solve_before(block, &[b], &[c]);
    let values = [Value::Random, Value::Known(0), Value::Random];
    let request = Request {
        values: &values,
        enabled: &[true],
    };
    check_frequencies(m.finish(), request, &[0, 0, 0]);
}

/// Two groups with an ordering each, and one variable without constraints.
/// A search copies the whole state, of which its constraints are a small part, and
/// pays for that.
#[test]
fn a_search_pays_for_its_copies() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let [x, y] = [(); 2].map(|()| m.variable(width(8)).expr());
    let below = m.less(x, y);
    m.constraint(block, below);
    for _ in 0..1000 {
        let other = m.variable(width(8)).expr();
        let limit = m.constant(width(8), 100);
        let below = m.less(other, limit);
        m.constraint(block, below);
    }
    let model = m.finish();
    let (values, enabled) = call(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let state = narrow(&model, request).unwrap();
    let group = state.groups(&model).remove(0);
    let mut budget = Budget::default();
    let found = search(&model, &state, &group.variables, &mut budget);
    assert!(matches!(found, Found::Solution(_)));
    assert!(budget.used() >= state.len() as u64, "{}", budget.used());
}

/// Nine different values below 8, which there are not, before one more variable, and
/// no proof within the limits: the call gives up once, so it spends the last search
/// once.
#[test]
fn a_call_gives_up_once() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let values = [(); 9].map(|()| m.variable(width(4)));
    let eight = m.constant(width(4), 8);
    for (at, value) in values.iter().enumerate() {
        let below = m.less(value.expr(), eight);
        m.constraint(block, below);
        for earlier in &values[..at] {
            let different = m.not_equal(value.expr(), earlier.expr());
            m.constraint(block, different);
        }
    }
    let after = m.variable(width(4));
    let related = m.less_equal(values[0].expr(), after.expr());
    m.constraint(block, related);
    m.solve_before(block, &values, &[after]);
    let model = m.finish();
    let (all, enabled) = call(&model);
    let request = Request {
        values: &all,
        enabled: &enabled,
    };
    let state = narrow(&model, request).unwrap();
    let heights = heights(&model, request).unwrap();
    let group = state.groups(&model).remove(0);
    with_limits_divided(10, || {
        let mut buffer = vec![None; model.nodes().len()];
        let mut solution = vec![0; all.len()];
        let mut generator = SplitMix64(1);
        let mut random = move || generator.next();
        let mut drawing = Drawing {
            model: &model,
            heights: &heights,
            inexact: Approximation::default(),
            choose: Uniform::new(&mut random),
            work: Budget::new(DRAW_LIMIT),
            buffer: &mut buffer,
            solution: &mut solution,
            gave_up: None,
        };
        let drawn = drawing.group(&state, &group, &[], &FirstStep::None);
        assert_eq!(drawn, Drawn::OutOfWork);
        let used = drawing.work.used();
        println!("USED {used}");
        assert!(used < (DRAW_LIMIT + 2 * FINAL_LIMIT) / 10, "{used}");
    });
}

/// An ordering of one array before another: one edge for each element, not for each
/// pair, of which there would be 400 million.
#[test]
fn long_lists_of_an_ordering_are_ordered() {
    const ELEMENTS: usize = 20_000;
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| {
        let elements = (0..ELEMENTS).map(|_| m.variable(width(1)));
        elements.collect::<Vec<_>>()
    });
    let block = m.block();
    m.solve_before(block, &x, &y);
    let model = m.finish();
    let values = vec![Value::Random; 2 * ELEMENTS];
    let request = Request {
        values: &values,
        enabled: &[true],
    };
    let heights = heights(&model, request).unwrap();
    assert!(heights[..ELEMENTS].iter().all(|&height| height == 1));
    assert!(heights[ELEMENTS..].iter().all(|&height| height == 0));
}

#[test]
fn independent_groups_stay_independent() {
    let mut m = ModelBuilder::new();
    let [a, b, c, d, e] = [(); 5].map(|()| m.variable(width(2)));
    let block = m.block();
    let first = m.less(a.expr(), b.expr());
    let second = m.less_equal(c.expr(), d.expr());
    let zero = m.constant(width(2), 0);
    let least = m.equal(e.expr(), zero);
    let either = m.logical_or(least, second);
    m.constraint(block, first);
    m.constraint(block, either);
    m.solve_before(block, &[a], &[b]);
    m.solve_before(block, &[c], &[d]);
    check_all_random(m.finish(), &[1, 0, 1, 0, 0]);
}

/// Narrowing alone does not show which `a` are squares.
#[test]
fn a_value_without_a_completion_is_not_taken() {
    let mut m = ModelBuilder::new();
    let a = m.variable(width(4));
    let b = m.variable(width(4));
    let square = m.multiply(b.expr(), b.expr());
    let equal = m.equal(square, a.expr());
    let block = m.block();
    m.constraint(block, equal);
    m.solve_before(block, &[a], &[b]);
    check_all_random(m.finish(), &[1, 0]);
}

/// No search of the limit's size decides which 32-bit values are squares, so the
/// ordering is given up and the call says so.
#[test]
fn an_order_that_costs_too_much_is_given_up() {
    let mut m = ModelBuilder::new();
    let a = m.variable(width(32));
    let b = m.variable(width(32));
    let square = m.multiply(b.expr(), b.expr());
    let equal = m.equal(square, a.expr());
    let block = m.block();
    m.constraint(block, equal);
    m.solve_before(block, &[a], &[b]);
    let mut solver = One::new(m.finish());
    let mut generator = SplitMix64(1);
    let mut random = move || generator.next();
    let request = Request {
        values: &[Value::Random; 2],
        enabled: &[true],
    };
    let mut approximate = 0;
    for _ in 0..20 {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        approximate += u32::from(solution.approximate.any());
        let values = solution.to_vec();
        assert!(solver.model().accepts(&values));
    }
    assert!(approximate > 0);
}

#[test]
fn a_circular_order_is_an_error_while_it_is_in_force() {
    let mut m = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| m.variable(width(2)));
    let first = m.block();
    let second = m.block();
    m.solve_before(first, &[a], &[b]);
    m.solve_before(first, &[b], &[c]);
    m.solve_before(second, &[c], &[a]);
    let mut solver = One::new(m.finish());
    let mut random = || 0;
    let values = [Value::Random; 3];
    let request = Request {
        values: &values,
        enabled: &[true, true],
    };
    let error = solver.solve(request, &mut random).map(|_| ());
    // The cycle has orderings of both blocks.
    let cycle = [first, second].map(|block| Err(SolveError::CircularOrder { part: 0, block }));
    assert!(cycle.contains(&error), "{error:?}");
    // A circle with a variable that is not random is none (18.8).
    let fixed = [Value::Random, Value::Known(0), Value::Random];
    let through = Request {
        values: &fixed,
        enabled: &[true, true],
    };
    assert!(solver.solve(through, &mut random).is_ok());
    let request = Request {
        values: &values,
        enabled: &[true, false],
    };
    assert!(solver.solve(request, &mut random).is_ok());
}

/// `solve a before x; a -> x[0] < ... < x[n-1]` with 4-bit `x`: `a` is 1 in half of
/// the calls, however hard the later step is, because it keeps the values of the
/// earlier one.
#[test]
fn a_hard_later_step_keeps_the_earlier_values() {
    for elements in [8, 10, 12, 16] {
        let mut m = ModelBuilder::new();
        let a = m.variable(Width::BOOLEAN);
        let x: Vec<Variable> = (0..elements).map(|_| m.variable(width(4))).collect();
        let block = m.block();
        for pair in x.windows(2) {
            let ordered = m.less(pair[0].expr(), pair[1].expr());
            let implies = m.implies(a.expr(), ordered);
            m.constraint(block, implies);
        }
        m.solve_before(block, &[a], &x);
        let mut solver = One::new(m.finish());
        let mut generator = SplitMix64(9);
        let mut random = move || generator.next();
        let values = vec![Value::Random; elements + 1];
        let request = Request {
            values: &values,
            enabled: &[true],
        };
        let mut ones = 0;
        for _ in 0..400 {
            let solution = solver.solve(request, &mut random).unwrap().unwrap();
            ones += solution[0];
            let values = solution.to_vec();
            assert!(solver.model().accepts(&values));
        }
        assert!((160..=240).contains(&ones), "{elements}: {ones}");
    }
}

/// A call with soft constraints alone never fails: where drawing gives up, the
/// solution that the search found is taken.
#[test]
fn a_hard_soft_constraint_does_not_fail_the_call() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(64)).expr();
    let y = m.variable(width(64)).expr();
    let product = m.multiply(x, y);
    let target = m.constant(width(64), 1_073_741_789 * 1_073_741_827);
    let equal = m.equal(product, target);
    let block = m.block();
    m.soft(block, None, equal);
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random; 2],
        enabled: &[true],
    };
    let mut generator = SplitMix64(10);
    let mut random = move || generator.next();
    for _ in 0..3 {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        let values = solution.to_vec();
        assert!(solver.model().accepts(&values));
    }
}

/// The same where the call may spend little: wherever the work runs out, `a` has
/// been drawn as it is with enough of it.
#[test]
fn a_small_limit_keeps_the_earlier_values() {
    const ELEMENTS: usize = 12;
    let mut m = ModelBuilder::new();
    let a = m.variable(Width::BOOLEAN);
    let x: Vec<Variable> = (0..ELEMENTS).map(|_| m.variable(width(4))).collect();
    let block = m.block();
    for pair in x.windows(2) {
        let ordered = m.less(pair[0].expr(), pair[1].expr());
        let implies = m.implies(a.expr(), ordered);
        m.constraint(block, implies);
    }
    m.solve_before(block, &[a], &x);
    let model = m.finish();
    let (values, enabled) = call(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let narrowed = narrow(&model, request).unwrap();
    let heights = heights(&model, request).unwrap();
    let group = narrowed.groups(&model).remove(0);
    let mut buffer = vec![None; model.nodes().len()];
    let mut solution = vec![0; ELEMENTS + 1];
    let mut generator = SplitMix64(11);
    let mut random = move || generator.next();
    for limit in [1, 300, 3_000, 30_000] {
        let mut ones = 0;
        for _ in 0..400 {
            let mut drawing = Drawing {
                model: &model,
                heights: &heights,
                inexact: Approximation::default(),
                choose: Uniform::new(&mut random),
                work: Budget::new(limit),
                buffer: &mut buffer,
                solution: &mut solution,
                gave_up: None,
            };
            assert_eq!(
                drawing.group(&narrowed, &group, &[], &FirstStep::None),
                Drawn::Done
            );
            assert!(model.accepts(&solution));
            ones += solution[0];
        }
        assert!((160..=240).contains(&ones), "{limit}: {ones}");
    }
}

/// Draws the model with every variable random and compares how often the variables
/// `shown`, by number, have each of the values of `expected`.
fn check_probabilities(model: ModelBuilder, shown: &[usize], expected: &[(&[u64], f64)]) {
    const CALLS: u32 = 8_000;
    let model = model.finish();
    let (values, enabled) = call(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut generator = SplitMix64(17);
    let mut random = move || generator.next();
    let mut seen = BTreeMap::new();
    for _ in 0..CALLS {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        let values = solution.to_vec();
        assert!(solver.model().accepts(&values), "{values:?}");
        let shown: Vec<u64> = shown.iter().map(|&number| values[number]).collect();
        *seen.entry(shown).or_insert(0u32) += 1;
    }
    let total: u32 = expected
        .iter()
        .map(|&(values, share)| {
            let found = seen.get(values).copied().unwrap_or(0);
            let frequency = f64::from(found) / f64::from(CALLS);
            assert!((frequency - share).abs() < 0.025, "{values:?}: {seen:?}");
            found
        })
        .sum();
    assert_eq!(total, CALLS, "{seen:?}");
}

/// The item of one value with a weight per value.
fn item(value: Expr, weight: Expr) -> DistItem {
    DistItem {
        range: DistRange::Values {
            low: value,
            high: value,
        },
        weight,
        per: Per::Value,
    }
}

fn number(m: &mut ModelBuilder, bits: u32, value: u64) -> Expr {
    m.constant(width(bits), value)
}

/// `0 := first` and `1 := second` for a one-bit expression.
fn two_items(m: &mut ModelBuilder, first: Expr, second: Expr) -> [DistItem; 2] {
    let (zero, one) = (number(m, 1, 0), number(m, 1, 1));
    [item(zero, first), item(one, second)]
}

/// `0 := 1, 1 := 9`.
fn one_to_nine(m: &mut ModelBuilder) -> [DistItem; 2] {
    let (first, second) = (number(m, 4, 1), number(m, 4, 9));
    two_items(m, first, second)
}

/// A weight that narrowing has decided, while the variables it reads are drawn
/// later, has its value: `a + b == 5; x dist {0 := a + b, 1 := w}`, and the same with
/// a condition that is decided.
#[test]
fn a_decided_weight_or_condition_has_its_value() {
    for guarded in [false, true] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let x = m.variable(Width::BOOLEAN).expr();
        let w = m.variable(width(2)).expr();
        let [a, b] = [(); 2].map(|()| m.variable(width(3)).expr());
        let sum = m.add(a, b);
        let (guard, first, share) = if guarded {
            let below = m.less(a, b);
            m.constraint(block, below);
            (
                Some(below),
                number(&mut m, 1, 1),
                1.0 / 2.0 + 2.0 / 3.0 + 3.0 / 4.0,
            )
        } else {
            let five = number(&mut m, 3, 5);
            let equal = m.equal(sum, five);
            m.constraint(block, equal);
            (None, sum, 1.0 / 6.0 + 2.0 / 7.0 + 3.0 / 8.0)
        };
        let items = two_items(&mut m, first, w);
        m.dist(block, guard, x, &items);
        // `w` is 0, where `x` is too, with probability 1/7, and each other value
        // with 2/7.
        let one = share * 2.0 / 7.0;
        check_probabilities(m, &[0], &[(&[0], 1.0 - one), (&[1], one)]);
    }
}

/// The values of an earlier step are there for the weights of a later one: `solve w
/// before g, x; if (g) x dist {0 := w, 1 := 1}` and `solve w before v, x; x dist {0
/// := w + v, 1 := 1}`.
#[test]
fn weights_leave_an_earlier_variable_uniform() {
    let quarter: [(&[u64], f64); 4] = [(&[0], 0.25), (&[1], 0.25), (&[2], 0.25), (&[3], 0.25)];
    for guarded in [false, true] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let w = m.variable(width(2));
        let other = m.variable(width(if guarded { 1 } else { 2 }));
        let x = m.variable(Width::BOOLEAN);
        let one = number(&mut m, 2, 1);
        let (guard, first) = if guarded {
            (Some(other.expr()), w.expr())
        } else {
            (None, m.add(w.expr(), other.expr()))
        };
        let items = two_items(&mut m, first, one);
        m.dist(block, guard, x.expr(), &items);
        m.solve_before(block, &[w], &[other, x]);
        check_probabilities(m, &[0], &quarter);
    }
}

/// A condition or weight on a variable with a distribution of its own has the
/// probabilities of that one, in either order of the constraints.
#[test]
fn inputs_keep_their_own_weights() {
    for swapped in [false, true] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let y = m.variable(Width::BOOLEAN).expr();
        let x = m.variable(Width::BOOLEAN).expr();
        let items = one_to_nine(&mut m);
        let order = if swapped {
            [(None, y), (Some(y), x)]
        } else {
            [(Some(y), x), (None, y)]
        };
        for (guard, expr) in order {
            m.dist(block, guard, expr, &items);
        }
        let expected: [(&[u64], f64); 4] = [
            (&[0, 0], 0.05),
            (&[0, 1], 0.05),
            (&[1, 0], 0.09),
            (&[1, 1], 0.81),
        ];
        check_probabilities(m, &[0, 1], &expected);
    }
    // `x dist {0 := w, 1 := 1}; w dist {1 := 1, 3 := 9}`
    let mut m = ModelBuilder::new();
    let block = m.block();
    let x = m.variable(Width::BOOLEAN).expr();
    let w = m.variable(width(2)).expr();
    let one = number(&mut m, 2, 1);
    let items = two_items(&mut m, w, one);
    m.dist(block, None, x, &items);
    let (three, light, heavy) = (
        number(&mut m, 2, 3),
        number(&mut m, 4, 1),
        number(&mut m, 4, 9),
    );
    m.dist(block, None, w, &[item(one, light), item(three, heavy)]);
    check_probabilities(m, &[1], &[(&[1], 0.1), (&[3], 0.9)]);
}

/// A variable that the constraints leave one value is settled from the start,
/// whenever it is solved: `solve x before z, q; z == 0; x || q; x + z dist {0 := 1, 1
/// := 9}`, and `solve x, g before z, q; z == 1; if (g && z) x dist {0 := 1, 1 := 9}`.
#[test]
fn a_variable_with_one_value_does_not_delay_weights() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let [x, z, q] = [(); 3].map(|()| m.variable(Width::BOOLEAN));
    let zero = number(&mut m, 1, 0);
    let equal = m.equal(z.expr(), zero);
    m.constraint(block, equal);
    let sum = m.add(x.expr(), z.expr());
    let items = one_to_nine(&mut m);
    m.dist(block, None, sum, &items);
    let either = m.logical_or(x.expr(), q.expr());
    m.constraint(block, either);
    m.solve_before(block, &[x], &[z, q]);
    check_probabilities(m, &[0], &[(&[0], 0.1), (&[1], 0.9)]);

    let mut m = ModelBuilder::new();
    let block = m.block();
    let [x, g, z, q] = [(); 4].map(|()| m.variable(Width::BOOLEAN));
    let one = number(&mut m, 1, 1);
    let equal = m.equal(z.expr(), one);
    m.constraint(block, equal);
    let guard = m.logical_and(g.expr(), z.expr());
    let items = one_to_nine(&mut m);
    m.dist(block, Some(guard), x.expr(), &items);
    m.solve_before(block, &[x, g], &[z, q]);
    let expected: [(&[u64], f64); 4] = [
        (&[0, 0], 0.25),
        (&[0, 1], 0.25),
        (&[1, 0], 0.05),
        (&[1, 1], 0.45),
    ];
    check_probabilities(m, &[1, 0], &expected);
}

/// Where the value of the expression fixes the condition, the weights act among the
/// values that fix it: `solve x before g; x < 2 -> g; if (g) x dist {0 := 1, 1 := 1,
/// 3 := 8}`. 2 and 3 fix nothing, so each keeps the quarter that it has without the
/// distribution.
#[test]
fn weights_act_among_the_values_that_fix_the_condition() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let x = m.variable(width(2));
    let g = m.variable(Width::BOOLEAN);
    let [zero, one, two, three] = [0, 1, 2, 3].map(|value| number(&mut m, 2, value));
    let below = m.less(x.expr(), two);
    let implied = m.implies(below, g.expr());
    m.constraint(block, implied);
    let (light, heavy) = (number(&mut m, 4, 1), number(&mut m, 4, 8));
    let items = [item(zero, light), item(one, light), item(three, heavy)];
    m.dist(block, Some(g.expr()), x.expr(), &items);
    m.solve_before(block, &[x], &[g]);
    let expected: [(&[u64], f64); 5] = [
        (&[0, 1], 0.25),
        (&[1, 1], 0.25),
        (&[2, 0], 0.25),
        (&[3, 0], 0.125),
        (&[3, 1], 0.125),
    ];
    check_probabilities(m, &[0, 1], &expected);
}

/// An undefined weight makes the distribution undefined, whichever item holds the
/// value: with a random divisor the combination is not legal, and from a state value
/// alone it is an error of the call.
#[test]
fn an_undefined_weight_or_expression_is_not_accepted() {
    // `x dist {0 := 4 / d, [1:2] := 1}`
    let mut m = ModelBuilder::new();
    let block = m.block();
    let d = m.variable(width(3)).expr();
    let x = m.variable(width(2)).expr();
    let [zero, one, two] = [0, 1, 2].map(|value| number(&mut m, 2, value));
    let four = number(&mut m, 3, 4);
    let quotient = m.divide_unsigned(four, d);
    let rest = DistItem {
        range: DistRange::Values {
            low: one,
            high: two,
        },
        weight: one,
        per: Per::Value,
    };
    m.dist(block, None, x, &[item(zero, quotient), rest]);
    let model = m.finish();
    assert!(!model.accepts(&[0, 1]));
    let mut solver = One::new(model);
    let mut generator = SplitMix64(3);
    let mut random = move || generator.next();
    let request = Request {
        values: &[Value::Random; 2],
        enabled: &[true],
    };
    for _ in 0..1000 {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        assert!(
            solution[0] != 0,
            "{solution:?}",
            solution = solution.to_vec()
        );
    }

    // A state value in error as a weight, and as an expression with no weight.
    for (soft, weighs_error) in [(false, true), (false, false), (true, false)] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let x = m.variable(Width::BOOLEAN).expr();
        let e = m.variable(width(4)).expr();
        let zero = number(&mut m, 1, 0);
        let constraint = if weighs_error {
            let one = number(&mut m, 1, 1);
            let items = two_items(&mut m, e, one);
            m.dist(block, None, x, &items)
        } else {
            let none = number(&mut m, 4, 0);
            let zero = number(&mut m, 4, 0);
            let items = [item(zero, none)];
            if soft {
                m.soft_dist(block, None, e, &items)
            } else {
                m.dist(block, None, e, &items)
            }
        };
        let _ = zero;
        let mut solver = One::new(m.finish());
        for value in [Value::Random, Value::Known(1)] {
            let request = Request {
                values: &[value, Value::Error],
                enabled: &[true],
            };
            let found = solver.solve(request, &mut || 0).map(|_| ());
            let expected = SolveError::InvalidConstraint {
                part: 0,
                constraint,
            };
            assert_eq!(found, Err(expected), "{soft} {weighs_error} {value:?}");
        }
    }
}

/// A call with only soft constraints does not fail where no draw meets them.
#[test]
fn a_hard_to_draw_soft_constraint_is_met() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let d = m.variable(width(32)).expr();
    let one = number(&mut m, 32, 1);
    let less = m.subtract(d, one);
    let both = m.and(d, less);
    let zero = number(&mut m, 32, 0);
    let equal = m.equal(both, zero);
    m.soft(block, None, equal);
    let mut solver = One::new(m.finish());
    let mut generator = SplitMix64(5);
    let mut random = move || generator.next();
    let request = Request {
        values: &[Value::Random],
        enabled: &[true],
    };
    for _ in 0..3 {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        assert!(solution[0] & solution[0].wrapping_sub(1) == 0);
    }
}

/// `y[0]; x[0] == (x[0] != y[0])` is 0 in every solution; `x[0] == ... dist {0 :=
/// x[0], 1 := 8}` still has the solutions with `x[0]` 1.
#[test]
fn a_weight_read_from_the_expression_loses_no_solution() {
    for (bits, guarded) in [(2, false), (2, true), (33, false), (33, true)] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let y = m.variable(width(bits)).expr();
        let x = m.variable(width(bits)).expr();
        let low_x = m.truncate(x, Width::BOOLEAN);
        let low_y = m.truncate(y, Width::BOOLEAN);
        let differ = m.not_equal(low_x, low_y);
        let same = m.equal(low_x, differ);
        m.constraint(block, low_y);
        let eight = number(&mut m, 4, 8);
        let items = two_items(&mut m, low_x, eight);
        m.dist(block, guarded.then_some(low_y), same, &items);
        let mut solver = One::new(m.finish());
        let mut generator = SplitMix64(5);
        let mut random = move || generator.next();
        let request = Request {
            values: &[Value::Random; 2],
            enabled: &[true],
        };
        for _ in 0..200 {
            let solution = solver.solve(request, &mut random).unwrap();
            assert!(solution.is_some(), "{bits} {guarded}");
        }
    }
}

/// `solve n, y before x; if (!(n[0] >> x[5:0])) x dist {1 << 31 := 1}` does not fail
/// because of the ordering.
#[test]
fn a_condition_on_the_expression_under_an_ordering_does_not_fail() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let n = m.variable(width(8));
    let y = m.variable(width(2));
    let x = m.variable(width(32));
    let low = m.truncate(n.expr(), Width::BOOLEAN);
    let amount = m.truncate(x.expr(), width(6));
    let shifted = m.shift_right(low, amount);
    let guard = m.logical_not(shifted);
    let top = number(&mut m, 32, 1 << 31);
    let one = number(&mut m, 4, 1);
    m.dist(block, Some(guard), x.expr(), &[item(top, one)]);
    m.solve_before(block, &[n, y], &[x]);
    let quarter: [(&[u64], f64); 4] = [(&[0], 0.25), (&[1], 0.25), (&[2], 0.25), (&[3], 0.25)];
    check_probabilities(m, &[1], &quarter);
}

/// `solve a before b; a == b * b` with 6 bits: few values of `a` have a completion,
/// which drawing finds out only from the later step, and each of those is equally
/// likely, also where the call may spend little.
#[test]
fn a_candidate_that_is_rarely_completable_is_kept_only_if_it_is() {
    const CALLS: u32 = 2_400;
    let mut m = ModelBuilder::new();
    let a = m.variable(width(6));
    let b = m.variable(width(6));
    let square = m.multiply(b.expr(), b.expr());
    let equal = m.equal(square, a.expr());
    let block = m.block();
    m.constraint(block, equal);
    m.solve_before(block, &[a], &[b]);
    let model = m.finish();
    let (values, enabled) = call(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut squares: Vec<u64> = (0..64).map(|root| root * root % 64).collect();
    squares.sort_unstable();
    squares.dedup();
    let narrowed = narrow(&model, request).unwrap();
    let heights = heights(&model, request).unwrap();
    let group = narrowed.groups(&model).remove(0);
    let mut buffer = vec![None; model.nodes().len()];
    let mut solution = vec![0; 2];
    let mut generator = SplitMix64(13);
    let mut random = move || generator.next();
    // From a limit at which some calls give up to one at which none does.
    for limit in [1, 100, 3_000, 200_000] {
        let mut seen = BTreeMap::new();
        // A call that gives up costs far more than one that does not, and only the
        // calls that give up none are counted.
        let calls = if limit == 200_000 { CALLS } else { CALLS / 12 };
        for _ in 0..calls {
            let mut drawing = Drawing {
                model: &model,
                heights: &heights,
                inexact: Approximation::default(),
                choose: Uniform::new(&mut random),
                work: Budget::new(limit),
                buffer: &mut buffer,
                solution: &mut solution,
                gave_up: None,
            };
            assert_eq!(
                drawing.group(&narrowed, &group, &[], &FirstStep::None),
                Drawn::Done
            );
            let exact = !drawing.inexact.any();
            assert!(model.accepts(&solution), "{limit}: {solution:?}");
            if exact {
                *seen.entry(solution[0]).or_insert(0u32) += 1;
            }
        }
        if limit == 200_000 {
            let found: Vec<u64> = seen.keys().copied().collect();
            assert_eq!(found, squares);
            let share = CALLS / squares.len() as u32;
            assert_eq!(seen.values().sum::<u32>(), CALLS);
            assert!(
                seen.values()
                    .all(|&count| count.abs_diff(share) < share / 3),
                "{seen:?}"
            );
        }
    }
}

/// Whether every draw of the model is marked as approximate.
fn is_marked(model: ModelBuilder) -> bool {
    let model = model.finish();
    let (values, enabled) = call(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut generator = SplitMix64(19);
    let mut random = move || generator.next();
    (0..50).all(|_| {
        solver
            .solve(request, &mut random)
            .unwrap()
            .unwrap()
            .approximate
            .any()
    })
}

/// `0 := 1, 1 := 3`.
fn one_to_three(m: &mut ModelBuilder) -> [DistItem; 2] {
    let (first, second) = (number(m, 4, 1), number(m, 4, 3));
    two_items(m, first, second)
}

/// A `disable soft` finds nothing in a disabled block, and does not fail for it.
#[test]
fn disabling_a_soft_constraint_of_a_disabled_block_does_nothing() {
    let mut m = ModelBuilder::new();
    let (on, off) = (m.block(), m.block());
    let c = m.variable(Width::BOOLEAN);
    m.soft(off, None, c.expr());
    m.disable_soft(on, None, &[c]);
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random],
        enabled: &[true, false],
    };
    let mut generator = SplitMix64(2);
    let mut random = move || generator.next();
    assert!(solver.solve(request, &mut random).unwrap().is_some());
}

/// A distribution whose weights cannot act yet does not decide its expression before
/// another one that can has chosen: `solve x before g; if (g) x dist {0 := 1, 1 := 9};
/// x dist {0 := 1, 1 := 3}`, and the same with the second on `y == x`.
#[test]
fn a_waiting_distribution_leaves_the_others_their_weights() {
    for swapped in [false, true] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let [x, g] = [(); 2].map(|()| m.variable(Width::BOOLEAN));
        let (first, second) = (one_to_nine(&mut m), one_to_three(&mut m));
        let mut dists = [(Some(g.expr()), first), (None, second)];
        if swapped {
            dists.reverse();
        }
        for (guard, items) in dists {
            m.dist(block, guard, x.expr(), &items);
        }
        m.solve_before(block, &[x], &[g]);
        check_probabilities(m, &[0], &[(&[0], 0.25), (&[1], 0.75)]);
    }
    let mut m = ModelBuilder::new();
    let block = m.block();
    let [x, y, g] = [(); 3].map(|()| m.variable(Width::BOOLEAN));
    let equal = m.equal(x.expr(), y.expr());
    m.constraint(block, equal);
    let (first, second) = (one_to_nine(&mut m), one_to_three(&mut m));
    m.dist(block, Some(g.expr()), x.expr(), &first);
    m.dist(block, None, y.expr(), &second);
    m.solve_before(block, &[x, y], &[g]);
    check_probabilities(m, &[1], &[(&[0], 0.25), (&[1], 0.75)]);
}

/// A distribution that a constraint links with the condition of another acts before
/// the condition is drawn: `y == g; if (g) x dist {0 := 1, 1 := 9}; y dist {0 := 1, 1
/// := 9}`, and the same through a weight.
#[test]
fn a_link_through_a_constraint_orders_distributions() {
    for swapped in [false, true] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let [g, y, x] = [(); 3].map(|()| m.variable(Width::BOOLEAN).expr());
        let equal = m.equal(y, g);
        m.constraint(block, equal);
        let items = one_to_nine(&mut m);
        let mut dists = [(Some(g), x), (None, y)];
        if swapped {
            dists.reverse();
        }
        for (guard, expr) in dists {
            m.dist(block, guard, expr, &items);
        }
        check_probabilities(m, &[1], &[(&[0], 0.1), (&[1], 0.9)]);
    }
    // `y != w[0]; x dist {0 := w, 1 := 1}; y dist {0 := 9, 1 := 1}`
    let mut m = ModelBuilder::new();
    let block = m.block();
    let w = m.variable(width(2)).expr();
    let [y, x] = [(); 2].map(|()| m.variable(Width::BOOLEAN).expr());
    let low = m.truncate(w, Width::BOOLEAN);
    let differs = m.not_equal(y, low);
    m.constraint(block, differs);
    let one = number(&mut m, 1, 1);
    let items = two_items(&mut m, w, one);
    m.dist(block, None, x, &items);
    let (nine, light) = (number(&mut m, 4, 9), number(&mut m, 4, 1));
    let items = two_items(&mut m, nine, light);
    m.dist(block, None, y, &items);
    check_probabilities(m, &[1], &[(&[0], 0.9), (&[1], 0.1)]);
}

/// A weight that is chosen in the step of the expression has its value when the
/// weights act, also where the condition is solved later: `solve x, v before g; x < 3;
/// g == (x != 0); if (g) x dist {1 := v, 2 := 1}`.
#[test]
fn a_weight_of_the_same_step_does_not_wait_for_a_later_condition() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let x = m.variable(width(2));
    let v = m.variable(width(2));
    let g = m.variable(Width::BOOLEAN);
    let [zero, one, two, three] = [0, 1, 2, 3].map(|value| number(&mut m, 2, value));
    let below = m.less(x.expr(), three);
    m.constraint(block, below);
    let nonzero = m.not_equal(x.expr(), zero);
    let equal = m.equal(g.expr(), nonzero);
    m.constraint(block, equal);
    let items = [item(one, v.expr()), item(two, one)];
    m.dist(block, Some(g.expr()), x.expr(), &items);
    m.solve_before(block, &[x, v], &[g]);
    // `x` is 0 in 4 of the 11 solutions without the weights. In the others `v` is 0
    // with 1/7 and each other value with 2/7.
    let taken = 7.0 / 11.0 * 2.0 / 7.0 * (1.0 / 2.0 + 2.0 / 3.0 + 3.0 / 4.0);
    let expected: [(&[u64], f64); 3] = [
        (&[0], 4.0 / 11.0),
        (&[1], taken),
        (&[2], 7.0 / 11.0 - taken),
    ];
    check_probabilities(m, &[0], &expected);
}

/// Where the probabilities cannot be given, the call says so: weights that use each
/// other's expressions, and a soft distribution under a `disable soft` whose condition
/// can be undefined.
#[test]
fn weights_that_cannot_be_met_are_marked() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let [x, y] = [(); 2].map(|()| m.variable(width(2)).expr());
    let [zero, one] = [0, 1].map(|value| number(&mut m, 2, value));
    m.dist(block, None, x, &[item(zero, y), item(one, one)]);
    m.dist(block, None, y, &[item(zero, x), item(one, one)]);
    assert!(is_marked(m));

    let mut m = ModelBuilder::new();
    let block = m.block();
    let x = m.variable(Width::BOOLEAN);
    let d = m.variable(width(2)).expr();
    let items = one_to_nine(&mut m);
    m.soft_dist(block, None, x.expr(), &items);
    let one = number(&mut m, 2, 1);
    let quotient = m.divide_unsigned(one, d);
    let guard = m.equal(quotient, one);
    m.disable_soft(block, Some(guard), &[x]);
    assert!(is_marked(m));
}

/// A weight that the constraints give one value does not count as solved after the
/// expression, so the condition that is drawn first stays uniform: `w == 1; if (g) x
/// dist {0 := w, 1 := 7}`.
#[test]
fn a_decided_weight_beside_a_drawn_condition_keeps_it_uniform() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let [x, g] = [(); 2].map(|()| m.variable(Width::BOOLEAN).expr());
    let w = m.variable(width(3)).expr();
    let [one, seven] = [1, 7].map(|value| number(&mut m, 3, value));
    let equal = m.equal(w, one);
    m.constraint(block, equal);
    let items = two_items(&mut m, w, seven);
    m.dist(block, Some(g), x, &items);
    let expected: [(&[u64], f64); 4] = [
        (&[0, 0], 0.25),
        (&[0, 1], 0.25),
        (&[1, 0], 0.5 / 8.0),
        (&[1, 1], 0.5 * 7.0 / 8.0),
    ];
    check_probabilities(m, &[1, 0], &expected);
}

/// Draws the model with every variable random a few times; each call has to give a
/// solution. Returns whether one of them was approximate.
fn solves_without_failing(model: ModelBuilder) -> bool {
    let model = model.finish();
    let (values, enabled) = call(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut generator = SplitMix64(1);
    let mut random = move || generator.next();
    let mut approximate = false;
    for _ in 0..6 {
        let solution = solver.solve(request, &mut random).unwrap().unwrap();
        approximate |= solution.approximate.any();
        let values = solution.to_vec();
        assert!(solver.model().accepts(&values), "{values:?}");
    }
    approximate
}

/// `solve a before b` with `unique {u, u} ? unique {u, u} : (a * b)[0]`, where an
/// even `a` has no `b`: the repeated operand is decided by a rule, so the ordering
/// makes no call fail and the values are exact.
#[test]
fn an_ordering_does_not_make_a_call_fail() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let a = m.variable(width(33));
    let b = m.variable(width(33));
    let u = m.variable(width(63)).expr();
    let never = m.unique(&[u, u]);
    let product = m.multiply(a.expr(), b.expr());
    let odd = m.truncate(product, Width::BOOLEAN);
    let either = m.select(never, never, odd);
    m.constraint(block, either);
    m.solve_before(block, &[a], &[b]);
    assert!(!solves_without_failing(m));
}

/// Nor does a distribution: `x dist {63 := 1, default :/ 10}` beside one that leaves
/// 63, 69 and 26 under a condition that narrowing does not see to hold.
#[test]
fn a_distribution_does_not_make_a_call_fail() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let x = m.variable(width(8)).expr();
    let y = m.variable(width(64)).expr();
    let wide = m.zero_extend(x, width(64));
    let never = m.unique(&[y, y, wide]);
    let guard = m.logical_not(never);
    let [a, b, c] = [63, 69, 26].map(|value| number(&mut m, 8, value));
    let (one, ten) = (number(&mut m, 4, 1), number(&mut m, 4, 10));
    let rest = DistItem {
        range: DistRange::Default,
        weight: ten,
        per: Per::Range,
    };
    m.dist(block, None, x, &[item(a, one), rest]);
    let items = [item(a, one), item(b, one), item(c, one)];
    m.dist(block, Some(guard), x, &items);
    solves_without_failing(m);
}

/// A condition that narrowing has decided still counts as computed from its
/// variables, so the distribution on them acts before the one under it: `if (!(x <
/// -1)) x dist {0 := 1, 1 := 9}; x dist {0 := 1, 1 := 1}` with a signed 1-bit `x`.
#[test]
fn a_decided_condition_still_follows_the_distributions_it_reads() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let x = m.variable(Width::BOOLEAN).expr();
    let one = number(&mut m, 1, 1);
    let below = m.less_signed(x, one);
    let guard = m.logical_not(below);
    let items = one_to_nine(&mut m);
    m.dist(block, Some(guard), x, &items);
    let even = number(&mut m, 4, 1);
    let items = two_items(&mut m, even, even);
    m.dist(block, None, x, &items);
    check_probabilities(m, &[0], &[(&[0], 0.5), (&[1], 0.5)]);
}

/// Under a condition that the values drawn have as false, the bounds and weights
/// drawn with it say nothing, so they fix no expression of another distribution.
#[test]
fn a_false_condition_leaves_nothing_of_its_bounds_and_weights() {
    for (weighted, first) in [(false, true), (false, false), (true, true), (true, false)] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let [g, x, y, z] = [(); 4].map(|()| m.variable(width(1)).expr());
        let equal = m.equal(x, y);
        m.constraint(block, equal);
        let not_g = m.logical_not(g);
        let one = number(&mut m, 4, 1);
        let (expr, items) = if weighted {
            let (zero, high) = (number(&mut m, 1, 0), number(&mut m, 1, 1));
            (z, vec![item(zero, x), item(high, high)])
        } else {
            (y, vec![item(x, one)])
        };
        let skewed = one_to_nine(&mut m);
        if first {
            m.dist(block, Some(not_g), expr, &items);
            m.dist(block, Some(g), y, &skewed);
        } else {
            m.dist(block, Some(g), y, &skewed);
            m.dist(block, Some(not_g), expr, &items);
        }
        // The values without `g` are uniform. A weight of `x` rules `z == x == 0`
        // out, so that there is one fewer of them.
        let (off, on) = if weighted {
            ([1.0 / 7.0, 2.0 / 7.0], 4.0 / 7.0)
        } else {
            ([0.25, 0.25], 0.5)
        };
        let shares: [(&[u64], f64); 4] = [
            (&[0, 0], off[0]),
            (&[0, 1], off[1]),
            (&[1, 0], on * 0.1),
            (&[1, 1], on * 0.9),
        ];
        check_probabilities(m, &[0, 2], &shares);
    }
}

/// Preparing fits a table for all the linked distributions that are due, and an
/// order between their conditions can leave some of them for later: `x dist {[1:3]
/// :/ 2}; if (0 < x) y dist {[2:3] := 3}; x dist {[1:3] := 2}`.
#[test]
fn a_prepared_table_is_only_for_its_distributions() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let [x, y] = [(); 2].map(|()| m.variable(width(2)).expr());
    let [zero, one, two, three] = [0, 1, 2, 3].map(|value| number(&mut m, 2, value));
    let (share, each) = (number(&mut m, 4, 2), number(&mut m, 4, 3));
    let range = |low, high, weight, per| DistItem {
        range: DistRange::Values { low, high },
        weight,
        per,
    };
    m.dist(block, None, x, &[range(one, three, share, Per::Range)]);
    let above = m.less(zero, x);
    m.dist(
        block,
        Some(above),
        y,
        &[range(two, three, each, Per::Value)],
    );
    m.dist(block, None, x, &[range(one, three, share, Per::Value)]);
    let third = 1.0 / 3.0;
    check_probabilities(m, &[0], &[(&[1], third), (&[2], third), (&[3], third)]);
}

/// An order that makes values hard to complete does not make a call fail: here `z`,
/// drawn before the unrelated `v` and so before `y`, hardly ever divides the product.
/// The values are then drawn without the order, and marked as approximate.
#[test]
fn an_order_that_runs_out_of_work_gives_an_approximate_solution() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let y = m.variable(width(8));
    let z = m.variable(width(17));
    let v = m.variable(width(1));
    let (a, b) = (
        m.zero_extend(y.expr(), width(19)),
        m.zero_extend(z.expr(), width(19)),
    );
    let product = m.multiply(a, b);
    let value = number(&mut m, 19, 422_972);
    let equal = m.equal(product, value);
    m.constraint(block, equal);
    let (low, high) = (number(&mut m, 17, 9952), number(&mut m, 17, 14113));
    let above = m.less_equal(low, z.expr());
    m.constraint(block, above);
    let below = m.less_equal(z.expr(), high);
    m.constraint(block, below);
    m.solve_before(block, &[z], &[v]);
    let model = m.finish();
    let (values, enabled) = call(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut generator = SplitMix64(7);
    let mut random = move || generator.next();
    for _ in 0..10 {
        let solution = solver.solve(request, &mut random);
        let solution = solution.expect("within the limit").expect("a solution");
        assert!(solution.approximate.any());
    }
}

/// A weight that reads its own expression is drawn with it, and most of the items of
/// a factor have no product with the other: the call still has a result.
#[test]
fn a_random_weight_over_a_factor_does_not_fail_the_call() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let [x, y] = [(); 2].map(|()| m.variable(width(32)).expr());
    let product = m.multiply(x, y);
    let value = number(&mut m, 32, 0x9e37_79b9);
    let equal = m.equal(product, value);
    m.constraint(block, equal);
    let one = number(&mut m, 3, 1);
    let low = m.truncate(y, width(3));
    let mut items = Vec::new();
    for (number_, weight) in [
        (65_535, one),
        (65_536, one),
        (0xffff_fffe, low),
        (0x7fff_ffff, one),
    ] {
        let at = number(&mut m, 32, number_);
        items.push(item(at, weight));
    }
    m.dist(block, None, y, &items);
    let model = m.finish();
    let (values, enabled) = call(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut generator = SplitMix64(7);
    let mut random = move || generator.next();
    for _ in 0..10 {
        let solution = solver.solve(request, &mut random);
        let solution = solution.expect("within the limit").expect("a solution");
        let values = solution.to_vec();
        assert!(solver.model().accepts(&values), "{values:?}");
    }
}

/// A condition that is drawn true with the expression stays true, also where a bound
/// is solved after the expression: `if (g) x dist {[1:b] := 6}; solve g, x before v`
/// gives each pair of `g` and `x` the same share.
#[test]
fn a_condition_drawn_before_a_late_bound_is_kept() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let g = m.variable(width(1));
    let x = m.variable(width(2));
    let b = m.variable(width(2)).expr();
    let v = m.variable(width(1));
    let one = number(&mut m, 2, 1);
    let weight = number(&mut m, 4, 6);
    let items = [DistItem {
        range: DistRange::Values { low: one, high: b },
        weight,
        per: Per::Value,
    }];
    m.dist(block, Some(g.expr()), x.expr(), &items);
    m.solve_before(block, &[g, x], &[v]);
    let share = 1.0 / 7.0;
    let expected: [(&[u64], f64); 7] = [
        (&[0, 0], share),
        (&[0, 1], share),
        (&[0, 2], share),
        (&[0, 3], share),
        (&[1, 1], share),
        (&[1, 2], share),
        (&[1, 3], share),
    ];
    check_probabilities(m, &[0, 1], &expected);
}

/// Two distributions that cannot both have their weights are marked as approximate
/// in either order: `x dist {0 := 1, 1 := 3}; x dist {[0:1] := 3}`.
#[test]
fn weights_that_no_table_meets_are_marked_in_either_order() {
    for swapped in [false, true] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let x = m.variable(width(1)).expr();
        let (zero, one) = (number(&mut m, 1, 0), number(&mut m, 1, 1));
        let three = number(&mut m, 4, 3);
        let skewed = one_to_three(&mut m);
        let even = [DistItem {
            range: DistRange::Values {
                low: zero,
                high: one,
            },
            weight: three,
            per: Per::Value,
        }];
        let (first, second): (&[DistItem], &[DistItem]) = match swapped {
            true => (&even, &skewed),
            false => (&skewed, &even),
        };
        m.dist(block, None, x, first);
        m.dist(block, None, x, second);
        let model = m.finish();
        let (values, enabled) = call(&model);
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let mut solver = One::new(model);
        let mut generator = SplitMix64(3);
        let mut random = move || generator.next();
        for _ in 0..50 {
            let solution = solver.solve(request, &mut random);
            let solution = solution.expect("no error").expect("a solution");
            assert!(solution.approximate.any(), "swapped {swapped}");
        }
    }
}

/// A distribution whose condition reads its own expression cannot act once another
/// has chosen the expression, which marks the call: `x dist A; if (g || x) x dist B`.
#[test]
fn a_distribution_that_reads_its_expression_marks_the_call_beside_another() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let x = m.variable(width(1)).expr();
    let g = m.variable(width(1)).expr();
    let first = one_to_three(&mut m);
    m.dist(block, None, x, &first);
    let either = m.logical_or(g, x);
    let second = one_to_three(&mut m);
    m.dist(block, Some(either), x, &second);
    let model = m.finish();
    let (values, enabled) = call(&model);
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut generator = SplitMix64(3);
    let mut random = move || generator.next();
    for _ in 0..50 {
        let solution = solver.solve(request, &mut random);
        let solution = solution.expect("no error").expect("a solution");
        assert!(solution.approximate.any());
    }
}
