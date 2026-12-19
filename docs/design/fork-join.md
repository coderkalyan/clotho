# Fork/join (concurrent process spawning, LRM 9.3.2)

`fork … join` / `join_any` / `join_none`, `disable fork` / `wait fork`, as
concurrent sub-processes spawned inside a process, task, or (`join_none`
only) function body. Normative for this tier.

## Semantics (LRM 9.3.2)

- `join` — parent blocks until **all** children complete.
- `join_any` — parent blocks until the **first** child completes; the rest
  keep running.
- `join_none` — parent does not block; children are merely scheduled and run
  when the parent next blocks or ends its region. Running one at the fork
  would reverse observable order (LRM 9.3.2; confirmed against iverilog).
- `disable fork` terminates all active children (and descendants) of the
  current process; `wait fork` blocks until all of them complete. Built on
  the `process` class's subtree-abort machinery, not here
  (`docs/design/process-class.md`, `docs/design/disable.md`).
- A reference to an enclosing automatic names **one variable** (LRM 9.3.2):
  `for (int j…) fork … j … join_none` prints the shared final value
  (`4 4 4`), matching iverilog; Verilator's per-spawn-copy behavior is a
  deviation and is not followed.
- A fork's own `block_item_declaration`s (`fork automatic int k = j; …`) are
  initialized in the parent, once per entry to the fork's scope, before any
  child spawns; a child-body-local declared inside a nested `begin … end`
  keeps ordinary late lowering and reads whatever the shared enclosing
  variable holds by then — the clause's own example states both answers
  (`123` for the fork-scope copy, `4` for the nested one).
- A captured automatic gets a fresh box each time its *declaring* scope is
  entered (LRM 6.21), not once per activation: a loop that forks each
  iteration gives each iteration's children their own.

## Process model

- A forked child is a task whose continuation is a join barrier instead of
  the direct caller: the same per-call `rt_alloc` coroutine frame, the same
  ramp-then-enqueue spawn the startup seed uses for every process.
- A child of a fork in a *process* body is argument-less (parent variables
  are module signals); a child of a fork in a subroutine captures the
  enclosing frame's locals by reference-to-a-GC-box (below).

## Ring and buffer capacity

- The active/inactive rings are fixed-size FIFOs; without fork, each process
  has at most one ready coroutine, so fork is the only source of unbounded
  occupancy. `fork … join` is statically boundable — a blocked `join` parent
  leaves the ring, so children never accumulate across loop iterations or
  nesting. `join_any` / `join_none`, recursion into a forking task, and a
  virtual task call have no finite static bound.
- Static cap: `cap = bit_ceil(nproc + Σ mult(c))` over fork-child bodies
  `c`, where `mult(process) = 1` and `mult(f) = Σ mult(b)` over call/spawn
  edges `b → f`, relaxed to a fixpoint — a task body is lowered once and
  shared by every call site, so two call sites give it two activations and
  double its own fork's width. The three unboundable shapes (recursion,
  virtual dispatch, a `join_any`/`join_none` spawn edge) saturate to a
  ceiling (`kMaxForkRingSlots = 1024`) instead of a computed number; the
  dynamic wait bucket and the `#0`/reactive-`#0` batches size from the same
  `mult()` fixpoint, so one answer sizes every statically-sized scheduler
  structure a fork child can reach.
- Defense in depth: every push to a statically-sized scheduler buffer checks
  its bound first (`emit_active_push`, `emit_reactive_push`,
  `emit_wake_push`, `emit_len_full_check` for the `#0` batches and the
  dynamic wait bucket) and calls `rt_ring_overflow` — a located FATAL naming
  the overflowed buffer — rather than silently corrupting memory. Emitted
  only in a design that forks or disables remotely (`design_forks() ||
  design_uses_disable_`, since a remote `disable` force-wakes handles the
  same bound did not cover); a non-forking design keeps the
  one-slot-per-process invariant and pays nothing.
