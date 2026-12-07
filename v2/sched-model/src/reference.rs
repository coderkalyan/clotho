// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The 4.5 reference algorithm, followed literally. Choices the LRM leaves
//! open (4.7, 9.2.3) go to a [`Choose`], so one design can be run under many
//! legal orders.
//!
//! Cost: a pick, a schedule and a run's bookkeeping are O(1); an event is
//! O(event controls that wait on it). Memory is the design plus the events in
//! flight; the scheduler keeps no history, since compute sees every run and
//! every event it reports.

use std::collections::{BTreeMap, VecDeque};

use crate::{
    Compute, ControlId, Design, EdgeSet, Effects, EventId, Exit, Few, Node, NodeId, Region,
};

/// Picks among the events the LRM lets run next.
pub trait Choose {
    /// Returns an index below `n`, which is at least 2; `node(i)` is the node
    /// of candidate `i`. Candidate 0 is the oldest NBA update if the region
    /// holds one, else the oldest event.
    fn pick(&mut self, n: usize, node: &dyn Fn(usize) -> NodeId) -> usize;
}

/// Always picks candidate 0: NBA updates first, then events in the order
/// they were scheduled.
#[derive(Clone, Copy, Debug, Default)]
pub struct Fifo;

impl Choose for Fifo {
    fn pick(&mut self, _: usize, _: &dyn Fn(usize) -> NodeId) -> usize {
        0
    }
}

/// Picks pseudo-randomly from a seed with SplitMix64 (Steele, Lea and Flood,
/// "Fast splittable pseudorandom number generators", OOPSLA 2014; constants
/// as in Vigna's reference `splitmix64.c` and Java's `SplittableRandom`). The
/// state is a counter, so every seed gives a full-period stream.
#[derive(Clone, Copy, Debug)]
pub struct Seeded(u64);

impl Seeded {
    /// A chooser for `seed`; every seed is valid.
    pub fn new(seed: u64) -> Self {
        Self(seed)
    }
}

impl Choose for Seeded {
    fn pick(&mut self, n: usize, _: &dyn Fn(usize) -> NodeId) -> usize {
        self.0 = self.0.wrapping_add(0x9e37_79b9_7f4a_7c15);
        let mut z = self.0;
        z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
        z ^= z >> 31;
        (z % n as u64) as usize
    }
}

/// An index below `n` from `choose`, if there is a choice.
fn pick(choose: &mut dyn Choose, n: usize, node: &dyn Fn(usize) -> NodeId) -> usize {
    if n == 1 {
        return 0;
    }
    let k = choose.pick(n, node);
    assert!(k < n, "chooser picked {k} of {n}");
    k
}

/// Bounds on a simulation; reaching one is an [`Error`].
#[derive(Clone, Copy, Debug)]
pub struct Limits {
    /// Node runs in the whole simulation.
    pub runs: u64,
    /// Node runs in one time slot; a zero-delay loop reaches it.
    pub runs_per_slot: u64,
}

/// Why simulation ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum End {
    /// `$finish` ran.
    Finish,
    /// No event was left. 9.2.3 calls this an implicit `$finish`.
    Quiescent,
}

/// A rule the design broke, or a limit it reached.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Error {
    /// [`Limits::runs`].
    RunLimit,
    /// [`Limits::runs_per_slot`].
    SlotLimit,
    /// A store in the Postponed region changed the variable or net, or
    /// triggered the named event (4.4.2.9).
    PostponedWrite(EventId),
    /// The Postponed region scheduled the node into an earlier region of its
    /// slot (4.4.2.9).
    PostponedSchedule(NodeId, Region),
    /// The node was scheduled past the last time a 64-bit `time` holds (6.11,
    /// 9.4.1). The LRM does not say what happens there, so it is refused.
    TimeOverflow(NodeId),
}

/// The result of [`simulate`].
#[derive(Debug)]
pub struct Run<C> {
    /// How simulation ended.
    pub result: Result<End, Error>,
    /// The time it ended at.
    pub time: u64,
    /// The compute, with whatever state it ended in.
    pub compute: C,
}

/// Simulates `design` with `compute`, taking every open choice from `choose`.
///
/// # Panics
///
/// If `design` is malformed ([`Design::validate`]) or a run leaves its node's
/// facts: an undeclared event or schedule, a control not in `may_wait`, or an
/// [`Exit`] that disagrees with the run's schedules.
pub fn simulate<C: Compute>(
    design: &Design,
    compute: C,
    choose: &mut dyn Choose,
    limits: Limits,
) -> Run<C> {
    design.validate();
    let mut sim = Sim {
        core: Core {
            design,
            waiters: waiters(design),
            now: 0,
            slot: Slot::new(),
            later: BTreeMap::new(),
            procs: vec![State::Pending; design.process_regions.len()],
        },
        compute,
        choose,
        limits,
        runs: 0,
        slot_runs: 0,
    };
    for &n in &design.initial {
        let p = design.nodes[n.0 as usize].process.expect("validated");
        sim.core
            .push(n, 0, design.process_regions[p.0 as usize], None);
    }
    let result = sim.simulation();
    Run {
        result,
        time: sim.core.now,
        compute: sim.compute,
    }
}

