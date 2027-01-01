# The compilation pipeline

Clotho compiles a design to machine code and runs it. This document follows a design
through the stages in between, shows what each one produces, and says where its code
is. The last stage before LLVM has its own document, `codegen.md`.

```mermaid
flowchart TD
  A[SystemVerilog source] -->|slang| B[elaborated design]
  B -->|lowering| C[Clotho's IR]
  C -->|removing unneeded work, analysis| D[IR and facts about it]
  D -->|backend| E[LLVM IR]
  E -->|LLVM| F[machine code]
  F -->|clotho run| G[runs in the same process]
  F -->|clotho build| H[executable]
```

## Parsing and elaboration

Clotho uses [slang](https://github.com/MikePopoloski/slang) to read SystemVerilog. slang
parses the source, resolves names and types, evaluates parameters and generate blocks,
and builds the instance hierarchy. It also reports most errors in the source.

The result is a tree with one node for each instance, and below it the instance's
variables, procedures and assignments, with a type for every expression. Clotho works
from this tree and doesn't parse any source text itself.

## Lowering to Clotho's IR

The next stage, *lowering* (`src/lower/`), translates the tree to Clotho's intermediate
representation, or IR. Each `initial`, each `always` and each continuous assignment
becomes a *process*: a list of instructions, together with the changes that make it run.
So does a port connection, unless both sides can share one variable. Functions and tasks
become lists of the same instructions.

This is the flip-flop from `codegen.md`:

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

And this is its IR, as printed by `clotho build --emit ir`, without source locations
and with only the beginning of the `initial`:

```
module top
  s0: logic clk (internal)
  s1: logic[7:0] d (internal)
  s2: logic[7:0] q (internal)

process[0] always @posedge s0
%0 = signal(s1)
%1 = load(%0)
%2 = signal(s2)
%3 = write(%2, %1, nba)

process[1] initial
%0 = constant(bit[7:0] 0x5a)
%1 = to_four(%0 -> logic[7:0])
%2 = signal(s1)
%3 = write(%2, %1)
%4 = constant(bit[31:0] 0x00000001)
%5 = sext(%4 -> bit[63:0])
%6 = delay(%5)
...

process[2] preinit
%0 = signal(s0)
%1 = constant(bit[31:0] 0x00000000)
%2 = to_four(%1 -> logic[31:0])
%3 = trunc(%2 -> logic)
%4 = write(%0, %3)
```

A design is a list of variables, `s0` to `s2`, and a list of processes. In a process,
each line is an instruction, and `%0` refers to the result of instruction 0. In
`process[0]`, `signal(s1)` refers to the variable `d`, `load` reads it, and `write`
with `nba` is the nonblocking assignment to `q`.

Three things differ from the source:

- **The event control is part of the process.** `@(posedge clk)` is in the first line of
  `process[0]` and not an instruction in it. The scheduler can then keep the process on
  a permanent list of waiting processes (`scheduling.md`).
- **Type conversions are explicit.** `8'h5a` has only known bits, and `d` is a `logic`, so
  `to_four` converts the 2-state value to a 4-state one. `clk = 0` assigns a 32-bit
  `int` constant to one bit, which takes `to_four` and `trunc`. Lowering applies the
  conversion rules of LRM 11, and the operands of an instruction already have the type it
  works on.
- **Initializers are a separate process.** `clk = 0` in the declaration is in
  `process[2]`. A `preinit` process runs before all others, as LRM 6.8 requires.

Unlike LLVM IR, this IR has no basic blocks and branches. An `if` is one instruction
that contains the instructions of both sides:

```
%12 = cond(%2) {
  then:
    ...
  else:
    ...
}
```

The backend creates the basic blocks when it translates the instruction to LLVM IR.

In the code, the IR has two names. Lowering builds a process in HIR (`src/hir/`). When
the process is complete, it is converted to MIR (`src/ir/`), which all later stages read.
The two have almost the same instructions.

## Removing unneeded work

Before code is generated, a few passes remove work that has no effect on the result. They
work on one module at a time:

- `assign a = b;` becomes a second name for `b`, so there is nothing to run.
- A process that only computes values nobody reads is removed.
- An `always` block doesn't wait for variables that only it changes.
- A combinational value that is only used under some condition is only computed when the
  condition holds.

All of them run for `clotho run` and `clotho build`. Commands that show the design as
written, such as `clotho lint`, only use the first.

## Analysis

The analysis (`src/ir/Analysis.h`) goes through the whole design once and collects facts
that the backend needs in many places. Examples are which variables can ever be z, which
processes wait for a variable, which processes can wait in the middle of their body, and
whether the design uses features such as nonblocking assignments or waveform dumps.

It doesn't change the IR. The facts are stored in tables beside it.

## The backend

The backend (`src/ir/llvm/`) translates the IR to LLVM IR using these facts. The output is
split into several LLVM modules, one for each SystemVerilog module and one for the design
as a whole, which contains the scheduler. For the example, these are `top` and
`clotho.root`.

Up to this point, every instance has processes of its own. The backend recognizes
instances that need the same code and generates it only once (`codegen.md`).

## LLVM

The backend makes one LLVM module for each specialization of a module, for each package, and for
each specialization of a class in a package, and one, called root, that connects them. LLVM
optimizes each LLVM module and compiles it to machine code. Several are compiled at the same time
on different threads. A function is inlined only into callers in its own LLVM module, so a call from
one class to a short method of another takes longer than one within a class.

Clotho keeps the machine code of each LLVM module in a cache on disk. When the same LLVM IR is
compiled again with the same options, by the same build of Clotho, it takes the code from there
and skips LLVM. After an edit, only the modules whose IR changed are compiled. That can include
modules that were not edited: the IR contains the line numbers of messages, so adding a line
changes the modules below it in the same file, and code that creates an object of a class contains
the size of the object.

A design still has to start quickly the first time and after an edit, so the default is a short
list of passes. They split coroutines into their parts, inline functions, keep values in registers instead of
memory, and remove repeated loads and computations. `-O` runs LLVM's `O3` pipeline
instead, which takes longer to compile and produces faster code.

## Running the design

With **`clotho run`**, the machine code is loaded into the running `clotho` process and
called there. With **`clotho build`**, it is written to object files and linked with the
runtime library into an executable, which doesn't need Clotho to run.

Building an executable needs no compiler or linker on the machine. Clotho contains the
LLVM linker, the runtime library and the startup files that a C compiler would add. The
runtime in an executable is compiled separately from the one in Clotho, in a way that
doesn't need a C++ library. The result depends only on the system's C library, which has to
be at least as new as the one Clotho was built for.

The two also compile for different processors. `clotho run` uses every instruction the
machine has. An executable may be copied to another machine, so `clotho build` compiles for
an older one by default: x86-64-v2, Apple M1 or generic Armv8-A. `--cpu` selects another.

Both start the simulation through the same function of the runtime, so a design behaves the
same either way.

The *runtime* (`src/runtime/`) is a C++ library with the parts of the simulator that don't
depend on the design: formatting and file access, strings and containers, the garbage
collector, the timing wheel, and waveform output.

## Looking at each stage

| Command | Shows |
|---|---|
| `clotho build --emit ir -o - design.sv` | Clotho's IR, after unneeded work is removed |
| `clotho build --emit llvm-raw -o - design.sv` | the LLVM IR as the backend wrote it |
| `clotho build --emit llvm -o - design.sv` | the LLVM IR after optimization |
| `clotho build --emit llvm-units -o <dir> design.sv` | the same, one file per LLVM module |

## Why Clotho has its own IR

LLVM IR could be generated directly from slang's tree. Clotho has a stage in between for
these reasons:

- **Some decisions need the whole design.** Whether a variable can be z depends on every
  assignment to it, in any module. This decides how the variable is stored, so it has to be
  known before any code that uses the variable is generated.
- **LLVM IR no longer has processes.** There, a process is a function that the scheduler
  calls through a pointer, and a wait is a store to a list. LLVM can't tell that a process
  has no effect or that two of them could run as one, so Clotho has to decide this before.
- **`clotho lint` uses the IR** to check a design, and doesn't generate any code.
