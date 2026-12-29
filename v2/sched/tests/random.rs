// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! Random designs: what a schedule runs is what the reference allows.
//!
//! A design is facts alone. Compute does anything its facts allow, chosen by
//! a seeded stream, so one design runs in many ways and takes branches a
//! script would not. The reference then has to be able to make the same runs
//! in the same order, and `execute` checks what every state claims. Both use
//! one engine for a run's effects, so a wrong rule there does not show.
//!
//! A design and its runs follow from its number. `RANDOM_DESIGNS` is how many
//! designs each test tries. A failure prints the number, and
//! `RANDOM_FIRST=<number> RANDOM_DESIGNS=1` tries it alone.

use std::cell::RefCell;
use std::num::NonZeroU64;
use std::panic::{AssertUnwindSafe, catch_unwind, resume_unwind};
use std::rc::Rc;

use sched::{Plan, Schedule, Settings, execute};
use sched_model::{
    Candidate, Choose, Compute, ControlId, Delay, Design, EdgeSet, Effects, EventControl, EventId,
    Exit, Few, InstanceId, Limits, Node, NodeId, ProcessId, Region, Spawns, simulate,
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

    fn percent(&mut self, p: u64) -> bool {
        self.below(100) < p
    }

    fn shuffle<T>(&mut self, list: &mut [T]) {
        for i in (1..list.len()).rev() {
            list.swap(i, self.below(i as u64 + 1) as usize);
        }
    }
}

/// A run: its node, instance, argument and time.
type Ran = (NodeId, Option<InstanceId>, Option<u8>, u64);

/// The runs `execute` made, and how many of them the reference has made too.
type Runs = Rc<RefCell<(Vec<Ran>, usize)>>;

/// Does anything the facts allow. What it does depends on the seed and on the
/// order of the runs alone, so it does the same when they are replayed.
struct Any<'d> {
    design: &'d Design,
    rng: Rng,
    /// How likely an effect that need not happen does, in percent.
    lively: u64,
    /// Every instance started, with its template.
    instances: Vec<(ProcessId, InstanceId)>,
    /// The time of the last run, and how many there were at that time. After
    /// many, few effects happen, or most runs would end in a zero-delay loop.
    slot: (u64, u32),
    runs: Runs,
    replaying: bool,
}

impl<'d> Any<'d> {
    fn new(design: &'d Design, seed: u64, runs: &Runs, replaying: bool) -> Self {
        let mut rng = Rng(seed);
        let started = |&n: &NodeId| {
            let p = template(design, n);
            (p, InstanceId(u64::from(p.0)))
        };
        Self {
            design,
            lively: rng.pick(&[30, 60, 90, 100]),
            rng,
            instances: design.initial.iter().map(started).collect(),
            slot: (0, 0),
            runs: runs.clone(),
            replaying,
        }
    }

    fn delay(&mut self, delay: Delay, quiet: bool) -> u64 {
        match delay {
            Delay::Zero => 0,
            Delay::Const(d) => d.get(),
            Delay::Dynamic => u64::from(quiet) + self.rng.below(5),
        }
    }
}

enum Act {
    Event(EventId, EdgeSet),
    Schedule(NodeId, Region, Delay),
    Spawn(NodeId),
    Interrupt(ProcessId, Option<NodeId>),
}

