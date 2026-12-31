// SPDX-License-Identifier: MIT

//! Everything about a call that can be worked out before anything is drawn: which
//! parts of the problem are separate, what is settled, the narrowed sets, the groups
//! and their plans.
//!
//! None of it takes the caller's random words.

use std::borrow::Cow;

use smallvec::SmallVec;

use crate::budget::{Budget, DRAW_LIMIT, SPLIT_LIMIT};
use crate::dist::{self, Cluster};
use crate::evaluate::evaluate;
use crate::kept::Carried;
use crate::model::{ConstraintId, Distribution, Expr, Model, Node, SoftKind};
use crate::narrow::{DisjointSets, Group, Narrowed};
use crate::plan::Plan;
use crate::plan::split::{Outcome, Split};
use crate::request::{Request, Value};
use crate::rules::Domain;
use crate::settle::{self, Unsettled, Within, settle_within};
use crate::soft::SoftOutcome;
use crate::steps::Choices;

/// What preparing and drawing work in, kept to reuse the allocations.
#[derive(Clone, Debug, Default)]
pub(crate) struct Scratch {
    /// What the plans work in. A try reads only what it has written.
    pub(crate) buffer: Vec<Option<u64>>,
    /// What settling gives each expression.
    pub(crate) states: Vec<Value>,
    /// What the tries of splitting draw, at the variables' numbers.
    drawn: Vec<u64>,
    /// What the tries that choose soft constraints draw, and the last solution that
    /// they have found: one value per variable, set for each call that has any.
    pub(crate) tried: Vec<u64>,
    pub(crate) known: Vec<u64>,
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
    /// For each soft constraint in force with a guard, that the guard is defined.
    defined: Vec<Expr>,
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
        let defined: Vec<Expr> = (constraints.iter())
            .filter_map(|&(id, _)| match model.soft(id)?.kind {
                SoftKind::Prefer { written, .. } => written.map(|(_, defined)| defined),
                SoftKind::Disable { .. } => None,
            })
            .collect();

        let nodes = model.nodes().len();
        let mut reached = vec![false; nodes];
        for &(id, expr) in &constraints {
            reached[expr.index()] = true;
            for looked_at in model.dist(id).into_iter().flat_map(Distribution::looked_at) {
                reached[looked_at.index()] = true;
            }
        }
        for expr in declared
            .iter()
            .map(|&(_, expr)| expr)
            .chain(defined.iter().copied())
        {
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
            defined,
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
            defined,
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
        // Settling has the error of a guard on state.
        for expr in defined {
            if let Some(at) = component(expr) {
                own[at].declared.push(expr);
            }
        }
        let mut found = vec![usize::MAX; nodes];
        let mut make = |mut roots: Vec<Expr>, own: Own, number: usize| {
            let Own {
                constraints,
                declared,
            } = own;
            roots.extend(constraints.iter().map(|&(_, expr)| expr));
            roots.extend(&declared);
            let dists = constraints.iter().filter_map(|&(id, _)| model.dist(id));
            roots.extend(dists.flat_map(Distribution::looked_at));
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

/// Constraints that share no random variable with the others: all that are enabled,
/// or those that are [in force](Component::without_soft).
#[derive(Clone)]
pub(crate) struct Component {
    /// The expressions of the constraints and variables, ascending, the operands of
    /// each among them.
    within: Vec<Expr>,
    /// The constraints.
    constraints: Vec<(ConstraintId, Expr)>,
    /// What is required beside the constraints: [`Model::declared`] of the random
    /// variables, and that the guards of soft constraints are defined.
    declared: Vec<Expr>,
}

impl Component {
    /// The constraints, those in force from the strongest soft one down after the
    /// hard ones.
    pub(crate) fn constraints(&self) -> &[(ConstraintId, Expr)] {
        &self.constraints
    }

    /// The component with its hard constraints and, of the soft ones, only `kept`.
    pub(crate) fn without_soft(&self, model: &Model, kept: &[(ConstraintId, Expr)]) -> Component {
        let hard = self
            .constraints
            .iter()
            .filter(|&&(id, _)| !prefers(model, id));
        Component {
            within: self.within.clone(),
            constraints: hard.chain(kept).copied().collect(),
            declared: self.declared.clone(),
        }
    }

    /// The component without any soft constraint.
    pub(crate) fn hard(&self, model: &Model) -> Cow<'_, Component> {
        match self.constraints.iter().any(|&(id, _)| prefers(model, id)) {
            true => Cow::Owned(self.without_soft(model, &[])),
            false => Cow::Borrowed(self),
        }
    }

    /// The random variables of the component, ascending.
    pub(crate) fn variables<'a>(
        &'a self,
        model: &'a Model,
        request: Request<'a>,
    ) -> impl Iterator<Item = Expr> + 'a {
        self.within.iter().copied().filter(move |&expr| {
            matches!(*model.node(expr), Node::Variable(number)
                if request.values[number] == Value::Random)
        })
    }

