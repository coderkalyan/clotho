// SPDX-License-Identifier: MIT

//! [`Narrowed`] against the enumeration of [`reference`](crate::reference) on random
//! problems, and its precision on small cases.

use crate::reference::settle;
use crate::settle::Open;
use std::sync::Mutex;
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

use super::*;
use crate::model::{Expr, Model, ModelBuilder, Node};
use crate::plan::split::tests::many_ranges;
use crate::reference::{
    Answer, Problem, SplitMix64, answer, combinations, evaluate_all, for_seeds, group_solutions,
    operands, require, variable_number,
};
use crate::request::{Request, Value};
use crate::width::Width;

/// The expressions that a kept constraint needs and the random variables, ascending:
/// those a domain can be asked for.
///
/// Nothing below an expression with a known value is needed, nor is the operand of a
/// `?:` that a known condition does not select.
fn needed(model: &Model, request: &[Value], values: &[Value], constraints: &[Expr]) -> Vec<Expr> {
    let mut found = vec![false; model.nodes().len()];
    let mut needed = Vec::new();
    let mut below = constraints.to_vec();
    for (&variable, &value) in model.variables().iter().zip(request) {
        if value == Value::Random {
            below.push(variable);
        }
    }
    while let Some(expr) = below.pop() {
        if std::mem::replace(&mut found[expr.index()], true) {
            continue;
        }
        needed.push(expr);
        if matches!(values[expr.index()], Value::Known(_)) {
            continue;
        }
        match &model.nodes()[expr.index()].0 {
            Node::Select {
                condition,
                then,
                otherwise,
            } => {
                below.push(*condition);
                match values[condition.index()] {
                    Value::Known(1) => below.push(*then),
                    Value::Known(_) => below.push(*otherwise),
                    _ => below.extend([*then, *otherwise]),
                }
            }
            node => below.extend(operands(node)),
        }
    }
    needed.sort_unstable_by_key(|expr| expr.index());
    needed
}

/// The solutions that the groups stand for: every way of giving each group one of its
/// own solutions, in ascending order. `base` has the values of the variables that are
/// in no group.
fn product_of_groups(
    model: &Model,
    narrowed: &Narrowed,
    groups: &[Group],
    base: Vec<u64>,
) -> Vec<Vec<u64>> {
    let mut product = vec![base];
    for group in groups {
        let solutions = group_solutions(model, narrowed, group);
        product = product
            .iter()
            .flat_map(|partial| {
                solutions.iter().map(move |values| {
                    let mut combined = partial.clone();
                    for (&variable, &value) in group.variables.iter().zip(values) {
                        combined[variable_number(model, variable)] = value;
                    }
                    combined
                })
            })
            .collect();
    }
    product.sort_unstable();
    product
}

/// What the random problems exercised.
#[derive(Default)]
struct Statistics {
    open: u32,
    proved_without_solution: u32,
    groups_to_check: u32,
    several_groups: u32,
}

