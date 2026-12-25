// Emits a design: it lays out the state, decides how the processes are grouped, scheduled and
// shared, and has a BodyEmitter emit each function. It emits no instruction itself.

#pragma once

#include "ir/llvm/Emitter.h"

namespace clotho::ir::backend {

class BodyEmitter;
class PrintDescReader;

class DesignEmitter : private EmitShared, private Emitter {
public:
    // `facts` are what analyze() found of `mod`, whose types say which storage has a z word
    // (mark_never_z).
    DesignEmitter(const Module&           mod,
                  DesignFacts             facts,
                  llvm::LLVMContext&      ctx,
                  llvm::Module&           llmod,
                  const SimulationConfig& config,
                  const LocResolver&      resolve)
      : EmitShared{ .mod      = mod,
                    .ctx      = ctx,
                    .root_env = { .llmod = llmod, .is_root = true },
                    .config   = config,
                    .resolve  = resolve }
      , Emitter(static_cast<EmitShared&>(*this))
      , facts_(std::move(facts))
      , tree_(mod)
      , nba_(mod, facts_) {}

    void run();

    std::vector<std::unique_ptr<llvm::Module>> take_unit_modules();
    feedback::Map take_feedback() {
        return std::move(feedback_);
    }

    std::vector<SwapEntry> take_swap_entries() {
        return std::move(swap_entries_);
    }

    std::vector<RuntimeSymbol> runtime_symbols() const;

    stability::Layout take_stability() {
        return std::move(stability_);
    }

private:
    friend class BodyEmitter;

    // The body being lowered, so an internal error raised here on its behalf names its
    // instruction. Null between bodies.
    const BodyEmitter* lowering_body_ = nullptr;

    [[nodiscard]] SourceSpan current_span() const override;

    void build_sched_flags();

    // `member`: 0 = wake word, 1 = static-subscription handle.
    llvm::Constant* sched_wake_ptr(uint32_t k, uint32_t member);

    llvm::Constant* sched_flag_ptr(uint32_t k);

    // -- Cross-unit symbol references --

    llvm::Function* sym(llvm::Function* f);
    llvm::GlobalVariable* sym(llvm::GlobalVariable* g);

    void assign_id_fields();

    ModuleEnv& unit_env(uint32_t anchor);

    // The name of the state struct, without its suffix.
    std::string unit_name(uint32_t anchor) const;

    // Every site that decides where an instance's group, subroutine or entry goes asks here,
    // so callers and callees agree on the module.
    ModuleEnv* home_env(uint32_t a);

    ModuleEnv& scratch_env(llvm::Module& scratch, const ModuleEnv& real);

    // -- State types --

    llvm::StructType* slot_type(uint32_t width, bool four_state, bool has_z);
    DynElem elem_desc(Ref elem_type);
    DynElem           dynarr_elem(Ref array_type);

    // -- Garbage collection --

    llvm::Constant* agg_proto_const(Ref type, llvm::Type* storage);

    llvm::GlobalVariable* agg_proto_global(Ref type);

    llvm::Constant* elem_proto_const(const DynElem& e);

    void collect_elem_leaves(Ref type, uint64_t base, std::vector<llvm::Constant*>& out);

    llvm::GlobalVariable* elem_constant(llvm::Constant* value, const char* name);
    llvm::Constant* elem_ops_for(Ref elem_type);
    llvm::Constant* elem_ops_global(Ref container_type);
    llvm::Constant*       elem_scalar_global(Ref container_type);

    llvm::Constant* chg_shared_slot(uint32_t k);

    LeafShape leaf_shape(Ref type);

    llvm::StructType* agg_leaf_slot_ty(Ref type);

    // Of a variable of type `type`: how LLVM spells storage_.extent(type).
    llvm::Type* agg_storage_ty(Ref type);

    // Of the members of an unpacked struct, or of the object of a class: storage_.members(type).
    llvm::StructType* members_ty(Ref type);

    // The place of a member in members_ty(type).
    uint32_t member_element(Ref type, uint32_t member);

    // Calls visit(member, member_element) for each member, in declaration order.
    template <class Visit>
    void for_each_member(Ref type, const Visit& visit) {
        const MemberLayout&  members = storage_.members(type);
        const StorageStruct& st      = decls_.storage.at(members_ty(type));
        for (uint32_t k = 0; k < members.size(); ++k) {
            visit(members[k], st.element_of[members.field(k)]);
        }
    }

