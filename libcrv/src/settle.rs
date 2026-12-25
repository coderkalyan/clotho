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

/// What the values of a call leave to be solved.
#[cfg(test)]
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) enum Settled {
    /// An enabled constraint is false whatever the random variables are.
    NoSolution,
    /// The solutions are the values of the random variables for which every one of
    /// `constraints` is defined and 1.
    Open {
        /// The value of each expression, at its [`Expr::index`].
        values: Vec<Value>,
        /// The enabled constraints that depend on random variables, in the order they
        /// were made, then [`Model::declared`] of each random variable that has one,
        /// in the order of the variables (18.3).
        constraints: Vec<Expr>,
    },
}

/// An enabled constraint whose evaluation is an error (18.5.12), which fails the call.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct InvalidConstraint(pub(crate) ConstraintId);

/// Evaluates what `request` determines. The error is the first enabled constraint that
/// is one, even if an earlier constraint is false.
///
/// Panics if `request` does not fit `model`, as described at [`Request`].
#[cfg(test)]
pub(crate) fn settle(model: &Model, request: Request) -> Result<Settled, InvalidConstraint> {
    check(model, request);
    let within: Vec<Expr> = (0..model.nodes().len())
        .map(|index| model.expression(index))
        .collect();
    let constraints: Vec<(ConstraintId, Expr)> = model
        .constraints()
        .filter(|&(id, _)| request.enabled[model.block(id).index()])
        .collect();
    let declared: Vec<Expr> = (model.declared().iter())
        .filter(|&&(number, _)| request.values[number] == Value::Random)
        .map(|&(_, inside)| inside)
        .collect();
    let mut values = vec![Value::Random; within.len()];
    let open = settle_within(
        model,
        request.values,
        &within,
        &constraints,
        &declared,
        &mut values,
    )?;
    Ok(match open {
        None => Settled::NoSolution,
        Some(constraints) => Settled::Open {
            values,
            constraints,
        },
    })
}

/// [`settle`] for a part of a model: the expressions of `within`, which are in
/// ascending order and include every operand of one of them, the enabled constraints
/// among them, and the [`Model::declared`] among them that are in force. Writes the
/// value of each expression of `within` into `values`, which has one element for
/// every expression of the model, and returns the constraints that are left to be
/// solved, or `None` if one is false.
pub(crate) fn settle_within(
    model: &Model,
    variables: &[Value],
    within: &[Expr],
    constraints: &[(ConstraintId, Expr)],
    declared: &[Expr],
    values: &mut [Value],
) -> Result<Option<Vec<Expr>>, InvalidConstraint> {
    for &expr in within {
        values[expr.index()] = match model.node(expr) {
            Node::Variable(number) => variables[*number],
            node => {
                let operand = |expr: Expr| (model.width(expr), values[expr.index()]);
                evaluate_state(node, model.width(expr), operand)
            }
        };
    }
    let mut open = Vec::new();
    let mut is_false = false;
    for &(id, expr) in constraints {
        match values[expr.index()] {
            Value::Error => return Err(InvalidConstraint(id)),
            Value::Known(0) => is_false = true,
            Value::Known(_) => {}
            Value::Random => open.push(expr),
        }
    }
    open.extend_from_slice(declared);
    Ok((!is_false).then_some(open))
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

#[cfg(test)]
mod tests;
