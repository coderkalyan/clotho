# Static combinational schedule

Status: step 1 landed (compute_fusion_groups, ir/llvm/Groups.cpp); step 2, direct
notification, landed (compute_direct_signals, ir/llvm/Analyses.cpp; Events.cpp);
step 3 is design.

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
Rocket's segments are 31 groups at 30 group activations a cycle, but after
the split no comb group of the design runs more than twice a cycle, once per
clock edge: repeat runs are at most 3k of 163k instructions a cycle. A
rank-ordered settle (a bitmap of pending groups popped lowest rank first) was
built and measured: 33.3 s against 35.4 s for step 1 alone, so it was not
kept. Ordering is no longer what costs; finding the readers is.

**Step 2, direct notification.** Next section. Measured on rocket-chip, tier 0, one pinned
core, against step 1 alone: instructions 119.4G to 114.8G, L1d misses 6.3G to 5.6G, branch
misses 1.00G to 1.13G, and time 34.8 s to 38.9 s (best of two each). `clotho.store.bound`
calls per cycle on the 2-state variant went from about 200 to 20, and the instance
records from 2,135,736 to 529,520 bytes (627 records). More instructions are not what slows
it: see "What it costs".

**Step 3, records.** With notification in code, the record shrinks to a hot
header of links and bindings, and a singleton unit addresses its state
absolutely (records.md, to be written).

## Direct notification

A **static subscription** is a schedule group's permanent wait on (signal,
edge), edge being any change, posedge or negedge, from a process
`subscribed_statically`. Which groups those are is fixed at compile time and
is the same in every instance of a unit, so the writer can reach them in code
instead of through the signal's port struct and its static waiter list
(`clotho.wait.static`). The port structs are most of the instance records
(rocket: 9,784 of about 136 bytes), and walking them is the dependent loads
that miss.

At a store to a **direct** signal (below), after the change test, the writer
computes the **facts** of the write -- changed, posedge, negedge, from the old
and new least significant bit as LRM Table 9-2 says (`emit_edge_facts`) --
and notifies along the instance tree:

1. **Own instance.** Each group of the writer's instance subscribed to (s, e)
   whose fact e holds is woken at its wake slot, the record's wake base plus
   the group's ordinal, as the static scan wakes one entry.
2. **Down.** If s is the storage a child port is bound to, the writer calls
   the child unit's `inputs_changed(child record, port, facts)` for each such
   child; the parent's record holds each child's record. The child does 1
   for its own groups subscribed to that port and 2 again for its children.
3. **Up.** If s is the writer's own bound port (the parent's storage), the
   writer calls its **parent link** from its record: the parent unit's
   `child_changed` for that child slot, with (parent record, port, facts).
   That does 1 for the parent's groups, 2 for every other child bound to s
   (a sibling), and 3 again if s is the parent's own bound port.

Every function is unit code, and every index in it -- group ordinal, child
slot, port -- is the unit's, so instances keep sharing one body. A NBA block
commit is unit code too and notifies the same way.

The notification happens at the store, when the static scan would have run,
so the order of wakes is today's.

### Direct and generic signals

A signal is direct when everything that writes it and everything subscribed
to it is structural, reachable along the tree from its owner:

- every subscription to it is static (no `@`/`wait` of a procedure, no
  `waits_at_head` process, no virtual-interface waiter, no `<= @` trigger,
  not a declared `event`);
- every process that writes or subscribes to it belongs to its owner's
  instance or to a child whose port is bound to it (no hierarchical
  reference, no virtual interface, no body of no instance);
- it is a packed scalar written only by unit code: no array, aggregate,
  container or string (their NBA commits are root code), no intra-assignment
  NBA target (`<= #d`, committed by root), not a `ref` or pointer actual.

Everything else is **generic** and keeps today's port, list and scan.
Because units share code, the decision is joined: a position of a state type
is direct only if it is in every instance, and a child port and the parent
signal bound to it are direct only together, iterated to a fixed point. A
child edit that adds, say, a hierarchical reader can therefore change its
parent's code; that is an inbound fact like the others
(modular-compilation.md, "Inbound facts and summaries").

A group subscribed to a direct signal is a schedule group of one row: rows
share one wake slot and a dispatcher in root, which unit code cannot name. So
instances that wait on the same direct clock are woken one by one instead of
as rows of one group; what that costs on a wide clock is measured, not
assumed.

### What is built

`compute_direct_signals` decides it before the schedule groups, as a union-find: a node is
a signal by its position in its state type and unit, a port by its binding index in its
unit; a port is joined with the signal it is bound to; a class is generic if any node in it
is. Whatever is not a packed scalar, is a pointer actual, a dynamic or virtual-interface
waiter or trigger, an intra-assignment target, or is used in a way notification does not
know (anything but a read, a plain store or a static subscription), is generic, and so is
a signal a body of no instance or a hierarchical reference writes or subscribes to. A unit
whose instances disagree about what a location wakes (a port that aliases another in one
instance only) is made generic whole.

A location is a signal of the unit (its declaration index) or a binding (its index). Per
location a unit has `notify.<location>(record, facts, skip)`: the groups of the instance
subscribed to it, each woken as the static scan wakes one entry (test the wake word, set
it, push the slot's handle), then the children below it with `inputs_changed(child record,
port, facts)`, except the one in slot `skip`. A write through a port then calls the parent
link, `child_changed.<slot>(parent record, port, facts)` of the parent's unit, which calls
the notify of the signal in the parent with `skip` the child's slot and, if the signal is
the parent's port too, goes up again. A record gains one field per child a change is passed
to and, if one of its ports goes up, the link (function and parent record).

A group subscribed to a direct signal is a schedule group of one row. The seed still
gives it its handle and announces the subscription to the trace checker, and a direct wake
reports the change and the wake with the signal's storage.

A direct signal's port keeps only the dump-var index and the shadow slots of a nonblocking
target, and disappears when nothing is left; the canonical port of bound storage
(mask, every bucket, every id) is what generic bound signals keep. On rocket 39,664 signals
are direct (15,739 subscribed); of the rest, 139 are memories and aggregates (87
subscribed), 1 has a dynamic waiter and 97 are written or subscribed to by what notification
does not reach (hierarchical references, bodies of no instance; 81 subscribed).

### What it costs

Instances that waited on one clock were rows of one schedule group, woken by one entry and
run by one dispatcher; direct notification wakes them one by one. Rocket-chip runs fewer
instructions and misses less, and takes longer (above); branch misses are up. What the extra
time is spent on is not isolated yet, and the shared-row dispatcher is not an option
for a group of a direct signal, since unit code cannot name it.

## Open questions

- The tail of one-node segments costs a call and a dirty test each. Step 1
  measures it; the key can't be coarsened (above).
- A level-sensitive process whose store is an NBA (`always @* q <= d`) is
  neither comb node nor clocked; it stays event-driven until it has a
  treatment of its own.
