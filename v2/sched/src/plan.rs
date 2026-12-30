// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Where each node of a design can be placed in a static schedule, computed
//! from the design's facts alone.
//!
//! The graph's vertices are the nodes, one vertex per (event, kind, process
//! region), and one root per way a pass of the 4.5 algorithm starts: the start
//! of simulation, the start of a time slot, the start of each region's pass,
//! and the end of simulation, where the final procedures run (9.2.3). An edge
//! says that running its source can make its target pending in the same pass:
//!
//! - a node that may report kind k of event e, while running in process region
//!   P, reaches (e, k, P), which reaches the resume node of every event control
//!   of a process in P that accepts k on e;
//! - a node reaches what it may schedule with delay 0 into the region it runs
//!   in, and what it may spawn or move an instance to when that node's
//!   template resumes there.
//!
//! Anything that crosses a boundary starts a new pass, so it is an edge from
//! that pass's root instead. Each root is one pass: the region's pass at time
//! 0 for the processes' first nodes ([`Root::Start`]), the region's pass in a
//! later slot for a schedule with a positive delay ([`Root::Later`]), the
//! region's next pass in the current slot for a schedule or wake into it from
//! a node running elsewhere ([`Root::Region`]), and the end of simulation for
//! the final procedures ([`Root::End`]). Kind vertices keep the graph linear
//! in the facts and exact: a path through (e, k, P) needs k both reported and
//! accepted in P.
//!
//! What the plan guarantees: strongly connected components in topological
//! order, members contiguous in rank; and for each component its dominator:
//! the root, or the nearest component, that every way of making it pending
//! goes through. A node no root reaches never runs, and has no dominator.
//! Placement depends on the facts only: no
//! kind of process, delay or construct is treated as dynamic by category.

use std::ops::Range;

use sched_model::{ControlId, Delay, Design, EdgeSet, EventId, Few, NodeId, ProcessId, Region};

/// The static part of scheduling a design.
#[derive(Clone, Debug)]
pub struct Plan {
    /// Indexed by [`NodeId`]: the node's rank. Ranks follow the components'
    /// topological order, the members of one component contiguous.
    pub rank: Vec<u32>,
    /// Indexed by rank: the node.
    pub node: Vec<NodeId>,
    /// Indexed by [`NodeId`]: the node's component, an index into
    /// [`Plan::components`].
    pub component: Vec<u32>,
    /// The strongly connected components that hold nodes, in topological
    /// order: a component before every component it reaches.
    pub components: Vec<Component>,
    /// Indexed by [`EventId`]: the event controls an occurrence may end.
    wakes: Vec<Few<Wake>>,
}

/// A strongly connected component of nodes: one node, or a loop.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Component {
    /// The ranks of its nodes.
    pub ranks: Range<u32>,
    /// Its immediate dominator; `None` if no root reaches it.
    pub dominator: Option<Dominator>,
    /// Whether running a member may make a member pending again in the same
    /// pass: a loop of several nodes, or one node that may wake or schedule
    /// itself there.
    pub cyclic: bool,
}

/// What every way of making a component pending goes through.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Dominator {
    /// No single root: it is reached from several.
    Entry,
    /// A root, and nothing below it.
    Root(Root),
    /// A component, by index into [`Plan::components`].
    Component(u32),
}

/// Where a pass of the 4.5 algorithm starts.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Root {
    /// The pass of the region at time 0 that runs the first nodes of the
    /// processes resuming there.
    Start(Region),
    /// The pass of the region, in a later time slot, that runs what was
    /// scheduled into it with a positive delay.
    Later(Region),
    /// A pass of the region, in the current slot, that runs what was
    /// scheduled or woken into it from outside the pass running then.
    Region(Region),
    /// The end of simulation: the final procedures (9.2.3).
    End,
}

/// An event control waiting on an event.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Wake {
    /// The control.
    pub control: ControlId,
    /// The kinds it accepts of this event.
    pub accepts: EdgeSet,
    /// The process that waits there.
    pub process: ProcessId,
    /// The rank of the node it resumes at.
    pub resume: u32,
}

const KINDS: [EdgeSet; 3] = [EdgeSet::ANY, EdgeSet::POS, EdgeSet::NEG];

/// The regions a process resumes in.
const PROCESS_REGIONS: [Region; 2] = [Region::Active, Region::Reactive];

