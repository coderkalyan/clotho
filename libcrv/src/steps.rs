// SPDX-License-Identifier: MIT

//! Drawing a group of variables in steps: `solve ... before` (18.5.9) and `dist`
//! (18.5.3).
//!
//! Orderings and weights change probabilities, never which values are legal nor
//! whether a call succeeds. Each variable is solved as late as the orderings allow:
//! its step is given by the length of the longest chain of variables that have to come
//! after it, the longest first. So unordered variables are solved in the last step.
//!
//! A step of a group has up to four phases:
//!
//! 1. *Conditions.* The conditions, bounds and weights of the distributions whose
//!    expressions are complete in the step get values from a draw without the
//!    distributions, so weights do not change how often they hold.
//! 2. *Values.* Each such distribution chooses an item by weight and a value of it,
//!    all of them together by a fitted table where they depend on each other (see
//!    [`linked`](crate::linked)).
//! 3. *Tuple.* The other variables of the step: with the values of the earlier steps
//!    fixed, every tuple that some solution has is equally likely, whatever the
//!    number of solutions with it. A try draws the tuple with a [`Plan`] over the
//!    step's variables and the checks that only they take part in, so that each tuple
//!    that passes them comes out with probability `1 / U`; narrowing and the plan lose
//!    no tuple that a solution has. The last step is a plain draw of what is left.
//! 4. *Later steps.* What is left may have fallen apart into independent groups.
//!
//! A value is rejected only with a proof that it cannot be completed: narrowing
//! empties a set, or the [search](crate::search) finds nothing. If the search does not
//! decide, the value is kept.
//!
//! Where the tries of a step use up the work of the call, the values of the earlier
//! steps stay, and the step takes a solution that the search finds with them, which
//! is legal but not drawn with the probabilities asked for.

use std::borrow::Cow;

use crate::budget::{Budget, FINAL_LIMIT, GUIDED_FIRST_LIMIT, RANDOM_SEARCH_LIMIT, SEARCH_SHARE};
use crate::dist::{self, Choice, Item, value_of};
use crate::draw::split::{Outcome, Split};
use crate::draw::{Plan, count_of, member};
use crate::guided;
use crate::model::{BlockId, Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::prepare::{First, GroupPlan, Open};
use crate::random::Choose;
use crate::request::{Request, Value};
use crate::rules::{Domain, Possibility};
use crate::search::{Found, keep_of, search, search_random, value};

/// The orderings that count in a call, as pairs of variable numbers with the block
/// that says so: those of the enabled blocks in which both variables are random
/// (18.5.9, 18.8, 18.9). So a variable that is not random passes no order on: with
/// `a` before `b` before `c` and `b` not random, `a` and `c` are not ordered.
fn edges(model: &Model, request: Request) -> Vec<(usize, usize, BlockId)> {
    let random = |number: u32| request.values[number as usize] == Value::Random;
    let mut edges = Vec::new();
    for ordering in model.orderings() {
        if request.enabled[ordering.block.index()] {
            for &first in ordering.before.iter().filter(|&&v| random(v)) {
                let after = ordering.after.iter().filter(|&&v| random(v));
                edges.extend(after.map(|&then| (first as usize, then as usize, ordering.block)));
            }
        }
    }
    edges
}

/// For each variable, the length of the longest chain of variables that are to be
/// solved after it; empty if the call has no ordering. The error is the block of an
/// ordering on a cycle.
pub(crate) fn heights(model: &Model, request: Request) -> Result<Vec<usize>, BlockId> {
    if model.orderings().is_empty() {
        return Ok(Vec::new());
    }
    let edges = edges(model, request);
    if edges.is_empty() {
        return Ok(Vec::new());
    }
    let count = model.variables().len();
    let mut heights = vec![0; count];
    // The variables that wait for no height are those whose successors all have one.
    let mut waiting = vec![0; count];
    let mut before = vec![Vec::new(); count];
    for &(first, then, _) in &edges {
        waiting[first] += 1;
        before[then].push(first);
    }
    let mut ready: Vec<usize> = (0..count).filter(|&v| waiting[v] == 0).collect();
    while let Some(then) = ready.pop() {
        for &first in &before[then] {
            heights[first] = heights[first].max(heights[then] + 1);
            waiting[first] -= 1;
            if waiting[first] == 0 {
                ready.push(first);
            }
        }
    }
    let Some(mut at) = waiting.iter().position(|&left| left > 0) else {
        return Ok(heights);
    };
    // A variable that waits has a successor that waits, so following these from one
    // ends on a cycle.
    let next = |at: usize| {
        let mut out = edges
            .iter()
            .filter(|&&(first, then, _)| first == at && waiting[then] > 0);
        *out.next().expect("a successor that waits")
    };
    let mut seen = vec![false; count];
    while !std::mem::replace(&mut seen[at], true) {
        at = next(at).1;
    }
    Err(next(at).2)
}

/// How drawing a group ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Drawn {
    Done,
    /// Proved: there is no solution.
    NoSolution,
    /// The work ran out, and the last search found no solution and no proof that
    /// there is none.
    OutOfWork,
}

