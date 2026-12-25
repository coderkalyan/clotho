# Processes

A SystemVerilog design is a set of concurrent processes, or threads. The
obvious ones are the procedures: `initial`, `always`, `final`. A `fork` creates
more of them at run time, as children of the process that executed it, and the
built-in `process` class (LRM 9.7) lets code reflect on a process: ask for its
status, wait for it, kill it, or suspend and resume it. `disable` (LRM 9.6.2)
ends whatever is executing a named block or task, `disable fork` acts on all of a
process's descendants, and `wait fork` on its immediate children.

It helps to keep two things apart: a *process* is a thread of execution, and a
*body* is a piece of code that a thread runs. A procedure's body, each branch of
a `fork`, and each task are bodies. A task is not a process of its own: calling
one runs its body in the caller's thread, so `process::self()` inside a task
refers to the caller.

This document explains how Clotho represents a running process, how threads are
created and destroyed, and why ending a thread from outside is the hard part.

## A thread is a stack of coroutine frames

Clotho compiles every body that can block to an LLVM coroutine: procedure
bodies, fork branches and task bodies alike. One activation of a body is one
coroutine frame. Blocking (`#d`, `@(...)`, `wait`, a join) suspends that frame,
and the scheduler later resumes it by pushing its handle onto one of its region
rings. A thread is therefore a stack of frames: the body it started with at the
bottom, a frame for each task it has called and not returned from, and the
innermost one, the one actually suspended, on top. Functions never block, so
they run on the ordinary stack and add no frame.

Each suspended frame has a *scheduled flag*: set while it is queued or running,
clear while it is parked. A wake pushes the handle only if the flag is clear, so
a thread woken twice in one step runs once.

A simple `always` block may not be a coroutine at all: the backend can compile
it to a plain function (a *thunk*) that runs to completion on each wake. A body
that something could kill or disable from outside, or that asks for its own
`process` handle, is kept a real coroutine, because those operations need a
frame to act on.

## Creating threads: fork

A forked child is compiled like a task whose continuation is a join barrier
instead of a return to the caller. The parent shares one small *join record*
with its children: a count of live children, and the count at which the parent
is due, 0 for `join` (every child done) and one less than the number of children
for `join_any` (the first one done). `join_none` never waits. Because the count
only goes down, "count equals the due value" is true exactly once, so there is
no separate flag to claim.

How the children start depends on the join kind, and the reason is observable
ordering. `join` runs each child immediately until it first blocks: the parent
is about to block on all of them anyway. `join_none` only queues its children,
because LRM 9.3.2 says they start when the parent next blocks; running one at
the fork would reverse observable order. `join_any` runs
children until one finishes and queues the rest, since running them all first
would make it behave like `join` for children that never block.

**Captured variables.** A child can read and write the automatic variables of
the code that forked it, and LRM 9.3.2 says each reference refers to the one
variable, not a copy: `for (int j = 0; j < 4; j++) fork $display(j); join_none`
prints `4 4 4 4`. A `join_none` child can also outlive the frame that declared
the variable, so the child cannot hold a pointer into the parent's frame. Clotho
puts every captured variable in a small garbage-collected box, created where the
variable is declared, and passes the child a handle to the box. The box lives as
long as anyone can reach it. A fork in a process body captures nothing, since
the variables it can see are module signals, so the common testbench idiom pays
nothing for this.

The join record has two forms. A `join` parent never returns before its children
finish, so its record can live in the parent's own frame and be reused by every
fork in that body. `join_any` and `join_none` children can outlive the parent's
wait, so each such fork gets a reference-counted heap record that the last side
to finish frees. In a design that can kill processes, every fork uses the heap
form, because a kill can end the parent while its children still hold the
record.

A function may fork too, but only `join_none` (LRM 13.4.4); the children belong
to the calling process and start when it next blocks. LRM 13.4.4 also limits who
may call a function that forks, or schedules an event by `<=`, `->>` or a
clocking drive (not a static initializer, a continuous assignment, a `final`
block or `$strobe`/`$monitor`); a DPI export may not fork.

