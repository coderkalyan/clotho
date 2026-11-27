# Array manipulation methods (LRM 7.12)

The maintainer's decisions for the built-in array methods on dynamic arrays,
queues and fixed unpacked arrays. They are normative; code that disagrees is
drift unless the decision changes first. All three families are implemented:
locator (7.12.1), ordering (7.12.2), reduction (7.12.3). Oracles: iverilog
implements none of 7.12; verilator 5.050 agrees apart from a struct-member-select
bug of its own, the empty-array reduction, and a fabricated value for unknowns in
sort (below). Where the LRM is silent, answers are pinned to Clotho's own.

## Lowering

- Locator and reduction families, and any `with` clause, lower in the frontend as
  one ordinary loop (`lower_array_iter_method`; the iterator is a frame local in a
  subroutine, a module signal in a process; hidden cells are `TempCell`s). No new
  IR node and no runtime comparator, so every element type works (4-state with x
  propagation, wider than 64 bits, `real`, `string`, packed struct) and the clause
  can be any lowerable expression. `item.index` resolves through a binding stack
  keyed on the iterator symbol, so nested clauses and `unique`'s inner scan each
  read their own index. Result queues are built the `materialize_queue_rvalue` way.
  **Not yet:** `architecture.md` decides per-element-expression methods call a
  runtime routine with a generated callback; this is expanded in the frontend. The
  reason it is: a `with` key can read enclosing frame locals, `this` and the
  call-ABI RNG pointer, and there is no closure mechanism to hand a standalone
  thunk any of them (`rt_elem_ops` carries only layout data).
- `reverse` / `shuffle` are element-agnostic whole-slot moves. Bare `sort`/`rsort`
  of an integral (width <= 64) or real element takes the runtime path
  (`rt_dynarr_*` / `rt_queue_*`, comparator `{unsigned|signed|real|unsigned4|signed4,
  width}`); `rsort` is ascending-then-reverse except for 4-state kinds. That is
  sound only because the element IS the key, so ties are byte-equal and
  unobservable. Anything else (a `with` clause, a string element, an element wider
  than 64 bits) goes through the IR permutation sort, since 7.12.2's bare form is
  `with (item)`.
- `shuffle` is Fisher-Yates on the calling thread's RNG (xoshiro256++, LRM 18.13);
  the runtime replicates the backend's inlined `emit_xoshiro_next` byte for byte so
  `$urandom` stays consistent. A shuffling process is forced to a coroutine; a
  subroutine uses its caller's, threaded through the call ABI. The permutation is
  LRM-unspecified, so tests pin Clotho's stream.

## Locator and reduction semantics

- `find`/`find_index` push every match; `find_first*` push and `break`;
  `find_last*` clear the result then push. The predicate goes through
  `lower_predicate`, so an x result is false.
