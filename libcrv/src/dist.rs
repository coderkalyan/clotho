// SPDX-License-Identifier: MIT

//! Weighted distributions, `dist` (18.5.3): what a call chooses by before it draws
//! the other variables.
//!
//! An item is chosen with a probability proportional to its weight, among the items
//! that some solution matches, then a solution that matches it, all equally likely
//! (18.5.9). So an item keeps its whole weight however few solutions it has, and a
//! value that two items match has the shares of both.
//!
//! A condition, weight or bound that depends on random variables puts no order on
//! them. With one distribution, they get the values that they have in a solution
//! drawn without it, and it weighs with those. Several that share variables are
//! drawn from a table ([`linked`](crate::linked)).

use std::collections::{BTreeMap, BTreeSet};

use smallvec::SmallVec;

use crate::budget::{Budget, DRAW_LIMIT, SPLIT_LIMIT};
use crate::evaluate::evaluate;
use crate::model::{
    BinaryOperator, ConstraintId, DistItem, Distribution, Expr, Model, Node, UnaryOperator,
};
use crate::narrow::{DisjointSets, Group, Narrowed};
use crate::plan::weight::Weight;
use crate::prepare::{Ready, Scratch};
use crate::request::Value;
use crate::rules::Domain;
use crate::set::Set;
use crate::width::Width;

/// What weighs the value of an expression: for each item with a weight above 0, what
/// says that the expression matches it, and what it weighs.
#[derive(Clone)]
pub(crate) struct Weighing {
    pub(crate) constraint: ConstraintId,
    pub(crate) items: Vec<(Expr, Weight)>,
}

/// Variables of a component that distributions are on, which constraints connect,
/// narrowed, and nothing of them drawn.
pub(crate) struct Pending {
    pub(crate) narrowed: Narrowed,
    /// The random variables, ascending.
    pub(crate) variables: Vec<Expr>,
    /// The distributions on them, in the order of their constraints. Those in a stage
    /// of `first` have their items only once that stage is drawn.
    pub(crate) dists: SmallVec<[Weighing; 1]>,
    /// What to draw before the distributions can weigh: set if a condition, a weight
    /// or a bound depends on random variables.
    pub(crate) first: Option<Box<First>>,
    /// The groups that [`independent`] gives for `dists`.
    pub(crate) independent: Vec<SmallVec<[usize; 2]>>,
}

/// The random expressions that `roots` are computed from, those of them that are
/// random included, ascending.
fn random_below(model: &Model, roots: impl Iterator<Item = Expr>, states: &[Value]) -> Vec<Expr> {
    let random = |expr: &Expr| states[expr.index()] == Value::Random;
    let mut pending: Vec<Expr> = roots.filter(random).collect();
    let mut below = BTreeSet::new();
    while let Some(expr) = pending.pop() {
        if below.insert(expr.index()) {
            pending.extend(model.node(expr).operands().filter(random));
        }
    }
    below.into_iter().map(|at| model.expression(at)).collect()
}

/// What is drawn before the distributions with a condition, weight or bound that
/// depends on random variables can weigh. A draw takes these from a solution in which
/// only the distributions whose expressions have a part in them weigh. So the weights
/// of a distribution change neither how often its own condition holds nor how likely
/// its own weights are.
pub(crate) struct First {
    /// Whether drawing by the stages gives the distributions their ratios.
    pub(crate) exact: bool,
    /// The draw without any distribution, for where none can weigh the first stage.
    pub(crate) ready: Ready,
    pub(crate) stages: Vec<Stage>,
}

/// The distributions whose conditions, weights and bounds are drawn together.
pub(crate) struct Stage {
    /// Their places in [`Pending::dists`].
    pub(crate) dists: SmallVec<[usize; 1]>,
    /// The places of those whose weights the draw applies: each has a part in what
    /// these read, or in what one of those reads.
    pub(crate) read: SmallVec<[usize; 1]>,
    /// The random expressions that these are computed from, themselves included,
    /// ascending.
    pub(crate) cone: Vec<Expr>,
}

