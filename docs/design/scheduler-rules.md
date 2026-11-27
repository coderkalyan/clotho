# Scheduler rules and speedups

Tier-3 design doc: the event rules of IEEE 1800 that the backend relies on, the
speedups that implement or bypass each, and the event-scheduling bug history
mapped onto both (as of commit 26fade75). Event bugs keep shipping from the
backend's speedups and few were found by the suite itself, so this says where
checks have to look.

The rule list ("Rules" below) is normative: code that disagrees with a rule is a bug
unless the rule changes first. **Not yet** marks a rule the code does not follow
today. Every rule's wording is **not yet checked against the LRM text** (no copy
was available); clauses are cited as the code, `docs/LRM_NOTES.md` and
`docs/design/` already cite them. The speedup inventory, postmortem and gap tables
are descriptive. A new speedup gets an inventory row (gate, as-if argument); a new
rule gets pinning tests; an event-bug fix updates the postmortem.

## Plan

- Backend first: the speedups under test are in `src/ir/llvm/` and
  `src/runtime/`. Frontend lowering (sensitivity inference, event-control shape:
  B4, B6, B31) is out of reach of every step below.
- Reference semantics are defined over Clotho IR, not SV source; the reference
  scheduler is Rust and shares no code with the backend.
- Order of work, each step catching what the previous cannot: (1) this catalog;
  (2) config differential, every speedup gate off in turn (sees gated speedups
  only); (3) trace plus rule checker (`scheduler-trace.md`: wake discipline, NBA
  order, missed wakes, no expected output needed); (4) Rust reference scheduler
  enumerating LRM-legal orders, a legal-set oracle (iverilog has no `->>`,
  applies event-controlled updates in Active and merges updates of some target
  shapes; also finds tests resting on an order 4.7 leaves open); (5) event
  generator weighted to the untested cells below; (6) mutation testing of the
  speedups. **Not yet:** steps 4–6.

## Speedups

A literal LRM 4.5 scheduler keeps a queue per region, schedules every sensitive
process per update event, re-registers each wait, and performs NBA updates one by
one in creation order. Each mechanism below changes that. 23 of 29 cannot be
turned off (**ungated**), so a bug in one is invisible to a config differential;
42 of the 51 bugs below involved an ungated one.

