# Fork/join (concurrent process spawning, LRM 9.3.2)

The maintainer's decisions for `fork … join` / `join_any` / `join_none`, plus
`disable fork` / `wait fork`, as concurrent sub-processes spawned inside an
`initial`/`always` block, a task, or (for `join_none` only) a function. They
are normative. Code that disagrees is a bug unless the decision here is
changed first. Landed in full (V1-V5, V4b, V4c); `disable fork` / `wait fork`
ship as part of the `process` control-block tree in
`docs/design/process-class.md`, not here.

**Not yet** marks a decision the code does not follow today; delete the
marker when it does.

## Semantics (LRM 9.3.2)

- `join` blocks the parent until all children complete; `join_any` until the
  first; `join_none` does not block (children run when the parent next blocks
  or ends its region) — Table 9-1.
- A forked child is a task whose continuation is a join barrier instead of
  the direct caller: "create" and "wake" a process are the same op
  (`coro.resume`), so a child is ramped and either resumed or pushed exactly
  as the startup seed loop does for a static process.
- `disable fork` terminates all active descendants of the current process
  (including descendants of children that already finished); `wait fork`
  blocks until none remain.

## Ring and buffer bounds

- The active ring is a fixed-size FIFO; fork breaks the old one-ready-slot-
  per-process invariant, so its capacity is `bit_ceil(nproc + Σ mult(c))` over
  every fork-child body `c`, where `mult` is a fixpoint over spawn/call edges
  (a shared task body lowered once can have multiple live activations, so the
  sum runs over edges, not bodies).
- `join` is statically boundable (a blocked parent holds zero ring slots);
  `join_any`/`join_none` are not. Recursion into a forking task, a virtual
  task call, and any `join_any`/`join_none` spawn edge saturate the bound to
  a ceiling (`kMaxForkRingSlots = 1024`) instead of growing it: a growable
  ring would cost every `fork … join` design (base pointer + mask become
  loads) to buy a case only the detaching kinds reach. 1024 concurrent
  detached children are supported; the 1025th is a located FATAL, not
  corruption.
- The same activation-bound fixpoint (`body_activations`) sizes the dynamic
  wait bucket and the `#0`/reactive-`#0` batches, additively on top of their
  old process-count sizing, so a design without fork keeps its prior
  capacity exactly.
- Every statically-sized scheduler buffer a fork child can reach is guarded
  (`tail − head >= cap` → `rt_ring_overflow`, a located FATAL naming the
  buffer) behind `ring_guard_wanted()` (`design_forks() || design_uses_disable_
  || design_uses_process_`) — a design that never forks, never uses remote
  `disable` and never uses process control emits none of it (verified
  byte-identical LLVM IR). Unconditional guards were measured at up to +42%
  sim / +29% codegen; that is why the gate exists.
- A genuinely unbounded ring (spill to a runtime-owned growable buffer at the
  drain's empty edge, mirroring `$strobe`'s Postponed queue) is undesigned
  but kept open if a real design hits the 1024 ceiling; the push fast path
  would not change.

## Join-record ownership and kill

- `join`'s record is a reused frame alloca (`{i32 count, ptr parent}`);
  `join_any`/`join_none` use a per-fork-site, refcounted heap record
  (`{count, parent, wake_at, refs}`), because a detached parent can return or
  be killed while children are live. `wake_at` is the `count` value that
  wakes the parent (0 for `join`, `W-1` for `join_any`, unreachable for
  `join_none`); since `count` only decreases, it is true at most once, so no
  claim flag is needed.
- Children differ in when they start: `join` ramps and `coro.resume`s each
  child inline (legal — the parent is about to block on all of them, and it
  keeps `join` children off the rings); `join_none` ramps and pushes each
  child onto its own region's ring without resuming (running one inline
  would reverse observable order — LRM 9.3.2, confirmed against iverilog);
  `join_any` runs children until one completes, then queues the rest (`fork
  n=n+1; n=n+1; join_any` must leave `n` at 1, never 2).
