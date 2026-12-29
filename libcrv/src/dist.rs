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

use crate::evaluate::evaluate;
use crate::model::{ConstraintId, DistItem, Distribution, Expr, Model};
use crate::narrow::Narrowed;
use crate::plan::weight::Weight;
use crate::prepare::Ready;
use crate::request::Value;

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

/// The draw without the distribution, from which it takes what it reads. So weights
/// change neither how often a condition holds nor how likely a weight is.
pub(crate) struct First {
    pub(crate) ready: Ready,
    /// The random expressions that the condition, weights and bounds are computed
    /// from, themselves included, ascending.
    pub(crate) cone: Vec<Expr>,
}

impl First {
    /// The expressions of `cone` for the distribution `dist`.
    pub(crate) fn cone(model: &Model, dist: &Distribution, values: &[Value]) -> Vec<Expr> {
        let random = |expr: &Expr| values[expr.index()] == Value::Random;
        let mut pending: Vec<Expr> = dist.inputs().filter(random).collect();
        let mut cone = BTreeSet::new();
        while let Some(expr) = pending.pop() {
            if cone.insert(expr.index()) {
                pending.extend(model.node(expr).operands().filter(random));
            }
        }
        cone.into_iter()
            .map(|index| model.expression(index))
            .collect()
    }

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

#[cfg(test)]
mod tests;
