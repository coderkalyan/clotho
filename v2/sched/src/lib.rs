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

mod explore;
mod interp;
mod ir;
mod plan;
mod sources;
mod walk;

pub use explore::Settings;
pub use interp::execute;
pub use ir::{
    Advance, Cell, CellId, Dynamic, Graph, GraphId, Item, Next, Pass, Presence, Schedule, State,
    StateId, Step, Walk, WalkId, lands,
};
pub use plan::{Component, Dominator, Plan, Root, Wake};
