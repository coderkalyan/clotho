// SPDX-License-Identifier: MIT

use crate::model::{DistItem, Expr, Model, ModelBuilder};
use crate::random::SplitMix64;
use crate::reference::{One, assert_distribution, require, soft_left_out, weighted};
use crate::request::{Link, Part, Request, Value};
use crate::solver::{SolveError, Solver};
use crate::width::Width;

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

fn constant(m: &mut ModelBuilder, like: Expr, value: u64) -> Expr {
    let width = m.width(like);
    m.constant(width, value)
}

/// `expr == value`.
fn is(m: &mut ModelBuilder, expr: Expr, value: u64) -> Expr {
    let value = constant(m, expr, value);
    m.equal(expr, value)
}

/// A soft constraint in a block of its own.
fn soft(m: &mut ModelBuilder, expr: Expr) {
    let block = m.block();
    m.soft(block, None, expr);
}

/// Items that match one value each, with these weights.
fn items(m: &mut ModelBuilder, expr: Expr, values: &[(u64, u64)]) -> Vec<DistItem> {
    values
        .iter()
        .map(|&(value, weight)| {
            let value = constant(m, expr, value);
            DistItem::Matching {
                matches: m.equal(expr, value),
                weight: m.constant(width(32), weight),
                bounds: (value, value),
                each: false,
            }
        })
        .collect()
}

fn dist(m: &mut ModelBuilder, expr: Expr, values: &[(u64, u64)], is_soft: bool) {
    let items = items(m, expr, values);
    let block = m.block();
    if is_soft {
        m.soft_dist(block, None, expr, &items);
    } else {
        m.dist(block, None, expr, &items);
    }
}

/// The values of each of `calls` calls with all variables random.
fn drawn(model: Model, calls: u32) -> Vec<Vec<u64>> {
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut random = SplitMix64(3);
    (0..calls)
        .map(|_| {
            let solved = solver.solve(request, &mut random);
            solved.expect("no limit").expect("a solution").to_vec()
        })
        .collect()
}

/// The values that variable `number` takes in 200 calls.
fn taken(model: Model, number: usize) -> Vec<u64> {
    let mut values: Vec<u64> = drawn(model, 200).iter().map(|v| v[number]).collect();
    values.sort_unstable();
    values.dedup();
    values
}

/// The packet of the example in 18.5.13: `soft length inside {32, 1024}; soft mode ->
/// length == 1024;`.
#[test]
fn the_packet_of_the_clause() {
    for mode_is_set in [false, true] {
        let mut m = ModelBuilder::new();
        let mode = m.variable(width(1)).expr();
        let length = m.variable(width(32)).expr();
        let lengths = m.inside(length, &[32..=32, 1024..=1024]);
        soft(&mut m, lengths);
        let long = is(&mut m, length, 1024);
        let block = m.block();
        m.soft(block, Some(mode), long);
        let given = is(&mut m, length, 1512);
        require(&mut m, given);
        if mode_is_set {
            require(&mut m, mode);
        }
        for values in drawn(m.finish(), 50) {
            assert_eq!(values, [u64::from(mode_is_set), 1512]);
        }
    }
}

/// `soft x > 10; soft x < 100;` and, higher, `soft x inside {[5:9]}`: the first
/// cannot be kept with the last, the second can.
#[test]
fn later_constraints_have_priority() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let ten = constant(&mut m, x, 10);
    let hundred = constant(&mut m, x, 100);
    let above = m.less(ten, x);
    soft(&mut m, above);
    let below = m.less(x, hundred);
    soft(&mut m, below);
    let few = m.inside(x, &[5..=5, 6..=9]);
    soft(&mut m, few);
    assert_eq!(taken(m.finish(), 0), [5, 6, 7, 8, 9]);
}

/// The conceptual model of 18.5.13.1: both, else the higher one, else the lower one,
/// else neither.
#[test]
fn two_soft_constraints_in_the_order_of_the_clause() {
    let cases = [
        // The ranges of `c1` and the lower `c2`, and the values of `x` under the hard
        // `x < 4`.
        (1..=2, 2..=3, vec![2]),
        (1..=1, 2..=2, vec![1]),
        (9..=9, 2..=2, vec![2]),
        (9..=9, 9..=9, vec![0, 1, 2, 3]),
    ];
    for (first, second, expected) in cases {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(4)).expr();
        let four = constant(&mut m, x, 4);
        let below = m.less(x, four);
        require(&mut m, below);
        for range in [&second, &first] {
            let inside = m.inside(x, std::slice::from_ref(range));
            soft(&mut m, inside);
        }
        assert_eq!(taken(m.finish(), 0), expected, "{first:?} and {second:?}");
    }
}

