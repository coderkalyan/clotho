// SPDX-License-Identifier: MIT

//! Drawing a solution of one group of variables, all solutions equally likely
//! (18.5.9).
//!
//! - A *try* runs the steps of a [`Plan`]. A step that chooses takes one of the
//!   values it offers, each equally likely and independently of the other steps.
//!   With `U` the product of the numbers of values offered, each combination of
//!   choices comes out with probability `1 / U`.
//! - A variable is offered its narrowed set of values, or the part of that set in
//!   the lists of the `inside` expressions that have to hold. Narrowing loses no
//!   solution, and every solution satisfies those expressions.
//! - A variable is *computed* instead of chosen if a node that has to have one value
//!   determines it from other operands (see [`computed`]). It is a function of the
//!   chosen values, and in a solution it has the value that this function gives. So
//!   every solution is among the combinations, once: a solution's chosen values give
//!   back that solution. Were there a second value that gives the node its value, the
//!   solutions with that one could never come out.
//! - The try then accepts the combination exactly if it is a solution, which depends
//!   on the chosen values and nothing else: a computed value has to be one of the
//!   variable's values, and every check is made. So each solution comes out of a try
//!   with probability `1 / U`, where `U` counts the chosen variables only, and
//!   otherwise the try misses.
//! - Tries are independent and repeated until one does not miss. With `S` solutions
//!   and `m = 1 - S / U` the probability of a miss, a given solution is the result
//!   with probability `(1 + m + m^2 + ...) / U = 1 / S`.
//!
//! This would no longer hold if whether a try accepts depended on anything but its
//! drawn values; if a try reused the value of a variable from a try that missed; or if
//! drawing stopped early in a way that depends on which solution it would arrive at.
//! Ending a try at its first failed check is allowed, as that combination is no
//! solution. So is giving up after a number of tries, as the number of misses before
//! a solution says nothing about which solution follows.

mod computed;

use std::borrow::Cow;
use std::collections::{BTreeMap, VecDeque};
use std::ops::RangeInclusive;

use smallvec::{SmallVec, smallvec};

use self::computed::{Computation, Needs};
use crate::evaluate::evaluate;
use crate::model::{Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::random::Choose;
use crate::rules::{Domain, inverse};
use crate::set::Set;

/// Disjoint nonempty sets, each with the number of members in it and in those before
/// it.
type Parts = SmallVec<[(Set, u128); 1]>;

/// One step of a try. It writes the values of expressions into the buffer.
enum Step<'m> {
    /// Writes a variable: one of the members of `parts`, all equally likely.
    Draw { variable: Expr, parts: Parts },
    /// Writes a variable: the one value with which the computation's path gives its
    /// value. The try misses if the variable cannot have it.
    Compute {
        variable: Expr,
        parts: Parts,
        computation: Computation,
    },
    /// Writes an operator, applied to the values of its operands. With `check`, the
    /// try misses unless the result is one of its possibilities.
    Evaluate {
        expr: Expr,
        node: &'m Node,
        check: Option<Domain>,
    },
}

/// What one try of a group does.
///
/// A try works in a buffer with one value for each expression of the model, at its
/// [`Expr::index`], `None` if undefined. All plans of a model can share it.
pub(crate) struct Plan<'m> {
    model: &'m Model,
    variables: Vec<Expr>,
    /// In the order they run.
    steps: Vec<Step<'m>>,
    cost: u64,
}

impl<'m> Plan<'m> {
    /// The plan for `group`, one of `narrowed.groups(model)`. Writes into `buffer`
    /// the values that the steps read and no step writes. `None`: a variable has no
    /// value left, so there is no solution.
    pub(crate) fn new(
        model: &'m Model,
        narrowed: &Narrowed,
        group: &Group,
        buffer: &mut [Option<u64>],
    ) -> Option<Plan<'m>> {
        // A set holds a limited number of ranges, so membership in a longer list can
        // be left to check. Drawing from the list itself makes that check needless.
        let mut lists: BTreeMap<usize, Cow<[RangeInclusive<u64>]>> = BTreeMap::new();
        let mut listed = Vec::new();
        for &expr in &group.unsettled {
            if let Node::Inside { value, ranges } = model.node(expr)
                && let Node::Variable(_) = model.node(*value)
                && narrowed.decided(expr) == Some(Some(1))
            {
                lists
                    .entry(value.index())
                    .and_modify(|list| *list = Cow::Owned(overlap(list, ranges)))
                    .or_insert(Cow::Borrowed(ranges));
                listed.push(expr.index());
            }
        }
        // What a try writes: the variables and the nodes it evaluates, ascending.
        let mut items: Vec<Expr> = group.variables.clone();
        let evaluated = group.evaluated.iter().copied();
        // `group.unsettled` and so `listed` are ascending.
        items.extend(evaluated.filter(|expr| listed.binary_search(&expr.index()).is_err()));
        items.sort_unstable_by_key(|expr| expr.index());

