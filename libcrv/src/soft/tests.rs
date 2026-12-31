// SPDX-License-Identifier: MIT

//! Soft constraints (18.5.13) through [`Solver`](crate::Solver): what is kept and
//! why, and random problems against the enumeration of [`preferences`].

use std::collections::BTreeMap;

use crate::budget::with_limits_divided;
use crate::call::CallPart;
use crate::model::{BlockId, DistItem, Expr, Model, ModelBuilder, Variable};
use crate::reference::{SplitMix64, preferences, weighted};
use crate::request::{Cause, Link, Part, Request, Value};
use crate::soft::SoftOutcome;
use crate::solver::{SolveError, Solver};
use crate::width::Width;

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

/// A model of `N` variables of `bits` bits that `build` constrains in one block.
fn model<const N: usize>(
    bits: u32,
    build: impl FnOnce(&mut ModelBuilder, [Expr; N], BlockId),
) -> Model {
    let mut m = ModelBuilder::new();
    let variables = [(); N].map(|()| m.variable(width(bits)).expr());
    let block = m.block();
    build(&mut m, variables, block);
    m.finish()
}

/// The variable that `expr` is.
fn variable(m: &ModelBuilder, expr: Expr) -> Variable {
    let found = (0..).map_while(|number| m.variable_at(number));
    let mut found = found.filter(|variable| variable.expr() == expr);
    found.next().expect("a variable")
}

/// `expr == value`.
fn is(m: &mut ModelBuilder, expr: Expr, value: u64) -> Expr {
    let value = m.constant(m.width(expr), value);
    m.equal(expr, value)
}

/// What a call gives: the values and, for each soft constraint from the strongest
/// down, its number and what became of it.
type Call = (Vec<u64>, Vec<(usize, SoftOutcome)>);

fn solve(model: &Model, values: &[Value], seed: u64) -> Result<Option<Call>, SolveError> {
    let mut solver = Solver::new();
    let id = solver.add(model.clone());
    let enabled = vec![true; model.blocks()];
    let part = Part {
        model: id,
        values,
        enabled: &enabled,
        links: &[],
        priority: &[],
        member: None,
        borrowed: &[],
    };
    let mut source = SplitMix64(seed);
    let mut random = move || source.next();
    let solved = solver.solve(&[part], &mut random)?;
    Ok(solved.map(|solution| {
        let soft = solution.soft.iter();
        let soft = soft.map(|each| (each.constraint.constraint.index(), each.outcome));
        (solution.values.to_vec(), soft.collect())
    }))
}

fn call(model: &Model, values: &[Value]) -> Call {
    let solved = solve(model, values, 1).expect("no error");
    solved.expect("a solution")
}

use SoftOutcome::{Conflict, Disabled, Kept, Missing, Undecided};

/// The stronger of two that contradict each other holds, whichever was made first.
#[test]
fn the_stronger_of_two_holds() {
    for (first, second, holds) in [(1, 2, 2), (2, 1, 1)] {
        let model = model(4, |m, [x], block| {
            let one = is(m, x, 1);
            m.soft(block, &[], one, &[first]);
            let two = is(m, x, 2);
            m.soft(block, &[], two, &[second]);
        });
        let (values, soft) = call(&model, &[Value::Random]);
        assert_eq!(values, [holds]);
        let strong = usize::from(second > first);
        assert_eq!(soft, [(strong, Kept), (1 - strong, Conflict)]);
    }
}

/// A shorter priority is weaker than the same one with more elements, and the first
/// element that differs decides.
#[test]
fn priorities_are_compared_element_by_element() {
    let priorities: [(&[u32], &[u32]); 3] = [(&[1, 7], &[2]), (&[1], &[1, 0]), (&[0, 9, 9], &[1])];
    for (weak, strong) in priorities {
        let model = model(4, |m, [x], block| {
            let one = is(m, x, 1);
            m.soft(block, &[], one, strong);
            let two = is(m, x, 2);
            m.soft(block, &[], two, weak);
        });
        assert_eq!(call(&model, &[Value::Random]).0, [1]);
    }
}

/// Keeping goes from the strongest down, not by how many hold: the strongest alone
/// against two that agree.
#[test]
fn two_weaker_ones_do_not_outvote_a_stronger_one() {
    let model = model(4, |m, [x], block| {
        for (value, priority) in [(3, 2), (1, 0), (1, 1)] {
            let holds = is(m, x, value);
            m.soft(block, &[], holds, &[priority]);
        }
    });
    let (values, soft) = call(&model, &[Value::Random]);
    assert_eq!(values, [3]);
    assert_eq!(soft, [(0, Kept), (2, Conflict), (1, Conflict)]);
}

/// A soft constraint that only makes solutions rare is kept, and so is every weaker
/// one that holds with it.
#[test]
fn what_is_rare_is_kept() {
    let model = model(32, |m, [x, y], block| {
        let sum = m.add(x, y);
        let hundred = is(m, sum, 100);
        m.constraint(block, hundred);
        let seven = is(m, x, 7);
        m.soft(block, &[], seven, &[1]);
        let eight = is(m, y, 8);
        m.soft(block, &[], eight, &[0]);
    });
    let (values, soft) = call(&model, &[Value::Random; 2]);
    assert_eq!(values, [7, 93]);
    assert_eq!(soft, [(1, Kept), (2, Conflict)]);
}

/// `disable soft` discards the weaker soft constraints that read its operand, not
/// the stronger ones, and under a random condition only where that holds.
#[test]
fn disable_soft_discards_what_is_weaker() {
    let under = |priority: u32| {
        model(4, |m, [x], block| {
            let five = is(m, x, 5);
            m.soft(block, &[], five, &[1]);
            let x = variable(m, x);
            m.disable_soft(block, &[], &[x], &[priority]);
        })
    };
    let (_, soft) = call(&under(2), &[Value::Random]);
    assert_eq!(soft, [(0, Disabled)]);
    let (values, soft) = call(&under(0), &[Value::Random]);
    assert_eq!((values, soft), (vec![5], vec![(0, Kept)]));
}

/// The ruling's example: `soft x == 5; if (g) disable soft x;` has 17 solutions, all
/// equally likely.
#[test]
fn disable_soft_under_a_random_condition() {
    let model = model(4, |m, [g, x], block| {
        let five = is(m, x, 5);
        m.soft(block, &[], five, &[0]);
        let on = m.truncate(g, width(1));
        let x = variable(m, x);
        m.disable_soft(block, &[on], &[x], &[1]);
        let narrow = is(m, g, 0);
        let one = is(m, g, 1);
        let either = m.logical_or(narrow, one);
        m.constraint(block, either);
    });
    let mut counts = BTreeMap::new();
    for seed in 0..3400 {
        let (values, _) = solve(&model, &[Value::Random; 2], seed).unwrap().unwrap();
        *counts.entry(values).or_insert(0u32) += 1;
    }
    assert_eq!(counts.len(), 17);
    assert!(
        counts.values().all(|&count| (140..260).contains(&count)),
        "{counts:?}"
    );
}

