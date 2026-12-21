// A subroutine's frame locals and `ref` arguments.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Value.h>

#include "ir/InternPool.h"

namespace clotho::ir::backend {

// One function-frame local: its slot type and width / domain. A 2-state local is
// `{ iW }`, a 4-state one `{ i(2W), iW }`.
// The frame is an LLVM struct with one field per local, in Local-handle order,
// so the local's index IS its GEP field index. No wait-queue / NBA machinery
// (frame locals have neither).
struct FrameSlot {
    llvm::StructType* slot_ty    = nullptr;
    uint32_t          width      = 0;
    // Set for a 4-state local: `{ i(2W), iW }`. A 2-state one is the native
    // single-iW slot (`{ iW }`), which the call ABI addresses and passes as it is.
    bool              four_state = false;
    // A string local: the slot is an rt_string handle; init/deinit bracket the
    // call.
    bool is_string = false;
    // An aggregate local (its type contains an unpacked struct): `storage_ty` is
    // the recursive mirror (agg_storage_ty), addressed by an is_agg LValue rooted
    // at the frame slot. Passed / returned by pointer; copy-in/out is a whole-
    // object copy. `slot_ty` is null and `width` unused.
    bool        is_agg     = false;
    llvm::Type* storage_ty = nullptr;
    // The local's interned IR type (aggregate recursion needs it).
    Ref ir_type = Ref::Invalid;
    // A dynamic-array, queue, or associative-array local: the slot is a handle;
    // it powers on empty ({0}) and is freed at every body exit, like a string
    // local. `handle_type` is the interned handle type (picks the runtime slot /
    // delete function).
    bool is_dynarr = false;
    bool is_queue  = false;
    bool is_assoc  = false;
    Ref  handle_type = Ref::Invalid;
    // A ref formal: the local has no real frame storage (its dead field is kept
    // only so Local index == field index). Loads / stores redirect to the passed
    // actual pointer, recorded in ref_ptr_ by the callee prologue.
    bool is_ref = false;
};

// What a call passes for a `ref` actual (docs/design/data-model.md). `slot`
// aliases the actual's storage — a plane slot, a managed handle, or an aggregate
// image. `epochs` addresses the relocation epoch of each container the actual was
// nested inside, OUTERMOST FIRST, paired with that epoch's value at the call in
// `expects`; a place that cannot move has none.
struct RefActual {
    llvm::Value*              slot = nullptr;
    std::vector<llvm::Value*> epochs;
    std::vector<llvm::Value*> expects;
};

// A `ref` formal as bound from the callee's parameters. `slot` is the aliased
// storage; `chain` is null for a place that cannot move, else the array of
// (&epoch, expected epoch) pairs the caller built, outermost first and ended by a
// null epoch. Every dereference re-checks the pairs in order and reports through
// a site of its own; the order is what makes a nested witness safe to read, since
// level n's epoch lives in level n-1's buffer.
//
// `formal` is the callee's own name for the binding, used to build the
// per-dereference site record a staleness report prints (docs/design/data-model.md).
struct RefBinding {
    llvm::Value* slot  = nullptr;
    llvm::Value* chain = nullptr;
    // A queue formal's actual's bound, passed as a third word; null for any other.
    llvm::Value* bound = nullptr;
    std::string  formal;
    // The wake thunk and context the call passed (design_ref_wake_ only).
    llvm::Value* wake_fn  = nullptr;
    llvm::Value* wake_ctx = nullptr;
};

} // namespace clotho::ir::backend
