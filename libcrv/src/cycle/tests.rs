// SPDX-License-Identifier: MIT

//! [`Solver::cycle`] against the rule applied to the enumeration of all values.

// `variable_in` takes a list of ranges, and a list of one range is meant as written.
#![allow(clippy::single_range_in_vec_init)]

use std::collections::BTreeMap;

use super::*;
use crate::model::{DistItem, DistRange, Expr, ModelBuilder, Per};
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
    (builder.finish(), count)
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
                    let same = cycle.state.permitted == old.state.permitted;
                    assert!(cycle.state.used == if same { old.state.used } else { [0; 4] });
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
                    assert_eq!(kept[v].state.used, [bits, 0, 0, 0], "seed {seed}");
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
    let id = solver.add(builder.finish());
    let values = [Value::Random; 2];
    let mut random = SplitMix64(1);
    let mut start = cycles(2);
    call(&mut solver, id, &values, &[true], &mut start, &mut random).unwrap();
    for cycle in &mut start {
        cycle.state.used = [0b0111, 0, 0, 0];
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
    let id = solver.add(builder.finish());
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
    let used = |kept: &[Cycle]| kept[0].state.used[0].count_ones();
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
    let id = solver.add(builder.finish());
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
    let id = solver.add(builder.finish());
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
    let id = solver.add(builder.finish());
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

/// A constraint that reads a `rand` variable, whatever its value, is soft or has a
/// distribution takes no part; with `rand_mode` 0 the variable is a constant.
#[test]
fn constraints_that_take_no_part_are_skipped() {
    let two = width(2);
    let mut builder = ModelBuilder::new();
    let y = builder.variable(two).expr();
    let x = builder.variable(two).expr();
    let three = builder.constant(two, 3);
    let one = builder.constant(two, 1);
    let below = builder.less(y, three);
    let above = builder.less(y, x);
    let both = builder.logical_and(below, above);
    let block = builder.block();
    builder.constraint(block, both);
    let soft = builder.block();
    let is_one = builder.equal(y, one);
    builder.soft(soft, None, is_one);
    let dist = builder.block();
    let item = DistItem {
        range: DistRange::Values {
            low: one,
            high: one,
        },
        weight: one,
        per: Per::Value,
    };
    builder.dist(dist, None, y, &[item]);
    let mut solver = Solver::new();
    let id = solver.add(builder.finish());
    let mut random = SplitMix64(9);
    let mut draw = |x: Value, kept: &mut [Cycle]| {
        let values = [Value::Random, x];
        let mut seen: Vec<u64> = (0..4)
            .filter_map(|_| {
                let found = call(&mut solver, id, &values, &[true; 3], kept, &mut random);
                found.unwrap().map(|values| values[0])
            })
            .collect();
        seen.sort_unstable();
        seen
    };
    let mut kept = cycles(1);
    assert_eq!(draw(Value::Random, &mut kept), [0, 1, 2, 3]);
    assert_eq!(kept[0].state.permitted, 0);
    let seen = draw(Value::Known(3), &mut kept);
    assert!(seen.iter().all(|&y| y < 3), "{seen:?}");
    assert_ne!(kept[0].state.permitted, 0);
}

/// No `randc` variable advances if one of them has no permitted value.
#[test]
fn a_call_without_solution_advances_no_cycle() {
    for bits in [2, 16] {
        let mut builder = ModelBuilder::new();
        let x = builder.variable(width(bits)).expr();
        let y = builder.variable(width(bits)).expr();
        let limit = builder.variable(width(bits)).expr();
        let below = builder.less(x, limit);
        let block = builder.block();
        builder.constraint(block, below);
        let _ = y;
        let mut solver = Solver::new();
        let id = solver.add(builder.finish());
        let mut random = SplitMix64(2);
        let mut kept = cycles(2);
        let mut values = [Value::Random, Value::Random, Value::Known(3)];
        call(&mut solver, id, &values, &[true], &mut kept, &mut random).unwrap();
        let before = kept[1];
        values[2] = Value::Known(0);
        let found = call(&mut solver, id, &values, &[true], &mut kept, &mut random);
        assert_eq!(found, Ok(None));
        assert_eq!(kept[1], before, "{bits} bits");
        assert_eq!(kept[0].state.used, [0; 4]);
    }
}

/// A variable without constraints: [`CycleState::next`] does what the call does, from
/// the same words, and a cycle has every declared value once.
#[test]
fn the_seed_fixes_the_order_of_a_cycle() {
    for (bits, declared) in [
        (4, None),
        (9, None),
        (12, None),
        (32, Some([3..=4, 100..=100])),
        (32, Some([0..=200, 1000..=1299])),
    ] {
        let mut builder = ModelBuilder::new();
        let ranges = declared
            .clone()
            .map_or(vec![0..=(1 << bits) - 1], Vec::from);
        match declared {
            Some(_) => builder.variable_in(width(bits), &ranges),
            None => builder.variable(width(bits)),
        };
        let all: Vec<u64> = ranges.into_iter().flatten().collect();
        let count = all.len() as u64;
        let mut solver = Solver::new();
        let id = solver.add(builder.finish());
        let (mut one, mut two) = (SplitMix64(17), SplitMix64(17));
        let mut kept = cycles(1);
        let mut alone = CycleState::default();
        for _ in 0..3 {
            let mut seen = Vec::new();
            for _ in 0..count {
                let found = call(&mut solver, id, &[Value::Random], &[], &mut kept, &mut one);
                let value = found.unwrap().unwrap()[0];
                let ordinal = alone.next(count, &mut || two.next());
                assert_eq!(value, all[ordinal as usize]);
                assert_eq!(kept[0].state, alone);
                seen.push(value);
            }
            seen.sort_unstable();
            assert_eq!(seen, all);
        }
        // One word for each cycle.
        assert_eq!(one.0, two.0);
        assert_eq!(
            one.0,
            SplitMix64(17).0.wrapping_add(GOLDEN_STEP.wrapping_mul(3))
        );
    }
    // A later seed of the source does not change the order of a cycle.
    let mut first = CycleState::default();
    let mut words = SplitMix64(5);
    first.next(100, &mut || words.next());
    let mut second = first;
    let mut other = SplitMix64(6);
    for _ in 1..100 {
        assert_eq!(
            first.next(100, &mut || words.next()),
            second.next(100, &mut || other.next())
        );
    }
}

/// The step of the state of [`SplitMix64`].
const GOLDEN_STEP: u64 = 0x9E37_79B9_7F4A_7C15;

#[test]
fn permute_is_a_permutation() {
    for count in 1..=600 {
        for seed in [0, 1, 0x1234_5678_9abc_def0, u64::MAX] {
            let mut seen: Vec<u64> = (0..count).map(|at| permute(seed, count, at)).collect();
            seen.sort_unstable();
            assert_eq!(seen, (0..count).collect::<Vec<_>>(), "{count} {seed}");
        }
    }
}

/// A random constraint on `x` of comparisons with constants, of which some are no list
/// of ranges.
fn random_condition(
    builder: &mut ModelBuilder,
    random: &mut SplitMix64,
    x: Expr,
    depth: u32,
) -> Expr {
    let bits = builder.width(x);
    let constant = |builder: &mut ModelBuilder, random: &mut SplitMix64| {
        builder.constant(bits, random.below(bits.max_value() + 1))
    };
    if depth > 0 && random.below(2) == 0 {
        let one = random_condition(builder, random, x, depth - 1);
        let two = random_condition(builder, random, x, depth - 1);
        return match random.below(5) {
            0 => builder.logical_and(one, two),
            1 => builder.logical_or(one, two),
            2 => builder.logical_not(one),
            3 => builder.implies(one, two),
            _ => {
                let three = random_condition(builder, random, x, 0);
                builder.select(one, two, three)
            }
        };
    }
    let k = constant(builder, random);
    match random.below(13) {
        0 => builder.equal(x, k),
        1 => builder.not_equal(k, x),
        2 => builder.less(x, k),
        3 => builder.less(k, x),
        4 => builder.less_equal_signed(x, k),
        5 => builder.less_signed(k, x),
        6 => builder.less_signed(x, k),
        7 => {
            let low = random.below(bits.max_value());
            let ranges = [0..=random.below(20), low..=bits.max_value().min(low + 99)];
            builder.inside(x, &ranges)
        }
        // Bits of a slice, a mask and a remainder.
        10 => {
            let at = builder.constant(bits, random.below(u64::from(bits.bits())));
            let high = builder.shift_right(x, at);
            let narrow = width(1 + random.below(4) as u32);
            let slice = builder.truncate(high, narrow);
            if random.below(3) == 0 && narrow.bits() == 1 {
                return slice;
            }
            let wanted = builder.constant(narrow, random.below(narrow.max_value() + 1));
            builder.equal(slice, wanted)
        }
        11 => {
            let mask = builder.constant(bits, random.below(bits.max_value() + 1));
            let low = builder.and(x, mask);
            builder.equal(k, low)
        }
        12 => {
            let by = builder.constant(bits, 1 << random.below(5));
            let low = builder.remainder_unsigned(x, by);
            let wanted = builder.constant(bits, random.below(8));
            builder.equal(low, wanted)
        }
        // Alignment, checked value by value.
        _ => {
            let mask = builder.constant(bits, random.below(4));
            let low = builder.and(x, mask);
            let zero = builder.constant(bits, 0);
            builder.equal(low, zero)
        }
    }
}

/// A variable of 10 bits: a cycle has exactly the values that the constraints permit.
#[test]
fn a_cycle_of_a_wide_variable_has_the_permitted_values() {
    for_seeds(0..400, |seed| {
        let mut random = SplitMix64(seed);
        let mut builder = ModelBuilder::new();
        let x = builder.variable(width(10)).expr();
        let block = builder.block();
        for _ in 0..1 + random.below(2) {
            let condition = random_condition(&mut builder, &mut random, x, 3);
            builder.constraint(block, condition);
        }
        let model = builder.finish();
        let permitted: Vec<u64> = (0..1024).filter(|&v| model.accepts(&[v])).collect();
        let mut solver = Solver::new();
        let id = solver.add(model);
        let mut kept = cycles(1);
        for _ in 0..2 {
            let mut seen: Vec<u64> = (0..permitted.len().max(1))
                .filter_map(|_| {
                    let values = [Value::Random];
                    let found = call(&mut solver, id, &values, &[true], &mut kept, &mut random);
                    found.unwrap().map(|values| values[0])
                })
                .collect();
            seen.sort_unstable();
            assert_eq!(seen, permitted, "seed {seed}");
        }
        if permitted.len() < 1024 {
            assert_ne!(kept[0].state.permitted, 0, "seed {seed}");
        }
    });
}

/// 32 bits: a range is found without a walk, a change of what is permitted starts over
/// and the same set does not, and values that are too rare end the call.
#[test]
fn wide_variables_up_to_the_limit_of_the_walk() {
    let word = width(32);
    let mut builder = ModelBuilder::new();
    let x = builder.variable(word).expr();
    let limit = builder.variable(word).expr();
    let below = builder.less(x, limit);
    let ranges = builder.block();
    builder.constraint(ranges, below);
    let five = builder.constant(word, 5);
    let flipped = builder.xor(x, five);
    let never = builder.equal(flipped, x);
    let rare = builder.block();
    builder.constraint(rare, never);
    let mut solver = Solver::new();
    let id = solver.add(builder.finish());
    let mut random = SplitMix64(4);
    let mut kept = cycles(1);
    let mut draw = |limit, rare, kept: &mut [Cycle]| {
        let values = [Value::Random, Value::Known(limit)];
        call(&mut solver, id, &values, &[true, rare], kept, &mut random)
            .map(|found| found.map(|values| values[0]))
    };
    let mut seen: Vec<u64> = (0..5)
        .map(|_| draw(5, false, &mut kept).unwrap().unwrap())
        .collect();
    seen.sort_unstable();
    assert_eq!(seen, [0, 1, 2, 3, 4]);
    draw(5, false, &mut kept).unwrap();
    let before = kept[0];
    assert_eq!(before.state.used[0], 1);
    assert_eq!(
        draw(u32::MAX.into(), true, &mut kept),
        Err(SolveError::LimitReached)
    );
    assert_eq!(kept[0], before);
    assert_eq!(draw(0, false, &mut kept), Ok(None));
    assert_ne!(kept[0].state.permitted, before.state.permitted);
    assert_eq!(draw(3, true, &mut kept), Ok(None));
}

/// Two halves that touch are all values: the cycle is that of a variable without
/// constraints.
#[test]
fn ranges_that_cover_all_values_are_no_restriction() {
    let word = width(32);
    let mut builder = ModelBuilder::new();
    let x = builder.variable(word).expr();
    let k = builder.variable(word).expr();
    let below = builder.less(x, k);
    let rest = builder.less_equal(k, x);
    let either = builder.logical_or(below, rest);
    let block = builder.block();
    builder.constraint(block, either);
    let mut solver = Solver::new();
    let id = solver.add(builder.finish());
    let mut random = SplitMix64(8);
    let mut kept = cycles(1);
    let values = [Value::Random, Value::Known(1000)];
    call(&mut solver, id, &values, &[true], &mut kept, &mut random).unwrap();
    assert_eq!(kept[0].state.permitted, 0);
}

/// Few bits are fixed out of 32: the permitted values are found without a walk.
#[test]
fn a_cycle_of_a_wide_variable_with_fixed_bits() {
    let word = width(32);
    let mut builder = ModelBuilder::new();
    let x = builder.variable(word).expr();
    let low = builder.truncate(x, width(16));
    let wanted = builder.constant(width(16), 0x1234);
    let equal = builder.equal(low, wanted);
    let block = builder.block();
    builder.constraint(block, equal);
    let mut solver = Solver::new();
    let id = solver.add(builder.finish());
    let mut random = SplitMix64(21);
    let mut kept = cycles(1);
    let mut seen = std::collections::BTreeSet::new();
    for _ in 0..2000 {
        let values = [Value::Random];
        let found = call(&mut solver, id, &values, &[true], &mut kept, &mut random);
        let value = found.unwrap().unwrap()[0];
        assert_eq!(value & 0xffff, 0x1234);
        assert!(seen.insert(value), "{value} comes again");
    }
    assert_eq!(kept[0].state.used[0], 2000);
}
