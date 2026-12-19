# `ref` arguments: live-pointer formals

**Status: implemented** for `ref` / `const ref` on scalar and packed-vector
formals, in functions and tasks. The actual is a whole variable or a whole
element of an unpacked array (`arr[i]`, const/dynamic/nested index): one
complete slot either way. Decisions are normative; code that disagrees is
drift unless the decision changes first.

**Not yet:** array/struct/string/real `ref` type; a `ref` actual that is a
bit/part-select or sub-slot (slang rejects the select outright; a struct-member
actual needs struct support); function `output`/`inout`. Each fails loud.

## Decisions

- **Live pointer, not copy-in/out** (LRM 13.5.2: the formal is bound to the
  actual's storage). Required for a task (a `ref` must see writes across a
  `#delay`); observationally equivalent for a function except under argument
  aliasing, where live-pointer is the correct one. Both unify on it.
- **One-pointer ABI, canonical type-derived shape.** A ref formal is one pointer
  to the actual's slot; the formal's frame slot and every ref-actual signal or
  frame local take the canonical type shape (`{iW}` 2-state, `{i(2W), iW}`
  4-state) whatever else is true of the actual, because the callee addresses
  the slot by the formal's type alone (LRM 13.5.2 makes types equal). Cost: a
  4-state ref actual keeps its z word even where may-z analysis could elide it;
  z-elision is ref-aware (analysed like a task inout).
- The ref formal keeps a dead frame field for index alignment; the callee
  prologue stores the pointer in a side map and `local_lvalue` returns it as
  `base`, so loads and stores need no special casing. `const ref` lowers
  to the same direction (slang enforces writeback legality).
- Pointers stay valid across a task suspend: ref actuals are module signals or
  caller frame locals, both outliving the callee.
- **A write through a ref wakes the actual's sensitivity at each write** (it is
  a write to the actual, LRM 13.5.2), including a task's writes across delays
  and a function write that reverts within the call. Servicing is per-signal
  static or via a class object, which a callee holding an opaque pointer cannot
  name, so when any ref actual has waiters or is dumped to the VCD (`design_ref_wake_`) every ref
  formal takes a wake thunk and its context after its witness chain; the call
  site passes a per-actual thunk (null when neither) and the callee, which
  knows the leaf it wrote, calls it after a scalar/struct-leaf store, whole-aggregate
  copy, string write or container mutation. A forwarded ref forwards its
  thunk.

## Oracle

iverilog rejects ref ports ("Reference ports not supported yet"), so it is not
an oracle: semantics rest on LRM 13.5.2, exercised over function ref mutation,
two-ref aliasing, `const ref` + x propagation, a task ref observed live across
`#delay`, and a ref write waking `always @(sig)`.
