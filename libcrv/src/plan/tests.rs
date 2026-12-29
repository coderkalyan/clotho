// SPDX-License-Identifier: MIT

//! The exact distribution of one try of a [`Plan`]: every decision it can make is
//! walked, and every solution of the group has to come out with the probability
//! `1 / U` and nothing else may come out (18.5.9).

use std::collections::BTreeMap;

use super::direct::at_least_taken;
use super::*;
use crate::budget::Budget;
use crate::model::{Expr, Model, ModelBuilder};
use crate::narrow::{Group, Narrowed};
use crate::random::{Choose, SplitMix64, Uniform};
use crate::reference::{Problem, group_solutions, require, settle};
use crate::request::{Request, Value};
use crate::rules::Domain;
use crate::set::{Range, Set};
use crate::width::Width;

/// The most leaves a tree may have to be walked.
const MAX_LEAVES: usize = 100_000;

/// A [`Choose`] that replays a list of decisions and takes 0 beyond its end.
#[derive(Default)]
pub(super) struct Decisions {
    /// Each decision with the number of choices it had.
    path: Vec<(u64, u128)>,
    /// The number of decisions made in this try.
    made: usize,
}

impl Choose for Decisions {
    fn below(&mut self, count: u128) -> u64 {
        if self.made == self.path.len() {
            self.path.push((0, count));
        }
        let (choice, expected) = self.path[self.made];
        assert_eq!(count, expected, "the same decisions gave another count");
        self.made += 1;
        choice
    }
}

impl Decisions {
    /// Moves to the next leaf of the tree, depth first. `false` after the last one.
    fn advance(&mut self) -> bool {
        self.made = 0;
        while let Some((choice, count)) = self.path.pop() {
            if u128::from(choice) + 1 < count {
                self.path.push((choice + 1, count));
                return true;
            }
        }
        false
    }
}

/// An exact fraction in lowest terms.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Fraction(u128, u128);

impl Fraction {
    fn new(numerator: u128, denominator: u128) -> Fraction {
        let (mut a, mut b) = (numerator, denominator);
        while b != 0 {
            (a, b) = (b, a % b);
        }
        Fraction(numerator / a, denominator / a)
    }

    fn add(self, other: Fraction) -> Fraction {
        let common = Fraction::new(self.1, other.1);
        // `common` is `self.1 / other.1` in lowest terms.
        let denominator = self.1.checked_mul(common.1).expect("a small denominator");
        Fraction::new(self.0 * common.1 + other.0 * common.0, denominator)
    }
}

/// What a whole tree gives.
pub(super) struct Tree {
    /// The total probability of each result of a successful try.
    results: BTreeMap<Vec<u64>, Fraction>,
    miss: Fraction,
    leaves: usize,
}

/// Walks every way a try can go. `None` if there are more than [`MAX_LEAVES`].
pub(super) fn walk(mut attempt: impl FnMut(&mut Decisions) -> Option<Vec<u64>>) -> Option<Tree> {
    let mut decisions = Decisions::default();
    let mut tree = Tree {
        results: BTreeMap::new(),
        miss: Fraction(0, 1),
        leaves: 0,
    };
    loop {
        let result = attempt(&mut decisions);
        assert_eq!(
            decisions.made,
            decisions.path.len(),
            "the same decisions led to a shorter try"
        );
        tree.leaves += 1;
        if tree.leaves > MAX_LEAVES {
            return None;
        }
        let ways = decisions.path.iter().map(|&(_, count)| count).product();
        let probability = Fraction(1, ways);
        match result {
            Some(values) => {
                let total = tree.results.entry(values).or_insert(Fraction(0, 1));
                *total = total.add(probability);
            }
            None => tree.miss = tree.miss.add(probability),
        }
        if !decisions.advance() {
            return Some(tree);
        }
    }
}

/// Whether exactly the `solutions`, which are ascending, come out, each with the
/// probability `1 / bound`, and a try misses otherwise.
pub(super) fn check_tree(tree: &Tree, solutions: &[Vec<u64>], bound: u128) -> Result<(), String> {
    let results: Vec<&Vec<u64>> = tree.results.keys().collect();
    if !results.iter().copied().eq(solutions) {
        return Err(format!("came out: {results:?}, solutions: {solutions:?}"));
    }
    let each = Fraction::new(1, bound);
    if let Some((values, probability)) = tree.results.iter().find(|&(_, &p)| p != each) {
        return Err(format!(
            "{values:?} has probability {probability:?}, not {each:?}"
        ));
    }
    let misses = bound - solutions.len() as u128;
    let expected = Fraction::new(misses, bound);
    if tree.miss != expected {
        return Err(format!(
            "a try misses with {:?}, not {expected:?}",
            tree.miss
        ));
    }
    Ok(())
}

/// One call, narrowed. `None` if settling or narrowing finds no solution, or a
/// constraint is invalid.
fn narrow(model: &Model, request: Request) -> Option<Narrowed> {
    let Ok(Some((values, open))) = settle(model, request) else {
        return None;
    };
    Narrowed::new(model, &values, &open.constraints, &mut Budget::default())
}

/// Checks every try of the plan for `group`, and returns the number of leaves, or
/// `None` if the tree is too large to walk.
fn check_group(
    model: &Model,
    narrowed: &Narrowed,
    group: &Group,
    description: &str,
) -> Option<usize> {
    // What another plan left in the buffer must not matter.
    let mut buffer = vec![Some(1); model.nodes().len()];
    let Some(plan) = Plan::new(model, narrowed, group) else {
        let solutions = group_solutions(model, narrowed, group);
        assert!(solutions.is_empty(), "{description}");
        return Some(0);
    };
    assert_eq!(plan.variables(), group.variables, "{description}");
    let bound = plan.bound().filter(|&bound| bound <= MAX_LEAVES as u128)?;
    let (over, under) = plan.weight();
    if under == Weight::ONE {
        assert_eq!(over, Weight::ONE.times(bound), "{description}");
    }
    let solutions = group_solutions(model, narrowed, group);
    let tree = walk(|decisions| {
        plan.attempt(model, &mut buffer, decisions)
            .then(|| plan.values(&buffer).collect::<Vec<_>>())
    })?;
    if let Err(problem) = check_tree(&tree, &solutions, bound) {
        panic!("{problem}\n{group:?}\n{description}");
    }
    Some(tree.leaves)
}

#[test]
fn every_solution_of_a_group_is_equally_likely() {
    const PROBLEMS: u64 = 1000;
    let (mut checked, mut with_checks, mut skipped, mut largest) = (0, 0, 0, 0);
    let (mut computed, mut direct, mut chains) = (0, 0, 0);
    for seed in 0..PROBLEMS {
        let problem = Problem::generate(seed);
        let Some(narrowed) = narrow(&problem.model, problem.request()) else {
            continue;
        };
        for group in narrowed.groups(&problem.model) {
            match check_group(&problem.model, &narrowed, &group, &problem.description) {
                Some(leaves) => {
                    checked += 1;
                    with_checks += u32::from(!group.unsettled.is_empty());
                    let plan = Plan::new(&problem.model, &narrowed, &group);
                    if let Some(plan) = plan {
                        computed += plan.computed();
                        direct += plan.direct();
                        chains += plan.chains();
                    }
                    largest = largest.max(leaves);
                }
                None => skipped += 1,
            }
        }
    }
    println!(
        "{checked} groups checked, {with_checks} of them with something to check, \
         {skipped} too large; the largest tree has {largest} leaves; {computed} computed variables \
         and {direct} direct steps, {chains} of them chains"
    );
    assert!(with_checks > 0 && computed > 0 && direct > 0 && chains > 0);
}

