// SPDX-License-Identifier: MIT

//! Drawing a solution of one group of variables, all solutions equally likely
//! (18.5.9).
//!
//! - A *try* runs the steps of a [`Plan`]. A step that chooses takes one of the
//!   values it offers, each equally likely and independently of the other steps.
//!   With `U` the product of the numbers of values offered, each combination of
//!   choices comes out with probability `1 / U`.
//! - A variable is offered its narrowed set of values, or the part of that set in
//!   the lists of the `inside` expressions that have to hold. Narrowing loses no
//!   solution, and every solution satisfies those expressions.
//! - Some variables are chosen together by a *direct* step, for a `unique`, a sum or
//!   a chain of comparisons (see [`direct`]). Such a step gives every combination that satisfies its
//!   operator with the same probability, which every solution does.
//! - A variable is *computed* instead of chosen if a node that has to have one value
//!   determines it from other operands (see [`computed`]). It is a function of the
//!   chosen values, and in a solution it has the value that this function gives. So
//!   every solution is among the combinations, once: a solution's chosen values give
//!   back that solution. Were there a second value that gives the node its value, the
//!   solutions with that one could never come out.
//! - A factor of a product with one value can have several values for one value of the
//!   other factor. The step then chooses one of `2^k` numbers, each of which gives a
//!   different value or none, and every value with that product has one. So a
//!   solution still comes from exactly one combination of choices, and `U` gets the
//!   factor `2^k`.
//! - The try then accepts the combination exactly if it is a solution, which depends
//!   on the chosen values and nothing else: a computed value has to be one of the
//!   variable's values, and every check is made. So each solution comes out of a try
//!   with probability `1 / U`, where `U` counts what is chosen, and otherwise the try
//!   misses.
//! - Tries are independent and repeated until one does not miss. With `S` solutions
//!   and `m = 1 - S / U` the probability of a miss, a given solution is the result
//!   with probability `(1 + m + m^2 + ...) / U = 1 / S`.
//!
//! This would no longer hold if whether a try accepts depended on anything but its
//! drawn values; if a try reused the value of a variable from a try that missed; or if
//! drawing stopped early in a way that depends on which solution it would arrive at.
//! Ending a try at its first failed check is allowed, as that combination is no
//! solution. So is giving up after a number of tries, as the number of misses before
//! a solution says nothing about which solution follows.

mod computed;
mod direct;
pub(crate) mod split;

use std::borrow::Cow;
use std::cmp::Reverse;
use std::collections::{BTreeMap, VecDeque};

use smallvec::{SmallVec, smallvec};

use self::computed::{Computation, Needs};
use self::direct::{Chain, Cuts, Sum, Unfit, Unique};
use crate::evaluate::evaluate;
use crate::model::{BinaryOperator, Expr, Model, Node, UnaryOperator};
use crate::narrow::{DisjointSets, Group, Narrowed};
use crate::random::Choose;
use crate::rules::{Domain, factor_of, inverse};
use crate::set::{Range, Set, overlaps};

/// Disjoint nonempty sets, each with the number of members in it and in those before
/// it.
pub(crate) type Parts = SmallVec<[(Set, u128); 1]>;

/// The most entries the tables of the sum steps of one plan may have together, 1 MiB.
const TABLE_ENTRIES: usize = 1 << 16;

/// One step of a try. It writes the values of expressions into the buffer.
#[derive(Clone, Debug)]
enum Step {
    /// Writes a variable: one of the members of `parts`, all equally likely.
    Draw { variable: Expr, parts: Parts },
    /// Writes distinct values for several variables.
    Unique(Unique),
    /// Writes values for several variables that have a wanted sum.
    Sum(Sum),
    /// As [`Step::Sum`], for a sum whose table would be too large.
    Cuts(Cuts),
    /// Writes values for the variables of a chain of `<` and `<=`.
    Chain(Chain),
    /// Writes a variable: a value with which the computation's path gives its value,
    /// the only one unless it chooses a factor. The try misses if the variable cannot
    /// have it.
    Compute {
        variable: Expr,
        parts: Parts,
        computation: Computation,
    },
    /// Writes an operator, applied to the values of its operands. With `check`, the
    /// try misses unless the result is one of its possibilities.
    Evaluate { expr: Expr, check: Option<Domain> },
}

