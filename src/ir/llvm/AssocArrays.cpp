
#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

// Wildcard and string keys hold no handle; empty when the key cannot contain one.
std::vector<uint32_t> Backend::assoc_key_shape(Ref assoc_type) {
    assert(std::get<Type>(mod_.pool.get(assoc_type)).kind == Type::Kind::Assoc &&
           "only an associative array has a key");
    std::vector<uint32_t> out;
    const AssocKeyInfo info = assoc_key_info(assoc_type);
    if (info.wildcard || info.is_string) {
        return out;
    }
    size_t last_skip = ~size_t{ 0 };
    if (!key_shape(info.key_ty, out, last_skip)) {
        out.clear();
    }
    return out;
}

// `nkeyshape != 0` is the single source of truth for whether a key can hold a handle.
bool Backend::assoc_key_is_class_handle(Ref assoc_type) {
    assert(std::get<Type>(mod_.pool.get(assoc_type)).kind == Type::Kind::Assoc &&
           "only an associative array has a key");
    return !assoc_key_shape(assoc_type).empty();
}

Backend::AssocKeyInfo Backend::assoc_key_info(Ref assoc_type) {
    const Type&  at = std::get<Type>(mod_.pool.get(assoc_type));
    AssocKeyInfo info;
    info.wildcard = at.right != 0;
    if (info.wildcard) {
        // Big-endian 64-bit unsigned so numerically equal indices of any width collide.
        info.W = 64;
        return info;
    }
    const Ref key_ty = static_cast<Ref>(at.fields_id);
    info.key_ty      = key_ty;
    if (types::is_string(mod_.pool, key_ty)) {
        info.is_string = true;
        return info;
    }
    const Type& kt = std::get<Type>(mod_.pool.get(key_ty));
    if (is_agg_abi(key_ty) || kt.kind == Type::Kind::Queue || kt.kind == Type::Kind::DynArray ||
        kt.kind == Type::Kind::Assoc) {
        info.is_agg = true;
        return info;
    }
    const uint32_t w = mod_.pool.layout(key_ty).width;
    info.W           = w == 0 ? 1 : w;
    info.is_signed   = at.elem_signed;
    return info;
}

uint32_t Backend::agg_key_bytes(Ref type) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t n = 0;
        for (const Field& f : mod_.pool.struct_fields(t.fields_id)) {
            n += agg_key_bytes(f.type);
        }
        return n;
    }
    if (t.kind == Type::Kind::UnpackedArray) {
        return array_dim(t) * agg_key_bytes(t.element);
    }
    const uint32_t w = mod_.pool.layout(type).width;
    return ((w == 0 ? 1 : w) + 7) / 8;
}

// Handles serialize as their gc identity number, never their address.
llvm::Value* Backend::key_leaf_word(llvm::Value* mustval, Ref type) {
    if (!types::is_object_handle(mod_.pool, type)) {
        return mustval;
    }
    return b_.CreateCall(RUNTIME_FN(rt_gc_identity), { b_.CreateIntToPtr(cast(mustval, 64, false), raw_ptr_ty()) });
}

llvm::Value* Backend::key_leaf_value(llvm::Value* word, Ref type) {
    if (!types::is_object_handle(mod_.pool, type)) {
        return word;
    }
    return b_.CreatePtrToInt(b_.CreateCall(RUNTIME_FN(rt_gc_identity_object), { cast(word, 64, false) }), b_.getInt64Ty());
}

// The bytes of `v` in reverse order. A byte swap takes whole byte pairs, so an odd number of
// bytes is swapped with a zero byte on top, which the shift drops.
llvm::Value* Backend::reverse_bytes(llvm::Value* v) {
    const uint32_t bits  = v->getType()->getIntegerBitWidth();
    const uint32_t pairs = (bits + 15) / 16 * 16;
    assert(bits % 8 == 0 && "only whole bytes have an order");
    if (bits == 8) {
        return v;
    }
    llvm::Value* swapped = b_.CreateUnaryIntrinsic(llvm::Intrinsic::bswap, cast(v, pairs, false));
    return cast(b_.CreateLShr(swapped, pairs - bits), bits, false);
}

