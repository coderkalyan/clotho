// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The plan: ranks, components and dominators. Expected dominators follow
//! from the definition (every way of making a node pending goes through its
//! dominator) applied by hand to each design.

use std::num::NonZeroU64;

use sched::{Dominator, Plan, Root};
use sched_model::{
    ControlId, Delay, Design, EdgeSet, EventControl, EventId, Few, Node, NodeId, ProcessId, Region,
    Spawns,
};

const ANY: EdgeSet = EdgeSet::ANY;
const ALL: EdgeSet = EdgeSet::ALL;

fn after(d: u64) -> Delay {
    Delay::Const(NonZeroU64::new(d).expect("positive"))
}

#[derive(Default)]
struct B {
    d: Design,
    events: u32,
}

impl B {
    fn event(&mut self) -> EventId {
        self.events += 1;
        EventId(self.events - 1)
    }

    fn node(&mut self, process: Option<ProcessId>) -> NodeId {
        self.d.nodes.push(Node {
            process,
            ..Node::default()
        });
        NodeId(self.d.nodes.len() as u32 - 1)
    }

    /// A new process in `region` and its first node.
    fn process(&mut self, region: Region) -> (ProcessId, NodeId) {
        self.d.process_regions.push(region);
        let p = ProcessId(self.d.process_regions.len() as u32 - 1);
        let n = self.node(Some(p));
        self.d.initial.push(n);
        (p, n)
    }

    /// A template with no initial node, in `region`, and its first node.
    fn template(&mut self, region: Region) -> (ProcessId, NodeId) {
        self.d.process_regions.push(region);
        let p = ProcessId(self.d.process_regions.len() as u32 - 1);
        (p, self.node(Some(p)))
    }

    fn writes(&mut self, n: NodeId, e: EventId, kinds: EdgeSet) {
        self.d.nodes[n.0 as usize].may_events.push((e, kinds));
    }

    fn schedules(&mut self, n: NodeId, target: NodeId, region: Region, delay: Delay) {
        self.d.nodes[n.0 as usize]
            .may_schedule
            .push((target, region, delay));
    }

    /// `n` may end waiting on `events`, resuming at `resume`.
    fn waits(&mut self, n: NodeId, events: &[(EventId, EdgeSet)], resume: NodeId) -> ControlId {
        self.d.controls.push(EventControl {
            events: Few::from_slice(events),
            resume,
        });
        let k = ControlId(self.d.controls.len() as u32 - 1);
        self.d.nodes[n.0 as usize].may_wait.push(k);
        k
    }

    /// `always @(events) <writes>` in `region`: a first node that only waits,
    /// and the body, which writes and waits again. Returns the body.
    fn always(
        &mut self,
        region: Region,
        events: &[(EventId, EdgeSet)],
        writes: &[EventId],
    ) -> NodeId {
        let (p, start) = self.process(region);
        let body = self.node(Some(p));
        let k = self.waits(start, events, body);
        self.d.nodes[body.0 as usize].may_wait.push(k);
        for &e in writes {
            self.writes(body, e, ALL);
        }
        body
    }

    /// `initial begin #5; forever begin e = ~e; #5; end end`. Returns the
    /// loop node.
    fn clock(&mut self, e: EventId) -> NodeId {
        let (p, start) = self.process(Region::Active);
        let tick = self.node(Some(p));
        self.schedules(start, tick, Region::Active, after(5));
        self.writes(tick, e, ALL);
        self.schedules(tick, tick, Region::Active, after(5));
        tick
    }

    fn plan(&self) -> Plan {
        self.d.validate();
        Plan::new(&self.d)
    }
}

/// The dominator `n` should have when `m` dominates it.
fn under(plan: &Plan, m: NodeId) -> Option<Dominator> {
    Some(Dominator::Component(plan.component[m.0 as usize]))
}

