// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The 4.5 loop and the effects of a run, over a store of pending events.
//!
//! [`crate::simulate`] runs it over the reference's store; an executor of a
//! compiled schedule runs it over that schedule's. Both so share every rule
//! but where events wait and in which order a pass runs them: what a region
//! may do, where an effect lands, instances and their waits, how a run ends,
//! time slots ([`crate::slot`]), final procedures. [`Fx`], the effects a run
//! calls, is generic over the [`State`] they change, so an abstract
//! interpretation of the facts runs the same checks.
//!
//! Cost: a schedule, a spawn, an interrupt and a run's bookkeeping are O(1)
//! plus the store's; an event is O(event controls that wait on it, plus
//! instances it wakes). The engine keeps the live instances and their waits;
//! the store keeps the events.

use std::collections::{HashMap, VecDeque};

use crate::slot::{At, after, order};
use crate::{
    Compute, ControlId, Design, EdgeSet, Effects, EventId, Exit, Few, InstanceId, Node, NodeId,
    ProcessId, Region, Spawns,
};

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

/// The result of a simulation.
#[derive(Debug)]
pub struct Run<C> {
    /// How simulation ended.
    pub result: Result<End, Error>,
    /// The time it ended at.
    pub time: u64,
    /// The compute, with whatever state it ended in.
    pub compute: C,
}

/// An event that may run next, as a chooser sees it.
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

/// A pending event. An event of an instance carries the ticket the instance
/// held when it was scheduled; an interrupt gives the instance a new one, so
/// the old event is dropped when reached instead of searched for.
pub struct Event<A> {
    /// The node it runs.
    pub node: NodeId,
    /// The instance it runs for, with its ticket; `None` for a node of no
    /// process.
    pub instance: Option<(InstanceId, u64)>,
    /// The value it was scheduled with.
    pub arg: Option<A>,
}

impl<A> Event<A> {
    /// What a chooser sees of it.
    pub fn candidate(&self, live: bool) -> Candidate {
        Candidate {
            node: self.node,
            instance: self.instance.map(|(i, _)| i),
            live,
        }
    }
}

/// Where events wait, and the order a pass runs them in.
pub trait Queues<A>: Sized {
    /// Makes `event` pending `delay` after `now` in `region`. `by` is the
    /// scheduling node's facts for a schedule, `None` for a resume or a start.
    fn push(&mut self, now: u64, delay: u64, region: Region, by: Option<&Node>, event: Event<A>);

    /// Called once, after the initial instances start and before the first
    /// slot.
    fn begin(&mut self, cx: &dyn Exec<Self, A>);

    /// Whether a pass of `region` is due in the current slot: the store holds
    /// events of `region` it would run next.
    fn holds(&self, region: Region) -> bool;

    /// 4.5 `move events in R to the <first> region` of R's set and
    /// `execute_region` of it, for R = `from`: runs, through [`Exec::run`],
    /// the events of `from` the store held when the pass began and what they
    /// make pending in the region it runs in. A store of several timelines
    /// may leave events a run adds to `from` in a new timeline for the next
    /// pass ([`crate::slot`]). Returns whether `$finish` ran.
    fn pass(&mut self, from: Region, cx: &mut dyn Exec<Self, A>) -> Result<bool, Error>;

    /// 4.5 "move to the first nonempty time slot": its time, or `None` if no
    /// live event is left.
    fn advance(&mut self, cx: &dyn Exec<Self, A>) -> Option<u64>;

    /// An interrupt left an event behind in the later slot at `at`.
    fn stale(&mut self, at: u64, live: &dyn Fn(&Event<A>) -> bool);

    /// An index below `n`, which is at least 2, for 9.2.3's arbitrary order
    /// of final procedures; `candidate(i)` is candidate `i`.
    fn pick(&mut self, n: usize, candidate: &dyn Fn(usize) -> Candidate) -> usize;
}

/// What a store calls back into: liveness and runs.
pub trait Exec<Q, A> {
    /// Whether `event` still stands: an interrupt leaves an instance's old
    /// event behind with a ticket the instance no longer holds.
    fn live(&self, event: &Event<A>) -> bool;

    /// Runs `event` as code of region `from`, if it still stands, and applies
    /// how it ended. Returns whether `$finish` ran.
    fn run(&mut self, queues: &mut Q, event: Event<A>, from: Region) -> Result<bool, Error>;
}

