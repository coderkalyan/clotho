// Taking a stream apart: a stream assigned to one variable (LRM 11.4.14), and a streaming
// concatenation as the target of an assignment (11.4.14.3, 11.4.14.4).

#include "lower/Lowerer.h"

#include <numeric>

namespace clotho::lower {

static constexpr std::string_view kStreamTooShort =
  "streaming assignment source is narrower than its target (LRM 11.4.14.3)";
static constexpr std::string_view kStreamUneven =
  "the bits left for a dynamically sized streaming target do not fill whole elements (LRM 11.4.14.4)";

// What the first part of `t` that grows can take, which is everything that the others leave (LRM
// 6.24.3). A dynamic array of elements that grow gets as few of them as can hold the data: one.
Lowerer::StreamGrowth Lowerer::stream_growth(const slang::ast::Type& t) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (ct.isString()) {
        return { .unit = 8 };
    }
    if (ct.isUnpackedStruct()) {
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            if (stream_shape(f->getType()).grows) {
                return stream_growth(f->getType());
            }
        }
    }
    assert(ct.isUnpackedArray());
    const slang::ast::Type& elem  = *ct.getArrayElementType();
    const StreamShape       shape = stream_shape(elem);
    if (ct.hasFixedRange() || ct.isAssociativeArray()) {
        return stream_growth(elem);
    }
    if (!shape.grows) {
        return { .unit = shape.bits };
    }
    const StreamGrowth inner = stream_growth(elem);
    return { .extra = shape.bits + inner.extra, .unit = inner.unit };
}

// The next `width` bits, as a value of type `ty`.
ir::Index Lowerer::next_stream_bits(StreamSource& src, uint32_t width, ir::Ref ty, hir::Builder& b, ir::SourceLoc l) {
    using T = hir::Inst::Tag;
    if (!src.in_buffer()) {
        src.pos -= width;
        const ir::Index v = src.pos == 0 ? src.value : b.binary(T::Srl, src.value, int_const(src.pos, 32, b, l), l);
        return b.convert(v, ty, false, l);
    }
    const bool      four  = src.four && module_.pool.layout(ty).domain == ir::Domain::Four;
    const ir::Index at    = b.load(src.cursor.lv(b, l), l);
    const ir::Index bits  = b.stream_get(at, make_int_type(width, four), l);
    const ir::Index value = b.convert(bits, ty, false, l);
    const ir::Place slot  = src.cursor.lv(b, l);
    b.assign(slot, b.binary(T::Add, at, int_const(width, 64, b, l), l), l);
    return value;
}

// Overwrites the `count` elements of `array`, a temporary of packed elements, from the buffer.
void Lowerer::fill_elements(ir::Place     array,
                            ir::Index     count,
                            ir::Ref       element,
                            StreamSource& src,
                            hir::Builder& b,
                            ir::SourceLoc l) {
    using T                = hir::Inst::Tag;
    const ir::Index at     = b.load(src.cursor.lv(b, l), l);
    const ir::Index width  = int_const(module_.pool.layout(element).width, 64, b, l);
    const ir::Place cursor = src.cursor.lv(b, l);
    b.stream_fill(array, at, !src.four, l);
    b.assign(cursor, b.binary(T::Add, at, b.binary(T::Mul, count, width, l), l), l);
}

// Fills the variable `lv` of IR type `ty`, the reverse of put_stream_place.
void Lowerer::fill_from_stream(ir::Place               lv,
                               ir::Ref                 ty,
                               const slang::ast::Type& t,
                               StreamSource&           src,
                               hir::Builder&           b,
                               ir::SourceLoc           l,
                               WriteWhen               when) {
    const slang::ast::Type& ct = t.getCanonicalType();
    const ir::Type          it = std::get<ir::Type>(module_.pool.get(ty));
    if (ct.isUnpackedUnion()) {
        const ir::Ref member = lower_type(first_union_member(ct));
        assign_place(union_stream_bits(lv, ct, b, l),
                     next_stream_bits(src, module_.pool.layout(member).width, member, b, l),
                     b,
                     l,
                     when);
    } else if (ct.isString() || it.kind == ir::Type::Kind::Queue || it.kind == ir::Type::Kind::DynArray) {
        if (when.at == hir::When::Nonblocking) {
            // TODO: a string / queue / dynamic-array operand of a nonblocking streaming
            // target. The destination is resized and then filled, which is not one
            // deferrable leaf store; a timed update needs the deferred record's
            // owned-handle tail class (docs/design/intra-assignment-timing.md, R3).
            unsupported(E(109),
                        "a nonblocking assignment to a streaming target with a string, queue or "
                        "dynamic-array operand is not supported");
        }
        fill_growing(lv, ty, t, src, b, l);
    } else if (ct.isUnpackedArray()) {
        const slang::ast::Type& et   = *ct.getArrayElementType();
        const auto              fill = [&](ir::Place elem) { fill_from_stream(elem, it.element, et, src, b, l, when); };
        if (it.kind == ir::Type::Kind::Assoc) {
            // The entries there are, in index order (docs/LRM_NOTES.md).
            emit_entry_loop(lv, ty, b, l, fill);
        } else if (src.in_buffer() && et.isIntegral() && when.timing == nullptr) {
            const ir::Place filled = make_canonical_agg_temp(ty, b, l);
            fill_elements(filled, int_const(ct.getFixedRange().width(), 64, b, l), it.element, src, b, l);
            emit_agg_copy(lv, filled, ty, b, l, when);
        } else if (src.in_buffer()) {
            emit_elem_loop(lv, ty, b, l, fill);
        } else {
            for (uint32_t k = 0; k < ct.getFixedRange().width(); ++k) {
                fill(b.elem_select(lv, elem_coord_const(it, k, b, l), ty, l));
            }
        }
    } else if (ct.isUnpackedStruct()) {
        const auto fields = module_.pool.struct_fields(it.fields_id);
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            const ir::Place member = b.member_select(lv, f->fieldIndex, ty, l);
            fill_from_stream(member, fields[f->fieldIndex].type, f->getType(), src, b, l, when);
        }
    } else {
        assign_place(lv, next_stream_bits(src, module_.pool.layout(ty).width, ty, b, l), b, l, when);
    }
}

