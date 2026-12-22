# Architecture decisions (tier 2)

The maintainer's decisions for tier 2 (`docs/PRINCIPLES.md`, review tiers): the
IR, analyses and the compilation pipeline, memory management, containers and
classes. They are normative. Code that
disagrees is drift unless the decision here is changed first.

One rule applies throughout: a fact has one source of truth. Two pieces of state
that must be kept in agreement are a design smell, even when an assertion keeps
them in step.

## IR structure

- Early exits end a region by convention and joins go through memory.
- A body's instructions are parallel arrays, never heap nodes linked by pointers.
- An instruction has a small fixed payload; larger data lives in per-opcode
  records in one word buffer per body.
- Backend scans use default arms and one of the two operand-walk APIs is not
  exhaustive.
- One opcode per distinct operation, in an 8-bit field.
- Mutable variables and sub-objects are places: a root and a chain of selects,
  read and written by explicit loads and stores, with no phis.
- Waits are instructions and a sensitivity-list process loops implicitly.
- Bodies, foreign imports and compiler-synthesized deferred bodies have separate
  tables and ids (tentative).
- Process locals and temporaries are design-level variables.
- The IR describes the design per instance.
- Types and constants live in one append-only pool with one untyped handle
  space.
- The IR is frozen after construction; analyses add side tables, and LLVM's
  optimizer does the simplifying.
- The verifier checks typing only.
- The IR has a readable dump only.

## Analyses and pipeline

- Facts are split between the whole-design analysis, scans inside the code
  generator and frontend AST pre-scans.
- Compile-time value reasoning uses purpose-built analyses (the may-z fixpoint, a
  separate evaluator for folding with pinned inputs).
- Identical instances are detected after lowering by comparing printed code.
- Compilation is serial up to finished modules.
- There is no compiled-code cache.
- A body's code depends on the wake bits of its bound ports
  (`PortLayout::need`, `all`), and on waiter fan-out, feature gates, may-finish
  tests, source text, fusion groups and reuse counts.
- Optimization effort is chosen for the whole design for now.
- Clotho relies on LLVM's passes, wiring them in where its pipeline leaves them
  out, and writes its own only when LLVM has none for the need or LLVM's costs far
  more than a cheap one of ours. Wiring is a smaller burden than a pass to keep
  current, debug and reason about for performance cliffs.
- Code layout is one such. The code generator states facts, not shapes: a call
  that is exceptional by what it does (a severity report) is `cold`, and a guard
  that is rare by construction (a store's change test, an invalid select's path)
  carries `!prof`. LLVM's branch probabilities spread both to every path, and its
  machine block placement lays out baseline code and LLVM O3 mode from them
  (`generate_object`; baseline code through a documented profile hack).
  Data-dependent RTL branches carry no hint.
- `build` links one module and compiles it serially.
- The code generator re-checks and stops at its first refusal.
- Code-shape switches remain, some never compared against their switched-off
  shape.
- Settings are one struct: what changes generated code is fixed at build time,
  and a run-time subset is handed to the runtime at start.

## Memory

- Class objects are reclaimed by a purpose-built tracing collector.
- The collector owns class objects only; string and container buffers have one
  owner that frees them, and the collector traces through them.
- Every built-in handle kind (fork capture boxes, semaphores, mailboxes, process
  objects, events, covergroup instances) follows one discipline: a collected
  object, with a finalizer for any native resource it owns. Covergroup instances
  live until the run ends.
- A covergroup instance's results outlive it: its finalizer folds them into the
  type's record, an instance with `option.per_instance` set keeps its own record
  as well (LRM 19.7 requires that one in the report), and an instance with its own
  sampling event stays reachable while that event can fire.
- Collection is generational: an object is old once a collection has marked it.
  That bit is the only generation state; it is kept beside the heap, not in the
  object, and a full collection clears it first.
- Objects do not move, but only what the collector scans may rely on that: an
  object's address is held in object fields, design state, frames and the stack
  and nowhere else, and identity and ordering never use it, so that moving can be
  added. Where a handle must stand for its object outside those places (the bytes
  of an associative-array key, formatted output) it is the object's identity
  number, assigned on first request and kept in a table beside the heap. The
  runtime's own records of an event (a `->> #d` timer, a `->> @(x)`
  subscription, a dump variable, the table of events that are a control) hold its
  address where the collector reads it but could not update it.
- Suspended frames and the native stack are scanned conservatively; object
  fields and design state are scanned precisely.
- A young collection costs what happened since the last collection (allocation,
  logged writes, frames that ran), never the size of the design. Design-state
  handle slots are read by dirty card, each state-resident container is walked
  only if a mutation of it was logged, and a frame is read only if it ran or a
  callee can store into it. Each one walks every container local to a frame.
