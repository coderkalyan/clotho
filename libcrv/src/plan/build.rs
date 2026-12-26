// SPDX-License-Identifier: MIT

//! Building the [`Plan`] of a group: what its variables and expressions are, and the
//! order of the steps.

use std::borrow::Cow;
use std::collections::BTreeMap;

use super::{Parts, Plan, Step, parts};
use crate::model::{Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::set::{Range, overlaps};

/// A plan being built.
pub(super) struct Builder<'a> {
    narrowed: &'a Narrowed,
    group: &'a Group,
    /// What a try writes: the variables and the nodes it evaluates, ascending.
    items: Vec<Expr>,
    /// The values of each item that is a variable.
    choices: Vec<Option<Parts>>,
    constants: Vec<(usize, Option<u64>)>,
    /// The values that the steps read.
    operands: usize,
}

impl<'a> Builder<'a> {
    /// `None`: a variable has no value left.
    pub(super) fn new(
        model: &'a Model,
        narrowed: &'a Narrowed,
        group: &'a Group,
    ) -> Option<Builder<'a>> {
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
        let mut items: Vec<Expr> = group.variables.clone();
        let evaluated = group.evaluated.iter().copied();
        // `group.unsettled` and so `listed` are ascending.
        items.extend(evaluated.filter(|expr| listed.binary_search(&expr.index()).is_err()));
        items.sort_unstable_by_key(|expr| expr.index());

        let mut choices = Vec::with_capacity(items.len());
        let mut constants = Vec::new();
        let mut operands = 0;
        for &expr in &items {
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
                if let Some(value) = narrowed.decided(operand) {
                    constants.push((operand.index(), value));
                }
            }
        }

        Some(Builder {
            narrowed,
            group,
            items,
            choices,
            constants,
            operands,
        })
    }

    /// The plan, with its steps in the order they run: that of the expressions, so
    /// that operands come before their users and a step that misses spares the ones
    /// after it.
    pub(super) fn order(mut self) -> Plan {
        let steps: Vec<Step> = self
            .items
            .into_iter()
            .zip(self.choices)
            .map(|(expr, choice)| match choice {
                Some(parts) => Step::Draw {
                    variable: expr,
                    parts,
                },
                None => {
                    let unsettled = &self.group.unsettled;
                    let unsettled =
                        unsettled.binary_search_by_key(&expr.index(), |each| each.index());
                    let check = unsettled
                        .is_ok()
                        .then(|| self.narrowed.domain(expr).clone());
                    Step::Evaluate { expr, check }
                }
            })
            .collect();
        self.constants.sort_unstable_by_key(|&(at, _)| at);
        self.constants.dedup();
        let operands = self.operands + self.constants.len();
        Plan {
            variables: self.group.variables.clone(),
            constants: self.constants,
            cost: 1 + (steps.len() + operands) as u64 / 16,
            steps,
        }
    }
}