/// Where a node runs.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Phase {
    /// As code of the given region of the current slot.
    Slot(Region),
    /// As a final procedure, after the last slot.
    Final,
}

/// What a run's effects change: the engine's instances and store, or an
/// abstract interpretation of them.
pub trait State<A> {
    /// The current time.
    fn now(&self) -> u64;
    /// The template of `instance`, if it is live.
    fn template(&self, instance: InstanceId) -> Option<ProcessId>;
    /// 4.5 update event: wakes every process waiting on `id` for `edges`.
    fn wake(&mut self, id: EventId, edges: EdgeSet);
    /// Makes `node` pending `delay` after now in `region`, as scheduled by
    /// the node whose facts are `by`; `own` is the running instance when
    /// `node` is its own continuation, which takes a new ticket.
    fn push(
        &mut self,
        by: &Node,
        delay: u64,
        region: Region,
        node: NodeId,
        own: Option<InstanceId>,
        arg: Option<A>,
    );
    /// An id for a new instance.
    fn fresh_instance(&mut self) -> InstanceId;
    /// Creates `instance` of `node`'s template, pending at `node`.
    fn start(&mut self, instance: InstanceId, node: NodeId);
    /// Ends what `instance` is pending or waiting on; see
    /// [`Effects::interrupt`].
    fn interrupt(&mut self, instance: InstanceId, then: Option<NodeId>);
}

/// One run's effects, each checked against the node's facts and its region's
/// rules, then applied to `S`.
pub struct Fx<'a, S> {
    state: &'a mut S,
    design: &'a Design,
    node: NodeId,
    instance: Option<InstanceId>,
    facts: &'a Node,
    phase: Phase,
    /// Schedules of the running instance's own continuation.
    own: u32,
    /// The [`Spawns::Always`] and [`Spawns::Once`] targets the run spawned
    /// at.
    spawned: Few<NodeId>,
    finished: bool,
    error: Option<Error>,
}

impl<'a, S> Fx<'a, S> {
    /// The effects of a run of `node`, for `instance`, in `phase`.
    pub fn new(
        state: &'a mut S,
        design: &'a Design,
        node: NodeId,
        instance: Option<InstanceId>,
        phase: Phase,
    ) -> Self {
        Self {
            state,
            design,
            node,
            instance,
            facts: &design.nodes[node.0 as usize],
            phase,
            own: 0,
            spawned: Few::new(),
            finished: false,
            error: None,
        }
    }

    /// How many times the run scheduled its own continuation.
    pub fn own(&self) -> u32 {
        self.own
    }

    /// Whether the run called `$finish`.
    pub fn finished(&self) -> bool {
        self.finished
    }

    /// The first rule the run broke; its effect was not applied.
    pub fn error(&self) -> Option<Error> {
        self.error
    }

    /// A [`Spawns::Always`] target the run did not spawn at.
    pub fn unspawned(&self) -> Option<NodeId> {
        self.facts
            .may_spawn
            .iter()
            .find(|&&(m, count)| count == Spawns::Always && !self.spawned.contains(&m))
            .map(|&(m, _)| m)
    }

    fn region_of(&self, node: NodeId) -> Region {
        let template = self.design.nodes[node.0 as usize]
            .process
            .expect("validated");
        self.design.process_regions[template.0 as usize]
    }
}

