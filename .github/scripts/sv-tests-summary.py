#!/usr/bin/env python3
"""Classify an sv-tests report for clotho and fail on anything unexplained.

Usage: sv-tests-summary.py REPORT_CSV LOGS_DIR [--json FILE]

Prints a Markdown summary, and with --json also writes FILE, the counts the
website publishes beside sv-tests' own report. Outcome classes, from the report's Pass and
ExitCode columns (tools/BaseRunner.py in sv-tests) and each test's log:

  pass        the test's expectation held
  self-check  sv-tests counts a pass, but the design printed a FAILED line:
              imported suites such as ivtest check their own results and
              report them in their output, which sv-tests does not read
  crash       clotho died by a signal (negative exit code)
  timeout     the harness killed the run (exit code 71)
  ran         clotho exited 0 but the test failed: a wrong result, or an
              invalid design accepted
  unsupported clotho refused a construct it does not implement yet: an error or
              FATAL line tagged with a code whose page in docs/errors/ says
              `reason: unsupported`, or `[unsupported-construct]`, at compile time or once
              the run reached the construct. Read before pass for a test that
              expects a failure, since a refusal does not show that the design's
              violation was found
  error       any other non-zero exit: a compile error on the design, or a
              fatal error while it ran. Listed, but not yet a failure of the job
  trace       the run broke a rule of the scheduler: the trace check of a build with
              CLOTHO_EXTRA_ASSERTS (the linux-x64 binary has it) printed
              `clotho: scheduler trace violation:` in the log. Read before pass and
              unsupported, since the run ended early with an exit status of its own
              (docs/design/scheduler-trace.md)
  xz-audit    the run broke a claim of the x/z analysis: the x/z audit of a build with
              CLOTHO_EXTRA_ASSERTS printed `internal error: a value the x/z analysis`
              in the log (docs/design/x-and-z.md). Always a Clotho bug, so no
              known entry explains one. Read before everything else, for the same
              reason as trace

self-check and ran are where silent miscompiles show up. Exits 1 on any crash,
timeout or xz-audit, on any self-check, ran or trace outcome not explained by the
known list, and on an out-of-date known entry, so a nightly that exits 0 has no
unexplained failure.

sv-tests-known.txt, next to this script, lists tests whose self-check, ran or
trace outcome is understood and is not a Clotho defect to fix now. A listed test
that still has its listed outcome is reported in its own section and is left
out of the self-check, ran and trace counts, so those counts hold only what has
not been looked at. A listed test whose outcome has changed (it passes, or fails
some other way, or is gone from the report) is reported as an out-of-date
entry, so that the list does not outlive the reason it was written.
"""

import argparse
import csv
import json
import os
import re
import sys
from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

TIMEOUT_EXIT = 71
ERROR_PAGES = Path(__file__).parents[2] / "docs" / "errors"
LISTED = 50
KNOWN_LIST = Path(__file__).with_name("sv-tests-known.txt")
OUTCOMES = ("pass", "self-check", "crash", "timeout", "ran", "unsupported", "error", "trace", "xz-audit")
# Known category -> the outcome it explains.
KNOWN_OUTCOME = {"race": "self-check", "oracle": "self-check", "known-ran": "ran", "trace": "trace"}
KNOWN_TITLE = {
    "race": "race (LRM 4.7: order unspecified; reviewed, no design may rely on it)",
    "oracle": "oracle (the test's expectation contradicts the LRM)",
    "known-ran": "known-ran (exit 0, test expects failure or its check cannot pass)",
    "trace": "trace (a rule of the scheduler is broken: a Clotho bug or a rule to reword)",
}
SELF_CHECK_FAILED = re.compile(r"^\s*FAIL(ED)?\b", re.M)
# What `clotho run` prints, in a build with the scheduler trace check, when a run breaks a rule
# (docs/design/scheduler-trace.md); the next line names the rule and what broke it.
TRACE_VIOLATION = re.compile(r"^clotho: scheduler trace violation:\n(.*)$", re.M)
# What `clotho run` prints, in a build with the x/z audit, when a value breaks a claim of the
# x/z analysis (docs/design/x-and-z.md); the line after the location names it.
XZ_AUDIT_VIOLATION = re.compile(r"^internal error: a value the x/z analysis (.*)$", re.M)
def unsupported_tags():
    """The tags of a refusal of something not implemented. Clotho's codes take their reason
    from their pages. slang's errors and the runtime's messages carry the tag."""
    codes = [
        page.stem
        for page in sorted(ERROR_PAGES.glob("E*.md"))
        if re.search(r"^reason: unsupported$", page.read_text(encoding="utf-8"), re.M)
    ]
    return "|".join(["unsupported-construct", *codes])


# A construct clotho does not implement yet, refused at compile time or when the run reaches it.
# A warning carries the tag too (a class method compiled to a fatal stub) and refuses nothing.
# The run-time format renderer writes `fatal:`, the other run-time reports `FATAL:`.
UNSUPPORTED = re.compile(rf"^(?:.*\b(?:error|note):|(?:FATAL|fatal):).*\[(?:{unsupported_tags()})\]", re.M)
# The line sv-tests' runner writes at the head of the log of a test that expects a failure.
SHOULD_FAIL = re.compile(r"^should_fail: 1$", re.M)
# The first diagnostic of a run that ended in some other error.
ERROR_LINE = re.compile(r"^.*?\b(?:error|fatal|FATAL)\b:.*$", re.M)


