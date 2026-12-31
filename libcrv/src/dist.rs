// SPDX-License-Identifier: MIT

//! Weighted distributions, `dist` (18.5.3): which of them a call chooses together, in
//! which order, and what each weighs. [Drawing](crate::steps) does the choosing.
//!
//! An item is chosen with a probability proportional to its weight, among the items
//! that some solution matches, then a solution that matches it, all equally likely
//! (18.5.9). So an item keeps its whole weight however few solutions it has, and a
//! value that two items match has the shares of both.
//!
//! The distributions that share random variables, directly or through constraints,
//! are a [`Cluster`], chosen in stages. Variables that an ordering solves one before
//! another are one too, with or without a distribution, and a distribution is chosen
//! in the step of the last variable of its expression.
//!
//! Within a step, first come those whose condition, weights and
//! bounds are state. A distribution that reads a random variable in one of them
//! weighs with the value that the variable has in a solution drawn with the items
//! chosen before it and the other distributions as plain membership, so that it puts
//! no order on what it only reads. Those of one stage have their items chosen
//! independently, in proportion to the product of their weights, among the
//! combinations that have a solution. That is what 18.5.3 asks only where they do
//! not constrain each other.

use std::cmp::Reverse;
use std::collections::{BTreeSet, HashMap, HashSet};

use crate::budget::Budget;
use crate::model::{
    BinaryOperator, ConstraintId, DistItem, Distribution, Expr, Model, Node, UnaryOperator,
};
use crate::narrow::{DisjointSets, Narrowed};
use crate::plan::number;
use crate::plan::weight::Weight;
use crate::prepare::Component;
use crate::request::Value;
use crate::rules::Domain;
use crate::set::Set;
use crate::width::Width;

/// The distributions of a component that share random variables, and those
/// variables.
pub(crate) struct Cluster {
    /// The random variables, ascending.
    pub(crate) variables: Vec<Expr>,
    /// The variables by the step in which they are solved, the first step first.
    /// Empty if no ordering separates them: they are then all of one step.
    pub(crate) steps: Vec<Vec<Expr>>,
    /// Those of an earlier step first.
    pub(crate) stages: Vec<Stage>,
    /// The distributions with several items that constraints connect with one of
    /// another stage, so that the items of the earlier stage are not chosen by the
    /// product of the weights.
    pub(crate) crossed: Vec<ConstraintId>,
    /// The component's narrowing, cut to the variables, the checks of their groups
    /// and the parts of the distributions, so that choosing items costs in proportion
    /// to these.
    pub(crate) narrowed: Narrowed,
}

impl Cluster {
    /// The cluster as a call without orderings has it, except for
    /// [`crossed`](Self::crossed), which stays.
    pub(crate) fn unordered(&self, model: &Model, states: &[Value]) -> Cluster {
        let dists = self.stages.iter().flat_map(|stage| &stage.dists);
        let mut dists: Vec<ConstraintId> = dists.copied().collect();
        dists.sort_unstable_by_key(|id| id.index());
        Cluster {
            variables: self.variables.clone(),
            steps: Vec::new(),
            stages: stages(model, &dists, states, &self.variables),
            crossed: self.crossed.clone(),
            narrowed: self.narrowed.clone(),
        }
    }
}

/// The distributions whose items are chosen at the same time.
pub(crate) struct Stage {
    pub(crate) dists: Vec<ConstraintId>,
    /// The random expressions that their conditions, weights and bounds are computed
    /// from, themselves included, ascending. Empty if these are state.
    pub(crate) cone: Vec<Expr>,
    /// Whether they read each other, so that none of them can come first.
    pub(crate) circular: bool,
    /// The step of the cluster in which they are chosen.
    pub(crate) step: usize,
}

/// Whether `expr`, one that a distribution reads, depends on random variables. A
/// constant weight is in no constraint, so that settling has not come to it.
pub(crate) fn random(model: &Model, states: &[Value], expr: Expr) -> bool {
    !matches!(model.node(expr), Node::Constant(_)) && states[expr.index()] == Value::Random
}

/// Whether a match that reads no random variable holds; `None` for one that does,
/// which narrowing decides.
pub(crate) fn settled(model: &Model, states: &[Value], matches: Expr) -> Option<bool> {
    match (model.node(matches), states[matches.index()]) {
        (&Node::Constant(value), _) | (_, Value::Known(value)) => Some(value == 1),
        (_, Value::Random) => None,
        (_, Value::Error(_)) => Some(false),
    }
}

