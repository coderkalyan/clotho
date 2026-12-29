// SystemVerilog types to IR types, constants, and signal and storage registration.

#include "lower/Lowerer.h"

namespace clotho::lower {

// An unpacked struct / fixed unpacked array is a legal associative-array index
// type (LRM 7.8.5) when equality is defined for it. Clotho's key model
// (docs/design/containers.md) admits every leaf with a byte-serializable
// value: an integral / handle-shaped leaf gets a fixed-width big-endian span,
// a `string` leaf (P1) gets a length-prefixed one, a queue / dynamic-array
// leaf (P2) gets a count-prefixed one of its own recursively-normalized
// elements, and an associative-array leaf (P3) gets a count-prefixed
// `(key, value)` list in the nested map's own sorted-key order -- all nested
// through structs and fixed arrays to any depth, completing LRM 7.8.5's own
// example (`struct { byte B; int I[*]; }`). A `real` leaf makes the index
// type illegal outright ("real or shortreal data types, or a type containing
// a real or shortreal, shall be an illegal index type").
void Lowerer::guard_agg_key_leaves(const slang::ast::Type& kt, ir::Ref kr) {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(kr));
    if (t.kind == ir::Type::Kind::UnpackedArray) {
        guard_agg_key_leaves(kt, t.element);
        return;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        for (const ir::Field& f : module_.pool.struct_fields(t.fields_id)) {
            guard_agg_key_leaves(kt, f.type);
        }
        return;
    }
    if (module_.pool.is_float(kr)) {
        // 7.8.5: "real or shortreal data types, or a type containing a real or
        // shortreal, shall be an illegal index type."
        illegal(E(362), "associative array key type containing a real is illegal (LRM 7.8.5)");
    }
    if (t.kind == ir::Type::Kind::String) {
        return; // P1: length-prefixed leaf, admitted.
    }
    if (t.kind == ir::Type::Kind::Queue || t.kind == ir::Type::Kind::DynArray) {
        // P2: count-prefixed leaf, each element recursively normalized. The
        // element's own admissibility was already checked by lower_type's
        // Queue / DynArray arm (guard_container_element); recurse here so an
        // Assoc leaf nested inside it is still refused (P3), not silently
        // miscompiled.
        guard_agg_key_leaves(kt, t.element);
        return;
    }
    if (t.kind == ir::Type::Kind::Assoc) {
        // P3: count-prefixed leaf, `(key, value)` pairs in the nested map's own
        // sorted-key order -- canonical because two equal-content maps then
        // produce identical bytes (containers.md). The nested map's OWN
        // key type was already fully validated when IT was declared (every
        // legal-index-type check ran then); nothing further to check here.
        return;
    }
}

// The element types a dynamic array / queue admits, with a loud refusal for the
// rest. Both share DynElem and the rt_elem_ops descriptor, so their element
// capability is identical by construction; `what` only names the container in
// the diagnostic.
void Lowerer::guard_container_element(const slang::ast::Type& et, ir::Ref er, std::string_view what) {
    if (et.isIntegral() || et.isFloating() || et.isString()) {
        return;
    }
    // A class handle or a chandle is a plain 64-bit word: an element needs no
    // lifecycle beyond the POD copy rt_elem_ops already does (the collector, not
    // the element, frees an object), `null` is the all-zero power-on default
    // Table 7-1 asks for, and `==` on two handles is the identity compare a word
    // compare gives (LRM 6.14 gives a chandle the same closed == / != / null /
    // assignment operator set). Nothing else is required of it.
    //
    // The two diverge in exactly one place -- whether the GC traces the word
    // -- and that fork needs no code here. `lower_type` puts a class handle in
    // Kind::Class and a chandle in a plain Kind::Int, and collect_class_handles
    // (ir/llvm/Analyses.cpp) lists only the words types::is_object_handle
    // admits, so a chandle element's rt_elem_ops::handles table comes out empty
    // by construction: tracing one would hand the collector a foreign pointer it
    // never allocated (docs/design/garbage-collection.md, "Never in scope").
    if (et.isClass() || et.isCHandle()) {
        return;
    }
    // A virtual interface handle (LRM 25.9) is the same plain 64-bit word: the
    // address of one elaborated instance's context record, which lives for the
    // whole run, so an element needs no lifecycle beyond the POD copy, `null` is
    // the all-zero power-on default Table 7-1 asks for, and `==` is the word
    // compare. lower_type gives it Kind::VirtualIface, whose layout is the
    // handle shape, and types::is_object_handle lists only Class and Event, so
    // the collector never traces one -- it did not allocate the record.
    if (et.isVirtualInterface()) {
        return;
    }
    // An unpacked struct / union or fixed unpacked array element: the slot holds
    // the recursive storage image and `q[i]` is a heap-anchored aggregate lvalue
    // (dyn_agg_elem_lvalue), so member / element selects and whole-element copies
    // reuse the ordinary aggregate machinery. A string or nested-container leaf
    // inside it rides the kind-4 rt_elem_ops leaf table, which the runtime uses
    // to deep-copy and free that leaf per element.
    if (is_agg_abi_ref(er)) {
        return;
    }
    // A nested container element (queue, dynamic array or associative array):
    // the slot holds ITS handle, and the element descriptor chains through
    // rt_elem_ops::inner — rt_elem_dynarr / rt_elem_queue / rt_elem_assoc — so
    // the runtime deep-copies and frees the inner container per element. `q[i]`
    // is a handle lvalue, so the inner container's own methods and element
    // selects work on it unchanged.
    const ir::Type e = std::get<ir::Type>(module_.pool.get(er));
    if (e.kind == ir::Type::Kind::Queue || e.kind == ir::Type::Kind::DynArray ||
        e.kind == ir::Type::Kind::Assoc) {
        return;
    }
    // An event element is a 64-bit handle word, traced like a class handle, with
    // one extra requirement its descriptor carries: rt_elem_event CONSTRUCTS a
    // new object per slot (LRM Table 6-7's "New event"), where every other kind
    // copies a constant prototype image. Copying an element copies the handle,
    // so both slots then name one object -- LRM 15.5.5's merge.
    if (e.kind == ir::Type::Kind::Event) {
        return;
    }
    unsupported(E(363), std::string(what) + " element type is not supported");
}

