// SPDX-License-Identifier: MIT

//! Models come back from their bytes, and no other bytes make an invalid model.

// `variable_in` takes a list of ranges, and a list of one range is meant as written.
#![allow(clippy::single_range_in_vec_init)]

use std::collections::HashSet;

use super::*;
use crate::reference::{Problem, SplitMix64, require};
use crate::request::{Request, Value};
use crate::solver::Solver;

/// The model that `bytes` were written from, which has to be equal in every part.
fn assert_round_trip(model: &Model, description: &str) {
    let bytes = model.to_bytes();
    let read = Model::from_bytes(&bytes).expect(description);
    assert_eq!(read.nodes(), model.nodes(), "{description}");
    assert_eq!(read.variables(), model.variables(), "{description}");
    assert_eq!(read.declared(), model.declared(), "{description}");
    assert_eq!(read.blocks(), model.blocks(), "{description}");
    for (id, _) in model.constraints() {
        assert_eq!(read.block(id), model.block(id), "{description}");
    }
    assert!(read.constraints().eq(model.constraints()), "{description}");
    assert_eq!(read.orderings(), model.orderings(), "{description}");
    assert_eq!(read.dists(), model.dists(), "{description}");
    assert_eq!(read.softs(), model.softs(), "{description}");
    assert_eq!(read.disables(), model.disables(), "{description}");
    assert_eq!(read.to_bytes(), bytes, "{description}");
}

fn width(bits: u32) -> Width {
    Width::new(bits).unwrap()
}

/// A model with every kind of expression, and numbers as wide as they get.
fn every_kind() -> Model {
    let mut m = ModelBuilder::new();
    let a = m.variable(width(4)).expr();
    let b = m.variable_in(width(4), &[1..=2, 9..=12]).expr();
    let wide = m.variable(width(64)).expr();
    let condition = m.variable(Width::BOOLEAN).expr();
    let max = m.constant(width(64), u64::MAX);
    let difference = m.subtract(a, b);
    let inverted = m.not(difference);
    let chosen = m.select(condition, inverted, a);
    let inside = m.inside(chosen, &[0..=3, 7..=15]);
    let entry = m.table(a, width(64), &[u64::MAX, 0, 5]);
    let total = m.sum(width(4), &[a, b, chosen]);
    let ones = m.count_ones(total, width(64));
    let unique = m.unique(&[a, b, total]);
    let sum = m.sum(width(64), &[wide, entry, ones]);
    let below = m.less_equal(sum, max);
    for constraint in [inside, unique, below, below] {
        require(&mut m, constraint);
    }
    let block = m.block();
    let [first, second] = [(); 2].map(|()| m.variable(width(4)));
    m.solve_before(block, &[first, second], &[second]);
    m.solve_before(block, &[], &[first]);
    let low = m.constant(width(4), 3);
    let item = |range, per| crate::model::DistItem {
        range,
        weight: low,
        per,
    };
    let known = crate::model::DistRange::Values { low, high: a };
    let items = [
        item(known, crate::model::Per::Value),
        item(crate::model::DistRange::Default, crate::model::Per::Range),
    ];
    m.dist_signed(block, Some(condition), b, &items);
    m.dist(block, None, a, &items[..1]);
    let third = m.variable(width(4));
    m.disable_soft(block, Some(condition), &[third]);
    m.soft(block, Some(condition), below);
    m.soft_dist(block, None, b, &items[..1]);
    m.disable_soft(block, None, &[]);
    m.finish().unwrap()
}

#[test]
fn models_come_back_from_their_bytes() {
    assert_round_trip(&Model::default(), "the empty model");
    assert_round_trip(&every_kind(), "every kind");
    let mut unary = HashSet::new();
    let mut binary = HashSet::new();
    for number in 0..1000 {
        let problem = Problem::generate(number);
        assert_round_trip(&problem.model, &problem.description);
        for (node, _) in problem.model.nodes() {
            match node {
                Node::Unary { operator, .. } => {
                    unary.insert(*operator);
                }
                Node::Binary { operator, .. } => {
                    binary.insert(*operator);
                }
                _ => {}
            }
        }
    }
    assert_eq!(unary.len(), UnaryOperator::ALL.len());
    assert_eq!(binary.len(), BinaryOperator::ALL.len());
}

#[test]
fn every_truncation_is_an_error() {
    let generated = (0..20).map(|number| Problem::generate(number).model);
    for model in generated.chain([every_kind(), Model::default()]) {
        let bytes = model.to_bytes();
        for length in 0..bytes.len() {
            assert!(Model::from_bytes(&bytes[..length]).is_err(), "{length}");
        }
        let longer = [&bytes[..], &[0]].concat();
        assert!(Model::from_bytes(&longer).is_err(), "a trailing byte");
    }
}

/// Changed bytes are an error or the only bytes of another model, which can be solved.
#[test]
fn every_one_byte_change_is_an_error_or_a_model() {
    let mut m = ModelBuilder::new();
    let first = m.variable(width(3));
    let second = m.variable_in(width(3), &[1..=5]);
    let (a, b) = (first.expr(), second.expr());
    let block = m.block();
    m.solve_before(block, &[first], &[second]);
    let one = m.constant(width(3), 1);
    let item = crate::model::DistItem {
        range: crate::model::DistRange::Values { low: one, high: a },
        weight: one,
        per: crate::model::Per::Value,
    };
    m.dist(block, None, b, &[item]);
    let small = m.less(a, b);
    m.soft(block, None, small);
    m.disable_soft(block, None, &[first]);
    let sum = m.add(a, b);
    let four = m.constant(width(3), 4);
    let below = m.less(sum, four);
    let entry = m.table(a, width(3), &[1, 2]);
    let differ = m.unique(&[entry, b]);
    let either = m.logical_or(below, differ);
    let member = m.inside(sum, &[0..=1, 3..=3]);
    let chosen = m.select(either, member, below);
    require(&mut m, chosen);
    let mut bytes = m.finish().unwrap().to_bytes();

    let mut generator = SplitMix64(0);
    let mut random = move || generator.next();
    let mut models = 0;
    for position in 0..bytes.len() {
        let original = bytes[position];
        for change in 1..=u8::MAX {
            bytes[position] = original ^ change;
            let Ok(model) = Model::from_bytes(&bytes) else {
                continue;
            };
            assert_eq!(model.to_bytes(), bytes, "byte {position} ^ {change}");
            let values = vec![Value::Random; model.variables().len()];
            // A changed byte can ask for billions of empty blocks, one flag each.
            if model.blocks() > 1000 {
                continue;
            }
            let enabled = vec![true; model.blocks()];
            let request = Request {
                values: &values,
                enabled: &enabled,
            };
            // Only that it returns matters.
            let _ = Solver::new(model).solve(request, &mut random);
            models += 1;
        }
        bytes[position] = original;
    }
    assert!(models > 0, "no change left a model");
}