/// The random expressions that `roots` are computed from, those of them that are
/// random included, ascending. The arm of `?:` that a known condition does not select
/// is not read (11.4.11).
pub(crate) fn random_below(
    model: &Model,
    roots: impl Iterator<Item = Expr>,
    states: &[Value],
) -> Vec<Expr> {
    let random = |expr: &Expr| random(model, states, *expr);
    let known = |expr: Expr| match states[expr.index()] {
        Value::Known(value) => Some(value),
        Value::Random | Value::Error(_) => None,
    };
    let mut pending: Vec<Expr> = roots.filter(random).collect();
    let mut below = BTreeSet::new();
    while let Some(expr) = pending.pop() {
        if below.insert(expr.index()) {
            let operands = model.node(expr).relevant_operands(known);
            pending.extend(operands.filter(random));
        }
    }
    below.into_iter().map(|at| model.expression(at)).collect()
}

/// Whether an input of `dist` waits for the value of one of the variables `later`,
/// which are ascending: `narrowed` has not decided it.
pub(crate) fn waits(
    model: &Model,
    dist: &Distribution,
    states: &[Value],
    narrowed: &Narrowed,
    later: &[Expr],
) -> bool {
    let open = dist
        .inputs()
        .filter(|&input| random(model, states, input) && narrowed.decided(input).is_none());
    let below = random_below(model, open, states);
    below.iter().any(|expr| {
        later
            .binary_search_by_key(&expr.index(), |v| v.index())
            .is_ok()
    })
}

/// The random expressions that the conditions, weights and bounds of `dists` are
/// computed from, ascending.
pub(crate) fn cone(model: &Model, dists: &[ConstraintId], states: &[Value]) -> Vec<Expr> {
    let dists = dists.iter().filter_map(|&id| model.dist(id));
    random_below(model, dists.flat_map(Distribution::inputs), states)
}

/// Calls `visit` with each bit of a random variable that `expr` is computed from, as
/// `64 * variable + position`. A part of a variable, its low bits or those above a
/// constant right shift, reads those alone; any other operator all of its operands.
/// The arm of `?:` that a known condition does not select is not read (11.4.11).
fn bits_read(model: &Model, states: &[Value], expr: Expr, visit: &mut impl FnMut(usize)) {
    let all = |expr: Expr| model.width(expr).max_value();
    let mut pending = vec![(expr, all(expr))];
    let mut seen = HashSet::new();
    while let Some((expr, wanted)) = pending.pop() {
        if wanted == 0 || !random(model, states, expr) || !seen.insert((expr.index(), wanted)) {
            continue;
        }
        match *model.node(expr) {
            Node::Variable(number) => {
                let set = (0..u64::BITS as usize).filter(|&bit| wanted & (1 << bit) != 0);
                set.for_each(|bit| visit(64 * number + bit));
            }
            Node::Unary {
                operator: UnaryOperator::Truncate | UnaryOperator::ZeroExtend,
                operand,
            } => pending.push((operand, wanted & all(operand))),
            Node::Binary {
                operator: operator @ (BinaryOperator::ShiftRight | BinaryOperator::ShiftRightSigned),
                left,
                right,
            } if let Node::Constant(amount) = *model.node(right) => {
                let width = model.width(left).bits();
                let by = u32::try_from(amount).map_or(width, |by| by.min(width));
                let mut read = wanted.checked_shl(by).unwrap_or(0) & all(left);
                // A signed shift fills the positions that it frees with the sign.
                let filled = wanted.checked_shr(width - by).unwrap_or(0) != 0;
                if operator == BinaryOperator::ShiftRightSigned && filled {
                    read |= 1 << (width - 1);
                }
                pending.push((left, read));
            }
            ref node => {
                let known = |expr: Expr| match states[expr.index()] {
                    Value::Known(value) => Some(value),
                    Value::Random | Value::Error(_) => None,
                };
                let operands = node.relevant_operands(known);
                pending.extend(operands.map(|each| (each, all(each))));
            }
        }
    }
}