/// What drawing the groups of a call works on. What only asks whether values can be
/// taken draws nothing and is there for every `C`, so that preparing a call, which
/// has `()`, cannot take random words.
pub(crate) struct Drawing<'a, C> {
    pub(crate) model: &'a Model,
    /// [`heights`] of the call.
    pub(crate) heights: &'a [usize],
    /// Set when a draw may not have the probabilities that the call asks for.
    pub(crate) approximate: bool,
    /// What is worked out for the first step, and the state it holds for.
    pub(crate) first: Option<(&'a Narrowed, &'a First)>,
    pub(crate) choose: C,
    pub(crate) work: Budget,
    pub(crate) buffer: &'a mut [Option<u64>],
    /// One value per variable of the model, which drawing writes.
    pub(crate) solution: &'a mut [u64],
}

impl<'a, C: Choose> Drawing<'a, C> {
    /// Writes into the solution a value for each variable of a prepared component.
    pub(crate) fn component(&mut self, open: &'a Open) -> Drawn {
        for &(number, value) in &open.decided {
            self.solution[number] = value;
        }
        self.first = Some((&open.narrowed, &open.first));
        // The solutions are the combinations of one solution of each group, so
        // drawing each group on its own keeps the distribution.
        for plan in &open.groups {
            let drawn = self.planned_group(&open.narrowed, plan, &open.choices);
            if drawn != Drawn::Done {
                return drawn;
            }
        }
        Drawn::Done
    }

    /// Writes into the solution values for the variables of one group of a prepared
    /// component, narrowed to `state`.
    pub(crate) fn planned_group(
        &mut self,
        state: &'a Narrowed,
        plan: &GroupPlan,
        choices: &[Choice],
    ) -> Drawn {
        match plan {
            GroupPlan::Plain(Some(plan), group) => self.planned(state, group, plan),
            GroupPlan::Split(split, group) => self.split_draw(state, group, split),
            GroupPlan::Approximate(group, descents) => {
                self.approximate_draw(state, group, *descents)
            }
            GroupPlan::Weighted(number, items) if !items.is_empty() => {
                let weights = items.iter().map(|&(weight, _)| weight);
                let (_, values) = &items[pick(&mut self.choose, weights)];
                let index = self.choose.below(count_of(values));
                self.solution[*number] = member(values, index);
                self.work.spend(1);
                Drawn::Done
            }
            GroupPlan::Plain(None, _) | GroupPlan::Weighted(..) => Drawn::NoSolution,
            GroupPlan::Stepped(group) => self.group(state, group, choices),
        }
    }

    /// Writes into the solution values for the variables of `group`, one of
    /// `state.groups(model)`, in the steps that the orderings give and with the
    /// weights of `choices`.
    pub(crate) fn group(&mut self, state: &Narrowed, group: &Group, choices: &[Choice]) -> Drawn {
        match self.steps(state, group, choices) {
            // A step found neither a solution for the values of the earlier ones nor
            // a proof that there is none, so as a last resort those are given up.
            Drawn::OutOfWork => self.give_up(state, group),
            drawn => drawn,
        }
    }

    fn steps(&mut self, state: &Narrowed, group: &Group, choices: &[Choice]) -> Drawn {
        let due = self.due(state, group, choices);
        if due.is_empty() {
            return self.tuple(state, group, choices);
        }
        let open = due
            .iter()
            .find(|choice| choice.inputs.iter().any(|&p| state.decided(p).is_none()));
        match open {
            Some(choice) => self.conditions(state, group, choices, choice),
            None => self.values(state, group, choices, &due),
        }
    }

