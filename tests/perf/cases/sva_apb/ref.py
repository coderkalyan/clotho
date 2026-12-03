#!/usr/bin/env python3
"""Independent model of the sva_apb bench: the transfers, the clock ticks they occupy, and the count
every checker property must reach. Written from the definitions below, not from any simulator.

usage: ref.py [--xfers N] [--inject]     print the two expected lines

Bus (APB3, LRM-independent protocol of the AMBA APB spec): a transfer is one setup tick
(psel=1, penable=0) then access ticks (psel=1, penable=1) until pready=1; the tick with pready is the
last. The slave (apb_slave.sv) has word registers at
    0x00 CTRL    RW   0 wait states
    0x04 DATA    RW   1 wait state
    0x08 STATUS  RO   0 wait states; reads the number of successful writes; a write gives pslverr
    0x0C SCRATCH RW   2 wait states
    >= 0x10      unmapped: 0 wait states, pslverr, reads 0
pslverr is high exactly in the pready tick of an erroring transfer. Unmapped read data is 0.

Stimulus. The master drives at the falling clock edge, the checker samples at the rising edge ("a
tick"). Reset is low for the first ticks; the first tick sampled with presetn=1 is tick 0 and is idle.
Then:
  directed (gap = idle ticks after the transfer):
      #  op addr  data        gap
      0  W  0x00  0xA5A5A5A5  0
      1  R  0x00              0
      2  W  0x04  0x0000BEEF  1
      3  R  0x04              0
      4  W  0x0C  0xC0FFEE00  2     (the injected one, see below)
      5  R  0x0C              0
      6  R  0x08              0     (STATUS: 3)
      7  W  0x08  0x00000001  1     (error: read-only)
      8  R  0x10              0     (error: unmapped)
      9  W  0xFC  0x12345678  3     (error: unmapped)
     10  R  0x08              0     (STATUS: 3)
  then N LCG transfers: s0 = 0x00C0FFEE; before each, s = (s*1664525 + 1013904223) mod 2^32 and
      top = s >> 29;  if top == 7: idx = 4 + ((s >> 16) % 60)   (unmapped)   else idx = (s >> 27) & 3
      wr = (s >> 26) & 1;  wdata = s ^ (s >> 13);  gap = (s >> 22) & 3;  addr = idx * 4
  After the last transfer 4 idle ticks, then the testbench ends at a falling edge.
With --inject (the case sva_apb_fail, -DINJECT): in directed transfer 4 (the first SCRATCH write) the
master flips bit 0 of pwdata after the first wait-state tick and keeps it; the slave stores that
value. That breaks `$stable(pwdata)` exactly once (the attempt started in the first wait tick).

Reported by the testbench:
  APB_TB_DONE xfers=X wr=W rd=R err=E rdsum=S mism=0
    X all transfers; W successful writes; R reads without error; E transfers with pslverr;
    S = sum over every read of (prdata ^ (xfer_index * 0x85EBCA6B)) mod 2^32 (index from 0).
Reported by the bound checker (final block): per property, the number of attempts that MATCH its
antecedent and consequent (what `cover property` on the same sequence counts) and the number of
failures of the assertion:
  APB_SVA ticks=T setup=.. stable=.. penable=.. rose=.. fell=.. err=.. bound=.. ctrl=.. data=..
          scratch=.. status=.. unmapped=.. fail=F
"""

import argparse

M32 = 0xFFFFFFFF
LCG_MUL, LCG_ADD = 1664525, 1013904223
ID_MIX = 0x85EBCA6B
WAITS = {0: 0, 1: 1, 2: 0, 3: 2}  # by register index; unmapped 0

DIRECTED = [  # (write, addr, data, gap)
    (1, 0x00, 0xA5A5A5A5, 0),
    (0, 0x00, 0, 0),
    (1, 0x04, 0x0000BEEF, 1),
    (0, 0x04, 0, 0),
    (1, 0x0C, 0xC0FFEE00, 2),
    (0, 0x0C, 0, 0),
    (0, 0x08, 0, 0),
    (1, 0x08, 0x1, 1),
    (0, 0x10, 0, 0),
    (1, 0xFC, 0x12345678, 3),
    (0, 0x08, 0, 0),
]
INJECT_AT = 4


def stream(n):
    yield from DIRECTED
    s = 0x00C0FFEE
    for _ in range(n):
        s = (s * LCG_MUL + LCG_ADD) & M32
        top = s >> 29
        idx = 4 + ((s >> 16) % 60) if top == 7 else (s >> 27) & 3
        yield ((s >> 26) & 1, idx * 4, s ^ (s >> 13), (s >> 22) & 3)


