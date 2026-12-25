# Constrained randomization, step 1: the unconstrained core (LRM 18)

Tier-3 design doc. Normative: the maintainer's decisions for `rand`/`randc`,
`randomize()`, `std::randomize`, hooks, `rand_mode`, `srandom` and the
per-object RNG; code that disagrees is a bug unless the decision changes
first.

Status: P0–P5 landed (the randstate codec included, via `$randops`). Every
randomization construct with no attached constraint works.
The split is deliberate: the solver is the part whose API is unknown and it
touches the least code.

Owned here: object layout, dispatch, per-field draw rules, random stability.
The `process` class owns the *thread*-side `srandom`/randstate trio;
`classes.md` defers `rand`/`randomize` here.

## The constraint that shapes everything

- A C++ runtime helper cannot address a class property: the only offset
  channel from generated code to the runtime is the GC's handle-offset table.
  So `randomize()` cannot be `rt_randomize(handle)`; it is generated code that
  knows the layout. A runtime reflection layer was rejected as a second
  per-class offset table plus a type tag per field, to avoid emitting a hundred
  bytes of straight-line IR.

## Object layout

- A class owns a rand block iff it or any base declares a `rand`/`randc`
  property (or can receive `randomize`/`srandom`/`get_randstate`/
  `set_randstate`: a compile-time scan marks the static receiver class of every
  such call and a class owns one when any class in its chain is marked;
  unmarked classes keep no RNG and draw nothing at `new`; LRM_NOTES 63).
- The block is three **ordinary class fields** appended after the declared
  properties: the xoshiro256++ state (`bit[63:0][4]`), a `rand_mode` word for the object's variables,
  and one 256-bit already-used bitmap per `randc` property. Carrying them as
  fields rather than a backend layout extension keeps the whole backend out of
  the feature: member selects reach them, `new src` copies them, and GC tracing is
  unchanged (no pointers).
- A `static rand` property is one variable for all instances (18.6.3), and so
  are its `rand_mode` (18.8) and `randc` cycle (18.4.2): the value, a mode flag
  and the bitmap are static storage beside each other, not fields. A static
  property that cannot be randomized (a class handle, #568; a type or `randc`
  width no rule handles; a 65th static one) is left an ordinary variable.
- Ordinals number the object variables and the static ones separately, each in
  declaration order deepest-base-first, so a derived class extends the base's
  ordinals and an `i64` mask of each kind covers the chain. Only `get_mode` and
  `set_mode` know how a mode bit is stored.
- **The block's offset differs between a base and a derived class**, so it must
  never be addressed from a statically unknown type: every access happens
  inside a function synthesized for that exact class and selected by the
  vtable, so a base-typed handle reaches the most-derived body compiled against
  the most-derived layout. Rejected: hoisting the block into the object header
  (moves every property GEP, the `$cast` display arithmetic and the GC's
  assumption, and taxes every class including the vast majority with no rand
  property); storing the offset in the class descriptor (one extra load per
  access and a third variant of a struct that already varies with `--gc`).

## Dispatch

- Two reserved vtable slots, filled for every class (rand-less ones get trivial
  bodies: `$randomize` returns 1, `$randops` returns 0), exactly like the
  existing copy slot, so slot numbers are design-wide constants: `"$randomize"`
  `(this, mask, static_mask, named)` and `"$randops"` `(this, op, arg)`. One opcode-dispatched
  `$randops` serves `srandom`, `rand_mode` set/query and the randstate codec:
  these are rare operations, not worth four slots. Every class currently pays 16
  descriptor bytes plus two small functions; measured +1 KB `--emit llvm` on a
  one-class design.
- `randomize` stays a genuine virtual (LRM requires it). The per-property form
  `obj.x.rand_mode(0)` resolves the ordinal statically; only the block's
  address is dynamic.
- The generated body: `pre_randomize` (18.6.2) → the active set, taken once →
  solve region → `post_randomize` → return 1. **With `named` 0 the masks are
  filters, not the active set**: the body reads each variable's own `rand_mode`
  (18.8), so a caller that does not know the callee's dynamic type (recursion
  into a `rand` handle, plain `obj.randomize()`) passes all-ones and still
  honours modes only the callee can address. `randomize(x, y)` passes the subset
  and `randomize(null)` zero, with `named` 1: the arguments are the whole active
  set, whatever `rand_mode` says (18.11). One body serves all three forms.
- Step 1's solve region is straight-line `if active[k]: <field rule k>` in
  ordinal order, never folded away (the argument form varies the mask per call
  site).
- Hooks are not chained by the caller: `find_rand_hook` walks the class chain
  most-derived-first and calls the first *user* declaration (slang's synthesized
  empty built-in is filtered out). Reaching a base's hook is the override's job
  via `super.pre_randomize()`, which is what the LRM's default chaining does.
- Recursion into a non-null `rand` class handle (18.4) is a virtual call through
  `"$randomize"` (so a base-typed handle randomizes the derived object); a null
  handle is skipped and `randomize()` still returns 1 (not an LRM failure case;
  verilator agrees).

