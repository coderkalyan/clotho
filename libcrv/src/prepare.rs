// SPDX-License-Identifier: MIT

//! Everything about a call that can be worked out before anything is drawn: which
//! parts of the problem are separate, what is settled, the narrowed sets, the groups
//! and their plans.
//!
//! None of it takes the caller's random words, so that it is the same however often it
//! is done, and can be kept (see [`cache`](crate::cache)).

use crate::budget::{Budget, DRAW_LIMIT, GUIDED_FIRST_LIMIT, PROBE_LIMIT, SPLIT_LIMIT};
use crate::guided;
use crate::model::{BlockId, ConstraintId, Expr, Model, Node};
use crate::narrow::{DisjointSets, Group, Narrowed};
use crate::plan::Plan;
use crate::plan::split::{Outcome, Split, groups_of_box};
use crate::random::{SplitMix64, Uniform};
use crate::request::{Request, Value};
use crate::settle::{self, Unsettled, Within, settle_within};
use crate::solver::Approximation;
use crate::steps::{self, Drawing, Drawn, is_ordered};

/// The seed of the stream of the exact tries of preparing.
const PROBE_SEED: u64 = 0x2b99_2ddf_a232_49d6;

/// What preparing and drawing work in, kept to reuse the allocations.
#[derive(Clone, Debug, Default)]
pub(crate) struct Scratch {
    /// What the plans work in. A try reads only what it has written.
    pub(crate) buffer: Vec<Option<u64>>,
    /// What settling gives each expression.
    states: Vec<Value>,
    /// What the tries of splitting draw, at the variables' numbers.
    drawn: Vec<u64>,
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

        Connections {
            constraints,
            declared,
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
            reached,
            random,
            mut sets,
        } = self;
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
            let into = component(expr).map_or(&mut fixed, |at| &mut own[at]);
            into.constraints.push((id, expr));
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
            } = own;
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
        components
    }
}

/// What the roots of one component are, apart from its variables.
#[derive(Clone, Default)]
struct Own {
    constraints: Vec<(ConstraintId, Expr)>,
    declared: Vec<Expr>,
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
    /// What narrowing took, which counts toward the component's limit.
    pub(crate) work: u64,
    /// The number and value of each random variable with one possible value.
    pub(crate) decided: Vec<(usize, u64)>,
    pub(crate) groups: Vec<GroupPlan>,
    /// Which drawing in steps narrows further.
    pub(crate) narrowed: Narrowed,
}

/// What the first step of a group that is solved in steps takes, worked out ahead.
/// It holds for the narrowed component itself, before anything is chosen, so it is
/// passed only along the draw of that state.
#[derive(Clone, Debug, Default)]
pub(crate) enum FirstStep {
    #[default]
    None,
    /// The step's plan, and the split if the plan hits too rarely.
    Plan(Box<Plan>, Option<Box<Split>>),
}

impl FirstStep {
    /// Fills in the first step of each group that is solved in steps.
    fn prepare(
        model: &Model,
        request: Request,
        heights: &[usize],
        narrowed: &Narrowed,
        groups: &mut [GroupPlan],
        (buffer, drawn): (&mut [Option<u64>], &mut [u64]),
        splitting: &mut Budget,
    ) {
        // A component of many has its values copied only if it has a use for them.
        if !(groups.iter()).any(|plan| matches!(plan, GroupPlan::Stepped(..))) {
            return;
        }
        let mut solution = known_values(request);
        let drawing = Drawing {
            model,
            heights,
            inexact: Approximation::default(),
            choose: (),
            work: Budget::new(DRAW_LIMIT),
            buffer,
            solution: &mut solution,
        };
        for plan in groups {
            let GroupPlan::Stepped(group, first) = plan else {
                continue;
            };
            let (checks, rest) = drawing.split_step(narrowed, group);
            if let Some(plan) = Plan::new(model, narrowed, &checks) {
                // A step with no later one is drawn as a group of one step.
                let split = (!rest.is_empty())
                    .then(|| {
                        let buffers = (&mut *drawing.buffer, &mut *drawn);
                        steps::split_first(model, narrowed, &checks, &plan, splitting, buffers)
                    })
                    .flatten();
                *first = FirstStep::Plan(Box::new(plan), split.map(Box::new));
            }
        }
    }
}

/// The known values of the call at their variables' numbers, and 0 for the others.
fn known_values(request: Request) -> Vec<u64> {
    let values = request.values.iter();
    values
        .map(|&value| match value {
            Value::Known(value) => value,
            Value::Random | Value::Error => 0,
        })
        .collect()
}

