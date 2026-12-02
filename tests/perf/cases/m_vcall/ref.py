#!/usr/bin/env python3
"""Independent reference for m_vcall (pure Python, no simulator).

Models design.sv from its arithmetic definition: all values are 32-bit unsigned and wrap
modulo 2**32 (LRM 11.3.1 / 11.4.3: unsigned vector arithmetic is modulo 2**width).
Virtual dispatch (LRM 8.20) selects the method of the object's constructed type; `super.f`
(LRM 8.15) calls the parent's implementation statically.

usage: ref.py [CYCLES [CALLS_PER_CYCLE]]   prints the testbench's final line.
ref.c repeats the same arithmetic for the full-size run (ref.py is too slow there).
"""
import sys

M = 0xFFFFFFFF
NOBJ = 24
NTYPES = 12


def rotl5(t):
    return ((t << 5) | (t >> 27)) & M


# f_<type>(x, salt): the effective implementation of the class chain
def c0(x, s):
    return (x * 3 + s) & M


def c1(x, s):
    return c0(x, s) ^ (x >> 3)


def c2a(x, s):
    return (c1(x, s) + (x << 5)) & M


def c2b(x, s):
    return (c1(x, s) - 0x9E37) & M


def l0(x, s):
    return c2a(x, s) ^ s


def l1(x, s):
    return (c2a(x, s) + s * x) & M


def l2(x, s):
    return rotl5(c2a(x, s))


def l3(x, s):  # inherits c2a::f unchanged
    return c2a(x, s)


def l4(x, s):
    return c2b(x, s) ^ ((x << 7) & M)


def l5(x, s):
    return rotl5(c2b(x, s))


def l6(x, s):
    return (c2b(x, s) + s) & M


def l7(x, s):
    return ~c2b(x, s) & M


TYPES = [c0, c1, c2a, c2b, l0, l1, l2, l3, l4, l5, l6, l7]


def run(cycles, per_cycle):
    salts = [(i * 0x9E3779B1 + 12345) & M for i in range(NOBJ)]
    funcs = [TYPES[i % NTYPES] for i in range(NOBJ)]
    acc = 1
    cnt = 0
    for _ in range(cycles * per_cycle):
        i = cnt % NOBJ
        v = funcs[i]((acc ^ cnt) & M, salts[i])
        acc = (acc * 31 + v) & M
        cnt += 1
    return acc, cnt


if __name__ == "__main__":
    cycles = int(sys.argv[1]) if len(sys.argv) > 1 else 200000
    per = int(sys.argv[2]) if len(sys.argv) > 2 else 32
    acc, cnt = run(cycles, per)
    print(f"m_vcall calls={cnt} acc={acc:08x}")