/// A soft constraint that reads a part of a variable reads the variable.
#[test]
fn disable_soft_of_a_variable_reaches_a_read_of_a_part() {
    let model = model(8, |m, [x, y], block| {
        let low = m.truncate(x, width(4));
        let shift = m.constant(width(8), 4);
        let shifted = m.shift_right(x, shift);
        let high = m.truncate(shifted, width(4));
        let low_is = is(m, low, 3);
        m.soft(block, &[], low_is, &[0]);
        let high_is = is(m, high, 9);
        m.soft(block, &[], high_is, &[1]);
        let one = is(m, y, 1);
        m.soft(block, &[], one, &[2]);
        let x = variable(m, x);
        m.disable_soft(block, &[], &[x], &[3]);
    });
    let (values, soft) = call(&model, &[Value::Random; 2]);
    assert_eq!(values[1], 1);
    assert_eq!(soft, [(2, Kept), (1, Disabled), (0, Disabled)]);
}

/// A missing value discards a soft constraint; any other error in it fails the call,
/// as does every error in its guard.
#[test]
fn a_missing_value_discards_a_soft_constraint() {
    let model = model(4, |m, [x, state, guard], block| {
        let same = m.equal(x, state);
        let on = m.truncate(guard, width(1));
        m.soft(block, &[on], same, &[0]);
    });
    let missing = Value::Error(Cause::Missing);
    let invalid = Value::Error(Cause::Invalid);
    let on = Value::Known(1);
    assert_eq!(
        call(&model, &[Value::Random, missing, on]).1,
        [(0, Missing)]
    );
    for values in [[Value::Random, invalid, on], [Value::Random, on, missing]] {
        let error = solve(&model, &values, 1).expect_err("an error");
        let SolveError::InvalidConstraint { constraint, .. } = error else {
            panic!("{error}");
        };
        assert_eq!(constraint.index(), 0);
    }
    // So is a division by zero, also of what does not exist.
    let divided = self::model(4, |m, [x, a, b], block| {
        let quotient = m.divide_unsigned(a, b);
        let same = m.equal(x, quotient);
        m.soft(block, &[], same, &[0]);
    });
    let zero = Value::Known(0);
    let error = solve(&divided, &[Value::Random, missing, zero], 1);
    assert!(error.is_err(), "{error:?}");
    // An x or z bit beside it is still an error.
    let summed = self::model(4, |m, [x, a, b], block| {
        let sum = m.add(a, b);
        let same = m.equal(x, sum);
        m.soft(block, &[], same, &[0]);
    });
    for [a, b] in [[missing, invalid], [invalid, missing]] {
        let error = solve(&summed, &[Value::Random, a, b], 1);
        assert!(error.is_err(), "{error:?}");
    }
    // With a false guard there is no constraint.
    let off = [Value::Random, invalid, Value::Known(0)];
    assert_eq!(call(&model, &off).1, []);
}

/// `soft x == 10 / n`: by a zero `n` of the state it is an error, unless a `disable
/// soft` removes the constraint in every solution. A random divisor only has no
/// solution where it is zero.
#[test]
fn a_division_by_zero_in_a_soft_constraint() {
    let model = model(4, |m, [x, n, g, zero], block| {
        let ten = m.constant(width(4), 10);
        let quotient = m.divide_unsigned(ten, n);
        let same = m.equal(x, quotient);
        m.soft(block, &[], same, &[0]);
        let on = m.truncate(g, width(1));
        let x = variable(m, x);
        m.disable_soft(block, &[on], &[x], &[1]);
        let set = is(m, zero, 1);
        let clear = is(m, n, 0);
        let under = m.implies(set, clear);
        m.constraint(block, under);
    });
    let [random, nothing, one] = [Value::Random, Value::Known(0), Value::Known(1)];
    // The divisor, the condition of the `disable soft` and whether `n == 0` holds.
    assert!(solve(&model, &[random, nothing, nothing, nothing], 1).is_err());
    assert!(solve(&model, &[random, nothing, random, nothing], 1).is_err());
    assert_eq!(
        call(&model, &[random, nothing, one, nothing]).1,
        [(0, Disabled)]
    );
    assert_eq!(
        call(&model, &[random, random, nothing, one]).1,
        [(0, Conflict)]
    );
}

/// A soft `dist` is discarded for the values that it allows, never for its weights:
/// beside `x == 5` it weighs what is left.
#[test]
fn a_soft_dist_is_kept_while_an_item_can_match() {
    let model = model(4, |m, [x], block| {
        let items: Vec<DistItem> = [(0, 3), (5, 1)]
            .map(|(value, weight)| {
                let value = m.constant(width(4), value);
                let weight = m.constant(width(4), weight);
                m.value_item(x, value, weight)
            })
            .into();
        m.soft_dist(block, &[], x, &items, &[0]);
        let five = is(m, x, 5);
        m.soft(block, &[], five, &[1]);
    });
    let (values, soft) = call(&model, &[Value::Random]);
    assert_eq!((values, soft), (vec![5], vec![(1, Kept), (0, Kept)]));
}

/// A constraint that nothing satisfies, where narrowing does not show it, is
/// discarded as contradicted, and the call is not approximate.
#[test]
fn a_contradiction_that_narrowing_misses_is_found() {
    let model = model(8, |m, [x], block| {
        let square = m.multiply(x, x);
        let three = is(m, square, 3);
        m.soft(block, &[], three, &[0]);
    });
    assert_eq!(call(&model, &[Value::Random]).1, [(0, Conflict)]);
}

/// The bytes of a model keep its soft constraints.
#[test]
fn bytes_keep_soft_constraints() {
    let model = model(8, |m, [x, g], block| {
        let on = m.truncate(g, width(1));
        let one = is(m, x, 1);
        m.soft(block, &[on], one, &[3, 1, 4]);
        let two = m.constant(width(8), 2);
        let weight = m.constant(width(8), 1);
        let items = [m.value_item(x, two, weight)];
        m.soft_dist(block, &[on], x, &items, &[1]);
        let operands = [variable(m, x), variable(m, g)];
        m.disable_soft(block, &[], &operands, &[9]);
    });
    let bytes = model.to_bytes();
    assert_eq!(Model::from_bytes(&bytes).to_bytes(), bytes);
}

/// An error in the condition in front of a `soft` constraint is one of the call also
/// where `disable soft` discards the constraint: only what follows `soft` goes.
#[test]
fn a_disable_soft_does_not_hide_an_error_in_the_guard() {
    let under = |model: &mut ModelBuilder, [x, n]: [Expr; 2], block| {
        let ten = model.constant(width(4), 10);
        let quotient = model.divide_unsigned(ten, n);
        let zero = model.constant(width(4), 0);
        let guard = model.not_equal(quotient, zero);
        let one = is(model, x, 1);
        model.soft(block, &[guard], one, &[0]);
        let x = variable(model, x);
        model.disable_soft(block, &[], &[x], &[1]);
    };
    let model = model(4, under);
    let state = |n| solve(&model, &[Value::Random, Value::Known(n)], 1);
    assert!(state(0).is_err());
    assert_eq!(state(5).unwrap().unwrap().1, [(0, Disabled)]);
    // A random divisor only has no solution where it is 0.
    for seed in 0..200 {
        let (values, soft) = solve(&model, &[Value::Random; 2], seed).unwrap().unwrap();
        assert_ne!(values[1], 0);
        assert_eq!(soft, [(0, Disabled)]);
    }
}

