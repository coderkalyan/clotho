#pragma once

#include "ir/Codegen.h"
#include "ir/DesignQueries.h"
#include "ir/plan/StorageLayout.h"
#include "ir/llvm/LlvmBuilder.h"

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
#include <variant>
#include <vector>

#include <ankerl/unordered_dense.h>

#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>

#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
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

#include "Diagnostic.h"
#include "ir/Analysis.h"
#include "ir/BackendCheck.h"
#include "ir/InternPool.h"
#include "ir/Ir.h"
#include "ir/TypeModel.h"
#include "ir/Typing.h"
#include "ir/llvm/Frame.h"
#include "ir/llvm/LValue.h"
#include "ir/llvm/Peepholes.h"
#include "ir/llvm/Plane.h"
#include "ir/llvm/RuntimeDecls.h"
#include "ir/llvm/RuntimeTypes.h"
#include "ir/llvm/StateLayout.h"
#include "ir/llvm/sched/SchedState.h"
#include "runtime/Coverage.h"
#include "runtime/Gc.h"
#include "runtime/Runtime.h"
#include "runtime/Trace.h"

namespace clotho::ir::backend {

// Print `e` to stderr, with its source line and a caret where `resolve` can supply them.
void report_backend_error(const BackendError& e, const LocResolver& resolve);

// What the names of the symbols start with whose address identifies a class, and the declaration and
// methods of an interface class (DesignEmitter::declare_class_identities). All hold the same byte.
inline constexpr const char* kClassIdentity = "clotho.class.";
inline constexpr const char* kIfaceIdentity = "clotho.iface.";

struct ModuleEnv {
    llvm::Module& llmod;
    // True for the module that defines every design-wide global.
    bool is_root = false;
    // Identity mappings are not stored (sym returns the definition directly).
    ankerl::unordered_dense::map<llvm::GlobalValue*, llvm::GlobalValue*> decls;
    ankerl::unordered_dense::map<uint32_t, llvm::Constant*>              elem_ops;
    // The global that holds each constant of an element descriptor. Types of one layout have
    // equal constants, so they get one descriptor and one copy of the code made from it.
    ankerl::unordered_dense::map<llvm::Constant*, llvm::GlobalVariable*> elem_constants;
    // By key type, the signedness of a bare integral one, and the slot of a flat array's elements.
    std::map<std::tuple<Ref, bool, llvm::StructType*>, llvm::Constant*> key_tables;
    ankerl::unordered_dense::map<llvm::Constant*, llvm::Constant*>      key_tables_by_rows;
    // By PrintKind byte string, storage type and the length of an array slice, else 0.
    std::map<std::tuple<std::string, Ref, uint64_t>, llvm::Constant*> print_types;
    // The wake thunk of a `ref` actual, by all its body depends on: the property's notifier or the
    // signal, the record it reads its own signals through, whether the context comes from a virtual
    // interface, and under trace checks the instruction its reports name.
    std::map<std::tuple<const void*, uint32_t, uint32_t, bool, const void*, uint32_t>, llvm::Function*> ref_wakes;
    llvm::GlobalVariable* str_sink  = nullptr;
    llvm::GlobalVariable* str_empty = nullptr;
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> handle_sinks;
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> agg_sinks;
    // The constant images that out-of-range aggregate reads and resets copy from, by
    // agg_storage_ty.
    ankerl::unordered_dense::map<llvm::Type*, llvm::GlobalVariable*> agg_protos;
    // The descriptor, trace map and finalizer of each class, by its Ref.
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> class_descs;
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> class_maps;
    ankerl::unordered_dense::map<uint32_t, llvm::Function*>       class_finalizers;
    llvm::GlobalVariable*                                         null_object = nullptr;
    llvm::GlobalVariable*                                         no_ifaces   = nullptr;
};

// One rt_key_field of a table under construction (KeyTables.cpp).
struct KeyField {
    uint32_t        kind       = 0;
    uint32_t        width      = 0;
    uint32_t        word       = 0;
    uint32_t        z_off      = 0;
    bool            four_state = false;
    bool            is_signed  = false;
    uint64_t        offset     = 0;
    uint64_t        count      = 1;
    uint64_t        stride     = 0;
    llvm::Constant* inner      = nullptr;
    llvm::Constant* ops        = nullptr;
    uint64_t        bound      = 0;

