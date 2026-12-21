// What emission declares on first use and reuses after: the LLVM mirrors of
// runtime ABI structs, and the design-wide globals, helper functions and
// constants the backend creates once. Each is created and memoized by the
// Backend method that names it.

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <ankerl/unordered_dense.h>

#include <llvm/IR/Constant.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/Module.h>

namespace clotho::ir::backend {

struct RuntimeDecls {
    llvm::StructType* rt_svopen_ty = nullptr;

    // The one per-target table the remote `disable` form needs (LRM 9.6.2), lazily
    // created in the root unit and indexed by target id: the head of the list of
    // activations currently inside that block, or running that task.
    llvm::GlobalVariable*   disable_head_gv  = nullptr;

    // The static per-process control blocks (LRM 9.7): one array element per
    // process, at a constant address, with the starting state carried by the
    // initializer. A fork child's block comes from the runtime pool instead.
    llvm::GlobalVariable*   proc_pcb_gv      = nullptr;

    llvm::ArrayType*        proc_pcb_arr_ty  = nullptr;

    // The borrowed path handle of each instance (inst_path_global), by anchor.
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> inst_path_gvs;

    // DPI caller identity across a native C frame (LRM 35.8), lazily created by
    // dpi_caller_gv and written with save/restore around every import-TASK call
    // (lower_dpi_call). An export FUNCTION thunk needs none of this -- C drove that
    // call, so there is no calling thread -- but an export TASK runs on behalf of
    // the process that entered the import task, and that process's identity has to
    // cross the C frame somehow. A global is enough because exactly one of
    // {simulation stack, C} runs at a time in T1, and save/restore handles the
    // nesting an exported task calling another import task creates.
    //
    // in_import_task is the one that is ALWAYS emitted once the design has DPI
    // tasks: it answers 35.8's legality question ("is the innermost DPI frame a
    // task?"), which is not conditional on whether the design happens to mention
    // `process`. The other three carry ABI arguments and so are gated on exactly
    // the conditions that put those arguments in the task signature.
    llvm::GlobalVariable* dpi_in_task_gv     = nullptr; // i8: an import-task frame is live

    llvm::GlobalVariable* dpi_caller_proc_gv = nullptr; // ptr: calling thread's PCB

    llvm::GlobalVariable* dpi_caller_home_gv = nullptr; // i8: calling thread's home region

    llvm::GlobalVariable* dpi_caller_rng_gv  = nullptr; // ptr: calling thread's RNG state

    // The root function that registers the design's dump variables, built on first use.
    llvm::Function* vcd_register_fn = nullptr;

    llvm::GlobalVariable* program_live_gv = nullptr;

    // [ninst x i32] live-`initial` counters and [ninst x pcb] termination roots,
    // both created on first use by a program body that can have descendants.
    llvm::GlobalVariable* program_inst_live_gv     = nullptr;

    llvm::ArrayType*      program_inst_live_arr_ty = nullptr;

    llvm::GlobalVariable* program_root_gv          = nullptr;

    llvm::ArrayType*      program_root_arr_ty      = nullptr;

    // Per-group generation globals of a group that belongs to no instance, created
    // lazily; an instance's groups keep theirs in its record (Anchor::ctx_defer_base).
    std::vector<llvm::GlobalVariable*> defer_gen_gv;

    // The ptr global holding the running thread's report generation (gen_global).
    llvm::GlobalVariable* gen_gv = nullptr;

    // The shared static scans (static_scan_fn) per LLVM module and shape.
    std::map<std::tuple<llvm::Module*, bool, uint32_t>, llvm::Function*> static_scan_fns;

    // bound_notify_fn per LLVM module, port layout and joined wake bits (need, all).
    std::map<std::tuple<llvm::Module*, llvm::StructType*, uint32_t, uint32_t>, llvm::Function*> bound_notify_fns;

    // bound_store_fn per LLVM module, port layout, plane count and joined wake bits.
    std::map<std::tuple<llvm::Module*, llvm::StructType*, bool, uint32_t, uint32_t>, llvm::Function*> bound_store_fns;

    // The constants the trace emits, once per module: a control by (kind, location), a string by
    // its text.
    std::map<std::tuple<const llvm::Module*, uint32_t, std::string>, llvm::Constant*> trace_controls;