/// Start, Later and Region roots per region, then End.
const ROOTS: usize = 3 * Region::COUNT + 1;

/// Every region, by [`Region::index`].
const REGIONS: [Region; Region::COUNT] = [
    Region::Preponed,
    Region::PreActive,
    Region::Active,
    Region::Inactive,
    Region::PreNba,
    Region::Nba,
    Region::PostNba,
    Region::PreObserved,
    Region::Observed,
    Region::PostObserved,
    Region::Reactive,
    Region::ReInactive,
    Region::PreReNba,
    Region::ReNba,
    Region::PostReNba,
    Region::PrePostponed,
    Region::Postponed,
];

fn bit(region: Region) -> u32 {
    1 << region.index()
}

/// Vertex numbering: nodes, then kind vertices, then roots, then the entry
/// that reaches every root.
struct Layout {
    nodes: usize,
    events: usize,
}

impl Layout {
    fn kind(&self, e: EventId, k: usize, p: usize) -> u32 {
        (self.nodes + (e.0 as usize * KINDS.len() + k) * PROCESS_REGIONS.len() + p) as u32
    }

    fn roots(&self) -> usize {
        self.nodes + self.events * KINDS.len() * PROCESS_REGIONS.len()
    }

    fn root(&self, r: Root) -> u32 {
        let i = match r {
            Root::Start(region) => region.index(),
            Root::Later(region) => Region::COUNT + region.index(),
            Root::Region(region) => 2 * Region::COUNT + region.index(),
            Root::End => 3 * Region::COUNT,
        };
        (self.roots() + i) as u32
    }

    /// The root at vertex `v`, if it is one.
    fn root_at(&self, v: u32) -> Option<Root> {
        let i = (v as usize).checked_sub(self.roots())?;
        let region = REGIONS.get(i % Region::COUNT).copied();
        match i / Region::COUNT {
            0 => region.map(Root::Start),
            1 => region.map(Root::Later),
            2 => region.map(Root::Region),
            3 if i == 3 * Region::COUNT => Some(Root::End),
            _ => None,
        }
    }

    fn entry(&self) -> u32 {
        (self.roots() + ROOTS) as u32
    }

    fn vertices(&self) -> usize {
        self.entry() as usize + 1
    }
}

/// A graph in compressed rows: the targets of vertex v are
/// `targets[offsets[v]..offsets[v + 1]]`.
struct Graph {
    offsets: Vec<u32>,
    targets: Vec<u32>,
}

impl Graph {
    fn new(vertices: usize, edges: &[(u32, u32)]) -> Self {
        assert!(
            u32::try_from(vertices).is_ok() && u32::try_from(edges.len()).is_ok(),
            "graph too large: {vertices} vertices, {} edges",
            edges.len()
        );
        let mut offsets = vec![0u32; vertices + 1];
        for &(from, _) in edges {
            offsets[from as usize + 1] += 1;
        }
        for v in 0..vertices {
            offsets[v + 1] += offsets[v];
        }
        let mut fill = offsets.clone();
        let mut targets = vec![0u32; edges.len()];
        for &(from, to) in edges {
            targets[fill[from as usize] as usize] = to;
            fill[from as usize] += 1;
        }
        Self { offsets, targets }
    }

    fn targets(&self, v: u32) -> &[u32] {
        &self.targets[self.offsets[v as usize] as usize..self.offsets[v as usize + 1] as usize]
    }
}

/// What a run of `n` may make pending by itself: the target, the region and
/// the delay. A spawn, or an interrupt that moves an instance, is a delay-0
/// schedule into the region its target's template resumes in. The processes
/// its events wake are [`Plan::woken`].
pub(crate) fn starts(
    design: &Design,
    n: NodeId,
) -> impl Iterator<Item = (NodeId, Region, Delay)> + '_ {
    let facts = &design.nodes[n.0 as usize];
    let spawns = facts.may_spawn.iter().map(|&(m, _)| m);
    let resumed = spawns.chain(facts.may_interrupt.iter().copied());
    let here = |m: NodeId| {
        let p = design.nodes[m.0 as usize].process.expect("validated");
        (m, design.process_regions[p.0 as usize], Delay::Zero)
    };
    facts.may_schedule.iter().copied().chain(resumed.map(here))
}

