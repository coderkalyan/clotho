// SPDX-License-Identifier: MIT

//! A [`Call`] as a caller with array sizes uses it, on the frequencies that the
//! rulings on `dist` beside a size give (18.5.7.1, 18.5.9).

use std::collections::BTreeMap;

use super::{Call, CallPart};
use crate::budget::with_limits_divided;
use crate::model::{BlockId, DistItem, Expr, Model, ModelBuilder};
use crate::reference::SplitMix64;
use crate::request::{Link, ModelId, Part, Value};
use crate::solver::{SolveError, Solver};
use crate::steps::Choices;
use crate::width::Width;

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

fn number(m: &mut ModelBuilder, value: u64) -> Expr {
    m.constant(width(8), value)
}

/// `value == v` of an 8-bit value.
fn is(m: &mut ModelBuilder, value: Expr, v: u64) -> Expr {
    let v = number(m, v);
    m.equal(value, v)
}

/// `value dist { 0 := 1, ... }` with a weight of 1 for each of the `count` values.
fn evenly(m: &mut ModelBuilder, block: BlockId, value: Expr, count: u64) {
    let items: Vec<DistItem> = (0..count).map(|v| item(m, value, v, 1)).collect();
    m.dist(block, &[], value, &items);
}

/// `value := weight` of 8 bits.
fn item(m: &mut ModelBuilder, value: Expr, v: u64, weight: u64) -> DistItem {
    let (v, weight) = (number(m, v), number(m, weight));
    m.value_item(value, v, weight)
}

/// The blocks in force in each solve of a call, and the variables that are sizes in
/// it. The last solve has all blocks and no sizes.
struct Solves<'a> {
    model: ModelId,
    variables: usize,
    rounds: &'a [(&'a [bool], &'a [usize])],
}

/// How often each result comes out: the values of all variables, or none for a call
/// without a solution. No call is approximate.
fn frequencies(
    solver: &mut Solver,
    solves: &Solves,
    calls: u32,
) -> BTreeMap<Option<Vec<u64>>, f64> {
    let (counts, approximate) = count(solver, solves, calls);
    assert_eq!(approximate, 0.0);
    counts
}

/// [`frequencies`], with the share of the calls that are approximate.
fn count(
    solver: &mut Solver,
    solves: &Solves,
    calls: u32,
) -> (BTreeMap<Option<Vec<u64>>, f64>, f64) {
    let mut approximate = 0;
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let mut counts = BTreeMap::new();
    let blocks = solver.model(solves.model).blocks();
    for _ in 0..calls {
        let mut call = Call::new();
        let mut values = vec![Value::Random; solves.variables];
        let every = vec![true; blocks];
        let last: (&[bool], &[usize]) = (&every, &[]);
        let mut found = None;
        for &(enabled, sizes) in solves.rounds.iter().chain([&last]) {
            let part = CallPart {
                part: Part {
                    model: solves.model,
                    values: &values,
                    enabled,
                    links: &[],
                    priority: &[],
                    member: None,
                    borrowed: &[],
                },
                key: 0,
                sizes,
            };
            let solved = call.solve(solver, &[part], &mut random).expect("no error");
            let Some(solution) = solved else {
                found = None;
                break;
            };
            // Once a call is approximate, the solves after it are too.
            if sizes.is_empty() {
                approximate += u32::from(solution.approximate.is_some());
            }
            for &size in sizes {
                values[size] = Value::Known(solution.values[size]);
            }
            found = Some(solution.values.to_vec());
        }
        *counts.entry(found).or_insert(0.0) += 1.0 / f64::from(calls);
    }
    (counts, f64::from(approximate) / f64::from(calls))
}

/// The share of the results that `of` holds for.
fn share(counts: &BTreeMap<Option<Vec<u64>>, f64>, of: impl Fn(Option<&[u64]>) -> bool) -> f64 {
    let holding = counts.iter().filter(|(values, _)| of(values.as_deref()));
    holding.map(|(_, share)| share).sum()
}

fn assert_near(share: f64, expected: f64) {
    assert!((share - expected).abs() < 0.015, "{share}, not {expected}");
}

/// The model of `build` over `N` variables of 8 bits, with a block for what reads no
/// element and one for what does.
fn model<const N: usize>(
    build: impl FnOnce(&mut ModelBuilder, [Expr; N], BlockId, BlockId),
) -> Model {
    let mut m = ModelBuilder::new();
    let variables = [(); N].map(|()| m.variable(width(8)).expr());
    let [sizes, elements] = [(); 2].map(|()| m.block());
    build(&mut m, variables, sizes, elements);
    m.finish()
}

const SIZES: &[bool] = &[true, false];

/// `ack dist {0 := 1, 1 := 1}; if (ack) size == 4; else size inside {[1:100]};`: `ack`
/// is chosen with the size, and once.
#[test]
fn a_dist_beside_a_size_is_chosen_with_it() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [ack, size, element], sizes, elements| {
        evenly(m, sizes, ack, 2);
        let set = is(m, ack, 1);
        let four = is(m, size, 4);
        let range = m.inside(size, std::slice::from_ref(&(1..=100)));
        let either = m.select(set, four, range);
        m.constraint(sizes, either);
        let same = m.equal(element, size);
        m.constraint(elements, same);
    }));
    let solves = Solves {
        model: id,
        variables: 3,
        rounds: &[(SIZES, &[1])],
    };
    let counts = frequencies(&mut solver, &solves, 20_000);
    assert_near(share(&counts, |v| v.unwrap()[0] == 1), 0.5);
    assert_near(share(&counts, |v| v.unwrap()[1] == 4), 101.0 / 200.0);
}

