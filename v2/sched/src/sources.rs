// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Which instances the facts let the explorer tell apart.
//!
//! A **source** is a way an instance comes to exist that the facts show
//! happens at most once: a template's initial node, or a spawn site (`n`,
//! `m`) declared [`Spawns::Always`] or [`Spawns::Once`] together with a
//! source of `n`'s template, when `n` runs at most once per instance and
//! `m`'s template is neither the source's nor one it descends from. Such a
//! node is on no cycle of its template's segment graph (its own
//! continuations and the resumes of the controls it may wait at), is no move
//! target and is reached from none: the instance a source starts reaches `n`
//! at most once, so the site starts at most one instance per source.
//!
//! Every other instance belongs to its template's **spawned class**: one a
//! site starts whose node is of no process (it runs once per event scheduled
//! for it, and how many a run schedules is a value-dependent fact compute does
//! not declare), or that is declared [`Spawns::Many`], or whose node may run
//! more than once per instance, or that a spawn cycle or the cap keeps from
//! being a source, or that an instance of a spawned class starts.

use std::collections::HashMap;

use sched_model::{Design, NodeId, ProcessId, Spawns};

/// One source.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct Source {
    /// The template of the instance it starts.
    pub(crate) template: ProcessId,
    /// Where the instance starts, and how.
    pub(crate) origin: Origin,
}

/// How a source's instance comes to exist.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Origin {
    /// At time 0, pending at the template's initial node.
    Initial(NodeId),
    /// When `node`, run by the instance of source `parent`, spawns at
    /// `target`.
    Site {
        node: NodeId,
        target: NodeId,
        parent: usize,
    },
}

/// The sources of a design and the templates with a spawned class.
pub(crate) struct Sources {
    /// Indexed by source.
    pub(crate) list: Vec<Source>,
    /// Indexed by template: its sources.
    pub(crate) of: Vec<Vec<usize>>,
    /// Indexed by template: whether it has a spawned class.
    pub(crate) class: Vec<bool>,
    /// The source a site starts, by (parent source, spawning node, target).
    pub(crate) child: HashMap<(usize, NodeId, NodeId), usize>,
    /// Whether a site is no source only because `sites` others are.
    pub(crate) dropped: bool,
}

impl Sources {
    /// The sources of `design`: its initial nodes, and at most `sites`
    /// sites; a site past them joins its target's spawned class.
    pub(crate) fn new(design: &Design, sites: usize) -> Self {
        let templates = design.process_regions.len();
        let template = |n: NodeId| design.nodes[n.0 as usize].process;
        // The spawning nodes, with whether each runs at most once per
        // instance; of a process, by template.
        let runs_once = Once::new(design);
        let spawning: Vec<(NodeId, bool)> = (0..design.nodes.len() as u32)
            .map(NodeId)
            .filter(|&n| !design.nodes[n.0 as usize].may_spawn.is_empty())
            .map(|n| (n, template(n).is_some() && runs_once.of(n)))
            .collect();
        let mut spawners = vec![Vec::new(); templates];
        for &(n, once) in &spawning {
            if once {
                spawners[template(n).expect("of a process").0 as usize].push(n);
            }
        }
        let mut s = Sources {
            list: Vec::new(),
            of: vec![Vec::new(); templates],
            class: vec![false; templates],
            child: HashMap::new(),
            dropped: false,
        };
        for &n in &design.initial {
            let p = template(n).expect("validated");
            s.add(Source {
                template: p,
                origin: Origin::Initial(n),
            });
        }
        let initial = s.list.len();
        // Each source's sites, breadth first.
        let mut next = 0;
        while next < s.list.len() {
            let parent = next;
            next += 1;
            let q = s.list[parent].template;
            for &n in &spawners[q.0 as usize] {
                let facts = &design.nodes[n.0 as usize];
                for &(m, count) in &facts.may_spawn {
                    let p = template(m).expect("validated");
                    let source = count != Spawns::Many && !s.descends(parent, p);
                    let full = s.list.len() - initial >= sites;
                    s.dropped |= source && full;
                    if !source || full {
                        s.class[p.0 as usize] = true;
                        continue;
                    }
                    let child = s.add(Source {
                        template: p,
                        origin: Origin::Site {
                            node: n,
                            target: m,
                            parent,
                        },
                    });
                    s.child.insert((parent, n, m), child);
                }
            }
        }
        // What starts instances no source accounts for: a node of no
        // process, a node that may run more than once per instance, a `Many`
        // target, and, to a fixpoint, any spawn by a spawned class.
        loop {
            let mut grown = false;
            for &(n, once) in &spawning {
                let facts = &design.nodes[n.0 as usize];
                let unbounded = match facts.process {
                    None => true,
                    Some(q) => s.class[q.0 as usize] || !once,
                };
                for &(m, count) in &facts.may_spawn {
                    let p = template(m).expect("validated").0 as usize;
                    if (unbounded || count == Spawns::Many) && !s.class[p] {
                        s.class[p] = true;
                        grown = true;
                    }
                }
            }
            if !grown {
                break;
            }
        }
        s
    }

    fn add(&mut self, source: Source) -> usize {
        self.list.push(source);
        let i = self.list.len() - 1;
        self.of[source.template.0 as usize].push(i);
        i
    }

    /// Whether source `s` or one it descends from is of template `p`.
    fn descends(&self, mut s: usize, p: ProcessId) -> bool {
        loop {
            if self.list[s].template == p {
                return true;
            }
            match self.list[s].origin {
                Origin::Initial(_) => return false,
                Origin::Site { parent, .. } => s = parent,
            }
        }
    }
}

/// Which spawning nodes run at most once per instance.
struct Once<'d> {
    design: &'d Design,
    /// Indexed by node: whether a move may enter it, or a node a move may
    /// enter leads to it.
    after_move: Vec<bool>,
}

impl<'d> Once<'d> {
    fn new(design: &'d Design) -> Self {
        let mut after_move = vec![false; design.nodes.len()];
        let mut work: Vec<NodeId> = design
            .nodes
            .iter()
            .flat_map(|f| f.may_interrupt.iter().copied())
            .collect();
        while let Some(n) = work.pop() {
            if std::mem::replace(&mut after_move[n.0 as usize], true) {
                continue;
            }
            work.extend(successors(design, n));
        }
        Self { design, after_move }
    }

    /// Whether `n` runs at most once per instance of its template.
    fn of(&self, n: NodeId) -> bool {
        if self.after_move[n.0 as usize] {
            return false;
        }
        let mut seen = vec![false; self.design.nodes.len()];
        let mut work: Vec<NodeId> = successors(self.design, n).collect();
        while let Some(m) = work.pop() {
            if m == n {
                return false;
            }
            if !std::mem::replace(&mut seen[m.0 as usize], true) {
                work.extend(successors(self.design, m));
            }
        }
        true
    }
}

/// The nodes an instance at `n` may run next: its own continuations and the
/// resumes of the controls it may wait at.
fn successors(design: &Design, n: NodeId) -> impl Iterator<Item = NodeId> + '_ {
    let facts = &design.nodes[n.0 as usize];
    let own = facts
        .may_schedule
        .iter()
        .map(|&(m, _, _)| m)
        .filter(move |&m| {
            facts.process.is_some() && design.nodes[m.0 as usize].process == facts.process
        });
    let resumes = facts
        .may_wait
        .iter()
        .map(|&k| design.controls[k.0 as usize].resume);
    own.chain(resumes)
}
