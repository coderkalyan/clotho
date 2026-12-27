#pragma once

#include "InternPool.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>

// The single type-classification vocabulary shared by the frontend lowerer
// (src/lower/) and the LLVM backend (src/ir/llvm/).
//
// Both sides used to carry their own near-identical predicate sets — five pairs
// were textual clones — so a change to one silently diverged from the other.
// Everything either side needs to know about a type's storage, copy semantics
// and lifetime is derived here, from `Type::Kind` alone.
//
// See docs/design/data-model.md for the model these functions encode.
namespace clotho::ir::types {

// Storage class of a type: the only classification the storage, copy, ABI and
// lifetime paths consult. Total over Type::Kind.
enum class StorageClass : uint8_t {
    // Valueless (a void function return, a void tagged-union member).
    Void,
    // One plane-packed slot: `{ i(2W) }`, `{ i(2W), iW }`, or the native `{ iW }`.
    // Covers every integral kind, `real` / `shortreal`, a PACKED struct or
    // union (which is a single bit vector, LRM 7.2.1 / 7.3.1), and a class
    // handle or chandle (a 64-bit word with reference semantics).
    Plane,
    // A fixed-size POD handle embedded in its parent, owning at most one heap
    // allocation. Copy is a deep copy or an ownership transfer; destruction is a
    // deinit. A string is an `rt_string`; a container an `rt_dynarr`, `rt_queue`
    // or `rt_assoc`.
    String,
    Container,
    // A recursive image with one slot per member / element, addressed by a GEP
    // path: an UNPACKED struct, or a fixed unpacked array.
    Aggregate,
};

inline const Type& type_of(const InternPool& pool, Ref ref) {
    return std::get<Type>(pool.get(ref));
}

inline StorageClass storage_class(const InternPool& pool, Ref ref) {
    switch (type_of(pool, ref).kind) {
        case Type::Kind::Void:
            return StorageClass::Void;
        case Type::Kind::String:
            return StorageClass::String;
        case Type::Kind::DynArray:
        case Type::Kind::Queue:
        case Type::Kind::Assoc:
            return StorageClass::Container;
        case Type::Kind::UnpackedArray:
            return StorageClass::Aggregate;
        case Type::Kind::Struct:
            // A packed struct / union is one bit vector; only the unpacked form
            // has per-member storage.
            return type_of(pool, ref).is_packed ? StorageClass::Plane : StorageClass::Aggregate;
        default:
            // Logic, Bit, PackedArray, Real, ShortReal, Class.
            return StorageClass::Plane;
    }
}

inline bool is_aggregate(const InternPool& pool, Ref ref) {
    return storage_class(pool, ref) == StorageClass::Aggregate;
}

// -- Exact-kind tests --

inline bool is_string(const InternPool& pool, Ref ref) {
    return type_of(pool, ref).kind == Type::Kind::String;
}
inline bool is_dynarr(const InternPool& pool, Ref ref) {
    return type_of(pool, ref).kind == Type::Kind::DynArray;
}
inline bool is_queue(const InternPool& pool, Ref ref) {
    return type_of(pool, ref).kind == Type::Kind::Queue;
}
inline bool is_assoc(const InternPool& pool, Ref ref) {
    return type_of(pool, ref).kind == Type::Kind::Assoc;
}

// A heap-backed CONTAINER handle (dynamic array, queue, associative array):
// StorageClass::Container. These share the by-pointer deep-copy
// subroutine ABI, carry a relocation epoch (docs/design/data-model.md),
// and hold elements described by an rt_elem_ops descriptor.
inline bool is_container(const InternPool& pool, Ref ref) {
    switch (type_of(pool, ref).kind) {
        case Type::Kind::DynArray:
        case Type::Kind::Queue:
        case Type::Kind::Assoc:
            return true;
        default:
            return false;
    }
}

// Whether a variable of the type is copied, passed and returned by the address of its storage,
// which reaches 4-state leaves: an aggregate or a container. (So is a string, which has none.)
// Such a type has no value form, so reading a place of it yields the place; every other type, a
// string included, is read as the value a load produces.
inline bool is_by_address(const InternPool& pool, Ref ref) {
    return is_aggregate(pool, ref) || is_container(pool, ref);
}

// A handle to a COLLECTED object: a class handle or a named-event handle. The
// word is the object's address, null being 0, so everything that makes a
// reference visible to the collector -- trace maps, root tables, element
// descriptors, key decoding, frame registration, the write barrier -- asks this
// one question. A chandle and a virtual interface are 64-bit words too, and are
// not: the collector allocated neither.
inline bool is_object_handle(const InternPool& pool, Ref ref) {
    const Type::Kind kind = type_of(pool, ref).kind;
    return kind == Type::Kind::Class || kind == Type::Kind::Event;
}

// -- Recursive structure --

// Element count of one unpacked-array dimension.
inline uint32_t array_dim(const Type& t) {
    const int64_t span = int64_t{ t.left } - t.right;
    return static_cast<uint32_t>((span >= 0 ? span : -span) + 1);
}

// The declared index of the element at 0-based position `pos` of one unpacked-array
// dimension, which counts from the left bound toward the right one.
inline int64_t array_index(const Type& t, uint32_t pos) {
    return t.left <= t.right ? int64_t{ t.left } + pos : int64_t{ t.left } - pos;
}

// The number of unpacked-array dimensions of a type.
inline uint32_t array_rank(const InternPool& pool, Ref ref) {
    const Type& t = type_of(pool, ref);
    return t.kind == Type::Kind::UnpackedArray ? 1 + array_rank(pool, t.element) : 0;
}

// Zero-based storage position along one unpacked-array dimension of the
// declared-range index `index`, normalized the way the backend's fixed_elem_pos
// does for a run-time index: an ascending `[l:r]` counts up from `l`, a
// descending one down from it. nullopt when the index misses the dimension
// (LRM 7.4.5: a read yields the element default, a write is a no-op).
inline std::optional<uint32_t> elem_position(const Type& t, int64_t index) {
    const int64_t left = t.left;
    const int64_t pos  = t.left <= t.right ? index - left : left - index;
    if (pos < 0 || pos >= static_cast<int64_t>(array_dim(t))) {
        return std::nullopt;
    }

    return static_cast<uint32_t>(pos);
}

// The non-array leaf type of a (possibly multidimensional) unpacked array;
// the type itself when it is not an unpacked array.
inline Ref leaf_type(const InternPool& pool, Ref ref) {
    const Type& t = type_of(pool, ref);
    return t.kind == Type::Kind::UnpackedArray ? leaf_type(pool, t.element) : ref;
}

// The var_type of a $var (LRM 21.7.2.1), or None for a declared type that has
// none: a chandle, a covergroup handle or an unpacked union.
enum class VcdVarType : uint8_t {
    Reg,
    Integer,
    Time,
    Real,
    Realtime,
    Event,
    Wire,
    Tri,
    Tri0,
    Tri1,
    Triand,
    Trior,
    Trireg,
    Wand,
    Wor,
    Supply0,
    Supply1,
    None,
};

inline const char* vcd_var_type_name(VcdVarType type) {
    switch (type) {
        case VcdVarType::Reg:
            return "reg";
        case VcdVarType::Integer:
            return "integer";
        case VcdVarType::Time:
            return "time";
        case VcdVarType::Real:
            return "real";
        case VcdVarType::Realtime:
            return "realtime";
        case VcdVarType::Event:
            return "event";
        case VcdVarType::Wire:
            return "wire";
        case VcdVarType::Tri:
            return "tri";
        case VcdVarType::Tri0:
            return "tri0";
        case VcdVarType::Tri1:
            return "tri1";
        case VcdVarType::Triand:
            return "triand";
        case VcdVarType::Trior:
            return "trior";
        case VcdVarType::Trireg:
            return "trireg";
        case VcdVarType::Wand:
            return "wand";
        case VcdVarType::Wor:
            return "wor";
        case VcdVarType::Supply0:
            return "supply0";
        case VcdVarType::Supply1:
            return "supply1";
        case VcdVarType::None:
            break;
    }
    return nullptr;
}

// What a value change dump says of a variable that its declaration tells and the
// IR type does not (LRM 21.7.2, 21.7.5). The default is that of storage the
// compiler adds, which has no $var line of its own.
struct VcdDecl {
    // The name the declaration gives, as written: a dump writes it, and a flattened name of
    // the instance it belongs to carries a hierarchy this name does not.
    std::string name;
    VcdVarType  var_type = VcdVarType::Reg;
    // A vector, whose reference carries the index range `[msb:lsb]`; for an
    // unpacked array, that of its elements.
    bool    is_vector = false;
    int32_t msb       = 0;
    int32_t lsb       = 0;
    // The bounds of an unpacked array's dimension, which name its elements. A
    // port's may differ from those of the storage it shares.
    int32_t elem_left  = 0;
    int32_t elem_right = 0;

