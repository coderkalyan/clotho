
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

uint32_t Emitter::gc_frame_off(unsigned field) {
    assert(field < gc_frame_ty()->getNumElements() && "a frame field index is in range");
    const auto* sl = env_->llmod.getDataLayout().getStructLayout(gc_frame_ty());
    return static_cast<uint32_t>(sl->getElementOffset(field));
}

// Validated against rt_gc_mutator_bytes() at startup.
int32_t Emitter::gc_mutator_bytes() {
    const uint64_t sz = env_->llmod.getDataLayout().getTypeAllocSize(gc_mutator_ty());
    assert(sz >= sizeof(void*) && "the mutator holds at least one field");
    assert(sz % sizeof(void*) == 0 && "a pointer-bearing LP64 struct is word-sized");
    return static_cast<int32_t>(sz);
}

uint32_t Emitter::gc_mut_off(GcMutField f) {
    const auto     idx = static_cast<unsigned>(f);
    const auto&    dl  = env_->llmod.getDataLayout();
    const uint64_t off = dl.getStructLayout(gc_mutator_ty())->getElementOffset(idx);
    [[maybe_unused]] const uint64_t w =
      dl.getTypeStoreSize(gc_mutator_ty()->getElementType(idx));
    assert(off % w == 0 && "a mutator field is naturally aligned");
    assert(off + w <= static_cast<uint64_t>(gc_mutator_bytes()) &&
           "a mutator field lies inside the mutator context");
    return static_cast<uint32_t>(off);
}

// `cursor` is field 0, so its address is the mutator pointer itself.
llvm::Value* BodyEmitter::gc_mut_ptr(GcMutField f, const char* nm) {
    llvm::Value*   mut = gc_mutator_cur();
    const uint32_t off = gc_mut_off(f);
    assert(mut != nullptr && "the mutator pointer is hoisted before any field access");
    assert((f != GcMutField::Cursor || off == 0) &&
           "the cursor heads the mutator, so its address is the mutator pointer");
    return b_.CreateConstInBoundsGEP1_32(b_.getInt8Ty(), mut, off, nm);
}

// Validated by rt_gc_init.
int32_t Emitter::gc_mutator_request_offset() {
    const uint32_t off = gc_mut_off(GcMutField::Request);
    assert(off % sizeof(uint32_t) == 0 && "the request flag is a naturally aligned i32");
    return static_cast<int32_t>(off);
}

// Empty list yields null (paired with a zero count).
llvm::Constant* Emitter::gc_offsets_global(const std::vector<uint32_t>& offsets, const std::string& nm) {
    if (offsets.empty()) {
        return llvm::Constant::getNullValue(raw_ptr_ty());
    }
    std::vector<llvm::Constant*> words;
    words.reserve(offsets.size());
    for (const uint32_t off : offsets) {
        words.push_back(b_.getInt32(off));
    }
    assert(words.size() == offsets.size() && "every offset became one word");
    auto* arr_ty = llvm::ArrayType::get(b_.getInt32Ty(), words.size());
    assert(arr_ty->getNumElements() == offsets.size() && "the array length is the count");
    return new llvm::GlobalVariable(env_->llmod, arr_ty, /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage,
                                    llvm::ConstantArray::get(arr_ty, words), nm);
}

// LRM 7.8.3. Serialized layout (not storage layout): the bytes rt_key_encode makes of the
// table collect_key_fields builds for the same type, arm for arm.
bool Emitter::key_shape(Ref type, std::vector<uint32_t>& out, size_t& last_skip) {
    static constexpr size_t npos = ~size_t{ 0 };
    const auto skip = [&](uint32_t bytes) {
        if (last_skip != npos) {
            out[last_skip + 1] += bytes;
            return;
        }
        last_skip = out.size();
        out.push_back(rt_key_skip);
        out.push_back(bytes);
    };
    const auto body_of = [&](Ref inner, std::vector<uint32_t>& body) {
        size_t none = npos;
        return key_shape(inner, body, none);
    };
    const auto words = [](const std::vector<uint32_t>& v) { return static_cast<uint32_t>(v.size()); };
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        bool handle = false;
        for (const Field& f : mod_.pool.struct_fields(t.fields_id)) {
            handle = key_shape(f.type, out, last_skip) || handle;
        }
        return handle;
    }
    if (t.kind == Type::Kind::UnpackedArray) {
        std::vector<uint32_t> body;
        const bool            handle = body_of(t.element, body);
        if (body.size() == 2 && body[0] == rt_key_skip) {
            skip(array_dim(t) * body[1]);
            return false;
        }
        out.insert(out.end(), { rt_key_rep, array_dim(t), words(body) });
        out.insert(out.end(), body.begin(), body.end());
        last_skip = npos;
        return handle;
    }
    if (t.kind == Type::Kind::String) {
        out.push_back(rt_key_string);
        last_skip = npos;
        return false;
    }
    if (t.kind == Type::Kind::Queue || t.kind == Type::Kind::DynArray) {
        std::vector<uint32_t> body;
        const bool            handle = body_of(t.element, body);
        out.insert(out.end(), { rt_key_seq, words(body) });
        out.insert(out.end(), body.begin(), body.end());
        last_skip = npos;
        return handle;
    }
    if (t.kind == Type::Kind::Assoc) {
        const std::vector<uint32_t> key = assoc_key_shape(type);
        std::vector<uint32_t>       value;
        const bool                  handle = body_of(t.element, value);
        out.insert(out.end(), { rt_key_map, words(key), words(value) });
        out.insert(out.end(), key.begin(), key.end());
        out.insert(out.end(), value.begin(), value.end());
        last_skip = npos;
        return handle || !key.empty();
    }
    if (types::is_object_handle(mod_.pool, type)) {
        // Big-endian 64-bit object identity number.
        assert(agg_key_bytes(type) == 8 && "a handle normalizes to 8 key bytes");
        out.push_back(rt_key_handle);
        last_skip = npos;
        return true;
    }
    skip(agg_key_bytes(type));
    return false;
}

// LRM 8.3, 8.16, 8.20. Field 0 is always the descriptor pointer so prefix layout
// and upcasts stay uniform across every hierarchy.
uint32_t Emitter::class_header_words(Ref class_ref) const {
    const Type& t = std::get<Type>(mod_.pool.get(class_ref));
    return t.kind == Type::Kind::Class ? 1u : 0u;
}

llvm::StructType* DesignEmitter::class_body_ty(Ref class_ref) {
    const auto key = static_cast<uint32_t>(class_ref);
    if (const auto it = decls_.class_body_ty.find(key); it != decls_.class_body_ty.end()) {
        return it->second;
    }
    const Type&              t = std::get<Type>(mod_.pool.get(class_ref));
    std::vector<llvm::Type*> fields;
    fields.push_back(raw_ptr_ty());
    for (const Field& f : mod_.pool.struct_fields(t.fields_id)) {
        fields.push_back(agg_storage_ty(f.type));
    }
    auto* st              = llvm::StructType::create(ctx_, fields, "clotho.class.body");
    decls_.class_body_ty[key]   = st;
    return st;
}

// LRM 8.26. The object header points at vtable slot 0; display, trace map, interface
// bitmap, and interface method table sit at constant negative offsets from the vptr.
llvm::StructType* Emitter::class_desc_ty(size_t slots) {
    auto* display = llvm::ArrayType::get(b_.getInt32Ty(), kMaxClassDepth);
    auto* vtable  = llvm::ArrayType::get(raw_ptr_ty(), slots);
    if (mod_.iface_count == 0) {
        return llvm::StructType::get(ctx_, { raw_ptr_ty(), display, vtable });
    }
    auto* islots = llvm::ArrayType::get(raw_ptr_ty(), mod_.iface_slot_count);
    auto* impl   = llvm::ArrayType::get(b_.getInt64Ty(), iface_bitmap_words());
    return llvm::StructType::get(ctx_, { islots, impl, raw_ptr_ty(), display, vtable });
}

uint32_t Emitter::iface_bitmap_words() const {
    return (mod_.iface_count + 63) / 64;
}

unsigned Emitter::desc_map_field() const {
    return mod_.iface_count == 0 ? 0 : 2;
}

