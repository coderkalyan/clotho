// Stores: blocking and nonblocking stores, classification, staging and commit.

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

void DesignEmitter::nba_classify_ir(const Ir& ir) {
    const auto is_event = [&](Signal sig) { return mod_.signal(sig).is_event; };
    for (size_t k = 0; k < ir.inst_count(); ++k) {
        const auto idx = static_cast<Index>(k);
        if (const std::optional<Write> w = write_form_of(ir, idx)) {
            if (w->when == WriteWhen::Inertial) {
                const Index root = lvalue_root(ir, w->place).root;
                assert(ir.tag(root) == Inst::Tag::Signal && "a continuous assignment drives a signal");
                const Signal sig = ir.payload(root).signal;
                if (!std::ranges::contains(inertial_sigs_, sig)) {
                    inertial_sigs_.push_back(sig);
                }
            } else if (w->when == WriteWhen::NbaOn) {
                const auto trigs = ir.intra_trigs(w->triggers);
                design_uses_event_triggers_ =
                  design_uses_event_triggers_ || std::ranges::any_of(trigs, is_event, &IntraTrigger::signal);
            }
            continue;
        }
        switch (ir.tag(idx)) {
            case Inst::Tag::EventTriggerNbEvent:
                design_uses_event_triggers_ =
                  design_uses_event_triggers_ ||
                  is_event(ir.extra_data<EventDetachInfo>(ir.payload(idx).op_extra.extra).signal);
                [[fallthrough]];
            case Inst::Tag::EventTriggerNb:
            case Inst::Tag::EventTriggerNbDelayed:
                design_uses_nb_events_ = true;
                uses_nba_log_          = true;
                break;
            default:
                break;
        }
    }
}

void DesignEmitter::nba_classify() {
    // An edge that releases something has an id even when no process waits for it.
    trigger_id_.assign(mod_.signals().size(), { -1, -1, -1 });
    for (uint32_t s = 0; s < trigger_id_.size(); ++s) {
        for (uint32_t e = 0; e < 3; ++e) {
            if (facts_.releasing_edges[s][e]) {
                trigger_id_[s][e] = static_cast<int32_t>(n_triggers_++);
            }
        }
    }
    for (const Process& p : mod_.processes()) {
        nba_classify_ir(p.ir);
    }
    for (uint32_t i = 0; i < mod_.function_count(); ++i) {
        nba_classify_ir(mod_.function(static_cast<FunctionId>(i)).ir);
    }
    // Instances that run one code have the same fields in their records.
    for (const std::vector<Signal>& set : facts_.unit_twins) {
        const auto inertial = [&](Signal sig) { return std::ranges::contains(inertial_sigs_, sig); };
        if (std::ranges::any_of(set, inertial)) {
            std::ranges::copy_if(set, std::back_inserter(inertial_sigs_), std::not_fn(inertial));
        }
    }
}

void DesignEmitter::build_nba_state() {
    // Declared up front; body is emitted post-lowering by finalize_block_nba.
    if (std::ranges::any_of(slots_, [](const SignalSlot& s) { return !s.shadow.empty(); })) {
        auto* fnty = llvm::FunctionType::get(llvm::Type::getVoidTy(ctx_), { llvm::Type::getInt32Ty(ctx_) }, false);
        nba_block_enqueue_fn_ =
          llvm::Function::Create(fnty, llvm::Function::InternalLinkage, "clotho.nba_block_enqueue", env_->llmod);
    }
}

// Keyed on the current insert block, so fused members sharing one block coalesce into a single enqueue.
void BodyEmitter::block_register(Signal sig, const BlockLeaf& leaf, const ForceState& hold) {
    LoweredBody& body     = design_.recording();
    const bool   in_group = own_anchor_ != SignalSlot::no_anchor;
    // Enqueue call emitted once at the first store; runs unconditionally because same-epoch stores are co-executed.
    if (cur_block_epoch_ != static_cast<int64_t>(cur_seg_epoch_)) {
        cur_block_       = static_cast<uint32_t>(body.blocks.size());
        cur_block_epoch_ = static_cast<int64_t>(cur_seg_epoch_);
        body.blocks.push_back({});
        body.blocks.back().anchor = own_anchor_;
        llvm::Value* id           = nullptr;
        if (in_group) {
            const RecordPart part  = in_subroutine() ? RecordPart::SubroutineBlock : RecordPart::Block;
            const uint32_t   k     = in_subroutine() ? cur_sub_ordinal_ : own_ordinal_;
            body.first_block_field = design_.record_layout(own_anchor_).field(part, k);
            id                     = b_.CreateAdd(ctx_field(own_anchor_, part, k), b_.getInt32(cur_block_));
        } else {
            // Only its instance runs it: `keep` registers its blocks next.
            id = b_.getInt32(static_cast<uint32_t>(design_.block_commits_.size()) + cur_block_);
        }
        b_.CreateCall(design_.sym(design_.nba_block_enqueue_fn_), { id });
    }
    std::vector<BlockSig>& sigs = body.blocks[cur_block_].sigs;
    auto it = std::find_if(sigs.begin(), sigs.end(), [&](const BlockSig& b) { return b.sig == sig; });
    if (it == sigs.end()) {
        sigs.push_back({ sig, { leaf }, hold });
        return;
    }
    // Writes to one signal in a block agree on the hold, which the signal alone decides
    // (ir::hold_of): no write by an override is nonblocking.
    if (it->hold != hold) {
        internal_error("internal: held and unheld nonblocking writes to one signal in one block");
    }
    const auto at = std::ranges::lower_bound(it->leaves, leaf.leaf, {}, &BlockLeaf::leaf);
    if (at == it->leaves.end() || at->leaf != leaf.leaf) {
        it->leaves.insert(at, leaf);
    } else {
        at->mask |= leaf.mask;
    }
}

llvm::Constant* Emitter::block_not_queued() {
    return llvm::ConstantExpr::getIntToPtr(llvm::ConstantInt::get(llvm::Type::getInt64Ty(ctx_), 1),
                                           llvm::PointerType::getUnqual(ctx_));
}

llvm::StructType* Emitter::nba_desc_ty() {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    return llvm::StructType::get(ctx_, { ptr, ptr, ptr });
}

void BodyEmitter::emit_block_commit_tail(llvm::Value* desc) {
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

void DesignEmitter::emit_nba_commits(LoweredBody& body) {
    const std::string name = body.fn->getName().str();
    for (size_t b = 0; b < body.blocks.size(); ++b) {
        BodyEmitter(*this).emit_block_commit_fn(body.blocks[b], name + ".nba" + std::to_string(b));
    }
    for (size_t k = 0; k < body.logged.size(); ++k) {
        LogCommit& log = body.logged[k];
        log.fn->setName(name + ".log" + std::to_string(k));
        if (BodyEmitter(*this).log_wake(log) == BodyEmitter::LogWake::Pass) {
            log.wake = llvm::Function::Create(llvm::FunctionType::get(b_.getVoidTy(), { raw_ptr_ty() }, false),
                                              llvm::Function::InternalLinkage,
                                              log.fn->getName() + ".wake",
                                              env_->llmod);
            BodyEmitter(*this).emit_log_wake_fn(log);
        }
        BodyEmitter(*this).emit_log_commit_fn(log);
    }
}

// Code of the writer's unit: each instance of a unit shares this function with its own descriptor.
void BodyEmitter::emit_block_commit_fn(BlockCommit& block, const std::string& name) {
    auto* voidty = llvm::Type::getVoidTy(ctx_);
    auto* ptr    = llvm::PointerType::getUnqual(ctx_);
    auto* fnty   = llvm::FunctionType::get(voidty, { ptr }, false);
    auto* fn     = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, name, env_->llmod);
    fn->getArg(0)->setName("desc");
    block.fn = fn;

    fn_         = fn;
    state_      = design_.sym(design_.state_global_);
    own_anchor_ = block.anchor;
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn));
    if (block.anchor != SignalSlot::no_anchor) {
        own_ctx_ = b_.CreateLoad(ptr, b_.CreateStructGEP(nba_desc_ty(), fn->getArg(0), 1), "rec");
    }
    emit_block_commit_body(block);
    emit_block_commit_tail(fn->getArg(0));
}

