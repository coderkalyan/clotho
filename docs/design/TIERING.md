# Tier-up profiling and code swap (design sketch)

Captured from a 2026-07-06 design discussion; revisit before implementing.
Tier 0 (FastISel, greedy regalloc, machine block placement) has landed;
`default<O3>` is planned; no interpreter/baseline tier exists yet.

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

## Profiling needs no codegen support

- The scheduler already touches every activation — the active-queue push
  (with its `proc_sched` dedup) and wheel ticks can bump a per-process counter
  for free. Resume-count correlates well with work in event-driven sim;
  back-edge counters matter only for processes doing large delay-free internal
  loops, which are rare and scheduler-bounded.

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
