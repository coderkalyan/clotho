#!/usr/bin/env python3
"""Independent reference for m_sem (see tb.sv).

Phase 1: the single token visits processes 0,1,2,3,0,... (one key in the whole ring),
so process id's r-th acquisition is the (r*4+id)-th event; the hash is order dependent
and evaluated in that order. Phase 2: sum over (id+1)*(r+1) is commutative, the section
count is 4*R2, and a one-key semaphore admits one process at a time (LRM 15.3), so the
maximum occupancy is 1.

usage: ref.py [R1 [R2]]     (defaults = tb.sv's)
"""
import sys

M = 0xFFFFFFFF
N = 4


def main():
    r1 = int(sys.argv[1]) if len(sys.argv) > 1 else 20000000
    r2 = int(sys.argv[2]) if len(sys.argv) > 2 else 20000000
    acc = 2166136261
    for r in range(r1):
        for i in range(N):
            acc = ((acc ^ (i + 1 + 16 * (r & 15))) * 16777619) & M
    # sum_{i<N} sum_{r<r2} (i+1)(r+1) = (N(N+1)/2) * (r2(r2+1)/2); the order does not matter
    s2 = (N * (N + 1) // 2) * (r2 * (r2 + 1) // 2) & M
    print(f"m_sem done passes={N * r1} acc1={acc:08x} sections={N * r2} sum2={s2:08x} maxin=1")


main()
