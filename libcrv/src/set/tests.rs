// SPDX-License-Identifier: MIT

//! Compares the operations on [`Set`] with plain enumeration of values.

use std::collections::HashSet;
use std::fmt::Debug;
use std::panic::{AssertUnwindSafe, catch_unwind};

use super::*;

const MAX: u64 = u64::MAX;
const TOP: u64 = 1 << 63;

fn make_width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

fn span(low: u64, high: u64) -> Range {
    Range { low, high }
}

fn make(bits: u32, ranges: &[Range]) -> Set {
    Set::from_ranges(make_width(bits), ranges.iter().copied())
}

fn matches(value: u64, zeros: u64, ones: u64) -> bool {
    value & zeros == 0 && value & ones == ones
}

/// The members of a set narrow enough to enumerate, by definition and in increasing order.
fn members(set: &Set) -> Vec<u64> {
    let values = set.ranges().iter().flat_map(|range| range.low..=range.high);
    values
        .filter(|&value| matches(value, set.zeros(), set.ones()))
        .collect()
}

/// The masks `(zeros, ones)` of the bits that are the same in every value inside the ranges.
fn implied_bits(set: &Set) -> (u64, u64) {
    let max = set.width().max_value();
    let all = (max, max);
    set.ranges().iter().fold(all, |(zeros, ones), r| {
        // The highest bit in which the ends differ, and every bit below it, takes both values.
        let highest = (r.low ^ r.high).checked_ilog2();
        let varying = highest.map_or(0, |bit| MAX >> (63 - bit));
        (zeros & !r.high & !varying, ones & r.low & !varying)
    })
}

/// Asserts invariants 1 to 5 of a set.
fn check_invariants(set: &Set, context: &dyn Debug) {
    let (zeros, ones, max) = (set.zeros(), set.ones(), set.width().max_value());
    let ranges = set.ranges();
    let mut ends = ranges.iter().flat_map(|r| [r.low, r.high]);
    assert!(
        ends.all(|end| end <= max && matches(end, zeros, ones))
            && ranges.iter().all(|r| r.low <= r.high)
            // Sorted, disjoint and not adjacent.
            && ranges.windows(2).all(|p| p[0].high < p[1].low && p[1].low - p[0].high > 1)
            && ranges.len() <= MAX_RANGES,
        "{context:?}: bad ranges in {set:?}"
    );
    let known = if ranges.is_empty() {
        zeros | ones == 0
    } else {
        let (all_zero, all_one) = implied_bits(set);
        all_zero & !zeros == 0 && all_one & !ones == 0 && (zeros | ones) & !max == 0
    };
    assert!(known && zeros & ones == 0, "{context:?}: {set:?}");
}

/// The ranges for sorted values, with the smallest gaps closed, the leftmost of equal ones first,
/// until at most `MAX_RANGES` remain.
fn merged_ranges(values: &[u64]) -> Vec<Range> {
    let runs = values.chunk_by(|&a, &b| a + 1 == b);
    let mut ranges: Vec<Range> = runs.map(|run| span(run[0], run[run.len() - 1])).collect();
    while ranges.len() > MAX_RANGES {
        // `min_by_key` returns the first of equal minimums, which is the leftmost gap.
        let gaps = ranges.windows(2).map(|pair| pair[1].low - pair[0].high);
        let (left, _) = gaps.enumerate().min_by_key(|&(_, gap)| gap).expect("a gap");
        ranges[left].high = ranges.remove(left + 1).high;
    }
    ranges
}

/// The first value of `values` that is not in the sorted `others`.
fn missing(values: &[u64], others: &[u64]) -> Option<u64> {
    let mut values = values.iter().copied();
    values.find(|value| others.binary_search(value).is_err())
}

/// Asserts that `result` is well formed and keeps every value of `wanted`. If `exact`, it has no
/// other value, unless it needs more than `MAX_RANGES` ranges; then, if `described` says that the
/// operands are described by their ranges, its ranges follow the merge rule.
fn expect(result: &Set, wanted: &[u64], exact: bool, described: bool, context: &dyn Debug) {
    check_invariants(result, context);
    let got = members(result);
    if let Some(lost) = missing(wanted, &got) {
        panic!("{context:?}: lost value {lost}, result {result:?}");
    }
    let Some(extra) = missing(&got, wanted) else {
        return;
    };
    // `MAX_RANGES` gaps separate more runs than a set holds. With fewer ranges than the limit,
    // nothing was merged.
    let gaps = wanted.windows(2).filter(|p| p[0] + 1 != p[1]).count();
    if result.ranges().len() == MAX_RANGES && gaps >= MAX_RANGES {
        assert!(
            !described || result.ranges() == merged_ranges(wanted),
            "{context:?}: wrong ranges merged, result {result:?}"
        );
    } else {
        assert!(!exact, "{context:?}: extra {extra} in {result:?}");
    }
}

