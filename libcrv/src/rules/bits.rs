// SPDX-License-Identifier: MIT

//! Narrowing rules for the operators that work on bits.
//!
//! Most of them come down to a few maps between sets: the low bits or the high bits of a value, a
//! change of width, a sign extension and a concatenation. A backward rule intersects an operand
//! with the values that can give a member of the result.

use super::few_values;
use super::with_residues;
use crate::model::{BinaryOperator, UnaryOperator};
use crate::set::{Range, Set};
use crate::width::Width;

/// The most values of a shift amount that are handled one by one.
const MAX_AMOUNTS: u64 = 32;

pub(super) fn unary_forward(operator: UnaryOperator, width: Width, operand: &Set) -> Set {
    match operator {
        UnaryOperator::Not => operand.invert(),
        UnaryOperator::ZeroExtend => resize(operand, width),
        UnaryOperator::SignExtend => sign_extend(operand, width),
        UnaryOperator::Truncate => low_bits(operand, width),
        UnaryOperator::CountOnes => {
            let (least, most) = one_counts(operand);
            // The count of every member lies between these, and is cut to the width.
            let counts = (least..=most).map(|count| count & width.max_value());
            Set::from_ranges(width, counts.map(point))
        }
    }
}

pub(super) fn unary_backward(operator: UnaryOperator, result: &Set, operand: &mut Set) {
    let width = operand.width();
    match operator {
        // `!x` is in the result exactly if `x` is the complement of a member of it.
        UnaryOperator::Not => *operand = operand.intersect(&result.invert()),
        // Extension with zeros keeps the value, so only the members that fit the operand remain.
        UnaryOperator::ZeroExtend => *operand = operand.intersect(&resize(result, width)),
        UnaryOperator::SignExtend => {
            *operand = operand.intersect(&sign_extend_preimage(result, width));
        }
        UnaryOperator::Truncate => low_bits_backward(result, operand),
        UnaryOperator::CountOnes => {
            let (least, most) = one_counts(operand);
            let mut possible =
                (least..=most).filter(|count| result.contains(count & result.width().max_value()));
            // Only one member has the fewest ones, the one with every unknown bit 0, and only
            // one has the most.
            match (possible.next(), possible.next()) {
                (None, _) => *operand = Set::empty(width),
                (Some(count), None) if count == least => {
                    *operand = operand.intersect(&Set::single(width, operand.ones()));
                }
                (Some(count), None) if count == most => {
                    let largest = width.max_value() & !operand.zeros();
                    *operand = operand.intersect(&Set::single(width, largest));
                }
                _ => {}
            }
        }
    }
}

/// And, or, exclusive or, the shifts and concatenation.
pub(super) fn binary_forward(
    operator: BinaryOperator,
    width: Width,
    left: &Set,
    right: &Set,
) -> Set {
    use BinaryOperator::*;
    match operator {
        And | Or | Xor => bitwise(operator, left, right),
        Concat => concat(left, right),
        // The result of a shift is that of one of the amounts.
        ShiftLeft | ShiftRight | ShiftRightSigned => match amounts(right) {
            Some(amounts) => amounts.fold(Set::empty(width), |joined, amount| {
                joined.union(&shift(operator, left, amount))
            }),
            None => Set::full(width),
        },
        _ => unreachable!("not a bit operator"),
    }
}

pub(super) fn binary_backward(
    operator: BinaryOperator,
    result: &Set,
    left: &mut Set,
    right: &mut Set,
) {
    use BinaryOperator::*;
    match operator {
        // Narrowing one side keeps all its possible values, so the other side can rely on it.
        And | Or | Xor => {
            bitwise_backward(operator, result, left, right);
            bitwise_backward(operator, result, right, left);
        }
        // The left operand is the high part of the result and the right one the low part.
        Concat => {
            *left = left.intersect(&high_bits(result, left.width()));
            *right = right.intersect(&low_bits(result, right.width()));
        }
        ShiftLeft | ShiftRight | ShiftRightSigned => {
            shifts_backward(operator, result, left, right);
        }
        _ => unreachable!("not a bit operator"),
    }
}