impl Compute for Any<'_> {
    type Arg = u8;

    fn run(
        &mut self,
        node: NodeId,
        me: Option<InstanceId>,
        arg: Option<u8>,
        fx: &mut impl Effects<u8>,
    ) -> Exit {
        let now = fx.now();
        {
            let mut runs = self.runs.borrow_mut();
            let (list, replayed) = &mut *runs;
            if self.replaying {
                let next = list.get(*replayed);
                assert_eq!(next, Some(&(node, me, arg, now)), "run {replayed} differs");
                *replayed += 1;
            } else {
                list.push((node, me, arg, now));
            }
        }
        self.slot = (
            now,
            if self.slot.0 == now {
                self.slot.1 + 1
            } else {
                1
            },
        );
        let quiet = self.slot.1 > 20;
        let lively = if quiet { 10 } else { self.lively };
        let design = self.design;
        let facts = &design.nodes[node.0 as usize];
        let own = |m: NodeId| design.nodes[m.0 as usize].process.is_some();

        let mut acts = Vec::new();
        for &(e, kinds) in &facts.may_events {
            if self.rng.percent(lively) {
                let edge = self.rng.pick(&[EdgeSet::EMPTY, EdgeSet::POS, EdgeSet::NEG]);
                let edge = if kinds.contains(edge) {
                    edge
                } else {
                    EdgeSet::EMPTY
                };
                acts.push(Act::Event(e, EdgeSet::ANY | edge));
            }
        }
        for &(m, region, delay) in &facts.may_schedule {
            if !own(m) && self.rng.percent(lively) {
                acts.push(Act::Schedule(m, region, delay));
            }
        }
        for &(m, count) in &facts.may_spawn {
            let n = match count {
                Spawns::Always => 1,
                Spawns::Once => u64::from(self.rng.percent(lively)),
                Spawns::Many if quiet => 0,
                Spawns::Many => self.rng.below(3),
            };
            acts.extend((0..n).map(|_| Act::Spawn(m)));
        }
        for &m in &facts.may_interrupt {
            if self.rng.percent(lively) {
                acts.push(Act::Interrupt(template(design, m), Some(m)));
            }
        }
        for &p in &facts.may_kill {
            if self.rng.percent(lively) {
                acts.push(Act::Interrupt(p, None));
            }
        }

        let mut exits: Vec<(Exit, Option<Act>)> = Vec::new();
        for &k in &facts.may_wait {
            exits.push((Exit::Wait(k), None));
        }
        for &(m, region, delay) in &facts.may_schedule {
            if own(m) && (!quiet || delay.may_be_later()) {
                exits.push((Exit::Yield, Some(Act::Schedule(m, region, delay))));
            }
        }
        if me.is_none() || facts.may_end {
            exits.push((Exit::End, None));
        }
        let finish = facts.may_finish && self.rng.percent(20);
        let mut exit = Exit::End;
        if exits.is_empty() {
            // Late in a slot, only a zero delay is left.
            let zero = facts.may_schedule.iter().find(|&&(m, ..)| own(m));
            let &(m, region, delay) = zero.expect("a segment has a way out");
            exits.push((Exit::Yield, Some(Act::Schedule(m, region, delay))));
        }
        if !finish {
            let chosen = self.rng.below(exits.len() as u64) as usize;
            let (way, act) = exits.swap_remove(chosen);
            exit = way;
            acts.extend(act);
        }
        self.rng.shuffle(&mut acts);
        if finish {
            acts.truncate(self.rng.below(acts.len() as u64 + 1) as usize);
        }

        for act in acts {
            match act {
                Act::Event(e, kinds) => fx.event(e, kinds),
                Act::Schedule(m, region, delay) => {
                    let delay = self.delay(delay, quiet);
                    let arg = carries(design, m).then(|| self.rng.below(200) as u8);
                    fx.schedule(m, delay, region, arg);
                }
                Act::Spawn(m) => {
                    let i = fx.spawn(m);
                    self.instances.push((template(design, m), i));
                }
                Act::Interrupt(p, then) => {
                    let others = self
                        .instances
                        .iter()
                        .filter(|&&(q, i)| q == p && Some(i) != me);
                    let others: Vec<InstanceId> = others.map(|&(_, i)| i).collect();
                    // The youngest is the likeliest to be alive.
                    let recent = &others[others.len().saturating_sub(3)..];
                    if !recent.is_empty() {
                        fx.interrupt(self.rng.pick(recent), then);
                    }
                }
            }
        }
        if finish {
            fx.finish();
        }
        exit
    }
}

