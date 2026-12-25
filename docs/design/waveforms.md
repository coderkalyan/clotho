# Waveform dumping

`$dumpfile` and `$dumpvars` write the values of a design's variables over time to
a file, in the VCD format of LRM 21.7. This document explains how Clotho detects
which variables changed in a time step, how it formats and writes them on a
second thread, and which variables the file contains.

## The VCD format

Here is a small design and the dump Clotho writes for it, without the date and
version lines:

```systemverilog
module counter(input logic clk, output logic [3:0] n = 0);
  logic [3:0] next;
  assign next = n + 1;
  always_ff @(posedge clk) n <= next;
endmodule

module tb;
  logic clk = 0;
  logic [3:0] count;
  counter dut(.clk(clk), .n(count));
  always #5 clk = ~clk;
  initial begin
    $dumpfile("ex.vcd");
    $dumpvars;
    #12 $finish;
  end
endmodule
```

```
$timescale
	1ns
$end
$scope module tb $end
$var reg 1 ! clk $end
$var reg 4 " count [3:0] $end
$scope module dut $end
$var wire 1 # clk $end
$var reg 4 " n [3:0] $end
$var reg 4 $ next [3:0] $end
$upscope $end
$upscope $end
$enddefinitions $end
#0
$dumpvars
0!
b0 "
0#
b1 $
$end
#5
1!
b1 "
1#
b10 $
#10
0!
0#
```

The header declares the hierarchy and gives each variable a short *identifier
code*. The body is a list of times, each followed by the variables that changed
and their new values. `$dumpvars`, `$dumpall`, `$dumpoff` and `$dumpon` instead
write every variable, as a section that starts with the task's name and ends with
`$end`. `count` and `n` have the same code, `"`: the output port is
stored in the parent's variable, so the two names refer to one value and the file
records it once.

## One value per time step

A variable can be written many times in one time step. Clotho records only the
value it holds when the step ends, in the Postponed region, after the Active,
Inactive, NBA and Reactive regions have all settled:

```systemverilog
#1 a = 1; a = 0; b = 1;   // a was already 0
```

Only `b` appears in the dump at this time, because `a` ends the step with the
value it started with.

A write that stores the value a variable already holds produces no line either.
This is common: a process wakes because one of its inputs changed and computes
the same result. Clotho handles both cases by comparing each written variable,
at the end of the step, with the value last written to the dump.

## Detecting changes

Clotho keeps the last dumped value of every variable, called its *shadow*. Each
dumped variable also has a number and a one-byte mark. A store to the variable
sets the mark, so the end of the step only compares the variables that were
written.

At time 5 in the example, this is what happens to `count`:

1. The nonblocking assignment commits, and the generated code stores 1 into
   `count` and sets its mark.
2. The time step settles, and the end-of-step *flush* goes through the marks in
   order. It finds the one for `count` and clears it.
3. It compares the stored value with the shadow: 1 against 0. They differ, so it
   updates the shadow and appends a record holding the variable's number and its
   new value.
4. Later, a second thread turns the record into `b1 "`.

A mark records that the variable was written, so setting it needs no comparison.
If no variable changed, the flush writes nothing and the time is left out of the
file.

## The writer thread

The flush runs on the simulation thread, since it reads the design's variables.
Formatting and file output run on a separate *writer thread*:

```mermaid
flowchart LR
  S[store sets a mark] --> F[flush compares with the shadow]
  F --> R[buffer of records]
  R --> W[writer formats text]
  W --> D[file]
```

The simulation thread fills a buffer with records and hands it over once it holds
64 KiB, at the end of a time step or between two sections of one. The buffers come from a fixed pool of
eight. When all of them are waiting to be written, the simulation waits for one
to be returned, which bounds the memory a dump uses.

Each record holds a copy of the new value, because the variable may have changed
again by the time the writer reads the record. The writer therefore never reads
the design's variables, and the only lock is the one around handing over buffers.

