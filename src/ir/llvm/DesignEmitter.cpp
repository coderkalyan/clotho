
#include "ir/llvm/BodyEmitter.h"

#include <llvm/IR/ValueSymbolTable.h>

namespace clotho::ir::backend {

std::vector<std::unique_ptr<llvm::Module>> DesignEmitter::take_unit_modules() {
    return std::move(unit_modules_);
}

std::vector<RuntimeSymbol> DesignEmitter::runtime_symbols() const {
    std::vector<RuntimeSymbol> out;
    out.reserve(runtime_uses.size());
    for (const auto& [name, symbol] : runtime_uses) {
        out.push_back(symbol);
    }
    return out;
}

void DesignEmitter::run() {
    queries_.emplace(mod_, facts_.uses.process_randstate);
    if (config_.xz_audit) {
        for (size_t k = 0; k < facts_.process_values.size(); ++k) {
            audit_bits_.emplace(&mod_.processes()[k].ir, &facts_.process_values[k]);
        }
        for (size_t f = 0; f < facts_.function_values.size(); ++f) {
            audit_bits_.emplace(&mod_.function(static_cast<FunctionId>(f)).ir, &facts_.function_values[f]);
        }
    }
    if (stat_on(config_.stats, Stat::NeverX)) {
        report_never_x_stat();
    }
    build_slots();
    build_rng_global();  // before any body: every call site passes an RNG pointer
    build_wheel_global();    // before any body: a function reads the clock from it
    build_sched_flags();     // before compute_fusion_groups: a group is a list of def-local process ordinals
    compute_subscription_order();
    compute_fusion_groups(); // before build_wait_queues: bucket capacities count schedule-group subscriptions
    layout_.emplace(mod_, tree_, storage_, *queries_, facts_.vif_wait, classify_local_nets());
    state_tys_ = state_types(*layout_);
    place_signals(*layout_, state_tys_);
    build_shadow_types();
    emit_state_global(); // before any body: storage_ptr names the globals
    if (stat_on(config_.stats, Stat::Dedup)) {
        report_dedup_stat();
    }
    if (stat_on(config_.stats, Stat::CombFuse)) {
        report_comb_fuse_stat();
    }
    if (std::any_of(facts_.fn_gen.begin(), facts_.fn_gen.end(), [](uint8_t v) { return v != 0; }) ||
        std::any_of(facts_.processes.begin(), facts_.processes.end(),
                    [](const auto& p) { return p.gen_counter; })) {
        gen_global();
    }
    if (stat_on(config_.stats, Stat::Finish)) {
        report_finish_stat();
    }
    design_uses_strobe_   = facts_.uses.strobe;   // gates the Postponed-region drain loop
    design_uses_monitor_  = facts_.uses.monitor;
    design_uses_observed_ = facts_.uses.observed; // gates the Observed-region flush
    design_uses_defer_    = facts_.uses.defer;    // gates the deferred-assertion flushes
    design_uses_disable_  = facts_.uses.disable;
    // LRM 24.3. Enabled when a design can fork (needed for program descendant termination).
    design_uses_process_ = facts_.uses.process || (queries_->has_program_initial() && queries_->design_forks());
    design_uses_suspend_ = facts_.uses.process_suspend;
    design_uses_status_  = facts_.uses.process_status;
    // LRM 4.4.2.5, 4.4.2.7, 24.3.
    design_uses_reactive_ =
      facts_.uses.reactive || queries_->has_observed() || queries_->has_program() || queries_->has_renba();
    // LRM 24.3.1.
    design_uses_reactive_cont_ = queries_->has_reactive_continuous();
    if (design_uses_reactive_) {
        DesignQueries::ProgramExits programs = DesignQueries::find_program_exits(mod_, queries_->call_graph());
        sched_state_.program_inst_procs      = std::move(programs.inst_procs);
        sched_state_.program_inst_of_proc    = std::move(programs.inst_of_proc);
        sched_state_.program_exit_owner      = std::move(programs.fn_owner);
        ensure_reactive_queue();
        if (design_uses_reactive_cont_) {
            ensure_reactive_cont_queue();
        }
        if (queries_->reactive_has_delay()) {
            ensure_re_inactive_queue();
        }
    }
    build_vcd_index();       // before build_nba_state: fills vcd_index_ / design_uses_vcd_
    build_wait_queues();
    build_dpi_scopes(); // before the records are filled: they hold the scope indices
    assign_id_fields();
    ports_.emplace(mod_, tree_, *layout_, port_facts(), design_uses_vcd_, config_.port_wake_needs);
    // The instances of one type have the same methods, in the same order.
    std::vector<uint32_t> methods(tree_.size(), 0);
    method_fields_.reserve(mod_.vif_methods.size());
    for (const std::vector<FunctionId>& targets : mod_.vif_methods) {
        method_fields_.push_back(targets.empty() ? 0 : methods[subroutine_anchor(mod_.function(targets.front()))]);
        for (const FunctionId f : targets) {
            const uint32_t a = subroutine_anchor(mod_.function(f));
            assert(methods[a] == method_fields_.back() && "one field for a method in every record");
            ++methods[a];
        }
    }
    // The instances of one type have the same bound members, numbered alike.
    std::vector<uint32_t> members(tree_.size(), 0);
    member_field_.assign(mod_.vif_slots.size(), no_member);
    for (uint32_t k = 0; k < mod_.vif_slots.size(); ++k) {
        if (facts_.bound_slots[k] == 0) {
            continue;
        }
        check_member_ports(mod_.vif_slots[k]);
        for (const VifSlot::Target& t : mod_.vif_slots[k].targets) {
            const uint32_t a = tree_.of_scope(t.scope);
            if (a == InstanceTree::none) {
                continue;
            }
            if (member_field_[k] == no_member) {
                member_field_[k] = members[a];
            }
            if (members[a] != member_field_[k]) {
                internal_error("internal: a bound member lies differently in the records of one type");
            }
            ++members[a];
        }
    }
    records_.emplace(tree_, *layout_, *ports_, sched_state_.n_owned, methods, members, record_uses());
    record_tys_ = record_types(*layout_, state_tys_, *ports_, *records_);
    record_gvs_.resize(tree_.size());
    used_imports_.resize(tree_.size());
    build_nba_state();

    // Must precede declarations because ref wakeup widens ref formal parameters.
    design_ref_wake_ = !mod_.change_notifies().empty();
    for (uint32_t s = 0; s < mod_.signals().size() && !design_ref_wake_; ++s) {
        design_ref_wake_ = facts_.ref_arg[s] && (signal_has_waiters(Signal{ s }) || signal_dumped(Signal{ s }));
    }
    const size_t nf = mod_.function_count();
    signatures_.reserve(nf);
    for (uint32_t i = 0; i < nf; ++i) {
        const Function& f = mod_.function(static_cast<FunctionId>(i));
        signatures_.push_back(f.is_dpi ? Signature{} : calling_convention(mod_, f, design_ref_wake_));
    }
    fn_decls_.assign(nf, nullptr);
    plan_subroutines();
    for (uint32_t i = 0; i < nf; ++i) {
        env_         = subroutine_env(static_cast<FunctionId>(i));
        fn_decls_[i] = declare_function(static_cast<FunctionId>(i));
    }
    build_feedback();
    env_ = &root_env_;
    declare_class_identities();
    BodyEmitter(*this).make_vtable_entries();
    reserve_export_records();
    lower_subroutines();

    // TODO: continuous `assign` / sensitivity-less `always` runs only once (RHS sensitivity not yet inferred).
    std::vector<llvm::Function*> group_fns;
    std::map<std::tuple<uint32_t, uint32_t, std::vector<uint64_t>>, SharedBody> once;
    for (uint32_t g = 0; g < sched_state_.groups.size(); ++g) {
        const uint32_t ua = sched_state_.group_unit_anchor[g];
        env_                 = home_env(tree_.code_owner(ua));
        const bool candidate = config_.dedup && ua != SignalSlot::no_anchor &&
                               tree_[ua].decl.unit != InstanceScope::no_unit;
        if (!candidate) {
            group_fns.push_back(keep(lower_group(g)).fn);
            continue;
        }
        auto key = std::make_tuple(tree_[ua].decl.unit, sched_state_.group_unit_ordinal[g], group_key(g, ua));
        if (const auto it = once.find(key); it != once.end()) {
            SharedBody& rep = it->second;
            if (config_.verify_shared_code) {
                verify_shared_group(g, rep);
            }
            group_fns.push_back(keep(for_instance(rep, ua)).fn);
            continue;
        }
        SharedBody first = keep(lower_group(g));
        group_fns.push_back(first.fn);
        if (first.taint == nullptr) {
            once.emplace(std::move(key), std::move(first));
        } else if (tree_.unit_size(ua) >= 2) {
            ++unshared_[first.taint];
        }
    }
    env_ = &root_env_;
    if (!shape_sets_.empty()) {
        report_dedup_shapes(group_fns);
    }
    if (stat_on(config_.stats, Stat::UnitCode)) {
        report_unit_code(group_fns);
    }
    const std::vector<llvm::Function*> sched_fns = BodyEmitter(*this).emit_sched_entries(group_fns);
    // LRM 25.9. The virtual interface handle is the instance's context record address.
    for (const VifScope& v : mod_.vif_scopes) {
        if (const uint32_t a = tree_.of_scope(v.scope); a != InstanceTree::none) {
            ensure_ctx(a);
        }
    }
    // Must precede emit_main.
    BodyEmitter(*this).finalize_block_nba();
    BodyEmitter(*this).emit_main(sched_fns);
    // Must run after emit_main.
    emit_dpi_exports();
    finalize_feedback();
    apply_profile(root_env_.llmod, profile_);
    for (const std::unique_ptr<ModuleEnv>& env : unit_envs_) {
        apply_profile(env->llmod, profile_);
    }
    // `--tier-up` compiles copies of functions while the design runs, which refer to the globals of
    // the first compilation by name.
    std::vector<llvm::Module*> exported;
    if (config_.tier_up_after.has_value()) {
        for (const std::unique_ptr<ModuleEnv>& env : unit_envs_) {
            exported.push_back(&env->llmod);
        }
        exported.push_back(&root_env_.llmod);
    }
    for (llvm::Module* const m : exported) {
        const std::string suffix = "." + m->getModuleIdentifier();
        for (llvm::GlobalVariable& gv : m->globals()) {
            if (!gv.hasLocalLinkage() || (gv.isConstant() && gv.hasGlobalUnnamedAddr())) {
                continue;
            }
            gv.setName((gv.hasName() ? gv.getName().str() : std::string("g")) + suffix);
            gv.setLinkage(llvm::GlobalValue::ExternalLinkage);
            gv.setVisibility(llvm::GlobalValue::HiddenVisibility);
            gv.setDSOLocal(true);
        }
    }
    verify_envs_.clear();
    verify_modules_.clear();
    plan_stability();
}

// Every use of a cached GlobalVariable* or Function* operand must route through here.
llvm::Function* DesignEmitter::sym(llvm::Function* f) {
    if (recording_ != nullptr && instance_fns_.contains(f)) {
        taint("calls a function copy of its instance");
    }
    if (f->getParent() == &env_->llmod) {
        return f;
    }
    auto [it, inserted] = env_->decls.try_emplace(f, nullptr);
    if (inserted) {
        // Do not promote linkage when emitting into a scratch verification module.
        if (f->hasLocalLinkage() && !verifying_) {
            f->setLinkage(llvm::GlobalValue::ExternalLinkage);
        }
        auto* decl = llvm::Function::Create(f->getFunctionType(), llvm::GlobalValue::ExternalLinkage,
                                            f->getName(), env_->llmod);
        // Mark dso_local so JIT codegen uses direct addressing.
        decl->setDSOLocal(true);
        it->second = decl;
    }
    return llvm::cast<llvm::Function>(it->second);
}

llvm::GlobalVariable* DesignEmitter::sym(llvm::GlobalVariable* g) {
    if (recording_ != nullptr && g->getName().starts_with("clotho.inst.")) {
        taint("names a symbol of one instance");
    }
    if (g->getParent() == &env_->llmod) {
        return g;
    }
    auto [it, inserted] = env_->decls.try_emplace(g, nullptr);
    if (inserted) {
        if (g->hasLocalLinkage() && !verifying_) {
            g->setLinkage(llvm::GlobalValue::ExternalLinkage);
        }
        // Unit modules declare root globals unsized so declarations do not encode design-wide sizes.
        llvm::Type* type = g->getValueType();
        if (!env_->is_root) {
            if (g == state_global_) {
                type = llvm::ArrayType::get(b_.getInt8Ty(), 0);
            } else if (auto* arr = llvm::dyn_cast<llvm::ArrayType>(type)) {
                type = llvm::ArrayType::get(arr->getElementType(), 0);
            }
        }
        auto* decl = new llvm::GlobalVariable(env_->llmod, type, g->isConstant(),
                                              llvm::GlobalValue::ExternalLinkage, nullptr, g->getName());
        decl->setAlignment(declared_align(g));
        decl->setDSOLocal(true);
        it->second = decl;
    }
    return llvm::cast<llvm::GlobalVariable>(it->second);
}

llvm::Value* BodyEmitter::id_value(const Target& sig, IdFamily family, uint32_t id) {
    const SignalSlot& s = design_.slot_of(sig.rep());
    if (port_reachable(sig)) {
        const uint32_t elem = design_.port_of(s)->id[static_cast<uint32_t>(family)];
        if (elem != no_port_elem) {
            return b_.CreateLoad(b_.getInt32Ty(), port_elem_ptr(sig, elem));
        }
    }
    if (s.anchor != SignalSlot::no_anchor) {
        design_.taint("names a design-wide id of a signal of one instance");
    }
    return b_.getInt32(id);
}

uint32_t DesignEmitter::inertial_idx(Signal sig) const {
    const auto it = std::ranges::find(inertial_sigs_, sig);
    assert(it != inertial_sigs_.end() && "the net has a delayed driver");
    return static_cast<uint32_t>(it - inertial_sigs_.begin());
}

// LRM 15.5.5.1. Assigned on first use for declared events.
llvm::Value* BodyEmitter::trigger_id_value(const Target& sig, uint32_t edge) {
    if (mod_.signal(sig.rep()).is_event) {
        return b_.CreateCall(RUNTIME_FN(rt_event_trig_id), { event_obj_for(sig) });
    }
    return id_value(sig,
                    static_cast<IdFamily>(static_cast<uint32_t>(IdFamily::TrigPos) + edge),
                    static_cast<uint32_t>(design_.trigger_id(sig.rep(), edge)));
}

void DesignEmitter::taint(const char* why) {
    if (recording_ != nullptr && recording_->taint == nullptr) {
        recording_->taint = why;
    }
}

// Event and uniform bound ports are keyed by declaration alone so instances share code.
std::vector<uint64_t> DesignEmitter::code_key(uint32_t anchor) const {
    const Instance&       inst = tree_[anchor];
    std::vector<uint64_t> key;
    key.reserve(2 * inst.externs.size() + inst.decl.fn_externs.size());
    for (uint32_t k = 0; k < inst.externs.size(); ++k) {
        const SignalSlot& s = slot_of(inst.externs[k]);
        key.push_back(inst.extern_at.at(static_cast<uint32_t>(inst.externs[k])));
        nba_.add_staging(inst.externs[k], key);
        if (mod_.signal(inst.externs[k]).is_event) {
            continue;
        }
        if (uniform(inst.externs[k])) {
            // Bound ports share one layout, but for the waiter lists of handles, which only a
            // member that is waited on through one has.
            const PortLayout* const port = port_of(s);
            uint64_t                vif  = 0;
            for (uint32_t e = 0; port != nullptr && e < 3; ++e) {
                vif |= uint64_t{ port->vif[e] != no_port_elem } << e;
            }
            key.push_back(~uint64_t{ 1 });
            key.push_back(vif);
            continue;
        }
        key.push_back(s.anchor == SignalSlot::no_anchor ? ~uint64_t{ 0 } : records_->of(s.anchor));
        key.push_back(s.field);
    }
    for (const FunctionId e : inst.decl.fn_externs) {
        key.push_back(inst.fn_extern_at.at(static_cast<uint32_t>(e)));
    }
    return key;
}

std::vector<llvm::Function*> DesignEmitter::log_functions(const LoweredBody& body) {
    std::vector<llvm::Function*> fns;
    for (const LogCommit& log : body.logged) {
        fns.push_back(log.fn);
        if (log.wake != nullptr) {
            fns.push_back(log.wake);
        }
    }
    return fns;
}

DesignEmitter::SharedBody DesignEmitter::keep(LoweredBody body) {
    const auto block_lo = static_cast<uint32_t>(block_commits_.size());
    std::ranges::move(body.blocks, std::back_inserter(block_commits_));
    const auto block_hi = static_cast<uint32_t>(block_commits_.size());
    if (body.anchor != SignalSlot::no_anchor) {
        if (block_hi != block_lo) {
            ctx_blk_fills_.emplace_back(body.anchor, body.first_block_field, block_lo);
        }
        const auto use = [](std::vector<uint8_t>& used, const std::vector<uint8_t>& by_body) {
            used.resize(std::max(used.size(), by_body.size()), 0);
            for (size_t k = 0; k < by_body.size(); ++k) {
                used[k] |= by_body[k];
            }
        };
        use(used_imports_[body.anchor].signals, body.binds);
        use(used_imports_[body.anchor].functions, body.fbinds);
    }
    std::vector<llvm::Function*> logged = log_functions(body);
    return SharedBody{ .fn                = body.fn,
                       .anchor            = body.anchor,
                       .taint             = body.taint,
                       .block_lo          = block_lo,
                       .block_hi          = block_hi,
                       .first_block_field = body.first_block_field,
                       .binds             = std::move(body.binds),
                       .fbinds            = std::move(body.fbinds),
                       .logged            = std::move(logged),
                       .text              = {} };
}

Emitter::LoweredBody DesignEmitter::for_instance(const SharedBody& rep, uint32_t anchor) const {
    const auto map = [&](Signal sig) {
        const SignalSlot& s = slots_[static_cast<uint32_t>(sig)];
        if (s.anchor == rep.anchor) {
            return anchor_signals_[anchor][s.field];
        }
        if (s.anchor != SignalSlot::no_anchor) {
            const auto at = tree_[rep.anchor].extern_at.find(static_cast<uint32_t>(sig));
            assert(at != tree_[rep.anchor].extern_at.end() && "a signal of another instance is staged through a binding");
            return tree_[anchor].externs[at->second];
        }
        return sig;
    };
    LoweredBody body;
    body.fn                = rep.fn;
    body.anchor            = anchor;
    body.first_block_field = rep.first_block_field;
    body.binds             = rep.binds;
    body.fbinds            = rep.fbinds;
    body.blocks.reserve(rep.block_hi - rep.block_lo);
    for (uint32_t b = rep.block_lo; b < rep.block_hi; ++b) {
        BlockCommit bc;
        bc.fn     = block_commits_[b].fn;
        bc.anchor = anchor;
        for (const BlockSig& bs : block_commits_[b].sigs) {
            NbaHold hold;
            if (bs.hold.force != NbaHold::no_hold) {
                hold.force = map(bs.hold.force);
            }
            if (bs.hold.assign != NbaHold::no_hold) {
                hold.assign = map(bs.hold.assign);
            }
            bc.sigs.push_back({ map(bs.sig), bs.leaves, hold });
        }
        body.blocks.push_back(std::move(bc));
    }
    return body;
}

ModuleEnv* DesignEmitter::home_env(const InstanceTree::CodeOwner& owner) {
    if (!config_.split || (owner.instance == InstanceTree::none && owner.unit == InstanceScope::no_unit)) {
        return &root_env_;
    }
    return &unit_env(owner);
}

std::string DesignEmitter::unit_name(uint32_t anchor) const {
    std::string name = state_ty(anchor)->getName().str();
    if (name.ends_with(".state")) {
        name.resize(name.size() - 6);
    }
    return name;
}

ModuleEnv& DesignEmitter::unit_env(const InstanceTree::CodeOwner& owner) {
    const bool has_unit = owner.unit != InstanceScope::no_unit;
    auto [it, inserted] = unit_env_of_.try_emplace(
      std::pair{ owner.unit, has_unit ? StateLayout::none : layout_->region_of(owner.instance) }, nullptr);
    if (inserted) {
        const std::string name = has_unit ? tree_.code_symbol(owner) : unit_name(owner.instance);
        auto m = std::make_unique<llvm::Module>(name, ctx_);
        m->setTargetTriple(root_env_.llmod.getTargetTriple());
        m->setDataLayout(root_env_.llmod.getDataLayout());
        unit_envs_.push_back(std::make_unique<ModuleEnv>(*m));
        unit_modules_.push_back(std::move(m));
        it->second = unit_envs_.back().get();
    }
    return *it->second;
}

static_assert(max_integer_bits == static_cast<uint32_t>(llvm::IntegerType::MAX_INT_BITS),
              "ir::max_integer_bits is LLVM's IntegerType::MAX_INT_BITS");

llvm::IntegerType* Emitter::int_ty(uint32_t width) const {
    return llvm::IntegerType::get(ctx_, width == 0 ? 1 : width);
}

llvm::ConstantInt* Emitter::zero(uint32_t width) const {
    return llvm::ConstantInt::get(int_ty(width), 0);
}

llvm::ConstantInt* Emitter::ones(uint32_t width) const {
    return llvm::ConstantInt::get(ctx_, llvm::APInt::getAllOnes(width == 0 ? 1 : width));
}

llvm::ConstantInt* Emitter::x_mm(uint32_t width) const {
    return llvm::ConstantInt::get(ctx_, llvm::APInt::getHighBitsSet(2 * width, width));
}

llvm::ConstantInt* Emitter::init_z_plane(const SignalSlot& s) const {
    if (s.init_z) {
        return ones(s.width);
    }
    if (!s.undriven_mask.empty()) {
        return llvm::ConstantInt::get(ctx_, llvm::APInt(s.width, s.undriven_mask));
    }
    return zero(s.width);
}

llvm::Value* BodyEmitter::cast(llvm::Value* v, uint32_t to, bool sign) {
    const auto from = llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth();
    if (from == to) {
        return v;
    }
    if (from > to) {
        return b_.CreateTrunc(v, int_ty(to));
    }
    return sign ? b_.CreateSExt(v, int_ty(to)) : b_.CreateZExt(v, int_ty(to));
}

bool Emitter::is_string_type(Ref type) const {
    return types::is_string_leaf_array(mod_.pool, type);
}

Ref Emitter::leaf_type(Ref type) const {
    return types::leaf_type(mod_.pool, type);
}

uint32_t Emitter::array_leaf_count(Ref type) const {
    return types::array_leaf_count(mod_.pool, type);
}

bool Emitter::contains_struct(Ref type) const {
    return types::contains_struct(mod_.pool, type);
}

bool Emitter::is_agg_abi(Ref type) const {
    return types::is_agg_abi(mod_.pool, type);
}

// Flat string arrays keep the dedicated string-array path.
bool Emitter::needs_agg_storage(Ref type) const {
    return types::needs_agg_storage(mod_.pool, type);
}

bool Emitter::has_heap_leaf(Ref type) const {
    return types::has_heap_leaf(mod_.pool, type);
}

uint32_t Emitter::array_dim(const Type& t) const {
    return types::array_dim(t);
}

uint32_t Emitter::width_of(Ref type) const {
    const uint32_t w = mod_.pool.layout(type).width;
    return w == 0 ? 1 : w;
}

llvm::Function* BodyEmitter::coro_intr(llvm::Intrinsic::ID id, llvm::ArrayRef<llvm::Type*> tys) {
    return llvm::Intrinsic::getOrInsertDeclaration(&env_->llmod, id, tys);
}

// The one maker of stack slots. The slot is in the entry block, so every run of the code
// that uses it reuses it. The only raw llvm::IRBuilder, because LlvmBuilder cannot allocate.
llvm::AllocaInst* BodyEmitter::entry_alloca(llvm::Type* ty, const llvm::Twine& name) {
    auto*             fn = b_.GetInsertBlock()->getParent();
    auto&             eb = fn->getEntryBlock();
    llvm::IRBuilder<> ab(&eb, eb.getFirstInsertionPt());
    auto* slot = ab.CreateAlloca(ty, nullptr, name);
    align_storage(slot);
    return slot;
}

llvm::AllocaInst* BodyEmitter::shared_alloca(llvm::ArrayType* ty, llvm::StringRef name) {
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* slot = llvm::cast_or_null<llvm::AllocaInst>(fn->getValueSymbolTable()->lookup(name));
    if (slot == nullptr) {
        return entry_alloca(ty, name);
    }
    if (llvm::cast<llvm::ArrayType>(slot->getAllocatedType())->getNumElements() < ty->getNumElements()) {
        slot->setAllocatedType(ty);
    }
    return slot;
}

SourceText BodyEmitter::loc_text(Index i) const {
    // Code of no body (a DPI export's arguments) comes from no instruction.
    if (!resolve_ || ir_ == nullptr) {
        return SourceText{ .where = "<unknown>" };
    }
    return resolve_(SourceSpan{ ir_->loc(i), ir_->end(i) });
}

void BodyEmitter::store_field(llvm::StructType* sty, llvm::Value* elt, unsigned idx, llvm::Value* v) {
    b_.CreateStore(v, b_.CreateStructGEP(sty, elt, idx));
}

void report_backend_error(const BackendError& e, const LocResolver& resolve) {
    SourceText at;
    if (e.span.valid() && resolve) {
        at = resolve(e.span);
        llvm::errs() << at.where << ": ";
    }
    llvm::errs() << "error: " << e.message << " [" << e.code.str() << "]\n";
    // Preserve leading tabs so the caret aligns regardless of tab width.
    if (!at.line.empty() && at.column >= 1 && at.column <= at.line.size() + 1) {
        std::string pad;
        for (uint32_t i = 0; i + 1 < at.column; ++i) {
            pad += at.line[i] == '\t' ? '\t' : ' ';
        }
        const uint32_t width = at.end_column > at.column ? at.end_column - at.column : 1;
        llvm::errs() << at.line << '\n' << pad << '^' << std::string(width - 1, '~') << '\n';
    }
}

SourceSpan DesignEmitter::current_span() const {
    return lowering_body_ != nullptr ? lowering_body_->current_span() : SourceSpan{};
}

void Emitter::internal_error(std::string msg, SourceSpan span) const {
    const SourceSpan where = span.valid() ? span : current_span();
    report_backend_error(BackendError{ ErrorReason::Internal, internal_error_code, std::move(msg), where }, resolve_);
    std::abort();
}

uint32_t Emitter::bits_of(llvm::Value* v) {
    return llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth();
}

uint32_t Emitter::width_of(Plane a, bool four) {
    return four ? bits_of(a.mm) / 2 : bits_of(a.mm);
}

llvm::Value* BodyEmitter::must_of(Plane a, bool four) {
    if (a.mm == nullptr) {
        internal_error("internal: integer plane of a real value");
    }
    return four ? b_.CreateTrunc(a.mm, int_ty(width_of(a, four))) : a.mm;
}

llvm::Value* BodyEmitter::must_of(Index i) {
    return must_of(value_of(i), type_of(i).four_state);
}

llvm::Value* BodyEmitter::may_of(Plane a, bool four) {
    if (!four) {
        return a.mm;
    }
    const uint32_t w = width_of(a, four);
    return b_.CreateTrunc(b_.CreateLShr(a.mm, w), int_ty(w));
}

llvm::Value* Emitter::z_of(Plane a, bool four) {
    return four ? a.z : zero(width_of(a, four));
}

Plane BodyEmitter::known_plane(llvm::Value* v, bool four_state) {
    return four_state ? packed(v, v, zero(v->getType()->getIntegerBitWidth())) : two_val(v);
}

Plane Emitter::two_val(llvm::Value* v) {
    return Plane{ .mm = v };
}

Plane BodyEmitter::to_four(Plane a, bool four) {
    if (four) {
        return a;
    }
    const uint32_t w = bits_of(a.mm);
    return packed(a.mm, a.mm, zero(w));
}

Plane BodyEmitter::packed(llvm::Value* must, llvm::Value* may, llvm::Value* z) {
    const uint32_t w    = bits_of(must);
    auto*          wide = int_ty(2 * w);
    llvm::Value*   mm   = b_.CreateOr(b_.CreateZExt(must, wide), b_.CreateShl(b_.CreateZExt(may, wide), w));
    return { mm, z };
}

llvm::Value* BodyEmitter::any_unknown(Plane a, bool four) {
    if (!four) {
        return b_.getFalse();
    }
    llvm::Value* u = b_.CreateXor(must_of(a, four), may_of(a, four));
    return b_.CreateICmpNE(u, llvm::ConstantInt::get(u->getType(), 0));
}

llvm::Value* BodyEmitter::any_unknown(Index i) {
    return any_unknown(value_of(i), type_of(i).four_state);
}

Plane BodyEmitter::bit_plane(llvm::Value* must_i1, llvm::Value* may_i1) {
    return packed(must_i1, may_i1, zero(1));
}

Plane BodyEmitter::cast_plane(Plane a, bool four, uint32_t to, bool sign) {
    if (width_of(a, four) == to) {
        return a;
    }
    if (!four) {
        return two_val(cast(a.mm, to, sign));
    }
    return packed(cast(must_of(a, four), to, sign), cast(may_of(a, four), to, sign), cast(a.z, to, sign));
}

// LRM 6.3.1. ToTwo drops x/z to 0 (the must plane).
Plane BodyEmitter::lower_conversion(Inst::Tag tag, Plane a, ValueType from, ValueType to) {
    switch (tag) {
        case Inst::Tag::ZExt:
        case Inst::Tag::Trunc:
            return cast_plane(a, from.four_state, to.width, false);
        case Inst::Tag::SExt:
            return cast_plane(a, from.four_state, to.width, true);
        case Inst::Tag::ToFour:
            return to_four(a, from.four_state);
        default: // ToTwo
            return from.four_state ? two_val(must_of(a, true)) : a;
    }
}

// Compute each operand's X mask separately before OR-ing.
llvm::Value* BodyEmitter::xz_mask(Plane a, Plane b, uint32_t w) {
    llvm::Value* xa = b_.CreateXor(a.mm, b_.CreateLShr(a.mm, w));
    llvm::Value* xb = b_.CreateXor(b.mm, b_.CreateLShr(b.mm, w));
    return b_.CreateTrunc(b_.CreateOr(xa, xb), int_ty(w));
}

} // namespace clotho::ir::backend
