// SPDX-License-Identifier: MIT

//! `solve ... before` (18.5.9) through [`Solver`](crate::Solver): the distributions
//! that the LRM and the rulings on it fix, circles, and random problems against the
//! enumeration of [`weighted`].

use std::collections::BTreeMap;

use crate::budget::{DRAW_LIMIT, with_limits_divided};
use crate::model::{BlockId, DistItem, Expr, Model, ModelBuilder, Variable};
use crate::reference::{One, SplitMix64, assert_distribution, heights, preferences, weighted};
use crate::request::{Link, Part, Request, Value};
use crate::solver::{SolveError, Solver};
use crate::width::Width;

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

fn variables<const N: usize>(m: &mut ModelBuilder, bits: u32) -> [(Variable, Expr); N] {
    [(); N].map(|()| {
        let variable = m.variable(width(bits));
        (variable, variable.expr())
    })
}

/// `expr == value`.
fn is(m: &mut ModelBuilder, expr: Expr, value: u64) -> Expr {
    let value = m.constant(m.width(expr), value);
    m.equal(expr, value)
}

/// `expr dist {value := weight, ...}` with constant items, in `block`.
fn dist(m: &mut ModelBuilder, block: BlockId, expr: Expr, items: &[(u64, u64)]) {
    let items: Vec<DistItem> = items
        .iter()
        .map(|&(value, weight)| {
            let (value, weight) = (
                m.constant(m.width(expr), value),
                m.constant(width(8), weight),
            );
            m.value_item(expr, value, weight)
        })
        .collect();
    m.dist(block, &[], expr, &items);
}

/// How often each result of `draws` calls has `holds`, and whether any call was
/// approximate. Every result has to satisfy the model.
fn share(model: Model, values: &[Value], draws: u32, holds: fn(&[u64]) -> bool) -> (f64, bool) {
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values,
        enabled: &enabled,
    };
    let checked = model.clone();
    let mut solver = One::new(model);
    let mut source = SplitMix64(3);
    let mut random = move || source.next();
    let (mut count, mut approximate) = (0, false);
    for _ in 0..draws {
        let drawn = solver.solve(request, &mut random).expect("no error");
        let drawn = drawn.expect("a solution");
        assert!(checked.accepts(drawn.values), "{:?}", drawn.values);
        approximate |= drawn.approximate.is_some();
        count += u32::from(holds(drawn.values));
    }
    (f64::from(count) / f64::from(draws), approximate)
}

fn near(share: f64, expected: f64) -> bool {
    (share - expected).abs() < 0.02
}

/// `s -> d == 0; solve s before d;` of 18.5.9: `s` is 1 in half of the calls, not in
/// one of 2^32 + 1.
#[test]
fn a_variable_solved_first_is_uniform_over_its_values() {
    let mut m = ModelBuilder::new();
    let [(s, se)] = variables(&mut m, 1);
    let [(d, de)] = variables(&mut m, 32);
    let block = m.block();
    let zero = is(&mut m, de, 0);
    let implies = m.implies(se, zero);
    m.constraint(block, implies);
    m.solve_before(block, &[s], &[d]);
    let (found, approximate) = share(m.finish(), &[Value::Random; 2], 8000, |v| v[0] == 1);
    assert!(near(found, 0.5) && !approximate, "{found}");
}

/// `solve a before x; a -> x[0] < ... < x[9]` with 4-bit `x`: `a` is 1 in half of
/// the calls, also with limits so small that the sorted elements are not drawn
/// exactly, as the steps that are completed keep their values.
#[test]
fn a_later_step_that_runs_out_of_work_keeps_the_earlier_ones() {
    let model = || {
        let mut m = ModelBuilder::new();
        let [(a, ae)] = variables(&mut m, 1);
        let x: [(Variable, Expr); 10] = variables(&mut m, 4);
        let block = m.block();
        for pair in x.windows(2) {
            let less = m.less(pair[0].1, pair[1].1);
            let implies = m.implies(ae, less);
            m.constraint(block, implies);
        }
        let after: Vec<Variable> = x.iter().map(|&(x, _)| x).collect();
        m.solve_before(block, &[a], &after);
        m.finish()
    };
    let values = [Value::Random; 11];
    let (found, approximate) = share(model(), &values, 2000, |v| v[0] == 1);
    assert!(near(found, 0.5) && !approximate, "{found}");
    for divisor in [30, 300, 3000] {
        with_limits_divided(divisor, || {
            let (found, _) = share(model(), &values, 2000, |v| v[0] == 1);
            assert!((found - 0.5).abs() < 0.05, "divided by {divisor}: {found}");
        });
    }
}

/// `solve a before b, c;` where no `b` and `c` go with `a == 2`, which narrowing does
/// not show: `a` is 0 or 1, each in half of the calls, however many solutions each
/// has.
#[test]
fn a_value_that_cannot_be_completed_is_not_one_of_the_step() {
    let mut m = ModelBuilder::new();
    let [(a, ae), (b, be), (c, ce)] = variables(&mut m, 2);
    let block = m.block();
    let three = is(&mut m, ae, 3);
    let not_three = m.logical_not(three);
    m.constraint(block, not_three);
    let none = is(&mut m, ae, 0);
    let [first, second] = [be, ce].map(|e| is(&mut m, e, 0));
    let both = m.logical_and(first, second);
    let one_way = m.implies(none, both);
    m.constraint(block, one_way);
    let two = is(&mut m, ae, 2);
    let differ = m.xor(be, ce);
    let odd = is(&mut m, differ, 1);
    let same = m.equal(be, ce);
    let never = m.logical_and(odd, same);
    let no_way = m.implies(two, never);
    m.constraint(block, no_way);
    m.solve_before(block, &[a], &[b, c]);
    let (found, approximate) = share(m.finish(), &[Value::Random; 3], 9000, |v| v[0] == 0);
    assert!(near(found, 0.5) && !approximate, "{found} {approximate}");
}

