// SPDX-License-Identifier: MIT

//! Guided draws: values for a group whose exact tries have used up the work of the
//! call. The distribution is only near the one asked for, so a call that takes such a
//! draw is approximate.
//!
//! A *descent* takes the undecided variable with the fewest values, makes a choice
//! about it, narrows, and goes on until every variable has a value. At a dead end it
//! is given up, never backed up, as that would change which values the earlier choices
//! lead to. A descent that ends has made choices with the probability `1 / w`, where
//! `w` is the product of the numbers of options that they were made among. So of
//! several such *candidates*, one taken with probability in proportion to its `w`
//! stands for the solutions more nearly evenly, the more candidates there are.
//!
//! A choice is first a value, each of the variable's equally likely. Where values of
//! one variable after the other run into dead ends, as when regions are placed that
//! must not overlap, a choice is instead a half of the variable's set. That puts off
//! settling on a value until narrowing has had its say about the other variables.

use smallvec::SmallVec;

use crate::budget::{Budget, GUIDED_CANDIDATES, GUIDED_LIMIT};
use crate::model::{Expr, Model};
use crate::narrow::Narrowed;
use crate::plan::weight::Weight;
use crate::random::Choose;
use crate::rules::Domain;
use crate::set::Set;

/// The descents in a row that have to fail before the first ends for choices to be
/// of halves: two, as one can fail by an unlucky value, and a problem where values
/// mostly fail would otherwise spend what it may on them.
const VALUE_DESCENTS: u32 = 2;

/// What a descent chooses of a variable.
#[derive(Clone, Copy, Debug)]
enum Choice {
    Value,
    Half,
}

/// A narrowing of `state` in which each of `variables` has one value, or `None` if no
/// descent ends before the budget is spent. `variables` are those of one group of
/// `state`, and each value is a solution of it.
///
/// Candidates are collected until [`GUIDED_LIMIT`] units of the budget are spent, and
/// while there is none until all of it is. A descent by halves takes many narrowings,
/// so the first that ends is taken.
pub(crate) fn draw(
    model: &Model,
    state: &Narrowed,
    variables: &[Expr],
    budget: &mut Budget,
    choose: &mut impl Choose,
) -> Option<Narrowed> {
    let mut candidates = SmallVec::<[(Narrowed, Weight); 16]>::new();
    let enough = budget.used().saturating_add(GUIDED_LIMIT);
    let mut kind = Choice::Value;
    let mut failed = 0;
    while candidates.len() < GUIDED_CANDIDATES && !budget.is_spent() {
        if !candidates.is_empty() && (matches!(kind, Choice::Half) || budget.used() >= enough) {
            break;
        }
        match descend(model, state, variables, kind, budget, choose) {
            Some(candidate) => candidates.push(candidate),
            None => failed += 1,
        }
        if candidates.is_empty() && failed >= VALUE_DESCENTS {
            kind = Choice::Half;
        }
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
    kind: Choice,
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
        let width = model.width(variable);
        let count = values.count();
        let options = match kind {
            Choice::Value => count,
            Choice::Half => 2,
        };
        weight = weight.times(options);
        let option = u128::from(choose.below(options));
        // The members with these numbers, counted from the least.
        let from = (option * count / options) as u64;
        let to = ((option + 1) * count / options - 1) as u64;
        let range = Set::range(width, values.nth(from), values.nth(to));
        let chosen = Domain::defined(values.intersect(&range));
        next.require(model, variable, &chosen, budget)?;
    }
}

#[cfg(test)]
mod tests;
