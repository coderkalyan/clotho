# Scheduler trace and rule checker

Tier-3 design doc: step 3 of the plan in `scheduler-rules.md`. The generated
code and the runtime report each scheduling event to an online checker
(`src/runtime/TraceCheck.cpp`, events declared in `src/runtime/Trace.h`) that
tests the rules of `scheduler-rules.md` as predicates while the run goes on. In a
build with `CLOTHO_EXTRA_ASSERTS`, a violation is found on any simulated design
with no expected output and no external oracle: it is a Clotho bug, or a rule
that needs rewording, never a property of the design. R, S and B ids are that
document's; its caveat applies (no rule is checked against the LRM text).

Decisions are normative; code that disagrees is a bug unless the decision
changes first. **Not yet** marks one the code does not follow today.

Status: phases 1–4 landed, all rules below checked except R8/R9. **Not yet:**
phase 5 (R8, R9) waits on `nba-glitch` merging. Reintroduced bugs are caught
(B2, B5, B7, B10, B15, B23, B24, B25, B26, B33, B35, B37, B38, B39, B40, B41,
B42, B47 and a dropped Observed re-settle); B27, B29, B43 and the R2, R4, R25.1,
R23.2, R23.5 checks are covered only by hand-built event sequences. Not caught:
`signal_has_waiters` ignoring virtual-interface waiters (a B8-shaped gap; no
interface test fails either). Cost measured on the Debug suite: +2% to +7%, inside
the 15% budget. The suite is otherwise silent.

## Decisions

- **C++ in the runtime, online; not a Rust tool over a trace file.** It reads
  design memory, the only way to see a store no bracket reports (B7, B25), and it
  stops at the first violation, before its consequences, with no trace files, no
  parser and no second toolchain in the suite. A Rust tool could share its event
  reader with the step-4 reference but could not see unbracketed stores, every
  run would write its whole trace (gigabytes on a UVM run), and cargo would join
  the CI suite job. `dispatch` refuses a double resume *before* it happens (B13
  resumed a freed frame). The price: the step-4 reference cannot call it. The
  checker keeps a 256-entry ring of 32-byte records, printed only with a
  violation.
- **Gated by `CLOTHO_EXTRA_ASSERTS` only.** A shipped build emits no call and
  links no checker (`emit_trace_*` under the same `#ifdef` as
  `emit_encoding_check`; no `rt_trace_*` in `RuntimeAbi.cpp` or `Jit.cpp`); the
  emitted code of a shipped build is unchanged, checked by an emitted-IR test in
  both kinds of build. In an extra-asserts build `SimulationConfig::trace_check`
  is on by default, as `verify_shared_code` is; `CLOTHO_NO_TRACE_CHECK=1` turns
  it off for timing. Always on rather than opt-in: its cost is per design, while
  the config matrix's is a process per variant per design (`docs/CI.md`).
  **Decision:** it stays on while it costs the suite at most 15%.
- **Independent of the code it checks.** `TraceCheck.cpp` includes only
  `Trace.h` and the standard library; the one shared kernel fact is how bit 0
  decodes from the must, may and z planes. Lists come from IR facts and causes
  from what fired, never from buckets or ready lists (those are the speedups
  under test: static subscription, event objects). Table 9-2 and creation order
  are written from `scheduler-rules.md`, not shared with `emit_edge_facts` or
  `intra_ready_push`.
- **Step 4 never reads this trace.** A reference that consumes the
  implementation's own trace inherits its blind spots; it reads Clotho IR and
  compares observable output. Records are fixed-size and versioned so a later
  `CLOTHO_TRACE_DUMP=<file>` could hand the step-4 reference the order Clotho
  chose, to test against its legal set.
- **`clotho run` is on by default in extra-asserts builds**, so a Debug run can
  end with a violation; shipped builds never have it.
- **R12 enforces Clotho's reading** where LRM_NOTES 51 leaves the order open;
  updates staged at a `$finish` stay unchecked.
- **Bugs the checker finds** are fixed before the phase lands unless the fix is
  large; then a `bug` entry in `tests/trace-check-known.txt` and a postmortem row.
- **sv-tests past the harness limit:** undecided until measured with R6.3.

## Trace model

- **Activation:** what a ring holds with the home tag bits stripped: a coroutine
  handle, or a thunk group's wake-slot address with bit 0 set. One per wake word,
  so a fused or schedule group is one. States `Spawned`, `Parked(C)`, `Queued`,
  `Running`, `Ended`; a thunk is `Parked` at its leading control between runs.
