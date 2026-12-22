// Emits a design: it lays out the state, decides how the processes are grouped, scheduled and
// shared, and has a BodyEmitter emit each function. It emits no instruction itself.

#pragma once

#include "ir/llvm/Emitter.h"

namespace clotho::ir::backend {

class DesignEmitter : private EmitShared, private Emitter {
public:
    // `facts` are what analyze() found of `mod`, whose types say which storage has a z word
    // (mark_never_z).
    DesignEmitter(const Module& mod, DesignFacts facts, llvm::LLVMContext& ctx, llvm::Module& llmod,
                  const SimulationConfig& config, const LocResolver& resolve)
      : EmitShared{ .mod = mod, .ctx = ctx, .root_env = { .llmod = llmod, .is_root = true }, .config = config,
                    .resolve = resolve }
      , Emitter(static_cast<EmitShared&>(*this))
      , facts_(std::move(facts)) {}

    void run();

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

private:
    friend class BodyEmitter;

    void build_sched_flags();

    // `member`: 0 = wake word, 1 = static-subscription handle.
    llvm::Constant* sched_wake_ptr(uint32_t k, uint32_t member);

    llvm::Constant* sched_flag_ptr(uint32_t k);

    // -- Cross-unit symbol references --

    llvm::Function* sym(llvm::Function* f);
    llvm::GlobalVariable* sym(llvm::GlobalVariable* g);

    void assign_id_fields();

    ModuleEnv& unit_env(const Anchor& a);

    // Every site that decides where an instance's group, subroutine or entry goes asks here,
    // so callers and callees agree on the module.
    ModuleEnv* home_env(uint32_t a);

    ModuleEnv& scratch_env(llvm::Module& scratch, const ModuleEnv& real);

    // -- State types --

    llvm::StructType* slot_type(uint32_t width, bool four_state, bool has_z);
    DynElem elem_desc(Ref elem_type);
    DynElem dynarr_elem(Ref array_type);
    ContainerFmt container_fmt(Ref container_type);

    // -- Garbage collection: rt_gc_* ABI mirrors (field order must match C) --

    llvm::Constant* agg_proto_const(Ref type, llvm::Type* storage);

    llvm::GlobalVariable* agg_proto_global(Ref type);

    llvm::Constant* elem_proto_const(const DynElem& e);

    void collect_elem_leaves(Ref type, uint64_t base, llvm::Type* storage, std::vector<llvm::Constant*>& out);

    llvm::ConstantStruct* elem_ops_init(Ref elem_type);
    llvm::Constant*       elem_ops_for(Ref elem_type);
    llvm::Constant*       elem_ops_global(Ref container_type);

    llvm::Constant* queue_elem_ops(Ref elem_type);

    llvm::Constant* chg_shared_slot(uint32_t k);

    llvm::StructType* agg_leaf_slot_ty(Ref type);

    llvm::Type* agg_storage_ty(Ref type);

    llvm::StructType* class_body_ty(Ref class_ref);

    llvm::GlobalVariable* class_desc_global(Ref class_ref);

    llvm::Constant* class_vptr(Ref class_ref);

    // -- Per-class trace map --

    bool holds_gc_container(Ref type);

    std::vector<uint32_t> class_handle_offsets(Ref class_ref);

    std::vector<llvm::Constant*> class_elem_leaves(Ref class_ref);

    llvm::Constant* class_gc_map_global(Ref class_ref);

    uint64_t gc_object_bytes(Ref class_ref);

    // -- Container roots --

    void collect_gc_containers(Ref type, uint64_t base, llvm::Type* storage,
                               std::vector<GcContainer>& out);
    void fill_agg_leaf(LValueInfo& lv);

    void collect_static_leaves(Ref type, std::vector<uint32_t>& path, std::vector<AggLeaf>& out);

    Guarded agg_member(Guarded lv, uint32_t field_index);

    void scope_type(const InstanceScope& scope, std::vector<bool>& claimed, const std::string& hier);
    void build_scope_struct(const InstanceScope& scope, uint32_t aid);
    void relayout_local_nets();
    bool slot_dropped(const SignalSlot& s) const;

    void build_state_types();

    void classify_intra_target(const Ir& ir, Index lv_idx, const NbaTarget& t);

    void classify_ordered_plain(const Ir& ir);

    void nba_classify_ir(const Ir& ir);

    void nba_classify();

    const SignalSlot& slot_of(Signal s) const;