    /// Draws a solution without the distributions and keeps of it the values of the
    /// condition, bounds and weights of `choice`, which then weighs for those values.
    ///
    /// Weights act only if these are settled where the expression is. So if some of
    /// them are solved after it, they are kept only if the value drawn for the
    /// expression fixes them, with the condition holding; otherwise that value
    /// stands, and the distribution has only said that it is a legal one.
    fn conditions(
        &mut self,
        state: &Narrowed,
        group: &Group,
        choices: &[Choice],
        choice: &Choice,
    ) -> Drawn {
        let model = self.model;
        let drawn = self.steps(state, group, &[]);
        if drawn != Drawn::Done {
            return drawn;
        }
        let parts = &choice.inputs;
        let drawn: Vec<Possibility> = parts
            .iter()
            .map(|&part| value_of(model, part, self.solution))
            .collect();
        let values = if choice.later_inputs {
            let value = value_of(model, choice.expr, self.solution);
            let only = Domain::only(model.width(choice.expr), value);
            let Some((fixed, _)) = self.restricted(state, group, choice.expr, &only) else {
                return Drawn::NoSolution;
            };
            // Under a condition that the value drawn has as false, there is nothing
            // to weigh.
            let holds = choice
                .guard()
                .is_none_or(|guard| value_of(model, guard, self.solution) == Some(1));
            let settled = holds
                && parts.iter().zip(&drawn).all(|(&part, &value)| {
                    let found = self.is_fixed(&fixed, group, part, value);
                    // The weights would act if the part were fixed.
                    self.approximate |= found.is_none();
                    found == Some(true)
                });
            if !settled {
                return self.next_steps(&fixed, &group.variables, choices);
            }
            drawn
        } else {
            drawn
        };
        let mut next = state.clone();
        for (&part, value) in parts.iter().zip(values) {
            let only = Domain::only(model.width(part), value);
            match self.restricted(&next, group, part, &only) {
                Some((restricted, _)) => next = restricted,
                None => return Drawn::NoSolution,
            }
        }
        self.next_steps(&next, &group.variables, choices)
    }

    /// Chooses the values of the distributions `due`, whose conditions, bounds and
    /// weights have values, and goes on with the later steps.
    fn values(
        &mut self,
        state: &Narrowed,
        group: &Group,
        choices: &[Choice],
        due: &[&Choice],
    ) -> Drawn {
        if due.len() > 1
            && let Some(drawn) = self.fitted(state, group, choices, due)
        {
            return drawn;
        }
        self.one_after_another(state, state, group, choices, due)
    }

    /// The values of the distributions `due`, one after the other; `before` is the
    /// state before the first of them chose.
    fn one_after_another(
        &mut self,
        before: &Narrowed,
        state: &Narrowed,
        group: &Group,
        choices: &[Choice],
        due: &[&Choice],
    ) -> Drawn {
        let Some((&choice, later)) = due.split_first() else {
            return self.next_steps(state, &group.variables, choices);
        };
        if !self.is_open(state, group, choice) {
            return self.one_after_another(before, state, group, choices, later);
        }
        let weighted = self.items_of(state, choice);
        let width = self.model.width(choice.expr);
        let mut items: Vec<usize> = (0..weighted.len()).collect();
        while !items.is_empty() {
            let weights = items.iter().map(|&item| weighted[item].weight);
            let picked = pick(&mut self.choose, weights);
            let ranges = &weighted[items[picked]].ranges;
            let set = state.domain(choice.expr).values.intersect_ranges(ranges);
            let known = self
                .first
                .filter(|&(of, _)| std::ptr::eq(of, state))
                .and_then(|(_, first)| first.item(choice.constraint, items[picked]));
            let possible = match known {
                Some((possible, work)) => {
                    self.work.spend(work);
                    possible
                }
                None => {
                    let only = Domain::defined(set.clone());
                    !set.is_empty() && self.restricted(state, group, choice.expr, &only).is_some()
                }
            };
            if !possible {
                items.remove(picked);
                if self.work.is_spent() {
                    return self.give_up(state, group);
                }
                continue;
            }
            // The item has a value that may be taken: all of those equally likely.
            loop {
                let index = self.choose.below(set.count());
                let value = set.nth(index);
                // The set can be wider than the ranges.
                let listed = ranges.iter().any(|r| (r.low..=r.high).contains(&value));
                let only = Domain::only(width, Some(value));
                if listed && let Some((next, _)) = self.restricted(state, group, choice.expr, &only)
                {
                    self.mark_exclusions(before, &next, group, later);
                    match self.one_after_another(before, &next, group, choices, later) {
                        Drawn::NoSolution => {}
                        drawn => return drawn,
                    }
                }
                self.work.spend(1);
                if self.work.is_spent() {
                    return self.give_up(state, group);
                }
            }
        }
        Drawn::NoSolution
    }