/// Whether the constraints of `component` connect bits that two of `several` weigh:
/// choosing their items independently, by the product of their weights, is then not
/// what each of them asks. What a distribution only reads in a condition, weight or
/// bound is fixed by then and connects nothing through the distribution.
pub(crate) fn depend(
    model: &Model,
    component: &Component,
    states: &[Value],
    several: &[ConstraintId],
) -> bool {
    // The bits of each constraint, of a distribution those of its expression and of
    // what its items match.
    let mut numbers = HashMap::new();
    let mut read = Vec::new();
    let mut ends = Vec::new();
    for &(id, expr) in component.constraints() {
        let mut add = |bit: usize| {
            let next = numbers.len();
            read.push(*numbers.entry(bit).or_insert(next));
        };
        match model.dist(id) {
            Some(dist) => {
                let roots = std::iter::once(dist.expr).chain(dist.matches.iter().copied());
                roots.for_each(|root| bits_read(model, states, root, &mut add));
            }
            None => bits_read(model, states, expr, &mut add),
        }
        ends.push((id, read.len()));
    }
    let mut sets = DisjointSets::new(numbers.len());
    let mut first = Vec::new();
    let mut start = 0;
    for (id, end) in ends {
        let bits = &read[start..end];
        start = end;
        if let Some(&one) = bits.first() {
            bits.iter().for_each(|&bit| sets.join(one, bit));
            if several.contains(&id) {
                first.push(one);
            }
        }
    }
    let mut weighed = HashSet::new();
    !first.into_iter().all(|bit| weighed.insert(sets.find(bit)))
}

/// What a distribution reads that choosing its items takes: the expression, whether
/// it matches each item, and what it is weighed by.
fn parts(dist: &Distribution) -> impl Iterator<Item = Expr> {
    let own = std::iter::once(dist.expr).chain(dist.matches.iter().copied());
    own.chain(dist.inputs())
}

/// The positions in `variables`, which are ascending, of those among `expressions`.
fn positions_in(model: &Model, variables: &[Expr], expressions: &[Expr]) -> Vec<usize> {
    let variable = |expr: &&Expr| matches!(model.node(**expr), Node::Variable(_));
    let position = |expr: &Expr| {
        let at = variables.binary_search_by_key(&expr.index(), |v| v.index());
        at.expect("a random variable of the component")
    };
    expressions.iter().filter(variable).map(position).collect()
}

/// The clusters that the distributions and orderings of a component make, `heights`
/// having the [height](crate::order::heights) of each variable, and the `variables`
/// of the component that are in none.
#[allow(clippy::too_many_arguments)]
pub(crate) fn clusters(
    model: &Model,
    constraints: &[(ConstraintId, Expr)],
    dists: &[ConstraintId],
    carried: &[ConstraintId],
    narrowed: &Narrowed,
    states: &[Value],
    heights: &[u32],
    variables: Vec<Expr>,
) -> (Vec<Cluster>, Vec<Expr>) {
    let height = |variable: Expr| {
        let found = heights.get(number(model, variable));
        found.copied().unwrap_or(0)
    };
    let ordered = !heights.is_empty()
        && variables
            .windows(2)
            .any(|pair| height(pair[0]) != height(pair[1]));
    if dists.is_empty() && !ordered {
        return (Vec::new(), variables);
    }
    // Sets of the variables, by their positions, so that the work does not grow with
    // the rest of the model.
    let mut sets = DisjointSets::new(variables.len());
    let groups = narrowed.groups(model);
    for group in &groups {
        for pair in positions_in(model, &variables, &group.variables).windows(2) {
            sets.join(pair[0], pair[1]);
        }
    }
    // What one distribution reads belongs together, whether or not a constraint is
    // left that says so.
    let read: Vec<usize> = (dists.iter())
        .map(|&id| {
            let dist = model.dist(id).expect("a distribution");
            let below = random_below(model, parts(dist), states);
            let read = positions_in(model, &variables, &below);
            let first = read[0];
            read.iter().for_each(|&variable| sets.join(first, variable));
            first
        })
        .collect();
    // The cluster of each set, at its root.
    let mut cluster_of = vec![None; variables.len()];
    let mut members: Vec<Vec<ConstraintId>> = Vec::new();
    if ordered {
        // The height of the first variable of each set, at its root.
        let mut found = vec![None; variables.len()];
        for (at, &variable) in variables.iter().enumerate() {
            let root = sets.find(at);
            if *found[root].get_or_insert(height(variable)) != height(variable) {
                cluster_of[root].get_or_insert_with(|| {
                    members.push(Vec::new());
                    members.len() - 1
                });
            }
        }
    }
    for (&id, first) in dists.iter().zip(read) {
        let at = *cluster_of[sets.find(first)].get_or_insert_with(|| {
            members.push(Vec::new());
            members.len() - 1
        });
        members[at].push(id);
    }
    let all = variables.clone();
    let mut own = vec![Vec::new(); members.len()];
    let mut roots: Vec<Vec<Expr>> = vec![Vec::new(); members.len()];
    let mut rest = Vec::new();
    for (at, &variable) in variables.iter().enumerate() {
        match cluster_of[sets.find(at)] {
            Some(cluster) => own[cluster].push(variable),
            None => rest.push(variable),
        }
    }
    for group in groups {
        let first = positions_in(model, &variables, &group.variables[..1])[0];
        if let Some(cluster) = cluster_of[sets.find(first)] {
            roots[cluster].extend(group.evaluated);
        }
    }
    let clusters = (members.into_iter().zip(own).zip(roots))
        .map(|((dists, variables), mut roots)| {
            roots.extend(&variables);
            let read = dists.iter().filter_map(|&id| model.dist(id));
            let drawn = |expr: &Expr| random(model, states, *expr);
            roots.extend(read.flat_map(parts).filter(drawn));
            let first = height(variables[0]);
            let (steps, stages) = if variables.iter().all(|&v| height(v) == first) {
                (Vec::new(), stages(model, &dists, states, &variables))
            } else {
                ordered_stages(model, &dists, states, &variables, height)
            };
            Cluster {
                narrowed: narrowed.cut(model, roots),
                stages,
                crossed: Vec::new(),
                variables,
                steps,
            }
        })
        .collect::<Vec<_>>();
    let mut clusters = clusters;
    mark_crossed(model, constraints, carried, states, &all, &mut clusters);
    (clusters, rest)
}

