// SPDX-License-Identifier: MIT

//! Comparisons, `inside`, `table`, `unique` and the operators that absorb undefined operands:
//! `logical_and`, `logical_or`, `select` and `element`.

use super::Domain;
use crate::evaluate::binary;
use crate::model::{BinaryOperator, Node};
use crate::set::{Range, Set, gaps};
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

/// 1 is possible if a value is in a listed range, 0 if a value is in a gap.
pub(super) fn inside_forward(ranges: &[Range], value: &Set) -> Set {
    // One range at a time, to stop at the first that holds a value.
    let meets = |range| !value.intersect_ranges(&[range]).is_empty();
    booleans(
        gaps(ranges, value.width().max_value()).any(meets),
        ranges.iter().copied().any(meets),
    )
}

pub(super) fn inside_backward(ranges: &[Range], result: &Set, value: &mut Set) {
    match result.as_single() {
        Some(1) => *value = value.intersect_ranges(ranges),
        Some(_) => {
            let gaps: Vec<Range> = gaps(ranges, value.width().max_value()).collect();
            *value = value.intersect_ranges(&gaps);
        }
        None => {}
    }
}

/// The most positions of an index that are looked up one by one.
pub(super) const MAX_INDICES: u64 = 256;

fn entry(entries: &[u64], index: u64) -> Option<u64> {
    entries.get(usize::try_from(index).ok()?).copied()
}

/// The entries at the positions of the index. With many positions, the bounds of all entries.
pub(super) fn table_forward(entries: &[u64], width: Width, index: &Set) -> Domain {
    let mut past_end = false;
    let values = if let Some(positions) = index.members_up_to(MAX_INDICES) {
        let found = positions.filter_map(|position| {
            let found = entry(entries, position);
            past_end |= found.is_none();
            found.map(Range::single)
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
    let possible = if let Some(positions) = index.members_up_to(MAX_INDICES) {
        let fits = |&position: &u64| entry(entries, position).is_some_and(|e| result.contains(e));
        Set::from_ranges(width, positions.filter(fits).map(Range::single))
    } else {
        // A table has at least one entry.
        let last = (entries.len() as u64 - 1).min(width.max_value());
        Set::range(width, 0, last)
    };
    *index = index.intersect(&possible);
}

/// False if two operands are the same single value, true if no two share a value.
pub(super) fn unique_forward(operands: &[&Set]) -> Set {
    // In the order of the least and greatest members, equal single values are neighbors, and the
    // operands that can share a value with one follow it until one starts beyond its end.
    let mut order = operands.to_vec();
    order.sort_unstable_by_key(|set| (set.min(), set.max()));
    let repeated = order.windows(2).any(|pair| same_single(pair[0], pair[1]));
    let apart = !repeated
        && order.iter().enumerate().all(|(position, left)| {
            let mut later = order[position + 1..]
                .iter()
                .take_while(|right| right.min() <= left.max());
            later.all(|right| left.is_disjoint(right))
        });
    booleans(!apart, !repeated)
}

/// If the operands are all different, none of them has the value that another one must have, so
/// two equal single values leave nothing. A false result narrows nothing.
///
/// Values that become single here are removed by the next application.
pub(super) fn unique_backward(result: &Set, operands: &mut [&mut Set]) {
    if result.as_single() != Some(1) {
        return;
    }
    let mut singles: Vec<u64> = operands.iter().filter_map(|set| set.as_single()).collect();
    singles.sort_unstable();
    if singles.windows(2).any(|pair| pair[0] == pair[1]) {
        *operands[0] = Set::empty(operands[0].width());
        return;
    }
    for set in operands {
        let (Some(min), Some(max)) = (set.min(), set.max()) else {
            continue;
        };
        if min == max {
            continue;
        }
        let first = singles.partition_point(|&value| value < min);
        for &value in singles[first..].iter().take_while(|&&value| value <= max) {
            // Nothing changes if the value is not a member.
            if set.contains(value) {
                **set = set.without(value);
            }
        }
    }
}

/// Each position that `position` can be and that a member has.
fn positions<'a>(position: &'a Set, members: &'a [Domain]) -> impl Iterator<Item = usize> + 'a {
    let count = members.len() as u64;
    let ranges = position.ranges().iter();
    let below = ranges.flat_map(move |range| range.low..range.high.saturating_add(1).min(count));
    below
        .filter(move |&at| position.contains(at))
        .map(|at| at as usize)
}

/// Whether `position` can be past the last of `count` members.
fn past_end(position: &Set, count: usize) -> bool {
    position.max().is_some_and(|most| most >= count as u64)
}

/// `Element`, the first operand being the position. The result is undefined if the
/// position is, and is otherwise the member at it.
fn element_forward(width: Width, operands: &[Domain]) -> Domain {
    let [position, members @ ..] = operands else {
        unreachable!("an element has a position");
    };
    let possible = || positions(&position.values, members).map(|at| &members[at]);
    Domain {
        values: Set::union_all(width, possible().map(|member| &member.values)),
        may_be_undefined: position.may_be_undefined
            || past_end(&position.values, members.len())
            || possible().any(|member| member.may_be_undefined),
    }
}

/// A position is ruled out if its member cannot give a possibility of `result`. A
/// member is narrowed only once its position is the only one.
fn element_backward(result: &Domain, operands: &mut [Domain]) {
    let [position, members @ ..] = operands else {
        unreachable!("an element has a position");
    };
    let can = |member: &Domain| {
        !member.values.is_disjoint(&result.values)
            || member.may_be_undefined && result.may_be_undefined
    };
    let mut kept: Vec<Range> = Vec::new();
    let mut ruled_out = false;
    for at in positions(&position.values, members) {
        if !can(&members[at]) {
            ruled_out = true;
            continue;
        }
        let at = at as u64;
        match kept.last_mut() {
            Some(last) if last.high + 1 == at => last.high = at,
            _ => kept.push(Range::single(at)),
        }
    }
    let width = position.values.width();
    // An undefined result leaves the positions that have no member.
    if past_end(&position.values, members.len()) {
        if result.may_be_undefined {
            let low = members.len() as u64;
            kept.push(Range {
                low,
                high: width.max_value(),
            });
        } else {
            ruled_out = true;
        }
    }
    // Most applications rule nothing out, and building the set again takes time.
    if ruled_out {
        position.values = position.values.intersect(&Set::from_ranges(width, kept));
    }
    position.may_be_undefined &= result.may_be_undefined;
    if let (Some(at), false) = (position.values.as_single(), position.may_be_undefined)
        && let Some(member) = usize::try_from(at).ok().and_then(|at| members.get_mut(at))
    {
        *member = member.intersect(result);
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

/// `LogicalAnd`, `LogicalOr`, `Select` and `Element`.
pub(super) fn connective_forward(node: &Node, width: Width, operands: &[Domain]) -> Domain {
    match node {
        Node::Select { .. } => return select_forward(operands),
        Node::Element { .. } => return element_forward(width, operands),
        _ => {}
    }
    boolean_domain(combinations(operands).map(|members| outcome(node, members)))
}

/// Keeps the members of the combinations whose outcome is a possibility of `result`.
/// Narrowing one operand first removes none of the combinations that count for the other.
pub(super) fn connective_backward(node: &Node, result: &Domain, operands: &mut [Domain]) {
    match node {
        Node::Select { .. } => return select_backward(result, operands),
        Node::Element { .. } => return element_backward(result, operands),
        _ => {}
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
    let shares = |selected: &Domain| !selected.intersect(result).is_empty();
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
    *selected = selected.intersect(result);
}
