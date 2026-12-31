// SPDX-License-Identifier: MIT

//! Values for a group whose exact tries have run out of work: a solution that is
//! legal, but only roughly as likely as the others. It can be far from that, as for
//! long chains of comparisons, and has no particular distribution where only the
//! final search finds it.
//!
//! 1. A fixed number of further tries of the group's plan. One that hits is as exact
//!    as any. Otherwise where they miss tells which constraints to name.
//! 2. [Guided draws](guided).
//! 3. A [final search](search) if they find none, which starts over where it gets no
//!    further, until it ends with a solution or with the proof that there is none. So
//!    no call fails for its limits.
//!
//! A step with the items of a distribution chosen can have no solution without
//! narrowing showing it, so that the search could run without end. There it is
//! capped, and can end [undecided](Fallback::Undecided).
//!
//! What is redrawn is one *step*: here the variables of one group. Guided draws and
//! the final search start from the narrowed sets of the group alone, so that their
//! work grows with the group and not with what is beside it. All use the random words
//! of the call, so that a call that needs none of this reads and spends nothing for
//! it.
//!
//! # What the limits bound
//!
//! Only the search for better than some solution: exact tries, and the attempts and
//! results of guided draws beyond the first attempt of a group. An attempt that has
//! started runs to its end, and the final search to its own, whatever they cost.
//!
//! From the first group of a call that runs out, the exact tries of the groups after
//! it share one [`DRAW_LIMIT`] and the guided draws of all one [`GUIDED_LIMIT`]: a
//! group takes an equal share of what is left among the groups still to draw that can
//! miss.

mod guided;
mod search;

use std::cmp::Reverse;

use smallvec::SmallVec;

use crate::budget::{Budget, DRAW_LIMIT, GUIDED_LIMIT, SEARCH_LIMIT};
use crate::evaluate::evaluate;
use crate::model::{ConstraintId, Expr, Model};
use crate::narrow::{Group, Narrowed};
use crate::plan::number;
use crate::prepare::{Component, GroupPlan};
use crate::random::Choose;
use crate::request::Value;

/// The tries after which the constraints are listed by their misses.
const MISS_TRIES: u32 = 64;

/// How the fallback ended. The constraints are those of the step, those that the
/// most tries missed first.
pub(crate) enum Fallback {
    /// A further try of the plan hit.
    Exact,
    Solved(Vec<ConstraintId>),
    /// Proved: there is no solution.
    NoSolution,
    /// The capped search has found neither a solution nor a proof.
    Undecided,
}

/// The units that are left to the groups of a call once one of them has run out of
/// work.
pub(crate) struct Budgets {
    pub(crate) exact: Budget,
    pub(crate) guided: Budget,
    /// Of the capped searches of a component, those of its steps that may have no
    /// solution.
    pub(crate) search: Budget,
}

impl Default for Budgets {
    /// The whole limits.
    fn default() -> Budgets {
        Budgets {
            exact: Budget::new(DRAW_LIMIT),
            guided: Budget::new(GUIDED_LIMIT),
            search: Budget::new(SEARCH_LIMIT),
        }
    }
}

/// What the fallback works in, one element for each expression of the model, so that
/// each group takes time in proportion to it.
pub(crate) struct Scratch {
    /// What settling a component again works in.
    pub(crate) states: Vec<Value>,
    /// The groups that each expression of a component reads.
    reads: Vec<SmallVec<[usize; 2]>>,
    /// The value of each expression that a check reads or is.
    values: Vec<Option<u64>>,
    /// What [`Stuck::mark`] has marked.
    marked: Vec<bool>,
    /// The number of ways by which undecided constraints read each expression.
    ways: Vec<u32>,
}

impl Scratch {
    pub(crate) fn new(model: &Model) -> Scratch {
        let count = model.nodes().len();
        Scratch {
            states: Vec::new(),
            reads: vec![SmallVec::new(); count],
            values: vec![None; count],
            marked: vec![false; count],
            ways: vec![0; count],
        }
    }
}

/// What the groups of a component that exact tries leave are drawn from.
pub(crate) struct Sets {
    /// The narrowed component.
    state: Narrowed,
    groups: Vec<Group>,
    /// For each group, the expressions of the component that read a variable of it,
    /// ascending, and the constraints among them.
    cones: Vec<Vec<Expr>>,
    constraints: Vec<Vec<(ConstraintId, Expr)>>,
}

