"""`perf.py survey`: run cases under recipes, every tool step in a capped scope.

Statuses per (case, recipe):
  ok                 ran, exit 0, output check passed
  refused            the tool rejected the design (its diagnostic is kept)
  failed             a run step exited non-zero, or the output check failed
  timeout, oom       the step hit its time limit / the scope's memory cap
  n/a                disabled for this case in case.toml (the note says why)
  tool missing       the recipe's tool is not on PATH
  needs larger runner  the case's limits exceed the runner's caps
  unfetched          fetch.sh failed

A case may state `expected = "refused"` for a tool; that refusal is then not a problem.
Anything else besides ok/n/a/tool missing/needs larger runner makes the survey exit 1.
"""

import datetime
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

from .case import CaseError, load_cases, parse_size
from .measure import (Contended, artifact_bytes, parse_phases, text_bytes, wait_quiet)
from .recipes import RECIPES, context, expand
from .sandbox import Limits, SandboxError, run_scoped
from .tools import load_tools_local, on_path, tool_env

HERE = Path(__file__).resolve().parent.parent
RESULTS_DIR = HERE / "results"
WORK_DIR = HERE / "work"
EMPTY_SV = Path(__file__).resolve().parent / "empty.sv"
FETCH_TIMEOUT_S = 3600
SCHEMA = 2
DEFAULT_RECIPES = ("clotho-run", "clotho-build")
DEFAULT_REPS = 3
GATE_REPS = 5
SKIPS = ("n/a", "tool missing", "needs larger runner")
DIAG_LINES = 3
DIAG_CHARS = 300


def fail(msg):
    print(f"perf.py survey: {msg}", file=sys.stderr)
    sys.exit(2)


# --- runner identity ---------------------------------------------------------------

def _first_line(argv, env=None):
    try:
        r = subprocess.run(argv, capture_output=True, text=True, env=env, timeout=30)
    except (OSError, subprocess.TimeoutExpired):
        return None
    lines = (r.stdout or r.stderr).strip().splitlines()
    return lines[0].strip() if lines else None


def runner_info(threads, mem_cap, clotho, tools_local):
    """Identity of the machine + caps + baseline tool versions.

    Clotho's own version is deliberately not part of the id: it is the thing under
    test and changes every commit. It is recorded per result instead.
    """
    cpu = ""
    with open("/proc/cpuinfo") as f:
        for line in f:
            if line.startswith("model name"):
                cpu = line.split(":", 1)[1].strip()
                break
    versions = {}
    for r in RECIPES.values():
        if r.config_key == "clotho" or r.config_key in versions:
            continue
        env = tool_env(r.config_key, tools_local)
        if on_path(r.bins, env):
            versions[r.config_key] = _first_line(list(r.version_argv), env)
    info = {"host": platform.node(), "cpu": cpu, "cpus": os.cpu_count(), "threads": threads,
            "mem_cap": mem_cap, "tools": versions,
            "clotho": _first_line([str(clotho), "--version"])}
    key = json.dumps([info["host"], cpu, threads, mem_cap, versions], sort_keys=True)
    info["id"] = f"{info['host']}-t{threads}-{hashlib.sha256(key.encode()).hexdigest()[:8]}"
    return info


# --- classification ----------------------------------------------------------------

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


def run_steps(case, recipe, cfg, ctx, threads, env):
    """One cold execution of the recipe's steps. Returns the rep record."""
    limits = Limits(case.memory, threads, cfg["timeout_s"])
    rep = {"status": "ok", "note": "", "steps": [], "check_match": None}
    for step in recipe.steps:
        step_env = {**(env or os.environ), **step.env} if step.env else env
        res = run_scoped(expand(step.argv, ctx), case.dir, limits, step_env)
        rep["steps"].append(step_record(step, res))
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
        elif step.checked and case.check_regex:
            m = re.search(case.check_regex, res.stdout)
            if m:
                rep["check_match"] = m.group(0)
            else:
                rep.update(status="failed", note=f"{step.name}: output does not match "
                           f"/{case.check_regex}/: ...{res.stdout.strip()[-200:]}")
        if rep["status"] != "ok":
            break
    return rep


