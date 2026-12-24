
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// Stop emitting once a `ret` terminates the block.
void BodyEmitter::lower_region(std::span<const Index> region) {
    // Bump the NBA segment epoch so a nested region's NBAs do not share a block commit.
    ++cur_seg_epoch_;
    for (Index i : region) {
        const Inst::Tag t = ir_->tag(i);
        emit_feedback_probe(i, feedback::ProbeKind::Reach);
        // The branches `i`'s own lowering adds are keyed by it, in order; a nested
        // region's instructions key their own.
        const uint32_t outer_inst = std::exchange(gen_inst_, static_cast<uint32_t>(i));
        const uint32_t outer_seq  = std::exchange(gen_seq_, 0);
        try {
            lower_inst(i);
        } catch (BackendError& e) {
            // Only fill an empty span so an inner instruction keeps its location.
            if (!e.span.valid()) {
                e.span = SourceSpan{ ir_->loc(i), ir_->end(i) };
            }
            gen_inst_ = outer_inst;
            gen_seq_  = outer_seq;
            throw;
        }
        gen_inst_ = outer_inst;
        gen_seq_  = outer_seq;
        const bool held = std::exchange(holds_event_nets_, false);
        if (b_.GetInsertBlock()->hasTerminator()) {
            assert(!held && "an operation on a container goes on to the next instruction");
            break;
        }
        if (held) {
            emit_event_net_release();
        }
        emit_xz_audit(i);
        if (tag_info(t).suspends) {
            emit_resume_polls();
        }
        emit_feedback_probe(i, feedback::ProbeKind::After);
    }
    ++cur_seg_epoch_;
}

// Keeps merge edges from being appended after a `ret`.
void BodyEmitter::branch_to(llvm::BasicBlock* bb) {
    if (!b_.GetInsertBlock()->hasTerminator()) {
        b_.CreateBr(bb);
    }
}

Plane BodyEmitter::value_of(Index i) const {
    return member_.values[static_cast<uint32_t>(i)];
}

// No storage or ABI boundary holds a 2-state value packed. Pack/unpack happens at the boundary.
void BodyEmitter::set_value(Index i, Plane p) {
    member_.values[static_cast<uint32_t>(i)] = p;
}

void BodyEmitter::set_lvalue(Index i, Guarded lv) {
    member_.lvals[static_cast<uint32_t>(i)] = std::move(lv);
}

llvm::Value* BodyEmitter::str_of(Index i) const {
    return member_.strs[static_cast<uint32_t>(i)];
}

void BodyEmitter::set_str(Index i, llvm::Value* handle) {
    member_.strs[static_cast<uint32_t>(i)] = handle;
}

// A waited-on string write must sit inside a str_chg_snapshot/str_chg_after bracket to avoid a missed notify.
llvm::Value* BodyEmitter::lv_string_ptr(const Guarded& g, StringUse use) {
    if (use == StringUse::Write && !g.in_entry && (g.chg != nullptr || str_signal_waited(g)) && str_chg_open_ == 0) {
        throw BackendError{ ErrorReason::Internal,
                            "internal: write to a waited-on string outside a change-notify "
                            "bracket (LRM 9.4.2)" };
    }
    const auto form = [&](const LValue& lv) { return slot_ptr(lv); };
    // Invalid elements redirect to the sink handle (LRM 7.4.5, 7.5.1, Table 7-1).
    const auto sink = [&]() -> llvm::Value* {
        llvm::Value* s = str_sink_global();
        b_.CreateCall(RUNTIME_FN(rt_string_deinit), { s });
        emit_str_init(s);
        return s;
    };
    return g.pointer_or(b_, form, sink);
}

llvm::Value* Emitter::str_sink_global() {
    if (env_->str_sink == nullptr) {
        llvm::Constant* init = str_empty_const();
        env_->str_sink = new llvm::GlobalVariable(env_->llmod, str_slot_ty(), /*isConstant=*/false,
                                             llvm::GlobalValue::InternalLinkage, init,
                                             "clotho.str.sink");
    }
    return env_->str_sink;
}

// Shared read-only empty handle. Consumers borrow and deep-copy what they keep.
llvm::Value* Emitter::str_empty_global() {
    if (env_->str_empty == nullptr) {
        env_->str_empty = new llvm::GlobalVariable(env_->llmod, str_slot_ty(), /*isConstant=*/true,
                                                   llvm::GlobalValue::InternalLinkage, str_empty_const(),
                                                   "clotho.str.empty");
    }
    return env_->str_empty;
}

bool BodyEmitter::produces_string_temp(Index i) {
    switch (ir_->tag(i)) {
        case Inst::Tag::StrUpper:
        case Inst::Tag::StrLower:
        case Inst::Tag::StrSubstr:
        case Inst::Tag::StrFromPacked:
        case Inst::Tag::Sformatf:
        case Inst::Tag::EnumName:
        case Inst::Tag::ContainerFmtP:
        case Inst::Tag::TaggedFmtP:
        case Inst::Tag::StrRepl:
            return true;
        // `p.get_randstate()` renders a fresh string (LRM 9.7); every other
        // process query yields a word.
        case Inst::Tag::CoverQuery:
        case Inst::Tag::ProcQuery:
            return type_of(i).is_string;
        case Inst::Tag::Constant:
        case Inst::Tag::Concat:
        case Inst::Tag::Call:
        case Inst::Tag::CallVirtual:
        // A pop of a string-element queue relocates the element into its own temp handle.
        case Inst::Tag::QueuePopBack:
        case Inst::Tag::QueuePopFront:
            return type_of(i).is_string;
        default:
            return false;
    }
}

// `BodyEmitter::forwarded_string_store` lives in Peepholes.cpp.

FunctionId BodyEmitter::call_func_id(Index i) const {
    return ir_->tag(i) == Inst::Tag::CallVirtual
               ? ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra).func
               : ir_->extra_data<CallInfo>(ir_->payload(i).extra).func;
}

// Allocated in the prologue so loops reuse capacity. Forwarded concats use the target handle directly.
void BodyEmitter::build_str_temps() {
    for (size_t k = 0; k < ir_->inst_count(); ++k) {
        const auto i = static_cast<Index>(k);
        if (ir_->tag(i) == Inst::Tag::InstPath) {
            set_str(i, inst_path_handle(body_scope()));
            continue;
        }
        if (!produces_string_temp(i)) {
            continue;
        }
        if (ir_->tag(i) == Inst::Tag::Concat && k + 2 < ir_->inst_count() &&
            forwarded_string_store(static_cast<Index>(k + 2))) {
            const Inst::Payload& lp = ir_->payload(static_cast<Index>(k + 1));
            // Guard names the access at k + 1, not a stale cur_inst_.
            cur_inst_ = static_cast<Index>(k + 1);
            const LValue lv = ir_->tag(static_cast<Index>(k + 1)) == Inst::Tag::Signal
                                ? signal_lvalue(lp.signal)
                                : local_lvalue(lp.local.index);
            set_str(i, lv_string_ptr(lv, StringUse::Place));
            continue;
        }
        auto* temp = entry_alloca(str_slot_ty(), "str.tmp");
        temp->setAlignment(llvm::Align(alignof(rt_string)));
        emit_str_init(temp);
        set_str(i, temp);
        member_.str_temps.push_back(temp);
    }
}

Ref BodyEmitter::call_return_type(Index i) const {
    if (ir_->tag(i) == Inst::Tag::Call) {
        return mod_.function(ir_->extra_data<CallInfo>(ir_->payload(i).extra).func).return_type;
    }
    if (ir_->tag(i) == Inst::Tag::CallVirtual) {
        // The statically-resolved prototype: every override shares its return
        // type (LRM 8.20), which is what sizes the result buffer.
        return mod_.function(ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra).func).return_type;
    }
    return Ref::Invalid;
}

void BodyEmitter::emit_agg_proto_fill(llvm::Value* dst, const DynElem& e) {
    const uint64_t size = storage_.extent(e.elem_type).bytes;
    b_.CreateMemCpy(dst, llvm::MaybeAlign(), design_.agg_proto_global(e.elem_type), llvm::MaybeAlign(), b_.getInt64(size));
}

