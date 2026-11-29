# `disable` statements (LRM 9.6.2 / 9.6.3, 16.4.4, 16.14.6.4)

Scope: `disable <block>;`, `disable <task>;` and `disable fork;`, plus the
deferred- and procedural-concurrent-assertion flush points they trigger.
Normative. `disable iff` (LRM 16.12.1) is an unrelated SVA production
(`src/Sva.cpp`) and out of scope. `disable fork`/`wait fork` live with the
`process` class (`docs/design/process-class.md`).

**Not yet** marks a decision the code does not follow today.

## Semantics (LRM 9.6.2, 9.6.3)

- Targets are static (a syntactic block or task, "static, syntactical
  information", 9.6.3) and end *all* processes executing it, forked by the
  caller or not. `disable fork` is the dynamic form (all descendants of the
  calling process).
- All activations end ("if a task is enabled more than once, disabling it
  disables all activations"); no live activation means no effect.
- A loop-body block behaves as `continue` (example 3), a block enclosing the
  loop as `break` (example 5): `disable` is the language's only multi-level
  structured exit.
- Functions cannot be disabled (slang enforces `InvalidDisableTarget`: only a
  `StatementBlockSymbol` or task `SubroutineSymbol`); a `disable` inside a
  function targeting a block/task calling it is undefined (not modelled).
- Unspecified on a disabled task (9.6.2), taken as free behaviour, not
  suppressed: output/inout results (copy-out is skipped), already-scheduled
  nonblocking assignments (`rt_intra_rec`/`nba_arr` records are runtime-owned
  and still commit), and procedural continuous assignments.
- **16.4.4 reading:** deferred reports are *cancelled/cleared*, so drop (stale)
  semantics, never eager execution. Disabling the *outermost* scope of a
  procedure flushes its whole deferred queue; disabling a task or non-outermost
  scope does not (the report still matures). 16.14.6.4 says the same for the
  pending procedural-concurrent queue, with matured attempts immune.

## Forms and mechanism

- **Lexical, single-activation** (`NamedBlock` + `Disable` tags): a structured
  exit to a label (not a region depth — `foreach` emits a loop per dimension and
  `wait` synthesizes one, so depth would count regions the frontend doesn't
  track). A bare branch with no runtime; a block no `disable` names is still
  flattened, so a design using only this form is byte-identical to one with
  none. Resolved in the backend against `block_targets_`; an unresolvable label
  is a `BackendError`, so the remote form must not rely on that search.
- **Remote** (`DisableRemote`, not a terminator): sibling block, block in
  another process / task / fork child, or a task. Every activation on the
  target's list is marked and force-woken once; each aborts at its own poll.
- **Lexical in a multi-activation body:** mark every activation on the list,
  then take the structured exit out of this one (labelled break inside a task).
- Neither tag is synthesizable (the legalizer's guard narrowing models only the
  two bare jumps, so claiming otherwise would under-guard stores after a
  `disable`); a holding process declines with `not synthesizable`.
- Targets get a dense id from the Module (multi-top designs give each top its
  own Lowerer, one Module). **slang gives every elaborated instance its own
  `StatementBlockSymbol`**, so `Symbol*` identity already selects an instance:
  `disable u1.blk` leaves `u2.blk` alone with a bare `uint32_t` label, no owner,
  no instance ordinal. Whether a block is a remote target is joined over its
  specialization (`join_disable_targets`) because instances share code and must
  share its shape. `scan_disable_targets` runs in `Pass::Collect`, so the whole
  target set is known before any code is emitted.
- Per-target **activation list** (`@clotho.disable.head[t]`; frame-resident
  node `{next, prev, handle, park_slot, sched_flag, i32 abort}`, linked on
  entry, unlinked on leaving): doubly linked for O(1) unlink, frame-resident so
  per-activation, published so the disabler needs no process table. The list
  (not a single occupant slot) is what LRM 9.6.2's "all activations" requires,
  and it also answers "is anything executing the target?". A thunk-elided group
  links nothing (it has no handle and cannot be inside the target while another
  process runs), but a group holding either half of the remote form is forced to
  a real coroutine by a payload-dependent test in `is_simple_always` (a
  `NamedBlock` with `remote != 0`, or any `DisableRemote`) — not by adding the
  tags to `blocks_thunk`, which would deoptimise every lexical user — because
  the disabler's baked id is per-instance and only thunk groups are shared
  across instances.
- A forked child links its node on each enclosing targeted block's list in its
  *ramp* (not when the body starts): a `join_none`/`join_any` sibling sits
  queued before it has run, and a `disable` landing then must still end it.
  Until the body starts, the node publishes a word held at 1 as its scheduled
  flag (marked, never pushed twice); the body gives up at once if marked. A
  `fork` directly in a task a `disable` names makes every child an activation of
  that task's target (`FnCtx::disable_target`, copied into nested children;
  `lower_disable` tests it, since `FnCtx::sym` is null in a child). A child's
  own `disable` of an enclosing block marks the others and ends itself
  (`DisableAbort`).
- **Abort is cooperative, never an unwind** (JIT'd frames carry no unwind data,
  and nothing destroys a frame from outside — `coro.destroy` on a queued handle
  is a use-after-free). The aborted activation takes the ordinary task
  epilogue with copy-out skipped (deinit walk, then join-count decrement or
  parent push, then final suspend — heap is released before the parent can
  resume; do not use `coro_cleanup_bb_`, which frees no frame-owned heap).
  The caller resumes after the task-enabling statement (9.6.2). A process-body
  block's frame is never freed: disabling `always begin : b ... end` resumes
  after the block, which re-arms the loop.
- **Force-wake exactly once** (`emit_node_force_wake`, shared with `process`
  `kill`): a force-wake does not cancel the park it interrupts (wheel timer,
  `#0` entry, bucket entry all survive and would resume the coroutine at an
  unrelated suspend point). The claim is on the park, not the process.
  - `#delay` park: the record carries a claim word and is a fresh heap
    allocation per arm (one reused per-frame record defeats every filter: the
    next arm overwrites the field the stale timer is about to read), only where
    `park_claim_wanted()` holds (remote `disable` or process control). The
    disabler claims it and pushes; the trampoline pushes only if the claim is
    clear, so the late timer frees the record and wakes nobody. `emit_delay_timer`
    also sets the scheduled flag as it arms, so "no record" always means
    "already queued" (otherwise a delay-only body got pushed twice).
  - Event park or already queued: the scheduled flag is the one-wake token.
    It cannot serve the `#delay` case — mid-body it is deliberately SET so the
    process's own sensitivity cannot re-wake it; clearing it at a `#delay` park
    let `always @(posedge clk) begin : b #100 ...; end` complete every 20
    ticks instead of never.
  - The self-disabling activation is running, not parked: the walk skips it and
    the frontend follows the mark with an explicit abort.
- The poll (`emit_disable_poll`, in `lower_region` after any instruction that
  can park, only while an enclosing block is remotely named) runs *after* the
  parking op's own resume bookkeeping (a `wait` must compact itself out of its
  buckets first; a single-signal `wait` is made to compact in a remote-`disable`
  design, since a force-wake neither fires nor clears its bucket) and branches to
  the block's end.