- In a design with process control (`docs/design/process-class.md`), every
  fork — `join` included — takes the heap refcounted record: `kill` can take
  a parent out from under live children, which a frame-resident record does
  not survive. An aborting parent nulls the record's `parent` and releases
  its reference so a surviving child wakes nobody. Emitted IR for `fork …
  join` is therefore byte-identical to pre-process-control only while
  process control is unused — the gate is verified, not merely claimed.
- Random stability (LRM 18.14.1): a fork child owns its own xoshiro256++
  state, seeded in its ramp from one draw of the parent's stream, because the
  parent's state is a frame alloca a detached child can outlive.

## Captures

- A fork capture is a GC box handle for every join kind, never a live
  pointer into the parent's frame: the old `ArgDir::Ref` ABI could carry only
  a packed integral or dynamic array and was unsound under `kill` even for
  `join` (`process-class.md`, hazard 3), so storage is one rule regardless
  of join kind. A process-body fork has no captures at all — process-scope
  locals are module signals (`declare_local`) — which is why this costs
  nothing for the common testbench idiom.
  - One box per captured variable (not one per activation): keeps the trace
    precise and avoids holding an unrelated local alive for the life of a
    `join_none` loop's captures.
  - An automatic a fork child references is boxed **each time its
    declaration executes**, in the declaring body — a `for` loop variable
    boxes once per loop execution, a `foreach` once per execution across all
    dimensions, a pattern variable at its binding. A formal and `this` box at
    body entry (one instance per activation); a static variable is never
    boxed. This is LRM 6.21's "initialized on each entry to scope" read
    together with 9.3.2.
  - `this` inside a captured method is an ordinary capture (re-rooted to the
    method's own `thisVar` automatic), not a special case.
- A fork's own `block_item_declaration`s (LRM 9.3.2's `automatic int k = j;`
  idiom) are initialized in the **parent**, once per execution of the fork
  statement, before any child spawns — a different position from a
  child-body-local declaration (`begin automatic int m = j; … end`), which
  initializes late, per the clause's own worked example (`k`: `1 2 3`; `m`:
  shared final value `4`). The fork's own declarations live in a home
  allocated once at lower time (a frame Local in a subroutine, a design-state
  signal `proc_fork_boxes_` in a process body) and get a fresh box per entry.
- A by-reference (`ref`/`const ref`) formal may be read only in the
  initializer of a fork's own declaration, never in a child body (LRM
  9.3.2's explicit carve-out) — legal because the initializer runs in the
  parent at the fork, so there is no child-side access to unwind. `ref
  static` is still refused: it needs a by-reference capture ABI the box
  model does not provide.
