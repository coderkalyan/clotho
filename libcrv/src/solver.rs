// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::error::Error;
use std::fmt;

use crate::budget::{Budget, DRAW_LIMIT};
use crate::join::{Joined, join};
use crate::model::{BinaryOperator, ConstraintId, Expr, Model, Node};
use crate::prepare::{Layout, Prepared, Scratch, prepare};
use crate::random::{RandomSource, Uniform};
use crate::request::{ModelId, Part, Request, Value};
use crate::settle::{Unsettled, evaluate_states};
use crate::steps::{Drawing, Drawn};

/// Why [`Solver::solve`] has no answer.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SolveError {
    /// Evaluating this constraint is an error that does not depend on the random
    /// variables (18.5.12).
    InvalidConstraint {
        /// The number of the part in the call, from 0.
        part: usize,
        /// The constraint of that part's model.
        constraint: ConstraintId,
    },
    /// No solution was found within the limit of work, and none was ruled out.
    LimitReached,
}

impl fmt::Display for SolveError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            SolveError::InvalidConstraint { part, constraint } => write!(
                f,
                "evaluating constraint {} of part {part} is an error that does not depend on \
                 the random variables",
                constraint.index()
            ),
            SolveError::LimitReached => {
                f.write_str("no solution was found within the limit of work")
            }
        }
    }
}

impl Error for SolveError {}

/// The value of an expression that known operands decide while another is random: a bit-wise
/// and or or, and a select, as an implication is, whose arms agree.
fn absorbed(model: &Model, expr: Expr, values: &[Value]) -> Option<Value> {
    let node = &model.nodes()[expr.index()].0;
    if let Node::Select {
        condition,
        then,
        otherwise,
    } = node
    {
        let value = values[then.index()];
        let agree = matches!(value, Value::Known(_)) && value == values[otherwise.index()];
        return (agree && values[condition.index()] != Value::Error).then_some(value);
    }
    let Node::Binary {
        operator,
        left,
        right,
    } = node
    else {
        return None;
    };
    let decides = match operator {
        BinaryOperator::And => Value::Known(0),
        BinaryOperator::Or => Value::Known(model.width(expr).max_value()),
        _ => return None,
    };
    [(left, right), (right, left)]
        .iter()
        .any(|(one, other)| values[one.index()] == decides && values[other.index()] != Value::Error)
        .then_some(decides)
}

/// Draws values that satisfy the constraints of models.
#[derive(Clone, Debug, Default)]
pub struct Solver {
    /// Each at its [`ModelId::index`].
    models: Vec<Model>,
    scratch: Scratch,
    /// What [`solve`](Self::solve) returns, kept to reuse its allocation, as are the
    /// following.
    solution: Vec<u64>,
    /// The values and flags of a joined model, and its solution.
    values: Vec<Value>,
    enabled: Vec<bool>,
    joint: Vec<u64>,
}

impl Solver {
    /// A solver without models.
    pub fn new() -> Solver {
        Solver::default()
    }

    /// Takes `model`, to be solved in later calls.
    pub fn add(&mut self, model: Model) -> ModelId {
        self.models.push(model);
        ModelId(self.models.len() - 1)
    }

    /// The model with this id. Panics if the id is of another solver and out of range.
    pub fn model(&self, id: ModelId) -> &Model {
        &self.models[id.0]
    }

    /// The id with this [`ModelId::index`], or `None` if the solver has no such model.
    pub fn model_id(&self, number: u32) -> Option<ModelId> {
        let number = number as usize;
        (number < self.models.len()).then_some(ModelId(number))
    }

    /// The value of every expression of a model, at its [`Expr::number`], in a call
    /// that gives its variables `values`: what these determine without solving. An
    /// expression that depends on a variable whose value is [`Value::Random`] can be
    /// [`Value::Random`]; the errors are those of 18.5.12.
    ///
    /// This asks whether an expression has one value whatever the random variables are,
    /// so a known 0 also decides a bit-wise and, and a known value of all ones a
    /// bit-wise or (Table 11-11), which [`solve`](Self::solve) does not do.
    ///
    /// Panics unless there is one value per variable.
    pub fn evaluate(&mut self, model: ModelId, values: &[Value]) -> &[Value] {
        let model = &self.models[model.0];
        assert_eq!(
            values.len(),
            model.variables().len(),
            "one value per variable"
        );
        let count = model.nodes().len();
        self.values.clear();
        self.values.resize(count, Value::Random);
        for index in 0..count {
            let expr = model.expression(index);
            evaluate_states(model, values, std::iter::once(expr), &mut self.values);
            if self.values[index] == Value::Random
                && let Some(decided) = absorbed(model, expr, &self.values)
            {
                self.values[index] = decided;
            }
        }
        &self.values
    }