unsigned Emitter::desc_vtable_field() const {
    return mod_.iface_count == 0 ? 2 : 4;
}

int64_t Emitter::desc_field_vptr_offset(unsigned field) {
    auto*       ty = class_desc_ty(/*slots=*/1);
    const auto* sl = env_->llmod.getDataLayout().getStructLayout(ty);
    return static_cast<int64_t>(sl->getElementOffset(field)) -
           static_cast<int64_t>(sl->getElementOffset(desc_vtable_field()));
}

// Validated by rt_gc_init.
int32_t Emitter::gc_map_vptr_offset() {
    const int64_t off = desc_field_vptr_offset(desc_map_field());
    assert(off < 0 && "the map pointer sits below the vptr");
    return static_cast<int32_t>(off);
}

llvm::GlobalVariable* DesignEmitter::class_desc_global(Ref class_ref) {
    const std::string nm = "clotho.classdesc." + std::to_string(static_cast<uint32_t>(class_ref));
    if (auto* g = env_->llmod.getNamedGlobal(nm)) {
        return g;
    }
    const ClassDesc* cd = mod_.class_desc(class_ref);
    if (cd == nullptr) {
        throw BackendError{ "internal: class without a descriptor" };
    }
    std::vector<llvm::Constant*> entries;
    entries.reserve(cd->slots.size());
    for (const FunctionId fid : cd->slots) {
        entries.push_back(vtable_entry(fid));
    }
    std::vector<llvm::Constant*> disp(kMaxClassDepth, b_.getInt32(0));
    uint32_t depth = class_depth(class_ref);
    for (Ref k = class_ref; k != Ref::Invalid; k = std::get<Type>(mod_.pool.get(k)).element) {
        const ClassDesc* anc = mod_.class_desc(k);
        if (anc == nullptr) {
            throw BackendError{ "internal: class without a descriptor" };
        }
        disp[depth--] = b_.getInt32(anc->type_id);
    }
    auto*                        ty = class_desc_ty(entries.size());
    std::vector<llvm::Constant*> init_fields;
    if (mod_.iface_count != 0) {
        // LRM 8.26. Padded to the design-wide extent so offsets are constant.
        std::vector<llvm::Constant*> islots;
        islots.reserve(mod_.iface_slot_count);
        for (uint32_t i = 0; i < mod_.iface_slot_count; ++i) {
            if (i < cd->iface_slots.size()) {
                islots.push_back(vtable_entry(cd->iface_slots[i]));
            } else if (mod_.iface_unreachable.has_value()) {
                islots.push_back(vtable_entry(*mod_.iface_unreachable));
            } else {
                // LRM 8.4.
                islots.push_back(llvm::Constant::getNullValue(raw_ptr_ty()));
            }
        }
        init_fields.push_back(
          llvm::ConstantArray::get(llvm::ArrayType::get(raw_ptr_ty(), mod_.iface_slot_count), islots));
        std::vector<uint64_t> words(iface_bitmap_words(), 0);
        for (const uint32_t id : cd->iface_ids) {
            words[id / 64] |= uint64_t{ 1 } << (id % 64);
        }
        std::vector<llvm::Constant*> bits;
        bits.reserve(words.size());
        for (const uint64_t w : words) {
            bits.push_back(b_.getInt64(w));
        }
        init_fields.push_back(
          llvm::ConstantArray::get(llvm::ArrayType::get(b_.getInt64Ty(), words.size()), bits));
    }
    init_fields.push_back(class_gc_map_global(class_ref));
    init_fields.push_back(
      llvm::ConstantArray::get(llvm::ArrayType::get(b_.getInt32Ty(), kMaxClassDepth), disp));
    init_fields.push_back(
      llvm::ConstantArray::get(llvm::ArrayType::get(raw_ptr_ty(), entries.size()), entries));
    auto* init = llvm::ConstantStruct::get(ty, init_fields);
    return new llvm::GlobalVariable(
      env_->llmod, ty, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init, nm);
}

uint32_t Emitter::class_depth(Ref class_ref) const {
    uint32_t d = 0;
    for (Ref k = std::get<Type>(mod_.pool.get(class_ref)).element; k != Ref::Invalid;
         k     = std::get<Type>(mod_.pool.get(k)).element) {
        ++d;
    }
    return d;
}

llvm::Constant* DesignEmitter::class_vptr(Ref class_ref) {
    llvm::GlobalVariable* g = class_desc_global(class_ref);
    return llvm::ConstantExpr::getGetElementPtr(
      g->getValueType(), g,
      std::array<llvm::Constant*, 3>{ b_.getInt32(0), b_.getInt32(desc_vtable_field()), b_.getInt32(0) });
}

// Zeroed sentinel descriptor so `$cast` on a null handle stays branch-free.
llvm::Constant* Emitter::null_object_global() {
    if (auto* g = env_->llmod.getNamedGlobal("clotho.nullobj")) {
        return g;
    }
    llvm::Constant* past = nullptr;
    if (mod_.iface_count == 0) {
        auto* disp_ty = llvm::ArrayType::get(b_.getInt32Ty(), kMaxClassDepth);
        auto* disp    = new llvm::GlobalVariable(env_->llmod,
                                                 disp_ty,
                                                 /*isConstant=*/true,
                                                 llvm::GlobalValue::PrivateLinkage,
                                                 llvm::ConstantAggregateZero::get(disp_ty),
                                                 "clotho.nulldisplay");
        past          = llvm::ConstantExpr::getGetElementPtr(
          disp_ty, disp, std::array<llvm::Constant*, 2>{ b_.getInt32(0), b_.getInt32(kMaxClassDepth) });
    } else {
        auto* desc_ty = class_desc_ty(/*slots=*/0);
        auto* desc    = new llvm::GlobalVariable(env_->llmod,
                                                 desc_ty,
                                                 /*isConstant=*/true,
                                                 llvm::GlobalValue::PrivateLinkage,
                                                 llvm::ConstantAggregateZero::get(desc_ty),
                                                 "clotho.nulldesc");
        past          = llvm::ConstantExpr::getGetElementPtr(
          desc_ty,
          desc,
          std::array<llvm::Constant*, 3>{ b_.getInt32(0), b_.getInt32(desc_vtable_field()), b_.getInt32(0) });
    }
    return new llvm::GlobalVariable(
      env_->llmod, raw_ptr_ty(), /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, past, "clotho.nullobj");
}

// Offsets are from the handle (object body base).
std::vector<uint32_t> DesignEmitter::class_handle_offsets(Ref class_ref) {
    const Type& t = std::get<Type>(mod_.pool.get(class_ref));
    assert(t.kind == Type::Kind::Class && "a trace map describes a class body");
    auto*                 body = class_body_ty(class_ref);
    const auto*           bl   = env_->llmod.getDataLayout().getStructLayout(body);
    const uint32_t        hdr  = class_header_words(class_ref);
    std::vector<uint32_t> out;
    // LRM 8.30. Weak referents are omitted here and stored in rt_gc_map::weak_referent.
    const WeakClass* weak = mod_.weak_class(class_ref);
    uint32_t         f    = 0;
    for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
        if (weak == nullptr || weak->referent_field != f) {
            collect_class_handles(fld.type, bl->getElementOffset(hdr + f), body->getElementType(hdr + f), out);
        }
        ++f;
    }
    // Sorted ascending for a forward scan and stable output.
    std::ranges::sort(out);
    assert(std::ranges::adjacent_find(out) == out.end() && "a handle word was listed twice");
    assert((out.empty() ||
            out.back() + 8 <= env_->llmod.getDataLayout().getTypeAllocSize(body)) &&
           "a handle offset landed outside the class body");
    return out;
}