    bool operator==(const KeyField&) const = default;
};

// The runtime function `f`, an rt_* function a runtime header declares, declared in the module
// being emitted with the type of its C declaration. For use in members of an Emitter.
#define RUNTIME_FN(f) this->template rt<&f>(#f)

// The same for the runtime variable `v`.
#define RUNTIME_VAR(v) this->template rt_var<&v>(#v)

// What one compilation has one of, held by its DesignEmitter.
struct EmitShared {
    const Module&      mod;
    llvm::LLVMContext& ctx;
    // The environment of root, and the one of the module being emitted.
    ModuleEnv        root_env;
    ModuleEnv*       env = &root_env;
    RuntimeDecls     decls;
    StorageLayout    storage{ mod.pool };
    // Every runtime function and variable the modules were made to refer to, by name.
    ankerl::unordered_dense::map<std::string_view, RuntimeSymbol> runtime_uses;
    SimulationConfig config;
    // Renders a SourceLoc for a sanitizer report baked into the emitted code.
    // Empty for a caller with no SourceContext (the tests); see loc_text.
    const LocResolver& resolve;
};

// What the design and a body are both emitted with: types, constants, and the declarations of
// the runtime. It decides nothing, so a member reads only the module, the options and its arguments.
class Emitter {
protected:
    explicit Emitter(EmitShared& s)
      : mod_(s.mod)
      , ctx_(s.ctx)
      , root_env_(s.root_env)
      , env_(s.env)
      , decls_(s.decls)
      , storage_(s.storage)
      , runtime_uses_(s.runtime_uses)
      , config_(s.config)
      , resolve_(s.resolve)
      , b_(s.ctx) {}
    virtual ~Emitter() = default;

    Emitter(const Emitter&)            = delete;
    Emitter& operator=(const Emitter&) = delete;

    // A bug in Clotho: report it at `span`, or else at current_span(), and abort.
    [[noreturn]] void internal_error(std::string msg, SourceSpan span = {}) const;

    // The source of what is being emitted; invalid where there is none to name.
    [[nodiscard]] virtual SourceSpan current_span() const {
        return {};
    }

    const Module&           mod_;
    llvm::LLVMContext&      ctx_;
    ModuleEnv&              root_env_;
    ModuleEnv*&             env_;
    RuntimeDecls&           decls_;
    StorageLayout&          storage_;
    ankerl::unordered_dense::map<std::string_view, RuntimeSymbol>& runtime_uses_;
    const SimulationConfig& config_;
    const LocResolver&      resolve_;
    // Each emitter's own: one body can be emitted in the middle of another.
    LlvmBuilder b_;

    llvm::IntegerType* sched_word_ty();

    llvm::Type* cell_ty(Cell cell);

    // `{ i64 wake word, ptr handle, ptr entry, ptr record }`, the element of clotho.wake.
    llvm::StructType* wake_ty();

    // -- Cross-unit symbol references --

    class InRoot {
    public:
        explicit InRoot(Emitter& e)
          : e_(e)
          , saved_(e.env_) {
            e.env_ = &e.root_env_;
        }
        ~InRoot() {
            e_.env_ = saved_;
        }
        InRoot(const InRoot&)            = delete;
        InRoot& operator=(const InRoot&) = delete;

    private:
        Emitter&   e_;
        ModuleEnv* saved_;
    };

    // -- LLVM type helpers --

    llvm::IntegerType* int_ty(uint32_t width) const;
    llvm::ConstantInt* zero(uint32_t width) const;
    llvm::ConstantInt* ones(uint32_t width) const;
    llvm::ConstantInt* x_mm(uint32_t width) const;

    llvm::ConstantInt* init_z_plane(const SignalSlot& s) const;

    // -- State types --

    llvm::StructType* str_slot_ty();

    // The struct of `layout`, whose field k is of type `types[k]`.
    llvm::StructType* storage_struct(const FieldLayout& layout, llvm::ArrayRef<llvm::Type*> types, llvm::StringRef name);
    llvm::StructType* storage_struct(StorageStruct s, llvm::StringRef name);

