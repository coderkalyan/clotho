#pragma once

// Interning pool: deduplicates types and values into a single unified handle
// space — every interned item gets one `Ref`, indexing one shared store. The
// instruction stream references items by that compact 4-byte slot instead of
// embedding the value.
//
// Dedup keeps the item bytes exactly once: the store (`items_`) is the single
// source of truth, and the dedup set holds only u32 indices, hashing and
// comparing them by dereferencing back into the store.

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <ankerl/unordered_dense.h>

namespace clotho::ir {

// Handle to any interned item (type or value).
enum class Ref : uint32_t {
    // Absent reference.
    Invalid = std::numeric_limits<uint32_t>::max(),
};

// State encoding of a value, as the number of bit-planes it stores. A value of
// width W is `plane count` parallel packed W-bit planes (bit-sliced), val plane
// first. The enumerator value IS the plane count.
enum class Domain : uint8_t {
    // 2-state: val plane only (0, 1).
    Two = 1,
    // 4-state: val then xz plane, VPI 0=(0,0) 1=(1,0) X=(1,1) Z=(0,1).
    Four = 2,
};

// Canonical bytes of one plane for a packed value of the given width (IEEE-style
// sizing): W<=8 -> 1B, <=16 -> 2B, <=32 -> 4B, <=64 -> 8B, else ceil(W/64) words.
constexpr uint32_t plane_bytes(uint32_t width) {
    if (width == 0) {
        return 0;
    }
    if (width <= 8) {
        return 1;
    }
    if (width <= 16) {
        return 2;
    }
    if (width <= 32) {
        return 4;
    }
    if (width <= 64) {
        return 8;
    }

    return ((width + 63) / 64) * 8;
}

// The widest integer a value can be held in: LLVM's IntegerType::MAX_INT_BITS, which
// the backend asserts it equals (this layer does not see LLVM). Values of any width up to
// it are plain LLVM integers; a wider one has no
// representation, and the frontend refuses it at the declaration or expression that
// introduces the width.
constexpr uint32_t max_integer_bits = 1u << 23;

// The bits of the integer that holds a value: a 2-state value of width W is one
// integer of W bits, a 4-state one of 2W (its must and may planes side by side), so a
// 4-state value can be only half as wide. Wide, so that no width overflows it.
constexpr uint64_t integer_bits(uint32_t width, bool four_state) {
    return (four_state ? 2 : 1) * uint64_t{ width };
}

// A SystemVerilog type. Aliases (reg, int, byte, ...) are lowered to these
// before interning. Composite kinds refer to their element via another interned
// Ref, so the pool is self-referential and dedup stays meaningful.
struct Type {
    enum class Kind : uint8_t {
        // Valueless: void function / task returns.
        Void,
        // 4-state scalar bit (0, 1, x, z).
        Logic,
        // The `logic` of a variable that no part of the design ever gives a z
        // (mark_never_z): the same values and conversions as Logic, in storage without
        // a z word. The frontend makes only Logic.
        LogicNeverZ,
        // 2-state scalar bit (0, 1).
        Bit,
        // IEEE-754 double: SV `real` / `realtime` (LRM 6.12). 2-state — no x/z;
        // the value is the 64-bit bit pattern in a single val plane.
        Real,
        // IEEE-754 float: SV `shortreal` (LRM 6.12). 32-bit pattern, one plane.
        ShortReal,
        // Packed array / vector: contiguous bits of `element`, e.g. logic [7:0].
        PackedArray,
        // Unpacked array (memory): collection of `element` over [left:right].
        UnpackedArray,
        // Dynamic string (LRM §6.16). Not plane-sized: layout() reports width 0
        // and runtime storage is an opaque rt_string handle, so every consumer
        // must branch on the kind before using layout facts.
        String,
        // struct / union (LRM §7.2 / §7.3), declaration-order member list in the
        // pool's field-table side array (see `fields_id` / `struct_fields`).
        // Packed: a single bit-vector value (LRM 7.2.1) — `element`/`left`/
        // `right` describe it exactly like PackedArray, so it shares layout()'s
        // PackedArray math. Unpacked: a heterogeneous aggregate with no
        // plane-packed value representation (mirrors String's width-0 sentinel);
        // the backend owns its own storage layout for it.
        Struct,
        // Dynamic array (LRM §7.5): a runtime-sized vector of `element`. Not
        // plane-sized — layout() reports width 0 and runtime storage is an
        // opaque rt_dynarr handle ({ data, len }); consumers branch on the kind
        // and query `element` for the per-element slot. left/right are unused
        // (dynamic arrays are always 0-based [0:len-1]).
        DynArray,
        // Queue (LRM §7.10): a runtime-sized double-ended vector of `element`.
        // Not plane-sized — layout() reports width 0 and runtime storage is an
        // opaque rt_queue ring handle ({ base, head, len, cap }); consumers
        // branch on the kind and query `element` for the per-element slot.
        // `left` holds the queue bound (max index N of a `[$:N]` bounded queue,
        // so max size N+1; 0 means unbounded). right is unused; a queue is
        // always 0-based [0:len-1].
        Queue,
        // Associative array (LRM §7.8/7.9): a runtime-sized key->value map. Not
        // plane-sized — layout() reports width 0 and runtime storage is an
        // opaque rt_assoc handle (a pointer to an ankerl map + cached sorted key
        // index; see docs/design/containers.md). `element` is the
        // value type; `fields_id` stashes the interned KEY type Ref; `right` is
        // 1 for a wildcard index (`[*]`, LRM 7.8.1 — `fields_id` then names a
        // canonical unsigned integral placeholder) and 0 for a typed key. Keys
        // reach the runtime as normalized order-preserving byte spans, so
        // the runtime never learns the key kind. `left` unused.
        Assoc,
        // Class (LRM §8): a reference type. Not plane-sized — layout() reports
        // width 0 and the runtime value is a handle (a bare pointer to a heap
        // object body); the backend owns the body layout, built like an unpacked
        // struct over the property table. Reference semantics: assignment copies
        // the pointer, `==` is identity, `null` is a distinct state (contrast the
        // DynArray/Queue/String handle kinds, which are value types that
        // deep-copy). `fields_id` is the declaration-order property table (reused
        // Field machinery); crucially it is UNIQUE per class (intern_struct_fields
        // never dedups), which gives a class NOMINAL identity — two structurally
        // identical classes, even two empty ones, never unify. `element` holds the
        // base-class Ref for inheritance (Invalid in V1). See docs/design/classes.md.
        Class,
        // Named event (LRM §15.5): a reference type, like Class. The value is a
        // 64-bit handle, the address of a collected event object that carries the
        // trigger timestamp, the intrusive waiter list head and the `->>` pending
        // state. Handle semantics per LRM 15.5.5: assignment aliases the same sync
        // object (`a = b` merges), `==` is identity, and `null` is the all-zero
        // handle -- so it is also the power-on default Table 7-1 asks for.
        // Plane-sized so every storage class, container and call-ABI path carries
        // it with no special case, exactly as a class handle is. See
        // docs/design/events.md.
        Event,
        // Virtual interface (LRM §25.9): a reference type, like Class and Event.
        // The value is a 64-bit handle to one elaborated interface instance -- the
        // address of that instance's runtime context record, whose field 0 is the
        // instance's state base. Every instance of one interface definition lays
        // its signals out identically, so a member reached through the handle is
        // that one runtime base plus a compile-time def-local field index.
        //
        // Only assignment, `==`/`!=` and `null` apply to the variable itself (LRM
        // 25.9), all of which the plane machinery already gives. The IR carries no
        // per-interface type identity: slang polices which instance may be assigned
        // to which variable (parameters and modport are part of the type), so one
        // interned kind serves every virtual interface in the design, exactly as
        // one Event kind serves every event. See docs/design/classes.md.
        VirtualIface,
    };

