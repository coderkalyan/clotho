#pragma once

// Emission-time peepholes and width-cutoff specializations extracted from the
// LLVM IR emitters so emission stays straight-line and reviewable.

#include <cstdint>

#include <llvm/IR/Value.h>

#include "ir/llvm/LlvmBuilder.h"

namespace clotho::ir::backend::peepholes {

// -- Width-cutoff specializations (approved keepers) --

// Streaming byte reversal: pads odd byte counts to a 16-bit multiple for llvm.bswap.
// Needed for compile time and code size: avoids O(W^2) shift-or chains (~40x faster at 4096b).
llvm::Value* byte_reverse(LlvmBuilder& b, llvm::Value* v, uint32_t width);

// Streaming block reversal: whole blocks by identity, bitreverse, byte_reverse, a reversal and
// fixup for 16 or more blocks of 2 to 4 bits, or a term per block; then a short top block.
// Needed for compile time and code size: bitreverse/bswap avoid O(W^2) chains (~1100x faster at 4096b).
llvm::Value* reverse_blocks(LlvmBuilder& b, llvm::Value* v, uint32_t width, uint32_t slice);

// Replication: count==1 identity, pw==1 sext, pw<=64 repeating-1s mul, else doubling shift-or.
// Needed for compile time and code size: avoids O(count*W) serial chains (~1500x faster at 4096b).
llvm::Value* replicate(LlvmBuilder& b, llvm::Value* v, uint32_t pw, uint32_t count);

} // namespace clotho::ir::backend::peepholes
