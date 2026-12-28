// SPDX-License-Identifier: MIT

//! Comparisons that contradict each other.
//!
//! Narrowing moves the bounds in a circle such as `a < b; b < a` by one each round, so
//! on wide variables it would not get to the end. A circle of comparisons of one order
//! with a strict one among them has no solution, whatever the widths.
//!
//! Only comparisons and equalities that hold in every solution count, so one under
//! `||` or `->` takes part only if narrowing decides it.

use smallvec::SmallVec;

use super::Narrowed;
use crate::model::{BinaryOperator, Expr, Model, Node};

/// That the first is at most the second in every solution, or below it if the flag
/// is set.
type Link = (Expr, Expr, bool);

/// The link that `left < right`, decided as `value`, gives: `left` is below `right`,
/// or else `right` is at most `left`.
pub(crate) fn link(left: Expr, right: Expr, value: u64) -> Link {
    match value {
        1 => (left, right, true),
        _ => (right, left, false),
    }
}

/// The operator and the operands of `node` if it is a comparison or an equality, the
/// expressions that [`contradicts`] reads once they are decided.
pub(super) fn relation(node: &Node) -> Option<(BinaryOperator, Expr, Expr)> {
    match *node {
        Node::Binary {
            operator:
                operator @ (BinaryOperator::Equal | BinaryOperator::Less | BinaryOperator::LessSigned),
            left,
            right,
        } => Some((operator, left, right)),
        _ => None,
    }
}

/// Whether the decided comparisons and equalities of `narrowed` go in a circle that
/// has a strict one, unsigned or signed.
pub(super) fn contradicts(model: &Model, narrowed: &Narrowed) -> bool {
    // The links of the unsigned order and of the signed one. Few are kept without an
    // allocation, as every narrowing looks for them.
    let mut orders: [SmallVec<[Link; 4]>; 2] = Default::default();
    let mut equal = SmallVec::<[(Expr, Expr); 4]>::new();
    for (&expr, domain) in narrowed.graph.expressions.iter().zip(&narrowed.domains) {
        let Some((operator, left, right)) = relation(model.node(expr)) else {
            continue;
        };
        let Some(Some(value)) = domain.as_only() else {
            continue;
        };
        if operator == BinaryOperator::Equal {
            if value == 1 {
                equal.push((left, right));
            }
            continue;
        }
        let found = link(left, right, value);
        orders[usize::from(operator == BinaryOperator::LessSigned)].push(found);
    }
    orders.into_iter().any(|mut links| {
        // Without a strict one there is nothing to look for.
        if !links.iter().any(|link| link.2) {
            return false;
        }
        // Equal values are at most each other in either order.
        for &(left, right) in &equal {
            links.extend([(left, right, false), (right, left, false)]);
        }
        has_strict_circle(&links)
    })
}

/// Whether a strict one of the `links` is on a circle: both of its ends are then in
/// one strongly connected component. The time is that of sorting the links.
fn has_strict_circle(links: &[Link]) -> bool {
    // A circle has a link that does not go to a later expression.
    if links.iter().all(|&(from, to, _)| from.index() < to.index()) {
        return false;
    }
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
