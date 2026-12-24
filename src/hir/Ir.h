#pragma once

// HIR: the instructions that say what the source means. Lowering builds them
// (hir/Builder.h), one body at a time, and Builder::finish() converts the body to MIR
// (ir/Ir.h). HIR has its own opcode type, hir::Inst::Tag; an ir::Inst::Tag is not one, nor
// the reverse. Everything else a body holds, from Index to the payload records, is ir's.

#include <algorithm>
#include <type_traits>

#include "ir/Ir.h"

namespace clotho::hir {

// What the columns of an opcode row name.
namespace fx = ir::fx;
namespace ty = ir::ty;

#define CLOTHO_OWN_OPCODES "hir/HirOpcodes.def"
#include "ir/OpcodeSet.inc"
#undef CLOTHO_OWN_OPCODES

#define OPCODE(tag, ...)                                                                    \
    static_assert(static_cast<int>(Inst::Tag::tag) == static_cast<int>(ir::Inst::Tag::tag), \
                  "a shared opcode has one number in both IRs");
#include "ir/Opcodes.def"
#undef OPCODE

} // namespace clotho::hir
