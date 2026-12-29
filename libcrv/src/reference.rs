// SPDX-License-Identifier: MIT

//! The exact answer to a call, by enumeration, to check the solver against, and
//! random problems to check it on.
//!
//! Only what the operators mean is shared with the solver, through
//! [`evaluate`](mod@crate::evaluate). The rules for errors and for disabled
//! constraints are stated again here.

use std::collections::{BTreeMap, BTreeSet};

use std::fmt::Write as _;
use std::sync::atomic::Ordering::Relaxed;

use crate::evaluate::evaluate;
use crate::model::{
    BinaryOperator, ConstraintId, DistItem, Distribution, Expr, Kind, Model, ModelBuilder, Node,
};
use crate::narrow::{Group, Narrowed};
use crate::random::RandomSource;
use crate::request::{ModelId, Part, Request, Value};
use crate::settle::{self, Unsettled, Within, settle_within};
use crate::solver::{SolveError, Solver};
use crate::width::Width;

/// The most bits the random variables may have together.
const MAX_RANDOM_BITS: u32 = 20;

/// Panics unless there is one value per variable, each known value fits its variable,
/// and there is one flag per block.
fn check(model: &Model, request: Request) {
    let variables = model.variables();
    assert_eq!(
        request.values.len(),
        variables.len(),
        "wrong number of values"
    );
    for (number, (&expr, &value)) in variables.iter().zip(request.values).enumerate() {
        if let Value::Known(value) = value {
            let fits = value <= model.width(expr).max_value();
            assert!(fits, "value {value} of variable {number} does not fit");
        }
    }
    assert_eq!(
        request.enabled.len(),
        model.blocks(),
        "wrong number of enable flags"
    );
}

/// What [`settle_within`] makes of all of `model` for a call: the value of every
/// expression and what is left to be solved, `None` if a constraint is false.
pub(crate) fn settle(
    model: &Model,
    request: Request,
) -> Result<Option<(Vec<Value>, settle::Open)>, Unsettled> {
    check(model, request);
    let expressions: Vec<Expr> = (0..model.nodes().len())
        .map(|index| model.expression(index))
        .collect();
    let constraints: Vec<(ConstraintId, Expr)> = model
        .constraints()
        .filter(|&(id, _)| request.enabled[model.block(id).index()])
        .collect();
    let declared: Vec<Expr> = (model.declared().iter())
        .filter(|&&(number, _)| request.values[number] == Value::Random)
        .map(|&(_, inside)| inside)
        .collect();
    let within = Within {
        expressions: &expressions,
        constraints: &constraints,
        declared: &declared,
    };
    let mut values = vec![Value::Random; expressions.len()];
    let open = settle_within(model, request.values, &within, &mut values)?;
    Ok(open.map(|open| (values, open)))
}

/// What a call has to give.
#[derive(Debug, PartialEq, Eq)]
pub(crate) enum Answer {
    /// Evaluating this constraint, the first such one in force, fails whatever the
    /// random variables are (18.5.12).
    Invalid(ConstraintId),
    /// All solutions in ascending order, each with one value per variable, the known
    /// ones included.
    Solutions(Vec<Vec<u64>>),
}

/// What 18.5.12 makes of `expr` before the random variables have values: `Known` is
/// FALSE, TRUE or, beyond Booleans, any other value, and `Random` and `Error` are
/// RANDOM and ERROR.
pub(crate) fn state_value(model: &Model, values: &[Value], expr: Expr) -> Value {
    use Value::{Error, Known, Random};
    let value_of = |expr: Expr| state_value(model, values, expr);
    let (node, width) = &model.nodes()[expr.index()];
    match node {
        Node::Variable(number) => values[*number],
        // Figure 18-3, Conjunction.
        Node::Binary {
            operator: BinaryOperator::LogicalAnd,
            left,
            right,
        } => match (value_of(*left), value_of(*right)) {
            (Known(0), _) | (_, Known(0)) => Known(0),
            (Error, _) | (_, Error) => Error,
            (Random, _) | (_, Random) => Random,
            _ => Known(1),
        },
        // Figure 18-3, Disjunction.
        Node::Binary {
            operator: BinaryOperator::LogicalOr,
            left,
            right,
        } => match (value_of(*left), value_of(*right)) {
            (Known(1), _) | (_, Known(1)) => Known(1),
            (Error, _) | (_, Error) => Error,
            (Random, _) | (_, Random) => Random,
            _ => Known(0),
        },
        // Only the selected operand counts (11.4.11). A random condition may select
        // either, so an error in one of them does not depend on random variables
        // alone, and it is an error as ERROR takes precedence over RANDOM.
        Node::Select {
            condition,
            then,
            otherwise,
        } => match value_of(*condition) {
            Known(1) => value_of(*then),
            Known(_) => value_of(*otherwise),
            Error => Error,
            Random if value_of(*then) == Error || value_of(*otherwise) == Error => Error,
            Random => Random,
        },
        node => {
            // A divisor of 0 that does not depend on random variables is an error
            // (11.4.3) whatever the dividend is.
            let divides_by_zero = matches!(
                node,
                Node::Binary {
                    operator: BinaryOperator::DivideUnsigned
                        | BinaryOperator::RemainderUnsigned
                        | BinaryOperator::DivideSigned
                        | BinaryOperator::RemainderSigned,
                    right,
                    ..
                } if value_of(*right) == Known(0)
            );
            let operands: Vec<Value> = operands(node).into_iter().map(value_of).collect();
            if divides_by_zero || operands.contains(&Error) {
                Error
            } else if operands.contains(&Random) {
                Random
            } else {
                // Every operand is known, so no variable is read.
                let operand = |expr: Expr| match value_of(expr) {
                    Known(value) => (model.width(expr), Some(value)),
                    _ => unreachable!("the operands are known"),
                };
                evaluate(node, *width, &[], operand).map_or(Error, Known)
            }
        }
    }
}

/// The expressions a node uses.
pub(crate) fn operands(node: &Node) -> Vec<Expr> {
    match node {
        Node::Variable(_) | Node::Constant(_) => vec![],
        Node::Unary { operand, .. } => vec![*operand],
        Node::Binary { left, right, .. } => vec![*left, *right],
        Node::Select {
            condition,
            then,
            otherwise,
        } => vec![*condition, *then, *otherwise],
        Node::Inside { value, .. } => vec![*value],
        Node::Table { index, .. } => vec![*index],
        Node::Unique(operands) | Node::Sum(operands) => operands.to_vec(),
    }
}

