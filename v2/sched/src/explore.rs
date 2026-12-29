// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Builds a [`Schedule`] by running the reference's 4.5 loop on abstract
//! states of one timeline.
//!
//! An abstract state is what the facts say about a timeline at a point of
//! 4.5's loop, relative to its current slot:
//!
//! - the keys (Δ, region, node) where an event of a node of no process, or of
//!   an instance of a spawned class, may be pending;
//! - for each source ([`crate::sources`]), the positions its one instance may
//!   be at: pending at a key, pending in another timeline, waiting at a
//!   control, ended, or, for a site's, not yet started; and, in a timeline a
//!   forking schedule starts, the forker's positions;
//! - the controls instances of spawned classes may wait at.
//!
//! A pass's successor follows the facts of the nodes its walk can run, in the
//! walk's order. A cell holds an event for sure when the instance's only
//! position is there: its creating run held it for sure, and its facts allow
//! one outcome. Which state follows a pass branches only on what selects the
//! next pass or time, whether a cell that may hold an event does, and on what
//! fixes where an instance is: a cell that one slot alone may hold an event
//! in holds one only if that slot's instance is pending there. Keys stay
//! within the largest constant delay and positions are finite, so exploration
//! ends; the cap ([`Settings::cap`]) bounds how many states it takes.
//!
//! Timelines started by a schedule that forks ([`lands`]: a `Dynamic` value
//! no fixed site admits, or a constant delay of the far bound or more) run
//! concurrently with the one explored, so their nodes interfere: they may
//! kill, move or wake its instances, and an instance that left for one may
//! come back by waiting at a control. The root's interfering nodes are those
//! reachable from the targets of such schedules; any other timeline's are
//! every node a root reaches. A design with no such schedule has one
//! timeline and no interference.

use std::collections::{BTreeSet, HashMap, HashSet};
use std::num::NonZeroU64;
use std::rc::Rc;

use sched_model::engine::{Fx, Phase, State as EngineState};
use sched_model::slot::{At, after, order};
use sched_model::{
    ControlId, Delay, Design, EdgeSet, Effects, EventId, InstanceId, NodeId, ProcessId, Region,
    Spawns,
};

use crate::ir::{
    Advance, Cell, CellId, Dynamic, Graph, GraphId, Item, Next, Pass, Presence, Reached, Schedule,
    State, StateId, Step, Walk, WalkId, lands,
};
use crate::plan::Plan;
use crate::sources::{Origin, Sources};
use crate::walk::{self, Start};

/// Settings for [`Schedule::new`].
#[derive(Clone, Copy, Debug)]
pub struct Settings {
    /// How many times a loop of nodes repeats in one wave of its pass, at
    /// least 1.
    pub settle: u32,
    /// States per graph, at least 1. A design whose every graph stays below
    /// it is explored exactly. Otherwise its longest constant delays start a
    /// timeline of their own, as a `Dynamic` delay may: one more at a time,
    /// while the longest left spans the cap or more steps of the grain of
    /// those left (their greatest common divisor), and the first set that
    /// keeps every graph below the cap wins. If none does, all of those fork,
    /// so a graph holds events at fewer than the cap distinct offsets ahead,
    /// whatever the time precision; and once a graph has this many states, a
    /// new state that differs from an existing one only in where instances
    /// are is merged into it, and once it has twice as many, every new state
    /// into the first of its kind. A graph so holds at most twice the cap,
    /// plus one state per kind, and what it merged is tested at run time.
    /// Each set of forking delays is explored first precisely: with spawn
    /// sites as sources and tests that fix where an instance is; if a graph
    /// reaches the cap, again without either.
    pub cap: usize,
    /// Sources a precise exploration tracks beyond the initial nodes: a spawn
    /// site whose node runs at most once per instance tells the instance it
    /// starts apart, and takes one source for each source of the instance
    /// that runs it. What a site starts past the limit joins its target's
    /// spawned class.
    pub sources: usize,
}

impl Settings {
    /// The default for [`Settings::sources`] with `settle` and `cap`: enough
    /// for the forks of a testbench, and a bound where sites multiply, as each
    /// takes a source for each source of the instance that runs it. A state
    /// holds a position for each, so exploring takes memory in proportion to
    /// the states times the sources.
    pub const fn new(settle: u32, cap: usize) -> Self {
        Self {
            settle,
            cap,
            sources: 4096,
        }
    }
}

/// Where an event may be pending, relative to the timeline's current slot.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
struct Key {
    delta: u64,
    region: Region,
    node: NodeId,
}

impl Key {
    /// The cell holding it: a nonblocking assignment region keeps one log.
    fn cell(self) -> Cell {
        Cell {
            delta: self.delta,
            region: self.region,
            node: (!self.region.is_nba()).then_some(self.node),
        }
    }
}

/// Where a tracked instance may be.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
enum Pos {
    Pending(Key),
    /// Pending in another timeline.
    Away,
    Waiting(ControlId),
    Ended,
    /// A site's instance before its site runs: not live, and its birth is
    /// still to come.
    Unborn,
}

/// What the facts say about one timeline.
#[derive(Clone, Debug, Default, PartialEq, Eq, Hash)]
struct Abs {
    /// Keys where an event of a node of no process or of an instance of a
    /// spawned class may be pending.
    events: BTreeSet<Key>,
    /// Indexed by slot: its instance's positions. Slot `s` below the number
    /// of sources is source `s`'s instance; the last is the forker's.
    tracked: Vec<Positions>,
    /// The template of the forker: in a timeline a schedule of an instance of
    /// a template with several sources or a spawned class started, that
    /// instance, whichever it is; it is its own slot, as which source or
    /// class it is in is fixed for the fork but not for the graph, which
    /// every such fork shares.
    forker: Option<ProcessId>,
    /// Controls an instance of a spawned class may wait at.
    spawned_wait: BTreeSet<ControlId>,
}

/// A slot's positions. A state shares each set with the state it came from
/// until the set changes, so a slot that stays put costs a pointer.
type Positions = Rc<BTreeSet<Pos>>;

/// Adds `p` to `set`, copying a shared set only if it grows; returns whether
/// it grew.
fn add(set: &mut Positions, p: Pos) -> bool {
    !set.contains(&p) && Rc::make_mut(set).insert(p)
}

impl Abs {
    /// Joins `other` into `self`; returns whether `self` grew.
    fn join(&mut self, other: &Abs) -> bool {
        let before = (self.events.len(), self.spawned_wait.len());
        self.events.extend(other.events.iter().copied());
        self.spawned_wait.extend(other.spawned_wait.iter().copied());
        let mut grew = (self.events.len(), self.spawned_wait.len()) != before;
        for (mine, theirs) in self.tracked.iter_mut().zip(&other.tracked) {
            if !Rc::ptr_eq(mine, theirs) && !theirs.is_subset(mine) {
                Rc::make_mut(mine).extend(theirs.iter().copied());
                grew = true;
            }
        }
        grew
    }

