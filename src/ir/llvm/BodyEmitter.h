// Emits one function of the design: a body of the source (a group of processes, a function, a
// task), or one the scheduler needs. Its state is the function's, so it lives as long as it.

#pragma once

#include "ir/llvm/BodyState.h"
#include "ir/llvm/DesignEmitter.h"

namespace clotho::ir::backend {

class BodyEmitter : private Emitter {
public:
    // The source of the instruction being lowered; invalid outside one.
    [[nodiscard]] SourceSpan current_span() const override {
        if (gen_inst_ == kNoGenInst) {
            return {};
        }
        const auto i = static_cast<Index>(gen_inst_);
        return SourceSpan{ ir_->loc(i), ir_->end(i) };
    }

    explicit BodyEmitter(DesignEmitter& design, BodyKind kind = BodyKind::None)
      : Emitter(static_cast<EmitShared&>(design))
      , design_(design)
      , kind_(kind) {}

    // -- What it emits --

    llvm::Function* lower_group_body(const std::vector<uint32_t>& members);

    void lower_function(FunctionId id);

    void lower_task(FunctionId id);

    void make_vtable_entries();

    void emit_block_commit_fn(BlockCommit& block, const std::string& name);

    LogLeaf      log_leaf(const LValueInfo& lv, LogLeaf leaf, const NbaHold& hold);
    llvm::Value* log_append(const LogLeaf& leaf);
    void         log_target(llvm::Value* rec, const LogLeaf& leaf, const LValueInfo& lv, llvm::Value* dest);
    bool         written_by_handle(const LValueInfo& lv);
    void         log_bits(const LValue& lv, Plane rhs, const NbaHold& hold);
    llvm::Value* wait_bits(const LValue& lv, Plane rhs, uint32_t events, const NbaHold& hold);
    llvm::Value* fill_bits(const LValue&                                    lv,
                           Plane                                            rhs,
                           const NbaHold&                                   hold,
                           llvm::function_ref<llvm::Value*(const LogLeaf&)> make);
    llvm::Value* fill_owned(const LValue&                                    lv,
                            Index                                            value,
                            bool                                             last_use,
                            Index                                            at,
                            llvm::function_ref<llvm::Value*(const LogLeaf&)> make);
    // How the readers of the signal a record writes learn of its update.
    enum class LogWake : uint8_t {
        Edges,  // now, by the edges of its one packed value
        Change, // now, as one change
        Pass,   // after the pass, once for all its changes
        None,   // it has no readers
    };
    LogWake      log_wake(const LogCommit& log);
    void         emit_log_commit_fn(const LogCommit& log);
    void         emit_log_wake_fn(const LogCommit& log);
    void         begin_log_fn(llvm::Function* fn);
    // Makes the code that follows work in the instance `owner` of the records.
    void enter_log_owner(const LogCommit& log, llvm::Value* owner);

    template<auto M>
    llvm::Value* nba_log_field() {
        return b_.CreateStructGEP(
          rt_mirror_literal<rt_nba_log_state>(), RUNTIME_VAR(rt_nba_log), rt_types::field_index<M>);
    }

    // One C-callable thunk for a c_identifier, over the exports of it (one per scope that
    // exports it, in the order the design declares them).
    void emit_dpi_export(const std::vector<const DpiExport*>& targets);

    std::vector<llvm::Function*> emit_sched_entries(const std::vector<llvm::Function*>& group_fns);

    void emit_main(const std::vector<llvm::Function*>& procs);

    void finalize_block_nba();

    void build_event_commit();

    void build_enqueue_trampoline();

    llvm::Constant* class_finalizer_fn(Ref class_ref);

private:
    DesignEmitter& design_;

    bool in_subroutine() const {
        return kind_ == BodyKind::Function || kind_ == BodyKind::Task;
    }

    Coroutine& coro() {
        assert(coro_.has_value() && "only a coroutine parks or has a frame");
        return *coro_;
    }
    const Coroutine& coro() const {
        assert(coro_.has_value() && "only a coroutine parks or has a frame");
        return *coro_;
    }

    llvm::Value* wake_slot_value(uint32_t m);

    // -- Cross-unit symbol references --

    // The id as an IR value: from the record of the owning instance, or an immediate when
    // no record describes the signal (code outside a group, signal of no instance).
    llvm::Value* id_value(Signal sig, IdFamily family, uint32_t id);

    llvm::Value* trigger_id_value(Signal sig, uint32_t edge);

    // -- LLVM type helpers --

    llvm::Value* cast(llvm::Value* v, uint32_t to, bool sign);

    // -- Garbage collection --

    // The address of member `M` of the coroutine's rt_gc_frame.
    template<auto M>
    llvm::Value* gc_frame_field() {
        return b_.CreateStructGEP(gc_frame_ty(), coro().gc_frame_node, rt_types::field_index<M>);
    }

    // The address of member `M` of the current mutator.
    template<auto M>
    llvm::Value* gc_mut_ptr(const char* nm) {
        return gc_mut_ptr_at(gc_mut_off(rt_types::field_index<M>), nm);
    }
    llvm::Value* gc_mut_ptr_at(uint32_t off, const char* nm);
    // -- Values in memory (Values.cpp) --
    //
    // Storage holds a value once init_value, blank_value or copy_value has written it, until
    // destroy_value. For a type that owns no memory (has_heap_leaf) any bytes are a value.
    // Waking what waits and the collector's barriers depend on the place written, not on its
    // address, so they are the caller's.

    // What a copy needs besides the type and the addresses.
    struct CopySite {
        SourceText       at{ .where = "<unknown>" }; // names a failed allocation
        std::string_view name{};                     // of a bounded queue that overflows
        llvm::Value*     changed = nullptr;          // an i1 slot set to true where the value changes
    };

    // Raw storage to what a declared variable starts as (LRM Table 6-7). An event that is not
    // part of an aggregate starts null here: lowering creates its object.
    void init_value(Ref type, llvm::Value* slot);
    // Raw storage to what a missing entry reads as, which is empty and allocates nothing
    // (LRM 7.4.5, Table 7-1).
    void blank_value(Ref type, llvm::Value* slot);
    // The same, over a value.
    void reset_value(Ref type, llvm::Value* slot);
    // Raw storage to a copy of the value at `src`. A string or container `dst` need not be aligned.
    void copy_value(Ref type, llvm::Value* dst, llvm::Value* src, const CopySite& site);
    void assign_value(Ref type, llvm::Value* dst, llvm::Value* src, const CopySite& site);
    // The value at `src` goes to the value at `dst`, both of one type. `src` is left holding a
    // value, empty where it owned memory, so that nothing is allocated or copied.
    void move_value(Ref type, llvm::Value* dst, llvm::Value* src);
    // Whether assigning a `from` to a `to` leaves all of it, so that one with no further use
    // can be moved instead: the same type, or queues of one element type where no bound of
    // `to` can cut off a `from` (LRM 7.10.5). A `ref` destination has a bound of its own.
    bool assignment_keeps_value(Ref to, Ref from) const;
    // Releases what the value owns.
    void destroy_value(Ref type, llvm::Value* slot);

    // An i1: whether writing the string or container at `src` over that at `dst` changes it
    // (LRM 9.4.2). Asked before the write.
    llvm::Value* value_changes(Ref type, llvm::Value* dst, llvm::Value* src);

    // The address of the string, container or aggregate that `value` is.
    llvm::Value* value_ptr(Index value, Ref type);

    // A blank value that lasts until the body exits, which releases it.
    llvm::Value* own_temp(Ref type, const char* name);

    void emit_container_assign(llvm::Value*      dst,
                               llvm::Value*      src,
                               Ref               to,
                               Ref               from,
                               llvm::Value*      bound,
                               const SourceText& at,
                               std::string_view  name);

    llvm::Value* lv_handle_ptr(const Guarded& lv, HandleUse use);

    void notify_container_mutation(const LValueInfo& lv);

    // Wakes what waits for any change of `sig` if `changed`, an i1, holds. True is for a caller
    // that has tested it, and for a container, whose contents are not compared.
    void service_level_change(Signal sig, llvm::Value* changed);

    void fire_prop_notifier(const LValueInfo& lv, Edge edge);

    bool str_signal_waited(const LValueInfo& lv) const;

    llvm::Value* str_chg_snapshot(const Guarded& lv);

    void str_chg_after(const Guarded& lv, llvm::Value* snap);

    // -- Container roots --

    enum class GcRootOp : uint8_t { Add, Remove };
    void emit_gc_container_roots(GcRootOp op, Ref type, llvm::Value* base);

    // `events_only`: the events alone, leaving the rest zero for emit_class_reset.
    void emit_class_body_init(Ref class_ref, llvm::Value* body_ptr, bool events_only = false);

    // Members [first, first + count) of the object at `body_ptr` to their power-on
    // values, releasing what they own (LRM 8.7). Events keep the object they name.
    void emit_class_reset(Ref class_ref, llvm::Value* body_ptr, uint32_t first, uint32_t count);

    // emit_class_reset of one value, each leaf as types::leaf_reset says. A ref to an
    // element of an emptied container stays valid (LRM 13.5.2).
    void emit_value_reset(Ref type, llvm::Value* base, std::vector<llvm::Value*>& path, llvm::Type* root_ty);

    bool is_rewritten(Ref type) const;

    void emit_rewrite(std::span<const std::pair<llvm::Value*, Ref>> values,
                      llvm::Value*                                  base,
                      std::vector<llvm::Value*>&                    path,
                      llvm::Type*                                   root_ty);

