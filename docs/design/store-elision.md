# Store elision: self-only wakes and private variables

A blocking store to a signal with waiters snapshots the old value, compares it
with the new one and, on a change, walks the signal's wait buckets
(`service_snapshot` / `service_after_write`, Events.cpp). Two kinds of store pay
that for nothing, and `compute_store_elision` finds both before any body is
lowered. Both are gated in `SimulationConfig` (`self_wake_elision`,
`privatize`) and produce byte-identical output with the gate off
(`tests/store_elision_test.cpp`).

## Self-only wakes

A schedule group of one row whose members never park mid-body
(`ProcessFacts::suspension_free`: an always with a static sensitivity list, no
suspension point, task call, deferred store or `$strobe`) holds its scheduled
flag set from dispatch until it next waits. A thunk's entry clears the flag
after the row returns; an always-loop coroutine clears it just before its one
suspend (Groups.cpp, Subroutines.cpp). A wake scan that reaches only that
group while it runs finds the flag set, ORs trigger bits in, pushes nothing,
and the clear drops the bits again.

So when every static subscription of a signal belongs to the writing group,
the signal has no dynamic, virtual-interface or `<= @` waiter, and the group is
unguarded, a store to it from the group's own body has nothing to wake:
`store_elided` skips the snapshot, the change test and the scan. This is the
LRM's reading of an event control (9.4.2): the process is not waiting while it
runs, so its own writes are not events it can see.

A guarded group is excluded. Its members test the trigger bits mid-pass
(regions.md 9.2), so a store that feeds a later member's guard must still OR
its bits into the group's word. A store from a subroutine the group calls is
not elided either: the subroutine is lowered once for every caller.

## Private variables

When the group is moreover the only body anywhere that names the signal (the
declaration initializers aside, which run before any process), and nothing else
can reach its storage — not a port, not dumped, never passed by `ref` or to an
`output`, not an NBA target, not reachable through a virtual interface, not a
monitor clock — nothing but the group can observe its value, and the group only
while it runs. A loop counter declared in a named block of `always @*` is the
common case (LRM 6.21: static lifetime by default).

Such a variable lives in the activation. `open_private_slots` gives it an
`alloca` of its slot type, copied from the instance's state where the
activation starts, and `storage_ptr` returns that slot to every access of the
group's body; `close_private_slots` copies it back before the flag is re-armed
(coroutine) or the row returns (thunk). The copy back keeps the static
lifetime: the next activation reads the value the last one left. Its stores
are plain stores to a local, so at `-O` the optimizer can keep the variable in
registers across the loop it counts, which the per-iteration store, change test
and scan used to prevent.

A body that defers an observation past its own activation (`$monitor`, a
`unique`/`priority` violation report) is excluded, so no deferred evaluation
ever reads the activation slot.

## Instances

A unit's instances share one lowering, so both verdicts are joined over the
instances of a unit position by position: every instance must name the same
group ordinal, or none gets the verdict. The shared-code check
(`verify_shared_code`, twin mode) is what catches a verdict that differs per
instance.

## Measured

2026-11-24, Release + LLVM 22, retired instructions of the `clotho build`
executable over the whole run (deterministic; wall time was not, the machine
was shared). `A` is `privatize` alone, `B` `self_wake_elision` alone.

| case | tier | base | A | B | A + B |
|---|---|---|---|---|---|
| coremark_hazard3 | default | 754.5 G | -10.5% | -10.4% | -10.5% |
| coremark_hazard3 | `-O` | 438.3 G | -16.3% | -10.5% | -16.4% |
| coremark_cv32e40p | default | 419.6 G | 0.0% | -0.4% | -0.4% |
| coremark_cv32e40p | `-O` | 277.0 G | 0.0% | -0.3% | -0.3% |

On Hazard3 the elided stores are almost all to loop counters declared in named
blocks of `always @*` (`integer i`), which are both self-only and private, so
either gate alone removes their scans; privatizing them is what `-O` gains a
further 6% from, since the counters become values the optimizer can keep in
registers (`hazard3_shift_barrel`'s activation shrinks from 1195 to 682 IR
instructions). On cv32e40p, 94% of wake scans are stores to signals another
process waits on, which neither gate touches.
