// SPDX-License-Identifier: MIT

//! The rules against [`evaluate`], by enumeration.
//!
//! [`ROWS`] lists every operator with its operand widths and the precision required of
//! its rule. [`Subject::check`] takes the domains of one case, enumerates every
//! combination and checks both directions. The expected answers come from `evaluate`
//! alone.

use std::fmt::Write as _;
use std::thread;

use super::{Domain, backward, forward, with_residues};
use crate::evaluate::evaluate;
use crate::model::{Expr, ModelBuilder, Node};
use crate::set::{MAX_RANGES, Range, Set};
use crate::width::Width;

/// A set with more members is represented by some of them, and is then only checked
/// for soundness.
const ENUMERATED: u128 = 256;

/// What a rule has to do besides losing nothing. Every forward rule is also exact when
/// each operand has one possibility.
enum Precision {
    /// Exact in both directions, undefined included, when every set is plain.
    Connective,
    /// Exact in both directions when every set is plain, the result is defined and the
    /// condition holds for the operands and, going backward, the result.
    Exact(fn(&[Domain], Option<&Set>) -> bool),
    /// A constant times values whose products all fit: backward is exact, and forward
    /// gives the least and greatest product and the low zeros of the constant.
    Product,
    /// Exact in both directions for an index with at most 256 values.
    Table,
    /// The result of plain operands lies between the sum of their least values and the
    /// sum of their greatest, modulo 2^width.
    AddBounds,
    /// The same for a difference.
    SubtractBounds,
    /// Low bits that are known to be 0 in every operand are known to be 0 in the result.
    LowZeros,
    /// Plain operands get exact bounds, in unsigned order, or in signed order.
    OrderBounds { signed: bool },
    /// The known bits are what each bit of the inputs allows.
    KnownBits(fn(bool, bool) -> bool),
    /// Single values are removed from the other operands, and the result is decided by
    /// two equal single values and by disjoint operands.
    Unique,
    /// Bounds of the total from the terms and back, if the total cannot wrap.
    SumBounds,
}

/// An operator under test.
struct Row {
    name: &'static str,
    /// The widths of the operands and of the result, for a base width of 2 to 64.
    widths: fn(u32) -> (Vec<u32>, u32),
    /// Builds the operator from operands of those widths and the width of the result.
    node: fn(&mut ModelBuilder, &[Expr], Width) -> Expr,
    precision: &'static [Precision],
}

fn one(w: u32) -> (Vec<u32>, u32) {
    (vec![w], w)
}

fn two(w: u32) -> (Vec<u32>, u32) {
    (vec![w, w], w)
}

fn three(w: u32) -> (Vec<u32>, u32) {
    (vec![w, w, w], w)
}

fn compared(w: u32) -> (Vec<u32>, u32) {
    (vec![w, w], 1)
}

fn booleans(_: u32) -> (Vec<u32>, u32) {
    (vec![1, 1], 1)
}

/// The operand and result widths of an extension.
fn extended(w: u32) -> (Vec<u32>, u32) {
    let from = if w == 64 { 63 } else { w };
    let to = if w == 64 { 64 } else { w + w.div_ceil(2) };
    (vec![from], to)
}

/// Whether `operand` has a single value `c`, and `holds(c)`.
fn single_that(operand: &Domain, holds: impl Fn(u64) -> bool) -> bool {
    operand.values.as_single().is_some_and(holds)
}

fn either_single(operands: &[Domain], _: Option<&Set>) -> bool {
    operands
        .iter()
        .any(|operand| single_that(operand, |_| true))
}

fn right_single(operands: &[Domain], _: Option<&Set>) -> bool {
    single_that(&operands[1], |_| true)
}

fn any_operands(_: &[Domain], _: Option<&Set>) -> bool {
    true
}

/// The constant and the other operand, if one operand is a single value `c` and `c`
/// times each value of the other fits the width.
fn constant_product(operands: &[Domain]) -> Option<(u64, &Set)> {
    (0..2).find_map(|constant| {
        let c = operands[constant].values.as_single()?;
        let other = &operands[1 - constant].values;
        let largest = u128::from(other.max()?) * u128::from(c);
        (largest <= u128::from(other.width().max_value())).then_some((c, other))
    })
}

/// A node with a fixed table: the entries repeat 1, 6, the largest value and so on.
fn table(m: &mut ModelBuilder, index: Expr, width: Width, count: u64) -> Expr {
    let max = width.max_value();
    let entries: Vec<u64> = (0..count)
        .map(|i| if i % 3 == 2 { max } else { (i * 5 + 1) & max })
        .collect();
    m.table(index, width, &entries)
}

