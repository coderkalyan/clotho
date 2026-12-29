// SPDX-License-Identifier: MIT

//! A step for a group in which conditions on one variable, the *selector*, say what
//! others may be: a chain of `if`s over an opcode, a list of `->`.
//!
//! The step draws from a *relaxation* of the group: for each value of the selector,
//! each variable has a set that holds every value it has in a solution with that
//! value of the selector. Only the shapes that are understood narrow the sets;
//! anything else is left to the checks of the try. So the step is right however
//! little is understood, and leaving a restriction out costs only tries.
//!
//! The values of the selector are cut into *segments* in which the sets are the
//! same, so a segment has as many combinations as the product of the sizes of its
//! sets. A try draws a segment in proportion to that, then a value from each set.
//! So every combination of the relaxation, and with that every solution, comes out
//! with probability `1 / U`, `U` their number.
//!
//! Selectors that are a part of a variable, such as `instr[6:0]`, are not
//! understood.

use std::cell::Cell;
use std::cmp::Reverse;
use std::collections::{BTreeMap, BTreeSet};
use std::rc::Rc;

use smallvec::{SmallVec, smallvec};

use super::build::Builder;
use super::weight::{Branch, Weight, branches, draw, product};
use super::{Parts, Plan, count_of, member, smaller, within};
use crate::model::{BinaryOperator, Expr, Model, Node, UnaryOperator};
use crate::narrow::{Group, Narrowed};
use crate::random::Choose;
use crate::set::{Range, Ranges, gaps, overlaps};

/// The most variables tried as the selector: those that conditions test most.
const CANDIDATES: usize = 4;

/// The most operators on the way down into one condition, which bounds the
/// recursion.
const DEPTH: u32 = 128;

/// The most work of reading the constraints with one selector, and then of cutting
/// the segments, in ranges looked at. What is not read within it is left to the
/// checks; a step that is not cut within it is not made.
const WORK: u64 = 1 << 20;

/// The step: the segments of the selector, each with the values of its variables.
#[derive(Debug)]
pub(crate) struct Cases {
    /// The selector and the variables that conditions restrict.
    variables: Vec<Expr>,
    /// For each segment, the values of each variable.
    sets: Vec<Rc<Parts>>,
    branches: SmallVec<[Branch; 2]>,
    /// The combinations of the relaxation.
    total: Weight,
    /// What making it took, in units of work.
    cost: u64,
}

impl Plan {
    /// `plan`, the plan for `group` without a [`Cases`] step, or one with such a
    /// step if its `U` is smaller. `None`: there is no solution.
    pub(super) fn or_cases(
        plan: Plan,
        model: &Model,
        narrowed: &Narrowed,
        group: &Group,
    ) -> Option<Plan> {
        let mut walk = Walk {
            model,
            narrowed,
            group,
            selector: 0,
            work: Cell::new(WORK),
        };
        // What the conditions on each candidate restrict, before anything is set up
        // for a plan: in most groups that is nothing.
        let mut read = Vec::new();
        for selector in walk.candidates() {
            walk.selector = selector;
            walk.work.set(WORK);
            let records = walk.records();
            if !records.is_empty() {
                read.push((selector, records, WORK - walk.work.get()));
            }
        }
        if read.is_empty() {
            return Some(plan);
        }
        let mut builder = Builder::new(model, narrowed, group)?;
        let Some(cases) = Cases::best(walk, read, &builder.choices()) else {
            return Some(plan);
        };
        builder.cases(Rc::new(cases?));
        let (with, _) = builder.finish(true, true)?;
        Some(with.or_smaller(plan, group))
    }
}

impl Cases {
    /// Of the steps of the selectors in `read`, the one whose relaxation is the
    /// smallest part of all combinations of `choices`, the values of each variable
    /// of the group. `None`: no step leaves a combination out. `Some(None)`: there
    /// is no solution.
    fn best(
        mut walk: Walk,
        read: Vec<(usize, Vec<Record>, u64)>,
        choices: &[Parts],
    ) -> Option<Option<Cases>> {
        let mut best = None;
        let mut ratio = (Weight::ONE, Weight::ONE);
        for (selector, records, read) in read {
            walk.selector = selector;
            walk.work.set(WORK);
            let Some((mut cases, slots)) = Cases::cut(&walk, &records, choices) else {
                continue;
            };
            cases.cost += read;
            if cases.total == Weight::default() {
                return Some(None);
            }
            let sizes = slots.iter().map(|&slot| count_of(&choices[slot]));
            let all = product(sizes.map(|size| Weight::ONE.times(size)));
            if smaller((cases.total, all), ratio) {
                ratio = (cases.total, all);
                best = Some(Some(cases));
            }
        }
        best
    }