// The one update a nonblocking commit performs. LRM 9.4.2: it is an event only if the value
// changed, which the bytes of a slot do not tell, as those outside its planes have no value.
BodyEmitter::LeafChange BodyEmitter::update_leaf(const LeafShape&  shape,
                                                 const LeafPlanes& live,
                                                 const LeafPlanes& staged,
                                                 llvm::Value*      mask) {
    const uint32_t W    = shape.width;
    auto*          mmty = int_ty(shape.four_state ? 2 * W : W);
    auto*          zty  = int_ty(W);
    const auto     at   = [](const LeafPlanes& p, llvm::Type* plane) {
        return p.packed ? llvm::Align{ 1 } : llvm::Align(integer_extent(plane->getIntegerBitWidth()).align);
    };
    const auto update = [&](llvm::Value* old, llvm::Value* to, llvm::Value* from, llvm::Value* bits) {
        llvm::Value* v = b_.CreateAlignedLoad(old->getType(), from, at(staged, old->getType()));
        if (bits != nullptr) {
            v = b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(bits)), b_.CreateAnd(v, bits));
        }
        b_.CreateAlignedStore(v, to, at(live, old->getType()));
        return v;
    };
    LeafChange c;
    c.old_mm = b_.CreateAlignedLoad(mmty, live.mm, at(live, mmty));
    // A 4-state word holds the must and the may plane, so each bit of the mask selects two.
    llvm::Value* mm_mask = mask;
    if (mask != nullptr && shape.four_state) {
        llvm::Value* wide = b_.CreateZExt(mask, mmty);
        mm_mask           = b_.CreateOr(wide, b_.CreateShl(wide, llvm::ConstantInt::get(mmty, W)));
    }
    c.new_mm = update(c.old_mm, live.mm, staged.mm, mm_mask);
    if (shape.has_z) {
        c.old_z = b_.CreateAlignedLoad(zty, live.z, at(live, zty));
        c.new_z = update(c.old_z, live.z, staged.z, mask);
    }
    return c;
}

llvm::Value* BodyEmitter::differs(const LeafChange& c) {
    llvm::Value* mm = b_.CreateICmpNE(c.old_mm, c.new_mm);
    return c.old_z == nullptr ? mm : b_.CreateOr(mm, b_.CreateICmpNE(c.old_z, c.new_z));
}

// update_leaf for one that needs only whether the value changed. `mask_at` is where a record holds
// the mask, or null.
llvm::Value* BodyEmitter::update_changes(const LeafShape&  shape,
                                         const LeafPlanes& live,
                                         const LeafPlanes& staged,
                                         llvm::Value*      mask_at) {
    static constexpr uint32_t max_inline_bits = 4096;
    if (shape.width <= max_inline_bits) {
        return differs(update_leaf(
          shape,
          live,
          staged,
          mask_at == nullptr ? nullptr : b_.CreateAlignedLoad(int_ty(shape.width), mask_at, llvm::Align{ 1 })));
    }
    llvm::Value* const mask  = mask_at == nullptr ? llvm::ConstantPointerNull::get(raw_ptr_ty()) : mask_at;
    const auto         plane = [&](llvm::Value* to, llvm::Value* from, uint32_t planes) {
        return b_.CreateCall(RUNTIME_FN(rt_wide_update),
                             { to, from, mask, b_.getInt32(shape.width), b_.getInt32(planes) });
    };
    llvm::Value* changed = plane(live.mm, staged.mm, shape.four_state ? 2 : 1);
    if (shape.has_z) {
        changed = b_.CreateOr(changed, plane(live.z, staged.z, 1));
    }
    return b_.CreateICmpNE(changed, b_.getInt32(0));
}

BodyEmitter::LeafPlanes BodyEmitter::planes_at(const LeafShape& shape, llvm::Value* slot, bool packed) {
    return { .mm     = b_.CreateStructGEP(shape.slot_ty, slot, 0),
             .z      = shape.has_z ? b_.CreateStructGEP(shape.slot_ty, slot, 1) : nullptr,
             .packed = packed };
}

// Moves the bits of one leaf that the block wrote from the shadow to the variable.
BodyEmitter::LeafChange BodyEmitter::commit_leaf(const SignalSlot& s, const BlockLeaf& written) {
    const ShadowLeaf& m    = s.shadow_leaf(written.leaf);
    auto*             zty  = int_ty(m.width);
    llvm::Value*      live = storage_ptr(s);
    if (!m.path.empty()) {
        std::vector<llvm::Value*> idx{ b_.getInt32(0) };
        for (const uint32_t element : m.path) {
            idx.push_back(b_.getInt32(element));
        }
        live = b_.CreateInBoundsGEP(s.storage_ty, live, idx);
    }
    const LeafPlanes staged{ .mm = shadow_ptr(s, m.mm_field), .z = m.has_z ? shadow_ptr(s, m.z_field) : nullptr };
    // The mask is a compile-time immediate unless some write of the leaf selects bits at run time.
    llvm::Value*     mask = m.run_time_bits ? static_cast<llvm::Value*>(b_.CreateLoad(zty, shadow_ptr(s, m.mask_field)))
                                            : static_cast<llvm::Value*>(llvm::ConstantInt::get(zty, written.mask));
    const LeafChange c    = update_leaf(m, planes_at(m, live), staged, mask);
    if (m.run_time_bits) {
        b_.CreateStore(zero(m.width), shadow_ptr(s, m.mask_field)); // clear for next instant
    }
    return c;
}

// A wait on a struct is for a change of any member, so the leaves of one wake it together.
void BodyEmitter::commit_struct(const BlockSig& bs) {
    const bool   waited  = design_.signal_has_waiters(bs.sig);
    llvm::Value* changed = b_.getFalse();
    for (const BlockLeaf& leaf : bs.leaves) {
        const LeafChange c = commit_leaf(design_.slot_of(bs.sig), leaf);
        if (waited) {
            changed = b_.CreateOr(changed, differs(c));
        }
    }
    if (waited) {
        service_level_change(bs.sig, changed);
    }
}

// No loop per signal; uses compile-time slot/shadow offsets.
void BodyEmitter::emit_block_commit_body(const BlockCommit& block) {
    for (const BlockSig& bs : block.sigs) {
        const SignalSlot& s = design_.slot_of(bs.sig);
        if (s.is_agg) {
            assert(!bs.hold.holdable() && "a force target is never an unpacked aggregate");
            commit_struct(bs);
            continue;
        }
        assert(bs.leaves.size() == 1 && "a packed variable is one leaf");
        // LRM 10.6.2: a force or procedural assign active now overrides the update.
        llvm::BasicBlock* after_hold = nullptr;
        if (bs.hold.holdable()) {
            auto* fn     = b_.GetInsertBlock()->getParent();
            auto* commit = llvm::BasicBlock::Create(ctx_, "nba.free", fn);
            auto* held   = llvm::BasicBlock::Create(ctx_, "nba.held", fn);
            after_hold   = llvm::BasicBlock::Create(ctx_, "nba.next", fn);
            b_.CreateCondBr(hold_active(bs.hold), held, commit);
            b_.SetInsertPoint(held);
            if (const ShadowLeaf& m = s.shadow_leaf(bs.leaves.front().leaf); m.run_time_bits) {
                b_.CreateStore(zero(m.width), shadow_ptr(s, m.mask_field));
            }
            b_.CreateBr(after_hold);
            b_.SetInsertPoint(commit);
        }
        const LeafChange c = commit_leaf(s, bs.leaves.front());
        // The wake a blocking store to this signal makes (edge facts, the buckets of
        // its instance's record, `<= @e` triggers), then its dump-var touch, which
        // the Any bucket's scan may carry (service_wait_queue).
        const int32_t fold = design_.design_uses_vcd_ && !design_.slot_of(bs.sig).is_array ? design_.vcd_index_[static_cast<uint32_t>(bs.sig)]
                                                                            : -1;
        // Mark a dumped scalar target dirty in the VCD set. Commit is
        // unconditional, so a no-change commit over-touches; the flush diff
        // suppresses it.
        if (!service_wait_queue(bs.sig, c.old_mm, c.new_mm, c.old_z, c.new_z, RT_TRACE_CHG_COMMIT, fold)) {
            vcd_touch_signal(bs.sig);
        }
        if (after_hold != nullptr) {
            b_.CreateBr(after_hold);
            b_.SetInsertPoint(after_hold);
        }
    }
}

