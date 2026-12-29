// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! A schedule: the reference's 4.5 loop specialized to a design's facts.
//!
//! A **timeline** is a set of pending events whose times are known relative to
//! one another: a base time, and each event's offset Δ from it. Simulation
//! starts with one, the root. What a run makes pending joins the run's
//! timeline, except a schedule whose delay the facts do not fix
//! ([`sched_model::Delay::Dynamic`]), whose offset to the others is not known
//! statically, or one far enough that a capped exploration keeps it out of
//! the graph ([`Schedule::far`]): those start a new timeline ([`lands`]).
//!
//! A timeline runs in a [`Graph`]. Its **cells** are where an event can be
//! pending: one per (Δ, region, node), and in a nonblocking assignment region
//! one log in creation order (4.6 b). Its **states** are positions in 4.5's
//! loop, each claiming which cells may hold an event there; a state is a pass
//! of one region in the current slot, or the end of the slot. Which state
//! follows is decided by [`Next`], which tests only whether a cell holds an
//! event, and only where that selects what runs next or fixes where an
//! instance is; region order and time advance are the graph's edges, not a
//! loop at run time.
//!
//! A pass runs a [`Walk`]: run items in an order the plan proves complete, so
//! that a region is empty when its walk ends, without a pending bit per node.
//!
//! When several timelines have events in one slot, a run-time slot phase runs
//! 4.5 over the union of their next regions, and merges their nonblocking
//! assignment logs by creation order. With a single timeline none of that
//! runs: the slot is the timeline's path through its graph.

use std::num::NonZeroU64;

use sched_model::{Delay, Node, NodeId, Region};

/// A design's schedule.
#[derive(Clone, Debug, Default)]
pub struct Schedule {
    /// The root timeline's graph is the first; it starts at its
    /// [`Graph::start`] at time 0, its cells holding the initial nodes.
    pub graphs: Vec<Graph>,
    /// Where a schedule starts a new timeline.
    pub dynamic: Vec<Dynamic>,
    /// Constant delays this long or longer start a timeline too, so that no
    /// graph's Δ grows with the design's longest delay. `None` unless
    /// exploration reached its cap and needed it.
    pub far: Option<NonZeroU64>,
}

/// Where a schedule of `node` into `region` after `delay`, by a node whose
/// facts are `by`, makes it pending: Δ in the scheduling timeline, or `None`
/// for a new timeline, when no site of `by` with a delay the facts fix admits
/// `delay`, or it is `far` or longer.
pub fn lands(
    by: &Node,
    node: NodeId,
    region: Region,
    delay: u64,
    far: Option<NonZeroU64>,
) -> Option<u64> {
    let fixed = by
        .may_schedule
        .iter()
        .any(|&(n, r, d)| n == node && r == region && d != Delay::Dynamic && d.admits(delay));
    let far = far.is_some_and(|far| delay >= far.get());
    (fixed && !far).then_some(delay)
}

/// A graph, by index into [`Schedule::graphs`].
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct GraphId(pub u32);

/// A cell, by index into [`Graph::cells`].
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct CellId(pub u32);

/// A state, by index into [`Graph::states`].
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct StateId(pub u32);

/// A walk, by index into [`Graph::walks`].
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct WalkId(pub u32);

/// The new timeline a schedule of `node` into `region` starts ([`lands`]).
#[derive(Clone, Debug)]
pub struct Dynamic {
    /// The node scheduled.
    pub node: NodeId,
    /// The region it is scheduled into.
    pub region: Region,
    /// The graph the timeline runs in, from its start, with the event in the
    /// cell for (0, `region`, `node`).
    pub graph: GraphId,
}

/// The states one timeline can be in, and where its events can be pending.
#[derive(Clone, Debug)]
pub struct Graph {
    /// Indexed by [`CellId`].
    pub cells: Vec<Cell>,
    /// Indexed by [`StateId`].
    pub states: Vec<State>,
    /// Indexed by [`WalkId`]. A walk is shared by every state and item that
    /// runs it.
    pub walks: Vec<Walk>,
    /// Where a timeline goes when it starts, at its base time: its first
    /// cells are known then, not when it was created, since an interrupt may
    /// leave them stale in between.
    pub start: Next,
}

