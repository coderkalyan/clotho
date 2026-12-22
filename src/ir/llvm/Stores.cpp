// Stores: blocking and nonblocking stores, NBA classification, staging and commit, intra-assignment timing.

#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

namespace {

Index plain_nba_lvalue(const Ir& ir, Index store) {
    return ir.tag(store) == Inst::Tag::StoreNb ? ir.payload(store).binary.l : ir.payload(store).op_extra.op;
}

} // namespace

Backend::NbaTarget Backend::nba_target(const Ir& ir, Index lv) const {
    const LvalueRoot r = lvalue_root(ir, lv);
    // A member through a virtual interface uses the representative's shadow fields;
    // the instance is resolved at runtime from the handle.
    if (ir.tag(r.root) == Inst::Tag::IfaceSignal) {
        return { ir.extra_data<IfaceMember>(ir.payload(r.root).op_extra.extra).signal, r.whole };
    }
    if (ir.tag(r.root) != Inst::Tag::Signal) {
        throw BackendError{ "unsupported nonblocking-assignment lvalue" };
    }
    return { ir.payload(r.root).signal, r.whole };
}

// A constant-index BitSelect is treated as dynamic too (conservative).
bool Backend::lvalue_has_dynamic_select(const Ir& ir, Index lv) {
    for (;;) {
        switch (ir.tag(lv)) {
            case Inst::Tag::BitSelect:
                return true;
            case Inst::Tag::DynPartSelect:
                return true;
            case Inst::Tag::PartSelect:
            case Inst::Tag::ElemSelect:
            case Inst::Tag::ArrSlice:
            case Inst::Tag::MemberSelect:
                lv = ir.payload(lv).op_extra.op;
                break;
            default:
                return false;
        }
    }
}

// Whether an lvalue chain contains a bit/part-select (determines whether an array target needs a write mask).
bool Backend::lvalue_has_subselect(const Ir& ir, Index lv) {
    for (;;) {
        switch (ir.tag(lv)) {
            case Inst::Tag::BitSelect:
                lv = ir.payload(lv).binary.l;
                return true;
            case Inst::Tag::PartSelect:
            case Inst::Tag::DynPartSelect:
                return true;
            case Inst::Tag::ElemSelect:
            case Inst::Tag::ArrSlice:
            case Inst::Tag::MemberSelect:
                lv = ir.payload(lv).op_extra.op;
                break;
            default:
                return false;
        }
    }
}

bool Backend::lvalue_has_elem_select(const Ir& ir, Index lv) {
    for (;;) {
        switch (ir.tag(lv)) {
            case Inst::Tag::ElemSelect:
                return true;
            case Inst::Tag::BitSelect:
                lv = ir.payload(lv).binary.l;
                break;
            case Inst::Tag::PartSelect:
            case Inst::Tag::DynPartSelect:
            case Inst::Tag::ArrSlice:
            case Inst::Tag::MemberSelect:
                lv = ir.payload(lv).op_extra.op;
                break;
            default:
                return false;
        }
    }
}

bool Backend::lvalue_is_string_place(const Ir& ir, Index lv) const {
    const Ref leaf = lvalue_place_type(ir, lv);
    return leaf != Ref::Invalid && std::get<Type>(mod_.pool.get(leaf)).kind == Type::Kind::String;
}

// Returns Ref::Invalid for shapes that cannot be walked statically (bit/part select, container element).
Ref Backend::lvalue_place_type(const Ir& ir, Index lv) const {
    switch (ir.tag(lv)) {
        case Inst::Tag::Signal:
            return mod_.signal(ir.payload(lv).signal).type;
        case Inst::Tag::IfaceSignal:
        // Uses the representative's type, as nba_target takes the representative's signal.
            return mod_.signal(ir.extra_data<IfaceMember>(ir.payload(lv).op_extra.extra).signal).type;
        case Inst::Tag::Local:
            return ir.payload(lv).local.type;
        case Inst::Tag::MemberSelect: {
            const auto  ms = ir.extra_data<MemberSelect>(ir.payload(lv).op_extra.extra);
            const Type& st = std::get<Type>(mod_.pool.get(ms.struct_type));
            const auto  fs = mod_.pool.struct_fields(st.fields_id);
            return ms.field_index < fs.size() ? fs[ms.field_index].type : Ref::Invalid;
        }
        case Inst::Tag::ElemSelect: {
            const Ref base = lvalue_place_type(ir, ir.payload(lv).op_extra.op);
            if (base == Ref::Invalid) {
                return Ref::Invalid;
            }
            const Type& t = std::get<Type>(mod_.pool.get(base));
            return t.kind == Type::Kind::UnpackedArray ? t.element : Ref::Invalid;
        }
        default:
            return Ref::Invalid;
    }
}

// An array target must NOT be marked `nba`: array signals are never block-commit targets.
void Backend::classify_intra_target(const Ir& ir, Index lv_idx, const NbaTarget& t) {
    SignalSlot& s  = slots_[static_cast<uint32_t>(t.sig)];
    const Ref   ty = mod_.signals()[static_cast<uint32_t>(t.sig)].type;
    if (contains_struct(ty)) {
        s.nba          = true;
        s.intra_masked = s.intra_masked || lvalue_has_subselect(ir, lv_idx);
    } else if (std::get<Type>(mod_.pool.get(ty)).kind == Type::Kind::UnpackedArray) {
        s.intra_masked = s.intra_masked || lvalue_has_subselect(ir, lv_idx);
    } else if (s.vif_rec) {
        // A member some handle writes: the destination is whichever instance the
        // handle named, so the record carries the pointer and the context rather
        // than re-deriving a static address (LRM 10.4.2). Deliberately does NOT
        // set `nba`: the member's plain NBAs take the pointer-carrying array
        // queue for the same reason, so there is no block shadow to commit from.
        s.intra_ptr    = true;
        s.intra_masked = s.intra_masked || !t.whole;
    } else {
        s.nba          = true;
        s.intra_masked = s.intra_masked || !t.whole;
    }
    if (std::find(intra_nba_sigs_.begin(), intra_nba_sigs_.end(), t.sig) == intra_nba_sigs_.end()) {
        intra_nba_sigs_.push_back(t.sig);
    }
}

void Backend::classify_ordered_plain(const Ir& ir) {
    if (intra_nba_sigs_.empty()) {
        return;
    }
    for (size_t k = 0; k < ir.inst_count(); ++k) {
        const auto idx = static_cast<Index>(k);
        if (ir.tag(idx) != Inst::Tag::StoreNb && ir.tag(idx) != Inst::Tag::StoreNbGated) {
            continue;
        }
        const Index     lv_idx = plain_nba_lvalue(ir, idx);
        const NbaTarget t      = nba_target(ir, lv_idx);
        if (is_intra_target(t.sig) && !lvalue_is_string_place(ir, lv_idx)) {
            classify_intra_target(ir, lv_idx, t);
        }
    }
}

void Backend::nba_classify_ir(const Ir& ir) {
    const auto sigs = mod_.signals();
    for (size_t k = 0; k < ir.inst_count(); ++k) {
        const auto idx = static_cast<Index>(k);
        // LRM 10.3.3: value held in a deferred record on the wheel, not the shadow.
        if (ir.tag(idx) == Inst::Tag::StoreNbDelay ||
            ir.tag(idx) == Inst::Tag::StoreInertialDelay) {
            const NbaTarget t = nba_target(ir, ir.payload(idx).op_extra.op);
            classify_intra_target(ir, ir.payload(idx).op_extra.op, t);
            if (ir.tag(idx) == Inst::Tag::StoreInertialDelay &&
                std::find(inertial_sigs_.begin(), inertial_sigs_.end(), t.sig) ==
                  inertial_sigs_.end()) {
                inertial_sigs_.push_back(t.sig);
            }
            continue;
        }
        // Target is an intra target (deferred record + NBA-region commit).
        if (ir.tag(idx) == Inst::Tag::StoreNbEvent) {
            const NbaTarget t = nba_target(ir, ir.payload(idx).op_extra.op);
            classify_intra_target(ir, ir.payload(idx).op_extra.op, t);
            // Every listed trigger needs its own dense id even when no other process is sensitive to it.
            const auto trigs = ir.intra_trigs(ir.payload(idx).op_extra.extra);
            for (const IntraTrigger& tr : trigs) {
                if (mod_.signals()[static_cast<uint32_t>(tr.signal)].is_event) {
                    // Event-object trigger: no dense id needed.
                    design_uses_event_triggers_   = true;
                    design_uses_intra_event_objs_ = true;
                    continue;
                }
                intra_trigger_edge_[static_cast<uint32_t>(tr.signal)][tr.edge] = true;
                int32_t& tid = trigger_id_[static_cast<uint32_t>(tr.signal)][tr.edge];
                if (tid < 0) {
                    tid = static_cast<int32_t>(n_triggers_++);
                }
            }
            SignalSlot& ts = slots_[static_cast<uint32_t>(t.sig)];
            ts.intra_trigs = std::max(ts.intra_trigs, static_cast<uint32_t>(trigs.size()));
            continue;
        }
        if (ir.tag(idx) == Inst::Tag::EventTriggerNbEvent) {
            const auto info = ir.extra_data<EventDetachInfo>(ir.payload(idx).op_extra.extra);
            if (mod_.signals()[static_cast<uint32_t>(info.signal)].is_event) {
                design_uses_event_triggers_ = true;
            } else {
                int32_t& tid = trigger_id_[static_cast<uint32_t>(info.signal)][info.edge];
                if (tid < 0) {
                    tid = static_cast<int32_t>(n_triggers_++);
                }
            }
            design_uses_detached_events_ = true;
            design_uses_nb_events_       = true; // it pends into the NBA region
            continue;
        }
        if (ir.tag(idx) == Inst::Tag::EventTriggerNb) {
            design_uses_nb_events_ = true;
            continue;
        }
        if (ir.tag(idx) == Inst::Tag::EventTriggerNbDelayed) {
            // LRM 9.4.1: a zero delay pends the event in the NBA region.
            design_uses_nb_events_ = true;
            continue;
        }
        if (ir.tag(idx) == Inst::Tag::HandleCopyNb) {
            const NbaTarget t = nba_target(ir, ir.payload(idx).op_extra.op);
            if (std::find(handle_nba_sigs_.begin(), handle_nba_sigs_.end(), t.sig) ==
                handle_nba_sigs_.end()) {
                handle_nba_sigs_.push_back(t.sig);
                // Container type comes from the op, not the signal: the signal may be an array of containers.
                handle_nba_types_.push_back(
                  ir.extra_data<QueueArg>(ir.payload(idx).op_extra.extra).queue_type);
            }
            continue;
        }
        if (ir.tag(idx) != Inst::Tag::StoreNb && ir.tag(idx) != Inst::Tag::StoreNbGated) {
            continue;
        }
        const Index     lv_idx = plain_nba_lvalue(ir, idx);
        const NbaTarget t      = nba_target(ir, lv_idx);
        // Must precede the aggregate branch: a string takes its own record, not the plane shadow.
        if (lvalue_is_string_place(ir, lv_idx)) {
            if (std::find(string_nba_sigs_.begin(), string_nba_sigs_.end(), t.sig) == string_nba_sigs_.end()) {
                string_nba_sigs_.push_back(t.sig);
            }
            continue;
        }
        if (contains_struct(sigs[static_cast<uint32_t>(t.sig)].type)) {
            SignalSlot& s       = slots_[static_cast<uint32_t>(t.sig)];
            const bool  runtime = lvalue_has_elem_select(ir, lv_idx);
            const bool  partial = lvalue_has_subselect(ir, lv_idx);
            s.nba               = true;
            if (runtime || partial || s.vif_rec) {
                if (std::find(agg_nba_sigs_.begin(), agg_nba_sigs_.end(), t.sig) == agg_nba_sigs_.end()) {
                    agg_nba_sigs_.push_back(t.sig);
                }
                s.agg_masked = s.agg_masked || partial;
            } else {
                s.nba_agg = true;
            }
            continue;
        }
        // All writers to a vif member route to the deferred queue so writes commit in execution order.
        if (slots_[static_cast<uint32_t>(t.sig)].vif_rec) {
            if (std::find(array_nba_sigs_.begin(), array_nba_sigs_.end(), t.sig) ==
                array_nba_sigs_.end()) {
                array_nba_sigs_.push_back(t.sig);
            }
            if (lvalue_has_subselect(ir, lv_idx)) {
                slots_[static_cast<uint32_t>(t.sig)].arr_masked = true;
            }
            if (ir.tag(idx) == Inst::Tag::StoreNbGated) {
                const NbaHold hold        = nba_hold_of(ir, idx);
                const auto [it, inserted] = arr_hold_.try_emplace(static_cast<uint32_t>(t.sig), hold);
                if (!inserted && it->second != hold) {
                    throw BackendError{ "internal: the writers of one member name different force state" };
                }
            }
            continue;
        }
        // (slot.is_array is not set until the placement loop below, so the type is tested directly.)
        if (std::get<Type>(mod_.pool.get(sigs[static_cast<uint32_t>(t.sig)].type)).kind ==
            Type::Kind::UnpackedArray) {
            if (std::find(array_nba_sigs_.begin(), array_nba_sigs_.end(), t.sig) == array_nba_sigs_.end()) {
                array_nba_sigs_.push_back(t.sig);
            }
            if (lvalue_has_subselect(ir, lv_idx)) {
                slots_[static_cast<uint32_t>(t.sig)].arr_masked = true;
            }
            continue;
        }
        SignalSlot& s = slots_[static_cast<uint32_t>(t.sig)];
        s.nba         = true;
        s.nba_partial = s.nba_partial || !t.whole;
        s.nba_dyn     = s.nba_dyn || (!t.whole && lvalue_has_dynamic_select(ir, lv_idx));
    }
}

