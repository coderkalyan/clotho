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

use std::collections::BTreeMap;

use crate::model::ConstraintId;
use crate::random::RandomSource;
use crate::request::Part;
use crate::solver::{Solution, SolveError, Solver};
use crate::steps::{Carried, Choices};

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
    /// What later solves have to require, by the key of the part and the constraint.
    carried: BTreeMap<(u64, usize), Carried>,
    /// Set once something carried has been given up.
    dropped: bool,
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
    /// Panics as [`Solver::solve`] does, and if two of the parts have one
    /// [key](CallPart::key).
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
        let mut choices = Choices::default();
        let (mut constraints, mut values) = (0, 0);
        for part in parts {
            let model = solver.model(part.part.model);
            let carried = self.carried.range((part.key, 0)..=(part.key, usize::MAX));
            let carried =
                carried.map(|(&(_, c), carried)| (ConstraintId(constraints + c), carried.clone()));
            choices.carried.extend(carried);
            choices
                .sizes
                .extend(part.sizes.iter().map(|&variable| values + variable));
            constraints += model.constraint_count();
            values += part.part.values.len();
        }
        let plain: Vec<Part> = parts.iter().map(|part| part.part).collect();
        let Some(approximate) = solver.run(&plain, random, &mut choices)? else {
            return Ok(None);
        };
        let key = |constraint| {
            let at = solver.part_of(constraint, &plain);
            (parts[at.part].key, at.constraint.index())
        };
        for constraint in choices.dropped {
            self.carried.remove(&key(constraint));
            self.dropped = true;
        }
        for (constraint, carried) in choices.chosen {
            self.carried.insert(key(constraint), carried);
        }
        Ok(Some(solver.solution(approximate || self.dropped)))
    }
}

#[cfg(test)]
mod tests;