    std::map<std::pair<const llvm::Module*, std::string>, llvm::Constant*>            trace_strings;

    // The nonblocking statements' records: by module, location, target name, flags, and the two
    // plane widths.
    std::map<std::tuple<const llvm::Module*, std::string, const llvm::Constant*, uint32_t, uint32_t, uint32_t>, llvm::Constant*>
      trace_nba_sites;

    // The records of the brackets' writes (by module, location, name and path) and the shape of each
    // signal's storage, per module.
    std::map<std::tuple<const llvm::Module*, std::string, const llvm::Constant*, uint32_t>, llvm::Constant*>
      trace_change_sites;

    std::map<std::pair<const llvm::Module*, uint32_t>, llvm::Constant*> trace_shapes;

    // The shared timer callback (pushes a woken handle onto the active queue),
    // built once per module.
    llvm::Function*                     enqueue_fn        = nullptr;

    // JIT-local forwarders for the two native wheel-expiry callbacks; see
    // native_cb_trampoline.
    llvm::Function*                     intra_cb_tramp    = nullptr;

    llvm::Function*                     inertial_cb_tramp = nullptr;

    llvm::Function*                     active_next_fn    = nullptr;

    llvm::GlobalVariable*               pend_record_gv     = nullptr;

    // Per-`expect` waiter queues (LRM 16.17), keyed by flat monitor index and
    // created on demand by expect_queue: `{ i32 count, [cap x ptr] parked handles }`,
    // one root global each. Same shape as the inactive batch -- push at the top,
    // drain the whole thing -- because an expect's cohort is drained in one go and
    // never partially. A unit's code never names one: the instance's record holds
    // the address of each queue of its own (Anchor::ctx_expect_base), the handles
    // start 8 bytes in (expect_handles_offset), and `cap` is no number the code
    // holds.
    //
    // Sized like the rings, and the same bound justifies it exactly: a process can
    // be parked on at most one `expect` at a time, so one slot per process is
    // enough for every waiter one monitor can hold.
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> expect_queue;

    // The design's single detached `->> #d e` on-expiry thunk (clotho.ev_delay).
    // One rather than one-per-event: the timer node carries the handle.
    llvm::Function*                                    event_delay_thunk = nullptr;

    // `clotho.run_once(table, count, wheel)` (run_once_fn).
    llvm::Function* run_once_fn = nullptr;

    // Memoized `%clotho.string` handle slot type.
    llvm::StructType* str_slot_ty = nullptr;

    // Memoized class object-body StructType per Kind::Class Ref (see class_body_ty).
    ankerl::unordered_dense::map<uint32_t, llvm::StructType*> class_body_ty;

    // Memoized `%clotho.dynarr` handle slot type ({ ptr data, i64 len }).
    llvm::StructType* dynarr_slot_ty = nullptr;

    // Memoized rt_elem_leaf mirror type ({ i64 offset, ptr ops }).
    llvm::StructType* elem_leaf_ty = nullptr;

    // Memoized `%clotho.queue` handle slot type ({ ptr base, i64 head, len, cap }).
    llvm::StructType* queue_slot_ty = nullptr;

    // Memoized `%clotho.assoc` handle slot type ({ ptr impl }).
    llvm::StructType* assoc_slot_ty = nullptr;

    llvm::StructType* elem_ops_ty = nullptr;

    // Memoized rt_gc_* ABI mirrors (src/runtime/Gc.h); null until first asked for.
    llvm::StructType* gc_map_ty     = nullptr;

    llvm::StructType* gc_roots_ty   = nullptr;

    llvm::StructType* gc_frame_ty   = nullptr;

    // The coverage model's four record types plus its config (Coverage.h).
    llvm::StructType* cover_range_ty  = nullptr;

    llvm::StructType* cover_bin_ty    = nullptr;

    llvm::StructType* cover_point_ty  = nullptr;

    llvm::StructType* cover_type_ty   = nullptr;

    llvm::StructType* cover_config_ty = nullptr;

    // rt_gc_container (Gc.h), the container-root ABI.
    llvm::StructType* gc_container_ty = nullptr;

    llvm::StructType* gc_config_ty  = nullptr;

    llvm::StructType* gc_mutator_ty = nullptr;
};

} // namespace clotho::ir::backend
