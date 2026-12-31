// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::collections::BTreeSet;
use std::error::Error;
use std::fmt;

use crate::budget::{self, Budget, CALL_LIMIT, DRAW_LIMIT, FREE_WORK};
use crate::join::{Joined, join};
use crate::model::{BinaryOperator, BlockId, ConstraintId, Expr, Model, Node};
use crate::order;
use crate::prepare::{Component, Layout, Prepared, Scratch, prepare};
use crate::random::{Choose, RandomSource, Uniform};
use crate::request::{ModelId, Part, Request, Value};
use crate::settle::{Unsettled, evaluate_states};
use crate::soft::{self, SoftOutcome, sort_by_strength};
use crate::steps::{Approximate, Choices, Drawing, Stop, Trials};

/// A constraint of one part of a call.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct PartConstraint {
    /// The number of the part in the call, from 0.
    pub part: usize,
    /// The constraint of that part's model.
    pub constraint: ConstraintId,
}

/// The values that [`Solver::solve`] has drawn.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Solution<'a> {
    /// The values of the variables of the first part in the order they were made,
    /// then those of the second, and so on.
    pub values: &'a [u64],
    /// `None` if the solutions have the probabilities of 18.5: all equally likely
    /// without a `dist`. Otherwise the values are legal, but only roughly as likely
    /// as that, and these are the constraints concerned, none where only
    /// [`weights`](Self::weights) says why: the exact draws ran out of work for some
    /// variables, whose values can be far from equally likely, as for long chains of
    /// comparisons, and have no particular distribution where only the final search
    /// finds one. For each group of them, the constraints that the most tries missed
    /// come first. So are the soft constraints that could not be decided, or were
    /// kept where the draw with them failed, and the constraints of variables that
    /// were drawn without their orderings.
    pub approximate: Option<&'a [PartConstraint]>,
    /// The distributions whose weights are only roughly followed, or not at all, so
    /// that the result is approximate: constraints connect their variables, and
    /// their items were chosen by the product of their weights; no items with a
    /// solution were found within the limits; or what an earlier solve of the call
    /// chose for them was given up.
    pub weights: &'a [PartConstraint],
    /// What became of each soft constraint in force whose guard is not false, the
    /// strongest first.
    pub soft: &'a [SoftResult],
    /// Whether the call as a whole was too hard: the groups of variables drawn took
    /// so much work that later ones have lost weights of distributions, orderings or
    /// soft constraints without a search for what they ask. `approximate` is then
    /// set.
    pub past_limit: bool,
}

/// What became of a soft constraint in a call.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SoftResult {
    /// The constraint.
    pub constraint: PartConstraint,
    /// Whether it holds, and if not, why.
    pub outcome: SoftOutcome,
}

/// A variable that [`Solver::reach`] has walked to from a constraint.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Reached {
    /// The number of the part with the constraint.
    pub part: usize,
    /// The number of the constraint's block in that part's model.
    pub block: usize,
    /// The number of the part with the variable.
    pub variable_part: usize,
    /// The number of the variable in that part's model.
    pub variable: usize,
}

/// Why [`Solver::solve`] has no answer.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SolveError {
    /// Evaluating this constraint is an error that does not depend on the random
    /// variables (18.5.12).
    InvalidConstraint {
        /// The number of the part in the call, from 0.
        part: usize,
        /// The constraint of that part's model.
        constraint: ConstraintId,
    },
    /// The `solve before` orderings that count in the call are circular (18.5.9).
    CircularOrder {
        /// The number of the part in the call, from 0.
        part: usize,
        /// The block of that part's model with an ordering on the circle.
        block: BlockId,
    },
}

impl fmt::Display for SolveError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            SolveError::InvalidConstraint { part, constraint } => write!(
                f,
                "evaluating constraint {} of part {part} is an error that does not depend on \
                 the random variables",
                constraint.index()
            ),
            SolveError::CircularOrder { part, block } => write!(
                f,
                "the variable ordering of block {} of part {part} is circular",
                block.index()
            ),
        }
    }
}

