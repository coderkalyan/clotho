// SPDX-License-Identifier: MIT

//! Drawing the values of a component (18.5.9): group by group, and before that the
//! items of its distributions.

use std::borrow::Cow;

use smallvec::SmallVec;

use crate::budget::{Budget, DRAW_LIMIT, SEARCH_LIMIT, SPLIT_LIMIT};
use crate::dist::{self, Cluster, Stage};
use crate::evaluate::evaluate;
use crate::fallback::{Budgets, Fallback, Sets, Shared, Stuck};
use crate::model::{ConstraintId, Expr, Model, Node};
use crate::narrow::Narrowed;
use crate::plan::Plan;
use crate::plan::number;
use crate::plan::split::Split;
use crate::plan::weight::{Weight, branches, draw};
use crate::prepare::{Component, GroupPlan, Ready, Scratch};
use crate::random::Choose;
use crate::request::{Request, Value};
use crate::rules::Domain;
use crate::soft::SoftOutcome;
use crate::width::Width;

/// Why a component has no values.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Stop {
    /// Proved: there is no solution.
    NoSolution,
    /// Neither a solution nor a proof was found within the limits, which a
    /// [capped](Drawing::capped) draw can end with.
    Undecided,
}

/// What a solve has fixed for a distribution, which a later solve of the call
/// requires.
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

/// What a solve has to require for distributions and what it chooses for them.
#[derive(Clone, Debug, Default)]
pub(crate) struct Choices {
    /// Each constraint with something carried, in the order of the constraints.
    pub(crate) carried: Vec<(ConstraintId, Carried)>,
    /// What this solve fixes for distributions that constraints connect with a size.
    pub(crate) chosen: Vec<(ConstraintId, Carried)>,
    /// The constraints whose carried values have no solution with the rest, so that
    /// the solve has not required them.
    pub(crate) dropped: Vec<ConstraintId>,
    /// The variables that the call keeps the values of.
    pub(crate) sizes: Vec<usize>,
    /// What has become of the soft constraints.
    pub(crate) outcomes: Vec<(ConstraintId, SoftOutcome)>,
}

impl Choices {
    pub(crate) fn carried(&self, constraint: ConstraintId) -> Option<&Carried> {
        let at = self
            .carried
            .binary_search_by_key(&constraint.index(), |(id, _)| id.index());
        at.ok().map(|at| &self.carried[at].1)
    }
}

/// The tries with items chosen independently after which the distributions of a stage
/// have them chosen one after another. Until then the items are as likely as the
/// products of their weights, among those with a solution; one after another they are
/// only roughly so. A try costs a narrowing of the cluster. The number is a tuned
/// limit between the two.
const TUPLES: u32 = 32;

/// The values of the variables of a cluster.
type Values = SmallVec<[u64; 8]>;

/// A distribution that applies, with the items that it can choose and their weights.
type Weighed = (ConstraintId, SmallVec<[(usize, Weight); 8]>);

/// The item drawn for each distribution, by position.
type Picks = SmallVec<[usize; 4]>;

/// How drawing an item of each distribution ended.
enum Picked {
    All,
    /// No solution has them.
    Refuted,
    /// A distribution has no item left beside those picked.
    NoneLeft,
}

/// How choosing items ended.
enum Items {
    /// The cluster is drawn, with these items required in this narrowing.
    Drawn(Narrowed, Picks),
    /// Proved: no items have a solution.
    Refuted,
    /// None with a solution was found within the limits.
    Undecided,
}

/// How drawing a narrowing ended.
enum Attempt {
    Drawn,
    /// Proved: there is no solution with them.
    Refuted,
    /// Neither a solution nor a proof within the limits.
    Undecided,
}

/// What drawing the groups of a call works on.
pub(crate) struct Drawing<'a, C> {
    pub(crate) model: &'a Model,
    pub(crate) choose: C,
    pub(crate) work: Budget,
    pub(crate) scratch: &'a mut Scratch,
    /// One value per variable of the model, which drawing writes.
    pub(crate) solution: &'a mut [u64],
    /// What choosing the items of the component may take: narrowing for them, and
    /// the copies and passes over its narrowing that this takes.
    pub(crate) choosing: Budget,
    /// Set once the result is approximate.
    pub(crate) approximate: Option<Approximate>,
    /// Made when the first group of the call runs out of work: what the groups from
    /// that one on share.
    pub(crate) shared: Option<Box<Shared>>,
    /// The groups of the call that can miss and are still to be drawn.
    pub(crate) waiting: u64,
    pub(crate) choices: &'a mut Choices,
    /// Set while the component drawn may have no solution without narrowing showing
    /// it, as with carried values or soft constraints: the searches are then capped,
    /// and can end without a proof.
    pub(crate) capped: bool,
    pub(crate) trials: Trials,
}

