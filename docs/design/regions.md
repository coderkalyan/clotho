# Regions: guarded static dispatch (tier 3)

The maintainer's decisions for fusing processes that run in one instant into
one function whose sensitivity lists compile to guards, so a synchronous
design's instant is a straight line of `if (trigger) body;` instead of a
round trip through wait buckets and the active ring per process. Generalizes
comb fusion (`comb-fusion.md`) to edge-sensitive members; supplies what
`clock-wave.md` wanted without teaching the backend what a clock is.
Normative; code that disagrees is drift unless the decision changes first.

Status: P1 (trigger bits in the wake word) and P2 (member guards for
existing groups) landed behind `SimulationConfig::regions`, default on, config
only, never on the CLI. P3 and P4 are not started.

**Not yet** marks a decision the code does not follow today.

## Why: measured, not estimated

- Per-activation scheduling costs far more than `clock-wave.md` assumed
  (~1%): a process activation round trip is ~65 instructions (bucket entry,
  push, flag set, pop, tag test, indirect call, flag clear, prologue, operand
  reloads), a blocking store to a signal with waiters ~33, NBA staging ~38
  per block plus ~3.5 per signal, against ~15 for a 32-bit 4-state `xor`
  itself: of 113 instructions for one such activation, 15 are the design.
- picorv32 (1M-cycle TIMEOUT): 20,155 retired instructions per simulated
  cycle, 195.6 indirect dispatches. Non-arithmetic work (drain plus NBA
  plumbing) is bounded below by 32.7% and above by ~63% — 30-60x the
  earlier estimate, because that counted per-group bucket ops and omitted the
  round trip, the NBA block chain and the commit-and-service functions. The
  wheel is 0.15%: not a problem, do not touch.
- A 30-line 8-bit counter costs 960 instructions and 14 dispatches per
  period (14 x 65 = 910; arithmetic ~20). The frontend emits eight `always`
  processes for it (four are port copies) and comb fusion joins exactly one
  pair: the useful unit is "the processes that run in one instant", not
  "dependent comb processes".

## Design

- Trigger provenance is classified at the store, never sampled at region
  entry. Sampling the previous value at entry and re-deriving `posedge`
  there is wrong on legal input: a writer doing `clk = 1; clk = 0;` in one
  instant raises a real posedge (first store classifies pos and queues the
  flop), but an entry sample sees `prev = 0, now = 0` and skips it. Keep the
  existing classification (`emit_edge_facts`) and change only what it writes.
  Same rule rules out a clock-detection pass or a profitability threshold
  gating two divergent bodies (`domain-spec.md` records how that ends).
- One trigger word per group; one bit per `(signal, edge)` entry of
  `group_events_[g]`, assigned from a design-global colour so the mask is a
  compile-time constant at the scan site. Every site that scans a bucket and
  pushes a handle also ORs the entry's mask into the word. Members with
  identical sensitivity share a mask, so a clocked sub-region collapses to
  one load, one `and`, one branch by construction rather than by hoping GVN
  finds it. The word is zeroed at group exit on the same timeline as the
  sched flag (held across the body so an intra-group store cannot
  re-enqueue the group); a bit raised after the member that would consume it
  already ran is dropped for the same reason `comb-fusion.md` gives (the
  topo order already did the work).
- Fail-safe polarity: any wake path that cannot name a trigger (the
  `self_start` seed, a dynamic wait, a virtual-interface waiter list, an
  event trigger) stores all-ones, so an unclassified wake runs every member —
  exactly pre-regions behaviour. Same polarity as `TagInfo::pure`: the
  default is the conservative answer, so a new wake path is safe until
  someone classifies it.
- Guards are monotone: a guarded member runs on a subset of what the union
  subscription ran it on, so the transform cannot introduce an execution and
  (with fail-safe polarity) cannot drop one unless the trigger bit says the
  member's own event did not fire. The failure mode is "missing run", closed
  by construction, not comb fusion's "spurious run" hazard (which needed the
  purity whitelist, read-set containment and change-detection arguments).
  Five of the eight `CombFuse` verdicts (`EdgeSensitive`, `ImpureOp`,
  `HasCall`, `UnsupportedWrite`, `ReadOutsideSens`) exist only because a fused
  member may run when its own trigger did not, and stop being fusion
  blockers; identical-sensitivity fusion already imposes none of them.
  `NotSimpleAlways` stays (a member must be a suspension-free straight-line
  body), as does rejecting a blocking write to a signal in the process's own
  sensitivity (the held sched flag swallows a mid-body self-trigger) and the
  SCC rejection (a combinational loop needs the re-wake fixpoint).
- The synchronous subset collapses without detecting a clock: when the
  blocking-write wake graph is acyclic (`compute_subscription_order`
  condensation, `scc_nontrivial_`) and NBA cuts the sequential feedback edges,
  a region converges in one pass and the instant is `region(); nba_commit();
  rt_wheel_advance();`. Where acyclicity fails the region body keeps a
  `do { ... } while (changed)` fixpoint over the same members.
- Groups stay in `lower_group` with a `CondBr` diamond around each member's
  `lower_region` call. On the coroutine path guard the body, never the
  per-member frame-temp construction in the ramp. Groups are lowered once per
  unit and run by every instance, so guard code and masks are fields of the
  instance's record filled at startup, never per-instance constants. The
  tagged-thunk handle and active ring are reused as-is.

## As built (P1 + P2), where the design above was wrong

