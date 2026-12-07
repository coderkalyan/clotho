// Guard experiment in the LLVM backend (branch steady-census, not for merge;
// ir/SpecSites.h): placeholders around the state accesses a recompile may
// specialize, and where each access's storage lies.

#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

namespace {

llvm::Function* placeholder(llvm::Module& m, const std::string& name, llvm::FunctionType* ty, bool pure) {
    llvm::Function* f = m.getFunction(name);
    if (f == nullptr) {
        f = llvm::Function::Create(ty, llvm::GlobalValue::ExternalLinkage, name, m);
        f->setDoesNotThrow();
        if (pure) {
            f->setDoesNotAccessMemory();
            f->setWillReturn();
        }
    }
    return f;
}

} // namespace

// The records of the instances that run the code being lowered: every instance of
// the unit when the code takes its record as a parameter, else the one instance.
uint32_t Backend::spec_records(uint32_t anchor, bool shared) {
    const uint32_t unit    = anchors_[anchor].unit;
    const bool     all     = shared && unit != InstanceScope::no_unit;
    const uint64_t key     = all ? unit : (uint64_t{ 1 } << 32) | anchor;
    const auto [it, fresh] = spec_records_of_.try_emplace(key, static_cast<uint32_t>(spec_record_anchors_.size()));
    if (fresh) {
        std::vector<uint32_t> members;
        for (uint32_t a = 0; a < anchors_.size(); ++a) {
            if (all ? anchors_[a].unit == unit : a == anchor) {
                members.push_back(a);
            }
        }
        spec_record_anchors_.push_back(std::move(members));
    }
    return it->second;
}

uint32_t Backend::spec_intern(uint32_t              records,
                              uint32_t              ctx_off,
                              llvm::GlobalVariable* gv,
                              uint64_t              off,
                              uint32_t              bits) {
    const auto [it, fresh] = spec_site_ids_.try_emplace(std::tuple(records, ctx_off, gv, off, bits),
                                                        static_cast<uint32_t>(spec_design_.sites.size()));
    if (fresh) {
        spec_design_.sites.push_back(spec::Site{
          .records = records, .ctx_off = ctx_off, .global = {}, .off = static_cast<uint32_t>(off), .bits = bits });
        spec_site_gv_.push_back(gv);
    }
    return it->second;
}

uint32_t Backend::spec_site(const LValueInfo& lv, uint32_t field) {
    if (!spec_sites_ || !lv.is_signal || lv.is_string || lv.is_handle || lv.is_agg || lv.elem_idx != nullptr ||
        lv.array_ty != nullptr || lv.vif_ctx != nullptr || lv.wide_dyn) {
        return spec::kNoSite;
    }
    const SignalSlot& s = slot_of(lv.sig);
    if (s.slot_ty == nullptr || s.is_array || s.is_string || s.is_agg || slot_dropped(s) || s.path.empty() ||
        ctx_override_for(s) || local_alloca_.contains(static_cast<uint32_t>(lv.sig))) {
        return spec::kNoSite;
    }
    auto* const st = llvm::dyn_cast<llvm::StructType>(s.slot_ty);
    if (st == nullptr || field >= st->getNumElements() || !st->getElementType(field)->isIntegerTy()) {
        return spec::kNoSite;
    }
    const llvm::DataLayout& dl      = root_env_->llmod.getDataLayout();
    const uint64_t          foff    = dl.getStructLayout(st)->getElementOffset(field);
    const uint32_t          bits    = st->getElementType(field)->getIntegerBitWidth();
    const auto              ctx_off = [&](uint32_t anchor, uint32_t f) {
        return static_cast<uint32_t>(dl.getStructLayout(anchors_[anchor].ctx_ty)->getElementOffset(f));
    };
    // Exactly storage_ptr's choice of base.
    if (const uint32_t k = binding_of(s); k != no_bind) {
        return spec_intern(spec_records(own_anchor_, own_ctx_ != nullptr),
                           ctx_off(own_anchor_, anchors_[own_anchor_].ctx_bind_base + 3 * k),
                           nullptr,
                           foff,
                           bits);
    }
    const bool  scoped = s.anchor != SignalSlot::no_anchor;
    llvm::Type* ty     = scoped ? static_cast<llvm::Type*>(anchors_[s.anchor].ty) : state_ty_;
    uint64_t    soff   = 0;
    for (const uint32_t f : s.path) {
        auto* const sty = llvm::cast<llvm::StructType>(ty);
        soff += dl.getStructLayout(sty)->getElementOffset(f);
        ty = sty->getElementType(f);
    }
    if (!scoped) {
        return spec_intern(spec::kAbsolute, 0, state_global_, soff + foff, bits);
    }
    if (def_relative_for(s)) {
        return spec_intern(
          spec_records(own_anchor_, own_ctx_ != nullptr), ctx_off(own_anchor_, kCtxState), nullptr, soff + foff, bits);
    }
    return spec_intern(spec::kAbsolute, 0, anchors_[s.anchor].state_gv, soff + foff, bits);
}

