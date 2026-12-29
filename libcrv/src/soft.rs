// SPDX-License-Identifier: MIT

//! Which soft constraints of a component a call keeps (18.5.13).
//!
//! Each, from the highest priority down, is kept if it has a solution together with
//! the hard constraints and those kept before it (18.5.13.1). The choice takes none
//! of the caller's random words, so it depends only on the values that the call
//! knows and the blocks it enables. Weights have no part in it: a `dist` requires
//! only that its expression matches an item.
//!
//! A test prepares the component with a set of the soft constraints and draws it
//! once, with words of its own, as the call would. A draw is a solution, and what
//! proves there is none is what proves it for a call without soft constraints. Where
//! neither comes within the work of a call, the call ends at its limit: no constraint
//! is left out without proof.
//!
//! A test is costly beside one narrowing, so where the soft constraints do not all
//! hold, they are first taken one after another by narrowing alone. What it rules
//! out has no solution with those taken before it. If the rest hold together, which
//! one test says, they are the ones to keep.

#[cfg(test)]
mod tests;

use crate::budget::{Budget, DRAW_LIMIT};
use crate::model::{ConstraintId, Expr, Kind, Model};
use crate::narrow::Narrowed;
use crate::prepare::{Component, Prepared, Ready, Scratch};
use crate::random::{SplitMix64, Uniform};
use crate::request::{Request, Value};
use crate::rules::Domain;
use crate::settle::{Open, Unsettled, evaluate_states};
use crate::steps::{Drawing, Drawn};
use crate::width::Width;

/// What the `disable soft`s in enabled blocks come to in a call (18.5.13.2).
#[derive(Default)]
pub(crate) struct Disabled {
    /// For each constraint, whether the call leaves it out: a soft one that a
    /// `disable soft` covers, with no condition or one that is true on state values,
    /// and each `disable soft` without a condition, which requires nothing. Empty for
    /// a model without any.
    pub(crate) out: Vec<bool>,
    /// The model in which the soft constraints that a random condition covers hold
    /// where it is 1, if there are any.
    pub(crate) relaxed: Option<Box<Model>>,
    /// The soft constraints that `relaxed` has so, each with a condition: a solution
    /// in which that is 1 leaves the constraint out.
    pub(crate) lifted: Vec<(ConstraintId, Expr)>,
}

impl Disabled {
    /// A soft constraint that is left out is not looked at, so an error in it does
    /// not fail the call. Which variables are random in the call does not matter for
    /// what a `disable soft` covers.
    pub(crate) fn new(model: &Model, request: Request, states: &mut Vec<Value>) -> Disabled {
        let enabled = |id: ConstraintId| request.enabled[model.block(id).index()];
        let mut out = Vec::new();
        let mut lifted = Vec::new();
        let mut evaluated = false;
        for (id, _) in model.constraints() {
            let Kind::DisableSoft {
                guard, ref covers, ..
            } = *model.kind(id)
            else {
                continue;
            };
            if !enabled(id) {
                continue;
            }
            out.resize(model.constraints().count(), false);
            let Some(guard) = guard else {
                out[id.index()] = true;
                covers
                    .iter()
                    .for_each(|covered| out[covered.index()] = true);
                continue;
            };
            if !std::mem::replace(&mut evaluated, true) {
                states.resize(model.nodes().len().max(states.len()), Value::Random);
                let all = (0..model.nodes().len()).map(|at| model.expression(at));
                evaluate_states(model, request.values, all, states);
            }
            match states[guard.index()] {
                Value::Known(1) => covers
                    .iter()
                    .for_each(|covered| out[covered.index()] = true),
                Value::Random => {
                    lifted.extend(covers.iter().map(|&covered| (covered, guard)));
                }
                // An error is one of the `disable soft`, which requires that the
                // condition can be evaluated.
                Value::Known(_) | Value::Error => {}
            }
        }
        lifted.retain(|&(id, _)| enabled(id) && !out[id.index()]);
        let relaxed = (!lifted.is_empty()).then(|| Box::new(model.relaxed(&lifted)));
        Disabled {
            out,
            relaxed,
            lifted,
        }
    }
}

/// What a component with soft constraints comes to: as prepared with those of them
/// that are kept.
pub(crate) fn prepare(
    model: &Model,
    request: Request,
    component: &Component,
    open: Open,
    scratch: &mut Scratch,
) -> Prepared {
    let mut candidates = open.soft.clone();
    candidates.reverse();
    let mut selection = Selection {
        model,
        request,
        component,
        scratch,
        open,
        kept: Vec::new(),
        ready: None,
        solution: Vec::new(),
    };
    // Where all of them hold together, one test does, and what it prepared is what
    // the call draws.
    let all = selection.test(&candidates);
    match all {
        Test::Holds(ready) => return selection.finish(ready, &candidates),
        // An error of the call. No set of the soft constraints has one that all of
        // them together do not have.
        Test::Refused(error) => return Prepared::Failed(error),
        _ => {}
    }
    if let Some(passed) = selection.not_ruled_out(&candidates)
        && passed.len() < candidates.len()
        && let Test::Holds(ready) = selection.test(&passed)
    {
        return selection.finish(ready, &passed);
    }
    match selection.test(&[]) {
        Test::Holds(ready) => selection.ready = Some(ready),
        Test::Fails => return Prepared::Unsatisfiable,
        Test::Refused(error) => return Prepared::Failed(error),
        Test::Undecided => return Prepared::OutOfWork,
    }
    match selection.halve(&candidates, all) {
        Some(()) => {
            let ready = selection.ready.take();
            let ready = ready.expect("set with the hard ones alone");
            selection.finish(ready, &selection.kept)
        }
        None => Prepared::OutOfWork,
    }
}