/// So also where the constraint is discarded for a contradiction.
#[test]
fn a_random_guard_stays_defined_where_its_constraint_is_discarded() {
    let model = model(4, |m, [x, r], block| {
        let ten = m.constant(width(4), 10);
        let quotient = m.divide_unsigned(ten, r);
        let zero = m.constant(width(4), 0);
        let guard = m.not_equal(quotient, zero);
        let small = m.less_equal(r, ten);
        m.constraint(block, small);
        let two = is(m, x, 2);
        m.constraint(block, two);
        let one = is(m, x, 1);
        m.soft(block, &[guard], one, &[0]);
    });
    for seed in 0..200 {
        let (values, _) = solve(&model, &[Value::Random; 2], seed).unwrap().unwrap();
        assert_ne!(values[1], 0);
    }
}

/// Priorities and `disable soft` on small cases, each with every value that a call
/// can give, all as likely.
#[test]
fn soft_cases_of_18_5_13() {
    type Build = fn(&mut ModelBuilder, [Expr; 2], BlockId);
    fn five_or_eight(
        m: &mut ModelBuilder,
        x: Expr,
        block: BlockId,
        weights: [u64; 2],
        priority: u32,
    ) {
        let items: Vec<DistItem> = [5, 8]
            .into_iter()
            .zip(weights)
            .map(|(value, weight)| {
                let [value, weight] = [value, weight].map(|v| m.constant(width(4), v));
                m.value_item(x, value, weight)
            })
            .collect();
        m.soft_dist(block, &[], x, &items, &[priority]);
    }
    let cases: [(Build, &[[u64; 2]]); 5] = [
        // Not the most constraints, the strongest ones.
        (
            |m, [x, y], block| {
                let one = is(m, x, 1);
                m.soft(block, &[], one, &[0]);
                let other = is(m, y, 1);
                m.soft(block, &[], other, &[1]);
                let sum = m.add(x, y);
                let five = is(m, sum, 5);
                m.soft(block, &[], five, &[2]);
            },
            &[[4, 1]],
        ),
        // A constraint after one that does not hold is still tried.
        (
            |m, [x, y], block| {
                let same = m.equal(x, y);
                m.soft(block, &[], same, &[0]);
                for (value, priority) in [(3, 1), (4, 2)] {
                    let holds = is(m, x, value);
                    m.soft(block, &[], holds, &[priority]);
                }
            },
            &[[4, 4]],
        ),
        // The weights of a `soft dist` do not outvote a weaker constraint.
        (
            |m, [x, y], block| {
                let five = is(m, x, 5);
                m.soft(block, &[], five, &[0]);
                five_or_eight(m, x, block, [1, 9], 1);
                let zero = is(m, y, 0);
                m.constraint(block, zero);
            },
            &[[5, 0]],
        ),
        // `disable soft` discards only what is weaker than it.
        (
            |m, [x, y], block| {
                let five = is(m, x, 5);
                m.soft(block, &[], five, &[0]);
                let operand = variable(m, x);
                m.disable_soft(block, &[], &[operand], &[1]);
                five_or_eight(m, x, block, [1, 1], 2);
                let zero = is(m, y, 0);
                m.constraint(block, zero);
            },
            &[[5, 0], [8, 0]],
        ),
        // A `soft dist` that nothing can match weighs nothing.
        (
            |m, [x, y], block| {
                five_or_eight(m, x, block, [1, 3], 0);
                let small = m.inside(x, std::slice::from_ref(&(1..=2)));
                m.constraint(block, small);
                let zero = is(m, y, 0);
                m.constraint(block, zero);
            },
            &[[1, 0], [2, 0]],
        ),
    ];
    for (number, (build, expected)) in cases.into_iter().enumerate() {
        let model = model(4, build);
        let mut counts = BTreeMap::new();
        for seed in 0..400 {
            let (values, _) = solve(&model, &[Value::Random; 2], seed).unwrap().unwrap();
            *counts.entry(values).or_insert(0u32) += 1;
        }
        let found: Vec<&Vec<u64>> = counts.keys().collect();
        assert!(
            found
                .iter()
                .copied()
                .eq(expected.iter().map(|v| v.as_slice())),
            "case {number}: {found:?}"
        );
        let share = 400 / expected.len() as u32;
        let near = |count: &u32| count.abs_diff(share) < 60;
        assert!(counts.values().all(near), "case {number}: {counts:?}");
    }
}

/// `disable soft` of the variable after `soft` reaches a constraint, of one in front
/// of it does not: `p -> soft q`.
#[test]
fn disable_soft_does_not_look_at_the_guard() {
    for (disabled, expected) in [(0, 3), (1, 4)] {
        let model = model(1, |m, [p, q], block| {
            m.soft(block, &[p], q, &[0]);
            let operand = variable(m, [p, q][disabled]);
            m.disable_soft(block, &[], &[operand], &[1]);
        });
        let found: std::collections::BTreeSet<_> = (0..200)
            .map(|seed| solve(&model, &[Value::Random; 2], seed).unwrap().unwrap().0)
            .collect();
        assert_eq!(found.len(), expected, "{found:?}");
    }
}

/// The limits on capped searches and tries are each component's own. Each group here
/// needs the capped search, and they are too many to share the limits, so that none
/// loses a constraint only if each has its own. Their work together stays under the
/// limit of the call.
#[test]
fn many_components_keep_their_soft_constraints() {
    let groups = 128;
    let mut m = ModelBuilder::new();
    let block = m.block();
    for group in 0..groups {
        let [x, y, z] = [(); 3].map(|()| m.variable(width(16)).expr());
        let product = m.multiply(x, y);
        let sum = m.add(product, z);
        let wanted = is(&mut m, sum, u64::from(1003 * (group + 1) % 65536));
        m.soft(block, &[], wanted, &[1, group]);
        let small = m.constant(width(16), 16);
        let below = m.less(z, small);
        m.soft(block, &[], below, &[2, group]);
    }
    let model = m.finish();
    let (_, soft) = call(&model, &vec![Value::Random; 3 * groups as usize]);
    let lost = soft.iter().filter(|&&(_, outcome)| outcome != Kept).count();
    assert_eq!(lost, 0);
}

