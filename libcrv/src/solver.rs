// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::collections::HashMap;
use std::error::Error;
use std::fmt;
use std::ops::Deref;

use crate::join::{Joined, join};
use crate::model::{BlockId, ConstraintId, Model};
use crate::narrow::{Narrowed, Work};
use crate::random::{Choose, RandomSource, Uniform};
use crate::request::{ModelId, Part, Request, Value};
use crate::settle::{InvalidConstraint, Settled, settle};
use crate::steps::{self, Drawing, Drawn};

/// The [`Work`] after which a call stops: narrowing's rule applications, the tables
/// of sum steps and [`Plan::cost`] for each try. The rest of planning is not charged.
/// It bounds the time of a call that finds no solution.
const WORK_LIMIT: u64 = 200_000;

/// The most that the joined models a [`Solver`] keeps may have in expressions, plus
/// the numbers that say which parts each is of. A join that goes beyond it first drops
/// all that are kept. A single join that is larger is kept until the next one.
const KEPT_LIMIT: usize = 1 << 20;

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
    /// The variable orderings in force are circular (18.5.9).
    CircularOrder {
        /// The number of the part in the call, from 0.
        part: usize,
        /// The block of that part's model with an ordering on the cycle.
        block: BlockId,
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
            SolveError::CircularOrder { part, block } => write!(
                f,
                "the variable ordering of block {} of part {part} is circular",
                block.index()
            ),
            SolveError::LimitReached => {
                f.write_str("no solution was found within the limit of work")
            }
        }
    }
}

impl Error for SolveError {}

/// The values that a call found, as [`Solver::solve`] orders them. It
/// reads as a slice of them.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Solution<'a> {
    /// The values.
    pub values: &'a [u64],
    /// Whether the values may be drawn with other probabilities than the variable
    /// orderings ask for. They are legal in any case.
    pub approximate: bool,
}

impl Deref for Solution<'_> {
    type Target = [u64];

    fn deref(&self) -> &[u64] {
        self.values
    }
}

/// Draws values that satisfy the constraints of models.
#[derive(Clone, Debug)]
pub struct Solver {
    /// Each at its [`ModelId::index`].
    models: Vec<Model>,
    joins: Joins,
    /// What [`solve`](Self::solve) returns, kept to reuse its allocation, as are the
    /// following.
    solution: Vec<u64>,
    /// The values and flags of a joined model, and its solution.
    values: Vec<Value>,
    enabled: Vec<bool>,
    joint: Vec<u64>,
    /// What the plans work in.
    buffer: Vec<Option<u64>>,
}

impl Default for Solver {
    fn default() -> Solver {
        Solver::new()
    }
}

impl Solver {
    /// A solver without models.
    pub fn new() -> Solver {
        Solver {
            models: Vec::new(),
            joins: Joins::new(KEPT_LIMIT),
            solution: Vec::new(),
            values: Vec::new(),
            enabled: Vec::new(),
            joint: Vec::new(),
            buffer: Vec::new(),
        }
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
    /// all of them, all solutions equally likely (18.5.9) unless variable orderings
    /// say otherwise; `None` if there is no solution.
    ///
    /// The values are those of the variables of the first part in the order they were
    /// made, then those of the second, and so on; a linked variable has the value of
    /// the one it is. A known variable has its value, and one whose value is
    /// [`Value::Error`] has 0. The random bits read depend only on the models, the
    /// parts and what the source returns.
    ///
    /// A call of several parts solves the model that they make together. It is made
    /// once for the same models and links and then kept, within a limit on the size of
    /// all that are kept.
    ///
    /// Panics if a part is not as described at [`Part`].
    pub fn solve(
        &mut self,
        parts: &[Part<'_>],
        random: &mut impl RandomSource,
    ) -> Result<Option<Solution<'_>>, SolveError> {
        for part in parts {
            check_lengths(&self.models[part.model.0], part);
        }
        // One part without links is its model as it is.
        if let [part] = parts
            && part.links.is_empty()
        {
            let request = Request {
                values: part.values,
                enabled: part.enabled,
            };
            let approximate = solve_model(
                &self.models[part.model.0],
                request,
                random,
                &mut self.buffer,
                &mut self.solution,
            )?;
            return Ok(approximate.map(|approximate| Solution {
                values: &self.solution,
                approximate,
            }));
        }
        let joined = self.joins.get(&self.models, parts);
        self.values.clear();
        let values = parts.iter().flat_map(|part| part.values);
        for (&number, &value) in joined.variables.iter().zip(values) {
            // The first of the linked variables gives the value.
            if number == self.values.len() {
                self.values.push(value);
            }
        }
        self.enabled.clear();
        let enabled = parts.iter().flat_map(|part| part.enabled);
        self.enabled.extend(enabled);
        let request = Request {
            values: &self.values,
            enabled: &self.enabled,
        };
        let approximate = solve_model(
            &joined.model,
            request,
            random,
            &mut self.buffer,
            &mut self.joint,
        )
        .map_err(|error| in_parts(error, &self.models, parts))?;
        self.solution.clear();
        if approximate.is_some() {
            let joint = joined.variables.iter().map(|&number| self.joint[number]);
            self.solution.extend(joint);
        }
        Ok(approximate.map(|approximate| Solution {
            values: &self.solution,
            approximate,
        }))
    }
}

#[cfg(test)]
impl Solver {
    /// Replaces [`KEPT_LIMIT`].
    pub(crate) fn keep_at_most(&mut self, limit: usize) {
        self.joins.limit = limit;
    }

