// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::error::Error;
use std::fmt;

use crate::draw::Plan;
use crate::model::{ConstraintId, Model, Node};
use crate::narrow::{Narrowed, Work};
use crate::random::{Choose, RandomSource, Uniform};
use crate::request::{Request, Value};
use crate::settle::{InvalidConstraint, Settled, settle};

/// The [`Work`] after which a call stops: narrowing's rule applications, the tables
/// of sum steps and [`Plan::cost`] for each try. The rest of planning is not charged.
/// It bounds the work of a call that finds no solution. Work is a count and not a
/// time, so a call stops at the same place on every machine.
const WORK_LIMIT: u64 = 150_000;

/// Why [`Solver::solve`] has no answer.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub enum SolveError {
    /// Evaluating this constraint is an error that does not depend on the random
    /// variables (18.5.12).
    InvalidConstraint(ConstraintId),
    /// No solution was found within the limit of work, and none was ruled out.
    LimitReached,
}

impl fmt::Display for SolveError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            SolveError::InvalidConstraint(constraint) => write!(
                f,
                "evaluating constraint {} is an error that does not depend on the random variables",
                constraint.index()
            ),
            SolveError::LimitReached => {
                f.write_str("no solution was found within the limit of work")
            }
        }
    }
}

impl Error for SolveError {}

/// Draws values that satisfy the constraints of a [`Model`].
#[derive(Clone, Debug)]
pub struct Solver {
    model: Model,
    /// What [`solve`](Self::solve) returns, kept to reuse its allocation.
    solution: Vec<u64>,
    /// What the plans work in, kept likewise.
    buffer: Vec<Option<u64>>,
}

impl Solver {
    /// A solver for `model`.
    pub fn new(model: Model) -> Solver {
        Solver {
            solution: Vec::new(),
            buffer: vec![None; model.nodes().len()],
            model,
        }
    }

    /// The model that is solved.
    pub fn model(&self) -> &Model {
        &self.model
    }

    /// Values for every variable that satisfy the enabled constraints, all solutions
    /// equally likely (18.5.9); `None` if there is no solution.
    ///
    /// The values are in the order the variables were made. A known variable has its
    /// value, and one whose value is [`Value::Error`] has 0. The random bits read
    /// depend only on the model, the request and what the source returns.
    ///
    /// Panics if `request` does not fit the model, as described at [`Request`].
    pub fn solve(
        &mut self,
        request: Request<'_>,
        random: &mut impl RandomSource,
    ) -> Result<Option<&[u64]>, SolveError> {
        let model = &self.model;
        let settled = settle(model, request)
            .map_err(|InvalidConstraint(id)| SolveError::InvalidConstraint(id))?;
        let Settled::Open {
            values,
            constraints,
        } = settled
        else {
            return Ok(None);
        };
        let mut work = Work::new(WORK_LIMIT);
        let Some(narrowed) = Narrowed::new(model, &values, &constraints, &mut work) else {
            return Ok(None);
        };

        self.solution.clear();
        let given = request.values.iter().map(|&value| match value {
            Value::Known(value) => value,
            // `draw` writes the random ones.
            Value::Random | Value::Error => 0,
        });
        self.solution.extend(given);
        let found = draw(
            model,
            &narrowed,
            request.values,
            &mut Uniform::new(random),
            &mut work,
            &mut self.buffer,
            &mut self.solution,
        )?;
        Ok(found.then_some(self.solution.as_slice()))
    }
}

/// Writes into `solution` a value for every variable that is random in `values`, all
/// solutions of `narrowed` equally likely. `false`: there is no solution.
fn draw(
    model: &Model,
    narrowed: &Narrowed,
    values: &[Value],
    choose: &mut impl Choose,
    work: &mut Work,
    buffer: &mut [Option<u64>],
    solution: &mut [u64],
) -> Result<bool, SolveError> {
    for (number, (&variable, &value)) in model.variables().iter().zip(values).enumerate() {
        // A variable with one possible value is in no group.
        if value == Value::Random
            && let Some(Some(only)) = narrowed.decided(variable)
        {
            solution[number] = only;
        }
    }
    // The solutions are the combinations of one solution of each group, so drawing
    // each group uniformly and on its own draws them uniformly.
    for group in narrowed.groups(model) {
        let Some(plan) = Plan::new(model, narrowed, &group) else {
            return Ok(false);
        };
        work.spend(plan.build_cost());
        loop {
            let found = plan.attempt(buffer, choose);
            work.spend(plan.cost());
            if found {
                break;
            }
            // Only after a miss, so a try that cannot miss is always made.
            if work.is_spent() {
                return Err(SolveError::LimitReached);
            }
        }
        for (&variable, value) in plan.variables().iter().zip(plan.values(buffer)) {
            let Node::Variable(number) = *model.node(variable) else {
                unreachable!("a group holds variables");
            };
            solution[number] = value;
        }
    }
    Ok(true)
}

#[cfg(test)]
mod tests;