// Big-endian with the sign bit flipped for signed keys so byte order matches numeric order.
std::pair<llvm::Value*, llvm::Value*> Backend::normalize_integral_key(llvm::Value* mustval, const AssocKeyInfo& info) {
    const uint32_t nbytes  = (info.W + 7) / 8;
    auto*          scratch = entry_alloca(llvm::ArrayType::get(b_.getInt8Ty(), nbytes), "assoc.key");
    llvm::Value*   val     = cast(info.wildcard ? mustval : key_leaf_word(mustval, info.key_ty), info.W, false);
    if (info.is_signed) {
        val = b_.CreateXor(val, llvm::ConstantInt::get(int_ty(info.W), llvm::APInt::getSignedMinValue(info.W)));
    }
    b_.CreateAlignedStore(reverse_bytes(cast(val, 8 * nbytes, false)), scratch, llvm::Align(1));
    return { scratch, b_.getInt32(nbytes) };
}

// `callee` with an index among its arguments. A call that encodes one can use a copy of the
// encoder made for its key type.
llvm::CallInst* Backend::key_call(const AssocKey& key, llvm::FunctionCallee callee, llvm::ArrayRef<llvm::Value*> args) {
    return key.raw ? engine_call(callee, args) : b_.CreateCall(callee, args);
}

Backend::AssocKey Backend::raw_key(const Guarded& key_lv, Ref key_type) {
    const Guarded lv       = key_lv.is_assoc ? assoc_elem_lvalue(key_lv, /*for_write=*/false) : key_lv;
    const bool    fallible = types::has_four_state_leaf(mod_.pool, key_type);
    if (is_handle_type(key_type)) {
        return {
            .ptr = lv_handle_ptr(lv, HandleUse::Read), .desc = key_table(key_type), .raw = true, .fallible = fallible
        };
    }
    // A plain array variable is stored flat, its slots without a z word if no element can be z.
    llvm::StructType* slot = nullptr;
    if (!lv.is_agg && !needs_agg_storage(key_type) && !is_string_type(key_type)) {
        slot = image_elem_slot(lv, key_type);
    }
    return { .ptr      = agg_read_ptr(lv, key_type),
             .desc     = key_table(key_type, /*is_signed=*/false, slot),
             .raw      = true,
             .fallible = fallible };
}

llvm::Value* Backend::raw_key_valid(const AssocKey& key) {
    assert(key.raw && "the validity of key bytes is known where they are made");
    return b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_assoc_key_valid), { key.ptr, key.desc }), zero(32));
}

// LRM 7.8.4. Null when 2-state.
llvm::Value* Backend::integral_key_valid(Plane pl, bool four) {
    if (!four) {
        return nullptr;
    }
    llvm::Value* ux = any_unknown(pl, four);
    // A literal x/z key folds `any_unknown()` to constant true.
    if (auto* c = llvm::dyn_cast<llvm::ConstantInt>(ux)) {
        return c->isZero() ? nullptr : b_.getInt1(false); // statically good / statically invalid
    }
    return b_.CreateNot(ux);
}

Backend::AssocKey Backend::normalize_assoc_key_value(Index key, Ref assoc_type) {
    const AssocKeyInfo info = assoc_key_info(assoc_type);
    if (info.is_string) {
        llvm::Value* sh = str_of(key);
        return { b_.CreateCall(RUNTIME_FN(rt_string_data), { sh }),
                 cast(b_.CreateCall(RUNTIME_FN(rt_string_len), { sh }), 32, false),
                 nullptr };
    }
    if (info.is_agg) {
        return raw_key(lvalue_of(key), info.key_ty);
    }
    const Plane pl    = value_of(key);
    const bool  four  = type_of(key).four_state;
    auto [kptr, klen] = normalize_integral_key(must_of(pl, four), info);
    return { kptr, klen, integral_key_valid(pl, four) };
}

Backend::AssocKey Backend::normalize_assoc_key_lvalue(const Guarded& key_lv, Ref assoc_type) {
    const AssocKeyInfo info = assoc_key_info(assoc_type);
    if (info.is_string) {
        llvm::Value* sh = lv_string_ptr(key_lv, StringUse::Read);
        return { b_.CreateCall(RUNTIME_FN(rt_string_data), { sh }),
                 cast(b_.CreateCall(RUNTIME_FN(rt_string_len), { sh }), 32, false),
                 nullptr };
    }
    assert(!info.is_agg && "a struct or container key has no bytes here");
    const Plane pl    = load_guarded(key_lv);
    auto [kptr, klen] = normalize_integral_key(must_of(pl, key_lv.four_state), info);
    return { kptr, klen, integral_key_valid(pl, key_lv.four_state) };
}

