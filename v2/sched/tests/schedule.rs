// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Schedules explored from designs' facts, run and replayed through the
//! reference. Expected values come from the clause each test cites.

mod common;

use std::num::NonZeroU64;

use common::{Act, Tb, replayed};
use sched::{Cell, Graph, Next, Plan, Presence, Reached, Schedule, Settings, Step};
use sched_model::{Delay, EdgeSet, End, Error, EventId, Exit, NodeId, ProcessId, Region, Spawns};

const WIDE: Settings = Settings::new(2, 1 << 16);

fn explore(tb: &Tb, settings: &Settings) -> Schedule {
    tb.design.validate();
    Schedule::new(&tb.design, &Plan::new(&tb.design), settings)
}

/// Whether `next` tests a cell at run time.
fn tests(next: &Next) -> bool {
    count_tests(next) > 0
}

/// How many cell tests `next` holds.
fn count_tests(next: &Next) -> usize {
    match next {
        Next::If {
            then, otherwise, ..
        } => 1 + count_tests(then) + count_tests(otherwise),
        Next::Advance(a) => count_tests(&a.then),
        Next::Goto(_) | Next::Done => 0,
    }
}

/// How many cell tests the root graph holds, over its start and every state.
fn root_tests(schedule: &Schedule) -> usize {
    graph_tests(&schedule.graphs[0])
}

/// How many cell tests `graph` holds, over its start and every state.
fn graph_tests(graph: &Graph) -> usize {
    let steps = graph.states.iter().map(|state| match &state.step {
        Step::Pass(pass) => &pass.next,
        Step::End(next) => next,
    });
    count_tests(&graph.start) + steps.map(count_tests).sum::<usize>()
}

/// The graph of the timeline a forking schedule of `node` starts.
fn forked_graph(schedule: &Schedule, node: NodeId) -> &Graph {
    let d = schedule.dynamic.iter().find(|d| d.node == node);
    &schedule.graphs[d.expect("a forked timeline").graph.0 as usize]
}