    /// Every key an event may be pending at.
    fn keys(&self) -> BTreeSet<Key> {
        let mut keys = self.events.clone();
        for positions in &self.tracked {
            for p in positions.iter() {
                if let Pos::Pending(k) = *p {
                    keys.insert(k);
                }
            }
        }
        keys
    }

    /// Drops the events at the keys `drop` selects. An instance may be left
    /// with no position; the caller says what that means.
    fn remove(&mut self, drop: impl Fn(Key) -> bool) {
        self.events.retain(|&k| !drop(k));
        let dropped = |p: &Pos| matches!(*p, Pos::Pending(k) if drop(k));
        for positions in &mut self.tracked {
            if positions.iter().any(dropped) {
                Rc::make_mut(positions).retain(|p| !dropped(p));
            }
        }
    }

    /// Rewrites every key by `f`.
    fn rekey(&mut self, f: impl Fn(Key) -> Key) {
        self.events = self.events.iter().map(|&k| f(k)).collect();
        for positions in &mut self.tracked {
            if positions.iter().any(|p| matches!(p, Pos::Pending(_))) {
                let rekeyed = positions.iter().map(|&p| match p {
                    Pos::Pending(k) => Pos::Pending(f(k)),
                    other => other,
                });
                *positions = Rc::new(rekeyed.collect());
            }
        }
    }
}

/// Joins into `abs` what `step` makes of it until it no longer grows.
fn to_fixpoint(abs: &mut Abs, step: impl Fn(&mut Abs)) {
    loop {
        let mut next = abs.clone();
        step(&mut next);
        if !abs.join(&next) {
            break;
        }
    }
}

/// What nodes running in other timelines may do to this one.
#[derive(Default)]
struct Interference {
    /// Indexed by template: whether one may end an instance of it.
    kill: Vec<bool>,
    /// Indexed by template: whether one may move an instance of it.
    moves: Vec<bool>,
    /// Controls one may satisfy.
    wakes: BTreeSet<ControlId>,
    /// Indexed by template: the controls an instance of it running there
    /// may wait at.
    waits: Vec<BTreeSet<ControlId>>,
    /// Indexed by template: whether an instance of it running there may end.
    ends: Vec<bool>,
    /// Every control an instance of a spawned class running there may wait
    /// at.
    any_wait: BTreeSet<ControlId>,
    /// Indexed by source: whether its instance may start there.
    born: Vec<bool>,
}

/// The kind of state: a pass of the events of a region, or the slot's end.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
enum Kind {
    Pass(Region),
    End,
}

/// What a pass's walk depends on: its region, entries, log, and the controls
/// instances may wait at.
type WalkKey = (Region, Vec<NodeId>, Option<Vec<NodeId>>, Vec<ControlId>);

/// A graph under construction.
struct Building {
    cells: Vec<Cell>,
    index: HashMap<Cell, CellId>,
    walks: Vec<Walk>,
    /// Walks by what they start with.
    walk_memo: HashMap<WalkKey, WalkId>,
    /// Each state's abstract state and kind, and its IR once processed.
    states: Vec<(Abs, Kind, Option<State>)>,
    by_key: HashMap<(Abs, Kind), StateId>,
    start: Option<Next>,
    /// Whether the root timeline runs here.
    root: bool,
    /// The first state of each shape: its abstract state but for where
    /// instances are, and its kind.
    shapes: HashMap<(BTreeSet<Key>, BTreeSet<ControlId>, Kind), StateId>,
    /// The first state of each kind.
    kinds: HashMap<Kind, StateId>,
}

impl Building {
    fn new(root: bool) -> Self {
        Self {
            cells: Vec::new(),
            index: HashMap::new(),
            walks: Vec::new(),
            walk_memo: HashMap::new(),
            states: Vec::new(),
            by_key: HashMap::new(),
            start: None,
            root,
            shapes: HashMap::new(),
            kinds: HashMap::new(),
        }
    }

    fn cell(&mut self, c: Cell) -> CellId {
        *self.index.entry(c).or_insert_with(|| {
            self.cells.push(c);
            CellId(self.cells.len() as u32 - 1)
        })
    }
}

struct Explorer<'a> {
    design: &'a Design,
    plan: &'a Plan,
    settle: u32,
    cap: usize,
    /// Constant delays this long or longer start a timeline.
    far: Option<NonZeroU64>,
    /// The instances tracked apart, and the templates with a spawned class.
    sources: Sources,
    /// Whether a test may be added to fix where an instance is, and whether
    /// one was.
    refining: bool,
    refined: bool,
    /// Whether a state was merged into a different one.
    merged: bool,
    /// For the root timeline's graph and for every other one.
    interference: [Option<Interference>; 2],
    graphs: Vec<Building>,
    by_start: HashMap<Abs, GraphId>,
    work: Vec<(GraphId, StateId)>,
    /// The states in `work`.
    queued: HashSet<(GraphId, StateId)>,
}

impl Schedule {
    /// Explores `design`'s schedule from its facts and `plan`.
    ///
    /// # Panics
    ///
    /// If `settings.settle` or `settings.cap` is 0.
    pub fn new(design: &Design, plan: &Plan, settings: &Settings) -> Self {
        assert!(settings.settle >= 1, "a loop runs at least once");
        assert!(settings.cap >= 1, "a graph holds a state");
        // Precisely first; without sources and tests that fix where an
        // instance is if that reaches the cap, unless it used neither.
        let exact = |far: Option<NonZeroU64>| match Explorer::explore(
            design, plan, settings, true, false, far,
        ) {
            Ok(schedule) => Some(schedule),
            Err(Capped { refined: true }) => {
                Explorer::explore(design, plan, settings, false, false, far).ok()
            }
            Err(Capped { refined: false }) => None,
        };
        if let Some(schedule) = exact(None) {
            return schedule;
        }
        // Fork only as many of the longest delays as exact exploration
        // needs; merge only if forking all `far` allows is not enough.
        let far = far(design, settings.cap);
        for &from in &far {
            if let Some(schedule) = exact(Some(from)) {
                return schedule;
            }
        }
        Explorer::explore(design, plan, settings, true, true, far.last().copied())
            .ok()
            .expect("a merging exploration ends")
    }
}

/// An exploration that stopped at the cap.
struct Capped {
    /// Whether it tracked a spawn site as a source or added a test to fix
    /// where an instance is: one without either is the same.
    refined: bool,
}

