// SPDX-License-Identifier: MIT

//! The final search for any solution of a step: depth first, halving the set of [the
//! most constrained variable](Stuck::most_constrained), either half first. It backs
//! up from dead ends and has no limit, so it ends with a solution or, having gone
//! through everything, with the proof that there is none.
//!
//! It ends because every level halves the set of one variable, whatever narrowing
//! does beyond that, and no two ways through the levels lead to the same values. It
//! keeps one narrowing and, for each level, what the level changed, so its memory
//! grows with the depth and not with the time.

use super::Stuck;
use crate::budget::Budget;
use crate::model::Expr;
use crate::narrow::{Changes, Narrowed};
use crate::random::Choose;
use crate::rules::Domain;
use crate::set::Set;

/// One halving on the way to the state at hand.
struct Level {
    /// What taking the half changed.
    changes: Changes,
    variable: Expr,
    /// The other half, if it is still to be taken.
    other: Option<Domain>,
}

/// Writes into `solution` a solution of the step, random though with no particular
/// distribution. `false`: proved, there is none.
pub(super) fn search(stuck: &mut Stuck, choose: &mut impl Choose, solution: &mut [u64]) -> bool {
    // Nothing limits it. Each narrowing has its own bound, after which it just knows
    // less.
    let mut work = Budget::default();
    let mut state = stuck.state.clone();
    let mut levels: Vec<Level> = Vec::new();
    loop {
        if let Some(variable) = stuck.most_constrained(&state, &mut work) {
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
            let [first, second] = halves;
            let entered = enter(
                stuck,
                &mut state,
                variable,
                &first,
                Some(second.clone()),
                &mut work,
            )
            .or_else(|| enter(stuck, &mut state, variable, &second, None, &mut work));
            if let Some(level) = entered {
                levels.push(level);
                continue;
            }
        } else if stuck.solved(&state, solution) {
            return true;
        }
        // A dead end: back to the latest level with a half still to be taken.
        loop {
            let Some(level) = levels.pop() else {
                return false;
            };
            state.revert(level.changes);
            let next = level
                .other
                .and_then(|half| enter(stuck, &mut state, level.variable, &half, None, &mut work));
            if let Some(next) = next {
                levels.push(next);
                break;
            }
        }
    }
}

/// Narrows `state` to the `half` of the set of `variable`, unless that leaves no
/// solution, and then `state` stays as it was.
fn enter(
    stuck: &Stuck,
    state: &mut Narrowed,
    variable: Expr,
    half: &Domain,
    other: Option<Domain>,
    work: &mut Budget,
) -> Option<Level> {
    // Copying the sets takes time in proportion to them.
    work.spend(state.len() as u64);
    let before = state.clone();
    if state.require(stuck.model, variable, half, work).is_none() {
        *state = before;
        return None;
    }
    Some(Level {
        changes: state.changes_since(&before),
        variable,
        other,
    })
}
