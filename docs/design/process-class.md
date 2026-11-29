# `process` class and process reflection (LRM 9.7)

Decisions for the built-in `process` class (`self`, `status`, `kill`, `await`,
`suspend`, `resume`, `srandom`, `get_randstate`, `set_randstate`) and for the
statements needing the same runtime structure, `disable fork` and `wait fork`
(LRM 9.6.1/9.6.3). Normative: code that disagrees is a bug unless the decision
here is changed first. All nine methods and both fork statements are landed.

**Not yet** marks a decision the code does not follow today; delete the marker
when it does.

## Semantics

- slang synthesizes the class into the `std` package (abstract, final, `int`-based
  `state` enum `FINISHED, RUNNING, WAITING, SUSPENDED, KILLED` injected into the
  class). The `std`-package refusal is keyed by class name, so `semaphore`,
  `mailbox` and `weak_reference` keep theirs (`lower_class_type`).
- A process object is not user-constructible; it exists because a thread exists.
- Identity is per process: `self()` twice in one thread compares equal. Class-handle
  `==` is a bare `icmp`, so the same object is returned (memoized); Verilator's
  fresh-object-plus-overloaded-`==` is not an option.
- `kill()` ends the process and all descendants, including those of children that
  already terminated (9.6.3), so the descendant relation survives an intermediate
  thread's completion.
- `await()` on the current process is a located fatal.
- `resume()` of a process suspended while blocked re-sensitizes it; if the condition
  now holds or the delay has transpired it is scheduled in the current time step
  (9.7). That sentence forces the pending-wake bit.
- The RNG is per process (18.14); the state string format is implementation-defined.

## Control block and object

- **The control block (PCB) is split from the object.** The PCB (status word,
  activation stack, await waiters, RNG pointer, tree links) is native, untraced
  storage, so the collector never sees the tree, park state or memo. The `process`
  object is a GC class object with one `chandle pcb` property (a special case in
  `lower_class_type`, zero trace offsets), created lazily at the first `self()`.
- Two PCB tiers: `@clotho.proc_pcb : [nproc x %clotho.pcb]` in module state for static
  processes (no allocation, constant address; `self()` in a process body folds to a
  GEP), and a chunked runtime pool with a freelist (`rt_proc_alloc`/`rt_proc_release`)
  for fork children, the only unbounded tier. Chunks never move, so a block address
  survives growth while a thread is parked on it. `rt_run_init` re-registers both at
  run start.
- `%clotho.pcb` mirrors `rt_proc` (`Runtime.h`) field for field: `ctl` (state in bits
  0-2, flags STATIC, ABORT, WAKE_PENDING, SELF_PARKED, WAIT_FORK, SEEN_WAIT,
  DISABLED_TASK above), `refs`, `acts`, `waiters`, `rng`, `join_rec`, `obj`, `parent`,
  `first_child`, `next_sib`, `prev_sib`, `next_marked`. State and flags share one word,
  so a poll is one load and one masked compare.
- `refs` is held by the live thread and by the object; at 0 a pooled block returns to
  the freelist, a static block never does. A block outlives its thread exactly as long
  as an object names it (a retained handle may read FINISHED/KILLED). No generation
  counter: a named block cannot be recycled.
- `pcb->obj` is weak (not a root): a dropped handle is collected, its finalizer
  (`clotho.classfini.<Ref>`) calls `rt_proc_obj_release`, and a later `self()` makes a
  fresh object. Object → block strong, block → object weak keeps the pair acyclic. A
  body calling `self()` registers its coroutine frame so the object is traced from a
  frame word. The pool's high-water mark follows threads whose object is unreclaimed,
  not threads spawned (`tests/gc_test.cpp`, 12000 children).
- Never cache a pool PCB pointer across a suspend: a released and re-taken block is a
  different thread. Reach it from the ABI argument or the object at each use.
