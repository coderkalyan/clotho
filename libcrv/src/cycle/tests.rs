// SPDX-License-Identifier: MIT

//! [`Solver::cycle`] against the rule applied to the enumeration of all values.

use std::collections::BTreeMap;
use std::panic::{AssertUnwindSafe, catch_unwind};

use super::*;
use crate::model::{Expr, ModelBuilder};
use crate::reference::{SplitMix64, evaluate_all, for_seeds};
use crate::request::{Link, ModelId, Part};
use crate::solver::{SolveError, Solver};
use crate::width::Width;

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

fn cycles(count: usize) -> Vec<Cycle> {
    (0..count)
        .map(|variable| Cycle {
            variable,
            ..Cycle::default()
        })
        .collect()
}

/// One call of one model, whose values are `None` if there is no solution.
fn call(
    solver: &mut Solver,
    id: ModelId,
    values: &[Value],
    enabled: &[bool],
    cycles: &mut [Cycle],
    random: &mut SplitMix64,
) -> Result<Option<Vec<u64>>, SolveError> {
    let part = Part {
        model: id,
        values,
        enabled,
        links: &[],
    };
    let mut source = || random.next();
    let found = solver.cycle(&[part], cycles, &mut source)?;
    Ok(found.map(|solution| solution.values.to_vec()))
}

/// The variables of a random model, at most 3 of them of 1 to 3 bits, and up to 3
/// constraints on them and on a state variable, the last one.
fn random_model(seed: u64) -> (Model, usize) {
    let mut random = SplitMix64(seed);
    let mut builder = ModelBuilder::new();
    let count = 1 + random.below(3) as usize;
    let bits = width(1 + random.below(3) as u32);
    let variables: Vec<Expr> = (0..count).map(|_| builder.variable(bits).expr()).collect();
    let state = builder.variable(bits).expr();
    let block = builder.block();
    for _ in 0..random.below(3) + u64::from(count > 1) {
        let one = variables[random.below(count as u64) as usize];
        let other = match random.below(3) {
            0 => state,
            1 => builder.constant(bits, random.below(1 << bits.bits())),
            _ => variables[random.below(count as u64) as usize],
        };
        let other = if random.below(3) == 0 {
            builder.add(other, state)
        } else {
            other
        };
        let holds = match random.below(3) {
            0 => builder.not_equal(one, other),
            1 => builder.less_equal(one, other),
            _ => builder.less(one, other),
        };
        builder.constraint(block, holds);
    }
    (builder.finish().unwrap(), count)
}

/// The values of every variable in every solution.
fn solutions(model: &Model, count: usize, state: u64) -> Vec<Vec<u64>> {
    let bits = model.width(model.variables()[0]).bits();
    (0..1u64 << (bits * count as u32))
        .map(|combination| {
            let mut values: Vec<u64> = (0..count as u32)
                .map(|i| combination >> (i * bits) & ((1 << bits) - 1))
                .collect();
            values.push(state);
            values
        })
        .filter(|values| model.accepts(values))
        .collect()
}

/// Sequences of calls with a changing state: every call gives a solution in which no
/// other one keeps the same variables within their unused values and more, or none if
/// there is none. The cycles that the calls keep are those of the rule.
#[test]
fn calls_follow_the_rule() {
    for_seeds(0..600, |seed| {
        let (model, count) = random_model(seed);
        let linked = linked_groups(&model, count);
        let mut solver = Solver::new();
        let id = solver.add(model);
        let model = solver.model(id).clone();
        let mut random = SplitMix64(seed + 1);
        let mut kept = cycles(count);
        let mut used = vec![Vec::<u64>::new(); count];
        let mut permitted: Vec<Option<Vec<Vec<u64>>>> = vec![None; count];
        let mut state = 0;
        for _ in 0..40 {
            if random.below(6) == 0 {
                let bits = model.width(model.variables()[0]).bits();
                state = random.below(1 << bits);
            }
            let all = solutions(&model, count, state);
            let mut values = vec![Value::Random; count];
            values.push(Value::Known(state));
            let before = kept.clone();
            let found = call(&mut solver, id, &values, &[true], &mut kept, &mut random);
            let found = found.unwrap();
            assert_eq!(found.is_some(), !all.is_empty(), "seed {seed}");
            // What each group permits now; a change starts its cycles over.
            for group in &linked {
                let now = permitted_by(&model, count, state, group);
                for &v in group {
                    if permitted[v].as_ref() != Some(&now) {
                        used[v].clear();
                        permitted[v] = Some(now.clone());
                    }
                }
            }
            let Some(found) = found else {
                for (cycle, old) in kept.iter().zip(&before) {
                    let same = cycle.permitted == old.permitted;
                    assert!(cycle.used == if same { old.used } else { [0; 4] });
                }
                continue;
            };
            assert!(
                all.contains(&found),
                "seed {seed}: {found:?} is no solution"
            );
            for group in &linked {
                let unused = |s: &[u64]| {
                    group
                        .iter()
                        .filter(|&&v| !used[v].contains(&s[v]))
                        .copied()
                        .collect::<Vec<_>>()
                };
                let chosen = unused(&found);
                for other in &all {
                    let more = unused(other);
                    let contains = chosen.iter().all(|v| more.contains(v));
                    assert!(
                        !(contains && more.len() > chosen.len()),
                        "seed {seed}: {found:?} restarts more than {other:?}"
                    );
                }
                for &v in group {
                    if !chosen.contains(&v) {
                        used[v].clear();
                    }
                    used[v].push(found[v]);
                    let bits = used[v].iter().fold(0u64, |bits, value| bits | 1 << value);
                    assert_eq!(kept[v].used, [bits, 0, 0, 0], "seed {seed}");
                }
            }
        }
    });
}

