// SPDX-License-Identifier: MIT

//! Steps that write several variables at once, for the constraints that values
//! drawn independently almost never satisfy: `unique` (18.5.4) and `!=`, a sum with
//! few totals, which is drawn by cutting its total into parts ([`Cuts`]), and a
//! chain of `<` and `<=` ([`Chain`]).
//!
//! Each step has its own `U`: every combination of values that satisfies its
//! operator comes out with probability `1 / U`, and otherwise the step misses or
//! gives one that fails a later check. A step takes the place of the draws of its
//! variables, so the `U` of a plan stays the product over its steps.

use std::cmp::Reverse;
use std::collections::BTreeSet;
use std::ops::Range;

use smallvec::SmallVec;

use super::{Parts, count_of, holds, index_of, member};
use crate::model::Expr;
use crate::plan::weight::Weight;
use crate::random::Choose;
use crate::set::Set;

/// Values for several variables that differ where `unique` or `!=` says so, taken
/// one after the other from what is left of each variable's set: all of them from
/// each other, or with [`along`](Self::along) each from those of the earlier
/// variables that it has to differ from.
///
/// The `i`-th variable has `c_i` choices: the size of its set less a number of values
/// of it that the earlier variables are certain to have taken, so at most `c_i`
/// values are left. A choice beyond the values that are left misses. So every tuple
/// of values that differ as required comes out with probability `1 / (c_1 c_2 ...)`,
/// without any fraction to compute.
#[derive(Clone)]
pub(super) struct Unique {
    members: Vec<Member>,
    /// `None` if every two members differ, which are then in order of the size of
    /// their sets and of their greatest members.
    near: Option<Box<Near>>,
}

/// Ranges of the positions that [`Near`] shares.
pub(super) type Spans = SmallVec<[Range<usize>; 2]>;

/// The earlier members that each member differs from.
#[derive(Clone)]
struct Near {
    /// Positions of members, which the members share.
    earlier: Vec<usize>,
    /// For each member, the ranges of `earlier` that have those it differs from,
    /// some maybe in more than one.
    spans: Vec<Spans>,
}

#[derive(Clone)]
struct Member {
    variable: Expr,
    parts: Parts,
    choices: u128,
    /// Whether the set is that of the member before.
    repeats: bool,
}

