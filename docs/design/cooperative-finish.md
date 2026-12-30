# Cooperative `$finish`

The maintainer's decisions for ending a run: `$finish` returns through ordinary
code instead of `longjmp`ing out of live JIT'd coroutine frames, and costs
nothing in designs that never call it. They are normative. Code that
disagrees is a bug unless the decision here is changed first.

## Why

- A `longjmp` across live coroutine frames (a) aborts the process on Windows,
  where `longjmp` unwinds and JIT'd frames register no unwind data; (b)
  leaks the abandoned frames and leaves any runtime global caught mid-update;
  (c) forced the test harness to run `$finish` designs in a child process
  (`tests/Subprocess.h`). glibc/Darwin only worked by not walking handlers.
- Compensating at the *next* run's start (`rt_run_init`, `rt_nba_reset`)
  repairs the following run rather than leaving a clean one;
  both seams now exist, but `$finish` should itself leave a clean state.

## Protocol

- `rt_finish_coop` sets `rt_finishing` and **returns**. Nothing in the
  simulator longjmps; the only non-local exit left is the oscillation abort
  (`std::exit(1)`: a non-converging design has no settled state to return).
- A `Finish` op branches to its own function's epilogue; everything after it
  in that block is dead (LRM 20.2 — simulation ends), so it stays
  `unreachable` and prunes as before. A process/task coroutine body branches
  to its cleanup, returns, runs `coro.end` and frees its own frame.
- After a `$finish` only `final` procedures run. A thread that ends while the run
  is finishing therefore wakes nobody who would run user code: not a parent at a
  `join` or `wait fork`, nor an `await`. Their frames stay parked for teardown. A
  task still wakes its caller, which tests the flag and leaves. A fork child run
  inline that finished the run stops its parent the same way. Only a body with a
  way out for `$finish`, or a design with a program, tests the flag before these
  wakes: no other thread ends while the run is finishing.
- Only **may-finish** call sites are tested after the call (branch to the
  caller's epilogue; a function's return value is poison, nothing reads it).
  A function/task is may-finish if its IR contains `Finish` (or `$fatal`, or
  the oscillation abort) or it calls a may-finish callee — a memoized
  closure over the call graph (shape of `close_fn`; `ir::collect_callees` is
  the one call-edge authority, incl. fork children). A virtual call can reach
  any override, so once anything finishes, a virtual call site is tested. A
  DPI import is tested too: its native C can call back into an `export
  "DPI-C"` body that reaches `$finish`. Measured instrumentation:
  picorv32 4 sites, hazard3 0, cv32e40p 0 (`--stat=finish` prints the
  population).
- The drain loop tests the flag **once per settle wave** (on the queue-empty
  edge, with the finishing body emptying the active ring itself), not per
  activation: a per-activation test cost +2.2% on picorv32 (`sim_drain` is
  `-O0`/FastISel); the wave test cost +0.95%. A design with no `$finish`
  skips the test.
- Teardown after the drain: run `final` blocks, destroy coroutine frames still
  parked at a suspend (the scheduler holds every handle), close the VCD,
  reset runtime globals (`sim_teardown`). `rt_sim_run` returns normally; no
  `setjmp` remains.
- A fatal that `std::exit`s (oscillation, `rt_null_handle`, allocation
  failure) never reaches teardown, which is why `rt_run_init` also resets
  pools at run start; neither subsumes the other.

## Ending a run from outside the design

- `--stop-time` and SIGINT are acted on only in `rt_wheel_advance`, the one
  call between two time steps — the only point where the finished step is
  complete (dump sampled, no process mid-body) and the next not started, so
  the dump stops at a whole step. It returns zero (idle wheel); `rt_sim_run`
  distinguishes them by `Halt`.
- Stop time: stop tick is the stop time rounded **up** to the design tick, so
  no event the user's time reaches past is dropped; when the next event is
  later the wheel clock is moved to the stop tick (`WheelImpl::skip_to`), so a
  `final` block's `$time` agrees with the report, as after a `$finish` at that
  instant. `final` blocks **run**; exit status 0; `clotho: stopped at
  --stop-time <t>`. A design that runs out of events first prints nothing.
- SIGINT: `final` blocks do **not** run (Ctrl-C asks for the run to end now);
  the coverage report is still written; exit 130; `clotho: interrupted at <t>`.
  The handler sets a flag, and while a constraint solve runs, which can keep
  the run from the next time step for as long as it takes, it also writes
  `clotho: still in randomize() of class <C> at <file>:<line>` (not on Windows,
  where it runs beside the solving thread). It exists only for the span of the drain
  (Ctrl-C during compilation keeps its default), is one-shot (`SA_RESETHAND`,
  so a second Ctrl-C ends a process spinning with no timing control), restores
  the previous disposition (the JIT also runs in the test runner and the
  language server), leaves a SIGINT ignored on entry ignored, and uses
  `SA_RESTART` so a blocked stdin read is not turned into a spurious EOF.
- Cost: a run using neither pays a load and a predictable branch per time
  step, on a path already crossing into the runtime.

## Gaps and non-goals

- `$finish` inside a DPI export: the cooperative return cannot unwind
  foreign C frames in between; the flag is tested after the DPI call so the
  caller stops once C returns. The foreign C code itself continues to run
  after the export returns, which is the residual risk (no loud guard).
- `$finish` inside a plain function reports real simulation time: the wheel is
  a module global (`clotho.wheel`) every body binds (covered by
  `tests/llvm_backend_test.cpp`).
- `$stop` shares the path and terminates like `$finish`; behaviour unchanged,
  not corrected. Non-goals: convergence with iverilog on `$stop`, and
  LRM-correct interactive-`$stop` semantics. One difference: a `$stop` in a
  final procedure leaves the other final procedures to run, which 9.2.3 forbids
  only after `$finish`.
- Cost was measured as +1.4% sim on picorv32 after the full conversion
  (four instrumented call sites on the testbench's hot AXI path); hazard3
  and cv32e40p instrument nothing.
