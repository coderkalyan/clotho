// SPDX-License-Identifier: MIT

//! Models come back from their bytes, and no other bytes make an invalid model.

// `variable_in` takes a list of ranges, and a list of one range is meant as written.
#![allow(clippy::single_range_in_vec_init)]

use std::collections::HashSet;
use std::panic::catch_unwind;

use super::*;
use crate::reference::{One, Problem, SplitMix64, require};
use crate::request::{Request, Value};

/// The model read back from the bytes of `model`, which has to be equal in every part.
fn assert_round_trip(model: &Model, description: &str) {
    let bytes = model.to_bytes();
    let read = Model::from_bytes(&bytes);
    assert_eq!(read.nodes(), model.nodes(), "{description}");
    assert_eq!(read.variables(), model.variables(), "{description}");
    assert_eq!(read.declared(), model.declared(), "{description}");
    assert_eq!(read.blocks(), model.blocks(), "{description}");
    for (id, _) in model.constraints() {
        assert_eq!(read.block(id), model.block(id), "{description}");
    }
    assert!(read.constraints().eq(model.constraints()), "{description}");
    assert_eq!(read.to_bytes(), bytes, "{description}");
}

/// The model that `bytes` are of, or `None` if reading them panics.
fn read(bytes: &[u8]) -> Option<Model> {
    catch_unwind(|| Model::from_bytes(bytes)).ok()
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
    m.has_value(a);
    let unique = m.unique(&[a, b, total]);
    let sum = m.sum(width(64), &[wide, entry, ones]);
    let below = m.less_equal(sum, max);
    for constraint in [inside, unique, below, below] {
        require(&mut m, constraint);
    }
    m.finish()
}

