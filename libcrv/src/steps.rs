// SPDX-License-Identifier: MIT

//! Drawing a group of variables in steps: `solve ... before` (18.5.9).
//!
//! Orderings change probabilities, never which values are legal nor whether a call
//! succeeds. Each variable is solved as late as the orderings allow: its step is given
//! by the length of the longest chain of variables that have to come after it, the
//! longest first. So unordered variables are solved in the last step.
//!
//! With the values of the earlier steps fixed, every tuple of a step that some solution
//! has is equally likely, whatever the number of solutions with it. A try draws the
//! tuple with a [`Plan`] over the step's variables and the checks that only they take
//! part in, so that each tuple that passes them comes out with probability `1 / U`;
//! narrowing and the plan lose no tuple that a solution has. The last step is a plain
//! draw of what is left, which may have fallen apart into independent groups.
//!
//! A value is rejected only with a proof that it cannot be completed: narrowing
//! empties a set, or the [search](crate::search) finds nothing. If the search does not
//! decide, the value is kept.
//!
//! The search runs only where it is needed. A draw of the later steps that succeeds is
//! itself a proof, so a candidate goes to the later steps as it is, and they ask the
//! search about it after [`MISSES`] failures. A candidate is kept exactly if it can be
//! completed, however that is found out, so the distribution is the same as if each
//! one were searched first. Once one has turned out to have no completion, the step
//! searches each further one first.
//!
//! Where the tries of a step use up the work of the call, the values of the earlier
//! steps stay, and the step takes a solution that the search finds with them, which
//! is legal but not drawn with the probabilities asked for.

use std::borrow::Cow;

use crate::budget::{Budget, FINAL_LIMIT, GUIDED_FIRST_LIMIT, RANDOM_SEARCH_LIMIT, SEARCH_SHARE};
use crate::guided;
use crate::model::{BlockId, Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::plan::Plan;
use crate::plan::split::{Outcome, Split};
use crate::prepare::{FirstStep, GroupPlan, Ready};
use crate::random::Choose;
use crate::request::{Request, Value};
use crate::rules::Domain;
use crate::search::{Found, keep_of, search, search_random};
use crate::solver::Approximation;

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

/// The failures of a step after which the search is asked whether there is a solution
/// at all: enough that a step which has one rarely asks, few enough that one without
/// does not use up the work.
const MISSES: u32 = 8;

/// How drawing a group ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Drawn {
    Done,
    /// Proved: there is no solution.
    NoSolution,
    /// The work ran out.
    OutOfWork,
}

/// What drawing the groups of a call works on. What only asks whether values can be
/// taken draws nothing and is there for every `C`, so that preparing a call, which
/// has `()`, cannot take random words.
pub(crate) struct Drawing<'a, C> {
    pub(crate) model: &'a Model,
    /// [`heights`] of the call.
    pub(crate) heights: &'a [usize],
    pub(crate) inexact: Approximation,
    pub(crate) choose: C,
    pub(crate) work: Budget,
    pub(crate) buffer: &'a mut [Option<u64>],
    /// One value per variable of the model, which drawing writes.
    pub(crate) solution: &'a mut [u64],
}

