// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The reference model against the LRM. Each test's expected values come from
//! the clause it cites. Tests of an order the LRM fixes check it under many
//! seeds; tests of an order the LRM leaves open check that each allowed order
//! occurs.

use std::collections::BTreeSet;
use std::num::NonZeroU64;

use Act::{Finish, Log, Sched, Store, StoreArg, Trigger};
use sched_model::{
    Choose, Compute, ControlId, Delay, Design, EdgeSet, Effects, End, Error, EventControl, EventId,
    Exit, Fifo, Limits, Node, NodeId, ProcessId, Region, Run, Seeded, simulate,
};

const SEEDS: u64 = 64;
const LIMITS: Limits = Limits {
    runs: 10_000,
    runs_per_slot: 1_000,
};
const ANY: EdgeSet = EdgeSet::ANY;

/// A scalar 4-state value: the test's value layer.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum V {
    Zero,
    One,
    X,
    Z,
}

/// Table 9-2, plus `ANY` for any change.
fn classify(from: V, to: V) -> EdgeSet {
    if from == to {
        return EdgeSet::EMPTY;
    }
    let edge = match (from, to) {
        (V::Zero, _) | (_, V::One) => EdgeSet::POS,
        (V::One, _) | (_, V::Zero) => EdgeSet::NEG,
        _ => EdgeSet::EMPTY,
    };
    ANY | edge
}

/// One action of a test node's body.
#[derive(Clone, Copy, Debug)]
enum Act {
    Log(&'static str),
    /// A blocking store.
    Store(EventId, V),
    /// Stores the value the node was scheduled with: an NBA update.
    StoreArg(EventId),
    /// `-> e`.
    Trigger(EventId),
    /// Schedules a node `delay` later into a region, with a value.
    Sched(NodeId, u64, Region, Option<V>),
    Finish,
}

struct Script {
    bodies: Vec<(Vec<Act>, Exit)>,
    vals: Vec<V>,
    log: Vec<&'static str>,
    /// Every run, with its time.
    runs: Vec<(NodeId, u64)>,
    /// Every event, in order.
    events: Vec<(EventId, EdgeSet)>,
}

impl Script {
    fn event(&mut self, fx: &mut dyn Effects<V>, id: EventId, edges: EdgeSet) {
        self.events.push((id, edges));
        fx.event(id, edges);
    }

    fn store(&mut self, fx: &mut dyn Effects<V>, id: EventId, v: V) {
        let old = std::mem::replace(&mut self.vals[id.0 as usize], v);
        let edges = classify(old, v);
        if edges != EdgeSet::EMPTY {
            self.event(fx, id, edges);
        }
    }
}

impl Compute for Script {
    type Arg = V;

    fn run(&mut self, node: NodeId, arg: Option<V>, fx: &mut impl Effects<V>) -> Exit {
        self.runs.push((node, fx.now()));
        let (acts, exit) = self.bodies[node.0 as usize].clone();
        for act in acts {
            match act {
                Log(label) => self.log.push(label),
                Store(id, v) => self.store(fx, id, v),
                StoreArg(id) => self.store(fx, id, arg.expect("an update carries its value")),
                Trigger(id) => self.event(fx, id, ANY),
                Sched(n, delay, region, value) => fx.schedule(n, delay, region, value),
                Finish => {
                    fx.finish();
                    break;
                }
            }
        }
        exit
    }
}

/// Builds a design and its script together; facts are derived from bodies.
#[derive(Default)]
struct Tb {
    design: Design,
    bodies: Vec<Option<(Vec<Act>, Exit)>>,
    event_count: u32,
    /// [`LIMITS`] if unset.
    limits: Option<Limits>,
}

impl Tb {
    fn event(&mut self) -> EventId {
        self.event_count += 1;
        EventId(self.event_count - 1)
    }

    fn new_node(&mut self, process: Option<ProcessId>) -> NodeId {
        self.design.nodes.push(Node {
            process,
            ..Node::default()
        });
        self.bodies.push(None);
        NodeId(self.design.nodes.len() as u32 - 1)
    }

    /// A node of no process.
    fn node(&mut self) -> NodeId {
        self.new_node(None)
    }

