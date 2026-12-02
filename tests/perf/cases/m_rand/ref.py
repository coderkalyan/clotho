#!/usr/bin/env python3
"""Independent reference for m_rand (see tb.sv).

Only distribution independent facts are checked. Per iteration: 5 $urandom* calls and 1
randomize() call = 6 calls; randomize() of a class without constraints always succeeds
(LRM 18.6.3: returns 1 when it assigns every rand variable); every value lies in its
declared range ($urandom_range with min > max swaps the arguments, LRM 18.9); so every
bad counter is 0, the degenerate-range sum is 7*N, and each sum lies in [n*lo, n*hi].

usage: ref.py [iters]     (default = tb.sv's)
"""
import sys


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 50000000
    print(f"m_rand done iters={n} calls={6 * n} randomize_ok={n} bad=0 range_sum_ok=1 "
          f"max_sum_ok=1 deg_sum={7 * n} rev_sum_ok=1 a_sum_ok=1 b_sum_ok=1 c_sum_ok=1")


main()