void BodyEmitter::lower_inst(Index i) {
    // The dereference guard below (emit_ref_epoch_check) reports against the
    // access that faulted, which is this instruction; nothing else reads it.
    cur_inst_              = i;
    const Inst::Payload& p = ir_->payload(i);
    switch (ir_->tag(i)) {
        // Lvalue derivation: record a descriptor, emit no value.
        case Inst::Tag::Signal:
            set_lvalue(i, signal_lvalue(p.signal));
            return;
        case Inst::Tag::Local:
            set_lvalue(i, local_lvalue(p.local.index));
            return;
        // The path of a place, which the operation that uses it walks (BodyEmitter::place).
        case Inst::Tag::BitSelect:
        case Inst::Tag::PartSelect:
        case Inst::Tag::DynPartSelect:
        case Inst::Tag::ElemSelect:
        case Inst::Tag::ArrSlice:
        case Inst::Tag::MemberSelect:
        case Inst::Tag::AssocSelect:
        case Inst::Tag::AssocDefault:
            return;
        case Inst::Tag::IfaceRef: {
            // The handle a `vif = bus;` stores: the address of that instance's
            // context record, as an i64 (LRM 25.9). A link-time constant.
            const auto info = ir_->extra_data<IfaceInst>(p.extra);
            const uint32_t anchor = design_.tree_.of_scope(info.scope);
            if (anchor == InstanceTree::none) {
                throw BackendError{ ErrorReason::Internal, "internal: virtual interface names an unanchored scope" };
            }
            set_value(i, two_val(b_.CreatePtrToInt(design_.ensure_ctx(anchor), b_.getInt64Ty())));
            return;
        }
        case Inst::Tag::IfaceSignal: {
            const auto   rep    = ir_->extra_data<IfaceMember>(p.op_extra.extra).signal;
            llvm::Value* handle = must_of(p.op_extra.op);
            emit_null_handle_check(handle, i, NullKind::Iface);
            llvm::Value* ctx = b_.CreateIntToPtr(handle, raw_ptr_ty());
            CtxOverride  ov(*this, ctx, design_.slot_of(rep).anchor);
            LValue       lv = signal_lvalue(rep);
            lv.vif_ctx      = ctx;
            set_lvalue(i, lv);
            return;
        }
        case Inst::Tag::ClassNew: {
            // The allocator returns the object's first byte already zeroed, so no memset is needed.
            const Ref       class_ref = p.ref;
            llvm::Value*    body      = nullptr;
            // The statement, for the allocator's located fatal (--gc-heap-max, or the
            // system refusing memory). Only the cold slow path reads it.
            llvm::Constant* site = alloc_site_global(loc_text(i), "class object");
            if (design_.gc_alloc_is_inline(class_ref)) {
                body = emit_gc_alloc_fast(class_ref, site);
            } else {
                body = b_.CreateCall(RUNTIME_FN(rt_gc_alloc),
                                     { gc_mutator_cur(), b_.getInt64(design_.gc_object_bytes(class_ref)),
                                       design_.class_gc_map_global(class_ref), site });
            }
            // LRM 8.20, 8.16. Store the descriptor before initializing the body because event
            // initialization can collect, and rt_gc_find_object recognizes objects by this word.
            b_.CreateStore(design_.class_vptr(class_ref), b_.CreateStructGEP(design_.members_ty(class_ref), body, 0));
            emit_class_body_init(class_ref, body);
            set_value(i, two_val(b_.CreatePtrToInt(body, b_.getInt64Ty())));
            return;
        }
        case Inst::Tag::HandleDeref: {
            llvm::Value* handle = must_of(p.op_type.op);
            emit_null_handle_check(handle, i);
            LValue       lv{};
            lv.type      = p.op_type.type;
            lv.base      = b_.CreateIntToPtr(handle, raw_ptr_ty());
            lv.root_ty   = design_.members_ty(p.op_type.type);
            lv.is_agg    = true;
            lv.is_signal = false;
            // Set the owner even for a fresh ClassNew object because a later property initializer
            // allocation can collect and promote it before this store.
            lv.gc_owner = lv.base;
            set_lvalue(i, lv);
            return;
        }
        case Inst::Tag::ClassIsA: {
            // LRM 8.16. Branch-free via a zeroed sentinel object; null is handled separately.
            const Ref        dest = p.op_type.type;
            const ClassDesc* cd   = mod_.class_desc(dest);
            if (cd == nullptr) {
                throw BackendError{ ErrorReason::Internal, "internal: class without a descriptor" };
            }
            llvm::Value* handle = must_of(p.op_type.op);
            llvm::Value* isnull = b_.CreateICmpEQ(handle, b_.getInt64(0));
            llvm::Value* obj =
              b_.CreateSelect(isnull, null_object_global(), b_.CreateIntToPtr(handle, raw_ptr_ty()));
            llvm::Value*  vptr = b_.CreateLoad(raw_ptr_ty(), obj);
            const int64_t off  = static_cast<int64_t>(4 * class_depth(dest)) - 4 * kMaxClassDepth;
            llvm::Value* ent = b_.CreateLoad(b_.getInt32Ty(), b_.CreateGEP(b_.getInt8Ty(), vptr, b_.getInt64(off)));
            llvm::Value* ok  = b_.CreateICmpEQ(ent, b_.getInt32(cd->type_id));
            set_value(i, two_val(b_.CreateOr(ok, isnull)));
            return;
        }
        case Inst::Tag::ClassImplements: {
            // LRM 8.26.5. Branch-free via a zeroed sentinel object; null is handled separately.
            const Ref                     iface = p.op_type.type;
            const std::optional<uint32_t> id    = mod_.iface_type_id(iface);
            if (!id.has_value()) {
                throw BackendError{ ErrorReason::Internal, "internal: interface class without an id" };
            }
            llvm::Value* handle = must_of(p.op_type.op);
            llvm::Value* isnull = b_.CreateICmpEQ(handle, b_.getInt64(0));
            llvm::Value* obj =
              b_.CreateSelect(isnull, null_object_global(), b_.CreateIntToPtr(handle, raw_ptr_ty()));
            llvm::Value* vptr = b_.CreateLoad(raw_ptr_ty(), obj);
            const int64_t off = desc_field_vptr_offset(/*field=*/1) +
                                static_cast<int64_t>(*id / 64) * 8;
            llvm::Value* word =
              b_.CreateLoad(b_.getInt64Ty(), b_.CreateGEP(b_.getInt8Ty(), vptr, b_.getInt64(off)));
            llvm::Value* bit = b_.CreateAnd(word, b_.getInt64(uint64_t{ 1 } << (*id % 64)));
            llvm::Value* ok  = b_.CreateICmpNE(bit, b_.getInt64(0));
            set_value(i, two_val(b_.CreateOr(ok, isnull)));
            return;
        }

        case Inst::Tag::Load: {
            const Guarded lv = place(p.unary, Access::Read);
            // A place reached through a virtual interface resolves every
            // def-relative base against the instance the handle named.
            CtxOverride ov(*this, lv.vif_ctx, design_.lvalue_ctx_anchor(lv));
            emit_bounds_reports(lv, /*is_write=*/false);
            if (lv.is_handle) {
                // A container handle has no plane value; every legal consumer uses the dedicated ops.
                throw BackendError{ ErrorReason::Internal, "internal: plane load of a container handle" };
            }
            if (lv.is_string) {
                // Returns the storage handle pointer, not a copy. Consumers deep-copy on write.
                set_str(i, lv_string_ptr(lv, StringUse::Read));
                return;
            }
            const ValueType t = type_of(i);
            // A place that may be invalid (an out-of-range or x/z element index, an
            // absent assoc key) reads the element default rather than its storage.
            Plane v = load_guarded(lv);
            if (t.is_real) {
                v = real_plane(planes_to_real(v, t.width));
            }
            set_value(i, v);
            return;
        }
        case Inst::Tag::Store: {
            const Guarded lv = place(p.binary.l, Access::Create);
            CtxOverride   ov(*this, lv.vif_ctx, design_.lvalue_ctx_anchor(lv));
            emit_bounds_reports(lv, /*is_write=*/true);
            if (lv.is_handle) {
                throw BackendError{ ErrorReason::Internal, "internal: plane store to a container handle" };
            }
            if (lv.is_string) {
                // A forwarded concat already built its result in the target.
                // Only a Signal or Local target can be forwarded, so an assoc element never is.
                if (!lv.in_entry && forwarded_string_store(i)) {
                    return;
                }
                // LRM 9.4.2, 6.16. A waited-on string notifies only when characters differ.
                llvm::Value* snap = str_chg_snapshot(lv);
                b_.CreateCall(RUNTIME_FN(rt_string_assign), { lv_string_ptr(lv, StringUse::Write), str_of(p.binary.r),
                                                 alloc_site_global(loc_text(i), "string") });
                str_chg_after(lv, snap);
                return;
            }
            // Placed before the store because a guarded store may branch away.
            // Nothing between the barrier and the store allocates.
            emit_gc_barrier_for(lv);
            if (lv.in_entry) {
                // The array's waiters were told when the entry was found. Invalid writes are no-ops (LRM 7.4.5, 7.8.6).
                lv.when_valid(b_, [&](const LValue& v) { lower_store(v, value_of(p.binary.r)); });
                return;
            }
            // Invalid element writes are no-ops including wait servicing (LRM 7.5.1).
            store_guarded(lv, value_of(p.binary.r));
            // A store of a force or a procedural `assign` is reported after it, when the trace is planted.
            if (ir_->has_override_marks()) {
                if (const OverrideMark* mark = ir_->override_mark(i)) {
                    emit_trace_override(i, *mark, lv);
                }
            }
            return;
        }
        // StoreNbGated hands the target's force / assign state to its commit, which drops
        // the update while force or assign is set.
        case Inst::Tag::StoreNb:
        case Inst::Tag::StoreNbGated: {
            const bool gated = ir_->tag(i) == Inst::Tag::StoreNbGated;
            Index      lv_i  = gated ? p.op_extra.op : p.binary.l;
            Index      rhs_i = gated ? ir_->extra_data<StoreNbGatedInfo>(p.op_extra.extra).value : p.binary.r;
            const Guarded              lv = place(lv_i, Access::Create);
            std::optional<CtxOverride> ov;
            ov.emplace(*this, lv.vif_ctx, design_.lvalue_ctx_anchor(lv));
            emit_bounds_reports(lv, /*is_write=*/true);
            if (gated && lv.is_string) {
                throw BackendError{ ErrorReason::Internal, "internal: a force or assign target is a string" };
            }
            if (lv.is_string) {
                // Must precede value_of because a string operand has no plane form.
                lv.when_valid(b_, [&](const LValue& v) { emit_string_whole_nba(v, rhs_i); });
                return;
            }
            Plane         rhs = value_of(rhs_i);
            if (type_of(rhs_i).is_real) {
                rhs = real_to_planes(fp_of(rhs));
            }
            // Every nonblocking route below stages the value in a shadow or a record
            // the NBA region replays by copy, so this is the one place to check it.
            emit_encoding_check(rhs, type_of(rhs_i).four_state, i);
            // Emit at staging because commit is a runtime memcpy without owner identity.
            // Staged handles stay rooted across any collection before commit.
            emit_gc_barrier_for(lv, design_.gc_store_bytes(lv));
            assert(lv.is_signal && "a nonblocking assignment targets a signal");
            const uint32_t leaf   = design_.nba_.leaf_of(*ir_, lv_i);
            const bool     shadow = design_.nba_.of(lv.sig)[leaf].route == NbaRoute::Shadow;
            // The commit tests the force state: a block's in the writer's instance, the record's of a
            // packed member a handle writes in the instance that holds it. No other commit does.
            if (gated && (lv.is_agg || (!design_.slot_of(lv.sig).vif_rec &&
                                        (!shadow || design_.is_intra_target(lv.sig) ||
                                         ir_->tag(ir_->extra_data<StoreNbGatedInfo>(p.op_extra.extra).force_site) !=
                                           Inst::Tag::Signal)))) {
                throw BackendError{ ErrorReason::Internal,
                                    "internal: a gated nonblocking assignment whose commit does not test the "
                                    "force state" };
            }
            lv.when_valid(b_, [&](const LValue& v) {
                if (shadow) {
                    // block_register enqueues once per segment at the insert point, so it must dominate the rest of the
                    // segment: never inside a conditional when_valid arm.
                    assert(lv.valid() == nullptr && "block NBA staged inside a conditional valid arm");
                    lower_store_nb(v, rhs, leaf, gated ? nba_hold_of(*ir_, i) : NbaHold{});
                } else if (v.is_agg) {
                    emit_agg_nba(v, rhs);
                } else {
                    emit_array_nba(v, rhs);
                }
                // Timed-NBA signals use the member's record list; the record carries the instance.
                if (!gated && design_.is_intra_target(v.sig)) {
                    ov.reset();
                    emit_intra_nba_ordered(v, rhs);
                }
            });
            return;
        }
        case Inst::Tag::AggCopy: {
            const auto info = ir_->extra_data<AggCopyInfo>(p.op_extra.extra);
            const Guarded dlv  = place(p.op_extra.op, Access::Create);
            const Guarded slv  = place(info.src, Access::Read);
            emit_bounds_reports(dlv, /*is_write=*/true);
            emit_bounds_reports(slv, /*is_write=*/false);
            // Emit before the guard so whole-record copies of handles are logged.
            emit_gc_barrier_for(
              dlv, std::max<uint64_t>(storage_.extent(copied_type(info, dlv)).bytes, 2 * sizeof(void*)));
            // LRM 7.4.5.
            dlv.when_valid(b_, [&](const LValue& d) { emit_agg_copy(info, d, slv, loc_text(i)); });
            return;
        }

        // Nonblocking intra-assignment delay (`x <= #d y`, LRM 9.4.5): sample the RHS now
        // into a deferred record, arm it on the wheel for `now + d`, and continue without suspending.
        case Inst::Tag::StoreNbDelay: {
            const auto    info  = ir_->extra_data<StoreNbDelayInfo>(p.op_extra.extra);
            const Guarded lv    = place(p.op_extra.op, Access::Create);
            emit_bounds_reports(lv, /*is_write=*/true);
            // Log the design-state card at arm time so a collection between arm and commit cannot miss it.
            assert(lv.gc_owner == nullptr && "a deferred store targets a signal");
            emit_gc_barrier_for(lv, design_.gc_store_bytes(lv));
            const Plane   rhs   = value_of(info.value);
            emit_encoding_check(rhs, type_of(info.value).four_state, i);
            llvm::Value*  ticks = cast(must_of(info.delay), 64, false);
            // LRM 7.4.5, 11.5.1. Do not arm an invalid index.
            lv.when_valid(b_, [&](const LValue& v) { emit_intra_nba_arm(v, rhs, ticks, /*restates=*/false); });
            return;
        }

        // LRM 10.3.3.
        case Inst::Tag::StoreInertialDelay: {
            const auto    info  = ir_->extra_data<StoreNbDelayInfo>(p.op_extra.extra);
            const Guarded lv    = place(p.op_extra.op, Access::Create);
            assert(lv.gc_owner == nullptr && "a deferred store targets a signal");
            const Plane   rhs   = value_of(info.value);
            emit_encoding_check(rhs, type_of(info.value).four_state, i);
            llvm::Value*  ticks = cast(must_of(info.delay), 64, false);
            lv.when_valid(b_, [&](const LValue& v) { emit_inertial_arm(v, rhs, ticks); });
            return;
        }

        // LRM 9.4.5.
        case Inst::Tag::StoreNbEvent: {
            const auto    info  = ir_->extra_data<StoreNbEventInfo>(p.op_extra.extra);
            const Guarded lv    = place(p.op_extra.op, Access::Create);
            emit_bounds_reports(lv, /*is_write=*/true);
            assert(lv.gc_owner == nullptr && "a deferred store targets a signal");
            emit_gc_barrier_for(lv, design_.gc_store_bytes(lv));
            const Plane  rhs   = value_of(info.value);
            emit_encoding_check(rhs, type_of(info.value).four_state, i);
            llvm::Value* count = must_of(info.count);
            llvm::SmallVector<llvm::Value*, 4> ids;
            for (const IntraTrigger& tr : ir_->intra_trigs(p.op_extra.extra)) {
                ids.push_back(trigger_id_value(tr.signal, tr.edge));
            }
            llvm::SmallVector<TraceTrigger, 4> traced;
            if (trace_on()) {
                for (const IntraTrigger& tr : ir_->intra_trigs(p.op_extra.extra)) {
                    const bool is_event = mod_.signal(tr.signal).is_event;
                    traced.push_back({ is_event ? event_obj_for(tr.signal) : storage_ptr(design_.slot_of(tr.signal)),
                                       is_event ? static_cast<uint32_t>(RT_TRACE_OBJ) : static_cast<uint32_t>(tr.edge) });
                }
            }
            // Out-of-range variable index: register nothing.
            lv.when_valid(b_, [&](const LValue& v) { emit_intra_event_arm(v, rhs, count, ids, traced); });
            return;
        }

        case Inst::Tag::DynArrayNew:
            lower_dyn_array_new(i);
            return;
        case Inst::Tag::DynArrayNewInit:
            lower_dyn_array_new_init(i);
            return;
        case Inst::Tag::DynArraySize:
            lower_dyn_array_size(i);
            return;
        case Inst::Tag::DynArrayDelete:
            lower_container_delete_all(i);
            return;
        case Inst::Tag::DynArrayCopy:
            lower_dyn_array_copy(i);
            return;
        case Inst::Tag::DynArrayCopyQueue:
            lower_dyn_array_copy_queue(i);
            return;

        case Inst::Tag::QueueSize:
            lower_queue_size(i);
            return;
        case Inst::Tag::QueuePushBack:
            lower_queue_push(i, /*front=*/false);
            return;
        case Inst::Tag::QueuePushFront:
            lower_queue_push(i, /*front=*/true);
            return;
        case Inst::Tag::QueuePopBack:
            lower_queue_pop(i, /*front=*/false);
            return;
        case Inst::Tag::QueuePopFront:
            lower_queue_pop(i, /*front=*/true);
            return;
        case Inst::Tag::QueueInsert:
            lower_queue_insert(i);
            return;
        case Inst::Tag::QueueDeleteIdx:
            lower_queue_delete_idx(i);
            return;
        case Inst::Tag::QueueDeleteAll:
            lower_container_delete_all(i);
            return;
        case Inst::Tag::QueueCopy:
            lower_queue_copy(i);
            return;
        case Inst::Tag::QueueCopyDyn:
            lower_queue_copy_dynarr(i);
            return;
        case Inst::Tag::HandleCopyNb:
            emit_handle_whole_nba(i);
            return;
        case Inst::Tag::QueueAppendRange:
            lower_queue_append_range(i);
            return;

        case Inst::Tag::DynArrayReverse:
            lower_dyn_array_reverse(i);
            return;
        case Inst::Tag::DynArraySort:
            lower_dyn_array_sort(i, /*reversed=*/false);
            return;
        case Inst::Tag::DynArrayRsort:
            lower_dyn_array_sort(i, /*reversed=*/true);
            return;
        case Inst::Tag::DynArrayShuffle:
            lower_dyn_array_shuffle(i);
            return;
        case Inst::Tag::QueueReverse:
            lower_queue_reverse(i);
            return;
        case Inst::Tag::QueueSort:
            lower_queue_sort(i, /*reversed=*/false);
            return;
        case Inst::Tag::QueueRsort:
            lower_queue_sort(i, /*reversed=*/true);
            return;
        case Inst::Tag::QueueShuffle:
            lower_queue_shuffle(i);
            return;

        case Inst::Tag::AssocNum:
            lower_assoc_num(i);
            return;
        case Inst::Tag::AssocExists:
            lower_assoc_exists(i);
            return;
        case Inst::Tag::AssocDeleteKey:
            lower_assoc_delete_key(i);
            return;
        case Inst::Tag::AssocDeleteAll:
            lower_assoc_delete_all(i);
            return;
        case Inst::Tag::ContainerReset:
            lower_container_reset(i);
            return;
        case Inst::Tag::AssocCopy:
            lower_assoc_copy(i);
            return;
        case Inst::Tag::AssocFirst:
        case Inst::Tag::AssocLast:
        case Inst::Tag::AssocNext:
        case Inst::Tag::AssocPrev:
            lower_assoc_traverse(i, ir_->tag(i));
            return;

        case Inst::Tag::Constant: {
            const Value& v = std::get<Value>(mod_.pool.get(p.ref));
            if (std::get<Type>(mod_.pool.get(v.type)).kind == Type::Kind::String) {
                lower_string_constant(i, p.ref);
                return;
            }
            set_value(i, lower_constant(p.ref));
            return;
        }

        case Inst::Tag::Add:
        case Inst::Tag::Sub:
        case Inst::Tag::Mul:
            set_value(i, lower_arith(ir_->tag(i), value_of(p.binary.l), value_of(p.binary.r),
                                     type_of(p.binary.l).four_state));
            return;

        case Inst::Tag::UDiv:
        case Inst::Tag::SDiv:
        case Inst::Tag::UMod:
        case Inst::Tag::SMod:
            // Wide operands legalize to the 128-bit __udivti3 / __umodti3 (and signed
            // siblings) libcalls, resolved from compiler-rt/libgcc in the JIT.
            set_value(i, lower_divmod(ir_->tag(i), value_of(p.binary.l), value_of(p.binary.r),
                                      type_of(p.binary.l).four_state));
            return;

        case Inst::Tag::Pow: {
            // The exponent is self-determined; both signs feed Table 11-4's signed corners.
            const auto info = ir_->extra_data<PowInfo>(p.op_extra.extra);
            set_value(i, lower_pow(value_of(p.op_extra.op), type_of(p.op_extra.op).four_state, value_of(info.exp),
                                   type_of(info.exp).four_state, info.base_signed != 0, info.exp_signed != 0));
            return;
        }

        case Inst::Tag::Band:
        case Inst::Tag::Bor:
        case Inst::Tag::Bxor:
        case Inst::Tag::Bxnor:
            set_value(i, lower_bitwise(ir_->tag(i), value_of(p.binary.l), value_of(p.binary.r),
                                       type_of(p.binary.l).four_state));
            return;
        case Inst::Tag::WireRes:
        case Inst::Tag::WandRes:
        case Inst::Tag::WorRes:
            set_value(i, lower_net_res(i));
            return;
        case Inst::Tag::StrengthRes:
            set_value(i, lower_strength_res(i));
            return;
        case Inst::Tag::Bnot:
            set_value(i, lower_bnot(value_of(p.unary), type_of(p.unary).four_state));
            return;

        case Inst::Tag::RedAnd:
        case Inst::Tag::RedOr:
        case Inst::Tag::RedXor:
            set_value(i, lower_reduce(ir_->tag(i), value_of(p.unary), type_of(p.unary).four_state));
            return;

        case Inst::Tag::Clog2:
            set_value(i, lower_clog2(value_of(p.unary), type_of(p.unary).four_state));
            return;

        case Inst::Tag::Ctz:
        case Inst::Tag::Clz:
            set_value(i, lower_bit_index(ir_->tag(i), value_of(p.unary), type_of(p.unary).four_state));
            return;

        case Inst::Tag::CountBits:
            set_value(i,
                      lower_count_bits(value_of(p.op_extra.op), type_of(p.op_extra.op).four_state,
                                       ir_->extra_data<CountBitsInfo>(p.op_extra.extra).mask));
            return;

        case Inst::Tag::OneHot:
            set_value(i, lower_onehot(value_of(p.unary), type_of(p.unary).four_state, /*allow_zero=*/false));
            return;

        case Inst::Tag::OneHot0:
            set_value(i, lower_onehot(value_of(p.unary), type_of(p.unary).four_state, /*allow_zero=*/true));
            return;

        case Inst::Tag::IsUnknown:
            set_value(i, lower_isunknown(value_of(p.unary), type_of(p.unary).four_state));
            return;

        case Inst::Tag::Sll:
        case Inst::Tag::Srl:
        case Inst::Tag::Sra:
            set_value(i, lower_shift(ir_->tag(i), value_of(p.binary.l), type_of(p.binary.l).four_state,
                                     value_of(p.binary.r), type_of(p.binary.r).four_state));
            return;

        case Inst::Tag::Eq:
        case Inst::Tag::Ne:
        case Inst::Tag::ULt:
        case Inst::Tag::ULe:
        case Inst::Tag::UGt:
        case Inst::Tag::UGe:
        case Inst::Tag::SLt:
        case Inst::Tag::SLe:
        case Inst::Tag::SGt:
        case Inst::Tag::SGe:
            if (type_of(p.binary.l).is_string) {
                set_value(i, lower_string_relation(ir_->tag(i), p.binary.l, p.binary.r));
                return;
            }
            set_value(i, lower_compare(ir_->tag(i), value_of(p.binary.l), value_of(p.binary.r),
                                       type_of(p.binary.l).four_state));
            return;

        case Inst::Tag::CaseEq:
        case Inst::Tag::CasezEq:
        case Inst::Tag::CasexEq:
            set_value(i, lower_case_compare(ir_->tag(i), value_of(p.binary.l), value_of(p.binary.r),
                                            type_of(p.binary.l).four_state));
            return;

        case Inst::Tag::AggEq: {
            const auto  info = ir_->extra_data<AggEqInfo>(p.op_extra.extra);
            const Guarded lhs  = place(p.op_extra.op, Access::Read);
            const Guarded rhs  = place(info.rhs, Access::Read);
            const Plane   eq   = lower_agg_eq(lhs, rhs, info.type, info.mode);
            // A leaf the runtime compares answers in a 4-state bit even where no leaf
            // can be x or z, so the instruction's own type decides what is kept.
            set_value(i, agg_eq_four(info.type, info.mode) && !type_of(i).four_state ? two_val(must_of(eq, true)) : eq);
            return;
        }

        case Inst::Tag::WildEq:
            set_value(i, lower_wildeq(value_of(p.binary.l), value_of(p.binary.r), type_of(p.binary.l).four_state));
            return;

        case Inst::Tag::InsideSet:
            set_value(i, lower_inside_set(i));
            return;

        case Inst::Tag::FAdd:
        case Inst::Tag::FSub:
        case Inst::Tag::FMul:
        case Inst::Tag::FDiv:
        case Inst::Tag::FPow:
            set_value(i, lower_real_arith(ir_->tag(i), value_of(p.binary.l), value_of(p.binary.r)));
            return;
        case Inst::Tag::FNeg:
            set_value(i, real_plane(b_.CreateFNeg(fp_of(value_of(p.unary)))));
            return;
        case Inst::Tag::FEq:
        case Inst::Tag::FNe:
        case Inst::Tag::FLt:
        case Inst::Tag::FLe:
        case Inst::Tag::FGt:
        case Inst::Tag::FGe:
            set_value(i, lower_real_compare(ir_->tag(i), value_of(p.binary.l), value_of(p.binary.r)));
            return;

        case Inst::Tag::UItoF:
        case Inst::Tag::SItoF: {
            // The must half reads x/z bits as 0 (LRM 6.12.1); the opcode says
            // whether the integer is signed.
            const ValueType dt = value_type_of(mod_.pool, p.op_type.type);
            llvm::Value*    iv = must_of(p.op_type.op);
            llvm::Value*    fv = ir_->tag(i) == Inst::Tag::SItoF ? b_.CreateSIToFP(iv, fp_ty(dt.width))
                                                                 : b_.CreateUIToFP(iv, fp_ty(dt.width));
            set_value(i, real_plane(fv));
            return;
        }
        case Inst::Tag::FtoI:
        case Inst::Tag::FtoITrunc:
            set_value(i, lower_ftoi(ir_->tag(i), value_of(p.op_type.op), value_type_of(mod_.pool, p.op_type.type)));
            return;
        case Inst::Tag::FBitcast: {
            const ValueType st = type_of(p.op_type.op);
            const ValueType dt = value_type_of(mod_.pool, p.op_type.type);
            if (dt.is_real) {
                // $bitstoreal / $bitstoshortreal: integral pattern -> float.
                llvm::Value* pat = cast(must_of(p.op_type.op), dt.width, false);
                set_value(i, real_plane(b_.CreateBitCast(pat, fp_ty(dt.width))));
            } else {
                // $realtobits / $shortrealtobits: float -> integral pattern.
                llvm::Value* pat = b_.CreateBitCast(fp_of(value_of(p.op_type.op)), int_ty(st.width));
                pat              = cast(pat, dt.width, false);
                set_value(i, two_val(pat));
            }
            return;
        }
        case Inst::Tag::FResize: {
            const ValueType st = type_of(p.op_type.op);
            const ValueType dt = value_type_of(mod_.pool, p.op_type.type);
            llvm::Value*  v  = fp_of(value_of(p.op_type.op));
            if (st.width < dt.width) {
                v = b_.CreateFPExt(v, fp_ty(dt.width));
            } else if (st.width > dt.width) {
                v = b_.CreateFPTrunc(v, fp_ty(dt.width));
            }
            set_value(i, real_plane(v));
            return;
        }
        case Inst::Tag::RealMathUnary:
            set_value(i, lower_real_math_unary(i));
            return;
        case Inst::Tag::RealMathBinary:
            set_value(i, lower_real_math_binary(i));
            return;

        case Inst::Tag::Land:
        case Inst::Tag::Lor:
            set_value(i, lower_logical(ir_->tag(i), value_of(p.binary.l), type_of(p.binary.l).four_state,
                                       value_of(p.binary.r), type_of(p.binary.r).four_state));
            return;
        case Inst::Tag::Lnot:
            set_value(i, lower_lnot(value_of(p.unary), type_of(p.unary).four_state));
            return;
        case Inst::Tag::Limplies:
            set_value(i, lower_limplies(value_of(p.binary.l), type_of(p.binary.l).four_state,
                                        value_of(p.binary.r), type_of(p.binary.r).four_state));
            return;
        case Inst::Tag::Lequiv:
            set_value(i, lower_lequiv(value_of(p.binary.l), type_of(p.binary.l).four_state,
                                      value_of(p.binary.r), type_of(p.binary.r).four_state));
            return;

        case Inst::Tag::Select: {
            const auto select = ir_->extra_data<Select>(p.op_extra.extra);
            const bool cond_four = type_of(p.op_extra.op).four_state;
            if (type_of(select.a).is_string) {
                set_str(i, lower_string_mux(value_of(p.op_extra.op), cond_four, select.a, select.b));
            } else if (type_of(select.a).is_real) {
                set_value(i, lower_real_mux(value_of(p.op_extra.op), cond_four, value_of(select.a),
                                            value_of(select.b)));
            } else {
                set_value(i, lower_select(value_of(p.op_extra.op), cond_four, value_of(select.a),
                                          value_of(select.b), type_of(select.a).four_state));
            }
            return;
        }
        case Inst::Tag::Concat:
            if (type_of(i).is_string) {
                lower_string_concat(i);
                return;
            }
            set_value(i, lower_concat(i));
            return;
        case Inst::Tag::Repl:
            if (type_of(p.repl.value).is_string) {
                throw BackendError{ ErrorReason::Internal, "internal: string value in repl" };
            }
            set_value(i, lower_repl(value_of(p.repl.value), type_of(p.repl.value).four_state,
                                    type_of(p.repl.value).width, p.repl.count));
            return;
        case Inst::Tag::StrRepl: {
            // Deliberate deviation from LRM 11.4.12.1: runtime count supported; negative refused.
            llvm::Constant* site = alloc_site_global(loc_text(i), "string replication");
            if (type_of(p.binary.r).four_state) {
                auto* fn   = b_.GetInsertBlock()->getParent();
                auto* bad  = llvm::BasicBlock::Create(ctx_, "strrepl.xz", fn);
                auto* cont = llvm::BasicBlock::Create(ctx_, "strrepl.ok", fn);
                auto* br   = b_.CreateCondBr(any_unknown(p.binary.r), bad, cont);
                br->setMetadata(llvm::LLVMContext::MD_prof,
                                llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));
                b_.SetInsertPoint(bad);
                llvm::Value* now  = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
                auto*        call = b_.CreateCall(RUNTIME_FN(rt_string_repl_invalid),
                                                  { b_.getInt64(0), b_.getInt32(1), site, now });
                call->addFnAttr(llvm::Attribute::NoReturn);
                call->addFnAttr(llvm::Attribute::Cold);
                b_.CreateUnreachable();
                b_.SetInsertPoint(cont);
            }
            llvm::Value* n = cast(must_of(p.binary.r), 64, true);
            b_.CreateCall(RUNTIME_FN(rt_string_repl), { str_of(i), str_of(p.binary.l), n, site });
            return;
        }
        case Inst::Tag::StreamReverse:
            set_value(i, lower_stream_reverse(value_of(p.op_imm.op), type_of(p.op_imm.op).four_state, p.op_imm.imm));
            return;
        case Inst::Tag::NetPull:
            set_value(i, lower_net_pull(value_of(p.op_imm.op), type_of(p.op_imm.op).four_state, p.op_imm.imm));
            return;
        case Inst::Tag::ZExt:
        case Inst::Tag::SExt:
        case Inst::Tag::Trunc:
        case Inst::Tag::ToFour:
        case Inst::Tag::ToTwo: {
            const ValueType from = type_of(p.op_type.op);
            const ValueType to   = type_of(i);
            if (from.is_string || from.is_real || to.is_string || to.is_real) {
                throw BackendError{ ErrorReason::Internal, "internal: conversion of a string or a real value" };
            }
            set_value(i, lower_conversion(ir_->tag(i), value_of(p.op_type.op), from, to));
            return;
        }

        case Inst::Tag::StrLen: {
            llvm::Value* n = b_.CreateCall(RUNTIME_FN(rt_string_len), { str_of(p.unary) });
            llvm::Value* v = b_.CreateTrunc(n, int_ty(32));
            set_value(i, two_val(v));
            return;
        }
        case Inst::Tag::StrGetc: {
            llvm::Value* str = str_of(p.binary.l);
            llvm::Value* idx = cast(must_of(p.binary.r), 32, true);
            emit_string_bounds_check(i, str, p.binary.r, "<string>", /*is_write=*/false);
            llvm::Value* c = b_.CreateCall(RUNTIME_FN(rt_string_getc), { str, idx });
            llvm::Value* v = b_.CreateTrunc(c, int_ty(8));
            set_value(i, two_val(v));
            return;
        }
        case Inst::Tag::StrPutc: {
            const auto    sp = ir_->extra_data<StrPutcInfo>(p.op_extra.extra);
            const Guarded lv = place(p.op_extra.op, Access::Create);
            emit_bounds_reports(lv, /*is_write=*/true);
            llvm::Value*  snap = str_chg_snapshot(lv);
            llvm::Value*  str  = lv_string_ptr(lv, StringUse::Write);
            llvm::Value*  idx  = cast(must_of(sp.index), 32, true);
            llvm::Value* ch = cast(must_of(sp.ch), 32, false);
            emit_string_bounds_check(i, str, sp.index, bounds_name(lv), /*is_write=*/true);
            b_.CreateCall(RUNTIME_FN(rt_string_putc), { str, idx, ch });
            str_chg_after(lv, snap);
            return;
        }
        case Inst::Tag::StrAtoi:
        case Inst::Tag::StrAtohex:
        case Inst::Tag::StrAtooct:
        case Inst::Tag::StrAtobin: {
            using T          = Inst::Tag;
            const T tag      = ir_->tag(i);
            auto    fn       = tag == T::StrAtoi    ? RUNTIME_FN(rt_string_atoi)
                              : tag == T::StrAtohex ? RUNTIME_FN(rt_string_atohex)
                              : tag == T::StrAtooct ? RUNTIME_FN(rt_string_atooct)
                                                    : RUNTIME_FN(rt_string_atobin);
            llvm::Value* v = b_.CreateCall(fn, { str_of(p.unary) });
            // LRM 6.16.9: the result is an `integer`, 4-state though never x or z.
            set_value(i, known_plane(v, type_of(i).four_state));
            return;
        }
        case Inst::Tag::StrAtoreal: {
            llvm::Value* v = b_.CreateCall(RUNTIME_FN(rt_string_atoreal), { str_of(p.unary) });
            set_value(i, real_plane(v));
            return;
        }
        case Inst::Tag::StrItoa:
        case Inst::Tag::StrHextoa:
        case Inst::Tag::StrOctoa:
        case Inst::Tag::StrBintoa: {
            using T          = Inst::Tag;
            const T tag      = ir_->tag(i);
            auto    fn       = tag == T::StrItoa      ? RUNTIME_FN(rt_string_itoa)
                              : tag == T::StrHextoa   ? RUNTIME_FN(rt_string_hextoa)
                              : tag == T::StrOctoa    ? RUNTIME_FN(rt_string_octtoa)
                                                      : RUNTIME_FN(rt_string_bintoa);
            const Guarded lv       = place(p.binary.l, Access::Create);
            llvm::Value*  v        = cast(must_of(p.binary.r), 32, true);
            llvm::Value* snap = str_chg_snapshot(lv);
            b_.CreateCall(
              fn, { lv_string_ptr(lv, StringUse::Write), v, alloc_site_global(loc_text(i), "string") });
            str_chg_after(lv, snap);
            return;
        }
        case Inst::Tag::StrRealtoa: {
            const Guarded lv   = place(p.binary.l, Access::Create);
            llvm::Value*  v  = fp_of(value_of(p.binary.r));
            llvm::Value* snap = str_chg_snapshot(lv);
            b_.CreateCall(RUNTIME_FN(rt_string_realtoa), { lv_string_ptr(lv, StringUse::Write), v,
                                              alloc_site_global(loc_text(i), "string") });
            str_chg_after(lv, snap);
            return;
        }
        case Inst::Tag::StrCmp:
        case Inst::Tag::StrICmp: {
            auto         fn = ir_->tag(i) == Inst::Tag::StrCmp ? RUNTIME_FN(rt_string_cmp) : RUNTIME_FN(rt_string_icmp);
            llvm::Value* c  = b_.CreateCall(fn, { str_of(p.binary.l), str_of(p.binary.r) });
            set_value(i, two_val(c));
            return;
        }
        case Inst::Tag::StrUpper:
        case Inst::Tag::StrLower: {
            auto fn = ir_->tag(i) == Inst::Tag::StrUpper ? RUNTIME_FN(rt_string_toupper) : RUNTIME_FN(rt_string_tolower);
            b_.CreateCall(
              fn, { str_of(i), str_of(p.unary), alloc_site_global(loc_text(i), "string") });
            return;
        }
        case Inst::Tag::StrSubstr: {
            const auto   ss = ir_->extra_data<StrSubstrInfo>(p.op_extra.extra);
            llvm::Value* si = cast(must_of(ss.i), 32, true);
            llvm::Value* sj = cast(must_of(ss.j), 32, true);
            b_.CreateCall(RUNTIME_FN(rt_string_substr), { str_of(i), str_of(p.op_extra.op), si, sj,
                                             alloc_site_global(loc_text(i), "string") });
            return;
        }
        case Inst::Tag::EnumName: {
            const auto         info   = ir_->extra_data<EnumNameInfo>(p.op_extra.extra);
            const auto         start  = static_cast<uint32_t>(info.entries.start);
            const auto         end    = static_cast<uint32_t>(info.entries.end);
            constexpr uint32_t stride = sizeof(EnumNameEntry) / sizeof(uint32_t);
            llvm::Type* const  i32    = b_.getInt32Ty();
            std::string                  blob; // count * vbytes value bytes
            std::vector<llvm::Constant*> names, lens;
            uint32_t                     vbytes = 0;
            for (uint32_t w = start; w < end; w += stride) {
                const auto e = ir_->extra_data<EnumNameEntry>(static_cast<ExtraIndex>(w));
                vbytes       = e.val_len;
                blob += ir_->extra_bytes(e.val_at, e.val_len);
                names.push_back(b_.CreateGlobalString(ir_->extra_bytes(e.name_at, e.name_len)));
                lens.push_back(llvm::ConstantInt::get(i32, e.name_len));
            }
            const auto count   = static_cast<uint32_t>(names.size());
            auto*      ptr_arr = llvm::ArrayType::get(raw_ptr_ty(), count);
            auto*      len_arr = llvm::ArrayType::get(i32, count);
            auto*      blob_c  = llvm::ConstantDataArray::get(
              ctx_, llvm::ArrayRef<uint8_t>(reinterpret_cast<const uint8_t*>(blob.data()), blob.size()));
            auto make_gv = [&](llvm::Type* ty, llvm::Constant* init, const char* nm) {
                return new llvm::GlobalVariable(env_->llmod, ty, true, llvm::GlobalValue::InternalLinkage, init, nm);
            };
            llvm::Value* vg = make_gv(blob_c->getType(), blob_c, "clotho.enum.vals");
            llvm::Value* ng = make_gv(ptr_arr, llvm::ConstantArray::get(ptr_arr, names), "clotho.enum.names");
            llvm::Value* lg = make_gv(len_arr, llvm::ConstantArray::get(len_arr, lens), "clotho.enum.lens");
            // The value in the layout of a member row: its 1 bits, its x or z
            // bits and its z bits, each a whole number of bytes.
            const Plane    v      = value_of(p.op_extra.op);
            const bool     four   = type_of(p.op_extra.op).four_state;
            const uint32_t width  = type_of(p.op_extra.op).width;
            const uint32_t pbytes = vbytes / 3;
            llvm::Value*   valbuf = entry_alloca(llvm::ArrayType::get(b_.getInt8Ty(), vbytes), "enum.val");
            llvm::Value*   must   = must_of(v, four);
            llvm::Value*   planes[3]{ must,
                                      four ? b_.CreateXor(must, may_of(v, four)) : zero(width),
                                      four && v.z != nullptr ? v.z : zero(width) };
            for (uint32_t k = 0; k < 3; ++k) {
                b_.CreateAlignedStore(cast(planes[k], 8 * pbytes, false),
                                      b_.CreateConstInBoundsGEP1_32(b_.getInt8Ty(), valbuf, k * pbytes),
                                      llvm::Align(1));
            }
            b_.CreateCall(RUNTIME_FN(rt_enum_name),
                          { str_of(i),
                            valbuf,
                            b_.getInt32(vbytes),
                            b_.getInt32(count),
                            vg,
                            ng,
                            lg,
                            b_.getInt32(width),
                            b_.getInt32(info.fmt_fallback),
                            b_.getInt32(info.is_signed),
                            alloc_site_global(loc_text(i), "string") });
            return;
        }
        case Inst::Tag::ContainerFmtP: {
            const Guarded      box = place(p.op_type.op, Access::Read);
            const ContainerFmt cf  = design_.container_fmt(box.type);
            b_.CreateCall(RUNTIME_FN(rt_container_format_p),
                          { str_of(i),
                            lv_handle_ptr(box, HandleUse::Read),
                            b_.getInt32(cf.is_queue),
                            b_.getInt32(cf.kind),
                            b_.getInt32(cf.width),
                            b_.getInt32(cf.is_signed),
                            b_.getInt32(cf.four),
                            b_.getInt32(cf.has_z),
                            b_.getInt32(cf.z_off),
                            b_.getInt64(cf.stride),
                            alloc_site_global(loc_text(i), "string") });
            return;
        }
        case Inst::Tag::TaggedFmtP: {
            const auto  info = ir_->extra_data<TaggedFmtInfo>(p.op_extra.extra);
            const Index val  = p.op_extra.op;
            // The runtime picks the member by tag and formats it by that member's own
            // sign (the table below), so the flat value's own is not consulted.
            const uint32_t     unsigned_flat = 0;
            llvm::Value* const arr           = build_rt_args({ &val, 1 }, { &unsigned_flat, 1 });

            constexpr uint32_t stride = sizeof(TaggedFmtEntry) / sizeof(uint32_t);
            llvm::Type* const  i32    = b_.getInt32Ty();
            std::vector<llvm::Constant*> names, lens, widths, signs;
            for (uint32_t w = static_cast<uint32_t>(info.members.start);
                 w < static_cast<uint32_t>(info.members.end); w += stride) {
                const auto e = ir_->extra_data<TaggedFmtEntry>(static_cast<ExtraIndex>(w));
                names.push_back(b_.CreateGlobalString(ir_->extra_bytes(e.name_at, e.name_len)));
                lens.push_back(llvm::ConstantInt::get(i32, e.name_len));
                widths.push_back(llvm::ConstantInt::get(i32, e.width));
                signs.push_back(llvm::ConstantInt::get(i32, e.is_signed));
            }
            const auto count = static_cast<uint32_t>(names.size());

            auto* const nty = llvm::ArrayType::get(raw_ptr_ty(), count);
            auto* const uty = llvm::ArrayType::get(i32, count);
            auto* const ng  = new llvm::GlobalVariable(env_->llmod, nty, /*isConstant=*/true,
                                                       llvm::GlobalValue::PrivateLinkage,
                                                       llvm::ConstantArray::get(nty, names),
                                                       "clotho.tagfmt.names");
            auto* const lg  = new llvm::GlobalVariable(env_->llmod, uty, /*isConstant=*/true,
                                                       llvm::GlobalValue::PrivateLinkage,
                                                       llvm::ConstantArray::get(uty, lens),
                                                       "clotho.tagfmt.lens");
            auto* const wg  = new llvm::GlobalVariable(env_->llmod, uty, /*isConstant=*/true,
                                                       llvm::GlobalValue::PrivateLinkage,
                                                       llvm::ConstantArray::get(uty, widths),
                                                       "clotho.tagfmt.widths");
            auto* const sg  = new llvm::GlobalVariable(env_->llmod, uty, /*isConstant=*/true,
                                                       llvm::GlobalValue::PrivateLinkage,
                                                       llvm::ConstantArray::get(uty, signs),
                                                       "clotho.tagfmt.signs");

            b_.CreateCall(RUNTIME_FN(rt_tagged_format_p),
                          { str_of(i), arr, b_.getInt32(info.width), b_.getInt32(info.tag_bits),
                            b_.getInt32(count), ng, lg, wg, sg,
                            alloc_site_global(loc_text(i), "string") });
            return;
        }
        case Inst::Tag::StrFromPacked: {
            // X bits read as 0 because the runtime reads must-bits only.
            const ValueType t   = type_of(p.unary);
            const uint32_t pb  = plane_bytes(t.width);
            llvm::Value*    buf = entry_alloca(llvm::ArrayType::get(b_.getInt8Ty(), pb), "str.pack");
            b_.CreateAlignedStore(must_of(p.unary), buf, llvm::Align(1));
            b_.CreateCall(RUNTIME_FN(rt_string_from_packed), { str_of(i), buf, b_.getInt32(t.width),
                                                  alloc_site_global(loc_text(i), "string") });
            return;
        }
        case Inst::Tag::StrToPacked: {
            const ValueType to  = value_type_of(mod_.pool, p.op_type.type);
            const uint32_t pb  = plane_bytes(to.width);
            llvm::Value*    buf = entry_alloca(llvm::ArrayType::get(b_.getInt8Ty(), pb), "str.unpack");
            b_.CreateCall(RUNTIME_FN(rt_string_to_packed), { str_of(p.op_type.op), buf, b_.getInt32(to.width) });
            llvm::Value* v = b_.CreateAlignedLoad(int_ty(to.width), buf, llvm::Align(1));
            set_value(i, known_plane(v, to.four_state));
            return;
        }
        case Inst::Tag::StrAppendPacked: {
            // The runtime keeps 0x00 bytes because a stream has a known bit count.
            const ValueType t   = type_of(p.binary.r);
            const uint32_t pb  = plane_bytes(t.width);
            llvm::Value*    buf = entry_alloca(llvm::ArrayType::get(b_.getInt8Ty(), pb), "str.append");
            b_.CreateAlignedStore(must_of(p.binary.r), buf, llvm::Align(1));
            const Guarded alv  = place(p.binary.l, Access::Create);
            llvm::Value*  snap = str_chg_snapshot(alv);
            b_.CreateCall(RUNTIME_FN(rt_string_append_packed),
                          { lv_string_ptr(alv, StringUse::Write), buf, b_.getInt32(t.width),
                            alloc_site_global(loc_text(i), "string") });
            str_chg_after(alv, snap);
            return;
        }

        case Inst::Tag::Cond:
            lower_cond(i);
            return;

        case Inst::Tag::Switch:
            lower_switch(i);
            return;

        case Inst::Tag::SelectLazy:
            lower_select_lazy(i);
            return;

        case Inst::Tag::Loop:
            lower_loop(i);
            return;

        case Inst::Tag::Break:
            // slang guarantees a break appears only inside a loop.
            b_.CreateBr(leave_blocks(loop_block_depth_.back(), loop_targets_.back().second));
            return;
        case Inst::Tag::Continue:
            b_.CreateBr(leave_blocks(loop_block_depth_.back(), loop_targets_.back().first));
            return;

        case Inst::Tag::NamedBlock:
            lower_named_block(i);
            return;
        case Inst::Tag::Disable:
            // LRM 9.6.2.
            {
                const size_t j = block_index(p.label);
                // A thread disabling its own outermost block reads KILLED (LRM 9.6.3, 9.7).
                b_.CreateBr(leave_blocks(j + 1, block_targets_[j].ends_thread ? disable_kill_landing(j)
                                                                               : block_targets_[j].end));
            }
            return;
        case Inst::Tag::DisableRemote:
            // LRM 9.6.2.
            lower_disable_remote(i);
            return;
        case Inst::Tag::DeferFlush:
            // LRM 16.4.4. Bump the counter's high half so pending deferred reports never mature.
            // Unique and priority checks compare only the low half (LRM 12.4.2.1).
            if (p.label == kNoDisableTarget && in_subroutine()) {
                // A task resume is a flush point of the calling thread (LRM 16.4.2).
                if (gen_slot_ != nullptr) {
                    llvm::Value* gen  = b_.CreateLoad(raw_ptr_ty(), gen_slot_);
                    auto*        fn   = b_.GetInsertBlock()->getParent();
                    auto*        bump = llvm::BasicBlock::Create(ctx_, "gen.bump", fn);
                    auto*        cont = llvm::BasicBlock::Create(ctx_, "gen.cont", fn);
                    b_.CreateCondBr(b_.CreateIsNotNull(gen), bump, cont);
                    b_.SetInsertPoint(bump);
                    emit_defer_gen_bump_at(gen);
                    b_.CreateBr(cont);
                    b_.SetInsertPoint(cont);
                }
            } else if (p.label == kNoDisableTarget) {
                emit_defer_gen_bump();
            } else if (p.label == kDisableOwnTarget) {
                emit_defer_gen_bump_at(defer_gen_ptr(), kGenDisableBump);
            } else {
                emit_defer_gen_bump_at(defer_gen_ptr_of(mod_.disable_flush_proc[p.label]), kGenDisableBump);
            }
            return;
        case Inst::Tag::DisableAbort:
            // LRM 9.6.2 example 4. Self-disable exits via the epilogue, skipping copy-out.
            b_.CreateBr(leave_blocks(0, coro().epilogue_bb));
            return;

        case Inst::Tag::Delay:
            // Post-suspend NBAs must commit in a different NBA region.
            ++cur_seg_epoch_;
            lower_delay(p.unary);
            return;

        case Inst::Tag::Wait:
            ++cur_seg_epoch_;
            lower_wait(p.extra);
            return;

        case Inst::Tag::EventNew:
            set_value(i, two_val(b_.CreateCall(RUNTIME_FN(rt_event_new))));
            return;

        case Inst::Tag::EventTrigger:
            // LRM 15.5.2. Zero-time trigger does not end the NBA segment.
            emit_event_fire_guarded(must_of(p.unary), wheel_, RT_TRACE_TRIGGER_NOW);
            return;

        case Inst::Tag::EventTriggerNb:
            // LRM 15.5.1.
            emit_event_pend_guarded(must_of(p.unary));
            return;

        case Inst::Tag::EventTriggerNbEvent: {
            const auto info = ir_->extra_data<EventDetachInfo>(p.op_extra.extra);
            b_.CreateCall(RUNTIME_FN(rt_event_detach_register),
                          { trigger_id_value(info.signal, info.edge),
                            must_of(p.op_extra.op), b_.getInt32(info.count) });
            return;
        }

        case Inst::Tag::EventTriggerNbDelayed: {
            // LRM 15.5.1. rt_wheel_schedule_rel requires a delay above 0, so a zero delay links
            // onto the pending chain like `->> e`.
            llvm::Value* handle   = must_of(p.binary.r);
            llvm::Value* ticks    = cast(must_of(p.binary.l), 64, false);
            auto         schedule = [&] {
                llvm::Value* node = b_.CreateCall(RUNTIME_FN(rt_event_timer_new), { handle });
                b_.CreateCall(RUNTIME_FN(rt_wheel_schedule_rel), { wheel_, node, ticks, design_.event_delay_thunk() });
            };
            auto* fn    = b_.GetInsertBlock()->getParent();
            auto* zbb   = llvm::BasicBlock::Create(ctx_, "evdelay.zero", fn);
            auto* nzbb  = llvm::BasicBlock::Create(ctx_, "evdelay.sched", fn);
            auto* contb = llvm::BasicBlock::Create(ctx_, "evdelay.armed", fn);
            b_.CreateCondBr(b_.CreateICmpEQ(ticks, b_.getInt64(0)), zbb, nzbb);
            b_.SetInsertPoint(zbb);
            emit_event_pend_guarded(handle);
            b_.CreateBr(contb);
            b_.SetInsertPoint(nzbb);
            schedule();
            b_.CreateBr(contb);
            b_.SetInsertPoint(contb);
            return;
        }

        case Inst::Tag::Display:
            lower_display(i);
            return;

        case Inst::Tag::FDisplay:
            lower_fdisplay(i);
            return;

        case Inst::Tag::StrobePend:
            lower_strobe_pend(i);
            return;
        case Inst::Tag::ReactivePend:
            lower_reactive_pend(i);
            return;
        case Inst::Tag::ExpectWait:
            lower_expect_wait(i);
            return;
        case Inst::Tag::ExpectWake:
            lower_expect_wake(i);
            return;
        case Inst::Tag::ProcQuery:
            lower_proc_query(i);
            return;
        case Inst::Tag::ProcCtl:
            lower_proc_ctl(i);
            return;
        case Inst::Tag::ProcWait:
            lower_proc_wait(i);
            return;
        case Inst::Tag::SyncWait:
            lower_sync_wait(i);
            return;
        case Inst::Tag::SyncCtl:
            lower_sync_ctl(i);
            return;
        case Inst::Tag::CoverQuery:
            lower_cover_query(i);
            return;
        case Inst::Tag::CoverCtl:
            lower_cover_ctl(i);
            return;
        case Inst::Tag::MonitorSet: {
            const FunctionId body = ir_->extra_data<StrobePendInfo>(ir_->payload(i).extra).func;
            b_.CreateCall(RUNTIME_FN(rt_monitor_set), { design_.sym(design_.fn_decls_[static_cast<uint32_t>(body)]), callee_record(body) });
            return;
        }
        case Inst::Tag::MonitorEmit: {
            const auto& p = ir_->payload(i).op_extra;
            emit_display_to(ir_->extra_data<DisplayInfo>(p.extra),
                            cast(must_of(p.op), 32, true), RUNTIME_FN(rt_monitor_emit));
            return;
        }
        case Inst::Tag::MonitorOn:
            b_.CreateCall(RUNTIME_FN(rt_monitor_enable), { b_.getInt32(1) });
            return;
        case Inst::Tag::MonitorOff:
            b_.CreateCall(RUNTIME_FN(rt_monitor_enable), { b_.getInt32(0) });
            return;

        case Inst::Tag::TimeFormat:
            lower_timeformat(i);
            return;

        case Inst::Tag::Finish:
            lower_finish(i);
            return;

        case Inst::Tag::ProgramExit:
            // LRM 24.7.
            lower_program_exit(i);
            return;

        case Inst::Tag::CaseViol:
            lower_case_viol(i);
            return;

        case Inst::Tag::TaggedCheck:
            // LRM 11.9.
            lower_tagged_check(i);
            return;

        case Inst::Tag::Severity:
            // LRM 20.10, 16.3. $fatal terminates via a separate Finish node.
            lower_severity(i);
            return;

        case Inst::Tag::Fflush:
            lower_fflush(i);
            return;

        case Inst::Tag::System:
            lower_system(i);
            return;

        case Inst::Tag::FopenFd:
            lower_fopen_fd(i);
            return;

        case Inst::Tag::FopenMcd:
            lower_fopen_mcd(i);
            return;

        case Inst::Tag::Fclose:
            lower_fclose(i);
            return;

        case Inst::Tag::Fgetc:
            lower_file_unary(i, RUNTIME_FN(rt_fgetc));
            return;
        case Inst::Tag::Feof:
            lower_file_unary(i, RUNTIME_FN(rt_feof));
            return;
        case Inst::Tag::Ftell:
            lower_file_unary(i, RUNTIME_FN(rt_ftell));
            return;
        case Inst::Tag::Rewind:
            lower_file_unary(i, RUNTIME_FN(rt_rewind));
            return;
        case Inst::Tag::Ungetc:
            lower_ungetc(i);
            return;
        case Inst::Tag::Fseek:
            lower_fseek(i);
            return;

        case Inst::Tag::Fgets:
            lower_fgets(i);
            return;

        case Inst::Tag::Sformat:
            lower_sformat(i);
            return;

        case Inst::Tag::Sformatf:
            lower_sformatf(i);
            return;

        case Inst::Tag::InstPath:
            return;

        case Inst::Tag::Ferror:
            lower_ferror(i);
            return;

        case Inst::Tag::Fscanf:
        case Inst::Tag::Sscanf:
            lower_scanf(i);
            return;

        case Inst::Tag::TestPlusArgs:
            lower_test_plusargs(i);
            return;

        case Inst::Tag::ValuePlusArgs:
            lower_value_plusargs(i);
            return;

        case Inst::Tag::FreadWord:
            lower_fread_word(i);
            return;

        case Inst::Tag::FreadMem:
            lower_fread_mem(i);
            return;

        case Inst::Tag::ReadMem:
            lower_readmem(i);
            return;

        case Inst::Tag::DumpFile:
            lower_dump_file(i);
            return;

        case Inst::Tag::DumpVars:
            lower_dump_vars();
            return;

        case Inst::Tag::DumpLimit:
            lower_dump_limit(i);
            return;

        case Inst::Tag::DumpControl:
            lower_dump_control(static_cast<DumpCtl>(p.imm));
            return;

        case Inst::Tag::SimTime: {
            // LRM 20.3.1. `scale` is a power of ten, so `(now + scale/2) / scale` rounds half up.
            llvm::Value* now = b_.CreateCall(RUNTIME_FN(rt_wheel_now), { wheel_ });
            now              = b_.CreateUDiv(b_.CreateAdd(now, b_.getInt64(p.scale / 2)), b_.getInt64(p.scale));
            set_value(i, two_val(now));
            return;
        }

        case Inst::Tag::EventTriggered:
            set_value(i, lower_event_triggered(event_obj_of(must_of(p.unary))));
            return;

        case Inst::Tag::HandleIdentity:
            set_value(i, two_val(b_.CreateCall(
                           RUNTIME_FN(rt_gc_identity), { b_.CreateIntToPtr(cast(must_of(p.unary), 64, false), raw_ptr_ty()) })));
            return;

        case Inst::Tag::Random: {
            llvm::Value* draw = b_.CreateCall(RUNTIME_FN(rt_random), {});
            set_value(i, two_val(draw));
            return;
        }

        case Inst::Tag::DistUnary: {
            const auto&  p    = ir_->payload(i).op_extra;
            const auto   info = ir_->extra_data<DistUnaryInfo>(p.extra);
            llvm::Value* seed = cast(must_of(p.op), 32, true);
            llvm::Value* p1   = cast(must_of(info.p1), 32, true);
            set_value(i, two_val(b_.CreateCall(dist_callee(info.fn), { seed, p1 })));
            return;
        }
        case Inst::Tag::DistBinary: {
            const auto&  p    = ir_->payload(i).op_extra;
            const auto   info = ir_->extra_data<DistBinaryInfo>(p.extra);
            llvm::Value* seed = cast(must_of(p.op), 32, true);
            llvm::Value* p1   = cast(must_of(info.p1), 32, true);
            llvm::Value* p2   = cast(must_of(info.p2), 32, true);
            set_value(i, two_val(b_.CreateCall(dist_callee(info.fn), { seed, p1, p2 })));
            return;
        }

        case Inst::Tag::Urandom:
            set_value(i, lower_urandom());
            return;

        case Inst::Tag::UrandomSeeded: {
            llvm::Value* seed = cast(must_of(ir_->payload(i).unary), 64, false);
            b_.CreateCall(RUNTIME_FN(rt_urandom_seed), { rng_slot_, seed });
            set_value(i, lower_urandom());
            return;
        }

        case Inst::Tag::UrandomRange: {
            // LRM 18.13.2. Un-rejected Lemire multiply-shift (algorithm is LRM-unspecified).
            llvm::Value* mx = cast(must_of(ir_->payload(i).binary.l), 32, false);
            llvm::Value* mn = cast(must_of(ir_->payload(i).binary.r), 32, false);
            llvm::Value* ge = b_.CreateICmpUGE(mx, mn);
            llvm::Value* hi = b_.CreateSelect(ge, mx, mn);
            llvm::Value* lo = b_.CreateSelect(ge, mn, mx);
            llvm::Value* range =
              b_.CreateAdd(b_.CreateZExt(b_.CreateSub(hi, lo), b_.getInt64Ty()), b_.getInt64(1));
            llvm::Value* draw32 = b_.CreateLShr(emit_xoshiro_next(rng_slot_), 32);
            llvm::Value* off =
              b_.CreateTrunc(b_.CreateLShr(b_.CreateMul(draw32, range), 32), b_.getInt32Ty());
            set_value(i, two_val(b_.CreateAdd(lo, off)));
            return;
        }

        case Inst::Tag::ObjRandom: {
            // LRM 18.14.2. The object's RNG lives in its heap properties, not the coroutine frame.
            llvm::Value* rng = slot_ptr(place(ir_->payload(i).unary, Access::Create).unguarded());
            set_value(i, lower_urandom(rng));
            return;
        }

        case Inst::Tag::ObjRandSeed: {
            // LRM 18.14.2.
            const auto&  p    = ir_->payload(i).binary;
            llvm::Value* rng  = slot_ptr(place(p.l, Access::Create).unguarded());
            llvm::Value* seed = cast(must_of(p.r), 64, false);
            b_.CreateCall(RUNTIME_FN(rt_urandom_seed), { rng, seed });
            return;
        }

        case Inst::Tag::RandcNext: {
            // LRM 18.6.
            const auto&  p    = ir_->payload(i).op_extra;
            const auto   info = ir_->extra_data<RandcInfo>(p.extra);
            llvm::Value* seen = slot_ptr(place(p.op, Access::Create).unguarded());
            llvm::Value* rng  = slot_ptr(place(info.rng, Access::Create).unguarded());
            set_value(i, two_val(b_.CreateCall(RUNTIME_FN(rt_randc_next),
                                               { seen, b_.getInt32(info.nvals), rng })));
            return;
        }

        case Inst::Tag::Arg: {
            const uint32_t k      = p.arg.position;
            const Formal&  formal = sig_->formals[k];
            if (formal.how == Passing::String) {
                set_str(i, fn_->getArg(formal.first));
                return;
            }
            const ValueType t = value_type_of(mod_.pool, p.arg.type);
            Plane           v = formal_plane(k);
            if (t.is_real) {
                v = real_plane(planes_to_real(v, t.width));
            }
            set_value(i, v);
            return;
        }
        case Inst::Tag::Ret:
            lower_ret(p.unary);
            return;
        case Inst::Tag::RetVoid:
            lower_ret_void();
            return;
        case Inst::Tag::CallVirtual:
            lower_virtual_call_inst(i);
            return;
        case Inst::Tag::Call:
            lower_call_inst(i);
            return;
        case Inst::Tag::TaskCall:
        case Inst::Tag::TaskCallVirtual:
            // A task call may suspend and stage its own NBAs into the shared shadow.
            ++cur_seg_epoch_;
            lower_task_call_inst(i);
            ++cur_seg_epoch_;
            return;
        case Inst::Tag::Fork:
            ++cur_seg_epoch_;
            lower_fork_inst(i);
            ++cur_seg_epoch_;
            return;
    }
}

