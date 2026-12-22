// Aggregate storage: leaf layout, initialization, copy and constant images.

#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

// 4-state leaf carries z conservatively (no per-leaf may-z analysis under an aggregate).
llvm::StructType* Backend::agg_leaf_slot_ty(Ref type) {
    const Layout   lay  = mod_.pool.layout(type);
    const uint32_t w    = lay.width == 0 ? 1 : lay.width;
    const bool     four = lay.domain == Domain::Four;
    return slot_type(w, four, /*has_z=*/four);
}

// One StructType per list of field types, not per struct type or per use. If field types
// differ between instances of a definition, their state struct splits and a virtual interface
// handle reading the representative's layout reads the wrong instance's record.
llvm::Type* Backend::agg_storage_ty(Ref type) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        return llvm::ArrayType::get(agg_storage_ty(t.element), array_dim(t));
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        std::vector<llvm::Type*> fields;
        for (const Field& f : mod_.pool.struct_fields(t.fields_id)) {
            fields.push_back(agg_storage_ty(f.type));
        }
        const auto [it, fresh] = agg_struct_tys_.try_emplace(std::move(fields), nullptr);
        if (fresh) {
            it->second = llvm::StructType::create(ctx_, it->first, "clotho.agg");
        }
        return it->second;
    }
    if (t.kind == Type::Kind::String) {
        return str_slot_ty();
    }
    if (t.kind == Type::Kind::DynArray || t.kind == Type::Kind::Queue ||
        t.kind == Type::Kind::Assoc) {
        return handle_slot_ty(type);
    }
    return agg_leaf_slot_ty(type);
}

// LRM 8.8: power-on initialization. Caller has already zeroed the block; this writes X
// into 4-state leaves only.
void Backend::emit_class_body_init(Ref class_ref, llvm::Value* body_ptr) {
    const Type&               t       = std::get<Type>(mod_.pool.get(class_ref));
    llvm::Type*               root_ty = class_body_ty(class_ref);
    std::vector<llvm::Value*> path;
    const uint32_t            hdr = class_header_words(class_ref);
    uint32_t                  f   = 0;
    for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
        path.push_back(b_.getInt32(hdr + f++));
        emit_agg_init(fld.type, body_ptr, path, root_ty, /*object_body=*/true);
        path.pop_back();
    }
}

// One memcpy when no leaf owns heap; otherwise a per-leaf deep copy to avoid
// duplicating ownership of a string or container leaf's allocation.
void Backend::emit_agg_storage_copy(llvm::Value* dst, llvm::Value* src, Ref type) {
    if (has_heap_leaf(type)) {
        std::vector<llvm::Value*> path;
        emit_agg_deep_copy(type, dst, src, path, agg_storage_ty(type));
        return;
    }
    llvm::Type* st = agg_storage_ty(type);
    const auto  sz = env_->llmod.getDataLayout().getTypeAllocSize(st);
    const auto  al = env_->llmod.getDataLayout().getABITypeAlign(st);
    b_.CreateMemCpy(dst, al, src, al, sz);
}

void Backend::fill_agg_leaf(LValueInfo& lv, Ref leaf_type) {
    const Type& t = std::get<Type>(mod_.pool.get(leaf_type));
    if (t.kind == Type::Kind::String) {
        lv.is_string = true;
        lv.slot_ty   = str_slot_ty();
        return;
    }
    if (t.kind == Type::Kind::DynArray || t.kind == Type::Kind::Queue ||
        t.kind == Type::Kind::Assoc) {
        // A handle leaf is consumed only by the queue / dynamic-array /
        // associative-array ops (which address it via lv_handle_ptr) and by
        // ElemSelect / AssocSelect descent; a plane Load/Store on it is a
        // lowering bug and traps.
        lv.is_handle   = true;
        lv.handle_type = leaf_type;
        lv.slot_ty     = handle_slot_ty(leaf_type);
        return;
    }
    const Layout   lay  = mod_.pool.layout(leaf_type);
    const uint32_t w    = lay.width == 0 ? 1 : lay.width;
    const bool     four = lay.domain == Domain::Four;
    lv.store_width = w;
    lv.width       = w;
    lv.four_state  = four;
    lv.has_z       = four;
    lv.slot_ty     = slot_type(w, four, four);
    lv.bit_off          = b_.getInt64(0);
}

// Stops at an unpacked-array dimension: a leaf under an array has a runtime index
// and takes the deferred nonblocking path, not the block-commit shadow.
void Backend::collect_static_leaves(Ref type, std::vector<uint32_t>& path, std::vector<AggLeaf>& out) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        return;
    }
    // A handle leaf (dynamic array / queue) can never be nonblocking-staged
    // (guarded in the frontend), so it gets no shadow entry.
    if (t.kind == Type::Kind::DynArray || t.kind == Type::Kind::Queue) {
        return;
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t f = 0;
        for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
            path.push_back(f++);
            collect_static_leaves(fld.type, path, out);
            path.pop_back();
        }
        return;
    }
    AggLeaf leaf;
    leaf.path = path;
    if (t.kind == Type::Kind::String) {
        leaf.is_string = true;
        leaf.slot_ty   = str_slot_ty();
    } else {
        const Layout lay = mod_.pool.layout(type);
        leaf.width       = lay.width == 0 ? 1 : lay.width;
        leaf.four_state  = lay.domain == Domain::Four;
        leaf.has_z       = leaf.four_state;
        leaf.slot_ty     = slot_type(leaf.width, leaf.four_state, leaf.four_state);
    }
    out.push_back(leaf);
}

