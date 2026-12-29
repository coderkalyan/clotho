// SPDX-License-Identifier: MIT

//! Connected distributions (18.5.3): a table over the combinations of values of their
//! expressions that have a solution, from which one is drawn before the rest.
//!
//! Each distribution on its own gives each value a probability: that of the items
//! with it, each split evenly among the values that it has in some combination. The
//! table is fitted to these probabilities of all the distributions, from an even
//! start so that no combination loses without need (iterative proportional fitting).
//! That comes only slowly to a table in which some combination has to get little or
//! nothing, so a fit that takes long is decided by a linear program: whether any
//! table has all the probabilities, and if so which combinations one can give
//! something. The fit is then tried among those, and if it is still slow, the average
//! of the tables that the program found is taken, which has all the probabilities
//! and gives each of those combinations something.
//!
//! The arithmetic is in floating point, but only adds, multiplies and divides, which
//! gives the same on every machine. What rounding cannot tell apart ends in the
//! limit of work, never in a table that leaves weights out.

use std::collections::{BTreeMap, BTreeSet};

use smallvec::SmallVec;

/// The most combinations of values that a table is made over.
pub(crate) const COMBINATIONS: usize = 256;
/// The most values of the expressions that are tried to find the combinations.
pub(crate) const TRIED: u32 = 4 * COMBINATIONS as u32;
/// The times a table is scaled to each distribution before the linear program is asked,
/// and after it has said that a table fits.
const ROUNDS: [u32; 2] = [256, 4096];
/// How far a probability of a fitted table may be from the one asked, as a part of it.
const TOLERANCE: f64 = 1.0 / (1 << 20) as f64;
/// The linear program finds how much of the probabilities, which add up to 1 for each
/// distribution, no table can place. Up to this much, a table has them all.
const FITS: f64 = 1e-12;
/// From this much on, no table has them all. Between the two, neither is shown.
const NONE: f64 = 1e-9;
/// What the pivots count as nothing, far above what rounding leaves over in a problem
/// of this size.
const ZERO: f64 = 1e-11;
/// The most pivots of the linear program, over all that it is asked for one table.
const PIVOTS: u32 = 20_000;

/// A combination of values of the expressions.
pub(crate) struct Tuple {
    /// One value per distribution.
    pub(crate) values: SmallVec<[u64; 2]>,
    /// For each distribution, the positions of the items that have the value.
    pub(crate) items: SmallVec<[SmallVec<[usize; 2]>; 2]>,
}

/// What the probabilities of the combinations are.
pub(crate) enum Table {
    /// Every distribution has its probabilities.
    Fitted(Vec<f64>),
    /// Shown: no table gives all of them. These are those of taking the distributions
    /// one after the other in the order of their constraints, where 18.5.3 asks only
    /// for the constraints.
    Unmet(Vec<f64>),
    /// Neither a table that fits nor a proof that there is none was found.
    NotFound,
}

/// The probabilities of the `tuples`, of which there is at least one, under
/// distributions with these item `weights`.
pub(crate) fn table(tuples: &[Tuple], weights: &[Vec<f64>]) -> Table {
    let all: Vec<&Tuple> = tuples.iter().collect();
    let targets: Vec<BTreeMap<u64, f64>> = (weights.iter().enumerate())
        .map(|(axis, weights)| targets(&all, axis, weights))
        .collect();
    let every = vec![true; tuples.len()];
    if let Some(table) = fit(tuples, &targets, &every, ROUNDS[0]) {
        return Table::Fitted(table);
    }
    match Program::new(tuples, &targets).solve() {
        Solved::Met { support, average } => {
            if let Some(table) = fit(tuples, &targets, &support, ROUNDS[1]) {
                Table::Fitted(table)
            } else if met(tuples, &targets, &average) {
                Table::Fitted(average)
            } else {
                Table::NotFound
            }
        }
        Solved::Unmet => Table::Unmet(sequential(tuples, weights)),
        Solved::Unknown => Table::NotFound,
    }
}

