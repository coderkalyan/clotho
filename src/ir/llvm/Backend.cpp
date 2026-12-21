
#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

std::vector<std::unique_ptr<llvm::Module>> Backend::take_unit_modules() {
    return std::move(unit_modules_);
}

void Backend::run() {
    // Must precede build_state_types.
    facts_ = analyze(mod_, AnalyzeOptions{ .value_bits = config_.xz_audit });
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
    build_state_types();
    build_rng_global();  // before any body: every call site passes an RNG pointer
    build_wheel_global(); // before any body: a function reads the clock from it
    build_rng_fns();         // before compute_fusion_groups: gates thunk eligibility
    build_sched_flags();     // before compute_fusion_groups: a group is a list of def-local process ordinals
    compute_subscription_order();
    compute_fusion_groups(); // before build_wait_queues: bucket capacities count schedule-group subscriptions
    // No stage before this names a state global.
    classify_local_nets();
    relayout_local_nets();
    emit_state_global(); // before any body: storage_ptr resolves through the anchors
    if (stat_on(config_.stats, Stat::Dedup)) {
        report_dedup_stat();
    }
    if (stat_on(config_.stats, Stat::CombFuse)) {
        report_comb_fuse_stat();
    }
    may_finish_ = queries_.compute_may_finish(); // before any body: lower_call reads it
    // LRM 16.4.2. Standalone runtime-ramped bodies publish null so they never inherit a stale generation.
    if (std::any_of(facts_.fn_gen.begin(), facts_.fn_gen.end(), [](uint8_t v) { return v != 0; }) ||
        std::any_of(facts_.processes.begin(), facts_.processes.end(),
                    [](const auto& p) { return p.gen_counter; })) {
        gen_global();
        gen_root_.assign(mod_.function_count(), 0);
        const auto note_roots = [&](const Ir& ir) {
            for (uint32_t k = 0; k < ir.inst_count(); ++k) {
                const Index     idx = static_cast<Index>(k);
                const Inst::Tag t   = ir.tag(idx);
                if (t == Inst::Tag::StrobePend || t == Inst::Tag::ReactivePend || t == Inst::Tag::MonitorSet) {
                    gen_root_[static_cast<uint32_t>(ir.extra_data<StrobePendInfo>(ir.payload(idx).extra).func)] = 1;
                }
            }
        };
        for (const Process& p : mod_.processes()) {
            note_roots(p.ir);
        }
        for (uint32_t f = 0; f < mod_.function_count(); ++f) {
            note_roots(mod_.function(static_cast<FunctionId>(f)).ir);
        }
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
    design_uses_process_ = facts_.uses.process || (queries_.has_program_initial() && queries_.design_forks());
    design_uses_suspend_ = facts_.uses.process_suspend;
    design_uses_status_  = facts_.uses.process_status;
    // LRM 4.4.2.5, 4.4.2.7, 24.3.
    design_uses_reactive_ = facts_.uses.reactive || queries_.has_observed() || queries_.has_program() || queries_.has_renba();
    // LRM 24.3.1.
    design_uses_reactive_cont_ = queries_.has_reactive_continuous();
    if (design_uses_reactive_) {
        // Must precede declare_function because build_shared_home_fns affects task signatures.
        queries_.build_reactive_fns();
        reject_unsupported_reactive_code(); // after build_reactive_fns: walks its classification
        queries_.build_program_fns();
        queries_.build_shared_home_fns(); // after both: intersects their two closures
        build_program_instances();
        build_program_exit_owners(); // after build_program_instances: seeds from its partition
        ensure_reactive_queue();
        if (design_uses_reactive_cont_) {
            ensure_reactive_cont_queue();
        }
        if (queries_.reactive_has_delay()) {
            ensure_re_inactive_queue();
        }
    }
    build_vcd_index();       // before build_nba_state: fills vcd_index_ / design_uses_vcd_
    build_wait_queues();
    build_dpi_scopes();          // the anchors are built; the records below hold the scope indices
    build_instance_ctx_layout(); // after build_wait_queues (ctx sizes need wait slots) and build_sched_flags
    build_nba_state();

    // Must precede declarations because ref wakeup widens ref formal parameters.
    design_ref_wake_ = !mod_.change_notifies().empty();
    for (uint32_t s = 0; s < mod_.signals().size() && !design_ref_wake_; ++s) {
        design_ref_wake_ = facts_.ref_arg[s] && (signal_has_waiters(Signal{ s }) || signal_dumped(Signal{ s }));
    }
    const size_t nf = mod_.function_count();
    fn_decls_.assign(nf, nullptr);
    plan_subroutines();
    for (uint32_t i = 0; i < nf; ++i) {
        env_         = subroutine_env(static_cast<FunctionId>(i));
        fn_decls_[i] = declare_function(static_cast<FunctionId>(i));
    }
    plan_feedback();
    env_ = root_env_.get();
    make_vtable_entries();
    reserve_export_records();
    lower_subroutines();

    // TODO: continuous `assign` / sensitivity-less `always` runs only once (RHS sensitivity not yet inferred).
    std::vector<llvm::Function*> group_fns;
    std::map<std::tuple<uint32_t, uint32_t, std::vector<uint64_t>>, SharedGroup> once;
    for (uint32_t g = 0; g < sched_state_.groups.size(); ++g) {
        const uint32_t ua = sched_state_.group_unit_anchor[g];
        env_ = home_env(ua);
        const bool candidate = config_.dedup && ua != SignalSlot::no_anchor &&
                               anchors_[ua].unit != InstanceScope::no_unit;
        if (!candidate) {
            group_fns.push_back(lower_group(sched_state_.groups[g]));
            continue;
        }
        auto key = std::make_tuple(anchors_[ua].unit, sched_state_.group_unit_ordinal[g], group_key(g, ua));
        if (const auto it = once.find(key); it != once.end()) {
            SharedGroup& rep = it->second;
            if (config_.verify_shared_code) {
                verify_shared_group(g, rep);
            }
            group_fns.push_back(rep.fn);
            shared_instances_.emplace_back(ua, sched_state_.group_unit_anchor[rep.g]);
            const auto base = static_cast<uint32_t>(block_commits_.size());
            for (BlockCommit& bc : shared_blocks(rep, ua)) {
                block_commits_.push_back(std::move(bc));
            }
            for (auto& fill : shared_fills(rep, ua, base)) {
                ctx_blk_fills_.push_back(std::move(fill));
            }
            continue;
        }
        const auto block_lo = static_cast<uint32_t>(block_commits_.size());
        const auto fill_lo  = ctx_blk_fills_.size();
        share_active_       = true;
        taint_why_          = nullptr;
        llvm::Function* fn  = lower_group(sched_state_.groups[g]);
        share_active_       = false;
        group_fns.push_back(fn);
        if (taint_why_ == nullptr) {
            once.emplace(std::move(key), SharedGroup{ g, fn, block_lo, static_cast<uint32_t>(block_commits_.size()),
                                                      fill_lo, ctx_blk_fills_.size(), {} });
        } else if (unit_instances_.at(anchors_[ua].unit) >= 2) {
            ++unshared_[taint_why_];
        }
    }
    for (const auto& [ua, ra] : shared_instances_) {
        Anchor& a = anchors_[ua];
        a.bind_used.resize(a.externs.size(), 0);
        for (size_t k = 0; k < anchors_[ra].bind_used.size(); ++k) {
            a.bind_used[k] |= anchors_[ra].bind_used[k];
        }
        a.fbind_used.resize(a.fn_externs.size(), 0);
        for (size_t k = 0; k < anchors_[ra].fbind_used.size(); ++k) {
            a.fbind_used[k] |= anchors_[ra].fbind_used[k];
        }
    }
    env_ = root_env_.get();
    if (!shape_sets_.empty()) {
        report_dedup_shapes(group_fns);
    }
    if (stat_on(config_.stats, Stat::UnitCode)) {
        report_unit_code(group_fns);
    }
    const std::vector<llvm::Function*> sched_fns = emit_sched_entries(group_fns);
    // LRM 25.9. The virtual interface handle is the instance's context record address.
    for (const uint32_t sc : mod_.vif_scopes) {
        if (sc < anchor_of_scope_.size() && anchor_of_scope_[sc] != SignalSlot::no_anchor) {
            ensure_ctx(anchors_[anchor_of_scope_[sc]]);
        }
    }
    // Must precede emit_main.
    finalize_block_nba();
    emit_main(sched_fns);
    // Must run after emit_main.
    emit_dpi_exports();
    finalize_feedback();
    apply_profile(root_env_->llmod, profile_);
    for (const std::unique_ptr<ModuleEnv>& env : unit_envs_) {
        apply_profile(env->llmod, profile_);
    }
    // Address-significant globals in unit modules must not be local so copies relink cleanly.
    std::vector<llvm::Module*> exported;
    for (const std::unique_ptr<ModuleEnv>& env : unit_envs_) {
        exported.push_back(&env->llmod);
    }
    if (config_.tier_up_after.has_value()) {
        exported.push_back(&root_env_->llmod);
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
llvm::Function* Backend::sym(llvm::Function* f) {
    if (share_active_ && instance_fns_.contains(f)) {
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

llvm::GlobalVariable* Backend::sym(llvm::GlobalVariable* g) {
    if (share_active_ && g->getName().starts_with("clotho.inst.")) {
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
        decl->setAlignment(g->getAlign());
        decl->setDSOLocal(true);
        it->second = decl;
    }
    return llvm::cast<llvm::GlobalVariable>(it->second);
}

llvm::Value* Backend::id_value(Signal sig, IdFamily family, uint32_t id) {
    const SignalSlot& s = slot_of(sig);
    if (port_reachable(s)) {
        const uint32_t elem = port_of(s)->id[static_cast<uint32_t>(family)];
        if (elem != no_port_elem) {
            return b_.CreateLoad(b_.getInt32Ty(), port_elem_ptr(s, elem));
        }
    }
    if (s.anchor != SignalSlot::no_anchor) {
        taint("names a design-wide id of a signal of one instance");
    }
    return b_.getInt32(id);
}

llvm::Value* Backend::arr_id_value(Signal sig) {
    return id_value(sig, IdFamily::Arr, arr_idx(sig));
}

llvm::Value* Backend::agg_id_value(Signal sig) {
    return id_value(sig, IdFamily::Agg, agg_buf_idx(sig));
}

llvm::Value* Backend::handle_id_value(Signal sig) {
    return id_value(sig, IdFamily::Handle, handle_buf_idx(sig));
}

llvm::Value* Backend::str_id_value(Signal sig) {
    return id_value(sig, IdFamily::Str, str_buf_idx(sig));
}

llvm::Value* Backend::intra_id_value(Signal sig) {
    return id_value(sig, IdFamily::Intra, intra_idx(sig));
}

// LRM 15.5.5.1. Assigned on first use for declared events.
llvm::Value* Backend::trigger_id_value(Signal sig, uint32_t edge) {
    if (mod_.signal(sig).is_event) {
        return b_.CreateCall(RUNTIME_FN(rt_event_trig_id), { event_obj_for(sig) });
    }
    return id_value(sig, static_cast<IdFamily>(static_cast<uint32_t>(IdFamily::TrigPos) + edge),
                    static_cast<uint32_t>(trigger_id(sig, edge)));
}

void Backend::taint(const char* why) {
    if (share_active_ && taint_why_ == nullptr) {
        taint_why_ = why;
    }
}

// Event and uniform bound ports are keyed by declaration alone so instances share code.
std::vector<uint64_t> Backend::code_key(uint32_t anchor) const {
    const Anchor&         a = anchors_[anchor];
    std::vector<uint64_t> key;
    key.reserve(2 * a.externs.size() + a.fn_externs.size());
    for (uint32_t k = 0; k < a.externs.size(); ++k) {
        const SignalSlot& s = slot_of(a.externs[k]);
        key.push_back(a.bind_of.at(static_cast<uint32_t>(a.externs[k])));
        if (mod_.signal(a.externs[k]).is_event) {
            continue;
        }
        if (uniform(a.externs[k])) {
            key.push_back(~uint64_t{ 1 });
            continue;
        }
        key.push_back(s.anchor == SignalSlot::no_anchor
                        ? ~uint64_t{ 0 }
                        : reinterpret_cast<uintptr_t>(anchors_[s.anchor].ctx_ty));
        key.push_back(s.path.empty() ? ~uint64_t{ 0 } : s.path.back());
    }
    for (const FunctionId e : a.fn_externs) {
        key.push_back(a.fn_bind_of.at(static_cast<uint32_t>(e)));
    }
    return key;
}

std::vector<Backend::BlockCommit> Backend::shared_blocks(const SharedGroup& rep, uint32_t anchor) const {
    return shared_blocks_of(sched_state_.group_unit_anchor[rep.g], rep.block_lo, rep.block_hi, anchor);
}

std::vector<Backend::BlockCommit> Backend::shared_blocks_of(uint32_t rep_anchor, uint32_t block_lo, uint32_t block_hi,
                                                            uint32_t anchor) const {
    const auto map = [&](Signal sig) {
        const SignalSlot& s = slots_[static_cast<uint32_t>(sig)];
        if (s.anchor == rep_anchor) {
            return anchor_signals_[anchor][s.path.back()];
        }
        if (s.anchor != SignalSlot::no_anchor) {
            const auto at = anchors_[rep_anchor].bind_of.find(static_cast<uint32_t>(sig));
            assert(at != anchors_[rep_anchor].bind_of.end() && "a signal of another instance is staged through a binding");
            return anchors_[anchor].externs[at->second];
        }
        return sig;
    };
    std::vector<BlockCommit> blocks;
    blocks.reserve(block_hi - block_lo);
    for (uint32_t b = block_lo; b < block_hi; ++b) {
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
            bc.sigs.push_back({ map(bs.sig), bs.mask, bs.dynamic, hold });
        }
        blocks.push_back(std::move(bc));
    }
    return blocks;
}

std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> Backend::shared_fills(const SharedGroup& rep, uint32_t anchor,
                                                                            uint32_t base) const {
    return shared_fills_of(rep.block_lo, rep.fill_lo, rep.fill_hi, anchor, base);
}

std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> Backend::shared_fills_of(uint32_t block_lo, size_t fill_lo,
                                                                               size_t fill_hi, uint32_t anchor,
                                                                               uint32_t base) const {
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> fills;
    fills.reserve(fill_hi - fill_lo);
    for (size_t f = fill_lo; f < fill_hi; ++f) {
        const auto& fill = ctx_blk_fills_[f];
        fills.emplace_back(anchor, std::get<1>(fill), base + (std::get<2>(fill) - block_lo));
    }
    return fills;
}

void Backend::adopt_shared_blocks(const SharedSubroutine& rep, uint32_t anchor) {
    const auto base = static_cast<uint32_t>(block_commits_.size());
    for (BlockCommit& bc : shared_blocks_of(subroutine_home_[rep.f].anchor, rep.block_lo, rep.block_hi, anchor)) {
        block_commits_.push_back(std::move(bc));
    }
    for (auto& fill : shared_fills_of(rep.block_lo, rep.fill_lo, rep.fill_hi, anchor, base)) {
        ctx_blk_fills_.push_back(std::move(fill));
    }
}

void Backend::note_blocks(SharedSubroutine& s, uint32_t block_lo, size_t fill_lo) const {
    s.block_lo = block_lo;
    s.block_hi = static_cast<uint32_t>(block_commits_.size());
    s.fill_lo  = fill_lo;
    s.fill_hi  = ctx_blk_fills_.size();
}

ModuleEnv* Backend::home_env(uint32_t a) {
    return config_.split && a != SignalSlot::no_anchor ? &unit_env(anchors_[a]) : root_env_.get();
}

ModuleEnv& Backend::unit_env(const Anchor& a) {
    auto [it, inserted] = unit_env_of_.try_emplace(
      a.unit != InstanceScope::no_unit ? std::pair{ a.unit, static_cast<llvm::StructType*>(nullptr) }
                                       : std::pair{ InstanceScope::no_unit, a.ty },
      nullptr);
    if (inserted) {
        std::string name = a.unit_key;
        if (name.empty()) {
            name = a.ty->getName().str();
            if (name.ends_with(".state")) {
                name.resize(name.size() - 6);
            }
        }
        auto m = std::make_unique<llvm::Module>(name, ctx_);
        m->setTargetTriple(root_env_->llmod.getTargetTriple());
        m->setDataLayout(root_env_->llmod.getDataLayout());
        unit_envs_.push_back(std::make_unique<ModuleEnv>(*m));
        unit_modules_.push_back(std::move(m));
        it->second = unit_envs_.back().get();
    }
    return *it->second;
}

std::string Backend::unit_symbol(const Anchor& a) const {
    return a.unit_key.empty() ? "clotho.inst." + a.name : a.unit_key;
}

static_assert(max_integer_bits == static_cast<uint32_t>(llvm::IntegerType::MAX_INT_BITS),
              "ir::max_integer_bits is LLVM's IntegerType::MAX_INT_BITS");

llvm::IntegerType* Backend::int_ty(uint32_t width) const {
    return llvm::IntegerType::get(ctx_, width == 0 ? 1 : width);
}

llvm::ConstantInt* Backend::zero(uint32_t width) const {
    return llvm::ConstantInt::get(int_ty(width), 0);
}

llvm::ConstantInt* Backend::ones(uint32_t width) const {
    return llvm::ConstantInt::get(ctx_, llvm::APInt::getAllOnes(width == 0 ? 1 : width));
}

llvm::ConstantInt* Backend::x_mm(uint32_t width) const {
    return llvm::ConstantInt::get(ctx_, llvm::APInt::getHighBitsSet(2 * width, width));
}

llvm::ConstantInt* Backend::init_z_plane(const SignalSlot& s) const {
    if (s.init_z) {
        return ones(s.width);
    }
    if (!s.undriven_mask.empty()) {
        return llvm::ConstantInt::get(ctx_, llvm::APInt(s.width, s.undriven_mask));
    }
    return zero(s.width);
}

llvm::Value* Backend::cast(llvm::Value* v, uint32_t to, bool sign) {
    const auto from = llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth();
    if (from == to) {
        return v;
    }
    if (from > to) {
        return b_.CreateTrunc(v, int_ty(to));
    }
    return sign ? b_.CreateSExt(v, int_ty(to)) : b_.CreateZExt(v, int_ty(to));
}

bool Backend::is_string_type(Ref type) const {
    return types::is_string_leaf_array(mod_.pool, type);
}

Ref Backend::leaf_type(Ref type) const {
    return types::leaf_type(mod_.pool, type);
}

uint32_t Backend::array_leaf_count(Ref type) const {
    return types::array_leaf_count(mod_.pool, type);
}

bool Backend::contains_struct(Ref type) const {
    return types::contains_struct(mod_.pool, type);
}

// Canonical storage is never may-z-narrowed.
bool Backend::is_agg_abi(Ref type) const {
    return types::is_agg_abi(mod_.pool, type);
}

// Flat string arrays keep the dedicated string-array path.
bool Backend::needs_agg_storage(Ref type) const {
    return types::needs_agg_storage(mod_.pool, type);
}

bool Backend::has_heap_leaf(Ref type) const {
    return types::has_heap_leaf(mod_.pool, type);
}

uint32_t Backend::array_dim(const Type& t) const {
    return types::array_dim(t);
}

uint32_t Backend::width_of(Ref type) const {
    const uint32_t w = mod_.pool.layout(type).width;
    return w == 0 ? 1 : w;
}

llvm::Function* Backend::coro_intr(llvm::Intrinsic::ID id, llvm::ArrayRef<llvm::Type*> tys) {
    return llvm::Intrinsic::getOrInsertDeclaration(&env_->llmod, id, tys);
}

// Hoist to the entry block so loop scratch allocas do not grow the stack.
llvm::AllocaInst* Backend::entry_alloca(llvm::Type* ty, const llvm::Twine& name) {
    auto*             fn = b_.GetInsertBlock()->getParent();
    auto&             eb = fn->getEntryBlock();
    llvm::IRBuilder<> ab(&eb, eb.getFirstInsertionPt());
    return ab.CreateAlloca(ty, nullptr, name);
}

SourceText Backend::loc_text(Index i) const {
    if (!resolve_) {
        return SourceText{ .where = "<unknown>" };
    }
    return resolve_(SourceSpan{ ir_->loc(i), ir_->end(i) });
}

void Backend::store_field(llvm::StructType* sty, llvm::Value* elt, unsigned idx, llvm::Value* v) {
    b_.CreateStore(v, b_.CreateStructGEP(sty, elt, idx));
}

uint32_t Backend::bits_of(llvm::Value* v) {
    return llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth();
}

uint32_t Backend::width_of(Plane a, bool four) {
    return four ? bits_of(a.mm) / 2 : bits_of(a.mm);
}

llvm::Value* Backend::must_of(Plane a, bool four) {
    if (a.mm == nullptr) {
        throw BackendError{ "internal: integer plane of a real value" };
    }
    return four ? b_.CreateTrunc(a.mm, int_ty(width_of(a, four))) : a.mm;
}

llvm::Value* Backend::must_of(Index i) {
    return must_of(value_of(i), type_of(i).four_state);
}

llvm::Value* Backend::may_of(Plane a, bool four) {
    if (!four) {
        return a.mm;
    }
    const uint32_t w = width_of(a, four);
    return b_.CreateTrunc(b_.CreateLShr(a.mm, w), int_ty(w));
}

llvm::Value* Backend::z_of(Plane a, bool four) {
    return four ? a.z : zero(width_of(a, four));
}

Plane Backend::known_plane(llvm::Value* v, bool four_state) {
    return four_state ? packed(v, v, zero(v->getType()->getIntegerBitWidth())) : two_val(v);
}

Plane Backend::two_val(llvm::Value* v) {
    return Plane{ .mm = v };
}

Plane Backend::to_four(Plane a, bool four) {
    if (four) {
        return a;
    }
    const uint32_t w = bits_of(a.mm);
    return packed(a.mm, a.mm, zero(w));
}

Plane Backend::packed(llvm::Value* must, llvm::Value* may, llvm::Value* z) {
    const uint32_t w    = bits_of(must);
    auto*          wide = int_ty(2 * w);
    llvm::Value*   mm   = b_.CreateOr(b_.CreateZExt(must, wide), b_.CreateShl(b_.CreateZExt(may, wide), w));
    return { mm, z };
}

llvm::Value* Backend::any_unknown(Plane a, bool four) {
    if (!four) {
        return b_.getFalse();
    }
    llvm::Value* u = b_.CreateXor(must_of(a, four), may_of(a, four));
    return b_.CreateICmpNE(u, llvm::ConstantInt::get(u->getType(), 0));
}

llvm::Value* Backend::any_unknown(Index i) {
    return any_unknown(value_of(i), type_of(i).four_state);
}

Plane Backend::bit_plane(llvm::Value* must_i1, llvm::Value* may_i1) {
    return packed(must_i1, may_i1, zero(1));
}

Plane Backend::cast_plane(Plane a, bool four, uint32_t to, bool sign) {
    if (width_of(a, four) == to) {
        return a;
    }
    if (!four) {
        return two_val(cast(a.mm, to, sign));
    }
    return packed(cast(must_of(a, four), to, sign), cast(may_of(a, four), to, sign), cast(a.z, to, sign));
}

// LRM 6.3.1. ToTwo drops x/z to 0 (the must plane).
Plane Backend::lower_conversion(Inst::Tag tag, Plane a, ValueType from, ValueType to) {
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
llvm::Value* Backend::xz_mask(Plane a, Plane b, uint32_t w) {
    llvm::Value* xa = b_.CreateXor(a.mm, b_.CreateLShr(a.mm, w));
    llvm::Value* xb = b_.CreateXor(b.mm, b_.CreateLShr(b.mm, w));
    return b_.CreateTrunc(b_.CreateOr(xa, xb), int_ty(w));
}

} // namespace clotho::ir::backend