/// The constant delays that may start a timeline of their own, longest
/// first: without them, a graph that merges states would join one position
/// per cycle of a long delay. The longest delays go, while the longest left
/// spans `cap` or more steps of the grain of those left (their greatest
/// common divisor): what stays puts every key at one of fewer than `cap`
/// offsets, whatever the time precision, and a long delay never shortens the
/// grain of the short ones.
fn far(design: &Design, cap: usize) -> Vec<NonZeroU64> {
    let mut delays: Vec<u64> = design
        .nodes
        .iter()
        .flat_map(|n| n.may_schedule.iter())
        .filter_map(|&(_, _, d)| match d {
            Delay::Const(c) => Some(c.get()),
            Delay::Zero | Delay::Dynamic => None,
        })
        .collect();
    delays.sort_unstable();
    delays.dedup();
    let mut far = Vec::new();
    while let Some(&longest) = delays.last() {
        let grain = delays.iter().fold(0, |g, &d| gcd(g, d));
        if u128::from(longest) < cap as u128 * u128::from(grain) {
            break;
        }
        far.push(NonZeroU64::new(longest).expect("a constant delay"));
        delays.pop();
    }
    far
}

fn gcd(a: u64, b: u64) -> u64 {
    if b == 0 { a } else { gcd(b, a % b) }
}

impl<'a> Explorer<'a> {
    /// Explores every graph. Unless `merge`, stops once a graph reaches the
    /// cap; constant delays of `far` or longer start a timeline. Unless
    /// `precise`, every spawned instance is of its target's spawned class and
    /// no test is added to fix where an instance is.
    fn explore(
        design: &'a Design,
        plan: &'a Plan,
        settings: &Settings,
        precise: bool,
        merge: bool,
        far: Option<NonZeroU64>,
    ) -> Result<Schedule, Capped> {
        let sites = if precise { settings.sources } else { 0 };
        let sources = Sources::new(design, sites);
        let mut x = Explorer {
            design,
            plan,
            settle: settings.settle,
            cap: settings.cap,
            far,
            sources,
            refining: precise,
            refined: false,
            merged: false,
            interference: [None, None],
            graphs: Vec::new(),
            by_start: HashMap::new(),
            work: Vec::new(),
            queued: HashSet::new(),
        };
        x.interference = x.interference();

        // Initial instances are pending at their initial node; a site's has
        // not started, and the root has no forker.
        let unborn = Rc::new(BTreeSet::from([Pos::Unborn]));
        let tracked = x
            .sources
            .list
            .iter()
            .map(|s| match s.origin {
                Origin::Initial(n) => Rc::new(BTreeSet::from([Pos::Pending(Key {
                    delta: 0,
                    region: design.process_regions[s.template.0 as usize],
                    node: n,
                })])),
                Origin::Site { .. } => unborn.clone(),
            })
            .chain([Rc::new(BTreeSet::from([Pos::Ended]))])
            .collect();
        let root = Abs {
            tracked,
            ..Abs::default()
        };
        x.graph(root, true);
        let mut dynamic = Vec::new();
        let targets: BTreeSet<(NodeId, Region)> = design
            .nodes
            .iter()
            .flat_map(|f| f.may_schedule.iter())
            .filter(|&&(_, _, d)| x.forks(d))
            .map(|&(m, r, _)| (m, r))
            .collect();
        for (m, r) in targets {
            let graph = x.graph(x.forked(m, r), false);
            dynamic.push(Dynamic {
                node: m,
                region: r,
                graph,
            });
        }
        while let Some((g, s)) = x.work.pop() {
            // A graph that merges states may join one position per cycle of
            // a long delay: stop, and explore again with far delays forking.
            if !merge && x.graphs[g.0 as usize].states.len() >= x.cap {
                let sites = x.sources.list.len() > design.initial.len();
                return Err(Capped {
                    refined: x.refined || sites,
                });
            }
            x.queued.remove(&(g, s));
            x.process(g, s);
        }
        let reached = Reached {
            sources: precise && x.sources.dropped,
            untracked: !precise,
            merged: x.merged,
        };
        let graphs = x
            .graphs
            .into_iter()
            .map(|b| Graph {
                cells: b.cells,
                states: b
                    .states
                    .into_iter()
                    .map(|(_, _, s)| s.expect("processed"))
                    .collect(),
                walks: b.walks,
                start: b.start.expect("started"),
            })
            .collect();
        Ok(Schedule {
            graphs,
            dynamic,
            far,
            reached,
        })
    }
}

