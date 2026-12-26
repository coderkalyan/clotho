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
use std::sync::OnceLock;

use crate::budget::{Budget, FINAL_LIMIT, GUIDED_FIRST_LIMIT, RANDOM_SEARCH_LIMIT, SEARCH_SHARE};
use crate::dist::{self, Choice, Item, value_with};
use crate::guided;
use crate::model::{BlockId, Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::plan::split::{Outcome, Split};
use crate::plan::{Plan, count_of, member};
use crate::prepare::{AfterValue, FirstStep, GroupPlan, Ready};
use crate::random::Choose;
use crate::request::{Request, Value};
use crate::rules::{Domain, Possibility};
use crate::search::{Found, keep_of, search, search_random};
use crate::set::Range;
use crate::solver::Approximation;

/// The orderings that count in a call as a graph: those of the enabled blocks in which
/// a variable is random on either side (18.5.9, 18.8, 18.9). So a variable that is not
/// random passes no order on: with `a` before `b` before `c` and `b` not random, `a`
/// and `c` are not ordered. The nodes are the variables, by number, and then one node
/// per ordering, with edges from each of its variables that come before it and to
/// each that come after, so that the edges are as many as the variables listed.
struct Orderings {
    successors: Vec<Vec<usize>>,
    /// The block of each ordering node, in the order of the nodes.
    blocks: Vec<BlockId>,
}

fn orderings(model: &Model, request: Request) -> Orderings {
    let random = |number: &&u32| request.values[**number as usize] == Value::Random;
    let count = model.variables().len();
    let mut successors = vec![Vec::new(); count];
    let mut blocks = Vec::new();
    for ordering in model.orderings() {
        if !request.enabled[ordering.block.index()] {
            continue;
        }
        let mut after = ordering.after.iter().filter(random).peekable();
        let mut before = ordering.before.iter().filter(random).peekable();
        if after.peek().is_none() || before.peek().is_none() {
            continue;
        }
        let node = successors.len();
        successors.push(after.map(|&then| then as usize).collect());
        before.for_each(|&first| successors[first as usize].push(node));
        blocks.push(ordering.block);
    }
    Orderings { successors, blocks }
}

/// For each variable, the length of the longest chain of variables that are to be
/// solved after it; empty if the call has no ordering. The error is the block of an
/// ordering on a cycle.
pub(crate) fn heights(model: &Model, request: Request) -> Result<Vec<usize>, BlockId> {
    if model.orderings().is_empty() {
        return Ok(Vec::new());
    }
    let Orderings { successors, blocks } = orderings(model, request);
    if blocks.is_empty() {
        return Ok(Vec::new());
    }
    let count = model.variables().len();
    let nodes = successors.len();
    let mut heights = vec![0; nodes];
    // The nodes that wait for no height are those whose successors all have one.
    let mut waiting = vec![0; nodes];
    let mut predecessors = vec![Vec::new(); nodes];
    for (first, after) in successors.iter().enumerate() {
        waiting[first] = after.len();
        for &then in after {
            predecessors[then].push(first);
        }
    }
    let mut ready: Vec<usize> = (0..nodes).filter(|&node| waiting[node] == 0).collect();
    while let Some(then) = ready.pop() {
        // A variable comes a step after the ordering node that precedes it, which
        // has the step of the variables before it.
        let step = usize::from(then < count);
        for &first in &predecessors[then] {
            heights[first] = heights[first].max(heights[then] + step);
            waiting[first] -= 1;
            if waiting[first] == 0 {
                ready.push(first);
            }
        }
    }
    let Some(mut at) = waiting.iter().position(|&left| left > 0) else {
        heights.truncate(count);
        return Ok(heights);
    };
    // A node that waits has a successor that waits, so following these from one ends
    // on a cycle.
    let next = |at: usize| {
        let mut after = successors[at].iter().filter(|&&then| waiting[then] > 0);
        *after.next().expect("a successor that waits")
    };
    let mut seen = vec![false; nodes];
    while !std::mem::replace(&mut seen[at], true) {
        at = next(at);
    }
    // Variables and ordering nodes take turns on the cycle.
    if at < count {
        at = next(at);
    }
    Err(blocks[at - count])
}

/// The failures of a step after which the search is asked whether there is a solution
/// at all: enough that a step which has one rarely asks, few enough that one without
/// does not use up the work.
const MISSES: u32 = 8;

/// The most values of an expression that are each tried for whether they fix the
/// inputs of its distribution.
const FIXING_VALUES: u128 = 1024;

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
    pub(crate) inexact: Approximation,
    pub(crate) choose: C,
    pub(crate) work: Budget,
    pub(crate) buffer: &'a mut [Option<u64>],
    /// One value per variable of the model, which drawing writes.
    pub(crate) solution: &'a mut [u64],
    /// The state of the last [`give_up`](Self::give_up), which is only compared: it
    /// is not made again for the same state.
    pub(crate) gave_up: Option<*const Narrowed>,
}