def run(n, inject):
    regs = {0: 0, 1: 0, 3: 0}
    nwr = 0
    tb = dict(xfers=0, wr=0, rd=0, err=0, rdsum=0)
    ticks = []  # one dict per tick sampled with presetn=1: the bus signals the checker sees
    idle = dict(psel=0, penable=0, pready=0, pslverr=0, addr=0, wr=0, wdata=0)
    ticks.append(dict(idle))  # tick 0
    for i, (wr, addr, wdata, gap) in enumerate(stream(n)):
        idx = addr >> 2
        mapped = idx <= 3
        ro_write = wr and idx == 2
        err = (not mapped) or ro_write
        waits = WAITS.get(idx, 0)
        cur = wdata
        flipped = inject and i == INJECT_AT
        ticks.append(dict(psel=1, penable=0, pready=0, pslverr=0, addr=addr, wr=wr, wdata=cur))
        for w in range(waits + 1):
            last = w == waits
            if flipped and w == 1:
                cur ^= 1  # the master flips pwdata after the first wait-state tick
            ticks.append(dict(psel=1, penable=1, pready=int(last), pslverr=int(last and err),
                              addr=addr, wr=wr, wdata=cur))
        tb["xfers"] += 1
        if err:
            tb["err"] += 1
        if wr and not err:
            tb["wr"] += 1
            regs[idx] = cur
            nwr += 1
        if not wr:
            data = 0 if err else (nwr if idx == 2 else regs[idx])
            tb["rd"] += 0 if err else 1
            tb["rdsum"] = (tb["rdsum"] + (data ^ ((i * ID_MIX) & M32))) & M32
        ticks.extend(dict(idle) for _ in range(gap))
    ticks.extend(dict(idle) for _ in range(4))
    return tb, ticks


def count(ticks, inject):
    """Attempt counts straight from the property definitions, tick by tick."""
    n = len(ticks)
    c = dict(ticks=n, setup=0, stable=0, penable=0, rose=0, fell=0, err=0, bound=0, ctrl=0,
             data=0, scratch=0, status=0, unmapped=0)
    fail = 0

    def at(t):
        return ticks[t] if 0 <= t < n else None

    for t in range(n):
        x = at(t)
        nxt, prv = at(t + 1), at(t - 1)
        setup = x["psel"] and not x["penable"]
        # p_setup_access: (psel && !penable) |=> (psel && penable)
        if setup and nxt is not None:
            if nxt["psel"] and nxt["penable"]:
                c["setup"] += 1
            else:
                fail += 1
        # p_stable_wait: (psel && penable && !pready) |=> stable(addr, wr, wdata) && penable
        if x["psel"] and x["penable"] and not x["pready"] and nxt is not None:
            if (nxt["addr"], nxt["wr"], nxt["wdata"]) == (x["addr"], x["wr"], x["wdata"]) and nxt["penable"]:
                c["stable"] += 1
            else:
                fail += 1
        # p_penable_psel: penable |-> psel ; cover (penable && psel)
        if x["penable"]:
            if x["psel"]:
                c["penable"] += 1
            else:
                fail += 1
        # p_rose: $rose(psel) |-> !penable
        if x["psel"] and not (prv["psel"] if prv else 0):
            if not x["penable"]:
                c["rose"] += 1
            else:
                fail += 1
        # p_fell: $fell(psel) |-> $fell(penable)
        if prv is not None and prv["psel"] and not x["psel"]:
            if prv["penable"] and not x["penable"]:
                c["fell"] += 1
            else:
                fail += 1
        # p_err_ready: pslverr |-> (psel && penable && pready)
        if x["pslverr"]:
            if x["psel"] and x["penable"] and x["pready"]:
                c["err"] += 1
            else:
                fail += 1
        # p_wait_bound: $rose(penable) |-> psel throughout (##[0:2] pready)
        if x["penable"] and not (prv["penable"] if prv else 0):
            ok = False
            for d in range(3):
                y = at(t + d)
                if y is None or not y["psel"]:
                    break
                if y["psel"] and y["pready"]:
                    ok = True
                    break
            if ok:
                c["bound"] += 1
            else:
                fail += 1
        # exact latency per register, from the setup tick
        if setup:
            idx = x["addr"] >> 2
            reg = {0: "ctrl", 1: "data", 2: "status", 3: "scratch"}.get(idx, "unmapped")
            waits = WAITS.get(idx, 0)
            ok = True
            for d in range(1, waits + 2):
                y = at(t + d)
                if y is None:
                    ok = None
                    break
                want_ready = d == waits + 1
                if not (y["penable"] and bool(y["pready"]) == want_ready):
                    ok = False
                    break
                if want_ready and reg == "unmapped" and not y["pslverr"]:
                    ok = False
            if ok:
                c[reg] += 1
            elif ok is False:
                fail += 1
    return c, fail


def lines(n, inject):
    tb, ticks = run(n, inject)
    c, fail = count(ticks, inject)
    l1 = (f"APB_TB_DONE xfers={tb['xfers']} wr={tb['wr']} rd={tb['rd']} err={tb['err']} "
          f"rdsum={tb['rdsum']} mism=0")
    keys = ["ticks", "setup", "stable", "penable", "rose", "fell", "err", "bound", "ctrl", "data",
            "scratch", "status", "unmapped"]
    l2 = "APB_SVA " + " ".join(f"{k}={c[k]}" for k in keys) + f" fail={fail}"
    return l1, l2


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--xfers", type=int, default=400000, help="LCG transfers after the directed ones")
    ap.add_argument("--inject", action="store_true")
    args = ap.parse_args()
    for line in lines(args.xfers, args.inject):
        print(line)


if __name__ == "__main__":
    main()
