// Runtime ABI: helpers and LLVM mirrors of the runtime's C structs.

#include "ir/llvm/BodyEmitter.h"
#include "ir/llvm/RuntimeBitcode.h"

namespace clotho::ir::backend {

llvm::FunctionCallee Emitter::rt_fn(const char* name, llvm::Type* ret, llvm::ArrayRef<llvm::Type*> params) {
    return env_->llmod.getOrInsertFunction(name, llvm::FunctionType::get(ret, params, false));
}

llvm::Type* Emitter::raw_ptr_ty() {
    return llvm::PointerType::getUnqual(ctx_);
}

// -- $display / $write --

llvm::StructType* Emitter::arg_struct_ty() {
    return rt_mirror_literal<rt_arg>();
}

// -- Value-change dump (LRM 21.7) --

llvm::StructType* Emitter::vcd_row_ty() {
    return rt_mirror_literal<rt_vcd_row>();
}

// -- Simulation control --

llvm::StructType* Emitter::loc_ty() {
    return rt_mirror_literal<rt_loc>();
}

llvm::StructType* Emitter::bounds_site_ty() {
    return rt_mirror_literal<rt_bounds_site>();
}

// -- Null class-handle dereference (LRM 8.4) --

llvm::StructType* Emitter::null_site_ty() {
    return rt_mirror_literal<rt_null_site>();
}

// -- A `ref` whose actual's container was restructured under it (LRM 13.5.2) --

llvm::StructType* Emitter::ref_site_ty() {
    return rt_mirror_literal<rt_ref_site>();
}

llvm::StructType* Emitter::ref_witness_ty() {
    return rt_mirror_literal<rt_ref_witness>();
}

llvm::StructType* Emitter::ref_name_ty() {
    return rt_mirror_literal<rt_container_name>();
}

// -- Tagged-union member access inconsistent with the current tag (LRM 11.9) --

llvm::StructType* Emitter::tagged_site_ty() {
    return rt_mirror_literal<rt_tagged_site>();
}

// -- Checked heap allocation --

llvm::StructType* Emitter::alloc_site_ty() {
    return rt_mirror_literal<rt_alloc_site>();
}

// -- File I/O (LRM 1800-2023 §21.3) --

llvm::StructType* Emitter::fmt_dyn_struct_ty() {
    return rt_mirror_literal<rt_fmt_dyn>();
}

llvm::StructType* Emitter::scan_arg_struct_ty() {
    return rt_mirror_literal<rt_scan_arg>();
}

// -- Container element lifecycle descriptors --

llvm::StructType* Emitter::elem_ops_ty() {
    if (decls_.elem_ops_ty == nullptr) {
        decls_.elem_ops_ty = rt_mirror<rt_elem_ops>(kElemOpsTypeName);
    }
    return decls_.elem_ops_ty;
}

llvm::StructType* Emitter::elem_leaf_ty() {
    if (decls_.elem_leaf_ty == nullptr) {
        decls_.elem_leaf_ty = rt_mirror<rt_elem_leaf>("clotho.elemleaf");
    }
    return decls_.elem_leaf_ty;
}

llvm::StructType* Emitter::scalar_ty() {
    if (decls_.scalar_ty == nullptr) {
        decls_.scalar_ty = rt_mirror<rt_scalar>("clotho.scalar");
    }
    return decls_.scalar_ty;
}

// -- Associative-array key tables --

llvm::StructType* Emitter::key_field_ty() {
    if (decls_.key_field_ty == nullptr) {
        decls_.key_field_ty = rt_mirror<rt_key_field>("clotho.keyfield");
    }
    return decls_.key_field_ty;
}

llvm::StructType* Emitter::key_table_ty() {
    if (decls_.key_table_ty == nullptr) {
        decls_.key_table_ty = rt_mirror<rt_key_table>("clotho.keytable");
    }
    return decls_.key_table_ty;
}

// -- SystemVerilog dynamic arrays --

llvm::StructType* Emitter::dynarr_slot_ty() {
    if (decls_.dynarr_slot_ty == nullptr) {
        decls_.dynarr_slot_ty = rt_mirror<rt_dynarr>("clotho.dynarr");
        static_assert(kDynArrayExtent == Extent{ sizeof(rt_dynarr), alignof(rt_dynarr) });
    }
    return decls_.dynarr_slot_ty;
}

// -- SystemVerilog queues --

llvm::StructType* Emitter::queue_slot_ty() {
    if (decls_.queue_slot_ty == nullptr) {
        decls_.queue_slot_ty = rt_mirror<rt_queue>("clotho.queue");
        static_assert(kQueueExtent == Extent{ sizeof(rt_queue), alignof(rt_queue) });
    }
    return decls_.queue_slot_ty;
}

// A site that runs at most once is marked cold.
llvm::CallInst* BodyEmitter::engine_call(llvm::FunctionCallee callee, llvm::ArrayRef<llvm::Value*> args) {
    llvm::CallInst* call = b_.CreateCall(callee, args);
    if (runs_once_ && loop_targets_.empty()) {
        call->addFnAttr(llvm::Attribute::Cold);
    }
    return call;
}

// -- SystemVerilog associative arrays --

llvm::StructType* Emitter::assoc_slot_ty() {
    if (decls_.assoc_slot_ty == nullptr) {
        decls_.assoc_slot_ty = rt_mirror<rt_assoc>("clotho.assoc");
        static_assert(kAssocExtent == Extent{ sizeof(rt_assoc), alignof(rt_assoc) });
    }
    return decls_.assoc_slot_ty;
}

// -- Deferred nonblocking intra-assignment stores (LRM 9.4.5) --

// The runtime rt_intra_total word: records waiting on any ready list.
llvm::Constant* Emitter::intra_total_gv() {
    return RUNTIME_VAR(rt_intra_total);
}

// -- DPI open arrays (LRM 35.5.6.2) --

llvm::StructType* Emitter::rt_svopen_ty() {
    if (decls_.rt_svopen_ty == nullptr) {
        decls_.rt_svopen_ty = rt_mirror<rt_svopen>("clotho.svopen");
    }
    return decls_.rt_svopen_ty;
}

// -- Garbage collector struct mirrors (src/runtime/Gc.h) --

llvm::StructType* Emitter::gc_map_ty() {
    if (decls_.gc_map_ty == nullptr) {
        decls_.gc_map_ty = rt_mirror<rt_gc_map>("clotho.gcmap");
    }
    return decls_.gc_map_ty;
}

llvm::StructType* Emitter::gc_roots_ty() {
    if (decls_.gc_roots_ty == nullptr) {
        decls_.gc_roots_ty = rt_mirror<rt_gc_roots>("clotho.gcroots");
    }
    return decls_.gc_roots_ty;
}

llvm::StructType* Emitter::gc_container_ty() {
    if (decls_.gc_container_ty == nullptr) {
        decls_.gc_container_ty = rt_mirror<rt_gc_container>("clotho.gccontainer");
    }
    return decls_.gc_container_ty;
}

llvm::StructType* Emitter::gc_frame_ty() {
    if (decls_.gc_frame_ty == nullptr) {
        decls_.gc_frame_ty = rt_mirror<rt_gc_frame>("clotho.gcframe");
    }
    return decls_.gc_frame_ty;
}

llvm::StructType* Emitter::gc_mutator_ty() {
    if (decls_.gc_mutator_ty == nullptr) {
        decls_.gc_mutator_ty = rt_mirror<rt_gc_mutator>("clotho.gcmutator");
    }
    return decls_.gc_mutator_ty;
}

llvm::StructType* Emitter::gc_config_ty() {
    if (decls_.gc_config_ty == nullptr) {
        decls_.gc_config_ty = rt_mirror<rt_gc_config>("clotho.gcconfig");
    }
    return decls_.gc_config_ty;
}

// -- Functional coverage (Coverage.h) --

llvm::StructType* Emitter::cover_range_ty() {
    if (decls_.cover_range_ty == nullptr) {
        decls_.cover_range_ty = rt_mirror<rt_cover_range>("clotho.coverrange");
    }
    return decls_.cover_range_ty;
}

llvm::StructType* Emitter::cover_bin_ty() {
    if (decls_.cover_bin_ty == nullptr) {
        decls_.cover_bin_ty = rt_mirror<rt_cover_bin>("clotho.coverbin");
    }
    return decls_.cover_bin_ty;
}

llvm::StructType* Emitter::cover_point_ty() {
    if (decls_.cover_point_ty == nullptr) {
        decls_.cover_point_ty = rt_mirror<rt_cover_point>("clotho.coverpoint");
    }
    return decls_.cover_point_ty;
}

llvm::StructType* Emitter::cover_type_ty() {
    if (decls_.cover_type_ty == nullptr) {
        decls_.cover_type_ty = rt_mirror<rt_cover_type>("clotho.covertype");
    }
    return decls_.cover_type_ty;
}

llvm::StructType* Emitter::cover_config_ty() {
    if (decls_.cover_config_ty == nullptr) {
        decls_.cover_config_ty = rt_mirror<rt_cover_config>("clotho.coverconfig");
    }
    return decls_.cover_config_ty;
}

} // namespace clotho::ir::backend
