# Runtime-indexed constant tables

Tier-3 decisions for elaboration-constant aggregates (`localparam int P[0:3] = '{...}`, a
package/overridden/class parameter, `localparam string S[]`) read with a runtime index.
Normative; code that disagrees is drift unless the decision changes first. `**Not yet**`
marks such drift.

## Decisions

- Elaboration constants are deliberately outside `sigmap_`; a table is materialized as a
  signal on demand at the single hook every failing shape shared: `value_lvalue` routes a
  `Parameter`/`Specparam` root to `const_table_signal` (`src/lower/Types.cpp`), one signal
  per parameter symbol, memoized in `sigmap_`. Element/range selects, member access,
  whole-array copy and by-value actuals then work unchanged, including LRM 7.4.6
  out-of-range reads (`int` → 0, 4-state → x) through the existing select path.
- Two modes chosen by whether the value has a static image:
  - **Baked** (integral, real, enum, packed struct, class/chandle `null`, fixed unpacked
    arrays and unpacked structs of those at any nesting): `append_const_image` flattens the
    `ConstantValue` leaf-major (array elements back to back, struct fields in declaration
    order) into `SignalInfo::const_data`, and the backend's `slot_const` emits it as the
    state field's static initializer in the signal's own slot layout (`const_slot` flat,
    `const_agg` walking the IR type and storage type in lockstep). Nothing executes at time
    zero; `init_state` skips these signals; `analyze()` seeds the table's z/x bits from the
    image (nothing stores into a table, so the may-z fixpoint never sees it, and a parameter
    may hold z).
  - **Seeded** (anything with a heap-backed leaf: string, queue, dynamic array, associative
    array, aggregates containing them): only the runtime can build those handles, so
    `emit_const_seed` writes the value once in the run-once `PreInit` process, walking the
    elaborated `ConstantValue` rather than the initializer expression (a defparam/config/
    `--G` override installs a value with no initializer, and an instance override's expression
    is bound in the instantiating scope). Seeds are emitted at first reference, so a
    declaration initializer that reads a table still sees it.
- Layout is a backend decision (may-z narrowing, 2- vs 4-state planes), so the image is a
  canonical pooled blob assembled into slot layout backend-side, never pre-laid-out in the
  frontend. The image must round-trip 4-state planes exactly (pinned by the x/z case in
  `tests/const_table_test.cpp`).
- Tables are registered **unscoped**, not into the referencing instance's `InstanceScope`:
  per-scope signal order, and so the backend's state layout, stays as Collect built it
  (what makes lazy materialization during Emit safe), and the table stays out of the VCD
  hierarchy walk without a `hidden` flag. A future change that scopes them reintroduces
  the ordering hazard.
- `SensitivityCollector::record_read` skips parameters outright (a parameter is not a
  variable, LRM 9.2.2.2/9.4.2.2), keeping "symbols not in `sigmap` carry no sensitivity".
- `lower_constant` gained `isString`/`isNullHandle` branches, so a scalar `localparam string`
  and a `null` handle parameter fold.
- Rationale for baking over per-element `PreInit` seeding: seeding costs ~32 µs of JIT per
  element (65536 entries: 2.1 s) and duplicates data and init code per instance; baking is
  free at run time (4096-entry sum loop 0.13 s vs 0.49 s as a `const` variable; 65536:
  0.26 s vs 5.51 s). A seeded table costs what the `const` variable costs, which is why the
  split is by capability, not convenience.

## Not yet / out of scope

- **Not yet:** one shared `.rodata` copy per parameterization (`storage_ptr` returning an
  `isConstant` global memoized by the pooled blob `Ref`); today each elaborated parameter
  symbol carries its own copy, so N instances with one override duplicate the bytes.
- **Not yet:** folding the per-access packed-parameter spill (`make_arg_temp`, a fresh
  `__taskarg` temp per select, which also leaks into VCD as `$var reg 8 # __taskarg0`) into
  this mechanism.
- Wildcard-index associative array (`int A[*]`) with a key constant wider than 64 bits;
  a queue/associative array whose element is itself an aggregate or container; whole-array
  copy, by-value pass and NBA of a `string` array (fail the same way for variables,
  `docs/TODO.md` "Unpacked arrays of `string`"); a whole unpacked-array parameter in a
  general rvalue context and `P.sum()` and friends.

## Oracles

iverilog 13 rejects unpacked array parameters outright ("sorry: unpacked array parameters
are not supported yet"): use the `const` variable equivalent for value and out-of-range
semantics. Verilator 5.050 accepts them but wraps out-of-range indices (`P[4]` on `[0:3]`
prints element 0), so it is no oracle for LRM 7.4.6. Tests: `tests/const_table_test.cpp`.