const ROWS: &[Row] = &[
    Row {
        name: "not",
        widths: one,
        node: |m, x, _| m.not(x[0]),
        precision: &[Precision::Exact(any_operands)],
    },
    Row {
        name: "not of a Boolean",
        widths: |_| (vec![1], 1),
        node: |m, x, _| m.not(x[0]),
        precision: &[Precision::Exact(any_operands)],
    },
    Row {
        name: "zero_extend",
        widths: extended,
        node: |m, x, to| m.zero_extend(x[0], to),
        precision: &[Precision::Exact(any_operands)],
    },
    Row {
        name: "sign_extend",
        widths: extended,
        node: |m, x, to| m.sign_extend(x[0], to),
        precision: &[Precision::Exact(any_operands)],
    },
    Row {
        name: "sign_extend from one bit",
        widths: |w| (vec![1], w),
        node: |m, x, to| m.sign_extend(x[0], to),
        precision: &[Precision::Exact(any_operands)],
    },
    Row {
        name: "truncate",
        widths: |w| (vec![(w + 1).min(64)], w.min(63)),
        node: |m, x, to| m.truncate(x[0], to),
        precision: &[Precision::Exact(any_operands)],
    },
    Row {
        name: "count_ones",
        widths: |w| (vec![w], w.ilog2() + 1),
        node: |m, x, to| m.count_ones(x[0], to),
        precision: &[],
    },
    Row {
        name: "count_ones cut to one bit",
        widths: |w| (vec![w], 1),
        node: |m, x, to| m.count_ones(x[0], to),
        precision: &[],
    },
    Row {
        name: "add",
        widths: two,
        node: |m, x, _| m.add(x[0], x[1]),
        precision: &[
            Precision::Exact(either_single),
            Precision::AddBounds,
            Precision::LowZeros,
        ],
    },
    Row {
        name: "subtract",
        widths: two,
        node: |m, x, _| m.subtract(x[0], x[1]),
        precision: &[
            Precision::Exact(either_single),
            Precision::SubtractBounds,
            Precision::LowZeros,
        ],
    },
    Row {
        name: "multiply",
        widths: two,
        node: |m, x, _| m.multiply(x[0], x[1]),
        precision: &[Precision::Product],
    },
    Row {
        name: "divide_unsigned",
        widths: two,
        node: |m, x, _| m.divide_unsigned(x[0], x[1]),
        precision: &[Precision::Exact(right_single)],
    },
    Row {
        name: "remainder_unsigned",
        widths: two,
        node: |m, x, _| m.remainder_unsigned(x[0], x[1]),
        precision: &[Precision::Exact(right_single)],
    },
    Row {
        name: "divide_signed",
        widths: two,
        node: |m, x, _| m.divide_signed(x[0], x[1]),
        precision: &[],
    },
    Row {
        name: "remainder_signed",
        widths: two,
        node: |m, x, _| m.remainder_signed(x[0], x[1]),
        precision: &[],
    },
    Row {
        name: "and",
        widths: two,
        node: |m, x, _| m.and(x[0], x[1]),
        precision: &[
            // A mask of low ones.
            Precision::Exact(|operands, _| {
                operands
                    .iter()
                    .any(|operand| single_that(operand, |c| c & c.wrapping_add(1) == 0))
            }),
            Precision::KnownBits(|a, b| a & b),
        ],
    },
    Row {
        name: "or",
        widths: two,
        node: |m, x, _| m.or(x[0], x[1]),
        precision: &[Precision::KnownBits(|a, b| a | b)],
    },
    Row {
        name: "xor",
        widths: two,
        node: |m, x, _| m.xor(x[0], x[1]),
        precision: &[
            // Zero or all ones.
            Precision::Exact(|operands, _| {
                operands.iter().any(|operand| {
                    let max = operand.values.width().max_value();
                    single_that(operand, |c| c == 0 || c == max)
                })
            }),
            Precision::KnownBits(|a, b| a ^ b),
        ],
    },
    Row {
        name: "shift_left",
        widths: two,
        node: |m, x, _| m.shift_left(x[0], x[1]),
        precision: &[Precision::Exact(right_single)],
    },
    Row {
        name: "shift_right",
        widths: two,
        node: |m, x, _| m.shift_right(x[0], x[1]),
        precision: &[Precision::Exact(right_single)],
    },
    Row {
        name: "shift_right_signed",
        widths: two,
        node: |m, x, _| m.shift_right_signed(x[0], x[1]),
        precision: &[],
    },
    Row {
        name: "concat, wide high part",
        widths: |w| {
            let low = w.div_ceil(2).min(32);
            (vec![w.min(32), low], w.min(32) + low)
        },
        node: |m, x, _| m.concat(x[0], x[1]),
        precision: &[],
    },
    Row {
        name: "concat, wide low part",
        widths: |w| {
            let high = w.div_ceil(2).min(32);
            (vec![high, w.min(32)], high + w.min(32))
        },
        node: |m, x, _| m.concat(x[0], x[1]),
        precision: &[],
    },
    Row {
        name: "equal",
        widths: compared,
        node: |m, x, _| m.equal(x[0], x[1]),
        // Also when both operands must be equal: each gets the intersection.
        precision: &[Precision::Exact(|operands, result| {
            either_single(operands, result)
                || result.is_some_and(|values| values.as_single() == Some(1))
        })],
    },
    Row {
        name: "less",
        widths: compared,
        node: |m, x, _| m.less(x[0], x[1]),
        precision: &[
            Precision::Exact(either_single),
            Precision::OrderBounds { signed: false },
        ],
    },
    Row {
        name: "less_signed",
        widths: compared,
        node: |m, x, _| m.less_signed(x[0], x[1]),
        precision: &[
            Precision::Exact(either_single),
            Precision::OrderBounds { signed: true },
        ],
    },
    Row {
        name: "logical_and",
        widths: booleans,
        node: |m, x, _| m.logical_and(x[0], x[1]),
        precision: &[Precision::Connective],
    },
    Row {
        name: "logical_or",
        widths: booleans,
        node: |m, x, _| m.logical_or(x[0], x[1]),
        precision: &[Precision::Connective],
    },
    Row {
        name: "select",
        widths: |w| (vec![1, w, w], w),
        node: |m, x, _| m.select(x[0], x[1], x[2]),
        precision: &[Precision::Connective],
    },
    Row {
        name: "inside",
        widths: |w| (vec![w], 1),
        node: |m, x, _| {
            let max = m.width(x[0]).max_value();
            m.inside(x[0], &[1..=max / 4 + 1, max - max / 4..=max])
        },
        precision: &[Precision::Exact(any_operands)],
    },
    Row {
        name: "inside no range",
        widths: |w| (vec![w], 1),
        node: |m, x, _| m.inside(x[0], &[]),
        precision: &[Precision::Exact(any_operands)],
    },
    Row {
        name: "table",
        widths: one,
        // Two entries fewer than a small index has values.
        node: |m, x, width| {
            let count = (1 << m.width(x[0]).bits().min(6)) - 2;
            table(m, x[0], width, count)
        },
        precision: &[Precision::Table],
    },
    Row {
        name: "table covering its index",
        widths: |w| (vec![2], w),
        node: |m, x, width| table(m, x[0], width, 4),
        precision: &[Precision::Table],
    },
    Row {
        name: "unique of 2",
        widths: compared,
        node: |m, x, _| m.unique(x),
        precision: &[Precision::Unique],
    },
    Row {
        name: "unique of 3",
        widths: |w| (vec![w, w, w], 1),
        node: |m, x, _| m.unique(x),
        precision: &[Precision::Unique],
    },
    Row {
        name: "sum of 3",
        widths: three,
        node: |m, x, width| m.sum(width, x),
        precision: &[Precision::SumBounds, Precision::LowZeros],
    },
];