bool Backend::is_leaf_type(Ref type) const {
    return !types::is_aggregate(mod_.pool, type);
}

Guarded Backend::agg_member(Guarded lv, Ref struct_type, uint32_t field_index) {
    const Type& st = std::get<Type>(mod_.pool.get(struct_type));
    const Ref   mt = mod_.pool.struct_fields(st.fields_id)[field_index].type;
    // Skip the vtable header (LLVM field 0); logical field paths stay 0-based.
    const bool off_body = lv.agg_path.empty();
    lv.agg_path.push_back(b_.getInt32(field_index + class_header_words(struct_type)));
    lv.agg_field_path.push_back(field_index);
    // LRM 9.4.2: change notifiers resolved here, the one member-GEP chokepoint.
    // Descending into an aggregate property keeps the notifier: a store to any
    // member is a change of the property (LRM 9.4.2.2).
    if (off_body) {
        lv.chg = mod_.change_notify(struct_type, field_index);
        if (lv.chg != nullptr) {
            // Only a property off the body, where no select has been applied yet, so the
            // place cannot be invalid and the body pointer is the root itself.
            lv.chg_body    = lv.unguarded().base;
            lv.chg_body_ty = lv.root_ty;
        }
    }
    // Drops the GC owner when the member cannot reach a class handle.
    if ((lv.gc_owner != nullptr || lv.gc_ref_slot != nullptr || lv.gc_state_base != nullptr) &&
        !queries_.reaches_class_handle(mt)) {
        lv.gc_owner      = nullptr;
        lv.gc_ref_slot   = nullptr;
        lv.gc_ref_chain  = nullptr;
        lv.gc_state_base = nullptr;
    }
    lv.agg_leaf = is_leaf_type(mt);
    if (lv.agg_leaf) {
        fill_agg_leaf(lv, mt);
    }
    return lv;
}

Guarded Backend::agg_elem(Guarded lv, Ref array_type, uint32_t pos) {
    const Type& at = std::get<Type>(mod_.pool.get(array_type));
    if (lv.is_agg) {
        lv.agg_path.push_back(b_.getInt32(pos));
        lv.agg_leaf = is_leaf_type(at.element);
        if (lv.agg_leaf) {
            fill_agg_leaf(lv, at.element);
        }
        return lv;
    }
    const uint32_t stride = array_leaf_count(at.element);
    llvm::Value*   off    = b_.getInt32(pos * stride);
    lv.elem_idx           = lv.elem_idx != nullptr ? b_.CreateAdd(lv.elem_idx, off) : off;
    lv.bit_off            = b_.getInt64(0);
    return lv;
}

// Precondition: storage is already zeroed. Writes X into 4-state leaves only.
void Backend::emit_agg_init(Ref                        type,
                            llvm::Value*               base,
                            std::vector<llvm::Value*>& path,
                            llvm::Type*                root_ty,
                            bool                       object_body) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        const uint32_t n     = array_dim(t);
        auto*          i32   = b_.getInt32Ty();
        auto*          fn    = b_.GetInsertBlock()->getParent();
        auto*          head  = llvm::BasicBlock::Create(ctx_, "ainit.head", fn);
        auto*          body  = llvm::BasicBlock::Create(ctx_, "ainit.body", fn);
        auto*          done  = llvm::BasicBlock::Create(ctx_, "ainit.done", fn);
        auto*          entry = b_.GetInsertBlock();
        b_.CreateBr(head);
        b_.SetInsertPoint(head);
        auto* idx = b_.CreatePHI(i32, 2);
        idx->addIncoming(b_.getInt32(0), entry);
        b_.CreateCondBr(b_.CreateICmpULT(idx, b_.getInt32(n)), body, done);
        b_.SetInsertPoint(body);
        path.push_back(idx);
        emit_agg_init(t.element, base, path, root_ty, object_body);
        path.pop_back();
        idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), b_.GetInsertBlock());
        b_.CreateBr(head);
        b_.SetInsertPoint(done);
        return;
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t f = 0;
        for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
            path.push_back(b_.getInt32(f++));
            emit_agg_init(fld.type, base, path, root_ty, object_body);
            path.pop_back();
        }
        return;
    }
    std::vector<llvm::Value*> idx;
    idx.reserve(path.size() + 2);
    idx.push_back(b_.getInt32(0));
    for (llvm::Value* s : path) {
        idx.push_back(s);
    }
    if (t.kind == Type::Kind::Event) {
        // LRM Table 6-7: each event leaf binds its own new object. The barrier
        // follows the allocation because a collection can run before the store.
        llvm::Value* event = b_.CreateCall(RUNTIME_FN(rt_event_new));
        llvm::Value* where = b_.CreateInBoundsGEP(root_ty, base, idx);
        if (object_body) {
            emit_gc_barrier(base);
        }
        b_.CreateStore(event, where);
        return;
    }
    if (t.kind == Type::Kind::String) {
        return;
    }
    if (t.kind == Type::Kind::DynArray || t.kind == Type::Kind::Queue ||
        t.kind == Type::Kind::Assoc) {
        // Empty handle (null buffer, zero counts). A signal slot is already
        // zero from the state global's initializer; a frame alloca is not.
        b_.CreateStore(llvm::Constant::getNullValue(handle_slot_ty(type)),
                       b_.CreateInBoundsGEP(root_ty, base, idx));
        return;
    }
    const Layout lay  = mod_.pool.layout(type);
    const bool   four = lay.domain == Domain::Four;
    if (!four) {
        return; // 2-state / real: zeroinitializer is the power-on value.
    }
    const uint32_t w = lay.width == 0 ? 1 : lay.width;
    idx.push_back(b_.getInt32(0)); // mm field of the leaf slot
    b_.CreateStore(x_mm(w), b_.CreateInBoundsGEP(root_ty, base, idx));
}