fn template(design: &Design, n: NodeId) -> ProcessId {
    design.nodes[n.0 as usize]
        .process
        .expect("a process segment")
}

/// Whether `n`'s events carry an argument: a node of no process with an odd
/// number, which the designs schedule only into nonblocking assignment
/// regions. Elsewhere two of its events may run in either order (4.7), and an
/// argument would tell them apart.
fn carries(design: &Design, n: NodeId) -> bool {
    design.nodes[n.0 as usize].process.is_none() && n.0 % 2 == 1
}

/// Picks the next recorded run. Stale events go first: they run nothing.
struct Follow(Runs);

impl Choose for Follow {
    fn pick(&mut self, n: usize, candidate: &dyn Fn(usize) -> Candidate) -> usize {
        let runs = self.0.borrow();
        // Past the last run, only a limit stops the reference.
        let Some(&(node, instance, ..)) = runs.0.get(runs.1) else {
            return 0;
        };
        let next = |&i: &usize| {
            let c = candidate(i);
            c.node == node && c.instance == instance
        };
        (0..n)
            .find(|&i| !candidate(i).live)
            .or_else(|| (0..n).find(next))
            .unwrap_or_else(|| panic!("the reference cannot run {node:?} {instance:?} next"))
    }
}

fn replay(design: &Design, schedule: &Schedule, seed: u64) {
    let limits = Limits {
        runs: 250,
        runs_per_slot: 60,
    };
    let runs = Runs::default();
    let run = execute(
        design,
        schedule,
        Any::new(design, seed, &runs, false),
        limits,
    );
    let compute = Any::new(design, seed, &runs, true);
    let reference = simulate(design, compute, &mut Follow(runs.clone()), limits);
    assert_eq!(runs.borrow().1, runs.borrow().0.len(), "runs missing");
    assert_eq!((run.result, run.time), (reference.result, reference.time));
}

/// Tries the designs `make` gives for a range of numbers, each planned once
/// and run eight times.
fn try_designs(make: fn(&mut Rng) -> Design) {
    let setting = |name: &str, default: u64| match std::env::var(name) {
        Ok(value) => value.parse().expect("a number"),
        Err(_) => default,
    };
    let first = setting("RANDOM_FIRST", 0);
    let last = first + setting("RANDOM_DESIGNS", 500);
    let threads = std::thread::available_parallelism().map_or(1, |n| n.get().min(4)) as u64;
    let attempt = |number: u64| {
        let mut rng = Rng(number.wrapping_mul(0x1234_5678_9abc_def1));
        let design = make(&mut rng);
        design.validate();
        let settings = Settings {
            settle: 1 + rng.below(3) as u32,
            cap: rng.pick(&[1, 2, 4, 8, 30, 300, 300]),
            sources: rng.pick(&[0, 1, 2, 64, 64]),
        };
        let tried = catch_unwind(AssertUnwindSafe(|| {
            let schedule = Schedule::new(&design, &Plan::new(&design), &settings);
            // A pass of each of the 17 regions, and a slot's end.
            let most = 2 * settings.cap + 18;
            assert!(schedule.graphs.iter().all(|g| g.states.len() <= most));
            for run in 0..8 {
                replay(&design, &schedule, number * 8 + run);
            }
        }));
        if let Err(panic) = tried {
            eprintln!("design {number}, {settings:?}: {design:#?}");
            resume_unwind(panic);
        }
    };
    std::thread::scope(|scope| {
        for t in 0..threads {
            scope.spawn(move || {
                (first + t..last)
                    .step_by(threads as usize)
                    .for_each(attempt)
            });
        }
    });
}

/// A design under construction.
struct Build<'r> {
    rng: &'r mut Rng,
    design: Design,
    events: u64,
    /// How likely a delay is one the facts leave open, in percent.
    dynamic: u64,
    longest: u64,
}