    /// Values for every variable of the parts that satisfy the enabled constraints of
    /// all of them, all solutions equally likely (18.5.9); `None` if there is no
    /// solution.
    ///
    /// The values are those of the variables of the first part in the order they were
    /// made, then those of the second, and so on; a linked variable has the value of
    /// the one it is. A known variable has its value, and one whose value is
    /// [`Value::Error`] has 0. The random bits read depend only on the models, the
    /// parts and what the source returns.
    ///
    /// A call of several parts solves the model that they make together.
    ///
    /// Each set of random variables that constraints connect has its own limit of
    /// work, so a call does not reach it for having many of them.
    ///
    /// Panics if a part is not as described at [`Part`].
    pub fn solve(
        &mut self,
        parts: &[Part<'_>],
        random: &mut impl RandomSource,
    ) -> Result<Option<&[u64]>, SolveError> {
        for (number, part) in parts.iter().enumerate() {
            check_part(number, &self.models[part.model.0], part);
        }
        // One part without links is its model as it is.
        if let [part] = parts
            && part.links.is_empty()
        {
            let model = &self.models[part.model.0];
            let request = Request {
                values: part.values,
                enabled: part.enabled,
            };
            let found = solve_model(
                model,
                request,
                random,
                &mut self.scratch,
                &mut self.solution,
            )?;
            return Ok(found.then_some(self.solution.as_slice()));
        }
        let models = &self.models;
        let joined = join(models, parts);
        merge(&joined, parts, &mut self.values, &mut self.enabled);
        let request = Request {
            values: &self.values,
            enabled: &self.enabled,
        };
        let found = solve_model(
            &joined.model,
            request,
            random,
            &mut self.scratch,
            &mut self.joint,
        )
        .map_err(|error| in_parts(error, models, parts))?;
        self.solution.clear();
        if found {
            let joint = joined.variables.iter().map(|&number| self.joint[number]);
            self.solution.extend(joint);
        }
        Ok(found.then_some(self.solution.as_slice()))
    }
}

/// The values and flags of a call of the model that `joined` the parts make.
fn merge(joined: &Joined, parts: &[Part], values: &mut Vec<Value>, enabled: &mut Vec<bool>) {
    values.clear();
    let given = parts.iter().flat_map(|part| part.values);
    for (&number, &value) in joined.variables.iter().zip(given) {
        // The first of the linked variables gives the value.
        if number == values.len() {
            values.push(value);
        }
    }
    enabled.clear();
    enabled.extend(parts.iter().flat_map(|part| part.enabled));
}

/// Panics unless part `number` of a call has one value per variable and one flag per
/// block of its model, and each known value fits its variable. A linked variable's
/// value is ignored.
fn check_part(number: usize, model: &Model, part: &Part) {
    let variables = model.variables();
    assert_eq!(
        part.values.len(),
        variables.len(),
        "wrong number of values in part {number}"
    );
    assert_eq!(
        part.enabled.len(),
        model.blocks(),
        "wrong number of enable flags in part {number}"
    );
    for (variable, (&expr, &value)) in variables.iter().zip(part.values).enumerate() {
        if let Value::Known(value) = value
            && value > model.width(expr).max_value()
        {
            let linked = part.links.iter().any(|link| link.variable == variable);
            assert!(
                linked,
                "value {value} of variable {variable} of part {number} does not fit"
            );
        }
    }
}

/// The error of the joined model in the numbers of the parts.
fn in_parts(error: SolveError, models: &[Model], parts: &[Part]) -> SolveError {
    match error {
        SolveError::InvalidConstraint { constraint, .. } => {
            // Each part has its constraints in the joined model after those before it.
            let mut number = constraint.index();
            for (part, each) in parts.iter().enumerate() {
                let count = models[each.model.0].constraints().count();
                if number < count {
                    let constraint = ConstraintId(number);
                    return SolveError::InvalidConstraint { part, constraint };
                }
                number -= count;
            }
            unreachable!("the joined model has what the parts have")
        }
        SolveError::LimitReached => error,
    }
}

/// Writes into `solution` a value for every variable of `model`. `false`: there is no
/// solution. The part that an error names is 0.
fn solve_model(
    model: &Model,
    request: Request,
    random: &mut impl RandomSource,
    scratch: &mut Scratch,
    solution: &mut Vec<u64>,
) -> Result<bool, SolveError> {
    let layout = Layout::new(model, request);
    let prepared: Vec<Prepared> = (layout.components.iter())
        .map(|component| prepare(model, request, component, scratch))
        .collect();
    draw(
        model,
        &prepared,
        request,
        random,
        &mut scratch.buffer,
        solution,
    )
}

/// Writes a solution of a prepared call into `solution`. `false`: there is no
/// solution.
fn draw(
    model: &Model,
    prepared: &[Prepared],
    request: Request,
    random: &mut impl RandomSource,
    buffer: &mut Vec<Option<u64>>,
    solution: &mut Vec<u64>,
) -> Result<bool, SolveError> {
    // Of the errors and the proofs that there is no solution, the first in this order
    // counts, whichever component it is from: an error that settling finds, a
    // constraint that is false, narrowing or planning.
    let failed = prepared.iter().filter_map(|prepared| match prepared {
        Prepared::Failed(failed) => Some(*failed),
        _ => None,
    });
    if let Some(failed) = failed.min_by_key(Unsettled::rank) {
        return Err(failed.error());
    }
    if !(prepared.iter()).all(|prepared| matches!(prepared, Prepared::Ready(_))) {
        return Ok(false);
    }

    solution.clear();
    let given = request.values.iter().map(|&value| match value {
        Value::Known(value) => value,
        // Drawing writes the random ones.
        Value::Random | Value::Error => 0,
    });
    solution.extend(given);
    let mut drawing = Drawing {
        model,
        choose: Uniform::new(random),
        // Each component sets its own.
        work: Budget::default(),
        buffer,
        solution,
    };
    for prepared in prepared {
        let Prepared::Ready(open) = prepared else {
            unreachable!("every component has a problem to draw");
        };
        // Each component has the whole limit, so that a call does not run out of work
        // for having many of them. What narrowing it took is part of it; splitting has
        // a limit of its own.
        drawing.work = Budget::new(DRAW_LIMIT);
        drawing.work.spend(open.work);
        match drawing.component(open) {
            Drawn::Done => {}
            Drawn::OutOfWork => return Err(SolveError::LimitReached),
        }
    }
    Ok(true)
}

#[cfg(test)]
mod tests;
