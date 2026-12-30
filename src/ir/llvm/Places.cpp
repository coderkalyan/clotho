// The place an lvalue names. A select instruction emits nothing: the instructions are the path,
// and `place` walks it to an address for the operation that uses the lvalue, when it uses it.

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// The index values of the path are evaluated where the selects are, once. The address is not
// kept past the operation that asks for it: code that runs in between can move a container's
// elements, and only the operation knows whether an absent entry is to be allocated.
Guarded BodyEmitter::place(Index i, Access access) {
    const Inst::Payload& p = ir_->payload(i);
    // The verdict of a select from a packed value is in its mask, not in `valid()`.
    const auto whole = [this, access] {
        if (access == Access::Probe) {
            internal_error("internal: a probe of a select from a packed value");
        }
    };
    switch (ir_->tag(i)) {
        case Inst::Tag::BitSelect:
            whole();
            return packed_place(place(p.binary.l, access), i, p.binary.r, 1, BoundsWhat::Bit);
        case Inst::Tag::DynPartSelect: {
            whole();
            const auto dps = ir_->extra_data<DynPartSelect>(p.op_extra.extra);
            return packed_place(place(p.op_extra.op, access), i, dps.offset, dps.width, BoundsWhat::Part);
        }
        case Inst::Tag::PartSelect:
            whole();
            return const_part_place(place(p.op_extra.op, access), ir_->extra_data<PartSelect>(p.op_extra.extra));
        case Inst::Tag::ElemSelect: {
            const auto es   = ir_->extra_data<ElemSelect>(p.op_extra.extra);
            Guarded    base = place(p.op_extra.op, access);
            return std::get<Type>(mod_.pool.get(base.type)).kind == Type::Kind::UnpackedArray
                     ? fixed_elem_place(std::move(base), i, es)
                     : container_elem_place(base, i, es, access);
        }
        case Inst::Tag::ArrSlice:
            return slice_place(place(p.op_extra.op, access), ir_->extra_data<ArrSlice>(p.op_extra.extra));
        case Inst::Tag::MemberSelect: {
            const auto ms = ir_->extra_data<MemberSelect>(p.op_extra.extra);
            return design_.agg_member(place(p.op_extra.op, access), ms.field_index);
        }
        case Inst::Tag::AssocSelect: {
            const auto aa = ir_->extra_data<AssocArg>(p.op_extra.extra);
            return entry_place(place(p.op_extra.op, access), aa.arg, access);
        }
        case Inst::Tag::AssocDefault:
            return entry_place(place(p.op_type.op, access), std::nullopt, access);
        default:
            return path_root(i);
    }
}

// The storage a path starts from, which stays where it is.
const Guarded& BodyEmitter::path_root(Index i) const {
    while (true) {
        switch (ir_->tag(i)) {
            case Inst::Tag::BitSelect:
                i = ir_->payload(i).binary.l;
                continue;
            case Inst::Tag::PartSelect:
            case Inst::Tag::DynPartSelect:
            case Inst::Tag::ElemSelect:
            case Inst::Tag::ArrSlice:
            case Inst::Tag::MemberSelect:
            case Inst::Tag::AssocSelect:
                i = ir_->payload(i).op_extra.op;
                continue;
            case Inst::Tag::AssocDefault:
                i = ir_->payload(i).op_type.op;
                continue;
            default:
                break;
        }
        break;
    }
    const std::optional<Guarded>& root = member_.lvals[static_cast<uint32_t>(i)];
    if (!root.has_value()) {
        internal_error("internal: operand used as a place was lowered as a value");
    }
    return *root;
}

// `width` bits at the run-time position `offset` of a packed value (LRM 11.5.1).
Guarded BodyEmitter::packed_place(Guarded lv, Index at, Index offset, uint32_t width, BoundsWhat what) {
    if (lv.is_string) {
        // String indexing lowers to StrGetc / StrPutc in the frontend.
        internal_error("internal: string value in a packed select");
    }
    llvm::Value* const cbase        = lv.bit_off != nullptr ? lv.bit_off : b_.getInt64(0);
    const uint32_t     cwidth       = lv.width;
    llvm::Value* const off          = select_index(value_of(offset), type_of(offset));
    llvm::Value* const unknown      = any_unknown(offset);
    lv.bit_off                      = lv.bit_off != nullptr ? b_.CreateAdd(lv.bit_off, off) : off;
    lv.width                        = width;
    std::optional<SelectVerdict> sv = resolve_constant_select(lv, cbase, cwidth, unknown);
    if (!sv) {
        sv = set_select_bounds(lv, cbase, cwidth, width, unknown);
    }
    add_select_bounds_check(lv, at, offset, *sv, what, cwidth, width);
    return lv;
}