## Field draw rules

- One primitive, `ObjRandom` (high 32 bits of one xoshiro256++ step on the
  object's RNG): integral W ≤ 32 one masked draw; W > 32 `ceil(W/32)` chunked
  draws; 4-state fields get a 2-state value (never x or z, 18.4); enum one draw
  Lemire-mapped over the **named constants that hold no x or z** (18.3; uniform
  over labels, not the base type's range; an enum with none is left alone); fixed
  unpacked array element-wise; non-`rand` and `rand_mode(0)` untouched.
- The size of a dynamic array is never randomized without a constraint.
- **`randc`** (18.4.2: every value of the range, `2^W` of them or an enum's named
  constants, appears once per cycle in random order; an enum cycles over indices
  into its constants):
  a 256-bit seen-bitmap per property, not a permutation array. A draw picks
  uniformly among the clear bits (popcount, Lemire-map, select the *i*-th clear
  bit, set it) and clears when exhausted: an exact permutation, no shuffle, no
  rejection. The one field rule that is a runtime call (`rt_randc_next`; the
  backend passes pointers, not offsets).
- The draw order (ordinal order, one rule per field) is a contract, not an
  accident: it is what lets a later solver leave unconstrained fields
  bit-identical.

## Random stability (18.14.2)

- At `new` of a rand-owning class, exactly one draw of the *creating* thread
  seeds the object's RNG (splitmix64-expanded), unconditionally. A draw
  conditional on later use would shift every later seed in the creating thread
  when a `randomize()` call is added: the instability 18.14 exists to prevent.
  Lazy seeding at first `randomize()` was rejected for the same reason (it draws
  from the randomizing thread, so creation order and randomization order could
  swap streams).
- The seed draw is an ordinary `Urandom` instruction in the constructing body,
  so `ir_draws_rng` needed no change: a constructing process is a process that
  draws. `ObjRandom`/`ObjRandSeed`/`RandcNext` are deliberately **not** in
  `ir_draws_rng` nor `blocks_thunk`: their state is heap-resident, unlike
  `$urandom`'s frame-resident state, so a thunk-lowered body restarts no stream.
- **`$urandom` inside a class method keeps the calling thread's stream**, not
  the object's: the narrow reading of 18.14.2 ("independent RNG for all
  randomization methods within the object"), because it costs nothing and
  preserves the pinned `$urandom` streams.
- **A shallow copy carries the randomization state** (RNG state and mode mask
  are part of the copied body) and continues the source's stream: LRM 8.12 names
  randomization state as part of a copy and re-seeding would draw from the
  copying thread, which 18.14.2 reserves for `new`.

## IR

- Three tags, appended at the end of `Inst::Tag` (ordinals feed test digests):
  `ObjRandom`, `ObjRandSeed`, `RandcNext`. All take **lvalue operands**, not a
  handle plus field number, so the backend has no knowledge of the rand block.
  `RandcNext`'s handle operand is invisible to def-use walks unless the
  `OpExtra` arm of `Ir::operands` handles it (fails silently). None is
  synthesizable; none embeds a `Signal`/`FunctionId`; none suspends
  (`pre_`/`post_randomize` are functions and lower as atomic calls).

## `std::randomize`

- No object, so it draws from the calling thread's RNG via the existing
  `Urandom` tag, inheriting `ir_draws_rng` and thunk-blocking. Field rules as
  above minus class-handle and `randc`. Discriminated from class randomize (they
  share a name and carry no class pointer) by slang binding scope-randomize
  arguments inside a throwaway `AssignmentExpression`.

## Refusal surface

Unimplemented `BuiltIn` class
methods are a **whitelist** in `lower_user_call`, so a new slang built-in fails
loud instead of lowering slang's empty body (before this, `srandom`/
`rand_mode`/`constraint_mode`/`set_randstate`/`get_randstate` on a class were
ASan overflows or SIGSEGVs).

## Oracle

- iverilog cannot run class randomization. Verilator 5.050 was the oracle for
  hook order, handle recursion, null skip, 4-state-to-2-state, enum uniformity,
  `randc` permutation per cycle, `rand_mode` forms, argument-subset forms and
  inherited fields; it declines `randomize(null)` (pinned to LRM 18.11).

## LRM decisions recorded

- Exactly one unconditional creating-thread draw per `new` of a rand-owning
  class; none for others.
- `$urandom` in a class method uses the thread's RNG (narrow reading of
  18.14.2).
- Null `rand` handle skipped, `randomize()` returns 1.
- Unconstrained rand enum uniform over its named constants; 4-state field never
  x/z.
- A shallow copy continues the source's stream (8.12).
- Hooks resolve to the most-derived user declaration; chaining is the
  override's job.

## Open items

- Wider verification note: the six full-suite failures seen at landing were
  in-process JIT section-placement ("out of range of Delta32 fixup") artifacts,
  also present on the pre-change binary; two extra functions and slots per class
  raise the odds.
