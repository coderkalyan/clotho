# Modular compilation

Compile an SV design as a composition of small units, so compilation can be
incremental, cached and parallel. Unit boundaries follow SV semantics; the
speedup follows from the boundaries and is not the aim. Decisions here are
normative; **Not yet** marks one the code does not follow today.

Status: steps 1, 2a-2c and 3 are landed. The frontend emits a `Design`
(`src/ir/Design.h`) with one unit per specialization wherever its instances
lower identically, and `flatten` expands it back into the flat module the
backend consumes (`clotho run --stat=units` reports what is still split).
`module-split.md` covers the LLVM-level partition.

## Granularity

- A module body's meaning is decided by its definition, the definitions it
  imports, its parameter values, the specializations of its interface ports
  and what elaboration injects (`bind`, `defparam`, configuration targets)
  (LRM 3.12, 23.10.4): slang's `InstanceCacheKey`. slang refuses to share a
  body exactly where context leaks into it.
- The unit, the grain of lowering, code, caching and parallelism, is a
  specialization, package, `$unit` or class specialization. An instance is
  data and bindings, never code; nothing compiles per instance. The design is
  the link: hierarchy, bindings, global numbering, scheduling plan.
- Rejected grains: files (macros cross them); an unparameterized definition as
  a template (type parameters and generate change structure); instances (code
  grows with the count, instruction-cache pressure); processes (a process's
  code is accesses against its unit's layout, which an edit usually changes, so
  no reuse). Splitting a large unit into LLVM modules for codegen parallelism
  stays available underneath the unit.

## The boundary

- LRM 23.3.3 splits every cross-unit edge into value flow (a port is "a
  continuous assignment of source to sink"; 23.3.3.7 makes merging the nets
  "permissible") and name binding (ref ports, inouts, merged nettypes,
  interface ports, hierarchical references, package and `$unit` items). Value
  flow composes through the scheduler, binding through the linker.
- A value port is bound and holds no storage of its own when its definition
  allows it (`Lowerer::value_port_bindable`). The decision reads only the
  child's definition, so every instance binds alike and the unit's IR does not
  depend on how a parent connects it. The parent binds the connected signal
  when the connection is that whole signal of the port's type, else a temporary
  (`<port>$port`). A port keeps storage and a copy where one storage cannot
  stand for both sides (program or interface ports, select ports,
  non-integral types, resolving, pulling or delaying nets, an input something
  else drives, a forced input variable). `lint`, `synth`, `--as-written` and an
  editor's partial design bind none.
- Facts from outside a definition reach its code as data or as joined summary
  entries. A bound signal has one uniform shape and port layout
  (`Module::port_bound`); what an instance lacks is null/no_id/-1, tested at run
  time. Every writer of bound storage tests change and the port's wake mask, then
  calls one shared function per module (`bound_store_fn`) that classifies all
  three edges: 1-2% of run time on rocket-chip, 10-13% on Hazard3, ~25% on
  cv32e40p against per-instance specialization, which shares no code. The mask's
  bits are also a joined summary entry per port (`PortLayout::need`, `all`, under
  `port_wake_needs`): the wake code tests only the buckets, triggers and dump some
  binding has, and runs untested an Any bucket every binding has. The join covers
  every port the shared code can reach: the port's own position in every instance,
  and every port a unit's binding ordinal names in any of its instances, since a
  parent's ports are laid out per parent position and two instances of one child
  can be bound to ports of different layouts. Force and procedural assignment of
  a port (LRM 10.6) is a joined summary entry too.

## Invariants

- A unit's IR and object code are a pure function of its key. No design-global
  index appears in a unit's IR; global numbering exists only at link time.
- Whole-design work reads unit summaries and the hierarchy, never unit bodies.
- A fact the context imposes on a unit is either data its code reads at run
  time or an entry in a small explicit summary that is part of its codegen key,
  joined over every instance since code is shared.
- A specialization's layout depends only on the specialization and the port
  facts in its summary; virtual interfaces and body sharing rely on it.

## IR shape

- `Design` holds one shared `InternPool`, units, and roots (tops plus the
  static instance of each package, `$unit` and class unit). **Not yet:**
  per-unit pools.
- `Signal` and `FunctionId` index the unit's own tables; an entry carrying an
  import is an extern declaration. Every other cross-table id in a body
  (monitors, covergroup types, `disable` targets, interface instances) is
  unit-local too. `Ir::rebased` moves a body between handle spaces through a
  `HandleMapper` whose switch lists every tag.
- Imports name their target by unit-relative name, never its local handle, so
  units lower in any order: `Port(k)` (what the parent binds to bound port
  `k`), `Member(ref, name)`, `Representative(unit, name)` (layout only, for a
  member reached through a virtual interface handle). An `InstanceRef` is a
  base (self or `Up(n)`, a root, an interface port) plus child slots; a
  `ChildSlot` records the child's unit, name, port bindings in the parent's
  handle space and `process_pos`. Bindings belong to the parent unit, so the
  instance tree is fixed by roots and child slots. **Not yet:** bodies with
  upward references, like the other bodies slang will not share, get a unit of
  their own.
