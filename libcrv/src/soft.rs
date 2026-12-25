// SPDX-License-Identifier: MIT

//! Soft constraints (18.5.13): which of them a call keeps.
//!
//! The kept ones are found from the highest priority down, each kept if the hard
//! constraints, the ones kept before and it have a solution; the priority of a soft
//! constraint is its place among all constraints, later ones above earlier ones. The
//! choice uses no random bits of the caller, so it depends only on the values that the
//! call knows and the blocks it enables.
//!
//! Whether there is a solution is decided with proof: narrowing empties a set, a try
//! of a [`Plan`] with random words of a fixed seed finds one, or the search for a
//! completion answers. A constraint for which none of these says anything within its
//! work is dropped, and the call says that its values are approximate.

use crate::dist::variables_below;
use crate::draw::Plan;
use crate::model::{ConstraintId, Disable, Expr, Model};
use crate::narrow::{Narrowed, Work};
use crate::random::Uniform;
use crate::request::{Request, Value};
use crate::settle::values;
use crate::steps::completable;

/// The most [`Work`] that one test for a solution spends on searching.
const TEST_LIMIT: u64 = 20_000;

/// The tries of a group before the search for a completion starts.
const TRIES: u32 = 4;

/// A `disable soft` whose condition is an error in the call: its position in
/// [`Model::disables`].
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct InvalidDisable(pub(crate) usize);

/// Calls `visit` with each soft constraint that `disable` mentions a variable of and
/// that has a lower priority.
pub(crate) fn mentioned(model: &Model, disable: &Disable, mut visit: impl FnMut(ConstraintId)) {
    let earlier = model
        .softs()
        .iter()
        .take_while(|soft| soft.constraint.index() < disable.position);
    for soft in earlier {
        // A distribution mentions what its bounds and weights do, too.
        let items = model
            .find_dist(soft.constraint)
            .map_or(&[][..], |dist| &dist.items);
        let parts = items.iter().flat_map(|item| {
            let (low, high) = item.bounds.unzip();
            [Some(item.weight), low, high].into_iter().flatten()
        });
        let exprs: Vec<Expr> = std::iter::once(soft.mentions).chain(parts).collect();
        let variables = variables_below(model, &exprs);
        let found = disable
            .variables
            .iter()
            .any(|&v| variables.binary_search(&(v as usize)).is_ok());
        if found {
            visit(soft.constraint);
        }
    }
}

/// For each constraint, whether one of the `disable soft` items at these positions of
/// [`Model::disables`], without a condition or with one known to hold, discards it.
/// One with a random condition discards nothing: see [`relaxations`].
pub(crate) fn discarded(
    model: &Model,
    disables: &[usize],
    values: &[Value],
) -> Result<Vec<bool>, InvalidDisable> {
    let mut discarded = vec![false; model.constraints().count()];
    for &at in disables {
        let disable = &model.disables()[at];
        match disable.guard.map(|guard| values[guard.index()]) {
            None => {}
            Some(Value::Known(0) | Value::Random) => continue,
            Some(Value::Known(_)) => {}
            Some(Value::Error) => return Err(InvalidDisable(at)),
        }
        mentioned(model, disable, |id| discarded[id.index()] = true);
    }
    Ok(discarded)
}

/// The soft constraints that a `disable soft` with a random condition may discard,
/// each with that condition, for [`Model::relaxed`].
pub(crate) fn relaxations(model: &Model, request: Request) -> Vec<(ConstraintId, Expr)> {
    let guarded =
        |disable: &&Disable| request.enabled[disable.block.index()] && disable.guard.is_some();
    let mut relaxations = Vec::new();
    if !model.disables().iter().any(|disable| guarded(&disable)) {
        return relaxations;
    }
    let values = values(model, request.values);
    for disable in model.disables().iter().filter(guarded) {
        if let Some(guard) = disable.guard
            && values[guard.index()] == Value::Random
        {
            mentioned(model, disable, |id| relaxations.push((id, guard)));
        }
    }
    // What another one discards altogether is not evaluated.
    let enabled: Vec<usize> = (0..model.disables().len())
        .filter(|&at| request.enabled[model.disables()[at].block.index()])
        .collect();
    if let Ok(discarded) = discarded(model, &enabled, &values) {
        relaxations.retain(|(id, _)| !discarded[id.index()]);
    }
    relaxations
}