Guarded BodyEmitter::const_part_place(Guarded lv, const PartSelect& ps) {
    llvm::Value* const cbase       = lv.bit_off;
    const uint32_t     outer_width = lv.width;
    lv.bit_off                     = b_.CreateAdd(lv.bit_off, b_.getInt64(static_cast<int32_t>(ps.lsb)));
    lv.width                       = ps.msb - ps.lsb + 1;
    // LRM 11.5.1.
    std::optional<SelectVerdict> sv = resolve_constant_select(lv, cbase, outer_width, b_.getFalse());
    if (!sv) {
        const auto first = static_cast<int64_t>(static_cast<int32_t>(ps.lsb));
        if (first < 0 || first + lv.width > outer_width) {
            sv = set_select_bounds(lv, cbase, outer_width, lv.width, b_.getFalse());
        } else if (lv.masked() && lv.width != outer_width) {
            // Stacked on a bounds-checked dynamic select, a write must narrow the inherited mask.
            lv.range_mask_outer = true;
        }
    }
    // --sanitize=bounds reports no constant part-select.
    if (sv) {
        check_attempt(FaultKind::Index, [&] { return sv->fully; });
    }
    return lv;
}

// LRM 7.4.5, 11.5.1, Table 7-1. The index compares at its own width and signedness, and
// counts in the range the instruction names, not the place's: an element-wise copy between
// arrays of different ranges uses one of them for both.
Guarded BodyEmitter::fixed_elem_place(Guarded lv, Index at, const ElemSelect& es) {
    const Type&        range   = std::get<Type>(mod_.pool.get(es.array_type));
    const ElemPos      pos     = fixed_elem_pos(value_of(es.index), type_of(es.index), range.left, range.right);
    llvm::Value* const unknown = any_unknown(es.index);
    llvm::Value* const inrange = b_.CreateAnd(pos.in_range, b_.CreateNot(unknown));
    lv.require(b_, inrange);
    add_elem_bounds_check(lv,
                          at,
                          lv,
                          es.index,
                          inrange,
                          unknown,
                          nullptr,
                          static_cast<int32_t>(range.left),
                          static_cast<int32_t>(range.right));
    // The position is not clamped: the verdict above guards the load or store.
    return agg_elem(std::move(lv), pos.pos);
}

Guarded BodyEmitter::slice_place(Guarded lv, const ArrSlice& as) {
    if (lv.is_agg) {
        internal_error("internal: an unpacked-array slice of aggregate storage");
    }
    lv.select_position(b_, PathStep::Kind::Slice, b_.getInt32(as.first_pos));
    return lv;
}

// An element of a dynamic array (LRM 7.5) or a queue (7.10). The buffer is addressed only
// below its length, and an x or z index is invalid like one out of range (7.4.5).
Guarded BodyEmitter::container_elem_place(const Guarded& box, Index at, const ElemSelect& es, Access access) {
    const DynElem e = design_.dynarr_elem(box.type);
    // A write to an element is a change of the container (LRM 9.4.3).
    const bool           writes = access == Access::Create || access == Access::Existing;
    llvm::Value* const   handle = lv_handle_ptr(box, writes ? HandleUse::Mutate : HandleUse::Read);
    const SequenceFields seq    = load_sequence(handle, box.type);

    const ElemBelow    ei      = elem_index_below(value_of(es.index), type_of(es.index), seq.len);
    llvm::Value* const unknown = any_unknown(es.index);
    llvm::Value* const inrange = b_.CreateAnd(ei.below, b_.CreateNot(unknown));
    llvm::Value* const pos     = sequence_slot(seq, ei.idx64);

    LValue el;
    if (e.is_agg || e.is_handle) {
        el = dyn_agg_elem_lvalue(box, e, seq.data, pos);
    } else {
        el.type          = e.elem_type;
        el.base          = b_.CreateInBoundsGEP(e.slot_ty, seq.data, cast(pos, 32, false));
        el.slot_ty       = e.slot_ty;
        el.is_signal     = box.is_signal;
        el.sig           = box.sig;
        el.bounds_checks = box.bounds_checks;
        el.is_string     = e.is_string;
        if (!e.is_string) {
            carry_gc_place(el, box);
            el.has_z       = e.has_z;
            el.four_state  = e.four_state;
            el.store_width = e.width;
            el.bit_off     = b_.getInt64(0);
            el.width       = e.width;
        }
    }
    el.epoch_chain = box.epoch_chain;
    el.epoch_chain.push_back(b_.CreateStructGEP(handle_slot_ty(box.type), handle, handle_epoch_field(box.type)));
    return element_select(el, box, at, es.index, inrange, unknown, seq.len);
}

