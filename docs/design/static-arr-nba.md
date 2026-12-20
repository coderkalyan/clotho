# Static-index array NBA → block-commit

Design for tier-3 NBA lowering. The maintainer's decisions below are normative;
code that disagrees is drift unless the decision changes first.

## Problem

- `mem[k] <= rhs` with a compile-time-constant `k` stages through the per-array
  runtime record buffer (`rt_nba_arr_slot`, replay loop `emit_array_commit`)
  like a dynamic-index write. A constant index makes it a pseudo-scalar (a
  constant GEP).
- The record buffer is a capacity-reused `std::vector` (zero steady-state
  allocation): the win is a per-write constant factor, not an allocation win.

## Decisions

- An array is never `slot.nba`. The intra-assignment element path
  (`intra_nba_sigs_`, `intra-assignment-timing.md`) obeys the same rule and
  wakes through `service_any_waiters` plus a whole-range VCD touch.
