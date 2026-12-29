// SPDX-License-Identifier: MIT

//! The rules of subtract, multiply, divide, remainder and sum.
//!
//! All arithmetic is modulo 2 to the power of the width. [`Set::add`] and [`Set::subtract`] handle
//! that for sums and differences; the other rules compute with exact integers.

use super::bits::{low_bits, low_bits_backward, resize, shift_backward};
use super::inverse::odd_inverse;
use super::{Domain, with_residues};
use crate::Width;
use crate::model::BinaryOperator;
use crate::set::{MAX_RANGES, Range, Set};

/// The flag of the returned domain says whether these operands can give an undefined result (a
/// divisor that can be 0).
pub(super) fn forward(operator: BinaryOperator, _: Width, left: &Set, right: &Set) -> Domain {
    use BinaryOperator::*;
    let (values, may_be_undefined) = match operator {
        Subtract => (left.subtract(right), false),
        Multiply => (multiply(left, right), false),
        DivideUnsigned | RemainderUnsigned => (
            unsigned_forward(operator, left, &right.without(0)),
            right.contains(0),
        ),
        DivideSigned | RemainderSigned => {
            (signed_forward(operator, left, right), right.contains(0))
        }
        _ => unreachable!("{operator:?} is not arithmetic"),
    };
    Domain {
        values,
        may_be_undefined,
    }
}

/// The outcome is defined and in `result`.
pub(super) fn backward(operator: BinaryOperator, result: &Set, left: &mut Set, right: &mut Set) {
    use BinaryOperator::*;
    match operator {
        // With wrapping too, `a - b = r` holds exactly if `a = r + b`, and if `b = a - r`.
        Subtract => {
            *left = left.intersect(&result.add(right));
            *right = right.intersect(&left.subtract(result));
        }
        Multiply => multiply_backward(result, left, right),
        DivideUnsigned | RemainderUnsigned => unsigned_backward(operator, result, left, right),
        DivideSigned | RemainderSigned => signed_backward(operator, result, left, right),
        _ => unreachable!("{operator:?} is not arithmetic"),
    }
}

/// The sums of the terms so far plus those of the next one, so the known low zeros that all terms
/// share are known of the total.
pub(super) fn sum_forward(width: Width, operands: &[&Set]) -> Set {
    let zero = Set::single(width, 0);
    operands.iter().fold(zero, |total, term| total.add(term))
}

/// With wrapping too, the terms sum to `r` exactly if a term is `r` minus the sum of the others.
/// The others are those before it, narrowed already, and those after it.
pub(super) fn sum_backward(result: &Set, operands: &mut [&mut Set]) {
    let zero = Set::single(result.width(), 0);
    // `after[i]` is the sum of the terms from position `i` on.
    let mut after = vec![zero.clone(); operands.len() + 1];
    for (position, term) in operands.iter().enumerate().rev() {
        after[position] = term.add(&after[position + 1]);
    }
    let mut before = zero;
    for (term, after) in operands.iter_mut().zip(&after[1..]) {
        **term = term.intersect(&result.subtract(&before.add(after)));
        before = before.add(term);
    }
}

/// The product grows with both factors if it cannot wrap. A single factor's low zeros are low
/// zeros of every product, also a wrapped one, because wrapping drops only high bits.
fn multiply(left: &Set, right: &Set) -> Set {
    let width = left.width();
    let max = width.max_value();
    let (left_single, right_single) = (left.as_single(), right.as_single());
    if let (Some(left), Some(right)) = (left_single, right_single) {
        return Set::single(width, left.wrapping_mul(right) & max);
    }
    // The bits below the lowest 1 of the constant; all of them for 0.
    let zeros = left_single.or(right_single).map_or(0, |constant| {
        constant.isolate_lowest_one().wrapping_sub(1) & max
    });
    let multiples = Set::from_bits(width, zeros, 0);
    let (Some(left_max), Some(right_max)) = (left.max(), right.max()) else {
        return Set::empty(width);
    };
    match left_max.checked_mul(right_max) {
        Some(high) if high <= max => {
            let low = left.min().unwrap_or(0) * right.min().unwrap_or(0);
            multiples.intersect(&Set::range(width, low, high))
        }
        _ => multiples,
    }
}

fn multiply_backward(result: &Set, left: &mut Set, right: &mut Set) {
    if let Some(factor) = right.as_single() {
        by_constant_backward(result, factor, left);
    }
    if let Some(factor) = left.as_single() {
        by_constant_backward(result, factor, right);
    }
    narrow_factor(result, right, left);
    if !left.is_empty() {
        narrow_factor(result, left, right);
    }
}

