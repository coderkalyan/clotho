// SPDX-License-Identifier: MIT

//! A [`Call`] as a caller with array sizes uses it, on the frequencies that the
//! rulings on `dist` beside a size give (18.5.7.1, 18.5.9).

use std::collections::BTreeMap;

use super::{Call, CallPart, Step};
use crate::model::ConstraintId;
use crate::model::{BlockId, DistItem, Expr, Model, ModelBuilder};
use crate::reference::{Preferred, SplitMix64, preferences};
use crate::request::{Cause, ModelId, Part, Request, Value};
use crate::soft::SoftOutcome;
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
    m.dist(block, None, value, &items);
}

/// `value := weight` of 8 bits.
fn item(m: &mut ModelBuilder, value: Expr, v: u64, weight: u64) -> DistItem {
    DistItem::Value {
        left: value,
        value: number(m, v),
        weight: number(m, weight),
    }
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
        let every = vec![true; blocks];
        let last: (&[bool], &[usize]) = (&every, &[]);
        // The runtime's part: forget the sizes and start over when the call says so.
        let found = 'pass: loop {
            let mut values = vec![Value::Random; solves.variables];
            let mut found = None;
            for &(enabled, sizes) in solves.rounds.iter().chain([&last]) {
                let part = CallPart {
                    part: Part {
                        model: solves.model,
                        values: &values,
                        enabled,
                        links: &[],
                        priority: &[],
                    },
                    key: 0,
                    sizes,
                };
                let solution = match call.solve(solver, &[part], &mut random).expect("no error") {
                    Step::Solved(solution) => solution,
                    Step::NoSolution => break 'pass None,
                    Step::Restart => continue 'pass,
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
            break found;
        };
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
        let items = [
            DistItem::Value {
                left: x,
                value: zero,
                weight: w,
            },
            item(m, x, 1, 1),
        ];
        m.dist(sizes, None, x, &items);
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
        m.dist(sizes, Some(set), size, &items);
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
        let range = DistItem::Range {
            left: x,
            low: number(m, 0),
            high: hi,
            weight: number(m, 1),
            signed: false,
            each: true,
        };
        let items = [range, item(m, x, 200, 2)];
        m.dist(sizes, None, x, &items);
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
        let items = [
            DistItem::Value {
                left: size,
                value: number(m, 2),
                weight: w,
            },
            item(m, size, 3, 1),
        ];
        m.dist(sizes, None, size, &items);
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
/// with the elements: `x` forces `y`, so that the weights are not met together, and
/// the call says so.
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
        m.dist(elements, None, y, &items);
        let same = m.equal(x, y);
        m.constraint(elements, same);
    }));
    let solves = Solves {
        model: id,
        variables: 3,
        rounds: &[(SIZES, &[2])],
    };
    let (_, approximate) = count(&mut solver, &solves, 100);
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
        },
        key: 7,
        sizes: &[],
    };
    let mut source = SplitMix64(1);
    let _ = Call::new().solve(&mut solver, &[part, part], &mut move || source.next());
}

