// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::collections::HashMap;
use std::error::Error;
use std::fmt;
use std::ops::Deref;

use crate::budget::{Budget, DRAW_LIMIT};
use crate::cache::{Cache, KEEP_LIMIT, PreparedCall, Store};
use crate::cycle::{self, Cycle};
use crate::fields::Fields;
use crate::join::{Joined, join};
use crate::model::{BlockId, ConstraintId, Model};
use crate::prepare::{Prepared, Scratch};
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
    /// Why the values may be drawn with other probabilities than asked for. They are
    /// legal in any case.
    pub approximate: Approximation,
}

/// The reasons for which values are not as asked for, none if they are.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Approximation(u8);

impl Approximation {
    /// Drawing gave up, and a solution that the search found was taken, so orderings
    /// and uniformity do not hold for it.
    pub const GAVE_UP: Approximation = Approximation(1);
    /// A distribution may not have its weights.
    ///
    /// Distributions that are taken one after the other, being too large to fit
    /// together, have this only if an item of a later one that was possible by itself
    /// was excluded by the earlier choices. Within an item, values can then be uneven
    /// without it.
    pub const WEIGHTS: Approximation = Approximation(2);
    /// A soft constraint was dropped without a proof that it cannot be kept.
    pub const SOFT: Approximation = Approximation(4);

    /// Whether there is any reason.
    pub fn any(self) -> bool {
        self.0 != 0
    }

    /// Whether `cause` is one of the reasons.
    pub fn contains(self, cause: Approximation) -> bool {
        self.0 & cause.0 != 0
    }

    /// A bit for each reason: 1, 2 and 4 in the order of the constants.
    pub fn bits(self) -> u8 {
        self.0
    }