- `min`/`max` keep the earlier element on a tie, and an unknown-bearing compare is
  not a definite 1, so an unknown never wins. (Open in the LRM; Clotho's choice.)
- `unique`/`unique_index` keep the first of each duplicate group in array order
  (7.12.1 leaves result order unrelated to array order). Integral keys compare
  with `===`; real and string keys have no x. The scan re-evaluates the clause
  rather than caching keys (a side-effecting clause is already unpredictable).
- Reductions fold at `*call.type`'s width (a `byte` sum wraps; `with (int'(item))`
  widens, per 7.12.3's examples). An **empty** array answers 0 for all five, not
  the fold identity (7.12.3 is silent; one uniform answer; verilator differs).
- Receivers: fixed-size unpacked array, dynamic array, queue.

## `with` on sort / rsort

- `lower_array_sort_iter` is a **stable bottom-up merge sort over an index
  permutation** with one gather at the end (O(n log n) moves on 32-bit indices,
  exactly n element copies); the same path serves a bare sort of a string or wide
  element.
- The key is evaluated **per comparison**, not precomputed (a side-effecting clause
  sees two calls per comparison, pinned by a test): precomputing would cost O(n) key
  storage and diverge from `unique`'s re-evaluating scan.
- A clause makes ties observable, so ordering is stable and `rsort` orders
  descending **directly** (ascending-then-reverse would reverse each tie group).
- A clause that mutates the receiver is bounded: element count is snapshotted at
  entry (the `foreach` rule) and no raw pointer is held across the clause (every
  access re-resolves through `elem_select`); container payloads are `malloc`'d, not
  GC-heap, so no collection moves them.

## Fixed-size unpacked-array receiver

- A fixed receiver's indices are its **declared range**, carried as a
  `DeclIndexMap {first, step, count}` beside the receiver: position `p` is declared
  index `first + step*p`. A queue/dynamic array is `{0, +1}`, collapsing to the
  position itself, so there is one path, not a fork. The walk stays 0-based; the
  map applies only where an index is reported (`find_index` family, `item.index`
  via the `IterBinding`) or an element addressed (`elem_select`, whose
  `ElemSelect` index is already a declared-range coordinate), so a reported index
  and the element it names cannot disagree.
- 7.12.1: the first element is the one "closest to the leftmost indexed element", so
  the walk starts at the declared LEFT bound whichever direction the range runs
  (`int c[7:3]` has position 0 at index 7, `step` -1). Ordering permutes in
  declared-address order: `c.sort()` reads ascending from index 7 down to 3.
  Negative bounds (`int a[-1:1]`) are refused by the existing `lower_type` guard.
- Ordering reuses the dynamic-array implementations (`lower_fixed_array_order`):
  mirror into a temporary dynamic array in declared-address order, reorder there,
  copy back. `reverse` and bare `sort`/`rsort` keep the runtime fast path
  (including 4-state kinds); `shuffle` is the same `rt_dynarr_shuffle` on a mirror
  of the same length, so it draws the **same RNG stream** (an IR Fisher-Yates would
  diverge: `urandom_range` maps a draw by multiply-shift where the runtime takes a
  modulo); a keyed sort uses `lower_array_sort_iter` with the map in the binding.
- An aggregate element crosses the `rt_*` ABI as a pointer to a CANONICAL image,
  but a fixed array of scalar-element sub-arrays stores flat, independently
  z-widened leaf slots (a different size). Result pushes stage such an element
  through a canonical temp (`canonical_elem_ptr`), and the mirror copy decomposes
  per leaf rather than taking the whole-image `agg_copy` memcpy.
- Multidimensional receivers work through the clause's nested form: 7.12.3's
  `m.sum with (item.sum with (item))` gives 50 because the ELEMENTS are
  sub-arrays. Index results name the outer dimension in declared coordinates;
  `min`/`max` return a queue OF sub-arrays; `reverse`/`shuffle` move whole
  sub-arrays. A bare reduction or `min`/`max`/`sort` of a non-integral/
  non-comparable element is refused by slang using 7.12.3 / 7.12.1 wording; an
  aggregate element with no `with` is refused by Clotho citing both clauses.
- **Not yet:** `item.index(d)` for `d > 1`; a virtual-interface element in the
  ordering mirror (`guard_container_element`); an **associative-array receiver**
  (7.12 allows it; index results are key-typed, first/last follow `first()`/
  `last()`; `[*]` keys are illegal for the index family; needs a walk via the
  `assoc_traverse(First/Next)` chain, no dense index exists).

## 4-state `sort` / `rsort` ordering

Clotho's ordering of unknowns, normatively, for a 4-state element or 4-state
`with` key:

```
unknown  <  defined,     unknown_i  ==  unknown_j   for all i, j
```

- *Unknown* = at least one x or z bit in the compared value (the element, or the
  KEY for a keyed sort); `8'b1111_111x` and `8'b0000_000x` are both unknown and
  equal. x is not distinguished from z; unknowns are not ranked by their known bits.
- Unknowns sort **before** every defined value in `sort`, **after** in `rsort`
  (ordered directly, never reversed). Defined values sort numerically, signed or
  unsigned per operand type. The order is **stable**.
- **Why a defined order, not a refusal.** 11.4.4 makes `<` on an unknown yield x,
  but a comparison sort needs a strict weak ordering; x-as-false gives a relation
  that is neither transitive nor consistent between `less(a,b)` and `less(b,a)`:
  an inconsistent comparator is undefined behaviour in the algorithm, not an
  unspecified result. The order above is a strict weak ordering (unknowns are one
  equivalence class). Refusing also broke real code: UVM `uvm_root.svh:827`
  `m_time_settings.sort() with (item.offset)` has a `time` (64-bit 4-state) key
  that is never unknown, and a type-only guard cannot tell "might be" from "is".
- Two comparators. IR keyed (`sort_right_wins`, `src/lower/Sort.cpp`; `with`
  clause, string, or wider than 64 bits): key unknown iff its unknown plane is
  nonzero (the `IsUnknown` node, any width); ascending, the right wins iff
  `!unknown(left) && (unknown(right) || right < left)`, descending the mirror.
  The domain is decided at lower time (`SortIter::key_four`), so a 2-state key
  emits exactly the old compare. Runtime scalar (`slot_cmp4`/`sort_run4`,
  `src/runtime/Containers.cpp`; bare sort of a 4-state integral <= 64 bits, where
  `time` lands): unknown mask is `must ^ may`, value is `must`, z never read;
  separate comparator kinds, so the 2-state path pays nothing.
- `sort_run4` is **stable** (tie-break on original index) and orders descending
  **directly**; both are load-bearing, since `sort_run`'s shortcuts (unstable
  sort, ascending-then-reverse `rsort`) assume equal keys are byte-equal, which
  unknowns break. Reals and strings cannot carry x/z (`key_four` false by
  construction). Signedness affects only defined values.
- Oracles: verilator **fabricates a value** (each unknown bit becomes 0 and the
  result is sorted as that value, so `8'b1111_111x` lands beside `'hFE`); Clotho
  gives unknowns an explicit position. iverilog 13 does not implement `sort()`.
- Wide (> 64-bit) `sort`/`rsort` is routed through the IR permutation sort
  (`SLt`/`ULt`/`SGt`/`UGt` by the key's slang type), not a multi-word runtime
  compare; a wide 4-state element needs nothing further.