impl Error for SolveError {}

/// The value of an expression that known operands decide while another is random: a bit-wise
/// and or or, and a select, as an implication is, whose arms agree.
fn absorbed(model: &Model, expr: Expr, values: &[Value]) -> Option<Value> {
    let node = &model.nodes()[expr.index()].0;
    if let Node::Select {
        condition,
        then,
        otherwise,
    } = node
    {
        let value = values[then.index()];
        let agree = matches!(value, Value::Known(_)) && value == values[otherwise.index()];
        return (agree && !matches!(values[condition.index()], Value::Error(_))).then_some(value);
    }
    let Node::Binary {
        operator,
        left,
        right,
    } = node
    else {
        return None;
    };
    let decides = match operator {
        BinaryOperator::And => Value::Known(0),
        BinaryOperator::Or => Value::Known(model.width(expr).max_value()),
        _ => return None,
    };
    [(left, right), (right, left)]
        .iter()
        .any(|(one, other)| {
            values[one.index()] == decides && !matches!(values[other.index()], Value::Error(_))
        })
        .then_some(decides)
}

/// Draws values that satisfy the constraints of models.
#[derive(Clone, Debug, Default)]
pub struct Solver {
    /// The number of the first constraint of each part of the last call, and of its
    /// first block.
    starts: Vec<usize>,
    block_starts: Vec<usize>,
    /// The position of the first value of each part of the last call.
    value_starts: Vec<usize>,
    /// Each at its [`ModelId::index`].
    models: Vec<Model>,
    scratch: Scratch,
    /// What [`solve`](Self::solve) returns, kept to reuse its allocation, as are the
    /// following.
    solution: Vec<u64>,
    approximate: Vec<PartConstraint>,
    weights: Vec<PartConstraint>,
    soft: Vec<SoftResult>,
    past_limit: bool,
    /// The values and flags of a joined model, and its solution.
    values: Vec<Value>,
    enabled: Vec<bool>,
    joint: Vec<u64>,
    walk: Walk,
}

/// What [`Solver::reach`] has to visit, and has visited, kept to reuse its allocation.
#[derive(Clone, Debug, Default)]
struct Walk {
    stack: Vec<Expr>,
    seen: Vec<usize>,
}

impl Walk {
    /// Calls `visit` with the block and variable of each constraint of an enabled block
    /// and variable that a walk from it reaches through expressions that are random in
    /// `values`, one per expression.
    fn walk(
        &mut self,
        model: &Model,
        values: &[Value],
        enabled: &[bool],
        mut visit: impl FnMut(usize, usize),
    ) {
        let known = |expr: Expr| match values[expr.index()] {
            Value::Known(value) => Some(value),
            _ => None,
        };
        // The constraint that last reached each expression, counted from 1.
        self.seen.clear();
        self.seen.resize(values.len(), 0);
        for (constraint, root) in model.constraints() {
            let block = model.block(constraint).0;
            if !enabled[block] {
                continue;
            }
            self.stack.push(root);
            while let Some(expr) = self.stack.pop() {
                let at = expr.index();
                if self.seen[at] == constraint.0 + 1 || values[at] != Value::Random {
                    continue;
                }
                self.seen[at] = constraint.0 + 1;
                match &model.nodes()[at].0 {
                    Node::Variable(number) => visit(block, *number),
                    node => self.stack.extend(node.relevant_operands(known)),
                }
            }
        }
    }
}

/// Fills `values` with the value of every expression of the model, given those of its
/// variables, as [`Solver::reach`] takes it.
fn evaluate_for_reach(model: &Model, variables: &[Value], absorb: bool, values: &mut Vec<Value>) {
    let count = model.nodes().len();
    values.clear();
    values.resize(count, Value::Random);
    for index in 0..count {
        let expr = model.expression(index);
        evaluate_states(model, variables, std::iter::once(expr), values);
        if absorb
            && values[index] == Value::Random
            && let Some(decided) = absorbed(model, expr, values)
        {
            values[index] = decided;
        }
    }
}

