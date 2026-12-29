// SPDX-License-Identifier: MIT

//! Drawing the values of the groups of a component (18.5.9).

use smallvec::SmallVec;

use crate::budget::{Budget, DRAW_LIMIT, SPLIT_LIMIT};
use crate::dist::{self, First, Pending, Weighing};
use crate::linked::{self, Table, Tuple};
use crate::model::{Expr, Model};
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

    /// The draw of the variables of a cluster of distributions.
    fn distributed(&mut self, pending: &Pending) -> Drawn {
        let drawn = match &pending.first {
            Some(first) => match self.first(pending, first) {
                Ok(drawn) => Some(drawn),
                Err(end) => return end,
            },
            None => None,
        };
        let (narrowed, dists) = match &drawn {
            Some((narrowed, dists)) => (narrowed, dists.as_slice()),
            None => (&pending.narrowed, pending.dists.as_slice()),
        };
        match dists {
            [only] => self.weigh(narrowed, only, &pending.variables),
            _ => self.linked(narrowed, dists, &pending.variables),
        }
    }

    /// The draw with one distribution: an item, then a value of the expression in it,
    /// then the rest. A value is given up only where there is proof that no solution
    /// has it, and an item when it has none left.
    fn weigh(&mut self, narrowed: &Narrowed, weighing: &Weighing, variables: &[Expr]) -> Drawn {
        let dist = self
            .model
            .dist(weighing.constraint)
            .expect("a distribution");
        let weighed = &weighing.items;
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
                let (model, variables) = (self.model, &variables);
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

    /// The draw with distributions that constraints connect: a combination of values
    /// of their expressions from a table over those that have a solution, then the
    /// rest.
    fn linked(&mut self, narrowed: &Narrowed, dists: &[Weighing], variables: &[Expr]) -> Drawn {
        let model = self.model;
        let exprs: SmallVec<[Expr; 2]> = dists
            .iter()
            .map(|w| model.dist(w.constraint).expect("a distribution").expr)
            .collect();
        let mut splitting = Budget::new(SPLIT_LIMIT);
        let mut tuples = Vec::new();
        let mut values = SmallVec::new();
        let mut left = linked::TRIED;
        let found = self.combinations(
            narrowed,
            (&exprs, dists, variables),
            (&mut splitting, &mut left),
            &mut values,
            &mut tuples,
        );
        if found.is_none() {
            return Drawn::OutOfWork;
        }
        let weights: Vec<Vec<f64>> = dists
            .iter()
            .map(|w| w.items.iter().map(|&(_, weight)| weight.value()).collect())
            .collect();
        // Whether all of the tuples are known to have a solution, each by a draw.
        let mut shown = false;
        loop {
            if tuples.is_empty() {
                return Drawn::NoSolution;
            }
            let (table, unmet) = match linked::table(&tuples, &weights) {
                Table::Fitted(table) => (table, false),
                Table::Unmet(table) => (table, true),
                Table::NotFound => return Drawn::OutOfWork,
            };
            // A tuple without a solution that nothing has shown to be one can make
            // weights look unmet that could be met.
            let at = if unmet && !shown {
                None
            } else {
                // Units of 2^-62 of the whole, at least one for what has a part.
                let units = table
                    .iter()
                    .map(|&p| (p * (1u64 << 62) as f64).ceil() as u128);
                let mut end = 0;
                let ends: Vec<u128> = units
                    .map(|units| {
                        end += units;
                        end
                    })
                    .collect();
                let unit = self.choose.below_wide(end);
                Some(ends.partition_point(|&end| end <= unit))
            };
            let tried = match at {
                Some(at) => at..at + 1,
                None => 0..tuples.len(),
            };
            let mut without = None;
            for number in tried {
                let ready = self.tuple(
                    narrowed,
                    &exprs,
                    &tuples[number].values,
                    variables,
                    &mut splitting,
                );
                let Some(ready) = ready else {
                    without = Some(number);
                    break;
                };
                match self.component(&ready) {
                    Drawn::Done => {}
                    _ => return Drawn::OutOfWork,
                }
            }
            match without {
                // Proved only now.
                Some(number) => {
                    tuples.remove(number);
                    shown = false;
                }
                None if at.is_some() => return Drawn::Done,
                None => shown = true,
            }
        }
    }

    /// The plans for the `variables` with the expressions at `values`.
    fn tuple(
        &mut self,
        narrowed: &Narrowed,
        exprs: &[Expr],
        values: &[u64],
        variables: &[Expr],
        splitting: &mut Budget,
    ) -> Option<Ready> {
        let mut fixed = narrowed.clone();
        for (&expr, &value) in exprs.iter().zip(values) {
            let only = Domain::only(self.model.width(expr), Some(value));
            fixed = self.fix(&fixed, expr, &only, false)?;
        }
        self.proved(&fixed, variables, splitting)
    }

    /// Adds to `tuples` the combinations of values of the expressions, after `values`
    /// of the first ones, that no proof rules out. `None`: there are too many, or
    /// too many values to try for them; `left` counts those that still may be.
    fn combinations(
        &mut self,
        narrowed: &Narrowed,
        of: (&[Expr], &[Weighing], &[Expr]),
        (splitting, left): (&mut Budget, &mut u32),
        values: &mut SmallVec<[u64; 2]>,
        tuples: &mut Vec<Tuple>,
    ) -> Option<()> {
        let (exprs, dists, variables) = of;
        let Some(&expr) = exprs.get(values.len()) else {
            let matched = |matches: Expr| narrowed.decided(matches) == Some(Some(1));
            let items: SmallVec<[SmallVec<[usize; 2]>; 2]> = dists
                .iter()
                .map(|weighing| {
                    let items = weighing.items.iter().enumerate();
                    let within = items.filter(|&(_, &(matches, _))| matched(matches));
                    within.map(|(item, _)| item).collect()
                })
                .collect();
            let listed = items.iter().all(|items| !items.is_empty());
            if listed && self.proved(narrowed, variables, splitting).is_some() {
                let values = values.clone();
                tuples.push(Tuple { values, items });
            }
            return (tuples.len() <= linked::COMBINATIONS).then_some(());
        };
        let set = narrowed.domain(expr).values.clone();
        *left = left.checked_sub(u32::try_from(set.count()).ok()?)?;
        for index in 0..set.count() as u64 {
            let value = set.nth(index);
            let only = Domain::only(self.model.width(expr), Some(value));
            if let Some(next) = self.fix(narrowed, expr, &only, false) {
                values.push(value);
                let found = self.combinations(&next, of, (splitting, left), values, tuples);
                values.pop();
                found?;
            }
        }
        Some(())
    }

    /// Draws the variables without their distributions, and gives what these then
    /// weigh on: the narrowed state with the conditions, weights and bounds fixed as
    /// drawn, and the distributions whose condition holds. `Err` if the draw ended
    /// otherwise, or if it is the call's: with no condition holding there is nothing
    /// to weigh.
    fn first(
        &mut self,
        pending: &Pending,
        first: &First,
    ) -> Result<(Narrowed, SmallVec<[Weighing; 1]>), Drawn> {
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
        let mut active = SmallVec::new();
        let mut drawn: SmallVec<[(Expr, u64); 8]> = SmallVec::new();
        for weighing in &pending.dists {
            let constraint = weighing.constraint;
            let dist = self.model.dist(constraint).expect("a distribution");
            let random = |input: &Expr| first.cone.contains(input);
            if let Some(guard) = dist.guard.filter(|&guard| value(guard) == 0) {
                if random(&guard) {
                    drawn.push((guard, 0));
                }
                continue;
            }
            drawn.extend(dist.inputs().filter(random).map(|e| (e, value(e))));
            let items = dist::weighted(self.model, dist, value);
            active.push(Weighing { constraint, items });
        }
        if active.is_empty() {
            return Err(Drawn::Done);
        }
        let mut narrowed = pending.narrowed.clone();
        for (input, value) in drawn {
            let only = Domain::only(self.model.width(input), Some(value));
            // The solution just drawn has these values, so only the limit of work
            // can stop this.
            narrowed = self
                .fix(&narrowed, input, &only, false)
                .ok_or(Drawn::OutOfWork)?;
        }
        Ok((narrowed, active))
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