ir::Ref Lowerer::lower_type(const slang::ast::Type& type) {
    const slang::ast::Type& ct = type.getCanonicalType();
    if (ct.isVoid()) {
        return module_.pool.void_type;
    }
    if (const auto* arr = ct.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
        // Fixed-size unpacked array (memory). Recurse on the element (a nested
        // unpacked array gives a multidimensional memory; otherwise an integral
        // element). Bounds come straight from the declared range.
        const slang::ConstantRange r = arr->range;
        ir::Type t;
        t.kind        = ir::Type::Kind::UnpackedArray;
        t.element     = lower_type(arr->elementType);
        t.elem_signed = arr->elementType.isSigned();
        t.left        = r.left;
        t.right       = r.right;
        return module_.pool.put(ir::Item{ t });
    }
    if (const auto* da = ct.as_if<slang::ast::DynamicArrayType>()) {
        // Dynamic array (LRM 7.5): a heap-backed rt_dynarr handle. Elements ride
        // the rt_elem_ops descriptor, which is why the admitted set is shared
        // with a queue (guard_container_element).
        const ir::Ref er = lower_type(da->elementType);
        guard_container_element(da->elementType.getCanonicalType(), er, "dynamic array");
        return dyn_array_type(er, da->elementType.isSigned());
    }
    if (const auto* qt = ct.as_if<slang::ast::QueueType>()) {
        // Queue (LRM 7.10): a heap-backed rt_queue ring handle. Same element
        // capability as a dynamic array -- both drive rt_elem_ops.
        const ir::Ref er = lower_type(qt->elementType);
        guard_container_element(qt->elementType.getCanonicalType(), er, "queue");
        ir::Type t;
        t.kind        = ir::Type::Kind::Queue;
        t.element     = er;
        t.elem_signed = qt->elementType.isSigned();
        // maxBound is the `[$:N]` max index (0 == unbounded); stored in left.
        t.left = qt->maxBound;

        return module_.pool.put(ir::Item{ t });
    }
    if (const auto* aa = ct.as_if<slang::ast::AssociativeArrayType>()) {
        // Associative array (LRM 7.8/7.9): a heap-backed rt_assoc handle
        // (ankerl map + lazy sorted key index). The value element rides the same
        // rt_elem_ops descriptor a queue / dynamic-array element does, so it
        // admits the same set (guard_container_element); keys reach the runtime
        // as normalized order-preserving byte spans built in the backend
        // (docs/design/containers.md).
        const slang::ast::Type& et = aa->elementType.getCanonicalType();
        const ir::Ref           er = lower_type(aa->elementType);
        guard_container_element(et, er, "associative array value");
        ir::Type t;
        t.kind    = ir::Type::Kind::Assoc;
        t.element = er;
        if (aa->hasWildcardIndexType()) {
            // Wildcard index (`[*]`): keys are unsigned integral of arbitrary
            // size, normalized to a fixed 64-bit form. `fields_id` names a
            // canonical unsigned placeholder; `right` flags wildcard.
            t.right     = 1;
            t.fields_id = static_cast<uint32_t>(make_int_type(64, false));
        } else {
            t.elem_signed              = aa->indexType->isSigned();
            const slang::ast::Type& kt = aa->indexType->getCanonicalType();
            const ir::Ref           kr = lower_type(*aa->indexType);
            // A class-handle key (LRM 7.8.3) is its handle word: identity
            // equality, `null` a valid key, and an ordering that 7.8.3 leaves
            // "deterministic but arbitrary" -- here the handle's own value,
            // which is stable for the whole run (objects are never moved or
            // freed). An unpacked struct / fixed unpacked array key (7.8.5) is
            // serialized leaf by leaf in the backend. Both fold into the same
            // normalized byte span as an integral or string key.
            if (!kt.isClass() && !kt.isIntegral() && !kt.isString() && !is_agg_abi_type(kt) &&
                !kt.isCHandle() && !kt.isEvent() && !kt.isVirtualInterface() && !kt.isUnpackedUnion() &&
                kt.as_if<slang::ast::QueueType>() == nullptr &&
                kt.as_if<slang::ast::DynamicArrayType>() == nullptr &&
                kt.as_if<slang::ast::AssociativeArrayType>() == nullptr) {
                // 7.8.5 makes a real (or real-containing) index type illegal; every
                // other type slang gives `==` normalizes to a byte span (containers.md):
                // a chandle / event / virtual interface already lowers to a flat 64-bit
                // handle word, an unpacked union already lowers identically to a packed
                // union (one flat is_packed integral value), a queue / dynamic array (P2)
                // count-prefixes its normalized elements the same way a string
                // length-prefixes its bytes (P1), and an associative array (P3)
                // count-prefixes its (key, value) pairs in sorted-key order.
                unsupported(E(364),
                            "associative array key type is not supported (integral, enum, "
                            "packed, string, class handle, chandle, event, virtual interface, "
                            "unpacked union, unpacked struct / array, queue, dynamic array, "
                            "associative array, or wildcard [*])");
            }
            if (is_agg_abi_type(kt) || kt.as_if<slang::ast::QueueType>() != nullptr ||
                kt.as_if<slang::ast::DynamicArrayType>() != nullptr ||
                kt.as_if<slang::ast::AssociativeArrayType>() != nullptr) {
                guard_agg_key_leaves(*aa->indexType, kr);
            }
            // Typed integral keys of any width normalize via the backend's
            // per-byte big-endian emit (wide keys included). String keys pass
            // their bytes through. Both are handled downstream.
            t.right     = 0;
            t.fields_id = static_cast<uint32_t>(kr);
        }

        return module_.pool.put(ir::Item{ t });
    }
    if (ct.isString()) {
        return module_.pool.string_type;
    }
    if (ct.isFloating()) {
        // realtime is synonymous with real (LRM 6.12); both canonicalize to
        // the pool's real type.
        const auto& ft = ct.as<slang::ast::FloatingType>();
        return ft.floatKind == slang::ast::FloatingType::ShortReal ? module_.pool.shortreal_type
                                                                   : module_.pool.real_type;
    }
    if (ct.isStruct()) {
        // Checked ahead of the isIntegral() fallback below: PackedStructType
        // derives IntegralType in slang (LRM 7.2.1 - a packed struct is a
        // single bit-vector value), so without this branch a packed struct
        // would silently fall through to make_int_type and lose its field
        // identity (member access / assignment patterns need it; whole-
        // object declare/assign works either way since the storage is the
        // same bit-vector shape).
        if (const auto cached = struct_type_cache_.find(&ct); cached != struct_type_cache_.end()) {
            return cached->second;
        }

        const bool   is_packed = !ct.isUnpackedStruct();
        const Scope& body      = is_packed ? static_cast<const Scope&>(ct.as<slang::ast::PackedStructType>())
                                           : static_cast<const Scope&>(ct.as<slang::ast::UnpackedStructType>());
        if (is_packed) {
            check_value_width(ct.getBitWidth(), ct.isFourState(), cur_range_);
        }
        std::vector<ir::FieldRow> fields;
        for (const auto& f : body.membersOfType<slang::ast::FieldSymbol>()) {
            // Packed member: `bitOffset` is the field's bit position. Unpacked
            // member: addressed by declaration index (`fieldIndex`), no flat
            // offset — store the index so the field table is self-describing.
            fields.push_back({ f.name,
                               lower_type(f.getType()),
                               is_packed ? static_cast<uint32_t>(f.bitOffset) : f.fieldIndex,
                               !is_packed && f.getType().isSigned() });
        }

        ir::Type t;
        t.kind      = ir::Type::Kind::Struct;
        t.is_packed = is_packed;
        // Packed: the whole-value scalar domain / width (shares PackedArray
        // layout; a packed struct with any 4-state member is wholly 4-state
        // per LRM 7.2.1, so the single domain is exact). Unpacked: element /
        // bounds are meaningless — each member's domain lives in its own
        // field-table type, so no flattened whole-struct domain exists; the
        // element stays void so no consumer can mistake it for one.
        t.element =
          is_packed ? (ct.isFourState() ? module_.pool.logic_type : module_.pool.bit_type) : module_.pool.void_type;
        t.left      = is_packed ? ct.getBitWidth() - 1 : 0;
        t.right     = 0;
        t.fields_id = module_.pool.intern_struct_fields(std::move(fields));

        const ir::Ref ref = module_.pool.put(ir::Item{ t });
        struct_type_cache_.emplace(&ct, ref);

        return ref;
    }
    if (ct.isPackedUnion()) {
        // A packed union (LRM 7.3.1) is a single bit-vector value whose members
        // all overlay the least-significant bits (every member is the same
        // width). Like a packed struct it derives IntegralType in slang, so this
        // branch must sit ahead of the isIntegral() fallback or the union loses
        // its field identity (member access needs it). Reuses Kind::Struct with
        // is_packed=true: every field sits at bit_offset 0, so the packed
        // member-select path (a constant PartSelect) produces correct
        // reads/writes with no backend changes. Unpacked unions are a separate,
        // larger change (overlapping aggregate storage) and stay loud-failed.
        const auto& ut = ct.as<slang::ast::PackedUnionType>();
        if (const auto cached = struct_type_cache_.find(&ct); cached != struct_type_cache_.end()) {
            return cached->second;
        }
        check_value_width(ct.getBitWidth(), ct.isFourState(), cur_range_);

        // A tagged packed union (LRM 7.3.2) is still a flat bit-vector, just
        // with the tag reserved in the high `tagBits` bits — slang's
        // getBitWidth() already includes them, and every member payload
        // still overlays the LSB (bit_offset 0), so the same flat path
        // lowers it. The tag high bits are set by the `tagged` setter /
        // member-write and tested by pattern matching (docs/design/
        // data-model.md); a `void` member has no payload and lowers to a
        // void field placeholder that is never part-selected.
        std::vector<ir::FieldRow> fields;
        for (const auto& f : static_cast<const Scope&>(ut).membersOfType<slang::ast::FieldSymbol>()) {
            fields.push_back({ f.name, lower_type(f.getType()), 0 });
        }

        ir::Type t;
        t.kind      = ir::Type::Kind::Struct;
        t.is_packed = true;
        t.is_union  = true;
        t.element   = ct.isFourState() ? module_.pool.logic_type : module_.pool.bit_type;
        t.left      = ct.getBitWidth() - 1;
        t.right     = 0;
        t.fields_id = module_.pool.intern_struct_fields(std::move(fields));

        const ir::Ref ref = module_.pool.put(ir::Item{ t });
        struct_type_cache_.emplace(&ct, ref);

        return ref;
    }
    if (ct.isUnpackedUnion()) {
        // An unpacked union (LRM 7.3) overlays members of possibly different
        // sizes at the same storage. LRM 7.3 does not fix a bit-level overlay
        // for the unpacked case (unlike the packed union of 7.3.1), so Clotho
        // picks the natural, hardware/verilator-matching one: a single flat
        // plane value sized to the widest member, every member overlaying the
        // least-significant bits. This lowers identically to a packed union
        // (Kind::Struct, is_packed, all field bit_offsets 0) — a member select
        // is a low part-select, a narrower member write leaves the high bits
        // untouched — and so reuses the whole packed value path (storage, NBA,
        // VCD, change detection) with no aggregate machinery. Members are
        // restricted to integral (packed) types: a real / string / unpacked
        // aggregate member has no flat-bit overlay and is gated loud.
        const auto& ut = ct.as<slang::ast::UnpackedUnionType>();
        if (const auto cached = struct_type_cache_.find(&ct); cached != struct_type_cache_.end()) {
            return cached->second;
        }

        std::vector<ir::FieldRow> fields;
        uint32_t                  max_width = 0;
        uint32_t                  nmembers  = 0;
        bool                      four      = false;
        for (const auto& f : static_cast<const Scope&>(ut).membersOfType<slang::ast::FieldSymbol>()) {
            ++nmembers;
            const slang::ast::Type& mt = f.getType().getCanonicalType();
            if (mt.isVoid()) {
                // A tagged union (LRM 7.3.2) may carry a `void` member: no
                // payload, only a tag encoding. Lowered as a void field
                // placeholder that is never part-selected.
                fields.push_back({ f.name, module_.pool.void_type, 0 });
                continue;
            }
            if (!mt.isIntegral()) {
                // TODO: unpacked-union member that is not a flat bit-vector
                // (real / string / unpacked struct or array / dynamic array /
                // queue / class) — no defined bit-level overlay (LRM 7.3).
                unsupported(E(365), "unpacked union member must be an integral type");
            }
            max_width = std::max<uint32_t>(max_width, mt.getBitWidth());
            four |= mt.isFourState();
            // Every member overlays the LSB (bit_offset 0).
            fields.push_back({ f.name, lower_type(f.getType()), 0 });
        }

        // A tagged unpacked union reserves high tag bits, laid out above the
        // widest member's payload — the same {tag, payload} bit layout a
        // packed tagged union gets from slang, synthesized here since the
        // unpacked union has no slang-dictated width. tagBits = ceil(log2 n).
        const uint32_t tag_bits =
          ut.isTagged && nmembers > 1 ? static_cast<uint32_t>(std::bit_width(nmembers - 1)) : 0;
        // A union with no payload and no tag (one `void` member) still holds one
        // bit: a value has at least one, and the bound below would wrap at 0.
        const uint32_t width = std::max<uint32_t>(max_width + tag_bits, 1);
        check_value_width(width, four, cur_range_);

        ir::Type t;
        t.kind      = ir::Type::Kind::Struct;
        t.is_packed = true;
        t.is_union  = true;
        t.element   = four ? module_.pool.logic_type : module_.pool.bit_type;
        t.left      = width - 1;
        t.right     = 0;
        t.fields_id = module_.pool.intern_struct_fields(std::move(fields));

        const ir::Ref ref = module_.pool.put(ir::Item{ t });
        struct_type_cache_.emplace(&ct, ref);

        return ref;
    }
    if (ct.isEvent()) {
        // Named event (LRM 15.5): a reference type. The variable holds a 64-bit
        // handle `{ u32 slot, u32 gen }` naming an entry in the backend's event
        // object array (which carries the trigger timestamp, the waiter list and
        // the `->>` pending state). Handle semantics come out of the ordinary
        // scalar machinery -- assignment aliases, `==` is identity, `null` is the
        // all-zero power-on default -- exactly as for a class handle.
        // See docs/design/events.md.
        return module_.pool.event_type;
    }
    if (ct.isCHandle()) {
        // chandle (LRM 6.14): an opaque pointer-width handle. Lowered as a
        // 2-state 64-bit value — the only legal operations are null /
        // assignment / equality (slang rejects arithmetic), all integer ops on
        // the handle bits. Enables DPI chandle args (marshaled to/from void*).
        return make_int_type(64, false);
    }
    if (ct.isClass()) {
        return lower_class_type(ct.as<slang::ast::ClassType>());
    }
    if (ct.isVirtualInterface()) {
        // A virtual interface variable (LRM 25.9) holds a 64-bit handle to one
        // elaborated interface instance. Only assignment, `==`/`!=` and `null`
        // apply to the variable itself, all of which the plane machinery gives;
        // a member reached through it lowers to IfaceSignal. Recording the
        // placeholder body here is what lets lower_compilation decide which
        // real instances a handle can name -- every instance of the same
        // definition, whether or not any assignment is visible.
        const auto& vit = ct.as<slang::ast::VirtualInterfaceType>();
        if (!std::ranges::contains(vif_defs_->wanted, &vit.iface.body)) {
            vif_defs_->wanted.push_back(&vit.iface.body);
        }
        return module_.pool.viface_type;
    }
    if (ct.isCovergroup()) {
        // A covergroup type (LRM 19) is a nullable handle -- slang's own
        // default value for one is `null` -- so it lowers exactly like a
        // chandle: a 2-state 64-bit word carrying the address of the instance
        // record the coverage runtime owns. Deliberately NOT a Kind::Class: an
        // instance must outlive the design, because LRM 19.11.3 aggregates type
        // coverage over instances the design has already dropped, so it cannot
        // be a collected object. Assignment, `== null`, and storing a handle in
        // a class property or a container all come out of the ordinary scalar
        // machinery. See docs/design/functional-coverage.md.
        return make_int_type(64, false);
    }
    if (!ct.isIntegral()) {
        // TODO: any OTHER type kind reaching here is a genuine gap; every kind
        // slang currently defines is handled by a branch above or by
        // isCovergroup() just above, so this should be unreachable in practice.
        unsupported(E(366), "unsupported non-integral type");
    }

    return make_int_type(ct.getBitWidth(), ct.isFourState());
}

// Intern an integer literal, preserving x/z bits.
ir::Ref Lowerer::lower_int_literal(const IntegerLiteral& lit) {
    return svint_to_ref(lit.getValue(), lower_type(*lit.type));
}

// Convert a slang SVInt into a pooled IR constant of the given type.
ir::Ref Lowerer::svint_to_ref(const slang::SVInt& v, ir::Ref ty) {
    const uint32_t width = v.getBitWidth();
    // Fast path: a known value that fits a machine word.
    if (!v.hasUnknown() && width <= 64) {
        return module_.pool.put_int(ty, v.as<uint64_t>().value_or(0));
    }

    // General path: a wide (>64-bit) value heap-allocates even when fully known
    // (e.g. a packed string literal like a 96-bit "hello world!"), so the fast
    // path above must not swallow it via a 64-bit truncation. The planes come
    // from append_svint_bytes, the one lowering-side producer of plane bytes.
    std::vector<uint8_t> bytes;
    append_svint_bytes(v, ty, bytes);

    return module_.pool.put_value(ty, bytes);
}

// Lower a slang compile-time constant (a resolved parameter value or a
// folded constant-required expression) into a pooled IR constant.
//
// An aggregate constant has no single pooled value; a runtime reference to
// one is materialized as a constant table instead (const_table_signal).
// A parameter's value as a constant of `type`, the type slang gave the reference.
ir::Ref Lowerer::lower_param_constant(const slang::ast::ParameterSymbol& p, const slang::ast::Type& type) {
    if (refused_params_.contains(&p)) {
        // Its value is not of its type; check_defparam_type reported why.
        unsupported(E(367), std::format("parameter '{}' cannot be read: the defparam that sets it is refused", p.name));
    }
    return lower_constant(p.getValue(), type);
}

ir::Ref Lowerer::lower_constant(const slang::ConstantValue& cv, const slang::ast::Type& type) {
    // Real / shortreal parameters (LRM 6.20), including untyped
    // `parameter r = 5.7`, whose type slang resolves to real.
    if (cv.isReal()) {
        return module_.pool.put_real(lower_type(type), static_cast<double>(cv.real()));
    }
    if (cv.isShortReal()) {
        return module_.pool.put_real(lower_type(type), static_cast<double>(cv.shortReal()));
    }
    if (cv.isString()) {
        // A `string` parameter (LRM 6.20.2) is the same value a string
        // literal folds to: its characters, interned once and assigned into
        // the reader's handle like any string constant.
        return string_value_ref(cv.str());
    }
    if (cv.isNullHandle()) {
        // The only elaboration-time value of a class / chandle / event type
        // (no object exists before simulation): the null handle, a 2-state
        // zero in the handle's own 64-bit slot.
        return module_.pool.put_int(lower_type(type), 0);
    }
    if (!cv.isInteger()) {
        unsupported(E(368), "only integral, real, string and null constant parameters are supported");
    }
    return svint_to_ref(cv.integer(), lower_type(type));
}

// NOTE: An implicitly typed parameter takes the type of its final value, after
// every override (LRM 6.20.2). slang retypes it for an instance override but not
// for a defparam: the parameter keeps its original initializer's type and holds
// the defparam's value unconverted, so every reference is typed by the old
// initializer (`defparam u.p = 6.5` onto `parameter p = 4` leaves `p` an int
// holding a real). Simulating that would be wrong wherever the type matters --
// widths, signedness, real arithmetic -- so a defparam whose value is not of its
// target's type is refused. slang binds a defparam onto an explicitly typed
// parameter as an rvalue of that type, so only an implicitly typed target can
// differ. The check compares types rather than the parameter's value, whose
// width and signedness slang's constant evaluator does not always keep in step
// with the type (a localparam initialized by a function using `%=`).
void Lowerer::check_defparam_type(const slang::ast::DefParamSymbol& d) {
    const Symbol* target = d.getTarget();
    if (target == nullptr || target->kind != SymbolKind::Parameter) {
        return; // slang reported the bad target
    }
    const auto&                   p     = target->as<slang::ast::ParameterSymbol>();
    const slang::ast::Expression& value = d.getInitializer();
    if (value.bad() || value.type->isMatching(p.getType())) {
        return;
    }
    // TODO: give an implicitly typed parameter the type of its defparam value
    // (LRM 6.20.2); slang types every reference by the original initializer.
    refused_params_.insert(&p);
    unsupported(
      E(369),
      std::format("a defparam gives parameter '{}' a value of type '{}', but it keeps type '{}'; an implicitly "
                  "typed parameter taking its final value's type (LRM 6.20.2) is not supported",
                  p.name,
                  value.type->toString(),
                  p.getType().toString()));
}

