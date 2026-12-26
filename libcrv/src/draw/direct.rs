// SPDX-License-Identifier: MIT

//! Steps that write several variables at once, for the two operators that values
//! drawn independently almost never satisfy: `unique` (18.5.4) and a sum with few
//! totals. A sum is drawn from a table of counts ([`Sum`]), or if that would be too
//! large, by cutting its total into parts ([`Cuts`]).
//!
//! Each step has its own `U`: every combination of values that satisfies its
//! operator comes out with probability `1 / U`, and otherwise the step misses or
//! gives one that fails a later check. A step takes the place of the draws of its
//! variables, so the `U` of a plan stays the product over its steps.

use smallvec::SmallVec;

use super::{Parts, count_of, holds, index_of, member};
use crate::model::Expr;
use crate::random::Choose;
use crate::set::Range;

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

/// Values for several variables whose sum lies in a range, every such combination
/// equally likely: the combinations are counted, and one is picked by its number.
///
/// The values are counted as offsets from each variable's least one, over the ranges
/// of its set. Bits of the set that are known, and gaps among the wanted totals, are
/// left to checks.
///
/// The table holds running sums of counts, so that the number of combinations with
/// one offset in an interval is a difference of its entries, and a value is found by
/// bisection. The running sums wrap around 2^128; every difference that is used is a
/// count of combinations of the step, which fits, so it is exact.
#[derive(Clone, Debug)]
pub(super) struct Sum {
    terms: Vec<Term>,
    /// The offsets may add up to `low..=high`.
    low: u64,
    high: u64,
    /// For each term and each total `t` up to `high`, the sum over the totals `s <= t`
    /// of the number of combinations of the offsets of that term and the ones after it
    /// that add up to at most `s`, modulo 2^128.
    rows: Vec<u128>,
    /// The number of combinations of all terms with a total in range.
    count: u128,
}

#[derive(Clone, Debug)]
struct Term {
    variable: Expr,
    parts: Parts,
    least: u64,
    /// The values of the set less `least`.
    offsets: Vec<Range>,
}

