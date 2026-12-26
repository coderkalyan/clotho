// SPDX-License-Identifier: MIT

//! Building the [`Plan`] of a group.

use std::borrow::Cow;
use std::collections::BTreeMap;

use super::{Plan, Step, parts};
use crate::model::{Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::set::{Range, overlaps};

impl Plan {
    /// The plan for `group`, one of `narrowed.groups(model)`. `None`: a variable has
    /// no value left, so there is no solution.
    pub(crate) fn new(model: &Model, narrowed: &Narrowed, group: &Group) -> Option<Plan> {
        // A set holds a limited number of ranges, so membership in a longer list can
        // be left to check. Drawing from the list itself makes that check needless.
        let mut lists: BTreeMap<usize, Cow<[Range]>> = BTreeMap::new();
        let mut listed = Vec::new();
        for &expr in &group.unsettled {
            if let Node::Inside { value, ranges } = model.node(expr)
                && let Node::Variable(_) = model.node(*value)
                && narrowed.decided(expr) == Some(Some(1))
            {
                lists
                    .entry(value.index())
                    .and_modify(|list| *list = Cow::Owned(overlaps(list, ranges).into_vec()))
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
        let mut constants = Vec::new();
        let mut operands = 0;
        for &expr in &group.evaluated {
            // `group.unsettled` and so `listed` are ascending.
            if listed.binary_search(&expr.index()).is_ok() {
                continue;
            }
            let relevant = model
                .node(expr)
                .relevant_operands(|operand| narrowed.decided(operand).flatten());
            for operand in relevant {
                operands += 1;
                if let Some(value) = narrowed.decided(operand) {
                    constants.push((operand.index(), value));
                }
            }
            let unsettled = &group.unsettled;
            let unsettled = unsettled.binary_search_by_key(&expr.index(), |each| each.index());
            let check = unsettled.is_ok().then(|| narrowed.domain(expr).clone());
            steps.push(Step::Evaluate { expr, check });
        }
        // Operands come before their users in this order, and a step that misses
        // spares the ones after it.
        steps.sort_unstable_by_key(|step| match *step {
            Step::Draw { variable, .. } => variable.index(),
            Step::Evaluate { expr, .. } => expr.index(),
        });
        constants.sort_unstable_by_key(|&(at, _)| at);
        constants.dedup();
        Some(Plan {
            variables: group.variables.clone(),
            cost: 1 + (steps.len() + operands + constants.len()) as u64 / 16,
            constants,
            steps,
        })
    }
}
