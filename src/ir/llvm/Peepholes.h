#pragma once

// Emission-time peepholes and width-cutoff specializations extracted from the
// LLVM IR emitters so emission stays straight-line and reviewable.

#include <cstdint>

#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Value.h>

namespace clotho::ir::backend::peepholes {

// Constant-folded sanitizer check predicate (true when check is statically dead).
// Load-bearing for dead-global elision: without this, @clotho.null.site.* globals
// (hidden linkage) survive both baseline and O3 optimization pipelines.
bool check_is_statically_false(const llvm::Value* bad);

// -- Width-cutoff specializations (approved keepers) --

// Streaming byte reversal: pads odd byte counts to a 16-bit multiple for llvm.bswap.
// Needed for compile time and code size: avoids O(W^2) shift-or chains (~40x faster at 4096b).
llvm::Value* byte_reverse(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t width);

// Streaming block reversal: slice>=w identity, slice==1 bitreverse, byte_reverse, else loop.
// Needed for compile time and code size: bitreverse/bswap avoid O(W^2) chains (~1100x faster at 4096b).
llvm::Value* reverse_blocks(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t width, uint32_t slice);

// Replication: count==1 identity, pw==1 sext, pw<=64 repeating-1s mul, else doubling shift-or.
// Needed for compile time and code size: avoids O(count*W) serial chains (~1500x faster at 4096b).
llvm::Value* replicate(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t pw, uint32_t count);

} // namespace clotho::ir::backend::peepholes
