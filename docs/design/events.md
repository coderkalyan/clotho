# Events, semaphores and mailboxes

A SystemVerilog `event` looks like a variable but behaves like an object. `-> e`
triggers it, `@(e)` waits for the next trigger, and `e.triggered` asks whether it
fired in the current time step. An event variable is also a *handle*: `a = b`
makes two variables refer to one event (LRM 15.5.5 calls this merging), `a = null`
detaches one, and events can sit in arrays, queues, structs, class properties and
subroutine arguments like any other value. This document explains how Clotho
models that, and how the two other synchronization primitives of LRM 15,
semaphores and mailboxes, build on the same pieces.

## The model: an event is a collected object

Clotho represents every event as a small object on the garbage-collected heap
(`rt_event` in `src/runtime/Runtime.h`), and every event *variable* as a 64-bit
word holding that object's address, with 0 for `null`. The object carries the
time of its last trigger, the list of processes waiting on it, and some
bookkeeping for nonblocking triggers and waveform dumping.

This one choice does most of the work. Because the variable is just a word:

- `a = b` copies the word, so both variables refer to the same object and a trigger
  through either wakes waiters on both. That is exactly what merging means.
- `a = null` stores 0, and `a == b` compares addresses.
- An event inside an array, queue, struct or class, or passed as an argument,
  needs nothing event-specific: the storage model already moves 64-bit words
  around, and the collector already traces object handles (class and event
  handles share one predicate, `types::is_object_handle`).

The object outlives any one variable. A process waiting on `e` keeps the object
alive even if `e` is reassigned while it waits, so the wake still arrives.
Lifetime is the collector's problem, not the event code's: there is no reference
count and no generation number to check.

## Triggering and waiting

Each object holds an intrusive, doubly-linked list of waiter nodes. A process
that blocks on `@(e)` links a node that lives in its own coroutine frame, and
unlinks it when it resumes or is disabled. Because each node lives with its
waiter, the list has no capacity to overflow, and linking or unlinking is a few
stores.

`always @(e)` gets a faster path when it can. Clotho treats an always block's
leading event control as a sensitivity list: for signals it subscribes the
block once, before time 0, instead of re-arming the wait on every iteration.
Events get the same treatment, with a permanent node from a per-design array
linked once onto the object. That is only correct while `e` refers to the same
object for the whole run, because a permanent node cannot follow a
reassignment. So the frontend scans the whole design for anything that could
retarget an event variable (an assignment to one, or an `output`, `inout` or
`ref` event argument). If it finds one, every `@(e)` stays in the process body
and re-reads the handle on each pass, as the LRM requires.

`-> e` stamps the object with the current time and walks the list, scheduling
each waiter that is not already scheduled. A waiter unlinks itself when it runs,
so `@(a or b)` needs no cleanup when only `a` fires: the node on `b`'s list goes
away when the process resumes. `e.triggered` is the comparison "last trigger
time == now". Simulation time does not change within a time step, so the answer
stays true until the step ends, as LRM 15.5.3 requires, with nothing to reset.

This gives the classic race its LRM behaviour for free. A `-> e` that runs
before another process reaches `@(e)` is missed, because the waiter was not on
the list yet. `wait(e.triggered)` in the same position falls through, because
the stamp is already "now".

A null handle never crashes. `-> null` is a no-op (LRM 15.5.5). A wait or
`.triggered` on `null` reads a design-wide placeholder object that never fires,
so those paths need no branch.

## Nonblocking triggers

`->> e` defers the trigger to the NBA region (LRM 15.5.1). The object is marked
pending and linked onto a pending chain; the NBA region walks that chain after
committing nonblocking assignments and fires each event in the order the `->>`
statements executed (LRM 4.6). A process woken by `-> e` sees values from
before the NBA commit, one woken by `->> e` sees them after.

`->> #d e` puts a timer on the wheel that carries the handle, and fires the
event in the NBA region of the slot where the delay expires. A delay that turns
out to be zero never reaches the wheel: it is the same as `->> e`.
`->> @(x) e` and `->> repeat(n) @(x) e` register a one-shot subscription on the
edge of `x`, counting down `n` occurrences, that triggers `e` when it matures.
No process hosts any of these waits; the triggering process carries on.

## Where the work is done

Triggering and waiting are emitted into the generated code
(`src/ir/llvm/Events.cpp`). The C runtime only allocates event objects and keeps
the records that outlive a process: the pending chain, timers and
subscriptions, and the dump registration. Generated code is already callable
from the runtime, because the timing wheel calls back into it when a timer
expires, so the runtime never needs a "schedule this process" entry point of its
own.

The frontend turns every form of event reference (a name, a hierarchical path,
an array element, a struct or class member, any nesting of these) into a handle
value, and trigger, wait and `.triggered` all take that value. Event ports are
the one place that is not a copy: a child's event port is collapsed onto the
parent's signal, so `-> e` in the child and `@(e)` in the parent refer to the same
object (LRM 15.5.5).

## Semaphores and mailboxes

