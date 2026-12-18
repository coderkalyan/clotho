#!/usr/bin/env python3
"""Cut sv-tests logs down to a size the published HTML report can carry.

Usage: sv-tests-trim-logs.py LOGS_DIR LIMIT

A log longer than LIMIT bytes keeps its first and last LIMIT/2 bytes, cut at line
boundaries, and every `:key:` line in between, since sv-tests' report reads its
`:assert:` lines wherever they are (tools/logparser.py); one line marks the cut. The
header that names the test and its exit status sits at the top, so the verdicts the
report computes from a trimmed log are the ones it computes from the full log.

A trimmed log is written to a new file that replaces the old one, so a hard link
to the original (`cp -al`) still reads the full log.
"""

import os
import re
import sys
from pathlib import Path

KEY_LINE = re.compile(rb"^\s*:[a-z]+:")


def trim(path: Path, limit: int) -> bool:
    size = path.stat().st_size
    if size <= limit:
        return False
    half = limit // 2
    with path.open("rb") as f:
        head = f.read(half)
        head = head[: head.rfind(b"\n") + 1]
        f.seek(len(head))
        keys = []
        middle_end = size - half
        while f.tell() < middle_end:
            line = f.readline()
            if not line:
                break
            if KEY_LINE.match(line):
                keys.append(line)
        tail_start = f.tell()
        tail = f.read()
    omitted = tail_start - len(head) - sum(len(k) for k in keys)
    marker = f"\n[... {omitted} bytes of output omitted from this log by the clotho CI ...]\n\n".encode()
    tmp = path.with_name(path.name + ".trim")
    with tmp.open("wb") as out:
        out.write(head)
        out.writelines(keys)
        out.write(marker)
        out.write(tail)
    os.replace(tmp, path)
    return True


def main() -> int:
    logs, limit = Path(sys.argv[1]), int(sys.argv[2])
    trimmed = [p for p in sorted(logs.rglob("*.log")) if trim(p, limit)]
    for p in trimmed:
        print(f"trimmed {p.relative_to(logs)}")
    print(f"{len(trimmed)} logs trimmed to about {limit} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
