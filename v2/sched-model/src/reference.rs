// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! The 4.5 reference algorithm: [`crate::engine`] over a store that holds
//! every region of the current slot and every later slot. Choices the LRM
//! leaves open (4.7, 9.2.3) go to a [`Choose`], so one design can be run under
//! many legal orders.
//!
//! Cost: a pick is O(1); a schedule O(1), or O(log slots) into a later slot;
//! an interrupt O(1) amortized, or O(log slots) amortized when the event it
//! leaves behind waits in a later slot. Memory is the design plus the live instances
//! and the events in flight, no more than half of a later slot's events left
//! stale by interrupts; the scheduler keeps no history, since compute sees
//! every run and every event it reports.

use std::collections::{BTreeMap, VecDeque};

use crate::engine::{Candidate, Event, Exec, Queues, Run, simulate_with};
use crate::{Compute, Design, Limits, Node, Region};

/// Picks among the events the LRM lets run next.
pub trait Choose {
    /// Returns an index below `n`, which is at least 2; `candidate(i)` is
    /// candidate `i`. Candidate 0 is the oldest NBA update if the region holds
    /// one, else the oldest event.
    fn pick(&mut self, n: usize, candidate: &dyn Fn(usize) -> Candidate) -> usize;
}

/// Always picks candidate 0: NBA updates first, then events in the order
/// they were scheduled.
#[derive(Clone, Copy, Debug, Default)]
pub struct Fifo;

impl Choose for Fifo {
    fn pick(&mut self, _: usize, _: &dyn Fn(usize) -> Candidate) -> usize {
        0
    }
}

/// Picks pseudo-randomly from a seed with SplitMix64 (Steele, Lea and Flood,
/// "Fast splittable pseudorandom number generators", OOPSLA 2014; constants
/// as in Vigna's reference `splitmix64.c` and Java's `SplittableRandom`). The
/// state is a counter, so every seed gives a full-period stream.
#[derive(Clone, Copy, Debug)]
pub struct Seeded(u64);

impl Seeded {
    /// A chooser for `seed`; every seed is valid.
    pub fn new(seed: u64) -> Self {
        Self(seed)
    }
}

impl Choose for Seeded {
    fn pick(&mut self, n: usize, _: &dyn Fn(usize) -> Candidate) -> usize {
        self.0 = self.0.wrapping_add(0x9e37_79b9_7f4a_7c15);
        let mut z = self.0;
        z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
        z ^= z >> 31;
        (z % n as u64) as usize
    }
}

/// Simulates `design` with `compute`, taking every open choice from `choose`.
///
/// # Panics
///
/// If `design` is malformed ([`Design::validate`]) or a run leaves its node's
/// facts: an undeclared event or schedule, a control not in `may_wait`, more or
/// fewer spawns at a target than its [`crate::Spawns`] allows, or an
/// [`crate::Exit`] that disagrees with the run's schedules.
pub fn simulate<C: Compute>(
    design: &Design,
    compute: C,
    choose: &mut dyn Choose,
    limits: Limits,
) -> Run<C> {
    let queues = RefQueues {
        slot: std::array::from_fn(|_| Queue::default()),
        later: BTreeMap::new(),
        choose,
    };
    simulate_with(design, queues, compute, limits)
}

/// The events of one region, each with the region it was scheduled into. 4.5
/// moves the events of the active and reactive region sets into Active and
/// Reactive to run them, but an event's code runs in its own region (4.4.3.5
/// restricts what Pre-Observed code may do). Nonblocking assignment updates
/// are kept apart, in creation order (4.6 b); every other event in
/// scheduling order.
struct Queue<A> {
    nba: VecDeque<(Region, Event<A>)>,
    other: VecDeque<(Region, Event<A>)>,
}

impl<A> Default for Queue<A> {
    fn default() -> Self {
        Self {
            nba: VecDeque::new(),
            other: VecDeque::new(),
        }
    }
}

impl<A> Queue<A> {
    fn is_empty(&self) -> bool {
        self.nba.is_empty() && self.other.is_empty()
    }
}

/// The events of a later time slot, in creation order, with their regions; a
/// flat list, since a full slot per distinct time would cost every region's
/// queues. `stale` counts the events an interrupt left behind, which are
/// compacted away once they are half the list, so stale events never
/// outnumber live ones: an instance killed long before its timeout costs
/// nothing until then.
struct Later<A> {
    events: Vec<(Region, Event<A>)>,
    stale: usize,
}

