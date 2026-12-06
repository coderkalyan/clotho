# Debug adapter (`clotho dap`)

A stdio Debug Adapter Protocol server that runs a design and, in later stages,
stops, steps and inspects it. Expands the one scheduled row for the DAP adapter
in `lsp.md`. The decisions here are normative; **Not yet** marks one the code
does not follow today. `D<n>` stage labels are local to this document.

The protocol is nearly free and the target is not. DAP's base protocol is
byte-identical to LSP's, so the wire layer was a move rather than a rewrite.
What is expensive is that the simulation is one monolithic JIT'd function
entered exactly once, with no debug info, unwind data, process registry or
runtime symbol table: a debugger cannot stop it from outside, only where
generated code already calls back into the runtime. Everything below follows
from that. Consequently stopping on an assertion failure needs no codegen
change (four report choke points already carry a compile-time `file:line`),
and statement stepping is the one item that needs new per-statement emission.

## Status: D0 landed

- `clotho dap` (`src/dap/`, target `clotho_dap`) serves the base protocol over
  stdio: framing, monotonic `seq`, the `initialize` -> `initialized` ->
  configuration -> `configurationDone` -> `launch` handshake. It runs the
  design as a child process (`src/dap/Design.cpp`), streams its stdout and
  stderr as `output` events, and reports `exited` + `terminated` with the
  design's own status. `disconnect` and `terminate` end the design.
- Every stop-shaped capability is reported false and every stop-shaped request
  is refused by name with the stage that implements it; `setBreakpoints` is
  answered with each breakpoint unverified ("arrive in D3"); `threads` returns
  one thread; `stopOnEntry` is refused. There is no partially working
  breakpoint. `tests/dap_test.cpp` drives the real process over pipes.
- The framing layer is `src/transport/` (namespace `clotho::transport`), its
  own libc-only target linked by `clotho_lsp` and `clotho_dap` alike, so
  neither links through the other and the language server's LLVM-free
  invariant survives a debugger that must link the JIT.
- `clotho dap` takes no arguments (accepting and ignoring flags is silent
  acceptance, as for `clotho lsp`). `launch` carries the configuration; its
  primary field `args` is the `clotho run` argument tail handed to the design
  process, so the existing option parser is the only thing that parses it; `cwd`
  and `stopOnEntry` are the DAP-shaped additions. `attach` is declined. One
  adapter serves one session and one run, then exits; `restart` is declined.

## Starting point and blockers

- Reusable: the language server's topology, dispatch table, batch-prescan
  cancellation and glaze envelope (as design; the code is in an anonymous
  namespace); every IR instruction's source location (`Ir::loc`, mandatory in
  `Builder::emit`) and the span on `Process`, `Function`, `AssertionMonitor` and
  `SignalInfo`; `SourceContext` and the language server's range/URI conversion
  (DAP is 1-based, a `+1`); and the codegen knobs a debug mode needs (`fuse`,
  `comb_fuse`, `thunk`, `dedup`, `SimulationConfig::as_written`), each
  documented as semantics-preserving and deliberately not on the CLI.
- The simulation cannot be driven from outside: `clotho_main` calls
  `rt_sim_run` once, and `sim_drain` holds the whole LRM 4.4 region model as
  basic blocks. There is no scheduler callback or step entry. This decides the
  self-stop design below.
- A process body between suspension points is straight-line code with no
  polls (`rt_finishing` is tested only on the queue-empty edge; testing after
  every resume measured +2.2% on picorv32).
- No LLVM debug info; locations reach machine code only as baked strings at
  report sites. JIT'd frames carry no unwind data (why `$finish` is
  cooperative), so no native stack walk.
- No process registry, and process-to-runnable is not 1:1 (fusion, thunk
  elision, dedup; `Preponed`/`Observed`/`Final` processes are ramped, resumed
  and destroyed inline). No runtime name-to-signal map (`vcd_register` does not
  retain names; DPI has one flat scope). Change detection is emitted only for
  signals with waiters or a VCD index (assigned only under `$dumpvars`). Frame
  locals have no names. `Wheel` cannot be queried.
- Three paths `std::exit` past every hook: `rt_oscillation_abort`,
  `rt_null_handle` and allocation failure.
- No project model (file sets are slang flags, hence `launch.args`), and
  `clotho_lsp` must not host the adapter: its target exists partly to fail the
  build if the server reaches for LLVM, and an adapter links `clotho_ir`.

## DAP shape against Clotho

- Framing is identical to LSP; `seq` is a new obligation, stamped at
  serialization time on the dispatch thread; lifecycle is inverted (the adapter
  sends `initialized`); errors are `success:false` + `message`; `output` events
  carry `$display` and adapter logging. A filter's `default` field is a C++
  keyword, so the first `glz::meta` specialization enters with D1, confined to
  that one type.
