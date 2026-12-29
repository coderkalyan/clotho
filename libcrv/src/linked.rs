// SPDX-License-Identifier: MIT

//! Connected distributions (18.5.3, 18.5.9): a table of the probabilities with which
//! a call gives all of them their items, from which one row is drawn before the
//! variables.
//!
//! A row is a choice of one item for each distribution whose condition holds, for one
//! set of values of the conditions, weights and bounds that are random. Items can
//! share values, so rows are grouped in *cells*: the rows of one cell have the same
//! solutions, and the cells are disjoint.
//!
//! Among the rows with the same inputs of a distribution, its items occur in the
//! ratio of their weights, and every cell keeps a probability above 0. Otherwise the
//! probabilities are as close to uniform over the solutions as that allows: from the
//! number of solutions of each row, each distribution in turn has its items brought
//! to their ratios (iterative proportional fitting). Distributions that belong to a
//! smallest set that cannot all be met so, which a linear program shows, are
//! released: their items are chosen independently by their weights.
//!
//! The arithmetic is in floating point, but only adds, multiplies and divides, which
//! gives the same on every machine. What rounding cannot tell apart ends in the
//! limit of work, never in a table that leaves weights out.

use std::collections::BTreeMap;

use smallvec::SmallVec;

use crate::plan::weight::Weight;

/// The most rows of a table.
pub(crate) const ROWS: usize = 256;
/// The most sets of values of the random inputs that a table is made over.
pub(crate) const VALUATIONS: u64 = 64;
/// The most combinations of values of the variables that are tried to count the
/// solutions of all rows of a table.
pub(crate) const COUNTED: u64 = 1 << 16;
/// The most distributions of a table among which those that cannot be met are found.
const DISTRIBUTIONS: usize = 8;
/// The times a table is scaled to each distribution.
const ROUNDS: u32 = 20_000;
/// How far an item's probability may be from the one asked, as a part of it.
const TOLERANCE: f64 = 1e-10;
/// Up to this much, what the linear program could not place, or could give every cell,
/// is nothing.
const FITS: f64 = 1e-12;
/// From this much on, it is something. Between the two, neither is shown.
const NONE: f64 = 1e-9;
/// What the pivots count as nothing, far above what rounding leaves over in a problem
/// of this size.
const ZERO: f64 = 1e-11;
/// The most pivots of one linear program.
const PIVOTS: u32 = 20_000;

/// The item that a distribution has in a row.
#[derive(Clone, Copy)]
pub(crate) struct Choice {
    /// Which values of its own inputs the row has.
    pub(crate) class: usize,
    pub(crate) item: usize,
    pub(crate) weight: Weight,
}

pub(crate) struct Row {
    /// Which values of all inputs the row has.
    pub(crate) valuation: usize,
    pub(crate) cell: usize,
    /// One per distribution, `None` where its condition is false.
    pub(crate) choices: SmallVec<[Option<Choice>; 2]>,
}

pub(crate) enum Table {
    /// The probability of each row, and whether some distribution is released.
    Fitted(Vec<f64>, bool),
    /// The probabilities depend on how many solutions the cells have.
    NeedsCounts,
    /// Rounding cannot tell what the probabilities are, or the work on them ran out.
    NotFound,
}

/// The rows of one item of one class of a distribution.
struct Item {
    /// Its weight as a part of the weights of the items that the class has.
    share: f64,
    /// Its weight as written, if it is below 2^64.
    weight: Option<u64>,
    rows: Vec<usize>,
}

/// The items of each class of each distribution.
fn classes(rows: &[Row], dists: usize) -> Vec<Vec<Vec<Item>>> {
    (0..dists)
        .map(|dist| {
            let mut classes: BTreeMap<usize, BTreeMap<usize, Item>> = BTreeMap::new();
            for (number, row) in rows.iter().enumerate() {
                if let Some(choice) = row.choices[dist] {
                    let class = classes.entry(choice.class).or_default();
                    let item = class.entry(choice.item).or_insert(Item {
                        share: choice.weight.value(),
                        weight: choice.weight.exact(),
                        rows: Vec::new(),
                    });
                    item.rows.push(number);
                }
            }
            classes
                .into_values()
                .map(|items| {
                    let total: f64 = items.values().map(|item| item.share).sum();
                    let items = items.into_values().map(|mut item| {
                        item.share /= total;
                        item
                    });
                    items.collect()
                })
                .collect()
        })
        .collect()
}

