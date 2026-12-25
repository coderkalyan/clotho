// SPDX-License-Identifier: MIT

//! Solving a group of variables in steps, for `solve ... before` (18.5.9).
//!
//! Orderings change probabilities, never which values are legal nor whether a call
//! succeeds. Each variable is solved as late as the orderings allow: its step is
//! given by the length of the longest chain of variables that have to come after it,
//! the longest first. So unordered variables are solved in the last step.
//!
//! In a step, with the values of the earlier ones fixed, every tuple of values of the
//! step's variables that some solution has is equally likely, whatever the number of
//! solutions with it. A try draws the tuple with a [`Plan`] over the step's variables
//! and the checks that only they take part in, so that each tuple that passes them
//! comes out with probability `1 / U`; narrowing and the plan lose no tuple that a
//! solution has. The tuple is taken only if it can be completed, which is a fact
//! about the tuple and not about the random words, so the tuples that can all keep
//! the same probability. The last step is a plain draw of what is left, and a try of
//! it that misses repeats that step alone.
//!
//! A distribution (18.5.3) is a further decision, taken when the step that its
//! expression is complete in comes: an item by weight and a value of it, each taken
//! only if the choices so far can be completed. Under a condition that is not decided,
//! the condition first gets its value from a draw without the distributions, so they
//! do not change how often it holds.
//!
//! A tuple is rejected only with a proof that it cannot be completed: narrowing
//! empties a set, or an exhaustive search over halves of the sets finds nothing. If
//! the search runs out of work, the tuple is kept. A later step then either succeeds,
//! which shows that it could be completed, or runs out of work too.

use std::borrow::Cow;

use crate::dist::{self, Choice, Item, value_of};
use crate::draw::Plan;
use crate::model::{BlockId, Expr, Model, Node};
use crate::narrow::{Group, Narrowed, Work};
use crate::prepare::First;
use crate::random::Choose;
use crate::request::{Request, Value};
use crate::rules::{Domain, Possibility};
use crate::set::Set;

/// The most [`Work`] one search for a completion spends.
const SEARCH_LIMIT: u64 = 20_000;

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
    OutOfWork,
}

/// What drawing the groups of a call works on.
pub(crate) struct Drawing<'a, C: Choose> {
    pub(crate) model: &'a Model,
    /// [`heights`] of the call.
    pub(crate) heights: &'a [usize],
    /// The distributions of the call.
    pub(crate) choices: &'a [Choice],
    /// Set when a draw may not have the probabilities that the call asks for.
    pub(crate) approximate: bool,
    /// What the step was before the distributions made their choices, while more of
    /// them are to make theirs.
    pub(crate) unchosen: Option<Narrowed>,
    /// What is worked out for the first step, and the state it holds for.
    pub(crate) first: Option<(&'a Narrowed, &'a First)>,
    pub(crate) choose: C,
    pub(crate) work: Work,
    pub(crate) buffer: &'a mut [Option<u64>],
    /// One value per variable of the model, which drawing writes.
    pub(crate) solution: &'a mut [u64],
}