/// A problem over narrow variables with soft constraints of random strength,
/// distributions, `disable soft`s, state values and missing ones.
fn random_problem(seed: u64) -> (Model, Vec<Value>, String) {
    let mut random = SplitMix64(seed * 31 + 7);
    let mut below = move |n: u64| random.below(n);
    let word = width(2);
    let mut m = ModelBuilder::new();
    let count = 3 + below(2) as usize;
    let variables: Vec<Expr> = (0..count).map(|_| m.variable(word).expr()).collect();
    let mut values = vec![Value::Random; count];
    match below(6) {
        0 => values[count - 1] = Value::Known(below(4)),
        1 => values[count - 1] = Value::Error(Cause::Missing),
        _ => {}
    }
    let mut text = format!("seed {seed} {values:?}");
    let block = m.block();
    // A variable without a value only occurs in soft constraints, as the call would
    // fail for it elsewhere.
    let hard: Vec<Expr> = match values[count - 1] {
        Value::Error(_) => variables[..count - 1].to_vec(),
        _ => variables.clone(),
    };
    let comparison = |m: &mut ModelBuilder,
                      below: &mut dyn FnMut(u64) -> u64,
                      from: &[Expr],
                      text: &mut String| {
        let v = from[below(from.len() as u64) as usize];
        let w = from[below(from.len() as u64) as usize];
        let c = m.constant(word, below(4));
        let kind = below(5);
        *text += &format!(" kind {kind} {v:?} {w:?} {c:?}");
        match kind {
            0 => m.equal(v, c),
            1 => m.not_equal(v, c),
            2 => m.less(v, w),
            3 => m.equal(v, w),
            _ => {
                let sum = m.add(v, w);
                m.equal(sum, c)
            }
        }
    };
    let guard = |m: &mut ModelBuilder, below: &mut dyn FnMut(u64) -> u64, text: &mut String| {
        (below(4) == 0).then(|| {
            let v = hard[below(hard.len() as u64) as usize];
            *text += &format!(" if {v:?}");
            m.truncate(v, width(1))
        })
    };
    for _ in 0..below(2) {
        text += "; hard";
        let holds = comparison(&mut m, &mut below, &hard, &mut text);
        m.constraint(block, holds);
    }
    // Distinct priorities in a random order.
    let mut priorities: Vec<u32> = (0..8).collect();
    for at in (1..priorities.len()).rev() {
        priorities.swap(at, below(at as u64 + 1) as usize);
    }
    for _ in 0..1 + below(4) {
        let priority = [priorities.pop().expect("enough")];
        text += &format!("; soft {priority:?}");
        let under = guard(&mut m, &mut below, &mut text);
        if below(4) == 0 {
            let v = variables[below(count as u64) as usize];
            let items: Vec<DistItem> = (0..1 + below(2))
                .map(|_| {
                    let value = m.constant(word, below(4));
                    let weight = below(3);
                    text += &format!(" item {value:?} {weight}");
                    let weight = m.constant(word, weight);
                    m.value_item(v, value, weight)
                })
                .collect();
            text += &format!(" on {v:?}");
            m.soft_dist(block, under.as_slice(), v, &items, &priority);
        } else {
            let holds = comparison(&mut m, &mut below, &variables, &mut text);
            m.soft(block, under.as_slice(), holds, &priority);
        }
    }
    for _ in 0..below(3).saturating_sub(1) {
        let priority = [priorities.pop().expect("enough")];
        let v = hard[below(hard.len() as u64) as usize];
        text += &format!("; disable {v:?} {priority:?}");
        let under = guard(&mut m, &mut below, &mut text);
        let v = variable(&m, v);
        m.disable_soft(block, under.as_slice(), &[v], &priority);
    }
    (m.finish(), values, text)
}

#[test]
fn random_problems_keep_what_the_reference_keeps() {
    let (mut kept, mut dropped) = (0, 0);
    for seed in 0..600 {
        let (model, values, text) = random_problem(seed);
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let reference = preferences(&model, request);
        let Ok(reference) = reference else {
            assert!(solve(&model, &values, seed).is_err(), "{text}");
            continue;
        };
        let expected: BTreeMap<_, _> = weighted(&model, request).into_iter().collect();
        let outcomes: Vec<_> = (reference.outcomes.iter())
            .map(|&(id, outcome)| (id.index(), outcome))
            .collect();
        kept += outcomes
            .iter()
            .filter(|(_, outcome)| *outcome == Kept)
            .count();
        dropped += outcomes
            .iter()
            .filter(|(_, outcome)| *outcome != Kept)
            .count();
        // 30 draws for each solution tell the frequencies apart; the bounds keep the
        // smallest problems meaningful and the largest quick.
        let draws = (30 * expected.len() as u64).clamp(100, 1500);
        let mut counts = BTreeMap::new();
        for draw in 0..draws {
            let solved = solve(&model, &values, seed * 10_000 + draw).expect("no error");
            let Some((drawn, soft)) = solved else {
                assert!(expected.is_empty(), "{text}: no solution");
                break;
            };
            assert_eq!(soft, outcomes, "{text}");
            assert!(
                expected.contains_key(&drawn),
                "{text}: {drawn:?} of {expected:?}"
            );
            *counts.entry(drawn).or_insert(0u64) += 1;
        }
        if expected.is_empty() {
            continue;
        }
        let statistic: f64 = expected
            .iter()
            .map(|(values, probability)| {
                let mean = draws as f64 * probability;
                let count = counts.get(values).copied().unwrap_or(0);
                (count as f64 - mean).powi(2) / mean
            })
            .sum();
        let freedom = (expected.len() - 1).max(1) as f64;
        let spread = 2.0 / (9.0 * freedom);
        // The Wilson-Hilferty approximation of the chi-square quantile 1 - 1e-6,
        // 4.753 being that of the standard normal distribution.
        let limit = freedom * (1.0 - spread + 4.753 * spread.sqrt()).powi(3);
        assert!(statistic < limit, "{text}: {counts:?} {expected:?}");
    }
    assert!(
        kept > 300 && dropped > 300,
        "{kept} kept, {dropped} dropped"
    );
}

/// The place of a part comes before the priority of a constraint within it, and a
/// `disable soft` of one part discards the weaker soft constraints of another that
/// read the variable through a link (18.5.13.1, 18.5.13.2).
#[test]
fn soft_constraints_of_several_parts() {
    // `first`: `soft x == 1` at its priority 1, and `soft y == 1` at 0. `second`:
    // its own `z`, linked to `x`, with `soft z == 2` at 0; its `w`, linked to `y`,
    // under `disable soft w` at 1.
    let first = model(4, |m, [x, y], block| {
        let one = is(m, x, 1);
        m.soft(block, &[], one, &[1]);
        let one = is(m, y, 1);
        m.soft(block, &[], one, &[0]);
    });
    let second = model(4, |m, [z, w], block| {
        let two = is(m, z, 2);
        m.soft(block, &[], two, &[0]);
        let w = variable(m, w);
        m.disable_soft(block, &[], &[w], &[1]);
    });
    let mut solver = Solver::new();
    let [first, second] = [first, second].map(|model| solver.add(model));
    let values = [Value::Random; 2];
    let links = [0, 1].map(|variable| Link {
        variable,
        part: 0,
        other: variable,
    });
    for seed in 0..50 {
        let part = |model, links, priority| Part {
            model,
            values: &values,
            enabled: &[true],
            links,
            priority,
            member: None,
            borrowed: &[],
        };
        // The second part comes later, so it is the stronger one.
        let parts = [part(first, &[], &[0]), part(second, &links, &[1])];
        let mut source = SplitMix64(seed);
        let mut random = move || source.next();
        let solved = solver.solve(&parts, &mut random).expect("no error");
        let solved = solved.expect("a solution");
        assert_eq!(solved.values[0], 2);
        let soft: Vec<_> = solved
            .soft
            .iter()
            .map(|each| {
                let constraint = each.constraint;
                (constraint.part, constraint.constraint.index(), each.outcome)
            })
            .collect();
        let expected = [(1, 0, Kept), (0, 0, Conflict), (0, 1, Disabled)];
        assert_eq!(soft, expected);
    }
}

