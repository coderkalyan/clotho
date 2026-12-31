// SPDX-License-Identifier: MIT

//! The exact answer to a call, by enumeration, to check the solver against, and
//! random problems to check it on.
//!
//! Only what the operators mean is shared with the solver, through
//! [`evaluate`](mod@crate::evaluate). The rules for errors and for disabled
//! constraints are stated again here.

use std::collections::BTreeMap;

use std::fmt::Write as _;
use std::sync::atomic::Ordering::Relaxed;

use crate::evaluate::evaluate;
use crate::model::{
    BinaryOperator, ConstraintId, DistItem, Distribution, Expr, Model, ModelBuilder, Node, Soft,
    SoftKind,
};
use crate::narrow::{Group, Narrowed};
use crate::random::RandomSource;
use crate::request::{Cause, ModelId, Part, Request, Value};
use crate::settle::{Unsettled, Within, settle_within};
use crate::soft::SoftOutcome;
use crate::solver::{Solution, SolveError, Solver};
use crate::width::Width;

/// The items as `inside` compares them, where the expression and what it is compared
/// with have one type.
impl ModelBuilder {
    /// `value := weight` on `left`.
    pub(crate) fn value_item(&mut self, left: Expr, value: Expr, weight: Expr) -> DistItem {
        let matches = self.equal(left, value);
        DistItem::Value {
            matches,
            value,
            weight,
        }
    }

    /// `[low:high] := weight` on `left`, or `:/ weight` without `each`.
    pub(crate) fn range_item(
        &mut self,
        left: Expr,
        [low, high]: [Expr; 2],
        weight: Expr,
        signed: bool,
        each: bool,
    ) -> DistItem {
        let matches = self.in_range(left, low, high, signed);
        DistItem::Range {
            matches,
            low,
            high,
            weight,
            signed,
            each,
        }
    }

    /// `default :/ weight` of an expression that nothing widens.
    pub(crate) fn default_item(&mut self, weight: Expr) -> DistItem {
        let within = self.constant(Width::BOOLEAN, 1);
        DistItem::Default { within, weight }
    }
}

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

/// What is left of the hard constraints of a call once it is settled.
pub(crate) struct Open {
    /// Those that depend on random variables, in the order they were made, then the
    /// declarations in force.
    pub(crate) constraints: Vec<Expr>,
}

/// What [`settle_within`] makes of all of `model` for a call: the value of every
/// expression and what is left to be solved, `None` if a constraint is false.
pub(crate) fn settle(
    model: &Model,
    request: Request,
) -> Result<Option<(Vec<Value>, Open)>, Unsettled> {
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
    };
    let mut values = vec![Value::Random; expressions.len()];
    let open = settle_within(model, request.values, &within, &mut values)?;
    Ok(open.map(|_| {
        let hard = constraints
            .iter()
            .filter(|&&(id, _)| model.soft(id).is_none());
        let random = hard.map(|&(_, expr)| expr);
        let random = random.filter(|expr| values[expr.index()] == Value::Random);
        let constraints = random.chain(declared.iter().copied()).collect();
        (values, Open { constraints })
    }))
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

/// The ERROR that `values` make, with the greatest of their causes.
fn error(values: &[Value]) -> Option<Value> {
    let causes = values.iter().filter_map(|value| match value {
        Value::Error(cause) => Some(*cause),
        _ => None,
    });
    causes.max().map(Value::Error)
}

/// What 18.5.12 makes of `expr` before the random variables have values: `Known` is
/// FALSE, TRUE or, beyond Booleans, any other value, and `Random` and `Error` are
/// RANDOM and ERROR.
pub(crate) fn state_value(model: &Model, values: &[Value], expr: Expr) -> Value {
    state_value_with(model, values, &|_, _| unreachable!("a list"), expr)
}

/// What a list gives, given its number and what its operands are.
pub(crate) type ListState<'a> = dyn Fn(usize, &[Value]) -> Value + 'a;

