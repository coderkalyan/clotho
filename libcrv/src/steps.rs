// SPDX-License-Identifier: MIT

//! Drawing the values of the groups of a component (18.5.9).

use std::collections::BTreeMap;

use smallvec::SmallVec;

use crate::budget::{Budget, DRAW_LIMIT, SPLIT_LIMIT};
use crate::count;
use crate::dist::{self, Pending, Stage, Weighing};
use crate::linked::{self, Choice, Row, Table};
use crate::model::{ConstraintId, DistItem, Expr, Model};
use crate::narrow::Narrowed;
use crate::plan::Plan;
use crate::plan::split::Split;
use crate::plan::weight::{Weight, branches, draw};
use crate::prepare::{GroupPlan, Ready, Scratch};
use crate::random::Choose;
use crate::request::Value;
use crate::rules::Domain;
use crate::width::Width;

/// How drawing a group ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Drawn {
    Done,
    /// The work ran out.
    OutOfWork,
    /// Proved: there is no solution.
    NoSolution,
}

/// The class of a distribution's inputs and its items that weigh, where its
/// condition holds.
type Open = (usize, Vec<(Expr, Weight)>);

/// The most sets of values of inputs and of matched items that are visited to make a
/// table.
const VISITED: u32 = 4096;

/// A table of connected distributions, as it is made.
struct Made<'a> {
    dists: &'a [ConstraintId],
    variables: &'a [Expr],
    /// The random inputs that a table is made over.
    inputs: &'a [Expr],
    /// For each distribution, the number of each set of values of its inputs.
    classes: Vec<BTreeMap<Vec<u64>, usize>>,
    /// The number of each set of classes of all distributions: the valuations of
    /// the rows. Inputs that no distribution reads under it make no difference.
    valuations: BTreeMap<SmallVec<[Option<usize>; 2]>, usize>,
    rows: Vec<Row>,
    /// The component narrowed to each cell, and the plans for it.
    cells: Vec<(Narrowed, Ready)>,
    splitting: Budget,
    /// How many more may be visited.
    left: u32,
}

/// What drawing the groups of a call works on.
pub(crate) struct Drawing<'a, C> {
    pub(crate) model: &'a Model,
    pub(crate) choose: C,
    pub(crate) work: Budget,
    pub(crate) scratch: &'a mut Scratch,
    /// One value per variable of the model, which drawing writes.
    pub(crate) solution: &'a mut [u64],
    /// A distribution whose draw the work ran out for.
    pub(crate) limited: Option<ConstraintId>,
    /// The distributions of the variables being drawn that are under a random
    /// condition.
    pub(crate) guarded: SmallVec<[ConstraintId; 2]>,
    /// While [`independently`](Self::independently) chooses the items of a group:
    /// the component narrowed to those of the last draw that found a solution.
    pub(crate) kept: Option<Option<Narrowed>>,
}

