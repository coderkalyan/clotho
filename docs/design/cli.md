# CLI (`clotho` driver) decisions

Decisions for the driver surface implemented in `src/main.cpp`: six commands over one
option namespace shared with slang. Normative; code that disagrees is drift unless the
decision here changes first. **Not yet** marks decisions the code does not follow.

## Commands

- `clotho <command> [options] <source>... [+plusarg...]`; commands `build`, `run`,
  `lint`, `synth`, `lsp`, `dap`. The command word is required and is `argv[1]`: no
  implicit `run`, because implicit modes are how the old surface drifted. The error
  still guesses: an existing file or `.sv/.v/.svh/.vh` name → `did you mean 'clotho
  run <arg>'?`; else the nearest command within two edits (case-folded, fewer edits
  than the command has letters); else the command list. Only commands this build has
  are candidates. All exit 2.
- The first three nest: `lint` is `build` without an artifact, `run` is `build` plus
  execution, and option sets nest the same way. `build` writes an executable
  (executables.md); `--emit` writes generated code instead. The executable takes
  plusargs and `--stop-time` when it runs; everything else is fixed at `build`.
- `synth` is a peer of `build`, not a stage: it shares the front end, stops before the
  LLVM backend (`clotho_legalize` links no LLVM and no slang), and is the only command
  whose artifact is source. It is unfinished, so Debug-only (CMake `CLOTHO_SYNTH`,
  default on for Debug); a Release build rejects it as an unknown command and
  registers none of its options.
- `lsp` and `dap` are servers, not stages, and take **no arguments** except `--help`,
  `--help-all`, `--version`: an editor supplies the file set, and the adapter's design
  arrives in the launch request's `args` (dap.md). Accepting and ignoring `-D/-y/-f`
  would be the silent acceptance PRINCIPLES.md forbids. They are opt-in like `synth`
  (`CLOTHO_LSP`, `CLOTHO_DAP`) but the *whole* server is conditional: library,
  `clotho_transport`, glaze and test files are not built, linked or registered in
  Release, and the commands appear in no help, "expected ..." list or suggestion. CI
  configures with both on.
- Sources always share one compilation unit (LRM 3.12; `lower/Lower.cpp` forces
  `singleUnit`), so `` `define `` macros and `$unit` declarations span files.

## Options

Valued options take `--name value` or `--name=value`. Scope is `build` (B), `run` (R),
`lint` (L), `synth` (S).

- `--emit <target>` (B): `exe` (default), `llvm` (post-coroutine-pipeline, modules
  linked into one), `llvm-units` (one file per module in the dir `-o` names),
  `llvm-raw` (straight from the backend, `llvm.coro.*` intact), `ir` (Clotho process
  IR). `ir` stops before codegen, so `-O`, `--sanitize`, `--stat`, `--coverage` and
  `--gc-*` have no effect there (the one place a knob is accepted without effect).
- `-o/--output <file>` (B,S): `-` is stdout. Without it `build` writes an executable
  to the cwd named after the first top module (`.exe` on Windows); other targets go
  to stdout. An executable cannot go to stdout.
- `--cpu <name>` (B): processor for `exe`; default a baseline (`x86-64-v2`,
  `apple-m1`, generic Armv8-A), `native`, or any LLVM name; unknown is a usage error;
  refused for text targets.
- `--time` (B,R,L,S): per-phase wall clock to stderr. Labels name what a stage does
  (`read source`, `analyze`, `compile`, `simulate`); `tests/perf/perf.py` scrapes them.
- `-O` (B,R): `default<O3>` plus aggressive machine codegen.
- `--stat <list>` (B,R): `dedup`, `dedup-sets`, `comb-fuse`, `finish`, `parallel`,
  `units`, `unit-code`, `never-x`, `tier-up`, `eager`. A compiler statistic; fires at compile
  time, prints to stderr, changes no code. `parallel` only where a compile pool runs;
  `units` reports instances per specialization and which still do not lower to
  identical unit IR; `never-x` counts the 4-state signals the x/z analysis proves never
  x, never z and both; `tier-up` reports what `--tier-up` swapped, when and in what time;
  `eager` lists the combinational values their readers need only on some paths
  (`eager-values.md`).
- `--sanitize <list>` (B,R): instrumentation reported to stderr, non-fatal, never
  changing computed results: `bounds` (any out-of-range index incl. x/z, empty-queue
  pop), `divzero` (2-state divide/modulo by zero still yields 0 — LRM 11.4.3's x made
  0 by LRM 6.3.1 — and reports where), `xprov` (Debug-only, `CLOTHO_XSAN`).
- `--coverage <file>` (B,R): functional-coverage report (LRM 19); the destination is
  compiled in, so an executable writes to the file `build` was given. The one carve-out
  from the `--stat` rule: coverage is a *design* result, not a compiler statistic.
- `--gc-stress`, `--gc-stats`, `--gc-nursery <bytes>` (default 8388608; `0` refused —
  it means stress), `--gc-heap-max <bytes>` (`0` = no ceiling; exceeding it collects
  everything, then ends with a located fatal; 4 MiB chunks; strings/containers not
  counted), `--gc-full-every <n>` (`0` = runtime decides) (B,R). They change generated
  code, so an executable keeps the setting `build` was given; `lint`/`synth` refuse
  them. The collector is unconditional, so none needs a companion flag.
- `--allow-system <const|full>` (LRM 20.17.1), `--allow-port-coercion` (LRM 23.3.3.1,
  LRM_NOTES.md note 43; only a port connected to a whole same-width net),
  `--loose-timescale` (slang `MissingTimeScale`, LRM 3.14.2.2; un-annotated elements
  take `--timescale` or `1ns/1ns`), `-j/--threads <n>` (slang's; sizes parser *and*
  compile pool) — all of B,R,L,S, refused by default where they relax.
- `--dpi-lib <path>` (B,R; repeatable): `run` links `.o/.a` into the JIT and
  `dlopen`s `.so` (imports only); `build` links into the executable (executables.md);
  refused for any target but `exe`.
- `--path-prefix-map <dir>=<new>` (B,R; repeatable, longest `<dir>` wins, empty `<new>`
  = relative to `<dir>`): rewrites paths in simulation messages (not compile
  diagnostics, not `` `line ``-named files).
