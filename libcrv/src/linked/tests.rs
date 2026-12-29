// SPDX-License-Identifier: MIT

//! [`table`] on two distributions whose items are single values, against maximum
//! flow: the weights can all be met if the flow from the values of one through the
//! tuples to those of the other takes all of it, in whole numbers.

use smallvec::smallvec;

use super::{Table, Tuple, table};
use crate::random::SplitMix64;

/// Whether `supply` can all be moved to `demand`, of the same sum, along the `edges`,
/// which take any amount.
fn all_flows(mut supply: Vec<u64>, mut demand: Vec<u64>, edges: &[(usize, usize)]) -> bool {
    let mut flow = vec![0u64; edges.len()];
    loop {
        // A path from a value with supply left to one with demand left: forward along
        // any edge, backward along one with flow.
        let mut from: Vec<Option<usize>> = vec![None; supply.len() + demand.len()];
        let mut pending: Vec<usize> = (0..supply.len()).filter(|&i| supply[i] > 0).collect();
        let mut reached = vec![false; from.len()];
        pending.iter().for_each(|&i| reached[i] = true);
        let mut end = None;
        while let Some(node) = pending.pop() {
            if node >= supply.len() && demand[node - supply.len()] > 0 {
                end = Some(node);
                break;
            }
            for (edge, &(a, b)) in edges.iter().enumerate() {
                let b = supply.len() + b;
                let next = if node == a {
                    b
                } else if node == b && flow[edge] > 0 {
                    a
                } else {
                    continue;
                };
                if !std::mem::replace(&mut reached[next], true) {
                    from[next] = Some(edge);
                    pending.push(next);
                }
            }
        }
        let Some(end) = end else {
            return supply.iter().all(|&left| left == 0);
        };
        let sources = supply.len();
        let other = |node: usize, edge: usize| {
            let (a, b) = edges[edge];
            if node == a { sources + b } else { a }
        };
        let mut amount = demand[end - supply.len()];
        let mut node = end;
        while let Some(edge) = from[node] {
            // Against the flow, at most what there is.
            if node < supply.len() {
                amount = amount.min(flow[edge]);
            }
            node = other(node, edge);
        }
        amount = amount.min(supply[node]);
        supply[node] -= amount;
        demand[end - supply.len()] -= amount;
        let mut node = end;
        while let Some(edge) = from[node] {
            if node < supply.len() {
                flow[edge] -= amount;
            } else {
                flow[edge] += amount;
            }
            node = other(node, edge);
        }
    }
}

#[test]
fn the_weights_are_met_exactly_where_maximum_flow_meets_them() {
    let mut counts = [0; 2];
    for seed in 0..4000 {
        let mut random = SplitMix64(seed);
        let sides = [(); 2].map(|()| 2 + random.below(5) as usize);
        let density = 1 + random.below(4);
        let edges: Vec<(usize, usize)> = (0..sides[0])
            .flat_map(|a| (0..sides[1]).map(move |b| (a, b)))
            .filter(|_| random.below(4) < density)
            .collect();
        if edges.is_empty() {
            continue;
        }
        let weights = sides.map(|n| {
            let weight = |_| 1 + random.below(if seed % 2 == 0 { 3 } else { 50 });
            (0..n).map(weight).collect::<Vec<u64>>()
        });
        // A value in no tuple takes no part.
        let present = |axis: usize, value: usize| {
            let at = |&(a, b): &(usize, usize)| [a, b][axis] == value;
            edges.iter().any(at)
        };
        let part =
            |axis: usize, value: usize| u64::from(present(axis, value)) * weights[axis][value];
        let total = [0, 1].map(|axis| (0..sides[axis]).map(|v| part(axis, v)).sum::<u64>());
        let scaled = |axis: usize| {
            let each = (0..sides[axis]).map(|v| part(axis, v) * total[1 - axis]);
            each.collect::<Vec<u64>>()
        };
        let meetable = all_flows(scaled(0), scaled(1), &edges);

        let tuples: Vec<Tuple> = edges
            .iter()
            .map(|&(a, b)| Tuple {
                values: smallvec![a as u64, b as u64],
                items: smallvec![smallvec![a], smallvec![b]],
            })
            .collect();
        let real = weights
            .clone()
            .map(|side| side.iter().map(|&w| w as f64).collect::<Vec<f64>>());
        match table(&tuples, &real) {
            Table::Fitted(found) => {
                assert!(
                    meetable,
                    "seed {seed}: a table for weights that cannot be met"
                );
                for axis in 0..2 {
                    for value in 0..sides[axis] {
                        let sum: f64 = (tuples.iter().zip(&found))
                            .filter(|(t, _)| t.values[axis] == value as u64)
                            .map(|(_, &p)| p)
                            .sum();
                        let target = part(axis, value) as f64 / total[axis] as f64;
                        assert!((sum - target).abs() <= 1e-5 * target, "seed {seed}");
                    }
                }
            }
            Table::Unmet(found) => {
                assert!(
                    !meetable,
                    "seed {seed}: weights that can be met are left out"
                );
                let sum: f64 = found.iter().sum();
                assert!((sum - 1.0).abs() < 1e-9, "seed {seed}: {sum}");
            }
            Table::NotFound => panic!("seed {seed}: nothing found, meetable {meetable}"),
        }
        counts[usize::from(meetable)] += 1;
    }
    assert!(counts.iter().all(|&count| count > 500), "{counts:?}");
}

/// The table over `edges` for the weights of each value, which all have to be met.
fn fitted(edges: &[[u64; 2]], weights: [&[u32]; 2]) -> Vec<f64> {
    let tuples: Vec<Tuple> = edges
        .iter()
        .map(|&values| Tuple {
            values: smallvec![values[0], values[1]],
            items: values
                .iter()
                .map(|&value| smallvec![value as usize])
                .collect(),
        })
        .collect();
    let weights = weights.map(|side| side.iter().copied().map(f64::from).collect::<Vec<f64>>());
    match table(&tuples, &weights) {
        Table::Fitted(found) => found,
        _ => panic!("no table"),
    }
}

fn assert_table(found: &[f64], expected: &[f64]) {
    for (found, expected) in found.iter().zip(expected) {
        assert!(
            (found - expected).abs() <= 1e-5 * expected,
            "{found} for {expected}"
        );
    }
    assert_eq!(found.len(), expected.len());
}

/// (2, 0) has to get nothing, which scaling comes to too slowly while it is left in.
/// Among the four that are free, an even start stays even.
#[test]
fn an_even_table_leaves_out_what_has_to_get_nothing() {
    let edges = [[0, 0], [0, 1], [1, 0], [1, 1], [2, 0], [2, 2]];
    let found = fitted(&edges, [&[1, 2, 1], &[1, 2, 1]]);
    let expected = [1.0 / 12.0, 1.0 / 6.0, 1.0 / 6.0, 1.0 / 3.0, 0.0, 0.25];
    assert_table(&found, &expected);
}

/// (0, 1) is to get 1 in 200000, which scaling does not come to in its rounds, so the
/// table of the linear program is taken.
#[test]
fn what_scaling_cannot_reach_comes_from_the_linear_program() {
    let found = fitted(&[[0, 0], [0, 1], [1, 1]], [&[1, 1], &[99_999, 100_001]]);
    assert_table(&found, &[0.499995, 0.000005, 0.5]);
}