/// `if (bad) disable soft x;` with an error in `bad` is reported there, not at the
/// soft constraint that it would discard.
#[test]
fn an_operand_of_a_disable_soft_without_a_value_is_an_error() {
    // `soft x == 5; if (g) disable soft y;`
    let model = model(4, |m, [x, y, g], block| {
        let five = is(m, x, 5);
        m.soft(block, &[], five, &[0]);
        let on = m.truncate(g, width(1));
        let y = variable(m, y);
        m.disable_soft(block, &[on], &[y], &[1]);
    });
    let zero = Value::Known(0);
    for missing in [Cause::Missing, Cause::Invalid] {
        // Also under a condition on random variables.
        for g in [Value::Known(1), Value::Random] {
            let failed = solve(&model, &[Value::Random, Value::Error(missing), g], 1);
            assert!(failed.is_err(), "{failed:?}");
        }
        // A false condition on state removes the statement.
        let removed = [Value::Random, Value::Error(missing), zero];
        assert_eq!(call(&model, &removed).1, [(0, Kept)]);
    }
    // Also one inside a condition on random variables: `if (g) if (s) disable soft y;`.
    let nested = self::model(4, |m, [x, y, g, s], block| {
        let five = is(m, x, 5);
        m.soft(block, &[], five, &[0]);
        let outer = m.truncate(g, width(1));
        let inner = m.truncate(s, width(1));
        let y = variable(m, y);
        m.disable_soft(block, &[outer, inner], &[y], &[1]);
    });
    let missing = Value::Error(Cause::Missing);
    let removed = [Value::Random, missing, Value::Random, zero];
    assert_eq!(call(&nested, &removed).1, [(0, Kept)]);
    let applies = [Value::Random, missing, Value::Random, Value::Known(1)];
    assert!(solve(&nested, &applies, 1).is_err());
}

#[test]
fn an_error_in_the_condition_of_a_disable_soft_is_its_own() {
    let model = model(4, |m, [x, n], block| {
        let five = is(m, x, 5);
        m.soft(block, &[], five, &[0]);
        let one = m.constant(width(4), 1);
        let quotient = m.divide_unsigned(one, n);
        let on = m.truncate(quotient, width(1));
        let x = variable(m, x);
        m.disable_soft(block, &[on], &[x], &[1]);
    });
    let failed = solve(&model, &[Value::Random, Value::Known(0)], 1);
    let Err(SolveError::InvalidConstraint { constraint, .. }) = failed else {
        panic!("{failed:?}");
    };
    assert_eq!(constraint.index(), 1);
    assert!(!model.accepts(&[5, 0]));
}

/// A `disable soft` covers a constraint whose own guard is false: there is none, so it
/// has no outcome.
#[test]
fn a_false_guard_is_not_disabled() {
    let model = model(4, |m, [x, g], block| {
        let five = is(m, x, 5);
        let on = m.truncate(g, width(1));
        m.soft(block, &[on], five, &[0]);
        let x = variable(m, x);
        m.disable_soft(block, &[], &[x], &[1]);
    });
    let outcomes = |g| call(&model, &[Value::Random, Value::Known(g)]).1;
    assert_eq!(outcomes(0), []);
    assert_eq!(outcomes(1), [(0, Disabled)]);
}

#[test]
#[should_panic(expected = "two soft constraints have the priority")]
fn equal_priorities_are_refused() {
    let model = model(4, |m, [x], block| {
        for value in [1, 2] {
            let holds = is(m, x, value);
            m.soft(block, &[], holds, &[0]);
        }
    });
    let _ = solve(&model, &[Value::Random], 1);
}

/// Without a random variable, [`Model::accepts`] says whether a call succeeds.
#[test]
fn accepts_agrees_with_a_call_without_random_variables() {
    for (disabled, guarded) in [(false, false), (true, false), (false, true)] {
        let model = model(4, |m, [x, n, g], block| {
            let ten = m.constant(width(4), 10);
            let quotient = m.divide_unsigned(ten, n);
            let holds = m.equal(x, quotient);
            let on = guarded.then(|| m.truncate(g, width(1)));
            m.soft(block, on.as_slice(), holds, &[0]);
            let zero = m.constant(width(4), 0);
            let nonzero = m.not_equal(x, zero);
            m.constraint(block, nonzero);
            if disabled {
                let x = variable(m, x);
                m.disable_soft(block, &[], &[x], &[1]);
            }
        });
        for [x, n, g] in [[5, 2, 1], [0, 2, 1], [5, 0, 1], [5, 0, 0]] {
            let values = [x, n, g].map(Value::Known);
            let succeeds = matches!(solve(&model, &values, 1), Ok(Some(_)));
            assert_eq!(
                model.accepts(&[x, n, g]),
                succeeds,
                "{disabled} {guarded} {x} {n} {g}"
            );
        }
    }
}

/// `soft hash(x) == hash(77)` over 12-bit `x`, a hash that no narrowing inverts, over
/// `soft y == 0` over `soft y * y == 3`: the second makes the call choose which to
/// keep. Returns, for each of `calls` calls with the limits divided by `divisor` and
/// random numbers from `seed`, the values, the outcomes and the constraints that the
/// call names as approximate. With `weighed`, `x dist { default :/ 1 }` follows them,
/// and the distributions that the call names as not weighed are returned too.
fn hashed(
    divisor: u64,
    seed: u64,
    calls: u32,
    weighed: bool,
) -> Vec<(Call, Vec<usize>, Vec<usize>)> {
    let hash = |p: u64| {
        let h = (p * 0x5a5) & 0xfff;
        let h = ((h ^ (h >> 3)) * 0x34d) & 0xfff;
        h ^ (h >> 5)
    };
    let mut m = ModelBuilder::new();
    let x = m.variable(width(12)).expr();
    let y = m.variable(width(8)).expr();
    let block = m.block();
    let mut h = x;
    for (factor, shift) in [(0x5a5, 3), (0x34d, 5)] {
        let factor = m.constant(width(12), factor);
        h = m.multiply(h, factor);
        let shift = m.constant(width(12), shift);
        let high = m.shift_right(h, shift);
        h = m.xor(h, high);
    }
    let wanted = is(&mut m, h, hash(77));
    m.soft(block, &[], wanted, &[3]);
    let zero = is(&mut m, y, 0);
    m.soft(block, &[], zero, &[2]);
    let square = m.multiply(y, y);
    let three = is(&mut m, square, 3);
    m.soft(block, &[], three, &[1]);
    if weighed {
        let one = m.constant(width(8), 1);
        let other = m.default_item(one);
        m.dist(block, &[], x, &[other]);
    }
    let model = m.finish();
    let mut found = Vec::new();
    with_limits_divided(divisor, || {
        let mut solver = Solver::new();
        let id = solver.add(model.clone());
        let part = Part {
            model: id,
            values: &[Value::Random; 2],
            enabled: &[true],
            links: &[],
            priority: &[],
            member: None,
            borrowed: &[],
        };
        let mut source = SplitMix64(seed);
        let mut random = move || source.next();
        for _ in 0..calls {
            let solution = solver.solve(&[part], &mut random).unwrap().unwrap();
            let soft = solution.soft.iter();
            let soft = soft.map(|each| (each.constraint.constraint.index(), each.outcome));
            let named = solution.approximate.into_iter().flatten();
            let named = named.map(|each| each.constraint.index()).collect();
            let weights = solution.weights.iter();
            let weights = weights.map(|each| each.constraint.index()).collect();
            found.push(((solution.values.to_vec(), soft.collect()), named, weights));
        }
    });
    found
}

/// A soft constraint that is discarded because the limits end its tries is reported
/// as undecided, never as contradicted, and the call names it as approximate.
#[test]
fn a_soft_constraint_discarded_at_a_limit_is_marked() {
    let mut undecided = 0;
    for ((values, soft), named, _) in hashed(300, 3, 30, false) {
        let (_, outcome) = soft[0];
        if outcome != Kept {
            assert_eq!(outcome, Undecided, "{values:?}");
            assert!(named.contains(&0), "{values:?} {named:?}");
            undecided += 1;
        }
    }
    assert!(undecided > 0);
}

