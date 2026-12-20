# Combinational logic

Most of an RTL design is combinational: `assign` statements and `always @*` or
`always_comb` blocks that recompute a value whenever an input changes. In an
event-driven simulator each of them is a process, and every change of an input
costs an *activation*: the store that changed the input checks for an edge and
finds the waiting process, the process is pushed onto a ready ring, the
scheduler pops it and calls it, and its body reloads its inputs. For a small
piece of logic that round trip costs more than the logic itself.

Clotho reduces that cost in two ways. It removes processes it can prove do not
need to exist, and it runs the remaining combinational processes of an instance
as one function in dependency order, so that one activation does the work of
many. A third transformation stops computing values on the paths where nothing
reads them. All of them must be invisible: a design simulates exactly as the LRM
allows, only faster.

The transformations work on a *unit*, the code shared by every instance of a
module (`modular-compilation.md`). A decision is never made from one instance:
anything that differs between instances enters as a fact combined over all of
them, so every instance of a unit gets the same code.

They also only apply to `clotho build` and `clotho run`. `--as-written` (used by
the debugger, `lint` and `synth`) keeps every declared signal and process as the
source wrote it, and a design that dumps waveforms keeps every signal, since the
dump reads them all.

## Removing processes

Three passes run on each unit before code generation.

- **Copy aliasing** (`src/ir/CopyAlias.cpp`). A continuous assignment that
  copies one whole signal into another of the same packed type, and is the
  target's only writer, becomes a storage alias: both names refer to one slot and
  there is no process. This is exact because the copy holds from time zero (LRM
  10.3.2), in an order LRM 4.7 allows. A delay, a strength, a conversion, an
  `always_comb` (LRM 9.2.2.2) or a program's continuous assignment (LRM 24.3.1)
  each makes the copy observable, so none of them is aliased, and neither is a
  port.
- **Unread processes** (`src/ir/UnreadProcesses.cpp`). A process whose only
  effect is storing into signals that nothing reads is deleted, and those
  signals get no storage. LLVM cannot do this itself: signal storage escapes into
  the runtime and into other units. A cycle of such processes that wake each
  other stays, since through a nonblocking assignment it keeps its time step from
  ending (LRM 4.5). Deleting a process shifts the index later processes draw
  their random seeds from, which LRM 18.14 allows.
- **Self-waits** (`src/ir/SelfWaits.cpp`). An `always` block's event control
  drops variables that only the block's own blocking assignments write (LRM
  9.4.2).

## Running combinational processes as one function

Comb fusion runs every eligible combinational process of an instance as one
function, the members in producer-before-consumer order. An activation of the
group runs every member, so a change at the group's inputs settles through the
whole group in one pass instead of one activation per process.

**Why this is allowed.** A member now also runs when its own inputs did not
change. That cannot be observed when the member

- is a pure function of what it reads: no output, file access, `$random`,
  `$time`, task call or string allocation (a whitelist of IR operations, so a new
  operation is ineligible until someone adds it);
- reads nothing outside its sensitivity list (`always @(a) c = b;` must not
  sample `b` when only `b` changed);
- stores each signal at most once per run;
- and every store wakes readers only on an actual change.

Such a member, run with unchanged inputs, stores the values its signals already
hold, so nothing is woken and nothing downstream can tell. Running the members in
dependency order also collapses delta cycles: where unfused processes might
evaluate a point where two paths of different length meet twice in one time
step, the group evaluates it once with its final inputs. That is one of the
orders LRM 4.7 allows for events in the same region, and processes outside the
group still see exactly one change per real change.

**Gated members.** A member that may store one signal twice in a run (`y = 0;
if (c) y = 1;`, an accumulator, any store inside a loop) breaks the third rule: a
run can change a value and change it back, and each change is an event (LRM 4.3)
that wakes observers. Such a member is *gated*: it runs only when one of its own
inputs had an event since the group last ran. Each gated member holds one bit of
the group's wake word, set by stores from outside the group and by earlier
members' stores that changed a value it reads. Gating is decided from the body
alone, coarsely (two stores to one signal, or any loop): gating a member that did
not need it costs a test, never a wrong value. A group has 31 such bits, and a
gated member past the 31st runs on its own, as it would unfused.

**What stays out.** Processes on a combinational loop keep re-waking each other
until the loop settles, so members of a strongly connected component of the
wake graph are not fused. Neither are edge-sensitive processes, impure bodies,
processes whose explicit sensitivity list is narrower than what they read,
nonblocking writers, bodies that call functions (purity is not analysed across
calls), and writers of strings or unpacked arrays.

