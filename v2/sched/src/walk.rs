// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The walk of one pass: every node that can run in it, in an order where
//! only a loop's members can make an earlier item pending, so the region is
//! empty when the walk ends unless a loop left an event.
//!
//! A pass runs the events pending at its start, and whatever those make
//! pending in the same region of the same slot of the same timeline: a wake
//! of a process resuming there, a [`Delay::Zero`] schedule into it, a spawn or
//! a move. A [`Delay::Dynamic`] value stays in the timeline only where a fixed
//! site of the same node admits it ([`crate::lands`]): a 0 then comes with a
//! `Zero` site, already an edge, and any other value is later or starts
//! another timeline. These edges are a subset of the plan's, so plan rank is
//! a topological order of them, and a component that is not cyclic runs once.
//!
//! The items of what a component dominates directly follow it, so code can put
//! them under one test; the IR promises only that the order is complete.
//! They follow the dominator tree restricted to the pass: a component's
//! parent is its nearest dominating component with a node in the pass (a
//! plan component may hold an event's kind vertex, so one whose nodes do not
//! run can still dominate what runs), and its subtree directly follows it.
//! That order is topological too. For an edge A→B between
//! components, let X be their lowest common ancestor. X is not B: B would
//! dominate A, and with A→B the two would be one component. If X is A, A
//! comes before its subtree. Otherwise A and B lie under siblings Sa and Sb;
//! Sb does not dominate A, or A would lie under it, so the edge enters Sb's
//! component from outside, and rank(Sa) ≤ rank(A) < rank(Sb). Siblings go by
//! rank.

use std::collections::{BTreeMap, BTreeSet};

use sched_model::{ControlId, Delay, Design, NodeId, Region};

use crate::ir::{Cell, CellId, Item, Walk, WalkId};
use crate::plan::{Dominator, Plan};

/// What a pass starts with.
pub(crate) struct Start<'a> {
    /// The region the pass runs in.
    pub(crate) region: Region,
    /// Nodes whose cells may hold an event at the start. Each was made
    /// pending outside the pass, so a root of the plan reaches it directly and
    /// no component dominates it.
    pub(crate) entries: &'a [NodeId],
    /// Nodes that may be in the log the pass promoted, if it promoted one;
    /// made pending outside the pass too.
    pub(crate) log: Option<&'a [NodeId]>,
    /// Whether an instance may be waiting at a control at the start, or once
    /// the log has run.
    pub(crate) waiting: &'a dyn Fn(ControlId) -> bool,
}

/// The nodes a run of `n` in `region` can make pending in the same pass, if
/// instances may wait at the controls `waiting` accepts.
fn targets(
    design: &Design,
    plan: &Plan,
    n: NodeId,
    region: Region,
    waiting: &dyn Fn(ControlId) -> bool,
    out: &mut Vec<NodeId>,
) {
    let facts = &design.nodes[n.0 as usize];
    let resumes_in = |m: NodeId| {
        design.nodes[m.0 as usize]
            .process
            .map(|p| design.process_regions[p.0 as usize])
    };
    for &(e, kinds) in &facts.may_events {
        for w in plan.wakes(e) {
            if w.accepts.intersects(kinds)
                && design.process_regions[w.process.0 as usize] == region
                && waiting(w.control)
            {
                out.push(plan.node[w.resume as usize]);
            }
        }
    }
    for &(m, r, d) in &facts.may_schedule {
        if r == region && d == Delay::Zero {
            out.push(m);
        }
    }
    let spawns = facts.may_spawn.iter().map(|&(m, _)| m);
    for m in spawns.chain(facts.may_interrupt.iter().copied()) {
        if resumes_in(m) == Some(region) {
            out.push(m);
        }
    }
}

