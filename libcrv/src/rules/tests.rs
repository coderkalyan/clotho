// SPDX-License-Identifier: MIT

//! The rules against [`evaluate`], by enumeration.
//!
//! [`ROWS`] lists every operator with its operand widths and what its rule has to do
//! besides losing nothing. [`Subject::check`] takes the domains of one case, enumerates
//! their combinations and checks both directions. The expected answers come from
//! `evaluate` alone.

use std::collections::{BTreeMap, BTreeSet};
use std::thread;

use super::{Domain, backward, cost, forward, inverse, is_invertible, lost_bits};
use crate::evaluate::evaluate;
use crate::model::{BinaryOperator, Expr, ModelBuilder, Node};
use crate::set::{MAX_RANGES, Range, Set};
use crate::width::Width;

/// Cases with more combinations than this are checked for soundness only, on some of
/// the members of each operand.
const ENUMERATED: u128 = 1 << 18;

/// One direction of one case, with the answer that enumeration gives.
struct Case<'a> {
    node: &'a Node,
    operands: &'a [Domain],
    /// The result that is narrowed with; `None` going forward.
    result: Option<&'a Domain>,
    /// What the rule gave: the result going forward, the operands going backward.
    got: &'a [Domain],
    /// The possibilities that each of `got` should have if it is exact, ascending with
    /// undefined first. Empty going backward if nothing satisfies the result.
    expected: &'a [Vec<Option<u64>>],
    /// Whether every combination was enumerated, as `expected` needs.
    complete: bool,
}

/// What a rule has to do besides losing nothing: `Some` says what it did not do. Every
/// forward rule is also exact when each operand has one possibility.
type Precision = fn(&Case) -> Option<String>;

impl Case<'_> {
    /// Whether the ranges of the operands, and of the result, contain only members.
    fn plain(&self) -> bool {
        self.operands
            .iter()
            .chain(self.result)
            .all(|domain| plain(&domain.values))
    }

    fn defined(&self) -> bool {
        self.result.is_none_or(|result| !result.may_be_undefined)
    }

    /// Whether there are values to narrow: a defined result, and no empty set.
    fn has_values(&self) -> bool {
        self.defined()
            && self
                .operands
                .iter()
                .chain(self.result)
                .all(|domain| !domain.values.is_empty())
    }

    fn single(&self, position: usize) -> Option<u64> {
        self.operands[position].values.as_single()
    }

    /// The result that is narrowed with, if it has a single value.
    fn single_result(&self) -> Option<u64> {
        self.result?.values.as_single()
    }

    fn some_emptied(&self) -> bool {
        self.result.is_some() && self.got.iter().any(Domain::is_empty)
    }

    /// Every possibility of `got` is expected. Not required if the expected ones need
    /// more ranges than a set holds.
    fn exact(&self) -> Option<String> {
        if !self.complete {
            return None;
        }
        if self.expected[0].is_empty() {
            let kept = self.result.is_some() && !self.some_emptied();
            return kept.then(|| "nothing satisfies it, but no operand is empty".into());
        }
        let mut pairs = self.got.iter().zip(self.expected);
        pairs.find_map(|(got, expected)| {
            let values = expected.iter().flatten();
            let gaps = values.clone().zip(values.skip(1));
            if gaps.filter(|&(low, high)| high - low > 1).count() >= MAX_RANGES {
                return None;
            }
            let extra = members(&got.values).map(Some);
            let mut extra = extra.chain(got.may_be_undefined.then_some(None));
            let extra = extra.find(|value| expected.binary_search(value).is_err())?;
            Some(format!("extra {extra:?} in {}", show(got)))
        })
    }

    /// Exact if every set is plain, the result is defined and `condition` holds.
    fn exact_if(&self, condition: bool) -> Option<String> {
        (condition && self.defined() && self.plain()).then(|| self.exact())?
    }

    /// Plain operands get exact bounds in unsigned order, or in signed order.
    fn bounds(&self, signed: bool, positions: usize) -> Option<String> {
        if !self.complete || self.result.is_none() || !self.has_values() || !self.plain() {
            return None;
        }
        let max = self.operands[0].values.width().max_value();
        // Flipping the sign bit turns signed order into unsigned order.
        let sign = if signed { max ^ (max >> 1) } else { 0 };
        (0..positions).find_map(|position| {
            let expected = self.expected[position]
                .iter()
                .flatten()
                .map(|&value| value ^ sign);
            let kept = members(&self.got[position].values).map(|value| value ^ sign);
            let wide = !self.expected[position].is_empty()
                && (kept.clone().min(), kept.max()) != (expected.clone().min(), expected.max());
            wide.then(|| format!("bounds of operand {position} are not exact"))
        })
    }
}

/// Exact in both directions, undefined included, when every set is plain.
fn connective(case: &Case) -> Option<String> {
    case.plain().then(|| case.exact())?
}

/// Exact in both directions for an index with at most 256 values.
fn table_exact(case: &Case) -> Option<String> {
    (case.defined() && case.operands[0].values.count() <= 256).then(|| case.exact())?
}

/// The sum of plain operands lies between the sum of their least values and the sum of
/// their greatest, modulo 2^width; with `subtract`, the same for a difference.
fn hull(case: &Case, subtract: bool) -> Option<String> {
    if case.result.is_some() || !case.has_values() || !case.plain() {
        return None;
    }
    let max = case.got[0].values.width().max_value();
    let (mut low, mut span) = (0u64, 0u128);
    for (position, operand) in case.operands.iter().enumerate() {
        let (least, most) = (operand.values.min()?, operand.values.max()?);
        low = if position > 0 && subtract {
            low.wrapping_sub(most)
        } else {
            low.wrapping_add(least)
        };
        span += u128::from(most - least);
    }
    let low = low & max;
    let outside = case.got[0].values.ranges().iter().any(|range| {
        let start = u128::from(range.low.wrapping_sub(low) & max);
        start + u128::from(range.high - range.low) > span
    });
    (outside && span < u128::from(max)).then(|| format!("values outside {low} + 0..={span}"))
}

