
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// Validated against rt_gc_mutator_bytes() at startup.
int32_t Emitter::gc_mutator_bytes() {
    const uint64_t sz = env_->llmod.getDataLayout().getTypeAllocSize(gc_mutator_ty());
    assert(sz >= sizeof(void*) && "the mutator holds at least one field");
    assert(sz % sizeof(void*) == 0 && "a pointer-bearing LP64 struct is word-sized");
    return static_cast<int32_t>(sz);
}

uint32_t Emitter::gc_mut_off(unsigned field) {
    const auto&    dl  = env_->llmod.getDataLayout();
    const uint64_t                  off = dl.getStructLayout(gc_mutator_ty())->getElementOffset(field);
    [[maybe_unused]] const uint64_t w   = dl.getTypeStoreSize(gc_mutator_ty()->getElementType(field));
    assert(off % w == 0 && "a mutator field is naturally aligned");
    assert(off + w <= static_cast<uint64_t>(gc_mutator_bytes()) &&
           "a mutator field lies inside the mutator context");
    return static_cast<uint32_t>(off);
}

llvm::Value* BodyEmitter::gc_mut_ptr_at(uint32_t off, const char* nm) {
    static_assert(offsetof(rt_gc_mutator, cursor) == 0,
                  "the cursor heads the mutator, so its address is the mutator pointer");
    llvm::Value* mut = gc_mutator_cur();
    assert(mut != nullptr && "the mutator pointer is hoisted before any field access");
    return b_.CreateConstInBoundsGEP1_32(b_.getInt8Ty(), mut, off, nm);
}

