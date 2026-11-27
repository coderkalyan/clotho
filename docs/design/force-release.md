# Procedural continuous assignment: force/release and assign/deassign (LRM 10.6)

Scope: `force`/`release` (10.6.2) on variables and nets, `assign`/`deassign`
(10.6.1) on variables. Normative. Status: landed for whole-scalar variables
(writes of any shape gated) and for nets (whole, plus constant bit/part-select).

**Not yet** marks a decision the code does not follow today.

## Semantics

- Priority ladder: **force > assign > ordinary driver** (procedural,
  continuous, output-port copy, gate, resolved net). `force`/`assign` RHS is a
  continuous relationship, re-evaluated on change; either may be conditional or
  impure, so which site is active is a runtime fact.
- `release` of a **net** reverts immediately to the resolved driver value (z if
  undriven). `release` of a **variable** holds the forced value until the next
  procedural write, unless an `assign` is active (then it reverts to that
  assign's value) or a module-level continuous driver exists (it reverts to
  that, LRM 10.6.2). `deassign` holds the value.
- `assign`/`deassign` do not apply to nets.
- Bit/part-select force of a **variable** is illegal source (10.6.2 requires
  nets for selects); slang rejects it even though iverilog accepts it. Net
  selects must be constant (10.6.2).
- LRM 10.6.2 suppresses the *update* only: the RHS, the lvalue's selectors and
  a read-modify-write's read still run, so side effects stand and `x++` still
  yields the forced value.

## Why not Verilator/Antmicro's `VlForceVec`

Their sorted runtime range set overlaid at settle time is built for a static
per-cycle schedule. Force state must be runtime (conditional/impure RHS), which
we adopt, but clotho's continuous drivers are already processes and multi-driver
nets already resolve through a generated resolver process, so force fits that
machinery. A flat per-signal override state plus a generated process is cheaper
for the whole-signal case, and constant selects give compile-time ranges, so a
per-site `{active, val}` pair with a positioned store is exact; a range vector
would be needed only for runtime-variable bounds, which 10.6.2 forbids. A design
with no force/assign pays exactly zero (no state, gate or branch): overhead is
scoped to the statically known forceable set.

## Variables

- A pre-pass collects every whole-signal force/assign target
  (`scan_pca_targets`, before anything lowers; nets in the Classify walk,
  `scan_force_targets`). Both read procedural blocks only, so `force` inside a
  task/function is refused on a net, and on a variable no block forces.
- State per forceable variable: hidden 2-state `force_site` and `assign_site`
  (0 = none; `<var>$force_site`), living with the variable in every instance of
  its type under every top, forced or not (`join_pca_targets`); a package,
  `$unit` or class-static variable's state is owned by its own unit
  (`alloc_unscoped_pca_states`). Instances share code, so the gate reads each
  instance's own state; a write through a handle reads the state of the
  instance it names through `IfaceSignal(handle, representative's force_site)`.
- Each textual site gets a unique per-signal id; a stale site's re-eval process
  sees `force_site != its id` and stops writing (LRM last-wins). No `assign_val`
  is stored: `release` re-wakes an active `assign`'s own re-eval process, which
  recomputes the RHS.
- Override writes are plain `Store`s emitted directly, bypassing the gate (no
  `OverrideStore` op). Per site: `force v = rhs` sets `force_site = k` then
  stores; the re-eval process (sensitive to the RHS reads) stores `if
  (force_site == k)`. `assign` stores `if (force_site == 0)` and its re-eval
  process is sensitive to RHS reads **and `force_site`**, which is what makes
  `release` reestablish it. `release` clears `force_site`; `deassign` clears
  `assign_site`.
- Ordinary writers are gated on `force_site == 0 && assign_site == 0`; the gate
  keys off the write's **root** signal, so whole writes, selects, packed-struct
  members, RMW, concat-lvalue operands and call copy-out all use
  `store_or_gate`. Release-hold falls out: while forced the write drops, after
  release the next write lands.
- A module-level continuous `assign` and a child's output-port copy
  (`wire_ports`, an implicit continuous assignment, LRM 4.9.6) are gated and
  made `force_site`-sensitive (`with_force_wake`, which also reaches concat
  operands), so `release` reverts to them. Guarded loud: input/inout-port
  variables (external port-copy not `force_site`-aware), a gate/switch output,
  a delayed continuous assignment `assign #d v = e` (no predicate hook on the
  delayed commit; 10.6.2 names neither among drivers a release reestablishes),
  non-integral targets, `force` of a select/concat of a variable.
- A nonblocking write is gated at commit time, in the NBA region
  (`StoreNbGated{lvalue, value, force_site, assign_site?}`): a `force` drops an
  NBA staged before it in the same step; one staged while forced lands if a
  `release` comes first. Block commits load the state in
  `emit_block_commit_body`; a member written through a virtual interface
  replays through the record's instance (`emit_array_commit`, `arr_hold_`).
  Only a forceable target pays. **Intra-assignment timing** on a force target
  (`x = #5 e`, `x <= #5 e`) is guarded loud: intra records have no commit-time
  gate.
- Override stores are marked (`ir::OverrideMark`, `Builder::mark_override`) for
  the scheduler trace checker (rule R14); a mark changes no generated code and
  is read only under `CLOTHO_EXTRA_ASSERTS`.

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
  it covers; a release that overlaps a site without covering it is a **fatal
  run-time error** while that site is active (a site is released as a unit).
  Simultaneously active overlapping partial forces are order-dependent
  (LRM-unspecified).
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
