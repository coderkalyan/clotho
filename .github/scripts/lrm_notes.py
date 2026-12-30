"""The note numbers of docs/LRM_NOTES.md and the git refs that reserve them."""

import re

NOTES = "docs/LRM_NOTES.md"
REF_PREFIX = "refs/lrm/"
HEADING = re.compile(r"^## ([0-9]+)\. ", re.MULTILINE)


def headings(text):
    return [int(number) for number in HEADING.findall(text)]


def reserved(refs):
    return {int(ref.removeprefix(REF_PREFIX)) for ref in refs}
