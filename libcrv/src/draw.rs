// SPDX-License-Identifier: MIT

//! Drawing a solution of one group of variables, all solutions equally likely
//! (18.5.9).
//!
//! - A *try* draws each variable of the group uniformly from its set of possible
//!   values, independently of the others. With `U` the product of the sizes of the
//!   sets, each combination comes out with probability `1 / U`.
//! - Narrowing loses no solution, so every solution is among these combinations.
//! - The try then accepts the combination exactly if it is a solution, which depends
//!   on the drawn values and nothing else. So each solution comes out of a try with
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

use std::collections::BTreeMap;

use crate::evaluate::evaluate;
use crate::model::{Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::random::Choose;
use crate::rules::Domain;
use crate::set::Set;
use crate::width::Width;

/// How a try gets the value of one expression.
enum Step<'m> {
    /// It has this one possibility, a value or undefined, in every solution.
    Constant(Option<u64>),
    /// A variable: one of the `count` members of `values`, all equally likely.
    Draw { values: Set, count: u128 },
    /// An operator, applied to the values of its operands. With `check`, the node is
    /// unsettled and the try misses unless the result is one of its possibilities.
    Evaluate {
        node: &'m Node,
        check: Option<Domain>,
    },
}

/// What one try of a group does.
pub(crate) struct Plan<'m> {
    variables: Vec<Expr>,
    /// The variables and unsettled nodes of the group and what these need, ascending,
    /// so operands come before their users.
    expressions: Vec<(Expr, Width)>,
    /// One per expression.
    steps: Vec<Step<'m>>,
    /// One per expression: its value in the current try, `None` if undefined.
    buffer: Vec<Option<u64>>,
}

impl<'m> Plan<'m> {
    /// The plan for `group`, one of `narrowed.groups(model)`.
    pub(crate) fn new(model: &'m Model, narrowed: &Narrowed, group: &Group) -> Plan<'m> {
        let mut needed = BTreeMap::new();
        let mut pending: Vec<Expr> = group.variables.clone();
        pending.extend(&group.unsettled);
        while let Some(expr) = pending.pop() {
            if needed.contains_key(&expr.index()) {
                continue;
            }
            let unsettled = &group.unsettled;
            let unsettled = unsettled.binary_search_by_key(&expr.index(), |each| each.index());
            // An unsettled node is evaluated even with one possibility: it is checked
            // here. A node that uses it then reads the value that passed the check.
            let constant = narrowed.decided(expr).filter(|_| unsettled.is_err());
            let step = if let Some(value) = constant {
                Step::Constant(value)
            } else if let Node::Variable(_) = model.node(expr) {
                Step::Draw {
                    values: narrowed.domain(expr).values.clone(),
                    count: narrowed.domain(expr).values.count(),
                }
            } else {
                let node = model.node(expr);
                pending.extend(node.operands());
                let check = unsettled.is_ok().then(|| narrowed.domain(expr).clone());
                Step::Evaluate { node, check }
            };
            needed.insert(expr.index(), (expr, step));
        }
        let (expressions, steps): (Vec<_>, Vec<_>) = needed
            .into_values()
            .map(|(expr, step)| ((expr, model.width(expr)), step))
            .unzip();
        let constant = |step: &Step| match *step {
            Step::Constant(value) => value,
            _ => None,
        };
        Plan {
            variables: group.variables.clone(),
            buffer: steps.iter().map(constant).collect(),
            expressions,
            steps,
        }
    }

    /// The variables of the group, in the order of [`values`](Self::values).
    pub(crate) fn variables(&self) -> &[Expr] {
        &self.variables
    }

    /// One try. `true`: [`values`](Self::values) is a solution of the group.
    pub(crate) fn attempt(&mut self, choose: &mut impl Choose) -> bool {
        // Every entry of the buffer that is read holds a constant or was written
        // earlier in this try.
        for (position, step) in self.steps.iter().enumerate() {
            match step {
                Step::Constant(_) => {}
                Step::Draw { values, count } => {
                    self.buffer[position] = Some(values.nth(choose.below(*count)));
                }
                Step::Evaluate { node, check } => {
                    let width = self.expressions[position].1;
                    let operand = |expr: Expr| {
                        let at = self.position(expr);
                        (self.expressions[at].1, self.buffer[at])
                    };
                    // Variables are drawn, so `evaluate` needs none.
                    let result = evaluate(node, width, &[], operand);
                    if check.as_ref().is_some_and(|check| !check.contains(result)) {
                        return false;
                    }
                    self.buffer[position] = result;
                }
            }
        }
        true
    }

    /// One value per variable of the group. Meaningful after a try that succeeded.
    pub(crate) fn values(&self) -> impl Iterator<Item = u64> {
        self.variables
            .iter()
            .map(|&variable| self.buffer[self.position(variable)].expect("a variable has a value"))
    }

    /// What a try counts as work: 1, plus 1 for every 16 expressions. It is the same
    /// for every try, whatever the outcome.
    pub(crate) fn cost(&self) -> u64 {
        1 + self.expressions.len() as u64 / 16
    }

    /// `U`, the product of the numbers of values of the variables, or `None` if it
    /// does not fit: each solution comes out of a try with probability `1 / U`.
    #[cfg(test)]
    pub(crate) fn bound(&self) -> Option<u128> {
        self.steps
            .iter()
            .try_fold(1u128, |product, step| match step {
                Step::Draw { count, .. } => product.checked_mul(*count),
                _ => Some(product),
            })
    }

    /// Where an expression of the plan is in the buffer.
    fn position(&self, expr: Expr) -> usize {
        let expressions = &self.expressions;
        expressions
            .binary_search_by_key(&expr.index(), |(each, _)| each.index())
            .expect("an operand of the plan")
    }
}

#[cfg(test)]
mod tests;
