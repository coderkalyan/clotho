// SPDX-License-Identifier: MIT

//! Narrowing the possible values of each expression to a fixpoint, and splitting what
//! is left into groups of variables that do not depend on each other.
//!
//! Narrowing never loses a solution: at every step, the domain of an expression holds
//! the value it has in each solution. The rules of [`crate::rules`] only remove
//! possibilities that no solution has, so it is sound to stop at any point, in
//! particular at the work limit. The domains are then only wider, and nothing below
//! relies on them being a fixpoint.

use std::collections::VecDeque;
use std::rc::Rc;

use smallvec::SmallVec;

use crate::evaluate::evaluate;
use crate::model::{BinaryOperator, Expr, Model, Node};
use crate::request::Value;
use crate::rules::{Domain, backward, forward};
use crate::set::Set;
use crate::width::Width;

/// The work of one call, in units that do not depend on the machine, and the most it
/// may use. Narrowing and drawing values spend from the same budget.
#[derive(Debug)]
pub(crate) struct Work {
    used: u64,
    limit: u64,
}

impl Default for Work {
    /// A budget without a limit. Each narrowing still has its own.
    fn default() -> Work {
        Work::new(u64::MAX)
    }
}

impl Work {
    pub(crate) fn new(limit: u64) -> Work {
        Work { used: 0, limit }
    }

    /// The units spent so far.
    pub(crate) fn used(&self) -> u64 {
        self.used
    }

    pub(crate) fn spend(&mut self, units: u64) {
        self.used = self.used.saturating_add(units);
    }

    /// Whether the limit is reached.
    pub(crate) fn is_spent(&self) -> bool {
        self.used >= self.limit
    }

    /// The value of [`Work::used`] at which a narrowing of a problem of this `size`
    /// that starts now stops.
    fn stop(&self, size: u64) -> u64 {
        self.limit.min(self.used + 4 * size + 64)
    }

    /// Charges one application of a rule of `node` to these operands: 1, plus 1 for
    /// every 8 ranges of the operands, plus 2 for every value of a shift amount that
    /// is not a single value.
    fn charge(&mut self, node: &Node, operands: &[Domain]) {
        /// The shift rules handle at most this many amounts one by one.
        const MAX_AMOUNTS: u128 = 32;
        let ranges: usize = operands.iter().map(|each| each.values.ranges().len()).sum();
        self.spend(1 + ranges as u64 / 8);
        if let Node::Binary {
            operator:
                BinaryOperator::ShiftLeft
                | BinaryOperator::ShiftRight
                | BinaryOperator::ShiftRightSigned,
            ..
        } = node
            && operands[1].values.as_single().is_none()
        {
            self.spend(2 * operands[1].values.count().min(MAX_AMOUNTS) as u64);
        }
    }
}

/// The expressions that narrowing works on. An expression is referred to by its
/// position in `expressions`.
#[derive(Debug)]
struct Graph {
    /// The kept constraints, the random variables and everything that these depend on,
    /// in ascending order, so operands come before their users. Only
    /// [`Node::relevant_operands`] count, and none of an expression whose value
    /// settling found.
    expressions: Vec<Expr>,
    /// The operands of each expression to which a rule applies; empty for a variable,
    /// and for an expression whose value settling found. The arm that a known
    /// condition does not select is not needed, so the selected one can stand in its
    /// place: the rules of `?:` do not read it.
    operands: Vec<SmallVec<[usize; 3]>>,
    users: Vec<Vec<usize>>,
}