    /// Marks the call if the choices that led from `before` to `next` have left an
    /// item of one of the distributions `later` without a value that it had then.
    fn mark_exclusions(
        &mut self,
        before: &Narrowed,
        next: &Narrowed,
        group: &Group,
        later: &[&Choice],
    ) {
        for other in later {
            if self.approximate || !self.is_open(before, group, other) {
                continue;
            }
            for item in self.items_of(before, other).iter() {
                let mut possible = |state: &Narrowed| {
                    let values = &state.domain(other.expr).values;
                    let set = values.intersect_ranges(&item.ranges);
                    if set.is_empty() {
                        return Some(false);
                    }
                    match self.restricted(state, group, other.expr, &Domain::defined(set)) {
                        None => Some(false),
                        Some((_, proved)) => proved.then_some(true),
                    }
                };
                // Unless it is shown to be possible still, or not to have been.
                if possible(next) != Some(true) && possible(before) != Some(false) {
                    self.approximate = true;
                    break;
                }
            }
        }
    }

    /// The variables of the step that no distribution decides, and the later steps.
    fn tuple(&mut self, state: &Narrowed, group: &Group, choices: &[Choice]) -> Drawn {
        let top = group.variables.iter().map(|&v| self.height(v)).max();
        let (step, rest): (Vec<Expr>, Vec<Expr>) = group
            .variables
            .iter()
            .partition(|&&v| Some(self.height(v)) == top);
        if rest.is_empty() {
            return self.plain(state, group);
        }
        let checks = step_group(self.model, state, group, step);
        let Some(plan) = Plan::new(self.model, state, &checks) else {
            return Drawn::NoSolution;
        };
        self.work.spend(plan.build_cost());
        let prepared = self.first.filter(|&(of, _)| std::ptr::eq(of, state));
        let prepared = prepared.and_then(|(_, first)| first.split(group.variables[0]));
        loop {
            let next = match prepared {
                Some(split) => {
                    let found = split.attempt(
                        self.model,
                        self.buffer,
                        &mut self.choose,
                        self.solution,
                        &mut self.work,
                    );
                    found
                        .ok()
                        .and_then(|()| self.completion(state, plan.variables(), &rest))
                }
                None => self.candidate(state, &plan, &rest),
            };
            if let Some(next) = next {
                match self.next_steps(&next, &rest, choices) {
                    // The values just drawn cannot be completed after all.
                    Drawn::NoSolution => {}
                    Drawn::Done => {
                        // A later step has used the buffer, so read them from the
                        // narrowing.
                        self.write(&next, plan.variables());
                        return Drawn::Done;
                    }
                    Drawn::OutOfWork => return Drawn::OutOfWork,
                }
            }
            if self.work.is_spent() {
                return self.give_up(state, group);
            }
        }
    }

    /// One try of a step: the narrowing with the values it drew for the variables of
    /// `plan`, if the try did not miss and they are not proved to have no completion
    /// in `rest`.
    pub(crate) fn candidate(
        &mut self,
        state: &Narrowed,
        plan: &Plan,
        rest: &[Expr],
    ) -> Option<Narrowed> {
        let found = plan.attempt(self.model, self.buffer, &mut self.choose);
        self.work.spend(plan.cost());
        if !found {
            return None;
        }
        self.take(plan);
        self.completion(state, plan.variables(), rest)
    }

    /// The narrowing with the values that the solution has for `variables`, unless
    /// they are proved to have no completion in `rest`.
    fn completion(
        &mut self,
        state: &Narrowed,
        variables: &[Expr],
        rest: &[Expr],
    ) -> Option<Narrowed> {
        let mut next = state.clone();
        for &variable in variables {
            let value = self.solution[number(self.model, variable)];
            let only = Domain::only(self.model.width(variable), Some(value));
            next.require(self.model, variable, &only, &mut self.work)?;
        }
        (!matches!(self.search(&next, rest), Found::None)).then_some(next)
    }

