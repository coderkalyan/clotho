// SPDX-License-Identifier: MIT

use smallvec::smallvec;

use super::{Choice, Row, Table, fit};
use crate::plan::weight::Weight;

/// A table of one set of inputs with a cell for each pair of items that `pairs`
/// lists, the two distributions having items of these weights.
fn rows(pairs: &[[usize; 2]], weights: [&[u32]; 2]) -> Vec<Row> {
    pairs
        .iter()
        .enumerate()
        .map(|(cell, pair)| {
            let choice = |dist: usize| {
                Some(Choice {
                    class: 0,
                    item: pair[dist],
                    weight: Weight::ONE.times(weights[dist][pair[dist]].into()),
                })
            };
            Row {
                valuation: 0,
                cell,
                choices: smallvec![choice(0), choice(1)],
            }
        })
        .collect()
}

fn assert_table(found: &Table, released: bool, expected: &[f64]) {
    let Table::Fitted(table, any) = found else {
        panic!("not fitted");
    };
    assert_eq!(*any, released);
    let total: f64 = table.iter().sum();
    assert_eq!(table.len(), expected.len());
    for (&p, &expected) in table.iter().zip(expected) {
        assert!((p / total - expected).abs() < 1e-8, "{table:?}");
    }
}

#[test]
fn weights_that_fix_the_table_need_no_counts() {
    // `a <= b` with 1:1 on `a` and 1:3 on `b`.
    let ordered = rows(&[[0, 0], [0, 1], [1, 1]], [&[1, 1], &[1, 3]]);
    assert_table(&fit(&ordered, None), false, &[0.25, 0.25, 0.5]);
}

#[test]
fn a_table_that_the_weights_leave_open_depends_on_the_counts() {
    let free = rows(&[[0, 0], [0, 1], [1, 0], [1, 1]], [&[1, 1], &[1, 1]]);
    assert!(matches!(fit(&free, None), Table::NeedsCounts));
    let counts = [2.0, 1.0, 1.0, 2.0];
    let third = 1.0 / 3.0;
    let sixth = 1.0 / 6.0;
    assert_table(
        &fit(&free, Some(&counts)),
        false,
        &[third, sixth, sixth, third],
    );
}

#[test]
fn weights_that_leave_a_cell_nothing_are_released() {
    // `a <= b` with 1:1 on both has all weights only without `a < b`.
    let ordered = rows(&[[0, 0], [0, 1], [1, 1]], [&[1, 1], &[1, 1]]);
    let third = 1.0 / 3.0;
    assert_table(&fit(&ordered, None), true, &[third; 3]);
}

#[test]
fn weights_that_cannot_be_met_are_released() {
    // `a == b` with 3:1 and 1:3.
    let same = rows(&[[0, 0], [1, 1]], [&[3, 1], &[1, 3]]);
    assert_table(&fit(&same, None), true, &[0.5, 0.5]);
}
