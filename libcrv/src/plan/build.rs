// SPDX-License-Identifier: MIT

//! Building the [`Plan`] of a group: what its variables and expressions are, which
//! direct steps and computations take them, and the order of the steps.

use std::borrow::Cow;
use std::cmp::Reverse;
use std::collections::{BTreeMap, VecDeque};

use smallvec::SmallVec;

use super::computed::{self, Computation, Needs};
use super::direct::{Chain, Cuts, Unique};
use super::weight::Weight;
use super::{Parts, Plan, Step, count_of, parts};
use crate::model::{BinaryOperator, Expr, Model, Node, UnaryOperator};
use crate::narrow::{Group, Narrowed, link};
use crate::set::{Range, overlaps};

/// A path along comparisons among the variables of a group: each item with whether
/// the link to the next one is strict, and whether they compare signed numbers.
pub(super) struct Path {
    items: Vec<(usize, bool)>,
    signed: bool,
}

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
    /// The values that the steps so far read and write.
    operands: usize,
    /// The items that a direct step writes.
    claimed: Vec<bool>,
    /// Each direct step with the items it writes.
    direct: Vec<(Vec<usize>, Step)>,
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
        // What a try writes: the variables and the nodes it evaluates, ascending.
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

        let claimed = vec![false; items.len()];
        Some(Builder {
            model,
            narrowed,
            group,
            listed,
            items,
            choices,
            needs,
            constants,
            operands,
            claimed,
            direct: Vec::new(),
        })
    }

    fn item(&self, expr: Expr) -> Option<usize> {
        let found = (self.items).binary_search_by_key(&expr.index(), |each| each.index());
        found.ok()
    }

    /// The step that cutting would draw each sum with, and the items it would
    /// write.
    pub(super) fn cut_steps(&self) -> Vec<(Vec<usize>, Cuts)> {
        let sums = self.group.unsettled.iter();
        sums.filter_map(|&expr| {
            let (variables, low, high) = sum_terms(self.model, self.narrowed, expr)?;
            let at: Vec<usize> = variables.iter().filter_map(|&v| self.item(v)).collect();
            let terms = at.iter().map(|&at| {
                let parts = self.choices[at].clone().expect("a variable");
                (self.items[at], parts)
            });
            let cuts = Cuts::new(terms, low, high)?;
            Some((at, cuts))
        })
        .collect()
    }

    /// Lets cutting draw the variables of a sum, unless a step has one of them.
    pub(super) fn cut(&mut self, at: &[usize], cuts: &Cuts) {
        if at.iter().any(|&at| self.claimed[at]) {
            return;
        }
        // A cut point is drawn and a value written for each.
        self.operands += 2 * at.len();
        at.iter().for_each(|&at| self.claimed[at] = true);
        self.direct.push((at.to_vec(), Step::Cuts(cuts.clone())));
    }

    /// The items of the variables of each `unique` that has to hold.
    pub(super) fn unique_operands(&self) -> Vec<Vec<usize>> {
        self.group
            .unsettled
            .iter()
            .filter_map(|&expr| match self.model.node(expr) {
                Node::Unique(operands) if self.narrowed.decided(expr) == Some(Some(1)) => {
                    let variables = operands
                        .iter()
                        .filter(|&&each| matches!(self.model.node(each), Node::Variable(_)));
                    Some(variables.filter_map(|&each| self.item(each)).collect())
                }
                _ => None,
            })
            .collect()
    }

    /// The chains among the variables that no step has claimed: disjoint paths of
    /// links, of one order each, the longest taken first, so that they depend on the
    /// links and not on the order of the constraints. A link is a comparison of two of
    /// the variables that every solution of the group has to satisfy, one way or the
    /// other. A path of two variables is left out: within their narrowed bounds,
    /// drawing them in order cannot halve `U`.
    pub(super) fn paths(&self) -> Vec<Path> {
        let item = |expr: Expr| {
            self.item(expr)
                .filter(|&at| self.choices[at].is_some() && !self.claimed[at])
        };
        // Each item is a vertex of each order: twice its number, plus 1 for the
        // signed one. Collected first, as most groups have no links and then nothing
        // has to be set up.
        let mut links = SmallVec::<[(usize, usize, bool); 8]>::new();
        for &expr in &self.group.evaluated {
            let Node::Binary {
                operator: operator @ (BinaryOperator::Less | BinaryOperator::LessSigned),
                left,
                right,
            } = *self.model.node(expr)
            else {
                continue;
            };
            let Some(Some(value)) = self.narrowed.decided(expr) else {
                continue;
            };
            let (from, to, strict) = link(left, right, value);
            let (Some(from), Some(to)) = (item(from), item(to)) else {
                continue;
            };
            let signed = usize::from(operator == BinaryOperator::LessSigned);
            links.push((2 * from + signed, 2 * to + signed, strict));
        }
        if links.len() < 2 {
            return Vec::new();
        }
        // Of two links between the same vertices, the strict one says more.
        links.sort_unstable_by_key(|&(from, to, strict)| (from, to, !strict));
        links.dedup_by_key(|&mut (from, to, _)| (from, to));
        let count = 2 * self.items.len();
        // Where the links from each vertex start.
        let mut starts = vec![0; count + 1];
        for &(from, ..) in &links {
            starts[from + 1] += 1;
        }
        for at in 0..count {
            starts[at + 1] += starts[at];
        }
        // A path of three takes a vertex with a link to it and one from it.
        if !links.iter().any(|&(_, to, _)| starts[to] < starts[to + 1]) {
            return Vec::new();
        }
        let lengths = lengths(&starts, &links);
        let mut heads: Vec<usize> = (0..count).filter(|&at| lengths[at] > 2).collect();
        heads.sort_by_key(|&at| Reverse(lengths[at]));
        let mut taken = vec![false; self.items.len()];
        let mut paths = Vec::new();
        for head in heads {
            if taken[head / 2] {
                continue;
            }
            // Along the longest way on. A link to a longer one closes a circle.
            let mut items = Vec::new();
            let mut at = head;
            while let Some(&(_, next, strict)) = links[starts[at]..starts[at + 1]]
                .iter()
                .filter(|&&(_, next, _)| lengths[next] < lengths[at] && !taken[next / 2])
                .max_by_key(|&&(_, next, _)| (lengths[next], Reverse(next)))
            {
                items.push((at / 2, strict));
                at = next;
            }
            items.push((at / 2, false));
            if items.len() > 2 {
                items.iter().for_each(|&(at, _)| taken[at] = true);
                let signed = head % 2 == 1;
                paths.push(Path { items, signed });
            }
        }
        paths
    }

    /// Takes the variables of each path that is left of the `paths` once the computed
    /// ones are out, where a [`Chain`] is worth it, and returns whether any is.
    /// `None`: the variables of a path cannot be in its order.
    pub(super) fn chains(
        &mut self,
        paths: Vec<Path>,
        computations: &[Option<Computation>],
    ) -> Option<bool> {
        let mut any = false;
        // What drawing apart costs for the steps that are left out.
        let mut left_out = (Weight::ONE, Weight::ONE);
        for path in paths {
            // A computed variable stays computed: an equality that determines it
            // holds by chance only if both its sides are drawn.
            let pieces = path.items.split(|&(at, _)| computations[at].is_some());
            for piece in pieces.filter(|piece| piece.len() > 1) {
                let members = piece.iter().map(|&(at, strict)| {
                    let parts = self.choices[at].clone().expect("a variable");
                    (self.items[at], parts, strict)
                });
                for (start, chain) in Chain::pieces(members, path.signed)? {
                    if !chain.narrows(&mut left_out) {
                        continue;
                    }
                    // A number is chosen and a value written for each.
                    self.operands += 2 * chain.len();
                    let at = piece[start..start + chain.len()].iter();
                    let at: Vec<usize> = at.map(|&(at, _)| at).collect();
                    at.iter().for_each(|&at| self.claimed[at] = true);
                    self.direct.push((at, Step::Chain(Box::new(chain))));
                    any = true;
                }
            }
        }
        Some(any)
    }

    /// The computation of each item that is computed, and whether the `paths` can
    /// have changed which those are.
    pub(super) fn computations(
        &mut self,
        uniques: &[Vec<usize>],
        paths: &[Path],
    ) -> (Vec<Option<Computation>>, bool) {
        // Whether each item is in a `unique`, and whether it is in a path: it is then
        // in a chain unless it is computed, so that among equals others are computed
        // first.
        let mut marks = vec![(false, false); self.items.len()];
        uniques.iter().flatten().for_each(|&at| marks[at].0 = true);
        let members = paths.iter().flat_map(|path| &path.items);
        members.for_each(|&(at, _)| marks[at].1 = true);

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
        // The bit length of the number of values of a variable.
        let length = |count: u128| u128::BITS - count.saturating_sub(1).leading_zeros();
        // Being in a path counts between variables of one length only, so without
        // one length that is both in a path and outside, the order is as without.
        let (mut inside, mut outside) = (0u128, 0u128);
        for (at, choices) in self.choices.iter().enumerate() {
            if let Some(parts) = choices
                && !self.claimed[at]
            {
                let lengths = if marks[at].1 {
                    &mut inside
                } else {
                    &mut outside
                };
                *lengths |= 1 << length(count_of(parts));
            }
        }
        let rank = |at: usize| {
            let count = self.choices[at].as_ref().map_or(0, count_of);
            let (distinct, ordered) = marks[at];
            let rank = (Reverse(length(count)), ordered, Reverse(count), distinct);
            (!self.claimed[at]).then_some(rank)
        };
        let computations = computed::choose(
            self.model,
            self.narrowed,
            &self.items,
            &starts,
            rank,
            &mut self.needs,
        );
        (computations, inside & outside != 0)
    }

    /// Takes what is left of the variables of each `unique`. `None`: they cannot all
    /// differ.
    pub(super) fn uniques(
        &mut self,
        uniques: Vec<Vec<usize>>,
        computations: &[Option<Computation>],
    ) -> Option<()> {
        // What drawing apart costs for the steps that are left out.
        let mut left_out = (Weight::ONE, Weight::ONE);
        for mut at in uniques {
            at.retain(|&at| !self.claimed[at] && computations[at].is_none());
            at.sort_unstable();
            at.dedup();
            if at.len() < 2 {
                continue;
            }
            let members = at.iter().map(|&at| {
                (
                    self.items[at],
                    self.choices[at].clone().expect("a variable"),
                )
            });
            let unique = Unique::new(members.collect())?;
            // A try of the step costs the square of the number of variables, so it
            // has to save tries: otherwise plain draws are cheaper, and the check
            // finds the collisions.
            if !unique.narrows(&mut left_out) {
                continue;
            }
            at.iter().for_each(|&at| self.claimed[at] = true);
            // Each value is written, after reading those taken before it.
            self.operands += at.len() * (at.len() + 1) / 2;
            self.direct.push((at, Step::Unique(unique)));
        }
        Some(())
    }

    /// The plan, with its steps in the order they run.
    pub(super) fn order(mut self, mut computations: Vec<Option<Computation>>) -> Plan {
        // A step runs as soon as what it needs is there, so that a failed check
        // spares as much as possible; the next variable is drawn only when no other
        // step can run.
        let mut users = vec![Needs::new(); self.items.len()];
        let mut waiting = Vec::with_capacity(self.items.len());
        let mut ready = VecDeque::new();
        // What can be chosen at any time, by the first item written.
        let mut choosing: Vec<(Vec<usize>, Option<Step>)> = self
            .direct
            .into_iter()
            .map(|(at, step)| (at, Some(step)))
            .collect();
        for (at, needed) in self.needs.iter().enumerate() {
            waiting.push(needed.len());
            for &operand in needed {
                users[operand].push(at);
            }
            if computations[at].is_none() && self.choices[at].is_some() {
                if !self.claimed[at] {
                    choosing.push((vec![at], None));
                }
            } else if needed.is_empty() {
                ready.push_back(at);
            }
        }
        choosing.sort_unstable_by_key(|(at, _)| at.iter().copied().min());
        let mut choosing = choosing.into_iter();
        let mut steps = Vec::with_capacity(self.items.len());
        loop {
            let mut written = SmallVec::<[usize; 1]>::new();
            if let Some(at) = ready.pop_front() {
                let expr = self.items[at];
                written.push(at);
                steps.push(match (self.choices[at].take(), computations[at].take()) {
                    (parts, Some(computation)) => {
                        self.operands += self.needs[at].len() + computation.path.len();
                        Step::Compute {
                            variable: expr,
                            parts: parts.expect("a variable"),
                            computation,
                        }
                    }
                    (_, None) => {
                        let unsettled = &self.group.unsettled;
                        let unsettled =
                            unsettled.binary_search_by_key(&expr.index(), |each| each.index());
                        let check = unsettled
                            .is_ok()
                            .then(|| self.narrowed.domain(expr).clone());
                        Step::Evaluate { expr, check }
                    }
                });
            } else if let Some((at, direct)) = choosing.next() {
                steps.push(direct.unwrap_or_else(|| Step::Draw {
                    variable: self.items[at[0]],
                    parts: self.choices[at[0]].take().expect("a variable"),
                }));
                written.extend(at);
            } else {
                break;
            }
            for &user in written.iter().flat_map(|&at| &users[at]) {
                waiting[user] -= 1;
                if waiting[user] == 0 {
                    ready.push_back(user);
                }
            }
        }
        debug_assert!(
            waiting.iter().all(|&left| left == 0),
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
            dropped: 0,
        }
    }
}