// Append one integral constant's canonical plane bytes to `out`: the val
// plane, then the xz plane for a 4-state type, each ir::plane_bytes(width)
// long, so the image is exactly the layout of `ty`. Slang stores a 4-state
// SVInt as [value words][unknown words] with X=(val0,unk1), Z=(val1,unk1) —
// the opposite val convention from the pool's VPI planes (X=(val1,xz1),
// Z=(val0,xz1)). The unknown word IS the xz plane; the val plane is
// value^unknown so the per-bit codes line up.
void Lowerer::append_svint_bytes(const slang::SVInt& src, ir::Ref ty, std::vector<uint8_t>& out) {
    const ir::Layout   lay = module_.pool.layout(ty);
    const slang::SVInt v   = src.getBitWidth() == lay.width ? src : src.resize(lay.width);

    const uint32_t        words = (lay.width + 63) / 64;
    const uint64_t*       raw   = v.getRawPtr();
    const bool            unk   = v.hasUnknown();
    std::vector<uint64_t> planes(static_cast<size_t>(words) * 2, 0);
    for (uint32_t i = 0; i < words; ++i) {
        planes[i]         = unk ? (raw[i] ^ raw[words + i]) : raw[i];
        planes[words + i] = unk ? raw[words + i] : 0;
    }

    const uint32_t pb    = ir::plane_bytes(lay.width);
    const size_t   start = out.size();
    out.resize(start + lay.byte_count, 0);
    std::memcpy(out.data() + start, planes.data(), pb);
    if (lay.domain == ir::Domain::Four) {
        std::memcpy(out.data() + start + pb, planes.data() + words, pb);
    }
}

// Flatten an elaboration constant into the canonical image of `ty`,
// leaf-major: an unpacked array is its elements' images back to back (what
// InternPool::compute_layout sizes an UnpackedArray value at), an unpacked
// struct is its fields' images in declaration order (the aggregate storage
// mirror's walk order — such a type has no pooled layout of its own, so the
// image is only ever read back through the same walk), a leaf its planes.
// Heap-backed leaves (string, queue, dynamic / associative array) have no
// static image at all and never reach here: const_table_signal routes a type
// containing one to the seeded path instead.
void Lowerer::append_const_image(const slang::ConstantValue& cv, ir::Ref ty, std::vector<uint8_t>& out) {
    const ir::Type& t = std::get<ir::Type>(module_.pool.get(ty));
    if (t.kind == ir::Type::Kind::UnpackedArray) {
        const uint32_t count = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
        if (!cv.isUnpacked() || cv.elements().size() != count) {
            internal_error("internal: constant table value does not match its array type");
        }
        for (const slang::ConstantValue& e : cv.elements()) {
            append_const_image(e, t.element, out);
        }
        return;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        const auto fields = module_.pool.struct_fields(t.fields_id);
        if (!cv.isUnpacked() || cv.elements().size() != fields.size()) {
            internal_error("internal: constant table value does not match its struct type");
        }
        uint32_t f = 0;
        for (const slang::ConstantValue& e : cv.elements()) {
            append_const_image(e, fields[f++].type, out);
        }
        return;
    }

    const ir::Layout lay = module_.pool.layout(ty);
    if (lay.byte_count == 0) {
        unsupported(E(370), "a constant table of this element type is not supported");
    }
    const size_t start = out.size();
    if (cv.isNullHandle()) {
        // The only elaboration-time value of a class / chandle leaf: a null
        // handle, which is the zero the resize below already wrote.
        out.resize(start + lay.byte_count, 0);
        return;
    }
    if (module_.pool.is_float(ty)) {
        if (!cv.isReal() && !cv.isShortReal()) {
            internal_error("internal: constant table value does not match its element type");
        }
        const double d = cv.isReal() ? static_cast<double>(cv.real()) : static_cast<double>(cv.shortReal());
        out.resize(start + lay.byte_count, 0);
        if (lay.width == 64) {
            const uint64_t pat = std::bit_cast<uint64_t>(d);
            std::memcpy(out.data() + start, &pat, 8);
        } else {
            const uint32_t pat = std::bit_cast<uint32_t>(static_cast<float>(d));
            std::memcpy(out.data() + start, &pat, 4);
        }
        return;
    }
    if (cv.isUnion()) {
        // An unpacked union lowers as a flat vector, but its constant is not an integer.
        unsupported(E(370), "a constant table of unpacked union elements is not supported");
    }
    if (!cv.isInteger()) {
        internal_error("internal: constant table value does not match its element type");
    }
    append_svint_bytes(cv.integer(), ty, out);
}

// Can this type's value be carried by one element op (a queue push, an
// associative-array entry store)? A plane, a real, or a string handle can; an
// aggregate or nested container has to be built element-wise through an
// lvalue, which those ops do not take.
bool Lowerer::is_scalar_element(ir::Ref ty) {
    const ir::Type& t = std::get<ir::Type>(module_.pool.get(ty));
    switch (t.kind) {
        case ir::Type::Kind::UnpackedArray:
        case ir::Type::Kind::DynArray:
        case ir::Type::Kind::Queue:
        case ir::Type::Kind::Assoc:
            return false;
        case ir::Type::Kind::Struct:
            return t.is_packed;
        default:
            return true;
    }
}

// Write an elaborated constant into storage, one store per leaf, for a value
// whose type holds a heap-backed leaf (string / queue / dynamic array /
// associative array). Only the runtime can construct those handles, so such a
// constant table has no static image and is instead seeded once in the
// run-once PreInit process — the same shape a `const` variable declaration of
// the type already lowers to.
//
// It walks the elaborated ConstantValue rather than the parameter's
// initializer expression because the expression is not always the value: a
// defparam / config / command-line override installs a value with no
// initializer at all, and an instance override's expression is bound in the
// instantiating scope rather than the one being lowered (slang
// ParameterBuilder::createParam).
void Lowerer::emit_const_seed(ir::Place                   lhs,
                              ir::Ref                     ty,
                              const slang::ast::Type&     sv_type,
                              const slang::ConstantValue& cv,
                              hir::Builder&               b,
                              ir::SourceLoc               l) {
    // By value: interning a constant below can reallocate the pool's items.
    const ir::Type          t  = std::get<ir::Type>(module_.pool.get(ty));
    const slang::ast::Type& ct = sv_type.getCanonicalType();
    if (t.kind == ir::Type::Kind::UnpackedArray) {
        const uint32_t count = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
        if (!cv.isUnpacked() || cv.elements().size() != count) {
            internal_error("internal: constant table value does not match its array type");
        }
        const slang::ast::Type& et = *ct.getArrayElementType();
        for (uint32_t k = 0; k < count; ++k) {
            const int32_t coord =
              t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k);
            const ir::Index idx = b.constant(
              module_.pool.put_int(make_int_type(32, false), static_cast<uint64_t>(static_cast<int64_t>(coord))), l);
            emit_const_seed(b.elem_select(lhs, idx, ty, l), t.element, et, cv.elements()[k], b, l);
        }
        return;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        if (!cv.isUnpacked()) {
            internal_error("internal: constant table value does not match its struct type");
        }
        uint32_t i = 0;
        for (const auto& f : ct.as<slang::ast::UnpackedStructType>().membersOfType<slang::ast::FieldSymbol>()) {
            if (i >= cv.elements().size()) {
                internal_error("internal: constant table value does not match its struct type");
            }
            // Re-fetch the row each step: lowering a field can intern a new
            // struct's field table and invalidate a held span.
            const ir::Field fld = module_.pool.struct_fields(t.fields_id)[i];
            emit_const_seed(b.member_select(lhs, i, ty, l), fld.type, f.getType(), cv.elements()[i], b, l);
            ++i;
        }
        return;
    }
    if (t.kind == ir::Type::Kind::DynArray) {
        if (!cv.isUnpacked()) {
            internal_error("internal: constant table value does not match its dynamic array type");
        }
        const auto              n  = static_cast<uint32_t>(cv.elements().size());
        const slang::ast::Type& et = *ct.getArrayElementType();
        const ir::Index         sz = b.constant(module_.pool.put_int(make_int_type(32, false), n), l);
        b.dyn_array_new(lhs, sz, std::nullopt, ty, l);
        for (uint32_t k = 0; k < n; ++k) {
            const ir::Index idx = b.constant(module_.pool.put_int(make_int_type(32, false), k), l);
            emit_const_seed(b.elem_select(lhs, idx, ty, l), t.element, et, cv.elements()[k], b, l);
        }
        return;
    }
    if (t.kind == ir::Type::Kind::Queue) {
        if (!cv.isQueue()) {
            internal_error("internal: constant table value does not match its queue type");
        }
        const slang::ast::Type& et = *ct.getArrayElementType();
        if (!is_scalar_element(t.element)) {
            // A push takes one element VALUE, so an element that is itself a
            // container or an aggregate would need a temp built per entry.
            unsupported(E(371), "a constant queue of aggregate or container elements is not supported");
        }
        // A literal longer than a bounded queue holds is built whole in an unbounded temp and
        // assigned once, so it reports one overflow with its full count (LRM_NOTES 6) rather
        // than one per element past the bound.
        const bool overflows = t.left != 0 && cv.queue()->size() > static_cast<size_t>(t.left) + 1;
        ir::Ref    build_ty  = ty;
        ir::Place  build     = lhs;
        if (overflows) {
            build_ty = without_bound(ty);
            build    = make_arg_temp(build_ty, b, l);
        }
        b.container_delete(build, l);
        for (const slang::ConstantValue& e : *cv.queue()) {
            b.queue_push(build, b.constant(lower_constant(e, et), l), /*front=*/false, build_ty, l);
        }
        if (overflows) {
            b.container_copy(lhs, build, l);
        }
        return;
    }
    if (t.kind == ir::Type::Kind::Assoc) {
        if (!cv.isMap()) {
            internal_error("internal: constant table value does not match its associative array type");
        }
        const auto& at = ct.as<slang::ast::AssociativeArrayType>();
        // LRM 7.8.1: a wildcard index has no declared key type; an entry is
        // named by the numeric value of its integral key alone. Intern each
        // key at its own width and signedness: the backend normalizes it to
        // the same 64-bit value-canonical form a runtime key gets
        // (lower_assoc_key), so `4'd3` and `32'd3` name one entry.
        const bool wildcard = at.hasWildcardIndexType();
        auto       key_ref  = [&](const slang::ConstantValue& key) -> ir::Ref {
            if (!wildcard) {
                return lower_constant(key, *at.indexType);
            }
            if (!key.isInteger()) {
                internal_error("internal: constant table value does not match its associative array type");
            }
            const slang::SVInt& v = key.integer();
            if (v.getBitWidth() > 64) {
                // TODO: a wildcard index wider than 64 bits; same limit and
                // reason as a runtime key (lower_assoc_key).
                unsupported(E(94), "a wildcard [*] index of more than 64 bits is not supported");
            }
            return svint_to_ref(v, make_int_type(v.getBitWidth(), v.isSigned()));
        };
        if (!is_scalar_element(t.element)) {
            unsupported(E(371), "a constant associative array of aggregate or container elements is not supported");
        }
        b.container_reset(lhs, l);
        const slang::ConstantValue& dflt = cv.map()->defaultValue;
        if (!dflt.bad()) {
            const ir::Place slot = b.assoc_default(lhs, ty, l);
            const ir::Index val  = b.constant(lower_constant(dflt, at.elementType), l);
            b.assign(slot, val, l);
        }
        for (const auto& [key, val] : *cv.map()) {
            // P4c: `lower_constant` cannot pool a
            // queue / dynamic-array / associative-array / string-in-struct key
            // as a compile-time constant (it has no static byte image -- that
            // is exactly why the Queue/DynArray/Assoc branches above build
            // those VALUES step by step instead of pooling them). Currently
            // unreachable: a parameter whose type needs one of those key
            // kinds is refused earlier by the general "only integral, real,
            // string and null constant parameters" restriction, independent
            // of this feature. Would need the same per-kind step-by-step
            // construction this function already gives queue / dynarray /
            // assoc VALUES, applied to the key instead, if that restriction
            // is ever lifted.
            const ir::Index k        = b.constant(key_ref(key), l);
            const ir::Place slot     = b.assoc_select(lhs, k, ty, l);
            const ir::Index elem_val = b.constant(lower_constant(val, at.elementType), l);
            b.assign(slot, elem_val, l);
        }
        return;
    }

    // A leaf: a plane value, a real, or a string handle — an `assign` of the
    // pooled constant, which the backend routes to a deep string assign when
    // the destination is a string.
    b.assign(lhs, b.constant(lower_constant(cv, sv_type), l), l);
}