// Class-property containers are not roots; they are traced only through this table.
// Gated per property on has_heap_leaf so `nleaves > 0` implies a non-null `finalize`.
std::vector<llvm::Constant*> DesignEmitter::class_elem_leaves(Ref class_ref) {
    const Type& t = std::get<Type>(mod_.pool.get(class_ref));
    assert(t.kind == Type::Kind::Class && "a trace map describes a class body");
    const auto                   flds = mod_.pool.struct_fields(t.fields_id);
    auto*                        body = class_body_ty(class_ref);
    const auto*                  bl   = env_->llmod.getDataLayout().getStructLayout(body);
    const uint32_t               hdr  = class_header_words(class_ref);
    std::vector<llvm::Constant*> out;
    uint32_t                     f = 0;
    for (const Field& fld : flds) {
        const uint32_t idx = hdr + f++;
        if (!has_heap_leaf(fld.type)) {
            continue; // owns no heap: no leaf here, and no finalizer walk either
        }
        collect_elem_leaves(fld.type, bl->getElementOffset(idx),
                            body->getElementType(idx), out);
    }
    assert(f == flds.size() && "every property was visited exactly once");
    assert((out.empty() ||
            std::ranges::any_of(flds, [&](const Field& p) { return has_heap_leaf(p.type); })) &&
           "a traced leaf implies the has_heap_leaf property class_finalizer_fn needs");
    return out;
}

// Runs during collection: must not allocate and must not store a class handle.
llvm::Constant* BodyEmitter::class_finalizer_fn(Ref class_ref) {
    const Type& t = std::get<Type>(mod_.pool.get(class_ref));
    const std::string nm = "clotho.classfini." + std::to_string(static_cast<uint32_t>(class_ref));
    if (auto* g = env_->llmod.getFunction(nm)) {
        return g;
    }
    const auto flds = mod_.pool.struct_fields(t.fields_id);
    const bool managed =
      std::ranges::any_of(flds, [&](const Field& f) { return has_heap_leaf(f.type); });
    const bool process = mod_.is_process_class(class_ref);
    if (!managed && !process) {
        return llvm::Constant::getNullValue(raw_ptr_ty());
    }
    auto* fnty = llvm::FunctionType::get(b_.getVoidTy(), { raw_ptr_ty() }, false);
    auto* fn   = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, nm, env_->llmod);
    fn->addParamAttr(0, llvm::Attribute::NoAlias);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn));
    llvm::Type*    root_ty = design_.class_body_ty(class_ref);
    llvm::Value*   body    = fn->getArg(0);
    const uint32_t hdr     = class_header_words(class_ref);
    uint32_t       f       = 0;
    if (process) {
        // Block pointer stored as a 2-state word so the collector never follows it.
        llvm::Value* w = b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(root_ty, body, hdr));
        b_.CreateCall(RUNTIME_FN(rt_proc_obj_release), { b_.CreateIntToPtr(w, raw_ptr_ty()), body });
    }
    for (const Field& fld : flds) {
        const uint32_t idx = hdr + f++;
        if (!has_heap_leaf(fld.type)) {
            continue; // a plane-only property owns nothing; emit no walk
        }
        std::vector<llvm::Value*> path{ b_.getInt32(idx) };
        emit_agg_deinit(fld.type, body, path, root_ty);
    }
    b_.CreateRetVoid();
    assert(f == flds.size() && "every property was visited exactly once");
    return fn;
}

llvm::Constant* DesignEmitter::class_gc_map_global(Ref class_ref) {
    const std::string nm = "clotho.classgc." + std::to_string(static_cast<uint32_t>(class_ref));
    if (auto* g = env_->llmod.getNamedGlobal(nm)) {
        return g;
    }
    const std::vector<uint32_t>        offsets = class_handle_offsets(class_ref);
    const std::vector<llvm::Constant*> leaves  = class_elem_leaves(class_ref);
    llvm::Constant* leaf_arr = llvm::Constant::getNullValue(raw_ptr_ty());
    if (!leaves.empty()) {
        auto* arr_ty = llvm::ArrayType::get(elem_leaf_ty(), leaves.size());
        leaf_arr     = new llvm::GlobalVariable(env_->llmod, arr_ty, /*isConstant=*/true,
                                                llvm::GlobalValue::PrivateLinkage,
                                                llvm::ConstantArray::get(arr_ty, leaves),
                                                nm + ".leaves");
    }
    assert((leaves.empty() == llvm::isa<llvm::ConstantPointerNull>(leaf_arr)) &&
           "a zero leaf count pairs with a null leaf pointer");
    const uint64_t size = gc_object_bytes(class_ref);
    // LRM 8.30. Offset 0 means none (offset 0 is the vptr).
    uint32_t        weak_referent = 0;
    uint32_t        weak_notify   = 0;
    llvm::Constant* weak_shared   = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    if (const WeakClass* weak = mod_.weak_class(class_ref); weak != nullptr) {
        const auto*    sl      = env_->llmod.getDataLayout().getStructLayout(class_body_ty(class_ref));
        const uint32_t hdr     = class_header_words(class_ref);
        weak_referent          = static_cast<uint32_t>(sl->getElementOffset(hdr + weak->referent_field));
        const ChangeNotify* cn = mod_.change_notify(class_ref, weak->referent_field);
        if (cn != nullptr && cn->field[static_cast<uint32_t>(Edge::Any)] != kNoNotify) {
            weak_notify =
              static_cast<uint32_t>(sl->getElementOffset(hdr + cn->field[static_cast<uint32_t>(Edge::Any)]));
        }
        if (cn != nullptr && cn->shared != kNoNotify) {
            weak_shared = chg_shared_slot(cn->shared);
        }
        assert(weak_referent != 0 && "the referent follows the vptr");
    }
    auto* init = llvm::ConstantStruct::get(gc_map_ty(),
                                           { b_.getInt64(size),
                                             b_.getInt32(static_cast<uint32_t>(offsets.size())),
                                             b_.getInt32(static_cast<uint32_t>(leaves.size())),
                                             gc_offsets_global(offsets, nm + ".handles"),
                                             leaf_arr,
                                             BodyEmitter(*this).class_finalizer_fn(class_ref),
                                             b_.getInt32(weak_referent),
                                             b_.getInt32(weak_notify),
                                             weak_shared });
    return new llvm::GlobalVariable(env_->llmod, gc_map_ty(), /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage, init, nm);
}

// Rounded up to the heap granule; shared by ClassNew and rt_gc_map::size.
uint64_t DesignEmitter::gc_object_bytes(Ref class_ref) {
    const uint64_t body_bytes =
      env_->llmod.getDataLayout().getTypeAllocSize(class_body_ty(class_ref));
    const uint64_t size = (body_bytes + RT_GC_ALIGN - 1) & ~(uint64_t{ RT_GC_ALIGN } - 1);
    assert(size >= body_bytes && "object size must cover the body");
    assert(size % RT_GC_ALIGN == 0 && "object size must be heap-aligned");
    return size;
}

// Container handles are boundaries (do not descend into elements).
// Shared by state roots and frame add/remove so they cannot disagree.
void DesignEmitter::collect_gc_containers(Ref type, uint64_t base, llvm::Type* storage, std::vector<GcContainer>& out) {
    assert(storage != nullptr && "a storage mirror is required to read offsets");
    [[maybe_unused]] static constexpr uint32_t kWalkStepsMax = 1u << 24;
    struct Node {
        Ref         type;
        uint64_t    base;
        llvm::Type* storage;
    };
    const llvm::DataLayout&   dl = env_->llmod.getDataLayout();
    std::vector<Node>         work{ { type, base, storage } };
    [[maybe_unused]] uint32_t steps = 0;
    while (!work.empty()) {
        ++steps;
        assert(steps < kWalkStepsMax && "container storage walk did not converge");
        const Node n = work.back();
        work.pop_back();
        const Type& t = std::get<Type>(mod_.pool.get(n.type));
        if (types::is_container(mod_.pool, n.type)) {
            if (queries_->reaches_class_handle(n.type)) {
                out.push_back({ n.base, n.type });
            }
            continue; // a boundary either way: never descend into its elements
        }
        if (t.kind == Type::Kind::UnpackedArray) {
            auto*          arr    = llvm::cast<llvm::ArrayType>(n.storage);
            llvm::Type*    et     = arr->getElementType();
            const uint64_t stride = dl.getTypeAllocSize(et);
            for (uint64_t k = 0; k < arr->getNumElements(); ++k) {
                work.push_back({ t.element, n.base + k * stride, et });
            }
            continue;
        }
        if (t.kind == Type::Kind::Struct && !t.is_packed) {
            auto*       st = llvm::cast<llvm::StructType>(n.storage);
            const auto* sl = dl.getStructLayout(st);
            uint32_t    f  = 0;
            for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
                work.push_back({ fld.type, n.base + sl->getElementOffset(f),
                                 st->getElementType(f) });
                ++f;
            }
        }
    }
}