    llvm::Constant* storage_address(const SignalSlot& s);

    llvm::Constant* port_address(const SignalSlot& s);

    const PortLayout* port_of(const SignalSlot& s) const;

    uint32_t wake_mask(uint32_t si, const PortLayout& pl) const;

    void build_ports();

    llvm::GlobalVariable* anchor_shadow_base(Anchor& a);

    void emit_state_global();

    llvm::GlobalVariable* ensure_ctx(Anchor& a);

    uint32_t process_anchor(const Process& p) const;

    uint32_t lvalue_ctx_anchor(const LValueInfo& lv) const;

    llvm::GlobalVariable* shadow_base_gv();

    // -- Per-process lowering --

    llvm::Function* lower_group(const std::vector<uint32_t>& members);

    // -- Functions --

    llvm::Function* declare_function(FunctionId id);

    llvm::Function* declare_task(FunctionId id);

    uint32_t subroutine_anchor(const Function& f) const;

    llvm::Value* dispatch_record();

    llvm::Function* vtable_entry(FunctionId fid);

    void reserve_export_records();

    uint32_t formal_param_count(const Function& f, size_t k) const;

    std::vector<uint32_t> param_indices(const Function& f) const;

    uint32_t task_record_param(const Function& f) const;

    // -- Tasks --

    llvm::StructType* awaiter_ty();

    llvm::Function* enqueue_trampoline();

    // -- The scheduler trace --

    llvm::Constant* trace_shape(llvm::Module& m, Signal sig);

    StaticSub plan_static_subscribe(Signal sig, uint32_t edge, uint32_t wake_slot, uint32_t trigger);

    uint32_t trigger_mask(uint32_t g, Signal sig) const;

    llvm::IntegerType* sta_word_ty();

    bool subscribed_statically(uint32_t k) const;
    bool waits_at_head(uint32_t k) const;

    void fill_instance_records(const std::vector<llvm::Function*>& procs);

    llvm::Constant* program_live_ptr();

    void build_program_instances();

    void build_program_exit_owners();

    uint32_t program_exit_owner_of(FunctionId id) const;

    uint32_t program_exit_relation(FunctionId id, uint32_t anchor) const;

    uint32_t program_inst_anchor(uint32_t inst) const;

    uint32_t program_inst_of(uint32_t proc_index) const;

    // -- Precise global roots --

    void signal_gc_containers(const SignalSlot& s, uint64_t base, std::vector<GcContainer>& out);

    llvm::Constant* gc_roots_global(llvm::Constant*                 base,
                                    const std::vector<uint32_t>&    offsets,
                                    const std::vector<GcContainer>& containers,
                                    uint32_t                        index,
                                    llvm::StructType*               owner,
                                    uint32_t                        cards_field,
                                    uint32_t                        flags_field);

    struct WaitCounts {
        std::vector<std::array<uint32_t, 3>> sta;
        std::vector<std::array<uint32_t, 3>> dyn;
    };

    WaitCounts wait_counts() const;

    void build_wait_queues();

    void build_instance_ctx_layout();

    void compute_subscription_order();

    void build_rng_global();

    void report_dedup_stat();

    void report_dedup_shapes(const std::vector<llvm::Function*>& group_fns);

    void report_unit_code(const std::vector<llvm::Function*>& group_fns);

    // -- Code once --

    // `taint` is a no-op when no shared lowering is active.
    void taint(const char* why);

    std::vector<uint64_t> code_key(uint32_t anchor) const;

    std::vector<uint64_t> group_key(uint32_t g, uint32_t anchor) const;

    // -- Subroutines once --

    // Lowered callees first (SCC order) so callers' keys reflect settled callees; cycles are never shared.

    // Where each function belongs (subroutine_home_), how many instances each
    // unit has, and the order the functions are lowered in.
    void plan_subroutines();

    // The module a function is emitted into: its unit's, else root.
    ModuleEnv* subroutine_env(FunctionId id);

    // -- Branch feedback --

    // Run before any body lowers.
    void plan_feedback();

    // Grow each owner's counter array to hold the GenSites lowering added.
    void finalize_feedback();

    // The state slots value stability samples, once every state global exists
    // nothing unless asked for.
    void plan_stability();

    // The symbol of a function or task (`kind` is ".fn." or ".task."): its
    // instance's name and its own, made unique across every module.
    std::string subroutine_symbol(const Function& f, std::string_view kind);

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

