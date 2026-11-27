# Event handles (LRM 15.5.5)

Scope: named events as real objects with handles — `a = b` merge, `a = null`,
`==`/`!=`, events as subroutine arguments (`in`/`out`/`inout`/`ref`), class
properties (per-instance and `static`), ports, automatic locals, and events
inside every aggregate (unpacked array/struct, queue, dynamic array,
associative array value and key). Also `->> e`, `->> #d e`, `->> @(x) e` /
`->> repeat(n) @(x) e`, `wait_order`, and event operations inside functions.
Normative; supersedes the "deferred" section of `named-events.md`. Status:
landed.

**Not yet** marks a decision the code does not follow today.

## Representation

- A handle is a 64-bit 2-state plane word holding the event object's address;
  null is 0. `Type::Kind::Event` interns as `{Two, 64}` and
  `types::is_object_handle` (class and event) is the one predicate for "the
  collector traces this word". No slot table, no generation, no refcount: a
  collected object is not freed while a handle names it, so there is nothing
  to detect.
- The object (`rt_event`, `src/runtime/Runtime.h`) is a collected object only
  the runtime allocates (`rt_event_new`; `rt_event_new_elem` for container
  elements, which never collects, since element construction runs inside
  container ops whose buffers the collector cannot yet see). Fields:
  `vptr`, `last_trig` (UINT64_MAX == never), `waiters`, `next_pend`, `vcd`,
  `trig`, `pending`; the backend's `%clotho.event` mirrors the order exactly.
- Deref is `inttoptr`. A trigger on a null handle is a no-op (LRM 15.5.5); a
  wait or `.triggered` on null selects the design's `clotho.event_null`
  (never triggered, branch-free, not a collected object).
- Because the handle is a plane word, merge/identity/aggregates/class
  properties/arguments are gate deletions in the storage model, not new
  machinery. `ref event` passes a null witness chain (pointer plus one null
  word); the ref ABI is "every storage class goes through here".
- Event ports are **aliasing**, not copying: `build_inout_aliases` admits
  `In`/`Out` event ports and collapses the child symbol onto the parent's
  `ir::Signal`, so `-> e` in the child and `@(e)` in the parent are the same
  object (LRM 15.5.5). A plane-copy port process must not be used.
- A declared event's object is allocated by `init_state` before any PreInit
  process runs; every use loads the handle and casts. A monomorphic
  constant-folded fast path was removed: unit code is shared across
  instances, and an object in a static block is not collectable.
- The wheel is a module global (cheaper than threading `ptr wheel` through
  every signature; lifts the old "no event op in a function" restriction).

## Waiters and trigger

- Waiters are an **intrusive doubly-linked list of frame-resident nodes**,
  unbounded by construction (replaces per-`(signal,edge)` buckets for events;
  the remote-`disable` activation list is the template).
  `%clotho.event_node = {next, prev, handle, sched_flag, flags}`. Two storage
  classes on one list: `always @(e)` top-level subscriptions live in a
  contiguous `clotho.event_nodes` module array (linked once at seed, never
  unlinked); intra-body `@(e)`/`wait`/`wait_order`, and an `always @(e)` whose
  body parks at another wake-arming control, use the waiting coroutine's own
  frame (linked on suspend, unlinked on resume or `disable`).
- One `clotho.event_fire(obj, wheel)` per design, called from `-> e`, the NBA
  region, and wheel thunks: stamps `last_trig`, touches VCD, walks `waiters`
  reading `next` *before* the wake (the woken activation unlinks itself),
  pushing each not-yet-scheduled flag. Waiters unlink themselves on resume,
  which also makes a multi-event `@(a or b)` wait correct with no compaction.
- `.triggered` is `last_trig == now` (LRM 15.5.3: persists through the time
  step), with no timestep-boundary reset.
- `->> e` sets `pending` and links the object on a runtime NBA pending chain
  (`next_pend`; head `g_event_pending`); the NBA region walks it oldest-first,
  so events trigger in `->>` execution order (LRM 4.6 b). The region visits
  only events that fired.
- `->> #d e`: the wheel timer node carries the handle
  (`rt_event_timer_new`/`_take`); one `clotho.ev_delay` thunk per design pends
  it for the NBA region. A zero delay never reaches the wheel (it holds only
  later ticks); LRM 15.5.1 makes the update an NBA-region event in the slot
  where the delay expires, so it is `->> e`.