    llvm::GlobalVariable* class_desc_global(Ref class_ref);

    llvm::Constant* class_vptr(Ref class_ref);

    // -- Per-class trace map --

    std::vector<uint32_t> class_handle_offsets(Ref class_ref);

    std::vector<llvm::Constant*> class_elem_leaves(Ref class_ref);

    llvm::Constant* class_gc_map_global(Ref class_ref);

    uint64_t gc_object_bytes(Ref class_ref);

    // -- Container roots --

    void collect_gc_containers(Ref type, uint64_t base,
                               std::vector<GcContainer>& out);
    void fill_agg_leaf(LValueInfo& lv);

    void collect_shadow(Ref                      type,
                        std::span<const NbaLeaf> plan,
                        uint32_t&                next,
                        std::vector<uint32_t>&   path,
                        std::vector<ShadowLeaf>& out);

    Guarded agg_member(Guarded lv, uint32_t field_index);

    void build_slots();

    // The region of an instance, or of the signals of none.
    const StateRegion& region_of(uint32_t anchor) const;
    llvm::StructType*  region_ty(const StateRegion& region, const std::string& name);

    llvm::StructType* state_ty(uint32_t anchor) const {
        return state_tys_.of(*layout_, anchor);
    }
    llvm::GlobalVariable* state_gv(uint32_t anchor) const {
        return anchor == SignalSlot::no_anchor ? state_global_ : state_gvs_[anchor];
    }

    const RecordLayout& record_layout(uint32_t anchor) const {
        return records_->layouts()[records_->of(anchor)];
    }
    llvm::StructType* record_ty(uint32_t anchor) const {
        return record_tys_.records[records_->of(anchor)];
    }

    StateTypes state_types(const StateLayout& layout);

    // Gives each signal its place.
    void place_signals(const StateLayout& layout, const StateTypes& types);

    void build_shadow_types();

    // The parts of an instance record that this design needs.
    RecordPlan::Uses record_uses() const;

    RecordTypes record_types(const StateLayout& layout,
                             const StateTypes&  states,
                             const PortPlan&    ports,
                             const RecordPlan&  records);

    void classify_intra_target(const NbaTarget& t);

    void classify_ordered_plain(const Ir& ir);

    void nba_classify_ir(const Ir& ir);

    void nba_classify();

    const SignalSlot& slot_of(Signal s) const;

    llvm::Constant* storage_address(const SignalSlot& s);

    llvm::Constant* port_address(const SignalSlot& s);

    const PortLayout* port_of(const SignalSlot& s) const;

    llvm::StructType* port_ty(const PortLayout& port) const;

    // The wake bits of a signal itself (PortLayout::mask_sta...).
    uint32_t wake_mask(uint32_t si) const;

    std::vector<PortFacts> port_facts() const;

    llvm::GlobalVariable* anchor_shadow_base(uint32_t anchor);

    void emit_state_global();

    // The record of an instance, made on first use.
    llvm::GlobalVariable* ensure_ctx(uint32_t anchor);

    uint32_t process_anchor(const Process& p) const;

    uint32_t lvalue_ctx_anchor(const LValueInfo& lv) const;

    llvm::GlobalVariable* shadow_base_gv();

    // -- Per-process lowering --

    LoweredBody lower_group(uint32_t g);

    // -- Functions --

    llvm::Function* declare_function(FunctionId id);

    const Signature& signature(FunctionId id) const {
        assert(!mod_.function(id).is_dpi && "an import follows C's convention");
        return signatures_[static_cast<uint32_t>(id)];
    }

    llvm::FunctionType* function_ty(const Signature& sig);

    uint32_t subroutine_anchor(const Function& f) const;

    llvm::Value* dispatch_record();

    llvm::Function* vtable_entry(FunctionId fid);

    void reserve_export_records();

    // -- Tasks --

    // The members of awaiter_ty() after the timer; the last two only when park_claim_wanted().
    static constexpr unsigned kParkHandle = 1;
    static constexpr unsigned kParkSlot   = 2;
    static constexpr unsigned kParkState  = 3;

    llvm::StructType* awaiter_ty();

    llvm::Function* enqueue_trampoline();

    // -- The scheduler trace --

    llvm::Constant* trace_shape(llvm::Module& m, Signal sig);

    StaticSub plan_static_subscribe(Signal sig, uint32_t edge, uint32_t wake_slot, uint32_t trigger);