- A driver through an inout port stores full width into a per-driver bound
  port the unit declares (`io$drv0`, ...), so the body is the same whether the
  net has one driver or many. The parent re-exports it through its own port,
  else as the net's owner binds it to the net (sole driver) or a fresh driver
  slot (resolving net); the owner's IR never depends on a descendant's body.
- Inout net types (LRM 23.3.3.7, Table 23-1): the port merges the nets into
  one simulated net, typed (`NetType::getSimulatedNetType`) and delayed by the
  net's owner (`finalize_sim_nets`, `collapse_port_net`, outside-in in
  elaboration order); no driver's own net type is consulted. A pair where
  neither type dominates is a `warn` cell, reported by slang
  (`net-inconsistent`) or by Clotho (`net-type-conflict`); iverilog's
  later-port-wins is not required. A uwire never reaches an inout collapse;
  interconnect nets, a dominating trireg and a delay needing the declaring
  module's time unit fail loudly.
- Input and output ports: merging is only "permissible", so Clotho takes the
  cheaper bound port, only where it cannot be told from the copy (one type;
  nets or variables on both sides; a plain wire or tri without delay or other
  driver). The one leftover difference is that a `force` of a merged net
  reaches the other (LRM 10.6.2: a variable never merges). 23.3.3.6's warning
  is `uwire-port-not-merged`.

## Copy aliasing and unread logic

- `alias_copies` (`src/ir/CopyAlias.cpp`) makes a continuous assignment copying
  one whole signal into another of the same packed type a storage alias
  (`UnitSignal::alias`) instead of a process: exact, since the copy holds from
  time zero (LRM 10.3.2) in an order LRM 4.7 allows. Required: the copy is the
  target's only write anywhere; it is a plain continuous assignment (no delay,
  strength or conversion; not `always_comb`, LRM 9.2.2.2, nor a program's,
  LRM 24.3.1); a port never becomes an alias. The alias has its target's
  power-on value, so a process waiting on it sees no time-zero change. It
  keeps its scope entry so VCD lists it on its target's code (LRM 21.7.2.3).
