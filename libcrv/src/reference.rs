// SPDX-License-Identifier: MIT

//! The exact answer to a call, by enumeration, to check the solver against, and
//! random problems to check it on.
//!
//! Only what the operators mean is shared with the solver, through
//! [`evaluate`](mod@crate::evaluate). The rules for errors and for disabled
//! constraints are stated again here.

use std::fmt::Write as _;
use std::sync::atomic::{AtomicU32, Ordering::Relaxed};

use crate::evaluate::evaluate;
use crate::model::{
    BinaryOperator, BlockId, ConstraintId, DistItem, DistRange, Expr, Model, ModelBuilder, Node,
    Per, Variable,
};
use crate::narrow::{Group, Narrowed};
use crate::random::RandomSource;
use crate::request::{ModelId, Part, Request, Value};
use crate::settle::{self, Unsettled, Within, settle_within};
use crate::solver::{Solution, SolveError, Solver};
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
/// expression and what is left to be solved, `None` if a hard constraint is false.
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
    let disables: Vec<usize> = (0..model.disables().len())
        .filter(|&at| request.enabled[model.disables()[at].block.index()])
        .collect();
    let within = Within {
        expressions: &expressions,
        constraints: &constraints,
        declared: &declared,
        disables: &disables,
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

/// The numbers of the variables that `expr` is computed from.
fn mentioned(model: &Model, expr: Expr) -> Vec<usize> {
    let (node, _) = &model.nodes()[expr.index()];
    match node {
        Node::Variable(number) => vec![*number],
        node => operands(node)
            .into_iter()
            .flat_map(|operand| mentioned(model, operand))
            .collect(),
    }
}

/// The variables that a `disable soft` looks for in a soft constraint (18.5.13.2):
/// those of what follows `soft`, the bounds and weights of a `dist` included, and
/// not those of a condition in front of it.
fn referenced(model: &Model, soft: ConstraintId, mentions: Expr) -> Vec<usize> {
    let mut variables = mentioned(model, mentions);
    if let Some(dist) = model.dists().iter().find(|dist| dist.constraint == soft) {
        for item in &dist.items {
            let bounds = item.bounds.map(|(low, high)| [low, high]);
            for expr in bounds.into_iter().flatten().chain([item.weight]) {
                variables.extend(mentioned(model, expr));
            }
        }
    }
    variables
}

/// What the `disable soft` items in force leave of a soft constraint: `None` if one
/// of them discards it, and otherwise the conditions of those that discard it only in
/// the solutions where the condition is 1, because it depends on random variables.
/// The constraint then is `condition || constraint`.
///
/// A `disable soft` discards a soft constraint made before it that references a
/// variable it lists (18.5.13.2).
fn disable_conditions(model: &Model, request: Request, soft: ConstraintId) -> Option<Vec<Expr>> {
    let Some(found) = model.softs().iter().find(|each| each.constraint == soft) else {
        return Some(Vec::new());
    };
    let referenced = referenced(model, soft, found.mentions);
    let applying = model.disables().iter().filter(|disable| {
        request.enabled[disable.block.index()]
            && soft.index() < disable.position
            && (disable.variables.iter()).any(|&v| referenced.contains(&(v as usize)))
    });
    let mut conditions = Vec::new();
    for disable in applying {
        let guard = disable.guard?;
        match state_value(model, request.values, guard) {
            Value::Known(0) => {}
            Value::Known(_) => return None,
            Value::Random => conditions.push(guard),
            Value::Error => panic!("this reference has no answer for an error in a condition"),
        }
    }
    Some(conditions)
}

/// Whether the constraint has a `dist` of which the condition, the expression, a
/// weight or a bound is an error (18.5.3), which the constraint itself can hide. A
/// condition that is known to be false eliminates the `dist`, so that nothing in it
/// is evaluated (18.5.12).
pub(crate) fn has_distribution_error(
    model: &Model,
    values: &[Value],
    constraint: ConstraintId,
) -> bool {
    let Some(dist) = model
        .dists()
        .iter()
        .find(|dist| dist.constraint == constraint)
    else {
        return false;
    };
    let state = |expr: Expr| state_value(model, values, expr);
    if dist
        .guard
        .is_some_and(|guard| state(guard) == Value::Known(0))
    {
        return false;
    }
    let mut parts: Vec<Expr> = dist.guard.into_iter().chain([dist.expr]).collect();
    for item in &dist.items {
        parts.push(item.weight);
        parts.extend(item.bounds.into_iter().flat_map(|(low, high)| [low, high]));
    }
    parts.into_iter().any(|part| state(part) == Value::Error)
}

/// The answer to `request`.
///
/// Its solutions satisfy the hard constraints and the soft ones that are kept: from
/// the highest priority down, a soft constraint is kept if there is a solution of the
/// hard ones, those kept before and it (18.5.13).
pub(crate) fn answer(model: &Model, request: Request) -> Answer {
    let flags = request.enabled.len();
    assert_eq!(flags, model.blocks(), "wrong number of flags");
    let is_soft = |id| model.softs().iter().any(|soft| soft.constraint == id);
    // Each constraint in force is the disjunction of its expressions, in ascending
    // priority. The constraints of a disabled block are not considered at all (18.9),
    // and a discarded soft constraint is not evaluated (18.5.13).
    let mut hard = Vec::new();
    let mut soft = Vec::new();
    for (id, expr) in model.constraints() {
        if !request.enabled[model.block(id).index()] {
            continue;
        }
        let Some(mut any_of) = disable_conditions(model, request, id) else {
            continue;
        };
        if has_distribution_error(model, request.values, id) {
            return Answer::Invalid(id);
        }
        any_of.push(expr);
        // Figure 18-3, Disjunction.
        let states: Vec<Value> = any_of
            .iter()
            .map(|&expr| state_value(model, request.values, expr))
            .collect();
        if !states.contains(&Value::Known(1)) && states.contains(&Value::Error) {
            return Answer::Invalid(id);
        }
        if is_soft(id) {
            soft.push(any_of);
        } else {
            hard.push(any_of);
        }
    }
    let holds = |combination: &Vec<u64>, any_of: &[Expr]| {
        let results = evaluate_all(model, combination);
        any_of.iter().any(|expr| results[expr.index()] == Some(1))
    };
    let mut solutions: Vec<Vec<u64>> = combinations(model, request.values)
        .filter(|combination| hard.iter().all(|any_of| holds(combination, any_of)))
        .collect();
    // A later constraint has a higher priority.
    for any_of in soft.iter().rev() {
        let kept: Vec<Vec<u64>> = solutions
            .iter()
            .filter(|combination| holds(combination, any_of))
            .cloned()
            .collect();
        if !kept.is_empty() {
            solutions = kept;
        }
    }
    Answer::Solutions(solutions)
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
        Problem::build(seed, false)
    }

    /// [`generate`](Self::generate) with soft constraints and `disable soft` added.
    pub(crate) fn generate_soft(seed: u64) -> Problem {
        Problem::build(seed, true)
    }

    fn build(seed: u64, with_soft: bool) -> Problem {
        let mut generator = Generator {
            random: SplitMix64(seed),
            builder: ModelBuilder::new(),
            variables: Vec::new(),
            made: Vec::new(),
            state: None,
            state_handle: None,
            handles: Vec::new(),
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
        // Distributions, in one problem of three, from their own stream for the same
        // reason as the blocks.
        let mut weighting = SplitMix64(seed ^ 0x5555_5555_5555_5555);
        if weighting.below(3) == 0 {
            for _ in 0..1 + weighting.below(3) {
                let block = blocks[weighting.below(3) as usize];
                generator.distribution(&mut weighting, block, false);
            }
        }
        // The variables in the conditions of `disable soft`, which the reference
        // needs to be free of errors.
        let mut in_conditions = Vec::new();
        if with_soft {
            let mut softening = SplitMix64(seed ^ 0xaaaa_aaaa_aaaa_aaaa);
            for _ in 0..2 + softening.below(5) {
                let block = blocks[softening.below(3) as usize];
                in_conditions.extend(generator.soften(&mut softening, block));
            }
        }
        let Generator {
            mut random,
            builder,
            variables,
            state,
            ..
        } = generator;
        let model = builder.finish();
        let mut values: Vec<Value> = variables
            .iter()
            .map(|&variable| match random.below(20) {
                0 => Value::Error,
                1..=5 => Value::Known(random.below(model.width(variable).max_value() + 1)),
                _ => Value::Random,
            })
            .collect();
        // Made after all the others, so it is the last one.
        if state.is_some() {
            values.push(Value::Known(weighting.below(16)));
        }
        for number in in_conditions {
            if values[number] == Value::Error {
                values[number] = Value::Random;
            }
        }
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
        writeln!(description, "  distributions: {:?}", model.dists()).unwrap();
        writeln!(description, "  soft: {:?}", model.softs()).unwrap();
        writeln!(description, "  disable soft: {:?}", model.disables()).unwrap();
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
        };
        self.solver.solve(&[part], random)
    }
}