void Backend::emit_agg_deinit(Ref type, llvm::Value* base, std::vector<llvm::Value*>& path, llvm::Type* root_ty) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        if (!has_heap_leaf(t.element)) {
            return;
        }
        const uint32_t n     = array_dim(t);
        auto*          i32   = b_.getInt32Ty();
        auto*          fn    = b_.GetInsertBlock()->getParent();
        auto*          head  = llvm::BasicBlock::Create(ctx_, "adeinit.head", fn);
        auto*          body  = llvm::BasicBlock::Create(ctx_, "adeinit.body", fn);
        auto*          done  = llvm::BasicBlock::Create(ctx_, "adeinit.done", fn);
        auto*          entry = b_.GetInsertBlock();
        b_.CreateBr(head);
        b_.SetInsertPoint(head);
        auto* idx = b_.CreatePHI(i32, 2);
        idx->addIncoming(b_.getInt32(0), entry);
        b_.CreateCondBr(b_.CreateICmpULT(idx, b_.getInt32(n)), body, done);
        b_.SetInsertPoint(body);
        path.push_back(idx);
        emit_agg_deinit(t.element, base, path, root_ty);
        path.pop_back();
        idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), b_.GetInsertBlock());
        b_.CreateBr(head);
        b_.SetInsertPoint(done);
        return;
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t f = 0;
        for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
            path.push_back(b_.getInt32(f++));
            emit_agg_deinit(fld.type, base, path, root_ty);
            path.pop_back();
        }
        return;
    }
    const bool is_str    = t.kind == Type::Kind::String;
    const bool is_handle = t.kind == Type::Kind::DynArray || t.kind == Type::Kind::Queue ||
                           t.kind == Type::Kind::Assoc;
    if (!is_str && !is_handle) {
        return;
    }
    std::vector<llvm::Value*> idx;
    idx.reserve(path.size() + 1);
    idx.push_back(b_.getInt32(0));
    for (llvm::Value* s : path) {
        idx.push_back(s);
    }
    llvm::Value* slot = b_.CreateInBoundsGEP(root_ty, base, idx);
    if (is_str) {
        b_.CreateCall(RUNTIME_FN(rt_string_deinit), { slot });
    } else {
        emit_handle_delete(slot, type);
    }
}

// Precondition: the destination's managed leaves are already constructed.
// rt_string_assign and handle assigns release what the destination held.
void Backend::emit_agg_deep_copy(Ref                        type,
                                 llvm::Value*               dst,
                                 llvm::Value*               src,
                                 std::vector<llvm::Value*>& path,
                                 llvm::Type*                root_ty) {
    const auto sub_ptr = [&](llvm::Value* base) {
        std::vector<llvm::Value*> idx;
        idx.reserve(path.size() + 1);
        idx.push_back(b_.getInt32(0));
        for (llvm::Value* s : path) {
            idx.push_back(s);
        }
        return b_.CreateInBoundsGEP(root_ty, base, idx);
    };
    if (!has_heap_leaf(type)) {
        llvm::Type* st = agg_storage_ty(type);
        const auto  sz = env_->llmod.getDataLayout().getTypeAllocSize(st);
        const auto  al = env_->llmod.getDataLayout().getABITypeAlign(st);
        b_.CreateMemCpy(sub_ptr(dst), al, sub_ptr(src), al, sz);
        return;
    }
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        const uint32_t n     = array_dim(t);
        auto*          i32   = b_.getInt32Ty();
        auto*          fn    = b_.GetInsertBlock()->getParent();
        auto*          head  = llvm::BasicBlock::Create(ctx_, "acopy.head", fn);
        auto*          body  = llvm::BasicBlock::Create(ctx_, "acopy.body", fn);
        auto*          done  = llvm::BasicBlock::Create(ctx_, "acopy.done", fn);
        auto*          entry = b_.GetInsertBlock();
        b_.CreateBr(head);
        b_.SetInsertPoint(head);
        auto* idx = b_.CreatePHI(i32, 2);
        idx->addIncoming(b_.getInt32(0), entry);
        b_.CreateCondBr(b_.CreateICmpULT(idx, b_.getInt32(n)), body, done);
        b_.SetInsertPoint(body);
        path.push_back(idx);
        emit_agg_deep_copy(t.element, dst, src, path, root_ty);
        path.pop_back();
        idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), b_.GetInsertBlock());
        b_.CreateBr(head);
        b_.SetInsertPoint(done);
        return;
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        uint32_t f = 0;
        for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
            path.push_back(b_.getInt32(f++));
            emit_agg_deep_copy(fld.type, dst, src, path, root_ty);
            path.pop_back();
        }
        return;
    }
    llvm::Value* d = sub_ptr(dst);
    llvm::Value* s = sub_ptr(src);
    if (t.kind == Type::Kind::String) {
        b_.CreateCall(RUNTIME_FN(rt_string_assign), { d, s, alloc_site_global(SourceText{ .where = "<unknown>" }, "string") });
        return;
    }
    emit_handle_assign(d, s, type);
}