/// [`Cluster::steps`] and [`Cluster::stages`] of a cluster whose variables differ
/// in `height`.
fn ordered_stages(
    model: &Model,
    dists: &[ConstraintId],
    states: &[Value],
    variables: &[Expr],
    height: impl Fn(Expr) -> u32,
) -> (Vec<Vec<Expr>>, Vec<Stage>) {
    // The greatest height is the first step.
    let mut levels: Vec<u32> = variables.iter().map(|&v| height(v)).collect();
    levels.sort_unstable_by_key(|&level| Reverse(level));
    levels.dedup();
    let step = |variable: Expr| {
        let level = height(variable);
        let found = levels.binary_search_by(|other| level.cmp(other));
        found.expect("the height of a variable")
    };
    let mut steps = vec![Vec::new(); levels.len()];
    variables.iter().for_each(|&v| steps[step(v)].push(v));
    // A distribution is chosen in the step of the last of its variables.
    let mut chosen = vec![Vec::new(); levels.len()];
    for &id in dists {
        let dist = model.dist(id).expect("a distribution");
        let below = random_below(model, std::iter::once(dist.expr), states);
        let weighed = below
            .into_iter()
            .filter(|&e| matches!(model.node(e), Node::Variable(_)));
        chosen[weighed.map(step).max().unwrap_or(0)].push(id);
    }
    let chosen = chosen
        .iter()
        .enumerate()
        .filter(|(_, dists)| !dists.is_empty());
    let staged = chosen.flat_map(|(step, dists)| {
        let mut found = stages(model, dists, states, variables);
        found.iter_mut().for_each(|stage| stage.step = step);
        found
    });
    let staged = staged.collect();
    (steps, staged)
}