// Shared by rt_gc_container::kind and rt_elem_ops::kind so they match.
uint32_t Emitter::gc_container_kind(Ref container_type) {
    const Type& t = std::get<Type>(mod_.pool.get(container_type));
    assert(types::is_container(mod_.pool, container_type) &&
           "only a container has an rt_elem container kind");
    if (t.kind == Type::Kind::DynArray) {
        return 2;
    }
    if (t.kind == Type::Kind::Queue) {
        return 3;
    }
    assert(t.kind == Type::Kind::Assoc && "a container is a dynarr, queue or assoc");
    return 5;
}

void BodyEmitter::emit_gc_container_roots(GcRootOp op, Ref type, llvm::Value* base, llvm::Type* storage) {
    assert(base != nullptr && "a container root needs its storage address");
    std::vector<GcContainer> found;
    design_.collect_gc_containers(type, 0, storage, found);
    for (const GcContainer& c : found) {
        llvm::Value* ptr = b_.CreateConstInBoundsGEP1_64(b_.getInt8Ty(), base, c.offset);
        if (op == GcRootOp::Remove) {
            b_.CreateCall(RUNTIME_FN(rt_gc_container_remove), { ptr });
            continue;
        }
        b_.CreateCall(RUNTIME_FN(rt_gc_container_add),
                      { ptr, b_.getInt32(gc_container_kind(c.type)), design_.elem_ops_for(c.type) });
    }
}

// Static class properties are ordinary SignalSlots and covered here.
// NBA shadows are registered as conservatively scanned ranges.
void BodyEmitter::emit_rows(const std::vector<llvm::Constant*>& rows, llvm::Type* row_ty, const char* name,
                        llvm::function_ref<void(llvm::Value* row)> body) {
    if (rows.empty()) {
        return;
    }
    auto* i32    = b_.getInt32Ty();
    auto* arr_ty = llvm::ArrayType::get(row_ty, rows.size());
    auto* table  = new llvm::GlobalVariable(env_->llmod, arr_ty, /*isConstant=*/true,
                                            llvm::GlobalValue::PrivateLinkage,
                                            llvm::ConstantArray::get(arr_ty, rows), name);
    auto* fn     = b_.GetInsertBlock()->getParent();
    auto* head   = llvm::BasicBlock::Create(ctx_, "rows.head", fn);
    auto* each   = llvm::BasicBlock::Create(ctx_, "rows.body", fn);
    auto* done   = llvm::BasicBlock::Create(ctx_, "rows.done", fn);
    auto* entry  = b_.GetInsertBlock();
    b_.CreateBr(head);
    b_.SetInsertPoint(head);
    auto* idx = b_.CreatePHI(i32, 2);
    idx->addIncoming(b_.getInt32(0), entry);
    b_.CreateCondBr(b_.CreateICmpULT(idx, b_.getInt32(static_cast<uint32_t>(rows.size()))), each, done);
    b_.SetInsertPoint(each);
    body(b_.CreateInBoundsGEP(arr_ty, table, { b_.getInt32(0), idx }));
    idx->addIncoming(b_.CreateAdd(idx, b_.getInt32(1)), b_.GetInsertBlock());
    b_.CreateBr(head);
    b_.SetInsertPoint(done);
}

void BodyEmitter::emit_gc_root_tables() {
    const llvm::DataLayout& dl = env_->llmod.getDataLayout();
    std::vector<std::vector<uint32_t>>    by_region(design_.anchors_.size() + 1);
    std::vector<std::vector<GcContainer>> cont_by_region(design_.anchors_.size() + 1);
    const size_t root_region = design_.anchors_.size();
    for (const SignalSlot& s : design_.slots_) {
        if (design_.slot_dropped(s)) {
            continue;
        }
        const size_t region = s.anchor == SignalSlot::no_anchor ? root_region : s.anchor;
        assert(region < by_region.size() && "a slot named a region that does not exist");
        llvm::Type* owner = region == root_region ? design_.state_ty_ : design_.anchors_[s.anchor].ty;
        std::vector<llvm::Value*> idx{ b_.getInt32(0) };
        for (const uint32_t f : s.path) {
            idx.push_back(b_.getInt32(f));
        }
        const int64_t off = dl.getIndexedOffsetInType(owner, idx);
        assert(off >= 0 && "a signal cannot sit before its own state buffer");
        signal_handle_offsets(s, static_cast<uint64_t>(off), by_region[region]);
        const size_t first_container = cont_by_region[region].size();
        design_.signal_gc_containers(s, static_cast<uint64_t>(off), cont_by_region[region]);
        for (size_t k = first_container; k < cont_by_region[region].size(); ++k) {
            GcContainer& c = cont_by_region[region][k];
            assert(s.cflag_base != SignalSlot::no_flags && "a signal that holds a container has flag bytes");
            c.flag = s.cflag_base + static_cast<uint32_t>((c.offset - static_cast<uint64_t>(off)) >> RT_GC_CFLAG_SHIFT);
        }
    }
    auto*                        ptr     = raw_ptr_ty();
    uint32_t                     emitted = 0;
    std::vector<llvm::Constant*> root_rows;
    for (size_t r = 0; r < by_region.size(); ++r) {
        const uint32_t cards = r == root_region ? design_.root_cards_field_ : design_.anchors_[r].cards_field;
        const uint32_t flags = r == root_region ? design_.root_flags_field_ : design_.anchors_[r].flags_field;
        if (cards == Anchor::no_cards) {
            assert(by_region[r].empty() && cont_by_region[r].empty() &&
                   "a region with a handle slot or container has card bytes");
            continue; // a region that cannot hold a class handle needs no table
        }
        assert((flags != Anchor::no_flags) == !cont_by_region[r].empty() &&
               "a region has flag bytes exactly when it holds a container of handles");
        llvm::Constant* base =
          r == root_region ? design_.sym(design_.state_global_) : design_.sym(design_.anchors_[r].state_gv);
        llvm::StructType* owner = r == root_region ? design_.state_ty_ : design_.anchors_[r].ty;
        std::sort(by_region[r].begin(), by_region[r].end());
        std::sort(cont_by_region[r].begin(), cont_by_region[r].end(), [](const GcContainer& a, const GcContainer& b) {
            return a.offset < b.offset;
        });
        root_rows.push_back(design_.gc_roots_global(base, by_region[r], cont_by_region[r], emitted++, owner, cards, flags));
    }
    assert(emitted <= by_region.size() && "one table per region at most");
    emit_rows(root_rows, ptr, "clotho.gcroots.regions", [&](llvm::Value* row) {
        b_.CreateCall(RUNTIME_FN(rt_gc_roots_add), { b_.CreateLoad(ptr, row) });
    });
    std::vector<bool> shadow_roots(design_.anchors_.size() + 1, false);
    for (const SignalSlot& s : design_.slots_) {
        if (s.nba && design_.queries_->reaches_class_handle(s.ir_type)) {
            shadow_roots[s.anchor == SignalSlot::no_anchor ? root_region : s.anchor] = true;
        }
    }
    auto* const                  range_ty = llvm::StructType::get(ctx_, { ptr, b_.getInt64Ty() });
    std::vector<llvm::Constant*> shadow_rows;
    for (size_t r = 0; r < shadow_roots.size(); ++r) {
        llvm::GlobalVariable* shadow = r == root_region ? design_.shadow_global_ : design_.anchors_[r].shadow_gv;
        if (!shadow_roots[r] || shadow == nullptr) {
            continue; // no handle staged here, or only through deferred records, which are roots
        }
        shadow_rows.push_back(llvm::ConstantStruct::get(
          range_ty, { design_.sym(shadow), b_.getInt64(dl.getTypeAllocSize(shadow->getValueType())) }));
    }
    emit_rows(shadow_rows, range_ty, "clotho.gcshadows.regions", [&](llvm::Value* row) {
        b_.CreateCall(RUNTIME_FN(rt_gc_range_add),
                      { b_.CreateLoad(ptr, b_.CreateStructGEP(range_ty, row, 0)),
                        b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(range_ty, row, 1)) });
    });
    emit_gc_nba_queues();
}

