// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Reference model of the IEEE 1800-2023 scheduler (4.4-4.7), over opaque
//! compute.
//!
//! The scheduler sees compute only through its effects. A node reports the
//! events its stores caused and the events it scheduled, and says where its
//! process waits next. Values, expressions and 4-state live behind [`Compute`]:
//! edge classification (Table 9-2) happens at the store and reaches the
//! scheduler as an [`EdgeSet`].
//!
//! [`Design`] holds the static facts about each node. A planner that compiles
//! schedules reads only these, and [`simulate`] asserts that every run stays
//! within them, so what holds for the facts holds for any compute they describe.

#![feature(variant_count)]

pub mod engine;
mod reference;
pub mod slot;

use std::num::NonZeroU64;

pub use engine::{Candidate, End, Error, Limits, Run};
pub use reference::{Choose, Fifo, Seeded, simulate};
pub use smallvec::SmallVec;

/// A list that is almost always one or two long, kept inline up to two.
pub type Few<T> = SmallVec<[T; 2]>;

/// An event an event control can wait on (9.4.2): the implicit event of a
/// variable or net, which occurs on each change of its value, or a named event.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct EventId(pub u32);

/// A node: compute that runs to completion without suspending. A segment of a
/// process between two suspension points, an NBA update, a `->>` trigger or a
/// final procedure.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct NodeId(pub u32);

/// An event control (9.4.2): a point where a process waits on events.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct ControlId(pub u32);

/// A process template (6.1, 9.2): the code one thread of control runs. A
/// template with an initial node ([`Design::initial`]) gets one instance at
/// time 0; any template may get more at run time ([`Effects::spawn`]). The
/// scheduler knows only where an instance resumes; the rest of what a process
/// is stays in [`Compute`].
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct ProcessId(pub u32);

/// A running process: an instance of a [`ProcessId`] template, waiting at
/// most at one event control. Never reused, so a handle to an instance that
/// has ended refers to nothing. The instance started from a template's
/// initial node has the template's number; spawned ones are numbered after
/// every template.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct InstanceId(pub u64);

/// The kinds of one event, or the kinds a wait accepts.
///
/// Every event has [`EdgeSet::ANY`]. It also has [`EdgeSet::POS`] or
/// [`EdgeSet::NEG`] when the least significant bit made that edge (9.4.2,
/// Table 9-2). `ANY` is wider than [`EdgeSet::EDGE`]: x↔z, a change of any
/// other bit, and a named event's trigger have `ANY` and no edge. A wait on
/// `@(e)` accepts `ANY`, on `@(posedge e)` `POS`, on `@(negedge e)` `NEG`, on
/// `@(edge e)` `EDGE`; it is satisfied by an event that has any kind it
/// accepts.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct EdgeSet(u8);

impl EdgeSet {
    /// No kind.
    pub const EMPTY: Self = Self(0);
    /// The value changed, or a named event was triggered.
    pub const ANY: Self = Self(1);
    /// A posedge.
    pub const POS: Self = Self(2);
    /// A negedge.
    pub const NEG: Self = Self(4);
    /// `edge`: a posedge or a negedge.
    pub const EDGE: Self = Self(Self::POS.0 | Self::NEG.0);
    /// Every kind; the facts of a store whose edges are not known statically.
    pub const ALL: Self = Self(Self::ANY.0 | Self::EDGE.0);

    /// Whether `self` and `other` share a kind.
    pub const fn intersects(self, other: Self) -> bool {
        self.0 & other.0 != 0
    }

    /// Whether `self` has every kind of `other`.
    pub const fn contains(self, other: Self) -> bool {
        self.0 & other.0 == other.0
    }
}

impl std::ops::BitOr for EdgeSet {
    type Output = Self;

    fn bitor(self, other: Self) -> Self {
        Self(self.0 | other.0)
    }
}

