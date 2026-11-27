# Debug adapter (`clotho dap`) decisions

Decisions for a stdio Debug Adapter Protocol server that stops, steps and inspects a
running simulation (`src/dap/`, target `clotho_dap`; the "Not LSP features" list in `lsp.md`).
Normative; code that disagrees is drift unless the decision here changes first.
**Not yet** marks decisions the code does not follow.

**Status:** D0 landed: framing, `seq` discipline, `initialize` → `initialized` →
`configurationDone` → `launch`, the design as a child process with stdout/stderr as
`output` events, `exited` + `terminated` with the design's status, `disconnect` and
`terminate`. Every stop-shaped request is refused by name with the stage that
implements it (`kPlanned` in `src/dap/Server.cpp`); no partially working breakpoint.
`tests/dap_test.cpp` drives the real process over pipes. D1+ is unbuilt. The framing
layer moved to `src/transport/` (`clotho::transport`), dependency-free, linked by
`clotho_lsp` and `clotho_dap` so neither links through the other and the LLVM-free
invariant on the language server survives.

## What dominates the design

- The simulation is one monolithic JIT'd function entered once (`rt_sim_run` →
  `drain; finals; teardown`; `sim_drain` holds the whole LRM 4.4 region model as basic
  blocks) with no re-entrant step, no scheduler callback and no unwind data. A debugger
  cannot stop it from outside: **a stop is the simulation parking itself inside a
  runtime callback while something else services the protocol.** Stop granularity is
  exactly the set of places generated code calls the runtime.
- Process bodies are straight-line native code between suspension points with no polls
  (`rt_finishing` is tested only on the queue-empty edge — testing per resume measured
  +2.2% on picorv32), so nothing halts between statements today. No LLVM debug info is
  emitted anywhere (verified: no `DIBuilder`/`DILocation`/`setDebugLoc`); locations
  reach machine code only as baked string constants at four report sites.
- No runtime process registry (a process is an LLVM coroutine; fusion, thunk elision,
  twin dedup and inline Preponed/Observed/Final processes break process↔runnable 1:1),
  no runtime name→signal map (`vcd_register` drops the name; VCD indices exist only if
  the design has `$dumpvars`), change detection emitted only for signals with waiters or
  a VCD index, frame locals unnamed (`Function::local_types` is types only), `Wheel` not
  queryable (`advance()` advances and detaches, no peek), and three paths
  (`rt_oscillation_abort`, `rt_null_handle`, allocation failure) `std::exit` past every
  hook. Every IR instruction does carry a `SourceLoc` and `LowerResult::sources` reaches
  a protocol (`range_of`, `uri_from_path`, `LineIndex` are reusable; DAP is 1-based).
- `clotho_lsp` must not host the adapter: the adapter links `clotho_ir` → LLVM by
  construction, which that target exists to forbid. Separate target.

## Protocol decisions

- Framing is identical to LSP (`Content-Length`, optional `Content-Type` ignored).
  Envelope is `{seq, type}` with `int32` ids only; `seq` is monotonic from 1 in each
  direction and stamped at serialization on the dispatch thread before the string
  enters the outgoing queue. Lifecycle is inverted vs LSP: the *adapter* sends
  `initialized`. Errors are `success:false` + `message`; `cancel` is best-effort.
  `error_on_missing_keys` stays `false` (glaze default, as the language server); the
  dispatcher hand-validates `type` and `command` (a non-`request` is logged and
  dropped, an empty `command` never reaches a handler).
- `$display` and adapter logs go through `output` events (`category` stdout/stderr/
  console). Always `allThreadsStopped: true`; `supportsSingleThreadExecutionRequests`
  off (one scheduler drives every process, so resuming one while freezing others is
  not a reachable state). `attach` is declined (no running simulation to attach to);
  `restart` is declined and the client respawns.