/// Narrows one problem that `settle` leaves open and checks the result against the
/// reference's solutions. `limit` replaces the work limit. Returns the work used.
fn check(problem: &Problem, limit: Option<u64>, statistics: &mut Statistics) -> u64 {
    let model = &problem.model;
    let description = &problem.description;
    let Ok(Some((values, Open { constraints, .. }))) = settle(model, problem.request()) else {
        return 0;
    };
    let Answer::Solutions(solutions) = answer(model, problem.request()) else {
        panic!("settle does not find the invalid constraint\n{description}");
    };
    statistics.open += 1;
    let narrow = |work: &mut Budget| Narrowed::new(model, &values, &constraints, work);
    let mut work = limit.map_or_else(Budget::default, Budget::new);
    let Some(narrowed) = narrow(&mut work) else {
        assert!(solutions.is_empty(), "there are solutions\n{description}");
        assert!(narrow(&mut Budget::default()).is_none(), "{description}");
        statistics.proved_without_solution += 1;
        return work.used();
    };
    let needed = needed(model, &problem.values, &values, &constraints);

    // No solution is lost.
    for solution in &solutions {
        let results = evaluate_all(model, solution);
        for &expr in &needed {
            let result = results[expr.index()];
            assert!(
                narrowed.domain(expr).contains(result),
                "{expr:?} is {result:?} for {solution:?} but its domain is {:?}\n{description}",
                narrowed.domain(expr)
            );
        }
    }

    // The same problem gives the same result.
    let groups = narrowed.groups(model);
    let mut same = limit.map_or_else(Budget::default, Budget::new);
    let again = narrow(&mut same).expect("there was a result the first time");
    for &expr in &needed {
        assert_eq!(narrowed.domain(expr), again.domain(expr), "{description}");
    }
    assert_eq!(groups, again.groups(model), "{description}");

    // Each random variable with a choice is in exactly one group, and the others are
    // in none.
    let mut base = vec![0; model.variables().len()];
    let mut grouped: Vec<Expr> = Vec::new();
    for (number, (&variable, &value)) in model.variables().iter().zip(&problem.values).enumerate() {
        match value {
            Value::Random => match narrowed.domain(variable).values.as_single() {
                Some(only) => base[number] = only,
                None => grouped.push(variable),
            },
            Value::Known(known) => base[number] = known,
            Value::Error => {}
        }
    }
    let mut members: Vec<Expr> = groups
        .iter()
        .flat_map(|group| group.variables.iter().copied())
        .collect();
    members.sort_unstable_by_key(|expr| expr.index());
    assert_eq!(members, grouped, "{groups:?}\n{description}");
    for group in &groups {
        assert!(!group.variables.is_empty(), "{description}");
        assert!(
            group.variables.is_sorted_by_key(|expr| expr.index()),
            "{description}"
        );
        assert!(
            group.unsettled.is_sorted_by_key(|expr| expr.index()),
            "{description}"
        );
    }
    assert!(
        groups.is_sorted_by_key(|group| group.variables[0].index()),
        "{description}"
    );

    assert_eq!(
        product_of_groups(model, &narrowed, &groups, base),
        solutions,
        "{groups:?}\n{description}"
    );
    statistics.groups_to_check += u32::from(groups.iter().any(|group| !group.unsettled.is_empty()));
    statistics.several_groups += u32::from(groups.len() > 1);
    work.used()
}

#[test]
fn random_problems_keep_their_solutions() {
    const PROBLEMS: u64 = 1000;
    let total = Mutex::new(Statistics::default());
    for_seeds(0..PROBLEMS, |seed| {
        let mut statistics = Statistics::default();
        check(&Problem::generate(seed), None, &mut statistics);
        let mut total = total.lock().expect("no panic with the lock held");
        total.open += statistics.open;
        total.proved_without_solution += statistics.proved_without_solution;
        total.groups_to_check += statistics.groups_to_check;
        total.several_groups += statistics.several_groups;
    });
    let Statistics {
        open,
        proved_without_solution,
        groups_to_check,
        several_groups,
    } = total.into_inner().expect("no panic with the lock held");
    println!(
        "{open} open problems: {proved_without_solution} proved to have no solution, \
         {groups_to_check} with something to check, {several_groups} with several groups"
    );
    // Otherwise the problems would say little about narrowing and the split.
    assert!(proved_without_solution > 0 && groups_to_check > 0 && several_groups > 0);
}

/// Narrowing can stop after any rule application. The domains are then wider, and the
/// groups have to check what narrowing did not get to.
#[test]
fn stopping_at_any_point_keeps_the_solutions() {
    const PROBLEMS: u64 = 100;
    let mut statistics = Statistics::default();
    for seed in 0..PROBLEMS {
        let problem = Problem::generate(seed);
        // Every limit means another enumeration, so large problems are left out.
        let many = combinations(&problem.model, &problem.values).nth(256);
        if many.is_some() {
            continue;
        }
        for limit in 0..check(&problem, None, &mut Statistics::default()) {
            check(&problem, Some(limit), &mut statistics);
        }
    }
    println!("{} problems and limits", statistics.open);
    assert!(statistics.groups_to_check > 0 && statistics.several_groups > 0);
}