    // Of a type made by storage_struct.
    const FieldLayout& layout_of(const llvm::StructType* st) const;
    uint32_t           element_of(const llvm::StructType* st, uint32_t field) const;
    llvm::Constant*    storage_const(llvm::StructType* st, llvm::ArrayRef<llvm::Constant*> fields) const;

    // A packed struct tells LLVM nothing of its alignment, so each variable of one says it
    // where LLVM would assume or do less. No effect on a variable of another type.
    void align_storage(llvm::AllocaInst* slot) const;
    void align_storage(llvm::GlobalVariable* gv) const;
    llvm::MaybeAlign declared_align(const llvm::GlobalVariable* gv) const;
    const StorageStruct* storage_in(llvm::Type* type) const;

    llvm::Constant* str_empty_const();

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

    uint64_t dynarr_stride(const DynElem& e);

    // -- Garbage collection --

    int32_t gc_mutator_bytes();

    uint32_t gc_mut_off(unsigned field);

    int32_t gc_mutator_request_offset();

    llvm::Constant* gc_offsets_global(const std::vector<uint32_t>& offsets,
                                      const std::string&           nm);

    bool key_shape(Ref type, std::vector<uint32_t>& out, size_t& last_skip);

    std::vector<uint32_t> assoc_key_shape(Ref assoc_type);

    bool assoc_key_is_class_handle(Ref assoc_type);

    std::vector<uint32_t> elem_handle_offsets(Ref elem_type, const DynElem& e);

    bool is_queue_type(Ref type) const;

    bool is_handle_type(Ref type) const;
    llvm::StructType* handle_slot_ty(Ref type);
    llvm::Value* handle_sink_global(Ref elem_type);

    bool is_string_type(Ref type) const;

    Ref leaf_type(Ref type) const;

    uint32_t array_leaf_count(Ref type) const;

    bool contains_struct(Ref type) const;

    bool is_agg_abi(Ref type) const;

    bool needs_agg_storage(Ref type) const;

    bool has_heap_leaf(Ref type) const;

    uint32_t array_dim(const Type& t) const;

    llvm::StructType* class_desc_ty(size_t slots);

    // The fields of class_desc_ty.
    static constexpr unsigned kDescIfaces  = 0;
    static constexpr unsigned kDescMap     = 1;
    static constexpr unsigned kDescDisplay = 2;
    static constexpr unsigned kDescVtable  = 3;

    int64_t desc_field_vptr_offset(unsigned field);

    // rt_iface_entry.
    llvm::StructType* iface_entry_ty();

    // An rt_iface_entry array with only the entry that ends it.
    llvm::Constant* no_ifaces_global();

    int32_t gc_map_vptr_offset();

    uint32_t class_depth(Ref class_ref) const;

    llvm::Constant* null_object_global();

    // -- Per-class trace map --

    void collect_class_handles(Ref type, uint64_t base,
                               std::vector<uint32_t>& out);

    // -- Container roots --

    // Class-property containers are not roots; they are reached via the owning object's rt_gc_map.

    struct GcContainer {
        uint64_t offset;
        Ref      type;
        uint32_t flag = 0;
    };

    uint32_t gc_container_kind(Ref container_type);

    bool is_leaf_type(Ref type) const;

    std::vector<llvm::Value*> path_indices(const LValue& lv);
    LValue slot_lvalue(const LValueInfo& sel, llvm::Value* slot);

    // The highest index a queue of the type can have, or 0 for no bound.
    uint64_t queue_type_bound(Ref queue_type) const;

    // The bound of the queue `lv` names, which for a ref formal is the actual's.
    llvm::Value* queue_bound_of(const LValueInfo& lv);

    // -- Functions --

    uint32_t width_of(Ref type) const;

    bool is_void(Ref type) const;

    llvm::Type* fn_return_ty(Ref return_type);

    bool abi_four_state(Ref type) const;

    // Whether a value of `type` has a z word where it is stored or passed.
    bool has_z_word(Ref type) const;

    llvm::Type* dpi_c_llvm_ty(DpiCType t);

    static bool is_dpi_vec(DpiCType ct);

    llvm::Function* declare_dpi_import(FunctionId id);

    // -- The scheduler trace --

