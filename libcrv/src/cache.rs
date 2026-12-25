// SPDX-License-Identifier: MIT

//! Solving a model, keeping what later calls can use again.
//!
//! Nothing that is kept changes what a call does: not its values, not the random words
//! it takes, not whether it gives up. What is kept is a pure function of the model and
//! of the part of the call that is its key, and the [`Work`] that it took is charged to
//! every call that uses it, as if it had just been done.
//!
//! There are two levels, each compared with the call in full:
//!
//! - A [`Structure`] depends on the block flags and on which variables are random,
//!   known or in error. It splits the constraints into components that share no
//!   random variable, which can be solved one after the other.
//! - An [`Entry`] is a component settled, narrowed and planned. Its key is the values
//!   of the known variables that the component reads, so that a value that changes
//!   redoes only the components that read it.
//!
//! An entry is kept only when its key has been seen before, so that a value that is
//! new in every call costs no more than without keeping. The size of all that is kept
//! is bounded by dropping all of it.

use std::collections::HashMap;

use crate::draw::Plan;
use crate::model::{BlockId, ConstraintId, Expr, Model, Node};
use crate::narrow::{DisjointSets, Group, Narrowed, Work};
use crate::random::{RandomSource, Uniform};
use crate::request::{Request, Value};
use crate::settle::{InvalidConstraint, check, settle_within};
use crate::solver::{SolveError, WORK_LIMIT};
use crate::steps::{self, Drawing, Drawn, is_ordered};

/// The most that a solver keeps, in units of about one expression of a narrowed
/// problem or one step of a plan, some 200 bytes. A call that finds more kept drops
/// all of it first, so that one call can go beyond the limit by what it adds.
pub(crate) const KEEP_LIMIT: usize = 1 << 18;

/// The most structures of one model that are kept at a time.
const STRUCTURES: usize = 8;

/// The number of keys that are remembered as seen, `1 << SEEN_BITS`.
const SEEN_BITS: u32 = 10;

/// The account of what a solver keeps.
#[derive(Clone, Debug)]
pub(crate) struct Store {
    /// The size of all that is kept, and the size above which all is dropped.
    pub(crate) size: usize,
    pub(crate) limit: usize,
    /// Hashes of keys, each at the position its top bits give. A hash only decides
    /// whether an entry is kept.
    seen: Vec<u64>,
    /// The number of structures made, which tells them apart in the hashes.
    made: u64,
}

impl Store {
    pub(crate) fn new(limit: usize) -> Store {
        Store {
            size: 0,
            limit,
            seen: vec![0; 1 << SEEN_BITS],
            made: 0,
        }
    }

    /// Whether `hash` was the last one remembered at its position; remembers it.
    fn admit(&mut self, hash: u64) -> bool {
        let slot = &mut self.seen[(hash >> (64 - SEEN_BITS)) as usize];
        std::mem::replace(slot, hash) == hash
    }
}

/// What calls work in, kept to reuse the allocations.
#[derive(Clone, Debug, Default)]
pub(crate) struct Scratch {
    /// What the plans work in. A try reads only what it has written, so that all
    /// models can share it.
    buffer: Vec<Option<u64>>,
    /// What settling gives each expression.
    states: Vec<Value>,
}

/// What is kept of the calls of one model.
#[derive(Clone, Debug, Default)]
pub(crate) struct Cache {
    structures: Vec<Structure>,
    /// The structure of the last call.
    last: usize,
    /// The structure to be replaced next.
    next: usize,
}

impl Cache {
    pub(crate) fn clear(&mut self) {
        *self = Cache::default();
    }