// Validated by rt_gc_init.
int32_t Emitter::gc_mutator_request_offset() {
    const uint32_t off = gc_mut_off(rt_types::field_index<&rt_gc_mutator::request>);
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

// The object header points at vtable slot 0; the display, the trace map and the interface
// tables (LRM 8.26) sit at constant negative offsets from the vptr.
llvm::StructType* Emitter::class_desc_ty(size_t slots) {
    static_assert(RT_CLASS_DISPLAY_LENGTH == kMaxClassDepth);
    auto* display = llvm::ArrayType::get(raw_ptr_ty(), kMaxClassDepth);
    auto* vtable  = llvm::ArrayType::get(raw_ptr_ty(), slots);
    return llvm::StructType::get(ctx_, { raw_ptr_ty(), raw_ptr_ty(), display, vtable });
}

int64_t Emitter::desc_field_vptr_offset(unsigned field) {
    auto*       ty = class_desc_ty(/*slots=*/1);
    const auto* sl = env_->llmod.getDataLayout().getStructLayout(ty);
    return static_cast<int64_t>(sl->getElementOffset(field)) - static_cast<int64_t>(sl->getElementOffset(kDescVtable));
}

// Validated by rt_gc_init.
int32_t Emitter::gc_map_vptr_offset() {
    const int64_t off = desc_field_vptr_offset(kDescMap);
    assert(off < 0 && "the map pointer sits below the vptr");
    return static_cast<int32_t>(off);
}

void DesignEmitter::declare_class_identities() {
    const auto declare = [&](auto& table, uint32_t id, const std::string& name) {
        llvm::GlobalVariable*& symbol = table[id];
        if (symbol == nullptr) {
            // Only its address counts, so it must not be merged with another constant.
            symbol = new llvm::GlobalVariable(root_env_.llmod,
                                              b_.getInt8Ty(),
                                              /*isConstant=*/true,
                                              llvm::GlobalValue::InternalLinkage,
                                              b_.getInt8(0),
                                              name);
        }
    };
    for (const ClassDesc& cd : mod_.class_descs()) {
        if (cd.name.empty()) {
            class_identities_.emplace(cd.type_id, nullptr);
        } else {
            declare(class_identities_, cd.type_id, kClassIdentity + cd.name);
        }
    }
    for (const Module::IfaceClass& i : mod_.iface_classes()) {
        declare(class_identities_, i.type_id, kClassIdentity + i.name);
        declare(iface_table_ids_, i.table_id, kIfaceIdentity + i.table_name);
    }
}

llvm::Constant* DesignEmitter::class_identity(uint32_t type_id) {
    llvm::GlobalVariable* const symbol = class_identities_.at(type_id);
    return symbol == nullptr ? llvm::Constant::getNullValue(raw_ptr_ty()) : sym(symbol);
}

llvm::Constant* DesignEmitter::iface_table_identity(uint32_t table_id) {
    return sym(iface_table_ids_.at(table_id));
}

llvm::StructType* Emitter::iface_entry_ty() {
    return rt_mirror_literal<rt_iface_entry>();
}

// An rt_iface_entry array.
llvm::Constant* DesignEmitter::iface_tables(const ClassDesc& cd, const std::string& name) {
    if (cd.ifaces.empty()) {
        return no_ifaces_global();
    }
    auto* const                  entry_ty = iface_entry_ty();
    std::vector<llvm::Constant*> entries;
    for (const IfaceTable& t : cd.ifaces) {
        std::vector<llvm::Constant*> methods;
        for (const FunctionId f : t.methods) {
            methods.push_back(vtable_entry(f));
        }
        auto* const ty    = llvm::ArrayType::get(raw_ptr_ty(), methods.size());
        auto* const table = new llvm::GlobalVariable(env_->llmod,
                                                     ty,
                                                     /*isConstant=*/true,
                                                     llvm::GlobalValue::PrivateLinkage,
                                                     llvm::ConstantArray::get(ty, methods),
                                                     name + ".iface");
        entries.push_back(
          llvm::ConstantStruct::get(entry_ty, { class_identity(t.iface), iface_table_identity(t.table_id), table }));
    }
    entries.push_back(llvm::ConstantAggregateZero::get(entry_ty));
    auto* const ty = llvm::ArrayType::get(entry_ty, entries.size());
    return new llvm::GlobalVariable(env_->llmod,
                                    ty,
                                    /*isConstant=*/true,
                                    llvm::GlobalValue::PrivateLinkage,
                                    llvm::ConstantArray::get(ty, entries),
                                    name + ".ifaces");
}

llvm::GlobalVariable* DesignEmitter::class_desc_global(Ref class_ref) {
    if (const auto it = env_->class_descs.find(static_cast<uint32_t>(class_ref)); it != env_->class_descs.end()) {
        return it->second;
    }
    const ClassDesc* cd = mod_.class_desc(class_ref);
    if (cd == nullptr) {
        internal_error("internal: class without a descriptor");
    }
    const std::string            nm = "clotho.classdesc." + cd->name;
    std::vector<llvm::Constant*> entries;
    entries.reserve(cd->slots.size());
    for (const FunctionId fid : cd->slots) {
        entries.push_back(vtable_entry(fid));
    }
    auto* const                  null = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(ctx_));
    std::vector<llvm::Constant*> disp(kMaxClassDepth, null);
    uint32_t depth = class_depth(class_ref);
    for (Ref k = class_ref; k != Ref::Invalid; k = std::get<Type>(mod_.pool.get(k)).element) {
        const ClassDesc* anc = mod_.class_desc(k);
        if (anc == nullptr) {
            internal_error("internal: class without a descriptor");
        }
        disp[depth--] = class_identity(anc->type_id);
    }
    auto* const ty   = class_desc_ty(entries.size());
    auto* const init = llvm::ConstantStruct::get(
      ty,
      { iface_tables(*cd, nm),
        class_gc_map_global(class_ref),
        llvm::ConstantArray::get(llvm::ArrayType::get(raw_ptr_ty(), kMaxClassDepth), disp),
        llvm::ConstantArray::get(llvm::ArrayType::get(raw_ptr_ty(), entries.size()), entries) });
    auto* const g =
      new llvm::GlobalVariable(env_->llmod, ty, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init, nm);
    env_->class_descs.emplace(static_cast<uint32_t>(class_ref), g);
    return g;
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
      g->getValueType(), g, std::array<llvm::Constant*, 3>{ b_.getInt32(0), b_.getInt32(kDescVtable), b_.getInt32(0) });
}