/// Values for several variables whose sum lies in a range, for a sum whose table
/// would be too large: the total is cut into one part per variable, without regard to
/// the largest value that each allows, and a try misses if a part is above it.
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
    /// or so much is to be cut that the parts would often be too large.
    ///
    /// A part of a large total `t` cut into `n` is above `c` in about `exp(-n c / t)`
    /// of the cases. `t <= n (c + 1) / 4` for the narrowest variable's largest offset
    /// `c` keeps that at a few percent for each variable, so that a try of tens of
    /// them still often hits. The slack is one part only, and may be too large in most
    /// cases but not in nearly all.
    pub(super) fn new(
        variables: impl Iterator<Item = (Expr, Parts)>,
        low: u128,
        high: u128,
    ) -> Option<Cuts> {
        let (mut least_total, mut span_total) = (0u128, 0u128);
        let mut narrowest = u64::MAX;
        let mut terms = Vec::new();
        for (variable, parts) in variables {
            let least = parts[0].0.min().expect("a value");
            let span = parts.last().expect("a value").0.max().expect("a value") - least;
            if count_of(&parts) != u128::from(span) + 1 {
                return None;
            }
            least_total += u128::from(least);
            span_total += u128::from(span);
            narrowest = narrowest.min(span);
            terms.push((variable, least, span));
        }
        let high = high.checked_sub(least_total)?.min(span_total);
        let low = low.saturating_sub(least_total);
        let slack = u64::try_from(high.checked_sub(low)?).ok()?;
        let all = span_total + u128::from(slack);
        let complement = high > all - high;
        let total = if complement { all - high } else { high };
        let count = terms.len() as u128 + u128::from(slack > 0);
        let fits = total.checked_mul(4)? <= count * (u128::from(narrowest) + 1)
            && (slack == 0 || total <= 4 * count * (u128::from(slack) + 1));
        // A choice is among at most 2^64 values.
        if !fits || total + count - 1 > 1 << 64 {
            return None;
        }
        Some(Cuts {
            terms,
            slack,
            total: u64::try_from(total).ok()?,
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
    pub(super) fn factors(&self) -> Vec<u64> {
        let cuts = self.parts() as u64 - 1;
        let rest = (self.points() - u128::from(cuts)) as u64;
        // `U` is `(rest + 1) ... (rest + cuts) / (1 ... cuts)`, a whole number, so
        // every divisor can be taken out of the factors above it.
        let mut factors: Vec<u64> = (1..=cuts).map(|i| rest + i).collect();
        for mut divisor in 2..=cuts {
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

    /// `U`, or `None` if it does not fit.
    #[cfg(test)]
    pub(super) fn count(&self) -> Option<u128> {
        let factors = self.factors().into_iter().map(u128::from);
        factors.into_iter().try_fold(1u128, u128::checked_mul)
    }

    /// What picking the values counts as work.
    pub(super) fn try_cost(&self) -> u64 {
        let parts = self.parts() as u64;
        8 * parts + parts * parts / 8
    }

    /// The memory the step keeps, in units of about one step.
    pub(super) fn size(&self) -> usize {
        self.terms.len() / 8
    }

    /// Writes the values into `buffer`; `false` is a miss.
    pub(super) fn attempt(&self, buffer: &mut [Option<u64>], choose: &mut impl Choose) -> bool {
        let points = self.points();
        // The chosen numbers, ascending: every set of them equally likely (R. Floyd,
        // in J. Bentley, "A sample of brilliance", 1987).
        let mut chosen: SmallVec<[u64; 64]> = SmallVec::new();
        for next in points - (self.parts() as u128 - 1)..points {
            let drawn = choose.below(next + 1);
            // `next` is above every number chosen before.
            match chosen.binary_search(&drawn) {
                Ok(_) => chosen.push(next as u64),
                Err(at) => chosen.insert(at, drawn),
            }
        }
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

/// Why there is no [`Sum`] step.
pub(super) enum Unfit {
    /// No values add up to a wanted total.
    NoSolution,
    /// The table would have more entries than allowed, or the combinations with a
    /// total up to the largest wanted one are too many to count in 128 bits.
    TooLarge,
}

impl Sum {
    /// The step for these variables with their sets, whose values are to add up to
    /// `low..=high`, with a table of at most `entries` entries.
    pub(super) fn new(
        variables: impl Iterator<Item = (Expr, Parts)>,
        low: u128,
        high: u128,
        entries: usize,
    ) -> Result<Sum, Unfit> {
        let (mut least_total, mut span_total) = (0u128, 0u128);
        let terms: Vec<Term> = variables
            .map(|(variable, parts)| {
                let ranges = parts.iter().flat_map(|(set, _)| set.ranges());
                let least = parts[0].0.min().expect("a value");
                let offsets: Vec<Range> = ranges
                    .map(|range| Range {
                        low: range.low - least,
                        high: range.high - least,
                    })
                    .collect();
                least_total += u128::from(least);
                span_total += u128::from(offsets.last().expect("a value").high);
                Term {
                    variable,
                    parts,
                    least,
                    offsets,
                }
            })
            .collect();
        let high = high.checked_sub(least_total).ok_or(Unfit::NoSolution)?;
        let high = high.min(span_total);
        let low = low.saturating_sub(least_total);
        if low > high {
            return Err(Unfit::NoSolution);
        }
        let fits = (high + 1).checked_mul(terms.len() as u128);
        if fits.is_none_or(|size| size > entries as u128) {
            return Err(Unfit::TooLarge);
        }
        // Both fit, as the table has more entries than either.
        let (low, high) = (low as u64, high as u64);
        let width = high as usize + 1;
        let mut rows = vec![0u128; width * terms.len()];
        for (number, term) in terms.iter().enumerate().rev() {
            let (row, after) = rows[number * width..].split_at_mut(width);
            // With no term left there is one combination, of total 0.
            let after = |total: usize| match after.get(total) {
                Some(&sum) => sum.wrapping_sub(total.checked_sub(1).map_or(0, |at| after[at])),
                None => 1,
            };
            // The sum of `after(total - offset)` over the offsets of this term: the
            // number of combinations of this term and the later ones.
            let mut window = 0u128;
            let mut sum = 0u128;
            for (total, entry) in row.iter_mut().enumerate() {
                for range in &term.offsets {
                    // What leaves the window was added before, so this stays positive.
                    if total as u64 > range.high {
                        window -= after(total - range.high as usize - 1);
                    }
                }
                for range in &term.offsets {
                    if total as u64 >= range.low {
                        let entering = after(total - range.low as usize);
                        window = window.checked_add(entering).ok_or(Unfit::TooLarge)?;
                    }
                }
                sum = sum.wrapping_add(window);
                *entry = sum;
            }
        }
        let mut sum = Sum {
            terms,
            low,
            high,
            rows,
            count: 0,
        };
        // All combinations up to `high`, less those below `low`. Term 0 has the
        // offset 0, so no count of any later terms exceeds these.
        sum.count = sum.at_most(0, high) - low.checked_sub(1).map_or(0, |t| sum.at_most(0, t));
        if sum.count == 0 {
            return Err(Unfit::NoSolution);
        }
        Ok(sum)
    }

    /// The running sum up to `total` of the row of the terms from `number` on.
    fn running(&self, number: usize, total: u64) -> u128 {
        let width = self.high as usize + 1;
        match self.rows.get(number * width + total as usize) {
            Some(&sum) => sum,
            None => u128::from(total) + 1,
        }
    }

    /// The number of combinations of the terms from `number` on with a total of at
    /// most `total`.
    fn at_most(&self, number: usize, total: u64) -> u128 {
        let before = total.checked_sub(1).map_or(0, |t| self.running(number, t));
        self.running(number, total).wrapping_sub(before)
    }

    /// The number of combinations of the terms from `number` on in which the offset
    /// of term `number` is in `first..=last` and the total in `low..=high`, where
    /// `first <= last <= high`.
    fn with_offset(&self, number: usize, first: u64, last: u64, low: u64, high: u64) -> u128 {
        // The sum over the offsets of `at_most(number + 1, total - offset)`.
        let up_to = |total: u64| {
            if total < first {
                return 0;
            }
            let below = total.checked_sub(last + 1);
            let below = below.map_or(0, |t| self.running(number + 1, t));
            self.running(number + 1, total - first).wrapping_sub(below)
        };
        up_to(high).wrapping_sub(low.checked_sub(1).map_or(0, up_to))
    }

    pub(super) fn count(&self) -> u128 {
        self.count
    }

    /// The number of entries of the table.
    pub(super) fn entries(&self) -> usize {
        self.rows.len()
    }

    /// What building the table counts as work.
    pub(super) fn build_cost(&self) -> u64 {
        let ranges: usize = self.terms.iter().map(|term| term.offsets.len()).sum();
        (self.high + 1) * ranges as u64 / 16
    }

    /// What picking a combination counts as work.
    pub(super) fn try_cost(&self) -> u64 {
        let ranges: usize = self.terms.iter().map(|term| term.offsets.len()).sum();
        ranges as u64 + 8 * self.terms.len() as u64
    }

    /// Writes the values into `buffer`; `false` is a miss.
    pub(super) fn attempt(&self, buffer: &mut [Option<u64>], choose: &mut impl Choose) -> bool {
        let mut index = choose.below_wide(self.count);
        let (mut low, mut high) = (self.low, self.high);
        for (number, term) in self.terms.iter().enumerate() {
            let offset = term.offsets.iter().find_map(|range| {
                let last = range.high.min(high);
                if range.low > last {
                    return None;
                }
                let count = self.with_offset(number, range.low, last, low, high);
                if index >= count {
                    index -= count;
                    return None;
                }
                // The least offset with more than `index` combinations up to it.
                let (mut from, mut to) = (range.low, last);
                while from < to {
                    let middle = from + (to - from) / 2;
                    if index < self.with_offset(number, range.low, middle, low, high) {
                        to = middle;
                    } else {
                        from = middle + 1;
                    }
                }
                if from > range.low {
                    index -= self.with_offset(number, range.low, from - 1, low, high);
                }
                Some(from)
            });
            let offset = offset.expect("the number is below the count");
            (low, high) = (low.saturating_sub(offset), high - offset);
            let value = term.least + offset;
            if !holds(&term.parts, value) {
                return false;
            }
            buffer[term.variable.index()] = Some(value);
        }
        true
    }
}