// NBA staging queues indexed as arrays, then aggregates, then whole containers.
void BodyEmitter::emit_gc_nba_queues() {
    const llvm::DataLayout& dl = env_->llmod.getDataLayout();
    const auto stride_of = [&](llvm::StructType* rt) {
        return b_.getInt32(static_cast<uint32_t>(dl.getTypeAllocSize(rt)));
    };
    for (const Signal sig : design_.array_nba_sigs_) {
        const SignalSlot& s = design_.slot_of(sig);
        if (design_.queries_->reaches_class_handle(s.ir_type)) {
            b_.CreateCall(RUNTIME_FN(rt_gc_nba_words_add), { b_.getInt32(design_.arr_idx(sig)), stride_of(arr_rec_ty(s)) });
        }
    }
    for (const Signal sig : design_.agg_nba_sigs_) {
        const SignalSlot& s = design_.slot_of(sig);
        if (design_.agg_rec_rooted(s)) {
            b_.CreateCall(RUNTIME_FN(rt_gc_nba_words_add), { b_.getInt32(design_.agg_buf_idx(sig)), stride_of(design_.agg_rec_ty(s)) });
        }
    }
    for (const Signal sig : design_.handle_nba_sigs_) {
        const Ref type = design_.handle_nba_types_[design_.handle_nba_slot(sig)];
        if (!design_.queries_->reaches_class_handle(type)) {
            continue;
        }
        llvm::StructType* rt     = design_.handle_rec_ty(sig);
        const uint32_t    offset = static_cast<uint32_t>(dl.getStructLayout(rt)->getElementOffset(1));
        b_.CreateCall(RUNTIME_FN(rt_gc_nba_container_add),
                      { b_.getInt32(design_.handle_buf_idx(sig)), stride_of(rt), b_.getInt32(offset),
                        b_.getInt32(gc_container_kind(type)), design_.elem_ops_for(type) });
    }
}

void Emitter::signal_handle_offsets(const SignalSlot& s, uint64_t base, std::vector<uint32_t>& out) {
    if (s.is_agg) {
        collect_class_handles(s.ir_type, base, s.storage_ty, out);
        return;
    }
    // An array's leaves are packed whatever its dimensions, so walk leaf type and stride directly.
    [[maybe_unused]] static constexpr uint32_t kArrayDepthMax = 64;
    Ref                       leaf           = s.ir_type;
    [[maybe_unused]] uint32_t depth          = 0;
    while (std::get<Type>(mod_.pool.get(leaf)).kind == Type::Kind::UnpackedArray) {
        ++depth;
        assert(depth < kArrayDepthMax && "unpacked array nesting did not bottom out");
        leaf = std::get<Type>(mod_.pool.get(leaf)).element;
    }
    if (!types::is_object_handle(mod_.pool, leaf)) {
        return;
    }
    assert(s.slot_ty != nullptr && "a handle slot has a leaf slot type");
    const uint64_t stride = env_->llmod.getDataLayout().getTypeAllocSize(s.slot_ty);
    const uint32_t n      = s.is_array ? s.elem_count : 1u;
    for (uint32_t k = 0; k < n; ++k) {
        out.push_back(static_cast<uint32_t>(base + k * stride));
    }
}

void DesignEmitter::signal_gc_containers(const SignalSlot& s, uint64_t base, std::vector<GcContainer>& out) {
    assert(s.ir_type != Ref::Invalid && "every slot carries its interned IR type");
    if (s.is_agg) {
        collect_gc_containers(s.ir_type, base, s.storage_ty, out);
        return;
    }
    if (!types::is_container(mod_.pool, s.ir_type)) {
        return; // a plane, string or memory slot owns no container
    }
    assert((s.is_dynarr || s.is_queue || s.is_assoc) &&
           "a container-typed slot is classified as one");
    if (queries_->reaches_class_handle(s.ir_type)) {
        out.push_back({ base, s.ir_type });
    }
}

llvm::Constant* DesignEmitter::gc_roots_global(llvm::Constant*                 base,
                                         const std::vector<uint32_t>&    offsets,
                                         const std::vector<GcContainer>& containers,
                                         uint32_t                        index,
                                         llvm::StructType*               owner,
                                         uint32_t                        cards_field,
                                         uint32_t                        flags_field) {
    assert(std::is_sorted(offsets.begin(), offsets.end()) && "a root table's offsets ascend");
    const llvm::DataLayout&   dl    = env_->llmod.getDataLayout();
    const llvm::StructLayout* sl    = dl.getStructLayout(owner);
    const std::string         nm    = "clotho.gcroots." + std::to_string(index);
    llvm::Constant*           arr   = gc_offsets_global(offsets, nm + ".offsets");
    const uint64_t            cards = sl->getElementOffset(cards_field);
    uint64_t                  bytes = cards + dl.getTypeAllocSize(owner->getElementType(cards_field));
    uint64_t                  flags = 0;
    if (flags_field != Anchor::no_flags) {
        flags = sl->getElementOffset(flags_field);
        assert(flags == bytes && "the flag bytes follow the card bytes");
        bytes = flags + dl.getTypeAllocSize(owner->getElementType(flags_field));
    }
    llvm::Constant* entries = llvm::Constant::getNullValue(raw_ptr_ty());
    if (!containers.empty()) {
        std::vector<llvm::Constant*> rows;
        rows.reserve(containers.size());
        for (const GcContainer& c : containers) {
            rows.push_back(llvm::ConstantStruct::get(gc_container_ty(),
                                                     { b_.getInt64(c.offset),
                                                       b_.getInt32(gc_container_kind(c.type)),
                                                       b_.getInt32(c.flag),
                                                       elem_ops_for(c.type) }));
        }
        auto* arr_ty = llvm::ArrayType::get(gc_container_ty(), rows.size());
        entries      = new llvm::GlobalVariable(env_->llmod,
                                                arr_ty,
                                                /*isConstant=*/true,
                                                llvm::GlobalValue::PrivateLinkage,
                                                llvm::ConstantArray::get(arr_ty, rows),
                                                nm + ".containers");
    }
    auto* init = llvm::ConstantStruct::get(gc_roots_ty(),
                                           { base,
                                             b_.getInt32(static_cast<uint32_t>(offsets.size())),
                                             b_.getInt32(static_cast<uint32_t>(bytes)),
                                             arr,
                                             b_.getInt32(static_cast<uint32_t>(cards)),
                                             b_.getInt32(static_cast<uint32_t>(flags)),
                                             b_.getInt32(static_cast<uint32_t>(containers.size())),
                                             b_.getInt32(0),
                                             entries });
    return new llvm::GlobalVariable(
      env_->llmod, gc_roots_ty(), /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init, nm);
}

llvm::Constant* Emitter::gc_config_global() {
    if (auto* g = env_->llmod.getNamedGlobal("clotho.gc.config")) {
        return g;
    }
    auto* init = llvm::ConstantStruct::get(gc_config_ty(),
                                           { b_.getInt64(config_.gc_nursery_bytes),
                                             b_.getInt64(config_.gc_heap_bytes_max),
                                             b_.getInt32(config_.gc_stress ? 1u : 0u),
                                             b_.getInt32(config_.gc_stats ? 1u : 0u),
                                             b_.getInt32(gc_map_vptr_offset()),
                                             b_.getInt32(gc_mutator_request_offset()),
                                             b_.getInt32(static_cast<uint32_t>(gc_mutator_bytes())),
                                             // 0 defers young/full split to the runtime heuristic. `reserved` pads explicitly to 8 bytes.
                                             b_.getInt32(config_.gc_full_every),
                                             b_.getInt32(0) });
    return new llvm::GlobalVariable(env_->llmod,
                                    gc_config_ty(),
                                    /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage,
                                    init,
                                    "clotho.gc.config");
}