/// Low bits that are known to be 0 in every operand are known to be 0 in the result.
fn low_zeros(case: &Case) -> Option<String> {
    if case.result.is_some() || !case.has_values() {
        return None;
    }
    let shared = case
        .operands
        .iter()
        .map(|o| o.values.zeros().trailing_ones())
        .min()?;
    let zeros = u64::MAX.checked_shr(64 - shared).unwrap_or(0);
    let values = &case.got[0].values;
    (!values.is_empty() && values.zeros() & zeros != zeros)
        .then(|| format!("unknown zeros among {zeros:#b}"))
}

/// The known bits of and, or and exclusive or are what each bit of the inputs allows.
fn known_bits(case: &Case) -> Option<String> {
    let Node::Binary { operator, .. } = case.node else {
        unreachable!("a bitwise operator");
    };
    if !case.has_values() || case.some_emptied() {
        return None;
    }
    let apply = |a: bool, b: bool| match operator {
        BinaryOperator::And => a & b,
        BinaryOperator::Or => a | b,
        _ => a ^ b,
    };
    (0..case.got[0].values.width().bits()).find_map(|bit| {
        // What the known bits of a domain allow for this bit.
        let allowed = |domain: &Domain| {
            let known = [domain.values.ones(), domain.values.zeros()];
            [false, true]
                .into_iter()
                .filter(move |&v| known[usize::from(v)] >> bit & 1 == 0)
        };
        let [a, b] = [0, 1].map(|position| allowed(&case.operands[position]));
        // The values that the inputs of each of `got` leave for this bit. The operators
        // are commutative.
        let left: Vec<Vec<bool>> = match case.result {
            None => vec![
                a.flat_map(|x| b.clone().map(move |y| apply(x, y)))
                    .collect(),
            ],
            Some(result) => [(a.clone(), b.clone()), (b, a)]
                .map(|(own, other)| {
                    let fits = |x, y| allowed(result).any(|r| r == apply(x, y));
                    own.filter(|&x| other.clone().any(|y| fits(x, y))).collect()
                })
                .into(),
        };
        left.iter().zip(case.got).find_map(|(values, got)| {
            let one = *values.first()?;
            let known = if one {
                got.values.ones()
            } else {
                got.values.zeros()
            };
            (values.iter().all(|&value| value == one) && known >> bit & 1 == 0)
                .then(|| format!("unknown bit {bit}, which is {one}"))
        })
    })
}

/// By a single power of two, the low bits that are known of the result are known of the
/// dividend.
fn residue_bits(case: &Case) -> Option<String> {
    let divisor = case.single(1).filter(|d| d.is_power_of_two())?;
    let result = &case.result?.values;
    if !case.has_values() || case.some_emptied() {
        return None;
    }
    let low = divisor - 1;
    let got = &case.got[0].values;
    (result.zeros() & low & !got.zeros() != 0 || result.ones() & low & !got.ones() != 0)
        .then(|| "the low bits of the dividend are unknown".into())
}

/// The case in which each operand has one possibility, going forward.
fn singles(case: &Case) -> Option<String> {
    let single = |o: &Domain| o.values.count() + u128::from(o.may_be_undefined) == 1;
    (case.result.is_none() && case.operands.iter().all(single)).then(|| case.exact())?
}

/// Single values are removed from the other operands, and two equal single values and
/// disjoint operands decide the result.
fn unique(case: &Case) -> Option<String> {
    let operands = case.operands;
    let pairs = || (1..operands.len()).flat_map(|b| (0..b).map(move |a| (a, b)));
    let same = pairs().any(|(a, b)| case.single(a).is_some() && case.single(a) == case.single(b));
    let Some(result) = case.result else {
        let apart = pairs().all(|(a, b)| operands[a].values.is_disjoint(&operands[b].values));
        let values = &case.got[0].values;
        let wrong = same && values.contains(1)
            || case.plain() && apart && case.has_values() && values.contains(0);
        return wrong.then(|| "the result is not decided".into());
    };
    let narrows = case.has_values() && !case.some_emptied() && result.values.as_single() == Some(1);
    let kept = (0..operands.len()).find_map(|single| {
        let value = case.single(single)?;
        let others = case
            .got
            .iter()
            .enumerate()
            .filter(|&(other, _)| other != single);
        { others }
            .find(|(_, got)| got.values.contains(value))
            .map(|_| value)
    });
    kept.filter(|_| narrows)
        .map(|value| format!("kept the single {value}"))
}

/// The bounds of the terms follow from those of the total and of the other terms, if
/// the total cannot wrap.
fn term_bounds(case: &Case) -> Option<String> {
    let result = case.result?;
    if !case.has_values() || case.some_emptied() {
        return None;
    }
    let bounds = |domain: &Domain| {
        let values = &domain.values;
        (
            i128::from(values.min().unwrap()),
            i128::from(values.max().unwrap()),
        )
    };
    let least: i128 = case.operands.iter().map(|o| bounds(o).0).sum();
    let most: i128 = case.operands.iter().map(|o| bounds(o).1).sum();
    let (result_low, result_high) = bounds(result);
    let wide = case.operands.iter().zip(case.got).any(|(before, after)| {
        let (low, high) = bounds(before);
        let (new_low, new_high) = bounds(after);
        new_low < result_low - (most - high) || new_high > result_high - (least - low)
    });
    (wide && most <= i128::from(result.values.width().max_value()))
        .then(|| "the terms have wide bounds".into())
}

/// A constant times values whose products all fit: backward is exact, and forward gives
/// the least and greatest product and the low zeros of the constant.
fn product(case: &Case) -> Option<String> {
    let (c, other) = [(0, 1), (1, 0)].into_iter().find_map(|(constant, other)| {
        let c = case.single(constant)?;
        let other = &case.operands[other].values;
        let largest = u128::from(other.max()?) * u128::from(c);
        (largest <= u128::from(other.width().max_value())).then_some((c, other))
    })?;
    if case.result.is_some() {
        return case.exact_if(true);
    }
    let (low, high) = (other.min()? * c, other.max()? * c);
    let zeros = c.isolate_lowest_one().saturating_sub(1);
    let values = &case.got[0].values;
    let wide = (values.min(), values.max()) != (Some(low), Some(high));
    (wide || values.zeros() & zeros != zeros)
        .then(|| format!("not bounds {low}..={high} and zeros {zeros:#b}"))
}