def static_sizes(recipe, ctx, empty_text):
    """Deterministic sizes of what the recipe built (measured on the first good rep)."""
    out = {}
    if recipe.exe:
        exe = expand((recipe.exe,), ctx)[0]
        out["exe_bytes"] = os.path.getsize(exe)
        out["text_bytes"] = text_bytes(exe)
        if recipe.config_key == "clotho" and empty_text is not None and out["text_bytes"] is not None:
            out["emitted_code_bytes"] = out["text_bytes"] - empty_text
    if recipe.artifact:
        out["artifact_bytes"] = artifact_bytes(expand(recipe.artifact, ctx))
    return out


def summarize(reps):
    """Minimum across good reps for time, maximum for memory."""
    ok = [r for r in reps if r["status"] == "ok"]
    if not ok:
        return None
    steps = {}
    for i, first in enumerate(ok[0]["steps"]):
        samples = [r["steps"][i] for r in ok]
        s = {"wall_s": min(x["wall_s"] for x in samples),
             "cpu_s": min(x["cpu_s"] for x in samples),
             "max_rss_kb": max(x["max_rss_kb"] for x in samples),
             "cgroup_peak_bytes": max(x["cgroup_peak_bytes"] for x in samples)}
        if "phases" in first:
            keys = set().union(*(x["phases"] for x in samples))
            s["phases"] = {k: min(x["phases"][k] for x in samples if k in x["phases"]) for k in keys}
        steps[first["name"]] = s
    return {"wall_s": min(sum(s["wall_s"] for s in r["steps"]) for r in ok),
            "cpu_s": min(sum(s["cpu_s"] for s in r["steps"]) for r in ok),
            "steps": steps}


# --- driver ------------------------------------------------------------------------

def ensure_sources(case, threads):
    """Run the case's fetch script when its probe file is missing. Returns a note on failure."""
    f = case.fetch
    if not f or (case.dir / f["probe"]).exists():
        return None
    print(f"[{case.name}] fetching sources ({f['script']})", flush=True)
    res = run_scoped(["sh", f["script"]], case.dir, Limits(case.memory, threads, FETCH_TIMEOUT_S))
    if res.rc != 0:
        return f"fetch rc={res.rc}: {diagnostic(res.stderr)}"
    return None


def build_empty(clotho, threads, mem_cap):
    """.text bytes of a clotho executable for an empty design: the linked runtime."""
    work = WORK_DIR / "_empty"
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    exe = work / "sim"
    res = run_scoped([str(clotho), "build", "-j", str(threads), "-o", str(exe), str(EMPTY_SV)],
                     HERE, Limits(mem_cap, threads, 300))
    if res.rc != 0:
        fail(f"cannot build the empty design: {diagnostic(res.stderr)}")
    return text_bytes(exe)


def survey_recipe(case, recipe, args, clotho, runner, tools_local, empty_text):
    """Entry for one (case, recipe)."""
    cfg = case.tool_cfg(recipe)
    if not cfg["enabled"]:
        return {"status": "n/a", "note": cfg["note"] or "disabled in case.toml"}
    env = tool_env(recipe.config_key, tools_local)
    if recipe.config_key != "clotho" and not on_path(recipe.bins, env):
        return {"status": "tool missing", "note": f"{', '.join(recipe.bins)} not on PATH"}
    if case.memory_bytes > parse_size(args.mem_cap) or case.threads > args.threads:
        return {"status": "needs larger runner",
                "note": f"needs {case.memory}/{case.threads} threads; runner has "
                        f"{args.mem_cap}/{args.threads}"}

    load = wait_quiet(args.max_busy_cores)
    work = WORK_DIR / case.name / recipe.id
    ctx = context(case, recipe, cfg, clotho, work, args.threads)
    reps_wanted = args.reps or (GATE_REPS if "gate" in case.tags else DEFAULT_REPS)
    reps, static = [], {}
    for _ in range(reps_wanted):
        shutil.rmtree(work, ignore_errors=True)  # cold: no state from an earlier rep
        work.mkdir(parents=True)
        rep = run_steps(case, recipe, cfg, ctx, args.threads, env)
        reps.append(rep)
        if rep["status"] != "ok":
            break  # a broken run is never repeated, let alone timed
        if not static:
            static = static_sizes(recipe, ctx, empty_text)
    shutil.rmtree(work, ignore_errors=True)

    status, note = reps[-1]["status"], reps[-1]["note"]
    entry = {"status": status, "note": note, "expected": cfg["expected"],
             "meta": {"date": datetime.date.today().isoformat(), "load": load,
                      "tool_version": runner["clotho"] if recipe.config_key == "clotho"
                      else runner["tools"].get(recipe.config_key)},
             "reps": reps, "min": summarize(reps), "static": static,
             "check_match": reps[-1]["check_match"]}
    refused_ok = cfg["expected"] == "refused"
    entry["unexpected"] = ((status == "refused") != refused_ok) or status not in ("ok", "refused")
    return entry