    /// The step with the selector of `walk` and its `records`, and the positions of
    /// its variables in the group. `None`: cutting takes more work than is left.
    fn cut(walk: &Walk, records: &[Record], choices: &[Parts]) -> Option<(Cases, Vec<usize>)> {
        let selector = walk.selector;
        let mut slots: Vec<usize> = records.iter().map(|record| record.slot).collect();
        slots.push(selector);
        slots.sort_unstable();
        slots.dedup();
        // Where each record starts and stops to hold, in the order of the values of
        // the selector, a stop before a start.
        let mut events = Vec::new();
        for (number, record) in records.iter().enumerate() {
            for range in &record.path {
                events.push((u128::from(range.low), true, number));
                events.push((u128::from(range.high) + 1, false, number));
            }
        }
        events.sort_unstable();
        let mut events = events.into_iter().peekable();
        let base: Vec<Rc<Parts>> = (slots.iter())
            .map(|&slot| Rc::new(choices[slot].clone()))
            .collect();
        // The records that hold, by the position of their variable in `slots`.
        let mut active = vec![BTreeSet::new(); slots.len()];
        let mut sets = Vec::new();
        let mut weights = Vec::new();
        let end = u128::from(walk.most(selector)) + 1;
        let mut from = 0;
        while from < end {
            while let Some((_, starts, number)) = events.next_if(|&(at, ..)| at == from) {
                let slot = slots.binary_search(&records[number].slot);
                let holding = &mut active[slot.expect("a slot")];
                match starts {
                    true => holding.insert(number),
                    false => holding.remove(&number),
                };
            }
            let to = events.peek().map_or(end, |&(at, ..)| at);
            let segment = Range {
                low: from as u64,
                high: (to - 1) as u64,
            };
            from = to;
            let start = sets.len();
            let mut weight = Weight::ONE;
            for (at, &slot) in slots.iter().enumerate() {
                let set = if slot != selector && active[at].is_empty() {
                    walk.spend(1).then(|| Rc::clone(&base[at]))?
                } else {
                    let first: Ranges = match slot == selector {
                        true => smallvec![segment],
                        false => walk.all(slot),
                    };
                    let values = active[at].iter().try_fold(first, |values, &number| {
                        let set = &records[number].set;
                        let spent = walk.spend(values.len() + set.len());
                        spent.then(|| overlaps(&values, set))
                    })?;
                    let set = within(&base[at], &values);
                    walk.spend(values.len() + set.len()).then(|| Rc::new(set))?
                };
                if set.is_empty() {
                    weight = Weight::default();
                    break;
                }
                weight = weight.times(count_of(&set));
                sets.push(set);
            }
            match weight == Weight::default() {
                true => sets.truncate(start),
                false => weights.push(weight),
            }
        }
        let (branches, total) = branches(weights.into_iter().enumerate());
        let cases = Cases {
            variables: (slots.iter())
                .map(|&slot| walk.group.variables[slot])
                .collect(),
            sets,
            branches,
            total,
            cost: WORK - walk.work.get(),
        };
        Some((cases, slots))
    }

    /// The variables that the step writes.
    pub(super) fn variables(&self) -> &[Expr] {
        &self.variables
    }

    pub(super) fn total(&self) -> Weight {
        self.total
    }

    /// The number of combinations, exactly, if it fits.
    #[cfg(test)]
    pub(super) fn count(&self) -> Option<u128> {
        let segments = self.sets.chunks(self.variables.len());
        segments.into_iter().try_fold(0u128, |sum, sets| {
            let product = sets
                .iter()
                .try_fold(1u128, |product, set| product.checked_mul(count_of(set)))?;
            sum.checked_add(product)
        })
    }

    /// What making it took beyond a pass over the group, in units of work.
    pub(super) fn building_cost(&self) -> u64 {
        self.cost / 16
    }

    /// Draws a combination of the relaxation into `buffer`.
    pub(super) fn attempt(&self, buffer: &mut [Option<u64>], choose: &mut impl Choose) {
        let first = draw(&self.branches, choose) * self.variables.len();
        for (&variable, set) in self.variables.iter().zip(&self.sets[first..]) {
            let index = choose.below(count_of(set));
            buffer[variable.index()] = Some(member(set, index));
        }
    }
}