| Mechanism | Gate | As-if argument |
|---|---|---|
| Static subscription: a leading event control hoists into per-(signal, edge) buckets once and the body runs body-first in a forever loop; a body with a park that arms the wake word (event control, `wait`, `expect`, sync queue, `wait fork`, `await`) instead waits at its loop top as a dynamic waiter, started by the seed to register at its first run | none | a bucket entry is the event control evaluated once for the run, so it must be inert whenever the process is not waiting at that control; the one-wake token makes it inert only from the wake to the re-arm store of the loop's own park, so a park that arms the word would make the entry live there and resume the process at that park (B51). Cost: a registration per activation, on processes that are coroutines already |
| Wake word as one-wake token: a waker pushes only if the word is 0 and sets it; held from the wake to the re-arm store, including `#0`, join, inline fork/task, and `#delay` under claim gating | none | a queued or running process is not at an event control, so a further event has nothing to wake (9.4.2); ring and bucket size is bounded by one entry per process, which holds only while every park is accounted for (B11) and no static entry is live at a park that arms the word |
| Topological subscription order, FIFO ring | none | 4.7 leaves active order open; performance only |
| Table-driven seed: one row per schedule group in creation order; `self_start` groups (continuous assigns, port copies, always_comb, event nets) queued with the word preset to 1 plus every trigger bit; an always that waits at its head is queued ahead of every other group and registers at its first run; PreInit stores are silent | none | time-zero evaluation (10.3, 4.9.1, 9.2.2.2); the preset word stops a time-zero store queuing a second entry (B3); nothing scans before the drain, so fill order does not matter |
| Deferred always_comb start: queued after every other body, a fused continuous assign with it | none | 9.2.2.2; 4.9.1/4.7 leave a continuous assign's time-zero order open (LRM_NOTES 44) |
| Thunk: a suspension-free `always` becomes a plain function through a tagged pointer | `thunk` | same wake-word timeline and FIFO order as a coroutine |
| V1 fusion: identical canonical sensitivity runs as one body | `fuse` | member wake sets equal the group's; no member blocking-writes its own sensitivity |
| Comb fusion: dependent pure comb processes run producer-before-consumer on the union sensitivity | `comb_fuse` (needs `fuse`) | a spurious member run is unobservable (pure body, reads within sensitivity, writes change-detected); a collapsed delta wave is a legal 4.7 schedule |
| Member guards: the wake word carries trigger bits so each member of a heterogeneous group runs only if its own event fired | `regions` | guards only remove runs the union subscription added; a wake that cannot name its trigger sets every bit |
| Schedule groups: thunk groups of several instances waiting on one (signal, edge) set share one subscription, word and dispatcher | none (needs `thunk`) | no row writes a signal of the shared set, so none wakes another |
| Code shared across instances: a unit's groups and subroutines lower once and run with each instance's record (wake words, buckets, masks, ports) | `dedup`, `split` | shared code is each instance's own lowering up to symbols; a taint list keeps instance facts out; checked by `verify_shared_code` and twin mode |
| Run-once regions: Preponed, Observed, Re-NBA processes are in no queue | none | timing-free bodies; a second Observed run in a slot finds no clocking event; same assumed for Re-NBA drives [INFERENCE] |
| Region elision: a region's code exists only if some construct can fill it (`has_nba` incl. `->>`, `has_inactive`, reactive set, Observed, `$finish`, VCD, `$strobe`, `$monitor`) | none | an empty region is a no-op; relies on each predicate covering every source (B18, B20) |
| Reactive continuous ring: a program's port copies, assigns and resolvers drain before program code | none | 4.7 leaves Reactive order open (LRM_NOTES 50) |
| Inline runs: `join`/`join_any` children run at the spawn on the parent's stack; a task call resumes its callee inline | none | the parent is about to block (9.3.2, per `lower_fork_inst`); a task call is synchronous; the running parent's word must read "queued" (B28, B32) |
| Claim gating: park claims, the flag hold at a `#delay` park and ring-overflow checks only in a design that uses `disable` or process control | none | without a second waker the one wake a park expects is the only one |
| Cooperative `$finish`: tested on each drain's queue-empty edge and after may-finish call sites only; staged NBAs are left uncommitted | none | 20.2; a call that cannot reach `$finish` needs no test |
| Store-site wake service: every write path brackets its store inline (snapshot, edge facts, bucket scans, trigger, class-property notifiers); no update-event queue | none | the update happens at the store, so its wake can too; Table 9-2 is computed there; relies on every write path being bracketed (B7, B12, B16) |
| Wake-service skipping: no snapshot or scan for a signal no waiter kind watches; the z snapshot only for level waiters; a wide store snapshots only the words it touches | none | nothing can observe the skipped work; relies on the waiter predicate covering every kind (B8) |
| z elision: a signal may-z proves never-z loses its z word | `z_elision` | x↔z cannot occur on it |
| Continuous assigns, port copies, gate-input temps, resolvers, expression event nets as processes woken by their operands | none (frontend shape) | the net's update is a later Active event of the same slot (4.7); force and release must bypass it (B10, B26, B33) |
| NBA block commit: one staged value per NBA pass per scalar target, one enqueue and commit per straight-line block, one wake on old != final | none | holds only if no waiter observes an intermediate update, false for edge waiters (B48; fix unmerged, `nba-glitch`) |
| Fixed NBA staging order: block chain; array/aggregate/container/string record queues; intra ready lists; then `->>` | none | a signal takes one path or its plain NBAs are also copied onto its ready list (B38); zero delays take the plain path (B9, B22) |
| Timed-update records: `<= #d`/`<= @e` are records on per-site ready lists batched by release moment, one wake per site | none | commit order is creation order (LRM_NOTES 51); one wake per site has the block-commit hazard (B49) |
| `->>` pend chain: nonblocking triggers drain in the NBA region in execution order; a `->> #d` expiry pends onto it | none | 15.5.1 |
| Inertial commit at the top of the slot: a continuous assign's delayed update fired by the wheel commits before the Active drain; an epoch cancels superseded updates | none | 10.3.3: the update is an Active event (LRM_NOTES 9) |
| Event objects: push-front waiter lists; `always @(e)` nodes linked once by the seed (only when no event variable can be retargeted; otherwise each pass re-reads the handle); `.triggered` is `stamp == now`; a monomorphic event's object is a constant | none | 4.7 leaves wake order open; 15.5.3 makes `triggered` last for the slot; 15.5.5: a re-armed wait uses the current object, a parked one stays put |
| Timing wheel: timers due in one tick fire last-armed-first, all before that slot's Active drain | none | 4.7 |
| Published report generation: the running thread's deferred-report generation counter travels through one global, republished after each park (a fork child takes a pooled cell) | none | a body runs in its caller's thread, so what it reports and flushes belongs to that thread (16.4.2); relies on every park republishing and on a runtime-ramped body publishing null |