    /// A process resuming in `region` and its segments; the first is initial.
    fn segments<const N: usize>(&mut self, region: Region) -> [NodeId; N] {
        self.design.process_regions.push(region);
        let p = ProcessId(self.design.process_regions.len() as u32 - 1);
        let nodes = std::array::from_fn(|_| self.new_node(Some(p)));
        self.design.initial.push(nodes[0]);
        nodes
    }

    fn control(&mut self, events: &[(EventId, EdgeSet)], resume: NodeId) -> ControlId {
        self.design.controls.push(EventControl {
            events: events.into(),
            resume,
        });
        ControlId(self.design.controls.len() as u32 - 1)
    }

    /// Sets a body without declaring its facts.
    fn body(&mut self, n: NodeId, acts: &[Act], exit: Exit) {
        self.bodies[n.0 as usize] = Some((acts.to_vec(), exit));
    }

    /// Sets a body and declares the facts it needs.
    fn def(&mut self, n: NodeId, acts: &[Act], exit: Exit) {
        self.body(n, acts, exit);
        let facts = &mut self.design.nodes[n.0 as usize];
        for &act in acts {
            match act {
                Store(id, _) | StoreArg(id) => facts.may_events.push((id, EdgeSet::ALL)),
                Trigger(id) => facts.may_events.push((id, ANY)),
                Sched(target, delay, region, _) => {
                    let delay = NonZeroU64::new(delay).map_or(Delay::Zero, Delay::Const);
                    facts.may_schedule.push((target, region, delay));
                }
                Log(_) | Finish => {}
            }
        }
        if let Exit::Wait(k) = exit {
            facts.may_wait.push(k);
        }
    }

    /// A node of no process that logs `label`.
    fn logger(&mut self, label: &'static str) -> NodeId {
        let n = self.node();
        self.def(n, &[Log(label)], Exit::End);
        n
    }

    /// A nonblocking assignment update of `id` that logs `label`.
    fn update(&mut self, id: EventId, label: &'static str) -> NodeId {
        let n = self.node();
        self.def(n, &[Log(label), StoreArg(id)], Exit::End);
        n
    }

    /// A process waiting from time 0 on `events` that then logs `label`.
    fn waiter(&mut self, events: &[(EventId, EdgeSet)], label: &'static str) -> NodeId {
        let [w0, w1] = self.segments(Region::Active);
        let k = self.control(events, w1);
        self.def(w0, &[], Exit::Wait(k));
        self.def(w1, &[Log(label)], Exit::End);
        w1
    }

    fn final_procedure(&mut self, acts: &[Act]) {
        let n = self.node();
        self.def(n, acts, Exit::End);
        self.design.finals.push(n);
    }

    fn run(self, choose: &mut dyn Choose) -> Run<Script> {
        let script = Script {
            bodies: self
                .bodies
                .into_iter()
                .enumerate()
                .map(|(i, b)| b.unwrap_or_else(|| panic!("node {i} has no body")))
                .collect(),
            vals: vec![V::X; self.event_count as usize],
            log: Vec::new(),
            runs: Vec::new(),
            events: Vec::new(),
        };
        simulate(&self.design, script, choose, self.limits.unwrap_or(LIMITS))
    }
}

/// Runs `build` under every seed.
fn each_seed<T>(build: impl Fn() -> (Tb, T)) -> Vec<(Run<Script>, T)> {
    (0..SEEDS)
        .map(|seed| {
            let (tb, extra) = build();
            (tb.run(&mut Seeded::new(seed)), extra)
        })
        .collect()
}

fn logs<T>(runs: &[(Run<Script>, T)]) -> BTreeSet<Vec<&'static str>> {
    runs.iter()
        .map(|(run, _)| run.compute.log.clone())
        .collect()
}

fn ran_at(run: &Run<Script>, node: NodeId) -> Vec<u64> {
    let runs = &run.compute.runs;
    runs.iter()
        .filter(|&&(n, _)| n == node)
        .map(|&(_, t)| t)
        .collect()
}

