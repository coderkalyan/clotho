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

mod tests;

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

/// The probability of each solution of a call, by enumeration (18.5.3, 18.5.9). Empty
/// if there is no solution.
///
/// Among the solutions in which the weights and bounds of a distribution have given
/// values and its condition is true, its items occur in the ratio of their weights,
/// those that no such solution matches left out, and every solution keeps a
/// probability above 0. Otherwise the probabilities are as close to uniform as that
/// allows: from uniform, each distribution in turn has its items brought to their
/// ratios, until nothing changes.
///
/// Distributions that cannot all be met so are released where they belong to a
/// smallest set that cannot: their items are chosen independently by their weights,
/// among the combinations that some solution with the same inputs has. The standard
/// leaves that choice free.
///
/// A solution that matches two items of a distribution counts once with each, and
/// their shares add.
pub(crate) fn weighted(model: &Model, request: Request) -> Vec<(Vec<u64>, f64)> {
    let table = Table::new(model, request);
    let released = table.released();
    let probabilities = table.fit(&released);
    (table.solutions.into_iter().zip(probabilities)).collect()
}

/// A distribution that applies in a solution.
struct Applies {
    /// The values of its weights and bounds.
    inputs: Vec<u64>,
    /// The items that the solution matches and whose weight is above 0, each with
    /// what it weighs.
    items: Vec<(usize, f64)>,
}

/// One way a solution counts: with one of the matched items of each distribution.
struct Way {
    solution: usize,
    /// For each distribution, the item and what it weighs, `None` where its
    /// condition is false.
    items: Vec<Option<(usize, f64)>>,
}

/// What the weights of a call are on.
struct Table {
    /// Those in which each distribution that applies has an item with a weight.
    solutions: Vec<Vec<u64>>,
    /// For each solution and enabled distribution; `None` where its condition is
    /// false.
    applies: Vec<Vec<Option<Applies>>>,
    ways: Vec<Way>,
    /// How many distributions the call has.
    dists: usize,
}

/// What the weights and conditions of all distributions are in a solution.
type Inputs<'a> = Vec<Option<&'a [u64]>>;