Plane BodyEmitter::lower_constant(Ref ref) {
    const Value&                   v     = std::get<Value>(mod_.pool.get(ref));
    const Layout                   lay   = mod_.pool.layout(v.type);
    const uint32_t                 w     = lay.width == 0 ? 1 : lay.width;
    const std::span<const uint8_t> bytes = mod_.pool.bytes(ref);
    const uint32_t                 pb    = plane_bytes(lay.width);

    if (mod_.pool.is_float(v.type)) {
        llvm::Value* pat = const_from_bytes(bytes.subspan(0, pb), w);
        return real_plane(b_.CreateBitCast(pat, fp_ty(w)));
    }

    // Convert canonical val/xz to must/may/z so literal x and z stay distinct.
    llvm::Value* val = const_from_bytes(bytes.subspan(0, pb), w);
    if (lay.domain != Domain::Four) {
        return two_val(val);
    }
    llvm::Value* xz = const_from_bytes(bytes.subspan(pb, pb), w);
    return packed(b_.CreateAnd(val, b_.CreateNot(xz)), b_.CreateOr(val, xz), b_.CreateAnd(xz, b_.CreateNot(val)));
}

// Pass length explicitly rather than relying on CreateGlobalString's NUL byte.
void BodyEmitter::lower_string_constant(Index i, Ref ref) {
    const std::span<const uint8_t> bytes = mod_.pool.bytes(ref);
    llvm::Value*                   glob  = b_.CreateGlobalString(
      llvm::StringRef(reinterpret_cast<const char*>(bytes.data()), bytes.size()), "str.lit");
    b_.CreateCall(RUNTIME_FN(rt_string_assign_bytes), { str_of(i), glob, b_.getInt64(bytes.size()),
                                           alloc_site_global(loc_text(i), "string") });
}