    /// Writes into the solution the values that a try of `plan` drew.
    fn take(&mut self, plan: &Plan) {
        for (&variable, value) in plan.variables().iter().zip(plan.values(self.buffer)) {
            self.solution[number(self.model, variable)] = value;
        }
    }

    /// The steps after one that left `state`, over the variables `rest`.
    pub(crate) fn next_steps(
        &mut self,
        state: &Narrowed,
        rest: &[Expr],
        choices: &[Choice],
    ) -> Drawn {
        for &variable in rest {
            if let Some(Some(only)) = state.decided(variable) {
                self.solution[number(self.model, variable)] = only;
            }
        }
        // What is left may have fallen apart into independent groups.
        let mut groups = state.linked_groups(self.model, &links(choices));
        keep_of(&mut groups, rest);
        for group in groups {
            let drawn = self.steps(state, &group, choices);
            if drawn != Drawn::Done {
                return drawn;
            }
        }
        Drawn::Done
    }

    /// The draw of a group in one step.
    fn plain(&mut self, state: &Narrowed, group: &Group) -> Drawn {
        let Some(plan) = Plan::new(self.model, state, group) else {
            return Drawn::NoSolution;
        };
        self.planned(state, group, &plan)
    }

    /// The draw of `group` in one step, with its plan.
    fn planned(&mut self, state: &Narrowed, group: &Group, plan: &Plan) -> Drawn {
        self.work.spend(plan.build_cost());
        loop {
            let found = plan.attempt(self.model, self.buffer, &mut self.choose);
            self.work.spend(plan.cost());
            if found {
                break;
            }
            // Only after a miss, so a try that cannot miss is always made.
            if self.work.is_spent() {
                return self.give_up(state, group);
            }
        }
        self.take(plan);
        Drawn::Done
    }

    /// The draw of `group` in one step, with its split.
    fn split_draw(&mut self, state: &Narrowed, group: &Group, split: &Split) -> Drawn {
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
                return self.give_up(state, group);
            }
        }
    }

    /// Takes for `group` a guided draw, where drawing gives up, and if that finds
    /// none, a solution that the search finds: with random values, or as a last
    /// resort with the least ones, which find one where few values can be taken. The
    /// values that `state` has from earlier steps stay.
    fn give_up(&mut self, state: &Narrowed, group: &Group) -> Drawn {
        if self.work.is_probe() {
            return Drawn::OutOfWork;
        }
        self.approximate_draw(state, group, true)
    }

    /// Values that are not drawn exactly: by guided descents unless `descents` is
    /// false, else by search.
    fn approximate_draw(&mut self, state: &Narrowed, group: &Group, descents: bool) -> Drawn {
        let variables = &group.variables;
        let guided = descents.then(|| {
            let mut budget = Budget::new(GUIDED_FIRST_LIMIT);
            let found = guided::draw(self.model, state, variables, &mut budget, &mut self.choose);
            self.work.spend(budget.used());
            found
        });
        let guided = guided.flatten();
        let found = match guided {
            Some(next) => Found::Solution(next),
            None => {
                let mut budget = Budget::new(RANDOM_SEARCH_LIMIT);
                let choose = &mut self.choose;
                let mut found = search_random(self.model, state, variables, &mut budget, choose);
                self.work.spend(budget.used());
                if matches!(found, Found::Unknown) {
                    let mut budget = Budget::new(FINAL_LIMIT);
                    found = search(self.model, state, variables, &mut budget);
                    self.work.spend(budget.used());
                }
                found
            }
        };
        match found {
            Found::Solution(found) => {
                self.approximate = true;
                for &variable in variables {
                    let number = number(self.model, variable);
                    let values = &found.domain(variable).values;
                    // What nothing is left to check of can be any of its values.
                    self.solution[number] = values.nth(self.choose.below(values.count()));
                }
                Drawn::Done
            }
            Found::None => Drawn::NoSolution,
            Found::Unknown => Drawn::OutOfWork,
        }
    }

    /// Writes the values of `variables`, each of which has one possibility.
    fn write(&mut self, state: &Narrowed, variables: &[Expr]) {
        for &variable in variables {
            self.solution[number(self.model, variable)] = value(state, variable);
        }
    }
}

