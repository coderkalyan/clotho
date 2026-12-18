# Scheduler rules, speedups and event-bug postmortem

The event rules of IEEE 1800 that Clotho's backend relies on, the speedups that
implement or bypass each one, and every event-scheduling bug fixed since
2026-06, mapped onto both. Event bugs keep shipping from the backend's speedups
and few were found by the suite itself, so this says where checks have to look.

The rule catalog is normative, like `kernel.md` and `architecture.md`: checks are
written against it, and code that disagrees with a rule is a bug unless the rule
changes first. The speedup inventory, postmortem and cells are descriptive (as of
commit 26fade75). **Not yet** marks a rule the code does not follow today; delete
the marker when it does. Every rule's wording is **not yet checked against the LRM
text** (no copy was available); each cites the clause as code, `docs/LRM_NOTES.md`
or `docs/design/` already cite it. Tests are cited by file.

Keeping it current: a new scheduling speedup gets a row in the inventory (gate,
as-if argument); a new rule a row in the catalog with its pinning tests; an event
bug fix a row in the postmortem and an update to its cell.

## Verification plan

Decided by the maintainer (2026-11-24): backend first (`src/ir/llvm/`,
`src/runtime/`); frontend lowering is out of scope, so sensitivity-inference and
event-control-shape bugs (B4, B6, B31) are out of reach of every step. Reference
semantics are defined over Clotho IR, not SystemVerilog source. The reference
scheduler is written in Rust and shares no code with the backend.

- Step 1, this document: names the rule × speedup cells so reviews and tests aim at them.
- Step 2, config differential: every test design run with each speedup gate off.
  Catches a gated speedup that changes an order-independent design (B25, B43); blind
  to ungated speedups. Landed as config-matrix mode (`tests/ConfigMatrix.h`, opt-in
  `CLOTHO_CONFIG_MATRIX=1`, `docs/VERIFICATION.md`), covering `fuse`, `comb_fuse`,
  `thunk`, `dedup`, `split`, `z_elision`, `o3`, `gc_stress`, `tier_up`; legitimately
  order-dependent designs go in `tests/config-matrix-known.txt`. **Not yet:** this
  document's earlier claim that `comb_fuse` and `o3` are never set in a test is stale
  and was not re-audited.
- Step 3, scheduler trace and a rule checker (`scheduler-trace.md`): violations visible
  in any design's trace with no expected output (resume of an activation not at its
  wait B51, double resume B13/B28, NBA updates out of creation order B38/B40, missing
  wake B7/B16).
- Step 4, Rust reference scheduler enumerating LRM-legal orders (legal-set oracle):
  outputs outside the legal set where no external oracle exists (iverilog has no `->>`,
  applies event-controlled updates in Active, merges updates of some target shapes);
  also finds tests resting on an order 4.7 leaves open.
- Step 5, event generator weighted to the cells below: `disable` × inline fork or task,
  `$finish` × virtual call, force × net delay, virtual interface × twin instances.
- Step 6, mutation testing of the speedups (a dropped flag hold, skipped wake bracket,
  reordered commit): the empty cells below.
- `corpus.md` (proposed) plans a runner over every case.

## Speedup inventory

A literal LRM 4.5 scheduler keeps an event queue per region, schedules every
sensitive process on each update event, registers an event control each time a
process reaches it, and performs NBA updates one by one in creation order. Each
mechanism changes one of those. Gate "none" means it cannot be turned off for a
differential run.

