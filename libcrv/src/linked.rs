// SPDX-License-Identifier: MIT

//! Distributions whose weights depend on each other (18.5.3): a joint distribution
//! of their values that gives each distribution its own.
//!
//! For each distribution, a value's probability is that of the items listing it,
//! each shared evenly among the values that some solution has. Where the tuples of
//! values that have a solution are few, a table over them is fitted to those
//! probabilities by scaling it to one distribution after another (iterative
//! proportional fitting), in fixed point, so that it is the same on every machine. It
//! starts even, so no tuple loses its probability without need. A tuple is then drawn
//! from the table and the rest of the group as usual.
//!
//! If all combinations of the values occur, taking the distributions one after the
//! other gives each its weights, and there is nothing to fit. The same is done, with
//! weights that may be missed, where the tuples are too many, one is not decided, or
//! the fit does not come within 2^-20 of every probability.

use std::borrow::Cow;

use crate::dist::{Choice, Item};
use crate::model::Expr;
use crate::narrow::{Group, Narrowed};
use crate::prepare::FirstStep;
use crate::prepare::Table;
use crate::random::Choose;
use crate::rules::Domain;
use crate::search::Found;
use crate::solver::Approximation;
use crate::steps::{Drawing, Drawn};

/// The most combinations of values that are looked at.
const COMBINATIONS: u128 = 256;
/// The times the table is scaled to each distribution.
const ROUNDS: u32 = 64;
/// The sum of the table.
const ONE: u64 = 1 << 62;

impl<C: Choose> Drawing<'_, C> {
    /// Draws the values of several distributions of one step together and then the
    /// rest of the group; `None` if they are to be taken one after the other.
    pub(crate) fn fitted(
        &mut self,
        narrowed: &Narrowed,
        group: &Group,
        choices: &[Choice],
        dists: &[&Choice],
        first: &FirstStep,
    ) -> Option<Drawn> {
        let fitted = match first {
            // Preparing has fitted all that are due, of which the orderings between
            // the distributions can leave some for later.
            FirstStep::Table(of, fitted, work)
                if of.iter().copied().eq(dists.iter().map(|c| c.constraint)) =>
            {
                self.work.spend(*work);
                match fitted {
                    Ok(table) => Ok(Cow::Borrowed(table)),
                    Err(missed) => Err(*missed),
                }
            }
            _ => self.table(narrowed, group, dists).map(Cow::Owned),
        };
        let table = match fitted {
            Ok(table) => table,
            Err(missed) => {
                if missed {
                    self.inexact.mark(Approximation::WEIGHTS);
                }
                return None;
            }
        };
        let (tuples, table): (&Vec<Vec<u64>>, &Vec<u64>) = (&table.0, &table.1);
        let exprs: Vec<Expr> = dists.iter().map(|choice| choice.expr).collect();
        let mut index = self
            .choose
            .below_wide(table.iter().map(|&p| u128::from(p)).sum());
        let (tuple, _) = tuples.iter().zip(table).find(|&(_, &p)| {
            let here = index < u128::from(p);
            index = index.saturating_sub(u128::from(p));
            here
        })?;
        let mut next = narrowed.clone();
        for (&expr, &value) in exprs.iter().zip(tuple) {
            let only = Domain::only(self.model.width(expr), Some(value));
            // The tuple was found to have a solution.
            next = self.required(&next, expr, &only)?;
        }
        Some(self.next_steps(&next, &group.variables, choices))
    }
}

