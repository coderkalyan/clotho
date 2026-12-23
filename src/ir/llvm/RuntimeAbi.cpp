// Runtime ABI: helpers and LLVM mirrors of the runtime's C structs.

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

llvm::FunctionCallee Emitter::rt_fn(const char* name, llvm::Type* ret, llvm::ArrayRef<llvm::Type*> params) {
    return env_->llmod.getOrInsertFunction(name, llvm::FunctionType::get(ret, params, false));
}

llvm::Type* Emitter::raw_ptr_ty() {
    return llvm::PointerType::getUnqual(ctx_);
}

// -- $display / $write --

llvm::StructType* Emitter::arg_struct_ty() {
    return rt_mirror_literal<rt_arg, &rt_arg::width, &rt_arg::flags, &rt_arg::val, &rt_arg::xz, &rt_arg::z>();
}

// -- Value-change dump (LRM 21.7) --

llvm::StructType* Emitter::vcd_row_ty() {
    return rt_mirror_literal<rt_vcd_row,
                             &rt_vcd_row::kind,
                             &rt_vcd_row::name_len,
                             &rt_vcd_row::name,
                             &rt_vcd_row::width,
                             &rt_vcd_row::flags,
                             &rt_vcd_row::mm,
                             &rt_vcd_row::z,
                             &rt_vcd_row::count,
                             &rt_vcd_row::stride,
                             &rt_vcd_row::left,
                             &rt_vcd_row::right,
                             &rt_vcd_row::index>();
}

// -- Simulation control --

llvm::StructType* Emitter::loc_ty() {
    return rt_mirror_literal<rt_loc,
                             &rt_loc::where,
                             &rt_loc::line,
                             &rt_loc::line_no,
                             &rt_loc::column,
                             &rt_loc::end_column>();
}

llvm::StructType* Emitter::bounds_site_ty() {
    return rt_mirror_literal<rt_bounds_site,
                             &rt_bounds_site::index,
                             &rt_bounds_site::access,
                             &rt_bounds_site::name,
                             &rt_bounds_site::what,
                             &rt_bounds_site::left,
                             &rt_bounds_site::right,
                             &rt_bounds_site::width>();
}

// -- Null class-handle dereference (LRM 8.4) --

llvm::StructType* Emitter::null_site_ty() {
    return rt_mirror_literal<rt_null_site, &rt_null_site::loc, &rt_null_site::kind>();
}

// -- A `ref` whose actual's container was restructured under it (LRM 13.5.2) --

llvm::StructType* Emitter::ref_site_ty() {
    return rt_mirror_literal<rt_ref_site, &rt_ref_site::loc, &rt_ref_site::formal>();
}

llvm::StructType* Emitter::ref_witness_ty() {
    return rt_mirror_literal<rt_ref_witness, &rt_ref_witness::epoch, &rt_ref_witness::expect>();
}

llvm::StructType* Emitter::ref_name_ty() {
    return rt_mirror_literal<rt_container_name, &rt_container_name::epoch, &rt_container_name::name>();
}

// -- Tagged-union member access inconsistent with the current tag (LRM 11.9) --

llvm::StructType* Emitter::tagged_site_ty() {
    return rt_mirror_literal<rt_tagged_site,
                             &rt_tagged_site::loc,
                             &rt_tagged_site::member,
                             &rt_tagged_site::names,
                             &rt_tagged_site::name_lens,
                             &rt_tagged_site::count,
                             &rt_tagged_site::is_write>();
}

// -- Checked heap allocation --

llvm::StructType* Emitter::alloc_site_ty() {
    return rt_mirror_literal<rt_alloc_site, &rt_alloc_site::loc, &rt_alloc_site::what, &rt_alloc_site::name>();
}

// -- File I/O (LRM 1800-2023 §21.3) --

llvm::StructType* Emitter::fmt_dyn_struct_ty() {
    return rt_mirror_literal<rt_fmt_dyn, &rt_fmt_dyn::time_mul, &rt_fmt_dyn::site>();
}

llvm::StructType* Emitter::scan_arg_struct_ty() {
    return rt_mirror_literal<rt_scan_arg, &rt_scan_arg::mm, &rt_scan_arg::z, &rt_scan_arg::width, &rt_scan_arg::flags,
                             &rt_scan_arg::str, &rt_scan_arg::site>();
}

// -- Container element lifecycle descriptors --

llvm::StructType* Emitter::elem_ops_ty() {
    if (decls_.elem_ops_ty == nullptr) {
        decls_.elem_ops_ty = rt_mirror<rt_elem_ops, &rt_elem_ops::kind, &rt_elem_ops::nleaves, &rt_elem_ops::stride,
                                       &rt_elem_ops::proto, &rt_elem_ops::inner, &rt_elem_ops::leaves,
                                       &rt_elem_ops::nhandles, &rt_elem_ops::nkeyshape, &rt_elem_ops::handles,
                                       &rt_elem_ops::keyshape, &rt_elem_ops::copy, &rt_elem_ops::destroy,
                                       &rt_elem_ops::bound>("clotho.elemops");
    }
    return decls_.elem_ops_ty;
}