- **Not yet:** `hard_park` refusals — a target whose body parks where the abort
  cannot claim the park: a time-consuming task call (including one that forks),
  an `expect`, a target with forked children that park behind either, and a
  block or task whose body calls a subroutine that forks. `kill` already unwinds
  such parks through the per-thread activation stack, so these are liftable once
  that stack and the per-target activation node converge.
- **Not yet:** a `disable` inside a function, a task called from one, or an
  assertion action block (`ReactiveSafetyChecker`; action blocks are lowered as
  task bodies, and for a strong property again inside a `final` process, so
  neither copy has the block to leave) is refused. The scan does not follow calls,
  so lifting this also needs `scan_disable_targets` widened to subroutine bodies
  and a save/restore of `proc_root_block_` (currently assigned per procedure and
  never restored, so a lazily built subroutine reads the enclosing procedure's
  root). The backend backstop `reject_unsupported_reactive` has no `disable`
  arm, so it would silently accept once the frontend refusal is lifted.

## Assertion interaction

- **16.4.4, deferred reports:** a disable of the *outermost* scope bumps that
  group's `@clotho.defer.gen.<g>` (`DeferFlush`); granularity is already right
  because a process holding a deferred `Severity` fails `is_simple_always`,
  fusion admits only simple always, and body sharing is thunk-only — so such a
  group has exactly one member and is never shared. Do **not** call
  `rt_defer_flush_observed`/`_final`: `defer_mature` fires every same-mode
  report with a current generation, so it would emit other processes' reports
  early. Narrowing to "outermost" is at the use site
  (`outermost_named_block`, `disable_flushes_` over-approximates and is sound
  only while `disable` in subroutines stays refused); a nested-block `disable`
  never flushes (pinned in `tests/loop_test.cpp` both ways).
