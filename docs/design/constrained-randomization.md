# Constrained randomization (LRM 18)

Tier-3 design doc. Normative: the maintainer's decisions for `rand`/`randc`,
`randomize()`, `std::randomize`, hooks, `rand_mode`, `srandom` and the
per-object RNG; code that disagrees is a bug unless the decision changes
first.

Constraint blocks over one object's own variables are solved by libcrv (see
"Constraints"); the rest of this document describes the objects, calls and draws.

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
  and the six words of the cycle of each `randc` property. Carrying them as
  fields rather than a backend layout extension keeps the whole backend out of
  the feature: member selects reach them, `new src` copies them, and GC tracing is
  unchanged (no pointers).
- A `static rand` property is one variable for all instances (18.6.3), and so
  are its `rand_mode` (18.8) and `randc` cycle (18.4.2): the value, a mode flag
  and the bitmap are static storage beside each other, not fields. A static
  property that cannot be randomized (a type or `randc` width no rule handles)
  is left an ordinary variable.
- Ordinals number the object variables and the static ones separately, each in
  declaration order deepest-base-first, so a derived class extends the base's
  ordinals. An object variable's mode is one bit of as many 64-bit words as the
  class needs. Only `get_mode` and `set_mode` know how a mode bit is stored.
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
  existing copy slot: `"$randomize"` `(this, session, step)`, slot 0 of every
  class, and `"$randops"` `(this, op, arg)`. One opcode-dispatched
  `$randops` serves `srandom`, `rand_mode` set/query and the randstate codec:
  these are rare operations, not worth four slots. Every class currently pays 16
  descriptor bytes plus two small functions; measured +1 KB `--emit llvm` on a
  one-class design.
- `randomize` stays a genuine virtual (LRM requires it). The per-property form
  `obj.x.rand_mode(0)` resolves the ordinal statically; only the block's
  address is dynamic.
- A call works on the set of objects its active `rand` handles reach (18.5.8),
  each once, in phases: every `pre_randomize`, then in a design with constraints
  every solve, then every variable, then every `post_randomize`. A solve that
  fails ends the call with 0: nothing is stored and no `post_randomize` runs.
  All draws come from the called object's generator
  (18.14.3, 18.15), and a static variable is assigned once. For a class without
  `rand` handles the set is the object itself and the body does all of it
  inline. Otherwise the runtime keeps a **session** (`runtime/Randomize.cpp`)
  with the objects and their order, and generated functions run the steps over
  them in loops, so that no chain of handles recurses: `$rand.gather` finds the
  objects and runs `pre_randomize`, `$rand.finish` assigns and runs
  `post_randomize`, and `$rand.drive` is one after the other. The code that
  begins a session ends it, and the backend ends it on a `$finish` or a kill.
  The loops dispatch on objects of any class, which is why `$randomize` has one
  slot everywhere.
- A hook can change handles and modes, and the state the last `pre_randomize`
  left decides the set. Before an object's hook, each object on the path to it
  is asked what its handle holds now (`$rand.check`, by the same emitted code
  that followed the handle), and the walk is repeated until one runs no hook. The check
  costs the depth of the object, so hooks on a long chain cost its square;
  without hooks one walk is enough.
- `randomize(x, y)` and `randomize(null)` give the session a constant table of
  the names, a bit per variable laid out as the mode words are, which replaces
  `rand_mode` for the called object (18.11).
- A link of the walk is an element of a variable of an object, never an address,
  so that the storage of a handle may move.
- A variable that no constraint reads is assigned by straight-line
  `if active[k]: <field rule k>` in ordinal order.
- Hooks are not chained by the caller: `find_rand_hook` walks the class chain
  most-derived-first and calls the first *user* declaration (slang's synthesized
  empty built-in is filtered out). Reaching a base's hook is the override's job
  via `super.pre_randomize()`, which is what the LRM's default chaining does.
- A null handle is skipped and `randomize()` still returns 1 (not an LRM failure
  case; verilator agrees).

## Field draw rules