/// The probability that the distribution `axis`, with these item `weights`, gives
/// each value that it has in `tuples`.
fn targets(tuples: &[&Tuple], axis: usize, weights: &[f64]) -> BTreeMap<u64, f64> {
    let mut values: Vec<BTreeSet<u64>> = vec![BTreeSet::new(); weights.len()];
    for tuple in tuples {
        for &item in &tuple.items[axis] {
            values[item].insert(tuple.values[axis]);
        }
    }
    let present = values.iter().zip(weights).filter(|(v, _)| !v.is_empty());
    let total: f64 = present.clone().map(|(_, &weight)| weight).sum();
    let mut targets = BTreeMap::new();
    for (values, &weight) in present {
        let each = weight / total / values.len() as f64;
        for &value in values {
            *targets.entry(value).or_insert(0.0) += each;
        }
    }
    targets
}

/// The sum of the `table` over the tuples of each value of the distribution `axis`.
fn sums(tuples: &[Tuple], table: &[f64], axis: usize) -> BTreeMap<u64, f64> {
    let mut sums = BTreeMap::new();
    for (tuple, &p) in tuples.iter().zip(table) {
        *sums.entry(tuple.values[axis]).or_insert(0.0) += p;
    }
    sums
}

/// Whether the `table` gives every distribution its probabilities.
fn met(tuples: &[Tuple], targets: &[BTreeMap<u64, f64>], table: &[f64]) -> bool {
    targets.iter().enumerate().all(|(axis, targets)| {
        let sums = sums(tuples, table, axis);
        let mut both = sums.values().zip(targets.values());
        both.all(|(sum, target)| (sum - target).abs() <= target * TOLERANCE)
    })
}

/// A table over the tuples of `support`, scaled from an even one to each distribution
/// in turn at most `rounds` times, if that gives every distribution its
/// probabilities.
fn fit(
    tuples: &[Tuple],
    targets: &[BTreeMap<u64, f64>],
    support: &[bool],
    rounds: u32,
) -> Option<Vec<f64>> {
    let mut table: Vec<f64> = support.iter().map(|&within| f64::from(within)).collect();
    for _ in 0..rounds {
        for (axis, targets) in targets.iter().enumerate() {
            let sums = sums(tuples, &table, axis);
            for (tuple, p) in tuples.iter().zip(&mut table) {
                let value = tuple.values[axis];
                if *p > 0.0 {
                    *p *= targets[&value] / sums[&value];
                }
            }
        }
        if met(tuples, targets, &table) {
            return Some(table);
        }
    }
    None
}

/// What the linear program finds.
enum Solved {
    /// Some table has all the probabilities.
    Met {
        /// The combinations that such a table can give something.
        support: Vec<bool>,
        /// One such table that gives each of them something.
        average: Vec<f64>,
    },
    /// There is no such table.
    Unmet,
    /// Rounding cannot tell, or the pivots ran out.
    Unknown,
}

/// The simplex method for the tables with all the probabilities. There is a column
/// for each tuple and a row for each value of each distribution, whose tuples have to
/// add up to its probability, with a further column that takes up what is missing.
struct Program {
    /// The last column is the probability.
    rows: Vec<Vec<f64>>,
    /// The column that each row has solved for.
    basis: Vec<usize>,
    tuples: usize,
    pivots: u32,
}

impl Program {
    fn new(tuples: &[Tuple], targets: &[BTreeMap<u64, f64>]) -> Program {
        let columns = tuples.len() + targets.iter().map(BTreeMap::len).sum::<usize>();
        let mut rows = Vec::new();
        for (axis, targets) in targets.iter().enumerate() {
            for (&value, &target) in targets {
                let mut row = vec![0.0; columns + 1];
                for (column, tuple) in tuples.iter().enumerate() {
                    row[column] = f64::from(tuple.values[axis] == value);
                }
                row[tuples.len() + rows.len()] = 1.0;
                row[columns] = target;
                rows.push(row);
            }
        }
        Program {
            basis: (tuples.len()..columns).collect(),
            rows,
            tuples: tuples.len(),
            pivots: PIVOTS,
        }
    }

