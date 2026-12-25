// SPDX-License-Identifier: MIT

//! Sets of unsigned values of one width: the values that a variable or an expression can still take.
//!
//! A set is a list of ranges plus known bits. A value is a member if it lies in one of the ranges,
//! has a 0 in every bit of `zeros` and has a 1 in every bit of `ones`. Ranges express bounds and
//! known bits express alignment.
//!
//! Every [`Set`] has these properties:
//!
//! 1. The ranges are sorted, disjoint and not adjacent, and `low <= high <= max` in each.
//! 2. Both ends of every range are members.
//! 3. No bit is in both `zeros` and `ones`, and neither has a bit above the width.
//! 4. A bit that is 0 in every value of every range is in `zeros`; likewise for 1 and `ones`.
//!    The empty set has no ranges and no known bits.
//! 5. There are at most [`MAX_RANGES`] ranges.
//!
//! An operation never drops a value that belongs in its result, but the result may contain more.

use smallvec::SmallVec;

use crate::Width;

/// The most ranges a set holds. An operation that would need more closes the smallest gaps between
/// neighboring ranges, the leftmost first among equal ones.
pub(crate) const MAX_RANGES: usize = 64;

/// The values from `low` to `high`, both included.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(crate) struct Range {
    pub low: u64,
    pub high: u64,
}

type Ranges = SmallVec<[Range; 2]>;

/// A set of values of one width. Sets with the same members can differ in their ranges and known
/// bits, and `==` compares those.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub(crate) struct Set {
    width: Width,
    zeros: u64,
    ones: u64,
    ranges: Ranges,
}

impl Set {
    pub(crate) fn empty(width: Width) -> Set {
        Set::normalized(width, 0, 0, [])
    }

    pub(crate) fn full(width: Width) -> Set {
        Set::range(width, 0, width.max_value())
    }

    /// The set of `value` alone. Panics if `value` does not fit the width.
    pub(crate) fn single(width: Width, value: u64) -> Set {
        Set::range(width, value, value)
    }

    /// The values from `low` to `high`; empty if `low > high`. Panics if `high` does not fit the
    /// width.
    pub(crate) fn range(width: Width, low: u64, high: u64) -> Set {
        Set::from_ranges(width, [Range { low, high }])
    }

    /// The values of all `ranges`, which may come in any order and may overlap or touch. A range
    /// with `low > high` adds nothing. Panics if the `high` of any range does not fit the width.
    pub(crate) fn from_ranges(width: Width, ranges: impl IntoIterator<Item = Range>) -> Set {
        let mut sorted: Ranges = ranges
            .into_iter()
            .inspect(|range| assert_fits(width, range.high))
            .filter(|range| range.low <= range.high)
            .collect();
        sorted.sort_unstable_by_key(|range| range.low);
        Set::normalized(width, 0, 0, sorted)
    }

    /// Every value of the width that has these known bits; empty if a bit is in both masks. Panics
    /// if either mask has a bit above the width.
    pub(crate) fn from_bits(width: Width, zeros: u64, ones: u64) -> Set {
        assert_fits(width, zeros);
        assert_fits(width, ones);
        let all = Range {
            low: 0,
            high: width.max_value(),
        };
        Set::normalized(width, zeros, ones, [all])
    }