    bool operator==(const VcdDecl&) const = default;
};

// What a value change dump makes of a signal (LRM 21.7.5).
enum class VcdForm : uint8_t {
    // A bit vector, a real, a named event, or a one-dimensional unpacked array of
    // vectors or reals.
    Value,
    // No VCD type, so it is left out: a chandle, a covergroup handle, an unpacked
    // union, a virtual interface, or an array of these or of events.
    Omitted,
    // No $var holds it, whole or by element.
    String,
    Queue,
    DynArray,
    Assoc,
    Class,
    UnpackedStruct,
    // More than one unpacked dimension, of elements that each have a form.
    Multidimensional,
};

// `declared` is SignalInfo::vcd.var_type: a chandle, a covergroup handle and an
// unpacked union lower to integers, so only the declaration tells them apart.
inline VcdForm vcd_form(const InternPool& pool, Ref ref, VcdVarType declared) {
    const Type& outer = type_of(pool, ref);
    const bool  array = outer.kind == Type::Kind::UnpackedArray;
    const Type& leaf  = type_of(pool, leaf_type(pool, ref));
    switch (leaf.kind) {
        case Type::Kind::String:
            return VcdForm::String;
        case Type::Kind::Queue:
            return VcdForm::Queue;
        case Type::Kind::DynArray:
            return VcdForm::DynArray;
        case Type::Kind::Assoc:
            return VcdForm::Assoc;
        case Type::Kind::Class:
            return VcdForm::Class;
        case Type::Kind::Struct:
            if (!leaf.is_packed) {
                return VcdForm::UnpackedStruct;
            }
            break;
        default:
            break;
    }
    if (declared == VcdVarType::None || leaf.kind == Type::Kind::VirtualIface ||
        (array && leaf.kind == Type::Kind::Event)) {
        return VcdForm::Omitted;
    }
    if (array && type_of(pool, outer.element).kind == Type::Kind::UnpackedArray) {
        return VcdForm::Multidimensional;
    }
    return VcdForm::Value;
}

// What a diagnostic calls a type whose elements have no $var form, else nullptr.
// A multidimensional array of elements that have one gets its own diagnostic.
inline const char* vcd_element_refusal(VcdForm form) {
    switch (form) {
        case VcdForm::String:
            return "string";
        case VcdForm::Queue:
            return "queue";
        case VcdForm::DynArray:
            return "dynamic array";
        case VcdForm::Assoc:
            return "associative array";
        case VcdForm::Class:
            return "class handle";
        case VcdForm::UnpackedStruct:
            return "unpacked struct";
        case VcdForm::Value:
        case VcdForm::Omitted:
        case VcdForm::Multidimensional:
            break;
    }
    return nullptr;
}

// Total leaf count across every unpacked-array dimension; 1 for a non-array.
// This is the stride unit of the FLAT array storage model.
inline uint32_t array_leaf_count(const InternPool& pool, Ref ref) {
    const Type& t = type_of(pool, ref);
    if (t.kind != Type::Kind::UnpackedArray) {
        return 1;
    }
    return array_dim(t) * array_leaf_count(pool, t.element);
}

// Whether a type contains an UNPACKED STRUCT at any array nesting depth. Such a
// type has no flat bit image, so it always takes the recursive aggregate
// storage mirror. Narrower than is_agg_abi: false for a plain scalar-element
// array, which is flat in module storage but still passed by pointer.
inline bool contains_struct(const InternPool& pool, Ref ref) {
    const Type& t = type_of(pool, ref);
    if (t.kind == Type::Kind::UnpackedArray) {
        return contains_struct(pool, t.element);
    }
    return t.kind == Type::Kind::Struct && !t.is_packed;
}

// Whether a type crosses the subroutine boundary by pointer: any fixed unpacked
// array, or an unpacked struct. The actual and the formal have one layout
// (mark_never_z). Exactly StorageClass::Aggregate, named for the ABI role it plays.
inline bool is_agg_abi(const InternPool& pool, Ref ref) {
    return is_aggregate(pool, ref);
}

// Whether a type needs the recursive aggregate storage mirror rather than a
// flat plane slot or `[N x slot]`: it contains an unpacked struct, or an array
// dimension over a container element whose per-cell init/deinit/copy only the
// recursive walk provides.
inline bool needs_agg_storage(const InternPool& pool, Ref ref) {
    const Type& t = type_of(pool, ref);
    if (t.kind == Type::Kind::UnpackedArray) {
        return is_container(pool, t.element) || needs_agg_storage(pool, t.element);
    }
    return t.kind == Type::Kind::Struct && !t.is_packed;
}

// Whether `pred` holds for the type of a leaf: a part of the value that is neither an unpacked
// array nor an unpacked struct. A container is a leaf, as its elements are stored elsewhere.
template <class Pred>
bool any_leaf(const InternPool& pool, Ref ref, const Pred& pred) {
    const Type& t = type_of(pool, ref);
    if (t.kind == Type::Kind::UnpackedArray) {
        return any_leaf(pool, t.element, pred);
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        return std::ranges::any_of(pool.struct_fields(t.fields_id),
                                   [&](const Field& f) { return any_leaf(pool, f.type, pred); });
    }
    return pred(ref);
}

// Whether a type owns heap anywhere — a string or container leaf at any struct / array
// nesting depth — so its storage needs a deinit walk and its copy cannot be a
// memcpy.
inline bool has_heap_leaf(const InternPool& pool, Ref ref) {
    return any_leaf(pool, ref, [&](Ref leaf) {
        const StorageClass c = storage_class(pool, leaf);
        return c == StorageClass::String || c == StorageClass::Container;
    });
}

// Whether a leaf under `ref` is 4-state, at any struct / array / container
// nesting depth: a 4-state integral. A string, a real, a handle and a 2-state
// integral carry no x or z. Decides the domain of a whole-aggregate compare.
inline bool has_four_state_leaf(const InternPool& pool, Ref ref) {
    return any_leaf(pool, ref, [&](Ref leaf) {
        if (is_container(pool, leaf)) {
            return has_four_state_leaf(pool, type_of(pool, leaf).element);
        }
        return storage_class(pool, leaf) == StorageClass::Plane && pool.layout(leaf).domain == Domain::Four;
    });
}

// Whether a type has a leaf that must be CONSTRUCTED per storage location rather
// than copied from a constant power-on image: an event leaf binds a NEW event
// object (LRM Table 6-7), which no fixed byte pattern can express.
//
// Deliberately separate from has_heap_leaf: an event leaf owns no heap, needs no
// deinit, and IS trivially copyable -- copying the handle merges the two locations
// onto one object, which is exactly LRM 15.5.5's `a = b`. Only construction differs.
inline bool has_ctor_leaf(const InternPool& pool, Ref ref) {
    return any_leaf(pool, ref, [&](Ref leaf) { return type_of(pool, leaf).kind == Type::Kind::Event; });
}

// What giving an object's property its uninitialized value does to a leaf of it (LRM 8.7):
// an event is kept, as the object was built with it and code may hold it; a container is
// emptied in place, as delete() does; anything else is written over.
enum class LeafReset : uint8_t { Keep, Empty, Rewrite };

inline LeafReset leaf_reset(const InternPool& pool, Ref leaf) {
    if (type_of(pool, leaf).kind == Type::Kind::Event) {
        return LeafReset::Keep;
    }
    return is_container(pool, leaf) ? LeafReset::Empty : LeafReset::Rewrite;
}

// Whether a type is `string`, or an unpacked array whose leaf element is. This
// is the FLAT string-array storage question, not "does it contain a string" —
// see contains_string for that.
inline bool is_string_leaf_array(const InternPool& pool, Ref ref) {
    return is_string(pool, leaf_type(pool, ref));
}

// Whether a signal of type `ref` takes aggregate storage. A string array keeps its own.
// `force_agg` is SignalInfo::force_agg.
inline bool signal_in_agg_storage(const InternPool& pool, Ref ref, bool force_agg) {
    return !is_string_leaf_array(pool, ref) && (needs_agg_storage(pool, ref) || (force_agg && is_agg_abi(pool, ref)));
}

// Whether a subroutine's local of type `ref` takes aggregate storage: every unpacked array and
// struct in a frame has the layout it is passed with.
inline bool local_in_agg_storage(const InternPool& pool, Ref ref) {
    return needs_agg_storage(pool, ref) || is_agg_abi(pool, ref);
}

// Whether a `string` appears anywhere in the type, through struct members,
// array dimensions and container elements alike. An associative array's key does
// not count: the key encoder handles it, not storage.
inline bool contains_string(const InternPool& pool, Ref ref) {
    return any_leaf(pool, ref, [&](Ref leaf) {
        return is_string(pool, leaf) ||
               (is_container(pool, leaf) && contains_string(pool, type_of(pool, leaf).element));
    });
}

} // namespace clotho::ir::types
