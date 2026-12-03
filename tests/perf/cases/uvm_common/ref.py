#!/usr/bin/env python3
"""Independent model of the UVM agent benches (uvm_agent_small, uvm_agent_scale).

usage: ref.py --agents N --txns M          print the expected final report line
       ref.py --agents N --txns M --counts print the per-kind counts too

Written from the bench's definitions (gen.py header), not from any simulator's output.

Definitions
  agent a (0 <= a < N) owns one 16 x 32-bit register file, all zero at time 0, and a sequence
  of M items. Item i of agent a has the global id  id = a*M + i  and comes from the LCG
      s0 = ((a + 1) * 0x9E3779B1) mod 2^32
      s  = (s * 1664525 + 1013904223) mod 2^32            (before each item, Numerical Recipes)
      addr  = s >> 28            (top 4 bits)
      wr    = (s >> 27) & 1      (1: write, 0: read)
      wdata = s ^ (s >> 11)
  A write stores  xf(wdata, addr) = ((wdata ^ (wdata >> 7)) + addr + 77) mod 2^32  at addr.
  A read returns the stored word (0 for a never-written register).
  Every item contributes  ((wdata if wr else rdata) ^ (id * 0x85EBCA6B)) mod 2^32  to `sum`
  (a mod-2^32 total, so the order in which agents are scored does not matter).
Final line (printed by the scoreboard's report_phase):
  UVM_AGENT_DONE agents=N txns=T reads=R writes=W sum=S errors=0
"""

import argparse

M32 = 0xFFFFFFFF
LCG_MUL = 1664525
LCG_ADD = 1013904223
SEED_MUL = 0x9E3779B1
ID_MIX = 0x85EBCA6B
XF_ADD = 77


def xf(d, a):
    return (((d ^ (d >> 7)) + a + XF_ADD)) & M32


def expect(agents, txns):
    reads = writes = 0
    total = 0
    for a in range(agents):
        s = ((a + 1) * SEED_MUL) & M32
        mem = [0] * 16
        for i in range(txns):
            s = (s * LCG_MUL + LCG_ADD) & M32
            addr = s >> 28
            wr = (s >> 27) & 1
            wdata = s ^ (s >> 11)
            tid = a * txns + i
            if wr:
                mem[addr] = xf(wdata, addr)
                word = wdata
                writes += 1
            else:
                word = mem[addr]
                reads += 1
            total = (total + (word ^ ((tid * ID_MIX) & M32))) & M32
    return (f"UVM_AGENT_DONE agents={agents} txns={agents * txns} reads={reads} "
            f"writes={writes} sum={total} errors=0")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--agents", type=int, required=True)
    ap.add_argument("--txns", type=int, required=True, help="items per agent")
    args = ap.parse_args()
    print(expect(args.agents, args.txns))


if __name__ == "__main__":
    main()
