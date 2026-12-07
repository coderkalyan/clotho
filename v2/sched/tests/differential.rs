// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The planned executor against the reference. Each design runs through
//! `sched::run`; then the reference reruns it with a chooser that must find
//! the planned run's next node among its candidates at every choice, and the
//! two runs must agree on every step and on the outcome. A planned run is thus
//! one the reference allows.

use std::cell::{Cell, RefCell};
use std::rc::Rc;

use sched::Plan;
use sched_model::{
    Choose, Compute, ControlId, Design, EdgeSet, Effects, End, Error, EventControl, EventId, Exit,
    Limits, Node, NodeId, ProcessId, Region, Run, When, simulate,
};

const LIMITS: Limits = Limits {
    runs: 5_000,
    runs_per_slot: 500,
};

/// SplitMix64, as in the reference's chooser.
struct Rng(u64);

impl Rng {
    fn next(&mut self) -> u64 {
        self.0 = self.0.wrapping_add(0x9e37_79b9_7f4a_7c15);
        let mut z = self.0;
        z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
        z ^ (z >> 31)
    }

    fn below(&mut self, n: u64) -> u64 {
        self.next() % n
    }
}

/// Table 9-2 over 0, 1, x (2), z (3), plus `ANY` for any change.
fn classify(from: u8, to: u8) -> EdgeSet {
    if from == to {
        return EdgeSet::EMPTY;
    }
    let edge = match (from, to) {
        (0, _) | (_, 1) => EdgeSet::POS,
        (1, _) | (_, 0) => EdgeSet::NEG,
        _ => EdgeSet::EMPTY,
    };
    EdgeSet::ANY | edge
}

/// How a node ends.
#[derive(Clone, Copy, Debug)]
enum Term {
    Wait(ControlId),
    /// Schedules the process's next node; a delay of `None` is chosen at run
    /// time, 0 or 1 (a `#(d)` site).
    Yield(NodeId, Option<u64>, Region),
    End,
    /// Calls `$finish` once time reaches the value, else waits 1 and reruns.
    FinishAt(u64),
}

/// What a node does: its body is data, and its facts are declared from it.
#[derive(Clone, Debug)]
struct Body {
    stores: Vec<EventId>,
    triggers: Vec<EventId>,
    /// (update node, delay, Nba or ReNba)
    nbas: Vec<(NodeId, u64, Region)>,
    /// Nodes of no process to schedule: (node, delay, region)
    others: Vec<(NodeId, u64, Region)>,
    /// Stores its argument to this event: an NBA update.
    update: Option<EventId>,
    term: Term,
}

impl Body {
    fn new(term: Term) -> Self {
        Self {
            stores: Vec::new(),
            triggers: Vec::new(),
            nbas: Vec::new(),
            others: Vec::new(),
            update: None,
            term,
        }
    }
}

/// Deterministic compute: values hash from the node, its run count and every
/// value, so equal run orders give equal effects.
#[derive(Clone)]
struct Sim {
    bodies: Vec<Body>,
    vals: Vec<u8>,
    count: Vec<u64>,
    /// Every run: node, time, argument.
    log: Vec<(NodeId, u64, Option<u8>)>,
    /// Shared with a replay chooser: runs started so far.
    runs: Rc<Cell<usize>>,
}

impl Sim {
    fn new(bodies: Vec<Body>, events: usize) -> Self {
        Self {
            count: vec![0; bodies.len()],
            bodies,
            vals: vec![2; events],
            log: Vec::new(),
            runs: Rc::new(Cell::new(0)),
        }
    }

    fn hash(&self, node: NodeId, salt: u64) -> u64 {
        let sum: u64 = self.vals.iter().map(|&v| u64::from(v)).sum();
        let mut r = Rng((u64::from(node.0) << 32)
            ^ (self.count[node.0 as usize] << 8)
            ^ salt
            ^ (sum << 40));
        r.next()
    }