- Declined loudly, never `success: true` with an empty or invented body: `disassemble`,
  `readMemory`/`writeMemory`, instruction breakpoints, `goto`, `restartFrame`,
  `setVariable`/`setExpression` on a signal (deposit mid-instant is `force`-shaped with
  LRM semantics to get right first), `stepBack`/`reverseContinue` (the real
  differentiator — snapshot + deterministic replay — out of scope for D0–D5).
  `pause` is declined until D3 (without statement stop points it would usually do
  nothing).
- A session is one process and one run: `clotho dap` takes no arguments (as `lsp`; cli.md)
  and exits after one session. The `launch` request's `args` is a `run` command line
  passed to the design process verbatim (so only the existing `register_options` path
  parses it; no second vocabulary), plus `cwd` and `stopOnEntry`. The design is a child
  process (`self_exe`, the `argv[0]` discovery `lsp.md` uses), which keeps `$display` off the protocol
  stream and lets an aborting design not take the session down. **Not yet:**
  `stopOnEntry` (refused until D1); `on_threads` reports one synthetic thread
  `simulation` while running, not per-process threads.

## Mapping decisions

- Threads: one DAP thread per elaborated `Process` (id = index into
  `Module::processes()`, offset so 0 is invalid; name = instance path + activation +
  line, e.g. `top.cpu.regfile: always_ff @ regfile.sv:41`), all stopped and resumed
  together. Needs a static `clotho.dbg.procs` table (sched-flag address, span, scope id,
  activation) registered once via `rt_dbg_register_procs` and a `clotho.dbg.cur_proc`
  store per activation, both debug-mode only. Preponed/Observed/Final processes get a
  thread id only while running (`thread` event started/exited). **Not yet:** all of it
  (D2).
- Stack trace is the scope chain, not just calls: instance frames
  (`presentationHint: "subtle"`, from the static `InstanceScope` tree, needing one
  `SourceLoc` field `InstanceScope` lacks — D2), the process frame (`Process::span` +
  current statement location, D2/D3), then task/function frames from an explicit
  shadow stack Clotho maintains in debug mode (a blocked task stores only its caller's
  handle and there is no unwind data — D5). A frame's `scopes` is its instance's
  signals; `variables` needs the symbol table below.
- Exception breakpoints (D1, the best-supported mapping, no codegen change): hook the
  four existing report choke points `rt_severity`, `rt_defer_report`,
  `rt_observed_case_violation`, `rt_finish_coop` (plus `rt_bounds_report`). Filters:
  `fatal` (on), `error` (on; `$error`, failed assertion), `warning`, `info`,
  `case-violation`, `stop` (on), `finish`, `bounds` (off unless noted). `exceptionInfo`
  returns the rendered message. The pre-rendered `"<file>:<line>: "` banner must become
  a constant site record beside the call, modelled on `rt_bounds_site`; the three
  `std::exit` paths must park first under a session. **Not yet:** all of it. `$stop`
  under a session parks (detached behaviour unchanged) — the one semantic change; today
  `$stop` ≡ `$finish`. `ExceptionBreakpointsFilter.default` is a C++ keyword, so
  this needs the first `glz::meta` specialization in the repo, confined to that type.
- Data breakpoints (D4): `dataId` is the hierarchical signal path; `accessTypes` is
  `["write"]` only (reads are not instrumented; an armed `read` returns
  `verified: false` with a message). Mechanism follows `emit_guarded_vcd_touch`
  (`rt_vcd_touch` behind the `rt_vcd_active` byte) but through a debug symbol table
  independent of `$dumpvars`, with change detection emitted unconditionally for
  watchable signals (debug mode only) and the callout taking the slot address and
  pre-write snapshot so the stop is *at the store* with old/new value. **Not yet.**
