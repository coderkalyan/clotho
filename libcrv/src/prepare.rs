// SPDX-License-Identifier: MIT

//! Everything about a call that can be worked out before anything is drawn: which
//! parts of the problem are separate, what is settled, the narrowed sets, the groups
//! and their plans.
//!
//! None of it takes the caller's random words.

use crate::budget::{Budget, DRAW_LIMIT, SPLIT_LIMIT};
use crate::dist::{self, Pending};
use crate::model::{ConstraintId, Distribution, Expr, Model, Node};
use crate::narrow::{DisjointSets, Group, Narrowed};
use crate::plan::Plan;
use crate::plan::split::{Outcome, Split};
use crate::request::{Request, Value};
use crate::settle::{self, Unsettled, Within, settle_within};
use crate::soft;

/// What preparing and drawing work in, kept to reuse the allocations.
#[derive(Clone, Debug, Default)]
pub(crate) struct Scratch {
    /// What the plans work in. A try reads only what it has written.
    pub(crate) buffer: Vec<Option<u64>>,
    /// What settling gives each expression.
    pub(crate) states: Vec<Value>,
    /// What the tries of splitting draw, at the variables' numbers.
    drawn: Vec<u64>,
}

/// What depends on the flags and on which values of a call are random.
pub(crate) struct Layout {
    /// The constraints without a random variable first, if there are any, then those
    /// of each set of random variables that constraints connect, in the order of its
    /// first variable, then the random variables without constraints.
    pub(crate) components: Vec<Component>,
}

