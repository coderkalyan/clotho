#!/usr/bin/env python3
"""Check the reference entries in docs/errors/ and docs/lrm/.

The website publishes them, so a malformed entry has to fail before it reaches
main. The formats are described in the README.md of each directory.

usage: check-docs.py [repository root]
"""

import re
import sys
from pathlib import Path

import yaml

SLUG = re.compile(r"[a-z0-9]+(-[a-z0-9]+)*")
CLAUSE = re.compile(r"([1-9][0-9]*|[A-Q])(\.[1-9][0-9]*)*")
LINK = re.compile(r"\]\(\s*([^)\s]+)")
CODE_SPAN = re.compile(r"`[^`\n]*`")

SEVERITIES = ("error", "warning")
# ErrorReason in src/Diagnostic.h.
REASONS = ("illegal", "unsupported", "disabled-by-default", "internal", "invocation")
ORIGINS = ("clotho", "slang")
KINDS = ("unspecified", "ambiguity", "contradiction", "deviation", "disagreement")
SIMULATORS = ("icarus", "verilator")
RESULTS = ("agrees", "differs", "unsupported")


def is_text(value):
    return isinstance(value, str) and value.strip() != ""


def check_clauses(clauses):
    if not isinstance(clauses, list) or not clauses:
        yield "clauses: expected a non-empty list"
        return
    for clause in clauses:
        # An unquoted 12.10 is the number 12.1, so only strings are accepted.
        if not isinstance(clause, str) or not CLAUSE.fullmatch(clause):
            yield f"clauses: {clause!r} is not a quoted clause number"


def check_paths(key, paths, root):
    if not isinstance(paths, list):
        yield f"{key}: expected a list"
        return
    for path in paths:
        if not is_text(path) or not (root / path).is_file():
            yield f"{key}: no such file {path!r}"


def check_error(slug, meta, root, sources):
    severity = meta.get("severity")
    if severity not in SEVERITIES:
        yield f"severity: expected one of {', '.join(SEVERITIES)}"
    if severity == "error" and meta.get("reason") not in REASONS:
        yield f"reason: an error needs one of {', '.join(REASONS)}"
    if severity == "warning" and "reason" in meta:
        yield "reason: only an error has one"

    origin = meta.get("origin")
    if origin not in ORIGINS:
        yield f"origin: expected one of {', '.join(ORIGINS)}"
    # slang's names are not in this repository, so only Clotho's can be checked.
    if origin == "clotho" and f'"{slug}"' not in sources:
        yield f'the file name is the diagnostic code, and src/ has no "{slug}"'

    if "clauses" in meta:
        yield from check_clauses(meta["clauses"])


def check_lrm(slug, meta, root, sources):
    kind = meta.get("kind")
    if kind not in KINDS:
        yield f"kind: expected one of {', '.join(KINDS)}"
    yield from check_clauses(meta.get("clauses"))

    simulators = meta.get("simulators", [])
    if not isinstance(simulators, list):
        yield "simulators: expected a list"
        return
    for entry in simulators:
        if not (
            isinstance(entry, dict)
            and set(entry) == {"name", "version", "result"}
            and entry["name"] in SIMULATORS
            and is_text(entry["version"])
            and entry["result"] in RESULTS
        ):
            yield (
                f"simulators: {entry!r} needs name ({', '.join(SIMULATORS)}), "
                f"a quoted version and result ({', '.join(RESULTS)})"
            )
    if kind == "disagreement" and not any(
        isinstance(e, dict) and e.get("result") == "differs" for e in simulators
    ):
        yield "simulators: a disagreement needs a simulator that differs"


COLLECTIONS = {
    "errors": (
        {"title", "summary", "severity", "reason", "origin", "clauses", "code", "tests"},
        check_error,
    ),
    "lrm": (
        {"title", "summary", "kind", "clauses", "simulators", "code", "tests"},
        check_lrm,
    ),
}


def check_body(path, body):
    if not body.strip():
        yield "no text after the front matter"
    fenced = False
    for line in body.splitlines():
        if line.lstrip().startswith("```"):
            fenced = not fenced
            continue
        if fenced:
            continue
        if line.startswith("# "):
            yield "the title is in the front matter; start headings at ##"
        for target in LINK.findall(CODE_SPAN.sub("", line)):
            if target.startswith(("http://", "https://", "#", "/")):
                continue
            file = (path.parent / target.split("#")[0]).resolve()
            if not (
                file.is_file()
                and file.suffix == ".md"
                and file.name != "README.md"
                and file.parent.name in COLLECTIONS
                and file.parent.parent == path.parent.parent.resolve()
            ):
                yield f"link to {target!r}, which is not a reference entry"


def check_entry(path, keys, check, root, sources):
    if not SLUG.fullmatch(path.stem):
        yield "the file name must be lower-case words joined by '-'"

    parts = path.read_text(encoding="utf-8").split("---\n", 2)
    if len(parts) != 3 or parts[0]:
        yield "no front matter"
        return
    try:
        meta = yaml.safe_load(parts[1])
    except yaml.YAMLError as error:
        yield f"front matter is not YAML: {error}"
        return
    if not isinstance(meta, dict):
        yield "front matter is not a mapping"
        return

    for key in sorted(set(meta) - keys, key=str):
        yield f"unknown field {key!r}"
    for key in ("title", "summary"):
        if not is_text(meta.get(key)):
            yield f"{key}: required"
    for key in ("code", "tests"):
        if key in meta:
            yield from check_paths(key, meta[key], root)
    yield from check(path.stem, meta, root, sources)
    yield from check_body(path, parts[2])


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).parents[2]).resolve()
    sources = "".join(
        p.read_text(encoding="utf-8")
        for p in sorted((root / "src").rglob("*"))
        if p.suffix in (".cpp", ".h", ".def")
    )

    failures = 0
    entries = 0
    for name, (keys, check) in COLLECTIONS.items():
        for path in sorted((root / "docs" / name).glob("*.md")):
            if path.name == "README.md":
                continue
            entries += 1
            for problem in check_entry(path, keys, check, root, sources):
                failures += 1
                print(f"{path.relative_to(root)}: {problem}")

    print(f"{entries} entries, {failures} problems")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