impl<'a, C: Choose> Drawing<'a, C> {
    /// Writes into the solution a value for each variable of a prepared component.
    pub(crate) fn component(&mut self, open: &'a Ready) -> Drawn {
        for &(number, value) in &open.decided {
            self.solution[number] = value;
        }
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
        state: &Narrowed,
        plan: &GroupPlan,
        choices: &[Choice],
    ) -> Drawn {
        match plan {
            GroupPlan::Plain(plan, group) => self.planned(state, group, plan),
            GroupPlan::Split(split, group) => self.split_draw(state, group, split),
            GroupPlan::Approximate(group, descents) => {
                self.approximate_draw(state, group, *descents)
            }
            GroupPlan::Weighted(number, items) => {
                let weights = items.iter().map(|&(weight, _)| weight);
                let (_, values) = &items[pick(&mut self.choose, weights)];
                let index = self.choose.below(count_of(values));
                self.solution[*number] = member(values, index);
                self.work.spend(1);
                Drawn::Done
            }
            GroupPlan::Stepped(group, first) => self.group(state, group, choices, first),
        }
    }

    /// Writes into the solution values for the variables of `group`, one of
    /// `state.groups(model)`, in the steps that the orderings give and with the
    /// weights of `choices`.
    pub(crate) fn group(
        &mut self,
        state: &Narrowed,
        group: &Group,
        choices: &[Choice],
        first: &FirstStep,
    ) -> Drawn {
        let drawn = self.steps(state, group, choices, first);
        if drawn != Drawn::OutOfWork {
            return drawn;
        }
        // A step found neither a solution for the values of the earlier ones nor a
        // proof that there is none, so as a last resort those are given up.
        if self.gave_up == Some(std::ptr::from_ref(state)) {
            // The first step has done so already where it ran out of work. That
            // begins with a draw in one step for an ordered group only.
            let at_once = (!is_ordered(self.model, self.heights, group))
                .then(|| self.all_at_once(state, group))
                .flatten();
            return at_once.unwrap_or(Drawn::OutOfWork);
        }
        self.all_at_once(state, group)
            .unwrap_or_else(|| self.give_up(state, group))
    }