#[test]
fn models_come_back_from_their_bytes() {
    assert_round_trip(&Model::default(), "the empty model");
    assert_round_trip(&every_kind(), "every kind");
    let mut unary = HashSet::new();
    let mut binary = HashSet::new();
    let every = every_kind();
    // The random problems make no `has_value`, which only a list's expansion does.
    let mut models = vec![every.nodes().to_vec()];
    for number in 0..1000 {
        let problem = Problem::generate(number);
        assert_round_trip(&problem.model, &problem.description);
        models.push(problem.model.nodes().to_vec());
    }
    for nodes in &models {
        for (node, _) in nodes {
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

/// Changing what the bytes of a model are or mean needs a new [`FORMAT`], so that an
/// older version of the library refuses them. This fails on any change of the bytes of a
/// model with every kind of expression and every operator, which are spelled out here so
/// that their order in the enums does not matter to the model.
#[test]
fn format_number_follows_the_encoding() {
    type Binary = fn(&mut ModelBuilder, Expr, Expr) -> Expr;
    let mut m = ModelBuilder::new();
    let a = m.variable(width(4)).expr();
    let b = m.variable_in(width(4), &[1..=2, 9..=12]).expr();
    let p = m.variable(Width::BOOLEAN).expr();
    let q = m.variable(Width::BOOLEAN).expr();
    let binary: [Binary; 13] = [
        ModelBuilder::subtract,
        ModelBuilder::multiply,
        ModelBuilder::divide_unsigned,
        ModelBuilder::remainder_unsigned,
        ModelBuilder::divide_signed,
        ModelBuilder::remainder_signed,
        ModelBuilder::and,
        ModelBuilder::or,
        ModelBuilder::xor,
        ModelBuilder::shift_left,
        ModelBuilder::shift_right,
        ModelBuilder::shift_right_signed,
        ModelBuilder::concat,
    ];
    for apply in binary {
        apply(&mut m, a, b);
    }
    for apply in [
        ModelBuilder::equal,
        ModelBuilder::less,
        ModelBuilder::less_signed,
    ] {
        apply(&mut m, a, b);
    }
    for apply in [ModelBuilder::logical_and, ModelBuilder::logical_or] {
        apply(&mut m, p, q);
    }
    m.not(a);
    m.zero_extend(a, width(6));
    m.sign_extend(a, width(6));
    m.truncate(a, width(2));
    m.count_ones(a, width(3));
    m.has_value(a);
    m.constant(width(64), 0x0102_0304_0506_0708);
    m.select(p, a, b);
    m.inside(a, &[0..=3, 7..=9]);
    m.table(a, width(64), &[u64::MAX, 0, 5]);
    m.unique(&[a, b]);
    m.sum(width(4), &[a, b, a]);
    for operation in ListOperation::ALL {
        let operands: &[Expr] = match operation {
            ListOperation::Contains | ListOperation::Element => &[a],
            ListOperation::Unique => &[a, b],
            _ => &[],
        };
        let of = match operation {
            ListOperation::Unique | ListOperation::Contains => Width::BOOLEAN,
            _ => width(4),
        };
        m.list(*operation, of, p, operands);
    }
    let shared = m.list(ListOperation::Sum, width(4), p, &[]);
    m.list_over(shared, ListOperation::Product, width(4), p, &[]);
    m.output(a);
    m.output(p);
    let first = m.block();
    let second = m.block();
    m.constraint(second, p);
    m.constraint(first, q);
    let [one, other] = [0, 2].map(|number| m.variable_at(number).expect("made above"));
    m.solve_before(second, &[one], &[other]);
    let model = m.finish();
    let operators = |unary: bool| {
        let nodes = model.nodes().iter();
        let found = nodes.filter_map(|(node, _)| match node {
            Node::Unary { operator, .. } if unary => Some(*operator as u8),
            Node::Binary { operator, .. } if !unary => Some(*operator as u8),
            _ => None,
        });
        found.collect::<HashSet<_>>().len()
    };
    assert_eq!(operators(true), UnaryOperator::ALL.len());
    assert_eq!(operators(false), BinaryOperator::ALL.len());

    // FNV-1a, which is short and the same everywhere.
    let hash = model
        .to_bytes()
        .iter()
        .fold(0xcbf2_9ce4_8422_2325_u64, |hash, &byte| {
            (hash ^ u64::from(byte)).wrapping_mul(0x100_0000_01b3)
        });
    assert_eq!(
        (FORMAT, hash),
        (6, 0x06f3_9273_9cf2_ba7e),
        "the bytes of a model changed: increase FORMAT in bytes.rs, then update this value"
    );
}

#[test]
fn every_truncation_panics() {
    let generated = (0..20).map(|number| Problem::generate(number).model);
    for model in generated.chain([every_kind(), Model::default()]) {
        let bytes = model.to_bytes();
        for length in 0..bytes.len() {
            assert!(read(&bytes[..length]).is_none(), "{length}");
        }
        let longer = [&bytes[..], &[0]].concat();
        assert!(read(&longer).is_none(), "a trailing byte");
    }
}

#[test]
#[should_panic(expected = "where this version of the library reads format")]
fn another_format_is_reported() {
    let mut bytes = Model::default().to_bytes();
    bytes[0] ^= 2;
    Model::from_bytes(&bytes);
}

/// Changed bytes panic or the only bytes of another model, which can be solved.
#[test]
fn every_one_byte_change_panics_or_gives_a_model() {
    let mut m = ModelBuilder::new();
    let a = m.variable(width(3)).expr();
    let b = m.variable_in(width(3), &[1..=5]).expr();
    let sum = m.add(a, b);
    let four = m.constant(width(3), 4);
    let below = m.less(sum, four);
    let entry = m.table(a, width(3), &[1, 2]);
    let differ = m.unique(&[entry, b]);
    let either = m.logical_or(below, differ);
    let member = m.inside(sum, &[0..=1, 3..=3]);
    let chosen = m.select(either, member, below);
    require(&mut m, chosen);
    let mut bytes = m.finish().to_bytes();

    let mut generator = SplitMix64(0);
    let mut random = move || generator.next();
    let mut models = 0;
    for position in 0..bytes.len() {
        let original = bytes[position];
        for change in 1..=u8::MAX {
            bytes[position] = original ^ change;
            let Some(model) = read(&bytes) else {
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
            let _ = One::new(model).solve(request, &mut random);
            models += 1;
        }
        bytes[position] = original;
    }
    assert!(models > 0, "no change left a model");
}