/// `a -> c` with `solve a before b; solve b before c;`, 1-bit: an ordering through a
/// variable that is not random passes nothing on, a disabled block's ordering does
/// not exist, and a variable without an ordering comes last.
#[test]
fn only_orderings_between_variables_of_the_call_count() {
    let model = || {
        let mut m = ModelBuilder::new();
        let [(a, ae), (b, _), (c, ce)] = variables(&mut m, 1);
        let [first, second, holds] = [(); 3].map(|()| m.block());
        m.solve_before(first, &[a], &[b]);
        m.solve_before(second, &[b], &[c]);
        let implies = m.implies(ae, ce);
        m.constraint(holds, implies);
        m.finish()
    };
    // `b` not random: {a, c} is one of 00, 01 and 11.
    let values = [Value::Random, Value::Known(0), Value::Random];
    let (found, _) = share(model(), &values, 9000, |v| v[0] == 1);
    assert!(near(found, 1.0 / 3.0), "{found}");
    // All random: `a` first.
    let (found, _) = share(model(), &[Value::Random; 3], 9000, |v| v[0] == 1);
    assert!(near(found, 0.5), "{found}");

    // `a -> b; b -> c;` with the second ordering's block disabled.
    let mut m = ModelBuilder::new();
    let [(a, ae), (b, be), (c, ce)] = variables(&mut m, 1);
    let [first, second, holds] = [(); 3].map(|()| m.block());
    m.solve_before(first, &[a], &[b]);
    m.solve_before(second, &[b], &[c]);
    for (left, right) in [(ae, be), (be, ce)] {
        let implies = m.implies(left, right);
        m.constraint(holds, implies);
    }
    let model = m.finish();
    let mut solver = One::new(model);
    let request = Request {
        values: &[Value::Random; 3],
        enabled: &[true, false, true],
    };
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let (mut a_set, mut b_set) = (0, 0);
    for _ in 0..12000 {
        let drawn = solver.solve(request, &mut random).unwrap().unwrap();
        a_set += u32::from(drawn.values[0] == 1);
        b_set += u32::from(drawn.values[1] == 1);
    }
    assert!(near(f64::from(a_set) / 12000.0, 0.5), "{a_set}");
    assert!(near(f64::from(b_set) / 12000.0, 2.0 / 3.0), "{b_set}");
}

/// A circle is an error of each call in which every ordering of it counts.
#[test]
fn a_circle_of_orderings_that_count_fails_the_call() {
    let mut m = ModelBuilder::new();
    let [(a, _), (b, _), (c, _)] = variables(&mut m, 1);
    let [first, second, third] = [(); 3].map(|()| m.block());
    m.solve_before(first, &[a], &[b]);
    m.solve_before(second, &[b], &[c]);
    m.solve_before(third, &[c], &[a]);
    let mut solver = One::new(m.finish());
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let mut solve = |values: &[Value], enabled: &[bool]| {
        let request = Request { values, enabled };
        solver
            .solve(request, &mut random)
            .map(|found| found.is_some())
    };
    let all = [Value::Random; 3];
    let failed = solve(&all, &[true; 3]);
    let found =
        matches!(&failed, Err(SolveError::CircularOrder { part: 0, block }) if block.index() < 3);
    assert!(found, "{failed:?}");
    assert_eq!(solve(&all, &[true, false, true]).ok(), Some(true));
    let fixed = [Value::Random, Value::Known(0), Value::Random];
    assert_eq!(solve(&fixed, &[true; 3]).ok(), Some(true));

    // A variable before itself, and one in two lists of one ordering.
    let mut m = ModelBuilder::new();
    let [(x, _), (y, _)] = variables(&mut m, 1);
    let block = m.block();
    m.solve_before(block, &[x, y], &[y]);
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random; 2],
        enabled: &[true],
    };
    let mut source = SplitMix64(1);
    let failed = solver.solve(request, &mut move || source.next());
    assert!(matches!(failed, Err(SolveError::CircularOrder { .. })));
}