/// The variables of a sum node that a [`Cuts`] step can draw, and the range that their
/// values have to add up to. That is so if each operand with more than one value is a
/// variable or the zero extension of one, no two the same, and the sum cannot wrap.
fn sum_terms(model: &Model, narrowed: &Narrowed, expr: Expr) -> Option<(Vec<Expr>, u128, u128)> {
    let Node::Sum(operands) = model.node(expr) else {
        return None;
    };
    let domain = narrowed.domain(expr);
    let (low, high) = (domain.values.min()?, domain.values.max()?);
    let mut constant = 0u128;
    let mut most = 0u128;
    let mut variables = Vec::with_capacity(operands.len());
    for &operand in operands {
        if let Some(value) = narrowed.decided(operand) {
            constant += u128::from(value?);
            continue;
        }
        let variable = match model.node(operand) {
            Node::Unary {
                operator: UnaryOperator::ZeroExtend,
                operand,
            } => *operand,
            _ => operand,
        };
        if !matches!(model.node(variable), Node::Variable(_)) {
            return None;
        }
        most += u128::from(narrowed.domain(variable).values.max()?);
        variables.push(variable);
    }
    let mut sorted: Vec<usize> = variables.iter().map(|v| v.index()).collect();
    sorted.sort_unstable();
    sorted.dedup();
    let wraps = constant + most > u128::from(model.width(expr).max_value());
    if variables.len() < 2 || sorted.len() < variables.len() || wraps {
        return None;
    }
    let high = u128::from(high).checked_sub(constant)?;
    let low = u128::from(low).saturating_sub(constant);
    Some((variables, low, high))
}

/// For each vertex, the number of vertices on the longest path from it along the
/// `links`, those from a vertex at `starts`, without the links that close a circle
/// in a search from the first vertex on.
fn lengths(starts: &[usize], links: &[(usize, usize, bool)]) -> Vec<usize> {
    const OPEN: usize = usize::MAX;
    let mut lengths = vec![0; starts.len() - 1];
    // The path of the search, each vertex with its next link.
    let mut path = Vec::<(usize, usize)>::new();
    for root in 0..lengths.len() {
        if lengths[root] != 0 {
            continue;
        }
        lengths[root] = OPEN;
        path.push((root, starts[root]));
        while let Some((vertex, link)) = path.last_mut() {
            let vertex = *vertex;
            if *link < starts[vertex + 1] {
                let next = links[*link].1;
                *link += 1;
                if lengths[next] == 0 {
                    lengths[next] = OPEN;
                    path.push((next, starts[next]));
                }
                continue;
            }
            let ways = links[starts[vertex]..starts[vertex + 1]].iter();
            let longest = ways.map(|&(_, next, _)| lengths[next]);
            lengths[vertex] = 1 + longest.filter(|&length| length != OPEN).max().unwrap_or(0);
            path.pop();
        }
    }
    lengths
}