/// Selection sees what a `dist` requires and not its weights: `soft x == 5` beside
/// `x dist {0, 5}` is kept, whichever is made first.
#[test]
fn a_soft_constraint_beside_a_distribution_is_kept() {
    for soft_first in [false, true] {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(8)).expr();
        let five = is(&mut m, x, 5);
        if soft_first {
            soft(&mut m, five);
        }
        dist(&mut m, x, &[(0, 1000), (5, 1)], false);
        if !soft_first {
            soft(&mut m, five);
        }
        assert_eq!(taken(m.finish(), 0), [5]);
    }
}

#[test]
fn a_soft_distribution_weighs_where_it_is_kept() {
    let kept = || {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(8)).expr();
        dist(&mut m, x, &[(1, 1), (2, 3)], true);
        (m, x)
    };
    let expected = [(vec![1], 0.25), (vec![2], 0.75)];
    assert_distribution("kept", kept().0.finish(), &[Value::Random], &expected, 4000);

    // A higher soft constraint outside its items drops it, weights and all.
    let (mut m, x) = kept();
    let seven = is(&mut m, x, 7);
    soft(&mut m, seven);
    assert_eq!(taken(m.finish(), 0), [7]);

    // So does a hard one.
    let (mut m, x) = kept();
    let seven = is(&mut m, x, 7);
    require(&mut m, seven);
    assert_eq!(taken(m.finish(), 0), [7]);

    // A higher soft constraint inside them leaves it, though its weights cannot be
    // met.
    let (mut m, x) = kept();
    let one = is(&mut m, x, 1);
    soft(&mut m, one);
    assert_eq!(taken(m.finish(), 0), [1]);
}

/// A soft distribution under a random condition: the condition is chosen as without
/// weights, and the weights apply where it holds.
#[test]
fn a_soft_distribution_under_a_condition() {
    let mut m = ModelBuilder::new();
    let [g, x] = [1, 2].map(|bits| m.variable(width(bits)).expr());
    let items = items(&mut m, x, &[(1, 1), (2, 3)]);
    let block = m.block();
    m.soft_dist(block, Some(g), x, &items);
    let model = m.finish();
    let values = [Value::Random; 2];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let expected = weighted(&model, request);
    assert_distribution("conditional", model, &values, &expected, 6000);
}

#[test]
fn soft_constraints_alone_never_fail() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let one = is(&mut m, x, 1);
    soft(&mut m, one);
    let two = is(&mut m, x, 2);
    soft(&mut m, two);
    let never = m.not_equal(x, x);
    soft(&mut m, never);
    assert_eq!(taken(m.finish(), 0), [2]);
}

/// A soft constraint that is false on state values is left out; an error in one still
/// fails the call, as anywhere (18.5.12).
#[test]
fn soft_constraints_on_state_values() {
    let mut m = ModelBuilder::new();
    let [x, s] = [(); 2].map(|()| m.variable(width(8)).expr());
    let positive = m.not_equal(s, x);
    require(&mut m, positive);
    let one = is(&mut m, s, 1);
    soft(&mut m, one);
    let mut solver = One::new(m.finish());
    let enabled = [true; 2];
    for (state, fails) in [(Value::Known(0), false), (Value::Error, true)] {
        let values = [Value::Random, state];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let solved = solver.solve(request, &mut SplitMix64(1));
        if fails {
            assert!(matches!(solved, Err(SolveError::InvalidConstraint { .. })));
        } else {
            assert!(solved.expect("no limit").is_some());
        }
    }
}