impl Sets {
    /// Those of a component narrowed to `state`.
    pub(crate) fn new(
        model: &Model,
        state: Narrowed,
        component: &Component,
        scratch: &mut Scratch,
    ) -> Sets {
        let (constraints, expressions) = (component.constraints(), component.expressions());
        Sets::of(model, state, constraints, expressions, scratch)
    }

    fn of(
        model: &Model,
        state: Narrowed,
        constraints: &[(ConstraintId, Expr)],
        expressions: &[Expr],
        scratch: &mut Scratch,
    ) -> Sets {
        let groups = state.groups(model);
        let reads = &mut scratch.reads;
        for &expr in expressions {
            reads[expr.index()].clear();
        }
        for (number, group) in groups.iter().enumerate() {
            for &variable in &group.variables {
                reads[variable.index()].push(number);
            }
        }
        let mut cones = vec![Vec::new(); groups.len()];
        for &expr in expressions {
            for operand in model.node(expr).operands() {
                for at in 0..reads[operand.index()].len() {
                    let group = reads[operand.index()][at];
                    if !reads[expr.index()].contains(&group) {
                        reads[expr.index()].push(group);
                    }
                }
            }
            for &group in &reads[expr.index()] {
                cones[group].push(expr);
            }
        }
        let mut of_groups = vec![Vec::new(); groups.len()];
        for &(id, expr) in constraints {
            for &group in &reads[expr.index()] {
                of_groups[group].push((id, expr));
            }
        }
        Sets {
            state,
            groups,
            cones,
            constraints: of_groups,
        }
    }
}

/// The variables of a step that exact tries have not drawn. A solution of theirs is
/// one for which the checks of their group hold.
pub(crate) struct Stuck<'a> {
    model: &'a Model,
    /// The narrowed sets of the group.
    state: Narrowed,
    group: &'a Group,
    /// The expressions that read a variable of the group.
    cone: &'a [Expr],
    /// The constraints on the variables of the group.
    constraints: &'a [(ConstraintId, Expr)],
    scratch: &'a mut Scratch,
    /// Whether the final search is capped: items chosen for the step may leave it
    /// without a solution.
    capped: bool,
    /// The variables that guided draws decide before the others, and only whose
    /// choices they weigh: those of one step of an ordering. Empty: all alike.
    first: &'a [Expr],
}

