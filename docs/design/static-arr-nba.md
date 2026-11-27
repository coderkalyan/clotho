# Static-index array NBA → block-commit

Design for tier-3 NBA lowering. The maintainer's decisions below are normative
for this feature once built; code that disagrees is drift unless the decision
changes first. **Not yet:** the whole feature — designed and deferred, no code
landed (no `ElemNbaTarget`, no `static_arr_nba` gate). Not a current
bottleneck; deferred until worth the risk budget.

## Problem

- `mem[k] <= rhs` with a compile-time-constant `k` stages through the per-array
  runtime record buffer (`rt_nba_arr_slot`, replay loop `emit_array_commit`)
  like a dynamic-index write. A constant index makes it a pseudo-scalar (a
  constant GEP), so it should ride the scalar block-commit path (shadow slot +
  one block registration + straight-line commit).
- The record buffer is a capacity-reused `std::vector` (zero steady-state
  allocation): the win is a per-write constant factor, not an allocation win.

## Decisions

- The NBA target unit generalizes from per-signal to `(signal, const leaf
  index)`: an element-target registry, parallel to the per-signal `nba_id`,
  with one shadow slot per distinct constant-index whole-element target
  appended to `clotho.nba.shadow`.
- **All-or-nothing per array.** An array qualifies iff every NBA write to it is
  a constant-index whole-element write (no dynamic index, no partial-element
  write); otherwise it stays entirely on the record path. NBA is last-write-wins
  in program order, and the block-commit and array-record regions commit in
  different phases, so mixing `mem[3] <= a` and `mem[i] <= b` (`i == 3`) on one
  array could invert the winner across regions. A static-only array has no
  record buffer, so no cross-region ordering exists.
- Staging: in `StoreNb`, before the `is_array` -> `emit_array_nba` branch, a
  qualifying array with a constant (or null) `lv.elem_idx` stores into the
  element's shadow and `block_register`s it; otherwise fall through unchanged.
- Commit: `emit_block_commit_body` copies the element shadow to a constant
  element GEP (`array_base + index*stride`, always unmasked), then wakes the
  array once with `service_any_waiters`. Array waiters are Any-edge (level) only
  (slang rejects `@(posedge mem[i])`) and wakes are idempotent via the
  per-process scheduled flag, so no cross-block dedup is needed.
- An array is never `slot.nba`: element targets are a separate registry. The
  intra-assignment element path (`intra_nba_sigs_`,
  `intra-assignment-timing.md`) obeys the same rule and wakes through
  `service_any_waiters` plus a whole-range VCD touch.
- A `static_arr_nba` `SimulationConfig` gate falls every array NBA back to the
  record path, mirroring `fuse`/`thunk`, for differential tests.

## Risk

A real refactor of the perf-critical NBA core (Zen 4 memory-renaming/
mis-speculation hazard; shadow addressed through `@clotho.nba.shadow_base` as a
defense). Verification when built: full suite byte-identical, `--no-static-arr-nba`
A/B identical, picorv32 identical (its dynamic-index register file must *not*
qualify).