/// For each event, the event controls that wait on it, with what they accept.
fn waiters(design: &Design) -> Vec<Few<(ControlId, EdgeSet)>> {
    let mut by_event: Vec<Few<(ControlId, EdgeSet)>> = Vec::new();
    for (k, control) in design.controls.iter().enumerate() {
        for &(id, accepts) in &control.events {
            let e = id.0 as usize;
            if by_event.len() <= e {
                by_event.resize_with(e + 1, Few::new);
            }
            by_event[e].push((ControlId(k as u32), accepts));
        }
    }
    by_event
}

/// The regions 4.5 iterates over while the active region set runs, the Active
/// region first: [Active ... Post-Observed].
const ACTIVE_LOOP: [Region; 8] = [
    Region::Active,
    Region::Inactive,
    Region::PreNba,
    Region::Nba,
    Region::PostNba,
    Region::PreObserved,
    Region::Observed,
    Region::PostObserved,
];

/// The reactive region set, the Reactive region first: [Reactive ...
/// Post-Re-NBA].
const REACTIVE_LOOP: [Region; 5] = [
    Region::Reactive,
    Region::ReInactive,
    Region::PreReNba,
    Region::ReNba,
    Region::PostReNba,
];

/// A scheduled event.
struct Event<A> {
    node: NodeId,
    arg: Option<A>,
}

/// The events of one region. Nonblocking assignment updates are kept apart,
/// in creation order (4.6 b); every other event in scheduling order.
struct Queue<A> {
    nba: VecDeque<Event<A>>,
    other: VecDeque<Event<A>>,
}

impl<A> Queue<A> {
    fn is_empty(&self) -> bool {
        self.nba.is_empty() && self.other.is_empty()
    }
}

/// The regions of one time slot.
struct Slot<A> {
    regions: [Queue<A>; Region::COUNT],
}

impl<A> Slot<A> {
    fn new() -> Self {
        Self {
            regions: std::array::from_fn(|_| Queue {
                nba: VecDeque::new(),
                other: VecDeque::new(),
            }),
        }
    }

    fn any(&self, regions: &[Region]) -> bool {
        regions.iter().any(|r| !self.regions[r.index()].is_empty())
    }

