// SPDX-License-Identifier: MIT

//! Values for a group whose exact tries have run out of work: a solution that is
//! legal and only roughly as likely as the others.
//!
//! 1. A fixed number of further tries of the group's plan, which go on past misses,
//!    find which constraints they miss, for the caller to name.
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
use crate::model::{BinaryOperator, ConstraintId, Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::prepare::GroupPlan;
use crate::random::Choose;
use crate::width::Width;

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

/// The variables of a step that exact tries have not drawn, and what they have to
/// satisfy.
pub(crate) struct Stuck<'a> {
    model: &'a Model,
    /// The narrowed component.
    state: &'a Narrowed,
    group: &'a Group,
    /// What a solution of the step makes 1, each with the constraint that says so,
    /// `None` for the values that a variable was declared with: of each constraint,
    /// the operands of its conjunctions that read a variable of the step and none
    /// that another step has yet to choose. So a constraint that joins unrelated
    /// terms of two groups counts for each with its own.
    required: Vec<Required>,
    /// The expressions of [`required`](Self::required), ascending, each after its
    /// operands.
    within: Vec<Expr>,
    /// The value of each expression of `within`, at its index.
    values: Vec<Option<u64>>,
}

struct Required {
    constraint: Option<ConstraintId>,
    expr: Expr,
    /// The positions of the variables of the step that it reads.
    reads: SmallVec<[usize; 4]>,
}