impl<C> Drawing<'_, C> {
    fn height(&self, variable: Expr) -> usize {
        height(self.model, self.heights, variable)
    }

    fn touches(&self, choice: &Choice, group: &Group) -> bool {
        touches(self.model, choice, group)
    }

    /// Whether the weights of `choice` are still to act on `group`.
    fn is_open(&self, state: &Narrowed, group: &Group, choice: &Choice) -> bool {
        self.touches(choice, group)
            && state.decided(choice.expr).is_none()
            && choice
                .guard()
                .is_none_or(|guard| state.decided(guard) != Some(Some(0)))
    }

    /// Whether `choice` acts in the step of `group` that comes next: its expression
    /// is complete there.
    fn is_due(&self, state: &Narrowed, group: &Group, choice: &Choice) -> bool {
        let top = group.variables.iter().map(|&v| self.height(v)).max();
        self.is_open(state, group, choice) && Some(choice.step) >= top
    }

    /// The distributions of `choices` that act in the step of `group` that comes
    /// next, in their order.
    pub(crate) fn due<'c>(
        &self,
        state: &Narrowed,
        group: &Group,
        choices: &'c [Choice],
    ) -> Vec<&'c Choice> {
        let due = choices
            .iter()
            .filter(|choice| self.is_due(state, group, choice));
        due.collect()
    }

    /// The items of `choice`, whose condition, bounds and weights have values.
    pub(crate) fn items_of<'c>(&mut self, state: &Narrowed, choice: &'c Choice) -> Cow<'c, [Item]> {
        let model = self.model;
        match &choice.items {
            Some(items) => Cow::Borrowed(items),
            None => {
                let value = |expr: Expr| {
                    let value = if choice.random().contains(&expr) {
                        state.decided(expr).flatten()
                    } else {
                        value_of(model, expr, self.solution)
                    };
                    value.expect("a weight or bound has a value")
                };
                let mut items = dist::items(model, choice.constraint, value);
                self.approximate |= dist::round(&mut items);
                Cow::Owned(items)
            }
        }
    }

    /// Whether no completion of `state` has another value of `part` than `value`, so
    /// that it is fixed; `None` if that is not decided.
    fn is_fixed(
        &mut self,
        state: &Narrowed,
        group: &Group,
        part: Expr,
        value: Possibility,
    ) -> Option<bool> {
        if state.decided(part).is_some() {
            return Some(true);
        }
        let domain = state.domain(part);
        let other = Domain::defined(match value {
            Some(value) => domain.values.without(value),
            None => domain.values.clone(),
        });
        let mut next = state.clone();
        if next
            .require(self.model, part, &other, &mut self.work)
            .is_none()
        {
            return Some(true);
        }
        match self.search(&next, &group.variables) {
            Found::Solution(_) => Some(false),
            Found::None => Some(true),
            Found::Unknown => None,
        }
    }

    /// The search, with its share of the work of the call.
    pub(crate) fn search(&mut self, state: &Narrowed, variables: &[Expr]) -> Found {
        let model = self.model;
        self.work.share(SEARCH_SHARE, |budget| {
            search(model, state, variables, budget)
        })
    }

    /// `state` with `expr` restricted to `allowed`, unless that is proved to leave
    /// `group` without a solution, and whether it is shown to have one.
    pub(crate) fn restricted(
        &mut self,
        state: &Narrowed,
        group: &Group,
        expr: Expr,
        allowed: &Domain,
    ) -> Option<(Narrowed, bool)> {
        let mut next = state.clone();
        next.require(self.model, expr, allowed, &mut self.work)?;
        match self.search(&next, &group.variables) {
            Found::Solution(_) => Some((next, true)),
            Found::None => None,
            Found::Unknown => Some((next, false)),
        }
    }
}

/// The height of a variable, of [`heights`].
fn height(model: &Model, heights: &[usize], variable: Expr) -> usize {
    heights.get(number(model, variable)).copied().unwrap_or(0)
}

/// Whether `choice` is on a variable of `group`.
fn touches(model: &Model, choice: &Choice, group: &Group) -> bool {
    group
        .variables
        .iter()
        .any(|&v| choice.variables.binary_search(&number(model, v)).is_ok())
}

/// Whether a distribution is on a variable of `group`.
pub(crate) fn is_weighted(model: &Model, choices: &[Choice], group: &Group) -> bool {
    choices.iter().any(|choice| touches(model, choice, group))
}

/// Whether the variables of `group` are solved in more than one step.
pub(crate) fn is_ordered(model: &Model, heights: &[usize], group: &Group) -> bool {
    let mut heights = group.variables.iter().map(|&v| height(model, heights, v));
    let first = heights.next();
    heights.any(|height| Some(height) != first)
}

