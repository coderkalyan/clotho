// SPDX-License-Identifier: MIT

//! Steps that write several variables at once, for the constraints that values
//! drawn independently almost never satisfy: `unique` (18.5.4), a sum with few
//! totals, whose total is cut into parts ([`Cuts`]), and a chain of `<` and `<=`
//! ([`Chain`]).
//!
//! Each step has its own `U`: every combination of values that satisfies its
//! operator comes out with probability `1 / U`, and otherwise the step misses or
//! gives one that fails a later check. A step takes the place of the draws of its
//! variables, so the `U` of a plan stays the product over its steps.

use std::ops::Range;

use smallvec::SmallVec;

use super::{Parts, count_of, holds, index_of, member};
use crate::model::Expr;
use crate::plan::weight::Weight;
use crate::random::Choose;
use crate::set::Set;

/// Distinct values for several variables, taken one after the other from what is
/// left of each variable's set.
///
/// The variables are taken in order of the size of their sets. The `i`-th has `c_i`
/// choices: the size of its set less the number of earlier variables whose sets lie
/// inside it. Those have each taken a value of this set, so at most `c_i` values are
/// left. A choice beyond the values that are left misses. So every tuple of distinct
/// values comes out with probability `1 / (c_1 c_2 ...)`, without any fraction to
/// compute.
#[derive(Clone, Debug)]
pub(super) struct Unique {
    members: Vec<Member>,
}

#[derive(Clone, Debug)]
struct Member {
    variable: Expr,
    parts: Parts,
    choices: u128,
    /// Whether the set is that of the member before.
    repeats: bool,
}

impl Unique {
    /// The number of operands.
    pub(super) fn len(&self) -> usize {
        self.members.len()
    }

    /// The step for these variables with their sets. `None`: they cannot all differ.
    pub(super) fn new(mut variables: Vec<(Expr, Parts)>) -> Option<Unique> {
        variables.sort_by_key(|(variable, parts)| (count_of(parts), variable.index()));
        let mut members: Vec<Member> = Vec::with_capacity(variables.len());
        for (variable, parts) in variables {
            let repeats = members.last().is_some_and(|last| last.parts == parts);
            let inside = members.iter().filter(|other| lies_in(&other.parts, &parts));
            let choices = count_of(&parts).checked_sub(inside.count() as u128)?;
            if choices == 0 {
                return None;
            }
            members.push(Member {
                variable,
                parts,
                choices,
                repeats,
            });
        }
        Some(Unique { members })
    }

    /// The number of choices of each member.
    pub(super) fn bounds(&self) -> impl Iterator<Item = u128> {
        self.members.iter().map(|member| member.choices)
    }

    /// Writes distinct values into `buffer`; `false` is a miss.
    pub(super) fn attempt(&self, buffer: &mut [Option<u64>], choose: &mut impl Choose) -> bool {
        // Where the values taken so far are in the set of the current member.
        let mut taken: SmallVec<[u64; 64]> = SmallVec::new();
        for (number, current) in self.members.iter().enumerate() {
            let parts = &current.parts;
            let place = |other: &Member| {
                let value = buffer[other.variable.index()].expect("taken before");
                index_of(parts, value)
            };
            if current.repeats {
                if let Some(place) = place(&self.members[number - 1]) {
                    let at = taken.partition_point(|&each| each < place);
                    taken.insert(at, place);
                }
            } else {
                taken.clear();
                taken.extend(self.members[..number].iter().filter_map(place));
                taken.sort_unstable();
            }
            let mut index = choose.below(current.choices);
            if u128::from(index) >= count_of(parts) - taken.len() as u128 {
                return false;
            }
            // The `index`-th value that is not taken.
            for &place in &taken {
                if place > index {
                    break;
                }
                index += 1;
            }
            buffer[current.variable.index()] = Some(member(parts, index));
        }
        true
    }
}