    /// Writes a solution of `model` into `solution` and returns whether the variable
    /// orderings were given up; `None` if there is no solution. The part that an error
    /// names is 0.
    ///
    /// Panics if `request` does not fit the model, as described at [`Request`].
    pub(crate) fn solve(
        &mut self,
        model: &Model,
        request: Request<'_>,
        random: &mut impl RandomSource,
        store: &mut Store,
        scratch: &mut Scratch,
        solution: &mut Vec<u64>,
    ) -> Result<Option<bool>, SolveError> {
        check(model, request);
        let at = self.structure(model, request, store);
        let Structure {
            serial,
            heights,
            components,
            ..
        } = &mut self.structures[at];
        let order = heights.as_deref().unwrap_or(&[]);
        for (number, component) in components.iter_mut().enumerate() {
            let call = Call {
                model,
                request,
                heights: order,
            };
            component.prepare(&call, (*serial, number), store, &mut scratch.states);
        }

        // An invalid constraint comes before a circular order, and that before a
        // constraint that is false.
        let invalid = components
            .iter_mut()
            .filter_map(|component| component.entry().outcome.as_ref().err().copied())
            .min_by_key(|constraint| constraint.index());
        if let Some(constraint) = invalid {
            return Err(SolveError::InvalidConstraint {
                part: 0,
                constraint,
            });
        }
        let heights = match heights {
            Ok(heights) => heights,
            Err(block) => {
                let block = *block;
                return Err(SolveError::CircularOrder { part: 0, block });
            }
        };
        // What narrowing took, for every component before any is drawn.
        let mut work = Work::new(WORK_LIMIT);
        for component in components.iter_mut() {
            let Ok(Some(open)) = &component.entry().outcome else {
                return Ok(None);
            };
            work.spend(open.work);
        }

        solution.clear();
        let given = request.values.iter().map(|&value| match value {
            Value::Known(value) => value,
            // Drawing writes the random ones.
            Value::Random | Value::Error => 0,
        });
        solution.extend(given);
        if scratch.buffer.len() < model.nodes().len() {
            scratch.buffer.resize(model.nodes().len(), None);
        }
        let mut drawing = Drawing {
            model,
            heights,
            choose: Uniform::new(random),
            work,
            buffer: &mut scratch.buffer,
            solution,
        };
        let mut approximate = false;
        // The solutions are the combinations of one solution of each group, so drawing
        // each group on its own keeps the distribution.
        for component in components.iter_mut() {
            let Ok(Some(open)) = &component.entry().outcome else {
                unreachable!("every component has a problem to draw");
            };
            for &(number, value) in &open.decided {
                drawing.solution[number] = value;
            }
            for group in &open.groups {
                let drawn = match group {
                    Kept::Plain(None) => Drawn::NoSolution,
                    Kept::Plain(Some(plan)) => drawing.planned(plan),
                    Kept::Ordered(group) => {
                        let narrowed = open.narrowed.as_ref().expect("kept for its steps");
                        let mut drawn = drawing.steps(narrowed, group);
                        if drawn == Drawn::OutOfWork {
                            // An ordering never makes a call fail: draw the group
                            // without it, with the work a call without orderings has.
                            approximate = true;
                            drawing.work = Work::new(WORK_LIMIT);
                            drawn = drawing.plain(narrowed, group);
                        }
                        drawn
                    }
                };
                match drawn {
                    Drawn::Done => {}
                    Drawn::NoSolution => return Ok(None),
                    Drawn::OutOfWork => return Err(SolveError::LimitReached),
                }
            }
        }
        Ok(Some(approximate))
    }

    /// The position of the structure for `request`, which is made unless it is kept.
    fn structure(&mut self, model: &Model, request: Request, store: &mut Store) -> usize {
        let fits = |structure: &Structure| structure.fits(request);
        if self.structures.get(self.last).is_some_and(fits) {
            return self.last;
        }
        self.last = match self.structures.iter().position(fits) {
            Some(at) => at,
            None => {
                store.made += 1;
                let structure = Structure::new(model, request, store.made);
                store.size += structure.size();
                if self.structures.len() < STRUCTURES {
                    self.structures.push(structure);
                    self.structures.len() - 1
                } else {
                    let at = self.next;
                    self.next = (at + 1) % STRUCTURES;
                    self.structures[at] = structure;
                    at
                }
            }
        };
        self.last
    }
}