// Register the Variable members of a package or `$unit` scope as signals
// (see lower_globals). Only `Variable` needs action here: nets can't
// legally appear at this scope (LRM 26.2 / A.1.2), and every other member
// kind (typedefs, parameters, functions/tasks, imports, classes, ...)
// either folds at each reference or lowers lazily at its own call/use site
// — including the slang-injected `std` package, whose class declarations
// Clotho does not yet support but which no design can reference without
// hitting that unsupported-type guard independently. `scope_` is set so
// an initializer expression (ASTContext-driven constant fold, format-arg
// eval, ...) has a scope to resolve against, matching every other
// signal-collection path.
void Lowerer::register_global_scope_signals(const Scope& scope) {
    scope_ = &scope;
    for (const Symbol& m : scope.members()) {
        if (m.kind != SymbolKind::Variable) {
            continue;
        }
        const auto& vs = m.as<VariableSymbol>();
        cur_range_     = slang::SourceRange{ vs.location, vs.location };

        ir::SignalInfo info;
        info.name     = std::string(vs.name);
        info.loc      = to_source_loc(vs.location);
        info.type     = lower_type(vs.getType());
        info.dir      = ir::SignalInfo::Direction::Internal;
        describe_declaration(info, vs, &scope);

        sigmap_[&vs] = register_signal(std::move(info));
    }
}

// The declaration initializers of the same scope, as this Lowerer's pre-init
// process. Separate from registration because an initializer lowers arbitrary
// code -- a call whose body reads another global -- and must therefore run only
// once EVERY global scope is registered (lower_globals sequences the two).
void Lowerer::init_global_scope_signals(const Scope& scope) {
    scope_ = &scope;
    for (const Symbol& m : scope.members()) {
        if (m.kind != SymbolKind::Variable) {
            continue;
        }
        const auto& vs = m.as<VariableSymbol>();
        cur_range_     = slang::SourceRange{ vs.location, vs.location };
        lower_var_initializer(vs);
    }
}

// For each inout/ref port of `inst`, alias the child-side internal symbol to
// the parent connection's signal (LRM 23.3.3): both sides share one storage,
// so no copy process is wired (wire_ports skips them). Phase 1 requires the
// parent connection to be a whole signal (a single canonical net/variable);
// a bit-select / part-select / concat connection has no single collapse target
// and is rejected loud. An unconnected inout leaves the child net standalone.
//
// A `program`'s inout/ref port takes this same collapse, and the collapse is
// what makes it correct under LRM 24.3.2 with no region work at all: with one
// shared signal there is no copy process to place, the program writes that
// signal from its Reactive code, and "design processes sensitive to those
// cross-region variables and nets are scheduled for wake up in the active
// region set" is then just the ordinary wake path.
void Lowerer::build_inout_aliases(const InstanceSymbol& inst) {
    for (const PortConnection* pc : inst.getPortConnections()) {
        if (pc->port.kind != SymbolKind::Port) {
            continue;
        }
        const PortSymbol& p = pc->port.as<PortSymbol>();
        // An event port is an ALIASING port in every direction (LRM 15.5.5): a
        // port-connected event names the same sync object on both sides, so the
        // two symbols collapse onto one signal exactly as an inout does. Copying
        // the handle instead would be wrong -- a later merge on one side would
        // not be seen on the other -- and there is nothing to propagate, since
        // an event carries occurrences rather than a value.
        const bool event_port = p.internalSymbol != nullptr && p.internalSymbol->kind == SymbolKind::Variable &&
                                p.internalSymbol->as<VariableSymbol>().getType().isEvent();
        if (p.internalSymbol == nullptr) {
            continue;
        }
        const Expression* expr = pc->getExpression();
        // An input or output port that LRM 23.3.3.1 lets a tool coerce to inout, and
        // that coercion would change what the design observes (needs_port_coercion).
        const bool coerced =
          !event_port &&
          (p.direction == slang::ast::ArgumentDirection::In || p.direction == slang::ast::ArgumentDirection::Out) &&
          needs_port_coercion(*pc, p);
        if (!event_port && !coerced && p.direction != slang::ast::ArgumentDirection::InOut &&
            p.direction != slang::ast::ArgumentDirection::Ref) {
            bind_value_port(inst, *pc, p);
            continue;
        }
        if (expr == nullptr) {
            continue; // unconnected inout/ref: the child net stands alone
        }
        const bool input = p.direction == slang::ast::ArgumentDirection::In;
        // A coerced input is at fault where it is declared, any other port where it is
        // connected.
        const Restore<slang::SourceRange> at(
          cur_range_, coerced && input ? slang::SourceRange{ p.location, p.location } : expr->sourceRange);
        // slang may wrap the connection in an AssignmentExpression; the shared
        // net is the underlying value reference.
        const Expression& conn =
          expr->kind == ExpressionKind::Assignment ? expr->as<AssignmentExpression>().left() : *expr;
        const PortShare share = port_share(p, conn);
        std::string     why;
        if (coerced) {
            why = std::string(input ? "input" : "output") + " port '" +
                  std::string(p.name.empty() ? p.internalSymbol->name : p.name) + "'" +
                  (input ? " is driven from inside the module"
                         : " is read inside the module while its net has other drivers");
            // TODO: coercing a port connected to a select, a concatenation or an
            // expression, or of another width than its net (LRM 23.3.3.1): the
            // two nets become one net, which needs sub-signal aliasing.
            if (share != PortShare::Ok || !conn.type->isIntegral()) {
                unsupported(E(372),
                            why + ", so it needs coercion to inout (LRM 23.3.3.1), which is only supported for a port "
                                  "connected to a whole net of the same width");
            }
            if (canonical_value_symbol(conn.as<ValueExpressionBase>().symbol).kind != SymbolKind::Net) {
                unsupported(E(373),
                            why + ", so it needs coercion to inout (LRM 23.3.3.1), but a variable cannot be connected "
                                  "to an inout port (LRM 23.3.3.2)");
            }
            coerced_ports_.insert(&p);
            if (!allow_port_coercion_ && !port_needs_flag_) {
                port_needs_flag_.emplace(ErrorReason::DisabledByDefault,
                                         E(402),
                                         why + "; Clotho does not coerce ports to inout by default (LRM 23.3.3.1); "
                                               "pass --allow-port-coercion to coerce it",
                                         to_source_span(cur_range_));
            }
        }
        if (share == PortShare::SelectPort) {
            // TODO: an inout/ref port that is a select of its net (`module
            // m(io[1:0])`, LRM 23.2.2.1) connects those bits only; aliasing the
            // whole net would put the connection's storage under all of it.
            unsupported(E(374), "inout/ref port with a select port expression is not supported");
        }
        // The port and its connection share one storage (below), so they must be
        // as wide as each other. Connected in the bits they share, the rest of
        // the wider side unconnected, a port and a net of another width have no
        // common storage: aliasing put a 64-bit port over a 1-bit slot, and the
        // child's writes landed on the variables declared next to it.
        // TODO: an inout/ref port and a net of different widths (LRM 23.3.3);
        // needs sub-signal aliasing.
        if (share == PortShare::OtherWidth) {
            unsupported(E(375),
                        "inout/ref port connected to a net of another width (" +
                          std::to_string(p.getType().getBitWidth()) + " and " +
                          std::to_string(conn.type->getBitWidth()) + " bits) is not supported");
        }
        if (share == PortShare::NotWholeSignal) {
            // TODO: inout/ref port with a bit/part-select or concat connection
            // (per-bit collapse or resolved-net partial-driver slots).
            unsupported(E(376), "inout/ref port with a non-whole-signal connection is not supported");
        }
        const ValueSymbol& parent = canonical_value_symbol(conn.as<ValueExpressionBase>().symbol);
        const ir::Signal   target = signal_of(parent);
        if (p.direction == slang::ast::ArgumentDirection::Ref) {
            check_ref_recorded(conn);
        }
        // Two ports bound to one internal net (`module m(a, a)`, LRM 23.2.2.1) connected
        // to one parent net share that net's alias target, and the first port's bound
        // port (below) stands for both; connected to different nets they would make those
        // one net, which the one target cannot express.
        // TODO: two connected inout/ref ports bound to one net, connected to different
        // nets: the nets they connect become one net.
        if (const auto prior = inout_alias_.find(p.internalSymbol); prior != inout_alias_.end()) {
            if (prior->second != target) {
                unsupported(E(377),
                            coerced ? why + " and shares its net with another port that is connected to a different "
                                            "net, which is not supported"
                                    : "two inout/ref ports bound to one net, connected to different nets, are not "
                                      "supported");
            }
            continue;
        }
        // The two nets merge into one simulated net, whose type is not either's
        // by default (LRM 23.3.3.7; collapse_port_net).
        if (p.internalSymbol->kind == SymbolKind::Net && parent.kind == SymbolKind::Net) {
            collapse_port_net(*pc, p.internalSymbol->as<NetSymbol>(), parent.as<NetSymbol>(), target);
        }
        inout_alias_[p.internalSymbol] = target;
        // The child holds no storage for the port; partition binds it to the
        // parent's signal (ir::Attribution::port_aliases).
        const uint32_t scope = cur_scope_id();
        if (p.internalSymbol->kind == SymbolKind::Net &&
            p.internalSymbol->as<NetSymbol>().netType.netKind == NetType::Interconnect) {
            interconnect_ports_.push_back(owners_->attribution.port_aliases.size());
        }
        owners_->attribution.port_aliases.push_back({ .scope  = scope,
                                                      .port   = std::string(p.internalSymbol->name),
                                                      .target = target,
                                                      .vcd    = vcd_decl_of(p.internalSymbol->as<ValueSymbol>()) });
        alias_ports_[scope].try_emplace(static_cast<uint32_t>(target), std::string(p.internalSymbol->name));
        if (p.internalSymbol->kind == SymbolKind::Net) {
            alias_syms_.try_emplace(p.internalSymbol, AliasSymbol{ scope, std::string(p.internalSymbol->name) });
        }
    }
}

// Why port `p` and its connection `conn` cannot be one storage, by their shapes alone.
Lowerer::PortShare Lowerer::port_share(const PortSymbol& p, const Expression& conn) {
    if (p.getInternalExpr() != nullptr) {
        return PortShare::SelectPort;
    }
    const slang::ast::Type& t = p.getType();
    if (t.isIntegral() && conn.type->isIntegral() && t.getBitWidth() != conn.type->getBitWidth()) {
        return PortShare::OtherWidth;
    }
    if (conn.kind != ExpressionKind::NamedValue && conn.kind != ExpressionKind::HierarchicalValue) {
        return PortShare::NotWholeSignal;
    }
    return PortShare::Ok;
}

// An input or output port is a continuous assignment between two nets or
// variables (LRM 23.3.3), and when the two can be one storage they are made one
// (23.3.3.7: "it shall be permissible to merge"): the child holds no storage
// for the port and its body names a signal its parent supplies, through a bound
// port as for an inout. Whether a port is bound is a fact of the child's
// definition alone (value_port_bindable), so every instance of it is bound
// alike and the definition stays one unit, however its parents connect it.
// The parent binds its own signal when the connection is that whole signal
// of the port's type (direct_port_target), and otherwise a temporary of its
// own that the copy wire_ports emits writes or reads, so the copy is kept
// exactly where the two cannot be one storage. See
// docs/design/modular-compilation.md, "The boundary".
void Lowerer::bind_value_port(const InstanceSymbol& inst, const PortConnection& pc, const PortSymbol& p) {
    if (!merge_ports_ || !value_port_bindable(inst, p)) {
        return;
    }
    const ValueSymbol* direct = direct_port_target(pc, p);
    const ir::Signal   target = direct != nullptr ? signal_of(*direct) : port_temp(p);
    if (direct != nullptr) {
        bound_value_ports_.insert(&p);
    }
    inout_alias_[p.internalSymbol] = target;
    owners_->attribution.port_aliases.push_back({ .scope  = cur_scope_id(),
                                                  .port   = std::string(p.internalSymbol->name),
                                                  .target = target,
                                                  .vcd    = vcd_decl_of(p.internalSymbol->as<ValueSymbol>()) });
}

// Whether input or output port `p` of `inst`'s definition holds no storage of
// its own. Every test reads the definition only, never the connection, so the
// answer is the same for every instance. A port stays storage of its own,
// copied as before, where one storage could not stand for both sides:
//  - a program's port, whose copy runs in the Reactive region (LRM 24.3.2), and
//    an interface's, which a virtual interface reaches by layout;
//  - a select port (23.2.2.1), a non-integral type, a net of a kind that
//    resolves or pulls or a net with a delay, two ports naming one net;
//  - an input the child or anything else drives besides its port;
//  - a forced or procedurally assigned port variable (LRM 10.6): a forced input
//    must not reach the parent, and the force state lives with the storage;
//  - an output net with more than one driver, which resolves in the child;
//  - a variable port a `ref` may lead to (RngClasses::ref_reachable).
bool Lowerer::value_port_bindable(const InstanceSymbol& inst, const PortSymbol& p) {
    const bool input = p.direction == slang::ast::ArgumentDirection::In;
    if ((!input && p.direction != slang::ast::ArgumentDirection::Out) ||
        inst.getDefinition().definitionKind != slang::ast::DefinitionKind::Module || top_inst_ == nullptr) {
        return false;
    }
    if (p.internalSymbol == nullptr || p.getInternalExpr() != nullptr ||
        (p.internalSymbol->kind != SymbolKind::Net && p.internalSymbol->kind != SymbolKind::Variable)) {
        return false;
    }
    const ValueSymbol&      v = p.internalSymbol->as<ValueSymbol>();
    const slang::ast::Type& t = p.getType();
    if (rng_classes_ != nullptr && rng_classes_->ref_reachable(v)) {
        return false;
    }
    if (!t.isIntegral() || v.getType().isEvent() || lower_type(v.getType()) != lower_type(t)) {
        return false;
    }
    if (v.kind == SymbolKind::Net) {
        const NetSymbol& n = v.as<NetSymbol>();
        if ((n.netType.netKind != NetType::Wire && n.netType.netKind != NetType::Tri) || n.getDelay() != nullptr) {
            return false;
        }
    }
    size_t uses = 0;
    for (const PortConnection* other : inst.getPortConnections()) {
        if (other->port.kind == SymbolKind::Port && other->port.as<PortSymbol>().internalSymbol == p.internalSymbol) {
            ++uses;
        }
    }
    if (uses != 1) {
        return false;
    }
    // A forced variable's force state is a signal of the instance that owns the
    // storage (join_pca_targets): bound, it would be the parent's, named by each
    // instance differently, and the definition would be two units.
    if (v.kind == SymbolKind::Variable && forced_member(v)) {
        return false;
    }
    scan_net_uses();
    const auto writes = writes_.find(&canonical_value_symbol(v));
    if (input) {
        return writes == writes_.end();
    }
    return v.kind == SymbolKind::Variable || writes == writes_.end() || writes->second.size() <= 1;
}