    /// The members of `sorted` that have the given known bits, merged down to [`MAX_RANGES`]
    /// ranges. Every set is built here.
    ///
    /// `sorted` is ordered by `low`; its ranges may overlap or touch, and each has
    /// `low <= high <= max`. The masks have no bit above the width, but they may conflict.
    fn normalized(
        width: Width,
        mut zeros: u64,
        mut ones: u64,
        sorted: impl IntoIterator<Item = Range>,
    ) -> Set {
        let max = width.max_value();
        let mut ranges = Ranges::new();
        if zeros & ones == 0 {
            for range in sorted {
                // Move both ends inward to values that have the known bits. This keeps every
                // member, and keeps the ranges ordered by `low`.
                let low = matching_at_least(range.low, zeros, ones, max);
                let high = matching_at_most(range.high, zeros, ones, max);
                let (Some(low), Some(high)) = (low, high) else {
                    continue;
                };
                if low > high {
                    continue;
                }
                match ranges.last_mut() {
                    // Saturating: a range that ends at `u64::MAX` reaches every later one.
                    Some(last) if low <= last.high.saturating_add(1) => {
                        last.high = last.high.max(high);
                    }
                    _ => ranges.push(Range { low, high }),
                }
            }
        }
        limit_ranges(&mut ranges);
        if ranges.is_empty() {
            (zeros, ones) = (0, 0);
        } else {
            // This moves no range end: each end is a value of its range, so it already has every
            // bit that all values of the ranges share. For the same reason the masks stay
            // disjoint.
            let (range_zeros, range_ones) = implied_bits(&ranges, max);
            zeros |= range_zeros;
            ones |= range_ones;
        }
        let set = Set {
            width,
            zeros,
            ones,
            ranges,
        };
        if cfg!(debug_assertions) {
            set.check();
        }
        set
    }

    /// Asserts the properties listed in the module documentation.
    fn check(&self) {
        let max = self.width.max_value();
        assert!(self.ranges.len() <= MAX_RANGES);
        for range in &self.ranges {
            assert!(range.low <= range.high && range.high <= max);
            assert!(self.has_known_bits(range.low) && self.has_known_bits(range.high));
        }
        for pair in self.ranges.windows(2) {
            assert!(pair[0].high.saturating_add(1) < pair[1].low);
        }
        assert_eq!(self.zeros & self.ones, 0);
        assert_eq!((self.zeros | self.ones) & !max, 0);
        if self.ranges.is_empty() {
            assert_eq!((self.zeros, self.ones), (0, 0));
        } else {
            let (range_zeros, range_ones) = implied_bits(&self.ranges, max);
            assert_eq!(self.zeros & range_zeros, range_zeros);
            assert_eq!(self.ones & range_ones, range_ones);
        }
    }

    pub(crate) fn width(&self) -> Width {
        self.width
    }

    pub(crate) fn ranges(&self) -> &[Range] {
        &self.ranges
    }

    /// The bits that are 0 in every member.
    pub(crate) fn zeros(&self) -> u64 {
        self.zeros
    }

    /// The bits that are 1 in every member.
    pub(crate) fn ones(&self) -> u64 {
        self.ones
    }

    pub(crate) fn is_empty(&self) -> bool {
        self.ranges.is_empty()
    }

    /// The member, if there is exactly one.
    pub(crate) fn as_single(&self) -> Option<u64> {
        // Both ends of a range are members, so a second range or `low < high` means two members.
        match self.ranges[..] {
            [Range { low, high }] if low == high => Some(low),
            _ => None,
        }
    }

    /// The smallest member.
    pub(crate) fn min(&self) -> Option<u64> {
        self.ranges.first().map(|range| range.low)
    }

    /// The largest member.
    pub(crate) fn max(&self) -> Option<u64> {
        self.ranges.last().map(|range| range.high)
    }

    pub(crate) fn contains(&self, value: u64) -> bool {
        // No range reaches past the width, so a value that does not fit is in none.
        self.has_known_bits(value) && self.range_holding(value).is_some()
    }

    fn has_known_bits(&self, value: u64) -> bool {
        value & self.zeros == 0 && value & self.ones == self.ones
    }

    /// The range that `value` lies in.
    fn range_holding(&self, value: u64) -> Option<Range> {
        let index = self.ranges.partition_point(|range| range.high < value);
        self.ranges
            .get(index)
            .copied()
            .filter(|range| range.low <= value)
    }

    /// The bits of the width that are not known.
    fn free_bits(&self) -> u64 {
        self.width.max_value() & !(self.zeros | self.ones)
    }