impl Explorer<'_> {
    /// Whether a schedule site with `delay` may start a timeline.
    fn forks(&self, delay: Delay) -> bool {
        match delay {
            Delay::Zero => false,
            Delay::Const(c) => self.far.is_some_and(|far| c >= far),
            Delay::Dynamic => true,
        }
    }

    fn template(&self, n: NodeId) -> Option<ProcessId> {
        self.design.nodes[n.0 as usize].process
    }

    fn region_of(&self, p: ProcessId) -> Region {
        self.design.process_regions[p.0 as usize]
    }

    /// The controls `n`'s events may satisfy.
    fn satisfies(&self, n: NodeId) -> impl Iterator<Item = (ControlId, NodeId, ProcessId)> + '_ {
        self.design.nodes[n.0 as usize]
            .may_events
            .iter()
            .flat_map(move |&(e, kinds)| {
                self.plan
                    .wakes(e)
                    .iter()
                    .filter(move |w| w.accepts.intersects(kinds))
                    .map(|w| (w.control, self.plan.node[w.resume as usize], w.process))
            })
    }

    /// The interference on the root's graph and on every other graph.
    fn interference(&self) -> [Option<Interference>; 2] {
        let d = self.design;
        let seeds: BTreeSet<NodeId> = d
            .nodes
            .iter()
            .flat_map(|f| f.may_schedule.iter())
            .filter(|&&(_, _, delay)| self.forks(delay))
            .map(|&(m, _, _)| m)
            .collect();
        if seeds.is_empty() {
            return [None, None];
        }
        // Everything a run in another timeline can lead to there.
        let mut root = seeds.clone();
        let mut work: Vec<NodeId> = seeds.into_iter().collect();
        while let Some(n) = work.pop() {
            let f = &d.nodes[n.0 as usize];
            let next = f
                .may_schedule
                .iter()
                .map(|&(m, _, _)| m)
                .chain(f.may_spawn.iter().map(|&(m, _)| m))
                .chain(f.may_interrupt.iter().copied())
                .chain(self.satisfies(n).map(|(_, m, _)| m))
                .collect::<Vec<_>>();
            for m in next {
                if root.insert(m) {
                    work.push(m);
                }
            }
        }
        let all: BTreeSet<NodeId> = (0..d.nodes.len() as u32)
            .map(NodeId)
            .filter(|&n| self.plan.dominator(n).is_some())
            .collect();
        [Some(self.summarize(&root)), Some(self.summarize(&all))]
    }

    fn summarize(&self, nodes: &BTreeSet<NodeId>) -> Interference {
        let templates = self.design.process_regions.len();
        let mut i = Interference {
            kill: vec![false; templates],
            moves: vec![false; templates],
            waits: vec![BTreeSet::new(); templates],
            ends: vec![false; templates],
            born: self
                .sources
                .list
                .iter()
                .map(|s| matches!(s.origin, Origin::Site { node, .. } if nodes.contains(&node)))
                .collect(),
            ..Interference::default()
        };
        for &n in nodes {
            let f = &self.design.nodes[n.0 as usize];
            for &p in &f.may_kill {
                i.kill[p.0 as usize] = true;
            }
            for &m in &f.may_interrupt {
                i.moves[self.template(m).expect("validated").0 as usize] = true;
            }
            i.wakes.extend(self.satisfies(n).map(|(k, _, _)| k));
            if let Some(p) = f.process {
                if self.sources.class[p.0 as usize] {
                    i.any_wait.extend(f.may_wait.iter().copied());
                }
                i.waits[p.0 as usize].extend(f.may_wait.iter().copied());
                i.ends[p.0 as usize] |= f.may_end;
            }
        }
        i
    }

    /// Adds what other timelines may do to `abs`.
    fn interfere(&self, abs: &mut Abs, root: bool) {
        let Some(i) = &self.interference[usize::from(!root)] else {
            return;
        };
        abs.spawned_wait.extend(i.any_wait.iter().copied());
        let (sources, forker) = (self.sources.list.len(), abs.forker);
        for (s, positions) in abs.tracked.iter_mut().enumerate() {
            let Some(p) = self.slot_template(forker, s) else {
                continue;
            };
            let p = p.0 as usize;
            // Born there, while it may be unborn: unborn is not live, so a
            // move's rule would miss it.
            if s < sources && i.born[s] && positions.contains(&Pos::Unborn) {
                add(positions, Pos::Away);
            }
            loop {
                let before = positions.len();
                let live = positions
                    .iter()
                    .any(|&p| !matches!(p, Pos::Ended | Pos::Unborn));
                if live && i.kill[p] {
                    add(positions, Pos::Ended);
                }
                if live && i.moves[p] {
                    add(positions, Pos::Away);
                }
                if positions
                    .iter()
                    .any(|&q| matches!(q, Pos::Waiting(k) if i.wakes.contains(&k)))
                {
                    add(positions, Pos::Away);
                }
                if positions.contains(&Pos::Away) {
                    for &k in &i.waits[p] {
                        add(positions, Pos::Waiting(k));
                    }
                    if i.ends[p] {
                        add(positions, Pos::Ended);
                    }
                }
                if positions.len() == before {
                    break;
                }
            }
        }
    }

    /// The state of a timeline a forking schedule of `m` into `r` starts:
    /// every tracked instance, unborn ones too, is elsewhere but the forker,
    /// here.
    fn forked(&self, m: NodeId, r: Region) -> Abs {
        let slots = self.sources.list.len() + 1;
        let away = Rc::new(BTreeSet::from([Pos::Away]));
        let mut abs = Abs {
            tracked: std::iter::repeat_n(away, slots).collect(),
            ..Abs::default()
        };
        abs.tracked[slots - 1] = Rc::new(BTreeSet::from([Pos::Ended]));
        let key = Key {
            delta: 0,
            region: r,
            node: m,
        };
        let Some(p) = self.template(m) else {
            abs.events.insert(key);
            return abs;
        };
        let sources = &self.sources.of[p.0 as usize];
        let forker = match (&sources[..], self.sources.class[p.0 as usize]) {
            ([s], false) => *s,
            _ => {
                abs.forker = Some(p);
                slots - 1
            }
        };
        abs.tracked[forker] = Rc::new(BTreeSet::from([Pos::Pending(key)]));
        abs
    }

    /// The template of slot `s`'s instance, if it has one.
    fn slot_template(&self, forker: Option<ProcessId>, s: usize) -> Option<ProcessId> {
        match self.sources.list.get(s) {
            Some(source) => Some(source.template),
            None => forker,
        }
    }

    /// The slots of template `p`'s instances: its sources', and the
    /// forker's if it is one of them.
    fn slots(&self, forker: Option<ProcessId>, p: ProcessId) -> impl Iterator<Item = usize> + '_ {
        let of = self.sources.of[p.0 as usize].iter().copied();
        of.chain((forker == Some(p)).then_some(self.sources.list.len()))
    }

    /// The graph a timeline starting at `abs` runs in.
    fn graph(&mut self, mut abs: Abs, root: bool) -> GraphId {
        self.interfere(&mut abs, root);
        if !root && let Some(&g) = self.by_start.get(&abs) {
            return g;
        }
        self.graphs.push(Building::new(root));
        let g = GraphId(self.graphs.len() as u32 - 1);
        if !root {
            self.by_start.insert(abs.clone(), g);
        }
        let start = self.choose(g, abs, order(At::Preponed), 0);
        self.graphs[g.0 as usize].start = Some(start);
        g
    }

    /// Queues state `s` of graph `g` for (re)processing, once.
    fn queue(&mut self, g: GraphId, s: StateId) {
        if self.queued.insert((g, s)) {
            self.work.push((g, s));
        }
    }

    /// The state for `abs` and `kind` in graph `g`. Past the cap a new state
    /// is merged into an existing one (see [`Settings::cap`]), and the merged
    /// state explored again.
    fn state(&mut self, g: GraphId, abs: Abs, kind: Kind) -> StateId {
        let cap = self.cap;
        let b = &mut self.graphs[g.0 as usize];
        if let Some(&s) = b.by_key.get(&(abs.clone(), kind)) {
            return s;
        }
        let shape = (abs.events.clone(), abs.spawned_wait.clone(), kind);
        let into = match b.states.len() / cap {
            0 => None,
            1 => b.shapes.get(&shape).copied(),
            _ => b.kinds.get(&kind).copied(),
        };
        if let Some(s) = into {
            self.merged = true;
            // Found again by shape or kind, so neither the merged state nor
            // what merged into it is kept as a key.
            if b.states[s.0 as usize].0.join(&abs) {
                self.queue(g, s);
            }
            return s;
        }
        let s = StateId(b.states.len() as u32);
        b.shapes.entry(shape).or_insert(s);
        b.kinds.entry(kind).or_insert(s);
        b.states.push((abs.clone(), kind, None));
        b.by_key.insert((abs, kind), s);
        self.queue(g, s);
        s
    }

    /// The cells `abs` says hold an event for sure: those some instance's
    /// every position is in.
    fn sure(abs: &Abs) -> BTreeSet<Cell> {
        abs.tracked
            .iter()
            .filter_map(|positions| {
                let mut cells = positions.iter().map(|&p| match p {
                    Pos::Pending(k) => Some(k.cell()),
                    _ => None,
                });
                let first = cells.next()??;
                cells.all(|c| c == Some(first)).then_some(first)
            })
            .collect()
    }

    /// The cells `abs` may hold events in, with their presence.
    fn claims(&mut self, g: GraphId, abs: &Abs) -> Vec<(CellId, Presence)> {
        let sure = Self::sure(abs);
        let cells: BTreeSet<Cell> = abs.keys().into_iter().map(Key::cell).collect();
        let b = &mut self.graphs[g.0 as usize];
        cells
            .into_iter()
            .map(|c| {
                let p = if sure.contains(&c) {
                    Presence::Definite
                } else {
                    Presence::Maybe
                };
                (b.cell(c), p)
            })
            .collect()
    }

    /// The one slot that may hold an event in `cell`, if no other slot and no
    /// key of `abs.events` (nodes of no process, the spawned class, a log's
    /// updates) may.
    fn holder(&self, abs: &Abs, cell: Cell) -> Option<usize> {
        if abs.events.iter().any(|k| k.cell() == cell) {
            return None;
        }
        let at = |s: &usize| {
            abs.tracked[*s]
                .iter()
                .any(|&p| matches!(p, Pos::Pending(k) if k.cell() == cell))
        };
        // A node's cell holds only its template's instances; a log, any.
        let (mut of_template, mut all);
        let holders: &mut dyn Iterator<Item = usize> =
            match cell.node.and_then(|n| self.template(n)) {
                Some(p) => {
                    of_template = self.slots(abs.forker, p).filter(at);
                    &mut of_template
                }
                None => {
                    all = (0..abs.tracked.len()).filter(at);
                    &mut all
                }
            };
        match (holders.next(), holders.next()) {
            (Some(s), None) => Some(s),
            _ => None,
        }
    }

    /// The `then` branch of a test of `cell`: the cell holds a live event, an
    /// instance holds at most one, and only its holder can have put one
    /// there, so the holder is pending there.
    fn refine(&self, mut abs: Abs, cell: Cell) -> Abs {
        if let Some(s) = self.holder(&abs, cell) {
            Rc::make_mut(&mut abs.tracked[s])
                .retain(|&p| matches!(p, Pos::Pending(k) if k.cell() == cell));
        }
        abs
    }

    /// A cell of `keys` whose test would fix where its holder is: the holder
    /// may be pending there or elsewhere. None if exploration is not precise;
    /// a cell found makes the exploration refined.
    fn refinable(&mut self, abs: &Abs, keys: impl Iterator<Item = Key>) -> Option<Cell> {
        if !self.refining {
            return None;
        }
        let cell = keys.map(Key::cell).find(|&cell| {
            self.holder(abs, cell).is_some_and(|s| {
                abs.tracked[s]
                    .iter()
                    .any(|&p| !matches!(p, Pos::Pending(k) if k.cell() == cell))
            })
        });
        self.refined |= cell.is_some();
        cell
    }

    /// A test of `cell`, with the branch taken if it holds an event and the
    /// branch taken if not; none if both are the same.
    fn test(&mut self, g: GraphId, cell: Cell, then: Next, otherwise: Next) -> Next {
        if then == otherwise {
            return then;
        }
        let cell = self.graphs[g.0 as usize].cell(cell);
        Next::If {
            cell,
            then: Box::new(then),
            otherwise: Box::new(otherwise),
        }
    }

    /// 4.5's choice of the next pass among `order[at..]`: the first region
    /// whose cells hold an event. Tests only cells that may hold one, in a
    /// chain that selects the region; then, once the region is certain, at
    /// most one cell whose test fixes where an instance is. A tested cell
    /// that holds none is known empty from there on; one that holds one
    /// refines its holder.
    fn choose(&mut self, g: GraphId, abs: Abs, order: &[Region], at: usize) -> Next {
        let now: Vec<Key> = abs.keys().into_iter().filter(|k| k.delta == 0).collect();
        let sure = Self::sure(&abs);
        for (i, &region) in order.iter().enumerate().skip(at) {
            let due = || now.iter().copied().filter(move |k| k.region == region);
            let Some(first) = due().next() else {
                continue;
            };
            if due().any(|k| sure.contains(&k.cell())) {
                let Some(cell) = self.refinable(&abs, due()) else {
                    return Next::Goto(self.state(g, abs, Kind::Pass(region)));
                };
                let held = self.refine(abs.clone(), cell);
                let then = Next::Goto(self.state(g, held, Kind::Pass(region)));
                let mut empty = abs;
                empty.remove(|k| k.cell() == cell);
                let otherwise = Next::Goto(self.state(g, empty, Kind::Pass(region)));
                return self.test(g, cell, then, otherwise);
            }
            let cell = first.cell();
            let held = self.refine(abs.clone(), cell);
            let then = if Self::sure(&held).contains(&cell) {
                self.choose(g, held, order, i)
            } else {
                Next::Goto(self.state(g, held, Kind::Pass(region)))
            };
            let mut empty = abs;
            empty.remove(|k| k.cell() == cell);
            let otherwise = self.choose(g, empty, order, i);
            return self.test(g, cell, then, otherwise);
        }
        Next::Goto(self.state(g, abs, Kind::End))
    }

    /// The slot's end: time advances to the first later slot holding an
    /// event. Tests cells as `choose` does.
    fn advance(&mut self, g: GraphId, abs: Abs) -> Next {
        let Some(delta) = abs.keys().iter().map(|k| k.delta).min() else {
            return Next::Done;
        };
        let delta = NonZeroU64::new(delta).expect("the slot's regions are empty");
        let keys: Vec<Key> = abs
            .keys()
            .into_iter()
            .filter(|k| k.delta == delta.get())
            .collect();
        let sure = Self::sure(&abs);
        if keys.iter().any(|k| sure.contains(&k.cell())) {
            let Some(cell) = self.refinable(&abs, keys.iter().copied()) else {
                return self.take(g, abs, delta);
            };
            let held = self.refine(abs.clone(), cell);
            let then = self.take(g, held, delta);
            let mut empty = abs;
            empty.remove(|k| k.cell() == cell);
            let otherwise = self.take(g, empty, delta);
            return self.test(g, cell, then, otherwise);
        }
        let cell = keys[0].cell();
        let held = self.refine(abs.clone(), cell);
        let then = if Self::sure(&held).contains(&cell) {
            self.advance(g, held)
        } else {
            self.take(g, held, delta)
        };
        let mut empty = abs;
        empty.remove(|k| k.cell() == cell);
        let otherwise = self.advance(g, empty);
        self.test(g, cell, then, otherwise)
    }

    /// Advances by `delta`, which no event of `abs` precedes.
    fn take(&mut self, g: GraphId, abs: Abs, delta: NonZeroU64) -> Next {
        let d = delta.get();
        let shift = |k: Key| Key {
            delta: k.delta - d,
            ..k
        };
        let cells: BTreeSet<Cell> = abs.keys().into_iter().map(Key::cell).collect();
        let b = &mut self.graphs[g.0 as usize];
        let moves = cells
            .into_iter()
            .map(|c| {
                let to = Cell {
                    delta: c.delta - d,
                    ..c
                };
                (b.cell(c), b.cell(to))
            })
            .collect();
        let mut shifted = abs;
        shifted.rekey(shift);
        let then = self.choose(g, shifted, order(At::Preponed), 0);
        Next::Advance(Box::new(Advance { delta, moves, then }))
    }

    fn process(&mut self, g: GraphId, s: StateId) {
        let (abs, kind) = {
            let (abs, kind, _) = &self.graphs[g.0 as usize].states[s.0 as usize];
            (abs.clone(), *kind)
        };
        let claims = self.claims(g, &abs);
        let step = match kind {
            Kind::End => Step::End(self.advance(g, abs)),
            Kind::Pass(from) => Step::Pass(self.pass(g, abs, from)),
        };
        self.graphs[g.0 as usize].states[s.0 as usize].2 = Some(State { claims, step });
    }

    /// A pass of the events of `from`, and where it leads.
    fn pass(&mut self, g: GraphId, mut abs: Abs, from: Region) -> Pass {
        let root = self.graphs[g.0 as usize].root;
        // Other timelines may run between the test that led here and the
        // pass: an instance the test placed may have been stopped or moved.
        self.interfere(&mut abs, root);
        let run = from.runs_in();
        let at_from = |k: Key| k.delta == 0 && k.region == from;
        let mut promote = Vec::new();
        let mut log = None;
        // A promoted log's events run from the log item, not as entries.
        let mut entries: BTreeSet<NodeId> = BTreeSet::new();
        if from != run {
            let b = &mut self.graphs[g.0 as usize];
            let promoted: Vec<Key> = abs.keys().into_iter().filter(|&k| at_from(k)).collect();
            if from.is_nba() {
                let nodes: BTreeSet<NodeId> = promoted.iter().map(|k| k.node).collect();
                log = Some(nodes.into_iter().collect::<Vec<_>>());
                let into = |region| Cell {
                    delta: 0,
                    region,
                    node: None,
                };
                promote.push((b.cell(into(from)), b.cell(into(run))));
            } else {
                for &key in &promoted {
                    let to = Key { region: run, ..key };
                    promote.push((b.cell(key.cell()), b.cell(to.cell())));
                    entries.insert(key.node);
                }
            }
            // In the region the pass runs in, so that what the pass schedules
            // into `from` again is told apart.
            abs.rekey(|k| {
                if at_from(k) {
                    Key { region: run, ..k }
                } else {
                    k
                }
            });
        } else {
            entries.extend(
                abs.keys()
                    .into_iter()
                    .filter(|k| k.delta == 0 && k.region == run)
                    .map(|k| k.node),
            );
        }
        let entries: Vec<NodeId> = entries.into_iter().collect();
        // The log's events run first, in creation order, which the facts do
        // not give, and other timelines may run between two of them and
        // before the walk: what any order leaves. The events stay in the
        // state, as one may be made pending again in the region the pass runs
        // in, where nothing tells the two apart.
        if let Some(log) = &log {
            to_fixpoint(&mut abs, |abs| {
                for &n in log {
                    self.run(abs, n, from, false);
                }
                self.interfere(abs, root);
            });
        }
        let mut waiting: BTreeSet<ControlId> = abs.spawned_wait.clone();
        for positions in &abs.tracked {
            for &p in positions.iter() {
                if let Pos::Waiting(k) = p {
                    waiting.insert(k);
                }
            }
        }
        let waiting: Vec<ControlId> = waiting.into_iter().collect();
        let walk = self.walk(g, run, entries, log, waiting);
        // In order, once: a run sure to happen starts what it always starts,
        // and where that instance was before is no longer so. Nothing else
        // takes away a position that is not due in the pass.
        let mut next = abs.clone();
        self.transfer(g, walk, &mut next, from);
        for (before, after) in abs.tracked.iter_mut().zip(&next.tracked) {
            let due = |p: &Pos| matches!(*p, Pos::Pending(k) if k.delta == 0 && k.region == run);
            if before.iter().any(|p| !due(p) && !after.contains(p)) {
                *before = after.clone();
            }
        }
        // Then joined with where the pass began, and repeated until nothing
        // grows. More waves need that, and it takes a process through all the
        // waits one event may end, in sequence, without a state for each.
        abs.join(&next);
        to_fixpoint(&mut abs, |abs| self.transfer(g, walk, abs, from));
        // The pass empties its region; what it scheduled into `from` again
        // waits for the next promotion. What a region may not make pending
        // in the current slot, `Fx` left out.
        abs.remove(|k| k.delta == 0 && k.region == run);
        // An instance left with no position was pending in the region in
        // every outcome: the pass never ends (a zero-delay loop reaches the
        // slot limit), or its run calls `$finish`. Nothing that follows the
        // pass is reached; any position keeps the state well formed.
        for positions in &mut abs.tracked {
            if positions.is_empty() {
                add(positions, Pos::Ended);
            }
        }
        self.interfere(&mut abs, root);
        let next = self.choose(g, abs, order(after(from)), 0);
        Pass {
            from,
            promote,
            walk,
            next,
        }
    }

    fn walk(
        &mut self,
        g: GraphId,
        region: Region,
        entries: Vec<NodeId>,
        log: Option<Vec<NodeId>>,
        waiting: Vec<ControlId>,
    ) -> WalkId {
        let key = (region, entries, log, waiting);
        if let Some(&w) = self.graphs[g.0 as usize].walk_memo.get(&key) {
            return w;
        }
        let (design, plan, settle) = (self.design, self.plan, self.settle);
        let b = &mut self.graphs[g.0 as usize];
        let waits = &key.3;
        let start = Start {
            region,
            entries: &key.1,
            log: key.2.as_deref(),
            waiting: &|k| waits.binary_search(&k).is_ok(),
        };
        let mut cell = |c: Cell| {
            *b.index.entry(c).or_insert_with(|| {
                b.cells.push(c);
                CellId(b.cells.len() as u32 - 1)
            })
        };
        let walk = walk::build(design, plan, &start, settle, &mut cell, &mut b.walks);
        b.walk_memo.insert(key, walk);
        walk
    }

    /// The effects of a wave of walk `w` on `abs`: its items in order, each
    /// run as code of `from`. Nothing makes an item's cell hold an event again
    /// once it ran, but for a loop's, so what the state says when an item
    /// starts is what may be so when it runs. The log's events have run.
    fn transfer(&self, g: GraphId, w: WalkId, abs: &mut Abs, from: Region) {
        let b = &self.graphs[g.0 as usize];
        let node = |c: CellId| b.cells[c.0 as usize].node.expect("a node's cell");
        for item in &b.walks[w.0 as usize] {
            match *item {
                Item::Log(_) => {}
                Item::Run(c) => {
                    let n = node(c);
                    self.run_in_order(abs, n, from);
                    self.empty(abs, n, from);
                }
                // The first time in order, then as often as anything changes.
                // Its events stay in the state: it may leave any.
                Item::Loop { walk, .. } => {
                    let members: Vec<NodeId> = b.walks[walk.0 as usize]
                        .iter()
                        .map(|item| match *item {
                            Item::Run(c) => node(c),
                            Item::Log(_) | Item::Loop { .. } => {
                                unreachable!("a loop's items run nodes")
                            }
                        })
                        .collect();
                    for &n in &members {
                        self.run_in_order(abs, n, from);
                    }
                    while members
                        .iter()
                        .fold(false, |grew, &n| self.run(abs, n, from, false) | grew)
                    {
                    }
                }
            }
        }
    }

    /// The effects of running `n` when all that may run before it in the pass
    /// has. Several instances run in any order, so one acts on what another's
    /// run left. Only a wait changes what the same effects do, so twice is
    /// enough.
    fn run_in_order(&self, abs: &mut Abs, n: NodeId, from: Region) {
        self.run(abs, n, from, true);
        if self.several(abs, n, from) {
            self.run(abs, n, from, false);
        }
    }

    /// Where `n` is pending in a pass of `from`.
    fn due(n: NodeId, from: Region) -> Key {
        Key {
            delta: 0,
            region: from.runs_in(),
            node: n,
        }
    }

    /// Whether several instances may be pending at `n` in a pass of `from`.
    fn several(&self, abs: &Abs, n: NodeId, from: Region) -> bool {
        let key = Self::due(n, from);
        let Some(p) = self.template(n) else {
            return false;
        };
        let at = |&s: &usize| abs.tracked[s].contains(&Pos::Pending(key));
        abs.events.contains(&key) || self.slots(abs.forker, p).filter(at).nth(1).is_some()
    }

    /// Drops the events of `n` due in a pass of `from`: they ran.
    fn empty(&self, abs: &mut Abs, n: NodeId, from: Region) {
        let key = Self::due(n, from);
        abs.events.remove(&key);
        if let Some(p) = self.template(n) {
            for s in self.slots(abs.forker, p) {
                if abs.tracked[s].contains(&Pos::Pending(key)) {
                    Rc::make_mut(&mut abs.tracked[s]).remove(&Pos::Pending(key));
                }
            }
        }
    }

    /// Adds the effects of running `n` in a pass of `from`, for each instance
    /// that may be pending there: each slot of its template, and its spawned
    /// class or, for a node of no process, its events. The events stay.
    /// Returns whether anything was added. If the run is `in_order`, all that
    /// may run before it in the pass has, so an instance whose only position
    /// is here runs, and what it always starts is started. (Of several in one
    /// cell, one may stop another first; what they start is alike, so one
    /// that runs stands for one that does not.)
    fn run(&self, abs: &mut Abs, n: NodeId, from: Region, in_order: bool) -> bool {
        let facts = &self.design.nodes[n.0 as usize];
        let key = Self::due(n, from);
        let forker = abs.forker;
        let mut grew = false;
        for s in self
            .template(n)
            .into_iter()
            .flat_map(|p| self.slots(forker, p))
        {
            if !abs.tracked[s].contains(&Pos::Pending(key)) {
                continue;
            }
            let sure = in_order && abs.tracked[s].len() == 1;
            grew |= self.effects(abs, n, from, Some(slot_id(s)), sure);
            let positions = &mut abs.tracked[s];
            for &k in &facts.may_wait {
                grew |= add(positions, Pos::Waiting(k));
            }
            if facts.may_end {
                grew |= add(positions, Pos::Ended);
            }
        }
        if abs.events.contains(&key) {
            let running = self.template(n).map(|p| self.running_id(p));
            grew |= self.effects(abs, n, from, running, false);
            if running.is_some() {
                for &k in &facts.may_wait {
                    grew |= abs.spawned_wait.insert(k);
                }
            }
        }
        grew
    }

    /// Calls every effect `n`'s facts declare, for `instance`, through the
    /// reference's [`Fx`]: what its checks and region rules forbid is left
    /// out, and the rest lands where the reference puts it. `sure`: the run is
    /// sure to happen. Returns whether anything was added.
    fn effects(
        &self,
        abs: &mut Abs,
        n: NodeId,
        from: Region,
        instance: Option<InstanceId>,
        sure: bool,
    ) -> bool {
        let facts = &self.design.nodes[n.0 as usize];
        let forker = abs.forker;
        let mut state = AbsState {
            x: self,
            abs,
            node: n,
            running: instance,
            sure,
            grew: false,
        };
        let mut fx = Fx::new(&mut state, self.design, n, instance, Phase::Slot(from));
        for &(e, kinds) in &facts.may_events {
            fx.event(e, kinds);
        }
        for &(m, region, delay) in &facts.may_schedule {
            let delay = match delay {
                Delay::Zero => 0,
                Delay::Const(c) => c.get(),
                // A value no fixed site admits: it forks, as any such does.
                Delay::Dynamic => (1..)
                    .find(|&v| lands(facts, m, region, v, None).is_none())
                    .expect("finitely many sites"),
            };
            fx.schedule(m, delay, region, None);
        }
        for &(m, _) in &facts.may_spawn {
            fx.spawn(m);
        }
        for &m in &facts.may_interrupt {
            let p = self.template(m).expect("validated");
            for target in self.others(forker, p, instance) {
                fx.interrupt(target, Some(m));
            }
        }
        for &p in &facts.may_kill {
            for target in self.others(forker, p, instance) {
                fx.interrupt(target, None);
            }
        }
        drop(fx);
        state.grew
    }

    /// The instances of template `p` a run for `running` may interrupt: its
    /// slots' but the running one, and its spawned class.
    fn others(
        &self,
        forker: Option<ProcessId>,
        p: ProcessId,
        running: Option<InstanceId>,
    ) -> impl Iterator<Item = InstanceId> + '_ {
        let slots = self
            .slots(forker, p)
            .map(slot_id)
            .filter(move |&i| Some(i) != running);
        let class = self.sources.class[p.0 as usize].then(|| self.class_id(p));
        slots.chain(class)
    }

    /// The id the explorer gives the spawned class of `p`.
    fn class_id(&self, p: ProcessId) -> InstanceId {
        InstanceId(self.sources.list.len() as u64 + 1 + u64::from(p.0))
    }

    /// The id the explorer gives a running instance of the spawned class of
    /// `p`, told apart from the others so `Fx` sees it interrupt them.
    fn running_id(&self, p: ProcessId) -> InstanceId {
        let templates = self.design.process_regions.len() as u64;
        InstanceId(self.sources.list.len() as u64 + 1 + templates + u64::from(p.0))
    }

    /// What an explorer instance id stands for.
    fn class(&self, id: InstanceId) -> Class {
        let slots = self.sources.list.len() as u64 + 1;
        let templates = self.design.process_regions.len() as u64;
        match id.0 {
            i if i < slots => Class::Slot(i as usize),
            i if i < slots + 2 * templates => {
                Class::Spawned(ProcessId(((i - slots) % templates) as u32))
            }
            _ => Class::Fresh,
        }
    }
}

