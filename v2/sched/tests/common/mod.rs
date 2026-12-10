// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! A scripted compute, a builder that declares its facts, and a replay of a
//! schedule's runs through the reference.

#![allow(dead_code)]

use std::cell::RefCell;
use std::num::NonZeroU64;
use std::rc::Rc;

use sched::{Schedule, execute};
use sched_model::{
    Candidate, Choose, Compute, ControlId, Delay, Design, EdgeSet, Effects, EventControl, EventId,
    Exit, InstanceId, Limits, Node, NodeId, ProcessId, Region, Run, Spawns, simulate,
};

pub const LIMITS: Limits = Limits {
    runs: 10_000,
    runs_per_slot: 1_000,
};

/// One action of a node's body.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Act {
    /// Logs a label with the time.
    Log(&'static str),
    /// Stores a value; an event if it changed.
    Store(EventId, u8),
    /// Stores the value the node was scheduled with.
    StoreArg(EventId),
    /// Stores 1 over 0 and 0 over anything else: a posedge or a negedge.
    Toggle(EventId),
    /// Schedules a node with a value.
    Sched(NodeId, u64, Region, Option<u8>),
    /// Schedules the node again while the counter, counting this run, is
    /// below the bound.
    Again(NodeId, usize, u32),
    /// `$finish`.
    Finish,
    /// Ends the instance started from the template's initial node.
    Kill(ProcessId),
    /// Moves the instance started from the template's initial node to the
    /// node, which is of that template.
    Move(ProcessId, NodeId),
    /// Starts an instance at the node.
    Spawn(NodeId),
    /// Ends the instance of the template spawned last, unless none was or it
    /// is the one running.
    KillSpawned(ProcessId),
    /// Moves the instance of the template spawned last to the node, which is
    /// of that template, unless none was or it is the one running.
    MoveSpawned(ProcessId, NodeId),
}

#[derive(Clone, Debug, PartialEq)]
pub struct Script {
    pub bodies: Vec<(Vec<Act>, Exit)>,
    pub vals: Vec<u8>,
    pub counters: Vec<u32>,
    /// Each label logged, with its time.
    pub log: Vec<(&'static str, u64)>,
    /// Indexed by node: its template.
    pub templates: Vec<Option<ProcessId>>,
    /// Each instance spawned, with its template, in spawn order.
    pub spawned: Vec<(ProcessId, InstanceId)>,
}

impl Script {
    pub fn labels(&self) -> Vec<&'static str> {
        self.log.iter().map(|&(s, _)| s).collect()
    }

    fn store(&mut self, fx: &mut impl Effects<u8>, id: EventId, v: u8) {
        let old = std::mem::replace(&mut self.vals[id.0 as usize], v);
        if old != v {
            let edge = match (old, v) {
                (0, 1) => EdgeSet::POS,
                (1, 0) => EdgeSet::NEG,
                _ => EdgeSet::EMPTY,
            };
            fx.event(id, EdgeSet::ANY | edge);
        }
    }

    /// The instance of `p` spawned last, unless it is `running`.
    fn last_spawned(&self, p: ProcessId, running: Option<InstanceId>) -> Option<InstanceId> {
        let (_, i) = *self.spawned.iter().rev().find(|&&(q, _)| q == p)?;
        (Some(i) != running).then_some(i)
    }
}

impl Compute for Script {
    type Arg = u8;

