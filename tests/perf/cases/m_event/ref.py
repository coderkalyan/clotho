#!/usr/bin/env python3
"""Independent reference for m_event (pure Python, no simulator).

Each ping-pong pair completes ROUNDS round trips. Trip i: the initiator sets
ping_data = 7*i + 1 (32-bit), triggers `ping`; the responder, after waiting #1, answers
pong_data = 3*ping_data + 5 (32-bit) and triggers `pong`; the initiator folds it:
acc = 31*acc + pong_data (mod 2**32, LRM 11.4.3), starting from acc = MODE + 1.
The value is independent of the event kind used to wait (@e or wait(e.triggered), LRM 9.4.2
and 15.5.3): each trigger is separated from the next waiter's arrival by a time step, so
no interleaving allowed by LRM 4.7 can lose a wakeup.

usage: ref.py [ROUNDS]   prints the testbench's final line.
"""
import sys

M = 0xFFFFFFFF


def pair(mode, rounds):
    acc = mode + 1
    for i in range(rounds):
        ping = (7 * i + 1) & M
        pong = (3 * ping + 5) & M
        acc = (acc * 31 + pong) & M
    return acc


if __name__ == "__main__":
    rounds = int(sys.argv[1]) if len(sys.argv) > 1 else 10000000
    a = [pair(m, rounds) for m in range(3)]
    print(f"m_event trips={3 * rounds} acc={a[0]:08x} {a[1]:08x} {a[2]:08x}")
