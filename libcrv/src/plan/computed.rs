// SPDX-License-Identifier: MIT

//! Which variables of a group a try computes, and from what.
//!
//! A node that has to have one value determines an operand in which it is
//! [invertible](is_invertible), given its other operands; that operand determines one
//! of its own, and so on down to a variable. Each such node determines at most one
//! variable, and no variable is needed, directly or through other computed ones, to
//! compute itself.
//!
//! A product or a left shift with several possibilities can start such a path too: a
//! try draws its value from its set and computes the variable from that. This is for
//! a product that is bounded where the factor's set cannot be: `v * 12 < 1200` has
//! more values of `v` apart than a set holds ranges.
//!
//! Of two factors that are both not known, `a * b == 64`, one is drawn and the other
//! computed from it, with the bits that [the drawn one can lose](factor_bits).

use std::cmp::Reverse;

use smallvec::SmallVec;

use crate::model::{Expr, Model, Node};
use crate::narrow::Narrowed;
use crate::rules::{factor_bits, is_invertible, lost_values};
use crate::set::Set;

/// What has to have a value before an item of a plan can get its own, as positions of
/// items.
pub(super) type Needs = SmallVec<[usize; 3]>;

/// Which variables to compute first. The ones with the most values for each choice of
/// the bits that the path loses, since that is the factor by which computing one raises
/// the chance that a try succeeds. Numbers of
/// values of one bit length count as equal at first, as narrowing can leave sets that
/// differ by a few values, and among those the variables outside every chain of
/// comparisons come first, which draws its variables in order. Then the exact number
/// decides, and then being outside every `unique`, whose value would have to differ
/// from the others by chance. Last, a path with fewer draws.
pub(super) type Rank = (Reverse<u32>, bool, Reverse<u128>, bool, u128);

/// A node of a path, the position of the operand that the path follows there, and the
/// [`lost_values`] of that operand.
type PathNode = (Expr, usize, Option<Box<Set>>);

/// How to get from the value of a node to that of a variable below it.
#[derive(Clone)]
pub(super) struct Computation {
    /// The value of the first node of the path; `None` if the try draws it.
    pub(super) value: Option<u64>,
    /// The number of choices of the bits that the whole path loses, without those of
    /// a drawn value, which its draw step counts.
    pub(super) draws: u64,
    /// Each node with the position of the operand to follow, from the node that has to
    /// be `value` down to the one that the variable is an operand of.
    pub(super) path: SmallVec<[PathNode; 2]>,
}

impl Computation {
    /// Whether a try draws anything for it: lost bits or the value it starts from.
    pub(super) fn has_draws(&self) -> bool {
        self.draws > 1 || self.value.is_none()
    }
}

/// One step down from a node to an operand, after the steps before it.
struct Link {
    previous: Option<usize>,
    expr: Expr,
    position: usize,
    /// The [`lost_values`] of the operand that is followed.
    lost: Option<Set>,
    /// The number of choices of the lost bits down to here.
    draws: u128,
}