    uint32_t trigger_mask(uint32_t g, Signal sig) const;

    llvm::IntegerType* sta_word_ty();

    bool subscribed_statically(uint32_t k) const;

    void classify_event_nets();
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

    llvm::Constant* gc_roots_global(llvm::Constant*                 base,
                                    const std::vector<uint32_t>&    offsets,
                                    const std::vector<GcContainer>& containers,
                                    uint32_t                        index,
                                    const StateRegion&              region);

    struct WaitCounts {
        std::vector<std::array<uint32_t, 3>> sta;
        std::vector<std::array<uint32_t, 3>> dyn;
    };

    WaitCounts wait_counts() const;

    void build_wait_queues();

    void compute_subscription_order();

    void build_rng_global();

    void report_dedup_stat();

    void report_dedup_shapes(const std::vector<llvm::Function*>& group_fns);

    void report_unit_code(const std::vector<llvm::Function*>& group_fns);

    // -- Code once --

    // The body being lowered is only its instance's. Nothing outside one.
    void taint(const char* why);

    LoweredBody& recording() {
        assert(recording_ != nullptr && "only a body opens an NBA block or goes through an import");
        return *recording_;
    }

    std::vector<uint64_t> code_key(uint32_t anchor) const;

    std::vector<uint64_t> group_key(uint32_t g, uint32_t anchor) const;

    // -- Subroutines once --

    // Lowered callees first (SCC order) so callers' keys reflect settled callees; cycles are never shared.

    // The order the functions are lowered in.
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

    LoweredBody lower_subroutine(FunctionId id);

    void report_finish_stat() const;
    void report_never_x_stat() const;

    void report_comb_fuse_stat() const;

    void compute_fusion_groups();

    void build_sched_groups(const std::vector<uint32_t>& pos);

    // Of each signal, whether it lives only within one comb group's activation, and so needs no
    // storage as far as its own instance goes.
    std::vector<uint8_t> classify_local_nets();
    void close_group_triggers();

    void build_nba_state();

    void emit_block_commits(LoweredBody& body);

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

    uint32_t intra_idx(Signal sig) const;

    // The list that a write of `sig` by name files its record in. It is the list of
    // intra_idx(sig), except that a member which a handle also writes shares one list
    // among all instances, so that its updates keep their order (LRM 4.6 b)).
    uint32_t          intra_list(Signal sig) const;
    bool              is_intra_target(Signal sig) const;
    llvm::StructType* intra_rec_ty(const SignalSlot& s);
    uint32_t intra_rec_trigs(const SignalSlot& s);
    // The record field of an aggregate's instance, present when intra_ptr is set.
    uint32_t intra_rec_agg_ctx(const SignalSlot& s);
    bool intra_rec_rooted(const SignalSlot& s);
    uint32_t intra_agg_payload(const SignalSlot& s);

    uint32_t arr_idx(Signal sig) const;

    void build_wheel_global();

    llvm::Constant* state_init_fields(llvm::StructType* ty,
                                      const std::vector<const SignalSlot*>& by_field);

    llvm::Constant* root_state_initializer();

    llvm::Constant* scope_state_initializer(uint32_t anchor);

    llvm::Constant* const_agg(Ref type, llvm::Type* storage, std::span<const uint8_t>& cursor);
    llvm::Constant* const_data_init(const SignalSlot& s, Ref const_data);
    llvm::Constant* slot_const(const SignalSlot& s);

    llvm::GlobalVariable* agg_sink_global(Ref type);

    // Whether whole aggregates of two types that differ at most in z have the same bytes, and
    // so do the elements of containers of the two types or in them.
    bool same_layout(Ref a, Ref b);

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

    // -- %p (LRM 21.2.1.6) --

    // The rt_print_type of a value stored as `type`, whose source type `desc` describes.
    // `count` is the length of an array slice, whose `type` is that of the whole array.
    llvm::Constant* print_type(const std::string& desc, Ref type, std::optional<uint64_t> count);
    llvm::Constant* print_node(PrintDescReader& desc, Ref type, uint32_t width, std::optional<uint64_t> count);

    uint32_t agg_buf_idx(Signal sig) const;

    uint32_t handle_nba_slot(Signal sig) const;

    uint32_t handle_buf_idx(Signal sig) const;

    llvm::StructType* handle_rec_ty(Signal sig);

    uint32_t str_nba_slot(Signal sig) const;