/// The value of every expression of the model, in the order they were made, for one
/// value per variable. `None` is undefined.
pub(crate) fn evaluate_all(model: &Model, values: &[u64]) -> Vec<Option<u64>> {
    let mut results: Vec<Option<u64>> = Vec::new();
    for (node, width) in model.nodes() {
        let operand = |expr: Expr| (model.width(expr), results[expr.index()]);
        let result = evaluate(node, *width, values, operand);
        results.push(result);
    }
    results
}

/// Every combination of values of the variables that a request allows, in ascending
/// order: known variables have their value and random ones every value, or every
/// one that they were declared to take while random (18.3).
///
/// A variable in error has the value 0. This is only meaningful if no constraint in
/// force is invalid, because then none of them depends on such a variable.
///
/// Panics if the random variables have more than [`MAX_RANDOM_BITS`] bits.
pub(crate) fn combinations(model: &Model, values: &[Value]) -> impl Iterator<Item = Vec<u64>> {
    assert_eq!(
        values.len(),
        model.variables().len(),
        "wrong number of values"
    );
    let mut fixed = vec![0; values.len()];
    let mut random = Vec::new();
    for (number, (&value, &variable)) in values.iter().zip(model.variables()).enumerate() {
        match value {
            Value::Random => random.push((number, model.width(variable))),
            Value::Known(known) => fixed[number] = known,
            Value::Error => {}
        }
    }
    let bits: u32 = random.iter().map(|(_, width)| width.bits()).sum();
    assert!(bits <= MAX_RANDOM_BITS, "{bits} random bits are too many");
    // The expressions that say a random variable has one of its declared values.
    let declared: Vec<Expr> = (model.declared().iter())
        .filter(|&&(number, _)| values[number] == Value::Random)
        .map(|&(_, inside)| inside)
        .collect();
    let combinations = (0..1u64 << bits).map(move |code| {
        let mut combination = fixed.clone();
        // The first random variable takes the highest bits of the code.
        let mut below = bits;
        for &(number, width) in &random {
            below -= width.bits();
            combination[number] = (code >> below) & width.max_value();
        }
        combination
    });
    combinations.filter(move |combination| {
        declared.is_empty() || {
            let results = evaluate_all(model, combination);
            declared.iter().all(|expr| results[expr.index()] == Some(1))
        }
    })
}

/// The condition of each `disable soft` in an enabled block that covers the soft
/// constraint `id`: one made after it, which reads a variable that the constraint
/// reads after the word `soft`.
fn disables(model: &Model, request: Request, id: ConstraintId) -> Vec<Option<Expr>> {
    let Kind::Soft { expr, .. } = *model.kind(id) else {
        return Vec::new();
    };
    let mut pending = vec![expr];
    if let Some(dist) = model.dist(id) {
        pending.extend(dist.parts().filter(|&part| Some(part) != dist.guard));
    }
    let mut read = BTreeSet::new();
    while let Some(expr) = pending.pop() {
        if read.insert(expr.index()) {
            pending.extend(model.node(expr).operands());
        }
    }
    model
        .constraints()
        .filter(|&(later, _)| {
            later.index() > id.index() && request.enabled[model.block(later).index()]
        })
        .filter_map(|(later, _)| match model.kind(later) {
            Kind::DisableSoft {
                guard, variables, ..
            } if variables.iter().any(|v| read.contains(&v.index())) => Some(*guard),
            _ => None,
        })
        .collect()
}

/// Whether a `disable soft` with no condition, or one that is true on state values,
/// covers `id`, so that it is not looked at.
fn left_out(model: &Model, request: Request, id: ConstraintId) -> bool {
    let on = |guard: Expr| state_value(model, request.values, guard) == Value::Known(1);
    disables(model, request, id)
        .into_iter()
        .any(|guard| guard.is_none_or(on))
}

/// The conditions on random variables under which a `disable soft` covers `id`.
fn lifting(model: &Model, request: Request, id: ConstraintId) -> Vec<Expr> {
    disables(model, request, id)
        .into_iter()
        .flatten()
        .filter(|&guard| state_value(model, request.values, guard) == Value::Random)
        .collect()
}

/// The answer to `request`.
pub(crate) fn answer(model: &Model, request: Request) -> Answer {
    let flags = request.enabled.len();
    assert_eq!(flags, model.blocks(), "wrong number of flags");
    // The constraints of a disabled block are not considered at all (18.9).
    let in_force: Vec<(ConstraintId, Expr)> = model
        .constraints()
        .filter(|&(id, _)| request.enabled[model.block(id).index()])
        .collect();
    let state = |expr: Expr| state_value(model, request.values, expr);
    let in_force: Vec<(ConstraintId, Expr)> = in_force
        .into_iter()
        .filter(|&(id, _)| !left_out(model, request, id))
        .collect();
    // A distribution whose condition is not FALSE is an error if anything it reads
    // is one, also what another item's match makes needless (18.3).
    let erroneous = |id| {
        model.dist(id).is_some_and(|dist| {
            let applies = dist
                .guard
                .is_none_or(|guard| state(guard) != Value::Known(0));
            applies && dist.parts().any(|part| state(part) == Value::Error)
        })
    };
    let invalid = in_force
        .iter()
        .find(|&&(id, expr)| state(expr) == Value::Error || erroneous(id));
    if let Some(&(id, _)) = invalid {
        return Answer::Invalid(id);
    }
    let holds = |combination: &Vec<u64>| {
        let results = evaluate_all(model, combination);
        in_force
            .iter()
            .all(|&(id, expr)| model.is_soft(id) || results[expr.index()] == Some(1))
    };
    let mut solutions: Vec<Vec<u64>> = combinations(model, request.values).filter(holds).collect();
    keep_soft(model, request, &in_force, &mut solutions);
    Answer::Solutions(solutions)
}