#[test]
fn producers_rank_before_consumers() {
    let mut b = B::default();
    let (e0, e1, e2, e3) = (b.event(), b.event(), b.event(), b.event());
    // Declared out of order: c, d, b, a; a -> b -> c, and d after both.
    let c = b.always(Region::Active, &[(e1, ANY)], &[]);
    let d = b.always(Region::Active, &[(e0, ANY), (e1, ANY)], &[]);
    let bb = b.always(Region::Active, &[(e0, ANY)], &[e1]);
    let a = b.always(Region::Active, &[(e3, ANY)], &[e0]);
    let _ = e2;
    let r = b.plan().rank;
    let at = |n: NodeId| r[n.0 as usize];
    assert!(at(a) < at(bb) && at(bb) < at(c), "{r:?}");
    assert!(at(a) < at(d) && at(bb) < at(d), "{r:?}");
}

#[test]
fn a_loop_is_one_component_between_its_neighbours() {
    let mut b = B::default();
    let (u, x, y, input) = (b.event(), b.event(), b.event(), b.event());
    let (_, source) = b.process(Region::Active);
    b.writes(source, input, ALL);
    let v = b.always(Region::Active, &[(y, ANY)], &[]);
    let pu = b.always(Region::Active, &[(input, ANY)], &[u]);
    let px = b.always(Region::Active, &[(u, ANY), (y, ANY)], &[x]);
    let py = b.always(Region::Active, &[(x, ANY)], &[y]);
    let plan = b.plan();
    let comp = |n: NodeId| plan.component[n.0 as usize];
    assert_eq!(comp(px), comp(py));
    let ranks = &plan.components[comp(px) as usize].ranks;
    assert_eq!(ranks.len(), 2);
    assert!(plan.rank[pu.0 as usize] < ranks.start);
    assert!(ranks.end <= plan.rank[v.0 as usize]);
    // u is the loop's one way in; the loop is v's.
    assert_eq!(plan.dominator(px), under(&plan, pu));
    assert_eq!(plan.dominator(v), under(&plan, px));
    let cyclic = |n: NodeId| plan.components[comp(n) as usize].cyclic;
    assert!(cyclic(px));
    assert!(!cyclic(pu) && !cyclic(v));
}

/// A node is a loop by itself when it may make itself pending in the pass it
/// runs in, and not when that is a later pass.
#[test]
fn a_node_that_may_schedule_itself_in_its_pass_is_cyclic() {
    let mut b = B::default();
    let clk = b.event();
    let tick = b.clock(clk);
    let (_, again) = b.process(Region::Active);
    b.schedules(again, again, Region::Active, Delay::Zero);
    let (_, inactive) = b.process(Region::Active);
    b.schedules(inactive, inactive, Region::Inactive, Delay::Zero);
    let plan = b.plan();
    let cyclic = |n: NodeId| plan.components[plan.component[n.0 as usize] as usize].cyclic;
    assert!(cyclic(again));
    assert!(!cyclic(tick));
    // `#0` puts it in Inactive, which 4.5 moves into Active only once Active
    // is empty: a later pass.
    assert!(!cyclic(inactive));
}

/// A writer of posedges only cannot wake a negedge waiter, so the waiter
/// ranks before it when the waiter feeds the writer. Merging the kinds would
/// make the two one component.
#[test]
fn unaccepted_kinds_add_no_order() {
    let mut b = B::default();
    let (e, f) = (b.event(), b.event());
    let n = b.always(Region::Active, &[(e, EdgeSet::NEG)], &[f]);
    let w = b.always(Region::Active, &[(f, ANY)], &[]);
    b.writes(w, e, ANY | EdgeSet::POS);
    let plan = b.plan();
    assert_ne!(plan.component[n.0 as usize], plan.component[w.0 as usize]);
    assert!(plan.rank[n.0 as usize] < plan.rank[w.0 as usize]);
}

/// Tarjan runs on an explicit stack: a chain far deeper than a test thread's
/// stack plans, in order.
#[test]
fn a_deep_chain_plans_in_order() {
    let mut b = B::default();
    let events: Vec<EventId> = (0..=100_000).map(|_| b.event()).collect();
    let bodies: Vec<NodeId> = events
        .windows(2)
        .map(|w| b.always(Region::Active, &[(w[0], ANY)], &[w[1]]))
        .collect();
    let plan = b.plan();
    assert!(
        bodies
            .windows(2)
            .all(|w| plan.rank[w[0].0 as usize] < plan.rank[w[1].0 as usize])
    );
}