`$dumpflush` waits for the writer to catch up. `$finish`, a normal end, Ctrl-C and
`--stop-time` all close the dump after the final blocks have run, so what they
write is dumped at the end time. `$dumplimit` is checked by the writer before each
unit of text (a header line, a time marker, a section keyword or a value change),
since the writer knows the length of the text. The dump stops at the first unit that
would not fit with the cutoff comment, and an open section is closed before the
comment, so the file never exceeds the limit.

## After a crash

When the process gets a fatal signal (`SIGSEGV`, `SIGABRT` and their like), the
signal handler has the writer thread finish the file before the signal ends the
process. The file then holds every time step the simulation completed, and nothing
of the step it was in.

A signal handler may do very little, so it formats nothing itself. It posts the
semaphore the writer sleeps on and waits. The simulation thread publishes, with
each completed step, how many bytes of its current buffer are whole steps; the
writer formats the queued buffers and then that much of the current one. The
handler gives up immediately if the writer is the thread that crashed, and after a
second in which nothing was written, so a crash never becomes a hang. A second
fatal signal ends the process without waiting.

`SIGKILL` cannot be caught, and `SIGINT` a second time or `SIGTERM` end the
process without finishing the file. On Windows a crash also loses what was still
buffered.

## Value formatting

A record holds the bit planes described in `x-and-z.md`, and the
writer decodes them one bit at a time. LRM 21.7.2.2 wants vectors in their
shortest form. A reader fills the missing bits on the left with 0, or with x or z
if that is the leftmost digit, so:

| 8-bit value | In the file |
|---|---|
| `00000101` | `b101` |
| `xxxxxx10` | `bx10` |
| `0000x01z` | `b0x01z` |

The last one keeps a zero, because `bx01z` would be read back as `xxxxx01z`.

A `real` is written in the `%.16g` format of 21.7.2.1.
An event has no value, so it is written as a `1` in each time step where it is
triggered. The flush detects a trigger by comparing the time the event was last
triggered with the shadow.

## Dumped variables and scopes

The compiler builds the list of variables. It walks the instance tree and emits a
constant table with one row for each scope, variable and array, holding names,
widths and the addresses of the storage. `$dumpvars` passes the table to the
runtime, which writes the header from it and sets up the marks and shadows.

- **Scopes.** Besides modules, VCD has scopes for blocks, forks, functions and
  tasks. A variable declared in one of these is dumped inside it. A generate
  block has no scope type of its own and is dumped as `begin`. VCD requires a
  name for every scope, so an unnamed block becomes `unnamedblk1`,
  `unnamedblk2` and so on.
- **Packages and `$unit`.** Their variables belong to no instance. Each package,
  and `$unit`, is a `module` scope of its own after the top modules. With
  library files (`-v`, `-y`) there is more than one compilation unit: that of the
  design's own files is `$unit`, and the libraries' are `$unit_1` and on. A
  `$dumpvars` that lists the top modules asks for them and what is below, so
  packages and `$unit` are dumped only when some call in the design lists no
  scope.
- **Automatic variables** are not dumped (21.7.5), including those of a block in
  a static process, such as a `for` loop's counter.
- **Names that share storage.** The optimizer can make a plain
  `assign a = b;` disappear by giving both names one piece of storage. Both names
  still appear, with the same identifier code, as `count` and `n` do above.
- **Arrays.** Each element of an unpacked array is a variable of its own, named
  `mem[0]`, `mem[1]` and so on. The elements have consecutive numbers, so a write
  can mark one element or a whole range.
- **Arguments of static functions and tasks.** They are static variables, so they
  belong in the dump, but the generated code keeps arguments in the call's frame.
  When a design dumps, the compiler gives each one a separate variable and copies
  the argument into it as the body runs.
- **Compiler storage.** A loop counter for `repeat` or the separate drivers of a
  net are not variables of the design, so they are left out.

