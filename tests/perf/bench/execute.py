"""Run a recipe's steps once and classify the outcome.

Shared by every scenario (scenarios.py). A rep is a dict:
  status, note       ok | refused | failed | timeout | oom, and why
  steps              one record per step run (wall, CPU, memory, --time phases)
  check_match        the text the case's stdout check matched
  stdout             stdout of the last checked step (transient; never stored)
  marks              {k: seconds from the first step's start to BENCH_MARK k}
  run_marks          {k: seconds from the producing step's own start}
"""

import os
import re

from .measure import parse_phases
from .recipes import expand
from .sandbox import Limits, run_scoped

DIAG_LINES = 3
DIAG_CHARS = 300


def diagnostic(stderr):
    """First error lines of a tool's stderr (else its last lines), for the report."""
    lines = [l.strip() for l in stderr.splitlines() if l.strip()]
    errs = [l for l in lines if re.search(r"\berror\b|%Error|\bfatal\b", l, re.I)]
    picked = (errs or lines[-DIAG_LINES:])[:DIAG_LINES]
    return " | ".join(l[:DIAG_CHARS] for l in picked)


def is_compile_refusal(res):
    """For a one-process `clotho run`: did it fail before simulating?"""
    return not re.search(r"^  simulate\s", res.stderr, re.M)


def step_record(step, res):
    rec = {"name": step.name, "rc": res.rc, "wall_s": res.wall_s, "cpu_s": res.cpu_s,
           "cpu_user_s": res.cpu_user_s, "cpu_sys_s": res.cpu_sys_s,
           "max_rss_kb": res.max_rss_kb, "cgroup_peak_bytes": res.cgroup_peak_bytes}
    if step.phases:
        rec["phases"] = parse_phases(res.stderr)
    return rec


def exec_steps(case, cfg, ctx, threads, env, steps, cwd, plusargs=(), check=True):
    """Run steps in order in cwd, with plusargs on the steps that take them.

    check=False skips the stdout regex (a run stopped early cannot print its checked
    line) but still requires exit status 0.
    """
    limits = Limits(case.memory, threads, cfg["timeout_s"])
    ctx = {**ctx, "plusargs": list(plusargs)}
    rep = {"status": "ok", "note": "", "steps": [], "check_match": None, "stdout": "",
           "marks": {}, "run_marks": {}}
    offset = 0.0
    for step in steps:
        step_env = {**(env or os.environ), **{k: v.format(**ctx) for k, v in step.env.items()}} if step.env else env
        res = run_scoped(expand(step.argv, ctx), cwd, limits, step_env)
        rep["steps"].append(step_record(step, res))
        for k, t in res.marks:
            if case.milestones is None or k in case.milestones["k"]:
                rep["marks"].setdefault(k, offset + t)
                rep["run_marks"].setdefault(k, t)
        offset += res.wall_s
        if step.checked:
            rep["stdout"] = res.stdout
        if res.timed_out:
            rep.update(status="timeout", note=f"{step.name}: over {cfg['timeout_s']}s")
        elif res.oom_kills:
            rep.update(status="oom", note=f"{step.name}: killed at MemoryMax={case.memory}")
        elif res.error:
            rep.update(status="failed", note=f"{step.name}: {res.error}")
        elif res.rc != 0:
            refused = step.role == "build" or (step.role == "both" and is_compile_refusal(res))
            rep.update(status="refused" if refused else "failed",
                       note=f"{step.name}: rc={res.rc}: {diagnostic(res.stderr)}")
        elif step.checked and check and case.check_regex:
            m = re.search(case.check_regex, res.stdout)
            if m:
                rep["check_match"] = m.group(0)
            else:
                rep.update(status="failed", note=f"{step.name}: output does not match "
                           f"/{case.check_regex}/: ...{res.stdout.strip()[-200:]}")
        if rep["status"] != "ok":
            break
    return rep


def missing_marks(case, rep):
    """Milestones the run should have printed but did not."""
    if case.milestones is None:
        return []
    return [k for k in case.milestones["k"] if k not in rep["marks"]]


def rerun_steps(recipe):
    """What a second run of an already built design executes: everything after the build.

    A JIT recipe has no build step, so it reruns whole; that is the point of comparing.
    """
    return [s for s in recipe.steps if s.role != "build"]


_NONDETERMINISTIC = re.compile(r"walltime|^- Verilator: cpu|^- .*speed")


def stable_output(stdout):
    """stdout without the lines a simulator prints about its own speed."""
    return "\n".join(l for l in stdout.splitlines() if not _NONDETERMINISTIC.search(l))
