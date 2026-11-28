# What scheduling costs (measured)

The per-activation cost of the event-driven engine, measured rather than
estimated, and the one design that would remove most of the NBA share of it.
clock-wave.md estimated the scheduling share at ~1%; this is the profile that
document asked for before anything was built (its §7).

Measured 2026-08-23, Release + LLVM 22, AMD Ryzen 5 7640U, min of 3, on the
tree before comb groups became one per instance (comb-fusion.md). Reproduce the
cost model with `bench-sched/cost_model.py`; each family is a matched A/B pair
whose arms differ only in the mechanism under test, and the figure is the slope
of retired instructions against the parameter, so compile time and startup
cancel exactly.

## 1. One activation

Per activation (map in clock-wave.md §1; the code is `emit_active_run`,
ir/llvm/Scheduler.cpp):

- the writer's blocking store computes edge facts inline
  (`service_snapshot`, `emit_edge_facts`) and scans the static bucket for the
  signal and edge (`emit_static_scan_rt`): per entry a handle load, a
  flag-pointer load, a flag load, a compare, and on a wake a ring push plus a
  flag store;
- the drain pops the handle, tests bit 0, and calls or resumes (the
  `active.thunk` block of `emit_active_run`);
- the body runs its fusion group's members and clears the shared wake word on
  the way out (one `store i64 0` per emission path, commented `re-arm: ready to
  be woken`).

### 1.1 Cost per site

| mechanism | instructions | flat over |
|---|---|---|
| process activation round trip — bucket entry, push, flag set, pop, tag test, indirect call, flag clear, prologue, and the operand reloads a fused body would forward | **65** | n = 8..64 (72.2 / 67.8 / 65.8 / 64.9) |
| blocking store to a signal with waiters — pre-store load, `emit_edge_facts`, per-bucket branch, one-entry scan | **33** | n = 2..64 (33.41 / 32.97 / 33.03 / 33.02 / 33.00) |
| NBA, per straight-line block per activation — `nba_block_enqueue`, chain, commit call, musttail, `nba.check` | **~38** | fit over n = 2..32 |
| NBA, per signal — shadow store, commit load/store/compare (**plus the 33 above** when the target has waiters) | **~3.5** | same fit |
| the arithmetic being decorated — one 32-bit 4-state `xor` and its store | **15** | n = 2..64 |

The service figure is the marginal cost with the wake word already set, i.e.
the common case for the second and later stores of an activation. So an
activation that performs one 32-bit `xor` costs 65 + 33 + 15 = 113
instructions, of which **15 are the design**.

### 1.2 picorv32, 1M-cycle TIMEOUT workload

Total, by differencing a full `run` against `build --emit=llvm -o /dev/null`
over the same sources, which removes the frontend and LLVM exactly:

- **20,155 retired instructions per simulated clock cycle** (23.429e9 −
  3.274e9, /1e6).
- **195.6 indirect dispatches per simulated clock cycle** (214.345e6 −
  18.743e6). `ex_ret_ind_brch_instr` is exactly **1.000** per process
  activation — calibrated on the `dispatch` family, where adding 8, 16 and 32
  processes moved the counter by exactly 8, 16 and 32. It also counts one per
  NBA commit function, per coroutine resume and per cross-definition member
  call, so 195.6 is an upper bound on process activations.

Profile, jitdump-resolved, as a share of the 47.2% of samples attributable to
simulation (the rest is the in-process JIT compile):

| bucket | % of sim | instr/cycle |
|---|---|---|
| design bodies (106 symbols) | 67.1 | 13,522 |
| NBA plumbing (`nba_block_enqueue` + 124 sampled `commit_blk*`) | 22.7 | 4,579 |
| `sim_drain` (ring pop, tag test, indirect call, region blocks) | 10.0 | 2,024 |
| wheel / timer | 0.15 | 30 |

**Cross-check.** The drain's 2,024 instr/cycle over 195.6 dispatches is 10.4
instructions of drain loop per dispatch, which is what the pop / tag test /
indirect call sequence should cost. Independently, the measured 65-instruction
round trip minus the ~10 that live in `sim_drain` says ~55 instructions per
activation are emitted *into the bodies* — the bucket scan at the writer, the
push, the flag set, the flag clear at the callee, the prologue, the reloads.
The two derivations agree to 0.5%, which is the evidence that the 67.1%
"design bodies" bucket is mostly not arithmetic.

