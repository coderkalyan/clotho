// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::collections::HashMap;
use std::error::Error;
use std::fmt;
use std::ops::Deref;

use crate::cache::{Cache, Found, KEEP_LIMIT, Store};
use crate::draw::{count_of, member};
use crate::join::{Joined, join};
use crate::model::{BlockId, ConstraintId, Model};
use crate::narrow::Work;
use crate::prepare::{GroupPlan, Open, Prepared, Scratch};
use crate::random::{Choose, RandomSource, Uniform};
use crate::request::{ModelId, Part, Request, Value};
use crate::steps::{Drawing, Drawn, pick};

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
    /// The condition of a `disable soft` is an error.
    InvalidDisable {
        /// The number of the part in the call, from 0.
        part: usize,
        /// The block of that part's model that has the `disable soft`.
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
            SolveError::InvalidDisable { part, block } => write!(
                f,
                "the condition of a disable soft in block {} of part {part} is an error",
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
    /// orderings and distributions ask for, or a soft constraint was dropped without
    /// a proof that it cannot be kept. They are legal in any case.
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
            let found = cache.find(model, request, &mut self.store, &mut self.scratch);
            let approximate = draw(
                &found,
                request,
                random,
                &mut self.scratch.buffer,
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
        let found = cache.find(&joined.model, request, &mut self.store, &mut self.scratch);
        let approximate = draw(
            &found,
            request,
            random,
            &mut self.scratch.buffer,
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
        SolveError::InvalidDisable { block, .. } => {
            let (part, number) = find(block.index(), Model::blocks);
            let block = BlockId(number);
            SolveError::InvalidDisable { part, block }
        }
        SolveError::LimitReached => error,
    }
}

/// Writes a solution of a prepared call into `solution` and returns whether the
/// probabilities are approximate; `None` if there is no solution. The part that an
/// error names is 0.
fn draw(
    found: &Found,
    request: Request,
    random: &mut impl RandomSource,
    buffer: &mut Vec<Option<u64>>,
    solution: &mut Vec<u64>,
) -> Result<Option<bool>, SolveError> {
    let model = found.model;
    let outcomes = found.prepared();
    // Of the errors and the proofs that there is no solution, the first in this order
    // counts, whichever component it is from: a `disable soft` with an error, an
    // invalid constraint, a circular order, a constraint that is false, an invalid
    // weight or bound, narrowing.
    let disable = outcomes.clone().filter_map(|prepared| match prepared {
        Prepared::InvalidDisable(at) => Some(*at),
        _ => None,
    });
    if let Some(at) = disable.min() {
        let block = model.disables()[at].block;
        return Err(SolveError::InvalidDisable { part: 0, block });
    }
    let first = |of: fn(&Prepared) -> Option<ConstraintId>| {
        let invalid = outcomes.clone().filter_map(of);
        let constraint = invalid.min_by_key(|constraint| constraint.index())?;
        Some(SolveError::InvalidConstraint {
            part: 0,
            constraint,
        })
    };
    if let Some(error) = first(|prepared| match prepared {
        Prepared::Invalid(constraint) => Some(*constraint),
        _ => None,
    }) {
        return Err(error);
    }
    let heights = match found.heights {
        Ok(heights) => heights,
        Err(block) => {
            let block = *block;
            return Err(SolveError::CircularOrder { part: 0, block });
        }
    };
    if outcomes
        .clone()
        .any(|prepared| matches!(prepared, Prepared::False))
    {
        return Ok(None);
    }
    if let Some(error) = first(|prepared| match prepared {
        Prepared::InvalidWeight(constraint) => Some(*constraint),
        _ => None,
    }) {
        return Err(error);
    }
    // What preparing took, for every component before any is drawn.
    let mut work = Work::new(WORK_LIMIT);
    let mut approximate = false;
    for prepared in outcomes.clone() {
        let Prepared::Open(open) = prepared else {
            return Ok(None);
        };
        work.spend(open.work);
        approximate |= open.approximate;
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
        heights,
        choices: &[],
        approximate,
        unchosen: None,
        first: None,
        choose: Uniform::new(random),
        work,
        buffer,
        solution,
    };
    // The solutions are the combinations of one solution of each group, so drawing
    // each group on its own keeps the distribution.
    for prepared in outcomes {
        let Prepared::Open(open) = prepared else {
            unreachable!("every component has a problem to draw");
        };
        for &(number, value) in &open.decided {
            drawing.solution[number] = value;
        }
        drawing.choices = &open.choices;
        drawing.first = open.narrowed.as_ref().map(|state| (state, &open.first));
        for group in &open.groups {
            match draw_group(&mut drawing, open, group) {
                Drawn::Done => {}
                Drawn::NoSolution => return Ok(None),
                Drawn::OutOfWork => return Err(SolveError::LimitReached),
            }
        }
    }
    Ok(Some(drawing.approximate))
}

/// Draws one group of a narrowed component.
fn draw_group(drawing: &mut Drawing<impl Choose>, open: &Open, group: &GroupPlan) -> Drawn {
    match group {
        GroupPlan::Plain(None) => Drawn::NoSolution,
        GroupPlan::Plain(Some(plan)) => drawing.planned(plan),
        GroupPlan::Weighted(number, items) if !items.is_empty() => {
            let weights = items.iter().map(|&(weight, _)| weight);
            let (_, values) = &items[pick(&mut drawing.choose, weights)];
            let index = drawing.choose.below(count_of(values));
            drawing.solution[*number] = member(values, index);
            drawing.work.spend(1);
            Drawn::Done
        }
        GroupPlan::Weighted(..) => Drawn::NoSolution,
        GroupPlan::Stepped(group) => {
            let narrowed = open.narrowed.as_ref().expect("kept for its steps");
            let drawn = drawing.steps(narrowed, group);
            if drawn != Drawn::OutOfWork {
                return drawn;
            }
            // Neither an ordering nor a weight makes a call fail: draw the group
            // without them, with the work that a call without them has.
            drawing.approximate = true;
            drawing.work = Work::new(WORK_LIMIT);
            drawing.plain(narrowed, group)
        }
    }
}

#[cfg(test)]
mod tests;