// The entry `key` of an associative array, or without a key the array's `'{default: v}` slot
// (LRM 7.9.11). `Create` allocates an absent entry (7.8.7), `Read` and `Existing` do not
// (7.8.6); an absent entry and an x or z key give a place that is not valid.
Guarded BodyEmitter::entry_place(const Guarded& map, std::optional<Index> key, Access access) {
    const Ref             assoc_type = map.type;
    const DynElem         e          = design_.dynarr_elem(assoc_type);
    const Ref             elem       = e.elem_type;
    llvm::Constant* const ops    = design_.elem_ops_global(assoc_type);
    llvm::Value* const    handle = lv_handle_ptr(map, HandleUse::Place);

    // LRM 15.5.5.3, 7.9.11. Reads of absent keys share one lazily created event per array: the
    // value of an absent entry is an event, which no constant stands for (Table 6-7).
    const bool makes_default = key && access == Access::Read && types::has_ctor_leaf(mod_.pool, elem);
    AssocKey   k;
    if (key) {
        k = normalize_assoc_key_value(*key, assoc_type);
        // The runtime finds out itself whether a raw key is valid, and the null slot it returns
        // for an invalid one says so, except where a null slot is replaced below.
        if (k.raw && k.fallible && (makes_default || checks_bounds() || access == Access::Probe)) {
            k.valid = raw_key_valid(k);
        }
        if (access != Access::Probe) {
            emit_assoc_key_bounds_check(k.valid, map, *key, access != Access::Read);
        }
    }

    // An enclosing entry has told the array's waiters already.
    const auto notify = [&] {
        if (!map.in_entry) {
            notify_container_mutation(map);
        }
    };
    const auto site = [&] { return alloc_site_global(SourceText{ .where = "<unknown>" }, "associative array"); };
    // A new entry or default adds the references its key and element hold. The barrier
    // follows the call that makes it, which can collect while constructing the element.
    const auto barrier = [&] {
        if ((key && assoc_key_is_class_handle(assoc_type)) || design_.queries_->reaches_class_handle(elem)) {
            emit_gc_container_barrier(map);
        }
    };
    // A read can make the default, so every access that asks for it records the array.
    const auto dflt = [&]() -> llvm::Value* {
        llvm::Value* const made =
          engine_call(RUNTIME_FN(rt_assoc_default_ptr), { handle, ops, b_.getInt32(key ? 0 : 1), site() });
        barrier();
        return made;
    };
    const auto find = [&]() -> llvm::Value* {
        return key_call(
          k, k.raw ? RUNTIME_FN(rt_assoc_get_raw) : RUNTIME_FN(rt_assoc_get_ptr), { handle, k.ptr, k.desc });
    };
    auto* const null = llvm::ConstantPointerNull::get(raw_ptr_ty());
    // `make()` where `ok` holds and `otherwise` where not; a null `ok` always holds.
    const auto pointer_if = [&](llvm::Value* ok, auto&& make, llvm::Value* otherwise) -> llvm::Value* {
        if (ok == nullptr) {
            return make();
        }
        auto* const fn   = b_.GetInsertBlock()->getParent();
        auto* const then = llvm::BasicBlock::Create(ctx_, "entry.do", fn);
        auto* const cont = llvm::BasicBlock::Create(ctx_, "entry.cont", fn);
        auto* const from = b_.GetInsertBlock();
        b_.CreateCondBr(ok, then, cont);
        b_.SetInsertPoint(then);
        llvm::Value* const made = make();
        auto* const        end  = b_.GetInsertBlock();
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
        auto* const phi = b_.CreatePHI(raw_ptr_ty(), 2);
        phi->addIncoming(otherwise, from);
        phi->addIncoming(made, end);
        return phi;
    };

    llvm::Value* slot  = nullptr;
    llvm::Value* found = nullptr;
    if (access == Access::Create) {
        // A new entry holds its key while its element is built, and that collects where
        // the element holds events: the array is recorded before the call too, so that the
        // first such collection finds what the key names.
        if (key && types::has_ctor_leaf(mod_.pool, elem) && assoc_key_is_class_handle(assoc_type)) {
            barrier();
        }
        // Before the write, with no suspension in between (LRM 9.4.3).
        notify();
    }
    if (!key) {
        slot = dflt();
    } else if (access == Access::Create && k.raw) {
        slot = engine_call(RUNTIME_FN(rt_assoc_put_raw), { handle, ops, k.ptr, k.desc, site() });
        if (k.fallible) {
            found = b_.CreateIsNotNull(slot);
        }
    } else if (access == Access::Create) {
        slot = pointer_if(
          k.valid,
          [&]() -> llvm::Value* {
              return engine_call(RUNTIME_FN(rt_assoc_put_ptr), { handle, ops, k.ptr, k.desc, site() });
          },
          null);
    } else if (access == Access::Probe) {
        // A write makes an absent entry (LRM 7.8.7), as a copy of the user's default where
        // there is one, which `find` returns, and else of the type's. Only an element that
        // later selects read from needs that stand-in.
        slot = find();
        if (e.is_agg || e.is_handle) {
            slot = pointer_if(
              b_.CreateIsNull(slot),
              [&]() -> llvm::Value* {
                  llvm::Value* const sink = e.is_agg ? static_cast<llvm::Value*>(design_.agg_sink_global(elem))
                                                     : design_.handle_sink_global(elem);
                  reset_value(elem, sink);
                  return sink;
              },
              slot);
        }
    } else {
        slot = find();
        // LRM 7.8.6, 7.9.11. The access of an entry that is not there, with no default of the
        // user's to stand for it. Events can also have the default that reads make.
        if (key) {
            check_attempt(FaultKind::Index, [&]() -> llvm::Value* {
                if (!types::has_ctor_leaf(mod_.pool, elem)) {
                    return b_.CreateIsNotNull(slot);
                }
                llvm::Value* const exists = key_call(
                  k, k.raw ? RUNTIME_FN(rt_assoc_exists_raw) : RUNTIME_FN(rt_assoc_exists), { handle, k.ptr, k.desc });
                llvm::Value* const given = b_.CreateCall(RUNTIME_FN(rt_assoc_default_given), { handle });
                return b_.CreateICmpNE(b_.CreateOr(exists, given), b_.getInt32(0));
            });
        }
        if (makes_default) {
            slot = pointer_if(b_.CreateIsNull(slot), dflt, slot);
        }
        found = b_.CreateIsNotNull(slot);
        if (access == Access::Existing) {
            // Only an entry that is there can change. An element this access applies to takes
            // no array default, so its slot is null exactly when the entry is absent.
            auto* const fn   = b_.GetInsertBlock()->getParent();
            auto* const then = llvm::BasicBlock::Create(ctx_, "entry.found", fn);
            auto* const cont = llvm::BasicBlock::Create(ctx_, "entry.found.cont", fn);
            b_.CreateCondBr(k.valid != nullptr ? b_.CreateAnd(k.valid, found) : found, then, cont);
            b_.SetInsertPoint(then);
            notify();
            b_.CreateBr(cont);
            b_.SetInsertPoint(cont);
        }
    }

    if (key && access == Access::Create) {
        barrier();
    }

    LValue el;
    el.type        = elem;
    el.base        = slot;
    el.in_entry    = true;
    el.epoch_chain = map.epoch_chain;
    el.epoch_chain.push_back(b_.CreateStructGEP(assoc_slot_ty(), handle, handle_epoch_field(assoc_type)));
    carry_gc_place(el, map);
    // Who waits on the array, for a `ref` through which the entry changes later.
    el.chg           = map.chg;
    el.chg_body      = map.chg_body;
    el.chg_body_ty   = map.chg_body_ty;
    el.mut_sig_valid = map.is_signal || map.mut_sig_valid;
    el.mut_sig       = map.is_signal ? map.sig : map.mut_sig;
    el.vif_ctx       = map.vif_ctx;
    el.ref_wake_fn   = map.ref_wake_fn;
    el.ref_wake_ctx  = map.ref_wake_ctx;
    if (e.is_agg) {
        el.is_agg  = true;
        el.root_ty = e.agg_ty;
    } else {
        el.is_string   = e.is_string;
        el.is_handle   = e.is_handle;
        el.slot_ty     = e.slot_ty;
        el.has_z       = e.has_z;
        el.four_state  = e.four_state;
        el.store_width = e.width;
        el.bit_off     = b_.getInt64(0);
        el.width       = e.width;
    }
    Guarded g(el);
    // Other accesses find no entry in the empty array that stands for one that is not there.
    // A probe looks for none, as a write makes it, so it takes the verdict of the array.
    if (access == Access::Probe) {
        g.require(b_, map.valid());
    }
    g.require(b_, k.valid);
    g.require(b_, found);
    return g;
}

} // namespace clotho::ir::backend