def describe(name, recipe_id, e):
    if e["status"] == "ok":
        m = e["min"]
        steps = "  ".join(f"{k} {v['wall_s']:.2f}s" for k, v in m["steps"].items())
        rss = max(v["max_rss_kb"] for v in m["steps"].values()) / 1024
        extra = e["static"].get("emitted_code_bytes")
        code = f"  code {extra / 1024:.0f} KiB" if extra is not None else ""
        body = f"wall {m['wall_s']:.2f}s cpu {m['cpu_s']:.2f}s  [{steps}]  rss {rss:.0f} MiB{code}"
    else:
        body = f"{e['status']}" + (f": {e['note']}" if e.get("note") else "")
    flag = "  UNEXPECTED" if e.get("unexpected") else ""
    print(f"[{name}/{recipe_id}] {body}{flag}", flush=True)


def write_doc(path, doc):
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".tmp")
    with open(tmp, "w") as f:
        json.dump(doc, f, indent=1)
        f.write("\n")
    os.replace(tmp, path)


def run(args, clotho):
    """Entry point from perf.py. Returns the process exit status."""
    try:
        cases = load_cases(HERE / "cases", args.cases, set(args.tiers or ()), set(args.tags or ()))
    except CaseError as e:
        fail(str(e))
    if not cases:
        fail("no cases selected")
    ids = list(RECIPES) if args.recipes == ["all"] else args.recipes
    bad = [r for r in ids if r not in RECIPES]
    if bad:
        fail(f"unknown recipe(s): {', '.join(bad)}; known: {', '.join(RECIPES)}")
    recipes = [RECIPES[r] for r in ids]
    tools_local = load_tools_local()
    runner = runner_info(args.threads, args.mem_cap, clotho, tools_local)
    out = Path(args.out) if args.out else RESULTS_DIR / f"{runner['id']}.json"

    doc = {"schema": SCHEMA, "runner": runner, "cases": {}}
    if out.is_file():  # merge: a partial run keeps other cases' numbers
        with open(out) as f:
            old = json.load(f)
        if old.get("schema") == SCHEMA and old["runner"]["id"] == runner["id"]:
            doc = old
            doc["runner"] = runner
    print(f"runner {runner['id']}: {args.threads} threads, {args.mem_cap} cap, "
          f"{len(cases)} case(s) x {', '.join(ids)}", flush=True)

    empty_text = None
    if any(r.config_key == "clotho" and r.exe for r in recipes):
        empty_text = build_empty(clotho, args.threads, args.mem_cap)
        doc["runner"]["empty_text_bytes"] = empty_text

    unexpected = []
    try:
        for case in cases:
            slot = doc["cases"].setdefault(case.name, {})
            slot.update(tier=case.tier, tags=case.tags, variant_of=case.variant_of)
            recs = slot.setdefault("recipes", {})
            note = ensure_sources(case, args.threads)
            for recipe in recipes:
                if note:
                    entry = {"status": "unfetched", "note": note, "unexpected": True}
                else:
                    entry = survey_recipe(case, recipe, args, clotho, runner, tools_local, empty_text)
                recs[recipe.id] = entry
                describe(case.name, recipe.id, entry)
                if entry.get("unexpected"):
                    unexpected.append(f"{case.name}/{recipe.id}: {entry['status']}")
            matches = {r: e["check_match"] for r, e in recs.items()
                       if e.get("status") == "ok" and e.get("check_match") is not None}
            slot["output_mismatch"] = len(set(matches.values())) > 1
            if slot["output_mismatch"]:
                unexpected.append(f"{case.name}: tools disagree on checked output {matches}")
            write_doc(out, doc)
    except Contended as e:
        write_doc(out, doc)
        fail(str(e))
    except SandboxError as e:
        write_doc(out, doc)
        fail(str(e))
    except KeyboardInterrupt:
        write_doc(out, doc)
        print("interrupted; partial results written", file=sys.stderr)
        return 130
    print(f"wrote {out}")
    if unexpected:
        print(f"\n{len(unexpected)} unexpected result(s):", file=sys.stderr)
        for u in unexpected:
            print(f"  {u}", file=sys.stderr)
        return 1
    return 0
