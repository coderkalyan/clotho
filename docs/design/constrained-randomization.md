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
  and one 256-bit already-used bitmap per `randc` property. Carrying them as
  fields rather than a backend layout extension keeps the whole backend out of
  the feature: member selects reach them, `new src` copies them, and GC tracing is
  unchanged (no pointers).
- With `constraint_mode` anywhere in the design (a compile-time scan), a class
  with constraint blocks has one more field, `$rand.constraint_mode`: one bit per
  block of its chain, 64 to a word, set for a block that is off. A block keeps
  its position in the chain in every class derived from it (`constraint_blocks`),
  so a bit is found by the name the call gives. The bits are cleared at `new`.
  A static block's mode is one signal for all objects (LRM 18.5.10).
- A `static rand` property is one variable for all instances (18.6.3), and so
  are its `rand_mode` (18.8) and `randc` cycle (18.4.2): the value, a mode flag
  and the bitmap are static storage beside each other, not fields. A property,
  static or not, that cannot be randomized (a type or `randc` width no rule
  handles) is a compile error at its declaration when its class is laid out. In
  a method that is compiled only because it is in a method table, the error is a
  warning, and the method stops the run when it is called.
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
  (18.14.3, 18.15), and a static variable is assigned once.
- The runtime keeps a **session** (`runtime/Randomize.cpp`) as the record of a
  running call. The call site gives the start step a constant with the call's
  location and the names of its arguments, and the session points to it (none
  is made where nothing reads it: no arguments, in a design without constraints). It
  holds the objects and their order, and the warnings of the solves, which are
  printed only if the call returns 1. A call has a session if its class has
  `rand` handles or constraint blocks, or if it has arguments and the class has
  variables; `std::randomize` has one if it has class handle arguments. For a
  class without `rand` handles the set is the object itself and the body does
  all of it inline. Otherwise generated functions run the steps over the objects
  in loops, so that no chain of handles recurses: `$rand.gather` finds the
  objects and runs `pre_randomize`, `$rand.finish` assigns and runs
  `post_randomize`, and `$rand.drive` is one after the other. The code that
  begins a session ends it, on every way out of its body: the backend also ends
  the open sessions where the body is left early, by a `return`, a `disable`, a
  `$finish` or a kill.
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
- A variable is assigned `if active[k]: <field rule k>` in ordinal order.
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
  unpacked array and each element of a dynamic array or queue element-wise, the
  elements counted by one loop; non-`rand` and `rand_mode(0)` untouched.
- The size of a dynamic array is never randomized without a constraint. The
  elements are those the array holds when the loop begins (LRM 18.4).
- **`randc`** (18.4.2: every value of the range, `2^W` of them or an enum's named
  constants, appears once per cycle in random order; an enum cycles over indices
  into its constants):
  a 256-bit seen-bitmap per property, not a permutation array. A draw picks
  uniformly among the clear bits (popcount, Lemire-map, select the *i*-th clear
  bit, set it) and clears when exhausted: an exact permutation, no shuffle, no
  rejection. The one field rule that is a runtime call (`rt_randc_next`; the
  backend passes pointers, not offsets).
- The draw order (ordinal order, one rule per field) is a contract, not an
  accident: a class without constraints draws the same values as it would if no
  class had any.

## Constraints

- `lower/Constraints.cpp` makes one model per class with constraint blocks, of
  the blocks of its whole chain; a later declaration of a name replaces an
  earlier one (18.5.2). Expressions are translated from the HIR that ordinary
  lowering gives them, so widths and signs are decided in one place.