impl Pending {
    /// The distributions of `constraints` on `variables` in `narrowed`, with the
    /// `stages` that [`stages`] gives for them. `None`: there is no solution.
    pub(crate) fn new(
        model: &Model,
        (constraints, (stages, exact)): (&[ConstraintId], (Vec<Stage>, bool)),
        narrowed: Narrowed,
        variables: Vec<Expr>,
        scratch: &mut Scratch,
    ) -> Option<Pending> {
        let dists = || {
            let each = constraints.iter().map(|&id| model.dist(id));
            each.map(|dist| dist.expect("a distribution"))
        };
        let states = &scratch.states;
        let waits = |dist: &Distribution| {
            let mut inputs = dist.inputs();
            inputs.any(|e| states[e.index()] == Value::Random)
        };
        let drawn = !stages.is_empty();
        let weighing = constraints.iter().zip(dists());
        let weighing = weighing.map(|(&constraint, dist)| {
            let known = |expr: Expr| {
                let Value::Known(value) = states[expr.index()] else {
                    unreachable!("a state value, without an error")
                };
                value
            };
            let items = if waits(dist) {
                Vec::new()
            } else {
                weighted(model, dist, known)
            };
            Weighing { constraint, items }
        });
        let mut pending = Pending {
            narrowed,
            variables,
            dists: weighing.collect(),
            first: None,
            independent: Vec::new(),
        };
        // Narrowing does not turn what the items allow into a set of values, which
        // the first draw and the values that distributions try together need.
        if drawn || constraints.len() > 1 {
            for dist in dists() {
                let applies = dist.guard.is_none_or(|guard| {
                    states[guard.index()] != Value::Random
                        || pending.narrowed.decided(guard) == Some(Some(1))
                });
                if applies {
                    let mut work = Budget::new(DRAW_LIMIT);
                    require_some_item(model, dist, &mut pending.narrowed, &mut work)?;
                }
            }
        }
        if drawn {
            let mut splitting = Budget::new(SPLIT_LIMIT);
            let (narrowed, variables) = (&pending.narrowed, &pending.variables);
            let ready = Ready::of(model, narrowed, variables, &mut splitting, scratch)?;
            pending.first = Some(Box::new(First {
                exact,
                ready,
                stages,
            }));
        }
        Some(pending)
    }
}

/// The stages in which the conditions, weights and bounds that depend on random
/// variables are drawn, for the distributions of `constraints`: those of one after
/// those of every other that it reads. It reads another whose expression has a part
/// in them: a variable of it is one of theirs, or is connected to one by the `hard`
/// constraints and not through its own expression. `None`: distributions read each
/// other.
pub(crate) fn stages(
    model: &Model,
    constraints: &[ConstraintId],
    hard: &[Expr],
    states: &[Value],
) -> Option<(Vec<Stage>, bool)> {
    let dists: SmallVec<[&Distribution; 2]> = constraints
        .iter()
        .map(|&id| model.dist(id).expect("a distribution"))
        .collect();
    let waits = |dist: &&Distribution| {
        let mut inputs = dist.inputs();
        inputs.any(|e| states[e.index()] == Value::Random)
    };
    if !dists.iter().any(waits) {
        return Some((Vec::new(), true));
    }
    let numbers = |roots: &mut dyn Iterator<Item = Expr>| {
        let below = random_below(model, roots, states).into_iter();
        let numbers = below.filter_map(|expr| match *model.node(expr) {
            Node::Variable(number) => Some(number),
            _ => None,
        });
        numbers.collect::<Vec<usize>>()
    };
    let hard: Vec<Vec<usize>> = (hard.iter())
        .map(|&expr| numbers(&mut std::iter::once(expr)))
        .collect();
    let read: Vec<Vec<usize>> = (dists.iter())
        .map(|dist| numbers(&mut dist.inputs()))
        .collect();
    let written: Vec<Vec<usize>> = (dists.iter())
        .map(|dist| numbers(&mut std::iter::once(dist.expr)))
        .collect();
    // For each, whether it reads each of the others.
    let reading: Vec<Vec<bool>> = (read.iter().zip(&written))
        .map(|(read, own)| {
            // What is connected to what it reads without the variables of its own
            // expression.
            let mut connected = DisjointSets::new(model.variables().len());
            for variables in &hard {
                let mut others = variables.iter().filter(|&v| !own.contains(v));
                if let Some(&first) = others.next() {
                    others.for_each(|&other| connected.join(first, other));
                }
            }
            let mut sets = BTreeSet::new();
            for &variable in read.iter().filter(|&v| !own.contains(v)) {
                sets.insert(connected.find(variable));
            }
            written
                .iter()
                .map(|other| {
                    let mut beyond = other.iter().filter(|&v| !own.contains(v));
                    other.iter().any(|v| read.contains(v))
                        || beyond.any(|&v| sets.contains(&connected.find(v)))
                })
                .collect()
        })
        .collect();
    let reads = |at: usize, other: usize| at != other && reading[at][other];
    let mut left: Vec<usize> = (0..dists.len()).filter(|&at| waits(&dists[at])).collect();
    let mut stages = Vec::new();
    while !left.is_empty() {
        let free = |&at: &usize| !left.iter().any(|&other| reads(at, other));
        let next: SmallVec<[usize; 1]> = left.iter().copied().filter(free).collect();
        if next.is_empty() {
            return None;
        }
        left.retain(|at| !next.contains(at));
        let mut before: SmallVec<[usize; 1]> = SmallVec::new();
        let mut pending: Vec<usize> = next.to_vec();
        while let Some(at) = pending.pop() {
            for other in 0..dists.len() {
                if reads(at, other) && !before.contains(&other) {
                    before.push(other);
                    pending.push(other);
                }
            }
        }
        // Also what those that weigh are on, whose values the draw keeps: weighed
        // again among what is left of their items, they would not have the weights
        // that they had.
        let inputs = next.iter().flat_map(|&at| dists[at].inputs());
        let exprs = before.iter().map(|&at| dists[at].expr);
        let cone = random_below(model, inputs.chain(exprs), states);
        stages.push(Stage {
            dists: next,
            read: before,
            cone,
        });
    }
    // With the value of an input fixed, the variables that it reads are no longer
    // independent of each other.
    let inputs: BTreeMap<usize, Vec<usize>> = (dists.iter())
        .flat_map(|dist| dist.inputs())
        .map(|input| (input.index(), numbers(&mut std::iter::once(input))))
        .collect();
    let tied: Vec<Vec<usize>> = hard.iter().chain(inputs.values()).cloned().collect();
    let exact = stages_are_exact(model, &dists, &stages, &tied, &inputs, &written);
    Some((stages, exact))
}

