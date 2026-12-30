#!/usr/bin/env python3
"""Reserve a number for an LRM note and print it.

    reserve-lrm-note.py         the next free number
    reserve-lrm-note.py 275     that number, for a branch that already uses it

A number is reserved by creating the ref refs/lrm/<number> on GitHub. GitHub
refuses to create a ref that exists, so two branches cannot both get a number.
Needs `gh`, logged in with write access to the repository.
"""

import argparse
import subprocess
import sys
from pathlib import Path

from lrm_notes import (
    ENTRIES,
    NOTES,
    REF_PREFIX,
    entry_numbers,
    headings,
    numbers_at_fork,
    reserved,
)

ROOT = Path(__file__).resolve().parents[2]
# Not taken from the checkout, so that a clone of a fork cannot reserve in the fork.
REPO = "repos/clotho-sim/clotho"
REFS = f"{REPO}/git"


def gh(*args):
    return subprocess.run(["gh", "api", *args], cwd=ROOT, capture_output=True, text=True)


def gh_output(*args):
    result = gh(*args)
    if result.returncode != 0:
        sys.exit(result.stderr.strip())
    return result.stdout


def reserve(number, sha):
    """True if this call created the ref, False if it already existed."""
    result = gh(f"{REFS}/refs", "-f", f"ref={REF_PREFIX}{number}", "-f", f"sha={sha}")
    if result.returncode == 0:
        return True
    if "Reference already exists" in result.stderr:
        return False
    sys.exit(result.stderr.strip())


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("number", type=int, nargs="?")
    number = parser.parse_args().number
    if number is not None and number < 1:
        parser.error("note numbers start at 1")

    # A ref has to point at a commit; which one does not matter.
    sha = gh_output(f"{REFS}/ref/heads/main", "--jq", ".object.sha").strip()
    raw = "Accept: application/vnd.github.raw+json"
    on_main = headings(gh_output(f"{REPO}/contents/{NOTES}", "-H", raw))
    on_main += entry_numbers(
        gh_output(f"{REPO}/contents/{ENTRIES}", "--jq", ".[].name").split()
    )

    local = headings((ROOT / NOTES).read_text(encoding="utf-8"))
    local += entry_numbers(path.name for path in (ROOT / ENTRIES).glob("*.md"))

    if number is not None:
        # A number this branch removed is still on main and needs its ref. One that
        # main gained after this branch left it is missing here too, and is taken.
        if number in on_main and (number in local or number not in numbers_at_fork(ROOT)):
            sys.exit(f"note {number} is already on main")
        if not reserve(number, sha):
            sys.exit(f"note {number} is already reserved")
    else:
        listed = gh_output(f"{REFS}/matching-refs/lrm/", "--paginate", "--jq", ".[].ref")
        number = max([*reserved(listed.split()), *on_main, *local]) + 1
        while not reserve(number, sha):
            number += 1
    print(number)


if __name__ == "__main__":
    main()
