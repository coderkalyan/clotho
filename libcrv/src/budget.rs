// SPDX-License-Identifier: MIT

//! The work a call may do, in units that do not depend on the machine, and all the
//! limits on it.

/// The unit of the limits below: what one search for a solution may spend of the
/// budget it is a part of. Each limit is a multiple of it.
const BASE: u64 = 15_000;

/// The units that drawing the values of one component of a call may spend before it
/// gives up exact tries: narrowing, the searches and every
/// try. Preparing a component narrows it within this limit too, and what that took is
/// charged to the drawing of every call that uses it.
pub(crate) const DRAW_LIMIT: u64 = 10 * BASE;

/// The most that one search for a solution spends of the budget it is a part of.
pub(crate) const SEARCH_SHARE: u64 = BASE;

/// The units that choosing the soft constraints of one part of a call, one that
/// shares no random variable with the rest, may spend in all.
pub(crate) const PREPARE_LIMIT: u64 = 50 * BASE;

/// The units that splitting the groups of one component may spend: narrowing,
/// building plans, tries and the size of what is made. What it took is charged to the
/// drawing of every call that uses the split.
pub(crate) const SPLIT_LIMIT: u64 = 5 * BASE;

/// The units that the descents of a guided draw spend on candidates to take one
/// from, the most that they spend while none has ended, and the most candidates.
pub(crate) const GUIDED_LIMIT: u64 = 8 * BASE / 5;
pub(crate) const GUIDED_FIRST_LIMIT: u64 = 2 * GUIDED_LIMIT;
pub(crate) const GUIDED_CANDIDATES: usize = 16;

/// The units that the exact tries which preparing makes for the groups of one
/// component may spend: half of a call's, so that a group for which none succeeds
/// has little chance to succeed in a call.
pub(crate) const PROBE_LIMIT: u64 = DRAW_LIMIT / 2;

/// The units of the last search when it takes random values, so that results vary.
/// Where it finds nothing with them, the search with the least values follows, with
/// [`FINAL_LIMIT`].
pub(crate) const RANDOM_SEARCH_LIMIT: u64 = FINAL_LIMIT / 4;

/// The units of the last search for any solution, made where exact tries give up.
pub(crate) const FINAL_LIMIT: u64 = 50 * BASE;

/// The work of a call or of a part of it, and the most it may be.
#[derive(Debug)]
pub(crate) struct Budget {
    used: u64,
    limit: u64,
    probe: bool,
}

impl Default for Budget {
    /// A budget without a limit. Each narrowing still has its own.
    fn default() -> Budget {
        Budget::new(u64::MAX)
    }
}

#[cfg(test)]
thread_local! {
    static DIVISOR: std::cell::Cell<u64> = const { std::cell::Cell::new(1) };
}

/// Runs `test` with every limit of a budget made on this thread divided by `by`, so
/// that it reaches the limits without the time that they take.
#[cfg(test)]
pub(crate) fn with_limits_divided(by: u64, test: impl FnOnce()) {
    DIVISOR.set(by);
    test();
    DIVISOR.set(1);
}

/// A limit as the budgets of this thread have it.
fn scaled(limit: u64) -> u64 {
    #[cfg(test)]
    let limit = limit / DIVISOR.get();
    limit
}

impl Budget {
    pub(crate) fn new(limit: u64) -> Budget {
        Budget {
            used: 0,
            limit: scaled(limit),
            probe: false,
        }
    }

    /// The budget of tries that only ask whether exact ones succeed: what they are
    /// spent from gives up instead of taking a result that is not exact.
    pub(crate) fn probe(limit: u64) -> Budget {
        Budget {
            probe: true,
            ..Budget::new(limit)
        }
    }

    pub(crate) fn is_probe(&self) -> bool {
        self.probe
    }

    /// The units that can still be spent.
    pub(crate) fn left(&self) -> u64 {
        self.limit.saturating_sub(self.used)
    }

    /// The units spent so far.
    pub(crate) fn used(&self) -> u64 {
        self.used
    }

    pub(crate) fn spend(&mut self, units: u64) {
        self.used = self.used.saturating_add(units);
    }

    /// Whether the limit is reached.
    pub(crate) fn is_spent(&self) -> bool {
        self.used >= self.limit
    }

    /// The value of [`Budget::used`] at which a narrowing of a problem of this `size`
    /// that starts now stops.
    pub(crate) fn stop(&self, size: u64) -> u64 {
        self.limit.min(self.used + 4 * size + 64)
    }

    /// Runs `part` with at most `most` of what is left. What it spends is spent of
    /// this budget.
    pub(crate) fn share<T>(&mut self, most: u64, part: impl FnOnce(&mut Budget) -> T) -> T {
        let limit = self.limit;
        self.limit = limit.min(self.used.saturating_add(scaled(most)));
        let result = part(self);
        self.limit = limit;
        result
    }
}