/// A distribution weighs in the step that chooses its expression, and only if its
/// condition and weights are settled there (the ruling on 18.5.9 and 18.5.3).
#[test]
fn a_distribution_acts_in_the_step_of_its_expression() {
    // `solve x before g; if (g) x dist {0 := 1, 1 := 9};`: the weights do not act.
    let guarded = |order: bool, weighed_first: bool| {
        let mut m = ModelBuilder::new();
        let [(g, ge)] = variables(&mut m, 1);
        let [(x, xe)] = variables(&mut m, 2);
        let block = m.block();
        let items: Vec<DistItem> = [(0, 1), (1, 9)]
            .map(|(value, weight)| {
                let (value, weight) = (m.constant(width(2), value), m.constant(width(8), weight));
                m.value_item(xe, value, weight)
            })
            .into();
        m.dist(block, &[ge], xe, &items);
        if order {
            let (first, then) = if weighed_first { (x, g) } else { (g, x) };
            m.solve_before(block, &[first], &[then]);
        }
        m.finish()
    };
    let expected = |rows: &[(&[u64], f64)]| -> Vec<(Vec<u64>, f64)> {
        rows.iter().map(|&(v, p)| (v.to_vec(), p)).collect()
    };
    let later = expected(&[
        (&[0, 0], 0.125),
        (&[0, 1], 0.125),
        (&[1, 0], 0.125),
        (&[1, 1], 0.125),
        (&[0, 2], 0.25),
        (&[0, 3], 0.25),
    ]);
    let values = [Value::Random; 2];
    assert_distribution("x before g", guarded(true, true), &values, &later, 8000);
    let (found, _) = share(guarded(true, false), &values, 9000, |v| v[0] == 1);
    assert!(near(found, 0.5), "g before x: {found}");
    let (found, _) = share(guarded(true, false), &values, 9000, |v| v == [1, 1]);
    assert!(near(found, 0.45), "g before x: {found}");
    let (found, _) = share(guarded(false, false), &values, 9000, |v| v[0] == 1);
    assert!(near(found, 1.0 / 3.0), "no order: {found}");

    // `x dist {0 := w, 1 := 1}` with 2-bit `w` and 1-bit `x`.
    let weighted_by = |w_first: bool| {
        let mut m = ModelBuilder::new();
        let [(w, we)] = variables(&mut m, 2);
        let [(x, xe)] = variables(&mut m, 1);
        let block = m.block();
        let items: Vec<DistItem> = [(0, we), (1, m.constant(width(2), 1))]
            .map(|(value, weight)| {
                let (value, weight) = (m.constant(width(1), value), weight);
                m.value_item(xe, value, weight)
            })
            .into();
        m.dist(block, &[], xe, &items);
        let (first, then) = if w_first { (w, x) } else { (x, w) };
        m.solve_before(block, &[first], &[then]);
        m.finish()
    };
    let (found, _) = share(weighted_by(true), &values, 12000, |v| v[0] == 0);
    assert!(near(found, 0.25), "w before x, w: {found}");
    let (found, _) = share(weighted_by(true), &values, 12000, |v| v[1] == 0);
    assert!(near(found, 23.0 / 48.0), "w before x, x: {found}");
    let (found, approximate) = share(weighted_by(false), &values, 12000, |v| v[0] == 0);
    assert!(near(found, 0.125) && !approximate, "x before w, w: {found}");
    let (found, _) = share(weighted_by(false), &values, 12000, |v| v[1] == 0);
    assert!(near(found, 0.5), "x before w, x: {found}");
}

/// `ack dist {0 := 1, 1 := 3}; solve n before ack; n == ack;`: the step of `n` is
/// uniform and leaves `ack` one value.
#[test]
fn an_earlier_step_is_not_weighed_by_a_later_distribution() {
    let mut m = ModelBuilder::new();
    let [(n, ne), (ack, ae)] = variables(&mut m, 1);
    let block = m.block();
    dist(&mut m, block, ae, &[(0, 1), (1, 3)]);
    let same = m.equal(ne, ae);
    m.constraint(block, same);
    m.solve_before(block, &[n], &[ack]);
    let (found, approximate) = share(m.finish(), &[Value::Random; 2], 8000, |v| v[0] == 1);
    assert!(near(found, 0.5) && !approximate, "{found}");
}

/// `g == (x < 2)` settles the condition with each value of `x`, which the ruling
/// lets the weights act for: here the call says that they have not.
#[test]
fn a_tuple_that_settles_a_later_input_is_approximate() {
    let mut m = ModelBuilder::new();
    let [(g, ge)] = variables(&mut m, 1);
    let [(x, xe)] = variables(&mut m, 2);
    let block = m.block();
    let items = [
        {
            let (value, weight) = (m.constant(width(2), 1), m.constant(width(8), 9));
            m.value_item(xe, value, weight)
        },
        {
            let weight = m.constant(width(8), 1);
            m.default_item(weight)
        },
    ];
    m.dist(block, &[ge], xe, &items);
    let two = m.constant(width(2), 2);
    let small = m.less(xe, two);
    let same = m.equal(ge, small);
    m.constraint(block, same);
    m.solve_before(block, &[x], &[g]);
    let (_, approximate) = share(m.finish(), &[Value::Random; 2], 200, |_| true);
    assert!(approximate);
}

/// `g + h == 0; (h < 3) -> (h == 2); solve x before g; if (g < 3) x dist {2 := 1,
/// 0 := 2}`: `g` is below 3 in every solution, which narrowing does not show, so the
/// weights act.
#[test]
fn a_later_input_that_only_a_search_shows_to_be_fixed_is_weighed() {
    let model = || {
        let mut m = ModelBuilder::new();
        let [(x, xe), (g, ge), (_, he)] = variables(&mut m, 2);
        let block = m.block();
        let sum = m.add(ge, he);
        let zero = is(&mut m, sum, 0);
        m.constraint(block, zero);
        let three = m.constant(width(2), 3);
        let below = m.less(he, three);
        let preferred = is(&mut m, he, 2);
        let two = m.implies(below, preferred);
        m.constraint(block, two);
        let guard = m.less(ge, three);
        let items: Vec<DistItem> = [(2, 1), (0, 2)]
            .map(|(value, weight)| {
                let (value, weight) = (m.constant(width(2), value), m.constant(width(8), weight));
                m.value_item(xe, value, weight)
            })
            .into();
        m.dist(block, &[guard], xe, &items);
        m.solve_before(block, &[x], &[g]);
        m.finish()
    };
    let values = [Value::Random; 3];
    let (found, approximate) = share(model(), &values, 8000, |v| v[0] == 0);
    assert!(
        near(found, 2.0 / 3.0) && !approximate,
        "{found} {approximate}"
    );
    // Without the limits to search in, the call says that the odds are rough.
    with_limits_divided(DRAW_LIMIT, || {
        let (_, approximate) = share(model(), &values, 200, |_| true);
        assert!(approximate);
    });
}