/// A row of zeros over the rows of a table, but for what `entry` gives the listed
/// ones.
fn equation(columns: usize, rows: impl Iterator<Item = (usize, f64)>) -> Vec<f64> {
    let mut equation = vec![0.0; columns];
    for (row, entry) in rows {
        equation[row] += entry;
    }
    equation
}

/// What says that each item of the class has its share of it.
fn ratios(columns: usize, class: &[Item]) -> impl Iterator<Item = Vec<f64>> {
    class.iter().map(move |item| {
        let all = class.iter().flat_map(|other| &other.rows);
        let less = all.map(|&row| (row, -item.share));
        equation(columns, less.chain(item.rows.iter().map(|&row| (row, 1.0))))
    })
}

/// [`ratios`] in whole numbers; `None` if a weight does not fit.
fn exact_ratios(columns: usize, class: &[Item]) -> Option<Vec<Vec<i128>>> {
    let weights: Option<Vec<i128>> = (class.iter())
        .map(|item| item.weight.map(i128::from))
        .collect();
    let weights = weights?;
    let common = weights.iter().fold(0, |a, &b| gcd(a, b)).max(1);
    let total: i128 = weights.iter().map(|weight| weight / common).sum();
    let ratio = |(item, weight): (&Item, i128)| {
        let mut row = vec![0; columns];
        let less = -(weight / common);
        class
            .iter()
            .flat_map(|other| &other.rows)
            .for_each(|&at| row[at] = less);
        item.rows.iter().for_each(|&at| row[at] = total + less);
        row
    };
    Some(class.iter().zip(weights).map(ratio).collect())
}

/// Whether some probabilities of the `columns` rows of a table meet `equations` and
/// give every cell something. Rounding is trusted only when it finds some: that
/// there are none, which releases distributions and leaves rows out, is decided by
/// `exact`, the equations in whole numbers. `None`: not decided.
fn all_met(
    equations: Vec<Vec<f64>>,
    exact: impl FnOnce() -> Option<Vec<Vec<i128>>>,
    cells: &[Vec<usize>],
    columns: usize,
) -> Option<bool> {
    if Program::new(equations, cells, columns).all_possible() == Some(true) {
        return Some(true);
    }
    possible(&exact()?, cells, columns)
}

