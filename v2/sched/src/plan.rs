// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The static part of the reference scheduler, computed once from a
//! [`Design`]'s facts.
//!
//! The graph has a vertex per node and one per kind of each event (`ANY`,
//! `POS`, `NEG`). A node that may report kind k of event e has an edge to
//! (e, k); (e, k) has an edge to the resume node of every event control that
//! accepts k on e; a node that may schedule another into the current slot has
//! an edge to it. So a path from node a to node b is a way a can make b
//! pending in the slot it runs in. Kind vertices keep the graph linear in the
//! facts, where writer-waiter pairs of one event would be quadratic, and lose
//! nothing: a path through (e, k) exists only if k is both reported and
//! accepted.
//!
//! Ranks order the strongly connected components topologically (Tarjan,
//! iterative), the nodes of one component contiguous. Running pending nodes in
//! rank order runs every node after the nodes that can wake it, except within
//! a component.

use sched_model::{ControlId, Design, EdgeSet, EventId, Few, NodeId, ProcessId, When};

/// What a run of a design needs besides its facts.
#[derive(Clone, Debug)]
pub struct Plan {
    /// Indexed by [`NodeId`]: the node's rank.
    pub rank: Vec<u32>,
    /// Indexed by rank: the node.
    pub node: Vec<NodeId>,
    /// Indexed by [`EventId`]: the event controls an occurrence may end.
    pub wakes: Vec<Few<Wake>>,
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

impl Plan {
    /// Plans `design`, which must be valid ([`Design::validate`]).
    ///
    /// # Panics
    ///
    /// If the graph has more than `u32::MAX` vertices or edges.
    pub fn new(design: &Design) -> Self {
        let rank = ranks(design);
        let mut node = vec![NodeId(0); rank.len()];
        for (n, &r) in rank.iter().enumerate() {
            node[r as usize] = NodeId(n as u32);
        }
        let mut wakes: Vec<Few<Wake>> = Vec::new();
        for (k, control) in design.controls.iter().enumerate() {
            // A control no node may reach can resume a node of no process.
            let Some(process) = design.nodes[control.resume.0 as usize].process else {
                continue;
            };
            for &(id, accepts) in &control.events {
                let e = id.0 as usize;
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
        Self { rank, node, wakes }
    }

    /// The controls `id` may wake.
    pub fn wakes(&self, id: EventId) -> &[Wake] {
        self.wakes.get(id.0 as usize).map_or(&[], |w| w)
    }
}

/// A graph in compressed rows: the targets of vertex v are
/// `targets[offsets[v]..offsets[v + 1]]`.
struct Graph {
    offsets: Vec<u32>,
    targets: Vec<u32>,
}

/// The graph of the module doc: nodes are vertices `0..nodes`, then three
/// kind vertices per event.
fn graph(design: &Design) -> Graph {
    let nodes = design.nodes.len();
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
    let vertices = nodes + 3 * events;
    let kind = |e: EventId, k: usize| (nodes + 3 * e.0 as usize + k) as u32;
    // Each edge as (from, to), then bucketed by source.
    let mut edges: Vec<(u32, u32)> = Vec::new();
    for (n, facts) in design.nodes.iter().enumerate() {
        for &(e, may) in &facts.may_events {
            for (k, &kind_set) in KINDS.iter().enumerate() {
                if may.intersects(kind_set) {
                    edges.push((n as u32, kind(e, k)));
                }
            }
        }
        for &(target, _, when) in &facts.may_schedule {
            if when != When::Later {
                edges.push((n as u32, target.0));
            }
        }
    }
    for control in &design.controls {
        for &(e, accepts) in &control.events {
            for (k, &kind_set) in KINDS.iter().enumerate() {
                if accepts.intersects(kind_set) {
                    edges.push((kind(e, k), control.resume.0));
                }
            }
        }
    }
    assert!(
        u32::try_from(vertices).is_ok() && u32::try_from(edges.len()).is_ok(),
        "graph too large: {vertices} vertices, {} edges",
        edges.len()
    );
    let mut offsets = vec![0u32; vertices + 1];
    for &(from, _) in &edges {
        offsets[from as usize + 1] += 1;
    }
    for v in 0..vertices {
        offsets[v + 1] += offsets[v];
    }
    let mut fill = offsets.clone();
    let mut targets = vec![0u32; edges.len()];
    for &(from, to) in &edges {
        targets[fill[from as usize] as usize] = to;
        fill[from as usize] += 1;
    }
    Graph { offsets, targets }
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
}

/// Each node's rank: strongly connected components in topological order (a
/// component before every component it reaches), members contiguous.
fn ranks(design: &Design) -> Vec<u32> {
    let g = graph(design);
    let vertices = g.offsets.len() - 1;
    let mut t = Tarjan {
        g: &g,
        index: vec![UNSEEN; vertices],
        low: vec![0; vertices],
        on_stack: vec![false; vertices],
        stack: Vec::new(),
        calls: Vec::new(),
        next_index: 0,
    };
    // The nodes of each component, components in the order Tarjan completes
    // them, which is reverse topological; `ends[c]` ends component c.
    let mut members: Vec<u32> = Vec::new();
    let mut ends: Vec<usize> = Vec::new();
    for root in 0..vertices as u32 {
        if t.index[root as usize] != UNSEEN {
            continue;
        }
        t.visit(root);
        while let Some(&(v, pos)) = t.calls.last() {
            if pos < g.offsets[v as usize + 1] {
                t.calls.last_mut().expect("nonempty").1 += 1;
                let w = g.targets[pos as usize];
                if t.index[w as usize] == UNSEEN {
                    t.visit(w);
                } else if t.on_stack[w as usize] {
                    t.low[v as usize] = t.low[v as usize].min(t.index[w as usize]);
                }
                continue;
            }
            t.calls.pop();
            if let Some(&(u, _)) = t.calls.last() {
                t.low[u as usize] = t.low[u as usize].min(t.low[v as usize]);
            }
            if t.low[v as usize] == t.index[v as usize] {
                loop {
                    let w = t.stack.pop().expect("v is on the stack");
                    t.on_stack[w as usize] = false;
                    if (w as usize) < design.nodes.len() {
                        members.push(w);
                    }
                    if w == v {
                        break;
                    }
                }
                ends.push(members.len());
            }
        }
    }
    let mut rank = vec![0u32; design.nodes.len()];
    let mut next_rank = 0u32;
    for c in (0..ends.len()).rev() {
        let start = if c == 0 { 0 } else { ends[c - 1] };
        for &n in &members[start..ends[c]] {
            rank[n as usize] = next_rank;
            next_rank += 1;
        }
    }
    debug_assert_eq!(next_rank as usize, design.nodes.len());
    rank
}