- `--stop-time <time>` (R, and executables): integer + unit `fs|ps|ns|us|ms|s`; a
  missing/unknown unit, zero, or > 64 bits of fs is a usage error. `--perf-jitdump`,
  `--loose-stale-ref` (R): a `ref` whose storage was restructured is reported once per
  site and simulation continues, instead of the located fatal (data-model.md).
  `--feedback <file>` (R): count the edges each data-dependent branch takes and write
  them by source location when the run ends (feedback.md). `--feedback-save <file>`
  (R) saves the raw counts; `--feedback-use <file>` (B,R) lays code out from them.
  `--tier-up <steps|stress>` (R): counts as `--feedback` does, and once that many time
  steps have ended recompiles the thunks at O3 from the counts on a thread and
  swaps them in at a step boundary; `stress` swaps at the first and alternates the
  tiers at every later one (TIERING.md, "Swapping code"). `--stability <file>` (R):
  sample instance state at time-step boundaries and write how often each signal
  changed between samples when the run ends (feedback.md, "Value stability");
  `--stability-period <steps>` (R) fixes the interval the samples are drawn around.
- `+<text>` (R): plusarg (LRM 21.6), in order. A `+arg` other than slang's
  `+define+`, `+incdir+`, `+libext+` is a plusarg; `--` ends plusarg interpretation
  (the escape for a `+` command created via `--cmd-rename`).
- synth-only (Debug): `--target sv|2005`, `--hierarchy instances|flat`,
  `--sidecar <path>`, `--no-legalize`, `--full-case`, `--parallel-case` (sv-writer.md).