    // Discriminant for this type.
    Kind kind = Kind::Void;
    // Kind::Queue / DynArray / UnpackedArray: the element is a signed integral. The
    // runtime sorts and prints (`%p`) a container's elements as signed numbers, and
    // an associative array keyed by the container orders them so. Kind::Assoc: the
    // KEY is a signed integral, which fixes the order the map keeps its entries in
    // (LRM 7.8.4). A container's ordering belongs to its type; an integer type
    // carries only width and domain, and an opcode says how to read a value's sign.
    bool elem_signed = false;
    // Kind::Struct only: true for a packed struct/union (bit-vector value
    // semantics), false for unpacked (aggregate storage).
    bool is_packed = false;
    // Kind::Struct only: true for a union (LRM 7.3) — every member overlays the
    // same storage. A packed union shares the flat-bit-vector path (all field
    // bit_offsets 0); an unpacked union is a byte blob sized to its largest
    // member that a member select re-roots into. Zero for a struct/class, so
    // Type stays padding-free (unique object representations).
    bool is_union = false;
    // Element type, for PackedArray / UnpackedArray, and packed Struct (the
    // scalar - logic or bit - whose domain the whole packed value shares).
    Ref element = Ref::Invalid;
    // Declared most-significant bound [left:right], for array kinds and packed
    // Struct (width - 1, mirroring PackedArray's convention). Signed: an
    // unpacked dimension may be declared with a negative bound (LRM 7.4.2).
    int32_t left = 0;
    // Declared least-significant bound [left:right], for array kinds and packed
    // Struct (always 0).
    int32_t right = 0;
    // Kind::Struct only: index into the pool's struct field-table side array.
    uint32_t fields_id = 0;

