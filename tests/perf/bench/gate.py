"""The per-change regression gate: the survey restricted to the `gate`-tagged cases.

`perf.py gate` measures them under clotho-run (cold, 5 repeats, every step in a capped
scope) and compares with the baseline recorded on the same runner. `perf.py baseline`
records one (the sign-off step). `perf.py compare` compares any two results files, for
bench-diff.py and cloud/bench-remote.sh.

Policy (unchanged from the hyperfine harness): metric M of a case regressed when
new_min > base_min * (1 + margin), margin = max(2%, 2 * max(spread_base, spread_new)),
spread = median/min - 1 over the repeats, a one-sided noise measure that a single slow
outlier does not inflate. A `sim_ms` regression on any case is a bug; `compile_ms` and
`wall_ms` regressions need manual sign-off (re-run `perf.py baseline`).
"""

import argparse
import json
import statistics
import sys
from pathlib import Path

from . import survey

HERE = Path(__file__).resolve().parent.parent
BASELINE_DIR = HERE / "baseline"
GATE_RECIPE = "clotho-run"
GATE_REPS = 5
MARGIN_FLOOR = 0.02
GATES = (
    ("sim_ms", "bug: fix before merge (or sign off: perf.py baseline)"),
    ("compile_ms", "needs manual sign-off (perf.py baseline)"),
    ("wall_ms", "needs manual sign-off (perf.py baseline)"),
)


def survey_args(args, out_dir, prefix):
    """The survey's namespace for a gate run: tagged cases, clotho-run, cold only."""
    return argparse.Namespace(
        cases=args.cases, tiers=None, tags=None if args.cases else ["gate"],
        recipes=[GATE_RECIPE], reps=args.reps, threads=args.threads, mem_cap=args.mem_cap,
        max_busy_cores=args.max_busy_cores, wait_quiet=args.wait_quiet, check_markers=False,
        scenarios=["cold"], out=args.out, out_dir=out_dir, prefix=prefix, fresh=True)


def measure(args, clotho, out_dir, prefix):
    """Run the gate cases; returns (exit status, results path)."""
    sa = survey_args(args, out_dir, prefix)
    status = survey.run(sa, clotho)
    return status, getattr(sa, "written_path", None)


def samples(entry):
    """{metric: [ms per good repeat]} for one clotho-run entry."""
    out = {m: [] for m, _ in GATES}
    for rep in entry.get("reps", []):
        if rep["status"] != "ok":
            continue
        p = rep["steps"][0].get("phases", {})
        out["sim_ms"].append(p["sim_ms"])
        out["compile_ms"].append(p["frontend_ms"] + p["analysis_ms"] + p["llvm_ms"])
        out["wall_ms"].append(sum(s["wall_s"] for s in rep["steps"]) * 1000.0)
    return out


def spread(xs):
    return statistics.median(xs) / min(xs) - 1.0 if xs and min(xs) > 0 else 0.0


def compare(base_path, new_path):
    """Print the comparison; return the number of regressions."""
    docs = []
    for p in (base_path, new_path):
        if not Path(p).is_file():
            sys.exit(f"compare: missing {p}")
        with open(p) as f:
            d = json.load(f)
        if d.get("schema") != survey.SCHEMA:
            sys.exit(f"compare: {p} has schema {d.get('schema')}, expected {survey.SCHEMA} "
                     "(re-record it with `perf.py baseline`)")
        docs.append(d)
    base, new = docs
    if base["runner"]["id"] != new["runner"]["id"]:
        sys.exit(f"compare: different runners ({base['runner']['id']} vs {new['runner']['id']}); "
                 "numbers are only comparable within one runner id")
    regressions = []
    for name, case in sorted(new["cases"].items()):
        e = case["recipes"].get(GATE_RECIPE)
        b = base["cases"].get(name, {}).get("recipes", {}).get(GATE_RECIPE)
        if e is None:
            continue
        if e["status"] != "ok":
            print(f"{name}: {e['status']}: {e.get('note', '')[:120]}")
            regressions.append((name, e["status"]))
            continue
        if b is None or b["status"] != "ok":
            print(f"{name}: no baseline (new case?): record one with perf.py baseline")
            continue
        print(f"{name} (baseline {b['meta']['tool_version']} {b['meta']['date']}):")
        ns, bs = samples(e), samples(b)
        for key, policy in GATES:
            nm, bm = min(ns[key]), min(bs[key])
            delta = nm / bm - 1.0
            margin = max(MARGIN_FLOOR, 2.0 * max(spread(bs[key]), spread(ns[key])))
            if delta > margin:
                verdict = f"REGRESSION ({policy})"
                regressions.append((name, key))
            elif delta < -margin:
                verdict = "improved"
            else:
                verdict = "ok"
            print(f"  {key:<11} {bm:>10.1f} -> {nm:>10.1f} ms  {delta:+7.2%} "
                  f"(margin {margin:.2%})  {verdict}")
    if regressions:
        print(f"\nFAIL: {len(regressions)}: " + ", ".join(f"{n}/{k}" for n, k in regressions))
    else:
        print("\nOK: no significant regressions")
    return len(regressions)


def cmd_gate(args, clotho):
    status, path = measure(args, clotho, survey.RESULTS_DIR, "gate-")
    if path is None:
        return status or 2
    with open(path) as f:
        runner_id = json.load(f)["runner"]["id"]
    base = BASELINE_DIR / f"{runner_id}.json"
    if not base.is_file():
        print(f"\nno baseline for runner {runner_id}: run `perf.py baseline` to record one")
        return status or 2
    n = compare(base, path)
    return 1 if (n or status) else 0


def cmd_baseline(args, clotho):
    status, path = measure(args, clotho, BASELINE_DIR, "")
    return status
