
#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

// Stop emitting once a `ret` terminates the block.
void Backend::lower_region(std::span<const Index> region) {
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
        if (b_.GetInsertBlock()->hasTerminator()) {
            break;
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
void Backend::branch_to(llvm::BasicBlock* bb) {
    if (!b_.GetInsertBlock()->hasTerminator()) {
        b_.CreateBr(bb);
    }
}

// lvalue is a plain Signal (queue-of-queue is rejected at the frontend), so
// the queue type comes straight from the signal table.
Ref Backend::queue_elem_type(Index queue_lv) {
    const Signal sig = ir_->payload(queue_lv).signal;
    return std::get<Type>(mod_.pool.get(mod_.signal(sig).type)).element;
}

Plane Backend::value_of(Index i) const {
    return values_[static_cast<uint32_t>(i)];
}

// No storage or ABI boundary holds a 2-state value packed. Pack/unpack happens at the boundary.
void Backend::set_value(Index i, Plane p) {
    values_[static_cast<uint32_t>(i)] = p;
}

// Backstops every place consumer so a value operand becomes a located refusal instead of a null dereference.
const Guarded& Backend::lvalue_of(Index i) const {
    const std::optional<Guarded>& lv = lvals_[static_cast<uint32_t>(i)];
    if (!lv.has_value()) {
        throw BackendError{ "internal: operand used as a place was lowered as a value" };
    }
    return *lv;
}

void Backend::set_lvalue(Index i, Guarded lv) {
    lvals_[static_cast<uint32_t>(i)] = std::move(lv);
}

llvm::Value* Backend::str_of(Index i) const {
    return str_vals_[static_cast<uint32_t>(i)];
}

void Backend::set_str(Index i, llvm::Value* handle) {
    str_vals_[static_cast<uint32_t>(i)] = handle;
}

// A waited-on string write must sit inside a str_chg_snapshot/str_chg_after bracket to avoid a missed notify.
llvm::Value* Backend::lv_string_ptr(const Guarded& g, StringUse use) {
    if (use == StringUse::Write && (g.chg != nullptr || str_signal_waited(g)) && str_chg_open_ == 0) {
        throw BackendError{ "internal: write to a waited-on string outside a change-notify "
                            "bracket (LRM 9.4.2)" };
    }
    const auto form = [&](const LValue& lv) -> llvm::Value* {
        if (lv.array_ty != nullptr) {
            llvm::Value* idx = lv.elem_idx != nullptr ? lv.elem_idx : b_.getInt32(0);
            return b_.CreateInBoundsGEP(lv.array_ty, lv.base, { b_.getInt32(0), idx });
        }
        // A string leaf inside an aggregate (struct member / class property) is
        // reached through the aggregate GEP path, not the bare base.
        return lv.is_agg ? agg_slot_ptr(lv) : lv.base;
    };
    // Invalid elements redirect to the sink handle (LRM 7.4.5, 7.5.1, Table 7-1).
    const auto sink = [&]() -> llvm::Value* {
        llvm::Value* s = str_sink_global();
        b_.CreateCall(RUNTIME_FN(rt_string_deinit), { s });
        emit_str_init(s);
        return s;
    };
    return g.pointer_or(b_, form, sink);
}

llvm::Value* Backend::str_sink_global() {
    if (env_->str_sink == nullptr) {
        llvm::Constant* init = str_empty_const();
        env_->str_sink = new llvm::GlobalVariable(env_->llmod, str_slot_ty(), /*isConstant=*/false,
                                             llvm::GlobalValue::InternalLinkage, init,
                                             "clotho.str.sink");
    }
    return env_->str_sink;
}

// Shared read-only empty handle. Consumers borrow and deep-copy what they keep.
llvm::Value* Backend::str_empty_global() {
    if (env_->str_empty == nullptr) {
        env_->str_empty = new llvm::GlobalVariable(env_->llmod, str_slot_ty(), /*isConstant=*/true,
                                                   llvm::GlobalValue::InternalLinkage, str_empty_const(),
                                                   "clotho.str.empty");
    }
    return env_->str_empty;
}

bool Backend::produces_string_temp(Index i) {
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

// Match `[Concat, lvalue leaf, Store]` to build directly into the target (alias-safe).
// Skip waited-on strings because the before-value is needed to detect changes.
bool Backend::forwarded_string_store(Index j) {
    if (ir_->tag(j) != Inst::Tag::Store) {
        return false;
    }
    const Inst::Payload& p  = ir_->payload(j);
    const auto           ji = static_cast<uint32_t>(j);
    if (static_cast<uint32_t>(p.binary.r) + 2 != ji || static_cast<uint32_t>(p.binary.l) + 1 != ji) {
        return false;
    }
    if (ir_->tag(p.binary.r) != Inst::Tag::Concat || !type_of(p.binary.r).is_string) {
        return false;
    }
    switch (ir_->tag(p.binary.l)) {
        case Inst::Tag::Signal: {
            const Signal      sig = ir_->payload(p.binary.l).signal;
            const SignalSlot& s   = slot_of(sig);
            return s.is_string && !s.is_array && !signal_has_waiters(sig);
        }
        case Inst::Tag::Local: {
            const uint32_t idx = ir_->payload(p.binary.l).local.index;
            if (idx >= frame_slots_.size() || !frame_slots_[idx].is_string) {
                return false;
            }
            // A `ref` formal's actual may be one (the call passes the thunk that wakes it
            // or touches its dump, in a design where some ref actual has waiters or is dumped).
            return !(frame_slots_[idx].is_ref && design_ref_wake_);
        }
        default:
            return false;
    }
}

FunctionId Backend::call_func_id(Index i) const {
    return ir_->tag(i) == Inst::Tag::CallVirtual
               ? ir_->extra_data<VirtualCallInfo>(ir_->payload(i).extra).func
               : ir_->extra_data<CallInfo>(ir_->payload(i).extra).func;
}

// Allocated in the prologue so loops reuse capacity. Forwarded concats use the target handle directly.
void Backend::build_str_temps() {
    str_temp_list_.clear();
    // A new body: a thunk's shared $finish exit released the previous one's temps.
    thunk_finish_bb_ = nullptr;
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
        auto* temp = b_.CreateAlloca(str_slot_ty(), nullptr, "str.tmp");
        temp->setAlignment(llvm::Align(alignof(rt_string)));
        emit_str_init(temp);
        set_str(i, temp);
        str_temp_list_.push_back(temp);
    }
}

Ref Backend::call_return_type(Index i) const {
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

void Backend::emit_agg_proto_fill(llvm::Value* dst, const DynElem& e) {
    const uint64_t size = env_->llmod.getDataLayout().getTypeAllocSize(e.agg_ty);
    b_.CreateMemCpy(dst, llvm::MaybeAlign(), agg_proto_global(e.elem_type), llvm::MaybeAlign(), b_.getInt64(size));
}

void Backend::lower_inst(Index i) {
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
        case Inst::Tag::BitSelect: {
            Guarded lv = lvalue_of(p.binary.l);
            if (lv.is_string) {
                // String indexing lowers to StrGetc / StrPutc in the frontend.
                throw BackendError{ "internal: string value in bit_select" };
            }
            // LRM 11.5.1.
            const Plane        idxp         = value_of(p.binary.r);
            llvm::Value* const cbase        = lv.bit_off != nullptr ? lv.bit_off : b_.getInt64(0);
            const uint32_t     cwidth       = lv.width;
            llvm::Value*       idx          = select_index(idxp, type_of(p.binary.r));
            llvm::Value* const unknown      = any_unknown(p.binary.r);
            lv.bit_off = lv.bit_off != nullptr ? b_.CreateAdd(lv.bit_off, idx) : idx;
            lv.width   = 1;
            std::optional<SelectVerdict> sv = resolve_constant_select(lv, cbase, cwidth, unknown);
            if (!sv) {
                sv = set_select_bounds(lv, cbase, cwidth, 1, unknown);
            }
            add_select_bounds_check(lv, i, p.binary.r, *sv, BoundsWhat::Bit, cwidth, 1);
            set_lvalue(i, lv);
            return;
        }
        case Inst::Tag::PartSelect: {
            Guarded            lv          = lvalue_of(p.op_extra.op);
            const auto         ps          = ir_->extra_data<PartSelect>(p.op_extra.extra);
            llvm::Value* const cbase       = lv.bit_off;
            const uint32_t     outer_width = lv.width;
            lv.bit_off                     = b_.CreateAdd(lv.bit_off, b_.getInt64(static_cast<int32_t>(ps.lsb)));
            lv.width                       = ps.msb - ps.lsb + 1;
            // LRM 11.5.1.
            if (!resolve_constant_select(lv, cbase, outer_width, b_.getFalse())) {
                const auto first = static_cast<int64_t>(static_cast<int32_t>(ps.lsb));
                if (first < 0 || first + lv.width > outer_width) {
                    set_select_bounds(lv, cbase, outer_width, lv.width, b_.getFalse());
                } else if (lv.masked() && lv.width != outer_width) {
                    // Stacked on a bounds-checked dynamic select, a write must narrow the inherited mask.
                    lv.range_mask_outer = true;
                }
            }
            set_lvalue(i, lv);
            return;
        }
        case Inst::Tag::DynPartSelect: {
            // LRM 11.5.1.
            Guarded            lv           = lvalue_of(p.op_extra.op);
            const auto         dps          = ir_->extra_data<DynPartSelect>(p.op_extra.extra);
            const Plane        offp         = value_of(dps.offset);
            llvm::Value* const cbase        = lv.bit_off != nullptr ? lv.bit_off : b_.getInt64(0);
            const uint32_t     cwidth       = lv.width;
            llvm::Value*       off          = select_index(offp, type_of(dps.offset));
            llvm::Value* const unknown      = any_unknown(dps.offset);
            lv.bit_off = lv.bit_off != nullptr ? b_.CreateAdd(lv.bit_off, off) : off;
            lv.width   = dps.width;
            std::optional<SelectVerdict> sv = resolve_constant_select(lv, cbase, cwidth, unknown);
            if (!sv) {
                sv = set_select_bounds(lv, cbase, cwidth, dps.width, unknown);
            }
            add_select_bounds_check(lv, i, dps.offset, *sv, BoundsWhat::Part, cwidth, dps.width);
            set_lvalue(i, lv);
            return;
        }
        case Inst::Tag::ElemSelect: {
            Guarded        lv     = lvalue_of(p.op_extra.op);
            const auto     es     = ir_->extra_data<ElemSelect>(p.op_extra.extra);
            const Type&    at     = std::get<Type>(mod_.pool.get(es.array_type));
            const bool     inner_container = at.kind == Type::Kind::DynArray || at.kind == Type::Kind::Queue;
            if (lv.is_assoc && inner_container) {
                // Resolve deferred dyn/queue assoc entries here (LRM 7.8.6, 7.8, 7.10).
                // Aggregate values stay deferred until the consumer picks read or write.
                lv = assoc_elem_lvalue(lv, es.for_write != 0);
            }
            if (at.kind == Type::Kind::DynArray) {
                // LRM 7.5. The heap is never touched past `len`.
                const DynElem e       = dynarr_elem(es.array_type);
                // Notify a waited-on container here since the paired store follows without a suspend.
                llvm::Value*  handle  = lv_handle_ptr(lv, es.for_write != 0 ? HandleUse::Mutate : HandleUse::Read);
                llvm::Value*  dataptr = b_.CreateLoad(
                  raw_ptr_ty(), b_.CreateStructGEP(dynarr_slot_ty(), handle, 0));
                llvm::Value* len = b_.CreateLoad(
                  b_.getInt64Ty(), b_.CreateStructGEP(dynarr_slot_ty(), handle, 1));
                // Record the handle's relocation epoch for `ref` checks.
                llvm::Value* epoch = b_.CreateStructGEP(
                  dynarr_slot_ty(), handle, handle_epoch_field(es.array_type));
                // LRM 7.4.5. An x/z index is invalid like an out-of-range one.
                const Plane     idxp    = value_of(es.index);
                const ElemBelow ei      = elem_index_below(idxp, type_of(es.index), len);
                llvm::Value*    idx64   = ei.idx64;
                llvm::Value*    unknown = any_unknown(es.index);
                llvm::Value*    inrange = b_.CreateAnd(ei.below, b_.CreateNot(unknown));
                if (e.is_string) {
                    // String element: an rt_string handle slot in the heap
                    // buffer. Bounds ride lv_string_ptr's sink redirect.
                    LValue sel;
                    sel.base          = dataptr;
                    sel.is_string     = true;
                    sel.slot_ty       = e.slot_ty;
                    sel.array_ty      = llvm::ArrayType::get(e.slot_ty, 0);
                    sel.elem_idx      = cast(idx64, 32, false);
                    sel.is_signal     = lv.is_signal;
                    sel.sig           = lv.sig;
                    sel.bounds_checks = lv.bounds_checks;
                    sel.epoch_chain   = lv.epoch_chain;
                    sel.epoch_chain.push_back(epoch);
                    set_lvalue(i, element_select(sel, lv, i, es.index, inrange, unknown, len));
                    return;
                }
                if (e.is_agg || e.is_handle) {
                    LValue sel      = dyn_agg_elem_lvalue(lv, e, dataptr, idx64);
                    sel.epoch_chain = lv.epoch_chain;
                    sel.epoch_chain.push_back(epoch);
                    set_lvalue(i, element_select(sel, lv, i, es.index, inrange, unknown, len));
                    return;
                }
                LValue       el;
                el.epoch_chain   = lv.epoch_chain;
                el.epoch_chain.push_back(epoch);
                carry_gc_place(el, lv);
                el.base          = dataptr;
                el.slot_ty       = e.slot_ty;
                el.has_z         = e.has_z;
                el.four_state    = e.four_state;
                el.array_ty      = llvm::ArrayType::get(e.slot_ty, 0);
                el.elem_idx      = cast(idx64, 32, false);
                el.store_width   = e.width;
                el.bit_off       = b_.getInt64(0);
                el.width         = e.width;
                el.is_signal     = lv.is_signal;
                el.sig           = lv.sig;
                el.bounds_checks = lv.bounds_checks;
                set_lvalue(i, element_select(el, lv, i, es.index, inrange, unknown, len));
                return;
            }
            if (at.kind == Type::Kind::Queue) {
                // LRM 7.10. Only address the ring slot when `i < len`.
                const DynElem e       = dynarr_elem(es.array_type);
                llvm::Value*  handle  = lv_handle_ptr(lv, es.for_write != 0 ? HandleUse::Mutate : HandleUse::Read);
                llvm::Value*  baseptr = b_.CreateLoad(
                  raw_ptr_ty(), b_.CreateStructGEP(queue_slot_ty(), handle, 0));
                llvm::Value* head = b_.CreateLoad(
                  b_.getInt64Ty(), b_.CreateStructGEP(queue_slot_ty(), handle, 1));
                llvm::Value* len = b_.CreateLoad(
                  b_.getInt64Ty(), b_.CreateStructGEP(queue_slot_ty(), handle, 2));
                llvm::Value* cap = b_.CreateLoad(
                  b_.getInt64Ty(), b_.CreateStructGEP(queue_slot_ty(), handle, 3));
                // Record the handle's relocation epoch for `ref` checks.
                llvm::Value* epoch = b_.CreateStructGEP(
                  queue_slot_ty(), handle, handle_epoch_field(es.array_type));
                // An x/z index is invalid for an unpacked array of any kind
                // (LRM 7.4.5), so it is part of the verdict, not just the report.
                const Plane     idxp    = value_of(es.index);
                const ElemBelow ei      = elem_index_below(idxp, type_of(es.index), len);
                llvm::Value*    idx64   = ei.idx64;
                llvm::Value*    unknown = any_unknown(es.index);
                llvm::Value*    inrange = b_.CreateAnd(ei.below, b_.CreateNot(unknown));
                llvm::Value* phys = queue_ring_slot(head, idx64, cap);
                if (e.is_string) {
                    LValue sel;
                    sel.base          = baseptr;
                    sel.is_string     = true;
                    sel.slot_ty       = e.slot_ty;
                    sel.array_ty      = llvm::ArrayType::get(e.slot_ty, 0);
                    sel.elem_idx      = cast(phys, 32, false);
                    sel.is_signal     = lv.is_signal;
                    sel.sig           = lv.sig;
                    sel.bounds_checks = lv.bounds_checks;
                    sel.epoch_chain   = lv.epoch_chain;
                    sel.epoch_chain.push_back(epoch);
                    set_lvalue(i, element_select(sel, lv, i, es.index, inrange, unknown, len));
                    return;
                }
                if (e.is_agg || e.is_handle) {
                    LValue sel      = dyn_agg_elem_lvalue(lv, e, baseptr, phys);
                    sel.epoch_chain = lv.epoch_chain;
                    sel.epoch_chain.push_back(epoch);
                    set_lvalue(i, element_select(sel, lv, i, es.index, inrange, unknown, len));
                    return;
                }
                LValue       el;
                el.base          = baseptr;
                el.slot_ty       = e.slot_ty;
                el.has_z         = e.has_z;
                el.four_state    = e.four_state;
                el.array_ty      = llvm::ArrayType::get(e.slot_ty, 0);
                el.elem_idx      = cast(phys, 32, false);
                el.store_width   = e.width;
                el.bit_off       = b_.getInt64(0);
                el.width         = e.width;
                el.is_signal     = lv.is_signal;
                el.sig           = lv.sig;
                el.bounds_checks = lv.bounds_checks;
                el.epoch_chain   = lv.epoch_chain;
                el.epoch_chain.push_back(epoch);
                carry_gc_place(el, lv);
                set_lvalue(i, element_select(el, lv, i, es.index, inrange, unknown, len));
                return;
            }
            // LRM 7.4.5, 11.5.1, Table 7-1. Compare at the index's own width and signedness.
            const Plane   idxp    = value_of(es.index);
            const ElemPos pos     = fixed_elem_pos(idxp, type_of(es.index), at.left, at.right);
            llvm::Value*  norm    = pos.pos;
            llvm::Value*  inrange = b_.CreateAnd(pos.in_range, b_.CreateNot(any_unknown(es.index)));
            lv.require(b_, inrange);
            add_elem_bounds_check(lv, i, lv, es.index, inrange, any_unknown(es.index), nullptr,
                                  static_cast<int32_t>(at.left), static_cast<int32_t>(at.right));
            if (lv.is_agg) {
                // Recursive storage is one ArrayType per dimension (not
                // flattened): push a nested-GEP index step. A runtime element
                // index makes the path non-static (deferred nonblocking path).
                // The GEP step itself still uses the raw (unclamped) norm --
                // an out-of-range dimension is caught by the verdict above,
                // which guards the eventual leaf load/store, not the GEP path.
                lv.agg_path.push_back(norm);
                lv.agg_static = false;
                lv.agg_leaf   = is_leaf_type(at.element);
                if (lv.agg_leaf) {
                    fill_agg_leaf(lv, at.element);
                }
                set_lvalue(i, lv);
                return;
            }
            const uint32_t stride = array_leaf_count(at.element);
            llvm::Value*   off    = stride == 1 ? norm : b_.CreateMul(norm, b_.getInt32(stride));
            lv.elem_idx           = lv.elem_idx != nullptr ? b_.CreateAdd(lv.elem_idx, off) : off;
            lv.bit_off            = b_.getInt64(0);
            set_lvalue(i, lv);
            return;
        }
        case Inst::Tag::AssocSelect: {
            // a[key] (LRM 7.8/7.9): build a deferred assoc element lvalue.
            const auto    aa = ir_->extra_data<AssocArg>(p.op_extra.extra);
            const DynElem e  = dynarr_elem(aa.assoc_type);
            // Resolve outer deferred assoc entries with get_ptr for reads so no entry is created (LRM 7.8.6).
            const Guarded raw_hlv = lvalue_of(p.op_extra.op);
            const Guarded hlv =
              raw_hlv.is_assoc ? assoc_elem_lvalue(raw_hlv, aa.for_write != 0) : raw_hlv;
            LValue el;
            el.is_assoc          = true;
            el.assoc_erase       = aa.for_write == kDeleteReceiver;
            el.assoc_handle      = lv_handle_ptr(hlv, HandleUse::Place);
            // LRM 9.4.3. Creating or replacing an entry notifies even if the value is unchanged.
            el.chg         = hlv.chg;
            el.chg_body    = hlv.chg_body;
            el.chg_body_ty = hlv.chg_body_ty;
            // The signal-map analog of `chg`: `a[k] = v` on a module-level /
            // static-property map must wake the map SIGNAL's Any waiters.
            el.mut_sig_valid = hlv.is_signal || hlv.mut_sig_valid;
            el.mut_sig       = hlv.is_signal ? hlv.sig : hlv.mut_sig;
            el.vif_ctx       = hlv.vif_ctx;
            el.ref_wake_fn   = hlv.ref_wake_fn;
            el.ref_wake_ctx  = hlv.ref_wake_ctx;
            // Record the map's relocation epoch after any enclosing container's epoch.
            el.epoch_chain       = hlv.epoch_chain;
            el.epoch_chain.push_back(b_.CreateStructGEP(assoc_slot_ty(), el.assoc_handle,
                                                        handle_epoch_field(aa.assoc_type)));
            el.assoc_key_arg     = aa.arg;
            el.assoc_key_type    = aa.assoc_type;
            // x/z-key validity (LRM 7.8.4 / 7.8.5) is computed alongside the
            // normalized span -- not here.
            el.assoc_ops         = elem_ops_global(aa.assoc_type);
            el.assoc_elem_type   = std::get<Type>(mod_.pool.get(aa.assoc_type)).element;
            el.assoc_val_string  = e.is_string;
            el.assoc_val_handle  = e.is_handle;
            carry_gc_place(el, hlv);
            // A class-handle key creates an owner reference even when the value type is not a handle.
            el.assoc_put_handle =
              (el.gc_owner != nullptr || el.gc_ref_slot != nullptr || el.gc_state_base != nullptr) &&
              (assoc_key_is_class_handle(aa.assoc_type) ||
               queries_.reaches_class_handle(std::get<Type>(mod_.pool.get(aa.assoc_type)).element));
            if (e.is_agg) {
                // Aggregate value: a deferred is_agg lvalue. A following MemberSelect / ElemSelect
                // extends the GEP path; the base resolves at Load / Store time.
                el.is_agg  = true;
                el.root_ty = e.agg_ty;
                set_lvalue(i, el);
                return;
            }
            // Managed value elements carry only the slot type; plane facts are meaningless for them.
            el.slot_ty     = e.slot_ty;
            el.handle_type = e.elem_type;
            el.has_z       = e.has_z;
            el.four_state  = e.four_state;
            el.store_width = e.width;
            // Use a zero offset rather than null because stacked PartSelect calls CreateAdd on bit_off.
            el.bit_off     = b_.getInt64(0);
            el.width       = e.width;
            set_lvalue(i, el);
            return;
        }
        case Inst::Tag::AssocDefault: {
            // The `'{default: v}` slot (LRM 7.9.11): the same deferred assoc lvalue as a[key], minus the key.
            const auto&   pt = p.op_type;
            const DynElem e  = dynarr_elem(pt.type);
            LValue        el;
            el.is_assoc         = true;
            el.assoc_default    = true;
            const Guarded& dlv  = lvalue_of(pt.op);
            el.assoc_handle     = lv_handle_ptr(dlv, HandleUse::Place);
            // Same as a[k]: writing the pattern-default slot changes what an
            // absent key reads back, so it is a mutation of the property.
            el.chg              = dlv.chg;
            el.chg_body         = dlv.chg_body;
            el.chg_body_ty      = dlv.chg_body_ty;
            el.mut_sig_valid    = dlv.is_signal || dlv.mut_sig_valid;
            el.mut_sig          = dlv.is_signal ? dlv.sig : dlv.mut_sig;
            el.vif_ctx          = dlv.vif_ctx;
            el.ref_wake_fn      = dlv.ref_wake_fn;
            el.ref_wake_ctx     = dlv.ref_wake_ctx;
            el.epoch_chain      = dlv.epoch_chain;
            el.epoch_chain.push_back(b_.CreateStructGEP(assoc_slot_ty(), el.assoc_handle,
                                                        handle_epoch_field(pt.type)));
            el.assoc_ops        = elem_ops_global(pt.type);
            el.assoc_elem_type  = std::get<Type>(mod_.pool.get(pt.type)).element;
            el.assoc_val_string = e.is_string;
            el.assoc_val_handle = e.is_handle;
            // No key span, so no key handle can be stored: the `'{default: v}`
            // slot is reached through rt_assoc_default_ptr (LRM 7.9.11).
            carry_gc_place(el, dlv);
            if (e.is_agg) {
                el.is_agg  = true;
                el.root_ty = e.agg_ty;
                set_lvalue(i, el);
                return;
            }
            el.slot_ty     = e.slot_ty;
            el.handle_type = e.elem_type;
            el.has_z       = e.has_z;
            el.four_state  = e.four_state;
            el.store_width = e.width;
            // Use a zero offset rather than null because stacked PartSelect calls CreateAdd on bit_off.
            el.bit_off     = b_.getInt64(0);
            el.width       = e.width;
            set_lvalue(i, el);
            return;
        }
        case Inst::Tag::MemberSelect: {
            const auto ms = ir_->extra_data<MemberSelect>(p.op_extra.extra);
            set_lvalue(i, agg_member(lvalue_of(p.op_extra.op), ms.struct_type, ms.field_index));
            return;
        }
        case Inst::Tag::ArrSlice: {
            Guarded    lv = lvalue_of(p.op_extra.op);
            const auto as = ir_->extra_data<ArrSlice>(p.op_extra.extra);
            const Type& st = std::get<Type>(mod_.pool.get(as.slice_type));
            if (lv.is_agg) {
                throw BackendError{ "aggregate-element unpacked-array slice not supported" };
            }
            const uint32_t stride = array_leaf_count(st.element);
            if (as.first_pos != 0) {
                llvm::Value* off = b_.getInt32(as.first_pos * stride);
                lv.elem_idx      = lv.elem_idx != nullptr ? b_.CreateAdd(lv.elem_idx, off) : off;
            }
            lv.bit_off = b_.getInt64(0);
            set_lvalue(i, lv);
            return;
        }
        case Inst::Tag::IfaceRef: {
            // The handle a `vif = bus;` stores: the address of that instance's
            // context record, as an i64 (LRM 25.9). A link-time constant.
            const auto info = ir_->extra_data<IfaceInst>(p.extra);
            if (info.scope >= anchor_of_scope_.size() ||
                anchor_of_scope_[info.scope] == SignalSlot::no_anchor) {
                throw BackendError{ "internal: virtual interface names an unanchored scope" };
            }
            Anchor& a = anchors_[anchor_of_scope_[info.scope]];
            set_value(i, two_val(b_.CreatePtrToInt(ensure_ctx(a), b_.getInt64Ty())));
            return;
        }
        case Inst::Tag::IfaceSignal: {
            const auto   rep    = ir_->extra_data<IfaceMember>(p.op_extra.extra).signal;
            llvm::Value* handle = must_of(p.op_extra.op);
            emit_null_handle_check(handle, i, NullKind::Iface);
            llvm::Value* ctx = b_.CreateIntToPtr(handle, raw_ptr_ty());
            CtxOverride  ov(*this, ctx, slot_of(rep).anchor);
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
            if (gc_alloc_is_inline(class_ref)) {
                body = emit_gc_alloc_fast(class_ref, site);
            } else {
                body = b_.CreateCall(RUNTIME_FN(rt_gc_alloc),
                                     { gc_mutator_cur(), b_.getInt64(gc_object_bytes(class_ref)),
                                       class_gc_map_global(class_ref), site });
            }
            // LRM 8.20, 8.16. Store the descriptor before initializing the body because event
            // initialization can collect, and rt_gc_find_object recognizes objects by this word.
            b_.CreateStore(class_vptr(class_ref), b_.CreateStructGEP(class_body_ty(class_ref), body, 0));
            emit_class_body_init(class_ref, body);
            set_value(i, two_val(b_.CreatePtrToInt(body, b_.getInt64Ty())));
            return;
        }
        case Inst::Tag::HandleDeref: {
            llvm::Value* handle = must_of(p.op_type.op);
            const bool fresh = ir_->tag(p.op_type.op) == Inst::Tag::ClassNew;
            if (!fresh) {
                emit_null_handle_check(handle, i);
            }
            LValue       lv{};
            lv.base      = b_.CreateIntToPtr(handle, raw_ptr_ty());
            lv.root_ty   = class_body_ty(p.op_type.type);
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
                throw BackendError{ "internal: class without a descriptor" };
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
                throw BackendError{ "internal: interface class without an id" };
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
            const Guarded& raw = lvalue_of(p.unary);
            // A place reached through a virtual interface resolves every
            // def-relative base against the instance the handle named.
            CtxOverride ov(*this, raw.vif_ctx, lvalue_ctx_anchor(raw));
            emit_bounds_reports(raw, /*is_write=*/false);
            // Resolve assoc entries before dispatching on leaf storage class (LRM 7.8.6).
            const Guarded lv = raw.is_assoc ? assoc_elem_lvalue(raw, /*for_write=*/false) : raw;
            if (lv.is_handle) {
                // A container handle has no plane value; every legal consumer uses the dedicated ops.
                throw BackendError{ "plane load of a container handle" };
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
            const Guarded& raw = lvalue_of(p.binary.l);
            CtxOverride    ov(*this, raw.vif_ctx, lvalue_ctx_anchor(raw));
            emit_bounds_reports(raw, /*is_write=*/true);
            // Resolve assoc entries with put_ptr before dispatching on leaf storage class (LRM 7.8).
            const bool    deferred = raw.is_assoc;
            const Guarded lv       = deferred ? assoc_elem_lvalue(raw, /*for_write=*/true) : raw;
            if (lv.is_handle) {
                throw BackendError{ "plane store to a container handle" };
            }
            if (lv.is_string) {
                // A forwarded concat already built its result in the target.
                // Only a Signal or Local target can be forwarded, so an assoc element never is.
                if (!deferred && forwarded_string_store(i)) {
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
            if (deferred) {
                // Assoc elements have no wait servicing. Invalid writes are no-ops (LRM 7.4.5, 7.8.6).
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
            const Guarded&             lv = lvalue_of(lv_i);
            std::optional<CtxOverride> ov;
            ov.emplace(*this, lv.vif_ctx, lvalue_ctx_anchor(lv));
            emit_bounds_reports(lv, /*is_write=*/true);
            if (gated && lv.is_string) {
                throw BackendError{ "internal: a force or assign target is a string" };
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
            emit_gc_barrier_for(lv, gc_store_bytes(lv));
            lv.when_valid(b_, [&](const LValue& v) {
                if (gated) {
                    if (v.is_signal && !v.is_agg && slot_of(v.sig).vif_rec) {
                        emit_array_nba(v, rhs);
                        return;
                    }
                    const auto info = ir_->extra_data<StoreNbGatedInfo>(p.op_extra.extra);
                    if (!v.is_signal || v.is_agg || slot_of(v.sig).is_array || is_intra_target(v.sig) ||
                        ir_->tag(info.force_site) != Inst::Tag::Signal) {
                        throw BackendError{ "internal: a gated nonblocking assignment does not commit through "
                                            "its block" };
                    }
                    nba_hold_ = nba_hold_of(*ir_, i);
                    lower_store_nb(v, rhs);
                    nba_hold_ = NbaHold{};
                    return;
                }
                const bool agg_partial = v.is_agg && v.agg_leaf && !selects_whole(v);
                // Aggregate leaves are classified before vif members so they take the right record queue.
                if (v.is_signal && !v.is_agg && (slot_of(v.sig).is_array || slot_of(v.sig).vif_rec)) {
                    emit_array_nba(v, rhs);
                } else if (v.is_agg && (!v.agg_static || agg_partial || slot_of(v.sig).vif_rec)) {
                    emit_agg_nba(v, rhs);
                } else {
                    lower_store_nb(v, rhs);
                }
                // Timed-NBA signals use the member's record list; the record carries the instance.
                if (v.is_signal && is_intra_target(v.sig)) {
                    ov.reset();
                    emit_intra_nba_ordered(v, rhs);
                }
            });
            return;
        }
        case Inst::Tag::AggCopy: {
            const auto info = ir_->extra_data<AggCopyInfo>(p.op_extra.extra);
            Guarded    dlv  = lvalue_of(p.op_extra.op);
            Guarded    slv  = lvalue_of(info.src);
            emit_bounds_reports(dlv, /*is_write=*/true);
            emit_bounds_reports(slv, /*is_write=*/false);
            if (dlv.is_assoc) {
                dlv = assoc_elem_lvalue(dlv, /*for_write=*/true);
            }
            if (slv.is_assoc) {
                slv = assoc_elem_lvalue(slv, /*for_write=*/false);
            }
            // Emit after assoc resolution and before the guard so whole-record copies of handles are logged.
            emit_gc_barrier_for(
              dlv,
              std::max<uint64_t>(env_->llmod.getDataLayout().getTypeAllocSize(agg_storage_ty(info.type)),
                                 2 * sizeof(void*)));
            // LRM 7.4.5.
            dlv.when_valid(b_, [&](const LValue& d) { emit_agg_copy(info, d, slv); });
            return;
        }

        // Nonblocking intra-assignment delay (`x <= #d y`, LRM 9.4.5): sample the RHS now
        // into a deferred record, arm it on the wheel for `now + d`, and continue without suspending.
        case Inst::Tag::StoreNbDelay: {
            const auto    info  = ir_->extra_data<StoreNbDelayInfo>(p.op_extra.extra);
            const Guarded& lv   = lvalue_of(p.op_extra.op);
            emit_bounds_reports(lv, /*is_write=*/true);
            // Log the design-state card at arm time so a collection between arm and commit cannot miss it.
            assert(lv.gc_owner == nullptr && "a deferred store targets a signal");
            emit_gc_barrier_for(lv, gc_store_bytes(lv));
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
            const Guarded& lv   = lvalue_of(p.op_extra.op);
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
            const Guarded& lv   = lvalue_of(p.op_extra.op);
            emit_bounds_reports(lv, /*is_write=*/true);
            assert(lv.gc_owner == nullptr && "a deferred store targets a signal");
            emit_gc_barrier_for(lv, gc_store_bytes(lv));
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
                    traced.push_back({ is_event ? event_obj_for(tr.signal) : storage_ptr(slot_of(tr.signal)),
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
        case Inst::Tag::DynArrayDelete: {
            const auto& pd = ir_->payload(i).op_type;
            emit_handle_delete(lv_handle_ptr(lvalue_of(pd.op), HandleUse::Mutate), pd.type);
            return;
        }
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
            lower_queue_delete_all(i);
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
        case Inst::Tag::AssocReset:
            lower_assoc_reset(i);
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
            const Plane eq   = lower_agg_eq(lvalue_of(p.op_extra.op), lvalue_of(info.rhs), info.type, info.mode);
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
                throw BackendError{ "internal: string value in repl" };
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
                throw BackendError{ "internal: conversion of a string or a real value" };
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
            const Guarded& lv = lvalue_of(p.op_extra.op);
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
            const Guarded& lv = lvalue_of(p.binary.l);
            llvm::Value*  v        = cast(must_of(p.binary.r), 32, true);
            llvm::Value* snap = str_chg_snapshot(lv);
            b_.CreateCall(
              fn, { lv_string_ptr(lv, StringUse::Write), v, alloc_site_global(loc_text(i), "string") });
            str_chg_after(lv, snap);
            return;
        }
        case Inst::Tag::StrRealtoa: {
            const Guarded& lv = lvalue_of(p.binary.l);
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
            const uint32_t spill  = plane_bytes(type_of(p.op_extra.op).width);
            llvm::Value*   valbuf = b_.CreateAlloca(b_.getInt8Ty(), b_.getInt32(spill), "enum.val");
            b_.CreateAlignedStore(must_of(p.op_extra.op), valbuf, llvm::Align(1));
            b_.CreateCall(RUNTIME_FN(rt_enum_name),
                          { str_of(i),
                            valbuf,
                            b_.getInt32(vbytes),
                            b_.getInt32(count),
                            vg,
                            ng,
                            lg,
                            b_.getInt32(type_of(p.op_extra.op).width),
                            b_.getInt32(info.fmt_fallback),
                            b_.getInt32(info.is_signed),
                            alloc_site_global(loc_text(i), "string") });
            return;
        }
        case Inst::Tag::ContainerFmtP: {
            const auto&        pt = p.op_type;
            const ContainerFmt cf = container_fmt(pt.type);
            b_.CreateCall(RUNTIME_FN(rt_container_format_p),
                          { str_of(i),
                            lv_handle_ptr(lvalue_of(pt.op), HandleUse::Read),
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
            llvm::Value*   buf = b_.CreateAlloca(b_.getInt8Ty(), b_.getInt32(pb), "str.pack");
            b_.CreateAlignedStore(must_of(p.unary), buf, llvm::Align(1));
            b_.CreateCall(RUNTIME_FN(rt_string_from_packed), { str_of(i), buf, b_.getInt32(t.width),
                                                  alloc_site_global(loc_text(i), "string") });
            return;
        }
        case Inst::Tag::StrToPacked: {
            const ValueType to  = value_type_of(mod_.pool, p.op_type.type);
            const uint32_t pb  = plane_bytes(to.width);
            llvm::Value*   buf = b_.CreateAlloca(b_.getInt8Ty(), b_.getInt32(pb), "str.unpack");
            b_.CreateCall(RUNTIME_FN(rt_string_to_packed), { str_of(p.op_type.op), buf, b_.getInt32(to.width) });
            llvm::Value* v = b_.CreateAlignedLoad(int_ty(to.width), buf, llvm::Align(1));
            set_value(i, known_plane(v, to.four_state));
            return;
        }
        case Inst::Tag::StrAppendPacked: {
            // The runtime keeps 0x00 bytes because a stream has a known bit count.
            const ValueType t   = type_of(p.binary.r);
            const uint32_t pb  = plane_bytes(t.width);
            llvm::Value*   buf = b_.CreateAlloca(b_.getInt8Ty(), b_.getInt32(pb), "str.append");
            b_.CreateAlignedStore(must_of(p.binary.r), buf, llvm::Align(1));
            const Guarded& alv = lvalue_of(p.binary.l);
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
            if (p.label == kNoDisableTarget && cur_fn_ != nullptr) {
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
                emit_defer_gen_bump_at(defer_gen_ptr_for(sched_state_.group_of[mod_.disable_flush_proc[p.label]]),
                                       kGenDisableBump);
            }
            return;
        case Inst::Tag::DisableAbort:
            // LRM 9.6.2 example 4. Self-disable exits via the epilogue, skipping copy-out.
            b_.CreateBr(leave_blocks(0, task_epilogue_bb_));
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
                b_.CreateCall(RUNTIME_FN(rt_wheel_schedule_rel), { wheel_, node, ticks, event_delay_thunk() });
            };
            if (auto* c = llvm::dyn_cast<llvm::ConstantInt>(ticks)) {
                if (c->isZero()) {
                    emit_event_pend_guarded(handle);
                } else {
                    schedule();
                }
                return;
            }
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
            b_.CreateCall(RUNTIME_FN(rt_monitor_set), { sym(fn_decls_[static_cast<uint32_t>(body)]), callee_record(body) });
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
            if (p.scale > 1) {
                now = b_.CreateUDiv(b_.CreateAdd(now, b_.getInt64(p.scale / 2)),
                                    b_.getInt64(p.scale));
            }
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
            llvm::Value* rng = agg_slot_ptr(lvalue_of(ir_->payload(i).unary).unguarded());
            set_value(i, lower_urandom(rng));
            return;
        }

        case Inst::Tag::ObjRandSeed: {
            // LRM 18.14.2.
            const auto&  p    = ir_->payload(i).binary;
            llvm::Value* rng  = agg_slot_ptr(lvalue_of(p.l).unguarded());
            llvm::Value* seed = cast(must_of(p.r), 64, false);
            b_.CreateCall(RUNTIME_FN(rt_urandom_seed), { rng, seed });
            return;
        }

        case Inst::Tag::RandcNext: {
            // LRM 18.6.
            const auto&  p    = ir_->payload(i).op_extra;
            const auto   info = ir_->extra_data<RandcInfo>(p.extra);
            llvm::Value* seen = agg_slot_ptr(lvalue_of(p.op).unguarded());
            llvm::Value* rng  = agg_slot_ptr(lvalue_of(info.rng).unguarded());
            set_value(i, two_val(b_.CreateCall(RUNTIME_FN(rt_randc_next),
                                               { seen, b_.getInt32(info.nvals), rng })));
            return;
        }

        case Inst::Tag::Arg: {
            const uint32_t k    = p.arg.position;
            const uint32_t base = param_llvm_index_[k];
            if (is_string_type(cur_fn_->param_types[k])) {
                set_str(i, fn_->getArg(base));
                return;
            }
            const ValueType t = value_type_of(mod_.pool, p.arg.type);
            Plane         v   = t.four_state ? Plane{ fn_->getArg(base), fn_->getArg(base + 1) }
                                             : two_val(fn_->getArg(base));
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

Plane Backend::lower_constant(Ref ref) {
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
void Backend::lower_string_constant(Index i, Ref ref) {
    const std::span<const uint8_t> bytes = mod_.pool.bytes(ref);
    llvm::Value*                   glob  = b_.CreateGlobalString(
      llvm::StringRef(reinterpret_cast<const char*>(bytes.data()), bytes.size()), "str.lit");
    b_.CreateCall(RUNTIME_FN(rt_string_assign_bytes), { str_of(i), glob, b_.getInt64(bytes.size()),
                                           alloc_site_global(loc_text(i), "string") });
}

uint32_t Backend::body_scope() const {
    return cur_fn_ != nullptr ? cur_fn_->scope : cur_proc_scope_;
}

// Borrowed read-only rt_string pointing at constant bytes. Do not write through it.
llvm::GlobalVariable* Backend::inst_path_global(uint32_t anchor) {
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
    const std::string& path   = anchors_[anchor].name;
    llvm::Module&      root   = root_env_->llmod;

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

llvm::Value* Backend::inst_path_handle(uint32_t scope) {
    if (scope == Process::no_scope || scope >= anchor_of_scope_.size() ||
        anchor_of_scope_[scope] == SignalSlot::no_anchor) {
        throw BackendError{ "internal: inst_path in a body that belongs to no instance" };
    }
    const uint32_t anchor = anchor_of_scope_[scope];
    if (own_ctx_ != nullptr && anchor == own_anchor_) {
        Anchor& a = anchors_[anchor];
        return ctx_field(a, a.ctx_name_base, llvm::PointerType::getUnqual(ctx_));
    }
    if (own_anchor_ != SignalSlot::no_anchor) {
        taint("reads the name of an instance it has no record of");
    }
    return sym(inst_path_global(anchor));
}

void Backend::lower_string_concat(Index i) {
    std::array<Index, 4> scratch;
    const auto           parts  = ir_->operands(i, scratch);
    const auto           n      = static_cast<uint32_t>(parts.size());
    auto*                arr_ty = llvm::ArrayType::get(llvm::PointerType::getUnqual(ctx_), n);
    llvm::Value*         arr    = b_.CreateAlloca(arr_ty, nullptr, "str.parts");
    for (uint32_t k = 0; k < n; ++k) {
        b_.CreateStore(str_of(parts[k]),
                       b_.CreateInBoundsGEP(arr_ty, arr, { b_.getInt32(0), b_.getInt32(k) }));
    }
    b_.CreateCall(RUNTIME_FN(rt_string_concat), { str_of(i), arr, b_.getInt32(n),
                                     alloc_site_global(loc_text(i), "string") });
}

Plane Backend::lower_string_relation(Inst::Tag tag, Index l, Index r) {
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

llvm::APInt Backend::apint_from_bytes(std::span<const uint8_t> bytes, uint32_t width) {
    const unsigned        words = (width + 63) / 64;
    std::vector<uint64_t> buf(words, 0);
    std::memcpy(buf.data(), bytes.data(), std::min<size_t>(bytes.size(), static_cast<size_t>(words) * 8));
    return llvm::APInt(width, llvm::ArrayRef<uint64_t>(buf.data(), words));
}

llvm::ConstantInt* Backend::const_from_bytes(std::span<const uint8_t> bytes, uint32_t width) {
    return llvm::ConstantInt::get(ctx_, apint_from_bytes(bytes, width));
}

LValue Backend::signal_lvalue(Signal sig) {
    const SignalSlot& s = slot_of(sig);
    LValue            lv{};
    if (s.is_agg) {
        lv.base      = storage_ptr(s);
        lv.root_ty   = s.storage_ty;
        lv.is_agg    = true;
        lv.is_signal = true;
        lv.sig       = sig;
    } else {
        lv.base        = storage_ptr(s);
        lv.slot_ty     = s.slot_ty;
        lv.four_state  = s.four_state;
        lv.has_z       = s.has_z;
        lv.array_ty    = s.is_array ? llvm::cast<llvm::ArrayType>(s.storage_ty) : nullptr;
        lv.store_width = s.width;
        lv.bit_off     = b_.getInt64(0);
        lv.width       = s.width;
        lv.is_signal   = true;
        lv.sig         = sig;
        lv.is_string   = s.is_string;
    }
    if (queries_.reaches_class_handle(s.ir_type)) {
        lv.gc_state_base = lv.base;
        lv.gc_state_sig  = sig;
    }
    return lv;
}

// Ref formals emit the relocation-epoch check before resolving.
LValue Backend::local_lvalue(uint32_t index) {
    const FrameSlot& s    = frame_slots_[index];
    llvm::Value*     base = nullptr;
    if (s.is_ref) {
        emit_ref_epoch_check(ref_ptr_[index]);
        base = ref_ptr_[index].slot;
    }
    if (s.is_agg) {
        LValue lv{};
        lv.base      = base != nullptr ? base : b_.CreateStructGEP(frame_ty_, frame_, index);
        lv.root_ty   = s.storage_ty;
        lv.is_agg    = true;
        lv.is_signal = false;
        if (s.is_ref && design_ref_wake_) {
            lv.ref_wake_fn  = ref_ptr_[index].wake_fn;
            lv.ref_wake_ctx = ref_ptr_[index].wake_ctx;
        }
        set_gc_ref_place(lv, index);
        return lv;
    }
    if (base == nullptr) {
        base = b_.CreateStructGEP(frame_ty_, frame_, index);
    }
    LValue lv;
    lv.base        = base;
    lv.queue_bound = s.is_ref ? ref_ptr_[index].bound : nullptr;
    lv.slot_ty     = s.slot_ty;
    lv.four_state  = s.four_state;
    lv.has_z       = s.four_state;
    lv.store_width = s.width;
    lv.bit_off     = b_.getInt64(0);
    lv.width       = s.width;
    lv.is_signal   = false;
    lv.sig         = Signal{ 0 };
    lv.is_string   = s.is_string;
    if (s.is_ref && design_ref_wake_) {
        lv.ref_wake_fn  = ref_ptr_[index].wake_fn;
        lv.ref_wake_ctx = ref_ptr_[index].wake_ctx;
    }
    set_gc_ref_place(lv, index);
    return lv;
}

void Backend::set_gc_ref_place(LValueInfo& lv, uint32_t index) {
    const FrameSlot& s = frame_slots_[index];
    if (s.is_ref && queries_.reaches_class_handle(s.ir_type)) {
        lv.gc_ref_slot  = ref_ptr_[index].slot;
        lv.gc_ref_chain = ref_ptr_[index].chain;
    }
}

Plane Backend::lower_load(const LValue& lv) {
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
        if (selects_whole(lv)) {
            return two_val(v);
        }
        // LRM 11.5.1.
        if (lv.masked()) {
            llvm::Value* shifted = align_shl(v, b_.CreateNeg(lv.bit_off), w);
            llvm::Value* valid   = align_shl(window_mask(lv, w), b_.CreateNeg(lv.bit_off), w);
            return two_val(cast(b_.CreateAnd(shifted, valid), lv.width, false));
        }
        llvm::Value* off = cast(lv.bit_off, w, false);
        return two_val(cast(b_.CreateLShr(v, off), lv.width, false));
    }

    llvm::Value*   mm = b_.CreateLoad(int_ty(2 * w), lv_mm_ptr(lv));
    llvm::Value* z = lv.has_z ? static_cast<llvm::Value*>(b_.CreateLoad(int_ty(w), lv_z_ptr(lv))) : zero(w);
    if (selects_whole(lv)) {
        return { mm, z };
    }
    const Plane full = { mm, z };
    // LRM 11.5.1.
    if (lv.masked()) {
        llvm::Value* down  = b_.CreateNeg(lv.bit_off);
        llvm::Value* must  = align_shl(must_of(full, true), down, w);
        llvm::Value* may   = align_shl(may_of(full, true), down, w);
        llvm::Value* zp    = align_shl(z, down, w);
        llvm::Value* valid = align_shl(window_mask(lv, w), down, w);
        llvm::Value* oob   = b_.CreateNot(valid);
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
std::vector<llvm::Value*> Backend::wide_dyn_args(const LValue& lv, llvm::Value* mmp, llvm::Value* zp, uint32_t width) {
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
uint32_t Backend::sel_buf_bits(uint32_t n) {
    return ((n + 63) / 64) * 64;
}

llvm::AllocaInst* Backend::sel_plane_buf(uint32_t n, const char* name) {
    return entry_alloca(int_ty(sel_buf_bits(n)), name);
}

Plane Backend::wide_dyn_load(const LValue& lv) {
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

void Backend::wide_dyn_store_planes(const LValue& lv,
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

void Backend::wide_dyn_store(const LValue& lv, Plane rhs) {
    wide_dyn_store_planes(lv, lv_mm_ptr(lv), lv.has_z ? lv_z_ptr(lv) : nullptr, lv.store_width,
                          lv.four_state, rhs);
}

// LRM 7.4.5, 7.5.1, 7.8.6, 7.10.1. Only dereference storage on the valid path.
Plane Backend::load_guarded(const Guarded& g) {
    const Plane otherwise = g.four_state ? Plane{ x_mm(g.width), zero(g.width) }
                                         : two_val(zero(g.width));
    return g.read_or(b_, [&](const LValue& lv) { return lower_load(lv); }, otherwise);
}

void Backend::store_guarded(const Guarded& g, Plane rhs) {
    g.when_valid(b_, [&](const LValue& lv) {
        const ServiceSnapshot old = service_snapshot(lv);
        lower_store(lv, rhs);
        service_after_write(lv, old);
    });
}

void Backend::lower_cond(Index i) {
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
void Backend::lower_switch(Index i) {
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

void Backend::lower_select_lazy(Index i) {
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

void Backend::lower_loop(Index i) {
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

void Backend::lower_named_block(Index i) {
    const auto bi = ir_->extra_data<BlockInfo>(ir_->payload(i).extra);

    auto* end_bb = llvm::BasicBlock::Create(ctx_, "block.end", fn_);

    // A thunk-elided group links nothing because it cannot suspend (LRM 9.6.2).
    const uint32_t remote = bi.remote != 0 && hdl_ != nullptr ? bi.label : kNoDisableTarget;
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
        b_.CreateStore(b_.getInt32(0), b_.CreateStructGEP(disable_node_ty(), node, 5));
    }
}

// One node per block per activation because a block cannot be inside itself.
llvm::Value* Backend::block_node(uint32_t label) {
    auto [it, fresh] = block_nodes_.try_emplace(label, nullptr);
    if (fresh) {
        llvm::IRBuilder<> ab(coro_begin_->getParent(), std::next(coro_begin_->getIterator()));
        it->second = ab.CreateAlloca(disable_node_ty(), nullptr, "block_node");
    }
    return it->second;
}

size_t Backend::block_index(uint32_t label) const {
    for (size_t n = block_targets_.size(); n > 0; --n) {
        if (block_targets_[n - 1].label == label) {
            return n - 1;
        }
    }

    throw BackendError{ "internal: disable of a block that does not enclose it" };
}

// Unlink open remote-block nodes innermost first on exits that skip the block's end block.
// Otherwise the reused or freed frame leaves a dangling pointer or cycle.
llvm::BasicBlock* Backend::leave_blocks(size_t floor, llvm::BasicBlock* to) {
    return leave_from(block_targets_.size(), floor, to);
}

llvm::BasicBlock* Backend::leave_from(size_t top, size_t floor, llvm::BasicBlock* to) {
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
    b_.CreateStore(b_.getInt32(0), b_.CreateStructGEP(disable_node_ty(), blk.node, 5));
    b_.CreateBr(next);
    return landing;
}

} // namespace clotho::ir::backend