/// A row at one base width.
struct Subject {
    row: &'static Row,
    node: Node,
    operand_widths: Vec<Width>,
    width: Width,
    random: Random,
    // Buffers that every case reuses.
    possibilities: Vec<Vec<Option<u64>>>,
    outcomes: Vec<Option<u64>>,
    taken: Vec<Vec<bool>>,
}

/// Prints the case if a rule panics.
struct Case<'a> {
    name: &'static str,
    operands: &'a [Domain],
    result: Option<&'a Domain>,
}

impl Drop for Case<'_> {
    fn drop(&mut self) {
        if thread::panicking() {
            eprintln!("{}", describe(self.name, self.operands, self.result));
        }
    }
}

fn show(domain: &Domain) -> String {
    let set = &domain.values;
    let mut text = format!("w{} {{", set.width().bits());
    for (position, range) in set.ranges().iter().enumerate() {
        let comma = if position == 0 { "" } else { ", " };
        if range.low == range.high {
            write!(text, "{comma}{}", range.low).unwrap();
        } else {
            write!(text, "{comma}{}..={}", range.low, range.high).unwrap();
        }
    }
    text.push('}');
    if !plain(set) {
        write!(text, " zeros {:#b} ones {:#b}", set.zeros(), set.ones()).unwrap();
    }
    if domain.may_be_undefined {
        text.push_str(" or undefined");
    }
    text
}

fn describe(name: &str, operands: &[Domain], result: Option<&Domain>) -> String {
    let mut text = format!("{name}:");
    for (position, operand) in operands.iter().enumerate() {
        write!(text, "\n  operand {position}: {}", show(operand)).unwrap();
    }
    if let Some(result) = result {
        write!(text, "\n  result: {}", show(result)).unwrap();
    }
    text
}

fn show_possibility(possibility: Option<u64>) -> String {
    possibility.map_or("undefined".into(), |value| value.to_string())
}

/// Whether the ranges of `set` contain only members.
fn plain(set: &Set) -> bool {
    let spanned: u128 = set
        .ranges()
        .iter()
        .map(|range| u128::from(range.high - range.low) + 1)
        .sum();
    spanned == set.count()
}

/// The first of `actual`'s possibilities that is not in `expected`, which is sorted.
/// Also `None` if `expected` needs more ranges than a set holds.
fn extra(actual: &Domain, expected: &[Option<u64>]) -> Option<Option<u64>> {
    let values = expected.iter().flatten();
    let runs = 1 + values
        .clone()
        .zip(values.clone().skip(1))
        .filter(|&(&low, &high)| high - low > 1)
        .count();
    if runs > MAX_RANGES {
        return None;
    }
    if actual.may_be_undefined && expected.first() != Some(&None) {
        return Some(None);
    }
    (0..actual.values.count())
        .map(|index| Some(actual.values.nth(index as u64)))
        .find(|value| expected.binary_search(value).is_err())
}

impl Subject {
    fn new(row: &'static Row, base: u32) -> Subject {
        let width = |bits| Width::new(bits).unwrap();
        let (operand_bits, result_bits) = (row.widths)(base);
        let mut m = ModelBuilder::new();
        let operand_widths: Vec<Width> = operand_bits.into_iter().map(width).collect();
        let operands: Vec<Expr> = operand_widths.iter().map(|&w| m.variable(w)).collect();
        let expr = (row.node)(&mut m, &operands, width(result_bits));
        let model = m.finish().unwrap();
        assert!(model.node(expr).operands().eq(operands.iter().copied()));
        assert_eq!(model.width(expr), width(result_bits), "{}", row.name);
        let arity = operands.len();
        Subject {
            row,
            node: model.node(expr).clone(),
            operand_widths,
            width: width(result_bits),
            random: Random(u64::from(base) ^ (row.name.len() as u64) << 32),
            possibilities: vec![Vec::new(); arity],
            outcomes: Vec::new(),
            taken: vec![Vec::new(); arity],
        }
    }

    fn evaluate(&self, combination: &[Option<u64>]) -> Option<u64> {
        // The operands are the variables of the model, so their numbers are positions.
        evaluate(&self.node, self.width, &[], |expr| {
            let position = expr.index();
            (self.operand_widths[position], combination[position])
        })
    }

    /// Collects the possibilities of every operand and the outcome of every
    /// combination. Returns whether all of them are there.
    fn enumerate(&mut self, operands: &[Domain]) -> bool {
        let mut complete = true;
        for (operand, list) in operands.iter().zip(&mut self.possibilities) {
            list.clear();
            complete &= self.random.members(&operand.values, list);
            if operand.may_be_undefined {
                list.push(None);
            }
        }
        let total = self.possibilities.iter().map(Vec::len).product();
        let mut outcomes = std::mem::take(&mut self.outcomes);
        outcomes.clear();
        let mut combination = [None; 4];
        let mut positions = [0; 4];
        for _ in 0..total {
            for (operand, list) in self.possibilities.iter().enumerate() {
                combination[operand] = list[positions[operand]];
            }
            outcomes.push(self.evaluate(&combination[..operands.len()]));
            advance(&mut positions, &self.possibilities);
        }
        self.outcomes = outcomes;
        complete
    }

