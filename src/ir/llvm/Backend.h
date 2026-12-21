#pragma once

#include "ir/DesignQueries.h"
#include "ir/LlvmBackend.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <chrono>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <ankerl/unordered_dense.h>

#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>

#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/MDBuilder.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/ModuleSlotTracker.h>
#include <llvm/IR/Type.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Linker/Linker.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Target/TargetOptions.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/Transforms/Utils/Local.h>

#include "ir/Analysis.h"
#include "ir/InternPool.h"
#include "ir/Ir.h"
#include "ir/TypeModel.h"
#include "ir/Typing.h"
#include "ir/llvm/Frame.h"
#include "ir/llvm/LValue.h"
#include "ir/llvm/Plane.h"
#include "ir/llvm/RuntimeDecls.h"
#include "ir/llvm/RuntimeTypes.h"
#include "ir/llvm/StateLayout.h"
#include "runtime/Gc.h"
#include "runtime/Runtime.h"
#include "runtime/Trace.h"

namespace clotho::ir::backend {

struct BackendError {
    std::string message;
    // Invalid for a whole-design guard, which has no construct to point at.
    SourceSpan span{};
};

struct ModuleEnv {
    llvm::Module& llmod;
    // True for the module that defines every design-wide global.
    bool is_root = false;
    // Identity mappings are not stored (sym returns the definition directly).
    ankerl::unordered_dense::map<llvm::GlobalValue*, llvm::GlobalValue*> decls;
    ankerl::unordered_dense::map<uint32_t, llvm::Constant*> elem_ops;
    ankerl::unordered_dense::map<uint32_t, llvm::ConstantStruct*> elem_ops_inits;
    ankerl::unordered_dense::map<uint32_t, llvm::Constant*> elem_ops_kernels;
    std::map<std::vector<uint64_t>, llvm::Constant*> elem_ops_layouts;
    llvm::GlobalVariable* str_sink  = nullptr;
    llvm::GlobalVariable* str_empty = nullptr;
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> handle_sinks;
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> agg_sinks;
};

// The runtime function `f`, an rt_* function a runtime header declares, declared in the module
// being emitted with the type of its C declaration. For use in Backend members.
#define RUNTIME_FN(f) rt<&f>(#f)

class Backend {
public:
    Backend(const Module& mod, llvm::LLVMContext& ctx, llvm::Module& llmod, const SimulationConfig& config,
            const LocResolver& resolve)
      : mod_(mod)
      , ctx_(ctx)
      , root_env_(std::make_unique<ModuleEnv>(llmod))
      , env_(root_env_.get())
      , b_(ctx)
      , config_(config)
      , resolve_(resolve) {
        root_env_->is_root = true;
    }

    std::vector<std::unique_ptr<llvm::Module>> take_unit_modules();
    feedback::Map take_feedback() {
        return std::move(feedback_);
    }

    std::vector<SwapEntry> take_swap_entries() {
        return std::move(swap_entries_);
    }

    stability::Layout take_stability() {
        return std::move(stability_);
    }

    void run();

    void build_sched_flags();

    llvm::IntegerType* sched_word_ty();

    // `member`: 0 = wake word, 1 = static-subscription handle.
    llvm::Constant* sched_wake_ptr(uint32_t k, uint32_t member);

    llvm::Constant* sched_flag_ptr(uint32_t k);

    // `{ i64 wake word, ptr handle, ptr entry, ptr record }`, the element of clotho.wake.
    llvm::StructType* wake_ty();

    llvm::Value* wake_slot_value(uint32_t m);

private:
    // -- Cross-unit symbol references --

    llvm::Function* sym(llvm::Function* f);
    llvm::GlobalVariable* sym(llvm::GlobalVariable* g);

    // The id as an IR value: from the record of the owning instance, or an immediate when
    // no record describes the signal (code outside a group, signal of no instance).
    llvm::Value* id_value(Signal sig, IdFamily family, uint32_t id);

    llvm::Value* arr_id_value(Signal sig);

    llvm::Value* agg_id_value(Signal sig);

    llvm::Value* handle_id_value(Signal sig);

    llvm::Value* str_id_value(Signal sig);

    llvm::Value* intra_id_value(Signal sig);

    llvm::Value* trigger_id_value(Signal sig, uint32_t edge);

    void assign_id_fields();

    ModuleEnv& unit_env(const Anchor& a);

    // Every site that decides where an instance's group, subroutine or entry goes asks here,
    // so callers and callees agree on the module.
    ModuleEnv* home_env(uint32_t a);

    ModuleEnv& scratch_env(llvm::Module& scratch, const ModuleEnv& real);

    class InRoot {
    public:
        explicit InRoot(Backend& b)
          : b_(b)
          , saved_(b.env_) {
            b.env_ = b.root_env_.get();
        }
        ~InRoot() {
            b_.env_ = saved_;
        }
        InRoot(const InRoot&)            = delete;
        InRoot& operator=(const InRoot&) = delete;

    private:
        Backend&   b_;
        ModuleEnv* saved_;
    };

    std::string unit_symbol(const Anchor& a) const;

    // -- LLVM type helpers --

    llvm::IntegerType* int_ty(uint32_t width) const;
    llvm::ConstantInt* zero(uint32_t width) const;
    llvm::ConstantInt* ones(uint32_t width) const;
    llvm::ConstantInt* x_mm(uint32_t width) const;

    llvm::ConstantInt* init_z_plane(const SignalSlot& s) const;

    llvm::Value* cast(llvm::Value* v, uint32_t to, bool sign);

    // -- State types --

    llvm::StructType* slot_type(uint32_t width, bool four_state, bool has_z);

    llvm::StructType* str_slot_ty();

    llvm::Constant* str_empty_const();

    void emit_str_init(llvm::Value* slot);

    uint32_t handle_epoch_field(Ref type) const;

    bool is_dynarr_type(Ref type) const;

    bool is_assoc_type(Ref type) const;

    struct DynElem {
        llvm::StructType* slot_ty    = nullptr;
        uint32_t          width      = 0;
        bool              four_state = false;
        bool              has_z      = false;
        bool is_string = false;
        bool is_handle = false;
        bool        is_agg = false;
        llvm::Type* agg_ty = nullptr;
        Ref         elem_type{};
    };
    DynElem elem_desc(Ref elem_type);
    DynElem dynarr_elem(Ref array_type);

    uint64_t dynarr_stride(const DynElem& e);

    struct ContainerFmt {
        int32_t  is_queue  = 0;
        int32_t  kind      = 0;
        uint32_t width     = 0;
        uint32_t is_signed = 0;
        uint32_t four      = 0;
        uint32_t has_z     = 0;
        uint32_t z_off     = 0;
        uint64_t stride    = 0;
    };
    ContainerFmt container_fmt(Ref container_type);

    // -- Garbage collection: rt_gc_* ABI mirrors (field order must match C) --
    // `prev` is field 0; emit_gc_frame_link stores through the node pointer directly.
    static constexpr unsigned kGcFramePrev  = 0;
    static constexpr unsigned kGcFrameNext  = 1;
    static constexpr unsigned kGcFrameBase  = 2;
    static constexpr unsigned kGcFrameBytes = 3;
    static constexpr unsigned kGcFrameRan   = 4;
    static constexpr unsigned kGcFrameOpen  = 5;

    uint32_t gc_frame_off(unsigned field);

    enum class GcMutField : unsigned {
        Cursor     = 0,
        Limit      = 1,
        BudgetLeft = 2,
        Reserved   = 3,
        Request    = 4,
        FramesHead = 5,
    };

    int32_t gc_mutator_bytes();

    uint32_t gc_mut_off(GcMutField f);

    llvm::Value* gc_mut_ptr(GcMutField f, const char* nm);

    int32_t gc_mutator_request_offset();

    llvm::Constant* agg_proto_const(Ref type, llvm::Type* storage);

    llvm::GlobalVariable* agg_proto_global(Ref type);

    llvm::Constant* elem_proto_const(const DynElem& e);

    void collect_elem_leaves(Ref type, uint64_t base, llvm::Type* storage, std::vector<llvm::Constant*>& out);

    llvm::Constant* gc_offsets_global(const std::vector<uint32_t>& offsets,
                                      const std::string&           nm);

    bool key_shape(Ref type, std::vector<uint32_t>& out, size_t& last_skip);

    std::vector<uint32_t> assoc_key_shape(Ref assoc_type);

    bool assoc_key_is_class_handle(Ref assoc_type);

    std::vector<uint32_t> elem_handle_offsets(Ref elem_type, const DynElem& e);

    llvm::ConstantStruct* elem_ops_init(Ref elem_type);
    llvm::Constant*       elem_ops_for(Ref elem_type);
    llvm::Constant*       elem_ops_global(Ref container_type);

    llvm::Constant* queue_elem_ops(Ref elem_type);
    llvm::Function* elem_copy_kernel(const llvm::Constant* ops);
    llvm::Function* elem_destroy_kernel(const llvm::Constant* ops);
    void emit_elem_init(const llvm::Constant* ops, llvm::Value* p);
    void emit_elem_copy(const llvm::Constant* ops, llvm::Value* dst, llvm::Value* src, llvm::Value* site);
    void emit_elem_copy_aggregate(const llvm::Constant* ops, llvm::Value* dst, llvm::Value* src, llvm::Value* site);
    void emit_elem_deinit(const llvm::Constant* ops, llvm::Value* p);
    llvm::Value* elem_byte_ptr(llvm::Value* base, uint64_t offset);
    llvm::Value* emit_leaf_loop(
      const llvm::GlobalVariable* table,
      uint32_t                    nleaves,
      llvm::Value*                carried_init,
      const std::function<llvm::Value*(llvm::Value* offset, llvm::Value* leaf_ops, llvm::Value* carried)>& body);
    void emit_leaf_dispatch(const std::vector<const llvm::GlobalVariable*>&         types,
                            llvm::Value*                                            leaf_ops,
                            const std::function<void(const llvm::GlobalVariable*)>& arm);

    // `kind` values (LRM 7.12.2): 0 unsigned integral, 1 signed, 2 real, 3 unsigned 4-state,
    // 4 signed 4-state. 4-state kinds are separate so a 2-state element avoids a plane test.
    struct SortDesc {
        uint32_t kind;
        uint32_t width;
    };
    SortDesc dynarr_sort_desc(Ref array_type) const;

    bool is_queue_type(Ref type) const;

    bool is_handle_type(Ref type) const;
    llvm::StructType* handle_slot_ty(Ref type);
    void emit_handle_assign(llvm::Value* dst, llvm::Value* src, Ref type,
                            const SourceText& at = SourceText{ .where = "<unknown>" }, std::string_view name = {});
    void emit_handle_delete(llvm::Value* handle, Ref type);
    llvm::Value* handle_sink_global(Ref elem_type);

    llvm::Value* lv_handle_ptr(const Guarded& lv, HandleUse use);

    void notify_container_mutation(const LValueInfo& lv);

    void service_signal_container_mutation(Signal sig);

    void fire_prop_notifier(const LValueInfo& lv, Edge edge);

    llvm::Constant* chg_shared_slot(uint32_t k);

    bool str_signal_waited(const LValueInfo& lv) const;

    llvm::Value* str_chg_snapshot(const Guarded& lv);

    void str_chg_after(const Guarded& lv, llvm::Value* snap);

    bool is_string_type(Ref type) const;

    Ref leaf_type(Ref type) const;

    uint32_t array_leaf_count(Ref type) const;

    bool contains_struct(Ref type) const;

    bool is_agg_abi(Ref type) const;

    bool needs_agg_storage(Ref type) const;

    bool has_heap_leaf(Ref type) const;

    uint32_t array_dim(const Type& t) const;

    llvm::StructType* agg_leaf_slot_ty(Ref type);

    llvm::Type* agg_storage_ty(Ref type);

    uint32_t class_header_words(Ref class_ref) const;

    llvm::StructType* class_body_ty(Ref class_ref);

    llvm::StructType* class_desc_ty(size_t slots);

    uint32_t iface_bitmap_words() const;

    unsigned desc_map_field() const;
    unsigned desc_vtable_field() const;

    int64_t desc_field_vptr_offset(unsigned field);

    int32_t gc_map_vptr_offset();

    llvm::GlobalVariable* class_desc_global(Ref class_ref);

    uint32_t class_depth(Ref class_ref) const;

    llvm::Constant* class_vptr(Ref class_ref);

    llvm::Constant* null_object_global();

    // -- Per-class trace map -------------------------------------------------

    void collect_class_handles(Ref type, uint64_t base, llvm::Type* storage,
                               std::vector<uint32_t>& out);

    bool holds_gc_container(Ref type);

    std::vector<uint32_t> class_handle_offsets(Ref class_ref);

    std::vector<llvm::Constant*> class_elem_leaves(Ref class_ref);

    llvm::Constant* class_finalizer_fn(Ref class_ref);

    llvm::Constant* class_gc_map_global(Ref class_ref);

    uint64_t gc_object_bytes(Ref class_ref);

    // -- Container roots --
    // Class-property containers are not roots; they are reached via the owning object's rt_gc_map.

    struct GcContainer {
        uint64_t offset;
        Ref      type;
        uint32_t flag = 0;
    };

    void collect_gc_containers(Ref type, uint64_t base, llvm::Type* storage,
                               std::vector<GcContainer>& out);

    uint32_t gc_container_kind(Ref container_type);

    void emit_gc_nba_queues();

    enum class GcRootOp : uint8_t { Add, Remove };
    void emit_gc_container_roots(GcRootOp op, Ref type, llvm::Value* base,
                                 llvm::Type* storage);

    void emit_class_body_init(Ref class_ref, llvm::Value* body_ptr);

    void emit_agg_storage_copy(llvm::Value* dst, llvm::Value* src, Ref type);
    void fill_agg_leaf(LValueInfo& lv, Ref leaf_type);

    void collect_static_leaves(Ref type, std::vector<uint32_t>& path, std::vector<AggLeaf>& out);

    bool is_leaf_type(Ref type) const;

    Guarded agg_member(Guarded lv, Ref struct_type, uint32_t field_index);

    Guarded agg_elem(Guarded lv, Ref array_type, uint32_t pos);

    void scope_type(const InstanceScope& scope, std::vector<bool>& claimed, const std::string& hier);
    void build_scope_struct(const InstanceScope& scope, uint32_t aid);
    void relayout_local_nets();
    bool slot_dropped(const SignalSlot& s) const;

    void join_twin_slots();

    void collect_vif_nba();

    void spread_by_definition(std::vector<bool>& mark);

    void collect_vif_waits();

    void build_state_types();

    struct NbaTarget {
        Signal sig;
        bool   whole;
    };
    NbaTarget nba_target(const Ir& ir, Index lv) const;

    static bool lvalue_has_dynamic_select(const Ir& ir, Index lv);

    static bool lvalue_has_subselect(const Ir& ir, Index lv);

    static bool lvalue_has_elem_select(const Ir& ir, Index lv);

    bool lvalue_is_string_place(const Ir& ir, Index lv) const;

    Ref lvalue_place_type(const Ir& ir, Index lv) const;

    void classify_intra_target(const Ir& ir, Index lv_idx, const NbaTarget& t);

    void classify_ordered_plain(const Ir& ir);

    void nba_classify_ir(const Ir& ir);

    void nba_classify();

    const SignalSlot& slot_of(Signal s) const;

    llvm::Value* storage_ptr(const SignalSlot& s);

    // `no_bind` when the signal is addressed directly.
    static constexpr uint32_t no_bind = ~0u;
    uint32_t                  binding_of(const SignalSlot& s);

    llvm::Value* own_field(uint32_t field, llvm::Type* ty);

    llvm::Constant* storage_address(const SignalSlot& s);

    llvm::Constant* port_address(const SignalSlot& s);

    llvm::Value* bound_record(const SignalSlot& s);

    llvm::Value* bound_port(const SignalSlot& s);

    const PortLayout* port_of(const SignalSlot& s) const;

    uint32_t wake_mask(uint32_t si, const PortLayout& pl) const;

    bool port_reachable(const SignalSlot& s);

    llvm::Value* port_elem_ptr(const SignalSlot& s, uint32_t elem);

    void build_ports();

    llvm::Value* vif_head_ptr(Signal sig, uint32_t edge);

    bool def_relative_for(const SignalSlot& owner) const;

    llvm::Value* shadow_ptr(const SignalSlot& owner, uint32_t field);

    llvm::GlobalVariable* anchor_shadow_base(Anchor& a);

    void emit_state_global();

    llvm::GlobalVariable* ensure_ctx(Anchor& a);

    llvm::Value* ctx_field(Anchor& a, uint32_t field, llvm::Type* ty);

    llvm::Value* ctx_field_ptr(Anchor& a, uint32_t field);

    llvm::Value* record_ptr(const SignalSlot& s, llvm::Value* vif_ctx);

    uint32_t process_anchor(const Process& p) const;

    // The record may serve only signals of that anchor: a different anchor's ctx_ty is a
    // different layout, and GEP off the wrong record gives a plausible but wrong offset.
    class CtxOverride {
    public:
        CtxOverride(Backend& be, llvm::Value* ctx, uint32_t anchor)
          : be_(be)
          , saved_(be.ctx_override_)
          , saved_anchor_(be.ctx_override_anchor_) {
            if (ctx != nullptr && anchor != SignalSlot::no_anchor) {
                be_.ctx_override_        = ctx;
                be_.ctx_override_anchor_ = anchor;
            }
        }
        ~CtxOverride() {
            be_.ctx_override_        = saved_;
            be_.ctx_override_anchor_ = saved_anchor_;
        }
        CtxOverride(const CtxOverride&)            = delete;
        CtxOverride& operator=(const CtxOverride&) = delete;

    private:
        Backend&     be_;
        llvm::Value* saved_;
        uint32_t     saved_anchor_;
    };

    uint32_t lvalue_ctx_anchor(const LValueInfo& lv) const;

    bool ctx_override_for(const SignalSlot& owner) const;

    void materialize_group_ctx();

    llvm::GlobalVariable* shadow_base_gv();

    llvm::Value* lv_field_ptr(const LValue& lv, uint32_t field);
    llvm::Value* slot_ptr(const LValue& lv);
    LValue slot_lvalue(const LValueInfo& sel, llvm::Value* slot);
    LValue safe_lvalue(const Guarded& g);
    llvm::Constant* slot_default_const(llvm::StructType* slot_ty, uint32_t width, bool four_state,
                                       bool has_z);

    RefActual ref_actual_arg(const Guarded& raw, Ref type);

    llvm::Value* ref_witness_chain(const RefActual& ra);

    llvm::Value* ref_queue_bound(const Guarded& actual, Index actual_ix);

    llvm::Value* queue_bound_of(const LValueInfo& lv, uint64_t type_bound);

    llvm::Value* ref_actual_ptr(const Guarded& lv, Ref type);

    llvm::Value* lv_mm_ptr(const LValue& lv);
    llvm::Value* lv_z_ptr(const LValue& lv);

    // -- Per-process lowering --

    llvm::Function* lower_group(const std::vector<uint32_t>& members);

    // -- Functions --

    uint32_t width_of(Ref type) const;

    bool is_void(Ref type) const;

    llvm::Type* fn_return_ty(Ref return_type);

    bool abi_four_state(Ref type) const;