/// Whether some `x`, none below 0, gives each row of `equal` the value 0 and the
/// columns of each cell 1 or more together. So there is one with every cell above 0.
/// By the simplex method with Bland's rule, in whole numbers, so that nothing is
/// rounded. `None`: a number passes 128 bits, or the pivots run out.
fn possible(equal: &[Vec<i128>], cells: &[Vec<usize>], columns: usize) -> Option<bool> {
    // Columns: `x`, what each cell has beyond 1, an artificial variable for each
    // row, and the right side. A row stands for an equation, with any positive
    // factor.
    let artificial = columns + cells.len();
    let width = artificial + cells.len() + equal.len() + 1;
    let mut rows = Vec::new();
    let mut basis = Vec::new();
    for (number, cell) in cells.iter().enumerate() {
        let mut row = vec![0i128; width];
        cell.iter().for_each(|&column| row[column] = 1);
        row[columns + number] = -1;
        row[width - 1] = 1;
        rows.push(row);
    }
    for equation in equal {
        let mut row = vec![0; width];
        row[..columns].copy_from_slice(equation);
        rows.push(row);
    }
    for (number, row) in rows.iter_mut().enumerate() {
        row[artificial + number] = 1;
        basis.push(artificial + number);
    }
    // What each column takes off the sum of the artificial variables.
    let mut gain = vec![0i128; width];
    for row in &rows {
        for column in (0..artificial).chain([width - 1]) {
            gain[column] = gain[column].checked_add(row[column])?;
        }
    }
    for _ in 0..PIVOTS {
        let Some(enter) = (0..artificial).find(|&column| gain[column] > 0) else {
            // Feasible if nothing is left of the artificial variables.
            return Some(gain[width - 1] == 0);
        };
        // The row with the least right side per unit of the entering column.
        let mut leave: Option<usize> = None;
        for row in (0..rows.len()).filter(|&row| rows[row][enter] > 0) {
            let better = match leave {
                None => true,
                Some(best) => {
                    let here = rows[row][width - 1].checked_mul(rows[best][enter])?;
                    let there = rows[best][width - 1].checked_mul(rows[row][enter])?;
                    (here, basis[row]) < (there, basis[best])
                }
            };
            if better {
                leave = Some(row);
            }
        }
        let leave = leave?;
        let chosen = rows[leave].clone();
        let pivot = chosen[enter];
        let eliminate = |row: &mut Vec<i128>| -> Option<()> {
            let factor = row[enter];
            if factor == 0 {
                return Some(());
            }
            for (entry, &from) in row.iter_mut().zip(&chosen) {
                let kept = entry.checked_mul(pivot)?;
                *entry = kept.checked_sub(factor.checked_mul(from)?)?;
            }
            let divisor = row.iter().fold(0, |a, &b| gcd(a, b));
            if divisor > 1 {
                row.iter_mut().for_each(|entry| *entry /= divisor);
            }
            Some(())
        };
        for (number, row) in rows.iter_mut().enumerate() {
            if number != leave {
                eliminate(row)?;
            }
        }
        eliminate(&mut gain)?;
        basis[leave] = enter;
    }
    None
}

fn gcd(a: i128, b: i128) -> i128 {
    if b == 0 { a.abs() } else { gcd(b, a % b) }
}