- Not on main: self-only store elision and per-group alloca privatization
  (`self-wake`, `rank-order` branches), a rank-dispatched ready bitmap
  (`rank-order`). `nba-glitch` adds two ungated fixes: per-update spill records
  for observed scalars (B48) and in-place calls of event nets from operand scans
  (B50).
- `o3`, `gc_stress` and `verify_shared_code` are configuration axes that do not
  change scheduling.

## Rules

Clause as cited in the code and notes. Pinning tests are in `tests/*_test.cpp`;
grep the rule's mechanisms there.

- **R1** A slot runs Preponed, Active, Inactive, NBA, Observed, Reactive,
  Re-Inactive, Re-NBA, Postponed; a region that gets work sends control back to
  the first non-empty one; time advances only when every region is empty.
  (4.4, 4.4.2.x, 4.5)
- **R2** A delay resumes at t+d, never earlier. `#0` resumes in Inactive of the
  same slot, after Active empties and before NBA, all together. A delay with an x
  or z bit is zero. (4.4.2.3, 9.4.1; LRM_NOTES 39)
- **R3** Events in one region, and processes woken by one event, run in any
  order; statements of one begin-end stay ordered. (4.7)
- **R4** Preponed samples before any process of the slot; Observed runs after
  Active and NBA settle; `$strobe`, `$monitor`, VCD and final deferred reports
  read settled values in Postponed. (4.4.2.1, 4.4.2.5, 16.4, 21.2.2)
- **R5** A process waits only from the moment it reaches an event control,
  resumes once however many listed events occur, and only on a listed event.
  (9.4.2)
- **R6** Every change of a variable or net by any write path wakes its waiters;
  a write that changes nothing wakes nobody; a write through a `ref` formal wakes
  at the write (the call passes a wake thunk). (9.4.2, 13.5.2)
- **R7** Only bit 0 makes an edge: 0→x, 0→z, 0→1, x→1, z→1 are posedges, the
  mirrors negedges, `edge` either; x↔z changes the value but is no edge.
  (9.4.2, Table 9-2)
- **R8** Each update in a slot is its own event on its own transition, blocking
  or NBA; a change that reverts within the slot is still a posedge and a
  negedge; `repeat(n) @` counts each occurrence. (4.6 b, 9.4.2, 9.4.5)
  **Not yet** for NBAs (fix on `nba-glitch`).
- **R9** `@(expr)` over a select, member or operator waits for a change of the
  expression's value re-evaluated at each update of an operand. (9.4; 15.5.3 as
  `nba-update-order.md` on `nba-glitch` cites it) **Not yet:** evaluated once
  after operands settle (fix on `nba-glitch`); the same gap covers waits over
  class properties and virtual-interface members, a list's terms included
  (`lower_sampled_event_wait`), so the fix has to reach them.
- **R10** `wait(c)` does not suspend if `c` is already true, else resumes once it
  becomes true; x is false. (9.4.3)
- **R11** An intra-assignment control samples the right-hand side when the
  statement executes; a `<= #d` or `<= @e` update is created when the delay
  elapses or the event occurs; `repeat(n)` counts occurrences. (9.4.5, 4.9.4)
- **R12** An NBA samples its RHS when it executes; updates are performed in
  creation order (a plain NBA's when it executes, a timed one's when released); a
  zero delay is a plain NBA. (4.6 b, 10.4.2, 4.9.4; LRM_NOTES 51: a plain NBA
  between an arm and its occurrence is undecided)
- **R13** NBA commits wake processes into Active of the same slot; the slot ends
  only when every region is empty. (4.5)
- **R14** A force or procedural assign overrides from its statement on; an NBA is
  checked against it when it commits; releasing a net assigns the driven value at
  once (past a net delay too) and a driver change under a force gives readers no
  event. (10.6.1, 10.6.2, 4.9.2; LRM_NOTES 49)
