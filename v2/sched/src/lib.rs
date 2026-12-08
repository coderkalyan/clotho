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

mod plan;

pub use plan::{Component, Dominator, Plan, Root, Wake};
