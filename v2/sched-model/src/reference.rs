// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The 4.5 reference algorithm, followed literally. Choices the LRM leaves
//! open (4.7, 9.2.3) go to a [`Choose`], so one design can be run under many
//! legal orders.
//!
//! Cost: a pick, a schedule, a spawn, an interrupt and a run's bookkeeping
//! are O(1), the interrupt amortized; an event is O(event controls that wait
//! on it, plus instances it wakes). Memory is the design plus the live
//! instances and the events in flight, no more than half of a later slot's
//! events left stale by interrupts; the scheduler keeps no history, since
//! compute sees every run and every event it reports.

use std::collections::{BTreeMap, HashMap, VecDeque};

use crate::{
    Compute, ControlId, Design, EdgeSet, Effects, EventId, Exit, Few, InstanceId, Node, NodeId,
    ProcessId, Region,
};

/// Picks among the events the LRM lets run next.
pub trait Choose {
    /// Returns an index below `n`, which is at least 2; `candidate(i)` is
    /// candidate `i`. Candidate 0 is the oldest NBA update if the region holds
    /// one, else the oldest event.
    fn pick(&mut self, n: usize, candidate: &dyn Fn(usize) -> Candidate) -> usize;
}

/// An event the reference may run next.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Candidate {
    /// The node it runs.
    pub node: NodeId,
    /// The instance it runs for; `None` for a node of no process.
    pub instance: Option<InstanceId>,
    /// Whether it still stands. An interrupt leaves an instance's old event
    /// behind; picking it runs nothing.
    pub live: bool,
}

/// Always picks candidate 0: NBA updates first, then events in the order
/// they were scheduled.
#[derive(Clone, Copy, Debug, Default)]
pub struct Fifo;