/// `x` and the size 1 to 3 with `x < size`, so that the size has 1/9, 5/18 and 11/18;
/// the elements leave no `x == 2`. The sizes keep these odds. Where `x` 2 was chosen
/// with size 3, `x` is chosen again among 0 and 1, and the call is approximate: 0 and
/// 1 have 2/11 and 3/11 of the calls of that size, and half of the other 6/11 each.
#[test]
fn an_item_that_the_elements_exclude_is_chosen_again_for_the_size() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [x, size], sizes, elements| {
        evenly(m, sizes, x, 3);
        let range = m.inside(size, std::slice::from_ref(&(1..=3)));
        m.constraint(sizes, range);
        let below = m.less(x, size);
        m.constraint(sizes, below);
        let two = is(m, x, 2);
        let not = m.logical_not(two);
        m.constraint(elements, not);
    }));
    let solves = Solves {
        model: id,
        variables: 2,
        rounds: &[(SIZES, &[1])],
    };
    let (counts, approximate) = count(&mut solver, &solves, 30_000);
    let has = |x, size| share(&counts, |v| v.unwrap() == [x, size]);
    assert_near(has(0, 1), 1.0 / 9.0);
    assert_near(has(0, 2), 1.0 / 9.0);
    assert_near(has(1, 2), 1.0 / 6.0);
    assert_near(has(0, 3), 11.0 / 18.0 * 5.0 / 11.0);
    assert_near(has(1, 3), 11.0 / 18.0 * 6.0 / 11.0);
    assert_near(approximate, 11.0 / 18.0 * 6.0 / 11.0);
}

/// What a solve has given up, every solve after it names, also one that chooses
/// nothing again.
#[test]
fn a_later_solve_names_what_has_been_given_up() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [x, size], sizes, elements| {
        evenly(m, sizes, x, 3);
        let range = m.inside(size, std::slice::from_ref(&(3..=3)));
        m.constraint(sizes, range);
        // Connects `x` with the size, so that its item is chosen with it.
        let below = m.less(x, size);
        m.constraint(sizes, below);
        let two = is(m, x, 2);
        let not = m.logical_not(two);
        m.constraint(elements, not);
    }));
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let every = vec![true; solver.model(id).blocks()];
    let mut given_up = 0;
    for _ in 0..60 {
        let mut call = Call::new();
        let mut values = [Value::Random; 2];
        // The size, then the elements twice over.
        let mut first = None;
        for (round, enabled, sizes) in [
            (0, SIZES, &[1][..]),
            (1, &every[..], &[1][..]),
            (2, &every[..], &[][..]),
        ] {
            let part = CallPart {
                part: Part {
                    model: id,
                    values: &values,
                    enabled,
                    links: &[],
                    priority: &[],
                    member: None,
                    borrowed: &[],
                },
                key: 0,
                sizes,
            };
            let solved = call.solve(&mut solver, &[part], &mut random);
            let solution = solved.expect("no error").expect("a solution");
            let named = !solution.weights.is_empty();
            match round {
                1 => first = Some(named),
                2 => assert_eq!(Some(named), first),
                _ => assert!(!named),
            }
            assert_eq!(solution.approximate.is_some(), named);
            values[1] = Value::Known(solution.values[1]);
        }
        given_up += u32::from(first == Some(true));
    }
    assert!(given_up > 0);
}

/// A size that the elements leave without a solution fails the call, and no other is
/// tried: half of the calls choose the size that does.
#[test]
fn a_size_without_a_solution_fails_the_call() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [ack, size, element], sizes, elements| {
        evenly(m, sizes, ack, 2);
        let set = is(m, ack, 1);
        let [two, three] = [2, 3].map(|v| is(m, size, v));
        let either = m.select(set, two, three);
        m.constraint(sizes, either);
        let none = is(m, element, 0);
        m.constraint(elements, none);
        let one = is(m, element, 1);
        let implied = m.implies(set, one);
        m.constraint(elements, implied);
    }));
    let solves = Solves {
        model: id,
        variables: 3,
        rounds: &[(SIZES, &[1])],
    };
    let counts = frequencies(&mut solver, &solves, 20_000);
    assert_near(share(&counts, |v| v.is_none()), 0.5);
}

/// A `dist` that only the elements tie to the size is chosen with them: at size 1 they
/// leave `ack == 0`, and the sizes stay equally likely.
#[test]
fn a_dist_that_only_elements_tie_to_a_size_is_chosen_last() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [ack, size, element], sizes, elements| {
        evenly(m, sizes, ack, 2);
        let range = m.inside(size, std::slice::from_ref(&(1..=3)));
        m.constraint(sizes, range);
        let none = is(m, element, 0);
        m.constraint(elements, none);
        let one = is(m, size, 1);
        let same = m.equal(element, ack);
        let implied = m.implies(one, same);
        m.constraint(elements, implied);
    }));
    let solves = Solves {
        model: id,
        variables: 3,
        rounds: &[(SIZES, &[1])],
    };
    let counts = frequencies(&mut solver, &solves, 20_000);
    assert_near(share(&counts, |v| v.unwrap()[1] == 1), 1.0 / 3.0);
    assert_near(share(&counts, |v| v.unwrap()[0] == 1), 1.0 / 3.0);
}

