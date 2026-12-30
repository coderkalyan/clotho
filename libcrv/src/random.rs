// SPDX-License-Identifier: MIT

//! Where random decisions come from.

/// A source of random bits, implemented by every `FnMut() -> u64`.
///
/// What is drawn is only as uniform as the source: each word has to be uniformly
/// distributed over all 64-bit values and independent of the others.
pub trait RandomSource {
    /// The next 64 random bits.
    fn next_u64(&mut self) -> u64;
}

impl<F: FnMut() -> u64> RandomSource for F {
    fn next_u64(&mut self) -> u64 {
        self()
    }
}

/// The splitmix64 generator from a fixed seed, for draws whose outcome has to be a
/// property of the problem.
pub(crate) struct SplitMix64(pub(crate) u64);

impl SplitMix64 {
    pub(crate) fn next(&mut self) -> u64 {
        self.0 = self.0.wrapping_add(0x9e37_79b9_7f4a_7c15);
        let mut mixed = self.0;
        mixed = (mixed ^ (mixed >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
        mixed = (mixed ^ (mixed >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
        mixed ^ (mixed >> 31)
    }
}

impl RandomSource for SplitMix64 {
    fn next_u64(&mut self) -> u64 {
        self.next()
    }
}

/// Every random decision goes through this, so that the decisions can be enumerated.
pub(crate) trait Choose {
    /// A uniform value from 0 to `count - 1`, for a `count` from 1 to 2^64.
    fn below(&mut self, count: u128) -> u64;

    /// A uniform value from 0 to `count - 1`, for any `count` above 0.
    fn below_wide(&mut self, count: u128) -> u128 {
        if count <= 1 << 64 {
            return u128::from(self.below(count));
        }
        // Uniform over the numbers up to the next multiple of 2^64, and rejected
        // beyond `count`.
        let high_count = ((count - 1) >> 64) + 1;
        loop {
            let high = u128::from(self.below(high_count));
            let value = high << 64 | u128::from(self.below(1 << 64));
            if value < count {
                return value;
            }
        }
    }
}

/// Decisions made with the bits of a [`RandomSource`], exactly uniform.
///
/// A call draws with `Uniform<dyn RandomSource>`, whatever its caller's source is and
/// also with a generator of the library's own, so that drawing is compiled once.
pub(crate) struct Uniform<'a, R: RandomSource + ?Sized> {
    source: &'a mut R,
}

impl<'a, R: RandomSource + ?Sized> Uniform<'a, R> {
    /// Decisions from the bits of `source`.
    pub(crate) fn new(source: &'a mut R) -> Self {
        Uniform { source }
    }
}

impl<R: RandomSource + ?Sized> Choose for Uniform<'_, R> {
    fn below(&mut self, count: u128) -> u64 {
        debug_assert!((1..=1 << 64).contains(&count), "no such choice: {count}");
        if count == 1 {
            return 0;
        }
        // Only 2^64 does not fit, and a word is uniform over that many values.
        let Ok(count) = u64::try_from(count) else {
            return self.source.next_u64();
        };
        // Multiply and reject (D. Lemire, "Fast Random Integer Generation in an
        // Interval", 2019): the result is the high half of `word * count`. The
        // products with high half `v` are the multiples of `count` from `v * 2^64`
        // to `(v + 1) * 2^64 - 1`. Keeping those whose low half is at least
        // `t = 2^64 mod count` leaves the multiples in an interval of length
        // `2^64 - t`. That length is a multiple of `count`, so there are exactly
        // `(2^64 - t) / count` of them for every `v`: each result is kept for the
        // same number of words.
        loop {
            let product = u128::from(self.source.next_u64()) * u128::from(count);
            let low = product as u64;
            // `t` is below `count`, so most words are kept without the division.
            if low >= count || low >= count.wrapping_neg() % count {
                return (product >> 64) as u64;
            }
        }
    }
}