/// What one try of a group does.
///
/// A try works in a buffer with one value for each expression of the model, at its
/// [`Expr::index`], `None` if undefined. All plans of a model can share it, also
/// plans for different narrowings whose tries alternate: a try reads only what it has
/// written itself.
#[derive(Clone, Debug)]
pub(crate) struct Plan {
    variables: Vec<Expr>,
    /// The operands with one possibility, which every try writes first, as they are
    /// the same in every solution but no step writes them.
    constants: Vec<(usize, Option<u64>)>,
    /// In the order they run.
    steps: Vec<Step>,
    cost: u64,
    build_cost: u64,
}

impl Plan {
    /// The plan for `group`, one of `narrowed.groups(model)`. `None`: there is no
    /// solution.
    pub(crate) fn new(model: &Model, narrowed: &Narrowed, group: &Group) -> Option<Plan> {
        // A set holds a limited number of ranges, so membership in a longer list can
        // be left to check. Drawing from the list itself makes that check needless.
        let mut lists: BTreeMap<usize, Cow<[Range]>> = BTreeMap::new();
        let mut listed = Vec::new();
        for &expr in &group.unsettled {
            if let Node::Inside { value, ranges } = model.node(expr)
                && let Node::Variable(_) = model.node(*value)
                && narrowed.decided(expr) == Some(Some(1))
            {
                lists
                    .entry(value.index())
                    .and_modify(|list| *list = Cow::Owned(overlaps(list, ranges).into_vec()))
                    .or_insert(Cow::Borrowed(ranges));
                listed.push(expr.index());
            }
        }
        // What a try writes: the variables and the nodes it evaluates, ascending.
        let mut items: Vec<Expr> = group.variables.clone();
        let evaluated = group.evaluated.iter().copied();
        // `group.unsettled` and so `listed` are ascending.
        items.extend(evaluated.filter(|expr| listed.binary_search(&expr.index()).is_err()));
        items.sort_unstable_by_key(|expr| expr.index());

        let mut choices = Vec::with_capacity(items.len());
        let mut needs = vec![Needs::new(); items.len()];
        let mut constants = Vec::new();
        let mut operands = 0;
        for (at, &expr) in items.iter().enumerate() {
            if let Node::Variable(_) = model.node(expr) {
                let list = lists.get(&expr.index()).map(|list| &**list);
                let parts = parts(&narrowed.domain(expr).values, list);
                if parts.is_empty() {
                    return None;
                }
                choices.push(Some(parts));
                continue;
            }
            choices.push(None);
            let relevant = model
                .node(expr)
                .relevant_operands(|operand| narrowed.decided(operand).flatten());
            for operand in relevant {
                operands += 1;
                match narrowed.decided(operand) {
                    Some(value) => constants.push((operand.index(), value)),
                    None => {
                        let found = items.binary_search_by_key(&operand.index(), |e| e.index());
                        needs[at].push(found.expect("an item"));
                    }
                }
            }
        }

        let item = |expr: Expr| {
            let found = items.binary_search_by_key(&expr.index(), |each| each.index());
            found.ok()
        };
        // Sums claim their variables first, then computations, then chains, and then
        // `unique`, which takes what is left of its operands: an equality gives a value for certain,
        // where distinct values give it only by chance.
        let mut claimed = vec![false; items.len()];
        let mut direct = Vec::new();
        let mut entries = TABLE_ENTRIES;
        for &expr in &group.unsettled {
            let Some((variables, low, high)) = sum_terms(model, narrowed, expr) else {
                continue;
            };
            let at: Vec<usize> = variables.iter().filter_map(|&v| item(v)).collect();
            if at.iter().any(|&at| claimed[at]) {
                continue;
            }
            let terms = at.iter().map(|&at| {
                let parts = choices[at].clone().expect("a variable");
                (items[at], parts)
            });
            let step = match Sum::new(terms.clone(), low, high, entries) {
                Ok(sum) => {
                    entries -= sum.entries();
                    Step::Sum(sum)
                }
                Err(Unfit::NoSolution) => return None,
                Err(Unfit::TooLarge) => match Cuts::new(terms, low, high) {
                    Some(cuts) => Step::Cuts(cuts),
                    None => continue,
                },
            };
            operands += at.len();
            at.iter().for_each(|&at| claimed[at] = true);
            direct.push((at, step));
        }

        let uniques: Vec<Vec<usize>> = group
            .unsettled
            .iter()
            .filter_map(|&expr| match model.node(expr) {
                Node::Unique(operands) if narrowed.decided(expr) == Some(Some(1)) => {
                    let variables = operands
                        .iter()
                        .filter(|&&each| matches!(model.node(each), Node::Variable(_)));
                    Some(variables.filter_map(|&each| item(each)).collect())
                }
                _ => None,
            })
            .collect();
        let mut distinct = vec![false; items.len()];
        uniques.iter().flatten().for_each(|&at| distinct[at] = true);

        let starts: Vec<Expr> = group
            .unsettled
            .iter()
            .copied()
            .filter(|&expr| {
                listed.binary_search(&expr.index()).is_err()
                    && narrowed.decided(expr).flatten().is_some()
            })
            .collect();
        let rank = |at: usize| {
            let count = choices[at].as_ref().map_or(0, count_of);
            (!claimed[at]).then_some((distinct[at], Reverse(count)))
        };
        let mut computations = computed::choose(model, narrowed, &items, &starts, rank, &mut needs);

        // A computed variable stays computed: an equality that determines it holds
        // by chance only if both its sides are drawn.
        let taken: Vec<bool> = (claimed.iter().zip(&computations))
            .map(|(&claimed, computation)| claimed || computation.is_some())
            .collect();
        for (at, flip) in chains(model, narrowed, group, &items, &taken) {
            // A `unique` that reaches beyond the chain draws its variables better
            // together, and the comparisons are then checks.
            let in_chain = |variable: &usize| at.iter().any(|&(each, _)| each == *variable);
            let beyond =
                |unique: &Vec<usize>| unique.iter().any(in_chain) && !unique.iter().all(in_chain);
            if uniques.iter().any(beyond) {
                continue;
            }
            let max = model.width(items[at[0].0]).max_value();
            let members = at.iter().map(|&(at, strict)| {
                let parts = choices[at].clone().expect("a variable");
                (items[at], parts, strict)
            });
            let Some(chain) = Chain::new(members, flip, max) else {
                continue;
            };
            operands += at.len();
            at.iter().for_each(|&(at, _)| claimed[at] = true);
            direct.push((at.iter().map(|&(at, _)| at).collect(), Step::Chain(chain)));
        }

        for mut at in uniques {
            at.retain(|&at| !claimed[at] && computations[at].is_none());
            at.sort_unstable();
            at.dedup();
            if at.len() < 2 {
                continue;
            }
            let members = at.iter().map(|&at| {
                claimed[at] = true;
                (items[at], choices[at].clone().expect("a variable"))
            });
            let unique = Unique::new(members.collect())?;
            operands += at.len() + at.len() * at.len() / 64;
            direct.push((at, Step::Unique(unique)));
        }

        // A step runs as soon as what it needs is there, so that a failed check
        // spares as much as possible; the next variable is drawn only when no other
        // step can run.
        let mut users = vec![Needs::new(); items.len()];
        let mut waiting = Vec::with_capacity(items.len());
        let mut ready = VecDeque::new();
        // What can be chosen at any time, by the first item written.
        let mut choosing: Vec<(Vec<usize>, Option<Step>)> = direct
            .into_iter()
            .map(|(at, step)| (at, Some(step)))
            .collect();
        for (at, needed) in needs.iter().enumerate() {
            waiting.push(needed.len());
            for &operand in needed {
                users[operand].push(at);
            }
            if computations[at].is_none() && choices[at].is_some() {
                if !claimed[at] {
                    choosing.push((vec![at], None));
                }
            } else if needed.is_empty() {
                ready.push_back(at);
            }
        }
        choosing.sort_unstable_by_key(|(at, _)| at.iter().copied().min());
        let mut choosing = choosing.into_iter();
        let mut steps = Vec::with_capacity(items.len());
        loop {
            let mut written = SmallVec::<[usize; 1]>::new();
            if let Some(at) = ready.pop_front() {
                let expr = items[at];
                written.push(at);
                steps.push(match (choices[at].take(), computations[at].take()) {
                    (parts, Some(computation)) => {
                        operands += needs[at].len() + computation.path.len();
                        Step::Compute {
                            variable: expr,
                            parts: parts.expect("a variable"),
                            computation,
                        }
                    }
                    (_, None) => {
                        let unsettled = &group.unsettled;
                        let unsettled =
                            unsettled.binary_search_by_key(&expr.index(), |each| each.index());
                        let check = unsettled.is_ok().then(|| narrowed.domain(expr).clone());
                        Step::Evaluate { expr, check }
                    }
                });
            } else if let Some((at, direct)) = choosing.next() {
                steps.push(direct.unwrap_or_else(|| Step::Draw {
                    variable: items[at[0]],
                    parts: choices[at[0]].take().expect("a variable"),
                }));
                written.extend(at);
            } else {
                break;
            }
            for &user in written.iter().flat_map(|&at| &users[at]) {
                waiting[user] -= 1;
                if waiting[user] == 0 {
                    ready.push_back(user);
                }
            }
        }
        debug_assert!(
            waiting.iter().all(|&left| left == 0),
            "what steps need has no cycle"
        );
        constants.sort_unstable_by_key(|&(at, _)| at);
        constants.dedup();
        let operands = operands + constants.len();
        let sums = steps.iter().filter_map(|step| match step {
            Step::Sum(sum) => Some(sum),
            _ => None,
        });
        let build_cost = sums.clone().map(Sum::build_cost).sum();
        let cuts = steps.iter().filter_map(|step| match step {
            Step::Cuts(cuts) => Some(cuts.try_cost()),
            Step::Chain(chain) => Some(chain.try_cost()),
            _ => None,
        });
        let pick_cost = sums.map(Sum::try_cost).sum::<u64>() + cuts.sum::<u64>();
        Some(Plan {
            variables: group.variables.clone(),
            constants,
            cost: 1 + (steps.len() + operands) as u64 / 16 + pick_cost / 16,
            build_cost,
            steps,
        })
    }

