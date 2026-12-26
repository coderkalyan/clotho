// SPDX-License-Identifier: MIT

//! Every decision that a try of a [`Split`] can make is walked: every solution has to
//! come out with the probability `1 / W` and nothing else may come out (18.5.9).

use crate::reference::settle;
use crate::settle::Open;
use std::collections::BTreeMap;
use std::sync::Mutex;

use super::*;
use crate::budget::SPLIT_LIMIT;
use crate::draw::tests::{Fraction, check_tree, walk};
use crate::model::{Model, ModelBuilder};
use crate::reference::{Problem, for_seeds, group_solutions, require};
use crate::request::{Request, Value};
use crate::width::Width;

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

fn narrow(model: &Model, request: Request) -> Option<Narrowed> {
    let Ok(Some((values, Open { constraints, .. }))) = settle(model, request) else {
        return None;
    };
    Narrowed::new(model, &values, &constraints, &mut Budget::default())
}

fn narrow_random(model: &Model) -> Option<Narrowed> {
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    narrow(
        model,
        Request {
            values: &values,
            enabled: &enabled,
        },
    )
}

/// `count` variables of `bits` bits, each, with its lowest bit flipped, less than
/// the next with its lowest bit flipped. That is as sparse as a chain, which would be
/// drawn directly.
fn chain(bits: u32, count: usize) -> Model {
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = (0..count).map(|_| m.variable(width(bits)).expr()).collect();
    let one = m.constant(width(bits), 1);
    let flipped: Vec<Expr> = x.iter().map(|&x| m.xor(x, one)).collect();
    for pair in flipped.windows(2) {
        let less = m.less(pair[0], pair[1]);
        require(&mut m, less);
    }
    m.finish()
}

/// `(x & (x - 1)) == 0`: the powers of two and 0.
fn powers_of_two(bits: u32) -> Model {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(bits)).expr();
    let one = m.constant(width(bits), 1);
    let below = m.subtract(x, one);
    let and = m.and(x, below);
    let zero = m.constant(width(bits), 0);
    let equal = m.equal(and, zero);
    require(&mut m, equal);
    m.finish()
}

/// With `s` 0, `a < b` and `c < d`, which share nothing once `s` is decided.
fn falls_apart() -> Model {
    let mut m = ModelBuilder::new();
    let s = m.variable(width(1)).expr();
    let [a, b, c, d] = [(); 4].map(|()| m.variable(width(2)).expr());
    let zero = m.constant(width(1), 0);
    let apart = m.equal(s, zero);
    let first = m.less(a, b);
    let second = m.less(c, d);
    let both = m.logical_and(first, second);
    let sum = m.add(a, c);
    let linked = m.equal(sum, d);
    let chosen = m.select(apart, both, linked);
    require(&mut m, chosen);
    m.finish()
}

/// Splits leaves, the oldest first, `splits` times or as long as there is one.
fn force(splitter: &mut Splitter, splits: usize) {
    let mut at = 0;
    for _ in 0..splits {
        while at < splitter.split.parts.len() {
            if matches!(splitter.split.parts[at].kind, Kind::Leaf { .. }) {
                break;
            }
            at += 1;
        }
        if at == splitter.split.parts.len() {
            break;
        }
        splitter.split_leaf(at, &mut Budget::default());
    }
}

/// The values of the variables of `group` that a try of `split` gives.
fn attempt(
    model: &Model,
    group: &Group,
    split: &Split,
    choose: &mut impl Choose,
) -> Option<Vec<u64>> {
    let mut buffer = vec![None; model.nodes().len()];
    let mut solution = vec![0; model.variables().len()];
    let mut work = Budget::default();
    split
        .attempt(model, &mut buffer, choose, &mut solution, &mut work)
        .ok()?;
    let values = group.variables.iter().map(|&v| solution[number(model, v)]);
    Some(values.collect())
}

/// What walking splits went through.
#[derive(Debug, Default)]
struct Seen {
    walked: u32,
    rounded: u32,
    apart: u32,
    dead: u32,
}

impl Seen {
    fn add(&mut self, other: &Seen) {
        self.walked += other.walked;
        self.rounded += other.rounded;
        self.apart += other.apart;
        self.dead += other.dead;
    }
}