llvm::Value* Backend::spec_load(const LValueInfo& lv, uint32_t field, llvm::Value* v) {
    const uint32_t site = spec_site(lv, field);
    if (site == spec::kNoSite ||
        v->getType() != llvm::cast<llvm::StructType>(slot_of(lv.sig).slot_ty)->getElementType(field)) {
        return v;
    }
    llvm::Type* const ty = v->getType();
    llvm::Function*   f  = placeholder(env_->llmod,
                                       spec::kLoad + std::string("i") + std::to_string(ty->getIntegerBitWidth()),
                                       llvm::FunctionType::get(ty, { b_.getInt32Ty(), ty }, false),
                                       true);
    return b_.CreateCall(f, { b_.getInt32(site), v });
}

llvm::Value* Backend::spec_ne(uint32_t site, llvm::Value* v, bool sunk) {
    llvm::Type* const ty = v->getType();
    llvm::Function*   f =
      placeholder(env_->llmod,
                  spec::kNe + std::string("i") + std::to_string(ty->getIntegerBitWidth()),
                  llvm::FunctionType::get(b_.getInt1Ty(), { b_.getInt32Ty(), ty, b_.getInt1Ty() }, false),
                  true);
    return b_.CreateCall(f, { b_.getInt32(site), v, b_.getInt1(sunk) });
}

void Backend::spec_write(uint32_t site, spec::WriteKind kind, llvm::Value* stored) {
    if (site == spec::kNoSite) {
        return;
    }
    spec::Write w;
    w.site    = site;
    w.kind    = kind;
    w.swapped = spec_thunk_body_;
    w.once    = runs_once_;
    if (auto* const c = llvm::dyn_cast_or_null<llvm::ConstantInt>(stored)) {
        w.constant = true;
        w.value    = c->getValue();
    }
    spec_design_.writes.push_back(std::move(w));
    spec_write_group_.push_back(spec_thunk_body_ ? spec_group_ : ~0u);
}

