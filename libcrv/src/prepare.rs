// SPDX-License-Identifier: MIT

//! Everything about a call that can be worked out before anything is drawn: which
//! parts of the problem are separate, what is settled, which soft constraints are
//! kept, the narrowed sets, the groups, their plans, and what the first step of a
//! distribution needs.
//!
//! None of it takes the caller's random words, so that it is the same however often it
//! is done, and can be kept (see [`cache`](crate::cache)).

use crate::budget::{Budget, DRAW_LIMIT, GUIDED_FIRST_LIMIT, PROBE_LIMIT, SPLIT_LIMIT};
use crate::dist::{self, Choice};
use crate::draw::split::{Outcome, Split, groups_of_box};
use crate::draw::{Parts, Plan, parts};
use crate::guided;
use crate::model::{BlockId, ConstraintId, Expr, Model, Node};
use crate::narrow::{DisjointSets, Group, Narrowed};
use crate::random::{SplitMix64, Uniform};
use crate::request::{Request, Value};
use crate::settle::{self, InvalidConstraint, Unsettled, Within, settle_within};
use crate::soft;
use crate::steps::{self, Drawing, Drawn, Inexact, is_ordered, is_weighted};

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
}

/// The joint probabilities that [`Drawing::table`] fits for linked distributions: the
/// tuples of their values and the weight of each.
pub(crate) type Table = (Vec<Vec<u64>>, Vec<u64>);

/// What the first step of the groups that are solved in steps takes, worked out
/// ahead. It holds only for the narrowed component itself, before anything is chosen.
#[derive(Clone, Debug, Default)]
pub(crate) struct First {
    /// For the distribution of a constraint that is taken first and alone: for each
    /// item, whether it has a value that may be taken, and the work that told.
    items: Vec<(ConstraintId, Vec<(bool, u64)>)>,
    /// For linked distributions, the first of them: their table, `None` if they are
    /// taken one after the other, and the work it took.
    tables: Vec<(ConstraintId, Option<Table>, u64)>,
    /// For a step without distributions whose plan hits too rarely: the first
    /// variable of its group and the split.
    splits: Vec<(Expr, Split)>,
    /// For a group of which no distribution acts in the first step, by its first
    /// variable: the plan of that step.
    plans: Vec<(Expr, Plan)>,
}

impl First {
    /// Whether the item of the distribution has a value, and the work to charge.
    pub(crate) fn item(&self, constraint: ConstraintId, item: usize) -> Option<(bool, u64)> {
        let found = self.items.iter().find(|(of, _)| *of == constraint);
        found.map(|(_, items)| items[item])
    }

    /// The table of the linked distributions of which this is the first, and the work
    /// to charge.
    pub(crate) fn table(&self, constraint: ConstraintId) -> Option<(Option<&Table>, u64)> {
        let found = self.tables.iter().find(|table| table.0 == constraint);
        found.map(|(_, table, work)| (table.as_ref(), *work))
    }

    /// The split of the first step of the group whose first variable this is.
    pub(crate) fn split(&self, variable: Expr) -> Option<&Split> {
        let found = self.splits.iter().find(|(of, _)| *of == variable);
        found.map(|(_, split)| split)
    }

    /// The plan of the first step of the group that begins with `variable`.
    pub(crate) fn plan(&self, variable: Expr) -> Option<&Plan> {
        let found = self.plans.iter().find(|(of, _)| *of == variable);
        found.map(|(_, plan)| plan)
    }

    fn size(&self) -> usize {
        let splits = self.splits.iter().map(|(_, split)| split.size());
        let plans = self.plans.iter().map(|(_, plan)| plan.size());
        let items = self.items.iter().map(|(_, items)| items.len());
        let tables = self.tables.iter().flat_map(|table| &table.1);
        let tuples = tables.map(|(tuples, _)| tuples.len());
        let plans = plans.sum::<usize>() + splits.sum::<usize>();
        plans + items.sum::<usize>() / 4 + tuples.sum::<usize>()
    }

