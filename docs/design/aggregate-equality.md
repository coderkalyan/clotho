# Aggregate equality

Tier-3 decisions. Normative; code that disagrees is drift unless the decision changes
first. `**Not yet**` marks such drift. Aggregate equality stays separate from scalar
equality but is implemented completely and recursively, with no refusal that exists only
because a combination was not wired.

- `==`, `!=`, `===`, `!==` on an unpacked struct, fixed unpacked array, queue, dynamic array
  or associative array are one IR node, `AggEq`, over two lvalues of one type; `!=`/`!==`
  are a `Lnot` of it. The backend (`lower_agg_eq`) is the single comparator.
- `eq(mode, type, a, b)` has exactly one rule per type kind and recurses at any nesting;
  `mode` is `Logical` (`==`) or `Case` (`===`):
  - integral, packed struct/union, enum: Logical per LRM 11.4.5 (a bit position known in
    both operands that differs gives 0, else any x/z gives x, else 1); Case compares value,
    x and z planes.
  - real, shortreal: IEEE-754 `==`, no x/z; `===` on a real operand is illegal (Table
    11-1), inside an aggregate it compares like `==`.
  - string: content. Class handle, chandle, event, virtual interface: identity.
  - unpacked struct / fixed array: AND-reduction over members/elements.
  - queue, dynamic array: different sizes give 0, never x; equal sizes AND-reduce.
  - associative array: equal iff the same (key, value) pairs: sizes, then a lock-step walk in
    sorted-key order, keys exact, values by recursive `eq`; a different key set is a
    definite 0. Same rule for a whole array, a member, an element, any nesting.
- AND-reduction is `Land`: any definite 0 gives 0, else any x gives x, else 1, so a definite
  mismatch wins over an unknown member.
- The result is 4-state only for `Logical` over a type with a 4-state leaf
  (`types::has_four_state_leaf`); a `Case` result is always a known 2-state bit.
- Any expression of aggregate type is an operand; one helper materializes a non-lvalue
  (assignment pattern, function result, `?:`, slice) into a temp, used by every equality and
  by the ambiguous `?:` of LRM 11.4.11.
- Open, pending the maintainer: which LRM clause defines associative-array equality (code
  cites "11.4.5 / 7.9"), and whether a key-set mismatch propagates x in logical mode.
  **Not yet:** logical `==` over an associative array whose value has a 4-state leaf is
  refused at one site (`guard_agg_eq_members`); `===` and every other combination work.
