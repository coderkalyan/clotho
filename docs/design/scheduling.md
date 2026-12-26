# Scheduling

A SystemVerilog design is a set of processes that run when something they wait for
happens. LRM 4 defines in which order they run and when assignments take effect.
This document explains how Clotho's scheduler implements those rules. The code it
turns into is in `codegen.md`, and how processes are created, forked and
killed is in `processes.md`.

The examples use this flip-flop and its testbench:

```systemverilog
module top;
  logic clk = 0;
  logic [7:0] d, q;
  always @(posedge clk) q <= d;
  initial begin
    d = 8'h5a;
    #1 clk = 1;
    #1 $display("q=%h", q);
    $finish;
  end
endmodule
```

## Time steps and regions

Simulation time advances in steps, from one time at which something happens to the
next. The LRM divides each step into regions, which are processed in order. A design
without programs, clocking blocks or assertions uses four of them:

| Region | What happens in it |
|---|---|
| Active | processes run, and blocking assignments take effect |
| Inactive | processes that waited with `#0` continue |
| NBA | nonblocking assignments take effect |
| Postponed | `$strobe`, `$monitor` and waveform dumps read the final values |

If a region causes more processes to run, they run in the Active region of the same
step, before the scheduler moves on. In the flip-flop, the NBA region changes `q`. A
process waiting for `q` would then run at the same time as the clock edge, but after
all the processes that the edge started.

The other regions (Preponed, Observed, Reactive and the regions that follow it) are
used by clocking blocks, assertions and programs. They are covered in
`program-blocks.md` and `clocking-blocks.md`.

## The queue of ready processes

The Active region is a queue. The scheduler takes a process from the front and runs
it until it waits or ends, and then takes the next. Processes that become ready in
the meantime are added at the back.

The LRM leaves the order of processes within a region open, and two choices here
affect speed. When one change wakes several processes, those that produce a value
are queued before those that use it, so fewer of them have to run twice. And
`always_comb` blocks start after all other processes at time 0, as LRM 9.2.2.2
requires.

## Waiting for a change

Each variable that some process waits for has lists of waiting processes, one for
rising edges, one for falling edges and one for any change. There are two kinds of
list.

**Permanent.** `always @(posedge clk)` waits for the same edge after every run of its
body. The process is entered in the list for rising edges of `clk` once, before time
0, and stays there. To wait again, the process only clears a flag, which is described
below.

**One-time.** A wait in the middle of a body only counts from the moment execution
reaches it:

```systemverilog
initial begin
  n = 1;
  @(posedge clk);
  n = 2;
end
```

When this process reaches the event control, it adds itself to a one-time list for
rising edges of `clk`. The next rising edge wakes every process on that list and
empties it.

An `always` block that has another wait in its body uses one-time lists for all of its
waits. If it were on a permanent list, a clock edge would also wake it while it is
waiting for something else.

Named events keep their own list of waiting processes (`events.md`).

## A store wakes the waiting processes

When a store changes a variable, the storing process compares the old value with the
new one, decides which edges occurred, and adds the processes on those lists to the
queue. They run after the current process waits or ends, so the storing process is
never interrupted.

An edge is decided by the lowest bit of the variable (LRM 9.4.2). A change from 0 to x
is a rising edge, and so is a change from x to 1. Changing between x and z is not an
edge, but it is a change of the value.

If no process in the design waits for a variable, a store to it only writes the value,
without a comparison. In the flip-flop, this is the case for `d` and `q`.

## One wake per wait

A process can be on several lists. `always @(a or b)` is on the lists of `a` and `b`,
and if both change, it must still run only once. Each process has a *scheduled flag*
for this. The flag is set when the process is added to the queue and cleared when the
process waits again. A store skips any process whose flag is already set.

The flag stays set while the process runs. If an `always @(a)` block changes `a`
itself, it is not queued, which is correct: it wasn't waiting for `a` at that moment.

Because of the flag, a process is in the queue at most once, so a queue with room for
every process can't overflow. Only `fork` can add more
(`processes.md`).

## Nonblocking assignments

