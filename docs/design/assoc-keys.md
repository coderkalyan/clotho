# Associative-array keys

The maintainer's decisions for associative-array index types (LRM 7.8.5). They
are normative; code that disagrees is drift unless the decision changes first.
Every legal index type works: integral (2-/4-state, enum, packed), `[*]`
wildcard, string, class handle, chandle, event, virtual interface, unpacked
union, unpacked struct / fixed array, queue, dynamic array, associative array,
and any nesting of these (including the LRM's `struct { byte B; int I[*]; }`).
Real or real-containing keys are illegal (7.8.5; slang rejects them).

## LRM constraints

- 7.8.5: equality must be defined (this includes all dynamically sized types); x
  or z anywhere in an index is invalid; an empty value or null does not
  invalidate it.
- **Ordering is free where no relational operator exists** (unpacked struct,
  unpacked array, queue, dynamic array, associative array): order may vary
  between tools but must stay the same within a run while no indices are added
  or deleted. Order is meaningful only for integral (numeric), string
  (lexicographic, 7.8.2/6.16.8) and class handle (7.8.3: deterministic but
  arbitrary). This is what frees the encoding for everything else.
- 7.8.6: a read with an x/z index warns and returns the nonexistent-entry value; a
  write is ignored with a warning.

## Key model

- A key crosses the ABI as a normalized byte span `{const u8* ptr, u32 len}` such
  that equal keys give equal bytes and unsigned lexicographic byte order equals
  the LRM traversal order for that key type. The runtime is key-kind-agnostic:
  hash over the span, `memcmp` equality, `memcmp` ordering with shorter-is-less
  on a prefix, no per-key-type ops descriptor. The map owns a copy of each key
  (`std::string`); `rt_elem_ops` covers values only.
- Integral / enum / packed / class handle: big-endian `ceil(W/8)` bytes, MSB
  flipped when signed (offset-binary), constant length per type. A class or event
  handle serializes as its object's **identity number**, 8 big-endian bytes,
  never its address (`garbage-collection.md`): handle keys order by first
  numbering, null first, the same every run; the collector finds handles by
  walking key bytes as this encoding wrote them, using a backend-emitted shape
  (the decode side is the one part of the encoding the runtime also knows).
- `[*]` wildcard: fixed 64-bit unsigned big-endian, so `8'd5` and `32'd5` are one
  key (7.8.1 width-agnostic equality). **Deviation:** an index wider than 64 bits
  truncates. (A variable-length "strip zeros + length prefix" form was rejected:
  lexicographic order is not numeric for variable-length keys.)
- Unpacked struct / fixed array: leaf-by-leaf depth-first serialization, never a
  `memcpy` of the storage image (ABI padding holes are never written, so equal
  structs could differ bytewise, and per-leaf signedness would be lost: the
  unpacked struct's `Field::is_signed` and an array's `Type::elem_signed` carry
  it). `agg_key_bytes` is a pure type walk, so length is a compile-time constant.
- **Prefix ambiguity**: concatenating variable-length leaves is not injective
  (`'{"ab","c"}` vs `'{"a","bc"}`), so keys are classified at lowering as
  **fixed** (every leaf integral/handle-shaped; encoding unchanged, built in an
  entry-block alloca with no call) or **variable** (some leaf is a string or
  container; built in the `rt_keybuf_*` mark/pop scratch, because key
  construction nests and the map copies the span on insert).
- In a variable key each variable-length component is `u32 length (BE) || bytes`;
  a queue / dynamic array is `u32 count || elements`, recursively; an
  associative array is `u32 count || (key, value)` pairs in the map's sorted-key
  order (canonical, so equal maps produce equal bytes). A **bare string key**
  stays raw so 6.16.8 lexicographic order survives; a string inside an aggregate
  is length-prefixed; the two never mix in one span. Ordering of variable keys is
  arbitrary-but-stable (legal per 7.8.5). `null`/empty encode naturally.
- **Denormalization** (`first`/`last`/`next`/`prev` writing the key to a user
  variable) is a real deserializer for variable keys and materializes fresh
  queue / dynamic-array / assoc handles; lookup, `exists`, `delete` and element
  access never decode. An assoc-bearing key forces the source map's sorted index,
  so first use is O(n log n).
- Key size is unbounded (trust-the-user, like every other container operation).
- **Not yet:** a non-lvalue dynamic-array / associative-array key expression (a
  literal, slice, in-place call result) is refused; it needs the twin of
  `materialize_queue_rvalue`.

## Invalid (x/z) keys

- x/z never reaches the span: only the must plane is serialized and the may/z
  planes fold into an `i1` validity carried as the place's `Guarded` verdict
  (`AssocKeySpan::valid`). Read: element default, no entry created; write:
  dropped (and `put_ptr` branched around, so `num` never sees the key);
  `exists` 0; `delete` a no-op. The 7.8.6 warning is emitted under
  `--sanitize=bounds` (`RT_BOUNDS_ASSOC_KEY`). `next`/`prev` take the key as a
  *probe* (7.9.4 allows an absent one) and the clause defines no invalid-probe
  behaviour, so it normalizes as its must bits.
- slang wraps the index in an implicit conversion to the index type, and a
  conversion to a 2-state or narrower type turns x/z into 0 before the backend
  sees it (`integer k = 'x` indexing `int a[int]` hit entry 0). `lower_assoc_key`
  therefore evaluates a 4-state index whose cast could drop a bit once, casts it,
  and hands it on as all-x if the expression as written had an x/z bit
  (`docs/LRM_NOTES.md` note 71). 2-state indices, or casts that keep every bit,
  take the old path.
- `lower_assoc_key` is the single frontend key entry; `emit_assoc_literal_init`
  routes through it. `const_table_signal` still bypasses it but is unreachable
  (parameter-typed assoc constants are refused by an independent restriction).
- Whole-associative `==`/`!=` compares the canonical serialization of each
  operand (bit-exact, so `===`/`!==` always work); plain `==`/`!=` are refused
  for a 4-state-capable value element, where the LRM's X-propagating answer can
  differ from a flat compare.
- `%p` of an assoc splits on `is_agg_abi_ref` for the key like `key_operand()`;
  a bare queue/dynamic-array/assoc key refuses `%p` cleanly.
- Encoder state across a runtime loop of unbounded trip count (unknown-bit
  accumulator) must be memory-backed (`i1*` alloca), not an SSA reference.

## Oracle and tests

- iverilog cannot compile these; behaviour is pinned to the LRM. Compare **sets,
  not order**, for every key type without a relational operator; assert order
  only for integral and string keys. Assert stability (traverse, insert nothing,
  traverse again), injectivity (`'{"ab","c"}` vs `'{"a","bc"}`), value semantics
  (mutating the source container after insertion must not move the entry), and a
  `first`/`next` round trip through a user variable.
