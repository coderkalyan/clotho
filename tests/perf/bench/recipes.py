"""Tool recipes: (tool, scenario step) -> command line.

Adding a tool, or a new Clotho mode, adds a row here; the driver has no per-tool logic.

A step's argv is a template. A token that is exactly `{name}` and whose value is a list
splices the list in; any other token is `str.format`ted with the context:

  clotho    path of the clotho binary         work     per (case, recipe) work dir
  top       case top module                   threads  runner thread count
  files     the tool's source list            args     the tool's extra arguments
  inc_I     ["-I<dir>", ...] (verilator)      inc_dash_I  ["-I", "<dir>", ...] (iverilog)
  defs      ["-DBENCH_MARKS"] or []           plusargs  the +args a run step passes the design

The values of a step's `env` are formatted with the same context.

Step roles: "build" steps produce an artifact, so a non-zero exit is a refusal of the
design; a "run" step's non-zero exit is a failed run; "both" (JIT `clotho run`) cannot
tell the two apart from the exit status and is classified from its diagnostics.
"""

import re
from dataclasses import dataclass, field
from pathlib import Path

MARKER_SV = Path(__file__).resolve().parent / "bench_marker.sv"


@dataclass(frozen=True)
class Step:
    name: str
    role: str                       # "build" | "run" | "both"
    argv: tuple
    env: dict = field(default_factory=dict)
    phases: bool = False            # stderr carries clotho's --time block
    checked: bool = False           # stdout is matched against the case's check regex


@dataclass(frozen=True)
class Recipe:
    id: str
    config_key: str                 # table in case.toml: "clotho" or [oracles.<key>]
    bins: tuple                     # executables that must resolve
    version_argv: tuple             # to record the tool version
    steps: tuple
    exe: str | None = None          # emitted executable (template), for size capture
    artifact: tuple = ()            # files a run needs besides the sources' data (templates)


# Verilator would pick ccache up on its own; an empty OBJCACHE keeps every run a real
# compile.
VERILATOR_ENV = {"OBJCACHE": ""}


# Compiled code is kept in the work directory, so a cold run finds none and a repeated one does.
CLOTHO_ENV = {"CLOTHO_CACHE_DIR": "{work}/cache"}


def _verilator(rid, extra):
    return Recipe(
        id=rid, config_key="verilator", bins=("verilator",),
        version_argv=("verilator", "--version"),
        steps=(
            Step("build", "build",
                 ("verilator", "--binary", "--timing", "-Wno-fatal", "-j", "{threads}",
                  "{inc_I}", "{defs}", "--top-module", "{top}", "--Mdir", "{work}/obj",
                  "-o", "sim", *extra, "{args}", "{files}"), env=VERILATOR_ENV),
            Step("run", "run", ("{work}/obj/sim", "{plusargs}"), checked=True)),
        exe="{work}/obj/sim", artifact=("{work}/obj/sim",))


RECIPES = {r.id: r for r in (
    Recipe(
        id="clotho-run", config_key="clotho", bins=(),
        version_argv=("{clotho}", "--version"),
        steps=(Step("run", "both",
                    ("{clotho}", "run", "--time", "-j", "{threads}", "{args}", "{defs}",
                     "{files}", "{plusargs}"),
                    env=CLOTHO_ENV, phases=True, checked=True),)),
    Recipe(
        id="clotho-build", config_key="clotho", bins=(),
        version_argv=("{clotho}", "--version"),
        steps=(
            Step("build", "build",
                 ("{clotho}", "build", "--time", "-j", "{threads}", "{args}", "{defs}",
                  "-o", "{work}/sim", "{files}"), env=CLOTHO_ENV, phases=True),
            Step("run", "run", ("{work}/sim", "{plusargs}"), checked=True)),
        exe="{work}/sim", artifact=("{work}/sim",)),
    _verilator("verilator", ()),
    # Verilator's -O3 (its own slow optimizations) plus the C++ compiler's -O3.
    _verilator("verilator-O3", ("-O3", "-CFLAGS", "-O3")),
    Recipe(
        id="icarus", config_key="iverilog", bins=("iverilog", "vvp"),
        version_argv=("iverilog", "-V"),
        steps=(
            Step("build", "build",
                 ("iverilog", "-g2012", "{inc_dash_I}", "{defs}", "{args}", "-o",
                  "{work}/iv.out", "{files}")),
            Step("run", "run", ("vvp", "{work}/iv.out", "{plusargs}"), checked=True)),
        artifact=("{work}/iv.out",)),
)}


def expand(argv, ctx):
    out = []
    for tok in argv:
        m = re.fullmatch(r"\{(\w+)\}", tok)
        if m and isinstance(ctx[m.group(1)], list):
            out.extend(ctx[m.group(1)])
        else:
            out.append(tok.format(**ctx))
    return out


def context(case, recipe, cfg, clotho, work, threads):
    """Template values for one (case, recipe).

    A case that declares [milestones] gets bench_marker.sv appended to its sources (last,
    so a `timescale set by an earlier file applies to it) and -DBENCH_MARKS, which the
    testbench's own `ifdef BENCH_MARKS instantiates the marker under.
    """
    incs = list(case.incdirs) if recipe.config_key != "clotho" else []
    files = list(cfg["files"] if "files" in cfg else case.clotho["files"])
    marks = case.milestones is not None
    return {
        "clotho": str(clotho), "work": str(work), "top": case.top or "", "threads": str(threads),
        "files": files + [str(MARKER_SV)] if marks else files,
        "args": list(cfg.get("args", [])),
        "defs": ["-DBENCH_MARKS"] if marks else [],
        "plusargs": [],
        "inc_I": [f"-I{d}" for d in incs],
        "inc_dash_I": [x for d in incs for x in ("-I", d)],
    }