/// The fewest and the most ones that a member of `set` can have; equal if there is one member.
fn one_counts(set: &Set) -> (u64, u64) {
    let most = set.width().bits() - set.zeros().count_ones();
    (set.ones().count_ones().into(), most.into())
}

/// The range that holds `value` alone.
fn point(value: u64) -> Range {
    Range {
        low: value,
        high: value,
    }
}

/// The value with the `bits` lowest bits set.
fn low_ones(bits: u32) -> u64 {
    u64::MAX.checked_shr(64 - bits).unwrap_or(0)
}

fn width_of(bits: u32) -> Width {
    Width::new(bits).expect("from 1 to 64 bits")
}

/// The members of the ranges that have the known bits.
fn with_bits(width: Width, ranges: impl Iterator<Item = Range>, zeros: u64, ones: u64) -> Set {
    Set::from_ranges(width, ranges).intersect(&Set::from_bits(width, zeros, ones))
}

/// The members of `set` that fit `width`, as a set of that width. For a wider `width` this is the
/// zero extension.
pub(super) fn resize(set: &Set, width: Width) -> Set {
    let max = width.max_value();
    // A range that starts above `max` becomes empty.
    let ranges = set.ranges().iter().map(|range| Range {
        low: range.low,
        high: range.high.min(max),
    });
    with_bits(width, ranges, set.zeros() & max, set.ones() & max)
}

/// The low `width` bits of the members.
pub(super) fn low_bits(set: &Set, width: Width) -> Set {
    let max = width.max_value();
    let ranges = set.ranges().iter().flat_map(|range| {
        // A range of at least 2^width values has every low part. A shorter one maps to the
        // values from the low part of its start to that of its end, which may pass `max` and
        // continue at 0.
        let (low, high) = (range.low & max, range.high & max);
        let (first, second) = if range.high - range.low >= max {
            (Range { low: 0, high: max }, None)
        } else if low <= high {
            (Range { low, high }, None)
        } else {
            (Range { low, high: max }, Some(Range { low: 0, high }))
        };
        [Some(first), second].into_iter().flatten()
    });
    with_bits(width, ranges, set.zeros() & max, set.ones() & max)
}

/// Keeps the values of `operand` whose low bits, as many as `result` is wide, are in `result`.
pub(super) fn low_bits_backward(result: &Set, operand: &mut Set) {
    let width = operand.width();
    let bits = result.width().bits();
    if bits == width.bits() {
        *operand = operand.intersect(result);
        return;
    }
    // The low bits are the remainder by 2^bits, and what is known of them holds in the operand.
    let known = Set::from_bits(width, result.zeros(), result.ones());
    *operand = with_residues(operand, 1 << bits, result.ranges()).intersect(&known);
}

/// The high `width` bits of the members.
fn high_bits(set: &Set, width: Width) -> Set {
    let dropped = set.width().bits() - width.bits();
    // A shift to the right keeps the order of values, so a range maps into the shifted range.
    let ranges = set.ranges().iter().map(|range| Range {
        low: range.low >> dropped,
        high: range.high >> dropped,
    });
    with_bits(width, ranges, set.zeros() >> dropped, set.ones() >> dropped)
}

/// Keeps the values of `operand` whose high bits, as many as `result` is wide, are in `result`.
fn high_bits_backward(result: &Set, operand: &mut Set) {
    let dropped = operand.width().bits() - result.width().bits();
    // The values with the high part `h` are those from `h` followed by zeros to `h` followed by
    // ones.
    let ranges = result.ranges().iter().map(|range| Range {
        low: range.low << dropped,
        high: range.high << dropped | low_ones(dropped),
    });
    let allowed = with_bits(
        operand.width(),
        ranges,
        result.zeros() << dropped,
        result.ones() << dropped,
    );
    *operand = operand.intersect(&allowed);
}

/// The sign extensions of the members to `width`, which is at least theirs.
///
/// With `sign` the sign bit of the operand, the extension of `x` is `x + sign` in the operand's
/// width, minus `sign` in the result's width.
fn sign_extend(set: &Set, width: Width) -> Set {
    let sign = 1 << (set.width().bits() - 1);
    let biased = resize(&set.add_constant(sign), width);
    biased.add_constant(u64::wrapping_neg(sign) & width.max_value())
}