/// Asserts that `result` is well formed and has exactly the members `wanted`.
fn expect_members(result: &Set, wanted: &[u64], context: &dyn Debug) {
    check_invariants(result, context);
    let got = members(result);
    if let Some(lost) = missing(wanted, &got) {
        panic!("{context:?}: lost value {lost}, result {result:?}");
    }
    if let Some(extra) = missing(&got, wanted) {
        panic!("{context:?}: extra value {extra}, result {result:?}");
    }
}

/// A set narrow enough to enumerate, with what the checks need to know about it.
struct Operand {
    set: Set,
    members: Vec<u64>,
    described: bool,
}

impl Operand {
    fn new(set: Set) -> Operand {
        check_invariants(&set, &"operand");
        // Whether every value inside the ranges is a member, which is when results must be
        // exact. A known bit that is not the same in all these values is wrong in one of them.
        let (zeros, ones) = implied_bits(&set);
        let described = set.is_empty() || (set.zeros() & !zeros == 0 && set.ones() & !ones == 0);
        let members = members(&set);
        Operand {
            set,
            members,
            described,
        }
    }

    fn contains(&self, value: u64) -> bool {
        self.members.binary_search(&value).is_ok()
    }
}

/// Checks every operation on one set, with `arguments` for `without` and `add_constant`.
fn check_unary(operand: &Operand, arguments: &[u64]) {
    let (set, members) = (&operand.set, &operand.members);
    let (d, max) = (operand.described, set.width().max_value());
    for v in (0..=max).chain([max + 1, MAX]) {
        assert_eq!(set.contains(v), operand.contains(v), "{v} in {set:?}");
    }
    assert_eq!(set.is_empty(), members.is_empty(), "is_empty of {set:?}");
    assert_eq!(set.count(), members.len() as u128, "count of {set:?}");
    let ends = (members.first().copied(), members.last().copied());
    assert_eq!((set.min(), set.max()), ends, "min and max of {set:?}");
    for (index, &value) in members.iter().enumerate() {
        assert_eq!(set.nth(index as u64), value, "nth({index}) of {set:?}");
    }
    let single = members.first().copied().filter(|_| members.len() == 1);
    assert_eq!(set.as_single(), single, "as_single of {set:?}");

    // The union with the empty set is the other operand as it is, known bits included.
    let empty = Set::empty(set.width());
    assert_eq!(set.union(&empty), *set, "{set:?} union empty");
    assert_eq!(empty.union(set), *set, "empty union {set:?}");

    let outside: Vec<u64> = (0..=max).filter(|&v| !operand.contains(v)).collect();
    expect(&set.complement(), &outside, d, d, &("complement", set));
    let inverted: Vec<u64> = members.iter().rev().map(|&v| !v & max).collect();
    expect(&set.invert(), &inverted, true, d, &("invert", set));
    for &a in arguments {
        // `without` gives a subset of the set: the set itself if removing the value would take
        // more than `MAX_RANGES` ranges.
        let result = set.without(a);
        let splits = |r: &Range| r.low < a && a < r.high;
        if set.ranges().len() == MAX_RANGES && set.contains(a) && set.ranges().iter().any(splits) {
            assert_eq!(result, *set, "without({a})");
        } else {
            let rest: Vec<u64> = members.iter().copied().filter(|&v| v != a).collect();
            expect_members(&result, &rest, &("without", set, a));
        }
        // The widths here are far below 64 bits, so the sum does not overflow.
        let mut sums: Vec<u64> = members.iter().map(|&v| (v + a) & max).collect();
        sums.sort_unstable();
        expect(&set.add_constant(a), &sums, d, d, &("add_constant", set, a));
    }
}

