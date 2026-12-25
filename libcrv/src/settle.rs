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
use crate::model::{BlockId, ConstraintId, Expr, Model, Node};
use crate::request::{Request, Value};
use crate::soft::{self, InvalidDisable};

/// What the values of a call leave to be solved.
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
        /// The soft constraints that depend on random variables and that no
        /// `disable soft` discards, in ascending priority.
        soft: Vec<(ConstraintId, Expr)>,
        /// For each constraint, whether it is a soft one that the call drops already:
        /// discarded, or false.
        dropped: Vec<bool>,
    },
}

/// An enabled constraint whose evaluation is an error (18.5.12), which fails the call.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct InvalidConstraint(pub(crate) ConstraintId);

/// Why [`settle`] fails.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Unsettled {
    Constraint(ConstraintId),
    Disable(BlockId),
}

/// Evaluates what `request` determines. The error is the first enabled constraint that
/// is one, even if an earlier constraint is false.
///
/// Panics if `request` does not fit `model`, as described at [`Request`].
pub(crate) fn settle(model: &Model, request: Request) -> Result<Settled, Unsettled> {
    check(model, request);
    let values = values(model, request.values);
    let mut constraints = Vec::new();
    let mut is_false = false;
    let mut soft = Vec::new();
    let mut dropped = soft::discarded(model, request, &values)
        .map_err(|InvalidDisable(block)| Unsettled::Disable(block))?;
    let enabled = model
        .constraints()
        .filter(|&(id, _)| request.enabled[model.block(id).index()]);
    for (id, expr) in enabled {
        // A discarded soft constraint is true, so it is not evaluated (18.5.13).
        if dropped[id.index()] {
            continue;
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
    let declared = model.declared().iter();
    let random = declared.filter(|&&(number, _)| request.values[number] == Value::Random);
    constraints.extend(random.map(|&(_, inside)| inside));
    Ok(if is_false {
        Settled::NoSolution
    } else {
        Settled::Open {
            values,
            constraints,
            soft,
            dropped,
        }
    })
}

/// Panics unless there is one value per variable, each known value fits its variable,
/// and there is one flag per block.
fn check(model: &Model, request: Request) {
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

/// The value of every expression, given those of the variables.
pub(crate) fn values(model: &Model, variables: &[Value]) -> Vec<Value> {
    let mut values: Vec<Value> = Vec::with_capacity(model.nodes().len());
    for (node, width) in model.nodes() {
        let value = match node {
            Node::Variable(number) => variables[*number],
            _ => {
                let operand = |expr: Expr| (model.width(expr), values[expr.index()]);
                evaluate_state(node, *width, operand)
            }
        };
        values.push(value);
    }
    values
}

#[cfg(test)]
mod tests;