llvm::Constant* Emitter::no_ifaces_global() {
    if (env_->no_ifaces == nullptr) {
        auto* const ty  = iface_entry_ty();
        env_->no_ifaces = new llvm::GlobalVariable(env_->llmod,
                                                   ty,
                                                   /*isConstant=*/true,
                                                   llvm::GlobalValue::PrivateLinkage,
                                                   llvm::ConstantAggregateZero::get(ty),
                                                   "clotho.noifaces");
    }
    return env_->no_ifaces;
}

// An object of no class that implements nothing, so `$cast` on a null handle stays branch-free.
llvm::Constant* Emitter::null_object_global() {
    if (env_->null_object == nullptr) {
        auto* const desc_ty = class_desc_ty(/*slots=*/0);
        auto* const init =
          llvm::ConstantStruct::get(desc_ty,
                                    { no_ifaces_global(),
                                      llvm::Constant::getNullValue(desc_ty->getElementType(kDescMap)),
                                      llvm::Constant::getNullValue(desc_ty->getElementType(kDescDisplay)),
                                      llvm::Constant::getNullValue(desc_ty->getElementType(kDescVtable)) });
        auto* const desc = new llvm::GlobalVariable(
          env_->llmod, desc_ty, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init, "clotho.nulldesc");
        auto* const past = llvm::ConstantExpr::getGetElementPtr(
          desc_ty, desc, std::array<llvm::Constant*, 3>{ b_.getInt32(0), b_.getInt32(kDescVtable), b_.getInt32(0) });
        env_->null_object = new llvm::GlobalVariable(
          env_->llmod, raw_ptr_ty(), /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, past, "clotho.nullobj");
    }
    return env_->null_object;
}

// Offsets are from the handle (object body base).
std::vector<uint32_t> DesignEmitter::class_handle_offsets(Ref class_ref) {
    const MemberLayout& body = storage_.members(class_ref);
    assert(body.has_descriptor() && "a trace map describes a class body");
    std::vector<uint32_t> out;
    // LRM 8.30. Weak referents are omitted here and stored in rt_gc_map::weak_referent.
    const WeakClass* weak = mod_.weak_class(class_ref);
    for (uint32_t k = 0; k < body.size(); ++k) {
        if (weak == nullptr || weak->referent_field != k) {
            collect_class_handles(body[k].type, body.offset(k), out);
        }
    }
    assert((out.empty() ||
            out.back() + 8 <= body.extent().bytes) &&
           "a handle offset landed outside the class body");
    return out;
}

// Class-property containers are not roots; they are traced only through this table.
// Gated per property on has_heap_leaf so `nleaves > 0` implies a non-null `finalize`.
std::vector<llvm::Constant*> DesignEmitter::class_elem_leaves(Ref class_ref) {
    const MemberLayout& body = storage_.members(class_ref);
    assert(body.has_descriptor() && "a trace map describes a class body");
    std::vector<llvm::Constant*> out;
    for (uint32_t k = 0; k < body.size(); ++k) {
        if (has_heap_leaf(body[k].type)) { // else no leaf here, and no finalizer walk either
            collect_elem_leaves(body[k].type, body.offset(k), out);
        }
    }
    return out;
}