/// Whether the hard constraints and a set of soft ones have a solution.
enum Test {
    /// A draw found one.
    Holds(Box<Ready>),
    /// Proved: there is none.
    Fails,
    /// The call cannot be drawn with that set.
    Refused(Unsettled),
    Undecided,
}

struct Selection<'a> {
    model: &'a Model,
    request: Request<'a>,
    component: &'a Component,
    scratch: &'a mut Scratch,
    /// The component as settling left it, with all of its soft constraints.
    open: Open,
    /// The soft constraints taken so far.
    kept: Vec<(ConstraintId, Expr)>,
    /// The component prepared with those.
    ready: Option<Box<Ready>>,
    /// What the draw of a test writes.
    solution: Vec<u64>,
}

impl Selection<'_> {
    /// The component as `ready` has it, prepared with the soft constraints `taken`,
    /// and with what the call leaves out of it: what settling did and the others.
    fn finish(&self, mut ready: Box<Ready>, taken: &[(ConstraintId, Expr)]) -> Prepared {
        let mut taken: Vec<usize> = taken.iter().map(|&(id, _)| id.index()).collect();
        taken.sort_unstable();
        let soft = self.open.soft.iter().map(|&(id, _)| id);
        let others = soft.filter(|id| taken.binary_search(&id.index()).is_err());
        ready.left_out.clone_from(&self.open.left_out);
        ready.left_out.extend(others);
        Prepared::Ready(ready)
    }

    /// The `candidates`, in descending priority, that narrowing does not rule out
    /// when it takes them one after another. `None`: it rules out the hard
    /// constraints alone.
    fn not_ruled_out(
        &mut self,
        candidates: &[(ConstraintId, Expr)],
    ) -> Option<Vec<(ConstraintId, Expr)>> {
        let soft: Vec<Expr> = candidates.iter().map(|&(_, expr)| expr).collect();
        let mut work = Budget::new(DRAW_LIMIT);
        let mut taken = Narrowed::within(
            self.model,
            &self.scratch.states,
            &self.open.constraints,
            &soft,
            &self.component.within,
            &mut work,
        )?;
        let holds = Domain::only(Width::BOOLEAN, Some(1));
        let mut passed = Vec::new();
        for &(id, expr) in candidates {
            let mut with = taken.clone();
            let mut work = Budget::new(DRAW_LIMIT);
            if with.require(self.model, expr, &holds, &mut work).is_some() {
                taken = with;
                passed.push((id, expr));
            }
        }
        Some(passed)
    }

    /// Takes of `candidates`, in descending priority, each that holds with what is
    /// taken before it. Those that hold together take one test. `None`: whether one
    /// holds is not decided.
    fn add(&mut self, candidates: &[(ConstraintId, Expr)]) -> Option<()> {
        match self.test(candidates) {
            Test::Holds(ready) => {
                self.kept.extend_from_slice(candidates);
                self.ready = Some(ready);
                Some(())
            }
            other => self.halve(candidates, other),
        }
    }

    /// [`add`](Self::add) for `candidates` that a test has not found to hold
    /// together.
    fn halve(&mut self, candidates: &[(ConstraintId, Expr)], together: Test) -> Option<()> {
        if candidates.len() > 1 {
            let (higher, lower) = candidates.split_at(candidates.len() / 2);
            self.add(higher)?;
            self.add(lower)
        } else {
            matches!(together, Test::Fails).then_some(())
        }
    }

    /// Whether what is taken and the `further` soft constraints have a solution.
    fn test(&mut self, further: &[(ConstraintId, Expr)]) -> Test {
        let taken = || self.kept.iter().chain(further);
        let mut constraints = self.open.constraints.clone();
        constraints.extend(taken().map(|&(_, expr)| expr));
        let left_out = |id| {
            let soft = |&&(other, _): &&(ConstraintId, Expr)| other == id;
            self.open.soft.iter().any(|each| soft(&each)) && !taken().any(|each| soft(&each))
        };
        let dists = self.open.dists.iter().copied();
        let open = Open {
            constraints,
            soft: Vec::new(),
            left_out: Vec::new(),
            dists: dists.filter(|&id| !left_out(id)).collect(),
        };
        let prepared = Ready::narrow(self.model, self.request, self.component, open, self.scratch);
        let ready = match prepared {
            Prepared::Ready(ready) => ready,
            Prepared::Failed(error) => return Test::Refused(error),
            _ => return Test::Fails,
        };
        self.request.write_known(&mut self.solution);
        let mut words = SplitMix64(0);
        let mut drawing = Drawing {
            model: self.model,
            choose: Uniform::new(&mut words),
            work: Budget::new(DRAW_LIMIT),
            scratch: self.scratch,
            solution: &mut self.solution,
            guarded: Default::default(),
        };
        drawing.work.spend(ready.work);
        match drawing.component(&ready) {
            Drawn::Done => Test::Holds(ready),
            Drawn::NoSolution => Test::Fails,
            Drawn::OutOfWork => Test::Undecided,
        }
    }
}
