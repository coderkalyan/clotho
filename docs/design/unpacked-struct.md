# Unpacked structs and aggregates (LRM 7.2)

Tier-3 decisions for unpacked-struct/array backing: storage, whole-object operations,
nonblocking assignment, by-value ABI and aggregate ports. Normative; code that disagrees is
drift unless the decision changes first. `**Not yet**` marks such drift.

## Model

- A packed struct is one bit-vector (`x.f` is a constant part-select). An unpacked struct
  has no bit-vector form (members may be `real`, `string`, nested aggregates), so member
  access addresses a sub-object: one LLVM struct field per member, access = struct GEP.
- A signal whose type contains an unpacked struct at any depth takes the recursive
  aggregate path; the scalar and flat-memory paths are untouched. Rejected: flattening to a
  per-leaf signal (a runtime-indexed array of structs cannot pick a static leaf signal).
- Storage (`agg_storage_ty`) mirrors the IR type: a nested `StructType` per struct, one
  `ArrayType` per array dimension (not flattened), a leaf slot per scalar/string/real. A
  4-state leaf always carries a z plane (no per-leaf may-z analysis).
- Addressing (`LValue::agg_path`): `MemberSelect` pushes a constant field index,
  `ElemSelect` a runtime index; nesting composes into one GEP (`lv_field_ptr`). A path of
  struct fields only is static (compile-time address); crossing an array index makes it
  runtime.
- Power-on (`emit_agg_init`): recursive fill, array dims as runtime loops; X into 4-state
  leaves, string init; 2-state/real leaves rely on the state global's zeroinitializer.
- Whole-object ops: a blocking copy of a string-free aggregate is one `llvm.memcpy`
  (`AggCopy`; the byte image is the value); a string-containing aggregate copies per leaf
  (string stores deep-copy). `'{...}` patterns decompose per field; equality reduces per
  leaf, x-propagating (see `aggregate-equality.md`). A nonblocking whole-object copy always
  decomposes per leaf.
- Member access reuses the scalar leaf path once a select chain resolves a leaf; a
  packed-struct member is a part-select over the leaf slot. iverilog 13 has no unpacked
  structs, so `tests/struct_test.cpp` is the oracle.

## Nonblocking assignment

- A static-path leaf has a compile-time address: it owns a shadow slot
  (`SignalSlot::static_leaves`, `AggLeaf::sh_*_field`), staging stores the whole leaf into
  it, the block is registered with a static-leaf-set mask (`BlockSig::mask`), and commit
  (`emit_agg_commit`) copies each set leaf's shadow to live and wakes Any-edge readers
  (`service_any_waiters`) if a leaf changed. Whole-object `x <= y` is per-leaf `StoreNb`.
- A leaf behind a runtime array index, and any leaf of a member written through a virtual
  interface handle (`SignalSlot::vif_rec`, LRM 10.4.2: the destination is the instance the
  handle names; records carry a `ctx` pointer), takes the deferred path
  (`emit_agg_nba`/`emit_agg_array_commit`): each write stages a
  `(dest_slot_pointer, nbytes, payload)` record into a per-aggregate buffer sharing
  `rt_nba_arr_*`; the NBA region replays them by `memcpy` in push order (later write wins).
  The payload is in the leaf's own slot byte layout, so any width/domain, including 4-state
  mm+z planes, replays with no per-leaf monomorphization. `nba_classify_ir` and the
  `lower_inst`/`StoreNb` dispatch must agree on which queue a write belongs to (a mismatch
  dropped or misreplayed writes). A signal can use both paths at once.
- A partial leaf write (`x.f[3:0] <= v`) also defers, with an extra mask region; when any
  deferred site of an aggregate is partial (`agg_masked`) commit is a byte-wise masked
  read-modify-write (`dest = (dest & ~m) | (val & m)`; a whole-leaf write uses an all-ones
  mask).
- Waiter granularity is aggregate-level (Any/level only). Member-level `@(posedge x.f)`/
  `@(x.f)` is served by `event_signal` synthesizing a temp net continuously assigned from
  the member (one delta of latency); the aggregate never grows a per-member bucket.
  Integral leaves only; a non-integral member is rejected loud.

## By-value ABI (functions and tasks, LRM 13.5.1)

- An aggregate has no flat value: it passes by pointer and copies at the boundary. Frame
  locals/formals of aggregate type are nested `agg_storage_ty` fields (`FrameSlot::is_agg`,
  `init_frame` → `emit_agg_init`); each aggregate parameter is one pointer param in every
  direction (`param_indices` counts one LLVM slot per aggregate formal); an aggregate return
  is a `void` return plus a trailing pointer out-param.
- The callee copies each `input`/`inout` formal into its frame at the prologue
  (`emit_agg_copyin`) so mutation cannot reach the caller, and copies `output`/`inout`
  back through the pointer at return (`emit_copyout`). The caller allocates a temp for a
  returned aggregate and the assignment copies temp → target (`AggCopy`): the safe-temp
  discipline, avoiding aliasing when the target also feeds the call.
- An aggregate actual passes its lvalue (own storage for a struct-bearing type, a
  `make_canonical_agg_temp` for a flat, possibly may-z-narrowed array, copied back by
  `emit_call_copyouts`). A non-lvalue actual on an `input` formal (LRM 13.5) is materialized
  (`agg_input_actual`): a call result passes its out-param temp, everything else is built
  into a fresh canonical temp.
- Tasks use the same ABI over the coroutine shape: copy-in in the body's start block (the
  instant of the call), copy-out in the completion epilogue, so a time-consuming task copies
  `output`/`inout` aggregates back when it *returns* (LRM 13.5.1).
- Refused loud: a slice of a struct-bearing array as a whole actual (no aggregate-element
  slice in the backend). **Not yet** verify: the original guards on a string-containing
  aggregate by value and a `ref` aggregate formal (needs the alias ABI) were not found as
  refusals in `src/lower`; this list may be stale in either direction.

## Module ports and net continuous copies

- A whole unpacked aggregate crosses a module port (input/output) and drives an aggregate
  net declaration assignment as a whole-object continuous copy (`wire_ports`/
  `lower_net_initializer`, `emit_port_agg_copy`): `AggCopy` (string-free memcpy) or per-leaf,
  in the continuous process every continuous construct lowers to. Port types are equivalent
  (LRM 23.3.3), so both sides share one layout and the memcpy is byte-valid.
- `AggCopy` memcmp's old destination against the new source before the copy and, on a
  change, services the destination signal's Any-edge waiters: without it a continuous chain
  (`assign mid = x; assign y = mid;`) settled only its first hop. Gated on change so a
  feedback delta wave settles; skipped in the run-once PreInit process and for non-signal
  targets (call temp, frame local).
- Refused loud: inout/ref aggregate ports (need net resolution), and an aggregate port
  driven by a `'{...}` pattern or call (needs a materialized temp).