A nonblocking assignment evaluates its right side at once and updates its target in
the NBA region. In between, Clotho keeps the new value in a second copy of the
variable, its *shadow*. The process also puts the assignment on a list of pending
updates.

In the NBA region, each pending update copies the shadow to the variable. The old and
new values are compared as for any store, and waiting processes are queued. If there
are two assignments to a variable in one step, the second overwrites the shadow and the
variable changes once, to the last value.

A shadow needs a target that is known when the design is compiled. For an assignment
like `mem[i] <= v`, the element is only known when it runs. Such an assignment is
stored as a record of the target and the value, and the NBA region performs the records
in the order they were made. An assignment to a variable that `<= @(...)` or `->> @(...)`
waits for is stored as a record too: its place among the other updates decides the order
of what it releases, and shadows are copied in no particular order.

`q <= #5 v` and `q <= @(e) v` also make a record when they run, but it waits for the delay
or the event before it joins the others. `->> e` makes a record that triggers the event
instead of changing a variable.

## Delays

`#5` registers a timer for the current time plus 5 and waits. Timers are kept in a
*timing wheel*, a data structure that finds the next timer to expire without sorting
them all. When the current step has nothing left to do, the scheduler moves the time
to the earliest timer. Every timer for that time expires, and their processes are added
to the queue.

`#0` doesn't use a timer. The process is set aside until the Active region is empty,
and all processes set aside this way then move to the queue together.

## The scheduler loop

Before time 0, the declaration initializers such as `clk = 0` run (LRM 6.8). Every
process that starts at time 0 is then added to the queue, and the loop begins:

1. Run processes from the queue until it is empty.
2. If `$finish` was called, stop.
3. If processes are waiting with `#0`, move them to the queue and go to 1.
4. If nonblocking assignments are pending, perform them and go to 1.
5. The step is complete. The Postponed region runs here.
6. Move to the time of the next timer, queue the processes whose timers expired, and go
   to 1. If there are no timers left, the simulation ends.

The garbage collector runs between steps, after 6, when enough memory has been
allocated since the last collection.

If two processes keep changing each other's inputs without a delay, the time step never
ends. Clotho counts how many processes run in one step and stops with an error when the
count passes a limit.

## The flip-flop step by step

1. **Before time 0.** `d` and `q` are x. The initializer sets `clk` to 0. The `always` is
   on the permanent list for rising edges of `clk`, and the `initial` is in the queue.
2. **Time 0.** The `initial` runs. It stores `d`, which nobody waits for, and registers a
   timer for time 1. The queue is empty and nothing is pending, so the step ends.
3. **Time 1, Active.** The timer expires and the `initial` continues. It sets `clk` to 1,
   a rising edge, so the `always` is queued. The `initial` registers a timer for time 2.
   The `always` then runs. It copies `d` to the shadow of `q` and waits again.
4. **Time 1, NBA.** The shadow is copied to `q`, which becomes `5a`.
5. **Time 2.** The `initial` continues, prints `q=5a` and calls `$finish`. The queue is
   empty, and the simulation stops.

## Things that are easy to get wrong

- **Every kind of write must wake the waiting processes.** Blocking and nonblocking
  assignments, port connections, nets with several drivers, `force`, system tasks that
  read files into variables, and C functions with output arguments all change variables.
  If one of them doesn't wake the waiting processes, they don't run, and nothing reports
  an error.
- **The scheduled flag must be set whenever the process runs,** also when it was started
  some other way than by a store, such as by `fork`. Otherwise a change during that run
  queues the process again.
- **All updates of a variable must wait in the same place.** If some nonblocking
  assignments to a variable used the shadow and others used records, they could be
  performed in the wrong order.

## Designs that were not taken

- **A queue of value changes.** The LRM describes each change as an event that is
  processed on its own. Clotho wakes the waiting processes directly in the store, which
  gives the same result without storing the change and looking it up again.
- **Waiting anew after every run of an `always` block.** This is how the LRM describes it,
  and one-time lists would be enough for everything. Most processes wait for the same
  thing each time, so the permanent lists save work on every clock edge.
- **A general scheduler in the runtime library.** It would have to support every region and
  every kind of wait. The generated scheduler only contains what the design uses.
