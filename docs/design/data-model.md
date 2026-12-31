# Data model

SystemVerilog values nest freely: a queue of structs holding strings, an
associative array keyed by a struct whose values are queues. Clotho handles all
of them with three pieces of shared machinery, described here:

- a classification of every type into one of five *storage classes*, which is
  all the rest of the compiler looks at;
- *places*, a single way to address any location inside any value;
- one *element descriptor* that tells containers how to create, destroy, copy
  and move whatever they hold.

Copying and passing values follow from these. How `ref` arguments work on top of
them is in `refs.md`.

## Five storage classes

Every type maps onto exactly one of five storage classes, and the rest of the
compiler asks only which class a type is in, never which SystemVerilog type it
is. The mapping is one function, total over the IR's type kinds
(`src/ir/TypeModel.h`).

- **Plane**: a fixed-width value held directly in its slot. Packed vectors are
  planes, and so is every *packed* aggregate (packed struct, packed union,
  tagged union): it is one flat bit vector, and a member is a part-select, not
  a field access. A class handle and an event handle are planes too, 64-bit
  words that happen to have reference semantics: copying one copies the
  pointer, and `==` is identity.
- **String**: a `string`, which owns its characters through a small handle.
  Copying one is a deep copy; destroying one frees what it owns.
- **Container**: a queue, dynamic array or associative array, which owns its
  elements through a small handle. It is stored and copied like a string, and is
  a separate class because an operation on one also needs its element type, and
  for a queue its bound. Strings and containers are together called *managed*
  values.
- **Aggregate**: an unpacked struct or unpacked array, laid out as a nested
  record of its members' slots. A class object's body is also an aggregate,
  reached only through a handle.
- **Void**: no storage.

Nesting composes. A managed value inside an aggregate, or a managed element
inside a managed container, is handled by the same machinery at any depth.

Two properties that are easy to conflate are kept apart. A type is *trivially
copyable* when a copy can be one `memcpy`: no managed value anywhere inside it.
It is *trivially relocatable* when a *move* can be one `memcpy`: nothing inside
it points at itself. Every Clotho value is relocatable, managed ones included,
since a string handle can move to a new address and still own the same heap
buffer. That is what lets a queue of strings grow, insert and delete by shifting
its elements with `memcpy` instead of copying and freeing each string.

**Strings** are stored inline when short. A `string` slot is 32 bytes and holds
up to 30 characters itself; a longer string lives in a heap buffer the slot
points to. An all-zero slot is the empty string, so fresh storage needs no
setup.

## Places: addressing anything

An lvalue is a *place*: a base plus a path. The base is the outermost storage
the place starts from, and determines its lifetime and whether it can move:

| Base | Lifetime | Can move |
|---|---|---|
| a module signal | the whole run | no |
| a frame slot (local or argument) | one activation | no |
| a `ref` argument | the caller's activation | as the actual can |
| a class object's body | until collected | no |
| a dynamic-array or queue element | until the container changes shape | yes |
| an associative-array entry | until the array changes shape | yes |

The path is a sequence of steps: a struct field, an array element, an
associative-array key, a bit or part select, a fixed-array slice. Any step can
follow any base, so `q[i].f.g` is an ordinary aggregate path that starts at a
heap pointer.

A select evaluates its index and nothing else: the select instructions are the path.
The operation that uses the place walks the path to an address when it runs
(`BodyEmitter::place`, `src/ir/llvm/Places.cpp`), and does not keep the address. So
`q[0] += f()` stores to element 0 wherever `f` moved the elements. An index is
evaluated once (LRM 11.4.1), so a key held in a variable's own storage (a string, an
aggregate or a container) is copied to a temporary at the select.

The operation says what the walk may do to an associative-array entry that does not
exist, or to element `[$+1]` of a queue (LRM 7.10.1), for every such step on the path:

| Access | Absent entry | Queue element `[$+1]` | Used by |
|---|---|---|---|
| `Read` | the array's default, nothing allocated (LRM 7.8.6) | the element default, nothing appended | loads, queries |
| `Create` | allocated (LRM 7.8.7) | appended | stores, methods that change a container |
| `Reference` | allocated | nothing appended: passing a reference is not a write | `ref` actuals |
| `Existing` | nothing happens, nothing allocated | nothing appended | `delete` |
| `Probe` | valid, nothing allocated | valid, nothing appended | `randomize`, to ask whether a store would take effect |

So every kind of write appends through the same step. A system task that writes its result
through a temporary appends only if there is a result, and a memory load, which writes its
target in place, takes an appended element back if it stored nothing.

A call that may have nothing to write creates no entry when it writes nothing. `$cast`
stores only a valid result, and `$sscanf`, `$fscanf`, `$value$plusargs`, `$fgets` and
`$fread` write a temporary, which is assigned to the target only if there is a result.

A `ref` argument is the one holder of an address past an operation. It checks that
the container has not changed shape since it was bound.

## Structs, arrays and unions

An unpacked struct or array is stored as a nested record that mirrors its type:
one field per struct member, one array per unpacked dimension (dimensions are
not flattened), one slot per leaf. A member access is a field offset, so a path
of struct members only is an address known at compile time, and crossing an
array index makes it a run-time one. Splitting a struct into one signal per
member was rejected: an array of structs indexed at run time could not choose
which signal to use.