// One leaf's slot constant: `mm` packs must | may << W for 4-state, or the bare value for 2-state.
llvm::Constant* Backend::const_leaf(llvm::StructType*        slot_ty,
                                    uint32_t                 width,
                                    bool                     four_state,
                                    bool                     has_z,
                                    std::span<const uint8_t> planes) {
    const uint32_t    pb  = plane_bytes(width);
    const llvm::APInt val = apint_from_bytes(planes.subspan(0, pb), width);
    const llvm::APInt xz =
      four_state ? apint_from_bytes(planes.subspan(pb, pb), width) : llvm::APInt(width, 0);

    std::vector<llvm::Constant*> fields;
    if (!four_state) {
        fields.push_back(llvm::ConstantInt::get(ctx_, val));
    } else {
        const llvm::APInt must = val & ~xz;
        const llvm::APInt may  = val | xz;
        fields.push_back(llvm::ConstantInt::get(
          ctx_, must.zext(2 * width) | (may.zext(2 * width) << width)));
    }
    if (has_z) {
        fields.push_back(llvm::ConstantInt::get(ctx_, xz & ~val));
    }
    return llvm::ConstantStruct::get(slot_ty, fields);
}

llvm::Constant* Backend::const_slot(const SignalSlot& s, std::span<const uint8_t> planes) {
    return const_leaf(s.slot_ty, s.width, s.four_state, s.has_z, planes);
}

// The storage type is passed in rather than rebuilt: agg_storage_ty mints a fresh StructType
// per call, so only the signal's own type has the right identity.
llvm::Constant* Backend::const_agg(Ref type, llvm::Type* storage, std::span<const uint8_t>& cursor) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        auto*                        at = llvm::cast<llvm::ArrayType>(storage);
        std::vector<llvm::Constant*> elems;
        elems.reserve(at->getNumElements());
        for (uint64_t k = 0; k < at->getNumElements(); ++k) {
            elems.push_back(const_agg(t.element, at->getElementType(), cursor));
        }
        return llvm::ConstantArray::get(at, elems);
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        auto*                        st = llvm::cast<llvm::StructType>(storage);
        std::vector<llvm::Constant*> fields;
        uint32_t                     f = 0;
        for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
            fields.push_back(const_agg(fld.type, st->getElementType(f++), cursor));
        }
        return llvm::ConstantStruct::get(st, fields);
    }
    const Layout   lay  = mod_.pool.layout(type);
    const uint32_t w    = lay.width == 0 ? 1 : lay.width;
    const bool     four = lay.domain == Domain::Four;
    const uint32_t used = (four ? 2u : 1u) * plane_bytes(w);
    llvm::Constant* leaf =
      const_leaf(llvm::cast<llvm::StructType>(storage), w, four, four, cursor.subspan(0, used));
    cursor = cursor.subspan(used);
    return leaf;
}

// The pool holds constant planes leaf-major; each leaf decodes into this signal's slot layout.
llvm::Constant* Backend::const_data_init(const SignalSlot& s, Ref const_data) {
    std::span<const uint8_t> img = mod_.pool.bytes(const_data);
    if (s.is_agg) {
        return const_agg(s.ir_type, s.storage_ty, img);
    }
    const uint32_t el = (s.four_state ? 2u : 1u) * plane_bytes(s.width);
    if (!s.is_array) {
        return const_slot(s, img.subspan(0, el));
    }
    std::vector<llvm::Constant*> elems;
    elems.reserve(s.elem_count);
    for (uint32_t k = 0; k < s.elem_count; ++k) {
        elems.push_back(const_slot(s, img.subspan(static_cast<size_t>(k) * el, el)));
    }
    return llvm::ConstantArray::get(llvm::cast<llvm::ArrayType>(s.storage_ty), elems);
}

