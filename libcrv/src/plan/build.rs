// SPDX-License-Identifier: MIT

//! Building the [`Plan`] of a group: what its variables and expressions are, which
//! variables are computed, and the order of the steps.

use std::borrow::Cow;
use std::collections::{BTreeMap, VecDeque};

use super::computed::{self, Computation, Needs};
use super::{Parts, Plan, Step, count_of, parts};
use crate::model::{Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::set::{Range, overlaps};

/// A plan being built.
pub(super) struct Builder<'a> {
    model: &'a Model,
    narrowed: &'a Narrowed,
    group: &'a Group,
    /// What a try writes: the variables and the nodes it evaluates, ascending.
    items: Vec<Expr>,
    /// The `inside` expressions that drawing from their lists satisfies, ascending.
    listed: Vec<usize>,
    /// The values of each item that is a variable.
    choices: Vec<Option<Parts>>,
    /// The items that each item is evaluated or computed from.
    needs: Vec<Needs>,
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
        let mut needs = vec![Needs::new(); items.len()];
        let mut constants = Vec::new();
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
                    Some(value) => constants.push((operand.index(), value)),
                    None => {
                        let found = items.binary_search_by_key(&operand.index(), |e| e.index());
                        needs[at].push(found.expect("an item"));
                    }
                }
            }
        }

        Some(Builder {
            model,
            narrowed,
            group,
            items,
            listed,
            choices,
            needs,
            constants,
            operands,
        })
    }

    /// The computation of each item that is computed.
    pub(super) fn computations(&mut self) -> Vec<Option<Computation>> {
        let starts: Vec<Expr> = self
            .group
            .unsettled
            .iter()
            .copied()
            .filter(|&expr| {
                self.listed.binary_search(&expr.index()).is_err()
                    && self.narrowed.decided(expr).flatten().is_some()
            })
            .collect();
        let count = |at: usize| self.choices[at].as_ref().map_or(0, count_of);
        computed::choose(
            self.model,
            self.narrowed,
            &self.items,
            &starts,
            count,
            &mut self.needs,
        )
    }

    /// The plan, with its steps in the order they run.
    pub(super) fn order(mut self, mut computations: Vec<Option<Computation>>) -> Plan {
        // A step runs as soon as what it needs is there, so that a failed check
        // spares as much as possible; the next variable is drawn only when no other
        // step can run.
        let mut users = vec![Needs::new(); self.items.len()];
        let mut waiting = Vec::with_capacity(self.items.len());
        let mut ready = VecDeque::new();
        let mut draws = Vec::new();
        for (at, needed) in self.needs.iter().enumerate() {
            waiting.push(needed.len());
            for &operand in needed {
                users[operand].push(at);
            }
            if computations[at].is_none() && self.choices[at].is_some() {
                draws.push(at);
            } else if needed.is_empty() {
                ready.push_back(at);
            }
        }
        let mut draws = draws.into_iter();
        let mut steps = Vec::with_capacity(self.items.len());
        while let Some(at) = ready.pop_front().or_else(|| draws.next()) {
            let expr = self.items[at];
            steps.push(match (self.choices[at].take(), computations[at].take()) {
                (Some(parts), None) => Step::Draw {
                    variable: expr,
                    parts,
                },
                (Some(parts), Some(computation)) => {
                    self.operands += self.needs[at].len() + computation.path.len();
                    Step::Compute {
                        variable: expr,
                        parts,
                        computation,
                    }
                }
                (None, _) => {
                    let unsettled = &self.group.unsettled;
                    let unsettled =
                        unsettled.binary_search_by_key(&expr.index(), |each| each.index());
                    let check = unsettled
                        .is_ok()
                        .then(|| self.narrowed.domain(expr).clone());
                    Step::Evaluate { expr, check }
                }
            });
            for &user in &users[at] {
                waiting[user] -= 1;
                if waiting[user] == 0 {
                    ready.push_back(user);
                }
            }
        }
        debug_assert_eq!(
            steps.len(),
            self.items.len(),
            "what steps need has no cycle"
        );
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