/// The quotient has no value, so no step writes it and every try has to: a value left
/// in the buffer by another plan would satisfy the constraint.
#[test]
fn a_try_writes_undefined_constants() {
    let width = Width::new(3).unwrap();
    let bit = Width::new(1).unwrap();
    let mut m = ModelBuilder::new();
    let [a, b, x] = [(); 3].map(|()| m.variable(width).expr());
    let [s, c] = [(); 2].map(|()| m.variable(bit).expr());
    let zero = m.constant(width, 0);
    let divisor_is_zero = m.equal(b, zero);
    let quotient = m.divide_unsigned(a, b);
    let chosen = m.select(s, quotient, x);
    let five = m.constant(width, 5);
    let is_five = m.equal(chosen, five);
    let either = m.logical_or(c, is_five);
    require(&mut m, divisor_is_zero);
    require(&mut m, either);
    let model = m.finish();
    let request = Request {
        values: &[Value::Random; 5],
        enabled: &[true, true],
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let groups = narrowed.groups(&model);
    let group = groups.iter().find(|group| group.variables.contains(&x));
    let group = group.expect("a group of x");
    assert_eq!(group.variables, [x, s, c]);
    // `c` holds, or `x` is chosen and is 5.
    let solutions: Vec<Vec<u64>> = (0..8)
        .flat_map(|x| (0..2).flat_map(move |s| (0..2).map(move |c| vec![x, s, c])))
        .filter(|each| each[2] == 1 || (each[1] == 0 && each[0] == 5))
        .collect();
    let mut buffer = vec![Some(5); model.nodes().len()];
    let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
    let tree = walk(|decisions| {
        plan.attempt(&model, &mut buffer, decisions)
            .then(|| plan.values(&buffer).collect::<Vec<_>>())
    })
    .expect("a small tree");
    check_tree(&tree, &solutions, 32).unwrap();
}

/// A set cannot hold these declared values exactly, so a try has to check them.
#[test]
fn declared_values_in_many_ranges_are_equally_likely() {
    let mut ranges: Vec<_> = (0..100).map(|half| 2 * half..=2 * half).collect();
    ranges.extend([201..=201, 231..=231, 255..=255]);
    let mut m = ModelBuilder::new();
    m.variable_in(Width::new(8).unwrap(), &ranges);
    let model = m.finish();
    let request = Request {
        values: &[Value::Random],
        enabled: &[],
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let groups = narrowed.groups(&model);
    assert_eq!(groups.len(), 1);
    // `check_group` compares with the solutions of the group, so those have to be the
    // listed values.
    let listed: Vec<Vec<u64>> = ranges.iter().map(|range| vec![*range.start()]).collect();
    assert_eq!(group_solutions(&model, &narrowed, &groups[0]), listed);
    assert!(check_group(&model, &narrowed, &groups[0], "declared values").is_some());
}

/// Ascending values spread over 32 bits, more than a set holds as ranges of their own.
fn labels(count: u64) -> Vec<u64> {
    (0..count)
        .map(|number| number * number * 100_002 + number)
        .collect()
}

fn singles(values: &[u64]) -> Vec<std::ops::RangeInclusive<u64>> {
    values.iter().map(|&value| value..=value).collect()
}

/// Checks that the one variable of `model` is drawn from exactly `expected`, each
/// equally likely, and that no try misses.
fn check_listed(model: &Model, constraints: usize, expected: &[u64]) {
    let enabled = vec![true; constraints];
    let request = Request {
        values: &[Value::Random],
        enabled: &enabled,
    };
    let narrowed = narrow(model, request).expect("there are solutions");
    let groups = narrowed.groups(model);
    let [group] = groups.as_slice() else {
        panic!("one group, not {groups:?}");
    };
    let mut buffer = vec![None; model.nodes().len()];
    let plan = Plan::new(model, &narrowed, group).expect("values to draw");
    let tree = walk(|decisions| {
        plan.attempt(model, &mut buffer, decisions)
            .then(|| plan.values(&buffer).collect::<Vec<_>>())
    })
    .expect("a small tree");
    let solutions: Vec<_> = expected.iter().map(|&value| vec![value]).collect();
    check_tree(&tree, &solutions, expected.len() as u128).unwrap();
}

#[test]
fn long_lists_of_declared_values_never_miss() {
    let bytes = listed_bytes();
    let mut m = ModelBuilder::new();
    m.variable_in(Width::new(8).unwrap(), &singles(&bytes));
    check_listed(&m.finish(), 0, &bytes);
    for count in [70, 100, 200] {
        let values = labels(count);
        let mut m = ModelBuilder::new();
        m.variable_in(Width::new(32).unwrap(), &singles(&values));
        check_listed(&m.finish(), 0, &values);
    }
}

/// Declared values and two `inside` constraints on one variable, so that the draw is
/// from the values in all three lists.
#[test]
fn several_lists_on_one_variable_never_miss() {
    let width = Width::new(32).unwrap();
    let values = labels(200);
    let even: Vec<u64> = values.iter().copied().step_by(2).collect();
    let mut m = ModelBuilder::new();
    let x = m.variable_in(width, &singles(&values)).expr();
    let first = m.inside(x, &singles(&even));
    require(&mut m, first);
    // Ranges around every third label.
    let third: Vec<_> = values.iter().step_by(3).map(|&v| v..=v + 1).collect();
    let second = m.inside(x, &third);
    require(&mut m, second);
    let expected: Vec<u64> = values.iter().copied().step_by(6).collect();
    check_listed(&m.finish(), 2, &expected);
}

/// The list is restricted to what else narrowing knows about the variable: here its
/// low bit.
#[test]
fn a_long_list_is_restricted_to_the_narrowed_values() {
    let width = Width::new(32).unwrap();
    let values = labels(200);
    let mut m = ModelBuilder::new();
    let x = m.variable_in(width, &singles(&values)).expr();
    let one = m.constant(width, 1);
    let low = m.and(x, one);
    let odd = m.equal(low, one);
    require(&mut m, odd);
    let expected: Vec<u64> = values.iter().copied().filter(|v| v % 2 == 1).collect();
    check_listed(&m.finish(), 1, &expected);
}

/// The bytes of the long lists below: more than a set holds as ranges of their own.
fn listed_bytes() -> Vec<u64> {
    (0..100)
        .map(|half| 2 * half)
        .chain([201, 231, 255])
        .collect()
}

/// Checks every try of the one group of a model whose variables are all random and in
/// which the first `listed` variables take only [`listed_bytes`], against `solutions`,
/// which come from the lists and not from the group.
fn check_bytes(listed: usize, variables: usize, constrain: Constrain, solutions: &[Vec<u64>]) {
    let width = Width::new(8).unwrap();
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = (0..variables)
        .map(|number| {
            if number < listed {
                m.variable_in(width, &singles(&listed_bytes())).expr()
            } else {
                m.variable(width).expr()
            }
        })
        .collect();
    let constraints = constrain(&mut m, &x);
    for &constraint in &constraints {
        require(&mut m, constraint);
    }
    let model = m.finish();
    let values = vec![Value::Random; variables];
    let enabled = vec![true; constraints.len()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let groups = narrowed.groups(&model);
    let [group] = groups.as_slice() else {
        panic!("one group, not {groups:?}");
    };
    assert_eq!(group.variables, x);
    let mut buffer = vec![None; model.nodes().len()];
    let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
    let tree = walk(|decisions| {
        plan.attempt(&model, &mut buffer, decisions)
            .then(|| plan.values(&buffer).collect::<Vec<_>>())
    })
    .expect("a small tree");
    check_tree(&tree, solutions, plan.bound().expect("a small group")).unwrap();
}

#[test]
fn a_unique_of_listed_values_keeps_to_the_lists() {
    let bytes = listed_bytes();
    let solutions: Vec<_> = bytes
        .iter()
        .flat_map(|&a| {
            let others = bytes.iter().filter(move |&&b| b != a);
            others.map(move |&b| vec![a, b])
        })
        .collect();
    assert_eq!(solutions.len(), 103 * 102);
    check_bytes(2, 2, |m, x| vec![m.unique(x)], &solutions);
}

#[test]
fn a_computed_variable_keeps_to_its_list() {
    let solutions: Vec<_> = listed_bytes()
        .iter()
        .map(|&a| vec![a, (a + 255) % 256])
        .collect();
    check_bytes(
        1,
        2,
        |m, x| {
            let one = number(m, x[1], 1);
            let next = m.add(x[1], one);
            vec![m.equal(x[0], next)]
        },
        &solutions,
    );
    // Here the two halves of the listed byte are variables below 16, so that the
    // listed one has the most values and is the one computed.
    let solutions: Vec<_> = listed_bytes()
        .iter()
        .map(|&a| vec![a, a >> 4, a & 15])
        .collect();
    check_bytes(
        1,
        3,
        |m, x| {
            let [high, low] = [x[1], x[2]].map(|half| m.inside(half, &[0..=14, 15..=15]));
            let four = Width::new(4).unwrap();
            let [first, second] = [x[1], x[2]].map(|half| m.truncate(half, four));
            let joined = m.concat(first, second);
            vec![high, low, m.equal(x[0], joined)]
        },
        &solutions,
    );
}

#[test]
fn a_sum_of_listed_values_keeps_to_the_lists() {
    let bytes = listed_bytes();
    let solutions: Vec<_> = bytes
        .iter()
        .filter(|&&a| a <= 200 && bytes.contains(&(200 - a)))
        .map(|&a| vec![a, 200 - a])
        .collect();
    assert_eq!(solutions.len(), 99);
    check_bytes(
        2,
        2,
        |m, x| {
            let sum = total(m, x, 9);
            let k = number(m, sum, 200);
            vec![m.equal(sum, k)]
        },
        &solutions,
    );
}

/// Checks every try of the one group of a model whose variables are all random, and
/// returns the numbers of direct steps and of computed variables, and `U`.
fn check_small(
    width: u32,
    variables: usize,
    constrain: impl FnOnce(&mut ModelBuilder, &[Expr]) -> Vec<Expr>,
) -> (usize, usize, u128) {
    let mut m = ModelBuilder::new();
    let width = Width::new(width).unwrap();
    let x: Vec<Expr> = (0..variables).map(|_| m.variable(width).expr()).collect();
    let constraints = constrain(&mut m, &x);
    for &constraint in &constraints {
        require(&mut m, constraint);
    }
    let model = m.finish();
    let values = vec![Value::Random; variables];
    let enabled = vec![true; constraints.len()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let groups = narrowed.groups(&model);
    let [group] = groups.as_slice() else {
        panic!("one group, not {groups:?}");
    };
    assert!(check_group(&model, &narrowed, group, "small").is_some());
    let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
    (
        plan.direct(),
        plan.computed(),
        plan.bound().expect("a small group"),
    )
}

/// The number of variables that [`check_small`] finds computed, and `U`.
fn check_computed(width: u32, variables: usize, constrain: Constrain) -> (usize, u128) {
    let (_, computed, bound) = check_small(width, variables, constrain);
    (computed, bound)
}

/// Makes the constraints of a problem over some variables.
type Constrain = fn(&mut ModelBuilder, &[Expr]) -> Vec<Expr>;

#[test]
fn an_equality_computes_a_variable() {
    let (computed, bound) = check_computed(3, 3, |m, x| {
        let sum = m.add(x[0], x[1]);
        vec![m.equal(sum, x[2])]
    });
    assert_eq!((computed, bound), (1, 64));
}

#[test]
fn a_chain_of_equalities_computes_each_link() {
    let (computed, bound) = check_computed(3, 4, |m, x| {
        let sum = m.add(x[0], x[1]);
        let first = m.equal(x[2], sum);
        let flipped = m.xor(x[2], x[0]);
        vec![first, m.equal(x[3], flipped)]
    });
    assert_eq!((computed, bound), (2, 64));
}

/// `(x * factor) << shift`.
fn scaled(m: &mut ModelBuilder, x: Expr, factor: u64, shift: u64) -> Expr {
    let factor = number(m, x, factor);
    let product = m.multiply(x, factor);
    let shift = number(m, x, shift);
    m.shift_left(product, shift)
}

/// A product that is bounded where its factor's set cannot say so: the try draws the
/// product and computes the factor from it, so `U` counts the product's values and
/// those of the lost bits, not the factor's. At 8 bits `v * 12 < 200` leaves more
/// values of `v` apart than a set holds ranges.
#[test]
fn a_variable_is_computed_from_a_drawn_product() {
    // `v * 3 < 100`: every product has one `v`.
    let odd = check_computed(8, 1, |m, x| {
        let value = scaled(m, x[0], 3, 0);
        let hundred = number(m, x[0], 100);
        vec![m.less(value, hundred)]
    });
    assert_eq!(odd, (1, 100));
    // `v * 12 < 100`: 25 multiples of 4, each with four `v`.
    let even = check_computed(8, 1, |m, x| {
        let value = scaled(m, x[0], 12, 0);
        let bound = number(m, x[0], 100);
        vec![m.less(value, bound)]
    });
    assert_eq!(even, (1, 100));
    // `v * 12 < 200` leaves 200 draws of 256, which saves too little.
    let little = check_computed(8, 1, |m, x| {
        let value = scaled(m, x[0], 12, 0);
        let bound = number(m, x[0], 200);
        vec![m.less(value, bound)]
    });
    assert_eq!(little, (0, 256));
    // Above the product, a sum that not every drawn product leaves in bounds.
    let under_a_sum = check_computed(8, 1, |m, x| {
        let value = scaled(m, x[0], 12, 0);
        let five = number(m, x[0], 5);
        let sum = m.add(value, five);
        let bound = number(m, x[0], 100);
        vec![m.less(sum, bound)]
    });
    assert_eq!(under_a_sum.0, 1);
    // Below it, another operand, which is drawn: `(u + v) * 3 < 20`.
    let below = check_computed(6, 2, |m, x| {
        let sum = m.add(x[0], x[1]);
        let value = scaled(m, sum, 3, 0);
        let twenty = number(m, x[0], 20);
        vec![m.less(value, twenty)]
    });
    assert_eq!(below, (1, 20 * 64));
    // Two products of one variable: one gives it, the other is only checked.
    let two = check_computed(8, 1, |m, x| {
        let (first, second) = (scaled(m, x[0], 3, 0), scaled(m, x[0], 5, 0));
        let hundred = number(m, x[0], 100);
        vec![m.less(first, hundred), m.less(second, hundred)]
    });
    assert_eq!(two, (1, 100));
    // Drawn values that no `v` gives: of the 100 below the bound, `sext(v) * 3` is
    // each third one.
    let not_all_given = check_computed(8, 1, |m, x| {
        let wide = m.sign_extend(x[0], Width::new(16).unwrap());
        let value = scaled(m, wide, 3, 0);
        let hundred = number(m, wide, 100);
        vec![m.less(value, hundred)]
    });
    assert_eq!(not_all_given, (1, 100));
    // A draw that the other computations leave no room for: `u` comes from `v`, so
    // `v` cannot come from `u` and a drawn `(u + v) * 3`. The product is then
    // evaluated after all, and only its check holds the bound.
    let refused = check_computed(8, 2, |m, x| {
        let five = scaled(m, x[1], 5, 0);
        let one = number(m, x[0], 1);
        let from = m.add(five, one);
        let sum = m.add(x[0], x[1]);
        let value = scaled(m, sum, 3, 0);
        let hundred = number(m, x[0], 100);
        vec![m.equal(x[0], from), m.less(value, hundred)]
    });
    assert_eq!(refused, (1, 256));
    // Beside an equality that needs the drawn product and does not lead to `v`,
    // `w == (v * 3) & 127`: `w` is computed from it, and `v` from its draw.
    let beside_an_equality = check_computed(8, 2, |m, x| {
        let value = scaled(m, x[0], 3, 0);
        let low = number(m, x[0], 127);
        let low = m.and(value, low);
        let bound = number(m, x[0], 100);
        vec![m.less(value, bound), m.equal(x[1], low)]
    });
    assert_eq!(beside_an_equality, (2, 100));
}

/// Of two factors, one is drawn and the other computed from it: its lost bits are as
/// many as the drawn one has trailing zeros, so `U` counts the values of one factor
/// and those of the most trailing zeros of the product.
#[test]
fn a_factor_is_computed_from_a_drawn_one() {
    // `a * b == 8`: `a` of 64 values, and 8 choices for the 3 zeros of 8.
    let even = check_computed(6, 2, |m, x| {
        let product = m.multiply(x[0], x[1]);
        let eight = number(m, x[0], 8);
        vec![m.equal(product, eight)]
    });
    assert_eq!(even, (1, 64 * 8));
    // No bit of an odd product is lost, and an even `a` misses.
    let odd = check_computed(6, 2, |m, x| {
        let product = m.multiply(x[0], x[1]);
        let nine = number(m, x[0], 9);
        vec![m.equal(product, nine)]
    });
    assert_eq!(odd, (1, 64));
    // A drawn product that cannot be 0: 1 to 5, of which 4 has two zeros.
    let drawn = check_computed(6, 2, |m, x| {
        let product = m.multiply(x[0], x[1]);
        let zero = number(m, x[0], 0);
        let six = number(m, x[0], 6);
        vec![m.not_equal(product, zero), m.less(product, six)]
    });
    assert_eq!(drawn, (1, 64 * 5 * 4));
    // The products 1 and 8, with 3 zeros between them.
    let two = check_computed(6, 2, |m, x| {
        let product = m.multiply(x[0], x[1]);
        vec![m.inside(product, &[1..=1, 8..=8])]
    });
    assert_eq!(two, (1, 64 * 2 * 8));
    // 0 is every `b` for `a == 0`, so it says nothing of a factor.
    let nothing = check_computed(4, 2, |m, x| {
        let product = m.multiply(x[0], x[1]);
        let zero = number(m, x[0], 0);
        vec![m.equal(product, zero)]
    });
    assert_eq!(nothing, (0, 16 * 16));
    // The square of one variable has no other factor to draw.
    let square = check_computed(6, 1, |m, x| {
        let product = m.multiply(x[0], x[0]);
        let nine = number(m, x[0], 9);
        vec![m.equal(product, nine)]
    });
    assert_eq!(square.0, 0);
}

/// `h = (h + x[i]) * K`, as a hash has it, `h == 1000` at the end. Each product is a
/// start for computations, whose walk stops once its draws reach half the values of
/// every variable, so that the walks grow with the rounds and not with their square.
#[test]
fn a_long_chain_of_products_is_walked_once() {
    let cost = |rounds: usize, factor: u64| {
        let mut m = ModelBuilder::new();
        let word = Width::new(32).unwrap();
        let byte = Width::new(8).unwrap();
        let mut hash = m.variable(word).expr();
        let factor = m.constant(word, factor);
        for _ in 0..rounds {
            let next = m.variable(byte).expr();
            let next = m.zero_extend(next, word);
            let sum = m.add(hash, next);
            hash = m.multiply(sum, factor);
        }
        let thousand = m.constant(word, 1000);
        let last = m.equal(hash, thousand);
        plan_of_one(m, vec![last]).building_cost()
    };
    for factor in [16_777_619, 12] {
        let (short, long) = (cost(50, factor), cost(400, factor));
        assert!(long <= 10 * short.max(50), "{factor}: {short}, {long}");
    }
}

/// `x0 < x1 < x2 < x3` with `x2 << 1 == x0 * x1`: computing `x2` would take it out
/// of the chain, which leaves `U` larger than drawing all of it.
#[test]
fn drawn_bits_do_not_take_a_variable_out_of_a_chain_that_is_cheaper() {
    let chain = check_computed(3, 4, |m, x| {
        let one = number(m, x[0], 1);
        let shifted = m.shift_left(x[2], one);
        let product = m.multiply(x[0], x[1]);
        let mut constraints: Vec<Expr> = x.windows(2).map(|p| m.less(p[0], p[1])).collect();
        constraints.push(m.equal(shifted, product));
        constraints
    });
    assert_eq!(chain, (0, 70));
}

/// At 32 and 64 bits, where the solutions cannot be listed: `x == (v * f) << s` with
/// `x < 4 * 2^lost` has `4 * 2^lost` solutions. Every try gives another one.
#[test]
fn wide_products_give_each_solution_once() {
    for bits in [32, 64] {
        let width = Width::new(bits).unwrap();
        for (factor, shift) in [(12, 0), (3, 5), (6, 2), (width.max_value() - 7, 0)] {
            let lost = u64::trailing_zeros(factor) + shift;
            let mut m = ModelBuilder::new();
            let [v, x] = [(); 2].map(|()| m.variable(width).expr());
            let factor = number(&mut m, v, factor);
            let product = m.multiply(v, factor);
            let shift = number(&mut m, v, shift.into());
            let product = m.shift_left(product, shift);
            let equal = m.equal(product, x);
            require(&mut m, equal);
            let bound = number(&mut m, x, 4 << lost);
            let below = m.less(x, bound);
            require(&mut m, below);
            let model = m.finish();
            let values = vec![Value::Random; 2];
            let request = Request {
                values: &values,
                enabled: &[true, true],
            };
            let narrowed = narrow(&model, request).expect("there are solutions");
            let [group] = &narrowed.groups(&model)[..] else {
                panic!("one group");
            };
            let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
            let mut buffer = vec![None; model.nodes().len()];
            let tree = walk(|decisions| {
                plan.attempt(&model, &mut buffer, decisions)
                    .then(|| plan.values(&buffer).collect::<Vec<_>>())
            })
            .expect("a small tree");
            let solutions: Vec<Vec<u64>> = tree.results.keys().cloned().collect();
            assert!(solutions.iter().all(|values| model.accepts(values)));
            assert_eq!(solutions.len(), 4 << lost, "{bits} bits, {lost} lost");
            let bound = plan.bound().expect("a small group");
            assert_eq!(check_tree(&tree, &solutions, bound), Ok(()));
        }
    }
}

/// The extension above, which only drawn bits compute, beside `w == v << 1; v < 6`,
/// where they cost more than computing `w`. Both are in one group, so the plan
/// without drawn bits cannot help with the second alone.
#[test]
fn a_variable_is_computed_with_drawn_bits_only_where_that_lowers_u() {
    let both = check_computed(3, 5, |m, x| {
        let wide = Width::new(6).unwrap();
        let [a, b, c] = [x[0], x[1], x[2]].map(|x| m.sign_extend(x, wide));
        let value = scaled(m, c, 2, 0);
        let product = m.multiply(a, b);
        let twice = scaled(m, x[4], 1, 1);
        let six = number(m, x[4], 6);
        let one = number(m, x[0], 1);
        let link = m.add(x[0], x[4]);
        vec![
            m.equal(product, value),
            m.equal(x[3], twice),
            m.less(x[4], six),
            m.not_equal(link, one),
        ]
    });
    // `x` and `y`, the lost bit of `z`, and `v`.
    assert_eq!(both, (2, 8 * 8 * 2 * 6));
}

/// The bits that a path loses are drawn from those that the operand has: `v` of
/// `v * (3 << 8) == 5 * (3 << 8); v < 2^12` is 5 and four drawn bits.
#[test]
fn lost_bits_are_drawn_within_the_bound_of_the_operand() {
    let bounded = check_computed(16, 1, |m, x| {
        let factor = number(m, x[0], 3 << 8);
        let product = m.multiply(x[0], factor);
        let value = number(m, x[0], 5 * (3 << 8));
        let top = number(m, x[0], 1 << 12);
        vec![m.equal(product, value), m.less(x[0], top)]
    });
    assert_eq!(bounded, (1, 16));
}

/// A product by `odd * 2^k` and a shift by `k` lose the top `k` bits of the operand,
/// which a try draws. `U` is the number of solutions in each case.
#[test]
fn a_variable_behind_an_even_factor_is_computed_up_to_its_top_bits() {
    // `w == v * 12; w < 8`: `w` is 0 or 4, each with four `v`.
    let product = check_computed(4, 2, |m, x| {
        let value = scaled(m, x[0], 12, 0);
        let eight = number(m, x[0], 8);
        vec![m.equal(x[1], value), m.less(x[1], eight)]
    });
    assert_eq!(product, (1, 2 * 4));
    // `w == (v * 3) << 1; w < 6`: three `w`, each with two `v`.
    let shifted = check_computed(4, 2, |m, x| {
        let value = scaled(m, x[0], 3, 1);
        let six = number(m, x[0], 6);
        vec![m.equal(x[1], value), m.less(x[1], six)]
    });
    assert_eq!(shifted, (1, 3 * 2));
    // Narrowing alone leaves the two values of one that is a constant, 6 and 14.
    let constant = check_computed(4, 1, |m, x| {
        let value = scaled(m, x[0], 6, 0);
        let four = number(m, x[0], 4);
        vec![m.equal(value, four)]
    });
    assert_eq!(constant, (0, 2));
    // With a sum on the way.
    let added = check_computed(4, 2, |m, x| {
        let value = scaled(m, x[0], 4, 0);
        let five = number(m, x[0], 5);
        let sum = m.add(value, five);
        let eight = number(m, x[0], 8);
        vec![m.equal(x[1], sum), m.less(x[1], eight)]
    });
    assert_eq!(added, (1, 2 * 4));
    // `x * y == sext(z) * 2` with `x` and `y` extended too: `sext(z)` has both signs,
    // so the lost bit has two values, and only one of them is an extension.
    let extended = check_computed(3, 3, |m, x| {
        let wide = Width::new(6).unwrap();
        let [a, b, c] = [x[0], x[1], x[2]].map(|x| m.sign_extend(x, wide));
        let value = scaled(m, c, 2, 0);
        let product = m.multiply(a, b);
        vec![m.equal(product, value)]
    });
    assert_eq!(extended, (1, 8 * 8 * 2));
    // Computing `v` of `w == v << 2; v < 80` would take `w`'s 64 values and a draw of
    // two bits. Computing `w`, which loses nothing, leaves the 80 values of `v`.
    let other = check_computed(8, 2, |m, x| {
        let value = scaled(m, x[1], 1, 2);
        let eighty = number(m, x[1], 80);
        vec![m.equal(x[0], value), m.less(x[1], eighty)]
    });
    assert_eq!(other, (1, 80));
}

#[test]
fn operators_on_the_way_to_a_variable_are_inverted() {
    let (computed, bound) = check_computed(3, 3, |m, x| {
        let three = m.constant(Width::new(3).unwrap(), 3);
        let product = m.multiply(x[0], three);
        let not = m.not(product);
        let difference = m.subtract(x[1], not);
        vec![m.equal(difference, x[2])]
    });
    assert_eq!((computed, bound), (1, 64));
}

/// The difference does not always fit the computed variable below the extension, and the
/// parts of a concatenation come from its two ends.
#[test]
fn a_value_that_does_not_fit_misses() {
    let (computed, bound) = check_computed(3, 3, |m, x| {
        let wide = Width::new(4).unwrap();
        let [a, b, c] = [x[0], x[1], x[2]].map(|x| m.zero_extend(x, wide));
        let difference = m.subtract(b, c);
        vec![m.equal(a, difference)]
    });
    // 36 of the 64 choices are solutions; the others miss.
    assert_eq!((computed, bound), (1, 64));
    let (computed, bound) = check_computed(3, 3, |m, x| {
        let both = m.concat(x[0], x[1]);
        let wide = m.zero_extend(x[2], m.width(both));
        let five = m.constant(m.width(both), 5);
        let sum = m.add(wide, five);
        vec![m.equal(both, sum)]
    });
    // Narrowing leaves two values of the high part, and a part with eight is computed.
    assert_eq!((computed, bound), (1, 16));
}

/// `x + x + y` determines `y` and not `x`, and `2 * x` nothing.
#[test]
fn a_repeated_term_is_not_computed() {
    let (computed, bound) = check_computed(3, 3, |m, x| {
        let sum = m.sum(Width::new(3).unwrap(), &[x[0], x[0], x[1]]);
        vec![m.equal(sum, x[2])]
    });
    assert_eq!((computed, bound), (1, 64));
    let (computed, _) = check_computed(3, 1, |m, x| {
        let two = m.constant(Width::new(3).unwrap(), 2);
        let product = m.multiply(x[0], two);
        let four = m.constant(Width::new(3).unwrap(), 4);
        vec![m.equal(product, four)]
    });
    assert_eq!(computed, 0);
}

/// Computing `x` from the first equality and `y` from the second would need each for
/// the other.
#[test]
fn equalities_that_share_variables_compute_no_cycle() {
    let (computed, _) = check_computed(3, 3, |m, x| {
        let first = m.add(x[0], x[1]);
        let second = m.xor(x[0], x[1]);
        vec![m.equal(first, x[2]), m.equal(second, x[2])]
    });
    assert!(computed >= 1);
    let (computed, _) = check_computed(3, 2, |m, x| {
        let one = m.constant(Width::new(3).unwrap(), 1);
        let next = m.add(x[0], one);
        let flipped = m.xor(x[0], one);
        vec![m.equal(next, x[1]), m.equal(flipped, x[1])]
    });
    assert_eq!(computed, 1);
}

/// A `?:` with a condition that is not known determines no operand.
#[test]
fn an_unknown_condition_computes_nothing() {
    let (computed, _) = check_computed(3, 3, |m, x| {
        let zero = number(m, x[2], 0);
        let condition = m.equal(x[2], zero);
        let chosen = m.select(condition, x[0], x[1]);
        let three = number(m, x[0], 3);
        vec![m.equal(chosen, three)]
    });
    assert_eq!(computed, 0);
}

/// An equality that does not have to hold determines nothing.
#[test]
fn an_undecided_equality_computes_nothing() {
    for implication in [false, true] {
        let constrain: Constrain = if implication {
            |m, x| {
                let sum = m.add(x[0], x[1]);
                let equal = m.equal(sum, x[2]);
                let less = m.less(x[0], x[1]);
                vec![m.implies(less, equal)]
            }
        } else {
            |m, x| {
                let sum = m.add(x[0], x[1]);
                let equal = m.equal(sum, x[2]);
                let less = m.less(x[0], x[1]);
                vec![m.logical_or(less, equal)]
            }
        };
        let (computed, bound) = check_computed(3, 3, constrain);
        assert_eq!((computed, bound), (0, 512));
    }
}

/// The sum of `terms`, extended to `width` bits so that it cannot wrap.
fn total(m: &mut ModelBuilder, terms: &[Expr], width: u32) -> Expr {
    let width = Width::new(width).unwrap();
    let wide: Vec<Expr> = terms.iter().map(|&x| m.zero_extend(x, width)).collect();
    m.sum(width, &wide)
}

fn number(m: &mut ModelBuilder, like: Expr, value: u64) -> Expr {
    m.constant(m.width(like), value)
}

#[test]
fn unique_values_from_one_set_never_miss() {
    let all_differ = check_small(3, 4, |m, x| vec![m.unique(x)]);
    assert_eq!(all_differ, (1, 0, 8 * 7 * 6 * 5));
    let sparse = check_small(3, 3, |m, x| {
        let mut constraints: Vec<Expr> = x
            .iter()
            .map(|&x| m.inside(x, &[0..=0, 2..=2, 5..=5, 7..=7]))
            .collect();
        constraints.push(m.unique(x));
        constraints
    });
    assert_eq!(sparse, (1, 0, 4 * 3 * 2));
}

/// Sets inside one another, sets that overlap in part and a disjoint one.
#[test]
fn unique_values_from_uneven_sets_are_equally_likely() {
    let nested = check_small(3, 4, |m, x| {
        let low = m.inside(x[0], std::slice::from_ref(&(0..=1)));
        let shifted = m.inside(x[1], std::slice::from_ref(&(1..=2)));
        let wide = m.inside(x[2], std::slice::from_ref(&(0..=3)));
        let apart = m.inside(x[3], std::slice::from_ref(&(5..=6)));
        vec![low, shifted, wide, apart, m.unique(x)]
    });
    // The wide set holds two of the others, which leaves it 2 choices.
    assert_eq!((nested.0, nested.1), (1, 0));
    assert!(nested.2 <= 2 * 2 * 2 * 2, "U is {}", nested.2);
    let chain = check_small(3, 3, |m, x| {
        let first = m.inside(x[0], std::slice::from_ref(&(0..=2)));
        let second = m.inside(x[1], std::slice::from_ref(&(0..=3)));
        let third = m.inside(x[2], std::slice::from_ref(&(0..=4)));
        vec![first, second, third, m.unique(x)]
    });
    assert_eq!((chain.0, chain.1), (1, 0));
    assert_eq!(chain.2, 3 * 3 * 3);
}

#[test]
fn unique_beside_other_constraints() {
    let ordered = check_small(2, 3, |m, x| vec![m.unique(x), m.less(x[0], x[1])]);
    // Narrowing takes a value from each of the ordered two.
    assert_eq!(ordered, (1, 0, 3 * 3 * 2));
    // The equality computes `a`, and `unique` draws the three others.
    let equality = check_small(2, 4, |m, x| {
        let one = number(m, x[1], 1);
        let next = m.add(x[1], one);
        vec![m.unique(x), m.equal(x[0], next)]
    });
    assert_eq!(equality, (1, 1, 4 * 3 * 2));
    // One step draws both, and `U` is the number of solutions: the shared variable
    // and three others, then two that differ from it and from each other.
    let overlapping = check_small(2, 6, |m, x| vec![m.unique(&x[..3]), m.unique(&x[2..])]);
    assert_eq!(overlapping, (1, 0, 4 * 3 * 2 * 3 * 2));
    // An operand that is not a variable stays a check.
    let expression = check_small(2, 4, |m, x| {
        let one = number(m, x[1], 1);
        let next = m.add(x[1], one);
        vec![m.unique(&[x[0], next, x[2], x[3]])]
    });
    assert_eq!(expression, (1, 0, 4 * 3 * 2 * 4));
    // Three of 8 values collide seldom enough to be left to the check.
    let seldom = check_small(3, 3, |m, x| {
        let low = number(m, x[0], 6);
        vec![m.unique(x), m.less(x[0], low)]
    });
    assert_eq!(seldom.0, 0);
}

/// `x[first] != x[next]` for each of `pairs`.
fn unequal(m: &mut ModelBuilder, x: &[Expr], pairs: &[(usize, usize)]) -> Vec<Expr> {
    let pair = |&(first, next): &(usize, usize)| m.not_equal(x[first], x[next]);
    pairs.iter().map(pair).collect()
}

/// Each two of the variables `of` differ.
fn each_two(of: &[usize]) -> Vec<(usize, usize)> {
    let after = |(at, &first): (usize, &usize)| of[at + 1..].iter().map(move |&next| (first, next));
    of.iter().enumerate().flat_map(after).collect()
}

/// `x[i] < bound` for each.
fn below(m: &mut ModelBuilder, x: &[Expr], bound: u64) -> Vec<Expr> {
    let bound = number(m, x[0], bound);
    x.iter().map(|&each| m.less(each, bound)).collect()
}

const PATH: [(usize, usize); 3] = [(0, 1), (1, 2), (2, 3)];

/// Every try of a plan that draws along `!=` gives each solution with the
/// probability `1 / U`; `check_small` walks them all. `U` is the number of
/// solutions, so no try misses, where the circles of the graph all have shortcuts.
#[test]
fn values_that_differ_are_drawn_along_the_graph() {
    let apart = |variables, bound, pairs: &[(usize, usize)]| {
        check_small(3, variables, |m, x| {
            let mut all = below(m, x, bound);
            all.extend(unequal(m, x, pairs));
            all
        })
    };
    assert_eq!(apart(4, 3, &PATH), (1, 0, 3 * 2 * 2 * 2));
    // A star and a tree.
    assert_eq!(
        apart(4, 3, &[(0, 1), (0, 2), (0, 3)]),
        (1, 0, 3 * 2 * 2 * 2)
    );
    // A circle of four has 18 solutions: the last variable has one or two values
    // left, as its two neighbors may be alike.
    let circle = apart(4, 3, &[(0, 1), (1, 2), (2, 3), (3, 0)]);
    assert_eq!(circle, (1, 0, 3 * 2 * 2 * 2));
    // Every two differ, which is what `unique` says.
    assert_eq!(apart(3, 4, &each_two(&[0, 1, 2])), (1, 0, 4 * 3 * 2));
    // The rows and columns of a 3 x 3 square, which has 12 solutions.
    let lines = [
        [0, 1, 2],
        [3, 4, 5],
        [6, 7, 8],
        [0, 3, 6],
        [1, 4, 7],
        [2, 5, 8],
    ];
    let square: Vec<_> = lines.iter().flat_map(|line| each_two(line)).collect();
    let (direct, _, bound) = apart(9, 3, &square);
    assert!(
        direct == 1 && (12..=24).contains(&bound),
        "{direct} {bound}"
    );
    // Two `unique`s with a variable in common, and the same with one as pairs.
    let written = check_small(2, 5, |m, x| vec![m.unique(&x[..3]), m.unique(&x[2..])]);
    assert_eq!(written, (1, 0, 4 * 3 * 2 * 3 * 2));
    let mixed = check_small(2, 5, |m, x| {
        let mut all = vec![m.unique(&x[..3])];
        all.extend(unequal(m, x, &each_two(&[2, 3, 4])));
        all
    });
    assert_eq!(mixed, written);
}

#[test]
fn values_that_differ_keep_to_their_sets() {
    // Sets with holes, none like another.
    let holes = check_small(3, 4, |m, x| {
        let lists = [
            vec![2..=2, 6..=6],
            vec![0..=0, 2..=2, 6..=6],
            vec![0..=0, 2..=3, 6..=7],
            vec![1..=1, 7..=7],
        ];
        let mut all: Vec<Expr> = x.iter().zip(lists).map(|(&x, l)| m.inside(x, &l)).collect();
        all.extend(unequal(m, x, &[(0, 1), (1, 2), (2, 0), (2, 3)]));
        all
    });
    assert_eq!(holes.0, 1);
    // Numbers of an enumeration.
    let mut m = ModelBuilder::new();
    let width = Width::new(8).unwrap();
    let labels = singles(&[3, 40, 41, 200]);
    let x: Vec<Expr> = (0..3)
        .map(|_| m.variable_in(width, &labels).expr())
        .collect();
    for constraint in unequal(&mut m, &x, &each_two(&[0, 1, 2])) {
        require(&mut m, constraint);
    }
    let model = m.finish();
    let request = Request {
        values: &[Value::Random; 3],
        enabled: &[true; 3],
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let [group] = &narrowed.groups(&model)[..] else {
        panic!("one group");
    };
    assert!(check_group(&model, &narrowed, group, "labels").is_some());
    let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
    assert_eq!((plan.direct(), plan.bound()), (1, Some(4 * 3 * 2)));
    // The step gives values that differ, so no try checks that.
    assert_eq!(plan.checks(), 0);
    // Each variable within one of its place, with `unique`: 8 solutions. The end of
    // the last window has room for one value once the four before it have theirs.
    let windows = check_small(3, 5, |m, x| {
        let window = |(at, &x): (usize, &Expr)| {
            let at = at as u64;
            let around = at.saturating_sub(1)..=(at + 1).min(4);
            m.inside(x, std::slice::from_ref(&around))
        };
        let mut all: Vec<Expr> = x.iter().enumerate().map(window).collect();
        all.push(m.unique(x));
        all
    });
    assert_eq!(windows, (1, 0, 16));
    // A variable that the call gives, between two that differ from it.
    let given = check_ordered(4, Some(1), |m, x| {
        let mut all = below(m, x, 4);
        all.extend(unequal(m, x, &each_two(&[0, 1, 2, 3])));
        all
    });
    assert_eq!(given, 1);
}

/// A `unique` of 8-bit variables with these lists, each tried in full.
fn unique_of_lists(lists: &[Vec<u64>]) -> Vec<(u128, usize)> {
    let width = Width::new(8).unwrap();
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = lists
        .iter()
        .map(|list| m.variable_in(width, &singles(list)).expr())
        .collect();
    let unique = m.unique(&x);
    require(&mut m, unique);
    let model = m.finish();
    let values = vec![Value::Random; lists.len()];
    let request = Request {
        values: &values,
        enabled: &[true],
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let groups = narrowed.groups(&model);
    let checked = groups.iter().map(|group| {
        assert!(check_group(&model, &narrowed, group, "lists").is_some());
        let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
        (plan.bound().expect("a small group"), plan.direct())
    });
    checked.collect()
}

/// What the sets before a variable are certain to have taken of its set, on sets
/// that are no ranges or reach above it, and on lists too long for one set: a count
/// too high loses solutions, which `check_group` finds.
#[test]
fn a_unique_counts_only_what_is_certain_to_be_taken() {
    // Numbers between them are not in the third set.
    unique_of_lists(&[vec![0, 2], vec![0, 2], vec![1, 3]]);
    // Two smaller sets, drawn first, end above the third.
    unique_of_lists(&[vec![0, 7], vec![0, 7], vec![1, 2, 3]]);
    // A list too long for one set has several: here the first 64 numbers of the
    // second list are in the first list, and the rest are not.
    let all = Set::full(Width::new(8).unwrap());
    let listed = |numbers: Vec<u64>| {
        let ranges: Vec<Range> = numbers.into_iter().map(Range::single).collect();
        super::parts(&all, Some(&ranges))
    };
    let first: Vec<u64> = listed_bytes();
    let mut second: Vec<u64> = (0..64).map(|half| 2 * half).collect();
    second.extend([129, 131]);
    let (outer, inner) = (listed(first), listed(second));
    assert_eq!(at_least_taken(&outer, [&inner].into_iter()), 0);
}

/// A comparison is checked unless one step draws both of its variables, and no
/// variable that is computed is drawn along the graph.
#[test]
fn only_a_step_that_draws_both_variables_stands_for_a_comparison() {
    // Each `unique` has its step; the pair between them would save too little to
    // draw all six along the graph.
    let across = check_small(2, 6, |m, x| {
        let mut all = vec![m.unique(&x[..3]), m.unique(&x[3..])];
        all.extend(unequal(m, x, &[(2, 3)]));
        all
    });
    assert_eq!(across, (2, 0, (4 * 3 * 2) * (4 * 3 * 2)));
    let computed = check_small(2, 4, |m, x| {
        let one = number(m, x[2], 1);
        let next = m.add(x[2], one);
        let mut all = below(m, x, 3);
        all.push(m.equal(x[1], next));
        all.extend(unequal(m, x, &[(0, 1), (0, 2), (0, 3)]));
        all
    });
    assert_eq!(computed.1, 1, "{computed:?}");
}

/// A step along the graph is taken only if it at least halves `U`.
#[test]
fn the_step_along_the_graph_has_to_save_half_of_the_tries() {
    // A path of five over 8 values has 8 * 7^4 ways, more than half of 8^5.
    let path = check_small(3, 5, |m, x| {
        unequal(m, x, &[(0, 1), (1, 2), (2, 3), (3, 4)])
    });
    assert_eq!(path, (0, 0, 8 * 8 * 8 * 8 * 8));
}

/// The plan of the one group of a model whose variables are all random.
fn plan_of_one(mut m: ModelBuilder, constraints: Vec<Expr>) -> Plan {
    let count = constraints.len();
    for constraint in constraints {
        require(&mut m, constraint);
    }
    let model = m.finish();
    let values = vec![Value::Random; model.variables().len()];
    let request = Request {
        values: &values,
        enabled: &vec![true; count],
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let groups = narrowed.groups(&model);
    let [group] = groups.as_slice() else {
        panic!("one group");
    };
    Plan::new(&model, &narrowed, group).expect("values to draw")
}

/// A `unique` of wide variables stays out of the graph of a small one that shares
/// a variable with it: its own check stands for it.
#[test]
fn wide_sets_stay_out_of_the_graph() {
    let mut m = ModelBuilder::new();
    let width = Width::new(8).unwrap();
    let wide: Vec<Expr> = (0..8).map(|_| m.variable(width).expr()).collect();
    let small: Vec<Expr> = (0..3).map(|_| m.variable(width).expr()).collect();
    let mut all = below(&mut m, &small, 4);
    all.extend(below(&mut m, &wide[..1], 4));
    all.push(m.unique(&wide));
    all.push(m.unique(&[small[0], small[1], small[2], wide[0]]));
    let plan = plan_of_one(m, all);
    // The small one draws its four, and the seven others are drawn apart. No graph
    // is built: making the plan takes no more than making that step.
    assert_eq!(plan.direct(), 1);
    assert_eq!(plan.bound(), Some(4 * 3 * 2 * 256u128.pow(7)));
    assert_eq!(plan.building_cost(), 3);
    // Nor where pairs join the small ones, which would take the wide `unique` into
    // their step.
    let mut m = ModelBuilder::new();
    let wide: Vec<Expr> = (0..8).map(|_| m.variable(width).expr()).collect();
    let small: Vec<Expr> = (0..3).map(|_| m.variable(width).expr()).collect();
    let mut all = below(&mut m, &small, 4);
    all.extend(below(&mut m, &wide[..1], 4));
    all.push(m.unique(&wide));
    all.extend(small.iter().map(|&each| m.not_equal(each, wide[0])));
    let plan = plan_of_one(m, all);
    assert_eq!(plan.direct(), 1);
    assert_eq!(plan.bound(), Some(4 * 3 * 3 * 3 * 256u128.pow(7)));
}

/// The work of a try and of making the step grow with what the step reads, also
/// where the graph is built and not used.
#[test]
fn the_work_of_the_graph_is_counted() {
    let width = Width::new(8).unwrap();
    let chain = |length: usize, values: u64| {
        let mut m = ModelBuilder::new();
        let x: Vec<Expr> = (0..length).map(|_| m.variable(width).expr()).collect();
        let mut all = below(&mut m, &x, values);
        all.extend(links(&mut m, &x, ModelBuilder::not_equal));
        plan_of_one(m, all)
    };
    // 64 variables and their 63 neighbors before them.
    let taken = chain(64, 4);
    assert_eq!(taken.direct(), 1);
    assert!(taken.cost() > (64 + 63) / 16, "{}", taken.cost());
    assert!(taken.building_cost() >= 63 / 2, "{}", taken.building_cost());
    // Five over 8 values save too little: no step, but the graph was built.
    let left = chain(5, 8);
    assert_eq!(left.direct(), 0);
    assert!(left.building_cost() >= 4, "{}", left.building_cost());
}

/// Only sets without a common value make two variables differ on their own, and a
/// variable joins a clique only if it differs from each of its members.
#[test]
fn a_clique_holds_only_variables_that_differ() {
    // The sets of `a` and `b` share their end.
    check_small(2, 3, |m, x| {
        let sets = [1..=2, 0..=1, 0..=2];
        let mut all: Vec<Expr> = x
            .iter()
            .zip(&sets)
            .map(|(&x, set)| m.inside(x, std::slice::from_ref(set)))
            .collect();
        all.extend(unequal(m, x, &[(0, 2), (1, 2)]));
        all
    });
    // The last differs from the fourth, which differs from the first of the three,
    // and may have its value.
    let tail = check_small(2, 5, |m, x| {
        let mut all = below(m, x, 3);
        all.push(m.unique(&x[..3]));
        all.extend(unequal(m, x, &[(0, 3), (3, 4)]));
        all
    });
    assert_eq!(tail, (1, 0, 3 * 2 * 2 * 2));
}

/// Windows give one `U` in whatever order their variables are declared, and as
/// pairs, of which narrowing settles those whose sets have no value in common.
#[test]
fn windows_are_drawn_alike_however_they_are_written() {
    let windows = |descending: bool, pairs: bool| {
        check_small(3, 8, |m, x| {
            let mut all: Vec<Expr> = (0..8)
                .map(|at| {
                    let place = if descending { 7 - at } else { at } as u64;
                    let around = place.saturating_sub(2)..=(place + 2).min(7);
                    m.inside(x[at], std::slice::from_ref(&around))
                })
                .collect();
            if pairs {
                all.extend(unequal(m, x, &each_two(&[0, 1, 2, 3, 4, 5, 6, 7])));
            } else {
                all.push(m.unique(x));
            }
            all
        })
    };
    let written = windows(false, false);
    assert_eq!(windows(true, false), written);
    assert_eq!(windows(false, true), written);
    assert_eq!(windows(true, true), written);
}

#[test]
fn a_pair_counts_wherever_it_comes_from() {
    // The guard is decided by narrowing.
    let guarded = check_small(2, 4, |m, x| {
        let mut all = below(m, &x[..3], 3);
        let one = number(m, x[3], 1);
        let on = m.equal(x[3], one);
        all.push(on);
        for pair in unequal(m, x, &each_two(&[0, 1, 2])) {
            all.push(m.implies(on, pair));
        }
        all
    });
    assert_eq!(guarded, (1, 0, 3 * 2));
    // With a guard that stays open, the pair under it is no edge: along the two
    // others, 3, 2 and 2 choices, and 4 for the guard.
    let open = check_small(2, 4, |m, x| {
        let mut all = below(m, &x[..3], 3);
        let one = number(m, x[3], 1);
        let on = m.equal(x[3], one);
        all.extend(unequal(m, x, &[(0, 1), (1, 2)]));
        for pair in unequal(m, x, &[(0, 2)]) {
            all.push(m.implies(on, pair));
        }
        all
    });
    assert_eq!(open, (1, 0, 3 * 2 * 2 * 4));
    // `!=` of expressions is left to its check, beside a pair of variables.
    let expression = check_small(2, 3, |m, x| {
        let one = number(m, x[0], 1);
        let next = m.add(x[1], one);
        let mut all = below(m, &x[1..], 2);
        all.push(m.not_equal(x[0], next));
        all.extend(unequal(m, x, &[(1, 2)]));
        all
    });
    assert_eq!(expression, (1, 0, 4 * 2));
}

/// The `unique` of three is drawn on its own, smallest set first: 3 choices, then 4
/// of the 5 members, then 5 of the 7. Along the graph, where the pair joins the
/// fourth variable, `U` would be larger.
#[test]
fn the_step_along_the_graph_is_taken_only_if_it_lowers_u() {
    let (direct, _, bound) = check_small(3, 4, |m, x| {
        let lists = [
            vec![1..=1, 4..=4, 7..=7],
            vec![3..=3, 4..=4, 6..=6],
            vec![1..=1, 2..=7],
            vec![1..=1, 3..=5, 7..=7],
        ];
        let mut all: Vec<Expr> = x.iter().zip(lists).map(|(&x, l)| m.inside(x, &l)).collect();
        all.push(m.not_equal(x[1], x[2]));
        all.push(m.unique(&[x[0], x[3]]));
        all.push(m.unique(&[x[0], x[2], x[3]]));
        all
    });
    assert_eq!((direct, bound), (1, 3 * 4 * 5 * 3));
}

#[test]
fn values_that_differ_beside_other_constraints() {
    let sum = check_small(2, 4, |m, x| {
        let six = number(m, x[0], 1);
        let added = total(m, &x[..3], 2);
        let mut all = vec![m.equal(added, six)];
        all.extend(below(m, x, 3));
        all.extend(unequal(m, x, &[(0, 1), (1, 3), (3, 2)]));
        all
    });
    assert!(sum.0 >= 1, "{sum:?}");
    let computed = check_small(2, 4, |m, x| {
        let one = number(m, x[1], 1);
        let next = m.add(x[1], one);
        let mut all = vec![m.equal(x[0], next)];
        all.extend(below(m, &x[1..], 3));
        all.extend(unequal(m, x, &[(0, 2), (2, 3), (3, 1)]));
        all
    });
    assert_eq!((computed.0, computed.1), (1, 1), "{computed:?}");
    // A chain says that its neighbors differ, and draws them: nothing counts them
    // again.
    let chain = check_small(3, 3, |m, x| {
        let mut all = links(m, x, ModelBuilder::less);
        all.extend(unequal(m, x, &each_two(&[0, 1, 2])));
        all
    });
    assert_eq!(chain, (1, 0, 56));
    // With the chain, the two others would be drawn without regard to it, and `U`
    // would be above that of drawing all five apart: 3 for each of the chain's
    // variables within their narrowed bounds, then what is left.
    let both = check_small(3, 5, |m, x| {
        let mut all = below(m, x, 5);
        all.extend(links(m, &x[..3], ModelBuilder::less));
        all.extend(unequal(m, x, &each_two(&[0, 1, 2, 3, 4])));
        all
    });
    assert_eq!(both, (1, 0, 3 * 3 * 3 * 2));
    // Pairs of many values collide seldom enough to be left to their checks, and a
    // value that is ruled out is no pair.
    let seldom = check_small(3, 4, |m, x| {
        let five = number(m, x[0], 5);
        let mut all = vec![m.not_equal(x[0], five)];
        let sum = m.add(x[1], x[2]);
        all.push(m.less(x[0], sum));
        all.extend(unequal(m, x, &[(0, 1), (2, 3)]));
        all
    });
    assert_eq!(seldom.0, 0);
}

/// Cutting 20 into three parts has `C(22, 2)` ways, fewer than the `16 * 16` draws of
/// two terms.
#[test]
fn a_sum_with_a_total_is_cut() {
    let (direct, computed, bound) = check_small(4, 3, |m, x| {
        let sum = total(m, x, 8);
        let twenty = number(m, sum, 20);
        vec![m.equal(sum, twenty)]
    });
    assert_eq!((direct, computed, bound), (1, 0, 22 * 21 / 2));
}

#[test]
fn sums_in_ranges_are_equally_likely() {
    let below = check_small(4, 3, |m, x| {
        let sum = total(m, x, 8);
        let ten = number(m, sum, 10);
        vec![m.less(sum, ten)]
    });
    // The triples with sum at most 9.
    assert_eq!(below, (1, 0, 220));
    check_small(3, 3, |m, x| {
        let sum = total(m, x, 6);
        vec![m.inside(sum, &[3..=3, 9..=10])]
    });
    // A constant term, and terms with known bits, which are left to checks.
    check_small(3, 4, |m, x| {
        let mut terms = x.to_vec();
        terms.push(number(m, x[0], 3));
        let sum = total(m, &terms, 8);
        let eleven = number(m, sum, 11);
        let one = number(m, x[0], 1);
        let low = m.and(x[0], one);
        vec![m.equal(sum, eleven), m.equal(low, one)]
    });
}

#[test]
fn a_sum_combines_with_unique() {
    let both = check_small(4, 6, |m, x| {
        let sum = total(m, &x[..3], 8);
        let nine = number(m, sum, 9);
        let mut all = vec![m.equal(sum, nine), m.unique(&x[2..])];
        for &small in &x[3..] {
            all.push(m.inside(small, std::slice::from_ref(&(0..=3))));
        }
        all
    });
    assert_eq!((both.0, both.1), (2, 0));
}

/// A sum that can wrap has several totals for one value of the node.
#[test]
fn a_sum_that_can_wrap_is_drawn_exactly() {
    check_small(3, 3, |m, x| {
        let sum = m.sum(m.width(x[0]), x);
        let three = number(m, x[0], 3);
        vec![m.less(sum, three)]
    });
}

/// A total in the middle of the values has more ways to cut than there are draws of
/// all terms but one, which is then computed.
#[test]
fn a_sum_that_cutting_would_not_narrow_is_computed() {
    let (direct, computed, bound) = check_small(4, 3, |m, x| {
        let sum = total(m, x, 8);
        let k = number(m, sum, 22);
        vec![m.equal(sum, k)]
    });
    assert_eq!((direct, computed, bound), (0, 1, 16 * 16));
}

/// The plan for the one group of `constraints` over variables of these widths.
fn plan_of(widths: &[u32], constrain: Constrain) -> Plan {
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = widths
        .iter()
        .map(|&width| m.variable(Width::new(width).unwrap()).expr())
        .collect();
    let constraints = constrain(&mut m, &x);
    for &constraint in &constraints {
        let block = m.block();
        m.constraint(block, constraint);
    }
    let model = m.finish();
    let request = Request {
        values: &vec![Value::Random; widths.len()],
        enabled: &vec![true; constraints.len()],
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let groups = narrowed.groups(&model);
    let [group] = groups.as_slice() else {
        panic!("one group, not {groups:?}");
    };
    Plan::new(&model, &narrowed, group).expect("values to draw")
}

/// Cutting the sum would take the variables that the equalities compute, which then
/// hold only by chance.
#[test]
fn a_sum_is_cut_only_if_the_whole_plan_gains() {
    let chain = plan_of(&[8, 8, 8], |m, x| {
        let sum = total(m, x, 16);
        let limit = number(m, sum, 100);
        let mut all = vec![m.less_equal(sum, limit)];
        for pair in x.windows(2) {
            let one = number(m, pair[0], 1);
            let next = m.add(pair[0], one);
            all.push(m.equal(pair[1], next));
        }
        all
    });
    assert_eq!((chain.direct(), chain.computed()), (0, 2));
    assert!(chain.bound() <= Some(256), "{:?}", chain.bound());
    let pairs = plan_of(&[8; 4], |m, x| {
        let sum = total(m, x, 16);
        let k = number(m, sum, 200);
        vec![m.equal(sum, k), m.equal(x[0], x[1]), m.equal(x[2], x[3])]
    });
    assert!(pairs.bound() <= Some(1 << 16), "{:?}", pairs.bound());
}

/// The 8-bit variable is drawn and the 32-bit one computed, though the latter is in a
/// `unique`.
#[test]
fn the_variable_with_the_most_values_is_computed_from_a_unique_too() {
    let plan = plan_of(&[32, 32, 8, 8], |m, x| {
        let factor = number(m, x[0], 0x0101_0101);
        let mut all = vec![m.unique(&x[..2])];
        for j in 0..2 {
            let wide = m.zero_extend(x[j + 2], m.width(x[j]));
            let product = m.multiply(wide, factor);
            all.push(m.equal(x[j], product));
        }
        all
    });
    assert_eq!((plan.computed(), plan.bound()), (2, Some(1 << 16)));
}

/// Many words hardly ever collide, so they are drawn apart; a few are taken from what
/// is left.
#[test]
fn a_large_unique_that_saves_no_tries_is_left_to_the_check() {
    let many = plan_of(&[32; 100], |m, x| vec![m.unique(x)]);
    assert_eq!(many.direct(), 0);
    let tight = plan_of(&[5; 30], |m, x| vec![m.unique(x)]);
    assert_eq!(tight.direct(), 1);
}

/// Twenty terms of 32 bits with a total of 1000: 1019 choose 19 ways, about 2^133,
/// which no integer type holds.
#[test]
fn a_sum_with_more_ways_than_a_number_holds_is_cut() {
    let width = Width::new(32).unwrap();
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = (0..20).map(|_| m.variable(width).expr()).collect();
    let sum = total(&mut m, &x, 40);
    let k = number(&mut m, sum, 1000);
    let equal = m.equal(sum, k);
    require(&mut m, equal);
    let model = m.finish();
    let request = Request {
        values: &[Value::Random; 20],
        enabled: &[true],
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let groups = narrowed.groups(&model);
    let mut buffer = vec![None; model.nodes().len()];
    let plan = Plan::new(&model, &narrowed, &groups[0]).expect("values to draw");
    assert_eq!((plan.direct(), plan.bound()), (1, None));
    let mut state = 1u64;
    let mut source = move || {
        state = state.wrapping_add(0x9e37_79b9_7f4a_7c15);
        let mixed = (state ^ (state >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
        (mixed ^ (mixed >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb)
    };
    let mut choose = Uniform::new(&mut source);
    let mut sums = [0u64; 20];
    for _ in 0..200 {
        // Every part fits, as none is above the total.
        assert!(plan.attempt(&model, &mut buffer, &mut choose));
        assert_eq!(plan.values(&buffer).sum::<u64>(), 1000);
        for (sum, value) in sums.iter_mut().zip(plan.values(&buffer)) {
            *sum += value;
        }
    }
    // By symmetry each term has the mean 50. Its standard deviation is about 48, so
    // that of the mean of 200 draws is about 3.4.
    for (term, sum) in sums.into_iter().enumerate() {
        let mean = sum as f64 / 200.0;
        assert!((30.0..=70.0).contains(&mean), "term {term} has mean {mean}");
    }
}

/// The cut draw gives every combination with a sum in the range with the probability
/// `1 / U`: with one total and with several, from either end of the sets.
#[test]
fn every_cut_of_a_sum_is_equally_likely() {
    let width = Width::new(8).unwrap();
    let (mut single, mut ranged, mut upper) = (0, 0, 0);
    for count in 2..=5usize {
        let mut m = ModelBuilder::new();
        let x: Vec<Expr> = (0..count).map(|_| m.variable(width).expr()).collect();
        let model = m.finish();
        for span in 1..=4 {
            let least = |at: usize| at as u64 % 3;
            let all = span * count as u64;
            let base: u64 = (0..count).map(least).sum();
            for low in 0..=all {
                for high in low..=all.min(low + 2) {
                    let terms = x.iter().enumerate().map(|(at, &variable)| {
                        let set = Set::range(width, least(at), least(at) + span);
                        let values = set.count();
                        (variable, smallvec![(set, values)])
                    });
                    let wanted = (u128::from(base + low), u128::from(base + high));
                    let Some(cuts) = Cuts::new(terms, wanted.0, wanted.1) else {
                        continue;
                    };
                    let mut solutions = vec![Vec::new()];
                    for at in 0..count {
                        solutions = (solutions.into_iter())
                            .flat_map(|values: Vec<u64>| {
                                (least(at)..=least(at) + span)
                                    .map(move |value| [&values[..], &[value]].concat())
                            })
                            .collect();
                    }
                    solutions.retain(|values| {
                        let sum = u128::from(values.iter().sum::<u64>());
                        (wanted.0..=wanted.1).contains(&sum)
                    });
                    let mut buffer = vec![None; model.nodes().len()];
                    let tree = walk(|decisions| {
                        cuts.attempt(&mut buffer, decisions).then(|| {
                            x.iter()
                                .map(|e| buffer[e.index()].expect("written"))
                                .collect()
                        })
                    });
                    let Some(tree) = tree else { continue };
                    let bound = cuts.count().expect("a small sum");
                    check_tree(&tree, &solutions, bound).unwrap_or_else(|problem| {
                        panic!("{count} values of span {span}, {low}..={high}: {problem}")
                    });
                    single += usize::from(low == high);
                    ranged += usize::from(low < high);
                    upper += usize::from(low + high > all);
                }
            }
        }
    }
    assert!(
        single > 30 && ranged > 30 && upper > 20,
        "{single} {ranged} {upper}"
    );
}

/// Plans for two narrowings of one model, made before either is tried and tried in
/// turn in one buffer: each has its own constants.
#[test]
fn two_states_share_a_buffer() {
    let width = Width::new(4).unwrap();
    let mut m = ModelBuilder::new();
    let [x, a, b] = [(); 3].map(|()| m.variable(width).expr());
    let sum = m.add(x, a);
    let equal = m.equal(sum, b);
    require(&mut m, equal);
    let model = m.finish();
    let request = Request {
        values: &[Value::Random; 3],
        enabled: &[true],
    };
    let whole = narrow(&model, request).expect("there are solutions");
    let parts = [0, 5].map(|value| {
        let mut part = whole.clone();
        let only = Domain::defined(Set::single(width, value));
        part.require(&model, x, &only, &mut Budget::default())
            .expect("there are solutions");
        let groups = part.groups(&model);
        let plan = Plan::new(&model, &part, &groups[0]).expect("values to draw");
        (value, plan)
    });
    let mut buffer = vec![None; model.nodes().len()];
    let mut decisions = Decisions::default();
    for _ in 0..3 {
        for (value, plan) in &parts {
            decisions.made = 0;
            assert!(plan.attempt(&model, &mut buffer, &mut decisions));
            let got: Vec<u64> = plan.values(&buffer).collect();
            assert!(model.accepts(&[*value, got[0], got[1]]), "{value}: {got:?}");
        }
    }
}

/// Passes on to [`Decisions`] with one fault.
struct Faulty<'a> {
    decisions: &'a mut Decisions,
    fault: Fault,
    first: bool,
}

#[derive(Clone, Copy, Debug)]
enum Fault {
    /// The largest choice is never taken.
    OneChoiceTooFew,
    /// The largest choice is taken twice as often as the others.
    LastChoiceTwiceAsLikely,
    /// The first decision of a try is always 0.
    FirstAlwaysZero,
}

impl Choose for Faulty<'_> {
    fn below(&mut self, count: u128) -> u64 {
        let first = std::mem::replace(&mut self.first, false);
        match self.fault {
            Fault::OneChoiceTooFew if count > 1 => self.decisions.below(count - 1),
            Fault::LastChoiceTwiceAsLikely => {
                let choice = self.decisions.below(count + 1);
                choice.min(u64::try_from(count - 1).expect("a choice"))
            }
            Fault::FirstAlwaysZero if first => 0,
            _ => self.decisions.below(count),
        }
    }
}

/// The exact check rejects a try whose choices are not uniform over all of their
/// values, and a plan that leaves out the check of one node.
#[test]
fn the_exact_check_finds_faults() {
    let width = Width::new(3).unwrap();
    let mut m = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| m.variable(width).expr());
    let first = m.not_equal(a, b);
    let second = m.not_equal(b, c);
    require(&mut m, first);
    require(&mut m, second);
    let model = m.finish();
    let request = Request {
        values: &[Value::Random; 3],
        enabled: &[true, true],
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let groups = narrowed.groups(&model);
    let [group] = groups.as_slice() else {
        panic!("one group, not {groups:?}");
    };
    let solutions = group_solutions(&model, &narrowed, group);
    let mut buffer = vec![None; model.nodes().len()];
    let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
    let bound = plan.bound().expect("a small group");
    for fault in [
        Fault::OneChoiceTooFew,
        Fault::LastChoiceTwiceAsLikely,
        Fault::FirstAlwaysZero,
    ] {
        let tree = walk(|decisions| {
            let mut faulty = Faulty {
                decisions,
                fault,
                first: true,
            };
            plan.attempt(&model, &mut buffer, &mut faulty)
                .then(|| plan.values(&buffer).collect::<Vec<_>>())
        })
        .expect("a small tree");
        assert!(check_tree(&tree, &solutions, bound).is_err(), "{fault:?}");
    }
    // A plan that leaves out the check of one node.
    let mut unchecked = group.clone();
    unchecked.unsettled.pop();
    let plan = Plan::new(&model, &narrowed, &unchecked).expect("values to draw");
    let tree = walk(|decisions| {
        plan.attempt(&model, &mut buffer, decisions)
            .then(|| plan.values(&buffer).collect::<Vec<_>>())
    })
    .expect("a small tree");
    assert!(check_tree(&tree, &solutions, bound).is_err());
}

/// Constraints over variables of 3 bits.
type Ordered = fn(&mut ModelBuilder, &[Expr]) -> Vec<Expr>;

/// Walks every try of every group of `constrain` over `count` variables, of which the
/// third has the value `given` if there is one. Returns the number of steps that write
/// several variables, over all groups.
fn check_ordered(count: usize, given: Option<u64>, constrain: Ordered) -> usize {
    let mut m = ModelBuilder::new();
    let width = Width::new(3).unwrap();
    let variables: Vec<Expr> = (0..count).map(|_| m.variable(width).expr()).collect();
    for constraint in constrain(&mut m, &variables) {
        require(&mut m, constraint);
    }
    let model = m.finish();
    let mut values = vec![Value::Random; count];
    if let Some(given) = given {
        values[2] = Value::Known(given);
    }
    let request = Request {
        values: &values,
        enabled: &vec![true; model.blocks()],
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    let mut direct = 0;
    for group in narrowed.groups(&model) {
        check_group(&model, &narrowed, &group, "ordered").expect("a small tree");
        let plan = Plan::new(&model, &narrowed, &group).expect("there are solutions");
        direct += plan.direct();
    }
    direct
}

/// Each two neighbors of `of` with `relate`.
fn links(
    m: &mut ModelBuilder,
    of: &[Expr],
    relate: fn(&mut ModelBuilder, Expr, Expr) -> Expr,
) -> Vec<Expr> {
    of.windows(2)
        .map(|pair| relate(m, pair[0], pair[1]))
        .collect()
}

/// The links of a sorted array and one more constraint: `x[at] < 3`, or `x[at] > 4`.
fn sorted_and_bounded(m: &mut ModelBuilder, x: &[Expr], at: usize, below: bool) -> Vec<Expr> {
    let mut all = links(m, x, ModelBuilder::less_equal);
    let width = m.width(x[at]);
    let bound = m.constant(width, if below { 3 } else { 4 });
    all.push(if below {
        m.less(x[at], bound)
    } else {
        m.less(bound, x[at])
    });
    all
}

/// Every try of a plan with chains gives each solution with the probability `1 / U`,
/// and nothing else: whole chains, chains cut where an element has a bound of its own,
/// sets with holes, a given value in between, a comparison made twice, comparisons
/// that are no chain, and other constraints on the members.
#[test]
fn chains_of_comparisons_are_equally_likely() {
    let cases: [(usize, Option<u64>, Ordered, usize); 19] = [
        (4, None, |m, x| links(m, x, ModelBuilder::less), 1),
        (4, None, |m, x| links(m, x, ModelBuilder::less_equal), 1),
        (4, None, |m, x| links(m, x, ModelBuilder::less_signed), 1),
        (
            4,
            None,
            |m, x| links(m, x, ModelBuilder::less_equal_signed),
            1,
        ),
        // Strict and not, mixed.
        (
            4,
            None,
            |m, x| {
                vec![
                    m.less(x[0], x[1]),
                    m.less_equal(x[1], x[2]),
                    m.less(x[2], x[3]),
                ]
            },
            1,
        ),
        // A bound on the first element, on the middle one and on the last.
        (5, None, |m, x| sorted_and_bounded(m, x, 0, true), 1),
        (6, None, |m, x| sorted_and_bounded(m, x, 2, true), 2),
        (6, None, |m, x| sorted_and_bounded(m, x, 3, false), 2),
        (5, None, |m, x| sorted_and_bounded(m, x, 4, false), 1),
        // One set with holes for all.
        (
            4,
            None,
            |m, x| {
                let mut all = links(m, x, ModelBuilder::less);
                for &each in x {
                    all.push(m.inside(each, &[0..=1, 3..=3, 6..=7]));
                }
                all
            },
            1,
        ),
        // Sets with holes that differ.
        (
            4,
            None,
            |m, x| {
                let mut all = links(m, x, ModelBuilder::less_equal_signed);
                all.push(m.inside(x[1], &[0..=2, 5..=7]));
                all.push(m.inside(x[2], &[0..=1, 3..=3, 6..=7]));
                all
            },
            1,
        ),
        // A given value in between leaves two chains.
        (6, Some(3), |m, x| links(m, x, ModelBuilder::less_equal), 1),
        // The same two variables compared twice.
        (
            3,
            None,
            |m, x| {
                let mut all = links(m, x, ModelBuilder::less_equal);
                all.extend(links(m, x, ModelBuilder::less));
                all
            },
            1,
        ),
        // A tree and a diamond: one path is a chain, the other links are checked.
        (
            3,
            None,
            |m, x| vec![m.less(x[0], x[1]), m.less(x[0], x[2])],
            0,
        ),
        (
            4,
            None,
            |m, x| {
                vec![
                    m.less(x[0], x[1]),
                    m.less(x[1], x[3]),
                    m.less(x[0], x[2]),
                    m.less(x[2], x[3]),
                ]
            },
            1,
        ),
        // Other constraints on the members.
        (
            4,
            None,
            |m, x| {
                let mut all = links(m, x, ModelBuilder::less);
                let five = m.constant(Width::new(3).unwrap(), 5);
                let sum = m.add(x[0], x[3]);
                all.push(m.not_equal(sum, five));
                all.push(m.not_equal(x[1], five));
                all
            },
            1,
        ),
        // Of two that an equality gives from each other, the one outside the chain
        // is computed.
        (
            4,
            None,
            |m, x| {
                let mut all = links(m, &x[..3], ModelBuilder::less);
                all.push(m.equal(x[1], x[3]));
                all
            },
            1,
        ),
        // Links of both orders: a path keeps to one.
        (
            5,
            None,
            |m, x| {
                vec![
                    m.less(x[0], x[1]),
                    m.less(x[1], x[2]),
                    m.less_signed(x[2], x[3]),
                    m.less_signed(x[3], x[4]),
                ]
            },
            1,
        ),
        // An equality among the members alone takes one of them out of the path.
        (
            4,
            None,
            |m, x| {
                let mut all = links(m, x, ModelBuilder::less);
                let sum = m.add(x[0], x[1]);
                all.push(m.equal(x[3], sum));
                all
            },
            1,
        ),
    ];
    for (number, (count, given, constrain, steps)) in cases.into_iter().enumerate() {
        let direct = check_ordered(count, given, constrain);
        assert_eq!(direct, steps, "case {number}");
    }
}

/// The links of a chain move the bounds of its members where narrowing stopped before
/// it did: 8 values of 3 bits in strict order have one solution, and 9 have none.
#[test]
fn a_chain_moves_the_bounds_that_narrowing_left() {
    let width = Width::new(3).unwrap();
    for count in [8, 9] {
        let mut m = ModelBuilder::new();
        let x: Vec<Expr> = (0..count).map(|_| m.variable(width).expr()).collect();
        for constraint in links(&mut m, &x, ModelBuilder::less) {
            require(&mut m, constraint);
        }
        let model = m.finish();
        let request = Request {
            values: &vec![Value::Random; count],
            enabled: &vec![true; count - 1],
        };
        let Ok(Some((values, open))) = settle(&model, request) else {
            panic!("open");
        };
        // Too little work to narrow: the links are decided, the bounds stay as they
        // were.
        let narrowed = Narrowed::new(&model, &values, &open.constraints, &mut Budget::new(1))
            .expect("not narrowed far enough to tell");
        let groups = narrowed.groups(&model);
        let [group] = groups.as_slice() else {
            panic!("one group, not {groups:?}");
        };
        let plan = Plan::new(&model, &narrowed, group);
        assert_eq!(plan.is_some(), count == 8, "{count}");
        if let Some(plan) = plan {
            let mut buffer = vec![None; model.nodes().len()];
            let tree = walk(|decisions| {
                plan.attempt(&model, &mut buffer, decisions)
                    .then(|| plan.values(&buffer).collect::<Vec<_>>())
            });
            let tree = tree.expect("one way to choose");
            check_tree(&tree, &[(0..8).collect()], 1).unwrap();
        }
    }
}

/// Constraints over `count` variables of the widths of `widths`, repeated.
struct Ordering {
    name: &'static str,
    widths: &'static [u32],
    count: usize,
    constrain: fn(&mut ModelBuilder, &[Expr]) -> Vec<Expr>,
}

/// `lower[i] < lower[i + 1]`, or `<=`.
fn sorted(m: &mut ModelBuilder, of: &[Expr], strict: bool) -> Vec<Expr> {
    let relate = if strict {
        ModelBuilder::less
    } else {
        ModelBuilder::less_equal
    };
    links(m, of, relate)
}

/// `narrow` zero extended to the width of `wide`.
fn extended(m: &mut ModelBuilder, narrow: Expr, wide: Expr) -> Expr {
    let width = m.width(wide);
    m.zero_extend(narrow, width)
}

/// Chains beside what competes with them for their variables, or orders them badly:
/// equalities that compute a member, `unique`, bounds on all from one variable, and
/// sets with holes that are cheaper drawn apart.
const ORDERINGS: [Ordering; 15] = [
    Ordering {
        name: "a < b <= c; b == a + l",
        widths: &[32, 32, 32, 4],
        count: 4,
        constrain: |m, x| {
            let l = extended(m, x[3], x[0]);
            let sum = m.add(x[0], l);
            vec![
                m.less(x[0], x[1]),
                m.less_equal(x[1], x[2]),
                m.equal(x[1], sum),
            ]
        },
    },
    Ordering {
        name: "a <= b <= c; b - a == l",
        widths: &[32, 32, 32, 4],
        count: 4,
        constrain: |m, x| {
            let l = extended(m, x[3], x[0]);
            let difference = m.subtract(x[1], x[0]);
            let mut all = sorted(m, &x[..3], false);
            all.push(m.equal(difference, l));
            all
        },
    },
    Ordering {
        name: "3 regions of a start, an end and a length",
        widths: &[32, 32, 4],
        count: 9,
        constrain: |m, x| {
            let mut all = Vec::new();
            for (number, region) in x.chunks(3).enumerate() {
                let length = extended(m, region[2], region[0]);
                let sum = m.add(region[0], length);
                all.push(m.equal(region[1], sum));
                all.push(m.less(region[0], region[1]));
                if number > 0 {
                    let end = x[3 * number - 2];
                    all.push(m.less_equal(end, region[0]));
                }
            }
            all
        },
    },
    Ordering {
        name: "sorted t[i] == t[i - 1] + gap[i]",
        widths: &[32, 4],
        count: 8,
        constrain: |m, x| {
            let t: Vec<Expr> = x.iter().step_by(2).copied().collect();
            let mut all = sorted(m, &t, true);
            for i in 1..t.len() {
                let gap = extended(m, x[2 * i + 1], t[0]);
                let sum = m.add(t[i - 1], gap);
                all.push(m.equal(t[i], sum));
            }
            all
        },
    },
    Ordering {
        name: "sorted addr[i] == row[i] * 1024 + col[i]",
        widths: &[32, 16, 10],
        count: 15,
        constrain: |m, x| {
            let addresses: Vec<Expr> = x.iter().step_by(3).copied().collect();
            let mut all = sorted(m, &addresses, true);
            for region in x.chunks(3) {
                let row = extended(m, region[1], region[0]);
                let column = extended(m, region[2], region[0]);
                let size = m.constant(Width::new(32).unwrap(), 1024);
                let base = m.multiply(row, size);
                let sum = m.add(base, column);
                all.push(m.equal(region[0], sum));
            }
            all
        },
    },
    Ordering {
        name: "unique of 16 below 16, 3 of them sorted",
        widths: &[8],
        count: 16,
        constrain: |m, x| {
            let mut all = sorted(m, &x[..3], true);
            let top = m.constant(Width::new(8).unwrap(), 16);
            all.extend(x.iter().map(|&each| m.less(each, top)));
            all.push(m.unique(x));
            all
        },
    },
    Ordering {
        name: "lo <= x[i] <= hi before x sorted",
        widths: &[32],
        count: 10,
        constrain: |m, x| {
            let (lo, hi) = (x[0], x[1]);
            let mut all = Vec::new();
            for &each in &x[2..] {
                all.push(m.less_equal(lo, each));
                all.push(m.less_equal(each, hi));
            }
            all.extend(sorted(m, &x[2..], true));
            all
        },
    },
    Ordering {
        name: "sorted a, then e <= f == e + l",
        widths: &[32, 32, 32, 32, 32, 32, 32, 32, 32, 32, 4],
        count: 11,
        constrain: |m, x| {
            let l = extended(m, x[10], x[0]);
            let sum = m.add(x[8], l);
            let mut all = sorted(m, &x[..10], false);
            all.push(m.equal(x[9], sum));
            all
        },
    },
    // Narrowing leaves the sets of the starts and the ends a few values apart, and
    // the starts, which are in order, are not the ones to compute.
    Ordering {
        name: "16 regions of 4 bytes",
        widths: &[32],
        count: 32,
        constrain: |m, x| {
            let starts: Vec<Expr> = x.iter().step_by(2).copied().collect();
            let mut all = sorted(m, &starts, true);
            let size = m.constant(Width::new(32).unwrap(), 4);
            for (number, region) in x.chunks(2).enumerate() {
                let end = m.add(region[0], size);
                all.push(m.equal(region[1], end));
                if let Some(&next) = starts.get(number + 1) {
                    all.push(m.less_equal(region[1], next));
                }
            }
            all
        },
    },
    // A path keeps no chain, but changes which variables are computed.
    Ordering {
        name: "a < b < c; y == a; a + b + y == 900; a == b + c",
        widths: &[32],
        count: 4,
        constrain: |m, x| {
            let [a, b, c, y] = [x[0], x[1], x[2], x[3]];
            let sum = m.sum(Width::new(32).unwrap(), &[a, b, y]);
            let total = m.constant(Width::new(32).unwrap(), 900);
            let other = m.add(b, c);
            vec![
                m.less(a, b),
                m.less(b, c),
                m.equal(y, a),
                m.equal(sum, total),
                m.equal(a, other),
            ]
        },
    },
    // The path keeps no chain, and computing by it gives a larger `U` than without.
    Ordering {
        name: "x2 <= x1 <= x0; x1 == x1 + x2; x1 == x3 + 4; x3 + x0 + x0 == 112",
        widths: &[8],
        count: 4,
        constrain: |m, x| {
            let width = Width::new(8).unwrap();
            // In this order of the expressions, which decides between equals.
            let first = m.less_equal(x[1], x[0]);
            let second = m.less_equal(x[2], x[1]);
            let sum = m.add(x[1], x[2]);
            let third = m.equal(x[1], sum);
            let four = m.constant(width, 4);
            let next = m.add(x[3], four);
            let fourth = m.equal(x[1], next);
            let total = m.sum(width, &[x[3], x[0], x[0]]);
            let value = m.constant(width, 112);
            vec![first, second, third, fourth, m.equal(total, value)]
        },
    },
    // A chain beside a computation and no `unique`.
    Ordering {
        name: "x2 == x0 <= x1 < x3; x2 + x1 + x1 == 191",
        widths: &[8],
        count: 4,
        constrain: |m, x| {
            let width = Width::new(8).unwrap();
            let same = m.equal(x[2], x[0]);
            let first = m.less_equal(x[0], x[1]);
            let second = m.less(x[1], x[3]);
            let total = m.sum(width, &[x[2], x[1], x[1]]);
            let value = m.constant(width, 191);
            vec![same, first, second, m.equal(total, value)]
        },
    },
    // The path keeps no chain, and computing by it instead gives the same `U`.
    Ordering {
        name: "a < b < c; y == a; a + b + y == 900; a == b + c, declared a, y, c, b",
        widths: &[32],
        count: 4,
        constrain: |m, x| {
            let [a, y, c, b] = [x[0], x[1], x[2], x[3]];
            let width = Width::new(32).unwrap();
            let sum = m.add(a, b);
            let sum = m.add(sum, y);
            let total = m.constant(width, 900);
            let other = m.add(b, c);
            vec![
                m.less(a, b),
                m.less(b, c),
                m.equal(y, a),
                m.equal(sum, total),
                m.equal(a, other),
            ]
        },
    },
    // The second path comes to a variable that the first one has taken.
    Ordering {
        name: "x0 <= x1 <= x2 <= x3; x4 <= x5 <= x2 <= x6",
        widths: &[32],
        count: 7,
        constrain: |m, x| {
            let mut all = sorted(m, &x[..4], false);
            all.extend(sorted(m, &[x[4], x[5], x[2], x[6]], false));
            all
        },
    },
    Ordering {
        name: "sets with holes that differ",
        widths: &[8],
        count: 3,
        constrain: |m, x| {
            let mut all = sorted(m, x, false);
            for (&each, middle) in x.iter().zip([1, 50, 99]) {
                all.push(m.inside(each, &[0..=0, middle..=middle, 100..=100]));
            }
            all
        },
    },
];

/// The model of an ordering with its constraints in `order`, narrowed, and its
/// groups.
fn narrowed_ordering(ordering: &Ordering, order: fn(&mut Vec<Expr>)) -> (Model, Narrowed) {
    let mut m = ModelBuilder::new();
    let widths = ordering.widths.iter().cycle().take(ordering.count);
    let x: Vec<Expr> = widths
        .map(|&width| m.variable(Width::new(width).unwrap()).expr())
        .collect();
    let mut constraints = (ordering.constrain)(&mut m, &x);
    order(&mut constraints);
    for &constraint in &constraints {
        require(&mut m, constraint);
    }
    let model = m.finish();
    let request = Request {
        values: &vec![Value::Random; ordering.count],
        enabled: &vec![true; constraints.len()],
    };
    let narrowed = narrow(&model, request).expect("there are solutions");
    (model, narrowed)
}

/// A plan with chains has no larger `U` than one without, whatever else wants the
/// variables of a chain, and where `U` is the same, it computes the same variables.
/// The order of the constraints does not change `U`.
#[test]
fn chains_never_make_u_larger() {
    let mut chained = 0;
    for ordering in &ORDERINGS {
        let (model, narrowed) = narrowed_ordering(ordering, |_| {});
        let (turned, turned_narrowed) = narrowed_ordering(ordering, |all| all.reverse());
        let groups = narrowed.groups(&model);
        let turned_groups = turned_narrowed.groups(&turned);
        assert_eq!(groups.len(), turned_groups.len(), "{}", ordering.name);
        for (group, turned_group) in groups.iter().zip(&turned_groups) {
            let with = Plan::new(&model, &narrowed, group).expect("values to draw");
            let without =
                Plan::with(&model, &narrowed, group, false, true).expect("values to draw");
            assert!(
                !smaller(without.weight(), with.weight()),
                "{}: {:?} with chains, {:?} without",
                ordering.name,
                with.weight(),
                without.weight()
            );
            if with.weight() == without.weight() {
                let computed = |plan: &Plan| plan.variables_without_factor().collect::<Vec<_>>();
                assert_eq!(computed(&with), computed(&without), "{}", ordering.name);
            }
            // A chain's step counts no less than the draws whose place it takes.
            assert!(with.cost() >= without.cost(), "{}", ordering.name);
            // Where the plan without chains was made too, its work is counted.
            if ordering.name.starts_with("unique") {
                assert!(with.building_cost() > without.building_cost());
            }
            let other = Plan::new(&turned, &turned_narrowed, turned_group);
            let other = other.expect("values to draw").weight();
            assert_eq!(with.weight(), other, "{}", ordering.name);
            chained += with.chains();
        }
    }
    assert!(chained > 0);
}

/// Writes down how many values each choice is among, and takes the last.
#[derive(Default)]
struct Last(Vec<u128>);

impl Choose for Last {
    fn below(&mut self, count: u128) -> u64 {
        self.below_wide(count) as u64
    }

    fn below_wide(&mut self, count: u128) -> u128 {
        self.0.push(count);
        count - 1
    }
}

/// A chain over 64 bits chooses among more than 2^64 numbers, whether the chosen
/// numbers are few enough for a list or kept in a tree.
#[test]
fn a_chain_of_64_bits_chooses_among_more_than_2_to_the_64() {
    for count in [3, 65] {
        let mut m = ModelBuilder::new();
        let width = Width::new(64).unwrap();
        let x: Vec<Expr> = (0..count).map(|_| m.variable(width).expr()).collect();
        for constraint in links(&mut m, &x, ModelBuilder::less_equal) {
            require(&mut m, constraint);
        }
        let model = m.finish();
        let request = Request {
            values: &vec![Value::Random; count],
            enabled: &vec![true; count - 1],
        };
        let narrowed = narrow(&model, request).expect("there are solutions");
        let groups = narrowed.groups(&model);
        let [group] = groups.as_slice() else {
            panic!("one group, not {groups:?}");
        };
        let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
        assert_eq!(plan.chains(), 1);
        let mut choose = Last::default();
        let mut buffer = vec![None; model.nodes().len()];
        assert!(plan.attempt(&model, &mut buffer, &mut choose));
        let among = (0..count as u128).map(|number| (1 << 64) + number);
        assert!(choose.0.into_iter().eq(among), "{count}");
        assert!(plan.values(&buffer).eq(vec![u64::MAX; count]));
    }
}

/// Bounded products and shifts over a sum and a quotient, under a condition that lets
/// the quotient be undefined: a node above it can have few values and still not have
/// to be defined, so that it cannot be drawn.
#[test]
fn drawn_nodes_beside_divisions_are_exact() {
    for seed in 0..300 {
        let mut random = crate::random::SplitMix64(seed);
        let mut below = move |n: u64| random.below(n);
        let mut m = ModelBuilder::new();
        let word = Width::new(4).unwrap();
        let [v, u, x, y] = [(); 4].map(|()| m.variable(word).expr());
        let c = m.variable(Width::BOOLEAN).expr();
        let sum = m.add(v, u);
        let quotient = m.divide_unsigned(x, y);
        let mut mixed = match below(3) {
            0 => m.add(sum, quotient),
            1 => m.multiply(sum, quotient),
            _ => {
                let three = number(&mut m, v, 3);
                let scaled = m.multiply(sum, three);
                m.add(scaled, quotient)
            }
        };
        if below(2) == 0 {
            let one = number(&mut m, v, 1);
            mixed = m.shift_left(mixed, one);
        }
        let mut constraints = Vec::new();
        for (expr, lowest, spread) in [(sum, below(2), 4), (x, below(4), 3), (y, 0, 3)] {
            let range = lowest..=lowest + below(spread);
            constraints.push(m.inside(expr, std::slice::from_ref(&range)));
        }
        let bound = number(&mut m, v, 1 + below(10));
        let small = m.less(mixed, bound);
        constraints.push(m.logical_or(c, small));
        for &constraint in &constraints {
            require(&mut m, constraint);
        }
        let model = m.finish();
        let values = vec![Value::Random; 5];
        let request = Request {
            values: &values,
            enabled: &vec![true; constraints.len()],
        };
        let Some(narrowed) = narrow(&model, request) else {
            continue;
        };
        for group in narrowed.groups(&model) {
            check_group(&model, &narrowed, &group, &format!("seed {seed}"));
        }
    }
}

/// Random chains of conditions on `op` over small variables, lists of `->`, and
/// constraints outside them, with parts that no step understands: a second selector,
/// comparisons of variables, other widths and signs, sums that wrap and divisions
/// by zero.
pub(crate) struct Chains {
    random: SplitMix64,
    pub(crate) m: ModelBuilder,
    /// `op`, `x`, `y` and `mode`.
    v: [Expr; 4],
}

impl Chains {
    pub(crate) fn model(seed: u64) -> Model {
        let mut random = SplitMix64(seed);
        let mut m = ModelBuilder::new();
        let op = 2 + random.next() % 2;
        let widths = [op as u32, 3, 2, 1];
        let v = widths.map(|bits| m.variable(Width::new(bits).expect("a width")).expr());
        let mut chains = Chains { random, m, v };
        chains.constraints();
        chains.m.finish()
    }

    fn below(&mut self, count: u64) -> u64 {
        self.random.next() % count
    }

    fn max(&self, x: Expr) -> u64 {
        self.m.width(x).max_value()
    }

    fn number(&mut self, like: Expr) -> Expr {
        let value = self.below(self.max(like) + 1);
        number(&mut self.m, like, value)
    }

    /// A test of `x`, mostly against constants.
    fn test(&mut self, x: Expr) -> Expr {
        let [_, _, y, _] = self.v;
        let constant = self.number(x);
        match self.below(12) {
            0..=2 => self.m.equal(x, constant),
            3 => {
                let low = self.below(self.max(x) + 1);
                let high = low + self.below(3);
                let second = self.below(self.max(x) + 1);
                let high = high.min(self.max(x));
                self.m.inside(x, &[low..=high, second..=second])
            }
            4 => self.m.less(x, constant),
            5 => self.m.less(constant, x),
            6 => self.m.less_signed(x, constant),
            7 => self.m.less_signed(constant, x),
            8 => {
                // At a wider width, with constants that `x` cannot have.
                let wide = Width::new(5).expect("a width");
                let value = self.below(32);
                let value = self.m.constant(wide, value);
                let x = self.m.zero_extend(x, wide);
                match self.below(2) {
                    0 => self.m.equal(x, value),
                    _ => self.m.less(value, x),
                }
            }
            9 => {
                let one = number(&mut self.m, x, 1);
                let next = self.m.add(x, one);
                self.m.equal(next, constant)
            }
            10 => {
                let width = self.m.width(x);
                let y = self.m.zero_extend(y, width.max(self.m.width(y)));
                let x = self.m.zero_extend(x, self.m.width(y));
                self.m.less(x, y)
            }
            _ => {
                // By 0 where `y` is 0, or always.
                let width = self.m.width(x).max(self.m.width(y));
                let x = self.m.zero_extend(x, width);
                let divisor = match self.below(4) {
                    0 => self.m.constant(width, 0),
                    _ => self.m.zero_extend(y, width),
                };
                let quotient = self.m.divide_unsigned(x, divisor);
                let one = self.m.constant(width, 1);
                self.m.equal(quotient, one)
            }
        }
    }

    fn condition(&mut self, depth: u32) -> Expr {
        let [op, x, y, mode] = self.v;
        match self.below(if depth == 0 { 6 } else { 10 }) {
            0..=2 => {
                let k = self.number(op);
                self.m.equal(op, k)
            }
            3 => self.test(op),
            4 => mode,
            5 => {
                let of = [x, y][self.below(2) as usize];
                self.test(of)
            }
            6 => {
                let of = self.condition(depth - 1);
                self.m.not(of)
            }
            7 | 8 => {
                let [a, b] = [(); 2].map(|()| self.condition(depth - 1));
                self.m.logical_and(a, b)
            }
            _ => {
                let [a, b] = [(); 2].map(|()| self.condition(depth - 1));
                self.m.logical_or(a, b)
            }
        }
    }

    fn body(&mut self, depth: u32) -> Expr {
        let [_, x, y, _] = self.v;
        match self.below(if depth == 0 { 5 } else { 10 }) {
            0..=3 => self.test(x),
            4 => self.test(y),
            5 => {
                let of = self.body(depth - 1);
                self.m.not(of)
            }
            6 => {
                let [a, b] = [(); 2].map(|()| self.body(depth - 1));
                self.m.logical_and(a, b)
            }
            7 => {
                let [a, b] = [(); 2].map(|()| self.body(depth - 1));
                self.m.logical_or(a, b)
            }
            _ => self.chain(depth - 1),
        }
    }

    fn chain(&mut self, depth: u32) -> Expr {
        let arms = 1 + self.below(4);
        let mut chain = match self.below(3) {
            0 => self.m.constant(Width::BOOLEAN, 1),
            _ => self.body(depth),
        };
        for _ in 0..arms {
            let condition = self.condition(depth);
            let then = self.body(depth);
            chain = self.m.select(condition, then, chain);
        }
        chain
    }

    fn constraints(&mut self) {
        let [op, x, ..] = self.v;
        match self.below(3) {
            0 => {
                let mut chain = self.chain(2);
                if self.below(3) == 0 {
                    chain = self.m.not(chain);
                }
                require(&mut self.m, chain);
            }
            // One constraint for each value of `op`.
            _ => {
                for k in 0..1 + self.below(self.max(op) + 1) {
                    let k = number(&mut self.m, op, k);
                    let is = self.m.equal(op, k);
                    let then = self.body(1);
                    let constraint = self.m.implies(is, then);
                    require(&mut self.m, constraint);
                }
            }
        }
        for _ in 0..self.below(3) {
            let constraint = match self.below(3) {
                0 => {
                    let k = self.number(op);
                    self.m.less(op, k)
                }
                1 => self.chain(1),
                _ => self.test(x),
            };
            require(&mut self.m, constraint);
        }
    }
}

/// Whether the plan of a group of `model`, with every variable random, draws from a
/// selector.
pub(crate) fn draws_from_a_selector(model: &Model) -> bool {
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    narrow(model, request).is_some_and(|narrowed| {
        narrowed
            .groups(model)
            .iter()
            .any(|group| Plan::new(model, &narrowed, group).is_some_and(|plan| plan.cased()))
    })
}

/// Checks every try of the plans of the groups of `model`, and returns how many of
/// those walked draw from a selector.
fn check_cases(model: &Model, description: &str) -> (usize, usize) {
    let values = vec![Value::Random; model.variables().len()];
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let Some(narrowed) = narrow(model, request) else {
        return (0, 0);
    };
    let (mut walked, mut cased) = (0, 0);
    for group in narrowed.groups(model) {
        let selects = Plan::new(model, &narrowed, &group).is_some_and(|plan| plan.cased());
        if check_group(model, &narrowed, &group, description).is_some() {
            walked += 1;
            cased += usize::from(selects);
        }
    }
    (walked, cased)
}

#[test]
fn every_solution_of_a_chain_is_equally_likely() {
    let (mut walked, mut cased) = (0, 0);
    for seed in 0..3000 {
        let model = Chains::model(seed);
        let description = format!("chain {seed}: {:?}", model.nodes());
        let (w, c) = check_cases(&model, &description);
        walked += w;
        cased += c;
    }
    println!("{walked} plans walked, {cased} with a selector");
    assert!(
        cased > 500,
        "{walked} plans walked, {cased} with a selector"
    );
}

/// Conditions that are understood in part, under a negation and before an else,
/// nested both ways: what is not understood may only widen.
#[test]
fn a_part_that_is_not_understood_is_not_taken_to_be_true() {
    let width = Width::new(3).expect("a width");
    for shape in 0..6 {
        let mut m = ModelBuilder::new();
        let [op, x, y] = [(); 3].map(|()| m.variable(width).expr());
        let [zero, two, three, five] = [0, 2, 3, 5].map(|v| m.constant(width, v));
        let is_three = m.equal(op, three);
        let is_two = m.equal(op, two);
        let is_five = m.equal(x, five);
        let less = m.less(x, y);
        let no_y = m.equal(y, zero);
        let constraint = match shape {
            // !(op == 3 && x < y)
            0 => {
                let both = m.logical_and(is_three, less);
                m.not(both)
            }
            // !(op == 3 && !(x < y && x != 5))
            1 => {
                let other = m.not(is_five);
                let part = m.logical_and(less, other);
                let part = m.not(part);
                let both = m.logical_and(is_three, part);
                m.not(both)
            }
            // if (op == 3 && x < y) x == 5; else if (op == 2) x == 0; else x == 2;
            2 | 3 => {
                let guard = match shape {
                    2 => m.logical_and(is_three, less),
                    _ => {
                        let either = m.logical_or(is_three, less);
                        m.not(either)
                    }
                };
                let zeroed = m.equal(x, zero);
                let twoed = m.equal(x, two);
                let rest = m.select(is_two, zeroed, twoed);
                m.select(guard, is_five, rest)
            }
            // A chain on each side of an else after such a condition.
            _ => {
                let zeroed = m.equal(x, zero);
                let twoed = m.equal(x, two);
                let first = m.select(is_three, is_five, zeroed);
                let either = m.logical_or(is_two, no_y);
                let second = m.select(either, twoed, is_five);
                let guard = match shape {
                    4 => m.logical_and(is_two, less),
                    _ => m.logical_or(is_three, less),
                };
                let inner = m.select(guard, first, second);
                m.not(inner)
            }
        };
        require(&mut m, constraint);
        let is_zero = m.equal(op, zero);
        let not_five = m.not(is_five);
        let outside = m.implies(is_zero, not_five);
        require(&mut m, outside);
        let model = m.finish();
        let (walked, _) = check_cases(&model, &format!("shape {shape}"));
        assert!(walked > 0, "shape {shape}");
    }
}
