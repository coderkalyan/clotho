// Aggregate storage: leaf layout, initialization, copy and constant images.

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

LeafShape DesignEmitter::leaf_shape(Ref type) {
    const Layout   lay  = mod_.pool.layout(type);
    const uint32_t w    = lay.width == 0 ? 1 : lay.width;
    const bool     four = lay.domain == Domain::Four;
    return { slot_type(w, four, lay.may_z), w, four, lay.may_z };
}

llvm::StructType* DesignEmitter::agg_leaf_slot_ty(Ref type) {
    return leaf_shape(type).slot_ty;
}

// An unpacked struct has one StructType per list of field types, not per struct type or per use.
// If field types differ between instances of a definition, their state struct splits and a virtual
// interface handle reading the representative's layout reads the wrong instance's record.
llvm::StructType* DesignEmitter::members_ty(Ref type) {
    // Asked for on every access to a member, so the members are walked once.
    const auto key = static_cast<uint32_t>(type);
    if (const auto it = members_tys_.find(key); it != members_tys_.end()) {
        return it->second;
    }
    const MemberLayout&      members = storage_.members(type);
    std::vector<llvm::Type*> fields;
    fields.reserve(members.layout().size());
    if (members.has_descriptor()) {
        fields.push_back(raw_ptr_ty());
    }
    for (uint32_t k = 0; k < members.size(); ++k) {
        fields.push_back(agg_storage_ty(members[k].type));
    }
    llvm::StructType* st = nullptr;
    if (members.has_descriptor()) {
        st = storage_struct(members.layout(), fields, "clotho.class.body");
    } else {
        const auto [it, fresh] = agg_struct_tys_.try_emplace(storage_.shape(type), nullptr);
        if (fresh) {
            it->second = storage_struct(members.layout(), fields, "clotho.agg");
        }
        st = it->second;
        for (uint32_t k = 0; k < fields.size(); ++k) {
            assert(st->getElementType(element_of(st, k)) == fields[k] && "types of one shape have one LLVM type");
        }
    }
    members_tys_.emplace(key, st);
    return st;
}

uint32_t DesignEmitter::member_element(Ref type, uint32_t member) {
    return element_of(members_ty(type), storage_.members(type).field(member));
}

llvm::Type* DesignEmitter::agg_storage_ty(Ref type) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        return llvm::ArrayType::get(agg_storage_ty(t.element), array_dim(t));
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        return members_ty(type);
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
void BodyEmitter::emit_class_body_init(Ref class_ref, llvm::Value* body_ptr, bool events_only) {
    llvm::StructType*         root_ty = design_.members_ty(class_ref);
    std::vector<llvm::Value*> path;
    design_.for_each_member(class_ref, [&](const Field& property, uint32_t element) {
        if (events_only && !types::any_leaf(mod_.pool, property.type, [&](Ref leaf) {
                return types::leaf_reset(mod_.pool, leaf) == types::LeafReset::Keep;
            })) {
            return;
        }
        path.push_back(b_.getInt32(element));
        emit_agg_init(property.type, body_ptr, path, root_ty, /*object_body=*/true);
        path.pop_back();
    });
}

// Whether emit_agg_init writes every bit of a value: each leaf is 4-state without a z word,
// so its power-on value is a store of all x.
static bool init_writes_all(const InternPool& pool, Ref ref) {
    return !types::any_leaf(pool, ref, [&](Ref leaf) {
        if (types::storage_class(pool, leaf) != types::StorageClass::Plane) {
            return true;
        }
        const Layout lay = pool.layout(leaf);
        return lay.domain != Domain::Four || lay.may_z;
    });
}

