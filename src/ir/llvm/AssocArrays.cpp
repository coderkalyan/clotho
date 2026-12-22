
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

bool Backend::key_type_is_variable(Ref type) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    switch (t.kind) {
        case Type::Kind::String:
        case Type::Kind::Queue:
        case Type::Kind::DynArray:
        case Type::Kind::Assoc:
            return true;
        case Type::Kind::Struct:
            if (t.is_packed) {
                return false;
            }
            for (const Field& f : mod_.pool.struct_fields(t.fields_id)) {
                if (key_type_is_variable(f.type)) {
                    return true;
                }
            }
            return false;
        case Type::Kind::UnpackedArray:
            return key_type_is_variable(t.element);
        default:
            return false;
    }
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
    if (is_string_type(key_ty)) {
        info.is_string = true;
        return info;
    }
    const Type& kt = std::get<Type>(mod_.pool.get(key_ty));
    if (is_agg_abi(key_ty) || kt.kind == Type::Kind::Queue || kt.kind == Type::Kind::DynArray ||
        kt.kind == Type::Kind::Assoc) {
        info.is_agg      = true;
        info.is_variable = key_type_is_variable(key_ty);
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

uint32_t Backend::assoc_key_bytes(const AssocKeyInfo& info) {
    return info.is_agg ? agg_key_bytes(info.key_ty) : (info.W + 7) / 8;
}

// Big-endian with the sign bit flipped for signed keys so byte order matches numeric order.
void Backend::emit_key_bytes(llvm::Value*     mustval,
                             uint32_t         W,
                             bool             is_signed,
                             llvm::Value*     scratch,
                             llvm::ArrayType* arr_ty,
                             uint32_t         off) {
    llvm::Value* val = cast(mustval, W, false);
    if (is_signed) {
        val = b_.CreateXor(val, llvm::ConstantInt::get(int_ty(W), llvm::APInt::getSignedMinValue(W)));
    }
    const uint32_t nbytes = (W + 7) / 8;
    llvm::Value*   wide   = cast(val, nbytes * 8, false);
    for (uint32_t k = 0; k < nbytes; ++k) {
        const uint32_t shift = 8 * (nbytes - 1 - k);
        llvm::Value*   src =
          shift == 0 ? wide : b_.CreateLShr(wide, llvm::ConstantInt::get(int_ty(nbytes * 8), shift));
        b_.CreateStore(b_.CreateTrunc(src, b_.getInt8Ty()),
                       b_.CreateConstInBoundsGEP2_32(arr_ty, scratch, 0, off + k));
    }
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

std::pair<llvm::Value*, llvm::Value*> Backend::normalize_integral_key(llvm::Value* mustval, const AssocKeyInfo& info) {
    const uint32_t nbytes  = (info.W + 7) / 8;
    auto*          arr_ty  = llvm::ArrayType::get(b_.getInt8Ty(), nbytes);
    auto*          scratch = entry_alloca(arr_ty, "assoc.key");
    llvm::Value* word = info.wildcard ? mustval : key_leaf_word(mustval, info.key_ty);
    emit_key_bytes(word, info.W, info.is_signed, scratch, arr_ty, 0);
    return { scratch, b_.getInt32(nbytes) };
}

// LRM 7.8.5. Never memcpy raw storage (ABI padding holes are uninitialized).
uint32_t Backend::emit_agg_key_bytes(Ref              type,
                                     const Guarded&   lv,
                                     llvm::Value*     scratch,
                                     llvm::ArrayType* arr_ty,
                                     uint32_t         off,
                                     llvm::Value*&    any_x,
                                     bool             is_signed) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t f = 0;
        for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
            off = emit_agg_key_bytes(fld.type, agg_member(lv, type, f), scratch, arr_ty, off, any_x, fld.is_signed);
            ++f;
        }
        return off;
    }
    if (t.kind == Type::Kind::UnpackedArray) {
        const uint32_t n = array_dim(t);
        for (uint32_t k = 0; k < n; ++k) {
            off = emit_agg_key_bytes(t.element, agg_elem(lv, type, k), scratch, arr_ty, off, any_x, t.elem_signed);
        }
        return off;
    }
    Guarded leaf = lv;
    if (leaf.is_agg) {
        fill_agg_leaf(leaf, type);
        leaf.agg_leaf = true;
    }
    const Plane  pl  = load_guarded(leaf);
    llvm::Value* ux  = any_unknown(pl, leaf.four_state);
    any_x            = any_x == nullptr ? ux : b_.CreateOr(any_x, ux);
    const uint32_t w = mod_.pool.layout(type).width;
    const uint32_t W = w == 0 ? 1 : w;
    emit_key_bytes(key_leaf_word(must_of(pl, leaf.four_state), type), W, is_signed, scratch, arr_ty, off);
    return off + (W + 7) / 8;
}

