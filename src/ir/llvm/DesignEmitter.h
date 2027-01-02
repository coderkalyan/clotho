// Emits a design: it lays out the state, decides how the processes are grouped, scheduled and
// shared, and has a BodyEmitter emit each function. It emits no instruction itself.

#pragma once

#include "ir/llvm/Emitter.h"
#include "ir/plan/VcdPlan.h"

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
                  const LocResolver&      resolve,
                  std::optional<VcdPlan>  vcd,
                  feedback::SavedProfile  saved_profile = {})
      : EmitShared{ .mod      = mod,
                    .ctx      = ctx,
                    .root_env = { .llmod = llmod, .is_root = true },
                    .config   = config,
                    .resolve  = resolve }
      , Emitter(static_cast<EmitShared&>(*this))
      , facts_(std::move(facts))
      , tree_(mod)
      , nba_(mod, facts_)
      , vcd_plan_(std::move(vcd))
      , saved_profile_(std::move(saved_profile)) {}

    void run();

    std::vector<std::unique_ptr<llvm::Module>> take_unit_modules();
    feedback::Map take_feedback() {
        return feedback_gvs_.empty() ? feedback::Map{} : feedback_->take_map();
    }

    std::vector<SwapEntry> take_swap_entries() {
        return std::move(swap_entries_);
    }

    std::vector<RuntimeSymbol> runtime_symbols() const;

    stability::Layout take_stability() {
        return std::move(stability_);
    }

    // What SimulationConfig::verify_shared_code found: code shared by instances that is not what
    // one of them lowers for itself, which is a bug of the emitter.
    struct SharedCodeMismatch {
        std::string message;
        SourceSpan  span;
    };
    const std::optional<SharedCodeMismatch>& mismatch() const {
        return mismatch_;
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

    ModuleEnv& unit_env(const InstanceTree::CodeOwner& owner);

    // The name of the state struct, without its suffix.
    std::string unit_name(uint32_t anchor) const;

    // The LLVM module code goes to: its unit's when split, and root for code of no unit.
    // Every site that decides where a group, subroutine, entry or counter array goes asks
    // here, so callers and callees agree on the module.
    ModuleEnv* home_env(const InstanceTree::CodeOwner& owner);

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

    llvm::Constant* iface_tables(const ClassDesc& cd, const std::string& name);

    // The symbol whose address identifies a class or an interface class at run time. It is
    // named by the class's path, so code that has it does not depend on which other classes
    // the design declares. A class that two tops intern as two Refs has one.
    // Null for a class the compiler makes.
    llvm::Constant* class_identity(uint32_t type_id);
    // The same for IfaceClass::table_id.
    llvm::Constant* iface_table_identity(uint32_t table_id);

    void declare_class_identities();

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

    void nba_classify_ir(const Ir& ir);

    void nba_classify();

    const SignalSlot& slot_of(Signal s) const;
    // The signal of one of slots_.
    Signal signal_of(const SignalSlot& s) const {
        return static_cast<Signal>(&s - slots_.data());
    }

    llvm::Constant* storage_address(const SignalSlot& s);

    llvm::Constant* port_address(const SignalSlot& s);

    const PortLayout* port_of(const SignalSlot& s) const;

    // The accesses through a handle are emitted once: every signal the member is has a port
    // of one layout.
    void check_member_ports(const VifSlot& slot) const;

    llvm::StructType* port_ty(const PortLayout& port) const;

    // The wake bits of a signal itself (PortLayout::mask_sta...).
    uint32_t wake_mask(uint32_t si) const;

    std::vector<PortFacts> port_facts();

    llvm::GlobalVariable* anchor_shadow_base(uint32_t anchor);

    void emit_state_global();

    // The record of an instance, made on first use.
    llvm::GlobalVariable* ensure_ctx(uint32_t anchor);

    uint32_t process_anchor(const Process& p) const;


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

    // The module a function is emitted into: home_env's, and root for a DPI import.
    ModuleEnv* subroutine_env(FunctionId id);

    // -- Branch feedback --

    // Run before any body lowers.
    void build_feedback();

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

    void emit_nba_commits(LoweredBody& body);

    int32_t trigger_id(Signal sig, uint32_t edge) const;

    bool signal_has_waiters(Signal sig) const;

    // Whether a write to `sig` is touched for the VCD dump: it has a dump-var index.
    bool signal_dumped(Signal sig) const;

    bool signal_has_level_waiters(Signal sig) const;

    // Whether some waiter of `sig` (a static or dynamic queue entry, a virtual
    // interface waiter, or a `<= @e` trigger) is subscribed to `edge`.
    bool signal_has_bucket(Signal sig, Edge e) const;

    // The commit of an update that triggers an event, null if the design has none (LRM 15.5.1).
    llvm::Constant* event_commit();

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

    // The number of a net that a continuous assignment with a delay drives.
    uint32_t inertial_idx(Signal sig) const;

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

    // -- System tasks --

    // Whether process `k` is an `always` that may share a thread with others, or run with
    // none: its body is simple, and nothing it calls acts on the thread running it.
    bool needs_no_thread(uint32_t k) const;

    // The head of the list of threads parked at `expect` monitor `monitor`.
    llvm::GlobalVariable* expect_queue(uint32_t monitor);

    llvm::Value* pend_record_slot();

    // -- Value-change dump (VCD, LRM §21.7) --

    // LRM 16.4.2. Null where nothing can flush.
    llvm::Value* gen_global();

    bool fn_needs_gen(FunctionId id) const;

    void build_vcd_index();

    void vcd_plan_alias(VcdRows& rows, const InstanceScope::Alias& a);

    void vcd_plan_var(VcdRows& rows, const VcdVar& var);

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
    // class_identity, by ClassDesc::type_id, and iface_table_identity.
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> class_identities_;
    ankerl::unordered_dense::map<uint32_t, llvm::GlobalVariable*> iface_table_ids_;
    // For each of Module::vif_methods, which of its RecordPart::IfaceMethod fields holds it.
    std::vector<uint32_t>                                   method_fields_;
    // For each of Module::vif_slots, which of its record's members (RecordPart::MemberBind)
    // it is, or no_member when every instance defines its own.
    static constexpr uint32_t no_member = ~0u;
    std::vector<uint32_t>     member_field_;
    // The ports of the signals of no instance that have one, by signal.
    std::map<uint32_t, llvm::GlobalVariable*> root_ports_;
    StateTypes                                              state_tys_;
    std::vector<llvm::GlobalVariable*>                      state_gvs_; // by instance
    // The NBA shadow struct (valid iff non-null) and its standalone global.
    llvm::StructType*       shadow_ty_     = nullptr;
    llvm::GlobalVariable*   shadow_global_ = nullptr;
    // Global holding &shadow, the opaque base every shadow access goes
    // through (see shadow_ptr for the mis-speculation hazard it defuses).
    llvm::GlobalVariable*   shadow_base_gv_ = nullptr;
    llvm::GlobalVariable*   state_global_ = nullptr;
    // Where the code of units without instances finds the statics: for each signal in the root
    // state, a constant with its address and, if it holds a container of handles, one with the
    // address of its flag bytes, and one with the address of the card bytes. Root itself, which
    // has the layout, does not use them. An offset in the code of a class would change with the
    // statics of others.
    std::vector<llvm::GlobalVariable*> static_ptrs_;
    std::vector<llvm::GlobalVariable*> static_flag_ptrs_;
    llvm::GlobalVariable*              state_cards_ptr_ = nullptr;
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
    // A member a handle reaches in some instance as another's signal (DesignFacts::handle_bound).
    bool handle_bound(Signal sig) const;
    // Its port holds everything about it, for code that cannot tell which signal it reaches.
    bool full_port(Signal sig) const;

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
    // The dump's plan, in a design that controls a dump; build_vcd_index takes its numbers and
    // vcd_register_fn its steps.
    std::optional<VcdPlan> vcd_plan_;
    // With any feedback on.
    std::optional<FeedbackPlan> feedback_;
    // The counters of each owner; empty when a run is not counted.
    std::vector<llvm::GlobalVariable*> feedback_gvs_;
    // The profile `config_.feedback_use` names, empty without one.
    const feedback::SavedProfile saved_profile_;
    // Its weights for the bodies of this design.
    feedback::Weights profile_;
    // Each unit entry of a group of one row (emit_sched_entries), sorted.
    std::vector<SwapEntry> swap_entries_;
    stability::Layout      stability_;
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
    // Some body appends to the log of nonblocking updates.
    bool uses_nba_log_               = false;
    bool design_uses_event_triggers_ = false;

    // LRM 10.3.3. Their updates are performed before the Active region, unlike those of `<= #d`.
    std::vector<Signal>     inertial_sigs_;

    // Signal edges with trigger_id_ >= 0 must be watched even with no coroutine waiter.
    std::vector<std::array<int32_t, 3>> trigger_id_;
    uint32_t                            n_triggers_ = 0;
    std::vector<BlockCommit>         block_commits_;

    // A body whose code other instances of its unit may run.
    struct SharedBody {
        llvm::Function*      fn;
        uint32_t             anchor;             // the instance it was lowered for
        const char*          taint;              // as LoweredBody::taint
        uint32_t             block_lo, block_hi; // its blocks' ids
        uint32_t             first_block_field;
        std::vector<uint8_t> binds, fbinds;
        std::vector<llvm::Function*> logged;             // LoweredBody::logged, their commits
        std::string          text;               // CodeText of fn, set by the first check
    };

    // Registers what the design has to do for a body it runs: commit its NBA blocks, fill
    // their first id and its imports into its instance's record.
    SharedBody keep(LoweredBody body);

    // The commits of the log records `body` makes, each followed by its wake if it has one.
    static std::vector<llvm::Function*> log_functions(const LoweredBody& body);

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
    std::optional<SharedCodeMismatch>          mismatch_;
    // Keeps the first mismatch found.
    void record_mismatch(std::string message, SourceSpan span) {
        if (!mismatch_) {
            mismatch_ = SharedCodeMismatch{ std::move(message), span };
        }
    }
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
