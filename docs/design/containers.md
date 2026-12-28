# Containers

SystemVerilog has three containers whose size changes at run time: dynamic arrays
(LRM 7.5), queues (7.10) and associative arrays (7.8). All three are values: an
assignment or a by-value argument copies the whole container and every element in
it. This document describes how Clotho lays them out, how elements of any type
live inside them, how associative-array keys work, and how the built-in array
methods are compiled. It builds on `data-model.md`: a container is a *managed*
value, and every container uses the same element descriptor.

## Three layouts

Each container is a small handle stored in its variable's slot, owning a buffer on
the C heap. A handle powers on as all zeros, which is the empty container.

- **Dynamic array**: `{data, len}`. It is always exactly the size `new[n]` gave
  it, so there is no separate capacity. The length sits in the handle, so `size()`
  and a `foreach` bound are a load, not a call.
- **Queue**: a growable ring buffer, `{base, head, len, cap}`. Pushing and popping
  at either end is amortized constant time, and because the storage is one
  contiguous ring, `q[i]` compiles to inline arithmetic: slot `head + i`, less
  `cap` once it reaches `cap`, times the element size. One conditional subtract
  replaces a 64-bit remainder. A segmented structure like `std::deque` would make every index and
  every `foreach` step a runtime call.
- **Associative array**: `{impl}`, with every operation a runtime call. Entries
  live in a hash map keyed by the key's byte encoding (below), which makes `a[k]`
  constant time. Ordered traversal (`first`, `next`, `foreach`) uses a sorted
  index of entry positions that is built lazily on the first traversal and then
  patched in place by each insert and delete, so filling an array and then walking
  it sorts once and draining it does not re-sort. A tree map (`std::map`) was
  rejected for its one heap node per entry, and a sorted flat map for its
  linear-time insert, which makes filling a scoreboard entry by entry quadratic.

Each handle also carries the *epoch* that `ref` arguments use to detect that the
container changed under them (`refs.md`).

## Elements of any type

A container never interprets its elements itself. It takes the element
descriptor from `data-model.md`, which says how big an element is and how to
create, destroy, copy and move one. So a queue of structs holding strings, a
dynamic array of queues or a queue of class handles needs no code of its own.
The descriptor lists the managed leaves of an aggregate element in offset order,
and the runtime copies the plain bytes between them directly, so that order is
part of the runtime's contract.

An element of any container is a step of a place's path: the operation that uses
`q[i].f.g` or `a[k].f` finds the element when it runs (`data-model.md`, "Places").

Popping an element *moves* it into the caller's storage, which then owns any heap
memory the element holds. The pop site releases what it held before, and every
way out of the body releases the last one.

## Passing containers to subroutines

A container argument is a deep copy. An `input` is copied into the callee's
frame. An `output` or `inout` passes a temporary in the caller, of the formal's
type but with no bound on a queue, and the caller assigns the temporary to the
actual after the call, like an argument of any other type. The write is then an
ordinary store, made to whatever the actual names at the return, with the usual
change notification.

Each step moves the container rather than copying it where nothing reads the
source again: an `inout` from the temporary into the frame, the formal back to
the temporary at return, and the temporary to the actual. A step copies instead
where a queue bound could cut elements off, which for a `ref` destination is
known only to the run. A moved container keeps its spare capacity.

## Associative-array keys

Every key is encoded as a byte string such that equal keys give equal bytes and
plain unsigned byte order is the traversal order the LRM requires. The map itself is
then the same for every key type: it hashes, compares and orders byte strings,
and never needs to know what a key is.

- **Integral keys** are big-endian, with the sign bit flipped for a signed type so
  negative values sort first.
- **A `string` key** is its characters, so traversal is lexicographic (7.8.2).
- **A class or event handle** is encoded as the object's identity number, not its
  address. Handles then order by the order their objects were first numbered,
  the same in every run, and the key stays valid however the collector treats
  the object.
- **A wildcard index** (`[*]`) is a 64-bit unsigned value, so `8'd5` and `32'd5`
  are the same key (7.8.1). An index wider than 64 bits is truncated, a
  deliberate deviation.
