# Classes (LRM 8)

Tier-3 decisions for class support: object layout, dispatch, identity, copy,
and the property-wait mechanism. Normative, like `docs/design/kernel.md`/
`architecture.md`; code that disagrees is drift unless the decision changes
first. `**Not yet**` marks such drift.

## Object layout and reference semantics

- A class handle is a 2-state 64-bit scalar (like `chandle`), not a `{ ptr }`
  struct: handle assignment is a plain `i64` store, identity a plain `icmp`,
  pass-by-value the ordinary scalar-arg path. Only `ClassNew` (alloc + power-on
  + `ptrtoint`) and `HandleDeref` (`inttoptr` → an aggregate lvalue rooted at
  the object body) are new.
- The object body is `[ descriptor ptr ] ++ agg_storage_ty(properties)`; the
  header occupies field 0 of every class (not only polymorphic ones — see
  Runtime type identity) so a base handle addresses a derived object at the
  same offsets.
- Inheritance uses prefix layout: a base's flattened property table is copied
  first (`lower_class_type`), so an inherited property keeps its base-relative
  index and upcast is a no-op on the pointer. A non-virtual method binds
  statically (slang resolves it from the handle's static type).
- Classes are interned nominally, not structurally like unpacked structs:
  `class_type_cache_` is keyed per slang `ClassType`, and a never-deduped
  `fields_id` stops two empty classes from unifying.
- A self-referential property (`class Node; Node next; endclass`) resolves
  with no fixpoint: the class `Ref` is interned (empty) before its property
  table is filled, because a handle is just a pointer and needs no body
  layout to exist.
- A method is a `FunctionId` with `this` spliced in as formal 0
  (`sub.thisVar` present ⇒ `fn_local` first, so Local 0 = `this`); `this` and
  any class-handle argument route through the scalar-pointer ABI, never the
  aggregate copy-in that deep-copies a struct formal.
- Object lifetime is the tracing collector described in `architecture.md`
  (Memory) / `garbage-collection.md`, not refcounting; no `rt_class_retain`/
  `release` exists.

## Static members and eager initialization

- `static` (LRM 8.9) is one slot shared across every instance and inherited by
  derived classes — persistent module-signal storage keyed by the property
  symbol (`declare_static_prop`), not in the per-object body. Reached as
  `obj.p`, `C::p` or a bare `p`, all routed to the same signal.
- Initialization is eager (LRM 6.21/8.9: usable before any object exists). A
  design-wide pre-pass forces every static property's initializer before
  first use: package/`$unit` statics on the globals `Lowerer` (once per
  design), module-scope class statics on each top that can see the module's
  signals. Generic specializations are enumerated from each
  `GenericClassDefSymbol`'s map, sorted by rendered name (needed because a
  specialization can be named only through a typedef, as UVM's factory
  singletons do). Order is implementation-defined; a read of another class's
  static forces that initialization first.
- A `$unit`/package generic specialized with a module-local type is NOT
  global — it depends on the module's own instance and is built on that top's
  `Lowerer` instead, sharing one signal per static with the module class.
- `local`/`protected`/`const` carry no runtime effect: slang enforces them at
  elaboration.

## Registration safety

`lower_class_type` interns a class only once its own base is fully resolved,
and `compute_vtable` treats `class_vslot_` membership as "done, further calls
are no-ops". Two distinct ways existed to leave a class "interned but never
described" (a crash the backend reports as `class without a descriptor`): base
recursion racing a forward-declared-subclass property, and an unsupported
property type (`covergroup`) throwing between interning and `compute_vtable`.
Both are closed: the first by re-checking the cache after base recursion
returns and adopting the Ref a reentrant call already minted; the second by
un-interning on the way out if anything after `bind_class_type` throws, so a
later reference gets an honest located refusal instead of reusing a landmine.

## Virtual dispatch

- A class is polymorphic iff it or a base declares a virtual method; it
  propagates down uniformly.
- Vtable slots are keyed by method **name** per hierarchy
  (`compute_vtable`/`class_vslot_`), not by an override-chain identity — this
  is what lets a pure virtual (a `MethodPrototypeSymbol`, which slang never
  links to its concrete overrides) share a slot with them.
- A virtual call lowers to `CallVirtual {resolved-method, slot, receiver
  class, args}`; the backend loads the callee from the receiver's vtable and
  shares argument marshaling with a direct call. The signature source
  (`virtual_sig_id`) is read independently of the vtable — `compute_vtable`
  lowers bodies before calling `set_vtable`, so sourcing from the vtable would
  see null mid-computation for a method that virtual-calls a sibling.
- `super.method()` binds statically, detected syntactically (slang gives it a
  null `thisClass`, indistinguishable from a bare in-method call otherwise).