    /// `first` is what preparing has worked out for this `state`.
    fn steps(
        &mut self,
        state: &Narrowed,
        group: &Group,
        choices: &[Choice],
        first: &FirstStep,
    ) -> Drawn {
        let due = self.due(state, group, choices);
        if due.is_empty() {
            return self.tuple(state, group, choices, first);
        }
        let ready = |choice: &Choice| choice.inputs.iter().all(|&p| state.decided(p).is_some());
        let (chosen, waiting): (Vec<&Choice>, Vec<&Choice>) =
            due.iter().copied().partition(|c| ready(c));
        // Whether one is computed from what another chooses, by the expressions.
        let feeds = |from: &Choice, to: &Choice| {
            let inputs = &to.input_variables;
            !std::ptr::eq(from, to)
                && from
                    .variables
                    .iter()
                    .any(|v| inputs.binary_search(v).is_ok())
        };
        // Those that can choose act before the inputs of the others are drawn: what
        // they choose may be what those are computed from, and a distribution that
        // cannot act yet must not fix its expression by an even draw first.
        if !chosen.is_empty() {
            // One that does not feed a waiting one may still be linked with its
            // inputs by constraints, or not: then the order can matter.
            let unrelated = |from: &&Choice| !waiting.iter().any(|to| feeds(from, to));
            if !waiting.is_empty() && chosen.iter().any(unrelated) {
                self.inexact.mark(Approximation::WEIGHTS);
            }
            // One whose condition or weights are computed from its own expression
            // cannot act once another has chosen that.
            let reads_itself = |to: &&Choice| {
                let own = |v: &usize| to.input_variables.binary_search(v).is_ok();
                let chosen_here = |from: &&Choice| {
                    (from.variables.iter()).any(|v| to.variables.binary_search(v).is_ok())
                };
                to.variables.iter().any(own) && chosen.iter().any(chosen_here)
            };
            if waiting.iter().any(reads_itself) {
                self.inexact.mark(Approximation::WEIGHTS);
            }
            // Those on what the condition or weights of another are computed from act
            // before it, also where narrowing has decided these already.
            let fed = |to: &&Choice| chosen.iter().any(|from| feeds(from, to));
            let mut acting: Vec<&Choice> = chosen.iter().copied().filter(|c| !fed(c)).collect();
            if acting.is_empty() {
                self.inexact.mark(Approximation::WEIGHTS);
                acting = chosen;
            }
            return self.values(state, group, choices, &acting, first);
        }
        // One that no other waiting one feeds, if there is such. Without, they use
        // each other's expressions, and no order gives all their weights.
        let unfed = waiting
            .iter()
            .find(|to| !waiting.iter().any(|from| feeds(from, to)));
        if unfed.is_none() {
            self.inexact.mark(Approximation::WEIGHTS);
        }
        self.conditions(state, group, choices, unfed.unwrap_or(&waiting[0]))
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
        let drawn = self.steps(state, group, &[], &FirstStep::None);
        if drawn != Drawn::Done {
            return drawn;
        }
        let value = |solution: &[u64], expr: Expr| {
            value_with(model, expr, solution, |each| state.decided_if_known(each))
        };
        let parts: Vec<(Expr, Possibility)> = (choice.inputs.iter())
            .map(|&part| (part, value(self.solution, part)))
            .collect();
        // Those solved after the expression. The others are chosen with it at the
        // latest, so they have their values when the weights act.
        let step = self.step(state, &choice.variables);
        let (late, early): (Vec<_>, Vec<_>) = parts.into_iter().partition(|&(part, _)| {
            // Only the random ones are there to be solved.
            let mut variables = dist::variables_below(model, &[part]);
            variables.retain(|v| choice.input_variables.binary_search(v).is_ok());
            // One with a single possible value is solved at no step.
            let solved = self.step(state, &variables);
            solved.is_some_and(|solved| Some(solved) < step)
        });
        let mut next = state.clone();
        // Under a condition that the values drawn have as false, the bounds and
        // weights say nothing, and only the condition is kept: keeping them would
        // restrict what they are computed from.
        let off = |guard: Expr| value(self.solution, guard) != Some(1);
        let off = choice.guard().filter(|&guard| off(guard));
        if let Some(&(guard, value)) = early.iter().find(|&&(part, _)| Some(part) == off) {
            let only = Domain::only(model.width(guard), value);
            return match self.required(&next, guard, &only) {
                Some(next) => self.next_steps(&next, &group.variables, choices),
                None => Drawn::NoSolution,
            };
        }
        for &(part, value) in &early {
            // The solution drawn has these values.
            let only = Domain::only(model.width(part), value);
            match self.required(&next, part, &only) {
                Some(required) => next = required,
                None => return Drawn::NoSolution,
            }
        }
        if late.is_empty() {
            return self.next_steps(&next, &group.variables, choices);
        }
        let expr = value(self.solution, choice.expr);
        let only = Domain::only(model.width(choice.expr), expr);
        let Some(mut fixed) = self.required(state, choice.expr, &only) else {
            return Drawn::NoSolution;
        };
        // A condition that was drawn with the expression stays as drawn, or drawing
        // it again would take some of the cases in which it holds for others.
        let drawn = early
            .iter()
            .find(|&&(part, _)| Some(part) == choice.guard());
        if let Some(&(guard, value)) = drawn {
            let only = Domain::only(model.width(guard), value);
            let Some(required) = self.required(&fixed, guard, &only) else {
                return Drawn::NoSolution;
            };
            fixed = required;
        }
        // Under a condition that the value drawn has as false, there is nothing to
        // weigh.
        let holds = choice
            .guard()
            .is_none_or(|guard| value(self.solution, guard) == Some(1));
        let (inputs, drawn): (Vec<Expr>, Vec<Possibility>) = late.iter().copied().unzip();
        if !holds || self.all_fixed(&fixed, group, &inputs, &drawn) != Some(true) {
            return self.next_steps(&fixed, &group.variables, choices);
        }
        // The weights act among the values that fix the inputs as drawn, and the
        // others keep the share that the draw gave them.
        let before = next.clone();
        for &(part, value) in &late {
            let only = Domain::only(model.width(part), value);
            match self.required(&next, part, &only) {
                Some(required) => next = required,
                None => return Drawn::NoSolution,
            }
        }
        match self.fixing(&before, &next, group, choice.expr, &inputs, &drawn) {
            Some(next) => self.next_steps(&next, &group.variables, choices),
            None => Drawn::NoSolution,
        }
    }