/// No square is 5 modulo 2^32, which nothing proves: the call ends at its limit, and
/// does not leave the constraint out, whether it is alone or among others.
#[test]
fn an_undecided_soft_constraint_ends_the_call_at_the_limit() {
    for others in [0, 3] {
        let mut m = ModelBuilder::new();
        let y = m.variable(width(32)).expr();
        let square = m.multiply(y, y);
        let five = is(&mut m, square, 5);
        soft(&mut m, five);
        for _ in 0..others {
            let z = m.variable(width(8)).expr();
            let zero = is(&mut m, z, 0);
            soft(&mut m, zero);
        }
        let model = m.finish();
        let values = vec![Value::Random; model.variables().len()];
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let solved = One::new(model)
            .solve(request, &mut SplitMix64(1))
            .map(|_| ());
        assert_eq!(solved, Err(SolveError::LimitReached));
    }
}

/// Among many soft constraints, only those that conflict are left out: `x[i] == i`,
/// and higher, `x[3] == x[4]` and `x[9] == 0`.
#[test]
fn only_what_conflicts_is_left_out() {
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = (0..16).map(|_| m.variable(width(8)).expr()).collect();
    for (number, &x) in (0..).zip(&x) {
        let own = is(&mut m, x, number);
        soft(&mut m, own);
    }
    let same = m.equal(x[3], x[4]);
    soft(&mut m, same);
    let zero = is(&mut m, x[9], 0);
    soft(&mut m, zero);
    for values in drawn(m.finish(), 20) {
        for (number, &value) in (0..).zip(&values) {
            let expected = match number {
                // `x[4] == 4` is higher than `x[3] == 3`.
                3 => 4,
                9 => 0,
                _ => number,
            };
            assert_eq!(value, expected, "x[{number}]");
        }
    }
}

/// Three variables of one bit cannot all differ, which narrowing does not show.
#[test]
fn what_narrowing_lets_through_may_still_not_hold() {
    let mut m = ModelBuilder::new();
    let a: Vec<Expr> = (0..4).map(|_| m.variable(width(1)).expr()).collect();
    for (x, y) in [(0, 1), (1, 2), (0, 2)] {
        let differ = m.not_equal(a[x], a[y]);
        soft(&mut m, differ);
    }
    // One that narrowing rules out, at the lowest priority.
    let zero = is(&mut m, a[3], 0);
    let block = m.block();
    m.constraint(block, zero);
    let one = is(&mut m, a[3], 1);
    soft(&mut m, one);
    // The last two soft constraints of the three have the higher priority.
    for values in drawn(m.finish(), 200) {
        assert!(values[1] != values[2] && values[0] != values[2] && values[3] == 0);
    }
}

#[test]
fn a_soft_constraint_that_is_an_error_is_not_accepted() {
    let mut m = ModelBuilder::new();
    let n = m.variable(width(4)).expr();
    let ten = constant(&mut m, n, 10);
    let quotient = m.divide_unsigned(ten, n);
    let five = is(&mut m, quotient, 5);
    soft(&mut m, five);
    let model = m.finish();
    assert!(model.accepts(&[2]));
    assert!(model.accepts(&[3]));
    assert!(!model.accepts(&[0]));
}

/// Selection reads no random words: a call with soft constraints draws as one with the
/// kept ones hard and the others absent.
#[test]
fn selection_takes_no_random_words() {
    let build = |with_soft: bool| {
        let mut m = ModelBuilder::new();
        let [x, y] = [(); 2].map(|()| m.variable(width(8)).expr());
        let less = m.less(x, y);
        require(&mut m, less);
        if with_soft {
            let zero = is(&mut m, y, 0);
            soft(&mut m, zero);
        }
        let hundred = constant(&mut m, y, 100);
        let small = m.less(y, hundred);
        if with_soft {
            soft(&mut m, small);
        } else {
            require(&mut m, small);
        }
        m.finish()
    };
    assert_eq!(drawn(build(true), 100), drawn(build(false), 100));
}

/// The parts of a call have their priorities in order, whichever variable they link.
#[test]
fn a_later_part_has_priority() {
    let part = |value: u64| {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(8)).expr();
        let is = is(&mut m, x, value);
        soft(&mut m, is);
        m.finish()
    };
    let mut solver = Solver::new();
    let ids = [solver.add(part(1)), solver.add(part(2))];
    for (first, second, expected) in [(0, 1, 2), (1, 0, 1)] {
        let links = [Link {
            variable: 0,
            part: 0,
            other: 0,
        }];
        let values = [Value::Random];
        let parts = [
            Part {
                model: ids[first],
                values: &values,
                enabled: &[true],
                links: &[],
            },
            Part {
                model: ids[second],
                values: &values,
                enabled: &[true],
                links: &links,
            },
        ];
        let solved = solver.solve(&parts, &mut SplitMix64(1));
        assert_eq!(solved.expect("no limit").expect("a solution")[0], expected);
    }
}