    /// The expressions of the constraints and variables, ascending, the operands of
    /// each among them.
    pub(crate) fn expressions(&self) -> &[Expr] {
        &self.within
    }

    /// Whether each expression of the component is 1 with the values of `solution`
    /// and the state values that settling has left in `scratch`.
    pub(crate) fn holding<'a>(
        &self,
        model: &Model,
        request: Request,
        scratch: &'a mut Scratch,
        solution: &[u64],
    ) -> impl Fn(Expr) -> bool + use<'a> {
        let (states, buffer) = (&scratch.states, &mut scratch.buffer);
        if buffer.len() < model.nodes().len() {
            buffer.resize(model.nodes().len(), None);
        }
        for &expr in &self.within {
            buffer[expr.index()] = match (states[expr.index()], model.node(expr)) {
                (_, Node::Variable(number)) => match request.values[*number] {
                    Value::Error(_) => None,
                    _ => Some(solution[*number]),
                },
                (Value::Known(value), _) => Some(value),
                (Value::Error(_), _) => None,
                (Value::Random, node) => {
                    let operand = |operand: Expr| (model.width(operand), buffer[operand.index()]);
                    evaluate(node, model.width(expr), solution, operand)
                }
            };
        }
        let values = &scratch.buffer;
        move |expr: Expr| values[expr.index()] == Some(1)
    }

    /// Panics unless `solution` satisfies what has to hold in the component: every
    /// hard constraint, what is declared, and each soft constraint that `outcomes`
    /// reports as kept. So a mistake in drawing can give wrong odds but no illegal
    /// value.
    pub(crate) fn verify(
        &self,
        model: &Model,
        request: Request,
        outcomes: &[(ConstraintId, SoftOutcome)],
        scratch: &mut Scratch,
        solution: &[u64],
    ) {
        let holds = self.holding(model, request, scratch, solution);
        for &(id, expr) in &self.constraints {
            assert!(
                prefers(model, id) || holds(expr),
                "a drawn value breaks constraint {}",
                id.index()
            );
        }
        for &expr in &self.declared {
            assert!(holds(expr), "a drawn value is not one that is declared");
        }
        for &(id, outcome) in outcomes {
            if outcome == SoftOutcome::Kept {
                let at = self
                    .constraints
                    .binary_search_by_key(&id.index(), |(each, _)| each.index());
                let expr = self.constraints[at.expect("a constraint of the component")].1;
                assert!(
                    holds(expr),
                    "a drawn value breaks soft constraint {}",
                    id.index()
                );
            }
        }
    }

    /// The numbers of the variables of the component, ascending.
    pub(crate) fn numbers<'a>(&'a self, model: &'a Model) -> impl Iterator<Item = usize> + 'a {
        (self.within.iter()).filter_map(|&expr| match model.node(expr) {
            Node::Variable(number) => Some(*number),
            _ => None,
        })
    }

    /// What `choices` carries for the component, as expressions with their values:
    /// the values of variables, and for each distribution the random condition,
    /// weights and bounds, and that the expression matches the item. Nothing of a
    /// distribution whose condition is known to be 0. `None`: something that is state
    /// by now has another value.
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
        for (number, value) in choices.carried.values_in(model, self) {
            wanted.push((model.variables()[number], value));
        }
        for &(id, _) in &self.constraints {
            let (Some(carried), Some(dist)) = (choices.carried.dist(id), model.dist(id)) else {
                continue;
            };
            if dist.applies(known) == Some(false) {
                continue;
            }
            match carried {
                Carried::Off => wanted.extend(dist.condition().map(|condition| (condition, 0))),
                Carried::Item {
                    item,
                    guard,
                    numbers,
                } => {
                    wanted.extend(dist.condition().zip(*guard));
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
        }
    }

    /// The narrowing with a budget of the component's own, so that the result does not
    /// depend on the others, and the work that it took. The `others` get their domains
    /// and are not required.
    fn narrowing(
        &self,
        model: &Model,
        states: &[Value],
        others: &[(ConstraintId, Expr)],
    ) -> (Option<Narrowed>, u64) {
        let mut work = Budget::new(DRAW_LIMIT);
        let random = self.constraints.iter().map(|&(_, expr)| expr);
        let mut required = Vec::with_capacity(self.constraints.len() + self.declared.len());
        required.extend(random.filter(|expr| states[expr.index()] == Value::Random));
        required.extend_from_slice(&self.declared);
        // What choosing an item looks at is kept, where the distribution may apply. A
        // test that is an error is one of a soft distribution that is discarded.
        let known = |expr: Expr| match states[expr.index()] {
            Value::Known(value) => Some(value),
            Value::Random | Value::Error(_) => None,
        };
        let dists = (self.constraints.iter()).filter_map(|&(id, _)| model.dist(id));
        let looked_at = dists
            .filter(|dist| dist.applies(known) != Some(false))
            .flat_map(Distribution::looked_at)
            .filter(|expr| !matches!(states[expr.index()], Value::Error(_)));
        let others = others.iter().map(|&(_, expr)| expr);
        let others: Vec<Expr> = others.chain(looked_at).collect();
        let within = &self.within;
        let narrowed = Narrowed::within(model, states, &required, &others, within, &mut work);
        (narrowed, work.used())
    }

    /// The soft constraints of `softs` that the component's hard constraints already
    /// show to hold in no solution, by narrowing alone, and the work of finding them.
    /// `None`: the hard ones have no solution.
    pub(crate) fn refuted(
        &self,
        model: &Model,
        states: &[Value],
        softs: &[(ConstraintId, Expr)],
    ) -> (Option<Vec<ConstraintId>>, u64) {
        let (narrowed, work) = self.hard(model).narrowing(model, states, softs);
        let found = narrowed.map(|narrowed| {
            let never = |&&(_, expr): &&(ConstraintId, Expr)| {
                states[expr.index()] == Value::Random && !narrowed.domain(expr).contains(Some(1))
            };
            softs.iter().filter(never).map(|&(id, _)| id).collect()
        });
        (found, work)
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
        let Ok(Some(_)) = open else {
            unreachable!("the component is ready");
        };
        let (narrowed, _) = self.narrowing(model, states, &[]);
        narrowed.expect("the component is ready")
    }
}