    bool operator==(const Type&) const = default;
};

static_assert(std::has_unique_object_representations_v<Type>,
              "Type must stay padding-free: its bytes are hashed directly");

// One declared member of a struct/union type, in declaration order. Plain
// 16-byte data: the member name lives in the pool's flat name arena, resolved
// via InternPool::field_name.
struct Field {
    // Byte range of the declared member name in the pool's name arena (LRM
    // 7.2.1 / 7.3: struct/union members are always named).
    uint32_t name_at  = 0;
    uint32_t name_len = 0;
    // Field's own interned type.
    Ref type = Ref::Invalid;
    // Bit offset from the LSB (packed; LRM 7.2.1 - first declared member is
    // the most-significant) or the declaration index (unpacked members are
    // addressed by position, not a flat bit offset).
    uint32_t bit_offset = 0;
    // The member is a signed integral: an associative array keyed by the unpacked
    // struct orders this member as a signed number (see Type::elem_signed).
    bool is_signed = false;
};

// Build-time form of one Field row handed to intern_struct_fields; the pool
// copies the name into its arena.
struct FieldRow {
    std::string_view name;
    Ref              type       = Ref::Invalid;
    uint32_t         bit_offset = 0;
    bool             is_signed  = false;
};

// An interned value, in the canonical plane-packed format shared with runtime
// state. Equality / hashing are content-based and live in the pool (spilled
// bytes need the side array to resolve), so this carries no operator==.
struct Value {
    // Type of this value (gives width and domain via the pool's layout).
    Ref type = Ref::Invalid;
    // Total canonical bytes across all planes.
    uint32_t byte_count = 0;
    // Canonical plane bytes, val plane first: inline when they fit, else an
    // offset into the pool's value-byte side array.
    union {
        uint8_t  inline_bytes[16];
        uint32_t spill_offset;
    } data{};
};

// One entry in the unified store: a type or a value.
using Item = std::variant<Type, Value>;

// Largest value that stores its bytes inline rather than spilling.
inline constexpr uint32_t kInlineValueBytes = sizeof(Value{}.data.inline_bytes);

// Resolve a value's canonical bytes against the pool's spill array.
inline std::span<const uint8_t> value_bytes(const Value& v, const std::vector<uint8_t>& spill) {
    if (v.byte_count <= kInlineValueBytes) {
        return { v.data.inline_bytes, v.byte_count };
    }

    return { spill.data() + v.data.spill_offset, v.byte_count };
}

} // namespace clotho::ir

