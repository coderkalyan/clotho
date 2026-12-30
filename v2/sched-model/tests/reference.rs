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

use Act::{Count, Finish, Interrupt, Log, Sched, Spawn, Store, StoreArg, Trigger};
use sched_model::{
    Candidate, Choose, Compute, ControlId, Delay, Design, EdgeSet, Effects, End, Error,
    EventControl, EventId, Exit, Fifo, InstanceId, Limits, Node, NodeId, ProcessId, Region, Run,
    Seeded, Spawns, simulate,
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
    /// Starts an instance at the node and keeps its handle.
    Spawn(NodeId),
    /// Interrupts an instance, moving it to the node if one is given.
    Interrupt(Who, Option<NodeId>),
    /// Adds to a counter: compute's own bookkeeping, as a lowering of `join`
    /// keeps.
    Count(usize, i64),
}

/// An instance named in a test.
#[derive(Clone, Copy, Debug)]
enum Who {
    /// The i-th instance any node spawned.
    Spawned(usize),
    /// The instance started from a template's initial node, which has the
    /// template's number.
    Initial(ProcessId),
}

struct Script {
    bodies: Vec<(Vec<Act>, Exit)>,
    /// Indexed by node: a counter that, unless zero when the node runs, makes
    /// it wait at the control again without doing anything.
    gates: Vec<Option<(usize, ControlId)>>,
    vals: Vec<V>,
    log: Vec<&'static str>,
    /// Every run, with its time.
    runs: Vec<(NodeId, u64)>,
    /// Every event, in order.
    events: Vec<(EventId, EdgeSet)>,
    handles: Vec<InstanceId>,
    counters: Vec<i64>,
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

    fn run(
        &mut self,
        node: NodeId,
        _: Option<InstanceId>,
        arg: Option<V>,
        fx: &mut impl Effects<V>,
    ) -> Exit {
        self.runs.push((node, fx.now()));
        if let Some((counter, k)) = self.gates[node.0 as usize]
            && self.counters[counter] != 0
        {
            return Exit::Wait(k);
        }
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
                Spawn(n) => {
                    let instance = fx.spawn(n);
                    self.handles.push(instance);
                }
                Interrupt(who, then) => {
                    let instance = match who {
                        Who::Spawned(i) => self.handles[i],
                        Who::Initial(p) => InstanceId(u64::from(p.0)),
                    };
                    fx.interrupt(instance, then);
                }
                Count(counter, delta) => self.counters[counter] += delta,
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
    gates: Vec<Option<(usize, ControlId)>>,
    counters: usize,
    event_count: u32,
    /// Nodes `def` declared to end a spawned handle, whose template is known
    /// only once the design is complete.
    kills_spawned: Vec<NodeId>,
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
        self.gates.push(None);
        NodeId(self.design.nodes.len() as u32 - 1)
    }

    /// A node of no process.
    fn node(&mut self) -> NodeId {
        self.new_node(None)
    }

    /// A template resuming in `region` and its segments; the first is its
    /// initial node.
    fn segments<const N: usize>(&mut self, region: Region) -> [NodeId; N] {
        let nodes = self.template(region);
        self.design.initial.push(nodes[0]);
        nodes
    }

    /// A template with no initial node, resuming in `region`, and its segments.
    fn template<const N: usize>(&mut self, region: Region) -> [NodeId; N] {
        self.design.process_regions.push(region);
        let p = ProcessId(self.design.process_regions.len() as u32 - 1);
        std::array::from_fn(|_| self.new_node(Some(p)))
    }

    fn counter(&mut self) -> usize {
        self.counters += 1;
        self.counters - 1
    }