- A model's variables are the scalar `rand` variables, the elements of `rand` arrays that its
  constraints read, and the sizes of `rand` dynamic arrays and queues that they use, named
  directly or as `this.x` (the object's own). Every largest
  subexpression without a random variable or a connective is an
  input, computed by the generated code of each solve in an `attempt` region: a
  fault or an x or z bit there leaves it without a value, which the solver treats
  as an evaluation error (18.5.12). `&&`, `||`, `!`, `->`, `<->` and `?:` are
  nodes of the model wherever they stand, because they decide which errors are
  hidden. A constraint `a -> C` or `if (a) C else D` is the same nodes over the
  bodies: a false guard leaves its body out (LRM 18.5.5, 18.5.6). An `inside` over a
  set is one node whose members are alternatives. Each member holds when its comparisons
  with the value all hold, each comparison in the types of its own operands (LRM 11.4.13).
  Members that are constant bounds on one value make one `inside` of the solver.
  A `dist` is not part of those nodes: each is a constraint of its own of the model, under the
  conditions of the `if`s and `->`s around it, which libcrv reads as nested `if`s (18.5.3).
- Each constraint block of a class is a block of its model (libcrv's
  `constraint_mode` groups), and each part gives the flags of the blocks in force
  (`rt_crv_block`, from the object's mode bits; all in force without
  `constraint_mode` in the design). The solver takes the constraints of the blocks
  in force only, before it connects variables: a block that is off ties no
  variables together and draws as if it were not written. Where a block is off,
  its inputs are not evaluated (`when_on`), and neither are its loops or the guards
  of its loops: a loop runs only where its block is in force.
- A `foreach` over an array that is not random (18.5.7.1) has as many constraints as the array
  has elements in the call, so its body is a model of its own. The generated code runs the
  loop as it runs a `foreach` statement and gives the runtime one *part* of that model per
  iteration: the values of its inputs, among them the loop variables and the elements. libcrv
  joins the parts of a call into one model and solves that.
- A guard around a `foreach` that reads a random variable is around each constraint of the
  body's model. One that reads none is a model of its own, which the runtime solves once
  before the loop, and the loop runs only if it holds. So the guards before it in an `if` /
  `else if` chain are not evaluated again in the loop.
- A constraint that takes an array as a whole has as many terms as the array has elements in
  the call: a reduction (18.5.7.2), `unique` over arrays (18.5.4) and `inside` over an array
  (11.4.13). The model has a *list* for each, and after the model's part the generated code
  runs a loop that gives one *member part* per element, a small model whose output is what the
  element gives, such as the value of a `with` expression. Joining the parts replaces each list
  with operators on the members' outputs, so random and state arrays take one path and the
  solver has no case of its own for them. A list says whether its array can be reached, and
  where it cannot, as through a null handle, no member is described.
- An element of a fixed or dynamic array or a queue that an index with a random variable selects
  is a list too: the solver picks a member by the position of the element (18.5.7.1). Each member
  translates what has the select, with the select standing for that member's element, so that
  `a[y]`, `h[y].x`, `m[y].sum()`, `x inside {m[y]}` and `unique {m[y], x}` take one path, and a
  further random index in a member is a list of that member. A member with an error is one that
  cannot be picked, whatever caused the error (docs/lrm/1010.md).
- A list whose members differ between the iterations of the loops around it at most with the
  values of loop variables, since it reads no iterator of an enclosing `with` clause, gives its
  members once for each set of values of the loop variables that it reads, where each of those
  is an integral value of at most 64 bits; one that reads a string, wider or aggregate index of
  an associative array is not shared, and neither is one that reads an element that a random index
  selected for the member it is in. Two lists are the same list where they have one
  operation and their members translate one node of the syntax tree; `inside` gives each of its
  comparisons a node of its own, in that comparison's types (11.4.13). The first part that
  describes it emits them, and the later ones take them from that part (`rt_crv_share`), so the
  generated code reads `s` once in `foreach (a[i]) a[i] < s.sum();`, and each row once in
  `foreach (b[i,j]) b[i][j] < m[i].sum();`. libcrv combines the members
  once for all lists of one set that have the same operation, width and operands. It still
  prepares each component with all that its constraints read, so where the iterations are
  separate components, as with a state `s`, the time of a solve grows with the product of the
  two lengths.
- A call identifies a random variable by its object, its property and its element, a scalar
  being element 0 and an array element its position in draw order. Each variable of a part
  says which one it stands for, and those that say the same one are one variable. An index
  that reads no random variable is computed by the generated code of the call, in an `attempt`, so `a[k]`,
  `a[i - 1]` and `a[0]` are resolved as they run. An index that is out of range, unknown or
  not computed leaves the variable unsaid and therefore without a value, which is an
  evaluation error unless a guard discards it (18.5.12, 18.5.7.1).
- The results are read by the same identity, so which random variables a call constrains is
  decided by the parts it has. An element or variable that some constraint of the class names
  but no part of this call had, as `a[7]` under `foreach (b[i]) a[i] < 4` with a short `b`,
  is drawn in the assign step like any unconstrained variable, from the same generator: that
  of the object `randomize()` was called on. So is every element that no constraint refers to.
  A `foreach` over a `rand` array does refer to all the elements that its body reads.
- A variable that a constraint names is assigned by the same walk over its elements as any
  other, in the same draw order; each element takes its solved value where the solve had it,
  and is drawn otherwise. A variable that no constraint names is only drawn.
- In the model around a `foreach`, the `foreach` itself holds if its array can be reached,
  under the same guards. An error in a guard is therefore an error also when the array is
  empty, and a null handle or invalid index on the way to the array is an error where no
  guard removes the `foreach`.
- A `foreach` makes the size of a solve depend on the data: a few hundred to a few thousand
  elements can use up the work that the solver spends on exact random values. It then gives
  values that are only roughly equally likely, which can take long for a large group, and
  the run warns at the `randomize()` call (#1190).
- Where a constraint uses the size method of a `rand` dynamic array or queue (18.4), the sizes
  are chosen before the elements (18.5.7.1), so an object takes several solves. Only `size()`
  makes a size random. A query (`$size`, `$high`, `$right`, `$bits`) reads the size the call
  has, so a constraint with one waits for that size as a constraint that reads an element does,
  and `$` in the index of a queue is its last element (7.10.4). Before it translates any
  constraint, lowering finds which arrays each one reads and which sizes it uses, to know which
  sizes can wait for which. Each constraint of the model is then a block of its own. Each member
  under an `->` or `if` is an implication of its own (18.5.6); where members wait for different
  sizes that some constraint chooses, the constraint is translated once for each set of such
  arrays, with the other members left true. A constraint whose members are alike stays whole,
  since the solver handles the arms of one long `if`-`else` chain far better than a constraint
  for each. The generated code says what each variable has to do with the arrays (`rt_crv_dep`):
  it is a size, an element, a value that reads a count, or the marker of a loop. A solve walks
  each constraint in force from its root through what the values of the call leave random
  (`Solver::reach`, 18.5.12), and into the members of
  its lists, twice. What a constraint reads is what a solve would evaluate,
  errors and all. The sizes it uses are those that can change it, so the second walk also takes
  what is the same whatever the random values are as decided: a size behind a false guard, a
  false term, an arm that is not taken or in a constraint that is true keeps its value. The walk
  takes the sizes to be chosen as random, and is repeated while one it took for that turns out
  unused.
  The solve leaves out every block that reads an array whose size it still has to choose, and
  keeps a size only when all blocks that use it take part and it shares none with a size that
  waits. A loop over an array whose size is still to be chosen does not run, since all it reads
  waits. A loop also waits for every size read to find its array, as that of `a` in
  `foreach (h[a.size()-1].q[i])`: what it holds is left out until those are chosen, and its
  array is then found again. The generated code then describes the parts again, iterating and indexing the arrays at
  their chosen sizes (`rt_crv_size`), until a solve takes every block. The runtime keeps the sizes
  from one solve to the next. libcrv keeps what else a later solve needs, in a `crv::Call`, one
  for each object in a call: each part has a key that stands for the same part in every solve,
  made of the part whose `foreach` it is an iteration of, its model and the iteration, or, for a
  member of a list, of the part with the list, the list and the member's position in it. The arrays
  are resized in the assign step, so a call that fails changes nothing. Sizes that wait for each
  other are not supported (E0419).
- A variable that is not active in a call (rand_mode, or `randomize(x)` leaves it
  out) is a state value in the solve (18.8, 18.11).
- A constraint form that is not supported is a compile error at its construct
  (see "Refusal surface").
- The runtime (`runtime/Constraints.cpp`) keeps one solver per run, which holds
  each model from its first solve; a run drops it. Nothing else in the
  runtime refers to it.

## Inline constraints

`obj.randomize() with { ... }` (18.7) solves the block together with the constraints of the
object's class. The class's model belongs to the object's dynamic type and is compiled in its
`$randomize`; the block sees the static type of the handle and reads the caller's state, so it
is compiled where the call is. One solve takes both as parts, and their variables are one
where they name the same object, property and element.

- **Names.** A slang patch makes each name that the block finds in the object a member access
  on a variable that stands for the object, so it differs from the same name of the caller's.
  Which names are random variables of the call is decided by the code alone, in
  `lower/RandNames.cpp`: a name found in the object, or one that begins with the receiver of
  the call, is what it would be in a constraint block of the class. Every other name is a state
  variable. Where such a name refers to a random variable of the object when the call runs, as
  through another handle or a `ref` formal, the behavior is undefined. No address is compared
  when the design runs.
- **Who runs the call.** The call site. It begins a session, has `$rand.gather` run every
  `pre_randomize`, and then, for each solve: describes the block's part, has the object's
  `$randomize` describe the class's parts, describes the block's `foreach` parts, and has
  `$randomize` solve. So the block's state is read after the hooks and again for each solve,
  and the sizes that either side uses are known before any loop asks for a length.
  `$rand.solve`, `$rand.finish` and the end of the session follow as in any call. The object
  answers what only its class can: its generator, which variables are random in the call, and
  its mode bits.
- **Which classes take part.** Those a block's call can reach: the classes that derive from, or
  implement, the static class of some such call. Their `$randomize` has the extra steps. A scan
  of the design finds them, the properties that blocks name and the arrays whose size some
  constraint uses, before anything lowers, since each `$randomize` is compiled against these.
- A call without a block has no session of its own unless it needs one, and compiles as if
  no block were in the design, save in the classes a block can reach.

### The two orders of a call

The steps of a call are emitted in two places. `emit_rand_call` emits them for a call with a
block, a call that follows rand handles and `std::randomize` with handle arguments. The
`$randomize` of a class without rand handles runs them in its own body for a call without a
block, which spares the commonest call the calls between functions. Both must agree on the
order of the hooks, the solve and the assignments, on a call that cannot satisfy its
constraints storing nothing and running no `post_randomize`, and on ending the session on
every way out.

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
  (`RandOp`). `CrvPart` carries a `CrvModelInfo` record: the libcrv bytes of a
  model, the class name, the number of variables, the source extent and block
  name of each constraint, and, where its solves choose sizes, the names of the properties. A session ends as described under
  Dispatch.

## `std::randomize`

- No object, so it draws from the calling thread's RNG via the existing
  `Urandom` tag, inheriting `ir_draws_rng` and thunk-blocking. Field rules as
  above minus `randc`. The objects of class handle arguments are the roots of
  one session with no called object, whose generator is seeded from the thread's;
  the scope's own variables are assigned between the gather and the finish. Discriminated from class randomize (they
  share a name and carry no class pointer) by slang binding scope-randomize
  arguments inside a throwaway `AssignmentExpression`.
- A `with` block (18.12.1) is solved over the arguments, in a session of the call with no
  objects, by the code that solves the constraints of an object. A name is a random variable
  where it is written as an argument or as an element of one (`lower/RandNames.cpp`). A name
  that differs from an argument only in integral or string indexes, as `a[i]` beside `a[0]`, is
  compared with it as the call runs: where the index values are equal it names that argument's
  variable of the model, and elsewhere the value it has before the solve. Where a top-level
  constraint uses such a name where no random variable is supported, the block is translated
  again with the name as state in that constraint. Every other name is state, and the behavior is
  undefined where it is an argument after all (`docs/lrm/995.md`).
  Where two arguments are one by name, as `(b, b[1])`, they are one variable. An argument's old
  value is not read. Whether an argument can be set is asked of the backend, which walks its
  place as a store does but changes nothing (`RandOp::Writable`). A call that cannot be met, or
  one with an argument that cannot be set, assigns nothing and returns 0. `size()` of a dynamic
  array or queue argument is solved as for a `rand` array, and the array resized before its
  elements are stored. With a block, a handle argument, and one that is a part of a packed value
  or a member of a union, are not supported. Nor is reading as a whole an array or struct of
  which only a part is an argument, or a query that reads the number of elements the solve
  chooses otherwise than as that of the array, as `$size(q[1:$])` beside `q.size()`.

## Refusal surface

A constraint form that the solver does not support is refused at its construct by
`unsupported`: `soft` and `disable soft` in a call that chooses array sizes, `disable soft` of a whole array or structure or of a name that may be an argument of `std::randomize` (clotho#1506),
`solve … before`, a tolerance
range with a random operand that takes real arithmetic, a string in the set of `inside`, a real value in a constraint such as
`if (r)` with a real `r`, a random index of a packed value or an associative array, a `foreach` over an
array that a random index selects, a `unique` with more than one item that has a random index, an array query or `$bits` (LRM 20.6.2, 20.7) that reads a random variable to give its answer, an index that holds a reduction or such an `inside`, a reduction, `inside` or `unique` over an associative
array, over a slice other than a constant one of a fixed array, or over an array that is an argument
of `std::randomize` or one that is computed from a random variable, a reduction or `inside`, a `rand` array or sub-array compared or otherwise read as a whole, the size of a `rand` dynamic array or queue of class handles (E0412), `randc` and `static rand` variables in a constraint, variables wider than 64 bits, a `rand` variable read
through a handle that is not the object's own. A function call is refused too, except a cast (LRM 6.24.1)
and `$countones`, `$onehot` and `$onehot0` (LRM 20.9), which are translated also
over random variables; a bit-vector or size system function, and the size method of
an array, that reads no random variable is an input, and a user function is refused.
An array query does not read its operand. A random dimension number is allowed for a type of a fixed
size, where the solver chooses among the dimensions.
`$isunknown`, `$countbits` and `$clog2` over a random variable are refused. A connective inside the index of
a state array (`a[k ? 0 : 1]`) is refused with the lowering's message, `this
expression is not supported in a constraint`, although the index reads only state.
A string operand is refused too, even an equality of two strings:
`'string' type is not valid in a constraint expression`. So is an `==` or `!=` of
whole arrays, dynamic arrays, queues or unpacked structs with a 4-state element.

Unimplemented `BuiltIn` class
methods are a **whitelist** in `lower_user_call`, so a new slang built-in fails
loud instead of lowering slang's empty body.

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