// Whether a state of `hold` is nonzero, reading through the writer's binding when the state lives
// in another instance.
llvm::Value* BodyEmitter::hold_active(const ForceState& hold) {
    const auto nonzero = [&](Signal sig) {
        const SignalSlot& g = design_.slot_of(sig);
        if (g.four_state) {
            internal_error("internal: a force or assign state signal is 4-state");
        }
        // Code of an instance reaches another instance's state only as one of its imports, which
        // partition declares for the writes that the design holds then.
        if (own_anchor_ != SignalSlot::no_anchor && g.anchor != own_anchor_ && g.anchor != SignalSlot::no_anchor &&
            !ctx_override_for(g) && !design_.tree_[own_anchor_].extern_at.contains(static_cast<uint32_t>(sig))) {
            internal_error("internal: a force state that the writer has no binding for");
        }
        llvm::Value* v = b_.CreateLoad(int_ty(g.width), b_.CreateStructGEP(g.slot_ty, storage_ptr(g), 0));
        return b_.CreateICmpNE(v, zero(g.width));
    };
    llvm::Value* active = nonzero(hold.force_site);
    if (hold.assign_site != kNoSignal) {
        active = b_.CreateOr(active, nonzero(hold.assign_site));
    }
    return active;
}

// LRM 10.6.2: a blocking write of a variable that a force or a procedural assign holds does not
// update it. A nonblocking one is tested by its commit, when it updates.
void BodyEmitter::unless_held(Index i, llvm::function_ref<void()> update) {
    const std::optional<Hold> hold = mod_.hold_of(*ir_, i);
    if (!hold) {
        update();
        return;
    }
    llvm::Value* active = nullptr;
    {
        // Through a virtual interface handle, the states are of the instance it names.
        const Guarded& root = path_root(hold->root);
        CtxOverride    ov(*this, root.vif_ctx, design_.lvalue_ctx_anchor(root));
        active = hold_active(hold->state);
    }
    auto* free = llvm::BasicBlock::Create(ctx_, "write.free", fn_);
    auto* held = llvm::BasicBlock::Create(ctx_, "write.held", fn_);
    auto* done = llvm::BasicBlock::Create(ctx_, "write.done", fn_);
    tag_site(b_.CreateCondBr(active, held, free), i);

    b_.SetInsertPoint(free);
    emit_feedback_probe(i, feedback::ProbeKind::Edge, 0);
    // A write that may not run shares no block commit with those around it.
    ++cur_seg_epoch_;
    update();
    ++cur_seg_epoch_;
    branch_to(done);

    b_.SetInsertPoint(held);
    emit_feedback_probe(i, feedback::ProbeKind::Edge, 1);
    branch_to(done);

    b_.SetInsertPoint(done);
}

ForceState Emitter::held_states(const Ir& ir, Index i) const {
    const std::optional<Hold> hold  = mod_.hold_of(ir, i);
    ForceState                state = hold ? hold->state : ForceState{};
    // Only the states that a write tests: code that instances share binds no other.
    state.releases = kNoSignal;
    return state;
}

void BodyEmitter::finalize_block_nba() {
    own_anchor_ = SignalSlot::no_anchor;
    if (design_.nba_block_enqueue_fn_ == nullptr) {
        return;
    }
    auto*       ptr     = llvm::PointerType::getUnqual(ctx_);
    auto*       nullp   = llvm::ConstantPointerNull::get(ptr);
    auto*       desc_ty = nba_desc_ty();
    std::vector<llvm::Constant*> descs;
    for (const BlockCommit& bc : design_.block_commits_) {
        assert(bc.fn != nullptr && "every block's commit function is emitted with the lowering that registered it");
        llvm::Constant* rec = bc.anchor != SignalSlot::no_anchor
                                ? static_cast<llvm::Constant*>(design_.ensure_ctx(bc.anchor))
                                : static_cast<llvm::Constant*>(nullp);
        descs.push_back(llvm::ConstantStruct::get(desc_ty, { design_.sym(bc.fn), rec, block_not_queued() }));
    }
    if (descs.empty()) {
        descs.push_back(llvm::ConstantAggregateZero::get(desc_ty));
    }
    design_.nba_blocks_ty_ = llvm::ArrayType::get(desc_ty, descs.size());
    design_.nba_blocks_gv_ = new llvm::GlobalVariable(env_->llmod, design_.nba_blocks_ty_, false, llvm::GlobalValue::InternalLinkage,
                                              llvm::ConstantArray::get(design_.nba_blocks_ty_, descs), "clotho.nba_blocks");
    design_.block_head_gv_ = new llvm::GlobalVariable(env_->llmod, ptr, false, llvm::GlobalValue::InternalLinkage,
                                              llvm::ConstantPointerNull::get(ptr), "clotho.nba_block_head");

    auto* entry = llvm::BasicBlock::Create(ctx_, "entry", design_.nba_block_enqueue_fn_);
    auto* push  = llvm::BasicBlock::Create(ctx_, "push", design_.nba_block_enqueue_fn_);
    auto* done  = llvm::BasicBlock::Create(ctx_, "done", design_.nba_block_enqueue_fn_);
    LlvmBuilder       tb(entry);
    llvm::Value*      id    = design_.nba_block_enqueue_fn_->getArg(0);
    llvm::Value*      desc  = tb.CreateInBoundsGEP(design_.nba_blocks_ty_, design_.sym(design_.nba_blocks_gv_), { tb.getInt32(0), id });
    llvm::Value*      nextp = tb.CreateStructGEP(desc_ty, desc, 2);
    tb.CreateCondBr(tb.CreateICmpEQ(tb.CreateLoad(ptr, nextp), block_not_queued()), push, done);
    tb.SetInsertPoint(push);
    tb.CreateStore(tb.CreateLoad(ptr, design_.sym(design_.block_head_gv_)), nextp);
    tb.CreateStore(desc, design_.sym(design_.block_head_gv_));
    tb.CreateBr(done);
    tb.SetInsertPoint(done);
    tb.CreateRetVoid();
}


// Each check is consumed by emit_nba_commit, so calling again reports only what staged since
// the last commit. This lets the Re-NBA region reuse both paths.
llvm::Value* BodyEmitter::emit_nba_any_staged() {
    auto*        ptr_ty = llvm::PointerType::getUnqual(ctx_);
    llvm::Value* any    = b_.getFalse();
    if (design_.uses_nba_log_) {
        any = b_.CreateOr(any,
                          b_.CreateICmpNE(b_.CreateLoad(ptr_ty, nba_log_field<&rt_nba_log_state::at>()),
                                          b_.CreateLoad(ptr_ty, nba_log_field<&rt_nba_log_state::start>())));
    }
    if (!design_.block_commits_.empty()) {
        any = b_.CreateOr(any, b_.CreateICmpNE(b_.CreateLoad(ptr_ty, design_.sym(design_.block_head_gv_)),
                                               llvm::ConstantPointerNull::get(ptr_ty)));
    }
    return any;
}

void BodyEmitter::emit_nba_commit(uint32_t region) {
    assert(design_.recording_ == nullptr && "the whole-design NBA commit is code of root, never of a shared unit");
    emit_trace_nba_pass(true, region);
    emit_event_net_hold(NetHold::Pass);
    auto*      ptr_ty   = llvm::PointerType::getUnqual(ctx_);
    // What the commits below release is for the next pass, after the processes they wake (LRM 4.5).
    llvm::Value* log_end = nullptr;
    llvm::Value* logged  = nullptr;
    if (design_.uses_nba_log_) {
        log_end = b_.CreateLoad(ptr_ty, nba_log_field<&rt_nba_log_state::at>());
        logged  = b_.CreateICmpNE(log_end, b_.CreateLoad(ptr_ty, nba_log_field<&rt_nba_log_state::start>()));
    }
    if (!design_.block_commits_.empty()) {
        auto*        cfn    = b_.GetInsertBlock()->getParent();
        auto*        run    = llvm::BasicBlock::Create(ctx_, "nblk.run", cfn);
        auto*        after  = llvm::BasicBlock::Create(ctx_, "nblk.after", cfn);
        llvm::Value* h      = b_.CreateLoad(ptr_ty, design_.sym(design_.block_head_gv_));
        b_.CreateCondBr(b_.CreateICmpNE(h, llvm::ConstantPointerNull::get(ptr_ty)), run, after);
        b_.SetInsertPoint(run);
        b_.CreateStore(llvm::ConstantPointerNull::get(ptr_ty), design_.sym(design_.block_head_gv_)); // empty chain for next instant
        auto*        cty    = llvm::FunctionType::get(b_.getVoidTy(), { ptr_ty }, false);
        llvm::Value* commit = b_.CreateLoad(ptr_ty, b_.CreateStructGEP(nba_desc_ty(), h, 0));
        b_.CreateCall(cty, commit, { h });
        b_.CreateBr(after);
        b_.SetInsertPoint(after);
    }
    if (design_.uses_nba_log_) {
        auto* fn    = b_.GetInsertBlock()->getParent();
        auto* run   = llvm::BasicBlock::Create(ctx_, "nlog.run", fn);
        auto* after = llvm::BasicBlock::Create(ctx_, "nlog.after", fn);
        b_.CreateCondBr(logged, run, after);
        b_.SetInsertPoint(run);
        b_.CreateCall(RUNTIME_FN(rt_nba_commit), { log_end });
        b_.CreateBr(after);
        b_.SetInsertPoint(after);
    }
    emit_event_net_release(NetHold::Pass);
    emit_trace_nba_pass(false, region);
}

