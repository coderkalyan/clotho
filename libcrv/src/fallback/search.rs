// SPDX-License-Identifier: MIT

//! The final search for any solution of a step: depth first, halving the set of [the
//! most constrained variable](Stuck::most_constrained), either half first. It backs
//! up from dead ends, so that going through everything without a solution proves
//! that there is none.
//!
//! The first descent runs to its end. From the first dead end on, the work is bounded,
//! by the [cost of a whole descent of the step](after_dead_ends).

use super::Stuck;
use crate::budget::{Budget, after_dead_ends};
use crate::random::Choose;
use crate::rules::Domain;
use crate::set::Set;

#[derive(Debug)]
pub(super) enum Found {
    /// The solution is written.
    Solution,
    /// Proved: there is none.
    NoSolution,
    /// The work after dead ends reached its limit first.
    Unknown,
}

/// Writes into `solution` a solution of the step, random though with no particular
/// distribution.
pub(super) fn search(stuck: &mut Stuck, choose: &mut impl Choose, solution: &mut [u64]) -> Found {
    let size = stuck.state.len() as u64;
    // A descent halves the set of each variable down to one value, and each time goes
    // over the sets of the group.
    let variables = stuck.group.variables.iter();
    let halvings: u64 = variables
        .map(|&v| u64::from(stuck.model.width(v).bits()))
        .sum();
    let limit = after_dead_ends(halvings.saturating_mul(size));
    let mut work = Budget::default();
    // The work done when the first dead end was come to.
    let mut dead = None;
    // The boxes not yet looked into, the next one last.
    let mut pending = vec![stuck.state.clone()];
    while let Some(state) = pending.pop() {
        if dead.is_some_and(|at| work.used() - at >= limit) {
            return Found::Unknown;
        }
        let Some(variable) = stuck.most_constrained(&state, &mut work) else {
            if stuck.solved(&state, solution) {
                return Found::Solution;
            }
            dead.get_or_insert(work.used());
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
        let before = pending.len();
        for half in halves {
            work.spend(size);
            let mut next = state.clone();
            if next
                .require(stuck.model, variable, &half, &mut work)
                .is_some()
            {
                pending.push(next);
            }
        }
        if pending.len() == before {
            dead.get_or_insert(work.used());
        }
    }
    Found::NoSolution
}
