# Garbage collection (tier 2; fast paths tier 1; LRM 8.4)

The maintainer's decisions for reclaiming class objects: object model, heap,
roots, safepoints, generational policy, weak references, verification.
Normative, like `docs/design/architecture.md` (tier 2, "Memory", which holds
the one-line summary of these). Code that disagrees is drift unless the
decision here changes first. Supersedes `classes.md` and the class-body
row of `data-model.md`'s lifetime table.

Status: P0-P4 landed and the collector is unconditional (no uncollected mode,
see "No uncollected mode"). Track A (evacuation) and Track B (multi-mutator)
are proposals only.

**Not yet** marks a decision the code does not follow today.

Two constraints shape everything: multi-threaded simulation is a planned
milestone, so nothing may assume one mutator; and evacuation stays on the
table, so the object model is built to move objects though the shipping
configuration does not.

## Scope

- In: class bodies and the heap they own through managed properties (`string`,
  dynamic array, queue, associative array); event objects; `std::weak_reference`;
  `std::mailbox`, `std::semaphore` and `process` as ordinary traced class
  bodies (a `process` control block's raw pointers are typed `chandle` so they
  stay out of the handle-offset table; its lifetime is "as long as a user
  handle references its FINISHED/KILLED status").
- Out: everything with a working owner — coroutine frames, frame-local strings
  and containers, managed heap buffers, assoc entries stay explicitly owned and
  freed; a collector is not an excuse to delete an ownership discipline that
  works. `chandle` is a foreign DPI pointer: never traced, never reclaimed.
- Reclamation is unobservable (LRM 8.4 has no `delete`), so finalization is
  unconstrained: no ordering, resurrection or finalizer-cycle question. A
  finalizer is not a user hook; it runs at sweep, must not allocate and must
  not store a handle (both assertable).
- Alive means exactly: a handle in design state or a static property; in a live
  coroutine frame; in a live element of a traced container (assoc keys
  included); in a live class body; in a registered runtime staging image; a
  pending detached event trigger; an outstanding `ref` or interior pointer.

## Guiding decisions

- Write the collector, take no dependency (see rejected alternatives). The JIT
  already knows every object's exact layout, the hardest thing a binding must
  reconstruct.
- Tracing, not reference counting: cycles are UVM's architecture
  (`uvm_component` holds a parent handle and an assoc array of children;
  Verilator's refcounting leaks them, verilator#4651), and refcounting adds a
  retain/release per handle store, atomic under multiple mutators.
- Mark-region (Immix, Blackburn & McKinley PLDI 2008), not size-class pools: the
  one organisation that does not force the moving/non-moving decision. The same
  heap runs non-moving, generationally in place (StickyImmix) or with
  opportunistic evacuation as a policy, with bump-pointer allocation and no
  copying. This heap reclaims at the 16-byte granule rather than the paper's
  128 B lines.
- Evacuation is a policy, not an architecture; conservative roots do not force
  a non-moving heap (pinning is settled prior art: Bartlett 1988, MPS AMC, SBCL
  gencgc, CRuby, V8 Scavenger).
- Retrofit-expensive multi-mutator commitments are made now: allocation state
  is reached through one indirection from a mutator context pointer, never a
  link-time constant; all mutator-written collector metadata is byte-granular
  (parallel marking and card marking need no atomics); the barrier's
  fast test is race-free by construction. Poll sites, thread-to-process
  assignment and the rendezvous belong to the MT scheduler design.
- Collect at scheduler region boundaries: SV regions are globally ordered (LRM
  4.4-4.5), so any parallel scheduler must rendezvous there; the GC
  piggybacks on synchronisation the semantics already require.
- Precise heap and design state; conservative, validated, pinning coroutine
  frames (CoroSplit chooses frame layout, not us).
- No header word: collector state is a metadata byte beside the heap, found by
  address arithmetic, so `class_header_words()` stays 1, property GEP indices
  stay `1 + declIndex`, `$cast`'s negative-offset display arithmetic is
  untouched, and objects are 16-byte aligned (the 64-byte alignment is a
  coroutine-frame artefact of `rt_alloc`, 62% waste on a 24-byte object).
- Finalize, don't re-own: a per-class finalizer is the existing
  `emit_agg_deinit` walk; managed buffers keep owner-frees.
- Facts that forced this: LLVM's `RewriteStatepointsForGC` is unsound on
  coroutines (the ramp's statepoint carries no `gc-live` bundle; relocations
  are never written back to the frame); an `alloca` inside a coroutine is
  hoisted into the frame at a stable address (the registry-node mechanism);
  every class object already carries its descriptor at field 0; handles are
  bare aligned 64-bit words, so a store is never torn even under MT; the call
  ABI already threads one uniform context pointer (RNG state) through every
  call, so a mutator context pointer is an accepted cost.

## Object model

- A handle is the address of the object's first byte (16-byte aligned);
  size comes from the class trace map. Nothing precedes the body.
- The metadata byte of the first granule holds: `MARK` (the only generation
  state: old iff marked; a full collection clears every mark before marking,
  and there is no mark parity), `LOGGED` (remembered set holds the object),
  `PINNED` (named by a conservative root in the running collection; plus a side
  list cleared at its end), `FINALIZE` (class has a finalizer).
- Identity numbers (`rt_gc_identity`) name an object where an address would
  leak into output or key order (assoc keys on class handles, `%d`, `get_id`):
  assigned on first request from 1 in request order, never reused in a run, 0
  for null, kept in two hash maps beside the heap so unasked objects pay
  nothing. A collection forgets the numbers of unreached objects after marking
  (a stale entry would give the dead object's number to the next object at that
  address); a young collection checks only objects numbered since the last
  collection. Cost: one hash probe per conversion (+13% on a `by_obj[h]`
  lookup, +15% per `foreach` step, +54 instructions per key the collector
  visits).
- Objects do not move; no forwarding word exists. Moving is addable because an
  object's address is held only where the collector scans.
- Trace map per class (`clotho.classgc.<Ref>`): `{nhandles, nleaves,
  finalizer, handle_offsets[], leaves[]}`, at a design-wide constant negative
  offset from the vptr (one load from any handle). `leaves` reuses
  `rt_elem_leaf`, so tracing through a managed property and finalizing it are
  one table. `rt_elem_ops` is mirrored bit-for-bit by `elem_ops_ty()`: a
  lockstep two-file edit.
- Containers of handles are traced as root providers in their own right: a
  container payload is `malloc`'d, not GC heap, so a conservative frame scan
  finds only the pointer to the ring and rejects it. Live handle-bearing
  containers register at first handle element and deregister at deinit; the
  walkers respect ring wraparound and iterate the C++ `AssocMap` (entries
  relocate on rehash). Making payloads GC-allocated was rejected: it drags
  strings and arrays out of the ownership discipline already correct for them.
  This was the gate on UVM (`uvm_component` keeps children in an assoc array
  of handles) and is closed.
- Assoc keys are strong references: a class-handle key is normalized into
  bytes that are the only copy of the handle, so the collector decodes handles
  out of key bytes. `rt_elem_ops` carries `keyshape` as a program (nodes
  `skip`, `handle`, `string`, `seq`, `rep`, `map`), not a flag or offset table:
  a key may hold a handle at any offset, several, or behind a string or nested
  container. The shape describes the SERIALIZED key, not storage layout (a
  `getStructLayout` shortcut decodes the wrong bytes the moment a `byte`
  precedes the handle). `walk_key` reads with an explicit stack and bounds
  every read; a shape/bytes disagreement ends the run.
- After lowering a `chandle` and a class handle are both a 64-bit 2-state
  plane: a "this slot is a GC handle" bit is threaded from `lower_class_type`
  into slot and descriptor metadata, or a precise root table would trace DPI
  pointers. Event handles are traced like class handles everywhere one can sit.

## Heap

- 4 MiB chunks aligned to 4 MiB (record page, metadata, 119 blocks of 32 KiB);
  the chunk of an address is its low 22 bits cleared. One metadata byte per
  16-byte granule (6.25%): 0 free; top bit plus flags at an object's first
  granule; else distance back to it, capped at 127 (long objects walked in
  hops; an interior pointer resolves in one load up to 2 KiB). A hash table of
  chunks (by `addr >> 22`) says whether an address is in the heap; only the
  conservative scan and `rt_gc_find_object` consult it.
- Marks are bytes: racing markers write the same value, no CAS.
- An object over 32 KiB has its own aligned mapping in the same table. A dead
  one's mapping is kept for the next object of its size (map/unmap measured
  ~50 µs per object); a full collection returns, per size, mappings beyond what
  the last cycle allocated. Kept mappings count against `--gc-heap-max` and are
  given back before reporting the ceiling hit; they are not old generation.
- Sweep walks metadata object to object: marked stays; unmarked runs its
  finalizer if owed and its bytes are zeroed (freeing is zeroing metadata).
  A block with nothing marked is freed whole. A young collection sweeps only
  blocks and large objects allocated since the last collection, so its cost is
  what was allocated, not heap size. Partial blocks are listed by longest free
  run, one list per power of two. A full collection leaves as many free blocks
  as were allocated since the last collection (minimum one budget) and returns
  the rest of an empty chunk to the system.
- Allocation fast path is inline: bump the mutator's cursor, refill at a hole
  boundary, call out when the block is exhausted. The mutator context pointer
  is loaded, never a baked global, so MT can supply it by uniform parameter,
  frame field or TLS without touching the collector. Blocks are owned by one
  mutator at a time; block acquisition is one lock-free pop per 32 KiB.
  `new` never returns null (the site elides the check): after a failed
  collection the allocator takes the located-fatal path.
- Layout vs the replaced header-word collector: faster allocation (24-byte
  object 121 to 110 instr, with a finalizer 306 to 237) and handle-store
  barrier +5 instructions (find owner's metadata by arithmetic); worse for
  8-32 KiB objects (a 12 KiB object wastes a quarter of each block). Linking
  libsva's bundled compiler-rt had replaced libc's `memcpy`/`memset` family with
  a byte-loop `memset` that every baseline-code `new` called; libsva now keeps
  those names to itself in an ELF archive (24-byte alloc 101 to 59 instr).

## Roots

- Design state (`@clotho.state`, per-instance state, package variables, static
  properties): precise, via a per-region `clotho.gcroots` table; a young
  collection reads only the dirty cards (see Generational).
- Live coroutine frames (processes, blocking tasks, fork children):
  conservative, validated, pinning. An intrusive `{prev, next, base, size, ran,
  open}` node is an `alloca` hoisted into the frame by CoroSplit, linked at the
  ramp and unlinked at `coro_cleanup_bb_` (exactly two frame-free sites; all
  `llvm.coro.destroy` sites run the same cleanup). Registered length is
  `coro.size`, not `size + align` (`coro.begin` returns the aligned base).
  Plain functions and comb thunks cannot suspend, need nothing, and no shadow
  stack is pushed: per-call root cost is zero.
- Conservative here means every candidate word must land in a mapped chunk and
  a granule an object occupies; the same lookup resolves interior pointers,
  which is what makes a `ref` into a class property work with no epoch.
  Costs: scan time in the bytes of frames read, and retention of one object
  graph per stale slot until overwritten.
- An `initial` block's declarations are static storage (precise roots), not
  frame words; only per-activation locals (`automatic`, task/function locals,
  fork children) need the conservative path. A frame-root test is therefore
  trivially writable as a precise-root test that never consults the registry
  (happened twice); the test asserts `conservative_pins > 0`.
- Pinning: conservative hits are pinned for the collection; an object under an
  outstanding `ref` is pinned for the call.
- A young collection reads only frames that ran since the last collection or
  are `open` (parked in a task call that gave its callee a pointer it can
  store a handle through). A sentinel node splits the registry; the resume
  hook (two instructions, a byte test and cold branch) moves a frame ahead of
  it; a safepoint collection retires what it read. An emergency collection
  retires nothing (the interrupted coroutine already passed its hook). The
  soundness table (own coroutine, first segment, `ref`/output formals, `ref`
  chains, fork children via heap capture boxes, mailbox/semaphore waits,
  runtime wake-ups) is checked by `verify_frame_registry` in extra-assertion
  builds before every collection, by comparing each parked frame with what it
  held when it was retired: a frame is not cleared when it is allocated, so a
  word no store has reached can equal an address the heap uses later.
  Frame-local containers, registered ranges and NBA queues are separate root
  sets every collection reads.
- Other roots: managed containers reachable from the above (`rt_elem_ops`
  walkers, precise); intra-assignment staging records and NBA record queues
  (registered by shape at start-up; conservative words, or precise through the
  element descriptor); the runtime's own event records (pending `->>` chain,
  `->> #d` timer, `->> @(x)` subscription, dumped event; `event_gc_roots`).
  `$strobe`/`$monitor` bodies are zero-formal coroutines whose frames are
  registered. Not roots: wheel timers, wait buckets, the active ring, fork
  records (they hold frame pointers); VCD tables; `rt_ref_names`; `chandle`.

## Safepoints

- Collection runs at the scheduler's region boundary when the allocation
  budget is spent. The poll is an inlined byte load plus cold branch (no
  call); the byte is set only by the allocator, and a stress collection
  re-arms it. The frame registry is emitted only for coroutines that can hold
  a reference (`frame_may_hold_gc_ref`: any class-typed local, parameter or
  value, any `ref` formal, or anything reaching a handle through container
  elements or assoc keys, `reaches_class_handle`), exhaustive over the
  producers of a class-typed value; a false positive costs a registration, a
  false negative is a use-after-free. Without this, designs with no class paid
  +10% and one long-lived object +15%.
- Unsuspended-allocation hole: a loop that allocates without suspending
  reaches no boundary. An emergency collection runs at the allocation slow
  path after `kEmergencyFactor` (4) budgets with no collection, before the
  allocation (no half-built object), by the ordinary young/full policy.
  Failing loudly was rejected: the loop is legal SV. No stack base recorded
  (static init, tests) means allocation never collects. An event constructed as
  a container element never collects (`rt_gc_alloc_held`: the elements built so
  far sit in a buffer its container does not name yet).
- `--gc-heap-max`: growth past the ceiling (whole 4 MiB chunks) runs a full
  emergency collection, retries, then a located fatal at the `new` site.
  Counts the object heap only, not owned buffers. **Not yet:** the fatal does
  not list live bytes by class.
- Why collecting inside an allocation is sound: the collection scans the
  native stack and callee-saved registers conservatively (validated, interior
  pointers included, pinned; non-moving, so a pin is retention only); a store
  into a handle straight out of `new` carries the barrier and the fresh handle
  is live across any intervening emergency collection; a store through a
  `ref` or output actual is logged by the callee from the address
  (`rt_gc_note_ref_store`); a pointer into a malloc'd payload cannot be resolved
  to an owner, so a finalizer run by an emergency collection parks a buffer a
  stack word lies in and retests it next time (`buffers_park`); every place a
  staged nonblocking handle can sit is a root (block shadow as a scanned range;
  the `rt_nba_arr_slot` record queues registered once and read per
  collection; delayed-assignment records from allocation to release). The
  record queues were first claimed to be roots and were not; `gc_test` now
  stages through runtime indices and a virtual interface so a stale stack copy
  cannot hide it. A class-property NBA target is refused by the frontend.
  The scan loop is `no_sanitize("address")`.
- Buffers owned by objects (`GcBuffers.h`): `rt_alloc_checked` charges each
  string/container buffer, every free credits it (the count is exactly zero
  after a run that frees what it allocates), and growth by a budget raises the
  request flag (emergency at `kEmergencyFactor`). The kind policy compares the
  old generation (marked objects plus owned buffers) with its size at the last
  full collection; otherwise a young collection never frees an old dead
  object's strings. An associative array's key strings, hash buckets and key
  index come from the same allocator, so they are counted too.
- Cooperative `$finish` is a prerequisite: a `$finish` that longjmps out of
  live coroutines abandons frames and corrupts a registry that outlives them
  (`cooperative-finish.md`). At `$finish` the sweep finalizes every block, then
  releases it; that is what lets the `detect_leaks=0` overrides in
  `tests/data_model_test.cpp` and `tests/dynamic_array_test.cpp` be deleted.
- Under MT, region boundaries are already rendezvous points, so the last
  mutator to arrive runs the collection. MT adds only bounded-latency
  stopping for non-allocating loops: a poll (byte load plus branch at
  back-edges) or Julia's `mprotect`'d page (a `SIGSEGV` handler in a process
  that also hosts the DAP loop, one reason MPS was rejected). That is an MT
  decision. Per-mutator state assumed: cursor/limit, remembered-set cursor,
  registry list head, request byte, one cache line.

## Generational

- Sticky mark bits (StickyImmix): young collections trace roots plus the
  remembered set and stop at marked objects; old garbage accumulates until a
  full collection clears marks and sweeps everything. The mark is the
  generation; the kind policy is a growth rule over the old generation
  (`--gc-full-every=N` overrides); `--gc-stress` with no explicit
  `full_every` alternates young and full so both paths run.
- Object remembering, not card marking, for heap objects: a handle store
  tests the owner's metadata byte inline, `(meta & (MARK|LOGGED)) == MARK`,
  and calls `rt_gc_remember` only on the taken edge (sets `LOGGED`; a hot
  object costs one call per cycle). A card keyed on the store address would
  mark a card nothing scans, since container payloads are not GC objects; the
  owner must be remembered, and tracing the owner walks the container wherever
  its elements moved (so raw `memcpy` relocation needs no instrumentation).
- Design state is logged by 512-byte cards (one dirty byte per card at the end
  of each region, found by constant offset so shared code names nothing of an
  instance); a handle store tests the byte and calls `rt_gc_note_state_store`
  when clear. A young collection reads the handle slots of logged cards only;
  past `kLoggedCardsMax` or after a table registers it reads every slot. Sound
  because every slot a collection read names a marked old object. Stores
  through `ref`/output formals reach the same entry from the callee. A frame
  local needs no barrier (frames are read as above).
- A state-resident container is a root-table entry with flag bytes of its own
  (one per word of every signal holding one); a mutation that adds a handle
  (push, insert, element store, assign/move, `new[n](old)`, an assoc entry,
  at any depth) logs the outermost container. A young collection walks logged
  containers only, so a million-handle queue is not walked because a nearby
  slot changed. Moving handles within a container (sort, ring growth) and
  removing them log nothing. `verify_cards` checks card bytes and container
  flags agree with the log, and that no unlogged slot names a young object.
- Two use-after-free bugs shipped with the phase and were found by running it:
  (1) parity marks are sound only if every collection stamps every live
  object; generational skipping left an old object's stale mark equal to the
  current epoch, so a full collection read a live object as marked and freed
  it; lengthening the cycle cannot fix unbounded staleness (Julia has four
  states for this reason). (2) one predicate, `is_marked_word`, served both
  "may this collection free it" and "has this collection been here", so the
  forced remembered-set mark was refused for exactly the old objects it exists
  for. Both mechanisms are gone (one mark bit cleared by full collections;
  the remembered set traces by its own path, `push_marked`).

## Weak references (LRM 8.30)

- `std::weak_reference #(T)` is an ordinary class with a synthetic body;
  it is weak by its class: the trace map omits the referent's offset and gives
  it as `weak_referent`. After marking, the collector nulls the referent of
  every weak reference it reached whose referent is unmarked
  (`clear_weak_referents`), before finalization or sweep; one pass clears all
  weak references to one referent (8.30.1 atomicity). A young collection
  examines only weak references it marked: a referent is written only at
  construction and by `clear()`, so a surviving weak reference names a marked
  object or null.
- Only a collection at the scheduler's safepoint clears. An emergency
  collection keeps every referent (`keep_weak_referents`), so a design sees a
  weak reference change only between time steps. The scheduler edge where the
  wheel is idle is not a safepoint (the run ends; a woken waiter would have no
  time step to run in).
- `wait (w.get() == null)` (8.30.3): a specialization some `wait`/`@` reads
  carries a second field, the referent's change notifier; `clear()` fires it as
  any store to a waited-on property does; the collector pends it on the `->>`
  chain and the safepoint fires that chain on the cold side of its poll, so
  waiters run in the active region of the time step beginning. `get_id`
  (8.30.5) is the identity number.
- What a design sees depends on when collections run (`--gc-nursery`,
  `--gc-full-every`, `--gc-stress`); a cadence that never collects never
  clears. `tests/weak_reference_test.cpp` states what each cadence must do.

## Events and lifetime

- An event object is the second collected family, with a trace map the runtime
  owns. A process suspended on `@(ev)` keeps `ev` alive through its waiter
  node in the frame; the runtime's own records of an event hold a reference
  with no handle anywhere and are roots until consumed; what waits on an
  event object (target of `->> @(c) e`, value of `x <= @(c) v`) is reachable
  only while `c` is.
- A dead process's frame is freed and unlinked, so objects held only by its
  locals die at the next collection.
- Unchanged: `null` is all-zero; `==` is one `icmp`; the null-deref fatal path;
  `$cast` reads field 0; subroutines pass a raw pointer; DPI cannot receive a
  class handle, so there are no external roots.

## Evacuation (Track A, not started)

- Gated on measured nursery survival rate and fragmentation from P3, not
  taste. High survival favours in-place StickyImmix; low survival makes a
  copying nursery (GenImmix-shaped) and evacuation worth its prerequisites.
  The UVM-survival hypothesis (a transaction crosses many collections) is the
  maintainer's and unverified; no public UVM allocation measurement exists.
- Evacuation buys compaction and locality, not allocation throughput (bump
  allocation already gives that). V8 supports the position: a mature engine
  with this churn profile kept a moving young generation and pins where
  conservative roots intrude; its non-moving MinorMS was not launched.
- Prerequisites, each useful alone: assoc keys must not hash addresses
  (done: keys carry identity numbers, so `first`/`next` order is first-numbered
  order, the same every run); `ref` into a class property pinned for the call;
  **Not yet:** `rt_ref_names` stays address-keyed and must never be extended to
  class-owned containers until it is not; **Not yet:** the runtime's event
  records hold an event's address where the collector reads it but could not
  update it. Deliverable: `--gc-defrag=off|opportunistic`.

## Multi-mutator (Track B, not started)

- Co-designed with the MT scheduler: parallel marking over work-stealing deques
  (byte metadata means no atomics), per-mutator block ownership, card buffers
  and registry lists, rendezvous at the region barrier, polls for bounded
  stopping. Native TLS would make RTDyld's TLS support (`Jit.cpp`) a blocker and
  put JITLink migration on the critical path; the allocator does not care.

## No uncollected mode

- Every phase first shipped behind `--gc[=off|on|stress]`; the flag is gone.
  Evidence: median 0.0% simulate delta over the 12 runnable perf cases
  (corpus -1.7%, worst +2.3%); allocation-heavy designs about 2x faster
  (4M short-lived objects 196 ms uncollected, 96 ms collected); a UVM-shaped
  run 28% faster at 44% lower peak RSS; nothing refused that was accepted
  before. Only cadence and budgets remain on the CLI (`--gc-stress`,
  `--gc-stats`, `--gc-nursery`, `--gc-heap-max`, `--gc-full-every`).
- The cost, accepted for one code path instead of two: no byte-identical-with-
  collector-off oracle (replaced by the never cadence below) and no
  command-line workaround for a collector bug. `rt_gc_enabled()` left the ABI.
- Nothing is refused that was accepted before the collector: container
  elements, aggregate leaves and assoc keys containing class handles all work.

## Verification

- No differential oracle exists (collection is unobservable, iverilog cannot
  check it), so: (1) cadence identity: every `tests/gc_test.cpp` design prints
  the same bytes at three cadences — never (a budget no run can spend; the
  reference, since nothing can be freed early), ordinary, and `--gc-stress`
  (the one that bites: a missing root is sensitive to when collection
  happens); the rest of the suite runs ordinary only. Reachability cases run
  a filler that recycles and poisons freed granules (a wrongly freed object
  reads `0x5A5A5A5A`, an absolute expectation) and give the object a `string`
  property so the mistake is also a heap-use-after-free under ASan. (2)
  LeakSanitizer with the `detect_leaks=0` overrides removed; on the churn
  design uncollected leaks 571,256 bytes in 10,201 allocations, collected
  none. (3) Bounded peak RSS in `perf.py` via `$finish(2)`. (4) `sim_ms` flat
  on the existing cases via `cloud/run.sh`.
- Debug modes: `--gc-stress`; heap verify after each collection (metadata
  parses, descriptors known, extents and `FINALIZE` flags match, every handle
  field names an object, no unlogged old object holds a young one; 2.3x slower,
  so only under `CLOTHO_EXTRA_ASSERTS`); a root cross-check that scans frames
  precisely and conservatively and diffs them (the difference is the
  false-retention number; also what would qualify a precise frame map);
  pin audit (built: collection-scoped pins asserted held, then none left).
  **Not yet:** the root cross-check is specified, not built.
- Evidence at landing: suite and 43 `gc_test` cases pass under ASan+UBSan;
  generational young collections 3.3x-5.9x cheaper than forcing full and
  nearly flat as collection count triples (20,000 live nodes, 1 live object
  reported at last young collection); a UVM-shaped tree keeps exactly its 45
  live components through 4,000 transactions; sparse one-object design +6.5%
  within this harness's noise (`perf.py` on quiet baremetal, the actual gate,
  has not been run).