- **Control `C`:** a dense id per suspend site. Every coroutine park goes through
  `emit_suspend`, which takes the control as an argument, so a park site cannot
  compile without one.
- **List `L(C)`:** `(signal, edge)` pairs from the IR (`wait_edges`,
  `wait_events`) as a constant table per control, with the resolved object or
  instance for an entry named by handle; never read back from buckets or waiter
  lists. **Signal `x`:** the address of its storage in its own instance, so every
  write path and waiter kind agree. **Cause `w`:** `static`, `dynamic`, `vif`,
  `notifier` (each with a fact `pos`/`neg`/`changed`), `event`, `timer`,
  `inactive`, `child`, `callee`, `force`, `sync`, `await`, `proc`, `expect`,
  `pend`, `seed`.
- **Events** (scalar-argument runtime calls): `spawn`, `park`, `wake`,
  `dispatch` (returns 0 to refuse), `resume`, `end`, `slot`, `region`,
  `nba_create`, `nba_stage`/`nba_release` (timed updates, created at release),
  `nba_pass`, `pend`/`trigger`, `slot_end`, `finish`, `change` (storage, bit-0
  planes before/after, the facts the code computed, which of them the bracket
  knows since S19 skips what no waiter consumes), `fork`/`child_done`/`join`,
  `nba_event`, `members`/`member`, `inertial_decide/arm/fire/applied`,
  `override_state/apply/resolve`. An `emit_wake_push` caller or region push that
  does not report is a gap the checker itself exposes (R5.3 fails on an
  unreported park site).
- **Speedup visibility:** all 22 ungated speedups appear. S3 (dispatch order in a
  region) is checked by nothing: 4.7 leaves it open. Gated: S6 is `dispatch` plus
  a park at the entry; S7/S8 give a group one list; S9 shows as `member` events
  against each member's own list; S11 makes every identity per instance; S20
  shows as R7 on a slot with no z word.

## Overrides: `force`, `release`, `assign`, `deassign` (R14)

- From its statement on, a `force` of a variable or net and a procedural `assign`
  of a variable own the target: no ordinary write (procedural, continuous, port
  copy, NBA at commit) and no driver change changes it, and waiters see the forced
  value. A variable `release` keeps the value until an active `assign` or
  continuous driver, woken by the release, gives theirs in a later step; a net
  `release` gives "immediately" the driven value, past a net delay too (note 49:
  the delay is the drivers', the force is the net's). A force of a constant part
  of a net is supported; a variable's select or a concatenation is refused by the
  frontend, so the trace never meets one. (10.6.1, 10.6.2, 4.9.2.)