- **Identity travels the call ABI** as a `ptr proc` argument beside `rng` (arg 2 of a
  function, arg 3 of a task), present only when `DesignUses::process` is set. A global
  "current process" would need a store at every resume site, and a missed site is a
  silent wrong identity.
- A PCB is per thread (process body or fork child), not per task activation: a task
  runs in its caller's thread and `self()` inside it names the caller. Non-Active
  processes get PCBs too. **Not yet:** narrowing the set by a reachability closure from
  `self()` sites; every body in a gated design gets one (`kill` is transitive, so the
  closure would be most of a UVM design anyway).
- Bodies with no calling thread (DPI export thunks, the `$monitor` ramp, VCD callbacks)
  pass null; `self()` with a null PCB is a located fatal. A pended assertion action
  block inherits the monitor process's PCB.
- A thunk-elided process has no frame, so a group whose body can reach a process op is
  forced to a real coroutine (`is_simple_always` payload test). A body naming a PCB slot
  is lowered per instance (`proc_pcb_slot` taints the group).
- Each parking activation links a frame-resident `disable_node_ty` node onto its
  thread's `acts` stack, innermost first (task frames after copy-in; a fork child onto
  its own PCB's stack; functions never park). `acts` head is the frame actually parked,
  so `kill` can claim a thread parked behind a task call or fork, the case remote
  `disable` refuses (`hard_park`).
- **Tree:** a fork child's ramp links into its parent's child list. On completion, in
  order: state := KILLED if ABORT was set else FINISHED; splice every live child into
  the parent's list; unlink self; wake `waiters`; null `acts`. So **a thread has no live
  descendants iff `first_child == null`**: `wait fork` is a one-word test, and
  `kill`/`disable fork` reach a grandchild whose parent already finished (9.6.3;
  Verilator detaches and misses it). An `always` never completes.
- One `DesignUses::process` gate: when clear, no PCB machinery is emitted (the ABI
  argument stays, passed null) and `--emit llvm` is byte-identical. Set by any
  `ProcCtl`/`ProcWait` op, by `$exit` (24.7: it marks the static `initial` threads), and
  in `Backend::run` by `has_program_initial() && design_forks()` (24.3's implicit
  descendant termination; narrowed so a program-only design pays nothing).
- With the gate set the design pays: PCB init and tree link per spawn; node link/unlink
  per parking activation; two conditional `ctl` stores and a load + masked branch per
  park (shared with the `disable` polls); an extra pointer argument per call; the heap
  refcounted fork record for all three join kinds; the per-arm heap `#delay` park record
  and single-signal `wait` self-compaction (both paid already under `disable`);
  `ring_guard_wanted()`; per-thread RNG in `randstate` designs. No ring, wheel or bucket
  sizing change: a force-wake admits at most one entry per thread, deduped by the flag.

## Status word and poll

- Transitions: RUNNING at creation; RUNNING ↔ WAITING at `emit_suspend`, as one
  conditional (`emit_proc_state(from, to)`) so a park never erases a SUSPENDED or
  KILLED another thread just set; FINISHED/KILLED at completion; SUSPENDED by
  `suspend()`; `resume()` gives WAITING if still blocked on its source, RUNNING if its
  wake arrived while suspended or it suspended itself.
- A thread queued on a ring but not yet resumed reads RUNNING (the LRM has no READY
  state; unobservable before its first run). A thread resumed while still blocked reads
  WAITING (9.7: "waiting in a blocking statement").
