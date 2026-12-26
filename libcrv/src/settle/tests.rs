// SPDX-License-Identifier: MIT

//! [`settle`] against the enumeration of [`reference`](crate::reference) on random
//! problems, and against the cases of 18.5.12.

use super::*;
use crate::model::{Model, ModelBuilder};
use crate::reference::{
    Answer, Problem, answer, combinations, evaluate_all, for_seeds, operands, require, state_value,
};
use crate::request::{Request, Value};
use crate::width::Width;
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};

const E: Value = Value::Error;
const R: Value = Value::Random;

/// The known value `value`.
fn k(value: u64) -> Value {
    Value::Known(value)
}

/// Checks `settle` on one call against the reference, and returns the reference's
/// answer. `description` is for failure messages.
fn check(model: &Model, request: Request, description: &str) -> Answer {
    let expected = answer(model, request);
    let settled = settle(model, request);
    let solutions = match &expected {
        Answer::Invalid(id) => {
            assert_eq!(settled, Err(Unsettled::Constraint(*id)), "{description}");
            return expected;
        }
        Answer::Solutions(solutions) => solutions,
    };
    let (values, constraints) = match settled {
        Err(invalid) => panic!("{invalid:?}, but no constraint is invalid\n{description}"),
        Ok(Settled::NoSolution) => {
            assert!(solutions.is_empty(), "there are solutions\n{description}");
            return expected;
        }
        Ok(Settled::Open {
            values,
            constraints,
            ..
        }) => (values, constraints),
    };
    assert_eq!(values.len(), model.nodes().len(), "{description}");
    // Every expression under a constraint in force, a declaration included, has the
    // value of the reference's rules. What only disabled constraints use is free.
    let mut needed = vec![false; values.len()];
    let enabled = model
        .constraints()
        .filter(|&(id, _)| request.enabled[model.block(id).index()]);
    let mut below: Vec<Expr> = enabled.map(|(_, expr)| expr).collect();
    below.extend(&constraints);
    while let Some(expr) = below.pop() {
        if std::mem::replace(&mut needed[expr.index()], true) {
            continue;
        }
        let value = state_value(model, request.values, expr);
        assert_eq!(values[expr.index()], value, "{expr:?}\n{description}");
        below.extend(operands(&model.nodes()[expr.index()].0));
    }
    let mut kept = Vec::new();
    for combination in combinations(model, request.values) {
        let results = evaluate_all(model, &combination);
        for (number, value) in values.iter().enumerate() {
            if let Value::Known(known) = *value
                && needed[number]
            {
                assert_eq!(
                    results[number],
                    Some(known),
                    "expression {number} is not known to be {known} for {combination:?}\n{description}"
                );
            }
        }
        if constraints
            .iter()
            .all(|expr| results[expr.index()] == Some(1))
        {
            kept.push(combination);
        }
    }
    assert_eq!(
        &kept, solutions,
        "solutions of the kept constraints {constraints:?}\n{description}"
    );
    expected
}

#[test]
fn random_problems_agree_with_enumeration() {
    const PROBLEMS: u64 = 1000;
    let tallies = [(); 4].map(|()| AtomicU64::new(0));
    let [invalid, none, some, all] = &tallies;
    for_seeds(0..PROBLEMS, |seed| {
        let problem = Problem::generate(seed);
        let description = &problem.description;
        match check(&problem.model, problem.request(), description) {
            Answer::Invalid(_) => _ = invalid.fetch_add(1, Relaxed),
            Answer::Solutions(solutions) if solutions.is_empty() => _ = none.fetch_add(1, Relaxed),
            Answer::Solutions(solutions) => {
                let count = combinations(&problem.model, &problem.values).count();
                if solutions.len() < count {
                    some.fetch_add(1, Relaxed);
                } else {
                    all.fetch_add(1, Relaxed);
                }
            }
        }
    });
    let [invalid, none, some, all] = tallies.map(AtomicU64::into_inner);
    println!(
        "{PROBLEMS} problems: {invalid} invalid, {none} without solution, \
         {some} with some combinations as solutions, {all} with all"
    );
    // Otherwise the problems would say little about which solutions are kept.
    assert!(3 * some >= PROBLEMS, "only {some} problems restrict partly");
}

/// The value that `settle` gives the only constraint of a model: an invalid one is
/// ERROR and one without a solution is FALSE.
fn settled_value(model: &Model, values: &[Value]) -> Value {
    let request = Request {
        values,
        enabled: &[true],
    };
    check(model, request, &format!("{model:?} with {values:?}"));
    match settle(model, request) {
        Err(_) => E,
        Ok(Settled::NoSolution) => k(0),
        Ok(Settled::Open {
            values,
            constraints,
            ..
        }) => {
            let (_, expr) = model.constraints().next().expect("one constraint");
            let value = values[expr.index()];
            assert_eq!(constraints.is_empty(), value == k(1));
            value
        }
    }
}