/// [`state_value`] for a model with lists, which `list` evaluates.
pub(crate) fn state_value_with(
    model: &Model,
    values: &[Value],
    list: &ListState<'_>,
    expr: Expr,
) -> Value {
    use Value::{Known, Random};
    let value_of = |expr: Expr| state_value_with(model, values, list, expr);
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
            (left, right) => error(&[left, right]).unwrap_or(match (left, right) {
                (Random, _) | (_, Random) => Random,
                _ => Known(1),
            }),
        },
        // Figure 18-3, Disjunction.
        Node::Binary {
            operator: BinaryOperator::LogicalOr,
            left,
            right,
        } => match (value_of(*left), value_of(*right)) {
            (Known(1), _) | (_, Known(1)) => Known(1),
            (left, right) => error(&[left, right]).unwrap_or(match (left, right) {
                (Random, _) | (_, Random) => Random,
                _ => Known(0),
            }),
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
            Value::Error(cause) => Value::Error(cause),
            Random => error(&[value_of(*then), value_of(*otherwise)]).unwrap_or(Random),
        },
        Node::List {
            number, operands, ..
        } => {
            let operands: Vec<Value> = operands.iter().map(|&each| value_of(each)).collect();
            list(*number as usize, &operands)
        }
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
            if let Some(error) = error(&operands) {
                error
            } else if divides_by_zero {
                Value::Error(Cause::Invalid)
            } else if operands.contains(&Random) {
                Random
            } else {
                // Every operand is known, so no variable is read.
                let operand = |expr: Expr| match value_of(expr) {
                    Known(value) => (model.width(expr), Some(value)),
                    _ => unreachable!("the operands are known"),
                };
                evaluate(node, *width, &[], operand).map_or(Value::Error(Cause::Invalid), Known)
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
        Node::Unique(operands) | Node::Sum(operands) | Node::List { operands, .. } => {
            operands.to_vec()
        }
    }
}

/// The value of every expression of the model, in the order they were made, for one
/// value per variable. `None` is undefined.
pub(crate) fn evaluate_all(model: &Model, values: &[u64]) -> Vec<Option<u64>> {
    evaluate_all_with(model, values, |_, _| unreachable!("a list"))
}