/// From the highest priority down, keeps each soft constraint of `in_force` that one
/// of the `solutions` left has (18.5.13.1), where a `disable soft` over it has a
/// condition that is 1 as well (18.5.13.2), and leaves only those. Returns the soft
/// constraints that none has.
fn keep_soft(
    model: &Model,
    request: Request,
    in_force: &[(ConstraintId, Expr)],
    solutions: &mut Vec<Vec<u64>>,
) -> Vec<ConstraintId> {
    let mut dropped = Vec::new();
    for &(id, expr) in in_force.iter().rev() {
        if !model.is_soft(id) {
            continue;
        }
        let lifts = lifting(model, request, id);
        let has = |solution: &&Vec<u64>| {
            let results = evaluate_all(model, solution);
            results[expr.index()] == Some(1)
                || lifts.iter().any(|lift| results[lift.index()] == Some(1))
        };
        let with: Vec<Vec<u64>> = solutions.iter().filter(has).cloned().collect();
        if with.is_empty() {
            dropped.push(id);
        } else {
            *solutions = with;
        }
    }
    dropped
}

/// The soft constraints that a call leaves out whose solution is `solution`, in the
/// order they were made: those that cannot be kept, those that a `disable soft`
/// covers, and under a random condition of one those where the solution has it 1.
pub(crate) fn soft_left_out(
    model: &Model,
    request: Request,
    solution: &[u64],
) -> Vec<ConstraintId> {
    let in_force: Vec<(ConstraintId, Expr)> = model
        .constraints()
        .filter(|&(id, _)| request.enabled[model.block(id).index()])
        .collect();
    let (covered, in_force): (Vec<_>, Vec<_>) = in_force
        .into_iter()
        .partition(|&(id, _)| left_out(model, request, id));
    let holds = |combination: &Vec<u64>| {
        let results = evaluate_all(model, combination);
        in_force
            .iter()
            .all(|&(id, expr)| model.is_soft(id) || results[expr.index()] == Some(1))
    };
    let mut solutions: Vec<Vec<u64>> = combinations(model, request.values).filter(holds).collect();
    let mut out = keep_soft(model, request, &in_force, &mut solutions);
    let results = evaluate_all(model, solution);
    out.extend(in_force.iter().map(|&(id, _)| id).filter(|&id| {
        lifting(model, request, id)
            .iter()
            .any(|lift| results[lift.index()] == Some(1))
    }));
    out.extend(
        covered
            .into_iter()
            .map(|(id, _)| id)
            .filter(|&id| model.is_soft(id)),
    );
    out.sort_unstable_by_key(|id| id.index());
    out.dedup();
    out
}

/// The probability of each solution of a call, by enumeration (18.5.3). The
/// distributions weigh one after another, one after those whose expressions have a
/// part in what it reads. For each: what it reads, its condition, weights and bounds,
/// takes each of its values in proportion to the solutions left with it. Then, under a
/// condition that is true, an item with a weight above 0 that some such solution
/// matches, in proportion to its weight, then a value of the expression among those of
/// such solutions, all equally likely. The solutions left after the last are equally
/// likely. Empty if there is no solution.
///
/// This is not what a call does with distributions that constraints connect where none
/// reads another: those are met together.
pub(crate) fn weighted(model: &Model, request: Request) -> Vec<(Vec<u64>, f64)> {
    let Answer::Solutions(solutions) = answer(model, request) else {
        panic!("no constraint is invalid");
    };
    let evaluated: Vec<_> = (solutions.iter())
        .map(|solution| evaluate_all(model, solution))
        .collect();
    let mut probabilities = vec![0.0; solutions.len()];
    let all: Vec<usize> = (0..solutions.len()).collect();
    let dists = in_reading_order(model, request, evaluated.first());
    distribute(model, &evaluated, &all, &dists, 1.0, &mut probabilities);
    (solutions.into_iter().zip(probabilities))
        .filter(|&(_, probability)| probability > 0.0)
        .collect()
}

/// The variables below `exprs`.
fn variables_under(model: &Model, exprs: impl Iterator<Item = Expr>) -> BTreeSet<usize> {
    let mut pending: Vec<Expr> = exprs.collect();
    let mut below = BTreeSet::new();
    while let Some(expr) = pending.pop() {
        if below.insert(expr.index()) {
            pending.extend(model.node(expr).operands());
        }
    }
    below.retain(|&at| matches!(model.nodes()[at].0, Node::Variable(_)));
    below
}

/// A distribution with the random conditions under which a `disable soft` covers it,
/// so that it does not weigh where one is 1.
type Weighs<'a> = (&'a Distribution, Vec<Expr>);

/// The enabled distributions, each after those whose expressions have a part in what
/// it reads: a variable of theirs is one that it reads, or constraints connect the
/// two without the variables of its own expression. A soft one that is left out holds
/// in no solution, a kept one in all, so in `first` or not.
fn in_reading_order<'a>(
    model: &'a Model,
    request: Request,
    first: Option<&Vec<Option<u64>>>,
) -> Vec<Weighs<'a>> {
    let enabled = |id: ConstraintId| request.enabled[model.block(id).index()];
    let hard: Vec<BTreeSet<usize>> = model
        .constraints()
        .filter(|&(id, _)| enabled(id) && model.dist(id).is_none())
        .map(|(_, expr)| variables_under(model, std::iter::once(expr)))
        .collect();
    let random = |&at: &usize| {
        let number = variable_number(model, model.expression(at));
        request.values[number] == Value::Random
    };
    let reads = |(reader, lifts): &Weighs, (other, _): &Weighs| {
        let own = variables_under(model, std::iter::once(reader.expr));
        let written = variables_under(model, std::iter::once(other.expr));
        let inputs = reader.inputs().chain(lifts.iter().copied());
        let mut read = variables_under(model, inputs);
        read.retain(random);
        if !read.is_disjoint(&written) {
            return true;
        }
        read.retain(|at| !own.contains(at));
        loop {
            let before = read.len();
            for set in &hard {
                let others = || set.iter().filter(|&at| !own.contains(at));
                if others().any(|at| read.contains(at)) {
                    read.extend(others());
                }
            }
            if read.len() == before {
                break;
            }
        }
        read.iter().any(|at| written.contains(at))
    };
    let mut left: Vec<Weighs> = model
        .constraints()
        .filter(|&(id, _)| enabled(id) && !left_out(model, request, id))
        .filter_map(|(id, expr)| {
            let dist = model.dist(id)?;
            let lifts = lifting(model, request, id);
            let kept = first.is_some_and(|r| {
                r[expr.index()] == Some(1) || lifts.iter().any(|l| r[l.index()] == Some(1))
            });
            (!model.is_soft(id) || kept).then_some((dist, lifts))
        })
        .collect();
    let mut ordered = Vec::new();
    while !left.is_empty() {
        let free = |at: usize| {
            let others = left.iter().enumerate();
            let mut others = others.filter(|&(other, _)| other != at);
            !others.any(|(_, other)| reads(&left[at], other))
        };
        let next: Vec<usize> = (0..left.len()).filter(|&at| free(at)).collect();
        assert!(!next.is_empty(), "distributions that read each other");
        ordered.extend(next.iter().map(|&at| left[at].clone()));
        let mut at = 0;
        left.retain(|_| {
            at += 1;
            !next.contains(&(at - 1))
        });
    }
    ordered
}

