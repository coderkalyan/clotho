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
  initializer, LRM 6.8) writes it. Transfer is coarser than the Analysis rule
  below: "x if any operand is x **or z**" (a Concat of z reports may-x), which
  is sound and cannot drive a diagnostic.
- **Not yet:** nothing reads `may_x` — storage eligibility
  (`slot.four_state` ignoring it), the load's 2-state type, the `never_x`
  `SimulationConfig` gate and the `--stat=never-x` coverage report are not
  wired. The analysis is dead until they are.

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
operands are. Seeds — any new X-producing construct (gate primitives,
force/release, resolved net kinds) must seed here or the analysis is unsound:

1. Explicit x constants (including folded params).
2. Uninitialized variables (default x, LRM 6.8; a net is z).
3. Div/mod (`a/0`, `a%0` -> x, LRM 11.4.3) unless the divisor is provably
   nonzero (v1 does not attempt it). **Load-bearing:** the 2-state div path
   returns 0 on divide-by-zero, so a mis-lowered div would diverge.
4. Variable-index selects (out-of-range/x index reads x, LRM 11.5.1); constant
   in-range selects propagate the operand.
5. May-z operands into x-absorbing ops (z becomes x).
6. Multi-driver contention (v1: any signal with more than one structural
   driver).
7. Top-level input ports, unless the design is closed and the driver proven
   never-x.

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
