// SPDX-License-Identifier: MIT

//! Numbers beyond any integer type, for the bounds `U` of plans and their splits.

/// A number of at least 0, `mantissa * 2^exponent`. The mantissa has all of its bits
/// if the exponent is not 0, so that the order of the fields is that of the numbers.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, PartialOrd, Ord)]
pub(crate) struct Weight {
    pub(super) exponent: u32,
    pub(super) mantissa: u64,
}

impl Weight {
    pub(crate) const ONE: Weight = Weight {
        exponent: 0,
        mantissa: 1,
    };

    /// The product with `count`, which is above 0, rounded up.
    pub(crate) fn times(self, count: u128) -> Weight {
        self.and(round(count, 0))
    }

    /// The product with `other`, rounded up.
    pub(crate) fn and(self, other: Weight) -> Weight {
        let value = u128::from(self.mantissa) * u128::from(other.mantissa);
        round(value, self.exponent + other.exponent)
    }

    /// This weight in units of `2^top`, rounded up; `top` is at least its exponent.
    /// So weights in units of the largest one's exponent keep their proportions, and
    /// none becomes 0.
    pub(crate) fn units(self, top: u32) -> u64 {
        let shift = top - self.exponent;
        if shift < 64 {
            (self.mantissa >> shift) + u64::from(self.mantissa & ((1 << shift) - 1) != 0)
        } else {
            u64::from(self.mantissa != 0)
        }
    }

    /// The exponent of the unit, for [`units`](Self::units).
    pub(crate) fn exponent(self) -> u32 {
        self.exponent
    }

    /// The quotient by `divisor`, which is above 0 and at most this number. Below
    /// 2^64 it is the nearest integer: a quotient that is a whole number comes out
    /// exactly while the errors of rounding add up to less than one half.
    pub(super) fn divided_by(self, divisor: Weight) -> Weight {
        let up = self.mantissa.leading_zeros();
        let down = divisor.mantissa.leading_zeros();
        // With the top bits of both mantissas set, the quotient has 64 or 65 bits.
        let dividend = u128::from(self.mantissa << up) << 64;
        let quotient = dividend / u128::from(divisor.mantissa << down);
        // The result is `quotient * 2^exponent`.
        let exponent = i64::from(self.exponent) - i64::from(divisor.exponent) + i64::from(down)
            - i64::from(up)
            - 64;
        match u32::try_from(exponent) {
            Ok(exponent) => round(quotient, exponent),
            Err(_) => {
                let shift = -exponent;
                round((quotient + (1 << (shift - 1))) >> shift, 0)
            }
        }
    }
}

/// `value * 2^exponent` rounded up to a mantissa of 64 bits. 0 is the default.
pub(super) fn round(value: u128, exponent: u32) -> Weight {
    if value == 0 {
        return Weight::default();
    }
    let length = 128 - value.leading_zeros();
    if length <= 64 {
        return Weight {
            exponent,
            mantissa: value as u64,
        };
    }
    let mut shift = length - 64;
    let mut mantissa = (value >> shift) + u128::from(value & ((1 << shift) - 1) != 0);
    if mantissa >> 64 != 0 {
        mantissa >>= 1;
        shift += 1;
    }
    Weight {
        exponent: exponent + shift,
        mantissa: mantissa as u64,
    }
}

/// The product of the weights, rounded up.
pub(super) fn product(factors: impl Iterator<Item = Weight>) -> Weight {
    factors.fold(Weight::ONE, Weight::and)
}