- `status()` is `ctl` masked to three bits; `.name()` uses `lower_enum_method`.
- Waiting on a status (`wait (p.status() == ...)`, `@(p.status())`, or through a method
  reading it) uses the design-wide notifier of `classes.md` ("Waiting through a
  method"), hung on the PCB field of the process class (`lower_process_class`) and fired
  by `emit_proc_status_notify` at completion, in `suspend()`/`resume()` and at a park;
  waiters re-evaluate their own expression. A design with no such wait emits none of it.
- Only the first park after creation and the first after a `resume()` that scheduled the
  thread announce: nothing else runs between two parks, and announcing every park would
  let two threads waiting on each other's status wake each other forever.
  `RT_PROC_SEEN_WAIT` records it (set by the announcing park and by a `resume()` that
  leaves the thread blocked, cleared by a `resume()` that schedules it).
- The poll runs after any op that can park (`lower_region`, gated
  `design_uses_disable_ || design_uses_process_` and `tag_suspends`), after the parking
  op's own resume bookkeeping. `emit_proc_abort_poll` is a load of `ctl`, a masked test
  and cold arms: ABORT leaves through the thread's ordinary abort exit
  (`coro_final_bb_` for a process body, deinit walk then final suspend;
  `task_epilogue_bb_` for task and fork-child frames, skipping copy-out), each frame in
  the chain aborting in turn; SUSPENDED sets WAKE_PENDING and re-parks with no
  registration. `ProcWait` joins `tag_suspends` and `blocks_thunk`.
- Nothing is destroyed from outside: `coro.destroy` on a queued handle is a
  use-after-free, no ring supports removal, and `coro_cleanup_bb_` skips the deinit
  walk (leaks frame-owned heap).

## Methods

- **`kill`** (no-op on FINISHED/KILLED): walk the subtree (explicit DFS via
  `first_child`/`next_sib`, backtracking by `parent`; marking never unlinks, so O(1)
  space); for each live thread set ABORT and force-wake it unless it is the running
  thread, which branches to its own abort exit (`lower_proc_kill`, `branch_on_self`
  default true). The walk is runtime code (`next_marked` chain); the force-wake is
  generated (it touches the rings), shared with `disable` as `emit_node_force_wake`: claim
  the live heap park record, else push iff the scheduled flag is clear, on the stored
  region-tagged handle (a program-block thread returns to the Reactive ring).
- `kill` invariants:
  - The join count is released at the abort epilogue (the path abort already takes;
    keeps a child's heap dying before its parent resumes), not eagerly.
  - **In a process-control design every fork uses the heap refcounted record**; the
    aborting parent nulls `record->parent` and releases its reference (a reused
    frame-resident record is a use-after-free for surviving children).
  - A killed thread is never woken again: its static wait-bucket entries are never
    compacted, so the abort exit leaves the scheduled flag **set permanently** (what
    makes destroying the frame safe); dynamic entries are compacted out by the woken
    activation, so single-signal `wait` compaction is gated on `design_uses_process_`.
  - A thread marked before it first ran must not run its head segment: `acts` is linked
    at first resume and no abort poll precedes a park. The mark is tested once on body
    entry in the only two exposed kinds, a fork child (`lower_task`: `disable fork`/`kill`
    on a just-spawned `join_none` child) and a program `initial` (`lower_group`: `$exit`,
    which names initials by static slot). A `process` handle cannot name an unstarted
    thread (only `self()` yields one). Any new way to name a thread before its first
    resume, notably by static slot, reopens this. A program `initial` caught this way
    leaves through `program.end`, which counts it down.
  - A force-wake must not push a RUNNING thread: the walk skips only the caller, so the
    flag must read "set while running, clear while parked" for every body kind, including
    a Reactive program `initial` in its first activation (the seed loop marks it
    scheduled as it enqueues it).
- `rt_proc_adopt(to, from)` moves `from`'s live children under `to`. A program instance
  owns a static block that is a tree node and never a thread (`clotho.program_root`);
  every program body hands its children to it on exit, since `rt_proc_complete`
  re-parents onto a parent that is null for a static process. `$exit` marks every root
  first (`branch_on_self` false) and then ends the calling thread with one branch.
- **`await`:** an intrusive waiter list on the PCB, nodes frame-resident in the awaiting
  thread (the event object's node type), looping on "state not FINISHED/KILLED" so a
  spurious wake is harmless. KILLED counts as completion (9.7). **Not yet:** the wake-list
  walk is not factored out of events; `await`, `wait fork` and events keep separate walks.
- **`suspend`/`resume`:** a status word plus the WAKE_PENDING bit, checked at the poll;
  nothing is desensitised and no queue touched (the wheel cannot cancel and a static
  bucket cannot be compacted). `suspend()` of self sets SELF_PARKED and parks with no
  registration; `resume()` on a non-SUSPENDED process is a no-op (9.7). A suspended
  target parked on a source stays registered: when it fires the poll sees SUSPENDED,
  sets WAKE_PENDING and re-parks, and `resume()` pushes it in the current time step; a
  target queued at `suspend()` lands at its resume block, whose first instructions are
  the poll, so no user statement runs. KILLED wins over SUSPENDED (ABORT tested first).
- **Randstate:** `pcb->rng` is the thread's xoshiro256++ state; `srandom` is
  `rt_urandom_seed`. `get_randstate` is 64 lowercase hex digits; `set_randstate` is a
  located fatal on a malformed string or the all-zero state (xoshiro's fixed point,
  which `get_randstate` cannot produce; the LRM makes foreign strings undefined, 18.14.4).
  `srandom` can target another thread, so a design using any of the three
  (`DesignUses::process_randstate`) makes every PCB-bearing body own its RNG
  (`build_rng_fns`).
- **`disable fork`** = `kill` over the current thread's descendants, self excluded,
  from `pcb->first_child`. **`wait fork`** = set WAIT_FORK, link a node on the thread's
  own `waiters`, park; a completing thread wakes its parent when the parent's
  `first_child` goes null. Both stay refused inside an assertion action block (it runs
  on the monitor's PCB, so the descendants are the monitor's). **Not yet verified:**
  only `wait fork` with a deferred assertion was found refused by grep
  (`src/lower/Statements.cpp`); the `disable fork` refusal was not.

## Suspension, kill and disable (LRM 9.6.2, 9.7)

- A design calling `suspend()` (`DesignUses::process_suspend`) polls after every park in
  `emit_polls_with_suspend`'s order: `kill` mark, suspension loop (every wake out of it
  restarts the sequence), then the `disable` polls. A suspended thread runs nothing
  until resumed or killed, and a `disable` mark is taken when it resumes. Designs
  without `suspend()` are unchanged.
- The suspension loop holds the scheduled flag set (ORed, since a static `always` carries
  its trigger colour in the same word), so no force-wake pushes it; only `resume` and
  `kill`/`disable fork` push a thread showing WAKE_PENDING or SELF_PARKED. A `disable`
  of an inner block holding a suspended thread is taken at the `resume`.
- A thread ended by a `disable` reads KILLED (9.6.3; 9.7: KILLED is "via kill() or
  disable"): a fork child a `disable` marked (its own block, or a block or task it was
  forked in) and an `initial` or fork child whose whole body is the disabled block. A
  block inside a thread, an `always` and a task activation are left and the thread goes
  on. A thread disabling its own outermost block reads KILLED too. Only designs that
  read `status()` emit this (`DesignUses::process_status`).
- A fork branch that is directly one task enable (`fork t(); join_none`) ends KILLED when
  `disable t` ends that activation: the task epilogue records it in the thread's block
  (`RT_PROC_DISABLED_TASK`) and the branch reads it at completion; not linked at spawn
  (a branch that hasn't reached `t` isn't executing it).
- A `disable` that ends a suspended thread terminates it at once, as `kill` does (the
  disable node carries the thread's block in designs with `suspend()` and `status()`).
- KILLED is published where `kill` runs (the state reads KILLED when `kill()` returns; 9.7
  "forcibly killed"); status waiters are notified at completion, not at the mark, as every
  killed thread completes in the same time step. A thread waiting on its own status is not
  woken by its own first park.
- `KILLED` is shared by `kill` and `disable`; a killed thread's already-armed NBAs and
  intra-assignment records still commit (the LRM leaves the `disable` analogue
  unspecified); copy-out of an aborted task activation is skipped (9.6.2).

## IR and frontend

- Two tags appended at the end of the opcode enum (mid-enum insertion renumbers later
  tags and breaks `tests/sva_test.cpp` digests): `ProcCtl` (payload `Self, Status, Kill,
  Suspend, Resume, Srandom, RandstateGet, RandstateSet, DisableFork`; some produce a
  value) and `ProcWait` (`await`, `wait fork`: suspends, blocks the thunk path, joins
  `tag_suspends`). Both are not synthesizable and need `Printer` and `Analysis` arms
  (`process-legalization.md` models only the two bare jumps).
- A `CallExpression` on a `MethodFlags::BuiltIn` subroutine of `std::process` routes to
  `lower_process_method` before the user-call path; `is_user_virtual` already excludes
  built-ins, so no vtable slot is minted.

## Hazards

- A killed process whose frame is destroyed while a static bucket entry still names it
  resumes freed memory: the permanently-set flag is the mitigation. Every wake goes
  through the claim/flag protocol, since a force-wake doesn't cancel the park it
  interrupts (`disable.md`).
- A task's scheduled flag is a frame alloca, unreachable from the killer once the frame
  dies: only the activation itself may clear it, hence the abort is self-driven.
- The collector must not see `acts`/`rng`/`join_rec` as object references; the `chandle`
  typing guarantees it. Each kill adds up to one activation per marked descendant in the
  same instant, counted by the oscillation limit.
- A fork capture is a GC box handle for every join kind (`fork-join.md`), so a killed
  parent leaves no dangling formals in children.
- `Structural::walk` has no `Fork` case and `scan_finish` omits `Fork`; check before
  relying on `BodyFacts::calls` for a PCB-reachability closure.
- **Not yet verified:** this design named `process q[$]` as blocked by the `--gc`
  class-handle-in-container refusal; `GcEmit.cpp` and `Analyses.cpp` comments now say
  class handles are traceable container elements, so the refusal appears lifted.

## Rejected alternatives

- A `{slot, gen}` handle into a runtime PCB table, or refcounted PCBs: a second lifetime
  discipline for an object the collector already manages (`garbage-collection.md`).
- Lazy reap (mark KILLED, never resume; Verilator): a thread is a chain of frames, so
  destroying the innermost leaks every outer frame and skips the deinit walk.
- `coro.destroy` from the killer, a global current-process pointer, a per-target epoch
  counter for kill: see the hazards above and the ABI argument.

## Open work

- **Not yet:** lift `disable`'s `hard_park` refusals through the activation stack and
  converge `disable`'s per-target node with it (one mechanism for "find this thread's
  park"); factor the waiter-list walks; narrow the PCB set by reachability.
- **Not yet:** a UVM-shaped integration case with `process` in a container.

## Verification

- No complete oracle: iverilog 13 cannot parse `process`; Verilator 5.050 covers `self`,
  `status`, `await`, `kill` and identity, but `suspend()` is a `$error`, `resume()` merely
  sets RUNNING, and `kill()` skips descendants of an already-finished child. Decision:
  score the Verilator-supported subset against Verilator and pin the rest from the LRM
  text, each case naming the sentence and which of the two it is. LRM-only: `suspend`/
  `resume`, `kill`/`disable fork` reaching a grandchild of a finished parent, `wait fork`,
  RUNNING-when-queued, the `await`-on-self fatal, `set_randstate` on a foreign string.
- `tests/process_test.cpp` covers the surface; `tests/gc_test.cpp` holds a `process`
  handle in design state, a class property, a queue, an associative array, a suspended
  frame and a capture box under both collection cadences.
- ASan+UBSan+LeakSanitizer (`-DCLOTHO_SANITIZE=ON`) on the process and fork suites covers
  fork-record ownership, abort exits, the subtree walk and the intrusive lists. Residual
  leaks are the final run's pool chunk and `process` objects.
- Byte-identical `--emit llvm` for designs not using the feature, verified by hash.