Backend::AssocKeySpan Backend::normalize_agg_key(const Guarded& key_lv, const AssocKeyInfo& info) {
    const uint32_t nbytes  = agg_key_bytes(info.key_ty);
    auto*          arr_ty  = llvm::ArrayType::get(b_.getInt8Ty(), nbytes);
    auto*          scratch = entry_alloca(arr_ty, "assoc.key");
    llvm::Value*   any_x   = nullptr;
    emit_agg_key_bytes(info.key_ty, key_lv, scratch, arr_ty, 0, any_x, info.is_signed);
    llvm::Value* valid = any_x == nullptr ? nullptr : b_.CreateNot(any_x);
    if (valid != nullptr && llvm::isa<llvm::Constant>(valid)) {
        valid = nullptr; // every leaf 2-state: statically valid
    }
    return { scratch, b_.getInt32(nbytes), valid };
}

// String leaves are u32-BE length-prefixed; bare top-level string keys stay unprefixed.
// `any_x_slot` is memory-backed so loop-nested writes dominate code after the loop.
void Backend::emit_variable_agg_key_bytes(Ref type, const Guarded& lv, llvm::Value* any_x_slot, bool is_signed) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t f = 0;
        for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
            emit_variable_agg_key_bytes(fld.type, agg_member(lv, type, f), any_x_slot, fld.is_signed);
            ++f;
        }
        return;
    }
    if (t.kind == Type::Kind::UnpackedArray) {
        const uint32_t n = array_dim(t);
        for (uint32_t k = 0; k < n; ++k) {
            emit_variable_agg_key_bytes(t.element, agg_elem(lv, type, k), any_x_slot, t.elem_signed);
        }
        return;
    }
    if (t.kind == Type::Kind::String) {
        llvm::Value* sh  = lv_string_ptr(lv, StringUse::Read);
        llvm::Value* dat = b_.CreateCall(RUNTIME_FN(rt_string_data), { sh });
        llvm::Value* len = cast(b_.CreateCall(RUNTIME_FN(rt_string_len), { sh }), 32, false);
        auto*        lty = llvm::ArrayType::get(b_.getInt8Ty(), 4);
        auto*        lsc = entry_alloca(lty, "assoc.vkey.slen");
        emit_key_bytes(len, 32, false, lsc, lty, 0);
        b_.CreateCall(RUNTIME_FN(rt_keybuf_append), { lsc, b_.getInt32(4) });
        b_.CreateCall(RUNTIME_FN(rt_keybuf_append), { dat, len });
        return;
    }
    if (t.kind == Type::Kind::Queue || t.kind == Type::Kind::DynArray) {
        // LRM 11.4.5, 7.10. u32-BE count followed by elements in logical order.
        llvm::Value*    handle    = lv_handle_ptr(lv, HandleUse::Read);
        const auto [len, data]    = container_len_base(handle, type);
        const DynElem   e         = dynarr_elem(type);
        llvm::Value*    count32   = cast(len, 32, false);
        auto*           cty       = llvm::ArrayType::get(b_.getInt8Ty(), 4);
        auto*           csc       = entry_alloca(cty, "assoc.vkey.qcount");
        emit_key_bytes(count32, 32, false, csc, cty, 0);
        b_.CreateCall(RUNTIME_FN(rt_keybuf_append), { csc, b_.getInt32(4) });
        auto* idx_a = entry_alloca(b_.getInt64Ty(), "assoc.vkey.qidx");
        b_.CreateStore(b_.getInt64(0), idx_a);
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* head = llvm::BasicBlock::Create(ctx_, "vkey.q.head", fn);
        auto* body = llvm::BasicBlock::Create(ctx_, "vkey.q.body", fn);
        auto* done = llvm::BasicBlock::Create(ctx_, "vkey.q.done", fn);
        b_.CreateBr(head);
        b_.SetInsertPoint(head);
        llvm::Value* i = b_.CreateLoad(b_.getInt64Ty(), idx_a);
        b_.CreateCondBr(b_.CreateICmpULT(i, len), body, done);
        b_.SetInsertPoint(body);
        LValue elem_lv = container_elem_lvalue(handle, data, type, e, i);
        emit_variable_agg_key_bytes(t.element, elem_lv, any_x_slot, t.elem_signed);
        b_.CreateStore(b_.CreateAdd(b_.CreateLoad(b_.getInt64Ty(), idx_a), b_.getInt64(1)), idx_a);
        b_.CreateBr(head);
        b_.SetInsertPoint(done);
        return;
    }
    if (t.kind == Type::Kind::Assoc) {
        // Sorted-key order; each pair is `u32 klen || key || value` (nested bare string keys need klen, LRM 6.16.8).
        llvm::Value*    handle  = lv_handle_ptr(lv, HandleUse::Read);
        llvm::Value*    count64 = b_.CreateCall(RUNTIME_FN(rt_assoc_num), { handle });
        llvm::Value*    count32 = cast(count64, 32, false);
        auto*           cty     = llvm::ArrayType::get(b_.getInt8Ty(), 4);
        auto*           csc     = entry_alloca(cty, "assoc.vkey.acount");
        emit_key_bytes(count32, 32, false, csc, cty, 0);
        b_.CreateCall(RUNTIME_FN(rt_keybuf_append), { csc, b_.getInt32(4) });

        auto* kptr_a = entry_alloca(raw_ptr_ty(), "assoc.vkey.akptr");
        auto* klen_a = entry_alloca(b_.getInt32Ty(), "assoc.vkey.aklen");
        llvm::Value* got0 = b_.CreateCall(RUNTIME_FN(rt_assoc_first), { handle, kptr_a, klen_a });
        auto*        have_a = entry_alloca(b_.getInt1Ty(), "assoc.vkey.ahave");
        b_.CreateStore(b_.CreateTrunc(got0, b_.getInt1Ty()), have_a);

        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* head = llvm::BasicBlock::Create(ctx_, "vkey.a.head", fn);
        auto* body = llvm::BasicBlock::Create(ctx_, "vkey.a.body", fn);
        auto* done = llvm::BasicBlock::Create(ctx_, "vkey.a.done", fn);
        b_.CreateBr(head);
        b_.SetInsertPoint(head);
        b_.CreateCondBr(b_.CreateLoad(b_.getInt1Ty(), have_a), body, done);
        b_.SetInsertPoint(body);
        llvm::Value* kptr = b_.CreateLoad(raw_ptr_ty(), kptr_a);
        llvm::Value* klen = b_.CreateLoad(b_.getInt32Ty(), klen_a);
        auto*        lty2 = llvm::ArrayType::get(b_.getInt8Ty(), 4);
        auto*        lsc2 = entry_alloca(lty2, "assoc.vkey.aklenpfx");
        emit_key_bytes(klen, 32, false, lsc2, lty2, 0);
        b_.CreateCall(RUNTIME_FN(rt_keybuf_append), { lsc2, b_.getInt32(4) });
        b_.CreateCall(RUNTIME_FN(rt_keybuf_append), { kptr, klen });
        llvm::Value*  vslot = b_.CreateCall(RUNTIME_FN(rt_assoc_get_ptr), { handle, kptr, klen });
        const DynElem ve    = dynarr_elem(type);
        LValue        vlv   = tmp_elem_lvalue(vslot, ve, b_.getInt64(0));
        emit_variable_agg_key_bytes(t.element, vlv, any_x_slot, /*is_signed=*/false);
        llvm::Value* got = b_.CreateCall(RUNTIME_FN(rt_assoc_next), { handle, kptr, klen, kptr_a, klen_a });
        b_.CreateStore(b_.CreateTrunc(got, b_.getInt1Ty()), have_a);
        b_.CreateBr(head);
        b_.SetInsertPoint(done);
        return;
    }
    Guarded leaf = lv;
    if (leaf.is_agg) {
        fill_agg_leaf(leaf, type);
        leaf.agg_leaf = true;
    }
    const Plane  pl = load_guarded(leaf);
    llvm::Value* ux = any_unknown(pl, leaf.four_state);
    b_.CreateStore(b_.CreateOr(b_.CreateLoad(b_.getInt1Ty(), any_x_slot), cast(ux, 1, false)), any_x_slot);
    const uint32_t w       = mod_.pool.layout(type).width;
    const uint32_t W       = w == 0 ? 1 : w;
    const uint32_t nbytes  = (W + 7) / 8;
    auto*           arr_ty = llvm::ArrayType::get(b_.getInt8Ty(), nbytes);
    auto*           scratch = entry_alloca(arr_ty, "assoc.vkey.leaf");
    emit_key_bytes(key_leaf_word(must_of(pl, leaf.four_state), type), W, is_signed, scratch, arr_ty, 0);
    b_.CreateCall(RUNTIME_FN(rt_keybuf_append), { scratch, b_.getInt32(nbytes) });
}

