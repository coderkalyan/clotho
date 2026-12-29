// SPDX-License-Identifier: MIT

//! Drawing the values of the groups of a component (18.5.9).

use smallvec::SmallVec;

use crate::budget::{Budget, DRAW_LIMIT, SPLIT_LIMIT};
use crate::dist::{self, Pending, Stage, Weighing};
use crate::linked::{self, Table, Tuple};
use crate::model::{ConstraintId, Expr, Model};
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
    /// The distributions of the variables being drawn that are under a random
    /// condition.
    pub(crate) guarded: SmallVec<[ConstraintId; 2]>,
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
        // Those under a condition that the draw may come to decide.
        let model = self.model;
        self.guarded = pending
            .dists
            .iter()
            .map(|weighing| weighing.constraint)
            .filter(|&constraint| {
                let dist = model.dist(constraint).expect("a distribution");
                dist.guard
                    .is_some_and(|guard| self.scratch.states[guard.index()] == Value::Random)
            })
            .collect();
        let Some(first) = &pending.first else {
            return self.weighed(&pending.narrowed, &pending.dists, &pending.variables);
        };
        // Those that can weigh, in the order of their constraints.
        let waiting = |at| first.stages.iter().any(|stage| stage.dists.contains(&at));
        let mut known: SmallVec<[(usize, Weighing); 2]> = pending
            .dists
            .iter()
            .enumerate()
            .filter(|&(at, _)| !waiting(at))
            .map(|(at, weighing)| (at, weighing.clone()))
            .collect();
        let mut narrowed = pending.narrowed.clone();
        for (number, stage) in first.stages.iter().enumerate() {
            let read = known.iter().filter(|(at, _)| stage.read.contains(at));
            let weighing: SmallVec<[Weighing; 2]> =
                read.map(|(_, weighing)| weighing.clone()).collect();
            let drawn = if weighing.is_empty() && number == 0 {
                self.component(&first.ready)
            } else {
                self.weighed(&narrowed, &weighing, &pending.variables)
            };
            if drawn != Drawn::Done {
                return drawn;
            }
            narrowed = match self.stage(pending, stage, &narrowed, &mut known) {
                Some(narrowed) => narrowed,
                None => return Drawn::OutOfWork,
            };
        }
        // With no condition holding, there is nothing to weigh and the last draw is
        // the call's.
        if known.is_empty() {
            return Drawn::Done;
        }
        let weighing: SmallVec<[Weighing; 2]> =
            known.into_iter().map(|(_, weighing)| weighing).collect();
        self.weighed(&narrowed, &weighing, &pending.variables)
    }

    /// The draw of `variables` with these distributions weighing.
    fn weighed(&mut self, narrowed: &Narrowed, dists: &[Weighing], variables: &[Expr]) -> Drawn {
        match dists {
            [] => {
                let mut splitting = Budget::new(SPLIT_LIMIT);
                match self.proved(narrowed, variables, &mut splitting) {
                    Some(ready) => self.component(&ready),
                    None => Drawn::OutOfWork,
                }
            }
            [only] => self.weigh(narrowed, only, variables),
            _ => self.linked(narrowed, dists, variables),
        }
    }

    /// Takes from the solution just drawn what the distributions of `stage` read:
    /// adds those whose condition holds to `known`, and gives `narrowed` with what
    /// they read fixed. `None`: the limit of work ran out.
    fn stage(
        &mut self,
        pending: &Pending,
        stage: &Stage,
        narrowed: &Narrowed,
        known: &mut SmallVec<[(usize, Weighing); 2]>,
    ) -> Option<Narrowed> {
        let buffer = &mut self.scratch.buffer;
        stage.evaluate(self.model, &self.scratch.states, self.solution, buffer);
        let value = |expr: Expr| match self.scratch.states[expr.index()] {
            Value::Known(value) => value,
            _ => self.scratch.buffer[expr.index()].expect("a solution defines it"),
        };
        let mut drawn: SmallVec<[(Expr, u64); 8]> = SmallVec::new();
        for &at in &stage.dists {
            let constraint = pending.dists[at].constraint;
            let dist = self.model.dist(constraint).expect("a distribution");
            let random = |input: &Expr| stage.cone.contains(input);
            if let Some(guard) = dist.guard.filter(|&guard| value(guard) == 0) {
                if random(&guard) {
                    drawn.push((guard, 0));
                }
                continue;
            }
            drawn.extend(dist.inputs().filter(random).map(|e| (e, value(e))));
            let items = dist::weighted(self.model, dist, value);
            let weighing = Weighing { constraint, items };
            let place = known.partition_point(|&(other, _)| other < at);
            known.insert(place, (at, weighing));
        }
        let mut next = narrowed.clone();
        for (input, value) in drawn {
            let only = Domain::only(self.model.width(input), Some(value));
            // The solution just drawn has these values, so only the limit of work
            // can stop this.
            next = self.fix(&next, input, &only, false)?;
        }
        Some(next)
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
        let mut plans = Vec::new();
        let mut values = SmallVec::new();
        let mut left = linked::TRIED;
        let found = self.combinations(
            narrowed,
            (&exprs, dists, variables),
            (&mut splitting, &mut left),
            &mut values,
            (&mut tuples, &mut plans),
        );
        if found.is_none() {
            return Drawn::OutOfWork;
        }
        let weights: Vec<Vec<f64>> = dists
            .iter()
            .map(|w| w.items.iter().map(|&(_, weight)| weight.value()).collect())
            .collect();
        // Whether each of the tuples is known to have a solution, by a draw of one.
        let mut shown = vec![false; tuples.len()];
        let table = loop {
            if tuples.is_empty() {
                return Drawn::NoSolution;
            }
            let (table, unmet) = match linked::table(&tuples, &weights) {
                Table::Fitted(table) => (table, false),
                Table::Unmet(table) => (table, true),
                Table::NotFound => return Drawn::OutOfWork,
            };
            // Every tuple that the table gives a part has to have a solution. So has
            // every one for weights to be unmet, as a tuple without a solution can
            // make them look so.
            let proved = tuples.len();
            for number in (0..proved).rev() {
                if shown[number] || !(unmet || table[number] > 0.0) {
                    continue;
                }
                // A few tries of the plan that the combination was found with.
                // Those of all combinations take about the work of one component.
                let quick = DRAW_LIMIT / linked::COMBINATIONS as u64 + 4 * narrowed.len() as u64;
                let work = std::mem::replace(&mut self.work, Budget::new(quick));
                let mut drawn = self.component(&plans[number]);
                self.work = work;
                if drawn != Drawn::Done {
                    // That plan was made with what was left of one share of splitting
                    // for all combinations.
                    let mut own = Budget::new(SPLIT_LIMIT);
                    let values = &tuples[number].values;
                    match self.tuple(narrowed, &exprs, values, variables, &mut own) {
                        Some(ready) => drawn = self.component(&ready),
                        None => {
                            tuples.remove(number);
                            plans.remove(number);
                            shown.remove(number);
                            continue;
                        }
                    }
                }
                if drawn != Drawn::Done {
                    return Drawn::OutOfWork;
                }
                shown[number] = true;
            }
            if tuples.len() == proved {
                break table;
            }
        };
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
        let at = ends.partition_point(|&end| end <= unit);
        let mut own = Budget::new(SPLIT_LIMIT);
        let values = &tuples[at].values;
        // A table fitted again after a choice would give the choices other parts, so
        // there is none: whatever stops this ends the call.
        match self.tuple(narrowed, &exprs, values, variables, &mut own) {
            Some(ready) => self.component(&ready),
            None => Drawn::OutOfWork,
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
        (tuples, plans): (&mut Vec<Tuple>, &mut Vec<Ready>),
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
            let plan = listed.then(|| self.proved(narrowed, variables, splitting));
            if let Some(plan) = plan.flatten() {
                let values = values.clone();
                tuples.push(Tuple { values, items });
                plans.push(plan);
            }
            return (tuples.len() <= linked::COMBINATIONS).then_some(());
        };
        let set = narrowed.domain(expr).values.clone();
        *left = left.checked_sub(u32::try_from(set.count()).ok()?)?;
        for index in 0..set.count() as u64 {
            let value = set.nth(index);
            let only = Domain::only(self.model.width(expr), Some(value));
            let next = self.fix(narrowed, expr, &only, true);
            // The narrowing that finds the combinations is part of the component's
            // work.
            if self.work.is_spent() {
                return None;
            }
            if let Some(next) = next {
                values.push(value);
                let found =
                    self.combinations(&next, of, (splitting, left), values, (tuples, plans));
                values.pop();
                found?;
            }
        }
        Some(())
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
        // A condition of a distribution that this decides brings with it that the
        // expression matches an item, which narrowing does not turn into a set of
        // values.
        for &constraint in &self.guarded {
            let dist = self.model.dist(constraint).expect("a distribution");
            let guard = dist.guard.expect("a condition");
            if narrowed.decided(guard) != Some(Some(1)) && next.decided(guard) == Some(Some(1)) {
                dist::require_some_item(self.model, dist, &mut next, work)?;
            }
        }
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
