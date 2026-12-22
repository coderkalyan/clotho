// The constant tables by which the runtime encodes and decodes struct, unpacked-array and
// container keys of associative arrays (rt_key_table in runtime/Runtime.h).

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

namespace {

// Appends `f`, or extends the last field by it where the two are one run of equal places.
void add_key_field(std::vector<KeyField>& fields, const KeyField& f) {
    if (!fields.empty()) {
        KeyField& last = fields.back();
        KeyField  same = f;
        same.offset    = last.offset;
        same.count     = last.count;
        if (same == last && f.offset == last.offset + last.count * last.stride) {
            last.count += f.count;
            return;
        }
    }
    fields.push_back(f);
}

uint64_t key_field_fixed_bytes(const KeyField& f) {
    switch (f.kind) {
        case rt_key_field_bits:
            return f.count * ((f.width + 7) / 8);
        case rt_key_field_object:
            return f.count * 8;
        case rt_key_field_string:
        case rt_key_field_dynarr:
        case rt_key_field_queue:
        case rt_key_field_assoc:
            return f.count * 4;
        case rt_key_field_group:
            return 0;
        default:
            llvm_unreachable("a key field has a known kind");
    }
}

} // namespace

// Appends the leaves of a value of type `type` stored at `offset`, in the order their bytes
// take in the key. `is_signed` is the signedness the containing struct, array or container
// gives a leaf. `flat_slot` is the element slot of an array in flat storage, null where the
// storage is the canonical mirror (agg_storage_ty).
void DesignEmitter::collect_key_fields(Ref                    type,
                                 bool                   is_signed,
                                 uint64_t               offset,
                                 llvm::StructType*      flat_slot,
                                 std::vector<KeyField>& out) {
    const llvm::DataLayout& dl = env_->llmod.getDataLayout();
    const Type&             t  = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        const auto* layout = dl.getStructLayout(llvm::cast<llvm::StructType>(agg_storage_ty(type)));
        uint32_t    k      = 0;
        for (const Field& f : mod_.pool.struct_fields(t.fields_id)) {
            collect_key_fields(f.type, f.is_signed, offset + layout->getElementOffset(k++), nullptr, out);
        }
        return;
    }
    if (t.kind == Type::Kind::UnpackedArray) {
        const uint64_t        stride = flat_slot != nullptr
                                         ? array_leaf_count(t.element) * dl.getTypeAllocSize(flat_slot).getFixedValue()
                                         : dl.getTypeAllocSize(agg_storage_ty(t.element)).getFixedValue();
        std::vector<KeyField> element;
        collect_key_fields(t.element, t.elem_signed, 0, flat_slot, element);
        KeyField f = element.front();
        if (element.size() == 1 && f.count * f.stride == stride) {
            f.offset = offset;
            f.count *= array_dim(t);
        } else {
            assert(flat_slot == nullptr && "a flat array has one leaf type");
            f       = KeyField{ .kind = rt_key_field_group, .offset = offset, .count = array_dim(t), .stride = stride };
            f.inner = key_table(t.element);
        }
        add_key_field(out, f);
        return;
    }
    KeyField f{ .offset = offset, .stride = dl.getTypeAllocSize(agg_storage_ty(type)) };
    if (t.kind == Type::Kind::String) {
        f.kind = rt_key_field_string;
    } else if (is_handle_type(type)) {
        f.kind = t.kind == Type::Kind::DynArray ? rt_key_field_dynarr
                 : t.kind == Type::Kind::Queue  ? rt_key_field_queue
                                                : rt_key_field_assoc;
        // The value of a nested associative array is encoded as unsigned.
        f.inner = key_table(t.element, t.kind != Type::Kind::Assoc && t.elem_signed);
        f.ops   = elem_ops_global(type);
        f.bound = t.kind == Type::Kind::Queue ? t.left : 0;
    } else {
        const Layout            lay  = mod_.pool.layout(type);
        llvm::StructType* const slot = flat_slot != nullptr ? flat_slot : agg_leaf_slot_ty(type);
        f.kind  = types::is_object_handle(mod_.pool, type) ? rt_key_field_object : rt_key_field_bits;
        f.width = lay.width == 0 ? 1 : lay.width;
        f.word  = static_cast<uint32_t>(dl.getTypeAllocSize(slot->getElementType(0)));
        f.z_off = slot->getNumElements() > 1 ? static_cast<uint32_t>(dl.getStructLayout(slot)->getElementOffset(1)) : 0;
        f.four_state = lay.domain == Domain::Four;
        f.is_signed  = is_signed;
        f.stride     = dl.getTypeAllocSize(slot);
        assert((f.kind != rt_key_field_object || (f.width == 64 && !f.four_state)) && "a handle is a 64-bit word");
    }
    add_key_field(out, f);
}

llvm::Constant* DesignEmitter::key_table(Ref type, bool is_signed, llvm::StructType* flat_slot) {
    const std::tuple cache_key{ type, is_signed, flat_slot };
    if (const auto it = env_->key_tables.find(cache_key); it != env_->key_tables.end()) {
        return it->second;
    }
    std::vector<KeyField> fields;
    collect_key_fields(type, is_signed, 0, flat_slot, fields);
    const auto pointer = [&](llvm::Constant* c) {
        return c != nullptr ? c : llvm::ConstantPointerNull::get(raw_ptr_ty());
    };
    uint64_t                     fixed_bytes = 0;
    std::vector<llvm::Constant*> rows;
    for (const KeyField& f : fields) {
        fixed_bytes += key_field_fixed_bytes(f);
        rows.push_back(llvm::ConstantStruct::get(key_field_ty(),
                                                 { b_.getInt32(f.kind),
                                                   b_.getInt32(f.width),
                                                   b_.getInt32(f.word),
                                                   b_.getInt32(f.z_off),
                                                   b_.getInt32(f.four_state ? 1 : 0),
                                                   b_.getInt32(f.is_signed ? 1 : 0),
                                                   b_.getInt64(f.offset),
                                                   b_.getInt64(f.count),
                                                   b_.getInt64(f.stride),
                                                   pointer(f.inner),
                                                   pointer(f.ops),
                                                   b_.getInt64(f.bound) }));
    }
    auto*                 rows_ty = llvm::ArrayType::get(key_field_ty(), rows.size());
    llvm::Constant* const image   = llvm::ConstantArray::get(rows_ty, rows);
    // Key types of one layout have one table, and so one specialized encoder.
    if (const auto it = env_->key_tables_by_rows.find(image); it != env_->key_tables_by_rows.end()) {
        env_->key_tables.emplace(cache_key, it->second);
        return it->second;
    }
    auto* rows_gv = new llvm::GlobalVariable(env_->llmod,
                                             rows_ty,
                                             /*isConstant=*/true,
                                             llvm::GlobalValue::InternalLinkage,
                                             image,
                                             "clotho.key.fields");
    auto* encode  = llvm::cast<llvm::Function>(RUNTIME_FN(rt_key_encode).getCallee());
    auto* table   = new llvm::GlobalVariable(
      env_->llmod,
      key_table_ty(),
      /*isConstant=*/true,
      llvm::GlobalValue::InternalLinkage,
      llvm::ConstantStruct::get(key_table_ty(),
                                { encode, rows_gv, b_.getInt64(rows.size()), b_.getInt64(fixed_bytes) }),
      "clotho.key.table");
    env_->key_tables.emplace(cache_key, table);
    env_->key_tables_by_rows.emplace(image, table);
    return table;
}

} // namespace clotho::ir::backend