    Guarded agg_elem(Guarded lv, llvm::Value* pos);

    llvm::Value* storage_ptr(const SignalSlot& s);

    // The address that `ptr`, one of DesignEmitter::static_ptrs_, holds.
    llvm::Value* load_static_ptr(llvm::GlobalVariable* ptr);

    // `no_bind` when the signal is addressed directly.
    static constexpr uint32_t no_bind = ~0u;

    // Where the record that holds a signal's binding is, and which binding of it.
    struct Binding {
        RecordPart part;
        uint32_t   k      = 0;
        uint32_t   anchor = SignalSlot::no_anchor; // of `record`
        llvm::Value* record = nullptr;             // null: the code's own record
    };
    // Nullopt when the signal is addressed directly.
    std::optional<Binding> binding_of(const SignalSlot& s);
    llvm::Value*           binding_field(const Binding& binding, BindField field);
    // Whether a write through `sig`'s storage here can be to a dumped variable.
    bool may_dump(Signal sig);

    // Loads a field of the record of the body's own instance.
    llvm::Value* own_field(RecordPart part, uint32_t k = 0);

    llvm::Value* bound_record(const SignalSlot& s);

    llvm::Value* bound_port(const SignalSlot& s);

    bool port_reachable(const SignalSlot& s);

    llvm::Value* port_elem_ptr(const SignalSlot& s, uint32_t elem);

    // Loads a cell of the port at `port`.
    llvm::Value* port_cell(const PortLayout& pl, llvm::Value* port, uint32_t cell);

    llvm::Value* vif_head_ptr(Signal sig, uint32_t edge);

    bool def_relative_for(const SignalSlot& owner) const;

    llvm::Value* shadow_ptr(const SignalSlot& owner, uint32_t field);

    llvm::Value* ctx_field(uint32_t anchor, RecordPart part, uint32_t k = 0);

    llvm::Value* ctx_field_ptr(uint32_t anchor, RecordPart part, uint32_t k = 0);

    llvm::Value* record_ptr(const SignalSlot& s, llvm::Value* vif_ctx);

    // A member that is another signal in each instance, reached through a handle.
    struct BoundMember {
        const SignalSlot* rep = nullptr;
        Binding           binding;
    };
    struct HandleState {
        llvm::Value* ctx    = nullptr;
        uint32_t     anchor = SignalSlot::no_anchor;
        BoundMember  member;
        llvm::Value* record = nullptr; // what the handle names
    };

    // The instance record a virtual interface handle names (LRM 25.9), for the accesses of
    // the member an access through it means. It takes the member and not only a signal: a
    // member that is a connected port is another signal in each instance, which only the
    // record tells (RecordPart::MemberBind). Of a member every instance defines itself,
    // the record serves the signals of the representative's anchor: another anchor's
    // record_ty is a different layout.
    class CtxOverride {
    public:
        // The place `lv`, where a handle names it.
        CtxOverride(BodyEmitter& be, const LValueInfo& lv)
          : CtxOverride(be, lv.vif_ctx, lv) {}
        // `lv` in the instance of the record `ctx`, null for no handle.
        CtxOverride(BodyEmitter& be, llvm::Value* ctx, const LValueInfo& lv)
          : be_(be)
          , saved_(be.save_handle()) {
            if (ctx != nullptr && lv.vif_ctx != nullptr) {
                assert((lv.is_signal || lv.mut_sig_valid) && "a handle names a signal");
                be_.enter_handle(ctx, lv.vif_slot, lv.is_signal ? lv.sig : lv.mut_sig);
            }
        }
        // The member a wait means, of which `rep` is the representative.
        CtxOverride(BodyEmitter& be, llvm::Value* ctx, uint32_t slot, Signal rep)
          : be_(be)
          , saved_(be.save_handle()) {
            be_.enter_handle(ctx, slot, rep);
        }
        ~CtxOverride() {
            be_.restore_handle(saved_);
        }
        CtxOverride(const CtxOverride&)            = delete;
        CtxOverride& operator=(const CtxOverride&) = delete;

    private:
        BodyEmitter& be_;
        HandleState  saved_;
    };

    // For a function emitted from within a body, which shares none of the body's values.
    class NoHandle {
    public:
        explicit NoHandle(BodyEmitter& be)
          : be_(be)
          , saved_(be.save_handle()) {
            be_.restore_handle({});
        }
        ~NoHandle() {
            be_.restore_handle(saved_);
        }
        NoHandle(const NoHandle&)            = delete;
        NoHandle& operator=(const NoHandle&) = delete;

    private:
        BodyEmitter& be_;
        HandleState  saved_;
    };

    HandleState save_handle() const {
        return { ctx_override_, ctx_override_anchor_, handle_member_, handle_ctx_ };
    }
    void restore_handle(const HandleState& state) {
        ctx_override_        = state.ctx;
        ctx_override_anchor_ = state.anchor;
        handle_ctx_          = state.record;
        handle_member_              = state.member;
    }
    // Makes `ctx` the record for the accesses of the member `slot` (Module::vif_slots),
    // represented by `rep`. kNoVifSlot is for a signal every instance defines itself.
    void enter_handle(llvm::Value* ctx, uint32_t slot, Signal rep);

    bool ctx_override_for(const SignalSlot& owner) const;

    void materialize_group_ctx();
    llvm::Value* lv_field_ptr(const LValue& lv, uint32_t field);
    llvm::Value* slot_ptr(const LValue& lv);
    LValue safe_lvalue(const Guarded& g);
    void   store_slot_default(llvm::Value* slot, llvm::StructType* slot_ty, uint32_t width, bool four_state, bool has_z);

    RefActual ref_actual_arg(const Guarded& raw, Ref type);

    llvm::Value* ref_witness_chain(const RefActual& ra);

    llvm::Value* ref_actual_ptr(const Guarded& lv, Ref type);

    void lower_find_place(Index i);

    llvm::Value* lv_mm_ptr(const LValue& lv);
    llvm::Value* lv_z_ptr(const LValue& lv);

    // -- Per-process lowering --

    llvm::Function* emit_thunk_group(const std::vector<uint32_t>&        members,
                                     uint32_t                            g,
                                     const std::string&                  name,
                                     const std::function<void()>&        begin_activation,
                                     const std::function<void(uint32_t)>& emit_member);

    // -- Functions --

    // A caller that names the record of another instance by its symbol cannot be shared (taint).
    llvm::Value* callee_record(FunctionId fid);

    void build_frame_layout(const Function& f);

    void init_frame();

    void release_body_values();

    bool dies_at_return(Index value, const llvm::Value* src, Ref type) const;

    // -- Bodies --

    // Starts lowering the instructions of `ir`, one member of the body.
    void begin_member(const Ir& ir);

    // -- Tasks --

    void bind_ref_formals();

    void emit_copyin();

    Plane formal_plane(uint32_t k);

    void emit_copyout();

    // What a function and a task do alike: before the entry block, and once frame_ is allocated.
    void begin_subroutine(FunctionId id);
    void open_frame();

    llvm::Value* awaiter();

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

    std::string trace_here();

    std::string trace_where(const TracePark& park);

    llvm::Constant* trace_signal_name(Signal sig);

    struct TraceEntry {
        llvm::Value* x;
        llvm::Value* name;
        uint32_t     edge;
        llvm::Value* shape;
    };
    TraceEntry trace_entry(const WaitEdge& e);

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

    void emit_trace_spawn(LlvmBuilder&       b,
                          llvm::Value*       a,
                          uint32_t           origin,
                          const std::string& where,
                          llvm::Value*       parent);

    llvm::Constant* emit_trace_park(const TracePark& park);

    void emit_trace_wake(LlvmBuilder& b, llvm::Value* a, const TraceCause& why);

    llvm::Value* emit_trace_dispatch(LlvmBuilder& b, llvm::Value* a, uint32_t how);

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

    void emit_trace_trigger(llvm::Value* obj, uint32_t kind);

    void emit_trace_override(Index store, const OverrideMark& mark, const Guarded& lv);

    void emit_suspend(const char* label, const TracePark& park);

    void lower_delay(Index amount);

    void emit_delay_timer(llvm::Value* ticks);

    void emit_entry(llvm::Value* q, llvm::Value* slot_idx, llvm::Value* handle, llvm::Value* flag_ptr);

    void emit_dynamic_register(Signal sig, uint32_t edge);

    void emit_wait_suspend(const TracePark& park);

    void lower_wait(ExtraIndex info);

    void lower_wait_edges(std::span<const WaitEdge> events, const SourceText* where = nullptr);

    // Emit `body` for a wait edge, behind a test of the virtual-interface handle of an
    // edge that may carry a null one.
    void emit_where_bound(const WaitEdge& e, llvm::function_ref<void()> body);

    void emit_arm_wake_word();

    void emit_run_once(Activation which, llvm::Value* wheel, const std::vector<llvm::Function*>& procs);

    llvm::Function* run_once_fn();

    void emit_seed(llvm::Value* wheel, const std::vector<llvm::Function*>& procs);

    llvm::Value* program_inst_value(uint32_t inst);

    llvm::Value* proc_index_value(uint32_t k);

    llvm::Value* disable_target_value(uint32_t t);
    llvm::Value* cover_type_value(uint32_t t);

    void lower_program_exit(Index i);

    llvm::Value* program_inst_live_ptr(llvm::Value* inst);

    void emit_program_end(uint32_t proc_index);

    // -- Precise global roots --

    void emit_gc_root_tables();

    void emit_rows(const std::vector<llvm::Constant*>& rows, llvm::Type* row_ty, const char* name,
                   llvm::function_ref<void(llvm::Value* row)> body);

