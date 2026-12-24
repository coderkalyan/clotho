# x and z values

A value of a 4-state data type (`logic`, `integer`, `time`, and anything packed
from them; `reg` is the same type as `logic`) can hold x (unknown) and z (high
impedance) bits as well as 0 and 1. A value of a 2-state type (`bit`, `byte`,
`shortint`, `int`, `longint`) cannot (LRM 6.11). Whether the object holding it is
a variable or a net does not change this. This document covers how Clotho
represents both, what an unknown does when it reaches a condition, and how the
compiler avoids storing a z plane where a value can never hold z.

## Representation

A 4-state bit has four values, so the obvious encoding is two bits per bit with
one code for each of 0, 1, x and z. The usual one is the `aval`/`bval` pair the
VPI and DPI use: 0 is `(0,0)`, 1 is `(1,0)`, z is `(0,1)`, x is `(1,1)`. It is
compact, but nothing about it is shaped like the operations: an AND of two such
values takes several instructions per plane to compute the value bit and the
unknown bit separately.

Clotho instead encodes what a bit *could be*. A 4-state value of width W has a
*definitely 1* plane (`must`) and a *possibly 1* plane (`may`):

| bit | must | may |
|---|---|---|
| 0 | 0 | 0 |
| 1 | 1 | 1 |
| unknown | 0 | 1 |

Each plane is an ordinary bit vector, and the logic operators act on each plane
independently: `a & b` is definitely 1 exactly where both are definitely 1, and
possibly 1 where both possibly are, so AND is `must & must, may & may`, OR is
the same with `|`, and NOT swaps the planes and complements them. That is the
LRM's truth table for x (`0 & x` is 0, `1 | x` is 1) with no special case and no
masking. The two planes travel together as one 2W-bit integer, so an AND of two
4-state values is one AND instruction on that integer. "Is any bit unknown" is
`must != may`, and the known value, when there is one, is `must`.

**Single bits are a table lookup.** Operators other than AND, OR and NOT, such
as XOR, `==` and arithmetic, test for an unknown bit and branch. For 1-bit
values, the most common width in RTL, they use a truth table instead: the two
operands' 2-bit codes index a 32-bit constant holding all 16 results, so the
operation is a shift and a truncation, with no branch. The tables are generated
at compile time from the same rules as the wide operators.

**z is a third plane.** The combination `must 1, may 0` is unused, and could
have encoded z in two bits. Clotho does not, because z behaves like x almost
everywhere: logic and arithmetic operators treat a z input as x and never
produce z. Only operations that move bits without computing on them (storage,
copies, selects, concatenation), net resolution, case equality and formatting
tell z from x. So z is an unknown bit (`must 0, may 1`) with a separate W-bit z
plane marking which unknowns are z. Computing operators ignore the z plane and
their results have none, so the common path never pays for the distinction. The
price is W extra bits in storage, and only where z can actually occur: a signal
the compiler proves can never be z is stored without its z plane (below), and in
registers a z plane that is known to be zero is a constant LLVM folds away.

A 2-state value is a native W-bit integer, in registers, in storage and across
calls. Nothing marks a value as 2- or 4-state at run time: the domain is part
of the value's type in the IR, and every operation reads it from there.

Slang converts the operands of a context-determined operator such as `a + b` to
a common domain, so the two operands of a binary operation always share one,
and the compiler checks this before code generation. Converting between domains
is one of two explicit operations:

- **4-state to 2-state** takes the "definitely 1" plane, which is already 0 for
  both x and z, as LRM 6.3.1 requires.
- **2-state to 4-state** copies the value into both planes, with no z.

Operators on 2-state operands are plain machine operations with no x handling.
A comparison or reduction over them produces a 2-state result. Division and
modulo guard against a zero divisor, which LRM 11.4.3 makes x and which becomes
0 in 2-state, and against the one overflowing signed case (`INT_MIN / -1`).
Edges on a 2-state signal are plain bit tests: posedge is `~old & new`.

**Concatenation.** `{a, b, c}` shifts each operand to its position and ORs them
together. Doing that with one accumulator as wide as the result costs a
full-width operation per operand, so compile time grows with the square of the
width. Clotho packs neighbouring operands into word-sized pieces first and joins
the pieces in a balanced tree.

## What an unknown does

**Conditions.** `if`, loop conditions and the condition of `?:` all reduce
their expression the same way: true if any bit is definitely 1, false if every
bit is definitely 0, and ambiguous otherwise. So `4'b010x` is true and `4'b000x`
is ambiguous. This is a deliberate reading of LRM 12.4, which calls a condition
true when it "has a nonzero known value": the reduction OR it uses (Table 11-17)
gives a definite 1 as soon as one bit is a definite 1, whatever the other bits
are. A string condition is true when the string is non-empty, and a real one when
it is nonzero; neither can be ambiguous.

What happens next depends on the construct, as the LRM specifies:

- **`if` and loops** treat ambiguous as false: `if (x)` takes the `else` branch.
- **`?:`** with an ambiguous condition evaluates both arms and merges them bit by
  bit: bits that agree pass through, the others become x (LRM 11.4.11). With a
  definite condition only the chosen arm is evaluated. Clotho still evaluates
  both arms and selects without branching when evaluating the unchosen one
  cannot be observed. Which arms qualify is a whitelist of expression kinds, not
  a list of dangerous ones: besides calls and assignments, several plain reads
  stop the run when invalid (a member through a null handle, an inactive
  tagged-union member, a stale `ref`), and `(h == null) ? -1 : h.x` must not
  evaluate `h.x`. A kind missing from the whitelist only costs a branch.
