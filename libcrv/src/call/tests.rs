// SPDX-License-Identifier: MIT

//! A [`Call`] as a caller with array sizes uses it, on the frequencies that the
//! rulings on `dist` beside a size give (18.5.7.1, 18.5.9).

use std::collections::BTreeMap;

use super::{Call, CallPart};
use crate::model::{BlockId, DistItem, Expr, Model, ModelBuilder};
use crate::reference::SplitMix64;
use crate::request::{ModelId, Part, Value};
use crate::solver::{SolveError, Solver};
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

/// `d dist {0 := 1, 1 := 1}; d -> n == 1; solve x before n;` with a size `n` and
/// elements that require `a == x && a < 3`. Where the size solve has drawn `x == 3`,
/// its value is given up and the item of `d` stays, so that `d` is 1 in half of the
/// calls.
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
        // Ties `x` to `d`, also where the size is known.
        let sum = m.add(x, d);
        let limit = number(m, 100);
        let within = m.less(sum, limit);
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
    assert_near(share(&counts, |v| v.unwrap()[0] == 1), 0.5);
    assert_near(approximate, 0.25);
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
