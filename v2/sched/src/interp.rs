// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Runs a [`Schedule`] over compute: the reference's engine
//! ([`sched_model::engine`]) over a store whose events wait in the schedule's
//! cells and run in its walks' order. It checks every claim the schedule
//! makes: a state's cells, a walk leaving its region empty, a cell for
//! everything a run makes pending.
//!
//! Instances, tickets, waits and every rule of a run are the engine's, so
//! instances are numbered as in the reference and a replay can compare runs
//! one by one.

use std::collections::{HashMap, VecDeque};

use sched_model::engine::{Candidate, Event, Exec, Queues, simulate_with};
use sched_model::{Design, Error, Limits, Node, Region, Run};

use crate::ir::{
    Advance, Cell, CellId, GraphId, Item, Next, Presence, Schedule, StateId, Step, WalkId, lands,
};

/// Simulates `design` with `compute` by `schedule`.
///
/// # Panics
///
/// If the schedule is wrong for the design: a cell holds a live event its
/// state does not claim, a [`Presence::Definite`] cell holds none, a run makes
/// an event pending where the timeline's graph has no cell, a walk leaves an
/// event in its region, or an edge leads nowhere. As [`sched_model::simulate`],
/// if a run leaves its node's facts.
pub fn execute<C: sched_model::Compute>(
    design: &Design,
    schedule: &Schedule,
    compute: C,
    limits: Limits,
) -> Run<C> {
    let index = schedule
        .graphs
        .iter()
        .map(|g| {
            g.cells
                .iter()
                .enumerate()
                .map(|(i, &c)| (c, CellId(i as u32)))
                .collect()
        })
        .collect();
    let walk_cells = schedule
        .graphs
        .iter()
        .map(|g| {
            (0..g.walks.len())
                .map(|w| {
                    let mut cells = Vec::new();
                    collect_cells(&g.walks, WalkId(w as u32), &mut cells);
                    cells
                })
                .collect()
        })
        .collect();
    let dynamic = schedule
        .dynamic
        .iter()
        .map(|d| ((d.node, d.region), d.graph))
        .collect();
    let mut store = Timelines {
        schedule,
        index,
        walk_cells,
        dynamic,
        now: 0,
        timelines: Vec::new(),
        next_stamp: 0,
        current: 0,
        forked: Vec::new(),
    };
    store.timelines.push(Timeline::new(schedule, GraphId(0), 0));
    simulate_with(design, store, compute, limits)
}

/// The cells of a walk's run items, nested walks included.
fn collect_cells(walks: &[Vec<Item>], walk: WalkId, out: &mut Vec<CellId>) {
    for item in &walks[walk.0 as usize] {
        match *item {
            Item::Run(c) | Item::Log(c) => out.push(c),
            Item::Loop { walk, .. } => collect_cells(walks, walk, out),
        }
    }
}

/// A pending event; `stamp` orders creation across timelines.
struct Ev<A> {
    event: Event<A>,
    stamp: u64,
}

struct Timeline<A> {
    graph: GraphId,
    /// `None` until the timeline starts, at its base time, by its graph's
    /// [`crate::Graph::start`].
    state: Option<StateId>,
    /// The time of Δ = 0.
    base: u64,
    /// Indexed by [`CellId`].
    cells: Vec<VecDeque<Ev<A>>>,
}

impl<A> Timeline<A> {
    fn new(schedule: &Schedule, graph: GraphId, base: u64) -> Self {
        let g = &schedule.graphs[graph.0 as usize];
        Self {
            graph,
            state: None,
            base,
            cells: g.cells.iter().map(|_| VecDeque::new()).collect(),
        }
    }
}

/// How a walk ended.
enum Flow {
    Finish,
    /// Whether a loop left events for another wave.
    Done(bool),
}

type Cx<'a, 's, A> = dyn Exec<Timelines<'s, A>, A> + 'a;

