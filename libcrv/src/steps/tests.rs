// SPDX-License-Identifier: MIT

//! Solving in steps against enumeration: the exact distribution of one try of a
//! step, the search for completions, and the frequencies of whole calls.

use std::collections::BTreeMap;

use super::*;
use crate::budget::Budget;
use crate::model::{Model, ModelBuilder, Variable};
use crate::plan::tests::{Decisions, check_tree, walk};
use crate::prepare::FirstStep;
use crate::random::Uniform;
use crate::reference::{Answer, One, Problem, SplitMix64, answer, group_solutions, settle};
use crate::search::{Found, groups_of, search};
use crate::settle::Open;
use crate::solver::Approximation;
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
            };
            assert_eq!(
                drawing.group(&narrowed, &group, &FirstStep::None),
                Drawn::Done
            );
            assert!(model.accepts(&solution));
            ones += solution[0];
        }
        assert!((160..=240).contains(&ones), "{limit}: {ones}");
    }
}

fn number(m: &mut ModelBuilder, bits: u32, value: u64) -> Expr {
    m.constant(width(bits), value)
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
