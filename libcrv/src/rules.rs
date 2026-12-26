// SPDX-License-Identifier: MIT

//! Narrowing rules, one per operator: what the result of an operator can be given its
//! operands, and which possibilities of the operands a result leaves.
//!
//! A *possibility* of a [`Domain`] is one of its values, or undefined if it may be
//! undefined. A *combination* is one possibility per operand, and its *outcome* is
//! what [`evaluate`](crate::evaluate::evaluate) gives for it. No solution is ever
//! lost: [`forward`] keeps the outcome of every combination, and [`backward`] keeps
//! every member of a combination whose outcome is a possibility of the result. Both
//! may keep more than that.
//!
//! The same expression may be the operand at two positions, which are then narrowed
//! independently. Only [`same_operands`] uses that they have one value.

mod arithmetic;
mod bits;
mod inverse;
mod logic;
#[cfg(test)]
mod tests;

pub(crate) use inverse::{factor_of, inverse, is_invertible};

use crate::model::{BinaryOperator, Node, UnaryOperator};
use crate::set::{MAX_RANGES, Range, Set};
use crate::width::Width;

/// A value, or undefined (`None`): what an expression is in one solution.
pub(crate) type Possibility = Option<u64>;

/// What an expression can still be: one of `values`, or undefined if
/// `may_be_undefined`.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub(crate) struct Domain {
    pub values: Set,
    pub may_be_undefined: bool,
}

impl Domain {
    /// One of `values`, and not undefined.
    pub(crate) fn defined(values: Set) -> Domain {
        Domain {
            values,
            may_be_undefined: false,
        }
    }

    /// `possibility` and nothing else.
    pub(crate) fn only(width: Width, possibility: Possibility) -> Domain {
        Domain {
            values: possibility.map_or(Set::empty(width), |value| Set::single(width, value)),
            may_be_undefined: possibility.is_none(),
        }
    }

    /// The possibility, if there is exactly one.
    pub(crate) fn as_only(&self) -> Option<Possibility> {
        match (self.values.as_single(), self.may_be_undefined) {
            (Some(value), false) => Some(Some(value)),
            (None, true) if self.values.is_empty() => Some(None),
            _ => None,
        }
    }

    /// The possibilities of both, with the guarantees of [`Set::intersect`] for the values.
    pub(crate) fn intersect(&self, other: &Domain) -> Domain {
        Domain {
            values: self.values.intersect(&other.values),
            may_be_undefined: self.may_be_undefined && other.may_be_undefined,
        }
    }

    /// Whether every possibility is one of `other`, as reliably as [`Set::is_subset`].
    pub(crate) fn is_subset(&self, other: &Domain) -> bool {
        self.values.is_subset(&other.values) && (!self.may_be_undefined || other.may_be_undefined)
    }

    /// Whether nothing is possible.
    pub(crate) fn is_empty(&self) -> bool {
        self.values.is_empty() && !self.may_be_undefined
    }

    /// Whether `possibility` is possible.
    pub(crate) fn contains(&self, possibility: Possibility) -> bool {
        match possibility {
            Some(value) => self.values.contains(value),
            None => self.may_be_undefined,
        }
    }
}

/// Everything `node`, of width `width`, can be when each operand is one of its
/// possibilities. `operands` is in the order of [`Node::operands`]; `node` is neither a
/// variable nor a constant.
pub(crate) fn forward(node: &Node, width: Width, operands: &[Domain]) -> Domain {
    if absorbs_undefined(node) {
        return logic::connective_forward(node, operands);
    }
    // Every other operator is undefined if an operand is, so its rule only has to
    // handle combinations of values.
    let may_be_undefined = operands.iter().any(|operand| operand.may_be_undefined);
    if operands.iter().any(|operand| operand.values.is_empty()) {
        // No combination consists of values. There is one that holds undefined unless
        // some operand has no possibility at all.
        let possible = !operands.iter().any(Domain::is_empty);
        return Domain {
            values: Set::empty(width),
            may_be_undefined: may_be_undefined && possible,
        };
    }
    let mut result = match same_operands(node) {
        Some(value) => Domain::only(width, Some(value)),
        None => forward_defined(node, width, operands),
    };
    result.may_be_undefined |= may_be_undefined;
    result
}

/// The value that `node` has whenever it is defined because two of its operands are
/// one expression, which has one value in a solution: `x == x` is 1, `x < x` is 0,
/// and a `unique` that lists an expression twice is 0. The builder makes equal
/// expressions one, so this also covers `a + b != a + b`.
///
/// The sets of the operands cannot say this, as each position is narrowed on its own.
/// Without it, only trying every value of `x` would show that `x != x` has no
/// solution.
fn same_operands(node: &Node) -> Option<u64> {
    match node {
        Node::Binary {
            operator,
            left,
            right,
        } if left == right => match operator {
            BinaryOperator::Equal => Some(1),
            BinaryOperator::Less | BinaryOperator::LessSigned => Some(0),
            _ => None,
        },
        // The operands are in the order of their expressions, so a repeat is a pair
        // of neighbors.
        Node::Unique(operands) => operands
            .windows(2)
            .any(|pair| pair[0] == pair[1])
            .then_some(0),
        _ => None,
    }
}

