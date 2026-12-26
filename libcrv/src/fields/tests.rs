// SPDX-License-Identifier: MIT

//! Which variables are split, and that a split model has the solutions of the model,
//! each as likely as before.

// `inside` takes a list of ranges, and a list of one range is meant as written.
#![allow(clippy::single_range_in_vec_init)]

use std::collections::BTreeMap;

use super::*;
use crate::cycle::Cycle;
use crate::model::{BlockId, DistItem, DistRange, Per};
use crate::reference::SplitMix64;
use crate::request::{Link, Part};
use crate::solver::{SolveError, Solver};

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width")
}

/// The field of `value` of `bits` bits from `shift` up.
fn read(builder: &mut ModelBuilder, value: Expr, shift: u32, bits: u32) -> Expr {
    let whole = builder.width(value);
    let amount = builder.constant(whole, u64::from(shift));
    let shifted = builder.shift_right(value, amount);
    builder.truncate(shifted, width(bits))
}

/// An 8-bit variable with a field `a` in bits 0 and 1 and a field `b` in bits 3 to 5,
/// where `a` is below `b` and not 0.
fn two_fields() -> (ModelBuilder, BlockId, Expr, Expr) {
    let mut builder = ModelBuilder::new();
    let block = builder.block();
    let packed = builder.variable(width(8)).expr();
    let a = read(&mut builder, packed, 0, 2);
    let b = read(&mut builder, packed, 3, 3);
    let wide = builder.zero_extend(a, width(3));
    let below = builder.less(wide, b);
    builder.constraint(block, below);
    let zero = builder.constant(width(2), 0);
    let is_zero = builder.equal(a, zero);
    let not_zero = builder.not(is_zero);
    builder.constraint(block, not_zero);
    (builder, block, packed, a)
}

fn pieces_of(model: &Model) -> Vec<Vec<(u32, u32)>> {
    let Some(fields) = Fields::of(model) else {
        return Vec::new();
    };
    let pieces = fields.variables.iter().map(|(_, pieces)| {
        let pieces = pieces.iter();
        pieces.map(|p| (p.shift, p.width.bits())).collect()
    });
    pieces.collect()
}

/// How often `draws` calls of `model`, with every variable random, give each solution.
fn counts(model: &Model, draws: usize) -> BTreeMap<Vec<u64>, usize> {
    let mut solver = Solver::new();
    let id = solver.add(model.clone());
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    let part = Part {
        model: id,
        values: &values,
        enabled: &enabled,
        links: &[],
    };
    let mut random = SplitMix64(1);
    let mut counts = BTreeMap::new();
    for _ in 0..draws {
        let solution = solver.solve(&[part], &mut || random.next());
        let solution = solution.expect("no error").expect("a solution");
        assert!(!solution.approximate.any());
        *counts.entry(solution.to_vec()).or_insert(0) += 1;
    }
    counts
}

/// Checks that `counts` of `draws` calls are those of the solutions of `model`, each
/// with the `probability` of its value.
fn check_counts(model: &Model, draws: usize, probability: impl Fn(u64) -> f64) {
    let counts = counts(model, draws);
    let solutions: Vec<u64> = (0..256).filter(|&v| model.accepts(&[v])).collect();
    assert_eq!(counts.len(), solutions.len());
    for value in solutions {
        let mean = draws as f64 * probability(value);
        let count = counts[&vec![value]] as f64;
        assert!(
            (count - mean).abs() < 6.0 * mean.sqrt(),
            "{value}: {count} of {mean}"
        );
    }
}

#[test]
fn fields_and_the_bits_between_them_become_variables() {
    let (builder, ..) = two_fields();
    let model = builder.finish();
    assert_eq!(pieces_of(&model), [[(0, 2), (2, 1), (3, 3), (6, 2)]]);
    let split = Fields::of(&model).expect("split").model;
    assert_eq!(split.variables().len(), 4);
    assert_eq!(split.constraints().count(), model.constraints().count());
}