impl<'a> Stuck<'a> {
    /// The step of the variables of the group of the component that has `first` as
    /// its first variable.
    pub(crate) fn new(
        model: &'a Model,
        sets: &'a Sets,
        first: Expr,
        scratch: &'a mut Scratch,
        capped: bool,
    ) -> Stuck<'a> {
        let number = (sets.groups)
            .binary_search_by_key(&first.index(), |group| group.variables[0].index())
            .expect("a group of the sets");
        let group = &sets.groups[number];
        let state = sets.state.part(model, group);
        // What the checks read and nothing draws or evaluates has one value.
        for &expr in &group.evaluated {
            let known = |operand| state.decided(operand).flatten();
            for operand in model.node(expr).relevant_operands(known) {
                if let Some(value) = state.decided(operand) {
                    scratch.values[operand.index()] = value;
                }
            }
        }
        Stuck {
            model,
            state,
            group,
            cone: &sets.cones[number],
            constraints: &sets.constraints[number],
            scratch,
            capped,
            first: &[],
        }
    }

    /// Marks each expression that reads a variable of the group and is one of `these`
    /// or has one of them under it.
    fn mark(&mut self, these: impl Iterator<Item = Expr>) {
        let marked = &mut self.scratch.marked;
        for &expr in self.cone {
            marked[expr.index()] = false;
            for operand in self.model.node(expr).operands() {
                marked[operand.index()] = false;
            }
        }
        for expr in these {
            marked[expr.index()] = true;
        }
        for &expr in self.cone {
            let mut operands = self.model.node(expr).operands();
            let under = operands.any(|operand| marked[operand.index()]);
            marked[expr.index()] |= under;
        }
    }

    /// Writes into `solution` values for the variables of the step, `plan` being that
    /// of its group, with its share of `budgets`: it is one of `shares` groups that
    /// are still to take one.
    pub(crate) fn draw(
        &mut self,
        plan: &GroupPlan,
        shares: u64,
        budgets: &mut Budgets,
        buffer: &mut [Option<u64>],
        choose: &mut impl Choose,
        solution: &mut [u64],
    ) -> Fallback {
        let Some(constraints) = self.by_misses(plan, buffer, choose, solution) else {
            return Fallback::Exact;
        };
        let mut budget = budgets.guided.part(shares);
        let found = guided::draw(self, guided::RESULTS, &mut budget, choose, solution);
        budgets.guided.spend(budget.used());
        if found {
            return Fallback::Solved(constraints);
        }
        let cap = self.capped.then_some(&mut budgets.search);
        match search::search(self, cap, choose, solution) {
            Some(true) => Fallback::Solved(constraints),
            Some(false) => Fallback::NoSolution,
            None => Fallback::Undecided,
        }
    }

    /// The constraints of the step, those that the most of some tries of its plan miss
    /// first; `None` if one of them hits, its values being in `solution`. A try that
    /// misses with a value for every variable counts against each constraint with a
    /// false check in it. One that misses before that counts only where it does, so a
    /// constraint checked late is not counted for it.
    fn by_misses(
        &mut self,
        plan: &GroupPlan,
        buffer: &mut [Option<u64>],
        choose: &mut impl Choose,
        solution: &mut [u64],
    ) -> Option<Vec<ConstraintId>> {
        let (model, group) = (self.model, self.group);
        let mut misses = vec![0; self.constraints.len()];
        for _ in 0..MISS_TRIES {
            for &variable in &group.variables {
                buffer[variable.index()] = None;
                solution[number(model, variable)] = u64::MAX;
            }
            let missed = match plan {
                GroupPlan::Plain(plan) => {
                    let missed = plan.attempt(model, buffer, choose).err();
                    if missed.is_none() {
                        plan.write(model, buffer, solution);
                    }
                    missed
                }
                GroupPlan::Split(split) => {
                    let work = &mut Budget::default();
                    let result = split.attempt(model, buffer, choose, solution, work);
                    result.err().map(|(_, expr)| expr)
                }
            };
            let missed = missed?;
            let mut all = true;
            for &variable in &group.variables {
                // What a box of a split has decided is only in `solution`. A value of
                // 64 ones there is taken for none, which only counts less.
                let decided = solution[number(model, variable)];
                let value = buffer[variable.index()].or((decided != u64::MAX).then_some(decided));
                self.scratch.values[variable.index()] = value;
                all &= value.is_some();
            }
            if all {
                let failed = self.failed_checks();
                self.mark(failed.into_iter());
            } else {
                self.mark(std::iter::once(missed));
            }
            for (count, &(_, expr)) in misses.iter_mut().zip(self.constraints) {
                *count += u32::from(self.scratch.marked[expr.index()]);
            }
        }
        let mut order: Vec<_> = misses.into_iter().zip(self.constraints).collect();
        // Stable, so that equal ones stay in the order they were made.
        order.sort_by_key(|&(count, _)| Reverse(count));
        Some(order.into_iter().map(|(_, &(id, _))| id).collect())
    }

    /// Evaluates the checks of the group for the values that the scratch has for its
    /// variables, and gives those that do not hold.
    fn failed_checks(&mut self) -> SmallVec<[Expr; 8]> {
        let model = self.model;
        let values = &mut self.scratch.values;
        for &expr in &self.group.evaluated {
            let operand = |operand: Expr| (model.width(operand), values[operand.index()]);
            let value = evaluate(model.node(expr), model.width(expr), &[], operand);
            values[expr.index()] = value;
        }
        let checks = self.group.unsettled.iter().copied();
        let failed = checks.filter(|&e| !self.state.domain(e).contains(values[e.index()]));
        failed.collect()
    }

    /// Writes the values that `state` has decided into `solution`, and tells whether
    /// the checks of the group hold for them.
    fn solved(&mut self, state: &Narrowed, solution: &mut [u64]) -> bool {
        for &variable in &self.group.variables {
            let value = state.decided(variable).flatten();
            solution[number(self.model, variable)] = value.expect("every variable is decided");
            self.scratch.values[variable.index()] = value;
        }
        self.failed_checks().is_empty()
    }

    /// The variable of the step to decide next in `state`: among those with several
    /// values, the one with the smallest quotient of their number and the number of
    /// undecided constraints that read it, the first of equal ones. A constraint is
    /// undecided while narrowing has an expression of it to check, and counts once
    /// for each way by which it reads the variable.
    fn most_constrained(
        &mut self,
        state: &Narrowed,
        first: &[Expr],
        budget: &mut Budget,
    ) -> Option<Expr> {
        let variables = &self.group.variables;
        let mut open: SmallVec<[usize; 16]> = (0..variables.len())
            .filter(|&place| state.decided(variables[place]).is_none())
            .collect();
        if open.iter().any(|&place| among(first, variables[place])) {
            open.retain(|&mut place| among(first, variables[place]));
        }
        if open.len() <= 1 {
            return open.first().map(|&place| variables[place]);
        }
        // Several passes over the sets of the group, which take about as long as this
        // many rule applications.
        budget.spend(1 + state.len() as u64 / 2);
        let groups = state.groups(self.model);
        self.mark(groups.into_iter().flat_map(|group| group.unsettled));
        let Scratch { marked, ways, .. } = &mut *self.scratch;
        for &expr in self.cone {
            ways[expr.index()] = 0;
        }
        for &(_, expr) in self.constraints {
            ways[expr.index()] += u32::from(marked[expr.index()]);
        }
        // Users come after their operands.
        for &expr in self.cone.iter().rev() {
            let count = ways[expr.index()];
            for operand in self.model.node(expr).operands() {
                ways[operand.index()] = ways[operand.index()].saturating_add(count);
            }
        }
        let variables = &self.group.variables;
        let values = |place: usize| state.domain(variables[place]).values.count();
        let count = |place: usize| u128::from(ways[variables[place].index()]);
        // `a / m < b / n` as `a * n < b * m`, which also puts a variable that no
        // constraint reads last.
        let least = open
            .into_iter()
            .min_by(|&a, &b| (values(a) * count(b)).cmp(&(values(b) * count(a))));
        least.map(|place| variables[place])
    }
}