/// The edges of the module doc.
fn edges(design: &Design, l: &Layout) -> Vec<(u32, u32)> {
    let region_of = |n: NodeId| {
        design.nodes[n.0 as usize]
            .process
            .map(|p| design.process_regions[p.0 as usize])
    };
    // The regions each node may run from: where its template resumes for a
    // first node, a wake, a spawn or an interrupt's continuation; where it was
    // scheduled to otherwise.
    let mut runs = vec![0u32; design.nodes.len()];
    for &n in &design.initial {
        runs[n.0 as usize] |= bit(region_of(n).expect("validated"));
    }
    for control in &design.controls {
        if let Some(region) = region_of(control.resume) {
            runs[control.resume.0 as usize] |= bit(region);
        }
    }
    for n in 0..design.nodes.len() as u32 {
        for (target, region, _) in starts(design, NodeId(n)) {
            runs[target.0 as usize] |= bit(region.runs_in());
        }
    }
    let mut edges = Vec::new();
    // (e, k, P) is also reached by writers running outside P.
    let mut crossing = vec![false; l.events * KINDS.len() * PROCESS_REGIONS.len()];
    let kind_index = |e: EventId, k: usize, p: usize| (l.kind(e, k, p) as usize) - l.nodes;
    for r in 0..ROOTS {
        edges.push((l.entry(), (l.roots() + r) as u32));
    }
    for &n in &design.initial {
        let region = region_of(n).expect("validated");
        edges.push((l.root(Root::Start(region)), n.0));
    }
    for &n in &design.finals {
        edges.push((l.root(Root::End), n.0));
    }
    for (n, facts) in design.nodes.iter().enumerate() {
        let here = runs[n];
        for &(e, may) in &facts.may_events {
            for (k, &kind) in KINDS.iter().enumerate() {
                if !may.intersects(kind) {
                    continue;
                }
                for (p, &region) in PROCESS_REGIONS.iter().enumerate() {
                    if here & bit(region) != 0 {
                        edges.push((n as u32, l.kind(e, k, p)));
                    }
                    if here & !bit(region) != 0 {
                        crossing[kind_index(e, k, p)] = true;
                    }
                }
            }
        }
        for (target, region, delay) in starts(design, NodeId(n as u32)) {
            if delay.may_be_later() {
                edges.push((l.root(Root::Later(region)), target.0));
            }
            if delay.may_be_zero() {
                if here & bit(region) != 0 {
                    edges.push((n as u32, target.0));
                }
                if here & !bit(region) != 0 {
                    edges.push((l.root(Root::Region(region)), target.0));
                }
            }
        }
    }
    for control in &design.controls {
        let Some(region) = region_of(control.resume) else {
            continue;
        };
        let p = PROCESS_REGIONS
            .iter()
            .position(|&r| r == region)
            .expect("validated");
        for &(e, accepts) in &control.events {
            for (k, &kind) in KINDS.iter().enumerate() {
                if accepts.intersects(kind) {
                    edges.push((l.kind(e, k, p), control.resume.0));
                    if crossing[kind_index(e, k, p)] {
                        edges.push((l.root(Root::Region(region)), control.resume.0));
                    }
                }
            }
        }
    }
    edges
}

const UNSEEN: u32 = u32::MAX;

/// Tarjan's state, with an explicit call stack instead of recursion.
struct Tarjan<'g> {
    g: &'g Graph,
    index: Vec<u32>,
    low: Vec<u32>,
    on_stack: Vec<bool>,
    stack: Vec<u32>,
    /// (vertex, position of its next edge to explore)
    calls: Vec<(u32, u32)>,
    next_index: u32,
    /// Indexed by vertex: its component, numbered in the order Tarjan
    /// completes them, which is reverse topological.
    component: Vec<u32>,
    components: u32,
}

