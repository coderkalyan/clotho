# Clock-wave dispatch (Direction C)

Design proposal, not implemented: static, deterministic dispatch for a clock
domain's processes, replacing the per-edge wait-bucket scan and per-process
active-queue round trip, as a stepping stone toward a verilator-style static
schedule for the synchronous subset (Direction B) while keeping the
event-driven engine everywhere else.

**Status: superseded as a plan.** sched-cost.md measures the scheduling
share this document estimated at ~1% and finds it 33-63%, concentrated in
NBA staging rather than dispatch. What stays current: the dispatch map below
and the comb-settle observer-safety hazards (Phase 2).

## Current dispatch

- Everything runs in one JIT'd function, `sim_drain` (`emit_active_run`). A
  blocking store to a signal with subscribers calls `service_wait_queue`,
  which computes edge facts and scans the static bucket
  `clotho.wait.<s>.<edge>` (`emit_static_scan_rt`): per `{handle, flag}`
  entry with `flag == 0`, push to the active FIFO and set `flag = 1`. The
  drain pops and dispatches (thunk call / coro resume); each process clears
  its own flag at body end (re-arm).
- The flag is per-process dedup: a process woken by two signals in one
  instant runs once.
- Static fusion (`compute_fusion_groups`) already merges every
  suspension-free process of identical canonical sensitivity into one
  thunk, so a bucket's size is the count of distinct-sensitivity groups, not
  the raw process count (~50 groups on picorv32's clock nets, was hundreds
  of blocks).

## Design (shelved): the clock-domain wave

- A clock domain `D(c, e)` is wave-eligible when every member is a thunk (no
  coroutine/delay/dynamic wait), is edge-triggered (fires at most once per
  instant — level-sensitive comb is Phase 2), and has single-source
  sensitivity `{(c, e)}` (or the design is proven single-clock, so no other
  wake source coincides).
- An eligible domain gets one synthetic thunk that calls its fused groups
  back-to-back in `sub_order_` (topo) order — fusion at the dispatch layer,
  reusing every group thunk unchanged.
- The wave must not run inline at the clock write: the event-driven model
  defers a blocking store's wakes until after the writer's remaining
  statements, so running the flops inline would diverge if a later statement
  sets something a flop reads. Fix: enqueue one wave token (a tagged thunk,
  riding the existing active FIFO and tag-dispatch) instead of per-member
  handles; `service_wait_queue` pushes it once per matching edge, guarded by
  the domain's own flag.
- Dedup is trivially correct only when a wave's members cannot be woken by
  anything else in the same instant. Single-clock single-source domains are
  clean; async-reset/multi-source domains (`@(posedge clk or posedge rst)`)
  risk double-evaluation if both edges fire in one instant, so v1 keeps such
  groups on the scan+queue path (hybrid) rather than adding a per-member flag
  pass.
- Reuses `compute_subscription_order` for member order and runs strictly
  downstream of `compute_fusion_groups`; would be gated by a `wave` field in
  `SimulationConfig` (**Not yet**: none exists), mirroring `fuse`/`thunk`.

## Phase 2 — comb settle in the schedule (toward B / verilator)

- Folding the combinational settle into the static schedule (one topo pass
  per level-sensitive comb cone after the clocked wave stages NBA) closes
  most of the remaining event-vs-cycle gap, but: comb legally re-fires
  within an instant on a later input change, so a cone needs fixpoint
  iteration, not one pass; a single topo pass skips intermediate glitch
  states, which is observable (`$display` in a comb block, a cross-cone
  read) and needs a "no intermediate observer" analysis per cone with
  fallback to the queue when it fails; combinational loops need bounded
  fixpoint iteration inside the schedule.
- The clocked-only wave above is deliberately the observation-safe subset
  (NBA deferral means no intermediate state to observe); Phase 2 is where
  the real risk and effort live.

## Endgame and status

- Endgame: a hybrid engine, a static schedule for the observation-safe
  synchronous+comb subset and the event-driven FIFO+wheel for delays, dynamic
  sensitivity, mid-settle observers and non-synthesizable constructs; target
  ~3-5x verilator on synchronous RTL, event-accurate elsewhere.
- The original recommendation ("profile first", then treat C as B's phase 1)
  is discharged by sched-cost.md: scheduling is material (33-63%, not ~1%) but
  concentrated in NBA staging, not the bucket scan this document targets, so
  building the wave as specified here is no longer the next step.
