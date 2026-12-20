# Clock-wave dispatch (Direction C)

**Status: superseded as a plan.** sched-cost.md measures the scheduling
share this document estimated at ~1% and finds it 33-63%, concentrated in
NBA staging rather than dispatch. What stays current: the dispatch map below.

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

## Status

- The original recommendation ("profile first", then treat C as B's phase 1)
  is discharged by sched-cost.md: scheduling is material (33-63%, not ~1%) but
  concentrated in NBA staging, not the bucket scan this document targets.