// The parent's own signal a bindable port can name directly: the connection is
// that whole signal, of the port's type and already registered, and a net
// exactly when the port is, that no `ref` may lead to. 23.3.3.7 lets two NETS merge, so a `force` of either
// may reach the other; a variable has no collapse, and a force of a net cannot be
// seen here (net force sites are found after the ports are bound), so a net and
// a variable keep the copy between them. For an output, the child then writes the
// signal, so it must have no other driver, no forced state of a variable (the
// copy is gated, the child's own writes are not) and, as a net, none of the
// resolution or delay its own drivers would go through. Null when the parent
// binds a temporary instead.
const ValueSymbol* Lowerer::direct_port_target(const PortConnection& pc, const PortSymbol& p) {
    const Expression* expr = pc.getExpression();
    if (expr == nullptr) {
        return nullptr;
    }
    const bool input = p.direction == slang::ast::ArgumentDirection::In;
    if (!input && expr->kind != ExpressionKind::Assignment) {
        return nullptr;
    }
    const Expression& conn = input ? *expr : expr->as<AssignmentExpression>().left();
    if (conn.kind != ExpressionKind::NamedValue && conn.kind != ExpressionKind::HierarchicalValue) {
        return nullptr;
    }
    const ValueSymbol& c = canonical_value_symbol(conn.as<ValueExpressionBase>().symbol);
    if (c.kind != p.internalSymbol->kind || !sigmap_.contains(&c) ||
        lower_type(*conn.type) != lower_type(p.getType()) ||
        (rng_classes_ != nullptr && rng_classes_->ref_reachable(c))) {
        return nullptr;
    }
    if (input) {
        return &c;
    }
    if (c.kind == SymbolKind::Net) {
        const NetSymbol& n = c.as<NetSymbol>();
        if ((n.netType.netKind != NetType::Wire && n.netType.netKind != NetType::Tri) || n.getDelay() != nullptr) {
            return nullptr;
        }
    } else if (forced_member(c)) {
        return nullptr;
    }
    return other_driver_of(conn) ? nullptr : &c;
}

// The parent's storage for a bound port it cannot name directly: a signal of the
// parent's unit that no scope lists, of the port's type, a net exactly when the
// port is (so it powers on as the child's own storage would).
ir::Signal Lowerer::port_temp(const PortSymbol& p) {
    ir::InstanceScope& parent = *scope_stack_[scope_stack_.size() - 2];
    ir::SignalInfo     info;
    info.name                 = prefix_ + std::string(p.internalSymbol->name) + "$port";
    info.type                 = lower_type(p.getType());
    info.is_net               = p.internalSymbol->kind == SymbolKind::Net;
    return register_hidden_signal_in(parent, std::move(info));
}

// Whether some procedural block forces or procedurally assigns the variable
// `sym` (scan_pca_targets): by its body's type and position for a member of an
// instance, by symbol otherwise.
bool Lowerer::forced_member(const ValueSymbol& sym) {
    const Scope* owner = sym.getParentScope();
    while (owner != nullptr && owner->asSymbol().kind != SymbolKind::InstanceBody) {
        owner = owner->asSymbol().getParentScope();
    }
    if (owner == nullptr) {
        return std::ranges::any_of(pca_->unscoped, [&](const auto& u) { return u.first == &sym; });
    }
    const auto&                 body = owner->asSymbol().as<slang::ast::InstanceBodySymbol>();
    const std::vector<uint32_t> path = member_ordinal_path(sym, body);
    return std::ranges::any_of(pca_->members,
                               [&](const PcaTargets::Member& m) { return m.path == path && m.body->hasSameType(body); });
}

// Whether coercing the net port `p` of one instance to inout (LRM 23.3.3.1: "A port
// that is declared as input (output) but used as an output (input) or inout may be
// coerced to inout") would change what the design observes.
//
// NOTE: Clotho copies the value across an input or output port (LRM 23.3.3: "a
// continuous assignment from source to sink") and does not coerce unless asked
// (--allow-port-coercion). A coerced port makes its inner and outer net one net, so
// the two differ only where a value travels against the port's direction:
//  - an input port whose net the module drives itself: the outer net sees that
//    driver when coerced and does not when copied;
//  - an output port whose outer net has other drivers, when the module reads its
//    own net: it sees the resolved value when coerced and only its own drivers when
//    copied. A module that only drives its output net cannot tell, and any number
//    of output ports driving one net is the multiple-driver case LRM 23.3.3.2
//    permits, so that stays accepted.
// Only those ports are refused or coerced. A variable port is never coerced (LRM
// 23.3.3.2), and an unconnected port has no outer net. The drivers and reads are
// found by scanning the top's hierarchy (scan_net_uses), not taken from slang's
// port-coercion warnings, which say "coerced to 'inout'" and flag every net with a
// port driver beside another driver; those are not shown.
bool Lowerer::needs_port_coercion(const PortConnection& pc, const PortSymbol& p) {
    if (p.internalSymbol == nullptr || p.internalSymbol->kind != SymbolKind::Net || pc.getExpression() == nullptr) {
        return false;
    }
    const ValueSymbol& inner = p.internalSymbol->as<ValueSymbol>();
    if (p.direction == slang::ast::ArgumentDirection::In) {
        return port_driven_inside(p);
    }
    const Expression& e = *pc.getExpression();
    if (p.direction != slang::ast::ArgumentDirection::Out || e.kind != ExpressionKind::Assignment ||
        !net_is_read(inner)) {
        return false;
    }
    const auto shared = [&](auto&& self, const Expression& lhs) -> bool {
        if (lhs.kind == ExpressionKind::Concatenation) {
            for (const Expression* op : lhs.as<ConcatenationExpression>().operands()) {
                if (self(self, *op)) {
                    return true;
                }
            }
            return false;
        }
        return other_driver_of(lhs);
    };
    return shared(shared, e.as<AssignmentExpression>().left());
}

namespace {

using WriteMap = ankerl::unordered_dense::map<const ValueSymbol*, std::vector<const Expression*>>;

// Every value symbol a hierarchy reads, and every target it writes by root symbol. A
// reference is a read but for the root of an assignment target (a select's index and
// a compound assignment's target are reads). An output port connection and a gate
// output terminal are assignments too.
struct NetUseScan : ScopeConditionVisitor<NetUseScan> {
    using ScopeConditionVisitor<NetUseScan>::handle;
    ankerl::unordered_dense::set<const ValueSymbol*>*                           reads  = nullptr;
    WriteMap*                                                                   writes = nullptr;
    ankerl::unordered_dense::map<const Expression*, const InstanceBodySymbol*>* in     = nullptr;
    const InstanceBodySymbol*                                                   body   = nullptr;

    // `whole` is the target as written, which a select or conversion only narrows.
    void target(const Expression& e, const Expression& whole) {
        switch (e.kind) {
            case ExpressionKind::NamedValue:
                (*writes)[&canonical_value_symbol(e.as<NamedValueExpression>().symbol)].push_back(&whole);
                return;
            case ExpressionKind::HierarchicalValue:
                (*writes)[&canonical_value_symbol(e.as<HierarchicalValueExpression>().symbol)].push_back(&whole);
                return;
            case ExpressionKind::ElementSelect:
                target(e.as<ElementSelectExpression>().value(), whole);
                e.as<ElementSelectExpression>().selector().visit(*this);
                return;
            case ExpressionKind::RangeSelect:
                target(e.as<RangeSelectExpression>().value(), whole);
                e.as<RangeSelectExpression>().left().visit(*this);
                e.as<RangeSelectExpression>().right().visit(*this);
                return;
            case ExpressionKind::MemberAccess:
                target(e.as<MemberAccessExpression>().value(), whole);
                return;
            case ExpressionKind::Conversion:
                target(e.as<ConversionExpression>().operand(), whole);
                return;
            case ExpressionKind::Concatenation:
                for (const Expression* op : e.as<ConcatenationExpression>().operands()) {
                    (*in)[op] = body;
                    target(*op, *op);
                }
                return;
            default:
                e.visit(*this);
                return;
        }
    }

    void handle(const AssignmentExpression& a) {
        if (a.isCompound()) {
            visitDefault(a);
            return;
        }
        (*in)[&a.left()] = body;
        target(a.left(), a.left());
        a.right().visit(*this);
    }

    // The connections are written in the instantiating body, the members in the child's.
    void handle(const InstanceSymbol& i) {
        for (const PortConnection* pc : i.getPortConnections()) {
            if (const Expression* e = pc->getExpression()) {
                e->visit(*this);
            }
        }
        const InstanceBodySymbol* saved = body;
        body                            = &i.body;
        i.body.visit(*this);
        body = saved;
    }

    // `force` and `release` override a net and are not drivers of it.
    void handle(const ProceduralAssignStatement& s) {
        if (const auto* a = s.assignment.as_if<AssignmentExpression>()) {
            a->right().visit(*this);
        }
    }

    void handle(const ProceduralDeassignStatement&) {}

    void handle(const NamedValueExpression& nv) {
        reads->insert(&canonical_value_symbol(nv.symbol));
    }

    void handle(const HierarchicalValueExpression& hv) {
        reads->insert(&canonical_value_symbol(hv.symbol));
    }
};

} // namespace

void Lowerer::scan_net_uses() {
    if (reads_scanned_) {
        return;
    }
    read_syms_.clear();
    writes_.clear();
    write_in_.clear();
    NetUseScan scan;
    scan.reads  = &read_syms_;
    scan.writes = &writes_;
    scan.in     = &write_in_;
    top_inst_->visit(scan);
    reads_scanned_ = true;
}

// Whether anything in the top's hierarchy reads `sym`: its own module, a child it is
// passed to, or a hierarchical reference from outside. Fails closed (true) when no
// top is known.
bool Lowerer::net_is_read(const ValueSymbol& sym) {
    if (top_inst_ == nullptr) {
        return true;
    }
    scan_net_uses();
    return read_syms_.contains(&sym);
}

// Whether the module the port `p` belongs to drives the net behind it itself: an
// assignment, gate output or child output port written in the module's own body, to
// bits the port connects. A driver from outside (a hierarchical assignment) is not
// the module's, and the port's own copy is not an assignment at all. Bits are
// compared as the driver tracking does (net_bits): constant and genvar selects
// of packed, multi-dimensional and unpacked-array nets are told apart, and a
// run-time index covers the whole net. Fails closed (true) when no top is known.
bool Lowerer::port_driven_inside(const PortSymbol& p) {
    if (top_inst_ == nullptr) {
        return true;
    }
    scan_net_uses();
    const ValueSymbol& net = canonical_value_symbol(p.internalSymbol->as<ValueSymbol>());
    const auto         it  = writes_.find(&net);
    if (it == writes_.end()) {
        return false;
    }
    const Symbol*     body = &p.getParentScope()->asSymbol();
    const Expression* sel  = p.getInternalExpr();
    const NetBits     mine = sel != nullptr ? net_bits(*sel, net) : whole_net();
    for (const Expression* w : it->second) {
        const auto where = write_in_.find(w);
        if (where == write_in_.end() || static_cast<const Symbol*>(where->second) != body) {
            continue;
        }
        if (mine.overlaps(net_bits(*w, net))) {
            return true;
        }
    }
    return false;
}

// Whether the net `own` (one target of an output port connection) roots at has a
// driver besides this connection that can reach the same bits: another assignment,
// gate output or port connection, or the pull of its net type. Bits are compared as
// the driver tracking does (net_bits), so the instances of a generate loop that
// each drive a constant slice of one net do not count against each other; a
// run-time index covers the whole net. Fails closed (true) when no top is known.
bool Lowerer::other_driver_of(const Expression& own) {
    const ValueSymbol* raw = lvalue_root(own);
    if (raw == nullptr) {
        return false;
    }
    const ValueSymbol& root = canonical_value_symbol(*raw);
    if (root.kind != SymbolKind::Net) {
        return false;
    }
    if (top_inst_ == nullptr || net_pull_value(root.as<NetSymbol>().netType.netKind).has_value()) {
        return true;
    }
    scan_net_uses();
    const auto it = writes_.find(&root);
    if (it == writes_.end()) {
        return false;
    }
    const NetBits mine = net_bits(own, root);
    for (const Expression* w : it->second) {
        if (w != &own && mine.overlaps(net_bits(*w, root))) {
            return true;
        }
    }
    return false;
}

