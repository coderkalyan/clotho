#!/usr/bin/env python3
"""Independent reference for m_alloc (see tb.sv): the same object graph in Python.

Python's own collector decides nothing here: the checksum is a traversal of the ring
that the program keeps reachable, which is fixed by the program's semantics. `bad` is 0
because no live object is ever freed or altered by the program, which the in-run
verification (slot j holds iteration i - ((i-j) mod R) with its Small owner cycle intact)
confirms on the simulator side.

usage: ref.py [iters]     (default = tb.sv's)
"""
import sys

M = 0xFFFFFFFF
R = 64


class Medium:
    def __init__(self, i):
        self.id = i
        self.d0 = i
        self.d31 = i * 3
        self.s = None
        self.peer = None


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 30000000
    keep = [None] * R
    for i in range(n):
        m = Medium(i)
        m.s = 2 * i + 1
        m.peer = keep[(i + R - 1) % R]
        old = keep[i % R]
        if old is not None:
            old.peer = None
        keep[i % R] = m
    cs = 0
    for m in keep:
        if m is None:
            continue
        for x in (m.id, m.d0, m.d31, m.s):
            cs = (cs * 31 + (x & M)) & M
        cs = (cs * 31 + (m.peer.id & M) + 7) & M if m.peer is not None else (cs * 31 + 5) & M
    print(f"m_alloc done iters={n} allocs={4 * n} bad=0 cs={cs:08x}")


main()