/// An item chosen with the first size is still taken after a second one.
#[test]
fn an_item_is_kept_over_several_sizes() {
    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let [ack, first, second] = [(); 3].map(|()| m.variable(width(8)).expr());
        let [of_first, of_second] = [(); 2].map(|()| m.block());
        evenly(&mut m, of_first, ack, 2);
        let set = is(&mut m, ack, 1);
        let four = is(&mut m, first, 4);
        let range = m.inside(first, std::slice::from_ref(&(1..=10)));
        let either = m.select(set, four, range);
        m.constraint(of_first, either);
        let same = m.equal(second, first);
        m.constraint(of_second, same);
        m.finish()
    });
    let solves = Solves {
        model: id,
        variables: 3,
        rounds: &[(SIZES, &[1]), (&[true, true], &[2])],
    };
    let counts = frequencies(&mut solver, &solves, 20_000);
    assert_near(share(&counts, |v| v.unwrap()[0] == 1), 0.5);
    assert_near(share(&counts, |v| v.unwrap()[1] == 4), 0.55);
}

/// `w inside {1, 15}; x dist {0 := w, 1 := 1}; size == (x ? 2 : 3);`: the weight that
/// `x` is chosen with is the one that the last solve gives `w`.
#[test]
fn a_random_weight_is_kept_with_the_item() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [x, w, size], sizes, _| {
        let [one, many] = [1, 15].map(|v| is(m, w, v));
        let either = m.logical_or(one, many);
        m.constraint(sizes, either);
        let [zero, set] = [0, 1].map(|v| number(m, v));
        let items = [m.value_item(x, zero, w), item(m, x, 1, 1)];
        m.dist(sizes, &[], x, &items);
        let chosen = m.equal(x, set);
        let [two, three] = [2, 3].map(|v| number(m, v));
        let either = m.select(chosen, two, three);
        let sized = m.equal(size, either);
        m.constraint(sizes, sized);
    }));
    let solves = Solves {
        model: id,
        variables: 3,
        rounds: &[(SIZES, &[2])],
    };
    let counts = frequencies(&mut solver, &solves, 20_000);
    let of = |w| share(&counts, |v| v.unwrap()[1] == w);
    let zero = |w| share(&counts, |v| v.unwrap()[..2] == [0, w]);
    assert_near(zero(1) / of(1), 0.5);
    assert_near(zero(15) / of(15), 15.0 / 16.0);
}

/// `size inside {1, 2}; if (burst) size dist {1 := 1, 2 := 99};`: the condition that
/// the size is chosen with is that of the last solve, chosen or not.
#[test]
fn a_random_condition_is_kept_with_the_size() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [burst, size], sizes, _| {
        let range = m.inside(size, std::slice::from_ref(&(1..=2)));
        m.constraint(sizes, range);
        let set = is(m, burst, 1);
        let either = m.inside(burst, std::slice::from_ref(&(0..=1)));
        m.constraint(sizes, either);
        let items = [item(m, size, 1, 1), item(m, size, 2, 99)];
        m.dist(sizes, &[set], size, &items);
    }));
    let solves = Solves {
        model: id,
        variables: 2,
        rounds: &[(SIZES, &[1])],
    };
    let counts = frequencies(&mut solver, &solves, 40_000);
    let burst = share(&counts, |v| v.unwrap()[0] == 1);
    assert_near(burst, 0.5);
    assert_near(share(&counts, |v| v.unwrap() == [1, 1]) / burst, 0.01);
    assert_near(share(&counts, |v| v.unwrap() == [0, 1]), 0.25);
}

/// `hi inside {1, 9}; x dist {[0:hi] :/ 1, 200 := 1}; size == (x == 200 ? 1 : 2);`:
/// the bound that the item is chosen with is that of the last solve.
#[test]
fn a_random_bound_is_kept_with_the_item() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [x, hi, size], sizes, _| {
        let [one, nine] = [1, 9].map(|v| is(m, hi, v));
        let either = m.logical_or(one, nine);
        m.constraint(sizes, either);
        let [low, weight] = [0, 1].map(|v| number(m, v));
        let range = m.range_item(x, [low, hi], weight, false, true);
        let items = [range, item(m, x, 200, 2)];
        m.dist(sizes, &[], x, &items);
        let high = is(m, x, 200);
        let [first, second] = [1, 2].map(|v| number(m, v));
        let either = m.select(high, first, second);
        let sized = m.equal(size, either);
        m.constraint(sizes, sized);
    }));
    let solves = Solves {
        model: id,
        variables: 3,
        rounds: &[(SIZES, &[2])],
    };
    let counts = frequencies(&mut solver, &solves, 20_000);
    let of = |hi| share(&counts, |v| v.unwrap()[1] == hi);
    let top = |hi| share(&counts, |v| v.unwrap()[..2] == [200, hi]);
    assert_near(top(1) / of(1), 2.0 / 4.0);
    assert_near(top(9) / of(9), 2.0 / 12.0);
}

