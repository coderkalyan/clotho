# Data model: storage, places, refs, lifetimes (tier 3)

The maintainer's decisions for how every SV type is stored, addressed and
passed: storage classes, the lvalue (place) model, `ref` and its epoch
checking, the container element-descriptor ABI, associative-array key
encoding, and passing modes. Normative, like `docs/design/kernel.md` for
tier 1. Code that disagrees is a bug unless the decision here changes first.
Supersedes the per-feature scope-outs in `dynamic-arrays.md`,
`queue-nba-and-nonpod.md`, and `ref-args.md`.

**Not yet** marks a decision the code does not follow today.

## Storage classes

- Every SV type maps onto exactly one of four storage classes — Plane,
  Managed, Aggregate, Void — the only type classification the rest of the
  model consults, total over `ir::Type::Kind`, in one place
  (`src/ir/TypeModel.h`).
- A packed anything (struct, union, tagged union) is a Plane: one flat bit
  vector, member access is a `PartSelect`, never a GEP. No aggregate
  machinery needed.
- A class handle is a Plane with reference semantics (copy is pointer copy,
  `==` is identity), not Managed. The object body is an Aggregate, reached
  only through `HandleDeref`.
- Managed is closed under nesting: a managed leaf inside an Aggregate, or a
  managed element inside a Managed container, is described by the same
  `rt_elem_ops` descriptor recursively, no depth limit.
- Trivially copyable (no managed leaf at any depth, whole-object copy may be
  one `memcpy`) and trivially relocatable (no self-pointers, a *move* may be
  one `memcpy`) are kept distinct. Every Clotho value type is relocatable,
  managed ones included — what licenses containers' bulk `memcpy` shifts
  (ring growth, insert/delete) even for string elements.

## Places (the lvalue model)

- An lvalue is a place `(root, path)`, resolving to one byte pointer plus the
  storage class of the selected sub-object. Roots: `SignalStorage` (static,
  not relocatable), `FrameSlot` (one activation, not relocatable), `RefPtr`
  (callee's activation, borrowed, inherits the actual's relocatability),
  `ClassBody` (until freed — never, today), `HeapElem` (dynarr/queue element,
  relocatable), `AssocSlot` (relocatable). Path steps (`field`, `elem`, `key`,
  bit/part/dyn-part select, fixed-array `slice`) compose onto any root.
- One resolver function, `object_ptr(place)`, returns the byte pointer for
  any `(root, path)`; the Plane/Managed/Aggregate accessors are thin wrappers
  over it and never re-derive addressing. Fixes a family of dropped-`elem_idx`
  bugs that five independent address resolvers each got differently wrong.
- Two roots are deferred rather than eager: `AssocSelect` records
  `(handle, key)` and resolves at the `Load`/`Store`, because the address
  depends on access direction (`get_ptr` must not create an entry, `put_ptr`
  must). Every other root, container elements included, resolves eagerly at
  the select — `q[i].f.g` is an ordinary Aggregate path anchored at a heap
  pointer.

## `ref`: a pointer, epoch-checked only where storage can move

- `ref` (LRM 13.5.2) binds the formal to the actual's storage — no copy
  in/out, writes visible live across a `#delay` — which forces a pointer, and
  a pointer into relocatable storage needs a staleness check.
- A `ref` formal is two pointers: `slot` (the place's byte pointer — plane
  slot, handle, or aggregate image) and `chain`, null unless the place is
  inside a container's heap buffer, else the caller's array of
  `(&container.epoch, i64 expect)` pairs, outermost first.
- The epoch cannot be GEP'd from `slot` exactly when it would need to be:
  `ref int q[$]` bound to `q` has `slot` as the never-moving `rt_queue` POD
  itself (epoch derivable, but nothing to check); `ref int` bound to `q[0]`
  has `slot` as an interior pointer one indirection past the handle, in a
  different allocation with no fixed offset (epoch needed, not derivable). A
  staleness witness must live outside the object that can move.
- Nesting needs a CHAIN, not a single witness: for `a[k][i]` the inner
  queue's own epoch lives inside the map's payload, itself destructible
  (`a.delete(k)` frees it). One `(epoch, expect)` pair per container level
  travels with the ref, outermost first, checked in that order, stopping at
  the first mismatch. A single-field encoding (one previous design) let a
  two-level place's inner write overwrite the outer witness, so a
  restructuring of the outer container went unreported while the check read
  freed memory.