impl Graph {
    fn new(model: &Model, values: &[Value], constraints: &[Expr]) -> Graph {
        let mut needed = vec![false; model.nodes().len()];
        let known = |expr: Expr| match values[expr.index()] {
            Value::Known(value) => Some(value),
            Value::Random | Value::Error => None,
        };
        let random = |expr: &&Expr| values[expr.index()] == Value::Random;
        for expr in constraints
            .iter()
            .chain(model.variables().iter().filter(random))
        {
            needed[expr.index()] = true;
        }
        // Users come after their operands, so one pass downward reaches everything.
        for index in (0..needed.len()).rev() {
            if needed[index] && values[index] == Value::Random {
                for operand in model.nodes()[index].0.relevant_operands(known) {
                    needed[operand.index()] = true;
                }
            }
        }
        let mut graph = Graph {
            expressions: Vec::new(),
            operands: Vec::new(),
            users: Vec::new(),
        };
        let mut positions = vec![0; needed.len()];
        for (index, (node, _)) in model.nodes().iter().enumerate() {
            if !needed[index] {
                continue;
            }
            let position = graph.expressions.len();
            positions[index] = position;
            let mut operands = SmallVec::new();
            if values[index] == Value::Random {
                for mut operand in node.operands() {
                    if !needed[operand.index()] {
                        let selected = node.relevant_operands(known).last();
                        operand = selected.expect("a condition and an arm");
                    }
                    let operand_position = positions[operand.index()];
                    operands.push(operand_position);
                    let users: &mut Vec<usize> = &mut graph.users[operand_position];
                    // An expression can use another one twice.
                    if users.last() != Some(&position) {
                        users.push(position);
                    }
                }
            }
            graph.expressions.push(model.expression(index));
            graph.operands.push(operands);
            graph.users.push(Vec::new());
        }
        graph
    }

    /// `None` if no constraint needs `expr` and it is not a random variable.
    fn position(&self, expr: Expr) -> Option<usize> {
        let expressions = &self.expressions;
        expressions
            .binary_search_by_key(&expr.index(), |each| each.index())
            .ok()
    }
}

/// The expressions whose rule is to be applied, first in first out, each at most once.
struct Queue {
    positions: VecDeque<usize>,
    queued: Vec<bool>,
}

impl Queue {
    fn new(length: usize) -> Queue {
        Queue {
            positions: VecDeque::new(),
            queued: vec![false; length],
        }
    }

    /// Adds `position` unless it is in the queue or has no rule.
    fn push(&mut self, graph: &Graph, position: usize) {
        if !graph.operands[position].is_empty() && !self.queued[position] {
            self.queued[position] = true;
            self.positions.push_back(position);
        }
    }

    fn pop(&mut self) -> Option<usize> {
        let position = self.positions.pop_front()?;
        self.queued[position] = false;
        Some(position)
    }
}

/// One call's problem: the possible values of each expression, narrowed.
///
/// A clone shares the graph and copies the domains.
#[derive(Clone, Debug)]
pub(crate) struct Narrowed {
    graph: Rc<Graph>,
    /// One per expression of the graph.
    domains: Vec<Domain>,
    /// What the work of one narrowing is limited in proportion to: the number of
    /// expressions, or what applying every rule once cost if that is more. A rule
    /// can cost many times more than another, and a limit by number alone would let
    /// one costly expression stop the narrowing of all the others.
    size: u64,
}

/// Random variables whose values depend on each other, and what is left to check.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Group {
    /// Ascending; never empty. Only variables with more than one possible value.
    pub variables: Vec<Expr>,
    /// The operators to evaluate to check a combination of values of the variables,
    /// ascending. Every relevant operand of one of them is a variable of the group,
    /// another of them, or has one possibility.
    pub evaluated: Vec<Expr>,
    /// Those of `evaluated` that are unsettled, ascending: a combination is a solution
    /// of the group if each has a possibility of its domain. Empty if every
    /// combination is one.
    pub unsettled: Vec<Expr>,
}

