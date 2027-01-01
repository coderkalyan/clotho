# Intra-assignment timing (LRM 9.4.5)

The maintainer's decisions for `lhs <op> <timing> rhs`, `<op>` being `=` or `<=` and
`<timing>` a delay (`#d`), event (`@e`) or repeat-event (`repeat(N) @e`). They are
normative; code that disagrees is drift unless the decision changes first. The RHS is sampled
in the active region when the statement executes, and so is any LHS index, class handle or
virtual-interface reference of a `<=` (10.4.2); those of a `=` are evaluated when the store
happens (10.4.1). What differs is what happens to the process and when the store lands. 9.4.5 is fully specified and region ordering is 4.4.2, so iverilog 13 is the
oracle for every shape it can express.

## Split

- **Blocking (`=`):** a statement reorder: sample the RHS now, suspend on the existing
  `Delay`/`Wait`, then evaluate the target's indexes and store (10.4.1; `lower_blocking_intra`,
  `lower/Assign.cpp`). A scalar sample is an SSA value that CoroSplit spills into the process
  frame. A string, container or aggregate is held in a temporary, which the blocking-assignment
  code fills, so every source a plain `=` takes works; a stream target copies the parts of its
  source that it would otherwise read in place (`hold_stream_parts`). A non-positive repeat
  count waits zero times (signed `Lt` bound).
- **Nonblocking (`<=`):** the process does not block; the update lands as a nonblocking
  update at `t + d` or at the event, and the statement returns. Implemented as a record of
  the log of updates that waits for its release (a `write` that waits for a delay or an event,
  `wait_record` in `ir/llvm/Stores.cpp`, `rt_nba_wait` in `runtime/Runtime.h`). A whole scalar
  (integral or real, a bit/part-select, an unpacked-array element, a struct field) is one
  record. Every other target takes the walk a plain `<=` takes and arms one record per leaf
  over **one** RHS sample and **one** delay/count evaluation (9.4.5); a nullable
  `const IntraNbTiming*` threads that walk, so ordinary assignments pay a null test, not an
  indirect call. A string or a queue, dynamic array or associative array is one leaf.

## Records that own memory

- A record of a string or a container owns a copy of the value, made when the statement
  executes. It is the record a plain `<=` of one fills (`fill_owned`), and performing it moves
  the value into the target, so supersession frees nothing twice.
- Its kind says where the value is and which element descriptor describes it
  (`rt_nba_kind::ops`, `offset`). The runtime destroys the value of an update that is never
  performed: one that waits for event objects the collector finds unreachable, and, at the end
  of the run, everything still in the log or waiting. A `disable` cancels no update (9.6.2), and
  no `force` can hold a string or a container (10.6.2), so there is no other way to drop one.
- A source that is not a variable or element of the target's type is first a temporary, built as
  a blocking assignment builds it (`lower_container_nba`), and so is a string or container operand
  of a streaming target. The record takes the elements of a container temporary
  (a `write` that moves it, `WriteSource::MoveContainer`).
- A container of handles in a waiting record is walked by the collector, like one in the log.

## Commit in the NBA region

- **Sample at `t`, commit in the NBA region of `t+d`**, after that instant's active
  region, never when the wheel timer fires. Counter-example: `always @(posedge clk) x = a;`
  with `initial begin a = 1; a <= #5 0; end` and a posedge at `t+5` must give `x == 1`
  (active runs first, then the NBA region applies `a <= 0`); a wheel-fire-time commit
  would give 0.
- **N updates in flight** (a pipeline `a <= #5 b` every cycle), each with its own
  sampled value, so a record each, not a shadow slot.
- **One record, filled once.** The statement fills the record a plain assignment would add
  to the log (`fill_bits`), with the target's address, the instance a handle named, the
  value and, for a write of some bits, the mask. It lies in a block of its own behind a
  header (`NbaWaiting`, `runtime/Scheduler.cpp`) until the wheel or a trigger releases it.
  The release adds it to the log, and the NBA region performs it by the code that performs
  plain records, so waking, edges, forces and dumps have one implementation. Blocks are
  reused by size, so a steady pipeline allocates nothing.
- An out-of-range variable index makes no record (7.4.5, 11.5.1).
- A record that holds a class or event handle is a root of the collector while it waits
  (`rt_nba_kind::roots`).
- A zero delay is a plain `<=` (so it orders with the signal's other NBAs): a compile-time
  zero (`#0`, x/z constant, 9.4.1) is folded to one, and a record whose delay is zero at run
  time joins the log at once (`rt_nba_after`). A repeat count that is not positive assigns
  with no wait (9.4.5): folded if constant, else the count is made 0 in its **own
  signedness** (an unsigned variable holding -3 is 4294967293 and waits), as is one with an
  x or z bit, and the record joins the log at once (`rt_nba_on`).
- A decomposing target arms one record per leaf (`mem <= #5 other` over 1024 elements arms
  1024 timers).

## Event-controlled records

- A record waits on the list of a **trigger**: an edge of a variable, or an event object.
  `rt_nba_trigger` counts down the records of its list and releases those that reach zero.
  Every path that wakes the waiters of a change fires the triggers of its edges
  (`fire_event_trigger`), also when no process waits (`DesignFacts::releasing_edges`).
- A **named event** control (`x <= @e v`, `->> @(e) f`) does not wake through a value
  change: its trigger is the object (`RT_TRIG_EVENT | id`, computed at execution from
  the object the variable then names, 15.5.5.1), fired by `emit_event_fire`. A record that
  waits for events alone is dropped once the collector finds none of them reachable.
- **Several events** `@(a or b)`: the record is on the list of each, and the release takes it
  off the others, since its block is used again.
- A control on a select or expression of a signal (`@(posedge c[0])`, member, array
  element) is not the signal's own control: `event_signal` synthesizes a net driven by a
  continuous process (`synth_event_net`). It is evaluated at each change of an operand,
  also between two updates of one NBA pass, so its records are released in the operand's
  moment (note 51).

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
  `-> e` is created after the update.
- **Mechanism:** everything whose place can be seen is in the log, which is performed front
  to back: plain updates, released ones and the events of `->>`. The updates of one moment
  are one record of the log, a batch, sorted by the order of their statements when it is
  performed (`nba_release`, `perform_batch`). A tick of the wheel starts a moment, and so
  does each change or trigger that can release something (`rt_nba_moment`). An update that
  a pass releases belongs to the next pass, after the processes the pass wakes (4.5).
  Updates in the shadow are performed ahead of the log, so a variable whose changes can
  release something never uses it (`NbaPlan`).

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
