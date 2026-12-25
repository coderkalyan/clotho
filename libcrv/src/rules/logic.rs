// SPDX-License-Identifier: MIT

//! Comparisons, `inside`, `table`, `unique` and the operators that absorb undefined operands.

use std::iter;
use std::ops::RangeInclusive;

use super::Domain;
use crate::evaluate::binary;
use crate::model::{BinaryOperator, Node};
use crate::set::{Range, Set};
use crate::width::Width;

/// The Booleans that are possible: 0 if `zero`, 1 if `one`.
fn booleans(zero: bool, one: bool) -> Set {
    Set::range(Width::BOOLEAN, u64::from(!zero), u64::from(one))
}

/// Whether both sets are the same single value.
fn same_single(left: &Set, right: &Set) -> bool {
    left.as_single()
        .is_some_and(|value| right.as_single() == Some(value))
}

/// Flipping the sign bit, which is adding 2^(width - 1), turns the signed order into the
/// unsigned order. It is its own inverse.
fn flip_sign(set: &Set) -> Set {
    set.add_constant(1 << (set.width().bits() - 1))
}

/// Some `a < b` exists if the smallest `a` is below the largest `b`, and some `a >= b` if the
/// largest `a` reaches the smallest `b`. Both ends of a set are members.
fn less_forward(left: &Set, right: &Set) -> Set {
    booleans(left.max() >= right.min(), left.min() < right.max())
}

/// Keeps the members from `low` to `high`. A missing bound means that no value is left.
fn clip(set: &mut Set, low: Option<u64>, high: Option<u64>) {
    *set = match (low, high) {
        (Some(low), Some(high)) => set.intersect(&Set::range(set.width(), low, high)),
        _ => Set::empty(set.width()),
    };
}

/// `a < b` needs `a` below the largest `b` and `b` above the smallest `a`. `a >= b` needs `a`
/// at least the smallest `b` and `b` at most the largest `a`.
fn less_backward(holds: bool, left: &mut Set, right: &mut Set) {
    let max = left.width().max_value();
    if holds {
        clip(
            left,
            Some(0),
            right.max().and_then(|high| high.checked_sub(1)),
        );
        // `max + 1`, below width 64, makes an empty range.
        let above = left.min().and_then(|low| low.checked_add(1));
        clip(right, above, Some(max));
    } else {
        clip(left, right.min(), Some(max));
        clip(right, Some(0), left.max());
    }
}

/// `Equal`, `Less` and `LessSigned`.
pub(super) fn compare_forward(operator: BinaryOperator, left: &Set, right: &Set) -> Set {
    match operator {
        // Unequal values exist unless both sides are one and the same value.
        BinaryOperator::Equal => booleans(!same_single(left, right), !left.is_disjoint(right)),
        BinaryOperator::Less => less_forward(left, right),
        BinaryOperator::LessSigned => less_forward(&flip_sign(left), &flip_sign(right)),
        _ => unreachable!("not a comparison: {operator:?}"),
    }
}

pub(super) fn compare_backward(
    operator: BinaryOperator,
    result: &Set,
    left: &mut Set,
    right: &mut Set,
) {
    // With both results possible, every pair of values gives one of them.
    let Some(result) = result.as_single() else {
        return;
    };
    let holds = result == 1;
    match operator {
        BinaryOperator::Equal if holds => {
            // Equal values are in both sets.
            *left = left.intersect(right);
            *right = right.intersect(left);
        }
        BinaryOperator::Equal => {
            // A value is ruled out only if the other side cannot be anything else.
            if let Some(value) = left.as_single() {
                *right = right.without(value);
            }
            if let Some(value) = right.as_single() {
                *left = left.without(value);
            }
        }
        BinaryOperator::Less => less_backward(holds, left, right),
        BinaryOperator::LessSigned => {
            let (mut low, mut high) = (flip_sign(left), flip_sign(right));
            less_backward(holds, &mut low, &mut high);
            // Flipping back can add values when ranges are merged; intersecting cannot.
            *left = left.intersect(&flip_sign(&low));
            *right = right.intersect(&flip_sign(&high));
        }
        _ => unreachable!("not a comparison: {operator:?}"),
    }
}