/// The schedule's store: its timelines and their cells.
struct Timelines<'s, A> {
    schedule: &'s Schedule,
    /// Per graph: each cell's id.
    index: Vec<HashMap<Cell, CellId>>,
    /// Per graph, per walk: its cells.
    walk_cells: Vec<Vec<Vec<CellId>>>,
    /// The graph of each forking schedule's timeline.
    dynamic: HashMap<(sched_model::NodeId, Region), GraphId>,
    now: u64,
    timelines: Vec<Timeline<A>>,
    next_stamp: u64,
    /// The timeline whose event runs: what it makes pending joins it.
    current: usize,
    /// Timelines a run started at the current time, entered once it returns.
    /// Their first event is still live then: a run schedules its own
    /// continuation once, or calls `$finish`, which ends simulation before
    /// anything is entered.
    forked: Vec<usize>,
}

impl<'s, A> Timelines<'s, A> {
    fn any_live(&self, cx: &Cx<'_, 's, A>, t: usize, cells: &[CellId]) -> bool {
        let cells_of = &self.timelines[t].cells;
        cells
            .iter()
            .any(|c| cells_of[c.0 as usize].iter().any(|ev| cx.live(&ev.event)))
    }

    /// Whether one of walk `walk`'s cells holds a live event in timeline `t`.
    fn walk_live(&self, cx: &Cx<'_, 's, A>, t: usize, walk: WalkId) -> bool {
        let graph = self.timelines[t].graph;
        self.any_live(cx, t, &self.walk_cells[graph.0 as usize][walk.0 as usize])
    }

    /// The cell of timeline `t` for an event of `node` `delta` after its
    /// current slot in `region`.
    fn cell(&self, t: usize, delta: u64, region: Region, node: sched_model::NodeId) -> CellId {
        let graph = self.timelines[t].graph;
        let key = Cell {
            delta,
            region,
            node: (!region.is_nba()).then_some(node),
        };
        *self.index[graph.0 as usize].get(&key).unwrap_or_else(|| {
            panic!("{graph:?} has no cell for {node:?} at {delta} in {region:?}")
        })
    }

    fn put(&mut self, t: usize, delta: u64, region: Region, ev: Ev<A>) {
        let c = self.cell(t, delta, region, ev.event.node);
        self.timelines[t].cells[c.0 as usize].push_back(ev);
    }

    /// Enters the timelines runs started at the current time.
    fn enter_forked(&mut self, cx: &Cx<'_, 's, A>) {
        for t in std::mem::take(&mut self.forked) {
            let graph = self.timelines[t].graph;
            let start = &self.schedule.graphs[graph.0 as usize].start;
            self.goto(cx, t, start);
        }
    }

    /// Moves timeline `t` to `state`, checking the state's claims and
    /// dropping the events interrupts left stale.
    fn enter(&mut self, cx: &Cx<'_, 's, A>, t: usize, state: StateId) {
        let graph = self.timelines[t].graph;
        let g = &self.schedule.graphs[graph.0 as usize];
        let claims = &g.states[state.0 as usize].claims;
        let timeline = &mut self.timelines[t];
        for (i, cell) in timeline.cells.iter_mut().enumerate() {
            cell.retain(|ev| cx.live(&ev.event));
            let claim = claims
                .iter()
                .find(|&&(c, _)| c.0 as usize == i)
                .map(|&(_, p)| p);
            match claim {
                None => assert!(
                    cell.is_empty(),
                    "{graph:?} {state:?}: cell {i} holds an event it does not claim"
                ),
                Some(Presence::Definite) => assert!(
                    !cell.is_empty(),
                    "{graph:?} {state:?}: definite cell {i} is empty"
                ),
                Some(Presence::Maybe) => {}
            }
        }
        timeline.state = Some(state);
    }