/// An operator under test.
struct Row(
    &'static str,
    /// The widths of the operands and of the result, for a base width of 2 to 64.
    fn(u32) -> (Vec<u32>, u32),
    /// Builds the operator from operands of those widths and the width of the result.
    fn(&mut ModelBuilder, &[Expr], Width) -> Expr,
    &'static [Precision],
);

fn one(w: u32) -> (Vec<u32>, u32) {
    (vec![w], w)
}

fn two(w: u32) -> (Vec<u32>, u32) {
    (vec![w, w], w)
}

fn compared(w: u32) -> (Vec<u32>, u32) {
    (vec![w, w], 1)
}

fn tested(w: u32) -> (Vec<u32>, u32) {
    (vec![w], 1)
}

/// The operand and result widths of an extension.
fn extended(w: u32) -> (Vec<u32>, u32) {
    let from = if w == 64 { 63 } else { w };
    let to = if w == 64 { 64 } else { w + w.div_ceil(2) };
    (vec![from], to)
}

fn concatenated(high: u32, low: u32) -> (Vec<u32>, u32) {
    (vec![high, low], high + low)
}

/// A node with a fixed table: the entries repeat 1, 6, the largest value and so on.
fn table(m: &mut ModelBuilder, index: Expr, width: Width, count: u64) -> Expr {
    let max = width.max_value();
    let entries: Vec<u64> = (0..count)
        .map(|i| if i % 3 == 2 { max } else { (i * 5 + 1) & max })
        .collect();
    m.table(index, width, &entries)
}

fn inside(m: &mut ModelBuilder, value: Expr) -> Expr {
    let max = m.width(value).max_value();
    let ranges = [1..=max / 4 + 1, max - max / 4..=max];
    m.inside(value, &ranges)
}

// One operator per line, so that the list reads as a table.
#[rustfmt::skip]
const ROWS: &[Row] = &[
    Row("not", one, |m, x, _| m.not(x[0]), &[|c| c.exact_if(true)]),
    Row("not of a Boolean", |_| (vec![1], 1), |m, x, _| m.not(x[0]), &[|c| c.exact_if(true)]),
    Row("zero_extend", extended, |m, x, to| m.zero_extend(x[0], to), &[|c| c.exact_if(true)]),
    Row("sign_extend", extended, |m, x, to| m.sign_extend(x[0], to), &[|c| c.exact_if(true)]),
    Row("sign_extend from one bit", |w| (vec![1], w), |m, x, to| m.sign_extend(x[0], to), &[|c| c.exact_if(true)]),
    Row("truncate", |w| (vec![(w + 1).min(64)], w.min(63)), |m, x, to| m.truncate(x[0], to), &[|c| c.exact_if(true)]),
    Row("count_ones", |w| (vec![w], w.ilog2() + 1), |m, x, to| m.count_ones(x[0], to), &[|c| c.exact_if(c.single_result().is_some_and(|r| r == 0 || r == u64::from(c.operands[0].values.width().bits())))]),
    // Nothing is promised backward: a count cut to one bit is its parity.
    Row("count_ones cut to one bit", tested, |m, x, to| m.count_ones(x[0], to), &[]),
    Row("subtract", two, |m, x, _| m.subtract(x[0], x[1]), &[|c| c.exact_if(c.single(0).or(c.single(1)).is_some()), |c| hull(c, true), low_zeros]),
    Row("multiply", two, |m, x, _| m.multiply(x[0], x[1]), &[product]),
    Row("divide_unsigned", two, |m, x, _| m.divide_unsigned(x[0], x[1]), &[|c| c.exact_if(c.single(1).is_some())]),
    Row("remainder_unsigned", two, |m, x, _| m.remainder_unsigned(x[0], x[1]), &[|c| c.exact_if(c.single(1).is_some() && (c.operands[0].values.ranges().len() <= 3 || c.operands[0].values.width().bits() <= 6)), |c| c.single(1).and_then(|_| c.bounds(false, 1)), residue_bits]),
    Row("divide_signed", two, |m, x, _| m.divide_signed(x[0], x[1]), &[|c| c.exact_if(c.single(1).is_some() && c.single_result().is_some()), |c| c.single(1).and_then(|_| c.bounds(true, 1))]),
    Row("remainder_signed", two, |m, x, _| m.remainder_signed(x[0], x[1]), &[|c| c.exact_if(c.single(1).is_some() && c.single_result().is_some())]),
    // Exact with a mask of low ones.
    Row("and", two, |m, x, _| m.and(x[0], x[1]), &[|c| c.exact_if([0, 1].iter().any(|&i| c.single(i).is_some_and(|v| v & v.wrapping_add(1) == 0))), known_bits]),
    Row("or", two, |m, x, _| m.or(x[0], x[1]), &[known_bits]),
    // Exact with zero or all ones.
    Row("xor", two, |m, x, _| m.xor(x[0], x[1]), &[|c| c.exact_if([0, 1].iter().any(|&i| c.single(i).is_some_and(|v| v == 0 || v == c.operands[i].values.width().max_value()))), known_bits]),
    Row("shift_left", two, |m, x, _| m.shift_left(x[0], x[1]), &[|c| c.exact_if(c.single(1).is_some())]),
    Row("shift_right", two, |m, x, _| m.shift_right(x[0], x[1]), &[|c| c.exact_if(c.single(1).is_some())]),
    Row("shift_right_signed", two, |m, x, _| m.shift_right_signed(x[0], x[1]), &[|c| c.exact_if(c.single(1).is_some())]),
    Row("concat, wide high part", |w| concatenated(w.min(32), w.div_ceil(2).min(32)), |m, x, _| m.concat(x[0], x[1]), &[|c| c.exact_if(c.single_result().is_some())]),
    Row("concat, wide low part", |w| concatenated(w.div_ceil(2).min(32), w.min(32)), |m, x, _| m.concat(x[0], x[1]), &[|c| c.exact_if(c.single_result().is_some())]),
    // Also exact when both operands must be equal: each gets the intersection.
    Row("equal", compared, |m, x, _| m.equal(x[0], x[1]), &[|c| c.exact_if(c.single(0).or(c.single(1)).is_some() || c.single_result() == Some(1))]),
    Row("less", compared, |m, x, _| m.less(x[0], x[1]), &[|c| c.exact_if(c.single(0).or(c.single(1)).is_some()), |c| c.bounds(false, 2)]),
    Row("less_signed", compared, |m, x, _| m.less_signed(x[0], x[1]), &[|c| c.exact_if(c.single(0).or(c.single(1)).is_some()), |c| c.bounds(true, 2)]),
    Row("logical_and", |_| (vec![1, 1], 1), |m, x, _| m.logical_and(x[0], x[1]), &[connective]),
    Row("logical_or", |_| (vec![1, 1], 1), |m, x, _| m.logical_or(x[0], x[1]), &[connective]),
    Row("select", |w| (vec![1, w, w], w), |m, x, _| m.select(x[0], x[1], x[2]), &[connective]),
    Row("inside", tested, |m, x, _| inside(m, x[0]), &[|c| c.exact_if(true)]),
    Row("inside no range", tested, |m, x, _| m.inside(x[0], &[]), &[|c| c.exact_if(true)]),
    // Two entries fewer than a small index has values.
    Row("table", one, |m, x, width| table(m, x[0], width, (1 << m.width(x[0]).bits().min(6)) - 2), &[table_exact]),
    Row("table covering its index", |w| (vec![2], w), |m, x, width| table(m, x[0], width, 4), &[table_exact]),
    Row("unique of 2", compared, |m, x, _| m.unique(x), &[unique]),
    Row("unique of 3", |w| (vec![w; 3], 1), |m, x, _| m.unique(x), &[unique]),
    Row("sum of 2", two, |m, x, width| m.sum(width, x), &[|c| c.exact_if(c.single(0).or(c.single(1)).is_some()), |c| hull(c, false), term_bounds, low_zeros]),
    Row("sum of 3", |w| (vec![w; 3], w), |m, x, width| m.sum(width, x), &[|c| c.exact_if((0..3).filter(|&i| c.single(i).is_some()).count() >= 2), |c| hull(c, false), term_bounds, low_zeros]),
    Row("sum of 4", |w| (vec![w; 4], w), |m, x, width| m.sum(width, x), &[|c| c.exact_if((0..4).filter(|&i| c.single(i).is_some()).count() >= 3), |c| hull(c, false), term_bounds, low_zeros]),
];