    bool trace_on() const;

    SourceText trace_process_text(const Process& proc);

    llvm::Constant* trace_string(llvm::Module& m, const std::string& text);

    llvm::Constant* trace_control(llvm::Module& m, uint32_t kind, const std::string& where);

    struct StaticSub {
        llvm::Constant* slot   = nullptr;
        llvm::Constant* handle = nullptr;
        bool            is_event = false;
    };

    // -- Precise global roots --

    llvm::Constant* gc_config_global();

    llvm::Constant* cover_array(llvm::StructType*                   row_ty,
                                const std::vector<llvm::Constant*>& rows,
                                const std::string&                  nm);
    static bool edge_is_handle(const WaitEdge& e);

    llvm::StructType* wait_elem_ty();

    llvm::StructType* event_obj_ty();

    llvm::StructType* event_node_ty();

    static const char* edge_suffix(uint32_t edge);

    static std::string normalize_shape(llvm::Function* fn, llvm::ModuleSlotTracker* mst = nullptr,
                                       bool number_inst_symbols = true);

    llvm::Constant* block_not_queued();

    // Fixed link ABI: { commit_fn, instance_record, next_pending }.
    llvm::StructType* nba_desc_ty();

    // The states that the commit of the deferred write `i` tests, none if nothing can drop it.
    ForceState held_states(const Ir& ir, Index i) const;

    uint32_t slot_mm_bits(const LValueInfo& lv) const;

    // -- Runtime ABI --

    llvm::FunctionCallee rt_fn(const char* name, llvm::Type* ret, llvm::ArrayRef<llvm::Type*> params);

    // Called through RUNTIME_FN.
    template<auto Fn>
    llvm::FunctionCallee rt(std::string_view name) {
        runtime_uses_.try_emplace(name, RuntimeSymbol{ name, reinterpret_cast<const void*>(Fn), true });
        return rt_types::declare<Fn>(env_->llmod, name);
    }

    // Called through RUNTIME_VAR.
    template<auto Var>
    llvm::Constant* rt_var(std::string_view name) {
        runtime_uses_.try_emplace(name, RuntimeSymbol{ name, Var, false });
        return env_->llmod.getOrInsertGlobal(name, rt_types::storage_type<std::remove_pointer_t<decltype(Var)>>(ctx_));
    }

    // The mirror of C struct `S` (rt_types::mirror), laid out by the module being emitted.
    template<class S>
    llvm::StructType* rt_mirror(llvm::StringRef name) {
        return rt_types::mirror<S>(ctx_, env_->llmod.getDataLayout(), name);
    }

    template<class S>
    llvm::StructType* rt_mirror_literal() {
        return rt_types::mirror_literal<S>(ctx_, env_->llmod.getDataLayout());
    }

    llvm::Type* raw_ptr_ty();

    llvm::StructType* arg_struct_ty();

    llvm::StructType* vcd_row_ty();

    llvm::StructType* loc_ty();

    llvm::StructType* bounds_site_ty();

    llvm::StructType* null_site_ty();

    llvm::StructType* ref_site_ty();
    llvm::StructType* ref_witness_ty();
    llvm::StructType* ref_name_ty();

    llvm::StructType* tagged_site_ty();

    llvm::StructType* alloc_site_ty();

    llvm::StructType* fmt_dyn_struct_ty();
    llvm::StructType* scan_arg_struct_ty();

    llvm::StructType* elem_ops_ty();
    llvm::StructType* elem_leaf_ty();
    llvm::StructType* scalar_ty();
    llvm::StructType* key_field_ty();
    llvm::StructType* key_table_ty();

    llvm::StructType* dynarr_slot_ty();

    llvm::StructType* queue_slot_ty();

    llvm::StructType* assoc_slot_ty();

    llvm::StructType* rt_svopen_ty();

    llvm::StructType* gc_map_ty();
    llvm::StructType* gc_roots_ty();
    llvm::StructType*    gc_container_ty();
    llvm::StructType* gc_frame_ty();
    llvm::StructType* gc_mutator_ty();
    llvm::StructType* gc_config_ty();

    llvm::StructType* cover_range_ty();
    llvm::StructType* cover_bin_ty();
    llvm::StructType* cover_point_ty();
    llvm::StructType* cover_type_ty();
    llvm::StructType* cover_config_ty();