/// What a call says about a variable, apart from its value.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Kind {
    Random,
    Known,
    Error,
}

fn kind(value: Value) -> Kind {
    match value {
        Value::Random => Kind::Random,
        Value::Known(_) => Kind::Known,
        Value::Error => Kind::Error,
    }
}

/// What depends on the flags and on the kinds of the values of a call alone.
#[derive(Clone, Debug)]
struct Structure {
    serial: u64,
    enabled: Box<[bool]>,
    kinds: Box<[Kind]>,
    /// [`steps::heights`] of the calls.
    heights: Result<Vec<usize>, BlockId>,
    /// The constraints without a random variable first, if there are any, then those
    /// of each set of random variables that constraints connect, in the order of its
    /// first variable, then the random variables without constraints.
    components: Vec<Component>,
}

impl Structure {
    fn new(model: &Model, request: Request, serial: u64) -> Structure {
        let constraints: Vec<(ConstraintId, Expr)> = model
            .constraints()
            .filter(|&(id, _)| request.enabled[model.block(id).index()])
            .collect();
        let declared: Vec<(usize, Expr)> = (model.declared().iter())
            .filter(|&&(number, _)| request.values[number] == Value::Random)
            .copied()
            .collect();

        // The expressions that a constraint in force needs.
        let nodes = model.nodes().len();
        let mut reached = vec![false; nodes];
        for &(_, expr) in &constraints {
            reached[expr.index()] = true;
        }
        for &(_, expr) in &declared {
            reached[expr.index()] = true;
        }
        for index in (0..nodes).rev() {
            if reached[index] {
                for operand in model.nodes()[index].0.operands() {
                    reached[operand.index()] = true;
                }
            }
        }
        // Connects each of them to the operands that depend on a random variable.
        let mut sets = DisjointSets::new(nodes);
        let mut random = vec![false; nodes];
        for (index, (node, _)) in model.nodes().iter().enumerate() {
            if let Node::Variable(number) = *node {
                random[index] = request.values[number] == Value::Random;
                continue;
            }
            for operand in node.operands() {
                if reached[index] && random[operand.index()] {
                    random[index] = true;
                    sets.join(index, operand.index());
                }
            }
        }

        // The roots of each component: what its expressions are found from.
        let mut fixed = Vec::new();
        let mut free = Vec::new();
        let mut linked: Vec<Vec<Expr>> = Vec::new();
        let mut component_of = vec![None; nodes];
        for &variable in model.variables() {
            if !random[variable.index()] {
                continue;
            }
            if !reached[variable.index()] {
                free.push(variable);
                continue;
            }
            let set = sets.find(variable.index());
            let at = *component_of[set].get_or_insert_with(|| {
                linked.push(Vec::new());
                linked.len() - 1
            });
            linked[at].push(variable);
        }
        let mut component = |expr: Expr| {
            random[expr.index()].then(|| component_of[sets.find(expr.index())].expect("a variable"))
        };
        let mut own = vec![(Vec::new(), Vec::new()); linked.len()];
        let mut fixed_constraints = Vec::new();
        for &(id, expr) in &constraints {
            match component(expr) {
                Some(at) => own[at].0.push((id, expr)),
                None => {
                    fixed.push(expr);
                    fixed_constraints.push((id, expr));
                }
            }
        }
        for &(_, expr) in &declared {
            let at = component(expr).expect("a declaration of a random variable");
            own[at].1.push(expr);
        }

        let mut found = vec![usize::MAX; nodes];
        let mut make = |mut roots: Vec<Expr>,
                        constraints: Vec<(ConstraintId, Expr)>,
                        declared: Vec<Expr>,
                        number: usize| {
            roots.extend(constraints.iter().map(|&(_, expr)| expr));
            roots.extend(&declared);
            let mut within = Vec::new();
            while let Some(expr) = roots.pop() {
                if std::mem::replace(&mut found[expr.index()], number) != number {
                    within.push(expr);
                    roots.extend(model.node(expr).operands());
                }
            }
            within.sort_unstable_by_key(|expr| expr.index());
            let reads = within
                .iter()
                .filter_map(|&expr| match *model.node(expr) {
                    Node::Variable(number) if kind(request.values[number]) == Kind::Known => {
                        Some(number)
                    }
                    _ => None,
                })
                .collect();
            Component {
                within,
                constraints,
                declared,
                reads,
                entries: Vec::new(),
                index: HashMap::new(),
                key: Vec::new(),
                current: 0,
                spare: None,
            }
        };
        let mut components = Vec::new();
        if !fixed.is_empty() {
            components.push(make(Vec::new(), fixed_constraints, Vec::new(), 0));
        }
        for (variables, (constraints, declared)) in linked.into_iter().zip(own) {
            let number = components.len();
            components.push(make(variables, constraints, declared, number));
        }
        if !free.is_empty() {
            let number = components.len();
            components.push(make(free, Vec::new(), Vec::new(), number));
        }
        Structure {
            serial,
            enabled: request.enabled.into(),
            kinds: request.values.iter().map(|&value| kind(value)).collect(),
            heights: steps::heights(model, request),
            components,
        }
    }