void BodyEmitter::emit_class_reset(Ref class_ref, llvm::Value* body_ptr, uint32_t first, uint32_t count) {
    llvm::StructType* root_ty = design_.members_ty(class_ref);
    const uint32_t    fid     = std::get<Type>(mod_.pool.get(class_ref)).fields_id;
    // Read by value: initializing a leaf can grow the pool under a held span.
    std::vector<std::pair<uint32_t, Ref>> members;
    for (uint32_t i = 0; i < count; ++i) {
        members.emplace_back(design_.member_element(class_ref, first + i),
                             mod_.pool.struct_fields(fid)[first + i].type);
    }
    std::ranges::sort(members, {}, [](const auto& member) { return member.first; });
    // The members written over as a whole go together, so that neighbours share a memset.
    std::vector<llvm::Value*>                 path;
    std::vector<std::pair<llvm::Value*, Ref>> rewritten;
    for (const auto& [element, type] : members) {
        if (is_rewritten(type)) {
            rewritten.emplace_back(b_.getInt32(element), type);
        } else {
            path.assign(1, b_.getInt32(element));
            emit_value_reset(type, body_ptr, path, root_ty);
        }
    }
    path.clear();
    emit_rewrite(rewritten, body_ptr, path, root_ty);
}

// Whether a reset writes over a value whole, no leaf of it being kept or emptied. A change
// notifier is an event member, so it is kept like any event.
bool BodyEmitter::is_rewritten(Ref type) const {
    return !types::any_leaf(
      mod_.pool, type, [&](Ref leaf) { return types::leaf_reset(mod_.pool, leaf) != types::LeafReset::Rewrite; });
}

void BodyEmitter::emit_value_reset(Ref type, llvm::Value* base, std::vector<llvm::Value*>& path, llvm::Type* root_ty) {
    if (is_rewritten(type)) {
        const std::pair<llvm::Value*, Ref> value{ path.back(), type };
        path.pop_back();
        emit_rewrite({ &value, 1 }, base, path, root_ty);
        path.push_back(value.first);
        return;
    }
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        emit_counted_loop(array_dim(t), "areset", [&](llvm::Value* idx) {
            path.push_back(idx);
            emit_value_reset(t.element, base, path, root_ty);
            path.pop_back();
        });
    } else if (t.kind == Type::Kind::Struct && !t.is_packed) {
        design_.for_each_member(type, [&](const Field& member, uint32_t element) {
            path.push_back(b_.getInt32(element));
            emit_value_reset(member.type, base, path, root_ty);
            path.pop_back();
        });
    } else if (types::leaf_reset(mod_.pool, type) == types::LeafReset::Empty) {
        emit_agg_deinit(type, base, path, root_ty);
    }
}

// Releases what the values own, zeroes them and gives them their power-on values. Each is at
// `path` followed by its step, in the order of their addresses.
void BodyEmitter::emit_rewrite(std::span<const std::pair<llvm::Value*, Ref>> values,
                               llvm::Value*                                  base,
                               std::vector<llvm::Value*>&                    path,
                               llvm::Type*                                   root_ty) {
    for (const auto& [step, type] : values) {
        path.push_back(step);
        emit_agg_deinit(type, base, path, root_ty);
        path.pop_back();
    }
    const llvm::DataLayout& dl = env_->llmod.getDataLayout();
    llvm::Value*            from{};
    llvm::Value*            next{};
    uint64_t                start = 0;
    uint64_t                size  = 0;
    const auto              zero  = [&] {
        if (from != nullptr) {
            b_.CreateMemSet(from, b_.getInt8(0), size, llvm::MaybeAlign());
            from = nullptr;
        }
    };
    for (const auto& [step, type] : values) {
        // A value the initialization overwrites whole is not zeroed first, which would write
        // a large array twice.
        if (init_writes_all(mod_.pool, type)) {
            zero();
            continue;
        }
        std::vector<llvm::Value*> idx{ b_.getInt32(0) };
        idx.insert(idx.end(), path.begin(), path.end());
        idx.push_back(step);
        llvm::Type*    stored = llvm::GetElementPtrInst::getIndexedType(root_ty, idx);
        const uint64_t bytes  = dl.getTypeAllocSize(stored);
        // Only values that are members of the body itself come more than one at a time.
        const uint64_t at = values.size() == 1
                              ? 0
                              : dl.getStructLayout(llvm::cast<llvm::StructType>(root_ty))
                                  ->getElementOffset(llvm::cast<llvm::ConstantInt>(step)->getZExtValue());
        if (from != nullptr && step == next) {
            size = at - start + bytes;
        } else {
            zero();
            from  = b_.CreateInBoundsGEP(root_ty, base, idx);
            start = at;
            size  = bytes;
        }
        if (values.size() > 1) {
            next = b_.getInt32(llvm::cast<llvm::ConstantInt>(step)->getZExtValue() + 1);
        }
    }
    zero();
    for (const auto& [step, type] : values) {
        path.push_back(step);
        emit_agg_init(type, base, path, root_ty, /*object_body=*/true);
        path.pop_back();
    }
}

