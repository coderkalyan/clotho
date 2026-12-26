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
//! - A variable is also computed from a *window* (see [`window`]): it is chosen among
//!   the `n` values from a lower bound on, where no solution has one past them, so
//!   `U` gets the factor `n` in place of the number of its values.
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

mod build;
mod computed;
mod direct;
pub(crate) mod split;
pub(crate) mod weight;
mod window;

use smallvec::{SmallVec, smallvec};

use self::build::Builder;
use self::computed::{Computation, Inversion};
use self::direct::{Chain, Cuts, Unique};
use crate::evaluate::evaluate;
use crate::model::{Expr, Model};
use crate::narrow::{Group, Narrowed};
use crate::random::Choose;
use crate::rules::{Domain, factor_of, inverse};
use crate::set::{Range, Set};

/// Disjoint nonempty sets, each with the number of members in it and in those before
/// it.
pub(crate) type Parts = SmallVec<[(Set, u128); 1]>;

/// One step of a try. It writes the values of expressions into the buffer.
#[derive(Clone, Debug)]
enum Step {
    /// Writes a variable: one of the members of `parts`, all equally likely.
    Draw { variable: Expr, parts: Parts },
    /// Writes distinct values for several variables.
    Unique(Unique),
    /// Values for the variables of a sum.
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
/// [`Expr::index`], `None` if undefined. All plans of a model can share a buffer,
/// because a try reads only what it has written itself.
#[derive(Clone, Debug)]
pub(crate) struct Plan {
    variables: Vec<Expr>,
    /// The operands with one possibility, written at the start of every try. A step
    /// that also evaluates one of them misses unless it gets the same value.
    constants: Vec<(usize, Option<u64>)>,
    /// In the order they run.
    steps: Vec<Step>,
    cost: u64,
}

impl Plan {
    /// The plan for `group`, one of `narrowed.groups(model)`. `None`: there is no
    /// solution.
    pub(crate) fn new(model: &Model, narrowed: &Narrowed, group: &Group) -> Option<Plan> {
        let mut builder = Builder::new(model, narrowed, group)?;
        // Sums claim their variables first, then computations, then chains, and then
        // `unique`, which takes what is left of its operands: an equality gives a
        // value for certain, where distinct values give it only by chance.
        builder.cuts();
        let uniques = builder.unique_operands();
        let computations = builder.computations(&uniques);
        builder.chains(&computations);
        builder.uniques(uniques, &computations)?;
        Some(builder.order(computations))
    }

    /// What the plan holds, in units of about one expression, as
    /// [`KEEP_LIMIT`](crate::cache::KEEP_LIMIT) counts it.
    pub(crate) fn size(&self) -> usize {
        self.variables.len() + self.constants.len() + self.steps.len()
    }

    /// The variables of the group, in the order of [`values`](Self::values).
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
                Step::Compute {
                    variable,
                    parts,
                    computation,
                } => {
                    let found = match computation {
                        Computation::Inversion(inversion) => {
                            invert(model, inversion, buffer, choose)
                        }
                        Computation::Window(window) => window.draw(buffer, choose),
                    };
                    let Some(value) = found.filter(|&value| holds(parts, value)) else {
                        return false;
                    };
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

    /// What a try counts as work: 1, plus 1 for every 16 steps and values read or
    /// written. It is the same for every try, whatever the outcome.
    pub(crate) fn cost(&self) -> u64 {
        self.cost
    }

    /// What making the plan took beyond a pass over its group, in units of work: the
    /// factors of a chain take time quadratic in its length, and `unique` sorts its
    /// operands.
    pub(crate) fn building_cost(&self) -> u64 {
        let direct = self.steps.iter().map(|step| match step {
            Step::Chain(chain) => {
                let length = chain.len() as u64;
                length.saturating_mul(length) / 4
            }
            Step::Unique(unique) => unique.len() as u64,
            _ => 0,
        });
        direct.sum()
    }

    /// The number of steps that write several variables.
    #[cfg(test)]
    pub(crate) fn direct(&self) -> usize {
        let direct =
            |step: &&Step| matches!(step, Step::Unique(_) | Step::Cuts(_) | Step::Chain(_));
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
                Step::Cuts(cuts) => factors.extend(cuts.factors()),
                Step::Chain(chain) => factors.extend(chain.factors()),
                Step::Compute { computation, .. } => match computation {
                    Computation::Inversion(inversion) => {
                        factors.extend(inversion.factor.map(|k| 1 << k));
                    }
                    Computation::Window(window) => factors.push(window.count),
                },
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

/// The value that inverting the nodes of `inversion` gives, or `None` if the try
/// misses.
fn invert(
    model: &Model,
    inversion: &Inversion,
    buffer: &[Option<u64>],
    choose: &mut impl Choose,
) -> Option<u64> {
    let mut value = inversion.value;
    let mut path = inversion.path.iter();
    if let Some(k) = inversion.factor {
        let &(expr, position) = path.next().expect("a product");
        let other = model.node(expr).operands().nth(1 - position);
        let other = buffer[other.expect("two factors").index()]?;
        let choice = choose.below(1 << k);
        value = factor_of(value, other, choice, model.width(expr))?;
    }
    for &(expr, position) in path {
        let operand = |operand: Expr| (model.width(operand), buffer[operand.index()]);
        let node = model.node(expr);
        let found = inverse(node, position, value, operand)?;
        // Each choice of a factor is one of several, so only an operand that gives
        // it may be taken. An extension or a concatenation cuts bits off, which
        // would let several choices end in the same value.
        if inversion.factor.is_some() {
            let followed = node.operands().nth(position).expect("an operand");
            let again = evaluate(node, model.width(expr), &[], |each| {
                if each == followed {
                    (model.width(each), Some(found))
                } else {
                    operand(each)
                }
            });
            if again != Some(value) {
                return None;
            }
        }
        value = found;
    }
    Some(value)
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