void BodyEmitter::lower_store(const LValue& lv, Plane rhs) {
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
        llvm::Value* v    = must_of(rhs, false);
        llvm::Value* old  = b_.CreateLoad(int_ty(s_width), mp);
        llvm::Value* mask = store_mask(lv, s_width);
        b_.CreateStore(merge_sel(old, v, lv, s_width, mask), mp);
        return;
    }

    // A never-z slot drops the RHS z plane (may-z analysis proved it zero).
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

void BodyEmitter::lower_store_nb(const LValue& lv, Plane rhs, uint32_t leaf, const ForceState& hold) {
    emit_trace_nba(nullptr, trace_nba_of(lv, rhs, hold.holdable()), RT_TRACE_NBA_BLOCK);
    const SignalSlot& s = design_.slot_of(lv.sig);
    const ShadowLeaf& m = s.shadow_leaf(leaf);
    assert(lv.store_width == m.width && lv.four_state == m.four_state && lv.has_z == m.has_z &&
           "the shadow has the planes of the leaf");
    stage_shadow(lv, s, m, rhs);
    block_register(lv.sig, { leaf, m.run_time_bits ? llvm::APInt(m.width, 0) : site_const_mask(lv, m.width) }, hold);
}

void BodyEmitter::stage_shadow(const LValue& lv, const SignalSlot& s, const ShadowLeaf& m, Plane rhs) {
    // LRM 11.5.1: stage through rt_wide_ins; dirty mask uses same call.
    if (lv.wide_dyn) {
        wide_dyn_store_planes(
          lv, shadow_ptr(s, m.mm_field), m.has_z ? shadow_ptr(s, m.z_field) : nullptr, m.width, m.four_state, rhs);
        wide_dyn_store_planes(lv,
                              shadow_ptr(s, m.mask_field),
                              /*zp=*/nullptr,
                              m.width,
                              /*four=*/false,
                              two_val(ones(lv.width)));
        return;
    }

    llvm::Value* mp = shadow_ptr(s, m.mm_field);
    if (!m.partial) {
        // RHS is already the leaf's width (frontend conversion); no mask needed.
        b_.CreateStore(m.four_state ? rhs.mm : must_of(rhs, false), mp);
        if (m.has_z) {
            b_.CreateStore(rhs.z, shadow_ptr(s, m.z_field));
        }
        return;
    }
    if (!selects_whole(lv)) {
        if (const auto win = static_window(lv)) {
            store_window(lv, *win, mp, m.has_z ? shadow_ptr(s, m.z_field) : nullptr, rhs);
            if (m.run_time_bits) {
                set_bits(shadow_ptr(s, m.mask_field), m.width, win->at, win->len);
            }
            return;
        }
    }
    if (has_fast_path(lv)) {
        select_paths(
          lv.nest_valid,
          [&] { stage_partial(plain_of(lv), s, m, rhs); },
          [&] { stage_partial(slow_of(lv), s, m, rhs); });
        return;
    }
    stage_partial(lv, s, m, rhs);
}

void BodyEmitter::stage_partial(const LValue& lv, const SignalSlot& s, const ShadowLeaf& m, Plane rhs) {
    const uint32_t W     = m.width;
    llvm::Value*   mp    = shadow_ptr(s, m.mm_field);
    llvm::Value*   bmask = store_mask(lv, W);
    if (!m.four_state) {
        llvm::Value* old = b_.CreateLoad(int_ty(W), mp);
        b_.CreateStore(merge_sel(old, must_of(rhs, false), lv, W, bmask), mp);
    } else {
        llvm::Value* zp   = m.has_z ? shadow_ptr(s, m.z_field) : nullptr;
        const Plane  old  = { b_.CreateLoad(int_ty(2 * W), mp),
                              m.has_z ? static_cast<llvm::Value*>(b_.CreateLoad(int_ty(W), zp)) : zero(W) };
        llvm::Value* must = merge_sel(must_of(old, true), must_of(rhs, true), lv, W, bmask);
        llvm::Value* may  = merge_sel(may_of(old, true), may_of(rhs, true), lv, W, bmask);
        llvm::Value* z    = merge_sel(old.z, rhs.z, lv, W, bmask);
        b_.CreateStore(packed(must, may, z).mm, mp);
        if (m.has_z) {
            b_.CreateStore(z, zp);
        }
    }
    if (m.run_time_bits) {
        llvm::Value* maskp = shadow_ptr(s, m.mask_field);
        b_.CreateStore(b_.CreateOr(b_.CreateLoad(int_ty(W), maskp), bmask), maskp);
    }
}

// LRM 11.5.1: a select that hangs over its container writes only the bits inside.
// Precondition: site is static (constant bit_off).
llvm::APInt Emitter::site_const_mask(const LValueInfo& lv, uint32_t width) const {
    if (const auto* m = llvm::dyn_cast_or_null<llvm::ConstantInt>(lv.range_mask)) {
        return m->getValue();
    }
    const int64_t lsb = llvm::cast<llvm::ConstantInt>(lv.bit_off)->getSExtValue();
    const int64_t lo  = std::max<int64_t>(lsb, 0);
    const int64_t hi  = std::min<int64_t>(lsb + lv.width, width);
    return lo < hi ? llvm::APInt::getBitsSet(width, static_cast<unsigned>(lo), static_cast<unsigned>(hi))
                   : llvm::APInt(width, 0);
}

// -- The log of nonblocking updates (rt_nba_rec) --
//
// A record is { kind, owner, address of the storage written, value[, mask of the bits written] }.

namespace {
// Its fields.
constexpr uint32_t log_kind  = 0;
constexpr uint32_t log_owner = 1;
constexpr uint32_t log_dest  = 2;
constexpr uint32_t log_value = 3;
constexpr uint32_t log_mask  = 4;
} // namespace

llvm::StructType* Emitter::log_rec_ty(const LogLeaf& leaf) {
    auto*                    ptr = raw_ptr_ty();
    std::vector<llvm::Type*> f{ ptr, ptr, ptr };
    switch (leaf.value) {
        case LogLeaf::Value::Bits:
            f.push_back(leaf.shape.slot_ty);
            break;
        case LogLeaf::Value::String:
            f.push_back(str_slot_ty());
            break;
        case LogLeaf::Value::Container:
            f.push_back(handle_slot_ty(leaf.type));
            break;
    }
    if (leaf.masked) {
        f.push_back(int_ty(leaf.shape.width));
    }
    return llvm::StructType::get(ctx_, f);
}

uint32_t Emitter::log_rec_size(const LogLeaf& leaf) {
    return static_cast<uint32_t>(llvm::alignTo(env_->llmod.getDataLayout().getTypeAllocSize(log_rec_ty(leaf)), 8));
}