/// Narrows a model in which every constraint is in force.
fn narrow(model: &Model, values: &[Value], work: &mut Budget) -> Option<Narrowed> {
    let enabled = vec![true; model.constraints().count()];
    let request = crate::request::Request {
        values,
        enabled: &enabled,
    };
    match settle(model, request).expect("no constraint is invalid") {
        None => panic!("settled without narrowing"),
        Some((values, open)) => Narrowed::new(model, &values, &open.constraints, work),
    }
}

/// [`narrow`] with every variable random.
fn narrow_random(model: &Model) -> Option<Narrowed> {
    let values = vec![Value::Random; model.variables().len()];
    narrow(model, &values, &mut Budget::default())
}

/// The smallest value, the largest value and the number of values of `expr`.
fn bounds(narrowed: &Narrowed, expr: Expr) -> (u64, u64, u128) {
    let values = &narrowed.domain(expr).values;
    let (Some(min), Some(max)) = (values.min(), values.max()) else {
        panic!("{expr:?} has no value");
    };
    (min, max, values.count())
}

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

/// Requires the variable `expr` to be from `low` to `high`.
fn require_range(m: &mut ModelBuilder, expr: Expr, low: u64, high: u64) {
    let inside = m.inside(expr, std::slice::from_ref(&(low..=high)));
    require(m, inside);
}

/// An expression has one value in a solution, so comparing it with itself decides the
/// comparison at any width, without trying values.
#[test]
fn an_expression_compared_with_itself_is_decided() {
    type Constrain = fn(&mut ModelBuilder, Expr, Expr) -> Expr;
    let never: [Constrain; 6] = [
        |m, x, _| m.not_equal(x, x),
        |m, x, _| m.less(x, x),
        |m, x, _| m.less_signed(x, x),
        |m, x, y| {
            let sum = m.add(x, y);
            m.not_equal(sum, sum)
        },
        |m, x, _| m.unique(&[x, x]),
        |m, x, y| m.unique(&[x, y, x]),
    ];
    let always: [Constrain; 3] = [
        |m, x, _| m.equal(x, x),
        |m, x, _| m.less_equal(x, x),
        |m, x, _| m.less_equal_signed(x, x),
    ];
    let cases = never.map(|case| (case, false)).into_iter();
    for (number, (constrain, holds)) in cases.chain(always.map(|case| (case, true))).enumerate() {
        let mut m = ModelBuilder::new();
        let [x, y] = [(); 2].map(|()| m.variable(width(64)).expr());
        let constraint = constrain(&mut m, x, y);
        require(&mut m, constraint);
        let model = m.finish();
        let narrowed = narrow_random(&model);
        assert_eq!(narrowed.is_some(), holds, "case {number}");
        if let Some(narrowed) = narrowed {
            // Nothing is left to check.
            let groups = narrowed.groups(&model);
            assert!(
                groups.iter().all(|group| group.unsettled.is_empty()),
                "case {number}"
            );
        }
    }
}

/// Constraints over three variables of 32 bits and a condition, which is the first.
type OverFour = fn(&mut ModelBuilder, [Expr; 4]) -> Vec<Expr>;

/// Whether narrowing the `constraints` of a call that gives the condition the value
/// `condition` finds that there is no solution.
fn refuted(constraints: OverFour, condition: Value) -> bool {
    let mut m = ModelBuilder::new();
    let variables = [1, 32, 32, 32].map(|bits| m.variable(width(bits)).expr());
    let block = m.block();
    for constraint in constraints(&mut m, variables) {
        m.constraint(block, constraint);
    }
    let model = m.finish();
    let request = Request {
        values: &[condition, Value::Random, Value::Random, Value::Random],
        enabled: &[true],
    };
    let Ok(Some((values, Open { constraints, .. }))) = settle(&model, request) else {
        panic!("open");
    };
    Narrowed::new(&model, &values, &constraints, &mut Budget::default()).is_none()
}