/// `x > y; solve x before y`: `x` is uniform over the values that some `y` goes
/// with, so never 0, and no call fails (18.5.9).
#[test]
fn a_variable_solved_first_takes_only_values_that_can_be_completed() {
    let mut m = ModelBuilder::new();
    let [(x, xe), (y, ye)] = variables(&mut m, 2);
    let block = m.block();
    let less = m.less(ye, xe);
    m.constraint(block, less);
    m.solve_before(block, &[x], &[y]);
    let expected: Vec<(Vec<u64>, f64)> = (1..4)
        .flat_map(|x| (0..x).map(move |y| (vec![x, y], 1.0 / 3.0 / x as f64)))
        .collect();
    let values = [Value::Random; 2];
    assert_distribution("x before y", m.finish(), &values, &expected, 9000);
}

/// 18.5.9 solves a variable without an ordering in the last set, a partially ordered
/// one as late as its orderings allow, and each name of a list.
#[test]
fn a_variable_is_solved_in_the_latest_step_that_the_orderings_allow() {
    // `s -> u == 0` and `d -> u == 0`, `solve s before d`: `u` is solved with `d`.
    for (given, one, expected) in [(0, 0, 0.5), (1, 1, 0.2)] {
        let mut m = ModelBuilder::new();
        let [(s, se), (d, de)] = variables(&mut m, 1);
        let [(_, ue)] = variables(&mut m, 2);
        let block = m.block();
        let zero = is(&mut m, ue, 0);
        let implies = m.implies([se, de][given], zero);
        m.constraint(block, implies);
        m.solve_before(block, &[s], &[d]);
        let model = m.finish();
        let holds: fn(&[u64]) -> bool = if one == 0 {
            |v| v[0] == 1
        } else {
            |v| v[1] == 1
        };
        let (found, _) = share(model, &[Value::Random; 3], 8000, holds);
        assert!(near(found, expected), "{found} for {expected}");
    }

    // `solve a before b; solve b before c; solve p before c; b -> p == 0`: `p` is
    // solved with `b`.
    let mut m = ModelBuilder::new();
    let [(a, _), (b, be), (c, _)] = variables(&mut m, 1);
    let [(p, pe)] = variables(&mut m, 2);
    let block = m.block();
    let zero = is(&mut m, pe, 0);
    let implies = m.implies(be, zero);
    m.constraint(block, implies);
    m.solve_before(block, &[a], &[b]);
    m.solve_before(block, &[b], &[c]);
    m.solve_before(block, &[p], &[c]);
    let (found, _) = share(m.finish(), &[Value::Random; 4], 8000, |v| v[1] == 1);
    assert!(near(found, 0.2), "{found}");

    // `solve s, t before d; (s || t) -> d == 0`.
    let mut m = ModelBuilder::new();
    let [(s, se), (t, te)] = variables(&mut m, 1);
    let [(d, de)] = variables(&mut m, 2);
    let block = m.block();
    let either = m.logical_or(se, te);
    let zero = is(&mut m, de, 0);
    let implies = m.implies(either, zero);
    m.constraint(block, implies);
    m.solve_before(block, &[s, t], &[d]);
    let (found, _) = share(m.finish(), &[Value::Random; 3], 8000, |v| v[..2] == [0, 0]);
    assert!(near(found, 0.25), "{found}");
}

/// `hash(p) == target + x` with 16-bit `p`, a hash that no narrowing inverts, `x
/// dist {0 := w, 1 := 1}` and `solve w, x before p`, `p < limit` too if given.
/// Returns the model and, for each `x`, the `p` that hashes to its sum.
fn hashed(target: u64, limit: Option<u64>) -> (Model, [Vec<u64>; 2]) {
    let hash = |p: u64| {
        let h = (p * 0x2b5a5) & 0xffff;
        let h = ((h ^ (h >> 7)) * 0x1d34d) & 0xffff;
        h ^ (h >> 9)
    };
    let preimages = [0, 1].map(|x| {
        let found = (0..0x10000).filter(|&p| hash(p) == (target + x) & 0xffff);
        found
            .filter(|&p| limit.is_none_or(|limit| p < limit))
            .collect()
    });
    let mut m = ModelBuilder::new();
    let [(w, we)] = variables(&mut m, 2);
    let [(x, xe)] = variables(&mut m, 1);
    let [(p, pe)] = variables(&mut m, 16);
    let block = m.block();
    let word = |m: &mut ModelBuilder, value| m.constant(width(16), value);
    let mut h = pe;
    for (factor, shift) in [(0x2b5a5 & 0xffff, 7), (0x1d34d & 0xffff, 9)] {
        let factor = word(&mut m, factor);
        h = m.multiply(h, factor);
        let shift = word(&mut m, shift);
        let high = m.shift_right(h, shift);
        h = m.xor(h, high);
    }
    let wide = m.zero_extend(xe, width(16));
    let base = word(&mut m, target);
    let sum = m.add(base, wide);
    let equal = m.equal(h, sum);
    m.constraint(block, equal);
    if let Some(limit) = limit {
        let limit = word(&mut m, limit);
        let below = m.less(pe, limit);
        m.constraint(block, below);
    }
    let items = [(0, we), (1, m.constant(width(2), 1))].map(|(value, weight)| {
        let (value, weight) = (m.constant(width(1), value), weight);
        m.value_item(xe, value, weight)
    });
    m.dist(block, &[], xe, &items);
    m.solve_before(block, &[w, x], &[p]);
    (m.finish(), preimages)
}

