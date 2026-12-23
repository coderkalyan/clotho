// Which variables can hold z, as part of their types.

#pragma once

#include "ir/Analysis.h"
#include "ir/Module.h"

namespace clotho::ir {

// Gives every signal, and every formal, local and result of a subroutine, of a plain `logic`
// type or a fixed array of them the type that says whether it can hold z: Logic where it can
// and LogicNeverZ where it cannot. Layout and calls follow the type, so this is the only place
// that decides.
//
// Storage that code reaches by address without knowing which it is gets one answer: arrays
// copied whole into each other, an actual and the output, inout, ref or array formal it is
// passed to, and what is the same declaration in several instances. What this pass cannot
// follow can hold z: unpacked structs, containers and class properties, and the formals of
// virtual methods and of DPI imports and exports.
//
// Without `elide` every signal gets Logic. The result does not depend on how the module was
// marked before, so one module can be compiled for several configurations.
void mark_never_z(Module& m, const DesignFacts& facts, bool elide);

} // namespace clotho::ir
