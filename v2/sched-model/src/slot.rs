// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! 4.5 execute_time_slot as positions in its loop: from a position, the next
//! pass runs the first region of [`order`] that holds an event, and [`after`]
//! says where the loop is once that pass is done.
//!
//! 4.5 runs `execute_region(Preponed)`, `execute_region(Pre-Active)`, then
//!
//! ```text
//! while (any region in [Active ... Pre-Postponed] is nonempty) {
//!     while (any region in [Active ... Post-Observed] is nonempty) {
//!         execute_region(Active);
//!         R = first nonempty region in [Active ... Post-Observed];
//!         if (R is nonempty) move events in R to the Active region;
//!     }
//!     while (any region in [Reactive ... Post-Re-NBA] is nonempty) { ... Reactive ... }
//!     if (all regions in [Active ... Post-Re-NBA] are empty) execute_region(Pre-Postponed);
//! }
//! execute_region(Postponed);
//! ```
//!
//! A pass of a region R is "move events in R to the first region of its set"
//! and `execute_region` of that region ([`Region::runs_in`]). Picking the
//! first nonempty region of [`TAIL`] picks the active set while it holds
//! anything, then the reactive set, then Pre-Postponed once both are empty,
//! then Postponed. After a reactive pass the reactive set comes first until
//! it is empty: "once the Reactive, Re-Inactive, Pre-Re-NBA, Re-NBA, or
//! Post-Re-NBA regions are processed, iteration over the other regions does
//! not resume until these five regions are empty". After a Pre-Postponed pass
//! Pre-Postponed comes first again, and
//! after a Postponed pass only Postponed runs. Preponed and Pre-Active do not
//! recur: nothing schedules into them in the current slot
//! ([`crate::Design::validate`]), and processes resume only in their
//! template's region.
//!
//! A store that holds every event of the slot in one place runs a region
//! until it is empty in one pass. A store of several timelines runs one
//! round over the timelines that wanted the region when the pass began; a
//! zero delay that starts a timeline during it adds events the round did not
//! include. The position after the pass runs them before anything 4.5 runs
//! later: a fork into the region just run, or into Pre-Postponed or
//! Postponed, is first in the next order, as `execute_region` requires.

use crate::Region;

/// The active region set, Active first: [Active ... Post-Observed].
pub const ACTIVE_SET: [Region; 8] = [
    Region::Active,
    Region::Inactive,
    Region::PreNba,
    Region::Nba,
    Region::PostNba,
    Region::PreObserved,
    Region::Observed,
    Region::PostObserved,
];

/// The reactive region set, Reactive first: [Reactive ... Post-Re-NBA].
pub const REACTIVE_SET: [Region; 5] = [
    Region::Reactive,
    Region::ReInactive,
    Region::PreReNba,
    Region::ReNba,
    Region::PostReNba,
];

/// The outer loop's preference: the active set, the reactive set,
/// Pre-Postponed, then Postponed once the loop is done.
pub const TAIL: [Region; 15] = concat(
    &ACTIVE_SET,
    &REACTIVE_SET,
    &[Region::PrePostponed, Region::Postponed],
);

const FROM_PREPONED: [Region; 17] = concat(&[Region::Preponed, Region::PreActive], &TAIL, &[]);
const FROM_PRE_ACTIVE: [Region; 16] = concat(&[Region::PreActive], &TAIL, &[]);
const FROM_REACTIVE: [Region; 20] = concat(&REACTIVE_SET, &TAIL, &[]);
const FROM_PRE_POSTPONED: [Region; 16] = concat(&[Region::PrePostponed], &TAIL, &[]);

/// `a`, `b` and `c` in order; `N` is their total length.
const fn concat<const N: usize>(a: &[Region], b: &[Region], c: &[Region]) -> [Region; N] {
    assert!(a.len() + b.len() + c.len() == N);
    let mut out = [Region::Active; N];
    let mut i = 0;
    while i < a.len() {
        out[i] = a[i];
        i += 1;
    }
    let mut j = 0;
    while j < b.len() {
        out[i + j] = b[j];
        j += 1;
    }
    let mut k = 0;
    while k < c.len() {
        out[i + j + k] = c[k];
        k += 1;
    }
    out
}

/// Where 4.5's execute_time_slot is: before its choice of the next pass.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum At {
    /// The slot's start.
    Preponed,
    /// After the Preponed pass.
    PreActive,
    /// In the active set's loop, or the outer loop.
    Active,
    /// In the reactive set's loop.
    Reactive,
    /// In `execute_region(Pre-Postponed)`.
    PrePostponed,
    /// The outer loop is done.
    Postponed,
}

/// The regions 4.5 may run next from `at`, in its order of preference.
pub const fn order(at: At) -> &'static [Region] {
    match at {
        At::Preponed => &FROM_PREPONED,
        At::PreActive => &FROM_PRE_ACTIVE,
        At::Active => &TAIL,
        At::Reactive => &FROM_REACTIVE,
        At::PrePostponed => &FROM_PRE_POSTPONED,
        At::Postponed => &[Region::Postponed],
    }
}

/// Where 4.5's loop is after a pass of the events of `from`.
pub const fn after(from: Region) -> At {
    match from {
        Region::Preponed => At::PreActive,
        Region::PreActive => At::Active,
        Region::PrePostponed => At::PrePostponed,
        Region::Postponed => At::Postponed,
        r => match r.runs_in() {
            Region::Reactive => At::Reactive,
            _ => At::Active,
        },
    }
}