One pass over the design's call graph after lowering (`check_schedules`,
`ir/Schedules.cpp`) judges the calls such a thread makes. A call is certain to
schedule when it runs however its body runs, and so does a scheduling statement
in every function it can enter. "However its body runs" is read off the top-level
statements, in order, up to the first that can leave the body or end the run; an
`if`, a `case`, a loop or a `?:` operand is never part of it. A certain call is a
compile-time error. Any other that may reach a scheduling statement is accepted
and checked as it runs: around each call, the forbidden body names its thread in
the wheel (`rt_caller_swap`), and each statement it may reach tests the name
before it schedules anything (`rt_schedule_check`). Functions do not suspend, so
one name for the running thread is enough; an event net, which runs inside
another thread's write, takes the name off while it does. Only the bodies the
call graph links this way carry either instruction. Lowering states on each
process what thread it is (`Process::caller_kind`), and `ir/Schedules.h` says
which statements and which threads the two errors are about.

## Bounding the scheduler's buffers

The region rings are fixed-size buffers. Without `fork`, each process has at
most one queued entry, so the process count bounds every ring. `fork` is the
only thing that adds entries, so the ring size is the process count plus the
largest number of fork children that can be live at once. The backend works
that out from the call graph: a task forked from two call sites has two
activations, so the forks inside it count twice, and so on to a fixpoint. Where
no static bound exists (recursion into a forking task, a virtual call, a
`join_any` or `join_none` that can repeat), it uses a ceiling of 1024. Every push
onto a fixed buffer checks the bound first and ends the run with a located fatal
naming the buffer, rather than corrupting memory. A design that never forks or
disables remotely skips the check, which is not free on a design that wakes
processes often.

## Naming a thread: the `process` class

A `process` object is a garbage-collected class object, but the state that
describes the thread lives in a separate native *control block* (`rt_proc` in
`src/runtime/Runtime.h`), which the object points to. The control block holds
the LRM state and flags in one word, the thread's place in the process tree,
its stack of parked activations, its `await` waiters and its random-number
state. Keeping this out of the collected heap means the collector never traces
the process tree or the scheduler's bookkeeping. The object is created the
first time `self()` is called for that thread, and `self()` returns the same
object every time, so `==` on two handles is plain identity.

Control blocks for the design's static processes sit in module state at fixed
addresses. Fork children take theirs from a runtime pool that grows in chunks
that never move, so a parked thread's block address stays valid.

The current thread travels as a hidden argument through every function and task
call, rather than as a global "current process" pointer. A global would have to
be stored at every resume point, and one missed store gives a silently wrong
identity.

**The process tree.** A fork child links itself under the thread that forked it.
`kill` and `disable fork` walk the whole subtree, finished threads included (LRM
9.6.3, 9.7). `wait fork` waits for the immediate children only (LRM 9.6.1), so
each block counts the children it forked that have not completed.

A finished thread's block leaves the tree when it has no children. While it has
some and a `process` object names it, it stays, because `kill` on that handle
must end them. When no object names it, nothing can refer to it, and its
children move up to its parent, marked as not counted there. A chain of threads
that each fork the next and end therefore does not hold a block per ended
thread. The blocks of the design's static processes are never freed and keep
their children.

**Waiting for a thread.** `await` links a node in the waiting frame into the
target's waiter list. `wait fork` has one possible waiter, the thread itself,
and uses its own field. Whoever completes takes the nodes off and wakes them; a
woken waiter whose node is off the list is done and does not read the target's
block again, which by then may belong to another thread.

## Ending a thread from outside

`kill`, `disable` and `disable fork` all have to stop threads that are not
running: parked on a delay, an event, a join, or queued to run later. The tempting
implementation, destroying the target's coroutine from outside, does not work.
A queued handle may already sit in a ring, and destroying its frame leaves a
pointer to freed memory there. The thread may be several frames deep in tasks
that hold heap allocations of their own. And JIT-compiled code carries no unwind
tables, so there is no stack unwinding to lean on.

So abort is cooperative. The killer *marks* each target and wakes it once. The
target resumes, and right after every point where it can park it tests its mark
(one load and a masked compare). If marked, it leaves through its ordinary exit:
a task frame runs its normal epilogue, skipping the copy-out of `output`
arguments, which LRM 9.6.2 leaves unspecified for a disabled task. That releases
what the frame owns and resumes whatever is below it in the stack, which then
tests its own mark and leaves in turn.