/// The reference's store: the current slot's regions, the later slots, and
/// the chooser.
struct RefQueues<'c, A> {
    slot: [Queue<A>; Region::COUNT],
    /// Indexed by time.
    later: BTreeMap<u64, Later<A>>,
    choose: &'c mut dyn Choose,
}

impl<A> RefQueues<'_, A> {
    /// 4.5 "E = any event from region", except that nonblocking assignment
    /// updates are performed in the order they were created (4.6 b).
    ///
    /// Interpretation: 4.6 b orders the updates among themselves only. An
    /// evaluation event an update scheduled, or any other event moved into
    /// the region, may run between two updates.
    ///
    /// The candidates are the oldest update, if any, then every other event in
    /// scheduling order. A pick of another event swaps it with the oldest, so
    /// [`Fifo`] keeps scheduling order and every pick is O(1).
    fn next(
        &mut self,
        region: Region,
        live: &dyn Fn(&Event<A>) -> bool,
    ) -> Option<(Region, Event<A>)> {
        let queue = &self.slot[region.index()];
        let has_nba = usize::from(!queue.nba.is_empty());
        let n = has_nba + queue.other.len();
        if n == 0 {
            return None;
        }
        let candidate = |i: usize| {
            let (_, event) = match i.checked_sub(has_nba) {
                None => &queue.nba[0],
                Some(j) => &queue.other[j],
            };
            event.candidate(live(event))
        };
        let k = pick(self.choose, n, &candidate);
        let queue = &mut self.slot[region.index()];
        if k < has_nba {
            return queue.nba.pop_front();
        }
        queue.other.swap(0, k - has_nba);
        queue.other.pop_front()
    }
}

/// An index below `n` from the chooser, if there is a choice.
fn pick(choose: &mut dyn Choose, n: usize, candidate: &dyn Fn(usize) -> Candidate) -> usize {
    if n == 1 {
        return 0;
    }
    let k = choose.pick(n, candidate);
    assert!(k < n, "chooser picked {k} of {n}");
    k
}

impl<A> Queues<A> for RefQueues<'_, A> {
    fn push(&mut self, now: u64, delay: u64, region: Region, _: Option<&Node>, event: Event<A>) {
        if delay > 0 {
            let at = now.checked_add(delay).expect("checked by schedule");
            let slot = self.later.entry(at).or_insert_with(|| Later {
                events: Vec::new(),
                stale: 0,
            });
            slot.events.push((region, event));
            return;
        }
        let queue = &mut self.slot[region.index()];
        if region.is_nba() {
            queue.nba.push_back((region, event));
        } else {
            queue.other.push_back((region, event));
        }
    }

    fn begin(&mut self, _: &dyn Exec<Self, A>) {}

    fn holds(&self, region: Region) -> bool {
        !self.slot[region.index()].is_empty()
    }

    fn pass(&mut self, from: Region, cx: &mut dyn Exec<Self, A>) -> Result<bool, crate::Error> {
        let region = from.runs_in();
        if region != from {
            debug_assert!(!self.holds(region));
            self.slot[region.index()] = std::mem::take(&mut self.slot[from.index()]);
        }
        while let Some((scheduled_in, event)) = self.next(region, &|e| cx.live(e)) {
            if cx.run(self, event, scheduled_in)? {
                return Ok(true);
            }
        }
        Ok(false)
    }

    fn advance(&mut self, cx: &dyn Exec<Self, A>) -> Option<u64> {
        debug_assert!(self.slot.iter().all(Queue::is_empty));
        // An interrupt removes an instance's event, so a slot left with only
        // those is empty.
        loop {
            let (time, mut slot) = self.later.pop_first()?;
            slot.events.retain(|(_, e)| cx.live(e));
            if slot.events.is_empty() {
                continue;
            }
            for (region, event) in slot.events {
                self.push(time, 0, region, None, event);
            }
            return Some(time);
        }
    }

    fn stale(&mut self, at: u64, live: &dyn Fn(&Event<A>) -> bool) {
        let Some(slot) = self.later.get_mut(&at) else {
            return;
        };
        slot.stale += 1;
        if 2 * slot.stale < slot.events.len() {
            return;
        }
        let mut slot = self.later.remove(&at).expect("present");
        slot.events.retain(|(_, e)| live(e));
        if !slot.events.is_empty() {
            slot.stale = 0;
            self.later.insert(at, slot);
        }
    }

    fn pick(&mut self, n: usize, candidate: &dyn Fn(usize) -> Candidate) -> usize {
        pick(self.choose, n, candidate)
    }
}
