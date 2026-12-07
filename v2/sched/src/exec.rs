// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Runs a design with a [`Plan`]: the 4.5 algorithm with the choices it leaves
//! open made by the plan.
//!
//! Correctness: every run here is one the reference could make at the same
//! point. This executor keeps the reference's state (pending events per
//! region, each process's state, NBA updates in creation order, later slots)
//! and changes it by the same rules (wakes, schedules, 4.5's region order and
//! moves, final procedures). It differs only in which candidate runs next: an
//! NBA update moved into the region if there is one, the oldest first; else
//! the pending node of lowest rank at or after a wave cursor. 4.7 allows any
//! candidate, and 4.6 b only forbids a later update before an earlier one.
//! `tests/differential.rs` replays these runs through the reference.
//!
//! Forward progress: a region runs in waves. A wave visits pending nodes in
//! rank order with a cursor that only moves up; a node made pending behind the
//! cursor waits for the next wave, which starts at rank 0. So every node
//! pending when a wave starts runs once in that wave (a node of no process
//! with k pending events runs its oldest, so the last runs within k waves),
//! and none waits forever on a loop of others. Lowest rank first alone would
//! starve: two low-ranked processes waking each other in one slot would keep a
//! pending `$finish` of higher rank from ever running.
//!
//! Cost: a schedule, a wake and a pick are O(log64 n) in the number of nodes,
//! plus O(1) per NBA update; nothing scans the design per slot or per event.
//!
//! The fact checks are the reference's ([`Node::may_report`],
//! [`Node::may_schedule_after`]); the rest is written apart from the reference
//! on purpose, so that the differential test compares two implementations.

use std::collections::{BTreeMap, HashMap, VecDeque};

use sched_model::{
    Compute, ControlId, Design, EdgeSet, Effects, End, Error, EventId, Exit, Limits, Node, NodeId,
    Region, Run,
};

use crate::plan::Plan;
use crate::rank_set::RankSet;

/// Simulates `design` with `compute`, making every choice 4.5 leaves open
/// from `plan`.
///
/// # Panics
///
/// If `design` is malformed ([`Design::validate`]), `plan` is of another
/// design, or a run leaves its node's facts.
pub fn run<C: Compute>(design: &Design, plan: &Plan, compute: C, limits: Limits) -> Run<C> {
    design.validate();
    assert_eq!(
        plan.rank.len(),
        design.nodes.len(),
        "the plan is of another design"
    );
    let processes = design.process_regions.len();
    let mut ex = Exec {
        core: Core {
            design,
            plan,
            now: 0,
            regions: std::array::from_fn(|_| Queue {
                ranks: RankSet::new(design.nodes.len()),
                nba: VecDeque::new(),
            }),
            messages: HashMap::new(),
            args: (0..processes).map(|_| None).collect(),
            states: vec![State::Pending; processes],
            later: BTreeMap::new(),
        },
        compute,
        limits,
        runs: 0,
        slot_runs: 0,
    };
    for &n in &design.initial {
        let p = design.nodes[n.0 as usize].process.expect("validated");
        ex.core
            .push(n, 0, design.process_regions[p.0 as usize], None);
    }
    let result = ex.simulation();
    Run {
        result,
        time: ex.core.now,
        compute: ex.compute,
    }
}

/// [Active ... Post-Observed], Active first.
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

/// [Reactive ... Post-Re-NBA], Reactive first.
const REACTIVE_LOOP: [Region; 5] = [
    Region::Reactive,
    Region::ReInactive,
    Region::PreReNba,
    Region::ReNba,
    Region::PostReNba,
];

/// The pending events of one region.
struct Queue<A> {
    /// Nodes with a pending event here. A process node has at most one,
    /// with its argument in [`Core::args`]; a node of no process may have
    /// several, in [`Core::messages`].
    ranks: RankSet,
    /// NBA updates in creation order: in the NBA and Re-NBA regions, and in
    /// Active and Reactive once moved there.
    nba: VecDeque<(NodeId, Option<A>)>,
}