        let mut choices = Vec::with_capacity(items.len());
        let mut needs = vec![Needs::new(); items.len()];
        let mut operands = 0;
        for (at, &expr) in items.iter().enumerate() {
            if let Node::Variable(_) = model.node(expr) {
                let list = lists.get(&expr.index()).map(|list| &**list);
                let parts = parts(&narrowed.domain(expr).values, list);
                if parts.is_empty() {
                    return None;
                }
                choices.push(Some(parts));
                continue;
            }
            choices.push(None);
            let relevant = model
                .node(expr)
                .relevant_operands(|operand| narrowed.decided(operand).flatten());
            for operand in relevant {
                operands += 1;
                match narrowed.decided(operand) {
                    // An operand with one possibility has it in every solution.
                    Some(value) => buffer[operand.index()] = value,
                    None => {
                        let found = items.binary_search_by_key(&operand.index(), |e| e.index());
                        needs[at].push(found.expect("an item"));
                    }
                }
            }
        }

        let starts: Vec<Expr> = group
            .unsettled
            .iter()
            .copied()
            .filter(|&expr| {
                listed.binary_search(&expr.index()).is_err()
                    && narrowed.decided(expr).flatten().is_some()
            })
            .collect();
        let count = |at: usize| choices[at].as_ref().map_or(0, count_of);
        let mut computations =
            computed::choose(model, narrowed, &items, &starts, count, &mut needs);