/// The values of the variables of `group` that satisfy the constraints on them.
fn permitted_by(model: &Model, count: usize, state: u64, group: &[usize]) -> Vec<Vec<u64>> {
    let of_group: Vec<Expr> = model
        .constraints()
        .map(|(_, expr)| expr)
        .filter(|&expr| group.iter().any(|v| reads(model, count, expr).contains(v)))
        .collect();
    let bits = model.width(model.variables()[0]).bits();
    (0..1u64 << (bits * group.len() as u32))
        .map(|combination| {
            (0..group.len() as u32)
                .map(|i| combination >> (i * bits) & ((1 << bits) - 1))
                .collect::<Vec<_>>()
        })
        .filter(|members| {
            let mut values = vec![0; count];
            values.push(state);
            for (&v, &value) in group.iter().zip(members) {
                values[v] = value;
            }
            let results = evaluate_all(model, &values);
            of_group.iter().all(|expr| results[expr.index()] == Some(1))
        })
        .collect()
}

/// The variables other than the state variable that `expr` reads.
fn reads(model: &Model, count: usize, expr: Expr) -> Vec<usize> {
    let mut read = Vec::new();
    let mut pending = vec![expr];
    while let Some(expr) = pending.pop() {
        match *model.node(expr) {
            Node::Variable(number) if number < count => read.push(number),
            ref node => pending.extend(node.operands()),
        }
    }
    read
}

/// The variables that constraints link, directly or through others.
fn linked_groups(model: &Model, count: usize) -> Vec<Vec<usize>> {
    let mut group: Vec<usize> = (0..count).collect();
    for (_, expr) in model.constraints() {
        let read = reads(model, count, expr);
        for &other in read.iter().skip(1) {
            let (one, two) = (group[read[0]], group[other]);
            group
                .iter_mut()
                .filter(|g| **g == two)
                .for_each(|g| *g = one);
        }
    }
    let mut groups = BTreeMap::<usize, Vec<usize>>::new();
    for (variable, &root) in group.iter().enumerate() {
        groups.entry(root).or_default().push(variable);
    }
    groups.into_values().collect()
}

/// `x != y` of 2 bits after three calls have left 3 unused on both sides: each of the
/// six ways to restart one of the two is as likely.
#[test]
fn eligible_solutions_are_equally_likely() {
    let mut builder = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| builder.variable(width(2)).expr());
    let different = builder.not_equal(x, y);
    let block = builder.block();
    builder.constraint(block, different);
    let mut solver = Solver::new();
    let id = solver.add(builder.finish().unwrap());
    let values = [Value::Random; 2];
    let mut random = SplitMix64(1);
    let mut start = cycles(2);
    call(&mut solver, id, &values, &[true], &mut start, &mut random).unwrap();
    for cycle in &mut start {
        cycle.used = [0b0111, 0, 0, 0];
    }
    let mut seen = BTreeMap::new();
    for _ in 0..6000 {
        let mut kept = start.clone();
        let found = call(&mut solver, id, &values, &[true], &mut kept, &mut random);
        *seen.entry(found.unwrap().unwrap()).or_insert(0) += 1;
    }
    assert_eq!(seen.len(), 6, "{seen:?}");
    assert!(seen.values().all(|&n| (850..1150).contains(&n)), "{seen:?}");
}