// Runs during collection: must not allocate and must not store a class handle.
llvm::Constant* BodyEmitter::class_finalizer_fn(Ref class_ref) {
    const Type& t = std::get<Type>(mod_.pool.get(class_ref));
    if (const auto it = env_->class_finalizers.find(static_cast<uint32_t>(class_ref));
        it != env_->class_finalizers.end()) {
        return it->second;
    }
    const auto flds = mod_.pool.struct_fields(t.fields_id);
    const bool managed =
      std::ranges::any_of(flds, [&](const Field& f) { return has_heap_leaf(f.type); });
    const bool process = mod_.is_process_class(class_ref);
    if (!managed && !process) {
        return llvm::Constant::getNullValue(raw_ptr_ty());
    }
    auto* fnty = llvm::FunctionType::get(b_.getVoidTy(), { raw_ptr_ty() }, false);
    auto* fn   = llvm::Function::Create(
      fnty, llvm::Function::InternalLinkage, "clotho.classfini." + mod_.class_desc(class_ref)->name, env_->llmod);
    env_->class_finalizers.emplace(static_cast<uint32_t>(class_ref), fn);
    design_.module_helpers_.insert(fn);
    fn->addParamAttr(0, llvm::Attribute::NoAlias);
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn));
    llvm::StructType* root_ty = design_.members_ty(class_ref);
    llvm::Value*      body    = fn->getArg(0);
    if (process) {
        llvm::Value* w = b_.CreateLoad(b_.getInt64Ty(), proc_obj_pcb_slot(class_ref, body));
        b_.CreateCall(RUNTIME_FN(rt_proc_obj_release), { b_.CreateIntToPtr(w, raw_ptr_ty()), body });
    }
    design_.for_each_member(class_ref, [&](const Field& property, uint32_t element) {
        if (has_heap_leaf(property.type)) { // a plane-only property owns nothing; emit no walk
            std::vector<llvm::Value*> path{ b_.getInt32(element) };
            emit_agg_deinit(property.type, body, path, root_ty);
        }
    });
    b_.CreateRetVoid();
    return fn;
}