- `SteppingGranularity` is a closed three-value enum; breakpoint modes extend
  breakpoints only. Independent thread resume is declined (one scheduler):
  always `allThreadsStopped: true`. Reverse execution (snapshot plus replay) is
  what a deterministic simulator offers that a software debugger cannot; out of
  scope for D0-D5. The universal extension surface is the debug console.

## Mapping

- **Threads**: one DAP thread per elaborated `Process`, all stopped and
  resumed together. Id is the `Module::processes()` index offset so 0 is never
  valid; name is the instance path plus activation kind and declaration line
  (`top.cpu.regfile: always_ff @ regfile.sv:41`). **Not yet:** needs a static
  process table (`clotho.dbg.procs`: sched-flag address, span, scope, activation,
  registered once via `rt_dbg_register_procs`) and a `clotho.dbg.cur_proc`
  store per activation, in debug codegen mode only (fusion, thunk elision and
  dedup break the 1:1 assumption). `Preponed`/`Observed`/`Final` processes get
  a thread id only while running (`thread` event, `started|exited`).
- **Stack trace**: three frame kinds, innermost first. Instance hierarchy
  (`InstanceScope`, static; needs one frontend field since `InstanceScope`
  carries no `SourceLoc`; D2); process (`Process::span` plus current
  statement; D2/D3); task and function calls (D5). Functions lower to real
  calls and tasks to coroutines, but a blocked task stores only its caller's
  handle and there is no unwind data, so a call stack must be an explicit
  shadow stack Clotho maintains, pushed and popped by emitted debug-mode code.
  Instance frames get `presentationHint: "subtle"` with the instantiation site
  as source; frames are mostly not call frames, a view no software debugger
  produces. `scopes` hangs a `Locals` scope of `InstanceScope::signals` off a
  frame.
- **Exception breakpoints** (D1, best-supported): `rt_severity`,
  `rt_defer_report`, `rt_observed_case_violation` and `rt_finish_coop` carry
  everything reportable (`$info`/`$warning`/`$error`/`$fatal`, immediate and
  deferred assertion failures, `unique`/`priority` violations,
  `$finish`/`$stop`). Filters and defaults: `fatal` on, `error` on, `warning`
  off, `info` off, `case-violation` off, `stop` on, `finish` off, `bounds`
  (`rt_bounds_report`) off. The banner is a pre-rendered `"<file>:<line>: "`
  string, so each report ABI gains a constant site record modelled on
  `rt_bounds_site` (which improves existing diagnostics too). The three
  `std::exit` paths must park first under a debug session. `exceptionInfo`
  returns `{exceptionId: filter, description, breakMode: "always", details}`.
- **Data breakpoints** (D4): `rt_vcd_touch` behind the `rt_vcd_active` byte
  (`emit_guarded_vcd_touch`) is the template. Needs a debug symbol table, not
  the VCD index: watchables must not require `$dumpvars`;
  `service_after_write` emitted unconditionally for them (debug mode only);
  the callout stops at the store with the pre-write snapshot
  (`service_snapshot`). `read` is declined, not ignored: `accessTypes:
  ["write"]` only, an armed `read` returns `verified: false`.
- **Stepping**: `next` (`statement`/`line`) runs to the next statement or line
  boundary in the current process, stepping over calls, stopping where the
  process resumes if it suspends; `stepIn` enters the call; `stepOut` needs the
  shadow stack (D5); `continue` free-runs to a stop or end; `pause` stops at
  the next stop point of any process. Simulation-time advance is the debug
  console, not a granularity (overloading `instruction` to mean delta cycle was
  rejected as a lie, as was a stateful step mode): `step delta`, `step time`,
  `run 100ns`, `run to 1us`, `run settle`, each answered with an `output` event
  and a `stopped` event (`reason: "step"`, a description naming what happened),
  later also as custom requests (`clotho/stepDelta`, `clotho/runUntil`).
  A source line in a generate loop exists once per instance; stepping is scoped
  to the current thread, hence one instance.
- **No DAP shape**: waveform view (VCD; WCP is adjacent), coverage,
  `disassemble`/`readMemory`/`writeMemory`/instruction breakpoints (declined: no
  instruction stream), `goto`/`restartFrame` (no program counter),
  `setVariable`/`setExpression` (deferred: depositing mid-instant is
  `force`-shaped with LRM semantics to get right).

## Structural decisions

- **A stop is the simulation parking itself inside a runtime callback while
  something else services the protocol** (`rt_dbg_stop`), because blockers 1
  and 2 rule out a controller that single-steps a target without restructuring
  `emit_active_run`. The handshake is stop-the-world: the simulation publishes
  its stop reason and blocks, so design state is quiescent by construction and
  needs no synchronization. The gate is one plain non-atomic byte tested inline
  (`rt_dbg_active`, as `rt_vcd_active` and `rt_finishing`). **Not yet:** whether
  the design stays a child process (control channel over a pipe: a round trip
  per state read, but survives the three `std::exit` paths) or moves in-process
  as a thread parked on a condvar (`variables` is a pointer read, any abort ends
  the session) is D1's to settle; a design under debug is broken by definition,
  but every later stage pays for the boundary.
