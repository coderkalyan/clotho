// SPDX-License-Identifier: MIT

//! What random array sizes take: several solves of the parts that are solved
//! together, the sizes first, then everything with the sizes known (18.5.7.1).
//!
//! A [`Call`] holds what one solve gives the next. A solve that chooses sizes also
//! chooses the items of the distributions that constraints connect with them, with the
//! values that their conditions, weights and bounds have. The later solves require all
//! of these, so that each has the probability that one solve would give it. Where a
//! later solve has no solution with them, it gives up those of the distributions
//! concerned, weighs these again for the sizes as they are, and is approximate, as are
//! the solves after it. A distribution that nothing connects with a size is chosen in
//! the last solve.
//!
//! Which soft constraints over sizes hold at some size is not asked yet. A call stops
//! with a panic where that would decide its result: where a size solve discards a soft
//! constraint, which then must not size anything (18.4), and where a later solve
//! cannot keep what a size solve has kept. A constraint that is left undecided in a
//! component over the limit of the call ([`Solution::past_limit`]) is instead
//! discarded from that solve alone: a size solve then chooses without it, and a later
//! solve can drop what the sizes were chosen with.

use std::collections::BTreeSet;

use crate::kept::Store;
use crate::model::ConstraintId;
use crate::random::RandomSource;
use crate::request::Part;
use crate::soft::SoftOutcome;
use crate::solver::{PartConstraint, Solution, SolveError, Solver};
use crate::steps::Choices;

const UNPROBED: &str = "a soft constraint on an array size would have to be probed, \
     which crv_call does not do yet";

/// A part of one solve of a [`Call`].
#[derive(Clone, Copy, Debug)]
pub struct CallPart<'a> {
    /// The part as [`Solver::solve`] takes it.
    pub part: Part<'a>,
    /// A number that stands for this part in every solve of the call, as for one
    /// object's class or one iteration of one of its loops. Two parts of one solve
    /// differ in it, also parts of different objects.
    pub key: u64,
    /// The variables of the part, by number, whose values this solve chooses for
    /// good. A solve with none is the last one.
    pub sizes: &'a [usize],
}

/// What the solves of one group of parts share: those of one `randomize()` call that
/// are solved together. They are solves of one [`Solver`].
#[derive(Debug, Default)]
pub struct Call {
    /// What later solves have to require.
    store: Store,
    /// The variables that solves have chosen as sizes.
    sizes: BTreeSet<(u64, usize)>,
    /// The distributions whose carried items have been given up, by the key of the
    /// part and the constraint.
    dropped: BTreeSet<(u64, usize)>,
    /// Set once a carried value has been given up.
    dropped_values: bool,
    /// [`Choices::excess`] and [`Choices::past_limit`] of its solves.
    excess: u64,
    past_limit: bool,
    /// The soft constraints that size solves have kept.
    sized_softs: BTreeSet<(u64, usize)>,
}

impl Call {
    /// A call that has not solved anything.
    pub fn new() -> Call {
        Call::default()
    }