impl Tarjan<'_> {
    fn visit(&mut self, v: u32) {
        self.index[v as usize] = self.next_index;
        self.low[v as usize] = self.next_index;
        self.next_index += 1;
        self.stack.push(v);
        self.on_stack[v as usize] = true;
        self.calls.push((v, self.g.offsets[v as usize]));
    }

    fn run(&mut self) {
        for root in 0..self.index.len() as u32 {
            if self.index[root as usize] != UNSEEN {
                continue;
            }
            self.visit(root);
            while let Some(&(v, pos)) = self.calls.last() {
                if pos < self.g.offsets[v as usize + 1] {
                    self.calls.last_mut().expect("nonempty").1 += 1;
                    let w = self.g.targets[pos as usize];
                    if self.index[w as usize] == UNSEEN {
                        self.visit(w);
                    } else if self.on_stack[w as usize] {
                        self.low[v as usize] = self.low[v as usize].min(self.index[w as usize]);
                    }
                    continue;
                }
                self.calls.pop();
                if let Some(&(u, _)) = self.calls.last() {
                    self.low[u as usize] = self.low[u as usize].min(self.low[v as usize]);
                }
                if self.low[v as usize] == self.index[v as usize] {
                    loop {
                        let w = self.stack.pop().expect("v is on the stack");
                        self.on_stack[w as usize] = false;
                        self.component[w as usize] = self.components;
                        if w == v {
                            break;
                        }
                    }
                    self.components += 1;
                }
            }
        }
    }
}

/// Immediate dominators of the components, by completion number; `UNSEEN`
/// for a component no root reaches. On a graph without cycles every
/// predecessor of a component comes before it in topological order, so one
/// pass in that order suffices: a component's dominator is the nearest common
/// ancestor, in the dominator tree built so far, of its predecessors.
///
/// Nearest common ancestors use jump pointers (Myers, "An applicative
/// random-access stack", 1983): each tree node keeps its depth and one jump
/// whose target depth depends only on its own depth, so a query is
/// O(log depth) and deep trees with late joins (a long cone that also reads
/// one global signal) stay near linear.
fn dominators(g: Graph, component: &[u32], count: u32, entry: u32) -> Vec<u32> {
    let preds = {
        let mut edges: Vec<(u32, u32)> = Vec::new();
        for v in 0..component.len() as u32 {
            for &w in g.targets(v) {
                let (cv, cw) = (component[v as usize], component[w as usize]);
                if cv != cw {
                    edges.push((cw, cv));
                }
            }
        }
        Graph::new(count as usize, &edges)
    };
    drop(g);
    let n = count as usize;
    let (mut idom, mut depth, mut jump) = (vec![UNSEEN; n], vec![0u32; n], vec![0u32; n]);
    let top = component[entry as usize];
    idom[top as usize] = top;
    jump[top as usize] = top;
    let nca = |idom: &[u32], depth: &[u32], jump: &[u32], mut a: u32, mut b: u32| {
        let d = |x: u32| depth[x as usize];
        if d(a) < d(b) {
            std::mem::swap(&mut a, &mut b);
        }
        while d(a) > d(b) {
            let j = jump[a as usize];
            a = if d(j) >= d(b) { j } else { idom[a as usize] };
        }
        // Equal depths have jumps to equal depths.
        while a != b {
            if jump[a as usize] != jump[b as usize] {
                (a, b) = (jump[a as usize], jump[b as usize]);
            } else {
                (a, b) = (idom[a as usize], idom[b as usize]);
            }
        }
        a
    };
    for c in (0..count).rev() {
        if c == top {
            continue;
        }
        let mut dom = UNSEEN;
        for &p in preds.targets(c) {
            if idom[p as usize] == UNSEEN {
                continue;
            }
            dom = if dom == UNSEEN {
                p
            } else {
                nca(&idom, &depth, &jump, dom, p)
            };
        }
        idom[c as usize] = dom;
        if dom != UNSEEN {
            let (dm, j) = (dom as usize, jump[dom as usize] as usize);
            depth[c as usize] = depth[dm] + 1;
            jump[c as usize] = if depth[dm] - depth[j] == depth[j] - depth[jump[j] as usize] {
                jump[j]
            } else {
                dom
            };
        }
    }
    idom
}