// Resizes a string, queue or dynamic array to the `rest` bits of the buffer and fills it. The
// next one gets none.
void Lowerer::fill_growing(ir::Place               lv,
                           ir::Ref                 ty,
                           const slang::ast::Type& t,
                           StreamSource&           src,
                           hir::Builder&           b,
                           ir::SourceLoc           l) {
    using T                = hir::Inst::Tag;
    const bool        text = t.isString();
    const StreamShape elem =
      text ? StreamShape{ .bits = 8 } : stream_shape(*t.getCanonicalType().getArrayElementType());
    const ir::Index rest  = b.load(src.rest.lv(b, l), l);
    const ir::Index zero  = int_const(0, 64, b, l);
    const ir::Index width = int_const(elem.bits, 64, b, l);
    ir::Index       count = zero;
    ir::Index       left  = zero;
    if (elem.grows) {
        const ir::Index some = b.binary(T::Ne, rest, zero, l);
        count                = b.convert(some, make_int_type(64, false), false, l);
        left                 = b.select(some, b.binary(T::Sub, rest, width, l), zero, l);
    } else if (elem.bits != 0) {
        count = b.binary(T::UDiv, rest, width, l);
    }
    const ir::Place slot = src.rest.lv(b, l);
    b.assign(slot, left, l);

    if (text) {
        const ir::Index empty = b.constant(string_value_ref(""), l);
        b.assign(lv, empty, l);
        const ir::Index at     = b.load(src.cursor.lv(b, l), l);
        const ir::Place cursor = src.cursor.lv(b, l);
        b.stream_fill_string(lv, at, count, l);
        b.assign(cursor, b.binary(T::Add, at, b.binary(T::Mul, count, int_const(8, 64, b, l), l), l), l);
        return;
    }
    const slang::ast::Type& et  = *t.getCanonicalType().getArrayElementType();
    const ir::Type          it  = std::get<ir::Type>(module_.pool.get(ty));
    const ir::Ref           i32 = make_int_type(32, false);
    if (et.isIntegral()) {
        const ir::Ref   aty    = dyn_array_type(it.element, it.elem_signed);
        const ir::Place filled = make_arg_temp(aty, b, l);
        b.dyn_array_new(filled, b.convert(count, i32, false, l), std::nullopt, aty, l);
        fill_elements(filled, count, it.element, src, b, l);
        b.container_move(lv, filled, l);
        return;
    }
    if (it.kind == ir::Type::Kind::DynArray) {
        b.dyn_array_new(lv, b.convert(count, i32, false, l), std::nullopt, ty, l);
        emit_count_loop(count, b, l, [&](ir::Index k) {
            fill_from_stream(b.elem_select(lv, b.convert(k, i32, false, l), ty, l), it.element, et, src, b, l);
        });
        return;
    }
    if (const ir::Ref unbounded = without_bound(ty); unbounded != ty) {
        // The bound applies once the queue is filled (LRM 7.10.5).
        const ir::Place whole = make_arg_temp(unbounded, b, l);
        const ir::Place again = src.rest.lv(b, l);
        b.assign(again, rest, l);
        fill_growing(whole, unbounded, t, src, b, l);
        b.container_copy(lv, whole, l);
        return;
    }
    b.container_reset(lv, l);
    const StorageClass cls = storage_class(it.element);
    emit_count_loop(count, b, l, [&](ir::Index) {
        const ir::Place next =
          cls == StorageClass::Aggregate ? make_canonical_agg_temp(it.element, b, l) : make_arg_temp(it.element, b, l);
        emit_default_init(next, it.element, b, l);
        fill_from_stream(next, it.element, et, src, b, l);
        if (cls == StorageClass::Plane || cls == StorageClass::String) {
            b.queue_push(lv, b.load(next, l), /*front=*/false, ty, l);
        } else {
            b.queue_push(lv, next, /*front=*/false, ty, l);
        }
    });
}