/// Whether drawing stage by stage gives the distributions their ratios: each draw
/// weighs some of them with the others left out, and keeps what is drawn. That is
/// right where nothing ties one of them to one of another draw, and nothing to an
/// input fixed by then that is not its own. `tied` has the variables of each
/// constraint and input, `inputs` those of each input by its expression, `written`
/// those of each distribution's expression.
fn stages_are_exact(
    model: &Model,
    dists: &[&Distribution],
    stages: &[Stage],
    tied: &[Vec<usize>],
    inputs: &BTreeMap<usize, Vec<usize>>,
    written: &[Vec<usize>],
) -> bool {
    let variable = |input: Expr| match *model.node(input) {
        Node::Variable(number) => Some(number),
        _ => None,
    };
    // A variable that is an input as it is has its value before what reads it is
    // drawn, so it ties nothing.
    let fixed: BTreeSet<usize> = (dists.iter())
        .flat_map(|dist| dist.inputs())
        .filter_map(variable)
        .collect();
    let mut sets = DisjointSets::new(model.variables().len());
    for variables in tied {
        let mut free = variables.iter().filter(|&v| !fixed.contains(v));
        if let Some(&first) = free.next() {
            free.for_each(|&other| sets.join(first, other));
        }
    }
    // For each distribution, the sets of its expression, and the fixed variables
    // that are tied to them.
    let own: Vec<BTreeSet<usize>> = (written.iter())
        .map(|variables| variables.iter().map(|&v| sets.find(v)).collect())
        .collect();
    let touched: Vec<BTreeSet<usize>> = (own.iter())
        .map(|own| {
            let reached = tied.iter().filter(|variables| {
                (variables.iter()).any(|&v| !fixed.contains(&v) && own.contains(&sets.find(v)))
            });
            reached
                .flatten()
                .copied()
                .filter(|v| fixed.contains(v))
                .collect()
        })
        .collect();
    let owns: Vec<BTreeSet<usize>> = (dists.iter())
        .map(|dist| dist.inputs().map(Expr::index).collect())
        .collect();
    // The draw that first weighs each.
    let step: Vec<usize> = (0..dists.len())
        .map(|at| {
            let first = stages.iter().position(|stage| stage.read.contains(&at));
            first.unwrap_or(stages.len())
        })
        .collect();
    (0..dists.len()).all(|at| {
        // Whether a variable bears on the solutions of its expression.
        let mut bears = |v: usize| {
            touched[at].contains(&v) || (!fixed.contains(&v) && own[at].contains(&sets.find(v)))
        };
        let apart = (0..dists.len())
            .filter(|&other| step[other] != step[at])
            .all(|other| {
                let shared = own[at].intersection(&own[other]).next().is_some();
                // A constraint may tie it to an input of its own that was drawn
                // before.
                let reached = written[other].iter().any(|&v| {
                    let own_input = (dists[at].inputs()).any(|input| variable(input) == Some(v));
                    touched[at].contains(&v) && !(step[other] < step[at] && own_input)
                });
                !shared && !reached
            });
        let before = stages[..step[at]].iter().flat_map(|stage| &stage.dists);
        let foreign = before
            .flat_map(|&other| dists[other].inputs())
            .filter(|input| !owns[at].contains(&input.index()))
            .any(|input| inputs[&input.index()].iter().any(|&v| bears(v)));
        apart && !foreign
    })
}