/// `x < limit`: another limit that permits other values starts over, one that permits
/// the same does not, and a variable that is not random keeps its cycle.
#[test]
fn a_cycle_starts_over_when_other_values_are_permitted() {
    let byte = width(8);
    let mut builder = ModelBuilder::new();
    let x = builder.variable(byte).expr();
    let limit = builder.variable(byte).expr();
    let below = builder.less(x, limit);
    let eight = builder.constant(byte, 8);
    let small = builder.less(x, eight);
    let block = builder.block();
    builder.constraint(block, below);
    let extra = builder.block();
    builder.constraint(extra, small);
    let mut solver = Solver::new();
    let id = solver.add(builder.finish().unwrap());
    let mut random = SplitMix64(7);
    let mut kept = cycles(1);
    let mut draw = |limit, with: bool, random_x: bool, kept: &mut [Cycle]| {
        let x = if random_x {
            Value::Random
        } else {
            Value::Known(1)
        };
        let values = [x, Value::Known(limit)];
        call(&mut solver, id, &values, &[true, with], kept, &mut random)
            .unwrap()
            .map(|values| values[0])
    };
    let used = |kept: &[Cycle]| kept[0].used[0].count_ones();
    draw(4, false, true, &mut kept);
    // `x < 8` permits the same as `x < 4` already does.
    draw(4, true, true, &mut kept);
    assert_eq!(used(&kept), 2);
    let before = kept[0];
    draw(4, false, false, &mut kept);
    assert_eq!(kept[0], before);
    draw(3, false, true, &mut kept);
    assert_eq!(used(&kept), 1);
    // A call without solution counts.
    assert_eq!(draw(0, false, true, &mut kept), None);
    draw(3, false, true, &mut kept);
    assert_eq!(used(&kept), 1);
}

#[test]
fn all_values_of_eight_bits_come_once_in_a_cycle() {
    let mut builder = ModelBuilder::new();
    builder.variable(width(8));
    let mut solver = Solver::new();
    let id = solver.add(builder.finish().unwrap());
    let mut random = SplitMix64(3);
    let mut kept = cycles(1);
    let values = [Value::Random];
    for _ in 0..3 {
        let mut seen: Vec<u64> = (0..256)
            .map(|_| {
                let found = call(&mut solver, id, &values, &[], &mut kept, &mut random);
                found.unwrap().unwrap()[0]
            })
            .collect();
        seen.sort_unstable();
        assert_eq!(seen, (0..256).collect::<Vec<_>>());
    }
}

#[test]
fn linked_variables_up_to_the_limit() {
    let byte = width(8);
    let mut builder = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| builder.variable(byte).expr());
    let one = builder.less(a, b);
    let two = builder.less(b, c);
    let first = builder.block();
    builder.constraint(first, one);
    let second = builder.block();
    builder.constraint(second, two);
    let mut solver = Solver::new();
    let id = solver.add(builder.finish().unwrap());
    let mut random = SplitMix64(5);
    let mut kept = cycles(3);
    let values = [Value::Random; 3];
    let found = call(
        &mut solver,
        id,
        &values,
        &[true, false],
        &mut kept,
        &mut random,
    );
    let found = found.unwrap().unwrap();
    assert!(found[0] < found[1], "{found:?}");
    let before = kept.clone();
    let three = call(
        &mut solver,
        id,
        &values,
        &[true, true],
        &mut kept,
        &mut random,
    );
    assert_eq!(three, Err(SolveError::LimitReached));
    assert_eq!(kept, before);
}

/// A `static randc` variable that two objects of a call have: one variable, one cycle.
#[test]
fn a_linked_variable_has_one_cycle() {
    let mut builder = ModelBuilder::new();
    let shared = builder.variable(width(2)).expr();
    let zero = builder.constant(width(2), 0);
    let holds = builder.not_equal(shared, zero);
    let block = builder.block();
    builder.constraint(block, holds);
    let mut solver = Solver::new();
    let id = solver.add(builder.finish().unwrap());
    let part = |links| Part {
        model: id,
        values: &[Value::Random],
        enabled: &[true],
        links,
    };
    let links = [Link {
        variable: 0,
        part: 0,
        other: 0,
    }];
    let parts = [part(&[]), part(&links)];
    let mut kept = [Cycle {
        part: 1,
        ..Cycle::default()
    }];
    let mut random = SplitMix64(11);
    let mut seen = Vec::new();
    for _ in 0..3 {
        let mut source = || random.next();
        let found = solver.cycle(&parts, &mut kept, &mut source);
        let values = found.unwrap().unwrap().values;
        assert_eq!(values[0], values[1]);
        seen.push(values[0]);
    }
    seen.sort_unstable();
    assert_eq!(seen, [1, 2, 3]);
}

#[test]
fn what_is_not_a_randc_constraint_panics() {
    let mut builder = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| builder.variable(width(2)).expr());
    let below = builder.less(x, y);
    let block = builder.block();
    builder.constraint(block, below);
    let soft = builder.block();
    builder.soft(soft, None, below);
    let mut solver = Solver::new();
    let id = solver.add(builder.finish().unwrap());
    let values = [Value::Random; 2];
    for (enabled, count) in [([true, false], 1), ([true, true], 2)] {
        let called = catch_unwind(AssertUnwindSafe(|| {
            let mut kept = cycles(count);
            let mut random = SplitMix64(0);
            let _ = call(&mut solver, id, &values, &enabled, &mut kept, &mut random);
        }));
        assert!(called.is_err(), "{enabled:?}");
    }
}
