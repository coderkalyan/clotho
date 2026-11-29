# Tagged unions (LRM 7.3.2)

Tier-3 decisions for tagged unions: representation, the LRM 11.9 access check, pattern
matching (LRM 12.6) and `%p`. Normative; code that disagrees is drift unless the decision
changes first. `**Not yet**` marks such drift.

## Representation

- One representation for packed and unpacked tagged unions: a flat integral value, tag in
  the high bits, payload in the low bits (`{tag, payload}` built in `lower_type`), reusing
  the whole packed-union path (`Kind::Struct`, `is_packed`, `is_union`, every field
  `bit_offset 0`): storage, NBA, VCD, change detection, whole-value `==`/`$display`/
  streaming come free.
- Packed: slang's exact `tagBits = bit_width(nMembers-1)` and width (`tagBits + max member
  width`), so part-select/streaming/equality match the LRM. Unpacked: the same width is
  synthesized, integral members only. **Not yet:** non-integral unpacked members (`real`,
  `string`, unpacked aggregate, class payload) need a true tag+aggregate representation
  and are refused loudly.
- `ir::Type` carries no taggedness (no flag, no `tagBits`): indistinguishability from a
  plain packed union is what buys the free ride, and `ir::Type` is byte-hashed with no
  spare padding. The one place that must tell them apart, `%p`, threads the slang `Type`
  alongside the `ir::Type`. `union_tag_bits` recomputes the discriminant width on demand
  for member select, the matcher and the 11.9 check.
- The bits between the tag and a narrower payload, and a `void` member's payload, are x
  (4-state) or 0 (2-state), matching slang const-eval so a run-time setter and the folded
  expression produce identical bits. `%b` shows them; `%p` does not.
- A whole-value `tagged Member(v)` expression is the only operation that moves the tag
  (LRM 7.3.2/11.9). A member write never retags.
- `$cast` into a packed tagged union succeeds only when every source tag names a member
  (LRM_NOTES 76; `packed_tags_valid`).

## LRM 11.9 access check

- Every member read and write is guarded against the current tag, planted in
  `lower_member_lvalue` (the single funnel: reads, writes, compound assignment,
  concat-embedded lvalues, `ref` args, `force`, `$fread` targets) via `check_union_tag`.
  11.9's own example puts writes under the same rule as reads.
- The guard is a `TaggedCheck` node with an all-constant site record plus the located fatal
  `rt_tagged_access` (modelled on `rt_null_handle`): one 4-state tag equality compare and
  one branch to a cold `noreturn` block. The LRM does not say whether the error stops
  the simulation; clotho reports a located fatal, as for every normative run-time error.
  An x/z tag matches no member and reports "tag selects undefined (x)" (11.9: an
  uninitialized tagged union, tag bits included, is undefined).
- Elided for a plain union and a single-member tagged union (zero tag bits). Never reached
  from a `matches` arm: `lower_pattern` extracts the payload itself.

## Pattern matching (LRM 12.6)

- `lower_pattern(pat, subject)` returns a 1-bit predicate and bindings; all five pattern
  kinds (wildcard, variable, constant, tagged, structure). Bindings are
  `PatternVarSymbol`s declared like foreach iterators. A `&&&` filter is AND-ed after
  bindings are in scope.
- `case ... matches` lowers as a first-match chain; `unique`/`unique0`/`priority` report
  exactly as a plain case (`lower_pattern_case_checked` evaluates every item predicate once,
  then overlap/no-match checks, then dispatch).
- `if`/`?:` conditions go through `lower_conditions`; the `?:` form computes the condition
  once (LRM 11.4.11) and shares it with the branchless and lazy arms, so bindings precede
  the arms. `unique`/`unique0 if (... matches ...)` (`lower_unique_if`) is the third
  `matches` guard site (LRM 12.4.2 + 12.6.2): every arm's whole condition, bindings and
  filters included, is evaluated once up front; binding a non-selected arm's variables is
  harmless (pure sub-value extraction read only inside its guarded arm).
- `casez`/`casex ... matches`: the case keyword's comparison op threads through every bit
  compare a pattern generates (`pattern_cmp`: `CaseEq`/`CasezEq`/`CasexEq`), one rule for
  every label the statement compares.
- Neither iverilog nor Verilator supports tagged unions; the reference is slang const-eval
  (`Pattern::eval`, `TaggedUnionExpression::evalImpl`) and the LRM, pinned by
  `tests/struct_test.cpp`.

## `%p` (LRM 21.2.1.6)

- A tagged union prints `'{tag:value}` (a void member `'{Invalid}`); the brackets satisfy the
  clause's "legal assignment pattern" requirement (and sv-tests
  `chapter-7/unions/tagged/basic.sv`). Leaf radix is decimal at the leaf's own signedness,
  `%g` for reals, strings quoted.
- It is the one `%p` shape rendered in the run time (`TaggedFmtP` → `rt_tagged_format_p`),
  because only the run-time tag names the valid member; the payload renders at the active
  member's own width/signedness. An x/z or out-of-range tag falls back to the whole flat
  value as one decimal leaf (the clause does not cover it).
- **Not yet:** `%p` of a queue/dynamic array of tagged unions is refused (the container
  descriptor carries no member-name table).

## Gated loud

- Pattern case / structure pattern over an unpacked *aggregate* subject (an unpacked tagged
  union is a flat integral and works).
- `force`/`release`, DPI, and queue/dynamic/associative element positions for the unpacked
  form only (they key on slang's `isIntegral()`); the packed form works.
- VCD dumps a tagged union as one flat anonymous `$var` (LRM 21.7 has no notion); tracked in
  `docs/TODO.md`.
