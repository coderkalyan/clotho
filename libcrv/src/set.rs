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
//! 4. A bit that is 0 in every value of every range is in `zeros`; likewise for 1 and `ones`. The
//!    masks can hold more bits than that. The empty set has no ranges and no known bits.
//! 5. There are at most [`MAX_RANGES`] ranges.
//!
//! An operation never drops a value that belongs in its result, but the result may contain more.
//! [`Set::intersect`] and [`Set::without`] also return only members of `self`, so they never make a
//! set larger.

use std::borrow::Cow;

use smallvec::SmallVec;

use crate::Width;

/// The most ranges a set holds. An operation that would need more closes the smallest gaps between
/// neighboring ranges, the leftmost first among equal ones. [`Set::intersect`] and
/// [`Set::without`] do something else, because closing a gap can add a value that `self` lacks.
pub(crate) const MAX_RANGES: usize = 64;

/// The most pairs of ranges that [`Set::add`] combines, and quotients likewise. With more, both
/// sets are first coarsened to [`PAIRED_RANGES`].
const MAX_PAIRS: usize = 256;

/// The square root of [`MAX_PAIRS`].
const PAIRED_RANGES: usize = 16;

/// The values from `low` to `high`, both included.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(crate) struct Range {
    pub low: u64,
    pub high: u64,
}

impl Range {
    /// The range that holds `value` alone.
    pub(crate) fn single(value: u64) -> Range {
        Range {
            low: value,
            high: value,
        }
    }
}

/// The values from 0 to `max` that are in none of `ranges`, which are sorted and disjoint.
pub(crate) fn gaps(ranges: &[Range], max: u64) -> impl Iterator<Item = Range> {
    let lows = std::iter::once(Some(0)).chain(ranges.iter().map(|range| range.high.checked_add(1)));
    let highs = ranges.iter().map(|range| range.low.checked_sub(1));
    lows.zip(highs.chain([Some(max)]))
        .filter_map(|(low, high)| Some((low?, high?)))
        .filter(move |&(low, high)| low <= high && low <= max)
        .map(|(low, high)| Range { low, high })
}

/// The values that are in both lists, each sorted and disjoint.
pub(crate) fn overlaps(first: &[Range], second: &[Range]) -> Ranges {
    let (mut i, mut j) = (0, 0);
    let mut overlaps = Ranges::new();
    while let (Some(a), Some(b)) = (first.get(i), second.get(j)) {
        let (low, high) = (a.low.max(b.low), a.high.min(b.high));
        if low <= high {
            overlaps.push(Range { low, high });
        }
        // The range that ends first overlaps no later range of the other list.
        if a.high < b.high {
            i += 1;
        } else {
            j += 1;
        }
    }
    overlaps
}

