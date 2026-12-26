// SPDX-License-Identifier: MIT

use std::collections::{BTreeMap, BTreeSet};

use super::*;
use crate::budget::GUIDED_FIRST_LIMIT;
use crate::model::{Model, ModelBuilder};
use crate::random::{SplitMix64, Uniform};
use crate::reference::{Answer, One, answer, require};
use crate::request::{Request, Value};
use crate::settle::{Settled, settle};
use crate::width::Width;

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

/// The model narrowed, with every variable random.
fn narrow(model: &Model) -> Narrowed {
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let Ok(Settled::Open {
        values,
        constraints,
        ..
    }) = settle(model, request)
    else {
        panic!("something is left to solve");
    };
    let narrowed = Narrowed::new(model, &values, &constraints, &mut Budget::default());
    narrowed.expect("there are solutions")
}

/// `a < b < c`: a descent gives `a`, `b` and then `c` a value among those left, so
/// one alone gives the solutions with large values far more often than the others.
/// Taking one of several in proportion to their numbers of choices comes close to all
/// solutions equally often: the total variation distance is near that of the noise of
/// so many draws, about 0.04, and far below that of one descent.
#[test]
fn the_candidate_taken_by_weight_is_near_uniform() {
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = (0..3).map(|_| m.variable(width(3)).expr()).collect();
    for pair in [[x[0], x[1]], [x[1], x[2]]] {
        let less = m.less(pair[0], pair[1]);
        require(&mut m, less);
    }
    let model = m.finish().unwrap();
    let request = Request {
        values: &[Value::Random; 3],
        enabled: &[true; 2],
    };
    let Answer::Solutions(solutions) = answer(&model, request) else {
        panic!("a valid problem");
    };
    let state = narrow(&model);
    let mut stream = SplitMix64(1);
    let mut choose = Uniform::new(&mut stream);
    let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
    let draws = 100 * solutions.len() as u32;
    for _ in 0..draws {
        let found = draw(&model, &state, &x, &mut Budget::default(), &mut choose);
        let found = found.expect("every descent ends");
        let values = x
            .iter()
            .map(|&v| found.decided(v).flatten().expect("a value"));
        *counts.entry(values.collect()).or_default() += 1;
    }
    assert!(counts.keys().all(|values| solutions.contains(values)));
    let share = 1.0 / solutions.len() as f64;
    let distance: f64 = solutions
        .iter()
        .map(|values| {
            let count = counts.get(values).copied().unwrap_or(0);
            (f64::from(count) / f64::from(draws) - share).abs()
        })
        .sum::<f64>()
        / 2.0;
    assert!(distance < 0.12, "{distance}");
}

/// Eight regions of 32 pages, each of one page or more and none with its start inside
/// another, which values chosen one after the other almost never leave room for.
fn regions() -> Model {
    let mut m = ModelBuilder::new();
    let regions: Vec<[Expr; 2]> = (0..8)
        .map(|_| [(); 2].map(|()| m.variable(width(9)).expr()))
        .collect();
    let [one, pages] = [1, 32].map(|value| m.constant(width(9), value));
    for (i, &[start, size]) in regions.iter().enumerate() {
        let below = m.less(start, pages);
        require(&mut m, below);
        let least = m.less_equal(one, size);
        require(&mut m, least);
        let room = m.subtract(pages, start);
        let fits = m.less_equal(size, room);
        require(&mut m, fits);
        for (j, &[other, length]) in regions.iter().enumerate() {
            if i != j {
                let end = m.add(other, length);
                let before = m.less(start, other);
                let after = m.less(end, start);
                let apart = m.logical_or(before, after);
                require(&mut m, apart);
            }
        }
    }
    m.finish().unwrap()
}

/// Descents reach a solution of the regions within their budget, and another one each
/// time.
#[test]
fn descents_place_regions_that_must_not_overlap() {
    let model = regions();
    let variables: Vec<Expr> = model.variables().to_vec();
    let state = narrow(&model);
    let mut stream = SplitMix64(1);
    let mut choose = Uniform::new(&mut stream);
    let found: Vec<Vec<u64>> = (0..20)
        .filter_map(|_| {
            let mut budget = Budget::new(GUIDED_FIRST_LIMIT);
            let found = draw(&model, &state, &variables, &mut budget, &mut choose)?;
            let value = |&v: &Expr| found.decided(v).flatten().expect("a value");
            Some(variables.iter().map(value).collect())
        })
        .collect();
    assert!(found.iter().all(|values| model.accepts(values)));
    let distinct: BTreeSet<&Vec<u64>> = found.iter().collect();
    assert!(distinct.len() >= 15, "{} of 20", distinct.len());
}

/// Eight regions: tries almost never hit, and the values of a call that gives them up
/// still differ from call to call.
#[test]
fn draws_that_give_up_exact_tries_differ_between_calls() {
    let model = regions();
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut stream = SplitMix64(1);
    let mut random = move || stream.next();
    let mut found = BTreeSet::new();
    let mut approximate = 0;
    for _ in 0..20 {
        let solution = solver.solve(request, &mut random).expect("a solution");
        let solution = solution.expect("there are solutions");
        approximate += u32::from(solution.approximate);
        let values = solution.to_vec();
        assert!(solver.model().accepts(&values), "{values:?}");
        found.insert(values);
    }
    assert!(approximate >= 15, "the tries hit: {approximate}");
    assert!(found.len() >= 15, "{} solutions", found.len());
}

/// `a < b < a + 5` at 32 and 64 bits: tries hit once in 2^30 and less, and no split
/// helps, as every box near the diagonal is as sparse. A guided draw takes one of the
/// values of `a`, which leaves four of `b`, so `b - a` is near uniform over 1 to 4.
#[test]
fn a_narrow_band_is_drawn_near_uniform() {
    for bits in [32, 64] {
        let mut m = ModelBuilder::new();
        let [a, b] = [(); 2].map(|()| m.variable(width(bits)).expr());
        let less = m.less(a, b);
        require(&mut m, less);
        let five = m.constant(width(bits), 5);
        let end = m.add(a, five);
        let near = m.less(b, end);
        require(&mut m, near);
        let mut solver = One::new(m.finish().unwrap());
        let request = Request {
            values: &[Value::Random; 2],
            enabled: &[true; 2],
        };
        let mut stream = SplitMix64(1);
        let mut random = move || stream.next();
        let mut counts = [0u32; 4];
        for _ in 0..200 {
            let solution = solver.solve(request, &mut random).expect("a solution");
            let values = solution.expect("there are solutions").to_vec();
            assert!(solver.model().accepts(&values), "{values:?}");
            let apart = values[1].wrapping_sub(values[0]);
            counts[usize::try_from(apart - 1).expect("at most 4")] += 1;
        }
        // 50 each with a standard deviation of about 6.
        assert!(
            counts.iter().all(|&count| (25..=75).contains(&count)),
            "{bits} bits: {counts:?}"
        );
    }
}

/// Preparing finds that exact tries do not succeed for the regions, so a call takes
/// no words for tries, only for its guided draw: far fewer than the thousands of
/// tries within its limit of work would.
#[test]
fn no_call_tries_what_preparing_could_not_draw() {
    let model = regions();
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut stream = SplitMix64(1);
    let mut words = 0u32;
    let mut random = || {
        words += 1;
        stream.next()
    };
    for _ in 0..5 {
        let solution = solver.solve(request, &mut random).expect("a solution");
        assert!(solution.expect("there are solutions").approximate);
    }
    assert!(words / 5 < 2_000, "{} words a call", words / 5);
}
