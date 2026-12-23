// A subroutine's frame locals and `ref` arguments.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Value.h>

#include "ir/InternPool.h"

namespace clotho::ir::backend {

// Local index equals GEP field index (Local-handle order). No wait-queue or NBA machinery.
struct FrameSlot {
    llvm::StructType* slot_ty    = nullptr;
    uint32_t          width      = 0;
    bool              four_state = false;
    bool              has_z      = false;
    bool is_string = false;
    // slot_ty is null and width unused for aggregate locals.
    bool        is_agg     = false;
    llvm::Type* storage_ty = nullptr;
    Ref ir_type = Ref::Invalid;
    bool is_dynarr = false;
    bool is_queue  = false;
    bool is_assoc  = false;
    Ref  handle_type = Ref::Invalid;
    // No real frame storage; dead field kept so Local index == field index.
    bool is_ref = false;
};

// `epochs` holds relocation witnesses OUTERMOST FIRST; a place that cannot move has none.
struct RefActual {
    llvm::Value*              slot = nullptr;
    std::vector<llvm::Value*> epochs;
    std::vector<llvm::Value*> expects;
};

// `chain` is null for a stable place, else (&epoch, expected) pairs outermost
// first ended by a null epoch. The order makes nested witnesses safe to read.
struct RefBinding {
    llvm::Value* slot  = nullptr;
    llvm::Value* chain = nullptr;
    llvm::Value* bound = nullptr;
    std::string  formal;
    llvm::Value* wake_fn  = nullptr;
    llvm::Value* wake_ctx = nullptr;
};

} // namespace clotho::ir::backend
