# Modular compilation

Status: steps 1, 2a/2b/2c and 3 are on this branch (2d, lowering a specialization
once, is not): layout, records,
groups, functions and tasks are lowered once per unit (3a-3c), each unit has
its own LLVM module named by the unit with the instance glue in root, root's
per-instance work is tables behind loops (3e), and the
gate test passes. The frontend's output
is a `Design` (src/ir/Design.h) with one unit per specialization wherever its
instances lower identically, which `flatten` expands back into the flat module
the backend consumes (`clotho run --stat=units` reports what is still split:
none on rocket-chip, nor on a design whose instances print `%m`, report through
assertions and build covergroups). The frontend still lowers every instance, and
the whole-design analyses still decide the layout; `module-split.md` describes
the LLVM-level partition. An instance's own path is read through `inst_path`,
the address of a borrowed constant string held in the instance's record; it
costs a body nothing until a report fires.

Goal: compile an SV design as a composition of small units, so compilation can
be incremental, cached and parallel. The aim is an architecture whose unit
boundaries follow SV semantics, not a compile-time speedup of the current
pipeline. The speedup follows from the boundaries.

## Where the pipeline is today

Every stage up to and including LLVM IR construction is one whole-design pass:

- slang parses with `singleUnit` and elaborates the whole design.
- Lowering walks every elaborated **instance** into one flat `ir::Module`. A
  definition instantiated N times is lowered N times; `getCanonicalBody` is not
  used. Signal, process, function and scope ids are positions in design-wide
  tables and appear verbatim in IR bodies.
- `analyze()` runs whole-design fixpoints (may-z, undriven, pointer arguments)
  whose results decide state layout.
- The backend builds every LLVM module in one serial pass: the groups and the
  functions and tasks of an instance, and the commit functions of the NBA
  blocks they register, go into the module of its unit, and the code of no
  instance (a package's, `$unit`'s), initializers and the seed loop stay in root.
  Optimizing and generating the code of each module is parallel, in `run` and
  in `build` alike (module-split.md): `build` writes one object per module and
  lld links them.
- Nothing is cached.

The partition is drawn after every whole-design decision, so no stage above
LLVM can be incremental, and the LLVM units are not a function of their own
source: a reader added in one module changes the wake code of another, and
global ids leak into unit code as immediates.

## Granularity

What decides a module body's meaning is its definition, the definitions it
imports (packages, classes, `$unit`), its parameter values, the
specializations of the interfaces on its interface ports, and whatever
elaboration injects (`bind`, `defparam` and configuration targets). Elaboration
computes exactly these (LRM 3.12, 23.10.4); an instance's name, where its ports
lead and who references it are context.

That tuple is slang's `InstanceCacheKey` (definition, parameter values, type
parameters, interface port keys). slang refuses to share a body in exactly the
cases where context leaks into it: targets of `defparam`, `bind` or a
configuration, and bodies with upward hierarchical names.

| Level | Role |
|---|---|
| File | Parsing only. |
| Specialization (slang canonical body), package, `$unit`, class specialization | **Unit**: the grain of lowering, code, caching and parallelism. |
| Instance | Data (state storage) and bindings. Never code. |
| Design | Link: hierarchy, bindings, global numbering, scheduling plan. |

Rejected grains:

- Files carry no semantics; macros cross files within a compilation unit.
- An unparameterized definition compiled like a template: type parameters and
  generate constructs change structure, so there is no single body to compile.
- Instances: code grows with instance count, every copy is a separate cache
  entry, and N copies of one body cost instruction-cache pressure at run time.
- Processes: a process's code is loads, stores and wakeups against its unit's
  layout (field offsets and slot shapes over every signal the unit declares,
  scheduling-flag and wait-queue slots, the wake code of every sibling that
  reads what it writes, calls to the unit's functions). An edit to a module
  usually changes that layout, so a per-process boundary buys no reuse, and
  making each process independent means one relocation per signal access.
  Splitting a large unit into several LLVM modules for codegen parallelism stays
  available underneath the unit.

No stage compiles per instance. Everything that differs between instances of one
specialization is data: the instance name (`%m`, VCD scopes, report banners),
bindings, RNG seeds, and covergroup and assertion instance records.

## The boundary

LRM 23.3.3 splits every cross-unit edge into one of two kinds.

**Value flow.** Input and output ports: "each port connection shall be a
continuous assignment of source to sink". 23.3.3.7 also makes it "permissible
to merge" the nets on the two sides, and Clotho binds a value port wherever one
storage can stand for both (below); what is left is a process in the parent's
unit, reading or writing the child's port, which composes through the
scheduler.

**Name binding.** A ref port is "treated as hierarchical references to the
variable to which it is connected"; an inout is a bidirectional connection;
connections of user-defined nettypes on both sides "shall be merged into a
single simulated net"; an interface port is connected to an interface instance.
Hierarchical references, package items and `$unit` items are bindings too. A
unit imports a binding by name; the link step resolves it per instance. Binding
composes through the linker.

**Bound value ports.** An input or output port whose definition allows it
(`Lowerer::value_port_bindable`) holds no storage of its own: it is a bound
port, like an inout, and the parent binds a signal of its own to it. That
decision reads the child's definition only, never a connection, so every
instance of a definition is bound alike and its unit's IR does not depend on
how any parent connects it. The parent binds the connected signal itself when
the connection is that whole signal of the port's type, and otherwise a
temporary of its own (`<port>$port`), written or read by the port copy that
was there before; an unconnected port binds a temporary too. The parent's IR
depends on the child's port declarations, as it already did. A port stays
storage of the child's, copied, where one storage cannot stand for both sides:
a program's or an interface's port, a select port, a non-integral type, a net
that resolves, pulls or delays, an input something else drives, a forced input
variable. A port the child declares and its parent supplies is still listed in
its scope, as a second name of what its parent binds (`InstanceScope::aliases`).
A design lowered as written (`lint`, `synth`, the debugger's `--as-written`)
and an editor's partial design bind no value port.

Facts from outside a definition would otherwise reach its code, and each has
its place:

- What its storage is, for a bound port: the child's code reaches whatever
  signal each parent binds, and any of the owner signal's facts it read would
  make the instances' code differ, so that a new instance or a parent's edit
  changed the child's module. A signal a port is bound to (`Module::port_bound`,
  the backend's `uniform`) therefore has one shape and one port layout whatever
  it is: the z word its type allows (as a `ref` actual has), a wake mask, every
  wake bucket, every id and the dump-var index in its port, and `code_key`
  names the binding alone. What a given instance lacks there (a bucket nobody
  subscribed to, a `<= @` trigger, a dump) is null, no_id or -1 in the record,
  tested at run time.
- Which edges anything waits on, for a signal a child port binds: the child's
  waiters subscribe to the parent's signal, so the parent's wake code would
  depend on its children's waits, and through a chain of ports on its
  grandchildren's. Every writer of a bound signal, the owner's code and the
  child's alike, serves all three edges (any, posedge, negedge) and whatever
  else a port may name: a store tests whether its value changed and whether
  the port's wake mask (the buckets, `<= @` triggers and dump this instance
  has) is nonzero, and only then calls one shared function per module
  (`bound_store_fn`) with the LSB planes, which classifies the edges and wakes
  what the mask names. The code then depends on "bound to a port", a fact of
  the units themselves. Against serving only what each instance's waiters need
  (which shares no code between instances bound to different signals), the
  rule and the canonical z words cost 1–2% of run time on rocket-chip, 10–13%
  on Hazard3 and about 25% on cv32e40p, both tiers; on cv32e40p the z words
  are about 5 points of it, the rest the change test every store to bound
  storage makes and the shared wake function.
- Whether a port is forced or procedurally assigned (LRM 10.6) from anywhere:
  a forced input variable keeps its storage. The frontend joins it over every
  instance of a definition (`forceable_`, see "Known leaks"), and it becomes a
  summary entry of the definition with the others (Inbound facts and
  summaries).

## Invariants

1. A unit's IR, and later its object code, is a pure function of its key. No
   design-global index appears in a unit's IR; global numbering exists only at
   link time.
2. Whole-design work reads unit summaries and the hierarchy, never unit bodies.
3. A fact a unit's context imposes on it (an outside writer, a `force` from
   another unit, a waiter on an exported signal) is either data the unit's code
   reads at run time, or an entry in a small explicit summary that is part of
   the unit's codegen key. Facts are joined over every instance of the unit:
   code is shared, so it must be correct for all of them.