- **R15** A continuous assign is evaluated at time zero and again when an RHS
  operand changes (operands only, not reads inside a called function); port
  connections and gate-input expressions are implicit continuous assigns.
  (10.3, 10.3.2, 4.9.1, 4.9.6, 23.3.3)
- **R16** A delayed continuous assign or net delay is inertial: the update lands
  in Active at t+d and a newer change cancels a pending one. A zero delay (a
  `#0`, or a delay with an x or z bit) lands in the NBA region of the slot, as
  iverilog 13 does. (10.3.3, 28.16; LRM_NOTES 9)
- **R17** always_comb and always_latch run once at time zero after every initial
  and always has started; sensitive to their reads (including in called
  functions) minus their own writes; `@*` sees only function arguments and keeps
  read+written signals. A member read through a virtual-interface handle is in the
  sensitivity of `@*` and `always_comb` (and the handle with it); a class property
  read through a handle is in that of `@*` (and the handle) and adds nothing,
  handle included, to `always_comb` (9.2.2.2.1); a class method call adds only
  its argument expressions to `always_comb`, not the handle nor what the body
  reads, while `@*` and `wait` read the handle too. A body that reads either
  through a handle waits in its own loop (`lower_inferred_loop`) because a static
  subscription cannot name the instance or object a handle names. (9.2.2.2,
  9.2.2.2.1, 9.2.2.2.2, 9.2.2.3, 9.4.2.2; LRM_NOTES 44, 57)
- **R18** Every initial and always starts at time zero; an always's leading event
  control is a wait, not a run; an `always` with no control loops; a leading
  control of an initial blocks. (9.2.1, 9.2.2, 9.4)
- **R19** `-> e` wakes the processes waiting at that moment; `e.triggered` is true
  from the trigger to the end of the slot. (15.5.1, 15.5.3)
- **R20** `->> e` triggers in the NBA region, `->> #d e` in the NBA region of the
  expiry slot; several fire in execution order. (15.5.1, 4.6 b)
- **R21** Assigning an event merges the two objects; a control listing two names
  of one object counts one occurrence. (15.5.5, 15.5.5.1)
- **R22** `join` waits for every child, `join_any` for the first; `join_none`
  children start only when the parent blocks or ends. (9.3.2)
- **R23** `disable` and `kill` end an activity once, at the moment they run, and
  end the children forked inside the target; an ended activation is never resumed
  by the wake it was parked on; an aborted waiter hands its wake to the next.
  (9.6.1–9.6.3, 9.7; 15.3, 15.4)
- **R24** After `$finish`, nothing more of the finishing thread runs, nor any
  process it woke; `final` blocks run. (20.2, 9.2.3)
- **R25** Program code and program continuous assigns run in Reactive; Clotho
  settles port copies before program code reads them. (24.3.1, 24.3.2, 4.7;
  LRM_NOTES 50)
- **R26** A pending deferred report, or unique/priority violation report, of a
  thread flushes when the thread starts an activation or resumes from an event
  control or wait (inside a called task too); a deferred report also when its
  outermost scope is disabled (16.4.4), a violation report does not; a fork child
  is a thread of its own; `$monitor` prints when an argument other than a time
  function changes. (12.4.2.1, 12.5.3.1, 16.4.2, 16.4.4, 21.2.2; LRM_NOTES 18,
  22, 54)

## Postmortem: 51 event bugs fixed since 2026-06 (B1–B51)

Scope: every event-scheduling fix on main, plus the three on `nba-glitch`
(B48–B50, unmerged, still presumed open on main; iverilog 13 agrees with the
per-update reading for a scalar) and `force-nba-commit` (B47). Features,
non-scheduling crashes and value bugs, GC rooting and performance changes are
excluded. The per-bug table (commit, rule, speedup, how found, why the tests
missed it) is in git history of this file.

- **How found:** 16 by review (incl. sibling checks), 8 by sv-tests, 4 by the
  suite itself, 2 by the shared-code check, 3 by a real design or the LRM's own
  example, 1 from a documented gap, 1 by this review (B51), 15 unrecorded.
- **A wake service per write path.** The wake bracket is emitted separately for
  every write path (blocking store, block commit, record-queue commits, intra
  commit, file I/O, container mutation, resolver, force); bugs where one path
  lacked what another had: B7, B8, B12, B16, B33.