    fn fits(&self, request: Request) -> bool {
        *self.enabled == *request.enabled
            && (self.kinds.iter().copied()).eq(request.values.iter().map(|&value| kind(value)))
    }

    /// As [`KEEP_LIMIT`] counts it.
    fn size(&self) -> usize {
        let components = self.components.iter().map(|component| {
            let expressions = component.within.len() + component.constraints.len();
            2 + (expressions + component.reads.len()) / 8
        });
        1 + self.kinds.len() / 64 + components.sum::<usize>()
    }
}

/// The part of the call that a component is prepared for.
struct Call<'a> {
    model: &'a Model,
    request: Request<'a>,
    heights: &'a [usize],
}

/// Constraints that share no random variable with the others, and what is kept of
/// them.
#[derive(Clone, Debug)]
struct Component {
    /// The expressions of the constraints and variables, ascending, the operands of
    /// each among them.
    within: Vec<Expr>,
    /// The enabled constraints, in the order they were made.
    constraints: Vec<(ConstraintId, Expr)>,
    /// [`Model::declared`] of the random variables.
    declared: Vec<Expr>,
    /// The numbers of the known variables whose values the component depends on.
    reads: Vec<usize>,
    entries: Vec<Entry>,
    /// The position of each entry, by its key. It is only looked up and never
    /// iterated, so nothing depends on hash order.
    index: HashMap<Box<[u64]>, usize>,
    /// The key of the call.
    key: Vec<u64>,
    /// The position of the entry of the call; [`spare`](Self::spare) if there is none
    /// at it.
    current: usize,
    /// The entry of the call if it is not kept.
    spare: Option<Entry>,
}

impl Component {
    /// Makes [`entry`](Self::entry) that of the call.
    fn prepare(
        &mut self,
        call: &Call,
        number: (u64, usize),
        store: &mut Store,
        states: &mut Vec<Value>,
    ) {
        self.key.clear();
        let values = self
            .reads
            .iter()
            .map(|&read| match call.request.values[read] {
                Value::Known(value) => value,
                _ => unreachable!("a read variable is known"),
            });
        self.key.extend(values);
        let last = self.entries.get(self.current);
        if last.is_some_and(|entry| *entry.key == *self.key) {
            return;
        }
        if let Some(&at) = self.index.get(self.key.as_slice()) {
            self.current = at;
            return;
        }
        let entry = Entry::new(call, self, states);
        let (serial, component) = number;
        let words = [component as u64]
            .into_iter()
            .chain(self.key.iter().copied());
        // Multiplying by the golden ratio spreads each word into the top bits.
        let hash = words.fold(serial, |hash, word| {
            (hash.rotate_left(32) ^ word).wrapping_mul(0x9e37_79b9_7f4a_7c15)
        });
        // A component that reads nothing has one entry.
        if self.reads.is_empty() || store.admit(hash) {
            store.size += entry.size();
            self.current = self.entries.len();
            self.index.insert(entry.key.clone(), self.current);
            self.entries.push(entry);
        } else {
            self.current = usize::MAX;
            self.spare = Some(entry);
        }
    }

