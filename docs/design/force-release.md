# Procedural continuous assignment: force/release and assign/deassign (LRM 10.6)

Scope: `force`/`release` (10.6.2) on variables and nets, `assign`/`deassign`
(10.6.1) on variables. Normative. Status: landed for whole-scalar variables
(writes of any shape gated) and for nets (whole, or any constant select, packed
or unpacked).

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
  `scan_force_targets`). Both read procedural blocks only.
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
- Override writes are `assign`s named by `hir::Builder::mark_override`, which the
  gate passes: each becomes a plain `store` (there is no `OverrideStore` op) and
  adds no wake on `force_site`. Per site: `force v = rhs` sets `force_site = k` then
  stores; the re-eval process (sensitive to the RHS reads) stores `if
  (force_site == k)`. `assign` stores `if (force_site == 0)` and its re-eval
  process is sensitive to RHS reads **and `force_site`**, which is what makes
  `release` reestablish it. `release` clears `force_site`; `deassign` clears
  `assign_site`.
- Ordinary writers are gated on `force_site == 0 && assign_site == 0`. Lowering
  emits an HIR `assign`, and `hir::Builder::finish` gates it where the **root**
  signal of its place has state (`ir::Module::force_states`), so whole writes,
  selects, packed-struct members, RMW, concat-lvalue operands and call copy-out
  take one path. Release-hold falls out: while forced the write drops, after
  release the next write lands.
- A module-level continuous `assign` and a child's output-port copy
  (`wire_ports`, an implicit continuous assignment, LRM 4.9.6) are gated and
  made `force_site`-sensitive (`add_continuous_process`, for every variable the
  body assigns, `hir::Builder::force_sites`), so `release` reverts to them.
- A nonblocking write is gated at commit time, in the NBA region
  (`StoreNbGated{lvalue, value, force_site, assign_site?}`): a `force` drops an
  NBA staged before it in the same step; one staged while forced lands if a
  `release` comes first. Block commits load the state in
  `emit_block_commit_body`; a member written through a virtual interface
  replays through the record's instance (`emit_array_commit`, `arr_hold_`).
  Only a forceable target pays.
- The same mark (`ir::OverrideMark`) reaches MIR for the scheduler trace checker
  (rule R14); there it changes no generated code and is read only under
  `CLOTHO_EXTRA_ASSERTS`.

## Nets

- **Which bits.** `Lowerer::net_bits` gives the bits a chain of constant selects
  refers to, numbering the net as one vector (elements, then members, then
  packed bits), each select clipped to what its base has (LRM 11.5.1). Force,
  release, drivers, output ports and gate terminals all use it; `bits_place`
  turns a range of those bits back into a place.
- A forced net always resolves through `emit_wire_resolvers` (even
  single-driver or undriven). The resolver builds the value in a cell (a frame
  cell; a hidden `<net>$next` signal for an unpacked net, which the stack may not
  hold) — the driven value, then the forced bits (positioned stores; a bitwise
  mask/or would corrupt z) — and the net takes the cell in **one**
  store, since two stores would show readers the driven value for an instant (an
  edge and a change the force forbids).
- **Forced state.** The net is cut at the ends of the bits of all its `force`
  statements into segments, each covered by a statement wholly or not at all.
  A segment has `owner` (the statement in charge), `owned` (one bit per bit,
  set while forced) and `val`. A force fills the segments it covers, so the force
  executed last has each bit; `release` clears the bits it names from `owned`;
  the re-evaluation process of a statement writes only the segments it still
  owns. So code grows with what each statement covers, and not with the number of
  other statements on the same bits.
- **Where the driven value is.** A packed net's drivers write driver slots, which
  the resolver folds. An unpacked net is not folded: its drivers write
  `<net>$driven`, a hidden signal of the net's type, in place of the net
  (`ir::Module::net_driver_storage`). `hir::Builder::finish` redirects every
  unmarked write, so no code that lowers a driver has to know about forces.
- **Net with a net delay** (LRM 10.6.2, 10.3.3, 28.16): the delay is a stage
  between drivers and net value; the force sits on the net value past it, so a
  force and a release take effect at once and an in-flight driver change lands
  under an active force without disturbing it. With both delay and force
  (`net_delay_shadow_`), the resolver keeps hidden `$fold` (undelayed) and
  `$delayed` (through the inertial store, which compares against `$delayed`,
  not the net); the net is `$delayed` with the forced bits overlaid, stored once.
  A release overwrites freed bits of `$delayed` with `$fold` and re-stores
  (10.6.2: "immediately assigned the value determined by the drivers"; 28.16
  times a driver change, which a release is not). `docs/LRM_NOTES.md` note 49.

## Oracle

iverilog 13 supports force/release and assign/deassign on variables and nets;
byte-identical on the full ladder, and on net selects
(`tests/force_release_test.cpp`). Release-hold vs revert-to-assign (10.6.2) is
the subtle corner to pin.
