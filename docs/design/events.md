# Events

A SystemVerilog `event` looks like a variable but behaves like an object. `-> e`
triggers it, `@(e)` waits for the next trigger, and `e.triggered` asks whether it
fired in the current time step. An event variable is also a *handle*: `a = b`
makes two variables refer to one event (LRM 15.5.5 calls this merging), `a = null`
detaches one, and events can sit in arrays, queues, structs, class properties and
subroutine arguments like any other value. This document explains how Clotho
models that, and what to keep in mind when changing it.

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