- **`?:` over a `real` or `string`** with an ambiguous condition yields the
  common value when the arms are equal, and otherwise the type's default, `0.0`
  or `""`. LRM 11.4.11 defines the bitwise merge only for integral results; this
  follows its rule for other types and matches slang's constant evaluator, so a
  folded expression and a run-time one agree.
- **`case`** compares with case equality, so an x selector matches only an item
  that is x in the same bits, and otherwise falls to `default`. `casez`,
  `casex` and `case ... inside` treat their wildcard bits as the LRM specifies.
- **Edges** follow LRM Table 9-2: posedge fires on 0 to x and x to 1, but not on
  x to x or 1 to x.

Arithmetic with any unknown operand bit gives all x. Bitwise logic keeps
controlling values: `0 & x` is 0, `1 | x` is 1.

Clotho implements the LRM's simulation semantics only. Synthesis treats an x
differently, as a don't-care it may bind to whichever constant gives the
smaller circuit, so a design whose behaviour depends on x can simulate one way
and synthesize another. Forcing every value to 2-state ("x is 0"), or binding
each x to a constant at elaboration as a synthesis model would, changes results,
so neither is done.

## Nets with several drivers

A variable holds the last value written to it. A net holds a value computed from
everything that drives it: continuous assignments, gate outputs and the output
ports of child instances. With a single driver the two are the same, so Clotho
stores a single-driver net like a variable, and the driver writes it directly.

The interesting case is a bus with several drivers:

```systemverilog
wire [7:0] bus;
assign bus = en_a ? a : 8'bz;
assign bus = en_b ? b : 8'bz;
```

For each net, the compiler records which bits each driver covers. Drivers of
separate bits (`assign w[3:0] = ...; assign w[7:4] = ...;`) do not interact and
still write the net directly. Once two drivers cover a common bit, the net is
*resolved*:

1. Each driver gets a slot of its own, as wide as the net, and writes that slot
   instead of the net. Bits a driver does not drive hold z.
2. A *resolver* process waits on all of the net's driver slots. When one
   changes, it combines them and writes the result into the net. Nothing else
   writes the net, so everything that reads or waits on `bus` sees only resolved
   values.

In the example, with only `en_a` set the slots hold `a` and all z, and `bus`
becomes `a`. With both set, every bit where `a` and `b` differ becomes x.

To combine the slots, the resolver goes through them once and builds three
masks: the bits some driver drives to 0, to 1, and to x. A z bit adds to none of
them. The net kind then turns the masks into the value:

- `wire`: a bit driven only to 0 is 0, only to 1 is 1, to both or to x is x, and
  a bit nobody drives is z.
- `wand`: a 0 from any driver wins; `wor`: a 1 from any driver wins.

Each mask is a few bitwise operations on the must and may planes per driver, so
the whole vector resolves at once, not bit by bit.

A pull (`tri0`, `tri1`, `pullup`, `pulldown`) is a permanent driver at pull
strength, so a net with one always gets a resolver, even with a single driver.

**Drive strengths.** `assign (weak0, weak1) bus = ...;` gives a driver a
strength, and a stronger driver beats a weaker one (LRM 28.11, 28.12). A
driver's strengths are fixed at compile time, so the resolver keeps one set of
the three masks per strength level and takes each bit from the strongest level
that drives it; a 0 and a 1 at that level give x. Nothing stores a strength per
bit at run time.

The resolver is one more process between a driver and its readers, so a change
takes one extra activation to arrive. A net with a single driver has no
resolver and pays nothing.

## Not paying for z

Most 4-state signals never hold a z. A single dataflow pass over the whole
design (the *value sweep*, `src/ir/Analysis.cpp`) computes, for every signal and
every instruction, whether it *may* carry z. The fact starts false and only
becomes true, propagating through operations and through stores into the
variables they write, until nothing changes. A false answer is a proof.

The fact starts at *seeds*, the constructs that can introduce z:

- an undriven net (LRM 6.6), and net resolution, where every driver may be
  high-impedance;
- a constant with z bits;
- inputs Clotho cannot see into: `$readmem`, the numbers `$fscanf`, `$sscanf` and
  `$value$plusargs` read, DPI imports, and the arguments native code passes to an
  exported subroutine.

The seed list is the soundness argument. A construct that can produce z but is
missing from it gives a silently wrong value, not a crash, so every new such
construct must seed.

The analysis answers for each part of a variable: a scalar, each member of an
unpacked struct, the elements of an array together. `mark_never_z`
(`src/ir/NeverZ.cpp`) turns the answers into the types of signals, of class
properties and of the locals, arguments and results of subroutines, and storage
and calls follow the types. A part proven never z has no z plane.

Parts that some code reaches by address without knowing which it is share one
answer: aggregates copied whole into each other, an argument and the formal it is
passed to by address, and one declaration in the instances of a module, which
share one compiled body. A class property has one answer for all objects of its
class and of the classes derived from it, because a handle can name any of them.
Classes that come from one declaration, in several instances or as
specializations, share it too for each property that has the same shape in them:
code that goes through a virtual interface is compiled for the class of one
instance.
What the pass cannot follow keeps the z plane: members reachable through a
virtual interface, the keys of associative arrays, the arguments of virtual
methods, and DPI.

**The audit** checks the analysis while designs run. In a build with extra
assertions, after every instruction whose value the sweep claims is free of z,
the generated code tests the value and reports a located internal error if the
claim was wrong (`CLOTHO_NO_XZ_AUDIT` turns it off). A generated-design fuzz test
(`tests/xz_fuzz_test.cpp`) exercises the seeds under the audit. The audit only
proves the claims that a design actually exercises; the seed list itself was
reviewed operation by operation.