impl Choose for Fifo {
    fn pick(&mut self, _: usize, _: &dyn Fn(usize) -> Candidate) -> usize {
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
    fn pick(&mut self, n: usize, _: &dyn Fn(usize) -> Candidate) -> usize {
        self.0 = self.0.wrapping_add(0x9e37_79b9_7f4a_7c15);
        let mut z = self.0;
        z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
        z ^= z >> 31;
        (z % n as u64) as usize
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
    /// A store in a region that may not write ([`Region::may_write`])
    /// changed the variable or net, or triggered the named event.
    IllegalWrite(Region, EventId),
    /// Code in the first region scheduled the node into the second region of
    /// the same slot, which [`Region::may_schedule_now`] forbids.
    IllegalSchedule(Region, NodeId, Region),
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
            instances: HashMap::new(),
            waiting: vec![Vec::new(); design.controls.len()],
            next_instance: design.process_regions.len() as u64,
            next_ticket: 0,
        },
        compute,
        choose,
        limits,
        runs: 0,
        slot_runs: 0,
    };
    for &n in &design.initial {
        let p = design.nodes[n.0 as usize].process.expect("validated");
        sim.core.start(InstanceId(u64::from(p.0)), n);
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

/// A scheduled event. An event of an instance carries the ticket the instance
/// held when it was scheduled; an interrupt gives the instance a new one, so
/// the old event is dropped when reached instead of searched for.
struct Event<A> {
    node: NodeId,
    instance: Option<(InstanceId, u64)>,
    arg: Option<A>,
}

/// The events of one region, each with the region it was scheduled into. 4.5
/// moves the events of the active and reactive region sets into Active and
/// Reactive to run them, but an event's code runs in its own region (4.4.3.5
/// restricts what Pre-Observed code may do). Nonblocking assignment updates
/// are kept apart, in creation order (4.6 b); every other event in
/// scheduling order.
struct Queue<A> {
    nba: VecDeque<(Region, Event<A>)>,
    other: VecDeque<(Region, Event<A>)>,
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

/// A live instance. One that has ended is removed.
struct Instance {
    template: ProcessId,
    state: State,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum State {
    /// Its one event, with this ticket, is scheduled or running; in the later
    /// slot at the given time, if not in the current one.
    Pending(u64, Option<u64>),
    /// Waiting at an event control, at this position in its list.
    Waiting(ControlId, u32),
}

/// The events of a later time slot, in creation order, with their regions; a
/// flat list, since a full [`Slot`] per distinct time would cost every
/// region's queues. `stale` counts the events an interrupt left behind, which
/// are compacted away once they are half the list, so stale events never
/// outnumber live ones: an instance killed long before its timeout costs
/// nothing until then.
struct Later<A> {
    events: Vec<(Region, Event<A>)>,
    stale: usize,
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
    /// Indexed by time.
    later: BTreeMap<u64, Later<A>>,
    instances: HashMap<InstanceId, Instance>,
    /// Indexed by [`ControlId`]: the instances waiting there.
    waiting: Vec<Vec<InstanceId>>,
    next_instance: u64,
    next_ticket: u64,
}

impl<A> Core<'_, A> {
    fn push(&mut self, delay: u64, region: Region, event: Event<A>) {
        if delay > 0 {
            let at = self.now.checked_add(delay).expect("checked by schedule");
            let slot = self.later.entry(at).or_insert_with(|| Later {
                events: Vec::new(),
                stale: 0,
            });
            slot.events.push((region, event));
            return;
        }
        let queue = &mut self.slot.regions[region.index()];
        if region.is_nba() {
            queue.nba.push_back((region, event));
        } else {
            queue.other.push_back((region, event));
        }
    }

    /// Whether `event` still stands: an interrupt leaves an instance's old
    /// event behind with a ticket the instance no longer holds.
    fn live(&self, event: &Event<A>) -> bool {
        event.instance.is_none_or(|(i, ticket)| {
            self.instances
                .get(&i)
                .is_some_and(|live| matches!(live.state, State::Pending(t, _) if t == ticket))
        })
    }

    /// A new ticket for `instance`, which becomes pending with it, in the
    /// later slot at `at` if one is given.
    fn ticket(&mut self, instance: InstanceId, at: Option<u64>) -> u64 {
        self.next_ticket += 1;
        let ticket = self.next_ticket;
        self.instances
            .get_mut(&instance)
            .expect("a live instance")
            .state = State::Pending(ticket, at);
        ticket
    }

    /// Counts one more stale event in the later slot at `at`, and drops the
    /// stale ones once they are half of it.
    fn stale_at(&mut self, at: u64) {
        let Some(slot) = self.later.get_mut(&at) else {
            return;
        };
        slot.stale += 1;
        if 2 * slot.stale < slot.events.len() {
            return;
        }
        let mut slot = self.later.remove(&at).expect("present");
        slot.events.retain(|(_, e)| self.live(e));
        if !slot.events.is_empty() {
            slot.stale = 0;
            self.later.insert(at, slot);
        }
    }

    /// Makes `instance` pending at `node` in its region of the current slot.
    fn resume(&mut self, instance: InstanceId, node: NodeId) {
        let template = self.instances[&instance].template;
        let region = self.design.process_regions[template.0 as usize];
        let ticket = self.ticket(instance, None);
        let event = Event {
            node,
            instance: Some((instance, ticket)),
            arg: None,
        };
        self.push(0, region, event);
    }

    /// Creates `instance` of `node`'s template, pending at `node`.
    fn start(&mut self, instance: InstanceId, node: NodeId) {
        let template = self.design.nodes[node.0 as usize]
            .process
            .expect("validated");
        let state = State::Pending(0, None);
        self.instances
            .insert(instance, Instance { template, state });
        self.resume(instance, node);
    }

    /// 4.5 update event: "schedule evaluation event for any process sensitive to
    /// the object". A process is sensitive only while it waits (9.4.2, 15.5.2),
    /// and resumes once (9.4.2.1), so a wake ends its wait.
    fn wake(&mut self, id: EventId, edges: EdgeSet) {
        let design = self.design;
        let Some(controls) = self.waiters.get(id.0 as usize) else {
            return;
        };
        for i in 0..controls.len() {
            let (k, accepts) = self.waiters[id.0 as usize][i];
            if !accepts.intersects(edges) {
                continue;
            }
            let resume = design.controls[k.0 as usize].resume;
            for instance in std::mem::take(&mut self.waiting[k.0 as usize]) {
                self.resume(instance, resume);
            }
        }
    }

    /// Ends what `instance` is pending or waiting on; see
    /// [`Effects::interrupt`].
    fn interrupt(&mut self, instance: InstanceId, then: Option<NodeId>) {
        let Some(live) = self.instances.get(&instance) else {
            return;
        };
        let state = live.state;
        if let State::Waiting(k, at) = state {
            let waiting = &mut self.waiting[k.0 as usize];
            debug_assert_eq!(waiting[at as usize], instance);
            waiting.swap_remove(at as usize);
            // The instance that took its place now sits at `at`.
            if let Some(&moved) = waiting.get(at as usize) {
                let live = self.instances.get_mut(&moved).expect("a waiting instance");
                live.state = State::Waiting(k, at);
            }
        }
        match then {
            Some(node) => self.resume(instance, node),
            None => {
                self.instances.remove(&instance);
            }
        }
        if let State::Pending(_, Some(at)) = state {
            self.stale_at(at);
        }
    }
}

/// Collects one run's effects, checking each against the node's facts.
struct Fx<'a, 'd, A> {
    core: &'a mut Core<'d, A>,
    node: NodeId,
    instance: Option<InstanceId>,
    facts: &'d Node,
    phase: Phase,
    /// Schedules of the running instance's own continuation.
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
            edges.contains(EdgeSet::ANY),
            "{:?} reported an event on {id:?} without ANY",
            self.node
        );
        assert!(
            self.facts
                .may_events
                .iter()
                .any(|&(e, may)| e == id && may.contains(edges)),
            "{:?} reported an undeclared event {edges:?} on {id:?}",
            self.node
        );
        match self.phase {
            // 9.2.3: no scheduled event runs after the final procedures, so
            // there is nothing to wake.
            Phase::Final => {}
            Phase::Slot(from) if !from.may_write() => {
                self.error.get_or_insert(Error::IllegalWrite(from, id));
            }
            Phase::Slot(_) => self.core.wake(id, edges),
        }
    }

    fn schedule(&mut self, node: NodeId, delay: u64, region: Region, arg: Option<A>) {
        assert!(!self.finished, "{:?} scheduled after $finish", self.node);
        assert!(
            self.facts
                .may_schedule
                .iter()
                .any(|&(n, r, d)| n == node && r == region && d.admits(delay)),
            "{:?} scheduled undeclared {node:?} into {region:?} after {delay}",
            self.node
        );
        let own = self.core.design.nodes[node.0 as usize].process.is_some();
        if own {
            self.own += 1;
        }
        match self.phase {
            Phase::Final => {}
            Phase::Slot(from) if delay == 0 && !from.may_schedule_now(region) => {
                self.error
                    .get_or_insert(Error::IllegalSchedule(from, node, region));
            }
            Phase::Slot(_) if self.core.now.checked_add(delay).is_none() => {
                self.error.get_or_insert(Error::TimeOverflow(node));
            }
            Phase::Slot(_) => {
                let instance = own.then(|| {
                    let instance = self.instance.expect("validated: own node");
                    let at = (delay > 0).then(|| self.core.now + delay);
                    (instance, self.core.ticket(instance, at))
                });
                self.core.push(
                    delay,
                    region,
                    Event {
                        node,
                        instance,
                        arg,
                    },
                );
            }
        }
    }

    fn now(&self) -> u64 {
        self.core.now
    }

    fn finish(&mut self) {
        assert!(
            self.facts.may_finish,
            "{:?} called $finish undeclared",
            self.node
        );
        self.finished = true;
    }

    fn spawn(&mut self, node: NodeId) -> InstanceId {
        assert!(!self.finished, "{:?} spawned after $finish", self.node);
        assert!(
            self.facts.may_spawn.contains(&node),
            "{:?} spawned undeclared {node:?}",
            self.node
        );
        let instance = InstanceId(self.core.next_instance);
        self.core.next_instance += 1;
        let template = self.core.design.nodes[node.0 as usize]
            .process
            .expect("validated");
        let region = self.core.design.process_regions[template.0 as usize];
        match self.phase {
            // 9.2.3: nothing scheduled runs after the final procedures.
            Phase::Final => {}
            Phase::Slot(from) if !from.may_schedule_now(region) => {
                self.error
                    .get_or_insert(Error::IllegalSchedule(from, node, region));
            }
            Phase::Slot(_) => self.core.start(instance, node),
        }
        instance
    }

    fn interrupt(&mut self, instance: InstanceId, then: Option<NodeId>) {
        assert!(!self.finished, "{:?} interrupted after $finish", self.node);
        assert_ne!(
            Some(instance),
            self.instance,
            "{:?} interrupted its own instance",
            self.node
        );
        match then {
            Some(node) => {
                assert!(
                    self.facts.may_interrupt.contains(&node),
                    "{:?} moved an instance to undeclared {node:?}",
                    self.node
                );
                if let Some(live) = self.core.instances.get(&instance) {
                    assert_eq!(
                        self.core.design.nodes[node.0 as usize].process,
                        Some(live.template),
                        "{:?} moved {instance:?} to {node:?} of another template",
                        self.node
                    );
                }
            }
            None => {
                if let Some(live) = self.core.instances.get(&instance) {
                    assert!(
                        self.facts.may_kill.contains(&live.template),
                        "{:?} ended {instance:?} of undeclared {:?}",
                        self.node,
                        live.template
                    );
                }
            }
        }
        // Moving an instance that has ended schedules nothing.
        let moved = then.filter(|_| self.core.instances.contains_key(&instance));
        let moved = moved.map(|node| {
            let template = self.core.design.nodes[node.0 as usize]
                .process
                .expect("validated");
            (node, self.core.design.process_regions[template.0 as usize])
        });
        match (self.phase, moved) {
            (Phase::Final, _) => {}
            (Phase::Slot(from), Some((node, region))) if !from.may_schedule_now(region) => {
                self.error
                    .get_or_insert(Error::IllegalSchedule(from, node, region));
            }
            (Phase::Slot(_), _) => self.core.interrupt(instance, then),
        }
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
        let end = 'slots: loop {
            if self.time_slot()? {
                break End::Finish;
            }
            debug_assert!(self.core.slot.regions.iter().all(Queue::is_empty));
            // 4.5: "move to the first nonempty time slot". An interrupt removes
            // an instance's event, so a slot left with only those is empty.
            let (time, events) = loop {
                let Some((time, mut slot)) = self.core.later.pop_first() else {
                    break 'slots End::Quiescent;
                };
                slot.events.retain(|(_, e)| self.core.live(e));
                if !slot.events.is_empty() {
                    break (time, slot.events);
                }
            };
            self.core.now = time;
            for (region, event) in events {
                self.core.push(0, region, event);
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
        while let Some((from, event)) = self.next(region) {
            if self.run(event, Phase::Slot(from))? {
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
    fn next(&mut self, region: Region) -> Option<(Region, Event<C::Arg>)> {
        let queue = &self.core.slot.regions[region.index()];
        let has_nba = usize::from(!queue.nba.is_empty());
        let n = has_nba + queue.other.len();
        if n == 0 {
            return None;
        }
        let k = if n == 1 {
            0
        } else {
            let core = &self.core;
            let candidate = |i: usize| {
                let (_, event) = match i.checked_sub(has_nba) {
                    None => &queue.nba[0],
                    Some(j) => &queue.other[j],
                };
                Candidate {
                    node: event.node,
                    instance: event.instance.map(|(i, _)| i),
                    live: core.live(event),
                }
            };
            let k = self.choose.pick(n, &candidate);
            assert!(k < n, "chooser picked {k} of {n}");
            k
        };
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
            let k = if left.len() == 1 {
                0
            } else {
                let candidate = |i: usize| Candidate {
                    node: left[i],
                    instance: None,
                    live: true,
                };
                let k = self.choose.pick(left.len(), &candidate);
                assert!(k < left.len(), "chooser picked {k} of {}", left.len());
                k
            };
            left.swap(0, k);
            let node = left.pop_front().expect("nonempty");
            let event = Event {
                node,
                instance: None,
                arg: None,
            };
            if self.run(event, Phase::Final)? {
                break;
            }
        }
        Ok(())
    }

    /// Runs one node and applies how it ended. Returns whether `$finish` ran.
    fn run(&mut self, event: Event<C::Arg>, phase: Phase) -> Result<bool, Error> {
        // An event an interrupt made stale is dropped unrun.
        if !self.core.live(&event) {
            return Ok(false);
        }
        let Event {
            node,
            instance,
            arg,
        } = event;
        let design = self.core.design;
        let facts = &design.nodes[node.0 as usize];
        assert_eq!(
            instance.is_some(),
            facts.process.is_some(),
            "{node:?} runs without its instance"
        );
        self.runs += 1;
        self.slot_runs += 1;
        if self.runs > self.limits.runs {
            return Err(Error::RunLimit);
        }
        if self.slot_runs > self.limits.runs_per_slot {
            return Err(Error::SlotLimit);
        }
        let instance = instance.map(|(i, _)| i);
        let mut fx = Fx {
            core: &mut self.core,
            node,
            instance,
            facts,
            phase,
            own: 0,
            finished: false,
            error: None,
        };
        let exit = self.compute.run(node, instance, arg, &mut fx);
        let (own, finished, error) = (fx.own, fx.finished, fx.error);
        if let Some(error) = error {
            return Err(error);
        }
        if finished {
            return Ok(true);
        }
        let Some(instance) = instance else {
            assert_eq!(
                exit,
                Exit::End,
                "{node:?} is no process segment but did not end"
            );
            return Ok(false);
        };
        match exit {
            Exit::Wait(k) => {
                assert!(
                    facts.may_wait.contains(&k),
                    "{node:?} waits at undeclared {k:?}"
                );
                assert_eq!(own, 0, "{node:?} waits but scheduled its process");
                let waiting = &mut self.core.waiting[k.0 as usize];
                let at = u32::try_from(waiting.len()).expect("waiters fit in u32");
                waiting.push(instance);
                let live = self.core.instances.get_mut(&instance).expect("running");
                live.state = State::Waiting(k, at);
            }
            Exit::Yield => {
                assert_eq!(own, 1, "{node:?} yielded without exactly one continuation");
            }
            Exit::End => {
                assert!(facts.may_end, "{node:?} ended its instance undeclared");
                assert_eq!(own, 0, "{node:?} ended but scheduled its process");
                self.core.instances.remove(&instance);
            }
        }
        Ok(false)
    }
}