/// Makes the expressions of a [`Problem`].
struct Generator {
    random: SplitMix64,
    builder: ModelBuilder,
    variables: Vec<Expr>,
    /// The operators made so far, to be used again.
    made: Vec<Expr>,
    /// The variable that weights and bounds are computed from, if one was made. No
    /// call makes it random.
    state: Option<Expr>,
    /// The state variable as `disable soft` takes it.
    state_handle: Option<Variable>,
    /// The variables as `disable soft` takes them.
    handles: Vec<Variable>,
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
        self.handles.push(variable);
        variable.expr()
    }

    /// Adds a soft constraint, often one of a variable against a constant so that
    /// some contradict each other, a soft `dist`, or a `disable soft`. Returns the
    /// number of the variable in the condition of the `disable soft`, if it has one.
    fn soften(&mut self, random: &mut SplitMix64, block: BlockId) -> Option<usize> {
        match random.below(8) {
            0 | 1 => {
                let mut in_condition = None;
                let guard = match random.below(6) {
                    // Known for the whole call.
                    0 => Some(self.fixed(random, Width::BOOLEAN)),
                    // Random if the variable is.
                    1 | 2 => {
                        let number = random.below(self.variables.len() as u64) as usize;
                        in_condition = Some(number);
                        Some(self.against_constant(random, self.variables[number]))
                    }
                    _ => None,
                };
                let mut variables = Vec::new();
                for _ in 0..1 + random.below(2) {
                    let number = random.below(self.handles.len() as u64);
                    variables.push(self.handles[number as usize]);
                }
                // Only bounds and weights of a `dist` reference the state variable.
                if let Some(state) = self.state_handle
                    && random.below(4) == 0
                {
                    variables.push(state);
                }
                self.builder.disable_soft(block, guard, &variables);
                return in_condition;
            }
            2 => self.distribution(random, block, true),
            kind => {
                let guard = (random.below(4) == 0).then(|| self.boolean(1));
                let expr = if kind < 6 {
                    let number = random.below(self.variables.len() as u64);
                    self.against_constant(random, self.variables[number as usize])
                } else {
                    self.constraint()
                };
                self.builder.soft(block, guard, expr);
            }
        }
        None
    }

    /// `variable` compared with a constant of its width.
    fn against_constant(&mut self, random: &mut SplitMix64, variable: Expr) -> Expr {
        let width = self.builder.width(variable);
        let value = random.below(width.max_value() + 1);
        let value = self.builder.constant(width, value);
        match random.below(3) {
            0 => self.builder.equal(variable, value),
            1 => self.builder.less(variable, value),
            _ => self.builder.less(value, variable),
        }
    }

    /// The state variable brought to `width`.
    fn state(&mut self, width: Width) -> Expr {
        let four = self::width(4);
        let state = *self.state.get_or_insert_with(|| {
            let variable = self.builder.variable(four);
            self.state_handle = Some(variable);
            variable.expr()
        });
        if width < four {
            self.builder.truncate(state, width)
        } else {
            self.builder.zero_extend(state, width)
        }
    }

    /// A weight or a bound of width `width` that does not depend on random variables:
    /// mostly a constant, and else computed from the state variable.
    fn fixed(&mut self, random: &mut SplitMix64, width: Width) -> Expr {
        let value = random.below(width.max_value() + 1);
        let constant = self.builder.constant(width, value);
        match random.below(6) {
            0 => self.state(width),
            1 => {
                let state = self.state(width);
                self.builder.add(state, constant)
            }
            _ => constant,
        }
    }

    /// Adds a `dist` over a variable or an expression, sometimes signed, under a
    /// guard or with a default. Ranges can be empty, weights 0. With `soft`, its
    /// values are a soft constraint.
    fn distribution(&mut self, random: &mut SplitMix64, block: BlockId, soft: bool) {
        let expr = if random.below(4) == 0 {
            let width = self.width();
            self.expression(width, 1)
        } else {
            self.variables[random.below(self.variables.len() as u64) as usize]
        };
        let width = self.builder.width(expr);
        let guard = (random.below(4) == 0).then(|| self.boolean(1));
        let mut items = Vec::new();
        for _ in 0..1 + random.below(3) {
            let low = self.fixed(random, width);
            let high = if random.below(2) == 0 {
                low
            } else {
                self.fixed(random, width)
            };
            let weight_width = self::width(1 + random.below(3));
            let per = if random.below(2) == 0 {
                Per::Value
            } else {
                Per::Range
            };
            items.push(DistItem {
                range: DistRange::Values { low, high },
                weight: self.fixed(random, weight_width),
                per,
            });
        }
        // With a default the distribution rarely leaves values out.
        if random.below(4) != 0 {
            let weight_width = self::width(1 + random.below(3));
            items.push(DistItem {
                range: DistRange::Default,
                weight: self.fixed(random, weight_width),
                per: Per::Range,
            });
        }
        let builder = &mut self.builder;
        match (random.below(4) == 0, soft) {
            (false, false) => builder.dist(block, guard, expr, &items),
            (true, false) => builder.dist_signed(block, guard, expr, &items),
            (false, true) => builder.soft_dist(block, guard, expr, &items),
            (true, true) => builder.soft_dist_signed(block, guard, expr, &items),
        };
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

/// The solver gives solutions of the hard constraints and the soft ones that the
/// reference keeps, and says the same about calls without any.
#[test]
fn soft_problems_give_solutions_of_the_reference() {
    let [restricted, unproven] = [(); 2].map(|()| AtomicU32::new(0));
    for_seeds(0..1000, |seed| {
        let problem = Problem::generate_soft(seed);
        let description = &problem.description;
        let expected = answer(&problem.model, problem.request());
        let hard = Problem::generate(seed);
        let without = answer(&hard.model, hard.request());
        restricted.fetch_add(u32::from(expected != without), Relaxed);
        let mut solver = One::new(problem.model.clone());
        let mut words = SplitMix64(seed);
        let mut random = move || words.next();
        for _ in 0..3 {
            match (solver.solve(problem.request(), &mut random), &expected) {
                (Err(SolveError::InvalidConstraint { constraint, .. }), Answer::Invalid(id)) => {
                    assert_eq!(constraint, *id, "{description}");
                }
                (Ok(None), Answer::Solutions(solutions)) => {
                    assert!(solutions.is_empty(), "there are solutions\n{description}");
                }
                (Ok(Some(found)), Answer::Solutions(solutions)) => {
                    let found = found.values.to_vec();
                    assert!(
                        solutions.contains(&found),
                        "{found:?} is not among {solutions:?}\n{description}"
                    );
                }
                (Err(SolveError::LimitReached), Answer::Solutions(solutions))
                    if solutions.is_empty() =>
                {
                    unproven.fetch_add(1, Relaxed);
                    break;
                }
                (result, _) => panic!("{result:?} where {expected:?}\n{description}"),
            }
        }
    });
    let [restricted, unproven] = [restricted, unproven].map(AtomicU32::into_inner);
    println!(
        "{restricted} problems answered differently with soft constraints, \
         {unproven} without a solution ended at the limit of work"
    );
    assert!(restricted > 0);
}