// One memcpy when no leaf owns heap; otherwise a per-leaf deep copy to avoid
// duplicating ownership of a string or container leaf's allocation.
void BodyEmitter::emit_agg_storage_copy(llvm::Value* dst, llvm::Value* src, Ref type) {
    if (has_heap_leaf(type)) {
        emit_agg_deep_copy(type, dst, src, { .at = SourceText{ .where = "<unknown>" }, .changed = nullptr });
        return;
    }
    emit_agg_bytes_copy(dst, src, storage_.extent(type), nullptr);
}

void DesignEmitter::fill_agg_leaf(LValueInfo& lv) {
    const Type& t = std::get<Type>(mod_.pool.get(lv.type));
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
        lv.is_handle = true;
        lv.slot_ty   = handle_slot_ty(lv.type);
        return;
    }
    const Layout   lay  = mod_.pool.layout(lv.type);
    const uint32_t w    = lay.width == 0 ? 1 : lay.width;
    const bool     four = lay.domain == Domain::Four;
    lv.store_width = w;
    lv.width       = w;
    lv.four_state  = four;
    lv.has_z            = lay.may_z;
    lv.slot_ty          = slot_type(w, four, lay.may_z);
    lv.bit_off          = b_.getInt64(0);
}

// Collects the leaves of `type` that wait in the shadow. `next` is the position in `plan` of its
// first leaf, and becomes that of the one after its last.
void DesignEmitter::collect_shadow(Ref                      type,
                                   std::span<const NbaLeaf> plan,
                                   uint32_t&                next,
                                   std::vector<uint32_t>&   path,
                                   std::vector<ShadowLeaf>& out) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        for_each_member(type, [&](const Field& member, uint32_t element) {
            path.push_back(element);
            collect_shadow(member.type, plan, next, path, out);
            path.pop_back();
        });
        return;
    }
    const uint32_t leaf = next;
    next += nba_.leaf_count(type);
    // The elements of an array or a container never wait in the shadow.
    if (types::storage_class(mod_.pool, type) != types::StorageClass::Plane || plan[leaf].route != NbaRoute::Shadow) {
        return;
    }
    ShadowLeaf shadow{ leaf_shape(type) };
    shadow.leaf          = leaf;
    shadow.type          = type;
    shadow.path          = path;
    shadow.partial       = plan[leaf].partial;
    shadow.run_time_bits = plan[leaf].run_time_bits;
    out.push_back(std::move(shadow));
}

bool Emitter::is_leaf_type(Ref type) const {
    return !types::is_aggregate(mod_.pool, type);
}

Guarded DesignEmitter::agg_member(Guarded lv, uint32_t field_index) {
    const Ref           struct_type = lv.type;
    const bool          off_body    = lv.path.empty();
    const MemberLayout& members     = storage_.members(struct_type);
    lv.type                         = members[field_index].type;
    lv.path.push_back({ PathStep::Kind::Field,
                        b_.getInt32(element_of(members_ty(struct_type), members.field(field_index))) });
    // LRM 9.4.2: change notifiers resolved here, the one member-GEP chokepoint.
    // Descending into an aggregate property keeps the notifier: a store to any
    // member is a change of the property (LRM 9.4.2.2).
    if (off_body && !lv.in_entry) {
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
        !queries_->reaches_class_handle(lv.type)) {
        lv.gc_owner      = nullptr;
        lv.gc_ref_slot   = nullptr;
        lv.gc_ref_chain  = nullptr;
        lv.gc_state_base = nullptr;
    }
    lv.agg_leaf = is_leaf_type(lv.type);
    if (lv.agg_leaf) {
        fill_agg_leaf(lv);
    }
    return lv;
}