/// `w inside {1, 15}; size dist {2 := w, 3 := 1};`: the size is known in the last
/// solve, which then draws `w` as it was when the size was chosen.
#[test]
fn a_weight_of_a_size_is_kept() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [w, size], sizes, _| {
        let [one, many] = [1, 15].map(|v| is(m, w, v));
        let either = m.logical_or(one, many);
        m.constraint(sizes, either);
        let two = number(m, 2);
        let items = [m.value_item(size, two, w), item(m, size, 3, 1)];
        m.dist(sizes, &[], size, &items);
    }));
    let solves = Solves {
        model: id,
        variables: 2,
        rounds: &[(SIZES, &[1])],
    };
    let counts = frequencies(&mut solver, &solves, 20_000);
    let two = |w| share(&counts, |v| v.unwrap() == [w, 2]);
    let of = |w| share(&counts, |v| v.unwrap()[0] == w);
    assert_near(two(1) / of(1), 0.5);
    assert_near(two(15) / of(15), 15.0 / 16.0);
}

/// `x dist {0 := 1, 1 := 1}` chosen with a size, and `y dist {0 := 1, 1 := 3}; x == y`
/// with the elements: `x` forces `y`, so that `y` is 1 in half of the calls, not in
/// three quarters, and the call says that the weights are not met together.
#[test]
fn a_distribution_connected_with_a_carried_one_is_approximate() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [x, y, size], sizes, elements| {
        evenly(m, sizes, x, 2);
        let set = is(m, x, 1);
        let [two, three] = [2, 3].map(|v| number(m, v));
        let either = m.select(set, two, three);
        let sized = m.equal(size, either);
        m.constraint(sizes, sized);
        let items = [item(m, y, 0, 1), item(m, y, 1, 3)];
        m.dist(elements, &[], y, &items);
        let same = m.equal(x, y);
        m.constraint(elements, same);
    }));
    let solves = Solves {
        model: id,
        variables: 3,
        rounds: &[(SIZES, &[2])],
    };
    let (counts, approximate) = count(&mut solver, &solves, 20_000);
    assert_near(share(&counts, |v| v.unwrap()[1] == 1), 0.5);
    assert_near(share(&counts, |v| v.unwrap()[0] == v.unwrap()[1]), 1.0);
    assert_near(approximate, 1.0);
}

#[test]
#[should_panic(expected = "two parts of a solve have the key 7")]
fn parts_of_a_solve_have_keys_of_their_own() {
    let mut solver = Solver::new();
    let id = solver.add(model(|_, [_], _, _| {}));
    let part = CallPart {
        part: Part {
            model: id,
            values: &[Value::Random],
            enabled: &[true, true],
            links: &[],
            priority: &[],
            member: None,
            borrowed: &[],
        },
        key: 7,
        sizes: &[],
    };
    let mut source = SplitMix64(1);
    let _ = Call::new().solve(&mut solver, &[part, part], &mut move || source.next());
}

#[test]
#[should_panic(expected = "no part has the key 0, for which a choice is carried")]
fn a_part_with_something_carried_is_in_the_next_solve() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [ack, size], sizes, elements| {
        evenly(m, sizes, ack, 2);
        let same = m.equal(size, ack);
        m.constraint(sizes, same);
        let low = is(m, size, 1);
        m.constraint(elements, low);
    }));
    let solves = [(SIZES, &[1][..], 0), (&[true, true], &[], 1)];
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let mut call = Call::new();
    for (enabled, sizes, key) in solves {
        let part = CallPart {
            part: Part {
                model: id,
                values: &[Value::Random; 2],
                enabled,
                links: &[],
                priority: &[],
                member: None,
                borrowed: &[],
            },
            key,
            sizes,
        };
        let _ = call.solve(&mut solver, &[part], &mut random);
    }
}

/// So also where what is carried is the value of a variable ordered before a size.
#[test]
#[should_panic(expected = "no part has the key 0, for which a choice is carried")]
fn a_part_with_a_carried_value_is_in_the_next_solve() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [x, size], sizes, elements| {
        let range = m.inside(size, std::slice::from_ref(&(1..=2)));
        m.constraint(sizes, range);
        let below = m.less(x, size);
        m.constraint(sizes, below);
        let before = m.variable_at(0).expect("x");
        let after = m.variable_at(1).expect("size");
        m.solve_before(sizes, &[before], &[after]);
        let low = is(m, x, 0);
        m.constraint(elements, low);
    }));
    let solves = [(SIZES, &[1][..], 0), (&[true, true], &[], 1)];
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let mut call = Call::new();
    for (enabled, sizes, key) in solves {
        let part = CallPart {
            part: Part {
                model: id,
                values: &[Value::Random; 2],
                enabled,
                links: &[],
                priority: &[],
                member: None,
                borrowed: &[],
            },
            key,
            sizes,
        };
        let _ = call.solve(&mut solver, &[part], &mut random);
    }
}

/// The calls of `a[0] == n; a[0] < 3; soft n == size;` with `n` from 1 to 4.
fn one_soft_size(size: u64) {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [n, a], sizes, elements| {
        let range = m.inside(n, std::slice::from_ref(&(1..=4)));
        m.constraint(sizes, range);
        let wanted = is(m, n, size);
        m.soft(sizes, &[], wanted, &[0]);
        let same = m.equal(a, n);
        m.constraint(elements, same);
        let three = number(m, 3);
        let below = m.less(a, three);
        m.constraint(elements, below);
    }));
    let solves = Solves {
        model: id,
        variables: 2,
        rounds: &[(SIZES, &[0])],
    };
    let counts = frequencies(&mut solver, &solves, 10);
    assert_near(share(&counts, |v| v == Some(&[size, size])), 1.0);
}

