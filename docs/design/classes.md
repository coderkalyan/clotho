# Classes and interfaces

This document covers the parts of SystemVerilog that work through handles to
things defined elsewhere: classes and their objects (LRM 8), interface classes
(8.26), and interfaces with their virtual-interface handles (25). They share one
idea in Clotho. A handle is always a single 64-bit word, as in `data-model.md`,
and everything a handle's target needs at run time (its type, its methods, the
interfaces it implements, the instance it lives in) is found through data
reachable from that word. Each feature adds data to that picture rather than new
runtime machinery.

## Objects and handles

A class handle is a 64-bit word holding the object's address, 0 for `null`.
Assignment copies the word, `==` compares it, and passing a handle to a
subroutine is passing a scalar. An object's body is the class's properties laid
out as an aggregate, preceded by one word that points at the class's
*descriptor* (below). Objects are reclaimed by the garbage collector
(`garbage-collection.md`).

**Inheritance is prefix layout.** A derived class's body starts with its base's
properties, in the base's order, followed by its own. A base-typed handle to a
derived object therefore finds every base property at the offset it expects,
and converting a derived handle to a base handle changes nothing. A non-virtual
method call binds statically to the method of the handle's declared type.

Classes are identified by declaration, not by structure: two classes with the
same properties are still different types. A class whose property refers to the
class itself (`class Node; Node next; endclass`) needs no special handling,
because a handle is just a word and needs no layout of the class it refers to.

A method is an ordinary function with `this` as its first argument. A
`static` property (8.9) is a single variable shared by every object, stored with
the design's other state rather than in any object body. It is initialized
before any object exists, by a pass over the whole design that runs every static
initializer, including those of each parameterized-class specialization, which
UVM's factory reaches only through typedefs.

Dereferencing a `null` handle is a located fatal error naming the expression,
not a segmentation fault.

## Virtual methods

Each class has a table of method pointers, and a virtual call loads the callee
from the receiver object's table. Slots are assigned by method *name* within a
class hierarchy, and an override takes its base method's slot. Keying by name is
what lets a `pure virtual` method share a slot with its implementations: slang
represents a pure method as a prototype that is not linked to the methods that
implement it, so there is no override chain to follow. A virtual task's slot holds
the entry point of its coroutine, and a call through it behaves like a direct task
call. An abstract class's unimplemented slot holds a stub with the right
signature that is never executed. `super.f()` and `Class::f()` bind statically.

**Parameterized classes** need nothing of their own: slang produces a separate,
fully substituted class for each specialization, and each is lowered as an
independent class. `obj.param` folds to the specialization's constant.

## Run-time type and `$cast`

