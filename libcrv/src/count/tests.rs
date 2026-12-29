// SPDX-License-Identifier: MIT

//! The formulas of [`group`] against the solutions by enumeration.

use super::group;
use crate::budget::Budget;
use crate::dist;
use crate::model::{Expr, ModelBuilder, Node};
use crate::narrow::Narrowed;
use crate::random::SplitMix64;
use crate::request::Value;
use crate::width::Width;

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

/// Random groups of each shape: variables of 4 bits with sets of up to three ranges,
/// distinct, in a chain or with a bounded sum.
#[test]
fn the_formulas_count_what_enumeration_does() {
    let mut random = SplitMix64(1);
    let mut below = move |n: u64| random.below(n);
    let (mut formula, mut checked) = ([0; 3], 0);
    for problem in 0..3000 {
        let shape = problem % 3;
        let mut m = ModelBuilder::new();
        let word = width(4);
        let count = 2 + below(3) as usize;
        let variables: Vec<Expr> = (0..count).map(|_| m.variable(word).expr()).collect();
        let mut constraints = Vec::new();
        // Sets that are equal or apart for `unique`, any for the others.
        let split = 1 + below(15);
        for &x in &variables {
            let ranges = if shape == 0 {
                if below(2) == 0 {
                    std::iter::once(0..=split - 1).collect::<Vec<_>>()
                } else {
                    std::iter::once(split..=15).collect::<Vec<_>>()
                }
            } else {
                (0..1 + below(3))
                    .map(|_| {
                        let low = below(16);
                        low..=low + below(16 - low)
                    })
                    .collect()
            };
            constraints.push(m.inside(x, &ranges));
        }
        match shape {
            0 => constraints.push(m.unique(&variables)),
            1 => {
                let mut order = variables.clone();
                let at = below(count as u64) as usize;
                order.rotate_left(at);
                for pair in order.windows(2) {
                    constraints.push(if below(2) == 0 {
                        m.less(pair[0], pair[1])
                    } else {
                        m.less_equal(pair[0], pair[1])
                    });
                }
            }
            _ => {
                let wide: Vec<Expr> = (variables.iter())
                    .map(|&x| m.zero_extend(x, width(8)))
                    .collect();
                let total = m.sum(width(8), &wide);
                let bound = m.constant(width(8), below(60));
                constraints.push(match below(3) {
                    0 => m.less(total, bound),
                    1 => m.less(bound, total),
                    _ => m.less_equal(total, bound),
                });
            }
        }
        let model = m.finish();
        // Constants are settled, as for a call.
        let values: Vec<Value> = (model.nodes().iter())
            .map(|(node, _)| match *node {
                Node::Constant(value) => Value::Known(value),
                _ => Value::Random,
            })
            .collect();
        let mut work = Budget::new(u64::MAX);
        let Some(narrowed) = Narrowed::new(&model, &values, &constraints, &mut work) else {
            continue;
        };
        let (_, groups) = narrowed.remaining(&model, &variables);
        for each in &groups {
            let Some(size) = dist::combinations(&narrowed, each, u64::MAX) else {
                continue;
            };
            let mut buffer = Vec::new();
            let all = (size, u64::MAX);
            let expected = dist::solutions(&model, &narrowed, each, all, &mut buffer, &mut work);
            // With nothing left to enumerate, only a formula answers.
            let found = group(&model, &narrowed, each, &mut 0, &mut buffer);
            if let Some(found) = found {
                assert_eq!(found, expected as f64, "problem {problem}: {constraints:?}");
                formula[shape as usize] += u32::from(!each.unsettled.is_empty());
                checked += 1;
            }
        }
    }
    assert!(
        formula.iter().all(|&shape| shape > 200),
        "{formula:?} of {checked}"
    );
}