Guarded BodyEmitter::agg_elem(Guarded lv, llvm::Value* pos) {
    lv.type = std::get<Type>(mod_.pool.get(lv.type)).element;
    lv.select_position(b_, PathStep::Kind::Element, pos);
    // A plain array's place already carries its signal's slot facts.
    if (lv.is_agg) {
        lv.agg_leaf = is_leaf_type(lv.type);
        if (lv.agg_leaf) {
            design_.fill_agg_leaf(lv);
        }
    }
    return lv;
}

void BodyEmitter::emit_counted_loop(uint32_t                                     count,
                                llvm::StringRef                              name,
                                llvm::function_ref<void(llvm::Value* index)> body) {
    auto* fn      = b_.GetInsertBlock()->getParent();
    auto* head    = llvm::BasicBlock::Create(ctx_, name + ".head", fn);
    auto* body_bb = llvm::BasicBlock::Create(ctx_, name + ".body", fn);
    auto* done    = llvm::BasicBlock::Create(ctx_, name + ".done", fn);
    auto* entry   = b_.GetInsertBlock();
    b_.CreateBr(head);
    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(b_.getInt32Ty(), 2);
    idx->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(idx, b_.getInt32(count)), body_bb, done);
    b_.SetInsertPoint(body_bb);
    body(idx);
    idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);
    b_.SetInsertPoint(done);
}

// Precondition: storage is already zeroed. Writes X into 4-state leaves only.
void BodyEmitter::emit_agg_init(Ref                        type,
                            llvm::Value*               base,
                            std::vector<llvm::Value*>& path,
                            llvm::Type*                root_ty,
                            bool                       object_body) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        // Zero is the power-on value of every other leaf, so there is nothing to write.
        if (!types::has_four_state_leaf(mod_.pool, t.element) && !types::has_ctor_leaf(mod_.pool, t.element)) {
            return;
        }
        emit_counted_loop(array_dim(t), "ainit", [&](llvm::Value* idx) {
            path.push_back(idx);
            emit_agg_init(t.element, base, path, root_ty, object_body);
            path.pop_back();
        });
        return;
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        design_.for_each_member(type, [&](const Field& member, uint32_t element) {
            path.push_back(b_.getInt32(element));
            emit_agg_init(member.type, base, path, root_ty, object_body);
            path.pop_back();
        });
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

void BodyEmitter::emit_agg_deinit(Ref type, llvm::Value* base, std::vector<llvm::Value*>& path, llvm::Type* root_ty) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        if (!has_heap_leaf(t.element)) {
            return;
        }
        emit_counted_loop(array_dim(t), "adeinit", [&](llvm::Value* idx) {
            path.push_back(idx);
            emit_agg_deinit(t.element, base, path, root_ty);
            path.pop_back();
        });
        return;
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        design_.for_each_member(type, [&](const Field& member, uint32_t element) {
            path.push_back(b_.getInt32(element));
            emit_agg_deinit(member.type, base, path, root_ty);
            path.pop_back();
        });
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
        if (t.kind != Type::Kind::Assoc) {
            b_.CreateCall(RUNTIME_FN(rt_rand_modes_free),
                          { slot, b_.getInt64(t.kind == Type::Kind::Queue ? 1 : 0) });
        }
    }
}

// Precondition: the destination's managed leaves are already constructed.
// rt_string_assign and handle assigns release what the destination held.
void BodyEmitter::emit_agg_deep_copy(Ref type, llvm::Value* dst, llvm::Value* src, const DeepCopy& copy) {
    std::vector<llvm::Value*> path;
    emit_agg_deep_copy_at(type, dst, src, path, design_.agg_storage_ty(type), copy);
}