/// Builds the walk of a pass, adding its walks to `walks` and taking cells
/// from `cell`.
pub(crate) fn build(
    design: &Design,
    plan: &Plan,
    start: &Start<'_>,
    settle: u32,
    cell: &mut dyn FnMut(Cell) -> CellId,
    walks: &mut Vec<Walk>,
) -> WalkId {
    let region = start.region;
    for &n in start.entries.iter().chain(start.log.into_iter().flatten()) {
        assert!(
            !matches!(plan.dominator(n), Some(Dominator::Component(_))),
            "{n:?} enters a pass but only another node can make it pending"
        );
    }
    // The nodes that can run, and the controls instances may wait at, as one
    // fixpoint: a run may wait at a control a later run of the pass wakes.
    let mut nodes: BTreeSet<NodeId> = start.entries.iter().copied().collect();
    let mut waits: BTreeSet<ControlId> = BTreeSet::new();
    let mut out = Vec::new();
    loop {
        let waiting = |k: ControlId| (start.waiting)(k) || waits.contains(&k);
        let mut grown = false;
        let mut work: Vec<NodeId> = nodes
            .iter()
            .copied()
            .chain(start.log.into_iter().flatten().copied())
            .collect();
        while let Some(n) = work.pop() {
            out.clear();
            targets(design, plan, n, region, &waiting, &mut out);
            for &m in &out {
                if nodes.insert(m) {
                    work.push(m);
                }
            }
        }
        for &n in &nodes {
            for &k in &design.nodes[n.0 as usize].may_wait {
                grown |= !(start.waiting)(k) && waits.insert(k);
            }
        }
        if !grown {
            break;
        }
    }

    // Components of the pass, by their first rank, with their members.
    let mut members: BTreeMap<u32, Vec<NodeId>> = BTreeMap::new();
    for &n in &nodes {
        members
            .entry(plan.component[n.0 as usize])
            .or_default()
            .push(n);
    }
    for m in members.values_mut() {
        m.sort_by_key(|n| plan.rank[n.0 as usize]);
    }
    // The dominator tree restricted to the pass.
    let mut children: BTreeMap<Option<u32>, Vec<u32>> = BTreeMap::new();
    for &c in members.keys() {
        let mut parent = plan.components[c as usize].dominator;
        let parent = loop {
            match parent {
                Some(Dominator::Component(d)) if members.contains_key(&d) => break Some(d),
                Some(Dominator::Component(d)) => parent = plan.components[d as usize].dominator,
                _ => break None,
            }
        };
        children.entry(parent).or_default().push(c);
    }
    for list in children.values_mut() {
        list.sort_by_key(|&c| plan.components[c as usize].ranks.start);
    }

    let mut b = Builder {
        plan,
        region,
        settle,
        members: &members,
        children: &children,
        cell,
        walks,
    };
    let mut top = Vec::new();
    if start.log.is_some() {
        top.push(Item::Log((b.cell)(Cell {
            delta: 0,
            region,
            node: None,
        })));
    }
    b.emit(None, &mut top);
    b.push(top)
}

struct Builder<'a, 'c> {
    plan: &'a Plan,
    region: Region,
    settle: u32,
    members: &'a BTreeMap<u32, Vec<NodeId>>,
    children: &'a BTreeMap<Option<u32>, Vec<u32>>,
    cell: &'c mut dyn FnMut(Cell) -> CellId,
    walks: &'c mut Vec<Walk>,
}

impl Builder<'_, '_> {
    fn push(&mut self, walk: Walk) -> WalkId {
        self.walks.push(walk);
        WalkId(self.walks.len() as u32 - 1)
    }

    fn cells(&mut self, c: u32) -> Vec<CellId> {
        let region = self.region;
        self.members[&c]
            .iter()
            .map(|&n| {
                (self.cell)(Cell {
                    delta: 0,
                    region,
                    node: Some(n),
                })
            })
            .collect()
    }

    /// Emits the components whose restricted dominator is `parent`, each
    /// followed by the subtrees of those it dominates.
    fn emit(&mut self, parent: Option<u32>, out: &mut Walk) {
        let Some(list) = self.children.get(&parent) else {
            return;
        };
        for &c in list {
            let cells = self.cells(c);
            let runs: Walk = cells.iter().map(|&cell| Item::Run(cell)).collect();
            if self.plan.components[c as usize].cyclic {
                let walk = self.push(runs);
                out.push(Item::Loop {
                    walk,
                    settle: self.settle,
                });
            } else {
                out.extend(runs);
            }
            self.emit(Some(c), out);
        }
    }
}

#[cfg(test)]
mod tests {
    use std::collections::HashMap;
    use std::num::NonZeroU64;

    use sched_model::{EdgeSet, EventControl, EventId, Few, Node, ProcessId, Spawns};

    use super::*;

    /// SplitMix64.
    struct Rng(u64);

