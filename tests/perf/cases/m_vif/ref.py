#!/usr/bin/env python3
"""Independent reference for m_vif (pure Python, no simulator).

Cycle model of design.sv, from its definition. At each rising clock edge e = 1..CYCLES all
reads see the values from before the edge, all writes are nonblocking and become visible
after it (LRM 4.5 active/NBA regions, 10.4.2, 25.9 virtual-interface access), so the
monitor and the driver are order independent:
  monitor: samples (addr, data, valid) as driven at edge e-1 (all zero before edge 1);
           ack <= valid; if valid: acc = 33*acc + (addr ^ data); nvalid += 1
  driver:  acks += ack (the ack from before this edge); s = xorshift32(s);
           addr <= s; data <= s*0x01000193 ^ 0xDEADBEEF; valid <= (s[2:0] != 0)
All arithmetic is 32-bit modulo 2**32 (LRM 11.4.3).

usage: ref.py [CYCLES]   prints the testbench's final line.
"""
import sys

M = 0xFFFFFFFF
SEED = 0x2545F491


def run(cycles):
    s = SEED
    addr = data = valid = ack = 0
    acc, nvalid, acks = 1, 0, 0
    for _ in range(cycles):
        n_ack = valid
        if valid:
            acc = (acc * 33 + (addr ^ data)) & M
            nvalid += 1
        acks += ack
        s ^= (s << 13) & M
        s ^= s >> 17
        s ^= (s << 5) & M
        addr, data, valid = s, ((s * 0x01000193) & M) ^ 0xDEADBEEF, int((s & 7) != 0)
        ack = n_ack
    return nvalid, acc, acks


if __name__ == "__main__":
    cycles = int(sys.argv[1]) if len(sys.argv) > 1 else 20000000
    nvalid, acc, acks = run(cycles)
    print(f"m_vif nvalid={nvalid} acc={acc:08x} acks={acks}")