void Backend::denormalize_assoc_key(llvm::Value*  kptr,
                                    llvm::Value*  klen,
                                    Ref           assoc_type,
                                    const Guarded& key_lv,
                                    Index         at) {
    const AssocKeyInfo info = assoc_key_info(assoc_type);
    if (info.is_string) {
        b_.CreateCall(RUNTIME_FN(rt_string_assign_bytes),
                      { lv_string_ptr(key_lv, StringUse::Write),
                        kptr,
                        cast(klen, 64, false),
                        alloc_site_global(loc_text(at), "string") });
        return;
    }
    assert(!info.is_agg && "the runtime writes a struct or container key back");
    llvm::Value* bytes = b_.CreateAlignedLoad(int_ty((info.W + 7) / 8 * 8), kptr, llvm::Align(1));
    llvm::Value* val   = cast(reverse_bytes(bytes), info.W, false);
    if (info.is_signed) {
        val = b_.CreateXor(val, llvm::ConstantInt::get(int_ty(info.W), llvm::APInt::getSignedMinValue(info.W)));
    }
    const LValue v    = key_lv.unguarded();
    llvm::Value* word = cast(val, v.store_width, info.is_signed);
    lower_store(v, known_plane(info.wildcard ? word : key_leaf_value(word, info.key_ty), v.four_state));
}