- A static-lifetime declaration in a fork's scope is ordinary static storage,
  never boxed or refused (6.21's `static` keyword is precisely what opts out
  of 9.3.2's per-entry initialization — the two clauses never conflicted).

## `fork … join_none` inside a function (LRM 13.4.4)

- Only `join_none` is legal in a function (slang rejects `join`/`join_any`
  there, `diag::TimingInFuncNotAllowed`). The spawn path needs almost nothing
  a function lacks — state/rng/wheel/proc are all already in its ABI — so
  this cost one `!none` gate removed from the `fork_live_slot` publish
  (dead weight on a path with no park to abandon) plus the caller-legality
  check below.
- **Caller legality is checked, not assumed**: a spawn is legal only from a
  thread created by an `initial`, `always`, a `program` block's `initial`, a
  concurrent assertion's action block, or a fork/task reached from one of
  those (LRM 13.4.4's "a thread created by an initial procedure, an always
  procedure, or a fork of one"). Static-variable initializers, continuous
  assignments/gates/port copies, compiler-synthesized sampling/property/
  clocking bodies, `final` blocks, `$strobe`/`$monitor` deferred bodies (their
  arguments evaluate in Postponed, where LRM 4.4.2.9 forbids a value change)
  and DPI exports (no calling thread at all) are all refused by name with a location
  (`check_spawn_roots`/`Process::spawn_root`, run once per design after
  lowering) — **all of those were silently accepted (and corrupted memory or
  leaked) before this check landed.**
- A child spawned inside a function is a descendant of the **calling
  thread**, not of the function activation (the child's PCB parent is the
  caller's), so `wait fork`/`disable fork`/`process::self()` in the caller
  reach it with no extra plumbing — LRM 9.6.3's descendant relation and 13.4
  as required.
- Region (Active vs Reactive) is a property of the calling thread (LRM
  24.3.1), carried through the existing `home` ramp parameter every signature
  has (`docs/design/program-blocks.md`); a shared function body folds
  to whichever region its caller supplies.
- Thunk elision needs no change: `Fork` is `blocks_thunk` but `Call` is not,
  so `always_comb y = bump(a);` where `bump` forks is thunk-lowered and still
  correct — a thunk-lowered process ending IS "parent thread terminates".
  Per-process RNG state already follows `Call` and `Fork` edges, so a thunked
  process whose callee can draw is already off the thunk path.
- `$time`/`$stime`/`$realtime` work inside a function. LRM 20.3.1 scales them
  to "the time unit of the module that invoked it", read as the scope whose
  code *contains* the call, which for a subroutine is its declaring scope
  (3.14.2.3 fixes each module/program/package/interface's unit), matching
  `function_id`'s treatment of subroutine delays and iverilog. `$strobe`/
  `$monitor` in a function ramp the pended body with the shared null record.
  A spawning function called from `always_comb` (legal per 13.4.4) spawns per
  evaluation and stays thunked.

## Call-graph closures this exposed

- Several whole-design analyses (`body_activations`, `wait_counts`,
  `nba_classify`, `design_forks`, `build_rng_fns`, `collect_callees`,
  `reject_resume_once`) key on `is_fork_child`/walk the whole function table
  rather than on where a `Fork` instruction textually sits, so a fork inside
  a function needed no change to most of them. The one real hole was
  `reject_resume_once`, which scanned only a process's own IR and would have
  silently truncated an Observed/Re-NBA process reaching a fork through a
  call; closed by a memoized `reaches_fork` walk over `collect_callees`.
- `BodyFacts::calls` used to come from ad hoc per-consumer call-edge
  discovery that missed `Fork` entirely (so a `$finish` or a signal write
  inside a fork child was invisible to `compute_subscription_order`,
  `compute_fusion_groups` and `scan_finish`). All call-edge discovery now
  routes through one shared `ir::collect_callees`/`ir::inst_callees`. This
  was a latent-correctness fix, not a reproducible wrong-value bug: the
  interior-candidate guard on comb fusion independently forces any in-group
  cycle to be fully visible, so the missing edge could only ever affect a
  cycle already handled by ordinary re-wake-on-change. Do not relax that
  fusion guard without re-examining this.

## Cost

- A design that never forks pays nothing: the ring/bucket overflow guards,
  the heap join record, and the box machinery are all gated on
  `design_forks()`/an empty capture set, verified by byte-identical emitted
  LLVM IR (picorv32, 52133 lines).
- A design that forks only inside a process body (the common testbench
  idiom) has no captures to box at all.

## Verification

- iverilog 13 is the primary oracle for value/ordering semantics but has
  known gaps used nowhere else in the tree: it cannot compile `automatic`
  declarations inside a fork at all, its `vvp` asserts on a detaching fork
  inside an automatic task, and its function-body fork path disagrees with
  its own process-body path (runs children before the statement after the
  fork, contradicting Table 9-1). Verilator 5.050/5.052 `--timing` is used
  as corroboration, and is itself a deviation on one shape: it copies a bare
  captured loop variable at the fork (`1 2 3`) where the LRM's strict shared-
  variable reading gives `4 4 4`, which clotho follows.
- `tests/fork_test.cpp` covers the ring/bucket bounds (widths 1-64, loop
  reuse, recursion), both join-kind orderings, all per-entry/per-activation
  capture lifetime positions, the function-spawn legality matrix, and runs
  clean under ASan+UBSan+LeakSanitizer (the check that actually covers the
  refcounted heap record's ownership — a value check does not).
- Not covered: the ring overflow FATAL itself has no automated test (needs a
  3000-wide `#0` fork, ~11s compile time, too slow for the suite and would
  need `tests/Subprocess.h` rather than in-process capture).