// wyhash for interned types. Type is padding-free (explicit reserved byte,
// static_assert above), so its object bytes hash directly — no marshalling.
template<>
struct ankerl::unordered_dense::hash<clotho::ir::Type> {
    using is_avalanching = void;

    auto operator()(const clotho::ir::Type& t) const noexcept -> uint64_t {
        const auto bytes = std::bit_cast<std::array<uint8_t, sizeof(clotho::ir::Type)>>(t);
        return detail::wyhash::hash(bytes.data(), bytes.size());
    }
};

namespace clotho::ir {

// Canonical comparison form of an item: a type, or a value's (type, bytes).
// Both stored indices and not-yet-interned candidates resolve to this, so
// hashing and equality have a single implementation (hash_view / eq_view), and a
// candidate can be probed without first being placed in the store.
struct ItemView {
    bool                     is_type    = false;
    Type                     type       = {};
    Ref                      value_type = Ref::Invalid;
    std::span<const uint8_t> value_bytes;
};

// Resolve a stored item to its view (values dereference the spill array).
inline ItemView view_of(const Item& item, const std::vector<uint8_t>& spill) {
    if (const Type* t = std::get_if<Type>(&item)) {
        return { .is_type = true, .type = *t };
    }
    const Value& v = std::get<Value>(item);

    return { .is_type = false, .value_type = v.type, .value_bytes = value_bytes(v, spill) };
}

inline uint64_t hash_view(const ItemView& v) {
    if (v.is_type) {
        return ankerl::unordered_dense::hash<Type>{}(v.type);
    }
    const uint64_t h = ankerl::unordered_dense::detail::wyhash::hash(v.value_bytes.data(), v.value_bytes.size());

    return ankerl::unordered_dense::detail::wyhash::hash(h ^ (static_cast<uint64_t>(v.value_type) + 1));
}

inline bool eq_view(const ItemView& a, const ItemView& b) {
    if (a.is_type != b.is_type) {
        return false;
    }
    if (a.is_type) {
        return a.type == b.type;
    }

    return a.value_type == b.value_type && a.value_bytes.size() == b.value_bytes.size() &&
           std::equal(a.value_bytes.begin(), a.value_bytes.end(), b.value_bytes.begin());
}

// Cached layout facts derived from a type (memoized per Ref in the pool).
struct Layout {
    // State encoding / plane count.
    Domain domain = Domain::Two;
    // Flattened packed width in bits.
    uint32_t width = 0;
    // Canonical bytes of a whole value: plane_count * plane_bytes(width).
    uint32_t byte_count = 0;
    // The storage needs a word for z.
    bool may_z = false;
};

class InternPool {
public:
    // Built-in scalar types, interned at construction.
    Ref void_type;
    // 1-bit unsigned logic / bit.
    Ref logic_type;
    Ref bit_type;
    // Dynamic string.
    Ref string_type;
    // Named event: the 64-bit handle to a sync object (LRM 15.5.5).
    Ref event_type;
    // Virtual interface: the 64-bit handle to an interface instance (LRM 25.9).
    Ref viface_type;
    // IEEE-754 double / float (SV real, realtime / shortreal).
    Ref real_type;
    Ref shortreal_type;

    InternPool();

    // Non-movable: the dedup set's hash/eq hold pointers to items_ / value_bytes_.
    InternPool(const InternPool&)            = delete;
    InternPool& operator=(const InternPool&) = delete;

    // Intern an item (used for types). Returns a stable deduplicated handle.
    Ref put(const Item& item);

    // The packed integer type of `width` bits in the given domain: `bit` / `logic`
    // for one bit, else the packed array of them [width-1:0]. A type carries width
    // and domain only.
    Ref int_type(uint32_t width, bool four_state);

    // `type` with each of its `logic` parts made the kind that can hold z or the kind that
    // cannot. `may_z` has the answer for each leaf of the type, in the order of declaration
    // (ZLeaves). A leaf that is no `logic` value, a container included, stays as it is. The
    // variants of a struct type are interned: equal answers give equal types, and a struct
    // whose every member can hold z is the declared type.
    Ref with_z(Ref type, std::span<const uint8_t> may_z);