    // Decide which signals live only within one comb group's activation
    // (sched_state_.local_net), before the state layout is final.
    void classify_local_nets();
    void close_group_triggers();

    void build_nba_state();

    void emit_block_commits(uint32_t first, llvm::Function* owner);

    int32_t trigger_id(Signal sig, uint32_t edge) const;

    bool signal_has_waiters(Signal sig) const;

    // Whether a write to `sig` is touched for the VCD dump: it has a dump-var index.
    bool signal_dumped(Signal sig) const;

    bool signal_has_level_waiters(Signal sig) const;

    // Whether some waiter of `sig` (a static or dynamic queue entry, a virtual
    // interface waiter, or a `<= @e` trigger) is subscribed to `edge`.
    bool signal_has_bucket(Signal sig, Edge e) const;

    llvm::Function* event_delay_thunk();

    void ensure_active_queue();

    void ensure_inactive_queue();

    bool ring_guard_wanted();

    bool park_claim_wanted() const;

    void ensure_reactive_queue();

    void ensure_re_inactive_queue();

    void ensure_reactive_cont_queue();

    // -- Where a parked coroutine comes back --

    // The first argument of the ramp of schedule group `sched`: the record of the
    // instance its code belongs to, or the root state for a group of no instance.
    llvm::Constant* ramp_arg(uint32_t sched);

    // -- Runtime ABI --

    // -- Allocation --

    bool gc_alloc_is_inline(Ref class_ref);

    // -- Safepoints --

    // How much design state a store through `lv` writes: the whole signal for a whole-signal
    // place (a whole-aggregate nonblocking store), else one word.
    uint64_t gc_store_bytes(const LValueInfo& lv) const;

    // The field of the state struct that holds the container flag bytes of a signal's region.
    uint32_t gc_flags_field(const SignalSlot& s) const;

    // The flag bytes a signal's storage needs (0 unless it holds a container of handles), and
    // sets its cflag_base to `first`.
    uint32_t assign_gc_flags(SignalSlot& s, uint32_t first);

    // The field of the state struct that holds the card bytes of a signal's region.
    uint32_t gc_cards_field(const SignalSlot& s) const;

    uint32_t intra_idx(Signal sig) const;
    bool              is_intra_target(Signal sig) const;
    llvm::StructType* intra_rec_ty(const SignalSlot& s);
    uint32_t intra_rec_trigs(const SignalSlot& s);
    bool intra_rec_rooted(const SignalSlot& s);
    uint32_t intra_agg_payload(const SignalSlot& s);

    uint32_t arr_idx(Signal sig) const;

    void build_wheel_global();

    llvm::Constant* state_init_fields(llvm::StructType* ty,
                                      const std::vector<const SignalSlot*>& by_field);

    llvm::Constant* root_state_initializer();

    llvm::Constant* scope_state_initializer(const Anchor& a);

    llvm::Constant* slot_const(const SignalSlot& s);

    llvm::StructType* image_elem_slot(const LValueInfo& lv, Ref type);

    llvm::Constant* agg_copy_proto(Ref type, const LValueInfo& slv);

    llvm::GlobalVariable* agg_sink_global(Ref type);

    // -- Leaves --

    // The global of root holding the borrowed string handle of the path of the
    // instance anchored at `anchor`, created on first use.
    llvm::GlobalVariable* inst_path_global(uint32_t anchor);

    // -- Associative arrays (LRM 7.8, 7.9) --

    void collect_key_fields(Ref                    type,
                            bool                   is_signed,
                            uint64_t               offset,
                            llvm::StructType*      flat_slot,
                            std::vector<KeyField>& out);

    llvm::Constant* key_table(Ref type, bool is_signed = false, llvm::StructType* flat_slot = nullptr);

    uint32_t agg_buf_idx(Signal sig) const;

    uint32_t handle_nba_slot(Signal sig) const;

    uint32_t handle_buf_idx(Signal sig) const;

    llvm::StructType* handle_rec_ty(Signal sig);

    uint32_t str_nba_slot(Signal sig) const;

    uint32_t str_buf_idx(Signal sig) const;

    uint32_t agg_max_leaf_bytes(Ref type);

    llvm::StructType* agg_rec_ty(const SignalSlot& s);

    bool agg_rec_rooted(const SignalSlot& s);

    uint32_t agg_rec_payload(const SignalSlot& s);

    uint32_t agg_rec_ctx(const SignalSlot& s);

    // -- System tasks --