    /// 4.5: "R = first nonempty region in [...]; move events in R to the
    /// <first> region".
    fn promote(&mut self, regions: &[Region]) {
        let (&into, rest) = regions.split_first().expect("nonempty");
        debug_assert!(self.regions[into.index()].is_empty());
        if let Some(r) = rest.iter().find(|r| !self.regions[r.index()].is_empty()) {
            let (into, from) = (into.index(), r.index());
            let moved = std::mem::replace(
                &mut self.regions[from],
                Queue {
                    nba: VecDeque::new(),
                    other: VecDeque::new(),
                },
            );
            self.regions[into] = moved;
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum State {
    /// An event to run one of its nodes is scheduled or running.
    Pending,
    /// Waiting at an event control.
    Waiting(ControlId),
    /// Done.
    Ended,
}

/// Where a node runs.
#[derive(Clone, Copy, PartialEq, Eq)]
enum Phase {
    /// From the given region of the current slot.
    Slot(Region),
    /// As a final procedure, after the last slot.
    Final,
}

/// Scheduler state that a running node's effects change.
struct Core<'d, A> {
    design: &'d Design,
    /// Indexed by [`EventId`]; see [`waiters`].
    waiters: Vec<Few<(ControlId, EdgeSet)>>,
    now: u64,
    slot: Slot<A>,
    /// Events of later slots, in creation order. A flat list per time, since a
    /// full [`Slot`] per distinct time would cost every region's queues.
    later: BTreeMap<u64, Vec<(NodeId, Region, Option<A>)>>,
    procs: Vec<State>,
}

impl<A> Core<'_, A> {
    fn push(&mut self, node: NodeId, delay: u64, region: Region, arg: Option<A>) {
        if delay > 0 {
            let at = self.now.checked_add(delay).expect("checked by schedule");
            self.later.entry(at).or_default().push((node, region, arg));
            return;
        }
        let queue = &mut self.slot.regions[region.index()];
        let event = Event { node, arg };
        if region.is_nba() {
            queue.nba.push_back(event);
        } else {
            queue.other.push_back(event);
        }
    }

    /// 4.5 update event: "schedule evaluation event for any process sensitive to
    /// the object". A process is sensitive only while it waits (9.4.2, 15.5.2),
    /// and resumes once (9.4.2.1), so a wake ends its wait.
    fn wake(&mut self, id: EventId, edges: EdgeSet) {
        let design = self.design;
        let Some(waiting) = self.waiters.get(id.0 as usize) else {
            return;
        };
        for i in 0..waiting.len() {
            let (k, accepts) = self.waiters[id.0 as usize][i];
            let control = &design.controls[k.0 as usize];
            // A control no node may reach can resume a node of no process.
            let Some(p) = design.nodes[control.resume.0 as usize].process else {
                continue;
            };
            if accepts.intersects(edges) && self.procs[p.0 as usize] == State::Waiting(k) {
                self.procs[p.0 as usize] = State::Pending;
                self.push(
                    control.resume,
                    0,
                    design.process_regions[p.0 as usize],
                    None,
                );
            }
        }
    }
}

/// Collects one run's effects, checking each against the node's facts.
struct Fx<'a, 'd, A> {
    core: &'a mut Core<'d, A>,
    node: NodeId,
    facts: &'d Node,
    phase: Phase,
    /// Schedules of the running process's own nodes.
    own: u32,
    finished: bool,
    error: Option<Error>,
}

impl<A> Effects<A> for Fx<'_, '_, A> {
    fn event(&mut self, id: EventId, edges: EdgeSet) {
        assert!(
            !self.finished,
            "{:?} reported an event after $finish",
            self.node
        );
        assert!(
            self.facts.may_report(id, edges),
            "{:?} reported an undeclared event {edges:?} on {id:?}",
            self.node
        );
        match self.phase {
            // 9.2.3: no scheduled event runs after the final procedures, so
            // there is nothing to wake.
            Phase::Final => {}
            Phase::Slot(Region::Postponed) => {
                self.error.get_or_insert(Error::PostponedWrite(id));
            }
            Phase::Slot(_) => self.core.wake(id, edges),
        }
    }

    fn schedule(&mut self, node: NodeId, delay: u64, region: Region, arg: Option<A>) {
        assert!(!self.finished, "{:?} scheduled after $finish", self.node);
        assert!(
            self.facts.may_schedule_after(node, region, delay),
            "{:?} scheduled undeclared {node:?} into {region:?} after {delay}",
            self.node
        );
        if self.core.design.nodes[node.0 as usize].process.is_some() {
            self.own += 1;
        }
        match self.phase {
            Phase::Final => {}
            Phase::Slot(Region::Postponed) if delay == 0 && region != Region::Postponed => {
                self.error
                    .get_or_insert(Error::PostponedSchedule(node, region));
            }
            Phase::Slot(_) if self.core.now.checked_add(delay).is_none() => {
                self.error.get_or_insert(Error::TimeOverflow(node));
            }
            Phase::Slot(_) => self.core.push(node, delay, region, arg),
        }
    }

    fn now(&self) -> u64 {
        self.core.now
    }

    fn finish(&mut self) {
        self.finished = true;
    }
}

struct Sim<'d, 'c, C: Compute> {
    core: Core<'d, C::Arg>,
    compute: C,
    choose: &'c mut dyn Choose,
    limits: Limits,
    runs: u64,
    slot_runs: u64,
}

impl<C: Compute> Sim<'_, '_, C> {
    /// 4.5 execute_simulation, then the final procedures (9.2.3).
    fn simulation(&mut self) -> Result<End, Error> {
        let end = loop {
            if self.time_slot()? {
                break End::Finish;
            }
            debug_assert!(self.core.slot.regions.iter().all(Queue::is_empty));
            let Some((time, events)) = self.core.later.pop_first() else {
                break End::Quiescent;
            };
            self.core.now = time;
            for (node, region, arg) in events {
                self.core.push(node, 0, region, arg);
            }
        };
        self.finals()?;
        Ok(end)
    }

    /// 4.5 execute_time_slot. Returns whether `$finish` ran.
    fn time_slot(&mut self) -> Result<bool, Error> {
        self.slot_runs = 0;
        if self.region(Region::Preponed)? || self.region(Region::PreActive)? {
            return Ok(true);
        }
        let pre_postponed = Region::PrePostponed.index();
        while self.core.slot.any(&ACTIVE_LOOP)
            || self.core.slot.any(&REACTIVE_LOOP)
            || !self.core.slot.regions[pre_postponed].is_empty()
        {
            while self.core.slot.any(&ACTIVE_LOOP) {
                if self.region(Region::Active)? {
                    return Ok(true);
                }
                self.core.slot.promote(&ACTIVE_LOOP);
            }
            // 4.5: once the reactive region set runs, the active region set
            // does not resume until the reactive set is empty.
            while self.core.slot.any(&REACTIVE_LOOP) {
                if self.region(Region::Reactive)? {
                    return Ok(true);
                }
                self.core.slot.promote(&REACTIVE_LOOP);
            }
            if !self.core.slot.any(&ACTIVE_LOOP) && self.region(Region::PrePostponed)? {
                return Ok(true);
            }
        }
        self.region(Region::Postponed)
    }

