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
use crate::model::{ConstraintId, Distribution, Expr, Guard, Model, Node, Soft, SoftKind};
use crate::request::{Cause, Value};
use crate::soft::SoftOutcome;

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

    /// The constraint whose evaluation is the error.
    pub(crate) fn constraint(self) -> ConstraintId {
        let Unsettled::Constraint(constraint) = self;
        constraint
    }
}

/// What [`settle_within`] leaves to be solved.
pub(crate) struct Open {
    /// The hard distributions that weigh values of random variables.
    pub(crate) dists: Vec<ConstraintId>,
    /// The soft constraints that can hold or not, or that weigh, each with its
    /// expression, in the order they were made.
    pub(crate) softs: Vec<(ConstraintId, Expr)>,
    /// What has become of the others.
    pub(crate) outcomes: Vec<(ConstraintId, SoftOutcome)>,
}

/// The expressions and constraints of a part of a model.
pub(crate) struct Within<'a> {
    /// In ascending order, every operand of one of them among them.
    pub(crate) expressions: &'a [Expr],
    /// The enabled constraints among them, in the order they were made.
    pub(crate) constraints: &'a [(ConstraintId, Expr)],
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
    let mut is_false = false;
    let mut dists = Vec::new();
    let mut softs = Vec::new();
    let mut outcomes = Vec::new();
    for &(id, expr) in within.constraints {
        // An operand of `disable soft` that selects no variable is an evaluation error
        // (18.5.13.2, docs/lrm/1009.md), unless a condition on state removes the statement.
        if let Some(Soft {
            kind: SoftKind::Disable { guard, operands },
            ..
        }) = model.soft(id)
            && guard.is_none_or(|guard| values[guard.live.index()] != Value::Known(0))
            && operands.iter().any(|&operand| {
                matches!(*model.node(operand), Node::Variable(number)
                    if matches!(variables[number], Value::Error(_)))
            })
        {
            return Err(Unsettled::Constraint(id));
        }
        if let Some(Soft {
            kind:
                SoftKind::Prefer {
                    guard,
                    condition,
                    disables,
                    written,
                },
            ..
        }) = model.soft(id)
        {
            let soft = Preference {
                guard: guard.map(|guard| guard.live),
                condition: *condition,
                disables,
                written: written.map(|(guard, _)| guard),
                dist: model.dist(id),
            };
            match soft
                .settle(values)
                .map_err(|Invalid| Unsettled::Constraint(id))?
            {
                Settled::Absent => {}
                Settled::Done(outcome) => outcomes.push((id, outcome)),
                Settled::Open => softs.push((id, expr)),
            }
            continue;
        }
        match values[expr.index()] {
            Value::Error(_) => return Err(Unsettled::Constraint(id)),
            Value::Known(0) => is_false = true,
            Value::Known(_) | Value::Random => {}
        }
        if let Some(dist) = model.dist(id)
            && weighs(dist, values)
        {
            dists.push(id);
        }
    }
    Ok((!is_false).then_some(Open {
        dists,
        softs,
        outcomes,
    }))
}

/// A constraint reads an error.
struct Invalid;

/// A soft constraint, as settling takes it.
struct Preference<'a> {
    guard: Option<Expr>,
    condition: Expr,
    disables: &'a [Option<Expr>],
    /// The guard as written.
    written: Option<Guard>,
    dist: Option<&'a Distribution>,
}

enum Settled {
    /// Its guard is false, so there is no constraint (18.5.12).
    Absent,
    Done(SoftOutcome),
    /// A call decides whether to keep it.
    Open,
}

impl Preference<'_> {
    fn settle(&self, values: &[Value]) -> Result<Settled, Invalid> {
        let value = |expr: Expr| values[expr.index()];
        let failed = |expr: Expr| matches!(value(expr), Value::Error(_));
        if self.written.is_some_and(|guard| failed(guard.on)) {
            return Err(Invalid);
        }
        // An error in the condition of a `disable soft` is that constraint's, which
        // fails the call: nothing is decided here.
        if self
            .disables
            .iter()
            .any(|disable| disable.is_some_and(failed))
        {
            return Ok(Settled::Absent);
        }
        let guard = self.guard.map(value);
        if guard == Some(Value::Known(0)) {
            let applies =
                |disable: &Option<Expr>| disable.is_none_or(|d| value(d) == Value::Known(1));
            // `guard` also requires that no `disable soft` applies.
            let own = self.written.map(|guard| value(guard.live)) != Some(Value::Known(0));
            return Ok(match own && self.disables.iter().any(applies) {
                true => Settled::Done(SoftOutcome::Disabled),
                false => Settled::Absent,
            });
        }
        // The condition reads all that follows `soft`, of a `dist` also the items
        // (docs/lrm/989.md, docs/lrm/997.md).
        match value(self.condition) {
            // There is nothing to prefer (18.5.13.1).
            Value::Error(Cause::Missing) => return Ok(Settled::Done(SoftOutcome::Missing)),
            Value::Error(Cause::Invalid) => return Err(Invalid),
            Value::Known(_) | Value::Random => {}
        }
        let applies = matches!(guard, None | Some(Value::Known(_)));
        let weighs = self.dist.is_some_and(|dist| weighs(dist, values));
        Ok(match value(self.condition) {
            _ if weighs => Settled::Open,
            Value::Known(0) if applies => Settled::Done(SoftOutcome::Conflict),
            Value::Known(0) => Settled::Open,
            Value::Known(_) => Settled::Done(SoftOutcome::Kept),
            _ => Settled::Open,
        })
    }
}

/// Whether a distribution weighs the values of random variables in this call. Without
/// a random variable in its expression, or where its condition is 0, it is only the
/// membership test.
pub(crate) fn weighs(dist: &Distribution, values: &[Value]) -> bool {
    let known = |expr: Expr| match values[expr.index()] {
        Value::Known(value) => Some(value),
        Value::Random | Value::Error(_) => None,
    };
    dist.applies(known) != Some(false) && values[dist.expr.index()] == Value::Random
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
