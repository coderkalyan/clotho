"""The LRM note numbers and the git refs that reserve them.

A note is a section of docs/LRM_NOTES.md, an entry docs/lrm/<number>.md, or both.
"""

import re
import subprocess

NOTES = "docs/LRM_NOTES.md"
ENTRIES = "docs/lrm"
REF_PREFIX = "refs/lrm/"
HEADING = re.compile(r"^## ([0-9]+)\. ", re.MULTILINE)


def headings(text):
    return [int(number) for number in HEADING.findall(text)]


def entry_numbers(names):
    """The numbers among the names or paths of the files of docs/lrm/."""
    stems = (name.rsplit("/", 1)[-1].removesuffix(".md") for name in names)
    return [int(stem) for stem in stems if stem.isdecimal()]


def git(root, *args):
    command = ["git", "-C", str(root), *args]
    return subprocess.run(command, check=True, capture_output=True, text=True).stdout


def numbers_at_fork(root):
    """The note numbers where this branch left origin/main."""
    fork = git(root, "merge-base", "origin/main", "HEAD").strip()
    names = git(root, "ls-tree", "--name-only", fork, f"{ENTRIES}/").split()
    numbers = set(headings(git(root, "show", f"{fork}:{NOTES}")))
    return numbers | set(entry_numbers(names))


def reserved(refs):
    return {int(ref.removeprefix(REF_PREFIX)) for ref in refs}