impl Layout {
    /// Without the constraints that `left_out` marks, if it has any marks.
    pub(crate) fn new(model: &Model, request: Request, left_out: &[bool]) -> Layout {
        Layout {
            components: Connections::find(model, request, left_out).components(model),
        }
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
    fn find(model: &Model, request: Request, left_out: &[bool]) -> Connections {
        let constraints: Vec<(ConstraintId, Expr)> = model
            .constraints()
            .filter(|&(id, _)| {
                request.enabled[model.block(id).index()] && left_out.get(id.index()) != Some(&true)
            })
            .collect();
        let declared: Vec<(usize, Expr)> = (model.declared().iter())
            .filter(|&&(number, _)| request.values[number] == Value::Random)
            .copied()
            .collect();

        let nodes = model.nodes().len();
        let mut reached = vec![false; nodes];
        for &(id, expr) in &constraints {
            reached[expr.index()] = true;
            if let Some(dist) = model.dist(id) {
                dist.parts().for_each(|part| reached[part.index()] = true);
            }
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

        // A distribution connects all that it reads, whether or not its constraint
        // reads them.
        for &(id, expr) in &constraints {
            let Some(dist) = model.dist(id) else {
                continue;
            };
            let parts = std::iter::once(expr).chain(dist.parts());
            let mut parts = parts.filter(|part| random[part.index()]);
            if let Some(first) = parts.next() {
                parts.for_each(|part| sets.join(first.index(), part.index()));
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
    fn components(self, model: &Model) -> Vec<Component> {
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
            // A distribution can be all that reads a random variable.
            let at = component(expr).or_else(|| model.dist(id)?.parts().find_map(&mut component));
            let into = at.map_or(&mut fixed, |at| &mut own[at]);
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
            let dists = constraints.iter().filter_map(|&(id, _)| model.dist(id));
            dists.for_each(|dist| roots.extend(dist.parts()));
            roots.extend(&declared);
            let mut within = Vec::new();
            while let Some(expr) = roots.pop() {
                if std::mem::replace(&mut found[expr.index()], number) != number {
                    within.push(expr);
                    roots.extend(model.node(expr).operands());
                }
            }
            within.sort_unstable_by_key(|expr| expr.index());
            Component {
                within,
                constraints,
                declared,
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
pub(crate) struct Component {
    /// The expressions of the constraints and variables, ascending, the operands of
    /// each among them.
    pub(crate) within: Vec<Expr>,
    /// The enabled constraints, in the order they were made.
    constraints: Vec<(ConstraintId, Expr)>,
    /// [`Model::declared`] of the random variables.
    declared: Vec<Expr>,
}

/// What a component comes to before anything is drawn.
pub(crate) enum Prepared {
    /// Settling finds an error.
    Failed(Unsettled),
    /// A constraint is false whatever the random variables are, or narrowing finds
    /// that there is no solution.
    Unsatisfiable,
    /// Choosing the soft constraints to keep ran out of work.
    OutOfWork,
    Ready(Box<Ready>),
}

/// A narrowed component.
pub(crate) struct Ready {
    /// What narrowing took, which counts toward the component's limit.
    pub(crate) work: u64,
    /// The number and value of each random variable with one possible value.
    pub(crate) decided: Vec<(usize, u64)>,
    pub(crate) groups: Vec<GroupPlan>,
    /// The distributions of the component, each on variables of its own, which the
    /// values and groups leave out.
    pub(crate) dists: Vec<Pending>,
    /// The soft constraints of the component that the call leaves out.
    pub(crate) left_out: Vec<ConstraintId>,
}

/// How a group is drawn.
pub(crate) enum GroupPlan {
    Plain(Plan),
    /// A group whose plan hits too rarely.
    Split(Box<Split>),
}

/// Prepares a component for a call with these values.
pub(crate) fn prepare(
    model: &Model,
    request: Request,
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
        Ok(Some(open)) if open.soft.is_empty() => {
            Ready::narrow(model, request, component, open, scratch)
        }
        Ok(Some(open)) => soft::prepare(model, request, component, open, scratch),
    }
}

impl Ready {
    /// Narrows the component, which has a budget of [`Budget`] of its own, so that the
    /// result does not depend on the others.
    pub(crate) fn narrow(
        model: &Model,
        request: Request,
        component: &Component,
        open: settle::Open,
        scratch: &mut Scratch,
    ) -> Prepared {
        let states = &scratch.states[..];
        let within = &component.within;
        let constraints = &open.constraints;
        let mut work = Budget::new(DRAW_LIMIT);
        let dists: Vec<(ConstraintId, &Distribution)> = (open.dists.iter())
            .map(|&id| (id, model.dist(id).expect("a distribution")))
            .collect();
        // A value is chosen by narrowing further, which takes domains for what says
        // that an item matches.
        let others: Vec<Expr> = dists.iter().flat_map(|(_, dist)| dist.parts()).collect();
        let narrowing = Narrowed::within(model, states, constraints, &others, within, &mut work);
        let Some(narrowed) = narrowing else {
            return Prepared::Unsatisfiable;
        };
        let variables: Vec<Expr> = within
            .iter()
            .copied()
            .filter(|&expr| {
                matches!(*model.node(expr), Node::Variable(number)
                    if request.values[number] == Value::Random)
            })
            .collect();
        let (clusters, rest) = dist::separate(model, &dists, &narrowed, states, variables);
        // The constraints in force that are not distributions; a soft one that is left
        // out links nothing.
        let hard: Vec<Expr> = (component.constraints.iter())
            .filter(|&&(id, expr)| {
                model.dist(id).is_none() && (!model.is_soft(id) || constraints.contains(&expr))
            })
            .map(|&(_, expr)| expr)
            .collect();
        let staged: Vec<_> = (clusters.into_iter())
            .map(|(ids, own)| {
                // Distributions that read each other have no order to draw them
                // in, only a table.
                let stages = dist::stages(model, &ids, &hard, states).unwrap_or_default();
                let independent = dist::independent(model, &ids, &hard, states);
                (ids, own, stages, independent)
            })
            .collect();
        let dists = staged.into_iter().map(|(ids, own, stages, independent)| {
            let pending = Pending::new(model, (&ids, stages), narrowed.clone(), own, scratch);
            pending.map(|pending| Pending {
                independent,
                ..pending
            })
        });
        let Some(dists) = dists.collect::<Option<Vec<Pending>>>() else {
            return Prepared::Unsatisfiable;
        };
        let mut splitting = Budget::new(SPLIT_LIMIT);
        let ready = Ready::of(model, &narrowed, &rest, &mut splitting, scratch);
        match ready {
            Some(mut ready) => {
                ready.work = work.used();
                ready.dists = dists;
                ready.left_out = open.left_out;
                Prepared::Ready(Box::new(ready))
            }
            None => Prepared::Unsatisfiable,
        }
    }

    /// The values and plans of what is left to draw of `variables` in `narrowed`, as
    /// [`Narrowed::remaining`] has it, splitting on `splitting`. `None`: there is no
    /// solution, which planning and splitting can prove where narrowing does not.
    pub(crate) fn of(
        model: &Model,
        narrowed: &Narrowed,
        variables: &[Expr],
        splitting: &mut Budget,
        scratch: &mut Scratch,
    ) -> Option<Ready> {
        let (decided, groups) = narrowed.remaining(model, variables);
        // Each group that may be split has an equal share of the work of splitting that
        // is left when its turn comes. Among many groups, a share can be too small to
        // split one as far as its draws need.
        let mut waiting = groups.iter().filter(|g| !g.unsettled.is_empty()).count() as u64;
        if scratch.buffer.len() < model.nodes().len() {
            scratch.buffer.resize(model.nodes().len(), None);
        }
        if scratch.drawn.len() < model.variables().len() {
            scratch.drawn.resize(model.variables().len(), 0);
        }
        let plans = groups.into_iter().map(|group| {
            let buffers = (&mut scratch.buffer[..], &mut scratch.drawn[..]);
            let shares = waiting.max(1);
            waiting -= u64::from(!group.unsettled.is_empty());
            splitting.share(shares, |work| {
                plan_group(model, narrowed, group, work, buffers)
            })
        });
        Some(Ready {
            work: 0,
            decided,
            groups: plans.collect::<Option<_>>()?,
            dists: Vec::new(),
            left_out: Vec::new(),
        })
    }
}

/// The plan of a group, split if it hits too rarely; `None` if the group has no
/// solution.
fn plan_group(
    model: &Model,
    narrowed: &Narrowed,
    group: Group,
    splitting: &mut Budget,
    buffers: (&mut [Option<u64>], &mut [u64]),
) -> Option<GroupPlan> {
    let plan = Plan::new(model, narrowed, &group)?;
    // Without a check no try misses, so there is nothing to split.
    if group.unsettled.is_empty() {
        return Some(GroupPlan::Plain(plan));
    }
    match Split::of(model, narrowed, &group, &plan, splitting, buffers) {
        Outcome::Keep => Some(GroupPlan::Plain(plan)),
        Outcome::Split(split) => Some(GroupPlan::Split(Box::new(split))),
        Outcome::NoSolution => None,
    }
}
