# Debug adapter (`clotho dap`)

A stdio Debug Adapter Protocol server that runs a design. Expands the one
scheduled row for the DAP adapter
in `lsp.md`. The decisions here are normative. `D<n>` stage labels are local to
this document.

The protocol is nearly free and the target is not. DAP's base protocol is
byte-identical to LSP's, so the wire layer was a move rather than a rewrite.
What is expensive is that the simulation is one monolithic JIT'd function
entered exactly once, with no debug info, unwind data, process registry or
runtime symbol table: a debugger cannot stop it from outside, only where
generated code already calls back into the runtime.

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
  basic blocks. There is no scheduler callback or step entry.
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
  carry `$display` and adapter logging.
- Independent thread resume is declined (one scheduler). Reverse execution
  (snapshot plus replay) is what a deterministic simulator offers that a
  software debugger cannot; out of scope.

## Mapping

- **No DAP shape**: waveform view (VCD; WCP is adjacent), coverage,
  `disassemble`/`readMemory`/`writeMemory`/instruction breakpoints (declined: no
  instruction stream), `goto`/`restartFrame` (no program counter),
  `setVariable`/`setExpression` (deferred: depositing mid-instant is
  `force`-shaped with LRM semantics to get right).

## Structural decisions

- **A session is a process and runs once**: a design ending in `$finish` must
  not run in a process that continues. The design as a child process keeps
  `$display` off the protocol's descriptor and gives `terminate` and
  `disconnect` something real to do.

## Other decisions

- `$stop` is identical to `$finish`.
- `error_on_missing_keys` stays `false`; the dispatcher validates `type` and
  `command` by hand (a non-request is logged and dropped, an empty `command`
  never reaches a handler).
- Testing is a deadline-driven live session (`tests/dap_test.cpp`), bounded by
  a deadline rather than a message count, since a chatty testbench emits many
  `output` events before its first response. POSIX only.

## Success criteria

- Every declined request declines loudly; none returns `success: true` with an
  empty or invented body (PRINCIPLES.md).
