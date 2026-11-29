# Interface classes (LRM 8.26)

Tier-3 decisions for `interface class`: a handle type with no object, `implements`
(one or many), `extends` between interface classes (diamonds), dispatch through an
interface handle, `$cast` in every direction, `randomize()` through an interface
handle. Normative, like `kernel.md`/`architecture.md`; code that disagrees is drift
unless the decision changes first. Landed in full; `**Not yet**` marks the exceptions.

Thesis: no new runtime, ABI, allocation shape, or handle representation. Everything
rides existing mechanisms (class descriptor at field 0 with constant negative offsets,
name-keyed vtable slots, `build_pure_stub`, name-looked-up reserved slots, slang's
per-specialization `ClassType`, handle = 64-bit scalar) plus one descriptor region
pair and one numbering space. `src/runtime/` is untouched.

## Semantics that carry the design

- `implements` inherits nothing (8.26.2/3): a requirement plus a type relationship, so
  object body, prefix layout and trace map are unchanged.
- The implementation may be inherited: "does this object implement I" is a question
  about the whole base chain, not one declaration.
- One implementation satisfies every same-named prototype (8.26.6.1); method identity
  across interfaces is by name. Name keying is the LRM rule, not an optimization; two
  unrelated classes may hold different signatures at one index because the call site
  takes its signature from the interface and the receiver is guaranteed to implement it.
- A handle of interface type may hold any implementer; `$cast` is legal between interface
  handles when the object qualifies, including the diagonal `$cast(get_ref, put_ref)`
  (8.26.5).
- `randomize()` through an interface handle is legal and dispatches to the object's own
  body; `rand_mode`/`constraint_mode` through one are not (8.26.9, refused by name:
  *"rand_mode through an interface class handle is not legal (LRM 8.26.9)"*;
  `constraint_mode` keeps its design-wide "not supported" refusal until constraints
  land).
- An interface class occupies no display depth: no class may extend one (8.26.2), so
  `kMaxClassDepth` is unaffected by interface DAG depth.
- A run-time-null source in `$cast` to an interface type succeeds: 8.26.5 defers null to
  8.16, and the 8.16 reading recorded in `classes.md` applies.

## What slang does not give us (clotho's obligations)

- `getImplementedInterfaces()` is not closed over the base chain (the header comment
  says otherwise): for `class D extends B`, `B implements I`, it is empty for `D`.
  Clotho builds a class's interface set as its own closure unioned with every base's,
  mirroring `Type::implements`. Trusting the list yields a `$cast` answering 0 for a
  legal down-cast (Verilator ships this bug).
- `membersOfType<T>()` skips `TransparentMemberSymbol`, so a parent interface's
  prototypes are invisible when enumerating one interface; the closure walk is
  mandatory. The walk needs a visited set: slang has no cycle check for `implements`/
  interface `extends`.
- No prototype-to-implementation link (`getOverride()` points at the parent prototype);
  no slot or ordinal API; no `$cast` legality checking for class destinations.
- `DynamicCastConst` ("will always fail") fires wrongly on a legal interface-to-interface
  cast. Clotho suppresses exactly the instances whose type arguments name an interface
  class (harvest filter in `lower_compilation`), not the code design-wide
  (`setSeverity` keys on code alone and would silence correct warnings).
- Every interface class still carries the eight built-in methods (`rand_mode` etc.) as
  `SubroutineSymbol`s, not prototypes; filtering on `MethodPrototype` excludes them.

## The type

- An interface class interns as an ordinary `Kind::Class` `Ref` with an empty field
  table and `element = Invalid`; no descriptor, no vtable, no `class_type_id`, no
  `$copy`/`$randomize` bodies (they would address nonexistent storage), never
  `ClassNew`'d. The interface path in `lower_class_type` returns before `compute_vtable`.
- Interface ids come from a separate dense 0-based counter (`IfaceIds`, shared across
  `Lowerer`s like `ClassIds`), unrelated to display ids.
- Parameterized interface classes need nothing new: each `I#(args)` is a distinct
  nominal class (distinct id; a class implementing two is two bits; no diamond between
  specializations, 8.26.6.3). Parameters/typedefs are reached through `::` only (8.26.3).
- Handle storage, assignment, GC tracing and class-to-interface assignment (`coerce` →
  no-op `convert` between two width-64 refs) are the class-handle path unchanged.

## Descriptor and dispatch

- The descriptor gains an interface-method table (`islots`, indexed by a design-wide
  interface method-name index, `IfaceSlots`, minted on demand like `ClassIds`) and an
  implemented-interface bitmap (`W = ceil(K/64)` words), both **below** the trace-map
  pointer. The map offset stays `-72` (runtime startup cross-check untouched) and the
  display still ends where slot 0 begins. Extents are design-wide constants by backend
  emission time, so offsets are constant without a frontend pre-pass; a class's
  `iface_slots` is padded to `M` at emission.
- Both regions exist only in a design that declares an interface class
  (`Module::iface_count`, published at the end of `lower_compilation`, not a `DesignUses`
  flag: it is a declaration fact the backend needs as a count anyway). Without one,
  `--emit llvm` is byte-identical to a build without the feature. The null stand-in
  becomes a zero `clotho.nulldesc` (bitmap reads zero) only when interface classes exist.
- `islots` is meant only for classes that implement an interface. **Not yet:** it is
  emitted for every class in such a design (all-holes for non-implementers).
  `implemented` is emitted for every class, because any handle can be a `$cast` source.