#[test]
fn a_soft_size_that_every_solve_keeps_holds() {
    one_soft_size(2);
}

#[test]
#[should_panic(expected = "does not do yet")]
fn a_soft_size_that_the_elements_exclude_stops_the_call() {
    one_soft_size(4);
}

#[test]
#[should_panic(expected = "does not do yet")]
fn a_soft_size_that_the_size_solve_discards_stops_the_call() {
    one_soft_size(5);
}

/// `soft a[0] == n` reads an element beside the size `n`: the size solve keeps it,
/// with `n == 4`, and the later one cannot with `a[0] < 3`.
#[test]
#[should_panic(expected = "does not do yet")]
fn a_soft_size_that_a_later_solve_cannot_keep_stops_the_call() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [n, a], sizes, elements| {
        let range = m.inside(n, std::slice::from_ref(&(4..=4)));
        m.constraint(sizes, range);
        let same = m.equal(a, n);
        m.soft(sizes, &[], same, &[0]);
        let three = number(m, 3);
        let below = m.less(a, three);
        m.constraint(elements, below);
    }));
    let solves = Solves {
        model: id,
        variables: 2,
        rounds: &[(SIZES, &[0])],
    };
    frequencies(&mut solver, &solves, 1);
}

/// A size that a `disable soft` frees, and a hard constraint that fails in a later
/// solve beside a soft size that is kept: neither takes what the call cannot do yet.
#[test]
fn a_soft_size_that_a_disable_removes_sizes_nothing() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [n, gone, state], sizes, elements| {
        let three = is(m, n, 3);
        m.soft(sizes, &[], three, &[0]);
        let operand = m.variable_at(0).expect("the size");
        m.disable_soft(sizes, &[], &[operand], &[1]);
        let two = is(m, gone, 2);
        m.soft(sizes, &[], two, &[2]);
        let ten = number(m, 10);
        let quotient = m.divide_unsigned(ten, state);
        let holds = m.less(quotient, ten);
        m.constraint(elements, holds);
    }));
    let part =
        |values: &'static [Value], enabled: &'static [bool], sizes: &'static [usize]| CallPart {
            part: Part {
                model: id,
                values,
                enabled,
                links: &[],
                priority: &[],
                member: None,
                borrowed: &[],
            },
            key: 1,
            sizes,
        };
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let mut call = Call::new();
    let first = [Value::Random, Value::Random, Value::Known(0)].as_slice();
    let solution = call.solve(
        &mut solver,
        &[part(first.to_vec().leak(), SIZES, &[0, 1])],
        &mut random,
    );
    assert!(solution.expect("no error").is_some());
    let last = [Value::Known(1), Value::Known(2), Value::Known(0)]
        .to_vec()
        .leak();
    let failed = call.solve(&mut solver, &[part(last, &[true, true], &[])], &mut random);
    assert!(matches!(failed, Err(SolveError::InvalidConstraint { .. })));
}

/// `x -> n == 1; n inside {[1:3]}; solve x before n;` with the size `n`: `x` is 1 in
/// half of the calls, so the value that the size solve draws for it is the one that
/// the call ends with. Drawn again with the size known, `x` would be 1 in a third.
#[test]
fn a_variable_solved_before_a_size_keeps_its_value() {
    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let [x, n] = [(); 2].map(|()| m.variable(width(8)));
        let [sizes, elements] = [(); 2].map(|()| m.block());
        let bit = m.inside(x.expr(), std::slice::from_ref(&(0..=1)));
        m.constraint(sizes, bit);
        let range = m.inside(n.expr(), std::slice::from_ref(&(1..=3)));
        m.constraint(sizes, range);
        let set = is(&mut m, x.expr(), 1);
        let one = is(&mut m, n.expr(), 1);
        let implies = m.implies(set, one);
        m.constraint(sizes, implies);
        m.solve_before(sizes, &[x], &[n]);
        let holds = m.less_equal(x.expr(), n.expr());
        m.constraint(elements, holds);
        m.finish()
    });
    let solves = Solves {
        model: id,
        variables: 2,
        rounds: &[(SIZES, &[1])],
    };
    let counts = frequencies(&mut solver, &solves, 20_000);
    assert_near(share(&counts, |v| v.unwrap()[0] == 1), 0.5);
    assert_near(share(&counts, |v| v.unwrap() == [0, 2]), 1.0 / 6.0);
}