// Must run before build_nba_state (nba flags).
void Backend::nba_classify() {
    trigger_id_.assign(mod_.signals().size(), { -1, -1, -1 });
    intra_trigger_edge_.assign(mod_.signals().size(), { false, false, false });
    for (const Process& p : mod_.processes()) {
        nba_classify_ir(p.ir);
    }
    // LRM 13.4.4: a nonblocking assignment in a task stages into the signal's shadow.
    for (uint32_t i = 0; i < mod_.function_count(); ++i) {
        nba_classify_ir(mod_.function(static_cast<FunctionId>(i)).ir);
    }
    for (const Process& p : mod_.processes()) {
        classify_ordered_plain(p.ir);
    }
    for (uint32_t i = 0; i < mod_.function_count(); ++i) {
        classify_ordered_plain(mod_.function(static_cast<FunctionId>(i)).ir);
    }
    // Shadow is layout: a signal one instance writes from outside gets a shadow in all instances.
    for (const std::vector<Signal>& set : facts_.unit_twins) {
        bool nba = false, partial = false, dyn = false, agg = false;
        for (const Signal sig : set) {
            const SignalSlot& s = slots_[static_cast<uint32_t>(sig)];
            nba                 = nba || s.nba;
            partial             = partial || s.nba_partial;
            dyn                 = dyn || s.nba_dyn;
            agg                 = agg || s.nba_agg;
        }
        for (const Signal sig : set) {
            SignalSlot& s = slots_[static_cast<uint32_t>(sig)];
            s.nba         = nba;
            s.nba_partial = partial;
            s.nba_dyn     = dyn;
            s.nba_agg     = agg;
        }
    }
    // Record fields are at def-local ordinals, so every instance must have the same ones.
    for (const std::vector<Signal>& set : facts_.unit_twins) {
        bool am = false, gm = false, im = false, ip = false;
        uint32_t it = 0;
        for (const Signal sig : set) {
            const SignalSlot& s = slots_[static_cast<uint32_t>(sig)];
            am = am || s.arr_masked;
            gm = gm || s.agg_masked;
            im = im || s.intra_masked;
            ip = ip || s.intra_ptr;
            it = std::max(it, s.intra_trigs);
        }
        for (const Signal sig : set) {
            SignalSlot& s  = slots_[static_cast<uint32_t>(sig)];
            s.arr_masked   = am;
            s.agg_masked   = gm;
            s.intra_masked = im;
            s.intra_ptr    = ip;
            s.intra_trigs  = it;
        }
        const auto in = [&](const std::vector<Signal>& l, Signal x) { return std::find(l.begin(), l.end(), x) != l.end(); };
        const auto join = [&](std::vector<Signal>& l, std::vector<Ref>* types) {
            const auto first = std::find_if(set.begin(), set.end(), [&](Signal x) { return in(l, x); });
            if (first == set.end()) {
                return;
            }
            const Ref ty = types != nullptr ? (*types)[static_cast<size_t>(std::find(l.begin(), l.end(), *first) - l.begin())]
                                            : Ref::Invalid;
            for (const Signal x : set) {
                if (!in(l, x)) {
                    l.push_back(x);
                    if (types != nullptr) {
                        types->push_back(ty);
                    }
                }
            }
        };
        join(array_nba_sigs_, nullptr);
        join(agg_nba_sigs_, nullptr);
        join(handle_nba_sigs_, &handle_nba_types_);
        join(string_nba_sigs_, nullptr);
        join(intra_nba_sigs_, nullptr);
        for (uint32_t e = 0; e < 3; ++e) {
            const bool any = std::any_of(set.begin(), set.end(), [&](Signal x) {
                return trigger_id_[static_cast<uint32_t>(x)][e] >= 0;
            });
            for (const Signal x : set) {
                int32_t& tid = trigger_id_[static_cast<uint32_t>(x)][e];
                if (any && tid < 0) {
                    tid = static_cast<int32_t>(n_triggers_++);
                }
            }
        }
    }
    n_nba_          = 0;
    const auto sigs = mod_.signals();
    for (uint32_t i = 0; i < sigs.size(); ++i) {
        n_nba_ += slots_[i].nba ? 1 : 0;
    }
}

// Must run after build_state_layout (nba flags).
void Backend::build_nba_state() {
    auto* i32       = llvm::Type::getInt32Ty(ctx_);
    const auto sigs = mod_.signals();

    for (uint32_t i = 0; i < sigs.size(); ++i) {
        SignalSlot& s = slots_[i];
        if (s.nba) {
            s.nba_block = !s.is_array;
        }
    }

    // Declared up front; body is emitted post-lowering by finalize_block_nba.
    const bool any_block = std::any_of(slots_.begin(), slots_.end(), [](const SignalSlot& s) { return s.nba_block; });
    if (any_block) {
        auto* fnty = llvm::FunctionType::get(llvm::Type::getVoidTy(ctx_), { i32 }, false);
        nba_block_enqueue_fn_ =
          llvm::Function::Create(fnty, llvm::Function::InternalLinkage, "clotho.nba_block_enqueue", env_->llmod);
    }
}

// Keyed on the current insert block, so fused members sharing one block coalesce into a single enqueue.
void Backend::block_register(Signal sig, const llvm::APInt& mask, bool dynamic) {
    const bool in_group = own_anchor_ != SignalSlot::no_anchor;
    // Enqueue call emitted once at the first store; runs unconditionally because same-epoch stores are co-executed.
    if (cur_block_epoch_ != static_cast<int64_t>(cur_seg_epoch_)) {
        cur_block_id_    = static_cast<uint32_t>(block_commits_.size());
        block_commits_.push_back({});
        block_commits_.back().anchor = own_anchor_;
        cur_block_epoch_ = static_cast<int64_t>(cur_seg_epoch_);
        llvm::Value* id  = b_.getInt32(cur_block_id_);
        if (in_group) {
            Anchor&        a     = anchors_[own_anchor_];
            const uint32_t field = cur_fn_ != nullptr ? a.ctx_subblk_base + cur_sub_ordinal_ : a.ctx_blk_base + own_ordinal_;
            if (group_first_block_ < 0) {
                group_first_block_ = static_cast<int64_t>(cur_block_id_);
                ctx_blk_fills_.emplace_back(own_anchor_, field, cur_block_id_);
            }
            id = b_.CreateAdd(
              ctx_field(a, field, b_.getInt32Ty()),
              b_.getInt32(cur_block_id_ - static_cast<uint32_t>(group_first_block_)));
        }
        b_.CreateCall(sym(nba_block_enqueue_fn_), { id });
    }
    std::vector<BlockSig>& sigs = block_commits_[cur_block_id_].sigs;
    auto it = std::find_if(sigs.begin(), sigs.end(), [&](const BlockSig& b) { return b.sig == sig; });
    if (it == sigs.end()) {
        sigs.push_back({ sig, mask, dynamic, nba_hold_ });
    } else {
        // Writes to one signal in a block agree on the hold (store_or_gate gates them in the frontend).
        if (it->hold != nba_hold_) {
            throw BackendError{ "internal: gated and ungated nonblocking writes to one signal in one block" };
        }
        it->dynamic = it->dynamic || dynamic;
        if (!dynamic) {
            it->mask |= mask; // accumulate this block's static writes to the signal
        }
    }
}

llvm::Constant* Backend::block_not_queued() {
    return llvm::ConstantExpr::getIntToPtr(llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx_), 1),
                                           llvm::PointerType::getUnqual(ctx_));
}

llvm::StructType* Backend::nba_desc_ty() {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    return llvm::StructType::get(ctx_, { ptr, ptr, ptr });
}

void Backend::emit_block_commit_tail(llvm::Value* desc) {
    auto*        ptr   = llvm::PointerType::getUnqual(ctx_);
    auto*        nullp = llvm::ConstantPointerNull::get(ptr);
    llvm::Value* nextp = b_.CreateStructGEP(nba_desc_ty(), desc, 2);
    llvm::Value* next  = b_.CreateLoad(ptr, nextp);
    b_.CreateStore(block_not_queued(), nextp); // reset self for next instant
    auto* fn     = b_.GetInsertBlock()->getParent();
    auto* tailbb = llvm::BasicBlock::Create(ctx_, "thr.tail", fn);
    auto* retbb  = llvm::BasicBlock::Create(ctx_, "thr.ret", fn);
    b_.CreateCondBr(b_.CreateICmpEQ(next, nullp), retbb, tailbb);

    b_.SetInsertPoint(tailbb);
    auto*        cty    = llvm::FunctionType::get(b_.getVoidTy(), { ptr }, false);
    llvm::Value* target = b_.CreateLoad(ptr, b_.CreateStructGEP(nba_desc_ty(), next, 0));
    auto*        call   = b_.CreateCall(cty, target, { next });
    call->setTailCallKind(llvm::CallInst::TCK_MustTail);
    b_.CreateRetVoid();

    b_.SetInsertPoint(retbb);
    b_.CreateRetVoid();
}

void Backend::emit_block_commits(uint32_t first, llvm::Function* owner) {
    const auto n = static_cast<uint32_t>(block_commits_.size());
    for (uint32_t id = first; id < n; ++id) {
        emit_block_commit_fn(id, owner->getName().str() + ".nba" + std::to_string(id - first));
    }
}

// Code of the writer's unit: each instance of a unit shares this function with its own descriptor.
void Backend::emit_block_commit_fn(uint32_t id, const std::string& name) {
    BlockCommit& bc    = block_commits_[id];
    auto*        voidty = llvm::Type::getVoidTy(ctx_);
    auto*        ptr   = llvm::PointerType::getUnqual(ctx_);
    auto*        fnty  = llvm::FunctionType::get(voidty, { ptr }, false);
    auto*        fn    = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, name, env_->llmod);
    fn->getArg(0)->setName("desc");
    bc.fn = fn;

    llvm::IRBuilderBase::InsertPoint saved_ip     = b_.saveIP();
    llvm::Function* const            saved_fn     = fn_;
    llvm::Value* const               saved_state  = state_;
    const uint32_t                   saved_anchor = own_anchor_;
    llvm::Value* const               saved_ctx    = own_ctx_;
    llvm::Value* const               saved_ovr    = ctx_override_;
    const uint32_t                   saved_ovr_a  = ctx_override_anchor_;
    fn_                  = fn;
    state_               = sym(state_global_);
    own_anchor_          = bc.anchor;
    own_ctx_             = nullptr;
    ctx_override_        = nullptr;
    ctx_override_anchor_ = SignalSlot::no_anchor;

    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn));
    if (bc.anchor != SignalSlot::no_anchor) {
        own_ctx_ = b_.CreateLoad(ptr, b_.CreateStructGEP(nba_desc_ty(), fn->getArg(0), 1), "rec");
    }
    emit_block_commit_body(id);
    emit_block_commit_tail(fn->getArg(0));

    ctx_override_anchor_ = saved_ovr_a;
    ctx_override_        = saved_ovr;
    own_ctx_             = saved_ctx;
    own_anchor_          = saved_anchor;
    state_               = saved_state;
    fn_                  = saved_fn;
    b_.restoreIP(saved_ip);
}

// No loop per signal; uses compile-time slot/shadow offsets.
void Backend::emit_block_commit_body(uint32_t id) {
    for (const BlockSig& bs : block_commits_[id].sigs) {
        const SignalSlot& s = slot_of(bs.sig);
        if (s.nba_agg) {
            assert(bs.hold.force == NbaHold::no_hold && "a force target is never an unpacked aggregate");
            emit_agg_commit(bs.sig, bs.mask);
            continue;
        }
        // LRM 10.6.2: a force or procedural assign active now overrides the update.
        llvm::BasicBlock* after_hold = nullptr;
        if (bs.hold.force != NbaHold::no_hold) {
            auto* fn     = b_.GetInsertBlock()->getParent();
            auto* commit = llvm::BasicBlock::Create(ctx_, "nba.free", fn);
            auto* held   = llvm::BasicBlock::Create(ctx_, "nba.held", fn);
            after_hold   = llvm::BasicBlock::Create(ctx_, "nba.next", fn);
            b_.CreateCondBr(nba_hold_active(bs.hold), held, commit);
            b_.SetInsertPoint(held);
            if (bs.dynamic) {
                b_.CreateStore(zero(s.width), shadow_ptr(s, s.sh_mask_field));
            }
            b_.CreateBr(after_hold);
            b_.SetInsertPoint(commit);
        }
        const uint32_t    W       = s.width;
        auto*             mmty     = int_ty(s.four_state ? 2 * W : W);
        auto*             zty      = int_ty(W);
        llvm::Value*      live     = storage_ptr(s);
        llvm::Value*      live_mm  = b_.CreateStructGEP(s.slot_ty, live, 0);
        llvm::Value*      sh_mm    = shadow_ptr(s, s.sh_mm_field);
        llvm::Value*      live_z   = s.has_z ? b_.CreateStructGEP(s.slot_ty, live, 1) : nullptr;
        llvm::Value*      sh_z     = s.has_z ? shadow_ptr(s, s.sh_z_field) : nullptr;
        llvm::Value*      old_mm   = b_.CreateLoad(mmty, live_mm);
        llvm::Value*      new_mm   = nullptr;
        llvm::Value*      old_z    = nullptr;
        llvm::Value*      new_z    = nullptr;

        if (peepholes::block_commit_is_whole(bs.dynamic, bs.mask)) {
            // Whole-signal (or full-width) target: copy the planes directly.
            new_mm = b_.CreateLoad(mmty, sh_mm);
            b_.CreateStore(new_mm, live_mm);
            if (s.has_z) {
                old_z = b_.CreateLoad(zty, live_z);
                new_z = b_.CreateLoad(zty, sh_z);
                b_.CreateStore(new_z, live_z);
            }
        } else {
            // Masked RMW: mask is a compile-time immediate for a static-select
            // target, or the runtime dirty field for a dynamic-select one.
            llvm::Value* maskw = bs.dynamic
                                   ? static_cast<llvm::Value*>(b_.CreateLoad(zty, shadow_ptr(s, s.sh_mask_field)))
                                   : static_cast<llvm::Value*>(llvm::ConstantInt::get(zty, bs.mask));
            // A 2-state (iW) word masks directly; a packed (i2W) word replicates
            // the W-bit mask into both must|may halves.
            llvm::Value* mm_mask = !s.four_state ? maskw
                                                 : b_.CreateOr(b_.CreateZExt(maskw, mmty),
                                                               b_.CreateShl(b_.CreateZExt(maskw, mmty),
                                                                            llvm::ConstantInt::get(mmty, W)));
            llvm::Value* sh_mm_v = b_.CreateLoad(mmty, sh_mm);
            new_mm = b_.CreateOr(b_.CreateAnd(old_mm, b_.CreateNot(mm_mask)), b_.CreateAnd(sh_mm_v, mm_mask));
            b_.CreateStore(new_mm, live_mm);
            if (s.has_z) {
                old_z                = b_.CreateLoad(zty, live_z);
                llvm::Value* sh_z_v  = b_.CreateLoad(zty, sh_z);
                new_z = b_.CreateOr(b_.CreateAnd(old_z, b_.CreateNot(maskw)), b_.CreateAnd(sh_z_v, maskw));
                b_.CreateStore(new_z, live_z);
            }
            if (bs.dynamic) {
                b_.CreateStore(zero(W), shadow_ptr(s, s.sh_mask_field)); // clear for next instant
            }
        }
        // The wake a blocking store to this signal makes (edge facts, the buckets of
        // its instance's record, `<= @e` triggers), then its dump-var touch, which
        // the Any bucket's scan may carry (service_wait_queue).
        const int32_t fold = design_uses_vcd_ && !slot_of(bs.sig).is_array ? vcd_index_[static_cast<uint32_t>(bs.sig)]
                                                                            : -1;
        // Mark a dumped scalar target dirty in the VCD set. Commit is
        // unconditional, so a no-change commit over-touches; the flush diff
        // suppresses it.
        if (!service_wait_queue(bs.sig, old_mm, new_mm, old_z, new_z, RT_TRACE_CHG_COMMIT, fold)) {
            vcd_touch_signal(bs.sig);
        }
        if (after_hold != nullptr) {
            b_.CreateBr(after_hold);
            b_.SetInsertPoint(after_hold);
        }
    }
}