/// Fills in [`Cluster::crossed`], the distributions `carried` from an earlier solve
/// counting as a stage before all. What a distribution only reads does not connect it:
/// that is what orders the stages.
fn mark_crossed(
    model: &Model,
    constraints: &[(ConstraintId, Expr)],
    carried: &[ConstraintId],
    states: &[Value],
    variables: &[Expr],
    clusters: &mut [Cluster],
) {
    if carried.is_empty() && clusters.iter().all(|cluster| cluster.stages.len() < 2) {
        return;
    }
    // The variables that constraints other than distributions connect, and those of
    // the expression of one distribution.
    let mut sets = DisjointSets::new(variables.len());
    let among = |expr: Expr| {
        let below = random_below(model, std::iter::once(expr), states);
        let found = below.iter().filter_map(|below| {
            variables
                .binary_search_by_key(&below.index(), |variable| variable.index())
                .ok()
        });
        found.collect::<Vec<_>>()
    };
    for &(id, expr) in constraints {
        if model.dist(id).is_none() {
            among(expr)
                .windows(2)
                .for_each(|pair| sets.join(pair[0], pair[1]));
        }
    }
    let before: Vec<usize> = (carried.iter())
        .filter_map(|&id| {
            let weighed = among(model.dist(id)?.expr);
            weighed
                .windows(2)
                .for_each(|pair| sets.join(pair[0], pair[1]));
            weighed.first().copied()
        })
        .collect();
    // For each set, at its root: the step last seen in it, the first stage of that
    // step in it, and whether there is another.
    let mut seen: Vec<Option<(usize, usize, bool)>> = vec![None; variables.len()];
    for cluster in clusters {
        // The distributions of one step are compared with each other only: the order
        // of the steps is the one that was asked for.
        for stages in cluster.stages.chunk_by(|a, b| a.step == b.step) {
            // Each distribution with several items, with its stage and first variable.
            let mut several = Vec::new();
            for (number, stage) in stages.iter().enumerate() {
                for &id in &stage.dists {
                    let dist = model.dist(id).expect("a distribution");
                    let weighed = among(dist.expr);
                    weighed
                        .windows(2)
                        .for_each(|pair| sets.join(pair[0], pair[1]));
                    if dist.items.len() > 1
                        && let Some(&first) = weighed.first()
                    {
                        several.push((id, number, first));
                    }
                }
            }
            let step = stages[0].step;
            let carried: BTreeSet<usize> = before.iter().map(|&at| sets.find(at)).collect();
            for &(_, number, first) in &several {
                let set = sets.find(first);
                match &mut seen[set] {
                    Some((at, earliest, mixed)) if *at == step => *mixed |= *earliest != number,
                    entry => *entry = Some((step, number, carried.contains(&set))),
                }
            }
            let crossed = several.iter().filter(|&&(_, _, first)| {
                seen[sets.find(first)].is_some_and(|(_, _, mixed)| mixed)
            });
            cluster.crossed.extend(crossed.map(|&(id, _, _)| id));
        }
    }
}

/// The distributions of a cluster in the order they are chosen: a stage holds those
/// whose inputs read the expression of no distribution of the same or a later stage,
/// except their own. The work is in proportion to what the distributions read.
fn stages(
    model: &Model,
    dists: &[ConstraintId],
    states: &[Value],
    variables: &[Expr],
) -> Vec<Stage> {
    let dist = |at: usize| model.dist(dists[at]).expect("a distribution");
    // For each distribution, the variables of its expression and of its inputs.
    let mut weighs = Vec::with_capacity(dists.len());
    let mut reads = Vec::with_capacity(dists.len());
    let mut cones = Vec::with_capacity(dists.len());
    for at in 0..dists.len() {
        let below = random_below(model, std::iter::once(dist(at).expr), states);
        weighs.push(positions_in(model, variables, &below));
        let cone = random_below(model, dist(at).inputs(), states);
        reads.push(positions_in(model, variables, &cone));
        cones.push(cone);
    }
    // For each variable, the distributions that read it, how many that weigh it are
    // not yet in a stage, and the sum of their numbers, which gives the last one.
    let mut readers = vec![Vec::new(); variables.len()];
    let mut unplaced = vec![0; variables.len()];
    let mut sum = vec![0; variables.len()];
    for at in 0..dists.len() {
        reads[at].iter().for_each(|&v| readers[v].push(at));
        for &v in &weighs[at] {
            unplaced[v] += 1;
            sum[v] += at;
        }
    }
    let own = |at: usize, v: usize| weighs[at].binary_search(&v).is_ok();
    // How many of the variables that a distribution reads others still weigh.
    let mut blocked: Vec<usize> = (0..dists.len())
        .map(|at| {
            let others = reads[at]
                .iter()
                .filter(|&&v| unplaced[v] > usize::from(own(at, v)));
            others.count()
        })
        .collect();
    let mut placed = vec![false; dists.len()];
    let mut now: Vec<usize> = (0..dists.len())
        .filter(|&at| cones[at].is_empty())
        .collect();
    let mut left = dists.len();
    let mut ready: Vec<usize> = (0..dists.len())
        .filter(|&at| !cones[at].is_empty() && blocked[at] == 0)
        .collect();
    let mut circular = false;
    let mut stages = Vec::new();
    while left > 0 {
        if now.is_empty() {
            now = std::mem::take(&mut ready);
            now.sort_unstable();
            circular = now.is_empty();
            if circular {
                now = (0..dists.len()).filter(|&at| !placed[at]).collect();
            }
        }
        left -= now.len();
        now.iter().for_each(|&at| placed[at] = true);
        for &at in &now {
            for &v in &weighs[at] {
                unplaced[v] -= 1;
                sum[v] -= at;
                let freed: &[usize] = match unplaced[v] {
                    // Those that weigh it themselves were freed when they were the
                    // last one left.
                    0 => &readers[v],
                    1 => std::slice::from_ref(&sum[v]),
                    _ => &[],
                };
                for &other in freed {
                    let waits = reads[other].binary_search(&v).is_ok();
                    if waits && !placed[other] && own(other, v) == (unplaced[v] == 1) {
                        blocked[other] -= 1;
                        if blocked[other] == 0 {
                            ready.push(other);
                        }
                    }
                }
            }
        }
        let mut cone: Vec<Expr> = (now.iter())
            .flat_map(|&at| cones[at].iter().copied())
            .collect();
        cone.sort_unstable_by_key(|expr| expr.index());
        cone.dedup();
        stages.push(Stage {
            dists: now.drain(..).map(|at| dists[at]).collect(),
            cone,
            circular,
            step: 0,
        });
        circular = false;
    }
    stages
}