/// That, for the values `path` of the selector, the variable at `slot` of the group
/// has a value of `set` in every solution.
struct Record {
    path: Ranges,
    slot: usize,
    set: Ranges,
}

/// Booleans that have to have the value `want` for the values `path` of the
/// selector.
type Pending = Vec<(Expr, bool, Ranges)>;

/// Reads the constraints of a group with one of its variables as the selector. All
/// sets are sorted, disjoint ranges.
struct Walk<'a> {
    model: &'a Model,
    narrowed: &'a Narrowed,
    group: &'a Group,
    /// The position of the selector in the group.
    selector: usize,
    /// The work left.
    work: Cell<u64>,
}

impl<'a> Walk<'a> {
    /// Takes `units` of work. `false`: not that many are left, and none are after.
    fn spend(&self, units: usize) -> bool {
        let left = self.work.get().checked_sub(units as u64);
        self.work.set(left.unwrap_or(0));
        left.is_some()
    }

    fn most(&self, slot: usize) -> u64 {
        self.model.width(self.group.variables[slot]).max_value()
    }

    fn all(&self, slot: usize) -> Ranges {
        let high = self.most(slot);
        smallvec![Range { low: 0, high }]
    }

    fn not(&self, slot: usize, set: &[Range]) -> Ranges {
        gaps(set, self.most(slot)).collect()
    }

    /// The values from `low` to `high` that the variable at `slot` has, none if a
    /// bound is missing or `low` is above `high`.
    fn span(&self, slot: usize, low: Option<u64>, high: Option<u64>) -> Ranges {
        let most = self.most(slot);
        let range = low.zip(high);
        range
            .filter(|&(low, high)| low <= high && low <= most)
            .map(|(low, high)| Range {
                low,
                high: high.min(most),
            })
            .into_iter()
            .collect()
    }

    /// The position in the group of the variable that `expr` holds, possibly
    /// extended with zeros.
    fn variable(&self, expr: Expr) -> Option<usize> {
        let held = match *self.model.node(expr) {
            Node::Unary {
                operator: UnaryOperator::ZeroExtend,
                operand,
            } => operand,
            _ => expr,
        };
        let variables = &self.group.variables;
        variables
            .binary_search_by_key(&held.index(), |v| v.index())
            .ok()
    }

    /// The value of an expression that has the same one in every solution.
    fn constant(&self, expr: Expr) -> Option<u64> {
        self.narrowed.decided(expr).flatten()
    }

