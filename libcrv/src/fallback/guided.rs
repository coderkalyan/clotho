// SPDX-License-Identifier: MIT

//! Guided draws: the variables of a step are given values one after the other.
//!
//! An attempt takes [the most constrained variable](Stuck::most_constrained), draws
//! one of the values left to it, each equally likely, narrows, and goes on until
//! every variable has a value. At a dead end it is discarded and the next one starts
//! again: going back instead would change how likely the values before it are. An
//! attempt that ends has made its choices with the probability `1 / w`, where `w` is
//! the product of the numbers of values that they were made among. One of several
//! such results, taken with a probability in proportion to its `w`, stands for the
//! solutions more evenly than the first, the more so the more there are.

use super::Stuck;
use crate::budget::Budget;
use crate::plan::number;
use crate::plan::weight::Weight;
use crate::random::Choose;
use crate::rules::Domain;

/// The results of which one is taken.
pub(super) const RESULTS: usize = 16;

/// Writes into `solution` the values of one of up to `results` results. There is at
/// least one attempt, and each runs to its end; `budget` says only whether another
/// starts. `false`: no attempt ended with values.
pub(super) fn draw(
    stuck: &mut Stuck,
    results: usize,
    budget: &mut Budget,
    choose: &mut impl Choose,
    solution: &mut [u64],
) -> bool {
    let mut found: Vec<(Vec<u64>, Weight)> = Vec::with_capacity(results);
    loop {
        let mut work = Budget::default();
        if let Some(weight) = attempt(stuck, &mut work, choose, solution) {
            let variables = stuck.group.variables.iter();
            let values = variables.map(|&variable| solution[number(stuck.model, variable)]);
            found.push((values.collect(), weight));
        }
        budget.spend(work.used());
        if found.len() >= results || budget.is_spent() {
            break;
        }
    }
    let Some(top) = found.iter().map(|&(_, weight)| weight).max() else {
        return false;
    };
    let units = |weight: Weight| u128::from(weight.units(top.exponent()));
    let total = found.iter().map(|&(_, weight)| units(weight)).sum();
    let mut unit = choose.below_wide(total);
    for (values, weight) in found {
        if unit < units(weight) {
            for (&variable, value) in stuck.group.variables.iter().zip(values) {
                solution[number(stuck.model, variable)] = value;
            }
            break;
        }
        unit -= units(weight);
    }
    true
}

/// One attempt: its `w`, with its values in `solution`, or `None` at a dead end. Its
/// work is spent from `work`, which has no limit.
fn attempt(
    stuck: &mut Stuck,
    work: &mut Budget,
    choose: &mut impl Choose,
    solution: &mut [u64],
) -> Option<Weight> {
    // Copying the sets takes time in proportion to them.
    work.spend(stuck.state.len() as u64);
    let mut state = stuck.state.clone();
    let mut weight = Weight::ONE;
    while let Some(variable) = stuck.most_constrained(&state, stuck.first, work) {
        let values = &state.domain(variable).values;
        let count = values.count();
        // The choices of a later step do not weigh those of this one.
        if stuck.first.is_empty() || super::among(stuck.first, variable) {
            weight = weight.times(count);
        }
        let value = Some(values.nth(choose.below(count)));
        let only = Domain::only(stuck.model.width(variable), value);
        state.require(stuck.model, variable, &only, work)?;
    }
    stuck.solved(&state, solution).then_some(weight)
}