/// The first constraint leaves `x` 64 single values, so each later rule that reads
/// `x` costs that much more. The narrowing is allowed as much, and finds that no `x`
/// gives the last constraint.
#[test]
fn narrowing_is_given_the_work_of_the_ranges_that_it_adds() {
    let mut m = ModelBuilder::new();
    let [x, b, y, bit] = [30, 6, 31, 1].map(|bits| m.variable(width(bits)).expr());
    let factor = m.constant(width(30), 447036550);
    let product = m.multiply(x, factor);
    let extended = m.zero_extend(b, width(30));
    let first = m.equal(product, extended);
    let extended = m.sign_extend(x, width(31));
    let factor = m.constant(width(31), 1930359368);
    let product = m.multiply(extended, factor);
    let chosen = m.select(bit, product, y);
    let value = m.constant(width(31), 1949021026);
    let difference = m.subtract(value, chosen);
    let extended = m.sign_extend(bit, width(31));
    let last = m.equal(difference, extended);
    for constraint in [first, bit, last] {
        require(&mut m, constraint);
    }
    assert!(narrow_random(&m.finish()).is_none());
}

/// A circle of comparisons of one order with a strict one among them has no solution,
/// which the rules alone would not get to on 32 bits.
#[test]
fn a_circle_of_comparisons_has_no_solution() {
    let circles: [OverFour; 9] = [
        |m, [_, a, b, _]| vec![m.less(a, b), m.less(b, a)],
        |m, [_, a, b, c]| vec![m.less(a, b), m.less(b, c), m.less(c, a)],
        |m, [_, a, b, c]| vec![m.less_equal(a, b), m.less_equal(b, c), m.less(c, a)],
        |m, [_, a, b, _]| vec![m.equal(a, b), m.less(a, b)],
        |m, [_, a, b, c]| {
            vec![
                m.less_signed(a, b),
                m.less_equal_signed(b, c),
                m.equal(c, a),
            ]
        },
        // Between extended operands.
        |m, [_, a, b, _]| {
            let [a, b] = [a, b].map(|x| m.zero_extend(x, width(64)));
            vec![m.less(a, b), m.less(b, a)]
        },
        |m, [_, a, b, _]| {
            let [a, b] = [a, b].map(|x| m.sign_extend(x, width(64)));
            vec![m.less_signed(a, b), m.less_signed(b, a)]
        },
        // In one constraint.
        |m, [_, a, b, _]| {
            let (first, second) = (m.less(a, b), m.less(b, a));
            vec![m.logical_and(first, second)]
        },
        // Behind a condition.
        |m, [condition, a, b, _]| {
            let (first, second) = (m.less(a, b), m.less(b, a));
            vec![m.implies(condition, first), m.implies(condition, second)]
        },
    ];
    for (number, circle) in circles.into_iter().enumerate() {
        assert!(refuted(circle, Value::Known(1)), "case {number}");
    }
}

/// These have solutions: a circle through both orders, through no strict comparison,
/// or through a comparison that need not hold.
#[test]
fn comparisons_that_do_not_contradict_are_kept() {
    let kept: [(OverFour, Value); 9] = [
        (
            |m, [_, a, b, _]| vec![m.less(a, b), m.less_signed(b, a)],
            Value::Random,
        ),
        (
            |m, [_, a, b, c]| vec![m.less_signed(a, b), m.less_signed(b, c), m.less(c, a)],
            Value::Random,
        ),
        (
            |m, [_, a, b, c]| vec![m.less_equal(a, b), m.less_equal(b, c), m.less_equal(c, a)],
            Value::Random,
        ),
        (
            |m, [_, a, b, _]| vec![m.less_equal_signed(a, b), m.less_equal_signed(b, a)],
            Value::Random,
        ),
        // `a != b` is an equality that does not hold.
        (
            |m, [_, a, b, _]| vec![m.not_equal(a, b), m.less(a, b)],
            Value::Random,
        ),
        (
            |m, [_, a, b, c]| {
                let (first, second) = (m.less(a, b), m.less(b, a));
                let third = m.less(a, c);
                let either = m.logical_or(second, third);
                vec![first, either]
            },
            Value::Random,
        ),
        (
            |m, [_, a, b, c]| {
                let (first, second) = (m.less(a, b), m.less(b, a));
                let both = m.logical_and(first, second);
                let other = m.equal(a, c);
                vec![m.logical_or(both, other)]
            },
            Value::Random,
        ),
        // A condition that is not decided, and one that is false.
        (
            |m, [condition, a, b, _]| {
                let (first, second) = (m.less(a, b), m.less(b, a));
                vec![m.implies(condition, first), m.implies(condition, second)]
            },
            Value::Random,
        ),
        (
            |m, [condition, a, b, _]| {
                let (first, second) = (m.less(a, b), m.less(b, a));
                vec![m.implies(condition, first), m.implies(condition, second)]
            },
            Value::Known(0),
        ),
    ];
    for (number, (constraints, condition)) in kept.into_iter().enumerate() {
        assert!(!refuted(constraints, condition), "case {number}");
    }
}