llvm::StructType* Emitter::elem_leaf_ty() {
    if (decls_.elem_leaf_ty == nullptr) {
        decls_.elem_leaf_ty =
          rt_mirror<rt_elem_leaf, &rt_elem_leaf::offset, &rt_elem_leaf::ops>("clotho.elemleaf");
    }
    return decls_.elem_leaf_ty;
}

// -- Associative-array key tables --

llvm::StructType* Emitter::key_field_ty() {
    if (decls_.key_field_ty == nullptr) {
        decls_.key_field_ty = rt_mirror<rt_key_field,
                                        &rt_key_field::kind,
                                        &rt_key_field::width,
                                        &rt_key_field::word,
                                        &rt_key_field::z_off,
                                        &rt_key_field::four_state,
                                        &rt_key_field::is_signed,
                                        &rt_key_field::offset,
                                        &rt_key_field::count,
                                        &rt_key_field::stride,
                                        &rt_key_field::inner,
                                        &rt_key_field::ops,
                                        &rt_key_field::bound>("clotho.keyfield");
    }
    return decls_.key_field_ty;
}

llvm::StructType* Emitter::key_table_ty() {
    if (decls_.key_table_ty == nullptr) {
        decls_.key_table_ty = rt_mirror<rt_key_table,
                                        &rt_key_table::encode,
                                        &rt_key_table::fields,
                                        &rt_key_table::nfields,
                                        &rt_key_table::fixed_bytes>("clotho.keytable");
    }
    return decls_.key_table_ty;
}

// -- SystemVerilog dynamic arrays --

llvm::StructType* Emitter::dynarr_slot_ty() {
    if (decls_.dynarr_slot_ty == nullptr) {
        decls_.dynarr_slot_ty =
          rt_mirror<rt_dynarr, &rt_dynarr::data, &rt_dynarr::len, &rt_dynarr::epoch>("clotho.dynarr");
        static_assert(kDynArrayExtent == Extent{ sizeof(rt_dynarr), alignof(rt_dynarr) });
    }
    return decls_.dynarr_slot_ty;
}

// -- SystemVerilog queues --

llvm::StructType* Emitter::queue_slot_ty() {
    if (decls_.queue_slot_ty == nullptr) {
        decls_.queue_slot_ty = rt_mirror<rt_queue, &rt_queue::base, &rt_queue::head, &rt_queue::len, &rt_queue::cap,
                                         &rt_queue::epoch>("clotho.queue");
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
        decls_.assoc_slot_ty = rt_mirror<rt_assoc, &rt_assoc::impl, &rt_assoc::epoch>("clotho.assoc");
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
        decls_.rt_svopen_ty =
          rt_mirror<rt_svopen, &rt_svopen::data, &rt_svopen::left, &rt_svopen::right, &rt_svopen::nelem,
                    &rt_svopen::elem_bytes, &rt_svopen::elem_width, &rt_svopen::is_logic>("clotho.svopen");
    }
    return decls_.rt_svopen_ty;
}

// -- Garbage collector struct mirrors (src/runtime/Gc.h) --

llvm::StructType* Emitter::gc_map_ty() {
    if (decls_.gc_map_ty == nullptr) {
        decls_.gc_map_ty = rt_mirror<rt_gc_map, &rt_gc_map::size, &rt_gc_map::nhandles, &rt_gc_map::nleaves,
                                     &rt_gc_map::handles, &rt_gc_map::leaves, &rt_gc_map::finalize,
                                     &rt_gc_map::weak_referent, &rt_gc_map::weak_notify,
                                     &rt_gc_map::weak_shared>("clotho.gcmap");
    }
    return decls_.gc_map_ty;
}

llvm::StructType* Emitter::gc_roots_ty() {
    if (decls_.gc_roots_ty == nullptr) {
        decls_.gc_roots_ty = rt_mirror<rt_gc_roots, &rt_gc_roots::base, &rt_gc_roots::nhandles, &rt_gc_roots::bytes,
                                       &rt_gc_roots::offsets, &rt_gc_roots::cards, &rt_gc_roots::flags,
                                       &rt_gc_roots::ncontainers, &rt_gc_roots::reserved,
                                       &rt_gc_roots::containers>("clotho.gcroots");
    }
    return decls_.gc_roots_ty;
}