/// The conjunction and disjunction tables of Figure 18-3. The rows and columns are
/// the left and right operand, each FALSE, TRUE, ERROR and RANDOM.
#[test]
fn conjunction_and_disjunction_follow_figure_18_3() {
    let operands = [k(0), k(1), E, R];
    let conjunction = [
        [k(0), k(0), k(0), k(0)],
        [k(0), k(1), E, R],
        [k(0), E, E, E],
        [k(0), R, E, R],
    ];
    let disjunction = [
        [k(0), k(1), E, R],
        [k(1), k(1), k(1), k(1)],
        [E, k(1), E, E],
        [R, k(1), E, R],
    ];
    for (is_conjunction, table) in [(true, conjunction), (false, disjunction)] {
        let mut m = ModelBuilder::new();
        let left = m.variable(Width::BOOLEAN).expr();
        let right = m.variable(Width::BOOLEAN).expr();
        let expr = if is_conjunction {
            m.logical_and(left, right)
        } else {
            m.logical_or(left, right)
        };
        require(&mut m, expr);
        let model = m.finish().unwrap();
        for (row, &left) in operands.iter().enumerate() {
            for (column, &right) in operands.iter().enumerate() {
                let found = settled_value(&model, &[left, right]);
                assert_eq!(found, table[row][column], "{left:?}, {right:?}");
            }
        }
    }
}

/// `left -> right` over the same four values: an undefined condition makes the
/// constraint undefined whatever the right side is (18.5.12), and a condition of 0
/// makes it 1.
#[test]
fn implication_needs_a_defined_condition() {
    let operands = [k(0), k(1), E, R];
    let table = [
        [k(1), k(1), k(1), k(1)],
        [k(0), k(1), E, R],
        [E, E, E, E],
        [R, R, E, R],
    ];
    let mut m = ModelBuilder::new();
    let left = m.variable(Width::BOOLEAN).expr();
    let right = m.variable(Width::BOOLEAN).expr();
    let expr = m.implies(left, right);
    require(&mut m, expr);
    let model = m.finish().unwrap();
    for (row, &left) in operands.iter().enumerate() {
        for (column, &right) in operands.iter().enumerate() {
            let found = settled_value(&model, &[left, right]);
            assert_eq!(found, table[row][column], "{left:?} -> {right:?}");
        }
    }
}

/// `?:` over the same four values. A known condition selects one operand, and a
/// random one leaves an error in either operand as an error.
#[test]
fn select_follows_the_selected_operand() {
    let operands = [k(0), k(1), E, R];
    // The rows and columns are the operands selected by 1 and by 0.
    let random_condition = [[R, R, E, R], [R, R, E, R], [E, E, E, E], [R, R, E, R]];
    let mut m = ModelBuilder::new();
    let condition = m.variable(Width::BOOLEAN).expr();
    let then = m.variable(Width::BOOLEAN).expr();
    let otherwise = m.variable(Width::BOOLEAN).expr();
    let expr = m.select(condition, then, otherwise);
    require(&mut m, expr);
    let model = m.finish().unwrap();
    for (row, &then) in operands.iter().enumerate() {
        for (column, &otherwise) in operands.iter().enumerate() {
            let cases = [
                (k(0), otherwise),
                (k(1), then),
                (E, E),
                (R, random_condition[row][column]),
            ];
            for (condition, expected) in cases {
                let found = settled_value(&model, &[condition, then, otherwise]);
                assert_eq!(found, expected, "{condition:?} ? {then:?} : {otherwise:?}");
            }
        }
    }
}

/// A divisor that is known to be 0 is an error whatever the dividend is, unless a
/// guard eliminates the constraint.
#[test]
fn known_zero_divisor_is_an_error_unless_guarded() {
    let width = Width::new(3).unwrap();
    for guarded in [false, true] {
        let mut m = ModelBuilder::new();
        let a = m.variable(width).expr();
        let n = m.variable(width).expr();
        let zero = m.constant(width, 0);
        let remainder = m.remainder_unsigned(a, n);
        let divides = m.equal(remainder, zero);
        let constraint = if guarded {
            let nonzero = m.not_equal(n, zero);
            m.implies(nonzero, divides)
        } else {
            divides
        };
        let id = require(&mut m, constraint);
        let model = m.finish().unwrap();
        let request = Request {
            values: &[R, k(0)],
            enabled: &[true],
        };
        let expected = if guarded {
            Answer::Solutions((0..8).map(|a| vec![a, 0]).collect())
        } else {
            Answer::Invalid(id)
        };
        assert_eq!(check(&model, request, "divisor 0"), expected);
    }
}

