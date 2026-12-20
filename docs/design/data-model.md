# Data model

SystemVerilog values nest freely: a queue of structs holding strings, an
associative array keyed by a struct whose values are queues. Clotho handles all
of them with three pieces of shared machinery, described here:

- a classification of every type into one of four *storage classes*, which is
  all the rest of the compiler looks at;
- *places*, a single way to address any location inside any value;
- one *element descriptor* that tells containers how to create, destroy, copy
  and move whatever they hold.

Copying and passing values follow from these. How `ref` arguments work on top of
them is in `refs.md`.

## Four storage classes

Every type maps onto exactly one of four storage classes, and the rest of the
compiler asks only which class a type is in, never which SystemVerilog type it
is. The mapping is one function, total over the IR's type kinds
(`src/ir/TypeModel.h`).

- **Plane**: a fixed-width value held directly in its slot. Packed vectors are
  planes, and so is every *packed* aggregate (packed struct, packed union,
  tagged union): it is one flat bit vector, and a member is a part-select, not
  a field access. A class handle and an event handle are planes too, 64-bit
  words that happen to have reference semantics: copying one copies the
  pointer, and `==` is identity.
- **Managed**: a value that owns heap memory, which its slot holds through a
  small handle. Strings, queues, dynamic arrays and associative arrays are
  managed. Copying one is a deep copy; destroying one frees what it owns.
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

Addressing is resolved in one place for every base and path; the type-specific
accessors are thin wrappers over it, so each kind of base and each path step is handled
once.

Every base resolves to an address as soon as it is selected, with one exception:
an associative-array select. Reading `a[k]` must not create an entry (LRM 7.8.6),
writing it must, so the address depends on whether the access is a read or a
write. The select records the key and the direction travels down the select
chain, so `a[k][i]` where the value is a queue looks the entry up without
creating it when read and creates it when written, at any nesting depth.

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
`output` deep-copies back, `inout` does both, and `ref` passes a pointer to the
actual's storage. Nets are different: a net's value is resolved from all its
drivers bit by bit, so a net is always a plane.

Where one side of a copy is laid out differently from the other, the copy
adapts by type. An unpacked array has two layouts: a flat array of element
slots, which lets the compiler drop the z plane of a signal that can never be
z, and the nested record used whenever structs or containers are involved. A
whole-array copy between the two compares the element slots: identical slots
copy with one `memcpy`, slots that differ only in the z word copy word by word,
and a narrow slot meeting a full one converts element by element.

## Lifetimes

- **Module signals** exist for the whole run and never move.
- **Frame slots** are initialized when an activation starts and released on
  every way out of it, including an abort (`processes.md`).
- **Heap buffers and associative-array entries** belong to their container,
  which frees them. A `ref` into one is guarded, because the container can move
  or free it while the ref is live (`refs.md`).
- **Class objects** are reclaimed by the garbage collector
  (`garbage-collection.md`).