/// 4.6 b), its example: `a <= 0; a <= 1;` assigns 0 and then 1, so `a` goes
/// x→0 (negedge) and 0→1 (posedge), Table 9-2.
#[test]
fn nba_updates_follow_execution_order() {
    for (run, a) in each_seed(|| {
        let mut tb = Tb::default();
        let (a, b) = (tb.event(), tb.event());
        let (upd_a, upd_b) = (tb.update(a, "a"), tb.update(b, "b"));
        let [p0] = tb.segments(Region::Active);
        let nbas = [
            Sched(upd_a, 0, Region::Nba, Some(V::Zero)),
            Sched(upd_a, 0, Region::Nba, Some(V::One)),
        ];
        tb.def(p0, &nbas, Exit::End);
        // Another process's update, created before or after them.
        let [q0] = tb.segments(Region::Active);
        tb.def(q0, &[Sched(upd_b, 0, Region::Nba, Some(V::One))], Exit::End);
        (tb, a)
    }) {
        let events = &run.compute.events;
        let on_a: Vec<EdgeSet> = events.iter().filter(|e| e.0 == a).map(|e| e.1).collect();
        assert_eq!(on_a, [ANY | EdgeSet::NEG, ANY | EdgeSet::POS]);
        assert_eq!(run.compute.vals[a.0 as usize], V::One);
    }
}

/// 4.7: active events run in any order.
#[test]
fn active_order_is_open() {
    let build = || {
        let mut tb = Tb::default();
        let [p0] = tb.segments(Region::Active);
        tb.def(p0, &[Log("p")], Exit::End);
        let [q0] = tb.segments(Region::Active);
        tb.def(q0, &[Log("q")], Exit::End);
        (tb, ())
    };
    let expected = BTreeSet::from([vec!["p", "q"], vec!["q", "p"]]);
    assert_eq!(logs(&each_seed(build)), expected);
    assert_eq!(build().0.run(&mut Fifo).compute.log, ["p", "q"]);
}

/// 4.5 with 4.4.2.3-4.4.2.5: Inactive runs once Active is empty, NBA once
/// Inactive is too, and Observed once Active, Inactive and NBA all are,
/// including the Active events an NBA update scheduled in the same slot.
#[test]
fn active_set_regions_run_in_order() {
    let runs = each_seed(|| {
        let mut tb = Tb::default();
        let a = tb.event();
        tb.waiter(&[(a, ANY)], "w1");
        let upd = tb.update(a, "a");
        let obs = tb.logger("obs");
        let [p0, p1] = tb.segments(Region::Active);
        let acts = [
            Log("p0"),
            Sched(obs, 0, Region::Observed, None),
            Sched(upd, 0, Region::Nba, Some(V::One)),
            Sched(p1, 0, Region::Inactive, None),
        ];
        tb.def(p0, &acts, Exit::Yield);
        tb.def(p1, &[Log("p1")], Exit::End);
        let [q0] = tb.segments(Region::Active);
        tb.def(q0, &[Log("q")], Exit::End);
        (tb, ())
    });
    let expected = BTreeSet::from([
        vec!["p0", "q", "p1", "a", "w1", "obs"],
        vec!["q", "p0", "p1", "a", "w1", "obs"],
    ]);
    assert_eq!(logs(&runs), expected);
    assert!(runs.iter().all(|(run, ())| run.time == 0));
}

/// 4.5 moves the NBA region into the Active region and takes any event from
/// it; 4.6 b) orders the updates among themselves. A process the first update
/// woke may run before or after the second update, never before the first.
#[test]
fn woken_process_may_run_between_nba_updates() {
    let runs = each_seed(|| {
        let mut tb = Tb::default();
        let (a, b) = (tb.event(), tb.event());
        tb.waiter(&[(a, ANY)], "w1");
        let (upd_a, upd_b) = (tb.update(a, "a"), tb.update(b, "b"));
        let [p0] = tb.segments(Region::Active);
        let nbas = [
            Sched(upd_a, 0, Region::Nba, Some(V::One)),
            Sched(upd_b, 0, Region::Nba, Some(V::One)),
        ];
        tb.def(p0, &nbas, Exit::End);
        (tb, ())
    });
    let expected = BTreeSet::from([vec!["a", "w1", "b"], vec!["a", "b", "w1"]]);
    assert_eq!(logs(&runs), expected);
}

/// 4.5: once the reactive region set runs, the other regions do not resume
/// until Reactive, Re-Inactive and Re-NBA are empty. A program process wakes a
/// module process, then its `#0` and its NBA run first.
#[test]
fn reactive_set_empties_before_active_resumes() {
    let runs = each_seed(|| {
        let mut tb = Tb::default();
        let (a, b) = (tb.event(), tb.event());
        tb.waiter(&[(a, ANY)], "w1");
        let upd_b = tb.update(b, "b");
        let [r0, r1] = tb.segments(Region::Reactive);
        let acts = [
            Store(a, V::One),
            Sched(r1, 0, Region::ReInactive, None),
            Sched(upd_b, 0, Region::ReNba, Some(V::One)),
        ];
        tb.def(r0, &acts, Exit::Yield);
        tb.def(r1, &[Log("r1")], Exit::End);
        (tb, ())
    });
    assert_eq!(logs(&runs), BTreeSet::from([vec!["r1", "b", "w1"]]));
}