impl Table {
    fn new(model: &Model, request: Request) -> Table {
        let Answer::Solutions(all) = answer(model, request) else {
            panic!("no constraint is invalid");
        };
        // A soft one that is left out holds in no solution, a kept one in all, so
        // in the first or not. Each comes with the random conditions under which a
        // `disable soft` covers it, where it does not weigh.
        let first = all.first().map(|solution| evaluate_all(model, solution));
        let dists: Vec<(&Distribution, Vec<Expr>)> = (model.constraints())
            .filter(|&(id, _)| {
                request.enabled[model.block(id).index()] && !left_out(model, request, id)
            })
            .filter_map(|(id, expr)| {
                let dist = model.dist(id)?;
                let lifts = lifting(model, request, id);
                let kept = first.as_ref().is_some_and(|r| {
                    r[expr.index()] == Some(1) || lifts.iter().any(|l| r[l.index()] == Some(1))
                });
                (!model.is_soft(id) || kept).then_some((dist, lifts))
            })
            .collect();
        let mut table = Table {
            solutions: Vec::new(),
            applies: Vec::new(),
            ways: Vec::new(),
            dists: dists.len(),
        };
        'solutions: for solution in all {
            let results = evaluate_all(model, &solution);
            let value = |expr: Expr| results[expr.index()].expect("a defined input");
            let mut applies = Vec::with_capacity(dists.len());
            for (dist, lifts) in &dists {
                if dist.guard.is_some_and(|guard| value(guard) == 0)
                    || lifts.iter().any(|&lift| value(lift) == 1)
                {
                    applies.push(None);
                    continue;
                }
                let mut own = Applies {
                    inputs: Vec::new(),
                    items: Vec::new(),
                };
                for (number, (item, &matches)) in dist.items.iter().zip(&dist.matches).enumerate() {
                    // Bounds say what the item is, whatever its weight is per.
                    let (weight, size) = match *item {
                        DistItem::Matching {
                            weight,
                            bounds: (low, high),
                            each,
                            ..
                        } => {
                            let (first, last) = (value(low), value(high));
                            own.inputs.extend([first, last]);
                            let mask = model.width(low).max_value();
                            let count = (last.wrapping_sub(first) & mask) as f64 + 1.0;
                            (weight, if each { count } else { 1.0 })
                        }
                        DistItem::Default { weight, .. } => (weight, 1.0),
                    };
                    own.inputs.push(value(weight));
                    let weight = value(weight) as f64 * size;
                    if weight > 0.0 && value(matches) == 1 {
                        own.items.push((number, weight));
                    }
                }
                if own.items.is_empty() {
                    continue 'solutions;
                }
                // On a state expression it only constrains, so what it reads splits
                // no solutions from others.
                let weighs = state_value(model, request.values, dist.expr) == Value::Random;
                applies.push(weighs.then_some(own));
            }
            let number = table.solutions.len();
            let mut ways = vec![Vec::new()];
            for own in &applies {
                let choices: Vec<_> = own.as_ref().map_or(vec![None], |own| {
                    own.items.iter().map(|&item| Some(item)).collect()
                });
                ways = (ways.iter())
                    .flat_map(|way: &Vec<_>| {
                        (choices.iter()).map(move |&choice| {
                            let mut way = way.clone();
                            way.push(choice);
                            way
                        })
                    })
                    .collect();
            }
            let ways = ways.into_iter().map(|items| Way {
                solution: number,
                items,
            });
            table.ways.extend(ways);
            table.solutions.push(solution);
            table.applies.push(applies);
        }
        table
    }

    fn inputs(&self, solution: usize) -> Inputs<'_> {
        (self.applies[solution].iter())
            .map(|own| own.as_ref().map(|own| own.inputs.as_slice()))
            .collect()
    }

    /// The ways of each set of values that the weights and conditions of
    /// distribution `dist` take where it applies.
    fn classes(&self, dist: usize) -> Vec<Vec<usize>> {
        let mut classes: BTreeMap<&[u64], Vec<usize>> = BTreeMap::new();
        for (number, way) in self.ways.iter().enumerate() {
            if let Some(own) = &self.applies[way.solution][dist] {
                classes.entry(&own.inputs).or_default().push(number);
            }
        }
        classes.into_values().collect()
    }

    /// The ways of `class` by the item of distribution `dist`, with what that item
    /// weighs.
    fn by_item(&self, dist: usize, class: &[usize]) -> BTreeMap<usize, (f64, Vec<usize>)> {
        let mut items: BTreeMap<usize, (f64, Vec<usize>)> = BTreeMap::new();
        for &number in class {
            let (item, weight) = self.ways[number].items[dist].expect("an item of the class");
            let entry = items.entry(item).or_insert((weight, Vec::new()));
            entry.1.push(number);
        }
        items
    }

    /// Whether some probabilities above 0 for all solutions meet the weights of the
    /// distributions `dists`.
    fn can_be_met(&self, dists: &[usize]) -> bool {
        // Ways with the same inputs and items are alike in every requirement.
        let mut cells: BTreeMap<(Inputs, Vec<Option<usize>>), usize> = BTreeMap::new();
        let cell_of: Vec<usize> = (self.ways.iter())
            .map(|way| {
                let items = way.items.iter().map(|item| item.map(|(item, _)| item));
                let next = cells.len();
                let key = (self.inputs(way.solution), items.collect());
                *cells.entry(key).or_insert(next)
            })
            .collect();
        let count = cells.len();
        let mut equal = Vec::new();
        for &dist in dists {
            for class in self.classes(dist) {
                let items = self.by_item(dist, &class);
                equal.extend(ratios(&items, count, |way| cell_of[way]));
            }
        }
        let mut solutions = vec![vec![0; count]; self.solutions.len()];
        for (way, &cell) in self.ways.iter().zip(&cell_of) {
            solutions[way.solution][cell] = 1;
        }
        solutions.sort_unstable();
        solutions.dedup();
        possible(&equal, &solutions)
    }

    /// The distributions in some smallest set that cannot all be met.
    fn released(&self) -> Vec<bool> {
        let mut released = vec![false; self.dists];
        if self.solutions.is_empty() {
            return released;
        }
        let mut conflicts: Vec<u32> = Vec::new();
        assert!(self.dists < 10, "too many distributions");
        let mut sets: Vec<u32> = (1..1 << self.dists).collect();
        sets.sort_by_key(|set| set.count_ones());
        for set in sets {
            if conflicts.iter().any(|&smaller| set & smaller == smaller) {
                continue;
            }
            let dists: Vec<usize> = (0..self.dists).filter(|d| set >> d & 1 == 1).collect();
            if !self.can_be_met(&dists) {
                conflicts.push(set);
                dists.iter().for_each(|&dist| released[dist] = true);
            }
        }
        released
    }

    /// The probability of each solution, with `released` distributions choosing
    /// their items independently and the others met.
    fn fit(&self, released: &[bool]) -> Vec<f64> {
        // The solutions with each set of inputs share the probability their number
        // gives them, divided by the items of the released distributions and then
        // evenly among the ways.
        let mut groups: BTreeMap<Inputs, BTreeMap<Vec<Option<usize>>, Vec<usize>>> =
            BTreeMap::new();
        let mut solutions: BTreeMap<Inputs, usize> = BTreeMap::new();
        for number in 0..self.solutions.len() {
            *solutions.entry(self.inputs(number)).or_default() += 1;
        }
        for (number, way) in self.ways.iter().enumerate() {
            let chosen = way.items.iter().zip(released);
            let chosen =
                chosen.map(|(item, &released)| item.filter(|_| released).map(|(item, _)| item));
            let group = groups.entry(self.inputs(way.solution)).or_default();
            group.entry(chosen.collect()).or_default().push(number);
        }
        let mut mass = vec![0.0; self.ways.len()];
        for (inputs, group) in &groups {
            let product = |ways: &[usize]| {
                let items = self.ways[ways[0]].items.iter().zip(released);
                items
                    .filter(|&(_, &released)| released)
                    .filter_map(|(item, _)| item.map(|(_, weight)| weight))
                    .product::<f64>()
            };
            let any = released.iter().any(|&released| released);
            let total: f64 = group.values().map(|ways| product(ways)).sum();
            for ways in group.values() {
                let share = if any {
                    product(ways) / total / ways.len() as f64
                } else {
                    1.0 / group.values().map(Vec::len).sum::<usize>() as f64
                };
                let each = share * solutions[inputs] as f64 / self.solutions.len() as f64;
                ways.iter().for_each(|&way| mass[way] = each);
            }
        }
        let met: Vec<usize> = (0..self.dists).filter(|&dist| !released[dist]).collect();
        let classes: Vec<_> = (met.iter())
            .map(|&dist| {
                let classes = self.classes(dist);
                let classes = classes.iter().map(|class| self.by_item(dist, class));
                classes.collect::<Vec<_>>()
            })
            .collect();
        // A way of a solution that matches several items can have to get nothing for
        // the ratios to hold, which scaling comes to only slowly. Each set of inputs
        // keeps its share.
        let columns = self.ways.len();
        let equal: Vec<_> = (classes.iter().flatten())
            .flat_map(|items| ratios(items, columns, |way| way))
            .collect();
        let mut ways_of = vec![0; self.solutions.len()];
        for way in &self.ways {
            ways_of[way.solution] += 1;
        }
        let shares = |mass: &[f64]| {
            let mut shares: BTreeMap<Inputs, f64> = BTreeMap::new();
            for (way, &mass) in self.ways.iter().zip(mass) {
                *shares.entry(self.inputs(way.solution)).or_default() += mass;
            }
            shares
        };
        let before = shares(&mass);
        for (number, way) in self.ways.iter().enumerate() {
            let mut alone = vec![0; columns];
            alone[number] = 1;
            if ways_of[way.solution] > 1 && !possible(&equal, &[alone]) {
                mass[number] = 0.0;
            }
        }
        let after = shares(&mass);
        for (way, mass) in self.ways.iter().zip(&mut mass) {
            let inputs = self.inputs(way.solution);
            *mass *= before[&inputs] / after[&inputs];
        }
        for round in 0.. {
            assert!(round < 100_000, "the probabilities do not settle");
            let mut moved: f64 = 0.0;
            for items in classes.iter().flatten() {
                let total: f64 = items
                    .values()
                    .map(|(_, ways)| items_mass(&mass, ways))
                    .sum();
                let weights: f64 = items.values().map(|&(weight, _)| weight).sum();
                for (weight, ways) in items.values() {
                    let now = items_mass(&mass, ways);
                    let factor = weight / weights * total / now;
                    moved = moved.max((factor - 1.0).abs());
                    ways.iter().for_each(|&way| mass[way] *= factor);
                }
            }
            if moved < 1e-12 {
                break;
            }
        }
        let mut probabilities = vec![0.0; self.solutions.len()];
        for (way, &mass) in self.ways.iter().zip(&mass) {
            probabilities[way.solution] += mass;
        }
        probabilities
    }
}