/// Narrows the expression of each of the distributions that applies whatever the
/// random variables are to what some item allows, for whatever the weights and bounds
/// come to. A draw with a distribution as membership has to hit that it matches one, a
/// disjunction that narrowing does not turn into a set of values, and a plan would
/// hardly hit a few values among all. `None`: there is no solution.
pub(crate) fn require_some_item(
    model: &Model,
    dists: impl Iterator<Item = ConstraintId>,
    states: &[Value],
    narrowed: &mut Narrowed,
    work: &mut Budget,
) -> Option<()> {
    let holds = Domain::only(Width::BOOLEAN, Some(1));
    let mut unions = Vec::new();
    for id in dists {
        let dist = model.dist(id).expect("a distribution");
        let applies = dist.applies(|guard| match states[guard.index()] {
            Value::Known(value) => Some(value),
            _ => narrowed.decided(guard).flatten(),
        });
        if applies != Some(true) {
            continue;
        }
        let fixed = |&matches: &Expr| settled(model, states, matches);
        // An item that holds whatever is drawn leaves every value possible.
        if dist.matches.iter().any(|each| fixed(each) == Some(true)) {
            continue;
        }
        let mut ranges = Vec::new();
        for &matches in dist.matches.iter().filter(|&each| fixed(each).is_none()) {
            // What the item is computed from, on its own: an item costs what it
            // reads, and not what is beside it.
            let mut item = narrowed.cut(model, [matches, dist.expr]);
            if item.require(model, matches, &holds, work).is_some() {
                ranges.extend_from_slice(item.domain(dist.expr).values.ranges());
            }
        }
        let union = Set::from_ranges(model.width(dist.expr), ranges);
        unions.push((dist.expr, Domain::defined(union)));
    }
    let unions = unions.iter().map(|(expr, domain)| (*expr, domain));
    narrowed.require_each(model, unions, work)
}

/// The items of `dist` that have a weight above 0, by position, each with what it
/// weighs, `value` giving the weights and bounds.
pub(crate) fn weighted(
    model: &Model,
    dist: &Distribution,
    value: impl Fn(Expr) -> u64,
) -> Vec<(usize, Weight)> {
    let weighed = dist.items.iter().enumerate().filter_map(|(at, item)| {
        // Unsigned at the width of the weight, whatever its type was.
        let weight = u128::from(value(item.weight()));
        if weight == 0 {
            return None;
        }
        // A range whose bounds are reversed has no value.
        if dist.some[at].is_some_and(|some| value(some) == 0) {
            return None;
        }
        let mut total = Weight::ONE.times(weight);
        if let DistItem::Range {
            low,
            high,
            each: true,
            ..
        } = *item
        {
            // A weight per value counts every value of the range, also those that
            // other constraints leave out.
            let mask = model.width(low).max_value();
            let size = u128::from(value(high).wrapping_sub(value(low)) & mask) + 1;
            total = total.times(size);
        }
        Some((at, total))
    });
    weighed.collect()
}

#[cfg(test)]
mod tests;
