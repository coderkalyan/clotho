# DPI-C — direct C function and task imports (LRM 35)

Tier-3 design doc for DPI-C import/export. Normative: records the decisions
behind the implementation; code that disagrees is a bug unless the decision
changes first.

## Scope and status

- Import: scalar/packed-vector/`chandle`/`string` args and scalar/`chandle`/
  `string` returns, `input`/`output`/`inout`, `pure`/`context`, both
  `function` and `task` (LRM 35.8). Export: same directions plus `real`, any
  number of tops.
- `--dpi-lib` dispatches by **file format**, not by import-vs-export: `.so`
  (`dlopen`) or `.o`/`.a` (JIT-linked via ORC's own linker, both
  directions).
- 1-D open arrays (LRM 35.5.6.1) work in every direction for import, except
  that a dynamic-array actual for an `output` formal is illegal (LRM 7.7); a
  packed element marshals through constant-trip inline LLVM IR at any width.
  #583 lists the actuals that do not work yet.
- DPI tasks: T1 (zero-time case) landed both directions, byte-identical to
  verilator.

## Why scalar-first is the performance floor

- LRM Table 35-1 scalar-mapped types pass by value as native C scalars;
  Clotho's narrow 2-state value *is* the C scalar, so the boundary is a
  register move with no scratch buffer. Everything wider (vectors, open
  arrays, strings) maps to pointer-passed chunked buffers needing a
  de-interleave marshal. Nailing the zero-overhead scalar path first fixes
  the architecture at its fastest point; the wide path is a bounded
  follow-up that never taxes it.
- The SV type *kind* selects the path, not the width: `int` is scalar-fast,
  `bit[31:0]` (same 32 bits, a packed array) is vector-slow.

## Scalar marshal