llvm::Constant* DesignEmitter::class_gc_map_global(Ref class_ref) {
    if (const auto it = env_->class_maps.find(static_cast<uint32_t>(class_ref)); it != env_->class_maps.end()) {
        return it->second;
    }
    const std::string                  nm       = "clotho.classgc." + mod_.class_desc(class_ref)->name;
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
        const MemberLayout& body = storage_.members(class_ref);
        weak_referent            = static_cast<uint32_t>(body.offset(weak->referent_field));
        const ChangeNotify* cn = mod_.change_notify(class_ref, weak->referent_field);
        if (cn != nullptr && cn->field[static_cast<uint32_t>(Edge::Any)] != kNoNotify) {
            weak_notify = static_cast<uint32_t>(body.offset(cn->field[static_cast<uint32_t>(Edge::Any)]));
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
    auto* const map  = new llvm::GlobalVariable(
      env_->llmod, gc_map_ty(), /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage, init, nm);
    env_->class_maps.emplace(static_cast<uint32_t>(class_ref), map);
    return map;
}

// Rounded up to the heap granule; shared by ClassNew and rt_gc_map::size.
uint64_t DesignEmitter::gc_object_bytes(Ref class_ref) {
    const uint64_t body_bytes = storage_.members(class_ref).extent().bytes;
    const uint64_t size = (body_bytes + RT_GC_ALIGN - 1) & ~(uint64_t{ RT_GC_ALIGN } - 1);
    assert(size >= body_bytes && "object size must cover the body");
    assert(size % RT_GC_ALIGN == 0 && "object size must be heap-aligned");
    return size;
}

// Container handles are boundaries (do not descend into elements).
// Shared by state roots and frame add/remove so they cannot disagree.
void DesignEmitter::collect_gc_containers(Ref type, uint64_t base, std::vector<GcContainer>& out) {
    storage_.for_each_leaf(
      type, base, [&](Ref leaf) { return queries_->is_gc_container(leaf); },
      [&](Ref leaf, uint64_t offset) { out.push_back({ offset, leaf }); });
}

// Shared by rt_gc_container::kind and rt_elem_ops::kind so they match.
uint32_t Emitter::gc_container_kind(Ref container_type) {
    const Type& t = std::get<Type>(mod_.pool.get(container_type));
    assert(types::is_container(mod_.pool, container_type) &&
           "only a container has an rt_elem container kind");
    if (t.kind == Type::Kind::DynArray) {
        return rt_elem_dynarr;
    }
    if (t.kind == Type::Kind::Queue) {
        return rt_elem_queue;
    }
    assert(t.kind == Type::Kind::Assoc && "a container is a dynarr, queue or assoc");
    return rt_elem_assoc;
}

void BodyEmitter::emit_gc_container_roots(GcRootOp op, Ref type, llvm::Value* base) {
    assert(base != nullptr && "a container root needs its storage address");
    std::vector<GcContainer> found;
    design_.collect_gc_containers(type, 0, found);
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
    std::vector<std::vector<uint32_t>>    by_region(design_.tree_.size() + 1);
    std::vector<std::vector<GcContainer>> cont_by_region(design_.tree_.size() + 1);
    const size_t                          root_region = design_.tree_.size();
    for (const SignalSlot& s : design_.slots_) {
        if (!s.stored) {
            continue;
        }
        const size_t region = s.anchor == SignalSlot::no_anchor ? root_region : s.anchor;
        assert(region < by_region.size() && "a slot named a region that does not exist");
        const uint64_t off = design_.region_of(s.anchor).fields.offset(s.field);
        collect_class_handles(s.ir_type, off, by_region[region]);
        const size_t first_container = cont_by_region[region].size();
        design_.collect_gc_containers(s.ir_type, off, cont_by_region[region]);
        for (size_t k = first_container; k < cont_by_region[region].size(); ++k) {
            GcContainer& c = cont_by_region[region][k];
            assert(s.cflag_base != StateLayout::none && "a signal that holds a container has flag bytes");
            c.flag = s.cflag_base + static_cast<uint32_t>((c.offset - off) >> RT_GC_CFLAG_SHIFT);
        }
    }
    auto*                        ptr     = raw_ptr_ty();
    uint32_t                     emitted = 0;
    std::vector<llvm::Constant*> root_rows;
    for (size_t r = 0; r < by_region.size(); ++r) {
        const uint32_t     anchor = r == root_region ? SignalSlot::no_anchor : static_cast<uint32_t>(r);
        const StateRegion& region = design_.region_of(anchor);
        if (region.cards == StateRegion::none) {
            assert(by_region[r].empty() && cont_by_region[r].empty() &&
                   "a region with a handle slot or container has card bytes");
            continue; // a region that cannot hold a class handle needs no table
        }
        assert((region.flags != StateRegion::none || cont_by_region[r].empty()) &&
               "a region that holds a container of handles has flag bytes");
        llvm::Constant* base = design_.sym(design_.state_gv(anchor));
        std::sort(by_region[r].begin(), by_region[r].end());
        std::sort(cont_by_region[r].begin(), cont_by_region[r].end(), [](const GcContainer& a, const GcContainer& b) {
            return a.offset < b.offset;
        });
        root_rows.push_back(design_.gc_roots_global(base, by_region[r], cont_by_region[r], emitted++, region));
    }
    assert(emitted <= by_region.size() && "one table per region at most");
    emit_rows(root_rows, ptr, "clotho.gcroots.regions", [&](llvm::Value* row) {
        b_.CreateCall(RUNTIME_FN(rt_gc_roots_add), { b_.CreateLoad(ptr, row) });
    });
    std::vector<bool> shadow_roots(design_.tree_.size() + 1, false);
    for (const SignalSlot& s : design_.slots_) {
        if (std::ranges::any_of(s.shadow,
                                [&](const ShadowLeaf& m) { return design_.queries_->reaches_class_handle(m.type); })) {
            shadow_roots[s.anchor == SignalSlot::no_anchor ? root_region : s.anchor] = true;
        }
    }
    auto* const                  range_ty = llvm::StructType::get(ctx_, { ptr, b_.getInt64Ty() });
    std::vector<llvm::Constant*> shadow_rows;
    for (size_t r = 0; r < shadow_roots.size(); ++r) {
        llvm::GlobalVariable* shadow = r == root_region ? design_.shadow_global_ : design_.shadows_[r].gv;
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
}

llvm::Constant* DesignEmitter::gc_roots_global(llvm::Constant*                 base,
                                         const std::vector<uint32_t>&    offsets,
                                         const std::vector<GcContainer>& containers,
                                         uint32_t                        index,
                                         const StateRegion&              region) {
    assert(std::is_sorted(offsets.begin(), offsets.end()) && "a root table's offsets ascend");
    const std::string nm    = "clotho.gcroots." + std::to_string(index);
    llvm::Constant*   arr   = gc_offsets_global(offsets, nm + ".offsets");
    const uint64_t    cards = region.fields.offset(region.cards);
    uint64_t          bytes = cards + region.fields.field(region.cards).bytes;
    uint64_t          flags = 0;
    if (region.flags != StateRegion::none) {
        flags = region.fields.offset(region.flags);
        assert(flags == bytes && "the flag bytes follow the card bytes");
        bytes = flags + region.fields.field(region.flags).bytes;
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

// Region is the coroutine's handle for coro.size bytes (not size+align). Branchless using `prev` at field 0.
void BodyEmitter::emit_gc_frame_link(llvm::Value* frame_bytes) {
    assert(frame_bytes != nullptr && "the frame byte count must reach coro.begin");
    // The branchless redirect requires `prev` at field 0.
    static_assert(offsetof(rt_gc_frame, prev) == 0,
                  "rt_gc_frame::prev is field 0, so a node's address is its prev slot");
    llvm::Constant*   null = llvm::Constant::getNullValue(raw_ptr_ty());
    llvm::Value*      node = entry_alloca(gc_frame_ty(), "gc_frame");
    coro().gc_frame_node   = node;
    llvm::Value* headp     = gc_mut_ptr<&rt_gc_mutator::frames_head>("gc.headp");
    llvm::Value* head      = b_.CreateLoad(raw_ptr_ty(), headp, "gc.head");
    b_.CreateStore(null, gc_frame_field<&rt_gc_frame::prev>());
    b_.CreateStore(head, gc_frame_field<&rt_gc_frame::next>());
    b_.CreateStore(coro().handle, gc_frame_field<&rt_gc_frame::base>());
    b_.CreateStore(frame_bytes, gc_frame_field<&rt_gc_frame::bytes>());
    b_.CreateStore(b_.getInt8(1), gc_frame_field<&rt_gc_frame::ran>());
    b_.CreateStore(b_.getInt8(0), gc_frame_field<&rt_gc_frame::open>());
    llvm::Value* empty = b_.CreateICmpEQ(head, null, "gc.head.null");
    llvm::Value* oldp  = b_.CreateSelect(empty, headp, head, "gc.oldprevp");
    b_.CreateStore(node, oldp);
    b_.CreateStore(node, headp);
}

// Emitted in coro.cleanup (not coro.free) to cover coro-elided frames.
// Branchless; node's own prev/next are left stale because the frame dies immediately.
void BodyEmitter::emit_gc_frame_unlink() {
    assert(coro().gc_frame_node != nullptr && "every linked frame must unlink exactly once");
    llvm::Constant* null  = llvm::Constant::getNullValue(raw_ptr_ty());
    llvm::Value*    node  = coro().gc_frame_node;
    llvm::Value*    prev  = b_.CreateLoad(raw_ptr_ty(), gc_frame_field<&rt_gc_frame::prev>(), "gc.prev");
    llvm::Value*    next  = b_.CreateLoad(raw_ptr_ty(), gc_frame_field<&rt_gc_frame::next>(), "gc.next");
    llvm::Value*    headp = gc_mut_ptr<&rt_gc_mutator::frames_head>("gc.headp");
    llvm::Value* tail  = b_.CreateICmpEQ(next, null, "gc.tail");
    b_.CreateStore(prev, b_.CreateSelect(tail, node, next, "gc.nextprevp"));
    // Plain (not inbounds) GEP because `prev` may be null on the head path.
    llvm::Value* pnextp   = b_.CreateConstGEP1_32(b_.getInt8Ty(), prev, offsetof(rt_gc_frame, next), "gc.prevnextp");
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
    llvm::Value*      ran     = b_.CreateLoad(b_.getInt8Ty(), gc_frame_field<&rt_gc_frame::ran>(), "gc.ran");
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
    b_.CreateStore(b_.getInt8(open ? 1 : 0), gc_frame_field<&rt_gc_frame::open>());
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

    llvm::Value* curp = gc_mut_ptr<&rt_gc_mutator::cursor>("gc.curp");
    llvm::Value* limp = gc_mut_ptr<&rt_gc_mutator::limit>("gc.limp");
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
    const uint64_t body = storage_.members(class_ref).extent().bytes;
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
    llvm::Value*      slot    = gc_mut_ptr<&rt_gc_mutator::request>("gc.reqp");
    llvm::Value*      req = b_.CreateLoad(b_.getInt32Ty(), slot, "gc.request");
    llvm::Value*      due = b_.CreateICmpNE(req, b_.getInt32(0), "gc.due");
    llvm::CondBrInst* br  = b_.CreateCondBr(due, collect, done);
    br->setMetadata(llvm::LLVMContext::MD_prof,
                    llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    b_.SetInsertPoint(collect);
    const bool weak_waits = std::ranges::any_of(mod_.weak_classes(), [&](const WeakClass& weak) {
        return mod_.change_notify(weak.class_ref, weak.referent_field) != nullptr;
    });
    if (!weak_waits) {
        b_.CreateCall(RUNTIME_FN(rt_gc_safepoint_slow), {});
    } else {
        // The collection links the notifiers of the weak references it cleared.
        auto*        ptr   = llvm::PointerType::getUnqual(ctx_);
        auto*        null  = llvm::ConstantPointerNull::get(ptr);
        auto*        walk  = llvm::BasicBlock::Create(ctx_, "gc.weak.walk", fn);
        auto*        fire  = llvm::BasicBlock::Create(ctx_, "gc.weak.fire", fn);
        auto*        fired = llvm::BasicBlock::Create(ctx_, "gc.weak.fired", fn);
        llvm::Value* headp = design_.sym(design_.sched_state_.event_pend_head_gv);
        b_.CreateCall(RUNTIME_FN(rt_gc_safepoint_slow), {});
        llvm::Value* first = b_.CreateLoad(ptr, headp);
        b_.CreateStore(null, headp);
        auto* entry = b_.GetInsertBlock();
        b_.CreateBr(walk);

        b_.SetInsertPoint(walk);
        llvm::PHINode* n = b_.CreatePHI(ptr, 2);
        n->addIncoming(first, entry);
        b_.CreateCondBr(b_.CreateICmpNE(n, null), fire, fired);

        b_.SetInsertPoint(fire);
        llvm::Value* next = b_.CreateLoad(ptr, event_field<&rt_event::next_pend>(n));
        b_.CreateStore(null, event_field<&rt_event::next_pend>(n));
        b_.CreateStore(b_.getInt8(0), event_field<&rt_event::pending>(n));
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
    return std::max<uint64_t>(storage_.extent(slot_of(lv.gc_state_sig).ir_type).bytes, sizeof(void*));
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
    // A container method forms the place and enters no handle of its own.
    const CtxOverride  ov(*this, v);
    const SignalSlot&  s      = design_.slot_of(v.gc_state_sig);
    const StateRegion& region = design_.region_of(s.anchor);
    const bool     in_payload = !v.epoch_chain.empty();
    const bool     container  = in_payload || what == GcWrite::Container;
    const int64_t  sig_off    = static_cast<int64_t>(region.fields.offset(s.field));
    // Its place in the state is not known here (DesignEmitter::static_ptrs_).
    const bool     by_ptr     = s.anchor == SignalSlot::no_anchor && !env_->is_root;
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
        assert(region.flags != StateRegion::none && s.cflag_base != StateLayout::none &&
               "a signal that holds a container of handles is in a region with flag bytes");
        const int64_t flags_off = static_cast<int64_t>(region.fields.offset(region.flags)) + s.cflag_base;
        llvm::Value* rel = b_.CreateSub(addr_int, base_int);
        llvm::Value* idx = b_.CreateLShr(rel, b_.getInt64(RT_GC_CFLAG_SHIFT));
        llvm::Value*            ptr = nullptr;
        const PortLayout* const pl  = design_.port_of(s);
        if (llvm::Value* bound = pl != nullptr && pl->flag != no_port_elem ? bound_port(s) : nullptr;
            bound != nullptr) {
            llvm::Value* flags = b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(design_.port_ty(*pl), bound, pl->flag));
            ptr                = b_.CreateGEP(b_.getInt8Ty(), flags, idx);
        } else if (by_ptr) {
            ptr = b_.CreateGEP(b_.getInt8Ty(),
                               load_static_ptr(design_.static_flag_ptrs_[static_cast<uint32_t>(v.gc_state_sig)]), idx);
        } else {
            llvm::Value* off = b_.CreateAdd(idx, b_.getInt64(static_cast<uint64_t>(flags_off - sig_off)));
            ptr              = b_.CreateGEP(b_.getInt8Ty(), v.gc_state_base, off);
        }
        clean            = b_.CreateICmpEQ(b_.CreateLoad(b_.getInt8Ty(), ptr, "gc.flag"), b_.getInt8(0));
    } else {
        assert(region.cards != StateRegion::none && "a signal that holds a handle is in a region with card bytes");
        const int64_t cards_off = static_cast<int64_t>(region.fields.offset(region.cards));
        const PortLayout* const pl        = design_.port_of(s);
        llvm::Value*            bound     = pl != nullptr && pl->card != no_port_elem ? bound_port(s) : nullptr;
        llvm::Value*            ptr       = nullptr;
        if (bound != nullptr) {
            // Bound storage: where it lies, and so its card, is the binding's. The record and
            // the port are filled at start-up, so a loop of stores loads both once.
            const auto filled = [&](llvm::Value* load) {
                llvm::cast<llvm::LoadInst>(load)->setMetadata(llvm::LLVMContext::MD_invariant_load,
                                                              llvm::MDNode::get(ctx_, {}));
                return load;
            };
            ptr =
              filled(b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(design_.port_ty(*pl), filled(bound), pl->card)));
        } else if (by_ptr) {
            llvm::Value* state = b_.CreatePtrToInt(design_.sym(design_.state_global_), i64);
            llvm::Value* idx   = b_.CreateLShr(b_.CreateSub(addr_int, state), b_.getInt64(RT_GC_CARD_SHIFT));
            ptr                = b_.CreateGEP(b_.getInt8Ty(),
                                              load_static_ptr(design_.state_cards_ptr_), idx);
        } else {
            llvm::Value* rel =
              b_.CreateAdd(b_.CreateSub(addr_int, base_int), b_.getInt64(static_cast<uint64_t>(sig_off)));
            llvm::Value* idx = b_.CreateLShr(rel, b_.getInt64(RT_GC_CARD_SHIFT));
            llvm::Value* off = b_.CreateAdd(idx, b_.getInt64(static_cast<uint64_t>(cards_off - sig_off)));
            ptr              = b_.CreateGEP(b_.getInt8Ty(), v.gc_state_base, off);
        }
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