// Read through the writer's binding when the state lives in another instance.
llvm::Value* Backend::nba_hold_active(const NbaHold& hold) {
    const auto nonzero = [&](Signal sig) {
        const SignalSlot& g = slot_of(sig);
        if (g.four_state) {
            throw BackendError{ "internal: a force or assign state signal is 4-state" };
        }
        llvm::Value* v = b_.CreateLoad(int_ty(g.width), b_.CreateStructGEP(g.slot_ty, storage_ptr(g), 0));
        return b_.CreateICmpNE(v, zero(g.width));
    };
    llvm::Value* active = nonzero(hold.force);
    if (hold.assign != NbaHold::no_hold) {
        active = b_.CreateOr(active, nonzero(hold.assign));
    }
    return active;
}

NbaHold Backend::nba_hold_of(const Ir& ir, Index store) {
    const auto info  = ir.extra_data<StoreNbGatedInfo>(ir.payload(store).op_extra.extra);
    const auto state = [&](Index lv) {
        return ir.tag(lv) == Inst::Tag::IfaceSignal ? ir.extra_data<IfaceMember>(ir.payload(lv).op_extra.extra).signal
                                                    : ir.payload(lv).signal;
    };
    NbaHold hold;
    hold.force = state(info.force_site);
    if (info.assign_site != kNoIndex) {
        hold.assign = state(info.assign_site);
    }
    return hold;
}

llvm::Value* Backend::agg_leaf_ptr(llvm::Value*                 base,
                                   llvm::Type*                  root_ty,
                                   const std::vector<uint32_t>& path,
                                   uint32_t                     field) {
    std::vector<llvm::Value*> idx;
    idx.reserve(path.size() + 2);
    idx.push_back(b_.getInt32(0));
    for (const uint32_t f : path) {
        idx.push_back(b_.getInt32(f));
    }
    idx.push_back(b_.getInt32(field));
    return b_.CreateInBoundsGEP(root_ty, base, idx);
}

// A leaf is a whole slot (no masked words); only Any-edge readers are woken.
void Backend::emit_agg_commit(Signal sig, const llvm::APInt& mask) {
    const SignalSlot& s       = slot_of(sig);
    llvm::Value*      live    = storage_ptr(s);
    llvm::Value*      changed = b_.getFalse();
    for (uint32_t k = 0; k < s.static_leaves.size(); ++k) {
        if (!mask[k]) {
            continue;
        }
        const AggLeaf& m       = s.static_leaves[k];
        auto*          mmty    = int_ty(m.four_state ? 2 * m.width : m.width);
        llvm::Value*   live_mm = agg_leaf_ptr(live, s.storage_ty, m.path, 0);
        llvm::Value*   old_mm  = b_.CreateLoad(mmty, live_mm);
        llvm::Value*   new_mm  = b_.CreateLoad(mmty, shadow_ptr(s, m.sh_mm_field));
        b_.CreateStore(new_mm, live_mm);
        changed = b_.CreateOr(changed, b_.CreateICmpNE(old_mm, new_mm));
        if (m.has_z) {
            auto*        zty    = int_ty(m.width);
            llvm::Value* live_z = agg_leaf_ptr(live, s.storage_ty, m.path, 1);
            llvm::Value* old_z  = b_.CreateLoad(zty, live_z);
            llvm::Value* new_z  = b_.CreateLoad(zty, shadow_ptr(s, m.sh_z_field));
            b_.CreateStore(new_z, live_z);
            changed = b_.CreateOr(changed, b_.CreateICmpNE(old_z, new_z));
        }
    }
    if (signal_has_waiters(sig)) {
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* svc  = llvm::BasicBlock::Create(ctx_, "uagg.svc", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "uagg.cont", fn);
        b_.CreateCondBr(changed, svc, cont);
        b_.SetInsertPoint(svc);
        service_any_waiters(sig);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

void Backend::finalize_block_nba() {
    own_anchor_ = SignalSlot::no_anchor;
    if (nba_block_enqueue_fn_ == nullptr) {
        return;
    }
    auto*       ptr     = llvm::PointerType::getUnqual(ctx_);
    auto*       nullp   = llvm::ConstantPointerNull::get(ptr);
    auto*       desc_ty = nba_desc_ty();
    std::vector<llvm::Constant*> descs;
    for (const BlockCommit& bc : block_commits_) {
        assert(bc.fn != nullptr && "every block's commit function is emitted with the lowering that registered it");
        llvm::Constant* rec = bc.anchor != SignalSlot::no_anchor
                                ? static_cast<llvm::Constant*>(ensure_ctx(anchors_[bc.anchor]))
                                : static_cast<llvm::Constant*>(nullp);
        descs.push_back(llvm::ConstantStruct::get(desc_ty, { sym(bc.fn), rec, block_not_queued() }));
    }
    if (descs.empty()) {
        descs.push_back(llvm::ConstantAggregateZero::get(desc_ty));
    }
    nba_blocks_ty_ = llvm::ArrayType::get(desc_ty, descs.size());
    nba_blocks_gv_ = new llvm::GlobalVariable(env_->llmod, nba_blocks_ty_, false, llvm::GlobalValue::InternalLinkage,
                                              llvm::ConstantArray::get(nba_blocks_ty_, descs), "clotho.nba_blocks");
    block_head_gv_ = new llvm::GlobalVariable(env_->llmod, ptr, false, llvm::GlobalValue::InternalLinkage,
                                              llvm::ConstantPointerNull::get(ptr), "clotho.nba_block_head");

    auto* entry = llvm::BasicBlock::Create(ctx_, "entry", nba_block_enqueue_fn_);
    auto* push  = llvm::BasicBlock::Create(ctx_, "push", nba_block_enqueue_fn_);
    auto* done  = llvm::BasicBlock::Create(ctx_, "done", nba_block_enqueue_fn_);
    llvm::IRBuilder<> tb(entry);
    llvm::Value*      id    = nba_block_enqueue_fn_->getArg(0);
    llvm::Value*      desc  = tb.CreateInBoundsGEP(nba_blocks_ty_, sym(nba_blocks_gv_), { tb.getInt32(0), id });
    llvm::Value*      nextp = tb.CreateStructGEP(desc_ty, desc, 2);
    tb.CreateCondBr(tb.CreateICmpEQ(tb.CreateLoad(ptr, nextp), block_not_queued()), push, done);
    tb.SetInsertPoint(push);
    tb.CreateStore(tb.CreateLoad(ptr, sym(block_head_gv_)), nextp);
    tb.CreateStore(desc, sym(block_head_gv_));
    tb.CreateBr(done);
    tb.SetInsertPoint(done);
    tb.CreateRetVoid();
}


// Each check is consumed by emit_nba_commit, so calling again reports only what staged since
// the last commit. This lets the Re-NBA region reuse both paths.
llvm::Value* Backend::emit_nba_any_staged() {
    auto*        ptr_ty = llvm::PointerType::getUnqual(ctx_);
    llvm::Value* any    = b_.getFalse();
    if (!array_nba_sigs_.empty() || !agg_nba_sigs_.empty() || !handle_nba_sigs_.empty() ||
        !string_nba_sigs_.empty()) {
        any = b_.CreateOr(any, b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_nba_arr_any), {}), b_.getInt32(0)));
    }
    if (!block_commits_.empty()) {
        any = b_.CreateOr(any, b_.CreateICmpNE(b_.CreateLoad(ptr_ty, sym(block_head_gv_)),
                                               llvm::ConstantPointerNull::get(ptr_ty)));
    }
    if (!intra_nba_sigs_.empty()) {
        any = b_.CreateOr(any, b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_intra_any), {}), b_.getInt32(0)));
    }
    if (design_uses_nb_events_) {
        llvm::Value* head = b_.CreateLoad(llvm::PointerType::getUnqual(ctx_), sym(sched_state_.event_pend_head_gv));
        any = b_.CreateOr(
          any, b_.CreateICmpNE(head, llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_))));
    }
    return any;
}

void Backend::emit_nba_commit(llvm::Value* state, llvm::Value* wheel, uint32_t region) {
    assert(!share_active_ && "the whole-design NBA commit is code of root, never of a shared unit");
    emit_trace_nba_pass(true, region);
    auto*      ptr_ty   = llvm::PointerType::getUnqual(ctx_);
    const bool uses_vcd = design_uses_vcd();
    if (!block_commits_.empty()) {
        auto*        cfn    = b_.GetInsertBlock()->getParent();
        auto*        run    = llvm::BasicBlock::Create(ctx_, "nblk.run", cfn);
        auto*        after  = llvm::BasicBlock::Create(ctx_, "nblk.after", cfn);
        llvm::Value* h      = b_.CreateLoad(ptr_ty, sym(block_head_gv_));
        b_.CreateCondBr(b_.CreateICmpNE(h, llvm::ConstantPointerNull::get(ptr_ty)), run, after);
        b_.SetInsertPoint(run);
        b_.CreateStore(llvm::ConstantPointerNull::get(ptr_ty), sym(block_head_gv_)); // empty chain for next instant
        auto*        cty    = llvm::FunctionType::get(b_.getVoidTy(), { ptr_ty }, false);
        llvm::Value* commit = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(nba_desc_ty(), h, 0));
        b_.CreateCall(cty, commit, { h });
        b_.CreateBr(after);
        b_.SetInsertPoint(after);
    }
    if (!array_nba_sigs_.empty() || !agg_nba_sigs_.empty() || !handle_nba_sigs_.empty() ||
        !string_nba_sigs_.empty()) {
        for (const Signal sig : array_nba_sigs_) {
            emit_array_commit(sig, state);
        }
        for (const Signal sig : agg_nba_sigs_) {
            emit_agg_array_commit(sig, state);
        }
        for (const Signal sig : handle_nba_sigs_) {
            emit_handle_whole_commit(sig);
        }
        for (const Signal sig : string_nba_sigs_) {
            emit_string_whole_commit(sig);
        }
        // No per-element index in the runtime queue: touch the whole range; the flush diff suppresses unchanged.
        if (uses_vcd) {
            for (const Signal sig : array_nba_sigs_) {
                if (vcd_index_[static_cast<uint32_t>(sig)] < 0 || slot_of(sig).vif_rec) {
                    continue; // a vif member touched its own index per record
                }
                auto* fn     = b_.GetInsertBlock()->getParent();
                auto* svc    = llvm::BasicBlock::Create(ctx_, "vcd.arr.svc", fn);
                auto* nextbb = llvm::BasicBlock::Create(ctx_, "vcd.arr.next", fn);
                // Nonzero record count == the array took writes this instant
                // (records are not reset until nba_arr_reset below).
                auto* dirty  = b_.CreateCall(RUNTIME_FN(rt_nba_arr_count), { b_.getInt32(arr_idx(sig)) });
                b_.CreateCondBr(b_.CreateICmpNE(dirty, b_.getInt32(0)), svc, nextbb);
                b_.SetInsertPoint(svc);
                vcd_touch_array(sig);
                b_.CreateBr(nextbb);
                b_.SetInsertPoint(nextbb);
            }
        }
        b_.CreateCall(RUNTIME_FN(rt_nba_arr_reset), {});
    }
    // Deferred nonblocking intra-assignment stores that fired this instant:
    // each site commits its ready records (last fire wins), wakes readers,
    // and returns the records to its pool.
    if (!intra_nba_sigs_.empty()) {
        for (const Signal sig : intra_nba_sigs_) {
            emit_intra_commit(sig);
        }
    }
    // Nonblocking event triggers (`->> e`, LRM 15.5.1): for each pending
    // event, stamp the trigger time and wake its Any-edge waiters, then
    // clear the flag. Done in the NBA region so the wake lands after this
    // instant's nonblocking updates; the caller's loop-back then drains the
    // woken waiters.
    if (design_uses_nb_events_) {
        emit_event_pend_drain(wheel);
    }
    emit_trace_nba_pass(false, region);
}

// Header layout (fields 0-5): rt_timer, idx (routes fire), seq, count (#d vs @e countdown), epoch (inertial).
// Tail layout: scalar { iMM, [iW z], [iW mask] }; array { same, ptr mm_ptr, [ptr z_ptr] };
// aggregate { ptr dst, i32 nbytes, [i32 pad], [maxb x i8] payload, [maxb x i8] mask }.
// An array element or aggregate leaf carries the destination pointer resolved at execution time (LRM 9.4.5).
uint32_t Backend::intra_idx(Signal sig) const {
    const auto it = std::find(intra_nba_sigs_.begin(), intra_nba_sigs_.end(), sig);
    return static_cast<uint32_t>(it - intra_nba_sigs_.begin());
}

