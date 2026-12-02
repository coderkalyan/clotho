#!/usr/bin/env python3
"""Independent reference for m_mem_wide (pure Python, no simulator).

Models design.sv from its definition: a packed array `logic [4095:0][31:0] pk` (4096
elements of 32 bits, 131072 bits in one vector; element 0 is the least significant,
LRM 7.4.5 / 7.4.1), initialised to pk[i] = i*0x01010101 + 7, then OPS=16 operations per
clock edge, the stride cycling 1, 3, 17, 101 with the edge number (cyc & 3). One operation
(all 32-bit modulo 2**32, LRM 11.4.3; `byte` = 8-bit lane, offset b = 8*(cnt & 3)):
    idx = (idx + stride) & 4095
    pk[idx] = (acc ^ cnt) * 0x9E3779B1 + idx
    acc = acc * 5 + pk[idx]                    (read after write)
    j = (idx * 7 + 3) & 4095
    pk[j][b +: 8] = acc[15:8] ^ cnt[7:0]       (part-select write at a dynamic offset)
    acc = acc + pk[j]
    cnt += 1
After CYCLES edges the whole vector is folded: fold = 3 * fold + pk[i], i ascending,
from fold = 0.

usage: ref.py [CYCLES]   prints the testbench's final line.
"""
import sys

M = 0xFFFFFFFF
N = 4096
MASK = N - 1
OPS = 16
STRIDES = (1, 3, 17, 101)


def run(cycles):
    pk = [(i * 0x01010101 + 7) & M for i in range(N)]
    idx = acc = cnt = 0
    for cyc in range(cycles):
        stride = STRIDES[cyc & 3]
        for _ in range(OPS):
            idx = (idx + stride) & MASK
            pk[idx] = (((acc ^ cnt) * 0x9E3779B1) + idx) & M
            acc = (acc * 5 + pk[idx]) & M
            j = (idx * 7 + 3) & MASK
            b = 8 * (cnt & 3)
            lane = ((acc >> 8) & 0xFF) ^ (cnt & 0xFF)
            pk[j] = (pk[j] & ~(0xFF << b) & M) | (lane << b)
            acc = (acc + pk[j]) & M
            cnt += 1
    fold = 0
    for v in pk:
        fold = (fold * 3 + v) & M
    return cnt, acc, fold


if __name__ == "__main__":
    cycles = int(sys.argv[1]) if len(sys.argv) > 1 else 12000000
    cnt, acc, fold = run(cycles)
    print(f"m_mem_wide ops={cnt} acc={acc:08x} fold={fold:08x}")