/// The probability that `ways` have together.
fn items_mass(mass: &[f64], ways: &[usize]) -> f64 {
    ways.iter().map(|&way| mass[way]).sum()
}

/// The most the weights of a class may add up to, once their common divisor is
/// taken out. [`possible`] multiplies them, and panics if that passes 128 bits,
/// which larger ones soon do.
const MOST_WEIGHT: i128 = 1 << 36;

/// What says that each item of a class has its share of it, in whole numbers, over
/// `columns` of which `column` gives the one of a way.
///
/// Panics if the weights add up to more than [`MOST_WEIGHT`].
fn ratios(
    items: &BTreeMap<usize, (f64, Vec<usize>)>,
    columns: usize,
    column: impl Fn(usize) -> usize,
) -> Vec<Vec<i128>> {
    // Weights are whole numbers, and small enough for `f64` to hold them. Only
    // their ratios count.
    let weights = items.values().map(|&(weight, _)| weight as i128);
    let common = weights.clone().fold(0, gcd).max(1);
    let total: i128 = weights.map(|weight| weight / common).sum();
    assert!(
        total <= MOST_WEIGHT,
        "the reference takes weights in ratios of small numbers, not of {total} in all"
    );
    let ways = || items.values().flat_map(|(_, ways)| ways);
    items
        .values()
        .map(|&(weight, ref own)| {
            let weight = weight as i128 / common;
            let mut row = vec![0; columns];
            for &way in ways() {
                row[column(way)] = -weight;
            }
            for &way in own {
                row[column(way)] = total - weight;
            }
            row
        })
        .collect()
}

