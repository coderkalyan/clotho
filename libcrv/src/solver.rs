// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::collections::BTreeSet;
use std::error::Error;
use std::fmt;

use crate::budget::{Budget, DRAW_LIMIT};
use crate::join::{Joined, join};
use crate::model::{BinaryOperator, ConstraintId, Expr, Model, Node};
use crate::prepare::{Component, Layout, Prepared, Scratch, prepare};
use crate::random::{RandomSource, Uniform};
use crate::request::{ModelId, Part, Request, Value};
use crate::settle::{Unsettled, evaluate_states};
use crate::steps::{Choices, Drawing};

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
    /// as that, for one or more of these reasons, and these are the constraints
    /// concerned:
    ///
    /// - The exact draws ran out of work for some variables. Their values can be far
    ///   from equally likely, as for long chains of comparisons, and have no
    ///   particular distribution where only the final search finds one. For each
    ///   group of them, the constraints that the most tries missed come first.
    /// - Distributions whose variables constraints connect had their items chosen by
    ///   the product of their weights.
    /// - No items with a solution were found within the limits, so that the weights
    ///   of the distributions named are not followed.
    pub approximate: Option<&'a [PartConstraint]>,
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
    /// Each at its [`ModelId::index`].
    models: Vec<Model>,
    scratch: Scratch,
    /// What [`solve`](Self::solve) returns, kept to reuse its allocation, as are the
    /// following.
    solution: Vec<u64>,
    approximate: Vec<PartConstraint>,
    /// The values and flags of a joined model, and its solution.
    values: Vec<Value>,
    enabled: Vec<bool>,
    joint: Vec<u64>,
    /// What [`reach`](Self::reach) has to visit, and has visited.
    stack: Vec<Expr>,
    seen: Vec<usize>,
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

    /// Calls `visit` with each variable that a constraint of an enabled block can depend
    /// on, after that block, in a call that gives the model's variables `values`: one that
    /// a walk from the constraint reaches through expressions that these values leave
    /// random. A variable can come more than once.
    ///
    /// An expression is random as [`solve`](Self::solve) takes it (18.5.12), so that the
    /// variables are those whose errors it can see. With `absorb`, the walk asks instead
    /// whether an expression has one value whatever the random variables are: a known 0 then
    /// also decides a bit-wise and, a known value of all ones a bit-wise or (Table 11-11),
    /// and two arms that agree a `?:`. Of a `?:` with a known condition it takes the selected
    /// operand.
    ///
    /// Panics unless there is one value per variable and one flag per block.
    pub fn reach(
        &mut self,
        model: ModelId,
        values: &[Value],
        enabled: &[bool],
        absorb: bool,
        mut visit: impl FnMut(usize, usize),
    ) {
        self.evaluate(model, values, absorb);
        let model = &self.models[model.0];
        assert_eq!(enabled.len(), model.blocks(), "one flag per block");
        let values = &self.values;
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

    /// Fills `values` with the value of every expression of the model, as
    /// [`reach`](Self::reach) takes it.
    fn evaluate(&mut self, model: ModelId, variables: &[Value], absorb: bool) {
        let model = &self.models[model.0];
        assert_eq!(
            variables.len(),
            model.variables().len(),
            "one value per variable"
        );
        let count = model.nodes().len();
        self.values.clear();
        self.values.resize(count, Value::Random);
        for index in 0..count {
            let expr = model.expression(index);
            evaluate_states(model, variables, std::iter::once(expr), &mut self.values);
            if absorb
                && self.values[index] == Value::Random
                && let Some(decided) = absorbed(model, expr, &self.values)
            {
                self.values[index] = decided;
            }
        }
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
    /// own for exact draws, so a call does not reach it for having many of them. Once
    /// one has reached it, the sets after it share the limits: among many hard ones,
    /// each gets fewer exact tries and fewer approximate results to choose from.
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
        // One part without links is its model as it is.
        if let [part] = parts
            && part.links.is_empty()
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
            return self.outcome(found, parts);
        }
        let joined = join(&self.models, parts);
        merge(&joined, parts, &mut self.values, &mut self.enabled);
        let request = Request {
            values: &self.values,
            enabled: &self.enabled,
        };
        // The sizes, given by their positions among the values of the parts, are
        // variables of the joined model.
        for size in &mut choices.sizes {
            *size = joined.variables[*size];
        }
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
        self.outcome(found, parts)
    }

    /// The values that [`run`](Self::run) left.
    pub(crate) fn solution(&self, approximate: bool) -> Solution<'_> {
        Solution {
            values: &self.solution,
            approximate: approximate.then_some(self.approximate.as_slice()),
        }
    }

    /// [`in_parts`] with the models of this solver.
    pub(crate) fn part_of(&self, constraint: ConstraintId, parts: &[Part]) -> PartConstraint {
        in_parts(constraint, &self.models, parts)
    }

    /// What [`run`](Self::run) returns for what [`solve_model`] has `found` in the
    /// model of the parts.
    fn outcome(
        &mut self,
        found: Result<Option<Approximate>, ConstraintId>,
        parts: &[Part],
    ) -> Result<Option<bool>, SolveError> {
        let models = &self.models;
        match found {
            Ok(None) => Ok(None),
            Ok(Some(constraints)) => {
                let approximate = constraints.is_some();
                // A constraint can be on two groups.
                let mut named = BTreeSet::new();
                let each = constraints.into_iter().flatten();
                self.approximate.clear();
                self.approximate.extend(
                    each.filter(|constraint| named.insert(constraint.index()))
                        .map(|constraint| in_parts(constraint, models, parts)),
                );
                Ok(Some(approximate))
            }
            Err(constraint) => {
                let PartConstraint { part, constraint } = in_parts(constraint, models, parts);
                Err(SolveError::InvalidConstraint { part, constraint })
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

/// A constraint of the model of the parts in the numbers of the parts.
fn in_parts(constraint: ConstraintId, models: &[Model], parts: &[Part]) -> PartConstraint {
    let mut number = constraint.index();
    // Each part has its constraints in the joined model after those before it.
    for (part, each) in parts.iter().enumerate() {
        let count = models[each.model.0].constraint_count();
        if number < count {
            let constraint = ConstraintId(number);
            return PartConstraint { part, constraint };
        }
        number -= count;
    }
    unreachable!("the joined model has what the parts have")
}

/// The constraints of the groups that the fallback has drawn, if it has drawn any.
type Approximate = Option<Vec<ConstraintId>>;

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
) -> Result<Option<Approximate>, ConstraintId> {
    let layout = Layout::new(model, request);
    let prepared: Vec<Prepared> = (layout.components.iter())
        .map(|component| {
            let prepared = prepare(model, request, component, choices, scratch);
            if !matches!(prepared, Prepared::Unsatisfiable) || !component.carries(choices) {
                return prepared;
            }
            give_up(component, choices);
            prepare(model, request, component, choices, scratch)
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
        return Err(failed.constraint());
    }
    if !(prepared.iter()).all(|prepared| matches!(prepared, Prepared::Ready(_))) {
        return Ok(None);
    }

    solution.clear();
    let given = request.values.iter().map(|&value| match value {
        Value::Known(value) => value,
        // Drawing writes the random ones.
        Value::Random | Value::Error(_) => 0,
    });
    solution.extend(given);
    let mut drawing = Drawing {
        model,
        choose: Uniform::new(random),
        // Each component sets its own.
        work: Budget::default(),
        scratch,
        solution,
        approximate: None,
        shared: None,
        // Each component sets its own.
        choosing: Budget::default(),
        choices,
        capped: false,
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
        let Prepared::Ready(open) = prepared else {
            unreachable!("every component has a problem to draw");
        };
        // Each component has the whole limit, so that a call does not run out of work
        // for having many of them. What narrowing it took is part of it; splitting has
        // a limit of its own.
        drawing.work = Budget::new(DRAW_LIMIT);
        drawing.work.spend(open.work);
        let chosen = drawing.choices.chosen.len();
        if component.carries(drawing.choices) {
            // With what is carried there may be no solution that narrowing does not
            // show, so the searches are capped, and a failure is no proof.
            let mark = drawing.mark();
            drawing.capped = true;
            let drawn = drawing.component(component, request, &open);
            drawing.capped = false;
            if drawn.is_err() {
                drawing.back(mark);
                give_up(component, drawing.choices);
                let again = prepare(model, request, component, drawing.choices, drawing.scratch);
                let Prepared::Ready(open) = again else {
                    return Ok(None);
                };
                drawing.work.spend(open.work);
                if drawing.component(component, request, &open).is_err() {
                    return Ok(None);
                }
            }
        } else if drawing.component(component, request, &open).is_err() {
            return Ok(None);
        }
        // A later solve has to require only what is chosen together with a size.
        let sized = |&size: &usize| component.has(model.variables()[size]);
        if drawing.choices.chosen.len() > chosen && !drawing.choices.sizes.iter().any(sized) {
            drawing.choices.chosen.truncate(chosen);
        }
    }
    let mut approximate = drawing.approximate;
    let dropped = std::mem::take(&mut drawing.choices.dropped);
    if !dropped.is_empty() {
        approximate
            .get_or_insert_default()
            .extend(dropped.iter().copied());
    }
    drawing.choices.dropped = dropped;
    Ok(Some(approximate))
}

/// Gives up what `choices` carries for the constraints of a component.
fn give_up(component: &Component, choices: &mut Choices) {
    let constraints = component.constraints();
    let Choices {
        carried, dropped, ..
    } = choices;
    carried.retain(|&(id, _)| {
        let found = constraints.binary_search_by_key(&id.index(), |(each, _)| each.index());
        if found.is_ok() {
            dropped.push(id);
        }
        found.is_err()
    });
}

#[cfg(test)]
mod tests;