**Waking exactly once** is the subtle part. A forced wake does not cancel the
park it interrupts: the wheel timer, the queued `#0` entry or the wait-list
entry is still there, and would later resume the coroutine at some unrelated
suspension point. Two mechanisms prevent the double wake.
- For an event or wait-list park, the scheduled flag is the token: the forced
  wake sets it, so the original wake finds it set and pushes nothing.
- For a `#d` park the flag cannot serve, because a running process holds its own
  flag set mid-body so that its sensitivity cannot re-wake it. Instead, in
  designs that can kill or disable, each delay allocates a fresh record with a
  claim word. Whoever claims it first wakes the thread, and the late side only
  frees the record.

A killed thread's flag stays set forever, so no stale wait-list entry can wake
it after its frame is gone.

**A thread can also be marked while it runs**, by a `kill` it executes itself or
that one of the functions, tasks or fork children it runs inline executes. So
after a `kill`, and after a call that can reach a `kill` or `$exit` (a fact of
the call graph; a virtual call can reach any override, and a DPI import any
export), the body tests its mark and leaves. A function has the same exit for
this as for `$finish`: its teardown, without the copy-out. Where a fork child can
kill, all the children are created before any runs, so the walk marks the ones
that have not started. A function called from code that no thread runs (a
continuous assignment) is passed no control block and tests that first. A DPI
export runs in the thread that called the import, whose control block the import
call saves for it (LRM 35.8), and so does a `$exit` there end that thread's
program. A process that reaches `process::self` or `disable fork` through a call
is a coroutine.

An `expect` parks on a waiter list like `await`'s. A thread that leaves it by
abort takes itself off, and the monitor runs an action block only while the list
is not empty.

**`kill` and `disable fork`** walk the target's subtree in the process tree,
mark every live thread and force-wake it. **`disable` of a block or task**
targets whatever is executing that code. A `disable` of an enclosing block of
the same activation is just a structured jump to the end of the block, with no
runtime cost; LRM examples use it as `break` and `continue`. Every other
`disable` is *remote*: each targeted block or task keeps a list of the
activations currently inside it, linked on entry and unlinked on exit, and the
`disable` marks and wakes every activation on the list (LRM 9.6.2: "all
activations"). Each elaborated instance has its own block symbol, so
`disable u1.blk` leaves `u2.blk` alone with no instance bookkeeping.

A thread ended this way reads `KILLED`, and so does one ended by a `disable`
that covers its whole body (LRM 9.7 defines `KILLED` as "via kill() or
disable"). `suspend()` and `resume()` reuse the same polls: a suspended thread
that wakes sees its state, records that a wake is pending, and parks again until
`resume()` pushes it.

## Paying only for what is used

Each mechanism is gated on the design using it. A design with no `process`
operation builds no control blocks; one with no remote `disable` builds no
activation lists, polls or claim records; one that never forks skips the ring
guard. For a design that uses none of them, the emitted LLVM IR is identical to
what it would be without the features.

## Things that are easy to get wrong

- **Never destroy a frame from outside its own thread.** Everything above
  depends on the target leaving through its own exit.
- **Never cache a pooled control-block pointer across a park.** A block released
  and reused while the thread was parked belongs to a different thread. Reach it
  from the call argument or the object each time.
- **A thread marked before it first runs must not run its first segment.** It
  has not reached any poll yet, so a fork child and a program `initial` test
  their mark on entry. Any new way to refer to a thread before its first resume needs
  the same test.
- **The fork child epilogue order matters**: release what the child owns before
  decrementing the join count, or the parent can resume while the child's heap
  is still live.
- **A forced wake must never push a running thread.** The subtree walk skips the
  thread doing the killing, and the scheduled flag must read "set while running,
  clear while parked" for every kind of body.

## Designs that were not taken

- **Destroying the target coroutine from the killer.** It leaves dangling queue
  entries and leaks the outer frames of a thread blocked inside tasks.
- **Lazy reaping**, marking a thread killed and never resuming it (Verilator's
  approach). A thread is a stack of frames, so never resuming the innermost one
  leaks every frame below it and skips their cleanup.
- **A global "current process" pointer** instead of a call argument, for the
  silent-wrong-identity reason above.
- **Process handles as `{slot, generation}` into a table, or reference-counted
  control blocks.** Both add a second lifetime discipline next to the
  collector's, which already manages the `process` object.
- **Copying captured variables into each child**, as Verilator does. LRM 9.3.2
  makes every reference refer to the one variable, so a copy gives different output.