/// The values of width `width` whose sign extension is in `result`: [`sign_extend`] undone step by
/// step. Adding the sign bit undoes itself in the operand's width.
fn sign_extend_preimage(result: &Set, width: Width) -> Set {
    let sign = 1 << (width.bits() - 1);
    resize(&result.add_constant(sign), width).add_constant(sign)
}

/// `high` above `low`.
fn concat(high: &Set, low: &Set) -> Set {
    let bits = low.width().bits();
    let width = width_of(high.width().bits() + bits);
    let join = |high: u64, low: u64| high << bits | low;
    let min = low.min().expect("a nonempty set");
    let max = low.max().expect("a nonempty set");
    // With `h` in a range of `high`, the result lies from the start of that range above the
    // smallest low part to its end above the largest one.
    let ranges = high.ranges().iter().map(|range| Range {
        low: join(range.low, min),
        high: join(range.high, max),
    });
    let zeros = join(high.zeros(), low.zeros());
    let ones = join(high.ones(), low.ones());
    with_bits(width, ranges, zeros, ones)
}

/// The number of bits of a mask of low ones, if `mask` is a single such value other than 0.
fn mask_width(mask: &Set) -> Option<Width> {
    let mask = mask.as_single()?;
    (mask & mask.wrapping_add(1) == 0)
        .then(|| Width::new(mask.count_ones()))
        .flatten()
}

/// `set ^ constant`, if `constant` is 0 or all ones.
fn xor_constant(set: &Set, constant: &Set) -> Option<Set> {
    match constant.as_single()? {
        0 => Some(set.clone()),
        all if all == set.width().max_value() => Some(set.invert()),
        _ => None,
    }
}

/// The known bits of `left ^ right`, as `(zeros, ones)`: known where both operands' bits are.
fn xor_bits(left: &Set, right: &Set) -> (u64, u64) {
    let known = (left.zeros() | left.ones()) & (right.zeros() | right.ones());
    let ones = (left.ones() ^ right.ones()) & known;
    (known & !ones, ones)
}

/// And, or and exclusive or.
fn bitwise(operator: BinaryOperator, left: &Set, right: &Set) -> Set {
    let width = left.width();
    let pairs = [(left, right), (right, left)];
    match operator {
        BinaryOperator::And => {
            // With a mask of low ones, the result is the low bits of the other operand.
            for (value, mask) in pairs {
                if let Some(kept) = mask_width(mask) {
                    return resize(&low_bits(value, kept), width);
                }
            }
            // A result bit is 0 if either bit is, and 1 if both are. `a & b` is at most `a`
            // and at most `b`.
            let zeros = left.zeros() | right.zeros();
            let known = Set::from_bits(width, zeros, left.ones() & right.ones());
            let bound = left.max().min(right.max()).expect("nonempty sets");
            known.intersect(&Set::range(width, 0, bound))
        }
        // De Morgan: `a | b` is `!(!a & !b)`.
        BinaryOperator::Or => {
            bitwise(BinaryOperator::And, &left.invert(), &right.invert()).invert()
        }
        _ => {
            for (value, constant) in pairs {
                if let Some(result) = xor_constant(value, constant) {
                    return result;
                }
            }
            let (zeros, ones) = xor_bits(left, right);
            Set::from_bits(width, zeros, ones)
        }
    }
}

