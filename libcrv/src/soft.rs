// SPDX-License-Identifier: MIT

//! Soft constraints (18.5.13): which of them a call keeps.
//!
//! From the strongest down, each is kept if it has a solution together with the hard
//! constraints and those kept before it (18.5.13.1, docs/lrm/999.md). A component is first drawn with
//! all of them, which usually works. Otherwise those that narrowing the hard
//! constraints refutes are discarded, and the rest are tried together once more.
//! Where that fails too they are added in runs, halved where a run has no solution,
//! which keeps the same ones as adding them one by one.
//! Weights have no part in it: a `dist` requires only that its expression matches an
//! item.
//!
//! A constraint is kept only with a solution in hand, and discarded as contradicted
//! only with a proof. Where neither comes within the limits, it is discarded too, and
//! the call is approximate (docs/lrm/1000.md). The tries use a generator of their own from a fixed seed
//! and each component has its own limits for them. The draw of all of them together
//! uses the generator of the call and the work limits that the call's components
//! share. It can find a solution where the limit would stop the tries, so near the
//! limit what is kept can differ from call to call and with the other components.
//!
//! In a component past the [limit of the call](crate::budget::CALL_LIMIT), the tries
//! and that draw have no search: a constraint that needs more than narrowing and a
//! few random tries is discarded as undecided. Those that need no more are still
//! decided one after another in the order of their strength.

use smallvec::SmallVec;

use crate::budget::SPLIT_LIMIT;
use crate::model::{ConstraintId, Expr, Model};
use crate::plan::number;
use crate::prepare::{Component, Ready};
use crate::random::{Choose, RandomSource, SplitMix64, Uniform};
use crate::request::Request;
use crate::settle::{self, Open};
use crate::steps::{Choices, Drawing, Stop};

#[cfg(test)]
mod tests;

/// What became of a soft constraint in a call.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SoftOutcome {
    /// It is required: it holds wherever its guard is true and no `disable soft`
    /// applies.
    Kept,
    /// Discarded: it contradicts the constraints and the stronger soft ones.
    Conflict,
    /// Discarded: there is no value for something it reads, as a missing element.
    Missing,
    /// Discarded by a `disable soft`.
    Disabled,
    /// Discarded without proof: no solution with it was found within the limits, which
    /// past the limit of the call allow no search.
    Undecided,
}

/// The seed of the tries that choose what to keep.
const SEED: u64 = 0x5eed_50f7;

/// The soft constraints to keep, each with its expression, the others with why not,
/// and a solution of the component in which the kept ones hold, if the choice took
/// drawing one.
struct Selection {
    kept: Vec<(ConstraintId, Expr)>,
    dropped: Vec<(ConstraintId, SoftOutcome)>,
    /// The values of the random variables of the component.
    witness: Option<SmallVec<[u64; 8]>>,
}

/// Puts soft constraints of `model` in the order of their strength, the strongest
/// first (18.5.13.1). Panics if two have the same priority, which leaves their order
/// open.
pub(crate) fn sort_by_strength<T>(model: &Model, softs: &mut [T], id: impl Fn(&T) -> ConstraintId) {
    let priority = |id: ConstraintId| &model.soft(id).expect("a soft constraint").priority;
    softs.sort_unstable_by(|a, b| priority(id(b)).cmp(priority(id(a))));
    for pair in softs.windows(2) {
        let strength = priority(id(&pair[0]));
        assert!(
            strength != priority(id(&pair[1])),
            "two soft constraints have the priority {strength:?}"
        );
    }
}