/// Walks splits of each group of `model` with several numbers of splits and several
/// sizes of the mantissa.
fn check_splits(model: &Model, narrowed: &Narrowed, description: &str, seen: &mut Seen) {
    for group in narrowed.groups(model) {
        let Some(plan) = Plan::new(model, narrowed, &group) else {
            continue;
        };
        if plan.bound().is_none_or(|bound| bound > 4096) {
            continue;
        }
        let solutions = group_solutions(model, narrowed, &group);
        for bits in [64, 4, 3] {
            for splits in [1, 2, 3, 6, 100] {
                let mut splitter = Splitter::new(model, narrowed, &group, plan.clone(), bits);
                force(&mut splitter, splits);
                let parts = &splitter.split.parts;
                let weight = parts[0].weight;
                let apart = parts.iter().any(|p| matches!(p.kind, Kind::And { .. }));
                let rounded = parts.iter().any(|p| !p.coins.is_empty());
                let finished = splitter.finish();
                if weight == Weight::default() {
                    assert!(solutions.is_empty(), "{description}");
                    seen.dead += 1;
                    continue;
                }
                let bound = u128::from(weight.mantissa) << weight.exponent;
                let Some(tree) = walk(|d| attempt(model, &group, &finished, d)) else {
                    continue;
                };
                check_tree(&tree, &solutions, bound).unwrap_or_else(|problem| {
                    panic!("{bits} bits, {splits} splits: {problem}\n{description}")
                });
                seen.walked += 1;
                seen.apart += u32::from(apart);
                seen.rounded += u32::from(rounded);
            }
        }
    }
}

#[test]
fn every_solution_of_a_split_is_equally_likely() {
    let mut seen = Seen::default();
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(3)).expr());
    let times = m.multiply(x, y);
    let four = m.constant(width(3), 4);
    let equal = m.equal(times, four);
    require(&mut m, equal);
    let product = m.finish();
    let models = [
        ("powers of two", powers_of_two(5)),
        ("a < b", chain(4, 2)),
        ("a < b < c", chain(3, 3)),
        ("a < b < c < d", chain(3, 4)),
        ("x * y == 4", product),
        ("falls apart", falls_apart()),
    ];
    for (name, model) in &models {
        let narrowed = narrow_random(model).expect("there are solutions");
        check_splits(model, &narrowed, name, &mut seen);
    }
    let total = Mutex::new(seen);
    for_seeds(0..600, |seed| {
        let problem = Problem::generate(seed);
        let Some(narrowed) = narrow(&problem.model, problem.request()) else {
            return;
        };
        let mut seen = Seen::default();
        check_splits(&problem.model, &narrowed, &problem.description, &mut seen);
        total
            .lock()
            .expect("no panic with the lock held")
            .add(&seen);
    });
    let seen = total.into_inner().expect("no panic with the lock held");
    println!("{seen:?}");
    assert!(seen.walked > 500, "{seen:?}");
    assert!(
        seen.rounded > 50 && seen.apart > 50 && seen.dead > 0,
        "{seen:?}"
    );
}

/// The walk has to reject a sampler that tries a half again after it missed, as that
/// makes the solutions of the half that misses more often more likely.
#[test]
fn trying_a_half_again_would_be_biased() {
    let model = chain(3, 2);
    let narrowed = narrow_random(&model).unwrap();
    let group = &narrowed.groups(&model)[0];
    let plan = Plan::new(&model, &narrowed, group).unwrap();
    let mut splitter = Splitter::new(&model, &narrowed, group, plan, 64);
    force(&mut splitter, 1);
    let weight = splitter.split.parts[0].weight;
    let split = splitter.finish();
    let Kind::Or { branches, .. } = &split.parts[0].kind else {
        panic!("one split");
    };
    let mut buffer = vec![None; model.nodes().len()];
    let tree = walk(|decisions| {
        let unit = decisions.below_wide(branches.last().unwrap().end);
        let branch = branches[branches.partition_point(|branch| branch.end <= unit)];
        let Kind::Leaf { plan, .. } = &split.parts[branch.node].kind else {
            panic!("a leaf");
        };
        let hit = (0..2).any(|_| plan.attempt(&model, &mut buffer, decisions));
        hit.then(|| plan.values(&buffer).collect())
    })
    .expect("a small tree");
    let solutions = group_solutions(&model, &narrowed, group);
    let bound = u128::from(weight.mantissa);
    check_tree(&tree, &solutions, bound).expect_err("biased");
}

/// Rounding up and its coin give the number again: the weight is at least the value,
/// and passing the coin has the probability of value over weight.
#[test]
fn a_rounded_weight_and_its_coin_give_the_value() {
    for bits in 1..=4 {
        for value in 1..200u128 {
            let mut coins = Coins::new();
            let weight = round(value, 0, bits, &mut coins);
            let ceiling = u128::from(weight.mantissa) << weight.exponent;
            assert!(weight.mantissa >> bits == 0 && ceiling >= value, "{value}");
            assert_eq!(coins.is_empty(), ceiling == value, "{value} to {bits} bits");
            let Some(&coin) = coins.first() else { continue };
            let tree = walk(|d| coin.pass(d).then(Vec::new)).expect("a small tree");
            assert_eq!(
                tree.hit(),
                Fraction::new(value, ceiling),
                "{value} to {bits} bits"
            );
        }
    }
}

