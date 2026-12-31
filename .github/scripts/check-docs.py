#!/usr/bin/env python3
"""Check the reference entries in docs/errors/ and docs/lrm/, and the LRM note
numbers.

The website publishes them, so a malformed entry has to fail before it reaches
main. The formats are described in the README.md of each directory.

usage: check-docs.py [repository root]
"""

import re
import subprocess
import sys
from pathlib import Path

import yaml

from lrm_notes import (
    ENTRIES,
    HEADING,
    NOTES,
    REF_PREFIX,
    entry_numbers,
    git,
    headings,
    numbers_at_fork,
    reserved,
)

SLUG = re.compile(r"[a-z0-9]+(-[a-z0-9]+)*")
# Clotho's numbered diagnostics: the page E0012.md documents what the source writes E(12).
VERSION = re.compile(r"\d+\.\d+\.\d+(-[a-z]+\.\d+)?")
CODE = re.compile(r"[EW][0-9]{4}")
CODE_USE = re.compile(r"\b([EW])\(([0-9]+)\)")
COMMENT = re.compile(r"//.*")
# The places where the source states the reason of a code. A page's `reason` has to match,
# since tools that classify a log read it there.
REASON_OF_CALL = re.compile(r"\b(illegal|unsupported|disabled)\(\s*E\(([0-9]+)\)|\bRefusal\{\s*E\(([0-9]+)\)")
# ReactiveSafetyChecker::reject takes no reason: all it refuses is unsupported.
REASON_OF_CHECKER = re.compile(r"\breject\(\s*E\(([0-9]+)\),(?!\s*ErrorReason)")
REASON_BEFORE = re.compile(r"ErrorReason::(\w+),\s*(?:\.code\s*=\s*)?(?:clotho::)?E\(([0-9]+)\)")
REASON_AFTER = re.compile(r"E\(([0-9]+)\),\s*(?:\.reason\s*=\s*)?ErrorReason::(\w+)|E\(([0-9]+)\);\s*out\.reason\s*=\s*ErrorReason::(\w+)")
CLAUSE = re.compile(r"([1-9][0-9]*|[A-Q])(\.[1-9][0-9]*)*")
LINK = re.compile(r"\]\(\s*([^)\s]+)")
CODE_SPAN = re.compile(r"`[^`\n]*`")

SEVERITIES = ("error", "warning")
# ErrorReason in src/Diagnostic.h.
REASONS = ("illegal", "unsupported", "disabled-by-default", "internal", "invocation")
ORIGINS = ("clotho", "slang")
STATUSES = ("active", "retired")
KINDS = ("unspecified", "ambiguity", "contradiction", "deviation")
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
        if not is_text(path) or not (root / path).exists():
            yield f"{key}: no such file or directory {path!r}"


def check_error(slug, meta, root):
    if not CODE.fullmatch(slug):
        yield "the file name must be a diagnostic code, E or W and four digits"
    severity = meta.get("severity")
    if severity not in SEVERITIES:
        yield f"severity: expected one of {', '.join(SEVERITIES)}"
    elif severity != {"E": "error", "W": "warning"}.get(slug[0]):
        yield "severity: E codes are errors and W codes are warnings"
    if severity == "error" and meta.get("reason") not in REASONS:
        yield f"reason: an error needs one of {', '.join(REASONS)}"
    if severity == "warning" and "reason" in meta:
        yield "reason: only an error has one"

    if meta.get("origin") not in ORIGINS:
        yield f"origin: expected one of {', '.join(ORIGINS)}"

    status = meta.get("status", "active")
    if status not in STATUSES:
        yield f"status: expected one of {', '.join(STATUSES)}"
    if status == "retired":
        if not is_text(meta.get("status_note")):
            yield "status_note: a retired code needs one"
        if not VERSION.fullmatch(str(meta.get("retired_in", ""))):
            yield "retired_in: a retired code needs the version of the first release without it"
        for key in ("code", "tests"):
            if key in meta:
                yield f"{key}: a retired code is not in the source"
    else:
        for key in ("status_note", "retired_in"):
            if key in meta:
                yield f"{key}: only a retired code has one"

    if "clauses" in meta:
        yield from check_clauses(meta["clauses"])


