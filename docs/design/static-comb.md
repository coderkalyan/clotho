# Static combinational schedule

Status: step 1 landed (compute_fusion_groups, ir/llvm/Groups.cpp); steps 2
and 3 are design.

Combinational logic is evaluated in a static order across the whole hierarchy,
once per change wave, instead of being woken signal by signal. Each unit's comb
logic is split into **segments** by which of the unit's inputs it depends on,
so the order can cross instance boundaries while every instance of a unit
still shares one body (modular-compilation.md). Event-driven scheduling stays
for everything that is not comb logic.

## Why

Measured on rocket-chip, 2-state rewrite, tier 0, per simulated cycle, against
Verilator -O3 (one unit = Verilator's whole run, 43k cycles):

- One comb group per instance re-runs whenever a neighbour's or child's output
  changes after it ran: Rocket 4.1 runs per cycle, CSRFile 2.8, DCache 2.1.
  Re-runs are 69k cycles, 1.6 units. A wake-source probe attributes them to
  comb paths through children and neighbours (RocketALU, IBuf, CSRFile,
  HellaCacheArbiter) and to clock forwarding through port copies.
- Waking comb logic is what the instance record mostly holds: 9,784 port
  structs (wake buckets, ids, dump index per bound signal), about 1.3 MB of
  the records' 1.7 MB. Only 44 of rocket's 37,733 signals have an edge waiter;
  31,626 are waited on by comb processes alone.
- Record fields miss L1 on 66% of their accesses in clocked bodies and make up
  57% of those bodies' misses (clocked bodies: 2.8 units at IPC 0.61).

A static order removes the re-runs, and with them the reason for most wake
metadata; the record redesign (a small hot header, no record for a singleton
unit) depends on it.

## Comb node

A process is a comb node when every activation is a complete re-evaluation of
a function of the current values it reads:

1. it never suspends (no `#`, `@`, `wait`, blocking task call or `fork` in its
   body);
2. it reads no time, randomness, file state or value carried from an earlier
   activation: every local is written before it is read on every path;
3. its trigger covers every signal it reads (extra triggers are harmless);
4. it writes only signals no other process writes;
5. every function it calls meets 2 and 4, transitively.

The definition is about behaviour, not spelling: `assign`, a net declaration
assignment, `always_comb`, `always @*` and a complete `always @(...)` all
qualify; a clock generator, an `initial`, `assign #d` and a testbench `wait`
do not, whatever module they sit in. `comb_fuse_verdict`
(ir/Analysis.cpp) is the starting point; it differs from the definition in
rejecting every call (`HasCall`), every `unique`/`priority` violation check
(`case_viol`, which LRM 12.4.2.1 and 12.5.3.1 already defer to the Observed
region and make immune to zero-delay glitches) and a write to a signal of the
process's own sensitivity. Measured, those cost 25-38 human-written processes
on cv32e40p and hazard3 and none on rocket; they are later changes, not part
of step 1.

### Why it is legal

Comb-fusion.md's argument carries over unchanged. A comb node run more often
than its trigger fires is unobservable, because it is a pure function of its
reads and its stores are change-checked. Evaluating a reconvergent join once,
after all its inputs, instead of once per input change, is one of the orders
LRM 4.7 allows (active events are taken off the region in any order), so the
suppressed glitch is not a deviation. A continuous assignment is a process
sensitive to its sources (LRM 4.9.1), so the same holds for it and for the
implicit continuous assignments of port connections.

## Segments

Per unit, bottom-up over the instance tree:

- **Graph.** Nodes are the unit's comb nodes and its children's segments;
  edges are a signal written by one and read by another.
- **Key.** A node's key is the set of the unit's input ports it reaches
  backward through comb nodes of the unit and its children. A register, a
  constant or a signal of another unit ends the walk.
- **Segment.** The nodes of one key, in topological order. A strongly
  connected component (a real comb loop, possibly through a child) is one
  node that iterates to a fixed point, as it does today.
- **Summary.** For each output port, the key of its writer. It is the only
  thing a parent reads of a child, and it becomes part of the parent's unit
  key (modular-compilation.md, "Inbound facts and summaries"). It changes only
  when an edit changes which inputs reach which outputs combinationally.

Grouping by exact key is what makes the split independent of how a parent
connects the unit. Every output of a segment depends on every input of its
key, so a parent that wires an output back to an input makes a cycle only if
the logic has one. Merging two keys would create cycles that are not in the
design, so the granularity is not tunable.

Measured on rocket-chip lowered as written (every port keeps its storage and
its copy, so this overcounts: copy aliasing removes most port copies): 7,112
segments over 554 instances with comb logic, 55,283 nodes. Most nodes are in
a few segments (Rocket: 3,800 of 4,479 in one, DCache 2,650 of 3,191) and the
tail is small: 155 instances have one segment, and the largest counts are
Frontend 212 (201 of them one node), PTW 149, DCache 129.
`~/.cache/clotho-prof/scripts/segments.py` computes this.

## Execution

**Step 1, segments in today's scheduler.** Each segment of each instance is a
comb group of its own: it subscribes to what its members read from outside
the segment, and the scheduler is unchanged. Landed. Keys there are the
signals an instance's candidates wait on that another instance writes, or
that a comb process of the instance left out of fusion (one on a cycle)
writes; a register ends the walk.

Measured on rocket-chip, tier 0, one pinned core: the 4-state run went from
49.6 s to 35.0 s (instructions 235G to 119G, L1d misses 8.5G to 6.3G, branch
misses 0.89G to 1.0G), and the 2-state rewrite from 174.5G to 114.2G cycles.
Rocket's segments are 31 groups; it is not run once per cycle (30 group
activations a cycle, 7.9k instructions a cycle against 37.0k), because
subscription order is FIFO by event arrival, not topological: a segment woken
by a register commit can run before a child its other input depends on.
Step 2 removes that.

**Step 2, settle.** A segment is no longer woken. A writer that is not comb
logic (an NBA commit, a procedural store, a testbench) sets the dirty bits of
the segments that read the signal, a constant mask per input port at instance
base plus a constant. One settle pass in the active region runs the dirty
segments in static order, each at most once; a segment that ran marks the
segments downstream of what it changed. A parent's segment calls its
children's segments in place, so the whole design's comb logic is one call
tree under the top. A signal with an edge waiter (a derived clock, a reset)
keeps its wake, served by the segment that writes it; every other comb store
is a plain store, with no change test, no port lookup and no
`clotho.store.bound`.

**Step 3, records.** With wakes only for real waiters, the record shrinks to
a hot header of input bindings, and a singleton unit addresses its state
absolutely (records.md, to be written).

## Open questions

- The tail of one-node segments costs a call and a dirty test each. Step 1
  measures it; the key can't be coarsened (above).
- A level-sensitive process whose store is an NBA (`always @* q <= d`) is
  neither comb node nor clocked; it stays event-driven until it has a
  treatment of its own.