llvm::Constant* Backend::slot_const(const SignalSlot& s) {
    const Ref const_data = mod_.signals()[static_cast<size_t>(&s - slots_.data())].const_data;
    if (const_data != Ref::Invalid) {
        return const_data_init(s, const_data);
    }
    if (s.is_array || s.is_agg) {
        return llvm::ConstantAggregateZero::get(s.storage_ty);
    }
    if (s.is_dynarr) {
        return llvm::ConstantAggregateZero::get(s.storage_ty);
    }
    if (s.is_queue) {
        return llvm::ConstantAggregateZero::get(s.storage_ty);
    }
    if (s.is_assoc) {
        return llvm::ConstantAggregateZero::get(s.storage_ty);
    }
    if (s.is_string) {
        return str_empty_const();
    }
    llvm::Constant* mm = s.four_state ? x_mm(s.width) : zero(s.width);
    std::vector<llvm::Constant*> fields{ mm };
    if (s.has_z) {
        fields.push_back(init_z_plane(s));
    }
    return llvm::ConstantStruct::get(s.slot_ty, fields);
}

void Backend::emit_string_slot_op(const SignalSlot& s, llvm::FunctionCallee callee) {
    llvm::Value* base = storage_ptr(s);
    if (!s.is_array) {
        b_.CreateCall(callee, { base });
        return;
    }
    auto* arr_ty = llvm::cast<llvm::ArrayType>(s.storage_ty);
    auto* i32    = b_.getInt32Ty();
    auto* fn     = b_.GetInsertBlock()->getParent();
    auto* head   = llvm::BasicBlock::Create(ctx_, "strop.head", fn);
    auto* body   = llvm::BasicBlock::Create(ctx_, "strop.body", fn);
    auto* done   = llvm::BasicBlock::Create(ctx_, "strop.done", fn);
    auto* entry  = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(i32, 2);
    idx->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(idx, b_.getInt32(s.elem_count)), body, done);

    b_.SetInsertPoint(body);
    b_.CreateCall(callee, { b_.CreateInBoundsGEP(arr_ty, base, { b_.getInt32(0), idx }) });
    idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), body);
    b_.CreateBr(head);

    b_.SetInsertPoint(done);
}

void Backend::emit_array_init(const SignalSlot& s) {
    const uint32_t w   = s.width;
    auto*          i32 = b_.getInt32Ty();
    // LRM Table 6-7: each event element binds its own new object.
    const bool     evt = std::get<Type>(mod_.pool.get(s.ir_type)).kind == Type::Kind::Event ||
                     types::has_ctor_leaf(mod_.pool, s.ir_type);
    llvm::Value*   mm  = s.four_state ? x_mm(w) : zero(w);
    auto*        arr_ty = llvm::cast<llvm::ArrayType>(s.storage_ty);
    llvm::Value* base   = storage_ptr(s);

    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* head  = llvm::BasicBlock::Create(ctx_, "ainit.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "ainit.body", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "ainit.done", fn);
    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(i32, 2);
    idx->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(idx, b_.getInt32(s.elem_count)), body, done);

    b_.SetInsertPoint(body);
    b_.CreateStore(evt ? b_.CreateCall(RUNTIME_FN(rt_event_new)) : mm,
                   b_.CreateInBoundsGEP(arr_ty, base, { b_.getInt32(0), idx, b_.getInt32(0) }));
    if (s.has_z) {
        // Undriven net: start all-z and the stores below give each driven element its mask.
        b_.CreateStore((s.init_z || !s.undriven_mask.empty()) ? ones(w) : zero(w),
                       b_.CreateInBoundsGEP(arr_ty, base, { b_.getInt32(0), idx, b_.getInt32(1) }));
    }
    idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), body);
    b_.CreateBr(head);

    b_.SetInsertPoint(done);
    if (s.undriven_mask.empty()) {
        return;
    }
    const llvm::APInt mask(s.elem_count * w, s.undriven_mask);
    for (uint32_t e = 0; e < s.elem_count; ++e) {
        const llvm::APInt zbits = mask.extractBits(w, e * w);
        if (peepholes::array_init_needs_z_store(zbits)) {
            b_.CreateStore(llvm::ConstantInt::get(ctx_, zbits),
                           b_.CreateInBoundsGEP(arr_ty, base, { b_.getInt32(0), b_.getInt32(e), b_.getInt32(1) }));
        }
    }
}

llvm::Value* Backend::flat_elem_ptr(const LValue& lv) {
    if (lv.elem_idx == nullptr) {
        return lv.base;
    }
    if (lv.array_ty != nullptr) {
        return b_.CreateInBoundsGEP(lv.array_ty, lv.base, { b_.getInt32(0), lv.elem_idx });
    }
    return b_.CreateInBoundsGEP(slot_of(lv.sig).storage_ty, lv.base,
                                { b_.getInt32(0), lv.elem_idx });
}

// Resolves a place's whole-storage pointer for either storage model (recursive aggregate
// mirror or flat `[N x slot]`). A whole-object copy can have one model on each side.
llvm::Value* Backend::agg_image_ptr(const LValue& lv) {
    return lv.is_agg ? agg_slot_ptr(lv) : flat_elem_ptr(lv);
}

// Two places byte-agree only when their element slots agree. Answered from the place,
// not the type: may-z elision is per-signal and invisible in the type.
llvm::StructType* Backend::image_elem_slot(const LValueInfo& lv, Ref type) {
    if (lv.is_agg) {
        return agg_leaf_slot_ty(leaf_type(type));
    }
    if (!lv.is_signal) {
        throw BackendError{ "internal: flat aggregate place is not a signal" };
    }
    return slot_of(lv.sig).slot_ty;
}