    /// [`Solver::solve`] for one solve of the call. A solve whose parts have
    /// [sizes](CallPart::sizes) leaves out what the sizes are not chosen by; the
    /// caller then gives their values as known ones in the next.
    ///
    /// The result is approximate also where something carried has been given up.
    ///
    /// Panics as [`Solver::solve`] does, if two of the parts have one
    /// [key](CallPart::key), if none has the key of a part that a choice is carried
    /// for, and for a soft constraint over a size that the call would have to probe,
    /// as the [module](self) says.
    pub fn solve<'s>(
        &mut self,
        solver: &'s mut Solver,
        parts: &[CallPart<'_>],
        random: &mut impl RandomSource,
    ) -> Result<Option<Solution<'s>>, SolveError> {
        let mut keys: Vec<u64> = parts.iter().map(|part| part.key).collect();
        keys.sort_unstable();
        if let Some(pair) = keys.windows(2).find(|pair| pair[0] == pair[1]) {
            panic!("two parts of a solve have the key {}", pair[0]);
        }
        // A caller may leave out a part that nothing was chosen for, as one whose
        // constraints every earlier solve left out. A choice carried for a part that
        // is gone would be required of nothing, or the keys do not stand for the
        // same parts in all solves.
        let gone = self
            .store
            .keys()
            .find(|key| keys.binary_search(key).is_err());
        if let Some(key) = gone {
            panic!("no part has the key {key}, for which a choice is carried");
        }
        let mut choices = Choices {
            excess: self.excess,
            past_limit: self.past_limit,
            ..Choices::default()
        };
        let (mut constraints, mut values) = (0, 0);
        for part in parts {
            self.store
                .part(part.key, constraints, values, &mut choices.carried);
            let chosen = self.sizes.range((part.key, 0)..=(part.key, usize::MAX));
            choices
                .chosen_sizes
                .extend(chosen.map(|&(_, v)| values + v));
            let model = solver.model(part.part.model);
            choices
                .sizes
                .extend(part.sizes.iter().map(|&variable| values + variable));
            constraints += model.constraint_count();
            values += part.part.values.len();
        }
        let sized = !choices.sizes.is_empty();
        let plain: Vec<Part> = parts.iter().map(|part| part.part).collect();
        // The error of a constraint stands, whatever the sizes would be without the
        // soft constraints.
        let Some(approximate) = solver.run(&plain, random, &mut choices)? else {
            assert!(sized || self.sized_softs.is_empty(), "{UNPROBED}");
            return Ok(None);
        };
        let key = |constraint| {
            let at = solver.part_of(constraint);
            (parts[at.part].key, at.constraint.index())
        };
        for part in parts {
            self.sizes
                .extend(part.sizes.iter().map(|&variable| (part.key, variable)));
        }
        // The key and number of the variable at a position among the values.
        let at = |position| {
            let (part, variable) = solver.variable_of(position);
            (parts[part].key, variable)
        };
        for &(id, _) in &choices.dropped.dists {
            self.dropped.insert(key(id));
        }
        self.dropped_values |= !choices.dropped.values.is_empty();
        let cut: BTreeSet<(u64, usize)> = choices.cut_softs.iter().map(|&id| key(id)).collect();
        self.excess = choices.excess;
        self.past_limit = choices.past_limit;
        self.store.update(&choices.dropped, choices.chosen, key, at);
        // What was given up stays so in the solves after.
        for (number, part) in parts.iter().enumerate() {
            let dropped = self.dropped.range((part.key, 0)..=(part.key, usize::MAX));
            for &(_, constraint) in dropped {
                solver.roughly_weighed(PartConstraint {
                    part: number,
                    constraint: ConstraintId(constraint),
                });
            }
        }
        let dropped = !self.dropped.is_empty() || self.dropped_values;
        // What a solve has lost to the limit leaves the solves after it approximate.
        let dropped = dropped || self.past_limit;
        let solution = solver.solution(approximate || dropped);
        for soft in solution.soft {
            let key = parts[soft.constraint.part].key;
            let id = (key, soft.constraint.constraint.index());
            // One that a `disable soft` removes or that has no value sizes nothing,
            // at any size; only a contradiction can depend on the sizes.
            // In a component over the limit of the call, a try that needs a search
            // ends without a proof, so what is discarded as undecided there says
            // nothing about the sizes: they stay, and the constraint is out of that
            // solve.
            let lost = match soft.outcome {
                SoftOutcome::Conflict => true,
                SoftOutcome::Undecided => !cut.contains(&id),
                _ => false,
            };
            if sized {
                assert!(!lost, "{UNPROBED}");
                if soft.outcome == SoftOutcome::Kept {
                    self.sized_softs.insert(id);
                }
            } else {
                assert!(!lost || !self.sized_softs.contains(&id), "{UNPROBED}");
            }
        }
        Ok(Some(solution))
    }
}

#[cfg(test)]
mod tests;
