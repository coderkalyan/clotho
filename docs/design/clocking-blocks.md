# Clocking blocks (IEEE 1800-2023 Clause 14)

Scope: input sampling, synchronous drives, cycle delays and clocking-block
clock sources of an assertion. Normative; every gap below is a loud refusal
with a TODO. Tests: `tests/clocking_test.cpp`, `tests/sva_test.cpp`.

**Not yet** marks a decision the code does not follow today.

## Model

- A clockvar is **storage, not an alias**: reading it yields the value sampled
  at the most recent clocking event, which differs from the live signal for
  most of a cycle, so it is not collapsed by `canonical_value_symbol` the way
  modport ports are. The sampled storage is registered under the
  `ClockVarSymbol` in `sigmap_`, so `cb.sig`, `bus.cb.sig`, `@(posedge cb.sig)`
  resolve through `signal_of` with expression lowering untouched.
- Four pieces, three of them processes. Preponed (shared, silent): shadow =
  live, per-block `fired = 0`. Observed, one process per block: detect the edge
  from the live clock against a one-slot latch (so a block steps once per
  cycle however many deltas the clock's driver needed), sample each input
  clockvar, toggle the block event. First Active pass of the slot: `@(cb)`
  waiters run (LRM 14.10: "first Active region after the Observed region") and
  may drive. Re-NBA, one process per block with drives: if `fired`, apply each
  pending drive; the driven value is visible after re-settle.
- Those two regions are the only workable choice: an Observed store is an
  ordinary design write and the drain re-settles Active afterwards, and a
  drive may be issued by a process the Observed body woke or by program
  Reactive code, so nothing earlier than Re-NBA can decide maturation — which
  is where LRM 14.16 puts the value change.
- `input #1step` (LRM 14.4 default) reads the Preponed shadow of the previous
  step, shared with the assertion sampler (`sampled_shadow_of`); explicit
  `input #0` reads the live signal in Observed.
- `cb.sig <= expr` evaluates the RHS immediately into per-clockvar pending
  state and does not block (LRM 14.16). Re-NBA is `ir::Activation::ReNba`, run
  through the `clotho.run_once` table walker (`has_renba()` is folded into
  `design_uses_reactive_`, so a design without a clocking block pays nothing).
  No new IR opcode, no runtime entry point, no wait-engine change.
- An interface body walks the same members, so interface- and modport-scoped
  blocks (LRM 14.9, 25.5.5) need no separate path.
- A program may sample a port through a clocking block (the canonical testbench
  shape): skew belongs to a clocking item (14.4), never a port, and a program
  port's copy process is a reactive-home flag (`Process::reactive_home`, LRM
  24.3.2).
- LRM 24.4: programs reading design values *exclusively* through clocking
  blocks with design-signal clocks are insensitive to read-write races; nonzero
  input skew alone does not buy that.

## Cycle delays and clock sources

- `##n`/`##0` (LRM 14.11) wait on the default clocking's event
  (`Compilation::getDefaultClocking`, 14.12's scope rule). `##0` suspends only
  if the event has not occurred this step, which the per-step latch answers.
  The count is tested at run time, so `##(n)` takes the same path.
- An unclocked concurrent assertion takes the scope's `default clocking` event
  as its leading event — the last rule of LRM 16.16's chain (explicit >
  contextually inferred > default), matching 16.14.6 when no clock is inferable.
- An event control that merely names a block (`@(cb)`, `@($global_clock)`) is
  peeled to the block's own clocking event for an assertion
  (`clocking_event_of`; LRM 16.14.6(c)(1)).

## Refused loudly, each with a TODO

- Input skew other than `#1step`/`#0`; output skew other than `#0` (LRM 14.13
  needs a per-clockvar time-keyed history). Edge-based skew (`input posedge`;
  needs a second event per block, 14.4).
- Net-typed clockvar output (14.16 wants a `'z`-initialized `(strong1, strong0)`
  driver joined to resolution).
- `cb.sig <= ##n expr` (one pending slot per clockvar cannot hold drives
  maturing in different cycles, 14.16.2).
- Bit-select/slice drive targets; clocking item bound to an expression (14.5);
  clockvar of non-packed type (each is one whole-signal copy).
- Non-posedge/negedge or multi-signal clocking event (Observed body detects its
  own edge from a one-slot history).
- Clocking event that is a **program signal** (port or anything program code
  writes; LRM 24.3): the block samples in Observed while the clock changes in
  Reactive, one region later; 24.3.1 requires the scheduler to iterate back
  through Observed, which clotho's loop does not close (it only re-settles when
  the ACTIVE ring is non-empty, and an Observed process is in no ring), so it
  would sample a full slot late. Refused rather than fixed because pointing the
  reactive re-settle at Observed hangs and re-entering Observed conditionally
  would step an SVA monitor twice per clocking event — `program-blocks.md`
  is the only copy of the analysis. A concurrent assertion clocked this
  way is refused separately (a clocking block survives a second Observed pass
  of one slot; a monitor does not).
- Assertion item declared inside a block (14.3, under 16.16(b)); sampled-value
  functions in procedural code (16.9.3; needs history rings keyed to the
  default clocking).
- slang already rejects the illegal cases (writing an input clockvar, reading
  an output one, `assign`/`force` on a clockvar, concatenated or blocking drive
  targets, `##n` with no default clocking, duplicate `default clocking`,
  nested blocks), so none need a clotho diagnostic.
