#!/usr/bin/env python3
"""Clotho performance benchmark harness.

Subcommands:
  gate      measure the `gate`-tagged cases and compare with this runner's baseline
  baseline  measure them and record the result as this runner's baseline (the sign-off)
  compare   compare two results files (exit 1 on a significant regression)
  survey    measure any cases under any recipes, scenarios included -> results/<runner>.json
  report    render the survey report (tables, ranking, curves) from a results file

Every tool step runs in a capped systemd scope; see README.md.
"""

import argparse
import os
import subprocess
import sys
from pathlib import Path

from bench import gate as bench_gate
from bench import report as bench_report
from bench import survey as bench_survey

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
BUILD_DIR = REPO / "build-perf"


def fail(msg):
    print(f"perf.py: {msg}", file=sys.stderr)
    sys.exit(2)


def ensure_build(args):
    if args.clotho:
        # A prebuilt binary (bench-diff.py, cloud/bench-remote.sh); never rebuilt.
        clotho = Path(args.clotho).resolve()
        if not clotho.is_file() or not os.access(clotho, os.X_OK):
            fail(f"--clotho {clotho} is not an executable file")
        return clotho
    clotho = BUILD_DIR / "clotho"
    if args.no_build:
        if not clotho.is_file():
            fail(f"--no-build but {clotho} does not exist")
        return clotho
    cache = BUILD_DIR / "CMakeCache.txt"
    if not cache.is_file() or "CMAKE_BUILD_TYPE:STRING=Release" not in cache.read_text():
        print(f"configuring {BUILD_DIR} (Release)")
        subprocess.run(
            ["cmake", "-S", str(REPO), "-B", str(BUILD_DIR), "-G", "Ninja",
             "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF"],
            check=True)
    subprocess.run(["ninja", "-C", str(BUILD_DIR), "clotho"], check=True)
    return clotho


def add_binary(sp):
    g = sp.add_mutually_exclusive_group()
    g.add_argument("--no-build", action="store_true",
                   help=f"use the existing {BUILD_DIR.name}/clotho without rebuilding")
    g.add_argument("--clotho", metavar="BIN",
                   help=f"measure this binary instead of building {BUILD_DIR.name}/clotho")


def add_runner(sp):
    sp.add_argument("--threads", type=int, default=4, help="threads for every tool (default %(default)s)")
    sp.add_argument("--mem-cap", default="8G", help="runner memory cap per run (default %(default)s)")
    sp.add_argument("--max-busy-cores", type=float, default=3.0,
                    help="refuse to run while other work keeps more cores busy (default %(default)s)")
    sp.add_argument("--wait-quiet", type=float, default=120.0, metavar="S",
                    help="how long to wait for the machine to quiet down, and for another "
                         "session's measurement to finish, before refusing (default %(default)s)")


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)

    for name, text in (("gate", "measure the gate cases and compare with the baseline"),
                       ("baseline", "measure the gate cases and record the baseline")):
        sp = sub.add_parser(name, help=text)
        sp.add_argument("--cases", nargs="+", metavar="NAME",
                        help="these cases instead of the gate-tagged ones")
        sp.add_argument("--reps", type=int, default=bench_gate.GATE_REPS,
                        help="repeats per case (default %(default)s)")
        sp.add_argument("--out", metavar="JSON", help="results file (default results/gate-<runner>.json)")
        add_runner(sp)
        add_binary(sp)

    sp = sub.add_parser("compare", help="compare two results files")
    sp.add_argument("--baseline", required=True, metavar="JSON")
    sp.add_argument("--results", required=True, metavar="JSON")

    sp = sub.add_parser("report", help="render the survey report from a results file")
    sp.add_argument("--results", metavar="JSON", help="default: the newest in results/")
    sp.add_argument("--out", metavar="DIR", help="default: next to the results file")

    sp = sub.add_parser("survey", help="measure cases under recipes, each step in a capped "
                                        "scope -> results/<runner>.json")
    sp.add_argument("--cases", nargs="+", metavar="NAME")
    sp.add_argument("--tiers", nargs="+", type=int, metavar="N")
    sp.add_argument("--tags", nargs="+", metavar="TAG", help="cases carrying all of these tags")
    sp.add_argument("--recipes", nargs="+", metavar="ID",
                    default=list(bench_survey.DEFAULT_RECIPES),
                    help="recipe ids, or 'all' (default: %(default)s)")
    sp.add_argument("--reps", type=int, metavar="N",
                    help="repeats per recipe (default: 3, or 5 for gate-tagged cases)")
    add_runner(sp)
    sp.add_argument("--check-markers", action="store_true",
                    help="also check each marker timestamp against a run stopped at that "
                         "milestone (cases with [milestones])")
    sp.add_argument("--scenarios", nargs="+", choices=("cold", "repeat", "edit", "long"),
                    metavar="S", help="run only these scenarios of those each case enables "
                                      "(cold always runs)")
    sp.add_argument("--out", metavar="JSON", help="results file (default results/<runner id>.json)")
    add_binary(sp)

    args = p.parse_args()
    if args.cmd == "survey":
        sys.exit(bench_survey.run(args, ensure_build(args)))
    elif args.cmd == "gate":
        sys.exit(bench_gate.cmd_gate(args, ensure_build(args)))
    elif args.cmd == "baseline":
        sys.exit(bench_gate.cmd_baseline(args, ensure_build(args)))
    elif args.cmd == "compare":
        sys.exit(1 if bench_gate.compare(args.baseline, args.results) else 0)
    elif args.cmd == "report":
        results = Path(args.results) if args.results else sorted(
            (HERE / "results").glob("*.json"), key=lambda p: p.stat().st_mtime)[-1]
        out = Path(args.out) if args.out else results.with_suffix("")
        print(f"wrote {bench_report.report(results, out)}")


if __name__ == "__main__":
    main()