- `->> @(x) e` / `->> repeat(n) @(x) e`: runtime-owned growable list keyed by
  `trigger_id(sig, edge)` (`rt_event_detach_register`/`_fire`/`_ready`), not
  `x`'s statically sized bucket; `repeat(n)` is the record's countdown.
- A timer or detached-subscription record must hold a **JIT-local** function
  pointer, never an `extern "C"` runtime symbol (address materialization is
  mis-relocated on AArch64 COFF).
- No `rt_event_trigger`/`rt_event_wait` in the runtime: triggering and
  waiting stay generated; the runtime owns storage and bookkeeping only. The
  wheel callback ABI is fixed at `void(rt_timer*, void* ctx)`, so a
  per-trigger payload rides the timer node, not `ctx`.
- One resolver (`resolve_event`) handles every target form (`NamedValue`,
  `HierarchicalValue`, `ElementSelect`, `MemberAccess`, any nesting), shared
  by trigger, wait and `.triggered`.
- The four event IR ops carry the resolved handle `Index`; they stay on the
  `blocks_thunk` list and out of comb fusion (a trigger is a scheduling side
  effect; `.triggered` reads out-of-model state).
  `SignalInfo::is_event` survives only to mark VCD/diagnostics.
- **Not yet:** `ring_guard_wanted()` is `design_forks() || design_uses_disable_
  || design_uses_process_`; no `design_uses_event_handles_` was added. The
  bound still holds (waiters are counted parked activations, deduped by the
  scheduled flag) but is not guarded for a design that only uses event
  handles.

## Lifetime

- Roots: design-state/class/container/frame handle words (same tables and
  trace maps as class handles); a parked waiter's frame (its node records the
  object, frames scanned conservatively — keeps the object alive across
  reassignment of the variable it waited on); the NBA pending chain; `->> #d`
  timers; `->> @(x)` subscriptions on a signal; the dump (kept for the run).
  The runtime's own records are enumerated by `event_gc_roots` at each
  collection.
- What *waits on* an event (the event `->> @(c) e` would trigger; the value
  `x <= @(c) v` staged on events alone) is reachable exactly while the event
  is: the collector iterates `event_gc_waiting` to a fixpoint, then
  `event_gc_release_dead` frees records for unreached controls and recycles
  their trigger ids. An assignment that also waits on a signal edge is a root.
- A persistent `always @(e)` node does not name its object: if the variable is
  reassigned and nothing else names the old object, the object is reclaimed
  with the node still linked; nothing can trigger it, so the node is never
  read again.
- A store of an event handle into a class object runs the write barrier;
  `->> e` writes the chain link without one (every chained object is a
  root).
- **Not yet:** the runtime's own event records hold the object's address where
  the collector reads it but could not update it (moving collection, per
  `architecture.md`).

## VCD

- An event dumps as `$var event 1` with a bare `1<id>` pulse per trigger. The
  registration row carries the address of the event *variable*; at
  `$dumpvars` the runtime reads the handle, points the dump variable at that
  object's `last_trig`, stores the dump index in the object, and keeps it for
  the run. So a dumped variable follows the object it named at `$dumpvars`,
  not later reassignment; of two variables naming one object, the first
  registered pulses; only declared events are dumpable (locals, container
  elements and class properties are not `$var`s).
- The `is_event` check must stay ahead of the generic width-based path, or an
  event would dump as a 64-bit vector.

## Oracle

iverilog covers `event`, `->`, `@(e)`, `.triggered`, and rejects event arrays
outright; merge, identity, `->>`, aggregates and handle lifetime are pinned
to the LRM.

## Rejected alternatives

- Full runtime sync objects with an exposed active-queue push: unnecessary —
  generated code is already callable from the runtime (the wheel's timer
  thunk), so the push stays codegen-private.
- Bounded static pool + runtime index: same waiter cost for a strict subset;
  cannot express automatic events created in a loop.
- `{slot, gen}` handle into a runtime table, and reference counting: replaced
  by the collected object (a second lifetime discipline beside the
  collector's, with retain/release traffic on every copy).
- Bucket path for monomorphic events plus a list path for handles: two event
  engines.
- A toggling 1-bit wire per event: leaks a phantom wire into VCD and domain
  analysis and gives no identity, merge or null.
