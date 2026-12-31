// SPDX-License-Identifier: MIT

//! Drawing the values of a component (18.5.9): group by group, and the variables
//! that distributions or orderings connect, a [`Cluster`], step by step.
//!
//! A cluster without orderings has one step. With `solve ... before`, each step but
//! the last draws its variables uniformly among the tuples of values with which the
//! rest can be completed, however many ways there are to complete each, and requires
//! the tuple of the later steps. A later step that misses is drawn again alone. A
//! tuple is given up only with proof that the rest has no solution with it; the
//! proofs are narrowing, planning and the fallback's final search.

use std::borrow::Cow;

use smallvec::SmallVec;

use crate::budget::{Budget, DRAW_LIMIT, FIRST_TRIES, SEARCH_LIMIT, SPLIT_LIMIT};
use crate::dist::{self, Cluster};
use crate::evaluate::evaluate;
use crate::fallback::{self, Budgets, Fallback, Sets, Stuck};
use crate::kept::{Carried, Kept, Numbers};
use crate::model::{ConstraintId, Expr, Model, Node};
use crate::narrow::Narrowed;
use crate::plan::Plan;
use crate::plan::number;
use crate::plan::split::Split;
use crate::plan::weight::{Weight, branches, draw};
use crate::prepare::{Component, GroupPlan, Ready, Scratch};
use crate::random::{Choose, RandomSource, SplitMix64, Uniform};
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

/// What a solve keeps and is given to keep, and what becomes of its soft
/// constraints.
#[derive(Clone, Debug, Default)]
pub(crate) struct Choices {
    /// What earlier solves of the call have kept, which this one has to require.
    pub(crate) carried: Kept,
    /// What this solve keeps for the later ones.
    pub(crate) chosen: Kept,
    /// What is carried that has no solution with the rest, so that the solve has not
    /// required it.
    pub(crate) dropped: Kept,
    /// The variables that the call keeps the values of.
    pub(crate) sizes: Vec<usize>,
    /// What has become of the soft constraints.
    pub(crate) outcomes: Vec<(ConstraintId, SoftOutcome)>,
    /// The variables that an earlier solve has chosen as sizes. Orderings count them
    /// as random.
    pub(crate) chosen_sizes: Vec<usize>,
    /// The work of the components of the call above what [each](crate::budget::FREE_WORK)
    /// has free, those of earlier solves included.
    pub(crate) excess: u64,
    /// Set once a component has lost something for being over the limit of the
    /// call.
    pub(crate) past_limit: bool,
    /// The soft constraints left undecided in a component over that limit.
    pub(crate) cut_softs: Vec<ConstraintId>,
}

/// The tries with items chosen independently after which the distributions of a stage
/// have them chosen one after another. Until then the items are as likely as the
/// products of their weights, among those with a solution; one after another they are
/// only roughly so. A try costs a narrowing of the cluster. The number is a tuned
/// limit between the two.
const TUPLES: u32 = 32;

/// The values of the variables of a cluster.
type Values = SmallVec<[u64; 8]>;

/// The tries of each group of the rest after which a step's tuple is given to the
/// final search, which proves or refutes that the rest can be completed.
const TRIES: u32 = 8;

/// The seed of those searches.
const SEED: u64 = 0x5eed_0bef;

/// What the draw of a step's variables has left in the solution.
enum Found {
    /// Their values only: whether the rest of the cluster can be completed with them
    /// is not known.
    Tuple,
    /// Also values of the later variables that go with them, found to show that
    /// there are some.
    Solution,
    /// Also a draw of the later variables, so that the whole is a draw of the
    /// cluster.
    Draw,
}

/// What [`Drawing::in_steps`] holds for the variables of a cluster. Values that are
/// not known to go with each other are in none of these, so that none are ever
/// returned.
enum Held {
    Nothing,
    /// A solution that satisfies all that is required by now, found only to show that
    /// there is one: it has no particular probability.
    Solution(Values),
    /// A draw, with the probabilities of what is chosen so far.
    Draw(Values),
}

/// What a test of whether the rest can be completed has found.
enum Completion {
    /// Proved: it cannot.
    Never,
    /// It can, with a draw of it in the solution.
    Drawn,
    /// It can, with some solution of it there.
    Found,
    /// Neither was shown within the limits.
    Unknown,
}

/// Whether an input of a distribution has one value in all solutions.
#[derive(Clone, Copy, PartialEq)]
enum Answer {
    One,
    Several,
    /// Neither was shown within the limits.
    Unknown,
}