/// The regions of a time slot, simulation (4.4.2) and PLI (4.4.3), in the
/// order 4.5 visits them. Preponed and Postponed are both.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub enum Region {
    /// 4.4.2.1, 4.4.3.1. Runs first in its slot; only an earlier slot can
    /// schedule into it. May not write or schedule into another region of
    /// the slot.
    Preponed,
    /// 4.4.3.2. Runs once, after Preponed; only an earlier slot can schedule
    /// into it.
    PreActive,
    /// 4.4.2.2. Events run in any order.
    Active,
    /// 4.4.2.3. `#0` in the active region set.
    Inactive,
    /// 4.4.3.3.
    PreNba,
    /// 4.4.2.4. Nonblocking assignment updates of the active region set.
    Nba,
    /// 4.4.3.4.
    PostNba,
    /// 4.4.3.5. May not write or schedule into the slot.
    PreObserved,
    /// 4.4.2.5. Property evaluation.
    Observed,
    /// 4.4.3.6.
    PostObserved,
    /// 4.4.2.6. Program, checker and action block code; events run in any order.
    Reactive,
    /// 4.4.2.7. `#0` in the reactive region set.
    ReInactive,
    /// 4.4.3.7.
    PreReNba,
    /// 4.4.2.8. Nonblocking assignment updates of the reactive region set.
    ReNba,
    /// 4.4.3.8.
    PostReNba,
    /// 4.4.3.9. Runs when every region from Active to Post-Re-NBA is empty.
    PrePostponed,
    /// 4.4.2.9, 4.4.3.10. Runs last in its slot; may not write or schedule into
    /// an earlier region of the slot.
    Postponed,
}

impl Region {
    /// The number of regions.
    pub const COUNT: usize = std::mem::variant_count::<Region>();

    /// Position in execution order.
    pub const fn index(self) -> usize {
        self as usize
    }

    /// Whether this region holds nonblocking assignment update events, which
    /// are performed in the order the statements executed (4.6 b).
    pub const fn is_nba(self) -> bool {
        matches!(self, Region::Nba | Region::ReNba)
    }

    /// Whether code running in this region may change a variable or net, or
    /// trigger a named event: not in Preponed (4.4.3.1), Pre-Observed
    /// (4.4.3.5) or Postponed (4.4.2.9).
    pub const fn may_write(self) -> bool {
        !matches!(
            self,
            Region::Preponed | Region::PreObserved | Region::Postponed
        )
    }

    /// Whether code running in this region may schedule into `into` of its
    /// own slot. Preponed may not schedule into another region of the slot
    /// (4.4.3.1), Pre-Observed into none (4.4.3.5), Postponed into none
    /// before it (4.4.2.9).
    pub const fn may_schedule_now(self, into: Region) -> bool {
        match self {
            Region::Preponed => matches!(into, Region::Preponed),
            Region::PreObserved => false,
            Region::Postponed => matches!(into, Region::Postponed),
            _ => true,
        }
    }

    /// The region an event queued in this one runs from: 4.5 moves the active
    /// region set into Active and the reactive set into Reactive; the others
    /// run where they are queued.
    pub const fn runs_in(self) -> Region {
        use Region::*;
        match self {
            Active | Inactive | PreNba | Nba | PostNba | PreObserved | Observed | PostObserved => {
                Active
            }
            Reactive | ReInactive | PreReNba | ReNba | PostReNba => Reactive,
            Preponed | PreActive | PrePostponed | Postponed => self,
        }
    }
}

/// The delay a scheduling site uses, as far as it is known statically.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Delay {
    /// Zero: the current slot.
    Zero,
    /// Always this many time units: a constant delay, including one a
    /// parameter fixes at elaboration (`#5`, `#(HALF)`).
    Const(NonZeroU64),
    /// Any; a delay expression whose value is not known statically (`#(d)`).
    Dynamic,
}

impl Delay {
    /// Whether `delay` is one this site may use.
    pub const fn admits(self, delay: u64) -> bool {
        match self {
            Delay::Zero => delay == 0,
            Delay::Const(d) => delay == d.get(),
            Delay::Dynamic => true,
        }
    }

    /// Whether this site may schedule into the current slot.
    pub const fn may_be_zero(self) -> bool {
        matches!(self, Delay::Zero | Delay::Dynamic)
    }

    /// Whether this site may schedule into a later slot.
    pub const fn may_be_later(self) -> bool {
        matches!(self, Delay::Const(_) | Delay::Dynamic)
    }
}

/// Static facts about a design: every node's possible effects, the controls, and
/// what runs at the start and the end of simulation.
#[derive(Clone, Debug, Default)]
pub struct Design {
    /// Indexed by [`NodeId`].
    pub nodes: Vec<Node>,
    /// Indexed by [`ControlId`].
    pub controls: Vec<EventControl>,
    /// Indexed by [`ProcessId`]: the region a wake resumes an instance of the
    /// template in. Active for a module process, Reactive for a program or
    /// checker process.
    pub process_regions: Vec<Region>,
    /// The initial node of each template that has one, scheduled in the
    /// template's region at time 0 (4.5). An initial or always procedure
    /// starts at the beginning of simulation (9.2: "The initial and always
    /// procedures are enabled at the beginning of a simulation"); one whose
    /// first statement is an event control has an initial node that only
    /// waits.
    pub initial: Vec<NodeId>,
    /// Final procedures (9.2.3), run once when simulation ends.
    pub finals: Vec<NodeId>,
}