/// Comparisons between all pairs of 500 variables, and a circle through 5000: the
/// search for a circle neither takes long nor runs out of stack.
#[test]
fn large_sets_of_comparisons_are_searched_quickly() {
    let mut m = ModelBuilder::new();
    let block = m.block();
    let all: Vec<Expr> = (0..500).map(|_| m.variable(width(32)).expr()).collect();
    for (at, &low) in all.iter().enumerate() {
        for &high in &all[at + 1..] {
            let less = m.less(low, high);
            m.constraint(block, less);
        }
    }
    let ring: Vec<Expr> = (0..5000).map(|_| m.variable(width(32)).expr()).collect();
    for (at, &low) in ring.iter().enumerate() {
        let less = m.less(low, ring[(at + 1) % ring.len()]);
        m.constraint(block, less);
    }
    let model = m.finish();
    let request = Request {
        values: &vec![Value::Random; model.variables().len()],
        enabled: &[true],
    };
    let Ok(Some((values, Open { constraints, .. }))) = settle(&model, request) else {
        panic!("open");
    };
    let mut work = Budget::new(1);
    assert!(Narrowed::new(&model, &values, &constraints, &mut work).is_none());
}

#[test]
fn less_than_a_constant_bounds_the_variable() {
    let mut m = ModelBuilder::new();
    let len = m.variable(width(8)).expr();
    let four = m.constant(width(8), 4);
    let short = m.less(len, four);
    require(&mut m, short);
    let model = m.finish();
    let narrowed = narrow_random(&model).expect("there are solutions");
    assert_eq!(bounds(&narrowed, len), (0, 3, 4));
    let groups = narrowed.groups(&model);
    assert_eq!(
        groups,
        [Group {
            variables: vec![len],
            evaluated: vec![],
            unsettled: vec![],
        }]
    );
}

/// A condition that cannot be evaluated makes an implication fail (18.5.12), so a
/// divisor in it is not 0, even though the right side always holds.
#[test]
fn condition_of_an_implication_is_defined() {
    let mut m = ModelBuilder::new();
    let y = m.variable(width(8)).expr();
    let ten = m.constant(width(8), 10);
    let two = m.constant(width(8), 2);
    let one = m.constant(Width::BOOLEAN, 1);
    let quotient = m.divide_unsigned(ten, y);
    let large = m.less(two, quotient);
    let constraint = m.implies(large, one);
    require(&mut m, constraint);
    let model = m.finish();
    let narrowed = narrow_random(&model).expect("there are solutions");
    assert_eq!(bounds(&narrowed, y), (1, 255, 255));
}

/// Two constraints that use one sum are connected through both of its operands.
#[test]
fn constraints_on_a_shared_expression_are_one_group() {
    let mut m = ModelBuilder::new();
    let [a, b, c, d] = [(); 4].map(|()| m.variable(width(3)).expr());
    let sum = m.add(a, b);
    let below_c = m.less(sum, c);
    let below_d = m.less(sum, d);
    require(&mut m, below_c);
    require(&mut m, below_d);
    let problem = Problem {
        model: m.finish(),
        values: vec![Value::Random; 4],
        enabled: vec![true; 2],
        description: "s = a + b, s < c, s < d".to_string(),
    };
    check(&problem, None, &mut Statistics::default());
    let narrowed = narrow_random(&problem.model).expect("there are solutions");
    let groups = narrowed.groups(&problem.model);
    assert_eq!(groups.len(), 1, "{groups:?}");
}