/// Exponents far beyond 128 bits, and weights whose sum or product would not fit.
#[test]
fn weights_and_coins_do_not_overflow() {
    let largest = Weight {
        exponent: 0,
        mantissa: u64::MAX,
    };
    let mut coins = Coins::new();
    let square = product([largest, largest].into_iter(), 64, &mut coins);
    assert_eq!((square.exponent, square.mantissa), (64, u64::MAX));
    let mut coins = Coins::new();
    let weight = round(u128::MAX, 0, 64, &mut coins);
    assert_eq!((weight.exponent, weight.mantissa), (65, 1 << 63));
    // The coin of this rounding refuses one in 2^128.
    assert_eq!(coins[0].value, u128::MAX);

    // `value / 2^300`: the blocks above the low 64 bits have to be 0.
    let coin = Coin {
        value: 5,
        ceiling: 1,
        shift: 300,
    };
    for (last, block, passes) in [(4, 0, true), (5, 0, false), (4, 1, false)] {
        let mut counts = Vec::new();
        let mut choose = Script {
            answer: |count: u128| {
                counts.push(count);
                if counts.len() < 5 { block } else { last }
            },
        };
        assert_eq!(coin.pass(&mut choose), passes);
        if passes {
            // 236 bits of zeros and the low 64.
            assert_eq!(counts, [1 << 64, 1 << 64, 1 << 64, 1 << 44, 1 << 64]);
        }
    }
}

struct Script<F: FnMut(u128) -> u64> {
    answer: F,
}

impl<F: FnMut(u128) -> u64> Choose for Script<F> {
    fn below(&mut self, count: u128) -> u64 {
        (self.answer)(count)
    }
}

/// The split of the one group of `model`, with the default limits.
fn split_of(model: &Model, limit: u64) -> (Narrowed, Group, Plan, Outcome) {
    let narrowed = narrow_random(model).expect("narrowing proves nothing");
    let group = narrowed.groups(model).swap_remove(0);
    let plan = Plan::new(model, &narrowed, &group).expect("values to draw");
    let outcome = Split::of(
        model,
        &narrowed,
        &group,
        &plan,
        &mut Budget::new(limit),
        groups_of_box,
    );
    (narrowed, group, plan, outcome)
}

/// Tries until one hits, and returns the values, which have to satisfy the model.
fn draw(model: &Model, group: &Group, split: &Split, choose: &mut impl Choose) -> Vec<u64> {
    let values = (0..10_000).find_map(|_| attempt(model, group, split, choose));
    let values = values.expect("a try in 10,000 hits");
    assert!(model.accepts(&values), "{values:?}");
    values
}

#[test]
fn a_plan_that_hits_often_is_not_split() {
    let (.., outcome) = split_of(&chain(32, 2), SPLIT_LIMIT);
    assert!(matches!(outcome, Outcome::Keep));
}

/// Values drawn one by one are a power of two once in 2^27 tries.
#[test]
fn powers_of_two_are_split_and_equally_likely() {
    let model = powers_of_two(32);
    let (_, group, _, outcome) = split_of(&model, SPLIT_LIMIT);
    let Outcome::Split(split) = outcome else {
        panic!("not split");
    };
    // What is kept does not include the boxes that splitting narrowed.
    let boxes = split.parts.iter();
    let kept = boxes.filter(|part| matches!(part.kind, Kind::Leaf { open: Some(_), .. }));
    assert_eq!(kept.count(), 0);
    let mut stream = SplitMix64(1);
    let mut random = move || stream.next();
    let mut choose = Uniform::new(&mut random);
    let mut counts = BTreeMap::new();
    let draws = 3300;
    for _ in 0..draws {
        let values = draw(&model, &group, &split, &mut choose);
        *counts.entry(values[0]).or_insert(0u32) += 1;
    }
    assert_eq!(counts.len(), 33);
    let expected = f64::from(draws) / 33.0;
    let statistic: f64 = counts
        .values()
        .map(|&count| (f64::from(count) - expected).powi(2) / expected)
        .sum();
    // Exceeded by a chi-square variable of 32 degrees of freedom once in 10^6.
    assert!(statistic < 90.0, "{statistic}");
}

/// Eight increasing 32-bit values are one tuple in 8! of all.
#[test]
fn a_long_chain_is_split_alike_every_time() {
    let model = chain(32, 8);
    let draws = || {
        let (_, group, _, outcome) = split_of(&model, SPLIT_LIMIT);
        let Outcome::Split(split) = outcome else {
            panic!("not split");
        };
        let mut stream = SplitMix64(1);
        let mut random = move || stream.next();
        let mut choose = Uniform::new(&mut random);
        (0..100)
            .map(|_| draw(&model, &group, &split, &mut choose))
            .collect::<Vec<_>>()
    };
    assert_eq!(draws(), draws());
}