/// How a group is drawn.
#[derive(Clone, Debug)]
pub(crate) enum GroupPlan {
    /// A group drawn in one step, with its plan.
    Plain(Plan, Group),
    /// A group drawn in one step whose plan hits too rarely, split.
    Split(Box<Split>, Group),
    /// A group that orderings solve in steps.
    Stepped(Group, FirstStep),
    /// A group drawn in one step for which the exact tries of preparing did not
    /// succeed, so that calls make none, and whether guided descents end for it.
    Approximate(Group, bool),
}

/// Prepares a component for a call with these values.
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
    };
    match settle_within(model, request.values, &within, &mut scratch.states) {
        Err(failed) => Prepared::Failed(failed),
        Ok(None) => Prepared::Unsatisfiable,
        Ok(Some(open)) => Ready::narrow(model, request, heights, component, open, scratch),
    }
}

impl Prepared {
    /// As [`KEEP_LIMIT`](crate::cache::KEEP_LIMIT) counts it: the expressions of the component,
    /// and for what is made from them the work that took.
    pub(crate) fn size(&self) -> usize {
        let Prepared::Ready(open) = self else {
            return 2;
        };
        2 + open.narrowed.len() + (open.work / 8) as usize
    }
}

impl Ready {
    /// Narrows the component, which has a budget of [`Budget`] of its own, so that the
    /// result does not depend on the others.
    fn narrow(
        model: &Model,
        request: Request,
        heights: &[usize],
        component: &Component,
        open: settle::Open,
        scratch: &mut Scratch,
    ) -> Prepared {
        let states = &scratch.states[..];
        let within = &component.within;
        let constraints = &open.constraints;
        let mut work = Budget::new(DRAW_LIMIT);
        let Some(narrowed) = Narrowed::within(model, states, constraints, within, &mut work) else {
            return Prepared::Unsatisfiable;
        };
        let decided = within
            .iter()
            .filter_map(|&expr| match *model.node(expr) {
                Node::Variable(number) if request.values[number] == Value::Random => {
                    let value = narrowed.decided(expr)??;
                    Some((number, value))
                }
                _ => None,
            })
            .collect();
        let groups = narrowed.groups(model);
        // The groups share the work of splitting, in their order.
        let mut splitting = Budget::new(SPLIT_LIMIT);
        if scratch.buffer.len() < model.nodes().len() {
            scratch.buffer.resize(model.nodes().len(), None);
        }
        if scratch.drawn.len() < model.variables().len() {
            scratch.drawn.resize(model.variables().len(), 0);
        }
        let groups: Option<Vec<GroupPlan>> = (groups.into_iter())
            .map(|group| {
                if is_ordered(model, heights, &group) {
                    return Some(GroupPlan::Stepped(group, FirstStep::None));
                }
                let buffers = (&mut scratch.buffer[..], &mut scratch.drawn[..]);
                plain(model, &narrowed, group, &mut splitting, buffers)
            })
            .collect();
        // Planning can prove what narrowing does not.
        let Some(mut groups) = groups else {
            return Prepared::Unsatisfiable;
        };
        let buffers = (&mut scratch.buffer[..], &mut scratch.drawn[..]);
        FirstStep::prepare(
            model,
            request,
            heights,
            &narrowed,
            &mut groups,
            buffers,
            &mut splitting,
        );
        probe(
            model,
            request,
            heights,
            &narrowed,
            &mut groups,
            &mut scratch.buffer,
        );
        Prepared::Ready(Box::new(Ready {
            work: work.used() + splitting.used(),
            decided,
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
    model: &Model,
    request: Request,
    heights: &[usize],
    narrowed: &Narrowed,
    groups: &mut [GroupPlan],
    buffer: &mut [Option<u64>],
) {
    // A component of many has its values copied only if it has a use for them.
    if !(groups.iter()).any(|plan| matches!(plan, GroupPlan::Split(..))) {
        return;
    }
    let mut solution = known_values(request);
    let mut stream = SplitMix64(PROBE_SEED);
    for plan in groups {
        let GroupPlan::Split(_, group) = plan else {
            continue;
        };
        let group = group.clone();
        let mut drawing = Drawing {
            model,
            heights,
            inexact: Approximation::default(),
            choose: Uniform::new(&mut stream),
            work: Budget::probe(PROBE_LIMIT),
            buffer,
            solution: &mut solution,
        };
        if drawing.planned_group(narrowed, plan) != Drawn::OutOfWork {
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