| ID | Mechanism | Gate | As-if argument (and what it relies on) |
|---|---|---|---|
| S1 | **Static subscription.** An `always` with a leading event control has it hoisted as the process's list; while no park of the body arms the wake word (`TagInfo::arms_wake`: event control, `wait`, `expect`, sync queue, `wait fork`, `await`) the seed subscribes it once into per-(signal, edge) static buckets and the body runs body-first in a forever loop. A body with such a park waits for the list at its loop top as a dynamic waiter, started by the seed to register at first run (B51). | none | A bucket entry is the event control evaluated once for the whole run, so it must be inert whenever the process is not waiting there; S2 makes it inert only while the word is held set, wake to re-arm store. A park that arms the word makes the entry live there and it would resume the process at that park, so such a body is not subscribed. Cost: a registration per activation, on processes that are coroutines already. |
| S2 | **Wake word as one-wake token.** A waker pushes only if the word is 0 and sets it; it stays set from the wake to the re-arm store before the next park (`emit_arm_wake_word`), including parks a second waker can reach (`#0`, join, inline fork or task, `#delay` under S16). Ring and bucket capacities are sized from this one-entry-per-process bound. | none | A queued or running process is not at an event control, so a further event has nothing to wake (9.4.2). Holds only while every park is accounted for (B11) and no static entry is live at a park that arms the word (S1). |
| S3 | **Topological subscription order and FIFO ring.** Bucket entries in topological order of the blocking-write wake graph, popped FIFO: producers before consumers. | none | 4.7 leaves active order open; affects performance only. |
| S4 | **Table-driven seed and time-zero runs.** One row per schedule group in creation order. `self_start` groups (continuous assigns, port copies, always_comb, event nets) are queued with their word preset to all ones (every trigger bit, S8); buckets and persistent event nodes are filled before the drain; an always that waits at its head (S1) is queued ahead of every other group and registers at first run. PreInit stores are silent. | none | Time-zero evaluation (10.3, 4.9.1, 9.2.2.2). The preset word stops a time-zero store queuing a second entry (B3); nothing scans before the drain, so fill order is free. |
| S5 | **Deferred always_comb start.** A schedule group with an always_comb or always_latch member is queued after every other body; a continuous assign fused with one starts with it. | none | 9.2.2.2; 4.9.1 and 4.7 leave a continuous assign's time-zero order open (LRM_NOTES 44). |
| S6 | **Thunk.** A suspension-free `always` becomes a plain function called through a tagged pointer. | `thunk` | Same wake-word timeline and FIFO order as a coroutine. |
| S7 | **V1 fusion.** Processes with identical canonical sensitivity run as one body. | `fuse` | Each member's wake set equals the group's; the member order is one 4.7 order; no member blocking-writes its own sensitivity. |
| S8 | **Comb fusion.** Every comb-eligible process of an instance runs in one group, producer-before-consumer, subscribed to what its members wait on from outside the group (`comb-fusion.md`). A member whose body may store one signal twice in a run is gated: it runs only when an event on one of its own signals happened since the group last ran, as a trigger bit the static list entry sets in the group's word or as a changing store of an earlier member (B52). | `comb_fuse` (needs `fuse`) | An ungated member run that its own trigger did not ask for is unobservable: pure body, reads within sensitivity, each signal stored at most once per run and change-detected, so equal inputs store equal values and make no event. A gated member runs exactly when its own events fired (9.4.2). A collapsed delta wave is a legal 4.7 schedule. A signal only the group's own members write needs no subscription. |
| S10 | **Schedule groups.** Thunk groups of several instances waiting on one (signal, edge) set share one subscription, wake word and dispatcher. | none (exists only with `thunk` on) | No row writes a signal of the shared set, so no row wakes another. Rows run in scheduled-rank order. |
| S11 | **Code shared across instances.** A unit's groups and subroutines are lowered once and run with each instance's record (wake words, buckets, ports); one module per unit. | `dedup`, `split` | The shared code is each instance's own lowering up to symbols; a taint list keeps instance facts out. Checked by `verify_shared_code` and twin mode (`VERIFICATION.md`). |
| S12 | **Run-once regions.** Preponed, Observed and Re-NBA processes are in no queue: Preponed at the top of a slot, Observed at each settle, Re-NBA in its region. | none | These bodies are timing-free. A second Observed run in a slot finds no clocking event and does nothing; same assumed for Re-NBA drives [INFERENCE]. |
| S13 | **Region elision.** A region's code exists only if some construct can fill it (`has_nba` including `->>`, `has_inactive`, reactive set, Observed, `$finish`, VCD, `$strobe`, `$monitor`). | none | An empty region is a no-op. Relies on each predicate covering every source (B20, B18). |
| S14 | **Reactive continuous ring.** A program's port copies, assigns and resolvers drain before program code. | none | 4.7 leaves order inside Reactive open (LRM_NOTES 50). |
| S15 | **Inline runs.** `join`/`join_any` children run at the spawn on the parent's stack; a task call resumes its callee inline. | none | The parent is about to block on the children (9.3.2), and a task call is synchronous. The running parent's word must read "queued" (B28, B32). |
| S16 | **Claim gating.** Park claims, the flag hold at a `#delay` park and ring-overflow checks are emitted only in a design using `disable` or process control. | none | Without a second waker, the one wake a park expects is the only one. |
| S17 | **Cooperative `$finish`.** The finishing flag is tested on each drain's queue-empty edge and after may-finish call sites only; NBAs already staged are left uncommitted. | none | 20.2. A call that cannot reach `$finish` needs no test (`cooperative-finish.md`). |
| S18 | **Store-site wake service.** Every write path brackets its store inline: snapshot, edge facts, bucket scans, trigger fire, class-property notifiers. No update-event queue; PreInit and Preponed stores are silent. | none | The update happens at the store, so its wake can too, and Table 9-2 is computed there. Relies on every write path being bracketed (B7, B16, B12). |
| S19 | **Wake-service skipping.** No snapshot or scan for a signal no waiter kind watches; only waited edges get a bucket; the z snapshot only for level waiters; a wide store snapshots only the words it touches. | none | Nothing can observe the skipped work. Relies on the waiter predicate covering every waiter kind (B8). |
| S20 | **z elision.** A signal may-z proves never z loses its z word. | `z_elision` | x↔z changes cannot occur on it. |
| S21 | **Continuous assigns and nets as processes.** A continuous assign, port copy, gate-input temp net, net resolver and expression event net is each a process woken by its operands. | none (frontend shape) | The net's update is a later Active event of the same slot (4.7). Force and release must bypass it (B10, B26, B33). |
| S22 | **NBA block commit.** A scalar target keeps one staged value per NBA pass; each straight-line block has one enqueue and one commit function, which wakes once on old != final. | none | Holds only if no waiter observes an intermediate update; false for edge waiters (B48; fix unmerged). |
| S23 | **Fixed order of NBA staging paths.** Commit order: block chain; array, aggregate, container and string record queues; intra ready lists; then `->>`. | none | A signal takes one path, or its plain NBAs are also copied onto its ready list (B38). Zero delays take the plain path (B9, B22). |
| S24 | **Timed-update records.** `<= #d` and `<= @e` updates are records on per-site ready lists batched by release moment; the commit applies a site's records and wakes once. | none | Commit order is creation order (LRM_NOTES 51). One wake per site has S22's hazard (B49). |
| S25 | **`->>` pend chain.** Nonblocking triggers queue on one chain drained in the NBA region in execution order; a `->> #d` expiry pends onto it. | none | 15.5.1. |
| S26 | **Inertial commit at the top of the slot.** A continuous assign's delayed update, fired by the wheel, commits before the slot's Active drain; an epoch cancels superseded updates. | none | 10.3.3: the update is an Active-region event (LRM_NOTES 9). |
| S27 | **Event objects.** Waiter lists push-front; `always @(e)` nodes linked once by the seed; `.triggered` is `stamp == now`; a monomorphic event's object is a constant. | none | 4.7 leaves wake order open; 15.5.3 makes `triggered` last for the slot. **Not yet:** the event-monomorphism analysis named here was not found by grep. |
| S28 | **Timing wheel.** Timers due in one tick fire in list order, last armed first, all before that slot's Active drain. | none | 4.7. |
| S29 | **Published report generation.** The running thread's deferred-report generation counter is published through one global: a process group stores it at each activation and after each park, a task reads it in its ramp and republishes after its parks, a fork child takes a pooled cell. Bodies that cannot reach a unique/priority report or a waiting task touch none of it. | none | A body runs in its caller's thread, so what it reports and flushes belongs to that thread (16.4.2). Relies on every park republishing (`emit_suspend`) and a runtime-ramped body publishing null. |
| S30 | **Local nets.** A net only its own comb group names, written once by a whole-signal store preceding every load, lives in an alloca of the group's function with no instance-state slot. | `as_written` (`--as-written`) | No waiter, port, binding, event or VCD touches it and each activation stores it before any member loads it (`comb-fusion.md`). |
| S31 | **Self-written waits.** An `always` procedure's hoisted event control loses the variables of its unit that only that procedure's blocking assignments write (`prune_self_waits`, `SelfWaits.cpp`): no NBA, force, call argument, side-table handle, function, fork child, other process, child port binding or other unit's import writes them, and they are not ports or events. A list it would empty is kept. With the store into its own list gone, such a procedure can be a thunk (S6) and its stores skip the wake service when nothing else waits (S19). | `as_written` (`--as-written`) | A process waits only from when it reaches its event control (9.4.2), and such a variable changes only while the procedure runs, so its entries never fire at a moment the procedure waits. Not for continuous assignments, port copies, gates or always_comb (`self_start`): a continuous assignment's update is a later event that can wake its own process (10.3.2, 4.9.1). Relies on the write classification being a whitelist (an unclassified use keeps the entry) and on PreInit stores making no events (S4). |
| S32 | **Threaded active dispatch.** A thunk group's entry returns by asking `clotho.active_next` for the next activation and tail-calling it, so each entry has its own dispatch jump. `clotho.active_next` pops only a thunk at the active ring's head, only inside a chain the active drain started, counts it for the oscillation limit and reports its dispatch to the trace checker; anything else returns to the drain loop. | none (exists only with `thunk` on) | The ring is popped in the same FIFO order by the same rules as the drain; the drain still handles every coroutine, every empty-ring edge (`$finish`, regions) and every thunk another region's drain runs. Relies on a thunk body never running another drain. |
| S33 | **Port wake needs.** A bound port's wake code (`bound_store_fn`, `bound_notify_fn` and the store site's mask test) tests only the mask bits some binding of the port sets, joined over every instance and over every port a unit's binding ordinal names in any of its instances (`PortLayout::need`), and runs untested an Any bucket every binding has (`PortLayout::all`); a port no binding needs makes its stores call nothing. | `port_wake_needs` | A bit no instance's record has can never pass its test, and an Any bit every record has always does, since every change satisfies Any. Relies on the join reading what the records are filled from (`wake_mask`, checked by an assert in `fill_instance_records`), and on covering every port that code shared between instances can reach (B53). |