    /// First takes what is missing as low as it goes, which shows whether there is a
    /// table. Then, for each tuple that no table found so far gives anything, looks
    /// for one that does.
    fn solve(mut self) -> Solved {
        let last = self.rows[0].len() - 1;
        // Taking a tuple in lowers what is missing by its sum over the rows.
        let mut gain: Vec<f64> = vec![0.0; last + 1];
        for column in 0..self.tuples {
            gain[column] = self.rows.iter().map(|row| row[column]).sum();
        }
        if self.maximize(&mut gain).is_none() {
            return Solved::Unknown;
        }
        let missing: f64 = (self.rows.iter().zip(&self.basis))
            .filter(|&(_, &column)| column >= self.tuples)
            .map(|(row, _)| row[last].max(0.0))
            .sum();
        if missing > NONE {
            return Solved::Unmet;
        }
        if missing > FITS {
            return Solved::Unknown;
        }
        let mut support = vec![false; self.tuples];
        // The sum of the tables found, and their number.
        let mut sum = vec![0.0; self.tuples];
        let mut found = 0;
        for tuple in 0..self.tuples {
            self.note(&mut support, &mut sum);
            found += 1;
            if support[tuple] {
                continue;
            }
            // What the tuple's value gains with each column, in the current basis.
            let mut gain = vec![0.0; last + 1];
            match self.basis.iter().position(|&column| column == tuple) {
                Some(row) => {
                    let columns = gain.iter_mut().zip(&self.rows[row]).enumerate();
                    columns.for_each(|(column, (g, &a))| {
                        *g = if column == tuple { 0.0 } else { -a };
                    });
                }
                None => gain[tuple] = 1.0,
            }
            if self.maximize(&mut gain).is_none() {
                return Solved::Unknown;
            }
            self.note(&mut support, &mut sum);
            found += 1;
        }
        let average = sum.iter().map(|&sum| sum / f64::from(found)).collect();
        Solved::Met { support, average }
    }

    /// Adds the current table to `sum` and marks the tuples that it gives something.
    fn note(&self, support: &mut [bool], sum: &mut [f64]) {
        for (row, &column) in self.rows.iter().zip(&self.basis) {
            let value = row[row.len() - 1];
            if column < self.tuples && value > FITS {
                support[column] = true;
                sum[column] += value;
            }
        }
    }

    /// Pivots to the table with the most of what `gain` says each column brings;
    /// `None` if the pivots run out. Columns are taken by the least number (Bland's
    /// rule), so that it ends. A column that takes up what is missing is never
    /// entered again.
    fn maximize(&mut self, gain: &mut [f64]) -> Option<()> {
        let last = gain.len() - 1;
        loop {
            let Some(enter) = (0..self.tuples).find(|&column| gain[column] > ZERO) else {
                return Some(());
            };
            self.pivots = self.pivots.checked_sub(1)?;
            // The row that bounds the entering column the most. A row that is still
            // solved for its further column, at nothing, has to stay at nothing.
            let ratio = |row: usize| {
                let (a, b) = (self.rows[row][enter], self.rows[row][last]);
                if self.basis[row] >= self.tuples && b <= FITS && a.abs() > ZERO {
                    Some(0.0)
                } else {
                    (a > ZERO).then(|| b.max(0.0) / a)
                }
            };
            let (leave, _) = (0..self.rows.len())
                .filter_map(|row| Some((row, ratio(row)?)))
                .min_by(|a, b| {
                    let order = a.1.total_cmp(&b.1);
                    order.then(self.basis[a.0].cmp(&self.basis[b.0]))
                })?;
            self.pivot(leave, enter, gain);
        }
    }

    fn pivot(&mut self, leave: usize, enter: usize, gain: &mut [f64]) {
        let factor = self.rows[leave][enter];
        self.rows[leave].iter_mut().for_each(|a| *a /= factor);
        let pivot = std::mem::take(&mut self.rows[leave]);
        for row in self.rows.iter_mut().filter(|row| !row.is_empty()) {
            let factor = row[enter];
            if factor != 0.0 {
                let entries = row.iter_mut().zip(&pivot);
                entries.for_each(|(a, &p)| *a -= factor * p);
            }
        }
        let brought = gain[enter];
        let gains = gain.iter_mut().zip(&pivot);
        gains.for_each(|(g, &p)| *g -= brought * p);
        self.rows[leave] = pivot;
        self.basis[leave] = enter;
    }
}

/// The table of taking the distributions one after the other: each gives its
/// probabilities among the tuples that have the values chosen before it.
fn sequential(tuples: &[Tuple], weights: &[Vec<f64>]) -> Vec<f64> {
    let probability = |tuple: &Tuple| {
        let mut among: Vec<&Tuple> = tuples.iter().collect();
        let mut probability = 1.0;
        for (axis, weights) in weights.iter().enumerate() {
            let value = tuple.values[axis];
            probability *= targets(&among, axis, weights)[&value];
            among.retain(|other| other.values[axis] == value);
        }
        probability
    };
    tuples.iter().map(probability).collect()
}

#[cfg(test)]
mod tests;