impl Solver {
    /// A solver without models.
    pub fn new() -> Solver {
        Solver::default()
    }

    /// Takes `model`, to be solved in later calls.
    pub fn add(&mut self, model: Model) -> ModelId {
        self.models.push(model);
        ModelId(self.models.len() - 1)
    }

    /// The model with this id. Panics if the id is of another solver and out of range.
    pub fn model(&self, id: ModelId) -> &Model {
        &self.models[id.0]
    }

    /// The id with this [`ModelId::index`], or `None` if the solver has no such model.
    pub fn model_id(&self, number: u32) -> Option<ModelId> {
        let number = number as usize;
        (number < self.models.len()).then_some(ModelId(number))
    }

    /// Calls `visit` for each variable that a constraint of an enabled block can depend
    /// on, in a call that gives the variables of the `parts` their values: one that a walk
    /// from the constraint reaches through expressions that these values leave random,
    /// into the members of its lists. A variable can come more than once. The parts have
    /// no links, so that the variables of different parts stay apart: give each the
    /// value of the variable it stands for.
    ///
    /// An expression is random as [`solve`](Self::solve) takes it (18.5.12), so that the
    /// variables are those whose errors it can see. With `absorb`, the walk asks instead
    /// whether an expression has one value whatever the random variables are: a known 0 then
    /// also decides a bit-wise and, a known value of all ones a bit-wise or (Table 11-11),
    /// and two arms that agree a `?:`. Of a `?:` with a known condition it takes the selected
    /// operand.
    ///
    /// Panics if a part is not as described at [`Part`] or has a link.
    pub fn reach(&mut self, parts: &[Part<'_>], absorb: bool, mut visit: impl FnMut(Reached)) {
        for (number, part) in parts.iter().enumerate() {
            check_part(number, &self.models[part.model.0], part);
            assert!(part.links.is_empty(), "part {number} of a walk has a link");
        }
        // One part without lists is its model as it is.
        if let [part] = parts
            && self.models[part.model.0].lists() == 0
        {
            let model = &self.models[part.model.0];
            evaluate_for_reach(model, part.values, absorb, &mut self.values);
            self.walk
                .walk(model, &self.values, part.enabled, |block, variable| {
                    visit(Reached {
                        part: 0,
                        block,
                        variable_part: 0,
                        variable,
                    });
                });
            return;
        }
        let joined = join(&self.models, parts);
        let mut given = Vec::new();
        merge(&joined, parts, &mut given, &mut self.enabled);
        evaluate_for_reach(&joined.model, &given, absorb, &mut self.values);
        // Where the blocks and the variables of each part start in the joined model.
        let (mut blocks, mut variables) = (Vec::new(), Vec::new());
        let (mut block, mut variable) = (0, 0);
        for part in parts {
            blocks.push(block);
            variables.push(variable);
            block += part.enabled.len();
            variable += part.values.len();
        }
        self.walk.walk(
            &joined.model,
            &self.values,
            &self.enabled,
            |block, number| {
                let (part, block) = part_and_number(block, &blocks);
                let (variable_part, variable) = part_and_number(number, &variables);
                visit(Reached {
                    part,
                    block,
                    variable_part,
                    variable,
                });
            },
        );
    }

    /// Values for every variable of the parts that satisfy the enabled constraints of
    /// all of them, all solutions equally likely (18.5.9) unless the result says it is
    /// [approximate](Solution::approximate); `None` if it is proved that there is
    /// no solution.
    ///
    /// The values are those of the variables of the first part in the order they were
    /// made, then those of the second, and so on; a linked variable has the value of
    /// the one it is. A known variable has its value, and one whose value is
    /// [`Value::Error`] has 0. The random bits read depend only on the models, the
    /// parts and what the source returns.
    ///
    /// A call of several parts solves the model that they make together.
    ///
    /// The limits count work, never time, and no call fails for them. They bound the
    /// search for exact solutions, after which an approximate one takes as long as it
    /// takes. Each set of random variables that constraints connect has a limit of its
    /// own for exact draws. Once one has reached it, the sets after it share the
    /// limits: among many hard ones, each gets fewer exact tries and fewer approximate
    /// results to choose from. The work of the sets of a call also adds up, and past a
    /// limit of it, the later ones get no search for what they may lose
    /// ([`Solution::past_limit`]).
    ///
    /// Panics if a part is not as described at [`Part`].
    pub fn solve(
        &mut self,
        parts: &[Part<'_>],
        random: &mut impl RandomSource,
    ) -> Result<Option<Solution<'_>>, SolveError> {
        let found = self.run(parts, random, &mut Choices::default())?;
        Ok(found.map(|approximate| self.solution(approximate)))
    }

    /// [`solve`](Self::solve) with what `choices` carries, leaving the values here:
    /// whether they are approximate, or `None` if there are none.
    pub(crate) fn run(
        &mut self,
        parts: &[Part<'_>],
        random: &mut impl RandomSource,
        choices: &mut Choices,
    ) -> Result<Option<bool>, SolveError> {
        for (number, part) in parts.iter().enumerate() {
            check_part(number, &self.models[part.model.0], part);
        }
        self.starts.clear();
        self.block_starts.clear();
        self.value_starts.clear();
        let (mut start, mut block_start, mut value_start) = (0, 0, 0);
        for part in parts {
            self.value_starts.push(value_start);
            value_start += part.values.len();
            self.starts.push(start);
            start += self.models[part.model.0].constraint_count();
            self.block_starts.push(block_start);
            block_start += self.models[part.model.0].blocks();
        }
        // One part without links is its model as it is, unless a `disable soft` has
        // to be applied to it or a list replaced.
        if let [part] = parts
            && part.links.is_empty()
            && !self.models[part.model.0].disables()
            && self.models[part.model.0].lists() == 0
        {
            let model = &self.models[part.model.0];
            let request = Request {
                values: part.values,
                enabled: part.enabled,
            };
            let found = solve_model(
                model,
                request,
                random,
                choices,
                &mut self.scratch,
                &mut self.solution,
            );
            sort_by_strength(model, &mut choices.outcomes, |&(id, _)| id);
            self.past_limit = choices.past_limit;
            return self.outcome(found, &choices.outcomes);
        }
        let joined = join(&self.models, parts);
        merge(&joined, parts, &mut self.values, &mut self.enabled);
        // The variables that the choices name by their positions among the values of
        // the parts are variables of the joined model.
        let there = |variable: &mut usize| *variable = joined.variables[*variable];
        choices.sizes.iter_mut().for_each(there);
        choices.chosen_sizes.iter_mut().for_each(there);
        choices.carried.join(&joined.variables);
        let request = Request {
            values: &self.values,
            enabled: &self.enabled,
        };
        let found = solve_model(
            &joined.model,
            request,
            random,
            choices,
            &mut self.scratch,
            &mut self.joint,
        );
        self.solution.clear();
        if matches!(found, Ok(Some(_))) {
            let joint = joined.variables.iter().map(|&number| self.joint[number]);
            self.solution.extend(joint);
        }
        choices.chosen.split(&joined.variables);
        choices.dropped.split(&joined.variables);
        sort_by_strength(&joined.model, &mut choices.outcomes, |&(id, _)| id);
        self.past_limit = choices.past_limit;
        self.outcome(found, &choices.outcomes)
    }

    /// Adds a distribution to those whose weights the last [`run`](Self::run) has
    /// followed only roughly.
    pub(crate) fn roughly_weighed(&mut self, dist: PartConstraint) {
        if !self.weights.contains(&dist) {
            self.weights.push(dist);
        }
    }

    /// The part of the last [`run`](Self::run) that has the value at this position,
    /// and the number of its variable there.
    pub(crate) fn variable_of(&self, position: usize) -> (usize, usize) {
        part_and_number(position, &self.value_starts)
    }

    /// The values that [`run`](Self::run) left.
    pub(crate) fn solution(&self, approximate: bool) -> Solution<'_> {
        Solution {
            values: &self.solution,
            approximate: approximate.then_some(self.approximate.as_slice()),
            weights: &self.weights,
            soft: &self.soft,
            past_limit: self.past_limit,
        }
    }

    /// [`in_parts`] for the parts of the last [`run`](Self::run).
    pub(crate) fn part_of(&self, constraint: ConstraintId) -> PartConstraint {
        in_parts(constraint, &self.starts)
    }

    /// What [`run`](Self::run) returns for what [`solve_model`] has `found` in the
    /// model of the parts.
    fn outcome(
        &mut self,
        found: Result<Option<Option<Approximate>>, Failure>,
        outcomes: &[(ConstraintId, SoftOutcome)],
    ) -> Result<Option<bool>, SolveError> {
        let starts = &self.starts;
        self.soft.clear();
        self.soft
            .extend(outcomes.iter().map(|&(constraint, outcome)| SoftResult {
                constraint: in_parts(constraint, starts),
                outcome,
            }));
        match found {
            Ok(None) => Ok(None),
            Ok(Some(found)) => {
                let approximate = found.is_some();
                let found = found.unwrap_or_default();
                for (list, constraints) in [
                    (&mut self.approximate, found.constraints),
                    (&mut self.weights, found.weights),
                ] {
                    // A constraint can be on two groups.
                    let mut named = BTreeSet::new();
                    list.clear();
                    list.extend(
                        (constraints.into_iter())
                            .filter(|constraint| named.insert(constraint.index()))
                            .map(|constraint| in_parts(constraint, starts)),
                    );
                }
                Ok(Some(approximate))
            }
            Err(Failure::Constraint(constraint)) => {
                let PartConstraint { part, constraint } = in_parts(constraint, starts);
                Err(SolveError::InvalidConstraint { part, constraint })
            }
            Err(Failure::Circle(block)) => {
                let (part, number) = part_and_number(block.index(), &self.block_starts);
                let block = BlockId(number);
                Err(SolveError::CircularOrder { part, block })
            }
        }
    }
}

/// The values and flags of a call of the model that `joined` the parts make.
fn merge(joined: &Joined, parts: &[Part], values: &mut Vec<Value>, enabled: &mut Vec<bool>) {
    values.clear();
    let given = parts.iter().flat_map(|part| part.values);
    for (&number, &value) in joined.variables.iter().zip(given) {
        // The first of the linked variables gives the value.
        if number == values.len() {
            values.push(value);
        }
    }
    enabled.clear();
    enabled.extend(parts.iter().flat_map(|part| part.enabled));
}

/// Panics unless part `number` of a call has one value per variable and one flag per
/// block of its model, and each known value fits its variable. A linked variable's
/// value is ignored.
fn check_part(number: usize, model: &Model, part: &Part) {
    let variables = model.variables();
    assert_eq!(
        part.values.len(),
        variables.len(),
        "wrong number of values in part {number}"
    );
    assert_eq!(
        part.enabled.len(),
        model.blocks(),
        "wrong number of enable flags in part {number}"
    );
    for (variable, (&expr, &value)) in variables.iter().zip(part.values).enumerate() {
        if let Value::Known(value) = value
            && value > model.width(expr).max_value()
        {
            let linked = part.links.iter().any(|link| link.variable == variable);
            assert!(
                linked,
                "value {value} of variable {variable} of part {number} does not fit"
            );
        }
    }
}

/// A constraint of the model of the parts in the numbers of the parts, `starts`
/// having the number of the first constraint of each part.
fn in_parts(constraint: ConstraintId, starts: &[usize]) -> PartConstraint {
    let (part, number) = part_and_number(constraint.index(), starts);
    let constraint = ConstraintId(number);
    PartConstraint { part, constraint }
}

/// The part that has the constraint, block or value with this number among those of
/// all parts, and its number there, `starts` having the number of the first of each
/// part.
fn part_and_number(number: usize, starts: &[usize]) -> (usize, usize) {
    // Of parts without any, which start where the next does, the last.
    let part = starts.partition_point(|&start| start <= number) - 1;
    (part, number - starts[part])
}

/// Why a model has no values, apart from there being no solution.
enum Failure {
    /// Evaluating this constraint fails.
    Constraint(ConstraintId),
    /// The orderings are circular, one of them being in this block.
    Circle(BlockId),
}

/// Writes into `solution` a value for every variable of `model`, requiring what
/// `choices` carries and adding what it chooses. What is carried for a component that
/// has no solution with it is given up. `None`: there is no solution. The error is the
/// constraint of `model` whose evaluation fails.
fn solve_model(
    model: &Model,
    request: Request,
    random: &mut impl RandomSource,
    choices: &mut Choices,
    scratch: &mut Scratch,
    solution: &mut Vec<u64>,
) -> Result<Option<Option<Approximate>>, Failure> {
    // For the lookups.
    choices.sizes.sort_unstable();
    choices.chosen_sizes.sort_unstable();
    // A circle is found before anything is evaluated: without an order there is
    // nothing to solve in.
    let counts = |variable: usize| {
        request.values[variable] == Value::Random
            || choices.chosen_sizes.binary_search(&variable).is_ok()
    };
    let heights = order::heights(model, counts, request.enabled).map_err(Failure::Circle)?;
    let layout = Layout::new(model, request);
    let prepared: Vec<Prepared> = (layout.components.iter())
        .map(|component| {
            let mut prepared = prepare(model, request, component, choices, &heights, scratch);
            while matches!(prepared, Prepared::Unsatisfiable) && give_up(model, component, choices)
            {
                prepared = prepare(model, request, component, choices, &heights, scratch);
            }
            prepared
        })
        .collect();

    // Of the errors and the proofs that there is no solution, the first in this order
    // counts, whichever component it is from: an error that settling finds, a
    // constraint that is false, narrowing or planning.
    let failed = prepared.iter().filter_map(|prepared| match prepared {
        Prepared::Failed(failed) => Some(*failed),
        _ => None,
    });
    if let Some(failed) = failed.min_by_key(Unsettled::rank) {
        return Err(Failure::Constraint(failed.constraint()));
    }
    let drawable = |prepared: &Prepared| matches!(prepared, Prepared::Ready(_) | Prepared::Soft(_));
    if !(prepared.iter()).all(drawable) {
        return Ok(None);
    }

    solution.clear();
    let given = request.values.iter().map(|&value| match value {
        Value::Known(value) => value,
        // Drawing writes the random ones.
        Value::Random | Value::Error(_) => 0,
    });
    solution.extend(given);
    let soft = |prepared: &Prepared| matches!(prepared, Prepared::Soft(_));
    if prepared.iter().any(soft) {
        scratch.tried.clone_from(solution);
        scratch.known.clone_from(solution);
    }
    let mut drawing = Drawing {
        model,
        choose: Uniform::new(random as &mut dyn RandomSource),
        // Each component sets its own.
        work: Budget::default(),
        scratch,
        solution,
        approximate: None,
        shared: None,
        stuck: None,
        // Each component sets its own.
        choosing: Budget::default(),
        completing: Budget::default(),
        cut: false,
        first_only: false,
        spent: 0,
        guided_seen: 0,
        lost: false,
        choices,
        heights: &heights,
        capped: false,
        trials: Trials::default(),
        waiting: (prepared.iter())
            .filter_map(|prepared| match prepared {
                Prepared::Ready(open) => {
                    Some(open.of_groups.iter().filter(|&&(_, miss)| miss).count())
                }
                _ => None,
            })
            .sum::<usize>() as u64,
    };
    for (component, prepared) in layout.components.iter().zip(prepared) {
        // Each component has the whole draw limit. What narrowing it took is part of
        // it; splitting has a limit of its own.
        drawing.work = Budget::new(DRAW_LIMIT);
        drawing.renew_capped();
        drawing.cut = drawing.choices.excess > budget::scaled(CALL_LIMIT);
        let chosen = drawing.choices.chosen.mark();
        // With what is carried there may be no solution that narrowing does not show,
        // so the searches are capped, and a failure is no proof: what is carried is
        // given up.
        let mark = drawing.mark();
        let carries = |choices: &Choices| choices.carried.any_in(model, component);
        drawing.capped = carries(drawing.choices);
        let outcomes = drawing.choices.outcomes.len();
        let mut drawn = draw(&mut drawing, component, request, prepared);
        while drawn.is_err() && drawing.capped {
            drawing.back(mark);
            if !give_up(model, component, drawing.choices) {
                break;
            }
            let again = prepare(
                model,
                request,
                component,
                drawing.choices,
                &heights,
                drawing.scratch,
            );
            drawing.capped = carries(drawing.choices);
            if matches!(again, Prepared::Ready(_) | Prepared::Soft(_)) {
                drawn = draw(&mut drawing, component, request, again);
            }
        }
        drawing.capped = false;
        let work = drawing.take_work();
        let excess = work.saturating_sub(budget::scaled(FREE_WORK));
        drawing.choices.excess = drawing.choices.excess.saturating_add(excess);
        if drawn.is_err() {
            return Ok(None);
        }
        #[cfg(test)]
        if let Some((variable, value)) = tests::WRONG.get() {
            drawing.solution[variable] = value;
        }
        let kept = &drawing.choices.outcomes[outcomes..];
        component.verify(model, request, kept, drawing.scratch, drawing.solution);
        keep(model, component, drawing.choices, chosen);
    }
    drawing.choices.past_limit |= drawing.lost;
    let mut approximate = drawing.approximate;
    let dropped = &drawing.choices.dropped;
    if !dropped.is_empty() {
        let approximate = approximate.get_or_insert_default();
        let dists = dropped.dists.iter().map(|&(id, _)| id);
        approximate.weights.extend(dists);
    }
    Ok(Some(approximate))
}

/// Draws a component that [`prepare`] has found to have a problem to draw.
fn draw<C: Choose>(
    drawing: &mut Drawing<'_, C>,
    component: &Component,
    request: Request,
    prepared: Prepared,
) -> Result<(), Stop> {
    match prepared {
        Prepared::Ready(open) => {
            drawing.work.spend(open.work);
            drawing.count(open.split);
            drawing.choices.outcomes.extend_from_slice(&open.outcomes);
            drawing.component(component, request, &open)
        }
        Prepared::Soft(open) => soft::draw(drawing, component, request, &open),
        _ => unreachable!("every component has a problem to draw"),
    }
}

/// [`Kept::give_up`] for what `choices` carries.
fn give_up(model: &Model, component: &Component, choices: &mut Choices) -> bool {
    let Choices {
        carried, dropped, ..
    } = choices;
    carried.give_up(model, component, dropped)
}

/// Forgets what has been chosen for a component since `chosen`, unless one of its
/// variables is a size of this solve: a later solve has to keep only what is chosen
/// with a size.
fn keep(model: &Model, component: &Component, choices: &mut Choices, chosen: (usize, usize)) {
    let size = |variable: usize| choices.sizes.binary_search(&variable).is_ok();
    if !component.numbers(model).any(size) {
        choices.chosen.back(chosen);
    }
}

#[cfg(test)]
mod tests;
