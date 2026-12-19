# Comb-process fusion (tier 2)

Decisions for running every comb-eligible process of an instance as one function,
bodies in producer-before-consumer order: a conservative static schedule for
combinational logic, on top of identical-sensitivity fusion (S7) and topological
subscription order (S3) of `scheduler-rules.md`. Normative: code that disagrees is
a bug unless the decision here is changed first. Landed; `SimulationConfig::comb_fuse`
disables it (there is no command-line flag).

**Not yet** marks a decision the code does not follow today; delete the marker when
it does.

## Legality (LRM 9.4.2, 4.7)

- A group subscribes to what its members wait on from outside the group and runs
  its members per activation. An ungated member whose own trigger didn't fire
  still runs; that is unobservable (as-if) only when its body is a **pure
  deterministic function of its reads** (whitelisted IR tags: no `$display`, file
  I/O, task, `$random`, `$time`, string heap ops), its **read set ⊆ sensitivity**
  (else it samples a signal the unfused schedule never would, e.g.
  `always @(a) c = b;`), it **stores each signal at most once per run**, and every
  write is **change-detected** (`old != new` gates the wake in `service_wait_queue`
  and the NBA service). Unchanged reads recompute identical values and store them
  once, so no wakes and nothing downstream can tell; a pure body also cannot newly
  diverge or trap, and read-modify-write part-selects rewrite equal bits.
- A member that may store one signal twice in a run (`y = 0; if (c) y = 1;`, an
  accumulator, any store under a loop) is **gated**: such a run makes a change and
  reverts it, and each change is an event (LRM 4.3, 9.4.2), so a run its own trigger
  did not ask for would wake observers the unfused schedule never wakes (B52). It
  runs exactly when one of its own signals had an event since the group last ran.
- Collapsed delta waves are legal: unfused, unequal-depth reconvergence can evaluate
  a join twice per instant; topo order evaluates it once with final inputs, one of
  the schedules 4.7 allows for same-instant active events. External observers keep
  their own subscriptions and wake once per real change either way.
- Excluded from fusion, semantics untouched: SCC members (comb loops keep re-wake
  fixpoint iteration), edge-sensitive processes, impure bodies, narrow explicit
  sensitivities, NBA writers, function calls (no purity closure), string and
  unpacked-array writers (their change detection is unverified: `UnsupportedWrite`).
  Multi-driver nets can't appear in a group; lowering rejects them.

## Gated members

- `may_store_twice` (`Groups.cpp`) decides gating from the body alone: two stores
  with one root signal, or any store in a body that holds a loop. Coarse on purpose:
  gating a member that needed none costs a test, never a wrong value.
- Each gated member of a group holds one bit of the group's wake word, bits 1 to
  `kTriggerBits` (31); bit 0 stays the queued flag (S2). A gated member past the
  31st leaves the group and runs on its own subscription, as it would unfused
  (`comb_evicted_` counts them for `--stat=comb-fuse`).
- An event from outside the group: the group's static list entry for a signal
  carries the bits of its gated members that wait on it (`trigger_mask`), in the
  entry's high half, and the scan ORs them into the word whether or not the group
  is queued already. Entries are i64 only in a design with a gated member
  (`triggers_`); any other keeps i32 entries and the scan it had. An event from
  inside: every store of a signal that a gated member reads from an earlier member
  records `old != new` in an i1 for this activation (`chg_track_`, set in
  `service_after_write`), so a change a later store reverts still counts. Members
  run producer-before-consumer, so every such store precedes the member that reads
  it.
- The row loads the word once, at the activation's start, before its entry
  re-arms it to 0. A store of a member to a signal the group also subscribes (one a
  process outside the group writes too) sets bits in the held word; they are
  dropped with it, and the changed flag already carries them.
- A seeded time-zero run (S4) presets the word to all ones, so every member runs.
- A net a gated member reads or writes is never a local net: a skipped member
  leaves the value of the activation before.

## Eligibility and grouping

- `comb_fuse_verdict` (`ir/Analysis.cpp`) gives each process a reason-coded verdict
  (`CombFuse`). Purity is a whitelist over IR tags, so a new tag defaults to
  ineligible; the read set is collected from `Load` roots and checked mechanically
  against the sensitivity list, never from the frontend's inference.
- Every eligible candidate of an instance outside a nontrivial SCC joins the group of
  its **segment**: no size cap, no component split. A process leaves its V1 group
  when it joins.