/// The table of the `rows`, `counts` having the solutions of the cell of each.
pub(crate) fn fit(rows: &[Row], counts: Option<&[f64]>) -> Table {
    let dists = rows.first().map_or(0, |row| row.choices.len());
    let classes = classes(rows, dists);
    let cells = rows.iter().map(|row| row.cell + 1).max().unwrap_or(0);
    // The rows of each cell.
    let mut own = vec![Vec::new(); cells];
    for (number, row) in rows.iter().enumerate() {
        own[row.cell].push(number);
    }
    own.retain(|rows| !rows.is_empty());
    let released = match released(rows.len(), &classes, &own) {
        Some(released) => released,
        None => return Table::NotFound,
    };
    // The rows with one valuation have the solutions of its cells, divided by the
    // items of the released distributions.
    type Key = SmallVec<[Option<usize>; 2]>;
    let mut valuations: BTreeMap<usize, BTreeMap<Key, Vec<usize>>> = BTreeMap::new();
    for (number, row) in rows.iter().enumerate() {
        let choices = row.choices.iter().zip(&released);
        let chosen = choices
            .map(|(choice, &released)| choice.filter(|_| released).map(|choice| choice.item));
        let groups = valuations.entry(row.valuation).or_default();
        groups.entry(chosen.collect()).or_default().push(number);
    }
    let count = |row: usize| counts.map_or(1.0, |counts| counts[row]);
    let any = released.iter().any(|&released| released);
    let product = |group: &[usize]| {
        let choices = rows[group[0]].choices.iter().zip(&released);
        let chosen = choices.filter(|&(_, &released)| released);
        chosen
            .filter_map(|(choice, _)| choice.map(|choice| choice.weight.value()))
            .product::<f64>()
    };
    if counts.is_none() {
        if valuations.len() > 1 {
            return Table::NeedsCounts;
        }
        // Where the ratios and the shares of the released items leave one table, the
        // counts change nothing.
        let columns = rows.len();
        let mut equations = vec![vec![1.0; columns]];
        for (dist, classes) in classes.iter().enumerate() {
            if !released[dist] {
                equations.extend(classes.iter().flat_map(|class| ratios(columns, class)));
            }
        }
        for groups in valuations.values() {
            let total: f64 = groups.values().map(|group| product(group)).sum();
            for group in groups.values() {
                if any {
                    let all = (0..columns).map(|row| (row, -product(group) / total));
                    let own = group.iter().map(|&row| (row, 1.0));
                    equations.push(equation(columns, all.chain(own)));
                }
            }
        }
        if rank(equations) < columns {
            return Table::NeedsCounts;
        }
    }
    let mut mass = vec![0.0; rows.len()];
    for groups in valuations.values() {
        // Rows of one cell count its solutions each, so the valuation's share is
        // that of its cells.
        let mut cells = BTreeMap::new();
        for &row in groups.values().flatten() {
            cells.insert(rows[row].cell, count(row));
        }
        let solutions: f64 = cells.values().sum();
        let of = |group: &[usize]| group.iter().map(|&row| count(row)).sum::<f64>();
        let total: f64 = if any {
            groups.values().map(|group| product(group)).sum()
        } else {
            groups.values().map(|group| of(group)).sum()
        };
        for group in groups.values() {
            let share = if any { product(group) } else { of(group) } / total;
            for &row in group {
                mass[row] = solutions * share * count(row) / of(group);
            }
        }
    }
    let met: Vec<&Vec<Item>> = classes
        .iter()
        .zip(&released)
        .filter(|&(_, &released)| !released)
        .flat_map(|(classes, _)| classes)
        .collect();
    // A row of a cell with several can have to get nothing for the ratios to hold.
    // Scaling comes to that only slowly, so those are found first. Each valuation
    // keeps its share.
    let share = |mass: &[f64]| -> Vec<f64> {
        let rows = valuations.values().map(|groups| groups.values().flatten());
        rows.map(|rows| rows.map(|&row| mass[row]).sum()).collect()
    };
    let before = share(&mass);
    for row in own.iter().filter(|rows| rows.len() > 1).flatten() {
        let equations = met.iter().flat_map(|class| ratios(rows.len(), class));
        let exact = || {
            let each = met.iter().map(|class| exact_ratios(rows.len(), class));
            each.collect::<Option<Vec<_>>>().map(|all| all.concat())
        };
        let alone = [vec![*row]];
        match all_met(equations.collect(), exact, &alone, rows.len()) {
            Some(true) => {}
            Some(false) => mass[*row] = 0.0,
            None => return Table::NotFound,
        }
    }
    let after = share(&mass);
    for (groups, (before, after)) in valuations.values().zip(before.iter().zip(after)) {
        let factor = before / after;
        groups
            .values()
            .flatten()
            .for_each(|&row| mass[row] *= factor);
    }
    for _ in 0..ROUNDS {
        let mut moved: f64 = 0.0;
        for class in &met {
            let of = |mass: &[f64], item: &Item| item.rows.iter().map(|&r| mass[r]).sum::<f64>();
            let total: f64 = class.iter().map(|item| of(&mass, item)).sum();
            for item in class.iter() {
                let factor = item.share * total / of(&mass, item);
                moved = moved.max((factor - 1.0).abs());
                item.rows.iter().for_each(|&row| mass[row] *= factor);
            }
        }
        if moved <= TOLERANCE {
            // Rows that all got nothing, or a part that is no number, are no
            // table; the maximum above passes over such a factor.
            let total: f64 = mass.iter().sum();
            return if total.is_finite() && total > 0.0 {
                Table::Fitted(mass, any)
            } else {
                Table::NotFound
            };
        }
    }
    Table::NotFound
}

/// The most times the factors of [`fit_alike`] are all set again.
const SWEEPS: u32 = 200;
/// The halvings that find a factor, more than the bits of its mantissa.
const HALVINGS: u32 = 100;

