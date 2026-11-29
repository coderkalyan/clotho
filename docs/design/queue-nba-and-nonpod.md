# Container NBA and non-POD container elements

The maintainer's decisions for nonblocking assignment to whole containers and
strings, and for aggregate / managed queue and dynamic-array elements. They are
normative; code that disagrees is drift unless the decision changes first.
**Not yet** marks a decision the code does not follow today.

## NBA to a whole container or string

- A container (queue, dynamic array, associative array) or `string` is a heap
  handle, not a plane slot, so it has no per-signal shadow. Active region:
  reserve a record in the shared `rt_nba_arr_*` index space (ranges after array,
  aggregate and container: string is the fourth) holding `{dest handle*, staged
  handle}` and deep-copy the RHS into `staged`. NBA region: **move** `staged` into
  the live handle (`rt_queue_move` / `rt_string_move`), in push order. The move
  releases the destination's prior contents, so a target written twice in one
  instant keeps the last write and frees the superseded buffer exactly once, and
  it re-inits the staged handle so retained record capacity is a valid empty
  value. Ownership transfer, never a second copy: a byte-image commit would give
  two owners one buffer.
- Containers go through `HandleCopyNb` (queue, dynamic array, associative array;
  the kind comes from the container type); `emit_handle_whole_commit` commits.
  The `dest` handle is captured in Active because the signal slot never moves,
  only its heap buffer. A `'{...}`/concat/slice queue RHS materializes first
  (`materialize_queue_rvalue`). **Not yet:** a `'{...}`/concat literal RHS to a
  queue, dynamic array or associative array (`fail` in `lower/Assign.cpp`).
- A string is a branch in `StoreNb` (it already carries a string lvalue and
  string operand), not an IR tag: `HandleCopyNb`'s payload is a source handle
  *lvalue*, but a string rvalue is often a body temp with none. Commit is
  `emit_string_whole_commit`.
- Strings get **no wake and no VCD touch**: a string is refused in sensitivity
  lists and event controls and has no `$var` form, so nothing can wait on one.
  Containers wake Any-edge readers.
- A string member of an unpacked struct and a string element of a fixed array
  use the same record keyed on the destination pointer and ROOT signal
  (`lvalue_is_string_place`, tested ahead of the array and aggregate branches); a
  signal may be in both ranges at distinct indices. This closes whole-aggregate
  NBA with a string member (`emit_agg_copy` decomposes into per-leaf `StoreNb`).
- An NBA to an **element** of a queue, dynamic array or associative array is
  illegal (LRM 6.21; slang rejects it), not a gap. It sidesteps the
  sample-vs-commit realloc hazard (a push/pop between sample and commit relocates
  the buffer) by forbidding the construct; Clotho keeps only a defence-in-depth
  guard (`lower/Assign.cpp`).
- Still refused: `s[i] <= c` (a masked write, needs an index+byte record);
  `s <= #5 t` and `q <= #2 r` (intra-assignment records are fixed-width packed
  values, `intra-assignment-timing.md`); NBA to a string class property (staging
  is signal-keyed; an object body has no shadow).

## Non-POD queue and dynamic-array elements

Aggregate (`struct {...} q[$]`), nested-container (`int q2[$][$]`), class and
managed-leaf (`struct { int a; string s; } q[$]`) elements work for both queue
and dynamic array; they share `DynElem` and `rt_elem_ops`, so the element
capability is one gate.

- An element-select lvalue into a heap-rooted aggregate is one branch in the
  queue / dynamic-array `ElemSelect` arms (`dyn_agg_elem_lvalue`). Simpler than the
  associative one: a container element's slot address is known at select time, so
  the base is concrete, not deferred.
- `rt_queue_*` takes `elem`/`out` as `void*`; push/insert hand over the source's
  `agg_slot_ptr` (`rt_elem_copy` never retains it) and the frontend guarantees an
  lvalue operand, staging a `'{...}` actual into a canonical aggregate temp.
- A managed leaf needs the **kind-4 descriptor** (`rt_elem_aggregate`): an
  offset-sorted `{offset, ops}` leaf table. The order is a runtime contract:
  `rt_elem_copy` raw-copies the POD gaps between leaves.
- **A pop transfers ownership.** `rt_queue_pop_*` relocates the element into the
  caller's buffer, which then owns heap storage: it is body-lifetime, not per-site
  scratch; the pop site releases previous contents and every body exit releases
  the last (same as the string-element temp).
- An out-of-range nested-container element needs a sink, not just a gate: the
  access is a method call, not a value read.
- `str_slot_ty` must be 8-aligned like `rt_string`; it was `{ [32 x i8] }` (align
  1), making a string leaf in any aggregate misaligned (pre-existing UB).
- **Not yet:** an event element (per-element trigger state, LRM 15.5); an
  aggregate VALUE element with a managed leaf in an associative array (a leaf
  string/handle access reaches `agg_slot_ptr` with the assoc base still deferred;
  needs get_ptr vs put_ptr chosen per leaf access). An associative-array element
  descriptor (`rt_elem_assoc`) now exists; recheck whether the assoc-element
  guard is stale.