- Filling `islots` for class `C`: closure over `C` and every base; per interface, per its
  own `MethodPrototypeSymbol`, set `islots[idx(name)]` to the `FunctionId` already in
  `ensure_vtable(C).at(name)` (inherited implementation falls out); a `virtual class`
  re-declaring a prototype (8.26.7) gets the `build_pure_stub`; every other index holds
  the shared `$iface.unreachable` (a located `Fatal`+`finish` IR function, not a runtime
  symbol).
- `$randomize`/`$randops` also get interface indices; an interface call site has no
  concrete class, so `iface_rand_sig` builds a never-executed signature stub per
  interface per entry point. `find_pure_proto` walks the interface closure.
- A call is interface-dispatched when `declaring_class(sub).isInterface` (the bodyless
  `Pure` stub with a non-null prototype is the detection). `VirtualCallInfo` gains
  `uint32_t iface_index` (`kNoIface = UINT32_MAX`); `load_vtable_callee` then uses a
  constant negative GEP into `islots` — same cost as a virtual call (vptr load + callee
  load, both constant offsets). `TaskCallVirtual` gets the same branch.
- Interface indices are a second numbering space. The two whole-design unions keyed on
  raw slot index (the `ref`-formal epoch ABI in `Analysis.cpp`, the RNG materialization
  in `build_rng_fns`) each need a parallel loop over `islots`; missing it silently
  miscompiles virtual `ref` formals or `$urandom` state.
- Indices and ids are minted on first encounter in the deterministic lowering walk,
  never by iterating a hash map or `class_vslot_` (determinism of emitted IR).
- A method can legitimately occupy both an ordinary slot and an interface index (8 bytes);
  do not try to alias the spaces — one is per-hierarchy, the other design-wide.
- Cost: `W` words per class, `M` pointers per implementing class (M = distinct interface
  method names + 2); data only, nothing in object body/allocator/trace map/scheduler.

## `implements` test and `$cast`

- `ClassImplements {handle, iface Ref} → i1`, appended at the **end** of `Inst::Tag`
  (mid-enum insertion renumbers tags and breaks `tests/sva_test.cpp` `monitor_shape`
  digests). Codegen mirrors `ClassIsA`, branch-free: null selects the zero stand-in,
  load the bitmap word at a constant offset, AND, OR the null answer. No eval/legalize
  arm of its own (pure, run-time only).
- Bitmap, not bloom word or sorted id list: ids are dense, so it is exact, scan-free and
  independent of how many interfaces the object's class implements.
- Directions: class→interface and interface→interface decide statically when slang says
  assignment-compatible (transitive `extends`/base-chain `implements`), else a run-time
  `ClassImplements`; interface→class is the unchanged `ClassIsA` (the object behind an
  interface handle is always a real class); `null` always succeeds.
- `lower_cast`'s "unrelated types always fail → constant 0" fold depends on single
  inheritance and is restricted to pairs where neither side is an interface class.
- `%p` of an interface handle prints its declared name, or `null`. `$bits`/bitstream
  casts of an interface handle are slang's refusals. Nested `interface class` inside a
  class (1800-2023) is untouched (tracked in `TODO.md`).

## Rejected alternatives

- Fat interface handles (`{itab, object}`): forks the one-word handle that gives free
  assignment, `==`, args, container elements and a one-word trace-map leaf.
- Sorted per-(class, interface) itables: dispatch becomes a search.
- Seeding every class's slot map with an interface region: requires a whole-design
  pre-pass before the first descriptor (the property `ClassIds` avoids) and pads
  non-implementers.
- Interval numbering over the interface DAG: a DAG has none (why the display cannot
  answer the question).
- `rt_class_implements` runtime helper: a call per cast, and no route to interface
  methods.
- Refusing multiple `implements`: `Fifo implements PutImp#(T), GetImp#(T)` is why the
  feature exists, and the bitmap makes it free.

## Fork capture boxes

Interface handles and fork capture boxes compose with no work: an interface handle is an
ordinary class handle at run time, and a capture box is a synthetic one-field class whose
field type is the captured variable's declared type. Nothing in `lower_fork`/
`box_class_type` consults a slang type; nothing in the interface path consults storage
class. Pinned by `interface class: a fork child dispatches through a captured handle`
(`tests/class_test.cpp`), including a detached child outliving its spawner.

## Verification

- iverilog 13 cannot parse interface classes. Verilator 5.050 covers the basic subset
  (dispatch, multiple `implements`, parameterized, partial `virtual class`) but gets two
  LRM-explicit cases wrong: an implementation inherited from a base (8.26.2) is rejected
  as missing, and `$cast` between interface handles (8.26.5) compiles to a guaranteed
  failure and a null dereference. Strategy: score the supported subset against
  Verilator, pin everything else to the LRM clause quoted in the test comment (so a
  Verilator change cannot silently reclassify a pinned case); every refusal message is
  clotho-specific.
- Suite: the `// -- Interface classes (LRM 8.26) --` section of `tests/class_test.cpp`
  plus one `tests/gc_test.cpp` case (70 interfaces exercises the second bitmap word).
- **Not yet:** slang's own legality corner cases
  (`ClassTests.cpp:1230-1645`) as `fails()` cases where messages differ; upstream
  reports for slang's `DynamicCastConst` and Verilator's two violations.