// `leaf` with its kind, both of which the commit of the body's writes to `lv` learns of here.
Emitter::LogLeaf BodyEmitter::log_leaf(const LValueInfo& lv, LogLeaf leaf, const ForceState& hold) {
    std::vector<LogCommit>& logged    = design_.recording().logged;
    const bool              by_handle = written_by_handle(lv);
    auto                    log       = std::ranges::find_if(
      logged, [&](const LogCommit& l) { return l.sig == lv.sig && l.by_handle == by_handle && l.hold == hold; });
    if (log == logged.end()) {
        auto* ptr = raw_ptr_ty();
        auto* fn  = llvm::Function::Create(
          llvm::FunctionType::get(ptr, { ptr, ptr }, false), llvm::Function::InternalLinkage, "nba.log", env_->llmod);
        design_.uses_nba_log_ = true;
        log                   = logged.insert(
          logged.end(),
          LogCommit{
            .sig = lv.sig, .by_handle = by_handle, .hold = hold, .anchor = own_anchor_, .fn = fn, .leaves = {} });
    }
    if (const auto at = std::ranges::find_if(log->leaves, [&](const LogLeaf& l) { return l.same_records(leaf); });
        at != log->leaves.end()) {
        return *at;
    }
    using Value      = LogLeaf::Value;
    const bool owns  = leaf.value != Value::Bits;
    const bool roots = leaf.value != Value::String &&
                       design_.queries_->reaches_class_handle(owns ? leaf.type : design_.slot_of(lv.sig).ir_type);
    auto*      ty    = rt_mirror_literal<rt_nba_kind>();
    std::vector<llvm::Constant*> f(ty->getNumElements());
    for (uint32_t k = 0; k < f.size(); ++k) {
        f[k] = llvm::Constant::getNullValue(ty->getElementType(k));
    }
    f[rt_types::field_index<&rt_nba_kind::commit>] = log->fn;
    f[rt_types::field_index<&rt_nba_kind::size>]   = b_.getInt32(log_rec_size(leaf));
    f[rt_types::field_index<&rt_nba_kind::leaf>]   = b_.getInt32(static_cast<uint32_t>(log->leaves.size()));
    f[rt_types::field_index<&rt_nba_kind::roots>]  = b_.getInt32(!roots ? RT_NBA_NO_ROOTS
                                                                 : owns ? RT_NBA_CONTAINER
                                                                        : RT_NBA_WORDS);
    if (owns) {
        const llvm::StructLayout* layout = env_->llmod.getDataLayout().getStructLayout(log_rec_ty(leaf));
        f[rt_types::field_index<&rt_nba_kind::offset>] =
          b_.getInt32(static_cast<uint32_t>(layout->getElementOffset(log_value)));
        f[rt_types::field_index<&rt_nba_kind::ops>] = design_.elem_ops_for(leaf.type);
    }
    if (leaf.value == Value::Container) {
        f[rt_types::field_index<&rt_nba_kind::container_kind>] = b_.getInt32(gc_container_kind(leaf.type));
    }
    leaf.kind = new llvm::GlobalVariable(env_->llmod,
                                         ty,
                                         /*isConstant=*/true,
                                         llvm::GlobalValue::PrivateLinkage,
                                         llvm::ConstantStruct::get(ty, f),
                                         "nba.kind");
    log->leaves.push_back(leaf);
    return leaf;
}

// Room for a record at the end of the log.
llvm::Value* BodyEmitter::log_append(const LogLeaf& leaf) {
    auto*          ptr  = raw_ptr_ty();
    auto*          i64  = b_.getInt64Ty();
    const uint32_t size = log_rec_size(leaf);
    llvm::Value*   atp  = nba_log_field<&rt_nba_log_state::at>();
    llvm::Value*   at   = b_.CreateLoad(ptr, atp);
    llvm::Value*   end  = b_.CreateLoad(ptr, nba_log_field<&rt_nba_log_state::end>());
    llvm::Value*   room = b_.CreateSub(b_.CreatePtrToInt(end, i64), b_.CreatePtrToInt(at, i64));
    auto*          fn   = b_.GetInsertBlock()->getParent();
    auto*          fits = llvm::BasicBlock::Create(ctx_, "log.fits", fn);
    auto*          grow = llvm::BasicBlock::Create(ctx_, "log.grow", fn);
    auto*          fill = llvm::BasicBlock::Create(ctx_, "log.fill", fn);
    b_.CreateCondBr(
      b_.CreateICmpUGE(room, b_.getInt64(size)), fits, grow, llvm::MDBuilder(ctx_).createLikelyBranchWeights());
    b_.SetInsertPoint(fits);
    b_.CreateStore(b_.CreateConstInBoundsGEP1_32(b_.getInt8Ty(), at, size), atp);
    b_.CreateBr(fill);
    b_.SetInsertPoint(grow);
    llvm::Value* grown = b_.CreateCall(RUNTIME_FN(rt_nba_grow), { b_.getInt32(size) });
    b_.CreateBr(fill);
    b_.SetInsertPoint(fill);
    auto* rec = b_.CreatePHI(ptr, 2);
    rec->addIncoming(at, fits);
    rec->addIncoming(grown, grow);
    return rec;
}

// The first members of the record `rec` of a write to `lv`, whose storage is at `dest`.
void BodyEmitter::log_target(llvm::Value* rec, const LogLeaf& leaf, const LValueInfo& lv, llvm::Value* dest) {
    // The instance the write reached, or the one whose code this is.
    llvm::Value* owner = llvm::ConstantPointerNull::get(raw_ptr_ty());
    if (written_by_handle(lv)) {
        owner = record_ptr(design_.slot_of(lv.sig), lv.vif_ctx);
    } else if (own_anchor_ != SignalSlot::no_anchor) {
        assert(own_ctx_ != nullptr && "code of an instance has its record");
        owner = own_ctx_;
    }
    auto* rt = log_rec_ty(leaf);
    b_.CreateStore(leaf.kind, b_.CreateStructGEP(rt, rec, log_kind));
    b_.CreateStore(owner, b_.CreateStructGEP(rt, rec, log_owner));
    b_.CreateStore(dest, b_.CreateStructGEP(rt, rec, log_dest));
}

bool BodyEmitter::written_by_handle(const LValueInfo& lv) {
    return lv.vif_ctx != nullptr || ctx_override_for(design_.slot_of(lv.sig));
}

// LRM 7.4.5 / 11.5.1: caller opens the guard; no record for an out-of-bounds index.
void BodyEmitter::log_bits(const LValue& lv, Plane rhs, const ForceState& hold) {
    emit_trace_nba(nullptr,
                   trace_nba_of(lv, rhs, hold.holdable()),
                   design_.slot_of(lv.sig).is_agg ? RT_TRACE_NBA_AGG : RT_TRACE_NBA_ARRAY);
    fill_bits(lv, rhs, hold, [&](const LogLeaf& leaf) { return log_append(leaf); });
}

// A record of the update that waits for up to `events` events (LRM 9.4.5).
llvm::Value* BodyEmitter::wait_bits(const LValue& lv, Plane rhs, uint32_t events, const ForceState& hold) {
    if (rhs.fp != nullptr) {
        rhs = real_to_planes(fp_of(rhs));
    }
    return fill_bits(lv, rhs, hold, [&](const LogLeaf& leaf) {
        return b_.CreateCall(RUNTIME_FN(rt_nba_wait), { b_.getInt32(log_rec_size(leaf)), b_.getInt32(events) });
    });
}

// A record of the write of `rhs` to `lv`, in the room that `make` returns.
llvm::Value* BodyEmitter::fill_bits(const LValue&                                    lv,
                                    Plane                                            rhs,
                                    const ForceState&                                hold,
                                    llvm::function_ref<llvm::Value*(const LogLeaf&)> make) {
    const uint32_t  W   = lv.store_width;
    const LogLeaf   leaf = log_leaf(
      lv, { .shape = { lv.slot_ty, W, lv.four_state, lv.has_z }, .masked = lv.wide_dyn || !selects_whole(lv) }, hold);
    // Evaluated before the record is made.
    Plane        in   = rhs;
    llvm::Value* mask = nullptr;
    if (!lv.wide_dyn) {
        in =
          lv.four_state
            ? packed(place_val(lv, must_of(rhs, true), W), place_val(lv, may_of(rhs, true), W), place_val(lv, rhs.z, W))
            : two_val(place_val(lv, must_of(rhs, false), W));
        mask = leaf.masked ? store_mask(lv, W) : nullptr;
    }
    llvm::Value* dest = slot_ptr(lv);
    auto*        rt   = log_rec_ty(leaf);
    llvm::Value* rec  = make(leaf);
    log_target(rec, leaf, lv, dest);
    const LeafPlanes to = planes_at(leaf.shape, b_.CreateStructGEP(rt, rec, log_value), /*packed=*/true);
    if (lv.wide_dyn) {
        // LRM 11.5.1. Only the bits under the mask are read back.
        llvm::Value* mask_at = b_.CreateStructGEP(rt, rec, log_mask);
        b_.CreateMemSet(mask_at, b_.getInt8(0), b_.getInt64(integer_extent(W).bytes), llvm::MaybeAlign{ 1 });
        wide_dyn_store_planes(lv, to.mm, to.z, W, lv.four_state, rhs);
        wide_dyn_store_planes(lv, mask_at, /*zp=*/nullptr, W, /*four=*/false, two_val(ones(lv.width)));
        return rec;
    }
    b_.CreateAlignedStore(in.mm, to.mm, llvm::Align{ 1 });
    if (lv.has_z) {
        b_.CreateAlignedStore(in.z, to.z, llvm::Align{ 1 });
    }
    if (mask != nullptr) {
        b_.CreateAlignedStore(mask, b_.CreateStructGEP(rt, rec, log_mask), llvm::Align{ 1 });
    }
    return rec;
}