/// The width of `x`, `y`, `a.x` and `b.x` in the examples of 18.5.12, which have
/// `int`; the values used fit in 6 bits with their sign.
const EXAMPLE_WIDTH: u32 = 6;

/// The guard of an example, made from `x < y`, `a.x > b.x` and `a.x == 5`.
type Guard = fn(&mut ModelBuilder, Expr, Expr, Expr) -> Expr;

/// What a case of an example has to give.
#[derive(Clone, Copy, Debug)]
enum Generated {
    /// `x + y == 10`.
    Unconditional,
    /// `(x < y) -> (x + y == 10)`.
    Conditional,
    /// No constraint.
    Eliminated,
    /// `randomize()` fails.
    Error,
}

/// Checks `constraint c1 { guard -> x+y == 10; }` for values of `a.x` and `b.x`,
/// which are [`E`] if the handle is null.
fn example(guard: Guard, a_x: Value, b_x: Value, generated: Generated) {
    let width = Width::new(EXAMPLE_WIDTH).unwrap();
    let mut m = ModelBuilder::new();
    let x = m.variable(width).expr();
    let y = m.variable(width).expr();
    let a = m.variable(width).expr();
    let b = m.variable(width).expr();
    let five = m.constant(width, 5);
    let ten = m.constant(width, 10);
    let x_below_y = m.less_signed(x, y);
    let a_above_b = m.less_signed(b, a);
    let a_is_five = m.equal(a, five);
    let guard = guard(&mut m, x_below_y, a_above_b, a_is_five);
    let sum = m.add(x, y);
    let is_ten = m.equal(sum, ten);
    let constraint = m.implies(guard, is_ten);
    let id = require(&mut m, constraint);
    let model = m.finish().unwrap();
    let values = [R, R, a_x, b_x];
    let request = Request {
        values: &values,
        enabled: &[true],
    };
    let case = format!("a.x {a_x:?}, b.x {b_x:?}: {generated:?}");
    let found = check(&model, request, &case);
    if let Generated::Error = generated {
        assert_eq!(found, Answer::Invalid(id), "{case}");
        return;
    }
    // The values of `x` and `y` are compared signed, as `int` is.
    let signed = |value: u64| (value as i64) << (64 - EXAMPLE_WIDTH) >> (64 - EXAMPLE_WIDTH);
    let count = 1 << EXAMPLE_WIDTH;
    let (a_value, b_value) = (
        if let Value::Known(value) = a_x {
            value
        } else {
            0
        },
        if let Value::Known(value) = b_x {
            value
        } else {
            0
        },
    );
    let mut solutions = Vec::new();
    for x in 0..count {
        for y in 0..count {
            let is_ten = (x + y) % count == 10;
            let holds = match generated {
                Generated::Unconditional => is_ten,
                Generated::Conditional => signed(x) >= signed(y) || is_ten,
                Generated::Eliminated => true,
                Generated::Error => unreachable!("returned above"),
            };
            if holds {
                solutions.push(vec![x, y, a_value, b_value]);
            }
        }
    }
    assert_eq!(found, Answer::Solutions(solutions), "{case}");
}

/// 18.5.12, Example 1: `(x < y || a.x > b.x || a.x == 5) -> x+y == 10`.
#[test]
fn example_1_disjunction() {
    let guard: Guard = |m, x_below_y, a_above_b, a_is_five| {
        let first = m.logical_or(x_below_y, a_above_b);
        m.logical_or(first, a_is_five)
    };
    example(guard, k(5), E, Generated::Unconditional);
    example(guard, E, k(2), Generated::Error);
    example(guard, E, E, Generated::Error);
    example(guard, k(10), k(20), Generated::Conditional);
}

/// 18.5.12, Example 2: `(x < y && a.x > b.x && a.x == 5) -> x+y == 10`.
#[test]
fn example_2_conjunction() {
    let guard: Guard = |m, x_below_y, a_above_b, a_is_five| {
        let first = m.logical_and(x_below_y, a_above_b);
        m.logical_and(first, a_is_five)
    };
    example(guard, k(6), E, Generated::Eliminated);
    example(guard, E, k(2), Generated::Error);
    example(guard, E, E, Generated::Error);
    example(guard, k(5), k(2), Generated::Conditional);
}

/// 18.5.12, Example 3: `(x < y && (a.x > b.x || a.x == 5)) -> x+y == 10`.
#[test]
fn example_3_disjunction_inside_conjunction() {
    let guard: Guard = |m, x_below_y, a_above_b, a_is_five| {
        let either = m.logical_or(a_above_b, a_is_five);
        m.logical_and(x_below_y, either)
    };
    example(guard, k(5), E, Generated::Conditional);
    example(guard, k(8), E, Generated::Error);
    example(guard, E, k(2), Generated::Error);
    example(guard, E, E, Generated::Error);
    example(guard, k(5), k(2), Generated::Conditional);
}