#[test]
fn known_value_decides_an_implication() {
    let mut m = ModelBuilder::new();
    let kind = m.variable(width(2)).expr();
    let len = m.variable(width(8)).expr();
    let zero = m.constant(width(2), 0);
    let four = m.constant(width(8), 4);
    let is_zero = m.equal(kind, zero);
    let short = m.less(len, four);
    let constraint = m.implies(is_zero, short);
    require(&mut m, constraint);
    let model = m.finish();
    for (kind, expected) in [(0, (0, 3, 4)), (1, (0, 255, 256))] {
        let values = [Value::Known(kind), Value::Random];
        let narrowed =
            narrow(&model, &values, &mut Budget::default()).expect("there are solutions");
        assert_eq!(bounds(&narrowed, len), expected, "kind {kind}");
    }
}

#[test]
fn chain_of_comparisons_bounds_every_variable() {
    let mut m = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| m.variable(width(4)).expr());
    let first = m.less(a, b);
    let second = m.less(b, c);
    require(&mut m, first);
    require(&mut m, second);
    let model = m.finish();
    let narrowed = narrow_random(&model).expect("there are solutions");
    assert_eq!(bounds(&narrowed, a), (0, 13, 14));
    assert_eq!(bounds(&narrowed, b), (1, 14, 14));
    assert_eq!(bounds(&narrowed, c), (2, 15, 14));
    let groups = narrowed.groups(&model);
    assert_eq!(
        groups,
        [Group {
            variables: vec![a, b, c],
            evaluated: vec![first, second],
            unsettled: vec![first, second],
        }]
    );
}

#[test]
fn sum_at_its_largest_total_fixes_every_term() {
    let mut m = ModelBuilder::new();
    let terms = [(); 4].map(|()| m.variable(width(8)).expr());
    for term in terms {
        require_range(&mut m, term, 0, 3);
    }
    let sum = m.sum(width(8), &terms);
    let twelve = m.constant(width(8), 12);
    let is_twelve = m.equal(sum, twelve);
    require(&mut m, is_twelve);
    let model = m.finish();
    let narrowed = narrow_random(&model).expect("there is a solution");
    for term in terms {
        assert_eq!(bounds(&narrowed, term), (3, 3, 1));
    }
    assert_eq!(narrowed.groups(&model), []);
}

#[test]
fn equality_of_disjoint_sets_has_no_solution() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let y = m.variable(width(8)).expr();
    require_range(&mut m, x, 0, 3);
    require_range(&mut m, y, 8, 11);
    let equal = m.equal(x, y);
    require(&mut m, equal);
    let model = m.finish();
    assert!(narrow_random(&model).is_none());
}

/// A set holds a limited number of ranges, so it cannot hold these values exactly.
/// Nothing else may come out even so.
#[test]
fn declared_values_in_many_ranges_are_kept_to() {
    let mut ranges: Vec<_> = (0..100).map(|half| 2 * half..=2 * half).collect();
    ranges.extend([201..=201, 231..=231, 255..=255]);
    let expected: Vec<Vec<u64>> = ranges.iter().map(|range| vec![*range.start()]).collect();
    let mut m = ModelBuilder::new();
    let v = m.variable_in(width(8), &ranges).expr();
    let model = m.finish();
    let narrowed = narrow_random(&model).expect("there are solutions");
    for solution in &expected {
        assert!(
            narrowed.domain(v).contains(Some(solution[0])),
            "{solution:?}"
        );
    }
    let groups = narrowed.groups(&model);
    assert_eq!(
        product_of_groups(&model, &narrowed, &groups, vec![0]),
        expected
    );
}

/// Two unrelated constraints give two groups, and a variable without a constraint is
/// a group of its own with nothing to check.
#[test]
fn independent_variables_are_in_different_groups() {
    let mut m = ModelBuilder::new();
    let [a, b, free, c, d] = [(); 5].map(|()| m.variable(width(4)).expr());
    let first = m.less(a, b);
    let second = m.less(c, d);
    require(&mut m, first);
    require(&mut m, second);
    let model = m.finish();
    let narrowed = narrow_random(&model).expect("there are solutions");
    assert_eq!(bounds(&narrowed, free), (0, 15, 16));
    let group = |variables: &[Expr], unsettled: &[Expr]| Group {
        variables: variables.to_vec(),
        evaluated: unsettled.to_vec(),
        unsettled: unsettled.to_vec(),
    };
    assert_eq!(
        narrowed.groups(&model),
        [
            group(&[a, b], &[first]),
            group(&[free], &[]),
            group(&[c, d], &[second]),
        ]
    );
}