/// Whether `variables`, which are ascending, have `variable`.
fn among(variables: &[Expr], variable: Expr) -> bool {
    let found = variables.binary_search_by_key(&variable.index(), |v| v.index());
    found.is_ok()
}

/// Whether the group of `sets` with the first variable `first` has a solution, by the
/// final search, which spends from `cap`. A solution of the group is written into
/// `solution`. `None`: the cap is spent without either.
pub(crate) fn has_solution(
    model: &Model,
    sets: &Sets,
    first: Expr,
    scratch: &mut Scratch,
    cap: &mut Budget,
    choose: &mut impl Choose,
    solution: &mut [u64],
) -> Option<bool> {
    let mut stuck = Stuck::new(model, sets, first, scratch, true);
    search::search(&mut stuck, Some(cap), choose, solution)
}

/// Guided draws of each group of `sets` that has one of `variables`, ascending: those
/// of one step of an ordering, which are decided first and whose choices alone are
/// weighed. The values are written into `solution`, and the constraints of the groups
/// returned; `None` if a group finds none.
pub(crate) fn guided_step(
    model: &Model,
    sets: &Sets,
    variables: &[Expr],
    budgets: &mut Budgets,
    scratch: &mut Scratch,
    choose: &mut impl Choose,
    solution: &mut [u64],
) -> Option<Vec<ConstraintId>> {
    let mut constraints = Vec::new();
    for group in &sets.groups {
        if !group.variables.iter().any(|&v| among(variables, v)) {
            continue;
        }
        let mut stuck = Stuck::new(model, sets, group.variables[0], scratch, true);
        stuck.first = variables;
        let mut budget = budgets.guided.part(1);
        let found = guided::draw(&mut stuck, guided::RESULTS, &mut budget, choose, solution);
        budgets.guided.spend(budget.used());
        if !found {
            return None;
        }
        constraints.extend(stuck.constraints.iter().map(|&(id, _)| id));
    }
    Some(constraints)
}

#[cfg(test)]
mod tests;
