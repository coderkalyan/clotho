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
//! The errors follow the guard rules of 18.5.12 and Figure 18-3, in which ERROR
//! takes precedence over RANDOM: `random || error` is an error, although some values
//! of the random variables would make the left side true. In Examples 1 and 2 of
//! that clause, Case 2, a null handle in one term of a disjunction is an error
//! "irrespective of the other conditions", including the terms on random variables.
//! Only a known operand that decides the result (0 for `&&`, 1 for `||`) hides an
//! error.
//!
//! A division or remainder by a known 0 is an error even if the dividend is random,
//! because the error follows from the values of the call alone (18.3, 18.5.12).

use crate::evaluate::evaluate;
use crate::model::{BinaryOperator, ConstraintId, Expr, Model, Node};
use crate::request::{Request, Value};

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
    },
}

/// An enabled constraint whose evaluation is an error (18.5.12), which fails the call.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct InvalidConstraint(pub(crate) ConstraintId);

/// Evaluates what `request` determines. The error is the first enabled constraint that
/// is one, even if an earlier constraint is false.
///
/// Panics if `request` does not fit `model`, as described at [`Request`].
pub(crate) fn settle(model: &Model, request: Request) -> Result<Settled, InvalidConstraint> {
    check(model, request);
    let values = values(model, request.values);
    let mut constraints = Vec::new();
    let mut is_false = false;
    let enabled = model.constraints().zip(request.enabled);
    for ((id, expr), _) in enabled.filter(|&(_, &enabled)| enabled) {
        match values[expr.index()] {
            Value::Error => return Err(InvalidConstraint(id)),
            Value::Known(0) => is_false = true,
            Value::Known(_) => {}
            Value::Random => constraints.push(expr),
        }
    }
    let random = request.values.iter().enumerate();
    let random = random.filter(|&(_, &value)| value == Value::Random);
    constraints.extend(random.filter_map(|(number, _)| model.declared(number)));
    Ok(if is_false {
        Settled::NoSolution
    } else {
        Settled::Open {
            values,
            constraints,
        }
    })
}

/// Panics unless there is one value per variable, each known value fits its variable,
/// and there is one flag per constraint.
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
        model.constraints().count(),
        "wrong number of enable flags"
    );
}

/// The value of every expression, given those of the variables.
fn values(model: &Model, variables: &[Value]) -> Vec<Value> {
    let mut values: Vec<Value> = Vec::with_capacity(model.nodes().len());
    for (node, width) in model.nodes() {
        let value = match node {
            Node::Variable(number) => variables[*number],
            _ => {
                let operand = |expr: Expr| {
                    let known = match values[expr.index()] {
                        Value::Known(value) => Some(value),
                        Value::Random | Value::Error => None,
                    };
                    (model.width(expr), known)
                };
                // Variables are handled above, so `evaluate` needs none. It has a
                // result without all operands only where the known ones decide it.
                match evaluate(node, *width, &[], operand) {
                    Some(value) => Value::Known(value),
                    None => undecided(node, &values),
                }
            }
        };
        values.push(value);
    }
    values
}

/// The value of an operator whose known operands do not decide a result.
fn undecided(node: &Node, values: &[Value]) -> Value {
    // With a known condition only the selected operand counts (11.4.11), so an error
    // in the other one is hidden.
    if let Node::Select {
        condition,
        then,
        otherwise,
    } = node
        && let Value::Known(condition) = values[condition.index()]
    {
        let selected = if condition == 1 { then } else { otherwise };
        return values[selected.index()];
    }
    if let Node::Binary {
        operator, right, ..
    } = node
        && matches!(
            operator,
            BinaryOperator::DivideUnsigned
                | BinaryOperator::RemainderUnsigned
                | BinaryOperator::DivideSigned
                | BinaryOperator::RemainderSigned
        )
        && values[right.index()] == Value::Known(0)
    {
        return Value::Error;
    }
    let any = |wanted| node.operands().any(|expr| values[expr.index()] == wanted);
    // An error wins over a random operand (Figure 18-3). If there is neither, all
    // operands are known and the operator is undefined for them, which is an error
    // too (11.4.3, 18.5.12).
    if !any(Value::Error) && any(Value::Random) {
        Value::Random
    } else {
        Value::Error
    }
}

#[cfg(test)]
mod tests;