/// The arm that a known condition does not select connects nothing (11.4.11).
#[test]
fn unselected_arm_does_not_join_groups() {
    let mut m = ModelBuilder::new();
    let c = m.variable(Width::BOOLEAN).expr();
    let [a, b, d, e] = [(); 4].map(|()| m.variable(width(12)).expr());
    let selected = m.select(c, a, d);
    let first = m.equal(selected, b);
    let second = m.equal(d, e);
    require(&mut m, first);
    require(&mut m, second);
    let model = m.finish();
    let values = [
        Value::Known(1),
        Value::Random,
        Value::Random,
        Value::Random,
        Value::Random,
    ];
    let narrowed = narrow(&model, &values, &mut Budget::default()).expect("there are solutions");
    let group = |variables: &[Expr], evaluated: &[Expr], unsettled: &[Expr]| Group {
        variables: variables.to_vec(),
        evaluated: evaluated.to_vec(),
        unsettled: unsettled.to_vec(),
    };
    assert_eq!(
        narrowed.groups(&model),
        [
            group(&[a, b], &[selected, first], &[first]),
            group(&[d, e], &[second], &[second]),
        ]
    );
}

/// A shift by a variable amount costs far more than the other rules here. The limit
/// still leaves room to narrow the chain of sums to the end.
#[test]
fn costly_rule_leaves_room_to_finish_the_others() {
    let mut m = ModelBuilder::new();
    let chain = [(); 7].map(|()| m.variable(width(32)).expr());
    let one = m.constant(width(32), 1);
    for pair in chain.windows(2) {
        let next = m.add(pair[1], one);
        let link = m.equal(pair[0], next);
        require(&mut m, link);
    }
    let hundred = m.constant(width(32), 100);
    let anchor = m.equal(chain[6], hundred);
    require(&mut m, anchor);
    let amount = m.variable(width(5)).expr();
    let x = m.variable(width(32)).expr();
    let power = m.shift_left(one, amount);
    let below = m.less_equal(power, x);
    require(&mut m, below);
    let model = m.finish();
    let narrowed = narrow_random(&model).expect("there are solutions");
    for (value, variable) in (100..).zip(chain.into_iter().rev()) {
        assert_eq!(bounds(&narrowed, variable), (value, value, 1));
    }
}

/// A later restriction narrows the other expressions, and one that nothing meets
/// leaves no solution.
#[test]
fn requiring_a_value_narrows_again() {
    let mut m = ModelBuilder::new();
    let [a, b] = [(); 2].map(|()| m.variable(width(4)).expr());
    let below = m.less(a, b);
    require(&mut m, below);
    let model = m.finish();
    let narrowed = narrow_random(&model).expect("there are solutions");
    let only = |value| Domain::defined(Set::single(width(4), value));
    let mut work = Budget::default();
    let mut restricted = narrowed.clone();
    assert!(restricted.require(&model, b, &only(1), &mut work).is_some());
    assert_eq!(bounds(&restricted, a), (0, 0, 1));
    assert_eq!(restricted.groups(&model), []);
    assert!(work.used() > 0 && !work.is_spent());
    assert!(
        narrowed
            .clone()
            .require(&model, b, &only(0), &mut work)
            .is_none()
    );
}

/// `x < y` and `y < x` move each bound by one per pass, which would take about 2^32
/// passes to reach the empty set.
#[test]
fn work_limit_ends_slow_narrowing() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(32)).expr();
    let y = m.variable(width(32)).expr();
    let below = m.less(x, y);
    let above = m.less(y, x);
    require(&mut m, below);
    require(&mut m, above);
    let model = m.finish();
    let mut work = Budget::default();
    // There is no solution, so both outcomes are right.
    narrow(&model, &[Value::Random; 2], &mut work);
    assert!(work.used() <= 10_000, "{} rule applications", work.used());
}

