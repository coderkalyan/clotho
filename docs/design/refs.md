# `ref` arguments

A `ref` argument (LRM 13.5.2) makes the formal an alias of the actual.
There is no copy in or copy out: a write through the formal is a write to the
caller's variable, immediately, and a task blocked across a `#delay` sees writes
the caller makes in the meantime. The only way to implement that is to pass a
pointer to the actual's storage. This document explains what makes that pointer
hard to get right and how Clotho does it. It builds on the storage and place
model in `data-model.md`.

## The problem: storage that moves

Most places never move. A module signal, a local variable, a struct member in
either of those, or a class object's field all stay at one address for as long
as a `ref` to them can exist. A pointer to them is simply correct.

Container elements are different. `q[3]` lives in a queue's heap buffer, and a
`push_back` can reallocate that buffer, an `insert` can shift the element to a
new slot, and a `delete` can free it. If a task takes `ref int x` bound to
`q[3]`, blocks, and the caller pushes onto `q` in the meantime, the pointer the
task holds may now point at a different element or freed memory. The LRM does not
say what happens then. Silently reading or writing through that pointer is the
one outcome Clotho must not allow, so every access through a `ref` that could be
affected checks first.

## A ref is a pointer and a witness chain

Every container carries an *epoch*: a counter that advances whenever the
container changes how indices map to addresses. A `ref` formal is passed as two
pointers:

- the address of the place's storage, and
- a *witness chain*: null when the place cannot move, otherwise the address of a
  small array of `(address of the container's epoch, epoch value when the ref
  was formed)` pairs, one per container level, outermost first.

Before each access through the formal, the callee checks the chain. A null
chain, which is nearly every `ref` in practice, costs one compare and a branch
that is never taken. Otherwise the outermost pair is compared inline, and only
a mismatch or a deeper level calls into the runtime, which walks the chain
outermost first and stops at the first container that changed.

The caller decides which case applies by walking the select chain of the actual:
a place inside a container's heap buffer gets a chain, built in the caller's own
frame, and anything else passes null.

**Why the epoch cannot be found from the pointer.** For `ref int x` bound to
`q[0]`, the pointer is into the queue's heap buffer, one indirection past the
queue's handle, in a different allocation at no fixed offset. Nothing about the
pointer says where `q` is. The witness has to travel separately, outside the
memory that can move.

**Why a chain and not one witness.** In `a[k][i]`, where `a` is an associative
array of queues, the inner queue's epoch lives inside `a`'s entry for `k`, and
`a.delete(k)` frees that entry. So the check has to confirm that the outer
container still holds the inner one before it reads the inner epoch, which is
why it goes outermost first and stops at the first mismatch. An earlier design
kept a single witness, and a two-level place could overwrite the outer witness
with the inner one, so a restructuring of the outer container went unnoticed
while the check read freed memory.

**Why the chain's shape never depends on the caller.** A function is compiled
once and called from many places, through virtual dispatch too, so its
signature cannot vary with how deeply nested each caller's actual is. An
earlier design that added one parameter pair per nesting level changed a
function's signature for every caller as soon as one caller nested deeper. The
chain is always one pointer, and its length is the caller's business.

## When an epoch advances

An epoch advances on every operation that can change which address an index
refers to, not only on reallocation: for a queue that includes `push_back`, `pop_*`,
`insert`, `delete` and whole-queue assignment; for an associative array, the
operations that add or remove entries. `sort`, `reverse` and `shuffle` move elements
inside the buffer, so a reference then names the element that came to its position,
and only the epochs of containers inside the moved elements advance. Writing an
existing element does not advance it. A `push_back` that happens not to
reallocate still does, because it changes what `q[$]` means, and a counter that
always advances is cheaper and simpler than working out whether anything
actually moved. The epoch lives in the container's own handle, so assigning one
container to another advances the destination's epoch instead of copying the
source's.

## What a stale access does

A stale access is a located fatal error naming the formal, the container and
both epoch values. `--loose-stale-ref` turns it into a warning, printed once per
site, for a design that relies on reading or writing through a stale reference.
Epochs only advance, so an epoch *behind* the expected value can only come from
a compiler bug, and that is fatal even with the flag.

Both names in the message are recovered without help from the caller. The
callee knows its own formal and where the access is. The container's name comes
from a table, registered once before the run, that maps each container signal's
epoch address to its declared name; the failing witness already holds that
address. A container with no fixed address, such as one inside a class object
or another container, is described rather than named.

## Both sides must agree on the slot's shape

The compiler normally chooses each signal's slot layout from analysis, for
example dropping the z word of a 4-state signal that can never be z. A `ref`
breaks that: the callee is compiled once, without knowing which signal it will
alias. So any actual passed by pointer (`ref`, `output`, `inout`) uses the
layout its *type* implies, and the formal assumes the same. The cost is that a
4-state signal passed by `ref` keeps its z word even where analysis could have
dropped it, and its ordinary readers pay for the wider slot.

Getting this wrong corrupts memory quietly. One bug had a formal assume the wide
layout while the actual used the narrow one, so a write ran past the element
into the next signal. It only showed with two activations running at once. The
first fix moved ref actuals onto a different array layout, which then disagreed
with ordinary arrays of the same type and crashed whole-array copies between
them. The rule that settled it: canonicalize the element's slot shape by type,
and leave the array layout alone.

## `ref` and the garbage collector

When a place reached through a `ref` can hold a class handle, a store through it
has to tell the collector which object now holds the new reference. The callee
cannot know statically whether it aliases a module signal, a frame, an object or
a container element, so it passes the aliased address and the witness chain to
the runtime at the store, which finds the owner from them.