bool Backend::is_intra_target(Signal sig) const {
    return std::find(intra_nba_sigs_.begin(), intra_nba_sigs_.end(), sig) != intra_nba_sigs_.end();
}

// Until the delay elapses, the record may hold the only reference to the object it carries (LRM 9.4.5).
bool Backend::intra_rec_rooted(const SignalSlot& s) {
    return (s.is_agg || s.is_array) && queries_.reaches_class_handle(s.ir_type);
}

// A pad aligns the payload so the collector can scan the handle at a word boundary (intra_agg_payload).
uint32_t Backend::intra_agg_payload(const SignalSlot& s) {
    return intra_rec_rooted(s) ? 9 : 8;
}

llvm::StructType* Backend::intra_rec_ty(const SignalSlot& s) {
    auto*                    ptr = raw_ptr_ty();
    auto*                    i32 = b_.getInt32Ty();
    auto*                    i64 = b_.getInt64Ty();
    std::vector<llvm::Type*> f   = { ptr, ptr, i32, i32, i32, i64 };
    if (s.is_agg) {
        auto* bytes = llvm::ArrayType::get(b_.getInt8Ty(), agg_max_leaf_bytes(s.ir_type));
        f.push_back(ptr);
        f.push_back(i32);
        if (intra_rec_rooted(s)) {
            f.push_back(i32);
        }
        f.push_back(bytes);
        if (s.intra_masked) {
            f.push_back(bytes);
        }
        if (s.intra_trigs > 1) {
            f.push_back(llvm::ArrayType::get(i32, s.intra_trigs)); // see below
        }
        return llvm::StructType::get(ctx_, f);
    }
    f.push_back(int_ty(s.four_state ? 2 * s.width : s.width));
    if (s.has_z) {
        f.push_back(int_ty(s.width));
    }
    if (s.intra_masked) {
        f.push_back(int_ty(s.width));
    }
    if (s.is_array || s.intra_ptr) {
        f.push_back(ptr);
        if (s.has_z) {
            f.push_back(ptr);
        }
        if (s.intra_ptr) {
            f.push_back(ptr);
        }
    }
    if (s.intra_trigs > 1) {
        // Trigger ids live in the record (not a constant global) because a trigger id is per-instance.
        f.push_back(llvm::ArrayType::get(i32, s.intra_trigs));
    }
    return llvm::StructType::get(ctx_, f);
}

uint32_t Backend::intra_rec_mask(const SignalSlot& s) const {
    return s.has_z ? 8 : 7;
}

uint32_t Backend::intra_rec_mm_ptr(const SignalSlot& s) const {
    return intra_rec_mask(s) + (s.intra_masked ? 1 : 0);
}

uint32_t Backend::intra_rec_z_ptr(const SignalSlot& s) const {
    return intra_rec_mm_ptr(s) + 1;
}

uint32_t Backend::intra_rec_ctx(const SignalSlot& s) const {
    return intra_rec_mm_ptr(s) + (s.has_z ? 2 : 1);
}

uint32_t Backend::intra_rec_trigs(const SignalSlot& s) {
    if (s.is_agg) {
        return intra_agg_payload(s) + (s.intra_masked ? 2 : 1);
    }
    uint32_t i = intra_rec_mm_ptr(s);
    if (s.is_array || s.intra_ptr) {
        i += s.has_z ? 2 : 1;
    }
    if (s.intra_ptr) {
        i += 1;
    }
    return i;
}

uint32_t Backend::arr_idx(Signal sig) const {
    const auto it = std::find(array_nba_sigs_.begin(), array_nba_sigs_.end(), sig);
    return static_cast<uint32_t>(it - array_nba_sigs_.begin());
}

llvm::StructType* Backend::arr_rec_ty(const SignalSlot& s) {
    auto*                    ptr  = raw_ptr_ty();
    std::vector<llvm::Type*> f    = { ptr, int_ty(s.four_state ? 2 * s.width : s.width) };
    if (s.has_z) {
        f.push_back(ptr);
        f.push_back(int_ty(s.width));
    }
    if (s.arr_masked) {
        f.push_back(int_ty(s.width));
    }
    if (s.vif_rec) {
        f.push_back(ptr);
    }
    return llvm::StructType::get(ctx_, f);
}

uint32_t Backend::arr_rec_z_ptr(const SignalSlot&) const {
    return 2;
}

uint32_t Backend::arr_rec_z_val(const SignalSlot&) const {
    return 3;
}

uint32_t Backend::arr_rec_mask(const SignalSlot& s) const {
    return s.has_z ? 4 : 2;
}

uint32_t Backend::arr_rec_ctx(const SignalSlot& s) const {
    return (s.has_z ? 4u : 2u) + (s.arr_masked ? 1u : 0u);
}

void Backend::lower_store(const LValue& lv, Plane rhs) {
    if (rhs.fp != nullptr) {
        rhs = real_to_planes(fp_of(rhs));
    }
    // LRM 11.5.1: runtime merges into the containing word.
    if (lv.wide_dyn) {
        wide_dyn_store(lv, rhs);
        return;
    }
    if (has_fast_path(lv)) {
        select_paths(lv.nest_valid, [&] { lower_store(plain_of(lv), rhs); }, [&] { lower_store(slow_of(lv), rhs); });
        return;
    }
    emit_encoding_check(rhs, lv.four_state, cur_inst_);

    if (!selects_whole(lv)) {
        if (const auto win = static_window(lv)) {
            store_window(lv, *win, lv_mm_ptr(lv), lv.has_z ? lv_z_ptr(lv) : nullptr, rhs);
            return;
        }
    }

    const uint32_t s_width = lv.store_width;
    llvm::Value*   mp      = lv_mm_ptr(lv);

    if (!lv.four_state) {
        llvm::Value* v = must_of(rhs, false);
        if (selects_whole(lv)) {
            b_.CreateStore(v, mp);
            return;
        }
        llvm::Value* old  = b_.CreateLoad(int_ty(s_width), mp);
        llvm::Value* mask = store_mask(lv, s_width);
        b_.CreateStore(merge_sel(old, v, lv, s_width, mask), mp);
        return;
    }


    // A never-z slot drops the RHS z plane (may-z analysis proved it zero).
    if (selects_whole(lv)) {
        b_.CreateStore(rhs.mm, mp);
        if (lv.has_z) {
            b_.CreateStore(rhs.z, lv_z_ptr(lv));
        }
        return;
    }

    llvm::Value* zp  = lv.has_z ? lv_z_ptr(lv) : nullptr;
    const Plane  old = { b_.CreateLoad(int_ty(2 * s_width), mp),
                         lv.has_z ? static_cast<llvm::Value*>(b_.CreateLoad(int_ty(s_width), zp))
                                  : zero(s_width) };
    llvm::Value* mask = store_mask(lv, s_width);
    llvm::Value* must = merge_sel(must_of(old, true), must_of(rhs, true), lv, s_width, mask);
    llvm::Value* may  = merge_sel(may_of(old, true), may_of(rhs, true), lv, s_width, mask);
    llvm::Value* z    = merge_sel(old.z, rhs.z, lv, s_width, mask);
    b_.CreateStore(packed(must, may, z).mm, mp);
    if (lv.has_z) {
        b_.CreateStore(z, zp);
    }
}

void Backend::lower_store_nb(const LValue& lv, Plane rhs) {
    emit_trace_nba(nullptr, trace_nba_of(lv, rhs, nba_hold_.force != NbaHold::no_hold), RT_TRACE_NBA_BLOCK);
    const SignalSlot& s  = slot_of(lv.sig);

    // Runtime-path aggregate NBA is rejected in nba_classify; this path is always static.
    if (lv.is_agg) {
        const int      k = agg_static_leaf_index(s, lv.agg_field_path);
        const AggLeaf& m = s.static_leaves[static_cast<uint32_t>(k)];
        if (!m.four_state) {
            b_.CreateStore(must_of(rhs, false), shadow_ptr(s, m.sh_mm_field));
        } else {
            const Plane& f = rhs;
            b_.CreateStore(f.mm, shadow_ptr(s, m.sh_mm_field));
            if (m.has_z) {
                b_.CreateStore(f.z, shadow_ptr(s, m.sh_z_field));
            }
        }
        block_register(lv.sig, leaf_set_mask(s, static_cast<uint32_t>(k)), /*dynamic=*/false);
        return;
    }

    // LRM 11.5.1: stage through rt_wide_ins; dirty mask uses same call.
    if (lv.wide_dyn) {
        wide_dyn_store_planes(lv, shadow_ptr(s, s.sh_mm_field),
                              s.has_z ? shadow_ptr(s, s.sh_z_field) : nullptr, s.width,
                              s.four_state, rhs);
        wide_dyn_stage_mask(lv, s);
        register_block_store(lv, s);
        return;
    }

    llvm::Value* mp = shadow_ptr(s, s.sh_mm_field);

    if (s.nba_partial && !selects_whole(lv)) {
        if (const auto win = static_window(lv)) {
            store_window(lv, *win, mp, s.has_z ? shadow_ptr(s, s.sh_z_field) : nullptr, rhs);
            if (s.nba_dyn) {
                set_bits(shadow_ptr(s, s.sh_mask_field), s.width, win->at, win->len);
            }
            register_block_store(lv, s);
            return;
        }
    }

    if (s.nba_partial && has_fast_path(lv)) {
        select_paths(
          lv.nest_valid, [&] { stage_partial(plain_of(lv), s, rhs); }, [&] { stage_partial(slow_of(lv), s, rhs); });
        register_block_store(lv, s);
        return;
    }

    if (!s.four_state) {
        if (!s.nba_partial) {
            b_.CreateStore(must_of(rhs, false), mp);
        } else {
            stage_partial(lv, s, rhs);
        }
        register_block_store(lv, s);
        return;
    }

    if (!s.nba_partial) {
        // RHS is already signal-width (frontend conversion); no mask needed.
        b_.CreateStore(rhs.mm, mp);
        if (s.has_z) {
            b_.CreateStore(rhs.z, shadow_ptr(s, s.sh_z_field));
        }
    } else {
        stage_partial(lv, s, rhs);
    }
    register_block_store(lv, s);
}

void Backend::stage_partial(const LValue& lv, const SignalSlot& s, Plane rhs) {
    llvm::Value* mp    = shadow_ptr(s, s.sh_mm_field);
    llvm::Value* bmask = store_mask(lv, s.width);
    if (!s.four_state) {
        llvm::Value* old = b_.CreateLoad(int_ty(s.width), mp);
        b_.CreateStore(merge_sel(old, must_of(rhs, false), lv, s.width, bmask), mp);
        stage_dyn_mask(s, bmask);
        return;
    }
    llvm::Value* zp   = s.has_z ? shadow_ptr(s, s.sh_z_field) : nullptr;
    const Plane  old  = { b_.CreateLoad(int_ty(2 * s.width), mp),
                          s.has_z ? static_cast<llvm::Value*>(b_.CreateLoad(int_ty(s.width), zp)) : zero(s.width) };
    llvm::Value* must = merge_sel(must_of(old, true), must_of(rhs, true), lv, s.width, bmask);
    llvm::Value* may  = merge_sel(may_of(old, true), may_of(rhs, true), lv, s.width, bmask);
    llvm::Value* z    = merge_sel(old.z, rhs.z, lv, s.width, bmask);
    b_.CreateStore(packed(must, may, z).mm, mp);
    if (s.has_z) {
        b_.CreateStore(z, zp);
    }
    stage_dyn_mask(s, bmask);
}

void Backend::stage_dyn_mask(const SignalSlot& s, llvm::Value* bmask) {
    if (!s.nba_dyn) {
        return;
    }
    llvm::Value* maskp = shadow_ptr(s, s.sh_mask_field);
    b_.CreateStore(b_.CreateOr(b_.CreateLoad(int_ty(s.width), maskp), bmask), maskp);
}

void Backend::wide_dyn_stage_mask(const LValue& lv, const SignalSlot& s) {
    if (!s.nba_dyn) {
        return; // A dynamic site always makes the signal nba_dyn; belt and braces.
    }
    wide_dyn_store_planes(lv, shadow_ptr(s, s.sh_mask_field), /*zp=*/nullptr, s.width,
                          /*four=*/false, two_val(ones(lv.width)));
}

// LRM 11.5.1: a select that hangs over its container writes only the bits inside.
// Precondition: site is static (constant bit_off).
llvm::APInt Backend::site_const_mask(const LValueInfo& lv, const SignalSlot& s) const {
    if (lv.width == s.width && is_zero_const(lv.bit_off)) {
        return llvm::APInt::getAllOnes(s.width);
    }
    if (const auto* m = llvm::dyn_cast_or_null<llvm::ConstantInt>(lv.range_mask)) {
        return m->getValue();
    }
    const int64_t lsb = llvm::cast<llvm::ConstantInt>(lv.bit_off)->getSExtValue();
    const int64_t lo  = std::max<int64_t>(lsb, 0);
    const int64_t hi  = std::min<int64_t>(lsb + lv.width, s.width);
    return lo < hi ? llvm::APInt::getBitsSet(s.width, static_cast<unsigned>(lo), static_cast<unsigned>(hi))
                   : llvm::APInt(s.width, 0);
}

int Backend::agg_static_leaf_index(const SignalSlot& s, const std::vector<uint32_t>& fpath) const {
    for (uint32_t k = 0; k < s.static_leaves.size(); ++k) {
        if (s.static_leaves[k].path == fpath) {
            return static_cast<int>(k);
        }
    }
    return -1;
}

llvm::APInt Backend::leaf_set_mask(const SignalSlot& s, uint32_t leaf) const {
    llvm::APInt m(static_cast<uint32_t>(s.static_leaves.size()), 0);
    m.setBit(leaf);
    return m;
}

void Backend::register_block_store(const LValueInfo& lv, const SignalSlot& s) {
    if (s.nba_dyn) {
        block_register(lv.sig, llvm::APInt(s.width, 0), /*dynamic=*/true);
    } else {
        block_register(lv.sig, site_const_mask(lv, s), /*dynamic=*/false);
    }
}

