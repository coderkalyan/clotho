# Code generation

The last stage of Clotho's compiler, the backend (`src/ir/llvm/`), turns a design
into LLVM IR. This document walks through that IR for a few small designs and
relates each part to the SystemVerilog it comes from. It assumes you can follow
LLVM IR with some guidance, and that you know how the scheduler works, which
[scheduling.md](scheduling.md) explains without any generated code.

Most sections use this flip-flop and its testbench:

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

The excerpts come from `clotho build --emit llvm`. To make them easier to read,
values have names instead of numbers, metadata and attributes are left out, and
address arithmetic is shortened: `ptr (%state + 2)` stands for a `getelementptr`
that adds 2 bytes to `%state`, and `ptr @clotho.active[%slot]` for one that
selects an element of an array.

## What a design becomes

The backend produces global variables for the design's data and functions for its
behaviour. For the flip-flop, the important ones are:

| In the LLVM IR | What it is |
|---|---|
| `@clotho.inst.top.state` | the variables `clk`, `d` and `q` |
| `@clotho.inst.top.shadow` | the new value of `q` between `q <= d` and the NBA region |
| `@clotho.inst.top.ctx` | the *instance record*, which holds the addresses of the two above and more |
| `@top.p0.entry` | the body of the `always` |
| `@top.p0.nba0` | the update of `q` in the NBA region |
| `@top.p1` | the `initial` |
| `@top.p2` | the initializer `clk = 0`, which runs before time 0 |
| `@clotho.wake` | a table with one entry per process, used to queue and call it |
| `@sim_drain` | the scheduler loop |

Processes are numbered in the order the compiler lists them. The scheduler loop
is generated too, so that it only contains the parts this design needs. The rest
of the simulator is the *runtime*, a C++ library that the generated code calls
for things like formatting and file access.

## Variables

Every instance has one global that holds its variables, a struct with a field for
each:

```llvm
%top.state   = type <{ %logic.nz.8, %logic.nz.8, %logic.nz.1, [1 x i8] }>  ; d, q, clk, padding
%logic.nz.8  = type <{ i16 }>
%logic.nz.1  = type <{ i2 }>

@clotho.inst.top.state = global %top.state <{
    %logic.nz.8 <{ i16 -256 }>, %logic.nz.8 <{ i16 -256 }>, %logic.nz.1 <{ i2 -2 }>, ... }>
```

An 8-bit `logic` takes 16 bits because every bit can be 0, 1, x or z. The low
half says which bits are definitely 1, and the high half which bits could be 1. A
known bit has the same value in both halves, and an x has 0 in the low half and 1
in the high half ([x-and-z.md](x-and-z.md)). So `-256`, which is `0xFF00`, is
eight x bits, the value an uninitialized `logic` must have at time 0.

A variable that can hold z has a second field for it, for example
`%logic.8 = type <{ i16, i8 }>`. The `nz` in the names above means that the
compiler proved the variable is never z and left that field out. A 2-state
variable is a plain integer: an `int` is `%bit.32 = type <{ i32 }>`.

With this encoding, `d = 8'h5a` is a single store. Both halves are `0x5a`, and
`0x5a5a` is 23130:

```llvm
store i16 23130, ptr %state        ; d is the first field
```

## Expressions

These examples use a second design, where `a` and `b` are `logic [7:0]`, `i` is
`logic [3:0]` and `mem` is `logic [7:0] mem [10]`.

**Arithmetic.** If any operand bit is x or z, the result of `a + b` is all x (LRM
11.4.3). The code computes the sum, and separately checks that both operands are
known:

```llvm
%a.high  = lshr i16 %a, 8
%a.diff  = xor i16 %a, %a.high         ; low byte: 1 where the two halves of a differ
%b.high  = lshr i16 %b, 8
%b.diff  = xor i16 %b, %b.high
%diff    = or i16 %a.diff, %b.diff
%unknown = and i16 %diff, 255
%known   = icmp eq i16 %unknown, 0     ; every bit of a and b is 0 or 1

%add     = add i16 %a, %b              ; the low byte is the sum
%low     = and i16 %add, 255
%high    = shl i16 %add, 8
%sum     = or i16 %low, %high          ; a known value: both halves are the sum
%result  = select i1 %known, i16 %sum, i16 -256
```