4. A specialization's layout depends only on the specialization and on the port
   facts in its summary. Virtual interfaces and body sharing both rely on this.

## IR shape

`ir::Design` (src/ir/Design.h) is the frontend's output:

```
Design
  pool       InternPool        shared by every unit until per-unit pools land
  units      deque<Unit>
  roots      vector<Root>      top-level instances, and the static instance of
                               every package, $unit and class unit
Unit
  kind, def_name
  signals    UnitSignal{SignalInfo, import, scoped}  local definitions and extern declarations
  functions  UnitFunction{Function, name, import}    ditto, with the name others import by
  processes  vector<Process>
  imports    vector<Import>
  inst_refs  vector<InstanceRef>   instances named by IfaceRef
  children   vector<ChildSlot>     the instances this body declares
  bound_ports                      ports the instantiating parent binds
  disable_targets                  UnitDisableTarget{is_task, flush_proc, name, import}
  cover_types                      UnitCoverType{CoverType, name, import}
  monitors, class descriptors, DPI exports
```

### Handles

`Signal` and `FunctionId` stay `u32` handles in instruction payloads, but they
index the unit's own tables. A handle whose entry carries an import is an
**extern declaration**, like an LLVM external global: its `SignalInfo` /
`Function` gives the expected shape and the import says where the definition
lives. Instruction bodies therefore keep their shape; only the table behind the
handle changes.

Every other cross-table id in a body is unit-local too: assertion monitors,
covergroup types (importable: an instance builds a package's type), `disable` targets (importable, because a remote `disable` can
name a block in another instance), and the interface instances `IfaceRef` names
(an index into `inst_refs` instead of a global scope id). `Ir::rebased` moves a
body between handle spaces through a `HandleMapper`, one entry point per
`HandleFamily`; its switch lists every tag, so a new tag carrying a handle
cannot be missed. A synchronization wait site is not a handle: it identifies a
park within its own body only.

A unit signal that is not `scoped` is storage the compiler adds to the unit
without declaring it there, such as a constant table: it is not listed in the
instance's scope, so the VCD dump does not show it.

### Imports

An import names its target by **unit-relative name**, never by the target
unit's local handle, so a unit's IR does not change when an unrelated part of
another unit does, and units can be lowered in any order. A unit's members, by
name, are what it defines plus its bound ports; its own extern declarations are
not members. A name two members share cannot be imported.

| Import | Target |
|---|---|
| `Port(k)` | Whatever the instantiating parent binds to this unit's bound port `k`: a signal for an inout, ref or merged-nettype port, or for a contribution to one (below). |
| `Member(ref, name)` | The member `name` of the instance `ref` reaches: a child's port read by a port copy, a downward or upward hierarchical reference, a package item, a package's covergroup type, a hierarchical task call. |
| `Representative(unit, name)` | The member `name` of any instance of `unit`. Supplies layout only, for a member reached through a virtual interface handle. |

An `InstanceRef` is a base followed by a path of child slots. The base is the
importing instance itself or an ancestor `n` levels up (`Up(n)`), a root
(`Root(i)`: a top, a package or a class unit), or the instance bound to one of
the unit's interface ports (`Port(k)`).

A `ChildSlot` records the child's unit, its instance name and the binding for
each of the child's bound ports, as a handle in the **parent's** space (a
signal, or an `inst_refs` entry for an interface port). Bindings belong to the
parent unit, not to an instance, so the instance tree is fully determined by the
roots and the units' child slots; an `Instance` adds only its name.

Upward references are relative (`Up(n)`), which is what lets a body that
contains one be shared once its imports are keyed on what they resolve to.
Until then such bodies, like the other bodies slang will not share, get a unit
of their own.