/// Keeps the values whose product with `factor` can be in `result`, also where the product wraps:
/// with `factor = odd * 2^shift`, those whose product with `odd` the shift takes into `result`.
fn by_constant_backward(result: &Set, factor: u64, value: &mut Set) {
    let width = value.width();
    // `narrow_factor` is exact for a constant where no product can wrap.
    let largest = value.max().and_then(|max| max.checked_mul(factor));
    let wraps = largest.is_none_or(|product| product > width.max_value());
    if factor == 0 || !wraps || value.as_single().is_some() || *result == Set::full(width) {
        return;
    }
    let shift = factor.trailing_zeros();
    // What the product with `odd` can be, before the shift.
    let mut shifted = Set::full(width);
    shift_backward(
        BinaryOperator::ShiftLeft,
        result,
        &mut shifted,
        shift.into(),
    );
    let odd = factor >> shift;
    // Only the bits below the shift's reach count.
    let kept = u64::MAX >> (64 - width.bits() + shift);
    if odd & kept == 1 {
        *value = value.intersect(&shifted);
    } else if odd & kept == kept {
        *value = value.intersect(&Set::single(width, 0).subtract(&shifted));
    } else if let Some(members) = shifted.members_up_to(MAX_RANGES as u64) {
        let inverse = odd_inverse(odd);
        let mut values: Vec<u64> = members
            .map(|member| member.wrapping_mul(inverse) & width.max_value())
            .collect();
        values.sort_unstable();
        *value = value.intersect(&Set::from_ranges(
            width,
            values.into_iter().map(Range::single),
        ));
    }
}

/// Removes values of `factor` whose product with no value of `other` is in `result`.
///
/// Only if no product can wrap: then `factor * y` lies in `low..=high` exactly if `factor` is from
/// `ceil(low / y)` to `floor(high / y)` for `y > 0`, and if `low` is 0 for `y = 0`. The bounds
/// below take the loosest `y`.
fn narrow_factor(result: &Set, other: &Set, factor: &mut Set) {
    let max = factor.width().max_value();
    let (Some(smallest), Some(largest), Some(factor_max)) =
        (other.min(), other.max(), factor.max())
    else {
        return;
    };
    if factor_max
        .checked_mul(largest)
        .is_none_or(|product| product > max)
    {
        return;
    }
    // Ranges without 0 have no factor if `other` can only be 0.
    let reachable = result
        .ranges()
        .iter()
        .filter(|range| largest > 0 || range.low == 0);
    let quotients = reachable.map(|range| Range {
        low: range.low.div_ceil(largest.max(1)),
        // A product with 0 is 0 whatever the factor is.
        high: if smallest == 0 && range.low == 0 {
            max
        } else {
            range.high / smallest.max(1)
        },
    });
    *factor = factor.intersect(&Set::from_ranges(factor.width(), quotients));
}

/// Whether `operator`, one of the four division operators, gives the quotient.
fn gives_quotient(operator: BinaryOperator) -> bool {
    matches!(
        operator,
        BinaryOperator::DivideUnsigned | BinaryOperator::DivideSigned
    )
}

/// The quotients or remainders of unsigned values. `divisor` has no 0.
fn unsigned_forward(operator: BinaryOperator, dividend: &Set, divisor: &Set) -> Set {
    if gives_quotient(operator) {
        quotient(dividend, divisor)
    } else {
        remainder(dividend, divisor)
    }
}

/// Divisor values are nonzero in a defined result, so `divisor` loses 0.
fn unsigned_backward(
    operator: BinaryOperator,
    result: &Set,
    dividend: &mut Set,
    divisor: &mut Set,
) {
    *divisor = divisor.without(0);
    if divisor.is_empty() {
        return;
    }
    if gives_quotient(operator) {
        quotient_backward(result, dividend, divisor);
    } else {
        remainder_backward(result, dividend, divisor);
    }
}

/// The quotient grows with the dividend and falls with the divisor. `divisor` has no 0.
fn quotient(dividend: &Set, divisor: &Set) -> Set {
    let [dividend, divisor] = dividend.pairable(divisor);
    let quotients = dividend.ranges().iter().flat_map(|a| {
        divisor.ranges().iter().map(|b| Range {
            low: a.low / b.high,
            high: a.high / b.low,
        })
    });
    Set::from_ranges(dividend.width(), quotients)
}

/// `dividend / divisor = q` means `q * divisor <= dividend <= q * divisor + divisor - 1`. The
/// bounds below take the loosest divisor. `divisor` is nonempty and has no 0.
fn quotient_backward(result: &Set, dividend: &mut Set, divisor: &Set) {
    let width = dividend.width();
    let max = u128::from(width.max_value());
    let (Some(smallest), Some(largest)) = (divisor.min(), divisor.max()) else {
        return;
    };
    let (smallest, largest) = (u128::from(smallest), u128::from(largest));
    let dividends = result.ranges().iter().filter_map(|quotient| {
        let low = u128::from(quotient.low) * smallest;
        let high = u128::from(quotient.high) * largest + largest - 1;
        (low <= max).then(|| Range {
            low: low as u64,
            high: high.min(max) as u64,
        })
    });
    *dividend = dividend.intersect(&Set::from_ranges(width, dividends));
}

/// The remainder by 2^n is the low n bits of the dividend. This is n for such a `divisor` other
/// than 1.
fn power_of_two_bits(divisor: u64) -> Option<Width> {
    Width::new(divisor.trailing_zeros()).filter(|_| divisor.is_power_of_two())
}