def check_lrm(slug, meta, root):
    if not SLUG.fullmatch(slug):
        yield "the file name must be lower-case words joined by '-'"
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


COLLECTIONS = {
    "errors": (
        {
            "title",
            "summary",
            "severity",
            "reason",
            "origin",
            "status",
            "retired_in",
            "status_note",
            "clauses",
            "code",
            "tests",
        },
        check_error,
    ),
    "lrm": (
        {"title", "summary", "kind", "clauses", "simulators", "tests"},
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


def read_entry(path):
    """(front matter, text) of an entry."""
    parts = path.read_text(encoding="utf-8").split("---\n", 2)
    if len(parts) != 3 or parts[0]:
        raise ValueError("no front matter")
    try:
        meta = yaml.safe_load(parts[1])
    except yaml.YAMLError as error:
        raise ValueError(f"front matter is not YAML: {error}") from error
    if not isinstance(meta, dict):
        raise ValueError("front matter is not a mapping")
    return meta, parts[2]


def check_entry(path, meta, body, keys, check, root):
    for key in sorted(set(meta) - keys, key=str):
        yield f"unknown field {key!r}"
    for key in ("title", "summary"):
        if not is_text(meta.get(key)):
            yield f"{key}: required"
    for key in ("code", "tests"):
        if key in meta:
            yield from check_paths(key, meta[key], root)
    yield from check(path.stem, meta, root)
    yield from check_body(path, body)


def check_codes(pages, root):
    """Every code the source reports has a page, and the page of any other code says that
    it is retired. No page is missing before the last of its series, so that a number is not
    free again when its page is deleted."""
    for series in "EW":
        numbers = [int(code[1:]) for code in pages if CODE.fullmatch(code) and code[0] == series]
        for number in sorted(set(range(1, max(numbers, default=0))) - set(numbers)):
            yield f"docs/errors/{series}{number:04}.md: missing, and a retired code keeps its page"
    used = set()
    for path in sorted((root / "src").rglob("*")):
        if path.suffix not in (".cpp", ".h"):
            continue
        for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
            for series, digits in CODE_USE.findall(COMMENT.sub("", line)):
                code = f"{series}{int(digits):04}"
                used.add(code)
                if code not in pages:
                    yield f"{path.relative_to(root)}:{number}: no docs/errors/{code}.md"
                elif pages[code].get("status") == "retired":
                    yield f"{path.relative_to(root)}:{number}: {code} is retired"
    for code, meta in pages.items():
        if meta.get("status") != "retired" and code not in used:
            yield f"docs/errors/{code}.md: no source reports this code, so its status is retired"


def stated_reasons(source):
    """(number, reason) for each place in `source` that gives a code's reason."""
    for helper, number, refused in REASON_OF_CALL.findall(source):
        if refused:
            yield refused, "unsupported"
        else:
            yield number, "disabled-by-default" if helper == "disabled" else helper
    for number in REASON_OF_CHECKER.findall(source):
        yield number, "unsupported"
    words = {"DisabledByDefault": "disabled-by-default"}
    for reason, number in REASON_BEFORE.findall(source):
        yield number, words.get(reason, reason.lower())
    for first, a, second, b in REASON_AFTER.findall(source):
        yield first or second, words.get(a or b, (a or b).lower())


def check_reasons(pages, root):
    for path in sorted((root / "src").rglob("*")):
        if path.suffix not in (".cpp", ".h"):
            continue
        source = COMMENT.sub("", path.read_text(encoding="utf-8"))
        for number, reason in stated_reasons(source):
            code = f"E{int(number):04}"
            if code in pages and pages[code].get("reason") != reason:
                yield f"{path.relative_to(root)}: {code} is {reason} here, and its page says otherwise"


# What separates the words of a citation, which may wrap onto a second comment line.
SPACE = r"(?:\s|//|#)+"
# "5", "3 and 4" or "3, 4".
NUMBERS = rf"[0-9]+(?:(?:,| and|, and){SPACE}[0-9]+)*"
CITATIONS = (
    # "LRM note N".
    re.compile(rf"\bLRM notes?,?{SPACE}({NUMBERS})(?!\.?[0-9])"),
)
# These say the note is a section of the file, so an entry does not satisfy them.
SECTION_CITATIONS = (
    # "LRM_NOTES.md, note N".
    re.compile(rf"\bLRM_NOTES(?:\.md)?`?,?{SPACE}(?:notes?{SPACE})?({NUMBERS})(?!\.?[0-9])"),
    # "note N of docs/LRM_NOTES.md".
    re.compile(rf"\bnotes?{SPACE}({NUMBERS}){SPACE}of{SPACE}`?(?:docs/)?LRM_NOTES"),
)
# Inside the notes file, "note N" alone is a citation.
OWN_CITATION = re.compile(rf"\bnotes?\s+({NUMBERS})(?!\.?[0-9])")
ENTRY_PATH = re.compile(r"\bdocs/lrm/[a-z0-9]+(?:-[a-z0-9]+)*\.md\b")


def numbers_of(found):
    return {int(n) for match in found for n in re.findall("[0-9]+", match)}


def check_notes(root):
    """Note numbers are unique, added and removed ones are reserved (see
    reserve-lrm-note.py), and cited notes exist."""
    text = (root / NOTES).read_text(encoding="utf-8")
    numbers = headings(text)
    for number in sorted(set(numbers)):
        if numbers.count(number) > 1:
            yield f"{NOTES}: two notes are numbered {number}"
    for line in re.findall(r"^#+[ \t]*[0-9].*", text, re.MULTILINE):
        if not HEADING.match(line):
            yield f"{NOTES}: a note starts '## <number>. ', not {line!r}"
    try:
        entries = entry_numbers(path.name for path in (root / ENTRIES).glob("*.md"))
        yield from check_history(root, text, set(numbers), set(numbers) | set(entries))
    except subprocess.CalledProcessError as error:
        yield f"note numbers not compared with main: {error.stderr.strip()}"


def check_history(root, text, sections, notes):
    before = numbers_at_fork(root)
    # A number with no ref could be handed out again once its note is gone.
    if changed := before ^ notes:
        refs = git(root, "ls-remote", "origin", f"{REF_PREFIX}*").split()[1::2]
        for number in sorted(changed - reserved(refs)):
            yield (
                f"note {number} has no {REF_PREFIX}{number} on origin; "
                f"run .github/scripts/reserve-lrm-note.py {number}"
            )

    for name in git(root, "grep", "-lI", "-E", "LRM(_NOTES| note)|docs/lrm/").splitlines():
        source = (root / name).read_text(encoding="utf-8")
        cited = [found for pattern in CITATIONS for found in pattern.findall(source)]
        if name == NOTES:
            cited += OWN_CITATION.findall(text)
        for number in sorted(numbers_of(cited) - notes):
            yield f"{name}: cites LRM note {number}, which does not exist"
        in_file = [found for pattern in SECTION_CITATIONS for found in pattern.findall(source)]
        for number in sorted(numbers_of(in_file) - sections):
            yield f"{name}: cites {NOTES} for note {number}, which is not a section there"
        for path in sorted(set(ENTRY_PATH.findall(source))):
            if not (root / path).is_file():
                yield f"{name}: cites {path}, which does not exist"


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).parents[2]).resolve()
    failures = 0
    entries = 0
    pages = {name: {} for name in COLLECTIONS}  # front matter by file name
    for name, (keys, check) in COLLECTIONS.items():
        for path in sorted((root / "docs" / name).glob("*.md")):
            if path.name == "README.md":
                continue
            entries += 1
            try:
                meta, body = read_entry(path)
            except ValueError as error:
                pages[name][path.stem] = {}
                problems = [error]
            else:
                pages[name][path.stem] = meta
                problems = check_entry(path, meta, body, keys, check, root)
            for problem in problems:
                failures += 1
                print(f"{path.relative_to(root)}: {problem}")

    for problem in [*check_codes(pages["errors"], root), *check_reasons(pages["errors"], root)]:
        failures += 1
        print(problem)

    for problem in check_notes(root):
        failures += 1
        print(problem)

    print(f"{entries} entries, {failures} problems")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
