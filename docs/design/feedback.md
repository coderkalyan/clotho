# Profile feedback (tier 2)

What a run observes about the code it executes, kept so that later compilations
can use it. The first consumer will be code layout: block placement driven by
real branch directions (BOLT-style ext-TSP). Layout makes no assumption about the
program, so it never needs deoptimization. Later, the same feedback will drive
tier-up and speculation (`TIERING.md`). Normative; **Not yet** marks a decision
the code does not follow today.

## Decisions

- Feedback is keyed by Clotho IR, never by LLVM IR or machine code. A site is
  (owner, body, instruction index). The IR is frozen, and `flatten` keeps
  instruction indices (`Ir::rebased`), so a key is the same in every instance of
  a definition, in every tier and with any code generator. LLVM's own
  instrumentation is not used: its keys depend on LLVM's CFG at the point the
  instrumentation runs, and Clotho will have tiers that are not LLVM.
- The split is the one profile-guided compilers make. Generated code bumps raw
  `u64` counters (probes). A map built at compile time (`ir/Feedback.h`,
  `feedback::Map`) says what each counter means and states every branch edge's
  count as a sum of counters. The runtime holds no interpretation.
- An owner is one counter array. It belongs to the code one unit holds, so every
  instance of a unit bumps the same counters, and the counts are per definition.
  Code is shared at that grain, and a per-instance split would cost a record
  field and memory per instance for information no consumer uses. An instance of
  no unit is an owner of its own; code of no instance belongs to root. A body is
  keyed in its owner by kind and ordinal: a process by its def-local ordinal, a
  subroutine by its ordinal in the unit, a root subroutine by its id.
- A body's layout is a pure function of its IR and of which calls can end the
  run (`feedback::layout_body`): its probes, and its reported branches in
  instruction order with each edge's count.
- Reported branches are the data-dependent ones whose direction a profile can
  usefully tell: `cond`, `select_lazy`, `loop` and `switch`. A `cond` the frontend
  marks unlikely is reported as a `check`: rare by construction, which a profile
  confirms. **Not yet:** branches the code generator creates itself (a store's
  change test, an x test, a container's bound check).
- An edge, not a block, is counted. `cond`, `check` and `select_lazy` have edges
  then and else. `loop` counts the outcomes of its test: continue and exit. A
  do-while's first entry and a `break` do not go through the test, so they are
  not counted. A `switch` has one edge per arm, then default.
- Not every edge has a probe. Control flow is structured, so the count reaching a
  point is known from the counts before it (flow conservation, Knuth's spanning
  tree specialized to regions), and a branch whose reach is known leaves one edge
  without a probe: else, default, or a loop's exit (its tests less its
  continues). Only a loop's continue edge always has one; nothing else gives a
  loop's iteration count. Where the reach is not known (the start of a body,
  before its first branch), a branch counts every edge and a loop its entries.
  **Not yet:** the edge left without a probe is chosen by the last profile (the
  hottest), which leaves most executions with no increment at all.
- Flow that does not fall through is accounted: `break`, `continue` and a lexical
  `disable` go to their targets; `return`, `$finish` and an abort leave the body.
  An op that can park (`TagInfo::suspends`) and a call whose callee can reach
  `$finish` have a probe after them that counts the executions that went on, so
  a process parked when the run ends, killed or aborted while parked, or ending
  the run from a callee leaves the counts exact. A named block that a remote
  `disable` can leave counts its arrivals at the end.
- Collection is opt-in (`--feedback <file>`, `run` only). Without it the backend
  emits nothing. With it, each probe runs one load, add and store; an edge probe
  sits at the head of a block reached only by that edge, which a loop's passing
  edge gets for it. The increments make LLVM optimize the profiled code less
  well; that is acceptable, because the profile, not the profiled run, is the
  product. The counter arrays are `dso_local` definitions, so under a small code
  model an optimizing tier bumps one with a single pc-relative `inc`.
- One thread runs every process, so plain increments count exactly. **Not yet:**
  a per-worker or relaxed scheme once processes run on several threads.

## Report

After the run, `run_jit` looks up each owner's array by its symbol
(`<unit key>.fb`, `clotho.root.fb`) and writes `feedback::format_report`. The
report is for people and tests, not a stable interchange format:

```
clotho-feedback 0
owner <symbol> probes <n> increments <n>
  <process|function> <ordinal> <file:line:col>
    <file:line:col> cond then <n> else <n>
    <file:line:col> check then <n> else <n>
    <file:line:col> loop continue <n> exit <n>
    <file:line:col> switch arm0 <n> ... default <n>
```

## Not yet

- `build`: an executable writes its raw arrays and a fingerprint of the map at
  exit, and a later compilation joins them with the map it builds itself.
- A consumer: the counts turn into `!prof` branch weights at the next
  compilation, or feed a layout pass of Clotho's own.