/// 4.5 execute_time_slot: Preponed runs before, and Postponed after, every
/// iterative region of the slot.
#[test]
fn preponed_first_postponed_last() {
    for (run, (p1, post)) in each_seed(|| {
        let mut tb = Tb::default();
        let a = tb.event();
        let upd = tb.update(a, "a");
        let (pre, post) = (tb.logger("pre"), tb.logger("post"));
        let [p0, p1] = tb.segments(Region::Active);
        let later = [
            Sched(post, 5, Region::Postponed, None),
            Sched(p1, 5, Region::Active, None),
            Sched(pre, 5, Region::Preponed, None),
        ];
        tb.def(p0, &later, Exit::Yield);
        let acts = [Log("p1"), Sched(upd, 0, Region::Nba, Some(V::One))];
        tb.def(p1, &acts, Exit::End);
        (tb, (p1, post))
    }) {
        assert_eq!(run.compute.log, ["pre", "p1", "a", "post"]);
        assert_eq!(ran_at(&run, p1), [5]);
        assert_eq!(ran_at(&run, post), [5]);
    }
}

/// 4.5 with the PLI regions (4.4.3): Pre-Active runs after Preponed; the
/// Pre- and Post- regions run beside their simulation regions; the reactive
/// set after Post-Observed; Pre-Postponed once all of those are empty. Each
/// list is scheduled in reverse, so the order comes from the regions.
#[test]
fn pli_regions_run_in_order() {
    let active_set = [
        (Region::PreNba, "pre-nba"),
        (Region::Nba, "nba"),
        (Region::PostNba, "post-nba"),
        (Region::PreObserved, "pre-observed"),
        (Region::Observed, "observed"),
        (Region::PostObserved, "post-observed"),
        (Region::PrePostponed, "pre-postponed"),
        (Region::Postponed, "postponed"),
    ];
    let reactive_set = [
        (Region::ReInactive, "re-inactive"),
        (Region::PreReNba, "pre-re-nba"),
        (Region::ReNba, "re-nba"),
        (Region::PostReNba, "post-re-nba"),
    ];
    let schedule = |tb: &mut Tb, label, set: &[(Region, &'static str)]| {
        let mut acts = vec![Log(label)];
        for &(region, name) in set.iter().rev() {
            acts.push(Sched(tb.logger(name), 0, region, None));
        }
        acts
    };
    for (run, ()) in each_seed(|| {
        let mut tb = Tb::default();
        let pre_active = tb.logger("pre-active");
        let [p0, p1] = tb.segments(Region::Active);
        let later = [
            Sched(p1, 5, Region::Active, None),
            Sched(pre_active, 5, Region::PreActive, None),
        ];
        tb.def(p0, &later, Exit::Yield);
        let acts = schedule(&mut tb, "p1", &active_set);
        tb.def(p1, &acts, Exit::End);
        let [r0, r1] = tb.segments(Region::Reactive);
        tb.def(r0, &[Sched(r1, 5, Region::Reactive, None)], Exit::Yield);
        let acts = schedule(&mut tb, "r1", &reactive_set);
        tb.def(r1, &acts, Exit::End);
        (tb, ())
    }) {
        let expected = [
            "pre-active",
            "p1",
            "pre-nba",
            "nba",
            "post-nba",
            "pre-observed",
            "observed",
            "post-observed",
            "r1",
            "re-inactive",
            "pre-re-nba",
            "re-nba",
            "post-re-nba",
            "pre-postponed",
            "postponed",
        ];
        assert_eq!(run.compute.log, expected);
    }
}

/// A process that schedules `post` into the Postponed region of time 0.
fn postponed(tb: &mut Tb, post: NodeId) {
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[Sched(post, 0, Region::Postponed, None)], Exit::End);
}