A `ChildSlot` also records how many of the parent's processes precede the child
(`process_pos`), so flatten emits processes in the body's source order rather
than all of a parent's before its children's.

### Contributions

A driver through an inout port stores into a **contribution**: a bound port the
driving unit declares for that driver (`io$drv0`, `io$drv1`, ... per port, in
body order), so the body is the same whether the net has one driver or many.
Contributions are part of the unit's interface, like the port itself. The store
is full width (a partial driver carries z in the bits it does not drive), and a
contribution overlaps every other driver of its net, so a net with one is
resolved as soon as it has a second.

The instantiating parent binds each contribution. A parent that reaches the
net through a port of its own re-exports the contribution as one of its own, so
nothing names a grandchild's. Otherwise the parent is the net's owner (or
reaches it by a hierarchical name) and binds it to the net itself when this is
the net's only driver, so the store lands in the net with no run-time cost, and
to a fresh driver slot of the net's owner when the net resolves; the resolver
is the owner's too. The owner's IR therefore depends on its own drivers and its
children's interfaces, never on a descendant's body. `flatten` resolves the
chain of `Port` imports to the net or the slot, so the flat module is the one
a direct store or a slot owned by the driver gave.

### Net types across ports

LRM 23.3.3.7 lets the nets on both sides of a port "take on the same type", and
Table 23-1 gives which. How Clotho reads it depends on the direction.

**Inout.** The port merges the two nets (both symbols share one signal), and the
merged **simulated net** has the type the table gives for the pair (the
external net's unless the table says internal) and the dominating net's delay.
The simulated net is a fact of the net's owner, the symbol that declared the
signal: its resolution function, the pull of a tri0/tri1 net, the strength of a
supply net and its delay are all decided there, once every port is met
(`finalize_sim_nets`), and no driver's own net type is consulted. A child never
reads it, because its drivers store into contributions the owner binds, so
instances of one specialization stay one unit however differently typed the nets
they connect to are.

`NetType::getSimulatedNetType` is the table; it agrees with all 81 cells of
Table 23-1, type and `warn` flag, as printed in the LRM. The clause leaves some
readings open, decided in `collapse_port_net`:

- A net reaches a leaf through a chain of ports, and each is one pairwise
  collapse whose external net is the net the ports above it have made: the
  table is applied outside-in with the type so far as the external type. Ports
  are met in elaboration order, an instance's before its children's and
  siblings in declaration order.
- A pair where neither type dominates (wand against wor, tri0 against tri1, a
  trireg against a wand) goes to "external" and is a `warn` cell, so a result
  that depends on the order is always reported. slang reports each port
  connection whose declared types make a `warn` cell (`net-inconsistent`); a
  pair that is one only for the type the net has taken on is reported by Clotho
  (`net-type-conflict`). iverilog resolves such conflicts between siblings in
  favor of the later port, which the LRM does not require.
- A uwire never reaches an inout collapse (slang rejects it on either side). An
  interconnect net merges with the other net's type (23.3.3.7.1), but Clotho
  models none, so one that declares a signal fails at its declaration.
- A simulated net of a type Clotho does not model (a trireg that dominates)
  fails loudly, and so does a net delay on a collapsed net that dominates its
  owner, which would need the declaring module's time unit.

**Input and output.** 23.3.3 makes the port "a continuous assignment from source
to sink", and 23.3.3.7 only calls merging the two nets "permissible", so either
is conforming, and where the LRM allows both behaviors Clotho takes the cheaper.
A bound value port (The boundary) is the merge, made only where it cannot be
told from the copy: the two sides are of one type and both nets or both
variables, a net on the child's side is a plain wire or tri with no delay and no
other driver, and a net the child drives is the parent's only driver of it. The
one difference left is the one 23.3.3.7 leaves open: a `force` of one of two
merged NETS reaches the other, as it would in a simulator that collapses ports.
A variable has no collapse (LRM 10.6.2 forces the variable alone), so a forced
port variable, a forced parent variable on an output, and a net facing a
variable keep the copy. Elsewhere the sink net keeps its own type and resolves
its drivers, the port copy among them, as that type says. What the LRM attaches
to not merging is warnings: Table 23-1's `warn` cells are slang's, for a port of
any direction, and 23.3.3.6 asks for one when a uwire is on either side of a
port whose nets are not merged (`uwire-port-not-merged`); a uwire port is never
merged.

### Copy aliasing

A continuous assignment that copies one whole signal of a unit into another of
the same packed type (`wire b = a;`, `assign io_out = x;`) is not kept as a
process. `alias_copies` (src/ir/CopyAlias.cpp) runs between partition and
flatten and makes one of the two signals a second name for the other's storage
(`UnitSignal::alias`): readers, waiters and imports by name of the alias reach
the storage directly, and the copy process is gone. Generated by Chisel and
other tools, such copies are a third of rocket-chip's processes.

An alias is exact, not an approximation. The copy holds from time zero (LRM
10.3.2) and every update of the source is followed by the copy's evaluation, so
the name that loses its storage has the other's value and edges at every point
a process observes; that is one of the orders LRM 4.7 allows, the one in which
the copy runs at once. The conditions keep it exact:

- The copy is the only write of the target anywhere: no other process or
  function of the unit writes it, no other unit writes or forces it through an
  import, and no child port binds it. A `force` or a procedural `assign` of
  the target gates its drivers, so its copy is not a pure copy.
- The copy is a plain continuous assignment: no delay, no strength-dependent
  resolution, no conversion. always_comb, whose first evaluation follows the
  start of every procedure (LRM 9.2.2.2), and a program's continuous
  assignment, which runs in the Reactive region (LRM 24.3.1), are excluded.
- A port never becomes an alias. The target becomes a name for the source's
  storage unless it is a port; then the source becomes a name for the
  target's, if the source is internal, written by nothing outside the unit,
  and of the same net-or-variable kind, so the shared storage powers on the
  way the source would have.

Time zero is where the order shows. An alias has its target's value from power
on, before any process starts, so where the two names would power on
differently (an initialized variable, an undriven net), a process waiting on
the alias sees no time-zero change of it. That is the schedule in which the
copy runs before any process waits, which LRM 4.7 allows, and the one iverilog
13 shows for such a copy.

An alias keeps its scope entry (`InstanceScope::aliases`), so the VCD dump
lists it on its target's identifier code (LRM 21.7.2.3). Which members other
units write is the one fact from outside the unit the pass reads; matched by
name, it can only block an alias, and it belongs with the inbound facts below.

### Unread logic

A process whose only effect is storing into signals nothing reads is not kept.
`remove_unread_processes` (src/ir/UnreadProcesses.cpp) runs after copy aliasing,
per module unit, as a mark from the signals that are read:

- Roots: the unit's ports, every signal another unit names by an import (read
  or written, matched by name), every signal a child port binds, the clocks of
  the unit's assertion monitors, and everything a function of the unit names.