        // A step runs as soon as what it needs is there, so that a failed check
        // spares as much as possible; the next variable is drawn only when no other
        // step can run.
        let mut users = vec![Needs::new(); items.len()];
        let mut waiting = Vec::with_capacity(items.len());
        let mut ready = VecDeque::new();
        let mut draws = Vec::new();
        for (at, needed) in needs.iter().enumerate() {
            waiting.push(needed.len());
            for &operand in needed {
                users[operand].push(at);
            }
            if computations[at].is_none() && choices[at].is_some() {
                draws.push(at);
            } else if needed.is_empty() {
                ready.push_back(at);
            }
        }
        let mut draws = draws.into_iter();
        let mut steps = Vec::with_capacity(items.len());
        while let Some(at) = ready.pop_front().or_else(|| draws.next()) {
            let expr = items[at];
            steps.push(match (choices[at].take(), computations[at].take()) {
                (Some(parts), None) => Step::Draw {
                    variable: expr,
                    parts,
                },
                (Some(parts), Some(computation)) => {
                    operands += needs[at].len() + computation.path.len();
                    Step::Compute {
                        variable: expr,
                        parts,
                        computation,
                    }
                }
                (None, _) => {
                    let unsettled = &group.unsettled;
                    let unsettled =
                        unsettled.binary_search_by_key(&expr.index(), |each| each.index());
                    let check = unsettled.is_ok().then(|| narrowed.domain(expr).clone());
                    let node = model.node(expr);
                    Step::Evaluate { expr, node, check }
                }
            });
            for &user in &users[at] {
                waiting[user] -= 1;
                if waiting[user] == 0 {
                    ready.push_back(user);
                }
            }
        }
        debug_assert_eq!(steps.len(), items.len(), "what steps need has no cycle");
        Some(Plan {
            model,
            variables: group.variables.clone(),
            cost: 1 + (steps.len() + operands) as u64 / 16,
            steps,
        })
    }

    /// The variables of the group, in the order of [`values`](Self::values).
    pub(crate) fn variables(&self) -> &[Expr] {
        &self.variables
    }

    /// One try. `true`: [`values`](Self::values) is a solution of the group. `buffer`
    /// is the one the plan was made with.
    pub(crate) fn attempt(&self, buffer: &mut [Option<u64>], choose: &mut impl Choose) -> bool {
        for step in &self.steps {
            match step {
                Step::Draw { variable, parts } => {
                    let index = choose.below(count_of(parts));
                    let at = parts.partition_point(|&(_, end)| end <= u128::from(index));
                    // The members before this part are fewer than `index`.
                    let before = at.checked_sub(1).map_or(0, |last| parts[last].1 as u64);
                    buffer[variable.index()] = Some(parts[at].0.nth(index - before));
                }
                Step::Compute {
                    variable,
                    parts,
                    computation,
                } => {
                    let mut value = computation.value;
                    for &(expr, position) in &computation.path {
                        let operand =
                            |operand: Expr| (self.model.width(operand), buffer[operand.index()]);
                        let node = self.model.node(expr);
                        let Some(found) = inverse(node, position, value, operand) else {
                            return false;
                        };
                        value = found;
                    }
                    let at = parts.partition_point(|(set, _)| set.max() < Some(value));
                    if !parts.get(at).is_some_and(|(set, _)| set.contains(value)) {
                        return false;
                    }
                    buffer[variable.index()] = Some(value);
                }
                Step::Evaluate { expr, node, check } => {
                    let operand =
                        |operand: Expr| (self.model.width(operand), buffer[operand.index()]);
                    // Variables are drawn, so `evaluate` needs none.
                    let result = evaluate(node, self.model.width(*expr), &[], operand);
                    if check.as_ref().is_some_and(|check| !check.contains(result)) {
                        return false;
                    }
                    buffer[expr.index()] = result;
                }
            }
        }
        true
    }

    /// One value per variable of the group. Meaningful after a try that succeeded.
    pub(crate) fn values(&self, buffer: &[Option<u64>]) -> impl Iterator<Item = u64> {
        self.variables
            .iter()
            .map(|variable| buffer[variable.index()].expect("a variable has a value"))
    }

    /// What a try counts as work: 1, plus 1 for every 16 steps and operands. It is the
    /// same for every try, whatever the outcome.
    pub(crate) fn cost(&self) -> u64 {
        self.cost
    }

    /// The number of variables that a try computes.
    #[cfg(test)]
    pub(crate) fn computed(&self) -> usize {
        let computes = |step: &&Step| matches!(step, Step::Compute { .. });
        self.steps.iter().filter(computes).count()
    }

    /// `U`, the product of the numbers of values that the steps choose from, or `None`
    /// if it does not fit: each solution comes out of a try with probability `1 / U`.
    #[cfg(test)]
    pub(crate) fn bound(&self) -> Option<u128> {
        self.steps
            .iter()
            .try_fold(1u128, |product, step| match step {
                Step::Draw { parts, .. } => product.checked_mul(count_of(parts)),
                Step::Compute { .. } | Step::Evaluate { .. } => Some(product),
            })
    }
}

/// The number of members of all `parts`, which are not empty.
fn count_of(parts: &Parts) -> u128 {
    parts.last().expect("a value").1
}

/// The values that are in both lists of ranges, each ascending and disjoint.
fn overlap(
    first: &[RangeInclusive<u64>],
    second: &[RangeInclusive<u64>],
) -> Vec<RangeInclusive<u64>> {
    let (mut i, mut j) = (0, 0);
    let mut common = Vec::new();
    while let (Some(a), Some(b)) = (first.get(i), second.get(j)) {
        let range = *a.start().max(b.start())..=*a.end().min(b.end());
        if !range.is_empty() {
            common.push(range);
        }
        // The range that ends first meets nothing further in the other list.
        if a.end() < b.end() {
            i += 1;
        } else {
            j += 1;
        }
    }
    common
}

/// The members of `values`, restricted to the ranges of `list` if there is one.
fn parts(values: &Set, list: Option<&[RangeInclusive<u64>]>) -> Parts {
    let Some(list) = list else {
        return smallvec![(values.clone(), values.count())];
    };
    let mut before = 0;
    list.iter()
        .filter_map(|range| {
            let listed = Set::range(values.width(), *range.start(), *range.end());
            let part = values.intersect(&listed);
            let count = part.count();
            before += count;
            (count > 0).then_some((part, before))
        })
        .collect()
}

#[cfg(test)]
mod tests;