// Alloca must be placed after coro.begin so CoroSplit hoists it into the frame.
// Region is the coroutine's handle for coro.size bytes (not size+align). Branchless using `prev` at field 0.
void BodyEmitter::emit_gc_frame_link(llvm::Value* frame_bytes) {
    assert(frame_bytes != nullptr && "the frame byte count must reach coro.begin");
    // Asserted because the branchless redirect requires `prev` at field 0.
    assert(gc_frame_off(kGcFramePrev) == 0 &&
           "rt_gc_frame::prev is field 0, so a node's address is its prev slot");
    assert(gc_frame_off(kGcFrameRan) == 32 && gc_frame_off(kGcFrameOpen) == 33 &&
           "rt_gc_frame::ran and ::open are the two bytes after `bytes`, as Gc.h lays them out");
    llvm::StructType* nty  = gc_frame_ty();
    llvm::Constant*   null = llvm::Constant::getNullValue(raw_ptr_ty());
    llvm::Value*      node = b_.CreateAlloca(nty, nullptr, "gc_frame");
    coro().gc_frame_node   = node;
    llvm::Value* headp     = gc_mut_ptr(GcMutField::FramesHead, "gc.headp");
    llvm::Value* head      = b_.CreateLoad(raw_ptr_ty(), headp, "gc.head");
    b_.CreateStore(null, b_.CreateStructGEP(nty, node, kGcFramePrev));
    b_.CreateStore(head, b_.CreateStructGEP(nty, node, kGcFrameNext));
    b_.CreateStore(coro().handle, b_.CreateStructGEP(nty, node, kGcFrameBase));
    b_.CreateStore(frame_bytes, b_.CreateStructGEP(nty, node, kGcFrameBytes));
    b_.CreateStore(b_.getInt8(1), b_.CreateStructGEP(nty, node, kGcFrameRan));
    b_.CreateStore(b_.getInt8(0), b_.CreateStructGEP(nty, node, kGcFrameOpen));
    llvm::Value* empty = b_.CreateICmpEQ(head, null, "gc.head.null");
    llvm::Value* oldp  = b_.CreateSelect(empty, headp, head, "gc.oldprevp");
    b_.CreateStore(node, oldp);
    b_.CreateStore(node, headp);
}

// Emitted in coro.cleanup (not coro.free) to cover coro-elided frames.
// Branchless; node's own prev/next are left stale because the frame dies immediately.
void BodyEmitter::emit_gc_frame_unlink() {
    assert(coro().gc_frame_node != nullptr && "every linked frame must unlink exactly once");
    assert(gc_frame_off(kGcFramePrev) == 0 &&
           "rt_gc_frame::prev is field 0, so a node's address is its prev slot");
    llvm::StructType* nty  = gc_frame_ty();
    llvm::Constant*   null = llvm::Constant::getNullValue(raw_ptr_ty());
    llvm::Value*      node  = coro().gc_frame_node;
    llvm::Value* prev  = b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(nty, node, kGcFramePrev),
                                      "gc.prev");
    llvm::Value* next  = b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(nty, node, kGcFrameNext),
                                      "gc.next");
    llvm::Value* headp = gc_mut_ptr(GcMutField::FramesHead, "gc.headp");
    llvm::Value* tail  = b_.CreateICmpEQ(next, null, "gc.tail");
    b_.CreateStore(prev, b_.CreateSelect(tail, node, next, "gc.nextprevp"));
    // Plain (not inbounds) GEP because `prev` may be null on the head path.
    llvm::Value* pnextp =
      b_.CreateConstGEP1_32(b_.getInt8Ty(), prev, gc_frame_off(kGcFrameNext), "gc.prevnextp");
    llvm::Value* was_head = b_.CreateICmpEQ(prev, null, "gc.washead");
    b_.CreateStore(next, b_.CreateSelect(was_head, headp, pnextp, "gc.prevnextp.sel"));
}

// Re-links a parked frame if a safepoint collection retired it.
void BodyEmitter::emit_gc_frame_resumed() {
    if (coro().gc_frame_node == nullptr) {
        return;
    }
    llvm::Function* fn = b_.GetInsertBlock()->getParent();
    assert(llvm::cast<llvm::Instruction>(coro().gc_frame_node)->getFunction() == fn &&
           "the frame node is the one of the coroutine being emitted");
    llvm::StructType* nty = gc_frame_ty();
    llvm::Value*      ran =
      b_.CreateLoad(b_.getInt8Ty(), b_.CreateStructGEP(nty, coro().gc_frame_node, kGcFrameRan), "gc.ran");
    auto*        retired = llvm::BasicBlock::Create(ctx_, "gc.frame.retired", fn);
    auto*        done    = llvm::BasicBlock::Create(ctx_, "gc.frame.resumed", fn);
    llvm::CondBrInst* br = b_.CreateCondBr(b_.CreateICmpEQ(ran, b_.getInt8(0), "gc.retired"), retired, done);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));
    b_.SetInsertPoint(retired);
    auto* call = b_.CreateCall(RUNTIME_FN(rt_gc_frame_ran), { coro().gc_frame_node });
    call->addFnAttr(llvm::Attribute::Cold);
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
}

void BodyEmitter::emit_gc_frame_open(bool open) {
    assert(coro().gc_frame_node != nullptr && "only a registered frame is opened");
    b_.CreateStore(b_.getInt8(open ? 1 : 0), b_.CreateStructGEP(gc_frame_ty(), coro().gc_frame_node, kGcFrameOpen));
}

// Matches rt_gc_alloc's `size <= kLargeObjectBytes` exactly.
bool DesignEmitter::gc_alloc_is_inline(Ref class_ref) {
    const uint64_t size = gc_object_bytes(class_ref);
    assert(size >= sizeof(void*) && "an object holds at least its vptr");
    assert(size % RT_GC_ALIGN == 0 && "an object size is granule-aligned");
    return size <= RT_GC_LARGE_OBJECT_BYTES;
}

llvm::Value* BodyEmitter::emit_gc_meta_ptr(llvm::Value* obj, const char* nm) {
    assert(obj != nullptr && obj->getType()->isPointerTy() && "a metadata byte is found from a pointer");
    constexpr unsigned kGranuleShift = 4;
    static_assert((1u << kGranuleShift) == RT_GC_ALIGN, "the granule shift is log2(RT_GC_ALIGN)");
    static_assert((RT_GC_CHUNK_BYTES & (RT_GC_CHUNK_BYTES - 1)) == 0, "a chunk is a power of two");
    const uint64_t mask  = uint64_t{ RT_GC_CHUNK_BYTES } - 1;
    llvm::Value*   addr  = b_.CreatePtrToInt(obj, b_.getInt64Ty());
    llvm::Value*   chunk = b_.CreateIntrinsic(llvm::Intrinsic::ptrmask, { raw_ptr_ty(), b_.getInt64Ty() },
                                              { obj, b_.getInt64(~mask) }, nullptr, "gc.chunk");
    llvm::Value*   gran  = b_.CreateLShr(b_.CreateAnd(addr, b_.getInt64(mask)), kGranuleShift, "gc.granule");
    llvm::Value*   off   = b_.CreateAdd(gran, b_.getInt64(RT_GC_META_OFFSET), "gc.metaoff", /*HasNUW=*/true,
                                        /*HasNSW=*/true);
    return b_.CreateGEP(b_.getInt8Ty(), chunk, off, nm);
}

// Must be emitted before the handle can escape; rt_gc_verify checks both halves.
llvm::Constant* Emitter::gc_meta_pattern(uint64_t granules, bool fin) {
    assert(granules >= 1 && granules <= RT_GC_BLOCK_BYTES / RT_GC_ALIGN && "an inlined object fits a block");
    const std::string nm = "clotho.gc.meta." + std::to_string(granules) + (fin ? ".fin" : "");
    if (auto* g = env_->llmod.getNamedGlobal(nm)) {
        return g;
    }
    std::vector<uint8_t> bytes(granules);
    bytes[0] = static_cast<uint8_t>(RT_GC_META_START | (fin ? RT_GC_META_FINALIZE : 0));
    for (uint64_t k = 1; k < granules; ++k) {
        bytes[k] = static_cast<uint8_t>(k < RT_GC_META_BACK_MAX ? k : RT_GC_META_BACK_MAX);
    }
    llvm::Constant* init = llvm::ConstantDataArray::get(ctx_, llvm::ArrayRef<uint8_t>(bytes));
    auto* g = new llvm::GlobalVariable(env_->llmod, init->getType(), /*isConstant=*/true,
                                       llvm::GlobalValue::PrivateLinkage, init, nm);
    g->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
    return g;
}

