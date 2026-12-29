// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Hand-built schedules run by the interpreter and replayed through the
//! reference: every run, the outcome, the end time and the final compute
//! state must match. Expected values come from the clause each test cites.

mod common;

use std::num::NonZeroU64;

use common::{Act, LIMITS, Tb, replayed};
use sched::{
    Advance, Cell, CellId, Graph, GraphId, Item, Next, Pass, Precision, Presence, Schedule, State,
    StateId, Step, WalkId, execute,
};
use sched_model::{EdgeSet, End, Exit, NodeId, Region};

fn cell(delta: u64, region: Region, node: Option<NodeId>) -> Cell {
    Cell {
        delta,
        region,
        node,
    }
}

fn pass(from: Region, promote: &[(u32, u32)], walk: u32, next: Next) -> Step {
    Step::Pass(Pass {
        from,
        promote: promote
            .iter()
            .map(|&(a, b)| (CellId(a), CellId(b)))
            .collect(),
        walk: WalkId(walk),
        next,
    })
}

fn state(claims: &[(u32, Presence)], step: Step) -> State {
    State {
        claims: claims.iter().map(|&(c, p)| (CellId(c), p)).collect(),
        step,
    }
}

fn run(cells: &[u32]) -> Vec<Item> {
    cells.iter().map(|&c| Item::Run(CellId(c))).collect()
}

fn goto(s: u32) -> Next {
    Next::Goto(StateId(s))
}

fn moves(pairs: &[(u32, u32)]) -> Vec<(CellId, CellId)> {
    pairs.iter().map(|&(a, b)| (CellId(a), CellId(b))).collect()
}

use Presence::Definite as D;
use Region::{Active, Inactive, Nba};

/// `initial begin #5 x = 1; end` and `initial @(x) $display("w");`: 9.4.1
/// resumes p 5 later, and its store wakes w (9.4.2) in the same slot.
fn delay_and_wake(walk_at_5: &[u32]) -> (Tb, Schedule) {
    let mut tb = Tb::default();
    let x = tb.event();
    let [p0, p1] = tb.process();
    let [w0, w1] = tb.process();
    let k = tb.control(x, EdgeSet::ANY, w1);
    tb.def(p0, &[Act::Sched(p1, 5, Active, None)], Exit::Yield, &[]);
    tb.def(p1, &[Act::Store(x, 1)], Exit::End, &[]);
    tb.def(w0, &[], Exit::Wait(k), &[]);
    tb.def(w1, &[Act::Log("w")], Exit::End, &[]);
    let graph = Graph {
        cells: vec![
            cell(0, Active, Some(p0)),
            cell(0, Active, Some(w0)),
            cell(5, Active, Some(p1)),
            cell(0, Active, Some(p1)),
            cell(0, Active, Some(w1)),
        ],
        walks: vec![run(&[0, 1]), run(walk_at_5)],
        states: vec![
            state(&[(0, D), (1, D)], pass(Active, &[], 0, goto(1))),
            state(
                &[(2, D)],
                Step::End(Next::Advance(Box::new(Advance {
                    delta: NonZeroU64::new(5).expect("positive"),
                    moves: moves(&[(2, 3)]),
                    then: goto(2),
                }))),
            ),
            state(&[(3, D)], pass(Active, &[], 1, goto(3))),
            state(&[], Step::End(Next::Done)),
        ],
        start: goto(0),
    };
    let schedule = Schedule {
        graphs: vec![graph],
        ..Schedule::default()
    };
    (tb, schedule)
}

#[test]
fn a_delay_and_a_wake_replay() {
    let (tb, schedule) = delay_and_wake(&[3, 4]);
    let run = replayed(&tb, &schedule);
    assert_eq!(run.compute.labels(), ["w"]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 5));
}

#[test]
#[should_panic(expected = "the pass left cell 4 pending")]
fn a_walk_missing_a_woken_node_is_caught() {
    let (tb, schedule) = delay_and_wake(&[3]);
    execute(&tb.design, &schedule, tb.script(), LIMITS);
}

#[test]
#[should_panic(expected = "cell 2 holds an event it does not claim")]
fn an_unclaimed_pending_event_is_caught() {
    let (tb, mut schedule) = delay_and_wake(&[3, 4]);
    schedule.graphs[0].states[1].claims.clear();
    execute(&tb.design, &schedule, tb.script(), LIMITS);
}

#[test]
#[should_panic(expected = "definite cell 3 is empty")]
fn a_false_definite_claim_is_caught() {
    let (tb, mut schedule) = delay_and_wake(&[3, 4]);
    schedule.graphs[0].states[3].claims.push((CellId(3), D));
    execute(&tb.design, &schedule, tb.script(), LIMITS);
}

