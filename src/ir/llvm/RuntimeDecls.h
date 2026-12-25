// What emission declares on first use and reuses after: the LLVM mirrors of
// runtime ABI structs, and the design-wide globals, helper functions and
// constants the backend creates once.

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

#include "ir/plan/StorageLayout.h"

namespace clotho::ir::backend {

// The LLVM form of a FieldLayout: a packed struct with each gap spelled out as a byte array, so
// that LLVM has no offset to choose. A field's element is past its own number by the gaps
// before it.
struct StorageStruct {
    FieldLayout              layout;
    std::vector<llvm::Type*> elements; // until the type is made
    std::vector<uint32_t>    element_of;

    // The element of the new field.
    uint32_t add(Extent extent, llvm::Type* type);
    void     pad(uint64_t bytes, llvm::LLVMContext& ctx);
};

// The functions of root that evaluate event nets (sched/EventNets.cpp).
struct EventNetFns {
    llvm::Function* visit   = nullptr; // (wake): an operand of the net changed
    llvm::Function* release = nullptr; // (): evaluates the nets held since the last hold
};

struct RuntimeDecls {
    // Every type made by Emitter::storage_struct.
    ankerl::unordered_dense::segmented_map<const llvm::StructType*, StorageStruct> storage;

    llvm::StructType* rt_svopen_ty = nullptr;

    // The per-target disable table (LRM 9.6.2), indexed by target id.
    llvm::GlobalVariable*   disable_head_gv  = nullptr;
    // Static per-process control blocks (LRM 9.7), one per process at a constant address.
    // Fork children get theirs from the runtime pool.
    llvm::GlobalVariable*   proc_pcb_gv      = nullptr;

    llvm::ArrayType*        proc_pcb_arr_ty  = nullptr;

    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> inst_path_gvs;
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> inst_hier_path_gvs;

    // DPI caller identity globals (LRM 35.8), save/restored around every import-task call.
    // `dpi_in_task_gv` answers 35.8's legality question for any design with DPI tasks.
    // The other three carry ABI arguments and are gated on what the import-task signature needs.
    llvm::GlobalVariable* dpi_in_task_gv     = nullptr; // i8: an import-task frame is live

    llvm::GlobalVariable* dpi_caller_proc_gv = nullptr; // ptr: calling thread's PCB

    llvm::GlobalVariable* dpi_caller_home_gv = nullptr; // i8: calling thread's home region

    llvm::GlobalVariable* dpi_caller_rng_gv  = nullptr; // ptr: calling thread's RNG state

    llvm::Function* vcd_register_fn = nullptr;

    llvm::GlobalVariable* program_live_gv = nullptr;

    // Live-initial counter array [ninst x i32] and termination-root array [ninst x pcb].
    llvm::GlobalVariable* program_inst_live_gv     = nullptr;

    llvm::ArrayType*      program_inst_live_arr_ty = nullptr;

    // Per program instance, the control blocks of its `initial`s.
    llvm::GlobalVariable* program_initials_gv = nullptr;

    // Per-group generation globals of a group that belongs to no instance, created
    // lazily; an instance's groups keep theirs in its record (RecordPart::DeferGeneration).
    std::vector<llvm::GlobalVariable*> defer_gen_gv;

    // The running thread's report generation (gen_global).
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

    // The shared timer callback, built once per module.
    llvm::Function*                     enqueue_fn        = nullptr;

    // JIT-local forwarders for the two native wheel-expiry callbacks.
    llvm::Function*                     intra_cb_tramp    = nullptr;

    llvm::Function*                     inertial_cb_tramp = nullptr;

    llvm::Function*                     active_next_fn    = nullptr;

    EventNetFns event_net_fns;

    llvm::GlobalVariable*               pend_record_gv     = nullptr;

    // Per-`expect` waiter queues (LRM 16.17): `{ i32 count, [cap x ptr] parked handles }`,
    // keyed by flat monitor index. A process parks on at most one `expect` at a time, so
    // one slot per process is enough.
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> expect_queue;

    // One thunk for all detached `->> #d e` events (clotho.ev_delay); the timer node carries the handle.
    llvm::Function*                                    event_delay_thunk = nullptr;

    llvm::Function* run_once_fn = nullptr;

    llvm::StructType* pcb_ty = nullptr;

    llvm::StructType* event_obj_ty = nullptr;

    llvm::StructType* str_slot_ty = nullptr;

    llvm::StructType* dynarr_slot_ty = nullptr;

    llvm::StructType* elem_leaf_ty = nullptr;

    llvm::StructType* scalar_ty = nullptr;

    llvm::StructType* queue_slot_ty = nullptr;

    llvm::StructType* assoc_slot_ty = nullptr;

    llvm::StructType* elem_ops_ty = nullptr;

    llvm::StructType* key_field_ty = nullptr;
    llvm::StructType* key_table_ty = nullptr;

    llvm::StructType* gc_map_ty     = nullptr;

    llvm::StructType* gc_roots_ty   = nullptr;

    llvm::StructType* gc_frame_ty   = nullptr;

    llvm::StructType* cover_range_ty  = nullptr;

    llvm::StructType* cover_bin_ty    = nullptr;

    llvm::StructType* cover_point_ty  = nullptr;

    llvm::StructType* cover_type_ty   = nullptr;

    llvm::StructType* cover_config_ty = nullptr;

    llvm::StructType* gc_container_ty = nullptr;

    llvm::StructType* gc_config_ty  = nullptr;

    llvm::StructType* gc_mutator_ty = nullptr;
};

} // namespace clotho::ir::backend