    /// The leaf of `next` the timeline's cells select.
    fn eval<'n>(&self, cx: &Cx<'_, 's, A>, t: usize, mut next: &'n Next) -> &'n Next {
        while let Next::If {
            cell,
            then,
            otherwise,
        } = next
        {
            next = if self.any_live(cx, t, &[*cell]) {
                then
            } else {
                otherwise
            };
        }
        next
    }

    /// Takes a leaf of a pass's or an advance's edge: a state of this slot.
    fn goto(&mut self, cx: &Cx<'_, 's, A>, t: usize, next: &Next) {
        match self.eval(cx, t, next) {
            &Next::Goto(state) => self.enter(cx, t, state),
            other => panic!("timeline {t}: {other:?} inside a slot"),
        }
    }

    /// The pass of timeline `t`'s state, if it is at one in the current slot.
    fn desire(&self, t: usize) -> Option<Region> {
        if self.timelines[t].base != self.now {
            return None;
        }
        match self.step(t)? {
            Step::Pass(pass) => Some(pass.from),
            Step::End(_) => None,
        }
    }

    /// The step of timeline `t`'s state, once it has started.
    fn step(&self, t: usize) -> Option<&'s Step> {
        let schedule: &'s Schedule = self.schedule;
        let timeline = &self.timelines[t];
        let state = timeline.state?;
        Some(&schedule.graphs[timeline.graph.0 as usize].states[state.0 as usize].step)
    }

    /// The pass timeline `t` is at.
    fn pass_of(&self, t: usize) -> &'s crate::ir::Pass {
        match self.step(t) {
            Some(Step::Pass(pass)) => pass,
            _ => unreachable!("timeline {t} is at a pass"),
        }
    }

    /// 4.5's promotion for timeline `t`'s pass.
    fn promote(&mut self, cx: &Cx<'_, 's, A>, t: usize) {
        let pass = self.pass_of(t);
        let cells = &mut self.timelines[t].cells;
        for &(from, to) in &pass.promote {
            let moved = std::mem::take(&mut cells[from.0 as usize]);
            let into = &mut cells[to.0 as usize];
            assert!(
                into.iter().all(|ev| !cx.live(&ev.event)),
                "timeline {t}: promotion into a cell that holds events"
            );
            *into = moved;
        }
    }

    /// Checks that timeline `t`'s pass left the region it ran in empty (what
    /// it scheduled into the promoted region again waits for the next
    /// promotion), then takes the pass's edge.
    fn end(&mut self, cx: &Cx<'_, 's, A>, t: usize) {
        let timeline = &self.timelines[t];
        let g = &self.schedule.graphs[timeline.graph.0 as usize];
        let pass = self.pass_of(t);
        for (i, cell) in g.cells.iter().enumerate() {
            if cell.delta == 0 && cell.region == pass.region() {
                assert!(
                    timeline.cells[i].iter().all(|ev| !cx.live(&ev.event)),
                    "{:?} {:?}: the pass left cell {i} pending",
                    timeline.graph,
                    timeline.state
                );
            }
        }
        self.goto(cx, t, &pass.next);
    }

    /// When timeline `t` has its next events, and the advance it takes there;
    /// `None` if it has none left.
    fn next_time(&self, cx: &Cx<'_, 's, A>, t: usize) -> Option<(u64, Option<&'s Advance>)> {
        let timeline = &self.timelines[t];
        match self.step(t) {
            // Not started: a timeline whose events were all interrupted has
            // no slot of its own.
            None => {
                let live = timeline.cells.iter().flatten().any(|ev| cx.live(&ev.event));
                live.then_some((timeline.base, None))
            }
            Some(Step::Pass(_)) => panic!("timeline {t} left its slot mid-pass"),
            Some(Step::End(next)) => match self.eval(cx, t, next) {
                Next::Advance(a) => Some((
                    timeline
                        .base
                        .checked_add(a.delta.get())
                        .expect("a scheduled time"),
                    Some(&**a),
                )),
                Next::Done => None,
                other => panic!("timeline {t}: {other:?} at the end of a slot"),
            },
        }
    }

    /// Takes advance `a` of timeline `t` into its next slot.
    fn take(&mut self, cx: &Cx<'_, 's, A>, t: usize, a: &Advance) {
        let mut old = std::mem::take(&mut self.timelines[t].cells);
        let g = &self.schedule.graphs[self.timelines[t].graph.0 as usize];
        let mut cells: Vec<VecDeque<Ev<A>>> = g.cells.iter().map(|_| VecDeque::new()).collect();
        for &(from, to) in &a.moves {
            cells[to.0 as usize] = std::mem::take(&mut old[from.0 as usize]);
        }
        for (i, cell) in old.iter().enumerate() {
            assert!(
                cell.iter().all(|ev| !cx.live(&ev.event)),
                "timeline {t}: the advance by {} drops cell {i}",
                a.delta
            );
        }
        let timeline = &mut self.timelines[t];
        timeline.base += a.delta.get();
        timeline.cells = cells;
        self.goto(cx, t, &a.then);
    }

    /// Runs one event of timeline `t` as code of `from`, then enters what it
    /// forked, unless it called `$finish`.
    fn run(
        &mut self,
        cx: &mut Cx<'_, 's, A>,
        t: usize,
        ev: Ev<A>,
        from: Region,
    ) -> Result<bool, Error> {
        self.current = t;
        let finished = cx.run(self, ev.event, from)?;
        if !finished {
            self.enter_forked(cx);
        }
        Ok(finished)
    }

    /// Runs the logs of `from` the timelines `at` promoted, oldest event first
    /// across all of them (4.6 b).
    fn merge(&mut self, cx: &mut Cx<'_, 's, A>, at: &[usize], from: Region) -> Result<bool, Error> {
        let region = from.runs_in();
        let logs: Vec<Option<CellId>> = at
            .iter()
            .map(|&t| {
                let graph = self.timelines[t].graph;
                self.index[graph.0 as usize]
                    .get(&Cell {
                        delta: 0,
                        region,
                        node: None,
                    })
                    .copied()
            })
            .collect();
        loop {
            let mut oldest: Option<(u64, usize, CellId)> = None;
            for (&t, log) in at.iter().zip(&logs) {
                let Some(c) = *log else { continue };
                if let Some(ev) = self.timelines[t].cells[c.0 as usize].front()
                    && oldest.is_none_or(|(s, ..)| ev.stamp < s)
                {
                    oldest = Some((ev.stamp, t, c));
                }
            }
            let Some((_, t, c)) = oldest else {
                return Ok(false);
            };
            let ev = self.timelines[t].cells[c.0 as usize]
                .pop_front()
                .expect("nonempty");
            if self.run(cx, t, ev, from)? {
                return Ok(true);
            }
        }
    }

    /// Timeline `t`'s pass: its walk, in waves until no loop leaves events,
    /// each event run as code of `from`, the region the pass promoted.
    fn walk_pass(&mut self, cx: &mut Cx<'_, 's, A>, t: usize, from: Region) -> Result<bool, Error> {
        let walk = self.pass_of(t).walk;
        loop {
            match self.walk(cx, t, walk, from)? {
                Flow::Finish => return Ok(true),
                Flow::Done(true) => {}
                Flow::Done(false) => return Ok(false),
            }
        }
    }

    fn walk(
        &mut self,
        cx: &mut Cx<'_, 's, A>,
        t: usize,
        walk: WalkId,
        from: Region,
    ) -> Result<Flow, Error> {
        let graph = self.timelines[t].graph;
        let g = &self.schedule.graphs[graph.0 as usize];
        let mut leftover = false;
        for item in &g.walks[walk.0 as usize] {
            match *item {
                Item::Run(c) | Item::Log(c) => {
                    let n = self.timelines[t].cells[c.0 as usize].len();
                    for _ in 0..n {
                        let ev = self.timelines[t].cells[c.0 as usize]
                            .pop_front()
                            .expect("counted");
                        if self.run(cx, t, ev, from)? {
                            return Ok(Flow::Finish);
                        }
                    }
                }
                Item::Loop { walk, settle } => {
                    for _ in 0..settle {
                        if !self.walk_live(cx, t, walk) {
                            break;
                        }
                        match self.walk(cx, t, walk, from)? {
                            Flow::Finish => return Ok(Flow::Finish),
                            Flow::Done(l) => leftover |= l,
                        }
                    }
                    leftover |= self.walk_live(cx, t, walk);
                }
            }
        }
        Ok(Flow::Done(leftover))
    }
}