- Every dead object with a string or container property runs a finalizer.
- A handle stored through a `ref` argument is recorded by a barrier in the
  callee, which finds the owning object from the address, or from the witness
  chain when the place is an element of a container. An output argument is
  never such an element: the caller assigns a temporary to it after the call.
- Any process may run on any worker thread, but two run at the same time only
  when what they may access does not overlap with a write, and a run is
  reproducible. So values and containers need no protection against concurrent
  access, and their buffers stay with their one owner. One thread runs every
  process.
- An object's metadata is found from its address in constant time: chunks are
  aligned and carry their own metadata, and a table of chunks says whether an
  address is in the heap.
- Free space is reclaimed at the 16-byte granule, with one metadata byte per
  granule.
- An object has no collector header: its flags are in its granule's byte, and
  objects are 16-byte aligned.
- An object too large for a block has its own mapping, found through the same
  table. A dead one's mapping is kept for the next object of its size.
- After a full collection, empty chunks and kept mappings beyond what the last
  cycle allocated go back to the system.
- A young collection runs after a fixed amount of allocation (8 MiB, counting
  the buffers objects own).
- A full collection runs when the old generation has grown by a fixed factor
  since the last one: what a collection has marked and the buffers it owns, never
  the committed heap, which includes the young budget. The factor is a constant
  of the build.
- A collection runs at the end of a time step once the budget is spent, and
  inside an allocation only past an overshoot or at the heap's ceiling.
- The heap may be given a ceiling. Reaching it collects everything and, if that
  is not enough, ends the run with a located fatal.
- There is one global allocation state, and frames register themselves in a
  list.
- The metadata is laid out so that stopped workers can mark in parallel; the
  marker itself stays single-threaded.
- Finalizers run in the collection that finds their object dead.
- `std::weak_reference` is weak by its class, not by a mark on the pointer: the
  class's trace map leaves the referent out, and after marking the collector
  clears the referent of each weak reference it reached whose referent is
  unmarked. Collection timing is then visible to a design, so a collection
  happens at a point that is a function of the run, never of thread timing.
- Weak references are cleared only by a collection at the scheduler's safepoint. A
  collection run from inside an allocation keeps every referent, so a design sees
  a weak reference change only between time steps, and a wait on `get()` is woken
  at the safepoint, before the next time step runs.
- The scheduler edge that finds the wheel idle ends the run and is not a
  safepoint.
- An object's identity number (`weak_reference::get_id`, the order of an
  associative array keyed by a class handle) is assigned on first request and
  kept in a table beside the heap, so objects that never ask pay nothing; the
  pass that clears weak references drops a dead object's entry.
- The collector is checked three ways: each design in the collector's tests runs
  at three collection cadences (never, ordinary, stress) on one code path and its
  output must not change; a heap verifier runs after each collection in
  extra-assertion builds; and a model-based test drives the collector's C
  interface with random graphs, stores and collections against a shadow
  reachability model. A design in which the collector can clear a weak reference
  states its output for each cadence instead.

## Containers and classes

- A `ref` into relocatable storage (a container element) is a fat record holding
  the indirection and any offsets, listed in its container, which repoints its
  records when it relocates; other refs cost nothing. Containers keep a
  relocation counter that refs re-check on access.
- Dynamic arrays are exact-size and a queue edit always shifts the later
  elements.
- Operations that need no memory management are compiled inline; the rest call
  the runtime. Generated code stays lean, not over-inlined. A queue's element
  operations are the exception (next bullet). Every other container
  and string operation except element access and `size()` is a runtime call.
- One container engine is written once, in the runtime's C++. It is also
  compiled to LLVM bitcode that the backend links into each design module that
  calls it, so the element descriptor each call passes is a constant the optimizer
  folds. Per-element-type behaviour (copy and destroy) is generated code stored as
  constant function pointers in that descriptor, and becomes a direct call once
  inlined. Single-element operations inline, loops stay one copy per layout, and
  sites that run once and memory management stay runtime calls
  (`containers.md`, "The queue engine is compiled into the design"). The queue uses
  it, and the encoder of struct and container keys; everything else in dynamic
  arrays, associative arrays and strings interprets a layout descriptor in the
  runtime.
- Associative arrays are a hash map with a sorted index rebuilt after each
  insert or delete.
- Every associative-array key is serialized to bytes.
- Array methods with a per-element expression (sort with a key, find, unique,
  reductions with a clause) are expanded by the frontend into primitive IR.
- Virtual calls dispatch through a per-class method table.
- A wait on a class property is woken by hidden per-property notifier fields.