impl<A> Queue<A> {
    fn is_empty(&self) -> bool {
        self.ranks.is_empty() && self.nba.is_empty()
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum State {
    /// An event to run one of its nodes is pending or running.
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

/// State a running node's effects change.
struct Core<'d, A> {
    design: &'d Design,
    plan: &'d Plan,
    now: u64,
    regions: [Queue<A>; Region::COUNT],
    /// Pending events of nodes of no process, by (region index, node).
    messages: HashMap<(usize, NodeId), VecDeque<Option<A>>>,
    /// Indexed by process: the argument of its pending event.
    args: Vec<Option<A>>,
    /// Indexed by process.
    states: Vec<State>,
    /// Events of later slots, in creation order.
    later: BTreeMap<u64, Vec<(NodeId, Region, Option<A>)>>,
}

impl<A> Core<'_, A> {
    fn push(&mut self, node: NodeId, delay: u64, region: Region, arg: Option<A>) {
        if delay > 0 {
            let at = self.now.checked_add(delay).expect("checked by schedule");
            self.later.entry(at).or_default().push((node, region, arg));
            return;
        }
        let queue = &mut self.regions[region.index()];
        if region.is_nba() {
            queue.nba.push_back((node, arg));
            return;
        }
        let rank = self.plan.rank[node.0 as usize];
        match self.design.nodes[node.0 as usize].process {
            Some(p) => {
                let slot = &mut self.args[p.0 as usize];
                debug_assert!(slot.is_none(), "{p:?} has two pending events");
                *slot = arg;
            }
            None => self
                .messages
                .entry((region.index(), node))
                .or_default()
                .push_back(arg),
        }
        queue.ranks.insert(rank);
    }

    /// Removes the event at `rank` from `region` and returns its argument.
    fn take(&mut self, region: Region, rank: u32) -> Option<A> {
        let node = self.plan.node[rank as usize];
        let ranks = &mut self.regions[region.index()].ranks;
        match self.design.nodes[node.0 as usize].process {
            Some(p) => {
                ranks.remove(rank);
                self.args[p.0 as usize].take()
            }
            None => {
                let key = (region.index(), node);
                let queue = self.messages.get_mut(&key).expect("pending");
                let arg = queue.pop_front().expect("pending");
                if queue.is_empty() {
                    self.messages.remove(&key);
                    ranks.remove(rank);
                }
                arg
            }
        }
    }

    /// 4.5: "R = first nonempty region in [...]; move events in R to the
    /// <first> region".
    fn promote(&mut self, regions: &[Region]) {
        let (&into, rest) = regions.split_first().expect("nonempty");
        let Some(&from) = rest.iter().find(|r| !self.regions[r.index()].is_empty()) else {
            return;
        };
        let (into, from) = (into.index(), from.index());
        debug_assert!(self.regions[into].is_empty());
        // Swap rather than move, so neither queue gives up its buffer.
        let nba = std::mem::take(&mut self.regions[from].nba);
        self.regions[from].nba = std::mem::replace(&mut self.regions[into].nba, nba);
        while let Some(rank) = self.regions[from].ranks.next_from(0) {
            self.regions[from].ranks.remove(rank);
            self.regions[into].ranks.insert(rank);
            let node = self.plan.node[rank as usize];
            if let Some(messages) = self.messages.remove(&(from, node)) {
                self.messages.insert((into, node), messages);
            }
        }
    }

    /// 4.5 update event: "schedule evaluation event for any process sensitive to
    /// the object"; a process is sensitive only while it waits (9.4.2) and
    /// resumes once (9.4.2.1).
    fn wake(&mut self, id: EventId, edges: EdgeSet) {
        for w in self.plan.wakes(id) {
            let p = w.process.0 as usize;
            if w.accepts.intersects(edges) && self.states[p] == State::Waiting(w.control) {
                self.states[p] = State::Pending;
                let region = self.design.process_regions[p];
                self.regions[region.index()].ranks.insert(w.resume);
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
            // 9.2.3: nothing scheduled runs after the final procedures.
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

struct Exec<'d, C: Compute> {
    core: Core<'d, C::Arg>,
    compute: C,
    limits: Limits,
    runs: u64,
    slot_runs: u64,
}

impl<C: Compute> Exec<'_, C> {
    fn any(&self, regions: &[Region]) -> bool {
        regions
            .iter()
            .any(|r| !self.core.regions[r.index()].is_empty())
    }

    /// 4.5 execute_simulation, then the final procedures (9.2.3).
    fn simulation(&mut self) -> Result<End, Error> {
        let end = loop {
            if self.time_slot()? {
                break End::Finish;
            }
            debug_assert!(self.core.regions.iter().all(Queue::is_empty));
            let Some((time, events)) = self.core.later.pop_first() else {
                break End::Quiescent;
            };
            self.core.now = time;
            for (node, region, arg) in events {
                self.core.push(node, 0, region, arg);
            }
        };
        // 9.2.3: in list order, an arbitrary but deterministic one; they run
        // after the last slot, outside its budget.
        self.slot_runs = 0;
        let design = self.core.design;
        for &node in &design.finals {
            if self.run(node, None, Phase::Final)? {
                break;
            }
        }
        Ok(end)
    }

    /// Moves the next region of `regions` into the first, which has just
    /// emptied. The run limits bound runs, not moves, so the loops of 4.5
    /// rely on this making progress: if the set is still nonempty, the first
    /// region now holds events.
    fn advance(&mut self, regions: &[Region]) {
        self.core.promote(regions);
        assert!(
            !self.any(regions) || !self.core.regions[regions[0].index()].is_empty(),
            "the 4.5 loop over {regions:?} moved nothing"
        );
    }

    /// 4.5 execute_time_slot. Returns whether `$finish` ran.
    fn time_slot(&mut self) -> Result<bool, Error> {
        self.slot_runs = 0;
        if self.region(Region::Preponed)? || self.region(Region::PreActive)? {
            return Ok(true);
        }
        while self.any(&ACTIVE_LOOP)
            || self.any(&REACTIVE_LOOP)
            || self.any(&[Region::PrePostponed])
        {
            while self.any(&ACTIVE_LOOP) {
                if self.region(Region::Active)? {
                    return Ok(true);
                }
                self.advance(&ACTIVE_LOOP);
            }
            while self.any(&REACTIVE_LOOP) {
                if self.region(Region::Reactive)? {
                    return Ok(true);
                }
                self.advance(&REACTIVE_LOOP);
            }
            if !self.any(&ACTIVE_LOOP) && self.region(Region::PrePostponed)? {
                return Ok(true);
            }
        }
        self.region(Region::Postponed)
    }

    /// 4.5 execute_region, in waves. Returns whether `$finish` ran.
    fn region(&mut self, region: Region) -> Result<bool, Error> {
        let mut cursor = 0;
        loop {
            if let Some((node, arg)) = self.core.regions[region.index()].nba.pop_front() {
                if self.run(node, arg, Phase::Slot(region))? {
                    return Ok(true);
                }
                continue;
            }
            let ranks = &self.core.regions[region.index()].ranks;
            let Some(rank) = ranks.next_from(cursor) else {
                if ranks.is_empty() {
                    return Ok(false);
                }
                cursor = 0;
                continue;
            };
            cursor = rank + 1;
            let arg = self.core.take(region, rank);
            let node = self.core.plan.node[rank as usize];
            if self.run(node, arg, Phase::Slot(region))? {
                return Ok(true);
            }
        }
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
                self.core.states[p.0 as usize],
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
        self.core.states[p.0 as usize] = state;
        Ok(false)
    }
}