/// Adds `mass` to the probabilities of the solutions in `set`, as the distributions
/// `dists` split it.
fn distribute(
    model: &Model,
    evaluated: &[Vec<Option<u64>>],
    set: &[usize],
    dists: &[Weighs],
    mass: f64,
    probabilities: &mut [f64],
) {
    let Some(((dist, lifts), rest)) = dists.split_first() else {
        for &number in set {
            probabilities[number] += mass / set.len() as f64;
        }
        return;
    };
    // The solutions by what the distribution reads.
    let mut drawn: BTreeMap<Vec<Option<u64>>, Vec<usize>> = BTreeMap::new();
    for &number in set {
        let inputs = dist.inputs().chain(lifts.iter().copied());
        let inputs = inputs.map(|expr| evaluated[number][expr.index()]);
        drawn.entry(inputs.collect()).or_default().push(number);
    }
    for group in drawn.values() {
        let share = mass * group.len() as f64 / set.len() as f64;
        let results = &evaluated[group[0]];
        let lifted = lifts.iter().any(|l| results[l.index()] == Some(1));
        if lifted || dist.guard.is_some_and(|g| results[g.index()] == Some(0)) {
            distribute(model, evaluated, group, rest, share, probabilities);
            continue;
        }
        let value = |expr: Expr| results[expr.index()].expect("a defined input");
        let mut within: Vec<(Vec<usize>, f64)> = Vec::new();
        let mut total = 0.0;
        for (item, &matches) in dist.items.iter().zip(&dist.matches) {
            let (weight, range) = match *item {
                DistItem::Matching {
                    weight,
                    bounds,
                    each,
                    ..
                } => (weight, each.then_some(bounds)),
                DistItem::Default { weight } => (weight, None),
            };
            // The solutions that match, by the value of the expression.
            let mut values: BTreeMap<u64, Vec<usize>> = BTreeMap::new();
            for &number in group {
                let results = &evaluated[number];
                if results[matches.index()] == Some(1) {
                    let value = results[dist.expr.index()].expect("a defined expression");
                    values.entry(value).or_default().push(number);
                }
            }
            if values.is_empty() {
                continue;
            }
            let size = range.map_or(1.0, |(low, high)| {
                let mask = model.width(low).max_value();
                (value(high).wrapping_sub(value(low)) & mask) as f64 + 1.0
            });
            let weight = value(weight) as f64 * size;
            total += weight;
            let each = weight / values.len() as f64;
            within.extend(values.into_values().map(|numbers| (numbers, each)));
        }
        for (numbers, part) in within {
            if part > 0.0 {
                let mass = share * part / total;
                distribute(model, evaluated, &numbers, rest, mass, probabilities);
            }
        }
    }
}

/// The only value of an expression, if its domain has one and it is defined.
fn single(narrowed: &Narrowed, expr: Expr) -> Option<u64> {
    let domain = narrowed.domain(expr);
    if domain.may_be_undefined {
        None
    } else {
        domain.values.as_single()
    }
}

/// The number of the variable that `expr` is.
pub(crate) fn variable_number(model: &Model, expr: Expr) -> usize {
    match model.nodes()[expr.index()].0 {
        Node::Variable(number) => number,
        ref node => panic!("{node:?} is not a variable"),
    }
}

/// The value of `expr` when the variables of `group` have the values `assignment`
/// gives them, one per variable of the model. An operand with a single value is that
/// value, so that no variable outside the group is read.
fn value_in_group(
    model: &Model,
    narrowed: &Narrowed,
    group: &Group,
    assignment: &[u64],
    expr: Expr,
) -> Option<u64> {
    let (node, width) = &model.nodes()[expr.index()];
    if let Node::Variable(_) = node {
        assert!(
            group.variables.contains(&expr),
            "{expr:?} is read by another group than its own"
        );
    }
    let operand = |operand: Expr| {
        let value = single(narrowed, operand)
            .or_else(|| value_in_group(model, narrowed, group, assignment, operand));
        (model.width(operand), value)
    };
    evaluate(node, *width, assignment, operand)
}

/// The solutions of a group: the combinations of its variables' domain values for
/// which every unsettled node has a value that its domain contains. Each has one value
/// per variable of the group, in that order, and they are ascending.
///
/// Panics if the variables have more than [`MAX_RANDOM_BITS`] bits together.
pub(crate) fn group_solutions(model: &Model, narrowed: &Narrowed, group: &Group) -> Vec<Vec<u64>> {
    let mut combinations = vec![Vec::new()];
    let mut size = 1;
    for &variable in &group.variables {
        let values = &narrowed.domain(variable).values;
        size *= values.count();
        assert!(size <= 1 << MAX_RANDOM_BITS, "too many combinations");
        let count = u64::try_from(values.count()).expect("few values");
        combinations = combinations
            .iter()
            .flat_map(|combination: &Vec<u64>| {
                (0..count).map(move |index| {
                    let mut combination = combination.clone();
                    combination.push(values.nth(index));
                    combination
                })
            })
            .collect();
    }
    let mut assignment = vec![0; model.variables().len()];
    combinations.retain(|combination| {
        for (&variable, &value) in group.variables.iter().zip(combination) {
            assignment[variable_number(model, variable)] = value;
        }
        group.unsettled.iter().all(|&expr| {
            let value = value_in_group(model, narrowed, group, &assignment, expr);
            narrowed.domain(expr).contains(value)
        })
    });
    combinations
}

