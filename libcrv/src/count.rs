// SPDX-License-Identifier: MIT

//! The number of solutions of a group, which a table of connected distributions
//! takes its start from.
//!
//! Three shapes of group are counted by formula: distinct values, a bound on a sum
//! and a chain of comparisons. Any other group is counted by trying every combination
//! of values of its variables. The counts are in floating point, exact up to 2^53.

use smallvec::SmallVec;

use crate::budget::Budget;
use crate::dist;
use crate::model::{BinaryOperator, Expr, Model, Node, UnaryOperator};
use crate::narrow::{Group, Narrowed};
use crate::set::Set;

/// The most steps of the table of a sum.
const SUM_STEPS: u64 = 1 << 22;

/// The number of solutions of `group` in `narrowed`, `left` being how many
/// combinations of values may still be tried. `None`: that is too few, and the group
/// has none of the shapes.
pub(crate) fn group(
    model: &Model,
    narrowed: &Narrowed,
    group: &Group,
    left: &mut u64,
    buffer: &mut Vec<Option<u64>>,
) -> Option<f64> {
    let values = |variable: Expr| &narrowed.domain(variable).values;
    if group.unsettled.is_empty() {
        let counts = group.variables.iter().map(|&v| values(v).count() as f64);
        return Some(counts.product());
    }
    let shaped = match group.unsettled[..] {
        [only] => match model.node(only) {
            Node::Unique(operands) => distinct(narrowed, group, operands),
            _ => bounded_sum(model, narrowed, only)
                .and_then(|(of, bounds)| sum(model, narrowed, group, of, bounds))
                .or_else(|| chain(model, narrowed, group)),
        },
        _ => chain(model, narrowed, group),
    };
    if shaped.is_some() {
        return shaped;
    }
    let size = dist::combinations(narrowed, group, *left)?;
    *left -= size;
    let work = &mut Budget::new(u64::MAX);
    let all = (size, u64::MAX);
    let found = dist::solutions(model, narrowed, group, all, buffer, work);
    Some(found as f64)
}

/// Whether a constraint of a group is unchanged by exchanging variables that have
/// the same values: distinct values, or a bound on a sum that each takes part in
/// once.
pub(crate) fn symmetric(model: &Model, narrowed: &Narrowed, group: &Group, only: Expr) -> bool {
    let whole = |operands: &[Expr]| {
        let mut seen: SmallVec<[Expr; 16]> = SmallVec::new();
        for &operand in operands {
            match term(model, group, operand) {
                Some(variable) if !seen.contains(&variable) => seen.push(variable),
                Some(_) => return false,
                None => {
                    if narrowed.domain(operand).values.as_single().is_none() {
                        return false;
                    }
                }
            }
        }
        seen.len() == group.variables.len()
    };
    match model.node(only) {
        Node::Unique(operands) => operands[..] == group.variables[..],
        _ => bounded_sum(model, narrowed, only).is_some_and(|(sum, _)| match model.node(sum) {
            Node::Sum(operands) => whole(operands),
            _ => false,
        }),
    }
}

/// Distinct values for variables whose sets of values are equal or share none: each
/// set gives the variables that have it its values in turn.
fn distinct(narrowed: &Narrowed, group: &Group, operands: &[Expr]) -> Option<f64> {
    if operands != group.variables {
        return None;
    }
    let mut sets: SmallVec<[(&Set, u128); 4]> = SmallVec::new();
    let mut total = 1.0;
    for &variable in operands {
        let values = &narrowed.domain(variable).values;
        let at = sets.iter().position(|&(set, _)| set == values);
        let at = at.unwrap_or_else(|| {
            sets.push((values, 0));
            sets.len() - 1
        });
        total *= values.count().saturating_sub(sets[at].1) as f64;
        sets[at].1 += 1;
    }
    let apart = |(number, &(set, _)): (usize, &(&Set, u128))| {
        let later = &sets[number + 1..];
        later.iter().all(|&(other, _)| {
            (set.ranges().iter()).all(|a| {
                let meets = |b: &crate::set::Range| a.low <= b.high && b.low <= a.high;
                !other.ranges().iter().any(meets)
            })
        })
    };
    sets.iter().enumerate().all(apart).then_some(total)
}

