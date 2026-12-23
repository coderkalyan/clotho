// How SystemVerilog data lies in memory: the size and alignment of a value of each type, and
// where the members of a struct or a class object are. This is the only place that decides it.
// A backend builds its types to match and asks here for every size and offset.

#pragma once

#include <bit>
#include <cassert>
#include <cstdint>
#include <map>
#include <span>
#include <utility>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "ir/InternPool.h"
#include "ir/TypeModel.h"

namespace clotho::ir {

struct Extent {
    uint64_t bytes = 0;
    uint32_t align = 1;

    friend bool operator==(const Extent&, const Extent&) = default;
};

// No storage is aligned more strictly than this.
inline constexpr uint32_t kStorageAlignMax = 16;

// An integer of any width: the next power of two in bytes up to 16, then a multiple of 16.
constexpr Extent integer_extent(uint64_t bits) {
    assert(bits > 0 && "an integer has a bit");
    const uint64_t bytes = (bits + 7) / 8;
    if (bytes <= kStorageAlignMax) {
        const uint64_t rounded = std::bit_ceil(bytes);
        return { rounded, static_cast<uint32_t>(rounded) };
    }
    return { (bytes + kStorageAlignMax - 1) / kStorageAlignMax * kStorageAlignMax, kStorageAlignMax };
}

// A pointer, or a handle.
inline constexpr Extent kWordExtent{ 8, 8 };

// The records the runtime keeps in place for these types. The backend checks each against the
// runtime's own declaration.
inline constexpr Extent kStringExtent{ 32, 8 };
inline constexpr Extent kDynArrayExtent{ 24, 8 };
inline constexpr Extent kQueueExtent{ 40, 8 };
inline constexpr Extent kAssocExtent{ 16, 8 };
inline constexpr Extent kEventObjectExtent{ 48, 8 };

// Fields one after another, each at the first offset its alignment allows.
class FieldLayout {
public:
    // The position of the new field.
    uint32_t add(Extent e) {
        assert(std::has_single_bit(e.align) && e.align <= kStorageAlignMax && e.bytes % e.align == 0);
        fields_.push_back({ (end() + e.align - 1) / e.align * e.align, e });
        align_ = align_ < e.align ? e.align : align_;
        return size() - 1;
    }

    uint32_t size() const {
        return static_cast<uint32_t>(fields_.size());
    }
    uint64_t offset(uint32_t field) const {
        assert(field < size() && "a field of this layout");
        return fields_[field].offset;
    }
    Extent field(uint32_t field) const {
        assert(field < size() && "a field of this layout");
        return fields_[field].extent;
    }
    // Where the last field ends.
    uint64_t end() const {
        return fields_.empty() ? 0 : fields_.back().offset + fields_.back().extent.bytes;
    }
    // Of the whole, with the padding that aligns the next one in an array.
    Extent extent() const {
        return { (end() + align_ - 1) / align_ * align_, align_ };
    }

private:
    struct Placed {
        uint64_t offset = 0;
        Extent   extent;
    };
    std::vector<Placed> fields_;
    uint32_t            align_ = 1;
};

// The planes of a packed or real value: one word for a 2-state value; for a 4-state one `must`
// and `may` side by side in one word, then a word for z where the value can hold it.
FieldLayout plane_layout(uint32_t width, bool four_state, bool has_z);

// The members of an unpacked struct, or the properties of a class, in declaration order, and
// where each lies. An object starts with its descriptor pointer, which is no property: first, so
// that a base class's layout begins that of every class derived from it (LRM 8.13).
class MemberLayout {
public:
    MemberLayout(std::span<const Field> members, FieldLayout layout, bool has_descriptor)
      : members_(members)
      , layout_(std::move(layout))
      , first_(has_descriptor ? 1 : 0) {
        assert(layout_.size() == first_ + members.size() && "a field for each member");
    }

    uint32_t size() const {
        return static_cast<uint32_t>(members_.size());
    }
    const Field& operator[](uint32_t member) const {
        return members_[member];
    }
    uint64_t offset(uint32_t member) const {
        return layout_.offset(field(member));
    }
    // The member's place in layout().
    uint32_t field(uint32_t member) const {
        return first_ + member;
    }
    bool has_descriptor() const {
        return first_ != 0;
    }
    const FieldLayout& layout() const {
        return layout_;
    }
    Extent extent() const {
        return layout_.extent();
    }

private:
    std::span<const Field> members_;
    FieldLayout            layout_;
    uint32_t               first_ = 0;
};

class StorageLayout {
public:
    explicit StorageLayout(const InternPool& pool) : pool_(pool) {}

    // Of a variable of type `type`. A class or an event is its handle.
    Extent extent(Ref type);

    // One number for all types whose variables have the same parts at the same offsets.
    uint32_t shape(Ref type);

    // Of a packed or real type, or a handle.
    FieldLayout planes(Ref type) const;

    // Of an unpacked struct, or of the object of a class. The reference stays good.
    const MemberLayout& members(Ref type);

    // Calls visit(leaf type, offset) for each leaf (types::any_leaf) of a variable of type `type`
    // at `base` whose type `wanted` accepts, by ascending offset.
    template <class Wanted, class Visit>
    void for_each_leaf(Ref type, uint64_t base, const Wanted& wanted, const Visit& visit) {
        const Type& t = types::type_of(pool_, type);
        if (t.kind == Type::Kind::UnpackedArray) {
            // A memory of plain values is not walked element by element to find nothing.
            if (!types::any_leaf(pool_, t.element, wanted)) {
                return;
            }
            const uint64_t stride = extent(t.element).bytes;
            const uint32_t count  = types::array_dim(t);
            for (uint32_t k = 0; k < count; ++k) {
                for_each_leaf(t.element, base + k * stride, wanted, visit);
            }
        } else if (t.kind == Type::Kind::Struct && !t.is_packed) {
            const MemberLayout& of = members(type);
            for (uint32_t k = 0; k < of.size(); ++k) {
                for_each_leaf(of[k].type, base + of.offset(k), wanted, visit);
            }
        } else if (wanted(type)) {
            visit(type, base);
        }
    }

private:
    Extent compute(Ref type);

    const InternPool&                                pool_;
    ankerl::unordered_dense::map<uint32_t, Extent>   extents_;
    ankerl::unordered_dense::map<uint32_t, uint32_t> shape_of_;
    std::map<std::vector<uint32_t>, uint32_t>        shapes_;
    // Segmented: members() hands out references.
    ankerl::unordered_dense::segmented_map<uint32_t, MemberLayout> members_;
};

} // namespace clotho::ir