/// `solve a, b before n;` with a size `n`, and elements that require `b == 0` and
/// `a -> x == 0` with 4-bit `x`. `a` is 1 in half of the calls, not in one of 17: the
/// orderings before a size still count once the size is chosen. Where constraints tie
/// `a` and `b` to the size, the size solve draws them, and where it has drawn `b == 1`,
/// both values are given up and the call is approximate.
#[test]
fn an_order_before_a_size_counts_in_later_solves() {
    for tied in [false, true] {
        let mut solver = Solver::new();
        let id = solver.add({
            let mut m = ModelBuilder::new();
            let [a, b, n, x] = [(); 4].map(|()| m.variable(width(8)));
            let [sizes, elements] = [(); 2].map(|()| m.block());
            let range = m.inside(n.expr(), std::slice::from_ref(&(1..=2)));
            m.constraint(sizes, range);
            for bit in [a, b] {
                let small = m.inside(bit.expr(), std::slice::from_ref(&(0..=1)));
                m.constraint(sizes, small);
            }
            if tied {
                let sum = m.add(a.expr(), b.expr());
                let within = m.less_equal(sum, n.expr());
                m.constraint(sizes, within);
            }
            m.solve_before(sizes, &[a, b], &[n]);
            let sixteen = number(&mut m, 16);
            let below = m.less(x.expr(), sixteen);
            m.constraint(elements, below);
            let zero = is(&mut m, x.expr(), 0);
            for cause in [a, b] {
                let set = is(&mut m, cause.expr(), 1);
                let implies = m.implies(set, zero);
                m.constraint(elements, implies);
            }
            let clear = is(&mut m, b.expr(), 0);
            m.constraint(elements, clear);
            m.finish()
        });
        let solves = Solves {
            model: id,
            variables: 4,
            rounds: &[(SIZES, &[2])],
        };
        let (counts, approximate) = count(&mut solver, &solves, 20_000);
        assert_near(share(&counts, |v| v.unwrap()[0] == 1), 0.5);
        assert_near(approximate, if tied { 0.5 } else { 0.0 });
    }
}

/// `d dist {0 := 1, 1 := 1}; d -> n == 1; x + d != 4; solve x before n;` with a size
/// `n` and elements that require `a == x && a < 3`. Where the size solve has drawn
/// `x == 3`, `d` is 0 there, and the value of `x` is given up while the item of `d`
/// stays: `d` is 1 in 3 of 8 calls.
#[test]
fn a_value_is_given_up_before_an_item() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [d, n, x, a], sizes, elements| {
        let range = m.inside(n, std::slice::from_ref(&(1..=4)));
        m.constraint(sizes, range);
        let small = m.inside(x, std::slice::from_ref(&(0..=3)));
        m.constraint(sizes, small);
        evenly(m, sizes, d, 2);
        let set = is(m, d, 1);
        let one = is(m, n, 1);
        let implies = m.implies(set, one);
        m.constraint(sizes, implies);
        // Ties `x` to `d`, also where the size is known: not both 3 and 1.
        let sum = m.add(x, d);
        let four = number(m, 4);
        let within = m.not_equal(sum, four);
        m.constraint(sizes, within);
        let before = m.variable_at(2).expect("x");
        let after = m.variable_at(1).expect("n");
        m.solve_before(sizes, &[before], &[after]);
        let same = m.equal(a, x);
        m.constraint(elements, same);
        let three = number(m, 3);
        let below = m.less(a, three);
        m.constraint(elements, below);
    }));
    let solves = Solves {
        model: id,
        variables: 4,
        rounds: &[(SIZES, &[1])],
    };
    let (counts, approximate) = count(&mut solver, &solves, 20_000);
    assert_near(share(&counts, |v| v.unwrap()[0] == 1), 0.375);
    assert_near(approximate, 0.25);
}

/// One solve of the model that chooses the variables `sizes`: the numbers of the
/// variables whose values it keeps for the later solves, and whether it is
/// approximate.
fn kept_values(
    solver: &mut Solver,
    id: ModelId,
    variables: usize,
    sizes: &[usize],
    seed: u64,
) -> (Vec<usize>, bool) {
    let part = Part {
        model: id,
        values: &vec![Value::Random; variables],
        enabled: &[true],
        links: &[],
        priority: &[],
        member: None,
        borrowed: &[],
    };
    let mut choices = Choices {
        sizes: sizes.to_vec(),
        ..Choices::default()
    };
    let mut source = SplitMix64(seed);
    let mut random = move || source.next();
    let approximate = solver.run(&[part], &mut random, &mut choices);
    let approximate = approximate.expect("no error").expect("a solution");
    let mut kept: Vec<usize> = choices.chosen.values.iter().map(|&(v, _)| v).collect();
    kept.sort_unstable();
    (kept, approximate)
}

/// `solve x before n2; solve n2 before y; solve y before z;` with sizes `n1` and `n2`,
/// where only a constraint that always holds ties `n1` to `y`: `x` is chosen ahead of
/// a size and `y` is not, though it is solved before the size `n1`.
#[test]
fn only_what_is_chosen_ahead_of_a_size_is_kept() {
    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let [x, n1, y, n2, z] = [(); 5].map(|()| m.variable(width(8)));
        let block = m.block();
        for (variable, range) in [(x, 0..=1), (n1, 1..=2), (y, 0..=3), (n2, 1..=2), (z, 0..=3)] {
            let inside = m.inside(variable.expr(), std::slice::from_ref(&range));
            m.constraint(block, inside);
        }
        let limit = number(&mut m, 100);
        let sum = m.add(y.expr(), n1.expr());
        let within = m.less(sum, limit);
        m.constraint(block, within);
        for (cause, value, then, other) in [(n2, 1, y, 1), (y, 0, z, 0), (x, 0, n2, 1)] {
            let cause = is(&mut m, cause.expr(), value);
            let then = is(&mut m, then.expr(), other);
            let implies = m.implies(cause, then);
            m.constraint(block, implies);
        }
        m.solve_before(block, &[x], &[n2]);
        m.solve_before(block, &[n2], &[y]);
        m.solve_before(block, &[y], &[z]);
        m.finish()
    });
    for seed in 0..20 {
        let (kept, approximate) = kept_values(&mut solver, id, 5, &[1, 3], seed);
        assert_eq!((kept, approximate), (vec![0], false));
    }
}