impl<C: Choose> Drawing<'_, C> {
    /// Writes into the solution a value for each variable of a prepared component.
    pub(crate) fn component(&mut self, open: &Ready) -> Drawn {
        for &(number, value) in &open.decided {
            self.solution[number] = value;
        }
        // The solutions are the combinations of one solution of each group, so
        // drawing each group on its own keeps the distribution.
        for plan in &open.groups {
            let drawn = self.planned_group(&open.narrowed, plan);
            if drawn != Drawn::Done {
                return drawn;
            }
        }
        Drawn::Done
    }

    /// Writes into the solution values for the variables of one group of a prepared
    /// component, narrowed to `state`.
    pub(crate) fn planned_group(&mut self, state: &Narrowed, plan: &GroupPlan) -> Drawn {
        match plan {
            GroupPlan::Plain(plan, group) => self.planned(state, group, plan),
            GroupPlan::Split(split, group) => self.split_draw(state, group, split),
            GroupPlan::Approximate(group, descents) => {
                self.approximate_draw(state, group, *descents)
            }
            GroupPlan::Stepped(group, first) => self.group(state, group, first),
        }
    }

    /// The variables of the next step of `group`, and the later steps. `first` is
    /// what preparing has worked out for this `state`.
    fn steps(&mut self, state: &Narrowed, group: &Group, first: &FirstStep) -> Drawn {
        let (checks, rest) = self.split_step(state, group);
        // Preparing has made the plan of the first step.
        let made;
        let (plan, split) = match first {
            FirstStep::Plan(plan, split) => (&**plan, split.as_deref()),
            _ => {
                let Some(plan) = Plan::new(self.model, state, &checks) else {
                    return Drawn::NoSolution;
                };
                made = plan;
                (&made, None)
            }
        };
        if rest.is_empty() {
            return self.planned(state, group, plan);
        }
        let (mut failures, mut search_first) = (0, false);
        loop {
            let next = match split {
                Some(split) => {
                    let found = split.attempt(
                        self.model,
                        self.buffer,
                        &mut self.choose,
                        self.solution,
                        &mut self.work,
                    );
                    found.ok().and_then(|()| {
                        self.completion(state, plan.variables(), &rest, search_first)
                    })
                }
                None => self.candidate(state, plan, &rest, search_first),
            };
            if let Some(next) = next {
                match self.next_steps(&next, &rest) {
                    // The values just drawn cannot be completed after all.
                    Drawn::NoSolution => search_first = true,
                    Drawn::Done => return Drawn::Done,
                    Drawn::OutOfWork => return Drawn::OutOfWork,
                }
            }
            failures += 1;
            if failures == MISSES && self.has_none(state, &group.variables) {
                return Drawn::NoSolution;
            }
            if self.work.is_spent() {
                return self.give_up(state, group);
            }
        }
    }

    /// One try of a step: the narrowing with the values it drew for the variables of
    /// `plan`, if the try did not miss and narrowing does not rule them out, nor, with
    /// `search_first`, the search of a completion in `rest`.
    fn candidate(
        &mut self,
        state: &Narrowed,
        plan: &Plan,
        rest: &[Expr],
        search_first: bool,
    ) -> Option<Narrowed> {
        let found = plan.attempt(self.model, self.buffer, &mut self.choose);
        self.work.spend(plan.cost());
        if !found {
            return None;
        }
        self.take(plan);
        self.completion(state, plan.variables(), rest, search_first)
    }

    /// The narrowing with the values that the solution has for `variables`, unless
    /// narrowing rules them out, or, with `search_first`, the search of a completion
    /// in `rest`.
    fn completion(
        &mut self,
        state: &Narrowed,
        variables: &[Expr],
        rest: &[Expr],
        search_first: bool,
    ) -> Option<Narrowed> {
        let mut next = state.clone();
        let (model, solution) = (self.model, &*self.solution);
        let drawn = variables.iter().map(|&v| {
            let value = solution[number(model, v)];
            (v, Domain::only(model.width(v), Some(value)))
        });
        next.require_each(model, drawn, &mut self.work)?;
        (!search_first || !self.has_none(&next, rest)).then_some(next)
    }

    /// Writes into the solution the values that a try of `plan` drew.
    fn take(&mut self, plan: &Plan) {
        for (&variable, value) in plan.variables().iter().zip(plan.values(self.buffer)) {
            self.solution[number(self.model, variable)] = value;
        }
    }

    /// The steps after one that left `state`, over the variables `rest`.
    fn next_steps(&mut self, state: &Narrowed, rest: &[Expr]) -> Drawn {
        self.take_decided(state, rest);
        for group in self.groups_of(state, rest) {
            let drawn = self.steps(state, &group, &FirstStep::None);
            if drawn != Drawn::Done {
                return drawn;
            }
        }
        Drawn::Done
    }

    /// Writes into the solution the values that `state` leaves only one of, for the
    /// variables of `rest`.
    fn take_decided(&mut self, state: &Narrowed, rest: &[Expr]) {
        for &variable in rest {
            if let Some(Some(only)) = state.decided(variable) {
                self.solution[number(self.model, variable)] = only;
            }
        }
    }

    /// The groups of `state` over the variables `rest`; what is left may have fallen
    /// apart into independent ones.
    fn groups_of(&self, state: &Narrowed, rest: &[Expr]) -> Vec<Group> {
        let mut groups = state.groups(self.model);
        keep_of(&mut groups, rest);
        groups
    }

    /// The draw of `group` in one step, with its plan.
    fn planned(&mut self, state: &Narrowed, group: &Group, plan: &Plan) -> Drawn {
        let (mut missed, mut searched) = (0, false);
        loop {
            let found = plan.attempt(self.model, self.buffer, &mut self.choose);
            self.work.spend(plan.cost());
            if found {
                break;
            }
            // A search is made once the misses have cost as much as it may, so that it
            // at most doubles the work.
            missed += plan.cost();
            if !searched && missed >= SEARCH_SHARE {
                searched = true;
                if self.has_none(state, &group.variables) {
                    return Drawn::NoSolution;
                }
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

    /// Writes into the solution values for the variables of `group`, one of
    /// `state.groups(model)`, in the steps that the orderings give.
    fn group(&mut self, state: &Narrowed, group: &Group, first: &FirstStep) -> Drawn {
        match self.steps(state, group, first) {
            // A step found neither a solution for the values of the earlier ones nor
            // a proof that there is none, so as a last resort those are given up.
            Drawn::OutOfWork => self
                .all_at_once(state, group)
                .unwrap_or_else(|| self.give_up(state, group)),
            drawn => drawn,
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
        // Where an order makes values hard to complete, drawing without it is by
        // far the cheapest way to a solution.
        if is_ordered(self.model, self.heights, group)
            && let Some(drawn) = self.all_at_once(state, group)
        {
            return drawn;
        }
        self.approximate_draw(state, group, true)
    }

    /// A solution of `group` drawn in one step, without its orderings and weights and
    /// so marked as approximate; `None` if a few tries find none.
    fn all_at_once(&mut self, state: &Narrowed, group: &Group) -> Option<Drawn> {
        let plan = Plan::new(self.model, state, group)?;
        let mut budget = Budget::new(SEARCH_SHARE);
        while !budget.is_spent() {
            budget.spend(plan.cost());
            if plan.attempt(self.model, self.buffer, &mut self.choose) {
                self.work.spend(budget.used());
                self.take(&plan);
                self.inexact.mark(Approximation::GAVE_UP);
                return Some(Drawn::Done);
            }
        }
        self.work.spend(budget.used());
        None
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
                self.inexact.mark(Approximation::GAVE_UP);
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
}

impl<C> Drawing<'_, C> {
    /// What a draw of the variables of `group` that are solved next checks, and the
    /// variables of the later steps.
    pub(crate) fn split_step<'g>(
        &self,
        state: &Narrowed,
        group: &'g Group,
    ) -> (Cow<'g, Group>, Vec<Expr>) {
        let top = group.variables.iter().map(|&v| self.height(v)).max();
        let (step, rest): (Vec<Expr>, Vec<Expr>) = group
            .variables
            .iter()
            .partition(|&&v| Some(self.height(v)) == top);
        let checks = if rest.is_empty() {
            Cow::Borrowed(group)
        } else {
            Cow::Owned(step_group(self.model, state, group, step))
        };
        (checks, rest)
    }

    fn height(&self, variable: Expr) -> usize {
        height(self.model, self.heights, variable)
    }

    /// Whether it is proved that the groups of `variables` have no solution.
    fn has_none(&mut self, state: &Narrowed, variables: &[Expr]) -> bool {
        matches!(self.search(state, variables), Found::None)
    }

    /// The search, with its share of the work of the call.
    fn search(&mut self, state: &Narrowed, variables: &[Expr]) -> Found {
        let model = self.model;
        self.work.share(SEARCH_SHARE, |budget| {
            search(model, state, variables, budget)
        })
    }
}

/// The height of a variable, of [`heights`].
fn height(model: &Model, heights: &[usize], variable: Expr) -> usize {
    heights.get(number(model, variable)).copied().unwrap_or(0)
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

/// The split of the first step of a group that orderings and no distribution solve
/// in steps, of `state`, if `plan`, the plan of what the step `checks`, hits too
/// rarely.
pub(crate) fn split_first(
    model: &Model,
    state: &Narrowed,
    checks: &Group,
    plan: &Plan,
    budget: &mut Budget,
    buffers: (&mut [Option<u64>], &mut [u64]),
) -> Option<Split> {
    if checks.unsettled.is_empty() {
        return None;
    }
    match Split::of(model, state, checks, plan, budget, step_box, buffers) {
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
