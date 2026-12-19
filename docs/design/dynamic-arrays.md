# Variable-size arrays: dynamic arrays, queues, associative arrays

The maintainer's decisions for dynamic arrays (LRM 7.5), queues (7.10) and
associative arrays (7.8/7.9). They are normative; code that disagrees is drift
unless the decision changes first. Key encoding is in `assoc-keys.md`, array
methods in `array-methods.md`, whole-container and non-POD NBA in
`queue-nba-and-nonpod.md`. **Not yet** marks a decision the code does not follow
today.

Implemented: dynamic arrays (new/size/delete/index/foreach, locals,
in/out/inout/ref args, return); queues (push/pop both ends, insert/delete,
`q[i]`/`q[$]`, bounded `[$:N]`, foreach, deep copy, Table 7-1 defaults); associative
arrays for every key kind with in/out/inout/ref args and `'{key:value, default:v}`
literals (7.9.11); managed elements (string, class handle, nested container);
`chandle` (LRM 6.14, a bare 64-bit word like a class handle, admitted by the same
`guard_container_element` gate, differing only in that the GC must not trace it:
it falls out of `chandle` lowering to `Kind::Int`); array query functions (LRM 20.7)
const-fold for fixed operands and take a runtime path over `.size()` /
`assoc_num` / `assoc_traverse` otherwise.

**Not yet** (each fails loud): slicing corners of `q[a:b]` assignment;
`'{...}`/concat init of a dynarr/queue *member* of an aggregate; the 7.12 methods on
an associative array; an aggregate-valued assoc `'{...}` literal; NBA of a literal
into a container (variable-to-variable NBA works through `HandleCopyNb`, which
covers queue, dynamic array and associative array); verify whether the
managed assoc VALUE element guard is stale now that an `rt_elem_assoc` descriptor
exists.

## Principles

- **Value types.** Assignment and pass-by-value are deep copies (7.5/7.9/7.10), the
  same discipline as `rt_string`.
- Containers are built on the `rt_elem_ops` element descriptor from the start
  (stride + init/copy/deinit), never POD `memcpy`-first. POD is the descriptor's
  trivial fast case. A queue does not interpret the descriptor: it calls
  backend-generated `copy`/`destroy` kernels stored in it (below); dynamic and
  associative arrays still interpret it (`rt_elem_init/copy/deinit`).
- Reuse the existing plane machinery: an element is the backend's per-element slot
  (`slot_type()`: `{i(2W)}`, `{i(2W), iW}`, `{iW}`, or 8-byte real), stride
  `sizeof(slot_ty)`; wide elements fall out. Runtime containers are
  byte/stride-generic; the JIT monomorphizes element access with `lv_field_ptr`
  from the handle's base pointer.
- Fail loud on every unsupported construct (PRINCIPLES.md).

## Containers

- **Dynamic array**: a raw `malloc` buffer `{data, len}` (16 B); `new[n]` sizes
  once (`len == cap`); `new[m](src)` is malloc-new plus copy. `len` is inline, so
  `$size` and foreach bounds need no call. **Not yet:** `architecture.md` decides
  growable ring buffers for both; the dynamic array is exact-size.
- **Queue**: hand-rolled growable ring `{base, head, len, cap}` (32 B), not
  `std::deque` (segmented, so it would force a runtime call per `q[i]` and per
  iteration step). Amortized O(1) at both ends with contiguous storage, so `q[i]`
  is inline: `base + ((head + i) mod cap) * stride`, the mod being one conditional
  subtract (`i < len <= cap`, `head < cap`) in place of a 64-bit remainder.
- **Associative**: `{void* impl}`, every op a runtime call. Backing is
  `ankerl::unordered_dense::map<Key, SlotVec>` (`Key` a `basic_string` over the checked
  allocator, which the map and the index also use) keyed by the normalized key
  bytes (O(1) `a[k]`, SSO keeps short keys inline) plus a lazily built
  `vector<const Key*>` sorted index (explicit unsigned-`memcmp`, rebuilt on
  the first `first/next` after a mutation, so one sort per mutation batch).
  Rejected: `std::map` (one heap node per element, cache-hostile) and `flat_map`
  (O(n) insert makes incremental scoreboard fill O(N^2)). Pointers into the map are
  never held across a mutation. Revisit `flat_map` only if a fill-once-iterate-many
  workload dominates. **Not yet:** `architecture.md` decides B-trees, hash indexing
  only if measured, and a map specialized per key type (every key is serialized to
  bytes today).