- `-T, --timing <min|typ|max>` (slang's; B,R,L,S): which member of every
  `min:typ:max` expression the design uses (LRM 11.11), for the whole run; default `typ`.
  The selected member is lowered as an ordinary expression, the others are dropped.
- Slang's `-D -I -y -v -f -F -U -Y --top -G --libmap -L --timescale --std
  --error-limit --color-diagnostics -j` are options this tool *has*, not forwards.
  `-G` on a name no top-level module has is not reported (a typo simulates defaults).
  Default `--std` is IEEE 1800-2023 (slang's is 1800-2017). `-W` and `--diag-json` are
  registered but do nothing: shown only by `--help-all`.

## One parser

- Clotho's options are registered on slang's `Driver` `CommandLine` before
  `addStandardArgs`; one `Registry` records each option's commands and feeds the
  parser, `check_scope` (refuses an option under another command after parsing) and
  per-command `--help`, so help cannot list what a command rejects.
- No passthrough: a mistyped option gets slang's error and "did you mean"; no `--jobs`
  (`-j` sizes parser and compile pool); `lower_driver(std::unique_ptr<Driver>)` takes
  the parsed Driver, `lower_sources` only serves callers with plain argument lists.
  Only the command word and plusargs reach argv before slang.
- `--help` = commands + options every source-reading command takes + common source
  options; `<command> --help` = that command's options; `--help-all` = everything,
  tagged `[build|run]` (no tag = every source-reading command), including slang's and
  Verilog-style `+incdir/+define/+libext`. Developer options (`--stat`, `--gc-*`,
  `--loose-stale-ref`, `--as-written`, `--perf-jitdump`, `--feedback`) use `Registry::add_developer`
  and appear only in `--help-all`. Common source options are read from slang's own
  registration (`kCommonSourceOptions` names them) so they cannot drift. Layout: 100
  columns, spellings ≤ 32 columns, descriptions wrap.
- Diagnostics: one text client for slang's and Clotho's alike (incl.
  `[unsupported-construct]` for a gap, `[disabled-by-default]` for a construct an option
  such as `--allow-system` enables); `--color-diagnostics` forces colour, otherwise colour iff
  stderr is a colour terminal (`NO_COLOR` not consulted); never coloured to editors. A
  failure slang's Driver already printed is not followed by a second
  `bad-command-line` or `no top-level modules found`.

## Errors, not silent no-ops

- An option outside its command's set is a usage error naming the right commands
  (`--perf-jitdump applies to 'run', not 'build'`). A knob that would do nothing is
  the same error: `lint` and `synth` refuse `-O`, `--stat`, `--sanitize`,
  `--coverage`, `--gc-*`.
- `build` of a non-exe target without `-o` when stdout is a terminal is a usage error
  (exit 2, before reading sources) saying to pass `-o <file>` or `-o -`; an explicit
  `-o -` is honoured. Decision inputs: command (`build` only), target, `-o` given,
  `isatty`/`_isatty`; `tests/cli_test.cpp` covers it on a pty. `synth` keeps stdout.

## Exit status and stopping

- 0: success, including `$finish` of any level, `--stop-time`, and a run that reported
  `$error`/`$warning`/failed assertion. 1: compile/emit/link/JIT-setup failure, and for
  `run`/executable a `$fatal` (LRM 20.10); `run_jit`'s negative sentinel maps to 1. 2:
  usage error. 130: SIGINT. 99: `CLOTHO_EXTRA_ASSERTS` builds only — scheduler trace
  check halt (scheduler-trace.md), a Clotho bug, never a design property.
- `--stop-time`: absolute; every event at or before it runs, then the run ends as if
  `$finish` at the end of that time step (`final` blocks run, dump/files flushed,
  `clotho: stopped at --stop-time <time>` on stderr, status 0). A time finer than the
  design precision rounds up and the message shows the rounded time. Zero is refused
  rather than meaning "no limit"; omitting the option is unlimited. Parsed by the
  driver into `SimulationConfig::stop_time_fs`; implemented by the runtime.
- Ctrl-C while simulating stops at the end of the current time step: dump/files
  flushed, `final` blocks do **not** run, `clotho: interrupted at <time>`, status 130.
  During compilation SIGINT keeps its default; a second Ctrl-C before the run has
  stopped ends the process; an initially ignored SIGINT stays ignored.
- Severity tasks print `<LABEL>: <file>:<line>: <scope> at <time>[: <message>]`,
  `<scope>` = what `%m` prints there.
- `--version`: `clotho <release> (<git hash>)`, LLVM, slang, license; release is CMake
  `project(clotho VERSION)` + `CLOTHO_VERSION_SUFFIX` (a SemVer pre-release such as
  `alpha.1`; empty for a final release); hash `unknown` outside git. `lsp`
  `serverInfo.version` and `dap`'s banner report the same string.

## Conventions for new options

- A semantics-identical gate for differential testing is a `SimulationConfig` field,
  not a flag (`--no-<x>` in any doc means that field). A counter/report is a `--stat`
  value, never a flag or env var. An instrumenting runtime check is a `--sanitize`
  value and must leave computed results identical. A semantics-*changing* mode is a
  valued option, never `--no-`.
- Simulation-only options belong to `run` (an error under `build`); a mode compiled
  into the artifact belongs to `build` **and** `run`, tagged `[build|run]`.
- A size is a plain integer number of bytes; the first option needing a `k/m/g` suffix
  adds it to every size option at once.
- Register in `register_options` (what `--help` prints); never a second parser or
  help. A knob slang has is slang's: read `Driver::options`.
- Help text says what an option does for the design, not how Clotho implements it,
  except developer options, which say so and use `add_developer`.
- Removed on purpose and not coming back: `--emit=run|opt|check` (`opt`→`build
  --emit=llvm`, raw dump→`llvm-raw`; the post- vs pre-pipeline meaning change of
  `--emit=llvm` is the one silent behaviour change), `--no-*` gates, `--no-outline`,
  `--no-parallel-compile` (`-j 1` serializes), `--domain-spec`, `build --emit obj`
  (embedding unsupported; the per-module objects stay internal, `emit_objects`),
  `CLOTHO_*_STAT` env vars, `--help-slang`, `--slang-arg`, `--jobs`.

## Not covered

- A per-definition object cache (module-split.md) needs a cache-key design, not a CLI
  change. `--x=`/`--x-init=` (x-semantics.md S3): only spelling is fixed here. No
  `--vcd <file>`: `$dumpfile` covers it, runtime default `dump.vcd` is the LRM's.