/// Removes possibilities of the operands that cannot give a possibility of `result`.
/// `operands` is as for [`forward`]. If no combination gives one, an operand may be
/// left empty.
pub(crate) fn backward(node: &Node, result: &Domain, operands: &mut [Domain]) {
    if absorbs_undefined(node) {
        return logic::connective_backward(node, result, operands);
    }
    // An undefined outcome allows values that give none of the values of the result,
    // so a result that may be undefined narrows nothing.
    if result.may_be_undefined {
        return;
    }
    // The outcome is defined, so no operand is undefined.
    for operand in operands.iter_mut() {
        operand.may_be_undefined = false;
    }
    if result.values.is_empty() {
        // No outcome is possible.
        for operand in operands {
            operand.values = Set::empty(operand.values.width());
        }
        return;
    }
    if operands.iter().any(|operand| operand.values.is_empty()) {
        return;
    }
    backward_defined(node, &result.values, operands);
}

/// Whether `node` can be defined although an operand of it is undefined.
fn absorbs_undefined(node: &Node) -> bool {
    matches!(
        node,
        Node::Binary {
            operator: BinaryOperator::LogicalAnd | BinaryOperator::LogicalOr,
            ..
        } | Node::Select { .. }
    )
}

/// [`forward`] for an operator that does not absorb undefined operands, over the
/// values of the operands, which are nonempty.
fn forward_defined(node: &Node, width: Width, operands: &[Domain]) -> Domain {
    use BinaryOperator::*;
    let values = |position: usize| &operands[position].values;
    let all_values = || -> Vec<&Set> { operands.iter().map(|operand| &operand.values).collect() };
    let defined = match node {
        Node::Unary { operator, .. } => bits::unary_forward(*operator, width, values(0)),
        Node::Binary { operator, .. } => {
            let (left, right) = (values(0), values(1));
            match operator {
                Subtract | Multiply | DivideUnsigned | RemainderUnsigned | DivideSigned
                | RemainderSigned => return arithmetic::forward(*operator, width, left, right),
                And | Or | Xor | ShiftLeft | ShiftRight | ShiftRightSigned | Concat => {
                    bits::binary_forward(*operator, width, left, right)
                }
                Equal | Less | LessSigned => logic::compare_forward(*operator, left, right),
                LogicalAnd | LogicalOr => unreachable!("absorbs undefined operands"),
            }
        }
        Node::Inside { ranges, .. } => logic::inside_forward(ranges, values(0)),
        Node::Table { entries, .. } => return logic::table_forward(entries, width, values(0)),
        Node::Unique(_) => logic::unique_forward(&all_values()),
        Node::Sum(_) => arithmetic::sum_forward(width, &all_values()),
        Node::Select { .. } => unreachable!("absorbs undefined operands"),
        Node::Variable(_) | Node::Constant(_) => unreachable!("has no rule"),
    };
    Domain::defined(defined)
}

/// [`backward`] for an operator that does not absorb undefined operands, when the
/// outcome is defined and in `result`. No set is empty.
fn backward_defined(node: &Node, result: &Set, operands: &mut [Domain]) {
    use BinaryOperator::*;
    match (node, operands) {
        (Node::Unary { operator, .. }, [operand]) => {
            bits::unary_backward(*operator, result, &mut operand.values);
        }
        (Node::Binary { operator, .. }, [left, right]) => {
            let (left, right) = (&mut left.values, &mut right.values);
            match operator {
                Subtract | Multiply | DivideUnsigned | RemainderUnsigned | DivideSigned
                | RemainderSigned => arithmetic::backward(*operator, result, left, right),
                And | Or | Xor | ShiftLeft | ShiftRight | ShiftRightSigned | Concat => {
                    bits::binary_backward(*operator, result, left, right);
                }
                Equal | Less | LessSigned => {
                    logic::compare_backward(*operator, result, left, right);
                }
                LogicalAnd | LogicalOr => unreachable!("absorbs undefined operands"),
            }
        }
        (Node::Inside { ranges, .. }, [value]) => {
            logic::inside_backward(ranges, result, &mut value.values);
        }
        (Node::Table { entries, .. }, [index]) => {
            logic::table_backward(entries, result, &mut index.values);
        }
        (Node::Unique(_), operands) => {
            let mut values: Vec<_> = operands.iter_mut().map(|each| &mut each.values).collect();
            logic::unique_backward(result, &mut values);
        }
        (Node::Sum(_), operands) => {
            let mut values: Vec<_> = operands.iter_mut().map(|each| &mut each.values).collect();
            arithmetic::sum_backward(result, &mut values);
        }
        _ => unreachable!("a leaf has no rule, and other nodes have a fixed number of operands"),
    }
}