/// The groups are those found without what propagation has recorded.
fn check_groups(model: &Model, narrowed: &Narrowed, description: &str) {
    let mut fresh = narrowed.clone();
    fresh.unsettled.fill(None);
    assert_eq!(narrowed.groups(model), fresh.groups(model), "{description}");
}

/// Narrowing by more requirements looks only at what has changed. That is enough: a
/// pass over every expression afterwards, which the first narrowing makes, changes
/// nothing, and the groups are those found without what propagation has recorded.
#[test]
fn a_narrowing_of_what_changed_is_that_of_everything() {
    let mut required = 0;
    for seed in 0..1000 {
        let problem = Problem::generate(seed);
        let model = &problem.model;
        let Ok(Some((values, Open { constraints, .. }))) = settle(model, problem.request()) else {
            continue;
        };
        // With little work, propagation stops early, and the pass has more to do.
        for limit in [1, 100, u64::MAX] {
            let mut work = Budget::new(limit);
            let Some(mut narrowed) = Narrowed::new(model, &values, &constraints, &mut work) else {
                continue;
            };
            let mut random = SplitMix64(seed);
            check_groups(model, &narrowed, &problem.description);
            for _ in 0..8 {
                let open: Vec<Expr> = model
                    .variables()
                    .iter()
                    .copied()
                    .filter(|&v| {
                        values[v.index()] == Value::Random && narrowed.decided(v).is_none()
                    })
                    .collect();
                if open.is_empty() {
                    break;
                }
                let variable = open[random.next() as usize % open.len()];
                let domain = narrowed.domain(variable).values.clone();
                let value = domain.nth(random.next() % domain.count() as u64);
                let only = Domain::only(model.width(variable), Some(value));
                let mut work = Budget::new(limit);
                if narrowed
                    .require(model, variable, &only, &mut work)
                    .is_none()
                {
                    break;
                }
                required += 1;
                check_groups(model, &narrowed, &problem.description);
                let mut again = narrowed.clone();
                let mut queue = Queue::new(again.domains.len());
                assert!(
                    again.evaluate_decided(model, &mut queue, true).is_some(),
                    "{}",
                    problem.description
                );
                assert_eq!(again.domains, narrowed.domains, "{}", problem.description);
            }
        }
    }
    assert!(required > 1000, "{required}");
}

/// Narrowing a variable's set further, again and again: every domain is within the one
/// before, and every group within a group of before, with sets of more ranges than a
/// set keeps, where rules are not monotone.
#[test]
fn boxes_of_sets_of_many_ranges_stay_within_their_parents() {
    let shrunk = AtomicUsize::new(0);
    for_seeds(0..200, |seed| {
        let model = many_ranges(seed);
        let Some(root) = narrow_random(&model) else {
            return;
        };
        let mut random = SplitMix64(seed);
        let mut state = root.clone();
        for _ in 0..100 {
            let groups = state.groups(&model);
            let variables: Vec<Expr> = groups.iter().flat_map(|g| &g.variables).copied().collect();
            if variables.is_empty() {
                state = root.clone();
                continue;
            }
            let variable = variables[(random.next() % variables.len() as u64) as usize];
            let set = &state.domain(variable).values;
            let (low, high) = (set.min().expect("a value"), set.max().expect("a value"));
            let middle = low + (high - low) / 2;
            let (low, high) = match random.next() % 2 {
                0 => (low, middle),
                _ => (middle + 1, high),
            };
            let width = model.width(variable);
            let half = Domain::defined(set.intersect(&Set::range(width, low, high)));
            let mut next = state.clone();
            if next
                .require(&model, variable, &half, &mut Budget::default())
                .is_none()
            {
                state = root.clone();
                continue;
            }
            for (child, parent) in next.domains.iter().zip(&state.domains) {
                assert!(child.is_subset(parent), "seed {seed}: {child:?} {parent:?}");
            }
            for group in next.groups(&model) {
                let within = |parent: &Group| {
                    let has = |v: &Expr| parent.variables.contains(v);
                    group.variables.iter().all(has)
                };
                assert!(
                    groups.iter().any(within),
                    "seed {seed}: {group:?} of {groups:?}"
                );
            }
            shrunk.fetch_add(1, Relaxed);
            state = next;
        }
    });
    assert!(shrunk.into_inner() > 1000);
}