/// Nothing may produce a posedge on clk, so the flop's body can never run.
#[test]
fn a_wait_nothing_triggers_is_unreachable() {
    let mut b = B::default();
    let (clk, q) = (b.event(), b.event());
    let flop = b.always(Region::Active, &[(clk, EdgeSet::POS)], &[q]);
    let plan = b.plan();
    assert_eq!(plan.dominator(flop), None);
    let start = b.d.initial[0];
    assert_eq!(
        plan.dominator(start),
        Some(Dominator::Root(Root::Start(Region::Active)))
    );
}

/// A clock generator, a flop and a combinational cone:
///
/// ```text
/// initial begin #5; forever begin clk = ~clk; #5; end end
/// always @(posedge clk) q <= d;
/// always @(q) a = ~q;  always @(a) b2 = a;  always @(b2) d = b2;
/// always @(q or d) obs = ...;
/// ```
///
/// The loop of the generator is only reached through its delays; the flop
/// only through the generator's posedges; the NBA update only through the
/// NBA region; the cone and `obs` only through the update.
#[test]
fn a_clock_generator_dominates_its_design() {
    let mut b = B::default();
    let (clk, q, a, b2, d) = (b.event(), b.event(), b.event(), b.event(), b.event());
    let tick = b.clock(clk);
    let flop = b.always(Region::Active, &[(clk, EdgeSet::POS)], &[]);
    let update = b.node(None);
    b.writes(update, q, ALL);
    b.schedules(flop, update, Region::Nba, Delay::Zero);
    let pa = b.always(Region::Active, &[(q, ANY)], &[a]);
    let pb = b.always(Region::Active, &[(a, ANY)], &[b2]);
    let pd = b.always(Region::Active, &[(b2, ANY)], &[d]);
    let obs = b.always(Region::Active, &[(q, ANY), (d, ANY)], &[]);
    let plan = b.plan();
    assert_eq!(
        plan.dominator(tick),
        Some(Dominator::Root(Root::Later(Region::Active)))
    );
    assert_eq!(plan.dominator(flop), under(&plan, tick));
    assert_eq!(
        plan.dominator(update),
        Some(Dominator::Root(Root::Region(Region::Nba)))
    );
    assert_eq!(plan.dominator(pa), under(&plan, update));
    assert_eq!(plan.dominator(pb), under(&plan, pa));
    assert_eq!(plan.dominator(pd), under(&plan, pb));
    assert_eq!(plan.dominator(obs), under(&plan, update));
}

/// A stimulus process waiting at several event controls is placed like any
/// other: each resume point under the writer of what it waits on.
///
/// ```text
/// initial forever begin @(posedge clk) in = ...; @(negedge clk); end
/// ```
#[test]
fn stimulus_resume_points_are_placed_under_the_clock() {
    let mut b = B::default();
    let (clk, input) = (b.event(), b.event());
    let tick = b.clock(clk);
    let (p, s0) = b.process(Region::Active);
    let s1 = b.node(Some(p));
    let s2 = b.node(Some(p));
    let k_pos = b.waits(s0, &[(clk, EdgeSet::POS)], s1);
    b.writes(s1, input, ALL);
    b.waits(s1, &[(clk, EdgeSet::NEG)], s2);
    b.d.nodes[s2.0 as usize].may_wait.push(k_pos);
    let plan = b.plan();
    assert_eq!(plan.dominator(s1), under(&plan, tick));
    assert_eq!(plan.dominator(s2), under(&plan, tick));
}

/// A program process woken by a module process runs in a Reactive pass, which
/// starts at the Reactive root.
#[test]
fn a_wake_across_region_sets_starts_at_the_region_root() {
    let mut b = B::default();
    let e = b.event();
    let (_, w) = b.process(Region::Active);
    b.writes(w, e, ALL);
    let r = b.always(Region::Reactive, &[(e, ANY)], &[]);
    let plan = b.plan();
    assert_eq!(
        plan.dominator(r),
        Some(Dominator::Root(Root::Region(Region::Reactive)))
    );
}