    /// Makes `n` wait at `k` again, doing nothing, unless `counter` is zero.
    fn gate(&mut self, n: NodeId, counter: usize, k: ControlId) {
        self.gates[n.0 as usize] = Some((counter, k));
        self.design.nodes[n.0 as usize].may_wait.push(k);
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
                // A body's acts all run: one spawn of a target is `Always`,
                // two are `Many`.
                Spawn(target) => match facts.may_spawn.iter_mut().find(|(m, _)| *m == target) {
                    Some(entry) => entry.1 = Spawns::Many,
                    None => facts.may_spawn.push((target, Spawns::Always)),
                },
                Interrupt(_, Some(then)) => facts.may_interrupt.push(then),
                Interrupt(Who::Initial(p), None) => facts.may_kill.push(p),
                Interrupt(Who::Spawned(_), None) => self.kills_spawned.push(n),
                Finish => facts.may_finish = true,
                Log(_) | Count(..) => {}
            }
        }
        match exit {
            Exit::Wait(k) => facts.may_wait.push(k),
            Exit::End => facts.may_end |= facts.process.is_some(),
            Exit::Yield => {}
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

    fn run(mut self, choose: &mut dyn Choose) -> Run<Script> {
        // A spawned handle may be of any template.
        let templates = self.design.process_regions.len() as u32;
        for &n in &self.kills_spawned {
            self.design.nodes[n.0 as usize].may_kill = (0..templates).map(ProcessId).collect();
        }
        let script = Script {
            bodies: self
                .bodies
                .into_iter()
                .enumerate()
                .map(|(i, b)| b.unwrap_or_else(|| panic!("node {i} has no body")))
                .collect(),
            gates: self.gates,
            vals: vec![V::X; self.event_count as usize],
            log: Vec::new(),
            runs: Vec::new(),
            events: Vec::new(),
            handles: Vec::new(),
            counters: vec![0; self.counters],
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
    assert_eq!(run.result, Err(Error::IllegalWrite(Region::Postponed, a)));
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
    let expected = Error::IllegalSchedule(Region::Postponed, late, Region::Active);
    assert_eq!(run.result, Err(expected));
    assert!(run.compute.log.is_empty());
}

/// A process that schedules `node` into `region` after `delay`.
fn scheduled(tb: &mut Tb, node: NodeId, delay: u64, region: Region) {
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[Sched(node, delay, region, None)], Exit::End);
}

/// 4.4.3.1: a write in the Preponed region is illegal.
#[test]
fn preponed_write_is_an_error() {
    let mut tb = Tb::default();
    let a = tb.event();
    let pre = tb.node();
    tb.def(pre, &[Store(a, V::One)], Exit::End);
    scheduled(&mut tb, pre, 1, Region::Preponed);
    let run = tb.run(&mut Fifo);
    assert_eq!(
        (run.result, run.time),
        (Err(Error::IllegalWrite(Region::Preponed, a)), 1)
    );
}

/// 4.4.3.1: so is scheduling into another region of the slot; a later slot
/// is not the current one.
#[test]
fn preponed_may_schedule_only_into_a_later_slot() {
    for (delay, expected) in [(0, &[][..]), (1, &["late"][..])] {
        let mut tb = Tb::default();
        let late = tb.logger("late");
        let pre = tb.node();
        tb.def(pre, &[Sched(late, delay, Region::Active, None)], Exit::End);
        scheduled(&mut tb, pre, 1, Region::Preponed);
        let run = tb.run(&mut Fifo);
        let result = match delay {
            0 => Err(Error::IllegalSchedule(
                Region::Preponed,
                late,
                Region::Active,
            )),
            _ => Ok(End::Quiescent),
        };
        assert_eq!(run.result, result);
        assert_eq!(run.compute.log, expected);
    }
}

/// 4.4.3.5: a write in the Pre-Observed region is illegal.
#[test]
fn pre_observed_write_is_an_error() {
    let mut tb = Tb::default();
    let a = tb.event();
    let pre = tb.node();
    tb.def(pre, &[Store(a, V::One)], Exit::End);
    scheduled(&mut tb, pre, 0, Region::PreObserved);
    let run = tb.run(&mut Fifo);
    assert_eq!(run.result, Err(Error::IllegalWrite(Region::PreObserved, a)));
}

/// 4.4.3.5: so is scheduling into any region of the slot, even one after it;
/// a later slot is not the current one.
#[test]
fn pre_observed_may_schedule_only_into_a_later_slot() {
    for (delay, expected) in [(0, &[][..]), (1, &["late"][..])] {
        let mut tb = Tb::default();
        let late = tb.logger("late");
        let pre = tb.node();
        tb.def(
            pre,
            &[Sched(late, delay, Region::Postponed, None)],
            Exit::End,
        );
        scheduled(&mut tb, pre, 0, Region::PreObserved);
        let run = tb.run(&mut Fifo);
        let result = match delay {
            0 => Err(Error::IllegalSchedule(
                Region::PreObserved,
                late,
                Region::Postponed,
            )),
            _ => Ok(End::Quiescent),
        };
        assert_eq!(run.result, result);
        assert_eq!(run.compute.log, expected);
    }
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

/// 9.3.2: forked processes "shall not start executing until the parent
/// process is blocked or terminates". A run is never interrupted, so a child
/// spawned mid-run starts after it, in the current slot.
#[test]
fn a_spawned_instance_starts_once_the_spawning_run_ends() {
    let runs = each_seed(|| {
        let mut tb = Tb::default();
        let [c0] = tb.template(Region::Active);
        tb.def(c0, &[Log("child")], Exit::End);
        let [p0] = tb.segments(Region::Active);
        tb.def(
            p0,
            &[Log("parent"), Spawn(c0), Log("parent again")],
            Exit::End,
        );
        (tb, c0)
    });
    let expected = BTreeSet::from([vec!["parent", "parent again", "child"]]);
    assert_eq!(logs(&runs), expected);
    assert!(runs.iter().all(|(run, c0)| ran_at(run, *c0) == [0]));
}

/// 4.5: an instance of a program template runs in the Reactive region, after
/// the active region set of its slot, wherever it was spawned from.
#[test]
fn a_spawned_instance_runs_in_its_templates_region() {
    let runs = each_seed(|| {
        let mut tb = Tb::default();
        let [c0] = tb.template(Region::Reactive);
        tb.def(c0, &[Log("program child")], Exit::End);
        let [p0, p1] = tb.segments(Region::Active);
        let acts = [Spawn(c0), Sched(p1, 0, Region::Inactive, None)];
        tb.def(p0, &acts, Exit::Yield);
        tb.def(p1, &[Log("module #0")], Exit::End);
        (tb, ())
    });
    let expected = BTreeSet::from([vec!["module #0", "program child"]]);
    assert_eq!(logs(&runs), expected);
}

/// 9.4.2: an event resumes every process waiting on it, each instance of a
/// template included.
#[test]
fn an_event_wakes_every_instance_waiting_at_a_control() {
    for (run, t1) in each_seed(|| {
        let mut tb = Tb::default();
        let e = tb.event();
        let [t0, t1] = tb.template(Region::Active);
        let k = tb.control(&[(e, ANY)], t1);
        tb.def(t0, &[], Exit::Wait(k));
        tb.def(t1, &[Log("woken")], Exit::End);
        let [p0, p1] = tb.segments(Region::Active);
        let acts = [Spawn(t0), Spawn(t0), Sched(p1, 1, Region::Active, None)];
        tb.def(p0, &acts, Exit::Yield);
        tb.def(p1, &[Trigger(e)], Exit::End);
        (tb, t1)
    }) {
        assert_eq!(run.compute.log, ["woken", "woken"]);
        assert_eq!(ran_at(&run, t1), [1, 1]);
    }
}

/// 9.7: `kill()` "forcibly terminates the given process". An interrupted
/// waiting instance is not woken; an interrupted pending one does not run,
/// and its slot, left empty, is not entered (4.5: "move to the first
/// nonempty time slot").
#[test]
fn an_interrupted_instance_neither_wakes_nor_runs() {
    for (run, ()) in each_seed(|| {
        let mut tb = Tb::default();
        let e = tb.event();
        let [t0, t1] = tb.template(Region::Active);
        let k = tb.control(&[(e, ANY)], t1);
        tb.def(t0, &[], Exit::Wait(k));
        tb.def(t1, &[Log("woken")], Exit::End);
        let [d0, d1] = tb.template(Region::Active);
        tb.def(d0, &[Sched(d1, 5, Region::Active, None)], Exit::Yield);
        tb.def(d1, &[Log("delayed")], Exit::End);
        let [p0, p1, p2] = tb.segments(Region::Active);
        let acts = [
            Spawn(t0),
            Spawn(t0),
            Spawn(d0),
            Sched(p1, 1, Region::Active, None),
        ];
        tb.def(p0, &acts, Exit::Yield);
        let acts = [
            Interrupt(Who::Spawned(0), None),
            Interrupt(Who::Spawned(2), None),
            Sched(p2, 1, Region::Active, None),
        ];
        tb.def(p1, &acts, Exit::Yield);
        tb.def(p2, &[Trigger(e)], Exit::End);
        (tb, ())
    }) {
        assert_eq!(run.compute.log, ["woken"]);
        assert_eq!((run.result, run.time), (Ok(End::Quiescent), 2));
    }
}

/// Instances are never reused (9.7 handles): interrupting one that has ended
/// leaves a later instance of the same template alone.
#[test]
fn a_handle_to_an_ended_instance_interrupts_nothing() {
    let mut tb = Tb::default();
    let e = tb.event();
    let [t0, t1] = tb.template(Region::Active);
    let k = tb.control(&[(e, ANY)], t1);
    tb.def(t0, &[Log("started")], Exit::Wait(k));
    tb.def(t1, &[Log("woken")], Exit::End);
    let [p0, p1, p2, p3] = tb.segments(Region::Active);
    tb.def(
        p0,
        &[Spawn(t0), Trigger(e), Sched(p1, 1, Region::Active, None)],
        Exit::Yield,
    );
    // At time 1 the first instance has been woken and ended.
    let acts = [Trigger(e), Sched(p2, 1, Region::Active, None)];
    tb.def(p1, &acts, Exit::Yield);
    let acts = [
        Spawn(t0),
        Interrupt(Who::Spawned(0), None),
        Sched(p3, 1, Region::Active, None),
    ];
    tb.def(p2, &acts, Exit::Yield);
    tb.def(p3, &[Trigger(e)], Exit::End);
    let run = tb.run(&mut Fifo);
    assert_eq!(run.compute.log, ["started", "woken", "started", "woken"]);
}

/// Table 9-1: after `fork ... join` the parent "blocks until all the processes
/// spawned by this fork terminate", forcibly or not (9.7: KILLED is a
/// termination). Lowered onto spawn, interrupt and an event: the children and
/// the killer count down and trigger `done`; the parent waits on `done` until
/// the count is zero. One child ends at 3, the other is killed at 1.
#[test]
fn fork_join_lowers_onto_spawn_interrupt_and_events() {
    for (run, p1) in each_seed(|| {
        let mut tb = Tb::default();
        let (done, never) = (tb.event(), tb.event());
        let left = tb.counter();
        let [a0, a1] = tb.template(Region::Active);
        tb.def(a0, &[Sched(a1, 3, Region::Active, None)], Exit::Yield);
        tb.def(a1, &[Count(left, -1), Trigger(done)], Exit::End);
        let [b0, b1] = tb.template(Region::Active);
        let kb = tb.control(&[(never, ANY)], b1);
        tb.def(b0, &[], Exit::Wait(kb));
        tb.def(b1, &[], Exit::End);
        let [p0, p1] = tb.segments(Region::Active);
        let k = tb.control(&[(done, ANY)], p1);
        tb.def(p0, &[Spawn(a0), Spawn(b0), Count(left, 2)], Exit::Wait(k));
        tb.def(p1, &[Log("joined")], Exit::End);
        tb.gate(p1, left, k);
        let [k0, k1] = tb.segments(Region::Active);
        tb.def(k0, &[Sched(k1, 1, Region::Active, None)], Exit::Yield);
        let acts = [
            Interrupt(Who::Spawned(1), None),
            Count(left, -1),
            Trigger(done),
        ];
        tb.def(k1, &acts, Exit::End);
        (tb, p1)
    }) {
        assert_eq!(run.compute.log, ["joined"]);
        assert_eq!(ran_at(&run, p1), [1, 3]);
    }
}

/// 9.6.2, Example 3: disabling a named block another process is executing
/// makes it continue after the block. Lowered onto an interrupt with a
/// continuation: the process waiting inside the block moves to the node after
/// it, and no longer waits.
///
/// ```text
/// initial begin begin : blk @(e) $display("in"); end $display("after"); end
/// initial begin #1 disable p.blk; #1 -> e; end
/// ```
#[test]
fn disable_of_a_block_lowers_onto_an_interrupt_with_a_continuation() {
    for (run, after) in each_seed(|| {
        let mut tb = Tb::default();
        let e = tb.event();
        let [p0, p1, after] = tb.segments(Region::Active);
        let process = tb.design.nodes[p0.0 as usize].process.expect("a process");
        let k = tb.control(&[(e, ANY)], p1);
        tb.def(p0, &[], Exit::Wait(k));
        tb.def(p1, &[Log("in")], Exit::End);
        tb.def(after, &[Log("after")], Exit::End);
        let [q0, q1, q2] = tb.segments(Region::Active);
        tb.def(q0, &[Sched(q1, 1, Region::Active, None)], Exit::Yield);
        let acts = [
            Interrupt(Who::Initial(process), Some(after)),
            Sched(q2, 1, Region::Active, None),
        ];
        tb.def(q1, &acts, Exit::Yield);
        tb.def(q2, &[Trigger(e)], Exit::End);
        (tb, after)
    }) {
        assert_eq!(run.compute.log, ["after"]);
        assert_eq!(ran_at(&run, after), [1]);
    }
}

/// 4.4.2.9: starting a process from the Postponed region schedules into an
/// earlier region of the slot.
#[test]
fn a_spawn_in_the_postponed_region_is_an_error() {
    let mut tb = Tb::default();
    let [c0] = tb.template(Region::Active);
    tb.def(c0, &[Log("child")], Exit::End);
    let post = tb.node();
    tb.def(post, &[Spawn(c0)], Exit::End);
    postponed(&mut tb, post);
    let run = tb.run(&mut Fifo);
    assert_eq!(
        run.result,
        Err(Error::IllegalSchedule(
            Region::Postponed,
            c0,
            Region::Active
        ))
    );
    assert!(run.compute.log.is_empty());
}

/// A running instance ends itself by how its run ends; interrupting it is a
/// broken contract.
#[test]
#[should_panic(expected = "interrupted its own instance")]
fn interrupting_the_running_instance_panics() {
    let mut tb = Tb::default();
    let [p0, p1] = tb.segments(Region::Active);
    let process = tb.design.nodes[p0.0 as usize].process.expect("a process");
    tb.def(p0, &[Interrupt(Who::Initial(process), Some(p1))], Exit::End);
    tb.def(p1, &[], Exit::End);
    tb.run(&mut Fifo);
}

/// 9.6.3 and 9.7: `fork ... join_none; disable fork;` terminates the children
/// before they start, so they never run; an instance moved before it starts
/// runs only where it was moved.
#[test]
fn an_instance_interrupted_before_it_starts_never_runs_there() {
    let runs = each_seed(|| {
        let mut tb = Tb::default();
        let [c0, moved] = tb.template(Region::Active);
        tb.def(c0, &[Log("started")], Exit::End);
        tb.def(moved, &[Log("moved")], Exit::End);
        let [p0] = tb.segments(Region::Active);
        let acts = [
            Spawn(c0),
            Spawn(c0),
            Interrupt(Who::Spawned(0), None),
            Interrupt(Who::Spawned(1), Some(moved)),
        ];
        tb.def(p0, &acts, Exit::End);
        (tb, ())
    });
    assert_eq!(logs(&runs), BTreeSet::from([vec!["moved"]]));
}

/// Of three instances waiting at one control, interrupting the first and then
/// the last (which took the first's place in the list) leaves exactly the
/// middle one to be woken (9.7 kill, 9.4.2).
#[test]
fn interrupting_waiting_instances_in_any_order_leaves_the_rest_waiting() {
    for (run, ()) in each_seed(|| {
        let mut tb = Tb::default();
        let e = tb.event();
        let [t0, t1] = tb.template(Region::Active);
        let k = tb.control(&[(e, ANY)], t1);
        tb.def(t0, &[], Exit::Wait(k));
        tb.def(t1, &[Log("woken")], Exit::End);
        let [p0, p1, p2] = tb.segments(Region::Active);
        let acts = [
            Spawn(t0),
            Spawn(t0),
            Spawn(t0),
            Sched(p1, 1, Region::Active, None),
        ];
        tb.def(p0, &acts, Exit::Yield);
        let acts = [
            Interrupt(Who::Spawned(0), None),
            Interrupt(Who::Spawned(2), None),
            Sched(p2, 1, Region::Active, None),
        ];
        tb.def(p1, &acts, Exit::Yield);
        tb.def(p2, &[Trigger(e)], Exit::End);
        (tb, ())
    }) {
        assert_eq!(run.compute.log, ["woken"]);
    }
}

/// 4.4.2.9: moving a live instance from the Postponed region schedules into
/// an earlier region of the slot; moving one that has ended schedules
/// nothing, so it is no error.
#[test]
fn a_move_in_the_postponed_region_is_an_error_only_if_it_schedules() {
    let build = |live: bool| {
        let mut tb = Tb::default();
        let e = tb.event();
        let [t0, t1] = tb.template(Region::Active);
        let k = tb.control(&[(e, ANY)], t1);
        // The instance waits, or ends at once.
        let exit = if live { Exit::Wait(k) } else { Exit::End };
        tb.def(t0, &[], exit);
        tb.def(t1, &[], Exit::End);
        let post = tb.node();
        tb.def(post, &[Interrupt(Who::Spawned(0), Some(t1))], Exit::End);
        let [p0] = tb.segments(Region::Active);
        let acts = [Spawn(t0), Sched(post, 0, Region::Postponed, None)];
        tb.def(p0, &acts, Exit::End);
        (tb, t1)
    };
    let (tb, t1) = build(true);
    let run = tb.run(&mut Fifo);
    assert_eq!(
        run.result,
        Err(Error::IllegalSchedule(
            Region::Postponed,
            t1,
            Region::Active
        ))
    );
    let (tb, _) = build(false);
    assert_eq!(tb.run(&mut Fifo).result, Ok(End::Quiescent));
}

/// The contract of spawn and interrupt, like that of events and schedules:
/// a run that leaves its node's facts panics.
#[test]
#[should_panic(expected = "spawned undeclared")]
fn an_undeclared_spawn_panics() {
    let mut tb = Tb::default();
    let [c0] = tb.template(Region::Active);
    tb.def(c0, &[], Exit::End);
    let [p0] = tb.segments(Region::Active);
    tb.body(p0, &[Spawn(c0)], Exit::End);
    tb.run(&mut Fifo);
}

#[test]
#[should_panic(expected = "moved an instance to undeclared")]
fn an_undeclared_move_panics() {
    let mut tb = Tb::default();
    let e = tb.event();
    let [w0, w1] = tb.segments(Region::Active);
    let process = tb.design.nodes[w0.0 as usize].process.expect("a process");
    let k = tb.control(&[(e, ANY)], w1);
    tb.def(w0, &[], Exit::Wait(k));
    tb.def(w1, &[], Exit::End);
    let [q0, q1] = tb.segments(Region::Active);
    tb.def(q0, &[Sched(q1, 1, Region::Active, None)], Exit::Yield);
    tb.body(q1, &[Interrupt(Who::Initial(process), Some(w1))], Exit::End);
    tb.run(&mut Fifo);
}

/// Moving an instance to a node of another template would resume it where
/// that template, not its own, resumes.
#[test]
#[should_panic(expected = "of another template")]
fn a_move_to_another_templates_node_panics() {
    let mut tb = Tb::default();
    let e = tb.event();
    let [w0, w1] = tb.segments(Region::Active);
    let process = tb.design.nodes[w0.0 as usize].process.expect("a process");
    let k = tb.control(&[(e, ANY)], w1);
    tb.def(w0, &[], Exit::Wait(k));
    tb.def(w1, &[], Exit::End);
    let [q0, q1, elsewhere] = tb.segments(Region::Active);
    tb.def(q0, &[Sched(q1, 1, Region::Active, None)], Exit::Yield);
    tb.def(
        q1,
        &[Interrupt(Who::Initial(process), Some(elsewhere))],
        Exit::End,
    );
    tb.def(elsewhere, &[], Exit::End);
    tb.run(&mut Fifo);
}

#[test]
#[should_panic(expected = "ended its instance undeclared")]
fn an_undeclared_end_panics() {
    let mut tb = Tb::default();
    let [p0] = tb.segments(Region::Active);
    tb.body(p0, &[], Exit::End);
    tb.run(&mut Fifo);
}

#[test]
#[should_panic(expected = "called $finish undeclared")]
fn an_undeclared_finish_panics() {
    let mut tb = Tb::default();
    let n = tb.node();
    tb.body(n, &[Finish], Exit::End);
    tb.design.finals.push(n);
    tb.run(&mut Fifo);
}

#[test]
#[should_panic(expected = "undeclared ProcessId")]
fn an_undeclared_kill_panics() {
    let mut tb = Tb::default();
    let e = tb.event();
    let [w0, w1] = tb.segments(Region::Active);
    let process = tb.design.nodes[w0.0 as usize].process.expect("a process");
    let k = tb.control(&[(e, ANY)], w1);
    tb.def(w0, &[], Exit::Wait(k));
    tb.def(w1, &[], Exit::End);
    let [q0] = tb.segments(Region::Active);
    tb.body(q0, &[Interrupt(Who::Initial(process), None)], Exit::End);
    tb.design.nodes[q0.0 as usize].may_end = true;
    tb.run(&mut Fifo);
}

/// Records every choice it is offered and takes the oldest.
struct Record(Vec<Vec<Candidate>>);

impl Choose for Record {
    fn pick(&mut self, n: usize, candidate: &dyn Fn(usize) -> Candidate) -> usize {
        self.0.push((0..n).map(candidate).collect());
        0
    }
}

/// The chooser sees each candidate's node and instance, and whether an
/// interrupt has left it stale.
#[test]
fn the_chooser_sees_candidates_and_their_staleness() {
    let mut tb = Tb::default();
    let e = tb.event();
    let [w0, w1] = tb.segments(Region::Active);
    let process = tb.design.nodes[w0.0 as usize].process.expect("a process");
    let k = tb.control(&[(e, ANY)], w1);
    tb.def(w0, &[], Exit::Wait(k));
    tb.def(w1, &[Log("woken")], Exit::End);
    let after = tb.logger("after");
    let [q0, q1] = tb.segments(Region::Active);
    tb.def(q0, &[Sched(q1, 1, Region::Active, None)], Exit::Yield);
    // Wakes w, then ends it: its resume event stays queued, stale.
    tb.def(
        q1,
        &[
            Trigger(e),
            Interrupt(Who::Initial(process), None),
            Sched(after, 0, Region::Active, None),
        ],
        Exit::End,
    );
    let mut record = Record(Vec::new());
    let run = tb.run(&mut record);
    assert_eq!(run.compute.log, ["after"]);
    let instance = InstanceId(u64::from(process.0));
    assert!(record.0.contains(&vec![
        Candidate {
            node: w1,
            instance: Some(instance),
            live: false,
        },
        Candidate {
            node: after,
            instance: None,
            live: true,
        },
    ]));
}

#[test]
#[should_panic(expected = "of no process")]
fn a_spawn_target_of_no_process_is_malformed() {
    let mut tb = Tb::default();
    let n = tb.logger("no process");
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[Spawn(n)], Exit::End);
    tb.run(&mut Fifo);
}

/// Every report carries ANY, so a declared event without it is one no run
/// could report.
#[test]
#[should_panic(expected = "without ANY")]
fn a_declared_event_without_any_is_malformed() {
    let mut tb = Tb::default();
    let e = tb.event();
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[], Exit::End);
    tb.design.nodes[p0.0 as usize]
        .may_events
        .push((e, EdgeSet::POS));
    tb.run(&mut Fifo);
}