The `select` picks the sum or all x, so there is no branch.

**Concatenation.** `{a, b}` places the low halves next to each other and the high
halves next to each other. No check is needed, because an unknown bit is copied
like any other:

```llvm
%a.up   = shl i16 %a, 8
%b.low  = and i16 %b, 255
%low    = or i16 %a.up, %b.low         ; the low halves of a and b
%a.high = and i16 %a, -256
%b.high = lshr i16 %b, 8
%high   = or i16 %a.high, %b.high      ; the high halves of a and b
```

The two 16-bit pieces are then joined into the 32-bit value of the result. For a
concatenation with many operands, adding them one at a time to a full-width
result would make the amount of code grow with the square of the width. Clotho
joins neighbouring operands into 64-bit pieces first, and then joins the pieces
in pairs.

**Selects.** Reading `mem[i]` with an index that is out of range or has x or z
bits gives x (LRM 7.4.5), so the index is checked before it is used as an address:

```llvm
  %i       = load i8, ptr (%state + 44)
  %index   = and i8 %i, 15                  ; the low half of i
  %i.high  = lshr i8 %i, 4
  %inrange = icmp ult i8 %index, 10
  %known   = icmp eq i8 %index, %i.high
  %valid   = and i1 %inrange, %known
  br i1 %valid, label %read, label %done

read:
  %n       = zext i8 %index to i64
  %element = getelementptr [2 x i8], ptr (%state + 24), i64 %n
  %value   = load i16, ptr %element
  br label %done

done:
  %result  = phi i16 [ %value, %read ], [ -256, %entry ]   ; all x if not valid
```

A write uses the same check and skips the store. If the index is a constant, the
check happens at compile time and only the load or the store is left.

## Processes

A process becomes one of two kinds of function, depending on where it can wait.

The `always` in the flip-flop waits only at the top. Once `clk` rises, its body
runs from beginning to end, so it is an ordinary function that the scheduler calls
once for each rising edge. The code and `processes.md` call this a *thunk*.

The `initial` waits in the middle of its body, at each `#1`, and has to continue
from there later. It is compiled as an LLVM *coroutine*, a function that can
suspend and be resumed. This needs memory for the state between two calls, so a
thunk is used wherever it is possible.

### A process that runs from beginning to end

This is the whole `always @(posedge clk) q <= d`, up to its last few lines, which
are explained under "The scheduler loop":

```llvm
define void @top.p0.entry(ptr %wake, ptr %ctx, ptr %wheel) {
  %state  = load ptr, ptr (%ctx + 16)
  %d      = load i16, ptr %state               ; d is the first field
  %shadow = load ptr, ptr (%ctx + 8)
  store i16 %d, ptr %shadow                    ; the value q will get
  %block  = load i32, ptr (%ctx + 24)
  call void @clotho.nba_block_enqueue(i32 %block)
  store i64 0, ptr %wake
  ...
}
```

The parameters are the same for every thunk:

- `%wake` is the process's entry in the `@clotho.wake` table. Its first word is
  the scheduled flag, which is set while the process is queued or running. The
  last store clears it, so that the next rising edge can queue the process again.