// `lv = {>>{...}}` for a variable of any type but a packed one (LRM 11.4.14): what grows in it is
// sized to hold the stream, which is then widened with zeros on the right.
void Lowerer::store_stream(ir::Place                               lv,
                           ir::Ref                                 ty,
                           const slang::ast::Type&                 t,
                           const StreamingConcatenationExpression& sc,
                           hir::Builder&                           b,
                           ir::SourceLoc                           l,
                           WriteWhen                               when) {
    using T                 = hir::Inst::Tag;
    const ir::Ref     u64   = make_int_type(64, false);
    const StreamShape shape = stream_shape(t);
    const auto        k     = [&](uint64_t v) { return int_const(v, 64, b, l); };
    build_stream(sc, b, l);
    ir::Index rest = k(0);
    if (shape.grows) {
        const StreamGrowth growth = stream_growth(t);
        const auto         beyond = [&](ir::Index v, uint64_t limit) {
            return b.select(b.binary(T::UGt, v, k(limit), l), b.binary(T::Sub, v, k(limit), l), k(0), l);
        };
        const ir::Index over  = beyond(b.stream_length(l), shape.bits);
        const ir::Index inner = beyond(over, growth.extra);
        // An element of no bits holds no data.
        const uint64_t  unit  = std::max<uint64_t>(growth.unit, 1);
        const ir::Index units = b.binary(T::UDiv, b.binary(T::Add, inner, k(unit - 1), l), k(unit), l);
        const ir::Index whole = b.binary(T::Add, b.binary(T::Mul, units, k(unit), l), k(growth.extra), l);
        rest                  = b.select(b.binary(T::Eq, over, k(0), l), k(0), whole, l);
    } else {
        check_stream_width(sc, shape.bits, b, l);
    }
    StreamSource    src{ .cursor = make_temp_cell(u64, "stream_at"),
                         .rest   = make_temp_cell(u64, "stream_rest"),
                         .four   = is_four_state_stream(sc) };
    const ir::Place cursor = src.cursor.lv(b, l);
    b.assign(cursor, k(0), l);
    const ir::Place slot = src.rest.lv(b, l);
    b.assign(slot, rest, l);
    fill_from_stream(lv, ty, t, src, b, l, when);
    b.stream_end(l);
}

// Whether evaluating the bounds of `range` can read what `operand` names.
bool Lowerer::range_may_read(const Expression& range, const Expression& operand) {
    struct Reads : slang::ast::ASTVisitor<Reads, slang::ast::VisitFlags::AllGood> {
        std::vector<const Expression*> places;
        bool                           foreign = false; // calls code that is not in the design

        void handle(const slang::ast::NamedValueExpression& e) {
            places.push_back(&e);
        }
        void handle(const slang::ast::HierarchicalValueExpression& e) {
            places.push_back(&e);
        }
        void handle(const MemberAccessExpression& e) {
            places.push_back(&e);
            visitDefault(e);
        }
        void handle(const CallExpression& e) {
            foreign |= !e.isSystemCall() && called_subroutine(e).flags.has(MethodFlags::DPIImport);
            visitDefault(e);
        }
    } reads;
    if (range.kind == ExpressionKind::ElementSelect) {
        range.as<ElementSelectExpression>().selector().visit(reads);
    } else {
        range.as<RangeSelectExpression>().left().visit(reads);
        range.as<RangeSelectExpression>().right().visit(reads);
    }
    if (reads.foreign ||
        std::ranges::any_of(reads.places, [&](const Expression* e) { return may_share_storage(*e, operand); })) {
        return true;
    }
    static const MethodOverrides no_overrides;
    const CalleeReads  called = callee_reads(range, waited_props_ != nullptr ? waited_props_->overrides : no_overrides);
    const ValueSymbol* root   = lvalue_root(operand);
    if ((!called.values.empty() && root == nullptr) || !called.vif.empty() ||
        (!called.props.empty() && (root == nullptr || selects_property(operand)))) {
        return true;
    }
    // As in may_share_storage, a `ref` formal and a port's variable can be another's storage.
    return std::ranges::any_of(called.values, [&](const ValueSymbol* read) {
        const ValueSymbol& x = canonical_value_symbol(*read);
        const ValueSymbol& y = canonical_value_symbol(*root);
        return &x == &y || SpeculationScan::is_ref_formal(y) || x.getFirstPortBackref() != nullptr ||
               y.getFirstPortBackref() != nullptr;
    });
}

// Binds the operands of a streaming target, in stream order, all before any is written
// (bind_target).
std::vector<Lowerer::StreamItem> Lowerer::bind_stream_items(const StreamingConcatenationExpression& sc,
                                                            hir::Builder&                           b) {
    std::vector<StreamItem> items;
    for (const auto& stream : sc.streams()) {
        const Expression& e = unwrap_lvalue_elem(*stream.operand);
        assert(e.kind != ExpressionKind::Streaming && "slang rejects a stream in a target (LRM A.10, item 52)");
        // `{>>{a[i +: 2]}}` takes the elements that `{>>{a with [i +: 2]}}` does.
        const bool        slice = is_positional_array_slice(e);
        const Expression* range = slice ? &e : stream.withExpr;
        const Expression& whole = slice ? e.as<RangeSelectExpression>().value() : e;
        StreamItem        item{
            .target  = range != nullptr || is_unpacked_array(whole) ? bind_place(whole, b) : bind_target(whole, b),
            .type    = whole.type,
            .range   = range,
            .checked = !slice,
        };
        if (item.range != nullptr) {
            const slang::ast::Type& ct = whole.type->getCanonicalType();
            item.shape                 = stream_shape(*ct.getArrayElementType());
            item.const_count           = const_stream_range(*item.range);
            item.down                  = ct.hasFixedRange() && ct.getFixedRange().left > ct.getFixedRange().right;
            for (StreamItem& before : items) {
                before.read_early |= range_may_read(*item.range, *before.target.expr);
            }
        } else {
            item.shape = stream_shape(*whole.type);
        }
        items.push_back(std::move(item));
    }
    return items;
}

