// SPDX-License-Identifier: MIT

//! The graph of the variables that have to differ, from `unique` and from `!=`,
//! and the [`Unique`] step that draws along it.

use std::cmp::Reverse;
use std::collections::BinaryHeap;

use smallvec::SmallVec;

use super::direct::{Unique, at_least_taken};
use super::{Parts, count_of};
use crate::model::Expr;

/// Variables that a chain of pairs or `unique` groups connects, numbered from 0.
pub(super) struct Graph {
    /// The neighbors of each, ascending.
    near: Vec<Vec<usize>>,
    /// Sets of variables that all differ from each other, every edge in one or more.
    cliques: Vec<Vec<usize>>,
    /// Whether a pair can have an edge outside the groups.
    paired: bool,
}

impl Graph {
    /// The graph of `count` variables with an edge between each two of a group and
    /// between the two of a pair.
    pub(super) fn new(count: usize, groups: &[Vec<usize>], pairs: &[(usize, usize)]) -> Graph {
        let mut near = vec![Vec::new(); count];
        let within = groups.iter().flat_map(|group| {
            let after = move |(at, &first)| group[at + 1..].iter().map(move |&next| (first, next));
            group.iter().enumerate().flat_map(after)
        });
        for (first, next) in within.chain(pairs.iter().copied()) {
            near[first].push(next);
            near[next].push(first);
        }
        for each in &mut near {
            each.sort_unstable();
            each.dedup();
        }
        Graph {
            near,
            cliques: groups.to_vec(),
            paired: !pairs.is_empty(),
        }
    }

    /// Whether each variable differs from every other.
    pub(super) fn is_complete(&self) -> bool {
        self.near
            .iter()
            .all(|near| near.len() + 1 == self.near.len())
    }

    fn adjacent(&self, first: usize, second: usize) -> bool {
        self.near[first].binary_search(&second).is_ok()
    }

    /// Adds cliques until every edge is in one: each grows from an edge that is in
    /// none yet, as far as the neighbors of its first variable allow.
    fn cover(&mut self) {
        let mut of = vec![SmallVec::<[usize; 4]>::new(); self.near.len()];
        for (number, clique) in self.cliques.iter().enumerate() {
            clique.iter().for_each(|&at| of[at].push(number));
        }
        for first in 0..self.near.len() {
            for position in 0..self.near[first].len() {
                let second = self.near[first][position];
                if second < first || of[first].iter().any(|clique| of[second].contains(clique)) {
                    continue;
                }
                let mut clique = vec![first, second];
                for &next in &self.near[first] {
                    if next != second && clique.iter().all(|&each| self.adjacent(next, each)) {
                        clique.push(next);
                    }
                }
                clique
                    .iter()
                    .for_each(|&at| of[at].push(self.cliques.len()));
                self.cliques.push(clique);
            }
        }
    }

    /// The order of the draws: next the variable with the most neighbors before
    /// it, among those the one with the smallest set, then the one whose set ends
    /// first. So a clique is drawn together, and in a graph whose circles all have
    /// a shortcut, as a path or a tree, no draw misses.
    fn order(&self, sets: &[(Expr, Parts)]) -> Vec<usize> {
        let ends: Vec<_> = sets
            .iter()
            .map(|(_, parts)| {
                let (first, last) = (parts.first(), parts.last());
                let least = first.and_then(|(set, _)| set.min()).expect("a value");
                let most = last.and_then(|(set, _)| set.max()).expect("a value");
                (count_of(parts), most, least)
            })
            .collect();
        let key = |before: usize, at: usize| (before, Reverse(ends[at]), Reverse(at));
        // The number of neighbors of each that are in the order, `None` once it is.
        let mut before = vec![Some(0); self.near.len()];
        // Also keys that a neighbor has made stale.
        let mut waiting: BinaryHeap<_> = (0..self.near.len()).map(|at| key(0, at)).collect();
        let mut order = Vec::with_capacity(self.near.len());
        while let Some((count, _, Reverse(at))) = waiting.pop() {
            if before[at] != Some(count) {
                continue;
            }
            before[at] = None;
            order.push(at);
            for &next in &self.near[at] {
                if let Some(count) = &mut before[next] {
                    *count += 1;
                    waiting.push(key(*count, next));
                }
            }
        }
        order
    }

    /// The step that draws the variables with these sets so that those joined by an
    /// edge differ. `None`: they cannot.
    ///
    /// Each variable is drawn with as many choices as its set has members, less the
    /// values that the variables of one clique before it are certain to have taken
    /// of them.
    pub(super) fn step(mut self, sets: Vec<(Expr, Parts)>) -> Option<Unique> {
        if self.paired {
            self.cover();
        }
        let order = self.order(&sets);
        let mut place = vec![0; order.len()];
        order
            .iter()
            .enumerate()
            .for_each(|(number, &at)| place[at] = number);
        let mut of = vec![SmallVec::<[usize; 4]>::new(); order.len()];
        for (number, clique) in self.cliques.iter().enumerate() {
            clique.iter().for_each(|&at| of[at].push(number));
        }
        let mut members = Vec::with_capacity(order.len());
        for (number, &at) in order.iter().enumerate() {
            let parts = &sets[at].1;
            let taken = of[at].iter().map(|&clique| {
                let others = self.cliques[clique].iter();
                let before = others.filter(|&&other| place[other] < number);
                at_least_taken(parts, before.map(|&other| &sets[other].1))
            });
            let choices = count_of(parts).checked_sub(taken.max().unwrap_or(0))?;
            if choices == 0 {
                return None;
            }
            let near = self.near[at].iter().map(|&other| place[other]);
            let near = near.filter(|&other| other < number).collect();
            members.push((sets[at].0, parts.clone(), choices, near));
        }
        Some(Unique::along(members))
    }
}