- `o3`, `gc_stress` and `verify_shared_code` are configuration axes for step 2 that
  do not change scheduling. S9 is retired and its number not reused.
- 24 of 32 mechanisms are ungated (S1-S5, S10, S12-S19, S21-S29, S32); the 8 with a gate
  are S6, S7, S8, S11, S20, S30, S31, S33. A bug in an ungated speedup is invisible to step 2.
  Of the 53 postmortem rows, 42 involve an ungated speedup, 3 only gated ones, 8 none
  (frontend lowering, sync queues, process control). Only B25, B43, B52 and B53 would
  have changed output with a gate off [INFERENCE for B25 and B43: read from each fix, not
  run; B52's tests pass with `comb_fuse` off; B53's with `port_wake_needs` or `dedup` off].
- Unmerged: U1 self-only store elision (a store whose only static waiter is the
  storing suspension-free group skips its wake service; branches `self-wake`,
  `rank-order`, gate `self_wake_elision`); U3 ready bitmap dispatched by rank
  (`rank_order`, uncommitted in the `rank-order` worktree). `nba-glitch` adds two
  ungated fixes: per-update spill records for observed scalars (B48) and in-place
  calls of event nets from operand scans (B50).

## Rule catalog

Wording not yet checked against the LRM text.

| ID | Rule | Clause as cited | Speedups | Pinned by |
|---|---|---|---|---|
| R1 | A time slot runs Preponed, Active, Inactive, NBA, Observed, Reactive, Re-Inactive, Re-NBA and Postponed. A region that gets work sends control back to the first non-empty one; time advances only when every region is empty. | 4.4, 4.4.2.1-4.4.2.8 (as the code numbers them), 4.5 | S12, S13, S14, S17, S26 | `clocking_test`, `program_test` |
| R2 | A delay control resumes the process at t+d, never earlier. `#0` resumes in the Inactive region of the same slot, after Active empties and before NBA, all such processes together. A delay with an x or z bit is zero. | 4.4.2.3, 9.4.1; LRM_NOTES 39 | S13, S28 | `gate_test`, `event_test`, `llvm_backend_test` |
| R3 | Events in one region run in any order, and processes woken by one event resume in any order. Statements of one begin-end run in order. | 4.7 | S3, S6, S7, S8, S10, S14, S15, S27, S28 | `comb_fusion_test` |
| R4 | Preponed samples before any process of the slot; Observed runs after Active and NBA settle. `$strobe`, `$monitor`, VCD and final deferred reports read settled values in Postponed. | 4.4.2.1, 4.4.2.5, 16.4, 21.2.2 | S12, S13 | `case_test`, `severity_test`, `strobe_test` |
| R5 | A process waits only from the moment it reaches an event control. It resumes once however many listed events occur, and only on a listed event. | 9.4.2 | S1, S2, S4, S6, S7, S8, S10, S11, S15, S16, S31 | `llvm_backend_test`, `comb_fusion_test`, `event_test`, `self_waits_test` |
| R6 | Every change of a variable or net, by any write path, wakes its waiters. A write that changes nothing wakes nobody. A write through a `ref` formal wakes at the write (the call passes a wake thunk). | 9.4.2, 13.5.2 | S6, S8, S10, S11, S18, S19, S21, S22, S23 | `llvm_backend_test`, `comb_fusion_test`, `case_test` |
| R7 | Only bit 0 makes an edge. 0→x, 0→z, 0→1, x→1 and z→1 are posedges, the mirrors negedges, `edge` either. x↔z changes the value but is no edge. | 9.4.2, Table 9-2 | S18, S20, S21 | `llvm_backend_test` |
| R8 | Each update in a slot is its own event on its own transition, from a blocking store or an NBA. A change that reverts within the slot is still a posedge and a negedge, and `repeat(n) @` counts each occurrence. **Not yet** for NBAs (fix on `nba-glitch`, B48-B49). | 4.6 b), 9.4.2, 9.4.5 | S8, S22, S23, S24 | `comb_fusion_test` (blocking only) |
| R9 | `@(expr)` over a select, member or operator waits for a change of the expression's value, re-evaluated at each update of an operand. **Not yet:** evaluated once after the operands settle (fix on `nba-glitch`, B50); the same gap covers waits over class properties and virtual-interface members, list terms included (`lower_sampled_event_wait` compares each term with its sample on wake), so the fix must reach them. | 9.4; 15.5.3 as `nba-update-order.md` on `nba-glitch` cites it | S21 | `event_test` (no glitch pin on main) |
| R10 | `wait(c)` does not suspend if `c` is already true, else resumes once `c` becomes true. x is false. | 9.4.3 | S2, S18, S19 | `wait_test` |
| R11 | An intra-assignment control samples the right-hand side and selects when the statement executes. A `<= #d` or `<= @e` update is created when the delay elapses or the event occurs; `repeat(n)` counts occurrences. | 9.4.5, 4.9.4 | S24, S27 | `intra_assign_test` |
| R12 | An NBA samples its RHS when it executes. Updates are performed in creation order: a plain NBA's update is created when it executes, a timed one's when released. A zero delay is a plain NBA. | 4.6 b), 10.4.2, 4.9.4; LRM_NOTES 51 (a plain NBA between an arm and its occurrence is undecided) | S22, S23, S24, S25 | `intra_assign_test` |
| R13 | NBA commits wake processes into the Active region of the same slot, and the slot ends only when every region is empty. | 4.5 | S13, S22 | `gate_test`, `llvm_backend_test`, `struct_test` |
| R14 | A force or procedural assign overrides from its statement on. An NBA is checked against it when it commits. Releasing a net assigns the driven value at once, and a driver change under a force gives readers no event. | 10.6.1, 10.6.2, 4.9.2; LRM_NOTES 49 | S18, S21, S22, S26 | `force_release_test`, `trace_check_test` |
| R15 | A continuous assign is evaluated at time zero and again when an RHS operand changes (operands only, not reads inside a called function). Port connections and gate-input expressions are implicit continuous assigns. | 10.3, 10.3.2, 4.9.1, 4.9.6, 23.3.3 | S1, S4, S8, S21 | `llvm_backend_test`, `function_test` |
| R16 | A delayed continuous assign or net delay is inertial: the update lands in the Active region at t+d and a newer change cancels a pending one. A zero delay (a `#0`, or a delay with an x or z bit) lands in the NBA region of the slot, as iverilog 13 does. | 10.3.3, 28.16; LRM_NOTES 9 | S21, S26 | `continuous_assign_delay_test`, `net_delay_test` |
| R17 | always_comb and always_latch run once at time zero after every initial and always has started. They are sensitive to their reads, including reads in called functions, minus their own writes. `@*` sees only function arguments and keeps read+written signals. A member read through a virtual-interface handle is in the sensitivity of `@*` and `always_comb` (handle included); a class property read through a handle is in that of `@*` (handle included) and adds nothing to `always_comb` (9.2.2.2.1). A method call of a class object adds only its argument expressions to `always_comb` (not the handle, not what the body reads); `@*` and `wait` read the handle too. A body that reads either through a handle waits in its own loop (`lower_inferred_loop`), since a static subscription cannot name the instance or object a handle names. | 9.2.2.2, 9.2.2.2.1, 9.2.2.2.2, 9.2.2.3, 9.4.2.2; LRM_NOTES 44, 57 | S1, S4, S5, S8, S10, S31 | `comb_fusion_test`, `function_test`, `llvm_backend_test`, `event_test`, `class_test`, `self_waits_test` |
| R18 | Every initial and always starts at time zero. An always's leading event control is a wait, not a run; an `always` with no event control loops; a leading control of an initial blocks. | 9.2.1, 9.2.2, 9.4 | S1, S4, S6 | `llvm_backend_test` |
| R19 | `-> e` wakes the processes waiting at that moment. `e.triggered` is true from the trigger to the end of the slot. | 15.5.1, 15.5.3 | S24, S27 | `event_test` |
| R20 | `->> e` triggers in the NBA region, `->> #d e` in the NBA region of the expiry slot. Several triggers fire in execution order. | 15.5.1, 4.6 b) | S13, S25 | `event_test`, `intra_assign_test` |
| R21 | Assigning an event merges the two objects. A control that lists two names of one object counts one occurrence. | 15.5.5, 15.5.5.1 | S24, S27 | `event_test`, `intra_assign_test` |
| R22 | `join` waits for every child and `join_any` for the first. `join_none` children start only when the parent blocks or ends. | 9.3.2 | S2, S15 | `fork_test` |
| R23 | `disable` and `kill` end an activity once, at the moment they run, and end the children forked inside the target. An ended activation is never resumed by the wake it was parked on, and an aborted waiter hands its wake to the next. | 9.6.1-9.6.3, 9.7; 15.3, 15.4 (queues) | S2, S15, S16 | `loop_test`, `process_test`, `sync_test` |
| R24 | After `$finish`, nothing more of the finishing thread runs, nor any process it woke. `final` blocks run. | 20.2, 9.2.3 | S11, S17 | `llvm_backend_test`, `class_test` |
| R25 | Program code and program continuous assigns run in Reactive. Clotho settles port copies before program code reads them. | 24.3.1, 24.3.2, 4.7; LRM_NOTES 50 | S3, S4, S14 | `program_test` |
| R26 | A pending deferred report, or unique/priority violation report, of a thread flushes when the thread starts an activation or resumes from an event control or wait (inside a task it called too); a deferred report also when its outermost scope is disabled (16.4.4), a violation report does not. A fork child is a thread of its own. `$monitor` prints when an argument other than a time function changes. | 12.4.2.1, 12.5.3.1, 16.4.2, 16.4.4, 21.2.2; LRM_NOTES 18, 22, 54 | S11, S12, S13, S29 | `severity_test`, `case_test`, `strobe_test` |

