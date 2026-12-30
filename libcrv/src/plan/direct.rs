// SPDX-License-Identifier: MIT

//! Steps that write several variables at once, for the two operators that values
//! drawn independently almost never satisfy: `unique` (18.5.4) and a sum with few
//! totals, which is drawn by cutting its total into parts ([`Cuts`]).
//!
//! Each step has its own `U`: every combination of values that satisfies its
//! operator comes out with probability `1 / U`, and otherwise the step misses or
//! gives one that fails a later check. A step takes the place of the draws of its
//! variables, so the `U` of a plan stays the product over its steps.

use smallvec::SmallVec;

use super::{Parts, count_of, index_of, member};
use crate::model::Expr;
use crate::plan::weight::Weight;
use crate::random::Choose;

/// Distinct values for several variables, taken one after the other from what is
/// left of each variable's set.
///
/// The variables are taken in order of the size of their sets. The `i`-th has `c_i`
/// choices: the size of its set less the number of earlier variables whose sets lie
/// inside it. Those have each taken a value of this set, so at most `c_i` values are
/// left. A choice beyond the values that are left misses. So every tuple of distinct
/// values comes out with probability `1 / (c_1 c_2 ...)`, without any fraction to
/// compute.
#[derive(Clone)]
pub(super) struct Unique {
    members: Vec<Member>,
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

    /// Whether leaving this step out, as well as those of `left_out`, would at least
    /// double `U`. If not, this step is added to them: `left_out` holds the `U` of
    /// the steps left out and that of drawing their variables from their sets. So
    /// all steps that are left out together less than double the tries.
    pub(super) fn narrows(&self, left_out: &mut (Weight, Weight)) -> bool {
        let (mut left, mut apart) = *left_out;
        for member in &self.members {
            left = left.times(member.choices);
            apart = apart.times(count_of(&member.parts));
        }
        if left.times(2) <= apart {
            return true;
        }
        *left_out = (left, apart);
        false
    }

    /// The number of choices of each member.
    pub(super) fn bounds(&self) -> impl Iterator<Item = u128> {
        self.members.iter().map(|member| member.choices)
    }

    /// Writes distinct values into `buffer`; `false` is a miss. With `PAST`, a
    /// variable that misses takes a value that another has, and the step goes on.
    pub(super) fn attempt<const PAST: bool>(
        &self,
        buffer: &mut [Option<u64>],
        choose: &mut impl Choose,
    ) -> bool {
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
                    // Only after a miss can the value be there.
                    if let Err(at) = taken.binary_search(&place) {
                        taken.insert(at, place);
                    }
                }
            } else {
                taken.clear();
                taken.extend(self.members[..number].iter().filter_map(place));
                taken.sort_unstable();
                if PAST {
                    taken.dedup();
                }
            }
            let mut index = choose.below(current.choices);
            let left = count_of(parts) - taken.len() as u128;
            if u128::from(index) < left {
                // The `index`-th value that is not taken.
                for &place in &taken {
                    if place > index {
                        break;
                    }
                    index += 1;
                }
            } else if PAST {
                // Fewer choices are beyond what is left than there are values taken.
                index = taken[(u128::from(index) - left) as usize];
            } else {
                return false;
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

    /// `U`, the number of ways to cut, as a numerator and a denominator:
    /// `(t + 1) ... (t + n - 1) / (n - 1)!`, which needs no division.
    pub(super) fn ways(&self) -> (Weight, Weight) {
        let cuts = self.parts() as u64 - 1;
        let total = u128::from(self.total);
        let times =
            |first: u128| (1..=cuts).fold(Weight::ONE, |w, i| w.times(first + u128::from(i)));
        (times(total), times(0))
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

    /// Writes the values into `buffer`; `false` is a miss. With `PAST`, a part above
    /// what its variable allows becomes the largest that it does, and the step goes
    /// on.
    pub(super) fn attempt<const PAST: bool>(
        &self,
        buffer: &mut [Option<u64>],
        choose: &mut impl Choose,
    ) -> bool {
        let points = self.points();
        let chosen = choose_sorted(points, self.parts() - 1, choose);
        let mut start = 0;
        let mut ends = chosen.iter().map(|&at| u128::from(at)).chain([points]);
        let mut part = || {
            let end = ends.next().expect("a part");
            let part = end - start;
            start = end + 1;
            part
        };
        for &(variable, least, span) in &self.terms {
            let part = part();
            if !PAST && part > u128::from(span) {
                return false;
            }
            let part = part.min(u128::from(span)) as u64;
            let offset = if self.complement { span - part } else { part };
            buffer[variable.index()] = Some(least + offset);
        }
        self.slack == 0 || part() <= u128::from(self.slack)
    }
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

/// `count` of the numbers below `points`, ascending, every such set equally likely
/// (R. Floyd, in J. Bentley, "A sample of brilliance", 1987). `points` is at most
/// 2^64 and at least `count`.
fn choose_sorted(points: u128, count: usize, choose: &mut impl Choose) -> SmallVec<[u64; 64]> {
    let mut chosen: SmallVec<[u64; 64]> = SmallVec::new();
    for next in points - count as u128..points {
        let drawn = choose.below(next + 1);
        // `next` is above every number chosen before.
        match chosen.binary_search(&drawn) {
            Ok(_) => chosen.push(next as u64),
            Err(at) => chosen.insert(at, drawn),
        }
    }
    chosen
}