    /// The variables of the group, in the order of [`values`](Self::values).
    pub(crate) fn variables(&self) -> &[Expr] {
        &self.variables
    }

    /// One try. `true`: [`values`](Self::values) is a solution of the group, until
    /// another try uses `buffer`. The `model` is the one the plan was made for.
    pub(crate) fn attempt(
        &self,
        model: &Model,
        buffer: &mut [Option<u64>],
        choose: &mut impl Choose,
    ) -> bool {
        for &(at, value) in &self.constants {
            buffer[at] = value;
        }
        for step in &self.steps {
            match step {
                Step::Draw { variable, parts } => {
                    let index = choose.below(count_of(parts));
                    buffer[variable.index()] = Some(member(parts, index));
                }
                Step::Unique(unique) => {
                    if !unique.attempt(buffer, choose) {
                        return false;
                    }
                }
                Step::Sum(sum) => {
                    if !sum.attempt(buffer, choose) {
                        return false;
                    }
                }
                Step::Cuts(cuts) => {
                    if !cuts.attempt(buffer, choose) {
                        return false;
                    }
                }
                Step::Chain(chain) => {
                    if !chain.attempt(buffer, choose) {
                        return false;
                    }
                }
                Step::Compute {
                    variable,
                    parts,
                    computation,
                } => {
                    let mut value = computation.value;
                    let mut path = computation.path.iter();
                    if let Some(k) = computation.factor {
                        let &(expr, position) = path.next().expect("a product");
                        let other = model.node(expr).operands().nth(1 - position);
                        let Some(other) = buffer[other.expect("two factors").index()] else {
                            return false;
                        };
                        let choice = choose.below(1 << k);
                        let Some(found) = factor_of(value, other, choice, model.width(expr)) else {
                            return false;
                        };
                        value = found;
                    }
                    for &(expr, position) in path {
                        let operand =
                            |operand: Expr| (model.width(operand), buffer[operand.index()]);
                        let node = model.node(expr);
                        let Some(found) = inverse(node, position, value, operand) else {
                            return false;
                        };
                        value = found;
                    }
                    if !holds(parts, value) {
                        return false;
                    }
                    buffer[variable.index()] = Some(value);
                }
                Step::Evaluate { expr, check } => {
                    let operand = |operand: Expr| (model.width(operand), buffer[operand.index()]);
                    // Variables are drawn, so `evaluate` needs none.
                    let result = evaluate(model.node(*expr), model.width(*expr), &[], operand);
                    if check.as_ref().is_some_and(|check| !check.contains(result)) {
                        return false;
                    }
                    buffer[expr.index()] = result;
                }
            }
        }
        true
    }