/// Narrows one operand of and, or or exclusive or, given the other one.
fn bitwise_backward(operator: BinaryOperator, result: &Set, operand: &mut Set, other: &Set) {
    let width = operand.width();
    match operator {
        BinaryOperator::And => {
            if let Some(kept) = mask_width(other) {
                low_bits_backward(&resize(result, kept), operand);
                return;
            }
            // A 1 in the result needs a 1 here. A 0 does where the other bit is 1. `a & b` is
            // at most `a`.
            let zeros = result.zeros() & other.ones();
            let known = Set::from_bits(width, zeros, result.ones());
            let least = result.min().unwrap_or(0);
            let bounds = Set::range(width, least, width.max_value());
            *operand = operand.intersect(&known.intersect(&bounds));
        }
        // By De Morgan, the complements of the operands give the complement of the result.
        BinaryOperator::Or => {
            let mut inverted = operand.invert();
            let and = BinaryOperator::And;
            bitwise_backward(and, &result.invert(), &mut inverted, &other.invert());
            *operand = inverted.invert();
        }
        // `a ^ b = r` is the same as `a = r ^ b`.
        _ => {
            let preimage = xor_constant(result, other).unwrap_or_else(|| {
                let (zeros, ones) = xor_bits(result, other);
                Set::from_bits(width, zeros, ones)
            });
            *operand = operand.intersect(&preimage);
        }
    }
}

/// The values of a shift amount, if they are few enough to be handled one by one.
fn amounts(amount: &Set) -> Option<impl Iterator<Item = u64>> {
    let single = amount.as_single();
    let few = few_values(amount, MAX_AMOUNTS);
    (single.is_some() || few.is_some()).then(|| single.into_iter().chain(few.into_iter().flatten()))
}

/// For a shift of a value of `width` bits by `amount`: the distance that has the same effect, and
/// how many bits of the value stay in the result. `None` if no bit stays.
fn shift_distance(operator: BinaryOperator, width: Width, amount: u64) -> Option<(u32, Width)> {
    let largest = u64::from(width.bits() - 1);
    // A signed shift by more than that gives the same copies of the sign bit.
    let amount = if operator == BinaryOperator::ShiftRightSigned {
        amount.min(largest)
    } else {
        amount
    };
    (amount <= largest).then(|| (amount as u32, width_of(width.bits() - amount as u32)))
}

/// `value` shifted by `amount`.
fn shift(operator: BinaryOperator, value: &Set, amount: u64) -> Set {
    let width = value.width();
    let Some((distance, kept)) = shift_distance(operator, width, amount) else {
        return Set::single(width, 0);
    };
    match operator {
        BinaryOperator::ShiftLeft if distance == 0 => value.clone(),
        // The low bits of the value above `distance` zeros.
        BinaryOperator::ShiftLeft => {
            concat(&low_bits(value, kept), &Set::single(width_of(distance), 0))
        }
        // The high bits of the value, extended back to the width.
        BinaryOperator::ShiftRight => resize(&high_bits(value, kept), width),
        _ => sign_extend(&high_bits(value, kept), width),
    }
}

/// Keeps the values that, shifted by `amount`, can be in `result`.
fn shift_backward(operator: BinaryOperator, result: &Set, value: &mut Set, amount: u64) {
    let width = value.width();
    let Some((distance, kept)) = shift_distance(operator, width, amount) else {
        if !result.contains(0) {
            *value = Set::empty(width);
        }
        return;
    };
    match operator {
        BinaryOperator::ShiftLeft => {
            // Only members with `distance` low zeros are results, and their high bits are the low
            // bits of the value.
            let zeros = Set::from_bits(width, low_ones(distance), 0);
            low_bits_backward(&high_bits(&result.intersect(&zeros), kept), value);
        }
        BinaryOperator::ShiftRight => high_bits_backward(&resize(result, kept), value),
        _ => high_bits_backward(&sign_extend_preimage(result, kept), value),
    }
}

/// Narrows the value and the amount of a shift.
fn shifts_backward(operator: BinaryOperator, result: &Set, value: &mut Set, amount: &mut Set) {
    let Some(amounts) = amounts(amount) else {
        return;
    };
    // A solution has one of these amounts, so its value survives the narrowing for that amount,
    // and that amount leaves some value.
    let mut values = Set::empty(value.width());
    let mut possible = Vec::new();
    for shift_amount in amounts {
        let mut narrowed = value.clone();
        shift_backward(operator, result, &mut narrowed, shift_amount);
        if !narrowed.is_empty() {
            values = values.union(&narrowed);
            possible.push(point(shift_amount));
        }
    }
    *value = value.intersect(&values);
    *amount = amount.intersect(&Set::from_ranges(amount.width(), possible));
}