    uint32_t str_buf_idx(Signal sig) const;

    // Whether a queue has records for a leaf, and whether one of them is for some bits only.
    struct LeafUse {
        bool held;
        bool partial;
    };
    void collect_leaf_shapes(Ref                                         type,
                             std::span<const NbaLeaf>                    plan,
                             uint32_t&                                   next,
                             llvm::function_ref<LeafUse(const NbaLeaf&)> use,
                             std::vector<RecordShape>&                   out);

    void plan_leaf_shapes(Signal sig);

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

    bool virtual_call_may_finish(const VirtualCallInfo& vci) const;

    // -- Value-change dump (VCD, LRM §21.7) --

    // LRM 16.4.2. Null where nothing can flush.
    llvm::Value* gen_global();

    bool fn_needs_gen(FunctionId id) const;

    void build_vcd_index();

    void vcd_index_scope(const InstanceScope& sc, uint32_t& next);

    void vcd_index_signal(Signal sig, uint32_t& next);

    void vcd_plan_scope_tree(VcdRows& rows, const InstanceScope& sc);
    void vcd_plan_packages(VcdRows& rows);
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
    // The modules of the units, by unit; an instance of no unit goes by its StateLayout region.
    std::vector<std::unique_ptr<ModuleEnv>>                       unit_envs_;
    std::vector<std::unique_ptr<llvm::Module>>                    unit_modules_;
    std::map<std::pair<uint32_t, uint32_t>, ModuleEnv*>           unit_env_of_;
    std::vector<std::array<uint32_t, kIdFamilies>> id_val_;
    // Known once the wait queues are.
    std::optional<PortPlan>        ports_;
    std::optional<RecordPlan>      records_;
    RecordTypes                        record_tys_;
    std::vector<llvm::GlobalVariable*> record_gvs_;   // by instance; null until ensure_ctx
    std::vector<UsedImports>           used_imports_; // by instance
    // The body being lowered, else null. The functions emitted for it (its commit functions,
    // a helper made on first use) count as it.
    LoweredBody* recording_ = nullptr;
    class Recording {
    public:
        Recording(DesignEmitter& design, LoweredBody& body)
          : design_(design) {
            assert(design.recording_ == nullptr && "a body is not lowered inside another");
            design.recording_ = &body;
        }
        ~Recording() {
            design_.recording_ = nullptr;
        }
        Recording(const Recording&)            = delete;
        Recording& operator=(const Recording&) = delete;

    private:
        DesignEmitter& design_;
    };
    // Thunk groups lowered per instance after all, by what stopped sharing them.
    std::map<std::string, uint64_t>                      unshared_;
    // Subroutines of multi-instance units lowered per instance after all, by what
    // stopped sharing them.
    std::map<std::string, uint64_t>                      unshared_subroutines_;
    ankerl::unordered_dense::set<const llvm::Function*> instance_fns_;

    // The functions, callees before callers, and the size of the call cycle each
    // is in (1 when none).
    std::vector<uint32_t> subroutine_order_;
    std::vector<uint32_t> subroutine_cycle_;
    // The symbols given to functions so far, with how many of each (a symbol is
    // unique across every module: they all link into one).
    ankerl::unordered_dense::map<std::string, uint32_t> subroutine_symbols_;
    // The root thunk of each vtable entry that belongs to an instance, by FunctionId
    // (vtable_entry).
    ankerl::unordered_dense::map<uint32_t, llvm::Function*> vtable_thunks_;
    // For each of Module::vif_methods, which of its RecordPart::IfaceMethod fields holds it.
    std::vector<uint32_t>                                   method_fields_;
    StateTypes                                              state_tys_;
    std::vector<llvm::GlobalVariable*>                      state_gvs_; // by instance
    // The NBA shadow struct (valid iff non-null) and its standalone global.
    llvm::StructType*       shadow_ty_     = nullptr;
    llvm::GlobalVariable*   shadow_global_ = nullptr;
    // Global holding &shadow, the opaque base every shadow access goes
    // through (see shadow_ptr for the mis-speculation hazard it defuses).
    llvm::GlobalVariable*   shadow_base_gv_ = nullptr;
    llvm::GlobalVariable*   state_global_ = nullptr;
    // Slot-type memo, one `{ iW }` / `{ i(2W)[, iW] }` per (width, domain, has_z).
    std::vector<std::tuple<uint32_t, bool, bool, llvm::StructType*>> slot_types_;
    std::vector<SignalSlot> slots_;
    std::vector<Shadow>                                              shadows_; // by instance
    // Twin sets (process indices) recorded by report_dedup_stat under
    // `--stat=dedup-sets`, compared post-lowering by report_dedup_shapes.
    std::vector<std::vector<uint32_t>> shape_sets_;
    std::vector<uint32_t> group_unit_;
    // Def-local signal table per anchor (SignalSlot::field), kept from
    // build_wait_queues for the ctx layout and block-signal translation.
    std::vector<std::vector<Signal>> anchor_signals_;
    // Port-bound scalar signals use a uniform shape and port layout across all units.
    std::vector<uint8_t> uniform_;
    bool                 uniform(Signal sig) const;

