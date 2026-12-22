// Which variables can hold z, as part of their types.

#pragma once

#include "ir/Analysis.h"
#include "ir/Module.h"

namespace clotho::ir {

// Gives every signal of a plain `logic` type, or a fixed array of them, the type that says
// whether it can hold z: Logic where it can and LogicNeverZ where it cannot. Layout follows
// the type, so this is the only place that decides.
//
// Arrays copied whole into each other, in either direction and through any number of copies,
// get one answer, so that a copy is always a copy of bytes. An array copied to or from
// storage that is not such a signal can hold z, because that storage always has room for it.
//
// Without `elide` every signal gets Logic. The result does not depend on how the module was
// marked before, so one module can be compiled for several configurations.
void mark_never_z(Module& m, const DesignFacts& facts, bool elide);

} // namespace clotho::ir
