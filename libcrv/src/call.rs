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
//! A soft constraint that a size solve discards sizes nothing (18.4), and neither does
//! one that holds at no size (18.5.13): the call starts over without them
//! ([`Step::Restart`]). Which hold at no size shows only once the elements are there,
//! so it is asked only where the last solve cannot keep what a size solve has kept
//! ([`Call::judge`]).

use std::cmp::Reverse;
use std::collections::{BTreeMap, BTreeSet};

use crate::model::ConstraintId;
use crate::random::{RandomSource, SplitMix64};
use crate::request::{ModelId, Part, Value};
use crate::soft::SoftOutcome;
use crate::solver::{Solution, SolveError, Solver};
use crate::steps::{Carried, Choices};

/// The most times a call answers [`Step::Restart`].
pub const MAX_RESTARTS: u32 = 256;

/// The sizes after which a soft constraint that has held at none of them is given up
/// without proof.
const TRIES: usize = 4;

/// The seed of the solves that probe, so that what is kept depends on the problem.
const SEED: u64 = 0x5eed_90be;

/// A constraint by the key of its part and its number.
type Id = (u64, usize);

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

/// How a solve of a [`Call`] ended.
#[derive(Debug)]
pub enum Step<'s> {
    /// As [`Solver::solve`] has it.
    Solved(Solution<'s>),
    /// Proved: there is no solution.
    NoSolution,
    /// The call starts over: forget the sizes, and solve as from the first solve,
    /// leaving [`Call::reach`] to say what the soft constraints still use.
    Restart,
}

/// What the solves of one group of parts share: those of one `randomize()` call that
/// are solved together. They are solves of one [`Solver`].
#[derive(Debug, Default)]
pub struct Call {
    /// What later solves have to require, by constraint.
    carried: BTreeMap<Id, Carried>,
    /// Set once something carried has been given up.
    dropped: bool,
    softs: Softs,
    /// The caller's random words so far, the position of the next solve among them,
    /// and that at which the present pass over the solves began.
    words: Vec<u64>,
    at: usize,
    from: usize,
}

/// The soft constraints of the size solves.
#[derive(Debug, Default)]
struct Softs {
    /// All that a size solve has had, the strongest first.
    seen: BTreeMap<Reverse<Vec<u32>>, Id>,
    /// Those that a size solve of the present pass has kept.
    kept: BTreeSet<Id>,
    /// Those that the solves leave out, each with why.
    gone: BTreeMap<Id, SoftOutcome>,
    probe: Option<Probe>,
    probed: bool,
    restarts: u32,
}

/// Which of the soft constraints hold at some size.
#[derive(Debug)]
struct Probe {
    /// The ones to try, the strongest first.
    order: Vec<Id>,
    /// The one at hand. Those before it hold at some size, or are gone.
    at: usize,
    /// The sizes of each try of it that has failed, which the next leaves out.
    tried: Vec<Vec<u64>>,
    /// The size solves of this try so far, and the sizes of the first.
    solves: u32,
    sizes: Vec<u64>,
    /// Set if a try has chosen sizes in more than one solve, so that leaving out
    /// those of the first proves nothing.
    several: bool,
    /// What was gone before.
    gone: BTreeMap<Id, SoftOutcome>,
    random: SplitMix64,
}

/// The caller's random words, kept so that a pass over the solves can be made again.
struct Words<'a, R> {
    words: &'a mut Vec<u64>,
    at: &'a mut usize,
    source: &'a mut R,
}

impl<R: RandomSource> RandomSource for Words<'_, R> {
    fn next_u64(&mut self) -> u64 {
        if *self.at == self.words.len() {
            self.words.push(self.source.next_u64());
        }
        *self.at += 1;
        self.words[*self.at - 1]
    }
}

impl Call {
    /// A call that has not solved anything.
    pub fn new() -> Call {
        Call::default()
    }

    /// The soft constraints that the next solve leaves out: those gone, and while
    /// probing those not yet tried.
    fn left_out(&self) -> impl Iterator<Item = (Id, SoftOutcome)> {
        let probe = self.softs.probe.as_ref();
        let later = probe.map_or(&[][..], |probe| &probe.order[probe.at + 1..]);
        let gone = self.softs.gone.iter().map(|(&id, &why)| (id, why));
        gone.chain(later.iter().map(|&id| (id, SoftOutcome::Undecided)))
    }