- A process stays when it has any effect but a Store / StoreNb into a local
  signal. A candidate has nothing else but pure instructions (`TagInfo::pure`)
  and member selects, no loop, and is an initial block or an always block that
  waits or is a continuous assignment (one that never finishes keeps its hang).
  A process that stays reads what it loads, waits on or names in a side table.
- A signal is read when a staying process reads it, and a process that stores
  into a read signal stays and its reads count. What is left is deleted.
- A local internal signal that is not read and that no staying process or
  function names (directly or through a copy alias of it) is dead
  (`UnitSignal::dead`): flatten gives it no flat signal, so it has no storage
  and no scope entry. On rocket-chip that is mostly Chisel's unread wires and
  constants, about a third of the design's state. A signal a staying process
  still stores into keeps its storage.

LLVM cannot do this. The storage escapes into the runtime and into other
units' bindings, a store's own change check loads the old value, and what a
deleted process saves is mostly its subscription and dispatch, which the
scheduler holds as data. Deleting a process shifts the design-wide index the
processes after it draw their random seed from; LRM 18.14 fixes no seed values,
and the result is still the same on every run of the same source.

The pass runs only for `build` and `run`, and not for a design that calls
`$dumpvars`, whose whole-design form reads everything, nor under `--as-written`,
which the debug adapter passes so a debugger sees every signal, and which also
keeps every input and output port's storage of its own (The boundary). `lint`,
`synth`, a poisoned design and an editor's partial one keep every process as
written. Not yet: a port read by no parent (the per-port "read" fact of the
summaries below), and a store into an unread signal inside a process that stays.

## Inbound facts and summaries

Each unit gets a summary computed from its body alone: per port and exported
signal, whether it is read, written, waited on, forced or may carry z (and how
z propagates from input to output ports); the combinational dependencies from
input to output ports; the runtime features it uses; and its calls to imports.
The link step solves the cross-unit fixpoints over the instance graph using only
summaries, and hands each unit the joined facts its instances impose on it.

Decisions that today change IR in other modules at lowering time move to
codegen, keyed on those facts: `forceable_` writer gating, nets resolved with
drivers outside the unit, `events_merge_`, `WaitedProps` notifier fields in
class layouts, and `assert_control_used_`. The IR then stays a function of the
unit, which is also what the no-IR-rewriting rule asks
(synthesis-and-lsp-scoping.md §2).

## Code generation

- Unit code is instance-relative: it addresses storage as instance base plus
  offset, never through per-instance symbols, singleton units included, so a
  unit's code does not change when it gains a second instance. The
  constant-anchor form measured faster under FastISel on picorv32
  (module-split.md); recovering that belongs to a later whole-design `-O` tier.
- No inlining across units. Processes fuse within a unit, and a unit's group is
  one function taking the instance's record; the groups of several instances
  that wait on the same events are the rows -- (unit function, instance
  record) pairs -- of one schedule group, run by one dispatcher, with no
  member-count caps. Merged cross-instance bodies can return in a flattening,
  LTO-style `-O` mode without changing units. A group of one row is run by its
  unit's entry directly: the scheduler's handle for it is the address of the
  process's wake slot, and the drain hands the entry that slot and the instance's
  record, which it finds beside the entry in a root table, so no code of root is
  per instance (see "The instance record").
- Function and task signatures are uniform: the process-control and home
  parameters are always present and `ref` epoch handling never depends on
  callers, so no other unit's code changes a unit's signatures.
- Root holds link glue only: instance storage and records, binding tables, the
  scheduling plan and global numbering as tables.

### The instance record

Every instance of a unit, a static unit's single instance included, has a
record the unit's code receives as its first argument. It holds what differs
between instances:

- bases of the instance's state and NBA shadow, and the index of its first wake
  slot (below);
- bases of its ids in design-wide spaces (VCD variables, NBA blocks and
  buffers, triggers, RNG seeds), so code adds a unit-local ordinal;
- its hierarchical name (`%m`, banners, covergroup scope), held as a borrowed
  string handle: `inst_path` reads it at no cost and nothing owns the value, so
  consumers read it in place (a display argument, a banner piece the runtime
  joins when it reports, a concatenation part) and copy only where they need a
  string of their own;
- its deferred-assertion generation counters, one per process it owns: a group
  bumps its counter at each activation and tags the reports it queues with it
  (LRM 16.4.2), so the counter is a field of the instance, not a global of the
  group;
- the design-wide index of each process it owns (its control block, its random
  stream's seed) and the index of its program instance (LRM 24.3, `$exit`);
- the flat ids of the `disable` targets and covergroup types it declares, which a
  unit's code names by position (a hierarchical `disable` of another instance's
  block, or a covergroup of one, still names a symbol of that instance);
- the DPI scope index of each `context` import it declares (LRM 35.5.3), which a call of
  the import sets as the current scope for its duration: a unit's code reads it by the
  import's position, so it names no scope and the unit's instances still share it
  (docs/design/dpi-c.md, "Scopes");
- one binding per extern declaration: the address of an imported signal, the
  record of the instance that owns it (only carried, into a deferred write's
  record) and the address of the signal's **port** in that record, and the record
  of an imported function's instance (landed); the record of an instance an
  interface port or `inst_refs` entry names (not yet);