    impl Rng {
        fn below(&mut self, n: u64) -> u64 {
            self.0 = self.0.wrapping_add(0x9e37_79b9_7f4a_7c15);
            let mut z = self.0;
            z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
            z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
            (z ^ (z >> 31)) % n
        }
    }

    /// A random valid design of processes and no-process nodes, with
    /// writes, waits, zero and constant schedules, spawns and moves.
    fn design(rng: &mut Rng) -> Design {
        let mut d = Design::default();
        let templates = 1 + rng.below(5) as usize;
        for _ in 0..templates {
            let region = [Region::Active, Region::Reactive][rng.below(2) as usize];
            d.process_regions.push(region);
        }
        let nodes = 2 + rng.below(14) as usize;
        for i in 0..nodes {
            let process =
                (i < 2 * templates || rng.below(3) > 0).then(|| ProcessId((i % templates) as u32));
            d.nodes.push(Node {
                process,
                ..Node::default()
            });
        }
        for p in 0..templates {
            if let Some(n) = d
                .nodes
                .iter()
                .position(|n| n.process == Some(ProcessId(p as u32)))
            {
                d.initial.push(NodeId(n as u32));
            }
        }
        let events = 1 + rng.below(4) as u32;
        let procs: Vec<usize> = (0..nodes)
            .filter(|&n| d.nodes[n].process.is_some())
            .collect();
        for _ in 0..rng.below(6) {
            let resume = procs[rng.below(procs.len() as u64) as usize];
            let kind = [EdgeSet::ANY, EdgeSet::POS, EdgeSet::NEG][rng.below(3) as usize];
            d.controls.push(EventControl {
                events: Few::from_slice(&[(EventId(rng.below(u64::from(events)) as u32), kind)]),
                resume: NodeId(resume as u32),
            });
        }
        for n in 0..nodes {
            let me = d.nodes[n].process;
            let same: Vec<usize> = (0..nodes)
                .filter(|&m| d.nodes[m].process.is_none() || d.nodes[m].process == me)
                .collect();
            for _ in 0..rng.below(3) {
                let e = EventId(rng.below(u64::from(events)) as u32);
                d.nodes[n].may_events.push((e, EdgeSet::ALL));
            }
            for _ in 0..rng.below(3) {
                let m = same[rng.below(same.len() as u64) as usize];
                let region = match d.nodes[m].process {
                    Some(p) => d.process_regions[p.0 as usize],
                    None => [Region::Active, Region::Reactive, Region::Nba][rng.below(3) as usize],
                };
                let delay = match rng.below(3) {
                    0 => Delay::Zero,
                    1 => Delay::Const(NonZeroU64::new(1).expect("positive")),
                    _ => Delay::Dynamic,
                };
                d.nodes[n]
                    .may_schedule
                    .push((NodeId(m as u32), region, delay));
            }
            if rng.below(4) == 0 {
                let m = procs[rng.below(procs.len() as u64) as usize];
                d.nodes[n].may_spawn.push((NodeId(m as u32), Spawns::Once));
            }
            if rng.below(5) == 0 {
                let m = procs[rng.below(procs.len() as u64) as usize];
                d.nodes[n].may_interrupt.push(NodeId(m as u32));
            }
            if me.is_some() {
                for (k, c) in d.controls.iter().enumerate() {
                    if d.nodes[c.resume.0 as usize].process == me && rng.below(2) == 0 {
                        d.nodes[n].may_wait.push(ControlId(k as u32));
                    }
                }
            }
        }
        d.validate();
        d
    }

    /// Each run item's cell, in walk order, and each loop's cells.
    fn flatten(walks: &[Walk], w: WalkId, out: &mut Vec<CellId>, loops: &mut Vec<Vec<CellId>>) {
        for item in &walks[w.0 as usize] {
            match *item {
                Item::Run(c) | Item::Log(c) => out.push(c),
                Item::Loop { walk, settle } => {
                    assert!(settle >= 1);
                    let before = out.len();
                    flatten(walks, walk, out, loops);
                    loops.push(out[before..].to_vec());
                }
            }
        }
    }