/// The table of distributions that are alike, on variables that the constraints
/// treat alike, so that only how many of them have each item matters. A row is such
/// numbers, `numbers[row]` one per item, `solutions[row]` having those of all ways
/// of giving the items to the distributions, of which there are `ways[row]`.
/// `weights` are those of the items.
///
/// The probabilities are those of [`fit`]: each row's solutions times a factor for
/// each distribution of an item, and every distribution has the items in the ratio
/// of their weights. Where that is not possible with every row, all of them are
/// released.
pub(crate) fn fit_alike(
    numbers: &[SmallVec<[u32; 4]>],
    solutions: &[f64],
    ways: &[f64],
    weights: &[f64],
) -> Table {
    let rows = numbers.len();
    let Some(first) = numbers.first() else {
        return Table::NotFound;
    };
    let count: u32 = first.iter().sum();
    // Items that no row gives a distribution have no part.
    let present = |item: usize| numbers.iter().any(|row| row[item] > 0);
    let total: f64 = (0..weights.len())
        .filter(|&item| present(item))
        .map(|item| weights[item])
        .sum();
    let items: Vec<(usize, f64)> = (0..weights.len())
        .filter(|&item| present(item))
        .map(|item| (item, weights[item] / total))
        .collect();
    // What says that each distribution has each item with its share.
    let equations = items.iter().map(|&(item, share)| {
        let each = numbers
            .iter()
            .map(|row| f64::from(row[item]) / f64::from(count) - share);
        each.collect::<Vec<f64>>()
    });
    let cells: Vec<Vec<usize>> = (0..rows).map(|row| vec![row]).collect();
    // The same in whole numbers: `numbers[row][item] / count - share`, times
    // `count` and the sum of the weights.
    let exact = || {
        let whole: Option<Vec<i128>> = (items.iter())
            .map(|&(item, _)| {
                let weight = weights[item];
                (weight < (1u64 << 53) as f64).then_some(weight as i128)
            })
            .collect();
        let whole = whole?;
        let total: i128 = whole.iter().sum();
        let each = items.iter().zip(&whole).map(|(&(item, _), &weight)| {
            let row = numbers
                .iter()
                .map(|row| i128::from(row[item]) * total - i128::from(count) * weight);
            row.collect::<Vec<i128>>()
        });
        Some(each.collect())
    };
    let met = all_met(equations.collect(), exact, &cells, rows);
    let product = |row: usize, factors: &[f64]| {
        let mut product = 1.0;
        for (&(item, _), &factor) in items.iter().zip(factors) {
            for _ in 0..numbers[row][item] {
                product *= factor;
            }
        }
        product
    };
    match met {
        Some(true) => {}
        Some(false) => {
            // The distributions choose their items independently by their weights.
            let shares: Vec<f64> = items.iter().map(|&(_, share)| share).collect();
            let table = (0..rows).map(|row| ways[row] * product(row, &shares));
            return Table::Fitted(table.collect(), true);
        }
        None => return Table::NotFound,
    }
    let most = solutions.iter().zip(ways).map(|(&s, &w)| s * w);
    let most = most.fold(0.0f64, f64::max);
    if !most.is_finite() {
        return Table::NotFound;
    }
    let weight: Vec<f64> = (0..rows)
        .map(|row| solutions[row] * ways[row] / most)
        .collect();
    let mut factors = vec![1.0; items.len()];
    // How often a distribution has the item at `at`.
    let share_of = |factors: &[f64], at: usize| {
        let (mut all, mut with) = (0.0, 0.0);
        for (row, &weight) in weight.iter().enumerate() {
            let mass = weight * product(row, factors);
            all += mass;
            with += mass * f64::from(numbers[row][items[at].0]);
        }
        with / (all * f64::from(count))
    };
    for _ in 0..SWEEPS {
        let mut off: f64 = 0.0;
        // The last item's factor stays 1.
        for at in 0..items.len().saturating_sub(1) {
            let share = items[at].1;
            off = off.max((share_of(&factors, at) / share - 1.0).abs());
            // The share grows with the factor.
            let (mut low, mut high) = (factors[at], factors[at]);
            let mut tried = factors.clone();
            for _ in 0..1100 {
                tried[at] = high;
                if share_of(&tried, at) >= share {
                    break;
                }
                high *= 2.0;
            }
            for _ in 0..1100 {
                tried[at] = low;
                if share_of(&tried, at) <= share {
                    break;
                }
                low /= 2.0;
            }
            for _ in 0..HALVINGS {
                tried[at] = (low + high) / 2.0;
                if share_of(&tried, at) < share {
                    low = tried[at];
                } else {
                    high = tried[at];
                }
            }
            factors[at] = (low + high) / 2.0;
        }
        if off <= TOLERANCE {
            let table = (0..rows).map(|row| weight[row] * product(row, &factors));
            let table: Vec<f64> = table.collect();
            let sum: f64 = table.iter().sum();
            return if sum.is_finite() && sum > 0.0 {
                Table::Fitted(table, false)
            } else {
                Table::NotFound
            };
        }
    }
    Table::NotFound
}

