// SPDX-License-Identifier: MIT

//! Values for a group whose exact tries have run out of work: a solution that is
//! legal and only roughly as likely as the others.
//!
//! 1. A fixed number of further tries of the group's plan count where they miss, for
//!    the caller to be told which constraints that is in.
//! 2. [Guided draws](guided), within [`GUIDED_LIMIT`].
//! 3. A [final search](search) for any solution, within [`FINAL_LIMIT`], if they
//!    find none. Only it can tell that there is none.
//!
//! What is redrawn is one *step*: here the variables of one group. All three start
//! from the narrowed sets of its component and use the random words of the call, so
//! that a call that needs none of this reads and spends nothing for it.

mod guided;
mod search;

use std::cmp::Reverse;

use smallvec::SmallVec;

use self::search::Found;
use crate::budget::{Budget, FINAL_LIMIT, GUIDED_LIMIT};
use crate::evaluate::evaluate;
use crate::model::{ConstraintId, Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::prepare::GroupPlan;
use crate::random::Choose;

/// The tries after which the constraints are listed by their misses.
const MISS_TRIES: u32 = 64;

/// How the fallback ended. The constraints are those of the step, those that the
/// most tries missed first.
pub(crate) enum Fallback {
    Solved(Vec<ConstraintId>),
    /// Proved: there is no solution.
    NoSolution,
    LimitReached(Vec<ConstraintId>),
}

/// The variables of a step that exact tries have not drawn. A solution of theirs is
/// one for which the checks of their group hold.
pub(crate) struct Stuck<'a> {
    model: &'a Model,
    /// The narrowed component.
    state: &'a Narrowed,
    group: &'a Group,
    /// The expressions of the component, ascending, the operands of each among them.
    expressions: &'a [Expr],
    /// The constraints that read a variable of the group.
    constraints: Vec<Constraint>,
    /// The value of each expression that a check reads or is, at its index.
    values: Vec<Option<u64>>,
    /// What [`mark`](Self::mark) has marked, at each expression's index.
    marked: Vec<bool>,
}

struct Constraint {
    id: ConstraintId,
    expr: Expr,
    /// The positions in the group of the variables that it reads.
    reads: SmallVec<[usize; 4]>,
}

