// SPDX-License-Identifier: MIT

//! The exact distribution of one try of a [`Plan`]: every decision it can make is
//! walked, and every solution of the group has to come out with the probability
//! `1 / U` and nothing else may come out (18.5.9).

use std::collections::BTreeMap;

use super::*;
use crate::model::{Model, ModelBuilder};
use crate::narrow::{Group, Narrowed, Work};
use crate::random::Choose;
use crate::reference::{Problem, group_solutions};
use crate::request::{Request, Value};
use crate::settle::{Settled, settle};
use crate::width::Width;

/// The most leaves a tree may have to be walked.
const MAX_LEAVES: usize = 100_000;

/// A [`Choose`] that replays a list of decisions and takes 0 beyond its end.
#[derive(Default)]
struct Decisions {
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
struct Tree {
    /// The total probability of each result of a successful try.
    results: BTreeMap<Vec<u64>, Fraction>,
    miss: Fraction,
    leaves: usize,
}

/// Walks every way a try can go. `None` if there are more than [`MAX_LEAVES`].
fn walk(mut attempt: impl FnMut(&mut Decisions) -> Option<Vec<u64>>) -> Option<Tree> {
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
fn check_tree(tree: &Tree, solutions: &[Vec<u64>], bound: u128) -> Result<(), String> {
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
    let Ok(Settled::Open {
        values,
        constraints,
    }) = settle(model, request)
    else {
        return None;
    };
    Narrowed::new(model, &values, &constraints, &mut Work::default())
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
    let mut computed = 0;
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
                    computed += plan.map_or(0, |plan| plan.computed());
                    largest = largest.max(leaves);
                }
                None => skipped += 1,
            }
        }
    }
    println!(
        "{checked} groups checked, {with_checks} of them with something to check, \
         {skipped} too large; the largest tree has {largest} leaves; {computed} computed variables"
    );
    assert!(with_checks > 0);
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
    m.constraint(divisor_is_zero);
    m.constraint(either);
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
    m.constraint(first);
    // Ranges around every third label.
    let third: Vec<_> = values.iter().step_by(3).map(|&v| v..=v + 1).collect();
    let second = m.inside(x, &third);
    m.constraint(second);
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
    m.constraint(odd);
    let expected: Vec<u64> = values.iter().copied().filter(|v| v % 2 == 1).collect();
    check_listed(&m.finish(), 1, &expected);
}

/// Checks every try of the one group of a model whose variables are all random, and
/// returns the number of variables it computes and its `U`.
fn check_computed(width: u32, variables: usize, constrain: Constrain) -> (usize, u128) {
    let mut m = ModelBuilder::new();
    let width = Width::new(width).unwrap();
    let x: Vec<Expr> = (0..variables).map(|_| m.variable(width).expr()).collect();
    let constraints = constrain(&mut m, &x);
    for &constraint in &constraints {
        m.constraint(constraint);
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
    assert!(check_group(&model, &narrowed, group, "computed").is_some());
    let plan = Plan::new(&model, &narrowed, group).expect("values to draw");
    (plan.computed(), plan.bound().expect("a small group"))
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

/// The sum does not always fit the computed variable below the extension, and the
/// parts of a concatenation come from its two ends.
#[test]
fn a_value_that_does_not_fit_misses() {
    let (computed, bound) = check_computed(3, 3, |m, x| {
        let wide = Width::new(4).unwrap();
        let [a, b, c] = [x[0], x[1], x[2]].map(|x| m.zero_extend(x, wide));
        let sum = m.add(b, c);
        vec![m.equal(a, sum)]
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
    let first = m.less(a, b);
    let second = m.less(b, c);
    m.constraint(first);
    m.constraint(second);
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
