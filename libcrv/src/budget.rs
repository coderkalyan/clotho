// SPDX-License-Identifier: MIT

//! The work a call may do, in units that do not depend on the machine, and the limit
//! on it.

/// Splitting the groups of one component stops once it has spent this many units on
/// narrowing, building plans, tries and the size of what is made; the step that
/// reaches them runs to its end. They do not count toward [`DRAW_LIMIT`].
pub(crate) const SPLIT_LIMIT: u64 = 75_000;

/// The units that drawing the values of one component of a call may spend: narrowing
/// and every try. Preparing a component narrows it within this limit too, and what
/// that took counts toward it. A group whose tries reach it is drawn by the
/// [fallback](crate::fallback), and the groups after it, of any component, share one
/// more such limit among their tries.
pub(crate) const DRAW_LIMIT: u64 = 150_000;

/// The units after which the guided draws of the groups of a call, which share them,
/// start no further attempt: as much again. Each group has at least one, and an
/// attempt that has started runs to its end.
pub(crate) const GUIDED_LIMIT: u64 = DRAW_LIMIT;

/// The run length of the first run of a [final search](crate::fallback): the units that
/// it may always go on for without getting deeper. Each next run has twice as many.
pub(crate) const SEARCH_RUN: u64 = DRAW_LIMIT;

/// The units that the capped [final searches](crate::fallback) of the groups of one
/// component share, as with items chosen or soft constraints, after which they end
/// without a solution or a proof.
pub(crate) const SEARCH_LIMIT: u64 = DRAW_LIMIT;

/// The work of one group of variables, one that no constraint connects with the
/// others, that does not count toward [`CALL_LIMIT`]. Groups that each take no more
/// never lead to that limit, however many there are.
pub(crate) const FREE_WORK: u64 = DRAW_LIMIT / 10;

/// What the work of the groups of one call above [`FREE_WORK`] may add up to. The
/// groups drawn after that are over the limit: what their weights, orderings and soft
/// constraints ask for gets no search.
pub(crate) const CALL_LIMIT: u64 = 100 * DRAW_LIMIT;

/// The tries of each group in the draws of a group over the [limit](CALL_LIMIT) with
/// the weights, orderings and soft constraints that it may lose.
pub(crate) const FIRST_TRIES: u32 = 8;

/// The work of a call or of a part of it, and the most it may be.
#[derive(Clone, Debug)]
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
    static SPENT: std::cell::Cell<u64> = const { std::cell::Cell::new(0) };
}

/// The units that `run` spends from the budgets of this thread. Those spent from a
/// part of a budget are spent from the budget too and count twice.
#[cfg(test)]
pub(crate) fn units_spent(run: impl FnOnce()) -> u64 {
    SPENT.set(0);
    run();
    SPENT.get()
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
pub(crate) fn scaled(limit: u64) -> u64 {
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

    /// A budget for one of the `shares` that are still to be taken from this one: an
    /// equal share of what is left. The caller spends here what is spent there.
    pub(crate) fn part(&self, shares: u64) -> Budget {
        Budget {
            used: 0,
            limit: self.left() / shares.max(1),
        }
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

    /// Allows, from here, as many units again as have been used, and `least` at least.
    pub(crate) fn allow(&mut self, least: u64) {
        self.limit = self.used.saturating_add(self.used.max(least));
    }

    /// The units spent so far.
    pub(crate) fn used(&self) -> u64 {
        self.used
    }

    pub(crate) fn spend(&mut self, units: u64) {
        #[cfg(test)]
        SPENT.set(SPENT.get() + units);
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