impl<'a> Stuck<'a> {
    /// The step of the variables of `group`, one of the groups of `state`, a component
    /// with these enabled constraints and expressions.
    pub(crate) fn new(
        model: &'a Model,
        state: &'a Narrowed,
        group: &'a Group,
        constraints: &[(ConstraintId, Expr)],
        expressions: &'a [Expr],
    ) -> Stuck<'a> {
        let mut values = vec![None; model.nodes().len()];
        // What the checks read and nothing draws or evaluates has one value.
        for &expr in &group.evaluated {
            let known = |operand| state.decided(operand).flatten();
            for operand in model.node(expr).relevant_operands(known) {
                if let Some(value) = state.decided(operand) {
                    values[operand.index()] = value;
                }
            }
        }
        let mut stuck = Stuck {
            model,
            state,
            group,
            expressions,
            constraints: Vec::new(),
            values,
            marked: vec![false; model.nodes().len()],
        };
        // The constraint that last reached each expression.
        let mut seen = vec![usize::MAX; model.nodes().len()];
        for (number, &(id, expr)) in constraints.iter().enumerate() {
            let mut reads = SmallVec::new();
            let mut under = vec![expr];
            while let Some(at) = under.pop() {
                if std::mem::replace(&mut seen[at.index()], number) != number {
                    let variables = &group.variables;
                    let place = variables.binary_search_by_key(&at.index(), |v| v.index());
                    reads.extend(place.ok());
                    under.extend(model.node(at).operands());
                }
            }
            if !reads.is_empty() {
                stuck.constraints.push(Constraint { id, expr, reads });
            }
        }
        stuck
    }

    /// Marks each expression of the component that is one of `these` or has one of
    /// them under it.
    fn mark(&mut self, these: impl Iterator<Item = Expr>) {
        for &expr in self.expressions {
            self.marked[expr.index()] = false;
        }
        for expr in these {
            self.marked[expr.index()] = true;
        }
        for &expr in self.expressions {
            let mut operands = self.model.node(expr).operands();
            let under = operands.any(|operand| self.marked[operand.index()]);
            self.marked[expr.index()] |= under;
        }
    }

    /// Writes into `solution` values for the variables of the step, `plan` being that
    /// of its group.
    pub(crate) fn draw(
        &mut self,
        plan: &GroupPlan,
        buffer: &mut [Option<u64>],
        choose: &mut impl Choose,
        solution: &mut [u64],
    ) -> Fallback {
        let constraints = self.by_misses(plan, buffer, choose, solution);
        let budget = &mut Budget::new(GUIDED_LIMIT);
        if guided::draw(self, guided::RESULTS, budget, choose, solution) {
            return Fallback::Solved(constraints);
        }
        match search::search(self, &mut Budget::new(FINAL_LIMIT), choose, solution) {
            Found::Solution => Fallback::Solved(constraints),
            Found::NoSolution => Fallback::NoSolution,
            Found::Unknown => Fallback::LimitReached(constraints),
        }
    }

    /// The constraints of the step, those that the most of some tries of its plan miss
    /// first. A try that misses with a value for every variable counts against each
    /// constraint with a false check in it. One that misses before that counts only
    /// where it does, so a constraint checked late is not counted for it.
    fn by_misses(
        &mut self,
        plan: &GroupPlan,
        buffer: &mut [Option<u64>],
        choose: &mut impl Choose,
        solution: &mut [u64],
    ) -> Vec<ConstraintId> {
        let (model, group) = (self.model, self.group);
        let mut misses = vec![0; self.constraints.len()];
        for _ in 0..MISS_TRIES {
            for &variable in &group.variables {
                buffer[variable.index()] = None;
                solution[self.number(variable)] = u64::MAX;
            }
            let missed = match plan {
                GroupPlan::Plain(plan) => plan.attempt(model, buffer, choose).err(),
                GroupPlan::Split(split) => {
                    let work = &mut Budget::default();
                    let result = split.attempt(model, buffer, choose, solution, work);
                    result.err().map(|(_, expr)| expr)
                }
            };
            let Some(missed) = missed else {
                continue;
            };
            let mut all = true;
            for &variable in &group.variables {
                // What a box of a split has decided is only in `solution`. A value of
                // 64 ones there is taken for none, which only counts less.
                let decided = solution[self.number(variable)];
                let value = buffer[variable.index()].or((decided != u64::MAX).then_some(decided));
                self.values[variable.index()] = value;
                all &= value.is_some();
            }
            if all {
                let failed = self.failed_checks();
                self.mark(failed.into_iter());
            } else {
                self.mark(std::iter::once(missed));
            }
            for (count, constraint) in misses.iter_mut().zip(&self.constraints) {
                *count += u32::from(self.marked[constraint.expr.index()]);
            }
        }
        let mut order: Vec<_> = misses.into_iter().zip(&self.constraints).collect();
        // Stable, so that equal ones stay in the order they were made.
        order.sort_by_key(|&(count, _)| Reverse(count));
        order
            .into_iter()
            .map(|(_, constraint)| constraint.id)
            .collect()
    }

    /// Evaluates the checks of the group for the values of its variables in
    /// [`values`](Self::values), and gives those that do not hold.
    fn failed_checks(&mut self) -> SmallVec<[Expr; 8]> {
        let model = self.model;
        for &expr in &self.group.evaluated {
            let operand = |operand: Expr| (model.width(operand), self.values[operand.index()]);
            let value = evaluate(model.node(expr), model.width(expr), &[], operand);
            self.values[expr.index()] = value;
        }
        let checks = self.group.unsettled.iter().copied();
        let failed = checks.filter(|&e| !self.state.domain(e).contains(self.values[e.index()]));
        failed.collect()
    }

    /// Writes the values that `state` has decided into `solution`, and tells whether
    /// the checks of the group hold for them.
    fn solved(&mut self, state: &Narrowed, solution: &mut [u64]) -> bool {
        for &variable in &self.group.variables {
            let value = state.decided(variable).flatten();
            solution[self.number(variable)] = value.expect("every variable is decided");
            self.values[variable.index()] = value;
        }
        self.failed_checks().is_empty()
    }

    fn number(&self, variable: Expr) -> usize {
        let Node::Variable(number) = *self.model.node(variable) else {
            unreachable!("a group holds variables");
        };
        number
    }

    /// The variable of the step to decide next in `state`: among those with several
    /// values, the one with the smallest quotient of their number and the number of
    /// undecided constraints that read it, the first of equal ones. A constraint is
    /// undecided while narrowing has an expression of it to check.
    fn most_constrained(&mut self, state: &Narrowed, budget: &mut Budget) -> Option<Expr> {
        let variables = &self.group.variables;
        let open: SmallVec<[usize; 16]> = (0..variables.len())
            .filter(|&place| state.decided(variables[place]).is_none())
            .collect();
        if open.len() <= 1 {
            return open.first().map(|&place| variables[place]);
        }
        // A pass over the expressions, like a try of a plan.
        budget.spend(1 + state.len() as u64 / 16);
        let groups = state.groups(self.model);
        self.mark(groups.into_iter().flat_map(|group| group.unsettled));
        let variables = &self.group.variables;
        let mut counts = vec![0u128; variables.len()];
        for constraint in &self.constraints {
            if self.marked[constraint.expr.index()] {
                for &place in &constraint.reads {
                    counts[place] += 1;
                }
            }
        }
        let values = |place: usize| state.domain(variables[place]).values.count();
        // `a / m < b / n` as `a * n < b * m`, which also puts a variable that no
        // constraint reads last.
        let least = open
            .into_iter()
            .min_by(|&a, &b| (values(a) * counts[b]).cmp(&(values(b) * counts[a])));
        least.map(|place| variables[place])
    }
}

#[cfg(test)]
mod tests;