- `%ctx` is the instance record. The function doesn't refer to
  `@clotho.inst.top.state` directly but loads its address from the record. This
  lets all instances of a module share one function (see "One copy of the code for
  all instances").
- `%wheel` is the timing wheel, for processes that use delays.

### A process that waits in the middle

LLVM splits a coroutine into three functions. `@top.p1` allocates a block of
memory called the *frame* and returns its address, which serves as the handle of
the process. `@top.p1.resume` runs the process from where it last stopped to the
next wait. `@top.p1.destroy` frees the frame.

The frame starts with the addresses of the resume and destroy functions. It also
holds every value that is needed after a wait, and a number that says where to
continue. The resume function starts by reading that number:

```llvm
define void @top.p1.resume(ptr %frame) {
  %index = load i2, ptr (%frame + 120)
  switch i2 %index, label %unreachable [
    i2 0,  label %start           ; the beginning of the initial
    i2 1,  label %after.delay.1   ; after the first #1
    i2 -2, label %after.delay.2   ; after the second (LLVM prints a 2-bit 2 as -2)
  ]
```

`%ctx`, `%wheel` and other values that are needed later are also loaded from the
frame, which is left out here. The first part assigns `d` and then waits for one
time unit:

```llvm
start:
  %state = load ptr, ptr (%ctx + 16)
  store i16 23130, ptr %state                       ; d = 8'h5a
  store ptr %frame, ptr (%frame + 88)               ; the timer resumes this process
  call void @rt_wheel_schedule_rel(ptr %wheel, ptr (%frame + 72), i64 1, ptr @clotho.enqueue_timer)
  store i2 1, ptr (%frame + 120)                    ; continue at after.delay.1
  ret void
```

A wait is therefore three steps: arrange to be woken, store where to continue, and
return to the scheduler. Here the first step registers a timer. The timer is part
of the frame, at offset 72, so a delay allocates no memory. When it expires, the
runtime calls `@clotho.enqueue_timer`, which puts the frame in the queue of ready
processes.

At the end of its body, a process stores a null pointer over the address of its
resume function. The scheduler checks for this after each call and then destroys
the frame.

## Waking processes

The second part of the `initial` executes `clk = 1`. The `always` waits for a
rising edge of `clk`, so this store has to queue it:

```llvm
after.delay.1:
  %old   = load i2, ptr (%state + 4)
  store i2 -1, ptr (%state + 4)                ; clk = 1: both bits set
  %was.1 = trunc i2 %old to i1
  br i1 %was.1, label %continue, label %wake   ; no edge if clk was already 1

wake:
  %list = load ptr, ptr (%ctx + 48)            ; who waits for a rising edge of clk
  call void @clotho.notify(ptr %list)
  br label %continue
```

The backend knows at compile time which variables have waiters and which edges
they wait for. The store to `d` earlier has none of this code, because no process
waits for `d`. The edge test for `clk` is also simplified: the new value is the
constant 1, so only the old one is tested.

### Processes that always wait for the same thing

`always @(posedge clk)` waits for the same edge each time, so it is entered in a
list once, when the simulation starts. Two globals describe it:

```llvm
@clotho.wait.static = global [3 x i32] [i32 0, i32 1, i32 0]

@clotho.wake = global [3 x { i64, ptr, ptr, ptr }] [
    { i64 0, ptr null, ptr @top.p0.entry, ptr @clotho.inst.top.ctx }, ... ]
```

`@clotho.wait.static` contains the lists one after another. Each is a count
followed by that many positions in `@clotho.wake`. The first word is an empty
list. The other two are the list for the rising edge of `clk`: one process, at
position 0.

An entry of `@clotho.wake` holds the scheduled flag, the handle to put in the
queue, and, for a thunk, its function and instance record. The handle is filled in
when the simulation starts. `@clotho.notify` goes through a list and queues each
process that is not already queued. This is its loop body:

```llvm
  %k      = load i32, ptr %position
  %entry  = getelementptr [32 x i8], ptr @clotho.wake, i64 %k
  %flag   = load i64, ptr %entry
  %idle   = icmp eq i64 %flag, 0
  br i1 %idle, label %queue, label %next

queue:
  store i64 1, ptr %entry                      ; now queued
  %handle = load ptr, ptr (%entry + 8)
  %tail   = load i32, ptr @clotho.active_tail
  %slot   = and i32 %tail, %mask               ; the queue is a circular buffer
  store ptr %handle, ptr @clotho.active[%slot]
  %tail.1 = add i32 %tail, 1
  store i32 %tail.1, ptr @clotho.active_tail
  br label %next
```

### Processes that wait anywhere else

An `@(posedge clk)` in the middle of an `initial` waits only when execution
reaches it, so it adds itself to a list at that moment. Each entry of this list is
a pair, the handle to queue and the address of the scheduled flag:

```llvm
  %n     = load i32, ptr %count
  %entry = getelementptr [16 x i8], ptr %list, i64 %n
  store ptr %frame, ptr %entry
  store ptr %flag, ptr (%entry + 8)
  %n.1   = add i32 %n, 1
  store i32 %n.1, ptr %count
  store i64 0, ptr %flag                       ; waiting: may be queued again
  store i2 1, ptr (%frame + 92)                ; where to continue
  ret void
```

A store that causes the edge queues every process on the list, as above, and then
sets the count to 0. A process that wants to wait again adds itself again.

## Nonblocking assignments

`q <= d` has two parts. The `always` reads `d` and saves its value, and the
assignment to `q` happens later, in the NBA region. The first part is in
`@top.p0.entry` above: it stores the value in the *shadow*, a second copy of the
variables that have nonblocking assignments, and calls `nba_block_enqueue`.

The second part is a function of its own. The assignments in a stretch of code
without branches or waits always happen together, so they share one such function
and one entry in this table:

```llvm
@clotho.nba_blocks = global [1 x { ptr, ptr, ptr }] [
    { ptr @top.p0.nba0, ptr @clotho.inst.top.ctx, ptr inttoptr (i64 1 to ptr) } ]
```

The fields are the function, the instance record and a link to the next entry.
`nba_block_enqueue` adds the entry to a linked list. The value 1 in the link means
that the entry is not in the list, so adding it twice has no effect.

In the NBA region, the scheduler calls the first function in the list, and each
function ends by jumping to the next:

```llvm
define void @top.p0.nba0(ptr %entry) {
  %ctx    = load ptr, ptr (%entry + 8)
  %state  = load ptr, ptr (%ctx + 16)
  %shadow = load ptr, ptr (%ctx + 8)
  %value  = load i16, ptr %shadow
  store i16 %value, ptr (%state + 2)               ; q gets its new value
  %next   = load ptr, ptr (%entry + 16)
  store ptr inttoptr (i64 1 to ptr), ptr (%entry + 16)
  %last   = icmp eq ptr %next, null
  br i1 %last, label %return, label %chain

chain:
  %fn = load ptr, ptr %next
  musttail call void %fn(ptr %next)
  ret void
```

This is *direct threading*, a technique from interpreters. There, the code for each
instruction ends by jumping to the code for the next one, instead of returning to a
loop that looks it up. It saves the return and the loop, and because every function
has a jump of its own, the CPU can predict each one separately. `musttail` makes LLVM
turn the call into a jump, so a long chain doesn't use up the stack.

If a process waited for `q`, this store would be followed by the same edge test
and call to `@clotho.notify` as the store to `clk`.

The shadow only works when the address of the target is known at compile time. An
assignment like `mem[i] <= v` instead adds a record with the address and the value
to a queue, and the NBA region goes through that queue in order.

## The scheduler loop

`@sim_drain` implements the loop described in [scheduling.md](scheduling.md). The
part that takes the next process from the queue has to call it, and there are two
kinds of process. They are told apart by the handle. Frames and table entries are
aligned, so the lowest bit of their addresses is always 0. The handle of a thunk
is the address of its `@clotho.wake` entry with that bit set to 1:

```llvm
  %handle = load ptr, ptr @clotho.active[%slot]
  %bits   = ptrtoint ptr %handle to i64
  %thunk  = trunc i64 %bits to i1                  ; the lowest bit
  br i1 %thunk, label %call.thunk, label %resume.coroutine

call.thunk:
  %clear  = and i64 %bits, -2
  %entry  = inttoptr i64 %clear to ptr
  %fn     = load ptr, ptr (%entry + 16)
  %ctx    = load ptr, ptr (%entry + 24)
  call void %fn(ptr %entry, ptr %ctx, ptr %wheel)
  br label %next

resume.coroutine:
  %resume = load ptr, ptr %handle                  ; the first word of the frame
  call void %resume(ptr %handle)
  %after  = load ptr, ptr %handle
  %ended  = icmp eq ptr %after, null
  br i1 %ended, label %destroy, label %next
```

Returning to this loop after every thunk takes time, and thunks are often short.
Thunks therefore use direct threading too. Each one ends by asking for the next
process in the queue, and jumps to it if that is also a thunk. These are the last
lines of `@top.p0.entry`:

```llvm
  %next = call ptr @clotho.active_next()           ; null if it is not a thunk
  %none = icmp eq ptr %next, null
  br i1 %none, label %return, label %chain

chain:
  %fn       = load ptr, ptr (%next + 16)
  %next.ctx = load ptr, ptr (%next + 24)
  musttail call void %fn(ptr %next, ptr %next.ctx, ptr %wheel)
  ret void
```

## One copy of the code for all instances

A module that is instantiated many times is compiled once. Here two counters write
two variables of their parent:

```systemverilog
module cnt(input logic clk, output logic [3:0] n = 0);
  always @(posedge clk) n <= n + 1;
endmodule
module top;
  logic clk = 0;
  logic [3:0] n0, n1;
  cnt u0(.clk(clk), .n(n0));
  cnt u1(.clk(clk), .n(n1));
  ...
endmodule
```

Both instances run `@cnt.p0.entry`, but with different instance records. These are
the two `@clotho.wake` entries:

```llvm
{ i64 0, ptr null, ptr @cnt.p0.entry, ptr @clotho.inst.top.u0.ctx }
{ i64 0, ptr null, ptr @cnt.p0.entry, ptr @clotho.inst.top.u1.ctx }
```

An output port that is connected to a variable has no storage of its own, so `n` is
`top.n0` in one instance and `top.n1` in the other. The record holds the address:

```llvm
@clotho.inst.top.u0.ctx = global %cnt.state.ctx { ...,
    ptr getelementptr (%top.state, ptr @clotho.inst.top.state, i32 0, i32 3), ... }   ; top.n0
@clotho.inst.top.u1.ctx = global %cnt.state.ctx { ...,
    ptr getelementptr (%top.state, ptr @clotho.inst.top.state, i32 0, i32 4), ... }   ; top.n1
```

The records of all instances of a module have the same layout, so the shared code
finds this address at the same offset in each:

```llvm
define void @cnt.p0.entry(ptr %wake, ptr %ctx, ptr %wheel) {
  %n.addr = load ptr, ptr (%ctx + 40)
  %n      = load i8, ptr %n.addr
  ...
```

Everything else that differs between instances is in the record too, such as the
shadow, the waiter lists and the instance's name for `%m`.

Instances with different parameter values are compiled separately, since their
code can differ. The same happens for a piece of code that needs something of one
particular instance that the record doesn't hold.

## Functions and tasks

A SystemVerilog function can't wait, so it becomes an ordinary LLVM function. For
example:

```systemverilog
function automatic logic [7:0] add1(input logic [7:0] x, output int c);
```

```llvm
define i16 @top.fn.add1(ptr %ctx, ptr %rng, ptr %proc, i8 %home, i16 %x, ptr %c)
```

The first four parameters are the same for every function: the instance record, the
state of the random number generator, the calling process, and the region it runs
in. The declared arguments follow:

- An `input` is passed by value, in the same encoding as a variable. If it can be
  z, the z bits are a second parameter.
- An `output` or `inout` is a pointer to a temporary variable of the caller. The
  function writes it when it returns, and the caller then does the actual
  assignment, including waking any waiters.
- An unpacked struct, array, string or container is a pointer. The function copies
  an `input` of this kind before it uses it.
- A `ref` is a pointer to the caller's variable, plus a second pointer that is used
  to check that the variable still exists ([refs.md](refs.md)).

A task can wait, so it is a coroutine. This is a call of a task `pulse`:

```llvm
  %task = call ptr @top.task.pulse(...)         ; create the frame
  %fn   = load ptr, ptr %task
  call void %fn(ptr %task)                      ; run the task until it waits or ends
  %left = load ptr, ptr %task
  %done = icmp eq ptr %left, null
  br i1 %done, label %finished, label %wait

wait:
  store ptr %frame, ptr %caller                 ; the task queues this process when it ends
  store i3 2, ptr (%frame + 300)                ; where to continue
  ret void
```

A task that never waits runs to its end in the first call, and the caller continues
at once. Otherwise the caller waits as it would for an event. When the task ends, it
finds the caller's frame in the place it was given and puts it in the queue.

## Calls to the runtime

The runtime's functions start with `rt_` and are declared in
`src/runtime/Runtime.h`. Generated code calls them in these cases:

- **Input and output**, such as `$display` and `$fopen`.
- **Values that need memory at run time:** strings, queues, dynamic and associative
  arrays, class objects and coroutine frames.
- **Time:** the timing wheel that holds pending delays.
- **Starting and ending** the simulation, and reporting errors.

Loads, stores, operators, waking processes and the scheduler loop are generated
code, because they run far more often than anything in the list and depend on the
types and processes of the design.

Queues and associative arrays are in between. Their functions belong to the runtime,
but a call can be frequent enough to matter. When a call can run more than once,
Clotho links the function into the design as LLVM bitcode before optimization, so that
LLVM can inline it or adapt it to the element type ([containers.md](containers.md)). In
the output of `--emit llvm`, a `push_back` in an `always` block is therefore ordinary
loads and stores, with a call to the runtime only for when the queue has to grow.

The runtime doesn't know a design's types, so values are passed with a description.
For `$display("q=%h", q)`, the code fills in one descriptor per argument, with the
width, whether the value is signed, and pointers to its bits:

```llvm
  store i32 8, ptr %arg                      ; 8 bits
  store i32 0, ptr (%arg + 4)                ; unsigned
  store ptr %value.bits,   ptr (%arg + 8)    ; the low half of q
  store ptr %unknown.bits, ptr (%arg + 16)   ; 1 where a bit is x or z
  store ptr %z.bits,       ptr (%arg + 24)   ; 1 where a bit is z
  call void @rt_fwrite(i32 1, ptr @format, i32 1, ptr %arg)
```

The bits are stored in 64-bit words, so the same function handles values of any
width. The arguments of `rt_fwrite` are the output file (1 is standard output), the
format string `"q=%h\n"`, the number of descriptors and the descriptors.

The runtime also calls generated code. When a timer expires, it calls the function
that was passed with it, such as `@clotho.enqueue_timer` above.

## Looking at the code for a design

| Option | Shows |
|---|---|
| `--emit ir` | Clotho's own representation, before the backend ([pipeline.md](pipeline.md)) |
| `--emit llvm-raw` | the LLVM IR as the backend wrote it, with each coroutine still in one piece |
| `--emit llvm` | the LLVM IR after optimization, as in this document |
| `--emit llvm-units -o <dir>` | the same, with one file per module and one for the scheduler and other design-wide code |

`llvm-raw` is easier to compare with the source for a process that waits, because
its statements are still in order, with a call to `llvm.coro.suspend` at each wait.
A debug build of Clotho adds checks and tracing to the generated code, so use a
release build to read it.

| Name | Meaning |
|---|---|
| `@<module>.p<n>` | process number `n`, if it is a coroutine |
| `@<module>.p<n>.entry` | process number `n`, if it is a thunk |
| `@<module>.p<n>.nba<k>` | the nonblocking assignments of one stretch of that process |
| `@<module>.fn.<name>`, `@<module>.task.<name>` | a function or a task |
| `@clotho.inst.<path>.state`, `.shadow`, `.ctx` | the data of one instance |
| `@clotho.<name>` | the scheduler's functions and data |

A thunk can also have `.f<k>` in its name. It then runs `k` processes one after another.
The backend combines processes that wait for the same changes, and combinational
processes of one instance.

## Things that are easy to get wrong

- **Every store to a variable must wake its waiters.** Blocking and nonblocking
  assignments, `force`, `ref` arguments, and system tasks that write their
  arguments have different code for the store, and each needs the edge test and
  the call to `@clotho.notify`. If one is missing, a process that should run
  doesn't, and nothing reports an error.
- **Shared code must not refer to one instance.** An address or number that belongs
  to an instance has to be loaded from the record. If the record doesn't hold it,
  the backend must mark the code with `taint`, so that the instance gets its own
  copy. Debug builds compile the code for each instance and compare the results.
- **A select must be checked before its address is used.** The backend represents a
  place that may be invalid with the type `Guarded` (`src/ir/llvm/LValue.h`). It
  only gives out the address through functions that generate the check, so code
  that forgets it doesn't compile.
- **The scheduled flag is cleared last.** A process that clears it before it is
  ready to wait can be queued a second time while it is still running.
