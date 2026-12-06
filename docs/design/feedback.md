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
- A thunk group runs each member from its start once per activation, so one
  counter at the group's start counts every member's executions: an `Entry` probe
  of the body names it (`Body::entry_from`), and `read_profile` fills the slot.
  Without this, each member of a fused comb group counted itself, and Rocket's
  largest group (3724 members) ran 3722 identical increments per activation. A
  member after one that can end the run, or a body its instances group
  differently, counts by itself.
- Flow that does not fall through is accounted: `break`, `continue` and a lexical
  `disable` go to their targets; `return`, `$finish` and an abort leave the body.
  An op that can park (`TagInfo::suspends`) and a call whose callee can reach
  `$finish` have a probe after them that counts the executions that went on, so
  a process parked when the run ends, killed or aborted while parked, or ending
  the run from a callee leaves the counts exact. A named block that a remote
  `disable` can leave counts its arrivals at the end.
- Branches the code generator adds on a fact the design's activity decides are
  counted too (`feedback::GenSite`): a store's changed-value test and each wake
  bucket's edge test. Clotho does not guess how often a design's stores change a
  value; the profile says. Such a branch is keyed by the instruction whose
  lowering adds it and its order among those, so instances and compilations
  agree. Only its taken edge has a probe: the other is the executions reaching
  the instruction less that, which the layout states for every instruction with
  an effect (a `Reach` probe where the flow before it is not known). It is exact
  when the branch runs once per execution and an upper bound when a guard skips
  it. **Not yet:** the tests of nonblocking-assignment commits and of the
  scheduler, which are emitted outside any body. Guards that are rare by
  construction (x paths, bounds, report and collector slow paths) keep static
  weights and get no probe.
- Collection is opt-in (`--feedback <file>`, `run` only). Without it the backend
  emits nothing. With it, each probe runs one load, add and store; an edge probe
  sits at the head of a block reached only by that edge, which a loop's passing
  edge gets for it. The increments make LLVM optimize the profiled code less
  well; that is acceptable, because the profile, not the profiled run, is the
  product. The counter arrays are `dso_local` definitions, so under a small code
  model optimizing instruction selection bumps one with a single pc-relative `inc`.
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
    <file:line:col> change taken <n> not <n>
```

## Profile use

- `run --feedback-save <file>` writes the raw counters per owner and body, each
  body with a fingerprint of its layout (`feedback::format_profile`). Keys are
  IR keys, so a profile saved by `run` applies to `build` of the same design.
- `--feedback-use <file>` (`run`, `build`) lays each body out again and joins it
  with the saved counters (`feedback::weights_of`); a body whose fingerprint
  differs gets nothing. Each reported branch and GenSite gets its counted edges
  as branch weights, replacing any static guess, and block placement orders
  blocks by ext-TSP over them, in baseline code and LLVM O3 mode alike
  (`select_codegen`).
- Weights are applied after lowering, not during it. With any feedback on,
  lowering tags each such branch `!clotho.site !{body, inst, gen}` (body
  `!{owner symbol, kind, ordinal}`, `gen` the GenSite ordinal or `~0`, and a
  switch's arm per case value), and `apply_profile` weights the tagged branches
  a `feedback::Weights` covers. A saved profile and a run's live counters
  (`weights_of(map, profile)`, for a recompile within the run) take one path.

## Value stability

Which signals keep their value, for the optimized tier's value speculation
(`TIERING.md`, "Deoptimization"). The profile only predicts: the speculating
code guards each assumption, so a signal the profile wrongly calls stable costs
a deoptimization, never a wrong answer.

- Observed by sampling, not counted at writers. At time-step boundaries the host
  compares every sampled slot of instance state with its copy from the previous
  sample and counts a change where the bytes differ. Reading memory covers every
  write path by construction (blocking stores, nonblocking commits, bound ports,
  the runtime, DPI, force), which a counter at each writer would have to repeat
  per path; nothing is emitted into the design's code.
- The backend states the slots (`stability::Layout`, `BuiltDesign::stability`):
  each slot's state global, byte offset and size, under the key the code of its
  unit names it by, (unit, offset), since every instance of a unit has one
  layout. A key is stable when every instance of it is: unit code is shared.
  **Not yet:** unpacked arrays, strings and aggregates are not sampled; a local
  net has no slot.
- The interval adapts to an overhead budget: after each sample, the next
  interval is the sample's cost over the budget's share of the time a step took
  in the interval before (`kBudget`, 1% of simulation time, a design parameter).
  Each interval is drawn uniformly from half to one and a half times that, from
  a generator with a fixed seed, so a signal that changes periodically cannot
  stay in phase with the samples. The adapted interval follows the machine's
  speed, so where a run samples does too; `--stability-period`
  (`SimulationConfig::stability_period`) fixes the interval the draws are made
  around, and a run then samples at the same steps every time, for tests and
  comparisons.
- A change that reverts between two samples is not seen. The jitter makes
  seeing a periodic one a matter of probability, not phase; one never seen costs
  its guard's deoptimization. Sampling every step (`--stability-period 1`) does
  not close this: a value that changes and changes back within one time step
  (a combinational glitch across delta cycles) looks stable at every boundary,
  so only its guard can tell.
- Opt-in (`--stability <file>`, `run` only). Without it nothing is sampled. The
  report, for people and tests:

```
clotho-stability 0
samples <n> steps <n> time <first>..<last> sampling-ms <ms>
<unit> <signal> instances <n> changes <n> stable <always|samples since the last change> last <never|time of the sample that saw it>
```

A key is named by its unit and the signal of its first instance, which carries
that instance's path (`leaf a.n` for a signal `n` of unit `leaf` whose first
instance is `a`).

## Not yet

- `build`: an executable writes its raw arrays at exit, for a later compilation.
- Function entry counts, hot/cold splitting and function order from the profile.
- Tier-up within one run beyond thunks (`TIERING.md`, "Swapping code"):
  coroutines still run their first compilation.