uint32_t BodyEmitter::body_scope() const {
    return in_subroutine() ? cur_fn_->scope : cur_proc_scope_;
}

// Borrowed read-only rt_string pointing at constant bytes. Do not write through it.
llvm::GlobalVariable* DesignEmitter::inst_path_global(uint32_t anchor) {
    llvm::GlobalVariable*& slot = decls_.inst_path_gvs[anchor];
    if (slot != nullptr) {
        return slot;
    }

    static_assert(sizeof(char*) == 8 && offsetof(rt_string_heap, ptr) == 0 && offsetof(rt_string_heap, len) == 8 &&
                  offsetof(rt_string_heap, cap) == 16 && sizeof(rt_string_heap) == 24);
    auto*              i8     = b_.getInt8Ty();
    auto*              i64    = b_.getInt64Ty();
    auto*              pad_ty = llvm::ArrayType::get(i8, sizeof(rt_string) - sizeof(rt_string_heap) - 1);
    auto*              ty     = llvm::StructType::get(ctx_, { raw_ptr_ty(), i64, i64, pad_ty, i8 }, /*isPacked=*/true);
    const std::string& path   = tree_[anchor].path;
    llvm::Module&      root   = root_env_.llmod;

    llvm::Constant* text  = llvm::ConstantDataArray::getString(ctx_, path, /*AddNull=*/true);
    auto*           bytes = new llvm::GlobalVariable(root, text->getType(), /*isConstant=*/true,
                                                     llvm::GlobalValue::PrivateLinkage, text, "inst.path.str");
    bytes->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
    llvm::Constant* init = llvm::ConstantStruct::get(
      ty, { bytes, b_.getInt64(path.size()), b_.getInt64(path.size()), llvm::ConstantAggregateZero::get(pad_ty),
            b_.getInt8(rt_string_heap_flag) });
    slot = new llvm::GlobalVariable(root, ty, /*isConstant=*/true, llvm::GlobalValue::InternalLinkage, init,
                                    "inst.path");
    slot->setAlignment(llvm::Align(alignof(rt_string)));
    return slot;
}

