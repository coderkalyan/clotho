// Runtime ABI: the rt_* entry points generated code calls and the LLVM mirrors of the runtime's C structs.

#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

llvm::FunctionCallee Backend::rt_fn(const char* name, llvm::Type* ret, llvm::ArrayRef<llvm::Type*> params) {
    return env_->llmod.getOrInsertFunction(name, llvm::FunctionType::get(ret, params, false));
}

llvm::Type* Backend::raw_ptr_ty() {
    return llvm::PointerType::getUnqual(ctx_);
}

// -- $display / $write --

// The runtime argument descriptor, mirroring `rt_arg` in runtime/Runtime.h:
//   { i32 width, i32 flags, ptr val, ptr xz, ptr z }
// Each plane is a pointer to a ceil(width/64)-word little-endian buffer
// (built in build_rt_args), so operands of any width are carried in full.
llvm::StructType* Backend::arg_struct_ty() {
    return llvm::StructType::get(
      ctx_, { b_.getInt32Ty(), b_.getInt32Ty(), raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::fwrite_fn() {
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_fwrite", b_.getVoidTy(), { i32, raw_ptr_ty(), i32, raw_ptr_ty() });
}

// -- $strobe (LRM 21.2.2) --

// void rt_strobe_pend(ptr handle) — queues in the Postponed region (LRM 21.2.2).
llvm::FunctionCallee Backend::strobe_pend_fn() {
    return rt_fn("rt_strobe_pend", b_.getVoidTy(), { raw_ptr_ty() });
}

// ptr rt_strobe_pop(void) — FIFO order; same-instant $strobe calls print in call order.
llvm::FunctionCallee Backend::strobe_pop_fn() {
    return rt_fn("rt_strobe_pop", raw_ptr_ty(), {});
}

// -- $monitor (LRM 21.2.2) --

// rt_monitor_emit(i32 desc, ptr fmt, i32 argc, ptr argv) — like rt_fwrite but change-detecting (LRM 21.2.2).
llvm::FunctionCallee Backend::monitor_emit_fn() {
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_monitor_emit", b_.getVoidTy(), { i32, raw_ptr_ty(), i32, raw_ptr_ty() });
}

// rt_monitor_set(ptr ramp, ptr record) — registers as the single active monitor (output-primed reset).
llvm::FunctionCallee Backend::monitor_set_fn() {
    return rt_fn("rt_monitor_set", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::monitor_enable_fn() {
    return rt_fn("rt_monitor_enable", b_.getVoidTy(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::monitor_active_ramp_fn() {
    return rt_fn("rt_monitor_active_ramp", raw_ptr_ty(), {});
}

llvm::FunctionCallee Backend::monitor_active_record_fn() {
    return rt_fn("rt_monitor_active_record", raw_ptr_ty(), {});
}

// -- $timeformat / %t --

llvm::FunctionCallee Backend::timeformat_init_fn() {
    return rt_fn("rt_timeformat_init", b_.getVoidTy(), { b_.getInt64Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::timeformat_set_fn() {
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_timeformat_set", b_.getVoidTy(), { i32, i32, raw_ptr_ty(), i32, i32 });
}

// -- Simulation control --

// void rt_finish_coop(ptr banner, i64 now, i32 arg) — not noreturn: sets rt_finishing and returns
// so callers leave through their own epilogues and free their frames.
llvm::FunctionCallee Backend::finish_coop_fn() {
    return rt_fn("rt_finish_coop", b_.getVoidTy(),
                 { raw_ptr_ty(), b_.getInt64Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::observed_case_violation_fn() {
    return rt_fn("rt_observed_case_violation", b_.getVoidTy(),
                 { raw_ptr_ty(), b_.getInt64Ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::gen_cell_alloc_fn() {
    return rt_fn("rt_gen_cell_alloc", raw_ptr_ty(), {});
}

llvm::FunctionCallee Backend::gen_cell_free_fn() {
    return rt_fn("rt_gen_cell_free", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::observed_flush_fn() {
    return rt_fn("rt_observed_flush", b_.getVoidTy(), {});
}

llvm::FunctionCallee Backend::severity_fn() {
    return rt_fn("rt_severity", b_.getVoidTy(),
                 { b_.getInt32Ty(), raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(),
                   raw_ptr_ty() });
}

llvm::FunctionCallee Backend::defer_report_fn() {
    return rt_fn("rt_defer_report", b_.getVoidTy(),
                 { b_.getInt32Ty(), b_.getInt64Ty(), raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty(), raw_ptr_ty(),
                   raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::defer_flush_observed_fn() {
    return rt_fn("rt_defer_flush_observed", b_.getVoidTy(), {});
}

llvm::FunctionCallee Backend::defer_flush_final_fn() {
    return rt_fn("rt_defer_flush_final", b_.getVoidTy(), {});
}

// The rt_bounds_site record (Runtime.h): { ptr where, ptr line, ptr name,
// i32 line_no, i32 column, i32 end_column, i32 acc_line_no, i32 acc_column,
// i32 acc_end_column, i32 what, i32 left, i32 right, i32 width }. Field
// order and types mirror the C struct exactly, so the two change together.
llvm::StructType* Backend::bounds_site_ty() {
    auto* i32 = b_.getInt32Ty();
    auto* ptr = raw_ptr_ty();
    return llvm::StructType::get(
      ctx_, { ptr, ptr, ptr, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32 });
}

llvm::FunctionCallee Backend::bounds_report_fn() {
    auto* i64 = b_.getInt64Ty();
    return rt_fn("rt_bounds_report", b_.getVoidTy(),
                 { raw_ptr_ty(), i64, i64, b_.getInt32Ty(), i64 });
}

// -- Runtime-offset bit / part select of a very wide vector (LRM 11.5.1) --

// A null `may` is a 2-state slot, a null `z` a slot without a z field.
llvm::FunctionCallee Backend::wide_sel_fn() {
    auto* i32 = b_.getInt32Ty();
    auto* i64 = b_.getInt64Ty();
    return rt_fn(
      "rt_wide_sel",
      b_.getVoidTy(),
      { raw_ptr_ty(), raw_ptr_ty(), i32, i64, i32, i64, i32, i32, raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::wide_ins_fn() {
    auto* i32 = b_.getInt32Ty();
    auto* i64 = b_.getInt64Ty();
    return rt_fn(
      "rt_wide_ins",
      b_.getVoidTy(),
      { raw_ptr_ty(), raw_ptr_ty(), i32, i64, i32, i64, i32, i32, raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

// -- Multiply, divide and modulo of very wide integers --

llvm::FunctionCallee Backend::wide_arith_fn(const char* name) {
    return rt_fn(name, b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty() });
}

// -- Power --

// u32 rt_pow(u64* out, const u64* base, const u64* exp, u32 width, u32 exp_width, u32 flags):
// out = base ** exp of definite operands in whole-word buffers; nonzero when the result is x.
llvm::FunctionCallee Backend::pow_fn() {
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_pow", i32, { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), i32, i32, i32 });
}

// -- Null class-handle dereference (LRM 8.4) --

llvm::StructType* Backend::null_site_ty() {
    auto* i32 = b_.getInt32Ty();
    return llvm::StructType::get(ctx_, { raw_ptr_ty(), raw_ptr_ty(), i32, i32, i32, i32 });
}

llvm::FunctionCallee Backend::divzero_report_fn() {
    return rt_fn("rt_divzero_report", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::null_handle_fn() {
    return rt_fn("rt_null_handle", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::encoding_violation_fn() {
    return rt_fn("rt_encoding_violation", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::xz_audit_violation_fn() {
    return rt_fn(
      "rt_xz_audit_violation", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), b_.getInt64Ty() });
}

// -- A `ref` whose actual's container was restructured under it (LRM 13.5.2) --

// The rt_ref_site record (Runtime.h): { ptr where, ptr line, i32 line_no,
// i32 column, i32 end_column, ptr formal, ptr container }. Field order and
// types mirror the C struct exactly, so the two change together.
llvm::StructType* Backend::ref_site_ty() {
    auto* i32 = b_.getInt32Ty();
    return llvm::StructType::get(
      ctx_, { raw_ptr_ty(), raw_ptr_ty(), i32, i32, i32, raw_ptr_ty() });
}

// The rt_ref_witness record (Runtime.h): { ptr epoch, i64 expect }, one entry of
// the chain a `ref` actual that can move passes, ended by one whose epoch is
// null.
llvm::StructType* Backend::ref_witness_ty() {
    return llvm::StructType::get(ctx_, { raw_ptr_ty(), b_.getInt64Ty() });
}

// void rt_ref_check(ptr site, ptr chain, ptr wheel) — walks a ref's witness chain
// outermost first and reports the first level whose container was restructured:
// fatal by default, a once-per-site warning under --loose-stale-ref, so it CAN
// return (see Runtime.h). An epoch that went backwards is a Clotho bug and
// aborts unconditionally. Only the cold path reaches it: the guard the backend
// plants in the callee does the common check inline.
llvm::FunctionCallee Backend::ref_check_fn() {
    return rt_fn("rt_ref_check", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

// { ptr epoch, ptr name } -- must match rt_container_name in Runtime.h.
llvm::StructType* Backend::ref_name_ty() {
    return llvm::StructType::get(ctx_, { raw_ptr_ty(), raw_ptr_ty() });
}

// -- Tagged-union member access inconsistent with the current tag (LRM 11.9) --

// The rt_tagged_site record (Runtime.h): { ptr where, ptr line, i32 line_no,
// i32 column, i32 end_column, ptr member, ptr names, ptr name_lens, i32 count,
// i32 is_write }. Field order and types mirror the C struct exactly, so the two
// change together.
llvm::StructType* Backend::tagged_site_ty() {
    auto* i32 = b_.getInt32Ty();
    return llvm::StructType::get(ctx_, { raw_ptr_ty(), raw_ptr_ty(), i32, i32, i32,
                                         raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), i32, i32 });
}

llvm::FunctionCallee Backend::tagged_access_fn() {
    return rt_fn("rt_tagged_access", b_.getVoidTy(),
                 { raw_ptr_ty(), b_.getInt64Ty(), b_.getInt32Ty(), b_.getInt64Ty() });
}

// -- Checked heap allocation --

// The rt_alloc_site record (Runtime.h): { ptr where, ptr line, ptr what,
// i32 line_no, i32 column, i32 end_column, ptr name }. Field order and types mirror
// the C struct exactly, so the two change together.
llvm::StructType* Backend::alloc_site_ty() {
    auto* i32 = b_.getInt32Ty();
    return llvm::StructType::get(ctx_,
                                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), i32, i32, i32, raw_ptr_ty() });
}

// Wraps the drain in the $finish catch so a $finish returns with state live, then runs the
// final blocks (LRM 9.2.3).
llvm::FunctionCallee Backend::sim_run_fn() {
    auto* ptr = raw_ptr_ty();
    return rt_fn("rt_sim_run", b_.getVoidTy(), { ptr, ptr, ptr, ptr });
}

// -- File I/O (LRM 1800-2023 §21.3) --

llvm::FunctionCallee Backend::fopen_mcd_fn() {
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_fopen_mcd", i32, { raw_ptr_ty(), i32, i32 });
}

llvm::FunctionCallee Backend::fopen_fd_fn() {
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_fopen_fd", i32, { raw_ptr_ty(), i32, i32, raw_ptr_ty(), i32, i32 });
}

llvm::FunctionCallee Backend::fclose_fn() {
    return rt_fn("rt_fclose", b_.getVoidTy(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::system_fn() {
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_system", i32, { raw_ptr_ty(), i32, i32, i32 });
}

llvm::FunctionCallee Backend::fflush_fn() {
    return rt_fn("rt_fflush", b_.getVoidTy(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::fgets_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* fnty = llvm::FunctionType::get(i32, { ptr, ptr, i32, i32, i32 }, false);
    return env_->llmod.getOrInsertFunction("rt_fgets", fnty);
}

llvm::FunctionCallee Backend::fgets_str_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* fnty = llvm::FunctionType::get(i32, { ptr, i32, ptr }, false);
    return env_->llmod.getOrInsertFunction("rt_fgets_str", fnty);
}

llvm::FunctionCallee Backend::sformat_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* fnty = llvm::FunctionType::get(b_.getVoidTy(), { ptr, ptr, i32, ptr, i32, ptr, i32, ptr }, false);
    return env_->llmod.getOrInsertFunction("rt_sformat", fnty);
}

llvm::FunctionCallee Backend::sformat_str_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* fnty =
      llvm::FunctionType::get(b_.getVoidTy(), { ptr, ptr, b_.getInt32Ty(), ptr, ptr, ptr }, false);
    return env_->llmod.getOrInsertFunction("rt_sformat_str", fnty);
}

// { i64 time_mul, ptr site } — mirrors rt_fmt_dyn in runtime/Runtime.h.
llvm::StructType* Backend::fmt_dyn_struct_ty() {
    return llvm::StructType::get(ctx_, { b_.getInt64Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::ferror_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* fnty = llvm::FunctionType::get(i32, { i32, ptr, ptr, i32, i32 }, false);
    return env_->llmod.getOrInsertFunction("rt_ferror", fnty);
}

llvm::FunctionCallee Backend::ferror_str_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* fnty = llvm::FunctionType::get(i32, { i32, ptr, ptr }, false);
    return env_->llmod.getOrInsertFunction("rt_ferror_str", fnty);
}

// { ptr mm, ptr z, i32 width, i32 flags, ptr str, ptr site } — mirrors
// rt_scan_arg in runtime/Runtime.h.
llvm::StructType* Backend::scan_arg_struct_ty() {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    return llvm::StructType::get(
      ctx_, { ptr, ptr, b_.getInt32Ty(), b_.getInt32Ty(), ptr, ptr });
}

llvm::FunctionCallee Backend::fscanf_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* fnty = llvm::FunctionType::get(i32, { i32, ptr, i32, ptr }, false);
    return env_->llmod.getOrInsertFunction("rt_fscanf", fnty);
}

llvm::FunctionCallee Backend::sscanf_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* fnty = llvm::FunctionType::get(i32, { ptr, i32, i32, ptr, i32, ptr }, false);
    return env_->llmod.getOrInsertFunction("rt_sscanf", fnty);
}

llvm::FunctionCallee Backend::readmem_fn() {
    auto* ptr = raw_ptr_ty();
    auto* i32 = b_.getInt32Ty();
    auto* i64 = b_.getInt64Ty();
    return rt_fn("rt_readmem", i32,
                 { ptr, i32, ptr, ptr, i32, i32, ptr, i32, i64, i64, i64, i64, i64, i64, i64, i64, i32, ptr });
}

llvm::FunctionCallee Backend::fread_fn() {
    auto* ptr = raw_ptr_ty();
    auto* i32 = b_.getInt32Ty();
    auto* i64 = b_.getInt64Ty();
    return rt_fn("rt_fread", i32,
                 { i32, ptr, ptr, i32, i32, i32, ptr, i32, i64, i64, i64, i64, i64, i64, i64, i64, i32, ptr, i64 });
}

llvm::FunctionCallee Backend::readmem_assoc_fn() {
    auto* ptr = raw_ptr_ty();
    auto* i32 = b_.getInt32Ty();
    auto* i64 = b_.getInt64Ty();
    return rt_fn("rt_readmem_assoc", i32, { ptr, i32, ptr, ptr, i32, i32, i32, i32, ptr, i32, i64, i64, i32, ptr, ptr });
}

llvm::FunctionCallee Backend::fread_assoc_fn() {
    auto* ptr = raw_ptr_ty();
    auto* i32 = b_.getInt32Ty();
    auto* i64 = b_.getInt64Ty();
    return rt_fn("rt_fread_assoc", i32, { i32, ptr, ptr, i32, i32, i32, i32, ptr, i32, i64, i64, i32, ptr, ptr });
}

// -- Value-change dump (VCD, LRM 1800-2023 §21.7) --

llvm::FunctionCallee Backend::vcd_open_fn() {
    return rt_fn("rt_vcd_open", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::vcd_begin_fn() {
    return rt_fn("rt_vcd_begin", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt64Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::vcd_scope_fn() {
    return rt_fn("rt_vcd_scope", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::vcd_upscope_fn() {
    return rt_fn("rt_vcd_upscope", b_.getVoidTy(), {});
}

llvm::FunctionCallee Backend::vcd_var_fn() {
    auto* ptr = raw_ptr_ty();
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_vcd_var", b_.getVoidTy(), { ptr, i32, i32, i32, ptr, ptr });
}

llvm::FunctionCallee Backend::vcd_array_fn() {
    auto* ptr = raw_ptr_ty();
    auto* i32 = b_.getInt32Ty();
    auto* i64 = b_.getInt64Ty();
    return rt_fn("rt_vcd_array", b_.getVoidTy(), { ptr, i32, i32, i32, i32, ptr, ptr, i32, i64, i64 });
}

llvm::FunctionCallee Backend::vcd_alias_fn() {
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_vcd_alias", b_.getVoidTy(), { raw_ptr_ty(), i32, i32, i32, i32 });
}

llvm::FunctionCallee Backend::vcd_start_fn() {
    return rt_fn("rt_vcd_start", b_.getVoidTy(), {});
}

llvm::FunctionCallee Backend::vcd_limit_fn() {
    return rt_fn("rt_vcd_limit", b_.getVoidTy(), { b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::vcd_touch_fn() {
    return rt_fn("rt_vcd_touch", b_.getVoidTy(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::vcd_flush_fn() {
    return rt_fn("rt_vcd_flush", b_.getVoidTy(), { b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::vcd_close_fn() {
    return rt_fn("rt_vcd_close", b_.getVoidTy(), {});
}

llvm::FunctionCallee Backend::vcd_nullary_fn(const char* name) {
    return rt_fn(name, b_.getVoidTy(), {});
}

llvm::FunctionCallee Backend::vcd_touch_range_fn() {
    return rt_fn("rt_vcd_touch_range", b_.getVoidTy(), { b_.getInt32Ty(), b_.getInt32Ty() });
}

// -- $random --

llvm::FunctionCallee Backend::random_fn() {
    return rt_fn("rt_random", b_.getInt32Ty(), {});
}

// -- Probabilistic distribution functions (LRM §20.15.2) and $random(seed) --

// Return type is {seed:32, draw:32}; nparam is the count of params after the seed (1 or 2).
llvm::FunctionCallee Backend::dist_fn(const char* name, unsigned nparam) {
    std::vector<llvm::Type*> params(nparam + 1, b_.getInt32Ty());
    return rt_fn(name, b_.getInt64Ty(), params);
}

// -- $urandom / $urandom_range (LRM §18.13) --

// void rt_urandom_seed(i64* state, i64 seed): splitmix64 expansion of a
// 64-bit selector into the process's xoshiro256++ frame state.
llvm::FunctionCallee Backend::urandom_seed_fn() {
    return rt_fn("rt_urandom_seed", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt64Ty() });
}

// -- randc cyclic randomization (LRM §18.6) --

// One cyclic draw (LRM 18.6) against that property's remaining-value bitmap and its RNG state.
llvm::FunctionCallee Backend::randc_next_fn() {
    return rt_fn("rt_randc_next", b_.getInt32Ty(), { raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

// -- Plusargs (LRM §21.6) --

llvm::FunctionCallee Backend::test_plusargs_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* fnty = llvm::FunctionType::get(i32, { ptr, i32 }, false);
    return env_->llmod.getOrInsertFunction("rt_test_plusargs", fnty);
}

llvm::FunctionCallee Backend::value_plusargs_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* fnty = llvm::FunctionType::get(i32, { ptr, i32, i32, ptr }, false);
    return env_->llmod.getOrInsertFunction("rt_value_plusargs", fnty);
}

llvm::FunctionCallee Backend::value_plusargs_str_fn() {
    auto* ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* i32  = b_.getInt32Ty();
    auto* fnty = llvm::FunctionType::get(i32, { ptr, i32, i32, ptr, ptr }, false);
    return env_->llmod.getOrInsertFunction("rt_value_plusargs_str", fnty);
}

// -- Deferred nonblocking writes to unpacked-array elements --

llvm::FunctionCallee Backend::nba_arr_slot_fn() {
    return rt_fn("rt_nba_arr_slot", raw_ptr_ty(), { b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::nba_arr_base_fn() {
    return rt_fn("rt_nba_arr_base", raw_ptr_ty(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::nba_arr_count_fn() {
    return rt_fn("rt_nba_arr_count", b_.getInt32Ty(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::nba_arr_any_fn() {
    return rt_fn("rt_nba_arr_any", b_.getInt32Ty(), {});
}

llvm::FunctionCallee Backend::nba_arr_reset_fn() {
    return rt_fn("rt_nba_arr_reset", b_.getVoidTy(), {});
}

// -- Container element lifecycle descriptors --

// The rt_elem_ops mirror type:
// { i32 kind, i32 nleaves, i64 stride, ptr proto, ptr inner, ptr leaves,
//   i32 nhandles, i32 nkeyshape, ptr handles, ptr keyshape, ptr copy, ptr destroy, i64 bound }.
// Must match the runtime struct exactly.
//
// The last four fields are the collector's
// and are APPENDED, so every field that predates them keeps its offset and
// this mirror grows in lockstep by growing.
llvm::StructType* Backend::elem_ops_ty() {
    if (decls_.elem_ops_ty == nullptr) {
        decls_.elem_ops_ty = llvm::StructType::create(
          ctx_,
          { b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt64Ty(), raw_ptr_ty(), raw_ptr_ty(),
            raw_ptr_ty(), b_.getInt32Ty(), b_.getInt32Ty(), raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(),
            b_.getInt64Ty() },
          "clotho.elemops");
    }
    return decls_.elem_ops_ty;
}

llvm::StructType* Backend::elem_leaf_ty() {
    if (decls_.elem_leaf_ty == nullptr) {
        decls_.elem_leaf_ty = llvm::StructType::create(ctx_, { b_.getInt64Ty(), raw_ptr_ty() }, "clotho.elemleaf");
    }
    return decls_.elem_leaf_ty;
}

// -- SystemVerilog dynamic arrays --

// The opaque rt_dynarr handle slot type
// (`%clotho.dynarr = { ptr, i64, i64 }`), memoized. Must mirror the runtime
// rt_dynarr layout ({ void* data, u64 len, u64 epoch }).
llvm::StructType* Backend::dynarr_slot_ty() {
    if (decls_.dynarr_slot_ty == nullptr) {
        decls_.dynarr_slot_ty = llvm::StructType::create(
          ctx_, { raw_ptr_ty(), b_.getInt64Ty(), b_.getInt64Ty() }, "clotho.dynarr");
    }
    return decls_.dynarr_slot_ty;
}

// -- Dynamic array runtime (rt_dynarr_*, LRM 7.5) --
llvm::FunctionCallee Backend::dynarr_new_fn() {
    return rt_fn("rt_dynarr_new", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::dynarr_new_copy_fn() {
    return rt_fn("rt_dynarr_new_copy", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::dynarr_delete_fn() {
    return rt_fn("rt_dynarr_delete", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::dynarr_assign_fn() {
    return rt_fn("rt_dynarr_assign", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::dynarr_move_fn() {
    return rt_fn("rt_dynarr_move", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

// -- Array ordering methods (LRM 7.12.2) --

llvm::FunctionCallee Backend::dynarr_reverse_fn() {
    return rt_fn("rt_dynarr_reverse", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::dynarr_sort_fn() {
    return rt_fn("rt_dynarr_sort", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), b_.getInt32Ty(),
                   b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::dynarr_shuffle_fn() {
    return rt_fn("rt_dynarr_shuffle", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

// -- SystemVerilog queues --

// The opaque rt_queue ring handle slot type
// (`%clotho.queue = { ptr, i64, i64, i64, i64 }`), memoized. Must mirror the
// runtime rt_queue layout
// ({ void* base, u64 head, u64 len, u64 cap, u64 epoch }).
llvm::StructType* Backend::queue_slot_ty() {
    if (decls_.queue_slot_ty == nullptr) {
        decls_.queue_slot_ty = llvm::StructType::create(ctx_,
                                                  { raw_ptr_ty(), b_.getInt64Ty(),
                                                    b_.getInt64Ty(), b_.getInt64Ty(),
                                                    b_.getInt64Ty() },
                                                  "clotho.queue");
    }
    return decls_.queue_slot_ty;
}

llvm::FunctionCallee Backend::dynarr_assign_queue_fn() {
    return rt_fn("rt_dynarr_assign_queue", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

// -- Queue runtime (rt_queue_*, LRM 7.10) --
llvm::FunctionCallee Backend::queue_push_fn(bool front) {
    return rt_fn(front ? "rt_queue_push_front" : "rt_queue_push_back", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::queue_pop_fn(bool front) {
    return rt_fn(front ? "rt_queue_pop_front" : "rt_queue_pop_back", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::queue_insert_fn() {
    return rt_fn("rt_queue_insert", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), b_.getInt64Ty(), raw_ptr_ty(),
                   raw_ptr_ty() });
}

llvm::FunctionCallee Backend::queue_delete_idx_fn() {
    return rt_fn("rt_queue_delete_idx", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::queue_delete_all_fn() {
    return rt_fn("rt_queue_delete_all", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::queue_assign_dynarr_fn() {
    return rt_fn("rt_queue_assign_dynarr", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::queue_assign_fn() {
    return rt_fn("rt_queue_assign", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::queue_move_fn() {
    return rt_fn("rt_queue_move", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::queue_append_range_fn() {
    return rt_fn("rt_queue_append_range", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), b_.getInt64Ty(),
                   b_.getInt64Ty(), raw_ptr_ty() });
}

// A site that runs at most once is marked cold.
llvm::CallInst* Backend::queue_engine_call(llvm::FunctionCallee callee, llvm::ArrayRef<llvm::Value*> args) {
    llvm::CallInst* call = b_.CreateCall(callee, args);
    if (runs_once_ && loop_targets_.empty()) {
        call->addFnAttr(llvm::Attribute::Cold);
    }
    return call;
}

llvm::FunctionCallee Backend::queue_reverse_fn() {
    return rt_fn("rt_queue_reverse", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::queue_sort_fn() {
    return rt_fn("rt_queue_sort", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), b_.getInt32Ty(),
                   b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::queue_shuffle_fn() {
    return rt_fn("rt_queue_shuffle", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::container_fmt_p_fn() {
    return rt_fn("rt_container_format_p", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty(),
                   b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty(),
                   b_.getInt64Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::tagged_fmt_p_fn() {
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_tagged_format_p", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), i32, i32, i32, raw_ptr_ty(), raw_ptr_ty(),
                   raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

// -- Associative-array key scratch buffer --
llvm::FunctionCallee Backend::keybuf_begin_fn() {
    return rt_fn("rt_keybuf_begin", b_.getInt32Ty(), {});
}

llvm::FunctionCallee Backend::keybuf_append_fn() {
    return rt_fn("rt_keybuf_append", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::keybuf_span_fn() {
    return rt_fn("rt_keybuf_span", b_.getVoidTy(), { b_.getInt32Ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::keybuf_end_fn() {
    return rt_fn("rt_keybuf_end", b_.getVoidTy(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::key_span_eq_fn() {
    return rt_fn("rt_key_span_eq", b_.getInt8Ty(),
                 { raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty(), b_.getInt32Ty() });
}

// -- SystemVerilog associative arrays --

// The opaque rt_assoc handle slot type (`%clotho.assoc = { ptr, i64 }`),
// memoized. Must mirror the runtime rt_assoc layout
// ({ void* impl, u64 epoch }).
llvm::StructType* Backend::assoc_slot_ty() {
    if (decls_.assoc_slot_ty == nullptr) {
        decls_.assoc_slot_ty =
          llvm::StructType::create(ctx_, { raw_ptr_ty(), b_.getInt64Ty() }, "clotho.assoc");
    }
    return decls_.assoc_slot_ty;
}

// -- Associative-array runtime (LRM 7.8/7.9) --

llvm::FunctionCallee Backend::assoc_get_ptr_fn() {
    return rt_fn("rt_assoc_get_ptr", raw_ptr_ty(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::assoc_put_ptr_fn() {
    return rt_fn("rt_assoc_put_ptr", raw_ptr_ty(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::assoc_exists_fn() {
    return rt_fn("rt_assoc_exists", b_.getInt32Ty(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::assoc_delete_key_fn() {
    return rt_fn("rt_assoc_delete_key", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::assoc_delete_all_fn() {
    return rt_fn("rt_assoc_delete_all", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::assoc_default_ptr_fn() {
    return rt_fn("rt_assoc_default_ptr", raw_ptr_ty(), { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::assoc_reset_fn() {
    return rt_fn("rt_assoc_reset", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::assoc_num_fn() {
    return rt_fn("rt_assoc_num", b_.getInt64Ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::assoc_end_fn(bool last) {
    return rt_fn(last ? "rt_assoc_last" : "rt_assoc_first", b_.getInt32Ty(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::assoc_step_fn(bool prev) {
    return rt_fn(prev ? "rt_assoc_prev" : "rt_assoc_next", b_.getInt32Ty(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::assoc_assign_fn() {
    return rt_fn("rt_assoc_assign", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::assoc_move_fn() {
    return rt_fn("rt_assoc_move", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

// -- SystemVerilog string objects --

llvm::FunctionCallee Backend::str_deinit_fn() {
    return rt_fn("rt_string_deinit", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_assign_fn() {
    return rt_fn("rt_string_assign", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_move_fn() {
    return rt_fn("rt_string_move", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_assign_bytes_fn() {
    return rt_fn("rt_string_assign_bytes", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_len_fn() {
    return rt_fn("rt_string_len", b_.getInt64Ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_data_fn() {
    return rt_fn("rt_string_data", raw_ptr_ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_concat_fn() {
    return rt_fn("rt_string_concat", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_repl_fn() {
    return rt_fn("rt_string_repl", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty() });
}

// Fatal for a negative or x/z replication multiplier (LRM 11.4.12.1 string deviation).
llvm::FunctionCallee Backend::str_repl_invalid_fn() {
    return rt_fn("rt_string_repl_invalid", b_.getVoidTy(),
                 { b_.getInt64Ty(), b_.getInt32Ty(), raw_ptr_ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::str_cmp_fn() {
    return rt_fn("rt_string_cmp", b_.getInt32Ty(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_icmp_fn() {
    return rt_fn("rt_string_icmp", b_.getInt32Ty(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_substr_fn() {
    return rt_fn("rt_string_substr", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_upper_fn() {
    return rt_fn("rt_string_toupper", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::enum_name_fn() {
    auto* i32 = b_.getInt32Ty();
    return rt_fn("rt_enum_name", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), i32, i32, raw_ptr_ty(), raw_ptr_ty(),
                   raw_ptr_ty(), i32, i32, i32, raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_lower_fn() {
    return rt_fn("rt_string_tolower", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_putc_fn() {
    return rt_fn("rt_string_putc", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::str_getc_fn() {
    return rt_fn("rt_string_getc", b_.getInt32Ty(), { raw_ptr_ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::str_from_packed_fn() {
    return rt_fn("rt_string_from_packed", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_append_packed_fn() {
    return rt_fn("rt_string_append_packed", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_to_packed_fn() {
    return rt_fn("rt_string_to_packed", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::str_atoi_fn() {
    return rt_fn("rt_string_atoi", b_.getInt32Ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_atohex_fn() {
    return rt_fn("rt_string_atohex", b_.getInt32Ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_atooct_fn() {
    return rt_fn("rt_string_atooct", b_.getInt32Ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_atobin_fn() {
    return rt_fn("rt_string_atobin", b_.getInt32Ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_atoreal_fn() {
    return rt_fn("rt_string_atoreal", b_.getDoubleTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_itoa_fn() {
    return rt_fn("rt_string_itoa", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_hextoa_fn() {
    return rt_fn("rt_string_hextoa", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_octtoa_fn() {
    return rt_fn("rt_string_octtoa", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_bintoa_fn() {
    return rt_fn("rt_string_bintoa", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::str_realtoa_fn() {
    return rt_fn("rt_string_realtoa", b_.getVoidTy(),
                 { raw_ptr_ty(), b_.getDoubleTy(), raw_ptr_ty() });
}

// -- Coroutine frame allocation --

llvm::FunctionCallee Backend::alloc_fn() {
    return rt_fn("rt_alloc", raw_ptr_ty(), { b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::free_fn() {
    return rt_fn("rt_free", b_.getVoidTy(), { raw_ptr_ty() });
}

// -- Run start (the process-global reset seam) --

llvm::FunctionCallee Backend::event_detach_register_fn() {
    return rt_fn("rt_event_detach_register", b_.getVoidTy(),
                 { b_.getInt32Ty(), b_.getInt64Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::event_detach_fire_fn() {
    return rt_fn("rt_event_detach_fire", b_.getInt32Ty(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::event_detach_ready_fn() {
    return rt_fn("rt_event_detach_ready", b_.getInt64Ty(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::event_new_fn() {
    return rt_fn("rt_event_new", b_.getInt64Ty(), {});
}

llvm::FunctionCallee Backend::event_new_elem_fn() {
    return rt_fn("rt_event_new_elem", b_.getInt64Ty(), {});
}

llvm::FunctionCallee Backend::event_timer_new_fn() {
    return rt_fn("rt_event_timer_new", raw_ptr_ty(), { b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::event_timer_take_fn() {
    return rt_fn("rt_event_timer_take", b_.getInt64Ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::event_trig_id_fn() {
    return rt_fn("rt_event_trig_id", b_.getInt32Ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::run_init_fn() {
    return rt_fn("rt_run_init", b_.getVoidTy(), { raw_ptr_ty() });
}

// -- Process control blocks (the `process` class, LRM 9.7) --

llvm::FunctionCallee Backend::proc_alloc_fn() {
    return rt_fn("rt_proc_alloc", raw_ptr_ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::proc_complete_fn() {
    return rt_fn("rt_proc_complete", raw_ptr_ty(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::proc_mark_kill_fn() {
    return rt_fn("rt_proc_mark_kill", raw_ptr_ty(), { raw_ptr_ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::proc_adopt_fn() {
    return rt_fn("rt_proc_adopt", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::proc_thread_done_fn() {
    return rt_fn("rt_proc_thread_done", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::proc_obj_retain_fn() {
    return rt_fn("rt_proc_obj_retain", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::proc_obj_release_fn() {
    return rt_fn("rt_proc_obj_release", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::proc_await_self_fn() {
    return rt_fn("rt_proc_await_self", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::proc_randstate_get_fn() {
    return rt_fn("rt_proc_randstate_get", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::proc_randstate_set_fn() {
    return rt_fn("rt_proc_randstate_set", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty() });
}

// -- Timing wheel --

llvm::FunctionCallee Backend::wheel_init_fn() {
    return rt_fn("rt_wheel_init", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::wheel_deinit_fn() {
    return rt_fn("rt_wheel_deinit", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::oscillation_abort_fn() {
    return rt_fn("rt_oscillation_abort", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::ring_overflow_fn() {
    return rt_fn("rt_ring_overflow", b_.getVoidTy(), { b_.getInt32Ty(), b_.getInt32Ty() });
}

// The two DPI export-task fatals (LRM 35.8). Both take the exported task's
// c_identifier and never return; the thunk follows each with `unreachable`.
llvm::FunctionCallee Backend::dpi_export_task_suspended_fn() {
    return rt_fn("rt_dpi_export_task_suspended", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::dpi_export_task_no_task_frame_fn() {
    return rt_fn("rt_dpi_export_task_no_task_frame", b_.getVoidTy(), { raw_ptr_ty() });
}

// DPI scope management (LRM 35.5.3): enter/leave save and restore the scope around a call.
llvm::FunctionCallee Backend::svdpi_scope_enter_fn() {
    return rt_fn("rt_svdpi_scope_enter", raw_ptr_ty(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::svdpi_scope_leave_fn() {
    return rt_fn("rt_svdpi_scope_leave", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::svdpi_scope_index_fn() {
    return rt_fn("rt_svdpi_scope_index", b_.getInt32Ty(), {});
}

llvm::FunctionCallee Backend::dpi_export_no_scope_fn() {
    return rt_fn("rt_dpi_export_no_scope", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::wheel_now_fn() {
    return rt_fn("rt_wheel_now", b_.getInt64Ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::wheel_schedule_rel_fn() {
    return rt_fn("rt_wheel_schedule_rel", b_.getVoidTy(),
                 { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::wheel_advance_fn() {
    return rt_fn("rt_wheel_advance", b_.getInt32Ty(), { raw_ptr_ty(), raw_ptr_ty() });
}

// -- Deferred nonblocking intra-assignment stores (LRM 9.4.5) --

llvm::FunctionCallee Backend::intra_alloc_fn() {
    return rt_fn("rt_intra_alloc", raw_ptr_ty(), { b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::intra_alloc_rooted_fn() {
    return rt_fn("rt_intra_alloc_rooted", raw_ptr_ty(), { b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::intra_cb_fn() {
    return rt_fn("rt_intra_cb", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::intra_now_fn() {
    return rt_fn("rt_intra_now", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::intra_moment_fn() {
    return rt_fn("rt_intra_moment", b_.getVoidTy(), {});
}

// The runtime rt_intra_total word: records waiting on any ready list.
llvm::Constant* Backend::intra_total_gv() {
    return env_->llmod.getOrInsertGlobal("rt_intra_total", b_.getInt32Ty());
}

llvm::FunctionCallee Backend::intra_ready_base_fn() {
    return rt_fn("rt_intra_ready_base", raw_ptr_ty(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::intra_ready_count_fn() {
    return rt_fn("rt_intra_ready_count", b_.getInt32Ty(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::intra_any_fn() {
    return rt_fn("rt_intra_any", b_.getInt32Ty(), {});
}

llvm::FunctionCallee Backend::intra_release_fn() {
    return rt_fn("rt_intra_release", b_.getVoidTy(), { b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::intra_release_rooted_fn() {
    return rt_fn("rt_intra_release_rooted", b_.getVoidTy(), { b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::intra_reset_fn() {
    return rt_fn("rt_intra_reset", b_.getVoidTy(), {});
}

// -- Inertial continuous-assignment delay (`assign #d lhs = rhs`, LRM 10.3.3) --

// The decide call takes plain 0/1 flags, not value planes, so it is width-agnostic.
llvm::FunctionCallee Backend::inertial_buf_fn() {
    return rt_fn("rt_inertial_buf", raw_ptr_ty(), { b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::inertial_decide_fn() {
    auto* i64 = b_.getInt64Ty();
    return rt_fn("rt_inertial_decide", i64, { b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::inertial_cb_fn() {
    return rt_fn("rt_inertial_cb", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty() });
}

// -- Event-triggered deferred stores (`x <= @e y` / `x <= repeat(N) @e y`) --

llvm::FunctionCallee Backend::intra_event_register_fn() {
    return rt_fn("rt_intra_event_register", b_.getVoidTy(), { b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::intra_event_register_group_fn() {
    return rt_fn("rt_intra_event_register_group", b_.getVoidTy(),
                 { raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::intra_event_fire_fn() {
    return rt_fn("rt_intra_event_fire", b_.getVoidTy(), { b_.getInt32Ty() });
}

// -- DPI-C packed-vector marshalling (LRM 35.5.6) --

llvm::FunctionCallee Backend::dpi_pack_logicvec_fn() {
    auto* p = raw_ptr_ty();
    return rt_fn("rt_dpi_pack_logicvec", b_.getVoidTy(), { p, p, p, b_.getInt32Ty(), p });
}

llvm::FunctionCallee Backend::dpi_unpack_logicvec_fn() {
    auto* p = raw_ptr_ty();
    return rt_fn("rt_dpi_unpack_logicvec", b_.getVoidTy(), { p, b_.getInt32Ty(), p, p, p });
}

// rt_dpi_str_out(rt_string* dst, const char* p, const rt_alloc_site*) — copies a returned C string.
llvm::FunctionCallee Backend::dpi_str_out_fn() {
    auto* p = raw_ptr_ty();
    return rt_fn("rt_dpi_str_out", b_.getVoidTy(), { p, p, p });
}

// -- DPI open arrays (LRM 35.5.6.2) --

// The LLVM struct mirroring the runtime rt_svopen descriptor (Runtime.h):
// { ptr data, i32 left, i32 right, i32 nelem, i32 elem_bytes, i32 elem_width,
// i32 is_logic }. Memoized; must match the C layout exactly.
llvm::StructType* Backend::rt_svopen_ty() {
    if (decls_.rt_svopen_ty == nullptr) {
        auto* i32 = b_.getInt32Ty();
        decls_.rt_svopen_ty = llvm::StructType::create(
          ctx_, { raw_ptr_ty(), i32, i32, i32, i32, i32, i32 }, "clotho.svopen");
    }
    return decls_.rt_svopen_ty;
}

// -- Garbage collector struct mirrors and entry points (src/runtime/Gc.h) --

// rt_gc_map (Gc.h):
// { i64 size, i32 nhandles, i32 nleaves, ptr handles, ptr leaves, ptr finalize,
//   i32 weak_referent, i32 weak_notify, ptr weak_shared }.
llvm::StructType* Backend::gc_map_ty() {
    if (decls_.gc_map_ty == nullptr) {
        decls_.gc_map_ty = llvm::StructType::create(ctx_,
                                              { b_.getInt64Ty(),
                                                b_.getInt32Ty(),
                                                b_.getInt32Ty(),
                                                raw_ptr_ty(),
                                                raw_ptr_ty(),
                                                raw_ptr_ty(),
                                                b_.getInt32Ty(),
                                                b_.getInt32Ty(),
                                                raw_ptr_ty() },
                                              "clotho.gcmap");
    }
    return decls_.gc_map_ty;
}

// rt_gc_roots (Gc.h): { ptr base, i32 nhandles, i32 bytes, ptr offsets, i32 cards, i32 flags,
// i32 ncontainers, i32 reserved, ptr containers }.
llvm::StructType* Backend::gc_roots_ty() {
    if (decls_.gc_roots_ty == nullptr) {
        decls_.gc_roots_ty = llvm::StructType::create(ctx_,
                                                { raw_ptr_ty(),
                                                  b_.getInt32Ty(),
                                                  b_.getInt32Ty(),
                                                  raw_ptr_ty(),
                                                  b_.getInt32Ty(),
                                                  b_.getInt32Ty(),
                                                  b_.getInt32Ty(),
                                                  b_.getInt32Ty(),
                                                  raw_ptr_ty() },
                                                "clotho.gcroots");
    }
    return decls_.gc_roots_ty;
}

// rt_gc_container (Gc.h): { i64 offset, i32 kind, i32 flag, ptr ops }.
// `ops` is the container's OWN descriptor (kind 2 / 3 / 5), so ops->kind equals
// `kind` and ops->inner describes the element -- the convention nested container
// elements already use, which is what lets the collector treat a root entry, a
// class-map leaf and a nested element as one shape.
llvm::StructType* Backend::gc_container_ty() {
    if (decls_.gc_container_ty == nullptr) {
        decls_.gc_container_ty = llvm::StructType::create(
          ctx_, { b_.getInt64Ty(), b_.getInt32Ty(), b_.getInt32Ty(), raw_ptr_ty() },
          "clotho.gccontainer");
    }
    return decls_.gc_container_ty;
}

// rt_gc_frame (Gc.h): { ptr prev, ptr next, ptr base, i64 bytes, i8 ran, i8 open }. Gc.cpp
// asserts the same offsets of the C struct, so a reordering fails in both.
llvm::StructType* Backend::gc_frame_ty() {
    if (decls_.gc_frame_ty == nullptr) {
        decls_.gc_frame_ty = llvm::StructType::create(
          ctx_,
          { raw_ptr_ty(), raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), b_.getInt8Ty(), b_.getInt8Ty() },
          "clotho.gcframe");
    }
    return decls_.gc_frame_ty;
}

// rt_gc_mutator (Gc.h): { ptr cursor, ptr limit, i64 budget_left, i32 reserved, i32 request,
// ptr frames_head }. Generated code reads and writes `request`, `cursor`, `limit`, and
// `frames_head` directly; a field reordering silently corrupts the heap. rt_gc_init
// validates this mirror's layout against the runtime's.
llvm::StructType* Backend::gc_mutator_ty() {
    if (decls_.gc_mutator_ty == nullptr) {
        decls_.gc_mutator_ty = llvm::StructType::create(
          ctx_,
          { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty(), b_.getInt32Ty(), b_.getInt32Ty(),
            raw_ptr_ty() },
          "clotho.gcmutator");
    }
    return decls_.gc_mutator_ty;
}

// rt_gc_config (Gc.h). `full_every`: one full collection per N minor collections;
// 0 lets the runtime's heap-growth heuristic decide.
llvm::StructType* Backend::gc_config_ty() {
    if (decls_.gc_config_ty == nullptr) {
        decls_.gc_config_ty = llvm::StructType::create(
          ctx_,
          { b_.getInt64Ty(), b_.getInt64Ty(), b_.getInt32Ty(), b_.getInt32Ty(),
            b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty(),
            b_.getInt32Ty() },
          "clotho.gcconfig");
    }
    return decls_.gc_config_ty;
}

// -- Garbage collection entry points (Gc.h) --
// Declared on demand: a design that never allocates carries no rt_gc_alloc declaration.
llvm::FunctionCallee Backend::gc_init_fn() {
    return rt_fn("rt_gc_init", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::gc_shutdown_fn() {
    return rt_fn("rt_gc_shutdown", b_.getVoidTy(), {});
}

llvm::FunctionCallee Backend::gc_mutator_fn() {
    return rt_fn("rt_gc_mutator_current", raw_ptr_ty(), {});
}

// A null site means no source statement to name (Gc.h, rt_gc_alloc).
llvm::FunctionCallee Backend::gc_alloc_fn() {
    return rt_fn("rt_gc_alloc", raw_ptr_ty(),
                 { raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::gc_roots_add_fn() {
    return rt_fn("rt_gc_roots_add", b_.getVoidTy(), { raw_ptr_ty() });
}

// NBA shadows that can stage a class handle, scanned conservatively at every collection.
llvm::FunctionCallee Backend::gc_range_add_fn() {
    return rt_fn("rt_gc_range_add", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt64Ty() });
}

// A handle's identity number for use as an associative-array key.
llvm::FunctionCallee Backend::gc_identity_fn() {
    return rt_fn("rt_gc_identity", b_.getInt64Ty(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::gc_identity_object_fn() {
    return rt_fn("rt_gc_identity_object", raw_ptr_ty(), { b_.getInt64Ty() });
}

// The NBA staging queues that can hold a class handle, registered for the collector.
llvm::FunctionCallee Backend::gc_nba_words_add_fn() {
    return rt_fn("rt_gc_nba_words_add", b_.getVoidTy(), { b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::gc_nba_container_add_fn() {
    return rt_fn("rt_gc_nba_container_add", b_.getVoidTy(),
                 { b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

// The container-root ABI (Gc.h): add / remove for frame-local and body-temporary containers.

llvm::FunctionCallee Backend::gc_container_add_fn() {
    return rt_fn("rt_gc_container_add", b_.getVoidTy(),
                 { raw_ptr_ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::gc_container_remove_fn() {
    return rt_fn("rt_gc_container_remove", b_.getVoidTy(), { raw_ptr_ty() });
}

// The out-of-line half of the inlined allocation fast path: the
// current hole cannot satisfy the request, so the runtime refills and allocates,
// and refreshes cursor / limit. Reached
// only on the cold edge emit_gc_alloc_fast branches to.
llvm::FunctionCallee Backend::gc_alloc_slow_fn() {
    return rt_fn("rt_gc_alloc_slow", raw_ptr_ty(),
                 { raw_ptr_ty(), b_.getInt64Ty(), raw_ptr_ty(), raw_ptr_ty() });
}

// Only the slow half is ever emitted: generated code polls
// rt_gc_mutator::request inline (emit_gc_safepoint) and calls this exactly on
// the taken edge, so reaching it means a collection is due. rt_gc_safepoint,
// the polling wrapper, stays in the ABI for the runtime's own call sites and
// the tests and is no longer named by any emitted module.
llvm::FunctionCallee Backend::gc_safepoint_slow_fn() {
    return rt_fn("rt_gc_safepoint_slow", b_.getVoidTy(), {});
}

// The out-of-line half of the inlined write barrier. Generated code
// tests `(gcword & (OLD|LOGGED)) == OLD` inline and calls this only on the taken
// edge, so reaching it means an OLD object has just acquired a reference a young
// collection would otherwise never look at. Idempotent -- it sets LOGGED -- so a
// hot object costs the call once per collection cycle, not once per store.
llvm::FunctionCallee Backend::gc_remember_fn() {
    return rt_fn("rt_gc_remember", b_.getVoidTy(), { raw_ptr_ty() });
}

// rt_gc_note_ref_store (Gc.h): a handle is being stored through a `ref` formal's place.
// (address, witness chain, bytes stored).
llvm::FunctionCallee Backend::gc_note_ref_store_fn() {
    return rt_fn("rt_gc_note_ref_store", b_.getVoidTy(), { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty() });
}

// rt_gc_frame_ran (Gc.h): the cold half of the resume hook. (frame node)
llvm::FunctionCallee Backend::gc_frame_ran_fn() {
    return rt_fn("rt_gc_frame_ran", b_.getVoidTy(), { raw_ptr_ty() });
}

// rt_gc_note_state_store (Gc.h): the cold half of the inline card test of a store into design
// state. (address, bytes stored).
llvm::FunctionCallee Backend::gc_note_state_store_fn() {
    return rt_fn("rt_gc_note_state_store", b_.getVoidTy(), { raw_ptr_ty(), b_.getInt64Ty() });
}

// -- Functional coverage struct mirrors and entry points (src/runtime/Coverage.h) --

llvm::StructType* Backend::cover_range_ty() {
    if (decls_.cover_range_ty == nullptr) {
        decls_.cover_range_ty = llvm::StructType::create(ctx_, { b_.getInt64Ty(), b_.getInt64Ty() }, "clotho.coverrange");
    }
    return decls_.cover_range_ty;
}

llvm::StructType* Backend::cover_bin_ty() {
    if (decls_.cover_bin_ty == nullptr) {
        decls_.cover_bin_ty = llvm::StructType::create(
          ctx_, { raw_ptr_ty(), b_.getInt32Ty(), b_.getInt32Ty(), raw_ptr_ty() }, "clotho.coverbin");
    }
    return decls_.cover_bin_ty;
}

llvm::StructType* Backend::cover_point_ty() {
    if (decls_.cover_point_ty == nullptr) {
        decls_.cover_point_ty = llvm::StructType::create(ctx_,
                                                   { raw_ptr_ty(),
                                                     raw_ptr_ty(),
                                                     b_.getInt32Ty(),
                                                     raw_ptr_ty(),
                                                     b_.getInt32Ty(),
                                                     b_.getInt32Ty(),
                                                     b_.getInt32Ty(),
                                                     b_.getInt32Ty(),
                                                     b_.getInt32Ty(),
                                                     b_.getInt32Ty(),
                                                     raw_ptr_ty(),
                                                     raw_ptr_ty(),
                                                     b_.getInt32Ty(),
                                                     b_.getInt32Ty() },
                                                   "clotho.coverpoint");
    }
    return decls_.cover_point_ty;
}

llvm::StructType* Backend::cover_type_ty() {
    if (decls_.cover_type_ty == nullptr) {
        decls_.cover_type_ty = llvm::StructType::create(ctx_,
                                                  { raw_ptr_ty(),
                                                    raw_ptr_ty(),
                                                    b_.getInt32Ty(),
                                                    raw_ptr_ty(),
                                                    b_.getInt32Ty(),
                                                    b_.getInt32Ty(),
                                                    b_.getInt32Ty(),
                                                    b_.getInt32Ty(),
                                                    b_.getInt32Ty(),
                                                    raw_ptr_ty(),
                                                    raw_ptr_ty(),
                                                    raw_ptr_ty(),
                                                    b_.getInt32Ty() },
                                                  "clotho.covertype");
    }
    return decls_.cover_type_ty;
}

llvm::StructType* Backend::cover_config_ty() {
    if (decls_.cover_config_ty == nullptr) {
        decls_.cover_config_ty = llvm::StructType::create(ctx_,
                                                    { raw_ptr_ty(),
                                                      b_.getInt32Ty(),
                                                      b_.getInt32Ty(),
                                                      b_.getInt32Ty(),
                                                      b_.getInt32Ty(),
                                                      b_.getInt32Ty(),
                                                      raw_ptr_ty() },
                                                    "clotho.coverconfig");
    }
    return decls_.cover_config_ty;
}

// -- Functional coverage entry points (src/runtime/Coverage.h) --------------
// Declared on demand like the collector's, so a design with no covergroup
// carries none of them and rt_cover_init is never called.
llvm::FunctionCallee Backend::cover_init_fn() {
    return rt_fn("rt_cover_init", b_.getVoidTy(), { raw_ptr_ty() });
}

llvm::FunctionCallee Backend::cover_new_fn() {
    return rt_fn("rt_cover_new", b_.getInt64Ty(),
                 { b_.getInt32Ty(), b_.getInt64Ty(), raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::cover_ctx_fn() {
    return rt_fn("rt_cover_ctx", b_.getInt64Ty(), { b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::cover_first_fn() {
    return rt_fn("rt_cover_first", b_.getInt64Ty(), { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::cover_next_fn() {
    return rt_fn("rt_cover_next", b_.getInt64Ty(), { b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::cover_hit_fn() {
    return rt_fn("rt_cover_hit", b_.getVoidTy(),
                 { b_.getInt64Ty(), b_.getInt32Ty(), b_.getInt64Ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::cover_start_fn() {
    return rt_fn("rt_cover_start", b_.getVoidTy(), { b_.getInt64Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::cover_start_point_fn() {
    return rt_fn("rt_cover_start_point", b_.getVoidTy(), { b_.getInt64Ty(), b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::cover_opt_set_fn() {
    return rt_fn("rt_cover_opt_set", b_.getVoidTy(),
                 { b_.getInt64Ty(), b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::cover_opt_get_fn() {
    return rt_fn("rt_cover_opt_get", b_.getInt64Ty(), { b_.getInt64Ty(), b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::cover_opt_set_str_fn() {
    return rt_fn("rt_cover_opt_set_str", b_.getVoidTy(),
                 { b_.getInt64Ty(), b_.getInt32Ty(), b_.getInt32Ty(), raw_ptr_ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::cover_opt_get_str_fn() {
    return rt_fn("rt_cover_opt_get_str", b_.getVoidTy(),
                 { raw_ptr_ty(), b_.getInt64Ty(), b_.getInt32Ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::cover_type_opt_set_fn() {
    return rt_fn("rt_cover_type_opt_set", b_.getVoidTy(),
                 { b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::cover_type_opt_get_fn() {
    return rt_fn("rt_cover_type_opt_get", b_.getInt64Ty(), { b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::cover_type_opt_set_str_fn() {
    return rt_fn("rt_cover_type_opt_set_str", b_.getVoidTy(),
                 { b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty(), raw_ptr_ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::cover_type_opt_get_str_fn() {
    return rt_fn("rt_cover_type_opt_get_str", b_.getVoidTy(),
                 { raw_ptr_ty(), b_.getInt32Ty(), b_.getInt32Ty(), b_.getInt32Ty(), raw_ptr_ty() });
}

llvm::FunctionCallee Backend::cover_set_name_fn() {
    return rt_fn("rt_cover_set_inst_name", b_.getVoidTy(),
                 { b_.getInt64Ty(), raw_ptr_ty(), b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::cover_inst_query_fn(const char* name, llvm::Type* ret) {
    return rt_fn(name, ret, { b_.getInt64Ty() });
}

llvm::FunctionCallee Backend::cover_point_query_fn(const char* name, llvm::Type* ret) {
    return rt_fn(name, ret, { b_.getInt64Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::cover_type_query_fn(const char* name, llvm::Type* ret) {
    return rt_fn(name, ret, { b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::cover_type_point_query_fn(const char* name, llvm::Type* ret) {
    return rt_fn(name, ret, { b_.getInt32Ty(), b_.getInt32Ty() });
}

llvm::FunctionCallee Backend::cover_design_coverage_fn() {
    return rt_fn("rt_cover_design_coverage", b_.getDoubleTy(), {});
}
} // namespace clotho::ir::backend