**Verdict.** Non-arithmetic work is bounded below by 32.7% (drain + NBA
plumbing, neither of which contains any design logic) and above by roughly 63%
(195.6 × 65 / 20,155, an over-estimate because some of those dispatches are
NBA commit calls at ~38 rather than activations). Either end of that range is
30-60x the 1% clock-wave.md assumed, for one reason: that estimate counted
per-group bucket ops and omitted the per-activation round trip, the NBA block
chain, and the commit-and-service functions. The wheel is **0.15%**: it is not
a problem and should not be touched.

Design shape, same build: 272 `always` processes, 226 comb-eligible, 118 still
unfused singletons, 17 comb groups holding 62 members (largest 14), 42 fused
groups in total, 447 wait buckets, 592 NBA commit functions, 1,191 service
sites, 88,315 lines of emitted IR.

### 1.3 The floor, on a design with no logic in it

An 8-bit counter — `assign wrap`, one `always @*`, one `always @(posedge
clk)`, plus a clock generator and an `initial` — measures **960 instructions
and 14 indirect dispatches per simulated clock period**. Its arithmetic is
about 20 instructions. 14 × 65 = 910.

The frontend produces **eight** `always` processes for that 30-line design:
three carry the RTL (`assign wrap`, the comb block, the flop), **four are port
copies**, and one is the clock generator. In the build measured, comb fusion
joined exactly one pair, `assign wrap` with the `u.q`→`tb.q` port copy; neither
the flop (edge-sensitive, outside comb fusion) nor the comb block joined
anything. The useful unit is therefore not "dependent comb processes" but "the
processes that run in one instant".

## 2. Scalar NBA as an in-region `select`

The largest single bucket after the bodies is NBA staging (22.7% of sim). The
mechanics of taking a scalar NBA out of the shadow/commit path are local:
staging has two entry points (`lower_store_nb`, `register_block_store`), commit
is per `BlockSig`, and no table of block metadata needs renumbering (the commit
functions are code of the writer's unit). The qualification proof is wide. A
scalar NBA target may be observed through the shadow/commit path by static and
dynamic wait queues, virtual-interface waiters, `<= @e` triggers,
intra-assignment record pools, VCD, `$strobe`/`$monitor`, Preponed sampling and
Observed properties, force/release writer processes, Re-NBA reactive writers,
and cross-instance readers. Most are compile-time checkable today; two are not:

- a **whole-design read closure** per signal. The wake graph covers wake edges,
  not passive reads (Analysis.h).
- **once-per-instant activation** of the group, or an equivalence argument. NBA
  commit is defined at drain quiescence and re-enters the drain (the
  `nba.commit` block of `emit_active_run`), so an inlined commit is visible to a
  second same-instant activation.

And one decision, not a discovery: a cooperative `$finish` drains the queue and
leaves staged NBAs **uncommitted** (the `rt_finishing` test in the active
drain), whereas an inlined commit has already applied. That is a byte-identical
differential failure on any design that finishes mid-instant.

There is no whole-corpus byte-identical differential runner in the tree; only
per-test A/B and `bench-diff.py`, which compares timings across refs, not
output. This change cannot stand on per-case pins plus picorv32 byte-identity:
budget the corpus runner as a prerequisite. Every test TU already funnels
through a config-taking `run_capture`; what is missing is a shared registry of
(source, expected) pairs to iterate.

## 3. What not to build

- Sampling a signal's previous value at region entry to re-derive `posedge`.
  A writer that stores `clk = 1; clk = 0;` inside one instant raises a real
  posedge event: the first store classifies pos and queues the flop, the
  second classifies neg and finds no bucket, and the flop then runs. A
  region-entry sample sees `prev = 0, now = 0` and skips it, which is a
  divergence on legal input and not an as-if transform. The edge is classified
  at the store.
- A clock-detection pass, or a profitability threshold gating two divergent
  bodies; domain-spec.md is the record of how that ends.