/// The id the explorer gives the instance of slot `s`.
fn slot_id(s: usize) -> InstanceId {
    InstanceId(s as u64)
}

/// What an explorer instance id stands for.
enum Class {
    /// The instance of a slot: a source's, or the forker.
    Slot(usize),
    /// An instance of the template's spawned class.
    Spawned(ProcessId),
    /// One a spawn just made, before it starts.
    Fresh,
}

/// The reference's state as the facts describe it: every effect is one a run
/// may make, so each adds a position or a key and none removes one, but for a
/// sure start.
struct AbsState<'x, 'a> {
    x: &'x Explorer<'a>,
    abs: &'x mut Abs,
    /// The node running.
    node: NodeId,
    /// The instance it runs for.
    running: Option<InstanceId>,
    /// Whether the run is sure to happen.
    sure: bool,
    /// Whether an effect added anything.
    grew: bool,
}

impl AbsState<'_, '_> {
    /// Slot `s`'s instance may be at `p`.
    fn place(&mut self, s: usize, p: Pos) {
        self.grew |= add(&mut self.abs.tracked[s], p);
    }

    /// An event of no slot's instance may be pending at `key`.
    fn hold(&mut self, key: Key) {
        self.grew |= self.abs.events.insert(key);
    }
}

impl EngineState<()> for AbsState<'_, '_> {
    /// Keys are relative to the current slot.
    fn now(&self) -> u64 {
        0
    }