uint32_t Backend::agg_buf_idx(Signal sig) const {
    const auto it = std::find(agg_nba_sigs_.begin(), agg_nba_sigs_.end(), sig);
    return static_cast<uint32_t>(array_nba_sigs_.size()) +
           static_cast<uint32_t>(it - agg_nba_sigs_.begin());
}

uint32_t Backend::handle_nba_slot(Signal sig) const {
    const auto it = std::find(handle_nba_sigs_.begin(), handle_nba_sigs_.end(), sig);
    return static_cast<uint32_t>(it - handle_nba_sigs_.begin());
}

uint32_t Backend::handle_buf_idx(Signal sig) const {
    return static_cast<uint32_t>(array_nba_sigs_.size() + agg_nba_sigs_.size()) +
           handle_nba_slot(sig);
}

// Deferred whole-container NBA record: { ptr dest_handle, <handle slot> staged [, ptr ctx] }.
llvm::StructType* Backend::handle_rec_ty(Signal sig) {
    llvm::Type* staged = handle_slot_ty(handle_nba_types_[handle_nba_slot(sig)]);
    if (slot_of(sig).vif_rec) {
        return llvm::StructType::get(ctx_, { raw_ptr_ty(), staged, raw_ptr_ty() });
    }
    return llvm::StructType::get(ctx_, { raw_ptr_ty(), staged });
}

void Backend::emit_handle_move(llvm::Value* dst, llvm::Value* src, Ref type) {
    if (is_assoc_type(type)) {
        b_.CreateCall(RUNTIME_FN(rt_assoc_move), { dst, src, elem_ops_global(type) });
        return;
    }
    b_.CreateCall(is_queue_type(type) ? RUNTIME_FN(rt_queue_move) : RUNTIME_FN(rt_dynarr_move),
                  { dst, src, elem_ops_global(type) });
}

void Backend::emit_handle_whole_nba(Index i) {
    const auto&       p    = ir_->payload(i).op_extra;
    const auto        qa   = ir_->extra_data<QueueArg>(p.extra);
    const Guarded&    dlv  = lvalue_of(p.op);
    assert(dlv.gc_owner == nullptr && "a whole-container NBA targets a signal");
    emit_gc_container_barrier(dlv);
    auto*             rt   = handle_rec_ty(dlv.sig);
    const auto        strd = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value*      rec  = b_.CreateCall(RUNTIME_FN(rt_nba_arr_slot),
                                           { handle_id_value(dlv.sig), b_.getInt32(strd) });
    b_.CreateAlignedStore(lv_handle_ptr(dlv, HandleUse::Place), b_.CreateStructGEP(rt, rec, 0), llvm::Align{ 1 });
    llvm::Value* staged = b_.CreateStructGEP(rt, rec, 1);
    const auto   hsz    = env_->llmod.getDataLayout().getTypeAllocSize(handle_slot_ty(qa.queue_type));
    b_.CreateMemSet(staged, b_.getInt8(0), b_.getInt64(hsz), llvm::MaybeAlign{ 1 });
    const auto qbound = is_queue_type(qa.queue_type) ? std::get<Type>(mod_.pool.get(qa.queue_type)).left : 0;
    emit_handle_assign(staged, lv_handle_ptr(lvalue_of(qa.arg), HandleUse::Read), qa.queue_type, loc_text(i),
                       queue_site_name(dlv, qbound));
    if (slot_of(dlv.sig).vif_rec) {
        b_.CreateAlignedStore(
          record_ptr(slot_of(dlv.sig), dlv.vif_ctx), b_.CreateStructGEP(rt, rec, 2), llvm::Align{ 1 });
    }
}

void Backend::emit_handle_whole_commit(Signal sig) {
    // Container type comes from the registration, not the signal: the signal may be an array of containers.
    const Ref      type = handle_nba_types_[handle_nba_slot(sig)];
    auto*          rt   = handle_rec_ty(sig);
    const auto     strd = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    auto*          i8   = b_.getInt8Ty();
    const uint32_t idx  = handle_buf_idx(sig);
    llvm::Value*   base  = b_.CreateCall(RUNTIME_FN(rt_nba_arr_base), { b_.getInt32(idx) });
    llvm::Value*   count = b_.CreateCall(RUNTIME_FN(rt_nba_arr_count), { b_.getInt32(idx) });

    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* head  = llvm::BasicBlock::Create(ctx_, "hnba.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "hnba.body", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "hnba.done", fn);
    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(head);
    b_.SetInsertPoint(head);
    auto* k = b_.CreatePHI(b_.getInt32Ty(), 2);
    k->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(k, count), body, done);
    b_.SetInsertPoint(body);
    llvm::Value* rec    = b_.CreateInBoundsGEP(i8, base, { b_.CreateMul(k, b_.getInt32(strd)) });
    llvm::Value* dest   = b_.CreateAlignedLoad(raw_ptr_ty(), b_.CreateStructGEP(rt, rec, 0), llvm::Align{ 1 });
    llvm::Value* staged = b_.CreateStructGEP(rt, rec, 1);
    emit_handle_move(dest, staged, type);
    const SignalSlot& s = slot_of(sig);
    if (s.vif_rec && signal_has_waiters(sig)) {
        CtxOverride ov(
          *this, b_.CreateAlignedLoad(raw_ptr_ty(), b_.CreateStructGEP(rt, rec, 2), llvm::Align{ 1 }), s.anchor);
        service_signal_container_mutation(sig);
    }
    k->addIncoming(b_.CreateAdd(k, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);
    b_.SetInsertPoint(done);

    if (!s.vif_rec && signal_has_waiters(sig)) {
        auto* svc  = llvm::BasicBlock::Create(ctx_, "hnba.svc", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "hnba.cont", fn);
        b_.CreateCondBr(b_.CreateICmpNE(count, b_.getInt32(0)), svc, cont);
        b_.SetInsertPoint(svc);
        service_signal_container_mutation(sig);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

uint32_t Backend::str_nba_slot(Signal sig) const {
    const auto it = std::find(string_nba_sigs_.begin(), string_nba_sigs_.end(), sig);
    return static_cast<uint32_t>(it - string_nba_sigs_.begin());
}

uint32_t Backend::str_buf_idx(Signal sig) const {
    return static_cast<uint32_t>(array_nba_sigs_.size() + agg_nba_sigs_.size() + handle_nba_sigs_.size()) +
           str_nba_slot(sig);
}

// Staged handle owns its value until the NBA commit (LRM 4.9.4 sample-now / commit-later).
llvm::StructType* Backend::str_rec_ty() {
    return llvm::StructType::get(ctx_, { raw_ptr_ty(), str_slot_ty() });
}

// Reserved record is not zeroed; the staged handle is constructed before the deep copy.
void Backend::emit_string_whole_nba(const LValue& lv, Index rhs) {
    auto*        rt   = str_rec_ty();
    const auto   strd = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value* rec  = b_.CreateCall(RUNTIME_FN(rt_nba_arr_slot), { str_id_value(lv.sig), b_.getInt32(strd) });
    b_.CreateAlignedStore(lv_string_ptr(lv, StringUse::Place), b_.CreateStructGEP(rt, rec, 0), llvm::Align{ 1 });
    llvm::Value* staged = b_.CreateStructGEP(rt, rec, 1);
    emit_str_init(staged);
    b_.CreateCall(RUNTIME_FN(rt_string_assign),
                  { staged, str_of(rhs), alloc_site_global(SourceText{ .where = "<unknown>" }, "string") });
}

// rt_string_move re-inits the staged handle. Wakes on content change (LRM 4.9.4).
void Backend::emit_string_whole_commit(Signal sig) {
    auto*          rt     = str_rec_ty();
    const auto     strd   = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    auto*          i8     = b_.getInt8Ty();
    const uint32_t idx    = str_buf_idx(sig);
    const bool     waited = signal_has_waiters(sig);
    llvm::Value*   base   = b_.CreateCall(RUNTIME_FN(rt_nba_arr_base), { b_.getInt32(idx) });
    llvm::Value*   count  = b_.CreateCall(RUNTIME_FN(rt_nba_arr_count), { b_.getInt32(idx) });

    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* head  = llvm::BasicBlock::Create(ctx_, "snba.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "snba.body", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "snba.done", fn);
    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(head);
    b_.SetInsertPoint(head);
    auto* k   = b_.CreatePHI(b_.getInt32Ty(), 2);
    auto* any = b_.CreatePHI(b_.getInt1Ty(), 2);
    k->addIncoming(b_.getInt32(0), entry);
    any->addIncoming(b_.getFalse(), entry);
    b_.CreateCondBr(b_.CreateICmpULT(k, count), body, done);
    b_.SetInsertPoint(body);
    llvm::Value* rec    = b_.CreateInBoundsGEP(i8, base, { b_.CreateMul(k, b_.getInt32(strd)) });
    llvm::Value* dest   = b_.CreateAlignedLoad(raw_ptr_ty(), b_.CreateStructGEP(rt, rec, 0), llvm::Align{ 1 });
    llvm::Value* staged = b_.CreateStructGEP(rt, rec, 1);
    llvm::Value* differs =
      waited ? b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_string_cmp), { dest, staged }), b_.getInt32(0)) : b_.getFalse();
    b_.CreateCall(RUNTIME_FN(rt_string_move), { dest, staged });
    k->addIncoming(b_.CreateAdd(k, b_.getInt32(1)), b_.GetInsertBlock());
    any->addIncoming(b_.CreateOr(any, differs), b_.GetInsertBlock());
    b_.CreateBr(head);
    b_.SetInsertPoint(done);

    if (waited) {
        auto* svc  = llvm::BasicBlock::Create(ctx_, "snba.svc", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "snba.cont", fn);
        b_.CreateCondBr(any, svc, cont);
        b_.SetInsertPoint(svc);
        service_signal_container_mutation(sig);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

uint32_t Backend::agg_max_leaf_bytes(Ref type) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        return agg_max_leaf_bytes(t.element);
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t m = 0;
        for (const Field& f : mod_.pool.struct_fields(t.fields_id)) {
            m = std::max(m, agg_max_leaf_bytes(f.type));
        }
        return m;
    }
    if (t.kind == Type::Kind::DynArray || t.kind == Type::Kind::Queue) {
        // A handle leaf is never a nonblocking target (frontend-guarded),
        // so it contributes nothing to the record payload size.
        return 0;
    }
    llvm::Type* slot = t.kind == Type::Kind::String ? static_cast<llvm::Type*>(str_slot_ty())
                                                    : agg_leaf_slot_ty(type);
    return static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(slot));
}

// Deferred aggregate-NBA record: { ptr dest_slot, i32 nbytes, [i32 pad,] [max x i8] payload [, mask] }.
// Pad aligns payload so a handle leaf is at a word boundary for the collector (same reason as intra_agg_payload).
bool Backend::agg_rec_rooted(const SignalSlot& s) {
    return queries_.reaches_class_handle(s.ir_type);
}

uint32_t Backend::agg_rec_payload(const SignalSlot& s) {
    return agg_rec_rooted(s) ? 3 : 2;
}

uint32_t Backend::agg_rec_ctx(const SignalSlot& s) {
    return agg_rec_payload(s) + 1 + (s.agg_masked ? 1 : 0);
}

llvm::StructType* Backend::agg_rec_ty(const SignalSlot& s) {
    const uint32_t maxb   = agg_max_leaf_bytes(s.ir_type);
    auto*          bytes  = llvm::ArrayType::get(b_.getInt8Ty(), maxb);
    std::vector<llvm::Type*> f{ raw_ptr_ty(), b_.getInt32Ty() };
    if (agg_rec_rooted(s)) {
        f.push_back(b_.getInt32Ty());
    }
    f.push_back(bytes);
    if (s.agg_masked) {
        f.push_back(bytes);
    }
    if (s.vif_rec) {
        f.push_back(raw_ptr_ty());
    }
    return llvm::StructType::get(ctx_, f);
}

// LRM 7.4.5: an invalid input returns the type's default; an invalid output writes nowhere.
// LRM 7.8.6: a read of an associative-array input must not create an entry.
llvm::Value* Backend::agg_arg_ptr(const Guarded& g, Ref type, ArgDir dir) {
    const Guarded r = g.is_assoc ? assoc_elem_lvalue(g, /*for_write=*/false) : g;
    emit_bounds_reports(r, /*is_write=*/dir != ArgDir::In);
    return dir == ArgDir::In ? agg_read_ptr(r, type) : agg_place_ptr(r, type);
}

llvm::Value* Backend::agg_slot_ptr(const LValue& lv) {
    if (lv.is_assoc) {
        throw BackendError{ "whole unpacked struct / array value of an associative "
                            "array in this context is not supported" };
    }
    std::vector<llvm::Value*> idx;
    idx.reserve(lv.agg_path.size() + 1);
    idx.push_back(b_.getInt32(0));
    for (llvm::Value* step : lv.agg_path) {
        idx.push_back(step);
    }
    return b_.CreateInBoundsGEP(lv.root_ty, lv.base, idx);
}