    /// The number of joins kept.
    pub(crate) fn kept(&self) -> usize {
        self.joins.kept.len()
    }
}

/// The joined models that are kept.
#[derive(Clone, Debug)]
struct Joins {
    /// By the key that [`Joins::get`] makes. It is only looked up and never iterated,
    /// so nothing depends on hash order.
    kept: HashMap<Box<[usize]>, Joined>,
    /// The size of all that are kept, as [`KEPT_LIMIT`] counts it, and the limit.
    size: usize,
    limit: usize,
    /// The key of the call, kept to reuse its allocation.
    key: Vec<usize>,
}

impl Joins {
    fn new(limit: usize) -> Joins {
        Joins {
            kept: HashMap::new(),
            size: 0,
            limit,
            key: Vec::new(),
        }
    }

    /// The join of `parts`, made now unless it is kept.
    fn get(&mut self, models: &[Model], parts: &[Part]) -> &Joined {
        // The models and links, which are all that a join depends on.
        self.key.clear();
        for part in parts {
            self.key.extend([part.model.0, part.links.len()]);
            let links = part.links.iter();
            self.key
                .extend(links.flat_map(|link| [link.variable, link.part, link.other]));
        }
        if !self.kept.contains_key(self.key.as_slice()) {
            let joined = join(models, parts);
            let size = joined.model.nodes().len() + self.key.len();
            if self.size + size > self.limit {
                self.kept.clear();
                self.size = 0;
            }
            self.size += size;
            self.kept.insert(self.key.as_slice().into(), joined);
        }
        &self.kept[self.key.as_slice()]
    }
}

/// Panics unless the part has one value per variable and one flag per block. The
/// lengths of the parts together are not enough, as a part's could make up for
/// another's.
fn check_lengths(model: &Model, part: &Part) {
    assert_eq!(
        part.values.len(),
        model.variables().len(),
        "wrong number of values"
    );
    assert_eq!(
        part.enabled.len(),
        model.blocks(),
        "wrong number of enable flags"
    );
}

/// The error of the joined model in the numbers of the parts.
fn in_parts(error: SolveError, models: &[Model], parts: &[Part]) -> SolveError {
    // The part that has the thing with this number in the joined model, where each
    // part has `count` of them, and its number there.
    let find = |mut number: usize, count: fn(&Model) -> usize| {
        for (part, each) in parts.iter().enumerate() {
            let count = count(&models[each.model.0]);
            if number < count {
                return (part, number);
            }
            number -= count;
        }
        unreachable!("the joined model has what the parts have")
    };
    match error {
        SolveError::InvalidConstraint { constraint, .. } => {
            let (part, number) = find(constraint.index(), |m| m.constraints().count());
            let constraint = ConstraintId(number);
            SolveError::InvalidConstraint { part, constraint }
        }
        SolveError::CircularOrder { block, .. } => {
            let (part, number) = find(block.index(), Model::blocks);
            let block = BlockId(number);
            SolveError::CircularOrder { part, block }
        }
        SolveError::LimitReached => error,
    }
}

/// Writes a solution of `model` into `solution` and returns whether the orderings were
/// given up; `None` if there is no solution. The part that an error names is 0.
fn solve_model(
    model: &Model,
    request: Request<'_>,
    random: &mut impl RandomSource,
    buffer: &mut Vec<Option<u64>>,
    solution: &mut Vec<u64>,
) -> Result<Option<bool>, SolveError> {
    let settled = settle(model, request).map_err(|InvalidConstraint(constraint)| {
        SolveError::InvalidConstraint {
            part: 0,
            constraint,
        }
    })?;
    // A circular order is an error of the call, whatever else is wrong with it.
    let heights = steps::heights(model, request)
        .map_err(|block| SolveError::CircularOrder { part: 0, block })?;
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

    solution.clear();
    let given = request.values.iter().map(|&value| match value {
        Value::Known(value) => value,
        // `draw` writes the random ones.
        Value::Random | Value::Error => 0,
    });
    solution.extend(given);
    // A try reads only what it has written, so models can share the buffer.
    if buffer.len() < model.nodes().len() {
        buffer.resize(model.nodes().len(), None);
    }
    let drawing = Drawing {
        model,
        heights: &heights,
        choose: Uniform::new(random),
        work,
        buffer,
        solution,
    };
    draw(drawing, &narrowed, request.values)
}

/// Writes into the solution a value for every variable that is random in `values`,
/// all solutions of `narrowed` equally likely unless orderings say otherwise. `None`:
/// there is no solution. Otherwise whether the orderings were given up.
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
    let mut approximate = false;
    // The solutions are the combinations of one solution of each group, so drawing
    // each group on its own keeps the distribution.
    for group in narrowed.groups(model) {
        let mut drawn = drawing.steps(narrowed, &group);
        if drawn == Drawn::OutOfWork && drawing.is_ordered(&group) {
            // An ordering never makes a call fail: draw the group without it, with
            // the work a call without orderings has.
            approximate = true;
            drawing.work = Work::new(WORK_LIMIT);
            drawn = drawing.plain(narrowed, &group);
        }
        match drawn {
            Drawn::Done => {}
            Drawn::NoSolution => return Ok(None),
            Drawn::OutOfWork => return Err(SolveError::LimitReached),
        }
    }
    Ok(Some(approximate))
}

#[cfg(test)]
mod tests;
