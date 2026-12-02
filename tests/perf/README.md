# Performance benchmark suite

Shows where Clotho's end-to-end time goes, per workload class, so performance work can
be ranked, and gates every change against a small tagged subset. Verilator (default and
`-O3`) and Icarus run the same cases as reference points, never as the target.
Requires Python 3.11+ and a Linux user systemd (`systemd-run --user`).

Numbers are only comparable on one machine. Results live in gitignored files keyed by a
runner id (host, CPU, thread count, memory cap, baseline tool versions); nothing
measured is written into the repository.

## Usage

```sh
tests/perf/perf.py gate                    # measure the `gate` cases, compare with this runner's baseline
tests/perf/perf.py baseline                # re-measure and record the baseline (the sign-off)
tests/perf/perf.py compare --baseline A.json --results B.json
tests/perf/perf.py survey --recipes clotho-run clotho-build verilator icarus [--cases N...] [--tiers N...]
tests/perf/perf.py report                  # tables, ranking and curves from the newest results file
python3 -m bench.measure                   # (from tests/perf) is another session measuring right now?
```

`--clotho BIN` measures a prebuilt binary; `--no-build` reuses `build-perf/clotho`.
`survey` takes `--reps N`, `--scenarios cold repeat edit long`, `--check-markers`,
`--threads N` (one thread count for every tool; default 4), `--mem-cap` (runner cap per
run; default 8G) and `--out`. `bench-diff.py` and `cloud/bench-remote.sh` run the gate
cases under two binaries and compare.

## Methodology