/// Runs `each` for every seed, on all cores. A test over many random problems takes a
/// fraction of the time that way.
pub(crate) fn for_seeds(seeds: std::ops::Range<u64>, each: impl Fn(u64) + Sync) {
    let next = std::sync::atomic::AtomicU64::new(seeds.start);
    let work = || loop {
        let seed = next.fetch_add(1, Relaxed);
        if seed >= seeds.end {
            break;
        }
        each(seed);
    };
    let threads = std::thread::available_parallelism().map_or(1, usize::from);
    std::thread::scope(|scope| {
        for _ in 0..threads {
            scope.spawn(work);
        }
    });
}

/// Gives the same problems and random words on every run.
pub(crate) use crate::random::SplitMix64;

impl SplitMix64 {
    /// A value from 0 to `count - 1`. The bias of the remainder does not matter here.
    pub(crate) fn below(&mut self, count: u64) -> u64 {
        self.next() % count
    }
}

/// A random problem: a model and one call's values for it.
pub(crate) struct Problem {
    pub(crate) model: Model,
    pub(crate) values: Vec<Value>,
    pub(crate) enabled: Vec<bool>,
    /// Everything about the problem, for failure messages.
    pub(crate) description: String,
}

impl Problem {
    /// The problem with this number.
    pub(crate) fn generate(seed: u64) -> Problem {
        let mut generator = Generator {
            random: SplitMix64(seed),
            builder: ModelBuilder::new(),
            variables: Vec::new(),
            made: Vec::new(),
        };
        // In one problem of three the variables have one width, so that `unique` can
        // take many of them.
        let common = (generator.random.below(3) == 0).then(|| width(2 + generator.random.below(3)));
        for _ in 0..3 + generator.random.below(3) {
            let variable = generator.variable(common);
            generator.variables.push(variable);
        }
        // Drawn from their own stream, so that how the constraints are put in blocks
        // does not change what they are.
        let mut grouping = SplitMix64(!seed);
        let blocks: Vec<_> = (0..3).map(|_| generator.builder.block()).collect();
        for number in 0..1 + generator.random.below(3) {
            let constraint = generator.constraint();
            // Mostly a block of its own, and now and then an earlier one.
            let block = match grouping.below(3) {
                0 => grouping.below(number + 1),
                _ => number,
            };
            generator
                .builder
                .constraint(blocks[block as usize], constraint);
        }
        let Generator {
            mut random,
            builder,
            variables,
            ..
        } = generator;
        let model = builder.finish();
        let values: Vec<Value> = variables
            .iter()
            .map(|&variable| match random.below(20) {
                0 => Value::Error,
                1..=5 => Value::Known(random.below(model.width(variable).max_value() + 1)),
                _ => Value::Random,
            })
            .collect();
        let enabled: Vec<bool> = (0..model.blocks()).map(|_| random.below(10) != 0).collect();
        let mut description = format!("problem {seed}\n");
        for (number, (node, width)) in model.nodes().iter().enumerate() {
            let bits = width.bits();
            writeln!(description, "  {number}, {bits} bits: {node:?}").unwrap();
        }
        let constraints: Vec<_> = model
            .constraints()
            .map(|(id, expr)| (expr, model.block(id)))
            .collect();
        writeln!(description, "  constraints: {constraints:?}").unwrap();
        let declared = model.declared();
        writeln!(description, "  declared: {declared:?}").unwrap();
        writeln!(description, "  values: {values:?}").unwrap();
        writeln!(description, "  enabled: {enabled:?}").unwrap();
        Problem {
            model,
            values,
            enabled,
            description,
        }
    }

    /// The call's values.
    pub(crate) fn request(&self) -> Request<'_> {
        Request {
            values: &self.values,
            enabled: &self.enabled,
        }
    }
}

/// Requires `expr` in a block of its own, so that a test has one flag per
/// constraint.
pub(crate) fn require(builder: &mut ModelBuilder, expr: Expr) -> ConstraintId {
    let block = builder.block();
    builder.constraint(block, expr)
}

/// A solver of one model, to call it with a request.
pub(crate) struct One {
    solver: Solver,
    id: ModelId,
}

impl One {
    pub(crate) fn new(model: Model) -> One {
        let mut solver = Solver::new();
        let id = solver.add(model);
        One { solver, id }
    }

    pub(crate) fn model(&self) -> &Model {
        self.solver.model(self.id)
    }

    /// [`Solver::solve`] for the one part.
    pub(crate) fn solve(
        &mut self,
        request: Request<'_>,
        random: &mut impl RandomSource,
    ) -> Result<Option<&[u64]>, SolveError> {
        let part = Part {
            model: self.id,
            values: request.values,
            enabled: request.enabled,
            links: &[],
        };
        self.solver.solve(&[part], random)
    }

    /// [`Solver::left_out`], all of the one part.
    pub(crate) fn left_out(&self) -> Vec<ConstraintId> {
        let left_out = self.solver.left_out().iter();
        left_out.map(|&(_, constraint)| constraint).collect()
    }
}

/// Makes the expressions of a [`Problem`].
struct Generator {
    random: SplitMix64,
    builder: ModelBuilder,
    variables: Vec<Expr>,
    /// The operators made so far, to be used again.
    made: Vec<Expr>,
}

impl Generator {
    /// A width from 1 to 4 bits.
    fn width(&mut self) -> Width {
        width(1 + self.random.below(4))
    }

    /// A new variable of the `common` width or else any, in about one case in five
    /// with declared values.
    fn variable(&mut self, common: Option<Width>) -> Expr {
        let width = common.unwrap_or_else(|| self.width());
        let variable = if self.random.below(5) == 0 {
            let ranges: Vec<_> = (0..1 + self.random.below(3))
                .map(|_| {
                    let start = self.random.below(width.max_value() + 1);
                    let length = self.random.below(width.max_value() + 1 - start);
                    start..=start + length
                })
                .collect();
            self.builder.variable_in(width, &ranges)
        } else {
            self.builder.variable(width)
        };
        variable.expr()
    }