    /// [`Solver::reach`] of the model of the part with this `key`, without the soft
    /// constraints that the call leaves out.
    #[allow(clippy::too_many_arguments)]
    pub fn reach(
        &self,
        solver: &mut Solver,
        model: ModelId,
        key: u64,
        values: &[Value],
        enabled: &[bool],
        absorb: bool,
        visit: impl FnMut(usize, usize),
    ) {
        let out = self.left_out().filter(|&((part, _), _)| part == key);
        let out: Vec<usize> = out.map(|((_, constraint), _)| constraint).collect();
        solver.reach_without(model, &out, values, enabled, absorb, visit);
    }

    /// [`Solver::solve`] for one solve of the call. A solve whose parts have
    /// [sizes](CallPart::sizes) leaves out what the sizes are not chosen by; the
    /// caller then gives their values as known ones in the next.
    ///
    /// The result is approximate also where something carried, or a soft constraint,
    /// has been given up without proof.
    ///
    /// Panics as [`Solver::solve`] does, and if two of the parts have one
    /// [key](CallPart::key).
    pub fn solve<'s>(
        &mut self,
        solver: &'s mut Solver,
        parts: &[CallPart<'_>],
        random: &mut impl RandomSource,
    ) -> Result<Step<'s>, SolveError> {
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
            let out = self.left_out().filter(|&((key, _), _)| key == part.key);
            choices
                .gone
                .extend(out.map(|((_, c), why)| (ConstraintId(constraints + c), why)));
            choices
                .sizes
                .extend(part.sizes.iter().map(|&variable| values + variable));
            constraints += model.constraint_count();
            values += part.part.values.len();
        }
        let sized = !choices.sizes.is_empty();
        let plain: Vec<Part> = parts.iter().map(|part| part.part).collect();
        let run = match &mut self.softs.probe {
            Some(probe) => {
                if probe.solves == 0 {
                    choices.forbidden = probe.tried.clone();
                }
                solver.run(&plain, &mut probe.random, &mut choices)
            }
            None => {
                let mut words = Words {
                    words: &mut self.words,
                    at: &mut self.at,
                    source: random,
                };
                solver.run(&plain, &mut words, &mut choices)
            }
        };
        let key = |solver: &Solver, constraint| {
            let at = solver.part_of(constraint);
            (parts[at.part].key, at.constraint.index())
        };
        // Each soft constraint of the solve with its priority.
        let found = matches!(run, Ok(Some(_)));
        let softs: Vec<(Id, Vec<u32>, SoftOutcome)> = (solver.soft_results().iter())
            .filter(|_| found)
            .map(|result| {
                let part = &parts[result.constraint.part];
                let model = solver.model(part.part.model);
                let soft = model.soft(result.constraint.constraint);
                let priority = &soft.expect("a soft constraint").priority;
                let priority = [part.part.priority, priority].concat();
                let id = (part.key, result.constraint.constraint.index());
                (id, priority, result.outcome)
            })
            .collect();
        // An error at the sizes that a soft constraint has given counts as no
        // solution there, while probing can still find it to hold at none.
        let may_probe =
            self.softs.probe.is_some() || !self.softs.probed && !self.softs.kept.is_empty();
        let run = match run {
            Err(SolveError::InvalidConstraint { .. }) if may_probe => None,
            other => other?,
        };
        let sizes = match found && sized {
            true => solver.values_of(
                parts
                    .iter()
                    .map(|part| (part.sizes, part.part.values.len())),
            ),
            false => Vec::new(),
        };
        if self.judge(sized, run.is_some(), &softs, sizes) {
            self.carried.clear();
            self.dropped = false;
            self.softs.kept.clear();
            self.softs.restarts += 1;
            return Ok(Step::Restart);
        }
        let Some(approximate) = run else {
            return Ok(Step::NoSolution);
        };
        for constraint in choices.dropped {
            self.carried.remove(&key(solver, constraint));
            self.dropped = true;
        }
        for (constraint, carried) in choices.chosen {
            self.carried.insert(key(solver, constraint), carried);
        }
        let undecided = self.softs.gone.values();
        let undecided = { undecided }.any(|&why| why == SoftOutcome::Undecided);
        let approximate = approximate || self.dropped || undecided;
        Ok(Step::Solved(solver.solution(approximate)))
    }

    /// Takes what a solve means for the soft constraints of the size solves, and
    /// returns whether the call has to start over. `found` is whether the solve has a
    /// solution, `softs` what became of each soft constraint in it, and `sizes` what
    /// a size solve has chosen.
    ///
    /// A size solve that discards a soft constraint starts over without it. Where the
    /// last solve cannot keep what a size solve has kept, the call probes: from the
    /// strongest down, each is tried with those before it that hold at some size,
    /// until a try keeps all of these, or there is proof that no size does, or
    /// [`TRIES`] sizes have not. Then the call runs once more without those given up,
    /// or, with none newly given up, as it did before (18.5.7.1).
    fn judge(
        &mut self,
        sized: bool,
        found: bool,
        softs: &[(Id, Vec<u32>, SoftOutcome)],
        sizes: Vec<u64>,
    ) -> bool {
        let state = &mut self.softs;
        if state.restarts >= MAX_RESTARTS {
            return false;
        }
        let outcome = |id: Id| {
            let found = softs.iter().find(|(other, _, _)| *other == id);
            found.map(|&(_, _, outcome)| outcome)
        };
        let lost = |id: Id| outcome(id).is_some_and(|outcome| outcome != SoftOutcome::Kept);
        let Some(probe) = &mut state.probe else {
            if sized {
                let before = state.gone.len();
                for (id, priority, outcome) in softs {
                    state.seen.insert(Reverse(priority.clone()), *id);
                    match outcome {
                        SoftOutcome::Kept => _ = state.kept.insert(*id),
                        &why => _ = state.gone.insert(*id, why),
                    }
                }
                let discards = state.gone.len() > before;
                if discards {
                    self.from = self.at;
                }
                return discards;
            }
            if state.probed || state.kept.is_empty() {
                return false;
            }
            if found && !state.kept.iter().any(|&id| lost(id)) {
                return false;
            }
            state.probed = true;
            // A soft constraint that a stronger one has had discarded can hold once
            // that one is gone.
            let gone = state.gone.clone();
            state
                .gone
                .retain(|_, why| matches!(why, SoftOutcome::Missing | SoftOutcome::Disabled));
            state.probe = Some(Probe {
                order: { state.seen.values() }
                    .filter(|&id| !state.gone.contains_key(id))
                    .copied()
                    .collect(),
                at: 0,
                tried: Vec::new(),
                solves: 0,
                sizes: Vec::new(),
                several: false,
                gone,
                random: SplitMix64(SEED),
            });
            return true;
        };
        let one = probe.order[probe.at];
        if sized {
            probe.solves += 1;
            probe.several |= probe.solves > 1;
            if probe.solves == 1 {
                probe.sizes = sizes;
            }
        }
        let mut held = probe.order[..=probe.at].iter();
        let failed = !found || held.any(|&id| !state.gone.contains_key(&id) && lost(id));
        if !failed && sized {
            return false;
        }
        if failed {
            if sized && probe.solves == 1 && !probe.several {
                // No size that is left has a solution with them.
                let why = outcome(one).filter(|&why| why != SoftOutcome::Kept);
                state.gone.insert(one, why.unwrap_or(SoftOutcome::Conflict));
            } else {
                probe.tried.push(probe.sizes.clone());
                probe.solves = 0;
                if probe.tried.len() < TRIES && state.restarts + 2 < MAX_RESTARTS {
                    return true;
                }
                state.gone.insert(one, SoftOutcome::Undecided);
            }
        }
        probe.at += 1;
        probe.tried.clear();
        probe.solves = 0;
        probe.several = false;
        if probe.at == probe.order.len() {
            match state.gone == probe.gone {
                true => self.at = self.from,
                false => self.from = self.at,
            }
            state.probe = None;
        }
        true
    }
}

#[cfg(test)]
mod tests;
