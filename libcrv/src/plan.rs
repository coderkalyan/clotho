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
//!   solution, and every solution satisfies those expressions, so every solution is
//!   among these combinations.
//! - The try then accepts the combination exactly if it is a solution, which depends
//!   on the chosen values and nothing else. So each solution comes out of a try with
//!   probability `1 / U`, and otherwise the try misses.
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

mod build;
mod cases;
mod computed;
mod direct;
mod graph;
pub(crate) mod split;
mod weight;

use std::rc::Rc;

use smallvec::{SmallVec, smallvec};

use self::build::Builder;
use self::computed::Computation;
use self::direct::{Chain, Cuts, Unique};
use self::weight::Weight;
use crate::evaluate::evaluate;
use crate::model::{Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::random::Choose;
use crate::rules::{Domain, inverse};
use crate::set::{Range, Set};

/// The most sums of a group that are tried as cut, which bounds the work of
/// planning.
const MOST_SUMS: usize = 8;

/// Whether the first fraction, numerator and denominator, is below the second.
fn smaller(a: (Weight, Weight), b: (Weight, Weight)) -> bool {
    a.0.and(b.1) < b.0.and(a.1)
}

/// Disjoint nonempty sets, each with the number of members in it and in those before
/// it.
type Parts = SmallVec<[(Set, u128); 1]>;

/// One step of a try. It writes the values of expressions into the buffer.
#[derive(Clone)]
enum Step {
    /// Writes a variable: one of the members of `parts`, all equally likely.
    Draw { variable: Expr, parts: Parts },
    /// Writes distinct values for several variables.
    Unique(Unique),
    /// Writes values in order for the variables of a chain of comparisons.
    Chain(Box<Chain>),
    /// Values for the variables of a sum.
    Cuts(Cuts),
    /// Values for the variables of a group with a selector.
    Cases(Rc<cases::Cases>),
    /// Writes a variable: the one value with which the computation's path gives its
    /// value, or one of them, drawn, where the path loses bits. The value is that of
    /// the computation, or else the one drawn for the path's first node. The try
    /// misses if the variable cannot have it.
    Compute {
        variable: Expr,
        parts: Parts,
        computation: Box<Computation>,
    },
    /// Writes an operator, applied to the values of its operands. With `check`, the
    /// try misses unless the result is one of its possibilities.
    Evaluate { expr: Expr, check: Option<Domain> },
}

/// What one try of a group does.
///
/// A try works in a buffer with one value for each expression of the model, at its
/// [`Expr::index`], `None` if undefined. All plans of a model can share a buffer,
/// because a try reads only what it has written itself.
#[derive(Clone)]
pub(crate) struct Plan {
    variables: Vec<Expr>,
    /// The operands with one possibility, written at the start of every try. A step
    /// that also evaluates one of them misses unless it gets the same value.
    constants: Vec<(usize, Option<u64>)>,
    /// In the order they run.
    steps: Vec<Step>,
    cost: u64,
    /// The work of making what was made and not kept: the graphs of steps that are
    /// not taken, and plans, those without chains among them.
    dropped: u64,
}

impl Plan {
    /// The plan for `group`, one of `narrowed.groups(model)`. `None`: a variable has
    /// no value left, so there is no solution.
    pub(crate) fn new(model: &Model, narrowed: &Narrowed, group: &Group) -> Option<Plan> {
        let plan = Plan::drawn(model, narrowed, group)?;
        Plan::or_cases(plan, model, narrowed, group)
    }

    /// [`new`](Self::new) without a [`Cases`](cases::Cases) step.
    fn drawn(model: &Model, narrowed: &Narrowed, group: &Group) -> Option<Plan> {
        let plan = Plan::with(model, narrowed, group, true, true)?;
        // Computing a variable with drawn bits lowers `U` where the variable would
        // be drawn from its set, but can raise it where a `unique` or a chain would
        // draw it. So the plan without such computations is made too.
        if !plan.computes_with_draws() {
            return Some(plan);
        }
        let without = Plan::with(model, narrowed, group, true, false)?;
        Some(plan.or_smaller(without, group))
    }

    /// [`new`](Self::new), with or without steps for chains of comparisons, and with
    /// or without computations that draw lost bits.
    fn with(
        model: &Model,
        narrowed: &Narrowed,
        group: &Group,
        chains: bool,
        lossy: bool,
    ) -> Option<Plan> {
        let first = Builder::new(model, narrowed, group)?;
        let sums = first.cut_steps();
        // The plan, and whether the plan without chains can differ in what it computes
        // or what `unique` draws.
        let finish = |mut builder: Builder, taken: &[usize], chains: bool| {
            // Sums claim their variables first, then computations, then chains, and
            // then `unique` and `!=`, which take what is left: an equality gives a
            // value for certain, where distinct values give it only by chance.
            for &number in taken {
                let (at, cuts) = &sums[number];
                builder.cut(at, cuts);
            }
            builder.finish(chains, lossy)
        };
        // A chain takes variables that a `unique` or `!=` would draw, a computed
        // variable cuts it in pieces, and a path can change which variables are computed. So
        // beside those, the plan without chains is made too, and the plan with them
        // is kept only if its `U` is smaller.
        let plan = |builder: Builder, taken: &[usize]| {
            let (plan, contested) = finish(builder, taken, chains)?;
            if !contested {
                return Some(plan);
            }
            let without = Builder::new(model, narrowed, group)?;
            let (without, _) = finish(without, taken, false)?;
            Some(plan.or_smaller(without, group))
        };
        // A sum that takes variables leaves fewer to compute, so it is cut only if
        // the `U` of the whole plan is smaller with it.
        let mut best = plan(first, &[])?;
        let mut taken = Vec::new();
        for number in 0..sums.len().min(MOST_SUMS) {
            taken.push(number);
            let cut = plan(Builder::new(model, narrowed, group)?, &taken)?;
            match smaller(cut.weight(), best.weight()) {
                true => {
                    // What `best` dropped on its way stays part of the work.
                    let dropped = best.dropped;
                    best = cut;
                    best.dropped += dropped;
                }
                false => {
                    best.dropped += cut.dropped;
                    taken.pop();
                }
            }
        }
        Some(best)
    }

    /// Of this plan and `other`, both for `group`, the one with the smaller `U`,
    /// `other` if they are equal. Making the one dropped is part of what the kept one
    /// cost.
    fn or_smaller(self, other: Plan, group: &Group) -> Plan {
        let (mut kept, dropped) = match smaller(self.weight(), other.weight()) {
            true => (self, other),
            false => (other, self),
        };
        kept.dropped += 1 + group.evaluated.len() as u64 + dropped.building_cost();
        kept
    }

    /// Whether a step computes a variable with draws: of the bits that its path
    /// loses, or of the value that the path starts from.
    fn computes_with_draws(&self) -> bool {
        self.steps.iter().any(
            |step| matches!(step, Step::Compute { computation, .. } if computation.has_draws()),
        )
    }

    /// `U` as a numerator and a denominator.
    fn weight(&self) -> (Weight, Weight) {
        let mut over = Weight::ONE;
        let mut under = Weight::ONE;
        for step in &self.steps {
            match step {
                Step::Draw { parts, .. } => over = over.times(count_of(parts)),
                Step::Unique(unique) => {
                    over = unique.bounds().fold(over, Weight::times);
                }
                Step::Cuts(cuts) => {
                    let (ways, orders) = cuts.ways();
                    (over, under) = (over.and(ways), under.and(orders));
                }
                Step::Cases(cases) => over = over.and(cases.total()),
                Step::Chain(chain) => over = over.and(chain.weight()),
                Step::Compute { computation, .. } => over = over.times(computation.draws.into()),
                Step::Evaluate { .. } => {}
            }
        }
        (over, under)
    }

    /// The variables of the group, in the order of [`values`](Self::values).
    #[cfg(test)]
    pub(crate) fn variables(&self) -> &[Expr] {
        &self.variables
    }

    /// One try. `true`: [`values`](Self::values) gives a solution of the group; the
    /// next try that uses `buffer` overwrites it. The `model` is the one the plan was
    /// made for.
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
                Step::Cases(cases) => cases.attempt(buffer, choose),
                Step::Compute {
                    variable,
                    parts,
                    computation,
                } => {
                    let mut value = computation.value.unwrap_or_else(|| {
                        let from = computation.path[0].0;
                        buffer[from.index()].expect("a drawn node has a value")
                    });
                    for &(expr, position, ref lost) in &computation.path {
                        let operand =
                            |operand: Expr| (model.width(operand), buffer[operand.index()]);
                        let node = model.node(expr);
                        let top = lost.as_ref().map_or(0, |lost| match lost.as_single() {
                            Some(only) => only,
                            None => lost.nth(choose.below(lost.count())),
                        });
                        let Some(found) = inverse(node, position, value, operand, top) else {
                            return false;
                        };
                        // With draws, each step has to give its value back. A later
                        // one can drop the bits in which two draws differ, as into
                        // an extension, and both would then succeed. And a drawn
                        // value may be one that no variable gives, which nothing
                        // else checks: its node is not evaluated.
                        if computation.has_draws() {
                            let followed = node.operands().nth(position).expect("an operand");
                            let with = |other: Expr| match other == followed {
                                true => (model.width(other), Some(found)),
                                false => operand(other),
                            };
                            if evaluate(node, model.width(expr), &[], with) != Some(value) {
                                return false;
                            }
                        }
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

    /// Writes into `solution`, one value per variable of the model, those of a try
    /// that succeeded. The `model` is the one the plan was made for.
    pub(crate) fn write(&self, model: &Model, buffer: &[Option<u64>], solution: &mut [u64]) {
        for (&variable, value) in self.variables.iter().zip(self.values(buffer)) {
            solution[number(model, variable)] = value;
        }
    }

    /// What a try counts as work: 1, plus 1 for every 16 steps and values read or
    /// written. It is the same for every try, whatever the outcome.
    pub(crate) fn cost(&self) -> u64 {
        self.cost
    }

    /// The number of steps that write several variables.
    #[cfg(test)]
    pub(crate) fn direct(&self) -> usize {
        let direct =
            |step: &&Step| matches!(step, Step::Unique(_) | Step::Cuts(_) | Step::Chain(_));
        self.steps.iter().filter(direct).count()
    }

    /// The number of expressions that a try computes only to check them.
    #[cfg(test)]
    pub(crate) fn checks(&self) -> usize {
        let check = |step: &&Step| matches!(step, Step::Evaluate { check: Some(_), .. });
        self.steps.iter().filter(check).count()
    }

    /// The number of chains of comparisons that the plan draws.
    #[cfg(test)]
    pub(crate) fn chains(&self) -> usize {
        let chain = |step: &&Step| matches!(step, Step::Chain(_));
        self.steps.iter().filter(chain).count()
    }

    /// Whether a step draws from a selector.
    #[cfg(test)]
    pub(crate) fn cased(&self) -> bool {
        self.steps.iter().any(|step| matches!(step, Step::Cases(_)))
    }

    /// The number of variables that a try computes.
    #[cfg(test)]
    pub(crate) fn computed(&self) -> usize {
        let computes = |step: &&Step| matches!(step, Step::Compute { .. });
        self.steps.iter().filter(computes).count()
    }

    /// The computed variables, whose own set is no factor of `U`, so that halving it
    /// need not lower `U`.
    fn variables_without_factor(&self) -> impl Iterator<Item = Expr> {
        self.steps.iter().filter_map(|step| match step {
            Step::Compute { variable, .. } => Some(*variable),
            _ => None,
        })
    }

    /// What making the plan takes beyond a pass over its group, in units of work:
    /// a [`Unique`] step compares each of its variables with those before it, and a
    /// second plan may have been made and dropped.
    fn building_cost(&self) -> u64 {
        let unique = self.steps.iter().map(|step| match step {
            Step::Unique(unique) => unique.building_cost(),
            Step::Cases(cases) => cases.building_cost(),
            _ => 0,
        });
        self.dropped + unique.sum::<u64>()
    }

    /// `U`, the product of the numbers of values that the steps choose from, or `None`
    /// if it does not fit: each solution comes out of a try with probability `1 / U`.
    #[cfg(test)]
    pub(crate) fn bound(&self) -> Option<u128> {
        self.steps
            .iter()
            .try_fold(1u128, |product, step| match step {
                Step::Draw { parts, .. } => product.checked_mul(count_of(parts)),
                Step::Unique(unique) => unique.bounds().try_fold(product, u128::checked_mul),
                Step::Cuts(cuts) => product.checked_mul(cuts.count()?),
                Step::Cases(cases) => product.checked_mul(cases.count()?),
                Step::Chain(chain) => product.checked_mul(chain.count()?),
                Step::Compute { computation, .. } => product.checked_mul(computation.draws.into()),
                Step::Evaluate { .. } => Some(product),
            })
    }
}

/// The number of a variable of the model.
fn number(model: &Model, variable: Expr) -> usize {
    let Node::Variable(number) = *model.node(variable) else {
        unreachable!("a group holds variables");
    };
    number
}

/// The number of members of all `parts`, which are not empty.
fn count_of(parts: &Parts) -> u128 {
    parts.last().expect("a value").1
}

/// The member of `parts` with `index` smaller ones.
fn member(parts: &Parts, index: u64) -> u64 {
    let at = parts.partition_point(|&(_, end)| end <= u128::from(index));
    // The members before this part are fewer than `index`.
    let before = at.checked_sub(1).map_or(0, |last| parts[last].1 as u64);
    parts[at].0.nth(index - before)
}

/// The part that `value` would be in.
fn part_of(parts: &Parts, value: u64) -> usize {
    parts.partition_point(|(set, _)| set.max() < Some(value))
}

/// Whether `value` is a member of `parts`.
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

/// The members of `values`, restricted to the ranges of `list` if there is one.
fn parts(values: &Set, list: Option<&[Range]>) -> Parts {
    let all = smallvec![(values.clone(), values.count())];
    match list {
        Some(list) => within(&all, list),
        None => all,
    }
}

/// The members of `parts` that are in one of `ranges`, which are sorted and
/// disjoint, exactly: a part for each range and part of `parts` that have members
/// in common.
fn within(parts: &Parts, ranges: &[Range]) -> Parts {
    let (Some(first), Some(last)) = (ranges.first(), ranges.last()) else {
        return Parts::new();
    };
    let from = parts.partition_point(|(set, _)| set.max() < Some(first.low));
    let reached = parts[from..].iter();
    let mut before = 0;
    reached
        .take_while(|(set, _)| set.min() <= Some(last.high))
        .flat_map(|(set, _)| {
            let from = ranges.partition_point(|range| Some(range.high) < set.min());
            ranges[from..]
                .iter()
                .take_while(|range| Some(range.low) <= set.max())
                .map(|range| set.intersect_ranges(std::slice::from_ref(range)))
        })
        .filter_map(|part| {
            let count = part.count();
            before += count;
            (count > 0).then_some((part, before))
        })
        .collect()
}

#[cfg(test)]
pub(crate) mod tests;