void Lowerer::collect_signals(const InstanceBodySymbol& body) {
    // First pass: record port directions by the symbol they back. Ports exist
    // only on the instance body, never inside a generate block.
    ankerl::unordered_dense::map<const Symbol*, ir::SignalInfo::Direction> port_dir;
    for (const Symbol& m : body.members()) {
        if (m.kind == SymbolKind::Port) {
            const PortSymbol& p = m.as<PortSymbol>();
            if (p.internalSymbol) {
                port_dir[p.internalSymbol] = direction_of(p.direction);
                // Only a variable output port may carry an initializer; an input's
                // is its default connection (LRM 23.2.2.4), which slang already
                // substitutes into the port connection.
                if (p.direction == slang::ast::ArgumentDirection::Out && p.hasInitializer()) {
                    port_initializers_.emplace(p.internalSymbol, &p);
                }
            }
        }
    }

    collect_scope_signals(body, prefix_, &port_dir);
}

// Register the nets and variables of one scope as signals under `prefix`,
// recursing through instantiated generate blocks/arrays (their nets carry the
// block's name in the path). `port_dir`, present only for an instance body,
// tags port-backed signals with their direction; generate-block signals are
// always internal. Child instances are handled by lower_instance, not here.
void Lowerer::collect_scope_signals(
  const Scope&                                                                  scope,
  const std::string&                                                            prefix,
  const ankerl::unordered_dense::map<const Symbol*, ir::SignalInfo::Direction>* port_dir) {
    for (const Symbol& m : scope.members()) {
        switch (m.kind) {
            case SymbolKind::Net:
            case SymbolKind::Variable: {
                const ValueSymbol& vs = m.as<ValueSymbol>();
                cur_range_            = slang::SourceRange{ vs.location, vs.location };

                // An inout/ref port internal aliased to its parent connection
                // (build_inout_aliases) shares that signal instead of getting
                // its own storage — the collapse that makes both sides one net.
                if (const auto ia = inout_alias_.find(&m); ia != inout_alias_.end()) {
                    sigmap_[&vs] = ia->second;
                    break;
                }

                ir::SignalInfo info;
                if (m.kind == SymbolKind::Net) {
                    const NetSymbol& net = m.as<NetSymbol>();
                    // Modeled net kinds (is_modeled_net_kind): wire/tri (+ uwire,
                    // single-driver per slang's MultipleUWireDrivers pass) resolve
                    // to X on conflict; wand/triand and wor/trior carry wired-AND /
                    // wired-OR resolution (net_resolve_tag); tri0/tri1 carry a
                    // resistive pull to 0 / 1 (net_pull_value); supply0/supply1
                    // carry a Supply-strength pull. All Z-default when undriven,
                    // except tri0/tri1/supply0/supply1 which pull to 0 / 1.
                    // This is the DECLARED kind: a net an inout port collapses
                    // onto another takes the simulated net's type (collapse_port_net),
                    // which finalize_sim_nets applies once Collect has met every port.
                    // TODO: trireg carries charge semantics clotho does not model.
                    if (!is_modeled_net_kind(net.netType.netKind)) {
                        unsupported(E(193), std::string(kUnmodeledNetType));
                    }
                    // A delay3 on the net_declaration syntax is either a
                    // true net delay (LRM 28.16, no net_decl_assignment) or,
                    // when the declaration also carries an assignment
                    // (`wire #5 w = expr;`), that ONE assignment's own
                    // continuous-assign delay (LRM 10.3.3's last paragraph:
                    // "shall not be added to the delay of other drivers on
                    // the net") — lowered by lower_net_initializer instead,
                    // exactly like a bare `assign #d`.
                    if (net.getDelay() != nullptr && net.getInitializer() == nullptr) {
                        if (single_delay_expr(*net.getDelay()) == nullptr) {
                            // TODO: rise/fall/turn-off net delay
                            // (`wire #(a,b,c) w;`), LRM 28.16 — same gap as
                            // the continuous-assign / gate delay triple.
                            unsupported(E(194), std::string(kNetDelayTriple));
                        }
                        if (is_aggregate(vs.getType()) || vs.getType().getCanonicalType().isUnpackedArray()) {
                            // TODO: net delay on an unpacked array or aggregate
                            // net — needs a leaf-wise inertial replay (like the
                            // intra-assignment aggregate commit), not the
                            // flat packed-plane resolver fold this forces
                            // every other net delay through.
                            unsupported(E(379),
                                        "net delay on an unpacked-array or unpacked-aggregate net is not supported");
                        }
                    }
                    info.is_net = true;
                }
                info.name       = prefix + std::string(vs.name);
                info.loc        = to_source_loc(vs.location);
                describe_declaration(info, vs, &scope);
                info.type       = lower_type(vs.getType());
                info.dir        = ir::SignalInfo::Direction::Internal;
                if (port_dir != nullptr) {
                    const auto found = port_dir->find(&m);
                    if (found != port_dir->end()) {
                        info.dir = found->second;
                    }
                }
                if (info.dir != ir::SignalInfo::Direction::Internal &&
                    ir::types::contains_string(module_.pool, info.type)) {
                    // TODO: string module ports (needs string-aware port copies
                    // and change propagation). The predicate walks struct members
                    // and container elements as well as array dimensions, so a
                    // struct-with-string port and a queue-of-string port are
                    // caught too -- the old array-only walk let both through.
                    unsupported(E(380),
                                "string module ports are not supported, including a string "
                                "reached through a struct member or a container element");
                }

                const ir::Signal sig = register_signal(std::move(info));
                sigmap_[&vs]         = sig;
                if (m.kind == SymbolKind::Net) {
                    const NetSymbol&       nsym = m.as<NetSymbol>();
                    const NetType::NetKind nk   = nsym.netType.netKind;
                    // A tri0/tri1 / supply0/supply1 net always needs a resolver
                    // so its pull can fill undriven bits — even with zero or one
                    // driver. Record it here (its home scope) so a driverless one
                    // still emits.
                    if (const std::optional<int> pull = net_pull_value(nk)) {
                        net_pull_[static_cast<uint32_t>(sig)] =
                          PullInfo{ *pull, cur_scope_id(), to_source_loc(vs.location), net_pull_strength(nk) };
                    }
                    // A true net delay (validated above) applies to every
                    // driver's contribution to the net, after resolution —
                    // force the net onto the per-driver-slot path even with
                    // a single real driver (like `force`/cmos do), using
                    // this net kind's own fold op rather than assuming
                    // WireRes, so a delayed wand/wor net still resolves by
                    // value instead of by the wrong reducer.
                    if (nsym.getDelay() != nullptr && nsym.getInitializer() == nullptr) {
                        net_delay_[static_cast<uint32_t>(sig)] = net_delay_of(nsym);
                        if (resolved_nets_.insert(static_cast<uint32_t>(sig)).second) {
                            net_resolve_op_[static_cast<uint32_t>(sig)] = net_resolve_tag(nk);
                        }
                    }
                }
                break;
            }
            case SymbolKind::GenerateBlock: {
                const auto& gb = m.as<GenerateBlockSymbol>();
                if (!gb.isUninstantiated) {
                    collect_scope_signals(gb, prefix + gb.getExternalName() + ".", nullptr);
                }
                break;
            }
            case SymbolKind::GenerateBlockArray:
                for (const GenerateBlockSymbol* e : m.as<GenerateBlockArraySymbol>().entries) {
                    if (!e->isUninstantiated) {
                        collect_scope_signals(
                          *e, prefix + gen_entry_name(m.as<GenerateBlockArraySymbol>(), *e) + ".", nullptr);
                    }
                }
                break;
            default:
                break;
        }
    }
}

// Append a declared signal to the module and record it in the currently
// open hierarchy scope, and in signal_scope_, its own inverse: Signal ->
// declaring InstanceScope::id, which sampled_shadow_of uses to find a
// sampled variable's home scope regardless of which scope is currently
// open. Storage the compiler adds goes through register_hidden_signal
// instead, so the scope tree lists exactly the declared signals. scope_stack_ is
// empty only on the standalone Lowerer that registers package/$unit-scope
// state (globals; see lower_globals) and package-scope function statics
// reached through it (see function_id's is_global_subroutine delegation)
// — those signals belong to no top's InstanceScope tree (no signal_scope_
// entry either), and the backend already treats an unclaimed signal as a
// flat root-level field (build_state_types).
ir::Signal Lowerer::register_signal(ir::SignalInfo info) {
    const ir::Signal sig = module_.add_signal(std::move(info));
    if (!scope_stack_.empty()) {
        scope_stack_.back()->signals.push_back(sig);
        signal_scope_[static_cast<uint32_t>(sig)] = scope_stack_.back()->id;
    } else {
        // Package / $unit state, and the statics reached through it: the
        // static unit of the scope being lowered (partition).
        own_signal(sig, owner_in(scope_));
    }

    return sig;
}

// Register storage the compiler adds to the instance being lowered: a loop
// count, a driver contribution, an assertion's state. It belongs to the
// instance's unit like a declared signal, but no scope lists it
// (ir::UnitSignal::scoped), so the scope tree and the VCD dump show only what
// the design declares (LRM 21.7.1.2 dumps the variables of the model).
ir::Signal Lowerer::register_hidden_signal(ir::SignalInfo info) {
    if (scope_stack_.empty()) {
        // Package / $unit storage: no scope lists any of it.
        return register_signal(std::move(info));
    }
    return register_hidden_signal_in(*scope_stack_.back(), std::move(info));
}

ir::Signal Lowerer::register_hidden_signal_in(ir::InstanceScope& node, ir::SignalInfo info) {
    const ir::Signal sig = module_.add_signal(std::move(info));
    own_signal(sig, ir::Owner{ .kind = ir::Owner::Kind::Scope, .index = node.id });
    signal_scope_[static_cast<uint32_t>(sig)] = node.id;
    return sig;
}

// The one hidden signal named `of`'s name plus `suffix`, holding storage the
// compiler keeps beside `of`. It takes its unit and scope from `of`, so there are
// as many of it as of `of`, whichever Lowerer of the design asks first.
ir::Signal Lowerer::companion_signal(ir::Signal of, std::string_view suffix, ir::Ref type, bool is_net) {
    const auto  id  = static_cast<uint32_t>(of);
    std::string key = std::to_string(id) + std::string(suffix);
    if (const auto it = owners_->companions.find(key); it != owners_->companions.end()) {
        return it->second;
    }
    ir::SignalInfo info;
    info.name   = module_.signal(of).name + std::string(suffix);
    info.loc    = module_.signal(of).loc;
    info.type   = type;
    info.is_net = is_net;
    info.dir    = ir::SignalInfo::Direction::Internal;
    // A declared signal of an instance has its unit through its scope; any other
    // has it recorded.
    const auto       scope = signal_scope_.find(id);
    const ir::Owner  owner = scope != signal_scope_.end()
                               ? ir::Owner{ .kind = ir::Owner::Kind::Scope, .index = scope->second }
                               : owners_->attribution.signals.at(id);
    const ir::Signal sig   = module_.add_signal(std::move(info));
    own_signal(sig, owner);
    if (owner.kind == ir::Owner::Kind::Scope) {
        signal_scope_[static_cast<uint32_t>(sig)] = owner.index;
    }
    owners_->companions.emplace(std::move(key), sig);
    return sig;
}

void Lowerer::own_signal(ir::Signal sig, ir::Owner owner) {
    std::vector<ir::Owner>& owners = owners_->attribution.signals;
    const auto              i      = static_cast<uint32_t>(sig);
    if (owners.size() <= i) {
        owners.resize(i + 1);
    }
    owners[i] = owner;
}

ir::Signal Lowerer::signal_of(const ValueSymbol& sym) {
    const ValueSymbol& csym = canonical_value_symbol(sym);
    if (csym.kind == SymbolKind::ModportPort) {
        // TODO: modport expression port with a structural connection
        // (`.name(sig[hi:lo])` or a concat, LRM 25.5.3) — maps to a bit
        // sub-range, not a whole signal, so it must lower as that
        // sub-lvalue. Plain renames resolve above.
        unsupported(E(381),
                    "modport expression port with a non-trivial connection "
                    "expression is not supported");
    }
    const auto it = sigmap_.find(&csym);
    if (it != sigmap_.end()) {
        return it->second;
    }
    if (csym.kind == SymbolKind::ClassProperty &&
        csym.as<slang::ast::ClassPropertySymbol>().lifetime == slang::ast::VariableLifetime::Static) {
        // A static class property gets persistent module-signal storage
        // (declare_static_prop): eagerly for an initialized property, on first
        // access otherwise, and the value paths do that themselves. A reference
        // that arrives here instead --
        // `@(C::e)` on a static event property, which resolves through
        // event_signal -- must trigger the same registration rather than report
        // the property as unknown.
        return declare_static_prop(csym.as<slang::ast::ClassPropertySymbol>());
    }
    if (const SubroutineSymbol* method = static_local_method(csym)) {
        // A sibling method's hierarchical name (`visit.cr`) can be lowered before
        // the body declaring the static.
        return declare_method_static(*method, csym.as<VariableSymbol>());
    }
    unsupported(E(382), "reference to unknown signal '" + std::string(csym.name) + "'");
}