/// Where the draw fails after the tries have chosen what to keep, the solution of a
/// try is returned: the kept constraints hold in it, and the call names those of the
/// component as approximate. With this divisor and seed the draw fails in each of
/// the calls.
#[test]
fn a_draw_that_fails_after_the_choice_is_marked() {
    for weighed in [false, true] {
        for ((values, soft), named, weights) in hashed(20, 2, 3, weighed) {
            assert_eq!(soft, [(0, Kept), (1, Kept), (2, Conflict)], "{values:?}");
            assert_eq!(values, [77, 0]);
            assert_eq!(named, [0]);
            // The solution of the try has not weighed the distribution.
            assert_eq!(weights, if weighed { vec![3] } else { vec![] });
        }
    }
}

/// What a group that is over the limit of its own work has to lose.
#[derive(Clone, Copy, Debug, PartialEq)]
enum Lost {
    Soft,
    /// As `Soft`, where only the try of that constraint needs a search: with two more
    /// that contradict each other, the draw with all of them fails without one.
    SoftTry,
    Weights,
    Ordering,
}

/// A group that takes much more work than is free and then loses `lost`: a `p` that a
/// hash of it has to come to a value of an excluded one, as a `soft` constraint, or
/// behind a bit `a` whose weights or ordering ask for it.
fn hard_group(m: &mut ModelBuilder, block: BlockId, lost: Lost, priority: u32) {
    let p = m.variable(width(32));
    let mut h = p.expr();
    for factor in [0x2b5a_5a5b, 0x1d34_d34d] {
        let factor = m.constant(width(32), factor);
        h = m.multiply(h, factor);
        let shift = m.constant(width(32), 16);
        let high = m.shift_right(h, shift);
        h = m.xor(h, high);
    }
    // Only a `p` of 2^31 or more hashes to this.
    let folded = 0xffff_ffffu32.wrapping_mul(0x2b5a_5a5b);
    let folded = (folded ^ (folded >> 16)).wrapping_mul(0x1d34_d34d);
    let equal = is(m, h, u64::from(folded ^ (folded >> 16)));
    let limit = m.constant(width(32), 1 << 31);
    let below = m.less(p.expr(), limit);
    if matches!(lost, Lost::Soft | Lost::SoftTry) {
        m.constraint(block, below);
        m.soft(block, &[], equal, &[priority, 2]);
        if lost == Lost::SoftTry {
            for (value, weaker) in [(3, 1), (4, 0)] {
                let other = is(m, p.expr(), value);
                m.soft(block, &[], other, &[priority, weaker]);
            }
        }
        return;
    }
    // Fifteen of the sixteen values that an ordering chooses `a` from cannot be had.
    let a = m.variable(width(if lost == Lost::Ordering { 4 } else { 1 }));
    let zero = is(m, a.expr(), 0);
    let asked = m.not(zero);
    for condition in [equal, below] {
        let implies = m.implies(asked, condition);
        m.constraint(block, implies);
    }
    if lost == Lost::Ordering {
        m.solve_before(block, &[a], &[p]);
        return;
    }
    weights(m, block, a.expr(), [(1, 1000), (0, 1)]);
}

/// `a dist { ... }` with one value for each item.
fn weights(m: &mut ModelBuilder, block: BlockId, a: Expr, items: [(u64, u64); 2]) {
    let items = items.map(|(value, weight)| {
        let value = m.constant(m.width(a), value);
        let weight = m.constant(width(32), weight);
        m.value_item(a, value, weight)
    });
    m.dist(block, &[], a, &items);
}

/// `count` groups that each take much work, as `lost` says.
fn hard_model(count: u32, lost: Lost) -> Model {
    let mut m = ModelBuilder::new();
    let block = m.block();
    for group in 0..count {
        hard_group(&mut m, block, lost, group);
    }
    m.finish()
}

/// `count` groups that give up their weights after little work: four different values
/// of two bits, of which the weights ask for combinations that are rarely there.
fn cheap_model(count: u32) -> Model {
    let mut m = ModelBuilder::new();
    let block = m.block();
    for _ in 0..count {
        let group = [(); 4].map(|()| m.variable(width(2)).expr());
        for (at, &v) in group.iter().enumerate() {
            for &other in &group[..at] {
                let differ = m.not_equal(v, other);
                m.constraint(block, differ);
            }
        }
        for (at, &v) in group.iter().enumerate() {
            let values: &[(u64, u64)] = if at == 3 {
                &[(0, 1_000_000), (1, 1_000_000), (2, 1_000_000), (3, 1)]
            } else {
                &[(0, 1), (1, 1), (2, 1)]
            };
            let items: Vec<DistItem> = (values.iter())
                .map(|&(value, weight)| {
                    let value = m.constant(width(2), value);
                    let weight = m.constant(width(32), weight);
                    m.value_item(v, value, weight)
                })
                .collect();
            m.dist(block, &[], v, &items);
        }
    }
    m.finish()
}

/// What a solve of two parts gives: the values of the second, what became of its soft
/// constraints by priority, strongest first, and whether the call was past its limit.
fn behind(
    first: &Model,
    second: &Model,
    values: &[Value],
    seed: u64,
) -> (Vec<u64>, Vec<(usize, SoftOutcome)>, bool) {
    let mut solver = Solver::new();
    let before = vec![Value::Random; first.variables().len()];
    let enabled = [first, second].map(|model| vec![true; model.blocks()]);
    let [first, second] = [first, second].map(|model| solver.add(model.clone()));
    let parts = [
        (first, &before[..], &enabled[0]),
        (second, values, &enabled[1]),
    ];
    // The second part's soft constraints are the stronger ones.
    let places = [[0], [1]];
    let parts: Vec<Part> = (parts.into_iter().zip(&places))
        .map(|((model, values, enabled), place)| Part {
            model,
            values,
            enabled,
            links: &[],
            priority: place,
            member: None,
            borrowed: &[],
        })
        .collect();
    let mut source = SplitMix64(seed);
    let mut random = move || source.next();
    let solved = solver.solve(&parts, &mut random).expect("no error");
    let solution = solved.expect("a solution");
    let soft = (solution.soft.iter())
        .filter(|each| each.constraint.part == 1)
        .map(|each| (each.constraint.constraint.index(), each.outcome))
        .collect();
    let own = solution.values[before.len()..].to_vec();
    (own, soft, solution.past_limit)
}

/// `soft z == 5; soft z == 6;`
fn overridden() -> Model {
    model(8, |m, [z], block| {
        for (value, priority) in [(5, 0), (6, 1)] {
            let holds = is(m, z, value);
            m.soft(block, &[], holds, &[priority]);
        }
    })
}

/// `x <= y; soft x == 1; soft x == 2; soft y == 9;`
fn overridden_beside_another() -> Model {
    model(8, |m, [x, y], block| {
        let ordered = m.less_equal(x, y);
        m.constraint(block, ordered);
        for (v, value, priority) in [(x, 1, 0), (x, 2, 1), (y, 9, 2)] {
            let holds = is(m, v, value);
            m.soft(block, &[], holds, &[priority]);
        }
    })
}

/// Over the limit, what narrowing and a short draw decide is still decided as
/// 18.5.13.1 says, one constraint after another in the order of their strength.
#[test]
fn past_the_limit_soft_constraints_are_still_decided_one_by_one() {
    let first = hard_model(40, Lost::Soft);
    with_limits_divided(100, || {
        let (values, soft, past) = behind(&first, &overridden(), &[Value::Random], 1);
        assert!(past);
        assert_eq!(values, [6]);
        assert_eq!(soft, [(1, Kept), (0, Conflict)]);
        let two = [Value::Random; 2];
        let (values, soft, _) = behind(&first, &overridden_beside_another(), &two, 1);
        assert_eq!(values[1], 9);
        assert_eq!(values[0], 2);
        // The constraints are the hard one and then the soft ones.
        assert_eq!(soft, [(3, Kept), (2, Kept), (1, Conflict)]);
    });
}

