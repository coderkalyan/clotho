# Dynamic domain specialization (built, then removed)

**Status: REMOVED** (2026-07). It landed as opt-in `--domain-spec` (thunk groups
only, reader-side dispatch, both bodies compiled eagerly), then was deleted with
its flag, config field, analysis, counters and test (`git log -- src/ir/`).
This is the record of why. Nothing in it is a live decision.

## Why it was removed

- It won only on the microbenchmark it was designed for (`xdomain`, 620 -> 131 ms,
  4.7x; 96% of the 2-state floor). A real core regressed (picorv32 +11% sim) and
  compile time rose 26% (both bodies eager). An opt-in flag nobody should enable
  is two divergent code paths to maintain, not a feature.
- **Root cause: it specialized ops but not storage.** The fast body still reads
  and writes 4-state storage, so each activation pays boundary conversions
  (`trunc` the must plane per load, `to_four` per store). For op-thin bodies
  that exceeds the op savings, since instcombine already folds the generic
  4-state path near 2-state via z-elision and demanded bits. picorv32's
  op-dense datapath blocks were ineligible (they assign `'bx` don't-cares), leaving
  only op-thin groups: the anti-shape.
- A static profitability gate (>= 64 ops, >= 8x store count) was tried and
  removed as a benchmark-tuned heuristic over two code paths.

## What it was

- Two bodies per eligible thunk group, the fast one lowered with every
  4-state value type reported as 2-state; same IR lowered twice, no cloning.
- **Reader-side guard**: each activation tests every tracked 4-state read-set
  word clean (`(mm ^ (mm >> W)) == 0`; z is encoded as x), short-circuiting to the
  generic body. Sound because eligibility forbids x generation mid-body. It
  replaced a write-side per-signal tag + dirty counter whose per-write retest was
  ~9% on picorv32; the guard measured +0.9% and improved xdomain (4.1x -> 4.7x).
- Eligibility was an allow-list: reject Div/Mod/Pow (clean inputs can yield x),
  dynamic selects and arrays, Call, runtime write-backs, strings, constants with
  x/z bits (casez wildcards); anything unlisted stays generic.

## If revisited

The way back to default-on is specializing storage, not ops: static never-x
inference (`never-x-inference.md`; proven-clean signals get native storage, no
runtime discriminant, but cannot cover transiently-x reset signals) or dynamic
2-state storage (per-signal clean bit, must-only fast store, reconstruct on
read; covers them but is a dual representation). Two narrow stores in place of
the packed store measured a regression: the win is in width/representation, not
store packing.