// A record of the write of the string or container `value` to `lv`, in the room that `make`
// returns. It owns a copy (LRM 4.9.4: sampled now, updated later), which its commit moves. A
// container value is its place, which with `last_use` is a temporary with no further use, so the
// record takes what it holds where that is what a copy would give. `at` is the store.
llvm::Value* BodyEmitter::fill_owned(const LValue&                                    lv,
                                     Index                                            value,
                                     bool                                             last_use,
                                     Index                                            at,
                                     llvm::function_ref<llvm::Value*(const LogLeaf&)> make) {
    const bool    string = lv.is_string;
    const LogLeaf leaf   = log_leaf(lv,
                                    { .value = string ? LogLeaf::Value::String : LogLeaf::Value::Container,
                                      .type  = string ? mod_.pool.string_type : lv.type },
                                    {});
    llvm::Value*  rec    = make(leaf);
    log_target(rec, leaf, lv, slot_ptr(lv));
    llvm::Value* staged = b_.CreateStructGEP(log_rec_ty(leaf), rec, log_value);
    if (string) {
        copy_value(leaf.type, staged, str_of(value), {});
        return rec;
    }
    // The source can be of another kind, a dynamic array for a queue (LRM 7.5.1, 7.10.2).
    const Guarded      src  = place(value, Access::Read);
    llvm::Value* const from = container_ptr(src, lv.type, HandleUse::Read);
    b_.CreateMemSet(staged, b_.getInt8(0), b_.getInt64(storage_.extent(lv.type).bytes), llvm::MaybeAlign{ 1 });
    if (last_use && assignment_keeps_value(lv.type, src.type)) {
        move_value(lv.type, staged, from);
        return rec;
    }
    emit_container_assign(staged,
                          from,
                          lv.type,
                          src.type,
                          is_queue_type(lv.type) ? b_.getInt64(queue_type_bound(lv.type)) : nullptr,
                          loc_text(at),
                          queue_site_name(lv));
    return rec;
}

BodyEmitter::LogWake BodyEmitter::log_wake(const LogCommit& log) {
    const SignalSlot& s = design_.slot_of(log.sig);
    // An edge is of one value (LRM 9.4.2), so each update of a packed variable is an event of its own.
    if (log.leaves.front().value == LogLeaf::Value::Bits && !s.is_agg && !s.is_array) {
        return LogWake::Edges;
    }
    if (!design_.signal_has_waiters(log.sig)) {
        return LogWake::None;
    }
    // Processes run after the pass, so only what a change releases can tell when it was.
    return design_.nba_.releases(log.sig) ? LogWake::Change : LogWake::Pass;
}

void BodyEmitter::begin_log_fn(llvm::Function* fn) {
    fn_    = fn;
    state_ = design_.sym(design_.state_global_);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn));
}

void BodyEmitter::enter_log_owner(const LogCommit& log, llvm::Value* owner) {
    if (log.by_handle) {
        ctx_override_        = owner;
        ctx_override_anchor_ = design_.slot_of(log.sig).anchor;
    } else if (log.anchor != SignalSlot::no_anchor) {
        own_anchor_ = log.anchor;
        own_ctx_    = owner;
    }
}

void BodyEmitter::emit_log_wake_fn(const LogCommit& log) {
    begin_log_fn(log.wake);
    enter_log_owner(log, log.wake->getArg(0));
    service_level_change(log.sig, b_.getTrue());
    b_.CreateRetVoid();
}

// Performs a run of updates, as rt_nba_kind::commit. Lowered with the code that appends the records
// and shared by the same instances, it reaches the variable and its force state through that code's
// bindings, or in the instance a handle named.
void BodyEmitter::emit_log_commit_fn(const LogCommit& log) {
    auto*             ptr     = raw_ptr_ty();
    auto*             i32     = b_.getInt32Ty();
    llvm::Function*   fn      = log.fn;
    const SignalSlot& s       = design_.slot_of(log.sig);
    const LogWake     wake    = log_wake(log);
    const bool        one     = log.leaves.size() == 1;
    auto*             head_ty = rt_mirror_literal<rt_nba_rec>();
    auto*             kind_ty = rt_mirror_literal<rt_nba_kind>();
    const auto        head  = [&](llvm::Value* rec, uint32_t field) { return b_.CreateStructGEP(head_ty, rec, field); };
    llvm::Value*      first = fn->getArg(0);
    llvm::Value*      end   = fn->getArg(1);

    begin_log_fn(fn);
    auto*        entry = b_.GetInsertBlock();
    auto*        body  = llvm::BasicBlock::Create(ctx_, "log.update", fn);
    auto*        next  = llvm::BasicBlock::Create(ctx_, "log.next", fn);
    auto*        peek  = llvm::BasicBlock::Create(ctx_, "log.peek", fn);
    auto*        done  = llvm::BasicBlock::Create(ctx_, "log.done", fn);
    llvm::Value* owner = b_.CreateLoad(ptr, head(first, log_owner), "owner");
    enter_log_owner(log, owner);
    b_.CreateBr(body);

    b_.SetInsertPoint(body);
    auto* rec = b_.CreatePHI(ptr, 2, "rec");
    auto* any = b_.CreatePHI(b_.getInt1Ty(), 2, "any");
    rec->addIncoming(first, entry);
    any->addIncoming(b_.getFalse(), entry);
    llvm::Value* kind = one ? nullptr : b_.CreateLoad(ptr, head(rec, log_kind));
    std::vector<std::pair<llvm::Value*, llvm::BasicBlock*>> changes;
    if (log.hold.holdable()) {
        // LRM 10.6.2: a force or procedural assign active now overrides the update.
        auto*        free = llvm::BasicBlock::Create(ctx_, "log.free", fn);
        llvm::Value* held = hold_active(log.hold);
        changes.emplace_back(any, b_.GetInsertBlock());
        b_.CreateCondBr(held, next, free);
        b_.SetInsertPoint(free);
    }
    // Performs the update and ends its block with whether any so far changed the variable.
    const auto update = [&](const LogLeaf& leaf) {
        // A held update is skipped, which would leak what it owns: no force state holds a string
        // or a container (LRM 10.6.2).
        assert(!log.hold.holdable() || leaf.value == LogLeaf::Value::Bits);
        auto*        rt      = log_rec_ty(leaf);
        llvm::Value* dest    = b_.CreateLoad(ptr, b_.CreateStructGEP(rt, rec, log_dest));
        llvm::Value* value   = b_.CreateStructGEP(rt, rec, log_value);
        llvm::Value* mask_at = leaf.masked ? b_.CreateStructGEP(rt, rec, log_mask) : nullptr;
        llvm::Value* changed = b_.getTrue();
        switch (leaf.value) {
            case LogLeaf::Value::Bits: {
                const LeafPlanes live   = planes_at(leaf.shape, dest);
                const LeafPlanes staged = planes_at(leaf.shape, value, /*packed=*/true);
                if (wake != LogWake::Edges) {
                    changed = update_changes(leaf.shape, live, staged, mask_at);
                    if (s.is_array) {
                        vcd_touch_element(log.sig, dest);
                    }
                    break;
                }
                llvm::Value*     mask = mask_at == nullptr
                                          ? nullptr
                                          : b_.CreateAlignedLoad(int_ty(leaf.shape.width), mask_at, llvm::Align{ 1 });
                const LeafChange c    = update_leaf(leaf.shape, live, staged, mask);
                service_wait_queue(log.sig, c.old_mm, c.new_mm, c.old_z, c.new_z, RT_TRACE_CHG_COMMIT);
                vcd_touch_signal(log.sig);
                break;
            }
            case LogLeaf::Value::String:
            case LogLeaf::Value::Container:
                if (wake != LogWake::None) {
                    changed = value_changes(leaf.type, dest, value);
                }
                move_value(leaf.type, dest, value);
                break;
        }
        if (wake == LogWake::Change) {
            service_level_change(log.sig, changed);
        }
        changes.emplace_back(wake == LogWake::Pass ? b_.CreateOr(any, changed) : any, b_.GetInsertBlock());
        b_.CreateBr(next);
    };
    llvm::Value* size = nullptr;
    if (one) {
        update(log.leaves.front());
        size = b_.getInt32(log_rec_size(log.leaves.front()));
    } else {
        auto* bad = llvm::BasicBlock::Create(ctx_, "log.bad", fn);
        auto* sw  = b_.CreateSwitch(
          b_.CreateLoad(i32, b_.CreateStructGEP(kind_ty, kind, rt_types::field_index<&rt_nba_kind::leaf>)),
          bad,
          static_cast<unsigned>(log.leaves.size()));
        b_.SetInsertPoint(bad);
        b_.CreateUnreachable();
        for (uint32_t k = 0; k < log.leaves.size(); ++k) {
            auto* arm = llvm::BasicBlock::Create(ctx_, "log.leaf", fn, next);
            sw->addCase(b_.getInt32(k), arm);
            b_.SetInsertPoint(arm);
            update(log.leaves[k]);
        }
    }

    b_.SetInsertPoint(next);
    auto* so_far = b_.CreatePHI(b_.getInt1Ty(), static_cast<unsigned>(changes.size()));
    for (const auto& [v, from] : changes) {
        so_far->addIncoming(v, from);
    }
    if (!one) {
        size = b_.CreateLoad(i32, b_.CreateStructGEP(kind_ty, kind, rt_types::field_index<&rt_nba_kind::size>));
    }
    llvm::Value* after = b_.CreateInBoundsGEP(b_.getInt8Ty(), rec, b_.CreateZExt(size, b_.getInt64Ty()));
    b_.CreateCondBr(b_.CreateICmpEQ(after, end), done, peek);
    b_.SetInsertPoint(peek);
    llvm::Value* its_kind = b_.CreateLoad(ptr, head(after, log_kind));
    llvm::Value* ours =
      one
        ? b_.CreateICmpEQ(its_kind, log.leaves.front().kind)
        : b_.CreateICmpEQ(
            b_.CreateLoad(ptr, b_.CreateStructGEP(kind_ty, its_kind, rt_types::field_index<&rt_nba_kind::commit>)), fn);
    llvm::Value* same = b_.CreateAnd(ours, b_.CreateICmpEQ(b_.CreateLoad(ptr, head(after, log_owner)), owner));
    rec->addIncoming(after, peek);
    any->addIncoming(so_far, peek);
    b_.CreateCondBr(same, body, done);

    b_.SetInsertPoint(done);
    if (wake == LogWake::Pass) {
        auto* later = llvm::BasicBlock::Create(ctx_, "log.changed", fn);
        auto* ret   = llvm::BasicBlock::Create(ctx_, "log.ret", fn);
        b_.CreateCondBr(so_far, later, ret);
        b_.SetInsertPoint(later);
        b_.CreateCall(RUNTIME_FN(rt_nba_wake_later), { log.wake, owner });
        b_.CreateBr(ret);
        b_.SetInsertPoint(ret);
    }
    b_.CreateRet(after);
}