/// The rulings on a soft constraint that a size makes impossible only once the
/// elements are there: `b == a[0]; a[0] == 1; soft n == 5; soft n == 2 && b == 0;`
/// keeps `n == 5`, and `a[0] == n; a[0] < 3; soft n == 4;` discards the soft
/// constraint, so that half of the calls fail as they would without it (18.5.13).
#[test]
fn a_soft_size_that_no_size_allows_sizes_nothing() {
    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let [n, b, a] = [(); 3].map(|()| m.variable(width(8)).expr());
        let [sizes, elements] = [(); 2].map(|()| m.block());
        let range = m.inside(n, std::slice::from_ref(&(1..=6)));
        m.constraint(sizes, range);
        let five = is(&mut m, n, 5);
        m.soft(sizes, None, five, &[0]);
        let two = is(&mut m, n, 2);
        let clear = is(&mut m, b, 0);
        let both = m.logical_and(two, clear);
        m.soft(sizes, None, both, &[1]);
        let same = m.equal(b, a);
        m.constraint(elements, same);
        let one = is(&mut m, a, 1);
        m.constraint(elements, one);
        m.finish()
    });
    let solves = Solves {
        model: id,
        variables: 3,
        rounds: &[(SIZES, &[0])],
    };
    let counts = frequencies(&mut solver, &solves, 200);
    assert_near(share(&counts, |v| v == Some(&[5, 1, 1])), 1.0);

    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let [n, a] = [(); 2].map(|()| m.variable(width(8)).expr());
        let [sizes, elements] = [(); 2].map(|()| m.block());
        let range = m.inside(n, std::slice::from_ref(&(1..=4)));
        m.constraint(sizes, range);
        let four = is(&mut m, n, 4);
        m.soft(sizes, None, four, &[0]);
        let same = m.equal(a, n);
        m.constraint(elements, same);
        let three = number(&mut m, 3);
        let below = m.less(a, three);
        m.constraint(elements, below);
        m.finish()
    });
    let solves = Solves {
        model: id,
        variables: 2,
        rounds: &[(SIZES, &[0])],
    };
    let counts = frequencies(&mut solver, &solves, 20_000);
    assert_near(share(&counts, |v| v == Some(&[1, 1])), 0.25);
    assert_near(share(&counts, |v| v == Some(&[2, 2])), 0.25);
    assert_near(share(&counts, |v| v.is_none()), 0.5);
}

/// `soft n == 1; soft a[0] == 4 && n == 3;`: a constraint on elements steers no size,
/// and the call keeps all that the size solve kept at its first try.
#[test]
fn a_soft_constraint_on_elements_steers_no_size() {
    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let [n, a] = [(); 2].map(|()| m.variable(width(8)).expr());
        let [sizes, elements] = [(); 2].map(|()| m.block());
        let range = m.inside(n, std::slice::from_ref(&(1..=4)));
        m.constraint(sizes, range);
        let one = is(&mut m, n, 1);
        m.soft(sizes, None, one, &[0]);
        let four = is(&mut m, a, 4);
        let three = is(&mut m, n, 3);
        let both = m.logical_and(four, three);
        m.soft(elements, None, both, &[1]);
        m.finish()
    });
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    for _ in 0..100 {
        let mut call = Call::new();
        let mut values = [Value::Random; 2];
        for (enabled, sizes) in [(SIZES, &[0usize][..]), (&[true, true], &[])] {
            let part = CallPart {
                part: Part {
                    model: id,
                    values: &values,
                    enabled,
                    links: &[],
                    priority: &[],
                },
                key: 0,
                sizes,
            };
            let step = call
                .solve(&mut solver, &[part], &mut random)
                .expect("no error");
            let Step::Solved(solution) = step else {
                panic!("{step:?}");
            };
            assert_eq!(solution.values[0], 1);
            values[0] = Value::Known(1);
        }
    }
}

