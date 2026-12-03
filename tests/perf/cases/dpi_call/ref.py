#!/usr/bin/env python3
"""Independent reference for the dpi_call case (pure Python; no simulator is involved).

The testbench (tb.sv) runs CYCLES clock edges. On every edge, in this order:

  1. CALLS times:  x   = dpi_step(x)                  x starts at 1
                   acc = (acc * 31) ^ x               32-bit wraparound (11.6.1: the
                                                      expression is 32 bits wide, unsigned)
  2. s   = dpi_pick(key[n & 15])                      n = edges completed before this one,
                                                      key[k] = "key<k>" (decimal k)
     acc = (acc * 31) ^ len(s) ^ s[0]                 s[0] is the first character's code

acc starts at 0x811c9dc5 (the FNV-1a offset basis, an arbitrary seed). After the last edge
the testbench prints
    DPI_CALL cycles=<CYCLES> int_calls=<CALLS*CYCLES> str_calls=<CYCLES> acc=<8 hex digits>

dpi_step and dpi_pick are defined by dpi.c; this file restates their definitions:
  dpi_step(x) = x * 1664525 + 1013904223 (mod 2^32)         Numerical Recipes LCG
  dpi_pick(s) = NAMES[fnv1a32(s) & 7]                       FNV-1a, 32 bit (Fowler-Noll-Vo:
                offset basis 2166136261, prime 16777619, xor the byte, then multiply)

usage: ref.py [--cycles N] [--calls K]      print the expected final line
       ref.py --selftest                    also compare both functions against a C build of dpi.c
                                            (gcc, run by the caller under its own sandbox)
"""
import argparse
import ctypes
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
M32 = 0xFFFFFFFF
DEFAULT_CYCLES = 2_000_000
DEFAULT_CALLS = 8
NAMES = ["alpha", "bravo", "charlie", "delta", "echo", "foxtrot", "golf", "hotel"]


def step(x):
    return (x * 1664525 + 1013904223) & M32


def fnv1a32(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & M32
    return h


def pick(s):
    return NAMES[fnv1a32(s.encode()) & 7]


def expect(cycles, calls):
    # key[k] -> (len, first char) of the string dpi_pick returns for it.
    folded = []
    for k in range(16):
        r = pick(f"key{k}")
        folded.append(len(r) ^ ord(r[0]))
    x = 1
    acc = 0x811C9DC5
    for n in range(cycles):
        for _ in range(calls):
            x = step(x)
            acc = ((acc * 31) & M32) ^ x
        acc = ((acc * 31) & M32) ^ folded[n & 15]
    return (f"DPI_CALL cycles={cycles} int_calls={calls * cycles} str_calls={cycles} "
            f"acc={acc:08x}")


def selftest():
    """Check the two restated definitions against dpi.c compiled with gcc (not a simulator)."""
    with tempfile.TemporaryDirectory() as tmp:
        so = Path(tmp) / "dpi.so"
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", str(HERE / "dpi.c"), "-o", str(so)],
                       check=True)
        lib = ctypes.CDLL(str(so))
        lib.dpi_step.argtypes = [ctypes.c_int]
        lib.dpi_step.restype = ctypes.c_int
        lib.dpi_pick.argtypes = [ctypes.c_char_p]
        lib.dpi_pick.restype = ctypes.c_char_p
        x = 1
        for i in range(100000):
            want = step(x)
            got = lib.dpi_step(x - (1 << 32) if x >= 1 << 31 else x) & M32
            assert got == want, f"dpi_step({x}): C {got:#x}, model {want:#x}"
            x = want
        for k in range(256):
            s = f"key{k}"
            assert lib.dpi_pick(s.encode()).decode() == pick(s), f"dpi_pick({s!r})"
    print("selftest ok: dpi_step on 100000 chained values, dpi_pick on key0..key255")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cycles", type=int, default=DEFAULT_CYCLES)
    ap.add_argument("--calls", type=int, default=DEFAULT_CALLS)
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args()
    if args.selftest:
        selftest()
    print(expect(args.cycles, args.calls))


if __name__ == "__main__":
    sys.exit(main())