impl Plan {
    /// Plans `design`, which must be valid ([`Design::validate`]).
    ///
    /// # Panics
    ///
    /// If the graph has more than `u32::MAX` vertices or edges.
    pub fn new(design: &Design) -> Self {
        let events = design
            .nodes
            .iter()
            .flat_map(|n| n.may_events.iter().map(|&(e, _)| e))
            .chain(
                design
                    .controls
                    .iter()
                    .flat_map(|c| c.events.iter().map(|&(e, _)| e)),
            )
            .map(|e| e.0 as usize + 1)
            .max()
            .unwrap_or(0);
        let l = Layout {
            nodes: design.nodes.len(),
            events,
        };
        // The graph and Tarjan's arrays are dropped as soon as the dominators
        // are known.
        let (component, count, idom, cyclic) = {
            let edges = edges(design, &l);
            let g = Graph::new(l.vertices(), &edges);
            let (component, count) = {
                let mut t = Tarjan {
                    g: &g,
                    index: vec![UNSEEN; l.vertices()],
                    low: vec![0; l.vertices()],
                    on_stack: vec![false; l.vertices()],
                    stack: Vec::new(),
                    calls: Vec::new(),
                    next_index: 0,
                    component: vec![0; l.vertices()],
                    components: 0,
                };
                t.run();
                (t.component, t.components)
            };
            // A component is cyclic if it has several vertices, kind vertices
            // included, or an edge from a vertex to itself.
            let mut size = vec![0u32; count as usize];
            for &c in &component {
                size[c as usize] += 1;
            }
            let mut cyclic: Vec<bool> = size.iter().map(|&s| s > 1).collect();
            for &(u, v) in &edges {
                if u == v {
                    cyclic[component[u as usize] as usize] = true;
                }
            }
            drop(edges);
            let idom = dominators(g, &component, count, l.entry());
            (component, count, idom, cyclic)
        };

        // The node members of each component, bucketed by component in one
        // flat array (most components are kind vertices with no nodes), then
        // node components numbered in topological order with their ranks.
        let mut starts = vec![0u32; count as usize + 1];
        for n in 0..l.nodes {
            starts[component[n] as usize + 1] += 1;
        }
        for c in 0..count as usize {
            starts[c + 1] += starts[c];
        }
        let mut fill = starts.clone();
        let mut members = vec![0u32; l.nodes];
        for n in 0..l.nodes as u32 {
            let c = component[n as usize] as usize;
            members[fill[c] as usize] = n;
            fill[c] += 1;
        }
        let mut id = vec![UNSEEN; count as usize];
        let mut rank = vec![0u32; l.nodes];
        let mut node = Vec::with_capacity(l.nodes);
        let mut ranges = Vec::new();
        for c in (0..count).rev() {
            let m = &members[starts[c as usize] as usize..starts[c as usize + 1] as usize];
            if m.is_empty() {
                continue;
            }
            id[c as usize] = ranges.len() as u32;
            let start = node.len() as u32;
            for &n in m {
                rank[n as usize] = node.len() as u32;
                node.push(NodeId(n));
            }
            ranges.push((c, start..node.len() as u32));
        }
        // Each component's nearest dominator that is the entry, a root or a
        // node component, skipping kind vertices; in topological order, so
        // the answer for a kind vertex is ready when a component below needs
        // it.
        let top = component[l.entry() as usize];
        let mut root_of = vec![None; ROOTS];
        let mut is_root = vec![false; count as usize];
        for v in l.roots() as u32..l.entry() {
            let c = component[v as usize];
            is_root[c as usize] = true;
            root_of[v as usize - l.roots()] = Some(c);
        }
        let mut named = vec![UNSEEN; count as usize];
        for c in (0..count).rev() {
            let d = idom[c as usize];
            named[c as usize] = if c == top
                || d == UNSEEN
                || d == top
                || is_root[d as usize]
                || id[d as usize] != UNSEEN
            {
                d
            } else {
                named[d as usize]
            };
        }
        let components = ranges
            .into_iter()
            .map(|(c, ranks)| {
                let d = named[c as usize];
                let dominator = if d == UNSEEN {
                    None
                } else if d == top {
                    Some(Dominator::Entry)
                } else if is_root[d as usize] {
                    let v = root_of
                        .iter()
                        .position(|&rc| rc == Some(d))
                        .expect("a root");
                    l.root_at((l.roots() + v) as u32).map(Dominator::Root)
                } else {
                    Some(Dominator::Component(id[d as usize]))
                };
                Component {
                    ranks,
                    dominator,
                    cyclic: cyclic[c as usize],
                }
            })
            .collect();
        let node_component = (0..l.nodes).map(|n| id[component[n] as usize]).collect();

        let mut wakes: Vec<Few<Wake>> = Vec::new();
        for (k, control) in design.controls.iter().enumerate() {
            // A control no node may reach can resume a node of no process.
            let Some(process) = design.nodes[control.resume.0 as usize].process else {
                continue;
            };
            for &(e, accepts) in &control.events {
                let e = e.0 as usize;
                if wakes.len() <= e {
                    wakes.resize_with(e + 1, Few::new);
                }
                wakes[e].push(Wake {
                    control: ControlId(k as u32),
                    accepts,
                    process,
                    resume: rank[control.resume.0 as usize],
                });
            }
        }
        Self {
            rank,
            node,
            component: node_component,
            components,
            wakes,
        }
    }

