// SPDX-License-Identifier: MIT

//! The comparisons that every solution satisfies, as a graph, and whether they
//! contradict each other.
//!
//! Narrowing moves the bounds in a circle such as `a < b; b < a` by one each round, so
//! on wide variables it would not get to the end. A circle of comparisons of one order
//! with a strict one among them has no solution, whatever the widths.

use smallvec::SmallVec;

use super::Narrowed;
use crate::model::{BinaryOperator, Expr, Model, Node};

/// That `from` is at most `to` in every solution, or below it if `strict`.
#[derive(Clone, Copy)]
pub(crate) struct Comparison {
    pub(crate) from: Expr,
    pub(crate) to: Expr,
    pub(crate) strict: bool,
    /// Whether the order is that of two's complement numbers.
    pub(crate) signed: bool,
}

/// What `expr` says, if it is a `<` whose outcome `narrowed` has decided.
pub(crate) fn comparison(model: &Model, narrowed: &Narrowed, expr: Expr) -> Option<Comparison> {
    let Node::Binary {
        operator: operator @ (BinaryOperator::Less | BinaryOperator::LessSigned),
        left,
        right,
    } = *model.node(expr)
    else {
        return None;
    };
    // It is so in every solution: `left < right`, or else `right <= left`.
    let value = narrowed.decided(expr)??;
    let (from, to, strict) = match value {
        1 => (left, right, true),
        _ => (right, left, false),
    };
    let signed = operator == BinaryOperator::LessSigned;
    Some(Comparison {
        from,
        to,
        strict,
        signed,
    })
}

/// Whether the decided comparisons and equalities of `narrowed` go in a circle that
/// has a strict one, unsigned or signed.
pub(super) fn contradicts(model: &Model, narrowed: &Narrowed) -> bool {
    let mut comparisons = SmallVec::<[Comparison; 8]>::new();
    let mut equal = SmallVec::<[(Expr, Expr); 8]>::new();
    for &expr in &narrowed.graph.expressions {
        if let Some(found) = comparison(model, narrowed, expr) {
            comparisons.push(found);
        } else if let Node::Binary {
            operator: BinaryOperator::Equal,
            left,
            right,
        } = *model.node(expr)
            && narrowed.decided(expr) == Some(Some(1))
        {
            equal.push((left, right));
        }
    }
    [false, true].into_iter().any(|signed| {
        let of_order = comparisons.iter().filter(|c| c.signed == signed);
        // Without a strict one there is nothing to look for.
        if !of_order.clone().any(|c| c.strict) {
            return false;
        }
        let mut links: Vec<(Expr, Expr, bool)> =
            of_order.map(|c| (c.from, c.to, c.strict)).collect();
        // Equal values are in either order, whichever it is.
        for &(left, right) in &equal {
            links.extend([(left, right, false), (right, left, false)]);
        }
        has_strict_circle(&links)
    })
}

/// Whether a strict one of the `links`, each from, to and whether it is strict, is on
/// a circle: its start can then be reached from its end.
fn has_strict_circle(links: &[(Expr, Expr, bool)]) -> bool {
    let mut edges: Vec<(usize, usize)> = links
        .iter()
        .map(|&(from, to, _)| (from.index(), to.index()))
        .collect();
    edges.sort_unstable();
    let ends = edges.iter().map(|&(from, to)| from.max(to) + 1);
    let ends = ends.max().unwrap_or(0);
    // Where the edges of each end start.
    let mut starts = vec![0; ends + 1];
    for &(from, _) in &edges {
        starts[from + 1] += 1;
    }
    for at in 0..ends {
        starts[at + 1] += starts[at];
    }
    // For each end, the last search that came to it.
    let mut seen = vec![usize::MAX; ends];
    let mut left = Vec::new();
    let strict = links.iter().filter(|link| link.2);
    strict.enumerate().any(|(search, &(from, to, _))| {
        left.clear();
        left.push(to.index());
        seen[to.index()] = search;
        while let Some(at) = left.pop() {
            if at == from.index() {
                return true;
            }
            for &(_, next) in &edges[starts[at]..starts[at + 1]] {
                if std::mem::replace(&mut seen[next], search) != search {
                    left.push(next);
                }
            }
        }
        false
    })
}