/// The sums, or differences, of a member of each operand, modulo `2^width`, in increasing order.
fn sums(left: &Operand, right: &Operand, subtract: bool) -> Vec<u64> {
    let max = left.set.width().max_value();
    let mut found = vec![false; max as usize + 1];
    for &x in &left.members {
        for &y in &right.members {
            // 2^width divides 2^64, so wrapping at 64 bits first does not change the result.
            let value = if subtract {
                x.wrapping_sub(y)
            } else {
                x.wrapping_add(y)
            };
            found[(value & max) as usize] = true;
        }
    }
    (0..=max).filter(|&v| found[v as usize]).collect()
}

/// The masks `(zeros, ones)` of the bits of a sum, or difference, that are known because that bit
/// of both operands and the carry into it are.
fn known_sum(first: &Set, second: &Set, subtract: bool) -> (u64, u64) {
    let bit = |set: &Set, index: u32| {
        let known = (set.zeros() | set.ones()) >> index & 1 == 1;
        known.then_some(set.ones() >> index & 1 == 1)
    };
    // `x - y` is `x + !y + 1`.
    let mut carry = Some(subtract);
    let (mut zeros, mut ones) = (0, 0);
    for index in 0..first.width().bits() {
        let other = bit(second, index).map(|value| value ^ subtract);
        let inputs = [bit(first, index), other, carry];
        if let [Some(x), Some(y), Some(z)] = inputs {
            if x ^ y ^ z {
                ones |= 1 << index;
            } else {
                zeros |= 1 << index;
            }
        }
        // The carry out is the value that at least two of the three have.
        let twice = |value| inputs.iter().filter(|&&i| i == Some(value)).count() >= 2;
        carry = [false, true].into_iter().find(|&value| twice(value));
    }
    (zeros, ones)
}

/// The members of `left.intersect(right)`, a subset of `left`. It has the values in both, `common`,
/// unless they take more than `MAX_RANGES` ranges. Then it has every member of `left` from the
/// least to the greatest of them that has the known bits of `right`.
fn intersection(left: &Operand, right: &Operand, common: &[u64]) -> Vec<u64> {
    let (first, second) = (&left.set, &right.set);
    let (zeros, ones) = (first.zeros() | second.zeros(), first.ones() | second.ones());
    // Each pair of ranges whose overlap holds a value with all known bits gives one range.
    let pairs = first
        .ranges()
        .iter()
        .flat_map(|a| second.ranges().iter().map(move |b| (a, b)));
    let pieces = pairs
        .filter(|(a, b)| (a.low.max(b.low)..=a.high.min(b.high)).any(|v| matches(v, zeros, ones)));
    if pieces.count() <= MAX_RANGES {
        return common.to_vec();
    }
    let hull = common[0]..=common[common.len() - 1];
    let kept = left.members.iter().copied();
    kept.filter(|&v| hull.contains(&v) && matches(v, zeros, ones))
        .collect()
}

/// Checks every operation on two sets of the same width.
fn check_binary(left: &Operand, right: &Operand) {
    let (first, second) = (&left.set, &right.set);
    let described = left.described && right.described;
    let (common, only_left): (Vec<u64>, Vec<u64>) =
        left.members.iter().partition(|&&v| right.contains(v));
    let (both, joined) = (first.intersect(second), first.union(second));
    let context = ("intersect", first, second);
    expect_members(&both, &intersection(left, right, &common), &context);
    let mut either = [left.members.as_slice(), &right.members].concat();
    either.sort_unstable();
    either.dedup();
    let context = ("union", first, second);
    expect(&joined, &either, described, described, &context);
    // Sums and differences must be exact if one plain operand is a single value.
    let exact = described && (left.members.len() == 1 || right.members.len() == 1);
    for (name, result, subtract) in [
        ("add", first.add(second), false),
        ("subtract", first.subtract(second), true),
    ] {
        let context = (name, first, second);
        let wanted = sums(left, right, subtract);
        expect(&result, &wanted, exact, exact, &context);
        let (zeros, ones) = known_sum(first, second, subtract);
        assert!(
            result.is_empty() || (zeros & !result.zeros() == 0 && ones & !result.ones() == 0),
            "{context:?}: known zeros {zeros:#x} and ones {ones:#x} missing from {result:?}"
        );
    }
    assert_eq!(
        first.is_disjoint(second),
        common.is_empty(),
        "is_disjoint of {first:?} and {second:?}"
    );
    // `is_subset` must not be claimed if a value contradicts it, and must be if described.
    let claimed = first.is_subset(second);
    let right = only_left
        .first()
        .map_or(claimed || !described, |_| !claimed);
    assert!(right, "is_subset of {first:?} and {second:?} is {claimed}");
}