/// The variable that `operand` of a sum is, or extends with zeros.
fn term(model: &Model, group: &Group, operand: Expr) -> Option<Expr> {
    let variable = match *model.node(operand) {
        Node::Unary {
            operator: UnaryOperator::ZeroExtend,
            operand,
        } => operand,
        _ => operand,
    };
    group.variables.contains(&variable).then_some(variable)
}

/// The sum that `expr` bounds, and the least and largest total it allows: `expr` is
/// the sum, or compares it with a number.
fn bounded_sum(model: &Model, narrowed: &Narrowed, expr: Expr) -> Option<(Expr, (u64, u64))> {
    let is_sum = |e: Expr| matches!(model.node(e), Node::Sum(_));
    let max = |e: Expr| model.width(e).max_value();
    match *model.node(expr) {
        Node::Sum(_) => Some((expr, (0, max(expr)))),
        Node::Binary {
            operator: BinaryOperator::Less,
            left,
            right,
        } => {
            let holds = narrowed.decided(expr).flatten()? == 1;
            let number = |e: Expr| narrowed.domain(e).values.as_single();
            if is_sum(left) {
                let bound = number(right)?;
                let bounds = if holds {
                    (0, bound.checked_sub(1)?)
                } else {
                    (bound, max(left))
                };
                Some((left, bounds))
            } else if is_sum(right) {
                let bound = number(left)?;
                let bounds = if holds {
                    (bound.checked_add(1)?, max(right))
                } else {
                    (0, bound)
                };
                Some((right, bounds))
            } else {
                None
            }
        }
        _ => None,
    }
}

/// A bound on a sum of variables that does not wrap: the number of ways to each
/// total, one variable after another.
fn sum(
    model: &Model,
    narrowed: &Narrowed,
    group: &Group,
    sum: Expr,
    (least_total, most_total): (u64, u64),
) -> Option<f64> {
    let Node::Sum(operands) = model.node(sum) else {
        return None;
    };
    let mut fixed: u128 = 0;
    let mut terms: SmallVec<[&Set; 16]> = SmallVec::new();
    let mut seen: SmallVec<[Expr; 16]> = SmallVec::new();
    for &operand in operands.iter() {
        match term(model, group, operand) {
            Some(variable) if !seen.contains(&variable) => {
                seen.push(variable);
                terms.push(&narrowed.domain(variable).values);
            }
            Some(_) => return None,
            None => fixed += u128::from(narrowed.domain(operand).values.as_single()?),
        }
    }
    if seen.len() != group.variables.len() {
        return None;
    }
    let least = |set: &Set| set.min().map(u128::from);
    let base = fixed + terms.iter().map(|set| least(set)).sum::<Option<u128>>()?;
    let most = fixed
        + (terms.iter())
            .map(|set| set.max().map(u128::from))
            .sum::<Option<u128>>()?;
    // With no total beyond the width, the sum is that of the numbers.
    if most > u128::from(model.width(sum).max_value()) {
        return None;
    }
    let allowed = &narrowed.domain(sum).values;
    let top = u128::from(allowed.max()?.min(most_total)).min(most);
    let Some(top) = top.checked_sub(base) else {
        return Some(0.0);
    };
    let ranges: usize = terms.iter().map(|set| set.ranges().len()).sum();
    let steps = u64::try_from(top + 1).ok()?.checked_mul(ranges as u64)?;
    if steps > SUM_STEPS {
        return None;
    }
    let top = top as usize;
    // For each total above the least, the ways to it.
    let mut ways = vec![0.0; top + 1];
    ways[0] = 1.0;
    let mut below = vec![0.0; top + 2];
    for set in terms {
        let low = set.min().expect("a value");
        for (at, &way) in ways.iter().enumerate() {
            below[at + 1] = below[at] + way;
        }
        for (at, way) in ways.iter_mut().enumerate() {
            *way = (set.ranges().iter())
                .map(|range| {
                    // The totals before this term from which it reaches `at`.
                    let (start, end) = (range.low - low, range.high - low);
                    let to = (at as u64).checked_sub(start).map_or(0, |to| to + 1);
                    let from = (at as u64).saturating_sub(end);
                    let (from, to) = (from as usize, to as usize);
                    below[to.max(from)] - below[from]
                })
                .sum();
        }
    }
    let reached = ways.iter().enumerate();
    let held = reached.filter(|&(at, _)| {
        // At most the largest total, which the width holds.
        let total = (base + at as u128) as u64;
        total >= least_total && total <= most_total && allowed.contains(total)
    });
    Some(held.map(|(_, &way)| way).sum())
}