/// Requires the expression of `dist` to have a value that some item allows, for
/// whatever the weights and bounds come to. The draw without the distribution has to
/// hit that it matches one, a disjunction that narrowing does not turn into a set of
/// values, and a plan would hardly hit a few values among all. `None`: there is no
/// solution.
pub(crate) fn require_some_item(
    model: &Model,
    dist: &Distribution,
    narrowed: &mut Narrowed,
    work: &mut Budget,
) -> Option<()> {
    let holds = Domain::only(Width::BOOLEAN, Some(1));
    let mut ranges = Vec::new();
    for &matches in &dist.matches {
        let mut item = narrowed.clone();
        if item.require(model, matches, &holds, work).is_some() {
            ranges.extend_from_slice(item.domain(dist.expr).values.ranges());
        }
    }
    let union = Set::from_ranges(model.width(dist.expr), ranges);
    narrowed.require(model, dist.expr, &Domain::defined(union), work)
}

impl Stage {
    /// Writes into `buffer` the value of each expression of the cone for the random
    /// variables as `solution` has them, `states` having the others.
    pub(crate) fn evaluate(
        &self,
        model: &Model,
        states: &[Value],
        solution: &[u64],
        buffer: &mut [Option<u64>],
    ) {
        for &expr in &self.cone {
            let operand = |operand: Expr| {
                let value = match states[operand.index()] {
                    Value::Known(value) => Some(value),
                    Value::Error => None,
                    Value::Random => buffer[operand.index()],
                };
                (model.width(operand), value)
            };
            let result = evaluate(model.node(expr), model.width(expr), solution, operand);
            buffer[expr.index()] = result;
        }
    }
}

/// For each item of `dist` with a weight above 0: what says that the expression
/// matches it, and what it weighs, `value` giving the weights and bounds.
pub(crate) fn weighted(
    model: &Model,
    dist: &Distribution,
    value: impl Fn(Expr) -> u64,
) -> Vec<(Expr, Weight)> {
    let items = dist.items.iter().zip(&dist.matches);
    let weighed = items.filter_map(|(item, &matches)| {
        let (weight, range) = match *item {
            DistItem::Matching {
                weight,
                bounds,
                each,
                ..
            } => (weight, each.then_some(bounds)),
            DistItem::Default { weight, .. } => (weight, None),
        };
        // Unsigned at the width of the weight, whatever its type was.
        let weight = u128::from(value(weight));
        if weight == 0 {
            return None;
        }
        let mut total = Weight::ONE.times(weight);
        if let Some((low, high)) = range {
            // A weight per value counts every value of the range, also those that
            // other constraints leave out. An empty range never matches.
            let mask = model.width(low).max_value();
            let size = u128::from(value(high).wrapping_sub(value(low)) & mask) + 1;
            total = total.times(size);
        }
        Some((matches, total))
    });
    weighed.collect()
}

/// Distributions whose variables constraints connect, in the order of their
/// constraints, with those variables.
pub(crate) type Cluster = (SmallVec<[ConstraintId; 1]>, Vec<Expr>);