#[test]
fn solutions_of_a_split_model_are_equally_likely() {
    let (builder, ..) = two_fields();
    // 15 pairs of `a` and `b`, and 3 bits that nothing reads.
    check_counts(&builder.finish(), 60_000, |_| 1.0 / 120.0);
}

#[test]
fn a_distribution_of_a_field_keeps_its_weights() {
    let (mut builder, block, _, a) = two_fields();
    let items: Vec<DistItem> = (1..4)
        .map(|value| {
            let low = builder.constant(width(2), value);
            let weight = builder.constant(width(32), value);
            DistItem {
                range: DistRange::Values { low, high: low },
                weight,
                per: Per::Range,
            }
        })
        .collect();
    builder.dist(block, None, a, &items);
    // `b` has 7 - `a` values above `a`.
    check_counts(&builder.finish(), 60_000, |value| {
        let a = value & 3;
        a as f64 / 6.0 / ((7 - a) * 8) as f64
    });
}

#[test]
fn a_field_that_reaches_past_the_top_reads_zeros_there() {
    let mut builder = ModelBuilder::new();
    let block = builder.block();
    let packed = builder.variable(width(8)).expr();
    let top = read(&mut builder, packed, 6, 4);
    let two = builder.constant(width(4), 2);
    let is_two = builder.equal(top, two);
    builder.constraint(block, is_two);
    let model = builder.finish();
    assert_eq!(pieces_of(&model), [[(0, 6), (6, 2)]]);
    check_counts(&model, 20_000, |_| 1.0 / 64.0);
}

#[test]
fn a_variable_used_as_a_whole_is_not_split() {
    let whole: [fn(&mut ModelBuilder, BlockId, Expr); 4] = [
        |builder, block, packed| {
            let inside = builder.inside(packed, &[0..=200]);
            builder.constraint(block, inside);
        },
        |builder, block, packed| {
            let limit = builder.constant(width(8), 200);
            let below = builder.less(packed, limit);
            builder.constraint(block, below);
        },
        // A field that overlaps `a`.
        |builder, block, packed| {
            let low = read(builder, packed, 1, 2);
            let zero = builder.constant(width(2), 0);
            let is_zero = builder.equal(low, zero);
            builder.constraint(block, is_zero);
        },
        // A shift by what is not a constant.
        |builder, block, packed| {
            let amount = builder.variable(width(8)).expr();
            let shifted = builder.shift_right(packed, amount);
            let low = builder.truncate(shifted, width(1));
            builder.constraint(block, low);
        },
    ];
    for use_whole in whole {
        let (mut builder, block, packed, _) = two_fields();
        use_whole(&mut builder, block, packed);
        assert!(Fields::of(&builder.finish()).is_none());
    }
}

#[test]
fn a_variable_that_is_named_is_not_split() {
    let named: [fn(&mut ModelBuilder, BlockId); 2] = [
        |builder, block| {
            let packed = builder.variable_at(0).expect("the packed variable");
            let other = builder.variable(width(1));
            builder.solve_before(block, &[other], &[packed]);
        },
        |builder, block| {
            let packed = builder.variable_at(0).expect("the packed variable");
            builder.disable_soft(block, None, &[packed]);
        },
    ];
    for name in named {
        let (mut builder, block, ..) = two_fields();
        name(&mut builder, block);
        assert!(Fields::of(&builder.finish()).is_none());
    }
    let mut builder = ModelBuilder::new();
    let block = builder.block();
    let packed = builder.variable_in(width(8), &[0..=9]).expr();
    let low = read(&mut builder, packed, 0, 1);
    builder.constraint(block, low);
    assert!(Fields::of(&builder.finish()).is_none());
}

/// A model of one variable with `bits` bits whose field from `shift` up of 4 bits is
/// `value`.
fn field_is(bits: u32, shift: u32, value: u64) -> Model {
    let mut builder = ModelBuilder::new();
    let block = builder.block();
    let packed = builder.variable(width(bits)).expr();
    let field = read(&mut builder, packed, shift, 4);
    let value = builder.constant(width(4), value);
    let equal = builder.equal(field, value);
    builder.constraint(block, equal);
    builder.finish()
}