VCD can only describe values of a fixed size, so a design with a string or a
queue among its dumped variables is rejected at compile time. A chandle, a
covergroup handle, an unpacked union, a virtual interface and an array of these
or of events have no VCD type and are left out (21.7.5). A package or `$unit`
variable is dumped only if it is an integral, real or event variable, or a
one-dimensional unpacked array of integral or real elements. Others are left
out, since otherwise importing a package that has one would make a design
impossible to dump. 21.7.5 gives an unpacked struct a form that Clotho does not
write yet, so leaving one out is reported in a warning, once per compile. The
static variables of a package's or `$unit`'s classes are not dumped yet (#978).

## Types and ranges

A `$var` line gives the type and the range of the declaration, which the IR type
of a signal does not keep: `int` and `bit [31:0]` are one IR type. Lowering
records them in `SignalInfo::vcd`, and for a port that uses its parent's storage
in `BoundPort::vcd`, so each name is described by its own declaration.

- A net has its net type, with `uwire` written as `wire`. A variable is
  `integer` (`int`, `integer`, an enum), `time`, `real`, `realtime`, `event` or
  else `reg`. An enum with a base type is dumped as that type (Table 21-11).
- A vector has the range it was declared with, `[3:0]` or `[0:7]`. Other packed
  types (several dimensions, packed structs, `byte`, `shortint`, `longint`) are
  `[width-1:0]`. Scalars, `integer`, `time` and reals have none.
- A value change is written as a scalar (`1!`) or a vector (`b1 !`), and names
  share a code only if their values are written alike. So where a one-bit
  variable has both a scalar name and a `[0:0]` name, there are two codes, and
  the runtime writes each change on both.

## Performance

This code is only generated for a design that calls a dump task. In such a
design:

- Every store to a dumped variable checks whether dumping is on, and if so calls
  the runtime to set the mark. After `$dumpoff` only the check remains.
- Every flush reads one byte per dumped variable, whether or not it was written.
  The marks are kept in an array of their own, so this is a fast pass over
  consecutive memory. Values and shadows are only read for marked variables.
- Some optimizations are off, because the dump has to find a value in every
  variable. Logic whose results nothing reads is kept, values are computed even
  when nothing needs them yet, and combinational nets stay in memory instead of
  registers.

The optimizations are chosen at compile time, so a `$dumpvars` behind
`if ($test$plusargs("dump"))` turns them off even when the simulation runs
without `+dump`. To measure a design's speed, compile the call out.

## Things that are easy to get wrong

- **Every kind of write must set the mark.** Nonblocking commits, `ref` arguments
  and system tasks that write their arguments each go through their own code. If
  one of them does not set the mark, the dump shows the old value until the next
  write that does, and nothing reports an error.
- **The compiler and the runtime number the variables separately.** The generated
  code has the numbers built in, and the runtime counts as it reads the table.
  The orders must match exactly, or changes are recorded against the wrong
  variable. Each row carries the compiler's number, and an assertion compares the
  two.
- **The generated code is shared by all instances of a module,** so it cannot
  contain one variable's number. It adds an offset to the instance's first number,
  which it reads from the instance record (`codegen.md`).
- **An event must not be written when values are repeated.** `$dumpvars`,
  `$dumpall` and `$dumpon` write the current value of every variable, but a line
  for an event would show a trigger that never happened.

## Designs that were not taken

- **Recording every store.** It needs no shadows and no end-of-step pass, but it
  fills the file with intermediate values that share one time, and every store
  has to build a record.
- **Comparing every variable at every step.** It needs no marks, but the cost of
  each step is then proportional to the size of the design's state.
- **A list of written variables instead of marks.** The flush would skip the pass
  over the marks, but each store would have to check whether its variable is
  already listed, and the list would have to be sorted to keep the output in a
  stable order.
- **Formatting on the simulation thread.** It is simpler, but the simulation then
  waits for every line of text and for the disk.
