# Tier-up, code swap and deoptimization (design sketch)

Captured from design discussions (2026-07-06, 2026-12-04); revisit before
implementing each piece. Baseline code and LLVM O3 mode exist as whole-run
choices; branch feedback (`feedback.md`) exists; an in-run swap to optimized code
exists for thunks only ("Swapping code", `--tier-up`); no interpreter yet.

## Names

The tiers are named by role, not by number (`docs/PRINCIPLES.md` numbers review
tiers), so replacing what produces one does not rename it.

- **Interpreter** (not built): below baseline, if one is built.
- **Baseline**: the code that runs first, fast to produce, counting when feedback
  is on (`feedback.md`). Today Clotho's own LLVM pipeline (`optimize_module`
  without `o3`: the coroutine passes and a short cleanup; FastISel, the greedy
  allocator, block placement); later possibly a dedicated baseline compiler.
- **Optimized**: the profile-driven recompile, with no counters. Each of its
  passes, its layout (profile weights, ext-TSP placement) and, later, each
  assumption it speculates on (with deopt exits back to baseline) stays only
  where measured to pay for its compile time.
- **LLVM O3 mode** (`-O`, `SimulationConfig::o3`): `default<O3>` and Aggressive
  code generation for the whole run. Transitional and outside the ladder; it is
  to be removed.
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

## Quiescent-point migration (the design)

- Most hot processes are `always` blocks parked at their steady-state wait
  with no live locals — everything persistent is in the signal state struct,
  whose layout is backend-deterministic and identical across tiers. At the end
  of a time step, for each process parked at its steady-state suspend: destroy
  the baseline frame, create an optimized frame, run it to the same parked wait
  (the self-start path already does this at t0), re-register its awaiter in the
  wait queues. A process mid-body (rare) keeps baseline code until it next parks.
  Wait-queue re-registration (entries point at awaiters inside frames) is the
  fiddly part.
- Rejected alternatives: pinning the frame ABI so layouts match fights
  CoroSplit; compiling both tiers upfront defeats the latency goal.
- This is a codegen contract ("steady-state suspends carry no live frame
  state") the backend should start honoring deliberately, not accidentally.

## Profiling

- Superseded by `feedback.md`: exact IR-keyed counters, which an optimized
  compile reads as branch weights. The scheduler's activation counts remain a
  cheap "when to promote" signal on top.
- Value assumptions are chosen from value stability (`feedback.md`, "Value
  stability"): instance state sampled at time-step boundaries, each signal's
  changes between samples counted, joined over the instances of its unit.

## Staging

- **v0**: no per-process profiling. Wall-clock trigger (~250ms) kicks one
  background optimized compile of the whole module (ORC handles concurrent
  compilation of the same IR under a different pipeline); swap everything at
  the next quiescent point via migration above. Profiling degenerates to
  "when", not "what" — right at Clotho's current scale since designs are one
  module.
- **v1**, if recompiling the whole design gets painful on big designs:
  per-process resume-count counters, promote only processes above threshold,
  keeping baseline code for the cold majority.
- An interpreter, or a dedicated baseline compiler in place of today's baseline,
  slots in *under* this unchanged: same scheduler-dispatch swap point, with
  interpreter-owned frames actually easing migration rather than complicating it.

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
  it does not swap yet.
- **What compiles.** `run_jit` keeps each module's bitcode from before
  optimization. The optimized copy of a module keeps the bodies its entries
  reach; every other definition binds to the baseline's: a global becomes a
  declaration (a constant `available_externally`), an external function
  `available_externally`. A unit module therefore has no local global whose
  address can matter (`Backend::run` exports them under a name of the module's),
  and under `--tier-up` neither has root, whose dispatchers name records, wake
  words and the active queue; an `unnamed_addr` constant stays local, and the copy
  may hold its own. The copy is weighted by the run's counters
  (`apply_profile`), its counter stores are dropped, and it is compiled for now
  with LLVM O3 mode's pipeline, then linked into a JITDylib of its own that links
  against the main one, so its entries' names do not collide.
  **Not yet:** measured against the baseline pipeline with the same layout.
- **When.** A recompile runs off the sim thread, one at a time, as no other code
  generation does during a run (`select_codegen` sets process-global options);
  its units compile on a pool of `compile_jobs` threads, and the end of the run
  skips the units not yet started. The sim thread installs a finished one at the
  next time-step boundary (`rt_wheel_advance`, every region drained, no thunk
  running, no timer fired yet) by rewriting the slots that hold an old entry. The
  trigger is a developer option (`--tier-up`): after a number of time steps, or a
  stress mode that alternates baseline and optimized code at every boundary,
  whose output must not change.

## Deoptimization

- An optimized compile may speculate on **assumptions**, each keyed by the IR site
  the feedback uses: control (an arm that never ran becomes an exit), value (a
  signal constant, never x/z, in a narrow range), dispatch (a monomorphic virtual
  call). Each compiled function records which assumptions it rests on and where
  each is checked. Assumptions come only from profile data.
- **One mechanism: exit to a baseline continuation.** A failing guard leaves
  optimized code with "continue at IR instruction i with these values"; the target
  is the rest of the body lowered as baseline code from i on, the live values its
  parameters (the rest of the current region, then of each enclosing one).
  Continuations are compiled when a guard first fails. A guard at a body's entry
  is the cheapest case, not a separate path. Restarting a body from the top was
  rejected: it only works for pure bodies, so non-pure bodies could never be
  speculated on.
- What makes exits cheap here: design state is in memory with one layout in every
  tier, and variables are places with joins through memory, so the values live in
  SSA at a guard are the few temporaries of the current straight-line stretch.
  Side effects before the guard already happened exactly as baseline code would
  have done them, so stores, wakes, staged NBAs and `$display` need no undo. LLVM
  carries the live values with `llvm.experimental.guard` / `"deopt"` operand
  bundles.
- **Lazy invalidation** for assumptions on rarely written state: the store to a
  watched signal (a bit in the wake mask bound ports already load) repoints the
  dependent thunks' entries to baseline code at once, so no stale code runs later
  in the same time step; a parked coroutine checks at its resume.
- Deopt requests queue to the end-of-time-step safepoint, which swaps the code
  back or to a recompile without the failed assumption. Per-site deopt counts are
  feedback: past a few, the site is not speculated on again.
- Testing: every guard compiled as failing (output equals the baseline's); seeded
  random failure combined with the forced swap cadence; a checking mode that
  evaluates each assumption against what baseline code computes.
- **Open:** (1) memory effects must not move across a guard (a store of design
  state sunk or hoisted past it leaves the continuation the wrong memory); check
  LLVM's semantics for guards and deopt bundles, or make guards state barriers.
  (2) A coroutine's continuation is a baseline coroutine whose frame is seeded from
  the bundle, the same migration as tier-up generalized to any guard. (3) Locals
  that optimized code promotes to registers join the bundle and grow the live set.
  Measure the cost of never-failing guards in hot comb code before committing to
  the shape.