    /// A Boolean to require: in one case of four a `unique` or a bound on a sum of
    /// variables, and otherwise in three cases of five one that can determine a
    /// variable, or a comparison, an implication or a connective.
    ///
    /// A `unique` can come with more constraints, which are added here.
    fn constraint(&mut self) -> Expr {
        if self.random.below(8) == 0
            && let Some(chain) = self.chain()
        {
            return chain;
        }
        if self.random.below(4) == 0 {
            if self.random.below(2) == 0
                && let Some(unique) = self.unique()
            {
                return unique;
            }
            return self.total();
        }
        if self.random.below(5) < 3 {
            let equation = self.equation();
            return match self.random.below(6) {
                0 => {
                    let condition = self.boolean(1);
                    self.builder.implies(condition, equation)
                }
                1 => {
                    let other = self.boolean(1);
                    self.builder.logical_or(equation, other)
                }
                _ => equation,
            };
        }
        match self.random.below(6) {
            0..=2 => self.comparison(2),
            3 => {
                let (left, right) = (self.boolean(2), self.boolean(2));
                self.builder.implies(left, right)
            }
            _ => self.connective(2),
        }
    }

    /// From `least` to `most` different variables among `from`, in random order.
    fn choose(&mut self, mut from: Vec<Expr>, least: u64, most: u64) -> Vec<Expr> {
        let count = least + self.random.below(most.min(from.len() as u64) - least + 1);
        for at in 0..count as usize {
            let other = at + self.random.below((from.len() - at) as u64) as usize;
            from.swap(at, other);
        }
        from.truncate(count as usize);
        from
    }

    /// Comparisons between the neighbors of 3 to 5 variables of one width, strict or
    /// not and of one order, which a plan can draw as a chain. All but the last are
    /// required here. `None` if no three variables have the width chosen.
    fn chain(&mut self) -> Option<Expr> {
        let number = self.random.below(self.variables.len() as u64) as usize;
        let width = self.builder.width(self.variables[number]);
        let builder = &self.builder;
        let same: Vec<Expr> = self
            .variables
            .iter()
            .copied()
            .filter(|&variable| builder.width(variable) == width)
            .collect();
        if same.len() < 3 {
            return None;
        }
        let operands = self.choose(same, 3, 5);
        let signed = self.random.below(3) == 0;
        let links: Vec<Expr> = operands
            .windows(2)
            .map(|pair| {
                let (left, right) = (pair[0], pair[1]);
                match (self.random.below(2) == 0, signed) {
                    (true, false) => self.builder.less(left, right),
                    (false, false) => self.builder.less_equal(left, right),
                    (true, true) => self.builder.less_signed(left, right),
                    (false, true) => self.builder.less_equal_signed(left, right),
                }
            })
            .collect();
        let (&last, before) = links.split_last().expect("two links");
        for &link in before {
            require(&mut self.builder, link);
        }
        Some(last)
    }

    /// `unique` over 2 to 5 variables of one width, sometimes with an expression
    /// among them. Some of the variables get a constraint on their values, so that
    /// their sets differ in size and lie in each other. `None` if no two variables
    /// have the width chosen.
    fn unique(&mut self) -> Option<Expr> {
        let number = self.random.below(self.variables.len() as u64) as usize;
        let width = self.builder.width(self.variables[number]);
        let builder = &self.builder;
        let same: Vec<Expr> = self
            .variables
            .iter()
            .copied()
            .filter(|&variable| builder.width(variable) == width)
            .collect();
        if same.len() < 2 {
            return None;
        }
        let mut operands = self.choose(same, 2, 5);
        for &variable in &operands {
            if self.random.below(4) == 0 {
                // Ranges from 0 lie in each other.
                let start = if self.random.below(2) == 0 {
                    0
                } else {
                    self.random.below(width.max_value() + 1)
                };
                let end = start + self.random.below(width.max_value() + 1 - start);
                let inside = self.builder.inside(variable, &[start..=end, end..=end]);
                require(&mut self.builder, inside);
            }
        }
        if self.random.below(5) == 0 {
            operands.push(self.expression(width, 1));
        }
        Some(self.builder.unique(&operands))
    }

    /// A sum of extensions of 2 to 5 variables, compared with a constant. In half of
    /// these the variables are zero extended, and the sum is wide enough that it
    /// cannot wrap unless a term is repeated or is not such an extension. In the
    /// other half they are sign extended and compared signed, as sums of `byte` are
    /// (11.4.3.1).
    fn total(&mut self) -> Expr {
        let variables = self.choose(self.variables.clone(), 2, 5);
        let builder = &self.builder;
        let widths = variables.iter().map(|&v| builder.width(v));
        let width = width(3 + u64::from(widths.map(Width::bits).max().expect("a variable")));
        let signed = self.random.below(2) == 0;
        // The least and the largest total of the extensions.
        let (mut smallest, mut largest) = (0, 0);
        let mut terms = Vec::with_capacity(variables.len() + 1);
        for variable in variables {
            let values = self.builder.width(variable).max_value();
            terms.push(if signed {
                smallest += values / 2 + 1;
                largest += values / 2;
                self.builder.sign_extend(variable, width)
            } else {
                largest += values;
                self.builder.zero_extend(variable, width)
            });
        }
        match self.random.below(8) {
            0 => {
                let constant = self.random.below(4);
                largest += constant;
                terms.push(self.builder.constant(width, constant));
            }
            1 => terms.push(terms[0]),
            2 => terms.push(self.expression(width, 1)),
            _ => {}
        }
        let total = self.builder.sum(width, &terms);
        self.made.push(total);
        // Two's complement if the sum is signed.
        let bound = self
            .random
            .below(smallest + largest + 1)
            .wrapping_sub(smallest);
        let bound = bound & width.max_value();
        let constant = self.builder.constant(width, bound);
        match self.random.below(4) {
            0 => self.builder.equal(total, constant),
            1 if signed => self.builder.less_signed(total, constant),
            2 if signed => self.builder.less_signed(constant, total),
            1 => self.builder.less(total, constant),
            2 => self.builder.less(constant, total),
            _ => {
                let end = bound + self.random.below(4).min(width.max_value() - bound);
                self.builder.inside(total, &[bound..=end, 0..=0])
            }
        }
    }