- A virtual task's slot holds its coroutine ramp function pointer;
  `TaskCallVirtual` drives it through the same ramp/resume handshake as a
  direct call.
- An abstract class's unoverridden slot is filled by a prototype-built
  signature stub (`build_pure_stub`: `this` + formals from the
  `MethodPrototypeSymbol`, body never executed) covering every return shape
  (scalar, non-scalar via the frame-lvalue return, coroutine for a task).
- A virtual call returning a non-scalar reuses the same inline-allocated
  return temp as a direct call; `CallVirtual`/`TaskCallVirtual` are recognized
  everywhere a `Tag::Call` is scanned (by-pointer-arg ABI, comb-fusion
  legality, has-call detection).

## Parameterized classes

`class C #(...)` needs no dedicated machinery: slang monomorphizes each
`C#(args)` into a distinct, fully-substituted `ClassType`, so each
specialization lowers as an independent nominal class, keyed by
`class_type_cache_`. An `obj.param` read folds to the specialization's
constant (slang cannot, since the receiver is a runtime handle). Cross-module
specialization identity inherits the existing per-`Lowerer` class-cache
limit — two modules using `C#(int)` intern two nominal Refs — not new here.

## Runtime type identity and `$cast` (LRM 6.24.2 / 8.16)

Every class carries a descriptor pointer at object-body field 0:
`{ [16 x i32] display; [N x ptr] slots }`, object header pointing at `slots`
(slot 0), matching the Itanium C++ ABI's `vptr[-1]` shape for `typeinfo`.

- **Cohen's display, not interval numbering.** `display[d]` is the type id of
  the ancestor at depth `d`; `$cast` to depth `d`/id `i` is one load + one
  compare, both constant at the cast site. Chosen over DFS interval numbering
  because a display entry needs only the class's own chain — ids are minted
  on demand with no whole-forest barrier, friendlier to future incremental
  compilation. Id 0 means "no class" (both display padding and a zeroed word).
- Display width is fixed (`ir::kMaxClassDepth` = 16); a deeper chain is a
  located refusal.
- Ids are design-wide, keyed on the slang `ClassType` — two tops interning one
  class as two Refs emit two descriptors, so ids (not descriptor addresses)
  are what's compared.
- Only case 2 of LRM 8.16 reaches run time: ancestor-or-self and literal
  `null` always succeed as a plain assignment, two unrelated types always
  fail as a constant 0 (single inheritance makes this exhaustive); the test
  is branch-free, a null handle reading a static all-zero stand-in rather
  than faulting.
- **Deliberate reading of an ambiguous clause:** a run-time-null source
  succeeds. LRM 8.16 case 2 requires "an object that is assignment
  compatible" and null is not an object, but the closing sentence only forces
  failure "when the source and destination types are not cast compatible" —
  redundant if every null source failed. iverilog has no `$cast`; Verilator
  answers 1, agreeing.
- The task form of a failed cast is a run-time fatal (LRM 6.24.2), through
  the same path as `$fatal`.
- Interface classes (LRM 8.26) are a DAG, so the descriptor also carries a
  dense bitmap of implemented interface ids (one load + AND) and an
  interface-method table indexed by a design-wide method-name index — a
  dispatch through an interface handle costs exactly what an ordinary virtual
  call does. Full design in `interface-classes.md`.

## Shallow copy (`$copy`, LRM 8.12)

`dst = new src` allocates a second object and copies properties without
running the constructor or declaration initializers. Per property, the
existing type-directed copy dispatcher decides (string/container properties
deep-copy, a class-handle property is a plain 64-bit store — "objects are not
copied, only their handles"); static properties are untouched (shared, LRM
8.9). Because the object model carries no size/type word outside the vtable,
copying the *source's* dynamic class (not the static handle type) needs
dispatch: a polymorphic class reserves a name-keyed `$copy` vtable slot
holding a synthesized `(handle) -> handle` thunk that allocates its own class
and copies its own flattened fields; `new src` becomes a `CallVirtual` on
that slot. Every class has a descriptor and so a `$copy` slot, including a
non-virtual hierarchy — needed because `$cast` can observe a slice that a
static-type-only copy would silently produce.

## Null handle dereference (LRM 8.4)

A non-static access through a null handle is a located fatal, not a fault:
every `HandleDeref` emits a cold-branch compare-to-zero calling
`rt_null_handle` (a diagnostic with file/line/caret under the object
expression) rather than trapping as an unattributed `inttoptr 0` segfault.
The one deref that skips the guard is the one rooted at `ClassNew` itself
(the property default-initializer store), since that address was just
returned by `rt_alloc`.

## Class-scope member visibility (LRM 8.6, 18.5, 19.4/19.5)

