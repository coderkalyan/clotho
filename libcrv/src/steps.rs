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
//! A tuple is rejected only with a proof that it cannot be completed: narrowing
//! empties a set, or an exhaustive search over halves of the sets finds nothing. If
//! the search runs out of work, the tuple is kept. A later step then either succeeds,
//! which shows that it could be completed, or runs out of work too.

use crate::draw::Plan;
use crate::model::{BlockId, Expr, Model, Node};
use crate::narrow::{Group, Narrowed, Work};
use crate::random::Choose;
use crate::request::{Request, Value};
use crate::rules::Domain;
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
                match self.remaining(&next, &rest) {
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
    fn remaining(&mut self, narrowed: &Narrowed, rest: &[Expr]) -> Drawn {
        self.write_decided(narrowed, rest);
        // What is left may have fallen apart into independent groups.
        for group in groups_of(self.model, narrowed, rest) {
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
    groups.retain(|group| {
        let first = group.variables[0].index();
        variables
            .binary_search_by_key(&first, |v| v.index())
            .is_ok()
    });
    groups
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