llvm::StructType* Emitter::gc_container_ty() {
    if (decls_.gc_container_ty == nullptr) {
        decls_.gc_container_ty = rt_mirror<rt_gc_container, &rt_gc_container::offset, &rt_gc_container::kind,
                                           &rt_gc_container::flag, &rt_gc_container::ops>("clotho.gccontainer");
    }
    return decls_.gc_container_ty;
}

llvm::StructType* Emitter::gc_frame_ty() {
    if (decls_.gc_frame_ty == nullptr) {
        decls_.gc_frame_ty = rt_mirror<rt_gc_frame, &rt_gc_frame::prev, &rt_gc_frame::next, &rt_gc_frame::base,
                                       &rt_gc_frame::bytes, &rt_gc_frame::ran, &rt_gc_frame::open>("clotho.gcframe");
    }
    return decls_.gc_frame_ty;
}

llvm::StructType* Emitter::gc_mutator_ty() {
    if (decls_.gc_mutator_ty == nullptr) {
        decls_.gc_mutator_ty = rt_mirror<rt_gc_mutator, &rt_gc_mutator::cursor, &rt_gc_mutator::limit,
                                         &rt_gc_mutator::budget_left, &rt_gc_mutator::reserved,
                                         &rt_gc_mutator::request, &rt_gc_mutator::frames_head>("clotho.gcmutator");
    }
    return decls_.gc_mutator_ty;
}

llvm::StructType* Emitter::gc_config_ty() {
    if (decls_.gc_config_ty == nullptr) {
        decls_.gc_config_ty = rt_mirror<rt_gc_config, &rt_gc_config::nursery_bytes, &rt_gc_config::heap_bytes_max,
                                        &rt_gc_config::stress, &rt_gc_config::stats, &rt_gc_config::map_vptr_offset,
                                        &rt_gc_config::request_offset, &rt_gc_config::mutator_bytes,
                                        &rt_gc_config::full_every, &rt_gc_config::reserved>("clotho.gcconfig");
    }
    return decls_.gc_config_ty;
}

// -- Functional coverage (Coverage.h) --

llvm::StructType* Emitter::cover_range_ty() {
    if (decls_.cover_range_ty == nullptr) {
        decls_.cover_range_ty =
          rt_mirror<rt_cover_range, &rt_cover_range::lo, &rt_cover_range::hi>("clotho.coverrange");
    }
    return decls_.cover_range_ty;
}

llvm::StructType* Emitter::cover_bin_ty() {
    if (decls_.cover_bin_ty == nullptr) {
        decls_.cover_bin_ty = rt_mirror<rt_cover_bin, &rt_cover_bin::name, &rt_cover_bin::kind, &rt_cover_bin::nranges,
                                        &rt_cover_bin::ranges>("clotho.coverbin");
    }
    return decls_.cover_bin_ty;
}

llvm::StructType* Emitter::cover_point_ty() {
    if (decls_.cover_point_ty == nullptr) {
        decls_.cover_point_ty =
          rt_mirror<rt_cover_point, &rt_cover_point::name, &rt_cover_point::banner, &rt_cover_point::nbins,
                    &rt_cover_point::bins, &rt_cover_point::weight, &rt_cover_point::goal, &rt_cover_point::at_least,
                    &rt_cover_point::is_auto, &rt_cover_point::auto_total, &rt_cover_point::is_signed,
                    &rt_cover_point::inst_comment, &rt_cover_point::type_comment, &rt_cover_point::type_weight,
                    &rt_cover_point::type_goal>("clotho.coverpoint");
    }
    return decls_.cover_point_ty;
}

llvm::StructType* Emitter::cover_type_ty() {
    if (decls_.cover_type_ty == nullptr) {
        decls_.cover_type_ty =
          rt_mirror<rt_cover_type, &rt_cover_type::name, &rt_cover_type::banner, &rt_cover_type::npoints,
                    &rt_cover_type::points, &rt_cover_type::weight, &rt_cover_type::type_weight, &rt_cover_type::goal,
                    &rt_cover_type::per_instance, &rt_cover_type::at_least, &rt_cover_type::inst_name,
                    &rt_cover_type::inst_comment, &rt_cover_type::type_comment,
                    &rt_cover_type::type_goal>("clotho.covertype");
    }
    return decls_.cover_type_ty;
}

llvm::StructType* Emitter::cover_config_ty() {
    if (decls_.cover_config_ty == nullptr) {
        decls_.cover_config_ty =
          rt_mirror<rt_cover_config, &rt_cover_config::types, &rt_cover_config::ntypes, &rt_cover_config::sizeof_type,
                    &rt_cover_config::sizeof_point, &rt_cover_config::sizeof_bin, &rt_cover_config::sizeof_range,
                    &rt_cover_config::report_path>("clotho.coverconfig");
    }
    return decls_.cover_config_ty;
}

} // namespace clotho::ir::backend