impl Build<'_> {
    fn facts(&mut self, n: NodeId) -> &mut Node {
        &mut self.design.nodes[n.0 as usize]
    }

    fn node(&mut self, process: Option<ProcessId>) -> NodeId {
        self.design.nodes.push(Node {
            process,
            ..Node::default()
        });
        NodeId(self.design.nodes.len() as u32 - 1)
    }

    fn template(&mut self, region: Region, segments: u64) -> Vec<NodeId> {
        self.design.process_regions.push(region);
        let p = ProcessId(self.design.process_regions.len() as u32 - 1);
        (0..segments).map(|_| self.node(Some(p))).collect()
    }

    fn event(&mut self) -> EventId {
        EventId(self.rng.below(self.events) as u32)
    }

    /// A control resuming at `resume`, on one event or on two.
    fn control(&mut self, resume: NodeId) -> ControlId {
        let mut events = Few::new();
        for _ in 0..self.rng.pick(&[1, 1, 1, 2]) {
            let kinds = self
                .rng
                .pick(&[EdgeSet::ANY, EdgeSet::ANY, EdgeSet::POS, EdgeSet::NEG]);
            events.push((self.event(), kinds));
        }
        self.design.controls.push(EventControl { events, resume });
        ControlId(self.design.controls.len() as u32 - 1)
    }

    /// A delay into `region`; Preponed and Pre-Active take only a constant.
    fn delay(&mut self, region: Region) -> Delay {
        let early = matches!(region, Region::Preponed | Region::PreActive);
        if !early && self.rng.percent(self.dynamic) {
            return Delay::Dynamic;
        }
        let d = self.rng.below(self.longest + 1) + u64::from(early);
        NonZeroU64::new(d).map_or(Delay::Zero, Delay::Const)
    }

    fn schedule(&mut self, by: NodeId, m: NodeId, region: Region) {
        let site = (m, region, self.delay(region));
        self.facts(by).may_schedule.push(site);
    }

    fn spawn(&mut self, by: NodeId, m: NodeId, counts: &[Spawns]) {
        let count = self.rng.pick(counts);
        let spawns = &mut self.facts(by).may_spawn;
        if spawns.iter().all(|&(target, _)| target != m) {
            spawns.push((m, count));
        }
    }
}