- **Sandbox.** Every tool step runs in `systemd-run --user --scope` with `MemoryMax`
  (the case's `limits.memory`), `MemorySwapMax=0`, `CPUQuota` (threads x 100%),
  `TasksMax`, `nice -n 19` and a timeout. If a scope cannot be made, the survey stops;
  it never runs unsandboxed. Peak memory is the largest process (`wait4`) and the
  scope's cgroup peak; CPU time is the cgroup's user + system delta.
- **Contention.** Before each recipe the survey waits until no other process looks like
  a measurement (hyperfine, valgrind/callgrind, `perf stat|record`, the other harnesses,
  taskset-pinned jobs) and fewer than `--max-busy-cores` cores are busy, and refuses
  after `--wait-quiet` seconds. Another session's measurement has priority over ours.
- **Estimator.** The minimum over the repeats (3 for survey cases, 5 for `gate` cases):
  run-time noise is one-sided, so the minimum estimates the cost best.
- **No model.** The suite does not fit `compile + cycles x rate`: tier-up and caching
  would make compile overlap simulation and make a later run depend on an earlier one.
  Only black-box observables are compared across tools.
- **Progress curve.** A testbench instantiates `bench/bench_marker.sv` under
  `` `ifdef BENCH_MARKS `` (the survey defines it for a case with `[milestones]` and
  appends the file). It prints a flushed `BENCH_MARK <k>` at every power of ten of its
  unit: rising clock edges, or with `ANY_CHANGE` every flip of a tick signal, one per
  transaction. The harness timestamps each line as it arrives, so one run gives the
  whole curve (seconds from process start to milestone k, build steps included).
  `--check-markers` stops separate runs at each milestone (`+BENCH_STOP=k`) and compares
  them with the marker timestamps (tolerance max(5%, 50 ms)); a repeated disagreement
  means the marker path cannot be trusted for that case.
- **Scenarios.** Each is a literal command sequence per recipe; state a tool keeps on
  disk lives in a work directory wiped before every repeat.
  - *cold*: clean state, one run to completion; yields the curve.
  - *repeat*: the same sources run 4 times with different plusargs; run 1 builds, runs
    2 to 4 reuse whatever the tool kept. Reported: run 1, minimum of runs 2 to 4.
  - *edit*: cold run, then the case's `rtl` or `tb` patch (in a hard-linked copy of the
    case), then a rerun to the first milestone. The edit must change the output (so no
    tool can skip it) and the edited design must still pass the case's check.
  - *long*: derived, the time between the last two milestones.
- **Sanity gate.** Every run needs exit status 0 and the output regex; a failing repeat
  is never repeated, let alone timed. Where two tools both run a case their checked
  output must agree.
- **Attribution (Clotho only, never compared across tools).** The four `--time` phases
  (read source, analyze, compile, simulate); emitted code size (the text section of the
  `clotho build` executable less that of an empty design, the linked runtime). Build
  artifact size is compared across tools: the executable plus any non-system shared
  libraries it loads.
- **Statuses.** `ok`, `refused` (the tool rejected the design; its diagnostic is
  kept), `failed`, `timeout`, `oom`, `n/a`, `tool missing`, `needs larger runner`,
  `unfetched`. A case a tool refuses stays in the suite, reported with the reason;
  sources are never patched to make them run. A case states an expected refusal with
  `expected = "refused"`; any other non-ok result makes the survey exit 1.

## Regression policy (`gate`, `compare`)

The gate measures the `gate`-tagged cases under clotho-run (cold, 5 repeats). Metric
`M` of a case regressed when `new_min > base_min * (1 + margin)` with
`margin = max(2%, 2 * max(spread_base, spread_new))` and `spread = median/min - 1` over
the repeats, a one-sided noise measure a single slow outlier does not inflate.

- **`sim_ms` regression on any case is a bug.** Fix before merging.
- **`compile_ms` / `wall_ms` regressions need manual sign-off.** Sign-off is running
  `perf.py baseline` after reviewing the regression.

Baselines and gates only compare within one runner id. `compare` exits 1 on a
regression, so a CI job is `perf.py gate` on a pinned runner that keeps its own baseline.

## Report

`perf.py report` writes `report.md` and `curves/<case>.svg` next to the results file:
per tier, Clotho's cold time split by phase with baselines as reference columns;
Clotho's own cost ranked per scenario, in absolute terms and per unit of work (compile
per source line, simulation rate per milestone unit), with figures far from the rest
flagged; clotho-run against clotho-build parity; each case's curves with the points
where a baseline's curve crosses Clotho's; and every refused or over-cap case with its
reason. There is no cross-tier score.

## Cases

A case is a directory under `cases/` with a `case.toml` (validated at load; unknown
keys are errors). Commands run with the case directory as cwd.

```toml
name = "picorv32"
tier = 2                         # 1..11, see the tier table in notes/benchmark-suite-plan.md
tags = ["gate"]                  # `gate` = the per-change subset
variant_of = "picorv32"          # optional: reports pair variants with their parent
top = "testbench"
incdirs = []                     # include dirs for the baseline tools

[fetch]                          # optional: sources fetched or generated on demand
script = "fetch.sh"              # pinned shallow clone / generator; run when `probe` is missing
probe = "src/picorv32.v"

[clotho]
files = ["src/picorv32.v", "testbench.v"]
args = []                        # extra clotho flags
expected = "ok"                  # or "refused" (with a `note`)

[check]
stdout_regex = "TIMEOUT"         # pins a value derived from an independent reference

[limits]                         # defaults: memory 8G, timeout_s 900, threads 1
memory = "4G"

[milestones]
unit = "cycles"                  # or transactions, iterations, ...
k = [1000, 10000, 100000]        # powers of ten, below the testbench's natural end

[scenarios]
enabled = ["cold", "repeat", "edit", "long"]

[edits.rtl]                      # unified diff (-p1) against the case directory
patch = "edits/rtl.patch"        # kinds: rtl (a leaf module), tb

[oracles.verilator]              # per-tool: enabled, files, args, expected, note
args = ["-UVERILATOR"]
```

Fetched third-party sources are pinned by full SHA and never committed. Expected output
comes from the LRM or the design's own definition (a reference model written before
any simulator ran, or the firmware's own source), never from a simulator's output
(`docs/VERIFICATION.md`).

A tool installed outside the system PATH is located via `tools.local.json` (gitignored;
copy `tools.local.json.example`), a `{tool: bindir}` map.

## Recipes

A recipe maps a tool and a scenario step to commands (`bench/recipes.py`); adding a tool
or a Clotho mode adds a row, not harness logic: `clotho-run`, `clotho-build`,
`verilator`, `verilator-O3`, `icarus`.