// Adds to `sum` the bits of the associative arrays in what the place holds. The elements of a
// queue or dynamic array are replaced, so theirs do not count.
void Lowerer::add_entry_bits(ir::Place               lv,
                             ir::Ref                 ty,
                             const slang::ast::Type& t,
                             const TempCell&         sum,
                             hir::Builder&           b,
                             ir::SourceLoc           l) {
    using T = hir::Inst::Tag;
    if (!stream_shape(t).entries) {
        return;
    }
    const slang::ast::Type& ct = t.getCanonicalType();
    const ir::Type          it = std::get<ir::Type>(module_.pool.get(ty));
    if (ct.isUnpackedStruct()) {
        const auto fields = module_.pool.struct_fields(it.fields_id);
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            const ir::Place member = b.member_select(lv, f->fieldIndex, ty, l);
            add_entry_bits(member, fields[f->fieldIndex].type, f->getType(), sum, b, l);
        }
        return;
    }
    const slang::ast::Type& et    = *ct.getArrayElementType();
    const auto              inner = [&](ir::Place elem) { add_entry_bits(elem, it.element, et, sum, b, l); };
    if (it.kind != ir::Type::Kind::Assoc) {
        if (it.kind == ir::Type::Kind::UnpackedArray) {
            emit_elem_loop(lv, ty, b, l, inner);
        }
        return;
    }
    const ir::Index entries = b.convert(b.container_size(lv, l), make_int_type(64, false), false, l);
    const ir::Index bits    = b.binary(T::Mul, entries, int_const(stream_shape(et).bits, 64, b, l), l);
    const ir::Index so_far  = b.load(sum.lv(b, l), l);
    const ir::Place slot    = sum.lv(b, l);
    b.assign(slot, b.binary(T::Add, so_far, bits, l), l);
    if (stream_shape(et).entries) {
        emit_entry_loop(lv, ty, b, l, inner);
    }
}

// Evaluates the range of `item`, and returns whether it is negative or unknown.
ir::Index Lowerer::lower_item_range(StreamItem& item, hir::Builder& b, ir::SourceLoc l) {
    const StreamRange range = lower_stream_range(*item.range, std::get<ir::Place>(item.target.storage), b);
    const ir::Ref     wide  = make_int_type(b.type_of(range.first).width, false);
    ir::Index         first = range.first;
    ir::Index         count = range.count;
    ir::Index         bad   = range.bad;
    if (!item.checked) {
        // A slice at an unknown position has no elements to write and still its size (LRM 7.4.5).
        const ir::Index nowhere = b.constant(module_.pool.put_int(wide, uint64_t{ 1 } << 48), l);
        first                   = b.select(range.bad, nowhere, first, l);
        count                   = int_const(*item.const_count, 64, b, l);
        bad                     = int_const(0, 1, b, l);
    }
    item.first         = make_temp_cell(wide, "stream_first");
    item.count         = make_temp_cell(make_int_type(64, false), "stream_count");
    const ir::Place at = item.first.lv(b, l);
    b.assign(at, first, l);
    const ir::Place size = item.count.lv(b, l);
    b.assign(size, count, l);
    return bad;
}

// Lays the operands from `from` on out in the stream, one after another. A range is evaluated
// after the operands before it that it can read have their new values (LRM 11.4.14.4); an
// illegal one, or one the stream is too short for, ends the walk.
void Lowerer::place_stream_items(std::span<StreamItem> items,
                                 size_t                from,
                                 const StreamLayout&   layout,
                                 StreamSource&         src,
                                 hir::Builder&         b,
                                 ir::SourceLoc         l) {
    using T = hir::Inst::Tag;
    for (size_t k = from; k < items.size(); ++k) {
        StreamItem&     item = items[k];
        const ir::Index need = b.load(layout.need.lv(b, l), l);
        ir::Index       bits;
        ir::Index       bad;
        if (item.range != nullptr) {
            bad                   = lower_item_range(item, b, l);
            const ir::Index count = b.load(item.count.lv(b, l), l);
            bits                  = b.binary(T::Mul, count, int_const(item.shape.bits, 64, b, l), l);
            if (item.shape.entries) {
                const TempCell  held = make_temp_cell(make_int_type(64, false), "stream_entries");
                const ir::Place slot = held.lv(b, l);
                b.assign(slot, int_const(0, 64, b, l), l);
                const ir::Place         array = std::get<ir::Place>(item.target.storage);
                const ir::Ref           ty    = lower_type(*item.type);
                const slang::ast::Type& et    = *item.type->getCanonicalType().getArrayElementType();
                emit_count_loop(count, b, l, [&](ir::Index offset) {
                    const ir::Index first = b.load(item.first.lv(b, l), l);
                    add_entry_bits(stream_range_elem(array, ty, first, offset, item.down, b, l),
                                   std::get<ir::Type>(module_.pool.get(ty)).element,
                                   et,
                                   held,
                                   b,
                                   l);
                });
                bits = b.binary(T::Add, bits, b.load(held.lv(b, l), l), l);
            }
        } else {
            bits = int_const(item.shape.bits, 64, b, l);
            if (item.entry_bits) {
                bits = b.binary(T::Add, bits, *item.entry_bits, l);
            }
        }
        const ir::Place total = layout.need.lv(b, l);
        const ir::Index sum   = b.binary(T::Add, need, bits, l);
        b.assign(total, sum, l);

        const auto try_item = [&] {
            if (!item.read_early) {
                return;
            }
            const ir::Index share  = b.load(layout.share.lv(b, l), l);
            const ir::Place cursor = src.cursor.lv(b, l);
            b.assign(cursor, k > layout.grower ? b.binary(T::Add, need, share, l) : need, l);
            const ir::Place rest = src.rest.lv(b, l);
            b.assign(rest, k == layout.grower ? share : int_const(0, 64, b, l), l);
            b.stream_trial_begin(l);
            store_stream_item(item, src, b, l, {});
            b.stream_trial_end(l);
        };
        if (item.range == nullptr) {
            try_item();
            continue;
        }
        const ir::Index fits  = b.binary(T::ULe, sum, b.stream_length(l), l);
        const ir::Index legal = b.select(bad, int_const(0, 1, b, l), int_const(1, 1, b, l), l);
        const ir::Place slot  = layout.legal.lv(b, l);
        b.assign(slot, legal, l);
        emit_when(b.binary(T::Band, legal, b.convert(fits, make_int_type(1, false), false, l), l), b, l, [&] {
            try_item();
            place_stream_items(items, k + 1, layout, src, b, l);
        });
        return;
    }
}