/// A tuple that no search can complete is not part of a result: every result is a
/// solution, and a problem without one is never reported as solved.
#[test]
fn a_tuple_that_cannot_be_completed_is_not_returned() {
    let hash = |p: u64| {
        let h = (p * 0x2b5a5) & 0xffff;
        let h = ((h ^ (h >> 7)) * 0x1d34d) & 0xffff;
        h ^ (h >> 9)
    };
    let target = hash(12345) & !1;
    // A target whose values, for both `x`, only large `p` hash to.
    let mut lowest = vec![u64::MAX; 0x10000];
    for p in (0..0x10000).rev() {
        lowest[hash(p) as usize] = p;
    }
    let none = (0..0x10000)
        .step_by(2)
        .find(|&c| lowest[c] >= 40000 && lowest[c + 1] >= 40000 && lowest[c + 1] != u64::MAX)
        .expect("such a target") as u64;
    for (target, limit, draws) in [(target, None, 20), (none, Some(32768), 4)] {
        let (model, preimages) = hashed(target, limit);
        let solvable = preimages.iter().any(|found| !found.is_empty());
        assert_eq!(solvable, limit.is_none());
        let mut solver = One::new(model);
        let mut source = SplitMix64(1);
        let mut random = move || source.next();
        let request = Request {
            values: &[Value::Random; 3],
            enabled: &[true],
        };
        for _ in 0..draws {
            let drawn = solver.solve(request, &mut random).expect("no error");
            if let Some(drawn) = drawn {
                let [w, x, p] = drawn.values else {
                    panic!("three values");
                };
                assert!(preimages[*x as usize].contains(p), "{:?}", drawn.values);
                assert!(*w > 0 || *x > 0, "{:?}", drawn.values);
            }
        }
    }
}

/// `solve a before w, x, y, z` with `(y * z) % 61 == w; a -> y < z` and a
/// distribution of `x` whose weight is `w`, or whose condition is `w[0]`: `w` is
/// uniform over the solutions of its step, for each `a`, also where the tries that
/// complete the step of `a` miss.
#[test]
fn a_weight_read_in_a_later_step_comes_from_a_draw_of_it() {
    for guarded in [false, true] {
        let mut m = ModelBuilder::new();
        let [(a, ae)] = variables(&mut m, 1);
        let [(w, we)] = variables(&mut m, 2);
        let [(x, xe)] = variables(&mut m, 1);
        let [(y, ye), (z, ze)] = variables(&mut m, 8);
        let block = m.block();
        let wide = [ye, ze].map(|e| m.zero_extend(e, width(16)));
        let product = m.multiply(wide[0], wide[1]);
        let modulus = m.constant(width(16), 61);
        let remainder = m.remainder_unsigned(product, modulus);
        let target = m.zero_extend(we, width(16));
        let equal = m.equal(remainder, target);
        m.constraint(block, equal);
        let less = m.less(ye, ze);
        let implies = m.implies(ae, less);
        m.constraint(block, implies);
        let first = match guarded {
            true => m.constant(width(4), 1),
            false => m.zero_extend(we, width(4)),
        };
        let then = m.constant(width(4), if guarded { 9 } else { 1 });
        let items = [(0, first), (1, then)].map(|(value, weight)| {
            let (value, weight) = (m.constant(width(1), value), weight);
            m.value_item(xe, value, weight)
        });
        let guard = guarded.then(|| m.truncate(we, width(1)));
        m.dist(block, guard.as_slice(), xe, &items);
        m.solve_before(block, &[a], &[w, x, y, z]);
        // For each `a`, how many solutions of the step have each `w`: `x` is free
        // there, but 1 if its item 0 has weight 0.
        let mut count = [[0u32; 4]; 2];
        for (y, z) in (0..256).flat_map(|y| (0..256).map(move |z| (y, z))) {
            let w: usize = y * z % 61;
            if w < 4 {
                let values = if guarded || w > 0 { 2 } else { 1 };
                count[0][w] += values;
                count[1][w] += values * u32::from(y < z);
            }
        }
        let share_of =
            |a: usize, w: usize| f64::from(count[a][w]) / f64::from(count[a].iter().sum::<u32>());
        let mut solver = One::new(m.finish());
        let mut source = SplitMix64(1);
        let mut random = move || source.next();
        let request = Request {
            values: &[Value::Random; 5],
            enabled: &[true],
        };
        let mut found = [0u32; 4];
        for _ in 0..2500 {
            let drawn = solver.solve(request, &mut random).expect("no error");
            found[drawn.expect("a solution").values[1] as usize] += 1;
        }
        for (w, &found) in found.iter().enumerate() {
            let expected = (share_of(0, w) + share_of(1, w)) / 2.0;
            let found = f64::from(found) / 2500.0;
            assert!(
                (found - expected).abs() < 0.03,
                "guarded {guarded}: w = {w} in {found}, not {expected}"
            );
        }
    }
}