// Self-contained begin/build/span/end so nested resolutions cannot clobber the span.
Backend::AssocKeySpan Backend::normalize_variable_agg_key(const Guarded& key_lv, const AssocKeyInfo& info) {
    llvm::Value* mark      = b_.CreateCall(RUNTIME_FN(rt_keybuf_begin), {});
    llvm::Value* any_x_slot = entry_alloca(b_.getInt1Ty(), "assoc.vkey.anyx");
    b_.CreateStore(b_.getInt1(false), any_x_slot);
    emit_variable_agg_key_bytes(info.key_ty, key_lv, any_x_slot, info.is_signed);
    llvm::Value* ptr_slot = entry_alloca(raw_ptr_ty(), "assoc.vkey.ptr");
    llvm::Value* len_slot = entry_alloca(b_.getInt32Ty(), "assoc.vkey.len");
    b_.CreateCall(RUNTIME_FN(rt_keybuf_span), { mark, ptr_slot, len_slot });
    llvm::Value* ptr = b_.CreateLoad(raw_ptr_ty(), ptr_slot);
    llvm::Value* len = b_.CreateLoad(b_.getInt32Ty(), len_slot);
    b_.CreateCall(RUNTIME_FN(rt_keybuf_end), { mark });
    llvm::Value* valid = b_.CreateNot(b_.CreateLoad(b_.getInt1Ty(), any_x_slot));
    return { ptr, len, valid };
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

Backend::AssocKeySpan Backend::normalize_assoc_key_value(Index key, Ref assoc_type) {
    const AssocKeyInfo info = assoc_key_info(assoc_type);
    if (info.is_string) {
        llvm::Value* sh = str_of(key);
        return { b_.CreateCall(RUNTIME_FN(rt_string_data), { sh }),
                 cast(b_.CreateCall(RUNTIME_FN(rt_string_len), { sh }), 32, false),
                 nullptr };
    }
    if (info.is_agg) {
        return info.is_variable ? normalize_variable_agg_key(lvalue_of(key), info)
                                : normalize_agg_key(lvalue_of(key), info);
    }
    const Plane pl    = value_of(key);
    const bool  four  = type_of(key).four_state;
    auto [kptr, klen] = normalize_integral_key(must_of(pl, four), info);
    return { kptr, klen, integral_key_valid(pl, four) };
}

Backend::AssocKeySpan Backend::normalize_assoc_key_lvalue(const Guarded& key_lv, Ref assoc_type) {
    const AssocKeyInfo info = assoc_key_info(assoc_type);
    if (info.is_string) {
        llvm::Value* sh = lv_string_ptr(key_lv, StringUse::Read);
        return { b_.CreateCall(RUNTIME_FN(rt_string_data), { sh }),
                 cast(b_.CreateCall(RUNTIME_FN(rt_string_len), { sh }), 32, false),
                 nullptr };
    }
    if (info.is_agg) {
        return info.is_variable ? normalize_variable_agg_key(key_lv, info) : normalize_agg_key(key_lv, info);
    }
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
        llvm::Value* snap = str_chg_snapshot(key_lv);
        b_.CreateCall(RUNTIME_FN(rt_string_assign_bytes), { lv_string_ptr(key_lv, StringUse::Write), kptr,
                                               cast(klen, 64, false),
                                               alloc_site_global(loc_text(at), "string") });
        str_chg_after(key_lv, snap);
        return;
    }
    if (info.is_agg) {
        if (info.is_variable) {
            llvm::Value* off = b_.getInt32(0);
            denormalize_variable_agg_key(info.key_ty, key_lv, kptr, off, at, info.is_signed);
        } else {
            uint32_t off = 0;
            denormalize_agg_key(info.key_ty, key_lv, kptr, off, info.is_signed);
        }
        return;
    }
    key_lv.when_valid(b_, [&](const LValue& v) {
        llvm::Value* word = denormalize_key_word(kptr, 0, info.W, info.is_signed, v.store_width);
        lower_store(v, known_plane(info.wildcard ? word : key_leaf_value(word, info.key_ty), v.four_state));
    });
}