/// Every operation on all sets, and pairs of sets, of widths 1 to 3: every set of values
/// intersected with every consistent pair of known bits.
#[test]
fn every_set_and_pair_up_to_width_3() {
    for bits in 1..=3 {
        let width = make_width(bits);
        let max = width.max_value();
        let all: Vec<u64> = (0..=max).collect();
        let mut seen = HashSet::new();
        let mut operands = Vec::new();
        for subset in 0..1u32 << (max + 1) {
            let values: Vec<u64> = (0..=max).filter(|v| subset >> v & 1 == 1).collect();
            let listed = Set::from_ranges(width, values.iter().map(|&v| span(v, v)));
            expect(&listed, &values, true, true, &values);
            for zeros in 0..=max {
                // Conflicting masks give the empty set.
                for ones in 0..=max {
                    let known = |values: &[u64]| -> Vec<u64> {
                        let kept = values.iter().copied();
                        kept.filter(|&v| matches(v, zeros, ones)).collect()
                    };
                    let cube = Set::from_bits(width, zeros, ones);
                    expect(&cube, &known(&all), true, false, &cube);
                    let set = listed.intersect(&cube);
                    let context = ("intersect", &listed, &cube);
                    expect(&set, &known(&values), true, false, &context);
                    if seen.insert(set.clone()) {
                        operands.push(Operand::new(set));
                    }
                }
            }
        }
        for left in &operands {
            check_unary(left, &all);
            for right in &operands {
                check_binary(left, right);
            }
        }
    }
}

/// The splitmix64 generator, which makes the random sets the same in every run.
struct Random(u64);

