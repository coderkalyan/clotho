// SPDX-License-Identifier: MIT

//! The work a call may do, in units that do not depend on the machine, and the limit
//! on it.

/// Splitting the groups of one component stops once it has spent this many units on
/// narrowing, building plans, tries and the size of what is made; the step that
/// reaches them runs to its end. They do not count toward [`DRAW_LIMIT`].
pub(crate) const SPLIT_LIMIT: u64 = 75_000;

/// The units that drawing the values of one component of a call may spend before it
/// gives up: narrowing and every try. Preparing a component narrows it within this
/// limit too, and what that took counts toward it.
pub(crate) const DRAW_LIMIT: u64 = 150_000;

/// The units that the guided draws of a group may spend once its tries have run out
/// of [`DRAW_LIMIT`]: as much again.
pub(crate) const GUIDED_LIMIT: u64 = DRAW_LIMIT;

/// The units of the final search for any solution of a group of which guided draws
/// find none. Much larger, as a call fails if it ends without one.
pub(crate) const FINAL_LIMIT: u64 = 5 * DRAW_LIMIT;

/// The work of a call or of a part of it, and the most it may be.
#[derive(Debug)]
pub(crate) struct Budget {
    used: u64,
    limit: u64,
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
        }
    }

    /// The units that can still be spent.
    pub(crate) fn left(&self) -> u64 {
        self.limit.saturating_sub(self.used)
    }

    /// Runs `part` with at most one of `shares` equal shares of what is left. What it
    /// spends is spent of this budget.
    pub(crate) fn share<T>(&mut self, shares: u64, part: impl FnOnce(&mut Budget) -> T) -> T {
        let limit = self.limit;
        self.limit = limit.min(self.used.saturating_add(self.left() / shares));
        let result = part(self);
        self.limit = limit;
        result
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
}