/// [`evaluate_all`] for a model with lists, which `list` evaluates, given the number of
/// one and what its operands are.
pub(crate) fn evaluate_all_with(
    model: &Model,
    values: &[u64],
    list: impl Fn(usize, &[Option<u64>]) -> Option<u64>,
) -> Vec<Option<u64>> {
    let mut results: Vec<Option<u64>> = Vec::new();
    for (node, width) in model.nodes() {
        let operand = |expr: Expr| (model.width(expr), results[expr.index()]);
        let result = match node {
            Node::List {
                number, operands, ..
            } => {
                let operands: Vec<Option<u64>> = (operands.iter())
                    .map(|&each| results[each.index()])
                    .collect();
                list(*number as usize, &operands)
            }
            _ => evaluate(node, *width, values, operand),
        };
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
            Value::Error(_) => {}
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

/// The answer to `request`.
pub(crate) fn answer(model: &Model, request: Request) -> Answer {
    match preferences(model, request) {
        Ok(preferred) => Answer::Solutions(preferred.solutions),
        Err(invalid) => Answer::Invalid(invalid),
    }
}

/// What a call keeps of its soft constraints, and the solutions that are left.
pub(crate) struct Preferred {
    pub(crate) solutions: Vec<Vec<u64>>,
    /// What became of each soft constraint in force whose guard is not FALSE, the
    /// strongest first.
    pub(crate) outcomes: Vec<(ConstraintId, SoftOutcome)>,
    /// The soft distributions that are kept, each with the conditions of the
    /// `disable soft`s under which it does not apply.
    pub(crate) dists: Vec<(ConstraintId, Vec<Expr>)>,
}

/// A soft constraint that can be kept.
struct Candidate {
    id: ConstraintId,
    guard: Option<Expr>,
    condition: Expr,
    /// The conditions of the `disable soft`s that cover it and depend on random
    /// variables.
    off: Vec<Expr>,
}

/// The numbers of the variables that `expr` reads.
fn variables_read(model: &Model, expr: Expr, found: &mut Vec<usize>) {
    match model.node(expr) {
        Node::Variable(number) => found.push(*number),
        node => {
            (operands(node).into_iter()).for_each(|operand| variables_read(model, operand, found))
        }
    }
}

/// `disable soft` (18.5.13.2), errors (18.3, 18.5.12) and then, from the strongest
/// down, each soft constraint that has a solution with those kept before it
/// (18.5.13.1). The error is the constraint that cannot be evaluated.
pub(crate) fn preferences(model: &Model, request: Request) -> Result<Preferred, ConstraintId> {
    let flags = request.enabled.len();
    assert_eq!(flags, model.blocks(), "wrong number of flags");
    // The constraints of a disabled block are not considered at all (18.9).
    let in_force: Vec<(ConstraintId, Expr)> = model
        .constraints()
        .filter(|&(id, _)| request.enabled[model.block(id).index()])
        .collect();
    let state = |expr: Expr| state_value(model, request.values, expr);
    let failed = |expr: Expr| matches!(state(expr), Value::Error(_));
    let disables: Vec<_> = in_force
        .iter()
        .filter_map(|&(id, _)| match model.soft(id) {
            Some(Soft {
                priority,
                kind: SoftKind::Disable { guard, operands },
            }) => Some((priority, guard.map(|guard| guard.live), operands)),
            _ => None,
        })
        .collect();
    let mut outcomes = Vec::new();
    let mut candidates = Vec::new();
    let mut hard = Vec::new();
    // Guards of soft constraints, which have to have a value.
    let mut defined: Vec<Expr> = Vec::new();
    for &(id, expr) in &in_force {
        let dist = model.dist(id);
        let Some(Soft {
            priority,
            kind: SoftKind::Prefer {
                guard, condition, ..
            },
        }) = model.soft(id)
        else {
            if failed(expr) {
                return Err(id);
            }
            hard.push(expr);
            continue;
        };
        // What a `dist` reads after `soft`: everything but its condition.
        let parts: Vec<Expr> = (dist.into_iter())
            .flat_map(|dist| {
                let own = std::iter::once(dist.expr).chain(dist.matches.iter().copied());
                own.chain(dist.numbers())
            })
            .collect();
        let mut read = Vec::new();
        for &part in std::iter::once(condition).chain(&parts) {
            variables_read(model, part, &mut read);
        }
        let covers =
            |operand: &Expr| matches!(model.node(*operand), Node::Variable(n) if read.contains(n));
        let covering: Vec<Option<Expr>> = (disables.iter())
            .filter(|&&(stronger, _, operands)| stronger > priority && operands.iter().any(covers))
            .map(|&(_, condition, _)| condition)
            .collect();
        // What stands in front of `soft` is not discarded (18.5.12).
        if let Some(guard) = guard {
            if failed(guard.on) {
                return Err(id);
            }
            defined.push(guard.on);
        }
        let guard = guard.map(|guard| guard.live);
        // An error in the condition of a `disable soft` is reported there, and
        // `Disabled` only where the constraint's own guard holds.
        if covering
            .iter()
            .flatten()
            .any(|&condition| failed(condition))
            || guard.map(state) == Some(Value::Known(0))
        {
            continue;
        }
        let disabled = covering
            .iter()
            .any(|condition| condition.is_none_or(|c| state(c) == Value::Known(1)));
        if disabled {
            outcomes.push((id, SoftOutcome::Disabled));
            continue;
        }
        let causes = std::iter::once(condition).chain(&parts);
        let cause = causes
            .filter_map(|&part| match state(part) {
                Value::Error(cause) => Some(cause),
                _ => None,
            })
            .max();
        match cause {
            Some(Cause::Missing) => outcomes.push((id, SoftOutcome::Missing)),
            Some(Cause::Invalid) => return Err(id),
            None => candidates.push(Candidate {
                id,
                guard,
                condition: *condition,
                off: covering
                    .into_iter()
                    .flatten()
                    .filter(|&c| state(c) == Value::Random)
                    .collect(),
            }),
        }
    }
    let holds = |combination: &Vec<u64>| {
        let results = evaluate_all(model, combination);
        hard.iter().all(|expr| results[expr.index()] == Some(1))
            && defined.iter().all(|expr| results[expr.index()].is_some())
    };
    let mut solutions: Vec<_> = combinations(model, request.values).filter(holds).collect();
    let priority = |id: ConstraintId| &model.soft(id).expect("soft").priority;
    candidates.sort_by(|a, b| priority(b.id).cmp(priority(a.id)));
    let mut dists = Vec::new();
    for candidate in candidates {
        let with: Vec<_> = solutions
            .iter()
            .filter(|solution| {
                let results = evaluate_all(model, solution);
                let value = |expr: Expr| results[expr.index()];
                if candidate.off.iter().any(|&off| value(off) == Some(1)) {
                    return true;
                }
                match candidate.guard.map(value) {
                    Some(Some(0)) => true,
                    Some(None) => false,
                    _ => value(candidate.condition) == Some(1),
                }
            })
            .cloned()
            .collect();
        if with.is_empty() {
            outcomes.push((candidate.id, SoftOutcome::Conflict));
            continue;
        }
        solutions = with;
        outcomes.push((candidate.id, SoftOutcome::Kept));
        if model.dist(candidate.id).is_some() {
            dists.push((candidate.id, candidate.off));
        }
    }
    outcomes.sort_by(|a, b| priority(b.0).cmp(priority(a.0)));
    Ok(Preferred {
        solutions,
        outcomes,
        dists,
    })
}

/// The height of each variable for the orderings that count in a call: the length of
/// the longest chain of variables to be solved after it. `None`: they are circular.
pub(crate) fn heights(model: &Model, request: Request) -> Option<Vec<usize>> {
    let random = |v: &usize| request.values[*v] == Value::Random;
    let mut pairs = Vec::new();
    for ordering in model.orderings() {
        if request.enabled[ordering.block.index()] {
            for &first in ordering.before.iter().filter(|&v| random(v)) {
                let after = ordering.after.iter().filter(|&v| random(v));
                pairs.extend(after.map(|&then| (first, then)));
            }
        }
    }
    let count = model.variables().len();
    let mut heights = vec![0; count];
    // A chain without a circle has fewer links than there are variables.
    for _ in 0..=count {
        let mut grown = false;
        for &(first, then) in &pairs {
            if heights[first] < heights[then] + 1 {
                heights[first] = heights[then] + 1;
                grown = true;
            }
        }
        if !grown {
            return Some(heights);
        }
    }
    None
}

/// The probability of each solution of a call, by enumeration (18.5.3, 18.5.9). Empty
/// if there is no solution.
///
/// Without distributions they are all equally likely. The distributions that weigh
/// values of random variables are taken in stages: first those whose condition,
/// weights and bounds are state; then each after those on whose expression it reads,
/// and those that read each other together. A stage that reads random variables
/// takes its conditions, and the weights and bounds of those that apply, from a
/// solution drawn uniformly from those left. It then takes one
/// item of each of its distributions that apply, in proportion to the product of
/// their weights, among the combinations that a solution has, and the solutions that
/// have them are left. Those left at the end are equally likely.
///
/// With `solve before` this goes step by step, the variables of the greatest
/// [`heights`] first: the distributions whose expression's last variable is of the
/// step, as above, then each tuple of values that the step's variables have among
/// the solutions left is equally likely. What a stage reads is then taken from a
/// tuple drawn so. A distribution that reads a variable of a later step does not
/// weigh unless the solutions left agree on what it reads.
pub(crate) fn weighted(model: &Model, request: Request) -> Vec<(Vec<u64>, f64)> {
    let Ok(preferred) = preferences(model, request) else {
        panic!("no constraint is invalid");
    };
    let all = preferred.solutions;
    let random = |expr: Expr| state_value(model, request.values, expr) == Value::Random;
    let hard = (model.constraints())
        .filter(|&(id, _)| request.enabled[model.block(id).index()] && model.soft(id).is_none())
        .map(|(id, _)| (id, Vec::new()));
    let (dists, offs): (Vec<&Distribution>, Vec<Vec<Expr>>) = hard
        .chain(preferred.dists)
        .filter_map(|(id, off)| Some((model.dist(id)?, off)))
        .filter(|(dist, _)| {
            let applies = dist
                .condition()
                .is_none_or(|g| state_value(model, request.values, g) != Value::Known(0));
            applies && random(dist.expr)
        })
        .unzip();
    // The random variables that `expr` is computed from. Of `?:` with a known
    // condition only the selected arm is read (11.4.11).
    let variables = |expr: Expr| {
        let mut found = Vec::new();
        let mut pending = vec![expr];
        while let Some(expr) = pending.pop() {
            if random(expr) {
                match model.node(expr) {
                    Node::Variable(number) => found.push(*number),
                    Node::Select {
                        condition,
                        then,
                        otherwise,
                    } => match state_value(model, request.values, *condition) {
                        Value::Known(0) => pending.push(*otherwise),
                        Value::Known(_) => pending.push(*then),
                        _ => pending.extend([*condition, *then, *otherwise]),
                    },
                    node => pending.extend(operands(node)),
                }
            }
        }
        found
    };
    let reads: Vec<Vec<usize>> = (dists.iter().zip(&offs))
        .map(|(dist, off)| {
            let inputs = dist.inputs().chain(off.iter().copied());
            inputs.flat_map(variables).collect()
        })
        .collect();
    let height = heights(model, request).expect("no circular ordering");
    let numbers: Vec<usize> = (0..model.variables().len())
        .filter(|&v| request.values[v] == Value::Random)
        .collect();
    let mut levels: Vec<usize> = numbers.iter().map(|&v| height[v]).collect();
    levels.sort_unstable_by(|a, b| b.cmp(a));
    levels.dedup();
    let mut actions = Vec::new();
    for (step, &level) in levels.iter().enumerate() {
        // The distributions of which the last variable is of this step, or the last
        // step for those of none.
        let own = |d: &usize| {
            let last = variables(dists[*d].expr).iter().map(|&v| height[v]).min();
            last.unwrap_or(levels[levels.len() - 1]) == level
        };
        let mut left: Vec<usize> = (0..dists.len()).filter(own).collect();
        let tuple: Vec<usize> = numbers
            .iter()
            .copied()
            .filter(|&v| height[v] == level)
            .collect();
        let later: Vec<usize> = numbers
            .iter()
            .copied()
            .filter(|&v| height[v] < level)
            .collect();
        let step = (step + 1 < levels.len()).then_some(Step { tuple, later });
        let mut stage = |now: Vec<usize>| actions.push(Action::Choose(now, step.clone()));
        let state: Vec<usize> = left.extract_if(.., |&mut d| reads[d].is_empty()).collect();
        if !state.is_empty() {
            stage(state);
        }
        while !left.is_empty() {
            let waits = |&d: &usize| {
                let on = |&other: &usize| {
                    let expression = variables(dists[other].expr);
                    other != d && reads[d].iter().any(|v| expression.contains(v))
                };
                left.iter().any(on)
            };
            let mut now: Vec<usize> = left.iter().copied().filter(|d| !waits(d)).collect();
            if now.is_empty() {
                now = left.clone();
            }
            left.retain(|d| !now.contains(d));
            stage(now);
        }
        if let Some(step) = step {
            actions.push(Action::Tuple(step.tuple));
        }
    }
    let results: Vec<Vec<Option<u64>>> = all.iter().map(|s| evaluate_all(model, s)).collect();
    let mut probabilities = vec![0.0; all.len()];
    let weights = Weights {
        model,
        dists,
        offs,
        reads,
        results,
        values: all.clone(),
    };
    let every: Vec<usize> = (0..all.len()).collect();
    if !every.is_empty() {
        weights.stage(&actions, &every, 1.0, &mut probabilities);
    }
    let solutions = all.into_iter().zip(probabilities);
    solutions
        .filter(|&(_, probability)| probability > 0.0)
        .collect()
}

/// A step that has later ones: its variables and theirs, by number.
#[derive(Clone)]
struct Step {
    tuple: Vec<usize>,
    later: Vec<usize>,
}

enum Action {
    /// The items of one stage of distributions, in a step.
    Choose(Vec<usize>, Option<Step>),
    /// The values of the variables of a step.
    Tuple(Vec<usize>),
}

struct Weights<'a> {
    model: &'a Model,
    dists: Vec<&'a Distribution>,
    /// The conditions under each of which the distribution does not apply.
    offs: Vec<Vec<Expr>>,
    reads: Vec<Vec<usize>>,
    /// The value of each expression in each solution.
    results: Vec<Vec<Option<u64>>>,
    /// The values of the variables in each solution.
    values: Vec<Vec<u64>>,
}

impl Weights<'_> {
    fn value(&self, solution: usize, expr: Expr) -> u64 {
        self.results[solution][expr.index()].expect("a defined value")
    }

    /// The solutions of `set` by the values that the variables `tuple` have.
    fn tuples(&self, set: &[usize], tuple: &[usize]) -> BTreeMap<Vec<u64>, Vec<usize>> {
        let mut found: BTreeMap<Vec<u64>, Vec<usize>> = BTreeMap::new();
        for &solution in set {
            let values = tuple.iter().map(|&v| self.values[solution][v]).collect();
            found.entry(values).or_default().push(solution);
        }
        found
    }

    /// Adds `probability` over the solutions `set`, the `actions` still to be taken.
    fn stage(&self, actions: &[Action], set: &[usize], probability: f64, out: &mut [f64]) {
        let Some((action, later)) = actions.split_first() else {
            for &solution in set {
                out[solution] += probability / set.len() as f64;
            }
            return;
        };
        let (stage, step) = match action {
            Action::Tuple(tuple) => {
                let tuples = self.tuples(set, tuple);
                for part in tuples.values() {
                    self.stage(later, part, probability / tuples.len() as f64, out);
                }
                return;
            }
            Action::Choose(stage, step) => (stage, step),
        };
        let inputs = |d: usize| {
            let inputs = self.dists[d].inputs();
            inputs.chain(self.offs[d].iter().copied())
        };
        // One whose inputs read a later variable and can still take several values.
        let waits = |d: &usize| {
            step.as_ref().is_some_and(|step| {
                let reads_later = self.reads[*d].iter().any(|v| step.later.contains(v));
                reads_later
                    && inputs(*d).any(|e| {
                        let first = self.value(set[0], e);
                        set.iter().any(|&solution| self.value(solution, e) != first)
                    })
            })
        };
        let stage: Vec<usize> = stage.iter().copied().filter(|d| !waits(d)).collect();
        if stage.iter().all(|&d| self.reads[d].is_empty()) {
            self.items(&stage, later, set, probability, out);
            return;
        }
        // The solutions by what the stage reads, and how many draws of the step give
        // each.
        let mut parts: BTreeMap<Vec<u64>, Vec<usize>> = BTreeMap::new();
        for &solution in set {
            let values = stage
                .iter()
                .flat_map(|&d| {
                    let dist = self.dists[d];
                    let value = |expr: Expr| self.value(solution, expr);
                    let off = self.offs[d].iter().any(|&off| value(off) == 1);
                    let applies = !off && dist.condition().is_none_or(|guard| value(guard) != 0);
                    let numbers = dist.numbers().filter(move |_| applies);
                    let conditions = dist
                        .condition()
                        .into_iter()
                        .chain(self.offs[d].iter().copied());
                    conditions.chain(numbers).map(value)
                })
                .collect();
            parts.entry(values).or_default().push(solution);
        }
        let draws = |part: &[usize]| match step {
            Some(step) => self.tuples(part, &step.tuple).len(),
            None => part.len(),
        };
        let total: usize = parts.values().map(|part| draws(part)).sum();
        for part in parts.values() {
            let share = draws(part) as f64 / total as f64;
            self.items(&stage, later, part, probability * share, out);
        }
    }

    /// The same for solutions that agree on what the stage reads.
    fn items(
        &self,
        stage: &[usize],
        later: &[Action],
        set: &[usize],
        probability: f64,
        out: &mut [f64],
    ) {
        // The combinations of one item of each distribution that applies, each with
        // its weight and the solutions that have it.
        let mut tuples = vec![(1.0, set.to_vec())];
        for &d in stage {
            let dist = self.dists[d];
            let first = set[0];
            let off = self.offs[d].iter().any(|&off| self.value(first, off) == 1);
            if off
                || dist
                    .condition()
                    .is_some_and(|guard| self.value(first, guard) == 0)
            {
                continue;
            }
            let mut items = Vec::new();
            for (item, &matches) in dist.items.iter().zip(&dist.matches) {
                let (weight, size) = match *item {
                    DistItem::Value { weight, .. } => (weight, 1.0),
                    DistItem::Range {
                        weight,
                        low,
                        high,
                        each,
                        ..
                    } => {
                        let mask = self.model.width(low).max_value();
                        let difference =
                            self.value(first, high).wrapping_sub(self.value(first, low));
                        let count = (difference & mask) as f64 + 1.0;
                        (weight, if each { count } else { 1.0 })
                    }
                    DistItem::Default { weight, .. } => (weight, 1.0),
                };
                let weight = self.value(first, weight) as f64 * size;
                if weight > 0.0 {
                    items.push((weight, matches));
                }
            }
            tuples = (tuples.iter())
                .flat_map(|(before, solutions)| {
                    items.iter().filter_map(move |&(weight, matches)| {
                        let have: Vec<usize> = (solutions.iter().copied())
                            .filter(|&s| self.value(s, matches) == 1)
                            .collect();
                        (!have.is_empty()).then_some((before * weight, have))
                    })
                })
                .collect();
        }
        let total: f64 = tuples.iter().map(|&(weight, _)| weight).sum();
        for (weight, solutions) in tuples {
            self.stage(later, &solutions, probability * weight / total, out);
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
                0 => Value::Error(Cause::Invalid),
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
    ) -> Result<Option<Solution<'_>>, SolveError> {
        let part = Part {
            model: self.id,
            values: request.values,
            enabled: request.enabled,
            links: &[],
            priority: &[],
            member: None,
            borrowed: &[],
        };
        self.solver.solve(&[part], random)
    }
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
        *counts.entry(drawn.values.to_vec()).or_default() += 1;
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
