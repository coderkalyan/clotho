// SPDX-License-Identifier: MIT

//! Whether a narrowed problem has a solution, the one test there is for it.
//!
//! Narrowing by one more requirement is [`Narrowed::require`]; the search starts
//! from what that leaves. For each group with something to check it first gives the
//! variables, one after the other, the least value they have left, then tries a few
//! draws with random words of a fixed seed, and then restricts one variable to each
//! half of its set in turn. So the answer depends only on the problem and the budget,
//! and "there is none" is a proof.
//!
//! A search for a solution to return takes the words of the call instead: each value
//! and the half that comes first are random, so that calls do not all return one
//! solution.

use crate::budget::Budget;
use crate::draw::Plan;
use crate::model::{Expr, Model};
use crate::narrow::{Group, Narrowed};
use crate::random::{Choose, SplitMix64, Uniform};
use crate::rules::Domain;
use crate::set::Set;

/// The draws of a group that are tried before halving starts.
const TRIES: u32 = 4;

/// What a search found.
pub(crate) enum Found {
    /// A narrowing in which nothing is left to check of the variables searched: any
    /// value of each of its set, taken one after the other, gives a solution, the
    /// values of [`value`] among them.
    Solution(Narrowed),
    /// Proved: there is no solution.
    None,
    /// The budget ran out first.
    Unknown,
}

/// The value that a solution has for `variable`.
pub(crate) fn value(found: &Narrowed, variable: Expr) -> u64 {
    let only = found.decided(variable).flatten();
    only.unwrap_or_else(|| {
        let least = found.domain(variable).values.min();
        least.expect("a value")
    })
}

/// Whether the groups of `state` that are made of some of `variables`, which are
/// ascending and include every variable of a group that they include one of, have a
/// solution.
pub(crate) fn search(
    model: &Model,
    state: &Narrowed,
    variables: &[Expr],
    budget: &mut Budget,
) -> Found {
    find(model, state, variables, budget, true, &mut None)
}

/// The random words of a search that returns its solution, `None` for one that only
/// asks whether there is one.
type Words<'a> = Option<&'a mut dyn Choose>;

/// [`search`] for a solution that is random, though not with any distribution.
pub(crate) fn search_random(
    model: &Model,
    state: &Narrowed,
    variables: &[Expr],
    budget: &mut Budget,
    choose: &mut dyn Choose,
) -> Found {
    find(model, state, variables, budget, true, &mut Some(choose))
}

/// The groups of `narrowed` that are made of some of `variables`.
pub(crate) fn groups_of(model: &Model, narrowed: &Narrowed, variables: &[Expr]) -> Vec<Group> {
    let mut groups = narrowed.groups(model);
    keep_of(&mut groups, variables);
    groups
}

/// Keeps the groups that are made of some of `variables`.
pub(crate) fn keep_of(groups: &mut Vec<Group>, variables: &[Expr]) {
    groups.retain(|group| {
        let first = group.variables[0].index();
        variables
            .binary_search_by_key(&first, |v| v.index())
            .is_ok()
    });
}

fn find(
    model: &Model,
    state: &Narrowed,
    variables: &[Expr],
    budget: &mut Budget,
    draws: bool,
    words: &mut Words,
) -> Found {
    let mut found = state.clone();
    let mut unknown = false;
    for group in groups_of(model, state, variables) {
        if group.unsettled.is_empty() {
            continue;
        }
        if budget.is_spent() {
            return Found::Unknown;
        }
        if let Some(next) = one_by_one(model, &found, &group, budget, words) {
            found = next;
            continue;
        }
        if draws {
            match drawn(model, &found, &group, budget, words) {
                Found::Solution(next) => {
                    found = next;
                    continue;
                }
                Found::None => return Found::None,
                Found::Unknown => {}
            }
        }
        match halves(model, &found, &group, budget, words) {
            Found::Solution(next) => found = next,
            Found::None => return Found::None,
            Found::Unknown => unknown = true,
        }
    }
    if unknown {
        Found::Unknown
    } else {
        Found::Solution(found)
    }
}

/// `state` with each variable of `group` given, in turn, the least value it has
/// left, or a random one with `words`, if that ends in a solution. This finds one at
/// once where the constraints leave much room.
fn one_by_one(
    model: &Model,
    state: &Narrowed,
    group: &Group,
    budget: &mut Budget,
    words: &mut Words,
) -> Option<Narrowed> {
    let mut next = state.clone();
    for &variable in &group.variables {
        if next.decided(variable).is_some() {
            continue;
        }
        let values = &next.domain(variable).values;
        let value = match words {
            Some(choose) => Some(values.nth(choose.below(values.count()))),
            None => values.min(),
        };
        let only = Domain::only(model.width(variable), value);
        next.require(model, variable, &only, budget)?;
    }
    Some(next)
}

/// A few tries of the plan of `group`; `Unknown` if all of them miss.
fn drawn(
    model: &Model,
    state: &Narrowed,
    group: &Group,
    budget: &mut Budget,
    words: &mut Words,
) -> Found {
    let Some(plan) = Plan::new(model, state, group) else {
        return Found::None;
    };
    budget.spend(plan.build_cost());
    // A private stream, so that the answer is a property of the problem.
    let mut source = SplitMix64(0);
    let mut private = Uniform::new(&mut source);
    let choose: &mut dyn Choose = match words {
        Some(choose) => &mut **choose,
        None => &mut private,
    };
    let mut buffer = vec![None; model.nodes().len()];
    for _ in 0..TRIES {
        budget.spend(plan.cost());
        if plan.attempt(model, &mut buffer, &mut &mut *choose) {
            let mut next = state.clone();
            for (&variable, value) in plan.variables().iter().zip(plan.values(&buffer)) {
                let only = Domain::only(model.width(variable), Some(value));
                if next.require(model, variable, &only, budget).is_none() {
                    return Found::Unknown;
                }
            }
            return Found::Solution(next);
        }
    }
    Found::Unknown
}

/// Searches each half of the set of one variable of `group`, the one with the fewest
/// values.
fn halves(
    model: &Model,
    state: &Narrowed,
    group: &Group,
    budget: &mut Budget,
    words: &mut Words,
) -> Found {
    // The search itself costs something even where narrowing does nothing.
    budget.spend(1 + group.evaluated.len() as u64 / 16);
    let values = |v: Expr| &state.domain(v).values;
    let variable = *group
        .variables
        .iter()
        .filter(|&&v| values(v).count() > 1)
        .min_by_key(|&&v| values(v).count())
        .expect("an unsettled node has an operand with several values");
    let set = values(variable);
    let width = model.width(variable);
    let (low, high) = (set.min().expect("a value"), set.max().expect("a value"));
    let middle = low + (high - low) / 2;
    let mut unknown = false;
    let mut both = [(low, middle), (middle + 1, high)];
    if let Some(choose) = words
        && choose.below(2) == 1
    {
        both.reverse();
    }
    for (from, to) in both {
        let half = Domain::defined(set.intersect(&Set::range(width, from, to)));
        let mut next = state.clone();
        if next.require(model, variable, &half, budget).is_none() {
            continue;
        }
        match find(model, &next, &group.variables, budget, false, words) {
            Found::Solution(solution) => return Found::Solution(solution),
            Found::None => {}
            Found::Unknown => unknown = true,
        }
    }
    if unknown { Found::Unknown } else { Found::None }
}