/// The distributions in some smallest set that cannot all be met with every cell
/// possible. `None`: not decided.
fn released(columns: usize, classes: &[Vec<Vec<Item>>], cells: &[Vec<usize>]) -> Option<Vec<bool>> {
    let dists = classes.len();
    // Whether the ratios of the distributions that `chosen` says can all be met.
    let met = |chosen: &dyn Fn(usize) -> bool| {
        let classes = || {
            let each = classes.iter().enumerate();
            let each = each.filter(|&(dist, _)| chosen(dist));
            each.flat_map(|(_, classes)| classes)
        };
        let equations = classes().flat_map(|class| ratios(columns, class));
        let exact = || {
            let each = classes().map(|class| exact_ratios(columns, class));
            each.collect::<Option<Vec<_>>>().map(|all| all.concat())
        };
        all_met(equations.collect(), exact, cells, columns)
    };
    let mut released = vec![false; dists];
    // A single distribution conflicts with nothing: its items in a class have rows
    // of their own.
    if dists == 1 {
        return Some(released);
    }
    if dists > DISTRIBUTIONS {
        return met(&|_| true)?.then_some(released);
    }
    if met(&|_| true)? {
        return Some(released);
    }
    let mut sets: Vec<u32> = (1..1 << dists).collect();
    sets.sort_by_key(|set| set.count_ones());
    let mut conflicts: Vec<u32> = Vec::new();
    for set in sets {
        if conflicts.iter().any(|&smaller| set & smaller == smaller) {
            continue;
        }
        if !met(&|dist| set >> dist & 1 == 1)? {
            conflicts.push(set);
            for (dist, released) in released.iter_mut().enumerate() {
                *released |= set >> dist & 1 == 1;
            }
        }
    }
    Some(released)
}

/// The rank of the matrix with these rows.
fn rank(mut rows: Vec<Vec<f64>>) -> usize {
    let columns = rows.first().map_or(0, Vec::len);
    let mut rank = 0;
    for column in 0..columns {
        let most = (rank..rows.len())
            .max_by(|&a, &b| rows[a][column].abs().total_cmp(&rows[b][column].abs()));
        let Some(most) = most.filter(|&row| rows[row][column].abs() > NONE) else {
            continue;
        };
        rows.swap(rank, most);
        let pivot = rows[rank].clone();
        for row in &mut rows[rank + 1..] {
            let factor = row[column] / pivot[column];
            let entries = row.iter_mut().zip(&pivot);
            entries.for_each(|(a, &p)| *a -= factor * p);
        }
        rank += 1;
    }
    rank
}

/// The simplex method for the largest probability that every cell can have at once.
/// There is a column for each row of the table, one for that probability, one for
/// what each cell has beyond it, and one for what is missing of each equation.
struct Program {
    /// The last column is the value of the column that the row is solved for.
    rows: Vec<Vec<f64>>,
    /// The column that each row has solved for.
    basis: Vec<usize>,
    /// The columns before those of what is missing.
    columns: usize,
    /// The column of the probability that every cell has.
    least: usize,
    pivots: u32,
}

