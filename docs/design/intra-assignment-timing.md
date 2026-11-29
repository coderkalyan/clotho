# Intra-assignment timing (LRM 9.4.5)

The maintainer's decisions for `lhs <op> <timing> rhs`, `<op>` being `=` or `<=` and
`<timing>` a delay (`#d`), event (`@e`) or repeat-event (`repeat(N) @e`). They are
normative; code that disagrees is drift unless the decision changes first. **Not yet**
marks a decision the code does not follow today. The RHS (and any LHS index, class
handle or virtual-interface reference, 10.4.2) is sampled in the active region when
the statement executes; what differs is what happens to the process and when the store
lands. 9.4.5 is fully specified and region ordering is 4.4.2, so iverilog 13 is the
oracle for every shape it can express.

## Split

- **Blocking (`=`):** a statement reorder: sample the RHS now (an SSA value), suspend on
  the existing `Delay`/`Wait`, store after; CoroSplit spills the sample into the process
  frame (`lower_intra_timing`, `lower/Timing.cpp`). A non-positive repeat count waits zero
  times (signed `Lt` bound).
- **Nonblocking (`<=`):** the process does not block; the update lands as a nonblocking
  update at `t + d` or at the event, and the statement returns. Implemented as deferred
  records (`StoreNbDelay`, `StoreNbEvent`, runtime `rt_intra_*`, `emit_intra_nba_arm` /
  `emit_intra_commit` in `ir/llvm/Stores.cpp`). Targets: whole integral/real scalar, bit/
  part-select (constant or variable index), unpacked-array element, packed/unpacked
  struct field (`intra_nb_target_supported`), and decomposing targets (concatenation,
  streaming concatenation, assignment-pattern lvalue, whole unpacked struct/array: one
  record per leaf over **one** RHS sample and **one** delay/count evaluation, 9.4.5; a
  nullable `const IntraNbTiming*` threads the plain-NBA walkers, so ordinary
  assignments pay a null test, not an indirect call), virtual-interface members, and
  multi-signal triggers `@(a or b)`.

## Commit in the NBA region

- **Sample at `t`, commit in the NBA region of `t+d`**, after that instant's active
  region, never when the wheel timer fires. Counter-example: `always @(posedge clk) x = a;`
  with `initial begin a = 1; a <= #5 0; end` and a posedge at `t+5` must give `x == 1`
  (active runs first, then the NBA region applies `a <= 0`); a wheel-fire-time commit
  would give 0.
- **N updates in flight** (a pipeline `a <= #5 b` every cycle), each with its own
  sampled value, so a record queue, not a shadow slot.
- Nothing new in the scheduler: the wheel fires the timer, the fire callback only
  **stages** (links the record on a ready list, bumps a pending counter, touches no
  design state), and the existing drain (`active -> inactive -> nba -> wheel_advance`,
  looping back so a timer-only instant still reaches `nba.check`) commits it via
  `emit_intra_commit`, which waits readers through `emit_nba_service` (change-detect and
  edge-aware).
- **Record lifecycle, zero steady-state allocation:** freelist (`rt_intra_alloc`, per
  dense site id, geometric growth) -> scheduled (`rt_wheel_schedule_rel`, `rt_timer`
  embedded in the record so arming is a link) -> ready (`rt_intra_cb`; the ready link
  reuses `timer.next`) -> committed and released to the freelist. The wake can satisfy a
  `<= @` control on the same signal; the record it releases was created in this region and
  stays for the next pass. Header: `{rt_timer, idx, seq}` (`seq` a monotonic arm-order
  stamp, plus `count` for event records); value tail is backend-defined and monomorphized.
- **Payload** is the plain-NBA lvalue encoding: value positioned at the target bit
  offset, a write mask when partial, and a live destination pointer only for an
  array element or aggregate leaf (a scalar re-derives it from `storage_ptr`). An
  out-of-range variable index arms nothing (no record may point past the array, 7.4.5/
  11.5.1). A runtime-offset select of a vector wider than `wide_dyn_select_bits` is
  **Not yet** supported (`fill_intra_payload` fails loud: it addresses words through
  `rt_wide_ins`, which the record has no room to encode).
- **Commit by shape:** scalar or select: hoisted `storage_ptr`, mask merge, edge-aware
  wake comparing the value before/after the loop. Array element: pointer loaded per
  record, Any-edge `service_any_waiters` plus a whole-range VCD touch (arrays are
  never `nba` targets, `static-arr-nba.md`). Aggregate leaf (`emit_intra_agg_commit`):
  byte-image `memcpy` or masked read-modify-write, level-only wake. Virtual-interface
  member (`SignalSlot.intra_ptr`): the record carries the resolved pointer **and** the
  instance context (10.4.2: evaluated with the RHS), and the commit wakes per record
  under a `CtxOverride`, re-reading the list base each record (the wake can release a
  record of the same member); a level-only wake would never wake edge readers, since
  `@(posedge intf.sig)` is legal. `collect_vif_nba` scans the intra ops.