// Register a procedural local variable (a for-loop control variable or a
// block-local declaration) as backing signal storage, reusing the signal
// machinery for its loads/stores. Idempotent.
//
// NOTE: this gives the local static, signal-like storage rather than true
// per-entry automatic lifetime (12.7.1). That is correct for the
// non-recursive, single-instance processes the simulator models today, and
// matches how module variables are already handled.
ir::Signal Lowerer::declare_local(const ValueSymbol& vs) {
    const auto it = sigmap_.find(&vs);
    if (it != sigmap_.end()) {
        return it->second;
    }

    ir::SignalInfo info;
    // Temp variables (array-method iterators, pattern variables) can share a name in
    // one package or module scope, so give their signal storage a unique internal name
    // while leaving `info.vcd.name` unchanged.
    const bool is_temp = vs.kind == SymbolKind::Iterator || vs.kind == SymbolKind::PatternVar;
    info.name =
      is_temp ? prefix_ + "__" + std::string(vs.name) + std::to_string(next_temp_id()) : prefix_ + std::string(vs.name);
    info.loc = to_source_loc(vs.location);
    describe_declaration(info, vs, vs.getParentScope());
    info.type       = lower_type(vs.getType());
    info.dir        = ir::SignalInfo::Direction::Internal;
    if (const auto* var = vs.as_if<VariableSymbol>()) {
        info.automatic = var->lifetime == slang::ast::VariableLifetime::Automatic;
    }

    const ir::Signal sig = register_signal(std::move(info));
    sigmap_[&vs]         = sig;

    return sig;
}

namespace {

// Each compilation unit is a `$unit` (LRM 3.12.1). That of the design's own files
// keeps the name, and library units (-v, -y) are numbered after it, so adding a
// library renames no variable of the design's.
std::string unit_scope_name(slang::ast::Compilation& comp, const Symbol& unit) {
    const auto is_library = [&](const Symbol& u) {
        return std::ranges::any_of(comp.getSyntaxTrees(), [&](const auto& tree) {
            return tree->isLibraryUnit && &tree->root() == u.getSyntax();
        });
    };
    const auto   units   = comp.getRoot().compilationUnits;
    const bool   library = is_library(unit);
    const auto   at      = std::ranges::find(units, &unit);
    const size_t n =
      library ? static_cast<size_t>(std::ranges::count_if(units, [&](const auto* u) { return !is_library(*u); })) +
                  static_cast<size_t>(std::count_if(units.begin(), at, [&](const auto* u) { return is_library(*u); }))
              : static_cast<size_t>(std::count_if(units.begin(), at, [&](const auto* u) { return !is_library(*u); }));
    return n == 0 ? "$unit" : "$unit_" + std::to_string(n);
}

} // namespace

// The var_type of a net of `kind`, or `of_data` for a user-defined nettype, which
// VCD has no var_type for.
static ir::types::VcdVarType net_var_type(NetType::NetKind kind, ir::types::VcdVarType of_data) {
    using Var = ir::types::VcdVarType;
    switch (kind) {
        case NetType::Wire:
        case NetType::UWire: // 21.7.2.3
            return Var::Wire;
        case NetType::Tri:
            return Var::Tri;
        case NetType::Tri0:
            return Var::Tri0;
        case NetType::Tri1:
            return Var::Tri1;
        case NetType::TriAnd:
            return Var::Triand;
        case NetType::TriOr:
            return Var::Trior;
        case NetType::TriReg:
            return Var::Trireg;
        case NetType::WAnd:
            return Var::Wand;
        case NetType::WOr:
            return Var::Wor;
        case NetType::Supply0:
            return Var::Supply0;
        case NetType::Supply1:
            return Var::Supply1;
        case NetType::Interconnect:
        case NetType::UserDefined:
        case NetType::Unknown:
            break;
    }
    return of_data;
}

void Lowerer::describe_interconnect_ports() {
    for (const size_t i : interconnect_ports_) {
        ir::Attribution::PortAlias& pa  = owners_->attribution.port_aliases[i];
        const auto                  sim = sim_nets_.find(static_cast<uint32_t>(pa.target));
        if (sim != sim_nets_.end()) {
            pa.vcd.var_type = net_var_type(sim->second.type->netKind, pa.vcd.var_type);
        }
    }
}

// Table 21-11 and 21.7.5. An unpacked array is described by its element, as it is
// dumped element by element. A type that is refused or left out by its IR type
// (vcd_form) takes the default.
ir::types::VcdDecl Lowerer::vcd_decl_of(const ValueSymbol& sym) {
    using Var                 = ir::types::VcdVarType;
    const slang::ast::Type* t = &sym.getType().getCanonicalType();
    while (t->isUnpackedArray()) {
        t = &t->getArrayElementType()->getCanonicalType();
    }
    // An enum is dumped as its base type, which is int unless the declaration
    // names one.
    if (t->kind == SymbolKind::EnumType) {
        t = &t->as<slang::ast::EnumType>().baseType.getCanonicalType();
    }

    ir::types::VcdDecl      out;
    out.name                         = std::string(sym.name);
    const slang::ast::Type& declared = sym.getType().getCanonicalType();
    if (declared.kind == SymbolKind::FixedSizeUnpackedArrayType) {
        const slang::ConstantRange range = declared.getFixedRange();
        out.elem_left                    = range.left;
        out.elem_right                   = range.right;
    }
    if (t->isCHandle() || t->isCovergroup() || t->isUnpackedUnion()) {
        out.var_type = Var::None;
    } else if (t->isEvent()) {
        out.var_type = Var::Event;
    } else if (t->isFloating()) {
        out.var_type =
          t->as<slang::ast::FloatingType>().floatKind == slang::ast::FloatingType::RealTime ? Var::Realtime : Var::Real;
    } else if (t->kind == SymbolKind::PredefinedIntegerType) {
        const auto kind = t->as<slang::ast::PredefinedIntegerType>().integerKind;
        if (kind == slang::ast::PredefinedIntegerType::Int || kind == slang::ast::PredefinedIntegerType::Integer) {
            out.var_type = Var::Integer;
        } else if (kind == slang::ast::PredefinedIntegerType::Time) {
            out.var_type = Var::Time;
        }
    }
    if (sym.kind == SymbolKind::Net && out.var_type != Var::None) {
        out.var_type = net_var_type(sym.as<NetSymbol>().netType.netKind, out.var_type);
    }

    // The range a vector was declared with; other packed shapes, one with several
    // dimensions among them, are [width-1:0]. A var_type that says its width
    // has none.
    if (!t->isIntegral() || t->kind == SymbolKind::ScalarType || out.var_type == Var::Integer ||
        out.var_type == Var::Time || out.var_type == Var::None) {
        return out;
    }
    out.is_vector = true;
    out.msb       = static_cast<int32_t>(t->getBitWidth()) - 1;
    if (t->kind == SymbolKind::PackedArrayType) {
        const auto& array = t->as<slang::ast::PackedArrayType>();
        if (array.elementType.getCanonicalType().kind == SymbolKind::ScalarType) {
            out.msb = array.range.left;
            out.lsb = array.range.right;
        }
    }
    return out;
}

void Lowerer::describe_declaration(ir::SignalInfo& info, const ValueSymbol& sym, const Scope* decl) {
    // The backend allocates an event's trigger timestamp only for a signal with
    // this flag, so `-> e` on an event without it stores through null.
    info.is_event   = sym.getType().isEvent();
    info.keep_apart = rng_classes_ != nullptr && rng_classes_->ref_reachable(sym);
    info.vcd        = vcd_decl_of(sym);
    info.dump_scope = dump_scope_of(decl, sym.getType(), info.vcd.var_type);
}

// The dump scopes of a variable declared in `decl` (SignalInfo::dump_scope): each
// begin-end or fork-join block, function, task and generate block between it and
// its instance, package or `$unit`, and that package or `$unit` itself. LRM
// 21.7.2.1 gives a $scope a scope_identifier, which an unnamed block lacks; it is
// dumped as `unnamedblk<N>`, N the block's position among the unnamed blocks of
// its scope. A class method's variables stay in the instance's scope: scope_type
// has no class.
//
// A package's or `$unit`'s variable gets no scopes, which leaves it out of the
// dump, when no $dumpvars asks for the packages or the dump does not write it
// (types::vcd_form is not Value). Refusing a type with no VCD form, as for a
// module's variable, would refuse a design for importing a package that has one.
std::vector<ir::DumpScope> Lowerer::dump_scope_of(const Scope*            decl,
                                                  const slang::ast::Type& type,
                                                  ir::types::VcdVarType   declared) {
    using Kind = ir::DumpScope::Kind;
    std::vector<ir::DumpScope> path;
    for (const Scope* s = decl; s != nullptr; s = s->asSymbol().getParentScope()) {
        const Symbol& sym = s->asSymbol();
        if (sym.kind == SymbolKind::StatementBlock) {
            const auto& block = sym.as<slang::ast::StatementBlockSymbol>();
            path.push_back({ block.blockKind == slang::ast::StatementBlockKind::Sequential ? Kind::Begin : Kind::Fork,
                             block.name.empty() ? "unnamedblk" + std::to_string(unnamed_block_ordinal(block))
                                                : std::string(block.name) });
        } else if (sym.kind == SymbolKind::Subroutine) {
            const Scope* owner = sym.getParentScope();
            if (owner != nullptr && owner->asSymbol().kind == SymbolKind::ClassType) {
                return {};
            }
            path.push_back({ sym.as<SubroutineSymbol>().subroutineKind == slang::ast::SubroutineKind::Task
                               ? Kind::Task
                               : Kind::Function,
                             std::string(sym.name) });
        } else if (sym.kind == SymbolKind::GenerateBlock) {
            // As the hierarchy names it (27.6): the label or genblk<n>, and
            // <loop>[<genvar>] for an entry of a loop generate.
            const auto&  block = sym.as<slang::ast::GenerateBlockSymbol>();
            const Scope* up    = sym.getParentScope();
            const bool   entry = up != nullptr && up->asSymbol().kind == SymbolKind::GenerateBlockArray;
            path.push_back({ Kind::Generate,
                             entry ? gen_entry_name(up->asSymbol().as<slang::ast::GenerateBlockArraySymbol>(), block)
                                   : std::string(block.getExternalName()) });
        } else if (sym.kind == SymbolKind::Package || sym.kind == SymbolKind::CompilationUnit) {
            if (!design_dumps_packages_) {
                return {};
            }
            // An unpacked struct, or an array of them, keeps its scope so that
            // warn_package_structs finds it (Lower.cpp).
            const ir::types::VcdForm form = ir::types::vcd_form(module_.pool, lower_type(type), declared);
            if (form != ir::types::VcdForm::Value && form != ir::types::VcdForm::UnpackedStruct) {
                return {};
            }
            std::string name =
              sym.kind == SymbolKind::Package ? std::string(sym.name) : unit_scope_name(s->getCompilation(), sym);
            path.push_back({ Kind::Package, std::move(name) });
            break;
        } else if (sym.kind != SymbolKind::GenerateBlockArray) {
            break;
        }
    }
    std::reverse(path.begin(), path.end());
    return path;
}

uint32_t Lowerer::unnamed_block_ordinal(const slang::ast::StatementBlockSymbol& block) {
    if (const auto it = unnamed_block_ordinals_.find(&block); it != unnamed_block_ordinals_.end()) {
        return it->second;
    }
    uint32_t n = 0;
    for (const Symbol& m : block.getParentScope()->members()) {
        if (m.kind == SymbolKind::StatementBlock && m.name.empty()) {
            unnamed_block_ordinals_.emplace(&m, ++n);
        }
    }
    const auto it = unnamed_block_ordinals_.find(&block);
    if (it == unnamed_block_ordinals_.end()) {
        internal_error("internal: an unnamed block is not a member of its parent scope");
    }
    return it->second;
}

// A parameter / specparam (LRM 6.20, 23.10) whose value a runtime index has
// to address: `localparam int P[0:3] = '{...}; x = P[i]`. Neither route an
// ordinary reference takes works — an elaboration constant has no storage to
// address, and a non-constant selector defeats the fold — so the value is
// materialized as a read-only table instead. Genvars and enum members are
// deliberately excluded: an enum member always folds, and a genvar's symbol
// is shared across loop iterations, so one baked value would be wrong.
bool Lowerer::is_const_table_symbol(const ValueSymbol& s) {
    return s.kind == SymbolKind::Parameter || s.kind == SymbolKind::Specparam;
}