    /// Whether `n` can be pending in `region` when a pass of it starts: a
    /// root of the plan reaches it, as a node of a template resuming there or
    /// a target of a schedule that runs from there.
    fn may_enter(d: &Design, plan: &Plan, n: NodeId, region: Region) -> bool {
        let resumes = d.nodes[n.0 as usize]
            .process
            .is_some_and(|p| d.process_regions[p.0 as usize] == region);
        let scheduled = d.nodes.iter().any(|m| {
            m.may_schedule
                .iter()
                .any(|&(t, r, _)| t == n && r.runs_in() == region)
        });
        let from_root = matches!(
            plan.dominator(n),
            Some(Dominator::Root(_) | Dominator::Entry)
        );
        (resumes || scheduled) && from_root
    }

    #[test]
    fn walks_are_complete_ordered_and_nested_by_dominators() {
        let mut rng = Rng(7);
        for _ in 0..500 {
            let d = design(&mut rng);
            let plan = Plan::new(&d);
            let region = [Region::Active, Region::Reactive][rng.below(2) as usize];
            let entries: Vec<NodeId> = (0..d.nodes.len() as u32)
                .map(NodeId)
                .filter(|&n| may_enter(&d, &plan, n, region) && rng.below(3) == 0)
                .collect();
            let mut cells: Vec<Cell> = Vec::new();
            let mut index: HashMap<Cell, CellId> = HashMap::new();
            let mut cell = |c: Cell| {
                *index.entry(c).or_insert_with(|| {
                    cells.push(c);
                    CellId(cells.len() as u32 - 1)
                })
            };
            let mut walks = Vec::new();
            // Instances wait at some controls only: a dominating loop whose
            // own nodes are not woken must not hide what it dominates.
            let waiting: Vec<bool> = d.controls.iter().map(|_| rng.below(2) == 0).collect();
            let start = Start {
                region,
                entries: &entries,
                log: None,
                waiting: &|k| waiting[k.0 as usize],
            };
            let built = build(&d, &plan, &start, 2, &mut cell, &mut walks);
            let mut flat = Vec::new();
            let mut loops = Vec::new();
            flatten(&walks, built, &mut flat, &mut loops);
            let node_of = |c: CellId| cells[c.0 as usize].node.expect("a node's cell");
            let pos: HashMap<NodeId, usize> = flat
                .iter()
                .enumerate()
                .map(|(i, &c)| (node_of(c), i))
                .collect();
            // The controls instances may wait at during the pass: those at
            // its start, and those its nodes may wait at.
            let waits: BTreeSet<ControlId> = pos
                .keys()
                .flat_map(|n| d.nodes[n.0 as usize].may_wait.iter().copied())
                .collect();
            let during = |k: ControlId| waiting[k.0 as usize] || waits.contains(&k);
            // Complete: one item per node that can run, every entry among
            // them, and closed under the pass's edges.
            assert_eq!(pos.len(), flat.len(), "a node has two items");
            assert!(entries.iter().all(|n| pos.contains_key(n)));
            let mut out = Vec::new();
            for &n in pos.keys() {
                out.clear();
                targets(&d, &plan, n, region, &during, &mut out);
                for &m in &out {
                    let comp = |x: NodeId| plan.component[x.0 as usize];
                    // Ordered: an edge goes forward, or stays in one loop.
                    if comp(n) == comp(m) {
                        assert!(plan.components[comp(n) as usize].cyclic);
                        let cell_of = |x: NodeId| flat[pos[&x]];
                        assert!(
                            loops
                                .iter()
                                .any(|l| l.contains(&cell_of(n)) && l.contains(&cell_of(m)))
                        );
                    } else {
                        assert!(pos[&n] < pos[&m], "edge {n:?} -> {m:?} goes back");
                    }
                }
            }
            // Nested: what a component dominates directly follows its own
            // items, with nothing else in between.
            let comp_at = |i: usize| plan.component[node_of(flat[i]).0 as usize];
            let dominates = |a: u32, mut b: u32| {
                while let Some(Dominator::Component(up)) = plan.components[b as usize].dominator {
                    if up == a {
                        return true;
                    }
                    b = up;
                }
                false
            };
            for i in 0..flat.len() {
                let c = comp_at(i);
                if i + 1 < flat.len() && comp_at(i + 1) == c {
                    continue;
                }
                let under: Vec<usize> = (0..flat.len())
                    .filter(|&j| dominates(c, comp_at(j)))
                    .collect();
                let expected: Vec<usize> = (i + 1..i + 1 + under.len()).collect();
                assert_eq!(under, expected, "{c}'s subtree does not follow it");
            }
        }
    }
}