/// Whether the constraint is a soft one that a call can discard.
fn prefers(model: &Model, constraint: ConstraintId) -> bool {
    let soft = model.soft(constraint);
    soft.is_some_and(|soft| matches!(soft.kind, SoftKind::Prefer { .. }))
}

/// What a component comes to before anything is drawn.
pub(crate) enum Prepared {
    /// Settling finds an error.
    Failed(Unsettled),
    /// A constraint is false whatever the random variables are, or narrowing finds
    /// that there is no solution.
    Unsatisfiable,
    Ready(Box<Ready>),
    /// A component with soft constraints, which drawing chooses among.
    Soft(Box<settle::Open>),
}

/// A narrowed component.
pub(crate) struct Ready {
    /// What narrowing took, which counts toward the component's limit.
    pub(crate) work: u64,
    /// What splitting took while the component was narrowed, which has a limit of
    /// its own.
    pub(crate) split: u64,
    /// The number and value of each random variable with one possible value.
    pub(crate) decided: Vec<(usize, u64)>,
    pub(crate) groups: Vec<GroupPlan>,
    /// For each group, its first variable and whether a try of it can miss.
    pub(crate) of_groups: SmallVec<[(Expr, bool); 8]>,
    /// The distributions of the component with their variables, which the values and
    /// groups leave out.
    pub(crate) clusters: Vec<Cluster>,
    /// The component narrowed, which the fallback starts from where the hard
    /// constraints alone do not give it again: with soft constraints, or with
    /// something carried.
    pub(crate) narrowed: Option<Box<Narrowed>>,
    /// The component with the constraints in force, where some of its soft ones are
    /// not.
    pub(crate) component: Option<Box<Component>>,
    /// What has become of the soft constraints that settling is done with.
    pub(crate) outcomes: Vec<(ConstraintId, SoftOutcome)>,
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
    heights: &[u32],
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
        Ok(Some(open)) if !open.softs.is_empty() => Prepared::Soft(Box::new(open)),
        Ok(Some(open)) => {
            let hard = component.hard(model);
            let found = Ready::narrow(
                model,
                request,
                &hard,
                &open.dists,
                heights,
                choices,
                scratch,
                false,
                SPLIT_LIMIT,
            );
            found.map_or(Prepared::Unsatisfiable, |mut ready| {
                ready.outcomes = open.outcomes;
                if let Cow::Owned(hard) = hard {
                    ready.component = Some(Box::new(hard));
                }
                Prepared::Ready(ready)
            })
        }
    }
}