/// `soft data.size() == 4;` with `data[7] == 8'hFF` in a subclass: at size 4 the
/// element is missing, so the soft constraint holds at no size and the array keeps the
/// 16 elements that it has (18.4), which `reach` then says, and nothing warns.
#[test]
fn an_overridden_default_size_is_not_used() {
    let mut solver = Solver::new();
    let id = solver.add({
        let mut m = ModelBuilder::new();
        let [size, element] = [(); 2].map(|()| m.variable(width(8)).expr());
        let [sizes, elements] = [(); 2].map(|()| m.block());
        let four = is(&mut m, size, 4);
        m.soft(sizes, None, four, &[0]);
        let full = is(&mut m, element, 255);
        m.constraint(elements, full);
        m.finish()
    });
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let mut call = Call::new();
    let mut restarts = 0;
    let found = loop {
        let mut used = false;
        let random_values = [Value::Random; 2];
        call.reach(
            &mut solver,
            id,
            0,
            &random_values,
            SIZES,
            true,
            |_, variable| used |= variable == 0,
        );
        let mut values = random_values;
        let mut size = 16;
        if used {
            let part = CallPart {
                part: Part {
                    model: id,
                    values: &values,
                    enabled: SIZES,
                    links: &[],
                    priority: &[],
                },
                key: 0,
                sizes: &[0],
            };
            match call
                .solve(&mut solver, &[part], &mut random)
                .expect("no error")
            {
                Step::Solved(solution) => size = solution.values[0],
                Step::NoSolution => panic!("there is a size"),
                Step::Restart => {
                    restarts += 1;
                    continue;
                }
            }
        }
        values[0] = Value::Known(size);
        if size <= 7 {
            values[1] = Value::Error(Cause::Missing);
        }
        let part = CallPart {
            part: Part {
                model: id,
                values: &values,
                enabled: &[true, true],
                links: &[],
                priority: &[],
            },
            key: 0,
            sizes: &[],
        };
        match call
            .solve(&mut solver, &[part], &mut random)
            .expect("no error")
        {
            Step::Solved(solution) => {
                assert_eq!(solution.approximate, None);
                assert_eq!(solution.soft[0].outcome, SoftOutcome::Conflict);
                break solution.values.to_vec();
            }
            Step::NoSolution => panic!("16 elements are a solution"),
            Step::Restart => restarts += 1,
        }
    };
    assert_eq!(found, [16, 255]);
    assert!(restarts > 0);
}

/// A problem over a size `n` of 2 bits, `b`, which soft constraints on sizes can read,
/// and an element `x`: hard constraints and soft ones of distinct strength without and
/// with `x`, each soft one in a block of its own after those of the hard ones.
fn sized_problem(seed: u64) -> (Model, Vec<bool>, String) {
    let mut random = SplitMix64(seed * 101 + 3);
    let mut below = move |count: u64| random.below(count);
    let mut m = ModelBuilder::new();
    let [n, b, x] = [2, 1, 2].map(|bits| m.variable(width(bits)).expr());
    let [sizes, elements] = [(); 2].map(|()| m.block());
    let mut text = format!("seed {seed}");
    let wide = m.zero_extend(b, width(2));
    let mut condition = |m: &mut ModelBuilder, below: &mut dyn FnMut(u64) -> u64, on_x: bool| {
        let left = if on_x {
            x
        } else {
            [n, wide][below(2) as usize]
        };
        let right = match below(3) {
            0 => [n, wide][below(2) as usize],
            _ => m.constant(width(2), below(4)),
        };
        let kind = below(3);
        text += &format!("; {kind} {left:?} {right:?}");
        match kind {
            0 => m.equal(left, right),
            1 => m.not_equal(left, right),
            _ => m.less(left, right),
        }
    };
    if below(2) == 0 {
        let hard = condition(&mut m, &mut below, false);
        m.constraint(sizes, hard);
    }
    for _ in 0..below(3) {
        let hard = condition(&mut m, &mut below, true);
        m.constraint(elements, hard);
    }
    let mut free = Vec::new();
    let mut priorities: Vec<u32> = (0..3).collect();
    for _ in 0..1 + below(3) {
        let priority = priorities.remove(below(priorities.len() as u64) as usize);
        let on_x = below(3) == 0;
        let soft = condition(&mut m, &mut below, on_x);
        let block = m.block();
        m.soft(block, None, soft, &[priority]);
        free.push(!on_x);
    }
    (m.finish(), free, text)
}