impl<A, S: State<A>> Effects<A> for Fx<'_, S> {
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
            Phase::Slot(_) => self.state.wake(id, edges),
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
        let own = self.design.nodes[node.0 as usize].process.is_some();
        if own {
            self.own += 1;
        }
        match self.phase {
            Phase::Final => {}
            Phase::Slot(from) if delay == 0 && !from.may_schedule_now(region) => {
                self.error
                    .get_or_insert(Error::IllegalSchedule(from, node, region));
            }
            Phase::Slot(_) if self.state.now().checked_add(delay).is_none() => {
                self.error.get_or_insert(Error::TimeOverflow(node));
            }
            Phase::Slot(_) => {
                let own = own.then(|| self.instance.expect("validated: own node"));
                self.state.push(self.facts, delay, region, node, own, arg);
            }
        }
    }

    fn now(&self) -> u64 {
        self.state.now()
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
        let declared = self.facts.may_spawn.iter().find(|&&(m, _)| m == node);
        let Some(&(_, count)) = declared else {
            panic!("{:?} spawned undeclared {node:?}", self.node);
        };
        if count != Spawns::Many {
            assert!(
                !self.spawned.contains(&node),
                "{:?} spawned {node:?} twice, declared {count:?}",
                self.node
            );
            self.spawned.push(node);
        }
        let instance = self.state.fresh_instance();
        let region = self.region_of(node);
        match self.phase {
            // A final procedure declares no spawn target, so its spawns
            // panicked as undeclared above.
            Phase::Final => unreachable!("validated: a final procedure may not spawn"),
            Phase::Slot(from) if !from.may_schedule_now(region) => {
                self.error
                    .get_or_insert(Error::IllegalSchedule(from, node, region));
            }
            Phase::Slot(_) => self.state.start(instance, node),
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
        let live = self.state.template(instance);
        match then {
            Some(node) => {
                assert!(
                    self.facts.may_interrupt.contains(&node),
                    "{:?} moved an instance to undeclared {node:?}",
                    self.node
                );
                if let Some(template) = live {
                    assert_eq!(
                        self.design.nodes[node.0 as usize].process,
                        Some(template),
                        "{:?} moved {instance:?} to {node:?} of another template",
                        self.node
                    );
                }
            }
            None => {
                if let Some(template) = live {
                    assert!(
                        self.facts.may_kill.contains(&template),
                        "{:?} ended {instance:?} of undeclared {template:?}",
                        self.node
                    );
                }
            }
        }
        // Moving an instance that has ended schedules nothing.
        let moved = then
            .filter(|_| live.is_some())
            .map(|node| (node, self.region_of(node)));
        match (self.phase, moved) {
            (Phase::Final, _) => {}
            (Phase::Slot(from), Some((node, region))) if !from.may_schedule_now(region) => {
                self.error
                    .get_or_insert(Error::IllegalSchedule(from, node, region));
            }
            (Phase::Slot(_), _) => self.state.interrupt(instance, then),
        }
    }
}

/// A live instance. One that has ended is removed.
struct Instance {
    template: ProcessId,
    state: Wait,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Wait {
    /// Its one event, with this ticket, is pending or running; in the later
    /// slot at the given time, if not in the current one.
    Pending(u64, Option<u64>),
    /// Waiting at an event control, at this position in its list.
    Waiting(ControlId, u32),
}

/// The instances and their waits.
struct Core<'d> {
    design: &'d Design,
    /// Indexed by [`EventId`]: the event controls that wait on it, with what
    /// they accept.
    waiters: Vec<Few<(ControlId, EdgeSet)>>,
    now: u64,
    instances: HashMap<InstanceId, Instance>,
    /// Indexed by [`ControlId`]: the instances waiting there.
    waiting: Vec<Vec<InstanceId>>,
    next_instance: u64,
    next_ticket: u64,
}

impl<'d> Core<'d> {
    fn new(design: &'d Design) -> Self {
        let mut waiters: Vec<Few<(ControlId, EdgeSet)>> = Vec::new();
        for (k, control) in design.controls.iter().enumerate() {
            for &(id, accepts) in &control.events {
                let e = id.0 as usize;
                if waiters.len() <= e {
                    waiters.resize_with(e + 1, Few::new);
                }
                waiters[e].push((ControlId(k as u32), accepts));
            }
        }
        Self {
            design,
            waiters,
            now: 0,
            instances: HashMap::new(),
            waiting: vec![Vec::new(); design.controls.len()],
            // Initial instances are numbered by template.
            next_instance: design.process_regions.len() as u64,
            next_ticket: 0,
        }
    }

