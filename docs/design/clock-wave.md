# Clock-wave dispatch (Direction C)

Scope: static, deterministic dispatch of a clock domain's processes, bypassing
the per-edge wait-bucket scan and per-process active-queue round trip. Status:
**not built, and superseded as a plan** — `docs/design/regions.md` measures the
scheduling share this document estimated at ~1% at 33-63% (largest bucket: NBA
staging, not dispatch) and reaches the same static-dispatch goal by compiling
sensitivity lists into guards, with no clock-domain concept. Kept for the
dispatch map and the comb-settle hazards, which `regions.md` inherits.

## Current dispatch (what this would replace)

- One JIT'd `sim_drain` (`emit_active_run`). A blocking store with subscribers
  computes edge facts and scans the static bucket `clotho.wait.<s>.<edge>`
  (`static_scan_fn`/`static_scan_port_fn`): each `{handle, flag}` entry with
  `flag == 0` is pushed to the active FIFO and its flag set; the drain pops and
  dispatches (thunk call / coroutine resume); each process clears its flag at
  body end.
- The scheduled flag gives per-process dedup (a process woken by two signals in
  one instant is enqueued once).
- Fusion (`compute_fusion_groups`) already merges suspension-free processes with
  identical canonical sensitivity into one thunk, so a clock edge's cost scales
  with distinct-sensitivity groups (~50 on picorv32's clock nets), not process
  count.

## Design (not adopted)

- A domain `D(c, e)` is wave-eligible per group iff it is a thunk (no
  coroutine/`#delay`/dynamic wait), edge-triggered (at most once per instant —
  what makes dedup cheap), and single-source (`{(c, e)}` only, or the design is
  proven single-clock). Ineligible groups (async-reset multi-edge, delayed,
  level) stay on scan+queue; a domain runs hybrid.
- One synthetic `wave_<c>_<e>(state, wheel)` thunk calls the member groups
  back-to-back in `sub_order_` (producer-before-consumer); the store site
  enqueues one wave token (guarded by a domain flag) instead of G handles.
- **The wave must not run inline at the clock write**: woken processes are
  *queued* in the event-driven model and run after the writer finishes its later
  statements; running flops inline would diverge if a flop reads a signal the
  writer sets after the edge.
- Dedup: a flop in two domains (`@(posedge clk or posedge rst)`) would run twice
  if both edges fire in one instant, where FIFO+flag runs it once. Order of
  preference: keep such groups on scan+queue; set the member flag at edge time
  and skip flagged members in the wave; accept double evaluation only if proven
  harmless and gated (not recommended).

## Comb settle (toward a Verilator-style static schedule)

- Comb is level-sensitive and legally re-evaluates when an input changes in a
  later settle wave, so "one run per instant" does not hold; the schedule must
  iterate the cone to a fixpoint, and only acyclic cones settle in one pass.
- **Observer safety:** a single topo pass skips intermediate glitch states.
  Clotho is event-accurate: a `$display` in a comb block, or a cross-cone read
  the event order would expose, diverges under a collapsed pass.
  `$strobe`/`$monitor` are postponed and safe. A "no intermediate observer"
  analysis per cone, with queue fallback, is required.
- Combinational loops need bounded fixpoint iteration inside the schedule.
- The clocked-only wave is deliberately the observation-safe subset (NBA
  deferral leaves no intermediate state to observe).