    fn new(
        call: &Call,
        choices: &[Choice],
        narrowed: &Narrowed,
        groups: &[GroupPlan],
        buffer: &mut Vec<Option<u64>>,
        splitting: &mut Budget,
    ) -> First {
        let model = call.model;
        if buffer.len() < model.nodes().len() {
            buffer.resize(model.nodes().len(), None);
        }
        // A component of many has its values copied only if it has a use for them.
        if !(groups.iter()).any(|plan| matches!(plan, GroupPlan::Stepped(_))) {
            return First::default();
        }
        let mut solution = call.known_values();
        let mut drawing = Drawing {
            model,
            heights: call.heights,
            inexact: Inexact::default(),
            first: None,
            choose: (),
            work: Budget::new(DRAW_LIMIT),
            buffer,
            solution: &mut solution,
        };
        let mut first = First::default();
        for group in groups {
            let GroupPlan::Stepped(group) = group else {
                continue;
            };
            let dists = drawing.due(narrowed, group, choices);
            let Some(&choice) = dists.first() else {
                let (checks, rest) = drawing.split_step(narrowed, group);
                if let Some(plan) = Plan::new(model, narrowed, &checks) {
                    // A step with no later one is drawn as a group of one step.
                    if !rest.is_empty()
                        && let Some(split) =
                            steps::split_first(model, narrowed, &checks, &plan, splitting)
                    {
                        first.splits.push((group.variables[0], split));
                    }
                    first.plans.push((group.variables[0], plan));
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
                let work = drawing.work.used();
                first.tables.push((choice.constraint, table, work));
                continue;
            }
            let weighted = drawing.items_of(narrowed, choice);
            let items = weighted.iter().map(|item| {
                let values = &narrowed.domain(choice.expr).values;
                let set = values.intersect_ranges(&item.ranges);
                drawing.work = Budget::new(DRAW_LIMIT);
                let possible = !set.is_empty() && {
                    let only = crate::rules::Domain::defined(set);
                    drawing
                        .restricted(narrowed, group, choice.expr, &only)
                        .is_some()
                };
                (possible, drawing.work.used())
            });
            let items = items.collect();
            first.items.push((choice.constraint, items));
        }
        first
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

        // The `disable soft` items in force, each with the soft constraints that it
        // mentions.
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

        // The expressions that a constraint in force needs.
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
        Layout {
            enabled: request.enabled.into(),
            kinds: request.values.iter().map(|&value| kind(value)).collect(),
            heights: steps::heights(model, request),
            components,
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
    /// The condition of the `disable soft` at this position of [`Model::disables`] is
    /// an error.
    InvalidDisable(usize),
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
pub(crate) struct Open {
    /// What narrowing took, which every call that uses it is charged.
    pub(crate) work: u64,
    /// The number and value of each random variable with one possible value.
    pub(crate) decided: Vec<(usize, u64)>,
    /// The distributions on its variables, with the items of those whose weights and
    /// bounds are known.
    pub(crate) choices: Vec<Choice>,
    /// Why the values are inexact before anything is drawn.
    pub(crate) inexact: Inexact,
    pub(crate) groups: Vec<GroupPlan>,
    /// Which drawing in steps narrows further, and the search of a group that
    /// drawing gives up on starts from.
    pub(crate) narrowed: Narrowed,
    /// Of the first step of each group that distributions weigh.
    pub(crate) first: First,
}

/// How a group is drawn.
#[derive(Clone, Debug)]
pub(crate) enum GroupPlan {
    /// A group drawn in one step, with its plan, `None` if there is no solution.
    Plain(Option<Plan>, Group),
    /// A group drawn in one step whose plan hits too rarely, split.
    Split(Box<Split>, Group),
    /// The number of a variable that is alone in its group and in one distribution,
    /// and every value left to it is a solution: each item's weight and values.
    Weighted(usize, Vec<(u128, Parts)>),
    /// A group that orderings or distributions solve in steps.
    Stepped(Group),
    /// A group drawn in one step for which the exact tries of preparing did not
    /// succeed, so that calls make none, and whether guided descents end for it.
    Approximate(Group, bool),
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
        Err(Unsettled::Disable(at)) => Prepared::InvalidDisable(at),
        Err(Unsettled::Constraint(constraint)) => Prepared::Invalid(constraint),
        Ok(None) => Prepared::False,
        Ok(Some(open)) => {
            let call = Call {
                model,
                request,
                heights,
            };
            Open::narrow(&call, component, open, scratch)
        }
    }
}

impl Prepared {
    /// As [`KEEP_LIMIT`](crate::cache::KEEP_LIMIT) counts it.
    pub(crate) fn size(&self) -> usize {
        let Prepared::Open(open) = self else {
            return 2;
        };
        let groups = open.groups.iter().map(|group| match group {
            GroupPlan::Plain(plan, group) => {
                let plan = plan.as_ref().map_or(0, Plan::size);
                plan + group.evaluated.len() / 8
            }
            GroupPlan::Split(split, group) => split.size() + group.evaluated.len() / 8,
            GroupPlan::Weighted(_, items) => items.iter().map(|(_, parts)| parts.len()).sum(),
            GroupPlan::Stepped(group) | GroupPlan::Approximate(group, _) => {
                group.variables.len() + group.evaluated.len()
            }
        });
        let items = open.choices.iter().flat_map(|choice| &choice.items);
        let ranges = items.flatten().map(|item| 1 + item.ranges.len() / 8);
        let narrowed = open.narrowed.len();
        let choices = 2 * open.choices.len() + ranges.sum::<usize>();
        let sizes = groups.sum::<usize>() + narrowed + choices + open.first.size();
        2 + sizes + open.decided.len() / 8
    }
}

/// The part of the call that a component is prepared for.
struct Call<'a> {
    model: &'a Model,
    request: Request<'a>,
    heights: &'a [usize],
}

impl Call<'_> {
    /// The known values of the call at their variables' numbers, which weights can
    /// read, and 0 for the others.
    fn known_values(&self) -> Vec<u64> {
        let values = self.request.values.iter();
        values
            .map(|&value| match value {
                Value::Known(value) => value,
                Value::Random | Value::Error => 0,
            })
            .collect()
    }
}

impl Open {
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
        let mut inexact = Inexact::default();
        if !soft.is_empty() {
            let (kept, unproved) = soft::kept(model, states, within, &constraints, &soft);
            if unproved {
                inexact.mark(Inexact::SOFT);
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
        let choices = match dist::choices(model, call.request, &component.dists, states, &dropped) {
            Ok(choices) => choices,
            Err(InvalidConstraint(constraint)) => return Prepared::InvalidWeight(constraint),
        };
        // Under a `disable soft` whose condition can be undefined, the condition of
        // a soft distribution cannot say when exactly its weights apply.
        let unsure = choices.iter().any(|choice| {
            let guard = model.dist(choice.constraint).guard;
            model.is_soft(choice.constraint)
                && guard.is_some_and(|guard| model.can_be_undefined(guard))
        });
        if unsure {
            inexact.mark(Inexact::WEIGHTS);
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
        // The groups share the work of splitting, in their order.
        let mut splitting = Budget::new(SPLIT_LIMIT);
        let groups: Vec<GroupPlan> = (groups.into_iter())
            .map(|group| {
                if let Some(kept) = weighted_alone(model, &narrowed, &choices, &group) {
                    kept
                } else if is_ordered(model, call.heights, &group)
                    || is_weighted(model, &choices, &group)
                {
                    GroupPlan::Stepped(group)
                } else {
                    plain(model, &narrowed, group, &mut splitting)
                }
            })
            .collect();
        let buffer = &mut scratch.buffer;
        let first = First::new(call, &choices, &narrowed, &groups, buffer, &mut splitting);
        let mut groups = groups;
        probe(call, &choices, &narrowed, &first, &mut groups, buffer);
        Prepared::Open(Box::new(Open {
            work: work.used() + splitting.used(),
            decided,
            choices,
            inexact,
            groups,
            narrowed,
            first,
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
    first: &First,
    groups: &mut [GroupPlan],
    buffer: &mut [Option<u64>],
) {
    // A component of many has its values copied only if it has a use for them.
    if !(groups.iter()).any(|plan| matches!(plan, GroupPlan::Split(..))) {
        return;
    }
    let model = call.model;
    let mut solution = call.known_values();
    let mut stream = SplitMix64(PROBE_SEED);
    for plan in groups {
        let GroupPlan::Split(_, group) = plan else {
            continue;
        };
        let group = group.clone();
        let mut drawing = Drawing {
            model,
            heights: call.heights,
            inexact: Inexact::default(),
            first: Some((narrowed, first)),
            choose: Uniform::new(&mut stream),
            work: Budget::probe(PROBE_LIMIT),
            buffer,
            solution: &mut solution,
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

/// The plan of a group drawn in one step, split if it hits too rarely.
fn plain(model: &Model, narrowed: &Narrowed, group: Group, splitting: &mut Budget) -> GroupPlan {
    let Some(plan) = Plan::new(model, narrowed, &group) else {
        return GroupPlan::Plain(None, group);
    };
    // Without a check, a try that misses has no box that would miss less.
    if group.unsettled.is_empty() {
        return GroupPlan::Plain(Some(plan), group);
    }
    match Split::of(model, narrowed, &group, &plan, splitting, groups_of_box) {
        Outcome::Keep => GroupPlan::Plain(Some(plan), group),
        Outcome::Split(split) => GroupPlan::Split(Box::new(split), group),
        Outcome::NoSolution => GroupPlan::Plain(None, group),
    }
}

/// [`GroupPlan::Weighted`] for `group`, if it is one. Then nothing of the choice of an item
/// and a value depends on a draw, so no call has to narrow for it.
fn weighted_alone(
    model: &Model,
    narrowed: &Narrowed,
    choices: &[Choice],
    group: &Group,
) -> Option<GroupPlan> {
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
    Some(GroupPlan::Weighted(number, items.collect()))
}
