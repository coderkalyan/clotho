// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Random designs, explored, run and replayed through the reference run for
//! run: every region, constant, zero and dynamic delays, waits on edges,
//! effects the facts declare and no run has,
//! loops through an event's writer and waiter, spawns of any template, kills
//! and moves of initial and spawned instances, final procedures and
//! `$finish`, under caps that merge states.

mod common;

use std::num::NonZeroU64;

use common::{Act, Tb, replayed};
use sched::{Plan, Schedule, Settings};
use sched_model::{
    ControlId, Delay, EdgeSet, EventControl, EventId, Exit, NodeId, ProcessId, Region, Spawns,
};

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

    fn pick<T: Copy>(&mut self, from: &[T]) -> T {
        from[self.below(from.len() as u64) as usize]
    }
}

struct Template {
    p: ProcessId,
    nodes: Vec<NodeId>,
    region: Region,
    initial: bool,
}

/// A schedule of a node of no process: any region, with a delay that may be
/// zero only where the current slot may be scheduled into. Outside the
/// nonblocking assignment regions the argument is the node's own, so that
/// two of its events, which may run in either order (4.7), are alike.
fn free_schedule(rng: &mut Rng, m: NodeId, dynamic: &mut Vec<NodeId>) -> Act {
    use Region::*;
    let region = rng.pick(&[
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
    ]);
    let early = matches!(region, Preponed | PreActive);
    let delay = if early {
        1 + rng.below(3)
    } else {
        rng.below(4)
    };
    if !early && rng.below(4) == 0 {
        dynamic.push(m);
    }
    let arg = if region.is_nba() {
        rng.below(2) as u8
    } else {
        (m.0 % 2) as u8
    };
    Act::Sched(m, delay, region, Some(arg))
}

/// `Tb::def` takes a target's every schedule as dynamic if one is: keep the
/// targets a node schedules into Preponed or Pre-Active, where only a
/// constant delay may go, constant.
fn constant_where_early(acts: &[Act], dynamic: &mut Vec<NodeId>) {
    for act in acts {
        if let Act::Sched(m, _, Region::Preponed | Region::PreActive, _) = *act {
            dynamic.retain(|&d| d != m);
        }
    }
}

/// A control resuming at `resume`, on one event or on two.
fn control(rng: &mut Rng, tb: &mut Tb, events: &[EventId], resume: NodeId) -> ControlId {
    let mut on = || {
        let kinds = rng.pick(&[EdgeSet::ANY, EdgeSet::POS, EdgeSet::NEG]);
        (rng.pick(events), kinds)
    };
    let (first, second) = (on(), on());
    let two = rng.below(4) == 0 && first.0 != second.0;
    tb.design.controls.push(EventControl {
        events: [first].into_iter().chain(two.then_some(second)).collect(),
        resume,
    });
    ControlId(tb.design.controls.len() as u32 - 1)
}

/// Declares an effect of `n`, a segment of a process, that no run of it has,
/// as a branch not taken does; `next` is a segment of the same template.
fn declare_more(
    rng: &mut Rng,
    tb: &mut Tb,
    events: &[EventId],
    n: NodeId,
    next: NodeId,
    spawnable: &[NodeId],
) {
    let at = n.0 as usize;
    match rng.below(5) {
        0 => tb.design.nodes[at].may_end = true,
        1 => {
            let k = control(rng, tb, events, next);
            tb.design.nodes[at].may_wait.push(k);
        }
        2 => {
            let delay = NonZeroU64::new(1 + rng.below(3)).expect("positive");
            let site = (next, Region::Active, Delay::Const(delay));
            tb.design.nodes[at].may_schedule.push(site);
        }
        3 => {
            let m = rng.pick(spawnable);
            let spawns = &mut tb.design.nodes[at].may_spawn;
            if spawns.iter().all(|&(target, _)| target != m) {
                spawns.push((m, rng.pick(&[Spawns::Once, Spawns::Many])));
            }
        }
        _ => {
            for (_, count) in tb.design.nodes[at].may_spawn.iter_mut() {
                if *count == Spawns::Always {
                    *count = Spawns::Once;
                }
            }
        }
    }
}