impl<C> Drawing<'_, C> {
    /// The tuples of values of the `dists` that have a solution and their fitted
    /// weights. `Err`: they are to be taken one after the other, and whether that
    /// misses weights that no table meets together.
    pub(crate) fn table(
        &mut self,
        narrowed: &Narrowed,
        group: &Group,
        dists: &[&Choice],
    ) -> Result<Table, bool> {
        let sizes = dists.iter().map(|c| narrowed.domain(c.expr).values.count());
        if sizes.fold(1, u128::saturating_mul) > COMBINATIONS {
            return Err(false);
        }
        let exprs: Vec<Expr> = dists.iter().map(|choice| choice.expr).collect();
        let mut tuples = Vec::new();
        self.tuples(narrowed, group, &exprs, &mut Vec::new(), &mut tuples)
            .ok_or(false)?;
        let targets: Vec<Vec<(u64, u64)>> = dists
            .iter()
            .enumerate()
            .map(|(axis, choice)| {
                let mut values: Vec<u64> = tuples.iter().map(|tuple| tuple[axis]).collect();
                values.sort_unstable();
                values.dedup();
                targets(&values, &self.items_of(narrowed, choice))
            })
            .collect();
        // With every combination there is nothing that one choice takes from another.
        let all = targets.iter().map(|axis| axis.len()).product::<usize>();
        if tuples.len() == all {
            return Err(false);
        }
        let table = fit(&tuples, &targets).ok_or(true)?;
        Ok((tuples, table))
    }

    /// Adds to `tuples` the values that `exprs` can have together, after `tuple` for
    /// the ones before; `None` if one of them is not decided.
    fn tuples(
        &mut self,
        narrowed: &Narrowed,
        group: &Group,
        exprs: &[Expr],
        tuple: &mut Vec<u64>,
        tuples: &mut Vec<Vec<u64>>,
    ) -> Option<()> {
        let Some(&expr) = exprs.get(tuple.len()) else {
            tuples.push(tuple.clone());
            return Some(());
        };
        let values = narrowed.domain(expr).values.clone();
        for index in 0..values.count() as u64 {
            let value = values.nth(index);
            let only = Domain::only(self.model.width(expr), Some(value));
            let mut next = narrowed.clone();
            if next
                .require(self.model, expr, &only, &mut self.work)
                .is_none()
            {
                continue;
            }
            // Narrowing shows what cannot be; only a whole tuple is searched.
            if tuple.len() + 1 == exprs.len() {
                match self.search(&next, &group.variables) {
                    Found::Solution(_) => {}
                    Found::None => continue,
                    Found::Unknown => return None,
                }
            }
            tuple.push(value);
            let found = self.tuples(&next, group, exprs, tuple, tuples);
            tuple.pop();
            found?;
        }
        (!self.work.is_spent()).then_some(())
    }
}

/// The probability of each of `values`, out of [`ONE`], under a distribution with
/// these items.
fn targets(values: &[u64], items: &[Item]) -> Vec<(u64, u64)> {
    let listed = |item: &Item, value: u64| {
        item.ranges
            .iter()
            .any(|r| (r.low..=r.high).contains(&value))
    };
    let possible: Vec<u128> = items
        .iter()
        .map(|item| values.iter().filter(|&&v| listed(item, v)).count() as u128)
        .collect();
    // Weights are cut to 60 bits, far below the tolerance of the fit.
    let total = items
        .iter()
        .zip(&possible)
        .filter(|&(_, &count)| count > 0)
        .map(|(item, _)| item.weight)
        .fold(0, u128::saturating_add);
    let shift = (128 - total.leading_zeros()).saturating_sub(60);
    let total = (total >> shift).max(1);
    values
        .iter()
        .map(|&value| {
            let shares = items
                .iter()
                .zip(&possible)
                .filter(|&(item, _)| listed(item, value));
            let target = shares
                .map(|(item, &count)| (item.weight >> shift) * u128::from(ONE) / total / count)
                .sum::<u128>();
            (value, target as u64)
        })
        .collect()
}

/// Weights for the `tuples`, out of about [`ONE`], whose sums per value are the
/// `targets` of each axis; `None` if the fit does not reach them.
fn fit(tuples: &[Vec<u64>], targets: &[Vec<(u64, u64)>]) -> Option<Vec<u64>> {
    // Where each tuple's value is among the targets of each axis.
    let places: Vec<Vec<usize>> = targets
        .iter()
        .enumerate()
        .map(|(axis, targets)| {
            let place = |tuple: &Vec<u64>| {
                targets
                    .binary_search_by_key(&tuple[axis], |&(value, _)| value)
                    .expect("a value")
            };
            tuples.iter().map(place).collect()
        })
        .collect();
    let sums = |table: &[u64], axis: usize| {
        let mut sums = vec![0u64; targets[axis].len()];
        for (&place, &p) in places[axis].iter().zip(table) {
            sums[place] += p;
        }
        sums
    };
    let mut table = vec![ONE / tuples.len().max(1) as u64; tuples.len()];
    for _ in 0..ROUNDS {
        for axis in 0..targets.len() {
            let sums = sums(&table, axis);
            for (p, &place) in table.iter_mut().zip(&places[axis]) {
                let scaled = u128::from(*p) * u128::from(targets[axis][place].1);
                *p = (scaled / u128::from(sums[place].max(1))) as u64;
            }
        }
    }
    let met = targets.iter().enumerate().all(|(axis, targets)| {
        let mut pairs = sums(&table, axis).into_iter().zip(targets);
        pairs.all(|(sum, &(_, target))| sum.abs_diff(target) <= target >> 20)
    });
    met.then_some(table)
}

#[cfg(test)]
mod tests;