- one **port** per signal that has anything for a writer: the address of each static
  waiter list and the base, length cell and capacity of each dynamic bucket, its
  ids in the design-wide id spaces, its dump-var index, the address of each of its
  shadow fields and the heads of its virtual-interface waiter lists. A port is a
  struct whose elements are a function of the signal's facts alone, so code that
  writes a signal of another unit reads the port through its binding and names no
  offset of the owner's record: what the owner gains elsewhere (a process, an
  event, a covergroup, an assertion, another signal) moves the port inside the
  record and changes no one else's code. The ports of a state type are the same
  for every unit of it, which a virtual interface relies on. What does still reach
  a parent's code is the set of lists a signal it writes has (a new waiter on an
  edge of a port): an inbound fact, joined per unit until step 4;
- the waiter queue of each `expect` its unit declares (LRM 16.17), as the address
  of a root global `{ count, parked handles }`: the wait and the wake of the
  statement are both unit code and read it here, so neither names a monitor's
  design-wide number (and two instances of one unit do not share a queue).

The scheduler's per-process data is not in the record but in root tables indexed
by **wake slot**, so that what a wake touches is dense (measured on rocket: the
records were 3.4 MiB, and their ports, wake pairs and masks took half of all L1d
misses). An instance's processes take consecutive slots from the record's wake
base, at their def-local ordinals:

- `clotho.wake`: `{ wake word, handle, entry, record }` per process, the word
  every waker tests and sets, the handle a static list pushes and, for the front
  of a thunk group, the entry the drain calls and the record it hands it, in the
  line the waker has just written;
- `clotho.wake.mask`: the own and group trigger masks of a guarded group's
  processes, in a design that has one;
- `clotho.wait.static`: every static waiter list, `[count, trigger bits,
  slot...]`, constant data in subscription order. A port holds a list's address.

A slot index is a design-wide number, so unit code only ever adds an ordinal to
the base its record holds, as it does for its other id spaces.

Today's per-definition `@clotho.inst.<hier>.ctx` (StateLayout.cpp) is the
seed of it; the `abs_id` / `idval` relocations (gone: ids are record fields) and constant anchors in unit
code go.

## Staging

1. **IR containers and the flatten adapter.** `Design`, `Unit`, imports and
   child slots, plus `flatten(Design) -> Module`, which expands units into
   instances and reproduces the flat module the backend consumes today. The
   adapter is per-instance only on the backend side, as the backend already is;
   in step 3 it stops copying bodies and keeps only the instance expansion.
