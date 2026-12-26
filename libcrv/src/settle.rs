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
use crate::solver::SolveError;

/// Why [`settle_within`] fails: the first enabled constraint whose evaluation is an
/// error (18.5.12), which fails the call.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Unsettled {
    Constraint(ConstraintId),
}

impl Unsettled {
    /// Which of several counts: the first.
    pub(crate) fn rank(&self) -> usize {
        let Unsettled::Constraint(constraint) = self;
        constraint.index()
    }

    /// As [`SolveError`] says it, in part 0.
    pub(crate) fn error(self) -> SolveError {
        let Unsettled::Constraint(constraint) = self;
        SolveError::InvalidConstraint {
            part: 0,
            constraint,
        }
    }
}

/// What [`settle_within`] leaves to be solved.
pub(crate) struct Open {
    /// The enabled constraints that depend on random variables, in the order they were
    /// made, then the declarations in force.
    pub(crate) constraints: Vec<Expr>,
}

/// The expressions and constraints of a part of a model.
pub(crate) struct Within<'a> {
    /// In ascending order, every operand of one of them among them.
    pub(crate) expressions: &'a [Expr],
    /// The enabled constraints among them, in the order they were made.
    pub(crate) constraints: &'a [(ConstraintId, Expr)],
    /// [`Model::declared`] of the random variables among them.
    pub(crate) declared: &'a [Expr],
}

/// Evaluates what the values of the variables determine in a part of a model. Writes
/// the value of each of its expressions into `values`, which has one element for every
/// expression of the model, and returns what is left to be solved, or `None` if a
/// constraint is false.
pub(crate) fn settle_within(
    model: &Model,
    variables: &[Value],
    within: &Within,
    values: &mut [Value],
) -> Result<Option<Open>, Unsettled> {
    let expressions = within.expressions.iter().copied();
    evaluate_states(model, variables, expressions, values);
    let mut constraints = Vec::new();
    let mut is_false = false;
    for &(id, expr) in within.constraints {
        match values[expr.index()] {
            Value::Error => return Err(Unsettled::Constraint(id)),
            Value::Known(0) => is_false = true,
            Value::Known(_) => {}
            Value::Random => constraints.push(expr),
        }
    }
    constraints.extend_from_slice(within.declared);
    Ok((!is_false).then_some(Open { constraints }))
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