/// The bit `z ^ z >> 3 == 0x5a` over 8 bits, which one of 256 values has.
fn one_in_256(m: &mut ModelBuilder, z: Expr) -> Expr {
    let three = m.constant(width(8), 3);
    let high = m.shift_right(z, three);
    let hash = m.xor(z, high);
    is(m, hash, 0x5a)
}

/// Groups that give up after little work take nothing from the groups after them,
/// however many there are.
#[test]
fn cheap_groups_never_lead_to_the_limit() {
    let first = cheap_model(100);
    let rare = model(8, |m, [z], block| {
        let holds = one_in_256(m, z);
        m.soft(block, &[], holds, &[0]);
    });
    let weighted = model(8, |m, [y], block| {
        let a = m.variable(width(1)).expr();
        let holds = one_in_256(m, y);
        let implies = m.implies(a, holds);
        m.constraint(block, implies);
        weights(m, block, a, [(0, 1), (1, 3)]);
    });
    let mut m = ModelBuilder::new();
    let block = m.block();
    let y = m.variable(width(8));
    let a = m.variable(width(1));
    let holds = one_in_256(&mut m, y.expr());
    let implies = m.implies(a.expr(), holds);
    m.constraint(block, implies);
    m.solve_before(block, &[a], &[y]);
    let ordered = m.finish();
    let (mut weighed, mut chosen) = (0, 0);
    for seed in 0..40 {
        let (values, soft, past) = behind(&first, &overridden(), &[Value::Random], seed);
        assert!(!past);
        assert_eq!((values, soft[0]), (vec![6], (1, Kept)));
        let (_, soft, _) = behind(&first, &rare, &[Value::Random], seed);
        assert_eq!(soft, [(0, Kept)]);
        let two = [Value::Random; 2];
        weighed += behind(&first, &weighted, &two, seed).0[1];
        chosen += behind(&first, &ordered, &two, seed).0[1];
    }
    assert!(weighed > 20, "{weighed} of 40 weighted draws");
    assert!(chosen > 8, "{chosen} of 40 ordered draws");
}

/// Over the limit, hard groups lose their soft constraint or their weights, which the
/// result says, or their ordering, and ordinary ones behind them keep both. A few hard
/// groups are under the limit.
#[test]
fn groups_past_the_limit_of_the_call_get_no_search() {
    let ordinary = model(8, |m, [z], block| {
        let ten = m.constant(width(8), 10);
        let small = m.less(z, ten);
        m.constraint(block, small);
        let five = is(m, z, 5);
        m.soft(block, &[], five, &[0]);
        let d = m.variable(width(1)).expr();
        weights(m, block, d, [(0, 1), (1, 3)]);
    });
    for lost in [Lost::Soft, Lost::SoftTry, Lost::Weights, Lost::Ordering] {
        for (hard, past) in [(2, false), (200, true)] {
            let first = hard_model(hard, lost);
            with_limits_divided(100, || {
                let (values, _, said) = behind(&first, &ordinary, &[Value::Random; 2], 1);
                assert_eq!(said, past, "{lost:?}, {hard} hard");
                assert_eq!(values[0], 5);
            });
        }
    }
}

/// Soft constraints that are refuted only by a search count toward the limit like
/// those that are not decided.
#[test]
fn refutations_that_take_work_count_toward_the_limit() {
    let h = |mut x: u64| {
        for factor in [0x5a5b, 0x334d] {
            x = (x * factor) & 0xffff;
            x ^= x >> 8;
        }
        x
    };
    let image: std::collections::BTreeSet<u64> = (0..1 << 12).map(h).collect();
    let missing = (0..1 << 16).find(|value| !image.contains(value));
    let mut m = ModelBuilder::new();
    let block = m.block();
    for group in 0..200 {
        let x = m.variable(width(16)).expr();
        let limit = m.constant(width(16), 1 << 12);
        let below = m.less(x, limit);
        m.constraint(block, below);
        let mut hash = x;
        for factor in [0x5a5b, 0x334d] {
            let factor = m.constant(width(16), factor);
            hash = m.multiply(hash, factor);
            let eight = m.constant(width(16), 8);
            let high = m.shift_right(hash, eight);
            hash = m.xor(hash, high);
        }
        let equal = is(&mut m, hash, missing.expect("a hash of nothing"));
        m.soft(block, &[], equal, &[group]);
    }
    let first = m.finish();
    with_limits_divided(100, || {
        let (_, _, past) = behind(&first, &overridden(), &[Value::Random], 1);
        assert!(past);
    });
}

/// The stronger constraint of each of many groups that need a search for the weaker
/// one is kept, however far over the limit its group is.
#[test]
fn every_group_keeps_what_needs_no_search() {
    let groups = 128;
    let mut m = ModelBuilder::new();
    let block = m.block();
    for group in 0..groups {
        let [x, y, z] = [(); 3].map(|()| m.variable(width(32)).expr());
        let product = m.multiply(x, y);
        let sum = m.add(product, z);
        let wanted = is(&mut m, sum, u64::from(1003 * (group + 1)));
        m.soft(block, &[], wanted, &[1, group]);
        let small = m.constant(width(32), 16);
        let below = m.less(z, small);
        m.soft(block, &[], below, &[2, group]);
    }
    let model = m.finish();
    with_limits_divided(20, || {
        let (values, _) = call(&model, &vec![Value::Random; 3 * groups as usize]);
        assert!(values.chunks(3).all(|group| group[2] < 16));
    });
}

/// Random problems behind groups that leave the call over its limit: every value is
/// legal, no constraint that is kept is false, which the solver checks, and where
/// none is left undecided the outcomes are those of 18.5.13.
#[test]
fn past_the_limit_random_problems_give_nothing_wrong() {
    let first = hard_model(40, Lost::Soft);
    let (mut same, mut all) = (0, 0);
    for seed in 0..600 {
        let (model, values, text) = random_problem(seed);
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let Ok(reference) = preferences(&model, request) else {
            continue;
        };
        if reference.solutions.is_empty() {
            continue;
        }
        let expected: Vec<(usize, SoftOutcome)> = (reference.outcomes.iter())
            .map(|&(id, outcome)| (id.index(), outcome))
            .collect();
        with_limits_divided(100, || {
            let (drawn, soft, _) = behind(&first, &model, &values, seed);
            all += 1;
            if soft.iter().any(|&(_, outcome)| outcome == Undecided) {
                return;
            }
            same += 1;
            assert_eq!(soft, expected, "{text}");
            // The weights of a kept `dist` may be lost, not the constraints.
            assert!(
                reference.solutions.contains(&drawn),
                "{text}: {drawn:?} of {:?}",
                reference.solutions
            );
        });
    }
    assert!(same * 10 > all * 9, "{same} of {all}");
}