/// Whether the ranges of `set` contain only members.
fn plain(set: &Set) -> bool {
    let spanned = set
        .ranges()
        .iter()
        .map(|range| u128::from(range.high - range.low) + 1);
    spanned.sum::<u128>() == set.count()
}

/// The members of a set that has few enough to go through.
fn members(set: &Set) -> impl Iterator<Item = u64> + Clone {
    (0..set.count() as u64).map(|index| set.nth(index))
}

/// A domain in a failure message.
fn show(domain: &Domain) -> String {
    let set = &domain.values;
    let ranges: Vec<_> = set.ranges().iter().map(|r| r.low..=r.high).collect();
    let (width, zeros, ones) = (set.width().bits(), set.zeros(), set.ones());
    let undefined = domain.may_be_undefined;
    format!("w{width} {ranges:?} zeros {zeros:#x} ones {ones:#x} undefined {undefined}")
}

/// A case in a failure message.
fn describe(name: &str, operands: &[Domain], result: Option<&Domain>, got: &[Domain]) -> String {
    let operands = operands.iter().map(|o| ("operand", o));
    let domains = operands.chain(result.map(|r| ("result", r)));
    let domains = domains.chain(got.iter().map(|g| ("got", g)));
    let lines = domains.map(|(title, domain)| format!("\n  {title}: {}", show(domain)));
    format!("{name}{}", lines.collect::<String>())
}

/// Prints the case if a rule panics.
struct Guard<'a>(&'static str, &'a [Domain], Option<&'a Domain>);

impl Drop for Guard<'_> {
    fn drop(&mut self) {
        if thread::panicking() {
            eprintln!("{}", describe(self.0, self.1, self.2, &[]));
        }
    }
}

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
    expected: Vec<Vec<Option<u64>>>,
    /// The combinations from whose outcomes [`Subject::result`] has made results.
    chosen: Vec<[Option<u64>; 4]>,
}