    fn run(
        &mut self,
        node: NodeId,
        instance: Option<InstanceId>,
        arg: Option<u8>,
        fx: &mut impl Effects<u8>,
    ) -> Exit {
        let (acts, exit) = self.bodies[node.0 as usize].clone();
        for act in acts {
            match act {
                Act::Log(s) => self.log.push((s, fx.now())),
                Act::Store(id, v) => self.store(fx, id, v),
                Act::StoreArg(id) => self.store(fx, id, arg.expect("an update")),
                Act::Toggle(id) => {
                    let v = u8::from(self.vals[id.0 as usize] == 0);
                    self.store(fx, id, v);
                }
                Act::Sched(n, d, r, v) => fx.schedule(n, d, r, v),
                Act::Again(n, counter, bound) => {
                    self.counters[counter] += 1;
                    if self.counters[counter] < bound {
                        fx.schedule(n, 0, Region::Active, None);
                    }
                }
                Act::Finish => {
                    fx.finish();
                    break;
                }
                Act::Kill(p) => fx.interrupt(InstanceId(u64::from(p.0)), None),
                Act::Move(p, n) => fx.interrupt(InstanceId(u64::from(p.0)), Some(n)),
                Act::Spawn(n) => {
                    let p = self.templates[n.0 as usize].expect("a process segment");
                    let i = fx.spawn(n);
                    self.spawned.push((p, i));
                }
                Act::KillSpawned(p) => {
                    if let Some(i) = self.last_spawned(p, instance) {
                        fx.interrupt(i, None);
                    }
                }
                Act::MoveSpawned(p, n) => {
                    if let Some(i) = self.last_spawned(p, instance) {
                        fx.interrupt(i, Some(n));
                    }
                }
            }
        }
        exit
    }
}

/// A design and its script, facts declared from the bodies.
#[derive(Default)]
pub struct Tb {
    pub design: Design,
    pub bodies: Vec<(Vec<Act>, Exit)>,
    pub events: u32,
    pub counters: usize,
}

impl Tb {
    pub fn event(&mut self) -> EventId {
        self.events += 1;
        EventId(self.events - 1)
    }

    pub fn node(&mut self, process: Option<ProcessId>) -> NodeId {
        self.design.nodes.push(Node {
            process,
            ..Node::default()
        });
        self.bodies.push((Vec::new(), Exit::End));
        NodeId(self.design.nodes.len() as u32 - 1)
    }

    /// A process in Active with `N` segments, the first initial.
    pub fn process<const N: usize>(&mut self) -> [NodeId; N] {
        self.design.process_regions.push(Region::Active);
        let p = ProcessId(self.design.process_regions.len() as u32 - 1);
        let nodes = std::array::from_fn(|_| self.node(Some(p)));
        self.design.initial.push(nodes[0]);
        nodes
    }

    /// A process in Active with `N` segments and no initial node: only a
    /// spawn starts one.
    pub fn template<const N: usize>(&mut self) -> [NodeId; N] {
        let nodes = self.process();
        self.design.initial.pop();
        nodes
    }

    /// An event control on `on` accepting `kinds`, resuming at `resume`.
    pub fn control(&mut self, on: EventId, kinds: EdgeSet, resume: NodeId) -> ControlId {
        self.design.controls.push(EventControl {
            events: [(on, kinds)].into_iter().collect(),
            resume,
        });
        ControlId(self.design.controls.len() as u32 - 1)
    }

    /// Sets a body; `dynamic` lists the schedules whose delay the facts leave
    /// open.
    pub fn def(&mut self, n: NodeId, acts: &[Act], exit: Exit, dynamic: &[NodeId]) {
        self.bodies[n.0 as usize] = (acts.to_vec(), exit);
        let facts = &mut self.design.nodes[n.0 as usize];
        for &act in acts {
            match act {
                Act::Store(id, _) | Act::StoreArg(id) | Act::Toggle(id) => {
                    facts.may_events.push((id, EdgeSet::ALL));
                }
                Act::Sched(target, d, region, _) => {
                    let delay = if dynamic.contains(&target) {
                        Delay::Dynamic
                    } else {
                        NonZeroU64::new(d).map_or(Delay::Zero, Delay::Const)
                    };
                    facts.may_schedule.push((target, region, delay));
                }
                Act::Again(target, ..) => {
                    facts
                        .may_schedule
                        .push((target, Region::Active, Delay::Zero));
                }
                Act::Finish => facts.may_finish = true,
                Act::Kill(p) | Act::KillSpawned(p) => facts.may_kill.push(p),
                Act::Move(_, n) | Act::MoveSpawned(_, n) => facts.may_interrupt.push(n),
                // A body's acts all run: one spawn of a target is `Always`,
                // two are `Many`.
                Act::Spawn(n) => match facts.may_spawn.iter_mut().find(|(m, _)| *m == n) {
                    Some(entry) => entry.1 = Spawns::Many,
                    None => facts.may_spawn.push((n, Spawns::Always)),
                },
                Act::Log(_) => {}
            }
        }
        match exit {
            Exit::Wait(k) => facts.may_wait.push(k),
            Exit::End => facts.may_end |= facts.process.is_some(),
            Exit::Yield => {}
        }
    }