fn design(rng: &mut Rng) -> Tb {
    let mut tb = Tb::default();
    let events: Vec<EventId> = (0..1 + rng.below(3)).map(|_| tb.event()).collect();
    let free: Vec<NodeId> = (0..rng.below(4)).map(|_| tb.node(None)).collect();
    let mut templates = Vec::new();
    for i in 0..1 + rng.below(4) {
        let region = if rng.below(4) == 0 {
            Region::Reactive
        } else {
            Region::Active
        };
        tb.design.process_regions.push(region);
        let p = ProcessId(tb.design.process_regions.len() as u32 - 1);
        let nodes: Vec<NodeId> = (0..1 + rng.below(3)).map(|_| tb.node(Some(p))).collect();
        let initial = i == 0 || rng.below(4) != 0;
        if initial {
            tb.design.initial.push(nodes[0]);
        }
        templates.push(Template {
            p,
            nodes,
            region,
            initial,
        });
    }

    for &n in &free {
        let mut dynamic = Vec::new();
        let mut acts = Vec::new();
        for _ in 0..rng.below(3) {
            acts.push(match rng.below(4) {
                0 => Act::StoreArg(rng.pick(&events)),
                1 => Act::Toggle(rng.pick(&events)),
                2 => Act::Log("free"),
                _ => {
                    let m = rng.pick(&free);
                    free_schedule(rng, m, &mut dynamic)
                }
            });
        }
        constant_where_early(&acts, &mut dynamic);
        tb.def(n, &acts, Exit::End, &dynamic);
    }

    for t in 0..templates.len() {
        let region = templates[t].region;
        let others: Vec<usize> = (0..templates.len())
            .filter(|&o| o != t && templates[o].initial)
            .collect();
        // An initial template can be spawned too: its tracked instance and
        // the spawned ones are told apart.
        let spawnable: Vec<NodeId> = templates.iter().map(|o| o.nodes[0]).collect();
        for i in 0..templates[t].nodes.len() {
            let n = templates[t].nodes[i];
            let next = templates[t].nodes[(i + 1) % templates[t].nodes.len()];
            let mut dynamic = Vec::new();
            let mut acts = Vec::new();
            for _ in 0..rng.below(4) {
                let act = match rng.below(9) {
                    0 => Act::Store(rng.pick(&events), rng.below(2) as u8),
                    1 | 2 => Act::Toggle(rng.pick(&events)),
                    3 => Act::Log("run"),
                    4 if !free.is_empty() => {
                        let m = rng.pick(&free);
                        free_schedule(rng, m, &mut dynamic)
                    }
                    5 if !spawnable.is_empty() => Act::Spawn(rng.pick(&spawnable)),
                    6 if !others.is_empty() => {
                        let o = &templates[rng.pick(&others)];
                        if rng.below(2) == 0 {
                            Act::Kill(o.p)
                        } else {
                            Act::Move(o.p, rng.pick(&o.nodes))
                        }
                    }
                    7 if rng.below(8) == 0 => Act::Finish,
                    8 => {
                        let o = &templates[rng.below(templates.len() as u64) as usize];
                        if rng.below(2) == 0 {
                            Act::KillSpawned(o.p)
                        } else {
                            Act::MoveSpawned(o.p, rng.pick(&o.nodes))
                        }
                    }
                    _ => Act::Log("run"),
                };
                acts.push(act);
            }
            let exit = match rng.below(5) {
                0 | 1 => Exit::Wait(control(rng, &mut tb, &events, next)),
                2 | 3 => {
                    // `#d`, `#0` into the inactive region, a zero-delay
                    // continuation in the same region, or one in a nonblocking
                    // assignment region.
                    let nba = [Region::Nba, Region::ReNba];
                    let (delay, into) = match rng.below(4) {
                        0 => (1 + rng.below(3), region),
                        1 => (
                            0,
                            if region == Region::Active {
                                Region::Inactive
                            } else {
                                Region::ReInactive
                            },
                        ),
                        2 => (0, region),
                        _ => (rng.below(3), rng.pick(&nba)),
                    };
                    if rng.below(3) == 0 {
                        dynamic.push(next);
                    }
                    acts.push(Act::Sched(next, delay, into, None));
                    Exit::Yield
                }
                _ => Exit::End,
            };
            constant_where_early(&acts, &mut dynamic);
            tb.def(n, &acts, exit, &dynamic);
            if rng.below(3) == 0 {
                declare_more(rng, &mut tb, &events, n, next, &spawnable);
            }
        }
    }

    if rng.below(3) == 0 {
        let f = tb.node(None);
        tb.def(f, &[Act::Log("final")], Exit::End, &[]);
        tb.design.finals.push(f);
    }
    tb
}

#[test]
fn random_designs_replay_through_the_reference() {
    let mut rng = Rng(11);
    for _ in 0..400 {
        let tb = design(&mut rng);
        tb.design.validate();
        let settings = Settings {
            settle: 1 + rng.below(3) as u32,
            cap: rng.pick(&[2, 8, 1 << 16]),
            sources: rng.pick(&[0, 2, 64]),
        };
        let schedule = Schedule::new(&tb.design, &Plan::new(&tb.design), &settings);
        replayed(&tb, &schedule);
    }
}
