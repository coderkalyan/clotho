// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::error::Error;
use std::fmt;

use crate::budget::{Budget, DRAW_LIMIT};
use crate::model::{ConstraintId, Model};
use crate::prepare::{Layout, Prepared, Scratch, prepare};
use crate::random::{RandomSource, Uniform};
use crate::request::{Request, Value};
use crate::settle::{Unsettled, check};
use crate::steps::{Drawing, Drawn};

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
    /// What [`solve`](Self::solve) returns, kept to reuse its allocation, as is the
    /// following.
    solution: Vec<u64>,
    scratch: Scratch,
}

impl Solver {
    /// A solver for `model`.
    pub fn new(model: Model) -> Solver {
        Solver {
            model,
            solution: Vec::new(),
            scratch: Scratch::default(),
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
    /// Each set of random variables that constraints connect has its own limit of
    /// work, so a call does not reach it for having many of them.
    ///
    /// Panics if `request` does not fit the model, as described at [`Request`].
    pub fn solve(
        &mut self,
        request: Request<'_>,
        random: &mut impl RandomSource,
    ) -> Result<Option<&[u64]>, SolveError> {
        let model = &self.model;
        check(model, request);
        let layout = Layout::new(model, request);
        let prepared: Vec<Prepared> = (layout.components.iter())
            .map(|component| prepare(model, request, component, &mut self.scratch))
            .collect();
        let buffer = &mut self.scratch.buffer;
        let found = draw(
            model,
            &prepared,
            request,
            random,
            buffer,
            &mut self.solution,
        )?;
        Ok(found.then_some(self.solution.as_slice()))
    }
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
    // constraint that is false or narrowing.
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
    if buffer.len() < model.nodes().len() {
        buffer.resize(model.nodes().len(), None);
    }
    let mut drawing = Drawing {
        model,
        choose: Uniform::new(random),
        work: Budget::new(DRAW_LIMIT),
        buffer,
        solution,
    };
    for prepared in prepared {
        let Prepared::Ready(open) = prepared else {
            unreachable!("every component has a problem to draw");
        };
        // Each component has the whole limit, so that a call does not run out of work
        // for having many of them. What preparing it took is part of it.
        drawing.work = Budget::new(DRAW_LIMIT);
        drawing.work.spend(open.work);
        match drawing.component(open) {
            Drawn::Done => {}
            Drawn::NoSolution => return Ok(false),
            Drawn::OutOfWork => return Err(SolveError::LimitReached),
        }
    }
    Ok(true)
}

#[cfg(test)]
mod tests;