impl Subject {
    fn new(row: &'static Row, base: u32) -> Subject {
        let width = |bits| Width::new(bits).unwrap();
        let (operand_bits, result_bits) = (row.1)(base);
        let mut m = ModelBuilder::new();
        let operand_widths: Vec<Width> = operand_bits.into_iter().map(width).collect();
        let operands: Vec<Expr> = operand_widths
            .iter()
            .map(|&w| m.variable(w).expr())
            .collect();
        let expr = (row.2)(&mut m, &operands, width(result_bits));
        let model = m.finish();
        assert!(model.node(expr).operands().eq(operands.iter().copied()));
        assert_eq!(model.width(expr), width(result_bits), "{}", row.0);
        Subject {
            row,
            node: model.node(expr).clone(),
            operand_widths,
            width: width(result_bits),
            random: Random(u64::from(base) ^ (row.0.len() as u64) << 32),
            possibilities: vec![Vec::new(); operands.len()],
            outcomes: Vec::new(),
            expected: Vec::new(),
            chosen: Vec::new(),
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
        let sizes = operands
            .iter()
            .map(|o| o.values.count() + u128::from(o.may_be_undefined));
        let complete = sizes.fold(1, u128::saturating_mul) <= ENUMERATED;
        let limit = [4096, 128, 16, 6][operands.len() - 1];
        for (position, operand) in operands.iter().enumerate() {
            let (earlier, list) = self.possibilities.split_at_mut(position);
            let list = &mut list[0];
            list.clear();
            if complete {
                list.extend(members(&operand.values).map(Some));
            } else {
                // Also the values of the first operand, so that operands can be equal.
                let shared = earlier.first().map_or(&[][..], Vec::as_slice);
                self.random
                    .some_members(&operand.values, shared, limit, list);
                // So that something satisfies the results, however wide the sets are.
                for value in self.chosen.iter().filter_map(|c| c[position]) {
                    if !list.contains(&Some(value)) {
                        list.push(Some(value));
                    }
                }
            }
            if operand.may_be_undefined {
                list.push(None);
            }
        }
        self.chosen.clear();
        let mut outcomes = std::mem::take(&mut self.outcomes);
        outcomes.clear();
        outcomes.extend(combinations(&self.possibilities).map(|c| self.evaluate(&c)));
        self.outcomes = outcomes;
        complete
    }

    /// Checks `forward` on `operands`, and `backward` on them with each of `results`.
    fn check(&mut self, operands: &[Domain], results: &[Domain]) {
        let complete = self.enumerate(operands);
        self.check_one(operands, None, complete);
        for result in results {
            self.check_one(operands, Some(result), complete);
        }
    }

    fn check_one(&mut self, operands: &[Domain], result: Option<&Domain>, complete: bool) {
        let name = self.row.0;
        let _guard = Guard(name, operands, result);
        assert!(cost(&self.node, operands) >= 1, "{name}: cost");
        let got = match result {
            None => vec![forward(&self.node, self.width, operands)],
            Some(result) => {
                let mut got = operands.to_vec();
                backward(&self.node, result, &mut got);
                got
            }
        };
        let fail =
            |what: String| -> ! { panic!("{what}\n{}", describe(name, operands, result, &got)) };
        self.expect(operands.len(), result);
        for (position, (after, expected)) in got.iter().zip(&self.expected).enumerate() {
            if let Some(lost) = expected.iter().find(|&&p| !after.contains(p)) {
                fail(format!("lost {lost:?} at {position}"));
            }
            // Backward adds nothing.
            if result.is_some() {
                let mut kept = Vec::new();
                self.random
                    .some_members(&after.values, &[], 4096, &mut kept);
                kept.extend(after.may_be_undefined.then_some(None));
                if let Some(added) = kept.iter().find(|&&p| !operands[position].contains(p)) {
                    fail(format!("added {added:?} at {position}"));
                }
            }
        }
        let case = Case {
            node: &self.node,
            operands,
            result,
            got: &got,
            expected: &self.expected,
            complete,
        };
        let mut requirements = self.row.3.iter().chain(&[singles as Precision]);
        if let Some(failure) = requirements.find_map(|requirement| requirement(&case)) {
            fail(failure);
        }
    }

    /// Sets `expected` for one direction, as [`Case`] describes it.
    fn expect(&mut self, arity: usize, result: Option<&Domain>) {
        self.expected.resize_with(arity, Vec::new);
        self.expected.iter_mut().for_each(Vec::clear);
        match result {
            None => self.expected[0].clone_from(&self.outcomes),
            // The possibilities in a combination with an outcome in the result.
            Some(result) => {
                for (combination, &outcome) in combinations(&self.possibilities).zip(&self.outcomes)
                {
                    if result.contains(outcome) {
                        for (expected, value) in self.expected.iter_mut().zip(combination) {
                            expected.push(value);
                        }
                    }
                }
            }
        }
        for expected in &mut self.expected {
            expected.sort_unstable();
            expected.dedup();
        }
    }

    /// A result to narrow with: mostly one near an outcome of some combination of the
    /// operands, so that something satisfies it.
    fn result(&mut self, operands: &[Domain]) -> Domain {
        let (width, max) = (self.width, self.width.max_value());
        let mut combination = [None; 4];
        for (value, operand) in combination.iter_mut().zip(operands) {
            let count = operand.values.count();
            let index = u128::from(self.random.next()).checked_rem(count);
            *value = index.map(|index| operand.values.nth(index as u64));
        }
        self.chosen.push(combination);
        let outcome = self.evaluate(&combination);
        let outcome = outcome.unwrap_or_else(|| self.random.value(width));
        let values = match self.random.below(8) {
            0 | 1 => Set::single(width, outcome),
            2 => Set::range(width, outcome.saturating_sub(2), outcome),
            3 => Set::range(width, outcome, max),
            4 => Set::range(width, 0, outcome),
            5 => Set::full(width).without(outcome),
            _ => self.random.set(width),
        };
        let may_be_undefined = self.random.below(8) == 0;
        Domain {
            values,
            may_be_undefined,
        }
    }
}

/// Every combination of one possibility per operand. The last operand changes slowest.
fn combinations(lists: &[Vec<Option<u64>>]) -> impl Iterator<Item = [Option<u64>; 4]> {
    let total: usize = lists.iter().map(Vec::len).product();
    (0..total).map(move |mut number| {
        let mut values = [None; 4];
        for (value, list) in values.iter_mut().zip(lists) {
            *value = list[number % list.len()];
            number /= list.len();
        }
        values
    })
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

    fn range(&mut self, width: Width) -> Range {
        let (a, b) = (self.value(width), self.value(width));
        Range {
            low: a.min(b),
            high: a.max(b),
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
                    let ranges: Vec<Range> = (0..count).map(|_| self.range(width)).collect();
                    Set::from_ranges(width, ranges)
                }
                7..=8 => {
                    // Each bit is known with probability one half.
                    let known = self.next() & width.max_value();
                    let ones = self.next() & known;
                    let bits = Set::from_bits(width, known & !ones, ones);
                    let range = self.range(width);
                    match kind {
                        7 => bits,
                        _ => bits.intersect(&Set::range(width, range.low, range.high)),
                    }
                }
                _ => Set::full(width),
            };
            if !set.is_empty() {
                return set;
            }
        }
    }

    /// 30 to 64 ranges that do not touch, or any set if the width has no room for them.
    fn separated(&mut self, width: Width) -> Set {
        if width.bits() < 7 {
            return self.set(width);
        }
        let count = 30 + self.below(35);
        let slot = width.max_value() / count;
        let ranges: Vec<Range> = (0..count)
            .map(|index| {
                let low = index * slot + self.below((slot / 2).max(1));
                let high = low + self.below((slot / 2).max(1));
                Range { low, high }
            })
            .collect();
        Set::from_ranges(width, ranges)
    }

    /// At most three ranges of up to 40 values below `bound`, which is at least 1.
    fn sparse(&mut self, width: Width, bound: u64) -> Set {
        let ranges: Vec<Range> = (0..1 + self.below(3))
            .map(|_| {
                let low = self.below(bound);
                let high = low.saturating_add(self.below(40)).min(bound - 1);
                Range { low, high }
            })
            .collect();
        Set::from_ranges(width, ranges)
    }

    /// Adds the members of `set` to `list` if there are at most `limit`, and otherwise
    /// that many of the ends of its ranges, of special and random values and of `shared`.
    fn some_members(
        &mut self,
        set: &Set,
        shared: &[Option<u64>],
        limit: usize,
        list: &mut Vec<Option<u64>>,
    ) {
        let count = set.count();
        if count <= limit as u128 {
            list.extend(members(set).map(Some));
            return;
        }
        let max = set.width().max_value();
        let sign = max ^ (max >> 1);
        let mut some = vec![0, 1, 2, 63, 64, sign - 1, sign, max - 1, max];
        for r in set.ranges() {
            some.extend([
                r.low,
                r.high,
                r.low.saturating_add(1),
                r.high.saturating_sub(1),
            ]);
        }
        some.extend((0..6).map(|_| set.nth((u128::from(self.next()) % count) as u64)));
        some.extend(shared.iter().flatten());
        some.retain(|&value| set.contains(value));
        some.sort_unstable();
        some.dedup();
        while some.len() > limit {
            some.swap_remove(self.below(some.len() as u64) as usize);
        }
        list.extend(some.into_iter().map(Some));
    }
}