// LRM 7.4.5: an invalid input returns the type's default; an invalid output writes nowhere.
llvm::Value* BodyEmitter::agg_arg_ptr(const Guarded& g, Ref type, ArgDir dir) {
    emit_bounds_reports(g, /*is_write=*/dir != ArgDir::In);
    return dir == ArgDir::In ? agg_read_ptr(g, type) : agg_place_ptr(g, type);
}

std::pair<Guarded, BodyEmitter::DeferredValue> BodyEmitter::deferred_store(Index i,
                                                                           Index target,
                                                                           Index value,
                                                                           bool  last_use) {
    const Guarded lv = place(target, Access::Create);
    emit_bounds_reports(lv, /*is_write=*/true);
    assert(lv.gc_owner == nullptr && "a deferred store targets a signal");
    // Log the design-state card at arm time so a collection between arm and commit cannot miss it.
    const bool container = types::is_container(mod_.pool, lv.type);
    if (container) {
        emit_gc_container_barrier(lv);
    }
    if (container || lv.is_string) {
        return { lv, OwnedValue{ .value = value, .last_use = last_use, .at = i } };
    }
    emit_gc_barrier_for(lv, design_.gc_store_bytes(lv));
    const Plane rhs = value_of(value);
    emit_encoding_check(rhs, type_of(value).four_state, i);
    return { lv, rhs };
}

// A record of the update that waits for up to `events` events.
llvm::Value* BodyEmitter::wait_record(const LValue&        lv,
                                      const DeferredValue& value,
                                      uint32_t             events,
                                      const ForceState&    hold) {
    if (const Plane* planes = std::get_if<Plane>(&value)) {
        return wait_bits(lv, *planes, events, hold);
    }
    const OwnedValue& owned = std::get<OwnedValue>(value);
    return fill_owned(lv, owned.value, owned.last_use, owned.at, [&](const LogLeaf& leaf) {
        return b_.CreateCall(RUNTIME_FN(rt_nba_wait), { b_.getInt32(log_rec_size(leaf)), b_.getInt32(events) });
    });
}

// `lv <= #ticks rhs` (LRM 9.4.5). The caller opens the guard, as for log_bits. The trace follows
// scalars only.
void BodyEmitter::store_nb_after(const LValue&        lv,
                                 const DeferredValue& value,
                                 llvm::Value*         ticks,
                                 const ForceState&    hold) {
    llvm::Value* rec = wait_record(lv, value, 0, hold);
    if (const Plane* planes = std::get_if<Plane>(&value)) {
        emit_trace_nba(rec, trace_nba_of(lv, *planes, hold.holdable()), RT_TRACE_NBA_TIMER, ticks);
    }
    b_.CreateCall(RUNTIME_FN(rt_nba_after), { wheel_, rec, ticks });
}

// `lv <= repeat (count) @(...) rhs`, where `trig_ids` are the triggers of the listed events.
void BodyEmitter::store_nb_on(const LValue&                lv,
                              const DeferredValue&         value,
                              llvm::Value*                 count,
                              llvm::ArrayRef<llvm::Value*> trig_ids,
                              llvm::ArrayRef<TraceTrigger> traced,
                              const ForceState&            hold) {
    const auto   n   = static_cast<uint32_t>(trig_ids.size());
    llvm::Value* rec = wait_record(lv, value, n, hold);
    if (const Plane* planes = std::get_if<Plane>(&value)) {
        emit_trace_nba(rec, trace_nba_of(lv, *planes, hold.holdable()), RT_TRACE_NBA_EVENT);
        emit_trace_nba_events(rec, count, traced);
    }
    if (n == 1) {
        b_.CreateCall(RUNTIME_FN(rt_nba_on), { rec, count, trig_ids.front() });
        return;
    }
    auto*        i32 = b_.getInt32Ty();
    llvm::Value* ids = entry_alloca(llvm::ArrayType::get(i32, n), "nba.ids");
    for (uint32_t k = 0; k < n; ++k) {
        b_.CreateStore(trig_ids[k], b_.CreateConstInBoundsGEP1_32(i32, ids, k));
    }
    b_.CreateCall(RUNTIME_FN(rt_nba_on_any), { rec, count, ids, b_.getInt32(n) });
}

// LRM 10.3.3: deschedule and re-arm on each change; stale records are dropped when they fire. The
// runtime keeps the pending value and epoch of a net by its number.
void BodyEmitter::emit_inertial_arm(const LValue& lv, Plane rhs, llvm::Value* ticks) {
    const SignalSlot& s      = design_.slot_of(lv.sig);
    llvm::Value*      idxv   = id_value(lv.sig, IdFamily::Inertial, design_.inertial_idx(lv.sig));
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
    // LRM 28.16: a delayed gate may have a bit-select lvalue, so the record can be of some bits.
    llvm::Value* rec = wait_bits(lv, rhs, 0, {});
    emit_trace_inertial_arm(idxv, rec, ticks, ep);
    b_.CreateCall(RUNTIME_FN(rt_inertial_after), { wheel_, rec, ticks, idxv, ep });
    b_.CreateBr(contb);
    b_.SetInsertPoint(contb);
}

void BodyEmitter::lower_write(Index i, const Write& w) {
    switch (w.when) {
        case WriteWhen::Now:
            unless_held(i, [&] {
                if (w.source == WriteSource::Value) {
                    write_value(i, w);
                } else if (w.source == WriteSource::CopyAggregate) {
                    copy_aggregate(i, w);
                } else {
                    lower_container_copy(i, w);
                }
            });
            return;
        case WriteWhen::Nba:
            if (w.source == WriteSource::Value) {
                write_nba_value(i, w);
            } else {
                write_nba_container(i, w);
            }
            return;
        case WriteWhen::NbaAfter:
            write_after(i, w);
            return;
        case WriteWhen::NbaOn:
            write_on(i, w);
            return;
        case WriteWhen::Inertial:
            write_inertial(i, w);
            return;
    }
    internal_error("internal: a write of an unknown form");
}

