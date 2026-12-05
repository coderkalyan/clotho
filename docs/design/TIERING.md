# Tier-up, code swap and deoptimization (design sketch)

Captured from design discussions (2026-07-06, 2026-12-04); revisit before
implementing each piece. Tier 0 (FastISel, greedy regalloc, machine block
placement) and `-O` (`default<O3>`) exist as whole-run choices; branch feedback
(`feedback.md`) exists; an in-run swap exists for comb thunks only ("Swapping
code", `--tier-up`); no interpreter or baseline tier yet.

## The general problem, and why Clotho's shape changes the answer

- Two separable mechanisms: profiling (deciding what/when to promote) and code
  swap (the hard part). Standard JIT machinery (V8/JVM/.NET): tier-0 counters
  per function entry and per loop back-edge, or sampling; a function entered
  from the next call swaps at a trampoline, but a hot loop that never returns
  needs **on-stack replacement** — live state remapped from the tier-0 frame
  into the tier-1 layout at a loop safepoint, mid-function. OSR is the
  expensive, bug-rich part, and JITs build it only because long-running loops
  otherwise never benefit.
- Clotho never needs OSR: every process is a coroutine that parks at
  `@(...)`/`#delay` thousands of times per second of sim time, so execution is
  almost always suspended and the scheduler is the one dispatch point.
- The real problem instead is **coroutine frame layout**: tier-0 and tier-1
  compiles of the same process run CoroSplit under different optimization, so
  they produce different spill sets, and a live frame's resume pointer cannot
  be repointed at tier-1 code.

## Quiescent-point migration (the design)

- Most hot processes are `always` blocks parked at their steady-state wait
  with no live locals — everything persistent is in the signal state struct,
  whose layout is backend-deterministic and identical across tiers. At the end
  of a time step, for each process parked at its steady-state suspend: destroy
  the tier-0 frame, create a tier-1 frame, run it to the same parked wait (the
  self-start path already does this at t0), re-register its awaiter in the
  wait queues. A process mid-body (rare) keeps tier-0 code until it next parks.
  Wait-queue re-registration (entries point at awaiters inside frames) is the
  fiddly part.
- Rejected alternatives: pinning the frame ABI so layouts match fights
  CoroSplit; compiling both tiers upfront defeats the latency goal.
- This is a codegen contract ("steady-state suspends carry no live frame
  state") the backend should start honoring deliberately, not accidentally.

## Profiling

- Superseded by `feedback.md`: exact IR-keyed counters, which a tier-1 compile
  reads as branch weights. The scheduler's activation counts remain a cheap
  "when to promote" signal on top.

## Staging

- **v0**: no per-process profiling. Wall-clock trigger (~250ms) kicks one
  background O3 compile of the whole module (ORC handles concurrent
  compilation of the same IR under a different pipeline); swap everything at
  the next quiescent point via migration above. Profiling degenerates to
  "when", not "what" — right at Clotho's current scale since designs are one
  module.
- **v1**, if whole-module O3 compile time gets painful on big designs:
  per-process resume-count counters, promote only processes above threshold,
  keeping tier-0 for the cold majority.
- An interpreter/baseline tier slots in *under* this unchanged: same
  scheduler-dispatch swap point, with interpreter-owned frames actually easing
  migration rather than complicating it.

## Swapping code

The first in-run swap covers comb thunks, which have no frame to migrate.

- **What swaps.** A schedule group of one row of a unit runs through the unit's
  `<row>.entry`, whose address is in one place only: field 2 of each of its
  instances' `clotho.wake` slots, which the drain reads on every dispatch. A
  multi-row group's root dispatcher calls its rows directly, and a coroutine's
  ramp sits in constant tables and live frames, so neither swaps yet.
- **What compiles.** `run_jit` keeps each unit module's bitcode from before
  optimization. A tier-1 copy of a unit keeps the bodies its entries reach;
  every other definition binds to tier 0's: a global becomes a declaration (a
  constant `available_externally`), an external function `available_externally`.
  A unit module therefore has no local global whose address can matter
  (`Backend::run` exports them under a name of the module's); an `unnamed_addr`
  constant stays local, and the copy may hold its own. The copy is weighted by
  the run's counters (`apply_profile`), its counter stores are dropped, and it is
  optimized and generated at O3, then linked into a JITDylib of its own that
  links against the main one, so its entries' names do not collide.
- **When.** A recompile runs off the sim thread, one at a time, as no other code
  generation does during a run (`select_codegen_tier` sets process-global
  options); its units compile on a pool of `compile_jobs` threads, and the end
  of the run skips the units not yet started. The sim thread installs a finished
  one at the next time-step boundary (`rt_wheel_advance`, every region drained,
  no thunk running, no timer fired yet) by rewriting the slots that hold an old
  entry. The trigger is a developer option (`--tier-up`): after a number of time
  steps, or a stress mode that alternates the two tiers at every boundary, whose
  output must not change.

## Deoptimization

- A tier-1 compile may speculate on **assumptions**, each keyed by the IR site the
  feedback uses: control (an arm that never ran becomes an exit), value (a signal
  constant, never x/z, in a narrow range), dispatch (a monomorphic virtual call).
  Each compiled function records which assumptions it rests on and where each is
  checked. Assumptions come only from profile data.
- **One mechanism: exit to a tier-0 continuation.** A failing guard leaves tier 1
  with "continue at IR instruction i with these values"; the target is the rest of
  the body lowered at tier 0 from i on, the live values its parameters (the rest of
  the current region, then of each enclosing one). Continuations are compiled when
  a guard first fails. A guard at a body's entry is the cheapest case, not a
  separate path. Restarting a body from the top was rejected: it only works for
  pure bodies, so non-pure bodies could never be speculated on.
- What makes exits cheap here: design state is in memory with one layout in every
  tier, and variables are places with joins through memory, so the values live in
  SSA at a guard are the few temporaries of the current straight-line stretch.
  Side effects before the guard already happened exactly as tier 0 would have done
  them, so stores, wakes, staged NBAs and `$display` need no undo. LLVM carries the
  live values with `llvm.experimental.guard` / `"deopt"` operand bundles.
- **Lazy invalidation** for assumptions on rarely written state: the store to a
  watched signal (a bit in the wake mask bound ports already load) repoints the
  dependent thunks' entries to tier 0 at once, so no stale code runs later in the
  same time step; a parked coroutine checks at its resume.
- Deopt requests queue to the end-of-time-step safepoint, which swaps the code
  back or to a recompile without the failed assumption. Per-site deopt counts are
  feedback: past a few, the site is not speculated on again.
- Testing: every guard compiled as failing (output equals tier 0's); seeded random
  failure combined with the forced swap cadence; a checking mode that evaluates
  each assumption against what tier 0 computes.
- **Open:** (1) memory effects must not move across a guard (a store of design
  state sunk or hoisted past it leaves the continuation the wrong memory); check
  LLVM's semantics for guards and deopt bundles, or make guards state barriers.
  (2) A coroutine's continuation is a tier-0 coroutine whose frame is seeded from
  the bundle, the same migration as tier-up generalized to any guard. (3) Locals
  that tier 1 promotes to registers join the bundle and grow the live set. Measure
  the cost of never-failing guards in hot comb code before committing to the shape.