// A write no compare covers: every instance of the owner's unit, by state global,
// since the lowering may not know which one it reaches.
void Backend::spec_unguarded(const LValueInfo& lv) {
    if (!spec_sites_ || spec_in_sunk_ || !lv.is_signal) {
        return;
    }
    const SignalSlot& s = slot_of(lv.sig);
    if (s.slot_ty == nullptr || s.is_array || s.is_string || s.is_agg || slot_dropped(s) || s.path.empty() ||
        local_alloca_.contains(static_cast<uint32_t>(lv.sig))) {
        return;
    }
    auto* const st = llvm::dyn_cast<llvm::StructType>(s.slot_ty);
    if (st == nullptr) {
        return;
    }
    const llvm::DataLayout& dl     = root_env_->llmod.getDataLayout();
    const bool              scoped = s.anchor != SignalSlot::no_anchor;
    llvm::Type*             ty     = scoped ? static_cast<llvm::Type*>(anchors_[s.anchor].ty) : state_ty_;
    uint64_t                soff   = 0;
    for (const uint32_t f : s.path) {
        auto* const sty = llvm::cast<llvm::StructType>(ty);
        soff += dl.getStructLayout(sty)->getElementOffset(f);
        ty = sty->getElementType(f);
    }
    for (uint32_t field = 0; field < st->getNumElements(); ++field) {
        if (!st->getElementType(field)->isIntegerTy()) {
            continue;
        }
        const uint64_t off  = soff + dl.getStructLayout(st)->getElementOffset(field);
        const uint32_t bits = st->getElementType(field)->getIntegerBitWidth();
        if (!scoped) {
            spec_write(spec_intern(spec::kAbsolute, 0, state_global_, off, bits), spec::WriteKind::Unguarded);
            continue;
        }
        const uint32_t unit = anchors_[s.anchor].unit;
        for (uint32_t a = 0; a < anchors_.size(); ++a) {
            if (a == s.anchor || (unit != InstanceScope::no_unit && anchors_[a].unit == unit)) {
                spec_write(spec_intern(spec::kAbsolute, 0, anchors_[a].state_gv, off, bits),
                           spec::WriteKind::Unguarded);
            }
        }
    }
}

bool Backend::spec_sunk_store(const LValue& lv, Plane rhs, const std::function<void()>& emit) {
    if (!spec_sites_ || silent_stores_ || !selects_whole(lv) || has_fast_path(lv) || lv.range_mask != nullptr) {
        return false;
    }
    const uint32_t mm_site = spec_site(lv, 0);
    if (mm_site == spec::kNoSite) {
        return false;
    }
    const bool     with_z = lv.four_state && lv.has_z;
    const uint32_t z_site = with_z ? spec_site(lv, 1) : spec::kNoSite;
    if (with_z && z_site == spec::kNoSite) {
        return false;
    }
    auto* const        st = llvm::cast<llvm::StructType>(slot_of(lv.sig).slot_ty);
    llvm::Value* const mm = lv.four_state ? rhs.mm : must_of(rhs, false);
    if (mm == nullptr || mm->getType() != st->getElementType(0) ||
        (with_z && (rhs.z == nullptr || rhs.z->getType() != st->getElementType(1)))) {
        return false;
    }
    llvm::Value* ne = spec_ne(mm_site, mm, true);
    if (with_z) {
        ne = b_.CreateOr(ne, spec_ne(z_site, rhs.z, true));
    }
    auto* const fn   = b_.GetInsertBlock()->getParent();
    auto* const slow = llvm::BasicBlock::Create(ctx_, "spec.store", fn);
    auto* const cont = llvm::BasicBlock::Create(ctx_, "spec.cont", fn);
    b_.CreateCondBr(ne, slow, cont, llvm::MDBuilder(ctx_).createUnlikelyBranchWeights());
    b_.SetInsertPoint(slow);
    spec_in_sunk_ = true;
    emit();
    spec_in_sunk_ = false;
    b_.CreateCall(placeholder(env_->llmod,
                              spec::kFire,
                              llvm::FunctionType::get(b_.getVoidTy(), { b_.getInt32Ty(), b_.getInt32Ty() }, false),
                              false),
                  { b_.getInt32(mm_site), b_.getInt32(z_site) });
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
    spec_write(mm_site, spec::WriteKind::Sunk, mm);
    spec_write(z_site, spec::WriteKind::Sunk, with_z ? rhs.z : nullptr);
    return true;
}

// A staging lower_store_nb follows with spec_nb_guard: a whole scalar signal,
// committed by its block with nothing holding it.
bool Backend::spec_nb_covered(const LValueInfo& lv) const {
    if (!spec_sites_ || !lv.is_signal || lv.is_agg || lv.wide_dyn || lv.vif_ctx != nullptr) {
        return false;
    }
    const SignalSlot& s = slot_of(lv.sig);
    return !s.is_array && !s.vif_rec && !s.nba_partial && nba_hold_ == NbaHold{} && !is_intra_target(lv.sig);
}