// `place = value`.
void BodyEmitter::write_value(Index i, const Write& w) {
    const Guarded lv = place(w.place, Access::Create);
    CtxOverride   ov(*this, lv.vif_ctx, design_.lvalue_ctx_anchor(lv));
    emit_bounds_reports(lv, /*is_write=*/true);
    if (lv.is_handle) {
        internal_error("internal: plane store to a container handle");
    }
    if (lv.is_string) {
        // A forwarded concat already built its result in the target.
        // Only a Signal or Local target can be forwarded, so an assoc element never is.
        // LRM 9.4.2, 6.16. A waited-on string notifies only when characters differ.
        const auto store = [&] {
            llvm::Value* snap = str_chg_snapshot(lv);
            assign_value(
              mod_.pool.string_type, lv_string_ptr(lv, StringUse::Write), str_of(w.value), { .at = loc_text(i) });
            str_chg_after(lv, snap);
        };
        if (lv.announced || !forwarded_string_store(i)) {
            store();
        } else if (lv.watch.ref_wake_fn != nullptr) {
            if_ref_called(lv.watch.ref_wake_fn, store);
        }
        return;
    }
    // Placed before the store because a guarded store may branch away.
    // Nothing between the barrier and the store allocates.
    emit_gc_barrier_for(lv);
    if (lv.announced) {
        // The array's waiters were told when the entry was found. Invalid writes are no-ops (LRM 7.4.5, 7.8.6).
        lv.when_valid(b_, [&](const LValue& v) { lower_store(v, value_of(w.value)); });
        return;
    }
    // Invalid element writes are no-ops including wait servicing (LRM 7.5.1).
    store_guarded(lv, value_of(w.value));
    // A store of a force or a procedural `assign` is reported after it, when the trace is planted.
    if (ir_->has_override_marks()) {
        if (const OverrideMark* mark = ir_->override_mark(i)) {
            emit_trace_override(i, *mark, lv);
        }
    }
}

// `dst = src` of a whole struct or array.
void BodyEmitter::copy_aggregate(Index i, const Write& w) {
    const Guarded dlv = place(w.place, Access::Create);
    const Guarded slv = place(w.value, Access::Read);
    emit_bounds_reports(dlv, /*is_write=*/true);
    emit_bounds_reports(slv, /*is_write=*/false);
    // Emit before the guard so whole-record copies of handles are logged.
    emit_gc_barrier_for(dlv, std::max<uint64_t>(storage_.extent(copied_type(w.type, dlv)).bytes, 2 * sizeof(void*)));
    // LRM 7.4.5.
    dlv.when_valid(b_, [&](const LValue& d) { emit_agg_copy(w.type, d, slv, loc_text(i)); });
}

// `place <= value`. A write that a force can hold hands the target's force / assign state to its
// commit, which drops the update while force or assign is set.
void BodyEmitter::write_nba_value(Index i, const Write& w) {
    const Guarded              lv = place(w.place, Access::Create);
    std::optional<CtxOverride> ov;
    ov.emplace(*this, lv.vif_ctx, design_.lvalue_ctx_anchor(lv));
    emit_bounds_reports(lv, /*is_write=*/true);
    const ForceState hold = held_states(*ir_, i);
    if (hold.holdable() && lv.is_string) {
        internal_error("internal: a force or assign target is a string");
    }
    if (lv.is_string) {
        // Must precede value_of because a string operand has no plane form.
        lv.when_valid(b_, [&](const LValue& v) {
            fill_owned(v, w.value, /*last_use=*/false, i, [&](const LogLeaf& leaf) { return log_append(leaf); });
        });
        return;
    }
    Plane rhs = value_of(w.value);
    if (type_of(w.value).is_real) {
        rhs = real_to_planes(fp_of(rhs));
    }
    // Every nonblocking route below stages the value in a shadow or a record
    // the NBA region replays by copy, so this is the one place to check it.
    emit_encoding_check(rhs, type_of(w.value).four_state, i);
    // Emit at staging because the commit knows a leaf's address and not its owner.
    // Staged handles stay rooted across any collection before commit.
    emit_gc_barrier_for(lv, design_.gc_store_bytes(lv));
    assert(lv.is_signal && "a nonblocking assignment targets a signal");
    const uint32_t leaf   = design_.nba_.leaf_of(*ir_, w.place);
    const bool     shadow = design_.nba_.of(lv.sig)[leaf].route == NbaRoute::Shadow;
    lv.when_valid(b_, [&](const LValue& v) {
        if (shadow) {
            // block_register enqueues once per segment at the insert point, so it must dominate the rest of the
            // segment: never inside a conditional when_valid arm.
            assert(lv.valid() == nullptr && "block NBA staged inside a conditional valid arm");
            lower_store_nb(v, rhs, leaf, hold);
        } else {
            log_bits(v, rhs, hold);
        }
    });
}

// `dst <= src` of a whole container.
void BodyEmitter::write_nba_container(Index i, const Write& w) {
    // The log's commit tests states for packed values alone.
    if (held_states(*ir_, i).holdable()) {
        internal_error("internal: a force or assign target is a container");
    }
    const Guarded lv = place(w.place, Access::Create);
    emit_bounds_reports(lv, /*is_write=*/true);
    assert(lv.gc_owner == nullptr && "a whole-container NBA targets a signal");
    emit_gc_container_barrier(lv);
    lv.when_valid(b_, [&](const LValue& v) {
        fill_owned(
          v, w.value, w.source == WriteSource::MoveContainer, i, [&](const LogLeaf& leaf) { return log_append(leaf); });
    });
}

// `x <= #d y` (LRM 9.4.5): the value is sampled now, and its update created in `d`.
void BodyEmitter::write_after(Index i, const Write& w) {
    const auto [lv, value] = deferred_store(i, w.place, w.value, w.source == WriteSource::MoveContainer);
    llvm::Value* ticks     = cast(must_of(w.timing), 64, false);
    // LRM 7.4.5, 11.5.1. Do not arm an invalid index.
    lv.when_valid(b_, [&](const LValue& v) { store_nb_after(v, value, ticks, held_states(*ir_, i)); });
}

// `x <= repeat (n) @e y` (LRM 9.4.5).
void BodyEmitter::write_on(Index i, const Write& w) {
    const auto [lv, value] = deferred_store(i, w.place, w.value, w.source == WriteSource::MoveContainer);
    llvm::Value*                        count = cast(must_of(w.timing), 64, false);
    llvm::SmallVector<llvm::Value*, 4>  ids;
    const std::span<const IntraTrigger> trigs = ir_->intra_trigs(w.triggers);
    for (const IntraTrigger& tr : trigs) {
        ids.push_back(trigger_id_value(tr.signal, tr.edge));
    }
    llvm::SmallVector<TraceTrigger, 4> traced;
    if (trace_on()) {
        for (const IntraTrigger& tr : trigs) {
            const bool is_event = mod_.signal(tr.signal).is_event;
            traced.push_back({ is_event ? event_obj_for(tr.signal) : storage_ptr(design_.slot_of(tr.signal)),
                               is_event ? static_cast<uint32_t>(RT_TRACE_OBJ) : static_cast<uint32_t>(tr.edge) });
        }
    }
    // Out-of-range variable index: register nothing.
    lv.when_valid(b_, [&](const LValue& v) { store_nb_on(v, value, count, ids, traced, held_states(*ir_, i)); });
}

// The update of a delayed continuous assignment (LRM 10.3.3).
void BodyEmitter::write_inertial(Index i, const Write& w) {
    // The commit of a delayed store tests no state, so lowering delays the value of a driver of a
    // holdable variable into a hidden signal.
    if (held_states(*ir_, i).holdable()) {
        internal_error("internal: a delayed driver of a variable that can be held");
    }
    const Guarded lv = place(w.place, Access::Create);
    assert(lv.gc_owner == nullptr && "a deferred store targets a signal");
    const Plane rhs = value_of(w.value);
    emit_encoding_check(rhs, type_of(w.value).four_state, i);
    llvm::Value* ticks = cast(must_of(w.timing), 64, false);
    lv.when_valid(b_, [&](const LValue& v) { emit_inertial_arm(v, rhs, ticks); });
}

} // namespace clotho::ir::backend
