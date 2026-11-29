# Comb-process fusion (static scheduling for combinational logic)

Target: collapse per-wave scheduler round-trips on combinational cascades by
running every comb-eligible process of an instance as one function, bodies in
producer-before-consumer order — a conservative, best-effort version of
Verilator's static scheduling on top of identical-sensitivity fusion (S7) and
topological subscription order (S3).

Status: landed. `SimulationConfig::comb_fuse` (`--no-comb-fuse`) disables it.
Together with the local nets, the alignment-sorted state layout and the tier-0
pipeline below, one comb group per instance took rocket-chip's simulation from
104.6 s to 49.2 s. The effect of each part alone is not separated.

## Why this is LRM-legal (the whole derisk argument)

A comb-fused group subscribes to what its members wait on from outside the
group and runs every member, producer-before-consumer, per activation. Two
hazards:

**Spurious execution.** A member whose own trigger did not fire still runs.
LRM 9.4.2 says it must not. The run is unobservable — as-if — when:

- the body is a **pure deterministic function of its signal reads** (no
  $display/file I/O/task/$random/$time/string heap ops; whitelisted IR tags
  only), and
- its **read set ⊆ sensitivity** (else the spurious run samples a signal the
  unfused schedule never samples at that point — e.g. `always @(a) c = b;`),
  and
- every write is **change-detected**: `service_wait_queue` and the NBA
  service guard the wake scan on `old != new`
  (`emit_edge_facts`/`service_wait_queue`, ir/llvm/Events.cpp). Unchanged reads
  ⇒ recomputed values identical to the member's last run ⇒ no-change stores
  ⇒ no wakes ⇒ nothing downstream can tell.

Determinism also covers termination: the member's reads are unchanged from
its last (terminating) run, so a pure body cannot newly diverge or trap.
Read-modify-write part-selects are safe by the same argument — the rewritten
bits carry the same values, so the whole word compares equal.

Change detection for **string and unpacked-array stores is not verified**, so
those writes are excluded (`UnsupportedWrite`) until audited.

**Collapsed delta waves / suppressed glitches.** Unfused, unequal-depth
reconvergence can evaluate a join twice per instant (glitch); fused topo
order evaluates it once with final inputs. LRM 4.7 leaves same-instant
active-event ordering to the simulator ("events being executed and removed
from the active event region set in any order"), and deferring the join's
first evaluation past both updates is a reachable legal schedule — so the
single-evaluation outcome is one of the allowed nondeterministic behaviors,
not a deviation (the LRM does not require one legal schedule over another).
External observers of internal signals keep
their own subscriptions; internal stores service them normally, so they wake
exactly once per real value change either way (pinned by test).

**Excluded populations** (stay on the event-driven path, semantics
untouched): SCC members (comb loops keep re-wake fixpoint iteration),
edge-sensitive processes (V1 fusion territory), impure bodies, narrow
explicit sensitivities, NBA-writing bodies, function calls (purity closure
not implemented), string/array writers. Multi-driver nets cannot appear in a
group: clotho rejects them loudly at lowering.

## Eligibility

- `comb_fuse_verdict` (ir/Analysis.cpp, next to `is_simple_always`):
  per-process eligibility with reason codes (`CombFuse`). Purity is a
  **whitelist** over IR tags, so any future tag defaults to ineligible. Read
  set is collected from `Load` roots and verified against the sensitivity list
  mechanically — the frontend's inference is not trusted (explicit lists and
  inference gaps fail the check on their own).
- Coverage probe under `--stat=comb-fuse`: verdict histogram, eligible
  processes, and the formed groups.
- `tests/comb_fusion_test.cpp`: semantic pins, each oracle-verified
  byte-identical against iverilog 13 (2026-07-08) and asserted across
  default / no-thunk / no-fuse lowerings: diamond settle values, external
  observer wake-per-real-change, $display activation count, stale narrow
  sensitivity, comb-loop fixpoint.

## Grouping

Every candidate of an instance joins the group of its **segment**
(static-comb.md, "Segments"):