/// `initial forever #5 clk = ~clk;`, `initial #32 $finish;` and
/// `initial forever @(posedge clk) $display("edge");`. 9.4.1: clk toggles
/// every 5 from 0, so 0→1, a posedge (Table 9-2), at 5, 15 and 25; 20.2:
/// `$finish` at 32. Every delay is constant, so the schedule is one timeline
/// whose edges test no cell: the only run-time test is whether the store
/// woke the waiter.
#[test]
fn constant_delays_are_static() {
    let mut tb = Tb::default();
    let clk = tb.event();
    let [c0, c1] = tb.process();
    tb.def(
        c0,
        &[Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        c1,
        &[Act::Toggle(clk), Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    let [f0, f1] = tb.process();
    tb.def(
        f0,
        &[Act::Sched(f1, 32, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(f1, &[Act::Finish], Exit::End, &[]);
    let [w0, w1] = tb.process();
    let k = tb.control(clk, EdgeSet::POS, w1);
    tb.def(w0, &[], Exit::Wait(k), &[]);
    tb.def(w1, &[Act::Log("edge")], Exit::Wait(k), &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert_eq!(run.compute.log, [("edge", 5), ("edge", 15), ("edge", 25)]);
    assert_eq!((run.result, run.time), (Ok(End::Finish), 32));

    assert_eq!(schedule.graphs.len(), 1);
    let graph = &schedule.graphs[0];
    assert!(!tests(&graph.start));
    for state in &graph.states {
        let next = match &state.step {
            Step::Pass(pass) => &pass.next,
            Step::End(next) => next,
        };
        assert!(!tests(next), "{state:?}");
    }
}

/// `initial begin x <= #(d) 1; x <= 2; end` with d = 0. 9.4.5: the first
/// update is scheduled into the NBA region of the slot d later, here the
/// current one (4.9.4), but from a timeline of its own, as d is not known
/// statically. 4.6 b: updates are performed in the order created, so 1 then
/// 2, across timelines.
#[test]
fn a_zero_dynamic_delay_shares_the_slot_in_creation_order() {
    let mut tb = Tb::default();
    let x = tb.event();
    let u1 = tb.node(None);
    let u2 = tb.node(None);
    tb.def(u1, &[Act::StoreArg(x)], Exit::End, &[]);
    tb.def(u2, &[Act::StoreArg(x)], Exit::End, &[]);
    let [p0] = tb.process();
    tb.def(
        p0,
        &[
            Act::Sched(u1, 0, Region::Nba, Some(1)),
            Act::Sched(u2, 0, Region::Nba, Some(2)),
        ],
        Exit::End,
        &[u1],
    );
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert_eq!(run.compute.vals[x.0 as usize], 2);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 0));
}

/// Chains of events of no process, `#2`, `#3`, `#5`, `#7` and `#11` apart,
/// each logging its period, and `initial #41 $finish;`, under a cap of 2: a
/// graph per timeline a schedule may start, each holding at most twice the
/// cap plus one state per kind (a pass of each of the 17 regions, and a
/// slot's end). 9.4.1 still fixes every time; chains due at one time run in
/// any order (4.7), and no chain is due at 41.
#[test]
fn the_cap_bounds_states_and_keeps_every_time() {
    let periods = [2, 3, 5, 7, 11];
    let labels = ["2", "3", "5", "7", "11"];
    let mut tb = Tb::default();
    for (&period, &label) in periods.iter().zip(&labels) {
        let tick = tb.node(None);
        tb.def(
            tick,
            &[
                Act::Log(label),
                Act::Sched(tick, period, Region::Active, None),
            ],
            Exit::End,
            &[],
        );
        let [p0] = tb.process();
        tb.def(
            p0,
            &[Act::Sched(tick, period, Region::Active, None)],
            Exit::End,
            &[],
        );
    }
    let [f0, f1] = tb.process();
    tb.def(
        f0,
        &[Act::Sched(f1, 41, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(f1, &[Act::Finish], Exit::End, &[]);
    let cap = 2;
    let schedule = explore(&tb, &Settings { cap, ..WIDE });
    assert!(schedule.graphs.len() <= 1 + schedule.dynamic.len());
    assert!(
        schedule
            .graphs
            .iter()
            .all(|g| g.states.len() <= 2 * cap + 18)
    );
    let run = replayed(&tb, &schedule);
    let mut log = run.compute.log.clone();
    log.sort_by_key(|&(label, t)| (t, label));
    let mut expected: Vec<(&str, u64)> = periods
        .iter()
        .zip(&labels)
        .flat_map(|(&p, &label)| {
            (1..)
                .map(move |k| (label, k * p))
                .take_while(|&(_, t)| t < 41)
        })
        .collect();
    expected.sort_by_key(|&(label, t)| (t, label));
    assert_eq!(log, expected);
    assert_eq!((run.result, run.time), (Ok(End::Finish), 41));
}

/// `initial forever #P $display("tick");` and `initial #(N) $finish;` under
/// a cap of 8, with a time unit of 1 or 1000 ticks (3.14.3: delays count the
/// global precision). Past the cap the watchdog runs in a timeline of its
/// own and the clock stays, whatever N, its divisibility by P, or the
/// precision, and the schedule grows with none of them. 9.4.1, 20.2: ticks
/// at every multiple of P below N, and the end at N (not a multiple of P, so
/// no tick shares its slot).
#[test]
fn a_far_delay_forks_alone_whatever_its_length_or_the_precision() {
    let design = |period: u64, n: u64, unit: u64| {
        let mut tb = Tb::default();
        let [c0, c1] = tb.process();
        tb.def(
            c0,
            &[Act::Sched(c1, period * unit, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        tb.def(
            c1,
            &[
                Act::Log("tick"),
                Act::Sched(c1, period * unit, Region::Active, None),
            ],
            Exit::Yield,
            &[],
        );
        let [f0, f1] = tb.process();
        tb.def(
            f0,
            &[Act::Sched(f1, n * unit, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        tb.def(f1, &[Act::Finish], Exit::End, &[]);
        (tb, f1)
    };
    let settings = Settings { cap: 8, ..WIDE };
    let size = |s: &Schedule| -> (usize, usize) {
        let states = s.graphs.iter().map(|g| g.states.len()).sum();
        let cells = s.graphs.iter().map(|g| g.cells.len()).sum();
        (states, cells)
    };
    let forked = |s: &Schedule| -> Vec<_> { s.dynamic.iter().map(|d| d.node).collect() };
    let (near, watchdog) = design(5, 1_002, 1);
    let schedule = explore(&near, &settings);
    assert_eq!(forked(&schedule), [watchdog]);
    for (n, unit) in [(100_002, 1), (1_002, 1_000)] {
        let other = explore(&design(5, n, unit).0, &settings);
        assert_eq!(size(&schedule), size(&other));
    }
    // gcd(10, 100003) = 1: the watchdog's length must not shorten the
    // clock's grain.
    let (coprime, watchdog) = design(10, 100_003, 1);
    assert_eq!(forked(&explore(&coprime, &settings)), [watchdog]);
    let run = replayed(&near, &schedule);
    let ticks: Vec<_> = (1..=200).map(|k| ("tick", 5 * k)).collect();
    assert_eq!(run.compute.log, ticks);
    assert_eq!((run.result, run.time), (Ok(End::Finish), 1_002));
}

/// At a fine precision: `always #1.667 clk = ~clk;` (1667 ticks),
/// `forever begin @(posedge clk); #1 d = ~d; end` (1000 ticks) and
/// `initial #1ms $finish;`, under a cap of 32. The watchdog alone keeps the
/// exploration over the cap: it forks, and the clock and the drive, whose
/// delays share no grain, stay exact: no graph merges.
#[test]
fn only_the_delays_the_cap_needs_fork() {
    let mut tb = Tb::default();
    let (clk, d) = (tb.event(), tb.event());
    let [c0, c1] = tb.process();
    tb.def(
        c0,
        &[Act::Sched(c1, 1667, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        c1,
        &[Act::Toggle(clk), Act::Sched(c1, 1667, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    let [p0, p1, p2] = tb.process();
    let on_clk = tb.control(clk, EdgeSet::POS, p1);
    tb.def(p0, &[], Exit::Wait(on_clk), &[]);
    tb.def(
        p1,
        &[Act::Sched(p2, 1000, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(p2, &[Act::Toggle(d)], Exit::Wait(on_clk), &[]);
    let [f0, f1] = tb.process();
    tb.def(
        f0,
        &[Act::Sched(f1, 1_000_000_000, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(f1, &[Act::Finish], Exit::End, &[]);
    let cap = 32;
    let schedule = explore(&tb, &Settings { cap, ..WIDE });
    let forked: Vec<_> = schedule.dynamic.iter().map(|d| d.node).collect();
    assert_eq!(forked, [f1]);
    assert!(schedule.graphs.iter().all(|g| g.states.len() < cap));
    assert_eq!(schedule.reached, Reached::default());
}

/// `initial #(d) $finish;` with d = 23 and `initial forever #5
/// $display("tick");`. 9.4.1: ticks at 5, 10, 15 and 20; 20.2: `$finish` at
/// 23 stops the clock running in the root timeline.
#[test]
fn a_dynamic_watchdog_stops_a_static_clock() {
    let mut tb = Tb::default();
    let [c0, c1] = tb.process();
    tb.def(
        c0,
        &[Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        c1,
        &[Act::Log("tick"), Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    let [f0, f1] = tb.process();
    tb.def(
        f0,
        &[Act::Sched(f1, 23, Region::Active, None)],
        Exit::Yield,
        &[f1],
    );
    tb.def(f1, &[Act::Finish], Exit::End, &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert_eq!(
        run.compute.log,
        [("tick", 5), ("tick", 10), ("tick", 15), ("tick", 20)]
    );
    assert_eq!((run.result, run.time), (Ok(End::Finish), 23));
}

/// `initial begin #5 $display("late"); end`, killed at 1 by another initial
/// procedure (9.7 `kill`), when its event is pending: it never resumes. 4.5: a
/// slot holding only the killed process's event is not entered, so simulation
/// ends at 1.
#[test]
fn a_killed_process_never_resumes() {
    let mut tb = Tb::default();
    let [t0, t1] = tb.process();
    tb.def(
        t0,
        &[Act::Sched(t1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(t1, &[Act::Log("late")], Exit::End, &[]);
    let [k0, k1] = tb.process();
    tb.def(
        k0,
        &[Act::Sched(k1, 1, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(k1, &[Act::Kill(ProcessId(0))], Exit::End, &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert!(run.compute.log.is_empty());
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 1));
}

/// `initial begin @(x) $display("x"); @(y) $display("y"); end`, with
/// `x <= #(d) 1` (d = 3) and `#10 y = 1` elsewhere. 9.4.2: the update at 3
/// wakes the process, in the update's timeline; it then waits on y, and the
/// store at 10, in the root timeline, wakes it again.
#[test]
fn a_process_woken_in_another_timeline_is_woken_again_here() {
    let mut tb = Tb::default();
    let (x, y) = (tb.event(), tb.event());
    let [w0, w1, w2] = tb.process();
    let on_x = tb.control(x, EdgeSet::ANY, w1);
    let on_y = tb.control(y, EdgeSet::ANY, w2);
    tb.def(w0, &[], Exit::Wait(on_x), &[]);
    tb.def(w1, &[Act::Log("x")], Exit::Wait(on_y), &[]);
    tb.def(w2, &[Act::Log("y")], Exit::End, &[]);
    let ux = tb.node(None);
    tb.def(ux, &[Act::StoreArg(x)], Exit::End, &[]);
    let [p0, p1] = tb.process();
    tb.def(
        p0,
        &[
            Act::Sched(ux, 3, Region::Nba, Some(1)),
            Act::Sched(p1, 10, Region::Active, None),
        ],
        Exit::Yield,
        &[ux],
    );
    tb.def(p1, &[Act::Store(y, 1)], Exit::End, &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert_eq!(run.compute.log, [("x", 3), ("y", 10)]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 10));
}

/// A Pre-Postponed event `a` writes x, which wakes p into Active, and
/// schedules `b` into Pre-Postponed with a delay the facts leave open, here
/// 0. 4.5: execute_region(Pre-Postponed) runs until the region is empty, so
/// `b` runs before the active region set resumes.
#[test]
fn pre_postponed_runs_to_empty_before_active_resumes() {
    let mut tb = Tb::default();
    let x = tb.event();
    let b = tb.node(None);
    tb.def(b, &[Act::Log("b")], Exit::End, &[]);
    let a = tb.node(None);
    tb.def(
        a,
        &[
            Act::Store(x, 1),
            Act::Sched(b, 0, Region::PrePostponed, None),
        ],
        Exit::End,
        &[b],
    );
    let [s0] = tb.process();
    tb.def(
        s0,
        &[Act::Sched(a, 0, Region::PrePostponed, None)],
        Exit::End,
        &[],
    );
    let [p0, p1] = tb.process();
    let on_x = tb.control(x, EdgeSet::ANY, p1);
    tb.def(p0, &[], Exit::Wait(on_x), &[]);
    tb.def(p1, &[Act::Log("p")], Exit::End, &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert_eq!(run.compute.labels(), ["b", "p"]);
}

/// `initial begin #2; forever @(e) e = ~e; end` (P),
/// `initial begin @(e); f = 1; end` (Q),
/// `initial #1 begin e = 1; if (c) f = 1; end` with c = 0 (S), and
/// `initial @(f) $display("f");` (R). P's loop holds e's kind vertex, so it
/// dominates Q though P does not run at 1. 9.4.2: at 1, S wakes Q, Q's store
/// wakes R, and R displays in the same slot.
#[test]
fn a_node_dominated_through_an_event_runs_after_its_waker() {
    let mut tb = Tb::default();
    let (e, f) = (tb.event(), tb.event());
    let [p0, pa, p1] = tb.process();
    let on_e = tb.control(e, EdgeSet::ANY, p1);
    tb.def(
        p0,
        &[Act::Sched(pa, 2, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(pa, &[], Exit::Wait(on_e), &[]);
    tb.def(p1, &[Act::Toggle(e)], Exit::Wait(on_e), &[]);
    let [q0, q1] = tb.process();
    let q_on_e = tb.control(e, EdgeSet::ANY, q1);
    tb.def(q0, &[], Exit::Wait(q_on_e), &[]);
    tb.def(q1, &[Act::Store(f, 1)], Exit::End, &[]);
    let [s0, s1] = tb.process();
    tb.def(
        s0,
        &[Act::Sched(s1, 1, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(s1, &[Act::Store(e, 1)], Exit::End, &[]);
    tb.design.nodes[s1.0 as usize]
        .may_events
        .push((f, EdgeSet::ALL));
    let [r0, r1] = tb.process();
    let on_f = tb.control(f, EdgeSet::ANY, r1);
    tb.def(r0, &[], Exit::Wait(on_f), &[]);
    tb.def(r1, &[Act::Log("f")], Exit::End, &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert_eq!(run.compute.log, [("f", 1)]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 2));
}

/// A process whose segment runs in the nonblocking assignment region, as
/// sched-model lets a continuation, schedules a store to e and waits on e.
/// 4.4.2.4: the region's events run before what they make pending in Active,
/// so the store finds the process waiting and resumes it (9.4.2).
#[test]
fn a_wait_made_from_the_log_is_woken_in_the_pass() {
    let mut tb = Tb::default();
    let e = tb.event();
    let u = tb.node(None);
    tb.def(u, &[Act::Store(e, 1)], Exit::End, &[]);
    let [p0, p1, p2] = tb.process();
    let on_e = tb.control(e, EdgeSet::ANY, p2);
    tb.def(
        p0,
        &[Act::Sched(p1, 0, Region::Nba, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        p1,
        &[Act::Sched(u, 0, Region::Active, None)],
        Exit::Wait(on_e),
        &[],
    );
    tb.def(p2, &[Act::Log("woken")], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert_eq!(run.compute.log, [("woken", 0)]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 0));
}

/// Two timelines in one nonblocking assignment pass. In the one a dynamic 0
/// starts, a segment of p schedules a store to f and waits on e; the root's
/// update, created later, writes e. 4.6 b: the updates run in creation order
/// across timelines, so p resumes in the root, where it waits on f, before
/// the store to f runs in the first: it wakes p (9.4.2), whose wait it did
/// not see made.
#[test]
fn a_wait_made_elsewhere_between_the_log_and_the_walk_is_woken() {
    let mut tb = Tb::default();
    let (e, f) = (tb.event(), tb.event());
    let u = tb.node(None);
    tb.def(u, &[Act::Store(e, 1)], Exit::End, &[]);
    let w = tb.node(None);
    tb.def(w, &[Act::Store(f, 1)], Exit::End, &[]);
    let into = |n, region| [Act::Sched(n, 0, region, None)];
    let [r0, r1] = tb.process();
    tb.def(r0, &into(r1, Region::Inactive), Exit::Yield, &[]);
    tb.def(r1, &into(u, Region::Nba), Exit::End, &[]);
    let [p0, p1, p2, p3, p4] = tb.process();
    let on_e = tb.control(e, EdgeSet::ANY, p3);
    let on_f = tb.control(f, EdgeSet::ANY, p4);
    tb.def(p0, &into(p1, Region::Active), Exit::Yield, &[p1]);
    tb.def(p1, &into(p2, Region::Nba), Exit::Yield, &[]);
    tb.def(p2, &into(w, Region::Active), Exit::Wait(on_e), &[]);
    tb.def(p3, &[], Exit::Wait(on_f), &[]);
    tb.def(p4, &[Act::Log("woken")], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert_eq!(run.compute.log, [("woken", 0)]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 0));
}

/// `initial begin if (c) #5; else if (d) @(a); else @(b or a); $display("w");
/// end` with c = d = 0, `initial begin if (c) x <= 1; #1 b = 1; #1 a = 1; end`
/// and `initial @(x) $display("x");`. 9.4.2.1: b's change resumes the process,
/// once, at 1. The update never runs, so x never changes. What a run may do
/// and does not is no claim.
#[test]
fn what_a_run_may_do_and_does_not_is_not_claimed() {
    let mut tb = Tb::default();
    let (a, b, x) = (tb.event(), tb.event(), tb.event());
    let u = tb.node(None);
    tb.def(u, &[Act::Store(x, 1)], Exit::End, &[]);
    let [p0, p1] = tb.process();
    let on_a = tb.control(a, EdgeSet::ANY, p1);
    let on_either = tb.control(b, EdgeSet::ANY, p1);
    tb.design.controls[on_either.0 as usize]
        .events
        .push((a, EdgeSet::ANY));
    tb.def(p0, &[], Exit::Wait(on_either), &[]);
    let five = Delay::Const(NonZeroU64::new(5).expect("positive"));
    let facts = &mut tb.design.nodes[p0.0 as usize];
    facts.may_wait.push(on_a);
    facts.may_schedule.push((p1, Region::Active, five));
    tb.def(p1, &[Act::Log("w")], Exit::End, &[]);
    let [q0, q1, q2] = tb.process();
    tb.def(
        q0,
        &[Act::Sched(q1, 1, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.design.nodes[q0.0 as usize]
        .may_schedule
        .push((u, Region::Nba, Delay::Zero));
    tb.def(
        q1,
        &[Act::Store(b, 1), Act::Sched(q2, 1, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(q2, &[Act::Store(a, 1)], Exit::End, &[]);
    let [r0, r1] = tb.process();
    let on_x = tb.control(x, EdgeSet::ANY, r1);
    tb.def(r0, &[], Exit::Wait(on_x), &[]);
    tb.def(r1, &[Act::Log("x")], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert_eq!(run.compute.log, [("w", 1)]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 2));
}

/// A segment of p in the nonblocking assignment region waits on e, before an
/// update there that writes e, which comes first in node order. 4.6 b: the
/// events run in creation order, so the update resumes p (9.4.2), which then
/// displays after a further `#1`.
#[test]
fn an_update_wakes_a_wait_made_before_it_in_the_log() {
    let mut tb = Tb::default();
    let e = tb.event();
    let u = tb.node(None);
    tb.def(u, &[Act::Store(e, 1)], Exit::End, &[]);
    let [p0, p1, p2, p3] = tb.process();
    let on_e = tb.control(e, EdgeSet::ANY, p2);
    let into = |n, delay, region| Act::Sched(n, delay, region, None);
    tb.def(
        p0,
        &[into(p1, 0, Region::Nba), into(u, 0, Region::Nba)],
        Exit::Yield,
        &[],
    );
    tb.def(p1, &[], Exit::Wait(on_e), &[]);
    tb.def(p2, &[into(p3, 1, Region::Active)], Exit::Yield, &[]);
    tb.def(p3, &[Act::Log("p")], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert_eq!(run.compute.log, [("p", 1)]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 1));
}

/// An event that toggles e and schedules itself again in its region, three
/// times in all, and `initial begin @(e); #1 $display("p"); end`. With a loop
/// that repeats once in a wave, the second toggle comes in a second wave,
/// after p waits, whichever runs first. 9.4.2, 9.4.1: p displays at 1.
#[test]
fn a_loop_wakes_in_a_later_wave_what_waits_after_it() {
    for loop_first in [false, true] {
        let mut tb = Tb::default();
        let e = tb.event();
        tb.counters = 1;
        let early = loop_first.then(|| (tb.node(None), tb.process::<1>()));
        let [p0, p1, p2] = tb.process();
        let (l, [s0]) = early.unwrap_or_else(|| (tb.node(None), tb.process::<1>()));
        let on_e = tb.control(e, EdgeSet::ANY, p1);
        tb.def(l, &[Act::Toggle(e), Act::Again(l, 0, 3)], Exit::End, &[]);
        tb.def(
            s0,
            &[Act::Sched(l, 0, Region::Active, None)],
            Exit::End,
            &[],
        );
        tb.def(p0, &[], Exit::Wait(on_e), &[]);
        tb.def(
            p1,
            &[Act::Sched(p2, 1, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        tb.def(p2, &[Act::Log("p")], Exit::End, &[]);
        let settings = Settings { settle: 1, ..WIDE };
        let run = replayed(&tb, &explore(&tb, &settings));
        assert_eq!(run.compute.log, [("p", 1)]);
        assert_eq!((run.result, run.time), (Ok(End::Quiescent), 1));
    }
}

/// p: `initial begin #0 : a0 $display("a0"); <a1 in the nonblocking assignment
/// region> $display("a1"); end`, as sched-model lets a continuation, and a
/// segment of q in that region that moves p back to a0. 4.6 b: the region's
/// events run in creation order, so q's runs first; p's own is then stale, and
/// p runs a0 again. In node order p's event runs first.
#[test]
fn an_instance_is_moved_from_the_log_before_its_own_event_there() {
    let mut tb = Tb::default();
    let [z, a0, a1] = tb.process();
    let p = tb.design.nodes[z.0 as usize].process.expect("a process");
    let into = |n, region| [Act::Sched(n, 0, region, None)];
    tb.def(z, &into(a0, Region::Inactive), Exit::Yield, &[]);
    tb.def(
        a0,
        &[Act::Log("a0"), Act::Sched(a1, 0, Region::Nba, None)],
        Exit::Yield,
        &[],
    );
    tb.def(a1, &[Act::Log("a1")], Exit::End, &[]);
    let [q0, q1] = tb.process();
    tb.def(q0, &into(q1, Region::Nba), Exit::Yield, &[]);
    tb.def(q1, &[Act::Move(p, a0)], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert_eq!(run.compute.labels(), ["a0", "a0", "a1"]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 0));
}

/// `always a = ~a;`: a process that continues with zero delay in its own
/// region never lets the slot end (4.5), so it reaches the slot limit.
#[test]
fn a_zero_delay_loop_reaches_the_slot_limit() {
    let mut tb = Tb::default();
    let a = tb.event();
    let [p0] = tb.process();
    tb.def(
        p0,
        &[Act::Toggle(a), Act::Sched(p0, 0, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert_eq!((run.result, run.time), (Err(Error::SlotLimit), 0));
}

/// A segment whose only way out is `$finish` (20.2).
#[test]
fn a_segment_that_can_only_finish() {
    let mut tb = Tb::default();
    let [p0] = tb.process();
    tb.def(p0, &[Act::Finish], Exit::Yield, &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert_eq!((run.result, run.time), (Ok(End::Finish), 0));
}

/// A Postponed or Pre-Observed event that writes x, which a process waits
/// on. 4.4.2.9, 4.4.3.5: a write there is an error. Compute reports a write
/// only if it changes the value, so one that does not is not seen, and wakes
/// nothing. Pre-Observed runs promoted into the Active region, and is still
/// Pre-Observed code.
#[test]
fn a_write_in_a_read_only_region_is_an_error_if_reported() {
    for region in [Region::Postponed, Region::PreObserved] {
        for (v, expected) in [
            (1, Err(Error::IllegalWrite(region, EventId(0)))),
            (0, Ok(End::Quiescent)),
        ] {
            let mut tb = Tb::default();
            let x = tb.event();
            let n = tb.node(None);
            tb.def(n, &[Act::Store(x, v)], Exit::End, &[]);
            let [p0] = tb.process();
            tb.def(p0, &[Act::Sched(n, 0, region, None)], Exit::End, &[]);
            let [w0, w1] = tb.process();
            let on_x = tb.control(x, EdgeSet::ANY, w1);
            tb.def(w0, &[], Exit::Wait(on_x), &[]);
            tb.def(w1, &[Act::Log("woken")], Exit::End, &[]);
            let schedule = explore(&tb, &WIDE);
            let run = replayed(&tb, &schedule);
            assert!(run.compute.log.is_empty());
            assert_eq!((run.result, run.time), (expected, 0));
        }
    }
}

/// 4.4.3.1: Preponed code may not write, nor schedule into another region of
/// its slot; a later slot is not the current one. The Preponed node runs at
/// 1, scheduled from 0.
#[test]
fn preponed_may_not_write_and_schedules_only_later() {
    let x = EventId(0);
    let cases = [
        (
            Act::Store(x, 1),
            Err(Error::IllegalWrite(Region::Preponed, x)),
            1,
            &[][..],
        ),
        (
            Act::Sched(sched_model::NodeId(0), 0, Region::Active, None),
            Err(Error::IllegalSchedule(
                Region::Preponed,
                sched_model::NodeId(0),
                Region::Active,
            )),
            1,
            &[][..],
        ),
        (
            Act::Sched(sched_model::NodeId(0), 1, Region::Active, None),
            Ok(End::Quiescent),
            2,
            &[("late", 2)][..],
        ),
    ];
    for (act, expected, time, log) in cases {
        let mut tb = Tb::default();
        let late = tb.node(None);
        tb.def(late, &[Act::Log("late")], Exit::End, &[]);
        assert_eq!(tb.event(), x);
        let pre = tb.node(None);
        tb.def(pre, &[act], Exit::End, &[]);
        let [p0] = tb.process();
        tb.def(
            p0,
            &[Act::Sched(pre, 1, Region::Preponed, None)],
            Exit::End,
            &[],
        );
        let run = replayed(&tb, &explore(&tb, &WIDE));
        assert_eq!((run.result, run.time), (expected, time));
        assert_eq!(run.compute.log, log);
    }
}

/// A continuation with a constant and a dynamic site, as `if (c) #1; else
/// #(d);` declares. A dynamic 1 is a delay the constant site admits, so it
/// stays in the timeline; a dynamic 3 is none, so it starts a timeline. Either
/// way 9.4.1: `b` runs that long after 0. The cell the constant site fills
/// may hold nothing, so it is no `Definite` claim.
#[test]
fn a_continuation_with_a_constant_and_a_dynamic_site() {
    for delay in [1, 3] {
        let mut tb = Tb::default();
        let [a, b] = tb.process();
        tb.def(
            a,
            &[Act::Sched(b, delay, Region::Active, None)],
            Exit::Yield,
            &[b],
        );
        let one = Delay::Const(NonZeroU64::new(1).expect("positive"));
        tb.design.nodes[a.0 as usize]
            .may_schedule
            .push((b, Region::Active, one));
        tb.def(b, &[Act::Log("b")], Exit::End, &[]);
        let run = replayed(&tb, &explore(&tb, &WIDE));
        assert_eq!(run.compute.log, [("b", delay)]);
        assert_eq!((run.result, run.time), (Ok(End::Quiescent), delay));
    }
}

/// 9.2.3: each final procedure runs once after the last slot, in an order the
/// LRM leaves open; the reference follows the schedule's.
#[test]
fn final_procedures_run_once_each() {
    let mut tb = Tb::default();
    let [p0] = tb.process();
    tb.def(p0, &[], Exit::End, &[]);
    let finals = [tb.node(None), tb.node(None)];
    tb.def(finals[0], &[Act::Log("f0")], Exit::End, &[]);
    tb.def(finals[1], &[Act::Log("f1")], Exit::End, &[]);
    tb.design.finals.extend(finals);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    let mut labels = run.compute.labels();
    labels.sort_unstable();
    assert_eq!(labels, ["f0", "f1"]);
}

/// 20.2: `$finish` ends simulation where it runs. A run that started its
/// continuation in a new timeline at 0 (a dynamic 0 no fixed site admits),
/// scheduled it again (`#0`), then called `$finish`, ends at 0; neither
/// continuation runs.
#[test]
fn a_finish_after_forking_the_continuation_ends_the_run() {
    let mut tb = Tb::default();
    let [a, b] = tb.process();
    let acts = [
        Act::Sched(b, 0, Region::Active, None),
        Act::Sched(b, 0, Region::Inactive, None),
        Act::Finish,
    ];
    tb.def(a, &acts, Exit::Yield, &[b]);
    tb.design.nodes[a.0 as usize].may_schedule[1].2 = Delay::Zero;
    tb.def(b, &[Act::Log("b")], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert!(run.compute.log.is_empty());
    assert_eq!((run.result, run.time), (Ok(End::Finish), 0));
}

/// A clock `forever #5 clk = ~clk;` started by
/// `initial fork <clock> join_none`, `initial #32 $finish;` and a waiter on
/// its posedge. 9.3.2: the forked process starts at 0, when its parent ends;
/// 9.4.1 and Table 9-2: posedges at 5, 15 and 25. The spawn is a source. A
/// fork every run reaches starts the clock for sure, so no slot tests it;
/// one under `if (en)` may not (with en = 0, no clock runs), and the one test
/// of whether its first event is pending fixes where it is.
#[test]
fn a_forked_clock_is_static_once_known() {
    let edges = [("edge", 5), ("edge", 15), ("edge", 25)];
    for (count, en, tests) in [
        (Spawns::Always, true, 0),
        (Spawns::Once, true, 1),
        (Spawns::Once, false, 1),
    ] {
        let mut tb = Tb::default();
        let clk = tb.event();
        let [c0, c1] = tb.template();
        tb.def(
            c0,
            &[Act::Sched(c1, 5, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        tb.def(
            c1,
            &[Act::Toggle(clk), Act::Sched(c1, 5, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        let [i0] = tb.process();
        tb.def(i0, &[Act::Spawn(c0)], Exit::End, &[]);
        tb.design.nodes[i0.0 as usize].may_spawn[0].1 = count;
        if !en {
            tb.bodies[i0.0 as usize].0.clear();
        }
        let [f0, f1] = tb.process();
        tb.def(
            f0,
            &[Act::Sched(f1, 32, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        tb.def(f1, &[Act::Finish], Exit::End, &[]);
        let [w0, w1] = tb.process();
        let k = tb.control(clk, EdgeSet::POS, w1);
        tb.def(w0, &[], Exit::Wait(k), &[]);
        tb.def(w1, &[Act::Log("edge")], Exit::Wait(k), &[]);
        let schedule = explore(&tb, &WIDE);
        let run = replayed(&tb, &schedule);
        let expected = if en { &edges[..] } else { &[] };
        assert_eq!(run.compute.log, expected, "{count:?}, en = {en}");
        assert_eq!((run.result, run.time), (Ok(End::Finish), 32));
        assert_eq!(schedule.graphs.len(), 1);
        assert_eq!(root_tests(&schedule), tests, "{count:?}");
    }
}

/// The clock under `if (en) fork ... join_none` beside
/// `initial forever #5 $display("tick");`: every slot the forked clock's
/// event may be in already holds the other's, which selects the time without
/// a test. 9.4.1: both run at 5 and 10, in an order 4.7 leaves open;
/// `$finish` at 12. The forked clock is still tested once.
#[test]
fn a_forked_clock_beside_a_sure_one_is_tested_once() {
    let mut tb = Tb::default();
    let [c0, c1] = tb.template();
    tb.def(
        c0,
        &[Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        c1,
        &[Act::Log("forked"), Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    let [i0] = tb.process();
    tb.def(i0, &[Act::Spawn(c0)], Exit::End, &[]);
    tb.design.nodes[i0.0 as usize].may_spawn[0].1 = Spawns::Once;
    let [t0, t1] = tb.process();
    tb.def(
        t0,
        &[Act::Sched(t1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        t1,
        &[Act::Log("tick"), Act::Sched(t1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    let [f0, f1] = tb.process();
    tb.def(
        f0,
        &[Act::Sched(f1, 12, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(f1, &[Act::Finish], Exit::End, &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    let mut log = run.compute.log.clone();
    log.sort_unstable();
    assert_eq!(
        log,
        [("forked", 5), ("forked", 10), ("tick", 5), ("tick", 10)]
    );
    assert_eq!((run.result, run.time), (Ok(End::Finish), 12));
    assert_eq!(root_tests(&schedule), 1);
}

/// `initial #(1) $display("tick");` as a template that two initial blocks
/// each fork once, besides its own initial instance: at most three
/// instances, one per source. 9.3.2: the forked ones start at 0; each
/// displays at 1.
#[test]
fn instances_from_several_sources_of_one_template_each_run() {
    let mut tb = Tb::default();
    let [t0, t1] = tb.process();
    tb.def(
        t0,
        &[Act::Sched(t1, 1, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(t1, &[Act::Log("tick")], Exit::End, &[]);
    for _ in 0..2 {
        let [i0] = tb.process();
        tb.def(i0, &[Act::Spawn(t0)], Exit::End, &[]);
    }
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert_eq!(run.compute.log, [("tick", 1); 3]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 1));
}

/// Spawns no source bounds (9.3.2: each starts its process in the same slot),
/// before `$finish` at 37: `always begin fork #15 $display; join_none #10;
/// end`, whose processes overlap (displays at 15, 25 and 35); a body that forks one
/// displaying process twice (two at 0); and a forked process that displays,
/// then forks itself again after `#5` (at 0, 5, ..., 35).
#[test]
fn unbounded_spawns_start_an_instance_each() {
    let looped = |tb: &mut Tb| {
        let [s0, s1] = tb.template();
        tb.def(
            s0,
            &[Act::Sched(s1, 15, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        tb.def(s1, &[Act::Log("spawned")], Exit::End, &[]);
        let [l0] = tb.process();
        tb.def(
            l0,
            &[Act::Spawn(s0), Act::Sched(l0, 10, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        vec![15, 25, 35]
    };
    let twice = |tb: &mut Tb| {
        let [s0] = tb.template();
        tb.def(s0, &[Act::Log("spawned")], Exit::End, &[]);
        let [i0] = tb.process();
        tb.def(i0, &[Act::Spawn(s0), Act::Spawn(s0)], Exit::End, &[]);
        vec![0, 0]
    };
    let recursive = |tb: &mut Tb| {
        let [s0, s1] = tb.template();
        tb.def(
            s0,
            &[Act::Log("spawned"), Act::Sched(s1, 5, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        tb.def(s1, &[Act::Spawn(s0)], Exit::End, &[]);
        let [i0] = tb.process();
        tb.def(i0, &[Act::Spawn(s0)], Exit::End, &[]);
        vec![0, 5, 10, 15, 20, 25, 30, 35]
    };
    let cases: [fn(&mut Tb) -> Vec<u64>; 3] = [looped, twice, recursive];
    for case in cases {
        let mut tb = Tb::default();
        let times = case(&mut tb);
        let [f0, f1] = tb.process();
        tb.def(
            f0,
            &[Act::Sched(f1, 37, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        tb.def(f1, &[Act::Finish], Exit::End, &[]);
        let run = replayed(&tb, &explore(&tb, &WIDE));
        let expected: Vec<_> = times.into_iter().map(|t| ("spawned", t)).collect();
        assert_eq!(run.compute.log, expected);
    }
}

/// `initial begin #(d) fork begin begin : b @(x); end $display("after"); #5
/// $display("later"); end join_none end`, with d = 3 not known statically, and
/// `initial #10 disable <b>;`. 9.3.2: the fork starts the process at 3, in
/// the delay's timeline, where it waits on x, never written; 9.6.2:
/// disabling the block at 10 continues the process after it, in the root
/// timeline, which holds its `#5` too.
#[test]
fn an_instance_born_in_another_timeline_is_moved_here() {
    let mut tb = Tb::default();
    let x = tb.event();
    let [b0, b1, b2] = tb.template();
    let on_x = tb.control(x, EdgeSet::ANY, b1);
    tb.def(b0, &[], Exit::Wait(on_x), &[]);
    tb.def(
        b1,
        &[Act::Log("after"), Act::Sched(b2, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(b2, &[Act::Log("later")], Exit::End, &[]);
    let [q0, q1] = tb.process();
    tb.def(
        q0,
        &[Act::Sched(q1, 3, Region::Active, None)],
        Exit::Yield,
        &[q1],
    );
    tb.def(q1, &[Act::Spawn(b0)], Exit::End, &[]);
    let [r0, r1] = tb.process();
    tb.def(
        r0,
        &[Act::Sched(r1, 10, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    let p = tb.design.nodes[b0.0 as usize].process.expect("a template");
    tb.def(r1, &[Act::MoveSpawned(p, b1)], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert_eq!(run.compute.log, [("after", 10), ("later", 15)]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 15));
}

/// `initial begin #(d); fork forever #5 $display("tick"); join_none end`,
/// with d = 3 not known statically, and `initial #20 $finish;`. 9.3.2: the
/// clock starts at 3, in the delay's timeline; 9.4.1: it displays at 8, 13
/// and 18. Its birth there is sure and nothing elsewhere may start it again,
/// so its timeline tests no cell.
#[test]
fn a_clock_forked_after_a_dynamic_delay_is_static_in_its_timeline() {
    let mut tb = Tb::default();
    let [c0, c1] = tb.template();
    tb.def(
        c0,
        &[Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        c1,
        &[Act::Log("tick"), Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    let [q0, q1] = tb.process();
    tb.def(
        q0,
        &[Act::Sched(q1, 3, Region::Active, None)],
        Exit::Yield,
        &[q1],
    );
    tb.def(q1, &[Act::Spawn(c0)], Exit::End, &[]);
    let [f0, f1] = tb.process();
    tb.def(
        f0,
        &[Act::Sched(f1, 20, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(f1, &[Act::Finish], Exit::End, &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert_eq!(run.compute.log, [("tick", 8), ("tick", 13), ("tick", 18)]);
    assert_eq!((run.result, run.time), (Ok(End::Finish), 20));
    assert_eq!(graph_tests(forked_graph(&schedule, q1)), 0);
}

/// Two initial blocks each `fork begin #(d); forever begin $display("tick");
/// #5; end end join_none`, with d = 3 not known statically, and
/// `initial #15 $finish;`.
/// 9.3.2 and 9.4.1: each process starts at 0 and displays at 3, 8 and 13, in
/// the timeline its delay starts. The two timelines share one graph, which
/// holds the one process that forked it, so it tests no cell.
#[test]
fn a_timeline_holds_the_instance_that_forked_it() {
    let mut tb = Tb::default();
    let [c0, c1] = tb.template();
    tb.def(
        c0,
        &[Act::Sched(c1, 3, Region::Active, None)],
        Exit::Yield,
        &[c1],
    );
    tb.def(
        c1,
        &[Act::Log("tick"), Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    for _ in 0..2 {
        let [i0] = tb.process();
        tb.def(i0, &[Act::Spawn(c0)], Exit::End, &[]);
    }
    let [f0, f1] = tb.process();
    tb.def(
        f0,
        &[Act::Sched(f1, 15, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(f1, &[Act::Finish], Exit::End, &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    let mut log = run.compute.log.clone();
    log.sort_unstable();
    let ticks = [3, 3, 8, 8, 13, 13].map(|t| ("tick", t));
    assert_eq!(log, ticks);
    assert_eq!((run.result, run.time), (Ok(End::Finish), 15));
    assert_eq!(graph_tests(forked_graph(&schedule, c1)), 0);
}

/// A program block's `initial begin @(e); $display("p"); @(f); end` (the
/// reactive region), and a module's `initial begin #1 e = 0; <forks of the
/// program's body after @(e)> end` and `initial #5 e = ~e;`; f is never
/// written. 9.4.2: writing e's own value at 1 is no event, so the process
/// still waits on e when the forks display at 1; the toggle at 5 resumes it.
/// Its resume cell, which it may hold at 1, also holds the forks' events: two
/// forks (a spawned class) or one (a source), and a test of the cell says
/// nothing of where the process is.
#[test]
fn a_cell_shared_with_others_refines_no_instance() {
    for forks in [2, 1] {
        let mut tb = Tb::default();
        let (e, f) = (tb.event(), tb.event());
        let [p0, p1, p2] = tb.process();
        let p = tb.design.nodes[p0.0 as usize].process.expect("a process");
        tb.design.process_regions[p.0 as usize] = Region::Reactive;
        let on_e = tb.control(e, EdgeSet::ANY, p1);
        let on_f = tb.control(f, EdgeSet::ANY, p2);
        tb.def(p0, &[], Exit::Wait(on_e), &[]);
        tb.def(p1, &[Act::Log("p")], Exit::Wait(on_f), &[]);
        tb.def(p2, &[], Exit::End, &[]);
        let [i0, i1] = tb.process();
        tb.def(
            i0,
            &[Act::Sched(i1, 1, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        let mut acts = vec![Act::Spawn(p1); forks];
        acts.push(Act::Store(e, 0));
        tb.def(i1, &acts, Exit::End, &[]);
        let [t0, t1] = tb.process();
        tb.def(
            t0,
            &[Act::Sched(t1, 5, Region::Active, None)],
            Exit::Yield,
            &[],
        );
        tb.def(t1, &[Act::Toggle(e)], Exit::End, &[]);
        let run = replayed(&tb, &explore(&tb, &WIDE));
        let mut expected = vec![("p", 1); forks];
        expected.push(("p", 5));
        assert_eq!(run.compute.log, expected, "{forks} forks");
        assert_eq!((run.result, run.time), (Ok(End::Quiescent), 5));
    }
}

/// `l` waits on x, then forks `#15 $display("spawned")`, then waits on y;
/// neither is written. Another process moves `l` back to its fork at 10, 20
/// and 30 (sched-model's move: the continuation 9.6.2's `disable` of a
/// block around the wait gives), so each forks again while the last is
/// alive: displays at 25 and 35 before `$finish` at 37.
#[test]
fn a_fork_a_move_reaches_again_starts_overlapping_instances() {
    let mut tb = Tb::default();
    let (x, y) = (tb.event(), tb.event());
    let [c0, c1] = tb.template();
    tb.def(
        c0,
        &[Act::Sched(c1, 15, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(c1, &[Act::Log("spawned")], Exit::End, &[]);
    let [l0, l1, l2] = tb.process();
    let l = tb.design.nodes[l0.0 as usize].process.expect("a process");
    let on_x = tb.control(x, EdgeSet::ANY, l1);
    let on_y = tb.control(y, EdgeSet::ANY, l2);
    tb.def(l0, &[], Exit::Wait(on_x), &[]);
    tb.def(l1, &[Act::Spawn(c0)], Exit::Wait(on_y), &[]);
    tb.def(l2, &[], Exit::End, &[]);
    let [r0, r1] = tb.process();
    tb.def(
        r0,
        &[Act::Sched(r1, 10, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        r1,
        &[Act::Move(l, l1), Act::Sched(r1, 10, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    let [f0, f1] = tb.process();
    tb.def(
        f0,
        &[Act::Sched(f1, 37, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(f1, &[Act::Finish], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert_eq!(run.compute.log, [("spawned", 25), ("spawned", 35)]);
    assert_eq!((run.result, run.time), (Ok(End::Finish), 37));
}

/// `initial begin @(e); fork $display("c"); join_none end`, with the forked
/// process in a program block (the reactive region), and
/// `initial #1 e = 0;`. 9.4.2: writing e's own value is no event, so the
/// process never resumes and never forks: nothing displays. Its fork is in
/// every run of its segment, but whether that segment runs at 1 depends on
/// a value, so the forked process's cell is no `Definite` claim.
#[test]
fn a_fork_whose_run_may_not_happen_starts_nothing_for_sure() {
    let mut tb = Tb::default();
    let e = tb.event();
    let [c0] = tb.template();
    let c = tb.design.nodes[c0.0 as usize].process.expect("a template");
    tb.design.process_regions[c.0 as usize] = Region::Reactive;
    tb.def(c0, &[Act::Log("c")], Exit::End, &[]);
    let [w0, w1] = tb.process();
    let on_e = tb.control(e, EdgeSet::ANY, w1);
    tb.def(w0, &[], Exit::Wait(on_e), &[]);
    tb.def(w1, &[Act::Spawn(c0)], Exit::End, &[]);
    let [i0, i1] = tb.process();
    tb.def(
        i0,
        &[Act::Sched(i1, 1, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(i1, &[Act::Store(e, 0)], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert!(run.compute.log.is_empty());
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 1));
}

/// A process whose continuation at 2 is in the nonblocking assignment region
/// (created at 1) and forks a displaying process into the reactive region,
/// and an update into the same region at 2 (created at 0) that kills it, as
/// sched-model lets a node of no process. 4.6 b: the log runs in creation
/// order, so the update kills the process first (9.7: a killed process's
/// pending event never runs) and nothing displays. The fork's run comes
/// first in node order, so a run from the log is never sure.
#[test]
fn a_run_from_the_log_is_never_sure() {
    let mut tb = Tb::default();
    let [c0] = tb.template();
    let c = tb.design.nodes[c0.0 as usize].process.expect("a template");
    tb.design.process_regions[c.0 as usize] = Region::Reactive;
    tb.def(c0, &[Act::Log("c")], Exit::End, &[]);
    let [p0, p1, p2] = tb.process();
    let p = tb.design.nodes[p0.0 as usize].process.expect("a process");
    tb.def(
        p0,
        &[Act::Sched(p1, 1, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        p1,
        &[Act::Sched(p2, 1, Region::Nba, None)],
        Exit::Yield,
        &[],
    );
    tb.def(p2, &[Act::Spawn(c0)], Exit::End, &[]);
    let update = tb.node(None);
    tb.def(update, &[Act::Kill(p)], Exit::End, &[]);
    let [q0] = tb.process();
    tb.def(
        q0,
        &[Act::Sched(update, 2, Region::Nba, Some(0))],
        Exit::End,
        &[],
    );
    assert!(p2.0 < update.0, "the fork's run comes first in node order");
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert!(run.compute.log.is_empty());
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 2));
}

/// A program block's `initial begin #1 fork forever #5 $display("tick");
/// join_none end` (the reactive region), a module's
/// `initial begin #(d) kill <it>; end` with d = 1 not known statically, and
/// `initial #20 $finish;`. 4.5: at 1 the active region, where the kill runs
/// in the delay's timeline, comes before the reactive one, so the process
/// is killed before it forks (9.7) and nothing displays. A fork another
/// timeline may stop first is not sure.
#[test]
fn a_fork_another_timeline_may_stop_is_not_sure() {
    let mut tb = Tb::default();
    let [c0, c1] = tb.template();
    tb.def(
        c0,
        &[Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        c1,
        &[Act::Log("tick"), Act::Sched(c1, 5, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    let [q0, q1] = tb.process();
    let q = tb.design.nodes[q0.0 as usize].process.expect("a process");
    tb.design.process_regions[q.0 as usize] = Region::Reactive;
    tb.def(
        q0,
        &[Act::Sched(q1, 1, Region::Reactive, None)],
        Exit::Yield,
        &[],
    );
    tb.def(q1, &[Act::Spawn(c0)], Exit::End, &[]);
    let [r0, r1] = tb.process();
    tb.def(
        r0,
        &[Act::Sched(r1, 1, Region::Active, None)],
        Exit::Yield,
        &[r1],
    );
    tb.def(r1, &[Act::Kill(q)], Exit::End, &[]);
    let [f0, f1] = tb.process();
    tb.def(
        f0,
        &[Act::Sched(f1, 20, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(f1, &[Act::Finish], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert!(run.compute.log.is_empty());
    assert_eq!((run.result, run.time), (Ok(End::Finish), 20));
}

/// Two initial blocks fork `begin #1; disable <the last forked>; fork
/// $display("c"); join_none end`, one of them after a `#0` (the inactive
/// region), with the inner fork in a program block (the reactive region).
/// Both forked processes are pending at 1 in one cell, sure, the one forked
/// last created its event last. 4.7 leaves their order open: if the one
/// forked first runs first it ends the other, which never forks, and one
/// displays; otherwise the last forked ends nothing, and both display.
/// Either way one of them runs and forks, so the display's cell is claimed
/// `Definite`, whichever the explorer took to run first.
#[test]
fn instances_of_one_cell_that_stop_each_other_fork_soundly() {
    let mut tb = Tb::default();
    let [c0] = tb.template();
    let c = tb.design.nodes[c0.0 as usize].process.expect("a template");
    tb.design.process_regions[c.0 as usize] = Region::Reactive;
    tb.def(c0, &[Act::Log("c")], Exit::End, &[]);
    let [t0, t1] = tb.template();
    let t = tb.design.nodes[t0.0 as usize].process.expect("a template");
    tb.def(
        t0,
        &[Act::Sched(t1, 1, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(t1, &[Act::KillSpawned(t), Act::Spawn(c0)], Exit::End, &[]);
    let [a0, a1] = tb.process();
    tb.def(
        a0,
        &[Act::Sched(a1, 0, Region::Inactive, None)],
        Exit::Yield,
        &[],
    );
    tb.def(a1, &[Act::Spawn(t0)], Exit::End, &[]);
    let [b0] = tb.process();
    tb.def(b0, &[Act::Spawn(t0)], Exit::End, &[]);
    let schedule = explore(&tb, &WIDE);
    let graph = &schedule.graphs[0];
    let display = Cell {
        delta: 0,
        region: Region::Reactive,
        node: Some(c0),
    };
    let claimed = graph
        .states
        .iter()
        .flat_map(|s| &s.claims)
        .any(|&(cell, p)| graph.cells[cell.0 as usize] == display && p == Presence::Definite);
    assert!(claimed, "the display's cell is claimed Definite");
    let run = replayed(&tb, &schedule);
    let displays = run.compute.log.len();
    assert!(matches!(displays, 1 | 2), "{:?}", run.compute.log);
    assert!(run.compute.log.iter().all(|&entry| entry == ("c", 1)));
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 1));
}

/// `initial begin : p #1 fork #5 $display("c"); join_none end`,
/// `always @(ack) begin disable p; req = ack; end`, `always @(req) ack = req;`
/// and `initial #1 req = 1;`. 4.7 leaves open whether p forks before the
/// handshake's second half ends it (9.6.2): "c" displays at 6, or not at all.
/// The handshake is a loop, which may go round before p runs, so the fork is
/// not sure.
#[test]
fn a_fork_after_a_loop_that_stops_the_forker_is_not_sure() {
    for settle in [1, 2, 3] {
        let mut tb = Tb::default();
        let (req, ack) = (tb.event(), tb.event());
        let [c0, c1] = tb.template();
        let [p0, p1] = tb.process();
        let [y0, y1] = tb.process();
        let [x0, x1] = tb.process();
        let [k0, k1] = tb.process();
        let p = tb.design.nodes[p0.0 as usize].process.expect("a process");
        let on_req = tb.control(req, EdgeSet::ANY, x1);
        let on_ack = tb.control(ack, EdgeSet::ANY, y1);
        let after = |n, delay| [Act::Sched(n, delay, Region::Active, None)];
        tb.def(x0, &[], Exit::Wait(on_req), &[]);
        tb.def(x1, &[Act::Store(ack, 1)], Exit::Wait(on_req), &[]);
        tb.def(y0, &[], Exit::Wait(on_ack), &[]);
        tb.def(
            y1,
            &[Act::Kill(p), Act::Store(req, 1)],
            Exit::Wait(on_ack),
            &[],
        );
        tb.def(k0, &after(k1, 1), Exit::Yield, &[]);
        tb.def(k1, &[Act::Store(req, 1)], Exit::End, &[]);
        tb.def(p0, &after(p1, 1), Exit::Yield, &[]);
        tb.def(p1, &[Act::Spawn(c0)], Exit::End, &[]);
        tb.def(c0, &after(c1, 5), Exit::Yield, &[]);
        tb.def(c1, &[Act::Log("c")], Exit::End, &[]);
        let run = replayed(&tb, &explore(&tb, &Settings { settle, ..WIDE }));
        match run.compute.log[..] {
            [] => assert_eq!(run.time, 1),
            [c] => assert_eq!((c, run.time), (("c", 6), 6)),
            _ => panic!("{:?}", run.compute.log),
        }
        assert_eq!(run.result, Ok(End::Quiescent));
    }
}

/// `initial #1 repeat (2) fork begin e = ~e; @(e) disable y; end join_none`
/// and `initial begin : y #1 fork #5 $display("c"); join_none end`. 9.4.2: the
/// second forked process's write resumes the first, which disables y (9.6.2).
/// 4.7 leaves open whether y forks before: "c" displays at 6, or not at all.
/// The two run from one cell, so the fork is not sure, whether the three
/// segments are apart or, through writes in branches not taken, one loop.
#[test]
fn a_fork_beside_instances_that_wake_each_other_is_not_sure() {
    for (forked_first, looped) in [(false, false), (true, false), (false, true), (true, true)] {
        let mut tb = Tb::default();
        let (e, f, g) = (tb.event(), tb.event(), tb.event());
        let ([t0, t1], [y0, y1]) = if forked_first {
            let t = tb.template();
            (t, tb.process())
        } else {
            let y = tb.process();
            (tb.template(), y)
        };
        let [i0, i1] = tb.process();
        let [c0, c1] = tb.template();
        let y = tb.design.nodes[y0.0 as usize].process.expect("a process");
        let on_e = tb.control(e, EdgeSet::ANY, t1);
        let after = |n, delay| [Act::Sched(n, delay, Region::Active, None)];
        tb.def(t0, &[Act::Toggle(e)], Exit::Wait(on_e), &[]);
        tb.def(t1, &[Act::Kill(y)], Exit::End, &[]);
        tb.def(y0, &after(y1, 1), Exit::Yield, &[]);
        tb.def(y1, &[Act::Spawn(c0)], Exit::End, &[]);
        tb.def(c0, &after(c1, 5), Exit::Yield, &[]);
        tb.def(c1, &[Act::Log("c")], Exit::End, &[]);
        tb.def(i0, &after(i1, 1), Exit::Yield, &[]);
        tb.def(i1, &[Act::Spawn(t0), Act::Spawn(t0)], Exit::End, &[]);
        if looped {
            tb.control(f, EdgeSet::ANY, y1);
            tb.control(g, EdgeSet::ANY, t0);
            let nodes = &mut tb.design.nodes;
            nodes[t1.0 as usize].may_events.push((f, EdgeSet::ANY));
            nodes[y1.0 as usize].may_events.push((g, EdgeSet::ANY));
        }
        let run = replayed(&tb, &explore(&tb, &WIDE));
        match run.compute.log[..] {
            [] => assert_eq!(run.time, 1),
            [c] => assert_eq!((c, run.time), (("c", 6), 6)),
            _ => panic!("{:?}", run.compute.log),
        }
        assert_eq!(run.result, Ok(End::Quiescent));
    }
}

/// Three events in the nonblocking assignment region: a segment of b that
/// waits on e, an update that writes e, and a segment of y that continues in
/// Active, where y forks a displaying process into the reactive region.
/// b, once resumed, kills y. 4.6 b: the log runs in creation order, so the
/// update finds b waiting. If b resumes before y continues, y is killed and
/// nothing displays (4.7 leaves it open; b's declared write of f, on which a
/// control resumes y, puts b first here). The update comes first in node order, so
/// that y may not fork shows only in another order of the log.
#[test]
fn a_fork_after_the_log_is_sure_only_in_every_order_of_the_log() {
    let mut tb = Tb::default();
    let (e, f) = (tb.event(), tb.event());
    let [c0] = tb.template();
    let c = tb.design.nodes[c0.0 as usize].process.expect("a template");
    tb.design.process_regions[c.0 as usize] = Region::Reactive;
    tb.def(c0, &[Act::Log("c")], Exit::End, &[]);
    let u = tb.node(None);
    tb.def(u, &[Act::Store(e, 1)], Exit::End, &[]);
    let [b0, b1, b2] = tb.process();
    let [y0, y1, y2] = tb.process();
    let on_e = tb.control(e, EdgeSet::ANY, b2);
    tb.control(f, EdgeSet::ANY, y2);
    let y = tb.design.nodes[y0.0 as usize].process.expect("a process");
    tb.def(
        b0,
        &[
            Act::Sched(b1, 0, Region::Nba, None),
            Act::Sched(u, 0, Region::Nba, None),
        ],
        Exit::Yield,
        &[],
    );
    tb.def(b1, &[], Exit::Wait(on_e), &[]);
    tb.def(b2, &[Act::Kill(y)], Exit::End, &[]);
    tb.design.nodes[b2.0 as usize]
        .may_events
        .push((f, EdgeSet::ANY));
    tb.def(
        y0,
        &[Act::Sched(y1, 0, Region::Nba, None)],
        Exit::Yield,
        &[],
    );
    tb.def(
        y1,
        &[Act::Sched(y2, 0, Region::Active, None)],
        Exit::Yield,
        &[],
    );
    tb.def(y2, &[Act::Spawn(c0)], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert!(run.compute.log.is_empty());
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 0));
}

/// `initial begin : p begin : b #1; #0 $display("timeout"); disable p; end
/// @(e) $display("e"); end`, `initial #(d) disable b;` with d = 1 not known
/// statically, and `initial #3 e = 1;`. 4.4.2.3: at 1 the active region, where
/// the disable runs, comes before the inactive one, where p's `#0` resumes,
/// so p continues after the block (9.6.2) and displays at 3. The test that
/// finds p's event at 1 places p only until the other timeline runs.
#[test]
fn an_instance_a_test_placed_may_still_be_moved_by_another_timeline() {
    let mut tb = Tb::default();
    let e = tb.event();
    let [p0, p1, p2, p3, p4] = tb.process();
    let on_e = tb.control(e, EdgeSet::ANY, p4);
    let p = tb.design.nodes[p0.0 as usize].process.expect("a process");
    let after = |n, delay| [Act::Sched(n, delay, Region::Active, None)];
    tb.def(p0, &after(p1, 1), Exit::Yield, &[]);
    tb.def(
        p1,
        &[Act::Sched(p2, 0, Region::Inactive, None)],
        Exit::Yield,
        &[],
    );
    tb.def(p2, &[Act::Log("timeout")], Exit::End, &[]);
    tb.def(p3, &[], Exit::Wait(on_e), &[]);
    tb.def(p4, &[Act::Log("e")], Exit::End, &[]);
    let [m0, m1] = tb.process();
    tb.def(m0, &after(m1, 1), Exit::Yield, &[m1]);
    tb.def(m1, &[Act::Move(p, p3)], Exit::End, &[]);
    let [w0, w1] = tb.process();
    tb.def(w0, &after(w1, 3), Exit::Yield, &[]);
    tb.def(w1, &[Act::Store(e, 1)], Exit::End, &[]);
    let run = replayed(&tb, &explore(&tb, &WIDE));
    assert_eq!(run.compute.log, [("e", 3)]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 3));
}

/// `initial begin if (a) fork #1 $display("a"); join_none ... end`, with four
/// such forks at delays 1 to 4. Followed one by one, each fork that may or may
/// not have happened multiplies the states. A schedule says which limits kept
/// it from following them. 9.4.1: each displays at its delay either way.
#[test]
fn a_schedule_says_which_limits_it_reached() {
    let mut tb = Tb::default();
    let labels = ["a", "b", "c", "d"];
    let children = labels.map(|label| {
        let [c0, c1] = tb.template();
        tb.def(c1, &[Act::Log(label)], Exit::End, &[]);
        (c0, c1)
    });
    for (&(c0, c1), delay) in children.iter().zip(1..) {
        let after = Act::Sched(c1, delay, Region::Active, None);
        tb.def(c0, &[after], Exit::Yield, &[]);
    }
    let [p0] = tb.process();
    tb.def(p0, &children.map(|(c0, _)| Act::Spawn(c0)), Exit::End, &[]);
    for spawn in &mut tb.design.nodes[p0.0 as usize].may_spawn {
        spawn.1 = Spawns::Once;
    }
    let states = |s: &Schedule| s.graphs.iter().map(|g| g.states.len()).sum::<usize>();
    let none = Reached::default();
    let sources = Reached {
        sources: true,
        ..none
    };
    let untracked = Reached {
        untracked: true,
        ..none
    };
    let full = explore(&tb, &WIDE);
    // Following every fork reaches this cap.
    let cap = states(&full);
    for (settings, reached) in [
        (WIDE, none),
        (Settings { sources: 4, ..WIDE }, none),
        (Settings { sources: 3, ..WIDE }, sources),
        (Settings { cap, ..WIDE }, untracked),
    ] {
        let schedule = explore(&tb, &settings);
        assert_eq!(schedule.reached, reached, "{settings:?}");
        let run = replayed(&tb, &schedule);
        assert_eq!(run.compute.log, [("a", 1), ("b", 2), ("c", 3), ("d", 4)]);
        assert_eq!((run.result, run.time), (Ok(End::Quiescent), 4));
    }
    for settings in [Settings { sources: 0, ..WIDE }, Settings { cap, ..WIDE }] {
        assert!(
            states(&explore(&tb, &settings)) < states(&full),
            "{settings:?}"
        );
    }
}

/// `initial begin fork join_none #1; #1; #1; #1; $display("end"); end` under a
/// cap of 2, with an empty fork that is followed or not. Each delay is short
/// enough to stay in the timeline, so the five slots share fewer states: some
/// are merged. A schedule says so beside the limit on forks.
#[test]
fn a_schedule_says_that_states_were_merged() {
    let mut tb = Tb::default();
    let [c0] = tb.template();
    tb.def(c0, &[], Exit::End, &[]);
    let p: [NodeId; 5] = tb.process();
    for (i, step) in p.windows(2).enumerate() {
        let after = Act::Sched(step[1], 1, Region::Active, None);
        let fork = (i == 0).then_some(Act::Spawn(c0));
        let acts: Vec<Act> = fork.into_iter().chain([after]).collect();
        tb.def(step[0], &acts, Exit::Yield, &[]);
    }
    tb.def(p[4], &[Act::Log("end")], Exit::End, &[]);
    let full = explore(&tb, &WIDE);
    assert_eq!(full.reached, Reached::default());
    for sources in [1, 0] {
        let settings = Settings {
            cap: 2,
            sources,
            ..WIDE
        };
        let schedule = explore(&tb, &settings);
        let reached = Reached {
            sources: sources == 0,
            untracked: false,
            merged: true,
        };
        assert_eq!((schedule.far, schedule.reached), (None, reached));
        assert!(schedule.graphs[0].states.len() < full.graphs[0].states.len());
        let run = replayed(&tb, &schedule);
        assert_eq!(run.compute.log, [("end", 4)]);
    }
}
