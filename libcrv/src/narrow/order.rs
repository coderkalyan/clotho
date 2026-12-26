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
/// a circle: both of its ends are then in one strongly connected component (R. Tarjan,
/// "Depth-first search and linear graph algorithms", 1972).
fn has_strict_circle(links: &[(Expr, Expr, bool)]) -> bool {
    let mut ends: Vec<usize> = links
        .iter()
        .flat_map(|&(from, to, _)| [from.index(), to.index()])
        .collect();
    ends.sort_unstable();
    ends.dedup();
    let vertex = |expr: Expr| ends.binary_search(&expr.index()).expect("an end");
    let mut edges: Vec<(usize, usize)> = links
        .iter()
        .map(|&(from, to, _)| (vertex(from), vertex(to)))
        .collect();
    edges.sort_unstable();
    // Where the edges of each vertex start.
    let start: Vec<usize> = (0..=ends.len())
        .map(|v| edges.partition_point(|&(from, _)| from < v))
        .collect();

    const NONE: usize = usize::MAX;
    let (mut order, mut low) = (vec![NONE; ends.len()], vec![0; ends.len()]);
    let mut component = vec![NONE; ends.len()];
    let mut open = Vec::new();
    // The path of the search: each vertex with its next edge.
    let mut path = Vec::new();
    let mut visited = 0;
    for root in 0..ends.len() {
        if order[root] != NONE {
            continue;
        }
        path.push((root, start[root]));
        while let Some(&(at, edge)) = path.last() {
            if order[at] == NONE {
                (order[at], low[at]) = (visited, visited);
                visited += 1;
                open.push(at);
            }
            if edge < start[at + 1] {
                path.last_mut().expect("the vertex at hand").1 += 1;
                let to = edges[edge].1;
                if order[to] == NONE {
                    path.push((to, start[to]));
                } else if component[to] == NONE {
                    low[at] = low[at].min(order[to]);
                }
                continue;
            }
            path.pop();
            if let Some(&(parent, _)) = path.last() {
                low[parent] = low[parent].min(low[at]);
            }
            if low[at] == order[at] {
                while let Some(member) = open.pop() {
                    component[member] = at;
                    if member == at {
                        break;
                    }
                }
            }
        }
    }
    links
        .iter()
        .any(|&(from, to, strict)| strict && component[vertex(from)] == component[vertex(to)])
}
