# Tier-up, code swap and deoptimization (design sketch)

Captured from design discussions (2026-07-06, 2026-12-04). Baseline code and LLVM
O3 mode exist as whole-run
choices; branch feedback (`feedback.md`) exists; an in-run swap to optimized code
exists for thunks only ("Swapping code", `--tier-up`); no interpreter yet.

## Names

The tiers are named by role, not by number (`docs/PRINCIPLES.md` numbers review
tiers), so replacing what produces one does not rename it.

- **Baseline**: the code that runs first, fast to produce, counting when feedback
  is on (`feedback.md`). Today Clotho's own LLVM pipeline (`optimize_module`
  without `o3`: the coroutine passes and a short cleanup; FastISel, the greedy
  allocator, block placement).
- **Optimized**: the profile-driven recompile, with no counters. Each of its
  passes and its layout (profile weights, ext-TSP placement) stays only
  where measured to pay for its compile time.
- **LLVM O3 mode** (`-O`, `SimulationConfig::o3`): `default<O3>` and Aggressive
  code generation for the whole run. Transitional and outside the ladder.
- **Tier-up** moves code from baseline to optimized; a **swap** installs it at a
  time-step boundary.

## The general problem, and why Clotho's shape changes the answer

- Two separable mechanisms: profiling (deciding what/when to promote) and code
  swap (the hard part). Standard JIT machinery (V8/JVM/.NET): baseline counters
  per function entry and per loop back-edge, or sampling; a function entered
  from the next call swaps at a trampoline, but a hot loop that never returns
  needs **on-stack replacement** — live state remapped from the baseline frame
  into the optimized layout at a loop safepoint, mid-function. OSR is the
  expensive, bug-rich part, and JITs build it only because long-running loops
  otherwise never benefit.
- Clotho never needs OSR: every process is a coroutine that parks at
  `@(...)`/`#delay` thousands of times per second of sim time, so execution is
  almost always suspended and the scheduler is the one dispatch point.
- The real problem instead is **coroutine frame layout**: baseline and optimized
  compiles of the same process run CoroSplit under different optimization, so
  they produce different spill sets, and a live frame's resume pointer cannot
  be repointed at optimized code.

## Profiling

- Superseded by `feedback.md`: exact IR-keyed counters, which an optimized
  compile reads as branch weights. The scheduler's activation counts remain a
  cheap "when to promote" signal on top.
- Value assumptions are chosen from value stability (`feedback.md`, "Value
  stability"): instance state sampled at time-step boundaries, each signal's
  changes between samples counted, joined over the instances of its unit.

## Swapping code

The in-run swap covers thunks, which have no frame to migrate.

- **What swaps.** A thunk schedule group runs through one function whose address
  is in one place only: field 2 of each of its `clotho.wake` slots, which the
  drain reads on every dispatch. For a group of one row of a unit that is the
  unit's `<row>.entry`; for a group of several rows (S10 of
  `scheduler-rules.md`), the root dispatcher that calls each row directly. A
  dispatcher is recompiled with its rows: each row is an entry of its unit's
  copy, so the copy defines it, and the recompiled dispatcher's calls bind to
  those definitions first. Baseline code keeps its direct calls and shared
  subscriptions. A coroutine's ramp sits in constant tables and live frames, so
  it does not swap.
- **What compiles.** `run_jit` keeps each module's bitcode from before
  optimization. The optimized copy of a module keeps the bodies its entries
  reach; every other definition binds to the baseline's: a global becomes a
  declaration (a constant `available_externally`), an external function
  `available_externally`. A unit module therefore has no local global whose
  address can matter (`DesignEmitter::run` exports them under a name of the module's),
  and under `--tier-up` neither has root, whose dispatchers name records, wake
  words and the active queue; an `unnamed_addr` constant stays local, and the copy
  may hold its own. The copy is weighted by the run's counters
  (`apply_profile`), its counter stores are dropped, and it is compiled for now
  with LLVM O3 mode's pipeline, then linked into a JITDylib of its own that links
  against the main one, so its entries' names do not collide.
- **When.** A recompile runs off the sim thread, one at a time, as no other code
  generation does during a run (`select_codegen` sets process-global options);
  its units compile on a pool of `compile_jobs` threads, and the end of the run
  skips the units not yet started. The sim thread installs a finished one at the
  next time-step boundary (`rt_wheel_advance`, every region drained, no thunk
  running, no timer fired yet) by rewriting the slots that hold an old entry. The
  trigger is a developer option (`--tier-up`): after a number of time steps, or a
  stress mode that alternates baseline and optimized code at every boundary,
  whose output must not change.