/// 9.3.2: each `fork ... join_none` reached starts its processes, so a run
/// that reaches it twice starts two instances; it declares the target `Many`.
#[test]
fn a_many_target_starts_an_instance_per_spawn() {
    let mut tb = Tb::default();
    let [c0] = tb.template(Region::Active);
    tb.def(c0, &[Log("child")], Exit::End);
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[Spawn(c0), Spawn(c0)], Exit::End);
    let run = tb.run(&mut Fifo);
    assert_eq!(run.compute.log, ["child", "child"]);
}

fn spawn_twice(declared: Spawns) {
    let mut tb = Tb::default();
    let [c0] = tb.template(Region::Active);
    tb.def(c0, &[], Exit::End);
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[Spawn(c0)], Exit::End);
    tb.design.nodes[p0.0 as usize].may_spawn[0].1 = declared;
    tb.body(p0, &[Spawn(c0), Spawn(c0)], Exit::End);
    tb.run(&mut Fifo);
}

#[test]
#[should_panic(expected = "twice, declared Once")]
fn a_once_target_spawned_twice_panics() {
    spawn_twice(Spawns::Once);
}

#[test]
#[should_panic(expected = "twice, declared Always")]
fn an_always_target_spawned_twice_panics() {
    spawn_twice(Spawns::Always);
}