- A record holding a **class handle** (aggregate target with a handle leaf) is a **GC
  root** while in flight (`s <= #5 t` may drop every other reference): records come from
  `rt_intra_alloc_rooted`/`rt_intra_release_rooted` (a conservative range), decided by
  the target type (`intra_rec_rooted`) so other designs emit nothing new; the payload
  starts on a word boundary (`intra_agg_payload`).
- A zero delay lowers as a plain `<=` (so it orders with the signal's other NBAs): a
  compile-time zero (`#0`, x/z constant, 9.4.1) is folded; a non-constant delay lowers
  to a `delay == 0` test per leaf (one shared evaluation of the delay) picking plain
  `<=` or the record. The arm site's own zero branch (`rt_intra_now`) is a safety net.
  A non-positive repeat count assigns with no wait (9.4.5): decided in the frontend,
  folded if constant else `count < 1` in the count's **own signedness** (`<= 0` signed,
  `== 0` unsigned; an unsigned variable holding -3 is 4294967293 and waits); x/z counts
  clamp only when KNOWN non-positive; for a decomposing target the test sits at each
  leaf over the one evaluated value (wrapping would re-lower every RHS).

## Event-controlled records

- Records trigger off a **signal edge** instead of the wheel: per-(trigger signal, edge)
  `trig_id` with a growable pending list (a loop can arm many between edges);
  `rt_intra_event_register`/`_fire` decrement `count`, and at zero move the record to
  its target's ready list. The fire hook (`fire_event_trigger`) sits in **both** wake
  paths (`service_wait_queue` for blocking stores, `emit_nba_service` for NBA commits:
  `@(posedge clk)` with `clk <= ~clk` is common); a trigger no one else waits on still
  counts as a waiter. Gated on `trigger_id_` being non-empty.
- A **named event** control (`x <= @e v`, `->> @(e) f`) does not wake through a value
  change: it is keyed by the object (`RT_TRIG_EVENT | slot`, computed at execution from
  the object the variable then names, 15.5.5.1) and counted down by `emit_event_fire`;
  gated by `design_uses_event_triggers_`.
- **Multi-trigger** `@(a or b)`: one trigger list (packed once per statement), one
  register call per event for the same record (`rt_intra_event_register_group`), and
  **first-fire-wins removal that is real, not lazy** (a committed record returns to the
  freelist, so a stale pointer on another list could match a reused record): the record
  tail carries `[intra_trigs x i32]` trigger ids (max list length per signal; none for
  single triggers) and fire removes it from the other lists by pointer identity. The ids
  are filled from `trigger_id_value`, not constants, because dense trigger ids are
  per-INSTANCE while twin instances share code.
- A control on a select or expression of a signal (`@(posedge c[0])`, member, array
  element) is not the signal's own control: `event_signal` synthesizes a net driven by a
  continuous process (`synth_event_net`), changing one step later, so its records release
  in a later moment than `@(c)`/`@(posedge c)` (iverilog 13 agrees). A direct reference,
  hierarchical included, shares the signal's moment.

## Order against plain NBAs