    // Intern a value from its canonical plane bytes (length must match the
    // type's layout).
    Ref put_value(Ref type, std::span<const uint8_t> bytes);
    // Intern a known integer value (width <= 64, 2- or 4-state); the xz plane,
    // if any, is all-zero. Asserts the type is not Real / ShortReal.
    Ref put_int(Ref type, uint64_t bits);
    // Intern a floating-point value as its IEEE-754 bit pattern (double for
    // Real, rounded to float for ShortReal).
    Ref put_real(Ref type, double value);

    // Whether the type is Real / ShortReal.
    bool is_float(Ref type) const;

    const Item& get(Ref ref) const;
    // Canonical bytes of an interned value.
    std::span<const uint8_t> bytes(Ref ref) const;

    // Packed layout (domain / width / size) of a type. Memoized: the raw
    // computation recurses through composite element types, and the backend
    // queries layouts repeatedly per signal / operand.
    Layout layout(Ref type) const;

    // Intern a struct/union's declaration-order field list, returning the id a
    // Type::Kind::Struct stores in `fields_id`. Not deduplicated against
    // existing entries (each struct/union AST symbol lowers its own field list
    // at most once — the caller is expected to cache by symbol, as
    // lower/Types.cpp's lower_type does).
    uint32_t intern_struct_fields(std::vector<FieldRow> rows);
    // Reserve an empty field-table id whose rows are filled later by
    // set_struct_fields. Breaks the forward-reference cycle of a Kind::Class whose
    // own property is a handle to itself: reserve the id, build + intern the class
    // Type (so the class Ref exists), cache it, lower the properties (a self-handle
    // now resolves), then fill. The rows are appended to the flat arena at fill
    // time (fields_id indexes field_runs_, so the run need not be contiguous with
    // the reservation). A value struct cannot contain itself, so only classes need
    // this.
    uint32_t reserve_struct_fields();
    // Fill an id reserved by reserve_struct_fields (appends its rows to the arena). A class
    // derived from this one starts with the first `inherited` rows; the others are only in
    // objects of this exact class. Without it a derived class starts with all of them.
    void set_struct_fields(uint32_t fields_id, std::vector<FieldRow> rows, std::optional<uint32_t> inherited = {});
    // How many fields of a class an object of a derived class starts with (LRM 8.13).
    uint32_t inherited_fields(uint32_t fields_id) const {
        return field_runs_[fields_id].inherited;
    }
    // Give each field of a filled table another type, in place. For a class, whose type is
    // known by its table: a struct gets a new one instead (with_z).
    void set_field_types(uint32_t fields_id, std::span<const Ref> types);
    // Declared member list of a Kind::Struct / Kind::Class type, in declaration
    // order (struct members / class properties). The rows live in one flat array,
    // so the span is invalidated by a later intern_struct_fields / set_struct_fields
    // — copy or re-fetch when interleaving with interning (only Lower can intern;
    // the backend's const pool never invalidates).
    std::span<const Field> struct_fields(uint32_t fields_id) const;
    // Declared name of a struct/union member (resolves the name-arena range).
    std::string_view field_name(const Field& f) const {
        return { field_names_.data() + f.name_at, f.name_len };
    }

    // Number of interned items. Every Ref is an index below this, so a whole-pool
    // walk is a counted loop; the IR printer uses it to describe each class type in
    // the pool exactly once.
    size_t item_count() const {
        return items_.size();
    }

    // What the IR printer prints for a class type in place of its body.
    struct ClassLabel {
        // Declared source name (LRM 8.3), empty when none was recorded: a
        // compiler-synthesized class, or one built straight into the pool.
        std::string_view name;
        // False when another class type in this pool carries the same name, which
        // happens both across scopes and because one ClassType lowers once per top
        // (each Lowerer mints its own nominal Ref). The printer then qualifies the
        // label with the Ref, so a label always names one class.
        bool unique;
    };