/// Whether some `x`, none below 0, gives each row of `equal` the value 0 and each row
/// of `least` a value of 1 or more. So there is one with all of the latter above 0.
/// By the simplex method with Bland's rule, in whole numbers, so that no
/// probability is too small to tell from 0.
fn possible(equal: &[Vec<i128>], least: &[Vec<i128>]) -> bool {
    let count = equal.first().or(least.first()).map_or(0, Vec::len);
    // Columns: `x`, what each row of `least` has beyond 1, an artificial variable
    // for each row, and the right side. A row stands for an equation, with any
    // positive factor.
    let artificial = count + least.len();
    let columns = artificial + least.len() + equal.len() + 1;
    let mut rows = Vec::new();
    let mut basis = Vec::new();
    for (number, row) in least.iter().chain(equal).enumerate() {
        let mut full = vec![0; columns];
        full[..count].copy_from_slice(row);
        if number < least.len() {
            full[count + number] = -1;
            full[columns - 1] = 1;
        }
        full[artificial + number] = 1;
        rows.push(full);
        basis.push(artificial + number);
    }
    // What each column takes off the sum of the artificial variables.
    let mut gain = vec![0; columns];
    for row in &rows {
        for column in (0..artificial).chain([columns - 1]) {
            gain[column] += row[column];
        }
    }
    while let Some(enter) = (0..artificial).find(|&column| gain[column] > 0) {
        // The row with the least right side per unit of the entering column.
        let leave = (0..rows.len())
            .filter(|&row| rows[row][enter] > 0)
            .min_by(|&a, &b| {
                let across = |a: usize, b: usize| times(rows[a][columns - 1], rows[b][enter]);
                across(a, b)
                    .cmp(&across(b, a))
                    .then(basis[a].cmp(&basis[b]))
            })
            .expect("the sum of the artificial variables is bounded");
        let chosen = rows[leave].clone();
        let pivot = chosen[enter];
        let eliminate = |row: &mut Vec<i128>| {
            let factor = row[enter];
            if factor == 0 {
                return;
            }
            for (entry, &from) in row.iter_mut().zip(&chosen) {
                *entry = times(*entry, pivot) - times(factor, from);
            }
            let divisor = row.iter().fold(0, |a, &b| gcd(a, b));
            if divisor > 1 {
                row.iter_mut().for_each(|entry| *entry /= divisor);
            }
        };
        for (number, row) in rows.iter_mut().enumerate() {
            if number != leave {
                eliminate(row);
            }
        }
        eliminate(&mut gain);
        basis[leave] = enter;
    }
    // Feasible if nothing is left of the artificial variables.
    gain[columns - 1] == 0
}

fn times(a: i128, b: i128) -> i128 {
    a.checked_mul(b).expect("a linear program within 128 bits")
}

fn gcd(a: i128, b: i128) -> i128 {
    if b == 0 { a.abs() } else { gcd(b, a % b) }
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