void BodyEmitter::emit_agg_deep_copy_at(Ref                        type,
                                        llvm::Value*               dst,
                                        llvm::Value*               src,
                                        std::vector<llvm::Value*>& path,
                                        llvm::Type*                root_ty,
                                        const DeepCopy&            copy) {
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
        emit_agg_bytes_copy(sub_ptr(dst), sub_ptr(src), storage_.extent(type), copy.changed);
        return;
    }
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        emit_counted_loop(array_dim(t), "acopy", [&](llvm::Value* idx) {
            path.push_back(idx);
            emit_agg_deep_copy_at(t.element, dst, src, path, root_ty, copy);
            path.pop_back();
        });
        return;
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        design_.for_each_member(type, [&](const Field& member, uint32_t element) {
            path.push_back(b_.getInt32(element));
            emit_agg_deep_copy_at(member.type, dst, src, path, root_ty, copy);
            path.pop_back();
        });
        return;
    }
    llvm::Value* d = sub_ptr(dst);
    llvm::Value* s = sub_ptr(src);
    if (t.kind == Type::Kind::String) {
        if (copy.changed != nullptr) {
            // LRM 6.16: the value is the characters, not the handle.
            note_changed(copy.changed,
                         b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_string_cmp), { d, s }), b_.getInt32(0)));
        }
        b_.CreateCall(RUNTIME_FN(rt_string_assign), { d, s, alloc_site_global(copy.at, "string") });
        return;
    }
    if (copy.changed != nullptr) {
        // A container's contents are not compared, as for any other assignment to one.
        b_.CreateStore(b_.getTrue(), copy.changed);
    }
    emit_handle_assign(d, s, type, copy.at);
}

void BodyEmitter::note_changed(llvm::Value* changed, llvm::Value* differs) {
    b_.CreateStore(b_.CreateOr(b_.CreateLoad(b_.getInt1Ty(), changed), differs), changed);
}

void BodyEmitter::emit_agg_bytes_copy(llvm::Value* dst, llvm::Value* src, Extent extent, llvm::Value* changed) {
    const uint64_t    sz = extent.bytes;
    const llvm::Align al(extent.align);
    if (changed != nullptr) {
        auto cmp = rt_fn("memcmp", b_.getInt32Ty(), { raw_ptr_ty(), raw_ptr_ty(), b_.getInt64Ty() });
        note_changed(changed, b_.CreateICmpNE(b_.CreateCall(cmp, { dst, src, b_.getInt64(sz) }), b_.getInt32(0)));
    }
    b_.CreateMemCpy(dst, al, src, al, sz);
}

// One leaf's slot constant: `mm` packs must | may << W for 4-state, or the bare value for 2-state.
llvm::Constant* Emitter::const_leaf(llvm::StructType*        slot_ty,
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
    return storage_const(slot_ty, fields);
}

// Decodes the planes at `cursor` into a constant of `storage`, which is agg_storage_ty(type).
llvm::Constant* DesignEmitter::const_agg(Ref type, llvm::Type* storage, std::span<const uint8_t>& cursor) {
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
        for_each_member(type, [&](const Field& member, uint32_t element) {
            fields.push_back(const_agg(member.type, st->getElementType(element), cursor));
        });
        return storage_const(st, fields);
    }
    const Layout   lay  = mod_.pool.layout(type);
    const uint32_t w    = lay.width == 0 ? 1 : lay.width;
    const bool     four = lay.domain == Domain::Four;
    const uint32_t used = (four ? 2u : 1u) * plane_bytes(w);
    auto* const     slot = llvm::cast<llvm::StructType>(storage);
    llvm::Constant* leaf = const_leaf(slot, w, four, lay.may_z, cursor.subspan(0, used));
    cursor = cursor.subspan(used);
    return leaf;
}

// The pool holds constant planes leaf-major; each leaf decodes into this signal's slot layout.
llvm::Constant* DesignEmitter::const_data_init(const SignalSlot& s, Ref const_data) {
    std::span<const uint8_t> img = mod_.pool.bytes(const_data);
    return const_agg(s.ir_type, s.storage_ty, img);
}

llvm::Constant* DesignEmitter::slot_const(const SignalSlot& s) {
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
    return storage_const(s.slot_ty, fields);
}