    fn store(&mut self, fx: &mut impl Effects<u8>, id: EventId, v: u8) {
        let old = std::mem::replace(&mut self.vals[id.0 as usize], v);
        let edges = classify(old, v);
        if edges != EdgeSet::EMPTY {
            fx.event(id, edges);
        }
    }
}

impl Compute for Sim {
    type Arg = u8;

    fn run(&mut self, node: NodeId, arg: Option<u8>, fx: &mut impl Effects<u8>) -> Exit {
        self.runs.set(self.runs.get() + 1);
        self.log.push((node, fx.now(), arg));
        let body = self.bodies[node.0 as usize].clone();
        if let Some(id) = body.update {
            self.store(fx, id, arg.expect("an update carries its value"));
            return Exit::End;
        }
        self.count[node.0 as usize] += 1;
        for (i, &id) in body.stores.iter().enumerate() {
            let v = (self.hash(node, i as u64) % 4) as u8;
            self.store(fx, id, v);
        }
        for &id in &body.triggers {
            fx.event(id, EdgeSet::ANY);
        }
        for (i, &(upd, delay, region)) in body.nbas.iter().enumerate() {
            let v = (self.hash(node, 100 + i as u64) % 4) as u8;
            fx.schedule(upd, delay, region, Some(v));
        }
        // Copies of one node of no process may run in any order (4.7) and the
        // replay matches by node, so their argument is constant per node; a
        // dropped or misrouted argument still shows in the log.
        for &(n, delay, region) in &body.others {
            fx.schedule(n, delay, region, Some(n.0 as u8));
        }
        match body.term {
            Term::Wait(k) => Exit::Wait(k),
            Term::Yield(n, delay, region) => {
                let delay = delay.unwrap_or_else(|| self.hash(node, 200) % 2);
                // A process has one pending event, so this may vary freely.
                let v = (self.hash(node, 300) % 4) as u8;
                fx.schedule(n, delay, region, Some(v));
                Exit::Yield
            }
            Term::End => Exit::End,
            Term::FinishAt(t) if fx.now() >= t => {
                fx.finish();
                Exit::End
            }
            Term::FinishAt(_) => {
                fx.schedule(node, 1, Region::Active, None);
                Exit::Yield
            }
        }
    }
}

/// Builds a design and its bodies together, declaring facts from bodies.
#[derive(Default)]
struct Tb {
    design: Design,
    bodies: Vec<Body>,
    events: usize,
}

impl Tb {
    fn event(&mut self) -> EventId {
        self.events += 1;
        EventId(self.events as u32 - 1)
    }

    fn process(&mut self, region: Region) -> ProcessId {
        self.design.process_regions.push(region);
        ProcessId(self.design.process_regions.len() as u32 - 1)
    }

    fn node(&mut self, process: Option<ProcessId>) -> NodeId {
        self.design.nodes.push(Node {
            process,
            ..Node::default()
        });
        self.bodies.push(Body::new(Term::End));
        NodeId(self.design.nodes.len() as u32 - 1)
    }

    fn control(&mut self, events: &[(EventId, EdgeSet)], resume: NodeId) -> ControlId {
        self.design.controls.push(EventControl {
            events: events.into(),
            resume,
        });
        ControlId(self.design.controls.len() as u32 - 1)
    }

    /// Sets `n`'s body and declares its facts.
    fn def(&mut self, n: NodeId, body: Body) {
        let facts = &mut self.design.nodes[n.0 as usize];
        for &id in body.stores.iter().chain(&body.update) {
            facts.may_events.push((id, EdgeSet::ALL));
        }
        for &id in &body.triggers {
            facts.may_events.push((id, EdgeSet::ANY));
        }
        for &(target, delay, region) in body.nbas.iter().chain(&body.others) {
            let when = if delay == 0 { When::Now } else { When::Later };
            facts.may_schedule.push((target, region, when));
        }
        match body.term {
            Term::Wait(k) => facts.may_wait.push(k),
            Term::Yield(next, delay, region) => {
                let when = match delay {
                    None => When::Either,
                    Some(0) => When::Now,
                    Some(_) => When::Later,
                };
                facts.may_schedule.push((next, region, when));
            }
            Term::FinishAt(_) => facts.may_schedule.push((n, Region::Active, When::Later)),
            Term::End => {}
        }
        self.bodies[n.0 as usize] = body;
    }

