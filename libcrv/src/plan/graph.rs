// SPDX-License-Identifier: MIT

//! The graph of the variables that have to differ, from `unique` and from `!=`,
//! and the [`Unique`] step that draws along it.

use std::cmp::Reverse;
use std::collections::BinaryHeap;

use smallvec::SmallVec;

use super::direct::{Unique, at_least_taken, ends};
use super::{Parts, count_of};
use crate::model::Expr;

/// Variables that a chain of pairs or `unique` groups connects, numbered from 0.
///
/// The edges of a group are not stored, so the graph takes space in proportion to
/// the groups and the pairs.
pub(super) struct Graph {
    /// The other ends of the pairs of each, ascending.
    near: Vec<Vec<usize>>,
    /// Sets of variables that all differ from each other: the groups, then those
    /// that [`cover`](Self::cover) finds in the pairs.
    cliques: Vec<Vec<usize>>,
    /// The cliques that each variable is in, ascending.
    of: Vec<SmallVec<[usize; 4]>>,
    /// Whether there are groups: otherwise every edge is in `near`.
    grouped: bool,
}

impl Graph {
    /// The graph of `count` variables with an edge between each two of a group and
    /// between the two of a pair.
    pub(super) fn new(count: usize, groups: &[Vec<usize>], pairs: &[(usize, usize)]) -> Graph {
        let mut near = vec![Vec::new(); count];
        for &(first, next) in pairs {
            near[first].push(next);
            near[next].push(first);
        }
        for each in &mut near {
            each.sort_unstable();
            each.dedup();
        }
        let mut graph = Graph {
            near,
            cliques: Vec::new(),
            of: vec![SmallVec::new(); count],
            grouped: !groups.is_empty(),
        };
        for group in groups {
            graph.add(group.clone());
        }
        graph
    }

    fn add(&mut self, clique: Vec<usize>) {
        let number = self.cliques.len();
        clique.iter().for_each(|&at| self.of[at].push(number));
        self.cliques.push(clique);
    }

    fn share_a_clique(&self, first: usize, next: usize) -> bool {
        // Both lists ascend.
        let mut others = self.of[next].iter().peekable();
        self.of[first].iter().any(|clique| {
            while others.next_if(|&other| other < clique).is_some() {}
            others.peek() == Some(&clique)
        })
    }

    fn adjacent(&self, first: usize, next: usize) -> bool {
        self.near[first].binary_search(&next).is_ok()
            || self.grouped && self.share_a_clique(first, next)
    }

    /// The neighbors of `at`. With groups some may be in it more than once, and `at`
    /// itself.
    fn neighbors(&self, at: usize) -> impl Iterator<Item = usize> {
        let cliques: &[usize] = if self.grouped { &self.of[at] } else { &[] };
        let grouped = cliques.iter().flat_map(|&clique| &self.cliques[clique]);
        self.near[at].iter().chain(grouped).copied()
    }

    /// Whether every two variables differ: by an edge, or as their sets have no
    /// value in common, whether or not a constraint says so.
    pub(super) fn is_complete(&self, sets: &[(Expr, Parts)]) -> bool {
        let ends: Vec<_> = sets.iter().map(|(_, parts)| ends(parts)).collect();
        let apart = |first: usize, next: usize| {
            let ((low, high), (least, most)) = (ends[first], ends[next]);
            high < least || most < low
        };
        (0..ends.len()).all(|at| {
            // With pairs alone, only those that no pair joins have to be apart.
            let mut near = self.near[at].iter().peekable();
            (0..at).all(|other| {
                while near.next_if(|&&each| each < other).is_some() {}
                near.peek() == Some(&&other) || self.share_a_clique(at, other) || apart(at, other)
            })
        })
    }

    /// The clique that grows from the pair of `first` and `next`, as far as its
    /// members allow.
    fn grow(&self, first: usize, next: usize) -> Vec<usize> {
        let mut clique = vec![first, next];
        if !self.grouped {
            // The variables that a pair joins to each member.
            let mut rest = common(&self.near[first], &self.near[next]);
            while let Some((&other, after)) = rest.split_first() {
                clique.push(other);
                rest = common(after, &self.near[other]);
            }
            return clique;
        }
        let degree = |at: usize| {
            let grouped = self.of[at].iter().map(|&clique| self.cliques[clique].len());
            self.near[at].len() + grouped.sum::<usize>()
        };
        let fewer = if degree(first) <= degree(next) {
            first
        } else {
            next
        };
        for other in self.neighbors(fewer) {
            if !clique.contains(&other) && clique.iter().all(|&each| self.adjacent(other, each)) {
                clique.push(other);
            }
        }
        clique
    }