/// Bytes keep which constraints are soft.
#[test]
fn a_model_with_soft_constraints_round_trips() {
    let mut m = ModelBuilder::new();
    let [g, x] = [1, 4].map(|bits| m.variable(width(bits)).expr());
    let one = is(&mut m, x, 1);
    let block = m.block();
    m.soft(block, Some(g), one);
    soft(&mut m, one);
    let items = items(&mut m, x, &[(1, 1), (2, 3)]);
    let block = m.block();
    m.soft_dist(block, Some(g), x, &items);
    let model = m.finish();
    let bytes = model.to_bytes();
    let again = Model::from_bytes(&bytes);
    assert_eq!(again.to_bytes(), bytes);
    for (id, _) in model.constraints() {
        assert!(again.is_soft(id));
    }
}

/// Soft constraints of several kinds among hard ones, and now and then a distribution,
/// hard or soft.
fn random_problem(seed: u64) -> (Model, Vec<Value>) {
    let mut random = SplitMix64(seed);
    let mut below = move |n: u64| random.next() % n;
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = (0..3).map(|_| m.variable(width(3)).expr()).collect();
    let s = m.variable(width(3)).expr();
    let c = m.variable(width(1)).expr();
    let constraint = |m: &mut ModelBuilder, below: &mut dyn FnMut(u64) -> u64| {
        let a = x[below(3) as usize];
        let b = x[below(3) as usize];
        match below(7) {
            0 => is(m, a, below(8)),
            1 => m.less(a, b),
            2 => m.not_equal(a, b),
            3 => {
                let low = below(8);
                let range = low..=low + below(8 - low);
                m.inside(a, std::slice::from_ref(&range))
            }
            4 => {
                let sum = m.add(a, b);
                is(m, sum, below(8))
            }
            5 => {
                let holds = is(m, a, below(8));
                let then = m.less(b, s);
                m.implies(holds, then)
            }
            _ => is(m, s, below(8)),
        }
    };
    for _ in 0..below(3) {
        let hard = constraint(&mut m, &mut below);
        require(&mut m, hard);
    }
    let with_dist = below(3) == 0;
    let count = 1 + below(6);
    let dist_at = below(count);
    // Its own stream, so that the problems without stay what they are.
    let mut disabling = SplitMix64(!seed);
    for number in 0..count {
        if with_dist && number == dist_at {
            let target = x[below(3) as usize];
            let values = [(below(4), 1 + below(3)), (4 + below(4), 1 + below(3))];
            dist(&mut m, target, &values, below(2) == 0);
        }
        let expr = constraint(&mut m, &mut below);
        if disabling.next().is_multiple_of(4) {
            let block = m.block();
            m.soft(block, Some(c), expr);
        } else {
            soft(&mut m, expr);
        }
        if disabling.next().is_multiple_of(4) {
            let variable = x[(disabling.next() % 3) as usize];
            match disabling.next() % 3 {
                0 => disable(&mut m, &[variable]),
                1 => disable_if(&mut m, c, &[variable]),
                _ => {
                    let other = x[(disabling.next() % 3) as usize];
                    let condition = m.less(other, s);
                    disable_if(&mut m, condition, &[variable]);
                }
            }
        }
    }
    let values = vec![
        Value::Random,
        Value::Random,
        Value::Random,
        Value::Known(below(8)),
        Value::Random,
    ];
    (m.finish(), values)
}

#[test]
fn random_problems_have_the_probabilities_of_the_reference() {
    let mut unsolvable = 0;
    for seed in 0..600 {
        let (model, values) = random_problem(seed);
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let expected = weighted(&model, request);
        unsolvable += u32::from(expected.is_empty());
        let draws = (40 * expected.len() as u32).clamp(100, 2000);
        assert_distribution(&format!("problem {seed}"), model, &values, &expected, draws);
    }
    assert!(unsolvable < 300, "{unsolvable} without a solution");
}