/// What one node may do when it runs.
#[derive(Clone, Debug, Default)]
pub struct Node {
    /// The template this node is a segment of. `None` for an NBA update, a
    /// `->>` trigger or a final procedure.
    pub process: Option<ProcessId>,
    /// Events a run may report, each with every kind it may have.
    pub may_events: Few<(EventId, EdgeSet)>,
    /// Nodes a run may schedule, into which region, with which delays. A node of
    /// a process may schedule only its own template's nodes: its continuation,
    /// in the template's region or, for `#0`, the inactive region of its set
    /// (4.4.2.3, 4.4.2.7).
    pub may_schedule: Few<(NodeId, Region, Delay)>,
    /// Event controls a run may end waiting at.
    pub may_wait: Few<ControlId>,
    /// Nodes a run may start a new instance at ([`Effects::spawn`]), each
    /// with how many one run may start there.
    pub may_spawn: Few<(NodeId, Spawns)>,
    /// Nodes a run may move another instance to ([`Effects::interrupt`]).
    pub may_interrupt: Few<NodeId>,
    /// Templates whose instances a run may end ([`Effects::interrupt`]
    /// without a continuation).
    pub may_kill: Few<ProcessId>,
    /// Whether a run may end its own instance ([`Exit::End`]). A node of no
    /// process always ends, and needs no fact for it.
    pub may_end: bool,
    /// Whether a run may call `$finish` ([`Effects::finish`]).
    pub may_finish: bool,
}

/// How many instances one run may start at a spawn target.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Spawns {
    /// Exactly one in every run that does not finish: `fork ... join_none`
    /// on every path through the segment.
    Always,
    /// At most one: `fork ... join_none` reached at most once per run.
    Once,
    /// Any number: a fork in a loop with no timing control in its body.
    Many,
}

/// An event control (9.4.2): the process resumes once, at `resume`, on the
/// first event satisfying one of `events` (9.4.2.1).
#[derive(Clone, Debug)]
pub struct EventControl {
    /// Each event with the kinds that wake on it.
    pub events: Few<(EventId, EdgeSet)>,
    /// The node the process continues at.
    pub resume: NodeId,
}