/// The clusters of the distributions, and the other variables of the `variables` of
/// their component. Connected is what narrowing leaves connected.
pub(crate) fn separate(
    model: &Model,
    dists: &[(ConstraintId, &Distribution)],
    narrowed: &Narrowed,
    states: &[Value],
    variables: Vec<Expr>,
) -> (Vec<Cluster>, Vec<Expr>) {
    match dists {
        [] => return (Vec::new(), variables),
        &[(id, _)] => return (vec![(SmallVec::from_slice(&[id]), variables)], Vec::new()),
        _ => {}
    }
    let mut sets = DisjointSets::new(model.nodes().len());
    for group in narrowed.groups(model) {
        for pair in group.variables.windows(2) {
            sets.join(pair[0].index(), pair[1].index());
        }
    }
    // What one distribution reads belongs together, whether or not a constraint is
    // left that says so.
    let read = dists.iter().map(|(_, dist)| {
        let mut first = None;
        for expr in random_below(model, dist.parts(), states) {
            if let Node::Variable(_) = model.node(expr) {
                sets.join(expr.index(), *first.get_or_insert(expr.index()));
            }
        }
        first.expect("a distribution that weighs reads a random variable")
    });
    let read: Vec<usize> = read.collect();
    let mut clusters: Vec<Cluster> = Vec::new();
    let mut roots = Vec::new();
    for (&(id, _), first) in dists.iter().zip(read) {
        let root = sets.find(first);
        match roots.iter().position(|&each| each == root) {
            Some(at) => clusters[at].0.push(id),
            None => {
                roots.push(root);
                clusters.push((SmallVec::from_slice(&[id]), Vec::new()));
            }
        }
    }
    let mut rest = Vec::new();
    for variable in variables {
        let root = sets.find(variable.index());
        match roots.iter().position(|&each| each == root) {
            Some(at) => clusters[at].1.push(variable),
            None => rest.push(variable),
        }
    }
    (clusters, rest)
}

/// The bits of each variable that `roots` read, by the variable's expression.
fn bits_read(
    model: &Model,
    roots: impl Iterator<Item = Expr>,
    states: &[Value],
) -> Vec<(usize, u64)> {
    let random = |expr: Expr| states[expr.index()] == Value::Random;
    let number = |expr: Expr| match states[expr.index()] {
        Value::Known(value) => Some(value),
        _ => None,
    };
    let all = |expr: Expr| model.width(expr).max_value();
    // The bits wanted of each expression. Operands come before what reads them, so
    // taking the last first visits each expression once.
    let mut wanted: BTreeMap<usize, u64> = roots
        .filter(|&root| random(root))
        .map(|root| (root.index(), all(root)))
        .collect();
    let mut read = Vec::new();
    while let Some((at, bits)) = wanted.pop_last() {
        let expr = model.expression(at);
        let mut want = |operand: Expr, bits: u64| {
            if random(operand) && bits & all(operand) != 0 {
                *wanted.entry(operand.index()).or_default() |= bits & all(operand);
            }
        };
        match *model.node(expr) {
            Node::Variable(_) => read.push((at, bits)),
            Node::Unary {
                operator: UnaryOperator::ZeroExtend | UnaryOperator::Truncate,
                operand,
            } => want(operand, bits),
            Node::Unary {
                operator: UnaryOperator::SignExtend,
                operand,
            } => {
                let beyond = bits & !all(operand) != 0;
                let sign = all(operand) ^ (all(operand) >> 1);
                want(operand, bits | if beyond { sign } else { 0 });
            }
            Node::Binary {
                operator: BinaryOperator::ShiftRight,
                left,
                right,
            } if number(right).is_some() => {
                let by = number(right).and_then(|by| u32::try_from(by).ok());
                want(left, by.and_then(|by| bits.checked_shl(by)).unwrap_or(0));
            }
            Node::Binary {
                operator: BinaryOperator::And,
                left,
                right,
            } if number(left).or(number(right)).is_some() => {
                let mask = number(left).or(number(right)).expect("one is a number");
                want(left, bits & mask);
                want(right, bits & mask);
            }
            Node::Binary {
                operator: BinaryOperator::Concat,
                left,
                right,
            } => {
                want(right, bits);
                want(
                    left,
                    bits.checked_shr(model.width(right).bits()).unwrap_or(0),
                );
            }
            ref node => node
                .operands()
                .for_each(|operand| want(operand, all(operand))),
        }
    }
    read
}