Guarded Backend::assoc_elem_lvalue(const Guarded& lv, bool for_write) {
    const SourceText at{ .where = "<unknown>" };
    const bool create = for_write && !lv.assoc_erase;
    const bool erase  = for_write && lv.assoc_erase;
    // LRM Table 6-7. The value of an absent entry is an event, which no constant stands for.
    const bool makes_default =
      !create && !erase && lv.assoc_elem_type != Ref::Invalid && types::has_ctor_leaf(mod_.pool, lv.assoc_elem_type);
    AssocKey key;
    if (!lv.assoc_default) {
        key = normalize_assoc_key_value(lv.assoc_key_arg, lv.assoc_key_type);
        // The runtime finds out itself whether a raw key is valid, and the null slot it returns
        // for an invalid one says so, except where a null slot is replaced below.
        if (key.raw && key.fallible && (makes_default || sanitizer_on(config_.sanitizers, Sanitizer::Bounds))) {
            key.valid = raw_key_valid(key);
        }
        emit_assoc_key_bounds_check(key.valid, lv, for_write);
    }
    // LRM 7.9.11. Write barrier for handle keys fires on write resolution (put_ptr).
    if (create && lv.assoc_put_handle) {
        emit_gc_container_barrier(lv);
    }
    // LRM 9.4.3. Notify before the store (no suspend between notify and store).
    if (create) {
        notify_container_mutation(lv);
    }
    const auto slot_ptr = [&]() -> llvm::Value* {
        if (lv.assoc_default) {
            return b_.CreateCall(RUNTIME_FN(rt_assoc_default_ptr),
                                 { lv.assoc_handle, lv.assoc_ops,
                                   alloc_site_global(at, "associative array") });
        }
        if (create) {
            llvm::Constant* const site = alloc_site_global(at, "associative array");
            if (key.raw) {
                return engine_call(RUNTIME_FN(rt_assoc_put_raw),
                                   { lv.assoc_handle, lv.assoc_ops, key.ptr, key.desc, site });
            }
            if (key.valid == nullptr) {
                return b_.CreateCall(RUNTIME_FN(rt_assoc_put_ptr),
                                     { lv.assoc_handle, lv.assoc_ops, key.ptr, key.desc, site });
            }
            // LRM 7.8.6. Skip put_ptr on invalid (x/z) keys so no entry is created.
            auto* fn    = b_.GetInsertBlock()->getParent();
            auto* putbb = llvm::BasicBlock::Create(ctx_, "assoc.key.ok", fn);
            auto* cont  = llvm::BasicBlock::Create(ctx_, "assoc.key.cont", fn);
            auto* from  = b_.GetInsertBlock();
            b_.CreateCondBr(key.valid, putbb, cont);
            b_.SetInsertPoint(putbb);
            llvm::Value* p =
              b_.CreateCall(RUNTIME_FN(rt_assoc_put_ptr), { lv.assoc_handle, lv.assoc_ops, key.ptr, key.desc, site });
            auto* putend = b_.GetInsertBlock();
            b_.CreateBr(cont);
            b_.SetInsertPoint(cont);
            auto* phi = b_.CreatePHI(raw_ptr_ty(), 2);
            phi->addIncoming(llvm::Constant::getNullValue(raw_ptr_ty()), from);
            phi->addIncoming(p, putend);
            return phi;
        }
        llvm::Value* got = key_call(key,
                                    key.raw ? RUNTIME_FN(rt_assoc_get_raw) : RUNTIME_FN(rt_assoc_get_ptr),
                                    { lv.assoc_handle, key.ptr, key.desc });
        if (makes_default) {
            // LRM 15.5.5.3, 7.9.11. Absent-key event reads share one lazily created event per array.
            auto* fn    = b_.GetInsertBlock()->getParent();
            auto* miss  = llvm::BasicBlock::Create(ctx_, "assoc.absent", fn);
            auto* cont  = llvm::BasicBlock::Create(ctx_, "assoc.found", fn);
            auto* from = b_.GetInsertBlock();
            b_.CreateCondBr(b_.CreateICmpEQ(got, llvm::Constant::getNullValue(raw_ptr_ty())),
                            miss, cont);
            b_.SetInsertPoint(miss);
            llvm::Value* def = b_.CreateCall(RUNTIME_FN(rt_assoc_default_ptr),
                                             { lv.assoc_handle, lv.assoc_ops,
                                               alloc_site_global(at, "associative array") });
            auto* missend = b_.GetInsertBlock();
            b_.CreateBr(cont);
            b_.SetInsertPoint(cont);
            auto* phi = b_.CreatePHI(raw_ptr_ty(), 2);
            phi->addIncoming(got, from);
            phi->addIncoming(def, missend);
            return phi;
        }
        return got;
    };
    const bool checked = !lv.assoc_default && (!create || (key.raw && key.fallible));
    // LRM Table 7-1.
    llvm::Value* slot    = slot_ptr();
    llvm::Value* nonnull = checked
                             ? b_.CreateICmpNE(slot, llvm::Constant::getNullValue(raw_ptr_ty()))
                             : nullptr;
    // LRM 9.4.3. Only an entry that is there can change. An element a delete can apply to
    // takes no array default, so its slot is null exactly when the entry is absent.
    if (erase) {
        auto* fn    = b_.GetInsertBlock()->getParent();
        auto* found = llvm::BasicBlock::Create(ctx_, "assoc.erase.found", fn);
        auto* cont  = llvm::BasicBlock::Create(ctx_, "assoc.erase.cont", fn);
        b_.CreateCondBr(key.valid != nullptr ? b_.CreateAnd(key.valid, nonnull) : nonnull, found, cont);
        b_.SetInsertPoint(found);
        notify_container_mutation(lv);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
    if (lv.is_agg) {
        Guarded el   = lv.rooted_at(slot);
        el.is_assoc  = false;
        el.is_signal = false;
        el.require(b_, key.valid);
        el.require(b_, nonnull);
        return el;
    }
    LValue el;
    el.base        = slot;
    el.epoch_chain = lv.epoch_chain;
    carry_gc_place(el, lv);
    const auto resolved = [&](const LValue& v) {
        Guarded g(v);
        g.require(b_, key.valid);
        g.require(b_, nonnull);
        return g;
    };
    if (lv.assoc_val_string || lv.assoc_val_handle) {
        el.is_string = lv.assoc_val_string;
        el.is_handle = lv.assoc_val_handle;
        el.slot_ty   = lv.slot_ty;
        el.handle_type = lv.handle_type;
        return resolved(el);
    }
    el.slot_ty     = lv.slot_ty;
    el.has_z       = lv.has_z;
    el.four_state  = lv.four_state;
    el.array_ty    = llvm::ArrayType::get(lv.slot_ty, 0);
    el.elem_idx    = b_.getInt32(0);
    el.store_width = lv.store_width;
    // Preserve accumulated bit_off/width/mask when resolving a deferred place.
    el.bit_off          = lv.bit_off;
    el.width            = lv.width;
    el.range_mask       = lv.range_mask;
    el.range_mask_outer = lv.range_mask_outer;
    el.dyn_sel          = lv.dyn_sel;
    el.dyn_fast         = lv.dyn_fast;
    el.sel_off          = lv.sel_off;
    el.sel_width        = lv.sel_width;
    el.nest_valid       = lv.nest_valid;
    el.wide_dyn         = lv.wide_dyn;
    el.sel_base         = lv.sel_base;
    el.sel_cwidth       = lv.sel_cwidth;
    el.sel_unknown      = lv.sel_unknown;
    return resolved(el);
}

void Backend::lower_assoc_num(Index i) {
    const auto&  p   = ir_->payload(i).op_type;
    llvm::Value* n   = b_.CreateCall(RUNTIME_FN(rt_assoc_num), { lv_handle_ptr(lvalue_of(p.op), HandleUse::Read) });
    set_value(i, two_val(cast(n, 32, false)));
}

// LRM 7.9.1.
void Backend::lower_assoc_exists(Index i) {
    const auto&  p      = ir_->payload(i).op_extra;
    const auto   aa     = ir_->extra_data<AssocArg>(p.extra);
    llvm::Value* handle = lv_handle_ptr(lvalue_of(p.op), HandleUse::Read);
    const auto   key    = normalize_assoc_key_value(aa.arg, aa.assoc_type);
    llvm::Value* r      = key_call(
      key, key.raw ? RUNTIME_FN(rt_assoc_exists_raw) : RUNTIME_FN(rt_assoc_exists), { handle, key.ptr, key.desc });
    if (key.valid != nullptr) {
        r = b_.CreateSelect(key.valid, r, zero(32));
    }
    set_value(i, two_val(cast(r, 32, false)));
}

// LRM 7.9.2.
void Backend::lower_assoc_delete_key(Index i) {
    const auto&    p    = ir_->payload(i).op_extra;
    const auto     aa   = ir_->extra_data<AssocArg>(p.extra);
    const Guarded& recv = lvalue_of(p.op);
    // A deferred receiver notifies as it resolves, if its entry is there. A direct one
    // notifies below.
    const bool    deferred = recv.is_assoc;
    const Guarded map      = deferred ? assoc_elem_lvalue(recv, /*for_write=*/true) : recv;
    const auto    key      = normalize_assoc_key_value(aa.arg, aa.assoc_type);
    const auto    call     = [&] {
        key_call(key,
                 key.raw ? RUNTIME_FN(rt_assoc_delete_raw) : RUNTIME_FN(rt_assoc_delete_key),
                 { lv_handle_ptr(map, deferred ? HandleUse::Place : HandleUse::Mutate),
                   elem_ops_global(aa.assoc_type),
                   key.ptr,
                   key.desc });
    };
    if (key.valid == nullptr) {
        call();
        return;
    }
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* dobb = llvm::BasicBlock::Create(ctx_, "assoc.del.do", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "assoc.del.cont", fn);
    b_.CreateCondBr(key.valid, dobb, cont);
    b_.SetInsertPoint(dobb);
    call();
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

// LRM 7.9.2, 7.9.11. Keeps the pattern default.
void Backend::lower_assoc_delete_all(Index i) {
    const auto& p = ir_->payload(i).op_type;
    b_.CreateCall(RUNTIME_FN(rt_assoc_delete_all),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate), elem_ops_global(p.type) });
}