/// Draws a component with soft constraints.
pub(crate) fn draw<C: Choose>(
    drawing: &mut Drawing<'_, C>,
    component: &Component,
    request: Request,
    open: &Open,
) -> Result<(), Stop> {
    let model = drawing.model;
    let mut order = open.softs.clone();
    sort_by_strength(model, &mut order, |&(id, _)| id);
    drawing.choices.outcomes.extend_from_slice(&open.outcomes);
    if together(drawing, component, request, open, &order) {
        return Ok(());
    }
    // A default that the hard constraints override needs no try to be discarded.
    let (refuted, work) = component.refuted(model, &drawing.scratch.states, &order);
    drawing.work.spend(work);
    let mut refuted = refuted.ok_or(Stop::NoSolution)?;
    if !refuted.is_empty() {
        let conflicts = refuted.iter().map(|&id| (id, SoftOutcome::Conflict));
        drawing.choices.outcomes.extend(conflicts);
        refuted.sort_unstable_by_key(|id| id.index());
        let found = |id: ConstraintId| refuted.binary_search_by_key(&id.index(), |r| r.index());
        order.retain(|&(id, _)| found(id).is_err());
        if together(drawing, component, request, open, &order) {
            return Ok(());
        }
    }
    let selection = select(drawing, component, request, open, &order);
    let kept: Vec<ConstraintId> = selection.kept.iter().map(|&(id, _)| id).collect();
    let outcomes = &mut drawing.choices.outcomes;
    outcomes.extend(kept.iter().map(|&id| (id, SoftOutcome::Kept)));
    outcomes.extend_from_slice(&selection.dropped);
    for &(id, outcome) in &selection.dropped {
        if outcome == SoftOutcome::Undecided {
            if drawing.cut {
                drawing.lost = true;
                drawing.choices.cut_softs.push(id);
            }
            let approximate = drawing.approximate.get_or_insert_default();
            approximate.constraints.push(id);
        }
    }
    let preferring = !kept.is_empty();
    let before = drawing.mark();
    // The witness stands where this draw fails. With something carried it can fail
    // for that, which the witness does not have: it is given up first.
    let witness = (selection.witness)
        .filter(|_| preferring && !drawing.choices.carried.any_in(model, component));
    let draw = |drawing: &mut Drawing<'_, C>| {
        let ready = prepare(
            drawing,
            component,
            request,
            open,
            &selection.kept,
            true,
            true,
        );
        match ready {
            Some(ready) => drawing.draw_soft(component, request, &ready, preferring),
            None => Err(Stop::NoSolution),
        }
    };
    let drawn = match witness {
        Some(_) => drawing.optional(draw),
        None => draw(drawing),
    };
    match (drawn, witness) {
        // The solution that showed that they can be kept, roughly as likely as any,
        // without regard to the weights of distributions.
        (Err(Stop::NoSolution | Stop::Undecided), Some(witness)) => {
            drawing.back(before);
            drawing.lost |= drawing.cut;
            let variables = component.variables(model, request);
            for (variable, value) in variables.zip(witness) {
                drawing.solution[number(model, variable)] = value;
            }
            let approximate = drawing.approximate.get_or_insert_default();
            approximate.constraints.extend_from_slice(&kept);
            let soft = kept.iter().filter(|&&id| model.dist(id).is_some());
            approximate.weights.extend(open.dists.iter().chain(soft));
            Ok(())
        }
        (drawn, _) => drawn,
    }
}

/// Draws the component with all of `softs`, and keeps them if that works.
fn together<C: Choose>(
    drawing: &mut Drawing<'_, C>,
    component: &Component,
    request: Request,
    open: &Open,
    softs: &[(ConstraintId, Expr)],
) -> bool {
    let before = drawing.mark();
    let drawn = drawing.optional(|drawing| {
        prepare(drawing, component, request, open, softs, true, true)
            .is_some_and(|ready| drawing.draw_soft(component, request, &ready, true).is_ok())
    });
    if drawn {
        let kept = softs.iter().map(|&(id, _)| (id, SoftOutcome::Kept));
        drawing.choices.outcomes.extend(kept);
    } else {
        drawing.back(before);
    }
    drawn
}