    fn sim(&self) -> Sim {
        Sim::new(self.bodies.clone(), self.events)
    }
}

/// Replays a planned run: at every choice, picks the candidate whose node the
/// planned run ran next.
struct Replay {
    planned: Vec<NodeId>,
    runs: Rc<Cell<usize>>,
    mismatch: Rc<RefCell<Option<String>>>,
}

impl Choose for Replay {
    fn pick(&mut self, n: usize, node: &dyn Fn(usize) -> NodeId) -> usize {
        let at = self.runs.get();
        // A planned run cut short by a limit stops before its next pick; the
        // reference picks once more, then hits the same limit. Any further
        // run shows as a longer log.
        let Some(&want) = self.planned.get(at) else {
            return 0;
        };
        match (0..n).find(|&i| node(i) == want) {
            Some(i) => i,
            None => {
                let candidates: Vec<NodeId> = (0..n).map(node).collect();
                self.mismatch.borrow_mut().get_or_insert(format!(
                    "run {at}: planned {want:?}, reference candidates {candidates:?}"
                ));
                0
            }
        }
    }
}

/// Runs `tb` planned, replays it through the reference, and returns the
/// planned run after checking the two agree.
fn check(tb: &Tb) -> Run<Sim> {
    let plan = Plan::new(&tb.design);
    let planned = sched::run(&tb.design, &plan, tb.sim(), LIMITS);
    let sim = tb.sim();
    let mismatch = Rc::new(RefCell::new(None));
    let mut replay = Replay {
        planned: planned.compute.log.iter().map(|&(n, _, _)| n).collect(),
        runs: Rc::clone(&sim.runs),
        mismatch: Rc::clone(&mismatch),
    };
    let reference = simulate(&tb.design, sim, &mut replay, LIMITS);
    if let Some(m) = mismatch.borrow().as_ref() {
        panic!("not a run the reference allows: {m}");
    }
    assert_eq!(planned.compute.log, reference.compute.log, "runs differ");
    assert_eq!(planned.result, reference.result, "outcomes differ");
    assert_eq!(planned.time, reference.time, "end times differ");
    planned
}