impl<'s, A> Queues<A> for Timelines<'s, A> {
    fn push(&mut self, now: u64, delay: u64, region: Region, by: Option<&Node>, event: Event<A>) {
        self.next_stamp += 1;
        let ev = Ev {
            event,
            stamp: self.next_stamp,
        };
        let node = ev.event.node;
        match by.map_or(Some(delay), |by| {
            lands(by, node, region, delay, self.schedule.far)
        }) {
            Some(delta) => self.put(self.current, delta, region, ev),
            None => {
                let graph = *self
                    .dynamic
                    .get(&(node, region))
                    .unwrap_or_else(|| panic!("no timeline for {node:?} in {region:?}"));
                let at = now.checked_add(delay).expect("checked by schedule");
                self.timelines.push(Timeline::new(self.schedule, graph, at));
                let t = self.timelines.len() - 1;
                self.put(t, 0, region, ev);
                if at == now {
                    self.forked.push(t);
                }
            }
        }
    }

    fn begin(&mut self, cx: &dyn Exec<Self, A>) {
        let start = &self.schedule.graphs[0].start;
        self.goto(cx, 0, start);
    }

    fn holds(&self, region: Region) -> bool {
        (0..self.timelines.len()).any(|t| self.desire(t) == Some(region))
    }

    /// The pass of every timeline whose next pass runs the events of `from`.
    /// Their nonblocking assignment logs are merged by creation (4.6 b).
    fn pass(&mut self, from: Region, cx: &mut dyn Exec<Self, A>) -> Result<bool, Error> {
        let at: Vec<usize> = (0..self.timelines.len())
            .filter(|&t| self.desire(t) == Some(from))
            .collect();
        for &t in &at {
            self.promote(cx, t);
        }
        if from.is_nba() && at.len() > 1 && self.merge(cx, &at, from)? {
            return Ok(true);
        }
        for &t in &at {
            if self.walk_pass(cx, t, from)? {
                return Ok(true);
            }
            self.end(cx, t);
        }
        Ok(false)
    }

    fn advance(&mut self, cx: &dyn Exec<Self, A>) -> Option<u64> {
        let mut times = Vec::with_capacity(self.timelines.len());
        let mut t = 0;
        while t < self.timelines.len() {
            match self.next_time(cx, t) {
                Some(next) => {
                    times.push(next);
                    t += 1;
                }
                None => {
                    self.timelines.remove(t);
                }
            }
        }
        let time = times.iter().map(|&(at, _)| at).min()?;
        self.now = time;
        for (t, &(at, advance)) in times.iter().enumerate() {
            if at != time {
                continue;
            }
            match advance {
                Some(a) => self.take(cx, t, a),
                None => {
                    let graph = self.timelines[t].graph;
                    let start = &self.schedule.graphs[graph.0 as usize].start;
                    self.goto(cx, t, start);
                }
            }
        }
        Some(time)
    }

    fn stale(&mut self, _: u64, _: &dyn Fn(&Event<A>) -> bool) {}

    /// Final procedures in declaration order.
    fn pick(&mut self, _: usize, _: &dyn Fn(usize) -> Candidate) -> usize {
        0
    }
}