    fn live<A>(&self, event: &Event<A>) -> bool {
        event.instance.is_none_or(|(i, ticket)| {
            self.instances
                .get(&i)
                .is_some_and(|live| matches!(live.state, Wait::Pending(t, _) if t == ticket))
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
            .state = Wait::Pending(ticket, at);
        ticket
    }

    /// Makes `instance` pending at `node` in its region of the current slot.
    fn resume<A, Q: Queues<A>>(&mut self, queues: &mut Q, instance: InstanceId, node: NodeId) {
        let template = self.instances[&instance].template;
        let region = self.design.process_regions[template.0 as usize];
        let ticket = self.ticket(instance, None);
        let event = Event {
            node,
            instance: Some((instance, ticket)),
            arg: None,
        };
        queues.push(self.now, 0, region, None, event);
    }

    fn start<A, Q: Queues<A>>(&mut self, queues: &mut Q, instance: InstanceId, node: NodeId) {
        let template = self.design.nodes[node.0 as usize]
            .process
            .expect("validated");
        let state = Wait::Pending(0, None);
        self.instances
            .insert(instance, Instance { template, state });
        self.resume(queues, instance, node);
    }

    /// 4.5 update event: "schedule evaluation event for any process sensitive
    /// to the object". A process is sensitive only while it waits (9.4.2,
    /// 15.5.2), and resumes once (9.4.2.1), so a wake ends its wait.
    fn wake<A, Q: Queues<A>>(&mut self, queues: &mut Q, id: EventId, edges: EdgeSet) {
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
                self.resume(queues, instance, resume);
            }
        }
    }

    fn interrupt<A, Q: Queues<A>>(
        &mut self,
        queues: &mut Q,
        instance: InstanceId,
        then: Option<NodeId>,
    ) {
        let Some(live) = self.instances.get(&instance) else {
            return;
        };
        let state = live.state;
        if let Wait::Waiting(k, at) = state {
            let waiting = &mut self.waiting[k.0 as usize];
            debug_assert_eq!(waiting[at as usize], instance);
            waiting.swap_remove(at as usize);
            // The instance that took its place now sits at `at`.
            if let Some(&moved) = waiting.get(at as usize) {
                let live = self.instances.get_mut(&moved).expect("a waiting instance");
                live.state = Wait::Waiting(k, at);
            }
        }
        match then {
            Some(node) => self.resume(queues, instance, node),
            None => {
                self.instances.remove(&instance);
            }
        }
        if let Wait::Pending(_, Some(at)) = state {
            queues.stale(at, &|e| self.live(e));
        }
    }
}

/// The engine's [`State`]: its instances and the store.
struct Live<'a, 'd, Q> {
    core: &'a mut Core<'d>,
    queues: &'a mut Q,
}

impl<A, Q: Queues<A>> State<A> for Live<'_, '_, Q> {
    fn now(&self) -> u64 {
        self.core.now
    }

    fn template(&self, instance: InstanceId) -> Option<ProcessId> {
        self.core.instances.get(&instance).map(|i| i.template)
    }

    fn wake(&mut self, id: EventId, edges: EdgeSet) {
        self.core.wake(self.queues, id, edges);
    }

    fn push(
        &mut self,
        by: &Node,
        delay: u64,
        region: Region,
        node: NodeId,
        own: Option<InstanceId>,
        arg: Option<A>,
    ) {
        let now = self.core.now;
        let instance = own.map(|i| {
            let at = (delay > 0).then(|| now + delay);
            (i, self.core.ticket(i, at))
        });
        let event = Event {
            node,
            instance,
            arg,
        };
        self.queues.push(now, delay, region, Some(by), event);
    }

    fn fresh_instance(&mut self) -> InstanceId {
        let instance = InstanceId(self.core.next_instance);
        self.core.next_instance += 1;
        instance
    }

    fn start(&mut self, instance: InstanceId, node: NodeId) {
        self.core.start(self.queues, instance, node);
    }

    fn interrupt(&mut self, instance: InstanceId, then: Option<NodeId>) {
        self.core.interrupt(self.queues, instance, then);
    }
}

/// The engine's [`Exec`]: runs nodes on the compute and counts them.
struct Cx<'a, 'd, C> {
    core: &'a mut Core<'d>,
    compute: &'a mut C,
    limits: Limits,
    runs: u64,
    slot_runs: u64,
}

