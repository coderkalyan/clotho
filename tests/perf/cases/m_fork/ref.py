#!/usr/bin/env python3
"""Independent reference for m_fork (see tb.sv).

Within each fork group the children's bodies run in increasing delay order (LRM 9.6:
the delays are distinct, so the completion order is total). join_any resumes after the
#1 child; disable fork kills the #5 child before it runs, so its mix is never applied.
join_none children (#1, #2) are awaited by wait fork.

usage: ref.py [iters]     (default = tb.sv's)
"""
import sys

M = 0xFFFFFFFF


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 5000000
    acc = 2166136261
    for i in range(n):
        for c in (1, 2, 3):
            acc = (acc * 5 + c + (i & 7)) & M
        acc = (acc * 7 + 100 + (i & 3)) & M
        acc = (acc * 13 + 3) & M
        acc = (acc * 17 + 5) & M
    print(f"m_fork done iters={n} acc={acc:08x} slow=0")


main()