/// `disable soft` of `variables` in a block of its own.
fn disable(m: &mut ModelBuilder, variables: &[Expr]) {
    let block = m.block();
    m.disable_soft(block, None, variables);
}

/// `soft x == 3; disable soft x; soft x inside {1, 2};` of 18.5.13.2: only what was
/// made before is left out.
#[test]
fn disable_soft_leaves_out_the_lower_ones() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(2)).expr();
    let three = is(&mut m, x, 3);
    soft(&mut m, three);
    disable(&mut m, &[x]);
    let range = 1..=2;
    let few = m.inside(x, std::slice::from_ref(&range));
    soft(&mut m, few);
    assert_eq!(taken(m.finish(), 0), [1, 2]);
}

/// `soft x == 5; disable soft x; soft x dist {5, 8};` of 18.5.13.2 gives 5 and 8
/// alike.
#[test]
fn disable_soft_before_a_soft_distribution() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let five = is(&mut m, x, 5);
    soft(&mut m, five);
    disable(&mut m, &[x]);
    dist(&mut m, x, &[(5, 1), (8, 1)], true);
    let expected = [(vec![5], 0.5), (vec![8], 0.5)];
    assert_distribution("clause", m.finish(), &[Value::Random], &expected, 2000);
}

/// A call does not look at a soft constraint that a `disable soft` covers.
#[test]
fn an_error_in_a_disabled_soft_constraint_is_accepted() {
    let mut m = ModelBuilder::new();
    let n = m.variable(width(4)).expr();
    let ten = constant(&mut m, n, 10);
    let quotient = m.divide_unsigned(ten, n);
    let five = is(&mut m, quotient, 5);
    soft(&mut m, five);
    disable(&mut m, &[n]);
    assert!(m.finish().accepts(&[0]));
}

/// The third example of 18.5.13.2: only a soft constraint in which the variable
/// appears is left out, and its condition does not count.
#[test]
fn disable_soft_does_not_look_at_conditions() {
    // `p -> soft q; soft !p || q;` and then `disable soft` of `disabled`.
    let model = |disabled: usize| {
        let mut m = ModelBuilder::new();
        let [p, q] = [(); 2].map(|()| m.variable(width(1)).expr());
        let block = m.block();
        m.soft(block, Some(p), q);
        let not = m.not(p);
        let implied = m.or(not, q);
        soft(&mut m, implied);
        // Says with `q == 0` what of the two is left.
        let no = is(&mut m, q, 0);
        require(&mut m, no);
        disable(&mut m, &[[p, q][disabled]]);
        m.finish()
    };
    // Without `soft !p || q`, `p -> soft q` still says that `q` is 0 only with
    // `p` 0.
    assert_eq!(taken(model(0), 0), [0]);
    // Without both, `p` is free.
    assert_eq!(taken(model(1), 0), [0, 1]);
}

#[test]
fn disable_soft_of_a_disabled_block_does_nothing() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let one = is(&mut m, x, 1);
    soft(&mut m, one);
    disable(&mut m, &[x]);
    let mut solver = One::new(m.finish());
    let values = [Value::Random];
    for (enabled, expected) in [([true, false], true), ([true, true], false)] {
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let mut random = SplitMix64(1);
        let all_one = (0..50).all(|_| {
            let solved = solver.solve(request, &mut random);
            solved.expect("no limit").expect("a solution")[0] == 1
        });
        assert_eq!(all_one, expected, "{enabled:?}");
    }
}

/// What is left out is not looked at, so that an error in it does not fail the call.
#[test]
fn a_constraint_that_is_left_out_has_no_error() {
    let mut m = ModelBuilder::new();
    let [x, s] = [(); 2].map(|()| m.variable(width(8)).expr());
    let same = m.equal(x, s);
    soft(&mut m, same);
    disable(&mut m, &[x]);
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random, Value::Error],
        enabled: &[true, true],
    };
    let solved = solver.solve(request, &mut SplitMix64(1));
    assert!(solved.expect("no limit").is_some());
}