    fn template(&self, instance: InstanceId) -> Option<ProcessId> {
        match self.x.class(instance) {
            Class::Slot(s) => {
                let tracked = &self.abs.tracked[s];
                let live = tracked
                    .iter()
                    .any(|&q| !matches!(q, Pos::Ended | Pos::Unborn));
                live.then(|| self.x.slot_template(self.abs.forker, s))
                    .flatten()
            }
            Class::Spawned(p) => Some(p),
            Class::Fresh => None,
        }
    }

    /// An instance waiting at a satisfied control may resume, in this
    /// timeline, where its template resumes.
    fn wake(&mut self, id: EventId, edges: EdgeSet) {
        let x = self.x;
        for w in x.plan.wakes(id) {
            if !w.accepts.intersects(edges) {
                continue;
            }
            let woken = Key {
                delta: 0,
                region: x.region_of(w.process),
                node: x.plan.node[w.resume as usize],
            };
            for s in x.slots(self.abs.forker, w.process) {
                if self.abs.tracked[s].contains(&Pos::Waiting(w.control)) {
                    self.place(s, Pos::Pending(woken));
                }
            }
            if self.abs.spawned_wait.contains(&w.control) {
                self.hold(woken);
            }
        }
    }

    fn push(
        &mut self,
        by: &sched_model::Node,
        delay: u64,
        region: Region,
        node: NodeId,
        own: Option<InstanceId>,
        _: Option<()>,
    ) {
        let pos = match lands(by, node, region, delay, self.x.far) {
            Some(delta) => Pos::Pending(Key {
                delta,
                region,
                node,
            }),
            None => Pos::Away,
        };
        match (own.map(|i| self.x.class(i)), pos) {
            (Some(Class::Slot(s)), pos) => {
                self.place(s, pos);
            }
            (_, Pos::Pending(key)) => {
                self.hold(key);
            }
            _ => {}
        }
    }

