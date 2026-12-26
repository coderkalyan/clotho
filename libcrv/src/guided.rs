// SPDX-License-Identifier: MIT

//! Guided draws: values for a group whose exact tries have used up the work of the
//! call. The distribution is only near the one asked for, so a call that takes such a
//! draw is approximate.
//!
//! A *descent* takes the undecided variable with the fewest values, gives it one of
//! them, each equally likely, narrows, and goes on until every variable has a value.
//! At a dead end it is given up, never backed up, as that would change which values
//! the earlier choices lead to. A descent that ends has made choices with the
//! probability `1 / w`, where `w` is the product of the numbers of values that they
//! were made among. So of several such *candidates*, one taken with probability in
//! proportion to its `w` stands for the solutions more nearly evenly, the more
//! candidates there are.

use smallvec::SmallVec;

use crate::budget::{Budget, GUIDED_CANDIDATES};
use crate::draw::split::Weight;
use crate::model::{Expr, Model};
use crate::narrow::Narrowed;
use crate::random::Choose;
use crate::rules::Domain;
use crate::set::Set;

/// A narrowing of `state` in which each of `variables` has one value, or `None` if no
/// descent ends before the budget is spent. `variables` are those of one group of
/// `state`, and each value is a solution of it.
pub(crate) fn draw(
    model: &Model,
    state: &Narrowed,
    variables: &[Expr],
    budget: &mut Budget,
    choose: &mut impl Choose,
) -> Option<Narrowed> {
    let mut candidates = SmallVec::<[(Narrowed, Weight); 16]>::new();
    while candidates.len() < GUIDED_CANDIDATES && !budget.is_spent() {
        candidates.extend(descend(model, state, variables, budget, choose));
    }
    let top = candidates.iter().map(|(_, weight)| *weight).max()?;
    // Each weight in units of the largest one's exponent, rounded up.
    let units = |weight: Weight| weight.units_at(top);
    let total: u128 = candidates.iter().map(|&(_, weight)| units(weight)).sum();
    let mut unit = choose.below_wide(total);
    let taken = candidates.iter().position(|&(_, weight)| {
        let found = unit < units(weight);
        if !found {
            unit -= units(weight);
        }
        found
    });
    Some(
        candidates
            .swap_remove(taken.expect("a unit below the total"))
            .0,
    )
}

/// One descent, and its `w`.
fn descend(
    model: &Model,
    state: &Narrowed,
    variables: &[Expr],
    budget: &mut Budget,
    choose: &mut impl Choose,
) -> Option<(Narrowed, Weight)> {
    // Copying the domains takes time in proportion to them.
    budget.spend(state.len() as u64);
    let mut next = state.clone();
    let mut weight = Weight::ONE;
    loop {
        let open = variables
            .iter()
            .copied()
            .filter(|&variable| next.decided(variable).is_none())
            .min_by_key(|&variable| (next.domain(variable).values.count(), variable.index()));
        let Some(variable) = open else {
            return Some((next, weight));
        };
        let values = &next.domain(variable).values;
        let count = values.count();
        weight = weight.times(count);
        let value = values.nth(choose.below(count));
        let only = Domain::defined(Set::single(model.width(variable), value));
        next.require(model, variable, &only, budget)?;
    }
}

#[cfg(test)]
mod tests;
