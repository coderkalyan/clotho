// SPDX-License-Identifier: MIT

//! The final search for any solution of a step: depth first, halving the set of [the
//! most constrained variable](Stuck::most_constrained), either half first. It backs
//! up from dead ends, so that going through everything without a solution proves
//! that there is none.

use super::Stuck;
use crate::budget::Budget;
use crate::random::Choose;
use crate::rules::Domain;
use crate::set::Set;

#[derive(Debug)]
pub(super) enum Found {
    /// The solution is written.
    Solution,
    /// Proved: there is none.
    NoSolution,
    /// The budget ran out first.
    Unknown,
}

/// Writes into `solution` a solution of the step, random though with no particular
/// distribution.
pub(super) fn search(
    stuck: &mut Stuck,
    budget: &mut Budget,
    choose: &mut impl Choose,
    solution: &mut [u64],
) -> Found {
    let size = stuck.state.len() as u64;
    // The boxes not yet looked into, the next one last.
    let mut pending = vec![stuck.state.clone()];
    while let Some(state) = pending.pop() {
        if budget.is_spent() {
            return Found::Unknown;
        }
        let Some(variable) = stuck.most_constrained(&state, budget) else {
            if stuck.solved(&state, solution) {
                return Found::Solution;
            }
            continue;
        };
        let set = &state.domain(variable).values;
        let width = stuck.model.width(variable);
        let half = set.count() / 2;
        let member = |index: u128| set.nth(index as u64);
        let mut halves = [(0, half - 1), (half, set.count() - 1)].map(|(from, to)| {
            Domain::defined(set.intersect(&Set::range(width, member(from), member(to))))
        });
        if choose.below(2) == 1 {
            halves.reverse();
        }
        for half in halves {
            budget.spend(size);
            let mut next = state.clone();
            if next.require(stuck.model, variable, &half, budget).is_some() {
                pending.push(next);
            }
        }
    }
    Found::NoSolution
}