// Only the slow path can collect, so fast-path objects are never seen half-built.
llvm::Value* BodyEmitter::emit_gc_alloc_fast(Ref class_ref, llvm::Constant* site) {
    assert(design_.gc_alloc_is_inline(class_ref) && "a large object keeps the out-of-line call");
    const uint64_t  size = design_.gc_object_bytes(class_ref);
    llvm::Constant* map  = design_.class_gc_map_global(class_ref);
    // FINALIZE must agree with `map->finalize != nullptr` (checked by rt_gc_verify).
    const bool fin = !class_finalizer_fn(class_ref)->isNullValue();

    llvm::Function* fn   = b_.GetInsertBlock()->getParent();
    auto*           fast = llvm::BasicBlock::Create(ctx_, "gc.alloc.fast", fn);
    auto*           slow = llvm::BasicBlock::Create(ctx_, "gc.alloc.slow", fn);
    auto*           cont = llvm::BasicBlock::Create(ctx_, "gc.alloc.cont", fn);

    llvm::Value* curp = gc_mut_ptr(GcMutField::Cursor, "gc.curp");
    llvm::Value* limp = gc_mut_ptr(GcMutField::Limit, "gc.limp");
    llvm::Value* cur  = b_.CreateLoad(raw_ptr_ty(), curp, "gc.cur");
    llvm::Value* lim  = b_.CreateLoad(raw_ptr_ty(), limp, "gc.lim");
    // Not inbounds: `cur + size` may run past the hole before the branch rejects it.
    llvm::Value* next = b_.CreateConstGEP1_64(b_.getInt8Ty(), cur, size, "gc.next");
    // Unsigned `ule`: exact fit is legal. Null cursor and limit both fail into the slow path.
    llvm::Value*      fits = b_.CreateICmpULE(next, lim, "gc.fits");
    llvm::CondBrInst* br   = b_.CreateCondBr(fits, fast, slow);
    br->setMetadata(llvm::LLVMContext::MD_prof,
                    llvm::MDBuilder(ctx_).createBranchWeights(1u << 20, 1));

    b_.SetInsertPoint(fast);
    b_.CreateStore(next, curp);
    const uint64_t granules = size / RT_GC_ALIGN;
    b_.CreateMemCpy(emit_gc_meta_ptr(cur, "gc.meta"), llvm::MaybeAlign(1), gc_meta_pattern(granules, fin),
                    llvm::MaybeAlign(1), b_.getInt64(granules));
    // LRM Table 7-1. Body must be zeroed because heap bytes are recycled.
    const uint64_t body = env_->llmod.getDataLayout().getTypeAllocSize(design_.class_body_ty(class_ref));
    assert(body <= size && size - body < RT_GC_ALIGN && "an object is its body rounded up to a granule");
    b_.CreateMemSet(cur, b_.getInt8(0), b_.getInt64(body), llvm::MaybeAlign(RT_GC_ALIGN));
    b_.CreateBr(cont);

    b_.SetInsertPoint(slow);
    llvm::Value* slow_hdl =
      b_.CreateCall(RUNTIME_FN(rt_gc_alloc_slow),
                    { gc_mutator_cur(), b_.getInt64(size), map,
                      site != nullptr ? site : llvm::Constant::getNullValue(raw_ptr_ty()) },
                    "gc.slowhdl");
    b_.CreateBr(cont);

    b_.SetInsertPoint(cont);
    llvm::PHINode* out = b_.CreatePHI(raw_ptr_ty(), 2, "gc.obj");
    out->addIncoming(cur, fast);
    out->addIncoming(slow_hdl, slow);
    return out;
}

// Plain functions anchor at entry; coroutines anchor after coro.begin.
// Keyed on llvm::Function so an SSA value cannot leak across functions.
llvm::Value* BodyEmitter::gc_mutator_cur() {
    llvm::Function* fn = b_.GetInsertBlock()->getParent();
    assert(fn != nullptr && "a mutator access is emitted into some function");
    if (gc_mutator_cur_ != nullptr &&
        llvm::cast<llvm::Instruction>(gc_mutator_cur_)->getFunction() == fn) {
        return gc_mutator_cur_;
    }
    llvm::BasicBlock* saved_bb = b_.GetInsertBlock();
    auto              saved_pt = b_.GetInsertPoint();
    if (fn->isPresplitCoroutine()) {
        assert(coro().handle->getFunction() == fn && "a coroutine anchors its mutator pointer on its own coro.begin");
        b_.SetInsertPoint(coro().handle->getParent(), std::next(coro().handle->getIterator()));
    } else {
        llvm::BasicBlock& entry = fn->getEntryBlock();
        b_.SetInsertPoint(&entry, entry.getFirstInsertionPt());
    }
    gc_mutator_cur_ = b_.CreateCall(RUNTIME_FN(rt_gc_mutator_current), {}, "gc.mut");
    b_.SetInsertPoint(saved_bb, saved_pt);
    return gc_mutator_cur_;
}