- Handles are caller-owned, inline-in-state blobs with an empty-handle power-on
  constant (arrays of handles get a runtime init loop). Lifecycle mirrors strings:
  init (no alloc), deinit, assign (deep copy), copy-in/out for args; temporaries and
  frame locals are bracketed at body exits; state teardown deinits every handle on
  both natural drain and `$finish`.

## Argument passing

A container formal is handed its actual's own handle: the callee deep-copies it in
(input, inout) and copies its frame handle back through it at return (output,
inout). Three actuals go through a caller temp of the formal's type, assigned
before the call and after it (`build_call_args`, `container_actual_needs_temp`, LRM
13.5): a bounded queue (the callee does not know the bound); a dynamic array for a
queue formal or the reverse (different records); for output/inout, a place inside
another container's payload (a task can suspend and the payload move; the
copy-out is then an ordinary store with change notification and collector
barrier). A fixed-size array for an input container formal is filled element by
element (`emit_fixed_array_into_container`), and a fixed-size output formal bound
to a dynamic array or queue is assigned from its temp after the call
(`emit_fixed_place_into_container`): neither has a size to check. **Not yet:** the
other directions copy into the fixed-size side, which LRM 7.6 checks at run time
(`docs/TODO.md`); refused.

## Semantics

- Dynamic array/queue out-of-range read: element default (`'x` 4-state, 0 2-state)
  plus warning; write: no-op plus warning (7.5.1, 7.10); pop from an empty queue:
  default plus warning.
- Queue bound `q[$:N]`: every write keeps the first N+1 elements and warns (7.10.5;
  `docs/LRM_NOTES.md` note 6).
- Associative read of an absent key: the `'{default: v}` value if set (7.9.11, no
  warning), else the element default with **no creation** (`rt_assoc_get_ptr` returns
  null and the default is materialized in a temp); write creates the entry
  (`rt_assoc_put_ptr`). A hit on the default slot is an ordinary in-range read,
  including for a `string` element.
- **Associative literal corners the LRM leaves open**, decided together so the
  `'{default: v}` slot is part of the array's value rather than an entry: the
  default survives `a.delete()` (`rt_assoc_delete_all`; `rt_assoc_reset` clears
  entries and default); it travels with a whole-array copy, and copying an array
  with none clears the target's; a created entry is filled from the ELEMENT
  default, not the pattern default (`d[5][0] = 1'b0` over `'{default: 8'hAA}` reads
  back `8'bxxxxxxx0`); `'{k:v}` with no `default:` clears a previously set one
  (the literal is the whole new value). `num`/`exists`/`first`/`next` never see
  the default slot.
- `next`/`prev` binary-search the current key in the sorted index, so it need not be
  present (7.9.4); `foreach` over an assoc binds the key (the backend
  denormalizes each `first/next` span into the loop variable).

## Streaming into/out of containers (LRM 11.4.14)

- A queue, dynamic array or string on either side of `{>>{...}}` has no lower-time
  width, so the stream stays a list of chunks (`StreamChunk`). Queue/dynamic-array
  destinations consume granule by granule (one element per element width), a string
  one byte per byte; only the dynamic array needs the count up front
  (`stream_granule_count`, a runtime accumulation loop when string lengths vary).
  Anything whose chunk boundaries do not align with the destination granule is
  refused naming the width (6-bit-element queue into a string, a 12-bit value into
  a byte queue, `{<<S{...}}` over a dynamically sized stream into one of the three,
  a dynamically sized unpack source). **Not yet:** `{<<S{...}}` into a QUEUE
  destination (`uvm_reg_map::do_bus_access`; needs materialize-and-reindex).
- A **fixed** packed target (UVM `uvm_unpack_intN`: `VAR = {<<bit{__array}}`) walks
  the stream at bit granularity (`stream_to_fixed`, `walk_stream_granules` g=1) and
  computes each bit's final position directly, folding the `<<` block reversal
  (`stream_reorder_pos`, 11.4.14.2) and left-align placement into one run-time
  shift, so no stream buffer. A narrower stream is zero-padded right; a wider one is
  a run-time fatal (the width is a run-time value here, unlike the fixed-size case
  slang rejects at compile time).