llvm::Value* Backend::denormalize_key_word(llvm::Value* kptr,
                                           uint32_t     off,
                                           uint32_t     W,
                                           bool         is_signed,
                                           uint32_t     store_width) {
    const uint32_t nbytes = (W + 7) / 8;
    llvm::Value*   wide   = zero(nbytes * 8);
    for (uint32_t k = 0; k < nbytes; ++k) {
        llvm::Value* byte =
          b_.CreateLoad(b_.getInt8Ty(), b_.CreateInBoundsGEP(b_.getInt8Ty(), kptr, b_.getInt32(off + k)));
        llvm::Value* contrib =
          b_.CreateShl(cast(byte, nbytes * 8, false),
                       llvm::ConstantInt::get(int_ty(nbytes * 8), 8 * (nbytes - 1 - k)));
        wide = b_.CreateOr(wide, contrib);
    }
    llvm::Value* val = cast(wide, W, false);
    if (is_signed) {
        val = b_.CreateXor(val, llvm::ConstantInt::get(int_ty(W), llvm::APInt::getSignedMinValue(W)));
    }
    return cast(val, store_width, is_signed);
}

void Backend::denormalize_agg_key(Ref type, const Guarded& lv, llvm::Value* kptr, uint32_t& off, bool is_signed) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t f = 0;
        for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
            denormalize_agg_key(fld.type, agg_member(lv, type, f), kptr, off, fld.is_signed);
            ++f;
        }
        return;
    }
    if (t.kind == Type::Kind::UnpackedArray) {
        const uint32_t n = array_dim(t);
        for (uint32_t k = 0; k < n; ++k) {
            denormalize_agg_key(t.element, agg_elem(lv, type, k), kptr, off, t.elem_signed);
        }
        return;
    }
    Guarded leaf = lv;
    if (leaf.is_agg) {
        fill_agg_leaf(leaf, type);
        leaf.agg_leaf = true;
    }
    const uint32_t w = mod_.pool.layout(type).width;
    const uint32_t W = w == 0 ? 1 : w;
    leaf.when_valid(b_, [&](const LValue& v) {
        llvm::Value* word = denormalize_key_word(kptr, off, W, is_signed, v.store_width);
        lower_store(v, known_plane(key_leaf_value(word, type), v.four_state));
    });
    off += (W + 7) / 8;
}