/// `solve x before a` with 4-bit `x[0] < ... < x[9]`, which the checks of the step
/// alone leave to tries: with the limits divided these miss, the step is drawn by
/// guided draws, and the call says so.
#[test]
fn a_step_drawn_by_guided_draws_marks_the_call() {
    let mut m = ModelBuilder::new();
    let x: [(Variable, Expr); 10] = variables(&mut m, 4);
    let [(a, ae)] = variables(&mut m, 1);
    let block = m.block();
    for pair in x.windows(2) {
        let less = m.less(pair[0].1, pair[1].1);
        m.constraint(block, less);
    }
    let zero = is(&mut m, x[0].1, 0);
    let implies = m.implies(ae, zero);
    m.constraint(block, implies);
    let before: Vec<Variable> = x.iter().map(|&(x, _)| x).collect();
    m.solve_before(block, &before, &[a]);
    let model = m.finish();
    with_limits_divided(300, || {
        let (_, approximate) = share(model.clone(), &[Value::Random; 11], 100, |_| true);
        assert!(approximate);
    });
}

/// `a -> hash(p) == C && p < 2^15` over a hash that no narrowing inverts, `solve a
/// before p`: no `p` goes with `a == 1`, which the capped search of the step of `a`
/// does not show, so the cluster is then drawn without the ordering. Every call
/// gives `a == 0`, and those that were redrawn say so.
#[test]
fn an_ordering_whose_draw_fails_does_not_fail_the_call() {
    let hash = |p: u64| {
        let h = (p * 0x2b5a5) & 0xffff;
        let h = ((h ^ (h >> 7)) * 0x1d34d) & 0xffff;
        h ^ (h >> 9)
    };
    let mut m = ModelBuilder::new();
    let [(a, ae)] = variables(&mut m, 1);
    let [(p, pe)] = variables(&mut m, 16);
    let block = m.block();
    let mut h = pe;
    for (factor, shift) in [(0x2b5a5 & 0xffff, 7), (0x1d34d & 0xffff, 9)] {
        let factor = m.constant(width(16), factor);
        h = m.multiply(h, factor);
        let shift = m.constant(width(16), shift);
        let high = m.shift_right(h, shift);
        h = m.xor(h, high);
    }
    // Only a `p` of 2^15 or more hashes to this.
    let equal = is(&mut m, h, hash(0xffff));
    let limit = m.constant(width(16), 1 << 15);
    let below = m.less(pe, limit);
    for condition in [equal, below] {
        let implies = m.implies(ae, condition);
        m.constraint(block, implies);
    }
    m.solve_before(block, &[a], &[p]);
    let (found, approximate) = share(m.finish(), &[Value::Random; 2], 20, |v| v[0] == 0);
    assert!(found == 1.0 && approximate, "{found} {approximate}");
}

/// `solve a before w, y, z` with `(y * z) % 61 == w; a -> y < z`: where the search
/// that completes the step of `a` has found values, those of the last step are
/// drawn afresh and not taken from it.
#[test]
fn what_completes_a_step_is_not_the_draw_of_the_next() {
    let mut m = ModelBuilder::new();
    let [(a, ae)] = variables(&mut m, 1);
    let [(w, we)] = variables(&mut m, 2);
    let [(y, ye), (z, ze)] = variables(&mut m, 8);
    let block = m.block();
    let wide = [ye, ze].map(|e| m.zero_extend(e, width(16)));
    let product = m.multiply(wide[0], wide[1]);
    let modulus = m.constant(width(16), 61);
    let remainder = m.remainder_unsigned(product, modulus);
    let target = m.zero_extend(we, width(16));
    let equal = m.equal(remainder, target);
    m.constraint(block, equal);
    let less = m.less(ye, ze);
    let implies = m.implies(ae, less);
    m.constraint(block, implies);
    m.solve_before(block, &[a], &[w, y, z]);
    let mut solver = One::new(m.finish());
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let request = Request {
        values: &[Value::Random; 4],
        enabled: &[true],
    };
    let mut counts = BTreeMap::new();
    for _ in 0..200 {
        let drawn = solver.solve(request, &mut random).expect("no error");
        let values = drawn.expect("a solution").values;
        *counts.entry((values[2], values[3])).or_insert(0) += 1;
    }
    let most = counts.values().max().expect("a result");
    assert!(*most < 10, "one pair in {most} of 200 calls");
}