impl Narrowed {
    /// Narrows the problem in which each expression has the value that settling gave
    /// it in `values`, and every one of `constraints` has to be 1. `None`: there is no
    /// solution.
    pub(crate) fn new(
        model: &Model,
        values: &[Value],
        constraints: &[Expr],
        work: &mut Work,
    ) -> Option<Narrowed> {
        let graph = Rc::new(Graph::new(model, values, constraints));
        let used = work.used;
        let mut narrowed = Narrowed {
            domains: Vec::with_capacity(graph.expressions.len()),
            graph: Rc::clone(&graph),
            size: 0,
        };
        for (position, &expr) in graph.expressions.iter().enumerate() {
            let width = model.width(expr);
            let domain = match values[expr.index()] {
                Value::Known(value) => Domain::defined(Set::single(width, value)),
                Value::Error => unreachable!("no relevant operand of a random one is an error"),
                Value::Random if graph.operands[position].is_empty() => {
                    Domain::defined(Set::full(width))
                }
                Value::Random => {
                    let operands = narrowed.operand_domains(position);
                    work.charge(model.node(expr), &operands);
                    forward(model.node(expr), width, &operands)
                }
            };
            narrowed.domains.push(domain);
        }
        narrowed.size = (work.used - used).max(graph.expressions.len() as u64);
        let stop = work.stop(narrowed.size);
        let mut queue = Queue::new(graph.expressions.len());
        for position in 0..graph.expressions.len() {
            queue.push(&graph, position);
        }
        let holds = Domain::defined(Set::single(Width::BOOLEAN, 1));
        narrowed.require_all(model, constraints, &holds, queue, work, stop)?;
        Some(narrowed)
    }

    /// Requires `expr`, one that [`domain`](Self::domain) accepts, to have a
    /// possibility of `allowed`, and narrows again. `None`: there is no solution, and
    /// the domains are then of no further use.
    pub(crate) fn require(
        &mut self,
        model: &Model,
        expr: Expr,
        allowed: &Domain,
        work: &mut Work,
    ) -> Option<()> {
        let queue = Queue::new(self.graph.expressions.len());
        let stop = work.stop(self.size);
        self.require_all(model, &[expr], allowed, queue, work, stop)
    }

    /// [`require`](Self::require) for several expressions, applying also the rules
    /// already in `queue`, until `work` reaches `stop`.
    fn require_all(
        &mut self,
        model: &Model,
        exprs: &[Expr],
        allowed: &Domain,
        mut queue: Queue,
        work: &mut Work,
        stop: u64,
    ) -> Option<()> {
        for &expr in exprs {
            let position = self.graph.position(expr);
            let position = position.expect("an expression that no constraint needs");
            self.restrict(position, allowed, &mut queue)?;
        }
        self.propagate(model, &mut queue, work, stop)?;
        // [`groups`](Self::groups) relies on this.
        self.evaluate_decided(model, &mut queue)
    }

    /// The possible values of an expression that a constraint needs, or of any random
    /// variable.
    pub(crate) fn domain(&self, expr: Expr) -> &Domain {
        let position = self.graph.position(expr);
        &self.domains[position.expect("an expression that no constraint needs")]
    }

    fn operand_domains(&self, position: usize) -> SmallVec<[Domain; 3]> {
        let operands = self.graph.operands[position].iter();
        operands
            .map(|&operand| self.domains[operand].clone())
            .collect()
    }

    /// Removes from a domain what is not in `allowed`, and queues the expression and
    /// its users if that changed it. `None` if nothing is left, so that there is no
    /// solution.
    ///
    /// An expression whose value settling found has one possibility, so this can only
    /// leave it as it is or empty it.
    fn restrict(&mut self, position: usize, allowed: &Domain, queue: &mut Queue) -> Option<()> {
        let old = &self.domains[position];
        let new = Domain {
            values: old.values.intersect(&allowed.values),
            may_be_undefined: old.may_be_undefined && allowed.may_be_undefined,
        };
        if new == *old {
            return Some(());
        }
        debug_assert!(new.values.is_subset(&old.values));
        debug_assert!(old.may_be_undefined || !new.may_be_undefined);
        if new.is_empty() {
            return None;
        }
        self.domains[position] = new;
        queue.push(&self.graph, position);
        for &user in &self.graph.users[position] {
            queue.push(&self.graph, user);
        }
        Some(())
    }