// Materialize such a constant as a signal whose whole image is interned once
// (SignalInfo::const_data); the backend bakes it into the state field's
// static initializer, so the table costs no instructions at elaboration or
// at time zero and every reader is an ordinary indexed load. Idempotent.
//
// Registered unscoped, like package-scope state: the table belongs to no
// instance's hierarchy (nothing writes it, nothing dumps it, and its value is
// fixed at elaboration), and keeping it out of the InstanceScope tree leaves
// per-scope signal order — and so the backend's state layout — exactly as the
// Collect pass built it, which is what lets this run lazily during Emit.
ir::Signal Lowerer::const_table_signal(const ValueSymbol& vs) {
    const auto it = sigmap_.find(&vs);
    if (it != sigmap_.end()) {
        return it->second;
    }

    const slang::ConstantValue* cv = nullptr;
    if (const auto* p = vs.as_if<slang::ast::ParameterSymbol>()) {
        cv = &p->getValue();
    } else if (const auto* sp = vs.as_if<slang::ast::SpecparamSymbol>()) {
        cv = &sp->getValue();
    }
    if (cv == nullptr || cv->bad()) {
        // Callers pass a parameter or specparam, and slang has diagnosed any it
        // could not evaluate.
        internal_error("internal: reference to unknown signal '" + std::string(vs.name) +
                       "': a constant table with no constant value");
    }

    const ir::Ref  ty     = lower_type(vs.getType());
    // Only the runtime can construct a string or a container, so a constant that holds one is
    // seeded at time zero instead of baked into a static image.
    const bool     seeded = ir::types::has_heap_leaf(module_.pool, ty);
    // A class parameter is named by its class's path, which carries a
    // specialization's arguments (unit_path): each specialization has its own
    // value (LRM 8.25), and an import finds a signal by name.
    std::string cls;
    if (const slang::ast::Scope* sc = vs.getParentScope();
        sc != nullptr && sc->asSymbol().kind == SymbolKind::ClassType) {
        cls = unit_path(sc->asSymbol(), unit_frame(sc)) + "::";
    }
    ir::SignalInfo info;
    info.name = prefix_ + cls + std::string(vs.name);
    info.loc  = to_source_loc(vs.location);
    info.type = ty;
    info.dir  = ir::SignalInfo::Direction::Internal;
    if (!seeded) {
        std::vector<uint8_t> image;
        image.reserve(module_.pool.layout(ty).byte_count);
        append_const_image(*cv, ty, image);
        info.const_data = module_.pool.put_value(ty, image);
    }

    const ir::Signal sig = module_.add_signal(std::move(info));
    sigmap_[&vs]         = sig;
    own_signal(sig, owner_in(vs.getParentScope()));

    if (seeded) {
        // The handles this value needs only exist at run time, so the table is
        // built once in PreInit instead of baked. PreInit stores service no
        // wait queue and run before every process, so the table is settled
        // before the first reader — including a declaration initializer that
        // reads it, whose own store is appended after these.
        if (!preinit_) {
            preinit_.emplace(module_, this);
        }
        hir::Builder&       pb = *preinit_;
        const ir::SourceLoc pl = to_source_loc(vs.location);
        emit_const_seed(pb.signal(sig, pl), ty, vs.getType(), *cv, pb, pl);
    }

    return sig;
}

// The name of a static declared in a subroutine, up to its own name: where the
// declaring instance puts it, then the subroutine. A method's static is named by
// its class first (the class's path, which tells one specialization from another),
// since two classes of one unit can each have a method of one name, and a static of
// one name in it, and then by the blocks of the method that enclose it (an unnamed
// one as `unnamedblk<N>`, as dump_scope_of names it), since two blocks of one
// method can each declare a static of one name (LRM 23.6: "Named blocks within ...
// tasks and functions shall create new branches"). `scope` is the scope declaring
// the static, or the subroutine itself.
std::string Lowerer::subroutine_static_prefix(const std::optional<Home>& home, const Scope* scope) {
    for (const Scope* s = scope; s != nullptr; s = s->asSymbol().getParentScope()) {
        if (s->asSymbol().kind != SymbolKind::Subroutine) {
            continue;
        }
        const Scope* owner = s->asSymbol().getParentScope();
        if (owner != nullptr && owner->asSymbol().kind == SymbolKind::ClassType) {
            std::string blocks;
            for (const Scope* b = scope; b != s; b = b->asSymbol().getParentScope()) {
                if (const auto* block = b->asSymbol().as_if<slang::ast::StatementBlockSymbol>()) {
                    blocks.insert(0,
                                  (block->name.empty() ? "unnamedblk" + std::to_string(unnamed_block_ordinal(*block))
                                                       : std::string(block->name)) +
                                    ".");
                }
            }
            return (home ? home->instance_prefix : prefix_) + unit_path(owner->asSymbol(), unit_frame(owner)) +
                   "::" + fn_ctx_->name_prefix + blocks;
        }
        break;
    }

    return (home ? home->prefix : prefix_) + fn_ctx_->name_prefix;
}

// A static-lifetime function local: it persists across calls (LRM 13.4.2), so
// it gets persistent module-signal storage, initialized once at time zero —
// not the per-call frame. Named with the function qualifier to avoid clashes.
// It belongs to the instance that declares the subroutine, not to whichever
// instance's code first calls it (`a.f()` from the parent): every instance has
// its own copy (LRM 13.4.2), under its own name.
ir::Signal Lowerer::declare_static_local(const ValueSymbol& vs) {
    const auto it = sigmap_.find(&vs);
    if (it != sigmap_.end()) {
        return it->second;
    }
    const std::optional<Home> home = home_of(vs.getParentScope());
    ir::SignalInfo            info;
    info.name            = subroutine_static_prefix(home, vs.getParentScope()) + std::string(vs.name);
    info.loc             = to_source_loc(vs.location);
    describe_declaration(info, vs, vs.getParentScope());
    info.type            = lower_type(vs.getType());
    info.dir             = ir::SignalInfo::Direction::Internal;
    const ir::Signal sig = register_declared_signal(home, std::move(info));
    sigmap_[&vs]         = sig;

    return sig;
}

// The signal of the `static` member `leaf` declared in `scope` (LRM 8.9, 18.5.10): one for all its
// instances. Its name is the path of the class (unit_path, which carries a specialization's arguments
// and the classes it is nested in: each specialization has its own statics, LRM 8.25), and a name is
// all another unit imports one by. A class a module declares keeps its statics in that instance. The
// caller declares a member of a package or `$unit` class once, through the globals Lowerer.
ir::Signal Lowerer::register_static_member(const slang::ast::Scope*       scope,
                                           std::string_view               leaf,
                                           ir::Ref                        type,
                                           ir::SourceLoc                  loc,
                                           const slang::ast::ValueSymbol* described) {
    const slang::ast::Symbol& owner = scope->asSymbol();
    const std::string         cls =
      (owner.kind == SymbolKind::ClassType ? unit_path(owner, unit_frame(scope)) : std::string(owner.name)) + "::";
    const std::optional<Home> home = home_of(scope);
    ir::SignalInfo            info;
    info.name = (home ? home->instance_prefix : prefix_) + cls + std::string(leaf);
    info.loc  = loc;
    info.type = type;
    info.dir  = ir::SignalInfo::Direction::Internal;
    if (described != nullptr) {
        describe_declaration(info, *described, scope);
    }
    return register_declared_signal(home, std::move(info));
}

// A static class property (LRM 8.9): ONE slot shared across every instance of
// the class (and its derived classes), not part of the per-object body. Like a
// static function local — persistent module-signal storage, keyed by the
// property symbol, class-qualified name — but resolved wherever the property is
// referenced (`obj.p`, `C::p`, or a bare `p` in a method). Declared EAGERLY for
// every class the design elaborates (init_static_class_props): LRM 6.21 runs a
// static's initializer "only once at the beginning of simulation", reader or
// no reader, so waiting for an access site would silently skip a write-only
// property (UVM's whole factory registration). Access sites still land here
// first when they precede the eager pass (a package variable's initializer
// reading `C::x`); the sigmap_ cache is what makes the two paths meet at one
// signal and ONE queued initializer. The initializer runs at time zero via the
// PreInit process (LRM 8.9.2), like a module-level static variable.
ir::Signal Lowerer::declare_static_prop(const slang::ast::ClassPropertySymbol& prop) {
    const auto it = sigmap_.find(&prop);
    if (it != sigmap_.end()) {
        return it->second;
    }
    if (globals_ != nullptr && this != globals_ && is_global_scope(prop.getParentScope())) {
        // A property of a package / `$unit` class has no instance multiplicity
        // (LRM 8.9: one version "shared by all instances"; 6.21): one slot for the
        // design, owned by the shared globals Lowerer -- the same one that lowers
        // the class's methods (function_id's delegation). Declaring it here as well
        // would give this top's accesses (`obj.p`, `C::p`) a slot the methods never
        // see. Cached locally so the lookup above hits next time. A property of a
        // generic specialized with a module's own class is not global
        // (is_global_scope): it is this top's, like the methods that reach it.
        const Restore<const Scope*> scope(globals_->scope_, prop.getParentScope());
        const ir::Signal            sig = globals_->declare_static_prop(prop);
        sigmap_.emplace(&prop, sig);
        return sig;
    }
    const ir::Ref pty = lower_type(prop.getType());
    // Lowering the type can lay out a class whose method bodies name this very
    // property, which then has declared it.
    if (const auto again = sigmap_.find(&prop); again != sigmap_.end()) {
        return again->second;
    }
    const ir::Signal sig =
      register_static_member(prop.getParentScope(), prop.name, pty, to_source_loc(prop.location), &prop);
    sigmap_[&prop]       = sig;
    const std::optional<Home> home = home_of(prop.getParentScope());

    // Queue the initializer once (this is the first-access path). LRM 8.9's own
    // example initializes a static property with `$fopen("data", "r")`, so this
    // is not restricted to constant expressions.
    if (const Expression* init = prop.getInitializer()) {
        HomePreInit home_init(*this, home);
        if (!preinit_) {
            preinit_.emplace(module_, this);
        }
        hir::Builder&       pb = *preinit_;
        const ir::SourceLoc il = loc(*init);
        // A static property's initializer is class scope, not any method's
        // frame: LRM 8.11 permits `this` only inside a non-static method, so
        // nothing here may bind to a frame local or to an object. First access
        // can happen from inside an unrelated method body or another class's
        // property initializer, so drop both handles — a stray non-static
        // reference then fails loudly instead of silently reading whichever
        // frame / object happened to be mid-lowering.
        const Restore<FnCtx*>                  no_frame(fn_ctx_, nullptr);
        const Restore<DefaultScope>            no_default(default_scope_, {});
        if (is_aggregate(prop.getType()) || is_unpacked_container(prop.getType())) {
            // The shared slot is ordinary aggregate signal storage (register_signal
            // with the lowered type, exactly like a module-level variable), so an
            // unpacked array / queue / dynamic array / associative array
            // initializer builds into it through the same element-wise,
            // handle-aware path a module-level declaration initializer takes
            // (lower_var_initializer). A plain scalar `assign` would bit-blast the
            // container's handle instead.
            emit_agg_store(pb.signal(sig, il), pty, *init, pb, il);
        } else if (prop.getType().getCanonicalType().isString()) {
            // A string assigns as a whole handle, never through coerce: an integer
            // conversion rejects a string value outright. Mirrors emit_class_property_inits' string case.
            const ir::Place dst = pb.signal(sig, il);
            const ir::Index val = lower_expr(*init, pb);
            pb.assign(dst, val, il);
        } else {
            const ir::Place dst = pb.signal(sig, il);
            const ir::Index val = coerce(lower_expr(*init, pb), *init->type, pty, pb, il);
            pb.assign(dst, val, il);
        }
        home_init.commit();
    } else if (aggregate_has_field_defaults(prop.getType())) {
        // No initializer of its own: the field-level defaults its struct type
        // declares (LRM 7.2.1), once, as for a module-level variable.
        HomePreInit home_init(*this, home);
        if (!preinit_) {
            preinit_.emplace(module_, this);
        }
        const ir::SourceLoc                    pl = to_source_loc(prop.location);
        const Restore<FnCtx*>                  no_frame(fn_ctx_, nullptr);
        const Restore<DefaultScope>            no_default(default_scope_, {});
        emit_field_defaults(preinit_->signal(sig, pl), prop.getType(), *preinit_, pl);
        home_init.commit();
    }
    return sig;
}

// True if `vs` is a static-lifetime procedural local, i.e. one whose storage
// persists across entries to its block or call: a module Signal in a process, a
// persistent Signal in a subroutine. A loop control variable is always treated as
// per-call (force_frame), since the loop initialization resets it on every entry
// regardless, and LRM 6.21 makes a declared loop variable automatic anyway.
//
// The lifetime is what decides WHEN the declaration initializer runs, so this is
// not conditioned on being inside a subroutine: `static int n = 0;` in an
// `initial` block's loop body initializes once before time zero (LRM 6.21's
// worked example prints 1..9 for it, not 1 2 3 three times), exactly like the
// same declaration inside a function.
bool Lowerer::is_static_local(const VariableSymbol& vs, bool force_frame) const {
    return !force_frame && vs.lifetime == slang::ast::VariableLifetime::Static;
}

// Ensure storage exists for a procedural local declaration / loop variable.
// Outside a function: a module Signal. Inside a function: a persistent Signal
// for a static local, else a per-call frame Local.
void Lowerer::declare_storage(const VariableSymbol& vs, bool force_frame) {
    // A variable living in a GC box has no storage of its own: value_lvalue routes
    // every access through the box, so a slot allocated here would never be read,
    // and in a process body a SIGNAL allocated here would sit in the design state
    // (and in a dump) never written. Covers a captured automatic and a fork-scope
    // declaration alike.
    if ((fn_ctx_ != nullptr && fn_ctx_->boxed.contains(&vs)) || proc_fork_boxes_.contains(&vs)) {
        return;
    }
    // A fixed unpacked array frame local is a per-call frame Local with the
    // canonical aggregate storage mirror (build_frame_layout); its managed leaves
    // are constructed by init_frame and released by release_body_values, so a
    // string / container element needs nothing extra here. A static-lifetime
    // array local keeps persistent module-memory storage below.
    if (fn_ctx_ == nullptr) {
        declare_local(vs);
    } else if (is_static_local(vs, force_frame)) {
        declare_static_local(vs);
    } else {
        fn_local(vs);
    }
}

} // namespace clotho::lower