    // -- Allocation --

    llvm::Constant* gc_meta_pattern(uint64_t granules, bool fin);

    // -- Safepoints --

    void                 carry_gc_place(LValueInfo& to, const LValueInfo& from);
    llvm::FunctionCallee dist_callee(uint32_t fn);

    llvm::Constant* const_leaf(llvm::StructType* slot_ty, uint32_t width, bool four_state,
                               bool has_z, std::span<const uint8_t> planes);

    // -- Value / lvalue access --

    llvm::Value* str_sink_global();

    llvm::Value* str_empty_global();

    // -- Leaves --

    llvm::APInt apint_from_bytes(std::span<const uint8_t> bytes, uint32_t width);

    llvm::ConstantInt* const_from_bytes(std::span<const uint8_t> bytes, uint32_t width);

    // -- State access --

    static uint32_t sel_buf_bits(uint32_t n);

    LValue elem_scratch_lvalue(llvm::Value* ptr, const DynElem& e);

    // -- Associative arrays (LRM 7.8, 7.9) --

    // LRM 7.8.3, 7.8.5. Class handle keys normalize as their 64-bit identity.
    struct AssocKeyInfo {
        bool     wildcard    = false;
        bool     is_string   = false;
        // A struct, unpacked-array or container key.
        bool     is_agg      = false;
        Ref      key_ty      = Ref::Invalid;
        uint32_t W           = 0;
        bool     is_signed   = false;
    };

    AssocKeyInfo assoc_key_info(Ref assoc_type);

    uint32_t agg_key_bytes(Ref type);

    llvm::APInt site_const_mask(const LValueInfo& lv, uint32_t width) const;

    // -- Dynamic bit/part-select bounds (LRM 11.5.1) --

    static bool wide_dyn_storage(uint32_t sw);

    // -- Select indexes at their own width and signedness (LRM 7.4.5, 11.5.1) --

    static bool is_zero_const(llvm::Value* v);

    static bool selects_whole(const LValueInfo& lv);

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

    // -- Constant selects touch only the words they cover (LRM 11.5.1) --

    struct StaticWindow {
        uint32_t at  = 0;
        uint32_t pad = 0;
        uint32_t len = 0;
    };

    static std::optional<StaticWindow> static_window(const LValueInfo& lv);

    // -- System tasks --

    std::string bounds_name(const LValueInfo& lv) const;

    std::string queue_site_name(const LValueInfo& lv) const;
    static bool is_select(const Guarded& g) {
        return g.width != g.store_width;
    }

    std::pair<llvm::Value*, uint32_t> mem_inner_dims(Ref array_type);

    // -- Value-change dump (VCD, LRM §21.7) --

    llvm::Constant* finishing_gv();

    llvm::Constant* vcd_active_gv();

    // The dump registration is a table (rt_vcd_row) that root hands the runtime.
    struct VcdRows;


    static uint32_t dpi_nchunks(uint32_t w);

    bool design_uses_dpi() const;

    llvm::Type* dpi_export_c_param_ty(DpiCType ct, ArgDir dir);

    // -- Plane helpers --

    static uint32_t bits_of(llvm::Value* v);
    static uint32_t width_of(Plane a, bool four);

    llvm::Value* z_of(Plane a, bool four);

    Plane two_val(llvm::Value* v);

    // -- Real (floating point) helpers --

    // Stored and passed as IEEE-754 bit patterns in 2-state iW slots.

    llvm::Type* fp_ty(uint32_t width);

    Plane real_plane(llvm::Value* fp);

    llvm::Value* fp_of(Plane a);

    // -- Comparisons -> 1-bit (LRM 11.4.4, 11.4.5) --

    bool agg_eq_four(Ref type, AggEqMode mode);

    // -- Control flow: named block targeted by `disable` (LRM 9.6.2) --

    llvm::StructType* pcb_ty();

    llvm::Constant* pcb_image(uint32_t ctl);

    llvm::GlobalVariable* proc_pcb_table();

    uint32_t proc_status_notify() const;

    llvm::StructType* sync_node_ty();