/// A random valid design: processes in Active or Reactive whose nodes store,
/// trigger, schedule NBA updates and nodes of no process into every region,
/// and end by waiting, by `#0`/`#d`/`#(d)`, or by ending; a process that
/// finishes at time 30; final procedures.
fn random(seed: u64) -> Tb {
    let mut rng = Rng(seed);
    let mut tb = Tb::default();
    let events: Vec<EventId> = (0..1 + rng.below(5)).map(|_| tb.event()).collect();
    let pick = |rng: &mut Rng| events[rng.below(events.len() as u64) as usize];
    let updates: Vec<NodeId> = events
        .iter()
        .map(|&e| {
            let n = tb.node(None);
            let mut body = Body::new(Term::End);
            body.update = Some(e);
            tb.def(n, body);
            n
        })
        .collect();
    // Nodes of no process, scheduled into a region (and a delay) of their own.
    let regions = [
        (Region::Preponed, 1),
        (Region::PreActive, 1),
        (Region::Active, 0),
        (Region::Inactive, 0),
        (Region::PreNba, 0),
        (Region::PostNba, 0),
        (Region::PreObserved, 0),
        (Region::Observed, 0),
        (Region::PostObserved, 0),
        (Region::Reactive, 0),
        (Region::ReInactive, 0),
        (Region::PreReNba, 0),
        (Region::PostReNba, 0),
        (Region::PrePostponed, 0),
        (Region::Postponed, 0),
    ];
    let others: Vec<(NodeId, u64, Region)> = regions
        .iter()
        .map(|&(region, delay)| {
            let n = tb.node(None);
            let mut body = Body::new(Term::End);
            // Rare writes and schedules in the Postponed region exercise its
            // errors.
            if region != Region::Postponed || rng.below(8) == 0 {
                body.stores
                    .extend((0..rng.below(2)).map(|_| pick(&mut rng)));
            }
            if region == Region::Postponed && rng.below(8) == 0 {
                body.nbas.push((updates[0], 0, Region::Nba));
            }
            tb.def(n, body);
            (n, delay, region)
        })
        .collect();
    // Without a finishing process a run can also end quiescent.
    if rng.below(2) == 0 {
        let timer = tb.process(Region::Active);
        let t = tb.node(Some(timer));
        tb.design.initial.push(t);
        tb.def(t, Body::new(Term::FinishAt(30)));
    }
    for _ in 0..1 + rng.below(6) {
        let region = if rng.below(4) == 0 {
            Region::Reactive
        } else {
            Region::Active
        };
        let p = tb.process(region);
        let segments: Vec<NodeId> = (0..1 + rng.below(4)).map(|_| tb.node(Some(p))).collect();
        tb.design.initial.push(segments[0]);
        for (i, &n) in segments.iter().enumerate() {
            let next = segments[(i + 1) % segments.len()];
            let term = match rng.below(12) {
                0..=4 => {
                    let masks = [EdgeSet::ANY, EdgeSet::POS, EdgeSet::NEG, EdgeSet::EDGE];
                    let waits: Vec<(EventId, EdgeSet)> = (0..1 + rng.below(2))
                        .map(|_| (pick(&mut rng), masks[rng.below(4) as usize]))
                        .collect();
                    Term::Wait(tb.control(&waits, next))
                }
                5 => {
                    let zero = if region == Region::Reactive {
                        Region::ReInactive
                    } else {
                        Region::Inactive
                    };
                    Term::Yield(next, Some(0), zero)
                }
                6 => Term::Yield(next, Some(0), region),
                // Now and then a delay past the last time (TimeOverflow).
                7 => match rng.below(50) {
                    0 => Term::Yield(next, Some(u64::MAX), region),
                    _ => Term::Yield(next, Some(1 + rng.below(3)), region),
                },
                8 => Term::Yield(next, None, region),
                // A continuation in a region processes do not usually resume
                // in.
                9 => {
                    let odd = [
                        if region == Region::Reactive {
                            Region::ReNba
                        } else {
                            Region::Nba
                        },
                        Region::Observed,
                        Region::PrePostponed,
                        Region::Postponed,
                    ];
                    Term::Yield(next, Some(0), odd[rng.below(4) as usize])
                }
                _ => Term::End,
            };
            let mut body = Body::new(term);
            body.stores
                .extend((0..rng.below(3)).map(|_| pick(&mut rng)));
            if rng.below(5) == 0 {
                body.triggers.push(pick(&mut rng));
            }
            let nba = if region == Region::Reactive {
                Region::ReNba
            } else {
                Region::Nba
            };
            for _ in 0..rng.below(3) {
                let e = rng.below(events.len() as u64) as usize;
                let delay = if rng.below(3) == 0 {
                    1 + rng.below(2)
                } else {
                    0
                };
                body.nbas.push((updates[e], delay, nba));
            }
            for _ in 0..rng.below(2) {
                body.others
                    .push(others[rng.below(others.len() as u64) as usize]);
            }
            tb.def(n, body);
        }
    }
    for _ in 0..rng.below(3) {
        let f = tb.node(None);
        // Now and then a final procedure calls $finish (9.2.3).
        let mut body = Body::new(match rng.below(4) {
            0 => Term::FinishAt(0),
            _ => Term::End,
        });
        body.stores.push(pick(&mut rng));
        tb.def(f, body);
        tb.design.finals.push(f);
    }
    tb
}