/// Two timelines started by delays the facts leave open share a slot. 4.6 b:
/// the updates are performed in the order created, across timelines: p1 and
/// q1 run in Active before p2 (Inactive, 4.4.2.3), so p2's update is last.
#[test]
fn nonblocking_updates_merge_across_timelines_in_creation_order() {
    let mut tb = Tb::default();
    let x = tb.event();
    let u = tb.node(None);
    let [p0, p1, p2] = tb.process();
    let [q0, q1] = tb.process();
    tb.def(u, &[Act::StoreArg(x)], Exit::End, &[]);
    tb.def(p0, &[Act::Sched(p1, 3, Active, None)], Exit::Yield, &[p1]);
    tb.def(
        p1,
        &[
            Act::Sched(u, 0, Nba, Some(1)),
            Act::Sched(p2, 0, Inactive, None),
        ],
        Exit::Yield,
        &[],
    );
    tb.def(p2, &[Act::Sched(u, 0, Nba, Some(3))], Exit::End, &[]);
    tb.def(q0, &[Act::Sched(q1, 3, Active, None)], Exit::Yield, &[q1]);
    tb.def(q1, &[Act::Sched(u, 0, Nba, Some(2))], Exit::End, &[]);
    let root = Graph {
        cells: vec![cell(0, Active, Some(p0)), cell(0, Active, Some(q0))],
        walks: vec![run(&[0, 1])],
        states: vec![
            state(&[(0, D), (1, D)], pass(Active, &[], 0, goto(1))),
            state(&[], Step::End(Next::Done)),
        ],
        start: goto(0),
    };
    let p = Graph {
        cells: vec![
            cell(0, Active, Some(p1)),
            cell(0, Inactive, Some(p2)),
            cell(0, Active, Some(p2)),
            cell(0, Nba, None),
            cell(0, Active, None),
        ],
        walks: vec![run(&[0]), run(&[2]), vec![Item::Log(CellId(4))]],
        states: vec![
            state(&[(0, D)], pass(Active, &[], 0, goto(1))),
            state(&[(1, D), (3, D)], pass(Inactive, &[(1, 2)], 1, goto(2))),
            state(&[(3, D)], pass(Nba, &[(3, 4)], 2, goto(3))),
            state(&[], Step::End(Next::Done)),
        ],
        start: goto(0),
    };
    let q = Graph {
        cells: vec![
            cell(0, Active, Some(q1)),
            cell(0, Nba, None),
            cell(0, Active, None),
        ],
        walks: vec![run(&[0]), vec![Item::Log(CellId(2))]],
        states: vec![
            state(&[(0, D)], pass(Active, &[], 0, goto(1))),
            state(&[(1, D)], pass(Nba, &[(1, 2)], 1, goto(2))),
            state(&[], Step::End(Next::Done)),
        ],
        start: goto(0),
    };
    let schedule = Schedule {
        graphs: vec![root, p, q],
        dynamic: vec![
            sched::Dynamic {
                node: p1,
                region: Active,
                graph: GraphId(1),
            },
            sched::Dynamic {
                node: q1,
                region: Active,
                graph: GraphId(2),
            },
        ],
        far: None,
        precision: Precision::Full,
    };
    let run = replayed(&tb, &schedule);
    assert_eq!(run.compute.vals[x.0 as usize], 3);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 3));
}

/// A node that schedules itself with zero delay runs again in the same Active
/// pass (4.4.2.2) until it stops; a loop bounded at 2 leaves the rest to
/// further waves of the pass.
#[test]
fn a_loop_past_its_settle_bound_continues_in_waves() {
    let mut tb = Tb {
        counters: 1,
        ..Tb::default()
    };
    let a = tb.node(None);
    let [p0] = tb.process();
    tb.def(a, &[Act::Again(a, 0, 5)], Exit::End, &[]);
    tb.def(p0, &[Act::Sched(a, 0, Active, None)], Exit::End, &[]);
    let graph = Graph {
        cells: vec![cell(0, Active, Some(p0)), cell(0, Active, Some(a))],
        walks: vec![
            vec![
                Item::Run(CellId(0)),
                Item::Loop {
                    walk: WalkId(1),
                    settle: 2,
                },
            ],
            run(&[1]),
        ],
        states: vec![
            state(&[(0, D)], pass(Active, &[], 0, goto(1))),
            state(&[], Step::End(Next::Done)),
        ],
        start: goto(0),
    };
    let schedule = Schedule {
        graphs: vec![graph],
        ..Schedule::default()
    };
    let run = replayed(&tb, &schedule);
    assert_eq!(run.compute.counters, [5]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 0));
}

/// The schedule's runs are checked against the facts, as the reference's are:
/// `p1`'s store of x, once its facts no longer declare it, is a broken
/// contract.
#[test]
#[should_panic(expected = "reported an undeclared event")]
fn a_run_outside_its_facts_panics() {
    let (mut tb, schedule) = delay_and_wake(&[3, 4]);
    tb.design.nodes[1].may_events.clear();
    execute(&tb.design, &schedule, tb.script(), LIMITS);
}
