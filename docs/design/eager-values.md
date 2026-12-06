# Eager values

A combinational process computes its result whenever an input changes. A reader
may need that result only on some paths: one arm of a `case`, the right side of
`&&`, the taken side of a `?:`. The producer still runs, and for a value built by
a loop (a population count, a carry-less multiply) it is most of the cost. This
document defines which values are such, and what `--stat=eager` reports. It
records no transformation: the report is the first step, and what it finds
decides the next.

## Report

`--stat=eager` prints, for each module unit after `alias_copies`,
`remove_unread_processes` and `prune_self_waits` (so only for `build` and `run`,
never `--as-written`, and nothing when the design dumps, which reads every
signal):

```
eager: unit <def>: <n> conditional, <n> always, <n> unread, <n> clocked-conditional,
       <n> child-bound conditional, <n> not analysed
eager:   cond <name>  producer <n> insts, loop=<0|1>, sites <n> in <n> process(es), guard <n> term(s), chain=<0|1>
eager:   unread <name>  producer <n> insts, loop=<0|1>
```

One `cond` line per value; `producer` counts the instructions of the process that
writes it, which it shares with the other values that process writes.
`chain=1` marks a value whose readers are themselves needed only conditionally.
`unread` lists a value nothing but its own process reads (a loop variable, a
temporary): `remove_unread_processes` keeps it because its process stores other
values too. `cond-clocked` is a value some of whose guarded reads
are in a process that is not a combinational node (an edge-triggered `always`).
`cond-child` is a signal a child instance drives that the parent reads only under
a guard. A last line sums the design.

## What is analysed

A candidate is a signal of a unit that is local, internal, unaliased, named by
no function, no monitor and no other unit, not bound to a child port as an input
or output of the parent's own, and written by exactly one process: a
combinational node. A combinational node is an `always` process with a static,
level-only sensitivity list whose body holds only pure value operations, loads,
blocking stores to signals or frame locals, and structured control (the tag
table `pure` of `Analysis.h`), and reads nothing outside its sensitivity list but
what it wrote itself.

A signal is **unread** when no other process loads it where the load is used,
or when every process that does writes only values that are themselves unread.
It is **always** when some process whose results are needed reads it on every
path, reads it in a way a guard cannot describe (a side table, a place used by
something but a load, store or select) or waits on it without loading it.
Otherwise it is **conditional**. A process's results are needed as much as the
strongest need of any value it writes, and a value the report does not follow
(a port, a signal a child binds, a signal two processes write) counts as needed;
the classification is the least fixpoint of those rules, so a value read
unguarded only by a conditionally needed value is conditional too.

## Guards

A read is needed under a guard: the paths of its process on which its value
reaches a store, a control operation or any operation with an effect. The guard
is a disjunction of terms, each a conjunction of literals, each literal saying a
condition of the body takes a value in a set. A predicate has three values, false,
true and unknown, because the conditional operator merges its arms when the
predicate is x or z (LRM 11.4.11): an arm of `?:` is needed unless the predicate is
definitely the other value. An `if` takes its else side for an unknown predicate
(LRM 12.4). A switch has one value per arm and a default. Terms that differ in one
condition merge; a guard that covers every value of every condition becomes true,
which is why "both arms of an if" and "every arm and the default of a case" are
always.

The guard identifies a condition by the instruction that computes it. Two
conditions the lowering computed separately are two conditions, so a value read
under `c` in one statement and `!c` in another is reported conditional although
every path reads it. The report errs toward naming candidates.

A guard larger than its bounds is true. Loops add no guard, and neither does a
`break`, `continue` or `disable`: code after one is treated as always run. Every
such approximation makes a value more needed, never less.

## Not yet

- Guards from masking (`x & {N{s}}`, `x | {N{s}}`, one-hot AND-OR trees) are not
  recognised; they read as unguarded.
- Cross-unit demand: a child output the parent reads conditionally is reported,
  but a child port read conditionally by every parent is not joined over the
  instances of the unit.
- No transformation.