    /// 4.5 execute_region. Returns whether `$finish` ran.
    fn region(&mut self, region: Region) -> Result<bool, Error> {
        while let Some(event) = self.next(region) {
            if self.run(event.node, event.arg, Phase::Slot(region))? {
                return Ok(true);
            }
        }
        Ok(false)
    }

    /// 4.5 "E = any event from region", except that nonblocking assignment
    /// updates are performed in the order they were created (4.6 b).
    ///
    /// Interpretation: 4.6 b orders the updates among themselves only. An
    /// evaluation event an update scheduled, or any other event moved into
    /// the region, may run between two updates.
    ///
    /// The candidates are the oldest update, if any, then every other event in
    /// scheduling order. A pick of another event swaps it with the oldest, so
    /// [`Fifo`] keeps scheduling order and every pick is O(1).
    fn next(&mut self, region: Region) -> Option<Event<C::Arg>> {
        let queue = &self.core.slot.regions[region.index()];
        let has_nba = usize::from(!queue.nba.is_empty());
        let n = has_nba + queue.other.len();
        if n == 0 {
            return None;
        }
        let node = |i: usize| match i.checked_sub(has_nba) {
            None => queue.nba[0].node,
            Some(j) => queue.other[j].node,
        };
        let k = pick(&mut *self.choose, n, &node);
        let queue = &mut self.core.slot.regions[region.index()];
        if k < has_nba {
            return queue.nba.pop_front();
        }
        queue.other.swap(0, k - has_nba);
        queue.other.pop_front()
    }

    /// 9.2.3: every final procedure once, in an arbitrary order, until one
    /// calls `$finish`.
    fn finals(&mut self) -> Result<(), Error> {
        // Final procedures run after the last slot, outside its budget.
        self.slot_runs = 0;
        let mut left: VecDeque<NodeId> = self.core.design.finals.iter().copied().collect();
        while !left.is_empty() {
            let k = pick(&mut *self.choose, left.len(), &|i| left[i]);
            left.swap(0, k);
            let node = left.pop_front().expect("nonempty");
            if self.run(node, None, Phase::Final)? {
                break;
            }
        }
        Ok(())
    }

    /// Runs one node and applies how it ended. Returns whether `$finish` ran.
    fn run(&mut self, node: NodeId, arg: Option<C::Arg>, phase: Phase) -> Result<bool, Error> {
        self.runs += 1;
        self.slot_runs += 1;
        if self.runs > self.limits.runs {
            return Err(Error::RunLimit);
        }
        if self.slot_runs > self.limits.runs_per_slot {
            return Err(Error::SlotLimit);
        }
        let design = self.core.design;
        let facts = &design.nodes[node.0 as usize];
        if let Some(p) = facts.process {
            assert_eq!(
                self.core.procs[p.0 as usize],
                State::Pending,
                "{node:?} runs but {p:?} is not pending"
            );
        }
        let mut fx = Fx {
            core: &mut self.core,
            node,
            facts,
            phase,
            own: 0,
            finished: false,
            error: None,
        };
        let exit = self.compute.run(node, arg, &mut fx);
        let (own, finished, error) = (fx.own, fx.finished, fx.error);
        if let Some(error) = error {
            return Err(error);
        }
        if finished {
            return Ok(true);
        }
        let Some(p) = facts.process else {
            assert_eq!(
                exit,
                Exit::End,
                "{node:?} is no process segment but did not end"
            );
            return Ok(false);
        };
        let state = match exit {
            Exit::Wait(k) => {
                assert!(
                    facts.may_wait.contains(&k),
                    "{node:?} waits at undeclared {k:?}"
                );
                assert_eq!(own, 0, "{node:?} waits but scheduled its process");
                State::Waiting(k)
            }
            Exit::Yield => {
                assert_eq!(own, 1, "{node:?} yielded without exactly one continuation");
                State::Pending
            }
            Exit::End => {
                assert_eq!(own, 0, "{node:?} ended but scheduled its process");
                State::Ended
            }
        };
        self.core.procs[p.0 as usize] = state;
        Ok(false)
    }
}
