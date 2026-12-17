# Rank order: dispatching ready groups in topological order

The active region runs its ready processes in an order the LRM leaves open
(4.7). Clotho subscribes every statically sensitive schedule group to its
signals in the topological order of the blocking-write wake graph
(`compute_subscription_order`), but a FIFO ring only honours that order inside
one cascade: when a clock edge's NBA commits wake many consumers at once, the
ring holds them in commit order, and a consumer can run ahead of a producer that
is also ready, then run again once the producer changes its input. On Hazard3
and cv32e40p a third of all dispatches were such second runs within one drain of
the active region (`docs/design/store-elision.md` has the measurement method).

`SimulationConfig::rank_order` dispatches those groups by rank instead.

## Ranks

`assign_ranks` numbers the schedule groups that hold static subscriptions in
the order the seed subscribes them, which is that topological order: active-home
groups get `[0, rank_split_)`, reactive-home ones the ranks after. A rank is the
group's slot in `clotho.rank.handles`, which the seed fills with the group's
handle, and its bit in the ready bitmap. A static bucket entry is `{ flag, rank }`
(`wait_sta_elem_ty`), written by the seed.

Ranks are root data only. A wake site in a unit's code reads the rank from the
bucket entry and the bitmap and handle table by symbol; the split, which a wake
in a design with reactive-home groups compares against, is a root global too. So
a change to the order, which any edit to any unit can cause, changes root's
tables and no unit's code, exactly as the bucket fill order already did.

## The bitmap

`clotho.ready` holds one bit per active rank and `clotho.ready.sum` one bit per
word of it. A wake (`emit_rank_wake`) still tests and sets the group's wake word,
which keeps deduplicating wakes and carrying trigger bits; only the push of the
handle onto the ring becomes setting the rank's bit and its word's summary bit.
The drain (`emit_ready_pop`) works a word at a time: a refill moves the lowest
ready word into `clotho.ready.batch` and clears it and its summary bit, and each
dispatch then takes the batch's lowest bit, so it costs a count-trailing-zeros, a
clear-lowest-bit and the handle load. A lower rank woken while a batch is being
worked through waits for the batch to end (still LRM 4.7). Popping the lowest
bit of the whole bitmap on every dispatch instead cost 18 instructions against
the ring's 5, about 8% of cv32e40p's instructions. A reactive-home group, and every
group with `rank_order` off, is still pushed onto its ring through
`clotho.rank.handles`.

Everything without a rank stays on the active ring: dynamic waiters, timers,
fork children, the promoted `#0` batch and the seed's time-zero runs. The drain
takes the bitmap first and the ring when the bitmap is empty, and the region
ends when both are. `$finish` empties both (`clotho.ready.clear`), and the
Observed and Reactive regions re-settle the active region when either holds work.

## Semantics

Only the order of active-region events changes, which LRM 4.7 leaves open. A
group still runs whenever one of its events occurred, the wake word still holds
it queued while it runs, so a race-free design computes the same values. What may
differ is the order of same-instant output and how often a process re-runs
within an instant: fewer re-runs is the point.

## Not yet: the fanout-mask wake

The bitmap is cheaper to keep ordered than the ring, not cheaper to operate: a
wake still walks its bucket, tests and sets each subscriber's wake word, and sets
a bit and a summary bit per subscriber, and a pop costs more than a ring pop.
What makes a bitmap faster than a ring is a wake that does no per-subscriber work:
each bucket holds the rank mask of its subscribers, and a store ORs it into
`clotho.ready`, with the bit itself as the "already queued" state. Two things
keep that from being a drop-in change:

- A running group's own stores must not queue it again (LRM 9.4.2). Today its
  wake word stays set while it runs; with only the bit, the pop clears it. The bit
  has to stay set until the group returns, with the pop skipping it, or a
  separate running mask has to be cleared from each OR.
- A group with member guards learns which of its events fired from the trigger
  bits its wake word accumulates. Those bits need a home outside the mask, at
  least for those groups.