    /// `invertible == expression`, where the left side determines a variable in it
    /// from the other operands, as a solver may use to compute that variable.
    fn equation(&mut self) -> Expr {
        let number = self.random.below(self.variables.len() as u64) as usize;
        let bits = u64::from(self.builder.width(self.variables[number]).bits());
        // Sometimes wider than the variable, which then is extended.
        let width = width(bits + self.random.below(6).saturating_sub(3));
        let left = self.invertible(width, 2);
        let right = if self.random.below(3) == 0 {
            self.invertible(width, 1)
        } else {
            self.holder(width)
        };
        let equation = self.builder.equal(left, right);
        self.made.push(equation);
        equation
    }

    /// An expression of width `width` with a path down to a variable along which each
    /// operator gives different results for different values of the next operand.
    fn invertible(&mut self, width: Width, depth: u32) -> Expr {
        if depth == 0 || self.random.below(3) == 0 {
            return self.holder(width);
        }
        let depth = depth - 1;
        let bits = u64::from(width.bits());
        let operator = self.random.below(7);
        if operator == 5 && bits > 1 {
            // The path goes through either part of a concatenation.
            let low = 1 + self.random.below(bits - 1);
            let (high, low) = (self::width(bits - low), self::width(low));
            let (high, low) = if self.random.below(2) == 0 {
                (self.invertible(high, depth), self.expression(low, 1))
            } else {
                (self.expression(high, 1), self.invertible(low, depth))
            };
            return self.builder.concat(high, low);
        }
        let next = self.invertible(width, depth);
        let expr = match operator {
            0 => self.builder.not(next),
            1 => {
                let other = self.expression(width, 1);
                if self.random.below(2) == 0 {
                    self.builder.subtract(next, other)
                } else {
                    self.builder.subtract(other, next)
                }
            }
            2 => {
                let other = self.expression(width, 1);
                self.builder.xor(next, other)
            }
            3 => {
                let mut terms = vec![next];
                for _ in 0..1 + self.random.below(2) {
                    // A repeated term is not determined by the sum.
                    let term = if self.random.below(4) == 0 {
                        next
                    } else {
                        self.expression(width, 1)
                    };
                    terms.push(term);
                }
                self.builder.sum(width, &terms)
            }
            4 => {
                // Mostly an odd factor, which is what makes a product invertible.
                let mut factor = self.random.below(width.max_value() + 1);
                if self.random.below(4) != 0 {
                    factor |= 1;
                }
                let factor = self.builder.constant(width, factor);
                self.builder.multiply(next, factor)
            }
            5 => self.builder.not(next),
            _ => {
                let chosen = self.random.below(2);
                let condition = self.builder.constant(Width::BOOLEAN, chosen);
                let other = self.expression(width, 1);
                if chosen == 1 {
                    self.builder.select(condition, next, other)
                } else {
                    self.builder.select(condition, other, next)
                }
            }
        };
        self.made.push(expr);
        expr
    }

    /// A variable of at most `width`, extended to it, or a leaf if there is none.
    fn holder(&mut self, width: Width) -> Expr {
        let builder = &self.builder;
        let fitting: Vec<Expr> = self
            .variables
            .iter()
            .copied()
            .filter(|&variable| builder.width(variable) <= width)
            .collect();
        if fitting.is_empty() {
            return self.leaf(width);
        }
        let variable = fitting[self.random.below(fitting.len() as u64) as usize];
        if self.builder.width(variable) == width {
            variable
        } else if self.random.below(2) == 0 {
            self.builder.zero_extend(variable, width)
        } else {
            self.builder.sign_extend(variable, width)
        }
    }

    /// A comparison of two expressions of depth up to `depth`.
    fn comparison(&mut self, depth: u32) -> Expr {
        let width = self.width();
        let (left, right) = (self.expression(width, depth), self.expression(width, depth));
        let builder = &mut self.builder;
        let comparison = match self.random.below(6) {
            0 => builder.equal(left, right),
            1 => builder.not_equal(left, right),
            2 => builder.less(left, right),
            3 => builder.less_equal(left, right),
            4 => builder.less_signed(left, right),
            _ => builder.less_equal_signed(left, right),
        };
        self.made.push(comparison);
        comparison
    }

    /// An operator on Booleans of depth up to `depth`.
    fn connective(&mut self, depth: u32) -> Expr {
        let (left, right) = (self.boolean(depth), self.boolean(depth));
        match self.random.below(5) {
            0 => self.builder.logical_and(left, right),
            1 => self.builder.logical_or(left, right),
            2 => self.builder.implies(left, right),
            3 => self.builder.equivalent(left, right),
            _ => self.builder.logical_not(left),
        }
    }

    /// A Boolean of depth up to `depth`.
    fn boolean(&mut self, depth: u32) -> Expr {
        if depth == 0 {
            return self.leaf(Width::BOOLEAN);
        }
        match self.random.below(8) {
            0..=2 => self.comparison(depth - 1),
            3 => self.connective(depth - 1),
            4 => {
                let width = self.width();
                let value = self.expression(width, depth - 1);
                let ranges: Vec<_> = (0..1 + self.random.below(3))
                    .map(|_| {
                        // A start above the end makes an empty range.
                        let start = self.random.below(width.max_value() + 1);
                        start..=self.random.below(width.max_value() + 1)
                    })
                    .collect();
                self.builder.inside(value, &ranges)
            }
            5 => {
                let width = self.width();
                let operands = self.expressions(width, depth - 1, 1);
                self.builder.unique(&operands)
            }
            _ => self.expression(Width::BOOLEAN, depth),
        }
    }

    /// From `least` to 4 expressions of width `width`.
    fn expressions(&mut self, width: Width, depth: u32, least: u64) -> Vec<Expr> {
        let count = least + self.random.below(5 - least);
        (0..count).map(|_| self.expression(width, depth)).collect()
    }

