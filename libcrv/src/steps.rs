// SPDX-License-Identifier: MIT

//! Drawing the values of the groups of a component (18.5.9).

use smallvec::SmallVec;

use crate::budget::{Budget, DRAW_LIMIT, SPLIT_LIMIT};
use crate::dist::{self, First, Pending};
use crate::model::{Distribution, Expr, Model};
use crate::narrow::Narrowed;
use crate::plan::Plan;
use crate::plan::split::Split;
use crate::plan::weight::{Weight, branches, draw};
use crate::prepare::{GroupPlan, Ready, Scratch};
use crate::random::Choose;
use crate::request::Value;
use crate::rules::Domain;
use crate::width::Width;

/// How drawing a group ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Drawn {
    Done,
    /// The work ran out.
    OutOfWork,
    /// Proved: there is no solution.
    NoSolution,
}

/// What drawing the groups of a call works on.
pub(crate) struct Drawing<'a, C> {
    pub(crate) model: &'a Model,
    pub(crate) choose: C,
    pub(crate) work: Budget,
    pub(crate) scratch: &'a mut Scratch,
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
        for pending in &open.dists {
            let drawn = self.distributed(pending);
            if drawn != Drawn::Done {
                return drawn;
            }
        }
        Drawn::Done
    }

    /// The draw of the variables of a distribution: an item, then a value of the
    /// expression in it, then the rest. A value is given up only where there is
    /// proof that no solution has it, and an item when it has none left.
    fn distributed(&mut self, pending: &Pending) -> Drawn {
        let dist = self.model.dist(pending.constraint).expect("a distribution");
        let drawn = match &pending.first {
            Some(first) => match self.first(pending, dist, first) {
                Ok(drawn) => Some(drawn),
                Err(end) => return end,
            },
            None => None,
        };
        let (narrowed, weighed) = match &drawn {
            Some((narrowed, weighed)) => (narrowed, weighed),
            None => (&pending.narrowed, &pending.items),
        };
        let mut items: SmallVec<[(usize, Weight); 8]> = weighed
            .iter()
            .map(|&(_, weight)| weight)
            .enumerate()
            .collect();
        // One share of splitting for all that is tried.
        let mut splitting = Budget::new(SPLIT_LIMIT);
        let holds = Domain::only(Width::BOOLEAN, Some(1));
        // Whether a value or an item turned out to have no solution. Until then the
        // limit of work stops nothing, as it does not stop a first try.
        let mut failed = false;
        loop {
            let (branches, _) = branches(items.iter().copied());
            if branches.is_empty() {
                return Drawn::NoSolution;
            }
            let item = draw(&branches, &mut self.choose);
            let matches = weighed[item].0;
            let matched = self.fix(narrowed, matches, &holds, failed);
            if let Some(matched) = matched {
                let (model, variables) = (self.model, &pending.variables);
                // Alone in its group, each value of the expression is one solution
                // of the group, which the plan of the group draws uniformly.
                let (_, groups) = matched.remaining(model, variables);
                if groups.iter().any(|group| group.variables == [dist.expr]) {
                    let ready = Ready::of(model, &matched, variables, &mut splitting, self.scratch);
                    if let Some(ready) = ready {
                        return self.component(&ready);
                    }
                } else {
                    let width = model.width(dist.expr);
                    let mut left = matched.domain(dist.expr).values.clone();
                    let mut whole = false;
                    while !left.is_empty() {
                        if failed && self.work.is_spent() {
                            return Drawn::OutOfWork;
                        }
                        let value = left.nth(self.choose.below(left.count()));
                        let only = Domain::only(width, Some(value));
                        if let Some(fixed) = self.fix(&matched, dist.expr, &only, failed) {
                            if let Some(ready) = self.proved(&fixed, variables, &mut splitting) {
                                return self.component(&ready);
                            }
                            // Where the item has no solution at all, one proof says
                            // so for all of its values.
                            if !std::mem::replace(&mut whole, true)
                                && self.proved(&matched, variables, &mut splitting).is_none()
                            {
                                break;
                            }
                        }
                        failed = true;
                        // The set stays as it is if it would have too many ranges
                        // without the value; the limit of work ends that.
                        left = left.without(value);
                    }
                }
            }
            if failed && self.work.is_spent() {
                return Drawn::OutOfWork;
            }
            failed = true;
            items.retain(|&mut (other, _)| other != item);
        }
    }

    /// Draws the component without its distribution, and gives what the
    /// distribution then weighs on: the component with the condition, weights and
    /// bounds fixed as drawn, and the items. `Err` if the draw ended otherwise, or if
    /// it is the call's: under a condition that is false there is nothing to weigh.
    fn first(
        &mut self,
        pending: &Pending,
        dist: &Distribution,
        first: &First,
    ) -> Result<(Narrowed, Vec<(Expr, Weight)>), Drawn> {
        match self.component(&first.ready) {
            Drawn::Done => {}
            end => return Err(end),
        }
        let buffer = &mut self.scratch.buffer;
        first.evaluate(self.model, &self.scratch.states, self.solution, buffer);
        let value = |expr: Expr| match self.scratch.states[expr.index()] {
            Value::Known(value) => value,
            _ => self.scratch.buffer[expr.index()].expect("a solution defines it"),
        };
        if dist.guard.is_some_and(|guard| value(guard) == 0) {
            return Err(Drawn::Done);
        }
        let inputs = dist.inputs().filter(|input| first.cone.contains(input));
        let drawn: SmallVec<[(Expr, u64); 8]> = inputs.map(|e| (e, value(e))).collect();
        let items = dist::weighted(self.model, dist, value);
        let mut narrowed = pending.narrowed.clone();
        for (input, value) in drawn {
            let only = Domain::only(self.model.width(input), Some(value));
            // The solution just drawn has these values, so only the limit of work
            // can stop this.
            narrowed = self
                .fix(&narrowed, input, &only, false)
                .ok_or(Drawn::OutOfWork)?;
        }
        Ok((narrowed, items))
    }

    /// The plans for `variables` in `narrowed`; `None` if there is proof that it has
    /// no solution.
    fn proved(
        &mut self,
        narrowed: &Narrowed,
        variables: &[Expr],
        splitting: &mut Budget,
    ) -> Option<Ready> {
        let buffer = &mut self.scratch.buffer;
        if dist::refuted(self.model, narrowed, variables, buffer, &mut self.work) {
            return None;
        }
        Ready::of(self.model, narrowed, variables, splitting, self.scratch)
    }

    /// `narrowed` with `expr` required to be in `allowed`; `None` if that has no
    /// solution. The work counts against the component's limit if `counted`; until
    /// something has failed, narrowing has a limit of its own, as that of preparing
    /// the component has.
    fn fix(
        &mut self,
        narrowed: &Narrowed,
        expr: Expr,
        allowed: &Domain,
        counted: bool,
    ) -> Option<Narrowed> {
        let mut own = Budget::new(DRAW_LIMIT);
        let work = if counted {
            // Copying the domains takes time in proportion to them.
            self.work.spend(narrowed.len() as u64);
            &mut self.work
        } else {
            &mut own
        };
        let mut next = narrowed.clone();
        next.require(self.model, expr, allowed, work)?;
        Some(next)
    }

    /// The draw of one group in one step, with its plan.
    fn planned(&mut self, plan: &Plan) -> Drawn {
        loop {
            let found = plan.attempt(self.model, &mut self.scratch.buffer, &mut self.choose);
            self.work.spend(plan.cost());
            if found {
                break;
            }
            // Only after a miss, so a try that cannot miss is always made.
            if self.work.is_spent() {
                return Drawn::OutOfWork;
            }
        }
        plan.write(self.model, &self.scratch.buffer, self.solution);
        Drawn::Done
    }

    /// The draw of one group with its split.
    fn split_draw(&mut self, split: &Split) -> Drawn {
        loop {
            let found = split.attempt(
                self.model,
                &mut self.scratch.buffer,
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
}