## Postmortem

Every event-scheduling fix in `git log --since=2026-06-01` on main (the first
commit is 2026-06-22), plus `main..nba-glitch` (B48-B50; reported in their commit
messages against base bbe3b9a1, main HEAD not probed [INFERENCE that they are still
open there]; iverilog 13 agrees for a scalar: `a <= 1; a <= 0;` from 0 gave one
posedge and one negedge) and `force-nba-commit` (merged, B47). `self-wake` and
`rank-order` add speedups (U1, U3), not fixes. Excluded: features, crashes and value
bugs outside scheduling, GC rooting of NBA records, performance changes, compile-time
verifier failures. Rows group the commits of one defect or series, ordered by earliest
commit, then unmerged, then open. "Why tests missed it" is inferred from the fix's
test and the suite of the time unless marked (msg).

| ID | Commit(s) | Rule | Speedup | Why tests missed it |
|---|---|---|---|---|
| B1 | 7a618080, 96cf3c9b | R18 | none | A comment claimed a guard that did not exist (msg). |
| B2 | 9dd0a794 | R15, R17 | S1, S4 | Every continuous consumer had a runtime-driven source; PreInit stores are silent. [INFERENCE] |
| B3 | 1e7d0605, 3116dff7 | R5 | S2, S4 | Needs duplicate entries to overflow the one-slot-per-process ring (msg). |
| B4 | de2141ad, 7c7ee3f1, cfbb24cf | R15, R17 | none | Inference tested on always_comb shapes only. [INFERENCE] |
| B5 | af33ff03 | R7 | S18, S20 | Edge tests used 0 and 1 only. [INFERENCE] |
| B6 | c9c95865 | R18 | S1 | No test of `initial @(e)`. [INFERENCE] |
| B7 | 806f0a89 | R6 | S18 | File-I/O tests printed their targets; none waited on one. [INFERENCE] |
| B8 | 3c8401ee | R6 | S19 | Gate outputs always had process waiters; no z-initialized wire tested. [INFERENCE] |
| B9 | 3577359f | R12 | S23 | No `<= #0` mixed with a plain NBA to one target. [INFERENCE] |
| B10 | 5348d700 | R14 | S21 | No read in the slot of the force. [INFERENCE] |
| B11 | ed1754b8 | R22 | S2 | Forks of three children worked; four overflowed a wait bucket (msg). |
| B12 | ecc424a0, 03bc7ae3, 0f955e53 | R6, R12 | S18, S22, S23 | A virtual-interface member was staged through one representative instance; classification and dispatch disagreed about one store (msg). |
| B13 | 10d59c93 | R23 | S2, S16 | The double resume read a freed frame, so it failed only when that word read zero (msg). |
| B14 | 345f36d6 | R23 | none | No test killed a queue head while one `put` served several waiters. [INFERENCE] |
| B15 | 86041952 | R6 | none | Caught by four existing tests before merge. |
| B16 | 9092f46a | R6, R10 | S18 | A container mutation is not a store; a lazily minted static-property signal gave an empty sensitivity list (msg). |
| B17 | 1c28b18b, 26cd52aa, f357fb2f, 11b7cf30, 2ce653c2 | R2 | S28 | Delays tested at small known values only. [INFERENCE] |
| B18 | a1246a91 | R4 | S13 | Needs a process ending in the step of its `$strobe`; crashed only when the freed frame was reused (msg). |
| B19 | 976a87a6 | R24 | S17 | `$finish` never combined with a virtual call. [INFERENCE] |
| B20 | 1f0c6086 | R2, R20 | S13, S25 | iverilog has no `->>`, so no oracle-derived test (msg). |
| B21 | 0231d347 | R20 | S25 | Waiter woke in Active and read before an NBA of the slot committed; no test compared the region (msg). |
| B22 | 45825ba6 | R12 | S23, S24 | Zero delays were literals, which take the plain path (msg). |
| B23 | 935bd9c6 | R11, R19 | S24, S27 | `<= @e` tested on signal edges only (msg). |
| B24 | 1eea5be9, 4401c371 | R17 | S4, S5, S8 | No always_comb sat above the initial it depends on (msg). The first fix split fused cones (fuse_bench 2.4 s to 4.6 s, msg). |
| B25 | 26a316b2, 6c2158b5 | R6 | S6, S10, S11 | Needs a cross-instance thunk group lowered after an earlier top's PreInit; single-top designs lowered PreInit last (msg). |
| B26 | 885653d5 | R14 | S21 | Force tests read after a delay. [INFERENCE] |
| B27 | 74d84909 | R23 | none | `disable` of a named fork was a silent no-op (msg). |
| B28 | bdbeb531 | R23 | S2, S15 | `disable` never combined with an inline fork child. [INFERENCE] |
| B29 | 1aacf148 | R23 | S2, S16 | Every exit skipping a block's end left the node linked (msg); none combined with a remote disable target. [INFERENCE] |
| B30 | ee320db0 | R21 | S24, S27 | iverilog implements neither merge form (msg). |
| B31 | 52088981, b6165666, e61257c2, 6c801471, ff44b777 | R23, R26 | none | Fail-open allowlists: no test per park form, recursion order or virtual override (msg). |
| B32 | aaf53cb4 | R23 | S2, S15 | Same gap as B28 for an inline task call (msg). |
| B33 | afa51ab6 | R7, R14 | S18, S21 | The resolver made two serviced stores per resolution (msg); no edge reader of a forced net. [INFERENCE] |
| B34 | fa800e77 | R24 | S17 | may-finish tested on acyclic call graphs. [INFERENCE] |
| B35 | 9d433608, fa883cd6, 7836427d | R14 | S21, S26 | Each writer path needed its own force gate (msg); no test forced a variable such a path drives. [INFERENCE] |
| B36 | 71ac25b7, e92ee320 | R14, R16 | S21, S26 | Force × net delay untested; iverilog has no net delay (msg). |
| B37 | 4e6f60ae | R24 | S11, S17 | Result depended on lowering order: `$finish` in a function lowered before any push to the ring (msg). |
| B38 | fa16b929 | R12 | S23 | A recorded gap; iverilog applies event-controlled updates in Active, so no oracle (msg). |
| B39 | 6b412f5c | R25 | S3, S4 | Program inputs never changed at time zero or in the slot of a design write. [INFERENCE] |
| B40 | 84d5b497 | R12 | S24 | iverilog differs, Verilator orders by source position (msg); no test released two updates of one signal around an unrelated write. [INFERENCE] |
| B41 | 472ddda0 | R12, R20 | S25 | iverilog has no `->>` (msg); none fired two in one slot. [INFERENCE] |
| B42 | dd0fd197 | R11, R12 | S24 | A record released by its own site's commit was never tried. [INFERENCE] |
| B43 | 99cd87ef, 04b85c0f | R5, R26 | S11 | The check compares only units a design instantiates twice; every `expect` test had one instance (`VERIFICATION.md`). |
| B44 | 679e3ce2 | R23 | S2, S16 | Needs a body never waited on an event, parked only on `#delay` (msg). |
| B45 | 6b6ec151 | R26 | none | No flush point after a mid-body event control or `wait`; no simulator implements deferred assertions (msg). |
| B46 | eb815175 | R26 | none | No `$time` argument and no change that renders alike. |
| B47 | 26fade75, b736565a | R14 | S22 | No test staged an NBA before a force, or released one before the NBA region. |
| B48 | 8a89563d (`nba-glitch`) | R8, R12 | S22 | iverilog also merges updates of some target shapes (msg); earlier tests checked final values. [INFERENCE] |
| B49 | b0b268aa (`nba-glitch`) | R8, R12 | S23, S24 | Plain and timed NBAs to one waited-on scalar never mixed with an observer. [INFERENCE] |
| B50 | c76469be (`nba-glitch`) | R9 | S21 | iverilog evaluates once per pass (msg), so no oracle for a select that changes and changes back. |
| B51 | 2bff14f1 | R5 | S1, S2 | The one test with a mid-body-parked always (`gc_test.cpp`) waits on its own sensitivity's signal and edge, which hides it. |
| B52 | (`comb-temps`) | R5, R8 | S8 | Comb fusion tests compared settled values; none counted the edges or events of a member's output while only a signal the member does not read changed, so a member that stores its output twice (`y = 0; if (c) y = 1;`) and ran for another member's trigger went unseen. |
| B53 | (`port-wake-bindings`) | R6 | S11, S33 | Both tests that pin it (`port_alias_test`, `xhier_test`) failed only in a shipped build. Under `CLOTHO_EXTRA_ASSERTS` the scheduler trace made stores service each bucket inline (`!trace_on()` in `service_wait_queue`, `service_wake_buckets`), so the suite, which CI ran only that way, never ran the bound-store code, and `verify_shared_code`, which compares the shared lowering with the instance's own, never saw it. The traced build now takes the bound path (`trace-bound-path`), and compares the shared store and notify helpers by their code (`CodeText`). |

