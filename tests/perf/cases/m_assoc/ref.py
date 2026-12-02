#!/usr/bin/env python3
"""Independent reference for m_assoc (pure Python, no simulator).

Models design.sv from its definition with Python dict / list. All arithmetic is 32-bit
modulo 2**32 (LRM 11.4.3). Semantics relied on: associative-array assignment inserts or
overwrites, exists() tests membership, delete(key) of an absent key does nothing
(LRM 7.9.2, 7.9.3, 7.9.6); `new[n](src)` copies min(n, size) elements and zero-fills the
rest, `new[n]` zero-fills all (LRM 7.5.1; the element type is a 2-state `bit [31:0]`);
queue push_back / pop_front / insert / delete(i) (LRM 7.10.2).

One transaction t (x = xorshift32 state, advanced first):
    ki = x & 1023; ks = (x >> 10) & 255; kd = (x >> 18) & 1023; ks2 = (ks + 17) & 255
    aa_i[ki] = x ^ t
    acc = acc * 31 + (aa_i[kd] if kd in aa_i else 0xFFFF)
    aa_s["key_<ks>"] = t
    acc ^= aa_s["key_<ks2>"] if present else 0x5555
    if x[29:28] == 0: delete aa_i[kd]
    if x[31:30] == 0: delete aa_s["key_<ks2>"]
    dyn[t % len(dyn)] = x;  acc += dyn[(7 * t) % len(dyn)]
    if t % 256 == 255: dyn = new[16 + (t >> 8) % 48]
    elif t % 16 == 15: dyn = new[16 + (t >> 4) % 48](dyn)
    q.push_back(x); if len(q) > 64: acc = acc * 3 + q.pop_front()
    if x[4:0] == 1: q.insert(1, x ^ t)
    if x[9:5] == 2 and len(q) > 2: q.delete(((x >> 10) % len(q)))
After the last transaction the sums of all aa_i values, all aa_s values and all queue
elements, and the four sizes, are printed.

usage: ref.py [TXNS]   prints the testbench's final line.
"""
import sys

M = 0xFFFFFFFF
SEED = 0x1B873593


def xs(x):
    x ^= (x << 13) & M
    x ^= x >> 17
    x ^= (x << 5) & M
    return x


def run(txns):
    x = SEED
    acc = 0
    aa_i, aa_s = {}, {}
    dyn = [0] * 16
    q = []
    for t in range(txns):
        x = xs(x)
        ki, ks, kd = x & 1023, (x >> 10) & 255, (x >> 18) & 1023
        ks2 = (ks + 17) & 255
        aa_i[ki] = x ^ t
        acc = (acc * 31 + aa_i.get(kd, 0xFFFF)) & M
        aa_s[f"key_{ks}"] = t
        acc ^= aa_s.get(f"key_{ks2}", 0x5555)
        if (x >> 28) & 3 == 0:
            aa_i.pop(kd, None)
        if (x >> 30) & 3 == 0:
            aa_s.pop(f"key_{ks2}", None)
        n = len(dyn)
        dyn[t % n] = x
        acc = (acc + dyn[(7 * t) % n]) & M
        if t % 256 == 255:
            dyn = [0] * (16 + (t >> 8) % 48)
        elif t % 16 == 15:
            m = 16 + (t >> 4) % 48
            dyn = (dyn + [0] * m)[:m]
        q.append(x)
        if len(q) > 64:
            acc = (acc * 3 + q.pop(0)) & M
        if x & 31 == 1:
            q.insert(1, x ^ t)
        if (x >> 5) & 31 == 2 and len(q) > 2:
            del q[(x >> 10) % len(q)]
    return (acc, len(aa_i), len(aa_s), len(dyn), len(q),
            sum(aa_i.values()) & M, sum(aa_s.values()) & M, sum(q) & M)


if __name__ == "__main__":
    txns = int(sys.argv[1]) if len(sys.argv) > 1 else 12000000
    acc, na, ns, nd, nq, sa, ss, sq = run(txns)
    print(f"m_assoc txns={txns} acc={acc:08x} ai={na} as={ns} dyn={nd} q={nq} "
          f"sum={sa:08x} {ss:08x} {sq:08x}")
