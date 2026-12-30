// SPDX-License-Identifier: MIT

//! Narrowing the possible values of each expression to a fixpoint, and splitting what
//! is left into groups of variables that do not depend on each other.
//!
//! Narrowing never loses a solution: at every step, the domain of an expression holds
//! the value it has in each solution. The rules of [`crate::rules`] only remove
//! possibilities that no solution has, so it is sound to stop at any point, in
//! particular at the work limit. The domains are then only wider, and nothing below
//! relies on them being a fixpoint.

use std::collections::{HashSet, VecDeque};
use std::ops::Range;
use std::rc::Rc;

use smallvec::SmallVec;

use crate::budget::Budget;
use crate::evaluate::evaluate;
use crate::model::{Expr, Model, Node};
use crate::plan::number;
use crate::request::Value;
use crate::rules::{Domain, Possibility, backward, cost, forward};
use crate::set::Set;
use crate::width::Width;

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
    /// The graph of the part of `model` in `within`: expressions in ascending order
    /// that include the `constraints` and every operand of one of them.
    fn new(
        model: &Model,
        values: &[Value],
        constraints: &[Expr],
        others: &[Expr],
        within: &[Expr],
    ) -> Graph {
        // Indexed by position in `within`, so that the work does not grow with the rest
        // of the model, which may have many components.
        let at = |expr: Expr| {
            let found = within.binary_search_by_key(&expr.index(), |each| each.index());
            found.expect("an expression within")
        };
        let mut needed = vec![false; within.len()];
        let known = |expr: Expr| match values[expr.index()] {
            Value::Known(value) => Some(value),
            Value::Random | Value::Error(_) => None,
        };
        let random = |expr: &&Expr| {
            matches!(model.node(**expr), Node::Variable(_)) && values[expr.index()] == Value::Random
        };
        let roots = constraints.iter().chain(others);
        for expr in roots.chain(within.iter().filter(random)) {
            needed[at(*expr)] = true;
        }
        // Users come after their operands, so one pass downward reaches everything.
        for (number, &expr) in within.iter().enumerate().rev() {
            let index = expr.index();
            if needed[number] && values[index] == Value::Random {
                for operand in model.nodes()[index].0.relevant_operands(known) {
                    needed[at(operand)] = true;
                }
            }
        }
        let mut graph = Graph {
            expressions: Vec::new(),
            operands: Vec::new(),
            users: Vec::new(),
        };
        // The position in the graph of each expression of `within` that is needed.
        let mut positions = vec![0; within.len()];
        for (number, &expr) in within.iter().enumerate() {
            let (index, node) = (expr.index(), model.node(expr));
            if !needed[number] {
                continue;
            }
            let position = graph.expressions.len();
            positions[number] = position;
            let mut operands = SmallVec::new();
            if values[index] == Value::Random {
                for mut operand in node.operands() {
                    if !needed[at(operand)] {
                        let selected = node.relevant_operands(known).last();
                        operand = selected.expect("a condition and an arm");
                    }
                    let operand_position = positions[at(operand)];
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
    /// The expressions whose domain or an operand's domain has changed.
    changed: Vec<bool>,
    /// The first position that may be changed.
    first_changed: usize,
    /// The expressions whose domain has come down to one possibility.
    decided: SmallVec<[usize; 8]>,
}

impl Queue {
    fn new(length: usize) -> Queue {
        Queue {
            positions: VecDeque::new(),
            queued: vec![false; length],
            changed: vec![false; length],
            first_changed: length,
            decided: SmallVec::new(),
        }
    }

    fn mark(&mut self, position: usize) {
        self.changed[position] = true;
        self.first_changed = self.first_changed.min(position);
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
    /// Whether each expression is unsettled, where that is known.
    ///
    /// Settled means that whatever possibilities the operands take, the value is a
    /// possibility of the expression. An expression found to be so is not asked
    /// again, so that where narrowing further restricts variables, the groups of the
    /// result are parts of those before. For that, [`require`](Self::require) first
    /// gets an answer for every expression with operands. It is kept too so that
    /// [`groups`](Self::groups) does not apply the rule again.
    ///
    /// The kept answer stays right because narrowing operands only takes
    /// combinations away, and restricting the expression to what its rule or
    /// evaluation gives for them keeps every value it can take; only a restriction
    /// from outside or from a user can end it. Asking the rule again could say
    /// otherwise, as rules are not monotone once a set has more ranges than it keeps:
    /// with narrower operands they can give a set that is not within the narrower
    /// domain.
    unsettled: Vec<Option<bool>>,
    /// What the work of one narrowing is limited in proportion to: the number of
    /// expressions, or what applying every rule once cost if that is more. A rule
    /// can cost many times more than another, and a limit by number alone would let
    /// one costly expression stop the narrowing of all the others.
    size: u64,
}

/// The positions at which a [`Narrowed`] has changed, each with what was there.
pub(crate) type Changes = Vec<(usize, Domain, Option<bool>)>;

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
    ///
    /// The `others` have domains too, without being required.
    ///
    /// Only the expressions of `within` are looked at: they are in ascending order and
    /// include the `constraints`, the `others` and every operand of one of them. `values` has an
    /// element for every expression of the model, of which those of `within` count.
    pub(crate) fn within(
        model: &Model,
        values: &[Value],
        constraints: &[Expr],
        others: &[Expr],
        within: &[Expr],
        work: &mut Budget,
    ) -> Option<Narrowed> {
        let graph = Rc::new(Graph::new(model, values, constraints, others, within));
        let used = work.used();
        let mut narrowed = Narrowed {
            domains: Vec::with_capacity(graph.expressions.len()),
            unsettled: vec![None; graph.expressions.len()],
            graph: Rc::clone(&graph),
            size: 0,
        };
        for (position, &expr) in graph.expressions.iter().enumerate() {
            let width = model.width(expr);
            let domain = match values[expr.index()] {
                Value::Known(value) => Domain::only(width, Some(value)),
                Value::Error(_) => unreachable!("no relevant operand of a random one is an error"),
                Value::Random if graph.operands[position].is_empty() => {
                    Domain::defined(Set::full(width))
                }
                Value::Random => {
                    let operands = narrowed.operand_domains(position);
                    work.spend(cost(model.node(expr), &operands));
                    forward(model.node(expr), width, &operands)
                }
            };
            narrowed.domains.push(domain);
        }
        narrowed.size = (work.used() - used).max(graph.expressions.len() as u64);
        let stop = work.stop(narrowed.size);
        let holds = Domain::only(Width::BOOLEAN, Some(1));
        let every_rule = 0..graph.expressions.len();
        let required = constraints.iter().map(|&expr| (expr, &holds));
        narrowed.require_all(model, required, every_rule, work, stop)?;
        Some(narrowed)
    }

    /// [`within`](Self::within) the whole model.
    #[cfg(test)]
    pub(crate) fn new(
        model: &Model,
        values: &[Value],
        constraints: &[Expr],
        work: &mut Budget,
    ) -> Option<Narrowed> {
        let all: Vec<Expr> = (0..model.nodes().len())
            .map(|index| model.expression(index))
            .collect();
        Narrowed::within(model, values, constraints, &[], &all, work)
    }

    /// Requires `expr`, one that [`domain`](Self::domain) accepts, to have a
    /// possibility of `allowed`, and narrows again. `None`: there is no solution, and
    /// the domains are then of no further use.
    pub(crate) fn require(
        &mut self,
        model: &Model,
        expr: Expr,
        allowed: &Domain,
        work: &mut Budget,
    ) -> Option<()> {
        self.require_each(model, [(expr, allowed)], work)
    }

    /// [`require`](Self::require) for several expressions, each with its own domain,
    /// narrowing once for all of them.
    pub(crate) fn require_each<'a>(
        &mut self,
        model: &Model,
        required: impl IntoIterator<Item = (Expr, &'a Domain)>,
        work: &mut Budget,
    ) -> Option<()> {
        // What the narrowing before left without an answer gets one from the domains
        // as they are, so that it is kept if the answer is that it is settled.
        for position in 0..self.graph.expressions.len() {
            if self.unsettled[position].is_none() && !self.graph.operands[position].is_empty() {
                self.unsettled[position] = Some(self.is_unsettled(model, position));
            }
        }
        let stop = work.stop(self.size);
        self.require_all(model, required, 0..0, work, stop)
    }

    /// [`require_each`](Self::require_each), which also applies the rules at the
    /// positions of `further` and stops at `stop` units of `work`. The
    /// rules that the requirements lead to come first: they narrow the most.
    ///
    /// `None` also if the comparisons that are then decided contradict each other,
    /// which the rules alone can take far too long to find.
    fn require_all<'a>(
        &mut self,
        model: &Model,
        required: impl IntoIterator<Item = (Expr, &'a Domain)>,
        further: Range<usize>,
        work: &mut Budget,
        stop: u64,
    ) -> Option<()> {
        let mut queue = Queue::new(self.graph.expressions.len());
        for (expr, allowed) in required {
            let position = self.graph.position(expr);
            let position = position.expect("an expression that no constraint needs");
            self.restrict(position, allowed, false, &mut queue)?;
        }
        for position in further.clone() {
            queue.push(&self.graph, position);
        }
        self.propagate(model, &mut queue, work, stop)?;
        // [`groups`](Self::groups) relies on this. It holds from the first narrowing on,
        // so that later ones only have to look at what has changed.
        let first = !further.is_empty();
        self.evaluate_decided(model, &mut queue, first)?;
        // Each narrowing before this one searched what it had decided, and a decision
        // stays, so a later one can only find something in what it decides itself.
        let search = first
            || queue.decided.iter().any(|&position| {
                let expr = self.graph.expressions[position];
                order::relation(model.node(expr)).is_some()
            });
        if search && order::contradicts(model, self) {
            return None;
        }
        debug_assert!(search || !order::contradicts(model, self));
        Some(())
    }

    /// The `variables`, ascending, with their domains and the checks that read no
    /// other variable: what a draw of them can check before the others have values.
    /// Takes time in proportion to the whole.
    pub(crate) fn checks_of(&self, model: &Model, variables: &[Expr]) -> Narrowed {
        let among = |expr: Expr| {
            let found = variables.binary_search_by_key(&expr.index(), |v| v.index());
            found.is_ok()
        };
        // The expressions that read another variable.
        let mut beyond = HashSet::new();
        let mut evaluated = Vec::new();
        for group in self.groups(model) {
            if !group.variables.iter().any(|&v| among(v)) {
                continue;
            }
            // Operands come before their users.
            for &expr in &group.evaluated {
                let position = self.graph.position(expr).expect("of the group");
                let other = self.relevant(model, position).any(|at| {
                    let operand = self.graph.expressions[at];
                    let variable = matches!(model.node(operand), Node::Variable(_));
                    let free = self.domains[at].as_only().is_none();
                    free && (beyond.contains(&at) || variable && !among(operand))
                });
                if other {
                    beyond.insert(position);
                } else {
                    evaluated.push(expr);
                }
            }
        }
        evaluated.sort_unstable_by_key(|expr| expr.index());
        self.with(model, variables, &evaluated)
    }

    /// What `group`, one of [`groups`](Self::groups), is made of: its variables, the
    /// expressions that it evaluates and their operands, with their domains.
    /// Requiring something of a variable there narrows these as it would here, in
    /// time in proportion to the group.
    pub(crate) fn part(&self, model: &Model, group: &Group) -> Narrowed {
        self.with(model, &group.variables, &group.evaluated)
    }

    /// The `variables` and the expressions `evaluated`, with the operands of the
    /// latter and their rules.
    fn with(&self, model: &Model, variables: &[Expr], evaluated: &[Expr]) -> Narrowed {
        let position = |expr: Expr| self.graph.position(expr).expect("an expression needed");
        let evaluated: Vec<usize> = evaluated.iter().map(|&e| position(e)).collect();
        let operands = evaluated.iter().flat_map(|&at| &self.graph.operands[at]);
        let variables = variables.iter().map(|&v| position(v));
        let mut kept: Vec<usize> = variables.chain(operands.copied()).collect();
        kept.extend(&evaluated);
        kept.sort_unstable();
        kept.dedup();
        // An operand that is not evaluated has no rule.
        self.restricted_to(model, &kept, &evaluated)
    }

    /// `roots`, which [`domain`](Self::domain) accepts, and what they are computed
    /// from, with their domains, in time in proportion to these. Nothing is kept of
    /// what an expression with one possibility and settled is computed from. What is
    /// required of the result narrows what is kept, so it is at most as narrow as
    /// requiring it here.
    pub(crate) fn cut(&self, model: &Model, roots: impl IntoIterator<Item = Expr>) -> Narrowed {
        let position = |expr: Expr| self.graph.position(expr).expect("an expression needed");
        let mut pending: Vec<usize> = roots.into_iter().map(position).collect();
        let mut kept = HashSet::new();
        let mut ruled = Vec::new();
        while let Some(at) = pending.pop() {
            let settled = self.unsettled[at] == Some(false) && self.domains[at].as_only().is_some();
            if kept.insert(at) && !settled {
                ruled.push(at);
                pending.extend(&self.graph.operands[at]);
            }
        }
        let mut kept: Vec<usize> = kept.into_iter().collect();
        kept.sort_unstable();
        ruled.sort_unstable();
        self.restricted_to(model, &kept, &ruled)
    }

    /// The expressions at the positions `kept`, ascending, with the rules of those at
    /// `ruled`, whose operands are all among them.
    fn restricted_to(&self, model: &Model, kept: &[usize], ruled: &[usize]) -> Narrowed {
        let mut graph = Graph {
            expressions: kept.iter().map(|&at| self.graph.expressions[at]).collect(),
            operands: vec![SmallVec::new(); kept.len()],
            users: vec![Vec::new(); kept.len()],
        };
        for &old in ruled {
            let new = |at: &usize| kept.binary_search(at).expect("kept");
            let at = new(&old);
            for operand in self.graph.operands[old].iter().map(new) {
                graph.operands[at].push(operand);
                if graph.users[operand].last() != Some(&at) {
                    graph.users[operand].push(at);
                }
            }
        }
        let mut part = Narrowed {
            domains: kept.iter().map(|&at| self.domains[at].clone()).collect(),
            unsettled: kept.iter().map(|&at| self.unsettled[at]).collect(),
            graph: Rc::new(graph),
            size: 0,
        };
        let rules = (0..kept.len()).filter(|&at| !part.graph.operands[at].is_empty());
        let costs = rules.map(|at| {
            let node = model.node(part.graph.expressions[at]);
            cost(node, &part.operand_domains(at))
        });
        part.size = costs.sum::<u64>().max(kept.len() as u64);
        part
    }

    /// Where this narrowing differs from `before`, a clone of it from which more has
    /// been required since, as it was there.
    pub(crate) fn changes_since(&self, before: &Narrowed) -> Changes {
        let each = before.domains.iter().zip(&before.unsettled).enumerate();
        each.filter(|&(at, (domain, &unsettled))| {
            self.unsettled[at] != unsettled || self.domains[at] != *domain
        })
        .map(|(at, (domain, &unsettled))| (at, domain.clone(), unsettled))
        .collect()
    }

    /// Takes back the `changes`, so that this narrowing is as the one that
    /// [`changes_since`](Self::changes_since) was given.
    pub(crate) fn revert(&mut self, changes: Changes) {
        for (at, domain, unsettled) in changes {
            self.domains[at] = domain;
            self.unsettled[at] = unsettled;
        }
    }

    /// What is left to draw of `variables`, random ones in ascending order that no
    /// group has together with others: the number and value of each that has one
    /// possibility, and the groups of the rest.
    pub(crate) fn remaining(
        &self,
        model: &Model,
        variables: &[Expr],
    ) -> (Vec<(usize, u64)>, Vec<Group>) {
        let mut groups = self.groups(model);
        // A group with one of the variables is made of them: narrowing only takes
        // groups apart.
        groups.retain(|group| {
            let first = group.variables[0].index();
            variables
                .binary_search_by_key(&first, |v| v.index())
                .is_ok()
        });
        let fixed: Vec<(usize, u64)> = variables
            .iter()
            .filter_map(|&v| Some((number(model, v), self.decided(v)??)))
            .collect();
        // A variable that was lost would not be drawn.
        let drawn: usize = groups.iter().map(|group| group.variables.len()).sum();
        assert_eq!(fixed.len() + drawn, variables.len(), "variables were lost");
        (fixed, groups)
    }

    /// The number of expressions.
    pub(crate) fn len(&self) -> usize {
        self.domains.len()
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
    /// `sound`: `allowed` has every value that the expression can take for its
    /// operands' possibilities, so that a settled one stays settled.
    ///
    /// An expression whose value settling found has one possibility, so this can only
    /// leave it as it is or empty it.
    fn restrict(
        &mut self,
        position: usize,
        allowed: &Domain,
        sound: bool,
        queue: &mut Queue,
    ) -> Option<()> {
        let old = &self.domains[position];
        let new = old.intersect(allowed);
        if new == *old {
            return Some(());
        }
        debug_assert!(new.is_subset(old));
        if new.is_empty() {
            return None;
        }
        if new.as_only().is_some() {
            queue.decided.push(position);
        }
        self.domains[position] = new;
        if !sound {
            self.unsettled[position] = None;
        }
        queue.push(&self.graph, position);
        queue.mark(position);
        for &user in &self.graph.users[position] {
            // A settled user stays so.
            if self.unsettled[user] == Some(true) {
                self.unsettled[user] = None;
            }
            queue.push(&self.graph, user);
            queue.mark(user);
        }
        Some(())
    }

    /// Applies the rules of the queued expressions until none changes a domain or
    /// `work` reaches `stop`.
    fn propagate(
        &mut self,
        model: &Model,
        queue: &mut Queue,
        work: &mut Budget,
        stop: u64,
    ) -> Option<()> {
        while work.used() < stop
            && let Some(position) = queue.pop()
        {
            let expr = self.graph.expressions[position];
            let node = model.node(expr);
            let mut operands = self.operand_domains(position);
            work.spend(cost(node, &operands));
            let outcomes = forward(node, model.width(expr), &operands);
            let domain = &self.domains[position];
            let operands_allow_more =
                self.unsettled[position] != Some(false) && !outcomes.is_subset(domain);
            self.restrict(position, &outcomes, true, queue)?;
            // Whether it is unsettled with these operands.
            self.unsettled[position] = Some(operands_allow_more);
            if operands_allow_more && work.used() < stop {
                work.spend(cost(node, &operands));
                backward(node, &self.domains[position], &mut operands);
                // Two positions can hold the same expression; restricting it once for
                // each intersects what both allow.
                let graph = Rc::clone(&self.graph);
                for (&operand, allowed) in graph.operands[position].iter().zip(&operands) {
                    self.restrict(operand, allowed, false, queue)?;
                }
            }
        }
        Some(())
    }

    /// The positions of the operands that the value of the expression at `position`,
    /// one with a rule, depends on, given what has one possibility by now.
    fn relevant(&self, model: &Model, position: usize) -> impl Iterator<Item = usize> {
        let node = model.node(self.graph.expressions[position]);
        let operands = &self.graph.operands[position];
        // Only the condition of a choice is asked for, which is among its operands.
        let known = move |expr: Expr| {
            let mut all = node.operands().zip(operands);
            let (_, &at) = all.find(|&(operand, _)| operand == expr)?;
            self.domains[at].as_only().flatten()
        };
        let ignored = node.ignored_operand(known);
        let all = node.operands().zip(operands);
        all.filter_map(move |(operand, &at)| (Some(operand) != ignored).then_some(at))
    }

    /// Restricts every expression whose relevant operands have one possibility each to
    /// the outcome of those, whether or not propagation got to it. So an expression
    /// with more than one possibility has a relevant operand with more than one, and
    /// leads down to a variable. The pass is one evaluation per expression, outside
    /// the work limit.
    ///
    /// With `all`, it looks at every expression. Otherwise at those that the queue has
    /// as changed, which is enough where the others were so restricted before: nothing
    /// that their outcome is found from has changed.
    fn evaluate_decided(&mut self, model: &Model, queue: &mut Queue, all: bool) -> Option<()> {
        let graph = Rc::clone(&self.graph);
        let start = if all { 0 } else { queue.first_changed };
        // What a restriction marks comes after the expression restricted.
        for position in start..graph.expressions.len() {
            let operands = &graph.operands[position];
            if !(all || queue.changed[position]) || operands.is_empty() {
                continue;
            }
            let open = |at: usize| self.domains[at].as_only().is_none();
            if self.relevant(model, position).any(open) {
                continue;
            }
            let expr = graph.expressions[position];
            let width = model.width(expr);
            let operand = |operand: Expr| {
                let domain = self.domain(operand);
                (model.width(operand), domain.values.as_single())
            };
            let outcome = Domain::only(width, evaluate(model.node(expr), width, &[], operand));
            // `restrict` keeps at most the flag of the old domain, so an undefined
            // outcome that the domain excludes leaves nothing.
            self.restrict(position, &outcome, true, queue)?;
        }
        Some(())
    }

    /// The possibility of an expression, one that [`domain`](Self::domain) accepts, if
    /// it has exactly one. Such an expression is a constant for those above it.
    pub(crate) fn decided(&self, expr: Expr) -> Option<Possibility> {
        self.domain(expr).as_only()
    }

    /// Whether some combination of the operands' possibilities is not a possibility of
    /// the expression. A settled expression, for which there is none, needs no check:
    /// whatever possibilities its operands take, its value is in its domain.
    fn is_unsettled(&self, model: &Model, position: usize) -> bool {
        if let Some(known) = self.unsettled[position] {
            return known;
        }
        let expr = self.graph.expressions[position];
        let operands = self.operand_domains(position);
        let outcomes = forward(model.node(expr), model.width(expr), &operands);
        !outcomes.is_subset(&self.domains[position])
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
    ///   construction; a settled one because its operands do; an unsettled one by the check. So every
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
        let mut sets = DisjointSets::new(length);
        let mut evaluated = vec![false; length];
        let mut unsettled = vec![false; length];
        let mut reached = vec![false; length];
        // Operands come before their users, so one pass downward walks everything.
        for position in (0..length).rev() {
            // Most have no operand left to choose, which is quicker to see than which
            // of the operands count.
            let any_open = graph.operands[position]
                .iter()
                .any(|&at| self.domains[at].as_only().is_none());
            if !any_open {
                continue;
            }
            let relevant = self.relevant(model, position);
            let mut open = relevant
                .filter(|&at| self.domains[at].as_only().is_none())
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
        for (position, &variable) in graph.expressions.iter().enumerate() {
            if !matches!(model.node(variable), Node::Variable(_))
                || self.domains[position].as_only().is_some()
            {
                continue;
            }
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

/// Sets of positions, each position linked towards the one that represents its set.
pub(crate) struct DisjointSets(Vec<usize>);

impl DisjointSets {
    /// Every position in a set of its own.
    pub(crate) fn new(length: usize) -> DisjointSets {
        DisjointSets((0..length).collect())
    }

    pub(crate) fn find(&mut self, mut position: usize) -> usize {
        while self.0[position] != position {
            // Halving the path keeps later searches short.
            self.0[position] = self.0[self.0[position]];
            position = self.0[position];
        }
        position
    }

    pub(crate) fn join(&mut self, first: usize, second: usize) {
        let (first, second) = (self.find(first), self.find(second));
        self.0[first] = second;
    }
}

mod order;

#[cfg(test)]
mod tests;