- **B51** (decided against 9.4.2 as cited and iverilog 13; clause text not read):
  an `always @(posedge clk) begin @(posedge done); ... end` sat in `clk`'s static
  bucket (S1) and, parked at `@(posedge done)`, in `done`'s dynamic bucket, both
  entries naming one wake word. `lower_wait` arms the word to 0 for the dynamic
  entry, so a second `clk` posedge found it armed through the static entry and
  resumed the process at that wait; the entry left in `done`'s bucket then resumed
  the next activation at its loop top, rerunning the body from its first statement,
  or registered twice in a bucket sized for one ("simulation did not converge").
  `expect` was resumed at its park too; `wait fork`, `await` and the mailbox and
  semaphore queues re-test their condition after a wake, which is why they printed
  the right text. Fixed in 2bff14f1: a body with a park that arms the word
  (`TagInfo::arms_wake`) is not subscribed (S1).
- **B52** (decided against 4.3 and 9.4.2 as read in 1800-2023, and iverilog 13): a
  comb group runs every member per activation, which comb-fusion.md justified by
  equal inputs recomputing equal values. A member that stores a signal twice in one
  run (`y = 0; if (t & b) y = 1;`) changes it and changes it back, and each change is
  an event, so running it for a change of `a` that left `t` alone gave `@(posedge y)`
  and `@(negedge y)` an edge each (posedge counts 1, 2, 3 where iverilog and the LRM
  give 1, 1, 1). Fixed on `comb-temps`: such a member is gated and runs only when
  one of its own signals had an event (S8, comb-fusion.md "Gated members").
