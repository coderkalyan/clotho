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
//!   solution, and every solution satisfies those expressions, so every solution is
//!   among these combinations.
//! - The try then accepts the combination exactly if it is a solution, which depends
//!   on the chosen values and nothing else. So each solution comes out of a try with
//!   probability `1 / U`, and otherwise the try misses.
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

use std::borrow::Cow;
use std::collections::BTreeMap;
use std::ops::RangeInclusive;

use smallvec::{SmallVec, smallvec};

use crate::evaluate::evaluate;
use crate::model::{Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::random::Choose;
use crate::rules::Domain;
use crate::set::Set;

/// Disjoint nonempty sets, each with the number of members in it and in those before
/// it.
type Parts = SmallVec<[(Set, u128); 1]>;

/// One step of a try. It writes the values of expressions into the buffer.
enum Step<'m> {
    /// Writes a variable: one of the members of `parts`, all equally likely.
    Draw { variable: Expr, parts: Parts },
    /// Writes an operator, applied to the values of its operands. With `check`, the
    /// try misses unless the result is one of its possibilities.
    Evaluate {
        expr: Expr,
        node: &'m Node,
        check: Option<Domain>,
    },
}

impl Step<'_> {
    fn expr(&self) -> Expr {
        match *self {
            Step::Draw { variable, .. } => variable,
            Step::Evaluate { expr, .. } => expr,
        }
    }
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
        let mut steps = Vec::with_capacity(group.variables.len() + group.evaluated.len());
        for &variable in &group.variables {
            let list = lists.get(&variable.index()).map(|list| &**list);
            let parts = parts(&narrowed.domain(variable).values, list);
            if parts.is_empty() {
                return None;
            }
            steps.push(Step::Draw { variable, parts });
        }
        let mut operands = 0;
        for &expr in &group.evaluated {
            // `group.unsettled` and so `listed` are ascending.
            if listed.binary_search(&expr.index()).is_ok() {
                continue;
            }
            let node = model.node(expr);
            let unsettled = &group.unsettled;
            let unsettled = unsettled.binary_search_by_key(&expr.index(), |each| each.index());
            let check = unsettled.is_ok().then(|| narrowed.domain(expr).clone());
            steps.push(Step::Evaluate { expr, node, check });
        }
        // An operand with one possibility has it in every solution.
        for &expr in &group.evaluated {
            let relevant = model
                .node(expr)
                .relevant_operands(|operand| narrowed.decided(operand).flatten());
            for operand in relevant {
                operands += 1;
                if let Some(value) = narrowed.decided(operand) {
                    buffer[operand.index()] = value;
                }
            }
        }
        // Operands come before their users in this order, and a step that misses
        // spares the ones after it.
        steps.sort_unstable_by_key(|step| step.expr().index());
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
                    let count = parts.last().expect("a value to draw").1;
                    let index = choose.below(count);
                    let at = parts.partition_point(|&(_, end)| end <= u128::from(index));
                    // The members before this part are fewer than `index`.
                    let before = at.checked_sub(1).map_or(0, |last| parts[last].1 as u64);
                    buffer[variable.index()] = Some(parts[at].0.nth(index - before));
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

    /// `U`, the product of the numbers of values that the steps choose from, or `None`
    /// if it does not fit: each solution comes out of a try with probability `1 / U`.
    #[cfg(test)]
    pub(crate) fn bound(&self) -> Option<u128> {
        self.steps
            .iter()
            .try_fold(1u128, |product, step| match step {
                Step::Draw { parts, .. } => product.checked_mul(parts.last()?.1),
                Step::Evaluate { .. } => Some(product),
            })
    }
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
