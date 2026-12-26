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
use crate::soft::{self, InvalidDisable};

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
    /// The position in [`Model::disables`] of a `disable soft` whose condition is an
    /// error.
    Disable(usize),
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

/// Evaluates what `request` determines. The error is the first enabled constraint that
/// is one, even if an earlier constraint is false.
///
/// Panics if `request` does not fit `model`, as described at [`Request`].
#[cfg(test)]
pub(crate) fn settle(model: &Model, request: Request) -> Result<Settled, Unsettled> {
    check(model, request);
    let expressions: Vec<Expr> = (0..model.nodes().len())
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
    let disables: Vec<usize> = (0..model.disables().len())
        .filter(|&at| request.enabled[model.disables()[at].block.index()])
        .collect();
    let within = Within {
        expressions: &expressions,
        constraints: &constraints,
        declared: &declared,
        disables: &disables,
    };
    let mut values = vec![Value::Random; expressions.len()];
    let open = settle_within(model, request.values, &within, &mut values)?;
    Ok(match open {
        None => Settled::NoSolution,
        Some(open) => Settled::Open {
            values,
            constraints: open.constraints,
            soft: open.soft,
            dropped: open.dropped,
        },
    })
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
    for &expr in within.expressions {
        values[expr.index()] = match model.node(expr) {
            Node::Variable(number) => variables[*number],
            node => {
                let operand = |expr: Expr| (model.width(expr), values[expr.index()]);
                evaluate_state(node, model.width(expr), operand)
            }
        };
    }
    let mut dropped = soft::discarded(model, within.disables, values)
        .map_err(|InvalidDisable(at)| Unsettled::Disable(at))?;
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