    /// Adds cliques of three or more for the pairs that are in none.
    fn cover(&mut self) {
        for first in 0..self.near.len() {
            for position in 0..self.near[first].len() {
                let next = self.near[first][position];
                if next < first || self.share_a_clique(first, next) {
                    continue;
                }
                let clique = self.grow(first, next);
                if clique.len() > 2 {
                    self.add(clique);
                }
            }
        }
    }

    /// The order of the draws: next the variable with the most neighbors before
    /// it, among those the one with the smallest set, then the one whose set ends
    /// first. So a clique is drawn together, and in a graph whose circles all have
    /// a shortcut, as a path or a tree, no draw misses.
    fn order(&self, sets: &[(Expr, Parts)]) -> Vec<usize> {
        let keys: Vec<_> = sets
            .iter()
            .map(|(_, parts)| (count_of(parts), ends(parts).1, ends(parts).0))
            .collect();
        let key = |before: usize, at: usize| (before, Reverse(keys[at]), Reverse(at));
        // The number of neighbors of each that are in the order, `None` once it is.
        let mut before = vec![Some(0); self.near.len()];
        // The last variable that counted each.
        let mut counted = vec![usize::MAX; self.near.len()];
        // Also keys that a neighbor has made stale.
        let mut waiting: BinaryHeap<_> = (0..self.near.len()).map(|at| key(0, at)).collect();
        let mut order = Vec::with_capacity(self.near.len());
        while let Some((count, _, Reverse(at))) = waiting.pop() {
            if before[at] != Some(count) {
                continue;
            }
            before[at] = None;
            order.push(at);
            for next in self.neighbors(at) {
                if counted[next] != at
                    && let Some(count) = &mut before[next]
                {
                    counted[next] = at;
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
        self.cover();
        let order = self.order(&sets);
        let mut place = vec![0; order.len()];
        order
            .iter()
            .enumerate()
            .for_each(|(number, &at)| place[at] = number);
        // The positions of the members of each clique in the order, one clique after
        // the other, then for each variable those that only a pair joins it to.
        let mut earlier = Vec::new();
        let starts: Vec<usize> = self
            .cliques
            .iter()
            .map(|clique| {
                let start = earlier.len();
                earlier.extend(clique.iter().map(|&at| place[at]));
                earlier[start..].sort_unstable();
                start
            })
            .collect();
        let mut members = Vec::with_capacity(order.len());
        // The last variable that has each in one of its cliques.
        let mut grouped = vec![usize::MAX; order.len()];
        for (number, &at) in order.iter().enumerate() {
            let parts = &sets[at].1;
            let drawn = |number: &usize| &sets[order[*number]].1;
            let mut spans = SmallVec::<[_; 2]>::new();
            let mut taken = 0;
            for &clique in &self.of[at] {
                let start = starts[clique];
                let members = &earlier[start..start + self.cliques[clique].len()];
                let before = members.partition_point(|&other| other < number);
                // No more values are certain than there are members before.
                if before as u128 > taken {
                    taken = taken.max(at_least_taken(parts, members[..before].iter().map(drawn)));
                }
                spans.push(start..start + before);
                self.cliques[clique]
                    .iter()
                    .for_each(|&other| grouped[other] = at);
            }
            let start = earlier.len();
            for &other in &self.near[at] {
                if place[other] < number && grouped[other] != at {
                    if taken == 0 {
                        taken = at_least_taken(parts, [drawn(&place[other])].into_iter());
                    }
                    earlier.push(place[other]);
                }
            }
            spans.push(start..earlier.len());
            let choices = count_of(parts).checked_sub(taken)?;
            if choices == 0 {
                return None;
            }
            members.push((sets[at].0, parts.clone(), choices, spans));
        }
        Some(Unique::along(members, earlier))
    }
}

/// The members of both, which ascend.
fn common(first: &[usize], next: &[usize]) -> Vec<usize> {
    let mut next = next.iter().peekable();
    let both = first.iter().filter(|&each| {
        while next.next_if(|&other| other < each).is_some() {}
        next.peek() == Some(&each)
    });
    both.copied().collect()
}
