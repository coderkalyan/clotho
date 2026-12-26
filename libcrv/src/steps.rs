// SPDX-License-Identifier: MIT

//! Drawing the values of the groups of a component (18.5.9).

use crate::budget::Budget;
use crate::model::{Expr, Model, Node};
use crate::plan::Plan;
use crate::plan::split::Split;
use crate::prepare::{GroupPlan, Ready};
use crate::random::Choose;

/// How drawing a group ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Drawn {
    Done,
    /// The work ran out.
    OutOfWork,
}

/// What drawing the groups of a call works on.
pub(crate) struct Drawing<'a, C> {
    pub(crate) model: &'a Model,
    pub(crate) choose: C,
    pub(crate) work: Budget,
    pub(crate) buffer: &'a mut [Option<u64>],
    /// One value per variable of the model, which drawing writes.
    pub(crate) solution: &'a mut [u64],
}

impl<C: Choose> Drawing<'_, C> {
    /// Writes into the solution values for the variables of a prepared component.
    pub(crate) fn component(&mut self, open: &Ready) -> Drawn {
        for &(number, value) in &open.decided {
            self.solution[number] = value;
        }
        // The solutions are the combinations of one solution of each group, so
        // drawing each group on its own keeps the distribution.
        for plan in &open.groups {
            let drawn = match plan {
                GroupPlan::Plain(plan) => self.planned(plan),
                GroupPlan::Split(split) => self.split_draw(split),
            };
            if drawn != Drawn::Done {
                return drawn;
            }
        }
        Drawn::Done
    }

    /// The draw of one group in one step, with its plan.
    fn planned(&mut self, plan: &Plan) -> Drawn {
        loop {
            let found = plan.attempt(self.model, self.buffer, &mut self.choose);
            self.work.spend(plan.cost());
            if found {
                break;
            }
            // Only after a miss, so a try that cannot miss is always made.
            if self.work.is_spent() {
                return Drawn::OutOfWork;
            }
        }
        self.take(plan);
        Drawn::Done
    }

    /// The draw of a group in one step, with its split.
    fn split_draw(&mut self, split: &Split) -> Drawn {
        loop {
            let found = split.attempt(
                self.model,
                self.buffer,
                &mut self.choose,
                self.solution,
                &mut self.work,
            );
            if found.is_ok() {
                return Drawn::Done;
            }
            if self.work.is_spent() {
                return Drawn::OutOfWork;
            }
        }
    }

    /// Writes into the solution the values that a try of `plan` drew.
    fn take(&mut self, plan: &Plan) {
        for (&variable, value) in plan.variables().iter().zip(plan.values(self.buffer)) {
            self.solution[number(self.model, variable)] = value;
        }
    }
}

fn number(model: &Model, variable: Expr) -> usize {
    let Node::Variable(number) = *model.node(variable) else {
        unreachable!("a group holds variables");
    };
    number
}
