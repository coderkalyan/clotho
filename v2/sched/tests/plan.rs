// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Ranks: producers before consumers, components contiguous, linear in size.

use sched::Plan;
use sched_model::{
    ControlId, Design, EdgeSet, EventControl, EventId, Few, Node, NodeId, ProcessId, Region,
};

/// One gate process per entry: node i waits on `inputs` (accepting `accepts`)
/// and reports `outputs` (with kinds `reports`). Returns the design.
fn gates(spec: &[(&[u32], EdgeSet, &[u32], EdgeSet)]) -> Design {
    let mut d = Design::default();
    for (i, &(inputs, accepts, outputs, reports)) in spec.iter().enumerate() {
        let n = NodeId(i as u32);
        d.process_regions.push(Region::Active);
        d.initial.push(n);
        d.controls.push(EventControl {
            events: inputs.iter().map(|&e| (EventId(e), accepts)).collect(),
            resume: n,
        });
        d.nodes.push(Node {
            process: Some(ProcessId(i as u32)),
            may_events: outputs.iter().map(|&e| (EventId(e), reports)).collect(),
            may_wait: Few::from_slice(&[ControlId(i as u32)]),
            ..Node::default()
        });
    }
    d.validate();
    d
}

const ALL: EdgeSet = EdgeSet::ALL;
const ANY: EdgeSet = EdgeSet::ANY;

#[test]
fn producers_rank_before_consumers() {
    // Created out of order: c, d, b, a. a -> b -> c, and d after both.
    let (e0, e1, unused) = (0, 1, 9);
    let d = gates(&[
        (&[e1], ANY, &[], ALL),
        (&[e0, e1], ANY, &[], ALL),
        (&[e0], ANY, &[e1], ALL),
        (&[unused], ANY, &[e0], ALL),
    ]);
    let r = Plan::new(&d).rank;
    let (c, dd, b, a) = (r[0], r[1], r[2], r[3]);
    assert!(a < b && b < c, "{r:?}");
    assert!(a < dd && b < dd, "{r:?}");
}

#[test]
fn a_cycle_ranks_contiguously_between_its_neighbours() {
    // v after the cycle {x, y}, which comes after u.
    let (u, x, y, unused) = (0, 1, 2, 9);
    let d = gates(&[
        (&[y], ANY, &[], ALL),
        (&[unused], ANY, &[u], ALL),
        (&[u, y], ANY, &[x], ALL),
        (&[x], ANY, &[y], ALL),
    ]);
    let r = Plan::new(&d).rank;
    let (rv, ru, rx, ry) = (r[0], r[1], r[2], r[3]);
    assert_eq!(rx.abs_diff(ry), 1, "{r:?}");
    assert!(ru < rx.min(ry) && rx.max(ry) < rv, "{r:?}");
}

/// A writer of posedges only cannot wake a negedge waiter, so the waiter
/// ranks before it when the waiter feeds the writer. With the kinds merged,
/// the two would form one component, and this creation order would rank the
/// writer first.
#[test]
fn unaccepted_kinds_add_no_order() {
    let (e, f) = (0, 1);
    let d = gates(&[
        (&[e], EdgeSet::NEG, &[f], ALL),
        (&[f], ANY, &[e], EdgeSet::ANY | EdgeSet::POS),
    ]);
    let r = Plan::new(&d).rank;
    assert!(r[0] < r[1], "{r:?}");
}

/// Tarjan runs on an explicit stack: a chain far deeper than a test thread's
/// stack plans, in order.
#[test]
fn a_deep_chain_plans_in_order() {
    let n = 200_000u32;
    let mut d = Design::default();
    for i in 0..n {
        d.process_regions.push(Region::Active);
        d.initial.push(NodeId(i));
        d.controls.push(EventControl {
            events: Few::from_slice(&[(EventId(i), ANY)]),
            resume: NodeId(i),
        });
        d.nodes.push(Node {
            process: Some(ProcessId(i)),
            may_events: Few::from_slice(&[(EventId(i + 1), ALL)]),
            may_wait: Few::from_slice(&[ControlId(i)]),
            ..Node::default()
        });
    }
    let r = Plan::new(&d).rank;
    assert!(r.windows(2).all(|w| w[0] < w[1]));
}