// LRM 8.30.3. Weak-reference notifiers queued by the collection fire immediately on return.
void BodyEmitter::emit_gc_safepoint(llvm::Value* wheel) {
    llvm::Function* fn = b_.GetInsertBlock()->getParent();
    // Every poll site is scheduler-level, never inside a body.
    assert(fn != nullptr && !fn->isPresplitCoroutine() &&
           "a poll site lives in a plain function");
    auto*        collect = llvm::BasicBlock::Create(ctx_, "gc.collect", fn);
    auto*        done    = llvm::BasicBlock::Create(ctx_, "gc.done", fn);
    llvm::Value* slot    = gc_mut_ptr(GcMutField::Request, "gc.reqp");
    llvm::Value*      req = b_.CreateLoad(b_.getInt32Ty(), slot, "gc.request");
    llvm::Value*      due = b_.CreateICmpNE(req, b_.getInt32(0), "gc.due");
    llvm::CondBrInst* br  = b_.CreateCondBr(due, collect, done);
    br->setMetadata(llvm::LLVMContext::MD_prof,
                    llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    b_.SetInsertPoint(collect);
    b_.CreateCall(RUNTIME_FN(rt_gc_safepoint_slow), {});
    const bool weak_waits = std::ranges::any_of(mod_.weak_classes(), [&](const WeakClass& weak) {
        return mod_.change_notify(weak.class_ref, weak.referent_field) != nullptr;
    });
    if (weak_waits) {
        auto*        ptr   = llvm::PointerType::getUnqual(ctx_);
        auto*        null  = llvm::ConstantPointerNull::get(ptr);
        auto*        walk  = llvm::BasicBlock::Create(ctx_, "gc.weak.walk", fn);
        auto*        fire  = llvm::BasicBlock::Create(ctx_, "gc.weak.fire", fn);
        auto*        fired = llvm::BasicBlock::Create(ctx_, "gc.weak.fired", fn);
        llvm::Value* headp = design_.sym(design_.sched_state_.event_pend_head_gv);
        llvm::Value* first = b_.CreateLoad(ptr, headp);
        b_.CreateStore(null, headp);
        auto* entry = b_.GetInsertBlock();
        b_.CreateBr(walk);

        b_.SetInsertPoint(walk);
        llvm::PHINode* n = b_.CreatePHI(ptr, 2);
        n->addIncoming(first, entry);
        b_.CreateCondBr(b_.CreateICmpNE(n, null), fire, fired);

        b_.SetInsertPoint(fire);
        llvm::Value* next = b_.CreateLoad(ptr, event_field(n, kEventNextPend));
        b_.CreateStore(null, event_field(n, kEventNextPend));
        b_.CreateStore(b_.getInt8(0), event_field(n, kEventPending));
        emit_event_fire(n, wheel, RT_TRACE_TRIGGER_NOW);
        n->addIncoming(next, b_.GetInsertBlock());
        b_.CreateBr(walk);

        b_.SetInsertPoint(fired);
    }
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
}

// Write barrier for old objects: triggers when `(flags & (MARK | LOGGED)) == MARK`.
void BodyEmitter::emit_gc_barrier(llvm::Value* owner) {
    assert(owner != nullptr && "a barrier needs the object acquiring the reference");
    llvm::Function* fn = b_.GetInsertBlock()->getParent();
    assert(fn != nullptr && "a barrier is emitted into some function");
    assert(owner->getType()->isPointerTy() && "an owner is a class body pointer");
    llvm::Value* w   = b_.CreateLoad(b_.getInt8Ty(), emit_gc_meta_ptr(owner, "gc.metap"), "gc.meta");
    llvm::Value* age = b_.CreateAnd(w, b_.getInt8(RT_GC_META_MARK | RT_GC_META_LOGGED), "gc.age");
    llvm::Value* due = b_.CreateICmpEQ(age, b_.getInt8(RT_GC_META_MARK), "gc.unlogged");
    auto*        remember = llvm::BasicBlock::Create(ctx_, "gc.remember", fn);
    auto*        done     = llvm::BasicBlock::Create(ctx_, "gc.logged", fn);
    llvm::CondBrInst* br  = b_.CreateCondBr(due, remember, done);
    br->setMetadata(llvm::LLVMContext::MD_prof,
                    llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    b_.SetInsertPoint(remember);
    auto* call = b_.CreateCall(RUNTIME_FN(rt_gc_remember), { owner });
    call->addFnAttr(llvm::Attribute::Cold);
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
}

// Emit state and ref barriers only where the place is valid.
void BodyEmitter::emit_gc_barrier_for(const Guarded& lv, uint64_t bytes, GcWrite what) {
    assert((lv.gc_owner == nullptr || lv.gc_ref_slot == nullptr) &&
           "a place is rooted at an object or at a ref formal, not both");
    assert((lv.gc_state_base == nullptr || (lv.gc_owner == nullptr && lv.gc_ref_slot == nullptr)) &&
           "a place is in design state or in an object or behind a ref, never two of them");
    if (lv.gc_ref_slot != nullptr) {
        assert(!lv.is_string && "a string place never carries a GC owner");
        lv.when_valid(b_, [&](const LValue& v) {
            emit_gc_note_ref_store(v.gc_ref_chain != nullptr ? v.gc_ref_slot : slot_ptr(v), v.gc_ref_chain, bytes);
        });
        return;
    }
    if (lv.gc_state_base != nullptr) {
        assert(!lv.is_string && "a string place never carries a GC owner");
        lv.when_valid(b_, [&](const LValue& v) { emit_gc_state_barrier(v, bytes, what); });
        return;
    }
    if (lv.gc_owner == nullptr) {
        return;
    }
    assert(!lv.is_string && "a string place never carries a GC owner");
    assert(lv.gc_owner->getType()->isPointerTy() &&
           "an owner is a class body pointer (HandleDeref's inttoptr)");
    emit_gc_barrier(lv.gc_owner);
}

void BodyEmitter::emit_gc_container_barrier(const Guarded& lv) {
    emit_gc_barrier_for(lv, sizeof(void*), GcWrite::Container);
}

uint64_t DesignEmitter::gc_store_bytes(const LValueInfo& lv) const {
    if (lv.gc_state_base == nullptr || !lv.is_signal || !lv.path.empty()) {
        return sizeof(void*);
    }
    return std::max<uint64_t>(env_->llmod.getDataLayout().getTypeAllocSize(slot_of(lv.gc_state_sig).storage_ty),
                              sizeof(void*));
}

void Emitter::carry_gc_place(LValueInfo& to, const LValueInfo& from) {
    to.gc_owner      = from.gc_owner;
    to.gc_ref_slot   = from.gc_ref_slot;
    to.gc_ref_chain  = from.gc_ref_chain;
    to.gc_state_base = from.gc_state_base;
    to.gc_state_sig  = from.gc_state_sig;
}

// Emitted per store (not once per call) because a task can collect between stores.
void BodyEmitter::emit_gc_note_ref_store(llvm::Value* slot, llvm::Value* chain, uint64_t bytes) {
    assert(slot != nullptr && "a ref store names the place it aliases");
    auto* null = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    auto* call = b_.CreateCall(RUNTIME_FN(rt_gc_note_ref_store), { slot, chain != nullptr ? chain : null, b_.getInt64(bytes) });
    call->addFnAttr(llvm::Attribute::Cold);
}

// State slots use card bytes; containers use their own flag byte.
void BodyEmitter::emit_gc_state_barrier(const LValue& v, uint64_t bytes, GcWrite what) {
    assert(v.gc_state_base != nullptr && "a state barrier needs the signal's storage");
    const SignalSlot&         s     = design_.slot_of(v.gc_state_sig);
    const llvm::DataLayout&   dl    = env_->llmod.getDataLayout();
    llvm::StructType* const   owner = s.anchor == SignalSlot::no_anchor ? design_.state_ty_ : design_.anchors_[s.anchor].ty;
    std::vector<llvm::Value*> path{ b_.getInt32(0) };
    for (const uint32_t f : s.path) {
        path.push_back(b_.getInt32(f));
    }
    const bool     in_payload = !v.epoch_chain.empty();
    const bool     container  = in_payload || what == GcWrite::Container;
    const int64_t  sig_off    = dl.getIndexedOffsetInType(owner, path);
    auto*          i64        = b_.getInt64Ty();
    llvm::Value*   addr       = in_payload ? v.epoch_chain.front() : slot_ptr(v);
    const uint64_t span       = in_payload ? 1 : bytes;
    llvm::Value*   base_int   = b_.CreatePtrToInt(v.gc_state_base, i64);
    llvm::Value*   addr_int   = b_.CreatePtrToInt(addr, i64);

    llvm::Function* fn    = b_.GetInsertBlock()->getParent();
    auto*           cold  = llvm::BasicBlock::Create(ctx_, "gc.state.log", fn);
    auto*           done  = llvm::BasicBlock::Create(ctx_, "gc.state.logged", fn);
    llvm::Value*    clean = nullptr;
    if (span > sizeof(void*)) {
        clean = b_.getTrue(); // more than a word (an aggregate copy): the runtime logs each card and container
    } else if (container) {
        const int64_t flags_off =
          static_cast<int64_t>(dl.getStructLayout(owner)->getElementOffset(design_.gc_flags_field(s))) + s.cflag_base;
        llvm::Value* rel = b_.CreateSub(addr_int, base_int);
        llvm::Value* idx = b_.CreateLShr(rel, b_.getInt64(RT_GC_CFLAG_SHIFT));
        llvm::Value* off = b_.CreateAdd(idx, b_.getInt64(static_cast<uint64_t>(flags_off - sig_off)));
        llvm::Value* ptr = b_.CreateGEP(b_.getInt8Ty(), v.gc_state_base, off);
        clean            = b_.CreateICmpEQ(b_.CreateLoad(b_.getInt8Ty(), ptr, "gc.flag"), b_.getInt8(0));
    } else {
        const int64_t cards_off = static_cast<int64_t>(dl.getStructLayout(owner)->getElementOffset(design_.gc_cards_field(s)));
        llvm::Value* rel = b_.CreateAdd(b_.CreateSub(addr_int, base_int), b_.getInt64(static_cast<uint64_t>(sig_off)));
        llvm::Value* idx = b_.CreateLShr(rel, b_.getInt64(RT_GC_CARD_SHIFT));
        llvm::Value* off = b_.CreateAdd(idx, b_.getInt64(static_cast<uint64_t>(cards_off - sig_off)));
        llvm::Value* ptr = b_.CreateGEP(b_.getInt8Ty(), v.gc_state_base, off);
        clean            = b_.CreateICmpEQ(b_.CreateLoad(b_.getInt8Ty(), ptr, "gc.card"), b_.getInt8(0));
    }
    llvm::CondBrInst* br = b_.CreateCondBr(clean, cold, done);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));
    b_.SetInsertPoint(cold);
    auto* call = b_.CreateCall(RUNTIME_FN(rt_gc_note_state_store), { addr, b_.getInt64(span) });
    call->addFnAttr(llvm::Attribute::Cold);
    b_.CreateBr(done);
    b_.SetInsertPoint(done);
}

} // namespace clotho::ir::backend