    /// Checks `forward` on `operands`, and `backward` on them with each of `results`.
    fn check(&mut self, operands: &[Domain], results: &[Domain]) {
        let complete = self.enumerate(operands);
        self.check_forward(operands, complete);
        for result in results {
            self.check_backward(operands, result, complete);
        }
    }

    fn check_forward(&mut self, operands: &[Domain], complete: bool) {
        let name = self.row.name;
        let case = Case {
            name,
            operands,
            result: None,
        };
        let actual = forward(&self.node, self.width, operands);
        let fail = |what: String| -> ! {
            panic!(
                "forward {what}\n{}\n  got: {}",
                describe(name, case.operands, None),
                show(&actual)
            )
        };
        assert_eq!(actual.values.width(), self.width, "{name}: result width");
        if let Some(&lost) = self.outcomes.iter().find(|&&o| !actual.contains(o)) {
            fail(format!("lost the outcome {}", show_possibility(lost)));
        }
        if !complete || self.outcomes.is_empty() {
            return;
        }
        let singles = self.possibilities.iter().all(|list| list.len() == 1);
        let all_plain = operands.iter().all(|operand| plain(&operand.values));
        let exact = singles
            || self.row.precision.iter().any(|precision| match precision {
                Precision::Connective => all_plain,
                Precision::Exact(applies) => all_plain && applies(operands, None),
                Precision::Table => operands[0].values.count() <= 256,
                _ => false,
            });
        if exact {
            let mut expected = self.outcomes.clone();
            expected.sort_unstable();
            expected.dedup();
            if let Some(value) = extra(&actual, &expected) {
                fail(format!("has the extra value {}", show_possibility(value)));
            }
        }
        let values = || operands.iter().map(|operand| &operand.values);
        if values().any(Set::is_empty) {
            return;
        }
        let max = self.width.max_value();
        for precision in self.row.precision {
            match precision {
                Precision::AddBounds | Precision::SubtractBounds if all_plain => {
                    let (a, b) = (&operands[0].values, &operands[1].values);
                    let (a_low, a_high) = (a.min().unwrap(), a.max().unwrap());
                    let (b_low, b_high) = (b.min().unwrap(), b.max().unwrap());
                    let low = if matches!(precision, Precision::AddBounds) {
                        a_low.wrapping_add(b_low) & max
                    } else {
                        a_low.wrapping_sub(b_high) & max
                    };
                    let span = u128::from(a_high - a_low) + u128::from(b_high - b_low);
                    if span >= u128::from(max) {
                        continue;
                    }
                    for range in actual.values.ranges() {
                        let start = u128::from(range.low.wrapping_sub(low) & max);
                        if start + u128::from(range.high - range.low) > span {
                            fail(format!(
                                "has values outside {low} + 0..={span} (mod 2^width)"
                            ));
                        }
                    }
                }
                Precision::Product => {
                    let Some((c, other)) = constant_product(operands) else {
                        continue;
                    };
                    let low = other.min().unwrap() * c;
                    let high = other.max().unwrap() * c;
                    if (actual.values.min(), actual.values.max()) != (Some(low), Some(high)) {
                        fail(format!("should have the bounds {low}..={high}"));
                    }
                    let zeros = c.isolate_lowest_one().saturating_sub(1);
                    if actual.values.zeros() & zeros != zeros {
                        fail(format!("should know the zeros {zeros:#b}"));
                    }
                }
                Precision::LowZeros => {
                    let shared = values().map(|set| set.zeros().trailing_ones()).min();
                    let zeros = u64::MAX.checked_shr(64 - shared.unwrap_or(0)).unwrap_or(0);
                    if !actual.values.is_empty() && actual.values.zeros() & zeros != zeros {
                        fail(format!("should know the zeros {zeros:#b}"));
                    }
                }
                Precision::KnownBits(operator) => {
                    let (a, b) = (&operands[0].values, &operands[1].values);
                    for bit in 0..self.width.bits() {
                        let mask = 1 << bit;
                        let can = |value| {
                            allowed(a, mask)
                                .any(|x| allowed(b, mask).any(|y| operator(x, y) == value))
                        };
                        if !can(true) && actual.values.zeros() & mask == 0 {
                            fail(format!("does not know that bit {bit} is 0"));
                        }
                        if !can(false) && actual.values.ones() & mask == 0 {
                            fail(format!("does not know that bit {bit} is 1"));
                        }
                    }
                }
                Precision::Unique => {
                    let equal_singles = (1..operands.len()).any(|second| {
                        (0..second).any(|first| {
                            let value = operands[first].values.as_single();
                            value.is_some() && value == operands[second].values.as_single()
                        })
                    });
                    if equal_singles && actual.values.contains(1) {
                        fail("can be true with two equal single operands".into());
                    }
                    let disjoint = (1..operands.len()).all(|second| {
                        (0..second).all(|first| {
                            operands[first].values.is_disjoint(&operands[second].values)
                        })
                    });
                    if all_plain && disjoint && actual.values.contains(0) {
                        fail("can be false with disjoint operands".into());
                    }
                }
                Precision::SumBounds => {
                    let least: u128 = values().map(|set| u128::from(set.min().unwrap())).sum();
                    let most: u128 = values().map(|set| u128::from(set.max().unwrap())).sum();
                    if most <= u128::from(max)
                        && (actual.values.min(), actual.values.max())
                            != (Some(least as u64), Some(most as u64))
                    {
                        fail(format!("should have the bounds {least}..={most}"));
                    }
                }
                _ => {}
            }
        }
    }

