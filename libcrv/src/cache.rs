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

use crate::dist::{self, Choice};
use crate::draw::{Parts, Plan, count_of, member, parts};
use crate::model::{BlockId, ConstraintId, Expr, Model, Node};
use crate::narrow::{DisjointSets, Group, Narrowed, Work};
use crate::random::{Choose, RandomSource, Uniform};
use crate::request::{Request, Value};
use crate::settle::{InvalidConstraint, check, settle_within};
use crate::solver::{SolveError, WORK_LIMIT};
use crate::steps::{self, Drawing, Drawn, is_ordered, is_weighted, pick};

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

        // Of the errors and the proofs that there is no solution, the first in this
        // order counts, whichever component it is from: an invalid constraint, a
        // circular order, a constraint that is false, an invalid weight or bound,
        // narrowing.
        let components: &[Component] = components;
        let outcomes = || {
            components
                .iter()
                .map(|component| &component.entry().outcome)
        };
        let first = |of: fn(&Outcome) -> Option<ConstraintId>| {
            let invalid = outcomes().filter_map(of);
            let constraint = invalid.min_by_key(|constraint| constraint.index())?;
            Some(SolveError::InvalidConstraint {
                part: 0,
                constraint,
            })
        };
        if let Some(error) = first(|outcome| match outcome {
            Outcome::Invalid(constraint) => Some(*constraint),
            _ => None,
        }) {
            return Err(error);
        }
        let heights = match heights {
            Ok(heights) => heights,
            Err(block) => {
                let block = *block;
                return Err(SolveError::CircularOrder { part: 0, block });
            }
        };
        if outcomes().any(|outcome| matches!(outcome, Outcome::False)) {
            return Ok(None);
        }
        if let Some(error) = first(|outcome| match outcome {
            Outcome::InvalidWeight(constraint) => Some(*constraint),
            _ => None,
        }) {
            return Err(error);
        }
        // What narrowing took, for every component before any is drawn.
        let mut work = Work::new(WORK_LIMIT);
        let mut approximate = false;
        for outcome in outcomes() {
            let Outcome::Open(open) = outcome else {
                return Ok(None);
            };
            work.spend(open.work);
            approximate |= open.rounded;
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
            choices: &[],
            approximate,
            choose: Uniform::new(random),
            work,
            buffer: &mut scratch.buffer,
            solution,
        };
        // The solutions are the combinations of one solution of each group, so drawing
        // each group on its own keeps the distribution.
        for outcome in outcomes() {
            let Outcome::Open(open) = outcome else {
                unreachable!("every component has a problem to draw");
            };
            for &(number, value) in &open.decided {
                drawing.solution[number] = value;
            }
            drawing.choices = &open.choices;
            for group in &open.groups {
                let drawn = match group {
                    Kept::Plain(None) => Drawn::NoSolution,
                    Kept::Plain(Some(plan)) => drawing.planned(plan),
                    Kept::Weighted(number, items) if !items.is_empty() => {
                        let weights = items.iter().map(|&(weight, _)| weight);
                        let (_, values) = &items[pick(&mut drawing.choose, weights)];
                        let index = drawing.choose.below(count_of(values));
                        drawing.solution[*number] = member(values, index);
                        drawing.work.spend(1);
                        Drawn::Done
                    }
                    Kept::Weighted(..) => Drawn::NoSolution,
                    Kept::Stepped(group) => {
                        let narrowed = open.narrowed.as_ref().expect("kept for its steps");
                        let mut drawn = drawing.steps(narrowed, group);
                        if drawn == Drawn::OutOfWork {
                            // Neither an ordering nor a weight makes a call fail: draw
                            // the group without them, with the work that a call without
                            // them has.
                            drawing.approximate = true;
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
        Ok(Some(drawing.approximate))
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

        // The distributions in force, each with its expressions: the constraint's, and
        // those that settling and drawing look at.
        let dists: Vec<(usize, ConstraintId, Vec<Expr>)> = (model.dists().iter().enumerate())
            .filter(|(_, dist)| request.enabled[model.block(dist.constraint).index()])
            .map(|(at, dist)| {
                let items = dist.items.iter().flat_map(|item| {
                    let (low, high) = item.bounds.unzip();
                    [Some(item.weight), low, high].into_iter().flatten()
                });
                let exprs = [Some(dist.expr), dist.guard].into_iter().flatten();
                (at, dist.constraint, exprs.chain(items).collect())
            })
            .collect();

        // The expressions that a constraint in force needs.
        let nodes = model.nodes().len();
        let mut reached = vec![false; nodes];
        for &(_, expr) in &constraints {
            reached[expr.index()] = true;
        }
        for expr in dists.iter().flat_map(|(_, _, exprs)| exprs) {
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

        // A distribution connects all that it looks at, also where its constraint does
        // not.
        for (_, constraint, exprs) in &dists {
            let (_, member) = model
                .constraints()
                .nth(constraint.index())
                .expect("a constraint");
            let mut connected =
                (exprs.iter().copied().chain([member])).filter(|expr| random[expr.index()]);
            if let Some(first) = connected.next() {
                for expr in connected {
                    sets.join(first.index(), expr.index());
                }
            }
        }

        // The roots of each component: what its expressions are found from.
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
        let mut own = vec![Own::default(); linked.len()];
        let mut fixed = Own::default();
        for &(id, expr) in &constraints {
            let dist = dists
                .binary_search_by_key(&id.index(), |(_, constraint, _)| constraint.index())
                .ok();
            let parts = dist.map_or(&[][..], |at| &dists[at].2);
            // A constraint can be a constant while its distribution is not.
            let found = [expr].iter().chain(parts).find_map(|&each| component(each));
            let into = found.map_or(&mut fixed, |at| &mut own[at]);
            into.constraints.push((id, expr));
            if let Some(at) = dist {
                into.dists.push(dists[at].0);
                into.parts.extend(&dists[at].2);
            }
        }
        for &(_, expr) in &declared {
            let at = component(expr).expect("a declaration of a random variable");
            own[at].declared.push(expr);
        }

        let mut found = vec![usize::MAX; nodes];
        let mut make = |mut roots: Vec<Expr>, own: Own, number: usize| {
            let Own {
                constraints,
                declared,
                dists,
                parts,
            } = own;
            roots.extend(constraints.iter().map(|&(_, expr)| expr));
            roots.extend(&declared);
            roots.extend(&parts);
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
                dists,
                reads,
                entries: Vec::new(),
                index: HashMap::new(),
                key: Vec::new(),
                current: 0,
                spare: None,
            }
        };
        let mut components = Vec::new();
        if !fixed.constraints.is_empty() {
            components.push(make(Vec::new(), fixed, 0));
        }
        for (variables, own) in linked.into_iter().zip(own) {
            let number = components.len();
            components.push(make(variables, own, number));
        }
        if !free.is_empty() {
            let number = components.len();
            components.push(make(free, Own::default(), number));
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

/// What the roots of one component are, apart from its variables.
#[derive(Clone, Default)]
struct Own {
    constraints: Vec<(ConstraintId, Expr)>,
    declared: Vec<Expr>,
    /// The positions of its distributions in [`Model::dists`], and what they look at.
    dists: Vec<usize>,
    parts: Vec<Expr>,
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
    /// The positions in [`Model::dists`] of the distributions of those constraints.
    dists: Vec<usize>,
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

    fn entry(&self) -> &Entry {
        let kept = self.entries.get(self.current);
        kept.or(self.spare.as_ref()).expect("prepared")
    }
}

/// A component for one set of the values that it reads.
#[derive(Clone, Debug)]
struct Entry {
    key: Box<[u64]>,
    outcome: Outcome,
}

/// What a component comes to before anything is drawn.
#[derive(Clone, Debug)]
enum Outcome {
    /// Evaluating this constraint fails.
    Invalid(ConstraintId),
    /// A constraint is false whatever the random variables are.
    False,
    /// A weight or bound of this constraint's distribution is an error.
    InvalidWeight(ConstraintId),
    /// Narrowing finds that there is no solution.
    Unsatisfiable,
    Open(Box<Open>),
}

/// A narrowed component.
#[derive(Clone, Debug)]
struct Open {
    /// What narrowing took.
    work: u64,
    /// The number and value of each random variable with one possible value.
    decided: Vec<(usize, u64)>,
    /// The distributions on its variables, with the items of those whose weights and
    /// bounds are known, and whether weights had to be rounded.
    choices: Vec<Choice>,
    rounded: bool,
    groups: Vec<Kept>,
    /// Kept if a group is solved in steps, which narrow further.
    narrowed: Option<Narrowed>,
}

/// What is kept of a group.
#[derive(Clone, Debug)]
enum Kept {
    /// Its plan, `None` if there is no solution.
    Plain(Option<Plan>),
    /// The number of a variable that is alone in its group and in one distribution,
    /// and every value left to it is a solution: each item's weight and values.
    Weighted(usize, Vec<(u128, Parts)>),
    /// A group that orderings or distributions solve in steps.
    Stepped(Group),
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
            Err(InvalidConstraint(constraint)) => Outcome::Invalid(constraint),
            Ok(None) => Outcome::False,
            Ok(Some(constraints)) => Open::narrow(call, component, states, &constraints),
        };
        Entry {
            key: component.key.as_slice().into(),
            outcome,
        }
    }

    /// As [`KEEP_LIMIT`] counts it.
    fn size(&self) -> usize {
        let open = match &self.outcome {
            Outcome::Open(open) => {
                let groups = open.groups.iter().map(|group| match group {
                    Kept::Plain(plan) => plan.as_ref().map_or(0, Plan::size),
                    Kept::Weighted(_, items) => items.iter().map(|(_, parts)| parts.len()).sum(),
                    Kept::Stepped(group) => group.variables.len() + group.evaluated.len(),
                });
                let items = open.choices.iter().flat_map(|choice| &choice.items);
                let ranges = items.flatten().map(|item| 1 + item.ranges.len() / 8);
                let narrowed = open.narrowed.as_ref().map_or(0, Narrowed::len);
                let choices = 2 * open.choices.len() + ranges.sum::<usize>();
                groups.sum::<usize>() + narrowed + choices + open.decided.len() / 8
            }
            _ => 0,
        };
        2 + self.key.len() / 8 + open
    }
}

impl Open {
    /// Narrows the component, which has a budget of [`Work`] of its own, so that the
    /// result does not depend on the others.
    fn narrow(
        call: &Call,
        component: &Component,
        states: &[Value],
        constraints: &[Expr],
    ) -> Outcome {
        let model = call.model;
        let within = &component.within;
        let (choices, rounded) = match dist::choices(model, call.request, &component.dists, states)
        {
            Ok(choices) => choices,
            Err(InvalidConstraint(constraint)) => return Outcome::InvalidWeight(constraint),
        };
        // What drawing asks about, beside what the constraints need.
        let weighted: Vec<Expr> = choices
            .iter()
            .flat_map(|choice| {
                let fixed = [Some(choice.expr), choice.guard].into_iter().flatten();
                fixed.chain(choice.random.iter().copied())
            })
            .collect();
        let mut work = Work::new(WORK_LIMIT);
        let Some(narrowed) =
            Narrowed::within(model, states, constraints, &weighted, within, &mut work)
        else {
            return Outcome::Unsatisfiable;
        };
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
        let groups = narrowed.linked_groups(model, &steps::links(&choices));
        let groups: Vec<Kept> = (groups.into_iter())
            .map(|group| {
                if let Some(kept) = weighted_alone(model, &narrowed, &choices, &group) {
                    kept
                } else if is_ordered(model, call.heights, &group)
                    || is_weighted(model, &choices, &group)
                {
                    Kept::Stepped(group)
                } else {
                    Kept::Plain(Plan::new(model, &narrowed, &group))
                }
            })
            .collect();
        let stepped = groups.iter().any(|group| matches!(group, Kept::Stepped(_)));
        Outcome::Open(Box::new(Open {
            work: work.used(),
            decided,
            choices,
            rounded,
            groups,
            narrowed: stepped.then_some(narrowed),
        }))
    }
}

/// [`Kept::Weighted`] for `group`, if it is one. Then nothing of the choice of an item
/// and a value depends on a draw, so no call has to narrow for it.
fn weighted_alone(
    model: &Model,
    narrowed: &Narrowed,
    choices: &[Choice],
    group: &Group,
) -> Option<Kept> {
    let [variable] = group.variables[..] else {
        return None;
    };
    let Node::Variable(number) = *model.node(variable) else {
        unreachable!("a group holds variables");
    };
    let mut on = choices
        .iter()
        .filter(|choice| choice.variables.binary_search(&number).is_ok());
    let (Some(choice), None) = (on.next(), on.next()) else {
        return None;
    };
    let items = choice.items.as_ref()?;
    // A guard that is not 0 holds: it has no variable of its own, as the group has
    // none but the one weighted.
    let exact = choice.expr == variable
        && group.unsettled.is_empty()
        && choice
            .guard
            .is_none_or(|guard| narrowed.decided(guard) == Some(Some(1)));
    if !exact {
        return None;
    }
    let values = &narrowed.domain(variable).values;
    let items = items.iter().filter_map(|item| {
        let values = parts(values, Some(&item.ranges));
        (!values.is_empty()).then_some((item.weight, values))
    });
    Some(Kept::Weighted(number, items.collect()))
}

#[cfg(test)]
mod tests;