void Backend::spec_nb_guard(const LValueInfo& lv, llvm::Value* mm, llvm::Value* z) {
    if (!spec_nb_covered(lv)) {
        spec_unguarded(lv);
        return;
    }
    const uint32_t mm_site = spec_site(lv, 0);
    const uint32_t z_site  = z != nullptr ? spec_site(lv, 1) : spec::kNoSite;
    auto* const    st      = llvm::cast<llvm::StructType>(slot_of(lv.sig).slot_ty);
    if (mm_site == spec::kNoSite || (z != nullptr && z_site == spec::kNoSite) ||
        mm->getType() != st->getElementType(0) || (z != nullptr && z->getType() != st->getElementType(1))) {
        spec_unguarded(lv);
        return;
    }
    llvm::Value* ne = spec_ne(mm_site, mm, false);
    if (z != nullptr) {
        ne = b_.CreateOr(ne, spec_ne(z_site, z, false));
    }
    auto* const fn   = b_.GetInsertBlock()->getParent();
    auto* const fire = llvm::BasicBlock::Create(ctx_, "spec.fire", fn);
    auto* const cont = llvm::BasicBlock::Create(ctx_, "spec.cont", fn);
    b_.CreateCondBr(ne, fire, cont, llvm::MDBuilder(ctx_).createUnlikelyBranchWeights());
    b_.SetInsertPoint(fire);
    b_.CreateCall(placeholder(env_->llmod,
                              spec::kFire,
                              llvm::FunctionType::get(b_.getVoidTy(), { b_.getInt32Ty(), b_.getInt32Ty() }, false),
                              false),
                  { b_.getInt32(mm_site), b_.getInt32(z_site) });
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
    spec_write(mm_site, spec::WriteKind::Guarded, mm);
    spec_write(z_site, spec::WriteKind::Guarded, z);
}

// After the renames of Backend::run: the globals by their final names, and which
// writes sit in a schedule group of several rows.
void Backend::finalize_spec_sites() {
    if (!spec_sites_) {
        return;
    }
    spec_design_.on = true;
    for (size_t k = 0; k < spec_design_.sites.size(); ++k) {
        if (llvm::GlobalVariable* const gv = spec_site_gv_[k]; gv != nullptr) {
            spec_design_.sites[k].global = gv->getName().str();
        }
    }
    for (const std::vector<uint32_t>& members : spec_record_anchors_) {
        std::vector<std::string> names;
        for (const uint32_t a : members) {
            names.push_back(anchors_[a].ctx_gv != nullptr ? anchors_[a].ctx_gv->getName().str() : std::string());
        }
        spec_design_.record_groups.push_back(std::move(names));
    }
    std::vector<uint8_t> multi(groups_.size(), 0);
    for (const SchedGroup& sg : sched_) {
        for (const uint32_t r : sg.rows) {
            multi[r] = sg.rows.size() > 1 ? 1 : 0;
        }
    }
    for (size_t w = 0; w < spec_design_.writes.size(); ++w) {
        spec_design_.writes[w].multi_row = spec_write_group_[w] != ~0u && multi[spec_write_group_[w]] != 0;
    }
    size_t sunk = 0, guarded = 0, unguarded = 0;
    for (const spec::Write& w : spec_design_.writes) {
        (w.kind == spec::WriteKind::Sunk ? sunk : w.kind == spec::WriteKind::Guarded ? guarded : unguarded) += 1;
    }
    std::fprintf(stderr,
                 "spec sites: %zu sites, %zu record groups, writes %zu sunk %zu guarded %zu unguarded\n",
                 spec_design_.sites.size(),
                 spec_design_.record_groups.size(),
                 sunk,
                 guarded,
                 unguarded);
}

} // namespace clotho::ir::backend
