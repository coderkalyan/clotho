// SPDX-License-Identifier: MIT

//! Everything about a call that can be worked out before anything is drawn: which
//! parts of the problem are separate, what is settled, the narrowed sets, the groups
//! and their plans.
//!
//! None of it takes the caller's random words.

use smallvec::SmallVec;

use crate::budget::{Budget, DRAW_LIMIT, SPLIT_LIMIT};
use crate::dist::{self, Cluster};
use crate::model::{ConstraintId, Expr, Model, Node};
use crate::narrow::{DisjointSets, Group, Narrowed};
use crate::plan::Plan;
use crate::plan::split::{Outcome, Split};
use crate::request::{Request, Value};
use crate::rules::Domain;
use crate::settle::{self, Unsettled, Within, settle_within};
use crate::steps::{Carried, Choices};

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
    pub(crate) fn new(model: &Model, request: Request) -> Layout {
        Layout {
            components: Connections::find(model, request).components(model),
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
    within: Vec<Expr>,
    /// The enabled constraints, in the order they were made.
    constraints: Vec<(ConstraintId, Expr)>,
    /// [`Model::declared`] of the random variables.
    declared: Vec<Expr>,
}

impl Component {
    /// The enabled constraints, in the order they were made.
    pub(crate) fn constraints(&self) -> &[(ConstraintId, Expr)] {
        &self.constraints
    }

    /// Whether `expr` is one of the component's.
    pub(crate) fn has(&self, expr: Expr) -> bool {
        let at = self
            .within
            .binary_search_by_key(&expr.index(), |e| e.index());
        at.is_ok()
    }

    /// The expressions of the constraints and variables, ascending, the operands of
    /// each among them.
    pub(crate) fn expressions(&self) -> &[Expr] {
        &self.within
    }

    /// Whether `choices` carries something for a constraint of the component.
    pub(crate) fn carries(&self, choices: &Choices) -> bool {
        !choices.carried.is_empty()
            && (self.constraints.iter()).any(|&(id, _)| choices.carried(id).is_some())
    }

    /// What `choices` carries for the distributions of the component, as
    /// expressions with their values: the random condition, weights and bounds, and
    /// that the expression matches the item. Nothing of a distribution whose condition
    /// is known to be 0. `None`: something that is state by now has another value.
    fn required(
        &self,
        model: &Model,
        choices: &Choices,
        states: &[Value],
    ) -> Option<Vec<(Expr, Domain)>> {
        let known = |expr: Expr| match states[expr.index()] {
            Value::Known(value) => Some(value),
            Value::Random | Value::Error(_) => None,
        };
        let mut wanted = Vec::new();
        for &(id, _) in &self.constraints {
            let (Some(carried), Some(dist)) = (choices.carried(id), model.dist(id)) else {
                continue;
            };
            if dist.applies(known) == Some(false) {
                continue;
            }
            match carried {
                Carried::Off => wanted.extend(dist.guard.map(|guard| (guard, 0))),
                Carried::Item {
                    item,
                    guard,
                    numbers,
                } => {
                    wanted.extend(dist.guard.zip(*guard));
                    let mut all = dist.numbers().enumerate();
                    for &(position, value) in numbers {
                        let found = all.find(|&(at, _)| at == position);
                        wanted.push((found.expect("a number of the distribution").1, value));
                    }
                    wanted.push((dist.matches[*item], 1));
                }
            }
        }
        let mut required = Vec::with_capacity(wanted.len());
        for (expr, value) in wanted {
            match known(expr) {
                Some(known) if known != value => return None,
                Some(_) => {}
                None => required.push((expr, Domain::only(model.width(expr), Some(value)))),
            }
        }
        Some(required)
    }

    fn within(&self) -> Within<'_> {
        Within {
            expressions: &self.within,
            constraints: &self.constraints,
            declared: &self.declared,
        }
    }

    /// The narrowing with a budget of the component's own, so that the result does not
    /// depend on the others, and the work that it took.
    fn narrowing(
        &self,
        model: &Model,
        states: &[Value],
        constraints: &[Expr],
    ) -> (Option<Narrowed>, u64) {
        let mut work = Budget::new(DRAW_LIMIT);
        let within = &self.within;
        let narrowed = Narrowed::within(model, states, constraints, within, &mut work);
        (narrowed, work.used())
    }

    /// The narrowed sets that preparing the component planned from, made once more:
    /// [`Ready`] keeps only the plans, as few calls need the sets. The component has
    /// to have been prepared as ready for this call. `states` is what settling works
    /// in, kept by the caller so that each component takes time in proportion to it.
    pub(crate) fn narrow_again(
        &self,
        model: &Model,
        request: Request,
        states: &mut Vec<Value>,
    ) -> Narrowed {
        states.resize(model.nodes().len(), Value::Random);
        let open = settle_within(model, request.values, &self.within(), states);
        let Ok(Some(open)) = open else {
            unreachable!("the component is ready");
        };
        let (narrowed, _) = self.narrowing(model, states, &open.constraints);
        narrowed.expect("the component is ready")
    }
}