/// `x -> hash(p) == C && p < 2^15; n == 2 -> !x; solve x before p, n;` with a size
/// `n`: where `x` is drawn as 1 the ordering is dropped, and nothing is kept.
#[test]
fn a_solve_that_drops_its_orderings_keeps_nothing_ahead_of_them() {
    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let x = m.variable(width(1));
        let p = m.variable(width(16));
        let n = m.variable(width(8));
        let block = m.block();
        let mut h = p.expr();
        for (factor, shift) in [(0x2b5a5 & 0xffff, 7), (0x1d34d & 0xffff, 9)] {
            let factor = m.constant(width(16), factor);
            h = m.multiply(h, factor);
            let shift = m.constant(width(16), shift);
            let high = m.shift_right(h, shift);
            h = m.xor(h, high);
        }
        let hash = |p: u64| {
            let h = (p * 0x2b5a5) & 0xffff;
            let h = ((h ^ (h >> 7)) * 0x1d34d) & 0xffff;
            h ^ (h >> 9)
        };
        // Only a `p` of 2^15 or more hashes to this.
        let target = m.constant(width(16), hash(0xffff));
        let equal = m.equal(h, target);
        let limit = m.constant(width(16), 1 << 15);
        let below = m.less(p.expr(), limit);
        for condition in [equal, below] {
            let implies = m.implies(x.expr(), condition);
            m.constraint(block, implies);
        }
        let range = m.inside(n.expr(), std::slice::from_ref(&(1..=2)));
        m.constraint(block, range);
        let two = is(&mut m, n.expr(), 2);
        let clear = m.logical_not(x.expr());
        let implies = m.implies(two, clear);
        m.constraint(block, implies);
        m.solve_before(block, &[x], &[p, n]);
        m.finish()
    });
    let mut seen = [false; 2];
    for seed in 0..20 {
        let (kept, approximate) = kept_values(&mut solver, id, 3, &[2], seed);
        let expected: &[usize] = if approximate { &[] } else { &[0] };
        assert_eq!(kept, expected, "seed {seed}");
        seen[usize::from(approximate)] = true;
    }
    assert_eq!(seen, [true; 2]);
}

/// `solve x before q, y, p; solve q, y, p before n;` with a size `n`, where no item of
/// `y dist` can be completed or refuted: the solve stops weighing and takes the
/// solution it holds, and of what that holds only `x` was chosen ahead of the size.
#[test]
fn a_solve_that_stops_early_keeps_what_it_has_fixed() {
    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let x = m.variable(width(1));
        let q = m.variable(width(2));
        let y = m.variable(width(1));
        let p = m.variable(width(16));
        let n = m.variable(width(8));
        let block = m.block();
        let mut h = p.expr();
        for (factor, shift) in [(0x2b5a5 & 0xffff, 7), (0x1d34d & 0xffff, 9)] {
            let factor = m.constant(width(16), factor);
            h = m.multiply(h, factor);
            let shift = m.constant(width(16), shift);
            let high = m.shift_right(h, shift);
            h = m.xor(h, high);
        }
        let hash = |p: u64| {
            let h = (p * 0x2b5a5) & 0xffff;
            let h = ((h ^ (h >> 7)) * 0x1d34d) & 0xffff;
            h ^ (h >> 9)
        };
        let target = m.constant(width(16), hash(0xffff));
        let equal = m.equal(h, target);
        let limit = m.constant(width(16), 1 << 15);
        let below = m.less(p.expr(), limit);
        for condition in [equal, below] {
            let implies = m.implies(y.expr(), condition);
            m.constraint(block, implies);
        }
        let items = [(1, 200), (0, 1)].map(|(value, weight)| {
            let (value, weight) = (m.constant(width(1), value), number(&mut m, weight));
            m.value_item(y.expr(), value, weight)
        });
        m.dist(block, &[], y.expr(), &items);
        let range = m.inside(n.expr(), std::slice::from_ref(&(1..=2)));
        m.constraint(block, range);
        let three = m.constant(width(2), 3);
        let low = m.equal(q.expr(), three);
        let not_low = m.logical_not(low);
        let implies = m.implies(x.expr(), not_low);
        m.constraint(block, implies);
        let zero = m.constant(width(2), 0);
        let none = m.equal(q.expr(), zero);
        let one = is(&mut m, n.expr(), 1);
        let implies = m.implies(none, one);
        m.constraint(block, implies);
        let differ = m.not_equal(q.expr(), three);
        let implies = m.implies(y.expr(), differ);
        m.constraint(block, implies);
        m.solve_before(block, &[x], &[q, y, p]);
        m.solve_before(block, &[q, y, p], &[n]);
        m.finish()
    });
    for seed in 0..20 {
        let (kept, approximate) = kept_values(&mut solver, id, 5, &[4], seed);
        assert!(approximate, "seed {seed}");
        assert_eq!(kept, [0], "seed {seed}");
    }
}