/// Runs `test` for every row at base width `base`, one thread for each. A row whose
/// widths do not depend on the base width runs at width 2 only.
fn for_each_row(base: u32, test: impl Fn(Subject) + Sync) {
    thread::scope(|scope| {
        for row in ROWS
            .iter()
            .filter(|row| base == 2 || (row.1)(base) != (row.1)(2))
        {
            let test = &test;
            thread::Builder::new()
                .name(row.0.into())
                .spawn_scoped(scope, move || test(Subject::new(row, base)))
                .unwrap();
        }
    });
}

/// Every set of a width of at most 4 bits, the empty one first.
fn all_sets(width: Width) -> Vec<Set> {
    let values = width.max_value() + 1;
    (0..1u64 << values)
        .map(|chosen| {
            let ranges = (0..values)
                .filter(|value| chosen >> value & 1 != 0)
                .map(|value| Range {
                    low: value,
                    high: value,
                });
            Set::from_ranges(width, ranges)
        })
        .collect()
}

/// Calls `visit` with every choice of one domain from each list, or with 20,000 seeded
/// choices if there are more than 2^16.
fn product_or_sample(lists: &[Vec<Domain>], mut visit: impl FnMut(&[Domain])) {
    let mut chosen: Vec<Domain> = lists.iter().map(|list| list[0].clone()).collect();
    let total: usize = lists.iter().map(Vec::len).product();
    let mut random = Random(total as u64);
    for case in 0..if total <= 1 << 16 { total } else { 20_000 } {
        let mut number = case;
        for (slot, list) in chosen.iter_mut().zip(lists) {
            let position = if total <= 1 << 16 {
                number % list.len()
            } else {
                random.below(list.len() as u64) as usize
            };
            slot.clone_from(&list[position]);
            number /= list.len();
        }
        visit(&chosen);
    }
}

/// Checks that the draws of the lost bits give different values of the operand at
/// `position`, each with the `result`, and, where all draws are few enough to make,
/// that the operand of `combination` is one of them. `false`: the position is not
/// invertible.
fn check_inverse(
    subject: &Subject,
    combination: &[Option<u64>],
    position: usize,
    expr: Expr,
    result: u64,
) -> bool {
    // The operands are the variables of the model.
    let widths = &subject.operand_widths;
    let known = |expr: Expr| (widths[expr.index()], combination[expr.index()]);
    if !is_invertible(&subject.node, position, Some(result), known) {
        return false;
    }
    let without = |other: Expr| {
        let (width, value) = known(other);
        (width, value.filter(|_| other != expr))
    };
    let lost = lost_bits(&subject.node, position, without);
    let all = lost <= 8;
    let draws: Vec<u64> = match all {
        true => (0..1 << lost).collect(),
        false => vec![0, 1, (1 << lost) - 1],
    };
    let found: BTreeSet<u64> = draws
        .iter()
        .map(|&draw| {
            let value = inverse(&subject.node, position, result, without, draw).expect("defined");
            let mut changed = combination.to_vec();
            changed[position] = Some(value);
            assert_eq!(subject.evaluate(&changed), Some(result), "{changed:?}");
            value
        })
        .collect();
    assert_eq!(found.len(), draws.len(), "{combination:?}");
    if all {
        let own = combination[position].expect("a value");
        assert!(
            found.contains(&own),
            "operand {position} of {combination:?}"
        );
    }
    true
}

/// Every operator in every position in which it is invertible, on every combination of
/// values: the operand comes back from the result and the other operands, for one
/// draw of the lost bits. So the draws are all the values that give that result.
#[test]
fn inverses_recover_the_operand() {
    let mut invertible = BTreeSet::new();
    for base in [1, 2, 3, 4] {
        // Base 1 is for a comparison of single bits; some other rows need two.
        for row in ROWS.iter().filter(|row| base > 1 || row.0 == "equal") {
            let subject = Subject::new(row, base);
            let widths = &subject.operand_widths;
            let values: Vec<Vec<Option<u64>>> = widths
                .iter()
                .map(|width| (0..=width.max_value()).map(Some).collect())
                .collect();
            for combination in combinations(&values) {
                let Some(result) = subject.evaluate(&combination) else {
                    continue;
                };
                for (position, expr) in subject.node.operands().enumerate() {
                    if check_inverse(&subject, &combination, position, expr, result) {
                        invertible.insert(row.0);
                    }
                }
            }
        }
    }
    let expected = [
        "not",
        "not of a Boolean",
        "zero_extend",
        "sign_extend",
        "sign_extend from one bit",
        "subtract",
        "multiply",
        "shift_left",
        "xor",
        "concat, wide high part",
        "concat, wide low part",
        "equal",
        "select",
    ];
    for name in expected {
        assert!(invertible.contains(name), "{name} is never invertible");
    }
}