/// `a < b <= c ...`, unsigned: with each variable less the strict comparisons before
/// it, numbers in order, which are counted over the stretches between the ends of
/// their sets.
fn chain(model: &Model, narrowed: &Narrowed, group: &Group) -> Option<f64> {
    let count = group.variables.len();
    if group.unsettled.len() + 1 != count {
        return None;
    }
    let place = |variable: Expr| group.variables.iter().position(|&v| v == variable);
    // For each variable, the one after it and whether that one is greater.
    let mut next = vec![None; count];
    let mut first = vec![true; count];
    for &expr in &group.unsettled {
        let Node::Binary {
            operator,
            left,
            right,
        } = *model.node(expr)
        else {
            return None;
        };
        if operator != BinaryOperator::Less {
            return None;
        }
        // Either `left < right`, or where that is false `right <= left`.
        let holds = narrowed.decided(expr).flatten()?;
        let strict = holds == 1;
        let (left, right) = if strict { (left, right) } else { (right, left) };
        let (left, right) = (place(left)?, place(right)?);
        if next[left].replace((right, strict)).is_some() || !first[right] {
            return None;
        }
        first[right] = false;
    }
    let mut at = (0..count).find(|&at| first[at])?;
    let mut before: i128 = 0;
    // The ranges of each variable in the order of the chain, moved down.
    let mut sets: Vec<SmallVec<[(i128, i128); 4]>> = Vec::with_capacity(count);
    loop {
        let values = &narrowed.domain(group.variables[at]).values;
        let moved = values.ranges().iter().map(|range| {
            let [start, end] = [range.low, range.high].map(|v| i128::from(v) - before);
            (start, end + 1)
        });
        sets.push(moved.collect());
        let Some((after, strict)) = next[at] else {
            break;
        };
        before += i128::from(strict);
        at = after;
    }
    if sets.len() != count {
        return None;
    }
    let mut ends: Vec<i128> = (sets.iter().flatten())
        .flat_map(|&(start, end)| [start, end])
        .collect();
    ends.sort_unstable();
    ends.dedup();
    // For each number of variables, the ways to place that many so far.
    let mut ways = vec![0.0; count + 1];
    ways[0] = 1.0;
    for stretch in ends.windows(2) {
        let (start, length) = (stretch[0], (stretch[1] - stretch[0]) as f64);
        let allows = |variable: usize| {
            (sets[variable].iter()).any(|&(from, to)| from <= start && start < to)
        };
        // Downwards, so that each sum reads the ways without this stretch.
        for placed in (1..=count).rev() {
            let mut choices = 1.0;
            for here in 1..=placed {
                if !allows(placed - here) {
                    break;
                }
                // The ways to give `here` variables in order values of the stretch.
                choices *= (length + here as f64 - 1.0) / here as f64;
                ways[placed] += ways[placed - here] * choices;
            }
        }
    }
    Some(ways[count])
}

#[cfg(test)]
mod tests;