/// A run declared to spawn at a target always must, as a run must stay within
/// its facts.
#[test]
#[should_panic(expected = "did not spawn")]
fn an_always_target_not_spawned_panics() {
    let mut tb = Tb::default();
    let [c0] = tb.template(Region::Active);
    tb.def(c0, &[], Exit::End);
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[Spawn(c0)], Exit::End);
    tb.body(p0, &[], Exit::End);
    tb.run(&mut Fifo);
}

/// 20.2: `$finish` ends simulation where it runs, so a run that finishes
/// before its fork spawns nothing, even at a target it always spawns at.
#[test]
fn a_finish_before_an_always_spawn_ends_the_run() {
    let mut tb = Tb::default();
    let [c0] = tb.template(Region::Active);
    tb.def(c0, &[Log("child")], Exit::End);
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[Finish, Spawn(c0)], Exit::End);
    let run = tb.run(&mut Fifo);
    assert!(run.compute.log.is_empty());
    assert_eq!(run.result, Ok(End::Finish));
}

#[test]
#[should_panic(expected = "lists spawn target")]
fn a_spawn_target_listed_twice_is_malformed() {
    let mut tb = Tb::default();
    let [c0] = tb.template(Region::Active);
    tb.def(c0, &[], Exit::End);
    let [p0] = tb.segments(Region::Active);
    tb.def(p0, &[Spawn(c0)], Exit::End);
    tb.design.nodes[p0.0 as usize]
        .may_spawn
        .push((c0, Spawns::Many));
    tb.run(&mut Fifo);
}