- Patterns: a wake bracket is emitted separately per write path (blocking store, block
  commit, record queues, intra commit, file I/O, container mutation, resolver, force), so
  bugs where one path lacked what another had (B7, B8, B12, B16, B33); one fact decided
  in two places (B12, B25, B37); two features at once, each tested alone (`disable` ×
  inline fork or task B28/B32, `$finish` × virtual call B19, force × net delay B36,
  virtual interface × twin instances B12); same-slot update order has no usable
  external oracle (B38, B40, B41, B48: iverilog applies event-controlled updates in
  Active, merges some, lacks `->>`; Verilator orders by source position), so expected
  values there come from the LRM.

## Rule × speedup cells

A cell lists every postmortem row having one of its rules and one of its speedups.
Rows involving no speedup: B1, B4, B14, B27, B31, B45, B46.

| Cell | Rules × speedups | Bugs | Gate | Tests on main |
|---|---|---|---|---|
| NBA creation order × staging paths and ready lists | R12 × S23, S24 | B9, B12, B22, B38, B40, B42, B49 | none | `intra_assign_test` |
| disable/kill × one-wake token, inline runs, claim gating | R23 × S2, S15, S16 | B13, B28, B29, B32, B44 | none | `loop_test`, `process_test`, `sync_test` |
| force × continuous processes, inertial commit, NBA commit | R14 × S21, S22, S26 | B10, B26, B33, B35, B36, B47 | none | `force_release_test`, `net_delay_test`, `trace_check_test` |
| `$finish` × cooperative finish | R24 × S11, S17 | B19, B34, B37 | none (S11: `dedup`) | `function_test`, `class_test`, `llvm_backend_test` |
| `->>` × pend chain and region elision | R20 × S13, S25 | B20, B21, B41 | none | `event_test`, `intra_assign_test` |
| per-update events × block commit, ready lists, event nets | R8, R9 × S21-S24 | B48, B49, B50 | none | none on main (`nba-glitch` only) |
| `always`/`initial` start × static subscription | R18 × S1, S4, S6 | B6 | S6: `thunk` | `llvm_backend_test` |
| time zero × seed, late start, comb fusion | R15, R17 × S1, S4, S5, S8 | B2, B24 | S8: `comb_fuse` | `llvm_backend_test`, `comb_fusion_test` |
| change wakes × store-site service and skipping | R6, R10 × S18, S19 | B7, B8, B12, B16 | none | `llvm_backend_test` |
| thunk and shared code × wakes and `expect` | R5, R6 × S6, S10, S11, S33 | B25, B43, B53 | `thunk`, `dedup`, `port_wake_needs` | `llvm_backend_test`, `sva_test`, `port_alias_test`, `xhier_test` |
| event control × static subscription and the token | R5 × S1, S2 | B3, B51 | none | `event_test` |
| timed records and event objects | R11, R21 × S24, S27 | B23, B30, B42 | none | `intra_assign_test`, `event_test` |
| edges × store service and z elision | R7 × S18, S20 | B5, B33 | S20: `z_elision` | `llvm_backend_test` |
| member runs no trigger asked for × comb fusion | R5, R8 × S8 | B52 | S8: `comb_fuse` | `comb_fusion_test` |
| program ring × seed order | R25 × S3, S4 | B39 | none | `program_test` |
| fork × ring and bucket sizing | R22 × S2 | B11 | none | `fork_test` |
| delay conversion and `#0` × wheel, Inactive region | R2 × S13, S28 | B17, B20 | none | `llvm_backend_test`, `event_test`, `gate_test` |
| Postponed pends × region elision | R4 × S13 | B18 | none | `strobe_test` |