    llvm::GlobalVariable* disable_table(llvm::GlobalVariable*& gv, const char* name, llvm::Type* elem,
                                        llvm::Constant* init);

    // -- State --

    // The program instance whose exit a body reaches (LRM 24.3), or one of these.
    static constexpr uint32_t kNoProgramInst = DesignQueries::kNoProgramInst;
    // LRM 24.7. Refused (check_backend) when reached by multiple program instances or design code.
    static constexpr uint32_t kAmbiguousProgramInst = DesignQueries::kAmbiguousProgramInst;
    // In a subroutine's key (program_exit_relation): the program instance of the
    // subroutine's own instance, which its code reads from the record.
    static constexpr uint32_t kOwnProgramInst = ~2u;

    // A ShadowLeaf a block writes, and the bits; none with ShadowLeaf::run_time_bits, whose mask
    // is in the shadow.
    struct BlockLeaf {
        uint32_t    leaf = 0;
        llvm::APInt mask;

        bool operator==(const BlockLeaf& o) const {
            return leaf == o.leaf && mask.getBitWidth() == o.mask.getBitWidth() && mask == o.mask;
        }
    };
    // LRM 10.6.2. Keyed on cur_seg_epoch_.
    struct BlockSig {
        Signal                          sig;
        llvm::SmallVector<BlockLeaf, 1> leaves; // ascending; one for a packed variable
        ForceState                      hold;
    };
    struct BlockCommit {
        std::vector<BlockSig> sigs;                           // targets, in first-store order
        llvm::Function*       fn     = nullptr;               // commit, void(descriptor)
        uint32_t              anchor = SignalSlot::no_anchor; // the writer's instance
    };

    // What a record in the log of nonblocking updates writes: a value of one type.
    struct LogLeaf {
        enum class Value : uint8_t { Bits, String, Container };

        Value     value = Value::Bits;
        LeafShape shape;               // of Bits
        Ref       type = Ref::Invalid; // of a Container
        // A record says which of the bits it writes.
        bool                  masked = false;
        llvm::GlobalVariable* kind   = nullptr; // rt_nba_kind

        bool same_records(const LogLeaf& o) const {
            return value == o.value && shape.slot_ty == o.shape.slot_ty && type == o.type && masked == o.masked;
        }
    };
    llvm::StructType* log_rec_ty(const LogLeaf& leaf);
    uint32_t          log_rec_size(const LogLeaf& leaf);

    // The commit of the updates a body makes to one signal through the log. It is one function for
    // all leaves, so the code that wakes the readers is there once.
    struct LogCommit {
        Signal sig{ 0 };
        // The records' owner is the instance a virtual interface handle named, not the writer's.
        bool                 by_handle = false;
        ForceState           hold;
        uint32_t             anchor = SignalSlot::no_anchor; // the writer's instance
        llvm::Function*      fn     = nullptr;               // rt_nba_kind::commit
        // void(owner): wakes the readers after the pass; null if each update does, or none reads.
        llvm::Function*      wake = nullptr;
        std::vector<LogLeaf> leaves;                         // by rt_nba_kind::leaf
    };

    // A group of processes or a subroutine once lowered, with what the design has to do for
    // it. Nothing of it is registered until DesignEmitter::keep.
    struct LoweredBody {
        llvm::Function* fn     = nullptr;
        uint32_t        anchor = SignalSlot::no_anchor; // the instance it was lowered for
        // The NBA blocks it opens, in order; ids are given by `keep`.
        std::vector<BlockCommit> blocks;
        // The field of the instance's record that holds the id of the first.
        uint32_t first_block_field = ~0u;
        // The signals it writes through the log, in the order of its first write to each.
        std::vector<LogCommit> logged;
        // Of the instance's imports (Instance::externs, InstanceScope::fn_externs), the ones it goes through.
        std::vector<uint8_t> binds;
        std::vector<uint8_t> fbinds;
        // What of the instance is baked into the code, so that no other can run it; else null.
        const char* taint = nullptr;
    };

    struct RootMark {
        const llvm::GlobalVariable* last_global;
        const llvm::Function*       last_function;
    };
    RootMark    root_mark() const;
    std::string root_added_since(const RootMark& mark) const;
};

} // namespace clotho::ir::backend