impl<'a> Stuck<'a> {
    /// The step of the variables of `group`, one of the groups of `state`, with the
    /// constraints and declarations of its component.
    pub(crate) fn new(
        model: &'a Model,
        state: &'a Narrowed,
        group: &'a Group,
        constraints: &[(ConstraintId, Expr)],
        declared: &[Expr],
    ) -> Stuck<'a> {
        let mut required = Vec::new();
        let mut within = Vec::new();
        let mut seen = vec![usize::MAX; model.nodes().len()];
        let mut reached = vec![false; model.nodes().len()];
        let mut number = 0;
        let constraints = constraints.iter().map(|&(id, expr)| (Some(id), expr));
        let declared = declared.iter().map(|&expr| (None, expr));
        for (constraint, root) in constraints.chain(declared) {
            let mut conjuncts = vec![root];
            while let Some(expr) = conjuncts.pop() {
                if let Node::Binary {
                    operator: BinaryOperator::And | BinaryOperator::LogicalAnd,
                    left,
                    right,
                } = *model.node(expr)
                    && model.width(expr) == Width::BOOLEAN
                {
                    conjuncts.extend([right, left]);
                    continue;
                }
                number += 1;
                let mut reads = SmallVec::new();
                let mut other = false;
                let mut under = vec![expr];
                let mut walked = Vec::new();
                while let Some(at) = under.pop() {
                    if std::mem::replace(&mut seen[at.index()], number) == number {
                        continue;
                    }
                    walked.push(at);
                    if let Node::Variable(_) = model.node(at) {
                        let place = group
                            .variables
                            .binary_search_by_key(&at.index(), |v| v.index());
                        match place {
                            Ok(place) => reads.push(place),
                            Err(_) => other |= state.is_open(at),
                        }
                    }
                    under.extend(model.node(at).operands());
                }
                if other || reads.is_empty() {
                    continue;
                }
                for at in walked {
                    if !std::mem::replace(&mut reached[at.index()], true) {
                        within.push(at);
                    }
                }
                required.push(Required {
                    constraint,
                    expr,
                    reads,
                });
            }
        }
        within.sort_unstable_by_key(|expr| expr.index());
        Stuck {
            model,
            state,
            group,
            required,
            within,
            values: vec![None; model.nodes().len()],
        }
    }

    /// Writes into `solution` values for the variables of the step, `plan` being that
    /// of its group. `solution` has the values of all other variables that its
    /// constraints read.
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

    /// The constraints of the step, those that the most of some tries of its plan
    /// miss first.
    fn by_misses(
        &mut self,
        plan: &GroupPlan,
        buffer: &mut [Option<u64>],
        choose: &mut impl Choose,
        solution: &mut [u64],
    ) -> Vec<ConstraintId> {
        let model = self.model;
        let mut misses: Vec<(ConstraintId, u32)> = Vec::new();
        for id in self
            .required
            .iter()
            .filter_map(|required| required.constraint)
        {
            if misses.last().is_none_or(|&(last, _)| last != id) {
                misses.push((id, 0));
            }
        }
        for _ in 0..MISS_TRIES {
            let mut equalities = SmallVec::<[Expr; 4]>::new();
            let mut missed = |equality| equalities.push(equality);
            match plan {
                GroupPlan::Plain(plan) => {
                    plan.assign(model, buffer, choose, &mut missed);
                    plan.write(model, buffer, solution);
                }
                GroupPlan::Split(split) => {
                    split.assign(model, buffer, choose, solution, &mut missed);
                }
            }
            self.evaluate(solution);
            let mut failed: SmallVec<[ConstraintId; 8]> = (self.required.iter())
                .filter(|required| self.values[required.expr.index()] != Some(1))
                .filter_map(|required| required.constraint)
                .collect();
            // A computed value outside its variable's set, which no constraint of the
            // step tells apart, is the equality's miss.
            if failed.is_empty() {
                let holding = equalities.iter().filter_map(|&equality| {
                    let mut required = self.required.iter();
                    required
                        .find(|each| reaches(model, each.expr, equality))?
                        .constraint
                });
                failed.extend(holding);
            }
            failed.sort_unstable_by_key(|id| id.index());
            failed.dedup();
            for (id, count) in &mut misses {
                *count += u32::from(failed.contains(id));
            }
        }
        misses.sort_by_key(|&(id, count)| (Reverse(count), id.index()));
        misses.into_iter().map(|(id, _)| id).collect()
    }

    /// Computes the values of `within` from those of the variables in `solution`.
    fn evaluate(&mut self, solution: &[u64]) {
        for &expr in &self.within {
            let operand = |operand: Expr| (self.model.width(operand), self.values[operand.index()]);
            let width = self.model.width(expr);
            let value = evaluate(self.model.node(expr), width, solution, operand);
            self.values[expr.index()] = value;
        }
    }

    /// Writes the values that `state` has decided into `solution`, and tells whether
    /// they satisfy everything required of the step.
    fn solved(&mut self, state: &Narrowed, solution: &mut [u64]) -> bool {
        for &variable in &self.group.variables {
            let value = state.decided(variable).flatten();
            solution[self.number(variable)] = value.expect("every variable is decided");
        }
        self.evaluate(solution);
        let holds = |required: &Required| self.values[required.expr.index()] == Some(1);
        self.required.iter().all(holds)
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
    fn most_constrained(&self, state: &Narrowed, budget: &mut Budget) -> Option<Expr> {
        let variables = &self.group.variables;
        let open: SmallVec<[usize; 16]> = (0..variables.len())
            .filter(|&place| state.is_open(variables[place]))
            .collect();
        if open.len() <= 1 {
            return open.first().map(|&place| variables[place]);
        }
        // A pass over the expressions, like a try of a plan.
        budget.spend(1 + state.len() as u64 / 16);
        let mut undecided = vec![false; self.model.nodes().len()];
        for group in state.groups(self.model) {
            for expr in group.unsettled {
                undecided[expr.index()] = true;
            }
        }
        for &expr in &self.within {
            let mut operands = self.model.node(expr).operands();
            undecided[expr.index()] |= operands.any(|operand| undecided[operand.index()]);
        }
        let mut counts = vec![0u128; variables.len()];
        for required in &self.required {
            if required.constraint.is_some() && undecided[required.expr.index()] {
                for &place in &required.reads {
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

/// Whether `expr` is `wanted` or has it as an operand, directly or not.
fn reaches(model: &Model, expr: Expr, wanted: Expr) -> bool {
    let mut pending = vec![expr];
    let mut seen = std::collections::BTreeSet::new();
    while let Some(expr) = pending.pop() {
        if expr == wanted {
            return true;
        }
        if seen.insert(expr.index()) {
            pending.extend(model.node(expr).operands());
        }
    }
    false
}

#[cfg(test)]
mod tests;
