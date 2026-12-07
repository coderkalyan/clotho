// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The 4.5 reference algorithm, followed literally. Choices the LRM leaves
//! open (4.7, 9.2.3) go to a [`Choose`], so one design can be run under many
//! legal orders.

use std::collections::BTreeMap;

use crate::{Compute, Design, EdgeSet, Effects, Exit, Node, NodeId, ParkId, Region, SigId};

/// Picks among the events the LRM lets run next.
pub trait Choose {
    /// Returns an index below `n`, which is at least 2.
    fn pick(&mut self, n: usize) -> usize;
}

/// Always picks the first candidate: candidates in the order they were
/// scheduled.
#[derive(Clone, Copy, Debug, Default)]
pub struct Fifo;

impl Choose for Fifo {
    fn pick(&mut self, _: usize) -> usize {
        0
    }
}

/// Picks pseudo-randomly from a seed (xorshift64*).
#[derive(Clone, Copy, Debug)]
pub struct Seeded(u64);

impl Seeded {
    /// A chooser for `seed`; every seed, 0 included, is valid.
    pub fn new(seed: u64) -> Self {
        Self(seed ^ 0x9e37_79b9_7f4a_7c15)
    }
}

impl Choose for Seeded {
    fn pick(&mut self, n: usize) -> usize {
        self.0 ^= self.0 >> 12;
        self.0 ^= self.0 << 25;
        self.0 ^= self.0 >> 27;
        (self.0.wrapping_mul(0x2545_f491_4f6c_dd1d) % n as u64) as usize
    }
}

/// Bounds on a simulation; reaching one is an [`Error`].
#[derive(Clone, Copy, Debug)]
pub struct Limits {
    /// Node runs in the whole simulation.
    pub runs: u64,
    /// Node runs in one time slot; a zero-delay loop reaches it.
    pub runs_per_slot: u64,
}

/// One observable step, in execution order.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Step {
    /// A node started running.
    Run {
        /// Simulation time.
        time: u64,
        /// The node.
        node: NodeId,
    },
    /// A running node reported an event.
    Event {
        /// Simulation time.
        time: u64,
        /// The signal.
        sig: SigId,
        /// Its kinds.
        edges: EdgeSet,
    },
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
    /// The signal changed in the Postponed region (4.4.2.9).
    PostponedWrite(SigId),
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
    /// Every step, in execution order.
    pub trace: Vec<Step>,
    /// The compute, with whatever state it ended in.
    pub compute: C,
}

/// Simulates `design` with `compute`, taking every open choice from `choose`.
///
/// # Panics
///
/// If `design` is malformed ([`Design::validate`]) or a run leaves its node's
/// facts: an undeclared event or schedule, a park not in `may_park`, or an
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
            now: 0,
            slot: Slot::new(),
            future: BTreeMap::new(),
            procs: vec![Proc::Pending; design.processes.len()],
            nba_seq: 0,
            trace: Vec::new(),
        },
        compute,
        choose,
        limits,
        runs: 0,
        slot_runs: 0,
    };
    for &n in &design.initial {
        let p = design.nodes[n.0 as usize].process.expect("validated");
        sim.core.push(n, 0, design.processes[p.0 as usize], None);
    }
    let result = sim.simulation();
    Run {
        result,
        time: sim.core.now,
        trace: sim.core.trace,
        compute: sim.compute,
    }
}

/// The regions 4.5 iterates over while the active region set runs, the Active
/// region first.
const ACTIVE_LOOP: [Region; 4] = [
    Region::Active,
    Region::Inactive,
    Region::Nba,
    Region::Observed,
];

/// The reactive region set, the Reactive region first.
const REACTIVE_LOOP: [Region; 3] = [Region::Reactive, Region::ReInactive, Region::ReNba];

/// A scheduled event.
struct Event<A> {
    node: NodeId,
    arg: Option<A>,
    /// For a nonblocking assignment update, its creation number (4.6 b).
    nba: Option<u64>,
}

/// The regions of one time slot, each in the order events were scheduled.
struct Slot<A> {
    regions: [Vec<Event<A>>; Region::COUNT],
}