/// What a call of [`sized_problem`] comes to, by the frequencies of its results: the
/// rules of [`Call::judge`] by enumeration.
/// Also whether a pass of it probes.
fn sized_expectation(model: &Model, free: &[bool]) -> (BTreeMap<Option<Vec<u64>>, f64>, bool) {
    let count = free.len();
    // The soft constraints of `model` in `softs`, with the hard ones, and those on
    // elements too where `n` is given.
    let solve = |softs: &[usize], n: Option<u64>| {
        let mut enabled = vec![true, n.is_some()];
        enabled.extend((0..count).map(|soft| softs.contains(&soft)));
        let values = [
            n.map_or(Value::Random, Value::Known),
            Value::Random,
            Value::Random,
        ];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        preferences(model, request).expect("no error")
    };
    let block = |id: ConstraintId| model.block(id).index() - 2;
    let lost = |preferred: &Preferred, soft: usize| {
        let found = preferred
            .outcomes
            .iter()
            .find(|&&(id, _)| block(id) == soft);
        found.is_some_and(|&(_, outcome)| outcome != SoftOutcome::Kept)
    };
    let elements: Vec<usize> = (0..count).filter(|&soft| !free[soft]).collect();
    let with = |softs: &[usize]| [softs, &elements].concat();
    // A pass without `gone`: the soft constraints that the size solve keeps and the
    // sizes of its solutions, and what it has discarded added to `gone`.
    let pass = |gone: &mut Vec<usize>| loop {
        let held: Vec<usize> = (0..count)
            .filter(|&soft| free[soft] && !gone.contains(&soft))
            .collect();
        let preferred = solve(&held, None);
        let discarded: Vec<usize> = held
            .iter()
            .copied()
            .filter(|&s| lost(&preferred, s))
            .collect();
        if discarded.is_empty() {
            let sizes: Vec<u64> = preferred.solutions.iter().map(|s| s[0]).collect();
            break (held, sizes);
        }
        gone.extend(discarded);
    };
    let last = |gone: &[usize], n: u64| {
        let held: Vec<usize> = (0..count).filter(|&soft| !gone.contains(&soft)).collect();
        solve(&held, Some(n))
    };
    // Probing: from the strongest down, those that hold at some size.
    let priority = |soft: usize| {
        let found = model
            .constraints()
            .find(|&(id, _)| model.block(id).index() == soft + 2);
        model
            .soft(found.expect("one").0)
            .expect("soft")
            .priority
            .clone()
    };
    let mut order: Vec<usize> = (0..count).filter(|&soft| free[soft]).collect();
    order.sort_by_key(|&soft| std::cmp::Reverse(priority(soft)));
    let mut verified = Vec::new();
    for soft in order {
        let held = [&verified[..], &[soft]].concat();
        let sizes = solve(&held, None);
        let holds = sizes.solutions.iter().any(|solution| {
            let preferred = solve(&with(&held), Some(solution[0]));
            !held.iter().any(|&s| lost(&sizes, s) || lost(&preferred, s))
                && !preferred.solutions.is_empty()
        });
        if holds {
            verified.push(soft);
        }
    }
    let probed: Vec<usize> = (0..count)
        .filter(|&soft| free[soft] && !verified.contains(&soft))
        .collect();

    let mut expected = BTreeMap::new();
    let mut add = |preferred: &Preferred, share: f64| {
        if preferred.solutions.is_empty() {
            *expected.entry(None).or_insert(0.0) += share;
        }
        for solution in &preferred.solutions {
            let each = share / preferred.solutions.len() as f64;
            *expected.entry(Some(solution.clone())).or_insert(0.0) += each;
        }
    };
    let mut gone = Vec::new();
    let (held, sizes) = pass(&mut gone);
    let mut discarded = gone.clone();
    discarded.sort_unstable();
    let mut again = 0.0;
    let mut probes = false;
    for &n in &sizes {
        let share = 1.0 / sizes.len() as f64;
        let preferred = last(&gone, n);
        let kept = !preferred.solutions.is_empty() && !held.iter().any(|&s| lost(&preferred, s));
        probes |= !kept && !held.is_empty();
        if kept || held.is_empty() || probed == discarded {
            add(&preferred, share);
        } else {
            again += share;
        }
    }
    if again > 0.0 {
        let mut gone = probed;
        let (_, sizes) = pass(&mut gone);
        for &n in &sizes {
            add(&last(&gone, n), again / sizes.len() as f64);
        }
        if sizes.is_empty() {
            *expected.entry(None).or_insert(0.0) += again;
        }
    }
    if sizes.is_empty() {
        expected.insert(None, 1.0);
    }
    (expected, probes)
}