fn number(model: &Model, variable: Expr) -> usize {
    let Node::Variable(number) = *model.node(variable) else {
        unreachable!("a group holds variables");
    };
    number
}

/// What the distributions connect: the variables of an expression with each other and
/// with those of its condition, bounds and weights.
pub(crate) fn links(choices: &[Choice]) -> Vec<(Expr, Option<Expr>)> {
    let links = choices.iter().flat_map(|choice| {
        let inputs = choice.inputs.iter().map(|&part| (choice.expr, Some(part)));
        std::iter::once((choice.expr, None)).chain(inputs)
    });
    links.collect()
}

/// The position of one of `weights`, each with a probability proportional to it. Their
/// sum fits 128 bits, and a single one takes no random bits.
pub(crate) fn pick(choose: &mut impl Choose, weights: impl Iterator<Item = u128> + Clone) -> usize {
    if weights.clone().nth(1).is_none() {
        return 0;
    }
    let mut index = choose.below_wide(weights.clone().sum());
    for (position, weight) in weights.enumerate() {
        if index < weight {
            return position;
        }
        index -= weight;
    }
    unreachable!("the number is below the sum")
}

/// The split of the first step of `group`, one that orderings and no distribution
/// solve in steps, of `state`, if the plan of the step hits too rarely.
pub(crate) fn split_first(
    model: &Model,
    heights: &[usize],
    state: &Narrowed,
    group: &Group,
    budget: &mut Budget,
) -> Option<Split> {
    let top = group
        .variables
        .iter()
        .map(|&v| height(model, heights, v))
        .max();
    let step: Vec<Expr> = (group.variables.iter().copied())
        .filter(|&v| Some(height(model, heights, v)) == top)
        .collect();
    let checks = step_group(model, state, group, step);
    if checks.unsettled.is_empty() {
        return None;
    }
    let plan = Plan::new(model, state, &checks)?;
    match Split::of(model, state, &checks, &plan, budget, step_box) {
        Outcome::Split(split) => Some(split),
        Outcome::Keep | Outcome::NoSolution => None,
    }
}

/// [`GroupsOfBox`] for a step over some of the variables of a group: what the step
/// can check in the box, in one group, as the groups of the box can join variables of
/// the step only through later ones.
fn step_box(model: &Model, next: &Narrowed, variables: &[Expr]) -> Vec<Group> {
    let open: Vec<Expr> = (variables.iter().copied())
        .filter(|&v| next.decided(v).is_none())
        .collect();
    if open.is_empty() {
        return Vec::new();
    }
    let mut joined = Group {
        variables: open.clone(),
        evaluated: Vec::new(),
        unsettled: Vec::new(),
    };
    let has = |v: &Expr| open.binary_search_by_key(&v.index(), |e| e.index()).is_ok();
    for group in next.groups(model) {
        if group.variables.iter().any(has) {
            joined.evaluated.extend(group.evaluated);
            joined.unsettled.extend(group.unsettled);
        }
    }
    joined.evaluated.sort_unstable_by_key(|expr| expr.index());
    joined.unsettled.sort_unstable_by_key(|expr| expr.index());
    vec![step_group(model, next, &joined, open)]
}

/// The part of `group` that a draw of the variables `step` can check: the nodes
/// that read no other variable of it.
fn step_group(model: &Model, narrowed: &Narrowed, group: &Group, step: Vec<Expr>) -> Group {
    let has = |list: &[Expr], expr: Expr| {
        list.binary_search_by_key(&expr.index(), |e| e.index())
            .is_ok()
    };
    let mut evaluated = Vec::new();
    // Ascending, so operands are decided on before their users.
    for &expr in &group.evaluated {
        let mut operands = model
            .node(expr)
            .relevant_operands(|operand| narrowed.decided(operand).flatten());
        let known = operands.all(|operand| {
            narrowed.decided(operand).is_some() || has(&step, operand) || has(&evaluated, operand)
        });
        if known {
            evaluated.push(expr);
        }
    }
    let unsettled = group.unsettled.iter().copied();
    let unsettled = unsettled.filter(|&expr| has(&evaluated, expr)).collect();
    Group {
        variables: step,
        evaluated,
        unsettled,
    }
}

#[cfg(test)]
mod tests;