void Backend::denormalize_variable_agg_key(Ref            type,
                                           const Guarded& lv,
                                           llvm::Value*   kbase,
                                           llvm::Value*&  off,
                                           Index          at,
                                           bool           is_signed) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t f = 0;
        for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
            denormalize_variable_agg_key(fld.type, agg_member(lv, type, f), kbase, off, at, fld.is_signed);
            ++f;
        }
        return;
    }
    if (t.kind == Type::Kind::UnpackedArray) {
        const uint32_t n = array_dim(t);
        for (uint32_t k = 0; k < n; ++k) {
            denormalize_variable_agg_key(t.element, agg_elem(lv, type, k), kbase, off, at, t.elem_signed);
        }
        return;
    }
    llvm::Value* leafptr = b_.CreateInBoundsGEP(b_.getInt8Ty(), kbase, off);
    if (t.kind == Type::Kind::String) {
        llvm::Value* len32  = denormalize_key_word(leafptr, 0, 32, false, 32);
        llvm::Value* datptr = b_.CreateInBoundsGEP(b_.getInt8Ty(), leafptr, b_.getInt32(4));
        Guarded      leaf   = lv;
        if (leaf.is_agg) {
            fill_agg_leaf(leaf, type);
            leaf.agg_leaf = true;
        }
        llvm::Value* snap = str_chg_snapshot(leaf);
        b_.CreateCall(RUNTIME_FN(rt_string_assign_bytes), { lv_string_ptr(leaf, StringUse::Write), datptr,
                                               cast(len32, 64, false),
                                               alloc_site_global(loc_text(at), "string") });
        str_chg_after(leaf, snap);
        off = b_.CreateAdd(off, b_.CreateAdd(b_.getInt32(4), len32));
        return;
    }
    if (t.kind == Type::Kind::Queue || t.kind == Type::Kind::DynArray) {
        // Decodes into a linear scratch dynarray handle before moving or copying to the destination.
        llvm::Value*    n64 = cast(denormalize_key_word(leafptr, 0, 32, false, 32), 64, false);
        llvm::Constant* ops = elem_ops_global(type);
        const DynElem   e   = dynarr_elem(type);
        auto* tmp = entry_alloca(dynarr_slot_ty(), "assoc.vkey.qtmp");
        b_.CreateStore(llvm::Constant::getNullValue(dynarr_slot_ty()), tmp);
        b_.CreateCall(RUNTIME_FN(rt_dynarr_new),
                     { tmp, ops, n64, alloc_site_global(loc_text(at), "assoc key traversal") });
        llvm::Value* tdata = b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(dynarr_slot_ty(), tmp, 0));

        auto* eoff_a = entry_alloca(b_.getInt32Ty(), "assoc.vkey.qeoff");
        b_.CreateStore(b_.CreateAdd(off, b_.getInt32(4)), eoff_a);
        auto* idx_a = entry_alloca(b_.getInt64Ty(), "assoc.vkey.qidx");
        b_.CreateStore(b_.getInt64(0), idx_a);

        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* head = llvm::BasicBlock::Create(ctx_, "vkeyd.q.head", fn);
        auto* body = llvm::BasicBlock::Create(ctx_, "vkeyd.q.body", fn);
        auto* done = llvm::BasicBlock::Create(ctx_, "vkeyd.q.done", fn);
        b_.CreateBr(head);
        b_.SetInsertPoint(head);
        llvm::Value* i = b_.CreateLoad(b_.getInt64Ty(), idx_a);
        b_.CreateCondBr(b_.CreateICmpULT(i, n64), body, done);
        b_.SetInsertPoint(body);
        llvm::Value* eoff     = b_.CreateLoad(b_.getInt32Ty(), eoff_a);
        LValue       elem_lv  = tmp_elem_lvalue(tdata, e, i);
        denormalize_variable_agg_key(t.element, elem_lv, kbase, eoff, at, t.elem_signed);
        b_.CreateStore(eoff, eoff_a);
        b_.CreateStore(b_.CreateAdd(b_.CreateLoad(b_.getInt64Ty(), idx_a), b_.getInt64(1)), idx_a);
        b_.CreateBr(head);
        b_.SetInsertPoint(done);

        llvm::Value* dst = lv_handle_ptr(lv, HandleUse::Mutate);
        if (t.kind == Type::Kind::DynArray) {
            b_.CreateCall(RUNTIME_FN(rt_dynarr_move), { dst, tmp, ops });
        } else {
            b_.CreateCall(RUNTIME_FN(rt_queue_assign_dynarr),
                         { dst, tmp, ops, b_.getInt64(t.left),
                           alloc_site_global(loc_text(at), "assoc key traversal") });
            b_.CreateCall(RUNTIME_FN(rt_dynarr_delete), { tmp, ops });
        }
        off = b_.CreateLoad(b_.getInt32Ty(), eoff_a);
        return;
    }
    if (t.kind == Type::Kind::Assoc) {
        llvm::Value*    count32 = denormalize_key_word(leafptr, 0, 32, false, 32);
        llvm::Value*    count64 = cast(count32, 64, false);
        llvm::Constant* ops     = elem_ops_global(type); // the nested map's VALUE ops
        llvm::Value*    dst     = lv_handle_ptr(lv, HandleUse::Mutate);
        b_.CreateCall(RUNTIME_FN(rt_assoc_reset), { dst, ops }); // drop stale entries + default first

        auto* eoff_a = entry_alloca(b_.getInt32Ty(), "assoc.vkey.aeoff");
        b_.CreateStore(b_.CreateAdd(off, b_.getInt32(4)), eoff_a);
        auto* idx_a = entry_alloca(b_.getInt64Ty(), "assoc.vkey.aidx");
        b_.CreateStore(b_.getInt64(0), idx_a);

        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* head = llvm::BasicBlock::Create(ctx_, "vkeyd.a.head", fn);
        auto* body = llvm::BasicBlock::Create(ctx_, "vkeyd.a.body", fn);
        auto* done = llvm::BasicBlock::Create(ctx_, "vkeyd.a.done", fn);
        b_.CreateBr(head);
        b_.SetInsertPoint(head);
        llvm::Value* i = b_.CreateLoad(b_.getInt64Ty(), idx_a);
        b_.CreateCondBr(b_.CreateICmpULT(i, count64), body, done);
        b_.SetInsertPoint(body);
        llvm::Value* eoff      = b_.CreateLoad(b_.getInt32Ty(), eoff_a);
        llvm::Value* klenptr   = b_.CreateInBoundsGEP(b_.getInt8Ty(), kbase, eoff);
        llvm::Value* klen      = denormalize_key_word(klenptr, 0, 32, false, 32);
        llvm::Value* kbytesptr = b_.CreateInBoundsGEP(b_.getInt8Ty(), klenptr, b_.getInt32(4));
        llvm::Value* slot      = b_.CreateCall(RUNTIME_FN(rt_assoc_put_ptr),
                                               { dst, ops, kbytesptr, klen,
                                                 alloc_site_global(loc_text(at), "assoc key traversal") });
        llvm::Value*  voff = b_.CreateAdd(b_.CreateAdd(eoff, b_.getInt32(4)), klen);
        const DynElem ve   = dynarr_elem(type);
        LValue        vlv  = tmp_elem_lvalue(slot, ve, b_.getInt64(0));
        denormalize_variable_agg_key(t.element, vlv, kbase, voff, at, /*is_signed=*/false);
        b_.CreateStore(voff, eoff_a);
        b_.CreateStore(b_.CreateAdd(b_.CreateLoad(b_.getInt64Ty(), idx_a), b_.getInt64(1)), idx_a);
        b_.CreateBr(head);
        b_.SetInsertPoint(done);
        off = b_.CreateLoad(b_.getInt32Ty(), eoff_a);
        return;
    }
    Guarded leaf = lv;
    if (leaf.is_agg) {
        fill_agg_leaf(leaf, type);
        leaf.agg_leaf = true;
    }
    const uint32_t w = mod_.pool.layout(type).width;
    const uint32_t W = w == 0 ? 1 : w;
    leaf.when_valid(b_, [&](const LValue& v) {
        llvm::Value* word = denormalize_key_word(leafptr, 0, W, is_signed, v.store_width);
        lower_store(v, known_plane(key_leaf_value(word, type), v.four_state));
    });
    off = b_.CreateAdd(off, b_.getInt32((W + 7) / 8));
}

