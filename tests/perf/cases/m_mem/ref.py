#!/usr/bin/env python3
"""Independent reference for m_mem (pure Python, no simulator).

Models design.sv from its definition: a 2**16-word memory initialised to i*0x01010101 + 7
(32-bit), then OPS=16 operations per clock edge, the stride cycling 1, 3, 17, 101 with the
edge number (cyc & 3). One operation, all arithmetic 32-bit modulo 2**32 (LRM 11.4.3):
    idx = (idx + stride) & MASK
    mem[idx] = (acc ^ cnt) * 0x9E3779B1 + idx
    acc = acc * 5 + mem[idx]                (read after write)
    acc = acc + mem[(idx * 7 + 3) & MASK]   (read of an address written earlier or initial)
    cnt += 1
After CYCLES edges the whole memory is folded: fold = 3 * fold + mem[i] for i ascending,
from fold = 0.

usage: ref.py [CYCLES]   prints the testbench's final line.
"""
import sys

M = 0xFFFFFFFF
N = 1 << 16
MASK = N - 1
OPS = 16
STRIDES = (1, 3, 17, 101)


def run(cycles):
    mem = [(i * 0x01010101 + 7) & M for i in range(N)]
    idx = acc = cnt = 0
    for cyc in range(cycles):
        stride = STRIDES[cyc & 3]
        for _ in range(OPS):
            idx = (idx + stride) & MASK
            mem[idx] = (((acc ^ cnt) * 0x9E3779B1) + idx) & M
            acc = (acc * 5 + mem[idx]) & M
            acc = (acc + mem[(idx * 7 + 3) & MASK]) & M
            cnt += 1
    fold = 0
    for v in mem:
        fold = (fold * 3 + v) & M
    return cnt, acc, fold


if __name__ == "__main__":
    cycles = int(sys.argv[1]) if len(sys.argv) > 1 else 12000000
    cnt, acc, fold = run(cycles)
    print(f"m_mem ops={cnt} acc={acc:08x} fold={fold:08x}")