    /// The node of `expr` if it is an operator that the group evaluates, whose
    /// operands can be looked at.
    fn node(&self, expr: Expr) -> Option<&'a Node> {
        let evaluated = &self.group.evaluated;
        let found = evaluated.binary_search_by_key(&expr.index(), |e| e.index());
        found.ok().map(|_| self.model.node(expr))
    }

    /// The values of one variable with which `expr`, a Boolean, is 1, and its
    /// position. They are exact, and `expr` is defined with every value.
    fn test(&self, expr: Expr, depth: u32) -> Option<(usize, Ranges)> {
        if self.model.width(expr).bits() != 1 || depth > DEPTH || !self.spend(1) {
            return None;
        }
        if let Some(slot) = self.variable(expr) {
            return Some((slot, self.span(slot, Some(1), Some(1))));
        }
        match *self.node(expr)? {
            Node::Unary {
                operator: UnaryOperator::Not,
                operand,
            } => {
                let (slot, set) = self.test(operand, depth + 1)?;
                Some((slot, self.not(slot, &set)))
            }
            Node::Inside { value, ref ranges } => {
                let slot = self.variable(value)?;
                Some((slot, overlaps(ranges, &self.all(slot))))
            }
            Node::Binary {
                operator,
                left,
                right,
            } => match conjunction(operator) {
                Some(and) => {
                    let (slot, a) = self.test(left, depth + 1)?;
                    let (other, b) = self.test(right, depth + 1)?;
                    (slot == other).then(|| (slot, combine(and, &a, &b)))
                }
                None => self.comparison(operator, left, right),
            },
            _ => None,
        }
    }

    /// [`test`](Self::test) of a comparison of a variable with a constant.
    fn comparison(
        &self,
        operator: BinaryOperator,
        left: Expr,
        right: Expr,
    ) -> Option<(usize, Ranges)> {
        let with = |v: Expr, c: Expr| Some((self.variable(v)?, v, self.constant(c)?));
        let ((slot, side, c), first) = match with(left, right) {
            Some(found) => (found, true),
            None => (with(right, left)?, false),
        };
        // The values below `c`, or above it where the constant is on the left.
        let beyond = |c: u64| match first {
            true => self.span(slot, Some(0), c.checked_sub(1)),
            false => self.span(slot, c.checked_add(1), Some(u64::MAX)),
        };
        let set = match operator {
            BinaryOperator::Equal => self.span(slot, Some(c), Some(c)),
            BinaryOperator::Less => beyond(c),
            // The signed order is the unsigned order with the top bit flipped. Only
            // of a variable as it is: an extension changes the sign bit.
            BinaryOperator::LessSigned if side == self.group.variables[slot] => {
                let top = self.most(slot) / 2 + 1;
                let flipped = beyond(c ^ top);
                [(top, self.most(slot)), (0, top - 1)]
                    .into_iter()
                    .flat_map(|(low, high)| overlaps(&flipped, &[Range { low, high }]))
                    .map(|range| Range {
                        low: range.low ^ top,
                        high: range.high ^ top,
                    })
                    .collect()
            }
            _ => return None,
        };
        Some((slot, set))
    }

    /// Of the values of the selector, those with which `expr`, a condition, is not
    /// 0 in any solution, and those with which it is 1 in some, or more. So it can
    /// be undefined with the first ones, and with the others only too many are
    /// given.
    fn condition(&self, expr: Expr, depth: u32) -> (Ranges, Ranges) {
        let selector = self.selector;
        let unknown = || (Ranges::new(), self.all(selector));
        let exact = |set: Ranges| (set.clone(), set);
        if let Some(value) = self.constant(expr) {
            let set = if value == 1 {
                self.all(selector)
            } else {
                Ranges::new()
            };
            return exact(set);
        }
        if let Some((slot, set)) = self.test(expr, depth) {
            return if slot == selector {
                exact(set)
            } else {
                unknown()
            };
        }
        if depth > DEPTH || !self.spend(1) {
            return unknown();
        }
        match self.node(expr) {
            Some(&Node::Unary {
                operator: UnaryOperator::Not,
                operand,
            }) => {
                let (sure, possible) = self.condition(operand, depth + 1);
                (self.not(selector, &possible), self.not(selector, &sure))
            }
            Some(&Node::Binary {
                operator,
                left,
                right,
            }) if let Some(and) = conjunction(operator) => {
                let a = self.condition(left, depth + 1);
                let b = self.condition(right, depth + 1);
                (combine(and, &a.0, &b.0), combine(and, &a.1, &b.1))
            }
            _ => unknown(),
        }
    }

    /// The variables that conditions test, the most tested first.
    fn candidates(&self) -> Vec<usize> {
        if self.group.variables.len() < 2 {
            return Vec::new();
        }
        let mut pending = Vec::new();
        for &expr in &self.group.evaluated {
            match *self.model.node(expr) {
                Node::Select { condition, .. } => pending.push(condition),
                Node::Binary {
                    operator: BinaryOperator::LogicalOr,
                    left,
                    right,
                } => pending.extend([left, right]),
                _ => {}
            }
        }
        if pending.is_empty() {
            return Vec::new();
        }
        let mut tested = vec![0usize; self.group.variables.len()];
        while let Some(expr) = pending.pop() {
            if self.constant(expr).is_some() {
                continue;
            }
            if let Some((slot, _)) = self.test(expr, 0) {
                tested[slot] += 1;
                continue;
            }
            if !self.spend(1) {
                break;
            }
            match self.node(expr) {
                Some(&Node::Unary { operand, .. }) => pending.push(operand),
                Some(&Node::Binary {
                    operator,
                    left,
                    right,
                }) if conjunction(operator).is_some() => pending.extend([left, right]),
                _ => {}
            }
        }
        let mut candidates: Vec<usize> = (0..tested.len()).filter(|&s| tested[s] > 0).collect();
        candidates.sort_by_key(|&slot| Reverse(tested[slot]));
        candidates.truncate(CANDIDATES);
        candidates
    }

    /// What the constraints say about the variables for some values of the selector
    /// only. What holds for all of its values is in the sets that narrowing found.
    fn records(&self) -> Vec<Record> {
        let selector = self.selector;
        let mut records = Vec::new();
        let mut pending: Pending = (self.group.unsettled.iter())
            .filter(|&&e| self.model.width(e).bits() == 1)
            .filter_map(|&e| Some((e, self.constant(e)? == 1, self.all(selector))))
            .collect();
        while let Some((expr, want, path)) = pending.pop() {
            if path.is_empty() || !self.spend(path.len()) {
                continue;
            }
            if let Some((slot, set)) = self.test(expr, 0) {
                if path != self.all(selector) {
                    let set = if want { set } else { self.not(slot, &set) };
                    records.push(Record { path, slot, set });
                }
                continue;
            }
            match self.node(expr) {
                Some(&Node::Select {
                    condition,
                    then,
                    otherwise,
                }) => self.arms(&path, [condition, then, otherwise], want, &mut pending),
                Some(&Node::Unary {
                    operator: UnaryOperator::Not,
                    operand,
                }) => pending.push((operand, !want, path)),
                Some(&Node::Binary {
                    operator,
                    left,
                    right,
                }) => {
                    let Some(and) = conjunction(operator) else {
                        continue;
                    };
                    if and == want {
                        pending.push((left, want, path.clone()));
                        pending.push((right, want, path));
                        continue;
                    }
                    // One side has to be `want` where the other cannot give the
                    // result alone.
                    for (side, other) in [(left, right), (right, left)] {
                        let (sure, possible) = self.condition(other, 0);
                        let given = match and {
                            true => sure,
                            false => self.not(selector, &possible),
                        };
                        pending.push((side, want, overlaps(&path, &given)));
                    }
                }
                _ => {}
            }
        }
        records
    }

    /// The arms of a chain of selects that has to be `want`, each for the values of
    /// the selector that surely reach it.
    fn arms(
        &self,
        path: &[Range],
        [mut condition, mut then, mut otherwise]: [Expr; 3],
        want: bool,
        pending: &mut Pending,
    ) {
        // The values that reach the arm at hand, by their low ends, so that taking
        // those of one arm away takes time in proportion to them, not to all that
        // are left.
        let mut left: BTreeMap<u64, u64> = path.iter().map(|r| (r.low, r.high)).collect();
        loop {
            let (sure, possible) = self.condition(condition, 0);
            let taken = sure.iter().flat_map(|&range| parts_in(&left, range));
            pending.push((then, want, taken.collect()));
            possible.iter().for_each(|&range| remove(&mut left, range));
            // An arm that no value reaches can be one that no constraint needs.
            if left.is_empty() {
                return;
            }
            let Some(&Node::Select {
                condition: c,
                then: t,
                otherwise: o,
            }) = self.node(otherwise)
            else {
                break;
            };
            (condition, then, otherwise) = (c, t, o);
        }
        let rest = left.into_iter().map(|(low, high)| Range { low, high });
        pending.push((otherwise, want, rest.collect()));
    }
}