Guarded Backend::assoc_elem_lvalue(const Guarded& lv, bool for_write) {
    const SourceText at{ .where = "<unknown>" };
    const bool       create = for_write && !lv.assoc_erase;
    const bool       erase  = for_write && lv.assoc_erase;
    // Re-normalize the key on every resolution because intervening expressions can overwrite rt_keybuf_*.
    llvm::Value* kptr   = nullptr;
    llvm::Value* klen   = nullptr;
    llvm::Value* kvalid = nullptr;
    if (!lv.assoc_default) {
        const AssocKeySpan span = normalize_assoc_key_value(lv.assoc_key_arg, lv.assoc_key_type);
        kptr                    = span.ptr;
        klen                    = span.len;
        kvalid                  = span.valid;
        emit_assoc_key_bounds_check(kvalid, lv, for_write);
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
            if (kvalid == nullptr) {
                return b_.CreateCall(RUNTIME_FN(rt_assoc_put_ptr),
                                     { lv.assoc_handle, lv.assoc_ops, kptr, klen,
                                       alloc_site_global(at, "associative array") });
            }
            // LRM 7.8.6. Skip put_ptr on invalid (x/z) keys so no entry is created.
            auto* fn    = b_.GetInsertBlock()->getParent();
            auto* putbb = llvm::BasicBlock::Create(ctx_, "assoc.key.ok", fn);
            auto* cont  = llvm::BasicBlock::Create(ctx_, "assoc.key.cont", fn);
            auto* from  = b_.GetInsertBlock();
            b_.CreateCondBr(kvalid, putbb, cont);
            b_.SetInsertPoint(putbb);
            llvm::Value* p = b_.CreateCall(RUNTIME_FN(rt_assoc_put_ptr),
                                          { lv.assoc_handle, lv.assoc_ops, kptr, klen,
                                            alloc_site_global(at, "associative array") });
            auto* putend = b_.GetInsertBlock();
            b_.CreateBr(cont);
            b_.SetInsertPoint(cont);
            auto* phi = b_.CreatePHI(raw_ptr_ty(), 2);
            phi->addIncoming(llvm::Constant::getNullValue(raw_ptr_ty()), from);
            phi->addIncoming(p, putend);
            return phi;
        }
        if (!erase && lv.assoc_elem_type != Ref::Invalid && types::has_ctor_leaf(mod_.pool, lv.assoc_elem_type)) {
            // LRM 15.5.5.3, 7.9.11. Absent-key event reads share one lazily created event per array.
            auto* fn    = b_.GetInsertBlock()->getParent();
            auto* miss  = llvm::BasicBlock::Create(ctx_, "assoc.absent", fn);
            auto* cont  = llvm::BasicBlock::Create(ctx_, "assoc.found", fn);
            llvm::Value* got = b_.CreateCall(RUNTIME_FN(rt_assoc_get_ptr), { lv.assoc_handle, kptr, klen });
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
        return b_.CreateCall(RUNTIME_FN(rt_assoc_get_ptr), { lv.assoc_handle, kptr, klen });
    };
    const bool checked = !lv.assoc_default && !create;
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
        b_.CreateCondBr(kvalid != nullptr ? b_.CreateAnd(kvalid, nonnull) : nonnull, found, cont);
        b_.SetInsertPoint(found);
        notify_container_mutation(lv);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
    if (lv.is_agg) {
        Guarded el   = lv.rooted_at(slot);
        el.is_assoc  = false;
        el.is_signal = false;
        el.require(b_, kvalid);
        el.require(b_, nonnull);
        return el;
    }
    LValue el;
    el.base        = slot;
    el.epoch_chain = lv.epoch_chain;
    carry_gc_place(el, lv);
    const auto resolved = [&](const LValue& v) {
        Guarded g(v);
        g.require(b_, kvalid);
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
    const auto& p  = ir_->payload(i).op_extra;
    const auto  aa = ir_->extra_data<AssocArg>(p.extra);
    // The handle resolves before the key is built: resolving a nested map encodes the outer
    // key into the rt_keybuf_* scratch a variable-length span points into.
    llvm::Value* handle = lv_handle_ptr(lvalue_of(p.op), HandleUse::Read);
    const auto   span   = normalize_assoc_key_value(aa.arg, aa.assoc_type);
    llvm::Value* r      = b_.CreateCall(RUNTIME_FN(rt_assoc_exists), { handle, span.ptr, span.len });
    if (span.valid != nullptr) {
        r = b_.CreateSelect(span.valid, r, zero(32));
    }
    set_value(i, two_val(cast(r, 32, false)));
}

// LRM 7.9.2.
void Backend::lower_assoc_delete_key(Index i) {
    const auto&    p    = ir_->payload(i).op_extra;
    const auto     aa   = ir_->extra_data<AssocArg>(p.extra);
    const Guarded& recv = lvalue_of(p.op);
    // A deferred receiver resolves before the key is built, as in lower_assoc_exists. A
    // direct one notifies below, only for a key that is valid.
    const bool    deferred = recv.is_assoc;
    const Guarded map      = deferred ? assoc_elem_lvalue(recv, /*for_write=*/true) : recv;
    const auto    span     = normalize_assoc_key_value(aa.arg, aa.assoc_type);
    const auto    call     = [&] {
        b_.CreateCall(RUNTIME_FN(rt_assoc_delete_key),
                      { lv_handle_ptr(map, deferred ? HandleUse::Place : HandleUse::Mutate),
                        elem_ops_global(aa.assoc_type),
                        span.ptr,
                        span.len });
    };
    if (span.valid == nullptr) {
        call();
        return;
    }
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* dobb = llvm::BasicBlock::Create(ctx_, "assoc.del.do", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "assoc.del.cont", fn);
    b_.CreateCondBr(span.valid, dobb, cont);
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
    llvm::Value*   handle = lv_handle_ptr(lvalue_of(p.op), HandleUse::Read);
    const Guarded& key_lv = lvalue_of(aa.arg);
    auto*        outptr = entry_alloca(raw_ptr_ty(), "assoc.kp");
    auto*        outlen = entry_alloca(b_.getInt32Ty(), "assoc.kl");
    llvm::Value* status = nullptr;
    if (tag == Inst::Tag::AssocFirst || tag == Inst::Tag::AssocLast) {
        status = b_.CreateCall(tag == Inst::Tag::AssocLast ? RUNTIME_FN(rt_assoc_last) : RUNTIME_FN(rt_assoc_first),
                               { handle, outptr, outlen });
    } else {
        // LRM 7.9.6, 7.9.7, 7.8.4, 7.8.6. Invalid probe returns 0 and leaves the argument unchanged.
        const auto cur = normalize_assoc_key_lvalue(key_lv, aa.assoc_type);
        status = b_.CreateCall(tag == Inst::Tag::AssocPrev ? RUNTIME_FN(rt_assoc_prev) : RUNTIME_FN(rt_assoc_next),
                               { handle, cur.ptr, cur.len, outptr, outlen });
        if (cur.valid != nullptr) {
            if (sanitizer_on(config_.sanitizers, Sanitizer::Bounds)) {
                const Guarded arr = lvalue_of(p.op);
                emit_bounds_report(BoundsCheck{
                                     .inrange = cur.valid,
                                     .index   = b_.getInt64(0),
                                     .unknown = b_.getInt1(true),
                                     .extent  = b_.getInt64(0),
                                     .site    = bounds_site_global(loc_text(i), loc_text(i), bounds_name(arr),
                                                                   BoundsWhat::AssocKey, 0, 0),
                                   },
                                   /*is_write=*/false);
            }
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
    uint64_t key_bytes = sizeof(void*);
    {
        const Type& at = std::get<Type>(mod_.pool.get(aa.assoc_type));
        if (at.right == 0) {
            const Ref key_type = static_cast<Ref>(at.fields_id);
            if ((is_handle_type(key_type) || is_agg_abi(key_type)) && queries_.reaches_class_handle(key_type)) {
                key_bytes =
                  std::max<uint64_t>(2 * sizeof(void*),
                                     env_->llmod.getDataLayout().getTypeAllocSize(
                                       is_handle_type(key_type) ? handle_slot_ty(key_type) : agg_storage_ty(key_type)));
            }
        }
    }
    emit_gc_barrier_for(key_lv, key_bytes);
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