- **Structs, unpacked arrays and containers as keys** are encoded leaf by leaf in
  declaration order, never as a copy of the storage image: padding bytes are
  never written, so two equal structs could differ byte for byte, and a member's
  signedness would be lost. Any part whose length varies (a string, a queue, a
  dynamic array) gets a length prefix, since without one `'{"ab", "c"}` and
  `'{"a", "bc"}` would encode the same. A nested associative array is encoded as
  its entries in sorted key order, so equal maps give equal bytes. The resulting
  order between such keys is arbitrary but stable, which LRM 7.8.5 allows for any
  type without a relational operator.

The bytes of an integral or string key are made at the use, and the map is called
with them. Any other key is made and looked up in one runtime call
(`rt_assoc_get_raw` and friends), which takes the address of the key's value and a
constant *key table* for its type: the leaves in order, each with its kind,
offset, width, signedness, number of states and how often it repeats, and a nested
table for what a container holds. One encoder and one decoder in
`src/runtime/AssocKey.cpp` read the tables, so the format is written down once.
The bytes live in one runtime buffer only between encoding and looking up, so no
second key can overwrite them. Only traversal (`first`, `next` and friends writing
the key back to a variable) ever decodes a key.

The collector finds the handles inside a key by a description of its own
(`key_shape` in `src/ir/llvm/GcEmit.cpp`), which has to agree with the format.

**Keys with x or z bits.** An index with an x or z bit is invalid (7.8.6). An
invalid read returns the element's default and creates nothing, an invalid write
is dropped, `exists` returns 0 and `delete` does nothing. One subtlety: slang
converts the index to the array's key type first, and converting a 4-state
value to a 2-state or narrower type turns x into 0. So for an index whose
conversion could lose an x bit, Clotho evaluates the index once before the
conversion and marks the key invalid if the original had one (`docs/LRM_NOTES.md`
note 71).

**The `'{default: v}` value** is part of the array's value, not an entry. It
survives `delete()`, travels with a whole-array copy, and is cleared by a literal
that does not set one. `num`, `exists`, `first` and `next` never see it. A new
entry starts from it (7.8.7), so `a[k][0] = 1` changes one bit of the default.
What `delete()` and a copy do with it the LRM leaves open; the rule is that the
default is part of the value.

## Nonblocking assignment to a whole container

A container or string has no fixed-size value to stage in a shadow slot, so
`q <= r` works by ownership. In the active region the right-hand side is
deep-copied into a staged handle held by a record. In the NBA region the staged
handle is *moved* into the destination: the destination's old contents are
freed and the staged handle is reset to empty. A destination written twice in
one time step keeps the last write and frees the superseded buffer exactly once,
and no buffer ever has two owners. A container change wakes processes waiting on
it, and a string's does if its value changed. A nonblocking
write to a single container *element* is illegal (LRM 6.21), which avoids the
buffer moving between the write and its commit. A variable or element of the
target's type is deep-copied into the staged handle. Anything else (a call result,
a literal, a slice, another kind of container, a stream) is first a temporary,
whose elements move into the staged handle unless the target's queue bound could
cut some off. The record of a timed update is the same record, waiting for its
delay or event (`intra-assignment-timing.md`, "Records that own memory").

## Array methods

The locator methods (`find`, `min`, `unique`, ...) and the reduction methods
(`sum`, `product`, ...) are compiled in the frontend as ordinary loops over the
array, rather than as runtime routines that call back into generated code for
each element. A `with` clause can read the caller's local variables, `this` and
the thread's random state, and Clotho has no closures to hand a separate callback
any of that. As loops, the methods work for every element type, including 4-state
values wider than 64 bits, reals, strings and packed structs, and the clause can
be any expression.

**Sorting** is done by the runtime (`Sort.cpp`). A `with` clause is evaluated once
for each element, in order, by a loop in generated code that stores the results in a
temporary dynamic array of keys; without a clause the elements are the keys. The
runtime then runs no part of the design. It reads the first 64 bits of each key
into a number whose order is the key's own, so most comparisons are between two
integers whatever the key's type, and compares the rest of a string or a wider
integer only when those are equal. Equal keys keep the order of their elements, in
`rsort` too: it turns the comparison around, because reversing an ascending sort
would reverse each group of equal keys. Elements move as whole slots and are never
copied.