impl Design {
    /// Checks that the facts are well formed.
    ///
    /// # Panics
    ///
    /// On an identifier out of range, a process region other than Active or
    /// Reactive, a template with more than one initial node, an event a node may
    /// report without `ANY` (every report has it), a node scheduling another
    /// template's node, a process segment scheduled outside its template's
    /// region and the inactive region of that set (4.4.2.3, 4.4.2.7), a spawn or
    /// interrupt target of no template, a spawn target listed twice, a control
    /// resuming another template, a Preponed or Pre-Active schedule in the
    /// current slot, or a final procedure that is a process segment or may spawn
    /// (9.2.3: its statements are those allowed in a function, and 13.4.4 makes
    /// `fork ... join_none` there an error).
    pub fn validate(&self) {
        let node = |n: NodeId| {
            self.nodes
                .get(n.0 as usize)
                .unwrap_or_else(|| panic!("{n:?} out of range"))
        };
        let mut starts = vec![0u32; self.process_regions.len()];
        for &n in &self.initial {
            let p = node(n)
                .process
                .unwrap_or_else(|| panic!("initial {n:?} is not a process segment"));
            *starts
                .get_mut(p.0 as usize)
                .unwrap_or_else(|| panic!("initial {n:?}: {p:?} out of range")) += 1;
        }
        for (p, (&region, &count)) in self.process_regions.iter().zip(&starts).enumerate() {
            assert!(
                matches!(region, Region::Active | Region::Reactive),
                "process {p} resumes in {region:?}"
            );
            assert!(count <= 1, "process {p} has {count} initial nodes");
        }
        for (i, n) in self.nodes.iter().enumerate() {
            if let Some(p) = n.process {
                assert!(
                    (p.0 as usize) < self.process_regions.len(),
                    "node {i}: {p:?} out of range"
                );
            }
            for &(id, kinds) in &n.may_events {
                assert!(
                    kinds.contains(EdgeSet::ANY),
                    "node {i} may report {id:?} as {kinds:?}, without ANY"
                );
            }
            for &(target, region, delay) in &n.may_schedule {
                let t = node(target);
                assert!(
                    t.process.is_none() || t.process == n.process,
                    "node {i} schedules {target:?} of another process"
                );
                if let Some(p) = t.process {
                    let home = self.process_regions[p.0 as usize];
                    let inactive = match home {
                        Region::Active => Region::Inactive,
                        _ => Region::ReInactive,
                    };
                    assert!(
                        region == home || region == inactive,
                        "node {i} continues a process of {home:?} at {target:?} in {region:?}"
                    );
                }
                assert!(
                    !matches!(region, Region::Preponed | Region::PreActive) || !delay.may_be_zero(),
                    "node {i} may schedule {target:?} into the current slot's {region:?}"
                );
            }
            let spawns = n.may_spawn.iter().map(|&(m, _)| m);
            for target in spawns.clone().chain(n.may_interrupt.iter().copied()) {
                assert!(
                    node(target).process.is_some(),
                    "node {i} may start or move an instance at {target:?} of no process"
                );
            }
            for (j, target) in spawns.enumerate() {
                assert!(
                    n.may_spawn[..j].iter().all(|&(m, _)| m != target),
                    "node {i} lists spawn target {target:?} twice"
                );
            }
            for &k in &n.may_wait {
                let control = self
                    .controls
                    .get(k.0 as usize)
                    .unwrap_or_else(|| panic!("node {i}: {k:?} out of range"));
                assert!(
                    n.process.is_some() && node(control.resume).process == n.process,
                    "node {i} may wait at {k:?}, which resumes another process"
                );
            }
        }
        for &n in &self.finals {
            assert!(
                node(n).process.is_none(),
                "final {n:?} is a process segment"
            );
            assert!(node(n).may_spawn.is_empty(), "final {n:?} may spawn");
        }
    }
}

/// Dynamic behavior, opaque to the scheduler.
pub trait Compute {
    /// Data a scheduled node carries; for an NBA update, the sampled right-hand
    /// side.
    type Arg;

    /// Runs `node` for `instance` (`None` for a node of no process) with the
    /// data it was scheduled with (`None` for a first node, a wake or an
    /// interrupt), reports its effects in program order, and says how it
    /// ended. After [`Effects::finish`] it reports nothing more and returns.
    fn run(
        &mut self,
        node: NodeId,
        instance: Option<InstanceId>,
        arg: Option<Self::Arg>,
        fx: &mut impl Effects<Self::Arg>,
    ) -> Exit;
}

/// How a run ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Exit {
    /// The process waits at an event control.
    Wait(ControlId),
    /// The process scheduled its own continuation (`#d`, `#0`).
    Yield,
    /// The process, or the node that is no process segment, is done.
    End,
}

/// The effects a running node reports to the scheduler.
pub trait Effects<A> {
    /// A store changed the value of the variable or net `id`, or the named
    /// event `id` was triggered.
    fn event(&mut self, id: EventId, edges: EdgeSet);
    /// Schedules `node` with `arg` into `region` of the slot `delay` after now.
    fn schedule(&mut self, node: NodeId, delay: u64, region: Region, arg: Option<A>);
    /// The current simulation time; read-only. Time advances only when the
    /// scheduler moves to the next nonempty slot (4.5); compute decides which
    /// slots get events through `schedule`'s delay.
    fn now(&self) -> u64;
    /// `$finish` (20.2).
    fn finish(&mut self);
    /// Starts a new instance of the template `node` belongs to, at `node`, in
    /// the template's region of the current slot. The instance runs no earlier
    /// than the end of this run, since a run is never interrupted (so the
    /// children of a fork start once the parent blocks, 9.3.2).
    fn spawn(&mut self, node: NodeId) -> InstanceId;
    /// Ends whatever `instance` is pending or waiting on. With `then`, a node
    /// of its template, it continues there in its region of the current slot;
    /// without, it ends. An instance that has ended is left alone. Everything
    /// 9.6 and 9.7 do to another process (`kill`, `disable fork`, `disable` of
    /// a block or task, `suspend`, `resume`, the bookkeeping of `join`, `wait
    /// fork`, `await` and `status`) is compute built on this, `spawn` and
    /// events; the running instance ends itself by how its run ends instead.
    fn interrupt(&mut self, instance: InstanceId, then: Option<NodeId>);
}