/// The soft constraints of a call that are kept, and whether one was dropped without
/// a proof that it cannot be kept. `soft` are those that depend on random variables,
/// in ascending priority, and `hard` the other constraints.
pub(crate) fn kept(
    model: &Model,
    values: &[Value],
    within: &[Expr],
    hard: &[Expr],
    soft: &[(ConstraintId, Expr)],
) -> (Vec<(ConstraintId, Expr)>, bool) {
    let mut selection = Selection {
        model,
        values,
        within,
        constraints: hard.to_vec(),
        kept: Vec::new(),
        approximate: false,
        buffer: vec![None; model.nodes().len()],
    };
    let mut candidates = soft.to_vec();
    candidates.reverse();
    let all: Vec<Expr> = candidates.iter().map(|&(_, expr)| expr).collect();
    if selection.test(&all) == Some(true) {
        return (soft.to_vec(), false);
    }
    // Without a solution of the hard constraints there is nothing to choose.
    if selection.test(&[]) != Some(false) {
        selection.add(&candidates);
    }
    (selection.kept, selection.approximate)
}

struct Selection<'a> {
    model: &'a Model,
    values: &'a [Value],
    /// The expressions of the part of the model that the constraints are in.
    within: &'a [Expr],
    /// The hard constraints and the soft ones kept so far.
    constraints: Vec<Expr>,
    kept: Vec<(ConstraintId, Expr)>,
    approximate: bool,
    buffer: Vec<Option<u64>>,
}

impl Selection<'_> {
    /// Takes `candidates`, in descending priority, each if it has a solution with
    /// those taken before. Where all of them have one together, so has each, so they
    /// are only looked at one by one in the halves that fail.
    fn add(&mut self, candidates: &[(ConstraintId, Expr)]) {
        let exprs: Vec<Expr> = candidates.iter().map(|&(_, expr)| expr).collect();
        let found = self.test(&exprs);
        if found == Some(true) {
            self.constraints.extend(exprs);
            self.kept.extend_from_slice(candidates);
        } else if candidates.len() > 1 {
            let (first, second) = candidates.split_at(candidates.len() / 2);
            self.add(first);
            self.add(second);
        } else {
            self.approximate |= found.is_none();
        }
    }

    /// Whether the constraints taken and `further` have a solution; `None` if that is
    /// not decided within the work of a test.
    fn test(&mut self, further: &[Expr]) -> Option<bool> {
        let constraints: Vec<Expr> = self.constraints.iter().chain(further).copied().collect();
        let mut work = Work::new(TEST_LIMIT);
        let model = self.model;
        let Some(narrowed) = Narrowed::within(
            model,
            self.values,
            &constraints,
            &[],
            self.within,
            &mut work,
        ) else {
            return Some(false);
        };
        // A private stream, so that the answer is a property of the problem.
        let mut state = 0u64;
        let mut source = move || {
            state = state.wrapping_add(0x9e37_79b9_7f4a_7c15);
            let mixed = (state ^ (state >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
            let mixed = (mixed ^ (mixed >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
            mixed ^ (mixed >> 31)
        };
        let mut choose = Uniform::new(&mut source);
        let mut answer = Some(true);
        for group in narrowed.groups(model) {
            if group.unsettled.is_empty() {
                continue;
            }
            let Some(plan) = Plan::new(model, &narrowed, &group) else {
                return Some(false);
            };
            if (0..TRIES).any(|_| plan.attempt(model, &mut self.buffer, &mut choose)) {
                continue;
            }
            let stop = work.used().saturating_add(TEST_LIMIT);
            let mut search = Work::default();
            match completable(model, &narrowed, &group.variables, stop, &mut search) {
                Some(true) => {}
                Some(false) => return Some(false),
                None => answer = None,
            }
        }
        answer
    }
}

#[cfg(test)]
mod tests;