    // The waiter queue of one `expect`, by flat monitor: a root global
    // `{ i32 count, parked handles }` (expect_queue_ty).
    llvm::GlobalVariable* expect_queue(uint32_t monitor);

    // The type of an `expect` queue, `{ i32, [cap x ptr] }`, and the slot of the
    // parked handle `idx` of the queue at `queue`.
    llvm::StructType* expect_queue_ty();

    llvm::Value* pend_record_slot();

    bool callee_may_finish(FunctionId id) const;

    bool virtual_call_may_finish() const;

    // -- Value-change dump (VCD, LRM §21.7) --

    // LRM 16.4.2. Null where nothing can flush.
    llvm::Value* gen_global();

    bool fn_needs_gen(FunctionId id) const;

    void build_vcd_index();

    void vcd_index_scope(const InstanceScope& sc, uint32_t& next);

    void vcd_index_signal(Signal sig, uint32_t& next);

    void vcd_plan_scope_tree(VcdRows& rows, const InstanceScope& sc);
    void vcd_plan_alias(VcdRows& rows, const InstanceScope::Alias& a);

    void vcd_plan_var(VcdRows& rows, Signal sig, bool hidden = false);

    llvm::GlobalVariable* dpi_caller_gv(llvm::GlobalVariable*& slot, llvm::Type* ty, const char* name);
    llvm::GlobalVariable* dpi_in_task_gv();
    llvm::GlobalVariable* dpi_caller_proc_gv();
    llvm::GlobalVariable* dpi_caller_home_gv();
    llvm::GlobalVariable* dpi_caller_rng_gv();

    // LRM 35.5.3.
    void         build_dpi_scopes();
    std::string  dpi_scope_name(const Function& declaring, const std::string& text) const;
    uint32_t     dpi_scope_of(const Function& declaring, const std::string& text) const;

    void emit_dpi_exports();

    llvm::StructType* fork_record_ty(bool detached);

    // -- Control flow: named block targeted by `disable` (LRM 9.6.2) --

    llvm::StructType* disable_node_ty();

    // -- State --

    SchedState sched_state_;
    // Built in run(), from the analysis results.
    std::optional<DesignQueries> queries_;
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
    std::vector<uint32_t> group_unit_;
    // Def-local signal table per anchor (slot.path's last element), kept from
    // build_wait_queues for the ctx layout and block-signal translation.
    std::vector<std::vector<Signal>> anchor_signals_;
    // Port-bound scalar signals use a uniform shape and port layout across all units.
    std::vector<uint8_t> uniform_;
    bool                 uniform(Signal sig) const;
    // Per signal and Edge with DesignFacts::vif_wait: the waiter-list head's field, counted from
    // its Anchor::vif_head_base.
    std::vector<std::array<uint32_t, 3>> vif_head_ord_;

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
    std::vector<FeedbackCounter> group_fb_;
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

    std::vector<llvm::Function*> fn_decls_;
    // The record TYPES are module-lived. `join` uses the short { count, parent };
    // join_any / join_none use { count, parent, wake_at, refs }.
    llvm::StructType*       fork_record_ty_          = nullptr;
    llvm::StructType*       fork_record_ty_detached_ = nullptr;

    // Fallback xoshiro256++ state for DPI exports and $monitor bodies.
    llvm::GlobalVariable* rng_global_ = nullptr;
    // (anchor, ctx field, first block id) triples main stores at startup.
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> ctx_blk_fills_;

    bool                                               design_uses_nb_events_ = false;
    // True when the design contains any `->> @(x) e`, so a signal wake also drains
    // the detached-subscription list for its (signal, edge).
    bool                                               design_uses_detached_events_ = false;
    bool design_uses_event_triggers_ = false;
    bool design_uses_intra_event_objs_ = false;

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

    llvm::Function*         nba_block_enqueue_fn_ = nullptr;    // void(i32 id), body emitted post-lowering
    // Sentinel 1 (block_not_queued) marks an unqueued descriptor.
    llvm::GlobalVariable*   nba_blocks_gv_        = nullptr;    // [n_block x descriptor]
    llvm::ArrayType*        nba_blocks_ty_        = nullptr;
    llvm::GlobalVariable*   block_head_gv_        = nullptr;    // ptr: first pending block's descriptor

    // Memoized unpacked-struct storage mirror per field-type list (see agg_storage_ty).
    std::map<std::vector<llvm::Type*>, llvm::StructType*> agg_struct_tys_;
};

} // namespace clotho::ir::backend