/// Within the reactive region set a wake is in the same pass: a program
/// process woken by another sits under it.
#[test]
fn a_wake_within_the_reactive_set_stays_in_the_pass() {
    let mut b = B::default();
    let e = b.event();
    let (_, w) = b.process(Region::Reactive);
    b.writes(w, e, ALL);
    let r = b.always(Region::Reactive, &[(e, ANY)], &[]);
    let plan = b.plan();
    assert_eq!(plan.dominator(r), under(&plan, w));
}

/// A node that runs in two region sets: u is scheduled from an Active
/// process into both Active and Reactive. When it runs from Reactive, what it
/// wakes or schedules into Active waits for a later Active pass that u does
/// not run in, so u dominates neither the waiter w nor the node t it
/// schedules: only the entry does.
#[test]
fn a_node_running_in_two_region_sets_dominates_only_its_own_pass() {
    let mut b = B::default();
    let e = b.event();
    let (_, p0) = b.process(Region::Active);
    let u = b.node(None);
    b.schedules(p0, u, Region::Active, Delay::Zero);
    b.schedules(p0, u, Region::Reactive, Delay::Zero);
    b.writes(u, e, ALL);
    let t = b.node(None);
    b.schedules(u, t, Region::Active, Delay::Zero);
    let w = b.always(Region::Active, &[(e, ANY)], &[]);
    let plan = b.plan();
    assert_eq!(plan.dominator(u), Some(Dominator::Entry));
    assert_eq!(plan.dominator(w), Some(Dominator::Entry));
    assert_eq!(plan.dominator(t), Some(Dominator::Entry));
}

/// `q <= #1 d` lands in the NBA pass of a later slot, not in that slot's
/// first pass.
#[test]
fn a_delayed_update_starts_at_its_region_in_the_later_slot() {
    let mut b = B::default();
    let q = b.event();
    let (_, p0) = b.process(Region::Active);
    let u = b.node(None);
    b.writes(u, q, ALL);
    b.schedules(p0, u, Region::Nba, after(1));
    let plan = b.plan();
    assert_eq!(
        plan.dominator(u),
        Some(Dominator::Root(Root::Later(Region::Nba)))
    );
}

/// Levels of events each written by two segments of one process: the
/// dominator of a level's kind vertex is the previous level's, down to the
/// source, and every segment is placed under the source.
#[test]
fn dominators_skip_chains_of_kind_vertices() {
    let mut b = B::default();
    let x0 = b.event();
    let (_, source) = b.process(Region::Active);
    b.writes(source, x0, ALL);
    let mut prev = x0;
    let mut segments = Vec::new();
    for _ in 0..2_000 {
        let x = b.event();
        let (p, start) = b.process(Region::Active);
        let (s1, s2) = (b.node(Some(p)), b.node(Some(p)));
        b.waits(start, &[(prev, ANY)], s1);
        b.writes(s1, x, ALL);
        b.waits(s1, &[(prev, ANY)], s2);
        b.writes(s2, x, ALL);
        let k1 = b.d.nodes[start.0 as usize].may_wait[0];
        b.d.nodes[s2.0 as usize].may_wait.push(k1);
        segments.extend([s1, s2]);
        prev = x;
    }
    let plan = b.plan();
    for s in segments {
        assert_eq!(plan.dominator(s), under(&plan, source));
    }
}

/// A long cone whose every stage also reads one global: each tap joins the
/// cone and the global only at their common writer. The nearest common
/// dominator is found in O(log depth), so this plans quickly.
#[test]
fn a_deep_cone_with_a_global_input_plans_quickly() {
    let mut b = B::default();
    let (a0, g) = (b.event(), b.event());
    let (_, source) = b.process(Region::Active);
    b.writes(source, a0, ALL);
    b.writes(source, g, ALL);
    let mut prev = a0;
    let mut taps = Vec::new();
    for _ in 0..50_000 {
        let a = b.event();
        b.always(Region::Active, &[(prev, ANY)], &[a]);
        taps.push(b.always(Region::Active, &[(a, ANY), (g, ANY)], &[]));
        prev = a;
    }
    let plan = b.plan();
    for t in taps {
        assert_eq!(plan.dominator(t), under(&plan, source));
    }
}