/// Where events can be pending.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct Cell {
    /// Time after the timeline's current slot.
    pub delta: u64,
    /// The region.
    pub region: Region,
    /// The node; `None` for the region's log, which holds every event in it in
    /// creation order: a nonblocking assignment region's events, or, in the
    /// region a pass runs in, the ones it promoted from there.
    pub node: Option<NodeId>,
}

/// A position in 4.5's loop.
#[derive(Clone, Debug)]
pub struct State {
    /// The cells that may hold a live event on entry; every other cell holds
    /// none. A [`Presence::Definite`] one holds one.
    pub claims: Vec<(CellId, Presence)>,
    /// What the timeline does here.
    pub step: Step,
}

/// Whether a cell holds an event.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Presence {
    /// Not known: it depends on values, such as whether a run reached the site
    /// that scheduled it, or exploration merged states that differ in it
    /// ([`crate::Settings::cap`]).
    Maybe,
    /// Always.
    Definite,
}

/// What a timeline does in a state.
#[derive(Clone, Debug)]
pub enum Step {
    /// A pass of the region 4.5 runs next.
    Pass(Pass),
    /// The timeline has nothing left in its current slot. `Next` is taken when
    /// time advances; its leaves are [`Next::Advance`] or [`Next::Done`].
    End(Next),
}

/// 4.5's `move events in R to the <first> region` and `execute_region` for
/// that region.
#[derive(Clone, Debug)]
pub struct Pass {
    /// R: the region whose events run. Preponed, Pre-Active, Pre-Postponed and
    /// Postponed run where they are; a region of the active or reactive set
    /// is promoted into Active or Reactive first ([`Pass::region`]).
    pub from: Region,
    /// The cells of `from` with the cells of [`Pass::region`] they move to;
    /// none if `from` runs where it is.
    pub promote: Vec<(CellId, CellId)>,
    /// The pass. When it ends, the region holds no live event in this timeline.
    pub walk: WalkId,
    /// Where the timeline goes after the pass, in this slot or at its end.
    pub next: Next,
}

impl Pass {
    /// The region the pass runs in.
    pub fn region(&self) -> Region {
        self.from.runs_in()
    }
}

/// The edge out of a state, chosen by whether cells hold live events.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Next {
    /// To a state of the same slot.
    Goto(StateId),
    /// Whether `cell` holds a live event.
    If {
        /// The cell tested.
        cell: CellId,
        /// Taken if it does.
        then: Box<Next>,
        /// Taken if it does not.
        otherwise: Box<Next>,
    },
    /// To the timeline's next slot.
    Advance(Box<Advance>),
    /// No live event is left: the timeline ends.
    Done,
}

/// Time advance by a static amount.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Advance {
    /// How far.
    pub delta: NonZeroU64,
    /// Each cell at or past `delta` with the cell it becomes. Cells before
    /// `delta` hold no live event.
    pub moves: Vec<(CellId, CellId)>,
    /// Taken once the cells have moved, in the new slot.
    pub then: Next,
}

/// One pass's code: items in order. The items of the components a component
/// dominates directly follow its own, so code generation can nest their
/// tests under it.
pub type Walk = Vec<Item>;

/// One item of a walk.
#[derive(Clone, Debug)]
pub enum Item {
    /// Runs every live event the cell holds when the item starts, in any
    /// order (4.7).
    Run(CellId),
    /// Runs every live event the log holds, in creation order (4.6 b).
    Log(CellId),
    /// Repeats the walk while one of its cells holds a live event, at most
    /// `settle` times; whatever it leaves is run by the next wave of the
    /// pass.
    Loop {
        /// The loop's items.
        walk: WalkId,
        /// The bound, at least 1.
        settle: u32,
    },
}