/// The component narrowed to the hard constraints and `softs`, with the
/// distributions weighing if `weigh`, and requiring what the call carries if
/// `carried`: a try to select leaves that out, so that no soft constraint is given up
/// for a value that only an earlier solve has chosen. `None`: there is no solution.
fn prepare<C: Choose>(
    drawing: &mut Drawing<'_, C>,
    component: &Component,
    request: Request,
    open: &Open,
    softs: &[(ConstraintId, Expr)],
    weigh: bool,
    carried: bool,
) -> Option<Box<Ready>> {
    let model = drawing.model;
    let mut dists = Vec::new();
    if weigh {
        dists.extend_from_slice(&open.dists);
        let states = &drawing.scratch.states;
        dists.extend(softs.iter().map(|&(id, _)| id).filter(|&id| {
            model
                .dist(id)
                .is_some_and(|dist| settle::weighs(dist, states))
        }));
        dists.sort_unstable_by_key(|id| id.index());
    }
    let component = component.without_soft(model, softs);
    let none = Choices::default();
    let choices: &Choices = if carried { drawing.choices } else { &none };
    // A try to select draws without orderings, which decide nothing about what can
    // be kept.
    let heights: &[u32] = if carried { drawing.heights } else { &[] };
    let split = if drawing.may_split() { SPLIT_LIMIT } else { 0 };
    let mut ready = Ready::narrow(
        model,
        request,
        &component,
        &dists,
        heights,
        choices,
        drawing.scratch,
        true,
        split,
    )?;
    ready.component = Some(Box::new(component));
    Some(ready)
}

/// Which of `order`, the soft constraints of the component from the strongest down,
/// to keep, knowing that they do not all hold.
fn select<C: Choose>(
    drawing: &mut Drawing<'_, C>,
    component: &Component,
    request: Request,
    open: &Open,
    order: &[(ConstraintId, Expr)],
) -> Selection {
    let model = drawing.model;
    let mut selection = Selection {
        kept: Vec::new(),
        dropped: Vec::new(),
        witness: None,
    };
    let mut random = SplitMix64(SEED);
    let numbers: Vec<usize> = (component.variables(model, request))
        .map(|variable| number(model, variable))
        .collect();
    // What the tries write, and after one that succeeds the witness. Both have the
    // state values of the call.
    let mut tried = std::mem::take(&mut drawing.scratch.tried);
    let mut known = std::mem::take(&mut drawing.scratch.known);
    let mut set = Vec::new();
    let mut at = 0;
    let mut run = order.len().div_ceil(2);
    while at < order.len() {
        run = run.clamp(1, order.len() - at);
        let next = &order[at..at + run];
        let holds =
            selection.witness.is_some() && satisfies(drawing, component, request, &known, next);
        if !holds {
            set.clone_from(&selection.kept);
            set.extend_from_slice(next);
            let ready =
                drawing.optional(|d| prepare(d, component, request, open, &set, false, false));
            let drawn = match ready {
                None => Err(SoftOutcome::Conflict),
                Some(ready) => {
                    let mut choices = Choices::default();
                    let mut trial = drawing.trial(
                        Uniform::new(&mut random as &mut dyn RandomSource),
                        &mut tried,
                        &mut choices,
                    );
                    let drawn =
                        trial.optional(|trial| trial.draw_soft(component, request, &ready, true));
                    let trials = trial.into_trials();
                    drawing.trials = trials;
                    drawn.map_err(|stop| match stop {
                        Stop::NoSolution => SoftOutcome::Conflict,
                        Stop::Undecided => SoftOutcome::Undecided,
                    })
                }
            };
            if let Err(outcome) = drawn {
                if run == 1 {
                    selection.dropped.push((next[0].0, outcome));
                    at += 1;
                } else {
                    run /= 2;
                }
                continue;
            }
            for &number in &numbers {
                known[number] = tried[number];
            }
            selection.witness = Some(numbers.iter().map(|&number| known[number]).collect());
        }
        selection.kept.extend_from_slice(next);
        at += run;
        run *= 2;
    }
    drawing.scratch.tried = tried;
    drawing.scratch.known = known;
    selection
}

/// Whether `softs` hold for the values of `solution`.
fn satisfies<C: Choose>(
    drawing: &mut Drawing<'_, C>,
    component: &Component,
    request: Request,
    solution: &[u64],
    softs: &[(ConstraintId, Expr)],
) -> bool {
    let holds = component.holding(drawing.model, request, drawing.scratch, solution);
    softs.iter().all(|&(_, expr)| holds(expr))
}