/// Everything facts can say, in any combination.
fn anything(rng: &mut Rng) -> Design {
    use Region::*;
    use Spawns::*;
    let mut b = Build {
        events: 1 + rng.below(3),
        dynamic: rng.pick(&[0, 15, 40]),
        longest: rng.pick(&[1, 3, 3, 10]),
        rng,
        design: Design::default(),
    };
    let free: Vec<NodeId> = (0..b.rng.below(4)).map(|_| b.node(None)).collect();
    let templates: Vec<Vec<NodeId>> = (0..1 + b.rng.below(5))
        .map(|_| {
            let region = b.rng.pick(&[Active, Active, Active, Reactive]);
            let segments = 1 + b.rng.below(4);
            b.template(region, segments)
        })
        .collect();
    for (i, t) in templates.iter().enumerate() {
        if i == 0 || b.rng.percent(50) {
            b.design.initial.push(t[0]);
        }
    }
    let moves = b.rng.pick(&[0, 10, 30]);
    let kills = b.rng.pick(&[0, 10, 30]);
    let spawns = b.rng.pick(&[0, 25, 50, 80]);
    let writes = b.rng.pick(&[20, 50]);
    // How likely a segment goes back, or on to any region.
    let back = b.rng.pick(&[0, 10, 40]);
    let astray = b.rng.pick(&[0, 0, 20]);
    let process = |n: NodeId| templates.iter().position(|t| t.contains(&n));
    for n in (0..b.design.nodes.len() as u32).map(NodeId) {
        for _ in 0..2 {
            if b.rng.percent(writes) {
                let kinds = [EdgeSet::ALL, EdgeSet::ANY, EdgeSet::ANY | EdgeSet::POS];
                let written = (b.event(), b.rng.pick(&kinds));
                b.facts(n).may_events.push(written);
            }
        }
        if !free.is_empty() && b.rng.percent(35) {
            let m = b.rng.pick(&free);
            let region = if carries(&b.design, m) {
                b.rng.pick(&[Nba, Nba, ReNba])
            } else {
                b.rng.pick(&[
                    Preponed,
                    PreActive,
                    Active,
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
                ])
            };
            b.schedule(n, m, region);
        }
        for _ in 0..2 {
            if b.rng.percent(if process(n).is_some() { spawns } else { 8 }) {
                let t = b.rng.below(templates.len() as u64) as usize;
                let first = b.rng.percent(80);
                let m = if first {
                    templates[t][0]
                } else {
                    b.rng.pick(&templates[t])
                };
                b.spawn(n, m, &[Always, Always, Once, Many]);
            }
        }
        if b.rng.percent(moves) {
            let t = b.rng.below(templates.len() as u64) as usize;
            let m = b.rng.pick(&templates[t]);
            b.facts(n).may_interrupt.push(m);
        }
        if b.rng.percent(kills) {
            let p = ProcessId(b.rng.below(templates.len() as u64) as u32);
            b.facts(n).may_kill.push(p);
        }
        b.facts(n).may_finish = b.rng.percent(4);
        let Some(p) = process(n) else { continue };
        let region = b.design.process_regions[p];
        let segments = &templates[p];
        let after = segments.iter().position(|&m| m == n).expect("a segment") + 1;
        for _ in 0..b.rng.pick(&[1, 1, 2, 3]) {
            let next = if b.rng.percent(back) {
                b.rng.pick(segments)
            } else if after < segments.len() {
                b.rng.pick(&segments[after..])
            } else {
                b.facts(n).may_end = true;
                continue;
            };
            match b.rng.below(10) {
                0..=3 => {
                    let k = b.control(next);
                    b.facts(n).may_wait.push(k);
                }
                4..=8 => {
                    let inactive = if region == Active {
                        Inactive
                    } else {
                        ReInactive
                    };
                    let into = if b.rng.percent(astray) {
                        b.rng
                            .pick(&[Nba, Nba, ReNba, Observed, PrePostponed, Postponed])
                    } else {
                        b.rng.pick(&[region, region, inactive])
                    };
                    b.schedule(n, next, into);
                }
                _ => b.facts(n).may_end = true,
            }
        }
    }
    if b.rng.percent(25) {
        for _ in 0..2 {
            let f = b.node(None);
            b.facts(f).may_finish = b.rng.percent(30);
            b.design.finals.push(f);
        }
    }
    b.design
}

