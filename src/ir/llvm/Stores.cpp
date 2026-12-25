// Stores: blocking and nonblocking stores, NBA classification, staging and commit, intra-assignment timing.

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

namespace {

Index plain_nba_lvalue(const Ir& ir, Index store) {
    return ir.tag(store) == Inst::Tag::StoreNb ? ir.payload(store).binary.l : ir.payload(store).op_extra.op;
}

} // namespace

Emitter::NbaTarget Emitter::nba_target(const Ir& ir, Index lv) const {
    const LvalueRoot r = lvalue_root(ir, lv);
    // A member through a virtual interface uses the representative's shadow fields;
    // the instance is resolved at runtime from the handle.
    if (ir.tag(r.root) == Inst::Tag::IfaceSignal) {
        return { ir.extra_data<IfaceMember>(ir.payload(r.root).op_extra.extra).signal, r.whole };
    }
    if (ir.tag(r.root) != Inst::Tag::Signal) {
        throw BackendError{ ErrorReason::Unsupported, "unsupported nonblocking-assignment lvalue" };
    }
    return { ir.payload(r.root).signal, r.whole };
}

void DesignEmitter::classify_intra_target(const NbaTarget& t) {
    SignalSlot& s  = slots_[static_cast<uint32_t>(t.sig)];
    const Ref   ty = mod_.signals()[static_cast<uint32_t>(t.sig)].type;
    // A member some handle writes: the destination is whichever instance the
    // handle named, so the record carries the pointer and the context rather
    // than re-deriving a static address (LRM 10.4.2).
    s.intra_ptr = s.intra_ptr || s.vif_rec;
    if (std::find(intra_nba_sigs_.begin(), intra_nba_sigs_.end(), t.sig) == intra_nba_sigs_.end()) {
        intra_nba_sigs_.push_back(t.sig);
    }
}

void DesignEmitter::classify_ordered_plain(const Ir& ir) {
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
        if (is_intra_target(t.sig) && !is_string_type(place_type(mod_, nullptr, ir, lv_idx))) {
            classify_intra_target(t);
        }
    }
}

void DesignEmitter::nba_classify_ir(const Ir& ir) {
    const auto queue = [](std::vector<Signal>& sigs, Signal sig) {
        if (std::ranges::find(sigs, sig) == sigs.end()) {
            sigs.push_back(sig);
        }
    };
    for (size_t k = 0; k < ir.inst_count(); ++k) {
        const auto idx = static_cast<Index>(k);
        // LRM 10.3.3: value held in a deferred record on the wheel, not the shadow.
        if (ir.tag(idx) == Inst::Tag::StoreNbDelay ||
            ir.tag(idx) == Inst::Tag::StoreInertialDelay) {
            const NbaTarget t = nba_target(ir, ir.payload(idx).op_extra.op);
            classify_intra_target(t);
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
            classify_intra_target(t);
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
            const NbaTarget t = nba_target(ir, ir.payload(idx).binary.l);
            if (std::find(handle_nba_sigs_.begin(), handle_nba_sigs_.end(), t.sig) ==
                handle_nba_sigs_.end()) {
                handle_nba_sigs_.push_back(t.sig);
                // The type of the container written, not the signal's: the signal may be an array of containers.
                handle_nba_types_.push_back(place_type(mod_, nullptr, ir, ir.payload(idx).binary.l));
            }
            continue;
        }
        if (ir.tag(idx) != Inst::Tag::StoreNb && ir.tag(idx) != Inst::Tag::StoreNbGated) {
            continue;
        }
        const Index     lv_idx = plain_nba_lvalue(ir, idx);
        const NbaTarget t      = nba_target(ir, lv_idx);
        if (is_string_type(place_type(mod_, nullptr, ir, lv_idx))) {
            queue(string_nba_sigs_, t.sig);
            continue;
        }
        if (nba_.of(t.sig)[nba_.leaf_of(ir, lv_idx)].route == NbaRoute::Shadow) {
            continue;
        }
        queue(slots_[static_cast<uint32_t>(t.sig)].is_agg ? agg_nba_sigs_ : array_nba_sigs_, t.sig);
        if (ir.tag(idx) == Inst::Tag::StoreNbGated) {
            const NbaHold hold        = nba_hold_of(ir, idx);
            const auto [it, inserted] = arr_hold_.try_emplace(static_cast<uint32_t>(t.sig), hold);
            if (!inserted && it->second != hold) {
                internal_error("internal: the writers of one member name different force state");
            }
        }
    }
}

