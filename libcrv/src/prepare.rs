// SPDX-License-Identifier: MIT

//! Everything about a call that can be worked out before anything is drawn: which
//! parts of the problem are separate, what is settled, which soft constraints are
//! kept, the narrowed sets, the groups, their plans, and what the first step of a
//! distribution needs.
//!
//! None of it takes the caller's random words, so that it is the same however often it
//! is done, and can be kept (see [`cache`](crate::cache)).

use std::sync::OnceLock;

use crate::budget::{Budget, DRAW_LIMIT, GUIDED_FIRST_LIMIT, PROBE_LIMIT, SPLIT_LIMIT};
use crate::cache::KEEP_LIMIT;
use crate::dist::{self, Choice};
use crate::guided;
use crate::model::{BlockId, ConstraintId, Expr, Model, Node};
use crate::narrow::{DisjointSets, Group, Narrowed};
use crate::plan::split::{Outcome, Split, groups_of_box};
use crate::plan::{Parts, Plan, parts};
use crate::random::{SplitMix64, Uniform};
use crate::request::{Request, Value};
use crate::settle::{self, Unsettled, Within, settle_within};
use crate::soft;
use crate::solver::Approximation;
use crate::steps::{self, Drawing, Drawn, is_ordered, is_weighted};

/// The seed of the stream of the exact tries of preparing.
const PROBE_SEED: u64 = 0x2b99_2ddf_a232_49d6;

/// What preparing works in, kept to reuse the allocations.
#[derive(Clone, Debug, Default)]
pub(crate) struct Scratch {
    /// What the plans work in. A try reads only what it has written, so that all
    /// models can share it.
    pub(crate) buffer: Vec<Option<u64>>,
    /// What settling gives each expression.
    pub(crate) states: Vec<Value>,
    /// The values of the variables while preparing draws, at their numbers. Only
    /// those of the component being prepared mean something.
    solution: Vec<u64>,
}

/// The joint probabilities that [`Drawing::table`] fits for linked distributions: the
/// tuples of their values and the weight of each.
pub(crate) type Table = (Vec<Vec<u64>>, Vec<u64>);

/// What the first step of a group that is solved in steps takes, worked out ahead.
/// It holds for the narrowed component itself, before anything is chosen, so it is
/// passed only along the draw of that state.
#[derive(Clone, Debug, Default)]
pub(crate) enum FirstStep {
    #[default]
    None,
    /// The distribution of a constraint that is taken first and alone.
    Items(ConstraintId, Vec<ItemStep>),
    /// Linked distributions, those of these constraints: what fitting their table
    /// gave, and the work it took.
    Table(Box<[ConstraintId]>, Result<Table, bool>, u64),
    /// A step without distributions: its plan, and the split if the plan hits too
    /// rarely.
    Plan(Box<Plan>, Option<Box<Split>>),
}

/// The most values of the items of one distribution that [`ItemStep::after`] has a
/// place for.
const KEPT_VALUES: u64 = 256;

/// An item of the distribution of [`FirstStep::Items`].
#[derive(Clone, Debug)]
pub(crate) struct ItemStep {
    /// Whether it has a value that may be taken.
    pub(crate) possible: bool,
    /// The work that told.
    pub(crate) work: u64,
    /// What each of its values leads to, in their order, filled when a call first
    /// takes the value; empty if the distribution has more than [`KEPT_VALUES`] or
    /// they could be too large to keep.
    pub(crate) after: Box<[OnceLock<AfterValue>]>,
}

/// The step after the value of a distribution, which depends only on the value.
#[derive(Clone, Debug)]
pub(crate) struct AfterValue {
    /// The state with the value, `None` if narrowing rules it out.
    pub(crate) state: Option<Narrowed>,
    /// Its groups, each with its first step.
    pub(crate) groups: Vec<(Group, FirstStep)>,
    /// The work that narrowing took, which a call that finds this spends too.
    pub(crate) work: u64,
}