- **Not yet:** `disable <assertion label>` (16.4.4's first bullet) is refused
  by name: two deferred assertions in one process share one counter and
  `DeferReport` carries no statement identity; cancelling one needs a per-report
  tag (`SeverityInfo`, `rt_defer_report`, the unit remap of target ids).
- **16.14.6.4, procedural concurrent assertions:** not a queue and not reachable
  by the generation counter. A concurrent assertion is its own
  `Activation::Observed` monitor with in-flight attempts as hidden 2-state
  signals, so a flush would be "raise `MonitorControl::kill` on every monitor
  whose `AssertSite::owner` is the disabled procedure". Maturation immunity is
  free (a matured attempt is pended on the reactive ring, with no owner tag and
  no removal). **Not yet:** the premise is not modelled at all: outside `expect`,
  a procedural `assert property` free-runs like a module-item one
  (`bare_seed_gate` is only "`$assertoff` is not set"), so attempts do not start
  because the procedure executed the statement. That is a concurrent-assertion
  gap, not a `disable` gap.
- **16.4.2's other flush point** (resume from an event control or wait):
  `DeferFlush` is emitted after the resume, only in a procedure holding a
  deferred assertion. `wait (cond)` flushes only on the path that suspended
  (`if (cond) {} else { forever { @(reads); if (cond) break; } flush }`); an `iff`
  guard likewise. A delay and `##n` are not flush points. **Not yet:** `wait
  fork` and `wait_order` in a process holding a deferred assertion are refused
  (the clause does not say they are meant).
- A task does not hold its caller's counter, so the running thread's report
  generation is published through one global (`clotho.gen`), built only in a
  design with a unique/priority report or deferred assertion: a process stores
  its counter at activation and after each park; a task reads it in its ramp,
  keeps it in its frame, republishes after its own parks and bumps where an event
  control/`wait` resumes (`task_flushes_reports`); a function just reads it; a
  fork child publishes a runtime-pool cell (`rt_gen_cell_alloc`, released in its
  cleanup) when it can reach a report, else null; runtime-ramped bodies
  (`$strobe`, `$monitor`, action blocks) publish null. Which bodies take part is
  a closure over the call graph (`DesignFacts::fn_gen`), a virtual call counting
  as a call of every virtual method. Processes holding a counter do not fuse.

## Hazards (hard invariants)

- `ring_guard_wanted()` (`design_forks() || design_uses_disable_ ||
  design_uses_process_`) gates the ring-overflow check; the check costs ~40% of
  sim time on a wake-heavy design, so it is off otherwise. Sizing
  `bit_ceil(nproc + fork_ring_slots())` needs no Σ term for force-wake: an
  occupant is already counted and the scheduled flag admits one queue entry per
  process. One capacity serves four buffers (active ring, `#0` batch, reactive
  ring, re-inactive batch); any increase pays for all four.
- Abandoning an activation with its `@clotho.proc_sched` slot at 1 makes it
  permanently unwakeable (nothing bulk-resets it); a task's flag is a frame
  alloca the disabler cannot reach — only the activation clears it.
- Static wait buckets have no length and are never compacted (a padded slot is a
  null flag pointer); zeroing a handle without the flag pushes null onto the
  ring. `emit_dynamic_remove` matches the **region-tagged** handle
  (`parked_handle`); a bare-handle removal never matches.
- The fork record `{i32 count, ptr parent}` aliases the parent frame and is
  reused across fork sites, legal only because `join` serialises them; a child
  outliving its join breaks it four ways (site collision, use-after-free of
  parent frame, dangling `ArgDir::Ref` capture formals, double push). The
  fork-child epilogue order (deinit strictly before the join-count decrement) is
  load-bearing.
- Per-activation temp cells are safe (`make_temp_cell` frame Locals when
  `fn_ctx_ != nullptr`); the capture ABI is not (child formals point into the
  parent's frame).
- Force-wake adds activations per instant: bounded by targeted activations, worth
  an oscillation-limit test.
- `emit_suspend` already throws for a suspension inside a task called from a
  `program` block; do not widen that silently.
- Zero cost when unused: `DesignUses::disable` is set only by `DisableRemote`
  (lexical stays free, verified `--emit llvm` byte-identical on picorv32,
  `examples/` and the self-contained `tests/perf` cases); every V2 site (tables,
  force-wake, poll, per-arm record, single-signal wait removal, guard gate) sits
  behind it.
- `OpenBlock` is shared with `%m` (`hier_name()` iterates the stack outermost
  first); keep both name and order. `named_blocks_` is `Symbol*`-keyed and
  cleared in `recover()` as well as swapped per unit, or a throw leaves a stale
  entry that mis-classifies a later `disable` as lexical.
- `tests/sva_test.cpp`'s `monitor_shape` hashes tag **names**, not ordinals, so
  inserting a tag mid-enum no longer breaks it.

## Verification

- iverilog supports `disable`, so all seven 9.6.2 examples are oracle-checkable
  (`tests/loop_test.cpp`, `task_test.cpp`, `fork_test.cpp`); the 16.4.4 case has
  no local oracle (iverilog lacks deferred assertions).
- Owed: example 6 (`@reset disable event_expr` inside a `fork`; needs
  `join_any`/`join_none`); a fork-free design under a shrunk ring cap (no cap knob
  in `SimulationConfig`).
- Gate at every step: full suite green and `--emit llvm` byte-identical to the
  pre-change binary on picorv32, `examples/`, `tests/perf`, and a lexical-`disable`
  design.