/// Whether every value of `inner` is one of `outer`. `false` may be wrong, which
/// only makes `U` larger.
fn lies_in(inner: &Parts, outer: &Parts) -> bool {
    inner.iter().all(|(part, _)| {
        let at = outer.partition_point(|(other, _)| other.max() < part.max());
        outer
            .get(at)
            .is_some_and(|(other, _)| part.is_subset(other))
    })
}

/// Values for several variables whose sum lies in a range: the total is cut into one
/// part per variable, without regard to the largest value that each allows, and a try
/// misses if a part is above it.
///
/// The parts are the offsets from each variable's least value. If the range has more
/// than one total, one more part, the *slack*, takes what the offsets leave of the
/// largest, so that all parts add up to one total `t`. With `n` parts, the ways to
/// write `t` as their sum correspond to the sets of `n - 1` of the numbers below
/// `t + n - 1`: the parts are the numbers of those left out before the first chosen
/// one, between each two, and after the last. So with each set equally likely, every
/// such way has the probability `1 / C(t + n - 1, n - 1)`, and that is `U`. Every
/// combination of values with a sum in the range is one way, with its own slack. A
/// total nearer the largest possible one is cut as what the offsets are short of
/// their largest, which maps the ways one to one.
#[derive(Clone, Debug)]
pub(super) struct Cuts {
    /// Each variable with its least value and the largest offset from it.
    terms: Vec<(Expr, u64, u64)>,
    /// The largest slack, 0 for none.
    slack: u64,
    /// The total that is cut.
    total: u64,
    /// Whether a part is what an offset is short of the largest.
    complement: bool,
}

impl Cuts {
    /// The step for these variables with their sets, whose values are to add up to
    /// `low..=high`, which some of them do. `None`: a set is not one range of values,
    /// or cutting has no smaller `U` than drawing all variables but the one with the
    /// most values, which is computed, where the sum is one total, and drawing all of
    /// them, where it is a range.
    pub(super) fn new(
        variables: impl Iterator<Item = (Expr, Parts)>,
        low: u128,
        high: u128,
    ) -> Option<Cuts> {
        let (mut least_total, mut span_total) = (0u128, 0u128);
        let mut terms = Vec::new();
        for (variable, parts) in variables {
            let least = parts[0].0.min().expect("a value");
            let span = parts.last().expect("a value").0.max().expect("a value") - least;
            if count_of(&parts) != u128::from(span) + 1 {
                return None;
            }
            least_total += u128::from(least);
            span_total += u128::from(span);
            terms.push((variable, least, span));
        }
        let high = high.checked_sub(least_total)?.min(span_total);
        let low = low.saturating_sub(least_total);
        let slack = u64::try_from(high.checked_sub(low)?).ok()?;
        let all = span_total + u128::from(slack);
        let complement = high > all - high;
        let total = if complement { all - high } else { high };
        let count = terms.len() as u128 + u128::from(slack > 0);
        // A choice is among at most 2^64 values.
        if total + count - 1 > 1 << 64 {
            return None;
        }
        let total = u64::try_from(total).ok()?;
        let ways = binomial_factors(total, count as u64 - 1);
        let mut spans: Vec<u64> = terms.iter().map(|&(_, _, span)| span).collect();
        spans.sort_unstable();
        if slack == 0 {
            spans.pop();
        }
        let ways = ways.into_iter().fold(Weight::ONE, Weight::times);
        let drawn = spans.into_iter().map(|span| u128::from(span) + 1);
        (ways < drawn.fold(Weight::ONE, Weight::times)).then_some(Cuts {
            terms,
            slack,
            total,
            complement,
        })
    }

    /// The number of parts.
    fn parts(&self) -> usize {
        self.terms.len() + usize::from(self.slack > 0)
    }

    /// The numbers from which the cut points are chosen are those below this.
    fn points(&self) -> u128 {
        u128::from(self.total) + self.parts() as u128 - 1
    }