/// What one application of the rule of `node` to `operands`, forward or backward, costs: about
/// 1 for every 100 ns, and at least 1. It follows how the time of each rule grows.
pub(crate) fn cost(node: &Node, operands: &[Domain]) -> u64 {
    use BinaryOperator::*;
    let ranges = |operand: &Domain| operand.values.ranges().len() as u64;
    let all: u64 = operands.iter().map(ranges).sum();
    let count = operands.len() as u64;
    let usual = 2 + all / 3;
    match node {
        Node::Binary { operator, .. } => match operator {
            // Only the ends of the factors and of the result matter much.
            Multiply => 1 + all / 64,
            // Only a single divisor narrows, and only it makes the remainders more than a range.
            RemainderUnsigned if operands[1].values.as_single().is_some() => 2 + 2 * all / 3,
            RemainderUnsigned => 1 + all / 32,
            // Up to four unsigned divisions, one for each pair of signs.
            DivideSigned | RemainderSigned => 12 + 2 * all,
            LessSigned => 8 + all,
            // One shift for each amount; with more amounts the rule gives up at once.
            ShiftLeft | ShiftRight | ShiftRightSigned => {
                let amounts = operands[1].values.count();
                if amounts > u128::from(bits::MAX_AMOUNTS) {
                    1
                } else {
                    1 + amounts as u64 * (6 + ranges(&operands[0]))
                }
            }
            _ => usual,
        },
        Node::Unary {
            operator: UnaryOperator::SignExtend,
            ..
        } => 4 + all,
        // One look-up for each position, or a pass over the entries.
        Node::Table { entries, .. } => {
            let positions = operands[0].values.count();
            if positions <= u128::from(logic::MAX_INDICES) {
                1 + positions as u64 / 3 + all / 4
            } else {
                1 + entries.len() as u64 / 256
            }
        }
        // One pass over the listed ranges and the gaps.
        Node::Inside { ranges, .. } => 2 + all / 3 + ranges.len() as u64 / 8,
        // A sort, and each single value is taken out of the sets that are not single, which get
        // one more range for each, up to their limit.
        Node::Unique(_) => {
            let is_single = |operand: &&Domain| operand.values.as_single().is_some();
            let singles = operands.iter().filter(is_single).count() as u64;
            let removed = singles * (count - singles);
            1 + count / 4 + all / 32 + removed * (1 + singles.min(64) / 12)
        }
        // The sums of the terms before and after each one.
        Node::Sum(_) => 5 * count + all / 2,
        _ => usual,
    }
}

/// The members of `set` whose remainder by `period`, which is not 0, is in one of `residues`,
/// which are sorted and disjoint. A residue of `period` or more matches nothing.
///
/// Exact unless more than [`MAX_RANGES`] pieces come up; then only the ends of each range of
/// `set` move inward to values with such a remainder.
pub(super) fn with_residues(set: &Set, period: u64, residues: &[Range]) -> Set {
    let residues = &residues[..residues.partition_point(|residue| residue.low < period)];
    if residues.is_empty() {
        return Set::empty(set.width());
    }
    // A block is the values with one quotient by `period`. Its values from `base` on that are in
    // a range are the pieces. Every whole block of the range has one, so the loop over blocks
    // stops after at most `MAX_RANGES` of them and the partial ones at the ends of the ranges.
    let mut pieces = Vec::new();
    for range in set.ranges() {
        for block in range.low / period..=range.high / period {
            // Neither overflows: `base <= range.high`.
            let base = block * period;
            let (start, end) = (range.low.saturating_sub(base), range.high - base);
            let first = residues.partition_point(|residue| residue.high < start);
            for residue in residues[first..]
                .iter()
                .take_while(|residue| residue.low <= end)
            {
                if pieces.len() == MAX_RANGES {
                    return set.intersect(&ends_with_residues(set, period, residues));
                }
                pieces.push(Range {
                    low: base + residue.low.max(start),
                    high: base + residue.high.min(end).min(period - 1),
                });
            }
        }
    }
    set.intersect(&Set::from_ranges(set.width(), pieces))
}

/// Each range of `set` from the first to the last value in it whose remainder by `period` is in
/// `residues`, which are nonempty and start below `period`.
fn ends_with_residues(set: &Set, period: u64, residues: &[Range]) -> Set {
    let last = residues[residues.len() - 1].high.min(period - 1);
    let ranges = set.ranges().iter().filter_map(|range| {
        // The first such value from `range.low` on: in its block, or else in the next one.
        let (base, rest) = (range.low - range.low % period, range.low % period);
        let after = residues.partition_point(|residue| residue.high < rest);
        let low = match residues.get(after) {
            Some(residue) => base.checked_add(residue.low.max(rest))?,
            None => base.checked_add(period)?.checked_add(residues[0].low)?,
        };
        // The last one up to `range.high`: in its block, or else in the one before.
        let (base, rest) = (range.high - range.high % period, range.high % period);
        let up_to = residues.partition_point(|residue| residue.low <= rest);
        let high = match up_to.checked_sub(1) {
            Some(index) => base + residues[index].high.min(rest),
            None => base.checked_sub(period)? + last,
        };
        (low <= high).then_some(Range { low, high })
    });
    Set::from_ranges(set.width(), ranges)
}