    /// How many values below `value` have the known bits. `value` must have them itself.
    ///
    /// Such values are ordered as their free bits are, so the result is the free bits of `value`
    /// packed together, lowest first.
    fn rank(&self, value: u64) -> u64 {
        debug_assert!(self.has_known_bits(value));
        let mut rank = 0;
        let mut position = 0;
        let mut free = self.free_bits();
        while free != 0 {
            let lowest_free = free.isolate_lowest_one();
            if value & lowest_free != 0 {
                rank |= 1 << position;
            }
            position += 1;
            free ^= lowest_free;
        }
        rank
    }

    /// The inverse of [`Set::rank`]: the value with the known bits whose free bits are the bits of
    /// `rank`, lowest first.
    fn value_of_rank(&self, mut rank: u64) -> u64 {
        let mut value = self.ones;
        let mut free = self.free_bits();
        while free != 0 {
            let lowest_free = free.isolate_lowest_one();
            if rank & 1 != 0 {
                value |= lowest_free;
            }
            rank >>= 1;
            free ^= lowest_free;
        }
        value
    }

    /// The number of members.
    pub(crate) fn count(&self) -> u128 {
        // Both ends are members, so a range holds one more than the difference of their ranks.
        self.ranges
            .iter()
            .map(|range| u128::from(self.rank(range.high) - self.rank(range.low)) + 1)
            .sum()
    }

    /// The member with `index` smaller members. Panics if there are not that many members.
    pub(crate) fn nth(&self, mut index: u64) -> u64 {
        for range in &self.ranges {
            let first = self.rank(range.low);
            let last = self.rank(range.high);
            if index <= last - first {
                return self.value_of_rank(first + index);
            }
            // `index` exceeds `last - first`, so this neither overflows nor goes below 0.
            index -= last - first + 1;
        }
        panic!("index out of range");
    }

    /// Whether every member is a member of `other`. `true` is always right; `false` may be wrong
    /// if the known bits of either set exclude values inside its ranges.
    pub(crate) fn is_subset(&self, other: &Set) -> bool {
        self.assert_same_width(other);
        // The empty set has no known bits, so the test of the masks does not apply to it.
        self.is_empty()
            || (other.zeros & !self.zeros == 0
                && other.ones & !self.ones == 0
                && self.ranges.iter().all(|range| {
                    other
                        .range_holding(range.low)
                        .is_some_and(|holder| range.high <= holder.high)
                }))
    }

    /// Whether no value is a member of both. The answer is as reliable as that of
    /// [`Set::is_subset`].
    pub(crate) fn is_disjoint(&self, other: &Set) -> bool {
        self.intersect(other).is_empty()
    }

    fn assert_same_width(&self, other: &Set) {
        assert_eq!(self.width, other.width, "sets of different widths");
    }

    /// The members of both sets; exact unless [`MAX_RANGES`] is reached.
    pub(crate) fn intersect(&self, other: &Set) -> Set {
        self.assert_same_width(other);
        let mut overlaps = Ranges::new();
        let (mut mine, mut theirs) = (0, 0);
        while mine < self.ranges.len() && theirs < other.ranges.len() {
            let (first, second) = (self.ranges[mine], other.ranges[theirs]);
            let low = first.low.max(second.low);
            let high = first.high.min(second.high);
            if low <= high {
                overlaps.push(Range { low, high });
            }
            // The range that ends first overlaps no later range of the other set.
            if first.high < second.high {
                mine += 1;
            } else {
                theirs += 1;
            }
        }
        Set::normalized(
            self.width,
            self.zeros | other.zeros,
            self.ones | other.ones,
            overlaps,
        )
    }

    /// The members of either set, and possibly more.
    pub(crate) fn union(&self, other: &Set) -> Set {
        self.assert_same_width(other);
        // The empty set has no known bits, so it would erase those of the other operand.
        if self.is_empty() {
            return other.clone();
        }
        if other.is_empty() {
            return self.clone();
        }
        let mut both: Ranges = self.ranges.iter().chain(&other.ranges).copied().collect();
        both.sort_unstable_by_key(|range| range.low);
        Set::normalized(
            self.width,
            self.zeros & other.zeros,
            self.ones & other.ones,
            both,
        )
    }