- A dynamic array of a packed struct, and a dynamic array nested in an otherwise
  fixed aggregate, work (`collect_agg_stream_chunks`); an associative-array operand
  is refused (6.24.1 excludes it from the bit-stream types).

## Oracles

Dynamic arrays and queues use iverilog 13. **Associative arrays have none**:
iverilog cannot parse `int a[int]`, and verilator violates 7.8 by *creating* an
entry on a read of an absent key (`num()`/`foreach` then see the phantom key), so
they are pinned to the LRM (`tests/associative_array_test.cpp`). **Streaming
into/out of a container has no iverilog oracle** ("Streaming concatenation not
supported"); verilator covers the fixed shapes, and the rest is pinned to 11.4.14 plus
slang's constant evaluator (`tests/streaming_test.cpp` folds the same expression
into a `localparam`).

## The queue engine as linked bitcode

- A queue's element operations (push, pop, insert, delete, append range over the
  ring, plus `rt_queue_grow` and `rt_queue_drop_tail`) are written once in
  `src/runtime/Queue.cpp`. A design either calls the runtime's build or has the
  functions linked into its own module and optimized there. The second is the
  kernel decision (hot paths avoid the runtime, memory management calls it,
  `kernel.md`): the descriptor each call passes is a constant, so stride, element
  kind and the element kernel call fold away.
- Build: `Queue.cpp` is compiled with the clang matching LLVM, with
  `-DCLOTHO_BITCODE_IMAGE` and embedded via `#embed`; no globals, only the two
  runtime calls left undefined (checked by `tests/queue_test.cpp`).
  `CLOTHO_RT_BITCODE` is `AUTO` (probe at configure; otherwise a design calls the
  runtime's queue functions, the same code over the same kernels, slower and
  nothing else), `ON` (configure error; linux-x64 CI uses it so a regression fails
  rather than degrades), `OFF`.
- Link (`link_runtime_bitcode`, before the pipeline): inlining costs compile time at
  every site (about 34k host instructions per IR line for baseline code; 25 lines
  for an inlined push), so only sites that may run more than once get it. A call is marked
  `cold` (`Backend::queue_engine_call`) when outside every loop of a process that
  starts once and ends (`initial`, program `initial`, `final`); subroutines,
  `always` and anything in a loop are unmarked. A module with no unmarked call is
  untouched. Functions are linked lazily under their own names, internalized, with
  build attributes and module named metadata stripped so the inliner accepts them.
  Push and pop are `alwaysinline` (constant work; out of line they keep most of the
  call cost: 0.46x instructions inlined vs the runtime's own, 0.77x as a copy per
  element type). Insert, delete and append loop over elements, so each is copied
  once per element descriptor (`CloneAndPruneFunctionInto`) or per stride for plain
  bytes, and left `noinline`: same instruction count as inlining everywhere at
  `-O`, 0.73x vs 0.77x for baseline code, and faster to compile.
  `rt_queue_grow`/`rt_queue_drop_tail` stay runtime calls.
- **Element kernels** (`ir/llvm/ElemKernels.cpp`): for an element that owns heap,
  the backend generates the descriptor's `copy` (construct a copy into an
  uninitialized slot) and `destroy` from the descriptor itself and stores them as
  constant pointers; after inlining the call is direct, and a string element is a
  `memcpy` of the empty image plus `rt_string_assign`. A plain-bytes element has no
  kernels (`memcpy`). A queue is only ever handed this form (`queue_elem_ops`),
  including by the runtime's own `rt_queue_assign`/`delete_all`/`move` and for the
  `inner` of a queue of queues, so there is one path. An aggregate with more than
  `kElemKernelLeavesUnrolledMax` heap leaves is walked by a loop over its leaf
  table, one arm per distinct leaf type (kernel size follows leaf types, not
  leaves). Two element types that lay out alike (`append_layout`) share one
  descriptor and one pair of kernels.
- Compile cost (host instructions vs before the engine, `tests/perf/cases/queue_*`):
  56 element types straight-line 1.06 (default and `-O`); 16 modules 1.07/1.10; the
  same with every operation in a loop 2.2/2.6 (the price of inlining at 280 sites,
  not of the number of types); small designs 1.03-1.05 / 1.09-1.17.
- **Not yet:** dynamic arrays, associative arrays and strings keep calling the
  runtime and its interpreter; the same mechanism is the way to move them
  (`docs/TODO.md`).