    /// Applies the rules of the queued expressions until none changes a domain or
    /// `work` reaches `stop`.
    fn propagate(
        &mut self,
        model: &Model,
        queue: &mut Queue,
        work: &mut Work,
        stop: u64,
    ) -> Option<()> {
        while work.used < stop
            && let Some(position) = queue.pop()
        {
            let expr = self.graph.expressions[position];
            let node = model.node(expr);
            let mut operands = self.operand_domains(position);
            work.charge(node, &operands);
            let outcomes = forward(node, model.width(expr), &operands);
            let domain = &self.domains[position];
            let operands_allow_more = !is_within(&outcomes, domain);
            self.restrict(position, &outcomes, queue)?;
            if operands_allow_more && work.used < stop {
                work.charge(node, &operands);
                backward(node, &self.domains[position], &mut operands);
                // Two positions can hold the same expression; restricting it once for
                // each intersects what both allow.
                let graph = Rc::clone(&self.graph);
                for (&operand, allowed) in graph.operands[position].iter().zip(&operands) {
                    self.restrict(operand, allowed, queue)?;
                }
            }
        }
        Some(())
    }

    /// The positions of the operands that the value of the expression at `position`,
    /// one with a rule, depends on, given what has one possibility by now.
    fn relevant(&self, model: &Model, position: usize) -> impl Iterator<Item = usize> {
        let node = model.node(self.graph.expressions[position]);
        let operands = node.relevant_operands(|expr| self.decided(expr).flatten());
        operands.map(|expr| self.graph.position(expr).expect("a relevant operand"))
    }

    /// Restricts every expression whose relevant operands have one possibility each to
    /// the outcome of those, whether or not propagation got to it. So an expression
    /// with more than one possibility has a relevant operand with more than one, and
    /// leads down to a variable. The pass is one evaluation per expression, outside
    /// the work limit.
    fn evaluate_decided(&mut self, model: &Model, queue: &mut Queue) -> Option<()> {
        let graph = Rc::clone(&self.graph);
        for (position, operands) in graph.operands.iter().enumerate() {
            let open = |at| self.decided_at(at).is_none();
            if operands.is_empty() || self.relevant(model, position).any(open) {
                continue;
            }
            let expr = graph.expressions[position];
            let width = model.width(expr);
            let operand = |operand: Expr| {
                let domain = self.domain(operand);
                (model.width(operand), domain.values.as_single())
            };
            let outcome = match evaluate(model.node(expr), width, &[], operand) {
                Some(value) => Domain::defined(Set::single(width, value)),
                None => Domain {
                    values: Set::empty(width),
                    may_be_undefined: true,
                },
            };
            // `restrict` keeps at most the flag of the old domain, so an undefined
            // outcome that the domain excludes leaves nothing.
            self.restrict(position, &outcome, queue)?;
        }
        Some(())
    }

    /// The possibility of an expression, one that [`domain`](Self::domain) accepts, if it
    /// has exactly one: `Some` of its value, or of `None` for undefined. `None`: it has
    /// more than one. An expression with one possibility is a constant for the
    /// expressions above it.
    pub(crate) fn decided(&self, expr: Expr) -> Option<Option<u64>> {
        let position = self.graph.position(expr);
        self.decided_at(position.expect("an expression that no constraint needs"))
    }

    /// [`decided`](Self::decided) for a position of the graph.
    fn decided_at(&self, position: usize) -> Option<Option<u64>> {
        let domain = &self.domains[position];
        match domain.values.as_single() {
            Some(value) => (!domain.may_be_undefined).then_some(Some(value)),
            None => domain.values.is_empty().then_some(None),
        }
    }

    /// Whether some combination of the operands' possibilities is not a possibility of
    /// the expression. A settled expression, for which there is none, needs no check:
    /// whatever possibilities its operands take, its value is in its domain.
    fn is_unsettled(&self, model: &Model, position: usize) -> bool {
        let expr = self.graph.expressions[position];
        let operands = self.operand_domains(position);
        let outcomes = forward(model.node(expr), model.width(expr), &operands);
        !is_within(&outcomes, &self.domains[position])
    }

