#pragma once

// Emission-time peepholes, constant short-circuits, LLVM-duplicate folds,
// non-obvious bit-trick lowerings, and width-cutoff specializations extracted
// from the LLVM IR emitters so emission stays straight-line and reviewable.
//
// Phase 1 invariant: every helper here emits the exact same LLVM IR (including
// block names, insertion order, flags, and metadata) as the inline code it
// replaced.

#include <cstdint>

#include <llvm/ADT/APInt.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Value.h>

namespace clotho::ir::backend::peepholes {

// Result of classifying a runtime value against compile-time constant 0.
enum class ConstZeroBranch {
    Dynamic,
    Zero,
    NonZero,
};

// -- Constant predicates & LLVM-duplicate constant-branch elisions --

bool            is_const_zero(const llvm::Value* v);
ConstZeroBranch classify_zero_branch(const llvm::Value* v);

// Constant shift shortcut for poison-free saturating shift (|s| >= W yields 0).
// Returns nullptr when `s` is not a ConstantInt.
llvm::Value* align_shl_const(llvm::IRBuilder<>& b, llvm::Value* v, const llvm::Value* s, uint32_t width);

// Constant-folded sanitizer check predicate (true when check is statically dead).
// Load-bearing for dead-global elision: without this, @clotho.null.site.* globals
// (hidden linkage) survive both baseline and O3 optimization pipelines.
bool check_is_statically_false(const llvm::Value* bad);

// Constant-value guard short-circuit used by Guarded::require.
bool guard_is_const_zero(const llvm::Value* ok);

// Assoc-array key validity classification from `any_unknown(key)`:
//   Zero    -> statically valid (caller uses nullptr)
//   NonZero -> statically invalid (caller uses i1 false)
//   Dynamic -> caller emits CreateNot(ux)
ConstZeroBranch classify_assoc_key_unknown(const llvm::Value* ux);

// Aggregate assoc key validity: true when folded to a constant (every leaf 2-state).
bool agg_key_is_statically_valid(const llvm::Value* valid);

// Window / partial-store emission shortcuts.
bool store_bits_is_full(uint32_t shift, uint32_t n, uint32_t width);
bool block_commit_is_whole(bool dynamic, const llvm::APInt& mask);
bool array_init_needs_z_store(const llvm::APInt& zbits);

// -- Non-obvious bit-trick lowerings & width-cutoff specializations --

// 4-state bitwise NOT: `llvm.fshl(~mm, ~mm, w)` swaps must/may halves inside i(2w).
llvm::Value* bnot_swap_4s(llvm::IRBuilder<>& b, llvm::Value* mm, uint32_t width);

// Streaming byte reversal: pads odd byte counts to a 16-bit multiple for llvm.bswap.
llvm::Value* byte_reverse(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t width);

// Streaming block reversal: slice>=w identity, slice==1 bitreverse, byte_reverse, else loop.
llvm::Value* reverse_blocks(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t width, uint32_t slice);

// Replication: count==1 identity, pw==1 sext, pw<=64 repeating-1s mul, else doubling shift-or.
llvm::Value* replicate(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t pw, uint32_t count);

} // namespace clotho::ir::backend::peepholes