void Backend::lower_assoc_reset(Index i) {
    const auto& p = ir_->payload(i).op_type;
    emit_handle_delete(lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate), p.type);
}

void Backend::lower_assoc_copy(Index i) {
    const auto& p  = ir_->payload(i).op_extra;
    const auto  aa = ir_->extra_data<AssocArg>(p.extra);
    emit_gc_container_barrier(lvalue_of(p.op));
    b_.CreateCall(RUNTIME_FN(rt_assoc_assign),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                    lv_handle_ptr(lvalue_of(aa.arg), HandleUse::Read),
                    elem_ops_global(aa.assoc_type),
                    alloc_site_global(loc_text(i), "associative array") });
}

// LRM 7.9.3, 7.9.4.
void Backend::lower_assoc_traverse(Index i, Inst::Tag tag) {
    const auto&  p      = ir_->payload(i).op_extra;
    const auto   aa     = ir_->extra_data<AssocArg>(p.extra);
    llvm::Value* handle = lv_handle_ptr(lvalue_of(p.op), HandleUse::Read);
    const Guarded& key_lv = lvalue_of(aa.arg);
    assert(key_lv.valid() == nullptr && !key_lv.is_assoc && key_lv.chg == nullptr && key_lv.ref_wake_fn == nullptr &&
           "a traversal's key operand is a compiler cell");
    // LRM 7.9.6, 7.9.7, 7.8.4, 7.8.6. An invalid probe returns 0 and leaves the argument unchanged.
    const bool probes        = tag == Inst::Tag::AssocNext || tag == Inst::Tag::AssocPrev;
    const auto check_invalid = [&](llvm::Value* valid) {
        if (valid == nullptr || !sanitizer_on(config_.sanitizers, Sanitizer::Bounds)) {
            return;
        }
        const Guarded arr = lvalue_of(p.op);
        emit_bounds_report(
          BoundsCheck{
            .inrange = valid,
            .index   = b_.getInt64(0),
            .unknown = b_.getInt1(true),
            .extent  = b_.getInt64(0),
            .site    = bounds_site_global(loc_text(i), loc_text(i), bounds_name(arr), BoundsWhat::AssocKey, 0, 0),
          },
          /*is_write=*/false);
    };
    const AssocKeyInfo info = assoc_key_info(aa.assoc_type);
    if (info.is_agg) {
        const AssocKey key = raw_key(key_lv, info.key_ty);
        if (probes && key.fallible && sanitizer_on(config_.sanitizers, Sanitizer::Bounds)) {
            check_invalid(raw_key_valid(key));
        }
        // The call writes the key it finds, whose handles the collector has to learn of. A
        // barrier for a key that is then not found costs the collector a look, no more.
        uint64_t key_bytes = sizeof(void*);
        if (queries_.reaches_class_handle(info.key_ty)) {
            key_bytes = std::max<uint64_t>(2 * sizeof(void*),
                                           env_->llmod.getDataLayout().getTypeAllocSize(agg_storage_ty(info.key_ty)));
        }
        emit_gc_barrier_for(key_lv, key_bytes);
        const uint32_t step   = tag == Inst::Tag::AssocFirst  ? rt_assoc_step_first
                                : tag == Inst::Tag::AssocLast ? rt_assoc_step_last
                                : tag == Inst::Tag::AssocNext ? rt_assoc_step_next
                                                              : rt_assoc_step_prev;
        llvm::Value*   status = engine_call(
          RUNTIME_FN(rt_assoc_step_raw),
          { handle, key.ptr, key.desc, b_.getInt32(step), alloc_site_global(loc_text(i), "associative array key") });
        set_value(i, two_val(cast(status, 32, false)));
        return;
    }
    auto*        outptr = entry_alloca(raw_ptr_ty(), "assoc.kp");
    auto*        outlen = entry_alloca(b_.getInt32Ty(), "assoc.kl");
    llvm::Value* status = nullptr;
    if (!probes) {
        status = b_.CreateCall(tag == Inst::Tag::AssocLast ? RUNTIME_FN(rt_assoc_last) : RUNTIME_FN(rt_assoc_first),
                               { handle, outptr, outlen });
    } else {
        const AssocKey cur = normalize_assoc_key_lvalue(key_lv, aa.assoc_type);
        status = b_.CreateCall(tag == Inst::Tag::AssocPrev ? RUNTIME_FN(rt_assoc_prev) : RUNTIME_FN(rt_assoc_next),
                               { handle, cur.ptr, cur.desc, outptr, outlen });
        check_invalid(cur.valid);
        if (cur.valid != nullptr) {
            status = b_.CreateSelect(cur.valid, status, zero(32));
        }
    }
    auto* got  = b_.CreateICmpNE(status, zero(32));
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* dobb = llvm::BasicBlock::Create(ctx_, "assoc.trav.do", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "assoc.trav.cont", fn);
    b_.CreateCondBr(got, dobb, cont);
    b_.SetInsertPoint(dobb);
    // Emit the write barrier inside the found block because keys can be class handles.
    emit_gc_barrier_for(key_lv, sizeof(void*));
    denormalize_assoc_key(b_.CreateLoad(raw_ptr_ty(), outptr),
                          b_.CreateLoad(b_.getInt32Ty(), outlen), aa.assoc_type, key_lv, i);
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
    set_value(i, two_val(cast(status, 32, false)));
}

