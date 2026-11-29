# Random sequence generation — `randsequence` (LRM 18.17)

Tier-3 design doc. Normative: the maintainer's decisions for `randsequence`;
code that disagrees is a bug unless the decision changes first. **Not yet**
marks a decision the code does not follow today.

Status: all of 18.17.1–18.17.7 landed (productions, `:=` weights, code blocks,
`if`/`repeat`/`case` production statements, `rand join`, `break`/`return`,
value passing). One deliberate refusal: a `rand join` operand that is itself a
`rand join` (**Not yet**; 18.17.5's "to depth of 1" does not describe nesting).

Owned here: production-to-`ir::Function` lowering, the production ABI,
rule-selection and weights, the abort model, value passing, the `rand join`
algorithm. The RNG and random stability are `constrained-randomization.md`'s
(random stability); thread seeding is `process-class.md`'s.

## What slang does and does not do

- slang parses and eagerly elaborates `randsequence` (every rule, weight,
  argument and code block is bound; its diagnostics for names, argument
  binding, `rand join` shape, duplicate productions, `return`/`break` legality
  are already emitted and not re-checked). It does **not** check recursion,
  weight non-negativity, zero total weight, repeat-count sign, `rand join`
  count range, reachability or termination, and has no constant-eval path.
- slang synthesizes the implicit 18.17.7 result variables but records **no**
  occurrence-to-index map.
- Two slang defects are fixed by `patches/slang-randseq-rule-pairing.patch`
  (same precedent as `slang-class-forward-ref.patch`; working around them would
  bake a copy of slang's syntax pairing into the frontend): `createCaseProd`
  pushed one `ProdItem` per *label* but consumed one per *item*, mis-pairing every
  item after a multi-label one (the LRM's own 18.17.3 `1, 2 : DISK` example), and
  the weight-clause code block was created once per prod instead of once per
  rule, silently swapping code blocks in a rule with several. **Not yet**
  upstreamed or fixed in slang: `StatementFlags::InRandSeq` is *assigned*, so a
  `continue` in a production code block nested in a loop is wrongly rejected and
  a `return` in a production inside a `fork` escapes the `ReturnInParallel`
  check.

## Lowering model

- **One `ir::Function` per production**, `is_task` when the enclosing body is a
  coroutine (uniform over the production set, since productions call each other
  and `TaskCall` is legal only in a coroutine). The 18.17.7 `GenQueue` example is
  left-recursive, so inlining the grammar into the enclosing body (verilator's
  model; it cannot compile that example) cannot express the LRM. Ids for the
  whole set (plus two more per `rand join` operand) are reserved before any body
  is built, which makes mutual recursion free. The randsequence is entered by a
  direct call to the first production.
- Rejected: a runtime interpreter over a grammar table (code blocks are
  arbitrary SV including timing controls, so the table would hold JIT'd thunks
  anyway, and every step becomes a runtime call where function-per-production
  lets the inliner flatten the common non-recursive case); `NamedBlock`+
  `Disable` for `break` (`Disable` binds lexically within one unit, and `break`
  must unwind a chain of production calls); a randsequence-private RNG (new
  storage, membership in the analysis seed set, perturbs designs that use none;
  18.14.2 puts randsequence on the thread's stream).
- Captured enclosing-frame variables are found by driving
  `ForkCaptureDetector` over an explicit walk (`RandSequenceStatement` has no
  `visitExprs`/`visitStmts`, and production `visitExprs` skips code blocks).
  Memoized per statement: a production takes everything it reads as a formal.
  On a build failure each builder fills its reserved slot with a dead body and
  siblings keep building.
- No recursion-depth cap: Clotho caps no other SV recursion; the native stack is
  the limit.

## Production ABI

`prod([this,] output bit $abort [, output T $result], formals…, captures…)`.

- `$abort` and `$result` are **`output`, not `ref`** (a departure from the
  original plan). The backend's copy-out epilogue delivers both at every
  return, correct even for a production that suspends; the caller's own slot is
  the callee's actual, so the flag propagates one frame per return with no
  shared state and nothing allocated per activation. The planned entry wrapper
  was unnecessary: nothing above the statement can unwind, so the top-level
  flag/result are write-only temps. A non-void production is a *task* in the
  common case and tasks return void, so one output-formal ABI beats two ABIs
  keyed on suspendability (rejected: `Ret`).
- `$abort` is cleared at each production's entry (an output formal is not seeded
  from the caller). Captures are `ref` formals in `ForkCaptureDetector`'s
  first-reference order (empty in a process body; module signals resolve
  directly). A block may share an automatic with a detached fork (the box handle
  travels by value). `this` is spliced as for a method when the block reads a
  class member (slang's lookup walks through production scopes).
- `return` is a plain `RetVoid` in that production's function (18.17.6: aborts
  the current production), storing through `$result` first. `break` with no
  enclosing loop stores 1 into `$abort` and returns, and every caller tests
  `$abort` after every production call (one load + one unlikely branch is the
  whole cost); `break` inside a loop is ordinary (18.17.6 defers to 12.8,
  innermost wins). This needed `loop_depth_` on the lowerer (reset per function
  scope) and `FnCtx::in_randseq`, and closed a latent hazard: the backend's
  `Break` arm indexed `loop_targets_.back()` on slang's guarantee that a `break`
  is inside a loop, which a randsequence `break` violates. A `repeat` production
  statement's loop does not raise `loop_depth_`: 18.17.4 says a `break` there
  terminates the entire randsequence.

## Rule selection and weights (18.17.1)

- A single-rule production draws nothing and evaluates no weight: draw counts are
  observable, so this is a contract, and a weight is meaningless without
  alternatives. A zero-total-weight production generates nothing and consumes
  **no** draw (follows `randcase`, 18.16; 18.17 itself is silent).
- N rules: weights evaluated once, in source order, self-determined, on **every
  activation** ("weights … change dynamically"), then `lower_randcase`'s ladder
  verbatim (unsigned wrapping sum at the widest weight's precision, `sum != 0`
  guard, one `urandom_range(sum-1, 0)`, cumulative ladder). A sum wider than 32
  bits uses the shared stitched draw: `⌈w/32⌉` words, masked to the bit length of
  `sum-1`, redrawn while not below the sum (rejection keeps it exactly uniform; a
  multiply-shift would need a multiply wider than the sum).
- **An omitted weight is the integer literal 1 at 32-bit precision** and folds
  into the common width: at the one-bit minimum two omitted weights sum to zero
  and neither alternative is ever generated (a real bring-up bug).
- Generation order within a rule: prods left to right, then the weight-clause
  code block (forced by the LRM's `GenQueue`, whose block reads the rule's own
  production result). Evaluation order per activation: weights → draw → selected
  rule's prods (arguments left to right, then the call) → code block.
- The five prod kinds: `Item` (call, copy result, test `$abort`); `CodeBlock`
  (ordinary statements; its declarations give 18.17's anonymous automatic
  scope); `IfElse`; `Repeat` (count into a temp, then a loop); `Case` (one common
  compare type, selector evaluated once, first-match chain, multi-label items
  OR their compares, no match and no default generates nothing, 18.17.3).

## Value passing (18.17.7)

- Result variables are locals of the production, found by **replaying slang's
  `createRuleVariables` counting walk** over the rule: an item counts 1, a code
  block 0, `if/else` its two items, `repeat` its item **once** (Example 2:
  `repeat(5) C` makes `C` scalar, every iteration overwrites it, the readable
  value is the last), `case` each item once including `default` and a multi-label
  item once, not per label (counted through the syntax, since `default`'s
  position is not recoverable from the bound `CaseProd`).
- They are **default-initialized** (`lower_var_decl`), not left at the frame's
  raw contents: 18.17.7 calls an unwritten result "undefined"; frame garbage is
  not reproducible run to run, the type default (Table 6-7) is. The value
  travels through a caller temp (an `output` actual is a raw slot; a `[1:N]`
  element is a composed lvalue) and is copied in after the call.
- Return type is unrestricted. Containers (queue, dynamic array, associative
  array) reuse the blocking half of the ordinary whole-container assignment
  lowering, split out as a shared `emit_container_store`: those functions
  dispatch on the RHS expression shape, and a second partial copy of that table
  is what rots. The copy back out of the caller temp is place-to-place. The
  declaration-initializer path (`emit_handle_member_copy`) is deliberately not
  merged: it treats `new[N]` as construction and refuses sources these accept.

## `rand join` (18.17.5)

- Operands are plain production items (parser-guaranteed, at least two). The
  interleaved units of operand `S_i` are the top-level prods of the rule it
  selects plus that rule's trailing weight code block, each generated
  atomically. **Decision:** the code block counts as the sequence's last unit
  (the clause says "nonterminal symbols to depth of 1" and does not classify it;
  this preserves the one invariant it states, that each sequence keeps its own
  relative order).
- A whole-production entry point cannot be advanced one unit at a time, so each
  production *named as an operand* gets two more entry points: `plan` (performs
  the rule draw through the same weighted-pick code, so draw order matches a
  plain call, and reports the chosen rule and unit count) and `step` (generates
  one numbered unit; a `$stop` flag reports `return`, which ends only that unit's
  sequence, 18.17.6). Inlining operands into the driver was rejected: `return`
  inside an inlined operand would return from the caller.
- The driver evaluates each operand's arguments once into temps, calls `plan` for
  each, then repeatedly picks an eligible operand by weight and calls its `step`,
  until all are exhausted.
- **Activation record:** `step` is entered once per unit, so nothing a production
  holds across its units may live in its frame. Declared formals (one cell each:
  `input`/`inout` copy in, `output` takes the type default, `ref` aliases the
  actual, evaluated once) and the rule variables (default-initialized once) are
  hoisted into the driver's frame and passed back as `ref` formals. Copy-out of
  `output`/`inout` happens once after the last unit (**decision**: 18.17.7's
  "similar to a task call" and 18.17.5's silence on interleaving make the
  *activation* the natural unit; an `input` the body mutates keeps the mutation
  between units, as in a plain call).
- **Bias weight.** 18.17.5 pins three points only: 0.0 favours the shortest
  remaining sequence, 1.0 the longest, 0.5 (also the default) does not
  prioritize. The real is evaluated once, clamped to [0,1] (**decision**: slang
  only requires a numeric type, and clamping keeps the ladder non-negative) and
  quantized to 1024ths (`X`); weight `w_i = (1024−X)(Lmax+1−L_i) + X·L_i`. It
  hits all three anchors exactly, is monotone between them, is integer-only (no
  libm, no real IR, reuses the ladder) and is ≥ 1 for any eligible operand so
  no zero-total guard or wasted draw. `w_i = L_i^(2X−1)` was rejected (a `pow`
  per step for a distribution the LRM does not pin). **Do not copy verilator**: it
  ignores the expression and re-picks with fixed probability ½ per step.
- A `rand join` operand that is itself a `rand join` is refused: its state is an
  interleaving cursor per inner operand chosen at its own plan time, so the
  outer `step` would have to be a resumable driver rather than an indexed one.
  **Not yet.**

## Draw contract

- Draws are `urandom_range`, so the enclosing body joins `ir_draws_rng`
  automatically and 18.14.2 stability follows with nothing new. Counts: 1-rule
  production 0; N ≥ 2 with nonzero sum ≤ 32 bits 1; wider sum `⌈w/32⌉` per
  attempt (rejection, under two attempts on average); zero total 0; `plan` of an
  interleaved production the same as one activation; `rand join` 1 per generated
  unit on top of each `plan`; `if`/`case`/`repeat` production statements none.

## Oracle

- iverilog does not parse `randsequence`. Verilator 5.050 is a partial oracle: it
  inlines the grammar with `goto` labels, so it cannot compile the left-recursive
  `GenQueue`, rejects the 18.17.7 value-passing examples, passes one byte of a
  string production argument, crashes (`std::out_of_range`) on the 18.17.6
  `break` example, and ignores the `rand join` bias. It agrees on weights,
  if/else, case, `repeat`, the `return` example, and the legal *set* of `rand
  join` interleavings. Everything else is derived from the clause text.

## LRM decisions recorded

- Single-rule production: no draw, no weight evaluation. Omitted weight is the
  32-bit literal 1. Zero total: nothing generated, no draw. Weights unsigned,
  wrapping at the widest weight's self-determined precision (18.16 "each summand
  is unsigned" is the closest text).
- `repeat` production's loop is not a `break` target (18.17.4); a repeated
  production writes one result slot, not an array (18.17.7 Example 2).
- Unwritten result slot reads the type default (Table 6-7), not "undefined".
- `case` production: no match and no default generates nothing; labels compared
  in order, first match wins (18.17.3).
- `rand join`: code block is the last unit of its sequence; bias is the linear
  anchor interpolation above, clamped; interleaved-production arguments copy at
  the ends of the activation.