The descriptor an object points to holds its class's identity and its method
table. The identity is a *display* (Cohen's encoding): an array giving, for each
depth of the inheritance chain, the ancestor at that depth. "Is this object a
`C`?" becomes one load and one compare, `display[depth(C)] == &C`, where `&C` is
the address of a symbol named by the class's path. Generated code has no class
number, because a number depends on which other classes the design declares: code
that contained one would have to be compiled again after an unrelated class is
added. (Some paths do depend on more than the class. That of a class declared in a
module contains the instance, slang numbers the anonymous types in the arguments of
a specialization, and two classes with one path, from two compilation units, are told
apart by a number in the symbol.) The common alternative, numbering classes so that each class's descendants
form an interval, also needs the whole class forest first. The display is
currently a fixed 16 entries, which limits inheritance depth; that is a gap
tracked in [#54](https://github.com/clotho-sim/clotho/issues/54), not a design
choice.

Of the cases in LRM 8.16, only one needs a run-time test. Casting to an ancestor,
or casting `null` written literally, always succeeds and is a plain assignment.
Casting between two unrelated classes always fails, which single inheritance
lets the compiler decide. Only a downcast checks the object's display.

**A null source succeeds** when it is a handle that happens to be null at run
time. This is a deliberate reading of an ambiguous clause. 8.16 requires "an
object that is assignment compatible", and `null` is not an object; but the
clause's closing sentence forces failure only "when the source and destination
types are not cast compatible", which would be redundant if every null source
failed.

## Copying an object

`new src` makes a shallow copy (8.12): a new object with the same property
values, without running the constructor. A class handle inside is copied as a
handle, while strings and containers inside are deep-copied as values always are.
The copy must have the class of the *object*, not of the handle's declared type,
or a derived object would be sliced down to its base. So every class has a
reserved virtual slot holding a generated copy function for that class. Even a
hierarchy with no virtual methods has one, since `$cast` could later observe a
slice.

## Interface classes

An `interface class` (8.26) is a type with no objects of its own: a set of method
prototypes that a class can promise to implement, possibly several of them
(`class Fifo implements Put, Get`). Implementing an interface inherits nothing, so
it does not change the object's layout, and interfaces can extend each other into
a diamond, so they do not fit the single-inheritance display.

A handle of interface type is still a 64-bit word pointing at an ordinary object.
Each class descriptor points at a list of the interfaces the class implements,
including those inherited through its base classes. An entry has three addresses:

- **The interface's identity**, a symbol named by its path, as for a class.
  `$cast` to an interface type searches the list for it.
- **The identity of its declaration and list of methods.** A class declared in an
  interface has a copy in the type of a virtual interface, and a handle read through one
  refers to an object of the instance's class. A call therefore looks for what the copies
  share. The declaration alone would not do: the parent of an interface class can depend
  on a parameter, so two specializations can have different methods.
- **The method table** of the class for that interface: the bodies in the order of
  the interface's own methods, then those it inherits. LRM 8.26.6.1 says one
  implementation satisfies every same-named prototype, so a name has one entry. A
  call through an interface handle searches the list and loads its callee from the
  table at a constant offset.

The search makes these two operations slower than an ordinary cast or virtual
call, but a class implements few interfaces. In exchange, a descriptor and a call
do not depend on the other interfaces of the design.

Slang leaves some of the work to Clotho here. Its list of implemented interfaces
for a class does not include those implemented by the class's bases, so Clotho
computes the closure itself; trusting the list makes a legal downcast fail. Its
enumeration of an interface's methods skips those inherited from a parent
interface, and it does not check for cycles in `implements`, so the closure walk
keeps a visited set. Slang also warns wrongly that a legal cast between two
interface types "will always fail", and Clotho suppresses exactly those
instances.

## Waiting on a class property

`@(obj.p)`, `wait(obj.count > 0)` and waits through method calls are common in
testbenches (UVM's `uvm_event` is built on them).

Waiting on a module variable (a *signal*) works because the signal is one
variable at a location fixed at compile time. The compiler sees which signals a
`@` or `wait` reads, gives each signal its wait lists, and compiles every store
to that signal to check for an edge and wake them. A class property has no such
single identity: every object has its own copy, objects are created at run time,
and `obj.p` refers to whichever object `obj` holds when the wait runs. There is
no compile-time wait list for it to have.

Clotho gives each property that something waits on a hidden event, stored next
to the property in the object, one per kind of edge actually waited on. Waiting
on the property is waiting on that event (`events.md`), and a store to the
property triggers it when the value changes:

- **A scalar property** compares the old and new value at the store, as a signal
  store does. A `string` compares contents, since its word is only a pointer to
  its buffer.
- **A container property** triggers on every change to the container, whether or
  not its value ends up different (a push followed by a pop changes nothing).
  That is only correct for `wait`, which re-tests its condition on every wake:
  a spurious wake costs a re-test. `@` must not fire without a real change, so an
  `@` over an expression involving a container is compiled as a *sampled* wait
  instead: wake on any related trigger, compare a fresh sample of the expression
  with the one taken when the process last ran, and keep waiting while they are
  equal.
- **A wait through a method call** may read any property of any object the
  method can reach, including through virtual dispatch. Each property read that
  way gets one hidden event shared by every object in the design. LRM 9.4.2
  allows an implementation to re-evaluate the expression when members the method
  does not reference change, so waking more often than necessary is permitted.

A whole-design scan before any class is laid out decides which properties need
an event, so a property nothing waits on gets no extra field and its stores no
extra code. A shallow copy does not copy the hidden events, which would make two
objects share one waiter list.

## Interfaces and virtual interfaces

An `interface` instance is a hierarchy instance whose variables are shared by
every module connected to it. Clotho treats a reference through an interface port
or a modport exactly like a hierarchical reference to the variable inside the
instance, so all connected modules read and write the same storage. A module
port, by contrast, copies a value one way, which would be wrong here. Every
place the compiler turns a symbol into a signal first maps a modport member back
to the interface's own variable; missing one loses sensitivity (`@(posedge
p.clk)` would never wake) or misses a second driver.

A **virtual interface** (25.9) is a 64-bit handle to one interface instance: the
address of a per-instance *context record* holding that instance's storage
address and the other per-instance values generated code needs. The instances one
type of handle can name (definition and parameter values) share one layout, so
`vif.sig` compiles to the same access as a direct reference, with the instance's
base address taken from the handle. What a design connects to an instance is no
part of that type, so the layout has a field for every signal any of them has, and
their signals correspond by name (`Module::vif_members`).
A member can also be a port that the design connects (`inout`, `ref`), which in
that instance is the connected signal and has no storage in the interface's own
state (23.3.3). An access names the member (`Module::vif_slots`), and where some
instance's is connected, each record holds the storage, owner record and port of
its instance's signal (`RecordPart::MemberBind`). Every signal such a member is
has a port of one layout with everything in it, since the one compiled access
reaches any of them.
Slang resolves `vif.sig` against a placeholder copy of the interface body, not a
real instance, so Clotho matches the placeholder to a real instance of the same
definition and parameters, which supplies everything that is the same for every
instance, while the handle supplies which instance.

The rest follows from that:

- Every signal of an interface that a handle can refer to keeps the slot layout
  its type implies, because one compiled access serves every instance (the same
  rule as for `ref` arguments, `refs.md`).
- Waiting on `vif.sig` parks on a waiter list in the instance, shaped like an
  event object so that the event code serves both.
- A nonblocking write through a handle cannot use the usual per-signal staging
  slot: two handles referring to two instances of one definition would share it.
  Such a write records the target instance when it executes, which is also what
  LRM 10.4.2 requires (the target is evaluated when the statement runs, so
  reassigning the handle afterwards moves nothing).
- A subroutine of the interface called through a handle is the instance's own, the
  one a call by instance name runs, and the handle is the record it is passed. So
  everything in it that belongs to an instance (`%m`, `fork`, `disable`, a
  covergroup, a DPI scope) needs nothing of its own. Every instance of the type
  gets its body of each subroutine that some handle call names. Where the
  instances share their code the call is direct; otherwise the callee is loaded
  from the record.
- An event control over an expression of several members (`@(vif.a & vif.b)`) is
  a sampled wait, not a hidden net: a net would read the handle once, at time 0,
  before the testbench has assigned it.

## Things that are easy to get wrong

- **A class is registered only once its base is complete.** If anything fails
  between registering a class and building its descriptor, the registration is
  undone, or a later reference finds a class with no descriptor.
- **Interface method positions are a second numbering space** beside the ordinary
  method slots, one for each interface. Any whole-design computation keyed on slot numbers must loop over
  both, or it silently skips methods reached through interfaces.
- **Ids and slot numbers are assigned in the order the compiler meets classes,**
  never by iterating a hash table, so that the generated code is deterministic.
- **Name lookup inside a class body** follows the LRM's exception to
  declare-before-use: a method may refer to a member declared later in the class.
  Slang got this wrong, and Clotho carries a patch
  (`patches/slang-class-forward-ref.patch`).

## Designs that were not taken

- **Reference counting for objects**: the collector already manages them.
- **Interval numbering for `$cast`**: needs the whole class forest first, and
  cannot describe the interface diamond at all.
- **Two-word interface handles** (object plus interface table, as in Go): every
  place a handle is a single word (assignment, `==`, arguments, container
  elements, the collector) would need a second case.
- **Design-wide numbers for interfaces and their methods**: a call would be one load
  at a constant offset, but every class's descriptor would have room for every
  interface method of the design, and a new interface would change all of them.
