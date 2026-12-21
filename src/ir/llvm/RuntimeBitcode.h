
#pragma once

#include <cstddef>
#include <span>

#include <llvm/IR/Module.h>

namespace clotho::ir {

// Empty when CLOTHO_RT_BITCODE is off or clang could not build the image.
std::span<const unsigned char> runtime_bitcode_image();

inline bool runtime_bitcode_available() {
    return !runtime_bitcode_image().empty();
}

// Only calls not marked cold (may run more than once) are linked or specialized.
bool link_runtime_bitcode(llvm::Module& m);

} // namespace clotho::ir