    // -1 when the signal is not a touched scalar.
    bool design_uses_vcd_ = false;
    // Whole-design analysis results, computed once at the top of run() and read by every stage.
    DesignFacts        facts_;
    const InstanceTree tree_;
    const NbaPlan      nba_;
    // Known once the schedule groups are.
    std::optional<StateLayout> layout_;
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
    // Prefixed with "i:" (instance) or "g:" (package/$unit) to avoid name collisions.
    std::vector<std::string>                            dpi_scope_names_;
    ankerl::unordered_dense::map<std::string, uint32_t> dpi_scope_index_;
    std::vector<int32_t>  vcd_index_;
    // By instance: the dump index of its first signal, or -1.
    std::vector<int32_t> first_vcd_;
    // 1 = named by a scope alias; 2 = registered hidden (dumped under the alias name only).
    std::vector<uint8_t> vcd_hidden_;
    // Every function the three caches above hold, in whichever module: the helpers the
    // shared-code check compares by their code (CodeText::Helpers).
    ankerl::unordered_dense::set<const llvm::Function*> module_helpers_;

    // By FunctionId; an import (LRM 35.5) follows C's convention, and its entry is empty.
    std::vector<Signature>       signatures_;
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
    ankerl::unordered_dense::map<uint32_t, NbaHold> arr_hold_;

    // A body whose code other instances of its unit may run.
    struct SharedBody {
        llvm::Function*      fn;
        uint32_t             anchor;             // the instance it was lowered for
        const char*          taint;              // as LoweredBody::taint
        uint32_t             block_lo, block_hi; // its blocks' ids
        uint32_t             first_block_field;
        std::vector<uint8_t> binds, fbinds;
        std::string          text;               // CodeText of fn, set by the first check
    };

    // Registers what the design has to do for a body it runs: commit its NBA blocks, fill
    // their first id and its imports into its instance's record.
    SharedBody keep(LoweredBody body);

    // What instance `anchor` has to register to run the code of `rep`: the same blocks and
    // imports, of its own signals.
    LoweredBody for_instance(const SharedBody& rep, uint32_t anchor) const;

    // Lowering into a module that is thrown away, to compare with the code an instance shares.
    class ScratchLowering {
    public:
        explicit ScratchLowering(DesignEmitter& design);
        ~ScratchLowering();
        ScratchLowering(const ScratchLowering&)            = delete;
        ScratchLowering& operator=(const ScratchLowering&) = delete;

        // The symbols it made in root all the same.
        std::string root_added() const;

    private:
        DesignEmitter&   design_;
        ModuleEnv* const real_env_;
        const RootMark   mark_;
    };

    void verify_shared_group(uint32_t g, SharedBody& rep);

    void verify_shared_subroutine(uint32_t f, SharedBody& rep);

    // How `own`, an instance's own lowering of a `what`, differs from what it runs when it
    // shares `rep`; empty when it does not.
    std::string shared_code_differs(std::string_view what, SharedBody& rep, const LoweredBody& own,
                                    const std::string& root_added);

    std::map<std::vector<uint64_t>, SharedBody> subroutine_families_;
    // Cycles of subroutines shared as one family: the key of the cycle (its members'
    // keys in the unit's order) to its members, in that order.
    std::map<std::vector<uint64_t>, std::vector<SharedBody>> cycle_families_;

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

    // The struct of each StorageLayout::shape of an unpacked struct (see members_ty).
    ankerl::unordered_dense::map<uint32_t, llvm::StructType*> agg_struct_tys_;
    // members_ty of each struct and class, by Ref.
    ankerl::unordered_dense::map<uint32_t, llvm::StructType*> members_tys_;
};

} // namespace clotho::ir::backend
