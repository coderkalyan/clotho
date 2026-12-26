// SPDX-License-Identifier: MIT

//! Weighted distributions, `dist` (18.5.3).
//!
//! That the expression is in one of the items with a weight above 0 is an ordinary
//! constraint, which the builder makes of nodes like any other. What is here is the
//! rest: how likely each value is. In a call, a distribution chooses an item with a
//! probability proportional to the item's weight, among the items with a value that
//! some solution has, then one of those values of the item, all equally likely, and
//! then the other variables are drawn uniformly. So an item keeps its whole weight
//! while any of its values is possible and shares it evenly among those.
//!
//! A condition, a bound or a weight may depend on random variables. That puts no
//! order on them: they get the values they have in a solution drawn without the
//! distributions, and the distribution weighs for those. So weights change neither
//! how often a condition holds nor how likely a weight is. Where an ordering has
//! them solved after the expression, the distribution only says which values are
//! legal, unless the value of the expression fixes them.

use crate::evaluate::evaluate;
use crate::model::{ConstraintId, Expr, Model, Node};
use crate::request::{Request, Value};
use crate::set::{Range, gaps};
use crate::settle::InvalidConstraint;
use crate::width::Width;

/// One distribution of a call whose expression depends on random variables.
#[derive(Clone, Debug)]
pub(crate) struct Choice {
    /// The constraint of the distribution.
    pub(crate) constraint: ConstraintId,
    /// What the weights are on.
    pub(crate) expr: Expr,
    /// What has to have a value before the weights can act: first the condition, if
    /// `guarded`, then the weights and bounds that depend on random variables.
    pub(crate) inputs: Vec<Expr>,
    pub(crate) guarded: bool,
    /// The items with a weight above 0, unless some depend on random variables.
    pub(crate) items: Option<Vec<Item>>,
    /// The numbers of the random variables that `expr` is computed from, ascending.
    pub(crate) variables: Vec<usize>,
    /// The numbers of the random variables that `inputs` are computed from,
    /// ascending.
    pub(crate) input_variables: Vec<usize>,
}

impl Choice {
    /// The condition under which the weights apply, if it depends on random variables.
    pub(crate) fn guard(&self) -> Option<Expr> {
        self.guarded.then(|| self.inputs[0])
    }

    /// The weights and bounds that depend on random variables.
    pub(crate) fn random(&self) -> &[Expr] {
        &self.inputs[usize::from(self.guarded)..]
    }
}

#[derive(Clone, Debug)]
pub(crate) struct Item {
    /// The values, ascending and disjoint; never empty.
    pub(crate) ranges: Vec<Range>,
    pub(crate) weight: u128,
}

/// Those of the distributions at the positions `dists` of [`Model::dists`] that apply
/// in a call, given the value of each expression from settling, and whether weights
/// had to be rounded. The error is a distribution
/// whose weights or bounds are an error.
pub(crate) fn choices(
    model: &Model,
    request: Request,
    dists: &[usize],
    values: &[Value],
    dropped: &[bool],
) -> Result<(Vec<Choice>, bool), InvalidConstraint> {
    let mut choices = Vec::new();
    let mut rounded = false;
    for dist in dists.iter().map(|&at| &model.dists()[at]) {
        if dropped[dist.constraint.index()] {
            continue;
        }
        let guard = match dist.guard.map(|guard| (guard, values[guard.index()])) {
            Some((_, Value::Known(0))) => continue,
            // An error here is one of the constraint itself.
            Some((guard, Value::Random)) => Some(guard),
            Some(_) | None => None,
        };
        // A value that the call has already is only tested for membership.
        if values[dist.expr.index()] != Value::Random {
            continue;
        }
        let parts = dist.items.iter().flat_map(|item| {
            let (low, high) = item.bounds.unzip();
            [Some(item.weight), low, high].into_iter().flatten()
        });
        let mut random = Vec::new();
        for part in parts {
            match values[part.index()] {
                Value::Error => unreachable!("settling finds it"),
                Value::Random => random.push(part),
                Value::Known(_) => {}
            }
        }
        let mut weights = None;
        if random.is_empty() {
            let known = |expr: Expr| match values[expr.index()] {
                Value::Known(value) => value,
                Value::Random | Value::Error => unreachable!("all are known"),
            };
            let mut known_items = items(model, dist.constraint, known);
            rounded |= round(&mut known_items);
            weights = Some(known_items);
        }
        let below = |exprs: &[Expr]| {
            let mut variables = variables_below(model, exprs);
            variables.retain(|&number| request.values[number] == Value::Random);
            variables
        };
        let variables = below(&[dist.expr]);
        let inputs: Vec<Expr> = guard.into_iter().chain(random).collect();
        let input_variables = below(&inputs);
        choices.push(Choice {
            constraint: dist.constraint,
            expr: dist.expr,
            inputs,
            guarded: guard.is_some(),
            items: weights,
            variables,
            input_variables,
        });
    }
    Ok((choices, rounded))
}