def scan_logs(logs_dir, patterns):
    """Key -> {test name -> first match of that key's (pattern, group)}, reading each log once."""
    found = {key: {} for key in patterns}
    for log in Path(logs_dir).rglob("*.log"):
        text = log.read_text(errors="replace")
        name = re.search(r"^name: (.*)$", text, re.M)
        if not name:
            continue
        for key, (pattern, group) in patterns.items():
            hit = pattern.search(text)
            if hit:
                end = text.find("\n", hit.start(group))
                found[key][name.group(1)] = text[hit.start(group) : end if end >= 0 else None].strip()
    return found


def load_known(path):
    """Test name -> (category, reason), from lines of `category name reason`."""
    known = {}
    for number, line in enumerate(path.read_text().splitlines(), 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        fields = line.split(None, 2)
        if len(fields) != 3 or fields[0] not in KNOWN_OUTCOME or fields[1] in known:
            sys.exit(f"{path}:{number}: expected `<{'|'.join(KNOWN_OUTCOME)}> <unique test name> <reason>`")
        known[fields[1]] = (fields[0], fields[2])
    return known


def outcome(row, hits):
    # A run the x/z audit or the trace check ended is a violation whatever the harness made of
    # its exit status.
    name = row["TestName"]
    if name in hits["xz-audit"]:
        return "xz-audit"
    if name in hits["trace"]:
        return "trace"
    if row["Pass"] == "True":
        if name in hits["self-check"]:
            return "self-check"
        if name in hits["should-fail"] and name in hits["unsupported"]:
            return "unsupported"
        return "pass"
    code = int(row["ExitCode"])
    if code < 0:
        return "crash"
    if code == TIMEOUT_EXIT:
        return "timeout"
    if code == 0:
        return "ran"
    return "unsupported" if name in hits["unsupported"] else "error"


def write_json(path, rows, counts, by_known):
    """The counts the website publishes beside sv-tests' own report, with the run they came from."""
    summary = {
        "date": datetime.now(timezone.utc).strftime("%Y-%m-%d"),
        "clotho": os.environ.get("GITHUB_SHA", ""),
        "sv_tests": os.environ.get("SV_TESTS_REF", ""),
        "run": "{}/{}/actions/runs/{}".format(
            os.environ.get("GITHUB_SERVER_URL", "https://github.com"),
            os.environ.get("GITHUB_REPOSITORY", "coderkalyan/clotho"),
            os.environ.get("GITHUB_RUN_ID", ""),
        ),
        "total": len(rows),
        "outcomes": {name: counts[name] for name in OUTCOMES},
        "reviewed": {category: len(by_known.get(category, [])) for category in KNOWN_OUTCOME},
    }
    Path(path).write_text(json.dumps(summary, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("report_csv")
    parser.add_argument("logs_dir")
    parser.add_argument("--json")
    args = parser.parse_args()
    with open(args.report_csv, newline="") as f:
        rows = [r for r in csv.DictReader(f) if r["Tool"] == "clotho"]
    hits = scan_logs(
        args.logs_dir,
        {
            "self-check": (SELF_CHECK_FAILED, 0),
            "trace": (TRACE_VIOLATION, 1),
            "xz-audit": (XZ_AUDIT_VIOLATION, 0),
            "unsupported": (UNSUPPORTED, 0),
            "should-fail": (SHOULD_FAIL, 0),
            "error": (ERROR_LINE, 0),
        },
    )
    known = load_known(KNOWN_LIST)
    by_class = {}
    by_known = {}
    stale = []
    seen = set()
    for row in rows:
        name = row["TestName"]
        seen.add(name)
        result = outcome(row, hits)
        entry = known.get(name)
        if entry and KNOWN_OUTCOME[entry[0]] == result:
            by_known.setdefault(entry[0], []).append(row)
            continue
        by_class.setdefault(result, []).append(row)
        if entry:
            stale.append((name, f"listed {entry[0]} but now {result}"))
    stale += [(name, "listed but not in the report") for name in known if name not in seen]
    counts = Counter({k: len(v) for k, v in by_class.items()})

    print(f"## sv-tests: {counts['pass']}/{len(rows)} pass\n")
    print("| outcome | tests |\n|---|---|")
    for name in OUTCOMES:
        print(f"| {name} | {counts[name]} |")
    for name in KNOWN_OUTCOME:
        print(f"| known {name.removeprefix('known-')} | {len(by_known.get(name, []))} |")
    for name in ("crash", "timeout", "ran", "self-check", "trace", "xz-audit", "error"):
        listed = sorted(by_class.get(name, []), key=lambda r: r["TestName"])
        if not listed:
            continue
        print(f"\n### {name}\n")
        for row in listed[:LISTED]:
            detail = hits.get(name, {}).get(row["TestName"], f"exit {row['ExitCode']}")
            print(f"- `{row['TestName']}` ({detail})")
        if len(listed) > LISTED:
            print(f"- ... {len(listed) - LISTED} more")
    for category in KNOWN_OUTCOME:
        listed = sorted(by_known.get(category, []), key=lambda r: r["TestName"])
        if listed:
            print(f"\n### {KNOWN_TITLE[category]}\n")
            for row in listed:
                print(f"- `{row['TestName']}`: {known[row['TestName']][1]}")
    if stale:
        print("\n### known list out of date\n")
        print(f"Fix or remove these entries in `{KNOWN_LIST.name}`:\n")
        for name, why in sorted(stale):
            print(f"- `{name}`: {why}")
    if args.json:
        write_json(args.json, rows, counts, by_known)
    unexplained = (
        counts["crash"] + counts["timeout"] + counts["self-check"] + counts["ran"] + counts["trace"] + counts["xz-audit"]
    )
    return 1 if unexplained or stale else 0


if __name__ == "__main__":
    sys.exit(main())