    /// One value per variable of the group. Meaningful after a try that succeeded.
    pub(crate) fn values(&self, buffer: &[Option<u64>]) -> impl Iterator<Item = u64> {
        self.variables
            .iter()
            .map(|variable| buffer[variable.index()].expect("a variable has a value"))
    }

    /// What a try counts as work: 1, plus 1 for every 16 steps and operands. It is the
    /// same for every try, whatever the outcome.
    pub(crate) fn cost(&self) -> u64 {
        self.cost
    }

    /// The memory the plan keeps, in units of about one step.
    pub(crate) fn size(&self) -> usize {
        let tables = self.steps.iter().map(|step| match step {
            Step::Sum(sum) => sum.entries() / 8,
            Step::Cuts(cuts) => cuts.size(),
            Step::Chain(chain) => chain.size(),
            _ => 0,
        });
        self.steps.len() + self.constants.len() + tables.sum::<usize>()
    }

    /// What building the plan counts as work, on top of what planning does.
    pub(crate) fn build_cost(&self) -> u64 {
        self.build_cost
    }

    /// The number of steps that write several variables.
    #[cfg(test)]
    pub(crate) fn direct(&self) -> usize {
        let direct = |step: &&Step| {
            matches!(
                step,
                Step::Unique(_) | Step::Sum(_) | Step::Cuts(_) | Step::Chain(_)
            )
        };
        self.steps.iter().filter(direct).count()
    }

