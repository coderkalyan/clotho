// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::error::Error;
use std::fmt;
use std::ops::Deref;

use crate::dist;
use crate::model::{BlockId, ConstraintId, Model};
use crate::narrow::{Narrowed, Work};
use crate::random::{Choose, RandomSource, Uniform};
use crate::request::{Request, Value};
use crate::settle::{InvalidConstraint, Settled, Unsettled, settle};
use crate::soft;
use crate::steps::{self, Drawing, Drawn};

/// The [`Work`] after which a call stops: narrowing's rule applications, the tables
/// of sum steps and [`Plan::cost`] for each try. The rest of planning is not charged.
/// It bounds the time of a call that finds no solution.
const WORK_LIMIT: u64 = 200_000;

/// Why [`Solver::solve`] has no answer.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SolveError {
    /// Evaluating this constraint is an error that does not depend on the random
    /// variables (18.5.12).
    InvalidConstraint(ConstraintId),
    /// The variable orderings in force are circular (18.5.9); this is the block of one
    /// that is on the cycle.
    CircularOrder(BlockId),
    /// The condition of a `disable soft` in this block is an error.
    InvalidDisable(BlockId),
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
            SolveError::CircularOrder(block) => write!(
                f,
                "the variable ordering of block {} is circular",
                block.index()
            ),
            SolveError::InvalidDisable(block) => write!(
                f,
                "the condition of a disable soft in block {} is an error",
                block.index()
            ),
            SolveError::LimitReached => {
                f.write_str("no solution was found within the limit of work")
            }
        }
    }
}

impl Error for SolveError {}

/// The values that a call found, one per variable in the order they were made. It
/// reads as a slice of them.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Solution<'a> {
    /// The values.
    pub values: &'a [u64],
    /// Whether the values may be drawn with other probabilities than the variable
    /// orderings and distributions ask for. They are legal in any case.
    ///
    /// Distributions that are taken one after the other, being too large to fit
    /// together, set it only if an item of a later one that was possible by itself was
    /// excluded by the earlier choices. Within an item, values can then be uneven
    /// without it.
    pub approximate: bool,
}

impl Deref for Solution<'_> {
    type Target = [u64];

    fn deref(&self) -> &[u64] {
        self.values
    }
}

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
    /// equally likely (18.5.9) unless variable orderings say otherwise; `None` if
    /// there is no solution.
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
    ) -> Result<Option<Solution<'_>>, SolveError> {
        // A `disable soft` under a random condition changes the constraints.
        let relaxed;
        let mut model = &self.model;
        let relaxations = soft::relaxations(model, request);
        if !relaxations.is_empty() {
            relaxed = model.relaxed(&relaxations);
            model = &relaxed;
            self.buffer.resize(model.nodes().len(), None);
        }
        let settled = settle(model, request).map_err(|error| match error {
            Unsettled::Constraint(id) => SolveError::InvalidConstraint(id),
            Unsettled::Disable(block) => SolveError::InvalidDisable(block),
        })?;
        // A circular order is an error of the call, whatever else is wrong with it.
        let heights = steps::heights(model, request).map_err(SolveError::CircularOrder)?;
        let Settled::Open {
            values,
            mut constraints,
            soft,
            mut dropped,
        } = settled
        else {
            return Ok(None);
        };
        let mut approximate = false;
        if !soft.is_empty() {
            let (kept, unproved) = soft::kept(model, &values, &constraints, &soft);
            approximate = unproved;
            for &(id, _) in &soft {
                dropped[id.index()] = true;
            }
            for (id, expr) in kept {
                dropped[id.index()] = false;
                constraints.push(expr);
            }
        }
        let (choices, rounded) = dist::choices(model, request, &values, &dropped)
            .map_err(|InvalidConstraint(id)| SolveError::InvalidConstraint(id))?;
        let weighted: Vec<_> = choices
            .iter()
            .flat_map(|choice| {
                let fixed = [Some(choice.expr), choice.guard];
                fixed
                    .into_iter()
                    .flatten()
                    .chain(choice.random.iter().copied())
            })
            .collect();
        let mut work = Work::new(WORK_LIMIT);
        let Some(narrowed) =
            Narrowed::new_keeping(model, &values, &constraints, &weighted, &mut work)
        else {
            return Ok(None);
        };

        self.solution.clear();
        let given = request.values.iter().map(|&value| match value {
            Value::Known(value) => value,
            // `draw` writes the random ones.
            Value::Random | Value::Error => 0,
        });
        self.solution.extend(given);
        let drawing = Drawing {
            model,
            heights: &heights,
            choices: &choices,
            approximate: approximate || rounded,
            unchosen: None,
            choose: Uniform::new(random),
            work,
            buffer: &mut self.buffer,
            solution: &mut self.solution,
        };
        let approximate = draw(drawing, &narrowed, request.values)?;
        Ok(approximate.map(|approximate| Solution {
            values: &self.solution,
            approximate,
        }))
    }
}

/// Writes into the solution a value for every variable that is random in `values`,
/// all solutions of `narrowed` equally likely unless orderings say otherwise. `None`:
/// there is no solution. Otherwise whether the probabilities are approximate.
fn draw(
    mut drawing: Drawing<impl Choose>,
    narrowed: &Narrowed,
    values: &[Value],
) -> Result<Option<bool>, SolveError> {
    let model = drawing.model;
    for (number, (&variable, &value)) in model.variables().iter().zip(values).enumerate() {
        // A variable with one possible value is in no group.
        if value == Value::Random
            && let Some(Some(only)) = narrowed.decided(variable)
        {
            drawing.solution[number] = only;
        }
    }
    // The solutions are the combinations of one solution of each group, so drawing
    // each group on its own keeps the distribution.
    for group in narrowed.linked_groups(model, &steps::links(drawing.choices)) {
        let mut drawn = drawing.steps(narrowed, &group);
        if drawn == Drawn::OutOfWork && (drawing.is_ordered(&group) || drawing.is_weighted(&group))
        {
            // Neither an ordering nor a weight makes a call fail: draw the group
            // without them, with the work that a call without them has.
            drawing.approximate = true;
            drawing.work = Work::new(WORK_LIMIT);
            drawn = drawing.plain(narrowed, &group);
        }
        match drawn {
            Drawn::Done => {}
            Drawn::NoSolution => return Ok(None),
            Drawn::OutOfWork => return Err(SolveError::LimitReached),
        }
    }
    Ok(Some(drawing.approximate))
}

#[cfg(test)]
mod tests;