impl Random {
    fn below(&mut self, bound: u64) -> u64 {
        self.0 = self.0.wrapping_add(0x9e37_79b9_7f4a_7c15);
        let mut mixed = self.0;
        mixed = (mixed ^ (mixed >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
        mixed = (mixed ^ (mixed >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
        (mixed ^ (mixed >> 31)) % bound
    }
}

/// Every operation on random sets, and pairs of sets, of width 8.
#[test]
fn random_sets_of_width_8() {
    let mut random = Random(1);
    let operands: Vec<Operand> = (0..64)
        .map(|_| {
            let inputs: Vec<Range> = (0..=random.below(6))
                .map(|_| (random.below(256), random.below(48)))
                .map(|(low, length)| span(low, (low + length).min(255)))
                .collect();
            let mut values: Vec<u64> = inputs.iter().flat_map(|r| r.low..=r.high).collect();
            values.sort_unstable();
            values.dedup();
            let mut set = make(8, &inputs);
            expect(&set, &values, true, true, &inputs);
            // Half have no known bits, so their results must be exact. Else each bit is known
            // with probability 1/4.
            if random.below(2) == 0 {
                let known = random.below(256) & random.below(256);
                let ones = known & random.below(256);
                set = set.intersect(&Set::from_bits(make_width(8), known & !ones, ones));
            }
            Operand::new(set)
        })
        .collect();
    let all: Vec<u64> = (0..256).collect();
    for left in &operands {
        check_unary(left, &all);
        for right in &operands {
            check_binary(left, right);
        }
    }
}

/// `single`, `range` and `from_ranges` of two ranges, in either order, hold exactly their values.
#[test]
fn constructors_are_exact() {
    let width = make_width(3);
    let check = |set: Set, parts: &[Range]| {
        let held = |v: &u64| parts.iter().any(|r| r.low <= *v && *v <= r.high);
        let values: Vec<u64> = (0..8).filter(held).collect();
        expect(&set, &values, true, true, &parts);
    };
    // Every range, with `low > high` for the empty ones, where `low` need not fit the width.
    let lows = (0..=8).chain([MAX]);
    let ranges = lows.flat_map(|low| (0..8).map(move |high| span(low, high)));
    let every: Vec<Range> = ranges.collect();
    for &first in &every {
        check(Set::range(width, first.low, first.high), &[first]);
        for &second in &every {
            check(make(3, &[first, second]), &[first, second]);
        }
    }
    for value in 0..8 {
        check(Set::single(width, value), &[span(value, value)]);
    }
}

/// `number` ranges of `length` values whose lows are `step` apart.
fn spaced(start: u64, step: u64, length: u64, number: u64) -> Vec<Range> {
    let lows = (0..number).map(|index| start + step * index);
    lows.map(|low| span(low, low + length - 1)).collect()
}

/// A set of width 16 from separate ranges, checked against the merge rule.
fn crowded(ranges: &[Range]) -> Operand {
    let values: Vec<u64> = ranges.iter().flat_map(|r| r.low..=r.high).collect();
    let set = make(16, ranges);
    expect(&set, &values, true, true, &ranges);
    Operand::new(set)
}

/// Past `MAX_RANGES`, every operation keeps every member and merges the smallest gaps, the
/// leftmost first.
#[test]
fn merging_past_the_limit() {
    // All gaps equal; a smallest gap further right; two equal smallest gaps.
    let mut ranges = spaced(0, 10, 1, 65);
    crowded(&ranges);
    ranges[41] = span(403, 403);
    crowded(&ranges);
    ranges[21] = span(203, 203);
    crowded(&ranges);
    // A gap is measured from the end of one range to the start of the next.
    let mut ranges = spaced(0, 1000, 1, 65);
    ranges[30].high = 30_998;
    crowded(&ranges);
    // Many merges at once, over assorted sizes with many ties.
    let mut random = Random(2);
    for _ in 0..20 {
        let (mut low, number) = (0, 65 + random.below(40));
        let ranges = (0..number).map(|_| {
            low += 2 + random.below(20);
            let range = span(low, low + random.below(5));
            low = range.high;
            range
        });
        crowded(&ranges.collect::<Vec<_>>());
    }

    // Union, then intersection.
    let lows = (0..64).map(|i| 20 * i + 3 + i % 5);
    let others: Vec<Range> = lows.map(|low| span(low, low)).collect();
    check_binary(&crowded(&spaced(0, 20, 1, 64)), &crowded(&others));
    let first = crowded(&spaced(0, 10, 6, 64));
    check_binary(&first, &crowded(&spaced(4, 10, 8, 64)));
    // Complement; `without` leaving a gap that ties with an earlier one; a wrapping constant.
    check_unary(&crowded(&spaced(5, 10, 1, 64)), &[]);
    let mut ranges = spaced(0, 10, 5, 64);
    ranges[1] = span(6, 9);
    check_unary(&crowded(&ranges), &[72]);
    check_unary(&crowded(&spaced(0, 1000, 10, 64)), &[2531]);
    // With known bits no member may be lost either.
    let bits = Set::from_bits(make_width(16), 1, 0);
    let even = Operand::new(make(16, &spaced(0, 16, 13, 64)).intersect(&bits));
    check_unary(&even, &[54, 65_000]);
    let odd = Operand::new(even.set.add_constant(7));
    check_binary(&even, &odd);

    // Known bits must remove the odd points before the limit applies.
    let pair = [span(0, 1000), span(2000, 3000)];
    let evens = Operand::new(make(16, &pair).intersect(&bits));
    let mut points: Vec<Range> = (0..63).map(|i| span(4 * i + 1, 4 * i + 1)).collect();
    points.push(span(990, 2010));
    check_binary(&evens, &crowded(&points));

    // Removing 634 from the other operand takes 65 ranges: the result must stay within `a`.
    let a = crowded(&spaced(0, 10, 9, 64));
    let b = make(16, &[span(0, 633), span(635, 65_535)]);
    expect_members(&a.set.intersect(&b), &a.members, &"all but 634");

    // Bits that all values of the ranges share stay known when ranges are merged.
    for (number, step) in [(65, 2), (200, 4)] {
        let points = spaced(0, step, 1, number);
        let merged = crowded(&points);
        let aligned = merged.members.iter().all(|v| v % step == 0);
        assert!(aligned, "multiples of {step}: {:?}", merged.set);
    }
}

/// A set of width 64 and the ranges it must have.
type Case<'a> = (Set, &'a [(u64, u64)]);

/// Nothing overflows at width 64: ends at `u64::MAX`, known bit 63 and `count()` of 2^64.
#[test]
fn width_64() {
    assert!([0, 65, 257, u32::MAX].map(Width::new) == [None; 4]);
    assert_eq!(MAX_RANGES, 64);
    for bits in 1..=64 {
        let width = make_width(bits);
        assert_eq!(width.bits(), bits);
        assert_eq!(width.max_value(), MAX >> (64 - bits), "width {bits}");
        assert_eq!(Set::full(width).count(), 1 << bits, "full({bits})");
    }

    let width = make_width(64);
    let range = |low, high| Set::range(width, low, high);
    let bits = |zeros, ones| Set::from_bits(width, zeros, ones);
    let full = Set::full(width);
    let (zero, last) = (Set::single(width, 0), Set::single(width, MAX));
    let one = Set::single(width, 1);
    let wrapped = range(MAX - 2, MAX).add_constant(1);
    let rounded = range(TOP - 3, TOP + 3).intersect(&bits(0, TOP));
    let cases: [Case<'_>; 17] = [
        (make(64, &[span(0, MAX), span(MAX, MAX)]), &[(0, MAX)]),
        (range(MAX, 0), &[]),
        (full.without(0), &[(1, MAX)]),
        (full.without(MAX), &[(0, MAX - 1)]),
        (zero.complement(), &[(1, MAX)]),
        (last.complement(), &[(0, MAX - 1)]),
        (range(0, 9).invert(), &[(MAX - 9, MAX)]),
        (wrapped, &[(0, 0), (MAX - 1, MAX)]),
        (range(0, 9).add_constant(MAX), &[(0, 8), (MAX, MAX)]),
        // Moving a range end to a matching value must not pass either end of the values.
        (last.intersect(&bits(1, 0)), &[]),
        (zero.intersect(&bits(0, 1)), &[]),
        (rounded, &[(TOP, TOP + 3)]),
        (full.union(&last), &[(0, MAX)]),
        (range(0, MAX - 1).union(&last), &[(0, MAX)]),
        (full.add(&full), &[(0, MAX)]),
        (range(MAX - 2, MAX).add(&one), &[(0, 0), (MAX - 1, MAX)]),
        (range(0, 9).subtract(&one), &[(0, 8), (MAX, MAX)]),
    ];
    for (case, (set, wanted)) in cases.into_iter().enumerate() {
        check_invariants(&set, &case);
        let got: Vec<(u64, u64)> = set.ranges().iter().map(|r| (r.low, r.high)).collect();
        assert_eq!(got, wanted, "case {case}: {set:?}");
    }

    // Bits 0, 3, 40 and 63 are free.
    let free = TOP | 1 << 40 | 0b1001;
    let cube = bits(!free, 0);
    let part = cube.intersect(&range(2, TOP + 8));
    const TOPLESS: u128 = (1 << 63) - 1;
    // A set, its count, and its members at index 0, count / 2 and count - 1.
    let counted = [
        (full.clone(), 1 << 64, [0, TOP, MAX]),
        (range(MAX - 9, MAX), 10, [MAX - 9, MAX - 4, MAX]),
        (bits(0, TOP), 1 << 63, [TOP, TOP + TOP / 2, MAX]),
        (bits(0, 1).without(MAX), TOPLESS, [1, TOP - 1, MAX - 2]),
        (bits(1, 0).without(0), TOPLESS, [2, TOP, MAX - 1]),
        (cube, 16, [0, TOP, free]),
        (part, 9, [8, 1 << 40 | 8, TOP + 8]),
    ];
    for (set, count, values) in counted {
        check_invariants(&set, &"counted");
        assert_eq!(set.count(), count, "count of {set:?}");
        for (index, value) in [0, count / 2, count - 1].into_iter().zip(values) {
            assert_eq!(set.nth(index as u64), value, "nth({index}) of {set:?}");
            assert!(set.contains(value), "contains({value}) of {set:?}");
        }
        let ends = (Some(values[0]), Some(values[2]));
        assert_eq!((set.min(), set.max()), ends, "{set:?}");
    }
    assert!(full.is_subset(&full) && !full.is_subset(&full.without(MAX)));
    assert!(zero.is_disjoint(&last) && !full.is_disjoint(&last));
    assert_eq!((last.as_single(), full.as_single()), (Some(MAX), None));

    // Gaps wider than 32 bits are compared in full. The smallest, 2^56 + 2^31, is not at the left
    // and is larger in its low 32 bits than the others, which are mostly 2^57 + 1.
    let step = (1 << 57) + 1;
    let middle = 31 * step + (1 << 56) + (1 << 31);
    let mut points: Vec<u64> = (0..32).map(|i| i * step).collect();
    points.extend((0..32).map(|i| middle + i * step));
    points.push(MAX);
    let set = Set::from_ranges(width, points.iter().map(|&p| span(p, p)));
    assert_eq!(set.ranges(), merged_ranges(&points), "{set:?}");
}

fn assert_panics(operation: impl FnOnce(), context: &dyn Debug) {
    let outcome = catch_unwind(AssertUnwindSafe(operation));
    assert!(outcome.is_err(), "{context:?} did not panic");
}

/// A value, upper end or mask that does not fit, an index past the members and differing widths
/// all panic.
#[test]
fn documented_panics() {
    // Each takes a value, upper end or mask.
    let calls: [fn(&Set, Width, u64); 8] = [
        |_, w, v| _ = Set::single(w, v),
        |_, w, v| _ = Set::range(w, 0, v),
        |_, w, v| _ = Set::from_ranges(w, [span(v, v)]),
        |_, w, v| _ = Set::from_bits(w, v, 0),
        |_, w, v| _ = Set::from_bits(w, 0, v),
        // Conflicting masks must panic rather than give an empty set.
        |_, w, v| _ = Set::from_bits(w, v, v),
        |set, _, v| _ = set.without(v),
        |set, _, v| _ = set.add_constant(v),
    ];
    let sets = |bits| [Set::empty(make_width(bits)), Set::full(make_width(bits))];
    let three = make_width(3);
    let partial = [Set::range(three, 2, 6), Set::from_bits(three, 1, 0)];
    // The empty set is included: the argument is wrong whatever the set holds.
    for set in sets(3).into_iter().chain(sets(63)).chain(partial) {
        for value in [set.width().max_value() + 1, MAX] {
            for (number, call) in calls.iter().enumerate() {
                let operation = || call(&set, set.width(), value);
                assert_panics(operation, &("call", number, value, &set));
            }
        }
        for index in [set.count() as u64, MAX] {
            assert_panics(|| _ = set.nth(index), &("nth", index, &set));
        }
    }
    for narrow in &sets(63) {
        for other in &sets(64) {
            for (a, b) in [(narrow, other), (other, narrow)] {
                assert_panics(|| _ = a.intersect(b), &("intersect", a, b));
                assert_panics(|| _ = a.union(b), &("union", a, b));
                assert_panics(|| _ = a.add(b), &("add", a, b));
                assert_panics(|| _ = a.subtract(b), &("subtract", a, b));
                assert_panics(|| _ = a.is_subset(b), &("is_subset", a, b));
                assert_panics(|| _ = a.is_disjoint(b), &("is_disjoint", a, b));
            }
        }
    }
}

/// A set of width 16 with up to 64 short ranges, some with known bits.
fn many_ranges(random: &mut Random) -> Operand {
    let ranges: Vec<Range> = (0..64)
        .map(|index| {
            let low = index * 1024 + random.below(900);
            span(low, low + random.below(8))
        })
        .collect();
    let set = make(16, &ranges);
    let known = random.below(4);
    Operand::new(set.intersect(&Set::from_bits(make_width(16), known, 0)))
}

#[test]
fn coarsened_sets() {
    let mut random = Random(3);
    for _ in 0..20 {
        let operand = many_ranges(&mut random);
        let set = &operand.set;
        for limit in [1, 2, 16, 63, 64] {
            let coarse = set.coarsened(limit);
            check_invariants(&coarse, &limit);
            assert!(coarse.ranges().len() <= limit);
            assert_eq!(missing(&operand.members, &members(&coarse)), None);
            assert_eq!((coarse.min(), coarse.max()), (set.min(), set.max()));
            assert_eq!((coarse.zeros(), coarse.ones()), (set.zeros(), set.ones()));
            if set.ranges().len() <= limit {
                assert_eq!(&coarse, set);
            }
        }
    }
}

/// Past the limit of pairs of ranges, sums and differences still keep every value.
#[test]
fn add_with_many_pairs_of_ranges() {
    let mut random = Random(4);
    for _ in 0..10 {
        let (left, right) = (many_ranges(&mut random), many_ranges(&mut random));
        assert!(left.set.ranges().len() * right.set.ranges().len() > 256);
        for (result, subtract) in [
            (left.set.add(&right.set), false),
            (left.set.subtract(&right.set), true),
        ] {
            let wanted = sums(&left, &right, subtract);
            check_invariants(&result, &subtract);
            assert_eq!(missing(&wanted, &members(&result)), None);
        }
    }
}