void Backend::emit_agg_nba(const LValue& lv, Plane rhs) {
    emit_trace_nba(nullptr, trace_nba_of(lv, rhs, false), RT_TRACE_NBA_AGG);
    const SignalSlot& s      = slot_of(lv.sig);
    const uint32_t    W      = lv.store_width;
    const llvm::Align a1{ 1 };
    auto*             i8     = b_.getInt8Ty();
    auto*             rt     = agg_rec_ty(s);
    const auto        stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value* rec = b_.CreateCall(RUNTIME_FN(rt_nba_arr_slot), { agg_id_value(lv.sig), b_.getInt32(stride) });
    b_.CreateAlignedStore(agg_slot_ptr(lv), b_.CreateStructGEP(rt, rec, 0), a1);
    const auto nbytes = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(lv.slot_ty));
    b_.CreateAlignedStore(b_.getInt32(nbytes), b_.CreateStructGEP(rt, rec, 1), a1);

    const uint32_t zoff = (lv.four_state && lv.has_z)
                            ? static_cast<uint32_t>(env_->llmod.getDataLayout().getStructLayout(lv.slot_ty)->getElementOffset(1))
                            : 0;
    auto put = [&](llvm::Value* region, llvm::Value* v, uint32_t off) {
        llvm::Value* p = off == 0 ? region : b_.CreateInBoundsGEP(i8, region, { b_.getInt32(off) });
        b_.CreateAlignedStore(v, p, a1);
    };

    llvm::Value* payload = b_.CreateStructGEP(rt, rec, agg_rec_payload(s));
    if (!lv.four_state) {
        put(payload, place_val(lv, must_of(rhs, false), W), 0);
    } else {
        const Plane& f = rhs;
        llvm::Value* mm = packed(place_val(lv, must_of(f, true), W), place_val(lv, may_of(f, true), W),
                                 place_val(lv, f.z, W)).mm;
        put(payload, mm, 0);
        if (lv.has_z) {
            put(payload, place_val(lv, f.z, W), zoff);
        }
    }
    if (s.agg_masked) {
        llvm::Value* mask   = store_mask(lv, W);
        llvm::Value* mask_p = b_.CreateStructGEP(rt, rec, agg_rec_payload(s) + 1);
        if (!lv.four_state) {
            put(mask_p, mask, 0);
        } else {
            put(mask_p, packed(mask, mask, zero(W)).mm, 0);
            if (lv.has_z) {
                put(mask_p, mask, zoff);
            }
        }
    }
    if (s.vif_rec) {
        // Resolution order: through a handle the instance it named, in a subroutine the formal-0 instance.
        llvm::Value* ctx = lv.vif_ctx;
        if (ctx == nullptr && ctx_override_for(s)) {
            ctx = ctx_override_;
        }
        if (ctx == nullptr) {
            ctx = ensure_ctx(anchors_[s.anchor]);
        }
        b_.CreateAlignedStore(ctx, b_.CreateStructGEP(rt, rec, agg_rec_ctx(s)), a1);
    }
}

void Backend::emit_agg_array_commit(Signal sig, llvm::Value* /*state*/) {
    const SignalSlot& s      = slot_of(sig);
    const uint32_t    idx    = agg_buf_idx(sig);
    auto*             rt     = agg_rec_ty(s);
    const auto        stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    auto*             i8     = b_.getInt8Ty();
    llvm::Value*      base   = b_.CreateCall(RUNTIME_FN(rt_nba_arr_base), { b_.getInt32(idx) });
    llvm::Value*      count  = b_.CreateCall(RUNTIME_FN(rt_nba_arr_count), { b_.getInt32(idx) });

    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* head  = llvm::BasicBlock::Create(ctx_, "aggnba.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "aggnba.body", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "aggnba.done", fn);
    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(head);
    b_.SetInsertPoint(head);
    auto* k = b_.CreatePHI(b_.getInt32Ty(), 2);
    k->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(k, count), body, done);
    b_.SetInsertPoint(body);
    llvm::Value* rec     = b_.CreateInBoundsGEP(i8, base, { b_.CreateMul(k, b_.getInt32(stride)) });
    llvm::Value* dest    = b_.CreateAlignedLoad(raw_ptr_ty(), b_.CreateStructGEP(rt, rec, 0), llvm::Align{ 1 });
    llvm::Value* nbytes  = b_.CreateAlignedLoad(b_.getInt32Ty(), b_.CreateStructGEP(rt, rec, 1), llvm::Align{ 1 });
    llvm::Value* payload = b_.CreateStructGEP(rt, rec, agg_rec_payload(s));
    if (!s.agg_masked) {
        b_.CreateMemCpy(dest, llvm::MaybeAlign{ 1 }, payload, llvm::MaybeAlign{ 1 }, nbytes);
    } else {
        llvm::Value* mask_r = b_.CreateStructGEP(rt, rec, agg_rec_payload(s) + 1);
        auto*        bh     = llvm::BasicBlock::Create(ctx_, "aggnba.bh", fn);
        auto*        bb     = llvm::BasicBlock::Create(ctx_, "aggnba.bb", fn);
        auto*        bd     = llvm::BasicBlock::Create(ctx_, "aggnba.bd", fn);
        auto*        pre    = b_.GetInsertBlock();
        b_.CreateBr(bh);
        b_.SetInsertPoint(bh);
        auto* j = b_.CreatePHI(b_.getInt32Ty(), 2);
        j->addIncoming(b_.getInt32(0), pre);
        b_.CreateCondBr(b_.CreateICmpULT(j, nbytes), bb, bd);
        b_.SetInsertPoint(bb);
        llvm::Value* dj  = b_.CreateInBoundsGEP(i8, dest, { j });
        llvm::Value* m   = b_.CreateLoad(i8, b_.CreateInBoundsGEP(i8, mask_r, { j }));
        llvm::Value* v   = b_.CreateLoad(i8, b_.CreateInBoundsGEP(i8, payload, { j }));
        llvm::Value* old = b_.CreateLoad(i8, dj);
        b_.CreateStore(b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(m)), b_.CreateAnd(v, m)), dj);
        j->addIncoming(b_.CreateAdd(j, b_.getInt32(1)), b_.GetInsertBlock());
        b_.CreateBr(bh);
        b_.SetInsertPoint(bd);
    }
    // vif member: wake per record (records may name different instances).
    if (s.vif_rec && signal_has_waiters(sig)) {
        llvm::Value* rec_ctx = b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(rt, rec, agg_rec_ctx(s)));
        CtxOverride  ov(*this, rec_ctx, s.anchor);
        service_any_waiters(sig);
    }
    k->addIncoming(b_.CreateAdd(k, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);
    b_.SetInsertPoint(done);

    if (!s.vif_rec && signal_has_waiters(sig)) {
        auto* svc  = llvm::BasicBlock::Create(ctx_, "aggnba.svc", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "aggnba.cont", fn);
        b_.CreateCondBr(b_.CreateICmpNE(count, b_.getInt32(0)), svc, cont);
        b_.SetInsertPoint(svc);
        service_any_waiters(sig);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

// LRM 7.4.5 / 11.5.1: caller opens the guard; no record for an out-of-bounds index.
void Backend::emit_array_nba(const LValue& lv, Plane rhs) {
    emit_trace_nba(nullptr, trace_nba_of(lv, rhs, arr_hold_.count(static_cast<uint32_t>(lv.sig)) != 0), RT_TRACE_NBA_ARRAY);
    const uint32_t    W = lv.store_width;
    const SignalSlot& s = slot_of(lv.sig);
    const llvm::Align a1{ 1 };

    // LRM 11.5.1: bounds-checked select restricts mask to in-range bits.
    llvm::Value* mask_w = s.arr_masked ? store_mask(lv, W) : nullptr;
    llvm::Value* mm_val;
    if (!s.four_state) {
        mm_val = place_val(lv, must_of(rhs, false), W); // iW
    } else {
        llvm::Value* must = place_val(lv, must_of(rhs, true), W);
        llvm::Value* may  = place_val(lv, may_of(rhs, true), W);
        llvm::Value* zval = place_val(lv, rhs.z, W);
        mm_val            = packed(must, may, zval).mm; // i2W: must | (may << W)
    }

    llvm::StructType* rt     = arr_rec_ty(s);
    const uint32_t    stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value*      rec    = b_.CreateCall(RUNTIME_FN(rt_nba_arr_slot), { arr_id_value(lv.sig), b_.getInt32(stride) });
    b_.CreateAlignedStore(lv_mm_ptr(lv), b_.CreateStructGEP(rt, rec, 0), a1);
    b_.CreateAlignedStore(mm_val, b_.CreateStructGEP(rt, rec, 1), a1);
    if (s.has_z) {
        b_.CreateAlignedStore(lv_z_ptr(lv), b_.CreateStructGEP(rt, rec, arr_rec_z_ptr(s)), a1);
        b_.CreateAlignedStore(place_val(lv, rhs.z, W), b_.CreateStructGEP(rt, rec, arr_rec_z_val(s)), a1);
    }
    if (s.arr_masked) {
        b_.CreateAlignedStore(mask_w, b_.CreateStructGEP(rt, rec, arr_rec_mask(s)), a1);
    }
    if (s.vif_rec) {
        b_.CreateAlignedStore(record_ptr(s, lv.vif_ctx), b_.CreateStructGEP(rt, rec, arr_rec_ctx(s)), a1);
    }
}

// Pack a freshly-sampled intra-assignment RHS into the record's mm form for a whole-scalar target.
llvm::Value* Backend::intra_pack_mm(const SignalSlot& s, Plane& rhs) {
    if (rhs.fp != nullptr) {
        rhs = real_to_planes(fp_of(rhs));
    }
    if (!s.four_state) {
        return must_of(rhs, false);
    }
    return rhs.mm;
}

void Backend::fill_intra_payload(const LValue& lv, Plane rhs, llvm::StructType* rt, llvm::Value* rec) {
    const SignalSlot& s = slot_of(lv.sig);
    if (rhs.fp != nullptr) {
        rhs = real_to_planes(fp_of(rhs));
    }
    if (lv.wide_dyn) {
        // TODO: runtime-offset select on a very wide vector cannot be encoded in the deferred record.
        throw BackendError{ "nonblocking intra-assignment timing on a runtime-offset "
                            "select of a very wide vector is not supported" };
    }
    if (s.is_agg) {
        fill_intra_agg_payload(lv, rhs, rt, rec);
        return;
    }
    const llvm::Align a1{ 1 }; // record lives in an unaligned pooled block
    const uint32_t    W = lv.store_width;
    llvm::Value* mm_val;
    if (!s.four_state) {
        mm_val = place_val(lv, must_of(rhs, false), W);
    } else {
        llvm::Value* must = place_val(lv, must_of(rhs, true), W);
        llvm::Value* may  = place_val(lv, may_of(rhs, true), W);
        llvm::Value* zval = place_val(lv, rhs.z, W);
        mm_val            = packed(must, may, zval).mm; // i2W: must | (may << W)
    }
    b_.CreateAlignedStore(mm_val, b_.CreateStructGEP(rt, rec, 6), a1);
    if (s.has_z) {
        b_.CreateAlignedStore(place_val(lv, rhs.z, W), b_.CreateStructGEP(rt, rec, 7), a1);
    }
    if (s.intra_masked) {
        b_.CreateAlignedStore(store_mask(lv, W), b_.CreateStructGEP(rt, rec, intra_rec_mask(s)), a1);
    }
    if (s.is_array || s.intra_ptr) {
        b_.CreateAlignedStore(lv_mm_ptr(lv), b_.CreateStructGEP(rt, rec, intra_rec_mm_ptr(s)), a1);
        if (s.has_z) {
            b_.CreateAlignedStore(lv_z_ptr(lv), b_.CreateStructGEP(rt, rec, intra_rec_z_ptr(s)), a1);
        }
    }
    if (s.intra_ptr) {
        // Resolved at statement execution (LRM 10.4.2). Same resolution order as emit_array_nba.
        b_.CreateAlignedStore(record_ptr(s, lv.vif_ctx), b_.CreateStructGEP(rt, rec, intra_rec_ctx(s)), a1);
    }
}

void Backend::fill_intra_agg_payload(const LValue& lv, Plane rhs, llvm::StructType* rt, llvm::Value* rec) {
    const SignalSlot& s  = slot_of(lv.sig);
    const uint32_t    W  = lv.store_width;
    const llvm::Align a1{ 1 };
    auto*             i8 = b_.getInt8Ty();
    b_.CreateAlignedStore(agg_slot_ptr(lv), b_.CreateStructGEP(rt, rec, 6), a1);
    const auto nbytes = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(lv.slot_ty));
    b_.CreateAlignedStore(b_.getInt32(nbytes), b_.CreateStructGEP(rt, rec, 7), a1);

    const uint32_t zoff =
      (lv.four_state && lv.has_z)
        ? static_cast<uint32_t>(
            env_->llmod.getDataLayout().getStructLayout(lv.slot_ty)->getElementOffset(1))
        : 0;
    auto put = [&](llvm::Value* region, llvm::Value* v, uint32_t off) {
        llvm::Value* p = off == 0 ? region : b_.CreateInBoundsGEP(i8, region, { b_.getInt32(off) });
        b_.CreateAlignedStore(v, p, a1);
    };
    llvm::Value* payload = b_.CreateStructGEP(rt, rec, intra_agg_payload(s));
    if (!lv.four_state) {
        put(payload, place_val(lv, must_of(rhs, false), W), 0);
    } else {
        const Plane& f = rhs;
        llvm::Value* mm = packed(place_val(lv, must_of(f, true), W), place_val(lv, may_of(f, true), W),
                                 place_val(lv, f.z, W))
                            .mm;
        put(payload, mm, 0);
        if (lv.has_z) {
            put(payload, place_val(lv, f.z, W), zoff);
        }
    }
    if (s.intra_masked) {
        llvm::Value* mask   = store_mask(lv, W);
        llvm::Value* mask_p = b_.CreateStructGEP(rt, rec, intra_agg_payload(s) + 1);
        if (!lv.four_state) {
            put(mask_p, mask, 0);
        } else {
            put(mask_p, packed(mask, mask, zero(W)).mm, 0);
            if (lv.has_z) {
                put(mask_p, mask, zoff);
            }
        }
    }
}

// LRM 7.4.5 / 11.5.1: caller opens the guard; no record for an out-of-bounds index.
void Backend::emit_intra_nba_arm(const LValue& lv, Plane rhs, llvm::Value* ticks, bool restates) {
    const SignalSlot& s      = slot_of(lv.sig);
    llvm::StructType* rt     = intra_rec_ty(s);
    const uint32_t    stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value*      idxv   = intra_id_value(lv.sig);

    llvm::Value* rec =
      b_.CreateCall(intra_rec_rooted(s) ? RUNTIME_FN(rt_intra_alloc_rooted) : RUNTIME_FN(rt_intra_alloc), { idxv, b_.getInt32(stride) });
    b_.CreateStore(idxv, b_.CreateStructGEP(rt, rec, 2)); // idx routes the fire
    fill_intra_payload(lv, rhs, rt, rec);
    const TraceNba traced = restates ? TraceNba{} : trace_nba_of(lv, rhs, false);

    // A zero delay cannot arm the wheel; link the record straight to the ready list.
    auto  schedule  = [&] {
        emit_trace_nba(rec, traced, RT_TRACE_NBA_TIMER, ticks);
        b_.CreateCall(RUNTIME_FN(rt_wheel_schedule_rel), { wheel_, rec, ticks, intra_cb_trampoline() });
    };
    auto immediate = [&] {
        emit_trace_nba(nullptr, traced, RT_TRACE_NBA_ZERO);
        b_.CreateCall(RUNTIME_FN(rt_intra_now), { rec });
    };

    if (const auto kind = peepholes::classify_zero_branch(ticks); kind != peepholes::ConstZeroBranch::Dynamic) {
        if (kind == peepholes::ConstZeroBranch::Zero) {
            immediate();
        } else {
            schedule();
        }
        return;
    }
    auto* zbb   = llvm::BasicBlock::Create(ctx_, "intra.zero", fn_);
    auto* nzbb  = llvm::BasicBlock::Create(ctx_, "intra.sched", fn_);
    auto* contb = llvm::BasicBlock::Create(ctx_, "intra.armed", fn_);
    b_.CreateCondBr(b_.CreateICmpEQ(ticks, b_.getInt64(0)), zbb, nzbb);
    b_.SetInsertPoint(zbb);
    immediate();
    b_.CreateBr(contb);
    b_.SetInsertPoint(nzbb);
    schedule();
    b_.CreateBr(contb);
    b_.SetInsertPoint(contb);
}

// A plain NBA to a signal that also takes timed writes: stages into the block shadow but the ready
// list commits after it, so this write would lose to waiting records. Copies onto the list behind them
// to preserve creation order (LRM 10.4.2, 15.5.1).
void Backend::emit_intra_nba_ordered(const LValue& lv, Plane rhs) {
    if (lv.wide_dyn) {
        // TODO: runtime-offset select of a very wide vector cannot be encoded in the deferred record.
        throw BackendError{ "nonblocking assignment to a runtime-offset select of a very wide "
                            "vector that also takes a timed nonblocking assignment is not "
                            "supported" };
    }
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* probe = llvm::BasicBlock::Create(ctx_, "intraord.probe", fn);
    auto* copy  = llvm::BasicBlock::Create(ctx_, "intraord.copy", fn);
    auto* cont  = llvm::BasicBlock::Create(ctx_, "intraord.cont", fn);
    b_.CreateCondBr(b_.CreateICmpNE(b_.CreateLoad(b_.getInt32Ty(), intra_total_gv()), b_.getInt32(0)), probe, cont);

    b_.SetInsertPoint(probe);
    llvm::Value* waiting =
      b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_intra_ready_count), { intra_id_value(lv.sig) }), b_.getInt32(0));
    b_.CreateCondBr(waiting, copy, cont);

    b_.SetInsertPoint(copy);
    emit_intra_nba_arm(lv, rhs, b_.getInt64(0), /*restates=*/true);
    b_.CreateBr(cont);

    b_.SetInsertPoint(cont);
}