    /// The number of variables that a try computes.
    #[cfg(test)]
    pub(crate) fn computed(&self) -> usize {
        let computes = |step: &&Step| matches!(step, Step::Compute { .. });
        self.steps.iter().filter(computes).count()
    }

    /// The numbers whose product is `U`: each solution comes out of a try with
    /// probability `1 / U`.
    pub(crate) fn factors(&self) -> impl Iterator<Item = u128> {
        self.steps.iter().flat_map(|step| {
            let mut factors = SmallVec::<[u128; 1]>::new();
            match step {
                Step::Draw { parts, .. } => factors.push(count_of(parts)),
                Step::Unique(unique) => factors.extend(unique.bounds()),
                Step::Sum(sum) => factors.push(sum.count()),
                Step::Cuts(cuts) => factors.extend(cuts.factors()),
                Step::Chain(chain) => factors.extend(chain.factors()),
                Step::Compute { computation, .. } => {
                    factors.extend(computation.factor.map(|k| 1 << k));
                }
                Step::Evaluate { .. } => {}
            }
            factors
        })
    }

    /// The variables whose own set is no factor of `U`, so that halving it need not
    /// lower `U`: the computed ones and those of a chain.
    pub(crate) fn variables_without_factor(&self) -> impl Iterator<Item = Expr> {
        self.steps.iter().flat_map(|step| {
            let (computed, chain) = match step {
                Step::Compute { variable, .. } => (Some(*variable), None),
                Step::Chain(chain) => (None, Some(chain.variables())),
                _ => (None, None),
            };
            computed.into_iter().chain(chain.into_iter().flatten())
        })
    }