    /// `next`, which is `state` with `inputs` at `drawn`, with `expr` restricted to
    /// the values that fix them so. `None`: there are none.
    fn fixing(
        &mut self,
        state: &Narrowed,
        next: &Narrowed,
        group: &Group,
        expr: Expr,
        inputs: &[Expr],
        drawn: &[Possibility],
    ) -> Option<Narrowed> {
        let left = next.domain(expr).clone();
        let mut among = state.clone();
        among.require(self.model, expr, &left, &mut self.work)?;
        if self.all_fixed(&among, group, inputs, drawn) == Some(true) {
            return Some(next.clone());
        }
        if left.values.count() > FIXING_VALUES {
            self.inexact.mark(Approximation::WEIGHTS);
            return Some(next.clone());
        }
        let width = self.model.width(expr);
        let mut found = Vec::new();
        for index in 0..left.values.count() as u64 {
            let value = left.values.nth(index);
            let only = Domain::only(width, Some(value));
            let Some((one, _)) = self.restricted(state, group, expr, &only) else {
                continue;
            };
            match self.all_fixed(&one, group, inputs, drawn) {
                Some(true) => found.push(Range {
                    low: value,
                    high: value,
                }),
                Some(false) => {}
                None => self.inexact.mark(Approximation::WEIGHTS),
            }
        }
        let set = left.values.intersect_ranges(&found);
        if set.is_empty() {
            return None;
        }
        let mut next = next.clone();
        next.require(self.model, expr, &Domain::defined(set), &mut self.work)?;
        Some(next)
    }

    /// Chooses the values of the distributions `due`, whose conditions, bounds and
    /// weights have values, and goes on with the later steps.
    fn values(
        &mut self,
        state: &Narrowed,
        group: &Group,
        choices: &[Choice],
        due: &[&Choice],
        first: &FirstStep,
    ) -> Drawn {
        if due.len() > 1
            && let Some(drawn) = self.fitted(state, group, choices, due, first)
        {
            return drawn;
        }
        self.one_after_another(state, state, group, choices, due, first)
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
        first: &FirstStep,
    ) -> Drawn {
        let Some((&choice, later)) = due.split_first() else {
            return self.next_steps(state, &group.variables, choices);
        };
        if !self.is_open(state, group, choice) {
            return self.one_after_another(before, state, group, choices, later, first);
        }
        let weighted = self.items_of(state, choice);
        let width = self.model.width(choice.expr);
        let mut items: Vec<usize> = (0..weighted.len()).collect();
        while !items.is_empty() {
            let weights = items.iter().map(|&item| weighted[item].weight);
            let picked = pick(&mut self.choose, weights);
            let ranges = &weighted[items[picked]].ranges;
            let set = state.domain(choice.expr).values.intersect_ranges(ranges);
            // Whether the item is known to have a value that may be taken.
            let mut proved = false;
            // What preparing has made of the item, if this is its distribution.
            let kept = match first {
                FirstStep::Items(of, taken) if *of == choice.constraint => {
                    Some(&taken[items[picked]])
                }
                _ => None,
            };
            let possible = !set.is_empty()
                && kept.is_none_or(|item| {
                    self.work.spend(item.work);
                    proved = true;
                    item.possible
                });
            if !possible {
                items.remove(picked);
                if self.work.is_spent() {
                    return self.give_up(state, group);
                }
                continue;
            }
            // All values of the item that may be taken are equally likely. An item
            // without one is removed, which leaves the weights of the others.
            let (mut failures, mut search_first) = (0, false);
            loop {
                let index = self.choose.below(set.count());
                let value = set.nth(index);
                // The set can be wider than the ranges.
                let listed = ranges.iter().any(|r| (r.low..=r.high).contains(&value));
                let only = Domain::only(width, Some(value));
                // The value's place in what is kept, if no other choice follows it.
                let place = kept
                    .filter(|_| later.is_empty())
                    .and_then(|item| item.after.get(index as usize));
                let drawn = if !listed {
                    None
                } else if search_first {
                    let found = self.restricted(state, group, choice.expr, &only);
                    found.map(|(next, _)| self.after_choice(before, &next, group, choices, later))
                } else if let Some(place) = place.filter(|_| state.has_room(&self.work)) {
                    self.after_kept(place, state, group, choices, choice.expr, &only)
                } else {
                    let next = self.required(state, choice.expr, &only);
                    next.map(|next| self.after_choice(before, &next, group, choices, later))
                };
                match drawn {
                    Some(Drawn::NoSolution) => search_first = true,
                    Some(drawn) => return drawn,
                    None => {}
                }
                self.work.spend(1);
                if self.work.is_spent() {
                    return self.give_up(state, group);
                }
                failures += 1;
                if !proved && failures == MISSES {
                    proved = true;
                    let all = Domain::defined(set.clone());
                    if self.restricted(state, group, choice.expr, &all).is_none() {
                        break;
                    }
                }
            }
            items.remove(picked);
        }
        Drawn::NoSolution
    }