One rule: an update is **created** when a plain `x <= w` or a zero delay executes; when a
`#d` (d > 0) elapses (at the start of that instant, before any process runs, since every
wheel callback of a tick runs before the active drain); when an `@e`/`repeat(n) @e`
event occurs (the n-th occurrence). NBA updates are performed **in creation order**.
Basis: 4.6 b) and 10.4.2 (execution order where clear), and 15.5.1 for `->>`: "creates a
nonblocking assign update event in the time in which the delay control expires or the
event control occurs", the only sentence saying when a timing-controlled NBA is created
(4.9.4/9.4.5 do not; Clotho applies the same reading). Updates created in one **moment**
are performed in statement-execution order (4.6 b; 10.4.2 Examples 4 and 6): a moment is
one wheel tick, one occurrence of an event (one `-> e`, or one value change however many
of the signal's edge controls it satisfies), or one statement's leaves. Order never
reaches across moments.

- **Undecided by the clauses** (`docs/LRM_NOTES.md` note 51), Clotho's answers: (1)
  executed A, plain P, then R (the update's creation): P is created before R, so the
  **update** is last (execution order, 4.6 b, would put P last). (2) A1, A2 where the
  events occur in the opposite order: **update 1 last** (creation, 15.5.1; 10.4.2 would
  put it first), likewise a `#d` and an event update released in one instant. Both follow
  one reading; an earlier barrier-based version gave different answers with and without
  an unrelated write. iverilog applies event updates at the occurrence in the active
  region (agrees on case 2 and when P executes after the occurrence, differs elsewhere);
  Verilator 5.050 orders by source position and lacks `repeat (n) @e`. Neither decides.
- A deferred update is released **synchronously** with its trigger, before the triggering
  process's next statement (4.7 leaves it open; iverilog agrees), so a plain NBA after
  `-> e` is created after the update. A `->> #d e` is created when its delay elapses; the
  NBA region triggers `->> e` events in the order their `->>` ran (pending chain reversed
  by `emit_event_pend_drain`).
- **Mechanism:** a plain NBA to a signal that is also an intra target
  (`intra_nba_sigs_`, `classify_ordered_plain`) additionally tests `rt_intra_total`, then
  `rt_intra_ready_count(idx)`; if a record is already released, the write copies itself as
  a zero-delay record (`emit_intra_nba_ordered` -> `emit_intra_nba_arm` -> `rt_intra_now`),
  re-applying its own positioned value/mask over the released records, so overlapping bits
  land in creation order. The ready list is kept in batches (`intra_ready_push`):
  behind every earlier batch, `seq` order within; `rt_intra_moment` closes a batch (called
  once per occurrence before the first bucket in both wake paths via
  `emit_release_moment`, and by `emit_event_fire`; the wheel never calls it, so a tick is
  one batch). The probe and copy use the list id of the member the statement names (the
  representative's through a virtual interface handle). A signal with no timed NBA, and a
  design with no `<= @`, compile to what they did before; a plain NBA of a very wide
  runtime-offset select to such a signal is refused like the timed forms.

## What is refused

- Permanent by the LRM: a queue / dynamic array / associative array **element** (6.21:
  elements of dynamically sized arrays shall not be written with nonblocking, continuous
  or procedural continuous assignments; slang enforces it first, Clotho's guard is
  defence in depth, a legality refusal not a TODO) and an automatic variable (10.4.2).
  A **class property** is legal (6.21 bars only continuous assignment) but plain NBA does
  not lower it either: tracked as the class-property NBA gap, and the intra path gets it
  free afterward.
- **Not yet**, each fails loud:
  - `string` target and whole container target (`s <= #5 t`, `q <= #2 r`), and an
    aggregate with a container member (**R-d**, the owned-handle record class): plain NBA
    stages one owned copy per signal (one pending value), but an intra site can have N in
    flight, each with its own staged copy, so the record gains an `{ptr owned}` tail:
    arm deep-copies, commit moves, level-only wake. The real work is the lifecycle, since
    all existing records are POD and dropping an owned one leaks: three drop paths must
    free it (a descheduled inertial record via the `epoch` stamp, `$finish` with records
    armed, `rt_run_init`'s pool reset).
  - An `iff` qualifier on an event trigger (**R-c**): 9.4.2.3 makes `iff` part of the
    event, so the guard must be evaluated **at fire time** and only enabled occurrences
    count down for `repeat(N) @(e iff c)`. `emit_guarded_body` wrapping the body is
    wrong (a disabled edge would still decrement; a record has no body). Design: one
    `i1 <site>.guard(ptr state)` per `iff` site, its address in the record (gated on any
    such site), called by `rt_intra_event_fire` before decrementing. Cheap because slang
    forbids automatic variables in an NBA's timing control
    (`diag::AutoFromNonBlockingTiming`), so the guard reads only static/design state.
  - A conditional RHS over a whole unpacked aggregate, an indexed array-slice target, a
    string/container operand of a streaming target, a write to a `force` target (also as a
    concatenation operand), and a runtime-offset select of a very wide vector (the last:
    a heap-side payload; shared with whole-aggregate cost, below).
  - **Blocking** form: an assignment-pattern lvalue, a whole unpacked aggregate and a
    string/array target. The string and array store paths evaluate the LHS *before* the
    RHS, so hoisting the RHS across the suspend reorders two evaluations 9.4.5 pins the
    other way; the fix is a lowering discipline (evaluate and spill LHS address and RHS
    before the suspend), not a record.
- **Not yet:** a single-memcpy deferred record with a heap-side payload. A decomposing
  target arms one record per leaf (`mem <= #5 other` over 1024 elements arms 1024
  timers), but widening the record to a whole object would put a 1024-element image in
  every freelist entry; the heap-side payload is also a plain-NBA optimization that
  would subsume the `wide_dyn` refusal. Decompose first, correctly.

## Tests

Pinned against iverilog: an N-deep delay line, the region-ordering counter-example,
sampling at `t` not `t+d`, multiple updates in one instant (last writer wins), zero and
dynamic delays, `repeat(N)`, an NBA-driven trigger, unbounded pending, same-edge ordering,
`{a, a[0]} <= #5 x` matching plain NBA, a whole struct/array with the RHS mutated during
the delay, `x <= @(posedge a or posedge b) y` (first wins, the other trigger does not
commit again), and negative/real repeat counts landing in the current NBA region. Not
expressible against iverilog (derived from the clauses): the vif-member target (two
instances, the first untouched), `iff` countdown (a body-wrapping implementation gets it
wrong), and drop-path leak checks under the leak assertions.