- A candidate is a process with `CombFuse::Eligible` that is outside every
  nontrivial SCC (`scc_nontrivial_` and the cycles of the unit's own graph).
  There is no cap on a group's size, and a process leaves its
  identical-sensitivity (V1) group when it joins.
- A candidate's key is the set of the instance's comb inputs it reaches
  backward through candidates: a signal it waits on that another instance
  writes, or that a comb process of its own instance left out of the group
  writes. A register ends the walk. Candidates with one key are one group, so
  logic that depends on a child's output is a group apart from logic that
  feeds the child, and the scheduler runs the child between them instead of
  the whole instance twice. Keys name signals by where the unit first reads
  them and are joined over the instances, so the groups are the unit's.
- A group is one function pushed onto one ring, so its members agree on what
  the group decides once: `self_start` (one seed decision), `reactive_home`
  (one home ring) and thunk-ability (one lowering). Candidates are partitioned
  by key and that triple, and each class with two or more members is a group.
- `reactive_home` because a program's continuous assign is reactive-home
  (LRM 24.3.1, docs/design/program-blocks.md §3) and fusing it with an
  Active-home process would run half the group in the wrong region. A
  reactive-home group is also kept off the thunk path: the thunk tag is
  pointer bit 0 and the reactive-home tag is bit 1, and the scheduler's
  reactive test requires bit 0 clear, so a pointer carrying both reads as
  neither.
- Members run producer before consumer: ascending longest-path level in the
  unit's wake graph, ties by ordinal (a DAG by construction).
- The wake word is held across the fused body (same discipline as V1 and
  thunks), so an intra-group store finds the word set and cannot re-enqueue the
  group. The dropped re-wake is exactly the work the topo order already did: the
  downstream member runs later in the same activation with final values.
- Lowers via the existing thunk path (or the coroutine group path under
  `--no-thunk` — same wake-word timeline, both verified).
- Accepted cost: an activation runs every member, so a stimulus touching one
  branch of a wide group re-runs the untouched branches (pure, no-change,
  wasted compute). Independent cones of one key share the group for the same
  reason.

## No self-subscription

A comb group does not subscribe to a signal that only its own members write.
Every activation already runs all members in producer-before-consumer order,
so a consumer reads the producer's final value in the same activation, and a
wake for it would be dropped by the held wake word anyway. The subscription is
the canonical union of the members' sensitivities less those signals
(`compute_fusion_groups`, ir/llvm/Groups.cpp). A signal belongs to the dropped
set when every process of the design that writes it is a member of the group.
Writers are direct stores: a comb member makes no calls (`CombFuse::HasCall`),
so no hidden writer exists.

## Local nets

A net that only its own comb group names lives in an alloca of the group's
function and has no slot in instance state (`classify_local_nets`,
`relayout_local_nets`; ir/llvm/Groups.cpp, StateLayout.cpp). Only a thunk group
keeps local nets: the coroutine group path (`--no-thunk`) sets up no alloca. All
of these hold, in every instance of the unit, whose code is shared:

- every process that reads, writes or waits on it is a member of that group,
  and no function names it;
- exactly one process writes it, with a whole-signal store at the top level of
  its body that comes before every load of it there, so — members running in
  producer-before-consumer order — no read sees a value from an earlier
  activation;
- nothing else can reach it: no waiters, port, binding or virtual-interface
  access, no event, packed storage only;
- the design has no VCD, because `$dumpvars` is decided at run time and would
  need the net's storage.

`--as-written` (`SimulationConfig::as_written`, which the debugger and `lint` /
`synth` also use) keeps every declared signal in storage, so it keeps no local
nets. Declaration initializers (`PreInit`) do not count as writers: they write
instance state, which a local net's readers never look at.

## State layout

An instance's state struct orders its fields by ABI alignment, widest first,
and by declaration order within an alignment, so it has no padding between
signals (modular-compilation.md, "The instance record"). Local nets have no
field.

## Tier-0 pipeline and aliasing

A group body is a long straight line of loads and stores of instance state, so
the tier-0 LLVM pipeline runs `early-cse<memssa>` and `gvn`, with the
MemorySSA and MemoryDependence limits raised to 100000 so that a big group is
not given up on. Two facts reach them as metadata: the base loads of the
instance record are `!invariant.load`, and the body of a thunk group carries
scoped `noalias` metadata for three scopes — the instance's own state, foreign
state, and the record — with the group's wake calls `noalias` against state.

## Scope: a group belongs to a unit

A group is one function lowered from a unit's code and run with an instance's
record, so every decision above is made on the unit and never on one
instance's context (`compute_fusion_groups`, ir/llvm/Groups.cpp): a process is
named by its def-local ordinal, and every instance of a unit gets the same
groups, in the same order, from the same ordinals. A group never mixes
instances. What differs between instances enters as a fact joined over them:

- V1 buckets key on the canonical events of EVERY instance, so two ports bound
  to one signal in one instance and to two in another (an interface member, say)
  are one sensitivity in the first and two in the second, and fuse only if they
  are one in all. Comb eligibility is the AND over instances, membership in a
  nontrivial SCC the OR.
- The wake graph of a unit is the union, over its instances, of the edges
  between two processes of ONE instance (a wake to another instance's process
  is an ordinary wake, so a group never needs one). A cycle only the union
  closes leaves no order that works for all instances, so those processes stay
  on the re-wake path; otherwise the member order above is topological in every
  instance, which is what the held wake word needs (a store to an earlier
  member would be a lost wake).
- A chain spanning instances is therefore one group per instance, scheduled
  normally. That is the cost of grouping on the unit: a chain whose every stage
  is its own instance (combchain) gets no fusion across the stages.

The groups of different instances that wait on the very same (signal, edge)
set then share ONE subscription: they are the rows of a schedule group, run by
one entry that owns the flag (module-split.md, Partition). Only V1 groups
(identical sensitivity, singletons included) share. Their members never write
a signal of the shared set, so no row can wake another's; the members of a comb
group wake each other by design and are ordered for it within their instance
only, so each comb group is a schedule group of its own.