`semaphore` and `mailbox #(T)` (LRM 15.3, 15.4) are built-in classes, and
Clotho makes them ordinary collected class objects with a body the compiler
defines itself, as it does for `process`. A semaphore holds its key count and
one queue of waiting processes. A mailbox holds its bound (0 for unbounded),
its messages in an ordinary unbounded queue of `T`, and three waiter queues:
`get`, `put` and `peek`. Every method expands into ordinary code over that
body: the test "are there enough keys" or "is there a message" is a plain
comparison, and only parking and waking are special.

The waiter queues work like an event's waiter list, with nodes in the waiting
processes' frames, but they are first-in, first-out, because LRM 15.3.3
requires waiters to be served in arrival order. A node joins at the tail and
stays linked until its request is satisfied. When the head is woken but its
condition is still not met (the keys it needs are not there yet), it keeps its
place instead of re-joining at the back.

The rules that follow from the LRM:

- **The head blocks everyone behind it.** A `get(3)` waiting for three keys
  blocks a later `get(1)` even when one key is available (LRM 15.3.3). A `put`
  adds its keys and wakes only the head, which re-tests and either takes them or
  keeps waiting.
- **`try_get`, `try_put` and `try_peek` never wait,** so they ignore the queue:
  they succeed whenever the resource is there, even if a blocked `get` is ahead
  of them. A process spinning on `try_get` can starve a blocked `get`, which the
  LRM allows.
- **`peek` is not queued behind `get`.** It consumes nothing, so it proceeds
  whenever a message is present, whatever is waiting to `get` it; that is the
  only reading under which LRM 15.4.7 and 15.4.5 are both true. A `put` wakes
  every waiting `peek` before the head `get`, so the peekers see the message the
  receiver is about to take.
- **A suspended head stalls its queue,** and a suspended waiter does not consume:
  the resource test runs after the check for suspension (LRM 9.7).
- **A killed waiter leaves the queue, and the queue recovers.** The LRM does not
  say what happens, but a stalled queue would be worse. A killed head unlinks
  itself and wakes the next waiter on its way out.

A bounded mailbox stores its messages in an unbounded queue and tests the bound
in the generated code. A bounded queue type would be wrong here: on overflow it
drops an element from the other end, which would lose a message instead of
blocking the sender.

## Things that are easy to get wrong

- **A trigger is a side effect, not a value change.** Event operations keep a
  process out of comb fusion and thunk elision: a trigger wakes other processes
  without changing any value those optimizations track, and `.triggered` reads
  state outside the value model.
- **Wake-list iteration reads `next` before waking a node**, because the woken
  process unlinks its own node. Keep that order even though the waker currently
  finishes first.
- **The NBA-region drain uses its own wheel pointer.** The process-body wheel
  value is stale there, so the shared fire routine takes the wheel as an
  argument.
- **The runtime's own records are collector roots.** The collector finds live
  objects by tracing from its roots, the references it knows are in use, so the
  pending chain, `->> #d` timers, `->> @(x)` subscriptions and the dump have to
  be among them, or an event only they refer to would be collected. A record that
  waits on an event as its control (`->> @(c) e`, `x <= @(c) v`) is the
  opposite case: it is released once `c` becomes unreachable, since nothing can
  trigger it any more.
- **Waveforms follow the object, not the variable.** An event dumps as a bare
  pulse per trigger. At `$dumpvars` the dump attaches to the object the variable
  refers to then, so reassigning the variable later does not move the trace.
- **A semaphore or mailbox waiter must not re-join the queue on a spurious
  wake.** Re-linking at the tail on each unsatisfied re-test would turn the
  first-in, first-out order into something closer to last-in, first-out, and
  only a test with three or more waiters notices.

## Designs that were not taken

- **A 1-bit wire that toggles on each trigger.** It is the obvious encoding in
  a signal-based simulator, but it has no identity, so it cannot express
  merging or `null`, and `.triggered` would still need a timestamp.
- **Per-(signal, edge) wait buckets for plain events plus a separate path for
  handles.** Faster for the static case, but two event engines to keep in
  agreement. One object-based path covers both.
- **A fixed pool of events indexed by number.** Same waiter cost, but it
  cannot express automatic events created inside a loop.
- **Handles as `{slot, generation}` into a runtime table, or reference
  counting.** Both add a second lifetime discipline next to the collector's,
  with bookkeeping on every copy. The collector already manages class objects,
  so events reuse it.
- **A ticket pair for semaphore order** (a "next ticket" and a "now serving"
  counter). A killed ticket holder never advances "now serving" and strands
  every later waiter, and the abort path has no hook to repair it. A linked
  queue repairs itself because the aborting process unlinks its own node.
- **An event as a semaphore's or mailbox's waiter list.** An event wakes its
  waiters in no particular order and each unlinks on resume, so it cannot hold
  arrival order.
- **Writing semaphore and mailbox in SystemVerilog**, as Verilator does. It
  would need `wait` on a class property to keep a FIFO of waiters, which is a
  larger change in a hotter path than two dedicated wait operations.