/// What [`Drawing::held_back`] has found about the inputs that it asks about: the value
/// that each has in a first solution, and what is known of it.
struct SeveralValues {
    /// The inputs asked about, ascending, and what they are computed from.
    inputs: Vec<Expr>,
    cone: Vec<Expr>,
    first: Vec<Option<u64>>,
    answers: Vec<Option<Answer>>,
}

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
    pub(crate) shared: Option<Box<Budgets>>,
    /// What the fallback and its search work in, made when first needed.
    pub(crate) stuck: Option<Box<fallback::Scratch>>,
    /// The groups of the call that can miss and are still to be drawn.
    pub(crate) waiting: u64,
    pub(crate) choices: &'a mut Choices,
    /// The [height](crate::order::heights) of each variable, if an ordering counts.
    pub(crate) heights: &'a [u32],
    /// What the searches that test whether a step's tuple can be completed may take
    /// for the component.
    pub(crate) completing: Budget,
    /// Set while the component drawn may have no solution without narrowing showing
    /// it, as with carried values or soft constraints: the searches are then capped,
    /// and can end without a proof.
    pub(crate) capped: bool,
    pub(crate) trials: Trials,
    /// Set while the component drawn is over the [limit](crate::budget::CALL_LIMIT) of the
    /// call: its [optional](Self::optional) draws get no search.
    pub(crate) cut: bool,
    /// Set during such a draw: a group whose [`FIRST_TRIES`] miss is not drawn.
    pub(crate) first_only: bool,
    /// The units of the component's budgets that are done with. What a budget has
    /// spent is added here when it is replaced, so that [`take_work`](Self::take_work)
    /// counts the work of the budgets. A final search without a cap spends from none.
    /// It wraps while what [`charge`](Self::charge) has taken off is still to be
    /// added.
    pub(crate) spent: u64,
    /// What the shared guided draws had spent when they were last counted.
    pub(crate) guided_seen: u64,
    /// Set once a component has lost something for being cut.
    pub(crate) lost: bool,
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
    shared: Option<Box<Budgets>>,
    stuck: Option<Box<fallback::Scratch>>,
    /// As [`Drawing::spent`].
    spent: u64,
}

impl Default for Trials {
    fn default() -> Trials {
        Trials {
            work: Budget::new(DRAW_LIMIT),
            shared: None,
            stuck: None,
            spent: 0,
        }
    }
}

