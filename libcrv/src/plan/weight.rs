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
        product([self, round(count, 0)].into_iter())
    }

    /// The product with `other`, rounded up.
    pub(super) fn and(self, other: Weight) -> Weight {
        product([self, other].into_iter())
    }

    /// This weight, at most `largest`, in units of 2 to the exponent of `largest`,
    /// rounded up.
    pub(crate) fn units_at(self, largest: Weight) -> u128 {
        let shift = largest.exponent - self.exponent;
        let mantissa = u128::from(self.mantissa);
        if shift < 64 {
            mantissa.div_ceil(1 << shift)
        } else {
            u128::from(self.mantissa > 0)
        }
    }
}

/// `value * 2^exponent` rounded up to a mantissa of 64 bits.
pub(super) fn round(value: u128, exponent: u32) -> Weight {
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
    factors.fold(Weight::ONE, |product, factor| {
        let value = u128::from(product.mantissa) * u128::from(factor.mantissa);
        if value == 0 {
            return Weight::default();
        }
        round(value, product.exponent + factor.exponent)
    })
}