/// What makes a result approximate.
#[derive(Default)]
pub(crate) struct Approximate {
    /// The constraints of the groups that the fallback has drawn, and the soft ones
    /// that are not decided or not drawn as likely as they should be.
    pub(crate) constraints: Vec<ConstraintId>,
    /// The distributions whose weights are only roughly followed, or not at all.
    pub(crate) weights: Vec<ConstraintId>,
}

/// What the tries that choose the soft constraints of one component share.
pub(crate) struct Trials {
    work: Budget,
    shared: Option<Box<Shared>>,
    /// What the tries for an earlier component worked in, which has an element for
    /// every expression of the model: the next to need one takes it, with new limits.
    spare: Option<Box<Shared>>,
}

impl Default for Trials {
    fn default() -> Trials {
        Trials {
            work: Budget::new(DRAW_LIMIT),
            shared: None,
            spare: None,
        }
    }
}

/// How far a [`Drawing`] has come, to [go back](Drawing::back) to.
#[derive(Clone, Copy)]
pub(crate) struct Mark {
    approximate: Option<(usize, usize)>,
    chosen: usize,
    outcomes: usize,
    waiting: u64,
}

impl<C: Choose> Drawing<'_, C> {
    /// Writes into the solution values for the variables of a prepared component,
    /// with the component's budget as `work`.
    pub(crate) fn component(
        &mut self,
        component: &Component,
        request: Request,
        open: &Ready,
    ) -> Result<(), Stop> {
        let model = self.model;
        let component = open.component.as_deref().unwrap_or(component);
        let narrowed = |scratch: &mut Vec<Value>| match &open.narrowed {
            Some(narrowed) => (**narrowed).clone(),
            None => component.narrow_again(model, request, scratch),
        };
        match self.groups(component, open, narrowed, self.capped) {
            Attempt::Drawn => {}
            Attempt::Refuted => return Err(Stop::NoSolution),
            Attempt::Undecided => return Err(Stop::Undecided),
        }
        self.choosing = Budget::new(DRAW_LIMIT);
        // What splitting the groups of items that are tried takes.
        let mut splitting = Budget::new(SPLIT_LIMIT);
        for cluster in &open.clusters {
            self.cluster(component, cluster, &mut splitting)?;
        }
        Ok(())
    }

    /// Gives the component to be drawn next limits of its own on capped searches and
    /// tries: whether these find a solution decides what it keeps, which the other
    /// components must not.
    pub(crate) fn renew_capped(&mut self) {
        let used = self.trials.shared.take();
        self.trials = Trials {
            spare: used.or_else(|| self.trials.spare.take()),
            ..Trials::default()
        };
        if let Some(shared) = &mut self.shared {
            shared.budgets.search = Budget::new(SEARCH_LIMIT);
        }
    }

    pub(crate) fn mark(&self) -> Mark {
        Mark {
            approximate: (self.approximate.as_ref())
                .map(|each| (each.constraints.len(), each.weights.len())),
            chosen: self.choices.chosen.len(),
            outcomes: self.choices.outcomes.len(),
            waiting: self.waiting,
        }
    }

    /// Forgets what a component that could not be drawn has added since `mark`.
    pub(crate) fn back(&mut self, mark: Mark) {
        match mark.approximate {
            Some((constraints, weights)) => {
                if let Some(each) = &mut self.approximate {
                    each.constraints.truncate(constraints);
                    each.weights.truncate(weights);
                }
            }
            None => self.approximate = None,
        }
        self.choices.chosen.truncate(mark.chosen);
        self.choices.outcomes.truncate(mark.outcomes);
        self.waiting = mark.waiting;
    }

    /// [`component`](Self::component) for one with soft constraints, which counts
    /// the narrowing of `open` and its groups, `capped` also where nothing is carried.
    pub(crate) fn draw_soft(
        &mut self,
        component: &Component,
        request: Request,
        open: &Ready,
        capped: bool,
    ) -> Result<(), Stop> {
        self.work.spend(open.work);
        let can_miss = open.of_groups.iter().filter(|&&(_, miss)| miss).count();
        self.waiting += can_miss as u64;
        let was = self.capped;
        self.capped = was || capped;
        let drawn = self.component(component, request, open);
        self.capped = was;
        drawn
    }

    /// Drawing that writes into `solution` and chooses with `choose`, to try what
    /// can be kept. [`into_trials`](Self::into_trials) gives back what it shares
    /// with later tries.
    pub(crate) fn trial<'b, D: Choose>(
        &'b mut self,
        choose: D,
        solution: &'b mut [u64],
        choices: &'b mut Choices,
    ) -> Drawing<'b, D> {
        let trials = std::mem::take(&mut self.trials);
        Drawing {
            model: self.model,
            choose,
            work: trials.work,
            scratch: self.scratch,
            solution,
            approximate: None,
            shared: trials.shared,
            choosing: Budget::default(),
            waiting: 0,
            choices,
            capped: true,
            trials: Trials {
                spare: trials.spare,
                ..Trials::default()
            },
        }
    }

    pub(crate) fn into_trials(self) -> Trials {
        Trials {
            work: self.work,
            shared: self.shared,
            spare: self.trials.spare,
        }
    }

    /// Draws the planned groups of a component, `narrowed` giving the sets that they
    /// were planned from if one of them needs the [fallback](Stuck), which searches
    /// without limit unless `capped`.
    ///
    /// A group whose tries run out of work is drawn by the fallback. From then on the
    /// groups of the call take the work of their tries from what they
    /// [share](Shared).
    fn groups(
        &mut self,
        component: &Component,
        open: &Ready,
        narrowed: impl FnOnce(&mut Vec<Value>) -> Narrowed,
        capped: bool,
    ) -> Attempt {
        for &(number, value) in &open.decided {
            self.solution[number] = value;
        }
        // Made for the first group that needs them.
        let mut narrowed = Some(narrowed);
        let mut sets = None;
        // The solutions are the combinations of one solution of each group, so
        // drawing each group on its own keeps the distribution.
        for (plan, &(first, can_miss)) in open.groups.iter().zip(&open.of_groups) {
            let shares = self.waiting.max(1);
            self.waiting = self.waiting.saturating_sub(u64::from(can_miss));
            let shared = self.shared.is_some();
            if let Some(shared) = &self.shared {
                self.work = shared.budgets.exact.part(shares);
            }
            let drawn = match plan {
                GroupPlan::Plain(plan) => self.planned(plan),
                GroupPlan::Split(split) => self.split_draw(split),
            };
            if let Some(all) = self.shared.as_mut().filter(|_| shared) {
                all.budgets.exact.spend(self.work.used());
            }
            if drawn {
                continue;
            }
            let model = self.model;
            let spare = &mut self.trials.spare;
            let shared = self.shared.get_or_insert_with(|| match spare.take() {
                Some(mut shared) => {
                    shared.budgets = Budgets::new();
                    shared
                }
                None => Box::new(Shared::new(model)),
            });
            let sets = sets.get_or_insert_with(|| {
                let narrowed = narrowed.take().expect("the sets are made once");
                let state = narrowed(&mut shared.scratch.states);
                Sets::new(model, state, component, &mut shared.scratch)
            });
            let mut stuck = Stuck::new(model, sets, first, &mut shared.scratch, capped);
            let outcome = stuck.draw(
                plan,
                shares,
                &mut shared.budgets,
                &mut self.scratch.buffer,
                &mut self.choose,
                self.solution,
            );
            match outcome {
                Fallback::Exact => {}
                Fallback::Solved(constraints) => {
                    let approximate = self.approximate.get_or_insert_default();
                    approximate.constraints.extend(constraints);
                }
                Fallback::NoSolution => return Attempt::Refuted,
                Fallback::Undecided => return Attempt::Undecided,
            }
        }
        Attempt::Drawn
    }

    fn roughly_weighed(&mut self, dists: impl IntoIterator<Item = ConstraintId>) {
        let approximate = self.approximate.get_or_insert_default();
        approximate.weights.extend(dists);
    }

    /// Draws the variables of a cluster in `narrowed`, `capped` if that has items
    /// that may leave no solution.
    fn attempt(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        narrowed: &Narrowed,
        splitting: &mut Budget,
        capped: bool,
    ) -> Attempt {
        self.spend(narrowed.len() as u64);
        let ready = Ready::of(
            self.model,
            narrowed,
            &cluster.variables,
            splitting,
            self.scratch,
        );
        match ready {
            Some(ready) => self.groups(component, &ready, |_| narrowed.clone(), capped),
            None => Attempt::Refuted,
        }
    }

    /// Chooses the items of the distributions of a cluster and draws its variables.
    ///
    /// An item is given up where there is proof that no solution has it with those
    /// chosen before. Where neither that nor a solution is found within the limits,
    /// the call chooses no further, and takes the last solution found, or else one
    /// without the distributions' weights.
    fn cluster(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        splitting: &mut Budget,
    ) -> Result<(), Stop> {
        let start = &cluster.narrowed;
        let mut narrowed = Cow::Borrowed(start);
        // The values of the variables in the last solution found, which satisfies
        // `narrowed`.
        let mut known: Option<Values> = None;
        if !cluster.crossed.is_empty() {
            let crossed = cluster.crossed.iter().copied();
            self.roughly_weighed(crossed);
        }
        for stage in &cluster.stages {
            if known.is_some() && self.choosing.is_spent() {
                return self.last(component, cluster, known, splitting);
            }
            if known.is_none() && !stage.cone.is_empty() {
                self.require_items(cluster, narrowed.to_mut())?;
                // Nothing is chosen yet, so a proof is one about the component.
                match self.attempt(component, cluster, &narrowed, splitting, self.capped) {
                    Attempt::Drawn => known = Some(self.values(cluster)),
                    Attempt::Refuted => return Err(Stop::NoSolution),
                    Attempt::Undecided => return Err(Stop::Undecided),
                }
            }
            let chosen = self.choices.chosen.len();
            if let Some(values) = &known {
                self.restore(cluster, values);
                if !self.fix_inputs(stage, narrowed.to_mut()) {
                    return self.last(component, cluster, known, splitting);
                }
            }
            let applying = self.record(stage);
            let dists = self.weighs(&stage.dists);
            if dists.is_empty() {
                continue;
            }
            let ids: SmallVec<[ConstraintId; 4]> = dists.iter().map(|&(id, _)| id).collect();
            match self.items(component, cluster, &narrowed, dists, splitting) {
                Items::Drawn(next, picked) => {
                    narrowed = Cow::Owned(next);
                    known = Some(self.values(cluster));
                    self.record_items(applying, &picked);
                }
                // Without an earlier choice, that no item is left is a proof.
                Items::Refuted if known.is_none() => return Err(Stop::NoSolution),
                Items::Refuted | Items::Undecided => {
                    // Nothing of this stage is chosen.
                    self.choices.chosen.truncate(chosen);
                    return self.last(component, cluster, known, splitting);
                }
            }
            if stage.circular {
                self.roughly_weighed(ids);
            }
        }
        match known {
            Some(values) => {
                self.restore(cluster, &values);
                Ok(())
            }
            None => self.last(component, cluster, None, splitting),
        }
    }

    /// The call chooses no further. The last solution found stays; without one the
    /// values are drawn with each distribution as membership only.
    fn last(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        known: Option<Values>,
        splitting: &mut Budget,
    ) -> Result<(), Stop> {
        let constraints = cluster.stages.iter().flat_map(|stage| &stage.dists);
        let constraints = constraints.copied();
        self.roughly_weighed(constraints);
        if let Some(values) = known {
            self.restore(cluster, &values);
            return Ok(());
        }
        let mut narrowed = cluster.narrowed.clone();
        self.require_items(cluster, &mut narrowed)?;
        match self.attempt(component, cluster, &narrowed, splitting, self.capped) {
            Attempt::Drawn => Ok(()),
            Attempt::Refuted => Err(Stop::NoSolution),
            Attempt::Undecided => Err(Stop::Undecided),
        }
    }

    /// Adds to what is chosen the distributions of a stage whose random condition
    /// has come to 0, and returns the others with the values of their random inputs,
    /// as [`fix_inputs`](Self::fix_inputs) has evaluated them.
    /// [`record_items`](Self::record_items) adds those with their items.
    fn record(&mut self, stage: &Stage) -> Vec<(ConstraintId, Option<u64>, Numbers)> {
        let mut applying = Vec::new();
        for &id in &stage.dists {
            let dist = self.model.dist(id).expect("a distribution");
            let states = &self.scratch.states;
            let random = |expr: Expr| dist::random(self.model, states, expr);
            let known = |expr: Expr| self.value(expr).expect("a solution defines it");
            let guard = dist.condition().filter(|&guard| random(guard)).map(known);
            if dist.applies(|guard| self.value(guard)) == Some(false) {
                if guard.is_some() {
                    self.choices.chosen.push((id, Carried::Off));
                }
                continue;
            }
            let numbers = (dist.numbers().enumerate())
                .filter(|&(_, number)| random(number))
                .map(|(at, number)| (at, known(number)))
                .collect();
            applying.push((id, guard, numbers));
        }
        applying
    }

    /// Adds what is carried for each distribution that applies in a stage, `picked`
    /// having the items in the same order.
    fn record_items(
        &mut self,
        applying: Vec<(ConstraintId, Option<u64>, Numbers)>,
        picked: &Picks,
    ) {
        for ((id, guard, numbers), &item) in applying.into_iter().zip(picked) {
            let carried = Carried::Item {
                item,
                guard,
                numbers,
            };
            self.choices.chosen.push((id, carried));
        }
    }

    /// Narrows the expression of each distribution of the cluster to what some item
    /// allows, for a draw with the distributions as membership only.
    fn require_items(&mut self, cluster: &Cluster, narrowed: &mut Narrowed) -> Result<(), Stop> {
        let dists = cluster.stages.iter().flat_map(|stage| &stage.dists);
        let states = &self.scratch.states;
        let mut work = Budget::default();
        let found =
            dist::require_some_item(self.model, dists.copied(), states, narrowed, &mut work);
        self.charge(&work);
        found.ok_or(Stop::NoSolution)
    }

    /// Counts what narrowing for items and inputs took toward the component's work.
    fn charge(&mut self, work: &Budget) {
        self.spend(work.used());
        self.work.spend(work.used());
        if let Some(shared) = &mut self.shared {
            shared.budgets.exact.spend(work.used());
        }
    }

    /// Counts `units` toward what choosing items may take. Copies and passes count
    /// only here: toward the component's draw limit they would send the draws after
    /// them to the fallback, which costs more.
    fn spend(&mut self, units: u64) {
        self.choosing.spend(units);
    }

    /// The values that the solution has for the variables of a cluster, and those of
    /// the ones that are not drawn.
    fn values(&self, cluster: &Cluster) -> Values {
        let numbers = cluster.variables.iter().map(|&v| number(self.model, v));
        numbers.map(|number| self.solution[number]).collect()
    }

    fn restore(&mut self, cluster: &Cluster, values: &[u64]) {
        for (&variable, &value) in cluster.variables.iter().zip(values) {
            self.solution[number(self.model, variable)] = value;
        }
    }

    /// Requires what the conditions, weights and bounds of a stage are computed from
    /// to be as they come to in the solution. `false`: narrowing finds no solution with
    /// them, which the solution that they are read from rules out.
    fn fix_inputs(&mut self, stage: &Stage, narrowed: &mut Narrowed) -> bool {
        let model = self.model;
        let states = &self.scratch.states;
        let buffer = &mut self.scratch.buffer;
        for &expr in &stage.cone {
            if let Node::Variable(_) = model.node(expr) {
                buffer[expr.index()] = Some(self.solution[number(model, expr)]);
                continue;
            }
            let operand = |operand: Expr| {
                let value = match states[operand.index()] {
                    Value::Known(value) => Some(value),
                    Value::Error(_) => None,
                    Value::Random => buffer[operand.index()],
                };
                (model.width(operand), value)
            };
            let (node, width) = (model.node(expr), model.width(expr));
            buffer[expr.index()] = evaluate(node, width, self.solution, operand);
        }
        let dists = stage.dists.iter().filter_map(|&id| model.dist(id));
        // The weights and bounds of a distribution that does not apply are not read, so
        // what they are computed from is left to be drawn.
        let inputs = dists.flat_map(|dist| {
            let applies = dist.applies(|guard| match states[guard.index()] {
                Value::Known(value) => Some(value),
                _ => buffer[guard.index()],
            });
            let numbers = dist.numbers().filter(move |_| applies == Some(true));
            dist.condition().into_iter().chain(numbers)
        });
        let required: Vec<(Expr, Domain)> = inputs
            .filter(|&input| dist::random(model, states, input))
            .map(|input| {
                let only = Domain::only(model.width(input), buffer[input.index()]);
                (input, only)
            })
            .collect();
        let required = required.iter().map(|(expr, only)| (*expr, only));
        self.spend(narrowed.len() as u64);
        let mut work = Budget::default();
        let fixed = narrowed.require_each(model, required, &mut work);
        self.charge(&work);
        fixed.is_some()
    }

    /// The value that settling gave an expression that a distribution reads, or else
    /// the one that [`fix_inputs`](Self::fix_inputs) has evaluated; `None` where it
    /// is undefined.
    fn value(&self, expr: Expr) -> Option<u64> {
        match (self.model.node(expr), self.scratch.states[expr.index()]) {
            (&Node::Constant(value), _) | (_, Value::Known(value)) => Some(value),
            _ => self.scratch.buffer[expr.index()],
        }
    }

    /// Those of `dists` that apply, each with the items that have a weight. To be
    /// called before anything else is drawn, as it reads what
    /// [`fix_inputs`](Self::fix_inputs) has evaluated.
    fn weighs(&self, dists: &[ConstraintId]) -> Vec<Weighed> {
        let value = |expr: Expr| self.value(expr).expect("a solution defines it");
        let applies = dists.iter().filter_map(|&id| {
            let dist = self.model.dist(id).expect("a distribution");
            if dist.applies(|guard| Some(value(guard))) != Some(true) {
                return None;
            }
            let items = dist::weighted(self.model, dist, value).into();
            Some((id, items))
        });
        applies.collect()
    }

    /// Chooses an item of each of `dists`, independently by their weights, and draws
    /// the cluster with them.
    fn items(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        narrowed: &Narrowed,
        mut dists: Vec<Weighed>,
        splitting: &mut Budget,
    ) -> Items {
        // An item that narrowing has ruled out needs no draw to be refuted.
        for (id, items) in &mut dists {
            self.drop_ruled_out(*id, items, narrowed);
        }
        // The weights are only roughly met where two choices can depend on each
        // other.
        let several: Vec<ConstraintId> = (dists.iter())
            .filter(|(_, items)| items.len() > 1)
            .map(|&(id, _)| id)
            .collect();
        let product = several.len() > 1
            && dist::depend(self.model, component, &self.scratch.states, &several);
        let mut picked = Picks::new();
        let mut tries = 0;
        let mut first = true;
        loop {
            // The first try is made whatever it costs, so that what a small cluster
            // takes does not depend on what was spent before.
            if !std::mem::take(&mut first) && self.choosing.is_spent() {
                return Items::Undecided;
            }
            // After as many tuples without a solution, one distribution after
            // another, among the items that are left with those before.
            let one_by_one = tries == TUPLES;
            tries += 1;
            picked.clear();
            // A copy of the domains, and a pass over them as the items are required.
            self.spend(2 * narrowed.len() as u64);
            let mut next = narrowed.clone();
            let mut work = Budget::default();
            let found = if one_by_one {
                self.one_by_one(&mut dists, &mut next, &mut picked, &mut work)
            } else {
                self.together(&dists, &mut next, &mut picked, &mut work)
            };
            self.charge(&work);
            match found {
                Picked::All => {}
                // Proved: no solution has this item.
                Picked::Refuted if dists.len() == 1 && !picked.is_empty() => {
                    dists[0].1.retain(|&mut (other, _)| other != picked[0]);
                    tries = 0;
                    continue;
                }
                Picked::Refuted => continue,
                // None is left of the first one, or of a later one beside those
                // picked.
                Picked::NoneLeft if picked.is_empty() => return Items::Refuted,
                Picked::NoneLeft => return Items::Undecided,
            }
            match self.attempt(component, cluster, &next, splitting, true) {
                Attempt::Drawn => {
                    if product {
                        let ids = dists.iter().map(|&(id, _)| id);
                        self.roughly_weighed(ids);
                    }
                    return Items::Drawn(next, picked);
                }
                Attempt::Refuted => {
                    // With one distribution the proof is about its item.
                    if let [(_, items)] = &mut dists[..] {
                        items.retain(|&mut (other, _)| other != picked[0]);
                        tries = 0;
                        continue;
                    }
                }
                Attempt::Undecided => return Items::Undecided,
            }
            if one_by_one {
                return Items::Undecided;
            }
        }
    }

    /// Leaves out of `items`, those of the distribution `id`, the ones whose match
    /// `narrowed` has decided to be other than 1.
    fn drop_ruled_out(
        &self,
        id: ConstraintId,
        items: &mut SmallVec<[(usize, Weight); 8]>,
        narrowed: &Narrowed,
    ) {
        let dist = self.model.dist(id).expect("a distribution");
        let states = &self.scratch.states;
        items.retain(|&mut (item, _)| {
            let matches = dist.matches[item];
            dist::settled(self.model, states, matches).unwrap_or_else(|| {
                narrowed
                    .decided(matches)
                    .is_none_or(|value| value == Some(1))
            })
        });
    }

    /// Draws an item of each of `dists` into `picked`, and requires all of them of
    /// `narrowed` together.
    fn together(
        &mut self,
        dists: &[Weighed],
        narrowed: &mut Narrowed,
        picked: &mut Picks,
        work: &mut Budget,
    ) -> Picked {
        let mut matches = Vec::with_capacity(dists.len());
        for (id, items) in dists {
            let (branches, _) = branches(items.iter().copied());
            if branches.is_empty() {
                return Picked::NoneLeft;
            }
            let item = draw(&branches, &mut self.choose);
            picked.push(item);
            // One that reads no random variable holds, and narrowing has no part.
            let chosen = self.model.dist(*id).expect("a distribution").matches[item];
            if dist::settled(self.model, &self.scratch.states, chosen).is_none() {
                matches.push(chosen);
            }
        }
        let holds = Domain::only(Width::BOOLEAN, Some(1));
        let required = matches.iter().map(|&matches| (matches, &holds));
        match narrowed.require_each(self.model, required, work) {
            Some(()) => Picked::All,
            None => Picked::Refuted,
        }
    }

    /// [`together`](Self::together) one distribution after another, each among the
    /// items that are left with those before, so that each step narrows the whole
    /// cluster.
    fn one_by_one(
        &mut self,
        dists: &mut [Weighed],
        narrowed: &mut Narrowed,
        picked: &mut Picks,
        work: &mut Budget,
    ) -> Picked {
        let holds = Domain::only(Width::BOOLEAN, Some(1));
        for (at, (id, items)) in dists.iter_mut().enumerate() {
            if at > 0 && self.choosing.is_spent() {
                return Picked::Refuted;
            }
            // The items of the first are removed for good, those of a later one only
            // beside those picked.
            let mut own;
            let items = if at == 0 {
                items
            } else {
                own = items.clone();
                &mut own
            };
            self.drop_ruled_out(*id, items, narrowed);
            let dist = self.model.dist(*id).expect("a distribution");
            loop {
                let (branches, _) = branches(items.iter().copied());
                if branches.is_empty() {
                    return Picked::NoneLeft;
                }
                let item = draw(&branches, &mut self.choose);
                self.spend(2 * narrowed.len() as u64);
                let mut next = narrowed.clone();
                let matches = dist.matches[item];
                if dist::settled(self.model, &self.scratch.states, matches).is_some()
                    || next.require(self.model, matches, &holds, work).is_some()
                {
                    *narrowed = next;
                    picked.push(item);
                    break;
                }
                items.retain(|&mut (other, _)| other != item);
            }
        }
        Picked::All
    }

    /// The draw of one group in one step, with its plan. `false`: the work ran out.
    fn planned(&mut self, plan: &Plan) -> bool {
        loop {
            let found = plan.attempt(self.model, &mut self.scratch.buffer, &mut self.choose);
            self.work.spend(plan.cost());
            if found.is_ok() {
                break;
            }
            // Only after a miss, so a try that cannot miss is always made.
            if self.work.is_spent() {
                return false;
            }
        }
        plan.write(self.model, &self.scratch.buffer, self.solution);
        true
    }

    /// The draw of one group with its split.
    fn split_draw(&mut self, split: &Split) -> bool {
        loop {
            let found = split.attempt(
                self.model,
                &mut self.scratch.buffer,
                &mut self.choose,
                self.solution,
                &mut self.work,
            );
            if found.is_ok() {
                return true;
            }
            if self.work.is_spent() {
                return false;
            }
        }
    }
}