/// The groups of the distributions `ids` whose items are chosen independently of
/// those of the others: no constraint of `hard` and no other distribution reads a
/// bit of a variable that one of the group reads, directly or through others.
/// Distributions on separate bits or fields of one variable are such. Each group
/// holds positions in `ids`, ascending; empty if there is only one.
pub(crate) fn independent(
    model: &Model,
    ids: &[ConstraintId],
    hard: &[Expr],
    states: &[Value],
) -> Vec<SmallVec<[usize; 2]>> {
    if ids.len() < 2 {
        return Vec::new();
    }
    let mut sets = DisjointSets::new(ids.len() + hard.len());
    // The first that reads each bit of each variable.
    let mut first: BTreeMap<usize, [Option<usize>; 64]> = BTreeMap::new();
    let mut read = |number: usize, bits: Vec<(usize, u64)>| {
        for (variable, mut bits) in bits {
            let readers = first.entry(variable).or_insert([None; 64]);
            while bits != 0 {
                let bit = bits.trailing_zeros() as usize;
                bits &= bits - 1;
                sets.join(number, *readers[bit].get_or_insert(number));
            }
        }
    };
    for (number, &id) in ids.iter().enumerate() {
        let dist = model.dist(id).expect("a distribution");
        read(number, bits_read(model, dist.parts(), states));
    }
    for (number, &constraint) in hard.iter().enumerate() {
        let root = std::iter::once(constraint);
        read(ids.len() + number, bits_read(model, root, states));
    }
    let mut groups: Vec<SmallVec<[usize; 2]>> = Vec::new();
    let mut roots = Vec::new();
    for number in 0..ids.len() {
        let root = sets.find(number);
        match roots.iter().position(|&each| each == root) {
            Some(at) => groups[at].push(number),
            None => {
                roots.push(root);
                groups.push(SmallVec::from_slice(&[number]));
            }
        }
    }
    if groups.len() < 2 {
        groups.clear();
    }
    groups
}

/// The most combinations of values that [`refuted`] tries.
const ENUMERATED: u64 = 1 << 10;

/// The number of combinations of values of the variables of `group`, if it is at most
/// `most`.
pub(crate) fn combinations(narrowed: &Narrowed, group: &Group, most: u64) -> Option<u64> {
    group.variables.iter().try_fold(1u64, |size, &variable| {
        let count = u64::try_from(narrowed.domain(variable).values.count()).ok()?;
        size.checked_mul(count).filter(|&size| size <= most)
    })
}

/// The number of solutions of `group` in `narrowed`, up to `enough`, by trying its
/// combinations of values, of which there are `size`.
pub(crate) fn solutions(
    model: &Model,
    narrowed: &Narrowed,
    group: &Group,
    (size, enough): (u64, u64),
    buffer: &mut Vec<Option<u64>>,
    work: &mut Budget,
) -> u64 {
    if buffer.len() < model.nodes().len() {
        buffer.resize(model.nodes().len(), None);
    }
    for &expr in &group.evaluated {
        let node = model.node(expr);
        let value_of = |operand: Expr| narrowed.decided(operand).flatten();
        for operand in node.relevant_operands(value_of) {
            if let Some(value) = narrowed.decided(operand) {
                buffer[operand.index()] = value;
            }
        }
    }
    let mut found = 0;
    for number in 0..size {
        work.spend(1 + group.evaluated.len() as u64 / 16);
        let mut number = number;
        for &variable in &group.variables {
            let values = &narrowed.domain(variable).values;
            // At most `size`, as the product of all of them is.
            let count = values.count() as u64;
            buffer[variable.index()] = Some(values.nth(number % count));
            number /= count;
        }
        // Ascending, so that each operand is there before what reads it.
        let holds = group.evaluated.iter().all(|&expr| {
            let operand = |operand: Expr| (model.width(operand), buffer[operand.index()]);
            let result = evaluate(model.node(expr), model.width(expr), &[], operand);
            buffer[expr.index()] = result;
            let checked = group
                .unsettled
                .binary_search_by_key(&expr.index(), |e| e.index());
            checked.is_err() || narrowed.domain(expr).contains(result)
        });
        found += u64::from(holds);
        if found == enough {
            break;
        }
    }
    found
}

/// Whether some group of `variables` in `narrowed` has no solution, which is shown by
/// trying every combination of values of one with at most [`ENUMERATED`] of them.
/// Splitting can show it too, but takes more work to.
pub(crate) fn refuted(
    model: &Model,
    narrowed: &Narrowed,
    variables: &[Expr],
    buffer: &mut Vec<Option<u64>>,
    work: &mut Budget,
) -> bool {
    let (_, groups) = narrowed.remaining(model, variables);
    let unsettled = groups.iter().filter(|group| !group.unsettled.is_empty());
    unsettled.into_iter().any(|group| {
        combinations(narrowed, group, ENUMERATED)
            .is_some_and(|size| solutions(model, narrowed, group, (size, 1), buffer, work) == 0)
    })
}

#[cfg(test)]
mod tests;