/// The gaps before, between and after the listed ranges, which are sorted and separate.
fn unlisted(ranges: &[RangeInclusive<u64>], max: u64) -> impl Iterator<Item = RangeInclusive<u64>> {
    let lows = iter::once(Some(0)).chain(ranges.iter().map(|range| range.end().checked_add(1)));
    let highs = ranges.iter().map(|range| range.start().checked_sub(1));
    lows.zip(highs.chain([Some(max)]))
        .filter_map(|(low, high)| Some(low?..=high?))
}

/// The members of `value` in each of the `pieces`. The pieces are handled one by one because
/// one `Set` of all of them may merge some, and a gap taken from it would be too small.
fn parts(
    value: &Set,
    pieces: impl Iterator<Item = RangeInclusive<u64>>,
) -> impl Iterator<Item = Set> {
    let width = value.width();
    pieces.map(move |piece| value.intersect(&Set::range(width, *piece.start(), *piece.end())))
}

/// 1 is possible if a value is in a listed range, 0 if a value is in a gap.
pub(super) fn inside_forward(ranges: &[RangeInclusive<u64>], value: &Set) -> Set {
    let gaps = unlisted(ranges, value.width().max_value());
    booleans(
        parts(value, gaps).any(|part| !part.is_empty()),
        parts(value, ranges.iter().cloned()).any(|part| !part.is_empty()),
    )
}

pub(super) fn inside_backward(ranges: &[RangeInclusive<u64>], result: &Set, value: &mut Set) {
    let empty = Set::empty(value.width());
    let union = |found: Set, part| found.union(&part);
    let found = match result.as_single() {
        Some(1) => parts(value, ranges.iter().cloned()).fold(empty, union),
        Some(_) => parts(value, unlisted(ranges, value.width().max_value())).fold(empty, union),
        None => return,
    };
    // The union can hold more than its parts.
    *value = value.intersect(&found);
}

/// The values of an index that has few enough of them to look up each one.
fn each_index(index: &Set) -> Option<impl Iterator<Item = u64>> {
    let count = u64::try_from(index.count())
        .ok()
        .filter(|&count| count <= 256)?;
    Some((0..count).map(|position| index.nth(position)))
}

fn entry(entries: &[u64], index: u64) -> Option<u64> {
    entries.get(usize::try_from(index).ok()?).copied()
}

fn point(value: u64) -> Range {
    Range {
        low: value,
        high: value,
    }
}

/// The entries at the positions of the index. With many positions, the bounds of all entries.
pub(super) fn table_forward(entries: &[u64], width: Width, index: &Set) -> Domain {
    let mut past_end = false;
    let values = if let Some(positions) = each_index(index) {
        let found = positions.filter_map(|position| {
            let found = entry(entries, position);
            past_end |= found.is_none();
            found.map(point)
        });
        Set::from_ranges(width, found)
    } else {
        past_end = index.max() >= Some(entries.len() as u64);
        // A table has at least one entry.
        let (low, high) = entries.iter().fold((u64::MAX, 0), |(low, high), &entry| {
            (low.min(entry), high.max(entry))
        });
        Set::range(width, low, high)
    };
    Domain {
        values,
        may_be_undefined: past_end,
    }
}

/// The outcome is defined and in `result`, so the index is a position whose entry is in it.
/// With many positions, only those past the end are removed.
pub(super) fn table_backward(entries: &[u64], result: &Set, index: &mut Set) {
    let width = index.width();
    let possible = if let Some(positions) = each_index(index) {
        let fits = |&position: &u64| entry(entries, position).is_some_and(|e| result.contains(e));
        Set::from_ranges(width, positions.filter(fits).map(point))
    } else {
        // A table has at least one entry.
        let last = (entries.len() as u64 - 1).min(width.max_value());
        Set::range(width, 0, last)
    };
    *index = index.intersect(&possible);
}

/// False if two operands are the same single value, true if no two share a value.
pub(super) fn unique_forward(operands: &[&Set]) -> Set {
    let pairs = || {
        operands
            .iter()
            .enumerate()
            .flat_map(|(position, left)| operands[position + 1..].iter().map(move |r| (left, r)))
    };
    let repeated = pairs().any(|(left, right)| same_single(left, right));
    let apart = !repeated && pairs().all(|(left, right)| left.is_disjoint(right));
    booleans(!apart, !repeated)
}

