# `process` class and process reflection (LRM 9.7)

The maintainer's decisions for the built-in `process` class (`self`, `status`,
`kill`, `await`, `suspend`, `resume`, `srandom`, `get_randstate`,
`set_randstate`) and for `disable fork` / `wait fork` (LRM 9.6.1/9.6.3), which
need the same runtime structure. They are normative. Code that disagrees is a
bug unless the decision here is changed first. Landed (P0-P4); P5 is open.

**Not yet** marks a decision the code does not follow today; delete the marker
when it does.

The load-bearing claim: the per-thread control block (PCB) tree is the
enumerable live-descendant structure fork V3 needed, so `kill`, `disable
fork`, `wait fork`, `await`, `suspend`/`resume` all fall out of one structure.

## Semantics

- `process` is slang's synthesized `final`, abstract std-package class; not
  user-constructible. Objects exist because a thread exists. `process` is
  `final`, so no derivation or vtable question; the `std`-package refusal is
  keyed by class name so `semaphore`/`mailbox`/`weak_reference` keep theirs.
- Identity is per thread: `self() == self()` holds because clotho's class
  `==` is a bare handle `icmp`, so `self()` returns the same memoized object.
- KILLED is shared by `kill` and `disable` (9.7 defines it as "forcibly
  killed"); one status word serves both mechanisms.
- A thread queued on a ring but not yet resumed reads RUNNING (LRM has no
  READY state; 9.7 "not in a blocking statement").
- A thread `resume()`d while still blocked reads WAITING, not RUNNING
  (9.7: resume "re-sensitizes"; WAITING is "waiting in a blocking
  statement").
- `resume()` on a non-SUSPENDED process is a no-op (9.7 "no effect").
- `kill` terminates the process and all descendants, including descendants
  of children that already terminated (9.6.3) — so the tree must survive an
  intermediate thread's completion.
- `suspend()` of the caller takes effect immediately and resumes at the next
  statement; `resume()` of a suspended-while-blocked thread whose condition
  is now true or whose delay has elapsed schedules it into the *current*
  time step (9.7) — this sentence is what forces the pending-wake bit.
- Random stability (18.14): RNG is per process; `set_randstate` with a string
  not from `get_randstate` is a located fatal (LRM says undefined; clotho
  never silently accepts), and the all-zero state is also rejected (xoshiro
  fixed point, unreachable from `get_randstate`).
- `await` on the current process is a located fatal; `await` treats KILLED
  as a completion (9.7 names it terminal), so a kill releases awaiters.
- A killed thread's already-armed NBAs and intra-assignment records still
  commit (LRM leaves the `disable` analog unspecified); output/inout
  copy-out of an aborted task activation is skipped (9.6.2's unspecified-
  results licence).
- A killed *and* suspended thread is KILLED, not resumed: the poll tests
  ABORT before SUSPENDED. KILLED is published where `kill` runs, not where the
  victim notices, so a caller reading status right after `kill` sees KILLED.

## Control block and object

- Identity travels the call ABI as a PCB-pointer argument beside `rng` in
  every signature (null unless `DesignUses::process`). Rejected: a global
  "current process" pointer — a missed resume-site store is a silent wrong
  identity.
- The control block is native, untraced storage split from the object: a
  `[nproc x %clotho.pcb]` array in module state for static processes (zero
  allocation, constant address; `self()` in a process body folds to a GEP),
  and a chunked runtime pool with a freelist for fork children (unbounded;
  chunks never move so a parked thread's block address survives growth).
  Mirrored in `Runtime.h` as `rt_proc`.
- Fields: `ctl` (state in bits 0-2; flags `STATIC`, `ABORT`,
  `WAKE_PENDING`, `SELF_PARKED`, `WAIT_FORK`, `SEEN_WAIT`), `refs`, `acts`
  (activation-node stack), `waiters`, `rng`, `join_rec`, weak `obj`, tree
  links, `next_marked`. State and flags share one word so the poll is one
  load and one masked compare. Nothing is a class handle, so the collector
  never sees the tree.
- The `process` object is a one-property synthetic GC class (`chandle pcb`)
  created lazily at the first `self()` and memoized *weakly* in the block;
  its trace map has zero handle offsets. Allocation scales with `self()`
  calls, not threads spawned.
- Ownership is a two-count machine: the live thread and the object each hold
  one `refs`; zero returns a pooled block to the freelist (a static block is
  never released). Object → block is strong, block → object is weak (a
  strong memo would leak every named thread's object); the object's
  finalizer clears `obj` and drops its count. No generation counter: a block
  cannot be recycled while an object names it. Never cache a pooled PCB
  pointer across a suspend; re-derive from the ABI argument or object.
- A PCB exists per **thread** (a process body or a fork child), not per task
  activation: a task runs in its caller's thread and `self()` there names
  the caller. Non-Active processes (PreInit, Preponed, Observed, ReNba,
  Final, Reactive) get PCBs too. Bodies with no calling thread (DPI export
  thunks, the `$monitor` ramp, VCD callbacks) pass null; `self()` on null is a
  located fatal. A pended assertion action block inherits the monitor
  process's PCB (an attempt is not a nameable process).
- Narrowing PCBs to a reachability closure is deliberately not done: `kill`
  is transitive, so a UVM-shaped design's closure is everything anyway.
- A thunk-elided process has no frame or handle, so a group whose body can
  reach a process op is forced to a real coroutine (payload test in
  `is_simple_always`); a body naming a PCB slot is lowered per instance
  (`proc_pcb_slot` taints the group).

## Tree and status

- Each parking activation links a frame-resident `disable_node_ty` node onto
  `pcb->acts` (innermost first), reusing the `disable` node verbatim so
  `kill` has a claimable park even for a thread parked behind a task call or
  fork (the case remote `disable` refuses via `hard_park`).
- A fork child links itself into its parent's child list at ramp. On
  completion, in order: state := KILLED if ABORT else FINISHED; **re-parent
  every live child onto the parent**; unlink self; wake `waiters`; null
  `acts`. Invariant: a thread has no live descendants iff `first_child ==
  null`, making `wait fork` a one-word test. Verilator detaches in the
  destructor instead — a spec deviation clotho does not inherit.
- State transitions are conditional (one load, compare, select, store):
  an unconditional RUNNING↔WAITING store at a park erases a SUSPENDED or
  KILLED another thread just set.
- `wait (p.status() == …)` / `@(p.status())` use one design-wide notifier
  fired at completion, `suspend()`/`resume()` and a park, emitted only when a
  design waits on a status. A park fires only if another thread could have
  read RUNNING since it last blocked (`SEEN_WAIT`), else two threads waiting
  on each other's status would wake each other forever.
- An `always` process never completes; its state stays RUNNING/WAITING for
  the run; `$finish` leaves threads WAITING forever.
- The status enum is an ordinary 32-bit signed 2-state int to clotho; `.name()`
  goes through the existing enum-name path.

## Kill, suspend, resume, await

- `kill` is the landed `disable` abort applied per thread: mark the subtree
  (`ABORT`), force-wake each marked thread exactly once (claim the park
  record, else push iff the scheduled flag is clear), and each leaves
  through its **ordinary** structured exit — `coro_final_bb_` for a process
  body, `task_epilogue_bb_` (copy-out skipped, deinit walk run) for a task
  or fork child — via a poll emitted after every park. Nothing is destroyed
  from outside; `coro.destroy` of a queued handle is a use-after-free and
  `coro_cleanup_bb_` leaks frame-owned heap.
- The subtree walk is a pointer-chasing DFS backtracking via `parent` (O(1)
  space, safe because marking never unlinks).
- Join accounting is released at the abort epilogue, not eagerly at kill
  (preserves the child-heap-dies-before-parent-resumes ordering,
  `disable.md` hazard 11). A killed fork parent must not be woken by
  survivors: in a process-control design every fork uses the heap refcounted
  record, and an aborting parent nulls its `parent` field and releases.
- A killed thread's static wait-bucket entries are never compacted, so the
  abort exit leaves its scheduled flag permanently 1 — `disable.md` hazard 5
  is a feature here and is what makes destroying the frame safe; dynamic
  entries are compacted by the woken activation itself, so single-signal
  `wait` compaction is gated on `design_uses_process_` too.
- A thread marked before its first resume must not run its head segment:
  `pcb->acts` is linked after the initial suspend, so the mark walk cannot
  force-wake it. Tested once on body entry for exactly the two body kinds
  nameable before start: fork children (`disable fork` of a just-spawned
  `join_none` child) and program `initial`s (named by static slot via
  `$exit`). **Any new way of naming a thread by static slot reopens this.**
- A force-wake must not push a RUNNING thread; "scheduled flag set while
  running, clear while parked" holds for every body kind (a Reactive program
  `initial` is now marked scheduled when the seed loop enqueues it).
- `rt_proc_adopt(to, from)` moves live children under a program instance's
  non-thread root block (`clotho.program_root`), because
  `rt_proc_complete` re-parents onto a null parent for a static process. `$exit`
  marks every root, then ends the calling thread with one branch
  (`lower_proc_kill(..., branch_on_self=false)`).
- `await` links a frame-resident node onto `p.waiters` in a loop (spurious
  wake harmless); `ProcWait` joins `tag_suspends`/`blocks_thunk`.
- `suspend`/`resume` are a status word plus a pending-wake bit checked at the
  same poll as abort; no desensitization or queue surgery (the wheel cannot
  cancel and static buckets cannot be compacted). A suspended target's
  source fires normally, the poll sets `WAKE_PENDING` and re-parks without
  registering, and `resume()` replays the wake in the current time step.
  `force_wake` pushes the stored region-tagged handle, so a resumed
  program-block thread returns to the Reactive ring.
- `srandom` reuses the `$urandom(seed)` splitmix expansion;
  `get_randstate`/`set_randstate` are a 64-hex-digit codec. A design using
  any of the three forces every PCB-bearing body to own its RNG state (the
  target is statically unknowable).
- `disable fork` = `kill` over the current thread's descendants (self
  excluded) starting at `first_child`; `wait fork` = set `WAIT_FORK`, park on
  the thread's own `waiters`, woken by a child's completion when
  `first_child` goes null. Both are meant to be refused inside an **assertion
  action block** (it runs on the monitor process's PCB, so the descendants
  would be the monitor's, not the assertion's). **Not yet:** no such refusal
  was found in `src/lower` or the backend. `wait fork` is refused in a process
  holding a deferred assertion (LRM 16.4.2 flush-point ambiguity,
  `Statements.cpp`).

## Gating and cost

- `DesignUses::process` is set by any `ProcCtl`/`ProcWait` op, in processes or
  functions; also by `$exit` (24.7), and in the backend by
  `has_program_initial() && design_forks()` (24.3's implicit descendant
  termination). Gate clear → no control-block machinery emitted and `--emit
  llvm` byte-identical (the ABI argument stays, passed null).
- Gated designs pay: one PCB init + tree link per thread spawn; node
  link/unlink per parking activation; two conditional `ctl` stores per park;
  one load + masked branch after each park; an extra argument per call; heap
  refcounted fork records for all three join kinds; the claimable park
  record and single-signal `wait` compaction (already paid under `disable`);
  the ring overflow guard; forced coroutines for thunk-eligible groups that
  reach a process op.
- No sizing change: a force-wake admits at most one queue entry per thread,
  deduped by the scheduled flag. The oscillation counter counts each kill's
  marked descendants in one instant (bounded by subtree size; worth a test at
  the limit).
- New IR tags `ProcCtl` (ops: Self, Status, Kill, Suspend, Resume, Srandom,
  RandstateGet/Set, DisableFork) and `ProcWait` are appended at the end of the
  enum (mid-enum insertion renumbers every later tag and breaks `sva_test`
  digests), and are classified not-synthesizable. Built-in `process` methods
  route to `lower_process_method` before the user-call path and mint no vtable
  slot.

## Rejected

- A `{slot, gen}` runtime-owned handle table (the `event` model): a second
  lifetime discipline for an object the collector already manages.
- Refcounted PCBs: same objection plus the GC doc's UVM-heap argument.
- Lazy reap (mark KILLED, never resume, destroy the frame when its handle
  surfaces — Verilator's model): leaks every outer frame of a chain and skips
  the deinit walk.
- `coro.destroy` from the killer; a per-target epoch counter (a list of
  activations is strictly more useful).

## Open and gaps

- **Not yet:** P5 — lift `disable`'s `hard_park` refusals through the
  activation stack, converge `disable`'s per-target node with the activation
  stack, factor the three waiter-list walks (`await`, `wait fork`, events)
  into one `emit_wake_list`.
- **Not yet:** the original doc states `process q[$]` / `process p[]` hits
  the class-handle-in-container refusal under `--gc` (garbage-collection.md).
  Source comments now say container elements are traced since P4, so
  that blocker looks stale; a UVM-shaped integration case with `process q[$]`
  is still owed.
- `Runtime.h`'s `rt_proc` comments still describe `acts`/`rng`/`join_rec` as
  "reserved"/"null until that phase lands"; the fields are populated.
- Landed: `tests/process_test.cpp` (27+ cases), `tests/gc_test.cpp` pins the
  pool high-water mark over 12000 fork children; ASan+UBSan+LSan clean.

## Verification

- iverilog 13 cannot parse the class at all. Verilator 5.050 is a partial
  oracle: identity, `status()`, `await()`, `kill()` of a live/dead thread.
  It `$error`s on `suspend()`, only sets RUNNING on `resume()`, and detaches
  rather than re-parents (so `kill` misses descendants of an already-finished
  child). Decision: score the Verilator-supported subset against Verilator;
  pin everything else (suspend/resume shapes, re-parenting, `wait fork`, the
  RUNNING-when-queued reading, `await`-on-self, foreign `set_randstate`) from
  the LRM sentence, named in the test comment so a Verilator release cannot
  silently reclassify a case.