**Unknown values in a sort.** Comparing a value with an x or z bit yields x, and a
sort needs a comparison that is consistent. Treating x as false is not: for two
unknowns both `a < b` and `b < a` would be false, and an unknown would compare
equal to every defined value. So Clotho defines an order: any value with an x
or z bit is *unknown*, all unknowns are equal to each other, and they sort before
every defined value in `sort` and after them in `rsort`. That is a strict weak
ordering, which is what a sort requires. Refusing to sort 4-state keys instead
would reject real code: UVM sorts a 64-bit `time` key that is never actually
unknown, and a check on the type alone cannot tell that.

**`shuffle`** uses the calling thread's random-number generator, and the runtime
implements the generator step exactly as generated code does, so a shuffle
consumes the same stream `$urandom` would.

**A fixed-size array receiver** uses the same code. Its declared index range is
carried beside the receiver as a first index and a step, so that reported indices
are in the array's own declared coordinates (`int c[7:3]` reports 7 for its first
element), while the walk itself counts from zero. Reordering a fixed array mirrors
it into a temporary dynamic array, reorders that, and copies it back.

## The queue engine is compiled into the design

Queue operations are written once in C++ (`src/runtime/Queue.cpp`). That file is
also compiled to LLVM bitcode, embedded in Clotho, and linked into each design's
module before optimization, so a queue operation in a hot loop can be inlined
with its element descriptor known: the element size, the element kind and the
call to copy or destroy an element fold to constants. Push and pop always
inline. Insert and delete loop over elements, so each is instead copied once per
element type and kept out of line. A call in a process that runs
once, outside every loop (an `initial` or `final` body), is marked cold and
stays a runtime call, since inlining it would cost compile time for nothing.
Growing the buffer, freeing it and the operations on a whole queue always stay
runtime calls.

Copying and destroying an element is also written once (`src/runtime/Element.h`), as
a loop over the leaves its descriptor lists. The bitcode has these functions too, and
an element type gets its own copy of them with the loop unrolled, so after inlining,
copying a string element is a direct call. For a struct, the descriptor's `copy` and
`destroy` pointers name the copies, and the runtime calls them when it copies a whole
queue, dynamic array or associative array. An element type used only by calls that run
once has no copies, and neither has one with more than 16 leaves: the runtime reads
their descriptors. Types of one layout have one descriptor, so they share copies.

The encoder of struct, unpacked-array and container keys
(`src/runtime/AssocKey.cpp`) is in the same bitcode. Each key table whose type is
used by a call that may run more than once gets its own copy of the encoder, with
the table's constants folded in and the loop over its fields unrolled, and the
table's `encode` pointer names it. All uses of a type share the copy. A nested
container is encoded by the runtime from inside the copy, so a key of nothing else
gets none. The lookup itself, and the decoder, are runtime calls.

Dynamic arrays and strings call the runtime for every operation, and so do
associative arrays apart from that encoder.

## Things that are easy to get wrong

- **Never keep a pointer into an associative array across a change to it.** The
  hash map can rehash, and an erase moves the last entry into the hole.
- **Two arrays of one type can differ in storage.** A plain unpacked-array variable
  drops the z word of its elements when none can be z, so the key table of such a
  variable is not the one of its type.
- **A container argument inside another container** must go through a temporary
  for `output` and `inout`, or a blocked task writes through a moved pointer.

## Designs that were not taken

- **`std::deque` for queues**, `std::map` or a sorted flat map for associative
  arrays: see "Three layouts".
- **Copying a struct's storage image as its key**: padding makes equal values
  unequal, and signedness is lost.
- **A variable-length encoding for wildcard keys** (leading zeros stripped plus a
  length): byte order would no longer be numeric order.
- **Array methods as runtime routines with a generated per-element callback**:
  no way to give the callback the caller's variables.