// Finds how many bits the operands take and what every range is, with place_stream_items. The
// operands a range can read are given their new values while it runs, wake nothing, and have
// their old ones back afterwards.
void Lowerer::try_stream_items(std::span<StreamItem> items,
                               const StreamLayout&   layout,
                               hir::Builder&         b,
                               ir::SourceLoc         l) {
    const auto copy = [&](ir::Place to, ir::Place from, ir::Ref ty) {
        switch (storage_class(ty)) {
            case StorageClass::Container:
                b.container_copy(to, from, l);
                return;
            case StorageClass::Aggregate:
                b.agg_copy(to, from, ty, l);
                return;
            default:
                b.assign(to, b.load(from, l), l);
                return;
        }
    };
    std::vector<std::pair<const AssignTarget*, ir::Place>> saved;
    for (const StreamItem& item : items) {
        if (!item.read_early) {
            continue;
        }
        const ir::Ref   ty = lower_type(*item.type);
        const ir::Place old =
          storage_class(ty) == StorageClass::Aggregate ? make_canonical_agg_temp(ty, b, l) : make_arg_temp(ty, b, l);
        if (const auto* place = std::get_if<ir::Place>(&item.target.storage)) {
            copy(old, *place, ty);
        } else {
            b.assign(old, read_target(item.target, b, l), l);
        }
        saved.emplace_back(&item.target, old);
    }
    const ir::Ref   u64  = make_int_type(64, false);
    const ir::Place need = layout.need.lv(b, l);
    b.assign(need, int_const(0, 64, b, l), l);
    const ir::Place legal = layout.legal.lv(b, l);
    b.assign(legal, int_const(1, 1, b, l), l);
    StreamSource src{ .cursor = make_temp_cell(u64, "stream_at"),
                      .rest   = make_temp_cell(u64, "stream_rest"),
                      .trial  = true,
                      .four   = layout.four };
    place_stream_items(items, 0, layout, src, b, l);
    if (saved.empty()) {
        return;
    }
    b.stream_trial_begin(l);
    for (const auto& [target, old] : saved) {
        if (const auto* place = std::get_if<ir::Place>(&target->storage)) {
            copy(*place, old, lower_type(*target->expr->type));
        } else {
            write_target(*target, b.load(old, l), b, l);
        }
    }
    b.stream_trial_end(l);
}

void Lowerer::store_stream_item(StreamItem& item, StreamSource& src, hir::Builder& b, ir::SourceLoc l, WriteWhen when) {
    if (item.range != nullptr) {
        store_stream_range(item, src, b, l, when);
    } else if (const auto* place = std::get_if<ir::Place>(&item.target.storage)) {
        fill_from_stream(*place, lower_type(*item.type), *item.type, src, b, l, when);
    } else {
        const ir::Ref ty = lower_type(*item.type);
        write_target(item.target, next_stream_bits(src, static_cast<uint32_t>(item.shape.bits), ty, b, l), b, l, when);
    }
}

