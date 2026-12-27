#pragma once

// The IR lowering builds (hir/Builder.h), one body at a time. Builder::finish() converts the
// body to MIR (ir/Ir.h), the IR every analysis and the backend read, so no HIR outlives the
// lowering of its body. hir::Inst::Tag and ir::Inst::Tag are distinct types; everything else
// a body holds, from Index to the payload records, is ir's.

#include <algorithm>
#include <type_traits>

#include "ir/Ir.h"

namespace clotho::hir {

// What the columns of an opcode row name.
namespace fx = ir::fx;
namespace ty = ir::ty;

// When the update of an `assign` happens: at once (LRM 10.4.1) or in the NBA region (10.4.2).
enum class When : uint32_t { Now, Nonblocking };

// The record of `make`.
struct MakeInfo {
    // The values of the members in declaration order, or of the elements from the left bound.
    ir::ExtraRun<ir::Index> values;
    ir::Ref                 type;

    static constexpr auto fields = std::tuple{ &MakeInfo::values, &MakeInfo::type };
};

#define CLOTHO_OWN_OPCODES "hir/HirOpcodes.def"
#include "ir/OpcodeSet.inc"
#undef CLOTHO_OWN_OPCODES

#define OPCODE(tag, ...)                                                                    \
    static_assert(static_cast<int>(Inst::Tag::tag) == static_cast<int>(ir::Inst::Tag::tag), \
                  "a shared opcode has one number in both IRs");
#include "ir/Opcodes.def"
#undef OPCODE

} // namespace clotho::hir