- **One fact decided in two places:** B12 (classification and dispatch
  disagreed), B25 (a flag reset on one lowering path only), B37 (the ring made
  only if an earlier body made it).
- **Two features at once**, each fine alone: `disable` × inline fork or task
  (B28, B32), `$finish` × virtual call (B19), force × net delay (B36), virtual
  interface × twin instances (B12).
- **Same-slot update order has no usable external oracle** (B38, B40, B41, B48):
  iverilog applies event-controlled updates in Active, merges updates of some
  target shapes and lacks `->>`; Verilator orders by source position. Expected
  values there come from the LRM.
- **B51** (found by this document): a body subscribed statically through its
  leading control (and in `clk`'s static `pos` bucket) that also parked at an
  intra-body `@(posedge done)` registered in both places on one wake word; the
  second `clk` posedge resumed it at the inner wait, and the stale `done` entry
  later resumed the next activation at its loop top (output `3 woke n=1`, iverilog
  13 and 9.4.2: `4 woke n=1`). Fixed in 2bff14f1: a body with a park that arms the
  wake word is not subscribed; it waits for its list at its loop top, as
  `forever begin @(list) body end` says.

## Cells with no test

Cells are a rule × speedup pair; the 18 that have had bugs have feature tests on
main except the R8/R9 cells (tests only on `nba-glitch`); see git history for the
full grid.

- R8 × NBA block commit, R9 × event nets: two NBAs to an observed scalar in one
  slot, and a select that changes and changes back (fixes and tests only on
  `nba-glitch`).
- R6 × wake-service skipping: waiter kinds (static, dynamic, vif, `<= @` trigger,
  class-property notifier, event net) crossed with write paths (blocking, block
  commit, record queues, intra commit, file I/O, DPI output, `ref`, vif,
  force/release, resolver). [INFERENCE: no such matrix in `tests/`]
- R1, R13, R20 × region elision: the region-use predicates (`has_nba`,
  `design_uses_nb_events_`, `has_inactive`, reactive set, `has_renba`) are tested
  only through feature tests; there is no gate. R2 × region elision: `#0`
  resuming in Inactive before NBA is pinned only through `->> #0` and gate tests.
- R17 × deferred always_comb start / schedule groups: a late-start always_comb
  group whose schedule group has rows from several instances [INFERENCE].
- R24 × cooperative `$finish`: NBAs staged in the slot of a `$finish` stay
  uncommitted [INFERENCE: no test found].
- R1 × run-once: Observed reached again from the reactive set for an assertion
  clocked by a program signal is refused (`docs/TODO.md`).
- Gates: `comb_fuse` and `o3` are never set in a test; `dedup`, `split` and
  `z_elision` in one case each.
- Closed: R23 × static subscription (the trace's R23.4 found `p.kill()` of an
  always parked at its static leading control ran the body once more; `lower_group`
  now polls after that park).

## Not settled without the LRM

- The wording of every rule above.
- Region clause numbers in comments disagree: Observed is cited as 4.4.2.5
  (`emit_active_run` at property evaluation, `Analyses.cpp`) and 4.4.2.4 (same
  function at the report flush), while `event_test.cpp` and 1f0c6086 cite 4.4.2.4
  for NBA.
- Clause 15.5.3 is cited for `triggered` (R19, `named-events.md`) and, in
  `nba-update-order.md` on `nba-glitch`, for re-evaluating an expression event on
  an operand change (R9).
- Whether 4.5 lets every NBA update of a pass run before any woken process; the
  per-update wakes on `nba-glitch` rest on that reading.
- When an expression event control is re-evaluated (9.4): at each operand update
  (`nba-glitch`) or when the waiter runs (iverilog).
- The cases LRM_NOTES 51 leaves undecided: a plain NBA between an arm and its
  occurrence, and updates released in the opposite order to their arms.
- Whether a `$finish` may leave NBAs staged in its slot uncommitted (20.2).
- Whether running `join` children inline at the spawn is within 9.3.2
  (`lower_fork_inst` asserts it is).
- Two `always @*` blocks that share a loop variable oscillate under per-store
  wakes and abort at the oscillation limit (3a58c8f7), where iverilog converges;
  whether the LRM requires convergence is not decided.
- B51 is decided against 9.4.2 as cited and against iverilog 13; the clause text
  was not read.