/// A `disable soft` of a later part covers what earlier parts say of a linked
/// variable.
#[test]
fn disable_soft_of_a_later_part() {
    let mut solver = Solver::new();
    let first = {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(8)).expr();
        let one = is(&mut m, x, 1);
        soft(&mut m, one);
        solver.add(m.finish())
    };
    let second = {
        let mut m = ModelBuilder::new();
        let x = m.variable(width(8)).expr();
        disable(&mut m, &[x]);
        solver.add(m.finish())
    };
    let links = [Link {
        variable: 0,
        part: 0,
        other: 0,
    }];
    let values = [Value::Random];
    let parts = [
        Part {
            model: first,
            values: &values,
            enabled: &[true],
            links: &[],
        },
        Part {
            model: second,
            values: &values,
            enabled: &[true],
            links: &links,
        },
    ];
    let mut random = SplitMix64(1);
    let others = (0..20).any(|_| {
        let solved = solver.solve(&parts, &mut random);
        solved.expect("no limit").expect("a solution")[0] != 1
    });
    assert!(others);
}

#[test]
fn a_model_with_disable_soft_round_trips() {
    let mut m = ModelBuilder::new();
    let [c, x] = [1, 4].map(|bits| m.variable(width(bits)).expr());
    let one = is(&mut m, x, 1);
    soft(&mut m, one);
    disable(&mut m, &[x, c]);
    let block = m.block();
    m.disable_soft(block, Some(c), &[x]);
    let model = m.finish();
    let bytes = model.to_bytes();
    assert_eq!(Model::from_bytes(&bytes).to_bytes(), bytes);
}

/// `disable soft` of `variables` under `guard`, in a block of its own.
fn disable_if(m: &mut ModelBuilder, guard: Expr, variables: &[Expr]) {
    let block = m.block();
    m.disable_soft(block, Some(guard), variables);
}

/// The class of the ruling on a random condition: `soft x == 1; if (c) disable soft
/// x;` is `soft (c || x == 1)`, and with `c == 0 -> x != 1` that soft constraint is
/// kept by making `c` 1.
#[test]
fn disable_soft_under_a_random_condition() {
    for forbidden in [false, true] {
        let mut m = ModelBuilder::new();
        let c = m.variable(width(1)).expr();
        let x = m.variable(width(2)).expr();
        let one = is(&mut m, x, 1);
        soft(&mut m, one);
        disable_if(&mut m, c, &[x]);
        if forbidden {
            let not = m.not(one);
            let held = m.or(c, not);
            require(&mut m, held);
        }
        let expected: &[(&[u64], f64)] = if forbidden {
            &[
                (&[1, 0], 0.25),
                (&[1, 1], 0.25),
                (&[1, 2], 0.25),
                (&[1, 3], 0.25),
            ]
        } else {
            &[
                (&[0, 1], 0.2),
                (&[1, 0], 0.2),
                (&[1, 1], 0.2),
                (&[1, 2], 0.2),
                (&[1, 3], 0.2),
            ]
        };
        let expected: Vec<_> = expected.iter().map(|&(v, p)| (v.to_vec(), p)).collect();
        assert_distribution("guarded", m.finish(), &[Value::Random; 2], &expected, 3000);
    }
}

/// On state values a condition is true, false, or an error of the call.
#[test]
fn disable_soft_under_a_state_condition() {
    let mut m = ModelBuilder::new();
    let c = m.variable(width(1)).expr();
    let x = m.variable(width(8)).expr();
    let one = is(&mut m, x, 1);
    soft(&mut m, one);
    disable_if(&mut m, c, &[x]);
    let mut solver = One::new(m.finish());
    let mut solve = |c: Value| {
        let values = [c, Value::Random];
        let request = Request {
            values: &values,
            enabled: &[true, true],
        };
        let mut random = SplitMix64(1);
        let mut all_one = true;
        for _ in 0..50 {
            all_one &= solver.solve(request, &mut random)?.expect("a solution")[1] == 1;
        }
        Ok::<bool, SolveError>(all_one)
    };
    assert_eq!(solve(Value::Known(0)), Ok(true));
    assert_eq!(solve(Value::Known(1)), Ok(false));
    assert!(matches!(
        solve(Value::Error),
        Err(SolveError::InvalidConstraint { .. })
    ));
}