- The chain shape never depends on the caller: a function compiled once for
  every unit that calls it cannot vary its signature by caller nesting depth
  (an earlier design unioned one `(epoch, expect)` pair per level across
  every vtable slot, so one unit's call changed another unit's function
  signature). The caller that binds a place that cannot move passes null;
  one that binds a place inside a container's heap buffer (`in_heap_buffer`
  walks the select chain) builds the pair array in its own frame and passes
  its address.
- Epoch checking: `chain == null` is one compare and a not-taken branch —
  the whole cost of a `ref` through a place that cannot move. Otherwise the
  outermost pair is checked inline; a mismatch or a deeper level calls
  `rt_ref_check`, which walks outermost first and stops at the first level
  that moved. `*epoch > expect` is a located fatal `rt_ref_stale` (naming
  the ref formal, the actual, both epochs; `--loose-stale-ref` downgrades to
  a one-shot warning). `*epoch < expect` is impossible without a codegen bug
  (epochs are monotone) and asserts unconditionally even under
  `--loose-stale-ref`.
- `rt_dynarr`/`rt_queue`/`rt_assoc` each carry a `uint64_t epoch`, bumped by
  every operation that can change the index-to-address mapping — not merely
  ones that reallocate (`push_back`/`pop_*`/`insert`/`delete*`/`assign`/
  `move`/`reverse`/`sort`/`shuffle`/`append_range` for queues; the
  entry-creating subset for assoc). Writing an existing element does not
  bump; a non-reallocating `push_back` still does, because it changes `len`
  and so the meaning of `q[$]` — cheap monotonicity beats testing whether it
  actually moved. The epoch lives in the handle, not a side table, so it
  survives `assign`/`move` correctly (destination's epoch advances, never
  copied from the source).
