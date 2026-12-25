// SPDX-License-Identifier: MIT

//! The widths of expressions.

/// The number of bits of an expression, from 1 to 64.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct Width(u32);

impl Width {
    /// The width of a Boolean, 1 bit.
    pub const BOOLEAN: Width = Width(1);

    /// The width of `bits` bits, or `None` if `bits` is 0 or more than 64.
    pub const fn new(bits: u32) -> Option<Width> {
        match bits {
            1..=64 => Some(Width(bits)),
            _ => None,
        }
    }

    /// The number of bits.
    pub const fn bits(self) -> u32 {
        self.0
    }

    /// The largest unsigned value of this width, which is also the mask of its bits.
    pub(crate) const fn max_value(self) -> u64 {
        u64::MAX >> (64 - self.0)
    }
}