- One primitive, `ObjRandom` (high 32 bits of one xoshiro256++ step on the
  object's RNG): integral W ≤ 32 one masked draw; W > 32 `ceil(W/32)` chunked
  draws; 4-state fields get a 2-state value (never x or z, 18.4); enum one draw
  Lemire-mapped over the **named constants that hold no x or z** (18.3; uniform
  over labels, not the base type's range; an enum with none is left alone); fixed
  unpacked array element-wise; non-`rand` and `rand_mode(0)` untouched.
- The size of a dynamic array is never randomized without a constraint.
- **`randc`** (18.4.2: every value of the range, `2^W` of them for W up to 32 or
  an enum's named constants, appears once per cycle in random order): a state of
  six words per property (`runtime/RandcOrder.h`), which has a seed, drawn from
  the object's generator when a cycle starts, that fixes the order, so that
  `srandom` leaves a cycle alone (18.13.3). A cycle is over the ordinals of the
  declared values in ascending unsigned order. Up to 256 of them keeps a bit for
  each taken value and takes the unused one with the least key; more are a keyed
  permutation and the number taken. A draw is a runtime call (`rt_randc_next`;
  the backend passes pointers, not offsets).
- The draw order (ordinal order, one rule per field) is a contract, not an
  accident: a class without constraints draws the same values as it would if no
  class had any.

## Constraints

- `lower/Constraints.cpp` makes one model per class with constraint blocks, of
  the blocks of its whole chain, a later declaration of a name replacing an
  earlier one (18.5.2). Expressions are translated from the HIR that ordinary
  lowering gives them, so widths and signs are decided in one place.
- The model's variables are the `rand` elements that constraints read. Every
  largest subexpression without random variables is an input, computed by the
  generated code of each solve in an `attempt` region: a fault or an x or z bit
  there leaves it without a value, which the solver treats as an evaluation
  error (18.5.12). `&&`, `||`, `!`, `->`, `if` and `?:` with a random operand are
  nodes of the model, because they decide which errors are hidden.
- A `soft` constraint, a `disable soft`, and what the `->`, `if` and `else`
  around them ask, are not folded into one expression: the walk of a block
  carries that condition and gives the model each constraint with it. The model
  ranks soft constraints by the order it gets them, so blocks are filled from
  the lowest priority up (18.5.13.1), which is not the order of the numbers that
  `constraint_mode` goes by, and an inline block is a later part.
- `dist` items are given to the model with the block's other constraints, and
  `solve ... before` as orderings of its variables; the model and the solver do
  the rest (18.5.3, 18.5.9). Circular orderings are found when the call runs.
- A class whose blocks hold a construct that is not supported compiles with a
  warning, and its solve is a fatal that names the construct: the class may
  never be randomized, as many in a large library are not. Illegal constraints
  are errors.
- A block's `constraint_mode` is a bit in the object, or one flag for a static
  block (18.9, 18.5.10).
- The runtime (`runtime/Constraints.cpp`) keeps one solver per run, which holds
  each class's model from its first solve. Nothing else in the runtime refers to
  it, so only a design with constraints links libcrv.

## `randc` under constraints

The `randc` variables of a call are drawn first, all of them together
(`Solver::cycle`, over the same parts and links as the solve), and are then known
values of it (18.4.2). libcrv skips the constraints that read a `rand` variable,
so a constraint set under a guard that names a `randc` variable is given to the
model item by item. The generated code gives each variable's cycle state with it
(`rt_crv_cycle`); a `randc` property that the object's own model may not have is
registered (`rt_crv_free`) and drawn after the constrained ones, so that a call
whose `rand` variables have no solution has used its value (note 159). The assign
step takes the value from the solve, and draws only a cycle that no solve did
(`rt_crv_cycled`).

## Functions in constraints

A call of a function of the design is an input of the model (18.5.11). One
function, `check_constraint_function`, says what such a function may not do:
`output` and `ref` arguments and changes of `rand_mode` or `constraint_mode`
are errors, a side effect is warned of. The call is made only for a constraint
whose block is on and whose guards without random variables hold.

A random variable in an argument is chosen before the other variables of the
constraint, so a call of `randomize()` in a design with such constraints is
solved in rounds (`runtime/Constraints.cpp`). Each item of a block is then a
block of the model. In each round the generated code describes the objects as
for one solve, and also which variables each item reads and which have to be
chosen before which (`rt_crv_reads`, `rt_crv_order`); the runtime numbers the
rounds so that a variable is chosen in the latest one that the orders allow,
turns on the items of the round, gives the values of the earlier rounds, and
asks for another until the last. A call is made in the first round that has its
arguments, and its result is kept. Nothing is stored before the last round, so
a function reads the members with the values they had before the call.

## Constraints across objects

One solve covers every object of a call (18.5.8). Nothing is stored before it:
`$rand.solve` asks each object for a description, its class's model with this
call's inputs, and then solves.

- A `rand` property read through a handle is a variable of the reader's model,
  with a reference record: the handle's value, the property and the element. A
  static variable is referenced by its address. At the solve the runtime links a
  reference to the variable of the same element of the target object's model, if
  the object is one of the call, and else the variable has the value it was
  given with, as state. Two handles to one object therefore give one variable.
- An element that no model of its own object reads is declared by the first
  part that references it, random if its object says the property is active,
  and stored from that part in the step after assign (`kRandStepRefs`).
- Parts that no link connects are solved separately, in the order of their first
  parts.
- The order of the parts gives the soft constraints their priorities
  (18.5.13.1): what an object's handles lead to is below the object, a handle
  declared later is above an earlier one, and an object with several handles is
  at its highest place. Inline constraints are the last part. This order is not
  that of the walk, which runs hooks and draws.

## Inline constraints

`obj.randomize() with { ... }` (18.7) makes one model per call site. A name of
the object is a member access on a variable that slang binds for the call, so it
is told from a name of the caller's. Its variables are the object's `rand`
elements that the block reads; everything else is an input, evaluated in the
caller's scope.

Such a call always has a session, which the call site runs step by step: the
object's `$randomize` binds its generator and names, `$rand.gather` runs, the
inputs are computed, `$rand.solve`, `$rand.assign`, `$rand.post`. The block's
model is one more part of the solve, and its names of variables are references
like those of a class's constraints. A variable that only the block reads is
stored by the call site.

`std::randomize(...) with` (18.12.1) has no object of its own: the model's
variables are the elements of the arguments that the block reads, and `rand`
properties that it reads through handles. A read is an argument if it is the
same chain of selects from the same variable; with an index that only the call
knows, the two places are compared when the call runs.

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
- `RandQuery` and `RandCtl` are the steps of a session and of a solve
  (`RandOp`); `CrvSolve` carries the model and the names and locations of its
  constraints as bytes. The function
  that begins a session ends it in its epilogue, whichever way it is left.

## `std::randomize`

- No object, so it draws from the calling thread's RNG via the existing
  `Urandom` tag, inheriting `ir_draws_rng` and thunk-blocking. Field rules as
  above minus `randc`. The objects of class handle arguments are the roots of
  one session with no called object, whose generator is seeded from the thread's;
  the scope's own variables are assigned between the gather and the finish. Discriminated from class randomize (they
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