/// `solve u before v` with `u -> v == 0`, in a part for each element of an array of
/// two that another part has: the orderings count between the elements that the parts
/// name, so that each element is 1 in half of the calls, not in one of 5.
#[test]
fn an_ordering_in_a_part_counts_for_the_variables_it_links() {
    let mut owner = ModelBuilder::new();
    let _: [(Variable, Expr); 2] = variables(&mut owner, 1);
    let mut element = ModelBuilder::new();
    let [(u, ue)] = variables(&mut element, 1);
    let [(v, ve)] = variables(&mut element, 2);
    let block = element.block();
    let zero = is(&mut element, ve, 0);
    let implies = element.implies(ue, zero);
    element.constraint(block, implies);
    element.solve_before(block, &[u], &[v]);
    let mut solver = Solver::new();
    let [owner, element] = [owner, element].map(|m| solver.add(m.finish()));
    let link = |other| Link {
        variable: 0,
        part: 0,
        other,
    };
    let [first, second] = [[link(0)], [link(1)]];
    let part = |model, values, enabled, links| Part {
        model,
        values,
        enabled,
        links,
        priority: &[],
        member: None,
    };
    let random = [Value::Random; 2];
    // The last part names the first element once more.
    let parts = [
        part(owner, &random, &[], &[]),
        part(element, &random, &[true], &first),
        part(element, &random, &[true], &second),
        part(element, &random, &[true], &first),
    ];
    let mut source = SplitMix64(1);
    let mut next = move || source.next();
    let mut ones = [0u32; 2];
    for _ in 0..4000 {
        let solution = solver.solve(&parts, &mut next).unwrap().unwrap();
        assert_eq!(solution.approximate, None);
        let values = solution.values;
        assert_eq!(values[2], values[0]);
        assert_eq!(values[4], values[1]);
        for (count, &value) in ones.iter_mut().zip(values) {
            *count += u32::from(value == 1);
        }
    }
    // The first element has two of these parts, so two `v` that are 0 with a 1: the
    // ordering keeps it at a half all the same.
    for ones in ones {
        assert!(near(f64::from(ones) / 4000.0, 0.5), "{ones}");
    }
}

/// `x == y; x dist {0 := 3, 1 := 1}; y dist {0 := 1, 1 := 3}`: with `solve x before y`
/// the two are of different steps, so that the weights of `x` are met and the call is
/// exact; with `z` solved before both they are of one step, chosen one after the
/// other for the weight of `y` that reads `w`, and the call says that the odds are
/// rough.
#[test]
fn distributions_of_one_step_are_compared_with_each_other() {
    for apart in [true, false] {
        let mut m = ModelBuilder::new();
        let [(x, xe), (y, ye), (z, ze)] = variables(&mut m, 1);
        let [(_, we)] = variables(&mut m, 4);
        let block = m.block();
        let same = m.equal(xe, ye);
        m.constraint(block, same);
        let nine = is(&mut m, we, 9);
        m.constraint(block, nine);
        dist(&mut m, block, xe, &[(0, 3), (1, 1)]);
        let [zero, one] = [0, 1].map(|value| m.constant(width(1), value));
        let weight = m.constant(width(4), 1);
        let items = [m.value_item(ye, zero, weight), m.value_item(ye, one, we)];
        m.dist(block, &[], ye, &items);
        if apart {
            m.solve_before(block, &[x], &[y]);
        } else {
            let either = m.implies(ze, xe);
            m.constraint(block, either);
            m.solve_before(block, &[z], &[x, y]);
        }
        let (found, approximate) = share(m.finish(), &[Value::Random; 4], 4000, |v| v[0] == 0);
        assert_eq!(approximate, !apart);
        if apart {
            assert!(near(found, 0.75), "{found}");
        }
    }
}

/// Up to two nested conditions, each on a variable of `exprs`.
fn conditions(
    m: &mut ModelBuilder,
    exprs: &[Expr],
    below: &mut dyn FnMut(u64) -> u64,
    text: &mut String,
    what: &str,
) -> Vec<Expr> {
    (0..below(3))
        .map(|_| {
            let g = below(exprs.len() as u64) as usize;
            let c = below(5);
            *text += &format!("; {what} v{g} {c}");
            if c == 4 {
                return m.truncate(exprs[g], width(1));
            }
            let c = m.constant(m.width(exprs[g]), c);
            m.less(exprs[g], c)
        })
        .collect()
}

