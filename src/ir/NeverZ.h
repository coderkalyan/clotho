// Which variables can hold z, as part of their types.

#pragma once

#include "ir/Analysis.h"
#include "ir/Module.h"

namespace clotho::ir {

// Gives every signal, every formal, local and result of a subroutine, and every class property
// the type that says which of its `logic` parts can hold z: Logic where one can and LogicNeverZ
// where it cannot.
// The members of an unpacked struct get an answer each, so two variables of one struct type can
// end up with different variants of it. The elements of an array or container share an answer, and
// so does a property in all objects of its class and the classes derived from it. Layout and
// calls follow the type, so this is the only place that decides.
//
// Storage that code reaches by address without knowing which it is gets one answer: aggregates
// copied whole into each other, an actual and the output, inout, ref or aggregate formal it is
// passed to, and what is the same declaration in several instances. What this pass cannot
// follow can hold z: the keys of associative arrays, and the formals of virtual methods and of
// DPI imports and exports.
//
// Without `elide` every signal gets Logic. The result does not depend on how the module was
// marked before, so one module can be compiled for several configurations.
void mark_never_z(Module& m, const DesignFacts& facts, bool elide);

} // namespace clotho::ir