// Writes the elements of an array that a range names (LRM 11.4.14.4). A queue or dynamic array
// grows where the range needs it. An element outside the array takes its bits, which are dropped.
void Lowerer::store_stream_range(StreamItem&   item,
                                 StreamSource& src,
                                 hir::Builder& b,
                                 ir::SourceLoc l,
                                 WriteWhen     when) {
    using T                            = hir::Inst::Tag;
    const ir::Place         lv         = std::get<ir::Place>(item.target.storage);
    const ir::Ref           ty         = lower_type(*item.type);
    const ir::Type          it         = std::get<ir::Type>(module_.pool.get(ty));
    const slang::ast::Type& ct         = item.type->getCanonicalType();
    const slang::ast::Type& et         = *ct.getArrayElementType();
    const ir::Ref           wide       = item.first.type;
    const auto              wide_const = [&](int64_t v) {
        return b.constant(module_.pool.put_int(wide, static_cast<uint64_t>(v)), l);
    };
    const auto      first = [&] { return b.load(item.first.lv(b, l), l); };
    const ir::Index count = b.load(item.count.lv(b, l), l);
    const ir::Index some  = b.binary(T::Ne, count, int_const(0, 64, b, l), l);
    // The last index: put_int takes 64 bits, and a sum with it wraps at `wide` as with any other.
    const ir::Index span = b.binary(T::Sub, b.convert(count, wide, false, l), wide_const(1), l);

    if (item.checked && !ct.hasFixedRange()) { // a slice leaves the size alone
        const ir::Ref   i32  = make_int_type(32, false);
        const ir::Index size = b.convert(b.container_size(lv, l), wide, false, l);
        const ir::Index end  = b.binary(T::Add, b.binary(T::Add, first(), span, l), wide_const(1), l);
        emit_when(b.binary(T::Band, some, b.binary(T::SLt, size, end, l), l), b, l, [&] {
            if (it.kind == ir::Type::Kind::DynArray) {
                b.dyn_array_new(lv, b.convert(end, i32, false, l), lv, ty, l);
                return;
            }
            const ir::Index more  = b.convert(b.binary(T::Sub, end, size, l), make_int_type(64, false), false, l);
            const bool      agg   = storage_class(it.element) == StorageClass::Aggregate;
            const ir::Place fresh = agg ? make_canonical_agg_temp(it.element, b, l) : make_arg_temp(it.element, b, l);
            emit_default_init(fresh, it.element, b, l);
            const bool by_value =
              storage_class(it.element) == StorageClass::Plane || storage_class(it.element) == StorageClass::String;
            emit_count_loop(more, b, l, [&](ir::Index) {
                if (by_value) {
                    b.queue_push(lv, b.load(fresh, l), /*front=*/false, ty, l);
                } else {
                    b.queue_push(lv, fresh, /*front=*/false, ty, l);
                }
            });
        });
    }
    if (item.checked && !src.trial) {
        const ir::Index a    = first();
        const ir::Index z    = b.binary(item.down ? T::Sub : T::Add, a, span, l);
        const ir::Index low  = item.down ? z : a;
        const ir::Index high = item.down ? a : z;
        ir::Index       out = b.binary(T::SLt, low, wide_const(ct.hasFixedRange() ? ct.getFixedRange().lower() : 0), l);
        if (ct.hasFixedRange()) {
            out = b.binary(T::Bor, out, b.binary(T::SLt, wide_const(ct.getFixedRange().upper()), high, l), l);
        }
        emit_when(
          b.binary(T::Band, some, out, l),
          b,
          l,
          [&] {
              emit_report(b,
                          static_cast<uint32_t>(ir::Severity::Error),
                          banner_at(item.range->sourceRange.start()),
                          "the range of a streaming `with` is partly outside the array, and only the elements "
                          "inside it are assigned (LRM 11.4.14.4)",
                          {},
                          l,
                          /*defer=*/0,
                          ir::FaultKind::Index);
          },
          /*unlikely=*/true);
    }
    const auto elem = [&](ir::Index k) { return stream_range_elem(lv, ty, first(), k, item.down, b, l); };
    const auto fill = [&](ir::Index k) { fill_from_stream(elem(k), it.element, et, src, b, l, when); };
    if (src.in_buffer() && et.isIntegral() && when.at == hir::When::Now && when.timing == nullptr) {
        if (it.kind != ir::Type::Kind::UnpackedArray) {
            // A queue or dynamic array takes its bits where its elements are.
            emit_when(some, b, l, [&] {
                const ir::Index at     = b.load(src.cursor.lv(b, l), l);
                const ir::Index width  = int_const(module_.pool.layout(it.element).width, 64, b, l);
                const ir::Place cursor = src.cursor.lv(b, l);
                b.stream_fill_run(lv, at, first(), count, !src.four, l);
                b.assign(cursor, b.binary(T::Add, at, b.binary(T::Mul, count, width, l), l), l);
            });
            return;
        }
        // The elements of a fixed-size array are read into a temporary and assigned one by one,
        // each with the checks and wake-ups of a write.
        const ir::Ref   i32    = make_int_type(32, false);
        const ir::Ref   aty    = dyn_array_type(it.element, it.elem_signed);
        const ir::Place filled = make_arg_temp(aty, b, l);
        b.dyn_array_new(filled, b.convert(count, i32, false, l), std::nullopt, aty, l);
        fill_elements(filled, count, it.element, src, b, l);
        emit_count_loop(count, b, l, [&](ir::Index k) {
            const ir::Place from = b.elem_select(filled, b.convert(k, i32, false, l), aty, l);
            assign_place(elem(k), b.load(from, l), b, l, when);
        });
        return;
    }
    if (src.in_buffer()) {
        emit_count_loop(count, b, l, fill);
        return;
    }
    for (uint64_t k = 0; k < *item.const_count; ++k) {
        fill(int_const(k, 64, b, l));
    }
}

