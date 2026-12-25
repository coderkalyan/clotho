// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::error::Error;
use std::fmt;

use crate::draw::Plan;
use crate::model::{ConstraintId, Model, Node};
use crate::narrow::{Narrowed, Work};
use crate::random::{RandomSource, Uniform};
use crate::request::{Request, Value};
use crate::settle::{InvalidConstraint, Settled, settle};

/// The work after which a call stops trying: the rule applications of narrowing as
/// [`Work`] counts them, plus [`Plan::cost`] for each try. It bounds the time of a
/// call that finds no solution.
const WORK_LIMIT: u64 = 200_000;

/// Why [`Solver::solve`] has no answer.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub enum SolveError {
    /// Evaluating this constraint fails whatever the random variables are (18.5.12).
    InvalidConstraint(ConstraintId),
    /// No solution was found within the limit of work, and none was ruled out.
    LimitReached,
}

impl fmt::Display for SolveError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            SolveError::InvalidConstraint(constraint) => write!(
                f,
                "evaluating constraint {} fails whatever the random variables are",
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
}

impl Solver {
    /// A solver for `model`.
    pub fn new(model: Model) -> Solver {
        Solver {
            model,
            solution: Vec::new(),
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
        let mut work = Work::default();
        let Some(narrowed) = Narrowed::new(model, &values, &constraints, &mut work) else {
            return Ok(None);
        };

        let variables = model.variables().iter().zip(request.values);
        self.solution.clear();
        self.solution
            .extend(variables.map(|(&variable, &value)| match value {
                Value::Known(value) => value,
                Value::Error => 0,
                // Either narrowing left one value, or the variable is in a group and
                // drawing the group overwrites this.
                Value::Random => narrowed.decided(variable).flatten().unwrap_or(0),
            }));

        // The solutions are the combinations of one solution of each group, so
        // drawing each group uniformly and on its own draws them uniformly.
        let mut choose = Uniform::new(random);
        let mut spent_on_tries = 0;
        for group in narrowed.groups(model) {
            let mut plan = Plan::new(model, &narrowed, &group);
            loop {
                let found = plan.attempt(&mut choose);
                spent_on_tries += plan.cost();
                if found {
                    break;
                }
                // Only after a miss, so a try that cannot miss is always made.
                if work.used() + spent_on_tries >= WORK_LIMIT {
                    return Err(SolveError::LimitReached);
                }
            }
            for (&variable, value) in plan.variables().iter().zip(plan.values()) {
                let Node::Variable(number) = *model.node(variable) else {
                    unreachable!("a group holds variables");
                };
                self.solution[number] = value;
            }
        }
        Ok(Some(&self.solution))
    }
}

#[cfg(test)]
mod tests;