/// A split that the limit cuts short is still a sampler of the solutions.
#[test]
fn a_split_cut_short_gives_solutions() {
    let model = chain(32, 6);
    let (_, group, _, outcome) = split_of(&model, 6_000);
    let Outcome::Split(split) = outcome else {
        panic!("not split");
    };
    let mut stream = SplitMix64(1);
    let mut random = move || stream.next();
    let mut choose = Uniform::new(&mut random);
    for _ in 0..50 {
        draw(&model, &group, &split, &mut choose);
    }
}

/// `x < y` and, signed, `y < x` for values that are not negative: narrowing creeps
/// one value at a time and the two orders make no circle, but every half is soon
/// empty.
#[test]
fn splitting_proves_that_there_is_no_solution() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| {
        m.variable_in(width(8), std::slice::from_ref(&(0..=127)))
            .expr()
    });
    let (below, above) = (m.less(x, y), m.less_signed(y, x));
    for less in [below, above] {
        require(&mut m, less);
    }
    let model = m.finish();
    let (.., outcome) = split_of(&model, SPLIT_LIMIT);
    assert!(matches!(outcome, Outcome::NoSolution));
}

/// Children whose weights differ by more than 64 bits: the small one has one unit,
/// which its coin makes its weight again.
#[test]
fn children_of_far_apart_weights_keep_their_shares() {
    let model = chain(3, 2);
    let narrowed = narrow_random(&model).unwrap();
    let group = &narrowed.groups(&model)[0];
    let plan = Plan::new(&model, &narrowed, group).unwrap();
    let mut splitter = Splitter::new(&model, &narrowed, group, plan, 64);
    force(&mut splitter, 1);
    let weights = [(200, 1 << 63), (100, 7)];
    for (part, (exponent, mantissa)) in splitter.split.parts[1..].iter_mut().zip(weights) {
        part.weight = Weight { exponent, mantissa };
    }
    splitter.weigh(0);
    let root = &splitter.split.parts[0];
    let Kind::Or { branches, .. } = &root.kind else {
        panic!("one split");
    };
    // The units are 2^63 and 1, at the exponent of the larger child.
    let total = (1 << 63) + 1;
    assert_eq!(
        (root.weight.exponent, u128::from(root.weight.mantissa)),
        (200, total)
    );
    assert_eq!(branches[1].end, total);
    let coin = Coin {
        value: 7,
        ceiling: 1,
        shift: 100,
    };
    assert_eq!(branches[1].coin, coin);
}

/// A flag and a wide index say which of a few small regions an address is in: with
/// the flag 1 the index is 0 and the address is outside all regions, else it is in
/// the region at the index. Halving the address or the index leaves both kinds open;
/// the flag, which has few values, decides which constraints hold.
fn regions() -> Model {
    let mut m = ModelBuilder::new();
    let address = m.variable(width(32)).expr();
    let index = m.variable(width(32)).expr();
    let flag = m.variable(width(1)).expr();
    let number = |m: &mut ModelBuilder, value: u64| m.constant(width(32), value);
    let end = number(&mut m, 1 << 21);
    let below = m.less(address, end);
    require(&mut m, below);
    let zero = number(&mut m, 0);
    let is_zero = m.equal(index, zero);
    let ten = number(&mut m, 10);
    let listed = m.less(index, ten);
    let mut start = number(&mut m, 9 << 15);
    let mut outside = is_zero;
    for region in 0..10 {
        let first = number(&mut m, region << 15);
        let last = number(&mut m, (region << 15) + 511);
        let after = m.less(last, address);
        let before = m.less(address, first);
        let apart = m.logical_or(after, before);
        outside = m.logical_and(outside, apart);
        let at = number(&mut m, region);
        let here = m.equal(index, at);
        start = m.select(here, first, start);
    }
    let length = number(&mut m, 512);
    let limit = m.add(start, length);
    let from = m.less_equal(start, address);
    let to = m.less(address, limit);
    let within = m.logical_and(from, to);
    let inside = m.logical_and(listed, within);
    let none = m.constant(width(1), 0);
    let chosen = m.equal(flag, none);
    let constraint = m.select(chosen, inside, outside);
    require(&mut m, constraint);
    m.finish()
}

#[test]
fn a_variable_with_few_values_is_split_first() {
    let model = regions();
    let (_, group, _, outcome) = split_of(&model, SPLIT_LIMIT);
    let Outcome::Split(split) = outcome else {
        panic!("not split");
    };
    let mut stream = SplitMix64(1);
    let mut random = move || stream.next();
    let mut choose = Uniform::new(&mut random);
    let hits = (0..1000)
        .filter(|_| attempt(&model, &group, &split, &mut choose).is_some())
        .count();
    assert!(hits > 100, "{hits}");
}