    /// The controls an occurrence of `id` of any of `kinds` may wake.
    pub fn wakes(&self, id: EventId, kinds: EdgeSet) -> impl Iterator<Item = &Wake> {
        let controls = self.wakes.get(id.0 as usize).into_iter().flatten();
        controls.filter(move |w| w.accepts.intersects(kinds))
    }

    /// The controls the events of a run of `n` may wake.
    pub(crate) fn woken(&self, design: &Design, n: NodeId) -> impl Iterator<Item = &Wake> {
        let events = &design.nodes[n.0 as usize].may_events;
        events.iter().flat_map(|&(e, kinds)| self.wakes(e, kinds))
    }

    /// The dominator of `n`'s component.
    pub fn dominator(&self, n: NodeId) -> Option<Dominator> {
        self.components[self.component[n.0 as usize] as usize].dominator
    }
}

#[cfg(test)]
mod tests {
    use super::{Graph, REGIONS, Tarjan, UNSEEN, dominators};

    #[test]
    fn regions_are_in_index_order() {
        for (i, r) in REGIONS.iter().enumerate() {
            assert_eq!(r.index(), i);
        }
    }

    /// Which vertices vertex 0 reaches without passing a removed one.
    fn reach(g: &Graph, removed: &dyn Fn(u32) -> bool) -> Vec<bool> {
        let mut seen = vec![false; g.offsets.len() - 1];
        let mut stack = vec![0u32];
        seen[0] = true;
        while let Some(v) = stack.pop() {
            for &w in g.targets(v) {
                if !seen[w as usize] && !removed(w) {
                    seen[w as usize] = true;
                    stack.push(w);
                }
            }
        }
        seen
    }

    /// On random graphs with cycles, against the definition: component d
    /// dominates c when removing d leaves c unreachable from the entry, and
    /// c's immediate dominator is the dominator every other one dominates.
    #[test]
    fn dominators_match_their_definition() {
        let mut state = 7u64;
        let mut next = move |n: u64| {
            state = state.wrapping_add(0x9e37_79b9_7f4a_7c15);
            let mut z = state;
            z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
            z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
            (z ^ (z >> 31)) % n
        };
        for _ in 0..2_000 {
            let n = 2 + next(24) as u32;
            let edges: Vec<(u32, u32)> = (0..next(3 * u64::from(n)))
                .map(|_| (next(n.into()) as u32, next(n.into()) as u32))
                .collect();
            let g = Graph::new(n as usize, &edges);
            let mut t = Tarjan {
                g: &g,
                index: vec![UNSEEN; n as usize],
                low: vec![0; n as usize],
                on_stack: vec![false; n as usize],
                stack: Vec::new(),
                calls: Vec::new(),
                next_index: 0,
                component: vec![0; n as usize],
                components: 0,
            };
            t.run();
            let (comp, count) = (t.component, t.components);
            let idom = dominators(Graph::new(n as usize, &edges), &comp, count, 0);
            let top = comp[0];
            let reached =
                |r: &[bool], c: u32| (0..n).any(|v| comp[v as usize] == c && r[v as usize]);
            let dominates =
                |d: u32, c: u32| d == top || !reached(&reach(&g, &|v| comp[v as usize] == d), c);
            let base = reach(&g, &|_| false);
            for c in (0..count).filter(|&c| c != top) {
                assert_eq!(idom[c as usize] != UNSEEN, reached(&base, c), "{edges:?}");
                if idom[c as usize] == UNSEEN {
                    continue;
                }
                let d = idom[c as usize];
                assert!(d != c && dominates(d, c), "{edges:?}: {c} by {d}");
                for other in (0..count).filter(|&o| o != c && o != d) {
                    if dominates(other, c) {
                        assert!(dominates(other, d), "{edges:?}: {other} over {d} for {c}");
                    }
                }
            }
        }
    }
}
