#!/usr/bin/env python3
"""Reserve a number for a note in docs/LRM_NOTES.md and print it.

    reserve-lrm-note.py         the next free number
    reserve-lrm-note.py 275     that number, for a branch that already uses it

A number is reserved by creating the ref refs/lrm/<number> on GitHub. GitHub
refuses to create a ref that exists, so two branches cannot both get a number.
Needs `gh`, logged in with write access to the repository.
"""

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REFS = "repos/{owner}/{repo}/git"  # gh fills in the braces from the checkout.


def gh(*args):
    return subprocess.run(["gh", "api", *args], cwd=ROOT, capture_output=True, text=True)


def gh_lines(*args):
    result = gh(*args)
    if result.returncode != 0:
        sys.exit(result.stderr.strip())
    return result.stdout.split()


def reserve(number, sha):
    """True if this call created the ref, False if it already existed."""
    result = gh(f"{REFS}/refs", "-f", f"ref=refs/lrm/{number}", "-f", f"sha={sha}")
    if result.returncode == 0:
        return True
    if "Reference already exists" in result.stderr:
        return False
    sys.exit(result.stderr.strip())


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("number", type=int, nargs="?")
    number = parser.parse_args().number

    # A ref has to point at a commit; which one does not matter.
    [sha] = gh_lines(f"{REFS}/ref/heads/main", "--jq", ".object.sha")

    if number is not None:
        if not reserve(number, sha):
            sys.exit(f"note {number} is already reserved")
    else:
        refs = gh_lines(f"{REFS}/matching-refs/lrm/", "--paginate", "--jq", ".[].ref")
        notes = (ROOT / "docs" / "LRM_NOTES.md").read_text(encoding="utf-8")
        taken = [int(ref.rsplit("/", 1)[1]) for ref in refs]
        taken += map(int, re.findall(r"^## ([0-9]+)\. ", notes, re.MULTILINE))
        number = max(taken) + 1
        while not reserve(number, sha):
            number += 1
    print(number)


if __name__ == "__main__":
    main()
