# Per-definition LLVM modules (module split) decisions

The single design-wide `llvm::Module` is split into one module per elaborated unit
plus a root module. This is a partition of the backend's output drawn after every
whole-design decision; `modular-compilation.md` replaces it with units the frontend
produces and the backend compiles independently. Normative; code that disagrees is
drift unless the decision here changes first. **Not yet** marks decisions the code
does not follow.

## Partition

- A unit is an `ir::Design` unit (one specialization), keyed by `InstanceScope::unit`
  (a scope with none is a unit of its own). Its module is named by
  `InstanceScope::unit_key`: the definition name, plus a body hash when several units
  share the name.
- `M_unit`: the unit's groups (lowered once per family of instances that lower alike,
  run with the instance's record), its functions and tasks, the entry of a
  one-row schedule group (takes the address of its process's wake slot and the
  instance's record), and the commit function of each NBA block those bodies
  register (`void(desc)`, `desc` = `{commit fn, writer's record, next}` in root's
  `clotho.nba_blocks`).
- `M_root`: instance storage, records, wait queues, the block descriptor table,
  dispatchers of schedule groups spanning instances, `clotho_main`/`sim_drain`/
  finals, the seed loop, DPI export thunks, package/`$unit` processes (and their NBA
  commit functions), and lazily created singletons (rings, `clotho.ring_mask`,
  `clotho.enqueue_timer`, `clotho.ev_delay`, trampolines), defined in root whichever
  unit asks first.
- The scheduler holds a **schedule group**: rows waiting on the same (signal, edge)
  set, across any instances and units, share one subscription and one scheduled
  flag; the entry owns the flag timeline, re-arms, and calls each row with its record
  in rank order. A one-row entry is unit code the inliner may fold; a multi-row group
  spans units, so its dispatcher is root glue and row calls are `NoInline`. A
  coroutine group is one function over one frame, so it is its own schedule group.

## Context, symbols, linkage

- One shared `LLVMContext` for all modules during construction, so type memos stay
  shared. Parallel codegen does not change that: `for_each_optimized_module`
  (`ir/llvm/LlvmBackend.cpp`, shared by `run` and `build`) moves each built module
  into a fresh `LLVMContext` via a bitcode round trip, then optimizes, verifies and
  hands it to the caller's consumer on a `-j` thread pool. Bitcode rebuilds types
  structurally, so GEP offsets (field-index vectors) need no context-awareness.
- Symbols are module-owned: a global/function used from another module becomes an
  external declaration through `Backend::sym()` (identity while local, memoized extern
  declaration otherwise). `sym()` must never see null — null checks go before the
  call. Internal constants with non-unique names (`rt_elem_ops` descriptors, string
  sink) duplicate per module.
- Linkage flips Internal→External for cross-unit symbols only. An instance's own
  bodies address its storage through its record (modular-compilation.md, "Code
  generation"); a context without that record names the owner's
  `@clotho.inst.<hier>.state` plus a def-local offset, which folds to
  reloc+addend. NBA staging is addressed through a loaded base pointer
  (`@clotho.inst.<hier>.shadow_base`, `@clotho.nba.shadow_base` for unscoped
  signals), never state plus a constant: a constant shadow-to-live distance lets
  Zen4's memory-renaming predictor forward a shadow store to a live load of
  another signal.

## JIT and build sides

- `run`: `addIRModule` per unit into the main JITDylib; `lookup("clotho_main")` pulls
  root and its extern refs materialize each unit module concurrently. Eager by
  design: the seed loop references every group at startup, so the whole design is
  always reachable and laziness buys nothing.
- **Not yet:** an ORC `ObjectCache` keyed on (unit content key, SimConfig flags,
  clotho version, triple); a definition edit changes other units' ctx *values*
  (root-filled), not their code.
- `build`: `emit_objects` generates each module's object on the worker thread with a
  per-task `TargetMachine` built as a C compiler would (PIC, platform default code
  model, `config.o3`; a JIT target machine defaults to the large code model, whose
  absolute addresses are text relocations a macOS link refuses), writing
  `design.<i>.o` root first; one link of the list (`src/link/Link.cpp`).
  `--emit llvm` links the modules into one text file and is not parallel;
  `--emit llvm-units -o <dir>` writes one file per module.

## Cache stability

- A unit module's text is a function of the unit and the facts its context imposes
  (modular-compilation.md, "Code generation"): symbols lead with the unit key, code
  reaches its instance through the record it is handed and other units through
  bindings, and anything it names in root is a stable-named link symbol declared
  without size (`clotho.nba_block_enqueue`, `clotho.active*`, `clotho.rng`,
  `clotho.wheel`, `clotho.enqueue_timer`). `tests/modular_gate_test.cpp` checks that
  editing one definition changes only that unit's module.
- Design-wide integer id spaces (VCD variables, NBA blocks, triggers, buffers) are
  record fields (base + unit-local ordinal), not immediates or symbols.

## Landmines

- A unit's group is lowered once and shared by its instances ("code once"); a
  lowering that names something of the instance it ran for (`taint`) is not shared.
- `wait_base`, the seed loop and the NBA meta initializer assume queue globals
  resolve as constants; in split form they are root-defined and unit-declared, and the
  meta table stays root-side.
- Module-count explosion on unique-definition designs (hazard3-class): merge
  singleton units below a group-count threshold into root if per-module fixed cost
  shows up. **Not yet:** no threshold exists.
- Root's size is a compile-parallelism ceiling as well as a cache-granularity one:
  with all instance code in root, rocket-chip's root was 30 MB of bitcode (16× the
  next module) and its serial optimize+codegen floored the parallel section at ~1.5×
  on 12 cores despite 260 modules. With root as tables (modular-compilation.md, 3e),
  `build --stat=parallel` on rocket-chip (267 modules, 12 threads) shows root at 14 MB
  and 2.2 s against 3.9 s for the longest module and 61 s total; the parallel section
  is 6.1 s of a 9.4 s compile, and what remains serial is building every module in one
  context (~1.8 s) and writing bitcode (1.4 s).