    fn check_backward(&mut self, operands: &[Domain], result: &Domain, complete: bool) {
        let name = self.row.name;
        let case = Case {
            name,
            operands,
            result: Some(result),
        };
        let mut after = operands.to_vec();
        backward(&self.node, result, &mut after);
        let after = &after;
        let fail = |what: String| -> ! {
            let mut text = describe(name, case.operands, case.result);
            for (position, operand) in after.iter().enumerate() {
                write!(text, "\n  operand {position} after: {}", show(operand)).unwrap();
            }
            panic!("backward {what}\n{text}")
        };

        // Which possibilities are in a combination with an outcome in the result.
        for (taken, list) in self.taken.iter_mut().zip(&self.possibilities) {
            taken.clear();
            taken.resize(list.len(), false);
        }
        let mut positions = [0; 4];
        let mut satisfiable = false;
        for &outcome in &self.outcomes {
            if result.contains(outcome) {
                satisfiable = true;
                for (operand, taken) in self.taken.iter_mut().enumerate() {
                    taken[positions[operand]] = true;
                }
            }
            advance(&mut positions, &self.possibilities);
        }

        for (operand, (before, after)) in operands.iter().zip(after).enumerate() {
            assert_eq!(after.values.width(), before.values.width(), "{name}: width");
            for (&possibility, &taken) in
                self.possibilities[operand].iter().zip(&self.taken[operand])
            {
                if taken && !after.contains(possibility) {
                    fail(format!(
                        "lost {} of operand {operand}",
                        show_possibility(possibility)
                    ));
                }
            }
            // Nothing is added.
            let mut kept = Vec::new();
            self.random.members(&after.values, &mut kept);
            if after.may_be_undefined {
                kept.push(None);
            }
            if let Some(&added) = kept.iter().find(|&&p| !before.contains(p)) {
                fail(format!(
                    "added {} to operand {operand}",
                    show_possibility(added)
                ));
            }
        }
        if !complete {
            return;
        }

        let all_plain =
            operands.iter().all(|operand| plain(&operand.values)) && plain(&result.values);
        let defined = !result.may_be_undefined;
        let exact = self.row.precision.iter().any(|precision| match precision {
            Precision::Connective => all_plain,
            Precision::Exact(applies) => {
                defined && all_plain && applies(operands, Some(&result.values))
            }
            Precision::Product => defined && all_plain && constant_product(operands).is_some(),
            Precision::Table => defined && operands[0].values.count() <= 256,
            _ => false,
        });
        let some_empty = after.iter().any(Domain::is_empty);
        if exact {
            if !satisfiable {
                if !some_empty {
                    fail("leaves every operand nonempty, but nothing satisfies it".into());
                }
                return;
            }
            for (operand, after) in after.iter().enumerate() {
                // The members come in ascending order with undefined last.
                let mut expected: Vec<Option<u64>> = self.possibilities[operand]
                    .iter()
                    .zip(&self.taken[operand])
                    .filter(|&(_, &taken)| taken)
                    .map(|(&possibility, _)| possibility)
                    .collect();
                expected.sort_unstable();
                if let Some(value) = extra(after, &expected) {
                    fail(format!(
                        "keeps the extra {} in operand {operand}",
                        show_possibility(value)
                    ));
                }
            }
        }

        // The remaining requirements are about a defined result and nonempty sets.
        let empty_set = |domain: &Domain| domain.values.is_empty();
        if !defined || empty_set(result) || operands.iter().any(empty_set) {
            return;
        }
        let max = operands[0].values.width().max_value();
        for precision in self.row.precision {
            match *precision {
                Precision::OrderBounds { signed } if all_plain && satisfiable => {
                    let sign = if signed { max ^ (max >> 1) } else { 0 };
                    for (operand, after) in after.iter().enumerate() {
                        // Flipping the sign bit turns signed order into unsigned order.
                        let expected = self.possibilities[operand]
                            .iter()
                            .zip(&self.taken[operand])
                            .filter(|&(_, &taken)| taken)
                            .filter_map(|(&possibility, _)| Some(possibility? ^ sign));
                        let mut kept = Vec::new();
                        self.random.members(&after.values, &mut kept);
                        let actual = kept.iter().flatten().map(|&value| value ^ sign);
                        if (actual.clone().min(), actual.max())
                            != (expected.clone().min(), expected.max())
                        {
                            fail(format!("leaves the bounds of operand {operand} wide"));
                        }
                    }
                }
                Precision::KnownBits(operator) => {
                    let sets = [&operands[0].values, &operands[1].values];
                    for bit in 0..self.width.bits() {
                        let mask = 1 << bit;
                        let fits =
                            |x, y| allowed(&result.values, mask).any(|r| r == operator(x, y));
                        for operand in 0..2 {
                            let can = |value| {
                                allowed(sets[operand], mask).any(|x| {
                                    x == value
                                        && allowed(sets[1 - operand], mask).any(|y| {
                                            if operand == 0 { fits(x, y) } else { fits(y, x) }
                                        })
                                })
                            };
                            let (zero, one) = (can(false), can(true));
                            let set = &after[operand].values;
                            if some_empty || zero == one {
                                continue;
                            }
                            let known = if one { set.ones() } else { set.zeros() };
                            if known & mask == 0 {
                                fail(format!(
                                    "does not know that bit {bit} of operand {operand} is {}",
                                    u8::from(one)
                                ));
                            }
                        }
                    }
                }
                Precision::Unique if result.values.as_single() == Some(1) && !some_empty => {
                    for (single, operand) in operands.iter().enumerate() {
                        let Some(value) = operand.values.as_single() else {
                            continue;
                        };
                        for (other, after) in after.iter().enumerate() {
                            if other != single && after.values.contains(value) {
                                fail(format!("keeps the single {value} in operand {other}"));
                            }
                        }
                    }
                }
                Precision::SumBounds if !some_empty => {
                    let bounds = |domain: &Domain| {
                        let set = &domain.values;
                        (
                            i128::from(set.min().unwrap()),
                            i128::from(set.max().unwrap()),
                        )
                    };
                    let least: i128 = operands.iter().map(|o| bounds(o).0).sum();
                    let most: i128 = operands.iter().map(|o| bounds(o).1).sum();
                    if most > i128::from(max) {
                        continue;
                    }
                    let (result_low, result_high) = bounds(result);
                    for (operand, (before, after)) in operands.iter().zip(after).enumerate() {
                        let (low, high) = bounds(before);
                        let at_least = result_low - (most - high);
                        let at_most = result_high - (least - low);
                        let (new_low, new_high) = bounds(after);
                        if new_low < at_least || new_high > at_most {
                            fail(format!(
                                "should bound operand {operand} by {at_least}..={at_most}"
                            ));
                        }
                    }
                }
                _ => {}
            }
        }
    }