/// 9.2.3: a final procedure's statements are those allowed in a function, and
/// 13.4.4 makes `fork ... join_none` there an error.
#[test]
#[should_panic(expected = "may spawn")]
fn a_final_procedure_that_spawns_is_malformed() {
    let mut tb = Tb::default();
    let [c0] = tb.template(Region::Active);
    tb.def(c0, &[], Exit::End);
    let f = tb.node();
    tb.def(f, &[Spawn(c0)], Exit::End);
    tb.design.finals.push(f);
    tb.run(&mut Fifo);
}

/// A process resumes in its own region or, from `#0`, in the inactive region
/// of its set (4.4.2.2, 4.4.2.3, 4.4.2.6, 4.4.2.7). No other region holds a
/// process.
#[test]
fn a_process_continues_only_in_its_region_or_its_inactive_one() {
    use Region::*;
    let all = [
        Preponed,
        PreActive,
        Active,
        Inactive,
        PreNba,
        Nba,
        PostNba,
        PreObserved,
        Observed,
        PostObserved,
        Reactive,
        ReInactive,
        PreReNba,
        ReNba,
        PostReNba,
        PrePostponed,
        Postponed,
    ];
    for (home, inactive) in [(Active, Inactive), (Reactive, ReInactive)] {
        for region in all {
            let mut tb = Tb::default();
            let [p0, p1] = tb.segments(home);
            tb.def(p0, &[Sched(p1, 1, region, None)], Exit::Yield);
            tb.def(p1, &[], Exit::End);
            let valid = std::panic::catch_unwind(|| tb.design.validate()).is_ok();
            assert_eq!(
                valid,
                region == home || region == inactive,
                "{home:?} {region:?}"
            );
        }
    }
}