pub(crate) type Ranges = SmallVec<[Range; 2]>;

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
    /// ranges. The arguments are as for [`matching_ranges`].
    fn normalized(
        width: Width,
        zeros: u64,
        ones: u64,
        sorted: impl IntoIterator<Item = Range>,
    ) -> Set {
        let ranges = matching_ranges(width.max_value(), zeros, ones, sorted);
        Set::assemble(width, zeros, ones, ranges)
    }

    /// The set of `ranges`, merged down to [`MAX_RANGES`], where `ranges` comes from
    /// [`matching_ranges`] with these known bits. Every set is built here.
    fn assemble(width: Width, mut zeros: u64, mut ones: u64, mut ranges: Ranges) -> Set {
        if ranges.is_empty() {
            (zeros, ones) = (0, 0);
        } else {
            // This moves no range end: each end is a value of its range, so it already has every
            // bit that all values of the ranges share. For the same reason the masks stay
            // disjoint. It comes before merging, which adds values that can lack these bits.
            let (range_zeros, range_ones) = implied_bits(&ranges, width.max_value());
            zeros |= range_zeros;
            ones |= range_ones;
        }
        // Merging keeps range ends, so they stay members.
        limit_ranges(&mut ranges, MAX_RANGES);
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
        for (low, mask) in runs(self.free_bits()) {
            rank |= (value >> low & mask) << position;
            position += mask.count_ones();
        }
        rank
    }

    /// The inverse of [`Set::rank`]: the value with the known bits whose free bits are the bits of
    /// `rank`, lowest first.
    fn value_of_rank(&self, mut rank: u64) -> u64 {
        let mut value = self.ones;
        for (low, mask) in runs(self.free_bits()) {
            value |= (rank & mask) << low;
            // A run of all 64 bits leaves nothing of the rank.
            rank = rank.checked_shr(mask.count_ones()).unwrap_or(0);
        }
        value
    }

    /// Whether every value of `range`, one of the ranges of this set, is a member.
    fn holds_every_value(&self, range: Range) -> bool {
        // Each bit up to the highest one in which the ends differ takes both values within the
        // range, so a known bit there excludes some value. The bits above are the same in every
        // value of the range, and the ends have the known bits.
        (self.zeros | self.ones) & varying_bits(range) == 0
    }

    /// The number of members in `range`, one of the ranges of this set, less 1. Both ends are
    /// members, so there is at least one.
    fn last_offset(&self, range: Range) -> u64 {
        if self.holds_every_value(range) {
            range.high - range.low
        } else {
            self.rank(range.high) - self.rank(range.low)
        }
    }

    /// The number of members.
    pub(crate) fn count(&self) -> u128 {
        self.ranges
            .iter()
            .map(|&range| u128::from(self.last_offset(range)) + 1)
            .sum()
    }

    /// The members in ascending order, if there are at most `limit`.
    pub(crate) fn members_up_to(&self, limit: u64) -> Option<impl Iterator<Item = u64>> {
        let count = self.count();
        (count <= u128::from(limit)).then(|| (0..count as u64).map(|index| self.nth(index)))
    }

    /// The number of members below `value`, if it is one: the inverse of [`Set::nth`].
    pub(crate) fn index_of(&self, value: u64) -> Option<u64> {
        if !self.contains(value) {
            return None;
        }
        let mut below = 0;
        for &range in &self.ranges {
            if value <= range.high {
                let offset = if self.holds_every_value(range) {
                    value - range.low
                } else {
                    self.rank(value) - self.rank(range.low)
                };
                return Some(below + offset);
            }
            // `value` is a member above this range, so its count does not overflow.
            below += self.last_offset(range) + 1;
        }
        unreachable!("a member is in a range")
    }

    /// The member with `index` smaller members. Panics if there are not that many members.
    pub(crate) fn nth(&self, mut index: u64) -> u64 {
        for &range in &self.ranges {
            let last_offset = self.last_offset(range);
            if index <= last_offset {
                return if self.holds_every_value(range) {
                    range.low + index
                } else {
                    self.value_of_rank(self.rank(range.low) + index)
                };
            }
            // `index` exceeds `last_offset`, so this neither overflows nor goes below 0.
            index -= last_offset + 1;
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

    /// Whether no value is a member of both. The answer is always exact.
    pub(crate) fn is_disjoint(&self, other: &Set) -> bool {
        self.intersect(other).is_empty()
    }

    fn assert_same_width(&self, other: &Set) {
        assert_eq!(self.width, other.width, "sets of different widths");
    }

    /// The members of both sets, and possibly more members of `self`, but never a value that
    /// `self` lacks. Exact unless the result would need more than [`MAX_RANGES`] ranges; then it
    /// is the members of `self` that have the known bits of both and lie between the smallest and
    /// the largest common member.
    pub(crate) fn intersect(&self, other: &Set) -> Set {
        self.assert_same_width(other);
        self.intersect_sorted(&other.ranges, other.zeros, other.ones)
    }

    /// The members that lie in one of `ranges`, which are sorted, disjoint and within the width,
    /// and may be any number. What is kept when the result would have too many ranges is as for
    /// [`Set::intersect`].
    pub(crate) fn intersect_ranges(&self, ranges: &[Range]) -> Set {
        self.intersect_sorted(ranges, 0, 0)
    }

    /// The members that lie in one of `theirs_ranges` and have the known bits.
    fn intersect_sorted(&self, theirs_ranges: &[Range], zeros: u64, ones: u64) -> Set {
        let overlaps = overlaps(&self.ranges, theirs_ranges);
        let max = self.width.max_value();
        let (zeros, ones) = (self.zeros | zeros, self.ones | ones);
        let mut ranges = matching_ranges(max, zeros, ones, overlaps);
        if ranges.len() > MAX_RANGES {
            // Clipping the ranges of `self` adds no range and no value to them.
            let (least, greatest) = (ranges[0].low, ranges[ranges.len() - 1].high);
            let clipped = self.ranges.iter().filter_map(|range| {
                let low = range.low.max(least);
                let high = range.high.min(greatest);
                (low <= high).then_some(Range { low, high })
            });
            ranges = matching_ranges(max, zeros, ones, clipped);
        }
        Set::assemble(self.width, zeros, ones, ranges)
    }

    /// The members of either set, and possibly more. The union with an empty set is the other set
    /// unchanged, known bits included.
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

    /// [`union`](Self::union) of any number of sets of `width`, sorting their ranges once.
    pub(crate) fn union_all<'a>(width: Width, sets: impl Iterator<Item = &'a Set>) -> Set {
        let (mut zeros, mut ones) = (width.max_value(), width.max_value());
        let mut all: Vec<Range> = Vec::new();
        // As in `union`, the empty set, which has no known bits, is left out.
        for set in sets.filter(|set| !set.is_empty()) {
            assert_eq!(set.width, width, "sets of different widths");
            zeros &= set.zeros;
            ones &= set.ones;
            all.extend_from_slice(&set.ranges);
        }
        if all.is_empty() {
            return Set::empty(width);
        }
        all.sort_unstable_by_key(|range| range.low);
        Set::normalized(width, zeros, ones, all)
    }

    /// The members other than `value`, and never a value that `self` lacks. Exact unless the result
    /// would need more than [`MAX_RANGES`] ranges; then it is `self` unchanged. Panics if `value`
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
        let max = self.width.max_value();
        let ranges = matching_ranges(max, self.zeros, self.ones, pieces.flatten());
        if ranges.len() > MAX_RANGES {
            return self.clone();
        }
        Set::assemble(self.width, self.zeros, self.ones, ranges)
    }

    /// The same set with its smallest gaps closed until at most `limit` ranges are left, which is
    /// at least 1. It has every member of `self`, the same known bits and the same ends, and is
    /// `self` if that has no more ranges.
    pub(crate) fn coarsened(&self, limit: usize) -> Set {
        let mut set = self.clone();
        // Merging keeps range ends, so they stay members.
        limit_ranges(&mut set.ranges, limit);
        if cfg!(debug_assertions) {
            set.check();
        }
        set
    }

    /// Both sets, coarsened if they have more than [`MAX_PAIRS`] pairs of ranges, for an
    /// operation that goes through all pairs.
    pub(crate) fn pairable<'a>(&'a self, other: &'a Set) -> [Cow<'a, Set>; 2] {
        let many = self.ranges.len() * other.ranges.len() > MAX_PAIRS;
        [self, other].map(|set| {
            if many {
                Cow::Owned(set.coarsened(PAIRED_RANGES))
            } else {
                Cow::Borrowed(set)
            }
        })
    }

    /// The sums `x + y`, modulo 2 to the power of the width, of all members `x` of this set and
    /// `y` of `other`, and possibly more.
    ///
    /// Exact if the ranges of both sets contain only members, they have at most 256 pairs of
    /// ranges, and the sums fit in [`MAX_RANGES`] ranges.
    pub(crate) fn add(&self, other: &Set) -> Set {
        self.assert_same_width(other);
        let [left, right] = self.pairable(other);
        let max = self.width.max_value();
        let mut sums = Ranges::new();
        for first in &left.ranges {
            for second in &right.ranges {
                // The sums of two ranges are all the integers from the sum of the lows to the sum
                // of the highs.
                let low = u128::from(first.low) + u128::from(second.low);
                let high = u128::from(first.high) + u128::from(second.high);
                if high - low >= u128::from(max) {
                    // There are at least 2 to the power of the width of them: every value.
                    sums.push(Range { low: 0, high: max });
                    continue;
                }
                // `max` has the bits of the width, so this reduces modulo 2 to their number.
                let low = low as u64 & max;
                let high = high as u64 & max;
                if low <= high {
                    sums.push(Range { low, high });
                } else {
                    // The range passes `max` and continues at 0.
                    sums.push(Range { low, high: max });
                    sums.push(Range { low: 0, high });
                }
            }
        }
        sums.sort_unstable_by_key(|range| range.low);
        let (zeros, ones) = left.known_bits_of_sum(&right);
        Set::normalized(self.width, zeros, ones, sums)
    }

    /// The sums `x + value`, modulo 2 to the power of the width, of all members `x`, and possibly
    /// more. Panics if `value` does not fit the width.
    pub(crate) fn add_constant(&self, value: u64) -> Set {
        self.add(&Set::single(self.width, value))
    }

    /// The differences `x - y`, modulo 2 to the power of the width, of all members `x` of this set
    /// and `y` of `other`, and possibly more.
    pub(crate) fn subtract(&self, other: &Set) -> Set {
        // With `m` the largest value of the width, `!x` is `m - x`. So `!(!x + y)` is
        // `m - (m - x + y)`, which is `x - y`, all modulo 2 to the power of the width.
        self.invert().add(other).invert()
    }

    /// The bits of `x + y` that are the same for every `x` with the known bits of this set and
    /// `y` with those of `other`, as `(zeros, ones)`, as far as each bit of `x` and `y` and the
    /// carry into it are known.
    fn known_bits_of_sum(&self, other: &Set) -> (u64, u64) {
        // The carries into all bits of a sum are `(x + y) ^ x ^ y`. The carry into a bit does not
        // decrease as the lower bits of `x` or `y` grow, so it is known if the smallest and the
        // largest values they can have give the same one. Bits above the width do not matter.
        let max = self.width.max_value();
        let carries = |x: u64, y: u64| x.wrapping_add(y) ^ x ^ y;
        let least = carries(self.ones, other.ones);
        let most = carries(!self.zeros & max, !other.zeros & max);
        let known = (self.zeros | self.ones) & (other.zeros | other.ones) & !(least ^ most);
        let sum = self.ones ^ other.ones ^ least;
        (known & !sum, known & sum)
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

/// The runs of adjacent set bits of `bits`, lowest first, each as its lowest position and as many
/// ones as it is long.
fn runs(mut bits: u64) -> impl Iterator<Item = (u32, u64)> {
    std::iter::from_fn(move || {
        (bits != 0).then(|| {
            let low = bits.trailing_zeros();
            let mask = u64::MAX >> (64 - (bits >> low).trailing_ones());
            bits &= !(mask << low);
            (low, mask)
        })
    })
}

/// Panics if `value` has a bit above `width`.
fn assert_fits(width: Width, value: u64) {
    assert!(value <= width.max_value(), "value wider than the set");
}

/// The values of the ranges in `sorted` that have the given known bits, as sorted ranges that are
/// not adjacent and that start and end at such values.
///
/// `sorted` is ordered by `low`; its ranges may overlap or touch, and each has `low <= high <= max`.
/// The masks have no bit above `max`, but they may conflict.
fn matching_ranges(
    max: u64,
    zeros: u64,
    ones: u64,
    sorted: impl IntoIterator<Item = Range>,
) -> Ranges {
    let mut ranges = Ranges::new();
    if zeros & ones != 0 {
        return ranges;
    }
    for range in sorted {
        // Move both ends inward to values that have the known bits. This keeps every such value,
        // and keeps the ranges ordered by `low`.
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
            Some(last) if low <= last.high.saturating_add(1) => last.high = last.high.max(high),
            _ => ranges.push(Range { low, high }),
        }
    }
    ranges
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

/// Closes the smallest gaps between sorted, separate ranges until at most `limit` are left, which
/// is at least 1.
fn limit_ranges(ranges: &mut Ranges, limit: usize) {
    if ranges.len() <= limit {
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
    for &(_, position) in &gaps[..ranges.len() - limit] {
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

/// The highest bit in which the ends of `range` differ and every bit below it. The values of the
/// range agree above these bits, and each of these bits takes both values within the range.
fn varying_bits(range: Range) -> u64 {
    let differing = range.low ^ range.high;
    u64::MAX.checked_shr(differing.leading_zeros()).unwrap_or(0)
}

/// The bits that are 0, and those that are 1, in every value of every range, as `(zeros, ones)`.
/// `ranges` is not empty.
fn implied_bits(ranges: &[Range], max: u64) -> (u64, u64) {
    ranges.iter().fold((max, max), |(zeros, ones), range| {
        let shared = max & !varying_bits(*range);
        (zeros & shared & !range.low, ones & shared & range.low)
    })
}

#[cfg(test)]
mod tests;