    /// The values that are not members, and possibly more.
    pub(crate) fn complement(&self) -> Set {
        let max = self.width.max_value();
        let mut rest = Ranges::new();
        // The smallest value after the ranges left out so far, if the width has one.
        let mut next = Some(0);
        // Leave out only the ranges in which every value is a member. A range with a value that
        // lacks the known bits stays, because that value belongs in the result.
        for range in &self.ranges {
            if self.rank(range.high) - self.rank(range.low) != range.high - range.low {
                continue;
            }
            if let Some(low) = next
                && low < range.low
            {
                rest.push(Range {
                    low,
                    high: range.low - 1,
                });
            }
            next = (range.high < max).then(|| range.high + 1);
        }
        rest.extend(next.map(|low| Range { low, high: max }));
        Set::normalized(self.width, 0, 0, rest)
    }

    /// The members other than `value`; exact unless [`MAX_RANGES`] is reached. Panics if `value`
    /// does not fit the width.
    pub(crate) fn without(&self, value: u64) -> Set {
        assert_fits(self.width, value);
        if !self.contains(value) {
            return self.clone();
        }
        let pieces = self.ranges.iter().flat_map(|&range| {
            if value < range.low || range.high < value {
                [Some(range), None]
            } else {
                // Neither `value - 1` nor `value + 1` is computed unless it lies in the range.
                [
                    (range.low < value).then(|| Range {
                        low: range.low,
                        high: value - 1,
                    }),
                    (value < range.high).then(|| Range {
                        low: value + 1,
                        high: range.high,
                    }),
                ]
            }
        });
        Set::normalized(self.width, self.zeros, self.ones, pieces.flatten())
    }

    /// The sums `x + value`, modulo 2 to the power of the width, of all members `x`, and possibly
    /// more. Panics if `value` does not fit the width.
    pub(crate) fn add_constant(&self, value: u64) -> Set {
        assert_fits(self.width, value);
        let max = self.width.max_value();
        let mut shifted = Ranges::new();
        for range in &self.ranges {
            // 2 to the power of the width divides 2^64, so wrapping and then masking is right.
            let low = range.low.wrapping_add(value) & max;
            let high = range.high.wrapping_add(value) & max;
            if low <= high {
                shifted.push(Range { low, high });
            } else {
                // The range passes `max` and continues at 0.
                shifted.push(Range { low, high: max });
                shifted.push(Range { low: 0, high });
            }
        }
        shifted.sort_unstable_by_key(|range| range.low);
        let (zeros, ones) = self.known_bits_of_sum(value);
        Set::normalized(self.width, zeros, ones, shifted)
    }

    /// The bits of `x + addend` that are the same for every `x` with the known bits, as
    /// `(zeros, ones)`, as far as each bit of `x` and the carry into it are known.
    fn known_bits_of_sum(&self, addend: u64) -> (u64, u64) {
        let (mut zeros, mut ones) = (0, 0);
        for bit in 0..self.width.bits() {
            let mask = 1 << bit;
            let below = mask - 1;
            // The carry into this bit does not decrease as the lower bits of `x` grow, so it is
            // known if the smallest and the largest lower bits `x` can have give the same carry.
            // The sums cannot overflow: each term is below 2^63.
            let least_carry = (self.ones & below) + (addend & below) >= mask;
            let most_carry = (!self.zeros & below) + (addend & below) >= mask;
            if (self.zeros | self.ones) & mask == 0 || least_carry != most_carry {
                continue;
            }
            if ((self.ones ^ addend) & mask != 0) != least_carry {
                ones |= mask;
            } else {
                zeros |= mask;
            }
        }
        (zeros, ones)
    }

