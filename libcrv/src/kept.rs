// SPDX-License-Identifier: MIT

//! What one solve of a `randomize()` call keeps for the later ones (18.5.7.1): for a
//! distribution the item chosen and the inputs that it was chosen with, for a variable
//! its value. A later solve requires all of it, so that the call has the
//! probabilities of one solve, and gives it up where there is no solution with it.

use std::collections::BTreeMap;

use smallvec::SmallVec;

use crate::model::{ConstraintId, Model};
use crate::prepare::Component;

/// What is kept for a distribution.
#[derive(Clone, Debug)]
pub(crate) enum Carried {
    /// Its condition was random, and came to 0.
    Off,
    /// An item was chosen, with the values that these had where they were random.
    Item {
        item: usize,
        /// The condition.
        guard: Option<u64>,
        /// The weights and bounds, each by its position among those of the items.
        numbers: Numbers,
    },
}

/// The random weights and bounds of a distribution, each with its position among
/// [`Distribution::numbers`](crate::model::Distribution::numbers), and its value.
pub(crate) type Numbers = SmallVec<[(usize, u64); 2]>;

/// What is kept, by the numbers of constraints and variables of one solve.
#[derive(Clone, Debug, Default)]
pub(crate) struct Kept {
    /// By constraint: ascending in what a solve is given to require.
    pub(crate) dists: Vec<(ConstraintId, Carried)>,
    /// By variable, likewise.
    pub(crate) values: Vec<(usize, u64)>,
}

impl Kept {
    pub(crate) fn is_empty(&self) -> bool {
        self.dists.is_empty() && self.values.is_empty()
    }

    /// Puts both lists in the order that the lookups need.
    pub(crate) fn sort(&mut self) {
        self.dists.sort_by_key(|&(id, _)| id.index());
        self.values.sort_unstable();
        self.values.dedup_by_key(|&mut (variable, _)| variable);
    }

    pub(crate) fn dist(&self, constraint: ConstraintId) -> Option<&Carried> {
        let at = self
            .dists
            .binary_search_by_key(&constraint.index(), |(id, _)| id.index());
        at.ok().map(|at| &self.dists[at].1)
    }

    /// The values kept for variables of the component, ascending, in time in
    /// proportion to the component.
    pub(crate) fn values_in<'a>(
        &'a self,
        model: &'a Model,
        component: &'a Component,
    ) -> impl Iterator<Item = (usize, u64)> + 'a {
        let variables = component.numbers(model);
        let variables = variables.filter(|_| !self.values.is_empty());
        variables.filter_map(|variable| {
            let at = self
                .values
                .binary_search_by_key(&variable, |&(each, _)| each);
            at.ok().map(|at| self.values[at])
        })
    }

    /// Whether something is kept for a constraint or a variable of the component.
    pub(crate) fn any_in(&self, model: &Model, component: &Component) -> bool {
        let constraints = component.constraints().iter();
        let has_dist =
            !self.dists.is_empty() && { constraints }.any(|&(id, _)| self.dist(id).is_some());
        has_dist || self.values_in(model, component).next().is_some()
    }

    /// Moves to `dropped` some of what is kept for the component, and tells whether
    /// there was anything: first the values of variables, and only then what is kept
    /// for distributions, as one whose item is given up weighs once more.
    pub(crate) fn give_up(
        &mut self,
        model: &Model,
        component: &Component,
        dropped: &mut Kept,
    ) -> bool {
        let values: Vec<(usize, u64)> = self.values_in(model, component).collect();
        if !values.is_empty() {
            self.values
                .retain(|kept| values.binary_search(kept).is_err());
            dropped.values.extend(values);
            return true;
        }
        let constraints = component.constraints();
        let before = dropped.dists.len();
        let out = self.dists.extract_if(.., |&mut (id, _)| {
            let found = constraints.binary_search_by_key(&id.index(), |(each, _)| each.index());
            found.is_ok()
        });
        dropped.dists.extend(out);
        dropped.dists.len() > before
    }

    /// How much is kept, to [go back](Self::back) to.
    pub(crate) fn mark(&self) -> (usize, usize) {
        (self.dists.len(), self.values.len())
    }

    /// Forgets what has been added since `mark`.
    pub(crate) fn back(&mut self, (dists, values): (usize, usize)) {
        self.dists.truncate(dists);
        self.values.truncate(values);
    }

    /// For parts solved as one joined model: turns what is given by the positions of
    /// variables among those of the parts into what the joined model has, `variables`
    /// giving its variable at each position. Constraints have the same numbers in
    /// both.
    pub(crate) fn join(&mut self, variables: &[usize]) {
        for (variable, _) in &mut self.values {
            *variable = variables[*variable];
        }
        self.sort();
    }

    /// The other way around: what is kept for a variable of the joined model is kept
    /// for every position that has it, so that each part that links to it has it.
    pub(crate) fn split(&mut self, variables: &[usize]) {
        if self.values.is_empty() {
            return;
        }
        let mut joined = std::mem::take(&mut self.values);
        joined.sort_unstable();
        let positions = variables.iter().enumerate();
        self.values = positions
            .filter_map(|(position, variable)| {
                let at = joined.binary_search_by_key(variable, |&(each, _)| each);
                at.ok().map(|at| (position, joined[at].1))
            })
            .collect();
    }
}

/// What the solves of a call have kept, by the key of the part and the number in its
/// model.
#[derive(Debug, Default)]
pub(crate) struct Store {
    dists: BTreeMap<(u64, usize), Carried>,
    values: BTreeMap<(u64, usize), u64>,
}

impl Store {
    /// The keys of the parts that something is stored for, with repeats. A value is
    /// stored for every part that has its variable.
    pub(crate) fn keys(&self) -> impl Iterator<Item = u64> {
        let dists = self.dists.keys().map(|&(key, _)| key);
        dists.chain(self.values.keys().map(|&(key, _)| key))
    }

    /// Adds to `kept` what is stored for the part with this `key`, whose constraints
    /// and variables are numbered from `constraint` and `variable` in the solve.
    pub(crate) fn part(&self, key: u64, constraint: usize, variable: usize, kept: &mut Kept) {
        let own = (key, 0)..=(key, usize::MAX);
        let dists = self.dists.range(own.clone());
        let dists = dists.map(|(&(_, c), carried)| (ConstraintId(constraint + c), carried.clone()));
        kept.dists.extend(dists);
        let values = self.values.range(own);
        let values = values.map(|(&(_, v), &value)| (variable + v, value));
        kept.values.extend(values);
    }

    /// Forgets what a solve has given up and adds what it has chosen. The functions
    /// give the key of the part, and the number in it, of a constraint and of a
    /// variable of the solve.
    pub(crate) fn update(
        &mut self,
        dropped: &Kept,
        chosen: Kept,
        constraint: impl Fn(ConstraintId) -> (u64, usize),
        variable: impl Fn(usize) -> (u64, usize),
    ) {
        for &(id, _) in &dropped.dists {
            self.dists.remove(&constraint(id));
        }
        for &(number, _) in &dropped.values {
            self.values.remove(&variable(number));
        }
        for (id, carried) in chosen.dists {
            self.dists.insert(constraint(id), carried);
        }
        for (number, value) in chosen.values {
            self.values.insert(variable(number), value);
        }
    }
}