impl<C: Compute> Cx<'_, '_, C> {
    /// Runs `node` and applies how it ended. Returns whether `$finish` ran.
    fn run_node<Q: Queues<C::Arg>>(
        &mut self,
        queues: &mut Q,
        node: NodeId,
        instance: Option<InstanceId>,
        arg: Option<C::Arg>,
        phase: Phase,
    ) -> Result<bool, Error> {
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
        let mut live = Live {
            core: &mut *self.core,
            queues,
        };
        let mut fx = Fx::new(&mut live, design, node, instance, phase);
        let exit = self.compute.run(node, instance, arg, &mut fx);
        let (own, finished, error) = (fx.own(), fx.finished(), fx.error());
        let unspawned = fx.unspawned();
        if let Some(error) = error {
            return Err(error);
        }
        if finished {
            return Ok(true);
        }
        if let Some(m) = unspawned {
            panic!("{node:?} did not spawn {m:?}, declared always");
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
                live.state = Wait::Waiting(k, at);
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

impl<C: Compute, Q: Queues<C::Arg>> Exec<Q, C::Arg> for Cx<'_, '_, C> {
    fn live(&self, event: &Event<C::Arg>) -> bool {
        self.core.live(event)
    }

    fn run(&mut self, queues: &mut Q, event: Event<C::Arg>, from: Region) -> Result<bool, Error> {
        if !self.core.live(&event) {
            return Ok(false);
        }
        let Event {
            node,
            instance,
            arg,
        } = event;
        let instance = instance.map(|(i, _)| i);
        self.run_node(queues, node, instance, arg, Phase::Slot(from))
    }
}

/// Simulates `design` with `compute`, its events waiting in `queues`.
///
/// # Panics
///
/// If `design` is malformed ([`Design::validate`]) or a run leaves its node's
/// facts: an undeclared event or schedule, a control not in `may_wait`, more or
/// fewer spawns at a target than its [`Spawns`] allows, or an
/// [`Exit`] that disagrees with the run's schedules; or if `queues` does.
pub fn simulate_with<C: Compute, Q: Queues<C::Arg>>(
    design: &Design,
    mut queues: Q,
    mut compute: C,
    limits: Limits,
) -> Run<C> {
    design.validate();
    let mut core = Core::new(design);
    for &n in &design.initial {
        let p = design.nodes[n.0 as usize].process.expect("validated");
        core.start(&mut queues, InstanceId(u64::from(p.0)), n);
    }
    let mut cx = Cx {
        core: &mut core,
        compute: &mut compute,
        limits,
        runs: 0,
        slot_runs: 0,
    };
    queues.begin(&cx);
    let result = simulation(&mut queues, &mut cx);
    let time = cx.core.now;
    Run {
        result,
        time,
        compute,
    }
}

/// 4.5 execute_simulation, then the final procedures (9.2.3).
fn simulation<C: Compute, Q: Queues<C::Arg>>(
    queues: &mut Q,
    cx: &mut Cx<'_, '_, C>,
) -> Result<End, Error> {
    let end = loop {
        if time_slot(queues, cx)? {
            break End::Finish;
        }
        let Some(time) = queues.advance(cx) else {
            break End::Quiescent;
        };
        cx.core.now = time;
    };
    finals(queues, cx)?;
    Ok(end)
}

/// 4.5 execute_time_slot, by its positions ([`crate::slot`]). Returns whether
/// `$finish` ran.
fn time_slot<C: Compute, Q: Queues<C::Arg>>(
    queues: &mut Q,
    cx: &mut Cx<'_, '_, C>,
) -> Result<bool, Error> {
    cx.slot_runs = 0;
    let mut at = At::Preponed;
    while let Some(&from) = order(at).iter().find(|&&r| queues.holds(r)) {
        if queues.pass(from, cx)? {
            return Ok(true);
        }
        at = after(from);
    }
    Ok(false)
}

/// 9.2.3: every final procedure once, in an arbitrary order, until one calls
/// `$finish`.
fn finals<C: Compute, Q: Queues<C::Arg>>(
    queues: &mut Q,
    cx: &mut Cx<'_, '_, C>,
) -> Result<(), Error> {
    // Final procedures run after the last slot, outside its budget.
    cx.slot_runs = 0;
    let mut left: VecDeque<NodeId> = cx.core.design.finals.iter().copied().collect();
    while !left.is_empty() {
        let k = if left.len() == 1 {
            0
        } else {
            let candidate = |i: usize| Candidate {
                node: left[i],
                instance: None,
                live: true,
            };
            let k = queues.pick(left.len(), &candidate);
            assert!(k < left.len(), "picked {k} of {}", left.len());
            k
        };
        left.swap(0, k);
        let node = left.pop_front().expect("nonempty");
        if cx.run_node(queues, node, None, None, Phase::Final)? {
            break;
        }
    }
    Ok(())
}
