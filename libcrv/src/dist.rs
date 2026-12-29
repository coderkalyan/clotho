// SPDX-License-Identifier: MIT

//! Weighted distributions, `dist` (18.5.3): what a call chooses by before it draws
//! the other variables.
//!
//! An item is chosen with a probability proportional to its weight, among the items
//! that some solution matches, then a value of the expression among those of the
//! item, all equally likely, then the rest uniformly. So an item keeps its whole
//! weight while one of its values is possible, and a value that two items match has
//! the shares of both.

use crate::model::{DistItem, Distribution, Expr, Model};
use crate::narrow::Narrowed;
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
            let (weight, each) = match *item {
                DistItem::Matching { weight, each, .. } => (weight, each),
                DistItem::Default { weight } => (weight, None),
            };
            // Unsigned at the width of the weight, whatever its type was.
            let weight = u128::from(known(weight));
            if weight == 0 {
                return None;
            }
            let mut total = Weight::ONE.times(weight);
            if let Some((low, high)) = each {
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

#[cfg(test)]
mod tests;