- A candidate's key is the set of the instance's comb inputs it reaches backward
  through candidates. A comb input is a signal it waits on that another instance
  writes, or that a comb process of its own instance left out of the group (one on a
  cycle) writes; a register (written by a clocked or initial process of the instance)
  ends the walk. Candidates with one key form one segment, so logic behind a child's
  output is a group apart from logic that feeds the child and the scheduler runs the
  child between them instead of the whole instance twice. Keys are exact, never
  merged: merging two keys would make cycles the design does not have. A key names a
  signal by where the unit first reads it, (ordinal, position in its wait list), so
  keys are unit code and are joined over the instances.
- A group is one function on one ring, so members agree on `self_start`,
  `reactive_home` and thunk-ability; candidates are partitioned by key and that
  triple, and each class of two or more is a group.
  `reactive_home` matters because a program's continuous assign is reactive-home
  (LRM 24.3.1, `program-blocks.md`); fusing it with an Active-home process would
  run half the group in the wrong region. A reactive-home group stays off the thunk
  path (thunk tag is pointer bit 0, reactive-home bit 1; the scheduler's reactive
  test requires bit 0 clear, so both set reads as neither).
- Members run in ascending longest-path level of the unit's wake graph, ties by
  ordinal (a DAG by construction). The wake word is held across the body, so an
  intra-group store cannot re-enqueue the group; the dropped re-wake is exactly the
  work the topo order already did. Lowers via the thunk path, or the coroutine group
  path under `--no-thunk`.
- Accepted cost: an activation runs every member, so a stimulus touching one branch
  of a wide group re-runs the untouched, pure, no-change branches. Independent cones
  of one key share the group.

## No self-subscription

- A group does not subscribe to a signal only its own members write (every writer in
  the design is a member; writers are direct stores since a comb member makes no
  calls, `CombFuse::HasCall`): every activation already runs all members in order, and
  a wake for it would be dropped by the held word. The subscription is the canonical
  union of the members' sensitivities less those signals (`compute_fusion_groups`,
  `ir/llvm/Groups.cpp`).

## Local nets

- A net named only by its own comb group lives in an alloca of the group's function
  with no instance-state slot (`classify_local_nets`, `relayout_local_nets`). Only a
  thunk group has them (the `--no-thunk` coroutine path sets up no alloca). Required,
  in every instance of the unit: every reader, writer and waiter is a member and no
  function names it; exactly one process writes it, by a whole-signal store at the top
  level of its body before every load of it there (so no read sees a prior
  activation's value); no waiters, port, binding, virtual-interface access, event or
  non-packed storage; and the design has no VCD (`$dumpvars` is decided at run time).
- `SimulationConfig::as_written` (`--as-written`; also the debugger, `lint`, `synth`)
  keeps every declared signal in storage, so no local nets. Declaration initializers
  (`PreInit`) don't count as writers.

## Layout and optimization

- Instance state orders fields by ABI alignment, widest first, then declaration
  order: no padding between signals (`modular-compilation.md`, "The instance record").
- A group body is a long straight line of loads and stores of instance state, so the
  baseline pipeline runs `early-cse<memssa>` and `gvn<memoryssa;no-memdep>` with the
  MemorySSA limits raised to 100000 (GVN's MemoryDependence scan is quadratic on one
  block). The instance record's base loads are `!invariant.load`; a
  thunk group's body carries scoped `noalias` for three scopes (own state, foreign
  state, the record), with its wake calls `noalias` against state.

## A group belongs to a unit

- Every decision is made on the unit, never one instance's context (a process is
  named by its def-local ordinal), so every instance of a unit gets the same groups in
  the same order; a group never mixes instances. What differs between instances enters
  as a fact joined over them: V1 buckets key on the canonical events of every
  instance; comb eligibility is the AND over instances, nontrivial-SCC membership the OR.
- The unit's wake graph is the union over instances of edges between two processes of
  ONE instance. A cycle only the union closes leaves those processes on the re-wake
  path; otherwise the member order is topological in every instance, which the held
  wake word needs.
- The wake graph has signal granularity (a process's reads and writes resolve to the
  base signal of the select chain), so processes touching disjoint bits of one
  vector look cyclic, land in a nontrivial SCC and stay unfused. The graph may
  over-approximate, which only costs a conservative SCC, but must never omit an
  edge: a cycle fused for want of one would lose re-wakes to the held word.
- A chain spanning instances is one group per instance, scheduled normally: a chain
  whose every stage is its own instance (combchain) gets no fusion across stages.
- Groups of different instances waiting on the same (signal, edge) set share one
  subscription as rows of a schedule group (`module-split.md`, Partition). Only V1
  groups share: their members never write a signal of the shared set. Comb group
  members wake each other by design and are ordered within their instance only, and
  a shared entry holds one wake word across every row, so a row's store that woke
  another row would be dropped; each comb group is a schedule group of its own.