/// Orderings, constraints, distributions and state values over a few narrow
/// variables, distributions and soft constraints under nested conditions: with soft
/// constraints, or, if `heavy`, without them and with random weights in half of the
/// distributions. Some have a `disable soft`.
fn random_problem(seed: u64, heavy: bool) -> (Model, Vec<Value>, Vec<bool>, String) {
    let mut random = SplitMix64(seed * 7 + 1);
    let mut below = move |n: u64| random.below(n);
    let word = width(2);
    let mut m = ModelBuilder::new();
    let count = 3 + below(2) as usize;
    let variables: Vec<Variable> = (0..count).map(|_| m.variable(word)).collect();
    let exprs: Vec<Expr> = variables.iter().map(|v| v.expr()).collect();
    let mut values = vec![Value::Random; count];
    if below(5) == 0 {
        values[below(count as u64) as usize] = Value::Known(below(4));
    }
    let mut text = format!("seed {seed} {values:?}");
    let pick = |below: &mut dyn FnMut(u64) -> u64| below(count as u64) as usize;
    let comparison =
        |m: &mut ModelBuilder, below: &mut dyn FnMut(u64) -> u64, text: &mut String| {
            let (v, w) = (pick(below), pick(below));
            let c = below(4);
            let kind = below(6);
            *text += &format!(" kind {kind} v{v} v{w} {c}");
            let (v, w) = (exprs[v], exprs[w]);
            let c = m.constant(word, c);
            match kind {
                0 => m.equal(v, c),
                1 => m.not_equal(v, c),
                2 => m.less(v, w),
                3 => m.less_equal(v, w),
                4 => {
                    let first = m.equal(v, c);
                    let second = m.equal(w, c);
                    m.implies(first, second)
                }
                _ => {
                    let sum = m.add(v, w);
                    m.equal(sum, c)
                }
            }
        };
    let blocks: Vec<BlockId> = (0..3).map(|_| m.block()).collect();
    for _ in 0..below(3) {
        text += "; hard";
        let holds = comparison(&mut m, &mut below, &mut text);
        m.constraint(blocks[0], holds);
    }
    // Orderings along a random order of the variables, so that none is circular.
    let mut order: Vec<usize> = (0..count).collect();
    for at in (1..count).rev() {
        order.swap(at, below(at as u64 + 1) as usize);
    }
    for _ in 0..1 + below(3) {
        let first = below(count as u64 - 1) as usize;
        let then = first + 1 + below((count - first - 1) as u64) as usize;
        let block = blocks[below(3) as usize];
        let (first, then) = (order[first], order[then]);
        text += &format!("; solve v{first} before v{then} in {block:?}");
        m.solve_before(block, &[variables[first]], &[variables[then]]);
    }
    for _ in 0..below(3) {
        let v = pick(&mut below);
        let guard = conditions(&mut m, &exprs, &mut below, &mut text, "if");
        let items: Vec<DistItem> = (0..1 + below(3))
            .map(|_| {
                let value = below(4);
                let weight = 1 + below(3);
                text += &format!(" item {value} {weight}");
                let weight = match below(if heavy { 2 } else { 8 }) {
                    0 => {
                        let w = pick(&mut below);
                        text += &format!(" (v{w})");
                        exprs[w]
                    }
                    _ => m.constant(word, weight),
                };
                {
                    let (value, weight) = (m.constant(word, value), weight);
                    m.value_item(exprs[v], value, weight)
                }
            })
            .collect();
        text += &format!("; dist on v{v}");
        m.dist(blocks[1], &guard, exprs[v], &items);
    }
    for priority in 0..below(if heavy { 1 } else { 3 }) {
        text += &format!("; soft {priority}");
        let holds = comparison(&mut m, &mut below, &mut text);
        let guard = conditions(&mut m, &exprs, &mut below, &mut text, "softif");
        m.soft(blocks[2], &guard, holds, &[priority as u32]);
    }
    if below(4) == 0 {
        let v = pick(&mut below);
        let guard = conditions(&mut m, &exprs, &mut below, &mut text, "offif");
        text += &format!("; disable soft v{v}");
        m.disable_soft(blocks[2], &guard, &[variables[v]], &[9]);
    }
    let enabled: Vec<bool> = (0..3).map(|_| below(8) != 0).collect();
    text += &format!("; enabled {enabled:?}");
    (m.finish(), values, enabled, text)
}

/// Solves the problems of `seeds` many times each: every result has to be a
/// solution, and where no call is approximate their frequencies have to be those of
/// the reference. Returns how many have an ordering that counts, and how many an
/// approximate call. With limits divided, a call may also find no values.
fn check_random_problems(seeds: std::ops::Range<u64>, heavy: bool, divided: bool) -> (u32, u32) {
    let (mut ordered, mut approximated) = (0, 0);
    for seed in seeds {
        let (model, values, enabled, text) = random_problem(seed, heavy);
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let levels = heights(&model, request).expect("no circle");
        ordered += u32::from(levels.iter().any(|&level| level > 0));
        let solutions = preferences(&model, request).expect("no error").solutions;
        let expected: BTreeMap<Vec<u64>, f64> = weighted(&model, request).into_iter().collect();
        assert_eq!(expected.is_empty(), solutions.is_empty(), "{text}");
        let draws = (40 * expected.len() as u32).clamp(400, 4000);
        let mut solver = One::new(model);
        let mut source = SplitMix64(seed);
        let mut random = move || source.next();
        let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
        let (mut approximate, mut failed) = (false, false);
        for _ in 0..draws {
            let drawn = solver.solve(request, &mut random).expect("no error");
            let Some(drawn) = drawn else {
                assert!(expected.is_empty() || divided, "{text}: no solution");
                failed = true;
                continue;
            };
            approximate |= drawn.approximate.is_some();
            assert!(
                solutions.iter().any(|s| s == drawn.values),
                "{text}: {:?} is no solution",
                drawn.values
            );
            *counts.entry(drawn.values.to_vec()).or_default() += 1;
        }
        approximated += u32::from(approximate);
        if expected.is_empty() || approximate || failed {
            continue;
        }
        let statistic: f64 = expected
            .iter()
            .map(|(values, probability)| {
                let mean = f64::from(draws) * probability;
                let count = counts.get(values).copied().unwrap_or(0);
                (f64::from(count) - mean).powi(2) / mean
            })
            .sum();
        // As in `assert_distribution`.
        let freedom = (expected.len() - 1).max(1) as f64;
        let spread = 2.0 / (9.0 * freedom);
        let limit = freedom * (1.0 - spread + 4.753 * spread.sqrt()).powi(3);
        let listed = counts.keys().all(|drawn| expected.contains_key(drawn));
        assert!(
            listed && statistic < limit,
            "{text}: {statistic} over {limit}: {counts:?} {expected:?}"
        );
    }
    (ordered, approximated)
}

#[test]
fn random_problems_have_the_probabilities_of_the_reference() {
    let (ordered, approximated) = check_random_problems(0..600, false, false);
    assert!(ordered > 300, "{ordered} ordered");
    assert!(approximated < 150, "{approximated} approximate");
}

/// With the limits divided, tries miss, searches give up and tuples go without a
/// completion, and every result is still a solution.
#[test]
fn random_problems_out_of_work_still_give_solutions() {
    let (ordered, _) = check_random_problems(0..300, true, false);
    assert!(ordered > 150, "{ordered} ordered");
    for divisor in [100, 1000, 10000] {
        with_limits_divided(divisor, || {
            check_random_problems(0..300, true, true);
        });
    }
}