- `remove_unread_processes` (`src/ir/UnreadProcesses.cpp`) deletes a process
  whose only effect is storing into signals nothing reads, and gives such
  signals no storage or scope entry (about a third of rocket-chip's state). LLVM
  cannot: storage escapes into the runtime and other units' bindings. A process
  on a cycle of wakes among such processes stays (`keep_wake_cycles`): through a
  nonblocking assignment the cycle never lets its time step end (LRM 4.5), and a
  blocking-only cycle, which a 4.7 schedule may end, is kept as well rather than
  rely on that reading. Deleting a process shifts the design-wide index its
  successors draw random seeds from, which LRM 18.14 allows. It runs only for
  `build` and `run`, not under `$dumpvars` or `--as-written`. **Not yet:** ports
  read by no parent, and stores into unread signals inside a surviving process.
- `prune_self_waits` (`src/ir/SelfWaits.cpp`) takes out of an `always`
  procedure's event control the variables only its own blocking assignments
  write (LRM 9.4.2; `scheduler-rules.md` S31). Unit-local like the two above: a
  name another unit writes and a signal a child port binds keep their entries,
  so every instance of a unit keeps the same list. It runs only for `build` and
  `run`, not under `--as-written`.

## Inbound facts and summaries

- Each unit gets a summary from its body alone: per port and exported signal,
  read, written, waited on, forced or may-z; combinational input-to-output
  dependencies; runtime features used; calls to imports. The link step solves
  cross-unit fixpoints from summaries only and hands each unit the joined facts.
  **Not yet:** force gating of writers, externally driven net resolution,
  `events_merge_`, `WaitedProps` notifier fields, `assert_control_used_`, the
  design-wide feature flags (`design_uses_process_`, `design_uses_reactive_`,
  `design_uses_vcd_`, `may_finish_`, `any_defer_`) and per-signal waiter/may-z
  facts still change other modules' IR at lowering time. They move to codegen
  keyed on summaries, which is also what the no-IR-rewriting rule asks
  (synthesis-and-lsp-scoping.md).

## Code generation

- Unit code addresses storage as instance base plus offset, never through
  per-instance symbols, singleton units included. (The constant-anchor form
  measured faster under FastISel on picorv32; recovering it belongs to a later
  whole-design `-O` tier.)
- No inlining across units. Processes fuse within a unit, comb fusion within an
  instance; groups of several instances waiting on the same events are rows of
  one schedule group run by one dispatcher, with no member-count cap. Function
  and task signatures are uniform so no unit's code changes another's.
- Root holds link glue only: instance storage and records, binding tables,
  scheduling plan, global numbering. **Not yet:** multi-row dispatchers,
  whole-signal deferred commits through a runtime index (`emit_nba_commit`),
  power-on loops, teardown and `gc_roots_add` per region still grow root with
  the design, and flatten still copies bodies per instance.
- Every instance has a record its unit's code receives first: bases of state,
  NBA shadow and design-wide id spaces (VCD, NBA, triggers, RNG seeds); its
  name as a borrowed string (`inst_path`, an IR operand rather than text a
  later pass rewrites, so instances of one module share their covergroup
  types and report banners; free until a report fires); per-process
  deferred-assertion counters (LRM 16.4.2) and indices; ids of its `disable`
  targets and covergroup types; DPI scopes (LRM 35.5.3); `expect` queues (LRM
  16.17); one binding per extern declaration (the address of the imported
  signal's storage, the record of the instance that owns it and the address of
  the signal's port in that record,
  so a bound port's storage belongs to its owner and the child reaches it by
  pointer); and one port per signal anything writes (waiter lists, ids,
  dump-var index, shadow fields). A port is a function of the signal's facts
  alone, so another unit's code names no offset of the owner's record.
- Instance state is not nested: each instance owns a state global
  (`@clotho.inst.<hier>.state`) holding only its own signals, and a struct
  with its children nested as fields would bake the whole design's layout
  offsets into a definition's code, against the first invariant above.
- State struct fields are ordered by ABI alignment, widest first, so instances
  agree. Scheduler per-process data lives in root tables indexed by wake slot
  (`clotho.wake`, `clotho.wait.static`), not in the record: on rocket-chip the
  records were 3.4 MiB and their ports and wake pairs took half of all L1d
  misses.

## Staging

- Landed: IR containers and `flatten`; `partition` (`src/ir/Partition.h`);
  merge of instances whose subtrees lower identically (correct by
  construction whatever leaks remain; rocket-chip 558 instances to 266 units);
  statics owned by the instance whose body declares them (`Lowerer::home_of`;
  a method's static is named by its class's path first, since two classes of
  one unit can each have a method and a static of one name; an interface
  instance initializes its subroutines' statics even if uncalled,
  since a virtual interface handle runs one body against any record); and step
  3: one layout per unit with slot facts joined over its instances, groups,
  functions and tasks lowered once from the first instance whose imports match
  (`code_key`, `subroutine_key`, `group_key`; a call-graph cycle is one
  family) with every other instance a row with its own record, a lowering that
  bakes something instance-specific tainting itself (`--stat=unit-code`), and
  one LLVM module per unit with root as link glue. Gate
  (`tests/modular_gate_test.cpp`): editing one definition changes only that
  unit's module, and no unit module names an instance. Measured on
  rocket-chip: root text 116.1 MB / 662k instructions became 48.3 MB / 21.7k.
- **Not yet:** 2c's remaining leaks (below), 2d (lower each specialization's
  canonical body only, dropping per-instance lowering and the comparison),
  step 4 (summaries replace whole-design `analyze()`), and step 5 (per-unit
  intern pools, content keys, object and IR unit caches, parallel lowering;
  parallel codegen and per-unit objects handed to lld by `clotho build` are
  landed).
- Sharing is verified, not trusted: `SimulationConfig::verify_shared_code` (on
  with `CLOTHO_EXTRA_ASSERTS`) re-lowers every shared group, subroutine and NBA
  commit function per sharing instance and diffs the normalized printed code
  (`CodeText`); a difference is a bake the taint list missed, or a root symbol
  only the per-instance lowering creates. Twin mode
  (`set_twin_check`, docs/VERIFICATION.md) re-lowers every suite design with
  each top instantiated twice, since the check otherwise only sees units with
  two instances in the design.
- Baseline entry: the entry takes its record from the wake slot (no root
  trampoline) and `RematAddressPass` rematerializes constant GEPs per block for
  FastISel; one spilled incoming pointer remains (21 against 19 instructions,
  +1.8% on `thunk_comb`), and a record-relative body cannot be cheaper.

## Known leaks step 2 removes

Each makes lowered IR depend on something outside the unit:

- Signal, process, function, scope, monitor, cover-type and `disable`-target
  ids minted in design-wide tables (partition renumbers them per unit).
- A package or `$unit` class lowered once per Lowerer that reaches it, with an
  ordinal in its import name (`own_function`).
- Resolvers for nets driven from several scopes other than through inout
  ports; a top's own PreInit processes storing into children's state by
  import (a root is never shared, so nothing splits on it).
- Instance names read as text rather than through `inst_path`: virtual
  interface bodies and `$printtimescale(inst)`; a package covergroup type's
  coverage-event process stays with the first instance that builds it, which
  splits that specialization.
- Whole-top facts (see inbound facts above, plus which blocks are `disable`
  targets, joined per specialization by `join_disable_targets` for the top
  being lowered only) and design-wide registries: class and interface-class
  ids and slot numbering, the virtual interface registry, the time-precision
  GCD baked into every delay and `$time`.
- Open before a unit holding either may be instantiated twice (flatten asserts
  against both today): a class declared in a module body (slang gives twin
  instances one class type where today each lowers its own; which reading the
  LRM requires is unchecked), and an `export "DPI-C"` in a module body (one C
  symbol per instance would collide).