// LRM 10.3.3: deschedule and re-arm on each change; stale records are dropped when they fire.
void Backend::emit_inertial_arm(const LValue& lv, Plane rhs, llvm::Value* ticks) {
    const SignalSlot& s      = slot_of(lv.sig);
    const llvm::Align a1{ 1 };
    llvm::StructType* rt     = intra_rec_ty(s);
    const uint32_t    stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value*      idxv   = intra_id_value(lv.sig);
    const uint32_t    W      = s.width;
    auto*             mmty   = int_ty(s.four_state ? 2 * W : W);
    auto*             zty    = int_ty(W);

    llvm::Value* mm_val;
    if (!s.four_state) {
        mm_val = must_of(rhs, false);
    } else {
        mm_val = rhs.mm; // i2W: must | (may << W)
    }
    llvm::Value* z_val = s.has_z ? rhs.z : nullptr;

    // Current net value (the "equals current LHS" compare).
    llvm::Value* cur_mm = b_.CreateLoad(mmty, lv_mm_ptr(lv));
    llvm::Value* cur_z  = s.has_z ? b_.CreateLoad(zty, lv_z_ptr(lv)) : nullptr;

    // `icmp eq` on register values, not memcmp: odd-width padding bits are unspecified in memory.
    // SmallVector avoids a lone-Type* constructor ambiguity in StructType::get.
    llvm::SmallVector<llvm::Type*, 2> buf_fields{ mmty };
    if (s.has_z) {
        buf_fields.push_back(zty);
    }
    llvm::StructType* buf_ty          = llvm::StructType::get(ctx_, buf_fields);
    const uint32_t    buf_bytes       = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(buf_ty));
    llvm::Value*      buf             = b_.CreateCall(RUNTIME_FN(rt_inertial_buf), { idxv, b_.getInt32(buf_bytes) });
    llvm::Value*      pend_mm_ptr     = b_.CreateStructGEP(buf_ty, buf, 0);
    llvm::Value*      pend_mm         = b_.CreateLoad(mmty, pend_mm_ptr);
    llvm::Value*      same_as_pending = b_.CreateICmpEQ(mm_val, pend_mm);
    llvm::Value*      same_as_cur     = b_.CreateICmpEQ(mm_val, cur_mm);
    llvm::Value*      pend_z_ptr      = nullptr;
    if (s.has_z) {
        pend_z_ptr          = b_.CreateStructGEP(buf_ty, buf, 1);
        llvm::Value* pend_z = b_.CreateLoad(zty, pend_z_ptr);
        same_as_pending     = b_.CreateAnd(same_as_pending, b_.CreateICmpEQ(z_val, pend_z));
        same_as_cur         = b_.CreateAnd(same_as_cur, b_.CreateICmpEQ(z_val, cur_z));
    }
    auto*        i32 = b_.getInt32Ty();
    llvm::Value* ep = b_.CreateCall(RUNTIME_FN(rt_inertial_decide),
                                    { idxv, b_.CreateZExt(same_as_pending, i32), b_.CreateZExt(same_as_cur, i32) });

    auto* armbb = llvm::BasicBlock::Create(ctx_, "inertial.arm", fn_);
    auto* contb = llvm::BasicBlock::Create(ctx_, "inertial.done", fn_);
    b_.CreateCondBr(b_.CreateICmpNE(ep, b_.getInt64(0)), armbb, contb);

    b_.SetInsertPoint(armbb);
    b_.CreateStore(mm_val, pend_mm_ptr);
    if (s.has_z) {
        b_.CreateStore(z_val, pend_z_ptr);
    }
    llvm::Value* rec = b_.CreateCall(RUNTIME_FN(rt_intra_alloc), { idxv, b_.getInt32(stride) });
    b_.CreateStore(idxv, b_.CreateStructGEP(rt, rec, 2)); // idx routes the fire
    b_.CreateAlignedStore(ep, b_.CreateStructGEP(rt, rec, 5), a1); // deschedule stamp
    // LRM 28.16: a delayed gate may have a bit-select lvalue, so the filler must handle both.
    fill_intra_payload(lv, rhs, rt, rec);
    emit_trace_inertial_arm(idxv, rec, ticks, ep);

    auto* nullp    = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    auto  schedule = [&] {
        b_.CreateCall(RUNTIME_FN(rt_wheel_schedule_rel), { wheel_, rec, ticks, inertial_cb_trampoline() });
    };
    auto immediate = [&] { b_.CreateCall(RUNTIME_FN(rt_inertial_cb), { rec, nullp }); };

    if (const auto kind = peepholes::classify_zero_branch(ticks); kind != peepholes::ConstZeroBranch::Dynamic) {
        if (kind == peepholes::ConstZeroBranch::Zero) {
            immediate();
        } else {
            schedule();
        }
        b_.CreateBr(contb);
    } else {
        auto* zbb  = llvm::BasicBlock::Create(ctx_, "inertial.zero", fn_);
        auto* nzbb = llvm::BasicBlock::Create(ctx_, "inertial.sched", fn_);
        b_.CreateCondBr(b_.CreateICmpEQ(ticks, b_.getInt64(0)), zbb, nzbb);
        b_.SetInsertPoint(zbb);
        immediate();
        b_.CreateBr(contb);
        b_.SetInsertPoint(nzbb);
        schedule();
        b_.CreateBr(contb);
    }
    b_.SetInsertPoint(contb);
}

// When the trigger edge fires, rt_intra_event_fire counts the record down and moves it to the ready list.
void Backend::emit_intra_event_arm(const LValue&                lv,
                                   Plane                        rhs,
                                   llvm::Value*                 count,
                                   llvm::ArrayRef<llvm::Value*> trig_ids,
                                   llvm::ArrayRef<TraceTrigger> traced) {
    const SignalSlot& s      = slot_of(lv.sig);
    llvm::StructType* rt     = intra_rec_ty(s);
    const uint32_t    stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value*      idxv   = intra_id_value(lv.sig);

    llvm::Value* rec =
      b_.CreateCall(intra_rec_rooted(s) ? RUNTIME_FN(rt_intra_alloc_rooted) : RUNTIME_FN(rt_intra_alloc), { idxv, b_.getInt32(stride) });
    b_.CreateStore(idxv, b_.CreateStructGEP(rt, rec, 2));
    b_.CreateStore(cast(count, 32, false), b_.CreateStructGEP(rt, rec, 4)); // event countdown
    fill_intra_payload(lv, rhs, rt, rec);
    emit_trace_nba(rec, trace_nba_of(lv, rhs, false), RT_TRACE_NBA_EVENT);
    emit_trace_nba_events(rec, cast(count, 32, false), traced);
    if (trig_ids.size() == 1) {
        b_.CreateCall(RUNTIME_FN(rt_intra_event_register), { trig_ids[0], rec });
        return;
    }
    // `@(a or b)`: the record goes on several trigger lists; the first edge to mature it removes it from
    // the others. Lazy removal is rejected: a freed record can be reused, so a stale pointer would
    // mature a different record early.
    auto* i32     = b_.getInt32Ty();
    auto* arr_ty  = llvm::ArrayType::get(i32, s.intra_trigs);
    auto* ids     = b_.CreateStructGEP(rt, rec, intra_rec_trigs(s));
    for (uint32_t k = 0; k < trig_ids.size(); ++k) {
        b_.CreateAlignedStore(trig_ids[k], b_.CreateConstInBoundsGEP2_32(arr_ty, ids, 0, k),
                              llvm::Align{ 1 });
    }
    b_.CreateCall(RUNTIME_FN(rt_intra_event_register_group),
                  { ids, b_.getInt32(static_cast<uint32_t>(trig_ids.size())), rec });
}

// Last-armed write to a bit wins (LRM 10.4.2). Array element's destination pointer travels in the record.
void Backend::emit_intra_commit(Signal sig) {
    assert(!share_active_ && "a whole-signal intra-assignment commit is code of root, never of a shared unit");
    const SignalSlot& s = slot_of(sig);
    if (s.is_agg) {
        emit_intra_agg_commit(sig);
        return;
    }
    const uint32_t    W    = s.width;
    auto*             i32  = b_.getInt32Ty();
    auto*             ptr  = raw_ptr_ty();
    auto*             mmty = int_ty(s.four_state ? 2 * W : W);
    auto*             zty  = int_ty(W);
    auto*             rt   = intra_rec_ty(s);
    const llvm::Align a1{ 1 };
    const uint32_t    idx  = intra_idx(sig);
    const llvm::Align mm_al = env_->llmod.getDataLayout().getABITypeAlign(mmty);
    const llvm::Align z_al  = env_->llmod.getDataLayout().getABITypeAlign(zty);

    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* run   = llvm::BasicBlock::Create(ctx_, "intra.run", fn);
    auto* head  = llvm::BasicBlock::Create(ctx_, "intra.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "intra.body", fn);
    auto* after = llvm::BasicBlock::Create(ctx_, "intra.after", fn);
    auto* skip  = llvm::BasicBlock::Create(ctx_, "intra.skip", fn);

    llvm::Value* n = b_.CreateCall(RUNTIME_FN(rt_intra_ready_count), { b_.getInt32(idx) });
    b_.CreateCondBr(b_.CreateICmpNE(n, b_.getInt32(0)), run, skip);

    b_.SetInsertPoint(run);
    llvm::Value* base    = b_.CreateCall(RUNTIME_FN(rt_intra_ready_base), { b_.getInt32(idx) });
    llvm::Value* live_mm = nullptr;
    llvm::Value* live_z  = nullptr;
    llvm::Value* old_mm  = nullptr;
    llvm::Value* old_z   = nullptr;
    if (!s.is_array && !s.intra_ptr) {
        llvm::Value* live = storage_ptr(s);
        live_mm           = b_.CreateStructGEP(s.slot_ty, live, 0);
        live_z            = s.has_z ? b_.CreateStructGEP(s.slot_ty, live, 1) : nullptr;
        old_mm            = b_.CreateAlignedLoad(mmty, live_mm, mm_al);
        old_z             = s.has_z ? b_.CreateAlignedLoad(zty, live_z, z_al) : nullptr;
    }
    auto* pre = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    auto* i = b_.CreatePHI(i32, 2);
    i->addIncoming(b_.getInt32(0), pre);
    b_.CreateCondBr(b_.CreateICmpULT(i, n), body, after);

    b_.SetInsertPoint(body);
    // A wake inside this loop can push onto the list; re-read base per record.
    llvm::Value* rec_base = s.intra_ptr ? b_.CreateCall(RUNTIME_FN(rt_intra_ready_base), { b_.getInt32(idx) }) : base;
    llvm::Value* recp     = b_.CreateLoad(ptr, b_.CreateInBoundsGEP(ptr, rec_base, i));
    llvm::Value* dst_mm = live_mm;
    llvm::Value* dst_z  = live_z;
    if (s.is_array || s.intra_ptr) {
        dst_mm = b_.CreateAlignedLoad(ptr, b_.CreateStructGEP(rt, recp, intra_rec_mm_ptr(s)), a1);
        dst_z  = s.has_z
                   ? b_.CreateAlignedLoad(ptr, b_.CreateStructGEP(rt, recp, intra_rec_z_ptr(s)), a1)
                   : nullptr;
    }
    // Per-record wake for a vif member (records may land in different instances).
    llvm::Value* rec_old_mm =
      s.intra_ptr ? b_.CreateAlignedLoad(mmty, dst_mm, mm_al) : nullptr;
    llvm::Value* rec_old_z =
      (s.intra_ptr && s.has_z) ? b_.CreateAlignedLoad(zty, dst_z, z_al) : nullptr;
    llvm::Value* mm_val = b_.CreateAlignedLoad(mmty, b_.CreateStructGEP(rt, recp, 6), a1);
    llvm::Value* mask   = nullptr;
    if (s.intra_masked) {
        mask               = b_.CreateAlignedLoad(zty, b_.CreateStructGEP(rt, recp, intra_rec_mask(s)), a1);
        llvm::Value* mask2 = !s.four_state ? mask
                                           : b_.CreateOr(b_.CreateZExt(mask, mmty),
                                                         b_.CreateShl(b_.CreateZExt(mask, mmty),
                                                                      llvm::ConstantInt::get(mmty, W)));
        llvm::Value* old   = b_.CreateAlignedLoad(mmty, dst_mm, mm_al);
        b_.CreateAlignedStore(
          b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(mask2)), b_.CreateAnd(mm_val, mask2)), dst_mm,
          mm_al);
    } else {
        b_.CreateAlignedStore(mm_val, dst_mm, mm_al);
    }
    if (s.has_z) {
        llvm::Value* z_val = b_.CreateAlignedLoad(zty, b_.CreateStructGEP(rt, recp, 7), a1);
        if (s.intra_masked) {
            llvm::Value* old = b_.CreateAlignedLoad(zty, dst_z, z_al);
            b_.CreateAlignedStore(
              b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(mask)), b_.CreateAnd(z_val, mask)), dst_z,
              z_al);
        } else {
            b_.CreateAlignedStore(z_val, dst_z, z_al);
        }
    }
    if (s.intra_ptr) {
        llvm::Value* new_mm  = b_.CreateAlignedLoad(mmty, dst_mm, mm_al);
        llvm::Value* new_z   = s.has_z ? b_.CreateAlignedLoad(zty, dst_z, z_al) : nullptr;
        llvm::Value* rec_ctx = b_.CreateAlignedLoad(ptr, b_.CreateStructGEP(rt, recp, intra_rec_ctx(s)), a1);
        CtxOverride  ov(*this, rec_ctx, s.anchor);
        service_wait_queue(sig, rec_old_mm, new_mm, rec_old_z, new_z, RT_TRACE_CHG_COMMIT);
        vcd_touch_signal(sig);
    }
    i->addIncoming(b_.CreateAdd(i, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);

    b_.SetInsertPoint(after);
    if (s.intra_ptr) {
    } else if (s.is_array) {
        // Edge semantics rejected for array elements; wake level-only.
        if (signal_has_waiters(sig)) {
            service_any_waiters(sig);
        }
        vcd_touch_array(sig);
    } else {
        if (signal_has_waiters(sig)) {
            llvm::Value* new_mm = b_.CreateAlignedLoad(mmty, live_mm, mm_al);
            llvm::Value* new_z  = s.has_z ? b_.CreateAlignedLoad(zty, live_z, z_al) : nullptr;
            service_wait_queue(sig, old_mm, new_mm, old_z, new_z, RT_TRACE_CHG_COMMIT);
        }
        vcd_touch_signal(sig);
    }
    // Only the n records this commit applied are released; the wake above can release its own records.
    b_.CreateCall(intra_rec_rooted(s) ? RUNTIME_FN(rt_intra_release_rooted) : RUNTIME_FN(rt_intra_release), { b_.getInt32(idx), n });
    b_.CreateBr(skip);

    b_.SetInsertPoint(skip);
}