    /// A result to narrow with: mostly one near an outcome of some combination of the
    /// operands, so that something satisfies it.
    fn result(&mut self, operands: &[Domain]) -> Domain {
        let width = self.width;
        let max = width.max_value();
        let mut combination = [None; 4];
        for (value, operand) in combination.iter_mut().zip(operands) {
            let count = operand.values.count();
            if count != 0 {
                let index = u128::from(self.random.next()) % count;
                *value = Some(operand.values.nth(index as u64));
            }
        }
        let outcome = self.evaluate(&combination[..operands.len()]);
        let outcome = outcome.unwrap_or_else(|| self.random.value(width));
        let values = match self.random.below(8) {
            0 | 1 => Set::single(width, outcome),
            2 => Set::range(
                width,
                outcome.saturating_sub(2),
                outcome.saturating_add(2).min(max),
            ),
            3 => Set::range(width, outcome, max),
            4 => Set::range(width, 0, outcome),
            5 => Set::full(width).without(outcome),
            _ => self.random.set(width),
        };
        Domain {
            values,
            may_be_undefined: self.random.below(8) == 0,
        }
    }
}

/// The next combination in the order in which the last operand changes slowest.
fn advance(positions: &mut [usize; 4], possibilities: &[Vec<Option<u64>>]) {
    for (position, list) in positions.iter_mut().zip(possibilities) {
        *position += 1;
        if *position < list.len() {
            return;
        }
        *position = 0;
    }
}

/// What the known bits of `set` allow for the bit `mask`.
fn allowed(set: &Set, mask: u64) -> impl Iterator<Item = bool> {
    let zero = (set.ones() & mask == 0).then_some(false);
    let one = (set.zeros() & mask == 0).then_some(true);
    zero.into_iter().chain(one)
}

/// The splitmix64 generator.
struct Random(u64);

impl Random {
    fn next(&mut self) -> u64 {
        self.0 = self.0.wrapping_add(0x9e37_79b9_7f4a_7c15);
        let mut z = self.0;
        z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
        z ^ (z >> 31)
    }

    fn below(&mut self, bound: u64) -> u64 {
        self.next() % bound
    }

    /// A value of `width`, often one that rules treat specially.
    fn value(&mut self, width: Width) -> u64 {
        let max = width.max_value();
        let sign = max ^ (max >> 1);
        match self.below(10) {
            0 => 0,
            1 => 1,
            2 => max,
            3 => sign,
            4 => sign - 1,
            5 => max >> self.below(u64::from(width.bits())),
            6 => self.below(u64::from(width.bits()) + 2) & max,
            _ => self.next() & max,
        }
    }

    /// A nonempty set: a single value, a few ranges, known bits or both.
    fn set(&mut self, width: Width) -> Set {
        loop {
            let kind = self.below(10);
            let set = match kind {
                0..=2 => Set::single(width, self.value(width)),
                3..=6 => {
                    let count = 1 + self.below(3);
                    let ranges: Vec<Range> = (0..count)
                        .map(|_| {
                            let (a, b) = (self.value(width), self.value(width));
                            Range {
                                low: a.min(b),
                                high: a.max(b),
                            }
                        })
                        .collect();
                    Set::from_ranges(width, ranges)
                }
                7..=8 => {
                    // Each bit is known with probability one half.
                    let known = self.next() & width.max_value();
                    let ones = self.next() & known;
                    let bits = Set::from_bits(width, known & !ones, ones);
                    if kind == 7 {
                        bits
                    } else {
                        let (a, b) = (self.value(width), self.value(width));
                        bits.intersect(&Set::range(width, a.min(b), a.max(b)))
                    }
                }
                _ => Set::full(width),
            };
            if !set.is_empty() {
                return set;
            }
        }
    }

    /// Adds the members of `set` to `list`, or some of them if there are more than
    /// [`ENUMERATED`]. Returns whether all were added.
    fn members(&mut self, set: &Set, list: &mut Vec<Option<u64>>) -> bool {
        let count = set.count();
        if count <= ENUMERATED {
            list.extend((0..count as u64).map(|index| Some(set.nth(index))));
            return true;
        }
        let max = set.width().max_value();
        let sign = max ^ (max >> 1);
        let ends = set.ranges().iter().flat_map(|range| {
            [
                range.low,
                range.low.saturating_add(1),
                range.high.saturating_sub(1),
                range.high,
            ]
        });
        let special = [0, 1, 2, 63, 64, sign - 1, sign, max - 1, max];
        let random = std::iter::repeat_with(|| set.nth((u128::from(self.next()) % count) as u64));
        let mut some: Vec<u64> = ends
            .chain(special)
            .filter(|&value| set.contains(value))
            .chain(random.take(6))
            .collect();
        some.sort_unstable();
        some.dedup();
        list.extend(some.into_iter().map(Some));
        false
    }
}