/// How far a [`Drawing`] has come, to [go back](Drawing::back) to.
#[derive(Clone, Copy)]
pub(crate) struct Mark {
    approximate: Option<(usize, usize)>,
    chosen: (usize, usize),
    outcomes: usize,
    waiting: u64,
    lost: bool,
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
        self.new_choosing(Budget::new(DRAW_LIMIT));
        // What splitting the groups of items that are tried takes.
        let mut splitting = Budget::new(SPLIT_LIMIT);
        let drawn = (open.clusters.iter())
            .try_for_each(|cluster| self.cluster(component, cluster, &mut splitting));
        self.count(splitting.used());
        drawn
    }

    pub(crate) fn count(&mut self, units: u64) {
        self.spent = self.spent.wrapping_add(units);
    }

    fn new_work(&mut self, work: Budget) {
        self.count(self.work.used());
        self.work = work;
    }

    fn new_choosing(&mut self, choosing: Budget) {
        self.count(self.choosing.used());
        self.choosing = choosing;
    }

    /// Counts what the guided draws have spent since they were last counted.
    fn count_guided(&mut self) {
        let used = self
            .shared
            .as_ref()
            .map_or(0, |shared| shared.guided.used());
        self.count(used - self.guided_seen);
        self.guided_seen = used;
    }

    /// The work of the component drawn, whose budgets this replaces.
    pub(crate) fn take_work(&mut self) -> u64 {
        self.renew_capped();
        self.new_work(Budget::default());
        self.new_choosing(Budget::default());
        self.count_guided();
        std::mem::take(&mut self.spent)
    }

    /// Runs a draw with weights, orderings or soft constraints, which the component
    /// may lose: over the limit of the call, each group of it gets [`FIRST_TRIES`]
    /// tries and no search.
    pub(crate) fn optional<T>(&mut self, draw: impl FnOnce(&mut Self) -> T) -> T {
        let was = self.first_only;
        self.first_only |= self.cut;
        let result = draw(self);
        self.first_only = was;
        result
    }

    /// Whether a draw may split groups that hit too rarely, which is a search of its
    /// own that a short draw does without.
    pub(crate) fn may_split(&self) -> bool {
        !self.first_only
    }

    /// [`Ready::of`] with the effort of the draw.
    fn ready_of(
        &mut self,
        narrowed: &Narrowed,
        variables: &[Expr],
        splitting: &mut Budget,
    ) -> Option<Ready> {
        let mut none = Budget::new(0);
        let splitting = if self.may_split() {
            splitting
        } else {
            &mut none
        };
        Ready::of(self.model, narrowed, variables, splitting, self.scratch)
    }

    /// Gives the component to be drawn next limits of its own on capped searches and
    /// tries: whether these find a solution decides what it keeps, which the other
    /// components should not, short of the limit of the call.
    pub(crate) fn renew_capped(&mut self) {
        let trials = std::mem::take(&mut self.trials);
        self.count(trials.spent.wrapping_add(trials.work.used()));
        if let Some(shared) = &trials.shared {
            self.count(shared.guided.used() + shared.search.used());
        }
        self.count(self.completing.used());
        self.trials = Trials {
            // The scratch has an element for every expression of the model and no
            // limits.
            stuck: trials.stuck,
            ..Trials::default()
        };
        self.completing = Budget::new(SEARCH_LIMIT);
        if let Some(shared) = &mut self.shared {
            let search = std::mem::replace(&mut shared.search, Budget::new(SEARCH_LIMIT));
            self.spent = self.spent.wrapping_add(search.used());
        }
    }

    pub(crate) fn mark(&self) -> Mark {
        Mark {
            approximate: (self.approximate.as_ref())
                .map(|each| (each.constraints.len(), each.weights.len())),
            chosen: self.choices.chosen.mark(),
            outcomes: self.choices.outcomes.len(),
            waiting: self.waiting,
            lost: self.lost,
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
        self.choices.chosen.back(mark.chosen);
        self.choices.outcomes.truncate(mark.outcomes);
        self.waiting = mark.waiting;
        self.lost = mark.lost;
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
        self.count(open.split);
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
            stuck: trials.stuck,
            choosing: Budget::default(),
            waiting: 0,
            choices,
            heights: &[],
            capped: true,
            completing: Budget::new(SEARCH_LIMIT),
            trials: Trials::default(),
            cut: self.cut,
            first_only: false,
            spent: trials.spent,
            guided_seen: 0,
            lost: false,
        }
    }

    pub(crate) fn into_trials(self) -> Trials {
        let spent = self.spent.wrapping_add(self.choosing.used());
        Trials {
            spent: spent.wrapping_add(self.completing.used()),
            work: self.work,
            shared: self.shared,
            stuck: self.stuck,
        }
    }

    /// Draws the planned groups of a component, `narrowed` giving the sets that they
    /// were planned from if one of them needs the [fallback](Stuck), which searches
    /// without limit unless `capped`.
    ///
    /// A group whose tries run out of work is drawn by the fallback. From then on the
    /// groups of the call take the work of their tries from what they
    /// [share](Budgets).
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
            // A first draw has the group's own tries, few, and nothing shared.
            let shared = self.shared.is_some() && !self.first_only;
            if shared && let Some(shared) = &self.shared {
                let part = shared.exact.part(shares);
                self.new_work(part);
            } else if self.first_only {
                self.new_work(Budget::new(DRAW_LIMIT));
            }
            let drawn = match plan {
                GroupPlan::Plain(plan) => self.planned(plan),
                GroupPlan::Split(split) => self.split_draw(split),
            };
            if let Some(all) = self.shared.as_mut().filter(|_| shared) {
                all.exact.spend(self.work.used());
            }
            if drawn {
                continue;
            }
            if self.first_only {
                return Attempt::Undecided;
            }
            let model = self.model;
            let budgets = self.shared.get_or_insert_default();
            let scratch =
                (self.stuck).get_or_insert_with(|| Box::new(fallback::Scratch::new(model)));
            let sets = sets.get_or_insert_with(|| {
                let narrowed = narrowed.take().expect("the sets are made once");
                let state = narrowed(&mut scratch.states);
                Sets::new(model, state, component, scratch)
            });
            let mut stuck = Stuck::new(model, sets, first, scratch, capped);
            let outcome = stuck.draw(
                plan,
                shares,
                budgets,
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

    /// Draws `variables` in `narrowed`, `capped` if that has items that may leave no
    /// solution.
    fn attempt(
        &mut self,
        component: &Component,
        variables: &[Expr],
        narrowed: &Narrowed,
        splitting: &mut Budget,
        capped: bool,
    ) -> Attempt {
        self.spend(narrowed.len() as u64);
        match self.ready_of(narrowed, variables, splitting) {
            Some(ready) => self.groups(component, &ready, |_| narrowed.clone(), capped),
            None => Attempt::Refuted,
        }
    }

    /// Draws the variables of a cluster: the items of its distributions and its
    /// steps.
    ///
    /// An ordering changes only how likely values are, so where drawing in steps ends
    /// without a solution, which a tuple that no search could judge can make it do,
    /// the cluster is drawn without orderings, with limits of its own, as in a call
    /// that has none. So an ordering never makes a call fail.
    fn cluster(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        splitting: &mut Budget,
    ) -> Result<(), Stop> {
        if cluster.steps.is_empty() {
            return self.in_steps(component, cluster, false, splitting);
        }
        let mark = self.mark();
        // Every search of a draw in steps is capped: one that no limit ends can take
        // minutes over what the orderings have fixed, where a draw without them takes
        // no time.
        let capped = std::mem::replace(&mut self.capped, true);
        let mut own = splitting.clone();
        let drawn = self.optional(|d| d.in_steps(component, cluster, true, &mut own));
        self.capped = capped;
        if drawn.is_ok() {
            *splitting = own;
            return Ok(());
        }
        self.back(mark);
        self.count(own.used() - splitting.used());
        self.new_work(Budget::new(DRAW_LIMIT));
        self.new_choosing(Budget::new(DRAW_LIMIT));
        self.renew_capped();
        // Else the draws take what the ordered ones have left of the shared limits.
        self.count_guided();
        self.shared = None;
        self.guided_seen = 0;
        let constraints = component.constraints().iter().map(|&(id, _)| id);
        let approximate = self.approximate.get_or_insert_default();
        approximate.constraints.extend(constraints);
        self.lost |= self.cut;
        let plain = cluster.unordered(self.model, &self.scratch.states);
        self.in_steps(component, &plain, false, splitting)
    }

    /// Chooses the items of the distributions of a cluster and draws its variables,
    /// with its orderings if `ordered`.
    ///
    /// An item is given up where there is proof that no solution has it with those
    /// chosen before. Where neither that nor a solution is found within the limits,
    /// the call chooses no further, and takes the solution that it [holds](Held), if
    /// it holds one. Without one it draws with each distribution as membership only,
    /// or, with orderings, fails, for the cluster to be drawn without them.
    ///
    /// The distributions of a step are chosen before its tuple is drawn, but for
    /// those that a later step [holds back](Self::held_back). Where the tuple turns
    /// out to settle what such a one reads, the call is approximate.
    fn in_steps(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        ordered: bool,
        splitting: &mut Budget,
    ) -> Result<(), Stop> {
        let model = self.model;
        let start = &cluster.narrowed;
        let mut narrowed = Cow::Borrowed(start);
        let mut held = Held::Nothing;
        // Whether `narrowed` requires something that has been drawn, so that it
        // having no solution is no proof about the component.
        let mut fixed = false;
        if !cluster.crossed.is_empty() {
            let crossed = cluster.crossed.iter().copied();
            self.roughly_weighed(crossed);
        }
        let steps = if ordered { cluster.steps.len() } else { 1 };
        for step in 0..steps {
            // The variables of the later steps, ascending.
            let mut later: Vec<Expr> = match ordered {
                true => cluster.steps[step + 1..].concat(),
                false => Vec::new(),
            };
            later.sort_unstable_by_key(|expr| expr.index());
            // The distributions that the later steps keep from weighing.
            let mut waiting = Vec::new();
            for stage in &cluster.stages {
                if ordered && stage.step != step {
                    continue;
                }
                let (mut dists, mut cone) =
                    (Cow::Borrowed(&stage.dists), Cow::Borrowed(&stage.cone));
                if !later.is_empty() {
                    let wait = self.held_back(
                        component,
                        cluster,
                        &stage.dists,
                        &narrowed,
                        &later,
                        splitting,
                    );
                    if !wait.is_empty() {
                        let mut now = stage.dists.clone();
                        now.retain(|id| !wait.contains(id));
                        cone = Cow::Owned(dist::cone(model, &now, &self.scratch.states));
                        dists = Cow::Owned(now);
                        waiting.extend(wait);
                    }
                }
                if !matches!(held, Held::Nothing) && self.choosing.is_spent() {
                    return self.last(component, cluster, ordered, held, splitting);
                }
                // The inputs take their values from a draw: of the step, where there
                // are later ones, else of everything that is left, which what is
                // held can already be.
                let draws =
                    !cone.is_empty() && (!later.is_empty() || !matches!(held, Held::Draw(_)));
                if draws {
                    self.require_items(cluster, narrowed.to_mut())?;
                    if later.is_empty() {
                        match self.attempt(
                            component,
                            &cluster.variables,
                            &narrowed,
                            splitting,
                            self.capped,
                        ) {
                            Attempt::Drawn => {
                                held = Held::Draw(self.values(&cluster.variables));
                            }
                            Attempt::Refuted if !fixed => return Err(Stop::NoSolution),
                            Attempt::Undecided if matches!(held, Held::Solution(_)) => {
                                return self.last(component, cluster, ordered, held, splitting);
                            }
                            Attempt::Refuted | Attempt::Undecided => return Err(Stop::Undecided),
                        }
                    } else {
                        // The inputs read this step's variables and earlier ones,
                        // which the solution has whatever was found for later ones.
                        let tuple = &cluster.steps[step];
                        let found = self.tuple(component, cluster, tuple, &narrowed, splitting)?;
                        held = self.hold(found, &cluster.variables);
                    }
                } else if let Held::Solution(values) | Held::Draw(values) = &held {
                    self.restore(&cluster.variables, values);
                }
                if draws || !matches!(held, Held::Nothing) {
                    if !self.fix_inputs(&cone, &dists, narrowed.to_mut()) {
                        return self.last(component, cluster, ordered, held, splitting);
                    }
                    fixed |= !cone.is_empty();
                }
                let chosen = self.choices.chosen.dists.len();
                let applying = self.record(&dists);
                let weighed = self.weighs(&dists);
                if weighed.is_empty() {
                    continue;
                }
                let ids: SmallVec<[ConstraintId; 4]> = weighed.iter().map(|&(id, _)| id).collect();
                match self.items(component, cluster, &narrowed, weighed, splitting) {
                    Items::Drawn(next, picked) => {
                        narrowed = Cow::Owned(next);
                        fixed = true;
                        // The draw that shows that the items can be met is one of
                        // everything, whatever the steps.
                        let values = self.values(&cluster.variables);
                        held = match later.is_empty() {
                            true => Held::Draw(values),
                            false => Held::Solution(values),
                        };
                        self.record_items(applying, &picked);
                    }
                    Items::Refuted if !fixed => return Err(Stop::NoSolution),
                    ended @ (Items::Refuted | Items::Undecided) => {
                        // A proof loses nothing for the limit.
                        self.lost |= self.cut && matches!(ended, Items::Undecided);
                        // Nothing of this stage is chosen.
                        self.choices.chosen.dists.truncate(chosen);
                        return self.last(component, cluster, ordered, held, splitting);
                    }
                }
                if stage.circular {
                    self.roughly_weighed(ids);
                }
            }
            if later.is_empty() {
                continue;
            }
            let tuple = &cluster.steps[step];
            let found = self.tuple(component, cluster, tuple, &narrowed, splitting)?;
            let required: Vec<(Expr, Domain)> = self.only(tuple);
            self.require(narrowed.to_mut(), &required)
                .ok_or(Stop::Undecided)?;
            fixed = true;
            self.record_ahead(tuple, &later);
            held = self.hold(found, &cluster.variables);
            for id in waiting {
                let dist = model.dist(id).expect("a distribution");
                let states = &self.scratch.states;
                if !dist::waits(model, dist, states, &narrowed, &later) {
                    self.roughly_weighed([id]);
                }
            }
        }
        // The values of the last step are a draw of it.
        if let Held::Draw(values) = &held {
            self.restore(&cluster.variables, values);
            return Ok(());
        }
        // Distributions of which no stage has drawn anything are only membership.
        if !ordered && matches!(held, Held::Nothing) && !cluster.stages.is_empty() {
            return self.last(component, cluster, ordered, held, splitting);
        }
        match self.attempt(
            component,
            &cluster.variables,
            &narrowed,
            splitting,
            self.capped,
        ) {
            Attempt::Drawn => Ok(()),
            Attempt::Refuted if !fixed => Err(Stop::NoSolution),
            Attempt::Undecided if matches!(held, Held::Solution(_)) => {
                self.last(component, cluster, ordered, held, splitting)
            }
            Attempt::Refuted | Attempt::Undecided => Err(Stop::Undecided),
        }
    }

    /// Those of `dists`, chosen in a step that has the variables `later` after it,
    /// that weigh nothing: a condition, weight or bound of theirs reads one of `later`
    /// and can still take several values in `narrowed`, so the step does not settle it
    /// (18.5.9). Narrowing does not show every value that is fixed, so searches ask
    /// for a second value. Where they neither find one nor prove that there is none,
    /// the distribution is left out and the call is approximate.
    fn held_back(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        dists: &[ConstraintId],
        narrowed: &Narrowed,
        later: &[Expr],
        splitting: &mut Budget,
    ) -> Vec<ConstraintId> {
        let model = self.model;
        let states = &self.scratch.states;
        let dist = |id: ConstraintId| model.dist(id).expect("a distribution");
        let mut waiting: Vec<ConstraintId> = dists.to_vec();
        waiting.retain(|&id| dist::waits(model, dist(id), states, narrowed, later));
        if waiting.is_empty() {
            return waiting;
        }
        let open = |id: ConstraintId| {
            dist(id).inputs().filter(|&input| {
                dist::random(model, states, input) && narrowed.decided(input).is_none()
            })
        };
        let mut inputs: Vec<Expr> = waiting.iter().flat_map(|&id| open(id)).collect();
        inputs.sort_unstable_by_key(|expr| expr.index());
        inputs.dedup();
        let cone = dist::random_below(model, inputs.iter().copied(), states);
        let found: Vec<SmallVec<[usize; 4]>> = (waiting.iter())
            .map(|&id| {
                let position = |input: Expr| {
                    let found = inputs.binary_search_by_key(&input.index(), |v| v.index());
                    found.expect("an open input")
                };
                open(id).map(position).collect()
            })
            .collect();
        // The searches write into the solution.
        let values = self.values(&cluster.variables);
        let mut several = SeveralValues {
            first: Vec::new(),
            answers: vec![None; inputs.len()],
            inputs,
            cone,
        };
        // Without a solution to start from, every one of them waits.
        match self.completes(component, narrowed, &cluster.variables, splitting) {
            Completion::Drawn | Completion::Found => {
                self.evaluate_below(&several.cone);
                several.first = several
                    .inputs
                    .iter()
                    .map(|&input| self.value(input))
                    .collect();
            }
            Completion::Never => {
                self.restore(&cluster.variables, &values);
                return waiting;
            }
            Completion::Unknown => {
                self.restore(&cluster.variables, &values);
                self.roughly_weighed(waiting.iter().copied());
                return waiting;
            }
        }
        let mut kept = Vec::new();
        for (&id, own) in waiting.iter().zip(&found) {
            let mut unknown = false;
            let mut varies = own
                .iter()
                .any(|&at| several.answers[at] == Some(Answer::Several));
            for &at in own {
                if varies {
                    break;
                }
                if several.answers[at].is_none() {
                    self.ask(component, cluster, narrowed, at, &mut several, splitting);
                }
                varies = several.answers[at] == Some(Answer::Several);
                unknown |= several.answers[at] == Some(Answer::Unknown);
            }
            if !varies && unknown {
                self.roughly_weighed([id]);
            }
            if varies || unknown {
                kept.push(id);
            }
        }
        self.restore(&cluster.variables, &values);
        kept
    }

    /// Answers whether input `at` can take another value than the first solution
    /// gave it, and with a second solution the same for every other input that
    /// differs there.
    fn ask(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        narrowed: &Narrowed,
        at: usize,
        several: &mut SeveralValues,
        splitting: &mut Budget,
    ) {
        let input = several.inputs[at];
        let mut other = narrowed.domain(input).clone();
        match several.first[at] {
            Some(value) => other.values = other.values.without(value),
            None => other.may_be_undefined = false,
        }
        let mut next = narrowed.clone();
        self.work.spend(next.len() as u64);
        if self.require(&mut next, &[(input, other)]).is_none() {
            several.answers[at] = Some(Answer::One);
            return;
        }
        several.answers[at] = Some(
            match self.completes(component, &next, &cluster.variables, splitting) {
                Completion::Never => Answer::One,
                Completion::Unknown => Answer::Unknown,
                Completion::Drawn | Completion::Found => {
                    self.evaluate_below(&several.cone);
                    for (other, &input) in several.inputs.iter().enumerate() {
                        if self.value(input) != several.first[other] {
                            several.answers[other] = Some(Answer::Several);
                        }
                    }
                    Answer::Several
                }
            },
        );
    }

    /// Adds to what is chosen the values that the draw of a step has fixed for its
    /// variables, `tuple`, where a size is among the variables of the `later` steps:
    /// the later solves of the call have to keep what is chosen ahead of a size.
    fn record_ahead(&mut self, tuple: &[Expr], later: &[Expr]) {
        let model = self.model;
        let sizes = &self.choices.sizes;
        let size = |&variable: &Expr| sizes.binary_search(&number(model, variable)).is_ok();
        if !later.iter().any(size) {
            return;
        }
        let ahead = tuple.iter().filter(|&variable| !size(variable));
        let ahead: SmallVec<[(usize, u64); 4]> = ahead
            .map(|&variable| {
                let number = number(model, variable);
                (number, self.solution[number])
            })
            .collect();
        self.choices.chosen.values.extend(ahead);
    }

    /// What is held after the draw of a step has `found` this.
    fn hold(&self, found: Found, variables: &[Expr]) -> Held {
        match found {
            Found::Tuple => Held::Nothing,
            Found::Solution => Held::Solution(self.values(variables)),
            Found::Draw => Held::Draw(self.values(variables)),
        }
    }

    /// Each of `variables` with the only value that the solution has for it.
    fn only(&self, variables: &[Expr]) -> Vec<(Expr, Domain)> {
        let only = |&variable: &Expr| {
            let value = self.solution[number(self.model, variable)];
            let width = self.model.width(variable);
            (variable, Domain::only(width, Some(value)))
        };
        variables.iter().map(only).collect()
    }

    /// Writes into the solution values for `variables`, those of a step of `cluster`
    /// that has later ones, uniform among the tuples that the rest of the cluster can
    /// be completed with in `narrowed`.
    ///
    /// The tuple is drawn from the checks that read only the step's variables, each
    /// that passes them equally likely, and drawn again while it is proved that the
    /// rest cannot be completed. Out of work, guided draws give it.
    fn tuple(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        variables: &[Expr],
        narrowed: &Narrowed,
        splitting: &mut Budget,
    ) -> Result<Found, Stop> {
        let model = self.model;
        let part = narrowed.checks_of(model, variables);
        self.spend(part.len() as u64);
        let ready = self.ready_of(&part, variables, splitting);
        let ready = ready.ok_or(Stop::NoSolution)?;
        for rejected in 0.. {
            // Many rejections can mean that no tuple has a solution, which one proof
            // about all of them shows far sooner than the limit ends them.
            if rejected == TRIES
                && let Completion::Never =
                    self.completes(component, narrowed, &cluster.variables, splitting)
            {
                return Err(Stop::NoSolution);
            }
            for &(number, value) in &ready.decided {
                self.solution[number] = value;
            }
            for plan in &ready.groups {
                let drawn = match plan {
                    GroupPlan::Plain(plan) => self.planned(plan),
                    GroupPlan::Split(split) => self.split_draw(split),
                };
                if !drawn {
                    return self.guided(component, cluster, variables, narrowed);
                }
            }
            // The copy of the domains, and a pass over them.
            let mut next = narrowed.clone();
            self.work.spend(next.len() as u64);
            let required = self.only(variables);
            if self.require(&mut next, &required).is_some() {
                let found = self.completes(component, &next, &cluster.variables, splitting);
                match found {
                    Completion::Never => {}
                    Completion::Drawn => return Ok(Found::Draw),
                    Completion::Found => return Ok(Found::Solution),
                    Completion::Unknown => return Ok(Found::Tuple),
                }
            }
            // The tuples that a short draw may miss, or that the work allows.
            if self.out_of_tries(rejected + 1) {
                break;
            }
        }
        self.guided(component, cluster, variables, narrowed)
    }

    /// Whether what is left to draw of `variables` in `narrowed` has a solution, with
    /// one in the solution if so: a few tries of the plans of its groups, and the
    /// final search for a group that they miss.
    fn completes(
        &mut self,
        component: &Component,
        narrowed: &Narrowed,
        variables: &[Expr],
        splitting: &mut Budget,
    ) -> Completion {
        let model = self.model;
        let Some(ready) = self.ready_of(narrowed, variables, splitting) else {
            return Completion::Never;
        };
        for &(number, value) in &ready.decided {
            self.solution[number] = value;
        }
        let mut found = Completion::Drawn;
        let mut sets = None;
        for (plan, &(first, _)) in ready.groups.iter().zip(&ready.of_groups) {
            if self.tries(plan) {
                continue;
            }
            if self.first_only {
                found = Completion::Unknown;
                continue;
            }
            let scratch =
                (self.stuck).get_or_insert_with(|| Box::new(fallback::Scratch::new(model)));
            let sets =
                sets.get_or_insert_with(|| Sets::new(model, narrowed.clone(), component, scratch));
            let mut random = SplitMix64(SEED);
            let solved = fallback::has_solution(
                model,
                sets,
                first,
                scratch,
                &mut self.completing,
                &mut Uniform::new(&mut random as &mut dyn RandomSource),
                self.solution,
            );
            match solved {
                Some(false) => return Completion::Never,
                Some(true) => {
                    if !matches!(found, Completion::Unknown) {
                        found = Completion::Found;
                    }
                }
                None => found = Completion::Unknown,
            }
        }
        found
    }

    /// A few tries of a group's plan. `true`: one has hit, its values being in the
    /// solution.
    fn tries(&mut self, plan: &GroupPlan) -> bool {
        for _ in 0..TRIES {
            let hit = match plan {
                GroupPlan::Plain(plan) => {
                    let hit = plan.attempt(self.model, &mut self.scratch.buffer, &mut self.choose);
                    self.work.spend(plan.cost());
                    if hit.is_ok() {
                        plan.write(self.model, &self.scratch.buffer, self.solution);
                    }
                    hit.is_ok()
                }
                GroupPlan::Split(split) => {
                    let found = split.attempt(
                        self.model,
                        &mut self.scratch.buffer,
                        &mut self.choose,
                        self.solution,
                        &mut self.work,
                    );
                    found.is_ok()
                }
            };
            if hit {
                return true;
            }
        }
        false
    }

    /// The tuple of a step that is out of work, by guided draws, which leave the
    /// call approximate.
    fn guided(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        variables: &[Expr],
        narrowed: &Narrowed,
    ) -> Result<Found, Stop> {
        if self.first_only {
            return Err(Stop::Undecided);
        }
        let model = self.model;
        for &variable in &cluster.variables {
            if let Some(Some(value)) = narrowed.decided(variable) {
                self.solution[number(model, variable)] = value;
            }
        }
        let budgets = self.shared.get_or_insert_default();
        let scratch = (self.stuck).get_or_insert_with(|| Box::new(fallback::Scratch::new(model)));
        let sets = Sets::new(model, narrowed.clone(), component, scratch);
        let constraints = fallback::guided_step(
            model,
            &sets,
            variables,
            budgets,
            scratch,
            &mut self.choose,
            self.solution,
        );
        let constraints = constraints.ok_or(Stop::Undecided)?;
        let approximate = self.approximate.get_or_insert_default();
        approximate.constraints.extend(constraints);
        // The groups without a variable of the step are not drawn.
        Ok(Found::Tuple)
    }

    /// The call chooses no further. A held solution stays. Without one the values are
    /// drawn with each distribution as membership only, or, with orderings, the draw
    /// fails.
    fn last(
        &mut self,
        component: &Component,
        cluster: &Cluster,
        ordered: bool,
        held: Held,
        splitting: &mut Budget,
    ) -> Result<(), Stop> {
        let constraints = cluster.stages.iter().flat_map(|stage| &stage.dists);
        let constraints = constraints.copied();
        self.roughly_weighed(constraints);
        match held {
            Held::Solution(values) | Held::Draw(values) => {
                self.restore(&cluster.variables, &values);
                return Ok(());
            }
            Held::Nothing if ordered => return Err(Stop::Undecided),
            Held::Nothing => {}
        }
        let mut narrowed = cluster.narrowed.clone();
        self.require_items(cluster, &mut narrowed)?;
        match self.attempt(
            component,
            &cluster.variables,
            &narrowed,
            splitting,
            self.capped,
        ) {
            Attempt::Drawn => Ok(()),
            Attempt::Refuted => Err(Stop::NoSolution),
            Attempt::Undecided => Err(Stop::Undecided),
        }
    }

    /// Adds to what is chosen the distributions of a stage whose random condition
    /// has come to 0, and returns the others with the values of their random inputs,
    /// as [`fix_inputs`](Self::fix_inputs) has evaluated them.
    /// [`record_items`](Self::record_items) adds those with their items.
    fn record(&mut self, dists: &[ConstraintId]) -> Vec<(ConstraintId, Option<u64>, Numbers)> {
        let mut applying = Vec::new();
        for &id in dists {
            let dist = self.model.dist(id).expect("a distribution");
            let states = &self.scratch.states;
            let random = |expr: Expr| dist::random(self.model, states, expr);
            let known = |expr: Expr| self.value(expr).expect("a solution defines it");
            let guard = dist.condition().filter(|&guard| random(guard)).map(known);
            if dist.applies(|guard| self.value(guard)) == Some(false) {
                if guard.is_some() {
                    self.choices.chosen.dists.push((id, Carried::Off));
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
            self.choices.chosen.dists.push((id, carried));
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
        // It is in two budgets of the component and counts once.
        self.spent = self.spent.wrapping_sub(work.used());
        if let Some(shared) = &mut self.shared {
            shared.exact.spend(work.used());
        }
    }

    /// Counts `units` toward what choosing items may take. Copies and passes count
    /// only here: toward the component's draw limit they would send the draws after
    /// them to the fallback, which costs more.
    fn spend(&mut self, units: u64) {
        self.choosing.spend(units);
    }

    /// The values that the solution has for `variables`, and those of the ones that
    /// are not drawn.
    fn values(&self, variables: &[Expr]) -> Values {
        let numbers = variables.iter().map(|&v| number(self.model, v));
        numbers.map(|number| self.solution[number]).collect()
    }

    fn restore(&mut self, variables: &[Expr], values: &[u64]) {
        for (&variable, &value) in variables.iter().zip(values) {
            self.solution[number(self.model, variable)] = value;
        }
    }

    /// Requires what the conditions, weights and bounds of a stage are computed from
    /// to be as they come to in the solution. `false`: narrowing finds no solution with
    /// them, which the solution that they are read from rules out.
    fn fix_inputs(
        &mut self,
        cone: &[Expr],
        dists: &[ConstraintId],
        narrowed: &mut Narrowed,
    ) -> bool {
        self.evaluate_below(cone);
        let model = self.model;
        let states = &self.scratch.states;
        let buffer = &self.scratch.buffer;
        let dists = dists.iter().filter_map(|&id| model.dist(id));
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
        self.require(narrowed, &required).is_some()
    }

    /// Writes what each expression of `cone`, which holds its random operands before
    /// it, comes to in the solution where [`value`](Self::value) reads it.
    fn evaluate_below(&mut self, cone: &[Expr]) {
        let model = self.model;
        let states = &self.scratch.states;
        let buffer = &mut self.scratch.buffer;
        for &expr in cone {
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
    }

    /// Requires each expression of `required` to have its values. `None`: narrowing
    /// shows that there is no solution with them.
    fn require(&mut self, narrowed: &mut Narrowed, required: &[(Expr, Domain)]) -> Option<()> {
        let required = required.iter().map(|(expr, domain)| (*expr, domain));
        self.spend(narrowed.len() as u64);
        let mut work = Budget::default();
        let found = narrowed.require_each(self.model, required, &mut work);
        self.charge(&work);
        found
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
            let attempt =
                self.optional(|d| d.attempt(component, &cluster.variables, &next, splitting, true));
            match attempt {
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
        let mut tries = 0;
        loop {
            let found = plan.attempt(self.model, &mut self.scratch.buffer, &mut self.choose);
            self.work.spend(plan.cost());
            if found.is_ok() {
                break;
            }
            tries += 1;
            // Only after a miss, so a try that cannot miss is always made.
            if self.out_of_tries(tries) {
                return false;
            }
        }
        plan.write(self.model, &self.scratch.buffer, self.solution);
        true
    }

    /// Whether the draw of a group whose tries have missed `tries` times ends.
    fn out_of_tries(&self, tries: u32) -> bool {
        self.work.is_spent() || (self.first_only && tries >= FIRST_TRIES)
    }

    /// The draw of one group with its split.
    fn split_draw(&mut self, split: &Split) -> bool {
        let mut tries = 0;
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
            tries += 1;
            if self.out_of_tries(tries) {
                return false;
            }
        }
    }
}