/// Whether [`is_invertible`] says yes only where no more values of the operand give
/// the same result than the lost bits have, for every subset of the other operands and
/// of the result known.
#[test]
fn invertibility_holds_with_operands_unknown() {
    for base in [1, 2, 3, 4] {
        for row in ROWS.iter().filter(|row| base > 1 || row.0 == "equal") {
            let subject = Subject::new(row, base);
            let widths = &subject.operand_widths;
            let values: Vec<Vec<Option<u64>>> = widths
                .iter()
                .map(|width| (0..=width.max_value()).map(Some).collect())
                .collect();
            // Every combination by its result, for each position and each choice of
            // the other operands.
            let combinations: Vec<_> = combinations(&values).collect();
            for position in 0..widths.len() {
                let followed = subject.node.operands().nth(position).expect("an operand");
                // Whether two values of the operand give `result` with these others.
                let mut preimages = BTreeMap::new();
                for combination in &combinations {
                    let mut others = *combination;
                    others[position] = None;
                    let result = subject.evaluate(combination);
                    *preimages.entry((others, result)).or_insert(0) += 1;
                }
                for known in 0..1u32 << widths.len() {
                    if known >> position & 1 == 1 {
                        continue;
                    }
                    let shown = |others: &[Option<u64>], at: usize| {
                        others[at].filter(|_| known >> at & 1 == 1)
                    };
                    for ((others, result), &count) in &preimages {
                        if result.is_none() || count < 2 {
                            continue;
                        }
                        let operand = |expr: Expr| {
                            let at = expr.index();
                            let value = if expr == followed {
                                None
                            } else {
                                shown(others, at)
                            };
                            (widths[at], value)
                        };
                        for result in [None, *result] {
                            let lost = lost_bits(&subject.node, position, operand);
                            assert!(
                                !is_invertible(&subject.node, position, result, operand)
                                    || count <= 1 << lost,
                                "{} at {base}, operand {position}: {count} values give \
                                 {result:?} with {others:?}, of which {known:#b} are known",
                                row.0
                            );
                        }
                    }
                }
            }
        }
    }
}

/// Every operator at base 64 gives the operand back from random values.
#[test]
fn inverses_of_every_row_at_width_64() {
    let mut invertible = BTreeSet::new();
    for row in ROWS {
        let subject = Subject::new(row, 64);
        let widths = &subject.operand_widths;
        let mut random = Random(row.0.len() as u64);
        for _ in 0..200 {
            let combination: Vec<Option<u64>> = widths
                .iter()
                .map(|&width| Some(random.value(width)))
                .collect();
            let Some(result) = subject.evaluate(&combination) else {
                continue;
            };
            for (position, expr) in subject.node.operands().enumerate() {
                if check_inverse(&subject, &combination, position, expr, result) {
                    invertible.insert(row.0);
                }
            }
        }
    }
    for name in [
        "not",
        "zero_extend",
        "sign_extend",
        "subtract",
        "multiply",
        "xor",
        "concat, wide high part",
        "concat, wide low part",
        "select",
    ] {
        assert!(invertible.contains(name), "{name} is never invertible");
    }
}

/// A product by an odd constant and one by an even one at width 64, and a sum.
#[test]
fn inverses_at_width_64() {
    let width = Width::new(64).unwrap();
    let mut m = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| m.variable(width).expr());
    let product = m.multiply(a, b);
    let sum = m.sum(width, &[a, b, c]);
    let model = m.finish();
    let mut random = Random(64);
    for _ in 0..1000 {
        let [x, y, z] = [(); 3].map(|()| random.below(u64::MAX));
        let factor = y | 1;
        let operand = |expr: Expr| (width, Some([x, factor, z][expr.index()]));
        let result = x.wrapping_mul(factor);
        assert_eq!(inverse(model.node(product), 0, result, operand, 0), Some(x));
        // By `factor * 8`, the three top bits of the operand times `factor` are lost.
        let even = |expr: Expr| (width, Some([x, factor << 3, z][expr.index()]));
        let result = x.wrapping_mul(factor << 3);
        // The product by 8 keeps the low bits of `factor` alone.
        let top = x.wrapping_mul((factor << 3) >> 3) >> 61;
        assert_eq!(inverse(model.node(product), 0, result, even, top), Some(x));
        let result = x.wrapping_add(factor).wrapping_add(z);
        for (position, expected) in [x, factor, z].into_iter().enumerate() {
            let found = inverse(model.node(sum), position, result, operand, 0);
            assert_eq!(found, Some(expected));
        }
    }
}

/// Width 2 with every domain, undefined included, for operands and results; width 3
/// with every pair of nonempty sets, and width 64 with every pair of edge sets, with
/// some results for each.
#[test]
fn every_set_at_widths_2_3_and_edges_at_64() {
    for base in [2, 3, 64] {
        for_each_row(base, |mut subject| {
            let domains = |width| -> Vec<Domain> {
                if base == 64 {
                    return edge_domains(width);
                }
                let sets = all_sets(width).into_iter();
                let flags: &[bool] = if base == 2 { &[false, true] } else { &[false] };
                let domains = sets.flat_map(|values| {
                    flags.iter().map(move |&may_be_undefined| Domain {
                        values: values.clone(),
                        may_be_undefined,
                    })
                });
                domains.filter(|d| base == 2 || !d.is_empty()).collect()
            };
            let operands: Vec<_> = subject.operand_widths.iter().map(|&w| domains(w)).collect();
            // Few operand tuples leave time for more results each.
            let total: usize = operands.iter().map(Vec::len).product();
            let count = match base {
                2 => 0,
                3 if total <= 512 => 64,
                3 => 3,
                _ => 6,
            };
            let mut results = match base {
                2 => domains(subject.width),
                64 => vec![Domain::defined(Set::full(subject.width))],
                _ => Vec::new(),
            };
            let kept = results.len();
            product_or_sample(&operands, |operands| {
                results.truncate(kept);
                results.extend((0..count).map(|_| subject.result(operands)));
                subject.check(operands, &results);
            });
        });
    }
}