/// `#0` continues in the Inactive region's pass.
#[test]
fn a_zero_delay_starts_at_the_inactive_root() {
    let mut b = B::default();
    let (p, n) = b.process(Region::Active);
    let t = b.node(Some(p));
    b.schedules(n, t, Region::Inactive, Delay::Zero);
    let plan = b.plan();
    assert_eq!(
        plan.dominator(t),
        Some(Dominator::Root(Root::Region(Region::Inactive)))
    );
}

/// Final procedures run once simulation ends (9.2.3): reached from the End
/// root, not from anything that runs before.
#[test]
fn final_procedures_run_at_the_end_root() {
    let mut b = B::default();
    let e = b.event();
    b.always(Region::Active, &[(e, ANY)], &[]);
    let f = b.node(None);
    b.writes(f, e, ALL);
    b.d.finals.push(f);
    let plan = b.plan();
    assert_eq!(plan.dominator(f), Some(Dominator::Root(Root::End)));
}

/// `#(d)` may land in this pass or in a later slot, so nothing below the
/// entry dominates its continuation.
#[test]
fn a_dynamic_delay_joins_the_pass_and_the_slot() {
    let mut b = B::default();
    let (p, n) = b.process(Region::Active);
    let t = b.node(Some(p));
    b.schedules(n, t, Region::Active, Delay::Dynamic);
    let plan = b.plan();
    assert_eq!(plan.dominator(t), Some(Dominator::Entry));
}

/// A spawned instance is placed like any other: its first node under the
/// node that spawns it, in the same pass; a forked child's waits under the
/// writer of what it waits on.
///
/// ```text
/// always @(posedge clk) fork begin @(negedge clk); q = 1; end join_none
/// ```
#[test]
fn a_spawned_instance_is_placed_under_its_spawner() {
    let mut b = B::default();
    let (clk, q, started) = (b.event(), b.event(), b.event());
    let tick = b.clock(clk);
    let parent = b.always(Region::Active, &[(clk, EdgeSet::POS)], &[]);
    let (p, child) = b.template(Region::Active);
    let resumed = b.node(Some(p));
    b.writes(child, started, ALL);
    b.waits(child, &[(clk, EdgeSet::NEG)], resumed);
    b.writes(resumed, q, ALL);
    b.d.nodes[parent.0 as usize]
        .may_spawn
        .push((child, Spawns::Once));
    let watcher = b.always(Region::Active, &[(started, ANY)], &[]);
    let plan = b.plan();
    assert_eq!(plan.dominator(child), under(&plan, parent));
    assert_eq!(plan.dominator(resumed), under(&plan, tick));
    assert_eq!(plan.dominator(watcher), under(&plan, child));
}

/// A program child spawned from a module process starts in a Reactive pass,
/// and what it writes wakes module processes in a later Active pass; an
/// instance moved by an interrupt continues under the interrupter, in its
/// pass.
#[test]
fn spawns_and_interrupts_start_where_their_targets_resume() {
    let mut b = B::default();
    let (x, y) = (b.event(), b.event());
    let (_, p0) = b.process(Region::Active);
    let (_, program_child) = b.template(Region::Reactive);
    b.writes(program_child, x, ALL);
    b.d.nodes[p0.0 as usize]
        .may_spawn
        .push((program_child, Spawns::Once));
    let on_x = b.always(Region::Active, &[(x, ANY)], &[]);
    let (q, _) = b.process(Region::Active);
    let after = b.node(Some(q));
    b.writes(after, y, ALL);
    let (_, killer) = b.process(Region::Active);
    b.d.nodes[killer.0 as usize].may_interrupt.push(after);
    let on_y = b.always(Region::Active, &[(y, ANY)], &[]);
    let plan = b.plan();
    assert_eq!(
        plan.dominator(program_child),
        Some(Dominator::Root(Root::Region(Region::Reactive)))
    );
    assert_eq!(
        plan.dominator(on_x),
        Some(Dominator::Root(Root::Region(Region::Active)))
    );
    assert_eq!(plan.dominator(after), under(&plan, killer));
    assert_eq!(plan.dominator(on_y), under(&plan, after));
}
