// The life of a value in memory: creating, copying, moving and destroying it, whatever its
// storage class. The walks over the parts of an aggregate are in Aggregates.cpp.

#include "ir/llvm/BodyEmitter.h"

#include <cassert>

namespace clotho::ir::backend {

using types::StorageClass;

void BodyEmitter::init_value(Ref type, llvm::Value* slot) {
    if (types::is_aggregate(mod_.pool, type)) {
        // The walk writes only the leaves that do not start as zero.
        const Extent extent = storage_.extent(type);
        b_.CreateMemSet(slot, b_.getInt8(0), extent.bytes, llvm::Align(extent.align));
        std::vector<llvm::Value*> path;
        emit_agg_init(type, slot, path, design_.agg_storage_ty(type));
        return;
    }
    blank_value(type, slot);
}

void BodyEmitter::blank_value(Ref type, llvm::Value* slot) {
    switch (types::storage_class(mod_.pool, type)) {
        case StorageClass::Plane: {
            const LeafShape s = design_.leaf_shape(type);
            store_slot_default(slot, s.slot_ty, s.width, s.four_state, s.has_z);
            return;
        }
        case StorageClass::String: {
            // All zero is the empty string. No alignment is claimed: a staged nonblocking
            // record holds its handle unaligned.
            static_assert(sizeof(rt_string) % sizeof(uint64_t) == 0);
            auto* const i64 = b_.getInt64Ty();
            for (uint64_t word = 0; word < sizeof(rt_string) / sizeof(uint64_t); ++word) {
                b_.CreateAlignedStore(b_.getInt64(0), b_.CreateConstInBoundsGEP1_64(i64, slot, word), llvm::Align(1));
            }
            return;
        }
        case StorageClass::Container:
            b_.CreateStore(llvm::Constant::getNullValue(handle_slot_ty(type)), slot);
            return;
        case StorageClass::Aggregate:
            b_.CreateMemCpy(slot, llvm::MaybeAlign(), design_.agg_proto_global(type), llvm::MaybeAlign(),
                            b_.getInt64(storage_.extent(type).bytes));
            return;
        case StorageClass::Void:
            llvm_unreachable("a void value has no storage");
    }
}

void BodyEmitter::reset_value(Ref type, llvm::Value* slot) {
    destroy_value(type, slot);
    // A destroyed container is already empty.
    if (!is_handle_type(type)) {
        blank_value(type, slot);
    }
}

void BodyEmitter::copy_value(Ref type, llvm::Value* dst, llvm::Value* src, const CopySite& site) {
    if (is_handle_type(type)) {
        // Unlike blank_value, this claims no alignment of `dst`.
        b_.CreateMemSet(dst, b_.getInt8(0), b_.getInt64(storage_.extent(type).bytes), llvm::MaybeAlign{ 1 });
    } else {
        blank_value(type, dst);
    }
    assign_value(type, dst, src, site);
}

void BodyEmitter::assign_value(Ref type, llvm::Value* dst, llvm::Value* src, const CopySite& site) {
    switch (types::storage_class(mod_.pool, type)) {
        case StorageClass::Plane:
            emit_agg_bytes_copy(dst, src, storage_.extent(type), site.changed);
            return;
        case StorageClass::String:
            if (site.changed != nullptr) {
                note_changed(site.changed, value_changes(type, dst, src));
            }
            b_.CreateCall(RUNTIME_FN(rt_string_assign), { dst, src, alloc_site_global(site.at, "string") });
            return;
        case StorageClass::Container: {
            if (site.changed != nullptr) {
                b_.CreateStore(value_changes(type, dst, src), site.changed);
            }
            const uint64_t bound = is_queue_type(type) ? queue_type_bound(type) : 0;
            // Only a bounded queue can overflow, so no other is named.
            emit_container_assign(dst, src, type, type, b_.getInt64(bound), site.at,
                                  bound != 0 ? site.name : std::string_view{});
            return;
        }
        case StorageClass::Aggregate: {
            if (!has_heap_leaf(type)) {
                emit_agg_bytes_copy(dst, src, storage_.extent(type), site.changed);
                return;
            }
            std::vector<llvm::Value*> path;
            emit_agg_transfer(type,
                              dst,
                              src,
                              path,
                              design_.agg_storage_ty(type),
                              site.changed,
                              [&](Ref part, llvm::Value* d, llvm::Value* s) { assign_value(part, d, s, site); });
            return;
        }
        case StorageClass::Void:
            llvm_unreachable("a void value has no storage");
    }
}

// Assign the container of type `from` at `src` to the one of type `to` at `dst`. For a queue,
// `bound` is the destination's and `name` the one to report an overflow of it with; for any
// other container neither is used.
void BodyEmitter::emit_container_assign(llvm::Value*      dst,
                                        llvm::Value*      src,
                                        Ref               to,
                                        Ref               from,
                                        llvm::Value*      bound,
                                        const SourceText& at,
                                        std::string_view  name) {
    llvm::Value* const ops = design_.elem_ops_global(to);
    if (is_assoc_type(to)) {
        assert(is_assoc_type(from) && "only an associative array can be assigned to one (LRM 7.9.9)");
        engine_call(RUNTIME_FN(rt_assoc_assign), { dst, src, ops, alloc_site_global(at, "associative array") });
        return;
    }
    assert(!is_assoc_type(from) && "an associative array can only be assigned to one (LRM 7.9.9)");
    if (is_queue_type(to)) {
        engine_call(is_queue_type(from) ? RUNTIME_FN(rt_queue_assign) : RUNTIME_FN(rt_queue_assign_dynarr),
                    { dst, src, ops, bound, alloc_site_global(at, "queue", name) });
        return;
    }
    engine_call(is_queue_type(from) ? RUNTIME_FN(rt_dynarr_assign_queue) : RUNTIME_FN(rt_dynarr_assign),
                { dst, src, ops, alloc_site_global(at, "dynamic array") });
}

void BodyEmitter::move_value(Ref type, llvm::Value* dst, llvm::Value* src) {
    switch (types::storage_class(mod_.pool, type)) {
        case StorageClass::Plane:
            emit_agg_bytes_copy(dst, src, storage_.extent(type), nullptr);
            return;
        case StorageClass::String:
            b_.CreateCall(RUNTIME_FN(rt_string_move), { dst, src });
            return;
        case StorageClass::Container: {
            llvm::Value* const ops = design_.elem_ops_global(type);
            if (is_assoc_type(type)) {
                engine_call(RUNTIME_FN(rt_assoc_move), { dst, src, ops });
                return;
            }
            engine_call(is_queue_type(type) ? RUNTIME_FN(rt_queue_move) : RUNTIME_FN(rt_dynarr_move),
                        { dst, src, ops });
            return;
        }
        case StorageClass::Aggregate: {
            // Part by part, since a container keeps its own epoch where it is.
            std::vector<llvm::Value*> path;
            emit_agg_transfer(type,
                              dst,
                              src,
                              path,
                              design_.agg_storage_ty(type),
                              nullptr,
                              [&](Ref part, llvm::Value* d, llvm::Value* s) { move_value(part, d, s); });
            return;
        }
        case StorageClass::Void:
            llvm_unreachable("a void value has no storage");
    }
}

bool BodyEmitter::assignment_keeps_value(Ref to, Ref from) const {
    if (to == from) {
        return true;
    }
    if (!is_queue_type(to) || !is_queue_type(from) ||
        std::get<Type>(mod_.pool.get(to)).element != std::get<Type>(mod_.pool.get(from)).element) {
        return false;
    }
    const uint64_t bound = queue_type_bound(to);
    return bound == 0 || (queue_type_bound(from) != 0 && queue_type_bound(from) <= bound);
}

void BodyEmitter::destroy_value(Ref type, llvm::Value* slot) {
    switch (types::storage_class(mod_.pool, type)) {
        case StorageClass::Plane:
            return;
        case StorageClass::String:
            b_.CreateCall(RUNTIME_FN(rt_string_deinit), { slot });
            return;
        case StorageClass::Container:
            if (is_assoc_type(type)) {
                // Destroying drops the pattern default too; `a.delete()` keeps it (rt_assoc_delete_all).
                engine_call(RUNTIME_FN(rt_assoc_reset), { slot, design_.elem_ops_global(type) });
                return;
            }
            engine_call(is_queue_type(type) ? RUNTIME_FN(rt_queue_delete_all) : RUNTIME_FN(rt_dynarr_delete),
                        { slot, design_.elem_ops_global(type) });
            return;
        case StorageClass::Aggregate: {
            if (!has_heap_leaf(type)) {
                return;
            }
            std::vector<llvm::Value*> path;
            emit_agg_deinit(type, slot, path, design_.agg_storage_ty(type));
            return;
        }
        case StorageClass::Void:
            llvm_unreachable("a void value has no storage");
    }
}

llvm::Value* BodyEmitter::value_changes(Ref type, llvm::Value* dst, llvm::Value* src) {
    if (is_handle_type(type)) {
        // A container's contents are not compared, as for any other assignment to one.
        return b_.getTrue();
    }
    assert(types::storage_class(mod_.pool, type) == StorageClass::String && "no comparison of this kind of value");
    // LRM 6.16: the value is the characters, not the handle.
    return b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_string_cmp), { dst, src }), b_.getInt32(0));
}

llvm::Value* BodyEmitter::value_ptr(Index value, Ref type) {
    if (is_handle_type(type)) {
        return container_ptr(place(value, Access::Read), type, HandleUse::Read);
    }
    if (types::is_aggregate(mod_.pool, type)) {
        return agg_read_ptr(place(value, Access::Read), type);
    }
    assert(types::storage_class(mod_.pool, type) == StorageClass::String && "a scalar has planes, not an address");
    return str_of(value);
}

llvm::Value* BodyEmitter::own_temp(Ref type, const char* name) {
    auto* temp = entry_alloca(design_.agg_storage_ty(type), name);
    // The alignment the runtime's handle types need.
    if (types::storage_class(mod_.pool, type) == StorageClass::String) {
        temp->setAlignment(llvm::Align(alignof(rt_string)));
    } else if (is_handle_type(type)) {
        temp->setAlignment(llvm::Align(8));
    }
    blank_value(type, temp);
    // Registered while empty at a fixed address; paired with Remove in release_body_values.
    emit_gc_container_roots(GcRootOp::Add, type, temp);
    member_.temps.push_back({ temp, type });
    return temp;
}

} // namespace clotho::ir::backend