A method body, constraint block, or embedded covergroup expression may
reference any member of its own class regardless of declaration order — an
explicit LRM exception to SV's declare-before-use default that clotho
otherwise enforces everywhere (module scope, `$unit`, and a class's own
property-initializer expressions, which stay positional). The defect was
entirely in vendored slang: `Lookup::unqualifiedImpl` unconditionally
re-anchors to a positional location on every scope-chain hop, including the
one hop that lands on the class scope itself, where order should not matter.
Fixed at that one choke point (skip the re-anchor when the next scope is the
class itself) via `patches/slang-class-forward-ref.patch`, applied through
the `slang` `FetchContent` `PATCH_COMMAND` (idempotent against a checkout
that already carries it).

## Waiting on a property (LRM 9.4.2 / 9.4.3)

`@p`, `@(posedge p)`, `wait(<cond over properties>)` and `@(method-call or
computed expr)` all work; UVM's `uvm_event`/`uvm_queue`/`uvm_sequence_base`
were the blocking real-world cases (silent, never-wakes hangs, since a
property is heap storage, not a signal the generic `wait`-lowering's read-set
collector sees).

- **Mechanism:** a property something waits on gets a hidden `event`-typed
  sibling notifier per (property, edge actually used), interleaved
  immediately after the property (not appended) so prefix layout stays a
  base-relative-index invariant across the hierarchy. Waiting is literally
  `@(obj.<hidden event>)` — no new IR op, no new wait engine.
- **Scalar properties** (integral, class/interface/chandle/virtual-iface
  handle, real/shortreal, string): classified at the store by comparing old
  vs. new word, the same `emit_edge_facts` a signal store uses — a real
  compares by bit pattern (`-0.0`→`+0.0` is a change, a bit-identical NaN
  store is not), a handle's value *is* its bits. A `string` is the one
  exception: its word is a buffer pointer, not its value, so it is
  bracketed — content snapshotted before the write, compared with
  `rt_string_cmp` after, firing only on an actual difference.
- **Container properties** (queue/dynamic/associative array): no old/new
  word exists, so the notifier fires on **mutation**, not value change. This
  is sound only because of the `wait`/`@` asymmetry: `wait` is level-checked
  and re-tests on every wake (over-firing costs one retest; under-firing is a
  permanent hang), while `@` requires exact change detection and a
  push+pop pair is a mutation that is not a change. So `@` over a
  container-dependent expression cannot use the mutation notifier and is
  lowered as a sampled wait instead (below); only `wait` reaches it, so only
  `Edge::Any` is ever needed. The mutation surface is enumerated exhaustively
  by classifying every site that takes a writable container handle pointer
  into `Read`/`Mutate`/`Place` (no default), covering queue/dynarray/assoc
  mutators, element writes (fire from the write site instead, since they
  don't touch the handle), and `ref`/`output`/`inout` formals (fire at the
  call's return, since a `ref` may be written after a suspend).
- **Aggregate properties** (unpacked struct/union, fixed unpacked array): one
  whole-object any-change notifier, no edges (slang rejects `@` on a whole
  aggregate anyway); any leaf store or whole-object copy fires it.
- **Event properties:** need no notifier — the property already IS an object
  with a waiter list. The only gap was resolution: a bare `@e` (a
  `NamedValue`) fell through to the signal path instead of the event-handle
  path that `@(obj.e)` already used; fixed by admitting an event-typed
  instance property in `event_wait_needs_handle` so the object is resolved
  when the statement executes (fixing `@(c.p)` inside a forked process too).
- **Waiting through a method / over a computed expression:** a body reached
  by any call in the expression (including through a virtual or interface
  dispatch, since any override may run) gets scanned for instance properties,
  built-in-class reads (`mailbox`, `semaphore`, `weak_reference`,
  `process::status`), and signals. An instance property reached only through
  a call gets one notifier **shared across every object of the design**
  (LRM 9.4.2's "may... even if not referenced" licenses the over-approximation).
  Anything not expressible as one of the rungs above (a container-dependent
  expression, a method result, a fork-captured aggregate) is lowered as a
  **sampled wait**: park on every notifier the expression depends on, and on
  each wake compare a snapshot taken when the process last ran against a
  fresh sample, looping until it actually differs. A list mixing a sampled
  term with a signal/event term is refused (a wake can't be attributed to the
  right term).
- **Zero cost when unused**, enforced by construction and pinned by tests at
  every rung: a property nothing waits on gains no field, no store barrier,
  and no descriptor change; a design-wide pre-pass (`WaitPropScan`) decides
  the set before any class is laid out.
- **`$copy` skips notifier rows** at every rung: copying the handle would
  alias one waiter list into two objects and orphan any waiter already parked
  on the destination.
- Oracle: Verilator 5.050 agrees on every runnable shape (including aborting
  on the same too-early handle resolution bug clotho fixed); iverilog rejects
  these constructs outright and is not an oracle here.