    /// The product of [`factors`](Self::factors), or `None` if it does not fit.
    #[cfg(test)]
    pub(crate) fn bound(&self) -> Option<u128> {
        self.factors().try_fold(1u128, u128::checked_mul)
    }
}

/// The chains among the variables of a group that no step has claimed, as paths of
/// disjoint variables: each variable with its position in `items` and whether the link
/// to the next one is strict, and the bits that turn a value into its key, the sign
/// bit for signed comparisons. A link is a comparison of two of the variables that
/// every solution of the group has to satisfy, one way or the other.
fn chains(
    model: &Model,
    narrowed: &Narrowed,
    group: &Group,
    items: &[Expr],
    claimed: &[bool],
) -> Vec<(Vec<(usize, bool)>, u64)> {
    let item = |expr: Expr| {
        let found = items.binary_search_by_key(&expr.index(), |each| each.index());
        found.ok().filter(|&at| !claimed[at])
    };
    // Collected first, as most groups have none and then nothing has to be set up.
    let mut links = SmallVec::<[(usize, usize, bool, u64); 8]>::new();
    for &expr in &group.evaluated {
        let Node::Binary {
            operator: operator @ (BinaryOperator::Less | BinaryOperator::LessSigned),
            left,
            right,
        } = *model.node(expr)
        else {
            continue;
        };
        // A comparison that is decided is so in every solution: `left < right`, or
        // else `right <= left`.
        let Some(Some(value)) = narrowed.decided(expr) else {
            continue;
        };
        let (from, to, strict) = match value {
            1 => (left, right, true),
            _ => (right, left, false),
        };
        let (Some(from), Some(to)) = (item(from), item(to)) else {
            continue;
        };
        if !matches!(model.node(items[from]), Node::Variable(_))
            || !matches!(model.node(items[to]), Node::Variable(_))
        {
            continue;
        }
        let flip = match operator {
            BinaryOperator::LessSigned => 1 << (model.width(left).bits() - 1),
            _ => 0,
        };
        links.push((from, to, strict, flip));
    }
    if links.is_empty() {
        return Vec::new();
    }
    // The next variable of each, whether the link to it is strict, and its flip.
    let mut next: Vec<Option<(usize, bool, u64)>> = vec![None; items.len()];
    // The flip of the link to each variable from the one before.
    let mut before: Vec<Option<u64>> = vec![None; items.len()];
    let mut joined = DisjointSets::new(items.len());
    for (from, to, strict, flip) in links {
        // A path has one order, and no variable twice.
        let same_order = |other: Option<u64>| other.is_none_or(|other| other == flip);
        if next[from].is_some()
            || before[to].is_some()
            || !same_order(before[from])
            || !same_order(next[to].map(|(.., flip)| flip))
            || joined.find(from) == joined.find(to)
        {
            continue;
        }
        joined.join(from, to);
        next[from] = Some((to, strict, flip));
        before[to] = Some(flip);
    }
    let heads = (0..items.len()).filter(|&at| before[at].is_none());
    heads
        .filter_map(|head| {
            let (.., flip) = next[head]?;
            let mut path = Vec::new();
            let mut at = head;
            while let Some((to, strict, _)) = next[at] {
                path.push((at, strict));
                at = to;
            }
            path.push((at, false));
            Some((path, flip))
        })
        .collect()
}

