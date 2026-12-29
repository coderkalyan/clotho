// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::error::Error;
use std::fmt;

use crate::budget::{Budget, DRAW_LIMIT};
use crate::join::{Joined, join};
use crate::model::{ConstraintId, Model};
use crate::prepare::{Layout, Prepared, Scratch, prepare};
use crate::random::{RandomSource, Uniform};
use crate::request::{ModelId, Part, Request, Value};
use crate::settle::Unsettled;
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
    /// The call needs a distribution that this version does not draw: one with a
    /// condition, weight or bound that depends on random variables, or one that
    /// shares them with another.
    Unsupported {
        /// The number of the part in the call, from 0.
        part: usize,
        /// The constraint of that part's model.
        constraint: ConstraintId,
    },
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
            SolveError::Unsupported { part, constraint } => write!(
                f,
                "constraint {} of part {part} is a distribution that is not supported: its \
                 condition, a weight or a bound is random, or it shares random variables with \
                 another",
                constraint.index()
            ),
        }
    }
}

impl Error for SolveError {}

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

    /// Values for every variable of the parts that satisfy the enabled constraints of
    /// all of them, all solutions equally likely (18.5.9) but for what a
    /// [`dist`](crate::ModelBuilder::dist) weighs; `None` if there is no solution.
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
    // Each part has its constraints in the joined model after those before it.
    let find = |constraint: ConstraintId| {
        let mut number = constraint.index();
        for (part, each) in parts.iter().enumerate() {
            let count = models[each.model.0].constraints().count();
            if number < count {
                return (part, ConstraintId(number));
            }
            number -= count;
        }
        unreachable!("the joined model has what the parts have")
    };
    match error {
        SolveError::InvalidConstraint { constraint, .. } => {
            let (part, constraint) = find(constraint);
            SolveError::InvalidConstraint { part, constraint }
        }
        SolveError::Unsupported { constraint, .. } => {
            let (part, constraint) = find(constraint);
            SolveError::Unsupported { part, constraint }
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
    draw(model, &prepared, request, random, scratch, solution)
}

/// Writes a solution of a prepared call into `solution`. `false`: there is no
/// solution.
fn draw(
    model: &Model,
    prepared: &[Prepared],
    request: Request,
    random: &mut impl RandomSource,
    scratch: &mut Scratch,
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
        scratch,
        solution,
    };
    // A proof that there is no solution counts before a component that the work ran
    // out for. Only drawing one with a distribution can still find such a proof.
    let mut out_of_work = false;
    for prepared in prepared {
        let Prepared::Ready(open) = prepared else {
            unreachable!("every component has a problem to draw");
        };
        // Each component has the whole limit, so that a call does not run out of work
        // for having many of them. What narrowing it took is part of it; splitting has
        // a limit of its own.
        if out_of_work && open.dists.is_empty() {
            continue;
        }
        drawing.work = Budget::new(DRAW_LIMIT);
        drawing.work.spend(open.work);
        match drawing.component(open) {
            Drawn::Done => {}
            Drawn::OutOfWork => out_of_work = true,
            Drawn::NoSolution => return Ok(false),
        }
    }
    if out_of_work {
        return Err(SolveError::LimitReached);
    }
    Ok(true)
}

#[cfg(test)]
mod tests;