/// The variable may be one that the call has as known: what reads it is left out all
/// the same.
#[test]
fn disable_soft_of_a_known_variable() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(2)).expr());
    let same = m.equal(y, x);
    soft(&mut m, same);
    disable(&mut m, &[x]);
    let model = m.finish();
    let expected: Vec<_> = (0..4).map(|y| (vec![2, y], 0.25)).collect();
    let values = [Value::Known(2), Value::Random];
    assert_distribution("known", model, &values, &expected, 2000);
}

/// `if (a / b == 1) disable soft x;`: no value of `b` for which the condition cannot
/// be evaluated.
#[test]
fn a_condition_that_cannot_be_evaluated_is_not_chosen() {
    let mut m = ModelBuilder::new();
    let [x, a, b] = [(); 3].map(|()| m.variable(width(2)).expr());
    let one = is(&mut m, x, 1);
    soft(&mut m, one);
    let quotient = m.divide_unsigned(a, b);
    let condition = is(&mut m, quotient, 1);
    disable_if(&mut m, condition, &[x]);
    let model = m.finish();
    let values = [Value::Random; 3];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let expected = weighted(&model, request);
    // 4 pairs with `a / b == 1` and any `x`, and 8 others with `x == 1`.
    assert_eq!(expected.len(), 24);
    assert_distribution("undefined", model, &values, &expected, 4000);
}

/// A soft distribution under a `disable soft` with a random condition weighs only
/// where the condition is 0.
#[test]
fn a_distribution_under_a_random_condition_of_disable_soft() {
    let mut m = ModelBuilder::new();
    let c = m.variable(width(1)).expr();
    let x = m.variable(width(2)).expr();
    dist(&mut m, x, &[(1, 1), (2, 3)], true);
    disable_if(&mut m, c, &[x]);
    let model = m.finish();
    let values = [Value::Random; 2];
    // `c == 0` in 2 of the 6 solutions, weighed 1 to 3, and `c == 1` with any `x`.
    let expected = [
        (vec![0, 1], 1.0 / 3.0 / 4.0),
        (vec![0, 2], 1.0 / 3.0 * 3.0 / 4.0),
        (vec![1, 0], 1.0 / 6.0),
        (vec![1, 1], 1.0 / 6.0),
        (vec![1, 2], 1.0 / 6.0),
        (vec![1, 3], 1.0 / 6.0),
    ];
    assert_distribution("lifted", model, &values, &expected, 6000);
}

/// Distributions that read each other are refused also where one is soft: it is not
/// left out for it. With the soft one dropped for a contradiction there is still no
/// call without the error.
#[test]
fn a_soft_distribution_in_a_cycle_is_refused() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(1)).expr());
    for (expr, other, is_soft) in [(x, y, false), (y, x, true)] {
        let zero = constant(&mut m, expr, 0);
        let weight = m.zero_extend(other, width(32));
        let item = DistItem::Matching {
            matches: m.equal(expr, zero),
            weight,
            bounds: (zero, zero),
            each: false,
        };
        let one = constant(&mut m, expr, 1);
        let rest = DistItem::Matching {
            matches: m.equal(expr, one),
            weight: m.constant(width(32), 1),
            bounds: (one, one),
            each: false,
        };
        let block = m.block();
        if is_soft {
            m.soft_dist(block, None, expr, &[item, rest]);
        } else {
            m.dist(block, None, expr, &[item, rest]);
        }
    }
    let request = Request {
        values: &[Value::Random; 2],
        enabled: &[true; 2],
    };
    let mut solver = One::new(m.finish());
    let solved = solver.solve(request, &mut SplitMix64(1));
    assert!(matches!(solved, Err(SolveError::Unsupported { .. })));
}

