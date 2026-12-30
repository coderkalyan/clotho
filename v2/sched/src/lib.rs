// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The scheduler, planned from the reference model's static facts.
//!
//! [`Plan::new`] computes the static part of scheduling a
//! [`sched_model::Design`]: the graph of what can make what pending in one
//! pass, its strongly connected components in topological order, each
//! component's dominator, and the event controls each event may wake.
//! [`Schedule`] is the reference's 4.5 loop specialized to the facts,
//! explored by [`Schedule::new`], and [`execute`] runs one over compute.
//!
//! # Timelines, cells and states
//!
//! A **timeline** is a set of pending events whose times are known relative to
//! one another: a base time, and each event's offset Δ from it. Simulation
//! starts with one, the root. What a run makes pending joins the run's
//! timeline, except a schedule whose delay the facts do not fix
//! ([`sched_model::Delay::Dynamic`]), whose offset to the others is not known
//! statically, or one far enough that a capped exploration keeps it out of
//! the graph ([`Schedule::far`]): those start a new timeline ([`lands`]). A
//! wake, a move or a spawn makes its event pending at Δ = 0 of the running
//! timeline.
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
//! that going through them once, each loop until it settles, empties the
//! region.
//!
//! # Order
//!
//! Where the LRM leaves the order of events open (4.7), the schedule commits
//! to one: a walk's items run in the order they are listed, and a loop settles
//! before the item after it runs. Nothing is owed a turn: a loop that only a
//! later item could end reaches the limit on a slot's runs. The order is a
//! refinement of 4.5, so the reference can make the same runs in the same
//! order. Code generated from a schedule makes no ordering decision, and is
//! checked against the schedule alone. The one order a walk leaves open is
//! that of the events in one cell, where any is legal; the run-time queue
//! that holds them fixes it.
//!
//! # Several timelines
//!
//! When several timelines have events in one slot, a run-time slot phase runs
//! 4.5 over the union of their next regions, and merges their nonblocking
//! assignment logs by creation order. With a single timeline none of that
//! runs: the slot is the timeline's path through its graph. A design has a
//! single timeline when [`Schedule::dynamic`] is empty.
//!
//! # Run-time state
//!
//! A schedule may keep scheduling state at run time, such as a queue, a pending
//! bit or a table, only where one of these stops it from being static:
//!
//! - a delay the facts do not fix ([`sched_model::Delay::Dynamic`]);
//! - a number of live instances that the analysis cannot bound;
//! - a wait list known only at run time;
//! - an exploration that reached a limit of [`Settings`];
//! - a fact that depends on a value and that compute does not declare.
//!
//! # Events and liveness
//!
//! An event is a node made pending, for an instance of the node's template or,
//! for a node of no process, for none. An instance's event is **live** while
//! the instance is pending with the ticket the event carries
//! ([`sched_model::engine::Event`]): an interrupt, a wait or the instance's
//! end leaves it stale. An event of a node of no process is always live. A
//! stale event is never run, and may be dropped at any time.
//!
//! A cell holds any number of events: the instances of one template, and the
//! schedules of a node of no process, share their node's cells.
//!
//! A state's claims hold when the timeline enters it: a cell it does not claim
//! holds no live event, and a [`Presence::Definite`] one holds at least one.
//! A run may leave a claimed event stale before its item reaches it, so code
//! that runs an event still tests that it is live.
//!
//! # Edges
//!
//! [`Graph::start`], [`Pass::next`] and [`Advance::then`] lead, through
//! [`Next::If`] tests, only to a [`Next::Goto`]: a state of the same slot. The
//! edge of [`Step::End`] leads only to a [`Next::Advance`] or [`Next::Done`].

mod explore;
mod interp;
mod ir;
mod plan;
mod sources;
mod walk;

pub use explore::Settings;
pub use interp::execute;
pub use ir::{
    Advance, Cell, CellId, Dynamic, Graph, GraphId, Item, Next, Pass, Presence, Reached, Schedule,
    State, StateId, Step, Walk, WalkId, lands,
};
pub use plan::{Component, Dominator, Plan, Root, Wake};
