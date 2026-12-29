// SPDX-License-Identifier: MIT

//! Weighted distributions, `dist` (18.5.3): what a call chooses by before it draws
//! the other variables.
//!
//! An item is chosen with a probability proportional to its weight, among the items
//! that some solution matches, then a value of the expression among those of the
//! item, all equally likely, then the rest uniformly. So an item keeps its whole
//! weight while one of its values is possible, and a value that two items match has
//! the shares of both.

use std::collections::HashSet;

use crate::budget::Budget;
use crate::evaluate::evaluate;
use crate::model::{ConstraintId, DistItem, Distribution, Expr, Model, Node};
use crate::narrow::{DisjointSets, Narrowed};
use crate::plan::weight::Weight;
use crate::request::Value;

/// A component with a distribution, narrowed, and nothing of it drawn.
pub(crate) struct Pending {
    pub(crate) narrowed: Narrowed,
    /// The random variables of the component, ascending.
    pub(crate) variables: Vec<Expr>,
    /// What the weights are on.
    pub(crate) expr: Expr,
    /// For each item with a weight above 0: what says that the expression matches
    /// it, and what it weighs.
    pub(crate) items: Vec<(Expr, Weight)>,
}

impl Pending {
    /// The distribution `dist` with the weights and bounds that `values` has.
    pub(crate) fn new(
        model: &Model,
        dist: &Distribution,
        values: &[Value],
        narrowed: Narrowed,
        variables: Vec<Expr>,
    ) -> Pending {
        let known = |expr: Expr| match values[expr.index()] {
            Value::Known(value) => value,
            Value::Random | Value::Error => unreachable!("settling requires it known"),
        };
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
            let weight = u128::from(known(weight));
            if weight == 0 {
                return None;
            }
            let mut total = Weight::ONE.times(weight);
            if let Some((low, high)) = range {
                // A weight per value counts every value of the range, also those
                // that other constraints leave out. An empty range never matches.
                let mask = model.width(low).max_value();
                let size = u128::from(known(high).wrapping_sub(known(low)) & mask) + 1;
                total = total.times(size);
            }
            Some((matches, total))
        });
        Pending {
            narrowed,
            variables,
            expr: dist.expr,
            items: weighed.collect(),
        }
    }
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
        let random = |expr: &Expr| states[expr.index()] == Value::Random;
        let mut pending: Vec<Expr> = dist.parts().filter(random).collect();
        let mut seen = HashSet::new();
        let mut first = None;
        while let Some(expr) = pending.pop() {
            if !seen.insert(expr.index()) {
                continue;
            }
            if let Node::Variable(_) = model.node(expr) {
                sets.join(expr.index(), *first.get_or_insert(expr.index()));
            }
            pending.extend(model.node(expr).operands().filter(random));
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
