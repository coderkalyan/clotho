#!/usr/bin/env python3
"""Write the expected outputs of differential-corpus cases from Icarus Verilog.

    regenerate.py [--check] [--out DIR] <case or root>...

A case is a directory with a case.toml (tests/corpus/README.md); a root is a directory
whose subdirectories are cases. Each case is simulated by Icarus in a copy of its
directory, and expected/ receives its stdout, less Icarus's own messages, and its exit
status. --check writes nothing into the cases: it reports each expected file that
differs from what Icarus produces now and exits 1 if any does. --out DIR receives a copy
of every regenerated expected/ directory, as <case name>/expected, so a CI run can hand
them back.
"""

import argparse
import re
import shutil
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path

# The Icarus Verilog whose output is committed. Another version may print differently,
# so it is refused rather than mixed in.
ICARUS_VERSION = "13.0"

# The keys of case.toml. The runner (tests/corpus_test.cpp) knows the same set.
CASE_KEYS = {"description", "files", "top", "include_dirs", "defines", "plusargs", "fetch", "probe", "vcd",
             "clotho_args"}
VCD_KEYS = {"file", "unmatched", "scheduling_dependent"}

# Icarus's own lines on stdout, which are not the design's output. Severity-task reports
# are a first line naming the severity and a second giving the time and scope; their
# format is the tool's (LRM 20.10), and Clotho writes them to stderr.
ICARUS_NOTICES = [
    re.compile(r"VCD info: dumpfile .* opened for output\."),
    re.compile(r".*:\d+: \$(finish|stop)(\(\d\))? called at \d+ \(\d+ ?[munpf]?s\)"),
]
SEVERITY_FIRST = re.compile(r"(FATAL|ERROR|WARNING|INFO): .*")
SEVERITY_SECOND = re.compile(r" +Time: \d+ +Scope: .*")


def fail(message):
    print(f"regenerate.py: {message}", file=sys.stderr)
    sys.exit(2)


def icarus_version():
    try:
        first = subprocess.run(["iverilog", "-V"], capture_output=True, text=True).stdout.splitlines()[0]
    except (FileNotFoundError, IndexError):
        fail("iverilog is not on PATH")
    match = re.match(r"Icarus Verilog version (\S+)", first)
    if not match:
        fail(f"cannot read the version from `iverilog -V`: {first}")
    return match.group(1)


def load_case(directory):
    with open(directory / "case.toml", "rb") as f:
        case = tomllib.load(f)
    unknown = set(case) - CASE_KEYS
    if unknown:
        fail(f"{directory}/case.toml: unknown key(s) {', '.join(sorted(unknown))}")
    if not case.get("files"):
        fail(f"{directory}/case.toml: `files` is required")
    vcd = case.get("vcd")
    if vcd is not None:
        unknown = set(vcd) - VCD_KEYS
        if unknown:
            fail(f"{directory}/case.toml: unknown key(s) {', '.join('vcd.' + k for k in sorted(unknown))}")
        if not vcd.get("file"):
            fail(f"{directory}/case.toml: `vcd.file` is required")
    return case


def cases_under(paths):
    found = []
    for path in map(Path, paths):
        if (path / "case.toml").is_file():
            found.append(path)
        elif path.is_dir():
            found.extend(sorted(p.parent for p in path.glob("*/case.toml")))
        else:
            fail(f"{path}: not a case or a directory of cases")
    return found


def strip_notices(stdout):
    lines = stdout.split("\n")
    kept = []
    i = 0
    while i < len(lines):
        line = lines[i]
        if any(p.fullmatch(line) for p in ICARUS_NOTICES):
            i += 1
            continue
        if SEVERITY_FIRST.fullmatch(line):
            i += 2 if i + 1 < len(lines) and SEVERITY_SECOND.fullmatch(lines[i + 1]) else 1
            continue
        kept.append(line)
        i += 1
    return "\n".join(kept)


def strip_vcd_header(text):
    """A VCD file without its $date and $version sections, which name when and by what
    it was written."""
    return re.sub(r"\$(date|version)\b.*?\$end\n?", "", text, flags=re.S)


def simulate(directory, case, work):
    """Run Icarus on a copy of the case directory; return the expected files' contents."""
    run_dir = work / "run"
    shutil.copytree(directory, run_dir, ignore=shutil.ignore_patterns(".git", "expected"))
    compile_cmd = ["iverilog", "-g2012", "-o", str(work / "design.vvp")]
    for top in case.get("top", []):
        compile_cmd += ["-s", top]
    # Sources resolve against the case directory itself, not the copy the design runs
    # in, so a case may use sources fetched elsewhere in the tree.
    for include in case.get("include_dirs", []):
        compile_cmd += ["-I", str((directory / include).resolve())]
    for define in case.get("defines", []):
        compile_cmd += ["-D", define]
    compile_cmd += [str((directory / f).resolve()) for f in case["files"]]
    compiled = subprocess.run(compile_cmd, cwd=run_dir, capture_output=True, text=True)
    if compiled.returncode != 0:
        fail(f"{directory}: iverilog failed:\n{compiled.stdout}{compiled.stderr}")
    ran = subprocess.run(["vvp", "-n", str(work / "design.vvp"), *case.get("plusargs", [])],
                         cwd=run_dir, capture_output=True, text=True)
    produced = {"stdout": strip_notices(ran.stdout), "status": f"{ran.returncode}\n"}
    if "vcd" in case:
        dumped = run_dir / case["vcd"]["file"]
        if not dumped.is_file():
            fail(f"{directory}: Icarus wrote no {case['vcd']['file']}")
        produced[Path(case["vcd"]["file"]).name] = strip_vcd_header(dumped.read_text())
    return produced


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="compare with the committed files, change nothing")
    parser.add_argument("--out", type=Path, help="also copy each regenerated expected/ here")
    parser.add_argument("paths", nargs="+", help="cases, or directories of cases")
    args = parser.parse_args()

    version = icarus_version()
    if version != ICARUS_VERSION:
        fail(f"Icarus Verilog {version} found, the expected outputs are {ICARUS_VERSION}'s")

    differing = []
    for directory in cases_under(args.paths):
        case = load_case(directory)
        if case.get("probe") and not (directory / case["probe"]).exists():
            fail(f"{directory}: {case['probe']} is missing; run {case.get('fetch', 'its fetch script')} first")
        with tempfile.TemporaryDirectory() as tmp:
            produced = simulate(directory, case, Path(tmp))
        expected = directory / "expected"
        for name, text in produced.items():
            target = expected / name
            current = target.read_text() if target.is_file() else None
            if current != text:
                differing.append(target)
            if not args.check:
                expected.mkdir(exist_ok=True)
                target.write_text(text)
        if args.out:
            out = args.out / directory.name / "expected"
            out.mkdir(parents=True, exist_ok=True)
            for name, text in produced.items():
                (out / name).write_text(text)

    for path in differing:
        print(f"{'differs' if args.check else 'updated'}: {path}")
    if args.check and differing:
        sys.exit(1)


if __name__ == "__main__":
    main()