    llvm::Constant* cover_string(const std::string& s);

    llvm::Constant* cover_config_global();

    static constexpr uint32_t kNodeNext   = 0;
    static constexpr uint32_t kNodePrev   = 1;
    static constexpr uint32_t kNodeHandle = 2;
    static constexpr uint32_t kNodeFlag   = 3;
    // LRM 15.5.5. Recorded at link time so unlinking works if the event variable is reassigned.
    static constexpr uint32_t kNodeOwner  = 4;

    llvm::Value* event_obj_of(llvm::Value* handle);

    llvm::Value* event_obj_live(llvm::Value* handle);

    llvm::Value* load_event_handle(Signal sig);

    // The address of member `M` of the rt_event at `obj`.
    template<auto M>
    llvm::Value* event_field(llvm::Value* obj) {
        return b_.CreateStructGEP(event_obj_ty(), obj, rt_types::field_index<M>);
    }

    llvm::Value* event_obj_for(Signal sig);

    // -- Branch feedback --

    void tag_site(llvm::Instruction* br, Index inst, std::span<const uint32_t> case_arms = {});

    using GenBranch = std::optional<FeedbackPlan::Counter>;
    GenBranch gen_cond_br(llvm::Value* cond, llvm::BasicBlock* taken, llvm::BasicBlock* other, llvm::MDNode* fallback);

    // Bump `g`'s taken counter at the insert point (the head of its taken edge).
    void emit_gen_taken(const GenBranch& g);

    // Bump the counter of the thunk group `g`'s activations, which its members'
    // Entry probes read (feedback::Body::entry_from), when it has one.
    void emit_group_count(uint32_t g);

    // The probe of the body being lowered, or null.
    const feedback::Probe* feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge = 0) const;

    // The body being lowered, null when it has nothing to report, or for the second when a run is
    // not counted.
    const FeedbackPlan::Place* feedback_place() const;
    const FeedbackPlan::Place* counted_place() const;

    void emit_count(FeedbackPlan::Counter counter, const char* name);

    llvm::SmallVector<llvm::Metadata*, 4> site_name(const FeedbackPlan::Place& place, uint32_t inst, uint32_t seq);

    // Bump the probe (`inst`, `kind`, `edge`) of the body being lowered at the insert
    // point; nothing when the body has no such probe.
    void emit_feedback_probe(Index inst, feedback::ProbeKind kind, uint32_t edge = 0);

    llvm::Function* emit_unit_entry(llvm::Function* row, uint32_t g0);

    void open_group_triggers(const std::vector<uint32_t>& members);

    llvm::Value* member_runs(uint32_t m);

    void block_register(Signal sig, const BlockLeaf& leaf, const NbaHold& hold);

    void emit_block_commit_tail(llvm::Value* desc);

    void emit_block_commit_body(const BlockCommit& block);

    llvm::Value* nba_hold_active(const NbaHold& hold);

    // Where the planes of a leaf are. `z` is null if its shape has none.
    struct LeafPlanes {
        llvm::Value* mm     = nullptr;
        llvm::Value* z      = nullptr;
        bool         packed = false; // in a record, so not aligned
    };
    LeafPlanes planes_at(const LeafShape& shape, llvm::Value* slot, bool packed = false);

    // The planes of a leaf before and after its commit.
    struct LeafChange {
        llvm::Value* old_mm = nullptr;
        llvm::Value* new_mm = nullptr;
        llvm::Value* old_z  = nullptr;
        llvm::Value* new_z  = nullptr;
    };
    // Writes the bits of `staged` that `mask` selects, or all if it is null, to the leaf at `live`.
    LeafChange update_leaf(const LeafShape& shape, const LeafPlanes& live, const LeafPlanes& staged, llvm::Value* mask);

    llvm::Value* differs(const LeafChange& c);

    llvm::Value* update_changes(const LeafShape&  shape,
                                const LeafPlanes& live,
                                const LeafPlanes& staged,
                                llvm::Value*      mask_at);

    LeafChange commit_leaf(const SignalSlot& s, const BlockLeaf& written);

    void commit_struct(const BlockSig& bs);

    llvm::Value* load_mm(Signal sig);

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

    // What a subroutine is passed of the thread that calls it.
    struct Caller {
        llvm::Value* rng     = nullptr;
        llvm::Value* wheel   = nullptr; // for a task
        llvm::Value* process = nullptr;
        llvm::Value* home    = nullptr;
    };
    // This body's.
    Caller this_caller();

    struct CallArgs {
        const Signature&          sig;
        std::vector<llvm::Value*> argv; // by parameter; emit_call wants each of them
        // The places the callee may write, whose waiters service_call wakes when it has returned.
        std::vector<std::pair<Guarded, ServiceSnapshot>> written;
    };
    // `resume` is Signature::caller of a task.
    CallArgs begin_call(const Signature& sig, const Caller& caller, llvm::Value* resume = nullptr);
    void     pass_value(CallArgs& call, const Formal& formal, Plane value);
    void     pass_actuals(CallArgs& call, const std::string& callee, std::span<const Index> actuals);

    // `record` is Signature::record. The same arguments can go to several callees.
    llvm::CallInst* emit_call(CallArgs& call, llvm::Value* callee, llvm::Value* record);
    // The planes a function returned (Passing::Value).
    Plane call_result(const Signature& sig, llvm::Value* returned);
    void  service_call(const CallArgs& call);

    // Passes what wakes the waiters of the ref actual `lv`. True when the callee does so at
    // each write, so the call must not at its return.
    bool pass_wake(CallArgs& call, const Formal& formal, const Guarded& lv);

    llvm::Function* emit_ref_wake_thunk(const LValueInfo& lv);
    void emit_ref_wake_body(llvm::Function* th, const LValueInfo& lv, uint32_t anchor);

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

    llvm::Function* active_next_fn();
    void            emit_thunk_return();

    void emit_thunk_end(uint32_t front);

    // Event nets (EventNets.cpp).
    const EventNetFns& event_net_fns();

    void emit_event_net_call(LlvmBuilder& b, llvm::Value* wake);

    void emit_event_net_visit(llvm::Value* wake, llvm::Value* old, llvm::BasicBlock* cont);

    // Each holds the nets back until emit_event_net_release. A pass does not hold those that release
    // an update.
    enum class NetHold : uint32_t { Change = 1, Pass = 2 };
    void emit_event_net_hold(NetHold by);

    void emit_event_net_release(NetHold by);

    // By process, the wake record of each net.
    void emit_event_net_seed(const std::vector<std::pair<uint32_t, llvm::Constant*>>& nets);

    void emit_ring_full_check(LlvmBuilder& b, llvm::Value* head_ptr, llvm::Value* tail, llvm::Value* ring);

    void emit_len_full_check(LlvmBuilder& b, llvm::Value* len, llvm::Value* cap, uint32_t which);

    llvm::Value* ring_mask(LlvmBuilder& b);

    void emit_active_push(LlvmBuilder& b, llvm::Value* handle);

    void emit_inactive_push(LlvmBuilder& b, llvm::Value* handle);

    void emit_reactive_push(LlvmBuilder& b, llvm::Value* handle);

    void emit_re_inactive_push(LlvmBuilder& b, llvm::Value* handle);

    void emit_reactive_cont_push(LlvmBuilder& b, llvm::Value* handle);

    // -- Where a parked coroutine comes back --

    // Bit 0 tags a thunk pointer; bit 1 tags a reactive-home coroutine handle.
    // Mutually exclusive: test bit 1 set and bit 0 clear before masking.
    static constexpr uint64_t kReactiveHomeTag = 2;

    // Bit 2 plus bit 1 tags a reactive-home continuous process (drained before reactive).
    static constexpr uint64_t kReactiveContTag = kReactiveHomeTag | 4;

    bool reactive_home() const;

    llvm::Value* tag_reactive_home(LlvmBuilder& b, llvm::Value* handle, bool reactive, bool continuous = false);

    llvm::Value* home_ptr();

    llvm::Value* current_home(LlvmBuilder& b);

    bool in_coroutine_body() const;

    llvm::Value* callee_home();

    llvm::Value* parked_handle(LlvmBuilder& b, llvm::Value* handle);

    void emit_wake_push(LlvmBuilder& b, llvm::Value* parked, const TraceCause& why);

    void emit_zero_delay_push(LlvmBuilder& b, llvm::Value* handle);

    void emit_region_push(LlvmBuilder& b, llvm::Value* handle);