- Perf gate: picorv32, hazard3 and gate_rca allocate no class objects and must
  be exactly flat; the barrier is emitted only at handle stores into heap
  objects; no per-call, per-suspend or per-region cost is added. **Not yet:**
  `perf.py` has no peak-RSS metric (`FinishStats.peak_rss_kb` exists). New
  shapes (`churn`, `tree`, `latency`, `strings`, `handles-in-containers`) go
  in `bench-sched/gen.py` then `tests/perf/cases/`.
- Collector code style: explicit mark worklist (never recursion) with a
  growth policy and assertion; layout relations asserted as compile-time
  constants; two assertions per collector function (validate-on-allocate plus
  validate-on-trace).

## Rejected alternatives

- MMTk: no Windows backend, arm64 Tier 3, no C API (a Rust binding crate
  implementing 7 traits), reserves ~15 TiB of VA. Its plans are the right
  shape, so names are borrowed, not code.
- BDWGC: suspended coroutine frames are invisible (an object referenced only
  from a suspended fiber's stack was collected and reused); `GC_add_roots`
  aborts past 2048 regions; 963/1000 handles in a `std::vector` collected
  live; precise marking and generational mode exclude the fast path;
  non-moving forever.
- Ravenbrook MPS: no clang/MinGW-w64 platform (`#error` on MSYS2 CLANG64);
  owns `SIGSEGV`/`SIGXCPU`/`SIGXFSZ` process-wide against the DAP loop; no
  model for roots in heap coroutine frames (O(live processes) per trace).
- LLVM statepoints: cannot describe these roots and silently miscompile.
  `gc.root`/ShadowStackGC: one global chain, no per-coroutine head, high
  per-call cost. Reference counting: cycles, atomic RMW under MT, needs the
  fifth `rt_elem_ops` lifecycle kind class handles were admitted to avoid.
  Per-process heaps: SV handles are shared mutable references with no
  ownership boundary. Per-region bump-and-reset: nothing marks an object
  region-local (viable only with escape analysis).

## Open

- Precise frame roots, ever: only if the root cross-check shows material false
  retention.
- Where the emergency-collection hard cap sits, and whether crossing it is
  reported (`--gc-stats`) or silent.
- How much MT scaffolding belongs in the allocator now; whether the MT design
  wants native TLS.
- Compaction of the large-object space; user-visible pinning; `%p` of a handle
  (under Track A an id, not an address).
- `docs/TODO.md` M4 has no tracked GC item.