    void push_scalar_arg(std::vector<llvm::Value*>& argv, Plane pl, bool four);

    void push_scalar_out_arg(std::vector<llvm::Value*>& argv, const LValue& lv, bool four);

    llvm::Type* dpi_c_llvm_ty(DpiCType t);

    static bool is_dpi_vec(DpiCType ct);

    llvm::Function* declare_dpi_import(FunctionId id);

    llvm::Function* declare_function(FunctionId id);

    llvm::Function* declare_task(FunctionId id);

    uint32_t subroutine_anchor(const Function& f) const;

    // A caller that names the record of another instance by its symbol cannot be shared (taint).
    llvm::Value* callee_record(FunctionId fid);

    llvm::Value* dispatch_record();

    llvm::Function* vtable_entry(FunctionId fid);

    void make_vtable_entries();

    void reserve_export_records();

    uint32_t formal_param_count(const Function& f, size_t k) const;

    uint32_t home_param_index(bool is_task) const;

    std::vector<uint32_t> param_indices(const Function& f) const;

    uint32_t task_record_param(const Function& f) const;

    void build_frame_layout(const Function& f);

    void init_frame();

    void deinit_body_strings();

    void lower_function(FunctionId id);

    void emit_agg_copyin(const Function& f);

    // -- Tasks --
    class BodyCtx {
    public:
        BodyCtx(Backend& be, const Function& f)
          : be_(be)
          , saved_(be.body_ctx_fn_) {
            be_.body_ctx_fn_ = f.takes_iface_ctx ? &f : nullptr;
        }
        ~BodyCtx() {
            be_.body_ctx_fn_ = saved_;
            be_.ctx_override_        = nullptr;
            be_.ctx_override_anchor_ = SignalSlot::no_anchor;
        }
        BodyCtx(const BodyCtx&)            = delete;
        BodyCtx& operator=(const BodyCtx&) = delete;

    private:
        Backend&        be_;
        const Function* saved_;
    };

    void arm_body_ctx();

    void lower_task(FunctionId id);

    void bind_ref_formals(const Function& f);

    void emit_copyin(const Function& f);

    void emit_copyout(const Function& f);

    llvm::StructType* awaiter_ty();

    llvm::Value* awaiter();

    llvm::Function* native_cb_trampoline(const char* name, llvm::FunctionCallee target,
                                         llvm::Function*& cache);

    llvm::Function* intra_cb_trampoline();

    llvm::Function* inertial_cb_trampoline();

    llvm::Function* enqueue_trampoline();
    void build_enqueue_trampoline();

    // -- The scheduler trace --

    struct TracePark {
        uint32_t                  kind  = 0;
        std::span<const WaitEdge> edges = {};
        llvm::Value*              delay = nullptr;
        llvm::Value*              rec   = nullptr;
        const SourceText*         where = nullptr;
    };

    struct TraceCause {
        uint32_t              kind = 0;
        std::optional<Signal> sig  = std::nullopt;
        uint32_t              fact = 0;
        llvm::Value*          obj  = nullptr;
        llvm::Value*          ring = nullptr;
    };

    bool trace_on() const;

    std::string trace_here();

    std::string trace_where(const TracePark& park);

    SourceText trace_process_text(const Process& proc);

    llvm::Constant* trace_string(llvm::Module& m, const std::string& text);

    llvm::Constant* trace_control(llvm::Module& m, uint32_t kind, const std::string& where);

    llvm::Constant* trace_signal_name(Signal sig);

    struct TraceEntry {
        llvm::Value* x;
        llvm::Value* name;
        uint32_t     edge;
        llvm::Value* shape;
    };
    TraceEntry trace_entry(const WaitEdge& e);

    llvm::Constant* trace_shape(llvm::Module& m, Signal sig);

    struct TraceSeen {
        llvm::Value* old_must = nullptr;
        llvm::Value* old_may  = nullptr;
        llvm::Value* new_must = nullptr;
        llvm::Value* new_may  = nullptr;
        llvm::Value* diff     = nullptr;
        llvm::Value* zdiff    = nullptr;
        llvm::Value* pos      = nullptr;
        llvm::Value* neg      = nullptr;
        llvm::Value* any      = nullptr;
        bool         four     = false;
        bool         has_z    = false;
        bool         level    = false;
    };

    TraceSeen trace_seen_words(llvm::Value* old_mm, llvm::Value* new_mm, llvm::Value* old_z, llvm::Value* new_z,
                               uint32_t width, bool four, bool has_z);

    void emit_trace_change(uint32_t path, std::optional<Signal> sig, llvm::Value* x, const TraceSeen& seen);

    void emit_trace_spawn(llvm::IRBuilder<>& b, llvm::Value* a, uint32_t origin, const std::string& where,
                          llvm::Value* parent);

    llvm::Constant* emit_trace_park(const TracePark& park);

    void emit_trace_wake(llvm::IRBuilder<>& b, llvm::Value* a, const TraceCause& why);

    llvm::Value* emit_trace_dispatch(llvm::IRBuilder<>& b, llvm::Value* a, uint32_t how);

    void emit_trace_resume(llvm::Value* a, llvm::Constant* control);

    void emit_trace_end(llvm::Value* a);

    void emit_trace_block(llvm::Value* a, llvm::Value* list, uint32_t how);

    void emit_trace_disable(llvm::Value* list);

    void emit_trace_abort(llvm::Value* a, llvm::Value* list, uint32_t kind);

    void emit_trace_fork(llvm::Value* rec, uint32_t kind, uint32_t width);
    void emit_trace_child_done(llvm::Value* a, llvm::Value* rec);
    void emit_trace_join(llvm::Value* rec);

    void emit_trace_once(uint32_t kind);

    void emit_trace_thunk_park(llvm::Value* wake, const std::string& where);

    void emit_trace_seed_row(llvm::Value* h, llvm::Value* origin, llvm::Value* ctl, llvm::Value* list, llvm::Value* n,
                             llvm::Value* parked_now);

    void emit_trace_inertial_arm(llvm::Value* idx, llvm::Value* rec, llvm::Value* ticks, llvm::Value* epoch);

    void emit_trace_subscribe_event(llvm::Value* h, llvm::Value* obj, llvm::Value* name);

    struct TraceNba {
        bool            on    = false;
        llvm::Value*    dst0  = nullptr;
        llvm::Value*    dst1  = nullptr;
        llvm::Value*    val0  = nullptr;
        llvm::Value*    mask0 = nullptr;
        llvm::Value*    val1  = nullptr;
        llvm::Value*    mask1 = nullptr;
        uint32_t        bits0 = 0;
        uint32_t        bits1 = 0;
        uint32_t        flags = 0;
        llvm::Constant* name  = nullptr;
    };

    TraceNba trace_nba_of(const LValue& lv, Plane rhs, bool gated);

    llvm::Constant* trace_nba_site(llvm::Module& m, const TraceNba& t, uint32_t path);

    void emit_trace_nba(llvm::Value* rec, const TraceNba& t, uint32_t path, llvm::Value* ticks = nullptr);

    struct TraceTrigger {
        llvm::Value* x;
        uint32_t     edge;
    };

    void emit_trace_nba_events(llvm::Value* rec, llvm::Value* count, llvm::ArrayRef<TraceTrigger> trigs);

    void emit_trace_region(uint32_t region);

    void emit_trace_nba_pass(bool begin, uint32_t region);

    void emit_trace_pend(llvm::Value* obj);
    void emit_trace_trigger(llvm::Value* obj, uint32_t kind);

    void emit_trace_override(Index store, const OverrideMark& mark, const Guarded& lv);

    void emit_suspend(const char* label, const TracePark& park);

    void lower_delay(Index amount);

    void emit_delay_timer(llvm::Value* ticks);

    void emit_entry(llvm::Value* q, llvm::Value* slot_idx, llvm::Value* handle, llvm::Value* flag_ptr);

    struct StaticSub {
        llvm::Constant* slot   = nullptr;
        llvm::Constant* handle = nullptr;
        bool            is_event = false;
    };

    StaticSub plan_static_subscribe(Signal sig, uint32_t edge, uint32_t wake_slot, uint32_t trigger);

    uint32_t trigger_mask(uint32_t g, Signal sig) const;

    llvm::IntegerType* sta_word_ty();

    void emit_dynamic_register(Signal sig, uint32_t edge);

    void emit_wait_suspend(const TracePark& park);

    void lower_wait(ExtraIndex info);

    void lower_wait_edges(std::span<const WaitEdge> events, const SourceText* where = nullptr);

    void emit_arm_wake_word();

    bool subscribed_statically(uint32_t k) const;
    bool waits_at_head(uint32_t k) const;

    void fill_instance_records(const std::vector<llvm::Function*>& procs);

    void emit_run_once(Activation which, llvm::Value* wheel, const std::vector<llvm::Function*>& procs);

    llvm::Function* run_once_fn();

    void emit_seed(llvm::Value* wheel, const std::vector<llvm::Function*>& procs);

    llvm::Constant* program_live_ptr();

    void build_program_instances();

    void build_program_exit_owners();

    uint32_t program_exit_owner_of(FunctionId id) const;

    uint32_t program_exit_relation(FunctionId id, uint32_t anchor) const;

    uint32_t program_inst_anchor(uint32_t inst) const;

    llvm::Value* program_inst_value(uint32_t inst);

    llvm::Value* proc_index_value(uint32_t k);

    llvm::Value* disable_target_value(uint32_t t);
    llvm::Value* cover_type_value(uint32_t t);

    void lower_program_exit(Index i);

    uint32_t program_inst_of(uint32_t proc_index) const;

    llvm::Value* program_inst_live_ptr(llvm::Value* inst);

    void emit_program_end(uint32_t proc_index);

    void reject_unsupported_reactive_code();

    void reject_unsupported_reactive(const std::string& where, const Ir& ir);

    void reject_resume_once(const Ir& ir, std::string_view region, std::string_view what);

    void emit_main(const std::vector<llvm::Function*>& procs);

    // -- Precise global roots ------------------------------------------------

    void emit_gc_root_tables();

    void emit_rows(const std::vector<llvm::Constant*>& rows, llvm::Type* row_ty, const char* name,
                   llvm::function_ref<void(llvm::Value* row)> body);

    void signal_handle_offsets(const SignalSlot& s, uint64_t base, std::vector<uint32_t>& out);

    void signal_gc_containers(const SignalSlot& s, uint64_t base, std::vector<GcContainer>& out);

    llvm::Constant* gc_roots_global(llvm::Constant*                 base,
                                    const std::vector<uint32_t>&    offsets,
                                    const std::vector<GcContainer>& containers,
                                    uint32_t                        index,
                                    llvm::StructType*               owner,
                                    uint32_t                        cards_field,
                                    uint32_t                        flags_field);

    llvm::Constant* gc_config_global();

    llvm::Constant* cover_array(llvm::StructType*                   row_ty,
                                const std::vector<llvm::Constant*>& rows,
                                const std::string&                  nm);

    llvm::Constant* cover_string(const std::string& s);

    llvm::Constant* cover_config_global();

    struct WaitCounts {
        std::vector<std::array<uint32_t, 3>> sta;
        std::vector<std::array<uint32_t, 3>> dyn;
    };
    static bool edge_is_handle(const WaitEdge& e);

    WaitCounts wait_counts() const;

    llvm::StructType* wait_elem_ty();

    llvm::StructType* event_obj_ty();

    llvm::StructType* event_node_ty();

    static constexpr uint32_t kEventTrig    = 1;
    static constexpr uint32_t kEventWaiters = 2;
    static constexpr uint32_t kEventNextPend = 3;
    static constexpr uint32_t kEventVcd     = 4;
    static constexpr uint32_t kEventTrigId  = 5;
    static constexpr uint32_t kEventPending = 6;

    static constexpr uint32_t kNodeNext   = 0;
    static constexpr uint32_t kNodePrev   = 1;
    static constexpr uint32_t kNodeHandle = 2;
    static constexpr uint32_t kNodeFlag   = 3;
    // LRM 15.5.5. Recorded at link time so unlinking works if the event variable is reassigned.
    static constexpr uint32_t kNodeOwner  = 4;

    llvm::Value* event_obj_of(llvm::Value* handle);

    llvm::Value* event_obj_live(llvm::Value* handle);

    llvm::Value* load_event_handle(Signal sig);

    llvm::Value* event_field(llvm::Value* obj, uint32_t field);

    static const char* edge_suffix(uint32_t edge);

    llvm::Value* event_obj_for(Signal sig);

    void build_wait_queues();

    void build_instance_ctx_layout();

    void compute_subscription_order();

    void build_rng_fns();

    void build_rng_global();

    void report_dedup_stat();

    static std::string normalize_shape(llvm::Function* fn, llvm::ModuleSlotTracker* mst = nullptr,
                                       bool number_inst_symbols = true);

    void report_dedup_shapes(const std::vector<llvm::Function*>& group_fns);

    void report_unit_code(const std::vector<llvm::Function*>& group_fns);

    // -- Code once --
    // `taint` is a no-op when no shared lowering is active.
    void taint(const char* why);

    std::vector<uint64_t> code_key(uint32_t anchor) const;

    std::vector<uint64_t> group_key(uint32_t g, uint32_t anchor) const;

    // -- Subroutines once --
    // Lowered callees first (SCC order) so callers' keys reflect settled callees; cycles are never shared.

    // Every function `ir` names directly: its call, task enable and fork edges,
    // and the bodies it hands to the Postponed, Reactive and monitor machinery.
    static void direct_callees(const Ir& ir, std::vector<FunctionId>& out);

    // Where each function belongs (subroutine_home_), how many instances each
    // unit has, and the order the functions are lowered in.
    void plan_subroutines();

    // The module a function is emitted into: its unit's, else root.
    ModuleEnv* subroutine_env(FunctionId id);

    // -- Branch feedback --

    // Run before any body lowers.
    void plan_feedback();

    void tag_site(llvm::Instruction* br, Index inst, std::span<const uint32_t> case_arms = {});

    struct GenBranch {
        int64_t  slot  = -1;
        uint32_t owner = 0;
    };
    GenBranch gen_cond_br(llvm::Value* cond, llvm::BasicBlock* taken, llvm::BasicBlock* other, llvm::MDNode* fallback);

    // Bump `g`'s taken counter at the insert point (the head of its taken edge).
    void emit_gen_taken(const GenBranch& g);

    // Bump the counter of the thunk group `g`'s activations, which its members'
    // Entry probes read (feedback::Body::entry_from), when it has one.
    void emit_group_count(uint32_t g);

    // Grow each owner's counter array to hold the GenSites lowering added.
    void finalize_feedback();

    // The state slots value stability samples, once every state global exists
    // nothing unless asked for.
    void plan_stability();

    // Whether the body being lowered has the probe (`inst`, `kind`, `edge`).
    bool has_feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge = 0) const;