/// Runs `test` for every row at base width `base`, one thread for each.
fn for_each_row(base: u32, test: impl Fn(Subject) + Sync) {
    thread::scope(|scope| {
        for row in ROWS {
            let test = &test;
            thread::Builder::new()
                .name(row.name.into())
                .spawn_scoped(scope, move || test(Subject::new(row, base)))
                .unwrap();
        }
    });
}

/// Every set of a width of at most 3 bits, the empty one first.
fn all_sets(width: Width) -> Vec<Set> {
    let values = width.max_value() + 1;
    (0..1u64 << values)
        .map(|members| {
            let ranges = (0..values)
                .filter(|value| members >> value & 1 != 0)
                .map(|value| Range {
                    low: value,
                    high: value,
                });
            Set::from_ranges(width, ranges)
        })
        .collect()
}

/// Calls `visit` with every choice of one domain from each list.
fn product(lists: &[Vec<Domain>], mut visit: impl FnMut(&[Domain])) {
    let mut chosen: Vec<Domain> = lists.iter().map(|list| list[0].clone()).collect();
    let total: usize = lists.iter().map(Vec::len).product();
    for mut number in 0..total {
        for (slot, list) in chosen.iter_mut().zip(lists) {
            slot.clone_from(&list[number % list.len()]);
            number /= list.len();
        }
        visit(&chosen);
    }
}

#[test]
fn every_domain_at_width_2() {
    fn all_domains(width: Width) -> Vec<Domain> {
        let sets = all_sets(width).into_iter();
        sets.flat_map(|values| {
            [false, true].map(|may_be_undefined| Domain {
                values: values.clone(),
                may_be_undefined,
            })
        })
        .collect()
    }
    for_each_row(2, |mut subject| {
        let operands: Vec<_> = subject
            .operand_widths
            .iter()
            .map(|&w| all_domains(w))
            .collect();
        let results = all_domains(subject.width);
        product(&operands, |operands| subject.check(operands, &results));
    });
}

#[test]
fn every_pair_of_sets_at_width_3() {
    for_each_row(3, |mut subject| {
        let operands: Vec<Vec<Domain>> = subject
            .operand_widths
            .iter()
            .map(|&w| {
                all_sets(w)
                    .into_iter()
                    .skip(1)
                    .map(Domain::defined)
                    .collect()
            })
            .collect();
        let total: usize = operands.iter().map(Vec::len).product();
        // Few operand tuples leave time for more results each.
        let count = if total <= 512 { 64 } else { 3 };
        let mut results = Vec::new();
        let mut check = |operands: &[Domain]| {
            results.clear();
            results.extend((0..count).map(|_| subject.result(operands)));
            subject.check(operands, &results);
        };
        if total <= 1 << 16 {
            product(&operands, check);
        } else {
            let mut random = Random(total as u64);
            for _ in 0..20_000 {
                let chosen: Vec<Domain> = operands
                    .iter()
                    .map(|list| list[random.below(list.len() as u64) as usize].clone())
                    .collect();
                check(&chosen);
            }
        }
    });
}

#[test]
fn random_domains_at_widths_5_and_6() {
    for base in [5, 6] {
        for_each_row(base, |mut subject| {
            let cases = match subject.operand_widths.len() {
                1 => 1500,
                2 => 800,
                _ => 80,
            };
            let mut random = Random(u64::from(base));
            for _ in 0..cases {
                let operands: Vec<Domain> = subject
                    .operand_widths
                    .iter()
                    .map(|&w| Domain {
                        values: random.set(w),
                        may_be_undefined: random.below(8) == 0,
                    })
                    .collect();
                let results: [Domain; 4] = std::array::from_fn(|_| subject.result(&operands));
                subject.check(&operands, &results);
            }
        });
    }
}

/// Sets around the places where arithmetic on `width` bits wraps or changes sign, and
/// around the shift amounts 63 and 64.
fn edge_domains(width: Width) -> Vec<Domain> {
    let max = width.max_value();
    let sign = max ^ (max >> 1);
    let range = |low: u64, high: u64| Set::range(width, low.min(max), high.min(max));
    let mut values: Vec<u64> = [
        0,
        1,
        2,
        3,
        63,
        64,
        65,
        sign.wrapping_sub(1),
        sign,
        max - 1,
        max,
    ]
    .into_iter()
    .filter(|&value| value <= max)
    .collect();
    values.sort_unstable();
    values.dedup();
    let mut sets: Vec<Set> = values.into_iter().map(|v| Set::single(width, v)).collect();
    if width.bits() > 1 {
        let ends = [(0, 1), (max - 1, max)].map(|(low, high)| Range { low, high });
        sets.extend([
            range(0, 3),
            range(max.saturating_sub(3), max),
            range(sign.saturating_sub(2), sign.saturating_add(2)),
            range(62, 66),
            range(u64::from(u32::MAX) - 1, u64::from(u32::MAX) + 3),
            Set::from_ranges(width, ends),
            Set::from_bits(width, 1, 0),
            Set::from_bits(width, 0, sign),
            Set::full(width),
        ]);
    }
    sets.into_iter().map(Domain::defined).collect()
}

#[test]
fn edges_at_width_64() {
    for_each_row(64, |mut subject| {
        let operands: Vec<_> = subject
            .operand_widths
            .iter()
            .map(|&w| edge_domains(w))
            .collect();
        let full = Domain::defined(Set::full(subject.width));
        let mut results = Vec::new();
        product(&operands, |operands| {
            results.clear();
            results.push(full.clone());
            results.extend((0..6).map(|_| subject.result(operands)));
            subject.check(operands, &results);
        });
    });
}