#[test]
fn linked_variables_are_split_after_joining() {
    let mut solver = Solver::new();
    let low = solver.add(field_is(12, 0, 5));
    let high = solver.add(field_is(12, 8, 9));
    let part = |model, links| Part {
        model,
        values: &[Value::Random],
        enabled: &[true],
        links,
    };
    let link = [Link {
        variable: 0,
        part: 0,
        other: 0,
    }];
    let mut random = SplitMix64(1);
    let solution = solver.solve(&[part(low, &[]), part(high, &link)], &mut || random.next());
    let solution = solution.expect("no error").expect("a solution");
    assert_eq!(solution.len(), 2);
    assert_eq!(solution[0], solution[1]);
    assert_eq!(solution[0] & 0xf0f, 0x905);
}

#[test]
fn known_and_error_values_are_those_of_the_whole_variable() {
    let model = field_is(12, 4, 7);
    let mut solver = Solver::new();
    let id = solver.add(model);
    let mut call = |value| {
        let part = Part {
            model: id,
            values: &[value],
            enabled: &[true],
            links: &[],
        };
        let mut random = SplitMix64(1);
        let solution = solver.solve(&[part], &mut || random.next());
        solution.map(|solution| solution.map(|solution| solution.to_vec()))
    };
    assert_eq!(call(Value::Known(0xa7c)), Ok(Some(vec![0xa7c])));
    assert_eq!(call(Value::Known(0xa6c)), Ok(None));
    assert!(matches!(
        call(Value::Error),
        Err(SolveError::InvalidConstraint { part: 0, .. })
    ));
}

#[test]
fn a_cycle_takes_the_whole_variable() {
    let mut builder = ModelBuilder::new();
    let block = builder.block();
    let packed = builder.variable(width(4)).expr();
    let low = read(&mut builder, packed, 0, 2);
    let three = builder.constant(width(2), 3);
    let is_three = builder.equal(low, three);
    let not_three = builder.not(is_three);
    builder.constraint(block, not_three);
    let mut solver = Solver::new();
    let id = solver.add(builder.finish());
    let part = Part {
        model: id,
        values: &[Value::Random],
        enabled: &[true],
        links: &[],
    };
    let mut cycles = [Cycle::default()];
    let mut random = SplitMix64(1);
    let mut seen: Vec<u64> = (0..12)
        .map(|_| {
            let solution = solver.cycle(&[part], &mut cycles, &mut || random.next());
            solution.expect("no error").expect("a solution")[0]
        })
        .collect();
    seen.sort_unstable();
    assert_eq!(seen, [0, 1, 2, 4, 5, 6, 8, 9, 10, 12, 13, 14]);
}

/// `r.end inside {[r.start : r.start + 63]}` for the fields of a packed structure:
/// each field is a variable, so the window draws it, exactly and without a miss that
/// matters.
#[test]
fn a_window_between_fields_is_drawn_exactly() {
    let mut builder = ModelBuilder::new();
    let block = builder.block();
    let packed = builder.variable(width(64)).expr();
    let start = read(&mut builder, packed, 0, 32);
    let end = read(&mut builder, packed, 32, 32);
    let above = builder.less_equal(start, end);
    builder.constraint(block, above);
    let most = builder.constant(width(32), 63);
    let last = builder.add(start, most);
    let below = builder.less_equal(end, last);
    builder.constraint(block, below);
    let model = builder.finish();
    let draws = 6_400;
    let mut offsets = [0u32; 64];
    for (solution, count) in counts(&model, draws) {
        let (start, end) = (solution[0] & 0xffff_ffff, solution[0] >> 32);
        assert!(start <= end && end - start <= 63, "{start} {end}");
        offsets[(end - start) as usize] += count as u32;
    }
    // Each offset has about 100 draws, with a standard deviation of 10.
    assert!(
        offsets.iter().all(|&n| (50..=150).contains(&n)),
        "{offsets:?}"
    );
}