Cells with no test:

- R8 × S22, R9 × S21: two NBAs to an observed scalar in one slot, and a select that
  changes and changes back (fixes and tests on `nba-glitch`).
- R6 × S19: waiter kinds (static, dynamic, vif, `<= @`, class-property notifier,
  event net) crossed with write paths (blocking, block commit, record queues, intra
  commit, file I/O, DPI output, `ref`, vif, force/release, resolver) [INFERENCE: no
  such matrix found in `tests/`].
- R1, R13, R20 × S13: the region-use predicates (`has_nba`, `design_uses_nb_events_`,
  `has_inactive`, the reactive set, `has_renba`), except through feature tests; no gate.
- R2 × S13: `#0` resuming in Inactive before NBA, all together: pinned only through
  `->> #0` and gate tests [INFERENCE].
- R17 × S5, S10: the late start of an always_comb group whose schedule group has rows
  from several instances [INFERENCE].
- R24 × S17: NBAs staged in the slot of a `$finish` stay uncommitted [INFERENCE: no test found].
- R23 × S1: closed (`p.kill()` of an always parked at its static leading control now
  polls after that park; `process_test.cpp`).
- R1 × S12: Observed reached again from the reactive set, for an assertion clocked by
  a program signal, is refused (`docs/TODO.md`).