**Grouping.** Each eligible process is keyed by the set of the instance's
combinational inputs it depends on, following dependencies back through other
candidates and stopping at registers. Processes with the same key form one group.
That keeps logic behind a child instance's output apart from the logic feeding
the child, so the scheduler runs the child between the two groups instead of
running the whole instance twice. Members of a group must also agree on whether
they start at time zero, which region they belong to (a program's continuous
assignment runs in the Reactive region), and whether they compile to a plain
function. Within a group, members run in order of their depth in the unit's wake
graph.

**Consequences of one wake word.** The group holds its wake word for the whole
activation, so a store by one member cannot re-queue the group; the re-run that
would cause is the work the dependency order already did. For the same reason the
group does not subscribe to signals only its own members write. The order must
be a real topological order in every instance, so the wake graph may
over-approximate edges, which only costs fusion, but must never miss one. The
graph works at whole-signal granularity, so two processes writing disjoint bits
of one vector look like a loop and stay unfused.

**Local nets.** A net that only one group touches, written once at the top of
one member before anything reads it, needs no storage in the instance: it lives
in a local variable of the group's function instead of the instance's state.

**The cost accepted.** An activation runs every member, so a change that affects
one branch of a wide group re-runs the untouched branches as well. They store
nothing new, but they do run.

A group's body is a long straight line of loads and stores of instance state, so
the optimization pipeline runs redundant-load elimination with raised limits, and
marks loads of the instance record invariant and accesses to the group's own
state as not aliasing others.

## Computing values only where they are read

A combinational process may compute a value that its readers need only on some
paths: one arm of a `case`, the right side of `&&`, the chosen side of a `?:`.
For a value built by a loop (a population count, a carry-less multiply) that is
most of the process's cost. *Eager-value sinking* (`sink_eager`,
`src/ir/EagerAnalysis.cpp`) wraps such a process in the condition under which
some reader needs its result.

**Which values qualify.** A candidate is a signal internal to the unit, written
by exactly one combinational process and not seen from outside (no port, no
function, no other unit, no monitor). Each read of it is needed under a *guard*:
the paths of the reading process on which its value reaches a store, a branch or
an effect. Conditions are three-valued, because an unknown condition behaves
differently in each construct: an `if` takes its `else` side (LRM 12.4), while
`?:` evaluates both arms (LRM 11.4.11), so an arm of `?:` is needed unless the
condition is definitely the other value. Guards that cover every value of every
condition become "always". A process's own results are needed as strongly as the
strongest need among the values it writes, so a chain of values follows the
guard of its last reader.

**The transformation.** The process gets a copy of the tests its readers'
guards pass through and runs its body only when they hold. Only tests that can be
copied exactly qualify (constants, loads of whole signals, pure operators), and
any literal that cannot be expressed is dropped, which can only make the process
run more often. The process now waits on the signals its condition reads, so it
runs when a guard changes. A reader that runs before the process has caught up
reads the old value and runs again when the new one arrives, as with any chain
of combinational processes (LRM 4.7).

**The first activation.** An `always @*` does not run at time zero (only
`always_comb` does, LRM 9.2.2.2), so a reader may depend on a change of this
very value to start at all. Each such reader sets a flag the first time it runs,
and the process stays unconditionally open until all of them have run. It reads
the flags without waiting on them, so they add no edges to the wake graph.

A process is left alone when a reader could sample the value while its guard
does not hold (an edge-triggered or impure reader), when a test cannot be copied,
or when the condition would read a signal the process itself, or anything
downstream of it, writes, which would add a loop the design does not have.

`--stat=eager` prints, per unit, each candidate with its classification
(conditional, always, unread) and the size of the process that computes it.

## Designs that were not taken

- **Re-deriving edges at the start of a region**, by sampling each signal's
  previous value instead of classifying the edge at every store. A process that
  writes `clk = 1; clk = 0;` within one time step raises a real posedge that a
  flop must see; a sample taken at region entry sees 0 and 0 and misses it. Edges
  are classified at the store.
- **Committing a scalar nonblocking assignment inside the writer's own
  activation** instead of staging it for the NBA region. It needs a proof that
  nothing observes the staged value, which is a read closure over the whole
  design, and a `$finish` in the middle of a time step leaves staged updates
  uncommitted, which an early commit would already have applied.