llvm::Value* BodyEmitter::inst_path_handle(uint32_t scope) {
    const uint32_t anchor = design_.tree_.of_scope(scope);
    if (anchor == InstanceTree::none) {
        throw BackendError{ ErrorReason::Internal, "internal: inst_path in a body that belongs to no instance" };
    }
    if (own_ctx_ != nullptr && anchor == own_anchor_) {
        return ctx_field(anchor, RecordPart::Name);
    }
    if (own_anchor_ != SignalSlot::no_anchor) {
        design_.taint("reads the name of an instance it has no record of");
    }
    return design_.sym(design_.inst_path_global(anchor));
}

void BodyEmitter::lower_string_concat(Index i) {
    const auto           parts  = ir_->region(ir_->extra_data<ExtraSlice>(ir_->payload(i).extra));
    const auto           n      = static_cast<uint32_t>(parts.size());
    auto*                arr_ty = llvm::ArrayType::get(llvm::PointerType::getUnqual(ctx_), n);
    llvm::Value*         arr    = entry_alloca(arr_ty, "str.parts");
    for (uint32_t k = 0; k < n; ++k) {
        b_.CreateStore(str_of(parts[k]),
                       b_.CreateInBoundsGEP(arr_ty, arr, { b_.getInt32(0), b_.getInt32(k) }));
    }
    b_.CreateCall(RUNTIME_FN(rt_string_concat), { str_of(i), arr, b_.getInt32(n),
                                     alloc_site_global(loc_text(i), "string") });
}