    /// Numbers whose product is `U`, the number of ways to cut, which need not fit
    /// in any integer type.
    pub(super) fn factors(&self) -> Vec<u128> {
        let cuts = self.parts() as u64 - 1;
        let rest = (self.points() - u128::from(cuts)) as u64;
        binomial_factors(rest, cuts)
    }

    /// `U`, or `None` if it does not fit.
    #[cfg(test)]
    pub(super) fn count(&self) -> Option<u128> {
        self.factors()
            .into_iter()
            .try_fold(1u128, u128::checked_mul)
    }

    /// Writes the values into `buffer`; `false` is a miss.
    pub(super) fn attempt(&self, buffer: &mut [Option<u64>], choose: &mut impl Choose) -> bool {
        let points = self.points();
        let chosen = choose_sorted(points, self.parts() - 1, choose);
        let mut start = 0;
        let mut ends = chosen.iter().copied().chain([points]);
        let mut part = || {
            let end = ends.next().expect("a part");
            let part = end - start;
            start = end + 1;
            part
        };
        for &(variable, least, span) in &self.terms {
            let part = part();
            if part > u128::from(span) {
                return false;
            }
            let part = part as u64;
            let offset = if self.complement { span - part } else { part };
            buffer[variable.index()] = Some(least + offset);
        }
        self.slack == 0 || part() <= u128::from(self.slack)
    }
}

/// Numbers above 1 whose product is `C(rest + count, count)`, the number of ways to
/// choose `count` of `rest + count`, which need not fit in any integer type.
fn binomial_factors(rest: u64, count: u64) -> Vec<u128> {
    // The product is `(rest + 1) ... (rest + count) / (1 ... count)`, a whole
    // number, so every divisor can be taken out of the factors above it.
    let mut factors: Vec<u128> = (1..=count)
        .map(|i| u128::from(rest) + u128::from(i))
        .collect();
    for mut divisor in 2..=u128::from(count) {
        for factor in &mut factors {
            let (mut a, mut b) = (*factor, divisor);
            while b != 0 {
                (a, b) = (b, a % b);
            }
            *factor /= a;
            divisor /= a;
        }
        debug_assert_eq!(divisor, 1, "the quotient is a whole number");
    }
    factors.retain(|&factor| factor > 1);
    factors
}

/// `count` of the numbers below `points`, ascending, every such set equally likely
/// (R. Floyd, in J. Bentley, "A sample of brilliance", 1987). `points` is at least
/// `count`.
fn choose_sorted(points: u128, count: usize, choose: &mut impl Choose) -> SmallVec<[u128; 32]> {
    let mut chosen: SmallVec<[u128; 32]> = SmallVec::new();
    for next in points - count as u128..points {
        let drawn = choose.below_wide(next + 1);
        // `next` is above every number chosen before.
        match chosen.binary_search(&drawn) {
            Ok(_) => chosen.push(next),
            Err(at) => chosen.insert(at, drawn),
        }
    }
    chosen
}

/// The most runs of equal sets that a piece of a chain spans, unless it is all.
const MOST_RUNS: usize = 8;

/// Whether the first fraction, numerator and denominator, is below the second.
fn smaller(a: (Weight, Weight), b: (Weight, Weight)) -> bool {
    a.0.and(b.1) < b.0.and(a.1)
}