/// 4.4.2.9: a write in the Postponed region is illegal.
#[test]
fn postponed_write_is_an_error() {
    let mut tb = Tb::default();
    let a = tb.event();
    let post = tb.node();
    tb.def(post, &[Store(a, V::One)], Exit::End);
    postponed(&mut tb, post);
    let run = tb.run(&mut Fifo);
    assert_eq!(run.result, Err(Error::PostponedWrite(a)));
}

/// 4.4.2.9: so is scheduling into an earlier region of the slot.
#[test]
fn postponed_schedule_into_earlier_region_is_an_error() {
    let mut tb = Tb::default();
    let late = tb.logger("late");
    let post = tb.node();
    tb.def(post, &[Sched(late, 0, Region::Active, None)], Exit::End);
    postponed(&mut tb, post);
    let run = tb.run(&mut Fifo);
    let expected = Error::PostponedSchedule(late, Region::Active);
    assert_eq!(run.result, Err(expected));
    assert!(run.compute.log.is_empty());
}

/// 9.4.1: `#10` resumes the process 10 time units later.
#[test]
fn delay_resumes_later() {
    let mut tb = Tb::default();
    let [p0, p1] = tb.segments(Region::Active);
    tb.def(p0, &[Sched(p1, 10, Region::Active, None)], Exit::Yield);
    tb.def(p1, &[], Exit::End);
    let run = tb.run(&mut Fifo);
    assert_eq!(ran_at(&run, p1), [10]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 10));
}

/// 9.4.1 reads `#(-1)` as the unsigned value of a 64-bit `time` (6.11),
/// 2^64 - 1. From time 0 that is the last representable slot; from time 1 it
/// is past it, which the LRM leaves undefined and the model refuses.
#[test]
fn delay_past_the_last_time_is_an_error() {
    let build = |start: u64| {
        let mut tb = Tb::default();
        let [p0, p1, p2] = tb.segments(Region::Active);
        tb.def(p0, &[Sched(p1, start, Region::Active, None)], Exit::Yield);
        tb.def(
            p1,
            &[Sched(p2, u64::MAX, Region::Active, None)],
            Exit::Yield,
        );
        tb.def(p2, &[], Exit::End);
        (tb, p2)
    };
    let (tb, p2) = build(0);
    let run = tb.run(&mut Fifo);
    assert_eq!(ran_at(&run, p2), [u64::MAX]);
    assert_eq!(run.result, Ok(End::Quiescent));
    let (tb, p2) = build(1);
    let run = tb.run(&mut Fifo);
    assert_eq!((run.result, run.time), (Err(Error::TimeOverflow(p2)), 1));
}

/// 15.5.2: a trigger that executes before the waiter reaches `@e` does not
/// unblock it; one after does.
#[test]
fn wait_starts_at_the_event_control() {
    for (run, w2) in each_seed(|| {
        let mut tb = Tb::default();
        let e = tb.event();
        let [p0, p1] = tb.segments(Region::Active);
        let acts = [Trigger(e), Sched(p1, 2, Region::Active, None)];
        tb.def(p0, &acts, Exit::Yield);
        tb.def(p1, &[Trigger(e)], Exit::End);
        let [w0, w1, w2] = tb.segments(Region::Active);
        let k = tb.control(&[(e, ANY)], w2);
        tb.def(w0, &[Sched(w1, 1, Region::Active, None)], Exit::Yield);
        tb.def(w1, &[], Exit::Wait(k));
        tb.def(w2, &[], Exit::End);
        (tb, w2)
    }) {
        assert_eq!(ran_at(&run, w2), [2]);
    }
}

/// 9.4.2.1: `@(a or b)` resumes once, however many listed events occur.
#[test]
fn wait_resumes_once() {
    let runs = each_seed(|| {
        let mut tb = Tb::default();
        let (a, b) = (tb.event(), tb.event());
        tb.waiter(&[(a, ANY), (b, ANY)], "w1");
        let [p0, p1] = tb.segments(Region::Active);
        tb.def(p0, &[Sched(p1, 1, Region::Active, None)], Exit::Yield);
        tb.def(p1, &[Store(a, V::One), Store(b, V::One)], Exit::End);
        (tb, ())
    });
    assert_eq!(logs(&runs), BTreeSet::from([vec!["w1"]]));
}