/// What a component comes to before anything is drawn.
pub(crate) enum Prepared {
    /// Settling finds an error.
    Failed(Unsettled),
    /// A constraint is false whatever the random variables are, or narrowing finds
    /// that there is no solution.
    Unsatisfiable,
    Ready(Box<Ready>),
}

/// A narrowed component.
pub(crate) struct Ready {
    /// What narrowing took, which counts toward the component's limit.
    pub(crate) work: u64,
    /// The number and value of each random variable with one possible value.
    pub(crate) decided: Vec<(usize, u64)>,
    pub(crate) groups: Vec<GroupPlan>,
    /// For each group, its first variable and whether a try of it can miss.
    pub(crate) of_groups: SmallVec<[(Expr, bool); 8]>,
    /// The distributions of the component with their variables, which the values and
    /// groups leave out.
    pub(crate) clusters: Vec<Cluster>,
    /// The component narrowed with what the call carries for it, which the fallback
    /// starts from. `None` without anything carried.
    pub(crate) required: Option<Box<Narrowed>>,
}

/// How a group is drawn.
pub(crate) enum GroupPlan {
    Plain(Plan),
    /// A group whose plan hits too rarely.
    Split(Box<Split>),
}

/// Prepares a component for a call with these values, requiring what `choices`
/// carries for its distributions.
pub(crate) fn prepare(
    model: &Model,
    request: Request,
    component: &Component,
    choices: &Choices,
    scratch: &mut Scratch,
) -> Prepared {
    if scratch.states.len() < model.nodes().len() {
        scratch.states.resize(model.nodes().len(), Value::Random);
    }
    match settle_within(
        model,
        request.values,
        &component.within(),
        &mut scratch.states,
    ) {
        Err(failed) => Prepared::Failed(failed),
        Ok(None) => Prepared::Unsatisfiable,
        Ok(Some(open)) => Ready::narrow(model, request, component, open, choices, scratch),
    }
}

impl Ready {
    /// Narrows the component and makes the plans of its groups.
    fn narrow(
        model: &Model,
        request: Request,
        component: &Component,
        mut open: settle::Open,
        choices: &Choices,
        scratch: &mut Scratch,
    ) -> Prepared {
        let (narrowed, mut work) = component.narrowing(model, &scratch.states, &open.constraints);
        let Some(mut narrowed) = narrowed else {
            return Prepared::Unsatisfiable;
        };
        // What is carried for a distribution stands in place of choosing for it.
        let carries = component.carries(choices);
        let mut carried = Vec::new();
        if carries {
            let Some(required) = component.required(model, choices, &scratch.states) else {
                return Prepared::Unsatisfiable;
            };
            let required = required.iter().map(|(expr, only)| (*expr, only));
            let mut more = Budget::default();
            if narrowed.require_each(model, required, &mut more).is_none() {
                return Prepared::Unsatisfiable;
            }
            work += more.used();
            carried = open.dists.clone();
            carried.retain(|&id| matches!(choices.carried(id), Some(Carried::Item { .. })));
            open.dists.retain(|&id| choices.carried(id).is_none());
        }
        let variables: Vec<Expr> = component
            .within
            .iter()
            .copied()
            .filter(|&expr| {
                matches!(*model.node(expr), Node::Variable(number)
                    if request.values[number] == Value::Random)
            })
            .collect();
        let states = &scratch.states;
        let (clusters, rest) = dist::clusters(
            model,
            &component.constraints,
            &open.dists,
            &carried,
            &narrowed,
            states,
            variables,
        );
        let mut splitting = Budget::new(SPLIT_LIMIT);
        match Ready::of(model, &narrowed, &rest, &mut splitting, scratch) {
            Some(mut ready) => {
                ready.work = work;
                ready.clusters = clusters;
                ready.required = carries.then(|| Box::new(narrowed));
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
        let of_groups = groups
            .iter()
            .map(|group| (group.variables[0], !group.unsettled.is_empty()))
            .collect();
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
        // Planning and splitting can prove what narrowing does not.
        Some(Ready {
            work: 0,
            decided,
            groups: plans.collect::<Option<_>>()?,
            of_groups,
            clusters: Vec::new(),
            required: None,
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