- Trigger bits ride in the sched flag, not a parallel `clotho.proc_trig`
  array: the flag widens `i32` to `i64`, bit 0 stays the queued flag (the only
  bit compared against zero), bits 1..63 are trigger bits. A parallel word
  would have widened `wait_elem_ty` (one entry per subscription per edge
  design-wide), spending memory in every design including ones with no guarded
  group. The colour is global, so a `(signal, edge)` in two groups uses one
  bit in each group's own word; a collision within a group costs precision,
  never correctness. The one silent-corruption hazard: `materialize_group_ctx`
  indexes a deduped instance's flag array with the element type as a GEP
  stride, so leaving it at `i32` against an `i64` array addresses byte
  offset `4k`; `sched_word_ty()` gives the type one home.
- The wake word is re-read per member, not snapshotted once at group entry.
  An earlier member's store to a group-internal signal finds the group
  already queued and takes the arm that ORs the downstream member's bit in —
  that bit is what runs the consumer in this same pass. Snapshotting at entry
  strands every consumer fed from inside the group. This is also why the
  already-queued arm of `emit_static_scan_rt` must OR the bits rather than
  skip: it is the normal intra-group edge, not a rare second wake.
- Colour exhaustion (>63 events in a group) rotates through the colour space
  so precision degrades with width (about `n/63` members per bit) instead of
  leaving the group unguarded: the cliff was measured at 1.94x for a 62-wide
  fan-out component and 1.00x for a 64-wide one, and after the fix 2.02x and
  3.32x at 64 and 256 wide. `trig_collisions_` counts within-group
  collisions and is reported by `--stat=comb-fuse`; watch it if P3's wider
  unions make collisions common.

## Phasing

- P3 (est. 3-5 days, not started): admit `CombFuse::EdgeSensitive` members by
  relaxing the `compute_fusion_groups` phase-2 candidate filter; the guard
  machinery is already member-granular, and phase 3's canonical union keys on
  `(signal, edge)` already. Risk: union sensitivity now spans clock and level
  events, so activation count rises while body count falls — the cost model to
  watch. The glitch pin (a clock returning to its starting value inside one
  instant must still fire a fused flop) belongs here, not P2: for a pure comb
  member a level that returns to its start is unobservable, but a posedge
  member must fire for an edge the schedule classified.
- P4 (est. 2-4 weeks, not started, high risk, a separate feature): scalar
  NBA as an in-region `select`. Staging has two entry points
  (`lower_store_nb`, `register_block_store`); the hard part is qualification,
  since a scalar NBA target may be observed through the shadow/commit path by
  static and dynamic wait queues, virtual-interface waiters, `<= @e`
  triggers, intra-assignment record pools, VCD, `$strobe`/`$monitor`,
  Preponed sampling, Observed properties, force/release writers, Re-NBA
  reactive writers and cross-instance readers. Two are not compile-time
  checkable today: a whole-design read closure per signal (the wake graph
  covers wake edges, not passive reads) and once-per-instant activation of
  the group (NBA commit is defined at drain quiescence and re-enters the
  drain, so an inlined commit is visible to a second same-instant
  activation). One decision, not a discovery: a cooperative `$finish` drains
  the queue and leaves staged NBAs uncommitted (`rt_finishing` test), whereas
  an inlined commit has already applied — a byte-identical differential
  failure on any design finishing mid-instant. A free slice at P1 cost: the
  commit function's own wake scan (`emit_nba_service`) becomes a trigger-bit
  set like every other wake site.
- Hold P4 until P3's measured dispatch count is in hand, and re-measure `-O`
  after P3: the earlier `+2% cycles / +4-5% wall` verdict on picorv32
  (`module-split.md`) measured 106 tiny functions over a global state struct,
  not O3, and the 65-instruction round trip includes operand reloads a fused
  body forwards.

## What stays on the event-driven path

- Suspension-bearing processes, delays, dynamic sensitivity, forks,
  combinational loops (SCCs), multi-driver nets, and any wake a store site
  cannot classify. Regions thin the store-site path, they do not remove it:
  `fire_event_trigger`, virtual-interface waiter lists and dynamic queues
  are per-store effects that cannot move.
- Bucket elision (dropping a signal's static bucket when every subscriber is
  in one group) is decidable from existing data but the dynamic-wait capacity
  term is a blunt per-design over-approximation: one task doing
  `@(posedge clk)` anywhere vetoes elision for that clock everywhere. A later,
  separate question.

## Verification

- `tests/region_test.cpp` runs every case across default / `regions` off /
  `thunk` off / both off / `fuse` off, every expected string oracle-verified
  against iverilog. Pins: a glitching clock still fires a fused flop (the pin
  that rejects region-entry sampling; write it first); an async-reset flop
  whose two triggers fire in one instant runs once; `$display` in a guarded
  member has an exact per-trigger count; a member woken through a dynamic
  `@sig` in a task still runs (all-ones fallback); `self_start` seeds run
  every member; structural pins counting emitted symbols.
- Measured (2026-08-23, Release, LLVM 22, min of 3), instructions per period,
  gate off vs on: 16-wide fan-out 1132 to 880 (1.29x), 64-wide 2195 to 1087
  (2.02x), 256-wide 6407 to 1932 (3.32x); picorv32 +0.48%, inside the perf
  harness margin: its 62 comb-group members mostly fire together so the
  guards almost always pass. If a real design regresses beyond the margin the
  lever is the interior guard becoming a cost model, not a profitability
  threshold on the guards themselves. Byte-identical gate on vs off across
  `examples/`, the region and comb-fusion pins and picorv32 at 1M cycles.
- **Not yet:** no whole-corpus byte-identical differential runner exists
  (only per-test A/B and `bench-diff.py`, which compares timings, not
  output). P1-P3 stand on per-case pins plus picorv32; P4 cannot — build the
  runner first. Every test TU already funnels through a config-taking
  `run_capture`; missing is a shared registry of `(source, expected)` pairs.