Plane BodyEmitter::lower_string_relation(Inst::Tag tag, Index l, Index r) {
    llvm::Value*             c = b_.CreateCall(RUNTIME_FN(rt_string_cmp), { str_of(l), str_of(r) });
    llvm::CmpInst::Predicate pred;
    switch (tag) {
        case Inst::Tag::Eq: pred = llvm::CmpInst::ICMP_EQ; break;
        case Inst::Tag::Ne: pred = llvm::CmpInst::ICMP_NE; break;
        case Inst::Tag::ULt:
        case Inst::Tag::SLt:
            pred = llvm::CmpInst::ICMP_SLT;
            break;
        case Inst::Tag::ULe:
        case Inst::Tag::SLe:
            pred = llvm::CmpInst::ICMP_SLE;
            break;
        case Inst::Tag::UGt:
        case Inst::Tag::SGt:
            pred = llvm::CmpInst::ICMP_SGT;
            break;
        default:
            pred = llvm::CmpInst::ICMP_SGE;
            break;
    }
    llvm::Value* bit = b_.CreateICmp(pred, c, b_.getInt32(0));
    return two_val(bit);
}

llvm::APInt Emitter::apint_from_bytes(std::span<const uint8_t> bytes, uint32_t width) {
    const unsigned        words = (width + 63) / 64;
    std::vector<uint64_t> buf(words, 0);
    std::memcpy(buf.data(), bytes.data(), std::min<size_t>(bytes.size(), static_cast<size_t>(words) * 8));
    return llvm::APInt(width, llvm::ArrayRef<uint64_t>(buf.data(), words));
}