// `{>>{...}} = rhs` / `{<<S{...}} = rhs`.
void Lowerer::store_stream_target(const StreamingConcatenationExpression& sc,
                                  const Expression&                       rhs_expr,
                                  hir::Builder&                           b,
                                  ir::SourceLoc                           l,
                                  WriteWhen                               when) {
    using T = hir::Inst::Tag;
    // A cast of a stream is a source of the size of its type.
    const auto* nested =
      rhs_expr.kind == ExpressionKind::Streaming ? &rhs_expr.as<StreamingConcatenationExpression>() : nullptr;
    const StreamShape given = nested != nullptr ? stream_shape(*nested) : stream_shape(*rhs_expr.type);
    const StreamShape taken = stream_shape(sc);
    const auto        slice = static_cast<uint32_t>(sc.getSliceSize());

    // What the first operand that grows can take of what the others leave (LRM 11.4.14.4).
    std::optional<StreamGrowth> growth;
    for (const auto& stream : sc.streams()) {
        const slang::ast::Type& t = *stream.operand->type;
        if (!growth && !t.isVoid()) {
            const slang::ast::Type& part = stream.withExpr != nullptr ? *t.getCanonicalType().getArrayElementType() : t;
            if (stream_shape(part).grows) {
                growth = stream_growth(part);
            }
        }
    }
    if (given.fixed() && given.bits < taken.bits) {
        illegal(E(111), std::string(kStreamTooShort));
    }
    if (given.fixed() && growth && !taken.entries && !taken.counted) {
        const uint64_t rest = given.bits - taken.bits;
        if (rest != 0 && (rest < growth->extra || growth->unit == 0 || (rest - growth->extra) % growth->unit != 0)) {
            illegal(E(111), std::string(kStreamUneven));
        }
    }
    const auto reads_early = [](const StreamItem& item) { return item.read_early; };
    const bool four        = nested != nullptr ? is_four_state_stream(*nested) : rhs_expr.type->isFourState();

    if (given.fixed() && taken.fixed() && inline_stream(given.bits, given.terms + taken.terms) && taken.bits != 0 &&
        (slice == 0 || taken.bits % slice == 0)) {
        // Every size is known and the source is one value: shift each target out of it.
        const auto src_w = static_cast<uint32_t>(given.bits);
        const auto tgt_w = static_cast<uint32_t>(taken.bits);
        ir::Index  rhs;
        if (nested != nullptr) {
            rhs = lower_streaming_concat(*nested, make_int_type(src_w, four), b, l);
        } else {
            const StreamPart part = stream_source_part(rhs_expr, b);
            rhs                   = part.place ? serialize_place(*part.place, *part.type, b, l) : part.value;
        }
        std::vector<StreamItem> items = bind_stream_items(sc, b);
        if (std::ranges::none_of(items, reads_early)) {
            // Take the leftmost tgt_w bits (LRM 11.4.14.3).
            ir::Index bits = src_w == tgt_w ? rhs : b.binary(T::Srl, rhs, int_const(src_w - tgt_w, 32, b, l), l);
            bits           = b.convert(bits, make_int_type(tgt_w, four), false, l);
            if (slice > 0) {
                bits = b.stream_reverse(bits, slice, l);
            }
            for (StreamItem& item : items) {
                if (item.range != nullptr) {
                    lower_item_range(item, b, l);
                }
            }
            StreamSource src{ .value = bits, .pos = tgt_w };
            for (StreamItem& item : items) {
                store_stream_item(item, src, b, l, when);
            }
            return;
        }
        b.stream_begin(l);
        b.stream_put(rhs, l);
        store_stream_items(items, sc, given, growth, four, b, l, when);
        return;
    }

    // The source is evaluated, then the targets are bound, then the source is put into a
    // buffer, all before any target is written.
    std::vector<StreamPart> parts;
    uint32_t                inner_slice = 0;
    if (nested != nullptr) {
        parts       = stream_parts(*nested, b, l);
        inner_slice = static_cast<uint32_t>(nested->getSliceSize());
    } else {
        parts.push_back(stream_source_part(rhs_expr, b));
    }
    std::vector<StreamItem> items = bind_stream_items(sc, b);
    b.stream_begin(l);
    put_stream_parts(parts, inner_slice, b, l);
    store_stream_items(items, sc, given, growth, four, b, l, when);
}