    // LRM 24.3.1, 16.17. Branch (not select) because active and reactive use different data structures.
    template<typename Reactive, typename Active>
    void emit_by_home(LlvmBuilder& b, Reactive&& reactive, Active&& active) {
        // No reactive region set in this design at all: nothing was ever tagged,
        // neither reactive queue exists, and there is no choice to make.
        if (!body_home_is_runtime_ || !design_.design_uses_reactive_) {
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
    // The edge bits of PortLayout::mask's first group, and the same edges in the groups of the
    // other waiters a port of layout `pl` can have.
    llvm::Value* spread_wake_edges(const PortLayout& pl, llvm::Value* edges);

    llvm::Function* bound_notify_fn(const PortLayout& pl);
    llvm::Function* bound_store_fn(const PortLayout& pl, bool four);
    void            emit_bound_wake(const PortLayout& pl, llvm::Value* port, llvm::Value* want, llvm::Value* x);

    void emit_dynamic_scan_rt(llvm::Value* base, llvm::Value* lenptr, const TraceCause& why);

    llvm::Value* emit_nba_any_staged();

    // `region` is RT_TRACE_REG_NBA or RT_TRACE_REG_RE_NBA, the pass the commit is.
    void emit_nba_commit(uint32_t region);

    void emit_active_run(llvm::Value* state, llvm::Value* wheel, const std::vector<llvm::Function*>& procs);

    // -- Coroutine intrinsics / frame allocator --

    llvm::Function* coro_intr(llvm::Intrinsic::ID id, llvm::ArrayRef<llvm::Type*> tys = {});

    // Allocates the coroutine's frame, from the insert point in the entry block, and links it
    // for the collector if it may hold a class handle. Leaves the insert point in the ramp.
    void open_coroutine(bool may_hold_gc_ref);
    // Ends the ramp: makes the cleanup and return blocks and suspends for the first time. Leaves
    // the insert point where the body starts. What the cleanup releases must exist by now.
    void suspend_ramp();
    // Puts the activation on the lists it is on while its body runs: a called task's `disable`
    // list, and its thread's activation list.
    void open_activation();
    // Takes it off every list, runs `copy_out`, releases the body's values and, if the thread
    // is the body's own, completes it.
    void close_activation(llvm::function_ref<void()> copy_out = [] {});
    // Reports the end of the activation and suspends for the last time.
    void close_coroutine();
    // Suspends; `resumed` is where a resume goes on.
    void emit_coro_suspend(llvm::Value* save, bool final, llvm::BasicBlock* resumed);

    // -- Runtime ABI --

    // Under CLOTHO_EXTRA_ASSERTS, check a 4-state value's invariants where it is
    // stored, passed or returned; emits nothing otherwise. `at` locates the report.
    void emit_encoding_check(Plane v, bool four, Index at);

    void emit_xz_audit(Index i);
    // The failing half of an x/z audit check at instruction `at` (emit_xz_audit).
    void emit_xz_audit_trap(llvm::Value* x_bad, llvm::Value* z_bad, Index at);
    llvm::CallInst*      engine_call(llvm::FunctionCallee callee, llvm::ArrayRef<llvm::Value*> args);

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

    llvm::Value* emit_gc_meta_ptr(llvm::Value* obj, const char* nm);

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

    void emit_gc_note_ref_store(llvm::Value* slot, llvm::Value* chain, uint64_t bytes);

    void emit_gc_state_barrier(const LValue& v, uint64_t bytes, GcWrite what);

    void set_gc_ref_place(LValueInfo& lv, uint32_t index);

    void init_state();

    void emit_agg_init(Ref                        type,
                       llvm::Value*               base,
                       std::vector<llvm::Value*>& path,
                       llvm::Type*                root_ty,
                       bool                       object_body = false);

    void emit_agg_deinit(Ref type, llvm::Value* base, std::vector<llvm::Value*>& path,
                         llvm::Type* root_ty);

    // `part(type)` for each element or member of the aggregate type `type`, with `path`
    // extended to it; the loop over elements is named `loop`. False for any other type.
    bool emit_parts(Ref                           type,
                    std::vector<llvm::Value*>&    path,
                    llvm::StringRef               loop,
                    llvm::function_ref<void(Ref)> part);

    // Transfer the part at `path` of the aggregate at `src` to that of the one at `dst`: its
    // bytes where it owns no memory, else `leaf` for each string and container in it.
    void emit_agg_transfer(Ref                                                       type,
                           llvm::Value*                                              dst,
                           llvm::Value*                                              src,
                           std::vector<llvm::Value*>&                                path,
                           llvm::Type*                                               root_ty,
                           llvm::Value*                                              changed,
                           llvm::function_ref<void(Ref, llvm::Value*, llvm::Value*)> leaf);

    // `changed` as in CopySite.
    void emit_agg_bytes_copy(llvm::Value* dst, llvm::Value* src, Extent extent, llvm::Value* changed);

    void note_changed(llvm::Value* changed, llvm::Value* differs);

    // `body(index)` for each i32 index below `count`, in blocks `name`.head, .body and .done. The
    // body may add blocks. The builder is left after the loop.
    void emit_counted_loop(uint32_t count, llvm::StringRef name, llvm::function_ref<void(llvm::Value* index)> body);

    void emit_array_init(const SignalSlot& s);

    // Whether a write of the whole aggregate at `lv` has waiters to tell, for which it must
    // compare old and new (LRM 9.4.2).
    bool write_wakes(const LValueInfo& lv) const;

    // The source resolves through its own guard (agg_read_ptr) as the copy forms it.
    void emit_agg_copy(const AggCopyInfo& info, const LValue& dlv, const Guarded& slv, const SourceText& at);

    Ref copied_type(const AggCopyInfo& info, const LValueInfo& lv) const;

    // The image of an aggregate place, for a consumer that only reads it: the place
    // where it is valid and the type's power-on image (Table 7-1) where not.
    // `as` is the type whose layout the reader expects, which must be the place's.
    llvm::Value* agg_read_ptr(const Guarded& g, Ref as);

    llvm::Value* agg_place_ptr(const Guarded& g, Ref type);

    // The container `g` names, for code that takes its elements to be those of the type `as`.
    llvm::Value* container_ptr(const Guarded& g, Ref as, HandleUse use);

    void lower_region(std::span<const Index> region);

    void branch_to(llvm::BasicBlock* bb);

    // -- Types --

    // The type of the value instruction `i` of the current body produces.
    ValueType type_of(Index i) const {
        assert(result_rule(ir_->tag(i)) != ty::none && "a statement has no type");
        return member_.types[static_cast<uint32_t>(i)];
    }

    // -- Value / lvalue access --

    Plane value_of(Index i) const;
    void set_value(Index i, Plane p);

    void set_lvalue(Index i, Guarded lv);

    llvm::Value* str_of(Index i) const;
    void set_str(Index i, llvm::Value* handle);

    llvm::Value* lv_string_ptr(const Guarded& lv, StringUse use);

    bool produces_string_temp(Index i);

    bool forwarded_string_store(Index j);

    FunctionId call_func_id(Index i) const;

    void build_str_temps();

    void build_dynarr_temps();

    void build_agg_elem_temps();

    Ref call_return_type(Index i) const;

    // -- Instruction dispatch --

    void lower_inst(Index i);

    // -- Leaves --

    Plane lower_constant(Ref ref);

    void lower_string_constant(Index i, Ref ref);

    llvm::Value* inst_path_handle(uint32_t scope);

    uint32_t body_scope() const;

    void lower_string_concat(Index i);

    Plane lower_string_relation(Inst::Tag tag, Index l, Index r);

    // -- State access --

    LValue signal_lvalue(Signal sig);

    LValue local_lvalue(uint32_t index);

    Plane lower_load(const LValue& lv);

    std::vector<llvm::Value*> wide_dyn_args(const LValue& lv, llvm::Value* mmp, llvm::Value* zp, uint32_t width);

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

    llvm::AllocaInst* entry_alloca(llvm::Type* ty, const llvm::Twine& name);

    // The one slot `name` of the current function, grown to the largest `ty` asked for. Only
    // for a temporary dead once the next runtime call returns. Code generation at -O0 never
    // overlaps two slots, so a slot per site would give a function with many formatting
    // calls a frame holding all of their arguments.
    llvm::AllocaInst* shared_alloca(llvm::ArrayType* ty, llvm::StringRef name);

    llvm::Value* frame_field(uint32_t local) {
        return b_.CreateStructGEP(frame_ty_, frame_, element_of(frame_ty_, local));
    }

    LValue dyn_agg_elem_lvalue(const LValueInfo& container,
                               const DynElem&    e,
                               llvm::Value*      data,
                               llvm::Value*      slot_index);

    Guarded element_select(const LValue&     el,
                           const LValueInfo& named,
                           Index             at,
                           Index             idx_expr,
                           llvm::Value*      inrange,
                           llvm::Value*      unknown,
                           llvm::Value*      extent,
                           llvm::Value*      legal);

    void lower_queue_push(Index i, bool front);

    void lower_format_p(Index i);

    void lower_queue_pop(Index i, bool front);

    void lower_queue_insert(Index i);

    void lower_queue_delete_idx(Index i);

    void lower_queue_append_range(Index i);

    void lower_container_size(Index i);

    void lower_container_delete(Index i);

    void lower_container_reset(Index i);

    // `dst = src` of two containers. With `last_use` nothing reads `src` again.
    void lower_container_copy(Index i, bool last_use = false);

    void lower_container_reverse(Index i);

    void lower_container_shuffle(Index i);

    void lower_container_sort(Index i);

    // -- Associative arrays (LRM 7.8, 7.9) --

    // An index as the runtime takes it. An integral or string one is its key bytes: `desc` is their
    // number, and `valid` is false if it has an x or z bit, null if it cannot (LRM 7.8.4, 7.8.6).
    // Any other is `raw`: the address of its value, with its rt_key_table in `desc`, which only the
    // rt_assoc_*_raw functions read. They find an invalid one themselves, so `valid` is null until
    // someone asks raw_key_valid; `fallible` says whether there can be an invalid one.
    struct AssocKey {
        llvm::Value* ptr      = nullptr;
        llvm::Value* desc     = nullptr;
        llvm::Value* valid    = nullptr;
        bool         raw      = false;
        bool         fallible = false;
    };

    AssocKey raw_key(const Guarded& key_lv, Ref key_type);

    llvm::Value* raw_key_valid(const AssocKey& key);

    llvm::CallInst* key_call(const AssocKey& key, llvm::FunctionCallee callee, llvm::ArrayRef<llvm::Value*> args);

    llvm::Value* reverse_bytes(llvm::Value* v);

    llvm::Value* key_leaf_word(llvm::Value* mustval, Ref type);
    llvm::Value* key_leaf_value(llvm::Value* word, Ref type);

    std::pair<llvm::Value*, llvm::Value*> normalize_integral_key(llvm::Value* mustval, const AssocKeyInfo& info);

    llvm::Value* integral_key_valid(Plane pl, bool four);

    AssocKey normalize_assoc_key_value(Index key, Ref assoc_type);

    AssocKey normalize_assoc_key_lvalue(const Guarded& key_lv, Ref assoc_type);

    void denormalize_assoc_key(llvm::Value* kptr, llvm::Value* klen, Ref assoc_type,
                               const Guarded& key_lv, Index at);

    void lower_assoc_exists(Index i);

    void lower_assoc_delete_key(Index i);

    void lower_assoc_traverse(Index i, Inst::Tag tag);

    void lower_store(const LValue& lv, Plane rhs);

    // Stages a write to a leaf that waits in the shadow.
    void lower_store_nb(const LValue& lv, Plane rhs, uint32_t leaf, const NbaHold& hold);

    void stage_shadow(const LValue& lv, const SignalSlot& s, const ShadowLeaf& m, Plane rhs);

    static Access arg_access(ArgDir dir) {
        return dir == ArgDir::In ? Access::Read : Access::Create;
    }

    llvm::Value* agg_arg_ptr(const Guarded& lv, Ref type, ArgDir dir);

    // A string or container that a deferred write copies.
    struct OwnedValue {
        Index value;    // the string, or the place of the container
        bool  last_use; // the record may take what the place holds (HandleCopyNbInfo)
        Index at;       // the store
    };
    // What a deferred write samples (LRM 9.4.5): the planes of a scalar, or else a value it owns.
    using DeferredValue = std::variant<Plane, OwnedValue>;

    // The target of the deferred store `i`, and the value it samples.
    std::pair<Guarded, DeferredValue> deferred_store(Index i, Index target, Index value, bool last_use);
    llvm::Value* wait_record(const LValue& lv, const DeferredValue& value, uint32_t events, const NbaHold& hold);

    void store_nb_after(const LValue& lv, const DeferredValue& value, llvm::Value* ticks, const NbaHold& hold);

    void store_nb_on(const LValue&                lv,
                     const DeferredValue&         value,
                     llvm::Value*                 count,
                     llvm::ArrayRef<llvm::Value*> trig_ids,
                     llvm::ArrayRef<TraceTrigger> traced,
                     const NbaHold&               hold);

    void emit_inertial_arm(const LValue& lv, Plane rhs, llvm::Value* ticks);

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
    // only when `below`. `at_end` is `idx == len`.
    struct ElemBelow {
        llvm::Value* idx64  = nullptr;
        llvm::Value* below  = nullptr;
        llvm::Value* at_end = nullptr;
    };

    ElemBelow elem_index_below(Plane idx, ValueType t, llvm::Value* len);

    llvm::Value* store_mask(const LValueInfo& lv, uint32_t sw);

    llvm::Value* place_val(const LValueInfo& lv, llvm::Value* v_iw, uint32_t sw);

    llvm::Value* merge_sel(llvm::Value* old, llvm::Value* ins_iw, const LValueInfo& lv, uint32_t sw,
                           llvm::Value* mask);

    llvm::Value* window_mask(const LValueInfo& lv, uint32_t sw);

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

    void stage_partial(const LValue& lv, const SignalSlot& s, const ShadowLeaf& m, Plane rhs);

    // -- Constant selects touch only the words they cover (LRM 11.5.1) --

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

    void lower_monitor_on();

    llvm::Value* expect_queue_ptr(uint32_t monitor);

    llvm::Value* expect_trace_id(uint32_t monitor);
    void lower_expect_wait(Index i);

    void lower_expect_wake(Index i);

    void emit_finish_exit();

    // Leave the body if what just ran in this thread finished the run or marked the thread
    // for abort, as `stops` says it may.
    void emit_stop_check(DesignQueries::Stops stops);

    void emit_finish_check();

    void emit_kill_check();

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

    // -- Places --

    Guarded place(Index i, Access access);

    // The place a method or `putc` changes. `writes` is whether the operation writes anything
    // where that place was not there before, which decides whether a queue element [$+1] on
    // the way is appended (LRM 7.4.5).
    Guarded method_place(Index i, llvm::Value* writes);

    // An element [$+1] that a walk appended: its queue, and whether the append happened (a full
    // bounded queue takes none).
    struct QueueAppend {
        llvm::Value* handle;
        llvm::Value* grew;
        Ref          type;
    };

    // The place of a memory load's target, adding to `appends` what has to go again if the load
    // stores nothing (LRM 7.4.5), which only the load itself tells.
    Guarded place_for_load(Index i, llvm::SmallVectorImpl<QueueAppend>& appends);
    void    undo_appends(llvm::ArrayRef<QueueAppend> appends, llvm::Value* stored);

    // The place `top`, being walked, and whether the operation on it writes anything where
    // it is new.
    struct PlaceUse {
        Index        top;
        llvm::Value* writes;
        // Where to record the appends, for an operation that may undo them.
        llvm::SmallVectorImpl<QueueAppend>* appends = nullptr;
    };

    Guarded walk_place(Index i, Access access, const PlaceUse& use);

    const Guarded& path_root(Index i) const;

    Guarded packed_place(Guarded lv, Index at, Index offset, uint32_t width, BoundsWhat what);

    Guarded const_part_place(Guarded lv, const PartSelect& ps);

    Guarded fixed_elem_place(Guarded lv, Index at, const ElemSelect& es);

    Guarded slice_place(Guarded lv, const ArrSlice& as);

    // `make()` where `ok` holds and `otherwise` where not; a null `ok` always holds.
    llvm::Value* pointer_if(llvm::Value* ok, llvm::function_ref<llvm::Value*()> make, llvm::Value* otherwise);

    Guarded container_elem_place(const Guarded&    box,
                                 Index             at,
                                 const ElemSelect& es,
                                 Access            access,
                                 const PlaceUse&   use);

    // LRM 7.10.1. A write to Q[$+1] of the queue `box` first appends the element. Returns
    // whether the index was that one, for which no bounds report is due.
    llvm::Value* append_past_end(const Guarded&    box,
                                 llvm::Value*      handle,
                                 Index             at,
                                 const ElemSelect& es,
                                 const PlaceUse&   use);

    // Whether the path from the element the select `at` gives down to `top` stays inside that
    // element while it holds its default.
    llvm::Value* path_in_new_element(Index top, Index at);

    Guarded entry_place(const Guarded& map, std::optional<Index> key, Access access);

    llvm::Constant* crv_model_global(const RandInfo& info);

    // A constant `rt_loc` of its own for every call: a report's repeat cap may be
    // keyed by its address.
    llvm::Constant* loc_global(const SourceText& at);

    llvm::Constant* bounds_site_global(const SourceText& idx, const SourceText& acc,
                                       const std::string& name, BoundsWhat what, int32_t left,
                                       int32_t right, int32_t width = 1);

    void add_elem_bounds_check(LValueInfo&       target,
                               Index             at,
                               const LValueInfo& named,
                               Index             idx_expr,
                               llvm::Value*      inrange,
                               llvm::Value*      unknown,
                               llvm::Value*      extent,
                               int32_t           left  = 0,
                               int32_t           right = 0);

    void add_select_bounds_check(LValueInfo& target, Index at, Index off_expr, const SelectVerdict& v,
                                 BoundsWhat what, uint32_t container_width, uint32_t sel_width);

    void emit_string_bounds_check(Index at, llvm::Value* str, Index idx_expr, const std::string& name,
                                  bool is_write);

    void emit_queue_bounds_check(Index at, llvm::Value* handle, Index idx_expr, const LValueInfo& named,
                                 bool allow_append);

    void emit_empty_pop_bounds_check(Index at, llvm::Value* handle, const LValueInfo& named);

    void emit_assoc_key_bounds_check(llvm::Value* kvalid, const LValueInfo& map, Index key, bool is_write);

    void emit_bounds_call(const BoundsCheck& bc, bool is_write);

    void emit_bounds_reports(const LValueInfo& lv, bool is_write);

    // Mirrors `rt_null_site` and `rt_null_kind` in Runtime.h (LRM 8.4, 25.9).
    enum class NullKind : int32_t { Class = 0, Iface = 1, Covergroup = 2 };

    llvm::Constant* null_site_global(const SourceText& at, NullKind kind);

    void emit_null_handle_check(llvm::Value* handle, Index at, NullKind kind = NullKind::Class);
    // LRM 13.4.4, ahead of instruction `i` of a marked body. Names this thread for a call or a
    // `fork` in a body that names one, returning the name to restore after it, if it did;
    // and stops the run at a statement that schedules an event if the thread may not.
    std::optional<llvm::Value*> emit_schedule_guard(Index i);
    // The runtime's record of a thread of this kind (rt_caller), one per LLVM module.
    llvm::GlobalVariable* caller_record(CallerKind kind);

    llvm::Constant* ref_site_global(const SourceText& at, std::string_view formal);

    void emit_ref_name_table();

    void emit_ref_epoch_check(const RefBinding& rb);

    // `--sanitize=divzero`: report, then fall through, when the i1 `divisor_zero` holds
    // for the divide or modulo being lowered. Nothing is emitted when it is off.
    void emit_divzero_check(llvm::Value* divisor_zero);

    void lower_tagged_check(Index i);
    void lower_report_if(Index i);
    void emit_report_when(llvm::Value* hit, llvm::FunctionCallee report, Index at);

    llvm::Constant* tagged_site_global(const SourceText& at, const TaggedCheckInfo& info);

    llvm::Constant* alloc_site_global(const SourceText& at, std::string_view what, std::string_view name = {});

    void lower_severity(Index i);

    void lower_fflush(Index i);

    void lower_fopen_fd(Index i);

    void lower_fopen_mcd(Index i);

    void lower_system(Index i);

    // The two randomize() session instructions (RandOp).
    void lower_rand(Index i);

    void emit_rand_end(llvm::Value* session, llvm::Value* succeeded);

    void lower_cover_query(Index i);

    void lower_cover_ctl(Index i);

    void lower_fclose(Index i);

    void lower_file_unary(Index i, llvm::FunctionCallee callee);

    void lower_ungetc(Index i);

    void lower_fseek(Index i);

    void lower_fgets(Index i);

    // The variable a system task writes its result to.
    struct VectorDest {
        llvm::Value* mm; // i(2*width) must|may, or iW when `two_state`
        llvm::Value* z;  // iW z plane, a null pointer when there is none
        uint32_t     width;
        bool         two_state;
    };
    struct StringDest {
        llvm::Value* str;
    };
    struct RealDest {
        llvm::Value* real; // a double, or a float when `width` is 32
        uint32_t     width;
    };
    using TaskDest = std::variant<VectorDest, StringDest, RealDest>;
    TaskDest task_dest(Index i);

    void store_scan_arg(Index i, llvm::Value* arg, const TaskDest& dst);

    // The bytes of a constant string as the runtime takes them: a pointer and a length.
    struct TextArg {
        llvm::Value* ptr;
        llvm::Value* len;
    };
    TextArg const_text(const std::string& text);

    // LRM 21.3.3. A runtime format passes the string's own bytes, borrowed for the call.
    struct FormatArg {
        llvm::Value* fmt;
        llvm::Value* len;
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

    MemTarget resolve_mem_target(Index                               target,
                                 Ref                                 type,
                                 Ref                                 base_type,
                                 uint32_t                            slice,
                                 Index                               slice_base,
                                 Index                               slice_end,
                                 const char*                         task,
                                 Access                              access,
                                 llvm::SmallVectorImpl<QueueAppend>* appends = nullptr);

    void finish_mem_load(const MemTarget& t, llvm::Value* changed, const char* prefix);

    void lower_fread_word(Index i);

    void lower_fread_mem(Index i);

    void lower_readmem(Index i);

    // -- Value-change dump (VCD, LRM §21.7) --

    void emit_guarded_vcd_touch(llvm::FunctionCallee                                  fn,
                                llvm::function_ref<llvm::SmallVector<llvm::Value*, 2>()> make_args,
                                llvm::Value* extra = nullptr);

    llvm::Value* defer_gen_ptr();

    // Null when the process never has a deferred report.
    llvm::Value* defer_gen_ptr_of(uint32_t process);
    llvm::Value* defer_gen_ptr_for(uint32_t g);

    void emit_defer_gen_bump();

    // `delta` is 1 at a resume or activation start, kGenDisableBump at a `disable`.
    void emit_defer_gen_bump_at(llvm::Value* gen, uint64_t delta = 1);

    llvm::Value* load_gen();

    void store_gen(llvm::Value* gen);

    // The generation this body republishes after a resume, or null when it has none.
    llvm::Value* body_gen();

    llvm::Value* vcd_index_value(Signal sig, int32_t base);

    void vcd_touch_lvalue(const LValueInfo& lv, uint32_t leaves);

    void vcd_touch_signal(Signal sig);
    bool vcd_touch_bound(Signal sig);

    void vcd_touch_array(Signal sig);

    // `element` is the address of the element of the array `sig` that was written.
    void vcd_touch_element(Signal sig, llvm::Value* element);

    void vcd_touch_event_obj(llvm::Value* obj);

    void vcd_touch_event_unused(Signal sig);

    void lower_dump_file(Index i);

    void lower_dump_limit(Index i);

    void lower_dump_vars();

    // The function of root that registers every dumped signal (lower_dump_vars).
    llvm::Function* vcd_register_fn();

    void lower_dump_control(DumpCtl ctl);

    void lower_ret_void();

    void lower_ret(Index value);

    void lower_call_inst(Index i);

    llvm::Value* load_vtable_callee(const VirtualCallInfo& vci, Index at);

    // What a dispatched call runs and the record it passes it, after the null check of its
    // handle.
    std::pair<llvm::Value*, llvm::Value*> dispatched_callee(const VirtualCallInfo& vci, Index at);

    // The field of method `method` of Module::vif_methods in `record`, the record of
    // one of its instances.
    llvm::Value* load_iface_method(llvm::Value* record, uint32_t method);

    // The rt_iface_entry array of the class whose vtable is at `vptr`.
    llvm::Value* load_ifaces(llvm::Value* vptr);

    void lower_virtual_call_inst(Index i);

    void lower_call_common(Index i, FunctionId id, llvm::Value* callee, llvm::Value* record, ExtraSlice actuals);

    llvm::Value* dpi_spill_words(llvm::Value* plane, uint32_t nchunks);
    llvm::Value* dpi_load_words(llvm::Value* buf, uint32_t nchunks, uint32_t w);

    llvm::Value* dpi_vec_alloca(DpiCType ct, uint32_t nchunks);

    void dpi_vec_copyin(DpiCType ct, Plane pl, bool four, uint32_t w, llvm::Value* scratch);

    Plane dpi_vec_copyout(DpiCType ct, llvm::Value* scratch, uint32_t w);

    // The C copy of a fixed array's elements, unpacked into its slots when C returns. `reverse`
    // is a descending range; `scalar` is a named scalar, copied as its C type.
    struct OaMarshal {
        llvm::Value*      buf;
        llvm::StructType* slot; // element slot type
        uint32_t          ew;
        uint32_t          n;
        uint32_t          nch;
        bool              has_z;
        bool              is_logic;
        bool              reverse;
        bool              scalar;
        llvm::Value*      queue_handle = nullptr;
    };

    // An `output` / `inout` open-array actual, finished when C returns.
    struct OaWriteBack {
        LValue                      actual; // what C was handed: a variable or a temporary
        llvm::Value*                data;   // its elements
        llvm::Value*                bytes;  // their size, i64
        std::optional<llvm::Value*> old{};  // a copy from before the call, when something waits
        std::optional<OaMarshal>    marshal{};
        uint32_t                    leaves = 0; // of a fixed array, for the waveform
    };

    OaWriteBack dpi_oa_written(const LValue& actual, llvm::Value* data, llvm::Value* bytes);

    llvm::Value* dpi_oa_heap_buf(uint64_t bytes, std::vector<llvm::Value*>& heap);

    llvm::Value* dpi_oa_buf_elem(llvm::Value* buf, uint32_t total, bool is_logic, llvm::Value* flat);

    void emit_dpi_oa_pack_ir(llvm::Value*      storage,
                             llvm::Value*      buf,
                             llvm::StructType* slot,
                             uint32_t          n,
                             uint32_t          ew,
                             uint32_t          nch,
                             bool              has_z,
                             bool              is_logic,
                             bool              reverse);

    void emit_dpi_oa_unpack_ir(llvm::Value*      buf,
                               llvm::Value*      storage,
                               llvm::StructType* slot,
                               uint32_t          n,
                               uint32_t          ew,
                               uint32_t          nch,
                               bool              has_z,
                               bool              is_logic,
                               bool              reverse);

    llvm::Value* emit_svopen(llvm::Value* data, llvm::Value* left, llvm::Value* right,
                             llvm::Value* nelem, llvm::Value* elem_bytes, llvm::Value* ew,
                             llvm::Value* is_logic);

    llvm::Value* build_dpi_dynarray_desc(const LValue& lv, DpiCType elem_ct, ArgDir dir,
                                         std::vector<OaWriteBack>& backs, std::vector<llvm::Value*>& heap);

    llvm::Value* build_dpi_open_array_desc(Index                      a,
                                           DpiCType                   elem_ct,
                                           ArgDir                     dir,
                                           bool                       allow_zero_copy,
                                           std::vector<OaWriteBack>&  backs,
                                           std::vector<llvm::Value*>& heap);

    // Save/restore (not set/clear) because import tasks can nest.
    struct DpiCallerSave {
        llvm::Value* in_task = nullptr;
        llvm::Value* proc    = nullptr;
        llvm::Value* home    = nullptr;
        llvm::Value* rng     = nullptr;
    };

    DpiCallerSave dpi_publish_caller();

    void dpi_restore_caller(const DpiCallerSave& saved);

    // `scope` is the svScope of a context import, where the call site does not fix it.
    void         lower_dpi_call(Index i, const CallInfo& ci, const Function& f, llvm::Value* scope = nullptr);
    llvm::Value* dpi_scope_value(FunctionId callee);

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

    llvm::Value* dpi_arg_to_c(DpiCType t, Plane p, bool four);

    Plane dpi_c_to_plane(DpiCType t, llvm::Value* r);

    llvm::Value* record_slot();

    llvm::Value* fork_live_slot();

    void emit_fork_record_abandon();

    llvm::Value* fork_record_slot();

    void emit_fork_record_release(LlvmBuilder& b, llvm::Value* rec);

    void lower_fork_inst(Index i);

    void lower_task_call_inst(Index i);

    llvm::Value* build_rt_args(std::span<const Index> args, std::span<const uint32_t> signs);

    void lower_display(Index i);

    void lower_fdisplay(Index i);

    void emit_display(const DisplayInfo& info, llvm::Value* desc);

    void emit_display_to(const DisplayInfo& info, llvm::Value* desc, llvm::FunctionCallee sink);

    void store_field(llvm::StructType* sty, llvm::Value* elt, unsigned idx, llvm::Value* v);

    // -- Plane helpers --

    llvm::Value* must_of(Plane a, bool four);
    llvm::Value* must_of(Index i);
    llvm::Value* may_of(Plane a, bool four);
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
    llvm::Value* wide_arith(llvm::FunctionCallee callee, llvm::Value* a, llvm::Value* b);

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

    llvm::Value* container_len(llvm::Value* handle, Ref type);

    // What the handle of a queue or dynamic array says about where the elements are, as
    // rt_internal::Sequence does in the runtime. Only a queue is a ring: the element at
    // position i of a dynamic array is in slot i.
    struct SequenceFields {
        struct Ring {
            llvm::Value* head;
            llvm::Value* cap;
        };
        llvm::Value*        data = nullptr;
        llvm::Value*        len  = nullptr;
        std::optional<Ring> ring;
    };

    SequenceFields load_sequence(llvm::Value* handle, Ref type);

    llvm::Value* sequence_slot(const SequenceFields& s, llvm::Value* idx);

    LValue buffer_elem_lvalue(llvm::Value* data, const DynElem& e, llvm::Value* slot);

    Plane emit_container_eq_loop(const Guarded& lhs, const Guarded& rhs, Ref type, AggEqMode mode);

    Plane emit_assoc_eq_loop(const Guarded& lhs, const Guarded& rhs, Ref type, AggEqMode mode);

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
    void  lower_stream_op(Index i);
    void  lower_stream_put(Index i);
    void  lower_stream_get(Index i);
    void  lower_stream_fill(Index i);

    // How the elements of an array of packed values lie in memory, as rt_stream_put_array and
    // rt_stream_fill take it (Runtime.h).
    struct StreamElements {
        llvm::Constant* stride;
        llvm::Constant* width;
        llvm::Constant* z_off;
        llvm::Constant* four_state;
    };
    // `array` is the type of the storage, so the layout is that of the place read or written,
    // with or without a z word.
    StreamElements stream_elements(Ref array);
    StreamElements stream_layout(Ref element);
    // Appends the one element at `data`.
    void put_stream_elements(llvm::Value* data, const StreamElements& e, llvm::Value* site);
    // A stack buffer laid out as one stored value of `width` bits, `z` null without a z word.
    struct StreamCell {
        llvm::Value*   data;
        llvm::Value*   z;
        StreamElements layout;
    };
    StreamCell stream_cell(uint32_t width, bool four_state, bool has_z, const char* name);
    // The run `info` names of an array of type `array`, as positions in its storage: the first as
    // a signed i64, saturated, and their number.
    std::pair<llvm::Value*, llvm::Value*> stream_run(const StreamInfo& info, Ref array);
    void put_stream_array(Index place, Ref type, const StreamInfo& info, llvm::Value* site);

    // `count` copies of the `part_width`-bit value `v`, side by side, as one iW value.
    llvm::Value* replicate(llvm::Value* v, uint32_t part_width, uint32_t count);

    Plane lower_repl(Plane v, bool four, uint32_t part_width, uint32_t count);

    // -- Control flow: if/else with two regions. X/Z condition takes else. --

    void lower_cond(Index i);

    // -- Failed checks --

    void lower_attempt(Index i);

    // Whether the code being emitted is in an `attempt` body, so that a failed check leaves the
    // body. A helper function made while one is being lowered is not in it.
    bool in_attempt() const {
        return attempt_ && attempt_->end->getParent() == b_.GetInsertBlock()->getParent();
    }

    // Every failed check goes through `check`, which alone decides between an `attempt` body and
    // the code outside one.

    // What a failed check does outside an `attempt` body.
    enum class Outside : uint8_t {
        Fatal,  // `report` makes the call that ends the run
        Report, // under --sanitize=bounds `report` reports and the run goes on; else nothing
        Silent, // nothing: the access or the runtime deals with it
    };

    // How the branch of a check is written.
    struct CheckBranch {
        const char* failed   = "attempt.fail";
        const char* passed   = "attempt.ok";
        bool        weighted = true;  // the failing side is the rare one
        bool        fails_if = false; // the value of the condition where the check fails
    };

    // Goes on where the check passes. Where it fails, an `attempt` body is left with `kind`, and
    // code outside one does what `outside` says. `cond` makes the condition and `report` the
    // report, each only if it is used. Returns whether a failure leaves an `attempt` body.
    template<class Cond, class Report>
    bool check(FaultKind kind, Outside outside, const CheckBranch& shape, Cond&& cond, Report&& report) {
        const bool leaves = in_attempt();
        if (!leaves && (outside == Outside::Silent ||
                        (outside == Outside::Report && !sanitizer_on(config_.sanitizers, Sanitizer::Bounds)))) {
            return false;
        }
        llvm::Value* const value = cond();
        if (const auto* c = llvm::dyn_cast<llvm::ConstantInt>(value);
            leaves && c != nullptr && c->isOne() != shape.fails_if) {
            return true;
        }
        auto* const fn     = b_.GetInsertBlock()->getParent();
        auto* const failed = llvm::BasicBlock::Create(ctx_, shape.failed, fn);
        auto* const passed = llvm::BasicBlock::Create(ctx_, shape.passed, fn);
        auto* const br =
          shape.fails_if ? b_.CreateCondBr(value, failed, passed) : b_.CreateCondBr(value, passed, failed);
        if (shape.weighted) {
            constexpr uint32_t often = 1u << 20;
            br->setMetadata(
              llvm::LLVMContext::MD_prof,
              llvm::MDBuilder(ctx_).createBranchWeights(shape.fails_if ? 1 : often, shape.fails_if ? often : 1));
        }
        b_.SetInsertPoint(failed);
        if (leaves) {
            leave_attempt(kind);
        } else if constexpr (std::is_void_v<std::invoke_result_t<Report>>) {
            report();
            b_.CreateBr(passed);
        } else {
            llvm::CallInst* const call = report();
            call->addFnAttr(llvm::Attribute::NoReturn);
            call->addFnAttr(llvm::Attribute::Cold);
            b_.CreateUnreachable();
        }
        b_.SetInsertPoint(passed);
        return leaves;
    }

    // A check that only an `attempt` body acts on.
    template<class Cond>
    bool check_attempt(FaultKind kind, Cond&& cond) {
        return check(kind, Outside::Silent, {}, cond, [] {});
    }

    // Leaves an `attempt` body where `unknown`, the x or z bits of an index, is true. Before
    // the check of the index's range, which it would fail too.
    void check_index_known(llvm::Value* unknown) {
        check(FaultKind::UnknownIndex, Outside::Silent, { .fails_if = true }, [&] { return unknown; }, [] {});
    }

    // The check of an index, which --sanitize=bounds reports. `make` gives the BoundsCheck.
    template<class Cond, class Make>
    void check_index(FaultKind kind, bool is_write, Cond&& ok, Make&& make) {
        check(kind, Outside::Report, { .failed = "bounds.bad", .passed = "bounds.ok", .weighted = false }, ok, [&] {
            emit_bounds_call(make(), is_write);
        });
    }

    void leave_attempt(FaultKind kind);

    // Whether index verdicts are used, for a verdict that costs a call to make.
    bool checks_bounds() const {
        return in_attempt() || sanitizer_on(config_.sanitizers, Sanitizer::Bounds);
    }

    // `ok`, and that the index has no x or z bit, which `unknown` says.
    llvm::Value* known_and(llvm::Value* ok, llvm::Value* unknown);

    // Emits `call`, a queue method at the position `idx_expr` gives, so that it runs only where
    // that has no x or z bit: with one the method has no effect (LRM 7.10.2.2, 7.10.2.3). The
    // runtime refuses a position outside the queue.
    template<class Call>
    void when_position_known(Index idx_expr, Call&& call) {
        llvm::Value* const unknown = any_unknown(idx_expr);
        if (const auto* c = llvm::dyn_cast<llvm::ConstantInt>(unknown); c != nullptr && c->isZero()) {
            call();
            return;
        }
        auto* const fn   = b_.GetInsertBlock()->getParent();
        auto* const then = llvm::BasicBlock::Create(ctx_, "position.known", fn);
        auto* const cont = llvm::BasicBlock::Create(ctx_, "position.cont", fn);
        b_.CreateCondBr(unknown, cont, then);
        b_.SetInsertPoint(then);
        call();
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }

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

    void emit_disable_poll_block(size_t j);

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

    llvm::Value* proc_arg();

    // The address of member `M` of the rt_proc at `pcb`.
    template<auto M>
    llvm::Value* pcb_field(llvm::Value* pcb) {
        return b_.CreateStructGEP(pcb_ty(), pcb, rt_types::field_index<M>);
    }

    llvm::Value* proc_pcb_slot(uint32_t proc_index);

    // End what the `initial`s of program instance `inst` forked (LRM 24.3), and with
    // `with_self` the `initial`s too (24.7).
    void emit_program_kill(uint32_t inst, bool with_self);

    llvm::GlobalVariable* program_initials_table();

    void emit_proc_state(uint32_t from, uint32_t to);

    void emit_proc_status_notify(llvm::Value* pcb, llvm::Value* skip_flag = nullptr);

    void emit_proc_park_notify();

    llvm::Value* emit_proc_object(llvm::Value* pcb, Ref class_ref);

    llvm::Value* proc_pcb_of(llvm::Value* handle, Index at);

    llvm::Value* proc_obj_pcb_slot(Ref class_ref, llvm::Value* obj);

    // Wake every thread parked on the waiter list at `head`. `who` names the thread whose
    // completion does it, for the trace (null: not known).
    void emit_proc_wake_waiters(llvm::Value* head, llvm::Value* who);

    // Take every node of the list starting at `head` off it and `push` each thread that is
    // not queued already.
    void emit_wake_list(llvm::Value* head, llvm::function_ref<void(llvm::Value* thread)> push);

    // Branch away while the run is finishing, leaving the insert point in the code to skip;
    // returns the block to close it into, or null in a body that cannot end while finishing.
    // Call it after the body is lowered, when `has_finish_exit_` is known.
    llvm::BasicBlock* emit_unless_finishing();

    void emit_wait_link(llvm::Value* node, llvm::Value* headp, llvm::Value* handle);

    void emit_proc_complete();

    void emit_pcb_acts_link();

    void emit_pcb_acts_unlink();

    llvm::BasicBlock* proc_abort_exit() const;

    void emit_polls_with_suspend();

    void emit_proc_wake_marked(llvm::Value* chain);

    void lower_proc_kill(llvm::Value* target, bool with_self);

    llvm::Value* proc_wait_node();

    void lower_proc_query(Index i);

    void emit_proc_suspend(llvm::Value* pcb);

    void emit_proc_resume(llvm::Value* pcb);

    void emit_proc_wait_woken(llvm::Value*               detached,
                              llvm::function_ref<void()> drop,
                              llvm::BasicBlock*          park,
                              llvm::BasicBlock*          done);

    void lower_wait_fork();

    void emit_proc_publish_rng();

    llvm::Value* proc_rng_of(llvm::Value* pcb);

    void lower_proc_ctl(Index i);

    void lower_proc_wait(Index i);

    void emit_proc_unlink_node(llvm::Value* node);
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

    llvm::Value* disable_slot(LlvmBuilder&           b,
                              llvm::GlobalVariable*& gv,
                              const char*            name,
                              llvm::Type*            elem,
                              llvm::Constant*        init,
                              uint32_t               target);

    llvm::Value* disable_head_ptr(LlvmBuilder& b, uint32_t t);

    void emit_disable_link(uint32_t target, llvm::Value* node, llvm::Value* flag = nullptr, bool ends_thread = false);

    void emit_disable_unlink(uint32_t target, llvm::Value* node);

    size_t block_index(uint32_t label) const;

    llvm::BasicBlock* leave_blocks(size_t floor, llvm::BasicBlock* to, size_t session_floor = 0);

    llvm::BasicBlock* leave_from(size_t top, size_t floor, llvm::BasicBlock* to);

    // -- What is being lowered --

    const BodyKind              kind_;
    std::optional<Coroutine>    coro_;    // a task, and a process that is not a thunk
    std::optional<FunctionExit> fn_exit_; // a function
    MemberState                 member_;

    // Null in code that comes from no instruction (a commit function, a dispatcher, main).
    const Ir* ir_ = nullptr;
    // The instruction being lowered, for reports that name it.
    Index cur_inst_ = Index{ 0 };
    // The function or task (in_subroutine).
    const Function* cur_fn_         = nullptr;
    uint32_t        cur_proc_scope_ = Process::no_scope;
    // Set while lowering a PreInit process, whose stores apply variable declaration
    // initializers: they must generate no events, so
    // wait-queue servicing is skipped.
    bool silent_stores_ = false;
    bool runs_once_     = false;
    // LRM 24.3.
    bool in_program_body_ = false;
    // Set once this body has a way out for a finishing run (emit_finish_exit).
    bool has_finish_exit_ = false;
    // LRM 24.3.1. Kept separate from in_program_body_ (only `initial` counts toward implicit finish).
    bool in_reactive_home_body_ = false;
    bool in_reactive_home_fn_   = false;
    // LRM 24.3.1, 24.5, 16.17.
    bool body_home_is_runtime_ = false;
    // LRM 24.3.
    uint32_t cur_program_inst_ = kNoProgramInst;
    // The deferred-assertion generation counter's group (-1 = none).
    int32_t cur_defer_group_ = -1;
    // Whether the body is subscribed statically (subscribed_statically).
    // emit_arm_wake_word asserts it is not: its entry would wake the body at the park.
    bool static_sub_body_ = false;

    // The instruction being lowered told the waiters of a container it has yet to change.
    bool holds_event_nets_ = false;

    // -- The LLVM function and what it is passed --

    llvm::Function* fn_    = nullptr;
    llvm::Value*    state_ = nullptr;
    llvm::Value*    wheel_ = nullptr;
    // The instance whose code it is, its record, and the process's ordinal in the unit.
    uint32_t     own_anchor_  = SignalSlot::no_anchor;
    llvm::Value* own_ctx_     = nullptr;
    uint32_t     own_ordinal_ = 0;
    // LRM 18.13. Never null while a body lowers.
    llvm::Value* rng_slot_ = nullptr;
    // LRM 9.7. Null in designs without `process`.
    llvm::Value* pcb_ = nullptr;
    // LRM 24.3.1.
    llvm::Value* home_arg_ = nullptr;
    // The scheduled flag: the wake word of its slot in clotho.wake
    // for a process, or a frame-resident alloca for a task.
    llvm::Value* sched_ptr_ = nullptr;
    // In a task or function that needs the generation: the frame slot
    // holding the pointer read at entry (a fork child's own cell), else null.
    llvm::Value* gen_slot_ = nullptr;
    // Whether that counter is this fork child's own (rt_gen_cell_alloc).
    bool owns_gen_cell_ = false;
    // LRM 9.7. The thread of pcb_ is the body's own, and ends with it.
    bool completes_pcb_ = false;
    // Of the subroutine, else null.
    const Signature* sig_ = nullptr;
    // The subroutine's locals: one field of frame_ty_ each, in order.
    llvm::StructType*       frame_ty_ = nullptr;
    llvm::Value*            frame_    = nullptr;
    std::vector<FrameSlot>  frame_slots_;
    std::vector<RefBinding> ref_ptr_;
    // In a thunk: the nets no other group reads, which have no state slot.
    std::unordered_map<uint32_t, llvm::Value*> local_alloca_;
    // Keyed on its llvm::Function: one emitted from within a body (bound_store_fn) makes its own.
    llvm::Value* gc_mutator_cur_ = nullptr;
    // How many wake thunks it has made (emit_ref_wake_thunk).
    uint32_t n_ref_wakes_ = 0;

    // -- Where in the body lowering is --

    // Innermost-first stack of the enclosing loops' (step, exit) blocks; a
    // `continue` branches to `.first`, a `break` to `.second`.
    std::vector<std::pair<llvm::BasicBlock*, llvm::BasicBlock*>> loop_targets_;
    // block_targets_.size() when each loop of loop_targets_ was entered: a `break` or
    // `continue` leaves every targeted block opened inside the loop (leave_blocks).
    std::vector<size_t>         loop_block_depth_;
    std::vector<OpenNamedBlock> block_targets_;
    // Innermost last. Generated code opens and closes them with no targeted block or
    // loop of the source in between, so every exit taken while one is open leaves it,
    // before any block.
    std::vector<OpenSession> open_sessions_;
    // Another instance's record that place accesses go through (CtxOverride).
    llvm::Value*           ctx_override_        = nullptr;
    uint32_t               ctx_override_anchor_ = SignalSlot::no_anchor;
    // Set for a member that some instance binds; ctx_override_ is then null.
    BoundMember            handle_member_;
    llvm::Value*           handle_ctx_ = nullptr; // the record of the handle access being emitted
    std::optional<VcdFold> vcd_fold_;
    // The snapshots str_chg_snapshot took that str_chg_after has yet to release. Missing that
    // bracket around a waited-on string write fails the build instead of hanging waiters.
    llvm::SmallVector<llvm::Value*, 2> str_chg_open_;
    // What the instruction being lowered has to restore after it (emit_schedule_guard), else null.
    std::optional<llvm::Value*> caller_outer_;

    // The innermost `attempt` whose body is being lowered.
    struct AttemptExit {
        llvm::BasicBlock* end;
        llvm::PHINode*    kind;        // the instruction's value, in `end`
        size_t            block_depth; // block_targets_.size() at entry
        size_t            sessions;    // open_sessions_.size() at entry
    };
    std::optional<AttemptExit> attempt_;
    // The instruction lower_region is lowering and how many GenSites it has added
    // so far; gen_inst_ is kNoGenInst outside one (a commit function, a dispatcher).
    static constexpr uint32_t kNoGenInst = UINT32_MAX;
    uint32_t                  gen_inst_  = kNoGenInst;
    uint32_t                  gen_seq_   = 0;

    // -- The NBA blocks it opens --

    // Keyed on source-IR segment epoch, not LLVM basic block (4-state ops split blocks mid-statement).
    uint32_t cur_seg_epoch_   = 0;
    int64_t  cur_block_epoch_ = -1; // epoch cur_block_ was opened at (-1: none)
    uint32_t cur_block_       = 0;  // in LoweredBody::blocks
    // The subroutine's ordinal in its unit, whose first NBA block
    // id is that RecordPart::SubroutineBlock of the record.
    uint32_t cur_sub_ordinal_ = 0;
};

} // namespace clotho::ir::backend