    /// The groups, in ascending order of their first variable. A random variable with
    /// one possible value is in none.
    ///
    /// A combination of one value per variable from its domain satisfies all kept
    /// constraints if and only if, in every group, the value of every unsettled
    /// expression is a possibility of its domain:
    ///
    /// - In a solution, every expression has a possibility of its domain, since
    ///   narrowing loses no solution.
    /// - Conversely, take the expressions in ascending order. Each then has a
    ///   possibility of its domain: a variable by choice; an expression that settling
    ///   found, or whose relevant operands have one possibility each, by
    ///   construction; a
    ///   settled one because its operands do; an unsettled one by the check. So every
    ///   constraint, and everything [required](Self::require), holds.
    ///
    /// The checks of different groups share no variable. An unsettled expression is
    /// computed from relevant operands that have more than one possibility, which are
    /// joined to its group, and from ones with one, which are that constant in every
    /// combination that passes all checks. Such an operand therefore ends the walk
    /// down: if it restricts its own operands, it is unsettled itself and starts a
    /// walk of its own.
    pub(crate) fn groups(&self, model: &Model) -> Vec<Group> {
        let graph = &*self.graph;
        let length = graph.expressions.len();
        let mut sets = DisjointSets((0..length).collect());
        let mut evaluated = vec![false; length];
        let mut unsettled = vec![false; length];
        let mut reached = vec![false; length];
        // Operands come before their users, so one pass downward walks everything.
        for position in (0..length).rev() {
            if graph.operands[position].is_empty() {
                continue;
            }
            let relevant = self.relevant(model, position);
            let mut open = relevant
                .filter(|&at| self.decided_at(at).is_none())
                .peekable();
            if open.peek().is_none() {
                continue;
            }
            unsettled[position] = self.is_unsettled(model, position);
            if unsettled[position] || reached[position] {
                evaluated[position] = true;
                for operand in open {
                    reached[operand] = true;
                    sets.join(position, operand);
                }
            }
        }
        let mut groups: Vec<Group> = Vec::new();
        // The group of each set, at the position that represents it.
        let mut group_of = vec![None; length];
        for &variable in model.variables() {
            let Some(position) = graph
                .position(variable)
                .filter(|&at| self.decided_at(at).is_none())
            else {
                continue;
            };
            let group = *group_of[sets.find(position)].get_or_insert_with(|| {
                groups.push(Group {
                    variables: Vec::new(),
                    evaluated: Vec::new(),
                    unsettled: Vec::new(),
                });
                groups.len() - 1
            });
            groups[group].variables.push(variable);
        }
        for (position, &expr) in graph.expressions.iter().enumerate() {
            if evaluated[position] {
                let group = group_of[sets.find(position)].expect("leads down to a variable");
                groups[group].evaluated.push(expr);
                if unsettled[position] {
                    groups[group].unsettled.push(expr);
                }
            }
        }
        groups
    }
}

/// Whether every possibility of `inner` is one of `outer`. `false` may be wrong, as for
/// [`Set::is_subset`].
fn is_within(inner: &Domain, outer: &Domain) -> bool {
    inner.values.is_subset(&outer.values) && (outer.may_be_undefined || !inner.may_be_undefined)
}

/// Sets of positions, each position linked towards the one that represents its set.
struct DisjointSets(Vec<usize>);

impl DisjointSets {
    fn find(&mut self, mut position: usize) -> usize {
        while self.0[position] != position {
            // Halving the path keeps later searches short.
            self.0[position] = self.0[self.0[position]];
            position = self.0[position];
        }
        position
    }

    fn join(&mut self, first: usize, second: usize) {
        let (first, second) = (self.find(first), self.find(second));
        self.0[first] = second;
    }
}

#[cfg(test)]
mod tests;