## Not settled without the LRM

- The wording of every rule in the catalog.
- Region clause numbers in comments disagree: Observed is cited as 4.4.2.5
  (`emit_active_run` at the property-evaluation run, `Analyses.cpp`) and as 4.4.2.4
  (same function, at the report flush), while `event_test.cpp` and 1f0c6086 cite 4.4.2.4
  for NBA.
- Clause 15.5.3: cited for `triggered` (R19) and, by `nba-update-order.md` on
  `nba-glitch`, for re-evaluating an expression event on an operand change (R9).
- Whether 4.5 lets every NBA update of a pass run before any woken process (the
  per-update wakes on `nba-glitch` rest on that reading).
- When an expression event control is re-evaluated (9.4): at each operand update
  (`nba-glitch`) or when the waiter runs (iverilog).
- The cases LRM_NOTES 51 leaves undecided: a plain NBA between an arm and its
  occurrence, and updates released in the opposite order to their arms.
- Whether a `$finish` may leave NBAs staged in its slot uncommitted (20.2; S17).
- Whether running `join` children inline at the spawn is within 9.3.2
  (`lower_fork_inst` asserts it is).
- Two `always @*` blocks sharing a loop variable oscillate under per-store wakes and
  abort at the oscillation limit (3a58c8f7) where iverilog converges; whether the LRM
  requires convergence is not decided here.
