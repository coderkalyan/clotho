# `std::semaphore` and `std::mailbox` (LRM 15.3, 15.4)

Scope: the two built-in synchronization classes slang synthesizes into `std` —
`semaphore` (`new`, `put`, `get`, `try_get`) and `mailbox #(T)` (`new`, `num`,
`put`/`try_put`, `get`/`try_get`, `peek`/`try_peek`). Normative for both. The
typeless `mailbox` (no `T`, LRM 15.4.9) is a separate, still-refused phase.

Status: **landed** (`tests/sync_test.cpp`, 926 lines). Every part except the
park/wake primitive reused existing machinery: parameterized classes are
ordinary nominal classes, the payload FIFO is an ordinary unbounded `Queue<T>`
property, the collector already traces a class-property container precisely,
and the waiter list is the named-event intrusive-list machinery
(`emit_event_link`/`_unlink`/`_wake_list`) copied with two changes.

## LRM decisions this design records

- **Keys are unbounded above and 64-bit** (15.3.1: count can exceed `keyCount`);
  the exposed `int` surface is unchanged.
- **`put` hands off** (15.3.2): `keys += n` then wakes the FIFO head.
- **Head-of-line blocking is load-bearing** (15.3.3 + Accellera Interpretation
  #1): a blocked head blocks later arrivals even when they'd be individually
  satisfiable. **Verilator 5.050 does not implement this** — measured: its
  fast path lets a smaller later request bypass a blocked larger one, so a
  design under this rule deadlocks under Verilator's. The deviation is
  deliberate; FIFO/head-of-line cases must be pinned from the LRM text alone,
  not from Verilator, and any test scoring them must say so in its comment.
- **`try_get`/`try_put`/`try_peek` ignore the wait queue** (15.3.4,
  15.4.4/6/8): availability-only, so a spinner can starve a blocked `get` —
  the LRM permits it and Verilator agrees.
- **`peek` is exempt from the queue discipline** (15.4.7 vs 15.4.5 read
  together): it consumes nothing, so it proceeds whenever a message is
  present regardless of blocked `get`s ahead of it — the only reading under
  which 15.4.7's broad-unblock sentence and 15.4.5's FIFO sentence are both
  true. A `put` therefore wakes the peek queue (WakeAll) *before* the receive
  queue's head (WakeHead), so a peeker observes the message the receiver is
  about to consume.
- **A negative `bound`/`keyCount` is a located fatal** — 15.4.1 permits only a
  warning for "indeterminate behavior"; clotho never silently accepts.
- **`mailbox #(T)` admits a non-`singular` `T`** (unpacked struct, fixed
  unpacked array) that 15.4.3's `singular` formal excludes — the queue path
  already carries it, and refusing it would invent a restriction that cannot
  change a legal program's meaning.
- **A suspended waiter does not consume**, and a suspended head stalls its
  whole queue (LRM 9.7 + 15.3.3 together).
- **A killed waiter leaves the queue and the queue heals** — unspecified by
  the LRM (9.6.2), and a stalled queue would be observably worse.
- **Wake order within an instant is queue order** — not LRM-required, but
  what makes the FIFO guarantee observable rather than merely internal.

## Objects

Both are ordinary GC class objects with a synthetic body (registered by hand
in `lower_class_type`, like `process`): allocation, `null`, `==`,
`HandleDeref`, tracing, finalization and `$cast` all come free.

- `semaphore`: `{ i64 keys, chandle q_head, chandle q_tail }`. The two queue
  words are `chandle`-shaped (not class handles), so the collector never
  walks a coroutine-frame pointer through them.
- `mailbox #(T)`: `{ i64 bound (0=unbounded), Queue<T> fifo, chandle
  get_head/tail, put_head/tail, peek_head/tail }`. Three queues rather than
  one list with a kind tag keeps every wake walk branch-free and makes the
  `peek` exemption a property of which list a waiter is on, not a run-time
  test.
- The FIFO **must** be an unbounded queue *type* with the bound tested in
  emitted code, not a bounded queue type: a bounded queue silently drops the
  element from the opposite end on overflow (`Ir.h`), which would lose
  messages instead of blocking.
- `new` is intercepted in `lower_new_class` before `emit_ctor_call` (which
  would die on a bodyless constructor): power-on zero-init, store the
  constructor arg, located fatal on a negative constant.
- `--gc off` leaks the body (bounded by `new` count) exactly as every class
  body does; under `--gc` on, the FIFO is traced/finalized through the
  ordinary class-property leaf path — no new GC code.
- A parked waiter's frame holds the handle it called through and is scanned
  conservatively, so the object cannot be collected out from under its own
  wait queue.

## Wait queue

One new frame-resident node, modelled on the event-handle waiter node with
two differences: **enqueue is at the tail** (FIFO, vs the event list's
push-front) and the node **stays linked across a spurious wake** (an idempotent
enqueue guard: re-linking on every unsatisfied retest would not preserve
arrival order).

```
%clotho.sync_node = { ptr next, prev, handle, flag, q_head, q_tail }
```

Three emitters (`emit_sync_enqueue`/`_unlink`/`_wake`), line-for-line the
event list's emitters plus the enqueue guard and the tail-pointer repair on
unlink. `SyncWait` (suspending, produces i1 "resumed as head") and `SyncCtl`
(statement: `Leave`/`WakeHead`/`WakeAll`) are two IR tags appended at the end
of the enum (mid-enum insert would renumber later tags and break
`monitor_shape` digests, `disable.md`). `SyncWait` is in `tag_suspends` and
`blocks_thunk` — **confirmed present in `src/ir/llvm/Processes.cpp`** — so a
blocked waiter is killable through the ordinary abort-poll protocol; the
abort path on a killed *head* waiter is `unlink` + `WakeHead`, not just
unlink, or the waiters behind it strand forever.

**FIFO order lives in the list, not in a ticket pair** (`serving`,
`next_ticket`, Verilator's shape): rejected because a killed ticket-holder
never advances `serving` and strands every later waiter, with no cleanup hook
on the abort exit to fix it. The intrusive list self-heals because unlink
happens on the aborting thread's own resume path, before the poll branches
out.

The retest condition is ordinary frontend IR (`SyncWait` can't evaluate it;
the frontend can't reach the abort exit), and it is tested *after* the
suspension poll, not before — so a `SUSPENDED` waiter cannot consume a key or
message while suspended.

## Gating and cost

No `DesignUses` flag: nothing is emitted design-wide, so a design naming
neither class emits zero extra bytes. `ring_guard_wanted()` is unchanged — a
wake pushes at most one entry per thread (scheduled-flag dedupe), and every
thread is already counted in `bit_ceil(nproc + fork_ring_slots)`.

## Typeless mailbox (LRM 15.4.9) — separate phase, still refused

Bare `mailbox m;` type-checks under slang (`T = UntypedType`) but is refused
by clotho's own message, not the generic std one. It needs two things nothing
in the tree has: a dynamically typed element (`rt_elem_dyn` — a per-slot
`{type_id, ops, image}` dispatching through its own ops) and a run-time type
identity with LRM 6.22.2 equivalence (the interned `ir::Ref` is the natural
candidate, but is *more permissive* than 6.22.2 for unpacked structs —
structural interning vs the LRM's same-declaration rule). Only once that
lands do the negative-return mismatch (15.4.6/8) and the run-time-error
blocking mismatch (15.4.5/7) become reachable.

## Hazards worth the weight they're given

1. A re-enqueue on a spurious wake (no enqueue guard) converts 15.3.3's FIFO
   into starvation-prone LIFO — silent, catches only in a 3+-waiter ordering
   test.
2. `mailbox #(event)` mints and abandons one event object per `put`
   (`rt_queue_push_back` constructs the element, LRM Table 6-7's "a new
   event", before the copy overwrites the handle); the abandoned object is
   collector garbage, a cost not a leak, and is accepted on that basis.
3. A moving collector would dangle the node's cached `q_head`/`q_tail`
   interior pointers (same class as a cached PCB pointer across a suspend);
   fix on that day is to re-derive the header from the handle at each use.
4. Oscillation budget: each `put` wakes at least one thread; bounded by
   `kOscillationLimit`, worth one test at the limit.
5. A blocked `get` inside an assertion action block is refused loudly (action
   blocks run on the monitor's reactive thread, which already refuses `wait
   fork`/`disable fork` on identity grounds); `try_*` forms stay legal.

## Oracle

iverilog 13.0 cannot parse either class. Verilator 5.050 implements both and
scores correctly on availability, typed round-trips, bounded blocking/resume,
`peek` and handle identity — but not FIFO/head-of-line (above), which is
pinned to the LRM text alone.

## Rejected alternatives

- A runtime-owned object with a `{slot, gen}` handle: a runtime object
  holding an `rt_queue` is invisible to the collector today (the one existing
  instance of that shape, `rt_gc_range_add`, has zero callers).
- An `event`-typed property as the wait queue: the event list is push-front
  with arbitrary wake order (LRM 4.7) and every waiter unlinks on resume, so
  there is nowhere to put arrival order.
- Lowering the two classes from SystemVerilog source (Verilator's
  `verilated_std.sv` approach): needs `wait(expr)` on a class property to
  service a wait queue, which clotho's `LValue::is_signal` model does not
  support — a strictly larger change, in a hotter path, than this design.