    // Bump the probe (`inst`, `kind`, `edge`) of the body being lowered at the insert
    // point; nothing when the body has no such probe.
    void emit_feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge = 0);

    // The symbol of a function or task (`kind` is ".fn." or ".task."): its
    // instance's name and its own, made unique across every module.
    std::string subroutine_symbol(const Function& f, std::string_view kind);

    // The prefix of the symbols of root's own code (what belongs to no unit, and
    // the link glue): a unit named like the design cannot collide with it.
    static constexpr std::string_view kRootSymbol = "clotho.root";

    // What leads the symbol (and frame type name) of subroutine `f`: its unit's
    // key, or root's prefix for one built without a unit.
    std::string subroutine_base(const Function& f);

    std::vector<uint64_t> subroutine_key(uint32_t f, const std::vector<uint32_t>& scc = {}) const;

    // Lower the members of one cycle of the call graph.
    void lower_cycle(std::vector<uint32_t> members);

    // Lower every function and task, callees first, once per family.
    void lower_subroutines();

    void lower_subroutine(FunctionId id);

    void report_finish_stat() const;
    void report_never_x_stat() const;

    void report_comb_fuse_stat() const;

    void compute_fusion_groups();

    void build_sched_groups(const std::vector<uint32_t>& pos);

    std::vector<llvm::Function*> emit_sched_entries(const std::vector<llvm::Function*>& group_fns);

    llvm::Function* emit_unit_entry(llvm::Function* row, uint32_t g0);

    // Decide which signals live only within one comb group's activation
    // (local_net_), before the state layout is final.
    void classify_local_nets();

    void open_group_triggers(const std::vector<uint32_t>& members);
    void close_group_triggers();

    llvm::Value* member_runs(uint32_t m);

    void build_nba_state();

    void block_register(Signal sig, const llvm::APInt& mask, bool dynamic);

    llvm::Constant* block_not_queued();

    // Fixed link ABI: { commit_fn, instance_record, next_pending }.
    llvm::StructType* nba_desc_ty();

    void emit_block_commit_tail(llvm::Value* desc);

    void emit_block_commits(uint32_t first, llvm::Function* owner);

    void emit_block_commit_fn(uint32_t id, const std::string& name);

    void emit_block_commit_body(uint32_t id);

    llvm::Value* nba_hold_active(const NbaHold& hold);

    static NbaHold nba_hold_of(const Ir& ir, Index store);

    llvm::Value* agg_leaf_ptr(llvm::Value* base, llvm::Type* root_ty,
                              const std::vector<uint32_t>& path, uint32_t field);

    void emit_agg_commit(Signal sig, const llvm::APInt& mask);

    void finalize_block_nba();

    int32_t trigger_id(Signal sig, uint32_t edge) const;

    bool signal_has_waiters(Signal sig) const;

    // Whether a write to `sig` is touched for the VCD dump: it has a dump-var index.
    bool signal_dumped(Signal sig) const;

    bool signal_has_level_waiters(Signal sig) const;

    // Whether some waiter of `sig` (a static or dynamic queue entry, a virtual
    // interface waiter, or a `<= @e` trigger) is subscribed to `edge`.
    bool signal_has_bucket(Signal sig, Edge e) const;

    llvm::Value* load_mm(Signal sig);

    uint32_t slot_mm_bits(const LValueInfo& lv) const;

    llvm::Value* load_lv_mm(const LValue& lv);

    llvm::Value* load_lv_z(const LValue& lv);

    // LRM 9.4.2. Edges read only bit 0 of the must and may planes.
    struct WideWindow {
        uint32_t     words     = 0;
        uint32_t     width     = 0; // the slot's value width W
        bool         four      = false;
        bool         need_any  = false;
        bool         need_edge = false;
        llvm::Value* mm_ptr    = nullptr;
        llvm::Value* may_ptr   = nullptr;
        llvm::Value* z_ptr     = nullptr;
        llvm::Value* lsb_mm_ptr  = nullptr;
        llvm::Value* lsb_may_ptr = nullptr;
        llvm::Value* mm        = nullptr;
        llvm::Value* may       = nullptr;
        llvm::Value* z         = nullptr;
        llvm::Value* lsb_mm    = nullptr;
        llvm::Value* lsb_may   = nullptr;
    };

    // `z` is non-null only when a level waiter exists (LRM 9.4.2: edges never read z).
    struct ServiceSnapshot {
        llvm::Value* mm = nullptr;
        llvm::Value* z  = nullptr;
        // Container properties notify unconditionally after mutation.
        bool container = false;
        llvm::Value* str = nullptr;
        // The words of a wide-select store's target it can touch, in place of `mm` /
        // `z`, which stay null (wide_window_snapshot).
        std::optional<WideWindow> wide;
        // A write through a `ref` formal: the thunk and context to call after the write; `mm` /
        // `z` hold the old words.
        llvm::Value* ref_fn  = nullptr;
        llvm::Value* ref_ctx = nullptr;
        llvm::Value* track = nullptr;
    };

    // Append the wake thunk and context for ref actual `lv` to `argv` (design_ref_wake_ only).
    // True when the callee wakes at each write, so the call must not service at its return.
    bool push_ref_wake(std::vector<llvm::Value*>& argv, const Guarded& lv, Ref formal_type);

    llvm::Function* emit_ref_wake_thunk(const LValueInfo& lv);

    void emit_ref_wake_call(llvm::Value* fn, llvm::Value* ctx, llvm::Value* changed, llvm::Value* pos,
                            llvm::Value* neg);

    ServiceSnapshot service_snapshot(const Guarded& lv);

    void service_after_write(const Guarded& lv, ServiceSnapshot old);

    std::optional<WideWindow> wide_window_snapshot(const LValue& lv);

    void load_wide_window(WideWindow& w);

    void service_wide_window(const LValue& lv, const WideWindow& old);

    // One old -> new transition's wake facts: which edge buckets fire. A fact is
    // null when its bucket was not requested (no waiters of that kind).
    struct EdgeFacts {
        llvm::Value* pos     = nullptr; // Table 9-2 posedge (a move toward 1)
        llvm::Value* neg     = nullptr; // Table 9-2 negedge (a move toward 0)
        llvm::Value* changed = nullptr; // any value change (level waits)
    };

    EdgeFacts emit_edge_facts(llvm::Value* old_mm, llvm::Value* new_mm, uint32_t width,
                              bool four_state, llvm::Value* old_z, llvm::Value* new_z,
                              bool need_pos, bool need_neg, bool need_any);

    // Table 9-2 posedge / negedge from the LSBs of the must and may planes before
    // and after a store (`old_may` / `new_may` are null for a 2-state slot).
    EdgeFacts emit_edge_bits(llvm::Value* old_m, llvm::Value* new_m, llvm::Value* old_may,
                             llvm::Value* new_may, bool need_pos, bool need_neg);

    // Returns true when the Any scan took the dump-var touch so the caller must not touch again.
    bool service_wait_queue(Signal sig, llvm::Value* old_mm, llvm::Value* new_mm, llvm::Value* old_z,
                            llvm::Value* new_z, uint32_t path = RT_TRACE_CHG_STORE, int32_t fold_vcd = -1);

    // Fire the buckets a transition's facts select.
    void service_wake_buckets(Signal sig, const EdgeFacts& f);

    void service_change_notify(const LValue& lv,
                               llvm::Value*  old_mm,
                               llvm::Value*  new_mm,
                               llvm::Value*  old_z,
                               llvm::Value*  new_z);

    void fire_event_trigger(Signal sig, uint32_t edge);
    void fire_port_trigger(Signal sig, uint32_t edge);
    llvm::Value* port_trigger_id(Signal sig, uint32_t edge);
    void emit_trigger_fire(llvm::Value* trig_id);

    void emit_release_moment(Signal sig, const EdgeFacts& f, bool canon);
    void emit_bound_notify(Signal sig, const EdgeFacts& f, llvm::Value* mask);

    // The pieces of a (signal, edge) dynamic wake bucket a writer addresses: the
    // waiters' base and their length cell.
    enum class WaitPart : uint8_t { Dynamic, DynamicLen };

    // Where a bucket piece is for the body being lowered: read from the signal's
    // port where the body reaches it, the bucket's own global otherwise.
    llvm::Value* wait_base(WaitPart part, Signal sig, uint32_t edge);

    llvm::Value* static_list_ptr(Signal sig, uint32_t edge);

    void service_static_queue(Signal sig, uint32_t edge);

    void service_dynamic_queue(Signal sig, uint32_t edge);

    llvm::Function* event_delay_thunk();
    void build_event_delay_thunk();

    void emit_event_pend_guarded(llvm::Value* handle);

    void emit_event_pend(llvm::Value* obj);

    void emit_event_pend_drain(llvm::Value* wheel);

    // `trigger` is RT_TRACE_TRIGGER_NOW for `-> e` and RT_TRACE_TRIGGER_NB for every form of `->>`.
    void emit_event_fire(llvm::Value* obj, llvm::Value* wheel, uint32_t trigger);

    void emit_event_fire_guarded(llvm::Value* handle, llvm::Value* wheel, uint32_t trigger);

    // `skip_flag`: a waiter whose scheduled flag is this one is left alone (the parking thread's own node).
    void emit_event_wake_list(llvm::Value* obj, const TraceCause& why, llvm::Value* skip_flag = nullptr);

    void emit_event_link(llvm::Value* obj, llvm::Value* node, llvm::Value* handle,
                         llvm::Value* flag, bool record_owner = true);

    void emit_event_unlink(llvm::Value* node);

    Plane lower_event_triggered(llvm::Value* obj);

    void emit_dynamic_remove(Signal sig, uint32_t edge);

    void ensure_active_queue();

    llvm::Function* active_next_fn();
    void            emit_thunk_return();

    void ensure_inactive_queue();

    // Buffer selectors for rt_ring_overflow's diagnostic, in the order the runtime prints.
    static constexpr uint32_t kRingActive      = 0;
    static constexpr uint32_t kRingReactive    = 1;
    static constexpr uint32_t kRingInactive    = 2;
    static constexpr uint32_t kRingReInactive  = 3;
    static constexpr uint32_t kRingWaitDynamic = 4;

    void emit_ring_full_check(llvm::IRBuilder<>& b, llvm::Value* head_ptr, llvm::Value* tail,
                              llvm::Value* ring);

    void emit_len_full_check(llvm::IRBuilder<>& b, llvm::Value* len, llvm::Value* cap, uint32_t which);

    llvm::Value* ring_mask(llvm::IRBuilder<>& b);

    bool ring_guard_wanted();

    bool park_claim_wanted() const;

    void emit_active_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    void emit_inactive_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    void ensure_reactive_queue();

    void ensure_re_inactive_queue();

    void emit_reactive_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    void emit_re_inactive_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    void ensure_reactive_cont_queue();

    void emit_reactive_cont_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    // -- Where a parked coroutine comes back --
    // Bit 0 tags a thunk pointer; bit 1 tags a reactive-home coroutine handle.
    // Mutually exclusive: test bit 1 set and bit 0 clear before masking.
    static constexpr uint64_t kReactiveHomeTag = 2;

    // Bit 2 plus bit 1 tags a reactive-home continuous process (drained before reactive).
    static constexpr uint64_t kReactiveContTag = kReactiveHomeTag | 4;

    bool reactive_home() const;

    llvm::Value* tag_reactive_home(llvm::IRBuilder<>& b, llvm::Value* handle, bool reactive, bool continuous = false);

    llvm::Value* home_ptr();

    llvm::Value* current_home(llvm::IRBuilder<>& b);

    bool in_coroutine_body() const;

    llvm::Value* callee_home();

    llvm::Value* parked_handle(llvm::IRBuilder<>& b, llvm::Value* handle);

    void emit_wake_push(llvm::IRBuilder<>& b, llvm::Value* parked, const TraceCause& why);

    void emit_zero_delay_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    void emit_region_push(llvm::IRBuilder<>& b, llvm::Value* handle);

    // LRM 24.3.1, 16.17. Branch (not select) because active and reactive use different data structures.
    template<typename Reactive, typename Active>
    void emit_by_home(llvm::IRBuilder<>& b, Reactive&& reactive, Active&& active) {
        // No reactive region set in this design at all: nothing was ever tagged,
        // neither reactive queue exists, and there is no choice to make.
        if (!body_home_is_runtime_ || !design_uses_reactive_) {
            if (reactive_home()) {
                reactive();
            } else {
                active();
            }
            return;
        }
        llvm::Function* fn   = b.GetInsertBlock()->getParent();
        auto*           rbb  = llvm::BasicBlock::Create(ctx_, "home.reactive", fn);
        auto*           abb  = llvm::BasicBlock::Create(ctx_, "home.active", fn);
        auto*           cont = llvm::BasicBlock::Create(ctx_, "home.cont", fn);
        b.CreateCondBr(b.CreateICmpNE(current_home(b), b.getInt8(0)), rbb, abb);
        b.SetInsertPoint(rbb);
        reactive();
        b.CreateBr(cont);
        b.SetInsertPoint(abb);
        active();
        b.CreateBr(cont);
        b.SetInsertPoint(cont);
    }

    llvm::Function* static_scan_fn(bool vcd, uint32_t edge);
    void            emit_static_scan_rt(llvm::Value* list, const TraceCause& why);

    // A port's storage woken through one shared function per LLVM module and port
    // layout (the decls_.bound_notify_fns / decls_.bound_store_fns caches).
    llvm::Function* bound_notify_fn(const PortLayout& pl);
    llvm::Function* bound_store_fn(const PortLayout& pl, bool four);
    void            emit_bound_wake(const PortLayout& pl, llvm::Value* port, llvm::Value* want, llvm::Value* x);

    void emit_dynamic_scan_rt(llvm::Value* base, llvm::Value* lenptr, const TraceCause& why);

    // Max process activations at one instant before aborting for zero-delay oscillation.
    static constexpr uint64_t kOscillationLimit = 10'000'000;

    llvm::Value* emit_nba_any_staged();

    // `region` is RT_TRACE_REG_NBA or RT_TRACE_REG_RE_NBA, the pass the commit is.
    void emit_nba_commit(llvm::Value* state, llvm::Value* wheel, uint32_t region);

    void emit_active_run(llvm::Value* state, llvm::Value* wheel, const std::vector<llvm::Function*>& procs);

    // The first argument of the ramp of schedule group `sched`: the record of the
    // instance its code belongs to, or the root state for a group of no instance.
    llvm::Constant* ramp_arg(uint32_t sched);

    // -- Coroutine intrinsics / frame allocator --

    llvm::Function* coro_intr(llvm::Intrinsic::ID id, llvm::ArrayRef<llvm::Type*> tys = {});

    // -- Runtime ABI --

    llvm::FunctionCallee rt_fn(const char* name, llvm::Type* ret, llvm::ArrayRef<llvm::Type*> params);

    // Called through RUNTIME_FN.
    template <auto Fn>
    llvm::FunctionCallee rt(llvm::StringRef name) {
        return rt_types::declare<Fn>(env_->llmod, name);
    }

    // The mirror of C struct `S` (rt_types::mirror), laid out by the module being emitted.
    template <class S, auto... Members>
    llvm::StructType* rt_mirror(llvm::StringRef name) {
        return rt_types::mirror<S, Members...>(ctx_, env_->llmod.getDataLayout(), name);
    }

    llvm::Type* raw_ptr_ty();

    llvm::StructType* arg_struct_ty();
    llvm::FunctionCallee fwrite_fn();

    llvm::FunctionCallee strobe_pend_fn();
    llvm::FunctionCallee strobe_pop_fn();

    llvm::FunctionCallee monitor_emit_fn();
    llvm::FunctionCallee monitor_set_fn();
    llvm::FunctionCallee monitor_enable_fn();
    llvm::FunctionCallee monitor_active_ramp_fn();
    llvm::FunctionCallee monitor_active_record_fn();

    llvm::FunctionCallee timeformat_init_fn();
    llvm::FunctionCallee timeformat_set_fn();

    llvm::FunctionCallee finish_coop_fn();
    llvm::FunctionCallee observed_case_violation_fn();
    llvm::FunctionCallee gen_cell_alloc_fn();
    llvm::FunctionCallee gen_cell_free_fn();
    llvm::FunctionCallee observed_flush_fn();
    llvm::FunctionCallee severity_fn();
    llvm::FunctionCallee defer_report_fn();
    llvm::FunctionCallee defer_flush_observed_fn();
    llvm::FunctionCallee defer_flush_final_fn();
    llvm::StructType* bounds_site_ty();
    llvm::FunctionCallee bounds_report_fn();
    llvm::FunctionCallee divzero_report_fn();

    llvm::FunctionCallee wide_sel_fn();
    llvm::FunctionCallee wide_ins_fn();
    llvm::FunctionCallee wide_arith_fn(const char* name);
    llvm::FunctionCallee pow_fn();

    llvm::StructType* null_site_ty();
    llvm::FunctionCallee null_handle_fn();
    llvm::FunctionCallee encoding_violation_fn();
    llvm::FunctionCallee xz_audit_violation_fn();

    // Under CLOTHO_EXTRA_ASSERTS, check a 4-state value's invariants where it is
    // stored, passed or returned; emits nothing otherwise. `at` locates the report.
    void emit_encoding_check(Plane v, bool four, Index at);

    void emit_xz_audit(Index i);
    // The failing half of an x/z audit check at instruction `at` (emit_xz_audit,
    // and a z an element-wise array copy would drop into a slot with no z word).
    void emit_xz_audit_trap(llvm::Value* x_bad, llvm::Value* z_bad, Index at);

    llvm::StructType* ref_site_ty();
    llvm::StructType* ref_witness_ty();
    llvm::FunctionCallee ref_check_fn();
    llvm::StructType* ref_name_ty();

    llvm::StructType* tagged_site_ty();
    llvm::FunctionCallee tagged_access_fn();

    llvm::StructType* alloc_site_ty();
    llvm::FunctionCallee sim_run_fn();

    llvm::FunctionCallee fopen_mcd_fn();
    llvm::FunctionCallee fopen_fd_fn();
    llvm::FunctionCallee fclose_fn();
    llvm::FunctionCallee system_fn();
    llvm::FunctionCallee fflush_fn();
    llvm::FunctionCallee fgets_fn();
    llvm::FunctionCallee fgets_str_fn();
    llvm::FunctionCallee sformat_fn();
    llvm::FunctionCallee sformat_str_fn();
    llvm::StructType* fmt_dyn_struct_ty();
    llvm::FunctionCallee ferror_fn();
    llvm::FunctionCallee ferror_str_fn();
    llvm::StructType* scan_arg_struct_ty();
    llvm::FunctionCallee fscanf_fn();
    llvm::FunctionCallee sscanf_fn();
    llvm::FunctionCallee readmem_fn();
    llvm::FunctionCallee fread_fn();
    llvm::FunctionCallee readmem_assoc_fn();
    llvm::FunctionCallee fread_assoc_fn();

    llvm::FunctionCallee vcd_open_fn();
    llvm::FunctionCallee vcd_begin_fn();
    llvm::FunctionCallee vcd_scope_fn();
    llvm::FunctionCallee vcd_upscope_fn();
    llvm::FunctionCallee vcd_var_fn();
    llvm::FunctionCallee vcd_array_fn();
    llvm::FunctionCallee vcd_alias_fn();
    llvm::FunctionCallee vcd_start_fn();
    llvm::FunctionCallee vcd_limit_fn();
    llvm::FunctionCallee vcd_touch_fn();
    llvm::FunctionCallee vcd_flush_fn();
    llvm::FunctionCallee vcd_close_fn();
    llvm::FunctionCallee vcd_nullary_fn(const char* name);
    llvm::FunctionCallee vcd_touch_range_fn();

    llvm::FunctionCallee random_fn();

    llvm::FunctionCallee dist_fn(const char* name, unsigned nparam);

    llvm::FunctionCallee urandom_seed_fn();

    llvm::FunctionCallee randc_next_fn();

    llvm::FunctionCallee test_plusargs_fn();
    llvm::FunctionCallee value_plusargs_fn();
    llvm::FunctionCallee value_plusargs_str_fn();

    llvm::FunctionCallee nba_arr_slot_fn();
    llvm::FunctionCallee nba_arr_base_fn();
    llvm::FunctionCallee nba_arr_count_fn();
    llvm::FunctionCallee nba_arr_any_fn();
    llvm::FunctionCallee nba_arr_reset_fn();

    llvm::StructType* elem_ops_ty();
    llvm::StructType* elem_leaf_ty();

    llvm::StructType* dynarr_slot_ty();
    llvm::FunctionCallee dynarr_new_fn();
    llvm::FunctionCallee dynarr_new_copy_fn();
    llvm::FunctionCallee dynarr_delete_fn();
    llvm::FunctionCallee dynarr_assign_fn();
    llvm::FunctionCallee dynarr_move_fn();

    llvm::FunctionCallee dynarr_reverse_fn();
    llvm::FunctionCallee dynarr_sort_fn();
    llvm::FunctionCallee dynarr_shuffle_fn();

    llvm::StructType* queue_slot_ty();
    llvm::FunctionCallee dynarr_assign_queue_fn();
    llvm::FunctionCallee queue_push_fn(bool front);
    llvm::FunctionCallee queue_pop_fn(bool front);
    llvm::FunctionCallee queue_insert_fn();
    llvm::FunctionCallee queue_delete_idx_fn();
    llvm::FunctionCallee queue_delete_all_fn();
    llvm::FunctionCallee queue_assign_dynarr_fn();
    llvm::FunctionCallee queue_assign_fn();
    llvm::FunctionCallee queue_move_fn();
    llvm::FunctionCallee queue_append_range_fn();
    llvm::CallInst*      queue_engine_call(llvm::FunctionCallee callee, llvm::ArrayRef<llvm::Value*> args);
    llvm::FunctionCallee queue_reverse_fn();
    llvm::FunctionCallee queue_sort_fn();
    llvm::FunctionCallee queue_shuffle_fn();
    llvm::FunctionCallee container_fmt_p_fn();
    llvm::FunctionCallee tagged_fmt_p_fn();
    llvm::FunctionCallee container_eq_fn();

    llvm::FunctionCallee keybuf_begin_fn();
    llvm::FunctionCallee keybuf_append_fn();
    llvm::FunctionCallee keybuf_span_fn();
    llvm::FunctionCallee keybuf_end_fn();
    llvm::FunctionCallee key_span_eq_fn();

    llvm::StructType* assoc_slot_ty();
    llvm::FunctionCallee assoc_get_ptr_fn();
    llvm::FunctionCallee assoc_put_ptr_fn();
    llvm::FunctionCallee assoc_exists_fn();
    llvm::FunctionCallee assoc_delete_key_fn();
    llvm::FunctionCallee assoc_delete_all_fn();
    llvm::FunctionCallee assoc_default_ptr_fn();
    llvm::FunctionCallee assoc_reset_fn();
    llvm::FunctionCallee assoc_num_fn();
    llvm::FunctionCallee assoc_end_fn(bool last);
    llvm::FunctionCallee assoc_step_fn(bool prev);
    llvm::FunctionCallee assoc_assign_fn();
    llvm::FunctionCallee assoc_move_fn();

    llvm::FunctionCallee str_deinit_fn();
    llvm::FunctionCallee str_assign_fn();
    llvm::FunctionCallee str_move_fn();
    llvm::FunctionCallee str_assign_bytes_fn();
    llvm::FunctionCallee str_len_fn();
    llvm::FunctionCallee str_data_fn();
    llvm::FunctionCallee str_concat_fn();
    llvm::FunctionCallee str_repl_fn();
    llvm::FunctionCallee str_repl_invalid_fn();
    llvm::FunctionCallee str_cmp_fn();
    llvm::FunctionCallee str_icmp_fn();
    llvm::FunctionCallee str_substr_fn();
    llvm::FunctionCallee str_upper_fn();
    llvm::FunctionCallee enum_name_fn();
    llvm::FunctionCallee str_lower_fn();
    llvm::FunctionCallee str_putc_fn();
    llvm::FunctionCallee str_getc_fn();
    llvm::FunctionCallee str_from_packed_fn();
    llvm::FunctionCallee str_append_packed_fn();
    llvm::FunctionCallee str_to_packed_fn();
    llvm::FunctionCallee str_atoi_fn();
    llvm::FunctionCallee str_atohex_fn();
    llvm::FunctionCallee str_atooct_fn();
    llvm::FunctionCallee str_atobin_fn();
    llvm::FunctionCallee str_atoreal_fn();
    llvm::FunctionCallee str_itoa_fn();
    llvm::FunctionCallee str_hextoa_fn();
    llvm::FunctionCallee str_octtoa_fn();
    llvm::FunctionCallee str_bintoa_fn();
    llvm::FunctionCallee str_realtoa_fn();

    llvm::FunctionCallee alloc_fn();
    llvm::FunctionCallee free_fn();

    llvm::FunctionCallee event_detach_register_fn();
    llvm::FunctionCallee event_detach_fire_fn();
    llvm::FunctionCallee event_detach_ready_fn();
    llvm::FunctionCallee event_new_fn();
    llvm::FunctionCallee event_new_elem_fn();
    llvm::FunctionCallee event_timer_new_fn();
    llvm::FunctionCallee event_timer_take_fn();
    llvm::FunctionCallee event_trig_id_fn();
    llvm::FunctionCallee run_init_fn();

    llvm::FunctionCallee proc_alloc_fn();
    llvm::FunctionCallee proc_complete_fn();
    llvm::FunctionCallee proc_mark_kill_fn();
    llvm::FunctionCallee proc_adopt_fn();
    llvm::FunctionCallee proc_thread_done_fn();
    llvm::FunctionCallee proc_obj_retain_fn();
    llvm::FunctionCallee proc_obj_release_fn();
    llvm::FunctionCallee proc_await_self_fn();
    llvm::FunctionCallee proc_randstate_get_fn();
    llvm::FunctionCallee proc_randstate_set_fn();

    llvm::FunctionCallee wheel_init_fn();
    llvm::FunctionCallee wheel_deinit_fn();
    llvm::FunctionCallee oscillation_abort_fn();
    llvm::FunctionCallee ring_overflow_fn();
    llvm::FunctionCallee dpi_export_task_suspended_fn();
    llvm::FunctionCallee dpi_export_task_no_task_frame_fn();
    llvm::FunctionCallee dpi_export_no_scope_fn();
    llvm::FunctionCallee svdpi_scope_enter_fn();
    llvm::FunctionCallee svdpi_scope_leave_fn();
    llvm::FunctionCallee svdpi_scope_index_fn();
    llvm::FunctionCallee wheel_now_fn();
    llvm::FunctionCallee wheel_schedule_rel_fn();
    llvm::FunctionCallee wheel_advance_fn();

    llvm::FunctionCallee intra_alloc_fn();
    llvm::FunctionCallee intra_alloc_rooted_fn();
    llvm::FunctionCallee intra_cb_fn();
    llvm::FunctionCallee intra_now_fn();
    llvm::FunctionCallee intra_moment_fn();
    llvm::Constant*      intra_total_gv();
    llvm::FunctionCallee intra_ready_base_fn();
    llvm::FunctionCallee intra_ready_count_fn();
    llvm::FunctionCallee intra_any_fn();
    llvm::FunctionCallee intra_release_fn();
    llvm::FunctionCallee intra_release_rooted_fn();
    llvm::FunctionCallee intra_reset_fn();

    llvm::FunctionCallee inertial_buf_fn();
    llvm::FunctionCallee inertial_decide_fn();
    llvm::FunctionCallee inertial_cb_fn();

    llvm::FunctionCallee intra_event_register_fn();
    llvm::FunctionCallee intra_event_register_group_fn();
    llvm::FunctionCallee intra_event_fire_fn();

    llvm::FunctionCallee dpi_pack_logicvec_fn();
    llvm::FunctionCallee dpi_unpack_logicvec_fn();
    llvm::FunctionCallee dpi_str_out_fn();

    llvm::StructType* rt_svopen_ty();

    llvm::StructType* gc_map_ty();
    llvm::StructType* gc_roots_ty();
    llvm::StructType*    gc_container_ty();
    llvm::StructType* gc_frame_ty();
    llvm::StructType* gc_mutator_ty();
    llvm::StructType* gc_config_ty();
    llvm::FunctionCallee gc_init_fn();
    llvm::FunctionCallee gc_shutdown_fn();
    llvm::FunctionCallee gc_mutator_fn();
    llvm::FunctionCallee gc_alloc_fn();
    llvm::FunctionCallee gc_roots_add_fn();
    llvm::FunctionCallee gc_range_add_fn();
    llvm::FunctionCallee gc_identity_fn();
    llvm::FunctionCallee gc_identity_object_fn();
    llvm::FunctionCallee gc_nba_words_add_fn();
    llvm::FunctionCallee gc_nba_container_add_fn();
    llvm::FunctionCallee gc_container_add_fn();
    llvm::FunctionCallee gc_container_remove_fn();
    llvm::FunctionCallee gc_alloc_slow_fn();
    llvm::FunctionCallee gc_safepoint_slow_fn();
    llvm::FunctionCallee gc_remember_fn();
    llvm::FunctionCallee gc_note_ref_store_fn();
    llvm::FunctionCallee gc_frame_ran_fn();

    llvm::StructType* cover_range_ty();
    llvm::StructType* cover_bin_ty();
    llvm::StructType* cover_point_ty();
    llvm::StructType* cover_type_ty();
    llvm::StructType* cover_config_ty();
    llvm::FunctionCallee cover_init_fn();
    llvm::FunctionCallee cover_new_fn();
    llvm::FunctionCallee cover_ctx_fn();
    llvm::FunctionCallee cover_first_fn();
    llvm::FunctionCallee cover_next_fn();
    llvm::FunctionCallee cover_hit_fn();
    llvm::FunctionCallee cover_start_fn();
    llvm::FunctionCallee cover_start_point_fn();
    llvm::FunctionCallee cover_opt_set_fn();
    llvm::FunctionCallee cover_opt_get_fn();
    llvm::FunctionCallee cover_opt_set_str_fn();
    llvm::FunctionCallee cover_opt_get_str_fn();
    llvm::FunctionCallee cover_type_opt_set_fn();
    llvm::FunctionCallee cover_type_opt_get_fn();
    llvm::FunctionCallee cover_type_opt_set_str_fn();
    llvm::FunctionCallee cover_type_opt_get_str_fn();
    llvm::FunctionCallee cover_set_name_fn();
    llvm::FunctionCallee cover_inst_query_fn(const char* name, llvm::Type* ret);
    llvm::FunctionCallee cover_point_query_fn(const char* name, llvm::Type* ret);
    llvm::FunctionCallee cover_type_query_fn(const char* name, llvm::Type* ret);
    llvm::FunctionCallee cover_type_point_query_fn(const char* name, llvm::Type* ret);
    llvm::FunctionCallee cover_design_coverage_fn();

    // -- Coroutine frame registry --

    void emit_gc_frame_link(llvm::Value* frame_bytes);

    void emit_gc_frame_unlink();

    void emit_gc_frame_resumed();

    // Set or clear rt_gc_frame::open around a park in a task call that can store through
    // a pointer into this frame.
    void emit_gc_frame_open(bool open);

    // Whether a task enable passes a pointer into this coroutine's own frame that the
    // callee can store a class handle through.
    bool task_call_opens_frame(const Function& tf, std::span<const Index> args);

    // -- Allocation --

    bool gc_alloc_is_inline(Ref class_ref);

    llvm::Value* emit_gc_meta_ptr(llvm::Value* obj, const char* nm);

    llvm::Constant* gc_meta_pattern(uint64_t granules, bool fin);

    // `site` is the allocation's rt_alloc_site global for the runtime's located fatal, or
    // null for an allocation that has no statement to name.
    llvm::Value* emit_gc_alloc_fast(Ref class_ref, llvm::Constant* site);

    // -- Safepoints --

    llvm::Value* gc_mutator_cur();

    void emit_gc_safepoint(llvm::Value* wheel);

    void emit_gc_barrier(llvm::Value* owner);

    // What a store through a place may add a handle to: a slot of the place (the default), or
    // a container, whose handle the place is or whose payload it lies in.
    enum class GcWrite : uint8_t { Slot, Container };

    void emit_gc_barrier_for(const Guarded& lv, uint64_t bytes = sizeof(void*), GcWrite what = GcWrite::Slot);

    // The barrier of a mutation that adds a handle to the container `lv` designates.
    void emit_gc_container_barrier(const Guarded& lv);

    // How much design state a store through `lv` writes: the whole signal for a whole-signal
    // place (a whole-aggregate nonblocking store), else one word.
    uint64_t gc_store_bytes(const LValueInfo& lv) const;

    void emit_gc_note_ref_store(llvm::Value* slot, llvm::Value* chain, uint64_t bytes);

    llvm::FunctionCallee gc_note_state_store_fn();

    void emit_gc_state_barrier(const LValue& v, uint64_t bytes, GcWrite what);

    // The field of the state struct that holds the container flag bytes of a signal's region.
    uint32_t gc_flags_field(const SignalSlot& s) const;

    // Append the container flag bytes after the card bytes; returns the field index or
    // Anchor::no_flags when `nflags` is zero.
    uint32_t add_gc_flags(std::vector<llvm::Type*>& fields, uint32_t nflags);

    // The flag bytes a signal's storage needs (0 unless it holds a container of handles), and
    // sets its cflag_base to `first`.
    uint32_t assign_gc_flags(SignalSlot& s, uint32_t first);

    // The field of the state struct that holds the card bytes of a signal's region.
    uint32_t gc_cards_field(const SignalSlot& s) const;

    // Append the card bytes to the fields of a state struct whose signals include one that can
    // reach a class handle; returns the field index or Anchor::no_cards.
    uint32_t add_gc_cards(std::vector<llvm::Type*>& fields, bool any_handle);

    void carry_gc_place(LValueInfo& to, const LValueInfo& from);

    void set_gc_ref_place(LValueInfo& lv, uint32_t index);

    uint32_t intra_idx(Signal sig) const;
    bool              is_intra_target(Signal sig) const;
    llvm::StructType* intra_rec_ty(const SignalSlot& s);
    uint32_t intra_rec_mask(const SignalSlot& s) const;
    uint32_t intra_rec_mm_ptr(const SignalSlot& s) const;
    uint32_t intra_rec_z_ptr(const SignalSlot& s) const;
    uint32_t intra_rec_ctx(const SignalSlot& s) const;
    uint32_t intra_rec_trigs(const SignalSlot& s);
    bool intra_rec_rooted(const SignalSlot& s);
    uint32_t intra_agg_payload(const SignalSlot& s);

    uint32_t arr_idx(Signal sig) const;
    llvm::StructType* arr_rec_ty(const SignalSlot& s);
    uint32_t arr_rec_z_ptr(const SignalSlot&) const;
    uint32_t arr_rec_z_val(const SignalSlot&) const;
    uint32_t arr_rec_mask(const SignalSlot& s) const;
    uint32_t arr_rec_ctx(const SignalSlot& s) const;

    void build_wheel_global();

    static const char* dist_symbol(uint32_t fn);

    void init_state();

    void emit_agg_init(Ref                        type,
                       llvm::Value*               base,
                       std::vector<llvm::Value*>& path,
                       llvm::Type*                root_ty,
                       bool                       object_body = false);

    void emit_agg_deinit(Ref type, llvm::Value* base, std::vector<llvm::Value*>& path,
                         llvm::Type* root_ty);

    void emit_agg_deep_copy(Ref                        type,
                            llvm::Value*               dst,
                            llvm::Value*               src,
                            std::vector<llvm::Value*>& path,
                            llvm::Type*                root_ty);

    llvm::Constant* state_init_fields(llvm::StructType* ty,
                                      const std::vector<const SignalSlot*>& by_field);

    llvm::Constant* root_state_initializer();

    llvm::Constant* scope_state_initializer(const Anchor& a);

    llvm::Constant* const_leaf(llvm::StructType* slot_ty, uint32_t width, bool four_state,
                               bool has_z, std::span<const uint8_t> planes);

    llvm::Constant* const_slot(const SignalSlot& s, std::span<const uint8_t> planes);

    llvm::Constant* const_agg(Ref type, llvm::Type* storage, std::span<const uint8_t>& cursor);

    llvm::Constant* const_data_init(const SignalSlot& s, Ref const_data);

    llvm::Constant* slot_const(const SignalSlot& s);

    void emit_string_slot_op(const SignalSlot& s, llvm::FunctionCallee callee);

    void emit_array_init(const SignalSlot& s);

    llvm::Value* flat_elem_ptr(const LValue& lv);

    llvm::Value* agg_image_ptr(const LValue& lv);

    llvm::StructType* image_elem_slot(const LValueInfo& lv, Ref type);

    llvm::Constant* agg_copy_proto(Ref type, const LValueInfo& slv);

    // The source resolves through its own guard (agg_read_ptr) as the copy forms it.
    void emit_agg_copy(const AggCopyInfo& info, const LValue& dlv, const Guarded& slv);

    // The image of an aggregate place, for a consumer that only reads it: the place
    // where it is valid and the type's power-on image (Table 7-1) where not.
    llvm::Value* agg_read_ptr(const Guarded& g, Ref type);

    llvm::Value* agg_place_ptr(const Guarded& g, Ref type);

    llvm::GlobalVariable* agg_sink_global(Ref type);

    void emit_agg_ret_copy(llvm::Value* dst, const Guarded& slv, Ref type);

    void emit_array_convert_copy(llvm::Value* d_base, llvm::Value* s_base,
                                 llvm::StructType* d_slot, llvm::StructType* s_slot,
                                 uint32_t leaf_width,
                                 uint32_t count, Signal dsig, bool service);

    void emit_array_zdiff_copy(llvm::Value* d_base, llvm::Value* s_base,
                               llvm::StructType* d_slot, llvm::StructType* s_slot,
                               uint32_t leaf_width, bool four_state, uint32_t count, Signal dsig,
                               bool service);

    llvm::Value* field_ptr_var(llvm::Value* base, llvm::Value* off);

    void lower_region(std::span<const Index> region);

    void branch_to(llvm::BasicBlock* bb);

    // -- Types --

    // The type of the value instruction `i` of the current body produces.
    ValueType type_of(Index i) const {
        return types_[static_cast<uint32_t>(i)];
    }

    Ref queue_elem_type(Index queue_lv);

    // -- Value / lvalue access --

    Plane value_of(Index i) const;
    void set_value(Index i, Plane p);

    const Guarded& lvalue_of(Index i) const;
    void set_lvalue(Index i, Guarded lv);

    llvm::Value* str_of(Index i) const;
    void set_str(Index i, llvm::Value* handle);

    llvm::Value* lv_string_ptr(const Guarded& lv, StringUse use);

    llvm::Value* str_sink_global();

    llvm::Value* str_empty_global();

    bool produces_string_temp(Index i);

    bool forwarded_string_store(Index j);

    FunctionId call_func_id(Index i) const;

    void build_str_temps();

    void build_dynarr_temps();

    void build_agg_elem_temps();

    Ref call_return_type(Index i) const;

    void emit_agg_proto_fill(llvm::Value* dst, const DynElem& e);

    // -- Instruction dispatch --

    void lower_inst(Index i);

    // -- Leaves --

    Plane lower_constant(Ref ref);

    void lower_string_constant(Index i, Ref ref);

    llvm::Value* inst_path_handle(uint32_t scope);
    // The global of root holding the borrowed string handle of the path of the
    // instance anchored at `anchor`, created on first use.
    llvm::GlobalVariable* inst_path_global(uint32_t anchor);

    uint32_t body_scope() const;

    void lower_string_concat(Index i);

    Plane lower_string_relation(Inst::Tag tag, Index l, Index r);

    llvm::APInt apint_from_bytes(std::span<const uint8_t> bytes, uint32_t width);

    llvm::ConstantInt* const_from_bytes(std::span<const uint8_t> bytes, uint32_t width);

    // -- State access --

    LValue signal_lvalue(Signal sig);

    LValue local_lvalue(uint32_t index);

    Plane lower_load(const LValue& lv);

    std::vector<llvm::Value*> wide_dyn_args(const LValue& lv, llvm::Value* mmp, llvm::Value* zp, uint32_t width);

    static uint32_t sel_buf_bits(uint32_t n);

    llvm::AllocaInst* sel_plane_buf(uint32_t n, const char* name);

    Plane wide_dyn_load(const LValue& lv);

    void wide_dyn_store_planes(const LValue& lv, llvm::Value* mmp, llvm::Value* zp, uint32_t width,
                               bool four, Plane rhs);

    void wide_dyn_store(const LValue& lv, Plane rhs);

    // A read of a place that may be invalid: its value where valid, the element
    // default (x for 4-state, 0 for 2-state) where not. Same Plane shape as lower_load.
    Plane load_guarded(const Guarded& g);

    // A blocking store to a place that may be invalid, with its wait-queue servicing:
    // both happen only where the place is valid.
    void store_guarded(const Guarded& g, Plane rhs);

    void lower_dyn_array_new(Index i);

    void lower_dyn_array_new_init(Index i);

    void lower_dyn_array_size(Index i);

    void lower_dyn_array_copy(Index i);

    void lower_dyn_array_copy_queue(Index i);

    void lower_dyn_array_reverse(Index i);

    void lower_dyn_array_sort(Index i, bool reversed);

    void lower_dyn_array_shuffle(Index i);

    llvm::AllocaInst* entry_alloca(llvm::Type* ty, const llvm::Twine& name);

    LValue dyn_agg_elem_lvalue(const LValueInfo& container,
                               const DynElem&    e,
                               llvm::Value*      data,
                               llvm::Value*      slot_index);

    Guarded element_select(const LValue& el, const LValueInfo& named, Index at, Index idx_expr,
                           llvm::Value* inrange, llvm::Value* unknown, llvm::Value* extent);

    LValue elem_scratch_lvalue(llvm::Value* ptr, const DynElem& e);

    llvm::Constant* elem_default_const(const DynElem& e);

    void lower_queue_size(Index i);

    void lower_queue_push(Index i, bool front);

    void lower_queue_pop(Index i, bool front);

    void lower_queue_insert(Index i);

    void lower_queue_delete_idx(Index i);

    void lower_queue_delete_all(Index i);

    void lower_queue_copy(Index i);

    void lower_queue_copy_dynarr(Index i);

    void lower_queue_append_range(Index i);

    void lower_queue_reverse(Index i);

    void lower_queue_sort(Index i, bool reversed);

    void lower_queue_shuffle(Index i);

    // -- Associative arrays (LRM 7.8, 7.9) --

    // LRM 7.8.3, 7.8.5. Class handle keys normalize as their 64-bit identity.
    struct AssocKeyInfo {
        bool     wildcard    = false;
        bool     is_string   = false;
        bool     is_agg      = false;
        // True when an aggregate key has a variable-length leaf and needs rt_keybuf_* scratch.
        bool     is_variable = false;
        Ref      key_ty      = Ref::Invalid;
        uint32_t W           = 0;
        bool     is_signed   = false;
    };

    bool key_type_is_variable(Ref type);

    AssocKeyInfo assoc_key_info(Ref assoc_type);

    uint32_t agg_key_bytes(Ref type);

    uint32_t assoc_key_bytes(const AssocKeyInfo& info);

    // Null `valid` means statically valid; false when an x/z bit is present (LRM 7.8.4, 7.8.5, 7.8.6).
    struct AssocKeySpan {
        llvm::Value* ptr   = nullptr;
        llvm::Value* len   = nullptr;
        llvm::Value* valid = nullptr;
    };

    void emit_key_bytes(llvm::Value*     mustval,
                        uint32_t         W,
                        bool             is_signed,
                        llvm::Value*     scratch,
                        llvm::ArrayType* arr_ty,
                        uint32_t         off);

    llvm::Value* key_leaf_word(llvm::Value* mustval, Ref type);
    llvm::Value* key_leaf_value(llvm::Value* word, Ref type);

    std::pair<llvm::Value*, llvm::Value*> normalize_integral_key(llvm::Value* mustval, const AssocKeyInfo& info);

    uint32_t emit_agg_key_bytes(Ref              type,
                                const Guarded&   lv,
                                llvm::Value*     scratch,
                                llvm::ArrayType* arr_ty,
                                uint32_t         off,
                                llvm::Value*&    any_x,
                                bool             is_signed);

    AssocKeySpan normalize_agg_key(const Guarded& key_lv, const AssocKeyInfo& info);

    void emit_variable_agg_key_bytes(Ref type, const Guarded& lv, llvm::Value* any_x_slot, bool is_signed);

    AssocKeySpan normalize_variable_agg_key(const Guarded& key_lv, const AssocKeyInfo& info);

    llvm::Value* integral_key_valid(Plane pl, bool four);

    AssocKeySpan normalize_assoc_key_value(Index key, Ref assoc_type);

    AssocKeySpan normalize_assoc_key_lvalue(const Guarded& key_lv, Ref assoc_type);

    void denormalize_assoc_key(llvm::Value* kptr, llvm::Value* klen, Ref assoc_type,
                               const Guarded& key_lv, Index at);

    llvm::Value* denormalize_key_word(llvm::Value* kptr,
                                      uint32_t     off,
                                      uint32_t     W,
                                      bool         is_signed,
                                      uint32_t     store_width);

    void denormalize_agg_key(Ref type, const Guarded& lv, llvm::Value* kptr, uint32_t& off, bool is_signed);

    void denormalize_variable_agg_key(Ref            type,
                                      const Guarded& lv,
                                      llvm::Value*   kbase,
                                      llvm::Value*&  off,
                                      Index          at,
                                      bool           is_signed);

    Guarded assoc_elem_lvalue(const Guarded& lv, bool for_write);

    // The place a runtime routine writes through: a deferred associative element
    // resolves for write first (the write creates the entry, LRM 7.8).
    Guarded write_dest(Index i);

    void lower_assoc_num(Index i);

    void lower_assoc_exists(Index i);

    void lower_assoc_delete_key(Index i);

    void lower_assoc_delete_all(Index i);

    void lower_assoc_reset(Index i);

    void lower_assoc_copy(Index i);

    void lower_assoc_traverse(Index i, Inst::Tag tag);

    void lower_store(const LValue& lv, Plane rhs);

    void lower_store_nb(const LValue& lv, Plane rhs);

    void stage_dyn_mask(const SignalSlot& s, llvm::Value* bmask);

    void wide_dyn_stage_mask(const LValue& lv, const SignalSlot& s);

    llvm::APInt site_const_mask(const LValueInfo& lv, const SignalSlot& s) const;

    int agg_static_leaf_index(const SignalSlot& s, const std::vector<uint32_t>& fpath) const;

    llvm::APInt leaf_set_mask(const SignalSlot& s, uint32_t leaf) const;

    void register_block_store(const LValueInfo& lv, const SignalSlot& s);

    uint32_t agg_buf_idx(Signal sig) const;

    uint32_t handle_nba_slot(Signal sig) const;

    uint32_t handle_buf_idx(Signal sig) const;

    llvm::StructType* handle_rec_ty(Signal sig);

    void emit_handle_move(llvm::Value* dst, llvm::Value* src, Ref type);

    void emit_handle_whole_nba(Index i);

    void emit_handle_whole_commit(Signal sig);

    uint32_t str_nba_slot(Signal sig) const;

    uint32_t str_buf_idx(Signal sig) const;

    llvm::StructType* str_rec_ty();

    void emit_string_whole_nba(const LValue& lv, Index rhs);

    void emit_string_whole_commit(Signal sig);

    uint32_t agg_max_leaf_bytes(Ref type);

    llvm::StructType* agg_rec_ty(const SignalSlot& s);

    bool agg_rec_rooted(const SignalSlot& s);

    uint32_t agg_rec_payload(const SignalSlot& s);

    uint32_t agg_rec_ctx(const SignalSlot& s);

    llvm::Value* agg_arg_ptr(const Guarded& lv, Ref type, ArgDir dir);

    llvm::Value* agg_slot_ptr(const LValue& lv);

    void emit_agg_nba(const LValue& lv, Plane rhs);

    void emit_agg_array_commit(Signal sig, llvm::Value* /*state*/);

    void emit_array_nba(const LValue& lv, Plane rhs);

    llvm::Value* intra_pack_mm(const SignalSlot& s, Plane& rhs);

    void fill_intra_payload(const LValue& lv, Plane rhs, llvm::StructType* rt, llvm::Value* rec);

    void fill_intra_agg_payload(const LValue& lv, Plane rhs, llvm::StructType* rt, llvm::Value* rec);

    // `restates`: the arm copies a plain NBA that already created its update (emit_intra_nba_ordered).
    void emit_intra_nba_arm(const LValue& lv, Plane rhs, llvm::Value* ticks, bool restates);

    void emit_intra_nba_ordered(const LValue& lv, Plane rhs);

    void emit_inertial_arm(const LValue& lv, Plane rhs, llvm::Value* ticks);

    void emit_intra_event_arm(const LValue& lv, Plane rhs, llvm::Value* count,
                              llvm::ArrayRef<llvm::Value*> trig_ids, llvm::ArrayRef<TraceTrigger> traced);

    void emit_intra_commit(Signal sig);

    void emit_intra_agg_commit(Signal sig);

    void emit_array_commit(Signal sig, llvm::Value* state);

    void service_any_waiters(Signal sig);

    llvm::Value* merge_bits(llvm::Value* old, llvm::Value* ins, llvm::Value* off, llvm::Value* mask,
                            llvm::Value* nmask);

    // -- Dynamic bit/part-select bounds (LRM 11.5.1) --
    // Shift amounts are clamped below width so masking is poison-free.

    llvm::Value* low_ones(uint32_t W, llvm::Value* n);

    llvm::Value* range_bits(uint32_t W, llvm::Value* lo, llvm::Value* hi);

    llvm::Value* align_shl(llvm::Value* v, llvm::Value* s, uint32_t W);

    llvm::Value* smin(llvm::Value* a, llvm::Value* b);
    llvm::Value* smax(llvm::Value* a, llvm::Value* b);

    // LRM 11.5.1.
    struct SelectVerdict {
        llvm::Value* fully   = nullptr;
        llvm::Value* partial = nullptr;
    };

    // A select with a run-time index: sets the mask and the verdicts for it.
    SelectVerdict set_select_bounds(LValueInfo&  lv,
                                    llvm::Value* cbase,
                                    uint32_t     cwidth,
                                    uint32_t     selw,
                                    llvm::Value* idx_unknown);

    std::optional<SelectVerdict> resolve_constant_select(Guarded&     lv,
                                                         llvm::Value* cbase,
                                                         uint32_t     cwidth,
                                                         llvm::Value* idx_unknown);

    static bool wide_dyn_storage(uint32_t sw);

    // -- Select indexes at their own width and signedness (LRM 7.4.5, 11.5.1) --

    // A bit / part-select index operand as the i64 added to a bit offset; one wider
    // than 64 bits is checked against a bound no container reaches.
    llvm::Value* select_index(Plane idx, ValueType t);

    // An unpacked-array element: `pos` is its 0-based position (meaningful only
    // when `in_range`), `in_range` the verdict without the x/z term.
    struct ElemPos {
        llvm::Value* pos      = nullptr;
        llvm::Value* in_range = nullptr;
    };

    ElemPos fixed_elem_pos(Plane idx, ValueType t, int32_t left, int32_t right);

    // A dynamic-array / queue index `idx < len`; `idx64` addresses the element
    // only when `below`.
    struct ElemBelow {
        llvm::Value* idx64 = nullptr;
        llvm::Value* below = nullptr;
    };

    ElemBelow elem_index_below(Plane idx, ValueType t, llvm::Value* len);

    llvm::Value* store_mask(const LValueInfo& lv, uint32_t sw);

    llvm::Value* place_val(const LValueInfo& lv, llvm::Value* v_iw, uint32_t sw);

    llvm::Value* merge_sel(llvm::Value* old, llvm::Value* ins_iw, const LValueInfo& lv, uint32_t sw,
                           llvm::Value* mask);

    static bool is_zero_const(llvm::Value* v);

    static bool selects_whole(const LValueInfo& lv);

    llvm::Value* window_mask(const LValueInfo& lv, uint32_t sw);

    // `slow_of` must not branch again.
    static bool has_fast_path(const LValueInfo& lv) {
        return lv.dyn_sel && lv.dyn_fast && lv.nest_valid != nullptr && !lv.wide_dyn;
    }

    static LValue plain_of(LValue lv) {
        lv.dyn_sel          = false;
        lv.range_mask_outer = false;
        lv.nest_valid       = nullptr;
        return lv;
    }

    static LValue slow_of(LValue lv) {
        lv.dyn_fast = false;
        return lv;
    }

    template<class Fast, class Slow>
    void select_paths(llvm::Value* cond, Fast&& fast, Slow&& slow) {
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* yes  = llvm::BasicBlock::Create(ctx_, "sel.plain", fn);
        auto* no   = llvm::BasicBlock::Create(ctx_, "sel.masked", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "sel.cont", fn);
        // The mask path is the rare one (an index out of range or unknown), as in
        // Guarded::when_valid.
        b_.CreateCondBr(cond, yes, no, llvm::MDBuilder(ctx_).createBranchWeights(1u << 20, 1));
        b_.SetInsertPoint(yes);
        fast();
        b_.CreateBr(cont);
        b_.SetInsertPoint(no);
        slow();
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }

    template<class Fast, class Slow>
    Plane select_paths_read(llvm::Value* cond, Fast&& fast, Slow&& slow) {
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* yes  = llvm::BasicBlock::Create(ctx_, "sel.plain", fn);
        auto* no   = llvm::BasicBlock::Create(ctx_, "sel.masked", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "sel.cont", fn);
        b_.CreateCondBr(cond, yes, no, llvm::MDBuilder(ctx_).createBranchWeights(1u << 20, 1));
        b_.SetInsertPoint(yes);
        const Plane a     = fast();
        auto*       a_end = b_.GetInsertBlock();
        b_.CreateBr(cont);
        b_.SetInsertPoint(no);
        const Plane c     = slow();
        auto*       c_end = b_.GetInsertBlock();
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
        const auto merge = [&](llvm::Value* x, llvm::Value* y) -> llvm::Value* {
            if (x == nullptr) {
                return nullptr;
            }
            auto* phi = b_.CreatePHI(x->getType(), 2);
            phi->addIncoming(x, a_end);
            phi->addIncoming(y, c_end);
            return phi;
        };
        return { merge(a.mm, c.mm), merge(a.z, c.z), merge(a.fp, c.fp) };
    }

    void stage_partial(const LValue& lv, const SignalSlot& s, Plane rhs);

    // -- Constant selects touch only the words they cover (LRM 11.5.1) --
    struct StaticWindow {
        uint32_t at  = 0;
        uint32_t pad = 0;
        uint32_t len = 0;
    };

    static std::optional<StaticWindow> static_window(const LValueInfo& lv);

    // Bits [lo, lo + n) of a plane of `field_bits` bits at `ptr`, as an i(n); and the
    // same bits overwritten with `v` or set.
    llvm::Value* load_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, uint32_t n);

    void store_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, llvm::Value* v);

    void set_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, uint32_t n);

    Plane load_window(const LValue& lv, const StaticWindow& w);

    // Store `rhs` through a window into the planes at `mm` / `z` (the live slot or an
    // NBA shadow of the same shape); `z` is null for a slot without a z field.
    void store_window(const LValueInfo& lv, const StaticWindow& w, llvm::Value* mm, llvm::Value* z, Plane rhs);

    // -- System tasks --

    void lower_timeformat(Index i);

    void lower_strobe_pend(Index i);

    void lower_reactive_pend(Index i);

    // The waiter queue of one `expect`, by flat monitor: a root global
    // `{ i32 count, parked handles }` (expect_queue_ty).
    llvm::GlobalVariable* expect_queue(uint32_t monitor);

    llvm::Value* expect_queue_ptr(uint32_t monitor);

    llvm::Value* expect_trace_id(uint32_t monitor);

    // The type of an `expect` queue, `{ i32, [cap x ptr] }`, and the slot of the
    // parked handle `idx` of the queue at `queue`.
    llvm::StructType* expect_queue_ty();
    llvm::Value*      expect_handle_slot(llvm::Value* queue, llvm::Value* idx);

    void lower_expect_wait(Index i);

    void lower_expect_wake(Index i);

    llvm::Value* pend_record_slot();

    void emit_finish_exit();

    void emit_finish_check(bool callee_may_finish);

    bool callee_may_finish(FunctionId id) const;

    bool virtual_call_may_finish() const;

    void lower_finish(Index i);

    void lower_case_viol(Index i);

    SourceText loc_text(Index i) const;

    llvm::Value* bounds_index(Index idx_expr);

    // The rt_bounds_what enum (Runtime.h), which picks the report's wording.
    enum class BoundsWhat : int32_t {
        Element   = 0,
        Bit       = 1,
        Part      = 2,
        Char      = 3,
        QueueOp   = 4,
        EmptyPop  = 5,
        AssocKey  = 6,
    };

    llvm::Constant* bounds_site_global(const SourceText& idx, const SourceText& acc,
                                       const std::string& name, BoundsWhat what, int32_t left,
                                       int32_t right, int32_t width = 1);

    std::string bounds_name(const LValueInfo& lv) const;

    std::string queue_site_name(const LValueInfo& lv, uint64_t bound) const;

    void add_elem_bounds_check(LValueInfo& target, Index at, const LValueInfo& named, Index idx_expr,
                               llvm::Value* inrange, llvm::Value* unknown, llvm::Value* extent,
                               int32_t left = 0, int32_t right = 0);

    void add_select_bounds_check(LValueInfo& target, Index at, Index off_expr, const SelectVerdict& v,
                                 BoundsWhat what, uint32_t container_width, uint32_t sel_width);

    void emit_string_bounds_check(Index at, llvm::Value* str, Index idx_expr, const std::string& name,
                                  bool is_write);

    void emit_queue_bounds_check(Index at, llvm::Value* handle, Index idx_expr, const LValueInfo& named,
                                 bool allow_append);

    void emit_empty_pop_bounds_check(Index at, llvm::Value* handle, const LValueInfo& named);

    void emit_assoc_key_bounds_check(llvm::Value* kvalid, const LValueInfo& lv, bool for_write);

    void emit_bounds_report(const BoundsCheck& bc, bool is_write);

    void emit_bounds_reports(const LValueInfo& lv, bool is_write);

    // Mirrors `rt_null_site` and `rt_null_kind` in Runtime.h (LRM 8.4, 25.9).
    enum class NullKind : int32_t { Class = 0, Iface = 1 };

    llvm::Constant* null_site_global(const SourceText& at, NullKind kind);

    void emit_null_handle_check(llvm::Value* handle, Index at, NullKind kind = NullKind::Class);

    llvm::Constant* ref_site_global(const SourceText& at, std::string_view formal);

    void emit_ref_name_table();

    void emit_ref_epoch_check(const RefBinding& rb);

    // `--sanitize=divzero`: report, then fall through, when the i1 `divisor_zero` holds
    // for the divide or modulo being lowered. Nothing is emitted when it is off.
    void emit_divzero_check(llvm::Value* divisor_zero);

    void lower_tagged_check(Index i);

    llvm::Constant* tagged_site_global(const SourceText& at, const TaggedCheckInfo& info);

    llvm::Constant* alloc_site_global(const SourceText& at, std::string_view what, std::string_view name = {});

    void lower_severity(Index i);

    void lower_fflush(Index i);

    void lower_fopen_fd(Index i);

    void lower_fopen_mcd(Index i);

    void lower_system(Index i);

    void lower_cover_query(Index i);

    void lower_cover_ctl(Index i);

    void lower_fclose(Index i);

    void lower_file_unary(Index i, const char* fn);

    void lower_ungetc(Index i);

    void lower_fseek(Index i);

    void lower_fgets(Index i);

    std::tuple<llvm::Value*, llvm::Value*, uint32_t, uint32_t> string_dest(const Guarded& g, const char* who);

    // LRM 21.3.3. A runtime format passes rt_string_data directly (NUL-terminated, borrowed for the call).
    struct FormatArg {
        llvm::Value* fmt;
        llvm::Value* dyn;
    };
    FormatArg format_arg(Index i, Index fmt_value, ExtraIndex fmt, uint32_t fmt_len, TickScale scale);

    void lower_sformat(Index i);

    void lower_sformatf(Index i);

    void lower_ferror(Index i);

    void lower_scanf(Index i);

    void lower_test_plusargs(Index i);

    void lower_value_plusargs(Index i);

    std::pair<llvm::Value*, uint32_t> spill_ascii(Index v, const char* name);

    // forward=1 for natural byte order (string); forward=0 for little-endian packed ASCII.
    struct AsciiArg {
        llvm::Value* ptr;
        llvm::Value* len;
        llvm::Value* fwd;
    };
    AsciiArg spill_ascii_arg(Index v, const char* name);

    std::pair<llvm::Value*, uint32_t> mem_inner_dims(Ref array_type);

    struct MemTarget {
        llvm::Value*                      mm_base = nullptr;
        llvm::Value*                      z_base  = nullptr;
        uint32_t                          stride  = 0;
        uint32_t                          width   = 0;
        bool                              four_state = false;
        std::pair<llvm::Value*, uint32_t> inner;
        llvm::Value* left  = nullptr;
        llvm::Value* right = nullptr;
        // i64 values: the words at positions [lo_word, lo_word + word_count), counted
        // from `left`, exist; a count of 0 means the target names none.
        llvm::Value* lo_word    = nullptr;
        llvm::Value* word_count = nullptr;
        // i64 values: the ring of a queue (see rt_readmem); 0 and 0 for any other array.
        llvm::Value* ring_head = nullptr;
        llvm::Value* ring_cap  = nullptr;
        bool            assoc       = false;
        llvm::Value*    assoc_handle = nullptr;
        llvm::Constant* assoc_ops    = nullptr;
        uint32_t        key_width    = 0;
        bool            key_signed   = false;
        uint32_t        z_off        = 0;
        llvm::Value*    assoc_valid  = nullptr;
        LValueInfo place;
        bool       container = false;
    };

    MemTarget resolve_mem_target(Index       target,
                                 Ref         type,
                                 Ref         base_type,
                                 uint32_t    slice,
                                 Index       slice_base,
                                 Index       slice_end,
                                 const char* task);

    void finish_mem_load(const MemTarget& t, llvm::Value* changed, const char* prefix);

    void lower_fread_word(Index i);

    void lower_fread_mem(Index i);

    void lower_readmem(Index i);

    // -- Value-change dump (VCD, LRM §21.7) --

    llvm::Constant* finishing_gv();

    llvm::Constant* vcd_active_gv();
    void emit_guarded_vcd_touch(llvm::FunctionCallee                                  fn,
                                llvm::function_ref<llvm::SmallVector<llvm::Value*, 2>()> make_args,
                                llvm::Value* extra = nullptr);

    bool design_uses_vcd() const;

    llvm::Value* defer_gen_ptr();

    llvm::Value* defer_gen_ptr_for(uint32_t g);

    void emit_defer_gen_bump();

    // `delta` is 1 at a resume or activation start, kGenDisableBump at a `disable`.
    void emit_defer_gen_bump_at(llvm::Value* gen, uint64_t delta = 1);

    // LRM 16.4.2. Null where nothing can flush.
    llvm::Value* gen_global();

    llvm::Value* load_gen();

    void store_gen(llvm::Value* gen);

    // The generation this body republishes after a resume, or null when it has none.
    llvm::Value* body_gen();

    bool fn_needs_gen(FunctionId id) const;

    void build_vcd_index();

    void vcd_index_scope(const InstanceScope& sc, uint32_t& next);

    void vcd_index_signal(Signal sig, uint32_t& next);

    llvm::Value* vcd_index_value(Signal sig, int32_t base);

    void vcd_touch_lvalue(const LValueInfo& lv);

    void vcd_touch_signal(Signal sig);
    bool vcd_touch_bound(Signal sig);

    void vcd_touch_array(Signal sig);

    void vcd_touch_event_obj(llvm::Value* obj);

    void vcd_touch_event_unused(Signal sig);

    void lower_dump_file(Index i);

    void lower_dump_limit(Index i);

    void lower_dump_vars();

    // The dump registration is a table that one loop of root walks:
    // a scope, an upscope, a scalar $var or an unpacked array's $vars per row.
    struct VcdRows;

    void vcd_plan_scope(VcdRows& rows, std::string_view name, uint32_t kind);

    void vcd_plan_scope_tree(VcdRows& rows, const InstanceScope& sc);
    void vcd_plan_alias(VcdRows& rows, const InstanceScope::Alias& a);

    const char* vcd_unrepresentable(Ref type) const;

    void vcd_plan_var(VcdRows& rows, Signal sig, bool hidden = false);

    // The function of root that registers every dumped signal (lower_dump_vars).
    llvm::Function* vcd_register_fn();

    void lower_dump_control(DumpCtl ctl);

    void lower_ret_void();

    void lower_ret(Index value);

    void lower_call_inst(Index i);

    llvm::Value* load_vtable_callee(const VirtualCallInfo& vci, Index at);

    void lower_virtual_call_inst(Index i);

    void lower_call_common(Index i, const Function& f, llvm::FunctionType* fnty,
                           llvm::Value* callee, llvm::Value* record, ExtraSlice arg_slice);

    static uint32_t dpi_nchunks(uint32_t w);

    llvm::Value* dpi_spill_words(llvm::Value* plane, uint32_t nchunks);
    llvm::Value* dpi_load_words(llvm::Value* buf, uint32_t nchunks, uint32_t w);

    llvm::Value* dpi_vec_alloca(DpiCType ct, uint32_t nchunks);

    void dpi_vec_copyin(DpiCType ct, Plane pl, bool four, uint32_t w, llvm::Value* scratch);

    Plane dpi_vec_copyout(DpiCType ct, llvm::Value* scratch, uint32_t w);

    struct OaMarshalBack {
        bool              is_logic;
        llvm::Value*      buf;     // svVecVal scratch the C wrote
        llvm::Value*      storage; // `[N x slot]` design storage
        llvm::StructType* slot;    // element slot type
        uint32_t          ew;
        uint32_t          n;
        uint32_t          nch;
        uint32_t          has_z;
    };

    llvm::Value* dpi_oa_buf_elem(llvm::Value* buf, uint32_t total, bool is_logic, llvm::Value* flat);

    void emit_dpi_oa_pack_ir(llvm::Value* storage, llvm::Value* buf, llvm::StructType* slot,
                             uint32_t n, uint32_t ew, uint32_t nch, bool has_z, bool is_logic);

    void emit_dpi_oa_unpack_ir(llvm::Value* buf, llvm::Value* storage, llvm::StructType* slot,
                               uint32_t n, uint32_t ew, uint32_t nch, bool has_z, bool is_logic);

    Ref open_array_type_ref(Index a);

    llvm::Value* emit_svopen(llvm::Value* data, llvm::Value* left, llvm::Value* right,
                             llvm::Value* nelem, llvm::Value* elem_bytes, llvm::Value* ew,
                             llvm::Value* is_logic);

    llvm::Value* build_dpi_dynarray_desc(const LValue& lv, Ref arr_ref, DpiCType elem_ct);

    llvm::Value* build_dpi_open_array_desc(Index a, DpiCType elem_ct, ArgDir dir,
                                           std::vector<OaMarshalBack>& backs);

    llvm::GlobalVariable* dpi_caller_gv(llvm::GlobalVariable*& slot, llvm::Type* ty, const char* name);
    llvm::GlobalVariable* dpi_in_task_gv();
    llvm::GlobalVariable* dpi_caller_proc_gv();
    llvm::GlobalVariable* dpi_caller_home_gv();
    llvm::GlobalVariable* dpi_caller_rng_gv();

    // Save/restore (not set/clear) because import tasks can nest.
    struct DpiCallerSave {
        llvm::Value* in_task = nullptr;
        llvm::Value* proc    = nullptr;
        llvm::Value* home    = nullptr;
        llvm::Value* rng     = nullptr;
    };

    DpiCallerSave dpi_publish_caller();

    void dpi_restore_caller(const DpiCallerSave& saved);

    void lower_dpi_call(Index i, const CallInfo& ci, const Function& f);

    bool design_uses_dpi() const;

    // LRM 35.5.3.
    void         build_dpi_scopes();
    std::string  dpi_scope_name(const Function& declaring, const std::string& text) const;
    uint32_t     dpi_scope_of(const Function& declaring, const std::string& text) const;
    llvm::Value* dpi_scope_value(FunctionId callee);

    void emit_dpi_exports();

    llvm::Type* dpi_export_c_param_ty(DpiCType ct, ArgDir dir);

    struct ExpOut {
        llvm::Value* c_ptr;  // the C output pointer (scalar*) or svVecVal*
        llvm::Value* mm_ptr; // SV out ABI: the iW cell, or i(2W) when 4-state
        llvm::Value* z_ptr;  // SV out ABI: iW cell, null when 2-state
        DpiCType     ct;
        uint32_t     w;
        bool         four; // the formal's domain
    };

    void emit_dpi_export_copyout(const std::vector<ExpOut>&       outs,
                                 const std::vector<llvm::Value*>& str_temps);

    // One C-callable thunk for a c_identifier, over the exports of it (one per scope that
    // exports it, in the order the design declares them).
    void emit_dpi_export(const std::vector<const DpiExport*>& targets);

    llvm::Value* dpi_arg_to_c(DpiCType t, Plane p, bool four);

    Plane dpi_c_to_plane(DpiCType t, llvm::Value* r);

    llvm::Value* record_slot();

    llvm::StructType* fork_record_ty(bool detached);

    llvm::Value* fork_live_slot();

    void emit_fork_record_abandon();

    llvm::Value* fork_record_slot();

    void emit_fork_record_release(llvm::IRBuilder<>& b, llvm::Value* rec);

    void lower_fork_inst(Index i);

    void lower_task_call_inst(Index i);

    llvm::Value* build_rt_args(std::span<const Index> args, std::span<const uint32_t> signs);

    void lower_display(Index i);

    void lower_fdisplay(Index i);

    void emit_display(const DisplayInfo& info, llvm::Value* desc);

    void emit_display_to(const DisplayInfo& info, llvm::Value* desc, llvm::FunctionCallee sink);

    void store_field(llvm::StructType* sty, llvm::Value* elt, unsigned idx, llvm::Value* v);

    // -- Plane helpers --

    static uint32_t bits_of(llvm::Value* v);
    static uint32_t width_of(Plane a, bool four);

    llvm::Value* must_of(Plane a, bool four);
    llvm::Value* must_of(Index i);
    llvm::Value* may_of(Plane a, bool four);

    llvm::Value* z_of(Plane a, bool four);

    Plane two_val(llvm::Value* v);
    Plane known_plane(llvm::Value* v, bool four_state);

    // The 4-state encoding of `a`: `a` itself when `four`, else must == may == a, z = 0.
    Plane to_four(Plane a, bool four);

    Plane packed(llvm::Value* must, llvm::Value* may, llvm::Value* z);

    llvm::Value* any_unknown(Plane a, bool four);
    llvm::Value* any_unknown(Index i);

    Plane bit_plane(llvm::Value* must_i1, llvm::Value* may_i1);

    Plane cast_plane(Plane a, bool four, uint32_t to, bool sign);

    Plane lower_conversion(Inst::Tag tag, Plane a, ValueType from, ValueType to);

    llvm::Value* xz_mask(Plane a, Plane b, uint32_t w);

    Plane lower_net_res(Index i);

    Plane lower_strength_res(Index i);

    Plane lower_net_pull(Plane a, bool four, uint32_t pull);

    // -- Real (floating point) helpers --
    // Stored and passed as IEEE-754 bit patterns in 2-state iW slots.

    llvm::Type* fp_ty(uint32_t width);

    Plane real_plane(llvm::Value* fp);

    llvm::Value* fp_of(Plane a);

    Plane real_to_planes(llvm::Value* fp);

    llvm::Value* planes_to_real(Plane a, uint32_t width);

    Plane lower_real_arith(Inst::Tag tag, Plane a, Plane b);

    Plane lower_real_compare(Inst::Tag tag, Plane a, Plane b);

    Plane lower_ftoi(Inst::Tag tag, Plane v, ValueType to);

    Plane lower_real_mux(Plane cond, bool cond_four, Plane a, Plane b);

    llvm::Value* lower_string_mux(Plane cond, bool cond_four, Index a, Index b);

    llvm::Value* libm_call(const char* name, llvm::Value* x, llvm::Value* y = nullptr);

    llvm::Value* rotl64(llvm::Value* x, unsigned k);

    llvm::Value* emit_xoshiro_next(llvm::Value* rng);

    Plane lower_urandom(llvm::Value* rng = nullptr);

    Plane lower_real_math_unary(Index i);

    Plane lower_real_math_binary(Index i);

    // -- Arithmetic: any X/Z in an operand makes the whole result X --

    Plane lower_arith(Inst::Tag tag, Plane a, Plane b, bool four);

    Plane lower_divmod(Inst::Tag tag, Plane a, Plane b, bool four);

    // A multiply, divide or modulo of two iW values through the runtime routine `routine`
    // (rt_wide_mul, rt_wide_udiv, ...): spill both to word buffers, call, reload.
    llvm::Value* wide_arith(const char* routine, llvm::Value* a, llvm::Value* b);

    // a * b as iW, wrapping: LLVM's `mul` up to `wide_arith_bits`, rt_wide_mul above.
    llvm::Value* lower_mul(llvm::Value* a, llvm::Value* b);

    Plane lower_pow(Plane a, bool a_four, Plane b, bool b_four, bool base_signed, bool exp_signed);

    // -- Bitwise: AND/OR are monotone, so one op on the packed planes does both;
    // the result is never Z, so z is cleared. --

    Plane single_bit_lut(uint32_t lut, Plane a, Plane b);

    Plane lower_bitwise(Inst::Tag tag, Plane a, Plane b, bool four);

    Plane lower_bnot(Plane a, bool four);

    // -- Reductions -> 1-bit (chained AND/OR/XOR over the bits). --

    Plane lower_reduce(Inst::Tag tag, Plane a, bool four);

    Plane lower_bit_index(Inst::Tag tag, Plane a, bool four);

    llvm::Value* count_bits_pop(Plane a, bool four, uint32_t mask);

    Plane lower_count_bits(Plane a, bool four, uint32_t mask);

    Plane lower_onehot(Plane a, bool four, bool allow_zero);

    Plane lower_isunknown(Plane a, bool four);

    Plane lower_clog2(Plane a, bool four);

    // -- Shifts: X/Z in the count makes the whole result X; value planes shift. --

    Plane lower_shift(Inst::Tag tag, Plane a, bool a_four, Plane amt, bool amt_four);

    // -- Comparisons -> 1-bit (LRM 11.4.4, 11.4.5) --

    template <class ColdF, class FastF>
    Plane branchy_bit(llvm::Value* unknown, ColdF cold_mm, FastF fast_bit) {
        auto* x_bb   = llvm::BasicBlock::Create(ctx_, "bit.x", fn_);
        auto* val_bb = llvm::BasicBlock::Create(ctx_, "bit.val", fn_);
        auto* end_bb = llvm::BasicBlock::Create(ctx_, "bit.end", fn_);

        llvm::CondBrInst* br = b_.CreateCondBr(unknown, x_bb, val_bb);
        br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

        b_.SetInsertPoint(x_bb);
        llvm::Value* x_mm = cold_mm();
        b_.CreateBr(end_bb);

        b_.SetInsertPoint(val_bb);
        llvm::Value* c      = fast_bit();
        llvm::Value* val_mm = bit_plane(c, c).mm;
        b_.CreateBr(end_bb);

        b_.SetInsertPoint(end_bb);
        llvm::PHINode* mm = b_.CreatePHI(int_ty(2), 2);
        mm->addIncoming(x_mm, x_bb);
        mm->addIncoming(val_mm, val_bb);
        return { mm, zero(1) };
    }

    std::pair<llvm::Value*, llvm::Value*> container_len_base(llvm::Value* handle, Ref type);

    llvm::Value* queue_ring_slot(llvm::Value* head, llvm::Value* idx, llvm::Value* cap);

    LValue container_elem_lvalue(llvm::Value* handle, llvm::Value* data, Ref type, const DynElem& e, llvm::Value* idx);

    LValue tmp_elem_lvalue(llvm::Value* data, const DynElem& e, llvm::Value* idx);

    Plane emit_container_eq_loop(const Guarded& lhs, const Guarded& rhs, Ref type, const DynElem& e, AggEqMode mode);

    Plane emit_assoc_eq_loop(const Guarded& lhs, const Guarded& rhs, Ref type, AggEqMode mode);

    bool agg_eq_four(Ref type, AggEqMode mode);

    Plane lower_agg_eq(const Guarded& lhs, const Guarded& rhs, Ref type, AggEqMode mode);

    Plane lower_compare(Inst::Tag tag, Plane a, Plane b, bool four);

    Plane lower_case_compare(Inst::Tag tag, Plane a, Plane b, bool four);

    Plane lower_inside_set(Index i);

    Plane lower_wildeq(Plane a, Plane b, bool four);

    // -- Logical and/or/not -> 1-bit, three-valued. --

    // Per-operand truth (i1): definitely-true (some must bit) / definitely-false
    // (no may bit). Unknown is neither.
    struct Truth {
        llvm::Value* t;
        llvm::Value* f;
    };
    Truth truth_of(Plane a);

    // i1: whether a 2-state value is nonzero, its truth in a logical operator.
    llvm::Value* nonzero(Plane a);

    Plane lower_logical(Inst::Tag tag, Plane a, bool a_four, Plane b, bool b_four);

    Plane lower_lnot(Plane a, bool four);

    Plane lower_limplies(Plane a, bool a_four, Plane b, bool b_four);

    Plane lower_lequiv(Plane a, bool a_four, Plane b, bool b_four);

    // -- Select: known condition selects (one packed select); unknown merges bitwise
    // (X where the arms disagree). --

    Plane lower_select(Plane cond, bool cond_four, Plane a, Plane b, bool four);

    // -- Concat / Repl / stream reversal: first operand occupies the most-significant bits.
    // Replication and block reversal are built from independent terms. --

    Plane lower_concat(Index i);

    // The bytes of `v` (a whole number of them) in reverse order.
    llvm::Value* byte_reverse(llvm::Value* v, uint32_t w);

    llvm::Value* reverse_blocks(llvm::Value* v, uint32_t w, uint32_t slice);

    Plane lower_stream_reverse(Plane v, bool four, uint32_t slice);

    // `count` copies of the `part_width`-bit value `v`, side by side, as one iW value.
    llvm::Value* replicate(llvm::Value* v, uint32_t part_width, uint32_t count);

    Plane lower_repl(Plane v, bool four, uint32_t part_width, uint32_t count);

    // -- Control flow: if/else with two regions. X/Z condition takes else. --

    void lower_cond(Index i);

    void lower_switch(Index i);

    void lower_select_lazy(Index i);

    // -- Control flow: for/while/forever (X/Z exits) --

    void lower_loop(Index i);

    // -- Control flow: named block targeted by `disable` (LRM 9.6.2) --

    void lower_named_block(Index i);

    llvm::Value* block_node(uint32_t label);

    llvm::Value* event_wait_node(uint32_t k);

    void lower_disable_remote(Index i);

    void emit_node_force_wake(llvm::Value* node, llvm::Value* hdl, llvm::BasicBlock* after);

    void lower_disable_list(uint32_t target);

    void emit_task_abort_poll();

    void emit_disable_poll();

    // The landing a thread's outermost block is left through when a `disable` marked it
    // (OpenNamedBlock::kill): ABORT on the block, then the block's end.
    llvm::BasicBlock* disable_kill_landing(size_t j);

    // Whether the thread being lowered ends when the named block `blk` does.
    bool thread_ends_with_block(Index blk) const;

    // The task a fork child's body is, when that is one direct task enable, else null.
    const Function* direct_task_callee() const;

    // A fork child that ends because a `disable` marked it reads KILLED (LRM 9.7).
    void emit_proc_disable_kill();

    // The polls after a park (a `disable` or `kill` that landed while parked), as lower_region
    // emits them after an op that suspends (TagInfo::suspends).
    void emit_resume_polls();

    llvm::Value* emit_abort_pending();

    void emit_wait_abort_exit(llvm::BasicBlock* leave);

    llvm::StructType* pcb_ty();

    // The full rt_proc field table (Runtime.h). Fields only the runtime touches are
    // listed too, so the indices stay a complete map of the layout.
    static constexpr uint32_t                  kPcbCtl        = 0;
    [[maybe_unused]] static constexpr uint32_t kPcbRefs       = 1;
    static constexpr uint32_t                  kPcbActs       = 2;
    static constexpr uint32_t                  kPcbWaiters    = 3;
    static constexpr uint32_t                  kPcbRng        = 4;
    [[maybe_unused]] static constexpr uint32_t kPcbJoinRec    = 5;
    static constexpr uint32_t                  kPcbObj        = 6;
    [[maybe_unused]] static constexpr uint32_t kPcbParent     = 7;
    static constexpr uint32_t                  kPcbFirstChild = 8;
    [[maybe_unused]] static constexpr uint32_t kPcbNextSib    = 9;
    [[maybe_unused]] static constexpr uint32_t kPcbPrevSib    = 10;
    static constexpr uint32_t                  kPcbNextMarked = 11;

    // LRM 9.7 `process::state`, the values slang's synthesized enum assigns, plus
    // the flags that share the word (RT_PROC_* in Runtime.h).
    static constexpr uint32_t kProcFinished  = 0;
    static constexpr uint32_t kProcRunning   = 1;
    static constexpr uint32_t kProcWaiting   = 2;
    static constexpr uint32_t kProcSuspended = 3;
    static constexpr uint32_t kProcKilled    = 4;
    static constexpr uint32_t kProcStateMask = 7;
    static constexpr uint32_t kProcStatic    = 1u << 8;
    // `kill` requested: the thread aborts at its next poll point.
    static constexpr uint32_t kProcAbort     = 1u << 9;
    // Woken while SUSPENDED, so `resume` owes it a push rather than a re-park.
    static constexpr uint32_t kProcWakePend  = 1u << 10;
    // Suspended itself: no source can wake it, only `resume`.
    static constexpr uint32_t kProcSelfPark  = 1u << 11;
    // Parked in `wait fork`, woken when the last live descendant completes.
    static constexpr uint32_t kProcWaitFork  = 1u << 12;
    // Announced as WAITING to whatever waits on `status()`: the next park is no news.
    static constexpr uint32_t kProcSeenWait = 1u << 13;
    // The task activation that last returned in this thread was ended by a `disable`.
    static constexpr uint32_t kProcDisabledTask = 1u << 14;

    llvm::Value* proc_arg();

    llvm::Value* pcb_field(llvm::Value* pcb, uint32_t field);

    llvm::GlobalVariable* proc_pcb_table();

    llvm::Value* proc_pcb_slot(uint32_t proc_index);

    llvm::Value* program_root_pcb(llvm::Value* inst);

    void emit_proc_state(uint32_t from, uint32_t to);

    uint32_t proc_status_notify() const;

    void emit_proc_status_notify(llvm::Value* pcb, llvm::Value* skip_flag = nullptr);

    void emit_proc_park_notify();

    llvm::Value* emit_proc_object(llvm::Value* pcb, Ref class_ref);

    llvm::Value* proc_pcb_of(llvm::Value* handle, Index at);

    llvm::StructType* proc_obj_body_ty();

    // Wake every thread parked on the waiter list at `head`. `who` names the thread whose
    // completion does it, for the trace (null: not known).
    void emit_proc_wake_waiters(llvm::Value* head, llvm::Value* who);

    void emit_proc_complete();

    void emit_pcb_acts_link();

    void emit_pcb_acts_unlink();

    llvm::BasicBlock* proc_abort_exit() const;

    void emit_proc_abort_poll();

    void emit_polls_with_suspend();

    void lower_proc_kill(llvm::Value* target, bool with_self, bool branch_on_self = true);

    llvm::Value* proc_wait_node();

    void lower_proc_query(Index i);

    void emit_proc_park_while_suspended();

    void emit_proc_suspend(llvm::Value* pcb);

    void emit_proc_resume(llvm::Value* pcb);

    void lower_wait_fork();

    void emit_proc_publish_rng();

    llvm::Value* proc_rng_of(llvm::Value* pcb);

    void lower_proc_ctl(Index i);

    void lower_proc_wait(Index i);

    void emit_proc_unlink_node(llvm::Value* node);

    llvm::StructType* sync_node_ty();
    static constexpr unsigned kSyncNext   = 0;
    static constexpr unsigned kSyncPrev   = 1;
    static constexpr unsigned kSyncHandle = 2;
    static constexpr unsigned kSyncFlag   = 3;
    // Null `q_head` means unlinked; makes enqueue idempotent (preserves FIFO order).
    static constexpr unsigned kSyncQHead  = 4;
    static constexpr unsigned kSyncQTail  = 5;

    llvm::Value* sync_wait_node(uint32_t site);

    llvm::Value* sync_word_ptr(Index lv);

    llvm::Value* sync_word_load(llvm::Value* word);

    void sync_word_store(llvm::Value* word, llvm::Value* node);

    void emit_sync_enqueue(llvm::Value* node, llvm::Value* qhead, llvm::Value* qtail);

    void emit_sync_unlink(llvm::Value* node);

    void emit_sync_wake(llvm::Value* qhead, bool all);

    void lower_sync_wait(Index i);

    void lower_sync_ctl(Index i);

    llvm::GlobalVariable* disable_table(llvm::GlobalVariable*& gv, const char* name, llvm::Type* elem,
                                        llvm::Constant* init);

    llvm::Value* disable_slot(llvm::IRBuilder<>& b, llvm::GlobalVariable*& gv, const char* name,
                              llvm::Type* elem, llvm::Constant* init, uint32_t target);

    llvm::StructType* disable_node_ty();

    llvm::Value* disable_head_ptr(llvm::IRBuilder<>& b, uint32_t t);

    void emit_disable_link(uint32_t target, llvm::Value* node, llvm::Value* flag = nullptr, bool ends_thread = false);

    void emit_disable_unlink(uint32_t target, llvm::Value* node);

    size_t block_index(uint32_t label) const;

    llvm::BasicBlock* leave_blocks(size_t floor, llvm::BasicBlock* to);

    llvm::BasicBlock* leave_from(size_t top, size_t floor, llvm::BasicBlock* to);

    // -- State --

    const Module&           mod_;
    RuntimeDecls decls_;
    DesignQueries queries_{ mod_ };
    llvm::LLVMContext&      ctx_;
    std::unique_ptr<ModuleEnv> root_env_;
    ModuleEnv*                 env_;
    // Definition-unit envs and their modules, keyed by definition state-struct
    // identity (one unit per elaborated definition content).
    std::vector<std::unique_ptr<ModuleEnv>>                       unit_envs_;
    std::vector<std::unique_ptr<llvm::Module>>                    unit_modules_;
    std::map<std::pair<uint32_t, llvm::StructType*>, ModuleEnv*> unit_env_of_;
    std::vector<std::array<bool, kIdFamilies>>     id_has_;
    std::vector<std::array<uint32_t, kIdFamilies>> id_val_;
    static constexpr uint32_t no_port = ~0u;
    std::vector<PortLayout>   port_layouts_;
    std::vector<uint32_t>     port_idx_;
    std::vector<uint32_t>     port_field_;
    // Each state type's port field types, in the order of its record's port fields.
    ankerl::unordered_dense::map<llvm::StructType*, std::vector<llvm::Type*>> ty_ports_;
    llvm::IRBuilder<>       b_;
    // Set while a group or a subroutine is lowered for sharing (taint); why it
    // cannot be.
    bool                                                 share_active_ = false;
    const char*                                          taint_why_    = nullptr;
    // Thunk groups lowered per instance after all, by what stopped sharing them.
    std::map<std::string, uint64_t>                      unshared_;
    // Subroutines of multi-instance units lowered per instance after all, by what
    // stopped sharing them.
    std::map<std::string, uint64_t>                      unshared_subroutines_;
    ankerl::unordered_dense::set<const llvm::Function*> instance_fns_;

    // Where a function belongs: the instance whose function it is, and its
    // ordinal among its unit's functions. no_anchor for one of no unit.
    struct SubroutineHome {
        uint32_t anchor  = SignalSlot::no_anchor;
        uint32_t ordinal = 0;
    };
    // By FunctionId (plan_subroutines).
    std::vector<SubroutineHome> subroutine_home_;
    // How many instances each Design unit has (by InstanceScope::unit).
    ankerl::unordered_dense::map<uint32_t, uint32_t> unit_instances_;
    // The functions, callees before callers, and the size of the call cycle each
    // is in (1 when none).
    std::vector<uint32_t> subroutine_order_;
    std::vector<uint32_t> subroutine_cycle_;
    // The symbols given to functions so far, with how many of each (a symbol is
    // unique across every module: they all link into one).
    ankerl::unordered_dense::map<std::string, uint32_t> subroutine_symbols_;
    std::vector<std::pair<uint32_t, uint32_t>> shared_instances_;
    // The root thunk of each vtable entry that belongs to an instance, by FunctionId
    // (vtable_entry).
    ankerl::unordered_dense::map<uint32_t, llvm::Function*> vtable_thunks_;
    // The root `%clotho.state` struct: unscoped signals only (instance scopes
    // own their own state globals, see Anchor::state_gv).
    llvm::StructType*       state_ty_ = nullptr;
    uint32_t                root_cards_field_ = Anchor::no_cards;
    uint32_t                root_flags_field_ = Anchor::no_flags;
    // The NBA shadow struct (valid iff non-null) and its standalone global.
    llvm::StructType*       shadow_ty_     = nullptr;
    llvm::GlobalVariable*   shadow_global_ = nullptr;
    // Global holding &shadow, the opaque base every shadow access goes
    // through (see shadow_ptr for the mis-speculation hazard it defuses).
    llvm::GlobalVariable*   shadow_base_gv_ = nullptr;
    llvm::GlobalVariable*   state_global_ = nullptr;
    // The timing wheel's storage (clotho.wheel). A global so a function body, which
    // has no wheel parameter, can still read the clock.
    llvm::GlobalVariable*   wheel_gv_     = nullptr;
    // Slot-type memo, one `{ iW }` / `{ i(2W)[, iW] }` per (width, domain, has_z).
    std::vector<std::tuple<uint32_t, bool, bool, llvm::StructType*>> slot_types_;
    std::vector<std::tuple<std::string, std::vector<llvm::Type*>, llvm::StructType*>> def_types_;
    std::vector<SignalSlot> slots_;
    // Instance-scope anchors, one per scope occurrence (see Anchor); filled by
    // scope_type, symbols created by emit_state_global.
    std::vector<Anchor> anchors_;
    // InstanceScope::id -> anchor index (no_anchor when the id is unknown).
    std::vector<uint32_t> anchor_of_scope_;
    // Twin sets (process indices) recorded by report_dedup_stat under
    // `--stat=dedup-sets`, compared post-lowering by report_dedup_shapes.
    std::vector<std::vector<uint32_t>> shape_sets_;
    std::vector<uint32_t> group_unit_anchor_;
    std::vector<uint32_t> group_unit_;
    std::vector<uint32_t> group_unit_ordinal_;
    // Def-local signal table per anchor (slot.path's last element), kept from
    // build_wait_queues for the ctx layout and block-signal translation.
    std::vector<std::vector<Signal>> anchor_signals_;
    // The ctx-parameterized subroutine currently being lowered, or null (BodyCtx).
    const Function* body_ctx_fn_ = nullptr;
    // Port-bound scalar signals use a uniform shape and port layout across all units.
    std::vector<uint8_t> uniform_;
    bool                 uniform(Signal sig) const;
    // Spread to every instance of a definition so state layout stays def-uniform.
    std::vector<std::array<bool, 3>>     vif_wait_;
    std::vector<std::array<uint32_t, 3>> vif_head_ord_;
    // Members some handle nonblocking-writes (see SignalSlot::vif_rec).
    std::vector<bool> vif_nba_;
    llvm::Value* ctx_override_        = nullptr;
    uint32_t     ctx_override_anchor_ = SignalSlot::no_anchor;

    // -1 when the signal is not a touched scalar.
    bool                  design_uses_vcd_ = false;
    // Whole-design analysis results, computed once at the top of run() and read by every stage.
    DesignFacts facts_;
    // The per-instruction claims of each body the x/z audit checks, keyed by the
    // body (Process::ir / Function::ir); filled only with SimulationConfig::xz_audit.
    ankerl::unordered_dense::map<const Ir*, const ValueBits*> audit_bits_;
    // Branch feedback: the map plan_feedback lays out, each owner's counter array
    // (parallel to feedback_.owners), and the owner and body of each lowered Ir.
    struct FeedbackBody {
        uint32_t owner = 0;
        uint32_t body  = 0;
    };
    feedback::Map                                         feedback_;
    std::vector<llvm::GlobalVariable*>                    feedback_gvs_;
    ankerl::unordered_dense::map<const Ir*, FeedbackBody> feedback_of_;
    // Each lowered Ir's body as its sites name it (`!{owner symbol, kind, ordinal}`),
    // with any feedback on, and a saved profile's weights (`config_.feedback_use`).
    ankerl::unordered_dense::map<const Ir*, llvm::MDNode*> site_body_of_;
    feedback::Weights                                      profile_;
    // Each unit entry of a group of one row (emit_sched_entries), sorted.
    std::vector<SwapEntry> swap_entries_;
    stability::Layout      stability_;
    // Each thunk group's activation counter, by group: an owner and a slot, or
    // slot -1 for none.
    struct FeedbackCounter {
        uint32_t owner = 0;
        int64_t  slot  = -1;
    };
    std::vector<FeedbackCounter> group_fb_;
    // The instruction lower_region is lowering and how many GenSites it has added
    // so far; gen_inst_ is kNoGenInst outside one (a commit function, a dispatcher).
    static constexpr uint32_t kNoGenInst = UINT32_MAX;
    uint32_t                  gen_inst_  = kNoGenInst;
    uint32_t                  gen_seq_   = 0;
    // Each owner's GenSites by (body, inst, ordinal) -> index in its Body::gen.
    std::vector<std::map<std::tuple<uint32_t, uint32_t, uint32_t>, uint32_t>> gen_of_;
    bool design_uses_strobe_   = false;
    bool design_uses_monitor_  = false;
    bool design_uses_observed_ = false;
    bool design_uses_defer_    = false;
    // LRM 9.6.2.
    bool design_uses_disable_  = false;
    // LRM 9.7.
    bool design_uses_process_  = false;
    bool design_uses_suspend_  = false;
    // Any `process::status()` (DesignUses::process_status): a thread's end by a `disable` is
    // published as KILLED (emit_proc_disable_kill, lower_named_block).
    bool design_uses_status_   = false;
    bool design_uses_reactive_ = false;
    bool design_uses_reactive_cont_ = false;
    // LRM 24.3.
    bool in_program_body_ = false;
    // LRM 24.3.1. Kept separate from in_program_body_ (only `initial` counts toward implicit finish).
    bool in_reactive_home_body_ = false;
    bool in_reactive_home_fn_ = false;
    // LRM 24.3.
    static constexpr uint32_t kNoProgramInst = ~0u;
    // LRM 24.7. Refused when reached by multiple program instances or design code.
    static constexpr uint32_t kAmbiguousProgramInst = ~1u;
    // In a subroutine's key (program_exit_relation): the program instance of the
    // subroutine's own instance, which its code reads from the record.
    static constexpr uint32_t kOwnProgramInst = ~2u;
    std::vector<std::vector<uint32_t>> program_inst_procs_;
    std::vector<uint32_t>              program_inst_of_proc_;
    // Per FunctionId: the program instance whose `initial`s reach that subroutine,
    // kNoProgramInst for none, kAmbiguousProgramInst for more than one owner.
    std::vector<uint32_t> program_exit_owner_;
    uint32_t cur_program_inst_ = kNoProgramInst;
    // Where the body currently lowering runs LRM 24.3's end-of-`initial` rules
    // (emit_program_end). Non-null only while a program `initial` body lowers.
    llvm::BasicBlock* program_end_bb_ = nullptr;
    // Current group's deferred-assertion generation-counter group id (-1 = none);
    // set per group in lower_group. Per-group generation globals, created lazily.
    int32_t                            cur_defer_group_ = -1;
    // While lowering a task or function that needs the generation: the frame slot
    // holding the pointer read at entry (a fork child's own cell), else null.
    llvm::Value* gen_slot_ = nullptr;
    bool design_ref_wake_ = false;
    std::map<const llvm::Function*, uint32_t> ref_wake_seq_;
    // Per function: a body the runtime ramps on its own, which publishes no generation.
    std::vector<uint8_t> gen_root_;
    // Whether any process of the design holds a deferred assertion (sizes the records).
    bool any_defer_ = false;
    // Who declares each flat `disable` target and covergroup type: the anchor and
    // the ordinal among its unit's own (no_anchor for none).
    std::vector<std::pair<uint32_t, uint32_t>> disable_owner_;
    std::vector<std::pair<uint32_t, uint32_t>> cover_owner_;
    // Who declares each flat `expect` monitor, and its ordinal among its unit's
    // own `expect`s (no_anchor for a monitor no instance declares).
    std::vector<std::pair<uint32_t, uint32_t>> expect_owner_;
    // Who declares each flat context DPI import, and its ordinal among its unit's own
    // (Anchor::dpi_ctx_locals); no_anchor for an import no instance declares.
    std::vector<std::pair<uint32_t, uint32_t>> dpi_ctx_owner_;
    // Prefixed with "i:" (instance) or "g:" (package/$unit) to avoid name collisions.
    std::vector<std::string>                            dpi_scope_names_;
    ankerl::unordered_dense::map<std::string, uint32_t> dpi_scope_index_;
    std::vector<int32_t>  vcd_index_;
    // 1 = named by a scope alias; 2 = registered hidden (dumped under the alias name only).
    std::vector<uint8_t> vcd_hidden_;
    // Every function the three caches above hold, in whichever module: the helpers the
    // shared-code check compares by their code (CodeText::Helpers).
    ankerl::unordered_dense::set<const llvm::Function*> module_helpers_;
    // The dump-var touch of the store being serviced, while service_wait_queue
    // offers it to the Any bucket's scan; `taken` once a scan carries it.
    struct VcdFold {
        Signal  sig;
        int32_t base  = -1;
        bool    taken = false;
    };
    std::optional<VcdFold> vcd_fold_;

    // cur_inst_ is set by lower_group/lower_inst and read by emit_ref_epoch_check.
    Index cur_inst_ = Index{ 0 };
    std::vector<llvm::Function*> fn_decls_;
    const Function*         cur_fn_      = nullptr;
    bool                    cur_is_task_ = false;
    uint32_t cur_proc_scope_ = Process::no_scope;
    // LLVM arg index of each of the current function/task's formals (see
    // param_indices) — string formals make the stride non-uniform.
    std::vector<uint32_t> param_llvm_index_;
    // Set while lowering a PreInit process: its stores apply variable declaration
    // initializers and must generate no events, so wait-queue servicing is skipped.
    bool                    silent_stores_ = false;
    bool                    runs_once_ = false;
    // Compile/simulation knobs (z elision, ...); see SimConfig.h.
    SimulationConfig        config_;
    // Renders a SourceLoc for a sanitizer report baked into the emitted code.
    // Empty for a caller with no SourceContext (the tests); see loc_text.
    const LocResolver&      resolve_;