    fn fresh_instance(&mut self) -> InstanceId {
        InstanceId(u64::MAX)
    }

    /// The instance the site's source starts, for each source the running
    /// instance may be; one of the target's spawned class for any other. A
    /// sure run of a source that always spawns there starts it for sure: the
    /// site runs once per instance of the source, so it had not started.
    fn start(&mut self, _: InstanceId, target: NodeId) {
        let x = self.x;
        let p = x.template(target).expect("validated");
        let key = Key {
            delta: 0,
            region: x.region_of(p),
            node: target,
        };
        let sources = x.sources.list.len();
        let one;
        let (parents, mut class): (&[usize], bool) = match self.running.map(|i| x.class(i)) {
            Some(Class::Slot(s)) if s < sources => {
                one = [s];
                (&one, false)
            }
            Some(Class::Slot(_)) => {
                let q = self.abs.forker.expect("a forker slot runs").0 as usize;
                (&x.sources.of[q], x.sources.class[q])
            }
            _ => (&[], true),
        };
        let (mut children, mut last) = (0, 0);
        for &parent in parents {
            match x.sources.child.get(&(parent, self.node, target)) {
                Some(&c) => {
                    self.place(c, Pos::Pending(key));
                    (children, last) = (children + 1, c);
                }
                None => class = true,
            }
        }
        let always = x.design.nodes[self.node.0 as usize]
            .may_spawn
            .contains(&(target, Spawns::Always));
        // Started for sure: it is here, and not unborn.
        if self.sure && always && children == 1 && !class {
            self.abs.tracked[last] = Rc::new(BTreeSet::from([Pos::Pending(key)]));
        }
        if class {
            self.hold(key);
        }
    }

    fn interrupt(&mut self, instance: InstanceId, then: Option<NodeId>) {
        let Some(p) = self.template(instance) else {
            return;
        };
        let moved = then.map(|node| Key {
            delta: 0,
            region: self.x.region_of(p),
            node,
        });
        match (self.x.class(instance), moved) {
            (Class::Slot(s), Some(key)) => {
                self.place(s, Pos::Pending(key));
            }
            (Class::Slot(s), None) => {
                self.place(s, Pos::Ended);
            }
            (_, Some(key)) => {
                self.hold(key);
            }
            (_, None) => {}
        }
    }
}