/// The remainders of the values of `range` by `divisor`, which is not 0. A range with `low > high`
/// in the answer stands for nothing.
///
/// `divisor` or more consecutive values have every remainder. Fewer have consecutive remainders,
/// which pass from `divisor - 1` to 0 at most once.
fn residues(range: Range, divisor: u64) -> [Range; 2] {
    const NOTHING: Range = Range { low: 1, high: 0 };
    let largest = divisor - 1;
    let all = Range {
        low: 0,
        high: largest,
    };
    if range.high - range.low >= largest {
        return [all, NOTHING];
    }
    let (low, high) = (range.low % divisor, range.high % divisor);
    if low <= high {
        [Range { low, high }, NOTHING]
    } else {
        [Range { low: 0, high }, Range { low, high: largest }]
    }
}

/// By a single divisor, the remainders are the residues of the dividend. Otherwise a remainder is
/// below the divisor and at most the dividend. `divisor` has no 0.
fn remainder(dividend: &Set, divisor: &Set) -> Set {
    let width = dividend.width();
    let (Some(dividend_max), Some(divisor_max)) = (dividend.max(), divisor.max()) else {
        return Set::empty(width);
    };
    match divisor.as_single() {
        Some(divisor) => {
            if let Some(bits) = power_of_two_bits(divisor) {
                return resize(&low_bits(dividend, bits), width);
            }
            let ranges = dividend.ranges().iter();
            let remainders = ranges.flat_map(|&range| residues(range, divisor));
            Set::from_ranges(width, remainders)
        }
        None => Set::range(width, 0, dividend_max.min(divisor_max - 1)),
    }
}

/// By a single divisor, the dividend keeps the values whose remainder is in `result`. Other
/// divisors remove nothing.
fn remainder_backward(result: &Set, dividend: &mut Set, divisor: &Set) {
    let Some(divisor) = divisor.as_single() else {
        return;
    };
    if let Some(bits) = power_of_two_bits(divisor) {
        // A result of `divisor` or more is not a remainder, and `resize` leaves it out.
        low_bits_backward(&resize(result, bits), dividend);
    } else {
        *dividend = with_residues(dividend, divisor, result.ranges());
    }
}

/// `set`, or `0 - set` modulo 2 to the power of the width if `negative`.
fn with_sign(set: Set, negative: bool) -> Set {
    if negative {
        Set::single(set.width(), 0).subtract(&set)
    } else {
        set
    }
}

/// The two parts of `set` by sign, each as magnitudes and with whether it is the negative one.
///
/// Signed division truncates toward 0, so it divides the magnitudes and then applies the sign.
/// Every magnitude fits the width, that of the minimum too.
fn by_sign(set: &Set) -> [(bool, Set); 2] {
    let max = set.width().max_value();
    let sign = max / 2 + 1;
    let nonnegative = set.intersect(&Set::range(set.width(), 0, sign - 1));
    let negative = set.intersect(&Set::range(set.width(), sign, max));
    [(false, nonnegative), (true, with_sign(negative, true))]
}

/// A quotient is negative if the signs differ, a remainder if the dividend is negative. At width
/// `w`, `minimum / -1` gives the magnitude 2^(w-1), whose bits are the minimum, as required.
fn is_negated(operator: BinaryOperator, left_negative: bool, right_negative: bool) -> bool {
    left_negative != (gives_quotient(operator) && right_negative)
}

/// The union over the four pairs of signs.
fn signed_forward(operator: BinaryOperator, left: &Set, right: &Set) -> Set {
    let divisors = by_sign(&right.without(0));
    let mut result = Set::empty(left.width());
    for (left_negative, dividend) in by_sign(left) {
        for (right_negative, divisor) in &divisors {
            let magnitudes = unsigned_forward(operator, &dividend, divisor);
            let negated = is_negated(operator, left_negative, *right_negative);
            result = result.union(&with_sign(magnitudes, negated));
        }
    }
    result
}

/// For each pair of signs, the unsigned rule narrows the magnitudes against those whose signed
/// result is in `result`; negation is its own inverse. An operand keeps what some pair keeps.
fn signed_backward(operator: BinaryOperator, result: &Set, left: &mut Set, right: &mut Set) {
    let targets = [result.clone(), with_sign(result.clone(), true)];
    let mut kept_left = Set::empty(left.width());
    let mut kept_right = Set::empty(right.width());
    let divisors = by_sign(right);
    for (left_negative, dividends) in by_sign(left) {
        for (right_negative, divisors) in &divisors {
            let negated = is_negated(operator, left_negative, *right_negative);
            let (mut dividend, mut divisor) = (dividends.clone(), divisors.clone());
            unsigned_backward(
                operator,
                &targets[usize::from(negated)],
                &mut dividend,
                &mut divisor,
            );
            // Without both, this pair of signs has no solution.
            if !dividend.is_empty() && !divisor.is_empty() {
                kept_left = kept_left.union(&with_sign(dividend, left_negative));
                kept_right = kept_right.union(&with_sign(divisor, *right_negative));
            }
        }
    }
    *left = left.intersect(&kept_left);
    *right = right.intersect(&kept_right);
}