llvm::ConstantInt* Emitter::const_from_bytes(std::span<const uint8_t> bytes, uint32_t width) {
    return llvm::ConstantInt::get(ctx_, apint_from_bytes(bytes, width));
}

LValue BodyEmitter::signal_lvalue(Signal sig) {
    const SignalSlot& s = design_.slot_of(sig);
    LValue            lv{};
    lv.type = s.ir_type;
    if (s.is_agg) {
        lv.base      = storage_ptr(s);
        lv.root_ty   = s.storage_ty;
        lv.is_agg    = true;
        lv.is_signal = true;
        lv.sig       = sig;
    } else {
        lv.base        = storage_ptr(s);
        lv.root_ty     = s.storage_ty;
        lv.slot_ty     = s.slot_ty;
        lv.four_state  = s.four_state;
        lv.has_z       = s.has_z;
        lv.store_width = s.width;
        lv.bit_off     = b_.getInt64(0);
        lv.width       = s.width;
        lv.is_signal   = true;
        lv.sig         = sig;
        lv.is_string   = s.is_string;
    }
    if (design_.queries_->reaches_class_handle(s.ir_type)) {
        lv.gc_state_base = lv.base;
        lv.gc_state_sig  = sig;
    }
    return lv;
}

// Ref formals emit the relocation-epoch check before resolving.
LValue BodyEmitter::local_lvalue(uint32_t index) {
    const FrameSlot& s    = frame_slots_[index];
    llvm::Value*     base = nullptr;
    if (s.is_ref) {
        emit_ref_epoch_check(ref_ptr_[index]);
        base = ref_ptr_[index].slot;
    }
    if (s.is_agg) {
        LValue lv{};
        lv.type      = s.ir_type;
        lv.base      = base != nullptr ? base : frame_field(index);
        lv.root_ty   = s.storage_ty;
        lv.is_agg    = true;
        lv.is_signal = false;
        if (s.is_ref && design_.design_ref_wake_) {
            lv.ref_wake_fn  = ref_ptr_[index].wake_fn;
            lv.ref_wake_ctx = ref_ptr_[index].wake_ctx;
        }
        set_gc_ref_place(lv, index);
        return lv;
    }
    if (base == nullptr) {
        base = frame_field(index);
    }
    LValue lv;
    lv.type        = s.ir_type;
    lv.base        = base;
    lv.queue_bound = s.is_ref ? ref_ptr_[index].bound : nullptr;
    lv.slot_ty     = s.slot_ty;
    lv.four_state  = s.four_state;
    lv.has_z       = s.has_z;
    lv.store_width = s.width;
    lv.bit_off     = b_.getInt64(0);
    lv.width       = s.width;
    lv.is_signal   = false;
    lv.sig         = Signal{ 0 };
    lv.is_string   = s.is_string;
    if (s.is_ref && design_.design_ref_wake_) {
        lv.ref_wake_fn  = ref_ptr_[index].wake_fn;
        lv.ref_wake_ctx = ref_ptr_[index].wake_ctx;
    }
    set_gc_ref_place(lv, index);
    return lv;
}

void BodyEmitter::set_gc_ref_place(LValueInfo& lv, uint32_t index) {
    const FrameSlot& s = frame_slots_[index];
    if (s.is_ref && design_.queries_->reaches_class_handle(s.ir_type)) {
        lv.gc_ref_slot  = ref_ptr_[index].slot;
        lv.gc_ref_chain = ref_ptr_[index].chain;
    }
}

Plane BodyEmitter::lower_load(const LValue& lv) {
    const uint32_t w  = lv.store_width;

    // LRM 11.5.1.
    if (lv.wide_dyn) {
        return wide_dyn_load(lv);
    }

    // LRM 11.5.1.
    if (has_fast_path(lv)) {
        return select_paths_read(
          lv.nest_valid, [&] { return lower_load(plain_of(lv)); }, [&] { return lower_load(slow_of(lv)); });
    }

    if (!selects_whole(lv)) {
        if (const auto win = static_window(lv)) {
            return load_window(lv, *win);
        }
    }

    if (!lv.four_state) {
        llvm::Value* v = b_.CreateLoad(int_ty(w), lv_mm_ptr(lv));
        // LRM 11.5.1.
        if (lv.masked()) {
            // A select wider than its vector reads past it on either side.
            const uint32_t W       = std::max(w, lv.width);
            llvm::Value*   shifted = align_shl(cast(v, W, false), b_.CreateNeg(lv.bit_off), W);
            llvm::Value*   valid   = align_shl(cast(window_mask(lv, w), W, false), b_.CreateNeg(lv.bit_off), W);
            return two_val(cast(b_.CreateAnd(shifted, valid), lv.width, false));
        }
        llvm::Value* off = cast(lv.bit_off, w, false);
        return two_val(cast(b_.CreateLShr(v, off), lv.width, false));
    }

    llvm::Value* mm   = b_.CreateLoad(int_ty(2 * w), lv_mm_ptr(lv));
    llvm::Value* z    = lv.has_z ? static_cast<llvm::Value*>(b_.CreateLoad(int_ty(w), lv_z_ptr(lv))) : zero(w);
    const Plane full = { mm, z };
    // LRM 11.5.1.
    if (lv.masked()) {
        // As above: the bits of a wider select that lie past the vector are out of range.
        const uint32_t W       = std::max(w, lv.width);
        llvm::Value*   down    = b_.CreateNeg(lv.bit_off);
        const auto     aligned = [&](llvm::Value* v) { return align_shl(cast(v, W, false), down, W); };
        llvm::Value*   must    = aligned(must_of(full, true));
        llvm::Value*   may     = aligned(may_of(full, true));
        llvm::Value*   zp      = aligned(z);
        llvm::Value*   valid   = aligned(window_mask(lv, w));
        llvm::Value*   oob     = b_.CreateNot(valid);
        return packed(cast(b_.CreateAnd(must, valid), lv.width, false),
                      cast(b_.CreateOr(may, oob), lv.width, false),
                      cast(b_.CreateAnd(zp, valid), lv.width, false));
    }
    llvm::Value* off = cast(lv.bit_off, w, false);
    return packed(cast(b_.CreateLShr(must_of(full, true), off), lv.width, false),
                  cast(b_.CreateLShr(may_of(full, true), off), lv.width, false),
                  cast(b_.CreateLShr(z, off), lv.width, false));
}

// A null `zp` means the slot has no z plane.
std::vector<llvm::Value*> BodyEmitter::wide_dyn_args(const LValue& lv, llvm::Value* mmp, llvm::Value* zp, uint32_t width) {
    auto* null = llvm::Constant::getNullValue(raw_ptr_ty());
    return { mmp,
             zp != nullptr ? zp : null,
             b_.getInt32(width),
             lv.sel_base,
             b_.getInt32(lv.sel_cwidth),
             b_.CreateSExt(lv.bit_off, b_.getInt64Ty()),
             b_.getInt32(lv.width),
             b_.CreateZExt(lv.sel_unknown, b_.getInt32Ty()) };
}

// Rounding up to 64-bit words keeps every byte of the buffer defined.
uint32_t Emitter::sel_buf_bits(uint32_t n) {
    return ((n + 63) / 64) * 64;
}

llvm::AllocaInst* BodyEmitter::sel_plane_buf(uint32_t n, const char* name) {
    return entry_alloca(int_ty(sel_buf_bits(n)), name);
}

Plane BodyEmitter::wide_dyn_load(const LValue& lv) {
    const uint32_t n    = lv.width;
    auto*          bt   = int_ty(sel_buf_bits(n));
    llvm::Value*   null = llvm::Constant::getNullValue(raw_ptr_ty());
    auto*          om   = sel_plane_buf(n, "wsel.must");
    llvm::Value*   oy   = lv.four_state ? sel_plane_buf(n, "wsel.may") : null;
    llvm::Value*   oz   = lv.has_z ? sel_plane_buf(n, "wsel.z") : null;

    std::vector<llvm::Value*> args =
      wide_dyn_args(lv, lv_mm_ptr(lv), lv.has_z ? lv_z_ptr(lv) : nullptr, lv.store_width);
    args.push_back(om);
    args.push_back(oy);
    args.push_back(oz);
    b_.CreateCall(RUNTIME_FN(rt_wide_sel), args);

    llvm::Value* must = cast(b_.CreateLoad(bt, om), n, false);
    if (!lv.four_state) {
        return two_val(must);
    }
    const Plane got =
      packed(must, cast(b_.CreateLoad(bt, oy), n, false), lv.has_z ? cast(b_.CreateLoad(bt, oz), n, false) : zero(n));
    emit_encoding_check(got, true, cur_inst_);
    return got;
}

void BodyEmitter::wide_dyn_store_planes(const LValue& lv,
                                    llvm::Value*  mmp,
                                    llvm::Value*  zp,
                                    uint32_t      width,
                                    bool          four,
                                    Plane         rhs) {
    const uint32_t n    = lv.width;
    auto*          null = llvm::Constant::getNullValue(raw_ptr_ty());
    const auto spill = [&](llvm::Value* v, const char* name) -> llvm::Value* {
        auto* buf = sel_plane_buf(n, name);
        b_.CreateStore(cast(v, sel_buf_bits(n), false), buf);
        return buf;
    };

    emit_encoding_check(rhs, four, cur_inst_);
    std::vector<llvm::Value*> args = wide_dyn_args(lv, mmp, zp, width);
    args.push_back(spill(must_of(rhs, four), "wins.must"));
    args.push_back(four ? spill(may_of(rhs, true), "wins.may") : null);
    args.push_back(zp != nullptr ? spill(rhs.z != nullptr ? rhs.z : zero(n), "wins.z") : null);
    b_.CreateCall(RUNTIME_FN(rt_wide_ins), args);
}

void BodyEmitter::wide_dyn_store(const LValue& lv, Plane rhs) {
    wide_dyn_store_planes(lv, lv_mm_ptr(lv), lv.has_z ? lv_z_ptr(lv) : nullptr, lv.store_width,
                          lv.four_state, rhs);
}

// LRM 7.4.5, 7.5.1, 7.8.6, 7.10.1. Only dereference storage on the valid path.
Plane BodyEmitter::load_guarded(const Guarded& g) {
    const Plane otherwise = g.four_state ? Plane{ x_mm(g.width), zero(g.width) }
                                         : two_val(zero(g.width));
    return g.read_or(b_, [&](const LValue& lv) { return lower_load(lv); }, otherwise);
}

void BodyEmitter::store_guarded(const Guarded& g, Plane rhs) {
    g.when_valid(b_, [&](const LValue& lv) {
        const ServiceSnapshot old = service_snapshot(lv);
        lower_store(lv, rhs);
        service_after_write(lv, old);
    });
}