/// The row of `name`, at base width `base`.
fn subject(name: &str, base: u32) -> Subject {
    let row = ROWS.iter().find(|row| row.name == name).unwrap();
    Subject::new(row, base)
}

/// A plain set of at most three ranges of up to 40 values below `bound`, spread apart.
fn sparse(random: &mut Random, width: Width, bound: u64) -> Set {
    let ranges: Vec<Range> = (0..1 + random.below(3))
        .map(|_| {
            let low = random.below(bound);
            let high = low.saturating_add(random.below(40)).min(bound - 1);
            Range { low, high }
        })
        .collect();
    Set::from_ranges(width, ranges)
}

#[test]
fn remainder_by_a_power_of_two() {
    let mut random = Random(1);
    for bits in [3, 6, 7, 8, 32, 63] {
        let mut subject = subject("remainder_unsigned", bits);
        let width = Width::new(bits).unwrap();
        for power in 0..bits.min(12) {
            let divisor = Set::single(width, 1 << power);
            for case in 0..40 {
                // Small widths hold dense sets as well as sparse ones.
                let dividend = if bits <= 8 && case % 2 == 0 {
                    random.set(width)
                } else {
                    sparse(&mut random, width, width.max_value())
                };
                let operands = [Domain::defined(dividend), Domain::defined(divisor.clone())];
                let results: [Domain; 4] = std::array::from_fn(|_| {
                    Domain::defined(sparse(&mut random, width, 1 << power))
                });
                subject.check(&operands, &results);
            }
        }
    }
}

#[test]
fn multiples_of_64_among_all_values_of_width_32() {
    let width = Width::new(32).unwrap();
    let mut operands = [Set::full(width), Set::single(width, 64)].map(Domain::defined);
    let result = Domain::defined(Set::single(width, 0));
    backward(
        &subject("remainder_unsigned", 32).node,
        &result,
        &mut operands,
    );
    let dividend = &operands[0].values;
    assert_eq!(dividend.count(), 1 << 26);
    assert_eq!(dividend.zeros(), 63);
}

/// 30 to 64 ranges that do not touch, or any set if the width has no room for them.
fn separated(random: &mut Random, width: Width) -> Set {
    if width.bits() < 7 {
        return random.set(width);
    }
    let count = 30 + random.below(35);
    // One range in each slot, which ends before the next one starts.
    let slot = (width.max_value() + 1) / count;
    let ranges = (0..count).map(|index| {
        let (a, b) = (random.below(slot - 1), random.below(slot - 1));
        Range {
            low: index * slot + a.min(b),
            high: index * slot + a.max(b),
        }
    });
    Set::from_ranges(width, ranges.collect::<Vec<_>>())
}

/// With many ranges, sets are merged and rules take their shortcuts. Backward still only removes,
/// and loses nothing.
#[test]
fn backward_with_many_ranges() {
    for base in 10..=12 {
        for_each_row(base, |subject| {
            let mut random = Random(u64::from(base));
            for _ in 0..12 {
                let operands: Vec<Domain> = subject
                    .operand_widths
                    .iter()
                    .map(|&width| Domain::defined(separated(&mut random, width)))
                    .collect();
                let result = Domain::defined(separated(&mut random, subject.width));
                let mut after = operands.clone();
                backward(&subject.node, &result, &mut after);
                for (before, after) in operands.iter().zip(&after) {
                    let count = after.values.count() as u64;
                    let added = (0..count)
                        .map(|index| after.values.nth(index))
                        .find(|&value| !before.values.contains(value));
                    assert_eq!(added, None, "{}: added", subject.row.name);
                    assert!(!after.may_be_undefined, "{}", subject.row.name);
                }
                for sample in 0..3000 {
                    let mut combination = [None; 4];
                    for (value, operand) in combination.iter_mut().zip(&operands) {
                        let index = random.below(operand.values.count() as u64);
                        *value = Some(operand.values.nth(index));
                    }
                    // Random operands are rarely equal, so make them so in every other sample.
                    if sample % 2 == 0 {
                        for position in 1..operands.len() {
                            if operands[position].values.contains(combination[0].unwrap()) {
                                combination[position] = combination[0];
                            }
                        }
                    }
                    let combination = &combination[..operands.len()];
                    let outcome = subject.evaluate(combination);
                    if result.contains(outcome) {
                        for (&value, after) in combination.iter().zip(&after) {
                            assert!(
                                after.contains(value),
                                "{}: lost {value:?}",
                                subject.row.name
                            );
                        }
                    }
                }
            }
        });
    }
}

/// Both the exact answer and the one for too many pieces lose nothing, and for a plain set
/// they have exact bounds.
#[test]
fn members_with_residues() {
    let mut random = Random(2);
    let width = Width::new(12).unwrap();
    for case in 0..2000 {
        let set = if case % 2 == 0 {
            random.set(width)
        } else {
            separated(&mut random, width)
        };
        let period = 1 + random.below(if case % 4 < 2 { 16 } else { 5000 });
        let residues = sparse(&mut random, width, period.min(width.max_value()));
        let kept = with_residues(&set, period, residues.ranges());
        let exact: Vec<u64> = (0..=width.max_value())
            .filter(|&value| set.contains(value) && residues.contains(value % period))
            .collect();
        assert!(
            exact.iter().all(|&value| kept.contains(value)),
            "{set:?} {period}"
        );
        assert!(kept.is_subset(&set), "{set:?} {period}");
        if plain(&set) {
            let bounds = (exact.first().copied(), exact.last().copied());
            assert_eq!((kept.min(), kept.max()), bounds, "{set:?} {period}");
        }
    }
}