/// `soft hash(p) == C; x -> n == 1; p == 0 -> !x; solve x before n;` with a size `n`,
/// with limits so small that some draws fail after the choice of what to keep: such a
/// call takes the solution of a try, and nothing of it is kept.
#[test]
fn a_solve_that_takes_the_solution_of_a_try_keeps_nothing() {
    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let x = m.variable(width(1));
        let p = m.variable(width(12));
        let n = m.variable(width(8));
        let block = m.block();
        let mut h = p.expr();
        for (factor, shift) in [(0x5a5, 3), (0x34d, 5)] {
            let factor = m.constant(width(12), factor);
            h = m.multiply(h, factor);
            let shift = m.constant(width(12), shift);
            let high = m.shift_right(h, shift);
            h = m.xor(h, high);
        }
        let hash = |p: u64| {
            let h = (p * 0x5a5) & 0xfff;
            let h = ((h ^ (h >> 3)) * 0x34d) & 0xfff;
            h ^ (h >> 5)
        };
        let target = m.constant(width(12), hash(77));
        let equal = m.equal(h, target);
        m.soft(block, &[], equal, &[1]);
        let range = m.inside(n.expr(), std::slice::from_ref(&(1..=2)));
        m.constraint(block, range);
        let one = is(&mut m, n.expr(), 1);
        let implies = m.implies(x.expr(), one);
        m.constraint(block, implies);
        // Ties `p` to `n` for good: the constraint always holds.
        let wide = m.zero_extend(p.expr(), width(16));
        let size = m.zero_extend(n.expr(), width(16));
        let sum = m.add(wide, size);
        let limit = m.constant(width(16), 0xffff);
        let within = m.less(sum, limit);
        m.constraint(block, within);
        m.solve_before(block, &[x], &[n]);
        m.finish()
    });
    with_limits_divided(20, || {
        // The draws of these seeds fail after the choice, and that of seed 0 does not.
        for seed in [2, 3, 6] {
            let found = kept_values(&mut solver, id, 3, &[2], seed);
            assert_eq!(found, (vec![], true), "seed {seed}");
        }
        assert_eq!(kept_values(&mut solver, id, 3, &[2], 0).0, [0]);
    });
}

/// `x -> n == 1; solve x before n;` in a part whose `x` is that of another part, and
/// elements that require `x <= n`: the value of `x` that the size solve draws is kept
/// for the variable that the parts name.
#[test]
fn a_value_is_kept_for_a_variable_of_linked_parts() {
    let mut solver = Solver::new();
    // Two variables without constraints, in a model used twice.
    let pair = solver.add({
        let mut m = ModelBuilder::new();
        let _ = [(); 2].map(|()| m.variable(width(8)));
        m.finish()
    });
    let inner = solver.add({
        let mut m = ModelBuilder::new();
        let [x, n] = [(); 2].map(|()| m.variable(width(8)));
        let [sizes, elements] = [(); 2].map(|()| m.block());
        let bit = m.inside(x.expr(), std::slice::from_ref(&(0..=1)));
        m.constraint(sizes, bit);
        let range = m.inside(n.expr(), std::slice::from_ref(&(1..=3)));
        m.constraint(sizes, range);
        let set = is(&mut m, x.expr(), 1);
        let one = is(&mut m, n.expr(), 1);
        let implies = m.implies(set, one);
        m.constraint(sizes, implies);
        m.solve_before(sizes, &[x], &[n]);
        let holds = m.less_equal(x.expr(), n.expr());
        m.constraint(elements, holds);
        m.finish()
    });
    // The second part shares a variable of the first, so that `x`, which it has too and
    // the third part names, has another number in the model of all parts than its
    // position among their values.
    let link = |variable, part, other| Link {
        variable,
        part,
        other,
    };
    let (second, third) = ([link(0, 0, 0)], [link(0, 1, 1)]);
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let mut set = 0;
    for _ in 0..20_000 {
        let mut call = Call::new();
        let mut values = vec![Value::Random; 2];
        let mut chosen = None;
        for (enabled, sizes) in [(SIZES, &[1][..]), (&[true, true], &[])] {
            let part = |model, values, enabled, links, key, sizes| CallPart {
                part: Part {
                    model,
                    values,
                    enabled,
                    links,
                    priority: &[],
                    member: None,
                    borrowed: &[],
                },
                key,
                sizes,
            };
            let any = [Value::Random; 2];
            let parts = [
                part(pair, &any, &[], &[], 0, &[]),
                part(pair, &any, &[], &second, 1, &[]),
                part(inner, &values, enabled, &third, 2, sizes),
            ];
            let solved = call.solve(&mut solver, &parts, &mut random);
            let solution = solved.expect("no error").expect("a solution");
            assert_eq!(solution.approximate, None);
            let x = solution.values[3];
            assert_eq!(solution.values[4], x);
            match chosen {
                None => {
                    chosen = Some(x);
                    values[1] = Value::Known(solution.values[5]);
                }
                Some(chosen) => {
                    assert_eq!(x, chosen);
                    set += u32::from(x == 1);
                }
            }
        }
    }
    assert_near(f64::from(set) / 20_000.0, 0.5);
}

/// A circle of orderings fails the first solve.
#[test]
fn a_circle_fails_a_solve_of_a_call() {
    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let [x, n] = [(); 2].map(|()| m.variable(width(8)));
        let block = m.block();
        m.solve_before(block, &[x], &[n]);
        m.solve_before(block, &[n], &[x]);
        m.finish()
    });
    let part = CallPart {
        part: Part {
            model: id,
            values: &[Value::Random; 2],
            enabled: &[true],
            links: &[],
            priority: &[],
            member: None,
            borrowed: &[],
        },
        key: 0,
        sizes: &[1],
    };
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let failed = Call::new().solve(&mut solver, &[part], &mut random);
    assert!(matches!(failed, Err(SolveError::CircularOrder { .. })));
}