- Slot shapes agree by TYPE, never by analysis: a ref actual's storage and a
  ref formal's slot both take the canonical type-derived shape (`has_z =
  four_state`, native `{iW}` when 2-state) — the same rule an aggregate leaf
  already follows. Got wrong twice in opposite directions while this landed:
  a force-packed `{i(2W), iW}` ref formal against a canonical narrow `{iW}`
  2-state leaf overran 8 bytes through a 4-byte fixed-array element into the
  next signal (visible only under two concurrent activations); the fix that
  forced ref-actual arrays onto the recursive aggregate mirror then made a
  ref-actual array and an ordinary array of the same type disagree in
  storage, crashing a whole-array copy between the two. Resolution:
  canonicalize the ELEMENT SHAPE only, leave the storage model alone — flat
  `[N x slot]` over canonical elements is byte-identical to the canonical
  mirror, so caller and callee GEP to the same address regardless of which
  side is a ref actual.
- A pointer-ABI actual (ref/out/inout) always takes the canonical shape
  regardless of what the may-z analysis proved for that signal. Cost: a
  4-state signal that is a ref actual keeps its z word even where may-z
  could have elided it, and every ordinary reader pays the wider access —
  inherent to aliasing it. A whole-object copy picks its shape from the TYPE:
  struct/container-bearing is mirrored on both sides by construction
  (memcpy); a scalar-leaf array compares the two element slots and memcpies,
  moves word-by-word when they differ only in the z word, or converts
  element-by-element when one side is narrow and the other packed (reached
  whenever a class property or struct member meets a may-z-analysed module
  signal; used to be a backend refusal).
- The staleness report needs exactly two names, both recoverable without the
  caller's help: the formal's own name (callee-derived), and the container's
  name from the `epoch` pointer the guard already holds (`clotho.ref.names`,
  one `{&epoch, name}` row per container signal, registered once before any
  process runs, scanned linearly by `rt_ref_stale`). An earlier design passed
  a fourth word (`const rt_ref_site*`) built at the call; the site record now
  lives in the callee, one per dereference, costing nothing per call, and
  the caret moved from the call that formed the ref to the access that
  faulted. A container with no fixed address (a class property, a nested
  buffer) is described ("its container"), not named — the old shape named
  the actual's root signal, which was wrong for a class property (empty) and
  for `outer[0][0]` (named the outer container, not the inner queue whose
  epoch is being watched).

## One element-descriptor ABI

- `rt_elem_ops` is the single lifecycle vocabulary for anything stored
  inside a container or as an aggregate leaf: `rt_elem_assoc` (previously
  missing — an `Assoc` element was described as `rt_elem_queue`, reading
  `base/head/len/cap` out of an 8-byte slot and freeing garbage), a real
  offset-sorted `leaves[]` table for `rt_elem_aggregate`, and all four
  managed kinds get the same four verbs (`init`/`deinit`/`assign`/`move`;
  `move` previously existed only for `rt_queue`, which is why whole-container
  NBA existed only for queues). Every container op now takes one
  `const rt_elem_ops*`, replacing a bare stride plus a second, independently
  hand-synced three-value element taxonomy the ordering ops and renderers
  used to carry.

## Associative keys: one order-preserving encoder

- A key is a byte span: equal keys give equal bytes, and unsigned
  lexicographic byte order equals the LRM traversal order. Fixed-width
  leaves keep the existing encoding (big-endian, MSB flipped for signed). A
  variable-length leaf (unlocking struct keys containing a `string` or a
  container) is its bytes with `0x00` escaped to `0x00 0x01`, terminated by
  `0x00 0x00` — order-preserving for a tuple of byte strings and removes the
  "shorter-is-less on a prefix" ambiguity. LRM 7.8.5 leaves order free
  wherever `<` is undefined for the member type, so any total deterministic
  order conforms.

## Passing modes

- One table, derived rather than enumerated: `in` is a deep copy into the
  callee's frame, `out` a deep copy back, `inout` both, `ref` the pointer
  above. The `ref` column is the storage it aliases; whether a call also
  passes a witness chain is orthogonal to storage class and decided per call
  site by the actual (a `ref int` passes a chain bound to `q[i]`, null bound
  to a variable, though both are Plane).
- `net` is a Plane-only mode (a net's value needs a bit-level strength fold
  over competing drivers); Managed/Aggregate nets stay refused, now by one
  rule instead of five scattered guards. `var` of any class is unrestricted.

## What this closes, and what stays open

- Closed: assoc value elements that nest containers, class handles, or
  aggregates with managed leaves; assoc as a dynarr/queue element; `ref` of
  every type and every whole-place actual shape (container element, assoc
  element, struct member, class property, nested); whole-dynarr/whole-assoc
  NBA, generalized onto the queue's staging path (`HandleCopyNb`); module
  ports whose type reaches a `string` through a struct member or container
  element, and a connected container port — both previously fell through
  silently to the plane-copy path, now located diagnostics.
- `a[k][i]` where the assoc value is a container: closed by threading the
  access direction down the select chain instead of deferring it —
  `ir::ElemSelect`/`ir::AssocArg` carry `for_write`, so an inner select
  resolves with `get_ptr` for a read (creates nothing, LRM 7.8.6) and
  `put_ptr` for a write (7.8). Only a dyn/queue value needs eager
  resolution (its element address depends on `base/head/len/cap`, not the
  base alone); an Aggregate value still composes deferred through the GEP
  path. Nests to any depth; a `ref` through it is checked at every level.
- Deliberately not closed: an `event` inside any aggregate/container, and
  `ref` of an event (no value to alias; per-element trigger state is a
  scheduler change, not a data-model one — LRM 15.5); `net` of
  Managed/Aggregate type; `real` in an assoc key (illegal per LRM 7.8.5, not
  a gap); an assoc key with a `string` or container member (the
  order-preserving escaped encoding above would work, cut for scope); `s[i]
  <= c`, a nonblocking write of one string character (whole-string NBA stages
  an owned `rt_string` in its own record range, which cannot express a
  masked single-character write).

## Lifetime summary

- Module signal storage: whole-run static, power-on init, stable for the
  run. Frame slot: `init_frame` at activation, freed at every exit, stable
  for the activation. Managed heap buffer and assoc entry: owner-freed,
  epoch-guarded (`ref`). Class body: reclaimed by the tracing collector —
  **stale:** this row and the "class bodies leak, no GC" gap below predate
  `garbage-collection.md`, which supersedes both; see that document for the
  current lifetime and root-set story.

## Verification

- The full cartesian product of {inner element type} x {aggregate/container
  kind} x {passing mode} is generated as tests, each case either producing a
  checked value or a located diagnostic named in the closed/open list above.
- Epoch checking is verified positively (a `ref` to `q[i]` observed live
  across a `#delay`) and negatively (a `push_back` across that `#delay`
  producing the located `rt_ref_stale` fatal, continuing under
  `--loose-stale-ref`).
- Cross-checked against verilator for container forms; iverilog rejects
  `ref` ports, so `ref` cases stand on the LRM and the event-driven cases in
  `ref-args.md`.