/// The number of members of all `parts`, which are not empty.
pub(crate) fn count_of(parts: &Parts) -> u128 {
    parts.last().expect("a value").1
}

/// The member of `parts` with `index` smaller ones.
pub(crate) fn member(parts: &Parts, index: u64) -> u64 {
    let at = parts.partition_point(|&(_, end)| end <= u128::from(index));
    // The members before this part are fewer than `index`.
    let before = at.checked_sub(1).map_or(0, |last| parts[last].1 as u64);
    parts[at].0.nth(index - before)
}

/// The part that `value` would be in.
fn part_of(parts: &Parts, value: u64) -> usize {
    parts.partition_point(|(set, _)| set.max() < Some(value))
}

fn holds(parts: &Parts, value: u64) -> bool {
    let part = parts.get(part_of(parts, value));
    part.is_some_and(|(set, _)| set.contains(value))
}

/// The number of members of `parts` below `value`, if it is one.
fn index_of(parts: &Parts, value: u64) -> Option<u64> {
    let at = part_of(parts, value);
    let index = parts.get(at)?.0.index_of(value)?;
    let before = at.checked_sub(1).map_or(0, |last| parts[last].1 as u64);
    Some(before + index)
}

/// The variables of a sum node that a [`Sum`] step can draw, and the range that their
/// values have to add up to. That is so if each operand with more than one value is a
/// variable or the zero extension of one, no two the same, and the sum cannot wrap.
fn sum_terms(model: &Model, narrowed: &Narrowed, expr: Expr) -> Option<(Vec<Expr>, u128, u128)> {
    let Node::Sum(operands) = model.node(expr) else {
        return None;
    };
    let domain = narrowed.domain(expr);
    let (low, high) = (domain.values.min()?, domain.values.max()?);
    let mut constant = 0u128;
    let mut most = 0u128;
    let mut variables = Vec::with_capacity(operands.len());
    for &operand in operands {
        if let Some(value) = narrowed.decided(operand) {
            constant += u128::from(value?);
            continue;
        }
        let variable = match model.node(operand) {
            Node::Unary {
                operator: UnaryOperator::ZeroExtend,
                operand,
            } => *operand,
            _ => operand,
        };
        if !matches!(model.node(variable), Node::Variable(_)) {
            return None;
        }
        most += u128::from(narrowed.domain(variable).values.max()?);
        variables.push(variable);
    }
    let mut sorted: Vec<usize> = variables.iter().map(|v| v.index()).collect();
    sorted.sort_unstable();
    sorted.dedup();
    let wraps = constant + most > u128::from(model.width(expr).max_value());
    if variables.len() < 2 || sorted.len() < variables.len() || wraps {
        return None;
    }
    // Totals below 0 are none, which [`Sum`] sees from `low > high`.
    let high = u128::from(high).checked_sub(constant)?;
    let low = u128::from(low).saturating_sub(constant);
    Some((variables, low, high))
}

/// The members of `values`, restricted to the ranges of `list` if there is one.
pub(crate) fn parts(values: &Set, list: Option<&[Range]>) -> Parts {
    let Some(list) = list else {
        return smallvec![(values.clone(), values.count())];
    };
    let mut before = 0;
    list.iter()
        .filter_map(|range| {
            let listed = Set::range(values.width(), range.low, range.high);
            let part = values.intersect(&listed);
            let count = part.count();
            before += count;
            (count > 0).then_some((part, before))
        })
        .collect()
}

#[cfg(test)]
pub(crate) mod tests;