    /// A variable brought to `width`, or a constant.
    fn leaf(&mut self, width: Width) -> Expr {
        if self.random.below(4) == 0 {
            let value = self.random.below(width.max_value() + 1);
            return self.builder.constant(width, value);
        }
        let number = self.random.below(self.variables.len() as u64) as usize;
        let variable = self.variables[number];
        if self.builder.width(variable) >= width {
            self.builder.truncate(variable, width)
        } else if self.random.below(2) == 0 {
            self.builder.zero_extend(variable, width)
        } else {
            self.builder.sign_extend(variable, width)
        }
    }

    /// In about one case in eight, an expression of width `width` made before, so
    /// that problems share subexpressions within and between constraints.
    fn earlier(&mut self, width: Width) -> Option<Expr> {
        if self.random.below(8) != 0 {
            return None;
        }
        let builder = &self.builder;
        let fitting: Vec<Expr> = self
            .made
            .iter()
            .copied()
            .filter(|&expr| builder.width(expr) == width)
            .collect();
        let count = fitting.len() as u64;
        (count > 0).then(|| fitting[self.random.below(count) as usize])
    }

    /// An expression of width `width` and depth up to `depth`, which may have been
    /// made before and then can be deeper.
    fn expression(&mut self, width: Width, depth: u32) -> Expr {
        if let Some(expr) = self.earlier(width) {
            return expr;
        }
        let expr = self.new_expression(width, depth);
        self.made.push(expr);
        expr
    }

    /// An [`expression`](Self::expression) with a new operator or leaf at the top.
    fn new_expression(&mut self, width: Width, depth: u32) -> Expr {
        if depth == 0 || self.random.below(3) == 0 {
            return self.leaf(width);
        }
        let depth = depth - 1;
        let bits = u64::from(width.bits());
        match self.random.below(20) {
            operator @ 0..=9 => {
                let (left, right) = (self.expression(width, depth), self.expression(width, depth));
                let builder = &mut self.builder;
                match operator {
                    0 => builder.add(left, right),
                    1 => builder.subtract(left, right),
                    2 => builder.multiply(left, right),
                    3 => builder.divide_unsigned(left, right),
                    4 => builder.remainder_unsigned(left, right),
                    5 => builder.divide_signed(left, right),
                    6 => builder.remainder_signed(left, right),
                    7 => builder.and(left, right),
                    8 => builder.or(left, right),
                    _ => builder.xor(left, right),
                }
            }
            10 => {
                let value = self.expression(width, depth);
                self.builder.not(value)
            }
            11 => {
                let value = self.expression(width, depth);
                let amount_width = self.width();
                let amount = self.expression(amount_width, depth);
                match self.random.below(3) {
                    0 => self.builder.shift_left(value, amount),
                    1 => self.builder.shift_right(value, amount),
                    _ => self.builder.shift_right_signed(value, amount),
                }
            }
            12 if bits > 1 => {
                let low = 1 + self.random.below(bits - 1);
                let high = self.expression(self::width(bits - low), depth);
                let low = self.expression(self::width(low), depth);
                self.builder.concat(high, low)
            }
            13 => {
                let narrow = self::width(1 + self.random.below(bits));
                let value = self.expression(narrow, depth);
                if self.random.below(2) == 0 {
                    self.builder.zero_extend(value, width)
                } else {
                    self.builder.sign_extend(value, width)
                }
            }
            14 => {
                let wide = self::width(bits + self.random.below(3));
                let value = self.expression(wide, depth);
                self.builder.truncate(value, width)
            }
            15 => {
                let condition = self.boolean(depth);
                let then = self.expression(width, depth);
                let otherwise = self.expression(width, depth);
                self.builder.select(condition, then, otherwise)
            }
            16 => {
                let index_width = self.width();
                let index = self.expression(index_width, depth);
                // Often fewer entries than the index has values.
                let entries: Vec<u64> = (0..1 + self.random.below(index_width.max_value() + 1))
                    .map(|_| self.random.below(width.max_value() + 1))
                    .collect();
                self.builder.table(index, width, &entries)
            }
            17 => {
                let value_width = self.width();
                let value = self.expression(value_width, depth);
                self.builder.count_ones(value, width)
            }
            18 => {
                let operands = self.expressions(width, depth, 0);
                self.builder.sum(width, &operands)
            }
            _ if width == Width::BOOLEAN => self.boolean(depth + 1),
            _ => self.leaf(width),
        }
    }
}

/// The width of `bits` bits, from 1 to 64.
fn width(bits: u64) -> Width {
    u32::try_from(bits)
        .ok()
        .and_then(Width::new)
        .expect("a width from 1 to 64 bits")
}

/// Draws `draws` calls of the model and tests with Pearson's chi-square that each
/// combination comes out with its probability, and no other.
pub(crate) fn assert_distribution(
    name: &str,
    model: Model,
    values: &[Value],
    expected: &[(Vec<u64>, f64)],
    draws: u32,
) {
    let enabled = vec![true; model.blocks()];
    let request = Request {
        values,
        enabled: &enabled,
    };
    let mut solver = One::new(model);
    let mut source = SplitMix64(1);
    let mut random = move || source.next();
    let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
    for _ in 0..draws {
        let drawn = solver.solve(request, &mut random);
        let drawn = drawn.unwrap_or_else(|error| panic!("{name}: {error}"));
        let Some(drawn) = drawn else {
            assert!(expected.is_empty(), "{name}: no solution");
            return;
        };
        *counts.entry(drawn.to_vec()).or_default() += 1;
    }
    assert!(
        !expected.is_empty(),
        "{name}: {counts:?}, but there is no solution"
    );
    for drawn in counts.keys() {
        let listed = expected.iter().any(|(values, _)| values == drawn);
        assert!(listed, "{name}: {drawn:?} cannot come out");
    }
    let statistic: f64 = expected
        .iter()
        .map(|(values, probability)| {
            let mean = f64::from(draws) * probability;
            let count = counts.get(values).copied().unwrap_or(0);
            (f64::from(count) - mean).powi(2) / mean
        })
        .sum();
    // As in the tests of `solver`: a failure by chance has probability 1e-6.
    let freedom = (expected.len() - 1).max(1) as f64;
    let spread = 2.0 / (9.0 * freedom);
    let limit = freedom * (1.0 - spread + 4.753 * spread.sqrt()).powi(3);
    assert!(
        statistic < limit,
        "{name}: {statistic} exceeds {limit}: {counts:?}"
    );
}
