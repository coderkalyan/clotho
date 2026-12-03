#!/usr/bin/env python3
"""Independent model of the cov_monitor bench: exact hit counts of the covergroup's bins.

usage: ref.py [--txns N]       print the two expected lines

Written from the bin definitions (LRM 19.5, 19.6) and the stimulus below, not from any simulator.

Stimulus: N transactions from the LCG  s0 = 0x5EED0001,  s = (s*1664525 + 1013904223) mod 2^32
before each one;
    addr = s >> 24            (8 bits)
    op   = (s >> 22) & 3      (0 rd, 1 wr, 2 rmw, 3 atomic)
    len  = (s >> 18) & 15
    r    = (s >> 13) & 15;    resp = 1 if r == 0, 2 if r == 1, 3 if r == 2, else 0
The testbench samples the covergroup once per transaction.

Covergroup (the testbench's, and the definition this model implements):
  cp_addr  lo {[0:63]}  mid {[64:191]}  hi {[192:255]}  ignore {[250:255]}
             19.5.5: a sampled value that lies in an ignore bin is excluded; it hits no bin
  cp_op    rd {0} wr {1} rmw {2} atomic {3}  rd_wr (0=>1)  wr_rd (1=>0)  seq123 (1=>2=>3)
             19.5.2: a transition bin counts each completion of its sequence over consecutive samples
             of the coverpoint (no completion at the first sample); the three sequences have no
             self-overlap, so every completion is counted once
  cp_opv   rd {0} wr {1} rmw {2} atomic {3}                       (value bins only, for the crosses)
  cp_len   single {1}  few {[2:4]}  mlen[] {[5:8]} = mlen[5] .. mlen[8]  many {[9:15]}  ignore {0}
  cp_resp  okay {0}  err {[1:3]}
  x_op_resp  cross cp_opv, cp_resp                                (4 x 2 = 8 bins)
  x_len_op   cross cp_len, cp_opv  ignore_bins {binsof(cp_len.single) && binsof(cp_opv.atomic)}
                                                                  (7 x 4 - 1 = 27 bins)
  19.6: a cross bin counts a sample on which both its coverpoint bins are hit.
Total bins: 3 + 7 + 4 + 7 + 2 + 8 + 27 = 58 (ignore bins are not counted, 19.11.1).

Lines printed by the testbench (COV_CG is the covergroup's own get_inst_coverage(covered, total):
instances with option.at_least = K, covered = bins with at least K hits):
  COV_BINS n=N addr=lo,mid,hi,ign op=... trans=... len=... resp=... x_op_resp=... x_len_op=...
  COV_CG K=covered/total ...
"""

import argparse

M32 = 0xFFFFFFFF
LCG_MUL, LCG_ADD = 1664525, 1013904223
THRESHOLDS = (1, 100, 1000, 2000, 3000)

LEN_BINS = [("single", range(1, 2)), ("few", range(2, 5)), ("mlen5", range(5, 6)), ("mlen6", range(6, 7)),
            ("mlen7", range(7, 8)), ("mlen8", range(8, 9)), ("many", range(9, 16))]
OPV = ["rd", "wr", "rmw", "atomic"]
RESP = [("okay", range(0, 1)), ("err", range(1, 4))]


def txns(n):
    s = 0x5EED0001
    for _ in range(n):
        s = (s * LCG_MUL + LCG_ADD) & M32
        r = (s >> 13) & 15
        yield s >> 24, (s >> 22) & 3, (s >> 18) & 15, 1 if r == 0 else 2 if r == 1 else 3 if r == 2 else 0


def model(n):
    h = {}

    def hit(name):
        h[name] = h.get(name, 0) + 1

    prev = None
    prev2 = None
    for addr, op, ln, resp in txns(n):
        # cp_addr
        if addr >= 250:
            hit("addr_ign")
        elif addr <= 63:
            hit("addr_lo")
        elif addr <= 191:
            hit("addr_mid")
        else:
            hit("addr_hi")
        # cp_op: value bins, then transitions over consecutive samples
        hit("op_" + OPV[op])
        if prev is not None:
            if (prev, op) == (0, 1):
                hit("t_rd_wr")
            if (prev, op) == (1, 0):
                hit("t_wr_rd")
        if prev2 is not None and (prev2, prev, op) == (1, 2, 3):
            hit("t_seq123")
        prev2, prev = prev, op
        # cp_len and crosses
        lbin = None if ln == 0 else next(name for name, rng in LEN_BINS if ln in rng)
        if ln == 0:
            hit("len_ign")
        else:
            hit("len_" + lbin)
        rbin = next(name for name, rng in RESP if resp in rng)
        hit("resp_" + rbin)
        hit(f"x_op_resp_{OPV[op]}_{rbin}")
        if lbin is not None and not (lbin == "single" and OPV[op] == "atomic"):
            hit(f"x_len_op_{lbin}_{OPV[op]}")
    return h


def bins(h):
    """Every counted bin (ignore bins excluded) with its hit count, 0 when never hit."""
    out = []
    out += [f"addr_{b}" for b in ("lo", "mid", "hi")]
    out += [f"op_{o}" for o in OPV] + ["t_rd_wr", "t_wr_rd", "t_seq123"]
    out += [f"opv_{o}" for o in OPV]
    out += [f"len_{name}" for name, _ in LEN_BINS]
    out += [f"resp_{name}" for name, _ in RESP]
    out += [f"x_op_resp_{o}_{r}" for o in OPV for r, _ in RESP]
    out += [f"x_len_op_{name}_{o}" for name, _ in LEN_BINS for o in OPV
            if not (name == "single" and o == "atomic")]
    return {b: h.get(b.replace("opv_", "op_"), 0) if b.startswith("opv_") else h.get(b, 0) for b in out}


def lines(n):
    h = model(n)
    b = bins(h)
    assert len(b) == 58, len(b)
    g = lambda k: h.get(k, 0)
    l1 = (f"COV_BINS n={n}"
          f" addr={g('addr_lo')},{g('addr_mid')},{g('addr_hi')},{g('addr_ign')}"
          f" op={','.join(str(g('op_' + o)) for o in OPV)}"
          f" trans={g('t_rd_wr')},{g('t_wr_rd')},{g('t_seq123')}"
          f" len={','.join(str(g('len_' + name)) for name, _ in LEN_BINS)},{g('len_ign')}"
          f" resp={g('resp_okay')},{g('resp_err')}"
          f" x_op_resp={','.join(str(g(f'x_op_resp_{o}_{r}')) for o in OPV for r, _ in RESP)}"
          f" x_len_op={g('x_len_op_single_rd')},{g('x_len_op_few_wr')},{g('x_len_op_mlen7_rmw')},"
          f"{g('x_len_op_many_atomic')},{sum(v for k, v in b.items() if k.startswith('x_len_op_'))}")
    l2 = "COV_CG " + " ".join(f"{k}={sum(1 for v in b.values() if v >= k)}/{len(b)}" for k in THRESHOLDS)
    return l1, l2


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--txns", type=int, default=30000)
    args = ap.parse_args()
    for line in lines(args.txns):
        print(line)


if __name__ == "__main__":
    main()