/// A process sure to fork, in the slot in which others, forked beside it, wake
/// one another and may stop it. The writes and controls that decide in which
/// order the planner takes them, or tie them into a loop, are random.
fn a_sure_fork_beside_what_may_stop_it(rng: &mut Rng) -> Design {
    use Region::*;
    use Spawns::*;
    let mut b = Build {
        events: 1 + rng.below(3),
        dynamic: rng.pick(&[0, 0, 25]),
        longest: 0,
        rng,
        design: Design::default(),
    };
    let update = b.rng.percent(50).then(|| b.node(None));
    // Numbered in a random order, as the planner goes by number where nothing
    // else decides.
    let mut roles = [0, 1, 2, 3, 4];
    b.rng.shuffle(&mut roles);
    let mut segments = [const { Vec::new() }; 5];
    let mut ids = [ProcessId(0); 5];
    for (i, &role) in roles.iter().enumerate() {
        let region = if role == 4 && b.rng.percent(50) {
            Reactive
        } else {
            Active
        };
        let n = [2, 2 + b.rng.below(3), 2 + b.rng.below(2), 3, 2][role];
        segments[role] = b.template(region, n);
        ids[role] = ProcessId(i as u32);
        if [100, 20, 60, 100, 0][role] > b.rng.below(100) {
            b.design.initial.push(segments[role][0]);
        }
    }
    let [spawner, crew, others, forker, child] = segments;
    let forks = ids[3];
    let astray = b.rng.pick(&[0, 0, 35]);
    let one = Delay::Const(NonZeroU64::MIN);
    // On to `m`, in the same slot or, from the first segment, at 1.
    let go = |b: &mut Build, n: NodeId, m: NodeId, at_1: bool| {
        let region = if b.rng.percent(astray) {
            Nba
        } else {
            b.rng.pick(&[Active, Active, Active, Active, Inactive])
        };
        let delay = match b.delay(region) {
            Delay::Zero if at_1 => one,
            delay => delay,
        };
        b.facts(n).may_schedule.push((m, region, delay));
    };
    let write = |b: &mut Build, n: NodeId| {
        let e = b.event();
        b.facts(n).may_events.push((e, EdgeSet::ANY));
    };

    go(&mut b, spawner[0], spawner[1], true);
    b.spawn(spawner[1], crew[0], &[Many, Many, Always, Once]);
    if b.rng.percent(40) {
        b.spawn(spawner[1], others[0], &[Many, Many, Always, Once]);
    }
    if b.rng.percent(30) {
        write(&mut b, spawner[1]);
    }
    b.facts(spawner[1]).may_end = true;
    if let Some(u) = update {
        write(&mut b, u);
        if b.rng.percent(30) {
            b.facts(u).may_kill.push(forks);
        }
        let region = b.rng.pick(&[Nba, Active]);
        b.facts(spawner[1])
            .may_schedule
            .push((u, region, Delay::Zero));
    }
    for (list, starts_at_1) in [(&crew, false), (&others, true)] {
        for (i, &n) in list.iter().enumerate() {
            let next = list.get(i + 1).copied();
            if b.rng.percent(55) {
                write(&mut b, n);
            }
            if next.is_none() || b.rng.percent(15) {
                match b.rng.below(4) {
                    0 | 1 => b.facts(n).may_kill.push(forks),
                    2 => {
                        let m = b.rng.pick(&forker);
                        b.facts(n).may_interrupt.push(m);
                    }
                    _ => {
                        let p = b.rng.pick(&[ids[1], ids[2]]);
                        b.facts(n).may_kill.push(p);
                    }
                }
            }
            let next = match next {
                Some(next) => next,
                None if b.rng.percent(80) => {
                    b.facts(n).may_end = true;
                    continue;
                }
                None => b.rng.pick(list),
            };
            let late = starts_at_1 && i == 0;
            if b.rng.percent(if late { 30 } else { 70 }) {
                let k = b.control(next);
                b.facts(n).may_wait.push(k);
            } else {
                go(&mut b, n, next, late);
            }
        }
    }
    go(&mut b, forker[0], forker[1], true);
    let fork = b.rng.pick(&[forker[1], forker[1], forker[2]]);
    if fork == forker[2] {
        go(&mut b, forker[1], fork, false);
    } else {
        b.facts(forker[2]).may_end = true;
    }
    b.spawn(fork, child[0], &[Always]);
    b.facts(fork).may_end = true;
    if b.rng.percent(60) {
        b.control(fork);
    }
    if b.rng.percent(35) {
        // One loop through the crew and the fork.
        let ring = [crew[0], crew[1], fork];
        for i in 0..3 {
            let e = EventId((b.events + i) as u32);
            b.facts(ring[i as usize]).may_events.push((e, EdgeSet::ANY));
            b.design.controls.push(EventControl {
                events: [(e, EdgeSet::ANY)].into_iter().collect(),
                resume: ring[(i as usize + 1) % 3],
            });
        }
    }
    b.facts(child[0]).may_schedule.push((child[1], Active, one));
    b.facts(child[1]).may_end = true;
    b.design
}

#[test]
fn any_design_runs_as_the_reference_allows() {
    try_designs(anything);
}

#[test]
fn a_fork_something_may_stop_runs_as_the_reference_allows() {
    try_designs(a_sure_fork_beside_what_may_stop_it);
}