void Backend::emit_intra_agg_commit(Signal sig) {
    const SignalSlot& s   = slot_of(sig);
    auto*             i32 = b_.getInt32Ty();
    auto*             i8  = b_.getInt8Ty();
    auto*             ptr = raw_ptr_ty();
    auto*             rt  = intra_rec_ty(s);
    const llvm::Align a1{ 1 };
    const uint32_t    idx = intra_idx(sig);

    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* run   = llvm::BasicBlock::Create(ctx_, "intraagg.run", fn);
    auto* head  = llvm::BasicBlock::Create(ctx_, "intraagg.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "intraagg.body", fn);
    auto* after = llvm::BasicBlock::Create(ctx_, "intraagg.after", fn);
    auto* skip  = llvm::BasicBlock::Create(ctx_, "intraagg.skip", fn);

    llvm::Value* n = b_.CreateCall(RUNTIME_FN(rt_intra_ready_count), { b_.getInt32(idx) });
    b_.CreateCondBr(b_.CreateICmpNE(n, b_.getInt32(0)), run, skip);

    b_.SetInsertPoint(run);
    llvm::Value* base = b_.CreateCall(RUNTIME_FN(rt_intra_ready_base), { b_.getInt32(idx) });
    auto*        pre  = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    auto* k = b_.CreatePHI(i32, 2);
    k->addIncoming(b_.getInt32(0), pre);
    b_.CreateCondBr(b_.CreateICmpULT(k, n), body, after);

    b_.SetInsertPoint(body);
    llvm::Value* recp    = b_.CreateLoad(ptr, b_.CreateInBoundsGEP(ptr, base, k));
    llvm::Value* dest    = b_.CreateAlignedLoad(ptr, b_.CreateStructGEP(rt, recp, 6), a1);
    llvm::Value* nbytes  = b_.CreateAlignedLoad(i32, b_.CreateStructGEP(rt, recp, 7), a1);
    llvm::Value* payload = b_.CreateStructGEP(rt, recp, intra_agg_payload(s));
    if (!s.intra_masked) {
        b_.CreateMemCpy(dest, llvm::MaybeAlign{ 1 }, payload, llvm::MaybeAlign{ 1 }, nbytes);
    } else {
        // Byte-wise masked read-modify-write: dest[j] = (dest[j] & ~m) | (val[j] & m).
        // Width-agnostic -- a mask byte of 0 leaves dest[j] unchanged, so an
        // unselected bit (or a garbage padding byte gating dest padding) is a
        // no-op.
        llvm::Value* mask_r = b_.CreateStructGEP(rt, recp, intra_agg_payload(s) + 1);
        auto*        bh     = llvm::BasicBlock::Create(ctx_, "intraagg.bh", fn);
        auto*        bb     = llvm::BasicBlock::Create(ctx_, "intraagg.bb", fn);
        auto*        bd     = llvm::BasicBlock::Create(ctx_, "intraagg.bd", fn);
        auto*        bpre   = b_.GetInsertBlock();
        b_.CreateBr(bh);
        b_.SetInsertPoint(bh);
        auto* j = b_.CreatePHI(i32, 2);
        j->addIncoming(b_.getInt32(0), bpre);
        b_.CreateCondBr(b_.CreateICmpULT(j, nbytes), bb, bd);
        b_.SetInsertPoint(bb);
        llvm::Value* dj  = b_.CreateInBoundsGEP(i8, dest, { j });
        llvm::Value* m   = b_.CreateLoad(i8, b_.CreateInBoundsGEP(i8, mask_r, { j }));
        llvm::Value* v   = b_.CreateLoad(i8, b_.CreateInBoundsGEP(i8, payload, { j }));
        llvm::Value* old = b_.CreateLoad(i8, dj);
        b_.CreateStore(b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(m)), b_.CreateAnd(v, m)), dj);
        j->addIncoming(b_.CreateAdd(j, b_.getInt32(1)), b_.GetInsertBlock());
        b_.CreateBr(bh);
        b_.SetInsertPoint(bd);
    }
    k->addIncoming(b_.CreateAdd(k, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);

    b_.SetInsertPoint(after);
    if (signal_has_waiters(sig)) {
        service_any_waiters(sig);
    }
    b_.CreateCall(intra_rec_rooted(s) ? RUNTIME_FN(rt_intra_release_rooted) : RUNTIME_FN(rt_intra_release), { b_.getInt32(idx), n });
    b_.CreateBr(skip);

    b_.SetInsertPoint(skip);
}

void Backend::emit_array_commit(Signal sig, llvm::Value* state) {
    (void)state;
    const SignalSlot& s      = slot_of(sig);
    const uint32_t    W      = s.width;
    auto*             i32    = b_.getInt32Ty();
    auto*             ptr    = raw_ptr_ty();
    auto*             i8     = b_.getInt8Ty();
    auto*             mmty   = int_ty(s.four_state ? 2 * W : W);
    auto*             zty    = int_ty(W);
    auto*             rt     = arr_rec_ty(s);
    const uint32_t    stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    const llvm::Align a1{ 1 };
    // Design state is rt_alloc'd (64-byte aligned); element words meet ABI alignment.
    const llvm::Align mm_al  = env_->llmod.getDataLayout().getABITypeAlign(mmty);
    const llvm::Align z_al   = env_->llmod.getDataLayout().getABITypeAlign(zty);

    llvm::Value* n    = b_.CreateCall(RUNTIME_FN(rt_nba_arr_count), { b_.getInt32(arr_idx(sig)) });
    llvm::Value* base = b_.CreateCall(RUNTIME_FN(rt_nba_arr_base), { b_.getInt32(arr_idx(sig)) });
    auto*        fn    = b_.GetInsertBlock()->getParent();
    auto*        head  = llvm::BasicBlock::Create(ctx_, "arr.head", fn);
    auto*        body  = llvm::BasicBlock::Create(ctx_, "arr.body", fn);
    auto*        done  = llvm::BasicBlock::Create(ctx_, "arr.done", fn);
    auto*        entry = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(i32, 2);
    idx->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(idx, n), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* recp   = b_.CreateInBoundsGEP(i8, base, b_.CreateMul(idx, b_.getInt32(stride)));
    // LRM 10.6.2: a force or assign active now drops this record, as the block commit does.
    llvm::BasicBlock* next = nullptr;
    if (const auto h = arr_hold_.find(static_cast<uint32_t>(sig)); h != arr_hold_.end()) {
        const auto same_instance = [&](Signal state) {
            return state == NbaHold::no_hold || slot_of(state).anchor == s.anchor;
        };
        if (!same_instance(h->second.force) || !same_instance(h->second.assign)) {
            throw BackendError{ "internal: a member's force state is not in the member's instance" };
        }
        llvm::Value* held = nullptr;
        {
            CtxOverride hov(*this, b_.CreateLoad(ptr, b_.CreateStructGEP(rt, recp, arr_rec_ctx(s))), s.anchor);
            held = nba_hold_active(h->second);
        }
        auto* go = llvm::BasicBlock::Create(ctx_, "arr.free", fn);
        next     = llvm::BasicBlock::Create(ctx_, "arr.next", fn);
        b_.CreateCondBr(held, next, go);
        b_.SetInsertPoint(go);
    }
    llvm::Value* mm_ptr = b_.CreateLoad(ptr, b_.CreateStructGEP(rt, recp, 0));
    llvm::Value* mm_val = b_.CreateAlignedLoad(mmty, b_.CreateStructGEP(rt, recp, 1), a1);
    // vif member: snapshot before the store; wakes per record (records may land in different instances).
    llvm::Value* old_mm = s.vif_rec ? b_.CreateAlignedLoad(mmty, mm_ptr, mm_al) : nullptr;
    llvm::Value* old_z  = nullptr;
    llvm::Value* mask   = nullptr;
    if (s.arr_masked) {
        mask = b_.CreateAlignedLoad(zty, b_.CreateStructGEP(rt, recp, arr_rec_mask(s)), a1);
        llvm::Value* mask2 = !s.four_state ? mask
                                           : b_.CreateOr(b_.CreateZExt(mask, mmty),
                                                         b_.CreateShl(b_.CreateZExt(mask, mmty),
                                                                      llvm::ConstantInt::get(mmty, W)));
        llvm::Value* old   = b_.CreateAlignedLoad(mmty, mm_ptr, mm_al);
        b_.CreateAlignedStore(
          b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(mask2)), b_.CreateAnd(mm_val, mask2)), mm_ptr, mm_al);
    } else {
        b_.CreateAlignedStore(mm_val, mm_ptr, mm_al);
    }
    llvm::Value* new_z = nullptr;
    if (s.has_z) {
        llvm::Value* z_ptr = b_.CreateLoad(ptr, b_.CreateStructGEP(rt, recp, arr_rec_z_ptr(s)));
        llvm::Value* z_val = b_.CreateAlignedLoad(zty, b_.CreateStructGEP(rt, recp, arr_rec_z_val(s)), a1);
        if (s.vif_rec) {
            old_z = b_.CreateAlignedLoad(zty, z_ptr, z_al);
        }
        if (s.arr_masked) {
            llvm::Value* old = b_.CreateAlignedLoad(zty, z_ptr, z_al);
            b_.CreateAlignedStore(
              b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(mask)), b_.CreateAnd(z_val, mask)), z_ptr, z_al);
        } else {
            b_.CreateAlignedStore(z_val, z_ptr, z_al);
        }
    }
    if (s.vif_rec) {
        llvm::Value* new_mm = b_.CreateAlignedLoad(mmty, mm_ptr, mm_al);
        if (s.has_z) {
            llvm::Value* z_ptr =
              b_.CreateLoad(ptr, b_.CreateStructGEP(rt, recp, arr_rec_z_ptr(s)));
            new_z = b_.CreateAlignedLoad(zty, z_ptr, z_al);
        }
        llvm::Value* rec_ctx = b_.CreateLoad(ptr, b_.CreateStructGEP(rt, recp, arr_rec_ctx(s)));
        CtxOverride  ov(*this, rec_ctx, s.anchor);
        service_wait_queue(sig, old_mm, new_mm, old_z, new_z, RT_TRACE_CHG_COMMIT);
        vcd_touch_signal(sig);
    }
    if (next != nullptr) {
        b_.CreateBr(next);
        b_.SetInsertPoint(next);
    }
    idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);

    b_.SetInsertPoint(done);
    // vif member already woke per record.
    if (!s.vif_rec && signal_has_waiters(sig)) {
        auto* svc  = llvm::BasicBlock::Create(ctx_, "arr.svc", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "arr.svc.cont", fn);
        b_.CreateCondBr(b_.CreateICmpNE(n, b_.getInt32(0)), svc, cont);
        b_.SetInsertPoint(svc);
        service_any_waiters(sig);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

} // namespace clotho::ir::backend