impl FirstStep {
    /// The places for values, each of which can come to hold a state of the problem.
    fn places(&self) -> usize {
        match self {
            FirstStep::Items(_, items) => items.iter().map(|item| item.after.len()).sum(),
            FirstStep::None | FirstStep::Table(..) | FirstStep::Plan(..) => 0,
        }
    }

    /// Fills in the first step of each group that is solved in steps.
    fn prepare(
        call: &Call,
        choices: &[Choice],
        narrowed: &Narrowed,
        groups: &mut [GroupPlan],
        buffer: &mut [Option<u64>],
        solution: &mut [u64],
        splitting: &mut Budget,
    ) {
        let model = call.model;
        if !(groups.iter()).any(|plan| matches!(plan, GroupPlan::Stepped(..))) {
            return;
        }
        call.write_known(solution);
        let mut drawing = Drawing {
            model,
            heights: call.heights,
            inexact: Approximation::default(),
            choose: (),
            work: Budget::new(DRAW_LIMIT),
            buffer,
            solution,
        };
        for plan in groups {
            let GroupPlan::Stepped(group, first) = plan else {
                continue;
            };
            let dists = drawing.due(narrowed, group, choices);
            let Some(&choice) = dists.first() else {
                let (checks, rest) = drawing.split_step(narrowed, group);
                if let Some(plan) = Plan::new(model, narrowed, &checks) {
                    // A step with no later one is drawn as a group of one step.
                    let split = (!rest.is_empty())
                        .then(|| {
                            let buffers = (&mut *drawing.buffer, &mut *drawing.solution);
                            steps::split_first(model, narrowed, &checks, &plan, splitting, buffers)
                        })
                        .flatten();
                    *first = FirstStep::Plan(Box::new(plan), split.map(Box::new));
                }
                continue;
            };
            // A condition, bound or weight that is not decided is drawn first.
            let mut undecided = dists.iter().flat_map(|choice| &choice.inputs);
            if undecided.any(|&part| narrowed.decided(part).is_none()) {
                continue;
            }
            drawing.work = Budget::new(DRAW_LIMIT);
            if dists.len() > 1 {
                let table = drawing.table(narrowed, group, &dists);
                let of = dists.iter().map(|choice| choice.constraint).collect();
                *first = FirstStep::Table(of, table, drawing.work.used());
                continue;
            }
            let weighted = drawing.items_of(narrowed, choice);
            let values = &narrowed.domain(choice.expr).values;
            let sets: Vec<_> = (weighted.iter())
                .map(|item| values.intersect_ranges(&item.ranges))
                .collect();
            let count = sets
                .iter()
                .fold(0_u128, |sum, set| sum.saturating_add(set.count()));
            // What is kept must leave most of the limit to other calls.
            let keep = count <= u128::from(KEPT_VALUES)
                && count as usize * narrowed.len() <= KEEP_LIMIT / 4;
            let items = sets.into_iter().map(|set| {
                drawing.work = Budget::new(DRAW_LIMIT);
                let places = if keep { set.count() } else { 0 };
                let possible = !set.is_empty() && {
                    let only = crate::rules::Domain::defined(set);
                    drawing
                        .restricted(narrowed, group, choice.expr, &only)
                        .is_some()
                };
                ItemStep {
                    possible,
                    work: drawing.work.used(),
                    after: (0..places).map(|_| OnceLock::new()).collect(),
                }
            });
            *first = FirstStep::Items(choice.constraint, items.collect());
        }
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
pub(crate) struct Layout {
    enabled: Box<[bool]>,
    kinds: Box<[Kind]>,
    /// [`steps::heights`] of the calls.
    pub(crate) heights: Result<Vec<usize>, BlockId>,
    /// The constraints without a random variable first, if there are any, then those
    /// of each set of random variables that constraints connect, in the order of its
    /// first variable, then the random variables without constraints.
    pub(crate) components: Vec<Component>,
}

impl Layout {
    pub(crate) fn new(model: &Model, request: Request) -> Layout {
        let connections = Connections::find(model, request);
        Layout {
            enabled: request.enabled.into(),
            kinds: request.values.iter().map(|&value| kind(value)).collect(),
            heights: steps::heights(model, request),
            components: connections.components(model, request),
        }
    }

    pub(crate) fn fits(&self, request: Request) -> bool {
        *self.enabled == *request.enabled
            && (self.kinds.iter().copied()).eq(request.values.iter().map(|&value| kind(value)))
    }

    /// As [`KEEP_LIMIT`] counts it.
    pub(crate) fn size(&self) -> usize {
        let components = self.components.iter().map(|component| {
            let expressions = component.within.len() + component.constraints.len();
            2 + (expressions + component.reads.len()) / 8
        });
        1 + self.kinds.len() / 64 + components.sum::<usize>()
    }
}

/// What is in force in a call, and which random variables it connects.
struct Connections {
    constraints: Vec<(ConstraintId, Expr)>,
    /// [`Model::declared`] of the random variables, each with its variable's number.
    declared: Vec<(usize, Expr)>,
    /// The distributions in force: each one's position in [`Model::dists`], its
    /// constraint and the expressions that settling and drawing look at.
    dists: Vec<(usize, ConstraintId, Vec<Expr>)>,
    /// The `disable soft` items in force, each with the soft constraints that it
    /// mentions.
    disables: Vec<(usize, Vec<ConstraintId>)>,
    /// Whether a constraint in force needs each expression.
    reached: Vec<bool>,
    /// Whether each expression depends on a random variable.
    random: Vec<bool>,
    /// The expressions that are connected.
    sets: DisjointSets,
}

impl Connections {
    fn find(model: &Model, request: Request) -> Connections {
        let constraints: Vec<(ConstraintId, Expr)> = model
            .constraints()
            .filter(|&(id, _)| request.enabled[model.block(id).index()])
            .collect();
        let declared: Vec<(usize, Expr)> = (model.declared().iter())
            .filter(|&&(number, _)| request.values[number] == Value::Random)
            .copied()
            .collect();

        let dists: Vec<(usize, ConstraintId, Vec<Expr>)> = (model.dists().iter().enumerate())
            .filter(|(_, dist)| request.enabled[model.block(dist.constraint).index()])
            .map(|(at, dist)| (at, dist.constraint, dist.parts().collect()))
            .collect();

        let disables: Vec<(usize, Vec<ConstraintId>)> = (model.disables().iter().enumerate())
            .filter(|(_, disable)| request.enabled[disable.block.index()])
            .map(|(at, disable)| {
                let mut mentions = Vec::new();
                // A constraint of a disabled block is not there to be discarded.
                soft::mentioned(model, disable, |id| {
                    if request.enabled[model.block(id).index()] {
                        mentions.push(id);
                    }
                });
                (at, mentions)
            })
            .collect();
        let guard_of = |at: usize| model.disables()[at].guard;

        let nodes = model.nodes().len();
        let mut reached = vec![false; nodes];
        for &(_, expr) in &constraints {
            reached[expr.index()] = true;
        }
        for expr in dists.iter().flat_map(|(_, _, exprs)| exprs) {
            reached[expr.index()] = true;
        }
        for expr in disables.iter().filter_map(|&(at, _)| guard_of(at)) {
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

        // A condition of a `disable soft` that depends on random variables, which
        // known values can still settle, is with what it mentions.
        for (at, mentions) in &disables {
            let Some(guard) = guard_of(*at).filter(|guard| random[guard.index()]) else {
                continue;
            };
            for &id in mentions {
                let (_, member) = model.constraints().nth(id.index()).expect("a constraint");
                if random[member.index()] {
                    sets.join(guard.index(), member.index());
                }
            }
        }

        Connections {
            constraints,
            declared,
            dists,
            disables,
            reached,
            random,
            sets,
        }
    }

    /// The components that what is connected forms, in the order of
    /// [`Layout::components`].
    fn components(self, model: &Model, request: Request) -> Vec<Component> {
        let Connections {
            constraints,
            declared,
            dists,
            disables,
            reached,
            random,
            mut sets,
        } = self;
        let guard_of = |at: usize| model.disables()[at].guard;
        let nodes = model.nodes().len();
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
        // Each item goes where its condition is, and where what it mentions is.
        for (at, mentions) in &disables {
            let guard = guard_of(*at);
            let mut places: Vec<Option<usize>> = (mentions.iter())
                .map(|id| {
                    let (_, member) = model.constraints().nth(id.index()).expect("a constraint");
                    component(member)
                })
                .collect();
            if let Some(place) = guard.and_then(&mut component) {
                places.push(Some(place));
            }
            if places.is_empty() {
                places.push(None);
            }
            places.sort_unstable();
            places.dedup();
            for place in places {
                let into = place.map_or(&mut fixed, |at| &mut own[at]);
                into.disables.push(*at);
                into.parts.extend(guard);
            }
        }

        let mut found = vec![usize::MAX; nodes];
        let mut make = |mut roots: Vec<Expr>, own: Own, number: usize| {
            let Own {
                constraints,
                declared,
                dists,
                disables,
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
                disables,
                reads,
            }
        };
        let mut components = Vec::new();
        if !fixed.constraints.is_empty() || !fixed.disables.is_empty() {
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
        components
    }
}

/// What the roots of one component are, apart from its variables.
#[derive(Clone, Default)]
struct Own {
    constraints: Vec<(ConstraintId, Expr)>,
    declared: Vec<Expr>,
    /// The positions of its distributions in [`Model::dists`], and what they look at.
    dists: Vec<usize>,
    /// The positions in [`Model::disables`] of the items that count for it.
    disables: Vec<usize>,
    parts: Vec<Expr>,
}

/// Constraints that share no random variable with the others.
#[derive(Clone, Debug)]
pub(crate) struct Component {
    /// The expressions of the constraints and variables, ascending, the operands of
    /// each among them.
    within: Vec<Expr>,
    /// The enabled constraints, in the order they were made.
    constraints: Vec<(ConstraintId, Expr)>,
    /// [`Model::declared`] of the random variables.
    declared: Vec<Expr>,
    /// The positions in [`Model::dists`] of the distributions of those constraints.
    dists: Vec<usize>,
    /// [`Own::disables`].
    disables: Vec<usize>,
    /// The numbers of the known variables whose values the component depends on.
    reads: Vec<usize>,
}

impl Component {
    /// Whether the component depends on no value of a call.
    pub(crate) fn reads_nothing(&self) -> bool {
        self.reads.is_empty()
    }

    /// Writes into `key` the values of the call that [`prepare`] looks at.
    pub(crate) fn key(&self, request: Request, key: &mut Vec<u64>) {
        key.clear();
        key.extend(self.reads.iter().map(|&read| match request.values[read] {
            Value::Known(value) => value,
            _ => unreachable!("a read variable is known"),
        }));
    }
}

/// What a component comes to before anything is drawn: a property of the model, the
/// layout of the call and the values that the component reads.
#[derive(Clone, Debug)]
pub(crate) enum Prepared {
    /// Settling finds an error.
    Failed(Unsettled),
    /// A constraint is false whatever the random variables are, or narrowing finds
    /// that there is no solution.
    Unsatisfiable,
    Ready(Box<Ready>),
}

/// A narrowed component.
#[derive(Clone, Debug)]
pub(crate) struct Ready {
    /// What narrowing took, which every call that uses it is charged.
    pub(crate) work: u64,
    /// The number and value of each random variable with one possible value.
    pub(crate) decided: Vec<(usize, u64)>,
    /// The distributions on its variables, with the items of those whose weights and
    /// bounds are known.
    pub(crate) choices: Vec<Choice>,
    /// Why the values are inexact before anything is drawn.
    pub(crate) inexact: Approximation,
    pub(crate) groups: Vec<GroupPlan>,
    /// Which drawing in steps narrows further, and the search of a group that
    /// drawing gives up on starts from.
    pub(crate) narrowed: Narrowed,
}

/// How a group is drawn.
#[derive(Clone, Debug)]
pub(crate) enum GroupPlan {
    /// A group drawn in one step, with its plan, `None` if there is no solution.
    Plain(Plan, Group),
    /// A group drawn in one step whose plan hits too rarely, split.
    Split(Box<Split>, Group),
    /// The number of a variable that is alone in its group and in one distribution,
    /// and every value left to it is a solution: each item's weight and values.
    Weighted(usize, Vec<(u128, Parts)>),
    /// A group that orderings or distributions solve in steps.
    Stepped(Group, FirstStep),
    /// A group drawn in one step for which the exact tries of preparing did not
    /// succeed, so that calls make none, and whether guided descents end for it.
    Approximate(Group, bool),
}

impl GroupPlan {
    /// What is held beside the narrowed problem and the places for values, as
    /// [`KEEP_LIMIT`](crate::cache::KEEP_LIMIT) counts it. The work that finding
    /// this took leaves nothing behind.
    fn size(&self) -> usize {
        match self {
            GroupPlan::Plain(plan, _) => plan.size(),
            GroupPlan::Split(split, _) => split.size(),
            GroupPlan::Weighted(_, items) => items.len(),
            GroupPlan::Approximate(..) => 0,
            GroupPlan::Stepped(_, first) => match first {
                FirstStep::None => 0,
                FirstStep::Items(_, items) => items.len(),
                FirstStep::Table(_, table, _) => {
                    table.as_ref().map_or(0, |(tuples, _)| tuples.len())
                }
                FirstStep::Plan(plan, split) => {
                    plan.size() + split.as_ref().map_or(0, |split| split.size())
                }
            },
        }
    }
}

/// Prepares a component for a call with these values and `heights`. What is random in
/// it comes from streams of its own, never from the caller's.
pub(crate) fn prepare(
    model: &Model,
    request: Request,
    heights: &[usize],
    component: &Component,
    scratch: &mut Scratch,
) -> Prepared {
    if scratch.states.len() < model.nodes().len() {
        scratch.states.resize(model.nodes().len(), Value::Random);
    }
    let within = Within {
        expressions: &component.within,
        constraints: &component.constraints,
        declared: &component.declared,
        disables: &component.disables,
    };
    match settle_within(model, request.values, &within, &mut scratch.states) {
        Err(failed) => Prepared::Failed(failed),
        Ok(None) => Prepared::Unsatisfiable,
        Ok(Some(open)) => {
            let call = Call {
                model,
                request,
                heights,
                within: &component.within,
            };
            Ready::narrow(&call, component, open, scratch)
        }
    }
}

impl Prepared {
    /// As [`KEEP_LIMIT`](crate::cache::KEEP_LIMIT) counts it: the expressions kept,
    /// and for what is made from them the work that took.
    pub(crate) fn size(&self) -> usize {
        let Prepared::Ready(open) = self else {
            return 2;
        };
        // What a call adds later is counted now, as the largest it can get.
        let places = open.groups.iter().map(|group| match group {
            GroupPlan::Stepped(_, first) => first.places(),
            _ => 0,
        });
        let held = open.groups.iter().map(GroupPlan::size);
        2 + (1 + places.sum::<usize>()) * open.narrowed.len() + held.sum::<usize>()
    }
}

/// The part of the call that a component is prepared for.
struct Call<'a> {
    model: &'a Model,
    request: Request<'a>,
    heights: &'a [usize],
    /// The expressions of the component.
    within: &'a [Expr],
}

impl Call<'_> {
    /// Writes into `solution`, at the numbers of the component's variables, their
    /// known values, which weights can read, and 0 for the others. It takes no time
    /// in proportion to the rest of the model, which may have many components.
    fn write_known(&self, solution: &mut [u64]) {
        for &expr in self.within {
            if let Node::Variable(number) = *self.model.node(expr) {
                solution[number] = match self.request.values[number] {
                    Value::Known(value) => value,
                    Value::Random | Value::Error => 0,
                };
            }
        }
    }
}

impl Ready {
    /// Narrows the component, which has a budget of [`Budget`] of its own, so that the
    /// result does not depend on the others.
    fn narrow(
        call: &Call,
        component: &Component,
        open: settle::Open,
        scratch: &mut Scratch,
    ) -> Prepared {
        let model = call.model;
        let states = &scratch.states[..];
        let within = &component.within;
        let settle::Open {
            mut constraints,
            soft,
            mut dropped,
        } = open;
        let mut inexact = Approximation::default();
        if !soft.is_empty() {
            let (kept, unproved) = soft::kept(model, states, within, &constraints, &soft);
            if unproved {
                inexact.mark(Approximation::SOFT);
            }
            for &(id, _) in &soft {
                dropped[id.index()] = true;
            }
            for (id, expr) in kept {
                dropped[id.index()] = false;
                constraints.push(expr);
            }
        }
        let constraints = &constraints;
        let choices = dist::choices(model, call.request, &component.dists, states, &dropped);
        // Under a `disable soft` whose condition can be undefined, the condition of
        // a soft distribution cannot say when exactly its weights apply.
        let unsure = choices.iter().any(|choice| {
            let guard = model.dist(choice.constraint).guard;
            model.is_soft(choice.constraint)
                && guard.is_some_and(|guard| model.can_be_undefined(guard))
        });
        if unsure {
            inexact.mark(Approximation::WEIGHTS);
        }
        // What drawing asks about, beside what the constraints need.
        let links = steps::links(model, &choices);
        let mut work = Budget::new(DRAW_LIMIT);
        let Some(narrowed) =
            Narrowed::within(model, states, constraints, &links, within, &mut work)
        else {
            return Prepared::Unsatisfiable;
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
        let groups = narrowed.groups(model);
        // Each group has an equal share of the work of splitting that is left when its
        // turn comes, so that the first ones cannot leave the others none.
        let mut waiting = groups.iter().filter(|g| !g.unsettled.is_empty()).count() as u64;
        let mut splitting = Budget::new(SPLIT_LIMIT);
        if scratch.buffer.len() < model.nodes().len() {
            scratch.buffer.resize(model.nodes().len(), None);
        }
        if scratch.solution.len() < model.variables().len() {
            scratch.solution.resize(model.variables().len(), 0);
        }
        let groups: Option<Vec<GroupPlan>> = (groups.into_iter())
            .map(|group| {
                if let Some(kept) = weighted_alone(model, &narrowed, &choices, &group) {
                    kept
                } else if is_ordered(model, call.heights, &group)
                    || is_weighted(model, &choices, &group)
                {
                    Some(GroupPlan::Stepped(group, FirstStep::None))
                } else {
                    let buffers = (&mut scratch.buffer[..], &mut scratch.solution[..]);
                    let share = SPLIT_LIMIT.saturating_sub(splitting.used()) / waiting.max(1);
                    waiting = waiting.saturating_sub(u64::from(!group.unsettled.is_empty()));
                    splitting.share(share, |budget| {
                        plain(model, &narrowed, group, budget, buffers)
                    })
                }
            })
            .collect();
        // Planning can prove what narrowing does not.
        let Some(mut groups) = groups else {
            return Prepared::Unsatisfiable;
        };
        let buffer = &mut scratch.buffer;
        FirstStep::prepare(
            call,
            &choices,
            &narrowed,
            &mut groups,
            buffer,
            &mut scratch.solution,
            &mut splitting,
        );
        probe(
            call,
            &choices,
            &narrowed,
            &mut groups,
            buffer,
            &mut scratch.solution,
        );
        Prepared::Ready(Box::new(Ready {
            work: work.used() + splitting.used(),
            decided,
            choices,
            inexact,
            groups,
            narrowed,
        }))
    }
}

/// Draws each split group once with random words of a fixed seed, and makes those
/// for which that fails [`GroupPlan::Approximate`]. So no call pays for tries that are
/// unlikely to succeed, and what calls do stays a property of the problem. A group
/// solved in steps is not one of them: whether its later steps succeed depends on the
/// values that a call draws first, and those keep their order.
fn probe(
    call: &Call,
    choices: &[Choice],
    narrowed: &Narrowed,
    groups: &mut [GroupPlan],
    buffer: &mut [Option<u64>],
    solution: &mut [u64],
) {
    if !(groups.iter()).any(|plan| matches!(plan, GroupPlan::Split(..))) {
        return;
    }
    let model = call.model;
    call.write_known(solution);
    let mut stream = SplitMix64(PROBE_SEED);
    for plan in groups {
        let GroupPlan::Split(_, group) = plan else {
            continue;
        };
        let group = group.clone();
        let mut drawing = Drawing {
            model,
            heights: call.heights,
            inexact: Approximation::default(),
            choose: Uniform::new(&mut stream),
            work: Budget::probe(PROBE_LIMIT),
            buffer,
            solution: &mut *solution,
        };
        if drawing.planned_group(narrowed, plan, choices) != Drawn::OutOfWork {
            continue;
        }
        let mut budget = Budget::new(GUIDED_FIRST_LIMIT);
        let choose = &mut drawing.choose;
        let descents = guided::draw(model, narrowed, &group.variables, &mut budget, choose);
        *plan = GroupPlan::Approximate(group, descents.is_some());
    }
}

/// The plan of a group drawn in one step, split if it hits too rarely; `None` if it
/// has no solution.
fn plain(
    model: &Model,
    narrowed: &Narrowed,
    group: Group,
    splitting: &mut Budget,
    buffers: (&mut [Option<u64>], &mut [u64]),
) -> Option<GroupPlan> {
    let plan = Plan::new(model, narrowed, &group)?;
    // Without a check, a try that misses has no box that would miss less.
    if group.unsettled.is_empty() {
        return Some(GroupPlan::Plain(plan, group));
    }
    let outcome = Split::of(
        model,
        narrowed,
        &group,
        &plan,
        splitting,
        groups_of_box,
        buffers,
    );
    match outcome {
        Outcome::Keep => Some(GroupPlan::Plain(plan, group)),
        Outcome::Split(split) => Some(GroupPlan::Split(Box::new(split), group)),
        Outcome::NoSolution => None,
    }
}

/// [`GroupPlan::Weighted`] for `group`, if it is one, or `Some(None)` if it is one
/// without a solution. Then nothing of the choice of an item and a value depends on a
/// draw, so no call has to narrow for it.
fn weighted_alone(
    model: &Model,
    narrowed: &Narrowed,
    choices: &[Choice],
    group: &Group,
) -> Option<Option<GroupPlan>> {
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
            .guard()
            .is_none_or(|guard| narrowed.decided(guard) == Some(Some(1)));
    if !exact {
        return None;
    }
    let values = &narrowed.domain(variable).values;
    let items = items.iter().filter_map(|item| {
        let values = parts(values, Some(&item.ranges));
        (!values.is_empty()).then_some((item.weight, values))
    });
    let items: Vec<_> = items.collect();
    Some((!items.is_empty()).then_some(GroupPlan::Weighted(number, items)))
}
