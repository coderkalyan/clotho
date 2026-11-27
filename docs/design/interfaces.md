# Interfaces, modports and virtual interfaces (LRM 25)

Tier-3 decisions for interface instances, ports, modports, interface subroutines and
virtual interfaces. Normative; code that disagrees is drift unless the decision changes
first. `**Not yet**` marks such drift.

## Shared storage, not copy ports

- An interface instance is a plain `InstanceSymbol` whose body holds ordinary variables and
  nets; storage and references are keyed by symbol identity (`sigmap_`). A plain interface
  port reference and a direct hierarchical reference resolve to the same `VariableSymbol`;
  a modport reference resolves to a per-instance `ModportPortSymbol` whose `internalSymbol`
  points back to it.
- Interfaces therefore share storage through the hierarchical-value machinery
  (LRM 23.6), never through the module-port copy process (`wire_ports`), which is a
  one-way value mirror and wrong for bidirectionally shared signals. `wire_ports` skips
  interface ports.
- One canonicalization (`canonical_value_symbol`: follow `ModportPort.internalSymbol`,
  and a plain-rename expression port's `NamedValue`/`HierarchicalValue` connection) is
  applied at every `ValueSymbol → Signal` conversion: `signal_of`,
  `SensitivityCollector::record_read`/`mark_written` (else `@(posedge p.clk)` through a
  modport silently loses sensitivity), and `record_net_driver_region` (else a driver
  through a modport bypasses multi-driver detection).
- A structural modport expression port (`.lo(raw[3:0])`, concat) has no single canonical
  symbol and following it would corrupt sibling bits; `signal_of` rejects a leftover
  `ModportPort` loudly.
- Modport/interface-port members are inert in `lower_members`; `p.f()` through a modport
  `import` resolves to the interface's own subroutine and needs nothing extra. Interface
  arrays ride the `InstanceArraySymbol` element path unchanged.

## Virtual interfaces (LRM 25.9)

- A virtual interface is a 64-bit handle (`Kind::VirtualIface`) holding the address of one
  elaborated instance's runtime context record (`@clotho.inst.<hier>.ctx`: NBA block ids,
  shadow base, state base, wake base, ports, id bases). Layout is per definition, so twin
  instances present identical field constants; `vif.sig` is the ordinary signal lvalue
  with its base taken from the handle (`CtxOverride`) instead of the instance symbol.
- slang resolves `vif.sig` against a placeholder instance body cached per (definition,
  parameters), never a real instance. `VifDefs` (design-wide, shared by every `Lowerer`:
  the interface is elaborated under one top while the dereferencing class may be lowered
  by another) records elaborated instances by scope and member name; a placeholder is
  matched with `InstanceBodySymbol::hasSameType` (the LRM's type identity). The matched
  instance's member is the **representative**: it supplies every def-local constant while
  the handle supplies the instance. A member in an interface's generate block is found by
  ordinal path through the body (equal elaboration is what `hasSameType` asserts), not by
  name.
- Every signal of an interface a handle can name keeps the canonical type-derived shape
  (no narrowing, no z-elision), as for a `ref` actual: the access is emitted once per
  definition against a run-time base (`Module::vif_scopes`).
- LRM 25.9 bans vif members from continuous assignments, sensitivity lists, ports,
  interface items and unions; slang enforces it, so no driver slots, net resolution or
  static subscription exist.
- Waiting: `@(edge vif.sig)`/`wait(vif.x)` park an intrusive, frame-resident node on a
  per-(member, edge) head in the instance's state struct, shaped like an event object so
  event link/unlink/wake serve both. Per-signal wait buckets cannot serve a run-time-chosen
  target (compile-time identity and capacity). `@(vif.e)` parks on the event object in the
  named instance, not the member's waiter list (`-> vif.e` fires the object).
- A member any handle nonblocking-writes leaves the per-signal block shadow for the
  deferred-record path (`emit_array_nba`/`emit_array_commit`, generalized to scalars): a
  shadow is one slot per signal, so two handles naming twin instances would clobber one
  slot. The decision is per member (`vif_passes` before `nba_classify`), so every writer
  routes to records and execution order decides. Records bake in the instance at staging
  time (LRM 10.4.2: RHS and target evaluated at execution, only the update deferred;
  reassigning the handle afterward moves nothing) and carry a `ctx` pointer so replay wakes
  the bound instance. A blocking write in the same step lands immediately; the nonblocking
  value wins at the NBA region. `nba_classify_ir` and `lower_inst`/`StoreNb` must agree on
  which queue a write uses. A write inside a class task through a property-held handle is
  the same construct (`check_subroutine_nba_target` stops its walk at a member access
  whose base is a virtual interface); a genuine class-property NBA stays refused
  (object bodies have no per-object shadow).
- Intra-assignment timing through a handle (`vif.d <= #5 x`, `<= @e x`) is refused by name:
  the intra record pool has no instance context field, so the delayed commit would land in
  the representative.
- Clocking blocks: `vif.cb.sig` reads the named instance's sampled storage; `vif.cb.d <= x`
  writes that instance's `drive_pend`/`drive_val`, so LRM 14.16.2 last-write-wins falls
  out. Clockvars are carried by name (`VifClockVar`).
- Interface subroutines through a handle are lowered once per definition with the handle
  spliced as formal 0 like a class `this` (`splice_iface_ctx`, `takes_iface_ctx`); the
  backend installs it as a body-wide instance context, and `CtxOverride` carries an
  **anchor** so a hierarchical reference out of the interface (different anchor and
  `ctx_ty`) cannot GEP the wrong layout (`def_relative_for` gates on it). A bare sibling
  call forwards the context. A nonblocking write inside such a body is a write through a
  handle (`collect_vif_nba` marks it), else it stages into the representative's shadow.
- An event control over an expression of members (`@(vif.a & vif.b)`, with `edge`/`iff`,
  or a list of such terms) is a sampled wait (sample, park on each member, re-evaluate,
  loop) rather than a net, which would read the handle before assignment and freeze on
  the time-zero binding (LRM_NOTES 58). A list also holding a signal or event is refused. A
  process sensitivity list over members stays a wait on each member.
- A member of an interface the design never instantiates is an unconditional run-time fatal
  with a `virtual-interface-never-bound` warning, not a refusal.
- An interface instantiated *inside* the interface (`vif.i.d`) is refused loudly: the
  handle's record says nothing about the nested instance's separate state struct and
  record (`vif_member_signal` requires the member's body to be the one the handle type
  names). A handle taken directly to the inner instance works. **Not yet:** context records
  carrying their children's records.

## Deferred (each loud)

- Multi-driver interface nets (bidirectional bus driven from both sides). **Not yet** verify:
  the original refusal was `record_net_driver_region`'s multi-driver `fail`; multi-driver
  net resolution has since landed in `Nets.cpp`, so this entry may be stale. Single-driver
  signals work.
- Structural modport expression ports (the whole-signal rename works).
- Modport `export`, generic interface ports (`interface p`), `bind` of an interface.
- `$typename` of an interface type (lands with the shared aggregate `$typename` gap).

## Oracle

iverilog handles basic interfaces/modports; it has no virtual-interface support, so every
virtual-interface expectation in `tests/interface_test.cpp` is pinned to the LRM (Verilator
where it agrees).
