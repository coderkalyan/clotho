// The place an lvalue names. A select instruction emits nothing: the instructions are the path,
// and `place` walks it to an address for the operation that uses the lvalue, when it uses it.

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// The index values of the path are evaluated where the selects are, once. The address is not
// kept past the operation that asks for it: code that runs in between can move a container's
// elements, and only the operation knows whether an absent entry is to be allocated.
Guarded BodyEmitter::place(Index i, Access access) {
    return walk_place(i, access, { i, b_.getTrue() });
}

Guarded BodyEmitter::place_for_load(Index i, llvm::SmallVectorImpl<QueueAppend>& appends) {
    return walk_place(i, Access::Create, { i, b_.getTrue(), &appends });
}

void BodyEmitter::undo_appends(llvm::ArrayRef<QueueAppend> appends, llvm::Value* stored) {
    // The inner queue of a nested append lies in the outer element, so it goes first.
    for (const QueueAppend& a : llvm::reverse(appends)) {
        auto* const fn   = b_.GetInsertBlock()->getParent();
        auto* const undo = llvm::BasicBlock::Create(ctx_, "queue.append.undo", fn);
        auto* const cont = llvm::BasicBlock::Create(ctx_, "queue.append.kept", fn);
        b_.CreateCondBr(b_.CreateAnd(a.grew, b_.CreateNot(stored)), undo, cont);
        b_.SetInsertPoint(undo);
        llvm::Value* const len = load_sequence(a.handle, a.type).len;
        engine_call(RUNTIME_FN(rt_queue_delete_idx),
                    { a.handle, design_.elem_ops_global(a.type), b_.CreateSub(len, b_.getInt64(1)) });
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

Guarded BodyEmitter::method_place(Index i, llvm::Value* writes) {
    return walk_place(i, Access::Create, { i, writes });
}

Guarded BodyEmitter::walk_place(Index i, Access access, const PlaceUse& use) {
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
            return packed_place(walk_place(p.binary.l, access, use), i, p.binary.r, 1, BoundsWhat::Bit);
        case Inst::Tag::DynPartSelect: {
            whole();
            const auto dps = ir_->extra_data<DynPartSelect>(p.op_extra.extra);
            return packed_place(walk_place(p.op_extra.op, access, use), i, dps.offset, dps.width, BoundsWhat::Part);
        }
        case Inst::Tag::PartSelect:
            whole();
            return const_part_place(walk_place(p.op_extra.op, access, use),
                                    ir_->extra_data<PartSelect>(p.op_extra.extra));
        case Inst::Tag::ElemSelect: {
            const auto es   = ir_->extra_data<ElemSelect>(p.op_extra.extra);
            Guarded    base = walk_place(p.op_extra.op, access, use);
            return std::get<Type>(mod_.pool.get(base.type)).kind == Type::Kind::UnpackedArray
                     ? fixed_elem_place(std::move(base), i, es)
                     : container_elem_place(base, i, es, access, use);
        }
        case Inst::Tag::ArrSlice:
            return slice_place(walk_place(p.op_extra.op, access, use), ir_->extra_data<ArrSlice>(p.op_extra.extra));
        case Inst::Tag::MemberSelect: {
            const auto ms = ir_->extra_data<MemberSelect>(p.op_extra.extra);
            return design_.agg_member(walk_place(p.op_extra.op, access, use), ms.field_index);
        }
        case Inst::Tag::AssocSelect: {
            const auto aa = ir_->extra_data<AssocArg>(p.op_extra.extra);
            return entry_place(walk_place(p.op_extra.op, access, use), aa.arg, access);
        }
        case Inst::Tag::AssocDefault:
            return entry_place(walk_place(p.op_type.op, access, use), std::nullopt, access);
        default:
            return path_root(i);
    }
}

// The storage a path starts from, which stays where it is.
const Guarded& BodyEmitter::path_root(Index i) const {
    i = variable_root(*ir_, i);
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
        check_attempt(FaultKind::Select, [&] { return sv->fully; });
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

// A new element's fixed arrays have their ranges, its queues are empty, so that only index 0
// writes them, and its dynamic arrays and strings are empty for good; an associative array
// takes any valid key (LRM 7.4.5, 7.8.6, 7.10.1, 11.5.1).
llvm::Value* BodyEmitter::path_in_new_element(Index top, Index at) {
    llvm::Value* inside = b_.getTrue();
    const auto   need   = [&](llvm::Value* cond) { inside = b_.CreateAnd(inside, cond); };
    for (Index i = top; i != at;) {
        const Inst::Payload& p = ir_->payload(i);
        switch (ir_->tag(i)) {
            case Inst::Tag::ElemSelect: {
                const auto  es   = ir_->extra_data<ElemSelect>(p.op_extra.extra);
                const Type& type = std::get<Type>(mod_.pool.get(es.array_type));
                const Plane idx  = value_of(es.index);
                if (type.kind == Type::Kind::UnpackedArray) {
                    need(fixed_elem_pos(idx, type_of(es.index), type.left, type.right).in_range);
                } else if (type.kind == Type::Kind::Queue) {
                    need(elem_index_below(idx, type_of(es.index), b_.getInt64(0)).at_end);
                } else {
                    need(b_.getFalse());
                }
                need(b_.CreateNot(any_unknown(es.index)));
                i = p.op_extra.op;
                continue;
            }
            case Inst::Tag::BitSelect:
            case Inst::Tag::DynPartSelect: {
                const bool bit = ir_->tag(i) == Inst::Tag::BitSelect;
                const auto dps =
                  bit ? DynPartSelect{ p.binary.r, 1 } : ir_->extra_data<DynPartSelect>(p.op_extra.extra);
                const Index base   = bit ? p.binary.l : p.op_extra.op;
                auto* const offset = select_index(value_of(dps.offset), type_of(dps.offset));
                // Some bit of [offset, offset + width) is one of the base's.
                need(b_.CreateICmpSGT(offset, b_.getInt64(-static_cast<int64_t>(dps.width))));
                need(b_.CreateICmpSLT(offset, b_.getInt64(type_of(base).width)));
                need(b_.CreateNot(any_unknown(dps.offset)));
                i = base;
                continue;
            }
            case Inst::Tag::AssocSelect: {
                const auto aa  = ir_->extra_data<AssocArg>(p.op_extra.extra);
                AssocKey   key = normalize_assoc_key_value(aa.arg, aa.assoc_type);
                if (key.raw && key.fallible) {
                    key.valid = raw_key_valid(key);
                }
                if (key.valid != nullptr) {
                    need(key.valid);
                }
                i = p.op_extra.op;
                continue;
            }
            case Inst::Tag::AssocDefault:
                i = p.op_type.op;
                continue;
            case Inst::Tag::PartSelect: {
                const auto    ps    = ir_->extra_data<PartSelect>(p.op_extra.extra);
                const int64_t first = static_cast<int32_t>(ps.lsb);
                const int64_t width = static_cast<int32_t>(ps.msb) - first + 1;
                need(b_.getInt1(first + width > 0 && first < type_of(p.op_extra.op).width));
                i = p.op_extra.op;
                continue;
            }
            // Its positions are constants inside the array, and a member is always there.
            case Inst::Tag::ArrSlice:
            case Inst::Tag::MemberSelect:
                i = p.op_extra.op;
                continue;
            default:
                internal_error("internal: a select of a queue element's place of an unknown kind");
        }
    }
    return inside;
}

llvm::Value* BodyEmitter::append_past_end(const Guarded&    box,
                                          llvm::Value*      handle,
                                          Index             at,
                                          const ElemSelect& es,
                                          const PlaceUse&   use) {
    llvm::Value* const len     = load_sequence(handle, box.type).len;
    llvm::Value*       appends = b_.CreateAnd(elem_index_below(value_of(es.index), type_of(es.index), len).at_end,
                                              b_.CreateNot(any_unknown(es.index)));
    // A queue that is an element which is not there is a throwaway, which takes no element.
    if (box.valid() != nullptr) {
        appends = b_.CreateAnd(appends, box.valid());
    }
    // An operation that writes nothing in a new element never appends one.
    if (const auto* c = llvm::dyn_cast<llvm::ConstantInt>(use.writes); c != nullptr && c->isZero()) {
        return appends;
    }
    auto* const fn    = b_.GetInsertBlock()->getParent();
    auto* const from  = b_.GetInsertBlock();
    auto* const check = llvm::BasicBlock::Create(ctx_, "queue.append.check", fn);
    auto* const grow  = llvm::BasicBlock::Create(ctx_, "queue.append", fn);
    auto* const cont  = llvm::BasicBlock::Create(ctx_, "queue.append.cont", fn);
    // Appending is the rare path, weighted as an invalid select is (Guarded::when_valid).
    b_.CreateCondBr(appends, check, cont, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));
    b_.SetInsertPoint(check);
    // Only a write that writes something in the element creates it (LRM 7.4.5).
    b_.CreateCondBr(b_.CreateAnd(use.writes, path_in_new_element(use.top, at)), grow, cont);
    b_.SetInsertPoint(grow);
    llvm::Value* const took = engine_call(RUNTIME_FN(rt_queue_append_default),
                                          { handle,
                                            design_.elem_ops_global(box.type),
                                            queue_bound_of(box),
                                            alloc_site_global(loc_text(at), "queue", queue_site_name(box)) });
    emit_gc_container_barrier(box);
    auto* const        grown = b_.GetInsertBlock();
    llvm::Value* const grew  = b_.CreateICmpNE(took, b_.getInt32(0));
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
    if (use.appends != nullptr) {
        llvm::PHINode* const appended = b_.CreatePHI(b_.getInt1Ty(), 3);
        appended->addIncoming(b_.getFalse(), from);
        appended->addIncoming(b_.getFalse(), check);
        appended->addIncoming(grew, grown);
        use.appends->push_back({ handle, appended, box.type });
    }
    return appends;
}

llvm::Value* BodyEmitter::pointer_if(llvm::Value* ok, llvm::function_ref<llvm::Value*()> make, llvm::Value* otherwise) {
    if (ok == nullptr) {
        return make();
    }
    auto* const fn   = b_.GetInsertBlock()->getParent();
    auto* const then = llvm::BasicBlock::Create(ctx_, "place.do", fn);
    auto* const cont = llvm::BasicBlock::Create(ctx_, "place.cont", fn);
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
}

// An element of a dynamic array (LRM 7.5) or a queue (7.10). The buffer is addressed only
// below its length, and an x or z index is invalid like one out of range (7.4.5). A write
// to element [$+1] of a queue appends it first (7.10.1).
Guarded BodyEmitter::container_elem_place(const Guarded&    box,
                                          Index             at,
                                          const ElemSelect& es,
                                          Access            access,
                                          const PlaceUse&   use) {
    const DynElem e = design_.dynarr_elem(box.type);
    // A write to an element is a change of the container (LRM 9.4.3).
    const bool         queue  = is_queue_type(box.type);
    // Passing an element by `ref` appends and changes nothing (docs/LRM_NOTES.md, note 226), and
    // a write through the reference wakes what waits by itself.
    const bool         writes = access != Access::Read && access != Access::Probe && access != Access::Reference;
    llvm::Value* const handle = lv_handle_ptr(box, writes ? HandleUse::Mutate : HandleUse::Read);
    const std::optional<llvm::Value*> appends =
      queue && access == Access::Create ? std::optional(append_past_end(box, handle, at, es, use)) : std::nullopt;
    const SequenceFields seq = load_sequence(handle, box.type);

    const ElemBelow    ei      = elem_index_below(value_of(es.index), type_of(es.index), seq.len);
    llvm::Value* const unknown = any_unknown(es.index);
    llvm::Value*       inrange = b_.CreateAnd(ei.below, b_.CreateNot(unknown));
    llvm::Value*       pos     = sequence_slot(seq, ei.idx64);
    llvm::Value*       data    = seq.data;
    // A write would append element [$+1], so a probe of it is valid, and what is selected
    // below it is read from what the new element would hold.
    if (queue && access == Access::Probe) {
        llvm::Value* const next = b_.CreateAnd(ei.at_end, b_.CreateNot(unknown));
        inrange                 = b_.CreateOr(inrange, next);
        if (e.is_agg || e.is_handle) {
            data = pointer_if(
              next,
              [&]() -> llvm::Value* {
                  llvm::Value* const sink = e.is_agg ? static_cast<llvm::Value*>(design_.agg_sink_global(e.elem_type))
                                                     : design_.handle_sink_global(e.elem_type);
                  reset_value(e.elem_type, sink);
                  return sink;
              },
              data);
            pos = b_.CreateSelect(next, b_.getInt64(0), pos);
        }
    }

    LValue el;
    if (e.is_agg || e.is_handle) {
        el = dyn_agg_elem_lvalue(box, e, data, pos);
    } else {
        el.type          = e.elem_type;
        el.base          = b_.CreateInBoundsGEP(e.slot_ty, data, cast(pos, 32, false));
        el.slot_ty       = e.slot_ty;
        el.is_signal     = box.is_signal;
        el.sig           = box.sig;
        el.watch         = box.watch;
        el.vif_ctx       = box.vif_ctx;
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
    // Finding the element for writing told the container's waiters. A signal's are told by the
    // write too, which compares the value.
    el.announced = box.announced || (writes && (box.watch.chg != nullptr || box.watch.ref_wake_fn != nullptr));
    el.epoch_chain = box.epoch_chain;
    el.epoch_chain.push_back(b_.CreateStructGEP(handle_slot_ty(box.type), handle, handle_epoch_field(box.type)));
    llvm::Value* const legal = appends ? b_.CreateOr(inrange, *appends) : inrange;
    return element_select(el, box, at, es.index, inrange, unknown, seq.len, legal);
}

// The entry `key` of an associative array, or without a key the array's `'{default: v}` slot
// (LRM 7.9.11). `Create` and `Reference` allocate an absent entry (7.8.7), `Read` and `Existing` do not
// (7.8.6); an absent entry and an x or z key give a place that is not valid.
Guarded BodyEmitter::entry_place(const Guarded& map, std::optional<Index> key, Access access) {
    const bool            creates    = access == Access::Create || access == Access::Reference;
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
        if (!map.announced) {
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
    auto* const  null  = llvm::ConstantPointerNull::get(raw_ptr_ty());
    llvm::Value* slot  = nullptr;
    llvm::Value* found = nullptr;
    const bool told_now = write_wakes(map);
    if (creates) {
        // A new entry holds its key while its element is built, and that collects where
        // the element holds events: the array is recorded before the call too, so that the
        // first such collection finds what the key names.
        if (key && types::has_ctor_leaf(mod_.pool, elem) && assoc_key_is_class_handle(assoc_type)) {
            barrier();
        }
        // Before the write, with no suspension in between (LRM 9.4.3). A `ref` to an entry is
        // told of below, once it is known whether the entry was there.
        if (access != Access::Reference || (!key && told_now)) {
            notify();
        }
    }
    // Passing an entry by `ref` changes the array only if it creates the entry (LRM 7.8.7), and
    // creating one advances the array's epoch.
    llvm::Value* epoch_at = nullptr;
    llvm::Value* epoch    = nullptr;
    if (access == Access::Reference && key && told_now) {
        epoch_at = b_.CreateStructGEP(assoc_slot_ty(), handle, handle_epoch_field(assoc_type));
        epoch    = b_.CreateLoad(assoc_slot_ty()->getElementType(handle_epoch_field(assoc_type)), epoch_at);
    }
    if (!key) {
        slot = dflt();
    } else if (creates && k.raw) {
        slot = engine_call(RUNTIME_FN(rt_assoc_put_raw), { handle, ops, k.ptr, k.desc, site() });
        if (k.fallible) {
            found = b_.CreateIsNotNull(slot);
        }
    } else if (creates) {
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
            check_attempt(FaultKind::NoElement, [&]() -> llvm::Value* {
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

    if (key && creates) {
        barrier();
    }
    if (epoch_at != nullptr) {
        auto* const fn      = b_.GetInsertBlock()->getParent();
        auto* const created = llvm::BasicBlock::Create(ctx_, "entry.created", fn);
        auto* const cont    = llvm::BasicBlock::Create(ctx_, "entry.created.cont", fn);
        b_.CreateCondBr(b_.CreateICmpNE(b_.CreateLoad(epoch->getType(), epoch_at), epoch), created, cont);
        b_.SetInsertPoint(created);
        notify();
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }

    LValue el;
    el.type        = elem;
    el.base        = slot;
    // An entry found for a `ref` may have been there, and then nobody was told; a selection below
    // it that creates something must still tell them.
    el.announced    = !(access == Access::Reference && key && told_now);
    el.epoch_chain = map.epoch_chain;
    el.epoch_chain.push_back(b_.CreateStructGEP(assoc_slot_ty(), handle, handle_epoch_field(assoc_type)));
    carry_gc_place(el, map);
    // Who waits on the array, for a `ref` through which the entry changes later.
    el.watch       = map.watch;
    el.vif_ctx     = map.vif_ctx;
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
