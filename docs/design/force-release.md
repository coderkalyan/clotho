# Procedural continuous assignment: force/release and assign/deassign (LRM 10.6)

Scope: `force`/`release` (10.6.2) on variables and nets, `assign`/`deassign`
(10.6.1) on variables. Normative. Status: landed for whole-scalar variables
(writes of any shape held), for nets (whole, plus constant bit/part-select), and
for concatenations and streaming concatenations of these.

## Semantics

- Priority ladder: **force > assign > ordinary driver** (procedural,
  continuous, output-port copy, gate, resolved net). `force`/`assign` RHS is a
  continuous relationship, re-evaluated on change; either may be conditional or
  impure, so which site is active is a runtime fact.
- `release` of a **net** reverts immediately to the resolved driver value (z if
  undriven). `release` of a **variable** holds the forced value until the next
  procedural write, unless an `assign` is active (then it reverts to that
  assign's value) or a continuous driver exists: a continuous assignment, a port
  connection, or a gate or switch output ([note 79](../lrm/79.md)). Then the
  bits that the driver drives revert to it (LRM 10.6.2), through an update in the
  Active region, and bits with no driver keep the forced value
  ([note 1018](../lrm/1018.md)). A delayed driver gives back what it has delivered
  so far ([note 1017](../lrm/1017.md)). `deassign` holds the value.
- `assign`/`deassign` do not apply to nets.
- Bit/part-select force of a **variable** is illegal source (10.6.2 requires
  nets for selects); slang rejects it even though iverilog accepts it. Net
  selects must be constant (10.6.2).
- LRM 10.6.2 suppresses the *update* only: the RHS, the lvalue's selectors and
  a read-modify-write's read still run, so side effects stand and `x++` still
  yields the forced value.

## Targets with several operands

`override_targets` flattens a concatenation, or a streaming concatenation of whole
variables, into its operands. Each operand is then a target of its own, with its
own site, so it is forced, released and reassigned apart from the others. The
right-hand side belongs to the statement: it is evaluated once when the statement
executes, before any operand is written, and once for each later change, by one
re-eval process that gives every operand still held its part. For an `assign`,
a `release` that ends a force of any operand re-runs that process, so the
right-hand side of the others is evaluated again too. A streaming target takes
its operands' bits as an unpacking assignment does (11.4.14.3).

## Why not Verilator/Antmicro's `VlForceVec`

Their sorted runtime range set overlaid at settle time is built for a static
per-cycle schedule. Force state must be runtime (conditional/impure RHS), which
we adopt, but clotho's continuous drivers are already processes and multi-driver
nets already resolve through a generated resolver process, so force fits that
machinery. A flat per-signal override state plus a generated process is cheaper
for the whole-signal case, and constant selects give compile-time ranges, so a
per-site `{active, val}` pair with a positioned store is exact; a range vector
would be needed only for runtime-variable bounds, which 10.6.2 forbids. A design
with no force/assign pays exactly zero (no state, test or branch): overhead is
scoped to the statically known forceable set.

## Variables

- A pre-pass collects every whole-signal force/assign target
  (`scan_pca_targets`, before anything lowers; nets in the Classify walk,
  `scan_force_targets`). Both read procedural blocks only.
- State per forceable variable: hidden 2-state `force_site` and `assign_site`
  (0 = none; `<var>$force_site`) and a count `releases`, recorded on the variable's signal
  (`ir::SignalInfo::force`), which is what says the variable can be held. They live with the
  variable in every instance of
  its type under every top, forced or not (`join_pca_targets`); a package,
  `$unit` or class-static variable's state is owned by its own unit
  (`alloc_unscoped_pca_states`). Instances share code, so the test of a write
  reads each instance's own state; a write through a handle reads the state of
  the instance it names.
- Each textual site gets a unique per-signal id; a stale site's re-eval process
  sees `force_site != its id` and stops writing (LRM last-wins). No `assign_val`
  is stored: `release` re-wakes an active `assign`'s own re-eval process, which
  recomputes the RHS.
- `force_site` says who holds the variable, and `releases` is the one event of a
  release: `release` increments it only when a force held the variable. Every
  driver that a release reestablishes waits on it. Waiting on `force_site` would
  evaluate the driver on a `force` too.
- Override writes are writes that lowering gives an `ir::OverrideWrite`. Their
  `write` says so (`ir::WriteBy::Override`), which is what keeps them from being
  held. Each is a plain `write` (there is no `OverrideStore` op) and
  adds no wake. Per site: `force v = rhs` sets `force_site = k` then
  stores; the re-eval process (sensitive to the RHS reads) stores `if
  (force_site == k)`. `assign` stores `if (force_site == 0)` and its re-eval
  process is sensitive to RHS reads **and `releases`**, which is what makes
  `release` reestablish it. `release` clears `force_site`; `deassign` clears
  `assign_site`.
- Every other write updates the variable only while `force_site == 0 &&
  assign_site == 0`. The IR carries no test: lowering writes as for any
  variable, and code generation asks `ir::hold_of` about each `write`, which
  answers from the signal at the **root** of its place. Whole writes, selects,
  packed-struct members, read-modify-write, concatenation operands, call copy-out
  and writes through a virtual interface therefore take one path, and a write of a
  variable that nothing can hold has no test. A `ref` formal's write is not
  tested. Release-hold falls out: while forced the write drops, after release the
  next write lands.
- A blocking write is tested where it executes, after its value is computed.
- A nonblocking write is tested at commit time, in the NBA region, also when it
  waits for a delay or an event first (LRM 9.4.5): a `force` drops an update
  staged before it; one staged while forced lands if a `release` comes first.
  Block commits load the state in `emit_block_commit_body`; a member written
  through a virtual interface replays through the record's instance
  (`emit_log_commit_fn`).
- A held write may not happen, and it reads the state signals, which no
  instruction of the body names. A pass asks the `Module` or `Unit` that owns the
  body (`ir::SignalQueries`): `write_of` and `effects_of` say whether a write can
  be dropped, `for_each_state_read` and `visit_handles` include the states in what
  a body reads and names. Partition declares the states in every unit that writes
  the signal.
- Copy aliasing (`alias_copies`) does not remove a copy whose write can be held.
  It does give a held source the storage of its copy's target, a port's, so
  flatten records the states on that storage and marks them as holding the writes
  that name it (`ForceState::by_name_only`). A write through a virtual interface
  handle names the member of whichever instance the handle holds, so it tests
  only the member's own state, which every instance of the type has alike.
- A `ref` port is the variable it is connected to (LRM 23.3.3.2), so a target
  that is one is a target of that variable. `scan_pca_targets` follows each target
  through its `ref` ports before anything lowers, so the variable that stores it
  has the state, and port binding does not let another variable share it.
- A module-level continuous `assign`, a gate or switch output and a child's
  output-port copy (`wire_ports`, an implicit continuous assignment, LRM 4.9.6)
  are made `releases`-sensitive (`add_continuous_process`, for every variable the
  body assigns, `hir::Builder::release_events`), so `release` reverts to them.
- A **delayed** `assign` or gate output cannot store into a forceable variable
  directly: the delayed store commits from the timing wheel, where nothing tests
  the force state. The value is delayed into a hidden signal, and an ordinary
  process, held and woken like any continuous driver, copies what has arrived to
  the variable (`add_delayed_bits`, `add_delayed_assign`). The hidden signal is
  what the driver has delivered: pending updates and short-pulse comparisons
  (LRM 10.3.3) do not see the force, and a `release` writes the delivered value
  again, or the variable's initial value before the first delivery. Only a
  variable with state takes this path; a delayed driver of any other whole packed
  signal stores into it directly (`add_delayed_driver` decides).
- The process that evaluates for a delayed driver writes only the hidden signal.
  It takes the `releases` it waits on from the body that stores into the
  variables (`add_continuous_process`), so a `release` evaluates anew
  ([note 1017](../lrm/1017.md)).
- An override write also has an `ir::OverrideMark` for the scheduler trace
  checker (rule R14), which changes no generated code.

## Nets

- A forced net always resolves through `emit_wire_resolvers` (even
  single-driver or undriven). The resolver builds the value in a frame cell —
  the driver fold, then per site `if (active) cell[hi:lo] = val` (a positioned
  store; a bitwise mask/or would corrupt z) — and the net takes the cell in
  **one** store, since two stores would show readers the fold for an instant
  (an edge and a change the force forbids). `force_site`/`force_val` are in the
  resolver's sensitivity; a released site is skipped, so a re-run reverts
  those bits.
- Each net `force` (whole or constant select) registers a `NetForceSite
  {active, val, [lo,hi]}`; `release net[hi:lo]` clears every site whose range
  it covers. Simultaneously active overlapping partial forces are
  order-dependent (LRM-unspecified).
- **Net with a net delay** (LRM 10.6.2, 10.3.3, 28.16): the delay is a stage
  between drivers and net value; the force sits on the net value past it, so a
  force and a release take effect at once and an in-flight driver change lands
  under an active force without disturbing it. With both delay and force
  (`net_delay_shadow_`), the resolver keeps hidden `$fold` (undelayed) and
  `$delayed` (through the inertial store, which compares against `$delayed`,
  not the net); the net is `$delayed` with active sites overlaid, stored once.
  A release overwrites freed bits of `$delayed` with `$fold` and re-stores
  (10.6.2: "immediately assigned the value determined by the drivers"; 28.16
  times a driver change, which a release is not). `docs/LRM_NOTES.md` note 49.

## Oracle

iverilog 13 supports force/release and assign/deassign on variables and nets;
byte-identical on the full ladder, and on net selects
(`tests/force_release_test.cpp`). Release-hold vs revert-to-assign (10.6.2) is
the subtle corner to pin.