#ifdef CLOTHO_EXTRA_ASSERTS
#endif
    llvm::Value*           frame_ = nullptr;
    std::vector<FrameSlot> frame_slots_;
    std::vector<RefBinding> ref_ptr_;
    // The current function's frame struct (one field per Local, in order).
    llvm::StructType*       frame_ty_    = nullptr;
    llvm::BasicBlock*       task_epilogue_bb_ = nullptr;
    llvm::BasicBlock*       fn_copyout_bb_  = nullptr;
    llvm::BasicBlock*       fn_teardown_bb_ = nullptr;
    llvm::AllocaInst*       fn_result_      = nullptr;
    // While lowering a thunk-elided process body: the block its $finish exits
    // share, built by the first of them (emit_finish_exit). Null between bodies.
    llvm::BasicBlock*       thunk_finish_bb_ = nullptr;
    // Innermost-first stack of the enclosing loops' (step, exit) blocks; a
    // `continue` branches to `.first`, a `break` to `.second`.
    std::vector<std::pair<llvm::BasicBlock*, llvm::BasicBlock*>> loop_targets_;
    // block_targets_.size() when each loop of loop_targets_ was entered: a `break` or
    // `continue` leaves every targeted block opened inside the loop (leave_blocks).
    std::vector<size_t> loop_block_depth_;
    // `remote` is kNoDisableTarget for purely lexical targets.
    struct OpenNamedBlock {
        uint32_t          label;
        uint32_t          remote;
        llvm::Value*      node;
        llvm::BasicBlock* end;
        struct Landing {
            llvm::BasicBlock* to;
            size_t            floor;
            llvm::BasicBlock* landing;
        };
        std::vector<Landing> leave = {};
        // LRM 9.7.
        bool              ends_thread = false;
        llvm::BasicBlock* kill        = nullptr;
    };
    std::vector<OpenNamedBlock> block_targets_;
    llvm::AllocaInst*       record_           = nullptr;
    // This activation's node on its task's `disable` list, or null when the task
    // being lowered is not a target. Frame-resident (hoisted after coro.begin).
    llvm::Value*            disable_node_     = nullptr;
    // Uses `spawn_sched_` (held at 1) until the body starts so a disable only marks without double-pushing.
    std::vector<std::pair<uint32_t, llvm::Value*>> fork_disable_nodes_;
    llvm::Value*                                   spawn_sched_ = nullptr;
    // Per targeted named block in the body being lowered: its frame-resident list
    // node. Reset per function alongside disable_node_.
    ankerl::unordered_dense::map<uint32_t, llvm::Value*> block_nodes_;
    // Frame-resident event waiter nodes for the body being lowered, by event index
    // within a wait (event_wait_node). Cleared with block_nodes_ per body.
    ankerl::unordered_dense::map<uint32_t, llvm::Value*> event_wait_nodes_;
    ankerl::unordered_dense::map<uint32_t, llvm::Value*> sync_nodes_;
    // Reused across `join` sites; join_any and join_none heap-allocate per site.
    llvm::AllocaInst*       fork_record_      = nullptr;
    // The record TYPES are module-lived. `join` uses the short { count, parent };
    // join_any / join_none use { count, parent, wake_at, refs }.
    llvm::StructType*       fork_record_ty_          = nullptr;
    llvm::StructType*       fork_record_ty_detached_ = nullptr;

    // Per-process scratch, reset in lower_process.
    const Ir*           ir_         = nullptr;
    llvm::Function*     fn_         = nullptr;
    llvm::Value*        state_      = nullptr;
    llvm::Value*        wheel_      = nullptr;
    llvm::Value*        hdl_        = nullptr;
    llvm::Instruction*  coro_begin_ = nullptr;
    llvm::AllocaInst*   awaiter_    = nullptr;
    // Placed after coro.begin so CoroSplit hoists it into the heap frame. Null if unregistered.
    llvm::Value*        gc_frame_node_ = nullptr;
    // Keyed on owning llvm::Function so a missed reset cannot leak an SSA value across functions.
    llvm::Value*        gc_mutator_cur_ = nullptr;
    // LRM 18.13. Never null while a body lowers.
    llvm::Value*        rng_slot_   = nullptr;
    // LRM 9.7. Null in functions and designs without `process`.
    llvm::Value*        pcb_        = nullptr;
    // This activation's node on its thread's activation stack (LRM 9.7), or null in a
    // body that is not part of a thread.
    llvm::Value*        acts_node_  = nullptr;
    // The heap join record this body is parked on (fork_live_slot), or null.
    llvm::Value*        fork_live_  = nullptr;
    // Fallback xoshiro256++ state for DPI exports and $monitor bodies.
    llvm::GlobalVariable* rng_global_ = nullptr;
    std::vector<bool>   rng_fns_;
    // LRM 9.3.2, 18.14.1. Bodies that outlive their caller own and seed their own RNG.
    std::vector<bool>   rng_own_;
    // Per process (indexed as Module::processes()): reaches a draw.
    std::vector<bool>   rng_procs_;
    llvm::BasicBlock*   coro_cleanup_bb_ = nullptr;
    llvm::BasicBlock*   coro_final_bb_   = nullptr;
    // Per-subroutine may-finish closure; see compute_may_finish.
    std::vector<uint8_t> may_finish_;
    llvm::BasicBlock*   coro_ret_bb_     = nullptr;
    // The current body's scheduled flag: the wake word of its slot in clotho.wake
    // for a process, or a frame-resident alloca for a task.
    llvm::Value*        sched_ptr_       = nullptr;
    // Whether the body currently lowering is subscribed statically (subscribed_statically).
    // emit_arm_wake_word asserts it is not: its entry would wake the body at the park.
    bool                static_sub_body_ = false;
    llvm::Value*        home_ptr_        = nullptr;
    // LRM 24.3.1.
    llvm::Value* home_arg_ = nullptr;
    // LRM 24.3.1, 24.5, 16.17.
    bool                body_home_is_runtime_ = false;
    uint32_t     own_anchor_  = SignalSlot::no_anchor;
    llvm::Value* own_ctx_     = nullptr;
    uint32_t     own_ordinal_ = 0;
    // First NBA block id of the function currently lowering (-1 until a block
    // opens); block_register keys its ctx-relative ids off it.
    int64_t group_first_block_ = -1;
    // The ordinal in its unit of the subroutine being lowered, whose first NBA block
    // id is the record field at Anchor::ctx_subblk_base + it.
    uint32_t cur_sub_ordinal_ = 0;
    // (anchor, ctx field, first block id) triples main stores at startup.
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> ctx_blk_fills_;
    llvm::GlobalVariable*               active_gv_         = nullptr;
    llvm::GlobalVariable*               active_head_gv_    = nullptr;
    llvm::GlobalVariable*               active_tail_gv_    = nullptr;
    llvm::GlobalVariable*               osc_count_gv_      = nullptr;
    // Set by the active drain around a thunk call: only then may a thunk's return
    // pop the active queue (emit_thunk_return); other callers see it clear.
    llvm::GlobalVariable*               active_chain_gv_   = nullptr;
    llvm::GlobalVariable*               inactive_gv_       = nullptr;
    llvm::GlobalVariable*               inactive_top_gv_   = nullptr;
    // LRM 4.4.2.6, 4.4.2.7.
    llvm::GlobalVariable*               reactive_gv_       = nullptr;
    llvm::GlobalVariable*               reactive_head_gv_  = nullptr;
    llvm::GlobalVariable*               reactive_tail_gv_  = nullptr;
    llvm::GlobalVariable*               re_inactive_gv_    = nullptr;
    llvm::GlobalVariable*               re_inactive_top_gv_ = nullptr;
    llvm::GlobalVariable*               reactive_cont_gv_      = nullptr;
    llvm::GlobalVariable*               reactive_cont_head_gv_ = nullptr;
    llvm::GlobalVariable*               reactive_cont_tail_gv_ = nullptr;
    llvm::ArrayType*                    queue_arr_ty_      = nullptr;
    uint32_t                            active_mask_       = 0;
    llvm::GlobalVariable*               ring_mask_gv_      = nullptr; // active_mask_ as a constant global
    // Process indices in static-subscription order (compute_subscription_order).
    std::vector<uint32_t>               sub_order_;
    std::vector<std::vector<uint32_t>>  wake_adj_;
    std::vector<uint8_t>                scc_nontrivial_;
    // Sizes of the groups the comb-fusion pass formed (measurement only, for
    // the `--stat=comb-fuse` probe).
    std::vector<uint32_t>               comb_group_sizes_;
    // Gated comb members (trig_bit_) and members left out of their comb group for
    // want of a trigger bit, counted per unit (measurement only, `--stat=comb-fuse`).
    uint32_t comb_gated_   = 0;
    uint32_t comb_evicted_ = 0;
    std::vector<std::vector<uint32_t>>  groups_;
    std::vector<uint32_t>               group_of_;
    std::vector<std::vector<WaitEvent>> group_events_;
    std::vector<bool>                   thunk_group_;
    // Never shares a schedule group with other rows.
    std::vector<bool>                   group_comb_;
    // LRM 4.3, 9.4.2.
    std::vector<uint32_t> trig_bit_;
    // Some comb member of the design is gated: only then do static list entries
    // carry trigger bits, so a design without one pays nothing for them.
    bool triggers_ = false;
    llvm::Value*                               group_trig_ = nullptr;
    std::unordered_map<uint32_t, llvm::Value*> chg_track_;
    std::vector<uint8_t>                       local_net_;
    std::unordered_map<uint32_t, llvm::Value*> local_alloca_;
    struct SchedGroup {
        std::vector<uint32_t>  rows;
        std::vector<WaitEvent> events;
        uint32_t               front = 0;
        bool                   thunk = false;
    };
    std::vector<SchedGroup>             sched_;
    std::vector<uint32_t>               sched_of_;
    // Indexed [signal][edge] (0=pos, 1=neg, 2=any). `sta_list_` index 0 is the shared empty list.
    std::vector<std::array<uint32_t, 3>>               sta_list_;
    std::vector<uint64_t>                              sta_table_;
    llvm::GlobalVariable*                              sta_table_gv_ = nullptr;
    // Next free entry per (signal, edge) list, handed out by the seed's
    // subscriptions (plan_static_subscribe).
    std::vector<std::array<uint32_t, 3>>               sta_next_;
    // Must stay uniform across twins and virtual interface instances.
    std::vector<std::array<bool, 3>>                   sta_has_;

    std::vector<std::array<llvm::GlobalVariable*, 3>>  wait_dyn_gv_;
    std::vector<std::array<llvm::ArrayType*, 3>>       wait_dyn_ty_;
    std::vector<std::array<llvm::GlobalVariable*, 3>>  wait_dyn_len_gv_;
    // Sentinel object so waits and `.triggered` on a null event handle need no branch.
    llvm::GlobalVariable*                              event_null_gv_ = nullptr;
    llvm::GlobalVariable*                              event_nodes_gv_ = nullptr;
    llvm::ArrayType*                                   event_nodes_arr_ty_ = nullptr;
    uint32_t                                           event_node_next_ = 0;
    bool                                               design_uses_nb_events_ = false;
    // True when the design contains any `->> @(x) e`, so a signal wake also drains
    // the detached-subscription list for its (signal, edge).
    bool                                               design_uses_detached_events_ = false;
    bool design_uses_event_triggers_ = false;
    bool design_uses_intra_event_objs_ = false;
    // Head of the NBA pending chain (clotho.event_pend_head).
    llvm::GlobalVariable*                              event_pend_head_gv_ = nullptr;
    llvm::GlobalVariable* chg_shared_gv_ = nullptr;
    llvm::ArrayType*      chg_shared_ty_ = nullptr;
    std::vector<uint32_t>               proc_sched_anchor_;
    std::vector<uint32_t>               proc_sched_ord_;
    std::vector<uint32_t>               wake_slot_;
    // The wake slots of every process (clotho.wake), indexed by wake slot.
    llvm::GlobalVariable*               wake_gv_      = nullptr;
    uint32_t                            n_wake_       = 0;
    // The table of each activation emit_run_once has built, with its row count:
    // the Preponed table is walked from two sites and built once.
    std::map<Activation, std::pair<llvm::GlobalVariable*, uint32_t>> run_tables_;

    uint32_t                n_nba_  = 0; // distinct NBA-target signals
    std::vector<Signal>     array_nba_sigs_;
    std::vector<Signal>     agg_nba_sigs_;
    std::vector<Signal>     handle_nba_sigs_;
    // Container type of each handle_nba_sigs_ entry, parallel to it. Recorded from
    // the op rather than re-derived from the signal; see the registration comment.
    std::vector<Ref>        handle_nba_types_;
    std::vector<Signal> string_nba_sigs_;

    std::vector<Signal>     intra_nba_sigs_;

    // LRM 10.3.3. Commits pre-active, unlike procedural `<= #d`.
    std::vector<Signal>     inertial_sigs_;

    // Signal edges with trigger_id_ >= 0 must be watched even with no coroutine waiter.
    std::vector<std::array<int32_t, 3>> trigger_id_;
    uint32_t                            n_triggers_ = 0;
    // Not set by detached `->> @(x) e`.
    std::vector<std::array<bool, 3>> intra_trigger_edge_;

    // LRM 10.6.2. Keyed on cur_seg_epoch_. `dynamic` means a runtime dirty mask field.
    struct BlockSig {
        Signal      sig;
        llvm::APInt mask;
        bool        dynamic = false;
        NbaHold     hold;
    };
    struct BlockCommit {
        std::vector<BlockSig> sigs;                           // targets, in first-store order
        llvm::Function*       fn     = nullptr;               // commit, void(descriptor)
        uint32_t              anchor = SignalSlot::no_anchor; // the writer's instance
    };
    std::vector<BlockCommit>                    block_commits_;
    // The hold of the StoreNbGated being staged (lower_store_nb -> block_register);
    // none for a plain StoreNb.
    NbaHold nba_hold_;
    ankerl::unordered_dense::map<uint32_t, NbaHold> arr_hold_;

    struct SharedGroup {
        uint32_t        g;                  // the group, of the instance that lowered it
        llvm::Function* fn;
        uint32_t        block_lo, block_hi; // the NBA blocks it registered
        size_t          fill_lo, fill_hi;   // its record fills of their first ids
        std::string     text;               // canonical_text(fn), set by the first check
    };

    // The NBA blocks an instance registers when it runs the code `rep` lowered:
    // the same blocks, of its own signals.
    std::vector<BlockCommit> shared_blocks(const SharedGroup& rep, uint32_t anchor) const;

    // The record fills of the first ids of those blocks, for an instance whose
    // blocks start at id `base`.
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> shared_fills(const SharedGroup& rep, uint32_t anchor,
                                                                       uint32_t base) const;

    void verify_shared_group(uint32_t g, SharedGroup& rep);

    struct RootMark {
        const llvm::GlobalVariable* last_global;
        const llvm::Function*       last_function;
    };
    RootMark    root_mark() const;
    std::string root_added_since(const RootMark& mark) const;

    struct OwnLowering {
        llvm::Function*                                       fn    = nullptr;
        const char*                                           taint = nullptr;
        std::string                                           root_added;
        std::vector<BlockCommit>                              blocks;
        std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> fills;
    };
    OwnLowering lower_for_own_instance(uint32_t g);

    // How `own`, the lowering of group `g`, differs from what the instance runs
    // when it shares `rep`; empty when it does not.
    std::string shared_code_differs(uint32_t g, SharedGroup& rep, const OwnLowering& own);

    // A subroutine lowered for sharing (lower_subroutines): the first of its
    // family, whose function the rest of the family are.
    struct SharedSubroutine {
        uint32_t        f;     // the function, of the instance that lowered it
        llvm::Function* fn;
        const char*     taint; // why it cannot be shared, or null when it can
        std::string     text;  // CodeText of fn, set by the first check
        // The NBA blocks it registered and the record fills of their first ids (the
        // function of every other instance repeats them for its own signals).
        uint32_t block_lo = 0, block_hi = 0;
        size_t   fill_lo = 0, fill_hi = 0;
    };

    // shared_blocks / shared_fills for the blocks lowered in anchor `rep_anchor`, ids
    // `block_lo`..`block_hi` and fills `fill_lo`..`fill_hi`.
    std::vector<BlockCommit> shared_blocks_of(uint32_t rep_anchor, uint32_t block_lo, uint32_t block_hi,
                                              uint32_t anchor) const;
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> shared_fills_of(uint32_t block_lo, size_t fill_lo,
                                                                          size_t fill_hi, uint32_t anchor,
                                                                          uint32_t base) const;
    // What an instance that runs the function `rep` lowered registers for its own
    // signals: its blocks and the record fills of their first ids.
    void adopt_shared_blocks(const SharedSubroutine& rep, uint32_t anchor);
    // The block/fill range a lowering from `block_lo` / `fill_lo` on registered.
    void note_blocks(SharedSubroutine& s, uint32_t block_lo, size_t fill_lo) const;
    std::map<std::vector<uint64_t>, SharedSubroutine> subroutine_families_;
    // Cycles of subroutines shared as one family: the key of the cycle (its members'
    // keys in the unit's order) to its members, in that order.
    std::map<std::vector<uint64_t>, std::vector<SharedSubroutine>> cycle_families_;

    void verify_shared_subroutine(uint32_t f, SharedSubroutine& rep);

    // Kept until run() ends because lowering caches instructions of built functions.
    std::vector<std::unique_ptr<llvm::Module>> verify_modules_;
    std::vector<std::unique_ptr<ModuleEnv>>    verify_envs_;
    bool                                       verifying_       = false;
    uint64_t                                   verified_groups_ = 0;
    std::chrono::nanoseconds                   verify_time_{};
    uint64_t                                   verified_subroutines_ = 0;
    std::chrono::nanoseconds                   verify_subroutine_time_{};

    // Keyed on source-IR segment epoch, not LLVM basic block (4-state ops split blocks mid-statement).
    uint32_t                cur_seg_epoch_   = 0;
    int64_t                 cur_block_epoch_ = -1;  // epoch cur_block_id_ was opened at (-1: none)
    uint32_t                cur_block_id_    = 0;
    llvm::Function*         nba_block_enqueue_fn_ = nullptr;    // void(i32 id), body emitted post-lowering
    // Sentinel 1 (block_not_queued) marks an unqueued descriptor.
    llvm::GlobalVariable*   nba_blocks_gv_        = nullptr;    // [n_block x descriptor]
    llvm::ArrayType*        nba_blocks_ty_        = nullptr;
    llvm::GlobalVariable*   block_head_gv_        = nullptr;    // ptr: first pending block's descriptor

    std::vector<Plane>                 values_;
    std::vector<std::optional<Guarded>> lvals_;
    // The type of every instruction of the current body (ir/Typing.h), computed
    // when the body starts lowering.
    std::vector<ValueType> types_;
    // rt_string handle pointers of string-valued instructions, parallel to
    // values_ (a string never flows as a Plane).
    std::vector<llvm::Value*> str_vals_;
    // The current body's string rvalue temporaries, deinit'd at its exits.
    std::vector<llvm::Value*> str_temp_list_;
    // Missing a bracket around a waited-on string write fails the build instead of hanging waiters.
    uint32_t str_chg_open_ = 0;
    // Memoized unpacked-struct storage mirror per field-type list (see agg_storage_ty).
    std::map<std::vector<llvm::Type*>, llvm::StructType*> agg_struct_tys_;
    std::vector<std::pair<llvm::Value*, Ref>> dynarr_temp_list_;
    // Cannot live in lvals_ because select_member resets it per fused member.
    std::vector<llvm::Value*> dynarr_ret_;
    std::vector<std::pair<llvm::Value*, Ref>> agg_elem_temp_list_;
    // Per-pop-instruction result buffer (null for a non-aggregate element), snapshot
    // per fused member exactly like dynarr_ret_.
    std::vector<llvm::Value*> agg_elem_ret_;
};

} // namespace clotho::ir::backend
