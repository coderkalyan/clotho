
#pragma once

#include <cstddef>
#include <span>
#include <string_view>

#include <llvm/IR/Module.h>

#include "ir/Codegen.h"

namespace clotho::ir {

// The name of the LLVM type of an element descriptor (rt_elem_ops).
inline constexpr std::string_view kElemOpsTypeName = "clotho.elemops";

// Empty when CLOTHO_RT_BITCODE is off or clang could not build the image.
std::span<const unsigned char> runtime_bitcode_image();

inline bool runtime_bitcode_available() {
    return !runtime_bitcode_image().empty();
}

// The runtime functions the image calls, which a module it is linked into then refers to.
std::span<const RuntimeSymbol> runtime_bitcode_callees();

// Only calls not marked cold (may run more than once) are linked or specialized.
bool link_runtime_bitcode(llvm::Module& m);

} // namespace clotho::ir