/// Values for the variables of a chain of `<` and `<=`, each at most as large as the
/// next, or below it, as their links require.
///
/// With `o_i` the number of strict links before the `i`-th variable and `a_i` its
/// value, the chain says that `b_i = a_i - o_i` does not decrease. Take `b_i` from
/// one range of `M` values for all, from the least to the greatest that any variable's
/// set allows. Non-decreasing `b_1 ... b_n` over that range correspond to the sets of
/// `n` of the numbers below `M + n - 1`, by `c_i = b_i - least + i`. So with each set
/// equally likely, every such sequence, and with it every solution, has the
/// probability `1 / C(M + n - 1, n)`, and that is `U`. A try misses where a value is
/// not in its variable's set.
///
/// Signed values are ordered as their bits with the sign bit flipped are, so the
/// step works on those *keys*.
#[derive(Clone, Debug)]
pub(super) struct Chain {
    /// Each variable with its set and `o_i`, in the order of the chain.
    terms: Vec<(Expr, Parts, u64)>,
    /// The bits that turn a value into its key and back.
    flip: u64,
    /// The least `b_i`, and the number `M + n - 1` of numbers to choose from.
    least: i128,
    points: u128,
}

impl Chain {
    /// The number of variables.
    pub(super) fn len(&self) -> usize {
        self.terms.len()
    }

    /// The steps for the `variables` of a chain, each with its set and whether the
    /// link to the next one is strict, for values of at most `max` that are keys
    /// after `flip`, each with the positions of its variables.
    ///
    /// The chain is cut where the sets change, and each piece of at least two
    /// variables is drawn as a chain over its own range, where that has a smaller `U`
    /// than drawing them apart. The links between pieces are then checks, and `U` is
    /// the product over the pieces, which the choice of cuts keeps small: one piece
    /// where all sets are alike, and the first variable alone where its set is a
    /// small part of the others'. The variables in no step are drawn from their sets.
    pub(super) fn pieces(
        variables: impl Iterator<Item = (Expr, Parts, bool)>,
        flip: u64,
        max: u64,
    ) -> Vec<(Range<usize>, Chain)> {
        let mut terms = Vec::new();
        // The bounds of the keys, which the links move along the chain: narrowing
        // may have stopped before doing so.
        let (mut lows, mut highs) = (Vec::new(), Vec::new());
        // Where the sets change, and both ends.
        let mut cuts = vec![0];
        let mut strict_before = 0u64;
        let mut strict_link = false;
        for (variable, parts, strict) in variables {
            let (low, high) = key_bounds(&parts, flip, max);
            let below = lows
                .last()
                .map_or(i128::MIN, |&low: &i128| low + i128::from(strict_link));
            lows.push(below.max(i128::from(low)));
            highs.push(i128::from(high));
            if terms.last().is_some_and(|(_, before, _)| *before != parts) {
                cuts.push(terms.len());
            }
            terms.push((variable, parts, strict_before));
            strict_before += u64::from(strict);
            strict_link = strict;
        }
        cuts.push(terms.len());
        for at in (1..terms.len()).rev() {
            let strict = i128::from(terms[at].2 - terms[at - 1].2);
            highs[at - 1] = highs[at - 1].min(highs[at] - strict);
        }
        // No values are in order, which the checks find.
        if lows.iter().zip(&highs).any(|(low, high)| low > high) {
            return Vec::new();
        }

        // The least `b_i` of a piece and the number of numbers it chooses from.
        let range = |piece: Range<usize>| {
            let shifted = |bounds: &[i128], at: usize| bounds[at] - i128::from(terms[at].2);
            let least = piece.clone().map(|at| shifted(&lows, at)).min();
            let greatest = piece.clone().map(|at| shifted(&highs, at)).max();
            let (least, greatest) = (least.expect("a term"), greatest.expect("a term"));
            // `M + n - 1`; `M` is at least 1, as every set has a value.
            (least, (greatest - least) as u128 + piece.len() as u128)
        };
        // `U` of a piece as a numerator and a denominator, so that no division is
        // needed to compare: `C(M + n - 1, n)` is `M (M + 1) ... (M + n - 1) / n!`.
        let cost = |piece: Range<usize>| {
            let count = piece.len() as u128;
            let times =
                |factors: &mut dyn Iterator<Item = u128>| factors.fold(Weight::ONE, Weight::times);
            let sets = terms[piece.clone()]
                .iter()
                .map(|(_, parts, _)| count_of(parts));
            let apart = (times(&mut sets.into_iter()), Weight::ONE);
            if count < 2 {
                return (apart, false);
            }
            let choices = range(piece).1 - count;
            let together = (
                times(&mut (1..=count).map(|i| choices + i)),
                times(&mut (1..=count)),
            );
            match smaller(together, apart) {
                true => (together, true),
                false => (apart, false),
            }
        };
        // The cheapest way to draw what is before each cut: the cut before the last
        // piece, `U` so far, and whether that piece is a chain.
        let mut best = vec![(0, (Weight::ONE, Weight::ONE), false)];
        for end in 1..cuts.len() {
            // A piece spans few of the runs of equal sets, or all, which bounds the
            // work for many runs.
            let starts = (0..1).chain(end.saturating_sub(MOST_RUNS).max(1)..end);
            let found = starts.map(|start| {
                let (piece, chain) = cost(cuts[start]..cuts[end]);
                let so_far = best[start].1;
                let total = (so_far.0.and(piece.0), so_far.1.and(piece.1));
                (start, total, chain)
            });
            let cheapest = found.reduce(|a, b| if smaller(b.1, a.1) { b } else { a });
            best.push(cheapest.expect("a piece"));
        }

        let mut pieces = Vec::new();
        let mut end = cuts.len() - 1;
        while end > 0 {
            let (start, _, chain) = best[end];
            if chain {
                let piece = cuts[start]..cuts[end];
                let (least, points) = range(piece.clone());
                let terms = terms[piece.clone()].to_vec();
                pieces.push((
                    piece,
                    Chain {
                        terms,
                        flip,
                        least,
                        points,
                    },
                ));
            }
            end = start;
        }
        pieces.reverse();
        pieces
    }