/// Widths 10 to 12 take many ranges, with which sets are merged and rules take their
/// shortcuts.
#[test]
fn random_domains_at_wider_widths() {
    for base in [5, 6, 10, 11, 12] {
        for_each_row(base, |mut subject| {
            let many = base >= 10;
            let arity = subject.operand_widths.len();
            let cases = if many {
                12
            } else {
                [1500, 800, 80, 80][arity - 1]
            };
            let mut random = Random(u64::from(base));
            let draw = |random: &mut Random, width| Domain {
                values: if many {
                    random.separated(width)
                } else {
                    random.set(width)
                },
                may_be_undefined: !many && random.below(8) == 0,
            };
            for _ in 0..cases {
                let widths = subject.operand_widths.iter();
                let operands: Vec<Domain> = widths.map(|&w| draw(&mut random, w)).collect();
                let mut results: Vec<Domain> = (0..4).map(|_| subject.result(&operands)).collect();
                if many {
                    results.push(draw(&mut random, subject.width));
                }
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
    let mut values = vec![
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
    ];
    values.retain(|&value| value <= max);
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

/// Single divisors, powers of two among them, with dividends of all values, of many and
/// of spread ranges and results of a few residues.
#[test]
fn remainders_by_a_single_divisor() {
    let row = ROWS
        .iter()
        .find(|row| row.0 == "remainder_unsigned")
        .unwrap();
    let mut random = Random(1);
    for bits in [3, 6, 8, 12, 32, 63] {
        let mut subject = Subject::new(row, bits);
        let width = Width::new(bits).unwrap();
        let max = width.max_value();
        for case in 0..400 {
            let divisor = match case % 4 {
                0 | 1 => 1 << random.below(u64::from(bits.min(12))),
                2 => 1 + random.below(max.min(16)),
                _ => 1 + random.below(max.min(5000)),
            };
            let dividend = match case % 5 {
                0 => Set::full(width),
                1 => random.set(width),
                2 => random.separated(width),
                _ => random.sparse(width, max),
            };
            let operands = [dividend, Set::single(width, divisor)].map(Domain::defined);
            let mut results: Vec<Domain> = (0..4)
                .map(|_| Domain::defined(random.sparse(width, divisor)))
                .collect();
            results.push(Domain::defined(Set::single(width, 0)));
            subject.check(&operands, &results);
        }
    }
}

/// Every constant factor at width 8, with results that are a few values, a long
/// range, or a set of values with known low bits: no value whose product is in the result
/// is removed.
#[test]
fn a_product_by_a_constant_keeps_every_factor_of_a_result() {
    let width = Width::new(8).unwrap();
    let mut m = ModelBuilder::new();
    let [a, b] = [(); 2].map(|()| m.variable(width).expr());
    let product = m.multiply(a, b);
    let model = m.finish();
    let results = [
        Set::single(width, 42),
        Set::from_ranges(width, [Range { low: 3, high: 200 }]),
        Set::from_bits(width, 0b10, 0b01),
        Set::from_bits(width, 0b001, 0b110),
    ];
    for factor in 0..=255u64 {
        for result in &results {
            let factors = [Set::full(width), Set::single(width, factor)];
            let mut operands = factors.map(Domain::defined);
            let defined = Domain::defined(result.clone());
            backward(model.node(product), &defined, &mut operands);
            for x in 0..=255u64 {
                if result.contains((x * factor) & 255) {
                    let kept = operands[0].values.contains(x);
                    assert!(kept, "{x} * {factor} is in {result:?}");
                }
            }
        }
    }
}

/// Single results on operands that can be anything, at the widths that users write.
#[test]
fn single_results_narrow_full_operands() {
    let minus = |value: u64| value.wrapping_neg() & u64::from(u32::MAX);
    let ones = u64::from(u32::MAX);
    // The row, its base width, its second operand if that is a single value, the
    // result, and the values that are left for the first operand.
    let cases = [
        ("divide_signed", 32, Some(4), 3, 12..=15),
        ("divide_signed", 32, Some(minus(4)), minus(3), 12..=15),
        (
            "divide_signed",
            32,
            Some(4),
            minus(3),
            minus(15)..=minus(12),
        ),
        (
            "divide_signed",
            32,
            Some(minus(4)),
            3,
            minus(15)..=minus(12),
        ),
        ("shift_right_signed", 8, Some(2), 0xff, 0xfc..=0xff),
        ("count_ones", 32, None, 0, 0..=0),
        ("count_ones", 32, None, 32, ones..=ones),
        // `{a, b} == 48'h1234_5678_9abc` with 32 and 16 bits.
        (
            "concat, wide high part",
            32,
            None,
            0x1234_5678_9abc,
            0x1234_5678..=0x1234_5678,
        ),
    ];
    for (name, base, second, result, left) in cases {
        let row = ROWS.iter().find(|row| row.0 == name).unwrap();
        let subject = Subject::new(row, base);
        let full = |&width| Domain::defined(Set::full(width));
        let mut operands: Vec<Domain> = subject.operand_widths.iter().map(full).collect();
        if let Some(value) = second {
            operands[1] = Domain::defined(Set::single(subject.operand_widths[1], value));
        }
        let result = Domain::defined(Set::single(subject.width, result));
        backward(&subject.node, &result, &mut operands);
        let values = &operands[0].values;
        let count = u128::from(left.end() - left.start()) + 1;
        assert_eq!(
            (values.min(), values.max(), values.count()),
            (Some(*left.start()), Some(*left.end()), count),
            "{}",
            describe(name, &operands, Some(&result), &[])
        );
        if name.starts_with("concat") {
            assert_eq!(operands[1].values.as_single(), Some(0x9abc));
        }
    }
}

/// The operations on domains, on all pairs of width 2.
#[test]
fn domain_operations() {
    let width = Width::new(2).unwrap();
    let possibilities = [None, Some(0), Some(1), Some(2), Some(3)];
    let domains: Vec<Domain> = all_sets(width)
        .into_iter()
        .flat_map(|values| {
            [false, true].map(|may_be_undefined| Domain {
                values: values.clone(),
                may_be_undefined,
            })
        })
        .collect();
    for a in &domains {
        let members: Vec<_> = possibilities
            .into_iter()
            .filter(|&p| a.contains(p))
            .collect();
        let only = (members.len() == 1).then(|| members[0]);
        assert_eq!(a.as_only(), only, "{}", show(a));
        if let Some(p) = only {
            assert_eq!(Domain::only(width, p), *a);
        }
        for b in &domains {
            let both = a.intersect(b);
            let subset = members.iter().all(|&p| b.contains(p));
            assert_eq!(a.is_subset(b), subset, "{} {}", show(a), show(b));
            for p in possibilities {
                assert_eq!(both.contains(p), a.contains(p) && b.contains(p));
            }
        }
    }
}