impl<A> Slot<A> {
    fn new() -> Self {
        Self {
            regions: std::array::from_fn(|_| Vec::new()),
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
            let moved = std::mem::take(&mut self.regions[r.index()]);
            self.regions[into.index()] = moved;
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Proc {
    /// An event to run one of its nodes is scheduled or running.
    Pending,
    /// Waiting at an event control.
    Parked(ParkId),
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
    now: u64,
    slot: Slot<A>,
    future: BTreeMap<u64, Slot<A>>,
    procs: Vec<Proc>,
    nba_seq: u64,
    trace: Vec<Step>,
}

impl<A> Core<'_, A> {
    fn push(&mut self, node: NodeId, delay: u64, region: Region, arg: Option<A>) {
        let nba = region.is_nba().then(|| {
            self.nba_seq += 1;
            self.nba_seq
        });
        let slot = if delay == 0 {
            &mut self.slot
        } else {
            let at = self.now.checked_add(delay).expect("checked by schedule");
            self.future.entry(at).or_insert_with(Slot::new)
        };
        slot.regions[region.index()].push(Event { node, arg, nba });
    }

    /// 4.5 update event: "schedule evaluation event for any process sensitive to
    /// the object". A process is sensitive only while parked (9.4.2, 15.5.2),
    /// and resumes once (9.4.2.1), so a wake unparks it.
    fn wake(&mut self, sig: SigId, edges: EdgeSet) {
        for p in 0..self.procs.len() {
            let Proc::Parked(k) = self.procs[p] else {
                continue;
            };
            let park = &self.design.parks[k.0 as usize];
            if park
                .waits
                .iter()
                .any(|&(s, accepts)| s == sig && accepts.intersects(edges))
            {
                self.procs[p] = Proc::Pending;
                let region = self.design.processes[p];
                self.push(park.resume, 0, region, None);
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
    fn event(&mut self, sig: SigId, edges: EdgeSet) {
        assert!(
            !self.finished,
            "{:?} reported an event after $finish",
            self.node
        );
        assert!(
            edges.contains(EdgeSet::ANY),
            "{:?} reported an event on {sig:?} without ANY",
            self.node
        );
        assert!(
            self.facts
                .may_events
                .iter()
                .any(|&(s, may)| s == sig && may.contains(edges)),
            "{:?} reported an undeclared event {edges:?} on {sig:?}",
            self.node
        );
        let time = self.core.now;
        self.core.trace.push(Step::Event { time, sig, edges });
        match self.phase {
            // 9.2.3: no scheduled event runs after the final procedures, so
            // there is nothing to wake.
            Phase::Final => {}
            Phase::Slot(Region::Postponed) => {
                self.error.get_or_insert(Error::PostponedWrite(sig));
            }
            Phase::Slot(_) => self.core.wake(sig, edges),
        }
    }

    fn schedule(&mut self, node: NodeId, delay: u64, region: Region, arg: Option<A>) {
        assert!(!self.finished, "{:?} scheduled after $finish", self.node);
        assert!(
            self.facts
                .may_schedule
                .iter()
                .any(|&(n, r, when)| n == node && r == region && when.admits(delay)),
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
            debug_assert!(self.core.slot.regions.iter().all(Vec::is_empty));
            match self.core.future.pop_first() {
                Some((time, slot)) => {
                    self.core.now = time;
                    self.core.slot = slot;
                }
                None => break End::Quiescent,
            }
        };
        self.finals()?;
        Ok(end)
    }

    /// 4.5 execute_time_slot. Returns whether `$finish` ran.
    fn time_slot(&mut self) -> Result<bool, Error> {
        self.slot_runs = 0;
        if self.region(Region::Preponed)? {
            return Ok(true);
        }
        while self.core.slot.any(&ACTIVE_LOOP) || self.core.slot.any(&REACTIVE_LOOP) {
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
        }
        self.region(Region::Postponed)
    }

    /// 4.5 execute_region. Returns whether `$finish` ran.
    fn region(&mut self, region: Region) -> Result<bool, Error> {
        while let Some(i) = self.next(region) {
            let event = self.core.slot.regions[region.index()].remove(i);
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
    fn next(&mut self, region: Region) -> Option<usize> {
        let queue = &self.core.slot.regions[region.index()];
        let oldest = queue
            .iter()
            .enumerate()
            .filter_map(|(i, e)| e.nba.map(|seq| (seq, i)))
            .min()
            .map(|(_, i)| i);
        let candidates: Vec<usize> = (0..queue.len())
            .filter(|&i| queue[i].nba.is_none() || Some(i) == oldest)
            .collect();
        match candidates.len() {
            0 => None,
            n => Some(candidates[self.pick(n)]),
        }
    }

    /// An index below `n` from the chooser, if there is a choice.
    fn pick(&mut self, n: usize) -> usize {
        if n == 1 {
            return 0;
        }
        let k = self.choose.pick(n);
        assert!(k < n, "chooser picked {k} of {n}");
        k
    }

    /// 9.2.3: every final procedure once, in an arbitrary order, until one
    /// calls `$finish`.
    fn finals(&mut self) -> Result<(), Error> {
        // Final procedures run after the last slot, outside its budget.
        self.slot_runs = 0;
        let mut left = self.core.design.finals.clone();
        while !left.is_empty() {
            let k = self.pick(left.len());
            let node = left.remove(k);
            if self.run(node, None, Phase::Final)? {
                break;
            }
        }
        Ok(())
    }

    /// Runs one node and applies how it ended. Returns whether `$finish` ran.
    fn run(&mut self, node: NodeId, arg: Option<C::Arg>, phase: Phase) -> Result<bool, Error> {
        let time = self.core.now;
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
                Proc::Pending,
                "{node:?} runs but {p:?} is not pending"
            );
        }
        self.core.trace.push(Step::Run { time, node });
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
                    facts.may_park.contains(&k),
                    "{node:?} parked at undeclared {k:?}"
                );
                assert_eq!(own, 0, "{node:?} parked but scheduled its process");
                Proc::Parked(k)
            }
            Exit::Yield => {
                assert_eq!(own, 1, "{node:?} yielded without exactly one continuation");
                Proc::Pending
            }
            Exit::End => {
                assert_eq!(own, 0, "{node:?} ended but scheduled its process");
                Proc::Ended
            }
        };
        self.core.procs[p.0 as usize] = state;
        Ok(false)
    }
}