void BodyEmitter::lower_cond(Index i) {
    const Inst::Payload& p    = ir_->payload(i);
    const auto           regs = ir_->extra_data<Regions>(p.op_extra.extra);
    const Plane          cond = value_of(p.op_extra.op);

    llvm::Value* take = b_.CreateICmpNE(must_of(cond, type_of(p.op_extra.op).four_state), zero(1));

    auto* then_bb = llvm::BasicBlock::Create(ctx_, "then", fn_);
    auto* else_bb = llvm::BasicBlock::Create(ctx_, "else", fn_);
    auto* cont_bb = llvm::BasicBlock::Create(ctx_, "endif", fn_);
    llvm::MDNode* weights = regs.unlikely ? llvm::MDBuilder(ctx_).createBranchWeights(1, 2000) : nullptr;
    tag_site(b_.CreateCondBr(take, then_bb, else_bb, weights), i);

    b_.SetInsertPoint(then_bb);
    emit_feedback_probe(i, feedback::ProbeKind::Edge, 0);
    lower_region(ir_->region(regs.then_));
    branch_to(cont_bb);

    b_.SetInsertPoint(else_bb);
    emit_feedback_probe(i, feedback::ProbeKind::Edge, 1);
    lower_region(ir_->region(regs.else_));
    branch_to(cont_bb);

    b_.SetInsertPoint(cont_bb);
}

// Key is {may^must, must} so clean cases sit densely in [0, 2^W) and any x/z hits default.
void BodyEmitter::lower_switch(Index i) {
    const Inst::Payload& p    = ir_->payload(i);
    const auto           info = ir_->extra_data<SwitchInfo>(p.op_extra.extra);
    const Plane          sel  = value_of(p.op_extra.op);

    const bool     four = type_of(p.op_extra.op).four_state;
    const uint32_t w    = width_of(sel, four);
    llvm::Value*   must = must_of(sel, four);
    llvm::Value*   key  = must;
    uint32_t       keyw = w;
    if (four) {
        keyw            = 2 * w;
        llvm::Type* kty = int_ty(keyw);
        llvm::Value* u  = b_.CreateXor(must, may_of(sel, four));
        key = b_.CreateOr(b_.CreateZExt(must, kty), b_.CreateShl(b_.CreateZExt(u, kty), w));
    }
    llvm::Type* kty = int_ty(keyw);

    const std::span<const Index> arm_words = ir_->region(info.arms);
    constexpr uint32_t           arm_len   = sizeof(SwitchArm) / sizeof(uint32_t);
    const uint32_t               n_arms    = static_cast<uint32_t>(arm_words.size()) / arm_len;

    auto* default_bb = llvm::BasicBlock::Create(ctx_, "case.default", fn_);
    auto* cont_bb    = llvm::BasicBlock::Create(ctx_, "case.end", fn_);

    llvm::SwitchInst*     sw = b_.CreateSwitch(key, default_bb, n_arms);
    std::vector<uint32_t> case_arms;
    for (uint32_t a = 0; a < n_arms; ++a) {
        const auto arm = ir_->extra_data<SwitchArm>(
          static_cast<ExtraIndex>(static_cast<uint32_t>(info.arms.start) + a * arm_len));
        auto*      arm_bb = llvm::BasicBlock::Create(ctx_, "case.arm", fn_);

        const std::span<const Index> kw = ir_->region(arm.keys);
        for (size_t k = 0; k + 1 < kw.size(); k += 2) {
            const uint64_t val = static_cast<uint64_t>(kw[k]) | (static_cast<uint64_t>(kw[k + 1]) << 32);
            sw->addCase(llvm::ConstantInt::get(llvm::cast<llvm::IntegerType>(kty), val), arm_bb);
            case_arms.push_back(a);
        }

        b_.SetInsertPoint(arm_bb);
        emit_feedback_probe(i, feedback::ProbeKind::Edge, a);
        lower_region(ir_->region(arm.body));
        branch_to(cont_bb);
    }

    tag_site(sw, i, case_arms);
    b_.SetInsertPoint(default_bb);
    emit_feedback_probe(i, feedback::ProbeKind::Edge, n_arms);
    lower_region(ir_->region(info.default_));
    branch_to(cont_bb);

    b_.SetInsertPoint(cont_bb);
}

void BodyEmitter::lower_select_lazy(Index i) {
    const Inst::Payload& p    = ir_->payload(i);
    const auto           sel  = ir_->extra_data<SelectLazy>(p.op_extra.extra);
    const Plane          pred = value_of(p.op_extra.op);

    llvm::Value* take = b_.CreateICmpNE(must_of(pred, type_of(p.op_extra.op).four_state), zero(1));

    auto* then_bb = llvm::BasicBlock::Create(ctx_, "sel.then", fn_);
    auto* else_bb = llvm::BasicBlock::Create(ctx_, "sel.else", fn_);
    auto* cont_bb = llvm::BasicBlock::Create(ctx_, "sel.end", fn_);
    tag_site(b_.CreateCondBr(take, then_bb, else_bb), i);

    // Sound because build_str_temps allocates and initializes every string temp in the prologue.
    const bool is_str = type_of(i).is_string;
    // LRM 11.4.11. A real arm uses Plane.fp and must not fall into must_of.
    const bool is_real = type_of(i).is_real;
    const bool four = type_of(i).four_state;

    b_.SetInsertPoint(then_bb);
    emit_feedback_probe(i, feedback::ProbeKind::Edge, 0);
    lower_region(ir_->region(sel.then_));
    const Plane       tv       = is_str || is_real ? Plane{} : value_of(sel.then_val);
    llvm::Value*      ts       = is_str ? str_of(sel.then_val) : nullptr;
    llvm::Value*      tf       = is_real ? fp_of(value_of(sel.then_val)) : nullptr;
    llvm::BasicBlock* then_end = b_.GetInsertBlock();
    branch_to(cont_bb);

    b_.SetInsertPoint(else_bb);
    emit_feedback_probe(i, feedback::ProbeKind::Edge, 1);
    lower_region(ir_->region(sel.else_));
    const Plane       ev       = is_str || is_real ? Plane{} : value_of(sel.else_val);
    llvm::Value*      es       = is_str ? str_of(sel.else_val) : nullptr;
    llvm::Value*      ef       = is_real ? fp_of(value_of(sel.else_val)) : nullptr;
    llvm::BasicBlock* else_end = b_.GetInsertBlock();
    branch_to(cont_bb);

    b_.SetInsertPoint(cont_bb);
    if (is_str) {
        llvm::PHINode* h = b_.CreatePHI(ts->getType(), 2);
        h->addIncoming(ts, then_end);
        h->addIncoming(es, else_end);
        set_str(i, h);
        return;
    }
    if (is_real) {
        llvm::PHINode* f = b_.CreatePHI(tf->getType(), 2);
        f->addIncoming(tf, then_end);
        f->addIncoming(ef, else_end);
        set_value(i, real_plane(f));
        return;
    }
    llvm::PHINode* mm = b_.CreatePHI(tv.mm->getType(), 2);
    mm->addIncoming(tv.mm, then_end);
    mm->addIncoming(ev.mm, else_end);
    if (!four) {
        set_value(i, two_val(mm));
        return;
    }
    llvm::PHINode* z = b_.CreatePHI(tv.z->getType(), 2);
    z->addIncoming(tv.z, then_end);
    z->addIncoming(ev.z, else_end);
    set_value(i, { mm, z });
}

void BodyEmitter::lower_loop(Index i) {
    const Inst::Payload& p  = ir_->payload(i);
    const auto           lp = ir_->extra_data<LoopInfo>(p.extra);

    auto* head_bb = llvm::BasicBlock::Create(ctx_, "loop.head", fn_);
    auto* body_bb = llvm::BasicBlock::Create(ctx_, "loop.body", fn_);
    auto* step_bb = llvm::BasicBlock::Create(ctx_, "loop.step", fn_);
    auto* exit_bb = llvm::BasicBlock::Create(ctx_, "loop.exit", fn_);

    emit_feedback_probe(i, feedback::ProbeKind::LoopEntry);
    b_.CreateBr(lp.bottom_test ? body_bb : head_bb);

    b_.SetInsertPoint(head_bb);
    lower_region(ir_->region(lp.cond));
    llvm::Value* take = b_.CreateICmpNE(must_of(lp.pred), zero(1));
    // The passing edge gets its own block so a do-while's first pass is not counted as a test outcome.
    if (has_feedback_probe(i, feedback::ProbeKind::Edge, 0)) {
        auto* take_bb = llvm::BasicBlock::Create(ctx_, "loop.take", fn_);
        tag_site(b_.CreateCondBr(take, take_bb, exit_bb), i);
        b_.SetInsertPoint(take_bb);
        emit_feedback_probe(i, feedback::ProbeKind::Edge, 0);
        b_.CreateBr(body_bb);
    } else {
        tag_site(b_.CreateCondBr(take, body_bb, exit_bb), i);
    }

    b_.SetInsertPoint(body_bb);
    loop_targets_.push_back({ step_bb, exit_bb });
    loop_block_depth_.push_back(block_targets_.size());
    lower_region(ir_->region(lp.body));
    loop_block_depth_.pop_back();
    loop_targets_.pop_back();
    branch_to(step_bb); // a `return`/`break`/`continue` in the body terminates it; don't double-branch

    b_.SetInsertPoint(step_bb);
    lower_region(ir_->region(lp.step));
    b_.CreateBr(head_bb);

    b_.SetInsertPoint(exit_bb);
}

void BodyEmitter::lower_named_block(Index i) {
    const auto bi = ir_->extra_data<BlockInfo>(ir_->payload(i).extra);

    auto* end_bb = llvm::BasicBlock::Create(ctx_, "block.end", fn_);

    // A thunk-elided group links nothing because it cannot suspend (LRM 9.6.2).
    const uint32_t remote      = bi.remote != 0 && coro_.has_value() ? bi.label : kNoDisableTarget;
    llvm::Value*   node   = nullptr;
    const bool ends_thread = thread_ends_with_block(i);
    if (remote != kNoDisableTarget) {
        node = block_node(bi.label);
        // Force awaiter() before the body so the park slot exists when the node publishes it.
        emit_disable_link(remote, node, nullptr, ends_thread);
    }

    block_targets_.push_back({ bi.label, remote, node, end_bb });
    block_targets_.back().ends_thread = ends_thread;
    lower_region(ir_->region(bi.body));
    block_targets_.pop_back();
    branch_to(end_bb); // a `return` / `break` / `disable` already terminated it

    b_.SetInsertPoint(end_bb);
    emit_feedback_probe(i, feedback::ProbeKind::BlockEnd);
    if (remote != kNoDisableTarget) {
        emit_disable_unlink(remote, node);
        b_.CreateStore(b_.getInt32(0), b_.CreateStructGEP(design_.disable_node_ty(), node, 5));
    }
}

// One node per block per activation because a block cannot be inside itself.
llvm::Value* BodyEmitter::block_node(uint32_t label) {
    auto [it, fresh] = coro().block_nodes.try_emplace(label, nullptr);
    if (fresh) {
        it->second = entry_alloca(design_.disable_node_ty(), "block_node");
    }
    return it->second;
}

size_t BodyEmitter::block_index(uint32_t label) const {
    for (size_t n = block_targets_.size(); n > 0; --n) {
        if (block_targets_[n - 1].label == label) {
            return n - 1;
        }
    }

    throw BackendError{ ErrorReason::Internal, "internal: disable of a block that does not enclose it" };
}

// Unlink open remote-block nodes innermost first on exits that skip the block's end block.
// Otherwise the reused or freed frame leaves a dangling pointer or cycle.
llvm::BasicBlock* BodyEmitter::leave_blocks(size_t floor, llvm::BasicBlock* to) {
    return leave_from(block_targets_.size(), floor, to);
}

llvm::BasicBlock* BodyEmitter::leave_from(size_t top, size_t floor, llvm::BasicBlock* to) {
    while (top > floor && block_targets_[top - 1].remote == kNoDisableTarget) {
        --top;
    }
    if (top <= floor) {
        return to;
    }
    OpenNamedBlock& blk = block_targets_[top - 1];
    for (const OpenNamedBlock::Landing& l : blk.leave) {
        if (l.to == to && l.floor == floor) {
            return l.landing;
        }
    }
    auto* landing = llvm::BasicBlock::Create(ctx_, "block.leave", b_.GetInsertBlock()->getParent());
    blk.leave.push_back({ to, floor, landing });
    llvm::BasicBlock*                     next = leave_from(top - 1, floor, to);
    llvm::IRBuilderBase::InsertPointGuard guard(b_);
    b_.SetInsertPoint(landing);
    emit_disable_unlink(blk.remote, blk.node);
    b_.CreateStore(b_.getInt32(0), b_.CreateStructGEP(design_.disable_node_ty(), blk.node, 5));
    b_.CreateBr(next);
    return landing;
}

} // namespace clotho::ir::backend