// Must run after the slots' shapes are known, which say whether a record is an array's or a struct's.
void DesignEmitter::nba_classify() {
    trigger_id_.assign(mod_.signals().size(), { -1, -1, -1 });
    intra_trigger_edge_.assign(mod_.signals().size(), { false, false, false });
    for (const Process& p : mod_.processes()) {
        nba_classify_ir(p.ir);
    }
    for (uint32_t i = 0; i < mod_.function_count(); ++i) {
        nba_classify_ir(mod_.function(static_cast<FunctionId>(i)).ir);
    }
    for (const Process& p : mod_.processes()) {
        classify_ordered_plain(p.ir);
    }
    for (uint32_t i = 0; i < mod_.function_count(); ++i) {
        classify_ordered_plain(mod_.function(static_cast<FunctionId>(i)).ir);
    }
    // The instances of a member a handle writes share one list (intra_list), whose records
    // all have one layout.
    for (const std::vector<Signal>& member : mod_.vif_members) {
        uint32_t it = 0;
        for (const Signal sig : member) {
            it = std::max(it, slots_[static_cast<uint32_t>(sig)].intra_trigs);
        }
        for (const Signal sig : member) {
            slots_[static_cast<uint32_t>(sig)].intra_trigs = it;
        }
    }
    // Record fields are at def-local ordinals, so every instance must have the same ones.
    for (const std::vector<Signal>& set : facts_.unit_twins) {
        bool     ip = false;
        uint32_t it = 0;
        for (const Signal sig : set) {
            const SignalSlot& s = slots_[static_cast<uint32_t>(sig)];
            ip = ip || s.intra_ptr;
            it = std::max(it, s.intra_trigs);
        }
        for (const Signal sig : set) {
            SignalSlot& s  = slots_[static_cast<uint32_t>(sig)];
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
    for (uint32_t i = 0; i < slots_.size(); ++i) {
        plan_leaf_shapes(Signal{ i });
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
void BodyEmitter::block_register(Signal sig, const BlockLeaf& leaf, const NbaHold& hold) {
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
    // Writes to one signal in a block agree on the hold (hir::Builder::finish gates every
    // `assign` of a force target).
    if (it->hold != hold) {
        internal_error("internal: gated and ungated nonblocking writes to one signal in one block");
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

void DesignEmitter::emit_block_commits(LoweredBody& body) {
    for (size_t b = 0; b < body.blocks.size(); ++b) {
        BodyEmitter(*this).emit_block_commit_fn(body.blocks[b], body.fn->getName().str() + ".nba" + std::to_string(b));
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
            assert(bs.hold.force == NbaHold::no_hold && "a force target is never an unpacked aggregate");
            commit_struct(bs);
            continue;
        }
        assert(bs.leaves.size() == 1 && "a packed variable is one leaf");
        // LRM 10.6.2: a force or procedural assign active now overrides the update.
        llvm::BasicBlock* after_hold = nullptr;
        if (bs.hold.force != NbaHold::no_hold) {
            auto* fn     = b_.GetInsertBlock()->getParent();
            auto* commit = llvm::BasicBlock::Create(ctx_, "nba.free", fn);
            auto* held   = llvm::BasicBlock::Create(ctx_, "nba.held", fn);
            after_hold   = llvm::BasicBlock::Create(ctx_, "nba.next", fn);
            b_.CreateCondBr(nba_hold_active(bs.hold), held, commit);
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

// Read through the writer's binding when the state lives in another instance.
llvm::Value* BodyEmitter::nba_hold_active(const NbaHold& hold) {
    const auto nonzero = [&](Signal sig) {
        const SignalSlot& g = design_.slot_of(sig);
        if (g.four_state) {
            internal_error("internal: a force or assign state signal is 4-state");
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

NbaHold Emitter::nba_hold_of(const Ir& ir, Index store) {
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
    if (!design_.array_nba_sigs_.empty() || !design_.agg_nba_sigs_.empty() || !design_.handle_nba_sigs_.empty() ||
        !design_.string_nba_sigs_.empty()) {
        any = b_.CreateOr(any, b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_nba_arr_any), {}), b_.getInt32(0)));
    }
    if (!design_.block_commits_.empty()) {
        any = b_.CreateOr(any, b_.CreateICmpNE(b_.CreateLoad(ptr_ty, design_.sym(design_.block_head_gv_)),
                                               llvm::ConstantPointerNull::get(ptr_ty)));
    }
    if (!design_.intra_nba_sigs_.empty()) {
        any = b_.CreateOr(any, b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_intra_any), {}), b_.getInt32(0)));
    }
    if (design_.design_uses_nb_events_) {
        llvm::Value* head = b_.CreateLoad(llvm::PointerType::getUnqual(ctx_), design_.sym(design_.sched_state_.event_pend_head_gv));
        any = b_.CreateOr(
          any, b_.CreateICmpNE(head, llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_))));
    }
    return any;
}

void BodyEmitter::emit_nba_commit(llvm::Value* state, llvm::Value* wheel, uint32_t region) {
    assert(design_.recording_ == nullptr && "the whole-design NBA commit is code of root, never of a shared unit");
    emit_trace_nba_pass(true, region);
    emit_event_net_hold();
    auto*      ptr_ty   = llvm::PointerType::getUnqual(ctx_);
    const bool uses_vcd = design_uses_vcd();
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
    if (!design_.array_nba_sigs_.empty() || !design_.agg_nba_sigs_.empty() || !design_.handle_nba_sigs_.empty() ||
        !design_.string_nba_sigs_.empty()) {
        for (const Signal sig : design_.array_nba_sigs_) {
            emit_array_commit(sig, state);
        }
        for (const Signal sig : design_.agg_nba_sigs_) {
            emit_agg_array_commit(sig, state);
        }
        for (const Signal sig : design_.handle_nba_sigs_) {
            emit_handle_whole_commit(sig);
        }
        for (const Signal sig : design_.string_nba_sigs_) {
            emit_string_whole_commit(sig);
        }
        // No per-element index in the runtime queue: touch the whole range; the flush diff suppresses unchanged.
        if (uses_vcd) {
            for (const Signal sig : design_.array_nba_sigs_) {
                if (design_.vcd_index_[static_cast<uint32_t>(sig)] < 0 || design_.slot_of(sig).vif_rec) {
                    continue; // a vif member touched its own index per record
                }
                auto* fn     = b_.GetInsertBlock()->getParent();
                auto* svc    = llvm::BasicBlock::Create(ctx_, "vcd.arr.svc", fn);
                auto* nextbb = llvm::BasicBlock::Create(ctx_, "vcd.arr.next", fn);
                // Nonzero record count == the array took writes this instant
                // (records are not reset until nba_arr_reset below).
                auto* dirty  = b_.CreateCall(RUNTIME_FN(rt_nba_arr_count), { b_.getInt32(design_.arr_idx(sig)) });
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
    if (!design_.intra_nba_sigs_.empty()) {
        for (const Signal sig : design_.intra_nba_sigs_) {
            emit_intra_commit(sig);
        }
    }
    // Nonblocking event triggers (`->> e`, LRM 15.5.1): for each pending
    // event, stamp the trigger time and wake its Any-edge waiters, then
    // clear the flag. Done in the NBA region so the wake lands after this
    // instant's nonblocking updates; the caller's loop-back then drains the
    // woken waiters.
    if (design_.design_uses_nb_events_) {
        emit_event_pend_drain(wheel);
    }
    emit_event_net_release();
    emit_trace_nba_pass(false, region);
}

// Field 0 is the rt_intra_rec header.
// Tail layout: scalar { iMM, [iW z], [iW mask] }; array { same, ptr mm_ptr, [ptr z_ptr] };
// aggregate { ptr dst, i32 shape, [i32 pad], [maxb x i8] payload, [maxb x i8] mask }.
// An array element or aggregate leaf carries the destination pointer resolved at execution time (LRM 9.4.5).
uint32_t DesignEmitter::intra_idx(Signal sig) const {
    const auto it = std::find(intra_nba_sigs_.begin(), intra_nba_sigs_.end(), sig);
    return static_cast<uint32_t>(it - intra_nba_sigs_.begin());
}

uint32_t DesignEmitter::intra_list(Signal sig) const {
    const uint32_t shared = id_val_[static_cast<uint32_t>(sig)][static_cast<uint32_t>(IdFamily::Intra)];

    return slot_of(sig).intra_ptr && shared != no_id ? shared : intra_idx(sig);
}

bool DesignEmitter::is_intra_target(Signal sig) const {
    return std::find(intra_nba_sigs_.begin(), intra_nba_sigs_.end(), sig) != intra_nba_sigs_.end();
}

// Until the delay elapses, the record may hold the only reference to the object it carries (LRM 9.4.5).
bool DesignEmitter::intra_rec_rooted(const SignalSlot& s) {
    return (s.is_agg || s.is_array) && queries_->reaches_class_handle(s.ir_type);
}

// A pad aligns the payload so the collector can scan the handle at a word boundary (intra_agg_payload).
uint32_t DesignEmitter::intra_agg_payload(const SignalSlot& s) {
    return intra_rec_rooted(s) ? 4 : 3;
}

llvm::StructType* DesignEmitter::intra_rec_ty(const SignalSlot& s) {
    auto*                    ptr = raw_ptr_ty();
    auto*                    i32 = b_.getInt32Ty();
    std::vector<llvm::Type*> f   = { rt_mirror_literal<rt_intra_rec>() };
    if (s.is_agg) {
        auto* bytes = leaf_bytes_ty(s.intra_shapes);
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
        if (s.intra_ptr) {
            f.push_back(ptr);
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

uint32_t Emitter::intra_rec_mask(const SignalSlot& s) const {
    return s.has_z ? 3 : 2;
}

uint32_t Emitter::intra_rec_mm_ptr(const SignalSlot& s) const {
    return intra_rec_mask(s) + (s.intra_masked ? 1 : 0);
}

uint32_t Emitter::intra_rec_z_ptr(const SignalSlot& s) const {
    return intra_rec_mm_ptr(s) + 1;
}

uint32_t Emitter::intra_rec_ctx(const SignalSlot& s) const {
    return intra_rec_mm_ptr(s) + (s.has_z ? 2 : 1);
}

uint32_t DesignEmitter::intra_rec_agg_ctx(const SignalSlot& s) {
    return intra_rec_trigs(s) + (s.intra_trigs > 1 ? 1 : 0);
}

uint32_t DesignEmitter::intra_rec_trigs(const SignalSlot& s) {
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

uint32_t DesignEmitter::arr_idx(Signal sig) const {
    const auto it = std::find(array_nba_sigs_.begin(), array_nba_sigs_.end(), sig);
    return static_cast<uint32_t>(it - array_nba_sigs_.begin());
}

llvm::StructType* Emitter::arr_rec_ty(const SignalSlot& s) {
    auto*                    ptr  = raw_ptr_ty();
    std::vector<llvm::Type*> f    = { ptr, int_ty(s.four_state ? 2 * s.width : s.width) };
    if (s.has_z) {
        f.push_back(ptr);
        f.push_back(int_ty(s.width));
    }
    if (s.rec_masked) {
        f.push_back(int_ty(s.width));
    }
    if (s.vif_rec) {
        f.push_back(ptr);
    }
    return llvm::StructType::get(ctx_, f);
}

uint32_t Emitter::arr_rec_z_ptr(const SignalSlot&) const {
    return 2;
}

uint32_t Emitter::arr_rec_z_val(const SignalSlot&) const {
    return 3;
}

uint32_t Emitter::arr_rec_mask(const SignalSlot& s) const {
    return s.has_z ? 4 : 2;
}

uint32_t Emitter::arr_rec_ctx(const SignalSlot& s) const {
    return (s.has_z ? 4u : 2u) + (s.rec_masked ? 1u : 0u);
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

void BodyEmitter::lower_store_nb(const LValue& lv, Plane rhs, uint32_t leaf, const NbaHold& hold) {
    emit_trace_nba(nullptr, trace_nba_of(lv, rhs, hold.force != NbaHold::no_hold), RT_TRACE_NBA_BLOCK);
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

uint32_t DesignEmitter::agg_buf_idx(Signal sig) const {
    const auto it = std::find(agg_nba_sigs_.begin(), agg_nba_sigs_.end(), sig);
    return static_cast<uint32_t>(array_nba_sigs_.size()) +
           static_cast<uint32_t>(it - agg_nba_sigs_.begin());
}

uint32_t DesignEmitter::handle_nba_slot(Signal sig) const {
    const auto it = std::find(handle_nba_sigs_.begin(), handle_nba_sigs_.end(), sig);
    return static_cast<uint32_t>(it - handle_nba_sigs_.begin());
}

uint32_t DesignEmitter::handle_buf_idx(Signal sig) const {
    return static_cast<uint32_t>(array_nba_sigs_.size() + agg_nba_sigs_.size()) +
           handle_nba_slot(sig);
}

// Deferred whole-container NBA record: { ptr dest_handle, <handle slot> staged [, ptr ctx] }.
llvm::StructType* DesignEmitter::handle_rec_ty(Signal sig) {
    llvm::Type* staged = handle_slot_ty(handle_nba_types_[handle_nba_slot(sig)]);
    if (slot_of(sig).vif_rec) {
        return llvm::StructType::get(ctx_, { raw_ptr_ty(), staged, raw_ptr_ty() });
    }
    return llvm::StructType::get(ctx_, { raw_ptr_ty(), staged });
}

void BodyEmitter::emit_handle_move(llvm::Value* dst, llvm::Value* src, Ref type) {
    if (is_assoc_type(type)) {
        engine_call(RUNTIME_FN(rt_assoc_move), { dst, src, design_.elem_ops_global(type) });
        return;
    }
    engine_call(is_queue_type(type) ? RUNTIME_FN(rt_queue_move) : RUNTIME_FN(rt_dynarr_move),
                { dst, src, design_.elem_ops_global(type) });
}

void BodyEmitter::emit_handle_whole_nba(Index i) {
    const auto&   p   = ir_->payload(i).binary;
    const Guarded dlv = place(p.l, Access::Create);
    assert(dlv.gc_owner == nullptr && "a whole-container NBA targets a signal");
    emit_gc_container_barrier(dlv);
    auto*             rt   = design_.handle_rec_ty(dlv.sig);
    const auto        strd = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value*      rec  = b_.CreateCall(RUNTIME_FN(rt_nba_arr_slot),
                                           { handle_id_value(dlv.sig), b_.getInt32(strd) });
    b_.CreateAlignedStore(lv_handle_ptr(dlv, HandleUse::Place), b_.CreateStructGEP(rt, rec, 0), llvm::Align{ 1 });
    llvm::Value* staged = b_.CreateStructGEP(rt, rec, 1);
    const auto   hsz    = storage_.extent(dlv.type).bytes;
    b_.CreateMemSet(staged, b_.getInt8(0), b_.getInt64(hsz), llvm::MaybeAlign{ 1 });
    emit_handle_assign(staged,
                       container_ptr(place(p.r, Access::Read), dlv.type, HandleUse::Read),
                       dlv.type,
                       loc_text(i),
                       queue_site_name(dlv));
    if (design_.slot_of(dlv.sig).vif_rec) {
        b_.CreateAlignedStore(
          record_ptr(design_.slot_of(dlv.sig), dlv.vif_ctx), b_.CreateStructGEP(rt, rec, 2), llvm::Align{ 1 });
    }
}

void BodyEmitter::emit_handle_whole_commit(Signal sig) {
    // Container type comes from the registration, not the signal: the signal may be an array of containers.
    const Ref      type = design_.handle_nba_types_[design_.handle_nba_slot(sig)];
    auto*          rt   = design_.handle_rec_ty(sig);
    const auto     strd = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    auto*          i8   = b_.getInt8Ty();
    const uint32_t idx  = design_.handle_buf_idx(sig);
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
    const SignalSlot& s = design_.slot_of(sig);
    if (s.vif_rec && design_.signal_has_waiters(sig)) {
        CtxOverride ov(
          *this, b_.CreateAlignedLoad(raw_ptr_ty(), b_.CreateStructGEP(rt, rec, 2), llvm::Align{ 1 }), s.anchor);
        service_level_change(sig, b_.getTrue());
    }
    k->addIncoming(b_.CreateAdd(k, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);
    b_.SetInsertPoint(done);

    if (!s.vif_rec && design_.signal_has_waiters(sig)) {
        service_level_change(sig, b_.CreateICmpNE(count, b_.getInt32(0)));
    }
}

uint32_t DesignEmitter::str_nba_slot(Signal sig) const {
    const auto it = std::find(string_nba_sigs_.begin(), string_nba_sigs_.end(), sig);
    return static_cast<uint32_t>(it - string_nba_sigs_.begin());
}

uint32_t DesignEmitter::str_buf_idx(Signal sig) const {
    return static_cast<uint32_t>(array_nba_sigs_.size() + agg_nba_sigs_.size() + handle_nba_sigs_.size()) +
           str_nba_slot(sig);
}

// Staged handle owns its value until the NBA commit (LRM 4.9.4 sample-now / commit-later).
llvm::StructType* Emitter::str_rec_ty() {
    return llvm::StructType::get(ctx_, { raw_ptr_ty(), str_slot_ty() });
}

// Reserved record is not zeroed; the staged handle is constructed before the deep copy.
void BodyEmitter::emit_string_whole_nba(const LValue& lv, Index rhs) {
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
void BodyEmitter::emit_string_whole_commit(Signal sig) {
    auto*          rt     = str_rec_ty();
    const auto     strd   = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    auto*          i8     = b_.getInt8Ty();
    const uint32_t idx    = design_.str_buf_idx(sig);
    const bool     waited = design_.signal_has_waiters(sig);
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
        service_level_change(sig, any);
    }
}

// Adds the shapes of the leaves of `type` that `use` picks to `out`. `next` is the position in
// `plan` of its first leaf, and becomes that of the one after its last.
void DesignEmitter::collect_leaf_shapes(Ref                                         type,
                                        std::span<const NbaLeaf>                    plan,
                                        uint32_t&                                   next,
                                        llvm::function_ref<LeafUse(const NbaLeaf&)> use,
                                        std::vector<RecordShape>&                   out) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        collect_leaf_shapes(t.element, plan, next, use, out);
        return;
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        for (const Field& f : mod_.pool.struct_fields(t.fields_id)) {
            collect_leaf_shapes(f.type, plan, next, use, out);
        }
        return;
    }
    const uint32_t leaf = next;
    next += nba_.leaf_count(type);
    const LeafUse used = use(plan[leaf]);
    if (types::storage_class(mod_.pool, type) != types::StorageClass::Plane || !used.held) {
        return;
    }
    const LeafShape shape = leaf_shape(type);
    auto            at    = std::ranges::find(out, shape.slot_ty, &RecordShape::slot_ty);
    if (at == out.end()) {
        at = out.insert(at, RecordShape{ shape });
    }
    at->masked = at->masked || used.partial;
}

// The plan and the type are the same for all instances that run one code or that one handle can
// name, so they agree on the lists.
void DesignEmitter::plan_leaf_shapes(Signal sig) {
    SignalSlot& s = slots_[static_cast<uint32_t>(sig)];
    if (!s.is_agg) {
        return;
    }
    const auto collect = [&](llvm::function_ref<LeafUse(const NbaLeaf&)> use, std::vector<RecordShape>& out) {
        uint32_t next = 0;
        collect_leaf_shapes(s.ir_type, nba_.of(sig), next, use, out);
    };
    collect([](const NbaLeaf& l) { return LeafUse{ l.route == NbaRoute::Record, l.partial }; }, s.rec_shapes);
    if (is_intra_target(sig)) {
        // A plain assignment can add a record behind timed ones (emit_intra_nba_ordered).
        collect(
          [](const NbaLeaf& l) {
              return LeafUse{ l.timed || l.route != NbaRoute::None, l.partial || l.timed_partial };
          },
          s.intra_shapes);
    }
}

// Room for a slot of any of the shapes.
llvm::ArrayType* Emitter::leaf_bytes_ty(std::span<const RecordShape> shapes) {
    uint64_t bytes = 0;
    for (const LeafShape& shape : shapes) {
        bytes = std::max(bytes, layout_of(shape.slot_ty).extent().bytes);
    }
    return llvm::ArrayType::get(b_.getInt8Ty(), bytes);
}

// Deferred aggregate-NBA record: { ptr dest_slot, i32 shape, [i32 pad,] [max x i8] payload [, mask] }.
// Pad aligns payload so a handle leaf is at a word boundary for the collector (same reason as intra_agg_payload).
bool DesignEmitter::agg_rec_rooted(const SignalSlot& s) {
    return queries_->reaches_class_handle(s.ir_type);
}

uint32_t DesignEmitter::agg_rec_payload(const SignalSlot& s) {
    return agg_rec_rooted(s) ? 3 : 2;
}

uint32_t DesignEmitter::agg_rec_ctx(const SignalSlot& s) {
    return agg_rec_payload(s) + 1 + (s.rec_masked ? 1 : 0);
}

llvm::StructType* DesignEmitter::agg_rec_ty(const SignalSlot& s) {
    auto*                    bytes = leaf_bytes_ty(s.rec_shapes);
    std::vector<llvm::Type*> f{ raw_ptr_ty(), b_.getInt32Ty() };
    if (agg_rec_rooted(s)) {
        f.push_back(b_.getInt32Ty());
    }
    f.push_back(bytes);
    if (s.rec_masked) {
        f.push_back(bytes);
    }
    if (s.vif_rec) {
        f.push_back(raw_ptr_ty());
    }
    return llvm::StructType::get(ctx_, f);
}

// LRM 7.4.5: an invalid input returns the type's default; an invalid output writes nowhere.
llvm::Value* BodyEmitter::agg_arg_ptr(const Guarded& g, Ref type, ArgDir dir) {
    emit_bounds_reports(g, /*is_write=*/dir != ArgDir::In);
    return dir == ArgDir::In ? agg_read_ptr(g, type) : agg_place_ptr(g, type);
}

// Stages a write to a leaf of an aggregate in a record: the leaf's address, its shape's place in
// `shapes`, the value as the leaf's slot holds it, and the bits written if its shape is masked.
void BodyEmitter::stage_leaf(std::span<const RecordShape> shapes,
                             const LValue&                lv,
                             const Plane&                 rhs,
                             llvm::Value*                 dest,
                             llvm::Value*                 shape_no,
                             llvm::Value*                 value,
                             llvm::Value*                 mask) {
    const uint32_t    W = lv.store_width;
    const llvm::Align a1{ 1 }; // records are packed
    const auto        shape = std::ranges::find(shapes, lv.slot_ty, &RecordShape::slot_ty);
    assert(shape != shapes.end() && "the plan has every leaf a record holds");
    b_.CreateAlignedStore(slot_ptr(lv), dest, a1);
    b_.CreateAlignedStore(b_.getInt32(static_cast<uint32_t>(shape - shapes.begin())), shape_no, a1);
    const LeafPlanes to = planes_at(*shape, value, /*packed=*/true);
    if (!lv.four_state) {
        b_.CreateAlignedStore(place_val(lv, must_of(rhs, false), W), to.mm, a1);
    } else {
        llvm::Value* z = place_val(lv, rhs.z, W);
        b_.CreateAlignedStore(
          packed(place_val(lv, must_of(rhs, true), W), place_val(lv, may_of(rhs, true), W), z).mm, to.mm, a1);
        if (lv.has_z) {
            b_.CreateAlignedStore(z, to.z, a1);
        }
    }
    if (mask != nullptr && shape->masked) {
        b_.CreateAlignedStore(store_mask(lv, W), mask, a1);
    }
}

// Performs the update a record made by stage_leaf holds, and tells whether the value changed.
llvm::Value* BodyEmitter::commit_staged_leaf(std::span<const RecordShape> shapes,
                                             llvm::Value*                 dest,
                                             llvm::Value*                 shape_no,
                                             llvm::Value*                 value,
                                             llvm::Value*                 mask) {
    const auto commit = [&](const RecordShape& shape) {
        return update_changes(
          shape, planes_at(shape, dest), planes_at(shape, value, /*packed=*/true), shape.masked ? mask : nullptr);
    };
    assert(!shapes.empty() && "a queue exists only for leaves the plan sends to it");
    if (shapes.size() == 1) {
        return commit(shapes.front());
    }
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* bad  = llvm::BasicBlock::Create(ctx_, "leaf.bad", fn);
    auto* done = llvm::BasicBlock::Create(ctx_, "leaf.done", fn);
    auto* sw   = b_.CreateSwitch(shape_no, bad, static_cast<unsigned>(shapes.size()));
    b_.SetInsertPoint(bad);
    b_.CreateUnreachable();
    b_.SetInsertPoint(done);
    auto* changed = b_.CreatePHI(b_.getInt1Ty(), static_cast<unsigned>(shapes.size()));
    for (uint32_t k = 0; k < shapes.size(); ++k) {
        auto* arm = llvm::BasicBlock::Create(ctx_, "leaf.shape", fn, done);
        sw->addCase(b_.getInt32(k), arm);
        b_.SetInsertPoint(arm);
        changed->addIncoming(commit(shapes[k]), b_.GetInsertBlock());
        b_.CreateBr(done);
    }
    b_.SetInsertPoint(done);
    return changed;
}

void BodyEmitter::emit_agg_nba(const LValue& lv, Plane rhs) {
    emit_trace_nba(nullptr, trace_nba_of(lv, rhs, false), RT_TRACE_NBA_AGG);
    const SignalSlot& s = design_.slot_of(lv.sig);
    const llvm::Align a1{ 1 };
    auto*             rt     = design_.agg_rec_ty(s);
    const auto        stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value*      rec = b_.CreateCall(RUNTIME_FN(rt_nba_arr_slot), { agg_id_value(lv.sig), b_.getInt32(stride) });
    const uint32_t    payload = design_.agg_rec_payload(s);
    stage_leaf(s.rec_shapes,
               lv,
               rhs,
               b_.CreateStructGEP(rt, rec, 0),
               b_.CreateStructGEP(rt, rec, 1),
               b_.CreateStructGEP(rt, rec, payload),
               s.rec_masked ? b_.CreateStructGEP(rt, rec, payload + 1) : nullptr);
    if (s.vif_rec) {
        // Resolution order: through a handle the instance it named, in a subroutine the formal-0 instance.
        llvm::Value* ctx = lv.vif_ctx;
        if (ctx == nullptr && ctx_override_for(s)) {
            ctx = ctx_override_;
        }
        if (ctx == nullptr) {
            ctx = design_.ensure_ctx(s.anchor);
        }
        b_.CreateAlignedStore(ctx, b_.CreateStructGEP(rt, rec, design_.agg_rec_ctx(s)), a1);
    }
}

void BodyEmitter::emit_agg_array_commit(Signal sig, llvm::Value* /*state*/) {
    const SignalSlot& s      = design_.slot_of(sig);
    const uint32_t    idx    = design_.agg_buf_idx(sig);
    auto*             rt     = design_.agg_rec_ty(s);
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
    auto* k   = b_.CreatePHI(b_.getInt32Ty(), 2);
    auto* any = b_.CreatePHI(b_.getInt1Ty(), 2);
    k->addIncoming(b_.getInt32(0), entry);
    any->addIncoming(b_.getFalse(), entry);
    b_.CreateCondBr(b_.CreateICmpULT(k, count), body, done);
    b_.SetInsertPoint(body);
    llvm::Value*   rec     = b_.CreateInBoundsGEP(i8, base, { b_.CreateMul(k, b_.getInt32(stride)) });
    llvm::Value*   dest    = b_.CreateAlignedLoad(raw_ptr_ty(), b_.CreateStructGEP(rt, rec, 0), llvm::Align{ 1 });
    llvm::Value*   shape   = b_.CreateAlignedLoad(b_.getInt32Ty(), b_.CreateStructGEP(rt, rec, 1), llvm::Align{ 1 });
    const uint32_t payload = design_.agg_rec_payload(s);
    llvm::Value*   changed = commit_staged_leaf(s.rec_shapes,
                                                dest,
                                                shape,
                                                b_.CreateStructGEP(rt, rec, payload),
                                                s.rec_masked ? b_.CreateStructGEP(rt, rec, payload + 1) : nullptr);
    const bool     waited  = design_.signal_has_waiters(sig);
    // vif member: wake per record (records may name different instances).
    if (s.vif_rec && waited) {
        llvm::Value* rec_ctx = b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(rt, rec, design_.agg_rec_ctx(s)));
        CtxOverride  ov(*this, rec_ctx, s.anchor);
        service_level_change(sig, changed);
    }
    any->addIncoming(b_.CreateOr(any, changed), b_.GetInsertBlock());
    k->addIncoming(b_.CreateAdd(k, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);
    b_.SetInsertPoint(done);

    if (!s.vif_rec && waited) {
        service_level_change(sig, any);
    }
}

// LRM 7.4.5 / 11.5.1: caller opens the guard; no record for an out-of-bounds index.
void BodyEmitter::emit_array_nba(const LValue& lv, Plane rhs) {
    emit_trace_nba(nullptr, trace_nba_of(lv, rhs, design_.arr_hold_.count(static_cast<uint32_t>(lv.sig)) != 0), RT_TRACE_NBA_ARRAY);
    const uint32_t    W = lv.store_width;
    const SignalSlot& s = design_.slot_of(lv.sig);
    const llvm::Align a1{ 1 };

    // LRM 11.5.1: bounds-checked select restricts mask to in-range bits.
    llvm::Value* mask_w = s.rec_masked ? store_mask(lv, W) : nullptr;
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
    if (s.rec_masked) {
        b_.CreateAlignedStore(mask_w, b_.CreateStructGEP(rt, rec, arr_rec_mask(s)), a1);
    }
    if (s.vif_rec) {
        b_.CreateAlignedStore(record_ptr(s, lv.vif_ctx), b_.CreateStructGEP(rt, rec, arr_rec_ctx(s)), a1);
    }
}

// Pack a freshly-sampled intra-assignment RHS into the record's mm form for a whole-scalar target.
llvm::Value* BodyEmitter::intra_pack_mm(const SignalSlot& s, Plane& rhs) {
    if (rhs.fp != nullptr) {
        rhs = real_to_planes(fp_of(rhs));
    }
    if (!s.four_state) {
        return must_of(rhs, false);
    }
    return rhs.mm;
}

void BodyEmitter::fill_intra_payload(const LValue& lv, Plane rhs, llvm::StructType* rt, llvm::Value* rec) {
    const SignalSlot& s = design_.slot_of(lv.sig);
    if (rhs.fp != nullptr) {
        rhs = real_to_planes(fp_of(rhs));
    }
    if (lv.wide_dyn) {
        // TODO: runtime-offset select on a very wide vector cannot be encoded in the deferred record.
        throw BackendError{ ErrorReason::Unsupported,
                            "nonblocking intra-assignment timing on a runtime-offset "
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
    b_.CreateAlignedStore(mm_val, b_.CreateStructGEP(rt, rec, kIntraValue), a1);
    if (s.has_z) {
        b_.CreateAlignedStore(place_val(lv, rhs.z, W), b_.CreateStructGEP(rt, rec, kIntraZ), a1);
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

void BodyEmitter::fill_intra_agg_payload(const LValue& lv, Plane rhs, llvm::StructType* rt, llvm::Value* rec) {
    const SignalSlot& s       = design_.slot_of(lv.sig);
    const uint32_t    payload = design_.intra_agg_payload(s);
    stage_leaf(s.intra_shapes,
               lv,
               rhs,
               b_.CreateStructGEP(rt, rec, kIntraAggDest),
               b_.CreateStructGEP(rt, rec, kIntraAggShape),
               b_.CreateStructGEP(rt, rec, payload),
               s.intra_masked ? b_.CreateStructGEP(rt, rec, payload + 1) : nullptr);
    if (s.intra_ptr) {
        b_.CreateAlignedStore(
          record_ptr(s, lv.vif_ctx), b_.CreateStructGEP(rt, rec, design_.intra_rec_agg_ctx(s)), llvm::Align{ 1 });
    }
}

// LRM 7.4.5 / 11.5.1: caller opens the guard; no record for an out-of-bounds index.
void BodyEmitter::emit_intra_nba_arm(const LValue& lv, Plane rhs, llvm::Value* ticks, bool restates) {
    const SignalSlot& s      = design_.slot_of(lv.sig);
    llvm::StructType* rt     = design_.intra_rec_ty(s);
    const uint32_t    stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value*      idxv   = intra_id_value(lv);

    llvm::Value* rec =
      b_.CreateCall(design_.intra_rec_rooted(s) ? RUNTIME_FN(rt_intra_alloc_rooted) : RUNTIME_FN(rt_intra_alloc), { idxv, b_.getInt32(stride) });
    b_.CreateStore(idxv, intra_header<&rt_intra_rec::idx>(rec)); // idx routes the fire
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
void BodyEmitter::emit_intra_nba_ordered(const LValue& lv, Plane rhs) {
    if (lv.wide_dyn) {
        // TODO: runtime-offset select of a very wide vector cannot be encoded in the deferred record.
        throw BackendError{ ErrorReason::Unsupported,
                            "nonblocking assignment to a runtime-offset select of a very wide "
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
      b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_intra_ready_count), { intra_id_value(lv) }), b_.getInt32(0));
    b_.CreateCondBr(waiting, copy, cont);

    b_.SetInsertPoint(copy);
    emit_intra_nba_arm(lv, rhs, b_.getInt64(0), /*restates=*/true);
    b_.CreateBr(cont);

    b_.SetInsertPoint(cont);
}

// LRM 10.3.3: deschedule and re-arm on each change; stale records are dropped when they fire.
void BodyEmitter::emit_inertial_arm(const LValue& lv, Plane rhs, llvm::Value* ticks) {
    const SignalSlot& s      = design_.slot_of(lv.sig);
    const llvm::Align a1{ 1 };
    llvm::StructType* rt     = design_.intra_rec_ty(s);
    const uint32_t    stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value*      idxv   = intra_id_value(lv);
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
    b_.CreateStore(idxv, intra_header<&rt_intra_rec::idx>(rec));            // idx routes the fire
    b_.CreateAlignedStore(ep, intra_header<&rt_intra_rec::epoch>(rec), a1); // deschedule stamp
    // LRM 28.16: a delayed gate may have a bit-select lvalue, so the filler must handle both.
    fill_intra_payload(lv, rhs, rt, rec);
    emit_trace_inertial_arm(idxv, rec, ticks, ep);

    auto* nullp    = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    auto  schedule = [&] {
        b_.CreateCall(RUNTIME_FN(rt_wheel_schedule_rel), { wheel_, rec, ticks, inertial_cb_trampoline() });
    };
    auto immediate = [&] { b_.CreateCall(RUNTIME_FN(rt_inertial_cb), { rec, nullp }); };

    auto* zbb  = llvm::BasicBlock::Create(ctx_, "inertial.zero", fn_);
    auto* nzbb = llvm::BasicBlock::Create(ctx_, "inertial.sched", fn_);
    b_.CreateCondBr(b_.CreateICmpEQ(ticks, b_.getInt64(0)), zbb, nzbb);
    b_.SetInsertPoint(zbb);
    immediate();
    b_.CreateBr(contb);
    b_.SetInsertPoint(nzbb);
    schedule();
    b_.CreateBr(contb);
    b_.SetInsertPoint(contb);
}

// When the trigger edge fires, rt_intra_event_fire counts the record down and moves it to the ready list.
void BodyEmitter::emit_intra_event_arm(const LValue&                lv,
                                   Plane                        rhs,
                                   llvm::Value*                 count,
                                   llvm::ArrayRef<llvm::Value*> trig_ids,
                                   llvm::ArrayRef<TraceTrigger> traced) {
    const SignalSlot& s      = design_.slot_of(lv.sig);
    llvm::StructType* rt     = design_.intra_rec_ty(s);
    const uint32_t    stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    llvm::Value*      idxv   = intra_id_value(lv);

    llvm::Value* rec =
      b_.CreateCall(design_.intra_rec_rooted(s) ? RUNTIME_FN(rt_intra_alloc_rooted) : RUNTIME_FN(rt_intra_alloc), { idxv, b_.getInt32(stride) });
    b_.CreateStore(idxv, intra_header<&rt_intra_rec::idx>(rec));
    b_.CreateStore(cast(count, 32, false), intra_header<&rt_intra_rec::count>(rec)); // event countdown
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
    auto* ids     = b_.CreateStructGEP(rt, rec, design_.intra_rec_trigs(s));
    for (uint32_t k = 0; k < trig_ids.size(); ++k) {
        b_.CreateAlignedStore(trig_ids[k], b_.CreateConstInBoundsGEP2_32(arr_ty, ids, 0, k),
                              llvm::Align{ 1 });
    }
    b_.CreateCall(RUNTIME_FN(rt_intra_event_register_group),
                  { ids, b_.getInt32(static_cast<uint32_t>(trig_ids.size())), rec });
}

// Last-armed write to a bit wins (LRM 10.4.2). Array element's destination pointer travels in the record.
void BodyEmitter::emit_intra_commit(Signal sig) {
    assert(design_.recording_ == nullptr && "a whole-signal intra-assignment commit is code of root, never of a shared unit");
    const SignalSlot& s = design_.slot_of(sig);
    if (s.is_agg) {
        emit_intra_agg_commit(sig);
        return;
    }
    const uint32_t    W    = s.width;
    auto*             i32  = b_.getInt32Ty();
    auto*             ptr  = raw_ptr_ty();
    auto*             mmty = int_ty(s.four_state ? 2 * W : W);
    auto*             zty  = int_ty(W);
    auto*             rt   = design_.intra_rec_ty(s);
    const llvm::Align a1{ 1 };
    const uint32_t    idx  = design_.intra_idx(sig);
    const llvm::Align mm_al = llvm::Align(integer_extent(mmty->getIntegerBitWidth()).align);
    const llvm::Align z_al  = llvm::Align(integer_extent(zty->getIntegerBitWidth()).align);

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
    auto* i   = b_.CreatePHI(i32, 2);
    auto* any = b_.CreatePHI(b_.getInt1Ty(), 2);
    i->addIncoming(b_.getInt32(0), pre);
    any->addIncoming(b_.getFalse(), pre);
    b_.CreateCondBr(b_.CreateICmpULT(i, n), body, after);

    b_.SetInsertPoint(body);
    // A wake inside this loop can push onto the list; re-read base per record.
    llvm::Value* rec_base = s.intra_ptr ? b_.CreateCall(RUNTIME_FN(rt_intra_ready_base), { b_.getInt32(idx) }) : base;
    llvm::Value* recp     = b_.CreateLoad(ptr, b_.CreateInBoundsGEP(ptr, rec_base, i));
    LeafPlanes   dest{ .mm = live_mm, .z = live_z };
    if (s.is_array || s.intra_ptr) {
        dest.mm = b_.CreateAlignedLoad(ptr, b_.CreateStructGEP(rt, recp, intra_rec_mm_ptr(s)), a1);
        dest.z  = s.has_z ? b_.CreateAlignedLoad(ptr, b_.CreateStructGEP(rt, recp, intra_rec_z_ptr(s)), a1) : nullptr;
    }
    const LeafPlanes staged{ .mm     = b_.CreateStructGEP(rt, recp, kIntraValue),
                             .z      = s.has_z ? b_.CreateStructGEP(rt, recp, kIntraZ) : nullptr,
                             .packed = true };
    llvm::Value*     mask_at = s.intra_masked ? b_.CreateStructGEP(rt, recp, intra_rec_mask(s)) : nullptr;
    llvm::Value*     changed = any;
    // A member a handle writes wakes and dumps per record, in the record's instance.
    const auto rec_ctx = [&] { return b_.CreateAlignedLoad(ptr, b_.CreateStructGEP(rt, recp, intra_rec_ctx(s)), a1); };
    if (s.is_array) {
        llvm::Value* differs = update_changes(s.shape(), dest, staged, mask_at);
        changed              = b_.CreateOr(any, differs);
        if (s.intra_ptr) {
            CtxOverride ov(*this, rec_ctx(), s.anchor);
            service_level_change(sig, differs);
            vcd_touch_array(sig);
        }
    } else {
        const LeafChange c =
          update_leaf(s.shape(), dest, staged, mask_at == nullptr ? nullptr : b_.CreateAlignedLoad(zty, mask_at, a1));
        if (s.intra_ptr) {
            CtxOverride ov(*this, rec_ctx(), s.anchor);
            service_wait_queue(sig, c.old_mm, c.new_mm, c.old_z, c.new_z, RT_TRACE_CHG_COMMIT);
            vcd_touch_signal(sig);
        }
    }
    any->addIncoming(changed, b_.GetInsertBlock());
    i->addIncoming(b_.CreateAdd(i, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);

    b_.SetInsertPoint(after);
    if (s.intra_ptr) {
    } else if (s.is_array) {
        // Edge semantics rejected for array elements; wake level-only.
        if (design_.signal_has_waiters(sig)) {
            service_level_change(sig, any);
        }
        vcd_touch_array(sig);
    } else {
        if (design_.signal_has_waiters(sig)) {
            llvm::Value* new_mm = b_.CreateAlignedLoad(mmty, live_mm, mm_al);
            llvm::Value* new_z  = s.has_z ? b_.CreateAlignedLoad(zty, live_z, z_al) : nullptr;
            service_wait_queue(sig, old_mm, new_mm, old_z, new_z, RT_TRACE_CHG_COMMIT);
        }
        vcd_touch_signal(sig);
    }
    // Only the n records this commit applied are released; the wake above can release its own records.
    b_.CreateCall(design_.intra_rec_rooted(s) ? RUNTIME_FN(rt_intra_release_rooted) : RUNTIME_FN(rt_intra_release), { b_.getInt32(idx), n });
    b_.CreateBr(skip);

    b_.SetInsertPoint(skip);
}

void BodyEmitter::emit_intra_agg_commit(Signal sig) {
    const SignalSlot& s   = design_.slot_of(sig);
    auto*             i32 = b_.getInt32Ty();
    auto*             ptr = raw_ptr_ty();
    auto*             rt  = design_.intra_rec_ty(s);
    const llvm::Align a1{ 1 };
    const uint32_t    idx = design_.intra_idx(sig);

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
    auto* k   = b_.CreatePHI(i32, 2);
    auto* any = b_.CreatePHI(b_.getInt1Ty(), 2);
    k->addIncoming(b_.getInt32(0), pre);
    any->addIncoming(b_.getFalse(), pre);
    b_.CreateCondBr(b_.CreateICmpULT(k, n), body, after);

    b_.SetInsertPoint(body);
    // A wake inside this loop can push onto the list; re-read base per record.
    llvm::Value*   rec_base = s.intra_ptr ? b_.CreateCall(RUNTIME_FN(rt_intra_ready_base), { b_.getInt32(idx) }) : base;
    llvm::Value*   recp     = b_.CreateLoad(ptr, b_.CreateInBoundsGEP(ptr, rec_base, k));
    llvm::Value*   dest    = b_.CreateAlignedLoad(ptr, b_.CreateStructGEP(rt, recp, kIntraAggDest), a1);
    llvm::Value*   shape   = b_.CreateAlignedLoad(i32, b_.CreateStructGEP(rt, recp, kIntraAggShape), a1);
    const uint32_t payload = design_.intra_agg_payload(s);
    llvm::Value*   changed = commit_staged_leaf(s.intra_shapes,
                                                dest,
                                                shape,
                                                b_.CreateStructGEP(rt, recp, payload),
                                                s.intra_masked ? b_.CreateStructGEP(rt, recp, payload + 1) : nullptr);
    if (s.intra_ptr) {
        llvm::Value* rec_ctx =
          b_.CreateAlignedLoad(ptr, b_.CreateStructGEP(rt, recp, design_.intra_rec_agg_ctx(s)), a1);
        CtxOverride ov(*this, rec_ctx, s.anchor);
        service_level_change(sig, changed);
    }
    any->addIncoming(b_.CreateOr(any, changed), b_.GetInsertBlock());
    k->addIncoming(b_.CreateAdd(k, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);

    b_.SetInsertPoint(after);
    if (!s.intra_ptr && design_.signal_has_waiters(sig)) {
        service_level_change(sig, any);
    }
    b_.CreateCall(design_.intra_rec_rooted(s) ? RUNTIME_FN(rt_intra_release_rooted) : RUNTIME_FN(rt_intra_release), { b_.getInt32(idx), n });
    b_.CreateBr(skip);

    b_.SetInsertPoint(skip);
}

void BodyEmitter::emit_array_commit(Signal sig, llvm::Value* state) {
    (void)state;
    const SignalSlot& s      = design_.slot_of(sig);
    const uint32_t    W      = s.width;
    auto*             i32    = b_.getInt32Ty();
    auto*             ptr    = raw_ptr_ty();
    auto*             i8     = b_.getInt8Ty();
    auto*             zty    = int_ty(W);
    auto*             rt     = arr_rec_ty(s);
    const uint32_t    stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(rt));
    const llvm::Align a1{ 1 };

    llvm::Value* n    = b_.CreateCall(RUNTIME_FN(rt_nba_arr_count), { b_.getInt32(design_.arr_idx(sig)) });
    llvm::Value* base = b_.CreateCall(RUNTIME_FN(rt_nba_arr_base), { b_.getInt32(design_.arr_idx(sig)) });
    auto*        fn    = b_.GetInsertBlock()->getParent();
    auto*        head  = llvm::BasicBlock::Create(ctx_, "arr.head", fn);
    auto*        body  = llvm::BasicBlock::Create(ctx_, "arr.body", fn);
    auto*        done  = llvm::BasicBlock::Create(ctx_, "arr.done", fn);
    auto*        entry = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(i32, 2);
    auto* any = b_.CreatePHI(b_.getInt1Ty(), 2);
    idx->addIncoming(b_.getInt32(0), entry);
    any->addIncoming(b_.getFalse(), entry);
    b_.CreateCondBr(b_.CreateICmpULT(idx, n), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* recp   = b_.CreateInBoundsGEP(i8, base, b_.CreateMul(idx, b_.getInt32(stride)));
    // LRM 10.6.2: a force or assign active now drops this record, as the block commit does.
    llvm::BasicBlock* next = nullptr;
    if (const auto h = design_.arr_hold_.find(static_cast<uint32_t>(sig)); h != design_.arr_hold_.end()) {
        const auto same_instance = [&](Signal state) {
            return state == NbaHold::no_hold || design_.slot_of(state).anchor == s.anchor;
        };
        if (!same_instance(h->second.force) || !same_instance(h->second.assign)) {
            internal_error("internal: a member's force state is not in the member's instance");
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
    const LeafPlanes dest{ .mm = b_.CreateLoad(ptr, b_.CreateStructGEP(rt, recp, 0)),
                           .z =
                             s.has_z ? b_.CreateLoad(ptr, b_.CreateStructGEP(rt, recp, arr_rec_z_ptr(s))) : nullptr };
    const LeafPlanes staged{ .mm     = b_.CreateStructGEP(rt, recp, 1),
                             .z      = s.has_z ? b_.CreateStructGEP(rt, recp, arr_rec_z_val(s)) : nullptr,
                             .packed = true };
    llvm::Value*     mask_at = s.rec_masked ? b_.CreateStructGEP(rt, recp, arr_rec_mask(s)) : nullptr;
    llvm::Value*     changed = any;
    if (s.vif_rec) {
        // Wakes per record, as records may land in different instances.
        const LeafChange c =
          update_leaf(s.shape(), dest, staged, mask_at == nullptr ? nullptr : b_.CreateAlignedLoad(zty, mask_at, a1));
        llvm::Value* rec_ctx = b_.CreateLoad(ptr, b_.CreateStructGEP(rt, recp, arr_rec_ctx(s)));
        CtxOverride  ov(*this, rec_ctx, s.anchor);
        service_wait_queue(sig, c.old_mm, c.new_mm, c.old_z, c.new_z, RT_TRACE_CHG_COMMIT);
        vcd_touch_signal(sig);
    } else {
        assert(next == nullptr && "only a record a handle can make tests the force state");
        changed = b_.CreateOr(any, update_changes(s.shape(), dest, staged, mask_at));
    }
    if (next != nullptr) {
        b_.CreateBr(next);
        b_.SetInsertPoint(next);
    }
    any->addIncoming(changed, b_.GetInsertBlock());
    idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);

    b_.SetInsertPoint(done);
    // vif member already woke per record.
    if (!s.vif_rec && design_.signal_has_waiters(sig)) {
        service_level_change(sig, any);
    }
}

} // namespace clotho::ir::backend