    fn entry(&mut self) -> &Entry {
        let kept = self.entries.get(self.current);
        kept.or(self.spare.as_ref()).expect("prepared")
    }
}

/// A component for one set of the values that it reads.
#[derive(Clone, Debug)]
struct Entry {
    key: Box<[u64]>,
    /// The invalid constraint, or what is to be drawn, `None` if a constraint is
    /// false or narrowing finds that there is no solution.
    outcome: Result<Option<Box<Open>>, ConstraintId>,
}

/// A narrowed component.
#[derive(Clone, Debug)]
struct Open {
    /// What narrowing took.
    work: u64,
    /// The number and value of each random variable with one possible value.
    decided: Vec<(usize, u64)>,
    groups: Vec<Kept>,
    /// Kept if a group is solved in steps, which narrow further.
    narrowed: Option<Narrowed>,
}

/// What is kept of a group.
#[derive(Clone, Debug)]
enum Kept {
    /// Its plan, `None` if there is no solution.
    Plain(Option<Plan>),
    /// A group that orderings solve in steps.
    Ordered(Group),
}

impl Entry {
    fn new(call: &Call, component: &Component, states: &mut Vec<Value>) -> Entry {
        let model = call.model;
        if states.len() < model.nodes().len() {
            states.resize(model.nodes().len(), Value::Random);
        }
        let settled = settle_within(
            model,
            call.request.values,
            &component.within,
            &component.constraints,
            &component.declared,
            states,
        );
        let outcome = match settled {
            Err(InvalidConstraint(constraint)) => Err(constraint),
            Ok(constraints) => Ok(constraints.and_then(|constraints| {
                Open::new(call, &component.within, states, &constraints).map(Box::new)
            })),
        };
        Entry {
            key: component.key.as_slice().into(),
            outcome,
        }
    }

    /// As [`KEEP_LIMIT`] counts it.
    fn size(&self) -> usize {
        let open = self.outcome.as_ref().ok().and_then(Option::as_ref);
        let open = open.map_or(0, |open| {
            let groups = open.groups.iter().map(|group| match group {
                Kept::Plain(plan) => plan.as_ref().map_or(0, Plan::size),
                Kept::Ordered(group) => group.variables.len() + group.evaluated.len(),
            });
            let narrowed = open.narrowed.as_ref().map_or(0, Narrowed::len);
            groups.sum::<usize>() + narrowed + open.decided.len() / 8
        });
        2 + self.key.len() / 8 + open
    }
}

impl Open {
    /// Narrows the component, which has a budget of [`Work`] of its own, so that the
    /// result does not depend on the others.
    fn new(call: &Call, within: &[Expr], states: &[Value], constraints: &[Expr]) -> Option<Open> {
        let model = call.model;
        let mut work = Work::new(WORK_LIMIT);
        let narrowed = Narrowed::within(model, states, constraints, within, &mut work)?;
        let decided = within
            .iter()
            .filter_map(|&expr| match *model.node(expr) {
                Node::Variable(number) if call.request.values[number] == Value::Random => {
                    let value = narrowed.decided(expr)??;
                    Some((number, value))
                }
                _ => None,
            })
            .collect();
        let groups: Vec<Kept> = (narrowed.groups(model).into_iter())
            .map(|group| {
                if is_ordered(model, call.heights, &group) {
                    Kept::Ordered(group)
                } else {
                    Kept::Plain(Plan::new(model, &narrowed, &group))
                }
            })
            .collect();
        let ordered = groups.iter().any(|group| matches!(group, Kept::Ordered(_)));
        Some(Open {
            work: work.used(),
            decided,
            groups,
            narrowed: ordered.then_some(narrowed),
        })
    }
}

#[cfg(test)]
mod tests;
