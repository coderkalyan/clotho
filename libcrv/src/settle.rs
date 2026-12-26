// SPDX-License-Identifier: MIT

//! Everything about one call that does not depend on random variables.
//!
//! Each expression gets a [`Value`]:
//!
//! - [`Value::Known`]: it does not depend on random variables, or known operands
//!   decide it;
//! - [`Value::Error`]: evaluating it is an error, which no choice of the random
//!   variables is allowed to avoid;
//! - [`Value::Random`]: it depends on random variables. It can still turn out to be
//!   undefined for some of their values, such as a random divisor of 0.
//!
//! [`evaluate_state`] has the rules for operators.

use crate::evaluate::evaluate_state;
use crate::model::{ConstraintId, Expr, Model, Node};
use crate::request::{Request, Value};
use crate::soft;
use crate::solver::SolveError;

/// Why [`settle_within`] fails: what evaluating is an error, which fails the call.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Unsettled {
    /// An enabled constraint (18.5.12).
    Constraint(ConstraintId),
    /// The condition of the `disable soft` at this position of [`Model::disables`].
    Disable(usize),
}

impl Unsettled {
    /// Which of several counts: that of a `disable soft` before that of a
    /// constraint, and of each kind the first.
    pub(crate) fn rank(&self) -> (bool, usize) {
        match *self {
            Unsettled::Disable(at) => (false, at),
            Unsettled::Constraint(constraint) => (true, constraint.index()),
        }
    }

    /// As [`SolveError`] says it, in part 0.
    pub(crate) fn error(self, model: &Model) -> SolveError {
        match self {
            Unsettled::Constraint(constraint) => SolveError::InvalidConstraint {
                part: 0,
                constraint,
            },
            Unsettled::Disable(at) => SolveError::InvalidDisable {
                part: 0,
                block: model.disables()[at].block,
            },
        }
    }
}

/// What [`settle_within`] leaves to be solved.
pub(crate) struct Open {
    /// The enabled hard constraints that depend on random variables, in the order they
    /// were made, then the declarations in force.
    pub(crate) constraints: Vec<Expr>,
    /// The soft constraints that depend on random variables and that no
    /// `disable soft` discards, in ascending priority.
    pub(crate) soft: Vec<(ConstraintId, Expr)>,
    /// For each constraint of the model, whether it is a soft one that the call drops
    /// already: discarded, or false.
    pub(crate) dropped: Vec<bool>,
}

/// The expressions and constraints of a part of a model.
pub(crate) struct Within<'a> {
    /// In ascending order, every operand of one of them among them.
    pub(crate) expressions: &'a [Expr],
    /// The enabled constraints among them, in the order they were made.
    pub(crate) constraints: &'a [(ConstraintId, Expr)],
    /// [`Model::declared`] of the random variables among them.
    pub(crate) declared: &'a [Expr],
    /// The positions in [`Model::disables`] of the enabled `disable soft` items that
    /// count for them, ascending; their conditions are among the expressions.
    pub(crate) disables: &'a [usize],
}

/// Evaluates what the values of the variables determine in a part of a model. Writes
/// the value of each of its expressions into `values`, which has one element for every
/// expression of the model, and returns what is left to be solved, or `None` if a
/// hard constraint is false.
pub(crate) fn settle_within(
    model: &Model,
    variables: &[Value],
    within: &Within,
    values: &mut [Value],
) -> Result<Option<Open>, Unsettled> {
    let expressions = within.expressions.iter().copied();
    evaluate_states(model, variables, expressions, values);
    let mut dropped = soft::discarded(model, within.disables, values)?;
    let mut constraints = Vec::new();
    let mut soft = Vec::new();
    let mut is_false = false;
    for &(id, expr) in within.constraints {
        // A discarded soft constraint is true, so it is not evaluated (18.5.13).
        if dropped[id.index()] {
            continue;
        }
        // One that a false condition eliminates is not evaluated (18.5.12).
        if let Some(dist) = model.find_dist(id)
            && dist
                .guard
                .is_none_or(|guard| values[guard.index()] != Value::Known(0))
            && dist
                .parts()
                .any(|part| values[part.index()] == Value::Error)
        {
            return Err(Unsettled::Constraint(id));
        }
        match values[expr.index()] {
            Value::Error => return Err(Unsettled::Constraint(id)),
            Value::Known(0) if model.is_soft(id) => dropped[id.index()] = true,
            Value::Known(0) => is_false = true,
            Value::Known(_) => {}
            Value::Random if model.is_soft(id) => soft.push((id, expr)),
            Value::Random => constraints.push(expr),
        }
    }
    constraints.extend_from_slice(within.declared);
    Ok((!is_false).then_some(Open {
        constraints,
        soft,
        dropped,
    }))
}

/// Panics unless there is one value per variable, each known value fits its variable,
/// and there is one flag per block.
pub(crate) fn check(model: &Model, request: Request) {
    let variables = model.variables();
    assert_eq!(
        request.values.len(),
        variables.len(),
        "wrong number of values"
    );
    for (number, (&expr, &value)) in variables.iter().zip(request.values).enumerate() {
        if let Value::Known(value) = value {
            let fits = value <= model.width(expr).max_value();
            assert!(fits, "value {value} of variable {number} does not fit");
        }
    }
    assert_eq!(
        request.enabled.len(),
        model.blocks(),
        "wrong number of enable flags"
    );
}

/// The value of every expression of the model, given those of the variables.
pub(crate) fn values(model: &Model, variables: &[Value]) -> Vec<Value> {
    let count = model.nodes().len();
    let mut values = vec![Value::Error; count];
    let expressions = (0..count).map(|index| model.expression(index));
    evaluate_states(model, variables, expressions, &mut values);
    values
}

/// Writes into `values` the value of each of `expressions`, which are ascending with
/// every operand of one among them.
fn evaluate_states(
    model: &Model,
    variables: &[Value],
    expressions: impl Iterator<Item = Expr>,
    values: &mut [Value],
) {
    for expr in expressions {
        values[expr.index()] = match model.node(expr) {
            Node::Variable(number) => variables[*number],
            node => {
                let operand = |expr: Expr| (model.width(expr), values[expr.index()]);
                evaluate_state(node, model.width(expr), operand)
            }
        };
    }
}

#[cfg(test)]
mod tests;
