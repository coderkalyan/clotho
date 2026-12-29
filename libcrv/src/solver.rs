// SPDX-License-Identifier: MIT

//! Solving a model for the values of one call.

use std::error::Error;
use std::fmt;

use crate::budget::{Budget, DRAW_LIMIT};
use crate::join::{Joined, join};
use crate::model::{BinaryOperator, ConstraintId, Expr, Model, Node};
use crate::prepare::{Layout, Prepared, Scratch, prepare};
use crate::random::{RandomSource, Uniform};
use crate::request::{ModelId, Part, Request, Value};
use crate::settle::{Unsettled, evaluate_states};
use crate::soft::Disabled;
use crate::steps::{Drawing, Drawn};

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
    /// No solution was found within the limit of work, and none was ruled out; or
    /// whether a soft constraint can be kept was not decided within it.
    LimitReached {
        /// Where the work ran out while drawing a distribution: the number of its part
        /// in the call, from 0, and its constraint in that part's model. Of several
        /// that constraints connect, the first.
        dist: Option<(usize, ConstraintId)>,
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
            SolveError::LimitReached { dist } => {
                f.write_str("no solution was found within the limit of work")?;
                match dist {
                    Some((part, constraint)) => write!(
                        f,
                        ", which ran out at the distribution of constraint {} of part {part}",
                        constraint.index()
                    ),
                    None => Ok(()),
                }
            }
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
        return (agree && values[condition.index()] != Value::Error).then_some(value);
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
        .any(|(one, other)| values[one.index()] == decides && values[other.index()] != Value::Error)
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
    /// What [`left_out`](Self::left_out) returns.
    left_out: Vec<(usize, ConstraintId)>,
    /// The same in the numbers of the model that is solved.
    joint_left_out: Vec<ConstraintId>,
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

    /// The soft constraints that the last call of [`solve`](Self::solve) left out, if
    /// it returned a solution, else none: each as the number of its part and its
    /// number in that part's model, in that order. These are the ones that the call
    /// treats as replaced by 1 (18.5.13): those that cannot be kept, those that are
    /// false on state values, and those that a `disable soft` covers, with a random
    /// condition where the solution has it 1. One of a disabled block is not among
    /// them.
    pub fn left_out(&self) -> &[(usize, ConstraintId)] {
        &self.left_out
    }

    /// Values for every variable of the parts that satisfy the enabled constraints of
    /// all of them, all solutions equally likely (18.5.9) but for what a
    /// [`dist`](crate::ModelBuilder::dist) weighs; `None` if there is no solution. Of
    /// the soft constraints, those that are kept count (18.5.13).
    ///
    /// The values are those of the variables of the first part in the order they were
    /// made, then those of the second, and so on; a linked variable has the value of
    /// the one it is. A known variable has its value, and one whose value is
    /// [`Value::Error`] has 0. The random bits read depend only on the models, the
    /// parts and what the source returns.
    ///
    /// A call of several parts solves the model that they make together.
    ///
    /// Each set of random variables that constraints connect has its own limit of
    /// work, so a call does not reach it for having many of them.
    ///
    /// Panics if a part is not as described at [`Part`].
    pub fn solve(
        &mut self,
        parts: &[Part<'_>],
        random: &mut impl RandomSource,
    ) -> Result<Option<&[u64]>, SolveError> {
        for (number, part) in parts.iter().enumerate() {
            check_part(number, &self.models[part.model.0], part);
        }
        self.left_out.clear();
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
                &mut self.scratch,
                (&mut self.solution, &mut self.joint_left_out),
            )?;
            if found {
                let left_out = self.joint_left_out.iter().map(|&id| (0, id));
                self.left_out.extend(left_out);
            }
            return Ok(found.then_some(self.solution.as_slice()));
        }
        let models = &self.models;
        let joined = join(models, parts);
        merge(&joined, parts, &mut self.values, &mut self.enabled);
        let request = Request {
            values: &self.values,
            enabled: &self.enabled,
        };
        let found = solve_model(
            &joined.model,
            request,
            random,
            &mut self.scratch,
            (&mut self.joint, &mut self.joint_left_out),
        )
        .map_err(|error| in_parts(error, models, parts))?;
        self.solution.clear();
        if found {
            let joint = joined.variables.iter().map(|&number| self.joint[number]);
            self.solution.extend(joint);
            let left_out = self.joint_left_out.iter();
            self.left_out
                .extend(left_out.map(|&id| in_part(id, models, parts)));
        }
        Ok(found.then_some(self.solution.as_slice()))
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

/// The part of a constraint of the joined model, and its number there.
fn in_part(constraint: ConstraintId, models: &[Model], parts: &[Part]) -> (usize, ConstraintId) {
    // Each part has its constraints in the joined model after those before it.
    let mut number = constraint.index();
    for (part, each) in parts.iter().enumerate() {
        let count = models[each.model.0].constraints().count();
        if number < count {
            return (part, ConstraintId(number));
        }
        number -= count;
    }
    unreachable!("the joined model has what the parts have")
}

/// The error of the joined model in the numbers of the parts.
fn in_parts(error: SolveError, models: &[Model], parts: &[Part]) -> SolveError {
    let find = |constraint| in_part(constraint, models, parts);
    match error {
        SolveError::InvalidConstraint { constraint, .. } => {
            let (part, constraint) = find(constraint);
            SolveError::InvalidConstraint { part, constraint }
        }
        SolveError::LimitReached { dist } => SolveError::LimitReached {
            dist: dist.map(|(_, constraint)| find(constraint)),
        },
    }
}

fn solve_model(
    model: &Model,
    request: Request,
    random: &mut impl RandomSource,
    scratch: &mut Scratch,
    (solution, left_out): (&mut Vec<u64>, &mut Vec<ConstraintId>),
) -> Result<bool, SolveError> {
    let disabled = Disabled::new(model, request, &mut scratch.states);
    let original = model;
    let model = disabled.relaxed.as_deref().unwrap_or(model);
    let layout = Layout::new(model, request, &disabled.out);
    let prepared: Vec<Prepared> = (layout.components.iter())
        .map(|component| prepare(model, request, component, scratch))
        .collect();
    if !draw(model, &prepared, request, random, scratch, solution)? {
        return Ok(false);
    }
    left_out.clear();
    let covered = original.constraints().map(|(id, _)| id);
    let covered =
        covered.filter(|&id| disabled.out.get(id.index()) == Some(&true) && original.is_soft(id));
    left_out.extend(covered);
    for prepared in &prepared {
        if let Prepared::Ready(ready) = prepared {
            left_out.extend(&ready.left_out);
        }
    }
    if !disabled.lifted.is_empty() {
        let results = original.results(solution);
        let lifted = disabled.lifted.iter();
        let off = lifted.filter(|&&(_, condition)| results[condition.index()] == Some(1));
        left_out.extend(off.map(|&(id, _)| id));
    }
    left_out.sort_unstable_by_key(|id| id.index());
    left_out.dedup();
    Ok(true)
}

/// Writes a solution of a prepared call into `solution`. `false`: there is no
/// solution.
fn draw(
    model: &Model,
    prepared: &[Prepared],
    request: Request,
    random: &mut impl RandomSource,
    scratch: &mut Scratch,
    solution: &mut Vec<u64>,
) -> Result<bool, SolveError> {
    // Of the errors and the proofs that there is no solution, the first in this order
    // counts, whichever component it is from: an error that settling finds, a
    // constraint that is false, narrowing or planning.
    let failed = prepared.iter().filter_map(|prepared| match prepared {
        Prepared::Failed(failed) => Some(*failed),
        _ => None,
    });
    if let Some(failed) = failed.min_by_key(Unsettled::rank) {
        return Err(failed.error());
    }
    if (prepared.iter()).any(|prepared| matches!(prepared, Prepared::Unsatisfiable)) {
        return Ok(false);
    }

    request.write_known(solution);
    let mut drawing = Drawing {
        model,
        choose: Uniform::new(random),
        // Each component sets its own.
        work: Budget::default(),
        scratch,
        solution,
        guarded: Default::default(),
        limited: None,
    };
    // A proof that there is no solution counts before a component that the work ran
    // out for. Only drawing one with a distribution can still find such a proof.
    let mut out_of_work = false;
    for prepared in prepared {
        let Prepared::Ready(open) = prepared else {
            out_of_work = true;
            continue;
        };
        // Each component has the whole limit, so that a call does not run out of work
        // for having many of them. What narrowing it took is part of it; splitting has
        // a limit of its own.
        if out_of_work && open.dists.is_empty() {
            continue;
        }
        drawing.work = Budget::new(DRAW_LIMIT);
        drawing.work.spend(open.work);
        match drawing.component(open) {
            Drawn::Done => {}
            Drawn::OutOfWork => out_of_work = true,
            Drawn::NoSolution => return Ok(false),
        }
    }
    if out_of_work {
        let dist = drawing.limited.map(|constraint| (0, constraint));
        return Err(SolveError::LimitReached { dist });
    }
    Ok(true)
}

#[cfg(test)]
mod tests;
