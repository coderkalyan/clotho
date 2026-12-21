# Differential corpus

Whole designs simulated by Clotho and checked against Icarus Verilog's results, on
every platform CI builds (docs/VERIFICATION.md, "Oracles"). Icarus's results are
committed beside each design, so a test never runs Icarus; `regenerate.py` writes
them.

## A case

A directory holding the design, a `case.toml`, and `expected/`:

```toml
description = "what the design exercises"
files = ["counter.sv"]        # sources, relative to this directory (not the copy run)
top = ["tb"]                  # top-level modules; omitted: the tools' own choice
include_dirs = ["include"]    # -I
defines = ["WIDTH=8"]         # -D, NAME or NAME=VALUE
plusargs = ["+seed=3"]        # passed to the running design
clotho_args = ["--allow-port-coercion"]  # options only clotho takes
fetch = "fetch.sh"            # fetches sources not kept in the repository
probe = "src/core.v"          # a file fetch writes; missing means not fetched yet

[vcd]
file = "counter.vcd"          # the dump the design writes ($dumpfile), compared too
# A signal only one simulator dumps fails the case unless listed, with why:
unmatched = { "tb.dut.mem" = "Icarus does not dump memories" }
# Signals whose values an order the LRM leaves open decides (4.7) are not compared:
scheduling_dependent = { "tb.f.x" = "f's static argument: f is called from two processes" }
```

Only `files` is required. A key the runner does not know is an error, so a typo
cannot silently drop a setting.

The design ends itself (`$finish`, or running out of events). A committed VCD stays
under about 1 MB, so a long-running design gets a window (`CORPUS_CYCLES` in the
cores' testbenches) that fits. It runs in a copy of
the case directory, so it may read files there and write files of its own.

`expected/` holds what Icarus did: `stdout`, `status` (the exit status) and the VCD
file, without its `$date` and `$version`. Icarus's own messages are removed from its
stdout first: the VCD-opened notice, the `$finish called at` line, and severity-task
reports (`$error` and friends), whose format the LRM leaves to the tool (20.10) and
which Clotho writes to stderr.

Waveforms are compared as `tests/Vcd.h` describes: each signal's value at the end of
each time step, in absolute time, with shortened vectors widened (21.7.2.2) and
parameters left out.

Where Clotho and Icarus legitimately differ, the case says so: `vcd.unmatched` for a
signal only one of them dumps, `vcd.scheduling_dependent` for a signal whose values
an order the LRM leaves open (4.7) decides. A race in the design's own stimulus is
taken out of the design instead (see `picorv32/testbench.v`), as is a name each tool
picks for itself, such as the dump scope of a `for (int i ...)` loop's implicit block. Each entry needs the
maintainer's approval, as a refusal does.

## Running

Each case is a ctest entry: `corpus/<case>` for this directory, `corpus/<root>/<case>`
for another root. A plain `clotho_test` runs them all in its `corpus` test case;
`CLOTHO_CORPUS_CASE=<dir>` limits that to one. Every case runs under `clotho run` and
as a `clotho build` executable, and both must match `expected/`.

Corpus roots are this directory and each directory in the CMake list
`CLOTHO_CORPUS_DIRS`, which hold cases in the same format.

A case whose fetched sources are missing is skipped with a note; with
`CLOTHO_CORPUS_REQUIRE_SOURCES=1`, as in CI, it fails instead.
`tests/corpus/fetch.py tests/corpus` runs every case's fetch script whose sources are
missing.

## Expected outputs

```sh
tests/corpus/regenerate.py tests/corpus/counter      # one case
tests/corpus/regenerate.py tests/corpus              # every case under a root
tests/corpus/regenerate.py --check tests/corpus      # compare, change nothing
```

It needs Icarus Verilog of the version it names (`ICARUS_VERSION`) on PATH, and
refuses any other: a different Icarus may print differently. CI's `corpus expected
outputs` job builds that version, runs `--check` over this directory, and uploads
what Icarus produced as the `corpus-expected` artifact, so a new case's expected
outputs can be taken from there without a local Icarus.