/// If the operands are all different, none of them has the value that another one must have.
/// A false result narrows nothing.
pub(super) fn unique_backward(result: &Set, operands: &mut [&mut Set]) {
    if result.as_single() != Some(1) {
        return;
    }
    for position in 0..operands.len() {
        let Some(value) = operands[position].as_single() else {
            continue;
        };
        for (other, set) in operands.iter_mut().enumerate() {
            if other != position && set.contains(value) {
                **set = set.without(value);
            }
        }
    }
}

// The connectives. A Boolean operand has at most the three possibilities 0, 1 and undefined,
// so `logical_and` and `logical_or` try every combination, which is exact.

const BOOLEAN_POSSIBILITIES: [Option<u64>; 3] = [Some(0), Some(1), None];

/// The domain with exactly these Boolean possibilities.
fn boolean_domain(members: impl Iterator<Item = Option<u64>>) -> Domain {
    let mut domain = Domain::defined(Set::empty(Width::BOOLEAN));
    for member in members {
        match member {
            Some(bit) => domain.values = domain.values.union(&Set::single(Width::BOOLEAN, bit)),
            None => domain.may_be_undefined = true,
        }
    }
    domain
}

/// Every choice of one possibility per operand of a two-operand connective.
fn combinations(operands: &[Domain]) -> impl Iterator<Item = [Option<u64>; 2]> {
    BOOLEAN_POSSIBILITIES
        .into_iter()
        .flat_map(|first| BOOLEAN_POSSIBILITIES.map(|second| [first, second]))
        .filter(|&[first, second]| operands[0].contains(first) && operands[1].contains(second))
}

/// What `evaluate` gives for a combination of `logical_and` or `logical_or`.
fn outcome(node: &Node, [first, second]: [Option<u64>; 2]) -> Option<u64> {
    let Node::Binary { operator, .. } = node else {
        unreachable!("not a connective: {node:?}");
    };
    binary(*operator, (Width::BOOLEAN, first), (Width::BOOLEAN, second))
}

/// `LogicalAnd`, `LogicalOr` and `Select`.
pub(super) fn connective_forward(node: &Node, operands: &[Domain]) -> Domain {
    if let Node::Select { .. } = node {
        return select_forward(operands);
    }
    boolean_domain(combinations(operands).map(|members| outcome(node, members)))
}

/// Keeps the members of the combinations whose outcome is a possibility of `result`.
/// Narrowing one operand first removes none of the combinations that count for the other.
pub(super) fn connective_backward(node: &Node, result: &Domain, operands: &mut [Domain]) {
    if let Node::Select { .. } = node {
        return select_backward(result, operands);
    }
    for position in 0..operands.len() {
        let kept = combinations(operands)
            .filter(|&members| result.contains(outcome(node, members)))
            .map(|members| members[position]);
        let narrowed = boolean_domain(kept);
        operands[position] = narrowed;
    }
}

/// The result is undefined if the condition is, and is otherwise the operand it selects.
fn select_forward(operands: &[Domain]) -> Domain {
    let [condition, then, otherwise] = operands else {
        unreachable!("select has three operands");
    };
    let mut result = Domain {
        values: Set::empty(then.values.width()),
        may_be_undefined: condition.may_be_undefined,
    };
    for (bit, selected) in [(1, then), (0, otherwise)] {
        if condition.contains(Some(bit)) {
            result.values = result.values.union(&selected.values);
            result.may_be_undefined |= selected.may_be_undefined;
        }
    }
    result
}

/// A condition is ruled out if it cannot lead to a possibility of `result`. An operand is
/// narrowed only if every remaining condition selects it; otherwise it can be anything in the
/// combinations that select the other one.
fn select_backward(result: &Domain, operands: &mut [Domain]) {
    let [condition, then, otherwise] = operands else {
        unreachable!("select has three operands");
    };
    let shares = |selected: &Domain| {
        !selected.values.is_disjoint(&result.values)
            || (selected.may_be_undefined && result.may_be_undefined)
    };
    let possible = BOOLEAN_POSSIBILITIES.into_iter().filter(|&member| {
        condition.contains(member)
            && match member {
                Some(1) => shares(then),
                Some(_) => shares(otherwise),
                None => result.may_be_undefined,
            }
    });
    *condition = boolean_domain(possible);
    let selected = match (condition.values.as_single(), condition.may_be_undefined) {
        (Some(1), false) => then,
        (Some(_), false) => otherwise,
        _ => return,
    };
    selected.values = selected.values.intersect(&result.values);
    selected.may_be_undefined &= result.may_be_undefined;
}