- A DPI import reserves a `FunctionId` carrying the C linkage name (recovered
  from the syntax, since slang doesn't store it on the symbol — mirrors
  slang's own empty⇒SV-name rule), `is_dpi`/`is_pure`, and a per-param+return
  C scalar descriptor. The IR body is empty; `lower_user_call` is unchanged,
  only the backend branches on `is_dpi`: no leading `ptr state`, no
  plane-pair expansion, `readnone`+`willreturn` on `pure` so `-O` can
  CSE/hoist/DCE (verified in emitted IR: `square_pure(6)+square_pure(6)`
  emits one call under `-O`, two without `pure`).
- 2-state scalars take the value plane (`must_of`) truncated/extended to the
  C width — essentially free. The one non-trivial coercion is scalar
  `logic`↔`svLogic`: svdpi.h's `{0,1,z=2,x=3}` is not Clotho's plane order,
  so it costs a handful of selects, scalar-`logic`-arg only.
- `output`/`inout` scalars pass by pointer; the C scratch is
  `entry_alloca`-hoisted to the function/coroutine entry so a DPI call in a
  loop does not grow the stack per iteration.

## Packed vectors (Phase 3)

- `bit[N]`/`logic[N]` wider than a scalar map to `svBitVecVal*`/
  `svLogicVecVal*` — 32-bit chunk arrays by pointer, args-only (slang
  rejects a packed-array DPI return, LRM 35.5.5).
- 2-state vectors are inline, no helper: the value-plane spill *is* the
  canonical chunked layout. 4-state vectors call a runtime helper
  (`rt_dpi_pack/unpack_logicvec`: `aval = may & ~z`, `bval = must^may`,
  interleaved into `{aval,bval}` pairs) rather than inline IR — compile-time
  (inline is O(width/32) instructions per arg; a helper is one call) and
  correctness containment (the chunk/endianness/partial-top-chunk logic
  lives in one tested `-O2` C function, not regenerated per call site) both
  favor the helper. The scalar path stays untouched, so the ~1.8 ns floor
  isn't regressed.

## `chandle` (LRM 6.14)

- Represented as a 2-state `i64`, no new `Type::Kind`: slang already
  restricts chandle ops to `null`/assignment/equality, so clotho never sees
  arithmetic on one, and a distinct kind would force every `Type::Kind`
  switch (layout, slot type, display) to grow a dead case. A chandle is a
  scalar (unlike a vector) and is a valid DPI return "small value".

## `string`

- `input` and `return` landed.
- Input is zero-copy via `rt_string_data` (the `rt_string` NUL invariant
  already makes it a valid C string); return copies the C's NUL-terminated
  buffer into the call's result handle.

## `export "DPI-C"` (V1 landed)

- Needs the `.o`/relocatable-object loader: ORC's own linker resolves the
  C's `import` calls against the design and its `export` calls against
  JIT-compiled thunks, in one link image — exactly LRM 35's static
  single-image linkage model. A `.so`'s undefined symbols bind against the
  *process* at `dlopen` time, before ORC sees it, so a C `foo` could never
  reach a JIT thunk.
- **Scopes** (LRM 35.4, 35.5.3, H.9): a DPI scope is any top/instance/
  generate-block/package/`$unit` that exports a subroutine or declares a
  `context` import. A `context` import brackets its C call with
  scope-enter/leave (only a `context` import pays for it, per 35.5.3). One
  c_identifier exported from several scopes dispatches on the current scope
  at the one call site; a current scope matching none of them is a located
  runtime fatal naming every exporting scope — never a guess at the first
  instance. A c_identifier with exactly one exporting scope is never
  dispatched, reached whatever scope is current (the LRM leaves this
  undefined; every simulator accepts it — UVM's `m__uvm_report_dpi` is
  called this way).
- slang's own export collection keeps only one entry per c_identifier and
  only for scopes it elaborates, which silently dropped every exporting
  instance after the first and, worse, dropped a top-less design's
  package/`$unit` exports entirely (two real `sv-tests` UVM fixtures hit
  this: JIT link failed with `Symbols not found`, not a compile diagnostic).
  Fixed by scanning export directives from each scope's own syntax instead.
- The reverse thunk reuses the import marshal helpers in reverse
  (`dpi_c_to_plane`/`dpi_vec_copyout` for input, `dpi_arg_to_c`/
  `dpi_vec_copyin` for output copy-back); it passes the record of the instance
  that declares the exported subroutine (the root state for a package's), so
  one C name can serve several instances, and seeds `$urandom` from the module-wide
  `@clotho.rng` (C drove the call, so there is no calling process whose
  stream to continue, LRM 18.13).
- Caveat, not guarded: `@clotho.state`'s array fills happen at runtime in
  `main`, not in the global's initializer, so a C call to an export *before*
  simulation starts would see uninitialized arrays.

## DPI tasks (T1 landed)

- LRM 35.8 makes an exported task reachable only from an imported task
  (never from an imported function), so the import and export guards lift
  together as one feature.
- **Reentrancy is the load-bearing clause (35.5.1.5)**: an imported task's C
  code can be simultaneously active on multiple execution threads, because
  an exported task it calls may itself suspend. This rules out a nested
  drain: completion order would then be forced into stack (LIFO) order,
  which 35.5.1.5 explicitly does not require, and `$finish`'s cooperative
  check can't see through the extra C frames a nested drain inserts.
- **Accepted: one pooled OS thread with a strict mutex+condvar baton per
  in-flight import-task frame** — portable, no per-architecture assembly,
  GC-neutral (the collector never scans a machine stack, and `src/` has no
  `thread_local`), and safe because the baton serializes access to the
  runtime's globals. A hand-rolled context switch
  (`swapcontext`-shaped assembly, ~20 ns) was rejected: a switch only
  happens when simulation time advances inside a DPI call, which is paired
  with an event-wheel round trip orders of magnitude more expensive — not a
  hot path, so hand-rolled assembly's portability cost isn't worth it.
- `record.parent`'s existing tag (a packed coroutine handle plus home
  region) grows a "DPI worker *i*" value, so a coroutine epilogue can
  resume either a coroutine handle or hand the baton to a worker with no new
  field.
- Caller identity crosses as **four** globals (not the two originally
  planned), saved/restored around the import-task call because import tasks
  nest: `caller_proc`/`caller_home` (as a function thunk already had, now
  meaningful for a task); `caller_rng` (a task's C call has a real calling
  thread whose `$urandom` stream must continue — unlike the function case,
  which has none); `in_import_task` (unconditional, because the 35.8
  legality check cannot depend on `caller_proc`, which exists only when the
  design uses `process` — unrelated to the clause's legality rule).
- The import-task call site stayed a plain `Call`, not a task call site:
  nothing on the T1 path can suspend, so a task ramp/record slot/suspend arm would be dead weight.
  Fixing this exposed one real gap: `compute_may_finish` had no edge from a
  DPI import to its exports (an import has no IR body to seed from, yet its
  C can call back into an export that `$finish`es) — fixed for both tasks
  and functions, since the import-*function* path had the identical latent
  hole.
- Measured against verilator 5.050 (the only oracle; iverilog 13 does not
  parse DPI-C at all): byte-identical for the T1 round-trip. Two known
  verilator divergences: it declares an exported task's C return as `void`
  (doesn't implement the 35.8 disable-return int, so it can't oracle T3) and
  refuses a timing control inside an exported task at compile time outright
  (can't oracle T2 either).

## svdpi.h runtime

- Packed-vector bit/part-select accessors, the scope API, and 1-D open-array
  accessors (all directions) are pure C over the canonical layout — no
  compiler/IR coupling — so DPI C that `#include`s `svdpi.h` and calls the
  real API now links, not just C that pokes the raw layout.
- The functions C may call are listed in `src/runtime/CApi.def`. The JIT
  defines them for the objects it links, and the program exports them for
  shared libraries. A Windows DLL binds an import to a module by name, which
  the program running the design does not have a fixed one of, so it links
  `libclotho_api.a`: one slot and jump per function, filled from the program's
  exports when the DLL is loaded.
- A library may not define one of these names (`docs/lrm/1016.md`), and the
  loader would silently pick one definition. With `--dpi-lib`, `main` calls
  `rt_svdpi_check_libraries`, which warns for each loaded library that does.
  Objects and archives are not loaded; clotho reads their symbols and warns.
- Open arrays: a formal takes its actual's type and range (35.6.1.1) and is
  passed as an ordinary argument, through a temporary and an assignment on
  return. The backend only describes storage and marshals elements.
- C is handed the actual itself only where no temporary could be told apart
  (`import_may_take_storage`): the import is not `context`, the actual is a
  whole variable, and no other argument can share its storage while one of the
  two is written. If something waits on such an `output` / `inout` actual, its
  value from before the call is kept to compare with, and waiters are woken on
  a change.
- A named-scalar element of an ascending array is zero-copy. A descending
  range is laid out from its lowest index (H.7.3), so its C copy is in reverse
  (`rt_dpi_oa_reverse_copy` for named scalars, a reversed index in the IR for
  packed elements). A packed element marshals via inline LLVM IR at any width
  (a constant-trip loop, since the array size is compile-time-constant for a
  fixed unpacked array) rather than a width-specialized C fast path. The C copy
  is heap-allocated and freed when the call returns, since it is as large as
  the array. An earlier C-marshal implementation
  was dropped: its only edge (autovectorization at `-O0`) was thin for a
  strided-gather FFI boundary, and keeping two bit-exact implementations was
  a standing correctness hazard.
- A dynamic-array actual is zero-copy for named-scalar elements.

## Verification

- iverilog 13 parses neither `import` nor `export "DPI-C"` — not an oracle
  for anything here.
- Verilator is the import oracle only through clotho's own CLI expectations
  (its `--binary` flow doesn't link a bare `.c` shim cleanly) and the export
  oracle byte-for-byte, except it is not a 4-state oracle (drops x/z on an
  `output logic[N]`) and cannot run T2/T3.
- Automated tests round-trip through libc/libm (`abs`, `sqrt`, `malloc`/
  `free` for `chandle`, `strlen` for zero-copy input string, `puts` for the
  whole T1 import-task path) with no `.so` build required. `pure` CSE is checked in emitted IR
  directly, not just behaviorally.