void BodyEmitter::emit_string_slot_op(const SignalSlot& s, llvm::FunctionCallee callee) {
    llvm::Value* base = storage_ptr(s);
    if (!s.is_array) {
        b_.CreateCall(callee, { base });
        return;
    }
    emit_counted_loop(s.elem_count, "strop", [&](llvm::Value* idx) {
        b_.CreateCall(callee, { b_.CreateInBoundsGEP(s.slot_ty, base, idx) });
    });
}

void BodyEmitter::emit_array_init(const SignalSlot& s) {
    const uint32_t w = s.width;
    // LRM Table 6-7: each event element binds its own new object.
    const bool     evt = std::get<Type>(mod_.pool.get(s.ir_type)).kind == Type::Kind::Event ||
                     types::has_ctor_leaf(mod_.pool, s.ir_type);
    llvm::Value* mm     = s.four_state ? x_mm(w) : zero(w);
    llvm::Value* base   = storage_ptr(s);

    emit_counted_loop(s.elem_count, "ainit", [&](llvm::Value* idx) {
        b_.CreateStore(evt ? b_.CreateCall(RUNTIME_FN(rt_event_new)) : mm,
                       b_.CreateInBoundsGEP(s.slot_ty, base, { idx, b_.getInt32(0) }));
        if (s.has_z) {
            // Undriven net: start all-z and the stores below give each driven element its mask.
            b_.CreateStore((s.init_z || !s.undriven_mask.empty()) ? ones(w) : zero(w),
                           b_.CreateInBoundsGEP(s.slot_ty, base, { idx, b_.getInt32(1) }));
        }
    });
    if (s.undriven_mask.empty()) {
        return;
    }
    const llvm::APInt mask(s.elem_count * w, s.undriven_mask);
    for (uint32_t e = 0; e < s.elem_count; ++e) {
        const llvm::APInt zbits = mask.extractBits(w, e * w);
        if (!zbits.isAllOnes()) {
            b_.CreateStore(llvm::ConstantInt::get(ctx_, zbits),
                           b_.CreateInBoundsGEP(s.slot_ty, base, { b_.getInt32(e), b_.getInt32(1) }));
        }
    }
}

bool DesignEmitter::same_layout(Ref a, Ref b) {
    if ((needs_agg_storage(a) || needs_agg_storage(b)) && agg_storage_ty(a) != agg_storage_ty(b)) {
        return false;
    }
    // The place of a slice of a plain array has the type of the whole array.
    const Ref   la = leaf_type(a);
    const Ref   lb = leaf_type(b);
    const Type& ta = std::get<Type>(mod_.pool.get(la));
    const Type& tb = std::get<Type>(mod_.pool.get(lb));
    if (is_handle_type(la) || is_handle_type(lb)) {
        return is_handle_type(la) && is_handle_type(lb) && same_layout(ta.element, tb.element);
    }
    if (contains_struct(la)) {
        return std::ranges::equal(mod_.pool.struct_fields(ta.fields_id),
                                  mod_.pool.struct_fields(tb.fields_id),
                                  [&](const Field& x, const Field& y) { return same_layout(x.type, y.type); });
    }
    return agg_leaf_slot_ty(la) == agg_leaf_slot_ty(lb);
}

llvm::Value* BodyEmitter::container_ptr(const Guarded& g, Ref as, HandleUse use) {
    assert(design_.same_layout(g.type, as) && "a container handed over whole has the reader's layout (mark_never_z)");
    return lv_handle_ptr(g, use);
}

// Returns the place's storage pointer, or the type's power-on image for an invalid select (LRM 7.4.5).
llvm::Value* BodyEmitter::agg_read_ptr(const Guarded& g, Ref as) {
    assert(design_.same_layout(g.type, as) && "an aggregate handed over whole has the reader's layout (mark_never_z)");
    return g.pointer_or(
      b_,
      [&](const LValue& lv) { return slot_ptr(lv); },
      [&]() -> llvm::Value* { return design_.agg_proto_global(g.type); });
}