/// 9.4.2, Table 9-2: x→z is no edge, z→1 a posedge, 1→0 a negedge; an edge
/// wait resumes only on its edge.
#[test]
fn edge_waits_resume_on_their_edge() {
    for (run, (pos, neg)) in each_seed(|| {
        let mut tb = Tb::default();
        let a = tb.event();
        let pos = tb.waiter(&[(a, EdgeSet::POS)], "pos");
        let neg = tb.waiter(&[(a, EdgeSet::NEG)], "neg");
        let [p0, p1, p2, p3] = tb.segments(Region::Active);
        let next = |n| Sched(n, 1, Region::Active, None);
        tb.def(p0, &[next(p1)], Exit::Yield);
        tb.def(p1, &[Store(a, V::Z), next(p2)], Exit::Yield);
        tb.def(p2, &[Store(a, V::One), next(p3)], Exit::Yield);
        tb.def(p3, &[Store(a, V::Zero)], Exit::End);
        (tb, (pos, neg))
    }) {
        assert_eq!(ran_at(&run, pos), [2]);
        assert_eq!(ran_at(&run, neg), [3]);
    }
}

/// 20.2 and 9.2.3: `$finish` ends simulation; nothing scheduled runs after
/// it, the final procedures do.
#[test]
fn finish_ends_simulation_and_runs_finals() {
    let runs = each_seed(|| {
        let mut tb = Tb::default();
        let [p0] = tb.segments(Region::Active);
        tb.def(p0, &[Finish], Exit::End);
        let [q0, q1] = tb.segments(Region::Active);
        tb.def(q0, &[Sched(q1, 1, Region::Active, None)], Exit::Yield);
        tb.def(q1, &[Log("q1")], Exit::End);
        tb.final_procedure(&[Log("final")]);
        (tb, ())
    });
    assert_eq!(logs(&runs), BTreeSet::from([vec!["final"]]));
    for (run, ()) in &runs {
        assert_eq!((run.result, run.time), (Ok(End::Finish), 0));
    }
}

/// 9.2.3: `$finish` in a final procedure ends simulation at once; final
/// procedures run in an arbitrary order.
#[test]
fn finish_in_a_final_procedure_ends_the_finals() {
    let runs = each_seed(|| {
        let mut tb = Tb::default();
        tb.final_procedure(&[Log("f1"), Finish]);
        tb.final_procedure(&[Log("f2")]);
        (tb, ())
    });
    let expected = BTreeSet::from([vec!["f1"], vec!["f2", "f1"]]);
    assert_eq!(logs(&runs), expected);
}

/// 9.2.3: simulation that runs out of events ends as by `$finish`, and the
/// final procedures run, after the last slot and outside its run budget.
#[test]
fn quiescence_runs_finals() {
    let mut tb = Tb::default();
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[Log("p")], Exit::End);
    tb.final_procedure(&[Log("final")]);
    tb.limits = Some(Limits {
        runs: 10,
        runs_per_slot: 1,
    });
    let run = tb.run(&mut Fifo);
    assert_eq!(run.compute.log, ["p", "final"]);
    assert_eq!((run.result, run.time), (Ok(End::Quiescent), 0));
}

/// A zero-delay loop never empties its slot.
#[test]
fn zero_delay_loop_reaches_the_slot_limit() {
    let mut tb = Tb::default();
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[Sched(p0, 0, Region::Inactive, None)], Exit::Yield);
    let run = tb.run(&mut Fifo);
    assert_eq!((run.result, run.time), (Err(Error::SlotLimit), 0));
}

/// A run that leaves its node's facts is a broken contract, not a design
/// error.
#[test]
#[should_panic(expected = "undeclared event")]
fn undeclared_event_panics() {
    let mut tb = Tb::default();
    let a = tb.event();
    let [p0] = tb.segments(Region::Active);
    tb.body(p0, &[Store(a, V::One)], Exit::End);
    tb.run(&mut Fifo);
}

/// A constant delay is a fact about the value: a run that uses another delay
/// at that site breaks the contract.
#[test]
#[should_panic(expected = "scheduled undeclared")]
fn a_constant_delay_is_checked_exactly() {
    let mut tb = Tb::default();
    let [p0, p1] = tb.segments(Region::Active);
    tb.def(p0, &[Sched(p1, 5, Region::Active, None)], Exit::Yield);
    tb.body(p0, &[Sched(p1, 3, Region::Active, None)], Exit::Yield);
    tb.def(p1, &[], Exit::End);
    tb.run(&mut Fifo);
}