Whole-value operations follow the leaves. Copying an aggregate with no managed
value inside is one `memcpy`; otherwise it copies leaf by leaf so that strings
and containers are deep-copied. Equality compares leaf by leaf, with x
propagating as for any comparison. A whole aggregate connected through a module
port is a continuous copy. A copy wakes the readers of the destination once, and
only when a value changed, so a chain of copies settles and a feedback loop
through one converges. A container inside counts as changed without a comparison.

**Nonblocking writes** to an aggregate depend on whether the target leaf's
address is known at compile time. Such a leaf gets its own staging slot, as a
scalar signal does. A leaf behind a run-time index instead stages a record
(destination address, shape of the leaf, value, and a mask for a partial write
such as `s.f[3:0] <= v`), and the NBA region replays the records in the order
they were made, so the later write wins. The shape is the leaf's width and
whether it has x and z: one replay loop serves every leaf type, and compares the
old value with the new one, not the bytes between and after its bits. A replay
wakes the readers of the aggregate only if a record changed something. One
aggregate may use both paths.

**Waiting** on an aggregate is whole-value: any change wakes `@(s)`. An edge on
a member, `@(posedge s.f)`, watches a net synthesized and continuously assigned
from the member, which costs one delta cycle, as a hand-written `assign` would.

**Tagged unions** (LRM 7.3.2), packed or unpacked, are one flat value with the
tag in the high bits and the payload in the low bits. To the rest of the
compiler a tagged union is just a packed union, so storage, nonblocking writes,
change detection, waveform dumping and equality come for free. The bits a
narrower member leaves unused are x (0 in a 2-state union), matching slang's
constant evaluation so that a value built at run time and the same value folded
at compile time have identical bits. The tag changes only through a whole-value
`tagged M(v)` expression. Every read or write of a member checks the current
tag first (LRM 11.9) and is a located fatal error on a mismatch; a tag with x
bits matches no member. Pattern matching (`case ... matches`, `if (... matches
...)`, LRM 12.6) lowers each pattern to a condition plus its variable bindings,
so `unique` and `priority` checks work exactly as for a plain `case`. The one
place that needs to know a union is tagged is `%p`, which prints only the active
member and so has to read the tag at run time.

## One description of an element's lifecycle

A container needs to know how to initialize, destroy, copy and move its
elements, whatever they are. Clotho describes every element type with one
descriptor (`rt_elem_ops` in `src/runtime/Runtime.h`): its kind, its size, a
power-on image to initialize from, and, for an aggregate, the list of managed
leaves inside it with their offsets, each with its own descriptor. Every
container operation takes one descriptor, so a queue of structs of strings
needs no code of its own: the queue moves the structs, and the descriptor tells
it which bytes inside each one are strings to copy or free.

Because every container takes the same descriptor, a new element type needs only
its descriptor, and every container operation (including whole-container
nonblocking assignment, which needs "move") works for it.

## Associative-array keys

An associative array stores entries sorted by key, so every key is encoded as a
byte string whose plain byte order is the order the LRM requires. Fixed-width
integral keys are stored big-endian, with the sign bit flipped for signed types
so that negative values sort first. A bare `string` key is its characters. A
struct key concatenates its members' encodings in declaration order, and a
string inside a struct is length-prefixed so that two adjacent strings cannot
run into each other and two different keys can never encode the same bytes.
That changes the order between such keys, which the LRM allows: a struct has no
relational operator, and LRM 7.8.5 then leaves the order of its entries to the
implementation.

## Passing values

How a value crosses a subroutine call follows from its storage class, rather
than from a table of every type. `input` deep-copies into the callee's frame,
`output` moves back out of it, `inout` does both, and `ref` passes a pointer to
the actual's storage. An aggregate always travels as a pointer, and the callee
makes its own copy on entry. A task writes `output` aggregates back when it
returns, not when it is called (LRM 13.5.1). A result is moved too when nothing
reads the returned value again, and copied otherwise. An aggregate result is
returned into a temporary in the caller and then copied to the target, so a
target that is also an argument of the call is not overwritten while the call
still reads it. Nets are different: a net's value is resolved from all its
drivers bit by bit, so a net is always a plane.

Every unpacked array is stored nested, but a 4-state element slot or struct member
comes in two shapes: one that can never be z has no z plane. Each member of each
struct variable has its own answer, and the elements of an array or container share
one. A class property has one answer for all objects, including those of derived
classes. The keys of associative arrays always keep the z plane.
Aggregates and containers that are copied whole into each other all have the same
shape, so such a copy never converts.

## Lifetimes

- **Module signals** exist for the whole run and never move.
- **Frame slots** are initialized when an activation starts and released on
  every way out of it, including an abort (`processes.md`).
- **Heap buffers and associative-array entries** belong to their container,
  which frees them. A `ref` into one is guarded, because the container can move
  or free it while the ref is live (`refs.md`).
- **Class objects** are reclaimed by the garbage collector
  (`garbage-collection.md`).
