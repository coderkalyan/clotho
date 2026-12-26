// SPDX-License-Identifier: MIT

//! Which variables of a group a try computes, and from what.
//!
//! A node that has to have one value determines an operand in which it is
//! [invertible](is_invertible), given its other operands; that operand determines one
//! of its own, and so on down to a variable. Each such node determines at most one
//! variable, and no variable is needed, directly or through other computed ones, to
//! compute itself.
//!
//! A product that has to have one value also gives a factor when it is not invertible
//! in it, because the other factor may be even: there are then up to `2^k` values,
//! and a try chooses one of `2^k` numbers ([`factor_of`](crate::rules::factor_of)).
//! `k` is the most that any value of the other factor allows, so it is the same in
//! every try.

use std::cmp::Reverse;

use smallvec::SmallVec;

use super::window::Window;

use crate::model::{BinaryOperator, Expr, Model, Node};
use crate::narrow::Narrowed;
use crate::rules::is_invertible;
use crate::set::Set;
use crate::width::Width;

/// What has to have a value before an item of a plan can get its own, as positions of
/// items.
pub(super) type Needs = SmallVec<[usize; 3]>;

/// Which variables to compute first: those outside every `unique`, whose value would
/// have to differ from the others by chance, and among these the ones with the most
/// values, since that is the factor by which computing one raises the chance that a
/// try succeeds.
pub(super) type Rank = (bool, Reverse<u128>);

/// How a try gets the value of a variable that it does not draw from its set.
#[derive(Clone, Debug)]
pub(super) enum Computation {
    /// From a node that has to have one value.
    Inversion(Inversion),
    /// From the [`Window`] that two bounds leave it.
    Window(Window),
}

/// How to get from the value of a node to that of a variable below it.
#[derive(Clone, Debug)]
pub(super) struct Inversion {
    /// The value of the first node of the path.
    pub(super) value: u64,
    /// Each node with the position of the operand to follow, from the node that has to
    /// be `value` down to the one that the variable is an operand of.
    pub(super) path: SmallVec<[(Expr, usize); 2]>,
    /// `Some(k)`: the first node is a product from which a try chooses the followed
    /// factor among `2^k` numbers. The other nodes are inverted.
    pub(super) factor: Option<u32>,
}

/// One step down from a node to an operand, after the steps before it.
struct Link {
    previous: Option<usize>,
    expr: Expr,
    position: usize,
    /// [`Inversion::factor`] of the paths that start here.
    factor: Option<u32>,
}

/// The `k` for choosing a factor of a product of this width that has to be `product`,
/// when the other factor has one of `values`: the most trailing zeros that such a
/// value can have and still divide `product` into a multiple.
fn factor_bits(product: u64, values: &Set, width: Width) -> u32 {
    // A number from `low` to `high` is a multiple of `2^k` for a `k` up to the
    // highest bit in which `low - 1` and `high` differ; 0 is one for every `k`.
    let most = values
        .ranges()
        .iter()
        .map(|range| match range.low.checked_sub(1) {
            Some(below) => 63 - (below ^ range.high).leading_zeros(),
            None => width.bits(),
        });
    let most = most.max().unwrap_or(0);
    // Nor does a value have more than the lowest bit that all values have set.
    let zeros = product.trailing_zeros().min(values.ones().trailing_zeros());
    zeros.min(most).min(width.bits())
}

/// Chooses the variables to compute. `items` are the variables and the evaluated nodes
/// of a group, ascending, and `starts` those of its nodes that have to have one value.
///
/// Gives the computation of each item, and puts into `needs` what a computed variable
/// has to wait for. A variable that `rank` gives no rank is drawn by another step.
/// The others are chosen in order of their ranks, which hold the number of values that
/// computing the variable saves a try from choosing among: all of them, or for a
/// factor chosen among `2^k` numbers, that many times fewer. A factor is not chosen
/// this way unless that saves something.
pub(super) fn choose(
    model: &Model,
    narrowed: &Narrowed,
    items: &[Expr],
    starts: &[Expr],
    rank: impl Fn(usize) -> Option<Rank>,
    windows: Vec<(Expr, Window)>,
    needs: &mut [Needs],
) -> Vec<Option<Computation>> {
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
    for (number, &start) in starts.iter().enumerate() {
        pending.push((start, None));
        while let Some((expr, previous)) = pending.pop() {
            let node = model.node(expr);
            let operand = |operand: Expr| (model.width(operand), value_of(operand));
            for (position, followed) in node.operands().enumerate() {
                let invertible = is_invertible(node, position, value_of(expr), operand);
                // A factor of a product that has one value by itself. Reached from
                // above, its value is not one, and `k` would be the width.
                let other = match node {
                    Node::Binary {
                        operator: BinaryOperator::Multiply,
                        left,
                        right,
                    } if !invertible && previous.is_none() => {
                        Some(if position == 0 { *right } else { *left })
                    }
                    _ => None,
                };
                // An operand of another node may not be part of what is narrowed.
                if !(invertible || other.is_some()) || narrowed.decided(followed).is_some() {
                    continue;
                }
                let factor = other.map(|other| {
                    let product = value_of(expr).expect("a start has one value");
                    let values = &narrowed.domain(other).values;
                    factor_bits(product, values, model.width(expr))
                });
                let at = item(followed);
                // A node that is reached twice from one start has two paths down to
                // it, and neither is usable: where they part, the other operand
                // depends on what is looked for.
                if std::mem::replace(&mut seen[at], number) == number {
                    continue;
                }
                let factor = previous.map_or(factor, |link: usize| links[link].factor);
                links.push(Link {
                    previous,
                    expr,
                    position,
                    factor,
                });
                let link = links.len() - 1;
                if let Node::Variable(_) = model.node(followed) {
                    let rank = rank(at).and_then(|(distinct, Reverse(count))| {
                        let saved = match factor {
                            Some(k) if count <= 1 << k => return None,
                            Some(k) => count >> k,
                            None => count,
                        };
                        Some((distinct, Reverse(saved)))
                    });
                    candidates.extend(rank.map(|rank| (rank, at, number, link)));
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
            path.push((links[link].expr, links[link].position));
            next = links[link].previous;
        }
        path.reverse();
        let mut side = Needs::new();
        for &(expr, position) in &path {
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
        if !dependencies.add(needs, variable, side) {
            continue;
        }
        used[start] = true;
        let value = value_of(starts[start]).expect("a start has one value");
        computations[variable] = Some(Computation::Inversion(Inversion {
            value,
            path,
            factor: links[last].factor,
        }));
    }
    // Then windows, which choose among fewer values than the variable has, where no
    // equality gives the value.
    for (variable, window) in windows {
        let at = item(variable);
        let narrows = rank(at).is_some_and(|(_, Reverse(count))| window.count < count);
        if !narrows || computations[at].is_some() {
            continue;
        }
        let low = (narrowed.decided(window.low).is_none()).then(|| item(window.low));
        if dependencies.add(needs, at, low.into_iter().collect()) {
            computations[at] = Some(Computation::Window(window));
        }
    }
    computations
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
