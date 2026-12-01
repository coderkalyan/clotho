# Never-X inference (2-state lowering for 4-state RTL)

Scope: lower a `logic`/`reg` signal as 2-state (narrow storage, native ops,
2-state loads) when a static proof shows it can never carry X (and never Z).
The may-plane analog of z-elision. Normative; sound-only: it may change
performance, never results. X-optimism (force 2-state, X/Z -> 0) is a gated
semantic deviation and off the table.

**Not yet** marks a decision the code does not follow today.

## Status

- The may-x analysis exists as a second bit in the z-elision sweep
  (`ValueSweep`, `src/ir/Analysis.cpp`; `facts.may_x`) with the v1 register
  rule: a 4-state signal is may-x unless a PreInit process (declaration
  initializer, LRM 6.8) writes the whole of it in its top-level statement list.
  Transfer is coarser than the Analysis rule below: "x if any operand is x
  **or z**" (a Concat of z reports may-x), which is sound and cannot drive a
  diagnostic.
- The x/z audit checks every claim of the sweep, may-z included, where the value
  is computed (see Audit); `--stat=never-x` counts the 4-state signals proven
  never x, never z and both.
- **Shelved:** the narrowing itself (storage, the load's 2-state type, a
  `never_x` gate). Nothing reads `may_x`; the analysis and its audit stay because
  z elision reads `may_z` from the same sweep.

## Soundness contract

- 2-state drops the may/z planes; if X/Z ever reaches a narrowed signal it
  silently reads as its must bits (X -> 0) — a wrong answer, not a crash. Any
  doubt stays 4-state. A signal is narrow-eligible iff `!may_x && !may_z`.
- never-x-on and never-x-off must produce **byte-identical** output on the
  corpus, the combinational fuzzer and picorv32 (2-state and 4-state agree
  exactly when no X/Z occurs); any diff is a mis-proven signal. The gate is a
  `SimulationConfig` field, not a CLI flag.

## Analysis

Monotone false->true bit per storage node (signals, function formals/locals/
return), propagated per instruction, stores fold RHS into the LHS root, swept to
fixpoint (same scaffold as may-z). Every value-preserving op is never-x iff all
operands are. A result the lowering emits known is classified by its type
(`known_result`): a 2-state, real, string or void result is clean, a 4-state one
is may-x and may-z unless an allowlist (`known_four_state`) names the tag with
its reason, so a wrong classification costs precision, never soundness. The
instances of one unit share their code, so the per-instruction bits the backend
lowers with are joined over twin bodies (`join_twin_bodies`). Seeds — any new X-producing
construct must seed here or the analysis is unsound:

1. Explicit x constants (including folded params) and constant-table images.
2. Uninitialized variables (default x, LRM 6.8; a net is z): a signal no PreInit
   process writes whole. Initializers run in an unspecified order (LRM 6.8,
   10.5), so every signal read in a PreInit process, or a function one reaches,
   may be x (`ValueSweep::preinit`). A frame local starts at its type default on
   every entry (`init_frame`): an output formal is always may-x (copied out at
   every exit), any other non-input local unless the first use of it is a whole
   store in the body's top-level statement list that does not read it
   (`locals_written_first`).
3. Div/mod by a divisor not known nonzero, and pow (LRM 11.4.2, 11.4.3).
   **Load-bearing:** the 2-state div path returns 0 on divide-by-zero, so a
   mis-lowered div would diverge.
4. Selects outside their base (LRM 11.5.1, 7.4.5): a bit-select or part-select
   is in range only at a constant offset inside the base; a runtime one, an
   element select and an indexed part-select may read x, and a whole copy from
   a possibly invalid element select copies the x image.
5. May-z operands into x-absorbing ops (z becomes x).
6. Net resolution (contention, LRM 6.6), and `$clog2` of an unknown operand.
7. Opaque writers: DPI imports, exported-subroutine formals, `$readmem` (any
   4-state target root), scanf, `$value$plusargs`, class properties, the formals
   of every virtual-dispatch target (LRM 8.20, 8.26), and container elements
   (a dynamic-array or queue element reads by element type, in values and in
   `storage_x/z`, since push, insert and copies fill it without a folded store).
8. Virtual interfaces: a write through a handle, or by a subroutine reached
   through one (`takes_iface_ctx`), names a representative instance; each
   member's bits are joined over every instance a handle can reach.
9. Top-level input ports, unless the design is closed and the driver proven
   never-x.

## Audit

- `SimulationConfig::xz_audit` (on with `CLOTHO_EXTRA_ASSERTS` unless
  `CLOTHO_NO_XZ_AUDIT`): `analyze` keeps each body's per-instruction bits
  (`ValueBits`), and after every instruction whose 4-state value is claimed free
  of x (or z) the backend tests `may & ~must & ~z` (or `z`); a set bit calls
  `rt_xz_audit_violation`, a located internal error naming the instruction.
- It checks the claims, not the layout: storage keeps the shape z elision gives
  it, so the elided layout stays the one tested. A z the runtime writes into a
  slot without a z word is an `assert` in `write_word_planes`.
- It also checks a z the element-wise array copy (`emit_array_zdiff_copy`) would
  drop into a slot without a z word.
- `tests/xz_fuzz_test.cpp` runs generated designs carrying the seeds above under
  the audit; CI runs the suite and sv-tests (`xz-audit` outcome) with it.
- A claim can only fail where a design exercises it: the audit proves the
  analysis sound on what ran, not in general. The sweep's rules were reviewed
  tag by tag against their lowerings; the findings are the seeds above.

## The uninitialized-register crux

- **Combinational** signals (fully assigned, no latch) recompute from inputs and
  settle at time 0, so they are never-x iff their inputs are: pure dataflow. A
  comb latch is state and is treated as a register.
- **Sequential** registers are X until first written. **v1 (sound, cheap):**
  never-x iff a time-0 initializer exists and every driver is never-x; no
  initializer taints the whole fanout. This misses the uninitialized-until-reset
  registers that dominate real cores (picorv32): expect modest coverage on
  sequential RTL, strong on comb-heavy or fully initialized designs.
- **v2 (sound, hard) reset-before-read:** prove a reset dominates the first
  observing read in sim time (a temporal argument across the testbench, not
  just the DUT) and that the reset value is defined. High risk; a designer
  pragma (`/* clotho never_x */`, verified against the 4-state build in CI)
  gets most of the coverage at a fraction of it.

## Integration

- Storage: `slot.four_state = (domain == Four) && (may_x || may_z)`; a store
  into a narrowed slot already projects the must plane, exact because
  must == may. A load reports `ValueType.four_state = false` (a value's domain
  is its IR type's, so operators carry it downstream natively). A narrowed
  signal crossing the packed call ABI lifts via `to_four` as today.
- No new runtime or ABI.
- Risk is asymmetric (a silent wrong answer): every seed needs an adversarial
  test that an X placed there taints (the signal is not narrowed). First
  deliverable is the coverage report, not speed; its number decides v2.
- Orthogonal to clock-wave/regions scheduling work; sequence after the
  explicit-2-state residuals.
