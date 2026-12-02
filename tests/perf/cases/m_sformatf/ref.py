#!/usr/bin/env python3
"""Independent reference for m_sformatf (see tb.sv).

Formats follow the LRM: %0d minimal decimal; %d of a 32-bit unsigned pads to the width
of its largest value (10 digits, space padded; LRM 21.2.1.2); %h of a 32-bit value is 8
lowercase hex digits and %0h drops leading zeros; %s is the string; %0t is $time scaled
to the $timeformat units (here ns, precision 0, suffix "ns"). Iteration i runs at i ns.

usage: ref.py [iters]     (default = tb.sv's)
"""
import sys

M = 0xFFFFFFFF
NAMES = ("alpha", "be", "gamma_x", "d")


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 5000000
    lens = 0
    cs = 0
    for i in range(n):
        v = (i * 2654435761) & M
        name = NAMES[i & 3]
        s1 = f"{i}:{v:08x}:{name}:{i}ns"
        s2 = f"[{v:10d}|{v >> 3:x}|{-i}]"
        s3 = f"{name}/{i}"
        s4 = s1 + "|" + s2 + "|" + s3
        lens += len(s1) + len(s2) + len(s3) + len(s4)
        if i % 7 == 0:
            for ch in s4.encode():
                cs = (cs * 31 + ch) & M
    print(f"m_sformatf done iters={n} lens={lens} cs={cs:08x}")


main()
