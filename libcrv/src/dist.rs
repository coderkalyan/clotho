// SPDX-License-Identifier: MIT

//! Weighted distributions, `dist` (18.5.3): what a call chooses by before it draws
//! the other variables.
//!
//! An item is chosen with a probability proportional to its weight, among the items
//! that some solution matches, then a value of the expression among those of the
//! item, all equally likely, then the rest uniformly. So an item keeps its whole
//! weight while one of its values is possible, and a value that two items match has
//! the shares of both.
//!
//! A condition, weight or bound that depends on random variables puts no order on
//! them: they get the values that they have in a solution drawn without the
//! distribution, and it weighs with those.

use std::collections::BTreeSet;

use crate::budget::{Budget, DRAW_LIMIT, SPLIT_LIMIT};
use crate::evaluate::evaluate;
use crate::model::{ConstraintId, DistItem, Distribution, Expr, Model, Node};
use crate::narrow::{DisjointSets, Narrowed};
use crate::plan::weight::Weight;
use crate::prepare::{Ready, Scratch};
use crate::request::Value;
use crate::rules::Domain;
use crate::set::Set;
use crate::width::Width;

/// A component with a distribution, narrowed, and nothing of it drawn.
pub(crate) struct Pending {
    pub(crate) constraint: ConstraintId,
    pub(crate) narrowed: Narrowed,
    /// The random variables of the component, ascending.
    pub(crate) variables: Vec<Expr>,
    /// What [`weighted`] gives, unless that takes drawing `first`.
    pub(crate) items: Vec<(Expr, Weight)>,
    /// What to draw before the distribution can weigh: set if its condition, a
    /// weight or a bound depends on random variables.
    pub(crate) first: Option<Box<First>>,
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

/// The draw without the distribution, from which it takes what it reads. So weights
/// change neither how often a condition holds nor how likely a weight is.
pub(crate) struct First {
    pub(crate) ready: Ready,
    /// The random expressions that the condition, weights and bounds are computed
    /// from, themselves included, ascending.
    pub(crate) cone: Vec<Expr>,
}

impl Pending {
    /// The distribution of `constraint`, which weighs on `variables` in `narrowed`.
    /// `None`: there is no solution.
    pub(crate) fn new(
        model: &Model,
        constraint: ConstraintId,
        narrowed: Narrowed,
        variables: Vec<Expr>,
        scratch: &mut Scratch,
    ) -> Option<Pending> {
        let dist = model.dist(constraint).expect("a distribution");
        let states = &scratch.states;
        let mut pending = Pending {
            constraint,
            narrowed,
            variables,
            items: Vec::new(),
            first: None,
        };
        if dist.inputs().any(|e| states[e.index()] == Value::Random) {
            let cone = random_below(model, dist.inputs(), states);
            let applies = dist.guard.is_none_or(|guard| {
                states[guard.index()] != Value::Random
                    || pending.narrowed.decided(guard) == Some(Some(1))
            });
            if applies {
                require_some_item(model, dist, &mut pending.narrowed)?;
            }
            let mut splitting = Budget::new(SPLIT_LIMIT);
            let (narrowed, variables) = (&pending.narrowed, &pending.variables);
            let ready = Ready::of(model, narrowed, variables, &mut splitting, scratch)?;
            pending.first = Some(Box::new(First { ready, cone }));
        } else {
            pending.items = weighted(model, dist, |expr| {
                let Value::Known(value) = states[expr.index()] else {
                    unreachable!("a state value, without an error")
                };
                value
            });
        }
        Some(pending)
    }
}

/// Requires the expression of `dist` to have a value that some item allows, for
/// whatever the weights and bounds come to. The draw without the distribution has to
/// hit that it matches one, a disjunction that narrowing does not turn into a set of
/// values, and a plan would hardly hit a few values among all. `None`: there is no
/// solution.
fn require_some_item(model: &Model, dist: &Distribution, narrowed: &mut Narrowed) -> Option<()> {
    let mut work = Budget::new(DRAW_LIMIT);
    let holds = Domain::only(Width::BOOLEAN, Some(1));
    let mut ranges = Vec::new();
    for &matches in &dist.matches {
        let mut item = narrowed.clone();
        if item.require(model, matches, &holds, &mut work).is_some() {
            ranges.extend_from_slice(item.domain(dist.expr).values.ranges());
        }
    }
    let union = Set::from_ranges(model.width(dist.expr), ranges);
    narrowed.require(model, dist.expr, &Domain::defined(union), &mut work)
}

impl First {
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
            DistItem::Default { weight } => (weight, None),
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

/// The variables that each of the distributions is drawn with, and the others, of
/// the `variables` of their component: those that narrowing leaves connected to what
/// a distribution reads. `Err`: the second of two distributions that share some.
pub(crate) fn separate(
    model: &Model,
    dists: &[(ConstraintId, &Distribution)],
    narrowed: &Narrowed,
    states: &[Value],
    variables: Vec<Expr>,
) -> Result<(Vec<Vec<Expr>>, Vec<Expr>), ConstraintId> {
    match dists {
        [] => return Ok((Vec::new(), variables)),
        [_] => return Ok((vec![variables], Vec::new())),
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
    let mut roots = Vec::with_capacity(read.len());
    for (&(id, _), first) in dists.iter().zip(read) {
        let root = sets.find(first);
        if roots.contains(&root) {
            return Err(id);
        }
        roots.push(root);
    }
    let mut own = vec![Vec::new(); dists.len()];
    let mut rest = Vec::new();
    for variable in variables {
        let root = sets.find(variable.index());
        match roots.iter().position(|&each| each == root) {
            Some(at) => own[at].push(variable),
            None => rest.push(variable),
        }
    }
    Ok((own, rest))
}

/// The most combinations of values that [`refuted`] tries.
const ENUMERATED: u64 = 1 << 10;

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
    if buffer.len() < model.nodes().len() {
        buffer.resize(model.nodes().len(), None);
    }
    let (_, groups) = narrowed.remaining(model, variables);
    let unsettled = groups.iter().filter(|group| !group.unsettled.is_empty());
    unsettled.into_iter().any(|group| {
        let values = |variable: Expr| &narrowed.domain(variable).values;
        let size = group.variables.iter().try_fold(1u64, |size, &variable| {
            let count = u64::try_from(values(variable).count()).ok()?;
            size.checked_mul(count).filter(|&size| size <= ENUMERATED)
        });
        let Some(size) = size else {
            return false;
        };
        for &expr in &group.evaluated {
            let node = model.node(expr);
            let value_of = |operand: Expr| narrowed.decided(operand).flatten();
            for operand in node.relevant_operands(value_of) {
                if let Some(value) = narrowed.decided(operand) {
                    buffer[operand.index()] = value;
                }
            }
        }
        (0..size).all(|number| {
            work.spend(1 + group.evaluated.len() as u64 / 16);
            let mut number = number;
            for &variable in &group.variables {
                let values = values(variable);
                // At most `ENUMERATED`, as the product of all of them is.
                let count = values.count() as u64;
                buffer[variable.index()] = Some(values.nth(number % count));
                number /= count;
            }
            // Ascending, so that each operand is there before what reads it.
            !group.evaluated.iter().all(|&expr| {
                let operand = |operand: Expr| (model.width(operand), buffer[operand.index()]);
                let result = evaluate(model.node(expr), model.width(expr), &[], operand);
                buffer[expr.index()] = result;
                let checked = group
                    .unsettled
                    .binary_search_by_key(&expr.index(), |e| e.index());
                checked.is_err() || narrowed.domain(expr).contains(result)
            })
        })
    })
}

#[cfg(test)]
mod tests;