#[test]
fn random_designs_run_as_the_reference_allows() {
    let mut ends = std::collections::BTreeMap::new();
    for seed in 0..3_000 {
        let run = std::panic::catch_unwind(|| check(&random(seed)))
            .unwrap_or_else(|_| panic!("seed {seed}"));
        let end = match run.result {
            Ok(End::Finish) => "finish",
            Ok(End::Quiescent) => "quiescent",
            Err(Error::SlotLimit) => "slot limit",
            Err(Error::RunLimit) => "run limit",
            Err(Error::PostponedWrite(_)) => "postponed write",
            Err(Error::PostponedSchedule(..)) => "postponed schedule",
            Err(Error::TimeOverflow(_)) => "time overflow",
        };
        *ends.entry(end).or_insert(0) += 1;
    }
    // The generator reaches each way a run ends but the run limit, which
    // needs longer runs than these.
    for end in [
        "finish",
        "quiescent",
        "slot limit",
        "postponed write",
        "postponed schedule",
        "time overflow",
    ] {
        assert!(ends.contains_key(end), "never reached {end}: {ends:?}");
    }
}

/// Forward progress: two processes waking each other forever at low rank do
/// not keep a pending `$finish` of higher rank from running. The reference
/// allows running it at any point (4.7); lowest rank first would never.
#[test]
fn a_zero_delay_loop_does_not_starve_finish() {
    let mut tb = Tb::default();
    let (a, b) = (tb.event(), tb.event());
    let f = tb.process(Region::Active);
    let finish = tb.node(Some(f));
    tb.design.initial.push(finish);
    tb.def(finish, Body::new(Term::FinishAt(0)));
    // x triggers a and waits on b; y triggers b and waits on a.
    let px = tb.process(Region::Active);
    let x = tb.node(Some(px));
    let py = tb.process(Region::Active);
    let y = tb.node(Some(py));
    tb.design.initial.extend([x, y]);
    let kx = tb.control(&[(b, EdgeSet::ANY)], x);
    let ky = tb.control(&[(a, EdgeSet::ANY)], y);
    let mut bx = Body::new(Term::Wait(kx));
    bx.triggers.push(a);
    tb.def(x, bx);
    let mut by = Body::new(Term::Wait(ky));
    by.triggers.push(b);
    tb.def(y, by);
    let rank = Plan::new(&tb.design).rank;
    assert!(rank[finish.0 as usize] > rank[x.0 as usize].max(rank[y.0 as usize]));
    let run = check(&tb);
    assert_eq!((run.result, run.time), (Ok(End::Finish), 0));
}

/// Ranks run producers first: a consumer woken by two producers in one slot
/// runs once, after both.
#[test]
fn a_consumer_runs_once_after_its_producers() {
    let mut tb = Tb::default();
    let (x, y) = (tb.event(), tb.event());
    // c waits on x and y; q waits on x and triggers y; p triggers x at time 1.
    let pc = tb.process(Region::Active);
    let c0 = tb.node(Some(pc));
    let c1 = tb.node(Some(pc));
    tb.design.initial.push(c0);
    let kc = tb.control(&[(x, EdgeSet::ANY), (y, EdgeSet::ANY)], c1);
    tb.def(c0, Body::new(Term::Wait(kc)));
    tb.def(c1, Body::new(Term::Wait(kc)));
    let pq = tb.process(Region::Active);
    let q0 = tb.node(Some(pq));
    let q1 = tb.node(Some(pq));
    tb.design.initial.push(q0);
    let kq = tb.control(&[(x, EdgeSet::ANY)], q1);
    tb.def(q0, Body::new(Term::Wait(kq)));
    let mut bq = Body::new(Term::Wait(kq));
    bq.triggers.push(y);
    tb.def(q1, bq);
    let pp = tb.process(Region::Active);
    let p0 = tb.node(Some(pp));
    let p1 = tb.node(Some(pp));
    tb.design.initial.push(p0);
    tb.def(p0, Body::new(Term::Yield(p1, Some(1), Region::Active)));
    let mut bp = Body::new(Term::End);
    bp.triggers.push(x);
    tb.def(p1, bp);
    let run = check(&tb);
    let at_one: Vec<NodeId> = run
        .compute
        .log
        .iter()
        .filter(|&&(_, t, _)| t == 1)
        .map(|&(n, _, _)| n)
        .collect();
    assert_eq!(at_one, [p1, q1, c1]);
}