// LRM 7.4.5: out-of-range read returns the type's power-on image. A flat array's
// image uses the signal's own slot type (z-elision is per signal).
llvm::Constant* Backend::agg_copy_proto(Ref type, const LValueInfo& slv) {
    if (slv.is_agg) {
        return agg_proto_global(type);
    }
    const SignalSlot& ss   = slot_of(slv.sig);
    auto*             arr  = llvm::ArrayType::get(ss.slot_ty, array_leaf_count(type));
    llvm::Constant*   leaf = slot_default_const(ss.slot_ty, ss.width, ss.four_state, ss.has_z);
    auto*             init = llvm::ConstantArray::get(
      arr, std::vector<llvm::Constant*>(arr->getNumElements(), leaf));
    return new llvm::GlobalVariable(env_->llmod, arr, /*isConstant=*/true,
                                    llvm::GlobalValue::InternalLinkage, init,
                                    "clotho.arr.proto");
}

// Returns the place's storage pointer, or the type's power-on image for an invalid select (LRM 7.4.5).
llvm::Value* Backend::agg_read_ptr(const Guarded& g, Ref type) {
    return g.pointer_or(
      b_, [&](const LValue& lv) { return agg_image_ptr(lv); },
      [&]() -> llvm::Value* { return agg_copy_proto(type, g); });
}

// Every use resets the sink to the type's power-on image before handing it out,
// releasing any heap leaf left by the previous caller.
llvm::GlobalVariable* Backend::agg_sink_global(Ref type) {
    const auto key = static_cast<uint32_t>(type);
    if (const auto it = env_->agg_sinks.find(key); it != env_->agg_sinks.end()) {
        return it->second;
    }
    llvm::Type* st = agg_storage_ty(type);
    auto*       gv = new llvm::GlobalVariable(env_->llmod, st, /*isConstant=*/false,
                                              llvm::GlobalValue::InternalLinkage,
                                              agg_proto_const(type, st), "clotho.agg.sink");
    env_->agg_sinks.emplace(key, gv);
    return gv;
}

// LRM 7.4.5: on the invalid path, reads return the default and writes go nowhere.
// The sink is reset only on the invalid path; an aggregate is too large to rewrite on every call.
llvm::Value* Backend::agg_place_ptr(const Guarded& g, Ref type) {
    llvm::GlobalVariable* sink = nullptr;
    if (g.valid() != nullptr) {
        sink = agg_sink_global(type);
    }
    llvm::Value* ptr = g.pointer_or(
      b_, [&](const LValue& lv) { return agg_image_ptr(lv); }, [&]() -> llvm::Value* { return sink; });
    if (sink == nullptr) {
        return ptr;
    }
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* reset = llvm::BasicBlock::Create(ctx_, "agg.sink.reset", fn);
    auto* cont  = llvm::BasicBlock::Create(ctx_, "agg.sink.cont", fn);
    b_.CreateCondBr(g.valid(), cont, reset);
    b_.SetInsertPoint(reset);
    if (has_heap_leaf(type)) {
        std::vector<llvm::Value*> path;
        emit_agg_deinit(type, sink, path, agg_storage_ty(type));
    }
    const uint64_t size = env_->llmod.getDataLayout().getTypeAllocSize(agg_storage_ty(type));
    b_.CreateMemCpy(sink, llvm::MaybeAlign(), agg_proto_global(type), llvm::MaybeAlign(),
                    b_.getInt64(size));
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
    return ptr;
}

