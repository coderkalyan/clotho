// SPDX-License-Identifier: MIT

//! Drawing the values of the groups of a component (18.5.9).

use crate::budget::Budget;
use crate::fallback::{FLOOR, Fallback, Sets, Shared, Stuck};
use crate::model::{ConstraintId, Model};
use crate::plan::Plan;
use crate::plan::split::Split;
use crate::prepare::{Component, GroupPlan, Ready};
use crate::random::Choose;
use crate::request::Request;

/// Why drawing ends without values.
pub(crate) enum Failed {
    /// Proved: there is no solution.
    NoSolution,
    /// Neither a solution nor that there is none was found. The constraints are
    /// those of the group where the work ran out.
    LimitReached(Vec<ConstraintId>),
}

/// What drawing the groups of a call works on.
pub(crate) struct Drawing<'a, C> {
    pub(crate) model: &'a Model,
    pub(crate) choose: C,
    pub(crate) work: Budget,
    pub(crate) buffer: &'a mut [Option<u64>],
    /// One value per variable of the model, which drawing writes.
    pub(crate) solution: &'a mut [u64],
    /// Set to a list once a group is drawn by the fallback: the constraints of such
    /// groups.
    pub(crate) approximate: Option<Vec<ConstraintId>>,
    /// Made when the first group of the call runs out of work: what the groups from
    /// that one on share.
    pub(crate) shared: Option<Box<Shared>>,
    /// The groups of the call that can miss and are still to be drawn.
    pub(crate) waiting: u64,
}

impl<C: Choose> Drawing<'_, C> {
    /// Writes into the solution values for the variables of a prepared component,
    /// with the component's budget as `work`.
    ///
    /// A group whose tries run out of work is drawn by the [fallback](Stuck). From
    /// then on the groups of the call take the work of their tries from what they
    /// [share](Shared).
    pub(crate) fn component(
        &mut self,
        component: &Component,
        request: Request,
        open: &Ready,
    ) -> Result<(), Failed> {
        for &(number, value) in &open.decided {
            self.solution[number] = value;
        }
        // Made for the first group that needs them.
        let mut sets = None;
        // The solutions are the combinations of one solution of each group, so
        // drawing each group on its own keeps the distribution.
        for (number, (plan, &size)) in open.groups.iter().zip(&open.sizes).enumerate() {
            let shares = self.waiting;
            self.waiting -= u64::from(size > 0);
            let shared = self.shared.is_some();
            if let Some(shared) = &self.shared {
                self.work = shared.budgets.exact.part(shares, FLOOR * size);
            }
            let drawn = match plan {
                GroupPlan::Plain(plan) => self.planned(plan),
                GroupPlan::Split(split) => self.split_draw(split),
            };
            if let Some(all) = self.shared.as_mut().filter(|_| shared) {
                all.budgets.exact.spend(self.work.used());
            }
            if drawn {
                continue;
            }
            let model = self.model;
            let shared = self
                .shared
                .get_or_insert_with(|| Box::new(Shared::new(model)));
            let sets = sets.get_or_insert_with(|| {
                let states = &mut shared.scratch.states;
                let state = component.narrow_again(model, request, states);
                Sets::new(model, state, component, &mut shared.scratch)
            });
            let mut stuck = Stuck::new(model, sets, number, &mut shared.scratch);
            let outcome = stuck.draw(
                plan,
                (shares, size),
                &mut shared.budgets,
                self.buffer,
                &mut self.choose,
                self.solution,
            );
            match outcome {
                Fallback::Exact => {}
                Fallback::Solved(constraints) => {
                    self.approximate.get_or_insert_default().extend(constraints);
                }
                Fallback::NoSolution => return Err(Failed::NoSolution),
                Fallback::LimitReached(constraints) => {
                    return Err(Failed::LimitReached(constraints));
                }
            }
        }
        Ok(())
    }

    /// The draw of one group in one step, with its plan. `false`: the work ran out.
    fn planned(&mut self, plan: &Plan) -> bool {
        loop {
            let found = plan.attempt(self.model, self.buffer, &mut self.choose);
            self.work.spend(plan.cost());
            if found.is_ok() {
                break;
            }
            // Only after a miss, so a try that cannot miss is always made.
            if self.work.is_spent() {
                return false;
            }
        }
        plan.write(self.model, self.buffer, self.solution);
        true
    }

    /// The draw of one group with its split.
    fn split_draw(&mut self, split: &Split) -> bool {
        loop {
            let found = split.attempt(
                self.model,
                self.buffer,
                &mut self.choose,
                self.solution,
                &mut self.work,
            );
            if found.is_ok() {
                return true;
            }
            if self.work.is_spent() {
                return false;
            }
        }
    }
}
