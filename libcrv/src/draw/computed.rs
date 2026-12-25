// SPDX-License-Identifier: MIT

//! Which variables of a group a try computes, and from what.
//!
//! A node that has to have one value determines an operand in which it is
//! [invertible](is_invertible), given its other operands; that operand determines one
//! of its own, and so on down to a variable. Each such node determines at most one
//! variable, and no variable is needed, directly or through other computed ones, to
//! compute itself.

use std::cmp::Reverse;

use smallvec::SmallVec;

use crate::model::{Expr, Model, Node};
use crate::narrow::Narrowed;
use crate::rules::is_invertible;

/// What has to have a value before an item of a plan can get its own, as positions of
/// items.
pub(super) type Needs = SmallVec<[usize; 3]>;

/// How to get from the value of a node to that of a variable below it.
pub(super) struct Computation {
    /// The value of the first node of the path.
    pub(super) value: u64,
    /// Each node with the position of the operand to follow, from the node that has to
    /// be `value` down to the one that the variable is an operand of.
    pub(super) path: SmallVec<[(Expr, usize); 2]>,
}

/// One step down from a node to an operand, after the steps before it.
struct Link {
    previous: Option<usize>,
    expr: Expr,
    position: usize,
}

/// Chooses the variables to compute. `items` are the variables and the evaluated nodes
/// of a group, ascending, `starts` those of its nodes that have to have one value, and
/// `count` the number of values of the variable at a position of `items`.
///
/// Gives the computation of each item, and puts into `needs` what a computed variable
/// has to wait for. The variables with the most values are chosen first, since that is
/// the factor by which computing one raises the chance that a try succeeds.
pub(super) fn choose(
    model: &Model,
    narrowed: &Narrowed,
    items: &[Expr],
    starts: &[Expr],
    count: impl Fn(usize) -> u128,
    needs: &mut [Needs],
) -> Vec<Option<Computation>> {
    let item = |expr: Expr| {
        let found = items.binary_search_by_key(&expr.index(), |each| each.index());
        found.expect("an operand with several possibilities is an item")
    };
    let value_of = |expr: Expr| narrowed.decided(expr).flatten();
    let mut links: Vec<Link> = Vec::new();
    // The number of values of a variable, the variable, the start and the last link.
    let mut candidates = Vec::new();
    let mut seen = vec![usize::MAX; items.len()];
    let mut pending = Vec::new();
    for (number, &start) in starts.iter().enumerate() {
        pending.push((start, None));
        while let Some((expr, previous)) = pending.pop() {
            let node = model.node(expr);
            let operand = |operand: Expr| (model.width(operand), value_of(operand));
            for (position, followed) in node.operands().enumerate() {
                if !is_invertible(node, position, value_of(expr), operand)
                    || narrowed.decided(followed).is_some()
                {
                    continue;
                }
                let at = item(followed);
                // A node that is reached twice from one start has two paths down to
                // it, and neither is usable: where they part, the other operand
                // depends on what is looked for.
                if std::mem::replace(&mut seen[at], number) == number {
                    continue;
                }
                links.push(Link {
                    previous,
                    expr,
                    position,
                });
                let link = links.len() - 1;
                if let Node::Variable(_) = model.node(followed) {
                    candidates.push((Reverse(count(at)), at, number, link));
                } else {
                    pending.push((followed, Some(link)));
                }
            }
        }
    }
    candidates.sort_unstable();

    let mut computations: Vec<Option<Computation>> = items.iter().map(|_| None).collect();
    let mut used = vec![false; starts.len()];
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
        if depends_on(needs, &side, variable) {
            continue;
        }
        used[start] = true;
        needs[variable] = side;
        let value = value_of(starts[start]).expect("a start has one value");
        computations[variable] = Some(Computation { value, path });
    }
    computations
}

/// Whether one of `items` is `target` or needs it, directly or not.
fn depends_on(needs: &[Needs], items: &[usize], target: usize) -> bool {
    let mut seen = vec![false; needs.len()];
    let mut pending = items.to_vec();
    while let Some(item) = pending.pop() {
        if item == target {
            return true;
        }
        if !std::mem::replace(&mut seen[item], true) {
            pending.extend_from_slice(&needs[item]);
        }
    }
    false
}