impl<C: Choose> Drawing<'_, C> {
    /// Writes into the solution values for the variables of a prepared component.
    pub(crate) fn component(&mut self, open: &Ready) -> Drawn {
        for &(number, value) in &open.decided {
            self.solution[number] = value;
        }
        // The solutions are the combinations of one solution of each group, so
        // drawing each group on its own keeps the distribution.
        for plan in &open.groups {
            let drawn = match plan {
                GroupPlan::Plain(plan) => self.planned(plan),
                GroupPlan::Split(split) => self.split_draw(split),
            };
            if drawn != Drawn::Done {
                return drawn;
            }
        }
        for pending in &open.dists {
            let drawn = self.distributed(pending);
            if drawn == Drawn::OutOfWork {
                let constraint = pending.dists[0].constraint;
                self.limited.get_or_insert(constraint);
            }
            if drawn != Drawn::Done {
                return drawn;
            }
        }
        Drawn::Done
    }

    /// The draw of the variables of a cluster of distributions.
    fn distributed(&mut self, pending: &Pending) -> Drawn {
        // Those under a condition that the draw may come to decide.
        let model = self.model;
        self.guarded = pending
            .dists
            .iter()
            .map(|weighing| weighing.constraint)
            .filter(|&constraint| {
                let dist = model.dist(constraint).expect("a distribution");
                dist.guard
                    .is_some_and(|guard| self.scratch.states[guard.index()] == Value::Random)
            })
            .collect();
        // A table over all of them where their random inputs take few values, and else
        // the inputs are drawn first, in the order in which they read each other.
        if pending.first.is_none() && !pending.independent.is_empty() {
            return self.independently(pending);
        }
        if pending.first.is_none()
            && pending.dists.len() > 1
            && let Some(drawn) = self.alike(pending)
        {
            return drawn;
        }
        if pending.dists.len() > 1 {
            let ids: SmallVec<[ConstraintId; 2]> = pending
                .dists
                .iter()
                .map(|weighing| weighing.constraint)
                .collect();
            if pending.first.is_none() || self.inputs(&pending.narrowed, &ids).is_some() {
                return self.linked(&pending.narrowed, &ids, &pending.variables, false);
            }
        }
        let Some(first) = &pending.first else {
            return self.weighed(&pending.narrowed, &pending.dists, &pending.variables);
        };
        // Those that can weigh, in the order of their constraints.
        let waiting = |at| first.stages.iter().any(|stage| stage.dists.contains(&at));
        let mut known: SmallVec<[(usize, Weighing); 2]> = pending
            .dists
            .iter()
            .enumerate()
            .filter(|&(at, _)| !waiting(at))
            .map(|(at, weighing)| (at, weighing.clone()))
            .collect();
        let mut narrowed = pending.narrowed.clone();
        for (number, stage) in first.stages.iter().enumerate() {
            let read = known.iter().filter(|(at, _)| stage.read.contains(at));
            let weighing: SmallVec<[Weighing; 2]> =
                read.map(|(_, weighing)| weighing.clone()).collect();
            let drawn = if weighing.is_empty() && number == 0 {
                self.component(&first.ready)
            } else {
                self.weighed(&narrowed, &weighing, &pending.variables)
            };
            if drawn != Drawn::Done {
                return drawn;
            }
            narrowed = match self.stage(pending, stage, &narrowed, &mut known) {
                Some(narrowed) => narrowed,
                None => return Drawn::OutOfWork,
            };
        }
        // With no condition holding, there is nothing to weigh and the last draw is
        // the call's.
        if known.is_empty() {
            return Drawn::Done;
        }
        let weighing: SmallVec<[Weighing; 2]> =
            known.into_iter().map(|(_, weighing)| weighing).collect();
        self.weighed(&narrowed, &weighing, &pending.variables)
    }

    /// The draw with distributions in groups that read no bits in common, as those
    /// on the bits of a vector: each group chooses its items, then the variables are
    /// drawn under all of them at once. Which solutions a group has on its bits does
    /// not depend on the others, so its items have the probabilities that they have
    /// on their own, and the draw under them is uniform.
    fn independently(&mut self, pending: &Pending) -> Drawn {
        let mut narrowed = pending.narrowed.clone();
        for group in &pending.independent {
            self.kept = Some(None);
            let drawn = match group[..] {
                [only] => self.weigh(&narrowed, &pending.dists[only], &pending.variables),
                _ => {
                    let ids: SmallVec<[ConstraintId; 2]> = group
                        .iter()
                        .map(|&at| pending.dists[at].constraint)
                        .collect();
                    self.linked(&narrowed, &ids, &pending.variables, false)
                }
            };
            let kept = self.kept.take().flatten();
            match (drawn, kept) {
                (Drawn::Done, Some(kept)) => narrowed = kept,
                (drawn, _) => return drawn,
            }
        }
        let mut splitting = Budget::new(SPLIT_LIMIT);
        match self.proved(&narrowed, &pending.variables, &mut splitting) {
            Some(ready) => self.component(&ready),
            None => Drawn::OutOfWork,
        }
    }

    /// The draw of `variables` with these distributions weighing.
    fn weighed(&mut self, narrowed: &Narrowed, dists: &[Weighing], variables: &[Expr]) -> Drawn {
        match dists {
            [] => {
                let mut splitting = Budget::new(SPLIT_LIMIT);
                match self.proved(narrowed, variables, &mut splitting) {
                    Some(ready) => self.component(&ready),
                    None => Drawn::OutOfWork,
                }
            }
            [only] => self.weigh(narrowed, only, variables),
            _ => {
                let ids: SmallVec<[ConstraintId; 2]> =
                    dists.iter().map(|weighing| weighing.constraint).collect();
                self.linked(narrowed, &ids, variables, true)
            }
        }
    }

    /// Takes from the solution just drawn what the distributions of `stage` read:
    /// adds those whose condition holds to `known`, and gives `narrowed` with what
    /// they read fixed. `None`: the limit of work ran out.
    fn stage(
        &mut self,
        pending: &Pending,
        stage: &Stage,
        narrowed: &Narrowed,
        known: &mut SmallVec<[(usize, Weighing); 2]>,
    ) -> Option<Narrowed> {
        let buffer = &mut self.scratch.buffer;
        stage.evaluate(self.model, &self.scratch.states, self.solution, buffer);
        let value = |expr: Expr| match self.scratch.states[expr.index()] {
            Value::Known(value) => value,
            _ => self.scratch.buffer[expr.index()].expect("a solution defines it"),
        };
        let mut drawn: SmallVec<[(Expr, u64); 8]> = SmallVec::new();
        for &(at, ref weighing) in known.iter() {
            if stage.read.contains(&at) {
                let dist = self
                    .model
                    .dist(weighing.constraint)
                    .expect("a distribution");
                drawn.push((dist.expr, value(dist.expr)));
            }
        }
        for &at in &stage.dists {
            let constraint = pending.dists[at].constraint;
            let dist = self.model.dist(constraint).expect("a distribution");
            let random = |input: &Expr| stage.cone.contains(input);
            if let Some(guard) = dist.guard.filter(|&guard| value(guard) == 0) {
                if random(&guard) {
                    drawn.push((guard, 0));
                }
                continue;
            }
            drawn.extend(dist.inputs().filter(random).map(|e| (e, value(e))));
            let items = dist::weighted(self.model, dist, value);
            let weighing = Weighing { constraint, items };
            let place = known.partition_point(|&(other, _)| other < at);
            known.insert(place, (at, weighing));
        }
        let mut next = narrowed.clone();
        for (input, value) in drawn {
            let only = Domain::only(self.model.width(input), Some(value));
            // The solution just drawn has these values, so only the limit of work
            // can stop this.
            next = self.fix(&next, input, &only, false)?;
        }
        Some(next)
    }

    /// The draw with one distribution: an item, then a value of the expression in it,
    /// then the rest. A value is given up only where there is proof that no solution
    /// has it, and an item when it has none left.
    fn weigh(&mut self, narrowed: &Narrowed, weighing: &Weighing, variables: &[Expr]) -> Drawn {
        let weighed = &weighing.items;
        let mut items: SmallVec<[(usize, Weight); 8]> = weighed
            .iter()
            .map(|&(_, weight)| weight)
            .enumerate()
            .collect();
        // One share of splitting for all that is tried.
        let mut splitting = Budget::new(SPLIT_LIMIT);
        let holds = Domain::only(Width::BOOLEAN, Some(1));
        // Whether an item turned out to have no solution. Until then the limit of
        // work stops nothing, as it does not stop a first try.
        let mut failed = false;
        loop {
            let (branches, _) = branches(items.iter().copied());
            if branches.is_empty() {
                return Drawn::NoSolution;
            }
            let item = draw(&branches, &mut self.choose);
            let matches = weighed[item].0;
            let matched = self.fix(narrowed, matches, &holds, failed);
            if let Some(matched) = matched
                && let Some(ready) = self.proved(&matched, variables, &mut splitting)
            {
                match self.component(&ready) {
                    Drawn::NoSolution => {}
                    drawn => {
                        if let Some(kept) = &mut self.kept {
                            *kept = Some(matched);
                        }
                        return drawn;
                    }
                }
            }
            if failed && self.work.is_spent() {
                return Drawn::OutOfWork;
            }
            failed = true;
            items.retain(|&mut (other, _)| other != item);
        }
    }

    /// The draw with distributions that constraints connect: a row of the table of
    /// the items they can have, then the variables.
    fn linked(
        &mut self,
        narrowed: &Narrowed,
        dists: &[ConstraintId],
        variables: &[Expr],
        staged: bool,
    ) -> Drawn {
        let Some(inputs) = self.inputs(narrowed, dists) else {
            return Drawn::OutOfWork;
        };
        let mut made = Made {
            dists,
            variables,
            inputs: &inputs,
            classes: vec![BTreeMap::new(); dists.len()],
            valuations: BTreeMap::new(),
            rows: Vec::new(),
            cells: Vec::new(),
            splitting: Budget::new(SPLIT_LIMIT),
            left: VISITED,
        };
        if self.valuations(narrowed, 0, &mut made).is_none() {
            return Drawn::OutOfWork;
        }
        let Made {
            mut rows, cells, ..
        } = made;
        // The solutions of the cell of each row, where the table depends on them.
        let mut counts: Option<Vec<f64>> = None;
        // Whether each cell is known to have a solution.
        let mut shown = vec![false; cells.len()];
        let table = loop {
            if rows.is_empty() {
                return Drawn::NoSolution;
            }
            let table = match linked::fit(&rows, counts.as_deref()) {
                // Inputs that were drawn first fix more than their distributions
                // ask, so what looks like a conflict then may be none.
                Table::Fitted(_, true) if staged => return Drawn::OutOfWork,
                Table::Fitted(table, _) => table,
                Table::NeedsCounts => {
                    let mut left = linked::COUNTED;
                    let mut of_cell = vec![None; cells.len()];
                    for row in &rows {
                        if of_cell[row.cell].is_none() {
                            let (narrowed, _) = &cells[row.cell];
                            let count = self.count(narrowed, variables, &mut left);
                            let Some(count) = count else {
                                return Drawn::OutOfWork;
                            };
                            of_cell[row.cell] = Some(count);
                        }
                    }
                    rows.retain(|row| of_cell[row.cell] != Some(0.0));
                    let each = rows.iter().map(|row| of_cell[row.cell].expect("counted"));
                    counts = Some(each.collect());
                    continue;
                }
                Table::NotFound => return Drawn::OutOfWork,
            };
            // A cell that was counted has solutions. Every other that the table gives
            // a part has to be shown to have one, as one without can change what the
            // others get.
            let mut empty = None;
            for row in rows.iter().filter(|_| counts.is_none()) {
                if shown[row.cell] {
                    continue;
                }
                // A few tries. Those of all cells take about the work of one
                // component.
                let quick = DRAW_LIMIT / linked::ROWS as u64 + 4 * narrowed.len() as u64;
                let work = std::mem::replace(&mut self.work, Budget::new(quick));
                let (cell, ready) = &cells[row.cell];
                let mut drawn = self.component(ready);
                self.work = work;
                if drawn != Drawn::Done {
                    // That plan was made with what was left of one share of splitting
                    // for all cells.
                    let mut own = Budget::new(SPLIT_LIMIT);
                    match self.proved(cell, variables, &mut own) {
                        Some(ready) => drawn = self.component(&ready),
                        None => drawn = Drawn::NoSolution,
                    }
                }
                match drawn {
                    Drawn::Done => shown[row.cell] = true,
                    Drawn::NoSolution => {
                        empty = Some(row.cell);
                        break;
                    }
                    Drawn::OutOfWork => return Drawn::OutOfWork,
                }
            }
            match empty {
                Some(empty) => rows.retain(|row| row.cell != empty),
                None => break table,
            }
        };
        let at = self.row(&table);
        let (cell, ready) = &cells[rows[at].cell];
        if let Some(kept) = &mut self.kept {
            *kept = Some(cell.clone());
        }
        // A table fitted again after a choice would give the choices other parts, so
        // there is none: whatever stops this ends the call.
        match self.component(ready) {
            Drawn::NoSolution => Drawn::OutOfWork,
            drawn => drawn,
        }
    }

    /// A row of a table, in proportion to its probabilities.
    fn row(&mut self, table: &[f64]) -> usize {
        // Units of 2^-62 of the whole, at least one for what has a part.
        let total: f64 = table.iter().sum();
        let units = table
            .iter()
            .map(|&p| (p / total * (1u64 << 62) as f64).ceil() as u128);
        let mut end = 0;
        let ends: Vec<u128> = units
            .map(|units| {
                end += units;
                end
            })
            .collect();
        let unit = self.choose.below_wide(end);
        ends.partition_point(|&end| end <= unit)
    }

    /// The draw with distributions that are alike, on variables that a constraint
    /// treats alike, as `unique` and a bound on their sum do: how many of them have
    /// each item, then which do, then the variables. So their number can be far
    /// beyond what a table over their items takes. `None`: the distributions are not
    /// of that kind.
    fn alike(&mut self, pending: &Pending) -> Option<Drawn> {
        let model = self.model;
        let (narrowed, variables) = (&pending.narrowed, &pending.variables);
        let first = &pending.dists[0];
        // Each on a variable of its own, with the same items.
        let mut exprs = Vec::with_capacity(pending.dists.len());
        for weighing in &pending.dists {
            let dist = model.dist(weighing.constraint).expect("a distribution");
            let states = &self.scratch.states;
            if dist
                .guard
                .is_some_and(|g| states[g.index()] != Value::Known(1))
            {
                return None;
            }
            let other = model.dist(first.constraint).expect("a distribution");
            let same = |(a, b): (&DistItem, &DistItem)| match (a, b) {
                (
                    &DistItem::Matching { bounds, each, .. },
                    &DistItem::Matching {
                        bounds: theirs,
                        each: per,
                        ..
                    },
                ) => {
                    let value = |e: Expr| states[e.index()];
                    let ends = [bounds.0, bounds.1].map(value);
                    each == per
                        && ends == [theirs.0, theirs.1].map(value)
                        && !ends.contains(&Value::Random)
                }
                (DistItem::Default { .. }, DistItem::Default { .. }) => true,
                _ => false,
            };
            let weights = weighing.items.iter().map(|&(_, weight)| weight);
            // An item has to be the same values of each variable.
            let states = &self.scratch.states;
            let matched = dist
                .matches
                .iter()
                .zip(&other.matches)
                .all(|(&a, &b)| model.same_of(a, b, (dist.expr, other.expr), states));
            if !matched
                || dist.items.len() != other.items.len()
                || !dist.items.iter().zip(&other.items).all(same)
                || !weights.eq(first.items.iter().map(|&(_, weight)| weight))
            {
                return None;
            }
            exprs.push(dist.expr);
        }
        let mut sorted = exprs.clone();
        sorted.sort_unstable_by_key(|e| e.index());
        if sorted != *variables {
            return None;
        }
        // Constraints that treat them alike.
        let (decided, groups) = narrowed.remaining(model, variables);
        let [group] = &groups[..] else {
            return None;
        };
        let values = |v: Expr| &narrowed.domain(v).values;
        // A distribution's own constraint, that its variable is in an item, holds
        // once the item is given.
        let own = |e: &Expr| {
            (model.constraints())
                .any(|(id, root)| root == *e && pending.dists.iter().any(|w| w.constraint == id))
        };
        let mut rest = group.unsettled.iter().filter(|e| !own(e));
        if !decided.is_empty()
            || variables.iter().any(|&v| values(v) != values(variables[0]))
            || !matches!((rest.next(), rest.next()),
                (Some(&only), None) if count::symmetric(model, narrowed, group, only))
        {
            return None;
        }
        let items = first.items.len();
        // Items that share values would have rows share solutions.
        let holds = Domain::only(Width::BOOLEAN, Some(1));
        for one in 0..items {
            let Some(with) = self.fix(narrowed, first.items[one].0, &holds, false) else {
                continue;
            };
            for &(matches, _) in &first.items[one + 1..] {
                if self.fix(&with, matches, &holds, false).is_some() {
                    return None;
                }
            }
        }
        // For each way of dividing the distributions among the items.
        let count = u32::try_from(pending.dists.len()).ok()?;
        let mut numbers: Vec<SmallVec<[u32; 4]>> = vec![SmallVec::new()];
        for item in 0..items {
            numbers = (numbers.iter())
                .flat_map(|row| {
                    let left = count - row.iter().sum::<u32>();
                    let least = if item + 1 == items { left } else { 0 };
                    (least..=left).map(move |here| {
                        let mut row = row.clone();
                        row.push(here);
                        row
                    })
                })
                .take(linked::ROWS + 1)
                .collect();
            if numbers.len() > linked::ROWS {
                return None;
            }
        }
        let mut rows = Vec::new();
        let (mut solutions, mut ways) = (Vec::new(), Vec::new());
        let mut left = linked::COUNTED;
        for number in numbers {
            let labels = (0..items).flat_map(|item| (0..number[item]).map(move |_| item));
            let labels: Vec<usize> = labels.collect();
            let Some(fixed) = self.give(pending, &labels) else {
                continue;
            };
            let Some(found) = self.count(&fixed, variables, &mut left) else {
                return Some(Drawn::OutOfWork);
            };
            if found == 0.0 {
                continue;
            }
            // `count! / (number_0! number_1! ...)`.
            let mut arrangements = 1.0;
            let mut placed = 0.0;
            for &here in &number {
                for k in 1..=here {
                    placed += 1.0;
                    arrangements *= placed / f64::from(k);
                }
            }
            rows.push(number);
            solutions.push(found);
            ways.push(arrangements);
        }
        if rows.is_empty() {
            return Some(Drawn::NoSolution);
        }
        let weights: Vec<f64> = first.items.iter().map(|&(_, w)| w.value()).collect();
        let Table::Fitted(table, _) = linked::fit_alike(&rows, &solutions, &ways, &weights) else {
            return Some(Drawn::OutOfWork);
        };
        let row = &rows[self.row(&table)];
        let mut labels: Vec<usize> = (0..items)
            .flat_map(|item| (0..row[item]).map(move |_| item))
            .collect();
        // Which of them have each item: every arrangement is as likely.
        for at in (1..labels.len()).rev() {
            let other = self.choose.below(at as u128 + 1) as usize;
            labels.swap(at, other);
        }
        let mut splitting = Budget::new(SPLIT_LIMIT);
        let ready = self
            .give(pending, &labels)
            .and_then(|fixed| self.proved(&fixed, variables, &mut splitting));
        Some(match ready.map(|ready| self.component(&ready)) {
            // The row has solutions, and so does each arrangement of it.
            Some(Drawn::NoSolution) | None => Drawn::OutOfWork,
            Some(drawn) => drawn,
        })
    }

    /// The component with the distributions of `pending` having the items that
    /// `labels` lists, one each; `None` if that has no solution.
    fn give(&mut self, pending: &Pending, labels: &[usize]) -> Option<Narrowed> {
        let holds = Domain::only(Width::BOOLEAN, Some(1));
        let mut narrowed = pending.narrowed.clone();
        for (weighing, &item) in pending.dists.iter().zip(labels) {
            narrowed = self.fix(&narrowed, weighing.items[item].0, &holds, false)?;
        }
        Some(narrowed)
    }

    /// The conditions, weights and bounds of `dists` that are random in `narrowed`
    /// and not decided, if they do not take too many combinations of values.
    fn inputs(&self, narrowed: &Narrowed, dists: &[ConstraintId]) -> Option<Vec<Expr>> {
        let mut inputs: Vec<Expr> = (dists.iter())
            .flat_map(|&id| self.model.dist(id).expect("a distribution").inputs())
            .filter(|&input| {
                self.scratch.states[input.index()] == Value::Random
                    && narrowed.decided(input).is_none()
            })
            .collect();
        inputs.sort_unstable_by_key(|input| input.index());
        inputs.dedup();
        inputs.iter().try_fold(1u64, |size, &input| {
            let count = u64::try_from(narrowed.domain(input).values.count()).ok()?;
            size.checked_mul(count)
                .filter(|&size| size <= linked::VALUATIONS)
        })?;
        Some(inputs)
    }

    /// Adds to `made` the cells of each set of values of the inputs from the one at
    /// `next`, `narrowed` having those before it. `None`: the table is too large.
    fn valuations(&mut self, narrowed: &Narrowed, next: usize, made: &mut Made) -> Option<()> {
        made.left = made.left.checked_sub(1)?;
        if let Some(&input) = made.inputs.get(next) {
            let width = self.model.width(input);
            let values = narrowed.domain(input).values.clone();
            // At most `VALUATIONS`, as the product of all of them is.
            for number in 0..values.count() as u64 {
                let only = Domain::only(width, Some(values.nth(number)));
                if let Some(fixed) = self.fix(narrowed, input, &only, false) {
                    self.valuations(&fixed, next + 1, made)?;
                }
            }
            return Some(());
        }
        let states = &self.scratch.states;
        let value = |expr: Expr| match states[expr.index()] {
            Value::Known(value) => value,
            _ => narrowed
                .decided(expr)
                .flatten()
                .expect("an input has its value"),
        };
        let mut open: Vec<Option<Open>> = Vec::new();
        for (at, &id) in made.dists.iter().enumerate() {
            let dist = self.model.dist(id).expect("a distribution");
            if dist.guard.is_some_and(|guard| value(guard) == 0) {
                open.push(None);
                continue;
            }
            let items = dist::weighted(self.model, dist, value);
            if items.is_empty() {
                return Some(());
            }
            let inputs: Vec<u64> = (dist.inputs())
                .filter(|input| states[input.index()] == Value::Random)
                .map(value)
                .collect();
            let next = made.classes[at].len();
            let class = *made.classes[at].entry(inputs).or_insert(next);
            open.push(Some((class, items)));
        }
        let classes = (open.iter())
            .map(|open| open.as_ref().map(|&(class, _)| class))
            .collect();
        let next = made.valuations.len();
        let valuation = *made.valuations.entry(classes).or_insert(next);
        let mut matched = vec![SmallVec::new(); open.len()];
        self.cells(narrowed, valuation, (0, 0), &open, &mut matched, made)
    }

    /// Adds the cells of one set of values of the inputs, of `valuation`, deciding for each item from
    /// `(dist, item)` on whether it is matched, `matched` having those that are.
    fn cells(
        &mut self,
        narrowed: &Narrowed,
        valuation: usize,
        (dist, item): (usize, usize),
        open: &[Option<Open>],
        matched: &mut [SmallVec<[usize; 2]>],
        made: &mut Made,
    ) -> Option<()> {
        made.left = made.left.checked_sub(1)?;
        let Some(at) = open.get(dist) else {
            let Some(ready) = self.proved(narrowed, made.variables, &mut made.splitting) else {
                return Some(());
            };
            // A row for each way of taking one matched item of each distribution.
            let mut rows = vec![SmallVec::<[Option<Choice>; 2]>::new()];
            for (dist, open) in open.iter().enumerate() {
                let choices: SmallVec<[Option<Choice>; 2]> = match open {
                    Some((class, items)) => (matched[dist].iter())
                        .map(|&item: &usize| {
                            Some(Choice {
                                class: *class,
                                item,
                                weight: items[item].1.value(),
                            })
                        })
                        .collect(),
                    None => SmallVec::from_slice(&[None]),
                };
                if rows.len() * choices.len() > linked::ROWS {
                    return None;
                }
                rows = (rows.iter())
                    .flat_map(|row| {
                        choices.iter().map(move |&choice| {
                            let mut row = row.clone();
                            row.push(choice);
                            row
                        })
                    })
                    .collect();
            }
            if made.rows.len() + rows.len() > linked::ROWS {
                return None;
            }
            let cell = made.cells.len();
            made.rows.extend(rows.into_iter().map(|choices| Row {
                valuation,
                cell,
                choices,
            }));
            made.cells.push((narrowed.clone(), ready));
            return Some(());
        };
        let items = at.as_ref().map_or(&[][..], |(_, items)| items);
        let Some(&(matches, _)) = items.get(item) else {
            if at.is_some() && matched[dist].is_empty() {
                return Some(());
            }
            return self.cells(narrowed, valuation, (dist + 1, 0), open, matched, made);
        };
        for holds in [1, 0] {
            let only = Domain::only(Width::BOOLEAN, Some(holds));
            if let Some(fixed) = self.fix(narrowed, matches, &only, false) {
                if holds == 1 {
                    matched[dist].push(item);
                }
                self.cells(&fixed, valuation, (dist, item + 1), open, matched, made)?;
                if holds == 1 {
                    matched[dist].pop();
                }
            }
        }
        Some(())
    }

    /// The number of solutions for `variables` in `narrowed`, `left` being how many
    /// combinations of values may still be tried. `None`: that is too few.
    fn count(&mut self, narrowed: &Narrowed, variables: &[Expr], left: &mut u64) -> Option<f64> {
        let (_, groups) = narrowed.remaining(self.model, variables);
        let mut total = 1.0;
        for group in &groups {
            let buffer = &mut self.scratch.buffer;
            total *= count::group(self.model, narrowed, group, left, buffer)?;
        }
        Some(total)
    }

    /// The plans for `variables` in `narrowed`; `None` if there is proof that it has
    /// no solution.
    fn proved(
        &mut self,
        narrowed: &Narrowed,
        variables: &[Expr],
        splitting: &mut Budget,
    ) -> Option<Ready> {
        let buffer = &mut self.scratch.buffer;
        if dist::refuted(self.model, narrowed, variables, buffer, &mut self.work) {
            return None;
        }
        Ready::of(self.model, narrowed, variables, splitting, self.scratch)
    }

    /// `narrowed` with `expr` required to be in `allowed`; `None` if that has no
    /// solution. The work counts against the component's limit if `counted`; until
    /// something has failed, narrowing has a limit of its own, as that of preparing
    /// the component has.
    fn fix(
        &mut self,
        narrowed: &Narrowed,
        expr: Expr,
        allowed: &Domain,
        counted: bool,
    ) -> Option<Narrowed> {
        let mut own = Budget::new(DRAW_LIMIT);
        let work = if counted {
            // Copying the domains takes time in proportion to them.
            self.work.spend(narrowed.len() as u64);
            &mut self.work
        } else {
            &mut own
        };
        let mut next = narrowed.clone();
        next.require(self.model, expr, allowed, work)?;
        // A condition of a distribution that this decides brings with it that the
        // expression matches an item, which narrowing does not turn into a set of
        // values.
        for &constraint in &self.guarded {
            let dist = self.model.dist(constraint).expect("a distribution");
            let guard = dist.guard.expect("a condition");
            if narrowed.decided(guard) != Some(Some(1)) && next.decided(guard) == Some(Some(1)) {
                dist::require_some_item(self.model, dist, &mut next, work)?;
            }
        }
        Some(next)
    }

    /// The draw of one group in one step, with its plan.
    fn planned(&mut self, plan: &Plan) -> Drawn {
        loop {
            let found = plan.attempt(self.model, &mut self.scratch.buffer, &mut self.choose);
            self.work.spend(plan.cost());
            if found {
                break;
            }
            // Only after a miss, so a try that cannot miss is always made.
            if self.work.is_spent() {
                return Drawn::OutOfWork;
            }
        }
        plan.write(self.model, &self.scratch.buffer, self.solution);
        Drawn::Done
    }

    /// The draw of one group with its split.
    fn split_draw(&mut self, split: &Split) -> Drawn {
        loop {
            let found = split.attempt(
                self.model,
                &mut self.scratch.buffer,
                &mut self.choose,
                self.solution,
                &mut self.work,
            );
            if found.is_ok() {
                return Drawn::Done;
            }
            if self.work.is_spent() {
                return Drawn::OutOfWork;
            }
        }
    }
}
