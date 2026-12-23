// How SystemVerilog data lies in memory: the size and alignment of a value of each type, and
// where the members of a struct or a class object are. This is the only place that decides it.
// A backend builds its types to match and asks here for every size and offset.

#pragma once

#include <bit>
#include <cassert>
#include <cstdint>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "ir/InternPool.h"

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
        return fields_[field].offset;
    }
    Extent field(uint32_t field) const {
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

class StorageLayout {
public:
    explicit StorageLayout(const InternPool& pool) : pool_(pool) {}

    // Of a variable of type `type`. A class or an event is its handle.
    Extent extent(Ref type);

    // Of a packed or real type, or a handle.
    FieldLayout planes(Ref type) const;

    // Of an unpacked struct, by declaration order; of the object of a class, whose field 0 is
    // the descriptor pointer and whose property k is field k + 1.
    const FieldLayout& members(Ref type);

private:
    Extent compute(Ref type);

    const InternPool&                                pool_;
    ankerl::unordered_dense::map<uint32_t, Extent> extents_;
    // Segmented: members() hands out references.
    ankerl::unordered_dense::segmented_map<uint32_t, FieldLayout> members_;
};

} // namespace clotho::ir