    pub(crate) fn mark(&mut self, cause: Approximation) {
        self.0 |= cause.0;
    }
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
    /// Each model's split, at the same index, if it has one; its kept calls are then
    /// those of the split model.
    fields: Vec<Option<Fields>>,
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
    pieces: Pieces,
    cycles: cycle::Scratch,
    /// The variable of each cycle of a call.
    numbers: Vec<usize>,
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
            pieces: Pieces::default(),
            fields: Vec::new(),
            cycles: cycle::Scratch::default(),
            numbers: Vec::new(),
        }
    }

    /// Takes `model`, to be solved in later calls.
    pub fn add(&mut self, model: Model) -> ModelId {
        self.fields.push(Fields::of(&model));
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
        self.begin(parts);
        // One part without links is its model as it is.
        if let [part] = parts
            && part.links.is_empty()
        {
            let (model, cache) = &mut self.models[part.model.0];
            let request = Request {
                values: part.values,
                enabled: part.enabled,
            };
            let approximate = draw_through(
                self.fields[part.model.0].as_ref(),
                (model, cache),
                request,
                random,
                (&mut self.store, &mut self.scratch),
                &mut self.pieces,
                &mut self.solution,
            )?;
            return Ok(approximate.map(|approximate| Solution {
                values: &self.solution,
                approximate,
            }));
        }
        let (joined, cache) = self.joins.get(&self.models, parts, &mut self.store);
        merge(joined, parts, &mut self.values, &mut self.enabled);
        let request = Request {
            values: &self.values,
            enabled: &self.enabled,
        };
        let approximate = draw_through(
            joined.fields.as_ref(),
            (&joined.model, cache),
            request,
            random,
            (&mut self.store, &mut self.scratch),
            &mut self.pieces,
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

    /// Values for the `randc` variables of the parts, those listed in `cycles`, each
    /// the next of its cycle (18.4.2). They are solved before the other variables: a
    /// constraint that reads a random variable without a cycle, or is soft or has a
    /// distribution, takes no part. The caller solves the rest in a later call of
    /// [`solve`](Self::solve) with these as known values.
    ///
    /// The values are as those of [`solve`](Self::solve), with 0 for every random
    /// variable without a cycle. `None` if there is no solution; no cycle advances
    /// then. A cycle starts over if the constraints permit other values than in the
    /// last call, and when no value of it that is not used yet is part of a solution;
    /// of the linked variables as few start over as have to. The caller keeps the
    /// [`CycleState`](crate::CycleState)s from one call to the next: a value counts as
    /// used once it is drawn, also if the other variables then have no solution.
    ///
    /// The cycle of a variable that is not random in the call is left as it is. A
    /// variable may have up to 2^32 declared values.
    ///
    /// [`SolveError::LimitReached`], without a change to `cycles`, if linked variables
    /// have more than 2^16 combinations or over 256 values each, or if 2^16 values in
    /// a row of one of over 256 values fail a constraint that is not a list of ranges.
    ///
    /// Panics if a part is not as described at [`Part`], or a cycle's variable does not
    /// exist, has over 2^32 values or has a second cycle.
    pub fn cycle(
        &mut self,
        parts: &[Part<'_>],
        cycles: &mut [Cycle],
        random: &mut impl RandomSource,
    ) -> Result<Option<Solution<'_>>, SolveError> {
        self.begin(parts);
        let single = matches!(parts, [part] if part.links.is_empty());
        let (model, request, joined) = if single {
            let request = Request {
                values: parts[0].values,
                enabled: parts[0].enabled,
            };
            (&self.models[parts[0].model.0].0, request, None)
        } else {
            let (joined, _) = self.joins.get(&self.models, parts, &mut self.store);
            merge(joined, parts, &mut self.values, &mut self.enabled);
            let request = Request {
                values: &self.values,
                enabled: &self.enabled,
            };
            (&joined.model, request, Some(&joined.variables))
        };
        self.numbers.clear();
        for cycle in cycles.iter() {
            let count = self.models[parts[cycle.part].model.0].0.variables().len();
            assert!(cycle.variable < count, "a cycle of no variable");
            let before = parts[..cycle.part].iter();
            let start: usize = before
                .map(|part| self.models[part.model.0].0.variables().len())
                .sum();
            let number = start + cycle.variable;
            self.numbers
                .push(joined.map_or(number, |variables| variables[number]));
        }
        let satisfiable = cycle::draw(
            model,
            request,
            &self.numbers,
            cycles,
            &mut Uniform::new(random),
            &mut self.cycles,
            &mut self.joint,
        )
        .map_err(|error| match joined {
            Some(_) => in_parts(error, &self.models, parts),
            None => error,
        })?;
        self.solution.clear();
        match joined {
            Some(variables) => {
                let joint = variables.iter().map(|&number| self.joint[number]);
                self.solution.extend(joint);
            }
            None => self.solution.extend_from_slice(&self.joint),
        }
        Ok(satisfiable.then_some(Solution {
            values: &self.solution,
            approximate: Approximation::default(),
        }))
    }

    /// Checks the parts, and drops what is kept if it is too much.
    fn begin(&mut self, parts: &[Part]) {
        for (number, part) in parts.iter().enumerate() {
            check_part(number, &self.models[part.model.0].0, part);
        }
        // Between calls, as a call works with what is kept.
        if self.store.size > self.store.limit {
            self.joins.kept.clear();
            self.models.iter_mut().for_each(|(_, cache)| cache.clear());
            self.store.size = 0;
        }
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

    /// [`kept_size`](Self::kept_size), counted again from what is here.
    pub(crate) fn recounted_size(&self) -> usize {
        let models = self.models.iter().map(|(_, cache)| cache.size());
        let joins = self.joins.kept.iter().map(|(key, (joined, cache))| {
            let split = joined.fields.as_ref();
            let split = split.map_or(0, |fields| fields.model.size());
            joined.model.size() + split + key.len() + cache.size()
        });
        models.sum::<usize>() + joins.sum::<usize>()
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
            let split = joined.fields.as_ref();
            let split = split.map_or(0, |fields| fields.model.size());
            store.size += joined.model.size() + split + self.key.len();
            let made = (joined, Cache::default());
            self.kept.insert(self.key.as_slice().into(), made);
        }
        let (joined, cache) = self.kept.get_mut(self.key.as_slice()).expect("inserted");
        (joined, cache)
    }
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

/// The buffers of a call of a split model: its values, then what it draws.
#[derive(Clone, Debug, Default)]
struct Pieces {
    values: Vec<Value>,
    solution: Vec<u64>,
}

/// [`draw`] for `model`, through its split if it has one.
fn draw_through(
    fields: Option<&Fields>,
    (model, cache): (&Model, &mut Cache),
    request: Request,
    random: &mut impl RandomSource,
    (store, scratch): (&mut Store, &mut Scratch),
    pieces: &mut Pieces,
    solution: &mut Vec<u64>,
) -> Result<Option<Approximation>, SolveError> {
    let Some(fields) = fields else {
        let found = cache.find(model, request, store, scratch);
        return draw(&found, request, random, &mut scratch.buffer, solution);
    };
    fields.values(request.values, &mut pieces.values);
    let request = Request {
        values: &pieces.values,
        enabled: request.enabled,
    };
    let found = cache.find(&fields.model, request, store, scratch);
    let result = draw(
        &found,
        request,
        random,
        &mut scratch.buffer,
        &mut pieces.solution,
    )?;
    if result.is_some() {
        fields.solution(&pieces.solution, solution);
    }
    Ok(result)
}

/// Writes a solution of a prepared call into `solution` and returns why it is
/// approximate; `None` if there is no solution. The part that an
/// error names is 0.
fn draw(
    found: &PreparedCall,
    request: Request,
    random: &mut impl RandomSource,
    buffer: &mut Vec<Option<u64>>,
    solution: &mut Vec<u64>,
) -> Result<Option<Approximation>, SolveError> {
    let model = found.model;
    let outcomes = found.prepared();
    // Of the errors and the proofs that there is no solution, the first in this order
    // counts, whichever component it is from: an error that settling finds, a
    // circular order, a constraint that is false, narrowing or planning.
    let failed = outcomes.clone().filter_map(|prepared| match prepared {
        Prepared::Failed(failed) => Some(*failed),
        _ => None,
    });
    if let Some(failed) = failed.min_by_key(Unsettled::rank) {
        return Err(failed.error(model));
    }
    let heights = match found.heights {
        Ok(heights) => heights,
        Err(block) => {
            let block = *block;
            return Err(SolveError::CircularOrder { part: 0, block });
        }
    };
    let mut inexact = Approximation::default();
    for prepared in outcomes.clone() {
        let Prepared::Ready(open) = prepared else {
            return Ok(None);
        };
        inexact.mark(open.inexact);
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
        inexact,
        choose: Uniform::new(random),
        work: Budget::new(DRAW_LIMIT),
        buffer,
        solution,
        gave_up: None,
    };
    for prepared in outcomes {
        let Prepared::Ready(open) = prepared else {
            unreachable!("every component has a problem to draw");
        };
        // Each component has the whole limit, so that a call does not run out of work
        // for having many of them. What preparing it took is part of it.
        drawing.work = Budget::new(DRAW_LIMIT);
        drawing.work.spend(open.work);
        match drawing.component(open) {
            Drawn::Done => {}
            Drawn::NoSolution => return Ok(None),
            Drawn::OutOfWork => return Err(SolveError::LimitReached),
        }
    }
    Ok(Some(drawing.inexact))
}

#[cfg(test)]
mod tests;