// Distributes the stream on top of the buffers over the operands, and pops it.
//
// Every size is found first (try_stream_items), and an error in one leaves all the operands
// alone. With `<<` and no operand that grows, the stream is a prefix of the source whose length
// can depend on a count in it: the longest prefix that the operands fill exactly is taken. The
// size of an operand that grows before such a count is found in the same way
// (docs/LRM_NOTES.md).
void Lowerer::store_stream_items(std::vector<StreamItem>&                items,
                                 const StreamingConcatenationExpression& sc,
                                 const StreamShape&                      given,
                                 const std::optional<StreamGrowth>&      growth,
                                 bool                                    four,
                                 hir::Builder&                           b,
                                 ir::SourceLoc                           l,
                                 WriteWhen                               when) {
    using T               = hir::Inst::Tag;
    const ir::Ref   u64   = make_int_type(64, false);
    const ir::Ref   bit1  = make_int_type(1, false);
    const auto      k     = [&](uint64_t v) { return int_const(v, 64, b, l); };
    const auto      slice = static_cast<uint32_t>(sc.getSliceSize());
    const ir::Index len   = b.stream_length(l);
    const auto      set   = [&](const TempCell& cell, ir::Index v) {
        const ir::Place slot = cell.lv(b, l);
        b.assign(slot, v, l);
    };
    const auto get = [&](const TempCell& cell) { return b.load(cell.lv(b, l), l); };

    StreamLayout layout{ .need   = make_temp_cell(u64, "stream_need"),
                         .share  = make_temp_cell(u64, "stream_share"),
                         .legal  = make_temp_cell(bit1, "stream_legal"),
                         .grower = items.size(),
                         .four   = four };
    // The bits that do not depend on a range.
    ir::Index known        = k(0);
    uint64_t  step         = 0;
    bool      ranges       = false;
    bool      early_before = false; // a range reads an operand before the one that grows
    bool      early_after  = false; // or that one, or a later one
    for (size_t n = 0; n < items.size(); ++n) {
        StreamItem& item = items[n];
        if (layout.grower == items.size() && item.shape.grows) {
            layout.grower = n;
        }
        if (item.read_early) {
            (n < layout.grower ? early_before : early_after) = true;
        }
        if (item.range != nullptr) {
            ranges = true;
            step   = std::gcd(step, item.shape.bits);
            continue;
        }
        ir::Index bits = k(item.shape.bits);
        if (item.shape.entries) {
            const TempCell sum = make_temp_cell(u64, "stream_entries");
            set(sum, k(0));
            add_entry_bits(std::get<ir::Place>(item.target.storage), lower_type(*item.type), *item.type, sum, b, l);
            item.entry_bits = get(sum);
            bits            = b.binary(T::Add, bits, *item.entry_bits, l);
        }
        known = b.binary(T::Add, known, bits, l);
    }
    const bool grows = layout.grower != items.size();
    set(layout.share, k(0));
    set(layout.need, known);

    // Whether the last operand's end depends on a guess: at the length of a reversed stream, or at
    // the size of what grows.
    const bool guess_length = slice > 0 && !grows && early_before;
    const bool guess_share  = grows && early_after;
    if (guess_length || guess_share) {
        const auto     fails = [&](ir::Index bad) { fail_stream_if(bad, kStreamTooShort, sc.sourceRange, b, l); };
        const TempCell guess = make_temp_cell(u64, "stream_guess");
        const TempCell more  = make_temp_cell(bit1, "stream_more");
        const TempCell found = make_temp_cell(bit1, "stream_found");
        fails(b.binary(T::ULt, len, known, l));
        const StreamGrowth size = guess_share ? *growth : StreamGrowth{ .extra = 0, .unit = step };
        const uint64_t     unit = std::max<uint64_t>(size.unit, 1);
        const ir::Index    room = b.binary(T::Sub, len, known, l);
        // The largest guess, and whether a guess `g` of more than none has a next smaller one.
        const auto down = [&](ir::Index g) { return b.binary(T::Mul, b.binary(T::UDiv, g, k(unit), l), k(unit), l); };
        const ir::Index over = b.binary(T::ULe, k(size.extra), room, l);
        set(
          guess,
          b.select(over, b.binary(T::Add, down(b.binary(T::Sub, room, k(size.extra), l)), k(size.extra), l), k(0), l));
        set(found, int_const(0, 1, b, l));
        set(more, int_const(1, 1, b, l));

        b.open_region();
        const ir::Index      pred = get(more);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        if (guess_share) {
            if (slice > 0) {
                b.stream_view(len, slice, l);
            }
            set(layout.share, get(guess));
        } else {
            b.stream_view(b.binary(T::Add, known, get(guess), l), slice, l);
        }
        try_stream_items(items, layout, b, l);
        const ir::Index end    = guess_share ? b.binary(T::Add, get(layout.need), get(guess), l) : get(layout.need);
        const ir::Index target = guess_share ? len : b.binary(T::Add, known, get(guess), l);
        const ir::Index exact  = b.convert(b.binary(T::Eq, end, target, l), bit1, false, l);
        set(found, b.binary(T::Band, exact, get(layout.legal), l));
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::Index was  = get(guess);
        const ir::Index none = b.binary(T::Eq, was, k(0), l);
        const ir::Index less = b.binary(T::ULe, k(size.extra + unit), was, l);
        const ir::Index stop = b.binary(T::Bor, get(found), b.convert(none, bit1, false, l), l);
        set(more, b.select(stop, int_const(0, 1, b, l), int_const(1, 1, b, l), l));
        set(guess,
            b.select(
              b.convert(stop, bit1, false, l), was, b.select(less, b.binary(T::Sub, was, k(unit), l), k(0), l), l));
        const ir::ExtraSlice next = b.close_region();
        b.loop(cond, pred, body, next, /*bottom_test=*/false, l);

        fail_stream_if(b.binary(T::Eq, get(found), int_const(0, 1, b, l), l),
                       "no number of bits of the streaming assignment source is what the `with` ranges in its "
                       "target ask for (LRM 11.4.14.3, 11.4.14.4)",
                       sc.sourceRange,
                       b,
                       l);
    } else {
        if (ranges) {
            if (slice > 0 && grows && early_before) {
                b.stream_view(len, slice, l);
            }
            try_stream_items(items, layout, b, l);
        }
        const ir::Index need = get(layout.need);
        if (!given.fixed() || ranges ||
            std::ranges::any_of(items, [](const StreamItem& i) { return i.shape.entries; })) {
            fail_stream_if(b.binary(T::ULt, len, need, l), kStreamTooShort, sc.sourceRange, b, l);
        }
        if (ranges) {
            fail_stream_if(b.binary(T::Eq, get(layout.legal), int_const(0, 1, b, l), l),
                           "the range of a streaming `with` is negative or unknown (LRM 11.4.14.4)",
                           sc.sourceRange,
                           b,
                           l);
        }
        if (grows) {
            const ir::Index rest  = b.binary(T::Sub, len, need, l);
            const ir::Index extra = b.binary(T::Sub, rest, k(growth->extra), l);
            const ir::Index part  = growth->unit == 0 ? k(1) : b.binary(T::UMod, extra, k(growth->unit), l);
            const ir::Index bad =
              b.binary(T::Bor, b.binary(T::ULt, rest, k(growth->extra), l), b.binary(T::Ne, part, k(0), l), l);
            fail_stream_if(
              b.binary(T::Band, b.binary(T::Ne, rest, k(0), l), bad, l), kStreamUneven, sc.sourceRange, b, l);
            set(layout.share, rest);
        }
    }
    if (slice > 0) {
        // Without an operand that grows, the leftmost bits are the stream (LRM 11.4.14.3).
        b.stream_view(grows ? len : get(layout.need), slice, l);
        b.stream_settle(l);
    }
    StreamSource src{ .cursor = make_temp_cell(u64, "stream_at"),
                      .rest   = make_temp_cell(u64, "stream_rest"),
                      .four   = four };
    set(src.cursor, k(0));
    set(src.rest, get(layout.share));
    for (StreamItem& item : items) {
        store_stream_item(item, src, b, l, when);
    }
    b.stream_end(l);
}

} // namespace clotho::lower