- Stepping: `next`/`stepIn` step statements/lines in the current process (over calls;
  if the process suspends, stop where it resumes), `stepOut` needs the D5 shadow stack,
  `continue` runs to a breakpoint/filter/watchpoint/end, `pause` stops at the next stop
  point. Simulation-time advance is **not** a stepping granularity (DAP's is a closed
  `statement|line|instruction` enum; overloading `instruction` lies and invites
  `disassemble`): it is debug-console `evaluate` commands — `step delta`, `step time`,
  `run <dur>`, `run to <time>`, `run settle` — answered by `output` then `stopped`
  (`reason: "step"`, description like "delta cycle 3 at 1500 ns"), later also custom
  requests (`clotho/stepDelta`, `clotho/runUntil`). One source line in a generate loop
  exists per instance, so stepping stays scoped to the current thread; `stopped` carries
  `hitBreakpointIds[]`. **Not yet:** all of it (D3).
- Statement boundaries: a sparse sorted statement-start index on `Ir`, alongside the
  existing sparse `ends_` map, populated by `Lower` only when asked — not a new
  `Inst::Tag`, which would touch every opcode switch for pure metadata (D3 settles).
- Not DAP: waveform view (VCD/WCP adjacent product), coverage (`docs/TODO.md`).

## Debug mode and symbol table

- `clotho dap` compiles in a debug mode: `SimConfig::debug` forces `fuse`, `comb_fuse`,
  `thunk`, `dedup` off (each already documented "disable for bisection / debugging;
  semantics identical") and enables the debug emissions. Debug mode changes
  performance and observability, never semantics: the existing suite must pass with
  `debug` forced on. The adapter announces the mode at launch via `output`, and
  `clotho run --debug` exposes the same build (a `run`/`build`-scoped option needing a
  `check_scope` row). **Not yet:** `SimConfig::debug` and `--debug` (D2; no `--debug`
  in `src/main.cpp`).
- The runtime symbol table is static constant data emitted in debug mode
  (`clotho.dbg.scopes`, `clotho.dbg.vars`, walked from `InstanceScope`: hierarchical
  name, decl `SourceLoc`, width, flags, plane pointers, stable for the run), registered
  by one `rt_dbg_register`; not VCD's (`$dumpvars`-gated, leaf-name-only, name
  discarded). It needs a plane→SV-literal formatter (none exists for scalars;
  `vcd_read_planes` is the base). Frame locals stay out until D5 (retain the name in
  `fn_local`, keep frame slots in memory).
- The stop handshake is stop-the-world (the simulation publishes its stop reason and
  blocks, which is what makes unsynchronized design-state reads safe); the stop gate is
  one plain byte `rt_dbg_active` tested inline (like `rt_vcd_active`/`rt_finishing`).
  **Open (D1 settles):** keep the design as a child with a pipe control channel
  (round trip per state read, survives the three `std::exit` paths — argument: a design
  under debug is broken by definition) or move it into the adapter as a thread parked on
  a condvar (`variables` is a pointer read, any abort ends the session).

## Sequencing

- D0 ✅ transport, lifecycle, launch, output, exit reporting. D1 stop on
  assertion/severity/`$stop`, exception filters, site records, park-and-resume, one
  synthetic thread and one frame from the site (highest value, no backend change). D2
  `SimConfig::debug`, process table + `threads`, instance-hierarchy `stackTrace`,
  symbol table + scalar formatter, `scopes`/`variables`. D3 statement stop points,
  `setBreakpoints`/`breakpointLocations`, `next`/`stepIn`, `pause`, console step
  commands. D4 unconditional change detection, data breakpoints, old/new values. D5
  shadow call stack, local names, task/function frames, `stepOut`, `evaluate` over
  hierarchical names, LSP `inlineValue`. Unscheduled: control channel/`restart`/crash
  isolation; snapshot + reverse execution (needs D2's state model).
- Ordering: D1 before threads (a one-frame stack with the right line beats a thread list
  with nothing to inspect, and assertion debugging is the most common RTL task); D2
  before D3 (at an assertion stop the question is always "what were the values"); D4
  does not depend on D3 and can overtake it.

## Success criteria

- Debug mode costs < 3× simulation time on `hazard3_core` and `picorv32`; the full suite
  passes with debug forced on; stop-to-`variables` < 100 ms at 100k signals; every
  declined request declines loudly.