- Stop granularity is exactly the places generated code calls the runtime: D1
  gets the four report sites free; everything finer emits a callout and a
  branch. `pause` is not instantaneous and arrives with D3, when statement stop
  points exist; before that the capability is off, declined, not faked.
- **`clotho dap` compiles in a debug mode** (`SimConfig::debug`, **Not yet**):
  it forces `fuse`, `comb_fuse`, `thunk` and `dedup` off, runs with
  `SimulationConfig::as_written` (every declared signal keeps storage; a comb
  group's local net would otherwise live in an alloca and be uninspectable,
  comb-fusion.md), and enables each phase's debug emissions. Machine codegen is
  already `CodeGenOptLevel::None` unless `o3`, but the baseline pipeline's
  `inline` and `sroa`/`instcombine`/`dce` still destroy frame locals. Debug mode changes
  performance and observability, never semantics: the existing suite must pass
  identically with it on. The adapter names the mode in an `output` event at
  launch and `clotho run --debug` (a `run`/`build`-scoped option needing a
  `check_scope` row, **Not yet**, lands with D2, the first stage needing
  process-to-coroutine 1:1) reproduces the build from a shell.
- **A static debug symbol table as constant data** (`clotho.dbg.scopes`,
  `clotho.dbg.vars`: hierarchical name, declaration location, width, flags,
  plane pointers; one `rt_dbg_register` at startup), walked from the
  `InstanceScope` tree like VCD's, not a runtime-built one. Plane pointers are
  stable for the run. It needs a plane-to-SystemVerilog-literal formatter
  (none exists for scalars; `vcd_read_planes` is the base) and a `type`
  string from the interned IR type. Frame locals stay out until D5 (retain the
  name in `fn_local`, keep frame slots in memory). It subsumes VCD's
  registration; unifying them is later cleanup.
- **A session is a process and runs once**: a design ending in `$finish` must
  not run in a process that continues. The design as a child process keeps
  `$display` off the protocol's descriptor and gives `terminate` and
  `disconnect` something real to do.

## Other decisions

- `$stop` under a debug session is approved but **Not yet**: today it is
  identical to `$finish`; with a session attached and the `stop` filter on it
  parks, detached behaviour unchanged. It lands with D1 and is the one semantic
  change in this document.
- Statement boundaries are a sparse sorted index on `Ir`, alongside the
  existing sparse `ends_` map, populated by `Lower` only when asked, not a new
  `Inst::Tag` (which would touch every switch over tags for pure metadata).
  D3's to settle.
- `error_on_missing_keys` stays `false`; the dispatcher validates `type` and
  `command` by hand (a non-request is logged and dropped, an empty `command`
  never reaches a handler).
- Testing is a deadline-driven live session (`tests/dap_test.cpp`), bounded by
  a deadline rather than a message count, since a chatty testbench emits many
  `output` events before its first response. POSIX only.

## Sequencing

Every stage ships standalone value.

- **D0** (landed): transport extraction, envelope, lifecycle, launch, output
  events, exit reporting.
- **D1**: stop on assertion, severity and `$stop`; `setExceptionBreakpoints`,
  `exceptionInfo`; site records on the four report ABIs; the park-and-resume
  handshake; one synthetic thread and frame from the site. No backend change;
  the highest-value feature.
- **D2**: `SimConfig::debug`; process table and `threads`; instance-hierarchy
  `stackTrace`; debug symbol table and scalar formatter; `scopes`/`variables`.
- **D3**: statement stop points; `setBreakpoints`, `breakpointLocations`;
  `next`/`stepIn`; `pause`; console `step delta`, `step time`, `run to`.
- **D4**: unconditional change detection for watchable signals;
  `dataBreakpointInfo`/`setDataBreakpoints`; old and new value in the stop
  description. Does not depend on D3: a watchpoint stops at a store.
- **D5**: shadow call stack; retained local names; task and function frames;
  `stepOut`; `evaluate` over hierarchical names; `textDocument/inlineValue`.
- Unscheduled: a control channel, `restart` and crash isolation; snapshot and
  reverse execution (needs D2's state model).
- D1 precedes threads (assertion debugging is the commonest RTL task); D2
  precedes D3 (variables beat breakpoints); `pause` is D3 because a Pause
  button that usually does nothing is worse than none.

## Success criteria

- Debug mode costs under 3x simulation time on `hazard3_core` and `picorv32`
  (worse and users debug with `$display`).
- The full suite passes bit-identically with `SimConfig::debug` forced on.
- Stop-to-`variables` under 100 ms on a design with 100k signals.
- Every declined request declines loudly; none returns `success: true` with an
  empty or invented body (PRINCIPLES.md).
