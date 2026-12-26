// SPDX-License-Identifier: MIT

//! The exact distribution of one try of a [`Plan`]: every decision it can make is
//! walked, and every solution of the group has to come out with the probability
//! `1 / U` and nothing else may come out (18.5.9).

use crate::reference::settle;
use crate::settle::Open;
use std::collections::BTreeMap;

use super::direct::Cuts;
use super::*;
use crate::budget::Budget;
use crate::model::{Model, ModelBuilder};
use crate::narrow::{Group, Narrowed};
use crate::random::{Choose, Uniform};
use crate::reference::{Problem, SplitMix64, group_solutions, require};
use crate::request::{Request, Value};
use crate::rules::Domain;
use crate::set::Set;
use crate::width::Width;

/// The most leaves a tree may have to be walked.
const MAX_LEAVES: usize = 100_000;

/// A [`Choose`] that replays a list of decisions and takes 0 beyond its end.
#[derive(Default)]
pub(crate) struct Decisions {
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
pub(crate) struct Fraction(u128, u128);

impl Fraction {
    pub(crate) fn new(numerator: u128, denominator: u128) -> Fraction {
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
pub(crate) struct Tree {
    /// The total probability of each result of a successful try.
    results: BTreeMap<Vec<u64>, Fraction>,
    miss: Fraction,
    leaves: usize,
}

/// Walks every way a try can go. `None` if there are more than [`MAX_LEAVES`].
pub(crate) fn walk(mut attempt: impl FnMut(&mut Decisions) -> Option<Vec<u64>>) -> Option<Tree> {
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
pub(crate) fn check_tree(tree: &Tree, solutions: &[Vec<u64>], bound: u128) -> Result<(), String> {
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
    let Ok(Some((values, Open { constraints, .. }))) = settle(model, request) else {
        return None;
    };
    Narrowed::new(model, &values, &constraints, &mut Budget::default())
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
    let (mut computed, mut direct) = (0, 0);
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
         and {direct} direct steps"
    );
    assert!(with_checks > 0 && computed > 0 && direct > 0);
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
    // Every even byte below 200 and three odd ones.
    let bytes: Vec<u64> = (0..100)
        .map(|half| 2 * half)
        .chain([201, 231, 255])
        .collect();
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
fn check_small(width: u32, variables: usize, constrain: Constrain) -> (usize, usize, u128) {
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

/// `x + x + y` determines `y` and not `x`, and `2 * x == 4` determines `x` up to its
/// top bit, which is one of 2 numbers.
#[test]
fn a_repeated_term_is_not_computed() {
    let (computed, bound) = check_computed(3, 3, |m, x| {
        let sum = m.sum(Width::new(3).unwrap(), &[x[0], x[0], x[1]]);
        vec![m.equal(sum, x[2])]
    });
    assert_eq!((computed, bound), (1, 64));
    let (computed, bound) = check_computed(3, 1, |m, x| {
        let two = m.constant(Width::new(3).unwrap(), 2);
        let product = m.multiply(x[0], two);
        let four = m.constant(Width::new(3).unwrap(), 4);
        vec![m.equal(product, four)]
    });
    assert_eq!((computed, bound), (1, 2));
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

/// A factor of `x * y == product` is chosen from as many numbers as the trailing zeros
/// of the other one can leave open, and each solution comes out equally often, for
/// every product. With an odd one the other factor gives it, so `U` counts one only.
#[test]
fn a_factor_of_every_product_is_chosen_exactly() {
    for bits in [3, 4] {
        let width = Width::new(bits).unwrap();
        for product in 0..=width.max_value() {
            let mut m = ModelBuilder::new();
            let [x, y] = [(); 2].map(|()| m.variable(width).expr());
            let times = m.multiply(x, y);
            let wanted = m.constant(width, product);
            let equal = m.equal(times, wanted);
            require(&mut m, equal);
            let model = m.finish();
            let request = Request {
                values: &[Value::Random; 2],
                enabled: &[true],
            };
            let narrowed = narrow(&model, request).expect("there are solutions");
            for group in narrowed.groups(&model) {
                let description = format!("x * y == {product} at width {bits}");
                assert!(check_group(&model, &narrowed, &group, &description).is_some());
                let plan = Plan::new(&model, &narrowed, &group).expect("values to draw");
                // With the product 0 the other factor can leave every bit open.
                assert_eq!(plan.computed(), usize::from(product != 0), "{description}");
                if product % 2 == 1 {
                    assert!(plan.bound() <= Some(1 << bits), "{description}");
                }
            }
        }
    }
}

/// The value that a factor gives can be that of an expression above a variable, and
/// the other factor can be an expression or a constant.
#[test]
fn a_factor_is_followed_down_to_a_variable() {
    let (computed, _) = check_computed(3, 3, |m, x| {
        let sum = m.add(x[0], x[1]);
        let product = m.multiply(sum, x[2]);
        let four = number(m, x[0], 4);
        vec![m.equal(product, four)]
    });
    assert_eq!(computed, 1);
    check_computed(4, 2, |m, x| {
        let six = number(m, x[0], 6);
        let flipped = m.xor(x[1], six);
        let product = m.multiply(x[0], flipped);
        let ten = number(m, x[0], 10);
        let less = m.less(x[0], x[1]);
        vec![m.equal(product, ten), less]
    });
    check_computed(4, 2, |m, x| {
        let square = m.multiply(x[0], x[0]);
        let product = m.multiply(square, x[1]);
        let eight = number(m, x[0], 8);
        vec![m.equal(product, eight)]
    });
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

/// One link of a chain: `x[i] < x[j]` or `<=`, signed or not.
#[derive(Clone, Copy)]
enum Link {
    Below,
    AtMost,
    BelowSigned,
    AtMostSigned,
}

fn link(m: &mut ModelBuilder, link: Link, left: Expr, right: Expr) -> Expr {
    match link {
        Link::Below => m.less(left, right),
        Link::AtMost => m.less_equal(left, right),
        Link::BelowSigned => m.less_signed(left, right),
        Link::AtMostSigned => m.less_equal_signed(left, right),
    }
}

/// Every chain of 2 to 4 variables of 3 bits with every mix of `<` and `<=`, unsigned
/// and signed, is drawn by one step that never misses: `U` is the number of solutions,
/// each of which comes out equally often.
#[test]
fn a_chain_over_one_range_is_drawn_exactly_without_a_miss() {
    for [strict, loose] in [
        [Link::Below, Link::AtMost],
        [Link::BelowSigned, Link::AtMostSigned],
    ] {
        for count in 2..=4usize {
            for mix in 0..1u32 << (count - 1) {
                let mut m = ModelBuilder::new();
                let x: Vec<Expr> = (0..count)
                    .map(|_| m.variable(Width::new(3).unwrap()).expr())
                    .collect();
                for (at, pair) in x.windows(2).enumerate() {
                    let kind = if mix >> at & 1 == 0 { strict } else { loose };
                    let constraint = link(&mut m, kind, pair[0], pair[1]);
                    require(&mut m, constraint);
                }
                let model = m.finish();
                let values = vec![Value::Random; count];
                let enabled = vec![true; model.blocks()];
                let request = Request {
                    values: &values,
                    enabled: &enabled,
                };
                let narrowed = narrow(&model, request).expect("there are solutions");
                let [group] = &narrowed.groups(&model)[..] else {
                    panic!("one group");
                };
                let description = format!("{count} variables, mix {mix}");
                assert!(check_group(&model, &narrowed, group, &description).is_some());
                let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
                assert_eq!(plan.direct(), 1, "{description}");
                let solutions = group_solutions(&model, &narrowed, group);
                assert_eq!(plan.bound(), Some(solutions.len() as u128), "{description}");
            }
        }
    }
}

/// Chains whose variables have different ranges or further constraints, parts of
/// chains, and branches: every solution still comes out equally often.
#[test]
fn chains_with_more_constraints_are_drawn_exactly() {
    // Bounds that leave the variables ranges of different sizes.
    let (direct, ..) = check_small(3, 3, |m, x| {
        let two = number(m, x[0], 2);
        let five = number(m, x[0], 5);
        let low = m.less(x[0], two);
        let high = m.less(five, x[2]);
        vec![m.less(x[0], x[1]), m.less_equal(x[1], x[2]), low, high]
    });
    assert!(direct <= 1);
    // A check on every variable.
    check_small(3, 3, |m, x| {
        let one = number(m, x[0], 1);
        let odd: Vec<Expr> = x
            .iter()
            .map(|&x| {
                let bit = m.and(x, one);
                m.equal(bit, one)
            })
            .collect();
        let mut all = vec![m.less(x[0], x[1]), m.less(x[1], x[2])];
        all.extend(odd);
        all
    });
    // Two branches below one variable, one chain through it, and a variable beside.
    let (direct, ..) = check_small(3, 4, |m, x| {
        vec![
            m.less(x[0], x[1]),
            m.less(x[0], x[2]),
            m.less_equal(x[1], x[3]),
        ]
    });
    assert_eq!(direct, 1);
    // A circle of `<=`, whose variables are equal, and a signed link after an
    // unsigned one.
    check_small(3, 3, |m, x| {
        vec![
            m.less_equal(x[0], x[1]),
            m.less_equal(x[1], x[2]),
            m.less_equal(x[2], x[0]),
        ]
    });
    check_small(3, 3, |m, x| {
        vec![m.less(x[0], x[1]), m.less_signed(x[1], x[2])]
    });
    // An equality computes its variable also where a chain runs through it, so
    // that only the comparisons can miss.
    let (_, computed, bound) = check_small(3, 3, |m, x| {
        let two = number(m, x[0], 2);
        let after = m.add(x[0], two);
        vec![m.less(x[0], x[1]), m.less(x[1], x[2]), m.equal(x[2], after)]
    });
    assert_eq!(computed, 1);
    assert!(bound <= 7 * 7, "{bound}");
    // A comparison that need not hold is no link.
    let (direct, ..) = check_small(3, 3, |m, x| {
        let first = m.less(x[0], x[1]);
        let second = m.less(x[1], x[2]);
        vec![m.logical_or(first, second)]
    });
    assert_eq!(direct, 0);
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
        let second = m.inside(x[1], std::slice::from_ref(&(1..=4)));
        let third = m.inside(x[2], std::slice::from_ref(&(3..=7)));
        vec![first, second, third, m.unique(x)]
    });
    assert_eq!((chain.0, chain.1), (1, 0));
    assert!(chain.2 <= 3 * 4 * 5, "U is {}", chain.2);
}

#[test]
fn unique_beside_other_constraints() {
    let ordered = check_small(3, 3, |m, x| vec![m.unique(x), m.less(x[0], x[1])]);
    // The two ordered ones are a chain, and `unique` is a check.
    assert_eq!(ordered, (1, 0, 224));
    // The equality computes `a`, and `unique` draws the two others.
    let equality = check_small(3, 3, |m, x| {
        let one = number(m, x[1], 1);
        let next = m.add(x[1], one);
        vec![m.unique(x), m.equal(x[0], next)]
    });
    assert_eq!(equality, (1, 1, 8 * 7));
    let overlapping = check_small(3, 5, |m, x| vec![m.unique(&x[..3]), m.unique(&x[2..])]);
    assert_eq!(overlapping, (2, 0, 8 * 7 * 6 * 8 * 7));
    // An operand that is not a variable stays a check.
    let expression = check_small(3, 3, |m, x| {
        let one = number(m, x[1], 1);
        let next = m.add(x[1], one);
        vec![m.unique(&[x[0], next, x[2]])]
    });
    assert_eq!(expression, (1, 0, 8 * 7 * 8));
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
    let both = check_small(3, 5, |m, x| {
        let sum = total(m, &x[..3], 6);
        let nine = number(m, sum, 9);
        vec![m.equal(sum, nine), m.unique(x)]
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
    let mut source = SplitMix64(1);
    let mut source = move || source.next();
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

/// Plans for two parts of one problem, made before either is tried and tried in turn
/// in one buffer: each has its own constants.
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

/// Walks every try of a variable between two bounds with the same terms, also where
/// one of them wraps: `U` is the draws of the terms times the size of the window.
#[test]
fn a_window_is_drawn_exactly() {
    let window = |width, below: fn(&mut ModelBuilder, &[Expr]) -> Vec<Expr>| {
        let (_, computed, bound) = check_small(width, 2, below);
        assert_eq!(computed, 1);
        bound
    };
    let inclusive = |m: &mut ModelBuilder, x: &[Expr]| {
        let two = number(m, x[0], 2);
        let end = m.add(x[0], two);
        vec![m.less_equal(x[0], x[1]), m.less_equal(x[1], end)]
    };
    assert_eq!(window(3, inclusive), 8 * 3);
    let strict = |m: &mut ModelBuilder, x: &[Expr]| {
        let four = number(m, x[0], 4);
        let end = m.add(x[0], four);
        vec![m.less(x[0], x[1]), m.less(x[1], end)]
    };
    // Narrowing has bounded `a` here: beyond 3, `a + 4` wraps to a value below `a`.
    assert_eq!(window(3, strict), 4 * 3);
    let signed = |m: &mut ModelBuilder, x: &[Expr]| {
        let two = number(m, x[0], 2);
        let end = m.add(x[0], two);
        vec![
            m.less_equal_signed(x[0], x[1]),
            m.less_equal_signed(x[1], end),
        ]
    };
    assert_eq!(window(3, signed), 8 * 3);
    let downward = |m: &mut ModelBuilder, x: &[Expr]| {
        let two = number(m, x[0], 2);
        let start = m.subtract(x[0], two);
        vec![m.less_equal(start, x[1]), m.less_equal(x[1], x[0])]
    };
    assert_eq!(window(3, downward), 8 * 3);
    let nearly_all = |m: &mut ModelBuilder, x: &[Expr]| {
        let six = number(m, x[0], 6);
        let end = m.add(x[0], six);
        vec![m.less_equal(x[0], x[1]), m.less_equal(x[1], end)]
    };
    assert_eq!(window(3, nearly_all), 8 * 7);
}

/// SystemVerilog compares `s + 64'd3` and `33'(s) + 3` in the wider width, where the
/// sum does not wrap, and `s` itself in its own.
#[test]
fn a_window_reaches_across_width_conversions() {
    fn wide() -> Width {
        Width::new(5).unwrap()
    }
    let (_, computed, bound) = check_small(3, 2, |m, x| {
        let (start, value) = (m.zero_extend(x[0], wide()), m.zero_extend(x[1], wide()));
        let three = number(m, start, 3);
        let end = m.add(start, three);
        vec![m.less_equal(x[0], x[1]), m.less_equal(value, end)]
    });
    assert_eq!((computed, bound), (1, 8 * 4));
    let (_, computed, bound) = check_small(3, 2, |m, x| {
        let (start, value) = (m.sign_extend(x[0], wide()), m.sign_extend(x[1], wide()));
        let two = number(m, start, 2);
        let end = m.add(start, two);
        vec![
            m.less_equal_signed(start, value),
            m.less_equal_signed(value, end),
        ]
    });
    assert_eq!((computed, bound), (1, 8 * 3));
    // A sum that can wrap in one width and not in the other bounds no window.
    let (_, computed, _) = check_small(3, 2, |m, x| {
        let six = number(m, x[0], 6);
        let start = m.add(x[0], six);
        let (from, value) = (m.zero_extend(x[0], wide()), m.zero_extend(x[1], wide()));
        let six = number(m, from, 6);
        let end = m.add(from, six);
        vec![m.less_equal(start, x[1]), m.less_equal(value, end)]
    });
    assert_eq!(computed, 0);
}

/// `from < to < from + 3`.
fn within_three(m: &mut ModelBuilder, from: Expr, to: Expr) -> [Expr; 2] {
    let three = number(m, from, 3);
    let end = m.add(from, three);
    [m.less(from, to), m.less(to, end)]
}

#[test]
fn windows_chain_and_combine_with_other_relations() {
    let (_, computed, bound) = check_small(3, 3, |m, x| {
        [within_three(m, x[0], x[1]), within_three(m, x[1], x[2])].concat()
    });
    assert_eq!((computed, bound), (2, 4 * 2 * 2));
    let (_, computed, bound) = check_small(3, 3, |m, x| {
        let one = number(m, x[1], 1);
        let low = m.and(x[1], one);
        let mut all = within_three(m, x[0], x[1]).to_vec();
        all.extend([m.not_equal(x[1], x[2]), m.equal(low, one)]);
        all
    });
    assert_eq!((computed, bound), (1, 5 * 2 * 8));
    // Bounds with different terms make no window.
    let (_, computed, _) = check_small(3, 3, |m, x| {
        let two = number(m, x[2], 2);
        let end = m.add(x[2], two);
        vec![m.less_equal(x[0], x[1]), m.less_equal(x[1], end)]
    });
    assert_eq!(computed, 0);
}

/// A comparison that need not hold bounds nothing.
#[test]
fn a_window_under_an_open_condition_is_not_used() {
    let (_, computed, _) = check_small(3, 3, |m, x| {
        let zero = number(m, x[2], 0);
        let condition = m.not_equal(x[2], zero);
        let two = number(m, x[0], 2);
        let end = m.add(x[0], two);
        let (from, to) = (m.less_equal(x[0], x[1]), m.less_equal(x[1], end));
        vec![m.implies(condition, from), m.implies(condition, to)]
    });
    assert_eq!(computed, 0);
}

/// A state value in the bounds is a constant of the call.
#[test]
fn a_window_may_have_a_state_value_in_its_terms() {
    let width = Width::new(3).unwrap();
    let mut m = ModelBuilder::new();
    let [a, b, k] = [(); 3].map(|()| m.variable(width).expr());
    let start = m.add(a, k);
    let two = number(&mut m, a, 2);
    let end = m.add(start, two);
    let constraints = [m.less_equal(start, b), m.less_equal(b, end)];
    for constraint in constraints {
        require(&mut m, constraint);
    }
    let model = m.finish();
    for state in 0..8 {
        let request = Request {
            values: &[Value::Random, Value::Random, Value::Known(state)],
            enabled: &[true, true],
        };
        let narrowed = narrow(&model, request).expect("there are solutions");
        let groups = narrowed.groups(&model);
        let [group] = groups.as_slice() else {
            panic!("one group, not {groups:?}");
        };
        assert!(check_group(&model, &narrowed, group, "state").is_some());
        let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
        assert_eq!((plan.computed(), plan.bound()), (1, Some(8 * 3)), "{state}");
    }
}

/// The quotient has no value, so no step writes it and every try has to: a value left
/// in the buffer by another plan would satisfy the constraint.
#[test]
fn a_try_writes_undefined_constants() {
    let width = Width::new(3).unwrap();
    let bit = Width::new(1).unwrap();
    let mut m = ModelBuilder::new();
    let block = m.block();
    let [a, b, x] = [(); 3].map(|()| m.variable(width).expr());
    let [s, c] = [(); 2].map(|()| m.variable(bit).expr());
    let zero = m.constant(width, 0);
    let divisor_is_zero = m.equal(b, zero);
    let quotient = m.divide_unsigned(a, b);
    let chosen = m.select(s, quotient, x);
    let five = m.constant(width, 5);
    let is_five = m.equal(chosen, five);
    let either = m.logical_or(c, is_five);
    m.constraint(block, divisor_is_zero);
    m.constraint(block, either);
    let model = m.finish();
    let request = Request {
        values: &[Value::Random; 5],
        enabled: &[true],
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

/// A factor picked among several has to fit the variable below it: a factor with bits
/// that an extension cuts off would make the value it is cut to more likely.
#[test]
fn factors_below_extensions_are_equally_likely() {
    fn wide() -> Width {
        Width::new(5).unwrap()
    }
    fn product(m: &mut ModelBuilder, a: Expr, b: Expr, value: u64) -> Vec<Expr> {
        let product = m.multiply(a, b);
        let value = number(m, a, value);
        vec![m.equal(product, value)]
    }
    let (computed, _) = check_computed(3, 2, |m, x| {
        let (a, b) = (m.zero_extend(x[0], wide()), m.zero_extend(x[1], wide()));
        product(m, a, b, 4)
    });
    assert_eq!(computed, 1);
    check_computed(3, 2, |m, x| {
        let (a, b) = (m.sign_extend(x[0], wide()), m.sign_extend(x[1], wide()));
        product(m, a, b, 4)
    });
    check_computed(3, 2, |m, x| {
        let (a, b) = (m.zero_extend(x[0], wide()), m.zero_extend(x[1], wide()));
        let one = number(m, b, 1);
        let next = m.add(b, one);
        product(m, a, next, 4)
    });
    check_computed(2, 2, |m, x| {
        let low = number(m, x[0], 1);
        let a = m.concat(x[0], low);
        let (a, b) = (m.zero_extend(a, wide()), m.zero_extend(x[1], wide()));
        product(m, a, b, 6)
    });
}

/// Narrowing that has stopped at its work limit need not have the state value below
/// an extension, and a bound need not have a value when a window is looked for or
/// drawn.
#[test]
fn a_window_is_looked_for_where_narrowing_has_stopped_early() {
    let wide = Width::new(8).unwrap();
    let width = Width::new(4).unwrap();
    for signed in [false, true] {
        let mut m = ModelBuilder::new();
        let block = m.block();
        let [a, b, k] = [(); 3].map(|()| m.variable(width).expr());
        let extend = |m: &mut ModelBuilder, expr| match signed {
            true => m.sign_extend(expr, wide),
            false => m.zero_extend(expr, wide),
        };
        let (a, b, k) = (extend(&mut m, a), extend(&mut m, b), extend(&mut m, k));
        let sum = m.add(a, b);
        let below = match signed {
            true => m.less_signed(k, sum),
            false => m.less(k, sum),
        };
        m.constraint(block, below);
        // The state value between two bounds, which a try does not draw.
        let two = m.constant(wide, 2);
        let end = m.add(a, two);
        let (above, under) = (m.less_equal(a, k), m.less_equal(k, end));
        let either = m.logical_and(above, under);
        let unused = m.variable(width).expr();
        let zero = m.constant(width, 0);
        let flag = m.not_equal(unused, zero);
        let held = m.logical_or(either, flag);
        m.constraint(block, held);
        m.constraint(block, above);
        m.constraint(block, under);
        let model = m.finish();
        let request = Request {
            values: &[Value::Random, Value::Random, Value::Known(3), Value::Random],
            enabled: &[true],
        };
        let Ok(Some((values, Open { constraints, .. }))) = settle(&model, request) else {
            panic!("open");
        };
        for limit in 1..40 {
            let mut work = Budget::new(limit);
            let narrowed = Narrowed::new(&model, &values, &constraints, &mut work);
            let narrowed = narrowed.expect("there are solutions");
            for group in narrowed.groups(&model) {
                let Some(plan) = Plan::new(&model, &narrowed, &group) else {
                    continue;
                };
                let mut buffer = vec![None; model.nodes().len()];
                let mut source = SplitMix64(limit);
                let mut next = move || source.next();
                let mut choose = Uniform::new(&mut next);
                for _ in 0..8 {
                    plan.attempt(&model, &mut buffer, &mut choose);
                }
            }
        }
    }
}

/// Chains with a bound of their own on some of the variables, walked over every try:
/// the pieces and the links between them are exact.
#[test]
fn a_chain_cut_where_the_sets_change_is_drawn_exactly() {
    fn sorted(m: &mut ModelBuilder, x: &[Expr]) -> Vec<Expr> {
        x.windows(2).map(|pair| m.less(pair[0], pair[1])).collect()
    }
    let first = |m: &mut ModelBuilder, x: &[Expr]| {
        let mut all = sorted(m, x);
        let two = number(m, x[0], 2);
        all.push(m.less(x[0], two));
        all
    };
    let last = |m: &mut ModelBuilder, x: &[Expr]| {
        let mut all = sorted(m, x);
        let many = number(m, x[0], 10);
        all.push(m.less(many, x[3]));
        all
    };
    let middle = |m: &mut ModelBuilder, x: &[Expr]| {
        let mut all = sorted(m, x);
        let five = number(m, x[0], 5);
        all.push(m.less(x[2], five));
        all
    };
    let two = |m: &mut ModelBuilder, x: &[Expr]| {
        let mut all = sorted(m, x);
        let (low, high) = (number(m, x[0], 2), number(m, x[0], 12));
        all.extend([m.less(x[0], low), m.less(high, x[3])]);
        all
    };
    for case in [first, last, middle, two] {
        check_small(4, 4, case);
    }
    // The first variable alone, then the others as a chain over their range.
    let alone = check_small(4, 4, |m, x| {
        let mut all = sorted(m, x);
        let one = number(m, x[0], 1);
        all.push(m.less(x[0], one));
        all
    });
    assert_eq!(alone.0, 1, "{alone:?}");
}