#[test]
fn random_soft_sizes_are_kept_as_the_reference_keeps_them() {
    let mut probed = 0;
    for seed in 0..600 {
        let (model, free, text) = sized_problem(seed);
        let (expected, probes) = sized_expectation(&model, &free);
        let mut rounds = vec![true, false];
        rounds.extend(free.iter().copied());
        let mut solver = Solver::new();
        let id = solver.add(model);
        let solves = Solves {
            model: id,
            variables: 3,
            rounds: &[(&rounds, &[0])],
        };
        let calls = 1500;
        let (counts, _) = count(&mut solver, &solves, calls);
        probed += u32::from(probes);
        for result in counts.keys() {
            assert!(
                expected.contains_key(result),
                "{text}: {result:?} of {expected:?}"
            );
        }
        let statistic: f64 = expected
            .iter()
            .map(|(result, &share)| {
                let found = counts.get(result).copied().unwrap_or(0.0);
                f64::from(calls) * (found - share) * (found - share) / share
            })
            .sum();
        let freedom = expected.len().saturating_sub(1) as f64;
        // Six standard deviations of the chi-square distribution above its mean, and
        // room for the long tail of one with few degrees of freedom.
        let limit = freedom + 6.0 * (2.0 * freedom).sqrt() + 12.0;
        assert!(
            statistic <= limit,
            "{text}: {statistic} over {limit}: {counts:?} {expected:?}"
        );
    }
    assert!(probed > 50, "{probed} problems probe");
}

/// A size that a `disable soft` frees, and a hard constraint that fails in a later
/// solve beside a soft size that is kept: neither takes what the call cannot do yet.
#[test]
fn a_soft_size_that_a_disable_removes_sizes_nothing() {
    let mut solver = Solver::new();
    let id = solver.add(model(|m, [n, gone, state], sizes, elements| {
        let three = is(m, n, 3);
        m.soft(sizes, None, three, &[0]);
        let operand = m.variable_at(0).expect("the size");
        m.disable_soft(sizes, None, &[operand], &[1]);
        let two = is(m, gone, 2);
        m.soft(sizes, None, two, &[2]);
        let ten = number(m, 10);
        let quotient = m.divide_unsigned(ten, state);
        let holds = m.less(quotient, ten);
        m.constraint(elements, holds);
    }));
    let part = |values, enabled, sizes| CallPart {
        part: Part {
            model: id,
            values,
            enabled,
            links: &[],
            priority: &[],
        },
        key: 1,
        sizes,
    };
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let mut call = Call::new();
    let first = [Value::Random, Value::Random, Value::Known(0)];
    let sizes = [part(&first, SIZES, &[0, 1])];
    // The one that is disabled is left out of the walk too.
    let step = call.solve(&mut solver, &sizes, &mut random);
    assert!(matches!(step, Ok(Step::Restart)));
    let step = call.solve(&mut solver, &sizes, &mut random);
    assert!(matches!(step, Ok(Step::Solved(_))));
    // The error in the last solve is not one that the soft size makes: the call ends
    // with it, after probing whether that size is the cause.
    let last = [Value::Known(1), Value::Known(2), Value::Known(0)];
    let last = [part(&last, &[true, true], &[])];
    let ends = (0..8).find_map(|_| {
        match call.solve(&mut solver, &last, &mut random) {
            Ok(Step::Restart) => {}
            ends => return Some(ends.map(|_| ())),
        }
        while let Step::Restart = call.solve(&mut solver, &sizes, &mut random).unwrap() {}
        None
    });
    assert!(matches!(
        ends,
        Some(Err(SolveError::InvalidConstraint { .. }))
    ));
}