    /// Numbers whose product is `U`.
    pub(super) fn factors(&self) -> Vec<u128> {
        let count = self.terms.len() as u128;
        // `C(M + n - 1, n)` is the number of ways to choose `n` of `M - 1 + n`.
        binomial_factors((self.points - count) as u64, count as u64)
    }

    /// The variables of the chain.
    pub(super) fn variables(&self) -> impl Iterator<Item = Expr> {
        self.terms.iter().map(|&(variable, ..)| variable)
    }

    /// Writes the values into `buffer`; `false` is a miss.
    pub(super) fn attempt(&self, buffer: &mut [Option<u64>], choose: &mut impl Choose) -> bool {
        let chosen = choose_sorted(self.points, self.terms.len(), choose);
        for (number, ((variable, parts, strict_before), &at)) in
            self.terms.iter().zip(&chosen).enumerate()
        {
            let key = self.least + at as i128 - number as i128 + i128::from(*strict_before);
            let Ok(key) = u64::try_from(key) else {
                return false;
            };
            let value = key ^ self.flip;
            if !holds(parts, value) {
                return false;
            }
            buffer[variable.index()] = Some(value);
        }
        true
    }
}

/// The least and the greatest of the values of `parts`, each at most `max`, as keys:
/// with the bits of `flip`, which is 0 or the highest bit of `max`, turned over.
fn key_bounds(parts: &Parts, flip: u64, max: u64) -> (u64, u64) {
    let sets = || parts.iter().map(|(set, _)| set);
    let (first, last) = (&parts[0].0, &parts.last().expect("a value").0);
    let width = first.width();
    let mut low = first.min().expect("a value");
    let mut high = last.max().expect("a value");
    if flip != 0 {
        // The keys below `flip` are those of the values with that bit.
        let negative = Set::range(width, flip, max);
        let positive = Set::range(width, 0, flip - 1);
        if let Some(value) = sets().find_map(|set| set.intersect(&negative).min()) {
            low = value;
        }
        if let Some(value) = parts
            .iter()
            .rev()
            .find_map(|(set, _)| set.intersect(&positive).max())
        {
            high = value;
        }
    }
    (low ^ flip, high ^ flip)
}