// Every use resets the sink to the type's power-on image before handing it out,
// releasing any heap leaf left by the previous caller.
llvm::GlobalVariable* DesignEmitter::agg_sink_global(Ref type) {
    const auto key = static_cast<uint32_t>(type);
    if (const auto it = env_->agg_sinks.find(key); it != env_->agg_sinks.end()) {
        return it->second;
    }
    llvm::Type* st = agg_storage_ty(type);
    auto*       gv = new llvm::GlobalVariable(env_->llmod, st, /*isConstant=*/false,
                                              llvm::GlobalValue::InternalLinkage,
                                              agg_proto_const(type, st), "clotho.agg.sink");
    align_storage(gv);
    env_->agg_sinks.emplace(key, gv);
    return gv;
}

// LRM 7.4.5: on the invalid path, reads return the default and writes go nowhere.
// The sink is reset only on the invalid path; an aggregate is too large to rewrite on every call.
llvm::Value* BodyEmitter::agg_place_ptr(const Guarded& g, Ref type) {
    assert(design_.same_layout(g.type, type) &&
           "an aggregate written through a pointer has the writer's layout (mark_never_z)");
    llvm::GlobalVariable* sink = nullptr;
    if (g.valid() != nullptr) {
        sink = design_.agg_sink_global(type);
    }
    llvm::Value* ptr =
      g.pointer_or(b_, [&](const LValue& lv) { return slot_ptr(lv); }, [&]() -> llvm::Value* { return sink; });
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
        emit_agg_deinit(type, sink, path, design_.agg_storage_ty(type));
    }
    const uint64_t size = storage_.extent(type).bytes;
    b_.CreateMemCpy(sink, llvm::MaybeAlign(), design_.agg_proto_global(type), llvm::MaybeAlign(),
                    b_.getInt64(size));
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
    return ptr;
}

// The type of what `info` copies, with the layout its end `lv` has. The place of a slice of a
// plain array has the type of the whole.
Ref BodyEmitter::copied_type(const AggCopyInfo& info, const LValueInfo& lv) const {
    return needs_agg_storage(info.type) || !is_agg_abi(info.type) ? lv.type : info.type;
}

bool BodyEmitter::write_wakes(const LValueInfo& lv) const {
    // The array that holds an entry told its waiters when the entry was found.
    return !silent_stores_ && !lv.in_entry &&
           (lv.ref_wake_fn != nullptr || lv.chg != nullptr || (lv.is_signal && design_.signal_has_waiters(lv.sig)));
}

void BodyEmitter::emit_agg_copy(const AggCopyInfo& info, const LValue& dlv, const Guarded& slv, const SourceText& at) {
    const CtxOverride  ov(*this, dlv.vif_ctx, design_.lvalue_ctx_anchor(dlv));
    llvm::Value* const dst = slot_ptr(dlv);
    llvm::Value* const src = agg_read_ptr(slv, dlv.type);
    const bool   waited  = write_wakes(dlv);
    llvm::Value* changed = nullptr;
    if (waited) {
        changed = entry_alloca(b_.getInt1Ty(), "aggcopy.changed");
        b_.CreateStore(b_.getFalse(), changed);
    }
    const Ref type = copied_type(info, dlv);
    if (has_heap_leaf(type)) {
        emit_agg_deep_copy(type, dst, src, { .at = at, .changed = changed });
    } else if (needs_agg_storage(type) || !is_agg_abi(type)) {
        emit_agg_bytes_copy(dst, src, storage_.extent(type), changed);
    } else {
        const Extent leaf = storage_.extent(leaf_type(dlv.type));
        emit_agg_bytes_copy(dst, src, { array_leaf_count(info.type) * leaf.bytes, leaf.align }, changed);
    }
    vcd_touch_lvalue(dlv, array_leaf_count(info.type));
    if (!waited) {
        return;
    }
    // Wake only on change to avoid an unsettled feedback delta wave.
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* wake = llvm::BasicBlock::Create(ctx_, "aggcopy.wake", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "aggcopy.cont", fn);
    b_.CreateCondBr(b_.CreateLoad(b_.getInt1Ty(), changed), wake, cont);
    b_.SetInsertPoint(wake);
    notify_container_mutation(dlv);
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

} // namespace clotho::ir::backend