/// The items of the distribution of a constraint that have a weight above 0, given
/// the value of each weight and bound.
pub(crate) fn items(model: &Model, id: ConstraintId, value: impl Fn(Expr) -> u64) -> Vec<Item> {
    let dist = model.dist(id);
    let width = model.width(dist.expr);
    let mut items = Vec::new();
    let mut listed = Vec::new();
    let mut default = None;
    for item in &dist.items {
        // Unsigned at the width of the weight, whatever its type was (18.5.3).
        let weight = u128::from(value(item.weight));
        let Some((low, high)) = item.bounds else {
            default = Some(weight);
            continue;
        };
        let ranges = bit_ranges(width, dist.signed, value(low), value(high));
        listed.extend_from_slice(&ranges);
        let size: u128 = ranges.iter().map(|r| u128::from(r.high - r.low) + 1).sum();
        // A weight per value counts every value of the range, also those that other
        // constraints leave out. The product has at most 64 + 65 bits.
        let weight = if item.per_value {
            weight.saturating_mul(size)
        } else {
            weight
        };
        if weight > 0 && !ranges.is_empty() {
            items.push(Item { ranges, weight });
        }
    }
    if let Some(weight) = default.filter(|&weight| weight > 0) {
        listed.sort_unstable_by_key(|range| range.low);
        let mut joined: Vec<Range> = Vec::with_capacity(listed.len());
        for range in listed {
            match joined.last_mut() {
                Some(last) if range.low <= last.high.saturating_add(1) => {
                    last.high = last.high.max(range.high);
                }
                _ => joined.push(range),
            }
        }
        let ranges: Vec<Range> = gaps(&joined, width.max_value()).collect();
        if !ranges.is_empty() {
            items.push(Item { ranges, weight });
        }
    }
    items
}

/// The values from `low` to `high` as ascending ranges of bit patterns; with
/// `signed`, both are two's complement numbers.
pub(crate) fn bit_ranges(width: Width, signed: bool, low: u64, high: u64) -> Vec<Range> {
    let max = width.max_value();
    let sign = if signed { max ^ (max >> 1) } else { 0 };
    // Flipping the sign bit turns signed order into unsigned order.
    if low ^ sign > high ^ sign {
        Vec::new()
    } else if low <= high {
        vec![Range { low, high }]
    } else {
        // Only a signed range that crosses 0 is left.
        vec![Range { low: 0, high }, Range { low, high: max }]
    }
}

/// Halves the weights until their sum fits 128 bits; a weight above 0 stays so.
pub(crate) fn round(items: &mut [Item]) -> bool {
    let fits = |items: &[Item]| {
        items
            .iter()
            .try_fold(0u128, |sum, item| sum.checked_add(item.weight))
            .is_some()
    };
    let mut rounded = false;
    while !fits(items) {
        rounded = true;
        for item in &mut *items {
            item.weight = (item.weight / 2).max(1);
        }
    }
    rounded
}

pub(crate) fn variables_below(model: &Model, exprs: &[Expr]) -> Vec<usize> {
    let mut seen = vec![false; exprs.iter().map(|e| e.index() + 1).max().unwrap_or(0)];
    let mut pending = exprs.to_vec();
    let mut variables = Vec::new();
    while let Some(expr) = pending.pop() {
        if std::mem::replace(&mut seen[expr.index()], true) {
            continue;
        }
        match model.node(expr) {
            Node::Variable(number) => variables.push(*number),
            node => pending.extend(node.operands()),
        }
    }
    variables.sort_unstable();
    variables
}

/// The value of `expr` when the variables have the values of `solution`, except for
/// the expressions of which `decided` has it.
pub(crate) fn value_with(
    model: &Model,
    expr: Expr,
    solution: &[u64],
    decided: impl Fn(Expr) -> Option<Option<u64>>,
) -> Option<u64> {
    let mut results: Vec<Option<u64>> = Vec::with_capacity(expr.index() + 1);
    for (node, width) in &model.nodes()[..=expr.index()] {
        let operand = |e: Expr| (model.width(e), results[e.index()]);
        let each = model.expression(results.len());
        let result = decided(each).unwrap_or_else(|| evaluate(node, *width, solution, operand));
        results.push(result);
    }
    results[expr.index()]
}

/// [`value_with`] where nothing is decided already.
#[cfg(test)]
pub(crate) fn value_of(model: &Model, expr: Expr, solution: &[u64]) -> Option<u64> {
    value_with(model, expr, solution, |_| None)
}

#[cfg(test)]
mod tests;