impl Unique {
    /// The step for these variables with their sets. `None`: they cannot all differ.
    pub(super) fn new(mut variables: Vec<(Expr, Parts)>) -> Option<Unique> {
        // Of windows of one size, those that end first are drawn first, so that the
        // sets before a window say what is taken of it.
        variables
            .sort_by_key(|(variable, parts)| (count_of(parts), ends(parts).1, variable.index()));
        let mut members: Vec<Member> = Vec::with_capacity(variables.len());
        for (variable, parts) in variables {
            let repeats = members.last().is_some_and(|last| last.parts == parts);
            let choices = match members.last() {
                // One more has taken a value of the same set.
                Some(last) if repeats => last.choices - 1,
                _ => {
                    let others = members.iter().map(|other| &other.parts);
                    count_of(&parts).checked_sub(at_least_taken(&parts, others))?
                }
            };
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
        Some(Unique {
            members,
            near: None,
        })
    }

    /// The step for these members, in this order, each with its set, its number of
    /// choices and the ranges of `earlier` with the positions of the earlier members
    /// that it differs from.
    pub(super) fn along(members: Vec<(Expr, Parts, u128, Spans)>, earlier: Vec<usize>) -> Unique {
        let (members, spans): (Vec<_>, Vec<_>) = members
            .into_iter()
            .map(|(variable, parts, choices, spans)| {
                let member = Member {
                    variable,
                    parts,
                    choices,
                    repeats: false,
                };
                (member, spans)
            })
            .unzip();
        Unique {
            members,
            near: Some(Box::new(Near { earlier, spans })),
        }
    }

    /// The number of earlier members that the draws read, over all members.
    fn read(&self) -> usize {
        match &self.near {
            None => self.members.len() * self.members.len().saturating_sub(1) / 2,
            Some(near) => near.spans.iter().flatten().map(Range::len).sum(),
        }
    }

    /// The values that a try reads and writes.
    pub(super) fn operands(&self) -> usize {
        self.members.len() + self.read()
    }

    /// What making the step takes beyond a pass over its variables, in units of work:
    /// each variable is compared with those before it that it differs from, and for a
    /// step along a graph the cliques and the order are found too.
    pub(super) fn building_cost(&self) -> u64 {
        let read = self.read() as u64;
        match self.near {
            None => read / 2,
            Some(_) => 2 * read,
        }
    }

    /// Whether the step is worth taking; see [`narrows`].
    pub(super) fn narrows(&self, left_out: &mut (Weight, Weight)) -> bool {
        let choices = self.members.iter().map(|member| member.choices);
        let u = choices.fold(Weight::ONE, Weight::times);
        narrows(u, self.members.iter().map(|member| &member.parts), left_out)
    }

    /// The number of choices of each member.
    pub(super) fn bounds(&self) -> impl Iterator<Item = u128> {
        self.members.iter().map(|member| member.choices)
    }

    /// Writes values that differ as required into `buffer`; `false` is a miss.
    pub(super) fn attempt(&self, buffer: &mut [Option<u64>], choose: &mut impl Choose) -> bool {
        // Where the values taken so far are in the set of the current member.
        let mut taken: SmallVec<[u64; 64]> = SmallVec::new();
        for (number, current) in self.members.iter().enumerate() {
            let parts = &current.parts;
            let place = |other: &Member| {
                let value = buffer[other.variable.index()].expect("taken before");
                index_of(parts, value)
            };
            if let Some(near) = &self.near {
                taken.clear();
                for span in &near.spans[number] {
                    let members = near.earlier[span.clone()].iter();
                    taken.extend(members.filter_map(|&other| place(&self.members[other])));
                }
                taken.sort_unstable();
                // Two of them can have one value if they need not differ.
                taken.dedup();
            } else if current.repeats {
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

/// The least and the greatest member of the sets of `parts`.
pub(super) fn ends(parts: &Parts) -> (u64, u64) {
    let least = parts.first().and_then(|(set, _)| set.min());
    let most = parts.last().and_then(|(set, _)| set.max());
    (least.expect("a value"), most.expect("a value"))
}

/// A number of members of `parts` that variables with the sets `others`, all
/// different, are certain to take between them: at least those whose sets lie inside
/// it. If `parts` is all the numbers from `low` to `high`, also `k - (low - from)`
/// where `k` of the sets lie between `from` and `high`, as at most `low - from` of
/// their values are below `low`.
pub(super) fn at_least_taken<'a>(parts: &Parts, others: impl Iterator<Item = &'a Parts>) -> u128 {
    let (low, high) = ends(parts);
    let whole = count_of(parts) == u128::from(high - low) + 1;
    let mut inside = 0;
    // The least members of the sets that reach below `low` and end by `high`.
    let mut below = SmallVec::<[u64; 16]>::new();
    for other in others {
        if lies_in(other, parts) {
            inside += 1;
        } else if whole {
            let (least, most) = ends(other);
            if least < low && most <= high {
                below.push(least);
            }
        }
    }
    below.sort_unstable_by_key(|&least| Reverse(least));
    let mut taken = inside;
    for (more, &from) in below.iter().enumerate() {
        let between = inside + more as u128 + 1;
        taken = taken.max(between.saturating_sub(u128::from(low - from)));
    }
    taken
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
#[derive(Clone)]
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
    /// or there are too many numbers to choose from.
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
        Some(Cuts {
            terms,
            slack,
            total: u64::try_from(total).ok()?,
            complement,
        })
    }

    /// `U`, the number of ways to cut, as a numerator and a denominator.
    pub(super) fn ways(&self) -> (Weight, Weight) {
        binomial(self.points(), self.parts() as u128 - 1)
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
    #[cfg(test)]
    fn factors(&self) -> Vec<u128> {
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

/// Whether leaving out a step with this `U` that draws the variables with these sets,
/// as well as the steps of `left_out`, would at least double `U`. If not, the step is
/// added to them: `left_out` holds the `U` of the steps left out and that of drawing
/// their variables from their sets. So all steps that are left out together less than
/// double the tries.
fn narrows<'a>(
    u: Weight,
    sets: impl Iterator<Item = &'a Parts>,
    left_out: &mut (Weight, Weight),
) -> bool {
    let left = left_out.0.and(u);
    let apart = sets.fold(left_out.1, |apart, parts| apart.times(count_of(parts)));
    if left.times(2) <= apart {
        return true;
    }
    *left_out = (left, apart);
    false
}

/// Values for the variables of a chain of `<` and `<=`, each at most the next, or
/// below it, as their links require.
///
/// The members of the union of the variables' sets are numbered in the order of the
/// comparisons, from 0, and `r_i` is the number of the `i`-th variable's value. With
/// `o_i` the number of strict links before it, the chain says that `b_i = r_i - o_i`
/// does not decrease. So every `b_i` of a solution lies in one range of `M` numbers,
/// from the number of the first set's least member to that of the last set's greatest
/// less the strict links. The non-decreasing `b_1 ... b_n` over that range correspond
/// to the sets of `n` of the numbers below `M + n - 1`, by
/// `c_i = b_i - b_least + i - 1`. So with each set equally likely, every such
/// sequence, and with it every solution, has the probability `1 / C(M + n - 1, n)`,
/// and that is `U`. A try misses where a value is not in its variable's set: never
/// where all sets are alike.
///
/// The bounds of each `b_i` are those of its set, moved along the chain by the links.
/// Where they change, as with a bound on one element, one range for all would miss
/// often, so the chain is cut there into pieces, each a step of its own with its own
/// range and `U`. The links between pieces are left to their checks.
#[derive(Clone)]
pub(super) struct Chain {
    /// Each variable with its set and `o_i`, in the order of the chain.
    terms: Vec<(Expr, Parts, u64)>,
    /// The union of the sets, or more, and the number of its members.
    union: Set,
    count: u128,
    /// The number of members of the union that come before the least in the order of
    /// the comparisons: those below the sign bit for signed ones, else none.
    wrap: u128,
    /// The least `b_i`, and the number `M + n - 1` of numbers to choose from.
    least: u64,
    points: u128,
    /// `U`.
    weight: Weight,
}

impl Chain {
    /// The steps for the variables of a chain, in order, each with its set and whether
    /// the link to the next one is strict, in the order of signed or of unsigned
    /// numbers: one step for each piece of at least two, with the number of variables
    /// before it. `None`: no values of the sets are in this order.
    pub(super) fn pieces(
        variables: impl Iterator<Item = (Expr, Parts, bool)>,
        signed: bool,
    ) -> Option<Vec<(usize, Chain)>> {
        let mut terms = Vec::new();
        let mut union: Option<Set> = None;
        let mut strict_before = 0;
        for (variable, parts, strict) in variables {
            for (set, _) in &parts {
                union = Some(match union {
                    None => set.clone(),
                    Some(union) if set.is_subset(&union) => union,
                    Some(union) => union.union(set),
                });
            }
            terms.push((variable, parts, strict_before));
            strict_before += u64::from(strict);
        }
        let union = union.expect("a variable");
        let width = union.width();
        // The sign bit, or 0, and the values with it.
        let sign = if signed { width.max_value() / 2 + 1 } else { 0 };
        let negative = signed.then(|| Set::range(width, sign, width.max_value()));
        let count = union.count();
        let wrap = negative
            .as_ref()
            .map_or(0, |negative| count - union.intersect(negative).count());
        let number = |value: u64| {
            let index = u128::from(union.index_of(value).expect("in the union"));
            (index + count - wrap) % count
        };
        // The least and the greatest member of a set in the order of the comparisons.
        let ends = |parts: &Parts| {
            let sets = || parts.iter().map(|(set, _)| set);
            let least = || sets().find_map(Set::min).expect("a value");
            let greatest = || sets().rev().find_map(Set::max).expect("a value");
            let Some(negative) = &negative else {
                return (least(), greatest());
            };
            let positive = Set::range(width, 0, sign - 1);
            let low = sets().find_map(|set| set.intersect(negative).min());
            let high = sets().rev().find_map(|set| set.intersect(&positive).max());
            (low.unwrap_or_else(least), high.unwrap_or_else(greatest))
        };
        // The bounds of each `b_i`, which the links move along the chain.
        let (mut lows, mut highs) = (Vec::new(), Vec::new());
        let mut floor = 0;
        for (_, parts, strict_before) in &terms {
            let (low, high) = ends(parts);
            let strict_before = i128::from(*strict_before);
            floor = i128::max(floor, number(low) as i128 - strict_before);
            lows.push(floor);
            highs.push(number(high) as i128 - strict_before);
        }
        for at in (1..terms.len()).rev() {
            highs[at - 1] = highs[at - 1].min(highs[at]);
        }
        if lows.iter().zip(&highs).any(|(low, high)| low > high) {
            return None;
        }
        // Cut where the bounds change, then join each run of equal bounds to the piece
        // before it unless one chain for both has about more tries than two.
        let mut factorials = vec![Weight::ONE];
        for factor in 1..=terms.len() {
            let before = factorials[factor - 1];
            factorials.push(before.times(factor as u128));
        }
        // About `C(M + n - 1, n)` times `n!`, without a factor for each `n`.
        let about = |from: usize, to: usize| {
            let n = to - from;
            let middle = (highs[to - 1] - lows[from]) as u128 + 1 + n as u128 / 2;
            power(middle, n)
        };
        let mut starts = vec![0];
        let mut run = 0;
        for at in 1..=terms.len() {
            if at < terms.len() && (lows[at], highs[at]) == (lows[at - 1], highs[at - 1]) {
                continue;
            }
            if run > 0 {
                let before = *starts.last().expect("a piece");
                let joined = about(before, at)
                    .and(factorials[run - before])
                    .and(factorials[at - run]);
                let apart = about(before, run)
                    .and(about(run, at))
                    .and(factorials[at - before]);
                if joined > apart {
                    starts.push(run);
                }
            }
            run = at;
        }
        starts.push(terms.len());
        let pieces = starts.windows(2).map(|piece| (piece[0], piece[1]));
        let chains = pieces
            .filter(|&(from, to)| to - from > 1)
            .map(|(from, to)| {
                let n = (to - from) as u128;
                // `M + n - 1`, where `M` is at least 1.
                let points = (highs[to - 1] - lows[from]) as u128 + n;
                let (over, under) = binomial(points, n);
                let chain = Chain {
                    terms: terms[from..to].to_vec(),
                    union: union.clone(),
                    count,
                    wrap,
                    least: lows[from] as u64,
                    points,
                    weight: over.divided_by(under),
                };
                (from, chain)
            });
        Some(chains.collect())
    }

    /// Whether the step is worth taking; see [`narrows`].
    pub(super) fn narrows(&self, left_out: &mut (Weight, Weight)) -> bool {
        let sets = self.terms.iter().map(|(_, parts, _)| parts);
        narrows(self.weight, sets, left_out)
    }

    /// The number of variables.
    pub(super) fn len(&self) -> usize {
        self.terms.len()
    }

    /// `U`.
    pub(super) fn weight(&self) -> Weight {
        self.weight
    }

    /// `U`, or `None` if it does not fit.
    #[cfg(test)]
    pub(super) fn count(&self) -> Option<u128> {
        let count = self.terms.len() as u128;
        binomial_factors((self.points - count) as u64, count as u64)
            .into_iter()
            .try_fold(1u128, u128::checked_mul)
    }

    /// Writes the values into `buffer`; `false` is a miss.
    pub(super) fn attempt(&self, buffer: &mut [Option<u64>], choose: &mut impl Choose) -> bool {
        let chosen = choose_sorted(self.points, self.terms.len(), choose);
        for (number, ((variable, parts, strict_before), at)) in
            self.terms.iter().zip(chosen).enumerate()
        {
            // At most the number of the last set's greatest member, as `at - number`
            // is at most `M - 1`.
            let ranked = u128::from(self.least) + (at - number as u128);
            let mut index = ranked + u128::from(*strict_before) + self.wrap;
            if index >= self.count {
                index -= self.count;
            }
            let value = self.union.nth(index as u64);
            if !holds(parts, value) {
                return false;
            }
            buffer[variable.index()] = Some(value);
        }
        true
    }
}

/// `C(points, count)`, the number of ways to choose `count` of the numbers below
/// `points`, as a numerator and a denominator, which needs no division:
/// `(points - count + 1) ... points / count!`.
fn binomial(points: u128, count: u128) -> (Weight, Weight) {
    let times = |first: u128| (1..=count).fold(Weight::ONE, |w, i| w.times(first + i));
    (times(points - count), times(0))
}

/// `base` to the power of `exponent`, or a little more.
fn power(base: u128, exponent: usize) -> Weight {
    let mut result = Weight::ONE;
    for bit in (0..usize::BITS - exponent.leading_zeros()).rev() {
        result = result.and(result);
        if exponent >> bit & 1 == 1 {
            result = result.times(base);
        }
    }
    result
}

/// `count` of the numbers below `points`, ascending, every such set equally likely
/// (R. Floyd, in J. Bentley, "A sample of brilliance", 1987). `points` is at least
/// `count`.
fn choose_sorted(points: u128, count: usize, choose: &mut impl Choose) -> SmallVec<[u128; 32]> {
    // Inserting into a sorted list moves half of it, which for many numbers costs
    // far more than a tree does. Both make the same decisions and give the same.
    if count > 64 {
        let mut chosen = BTreeSet::new();
        for next in points - count as u128..points {
            let drawn = choose.below_wide(next + 1);
            if !chosen.insert(drawn) {
                chosen.insert(next);
            }
        }
        return chosen.into_iter().collect();
    }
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

/// Numbers above 1 whose product is `C(rest + count, count)`, the number of ways to
/// choose `count` of `rest + count`, which need not fit in any integer type.
/// `rest + count` is at most 2^64. Quadratic in `count`, so for tests only.
#[cfg(test)]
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