    /// The rest of [`one_after_another`](Self::one_after_another) once a choice has
    /// led to `next`.
    fn after_choice(
        &mut self,
        before: &Narrowed,
        next: &Narrowed,
        group: &Group,
        choices: &[Choice],
        later: &[&Choice],
    ) -> Drawn {
        let drawn = self.one_after_another(before, next, group, choices, later, &FirstStep::None);
        if drawn == Drawn::Done {
            self.mark_exclusions(before, next, group, later);
        }
        drawn
    }

    /// [`after_choice`](Self::after_choice) of the last choice, the value `only` of
    /// `expr`, from what is kept at `place`, which is filled if it is empty. `None` if
    /// narrowing rules the value out. `state` must [have room](Narrowed::has_room), so
    /// that the call does the same whether the place was filled or not.
    fn after_kept(
        &mut self,
        place: &OnceLock<AfterValue>,
        state: &Narrowed,
        group: &Group,
        choices: &[Choice],
        expr: Expr,
        only: &Domain,
    ) -> Option<Drawn> {
        if let Some(kept) = place.get() {
            self.work.spend(kept.work);
        }
        let kept = place.get_or_init(|| {
            let before = self.work.used();
            let next = self.required(state, expr, only);
            let work = self.work.used() - before;
            let groups = next.as_ref().map_or_else(Vec::new, |next| {
                let groups = self.groups_of(next, &group.variables);
                let planned = groups.into_iter().map(|group| {
                    let (checks, _) = self.split_step(next, &group);
                    let plan = Plan::new(self.model, next, &checks);
                    let first = plan.map_or(FirstStep::None, |plan| {
                        FirstStep::Plan(Box::new(plan), None)
                    });
                    (group, first)
                });
                planned.collect()
            });
            AfterValue {
                state: next,
                groups,
                work,
            }
        });
        let next = kept.state.as_ref()?;
        self.take_decided(next, &group.variables);
        for (group, first) in &kept.groups {
            let drawn = self.steps(next, group, choices, first);
            if drawn != Drawn::Done {
                return Some(drawn);
            }
        }
        Some(Drawn::Done)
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
            if self.inexact.any() || !self.is_open(before, group, other) {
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
                    self.inexact.mark(Approximation::WEIGHTS);
                    break;
                }
            }
        }
    }

    /// The variables of the step that no distribution decides, and the later steps.
    fn tuple(
        &mut self,
        state: &Narrowed,
        group: &Group,
        choices: &[Choice],
        first: &FirstStep,
    ) -> Drawn {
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
                match self.next_steps(&next, &rest, choices) {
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
    pub(crate) fn candidate(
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
    pub(crate) fn next_steps(
        &mut self,
        state: &Narrowed,
        rest: &[Expr],
        choices: &[Choice],
    ) -> Drawn {
        self.take_decided(state, rest);
        for group in self.groups_of(state, rest) {
            let drawn = self.steps(state, &group, choices, &FirstStep::None);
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

    /// Takes for `group` a guided draw, where drawing gives up, and if that finds
    /// none, a solution that the search finds: with random values, or as a last
    /// resort with the least ones, which find one where few values can be taken. The
    /// values that `state` has from earlier steps stay.
    fn give_up(&mut self, state: &Narrowed, group: &Group) -> Drawn {
        if self.work.is_probe() {
            return Drawn::OutOfWork;
        }
        self.gave_up = Some(std::ptr::from_ref(state));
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
    /// so marked as approximate, or the proof that there is none that planning is;
    /// `None` if a few tries find no solution.
    fn all_at_once(&mut self, state: &Narrowed, group: &Group) -> Option<Drawn> {
        let Some(plan) = Plan::new(self.model, state, group) else {
            return Some(Drawn::NoSolution);
        };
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
        self.is_open(state, group, choice) && self.step(state, &choice.variables) >= top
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
                        value_with(model, expr, self.solution, |e| state.decided_if_known(e))
                    };
                    value.expect("a weight or bound has a value")
                };
                let mut items = dist::items(model, choice.constraint, value);
                dist::round(&mut items);
                Cow::Owned(items)
            }
        }
    }

    /// The height of the step in which the last of `variables`, given by number, is
    /// solved; `None` if all have one possible value.
    fn step(&self, state: &Narrowed, variables: &[usize]) -> Option<usize> {
        let open = variables
            .iter()
            .filter(|&&v| state.decided(self.model.variables()[v]).is_none());
        open.map(|&v| self.heights.get(v).copied().unwrap_or(0))
            .min()
    }

    /// Whether [`is_fixed`](Self::is_fixed) holds for each of `parts` with its value
    /// of `values`. What is not decided marks the call.
    fn all_fixed(
        &mut self,
        state: &Narrowed,
        group: &Group,
        parts: &[Expr],
        values: &[Possibility],
    ) -> Option<bool> {
        for (&part, &value) in parts.iter().zip(values) {
            let found = self.is_fixed(state, group, part, value);
            // The weights would act if the part were fixed.
            if found.is_none() {
                self.inexact.mark(Approximation::WEIGHTS);
            }
            if found != Some(true) {
                return found;
            }
        }
        Some(true)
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
        if let Some(only) = state.decided(part) {
            return Some(only == value);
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

    /// Whether it is proved that the groups of `variables` have no solution.
    fn has_none(&mut self, state: &Narrowed, variables: &[Expr]) -> bool {
        matches!(self.search(state, variables), Found::None)
    }

    /// `state` with `expr` restricted to `allowed`, unless narrowing shows that there
    /// is no solution then.
    pub(crate) fn required(
        &mut self,
        state: &Narrowed,
        expr: Expr,
        allowed: &Domain,
    ) -> Option<Narrowed> {
        let mut next = state.clone();
        next.require(self.model, expr, allowed, &mut self.work)?;
        Some(next)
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
/// with those of its condition, bounds and weights. Those variables that the
/// expression reads through decided nodes alone are among them, so that the group
/// which the distribution is due in has its inputs too.
pub(crate) fn links(model: &Model, choices: &[Choice]) -> Vec<(Expr, Option<Expr>)> {
    let links = choices.iter().flat_map(|choice| {
        let variables = choice.variables.iter().chain(&choice.input_variables);
        let others = variables.map(|&number| model.variables()[number]);
        let parts = choice.inputs.iter().copied().chain(others);
        let paired = parts.map(|part| (choice.expr, Some(part)));
        std::iter::once((choice.expr, None)).chain(paired)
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

/// What splitting makes of the first step of a group that orderings and no
/// distribution solve in steps, of `state`, with `plan`, the plan of what the step
/// `checks`: a proof that there is no solution is one of the group, as the step checks
/// some of its constraints.
pub(crate) fn split_first(
    model: &Model,
    state: &Narrowed,
    checks: &Group,
    plan: &Plan,
    budget: &mut Budget,
) -> Outcome {
    if checks.unsettled.is_empty() {
        return Outcome::Keep;
    }
    Split::of(model, state, checks, plan, budget, step_box)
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