2. **Lowering per specialization**, in four sub-steps that each keep the suite
   and the perf corpus simulating identically:
   - **2a, partition (landed).** The Lowerer records which unit owns what
     (`UnitOwners`), and `partition` (src/ir/Partition.h) splits the flat module
     it lowers into units: one per instance, one per package and `$unit`, and a
     glue unit for what belongs to no unit yet. Every reference across units
     becomes an import by name. `flatten(partition(m))` reproduces `m` up to
     numbering and process order within a body.
   - **2b, merge (landed).** partition gives the instances of one
     specialization (slang's canonical body, `note_specialization`) one unit
     wherever their whole subtrees lowered to identical unit IR, and keeps the
     rest apart, so the merge is correct by construction whatever leaks remain.
     `--stat=units` reports the specializations still split and their first
     difference. On rocket-chip, 558 instances become 266 units with none
     split; the leaks below show up in constructs RTL like it does not use.
   - **2c, instance-independent bodies.** Remove the leaks below until no
     specialization stays split. Landed: a subroutine's static locals and a
     class's static properties belong to the instance whose body declares them
     (`Lowerer::home_of`), whichever instance's code reaches them first
     (`a.f()` from the parent), named under that instance; their declaration
     initializers close into a PreInit process of it rather than of the
     caller. A body reached across tops keeps them with the caller. An interface
     instance declares the statics of its subroutines with its other signals,
     and runs their initializers in its own PreInit segment, whether or not
     anything called them there: a virtual interface handle runs one instance's
     body against any instance's record, so the instances of one interface
     have to agree on layout and on start values (`declare_interface_statics`).
   - **2d, lower once.** The Lowerer lowers each specialization's canonical
     body only; per-instance lowering and the comparison go.
3. **Backend per unit.** Code is a function of (unit, inbound facts, config);
   root becomes link glue. Gate: an edit to one definition changes only that
   unit's object bytes and root's, checked by compiling a design twice with one
   definition edited and comparing per-module bitcode. Sub-steps, each keeping
   the suite and corpus simulating identically and measured for speed:
   - **3a, one layout per unit.** flatten records which unit instance every
     flat signal, process and function came from (`Module::unit_instances`).
     Slot facts (may-z and the other z-storage causes, NBA staging flags) are
     joined over a unit's instances, so all of them share one state and shadow
     type; power-on values stay per instance. A unit's storage the scope does
     not list (driver slots, constant tables, assertion state) moves from the
     root struct into the instance's.
   - **3b, instance records.** Every unit instance gets a record; unit code
     addresses its own storage, ids and name through it and other units'
     storage and instances through its bindings. Landed so far: every
     instance scope has a record, and a fusion group addresses its own
     storage, shadow, sched flags, wait buckets, dump-var index and NBA block
     ids through it (block ids at the record's field for the function's
     def-local process ordinal). A signal outside the instance (another
     instance's, a package's) is reached through a binding: two record fields
     per extern declaration of the unit (`InstanceScope::externs`, in the unit's
     order), the address of the signal's storage and the record of the instance
     that owns it, filled at startup. A write through one wakes the owner's
     readers from the owner's record (buckets, trigger bits, shadow, dump-var
     index), exactly as an access through a virtual interface handle does, so
     what it needs of the owner is data and not a symbol. Two declarations of
     one instance can name one signal (an inout port and the contribution a
     child drives through it); the first stands for both, so instances whose
     declarations alias differently do not share code. The ids of its signals in
     design-wide spaces (array, aggregate, container, string and intra NBA
     buffers, `<= @e` triggers) are record fields at def-local ordinals, filled
     at startup, and the sets they index are joined over a unit's instances;
     the dump-var base was a field already. A signal of no instance keeps its
     immediates. The name (`inst_path`) is a record field, the address of the
     instance's borrowed path handle (a constant of root), so code of a unit
     reads its instance's name and bakes none.
   - **3c, code once per unit.** Each unit's processes and functions are
     lowered once from the unit's IR, taking the record, into the unit's module.
     Fusion runs within a unit; groups spanning instances become dispatch
     table rows. `share_twin_groups` and outlining go. Landed: fusion groups
     are formed per unit (`compute_fusion_groups`,
     ir/llvm/Groups.cpp). A group is a list of def-local process ordinals,
     the same in every instance and never mixing instances, decided on the
     unit's processes and facts joined over its instances, never on an
     instance's context. A thunk group is a function taking its instance's
     record, a row; the rows of the groups that wait on the same (signal,
     edge) set, in any instances, share one subscription as a schedule group,
     whose entry (a dispatcher in root, or in the unit module for one row)
     owns the flag, runs the rows and re-arms. Each group is lowered once, from
     the first instance whose imports are alike (`code_key`: which bindings
     alias, and the owner and position of what each names, except an event
     port, which is only its declaration), and every other
     instance gets a row of that function with its own record, plus NBA blocks
     of its own signals; a coroutine ramp takes the record as its first argument
     too. `merge_twin_bodies`, `share_twin_groups` and
     `SimulationConfig::outline` are gone. A lowering that bakes something of the
     instance it ran for (a symbol of its storage or wait buckets, a call of a
     function that is its instance's own, a disable target or covergroup type of
     another instance) taints itself and each
     instance lowers its own; `--stat=unit-code` reports unit groups, functions
     emitted and what stopped sharing. Comb fusion stays within one instance
     (combchain regresses; accepted until fusion across instances is revisited).

     A function or task of an instance takes that instance's record as its
     first argument and addresses the instance through it, as a group does:
     its own storage, shadow, ids, wake buckets and dump-var index from the
     record, another instance's signals through bindings. One that belongs to
     no instance (a package's, `$unit`'s, a virtual interface body) takes the
     root state, which nothing reads, and addresses absolutely. A direct call
     passes the callee's record: the caller's own when it is the same
     instance, else the one its function binding holds (one record field per
     extern function declaration of the unit, `InstanceScope::fn_externs`,
     filled at startup like a signal binding), so a call into another instance
     names a function and never a record. A virtual call cannot name it, so a
     vtable entry of an instance's method is a root thunk of the same signature
     that does, and a `$strobe` / reactive body, a fork child, an exported
     subroutine and the `$monitor` body (`rt_monitor_set` takes it with the
     ramp) carry theirs. A subroutine that stages a nonblocking write registers its
     blocks like a group: the first block id is a record field at the subroutine's
     ordinal in its unit, and the instances that share it register the same blocks
     for their own signals (a signal of another instance through the binding that
     names it).

     The functions and tasks of a unit are lowered once too, into the unit's
     module (`lower_subroutines`, ir/llvm/Families.cpp). The ones of the
     instances of a unit that lower alike are a family: the first to be lowered
     is its function, and the others are that function, each called with its
     own instance's record. What decides a family is its key
     (`subroutine_key`): the unit and the function's ordinal in it
     (`InstanceScope::fn_locals`), the code key of the instance (above, and
     which function bindings alias), what the design says of the function
     rather than of its body (the home region its parks answer to, the random
     stream it owns, the program a `$exit` in it ends), and the functions it
     calls as declared, each with whether it may finish. Callers are lowered
     after their callees (the order of the call graph's strongly connected
     components), so a key names its callees as they were settled: instances
     whose calls land in one function match, instances whose callee was lowered
     apart do not. A cycle of subroutines (a strongly connected component of the
     call graph) is one family: its key is its members' keys in the unit's order,
     each naming the members it calls by their place in the cycle, and the cycle is
     lowered once, all of it or none (a taint in any member keeps every member
     per instance); a cycle with a member of another instance is not shared. A group's key
     names the functions its processes call the same way (`group_key`), which
     is what lets a group that calls a function of its instance, or of the
     instance a binding names, share like any other; a call of a function that
     stayed one instance's own taints the group. A function that is not
     shared is lowered as it was, into its unit's module like every other, and
     `--stat=unit-code` counts the subroutines of multi-instance units, the
     functions emitted for them and what kept each per instance: a
     disable target or covergroup of another instance, a call of such a
     subroutine. The instance a process, a control block, a random
     stream or a `$exit` names is a record field (process indices, the program
     instance) read by the instance's own code, so none of them splits a family; a
     `$exit`'s relation to the subroutine's own instance is in its key. Measured:
     rocket-chip has no function or task in a multi-instance unit (0 of 0; its
     1021 groups of multi-instance units are as many functions as before), so
     the suite's twin designs are what covers shared subroutines; the perf
     corpus runs the same instructions as before, picorv32 1.2% fewer, since
     its testbench's tasks now sit in the module of the code that calls them
     and LLVM inlines them there.

     An event object is instance data reached through its variable: a declared
     event is bound to its own object when the design starts, and code reads the
     handle, which is the object's address, from the variable's storage -- the
     instance's own through its record, an event port's through its binding. So
     no unit's code names an object. The object's VCD index and its trigger id
     are fields of the object, so neither is code. Every `$dumpvars`
     registration, an event's included, is a row of one function of root
     (`vcd_register_fn`) that walks the design's scope tree, the link glue that
     owns the design-wide numbering, so no unit's code names a dumped signal of
     any instance.

     The taint list is a claim that the lowering of one instance is the lowering
     of all, and the frontend's equivalent (partition merging) compares, so the
     backend is checked too: `SimulationConfig::verify_shared_code`, on with
     `CLOTHO_EXTRA_ASSERTS` (Debug builds and CI; the suite's build passes it,
     so the whole suite runs through it) and off otherwise,
     lowers every group, function and task again for each instance that shares
     it, into a scratch module (a subroutine into a declaration of its own),
     and compares it with the shared code. What is compared is
     the printed code with the function's name, the names and contents of
     private constants, the names and bodies of struct types and the numbering
     of attribute groups normalized (`CodeText`, ir/llvm/CodeText.h), and for a
     group the NBA blocks and the record fills the sharing instance gets
     against the ones its own lowering registers. A difference, or an own
     lowering that taints, fails the build and names the unit, the group or
     subroutine, both instances and the first line that differs; the emitted
     modules are the same with the check on and off. A difference is a bake the
     taint list missed: move the fact into the instance record, or taint the
     lowering if it is genuinely per-instance (and, for a subroutine, a fact
     of how the design uses it belongs in its key).
     It found one miss: `$finish` emptied the active ring only when an earlier
     body had already made it, so two instances lowered either side of that
     body were different code (and a `$finish` in a function, lowered before
     any body, left what it had woken running). `--stat=unit-code` reports how
     many groups and subroutines were checked and what it cost.
     The check only sees a unit with two instances in the design being compiled, so
     it missed a queue named by monitor number until a test happened to instantiate
     an `expect`'s module twice. Twin mode (docs/VERIFICATION.md, `set_twin_check` in
     src/Lower.h) removes the dependence on the designs' own instance counts: with
     the check built in, every design the suite lowers is lowered again with each
     top instantiated twice and checked (`ir::check_shared_code`, no codegen). It
     found a second miss: the dereference guard of a `ref` formal that a forwarded
     string store (`s = {s, "x"}`) resolves in the body's prologue named the
     instruction an earlier body left in `cur_inst_`, a different site in each
     lowering of one body. Lowerings that would bake an instance's number now taint
     instead of falling back to it (a design-wide id, a dump-var index, the
     deferred-assertion counter of another instance), and a verifying lowering that
     makes a global in root, which the lowering it checks did not, is a difference.
   - **3d, wake and NBA as data.** A writer reads its wake buckets' base and
     capacity from the record, a subscription carries its trigger bits, the
     ring mask is a root constant (`clotho.ring_mask`) a unit loads, NBA and
     trigger ids are record base plus unit-local ordinal, and block commit
     functions live in the writer's unit (see 3e). Facts other units impose (a
     signal is waited on, forced, may carry z) stay joined per unit and part of
     its codegen key until step 4. Landed so far: an owner's scan reads its
     buckets' subscriber count and trigger bits from the record, and trigger
     colours (design-global, first-fit) are data wherever unit code needs them,
     never an immediate: a guarded group's member and group masks are record
     fields filled at startup, a writer of another instance's signal reads that
     instance's record, and a signal of no instance has a trigger global per
     bucket. What a park or self-start stores into the scheduled flag is every
     trigger bit whether or not the design guards a group, so no unit's code
     depends on that.
  - **3e, root as link glue (landed).** Landed: one LLVM module per
    Design unit, named by the unit's key (`InstanceScope::unit_key`: the
    definition name, plus a body hash when several units share it) and holding
    only that unit's code under unit-key symbols; instance storage, records,
    dispatchers, the shared queues and the wheel's trampolines are defined in
    root whichever unit asked first; the entry of a one-row schedule group is
    unit code handed the address of its process's wake slot and the instance's
    record, both from root tables the drain indexes by the handle; a
    unit's declarations of root globals carry no size. Gate
    (tests/modular_gate_test.cpp, `ir::emit_llvm_modules`, `clotho build --emit
    llvm-units`): compiling a design of several modules with several instances
    each, and a package, twice with one definition's body edited changes that
    unit's module and no other unit's; every unit module names no instance.
    NBA block commit functions are unit code too. The lowering of a group or a
    subroutine emits, when it is done, one `void(desc)` function per block it
    registered, in the module the body went into, named from the body's
    function (`<unit>.p3.nba0`): it commits the shadows of the block's targets
    into the live state of the writer's instance and services their wake
    buckets and dump-var indices through the record exactly as a blocking store
    does (`service_wait_queue`, `vcd_touch_signal`), a target of another
    instance through the binding the writer reaches it by. `desc` is the
    block's entry in root's `clotho.nba_blocks`, `{ commit function, the
    writer's record, next pending block }` by block id, which also links the
    pending chain: `clotho.nba_block_enqueue(i32)` pushes a descriptor and each
    commit function tail-calls the next one's. The instances that share a
    group's code share its commit functions, each block with a descriptor of
    its own, and `verify_shared_code` compares the commit functions' code too.
    The instance records are initializers of their globals
    (`fill_instance_records`, ir/llvm/RootTables.cpp): every field of one is a
    link-time constant (the addresses of the instance's storage, the ports' wake
    lists and ids, the bindings, the index of its first wake slot), so
    `clotho_main` holds no code per instance and a record costs data only.
    The rest of root's per-instance work is tables behind one loop each
    (ir/llvm/RootTables.cpp, Vcd.cpp). The groups that run once (PreInit,
    Preponed, Observed, Re-NBA, Final) are rows `{ ramp, first argument }` of a
    table walked by `clotho.run_once`. The seed is `clotho.seed`: a row per schedule
    group `{ ramp, first argument, wake word, kind, subscriptions }` (kind: set the
    wake word, which ring it is queued on, queued late, continuous home tag), the
    handle array, the list of the slot each bucket subscription fills (row after
    row), the always_comb rows queued last and the persistent event waiters
    (node, object or the address of the variable's handle) in link order. The
    tables are built in the order the straight-line code was emitted in, so ring
    contents, bucket slots, event waiter order and region homes are unchanged. The
    dump registration is a table of scope / upscope / `$var` / array rows behind
    `clotho.vcd.register`. Measured on rocket-chip (558 instances, 266 units): root's
    text 116.1 MB / 662k instructions (`sim_drain` 420k, `clotho_main` 242k) became
    48.3 MB / 21.7k (`sim_drain` 18.2k, `clotho_main` 3.4k, `clotho.seed` 73); the
    gate test checks that the size of root's functions does not depend on the
    instance count. What is still code of root that grows with the design: the
    dispatcher of a schedule group of several rows (a call per row), the whole-signal
    commits of deferred writes through a runtime index (`emit_nba_commit`: array,
    aggregate, handle, string, intra-assignment; 431 of them are the 18k
    instructions of `sim_drain`), the power-on loops of memories and strings
    (`init_state`), their teardown, and one `gc_roots_add` call per region with class
    handles. Flatten still copies bodies per instance.

    Inbound facts that still reach unit modules (step 4 replaces them with
    summaries): the design-wide feature flags that gate or reshape unit code and
    every record -- process control (`design_uses_process_`, `design_uses_disable_`,
    so claimable parks, ring guards and the `n_proc` fields), the reactive region set
    and its continuous ring (`design_uses_reactive_`, `_reactive_cont_`: wake tags),
    the VCD dump (`design_uses_vcd_`: touches in every writer and a port field),
    the process-home argument, `may_finish_`, nonblocking event triggers and
    detached events, deferred assertions (`any_defer_`), guarded groups
    (`any_guarded_`: mask fields), a program `initial` (`n_prog`) -- and the facts
    other units impose on a signal (its set of waiters, may-z, forced, event
    monomorphism, trigger colours). What still makes a unit module depend on outside
    it: lowerings the taint list keeps per instance (they name `clotho.inst.<hier>.*`
    globals) and the intern pool's type and class numbers (step 5).

    What the entry costs at tier 0. A root trampoline per instance (`lea
    ctx,%rdi; jmp entry`) and an entry that spilled the record's addresses and
    reloaded them per block made a thunk activation of `thunk_comb` 26
    instructions where the absolute-addressing thunk is 19 (+6.3% of the run,
    callgrind: the whole difference was in the 256 per-process thunks). Handing
    the entry its record removes the trampoline (the record was at a fixed offset
    below the wake pair the handle named while the pairs were record fields; the
    drain now reads it from the group's slot in clotho.wake), putting the state base at a fixed
    offset off the record takes the record's own address out of every access,
    and
    RematAddressPass (backend, last in the tier-0 pipeline) gives each basic
    block its own copy of a constant-index GEP so FastISel folds it into the
    access instead of spilling the address across blocks. What is left over the
    absolute form is the entry's incoming pointer, spilled and reloaded once
    (21 instructions, +1.8% on thunk_comb); a record-relative body cannot be
    cheaper at tier 0.
4. **Summaries and the link step** replace the whole-design `analyze()`.
5. **Caches and parallelism.** Per-unit intern pools (cross-unit types match by
   structure, nominal types by unit and name), content keys, an object cache,
   an IR unit cache, parallel lowering. Landed: parallel codegen, and per-unit
   objects handed straight to lld by `clotho build`.

## Known leaks step 2 removes

Each of these makes lowered IR depend on something outside the unit:

- Signal, process, function, scope, monitor, cover-type and `disable` target
  ids minted in design-wide tables (partition renumbers them per unit).
- A package or `$unit` class lowered once per Lowerer that reaches it, so its
  synthesized functions exist once per top and take an ordinal in their import
  name (`own_function`).
- Resolvers with no scope for nets driven from several scopes other than through
  inout ports (hierarchical drivers, interface nets). A Preponed process belongs
  to the scope that holds the variable it samples (its shadow's scope), so an
  instance's sampling state is its own; only a package variable's shadow is
  copied by a process of the top, which is never shared.
- A top's own PreInit processes hold what is no child's: what Collect and
  Classify append (constant-table seeds, a function static of the instance
  being lowered that a continuous driver reaches first) and what follows the
  walk (the statics of the top's own classes, `$past` seeds). They store into
  children's state by import; a root is never shared, so no specialization
  splits on it, but the top's unit depends on its children's internals. Every
  other declaration initializer is a PreInit process of the instance that
  declares it, closed at each child boundary so the processes run in
  elaboration order.
- An instance's name in `%m` strings, severity banners, `$printtimescale` and
  covergroup instance names is read through `inst_path` (flat bridge: resolved
  from `Process::scope` / `Function::scope`; a covergroup takes it as an operand
  of `CoverOp::New` with the text after it on the op, so `CoverType` carries no
  scope; a declaration initializer reads it like any other body), hidden
  temporaries are numbered per name prefix, and assertion state is named by an
  instance-relative ordinal. `inst_path` is a borrowed string, a read-only
  handle over constant bytes whose address is a field of the instance's record,
  so evaluating it takes no temporary and no init or release, and a severity report or a
  covergroup name keeps it apart from the text around it (`SeverityInfo`:
  banner, path, tail; `CoverInfo::text`) for the runtime to join when the line
  is issued or the name is made, so a report that does not fire costs its body
  nothing. Still text: virtual-interface bodies and `$printtimescale(inst)`. A
  covergroup type belongs to the unit that declares it and instances build it
  through an import, so a package's type built by two instances no longer
  aborts partition. Still lowered once per Lowerer that reaches it (a second top
  gets an ordinal in its import name, like a package class), and the
  coverage-event process of a package type stays with the first instance that
  builds it, which splits that specialization.
- Whole-top facts that change other modules' IR: `forceable_`, resolved nets,
  `events_merge_`, `WaitedProps`, `assert_control_used_`, and which blocks are
  `disable` targets. The last is joined over the instances of a specialization
  by `join_disable_targets` (a block some `disable` names from outside its
  instance is a target in every instance, each with its own target id), for the
  top being lowered only; it moves to a codegen-time summary with the others.
- Design-wide registries: class ids, interface-class ids and slot numbering,
  the virtual interface registry, and the time-precision GCD baked into every
  delay and `$time` as a multiplier.

Two questions step 2 must answer before a unit holding either is instantiated
twice (flatten refuses both today, by assertion):

- A class declared in a module body. slang gives twin instances one canonical
  body and so one class type, where today each instance lowers its own class
  with its own descriptor and static properties. Which reading the LRM requires
  is to be checked against its text before the class moves into the unit.
- An `export "DPI-C"` in a module body: one C symbol per instance would collide.