impl Program {
    /// For probabilities of the `table` rows that add up to 1 and give each of the
    /// `equations` 0, and the rows of each of the `cells`.
    fn new(mut equations: Vec<Vec<f64>>, cells: &[Vec<usize>], table: usize) -> Program {
        equations.push(vec![1.0; table]);
        let least = table;
        let columns = table + 1 + cells.len();
        let width = columns + equations.len() + 1;
        let mut rows = Vec::new();
        let mut basis = Vec::new();
        for (number, cell) in cells.iter().enumerate() {
            // What the cell has beyond the least is its rows less the least.
            let mut row = vec![0.0; width];
            cell.iter().for_each(|&column| row[column] = -1.0);
            row[least] = 1.0;
            row[least + 1 + number] = 1.0;
            rows.push(row);
            basis.push(least + 1 + number);
        }
        let sum = equations.len() - 1;
        for (number, equation) in equations.into_iter().enumerate() {
            let mut row = vec![0.0; width];
            row[..table].copy_from_slice(&equation);
            row[columns + number] = 1.0;
            row[width - 1] = f64::from(number == sum);
            rows.push(row);
            basis.push(columns + number);
        }
        Program {
            rows,
            basis,
            columns,
            least,
            pivots: PIVOTS,
        }
    }

    /// Whether probabilities that the equations ask for give every cell something.
    /// `None` if the pivots run out or rounding cannot tell.
    fn all_possible(mut self) -> Option<bool> {
        let width = self.rows[0].len();
        // Taking a column in lowers what is missing by its sum over the equations.
        let mut gain = vec![0.0; width];
        for (column, gain) in gain.iter_mut().enumerate().take(self.columns) {
            let rows = self.rows.iter().zip(&self.basis);
            let missing = rows.filter(|&(_, &basic)| basic >= self.columns);
            *gain = missing.map(|(row, _)| row[column]).sum();
        }
        self.maximize(&mut gain)?;
        let missing: f64 = (self.rows.iter().zip(&self.basis))
            .filter(|&(_, &basic)| basic >= self.columns)
            .map(|(row, _)| row[width - 1].max(0.0))
            .sum();
        if missing > FITS {
            return (missing > NONE).then_some(false);
        }
        // What the least gains with each column, in the current basis.
        let least = self.least;
        let mut gain = vec![0.0; width];
        match self.basis.iter().position(|&basic| basic == least) {
            Some(row) => {
                let columns = gain.iter_mut().zip(&self.rows[row]).enumerate();
                columns.for_each(|(column, (gain, &a))| {
                    *gain = if column == least { 0.0 } else { -a };
                });
            }
            None => gain[least] = 1.0,
        }
        self.maximize(&mut gain)?;
        let row = self.basis.iter().position(|&basic| basic == least);
        let value = row.map_or(0.0, |row| self.rows[row][width - 1]);
        if value > FITS {
            (value > NONE).then_some(true)
        } else {
            Some(false)
        }
    }

    /// Pivots to the table with the most of what `gain` says each column brings;
    /// `None` if the pivots run out. Columns are taken by the least number (Bland's
    /// rule), so that it ends. A column of what is missing is never entered again.
    fn maximize(&mut self, gain: &mut [f64]) -> Option<()> {
        let last = gain.len() - 1;
        loop {
            let Some(enter) = (0..self.columns).find(|&column| gain[column] > ZERO) else {
                return Some(());
            };
            self.pivots = self.pivots.checked_sub(1)?;
            // The row that bounds the entering column the most. A row that is still
            // solved for what is missing, at nothing, has to stay at nothing.
            let ratio = |row: usize| {
                let (a, b) = (self.rows[row][enter], self.rows[row][last]);
                if self.basis[row] >= self.columns && b <= FITS && a.abs() > ZERO {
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

#[cfg(test)]
mod tests;
