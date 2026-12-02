#!/usr/bin/env python3
"""Independent reference for m_mailbox: the dataflow of tb.sv as plain Python.

Every channel is a FIFO and every worker handles item a then item b, so a payload
entering worker 1 leaves worker procs-1 as hop(...hop(hop(x,1),2)...). The driver mixes
the two returning payloads into the checksum. No simulator is involved.

usage: ref.py [rounds_per_phase]     (default = tb.sv's MB_ROUNDS default)
"""
import sys

M = 0xFFFFFFFF


def hop(v, j):
    return (v * 1664525 + 1013904223 + j) & M


def main():
    q = int(sys.argv[1]) if len(sys.argv) > 1 else 10000000
    acc = 2166136261
    for phase_id, procs in enumerate((2, 2, 4, 4)):
        for t in range(q):
            a = (((t + 1) * 2654435761) & M) ^ ((phase_id << 28) & M)
            b = ((a << 3) & M) ^ (a >> 5) ^ t
            for j in range(1, procs):
                a, b = hop(a, j), hop(b, j)
            acc = ((acc ^ a) * 16777619) & M
            acc = ((acc ^ b) * 16777619) & M
    print(f"m_mailbox done rounds={4 * q} acc={acc:08x}")


main()