    // Record a class type's declared name, at the moment its Ref becomes the
    // design's handle on the class. This is what lets the printer name a class
    // rather than inline its body, which is what keeps `--emit ir` linear in the
    // class count (see Printer.cpp's render_class_label).
    void set_class_name(Ref class_ref, std::string_view name);
    // The label of a class type. An unregistered class answers an empty name.
    ClassLabel class_label(Ref class_ref) const;

private:
    // Transparent functors: a stored u32 index and an ItemView probe both fold
    // into the same view, so hashing / equality have one implementation and a
    // candidate can be looked up before it is stored.
    struct Hash {
        using is_transparent = void;
        using is_avalanching = void;
        const std::vector<Item>*    items;
        const std::vector<uint8_t>* spill;

        auto operator()(uint32_t i) const -> uint64_t {
            return hash_view(view_of((*items)[i], *spill));
        }
        auto operator()(const ItemView& v) const -> uint64_t {
            return hash_view(v);
        }
    };

    struct Eq {
        using is_transparent = void;
        const std::vector<Item>*    items;
        const std::vector<uint8_t>* spill;

        auto operator()(uint32_t a, uint32_t b) const -> bool {
            return eq_view(view_of((*items)[a], *spill), view_of((*items)[b], *spill));
        }
        auto operator()(uint32_t a, const ItemView& v) const -> bool {
            return eq_view(view_of((*items)[a], *spill), v);
        }
        auto operator()(const ItemView& v, uint32_t a) const -> bool {
            return eq_view(v, view_of((*items)[a], *spill));
        }
    };

    // Unified store of interned items, indexed by Ref. Single source of truth.
    std::vector<Item> items_;
    // Canonical bytes of spilled (wide) values.
    std::vector<uint8_t> value_bytes_;
    // Struct/union field rows, flat across every field table; a Kind::Struct
    // type's `fields_id` indexes field_runs_, which slices this. Member name
    // bytes live in field_names_.
    std::vector<Field> struct_fields_;
    // Run of each interned field table in struct_fields_, and what set_struct_fields says of it.
    struct FieldRun {
        uint32_t start     = 0;
        uint32_t count     = 0;
        uint32_t inherited = 0;
    };
    std::vector<FieldRun> field_runs_;
    // Flat member-name byte arena; Field::name_at / name_len index here.
    std::vector<char> field_names_;
    // One class type's declared name; `at` / `len` slice class_names_. `unique` is
    // maintained by set_class_name: registering a second class under a name clears
    // it on both rows, so neither can be printed unqualified.
    struct ClassNameRow {
        Ref      ref;
        uint32_t at;
        uint32_t len;
        bool     unique;
    };
    // Class type -> declared name, one row per registered class. A vector scanned
    // linearly, like Module's own class side tables: it is written once per class at
    // lower time and read only by the printer.
    std::vector<ClassNameRow> class_name_rows_;
    // Flat class-name byte arena; ClassNameRow::at / len index here.
    std::vector<char> class_names_;
    // Dedup index: u32 handles into items_, hashed / compared via the store.
    ankerl::unordered_dense::set<uint32_t, Hash, Eq> set_;
    // The variants of the declared struct types (with_z), by the declared type and the types of
    // the members, and the declared type of each variant.
    std::map<std::pair<Ref, std::vector<Ref>>, Ref> z_variants_;
    ankerl::unordered_dense::map<uint32_t, Ref>     z_declared_;
    // Lazily-filled layout() memo, indexed by Ref (grown to items_.size() on
    // first miss). Mutable: memoizing a pure derivation of immutable items.
    mutable std::vector<Layout>  layout_cache_;
    mutable std::vector<uint8_t> layout_valid_;

    // The uncached recursive layout derivation behind layout().
    Layout compute_layout(Ref type) const;

    Ref with_z(Ref type, std::span<const uint8_t> may_z, size_t& leaf);
    Ref leaf_with_z(Ref type, bool may_z);
    Ref struct_variant(Ref type, std::vector<Ref> members);
};

} // namespace clotho::ir