Plane Backend::emit_assoc_eq_loop(const Guarded& lhs, const Guarded& rhs, Ref type, AggEqMode mode) {
    const Type&    t  = std::get<Type>(mod_.pool.get(type));
    const Ref      et = t.element;
    llvm::Value*   ha = lv_handle_ptr(lhs, HandleUse::Read);
    llvm::Value*   hb = lv_handle_ptr(rhs, HandleUse::Read);
    llvm::Value*   size_eq = b_.CreateICmpEQ(b_.CreateCall(RUNTIME_FN(rt_assoc_num), { ha }), b_.CreateCall(RUNTIME_FN(rt_assoc_num), { hb }));

    auto* i1   = b_.getInt1Ty();
    auto* must = entry_alloca(i1, "aeq.must");
    auto* may  = entry_alloca(i1, "aeq.may");
    b_.CreateStore(size_eq, must);
    b_.CreateStore(size_eq, may);
    auto* kpa  = entry_alloca(raw_ptr_ty(), "aeq.kpa");
    auto* kla  = entry_alloca(b_.getInt32Ty(), "aeq.kla");
    auto* kpb  = entry_alloca(raw_ptr_ty(), "aeq.kpb");
    auto* klb  = entry_alloca(b_.getInt32Ty(), "aeq.klb");
    auto* have = entry_alloca(i1, "aeq.have");

    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* start = llvm::BasicBlock::Create(ctx_, "aeq.start", fn);
    auto* head  = llvm::BasicBlock::Create(ctx_, "aeq.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "aeq.body", fn);
    auto* vals  = llvm::BasicBlock::Create(ctx_, "aeq.vals", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "aeq.done", fn);
    b_.CreateCondBr(size_eq, start, done);

    b_.SetInsertPoint(start);
    llvm::Value* got_a = b_.CreateCall(RUNTIME_FN(rt_assoc_first), { ha, kpa, kla });
    llvm::Value* got_b = b_.CreateCall(RUNTIME_FN(rt_assoc_first), { hb, kpb, klb });
    b_.CreateStore(b_.CreateAnd(b_.CreateTrunc(got_a, i1), b_.CreateTrunc(got_b, i1)), have);
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    b_.CreateCondBr(b_.CreateLoad(i1, have), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* pa = b_.CreateLoad(raw_ptr_ty(), kpa);
    llvm::Value* la = b_.CreateLoad(b_.getInt32Ty(), kla);
    llvm::Value* pb = b_.CreateLoad(raw_ptr_ty(), kpb);
    llvm::Value* lb = b_.CreateLoad(b_.getInt32Ty(), klb);
    llvm::Value* same_key = b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_key_span_eq), { pa, la, pb, lb }), b_.getInt32(0));
    auto* clear = llvm::BasicBlock::Create(ctx_, "aeq.clear", fn);
    b_.CreateCondBr(same_key, vals, clear);
    b_.SetInsertPoint(clear);
    b_.CreateStore(b_.getInt1(false), must);
    b_.CreateStore(b_.getInt1(false), may);
    b_.CreateBr(done);

    b_.SetInsertPoint(vals);
    const DynElem ve = dynarr_elem(type);
    const auto elem_lv = [&](llvm::Value* h, llvm::Value* kp, llvm::Value* kl) {
        llvm::Value* slot = b_.CreateCall(RUNTIME_FN(rt_assoc_get_ptr), { h, kp, kl });
        LValue       lv   = tmp_elem_lvalue(slot, ve, b_.getInt64(0));
        lv.is_string      = ve.is_string;
        return Guarded(lv);
    };
    const Plane e_eq = lower_agg_eq(elem_lv(ha, pa, la), elem_lv(hb, pb, lb), et, mode);
    const Plane acc  = lower_logical(Inst::Tag::Land, bit_plane(b_.CreateLoad(i1, must), b_.CreateLoad(i1, may)), true,
                                     e_eq, agg_eq_four(et, mode));
    b_.CreateStore(b_.CreateTrunc(must_of(acc, true), i1), must);
    b_.CreateStore(b_.CreateTrunc(may_of(acc, true), i1), may);
    llvm::Value* na = b_.CreateCall(RUNTIME_FN(rt_assoc_next), { ha, pa, la, kpa, kla });
    llvm::Value* nb = b_.CreateCall(RUNTIME_FN(rt_assoc_next), { hb, pb, lb, kpb, klb });
    b_.CreateStore(b_.CreateAnd(b_.CreateTrunc(na, i1), b_.CreateTrunc(nb, i1)), have);
    b_.CreateBr(head);

    b_.SetInsertPoint(done);
    return bit_plane(b_.CreateLoad(i1, must), b_.CreateLoad(i1, may));
}

} // namespace clotho::ir::backend