impl Ready {
    /// Narrows the component to satisfy its constraints and makes the plans of its
    /// groups, `dists` being those that weigh. What `choices` carries is
    /// required too. The narrowed sets are kept if `keep`, or if something is carried.
    /// `None`: there is no solution.
    #[allow(clippy::too_many_arguments)]
    pub(crate) fn narrow(
        model: &Model,
        request: Request,
        component: &Component,
        dists: &[ConstraintId],
        heights: &[u32],
        choices: &Choices,
        scratch: &mut Scratch,
        keep: bool,
        split: u64,
    ) -> Option<Box<Ready>> {
        // What is carried for a distribution stands in place of choosing for it.
        let carries = choices.carried.any_in(model, component);
        let mut carried = Vec::new();
        let required = match carries {
            true => component.required(model, choices, &scratch.states)?,
            false => Vec::new(),
        };
        let (narrowed, mut work) = component.narrowing(model, &scratch.states, &[]);
        let mut narrowed = narrowed?;
        let mut dists = Cow::Borrowed(dists);
        if carries {
            let required = required.iter().map(|(expr, only)| (*expr, only));
            let mut more = Budget::default();
            narrowed.require_each(model, required, &mut more)?;
            work += more.used();
            carried = dists.to_vec();
            carried.retain(|&id| matches!(choices.carried.dist(id), Some(Carried::Item { .. })));
            dists
                .to_mut()
                .retain(|&id| choices.carried.dist(id).is_none());
        }
        let variables: Vec<Expr> = component.variables(model, request).collect();
        let states = &scratch.states;
        let (clusters, rest) = dist::clusters(
            model,
            &component.constraints,
            &dists,
            &carried,
            &narrowed,
            states,
            heights,
            variables,
        );
        let mut splitting = Budget::new(split);
        let mut ready = Box::new(Ready::of(model, &narrowed, &rest, &mut splitting, scratch)?);
        ready.work = work;
        ready.split = splitting.used();
        ready.clusters = clusters;
        ready.narrowed = (keep || carries).then(|| Box::new(narrowed));
        Some(ready)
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
            split: 0,
            decided,
            groups: plans.collect::<Option<_>>()?,
            of_groups,
            clusters: Vec::new(),
            narrowed: None,
            component: None,
            outcomes: Vec::new(),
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