/// Chooses the variables to compute. `items` are the variables and the evaluated nodes
/// of a group, ascending, and `starts` those of its nodes that have to have one value,
/// then the products and left shifts whose value can be drawn instead.
///
/// Gives the computation of each item, and puts into `needs` what a computed variable
/// has to wait for. A walk down from a start goes on only while its path has at most
/// `most` draws, which has to be enough for every path that `rank` accepts. A variable
/// that `rank` gives no rank, for the bits that its path loses, is drawn. The others are
/// chosen in order of their ranks. Also gives the number of operands that the walks
/// down from the starts went to, which is the work of this.
pub(super) fn choose(
    model: &Model,
    narrowed: &Narrowed,
    items: &[Expr],
    starts: &[Expr],
    most: u128,
    rank: impl Fn(usize, u128) -> Option<Rank>,
    needs: &mut [Needs],
) -> (Vec<Option<Computation>>, u64) {
    let mut walked = 0;
    let item = |expr: Expr| {
        let found = items.binary_search_by_key(&expr.index(), |each| each.index());
        found.expect("an operand with several possibilities is an item")
    };
    let value_of = |expr: Expr| narrowed.decided(expr).flatten();
    let mut links: Vec<Link> = Vec::new();
    // The rank of a variable, the variable, the start and the last link.
    let mut candidates = Vec::new();
    let mut seen = vec![usize::MAX; items.len()];
    let mut pending = Vec::new();
    // The number of values that a try draws a start from: 1 for a decided one.
    let drawn_from = |start: Expr| match value_of(start) {
        Some(_) => 1,
        None => narrowed.domain(start).values.count(),
    };
    for (number, &start) in starts.iter().enumerate() {
        // Every path of a drawn start has the draws of its value.
        let from = drawn_from(start);
        if from > most {
            continue;
        }
        pending.push((start, None));
        while let Some((expr, previous)) = pending.pop() {
            let node = model.node(expr);
            let operand = |operand: Expr| (model.width(operand), value_of(operand));
            for (position, followed) in node.operands().enumerate() {
                let invertible = is_invertible(node, position, value_of(expr), operand);
                let factor = (!invertible)
                    .then(|| {
                        let results = &narrowed.domain(expr).values;
                        factor_bits(node, results, model.width(expr))
                    })
                    .flatten();
                if !invertible && factor.is_none() || narrowed.decided(followed).is_some() {
                    continue;
                }
                let at = item(followed);
                // A node that is reached twice from one start has two paths down to
                // it, and neither is usable: where they part, the other operand
                // depends on what is looked for.
                if std::mem::replace(&mut seen[at], number) == number {
                    continue;
                }
                walked += 1;
                let values = &narrowed.domain(followed).values;
                let lost = factor.or_else(|| lost_values(node, position, operand, values));
                let above = previous.map_or(from, |link: usize| links[link].draws);
                let draws = above.saturating_mul(lost.as_ref().map_or(1, Set::count));
                if draws > most {
                    continue;
                }
                links.push(Link {
                    previous,
                    expr,
                    position,
                    lost,
                    draws,
                });
                let link = links.len() - 1;
                if let Node::Variable(_) = model.node(followed) {
                    candidates.extend(rank(at, draws).map(|rank| (rank, at, number, link)));
                } else {
                    pending.push((followed, Some(link)));
                }
            }
        }
    }
    candidates.sort_unstable();

    let mut computations: Vec<Option<Computation>> = items.iter().map(|_| None).collect();
    let mut used = vec![false; starts.len()];
    let mut dependencies = Dependencies::new(needs);
    for (_, variable, start, last) in candidates {
        if used[start] || computations[variable].is_some() {
            continue;
        }
        let mut path = SmallVec::new();
        let mut next = Some(last);
        while let Some(link) = next {
            let Link {
                expr,
                position,
                ref lost,
                ..
            } = links[link];
            path.push((expr, position, lost.clone().map(Box::new)));
            next = links[link].previous;
        }
        path.reverse();
        let mut side = Needs::new();
        for &(expr, position, _) in &path {
            let node = model.node(expr);
            let followed = node.operands().nth(position);
            let mut skipped = false;
            for operand in node.relevant_operands(value_of) {
                if !skipped && Some(operand) == followed {
                    skipped = true;
                } else if narrowed.decided(operand).is_none() {
                    side.push(item(operand));
                }
            }
        }
        // A drawn node no longer waits for its operands, and the variable waits for
        // its draw instead. Where a second path would give a node or a variable
        // below it another value, the two need each other, which is refused here.
        let value = value_of(starts[start]);
        let drawn = value.is_none().then(|| {
            let at = item(starts[start]);
            side.push(at);
            (at, dependencies.release(needs, at))
        });
        if !dependencies.add(needs, variable, side) {
            if let Some((at, released)) = drawn {
                let restored = dependencies.add(needs, at, released);
                debug_assert!(restored);
            }
            continue;
        }
        used[start] = true;
        // A chosen path has fewer draws than the variable has values, so that the
        // number fits.
        let draws = links[last].draws / drawn_from(starts[start]);
        let draws = u64::try_from(draws).expect("below 2^64");
        computations[variable] = Some(Computation { value, draws, path });
    }
    (computations, walked)
}

/// What items need of each other while computations are chosen, which has no cycle.
struct Dependencies {
    /// The items that need each item: `needs` turned around.
    users: Vec<Needs>,
    /// The search that last reached each item, from each end.
    reached: Vec<[usize; 2]>,
    searches: usize,
}

impl Dependencies {
    fn new(needs: &[Needs]) -> Dependencies {
        let mut users = vec![Needs::new(); needs.len()];
        for (item, operands) in needs.iter().enumerate() {
            for &operand in operands {
                users[operand].push(item);
            }
        }
        Dependencies {
            users,
            reached: vec![[0; 2]; needs.len()],
            searches: 0,
        }
    }

    /// Records that `item` needs nothing any more, and returns what it needed.
    fn release(&mut self, needs: &mut [Needs], item: usize) -> Needs {
        let released = std::mem::take(&mut needs[item]);
        for &operand in &released {
            self.users[operand].retain(|user| *user != item);
        }
        released
    }

    /// Records that `item`, which needs nothing yet, needs `operands`, unless one of
    /// them is `item` or needs it, directly or not. `false`: nothing is changed.
    ///
    /// Such a cycle is looked for from both ends in turn, up from `item` through what
    /// needs it and down from the operands through what they need, until the two meet
    /// or one end has nothing left. So the cost is that of the smaller end: in a chain
    /// of equalities one end stays short, whichever way the chain is built up.
    fn add(&mut self, needs: &mut [Needs], item: usize, operands: Needs) -> bool {
        const UP: usize = 0;
        const DOWN: usize = 1;
        if operands.contains(&item) {
            return false;
        }
        self.searches += 1;
        let search = self.searches;
        let mut pending = [vec![item], operands.to_vec()];
        self.reached[item][UP] = search;
        for &operand in &operands {
            self.reached[operand][DOWN] = search;
        }
        'search: loop {
            for (end, other) in [(UP, DOWN), (DOWN, UP)] {
                let Some(at) = pending[end].pop() else {
                    break 'search;
                };
                let next = if end == UP { &self.users } else { &*needs };
                for &next in &next[at] {
                    if self.reached[next][other] == search {
                        return false;
                    }
                    if std::mem::replace(&mut self.reached[next][end], search) != search {
                        pending[end].push(next);
                    }
                }
            }
        }
        for &operand in &operands {
            self.users[operand].push(item);
        }
        needs[item] = operands;
        true
    }
}
