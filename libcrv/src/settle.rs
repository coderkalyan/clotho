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
use crate::model::{ConstraintId, Distribution, Expr, Model, Node};
use crate::request::Value;
use crate::solver::SolveError;

/// Why [`settle_within`] fails: the first enabled constraint whose evaluation is an
/// error (18.5.12), which fails the call.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Unsettled {
    Constraint(ConstraintId),
    /// A distribution that this version does not draw.
    Unsupported(ConstraintId),
}

impl Unsettled {
    /// Which of several counts: the first.
    pub(crate) fn rank(&self) -> usize {
        let (Unsettled::Constraint(constraint) | Unsettled::Unsupported(constraint)) = self;
        constraint.index()
    }

    /// As [`SolveError`] says it, in part 0.
    pub(crate) fn error(self) -> SolveError {
        match self {
            Unsettled::Constraint(constraint) => SolveError::InvalidConstraint {
                part: 0,
                constraint,
            },
            Unsettled::Unsupported(constraint) => SolveError::Unsupported {
                part: 0,
                constraint,
            },
        }
    }
}

/// What [`settle_within`] leaves to be solved.
pub(crate) struct Open {
    /// The enabled hard constraints that depend on random variables, in the order they
    /// were made, then the declarations in force.
    pub(crate) constraints: Vec<Expr>,
    /// The enabled soft constraints that depend on random variables, in the order they
    /// were made, so in ascending priority.
    pub(crate) soft: Vec<(ConstraintId, Expr)>,
    /// The distributions that weigh values of random variables, those of soft
    /// constraints included.
    pub(crate) dists: Vec<ConstraintId>,
    /// The enabled soft constraints that are false whatever the random variables are,
    /// and so left out.
    pub(crate) left_out: Vec<ConstraintId>,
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
    let mut soft = Vec::new();
    let mut left_out = Vec::new();
    let mut is_false = false;
    let mut dists = Vec::new();
    for &(id, expr) in within.constraints {
        if let Some(dist) = model.dist(id)
            && weighs(dist, values).map_err(|Invalid| Unsettled::Constraint(id))?
            // A soft one that is false is left out, weights and all.
            && !(model.is_soft(id) && values[expr.index()] == Value::Known(0))
        {
            dists.push(id);
        }
        match values[expr.index()] {
            Value::Error => return Err(Unsettled::Constraint(id)),
            // A soft constraint that no choice can make hold is left out (18.5.13).
            Value::Known(0) if model.is_soft(id) => left_out.push(id),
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
        dists,
        left_out,
    }))
}

/// A distribution reads an error.
struct Invalid;

/// Whether a distribution weighs the values of random variables in this call, given
/// the value of each of its parts.
fn weighs(dist: &Distribution, values: &[Value]) -> Result<bool, Invalid> {
    let value = |expr: Expr| values[expr.index()];
    let guard = dist.guard.map(value);
    if guard == Some(Value::Known(0)) {
        return Ok(false);
    }
    // An error anywhere is one of the constraint, also where another item matches
    // and so settling does not come to it (18.3, 18.5.12).
    if dist.parts().any(|part| value(part) == Value::Error) {
        return Err(Invalid);
    }
    // Without a random variable in its expression the distribution is only the
    // membership test.
    Ok(value(dist.expr) == Value::Random)
}

/// Writes into `values` the value of each of `expressions`, which are ascending with
/// every operand of one among them.
pub(crate) fn evaluate_states(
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
