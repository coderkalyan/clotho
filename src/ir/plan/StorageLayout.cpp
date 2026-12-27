#include "ir/plan/StorageLayout.h"

#include <utility>
#include <variant>

namespace clotho::ir {

FieldLayout plane_layout(uint32_t width, bool four_state, bool has_z) {
    assert((four_state || !has_z) && "a 2-state value has no z");
    FieldLayout planes;
    planes.add(integer_extent(four_state ? 2 * uint64_t{ width } : width));
    if (has_z) {
        planes.add(integer_extent(width));
    }
    return planes;
}

FieldLayout StorageLayout::planes(Ref type) const {
    const Layout layout = pool_.layout(type);
    return plane_layout(layout.width == 0 ? 1 : layout.width, layout.domain == Domain::Four, layout.may_z);
}

Extent StorageLayout::extent(Ref type) {
    const auto key = static_cast<uint32_t>(type);
    if (const auto it = extents_.find(key); it != extents_.end()) {
        return it->second;
    }
    const Extent e = compute(type);
    extents_.emplace(key, e);
    return e;
}

Extent StorageLayout::compute(Ref type) {
    const Type& t = std::get<Type>(pool_.get(type));
    switch (t.kind) {
        case Type::Kind::UnpackedArray: {
            const Extent element = extent(t.element);
            return { types::array_dim(t) * element.bytes, element.align };
        }
        case Type::Kind::Struct:
            return t.is_packed ? planes(type).extent() : members(type).extent();
        case Type::Kind::String:
            return kStringExtent;
        case Type::Kind::DynArray:
            return kDynArrayExtent;
        case Type::Kind::Queue:
            return kQueueExtent;
        case Type::Kind::Assoc:
            return kAssocExtent;
        default:
            return planes(type).extent();
    }
}

uint32_t StorageLayout::shape(Ref type) {
    const auto key = static_cast<uint32_t>(type);
    if (const auto it = shape_of_.find(key); it != shape_of_.end()) {
        return it->second;
    }
    const Type& t = types::type_of(pool_, type);
    // The kind, and what the parts are.
    std::vector<uint32_t> parts{ static_cast<uint32_t>(t.kind) };
    switch (types::storage_class(pool_, type)) {
        case types::StorageClass::String:
        case types::StorageClass::Container:
            break;
        case types::StorageClass::Aggregate:
            if (t.kind == Type::Kind::UnpackedArray) {
                parts.push_back(types::array_dim(t));
                parts.push_back(shape(t.element));
            } else {
                for (const Field& f : pool_.struct_fields(t.fields_id)) {
                    parts.push_back(shape(f.type));
                }
            }
            break;
        default: {
            const Layout layout = pool_.layout(type);
            parts               = { static_cast<uint32_t>(Type::Kind::Bit), layout.width,
                                    layout.domain == Domain::Four ? 1u : 0u, layout.may_z ? 1u : 0u };
        }
    }
    const uint32_t n = shapes_.try_emplace(std::move(parts), static_cast<uint32_t>(shapes_.size())).first->second;
    shape_of_.emplace(key, n);
    return n;
}

const MemberLayout& StorageLayout::members(Ref type) {
    const auto key = static_cast<uint32_t>(type);
    if (const auto it = members_.find(key); it != members_.end()) {
        return it->second;
    }
    const Type& t         = std::get<Type>(pool_.get(type));
    const bool  is_object = t.kind == Type::Kind::Class;
    assert((is_object || (t.kind == Type::Kind::Struct && !t.is_packed)) && "a type with members");
    const auto  members = pool_.struct_fields(t.fields_id);
    FieldLayout fields;
    if (is_object) {
        fields.add(kWordExtent);
    }
    for (const Field& f : members) {
        fields.add(extent(f.type));
    }
    return members_.try_emplace(key, members, std::move(fields), is_object).first->second;
}

} // namespace clotho::ir