/// Whether `operator` is an and, or an or, of Booleans.
fn conjunction(operator: BinaryOperator) -> Option<bool> {
    match operator {
        BinaryOperator::LogicalAnd | BinaryOperator::And => Some(true),
        BinaryOperator::LogicalOr | BinaryOperator::Or => Some(false),
        _ => None,
    }
}

/// The values in both lists with `and`, else those in either.
fn combine(and: bool, a: &[Range], b: &[Range]) -> Ranges {
    if and {
        return overlaps(a, b);
    }
    let mut all: Vec<Range> = a.iter().chain(b).copied().collect();
    all.sort_unstable_by_key(|range| range.low);
    let mut merged = Ranges::new();
    for range in all {
        match merged.last_mut() {
            Some(last) if range.low <= last.high.saturating_add(1) => {
                last.high = last.high.max(range.high);
            }
            _ => merged.push(range),
        }
    }
    merged
}

/// The parts of the ranges of `set`, by their low ends, that are in `of`.
fn parts_in(set: &BTreeMap<u64, u64>, of: Range) -> impl Iterator<Item = Range> {
    let before = set
        .range(..of.low)
        .next_back()
        .filter(|&(_, &h)| h >= of.low);
    before
        .into_iter()
        .chain(set.range(of.low..=of.high))
        .map(move |(&low, &high)| Range {
            low: low.max(of.low),
            high: high.min(of.high),
        })
}

/// Takes the values of `taken` out of `set`.
fn remove(set: &mut BTreeMap<u64, u64>, taken: Range) {
    let Range { low, high } = taken;
    // The range that starts below `low` and reaches it keeps what is below, and what
    // is above `high`.
    let before = set.range(..low).next_back().filter(|&(_, &h)| h >= low);
    if let Some((&l, &h)) = before {
        set.insert(l, low - 1);
        if h > high {
            set.insert(high + 1, h);
        }
    }
    while let Some((&l, &h)) = set.range(low..=high).next() {
        set.remove(&l);
        if h > high {
            set.insert(high + 1, h);
        }
    }
}