- **The backend cannot see an override**: they lower to hidden signals
  (`<var>$force_site`, `$assign_site`, a net site's `active` flag and `val`)
  written by plain `Store`s indistinguishable from any other, so no event could
  be planted at one. **The mark:** the frontend marks the stores that begin, end
  and apply an override in a sparse per-body table by instruction index
  (`ir::OverrideMark`: `ForceState`, `AssignState`, `SiteState`, `ForceApply`,
  `AssignApply`, `SiteApply`, `Resolve`). A mark is neither an instruction nor a
  payload bit, names only lvalues the statement emitted anyway, and no analysis,
  pass, hash or dedup reads it, so generated code is unchanged (`--emit llvm-raw`,
  `--emit llvm`, `--emit ir` of force designs byte-identical with
  `CLOTHO_NO_TRACE_CHECK=1`). `Ir::operator==` compares it, `rebased` copies it,
  `Builder::rollback` drops abandoned marks, the verifier checks each names a
  `Store`. Shipped builds emit and link none of the events.

## Rules checked

- **R5** (phase 1, wake discipline). R5.1: `wake(a, w)` needs `Parked(C)` with
  `w` matching `L(C)`, or `force` and `Parked`, or a push of a `Spawned`
  activation (`seed`, region push, `pend`); it sets `Queued`; a wake of a
  `Queued`, `Running` or `Ended` activation is a violation. R5.2: `dispatch(a)`
  from a ring needs `Queued`, inline or run-once needs `Spawned`; sets `Running`;
  a refused dispatch skips the resume. R5.3: `resume(a, C)` needs `Running` and C
  the last park. R5.4: an `Ended` activation gets no event until `spawn` reuses its
  address. A signal cause `(x, fact)` matches an entry when `fact` implies it
  (`pos` ⇒ posedge/edge/any-change, `neg` ⇒ negedge/edge/any-change, `changed` ⇒
  any-change); `child`, `callee`, `sync`, `await`, `expect`, `proc` match a park of
  their own kind and, from phase 4, its record or queue (B43). Catches B51 (list),
  B3/B13/B44 (queued twice), B28/B32 (parent or caller running inline). **Cannot
  see:** a wake that never comes (R6); a wrong IR list (frontend: B4, B6); the
  order of simultaneous wakes (4.7); a stale wake of a freed frame a new
  activation reused while parked on the same event.
- **R12** (phase 2): per NBA pass, U = updates created and not yet applied,
  ordered by creation (plain NBA when it executes; timed one when released; one
  release moment's records in arm order). For each plane written by U that takes
  no gated NBA (forceable variables are R14's) and whose bits the trace knows, the
  value at pass end equals the value at begin with U's masked stores applied in
  order, followed by the longest byte-compatible prefix of updates released during
  the pass (a record's own site commit may or may not have reached what the pass's
  own wake released, B42; an update that changed nothing counts as applied).
  Nothing the Active set created is unapplied at Observed, Reactive or Re-Inactive
  entry, nothing at all at Postponed entry and `slot_end`. **Cannot see:** values
  inside a pass (R8); strings and containers; planes the backend does not spill (a
  runtime-offset select of a very wide vector, a plane over 1024 bits); the orders
  LRM_NOTES 51 leaves open; a wrong value or mask at creation (only order).
- **R20** (phase 2): a `->>` trigger happens only inside an NBA or Re-NBA pass, of
  the oldest event pended and not yet triggered, an event on the chain once; at
  `slot_end` and Postponed entry nothing pended is untriggered. A `->>` form that
  fires its event itself outside a pass breaks the first clause. Catches B21, B41.
- **R24** (phase 2): after `finish` until the finals start: no `nba_create`/
  `nba_stage`, `pend`, `trigger`; a `wake` only by the completion that makes a
  frame leave (`child`, `callee`, `await`); a `dispatch` only from a ring and only
  of an activation such a wake queued after the finish. An activation queued
  before the finish is never dispatched. **Cannot see:** code that runs on and only
  prints. Catches B37; B19 and B34 when the code that ran on stored, staged,
  triggered or woke.
- **R6** (phase 3). R6.1: after `change(x)` or `trigger(o)`, every `Parked(C)`
  with an entry the write satisfies gets a `wake` before the next `dispatch`,
  `park`, `region` or `slot_end`; a level write the code does not classify is a
  change to every `any` entry. R6.2: a `wake` by a store needs a `change` of the
  same `x` since the last boundary that satisfies its fact: a no-change write
  wakes nobody. R6.3: at each `slot_end`, a still-`Parked(C)` whose entry is
  satisfied by x's change from its bytes at the park to its bytes now is a
  violation. R6.3 reads design memory, so it sees stores no bracket reports and
  signals the code skipped (S19); it reads scalars, vectors and memories of at
  most 2048 bytes. **Cannot see:** a change that reverts within the slot on an
  unbracketed path; content behind a handle (B16); a string's compare; a spurious
  wake on a level path; a class-property notifier. Catches B7, B25 (R6.3), B8's
  shape if unbracketed, B12's wake half.
- **R7** (phase 3): each fact in `change(x)` equals Table 9-2 on old/new bit 0,
  ranking 0 < x = z < 1 (`pos` on rise, `neg` on fall, only 0/1 for a 2-state
  slot; R7.1); `changed` equals "a plane or the z word differs" (R7.2; where the
  bracket did not read the z word, a differing plane must make it true). Catches
  B5.
- **R22** (phase 4). R22.1: a `join_none` child is never dispatched inline, nor a
  `join_any` sibling once one child has completed. R22.2: a child completes once,
  into the join record of the fork that created it. R22.3: the `child` wake of a
  parent parked at a join comes at the completion the join is due at (last of
  `join`, first of `join_any`) before the next boundary. R22.4: a parent passes a
  join only once every child of a `join` or one of a `join_any` has completed and
  every announced child was created, only the join of a fork it made. **Cannot
  see:** whether a `join_none` child starts when the parent blocks and not later
  (R1); the children of a fork in a function.
- **R5.5, R6.4** (phase 4, S9): a guarded group is one activation running each
  member behind a guard on that member's own list. R6.4: a write satisfying an
  entry of a member's list owes that member a run in the activation the write
  wakes or finds running, and every owed member has run by the time the activation
  parks at its static control; a member that has run is owed none (a fused group
  runs producers first). R5.5: a member runs only when a write satisfying its own
  list was seen, or a wake that names no trigger (seed, `disable`, `kill`, an
  event) set every bit; where two events of the group share a trigger bit
  (`exact` false; costs precision only) a sibling's event may run it. Catches B15.
- **R16** (phase 4, S26). R16.1: after a store evaluates a value at an inertial
  site, the runtime keeps the pending update when the value equals the one it
  holds, cancels it for any other value, and arms a new one unless the value is
  the target's current one (10.3.3 steps b to d). R16.2: the generated code arms
  the record that decision asked for, with its epoch. R16.3: the wheel fires a
  record at the tick its delay ends (zero delay: at once) and loses none. R16.4:
  the runtime applies a record exactly when nothing superseded it. R16.5: a fired
  update is applied by the commit at the top of its slot before Active; a zero
  delay's lands in an NBA pass of its slot (the reading `emit_inertial_arm` cites;
  the rule text's Active-region update is not asked of it); none left unapplied at
  slot end. **Cannot see:** the values and compares that gave `same_pending`/
  `same_cur`.
- **R11** (phase 4). R11.1: a `<= #d` update is created by its timer at the tick
  its delay ends and a record whose delay ended is released by the end of that
  slot. R11.2: a `<= @e` update is created at the occurrence of its control that
  completes its count (`repeat(n)`), not before; the checker counts occurrences
  from its own `change` and `trigger` events and owes the release before the next
  dispatch, park or region. Catches B23. **Cannot see:** the value sampled; the
  detached `->> @(x) e` subscription; the blocking `repeat(n) @` form.
- **R14** (phase 4). R14.1: a variable a `force` or procedural `assign` owns holds
  the bytes its last override store left at the end of every slot, every NBA pass
  and when the layer ends; an override store needs its layer in force and an assign
  never stores under a force. R14.2: the bits of a net an active force site lays
  over hold the site's value after the force store, after each resolver store and
  at slot end (bits two sites cover are not asked). R14.3: a force is followed by
  the store of its value, and a net release by a store of the net by its resolver,
  before the next boundary. Catches B10, B26 (R14.3), B33 (R14.2), B35, B47
  (R14.1). **Cannot see:** the fold of the drivers; which write path ignored a
  force; the value an override should give.
- **Also phase 4:** R15.1, R17.1 (time zero: B2, B24), R1.1, R1.2, R2.2, R2.3,
  R4.1, R4.2 (regions, `#0` batch, timers, run-once bodies), R25.1, R25.2 (B39),
  R23.1–R23.5 (block occupancy, disable reach, inherited blocks, abort obeyed,
  force wake; B27, B29). R23.4 found a real bug: `p.kill()` of an always parked at
  its static leading control ran the body once more (fixed).
- **Out of reach of every phase:** frontend lists (B4, B6, B31); B1; B11 ring
  sizing (the ring guard reports it); B14 sync handoff; B17 a conversion before
  the park records its deadline; B18 lifetime (frame poisoning and ASan catch it);
  B36 except through R14; B45, B46 (R26's text). **Not yet:** R26.

## Integration

- A violation ends the run like an interrupt: the checker sets a halt that
  `rt_wheel_advance` reads, a refused `dispatch` skips its resume, the finals are
  skipped and `rt_run` returns; a host-side hook in `Jit.h` then receives the
  report after the JIT returns (never inside it, which has no unwind tables).
- `clotho_test` (extra-asserts build) installs it always on via `test_main.cpp` and
  the hook throws unless the running test case is listed, naming rule, time,
  region, process, control (file:line), cause and last events; a design in a child
  process reports through `CLOTHO_TRACE_REPORT=<temp file>`; the config matrix runs
  it in every variant; `clotho run` prints `clotho: scheduler trace violation:` and
  the report; the sv-tests nightly classifies it as a `trace` class that fails the
  job unless `sv-tests-known.txt` lists it.
- Known list `tests/trace-check-known.txt` (format of `config-matrix-known.txt`,
  rule first in the reason): `bug` = a Clotho bug with a postmortem row or
  `docs/TODO.md` entry; `rule` = the LRM allows what the predicate refuses, naming
  the rule to reword. An entry covers only its own rule; a listed test that runs
  without violating fails the run, so the list does not outlive its cause. The
  suite prints a summary with per-path NBA creation, pass, pend, trigger and
  finish counts, so a checker that stopped emitting shows as zero.
- Cost: ~55 phase-1 emission sites; bucket scans are inlined into every store
  bracket (S18), so `wake` sites grow with store sites × buckets. Estimates: ~2 ns
  per call, ~50 ns per activation lifecycle (under 2× on scheduler-bound runs),
  phases 2–3 +20–40 ns per serviced store and per NBA plus ~10 ns per slot and a
  hash per waited signal (the cost to watch for waited memories); the suite is
  LLVM-bound.