    /// The complements `!x`, within the width, of all members `x`.
    pub(crate) fn invert(&self) -> Set {
        let max = self.width.max_value();
        // Complementing reverses the order of values and exchanges known zeros and ones.
        let mirrored = self.ranges.iter().rev().map(|range| Range {
            low: range.high ^ max,
            high: range.low ^ max,
        });
        Set::normalized(self.width, self.ones, self.zeros, mirrored)
    }
}

/// Panics if `value` has a bit above `width`.
fn assert_fits(width: Width, value: u64) {
    assert!(value <= width.max_value(), "value wider than the set");
}

/// The smallest value from `value` to `max` that has 0 in the bits of `zeros` and 1 in the bits of
/// `ones`. `max` is all ones up to the width, `value` and the masks are at most `max`, and the
/// masks are disjoint.
fn matching_at_least(value: u64, zeros: u64, ones: u64, max: u64) -> Option<u64> {
    let conflicts = (value & zeros) | (!value & ones);
    if conflicts == 0 {
        return Some(value);
    }
    // A larger result first differs from `value` at some bit, where it has 1 and `value` has 0.
    // Above that bit it equals `value`, so the bit is at or above the highest conflict. The lowest
    // bit that can be raised in this way gives the smallest result.
    let highest_conflict = 1 << conflicts.ilog2();
    let raised = if value & highest_conflict == 0 {
        // The conflicting bit must be 1, so raising it removes the conflict.
        highest_conflict
    } else {
        // The conflicting bit must be 0, so a free bit above it that is 0 has to be raised.
        let above = !(highest_conflict | (highest_conflict - 1));
        let candidates = !(value | zeros | ones) & above & max;
        if candidates == 0 {
            return None;
        }
        candidates.isolate_lowest_one()
    };
    let below = raised - 1;
    // Keep `value` above the raised bit, and make the bits below it as small as `ones` allows.
    Some((value & !below) | raised | (ones & below))
}

/// The largest value up to `value` with these known bits, under the same conditions as
/// [`matching_at_least`].
fn matching_at_most(value: u64, zeros: u64, ones: u64, max: u64) -> Option<u64> {
    // `x ^ max` reverses the order of values and exchanges the two kinds of known bit.
    matching_at_least(value ^ max, ones, zeros, max).map(|found| found ^ max)
}

/// Closes the smallest gaps between sorted, separate ranges until at most [`MAX_RANGES`] are left.
fn limit_ranges(ranges: &mut Ranges) {
    if ranges.len() <= MAX_RANGES {
        return;
    }
    // Closing one gap leaves the sizes of the others alone, so they can all be chosen at once.
    // Sorting by size and then position puts the leftmost first among equal gaps.
    let mut gaps: Vec<(u64, usize)> = ranges
        .windows(2)
        .enumerate()
        .map(|(position, pair)| (pair[1].low - pair[0].high, position))
        .collect();
    gaps.sort_unstable();
    // `joins[i]` says that range `i` is merged into the one before it.
    let mut joins = vec![false; ranges.len()];
    for &(_, position) in &gaps[..ranges.len() - MAX_RANGES] {
        joins[position + 1] = true;
    }
    let mut last = 0;
    for (index, &join) in joins.iter().enumerate().skip(1) {
        if join {
            ranges[last].high = ranges[index].high;
        } else {
            last += 1;
            ranges[last] = ranges[index];
        }
    }
    ranges.truncate(last + 1);
}

/// The bits that are 0, and those that are 1, in every value of every range, as `(zeros, ones)`.
/// `ranges` is not empty.
fn implied_bits(ranges: &[Range], max: u64) -> (u64, u64) {
    ranges.iter().fold((max, max), |(zeros, ones), range| {
        // The values of a range agree above the highest bit in which its ends differ. From that
        // bit down, every bit takes both values somewhere in the range.
        let differing = range.low ^ range.high;
        let varying = u64::MAX.checked_shr(differing.leading_zeros()).unwrap_or(0);
        let shared = max & !varying;
        (zeros & shared & !range.low, ones & shared & range.low)
    })
}

#[cfg(test)]
mod tests;