/// A product of two unknowns, which is solved from its value, with a distribution on
/// a factor or on the product, soft constraints and a `disable soft`.
fn product_problem(seed: u64) -> (Model, Vec<Value>) {
    let mut random = SplitMix64(seed);
    let mut below = move |n: u64| random.next() % n;
    let mut m = ModelBuilder::new();
    let [a, b] = [(); 2].map(|()| m.variable(width(5)).expr());
    let c = m.variable(width(1)).expr();
    // Without or with room for the whole product.
    let bits = if below(2) == 0 { 5 } else { 10 };
    let [wide_a, wide_b] = [a, b].map(|v| m.zero_extend(v, width(bits)));
    let product = m.multiply(wide_a, wide_b);
    let values = [8, 12, 16, 24];
    let wanted = is(&mut m, product, values[below(4) as usize]);
    let other = is(&mut m, product, values[below(4) as usize]);
    let either = m.or(wanted, other);
    require(&mut m, either);
    match below(3) {
        0 => dist(&mut m, a, &[(2, 1), (4, 3), (3, 2), (8, 1)], below(2) == 0),
        1 => dist(
            &mut m,
            product,
            &[(8, 1), (12, 3), (16, 1), (24, 2)],
            below(2) == 0,
        ),
        _ => {}
    }
    for _ in 0..1 + below(3) {
        let expr = match below(3) {
            0 => m.less(a, b),
            1 => {
                let value = constant(&mut m, a, below(9));
                m.less(a, value)
            }
            _ => is(&mut m, b, below(9)),
        };
        soft(&mut m, expr);
    }
    match below(3) {
        0 => disable(&mut m, &[[a, b][below(2) as usize]]),
        1 => disable_if(&mut m, c, &[b]),
        _ => {}
    }
    (m.finish(), vec![Value::Random; 3])
}

#[test]
fn products_under_distributions_and_soft_constraints() {
    let mut unsolvable = 0;
    for seed in 0..200 {
        let (model, values) = product_problem(seed);
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let expected = weighted(&model, request);
        unsolvable += u32::from(expected.is_empty());
        let draws = (40 * expected.len() as u32).clamp(100, 3000);
        assert_distribution(&format!("product {seed}"), model, &values, &expected, draws);
    }
    assert!(unsolvable < 100, "{unsolvable} without a solution");
}

/// Each call says which soft constraints it left out, as the reference finds them.
#[test]
fn random_problems_leave_out_what_the_reference_does() {
    let mut some = 0;
    for seed in 0..400 {
        let (model, values) = if seed % 2 == 0 {
            random_problem(seed)
        } else {
            product_problem(seed)
        };
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let mut solver = One::new(model.clone());
        let mut random = SplitMix64(seed);
        for _ in 0..4 {
            let solved = solver.solve(request, &mut random).expect("no limit");
            let Some(solution) = solved.map(<[u64]>::to_vec) else {
                assert_eq!(solver.left_out(), [], "problem {seed}");
                break;
            };
            let expected = soft_left_out(&model, request, &solution);
            some += u32::from(!expected.is_empty());
            assert_eq!(solver.left_out(), expected, "problem {seed}: {solution:?}");
        }
    }
    assert!(some > 200, "{some} calls left anything out");
}

/// What a call of several parts left out is numbered by part, and a disabled block has
/// nothing in the list.
#[test]
fn what_is_left_out_is_numbered_by_part() {
    let mut solver = Solver::new();
    let part = |value: u64| {
        let mut m = ModelBuilder::new();
        let [x, s] = [(); 2].map(|()| m.variable(width(8)).expr());
        let one = is(&mut m, x, value);
        soft(&mut m, one);
        // False on the state value.
        let state = is(&mut m, s, 5);
        soft(&mut m, state);
        m.finish()
    };
    let ids = [solver.add(part(1)), solver.add(part(2))];
    let links = [Link {
        variable: 0,
        part: 0,
        other: 0,
    }];
    let values = [Value::Random, Value::Known(0)];
    for (enabled, expected) in [
        ([true, true], vec![(0, 0), (0, 1), (1, 1)]),
        ([true, false], vec![(0, 0), (1, 1)]),
    ] {
        let parts = [
            Part {
                model: ids[0],
                values: &values,
                enabled: &enabled,
                links: &[],
            },
            Part {
                model: ids[1],
                values: &values,
                enabled: &[true, true],
                links: &links,
            },
        ];
        let solved = solver.solve(&parts, &mut SplitMix64(1));
        assert_eq!(solved.expect("no limit").expect("a solution")[0], 2);
        let left_out: Vec<(usize, usize)> = (solver.left_out().iter())
            .map(|&(part, constraint)| (part, constraint.index()))
            .collect();
        assert_eq!(left_out, expected, "{enabled:?}");
    }
}