    pub fn script(&self) -> Script {
        Script {
            bodies: self.bodies.clone(),
            vals: vec![0; self.events as usize],
            counters: vec![0; self.counters],
            log: Vec::new(),
            templates: self.design.nodes.iter().map(|n| n.process).collect(),
            spawned: Vec::new(),
        }
    }
}

type Planned = Rc<RefCell<(Vec<(NodeId, Option<InstanceId>, Option<u8>)>, usize)>>;

/// Records every run.
struct Record(Script, Planned);

impl Compute for Record {
    type Arg = u8;

    fn run(
        &mut self,
        node: NodeId,
        instance: Option<InstanceId>,
        arg: Option<u8>,
        fx: &mut impl Effects<u8>,
    ) -> Exit {
        self.1.borrow_mut().0.push((node, instance, arg));
        self.0.run(node, instance, arg, fx)
    }
}

/// Asserts that every run is the next one recorded.
struct Replay(Script, Planned);

impl Compute for Replay {
    type Arg = u8;

    fn run(
        &mut self,
        node: NodeId,
        instance: Option<InstanceId>,
        arg: Option<u8>,
        fx: &mut impl Effects<u8>,
    ) -> Exit {
        {
            let mut planned = self.1.borrow_mut();
            let at = planned.1;
            assert_eq!(
                planned.0.get(at),
                Some(&(node, instance, arg)),
                "run {at} differs"
            );
            planned.1 += 1;
        }
        self.0.run(node, instance, arg, fx)
    }
}

/// Picks the recorded next run, or else an event left stale.
struct Follow(Planned);

impl Choose for Follow {
    fn pick(&mut self, n: usize, candidate: &dyn Fn(usize) -> Candidate) -> usize {
        let planned = self.0.borrow();
        let next = planned.0.get(planned.1).copied();
        // Past the recorded runs only a limit can stop the reference: any
        // candidate does.
        if next.is_none() {
            return 0;
        }
        // A run is identified by node and instance: two events of one node
        // of no process must carry the same argument unless the reference
        // orders them itself (4.6 b, nonblocking assignment updates).
        let matches =
            |c: Candidate| next.is_some_and(|(node, i, _)| c.node == node && c.instance == i);
        (0..n)
            .find(|&i| candidate(i).live && matches(candidate(i)))
            .or_else(|| (0..n).find(|&i| !candidate(i).live))
            .unwrap_or_else(|| panic!("the reference cannot run {next:?} next"))
    }
}

/// Runs `schedule`, replays it through the reference, and returns the run.
pub fn replayed(tb: &Tb, schedule: &Schedule) -> Run<Script> {
    let planned: Planned = Rc::default();
    let run = execute(
        &tb.design,
        schedule,
        Record(tb.script(), planned.clone()),
        LIMITS,
    );
    let reference = simulate(
        &tb.design,
        Replay(tb.script(), planned.clone()),
        &mut Follow(planned.clone()),
        LIMITS,
    );
    assert_eq!(planned.borrow().1, planned.borrow().0.len(), "runs missing");
    assert_eq!(run.result, reference.result);
    assert_eq!(run.time, reference.time);
    assert_eq!(run.compute.0, reference.compute.0);
    Run {
        result: run.result,
        time: run.time,
        compute: run.compute.0,
    }
}
