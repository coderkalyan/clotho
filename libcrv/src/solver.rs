// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::collections::HashMap;
use std::error::Error;
use std::fmt;
use std::ops::Deref;

use crate::cache::{Cache, KEEP_LIMIT, Scratch, Store};
use crate::join::{Joined, join};
use crate::model::{BlockId, ConstraintId, Model};
use crate::random::RandomSource;
use crate::request::{ModelId, Part, Request, Value};

/// The [`Work`](crate::narrow::Work) after which a call stops: narrowing's rule
/// applications, the tables of sum steps and [`Plan::cost`](crate::draw::Plan::cost)
/// for each try. The rest of planning is not charged. It bounds the time of a call
/// that finds no solution. Each component of a problem is narrowed with this much as
/// its own budget.
pub(crate) const WORK_LIMIT: u64 = 200_000;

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
    /// orderings and distributions ask for. They are legal in any case.
    pub approximate: bool,
}

impl Deref for Solution<'_> {
    type Target = [u64];

    fn deref(&self) -> &[u64] {
        self.values
    }
}

/// Draws values that satisfy the constraints of models.
///
/// It keeps what calls work out, within a fixed bound, to solve later ones faster.
/// What is kept never changes what a call does.
#[derive(Clone, Debug)]
pub struct Solver {
    /// Each at its [`ModelId::index`], with what is kept of its calls.
    models: Vec<(Model, Cache)>,
    joins: Joins,
    store: Store,
    scratch: Scratch,
    /// What [`solve`](Self::solve) returns, kept to reuse its allocation, as are the
    /// following.
    solution: Vec<u64>,
    /// The values and flags of a joined model, and its solution.
    values: Vec<Value>,
    enabled: Vec<bool>,
    joint: Vec<u64>,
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
            joins: Joins::default(),
            store: Store::new(KEEP_LIMIT),
            scratch: Scratch::default(),
            solution: Vec::new(),
            values: Vec::new(),
            enabled: Vec::new(),
            joint: Vec::new(),
        }
    }

    /// Takes `model`, to be solved in later calls.
    pub fn add(&mut self, model: Model) -> ModelId {
        self.models.push((model, Cache::default()));
        ModelId(self.models.len() - 1)
    }

    /// The model with this id. Panics if the id is of another solver and out of range.
    pub fn model(&self, id: ModelId) -> &Model {
        &self.models[id.0].0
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
    /// once for the same models and links and then kept like the rest.
    ///
    /// Panics if a part is not as described at [`Part`].
    pub fn solve(
        &mut self,
        parts: &[Part<'_>],
        random: &mut impl RandomSource,
    ) -> Result<Option<Solution<'_>>, SolveError> {
        for part in parts {
            check_lengths(&self.models[part.model.0].0, part);
        }
        // Between calls, as a call works with what is kept.
        if self.store.size > self.store.limit {
            self.joins.kept.clear();
            self.models.iter_mut().for_each(|(_, cache)| cache.clear());
            self.store.size = 0;
        }
        // One part without links is its model as it is.
        if let [part] = parts
            && part.links.is_empty()
        {
            let (model, cache) = &mut self.models[part.model.0];
            let request = Request {
                values: part.values,
                enabled: part.enabled,
            };
            let approximate = cache.solve(
                model,
                request,
                random,
                &mut self.store,
                &mut self.scratch,
                &mut self.solution,
            )?;
            return Ok(approximate.map(|approximate| Solution {
                values: &self.solution,
                approximate,
            }));
        }
        let (joined, cache) = self.joins.get(&self.models, parts, &mut self.store);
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
        let approximate = cache
            .solve(
                &joined.model,
                request,
                random,
                &mut self.store,
                &mut self.scratch,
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
    /// Replaces [`KEEP_LIMIT`].
    pub(crate) fn keep_at_most(&mut self, limit: usize) {
        self.store.limit = limit;
    }

    /// The number of joins kept.
    pub(crate) fn kept(&self) -> usize {
        self.joins.kept.len()
    }

    /// The size of all that is kept, as [`KEEP_LIMIT`] counts it.
    pub(crate) fn kept_size(&self) -> usize {
        self.store.size
    }
}

/// The joined models that are kept.
#[derive(Clone, Debug, Default)]
struct Joins {
    /// By the key that [`Joins::get`] makes. It is only looked up and never iterated,
    /// so nothing depends on hash order.
    kept: HashMap<Box<[usize]>, (Joined, Cache)>,
    /// The key of the call, kept to reuse its allocation.
    key: Vec<usize>,
}

impl Joins {
    /// The join of `parts`, made now unless it is kept, and what is kept of its calls.
    fn get(
        &mut self,
        models: &[(Model, Cache)],
        parts: &[Part],
        store: &mut Store,
    ) -> (&Joined, &mut Cache) {
        // The models and links, which are all that a join depends on.
        self.key.clear();
        for part in parts {
            self.key.extend([part.model.0, part.links.len()]);
            let links = part.links.iter();
            self.key
                .extend(links.flat_map(|link| [link.variable, link.part, link.other]));
        }
        if !self.kept.contains_key(self.key.as_slice()) {
            let joined = join(|id: ModelId| &models[id.0].0, parts);
            store.size += joined.model.nodes().len() + self.key.len();
            let made = (joined, Cache::default());
            self.kept.insert(self.key.as_slice().into(), made);
        }
        let (joined, cache) = self.kept.get_mut(self.key.as_slice()).expect("inserted");
        (joined, cache)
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
fn in_parts(error: SolveError, models: &[(Model, Cache)], parts: &[Part]) -> SolveError {
    // The part that has the thing with this number in the joined model, where each
    // part has `count` of them, and its number there.
    let find = |mut number: usize, count: fn(&Model) -> usize| {
        for (part, each) in parts.iter().enumerate() {
            let count = count(&models[each.model.0].0);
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

#[cfg(test)]
mod tests;
