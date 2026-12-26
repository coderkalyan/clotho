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
/// a circle: both of its ends are then in one strongly connected component. The time
/// is that of sorting the links.
fn has_strict_circle(links: &[(Expr, Expr, bool)]) -> bool {
    // The ends, numbered by their place among themselves.
    let mut ends: Vec<usize> = links
        .iter()
        .flat_map(|&(from, to, _)| [from.index(), to.index()])
        .collect();
    ends.sort_unstable();
    ends.dedup();
    let place = |expr: Expr| ends.binary_search(&expr.index()).expect("an end");
    let mut edges: Vec<(usize, usize)> = links
        .iter()
        .map(|&(from, to, _)| (place(from), place(to)))
        .collect();
    edges.sort_unstable();
    let component = components(ends.len(), &edges);
    let mut strict = links.iter().filter(|link| link.2);
    strict.any(|&(from, to, _)| component[place(from)] == component[place(to)])
}

/// The strongly connected component of each of `count` vertices with these `edges`,
/// ascending, as the vertex that the search came to first (Tarjan).
fn components(count: usize, edges: &[(usize, usize)]) -> Vec<usize> {
    const NONE: usize = usize::MAX;
    // Where the edges of each vertex start.
    let mut starts = vec![0; count + 1];
    for &(from, _) in edges {
        starts[from + 1] += 1;
    }
    for at in 0..count {
        starts[at + 1] += starts[at];
    }
    // When each vertex was come to, and the earliest of those that it leads back to.
    let mut order = vec![NONE; count];
    let mut low = vec![0; count];
    let mut component = vec![NONE; count];
    // The vertices without a component yet, and the path of the search, each with its
    // next edge.
    let (mut open, mut path) = (Vec::new(), Vec::<(usize, usize)>::new());
    let mut reached = 0;
    for root in 0..count {
        let mut enter = (order[root] == NONE).then_some(root);
        loop {
            if let Some(vertex) = enter.take() {
                order[vertex] = reached;
                low[vertex] = reached;
                reached += 1;
                open.push(vertex);
                path.push((vertex, starts[vertex]));
            }
            let Some((vertex, edge)) = path.last_mut() else {
                break;
            };
            let vertex = *vertex;
            if *edge < starts[vertex + 1] {
                let next = edges[*edge].1;
                *edge += 1;
                if order[next] == NONE {
                    enter = Some(next);
                } else if component[next] == NONE {
                    low[vertex] = low[vertex].min(order[next]);
                }
                continue;
            }
            path.pop();
            if low[vertex] == order[vertex] {
                while let Some(member) = open.pop() {
                    component[member] = vertex;
                    if member == vertex {
                        break;
                    }
                }
            }
            if let Some(&(before, _)) = path.last() {
                low[before] = low[before].min(low[vertex]);
            }
        }
    }
    component
}