/// The work of all solves of a call counts: each of the two solves is under the limit
/// by itself. The second says that the call lost something in the first.
#[test]
fn the_limit_of_a_call_counts_the_work_of_all_its_solves() {
    let mut m = ModelBuilder::new();
    let blocks = [(); 2].map(|()| m.block());
    for (group, block) in (0..).zip(blocks.repeat(12)) {
        hard_group(&mut m, block, Lost::Soft, group);
    }
    let model = m.finish();
    let values = vec![Value::Random; model.variables().len()];
    let mut solver = Solver::new();
    let id = solver.add(model);
    let mut call = crate::call::Call::new();
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    with_limits_divided(100, || {
        let mut solve = |enabled: [bool; 2]| {
            let part = CallPart {
                part: Part {
                    model: id,
                    values: &values,
                    enabled: &enabled,
                    links: &[],
                    priority: &[],
                    member: None,
                    borrowed: &[],
                },
                key: 0,
                sizes: &[],
            };
            let solved = call.solve(&mut solver, &[part], &mut random);
            let solution = solved.unwrap().unwrap();
            (solution.past_limit, solution.approximate.is_some())
        };
        assert!(!solve([true, false]).0);
        assert!(solve([false, true]).0);
        // Nothing is left to lose, and the call still says what it has lost.
        assert_eq!(solve([false, false]), (true, true));
    });
}

/// A hash of a 12-bit `z`, which no narrowing inverts, equals that of 77: too rare
/// for a few tries.
fn searched(m: &mut ModelBuilder, z: Expr) -> Expr {
    let mut h = z;
    for (factor, shift) in [(0x5a5, 3), (0x34d, 5)] {
        let factor = m.constant(width(12), factor);
        h = m.multiply(h, factor);
        let shift = m.constant(width(12), shift);
        let high = m.shift_right(h, shift);
        h = m.xor(h, high);
    }
    let first = (77 * 0x5a5) & 0xfff;
    let second = ((first ^ (first >> 3)) * 0x34d) & 0xfff;
    is(m, h, second ^ (second >> 5))
}

/// A soft constraint that a size solve has kept can be undecided in a later solve
/// over the limit of the call, which discards it from that solve.
#[test]
fn a_later_solve_over_the_limit_discards_what_a_size_solve_kept() {
    let mut m = ModelBuilder::new();
    let [own, hard] = [(); 2].map(|()| m.block());
    // Drawn before the others, being declared first.
    for group in 0..40 {
        hard_group(&mut m, hard, Lost::Soft, group);
    }
    let z = m.variable(width(12)).expr();
    let holds = searched(&mut m, z);
    m.soft(own, &[], holds, &[40]);
    // The variable after the groups' and `z`.
    let n = 41;
    let size = m.variable(width(8)).expr();
    let four = is(&mut m, size, 4);
    m.constraint(own, four);
    let model = m.finish();
    assert_eq!(model.variables().len(), n + 1);
    let mut values = vec![Value::Random; model.variables().len()];
    let mut solver = Solver::new();
    let id = solver.add(model);
    let mut call = crate::call::Call::new();
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    with_limits_divided(10, || {
        let mut solve = |enabled: [bool; 2], sizes: &[usize]| {
            let part = CallPart {
                part: Part {
                    model: id,
                    values: &values,
                    enabled: &enabled[..],
                    links: &[],
                    priority: &[],
                    member: None,
                    borrowed: &[],
                },
                key: 0,
                sizes,
            };
            let solved = call.solve(&mut solver, &[part], &mut random);
            let solution = solved.unwrap().unwrap();
            values[n] = Value::Known(4);
            let soft = solution.soft.first().map(|soft| soft.outcome);
            (soft, solution.past_limit)
        };
        assert_eq!(solve([true, false], &[n]), (Some(Kept), false));
        // Takes the call over its limit.
        solve([false, true], &[]);
        assert_eq!(solve([true, false], &[]), (Some(Undecided), true));
    });
}

/// A group adds only its work above what is free to that of the call, so that many
/// easy groups do not take it over its limit: these have a little more than is free of
/// the divided limits. The group behind them loses its soft constraint, which the
/// result would give as past the limit if the call were.
#[test]
fn easy_groups_never_lead_to_the_limit() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    for group in 0..4000 {
        let z = m.variable(width(8)).expr();
        let ten = m.constant(width(8), 10);
        let small = m.less(z, ten);
        m.constraint(block, small);
        let five = is(&mut m, z, 5);
        m.soft(block, &[], five, &[group]);
    }
    let first = m.finish();
    let second = hard_model(1, Lost::Soft);
    with_limits_divided(1000, || {
        let values = vec![Value::Random; second.variables().len()];
        let (_, soft, past) = behind(&first, &second, &values, 1);
        assert_eq!((soft, past), (vec![(1, Undecided)], false));
    });
}

/// A condition that is 0 hides what is inside it also inside one that depends on
/// random variables, errors included (18.5.12).
#[test]
fn a_false_condition_inside_a_random_one_hides_a_soft_constraint() {
    let model = model(4, |m, [r, x, k], block| {
        let zero = m.constant(width(4), 0);
        let ten = m.constant(width(4), 10);
        let random = is(m, r, 1);
        let nonzero = m.not_equal(k, zero);
        let quotient = m.divide_unsigned(ten, k);
        let tenth = m.equal(x, quotient);
        m.soft(block, &[random, nonzero], tenth, &[1]);
        let failing = m.equal(quotient, zero);
        m.soft(block, &[random, nonzero, failing], tenth, &[2]);
    });
    let values = [Value::Random, Value::Random, Value::Known(0)];
    let (_, soft) = call(&model, &values);
    assert_eq!(soft, []);
}

/// An error in a condition that is read fails the call, whatever a condition inside
/// it comes to.
#[test]
fn an_error_in_a_condition_around_a_false_one_fails_the_call() {
    let model = model(4, |m, [x, k, never], block| {
        let ten = m.constant(width(4), 10);
        let zero = m.constant(width(4), 0);
        let quotient = m.divide_unsigned(ten, k);
        let failing = m.equal(quotient, zero);
        let off = is(m, never, 1);
        let one = is(m, x, 1);
        m.soft(block, &[failing, off], one, &[1]);
    });
    let values = [Value::Random, Value::Known(0), Value::Known(0)];
    assert!(solve(&model, &values, 1).is_err());
}

/// A soft distribution under two conditions is read back from its bytes, and a
/// `disable soft` covers it.
#[test]
fn a_soft_distribution_under_two_conditions() {
    let build = |disabled: bool| {
        model(4, |m, [r, x, on], block| {
            let random = is(m, r, 1);
            let state = is(m, on, 1);
            let one = m.constant(width(4), 1);
            let weight = m.constant(width(32), 1);
            let item = m.value_item(x, one, weight);
            m.soft_dist(block, &[random, state], x, &[item], &[1]);
            if disabled {
                let guard = is(m, on, 1);
                let x = variable(m, x);
                m.disable_soft(block, &[random, guard], &[x], &[2]);
            }
        })
    };
    for disabled in [false, true] {
        let model = build(disabled);
        let bytes = model.to_bytes();
        assert_eq!(Model::from_bytes(&bytes).to_bytes(), bytes);
        for on in [0, 1] {
            for r in [0, 1] {
                let values = [Value::Known(r), Value::Random, Value::Known(on)];
                let drawn: Vec<u64> = (0..64)
                    .map(|seed| solve(&model, &values, seed).expect("no error"))
                    .map(|solved| solved.expect("a solution").0[1])
                    .collect();
                let required = r == 1 && on == 1 && !disabled;
                assert_eq!(drawn.iter().all(|&x| x == 1), required, "{r} {on}");
            }
        }
    }
}