- **Not yet**: live detached children are capped at `kMaxForkRingSlots`
  (1024) rather than growing; past it the run ends with a located FATAL
  instead of corrupting. A growable spill (onto a runtime-owned buffer, the
  way `$strobe`'s Postponed queue already works) would keep the push fast
  path unchanged for every design that does not hit the ceiling, and is only
  worth building once one does.

## Join record

- `count` is the live-child count; `wake_at` is the value at which the
  parent is due: 0 for `join` (the last child), `W-1` for `join_any` (the
  first), never reached for `join_none`. Since `count` only decreases,
  `count == wake_at` is true at most once, so no claim flag is needed.
- Children start differently per kind: `join` ramps and resumes each child
  inline (legal, since the parent is about to block on all of them, and it
  keeps `join` children off the rings); `join_none` ramps each child and
  pushes it onto the spawning body's own region ring without resuming it;
  `join_any` runs children inline only until one has completed, then queues
  the rest unresumed — running every child first would make `join_any`
  behave like `join` for children that never block.
- `join`'s record is a frame alloca reused across the coroutine's join
  sites, the short `{count, parent}` form with no refcount — sound only
  because a `join` completes before the next fork at the same site runs, and
  only while the parent outlives every child. `join_any` / `join_none` use a
  per-fork-site heap record, `{count, parent, wake_at, refs}`, refcounted by
  the parent plus one per child, so whichever side drops the last reference
  frees it.
- With process control in the design, every fork — `join` included — takes
  the heap refcounted record: `kill` can free the parent's frame out from
  under live children, which breaks the frame-alloca invariant `join`'s
  codegen otherwise relies on. Emitted LLVM IR for a `fork … join` design
  that does not capture anything and does not use process control is
  unchanged (byte-identical to pre-`join_any`/`join_none` codegen).
- A child owns its own xoshiro256++ random stream (LRM 18.14.1), seeded from
  one draw of the parent's at spawn, materialized only for a child that can
  reach a draw — an ordinary fork perturbs nothing.

## Captures

- A capture is a **GC box handle**, for every join kind and every capturing
  context (process body, task, function): one box per captured variable,
  allocated (`ClassNew`) where the variable is lowered — the declaration
  statement, the fork's own `block_item_declaration` (in the parent), a
  `for`/`foreach` loop header, or a pattern-variable binding — and read
  through a load-and-deref. The child receives the box pointer by value.
  This replaced an earlier fat `ArgDir::Ref` live-pointer ABI, which could
  not survive a `join_none`/`join_any` parent returning or a killed parent's
  frame disappearing, and which restricted the capturable type repertoire;
  neither restriction applies now.
- A fork in a process body has no captures at all — parent variables are
  module signals reached directly — so `ForkInfo::args` stays empty and no
  box is created; this is the common testbench idiom and is unaffected by
  the box mechanism's cost.
- A bare class-property reference inside a method is an ordinary capture of
  the method's own `this` automatic (slang's `thisVar`), not a special case.
- An `output` / `inout` formal and a function's implicit return variable
  (LRM 13.4.1) are boxed at entry like any formal. Their frame slot is still
  what the call's copy-out (LRM 13.5) and a bare `return;` read, so every exit
  that returns to the caller first copies the box back into the slot
  (`sync_capture_boxes`): each `return`, the end of the body, and a
  randsequence production's `break` unwind. A write a detached child makes
  after the return lands only in the box and is lost, as copy-out has it. A
  disabled task skips its copy-out (LRM 9.6.2 leaves the results
  unspecified), so it copies nothing back either.
- A randsequence production's formal is boxed the same way (LRM 18.17.7). Under
  `rand join` the production's activation spans many `step` calls, so the box
  lives in the driver and every unit takes it by reference.
- A fork child using an `output` or `inout` formal of a static subroutine is
  refused until static formals are statically allocated (#175, LRM 13.3.1): a
  per-call box would give each call its own. A static function's return
  variable is static storage the child reads directly and is not boxed.
- A `ref` formal is refused: it aliases the actual, so a box holding a copy
  would lose the writes; it needs a by-reference capture ABI (issue #141).
  Reading it in the *initializer* of a fork's own declaration is legal (LRM
  9.3.2's ref-formal carve-out) and supported, because that initializer runs
  in the parent at the fork, before any child-side access exists.
- A static-lifetime declaration in a fork's `block_item_declaration` is
  ordinary static storage in the block's scope (LRM 6.21: `static` opts out
  of 9.3.2's per-entry initialization) — never boxed, never refused.

## Fork inside a function (LRM 13.4.4)

- Only `join_none` is legal inside a function; `join`/`join_any` are illegal
  SystemVerilog there and slang rejects them itself. The child body is
  otherwise unrestricted (any task-legal statement), and the children run
  when the *calling process* next blocks or ends, via the same region-ring
  push `join_none` always uses — the function activation itself returns at
  once.
- 13.4.4 also restricts which **callers** may spawn: a thread created by an
  `initial`/`always` procedure or a fork of one, in a side-effect-legal
  context. Checked once, design-wide, after lowering
  (`check_spawn_roots`/`Process::spawn_root` over the static call graph,
  tasks included since a `final` block can reach a spawning function through
  one): refused for a static-variable initializer, a continuous assignment,
  a `final` block, a `$strobe`/`$monitor` deferred body, and a DPI export —
  all silently accepted before this check existed. An assertion action
  block is a legal root (it is reactive code of the assertion's own
  thread).
- A spawned child is a descendant of the *calling process* (the child PCB's
  parent is the spawning body's own block), so `wait fork`/`disable fork`
  in the caller and `process::self()` inside the function reach it
  correctly with no extra plumbing.
- Region is a property of the calling thread, not the lowered body
  (`docs/design/program-blocks.md`): a function reached from both program
  and design code takes its caller's home through the `i8 home` parameter
  every subroutine signature carries, and passes it on to a `join_none`
  child it spawns.

## Verification

Value and ordering cases run differentially against iverilog 13 for all
three join kinds (its `vvp` asserts on a detaching fork in an automatic
task, which pins those shapes from the LRM text instead) and, for shapes
iverilog cannot express (`automatic` fork declarations, a spawning
function), against Verilator 5.05x as corroboration only — the LRM text is
the pin, per PRINCIPLES.md. The reference-counted heap record additionally
runs under ASan+UBSan+LeakSanitizer, which is what actually exercises
refcounting (a missed release leaks, a double release double-frees; neither
shows in a value check). No-regression gate: byte-identical emitted LLVM IR
for a non-forking design (picorv32).
