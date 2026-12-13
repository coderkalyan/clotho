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
use sched::{Next, Plan, Schedule, Settings, Step};
use sched_model::{Delay, EdgeSet, End, Error, EventId, Exit, ProcessId, Region};

const WIDE: Settings = Settings {
    settle: 2,
    cap: 1 << 16,
};

fn explore(tb: &Tb, settings: &Settings) -> Schedule {
    tb.design.validate();
    Schedule::new(&tb.design, &Plan::new(&tb.design), settings)
}

/// Whether `next` tests a cell at run time.
fn tests(next: &Next) -> bool {
    match next {
        Next::If { .. } => true,
        Next::Advance(a) => tests(&a.then),
        Next::Goto(_) | Next::Done => false,
    }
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
/// current one, but from a timeline of its own, as d is not known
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
    let schedule = explore(&tb, &Settings { settle: 2, cap });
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
    let settings = Settings { settle: 2, cap: 8 };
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
    let schedule = explore(&tb, &Settings { settle: 2, cap });
    let forked: Vec<_> = schedule.dynamic.iter().map(|d| d.node).collect();
    assert_eq!(forked, [f1]);
    assert!(schedule.graphs.iter().all(|g| g.states.len() < cap));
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

/// `initial begin #5 $display("late"); end`, killed at 0 by another initial
/// procedure (9.7 `kill`): it never resumes. 4.5: a slot holding only the
/// killed process's event is not entered, so simulation ends at 0.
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
    let [k0] = tb.process();
    tb.def(k0, &[Act::Kill(ProcessId(0))], Exit::End, &[]);
    let schedule = explore(&tb, &WIDE);
    let run = replayed(&tb, &schedule);
    assert!(run.compute.log.is_empty());
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 0));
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
/// on. 4.4.2.9, 4.4.3.5: a write there is an error; one that leaves the value
/// as it was is none, and nothing is woken. Pre-Observed runs promoted into
/// the Active region, and is still Pre-Observed code.
#[test]
fn a_read_only_write_is_an_error_and_a_no_op_is_not() {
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