impl<C: Choose> Drawing<'_, C> {
    /// Writes into the solution values for the variables of `group`, one of
    /// `narrowed.groups(model)`, in the steps that the orderings give.
    pub(crate) fn steps(&mut self, narrowed: &Narrowed, group: &Group) -> Drawn {
        if let Some(choice) = self.due(narrowed, group) {
            return self.weighted(narrowed, group, choice);
        }
        if !is_ordered(self.model, self.heights, group) {
            return self.plain(narrowed, group);
        }
        let height_of = |v: Expr| height(self.model, self.heights, v);
        let top = group.variables.iter().map(|&v| height_of(v)).max();
        let (step, rest): (Vec<Expr>, Vec<Expr>) = group
            .variables
            .iter()
            .partition(|&&v| Some(height_of(v)) == top);
        let checks = step_group(self.model, narrowed, group, step);
        let Some(plan) = Plan::new(self.model, narrowed, &checks) else {
            return Drawn::NoSolution;
        };
        self.work.spend(plan.build_cost());
        loop {
            if let Some(next) = self.candidate(narrowed, &plan, &rest) {
                // What a later step cannot have after this one is what orderings ask.
                let unchosen = self.unchosen.take();
                let drawn = self.remaining(&next, &rest);
                self.unchosen = unchosen;
                match drawn {
                    // The values just drawn cannot be completed after all.
                    Drawn::NoSolution => {}
                    Drawn::Done => {
                        for (&variable, value) in
                            plan.variables().iter().zip(plan.values(self.buffer))
                        {
                            self.solution[number(self.model, variable)] = value;
                        }
                        // A later step has used the buffer, so read them from the
                        // narrowing instead.
                        self.write_decided(&next, plan.variables());
                        return Drawn::Done;
                    }
                    Drawn::OutOfWork => return Drawn::OutOfWork,
                }
            }
            if self.work.is_spent() {
                return Drawn::OutOfWork;
            }
        }
    }

    /// The height of the step in which all of `variables` have been solved.
    fn last(&self, variables: &[usize]) -> Option<usize> {
        let heights = variables
            .iter()
            .map(|&v| self.heights.get(v).copied().unwrap_or(0));
        heights.min()
    }

    /// Whether the weights of `choice` are still to act on `group`.
    fn is_open(&self, narrowed: &Narrowed, group: &Group, choice: &Choice) -> bool {
        touches(self.model, choice, group)
            && narrowed.decided(choice.expr).is_none()
            && choice
                .guard
                .is_none_or(|guard| narrowed.decided(guard) != Some(Some(0)))
    }

    /// Whether `choice` acts in the step of `group` that comes next: its expression
    /// is complete there.
    pub(crate) fn is_due(&self, narrowed: &Narrowed, group: &Group, choice: &Choice) -> bool {
        let top = (group.variables.iter())
            .map(|&v| height(self.model, self.heights, v))
            .max();
        self.is_open(narrowed, group, choice) && self.last(&choice.variables) >= top
    }

    /// The first distribution to decide before anything else of `group` is drawn.
    pub(crate) fn due<'c>(&self, narrowed: &Narrowed, group: &Group) -> Option<&'c Choice>
    where
        Self: 'c,
    {
        let choices = self.choices;
        choices
            .iter()
            .find(|choice| self.is_due(narrowed, group, choice))
    }

    /// Gives the condition, bounds and weights of a distribution their values, or
    /// chooses its item and value, and draws the rest of the group.
    fn weighted(&mut self, narrowed: &Narrowed, group: &Group, choice: &Choice) -> Drawn {
        let parts = choice.guard.iter().chain(&choice.random);
        if parts.into_iter().any(|&p| narrowed.decided(p).is_none()) {
            return self.settle_parts(narrowed, group, choice);
        }
        let others: Vec<&Choice> = self
            .choices
            .iter()
            .filter(|c| c.constraint != choice.constraint && self.is_due(narrowed, group, c))
            .collect();
        if !others.is_empty() && self.unchosen.is_none() {
            // Their conditions, bounds and weights first.
            if let Some(other) = others.iter().find(|other| {
                let mut parts = other.guard.iter().chain(&other.random);
                parts.any(|&p| narrowed.decided(p).is_none())
            }) {
                return self.settle_parts(narrowed, group, other);
            }
            let dists: Vec<&Choice> = std::iter::once(choice)
                .chain(others.iter().copied())
                .collect();
            if let Some(drawn) = self.fitted(narrowed, group, &dists) {
                return drawn;
            }
        }
        let weighted = self.items_of(narrowed, choice);
        let first = self.unchosen.is_none() && !others.is_empty();
        if first {
            self.unchosen = Some(narrowed.clone());
        }
        let drawn = self.choose_value(narrowed, group, choice, &weighted);
        if first {
            self.unchosen = None;
        }
        drawn
    }

    /// The items of `choice`, whose condition, bounds and weights have values.
    pub(crate) fn items_of<'c>(
        &mut self,
        narrowed: &Narrowed,
        choice: &'c Choice,
    ) -> Cow<'c, [Item]> {
        let model = self.model;
        match &choice.items {
            Some(items) => Cow::Borrowed(items),
            None => {
                let value = |expr: Expr| {
                    let value = if choice.random.contains(&expr) {
                        narrowed.decided(expr).flatten()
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

    /// Marks the call if the choices that led from the step before them to `next`
    /// have left an item of a later distribution without a value that it had then.
    /// `narrowed` is the step before the choice of `choice`.
    fn mark_exclusions(
        &mut self,
        narrowed: &Narrowed,
        next: &Narrowed,
        group: &Group,
        choice: &Choice,
    ) {
        let Some(before) = self.unchosen.take() else {
            return;
        };
        let choices = self.choices;
        for other in choices {
            let later = other.constraint != choice.constraint
                && self.is_due(&before, group, other)
                && self.is_due(narrowed, group, other);
            if !later || self.approximate {
                continue;
            }
            for item in self.items_of(&before, other).iter() {
                let mut possible = |narrowed: &Narrowed| {
                    let values = &narrowed.domain(other.expr).values;
                    let set = values.intersect_ranges(&item.ranges);
                    !set.is_empty()
                        && self
                            .restricted(narrowed, group, other.expr, &Domain::defined(set))
                            .is_some()
                };
                if !possible(next) && possible(&before) {
                    self.approximate = true;
                    break;
                }
            }
        }
        self.unchosen = Some(before);
    }

    /// Chooses an item of a distribution and a value of it, and draws the rest of the
    /// group.
    fn choose_value(
        &mut self,
        narrowed: &Narrowed,
        group: &Group,
        choice: &Choice,
        weighted: &[Item],
    ) -> Drawn {
        let model = self.model;
        let width = model.width(choice.expr);
        let mut items: Vec<usize> = (0..weighted.len()).collect();
        while !items.is_empty() {
            let weights = items.iter().map(|&item| weighted[item].weight);
            let picked = pick(&mut self.choose, weights);
            let ranges = &weighted[items[picked]].ranges;
            let values = &narrowed.domain(choice.expr).values;
            let set = values.intersect_ranges(ranges);
            let found = self
                .first
                .filter(|&(state, _)| std::ptr::eq(state, narrowed))
                .and_then(|(_, first)| first.item(choice.constraint, items[picked]));
            let possible = match found {
                Some((possible, work)) => {
                    self.work.spend(work);
                    possible
                }
                None => {
                    !set.is_empty()
                        && self
                            .restricted(narrowed, group, choice.expr, &Domain::defined(set.clone()))
                            .is_some()
                }
            };
            if !possible {
                items.remove(picked);
                if self.work.is_spent() {
                    return Drawn::OutOfWork;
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
                if listed && let Some(next) = self.restricted(narrowed, group, choice.expr, &only) {
                    self.mark_exclusions(narrowed, &next, group, choice);
                    match self.remaining(&next, &group.variables) {
                        Drawn::NoSolution => {}
                        drawn => return drawn,
                    }
                }
                self.work.spend(1);
                if self.work.is_spent() {
                    return Drawn::OutOfWork;
                }
            }
        }
        Drawn::NoSolution
    }

    /// Draws a solution without the distributions and keeps of it the values of the
    /// condition, bounds and weights of `choice`, which then weighs for those values.
    ///
    /// Weights act only if these are settled where the expression is. So if some of
    /// them are solved after it, they are kept only if the value drawn for the
    /// expression fixes them, with the condition holding; otherwise that value
    /// stands, and the distribution has only said that it is a legal one.
    fn settle_parts(&mut self, narrowed: &Narrowed, group: &Group, choice: &Choice) -> Drawn {
        let model = self.model;
        let choices = std::mem::take(&mut self.choices);
        let drawn = self.steps(narrowed, group);
        self.choices = choices;
        if drawn != Drawn::Done {
            return drawn;
        }
        let parts: Vec<Expr> = choice.guard.iter().chain(&choice.random).copied().collect();
        let drawn: Vec<_> = parts
            .iter()
            .map(|&part| value_of(model, part, self.solution))
            .collect();
        let variables = choice
            .guard_variables
            .iter()
            .chain(&choice.random_variables);
        let after = variables
            .map(|&v| self.heights.get(v).copied().unwrap_or(0))
            .min();
        let values = if after >= self.last(&choice.variables) {
            drawn
        } else {
            let value = value_of(model, choice.expr, self.solution);
            let only = Domain::only(model.width(choice.expr), value);
            let Some(fixed) = self.restricted(narrowed, group, choice.expr, &only) else {
                return Drawn::NoSolution;
            };
            // Under a condition that the value drawn has as false, there is nothing
            // to weigh.
            let holds = choice
                .guard
                .is_none_or(|guard| value_of(model, guard, self.solution) == Some(1));
            let settled = holds
                && parts.iter().zip(&drawn).all(|(&part, &value)| {
                    let found = self.is_fixed(&fixed, group, part, value);
                    // The weights would act if the part were fixed.
                    self.approximate |= found.is_none();
                    found == Some(true)
                });
            if !settled {
                return self.remaining(&fixed, &group.variables);
            }
            drawn
        };
        let mut next = narrowed.clone();
        for (part, value) in parts.into_iter().zip(values) {
            let only = Domain::only(model.width(part), value);
            match self.restricted(&next, group, part, &only) {
                Some(restricted) => next = restricted,
                None => return Drawn::NoSolution,
            }
        }
        self.remaining(&next, &group.variables)
    }

    /// Whether no completion of `narrowed` has another value of `part` than `value`,
    /// so that it is fixed; `None` if that is not decided.
    fn is_fixed(
        &mut self,
        narrowed: &Narrowed,
        group: &Group,
        part: Expr,
        value: Possibility,
    ) -> Option<bool> {
        if narrowed.decided(part).is_some() {
            return Some(true);
        }
        let domain = narrowed.domain(part);
        let other = Domain::defined(match value {
            Some(value) => domain.values.without(value),
            None => domain.values.clone(),
        });
        let mut next = narrowed.clone();
        if next
            .require(self.model, part, &other, &mut self.work)
            .is_none()
        {
            return Some(true);
        }
        let stop = self.work.used().saturating_add(SEARCH_LIMIT);
        completable(self.model, &next, &group.variables, stop, &mut self.work).map(|found| !found)
    }

    /// Whether `narrowed` has a solution of `group`; `None` if that is not decided.
    pub(crate) fn completion(&mut self, narrowed: &Narrowed, group: &Group) -> Option<bool> {
        let stop = self.work.used().saturating_add(SEARCH_LIMIT);
        completable(self.model, narrowed, &group.variables, stop, &mut self.work)
    }

    /// `narrowed` with `expr` restricted to `allowed`, unless that is proved to leave
    /// `group` without a solution.
    pub(crate) fn restricted(
        &mut self,
        narrowed: &Narrowed,
        group: &Group,
        expr: Expr,
        allowed: &Domain,
    ) -> Option<Narrowed> {
        let mut next = narrowed.clone();
        next.require(self.model, expr, allowed, &mut self.work)?;
        let stop = self.work.used().saturating_add(SEARCH_LIMIT);
        let completion = completable(self.model, &next, &group.variables, stop, &mut self.work);
        (completion != Some(false)).then_some(next)
    }

    /// One try of a step: the narrowing with the values it drew for the variables of
    /// `plan`, if the try did not miss and they are not proved to have no completion
    /// in `rest`.
    pub(crate) fn candidate(
        &mut self,
        narrowed: &Narrowed,
        plan: &Plan,
        rest: &[Expr],
    ) -> Option<Narrowed> {
        let found = plan.attempt(self.model, self.buffer, &mut self.choose);
        self.work.spend(plan.cost());
        if !found {
            return None;
        }
        let mut next = narrowed.clone();
        for (&variable, value) in plan.variables().iter().zip(plan.values(self.buffer)) {
            let only = Domain::only(self.model.width(variable), Some(value));
            next.require(self.model, variable, &only, &mut self.work)?;
        }
        let stop = self.work.used().saturating_add(SEARCH_LIMIT);
        let completion = completable(self.model, &next, rest, stop, &mut self.work);
        (completion != Some(false)).then_some(next)
    }

    /// The steps after one that left `narrowed`, over the variables `rest`.
    pub(crate) fn remaining(&mut self, narrowed: &Narrowed, rest: &[Expr]) -> Drawn {
        self.write_decided(narrowed, rest);
        // What is left may have fallen apart into independent groups.
        let mut groups = narrowed.linked_groups(self.model, &links(self.choices));
        keep_of(&mut groups, rest);
        for group in groups {
            let drawn = self.steps(narrowed, &group);
            if drawn != Drawn::Done {
                return drawn;
            }
        }
        Drawn::Done
    }

    /// The draw of a group in one step.
    pub(crate) fn plain(&mut self, narrowed: &Narrowed, group: &Group) -> Drawn {
        let Some(plan) = Plan::new(self.model, narrowed, group) else {
            return Drawn::NoSolution;
        };
        self.planned(&plan)
    }

    /// The draw of the group that `plan` is for, in one step.
    pub(crate) fn planned(&mut self, plan: &Plan) -> Drawn {
        self.work.spend(plan.build_cost());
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
        for (&variable, value) in plan.variables().iter().zip(plan.values(self.buffer)) {
            self.solution[number(self.model, variable)] = value;
        }
        Drawn::Done
    }

    /// Writes the values of those of `variables` that have one possibility.
    fn write_decided(&mut self, narrowed: &Narrowed, variables: &[Expr]) {
        for &variable in variables {
            if let Some(Some(only)) = narrowed.decided(variable) {
                self.solution[number(self.model, variable)] = only;
            }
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

/// The groups of `narrowed` that are made of some of `variables`, which are
/// ascending and include every variable of a group that they include one of.
fn groups_of(model: &Model, narrowed: &Narrowed, variables: &[Expr]) -> Vec<Group> {
    let mut groups = narrowed.groups(model);
    keep_of(&mut groups, variables);
    groups
}

fn keep_of(groups: &mut Vec<Group>, variables: &[Expr]) {
    groups.retain(|group| {
        let first = group.variables[0].index();
        variables
            .binary_search_by_key(&first, |v| v.index())
            .is_ok()
    });
}

/// What the distributions connect: the variables of an expression with each other and
/// with those of its condition.
pub(crate) fn links(choices: &[Choice]) -> Vec<(Expr, Option<Expr>)> {
    let links = choices.iter().flat_map(|choice| {
        let random = choice.random.iter().map(|&part| (choice.expr, Some(part)));
        std::iter::once((choice.expr, choice.guard)).chain(random)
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

/// Whether giving each variable of `group` in turn the least value it has left ends
/// in a solution. This finds one at once where the constraints leave much room, and
/// says nothing otherwise.
fn least_values(model: &Model, narrowed: &Narrowed, group: &Group, work: &mut Work) -> bool {
    let mut next = narrowed.clone();
    group.variables.iter().all(|&variable| {
        if next.decided(variable).is_some() {
            return true;
        }
        let least = next.domain(variable).values.min();
        let only = Domain::only(model.width(variable), least);
        next.require(model, variable, &only, work).is_some()
    })
}

/// Whether the groups of `narrowed` over `variables` have a solution: `None` if the
/// search for one reaches `stop` units of work first.
///
/// A group without unsettled nodes has one. Otherwise one of its variables is
/// restricted to each half of its set in turn, so `false` is a proof.
pub(crate) fn completable(
    model: &Model,
    narrowed: &Narrowed,
    variables: &[Expr],
    stop: u64,
    work: &mut Work,
) -> Option<bool> {
    for group in groups_of(model, narrowed, variables) {
        if group.unsettled.is_empty() {
            continue;
        }
        if work.used() >= stop || work.is_spent() {
            return None;
        }
        if least_values(model, narrowed, &group, work) {
            continue;
        }
        // The search itself costs something even where narrowing does nothing.
        work.spend(1 + group.evaluated.len() as u64 / 16);
        let values = |v: Expr| &narrowed.domain(v).values;
        let variable = *group
            .variables
            .iter()
            .min_by_key(|&&v| values(v).count())
            .expect("a variable");
        let set = values(variable);
        let width = model.width(variable);
        let (low, high) = (set.min().expect("a value"), set.max().expect("a value"));
        let middle = low + (high - low) / 2;
        let mut found = Some(false);
        for (from, to) in [(low, middle), (middle + 1, high)] {
            let half = Domain::defined(set.intersect(&Set::range(width, from, to)));
            let mut next = narrowed.clone();
            if next.require(model, variable, &half, work).is_none() {
                continue;
            }
            match completable(model, &next, &group.variables, stop, work) {
                Some(true) => {
                    found = Some(true);
                    break;
                }
                Some(false) => {}
                None => found = None,
            }
        }
        if found != Some(true) {
            return found;
        }
    }
    Some(true)
}

#[cfg(test)]
mod tests;
