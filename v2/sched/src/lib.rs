// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The scheduler, planned from the reference model's static facts and checked
//! against the reference.
//!
//! [`Plan::new`] computes the static part of scheduling from a
//! [`sched_model::Design`]: a rank per node and the event controls each event
//! may wake. [`run`] simulates the design with a plan and the same
//! [`sched_model::Compute`] the reference takes, and its runs are runs the
//! reference allows.
//!
//! For codegen, the plan is what gets compiled in: a node's rank indexes the
//! table of compiled segments, and an event's wakes are constant at every
//! store site that reports it, so the site tests its few controls inline. The
//! executor's state (a pending bitmap per region, process states, the NBA log,
//! later slots) is the runtime's. Not planned yet: code shared across
//! instances (ranks are per flattened node), run-time wait lists, and creating
//! or ending processes at run time.

mod exec;
mod plan;
mod rank_set;

pub use exec::run;
pub use plan::{Plan, Wake};