void Backend::emit_agg_copy(const AggCopyInfo& info, const LValue& dlv, const Guarded& slv) {
    llvm::Value* const dst = agg_image_ptr(dlv);
    llvm::Value* const src = agg_read_ptr(slv, info.type);
    llvm::Type* st = nullptr;
    if (needs_agg_storage(info.type) || !is_agg_abi(info.type)) {
        st = agg_storage_ty(info.type);
    } else {
        // Each side's slot comes from its own place. Using d_slot for the source
        // would stride the source with the destination's element size, silently
        // reading wrong bytes when z-elisions disagree.
        llvm::StructType* const d_slot = image_elem_slot(dlv, info.type);
        llvm::StructType* const s_slot = image_elem_slot(slv, info.type);
        if (d_slot != s_slot) {
            const Layout lay = mod_.pool.layout(leaf_type(info.type));
            emit_array_zdiff_copy(dst, src, d_slot, s_slot, lay.width == 0 ? 1 : lay.width,
                                  lay.domain == Domain::Four, array_leaf_count(info.type),
                                  dlv.sig,
                                  !silent_stores_ && dlv.is_signal &&
                                    signal_has_waiters(dlv.sig));
            return;
        }
        // Equal slots make both images byte-identical, so the copy stays one memcpy.
        st = llvm::ArrayType::get(d_slot, array_leaf_count(info.type));
    }
    const auto sz = env_->llmod.getDataLayout().getTypeAllocSize(st);
    const auto al = env_->llmod.getDataLayout().getABITypeAlign(st);
    // Wake only on change to avoid an unsettled feedback delta wave.
    const bool service = !silent_stores_ && dlv.is_signal &&
                         signal_has_waiters(dlv.sig);
    const bool ref_service = !silent_stores_ && dlv.ref_wake_fn != nullptr;
    // LRM 9.4.2.2: a store to any member of the property is a change.
    const bool chg_service = !silent_stores_ && dlv.chg != nullptr;
    if (chg_service && !dlv.chg->wants(Edge::Any)) {
        throw BackendError{ "internal: aggregate class property change notifier with no any-change field" };
    }
    llvm::Value* changed = nullptr;
    if (service || ref_service || chg_service) {
        auto cmp = rt_fn("memcmp", b_.getInt32Ty(),
                         { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty() });
        changed   = b_.CreateICmpNE(
          b_.CreateCall(cmp, { dst, src, b_.getInt64(sz) }), b_.getInt32(0));
    }
    b_.CreateMemCpy(dst, al, src, al, sz);
    if (service) {
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* svc  = llvm::BasicBlock::Create(ctx_, "aggcopy.svc", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "aggcopy.cont", fn);
        b_.CreateCondBr(changed, svc, cont);
        b_.SetInsertPoint(svc);
        service_any_waiters(dlv.sig);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    } else if (ref_service) {
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* svc  = llvm::BasicBlock::Create(ctx_, "aggcopy.refwake", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "aggcopy.cont", fn);
        b_.CreateCondBr(changed, svc, cont);
        b_.SetInsertPoint(svc);
        emit_ref_wake_call(dlv.ref_wake_fn, dlv.ref_wake_ctx, b_.getTrue(), b_.getFalse(), b_.getFalse());
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    } else if (chg_service) {
        auto* fn   = b_.GetInsertBlock()->getParent();
        auto* svc  = llvm::BasicBlock::Create(ctx_, "aggcopy.chg", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "aggcopy.cont", fn);
        b_.CreateCondBr(changed, svc, cont);
        b_.SetInsertPoint(svc);
        fire_prop_notifier(dlv, Edge::Any);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

// A static-lifetime local is a module signal in flat `[N x slot]` storage. Its element
// slot may be narrower than the canonical mirror; a memcpy of agg_storage_ty bytes would
// read past the signal.
void Backend::emit_agg_ret_copy(llvm::Value* dst, const Guarded& slv, Ref type) {
    llvm::Value* const src = agg_read_ptr(slv, type);
    if (slv.is_agg) {
        emit_agg_storage_copy(dst, src, type);
        return;
    }
    // A flat aggregate place is always a module signal (build_frame_layout gives every
    // agg_abi local the canonical mirror). The loud failure prevents silent corruption.
    if (!slv.is_signal) {
        throw BackendError{ "internal: flat aggregate return value is not a signal" };
    }
    assert(!needs_agg_storage(type) &&
           "a struct- or container-bearing type is in the mirror on both sides");
    const SignalSlot& ss = slot_of(slv.sig);
    if (is_string_type(type)) {
        assert(ss.slot_ty == str_slot_ty() && "a string leaf has one slot shape");
        emit_agg_storage_copy(dst, src, type);
        return;
    }
    assert(!has_heap_leaf(type) && "a plane-leaf array's byte image is its value");
    llvm::StructType* const canon = agg_leaf_slot_ty(leaf_type(type));
    const uint32_t          count = array_leaf_count(type);
    if (ss.slot_ty == canon) {
        assert(env_->llmod.getDataLayout().getTypeAllocSize(agg_storage_ty(type)) ==
                 env_->llmod.getDataLayout().getTypeAllocSize(
                   llvm::ArrayType::get(canon, count)) &&
               "the nested mirror and the flat run are the same bytes");
        emit_agg_storage_copy(dst, src, type);
        return;
    }
    // No wait service: the destination is the caller's private buffer, not state.
    const Layout lay = mod_.pool.layout(leaf_type(type));
    emit_array_zdiff_copy(dst, src, canon, ss.slot_ty, lay.width == 0 ? 1 : lay.width,
                          lay.domain == Domain::Four, count, Signal{ 0 },
                          /*service=*/false);
}

// 2-state elements are `{iW}` slots that the word-move loop in emit_array_zdiff_copy
// does not address. Wakes unconditionally since change detection is not cheap.
void Backend::emit_array_convert_copy(llvm::Value*      d_base,
                                      llvm::Value*      s_base,
                                      llvm::StructType* d_slot,
                                      llvm::StructType* s_slot,
                                      uint32_t          leaf_width,
                                      uint32_t          count,
                                      Signal            dsig,
                                      bool              service) {
    auto* dst_arr = llvm::ArrayType::get(d_slot, count);
    auto* src_arr = llvm::ArrayType::get(s_slot, count);

    const auto elem_lv = [&](llvm::Value* base, llvm::ArrayType* arr, llvm::StructType* slot,
                             llvm::Value* idx) {
        LValue lv;
        lv.base        = base;
        lv.slot_ty     = slot;
        lv.four_state  = false;
        lv.has_z       = false;
        lv.array_ty    = arr;
        lv.elem_idx    = idx;
        lv.store_width = leaf_width;
        lv.bit_off     = b_.getInt64(0);
        lv.width       = leaf_width;
        return lv;
    };

    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* head  = llvm::BasicBlock::Create(ctx_, "cvcopy.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "cvcopy.body", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "cvcopy.done", fn);
    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(b_.getInt32Ty(), 2);
    idx->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(idx, b_.getInt32(count)), body, done);

    b_.SetInsertPoint(body);
    lower_store(elem_lv(d_base, dst_arr, d_slot, idx), lower_load(elem_lv(s_base, src_arr, s_slot, idx)));
    idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);

    b_.SetInsertPoint(done);
    // No cheap proof that nothing changed: wake the waiters unconditionally.
    if (service) {
        service_any_waiters(dsig);
    }
}

// Copies two 4-state arrays of the same element width whose z-elided slots differ
// only in the z word's presence. A memcpy is invalid because element strides differ.
void Backend::emit_array_zdiff_copy(llvm::Value*      d_base,
                                    llvm::Value*      s_base,
                                    llvm::StructType* d_slot,
                                    llvm::StructType* s_slot,
                                    uint32_t          leaf_width,
                                    bool              four_state,
                                    uint32_t          count,
                                    Signal            dsig,
                                    bool              service) {
    if (!four_state) {
        emit_array_convert_copy(d_base, s_base, d_slot, s_slot, leaf_width, count, dsig, service);
        return;
    }
    auto* dst_arr = llvm::ArrayType::get(d_slot, count);
    auto* src_arr = llvm::ArrayType::get(s_slot, count);
    auto* mm_ty   = int_ty(2 * leaf_width);
    auto* z_ty    = int_ty(leaf_width);
    auto* i32     = b_.getInt32Ty();

    llvm::AllocaInst* changed = nullptr;
    if (service) {
        changed = entry_alloca(b_.getInt1Ty(), "acopy.changed");
        b_.CreateStore(b_.getFalse(), changed);
    }
    auto* fn    = b_.GetInsertBlock()->getParent();
    auto* head  = llvm::BasicBlock::Create(ctx_, "acopy.head", fn);
    auto* body  = llvm::BasicBlock::Create(ctx_, "acopy.body", fn);
    auto* done  = llvm::BasicBlock::Create(ctx_, "acopy.done", fn);
    auto* entry = b_.GetInsertBlock();
    b_.CreateBr(head);

    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(i32, 2);
    idx->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(idx, b_.getInt32(count)), body, done);

    b_.SetInsertPoint(body);
    auto* d_mm_ptr = b_.CreateInBoundsGEP(dst_arr, d_base, { b_.getInt32(0), idx, b_.getInt32(0) });
    auto* s_mm     = b_.CreateLoad(
      mm_ty, b_.CreateInBoundsGEP(src_arr, s_base, { b_.getInt32(0), idx, b_.getInt32(0) }));
    llvm::Value* s_z =
      s_slot->getNumElements() > 1 ? static_cast<llvm::Value*>(b_.CreateLoad(
                   z_ty, b_.CreateInBoundsGEP(src_arr, s_base, { b_.getInt32(0), idx, b_.getInt32(1) })))
               : zero(leaf_width);
    llvm::Value* d_z_ptr =
      d_slot->getNumElements() > 1 ? b_.CreateInBoundsGEP(dst_arr, d_base, { b_.getInt32(0), idx, b_.getInt32(1) }) : nullptr;
    if (service) {
        llvm::Value* diff = b_.CreateICmpNE(b_.CreateLoad(mm_ty, d_mm_ptr), s_mm);
        if (d_z_ptr != nullptr) {
            diff = b_.CreateOr(diff, b_.CreateICmpNE(b_.CreateLoad(z_ty, d_z_ptr), s_z));
        }
        b_.CreateStore(b_.CreateOr(b_.CreateLoad(b_.getInt1Ty(), changed), diff), changed);
    }
    b_.CreateStore(s_mm, d_mm_ptr);
    if (d_z_ptr != nullptr) {
        b_.CreateStore(s_z, d_z_ptr);
    } else if (config_.xz_audit) {
        // A z in the source would be dropped without any value passing the audit.
        emit_xz_audit_trap(b_.getFalse(), b_.CreateICmpNE(s_z, zero(leaf_width)), cur_inst_);
    }
    idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);

    b_.SetInsertPoint(done);
    if (service) {
        auto* svc  = llvm::BasicBlock::Create(ctx_, "acopy.svc", fn);
        auto* cont = llvm::BasicBlock::Create(ctx_, "acopy.cont", fn);
        b_.CreateCondBr(b_.CreateLoad(b_.getInt1Ty(), changed), svc, cont);
        b_.SetInsertPoint(svc);
        service_any_waiters(dsig);
        b_.CreateBr(cont);
        b_.SetInsertPoint(cont);
    }
}

// Offsets are DataLayout field offsets, so accesses stay naturally aligned.
llvm::Value* Backend::field_ptr_var(llvm::Value* base, llvm::Value* off) {
    return b_.CreateInBoundsGEP(b_.getInt8Ty(), base, off);
}

} // namespace clotho::ir::backend
