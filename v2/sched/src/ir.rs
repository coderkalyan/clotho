// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! A schedule: the reference's 4.5 loop specialized to a design's facts. The
//! model it follows is the crate's documentation.

use std::num::NonZeroU64;

use sched_model::{Delay, Node, NodeId, Region};

/// A design's schedule.
#[derive(Clone, Debug, Default)]
pub struct Schedule {
    /// The root timeline's graph is the first; it starts at its
    /// [`Graph::start`] at time 0, its cells holding the initial nodes.
    pub graphs: Vec<Graph>,
    /// Where a schedule starts a new timeline; empty if the design has one
    /// timeline, the root.
    pub dynamic: Vec<Dynamic>,
    /// Constant delays this long or longer start a timeline too, so that no
    /// graph's Δ grows with the design's longest delay. `None` unless
    /// exploration reached its cap and needed it.
    pub far: Option<NonZeroU64>,
    /// What else exploration gave up.
    pub reached: Reached,
}

/// What exploration gave up to stay within its [`crate::Settings`], besides
/// the delays of [`Schedule::far`]. The schedule is right whatever it says;
/// raising the setting may give one that tests less at run time.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Reached {
    /// Some spawn sites were not followed as sources because of
    /// [`crate::Settings::sources`].
    pub sources: bool,
    /// No spawn site was followed, and no test was added to fix where an
    /// instance is, because either took a graph to [`crate::Settings::cap`].
    pub untracked: bool,
    /// States that differ were merged into one because of
    /// [`crate::Settings::cap`].
    pub merged: bool,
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
/// [`Schedule::dynamic`] has one per `(node, region)` a schedule may start a
/// timeline at. Every such schedule starts a timeline of its own, so several
/// may run one graph at once, each with its own cells.
#[derive(Clone, Debug)]
pub struct Dynamic {
    /// The node scheduled.
    pub node: NodeId,
    /// The region it is scheduled into.
    pub region: Region,
    /// The graph the timeline runs in, from its start, with the event in the
    /// cell for (0, `region`, `node`), or in the log (0, `region`) of a
    /// nonblocking assignment region.
    pub graph: GraphId,
}

/// The states one timeline can be in, and where its events can be pending.
#[derive(Clone, Debug)]
pub struct Graph {
    /// Indexed by [`CellId`]; no cell is listed twice.
    pub cells: Vec<Cell>,
    /// Indexed by [`StateId`].
    pub states: Vec<State>,
    /// Indexed by [`WalkId`]. A walk is shared by every state and item that
    /// runs it.
    pub walks: Vec<Walk>,
    /// Where a timeline goes when it starts, at its base time: for one a run
    /// starts in the current slot, as soon as that run returns. Its first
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
    /// none. A [`Presence::Definite`] one holds at least one.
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
    /// Always: at least one.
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
    /// The cells of `from` with the cells of [`Pass::region`] they move to,
    /// before the walk; none if `from` runs where it is. A destination holds
    /// no live event before, and a source none after.
    pub promote: Vec<(CellId, CellId)>,
    /// The pass, run in waves: a wave runs the walk's items in order, and the
    /// pass ends after a wave in which no [`Item::Loop`] left a live event in
    /// its cells. Every event the pass runs runs as code of `from`. When the
    /// pass ends, the cells at Δ = 0 in [`Pass::region`] hold no live event
    /// in this timeline. If `from` was promoted, what the pass scheduled into
    /// it again waits for the next promotion; otherwise it ran in this pass.
    pub walk: WalkId,
    /// Where the timeline goes after the pass: a state of this slot.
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
    /// Each cell that may hold a live event, all at or past `delta`, with the
    /// cell it becomes, all at once.
    pub moves: Vec<(CellId, CellId)>,
    /// Taken once the cells have moved, in the new slot.
    pub then: Next,
}

/// One pass's code: items in order.
pub type Walk = Vec<Item>;

/// One item of a walk.
#[derive(Clone, Debug)]
pub enum Item {
    /// Runs the events the cell holds when the item starts, in any order (4.7),
    /// each if it is still live when its turn comes; what runs make pending in
    /// the cell meanwhile waits for a later item or wave.
    Run(CellId),
    /// Runs the events the log holds when the item starts, in creation order
    /// (4.6 b), each if it is still live when its turn comes.
    Log(CellId),
    /// Repeats the walk at most `settle` times, testing before each time
    /// whether one of its cells, nested loops' included, holds a live event,
    /// and stopping if none does. Whatever it leaves makes the pass run
    /// another wave.
    Loop {
        /// The loop's items.
        walk: WalkId,
        /// The bound, at least 1.
        settle: u32,
    },
}
