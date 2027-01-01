// Taking a stream apart: a stream assigned to one variable (LRM 11.4.14), and a streaming
// concatenation as the target of an assignment (11.4.14.3, 11.4.14.4).

#include "lower/Lowerer.h"

#include <slang/ast/Bitstream.h>

namespace clotho::lower {

static constexpr std::string_view kStreamTooShort =
  "streaming assignment source is narrower than its target (LRM 11.4.14.3)";
static constexpr std::string_view kStreamUneven =
  "the bits left for a dynamically sized streaming target do not fill whole elements (LRM 11.4.14.4)";
static constexpr std::string_view kStreamConstant =
  "an unpack reaches an object with a constant property, which it cannot assign (LRM 8.19, 11.4.14.3)";
static constexpr std::string_view kStreamLeftover =
  "the source of a `<<` streaming assignment has more bits than its target takes, and a `with` range in the target "
  "reads its size from the same stream; assign exactly the bits to unpack (LRM 11.4.14.4)";
static constexpr std::string_view kStreamStarved =
  "this streaming `with` range needs bits, and an operand before it has taken all that were left: its size may depend "
  "on that operand or on one after it, so no bits are set aside for it. Give that operand a size with a `with` of its "
  "own "
  "(LRM 11.4.14.4)";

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
    if (partly_filled(ct)) {
        return { .unit = 1, .partly = true };
    }
    if (!shape.grows) {
        return { .unit = shape.bits };
    }
    const StreamGrowth inner = stream_growth(elem);
    return { .extra = shape.bits + inner.extra, .unit = inner.unit, .partly = inner.partly };
}

// The next `width` bits, as a value of type `ty`.
ir::Index Lowerer::next_stream_bits(StreamSource& src, uint32_t width, ir::Ref ty, hir::Builder& b, ir::SourceLoc l) {
    using T = hir::Inst::Tag;
    if (auto* bits = std::get_if<StreamValue>(&src.from)) {
        bits->pos -= width;
        const ir::Index v =
          bits->pos == 0 ? bits->value : b.binary(T::Srl, bits->value, int_const(bits->pos, 32, b, l), l);
        return b.convert(v, ty, false, l);
    }
    const bool      four = src.four && module_.pool.layout(ty).domain == ir::Domain::Four;
    const ir::Index at   = take_stream_elements(src.cursor(), int_const(1, 64, b, l), width, b, l);
    return b.convert(b.stream_get(at, make_int_type(width, four), l), ty, false, l);
}

ir::Index Lowerer::take_stream_elements(const StreamCursor& cursor,
                                        ir::Index           count,
                                        uint64_t            width,
                                        hir::Builder&       b,
                                        ir::SourceLoc       l) {
    using T              = hir::Inst::Tag;
    const ir::Index at   = b.load(cursor.at.lv(b, l), l);
    const ir::Index bits = b.binary(T::Mul, count, int_const(width, 64, b, l), l);
    const ir::Place slot = cursor.at.lv(b, l);
    b.write(slot, b.binary(T::Add, at, bits, l), l);
    return at;
}

void Lowerer::push_stream_element(ir::Place     queue,
                                  ir::Ref       ty,
                                  ir::Place     element,
                                  ir::Ref       element_ty,
                                  hir::Builder& b,
                                  ir::SourceLoc l) {
    const StorageClass cls = storage_class(element_ty);
    if (cls == StorageClass::Plane || cls == StorageClass::String) {
        b.queue_push(queue, b.load(element, l), /*front=*/false, ty, l);
    } else {
        b.queue_push(queue, element, /*front=*/false, ty, l);
    }
}

Lowerer::StreamCursor Lowerer::make_stream_cursor() {
    const ir::Ref u64 = make_int_type(64, false);
    return { .at = make_temp_cell(u64, "stream_at"), .rest = make_temp_cell(u64, "stream_rest") };
}

// Overwrites the `count` elements of `array`, a temporary of packed elements, from the buffer.
void Lowerer::fill_elements(ir::Place     array,
                            ir::Index     count,
                            ir::Ref       element,
                            StreamSource& src,
                            hir::Builder& b,
                            ir::SourceLoc l) {
    const ir::Index at = take_stream_elements(src.cursor(), count, module_.pool.layout(element).width, b, l);
    b.stream_fill(array, at, !src.four, l);
}

// Fills the variable `lv` of IR type `ty`, the reverse of put_stream_place.
void Lowerer::fill_from_stream(ir::Place               lv,
                               ir::Ref                 ty,
                               const slang::ast::Type& t,
                               StreamSource&           src,
                               hir::Builder&           b,
                               ir::SourceLoc           l,
                               WriteWhen               when) {
    const slang::ast::Type& ct    = t.getCanonicalType();
    const ir::Type          it    = std::get<ir::Type>(module_.pool.get(ty));
    const StreamShape       shape = stream_shape(t);
    assert((when.at == ir::WriteWhen::Now || !shape.objects) && "refused by unpack_buffer");
    if (ct.isClass()) {
        const std::array<ir::Place, 2> refs{ src.cursor().at.lv(b, l), src.cursor().rest.lv(b, l) };
        emit_object_op(ObjectStreams::Op::Fill, lv, ct.as<slang::ast::ClassType>(), refs, src.objects, b, l);
        return;
    }
    if (!shape.written && !shape.objects) {
        report_unstreamed(ObjectStreams::Op::Fill, t, b, l);
        return;
    }
    if (ct.isUnpackedArray() && !ct.hasFixedRange() && !shape.grows && !ct.isAssociativeArray()) {
        // The elements there are (stream_shape).
        emit_elem_loop(lv, ty, b, l, [&](ir::Place elem) {
            fill_from_stream(elem, it.element, *ct.getArrayElementType(), src, b, l, when);
        });
        return;
    }
    const StorageClass cls = storage_class(ty);
    if (when.at != ir::WriteWhen::Now && (cls == StorageClass::String || cls == StorageClass::Container)) {
        // A string or a container is one update (LRM 10.4.2): the stream fills a temporary now,
        // and the copy of that is what is deferred.
        // slang rejects an associative array here: its entries are elements of a dynamically
        // sized array (LRM 6.21), and a stream fills only those there are.
        assert(it.kind != ir::Type::Kind::Assoc);
        const ir::Place temp = make_arg_temp(ty, b, l);
        fill_from_stream(temp, ty, t, src, b, l);
        if (cls == StorageClass::String) {
            assign_place(lv, b.load(temp, l), b, l, when);
        } else {
            copy_container(lv, temp, b, l, when, /*last_use=*/true);
        }
        return;
    }
    if (is_streamed_union(ct)) {
        const ir::Ref member = lower_type(first_union_member(ct));
        assign_place(union_stream_bits(lv, ct, b, l),
                     next_stream_bits(src, module_.pool.layout(member).width, member, b, l),
                     b,
                     l,
                     when);
    } else if (ct.isString() || it.kind == ir::Type::Kind::Queue || it.kind == ir::Type::Kind::DynArray) {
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
    if (partly_filled(t)) {
        fill_partly(lv, ty, t, src, b, l);
        return;
    }
    const ir::Index rest  = b.load(src.cursor().rest.lv(b, l), l);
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
    const ir::Place slot = src.cursor().rest.lv(b, l);
    b.write(slot, left, l);

    if (text) {
        const ir::Index empty = b.constant(string_value_ref(""), l);
        b.write(lv, empty, l);
        b.stream_fill_string(lv, take_stream_elements(src.cursor(), count, 8, b, l), count, l);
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
        b.write(lv, ir::WriteFrom::move(filled), l);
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
        const ir::Place again = src.cursor().rest.lv(b, l);
        b.write(again, rest, l);
        fill_growing(whole, unbounded, t, src, b, l);
        b.write(lv, ir::WriteFrom::copy(whole), l);
        return;
    }
    b.container_reset(lv, l);
    const bool agg = storage_class(it.element) == StorageClass::Aggregate;
    emit_count_loop(count, b, l, [&](ir::Index) {
        const ir::Place next = agg ? make_canonical_agg_temp(it.element, b, l) : make_arg_temp(it.element, b, l);
        emit_default_init(next, it.element, b, l);
        fill_from_stream(next, it.element, et, src, b, l);
        push_stream_element(lv, ty, next, it.element, b, l);
    });
}

// Whether `t` is an array that a stream resizes, whose elements hold something that the stream does not give them: a
// handle, or what cannot be streamed. The elements there are keep it, and new ones have the default. The members of
// an object take bits too, so the elements can differ in size.
bool Lowerer::partly_filled(const slang::ast::Type& t) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (!ct.isUnpackedArray() || ct.hasFixedRange() || ct.isAssociativeArray()) {
        return false;
    }
    const StreamShape elem = stream_shape(*ct.getArrayElementType());
    return elem.written && (elem.objects || elem.skipped);
}

// Goes over the elements that `lv`, a partly_filled array, has after it takes `left` bits. Calls `use` with a temporary
// that holds each element as it is before, how many bits are left for the elements after it, whether this one cannot
// take its bits, and whether an object in it has a constant. `use` sets `left` for the next one, and the walk ends at
// 0.
template<typename Use>
void Lowerer::walk_partly(ir::Place               lv,
                          ir::Ref                 ty,
                          const slang::ast::Type& t,
                          const TempCell&         left,
                          ObjectWalk              objects,
                          hir::Builder&           b,
                          ir::SourceLoc           l,
                          const Use&              use) {
    using T                         = hir::Inst::Tag;
    const slang::ast::Type& et      = *t.getCanonicalType().getArrayElementType();
    const StreamShape       elem    = stream_shape(et);
    const ir::Ref           element = std::get<ir::Type>(module_.pool.get(ty)).element;
    const ir::Ref           u64     = make_int_type(64, false);
    const ir::Index         zero    = int_const(0, 64, b, l);
    const TempCell          at      = make_temp_cell(u64, "stream_elem");
    at.set(zero, b, l);

    b.open_region();
    const ir::Index      more = b.binary(T::Ne, left.get(b, l), int_const(0, 64, b, l), l);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    const ir::Place next = make_arg_temp(element, b, l);
    emit_default_init(next, element, b, l);
    const ir::Index old = b.convert(b.container_size(lv, l), u64, false, l);
    emit_when(b.binary(T::ULt, at.get(b, l), old, l), b, l, [&] {
        const ir::Index index = b.convert(at.get(b, l), make_int_type(32, false), false, l);
        emit_place_copy(next, b.elem_select(lv, index, ty, l), element, b, l);
    });
    const SizeCells one = make_size_cells(objects);
    clear_size(one, elem.bits, b, l);
    measure_stream_place(next, element, et, one, b, l);
    const ir::Index bits = one.need.get(b, l);
    const ir::Index rest = b.binary(T::Sub, left.get(b, l), bits, l);
    ir::Index       bad  = b.binary(T::ULt, left.get(b, l), bits, l);
    if (elem.grows) {
        const StreamGrowth inner = stream_growth(et);
        const ir::Index    other =
          stream_misfit(rest, int_const(inner.extra, 64, b, l), int_const(inner.unit, 64, b, l), b, l);
        bad = b.binary(T::Bor, bad, other, l);
    } else {
        // Every new element takes the same, so one that takes nothing means that none can.
        const ir::Index fresh = b.binary(T::UGe, at.get(b, l), old, l);
        const ir::Index none  = b.binary(T::Eq, bits, int_const(0, 64, b, l), l);
        bad                   = b.binary(T::Bor, bad, b.binary(T::Band, fresh, none, l), l);
    }
    use(next, rest, bad, one.constant.get(b, l));
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    at.set(b.binary(T::Add, at.get(b, l), int_const(1, 64, b, l), l), b, l);
    const ir::ExtraSlice step = b.close_region();
    b.loop(cond, more, body, step, /*bottom_test=*/false, l);
}

// Sets `size.misfit` if `lv`, a partly_filled array, cannot take the `size.left` bits, and `size.constant` if it would
// write a constant to do so.
void Lowerer::check_partly(ir::Place               lv,
                           ir::Ref                 ty,
                           const slang::ast::Type& t,
                           const SizeCells&        size,
                           hir::Builder&           b,
                           ir::SourceLoc           l) {
    using T                         = hir::Inst::Tag;
    const slang::ast::Type& et      = *t.getCanonicalType().getArrayElementType();
    const bool              grows   = stream_shape(et).grows;
    const ir::Ref           element = std::get<ir::Type>(module_.pool.get(ty)).element;
    const TempCell          left    = make_temp_cell(make_int_type(64, false), "stream_left");
    left.set(size.left.get(b, l), b, l);
    walk_partly(
      lv, ty, t, left, size.objects, b, l, [&](ir::Place next, ir::Index rest, ir::Index bad, ir::Index constant) {
          const ir::Index zero = int_const(0, 64, b, l);
          emit_when(constant, b, l, [&] { size.constant.set(int_const(1, 1, b, l), b, l); });
          left.set(grows ? zero : b.select(bad, zero, rest, l), b, l); // an element that grows takes everything
          emit_when(bad, b, l, [&] { size.misfit.set(int_const(1, 1, b, l), b, l); });
          if (grows && stream_growth(et).partly) {
              const ir::Index fits = b.binary(T::Eq, bad, int_const(0, 1, b, l), l);
              emit_when(b.binary(T::Band, fits, b.binary(T::Ne, rest, zero, l), l), b, l, [&] {
                  SizeCells inside = make_size_cells(size.objects);
                  clear_size(inside, 0, b, l);
                  inside.left.set(rest, b, l);
                  inside.misfit   = size.misfit;
                  inside.constant = size.constant;
                  measure_stream_place(next, element, et, inside, b, l);
              });
          }
      });
}

// fill_growing for a partly_filled array.
void Lowerer::fill_partly(ir::Place               lv,
                          ir::Ref                 ty,
                          const slang::ast::Type& t,
                          StreamSource&           src,
                          hir::Builder&           b,
                          ir::SourceLoc           l) {
    const slang::ast::Type& et    = *t.getCanonicalType().getArrayElementType();
    const bool              grows = stream_shape(et).grows;
    ir::Type                it    = std::get<ir::Type>(module_.pool.get(ty));
    if (it.kind == ir::Type::Kind::DynArray) {
        it.kind = ir::Type::Kind::Queue;
    }
    const ir::Ref   queue = without_bound(module_.pool.put(ir::Item{ it }));
    const ir::Place whole = make_arg_temp(queue, b, l);
    const TempCell  left  = make_temp_cell(make_int_type(64, false), "stream_left");
    b.container_reset(whole, l);
    left.set(src.cursor().rest.get(b, l), b, l);
    src.cursor().rest.set(int_const(0, 64, b, l), b, l);
    walk_partly(lv, ty, t, left, src.objects, b, l, [&](ir::Place next, ir::Index rest, ir::Index bad, ir::Index) {
        // An unpack has checked this (check_partly), and an assignment of a stream to a variable has not.
        fail_stream_if(bad, kStreamUneven, cur_range_, b, l);
        if (grows) {
            src.cursor().rest.set(rest, b, l); // one element takes everything
            left.set(int_const(0, 64, b, l), b, l);
        } else {
            left.set(rest, b, l);
        }
        fill_from_stream(next, it.element, et, src, b, l);
        push_stream_element(whole, queue, next, it.element, b, l);
    });
    b.write(lv, ir::WriteFrom::move(whole), l);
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
    const StreamShape shape = stream_shape(t);
    const auto        k     = [&](uint64_t v) { return int_const(v, 64, b, l); };
    if (const StreamShape given = stream_shape(sc);
        given.fixed() && shape.fixed() && inline_stream(shape.bits, given.terms + shape.terms, given.splits_bytes)) {
        const ir::Ref bits = make_int_type(static_cast<uint32_t>(shape.bits), is_four_state_stream(sc));
        fill_from_value(lv, ty, t, lower_streaming_concat(sc, bits, b, l), b, l, when);
        return;
    }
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
    fill_from_top(lv, ty, t, rest, is_four_state_stream(sc), b, l, when);
}

// Fills `lv`, of a type of the fixed size of `bits`.
void Lowerer::fill_from_value(ir::Place               lv,
                              ir::Ref                 ty,
                              const slang::ast::Type& t,
                              ir::Index               bits,
                              hir::Builder&           b,
                              ir::SourceLoc           l,
                              WriteWhen               when) {
    StreamSource src{ .from = StreamValue{ .value = bits, .pos = b.type_of(bits).width } };
    fill_from_stream(lv, ty, t, src, b, l, when);
}

// Fills `lv` from the stream on top, `rest` bits of it going to what grows, and pops it. `four` is
// that of StreamSource.
void Lowerer::fill_from_top(ir::Place               lv,
                            ir::Ref                 ty,
                            const slang::ast::Type& t,
                            ir::Index               rest,
                            bool                    four,
                            hir::Builder&           b,
                            ir::SourceLoc           l,
                            WriteWhen               when) {
    StreamSource src{ .from = make_stream_cursor(), .four = four };
    src.cursor().at.set(int_const(0, 64, b, l), b, l);
    src.cursor().rest.set(rest, b, l);
    fill_from_stream(lv, ty, t, src, b, l, when);
    b.stream_end(l);
}

ir::Index Lowerer::stream_misfit(ir::Index rest, ir::Index extra, ir::Index unit, hir::Builder& b, ir::SourceLoc l) {
    using T                 = hir::Inst::Tag;
    const auto      k       = [&](uint64_t v) { return int_const(v, 64, b, l); };
    const ir::Index bitless = b.binary(T::Eq, unit, k(0), l);
    const ir::Index whole   = b.select(bitless, k(1), unit, l);
    const ir::Index part    = b.binary(T::UMod, b.binary(T::Sub, rest, extra, l), whole, l);
    const ir::Index uneven  = b.binary(T::Bor, bitless, b.binary(T::Ne, part, k(0), l), l);
    const ir::Index few     = b.binary(T::ULt, rest, extra, l);
    return b.binary(T::Band, b.binary(T::Ne, rest, k(0), l), b.binary(T::Bor, few, uneven, l), l);
}

// Leaves the bits of the operand of `cv` on top of the buffers, after a check that a value of the
// type of the cast has as many (LRM 6.24.3). slang checks sizes that are both fixed.
void Lowerer::put_cast_operand(const ConversionExpression& cv,
                               const StreamOperand&        source,
                               hir::Builder&               b,
                               ir::SourceLoc               l) {
    using T                = hir::Inst::Tag;
    const StreamShape from = stream_shape(*cv.operand().type);
    const StreamShape to   = stream_shape(*cv.type);
    b.stream_begin(l);
    put_stream_operand(source, { .by_handle = true }, b, l);
    if (from.fixed() && to.fixed()) {
        return;
    }
    const ir::Index len   = b.stream_length(l);
    const ir::Index fixed = int_const(to.bits, 64, b, l);
    ir::Index       bad   = b.binary(T::Ne, len, fixed, l);
    if (to.grows) {
        const StreamGrowth growth = stream_growth(*cv.type);
        const ir::Index    rest   = b.binary(T::Sub, len, fixed, l);
        bad = b.binary(T::Bor,
                       b.binary(T::ULt, len, fixed, l),
                       stream_misfit(rest, int_const(growth.extra, 64, b, l), int_const(growth.unit, 64, b, l), b, l),
                       l);
    }
    fail_stream_if(bad,
                   "the operand of a bit-stream cast has a number of bits that its type cannot hold (LRM 6.24.3)",
                   cv.sourceRange,
                   b,
                   l);
}

// Whether `cv` is a cast of a queue or dynamic array to a fixed-size array of equivalent elements
// that hold members of variable size. Such a cast is the assignment of the one to the other (LRM
// 6.24.1, 7.6); where the elements have a fixed number of bits, the bit stream gives the same.
bool Lowerer::copies_elements(const ConversionExpression& cv) {
    const slang::ast::Type& to   = cv.type->getCanonicalType();
    const slang::ast::Type& from = cv.operand().type->getCanonicalType();
    return to.kind == SymbolKind::FixedSizeUnpackedArrayType &&
           (from.kind == SymbolKind::QueueType || from.kind == SymbolKind::DynamicArrayType) &&
           from.getArrayElementType()->isEquivalent(*to.getArrayElementType()) &&
           varies_in_size(*to.getArrayElementType());
}

// The cast `cv`, one that copies_elements, assigned to `lv`. Another number of elements than the
// type of the cast has is a run-time error.
Lowerer::Fits Lowerer::copy_cast_elements(ir::Place                   lv,
                                          ir::Ref                     ty,
                                          const ConversionExpression& cv,
                                          hir::Builder&               b,
                                          ir::SourceLoc               l,
                                          WriteWhen                   when) {
    const ir::Ref            from_ty = lower_type(*cv.operand().type);
    const Checked<ir::Place> from    = lower_agg_eq_operand(cv.operand(), b);
    const uint32_t           n       = ir::types::array_dim(std::get<ir::Type>(module_.pool.get(ty)));
    const ir::Index          sized   = holds_elements(from.value, n, b, l);
    fail_stream_if(b.unary(hir::Inst::Tag::Bnot, sized, l),
                   "the operand of a cast does not have as many elements as its type (LRM 7.6)",
                   cv.sourceRange,
                   b,
                   l);
    emit_where_fits(from.fits, b, l, [&] {
        if (when.at == ir::WriteWhen::Now && when.timing == nullptr) {
            copy_elements_to_array(lv, ty, from.value, from_ty, b, l);
            return;
        }
        // Built apart, and its copy is what is deferred (LRM 9.4.5).
        const ir::Place built = make_canonical_agg_temp(ty, b, l);
        copy_elements_to_array(built, ty, from.value, from_ty, b, l);
        emit_agg_copy(lv, built, ty, b, l, when);
    });
    return from.fits;
}

// Assigns the value of `cv`, a conversion that regroups_bits, to a variable of its type. Returns
// the condition under which the operand has a value to convert, and nothing is written elsewhere.
Lowerer::Fits Lowerer::store_regrouped(ir::Place                   lv,
                                       ir::Ref                     ty,
                                       const ConversionExpression& cv,
                                       hir::Builder&               b,
                                       ir::SourceLoc               l,
                                       WriteWhen                   when) {
    if (cv.operand().kind == ExpressionKind::Streaming) {
        store_stream(lv, ty, *cv.type, cv.operand().as<StreamingConcatenationExpression>(), b, l, when);
        return {};
    }
    if (copies_elements(cv)) {
        return copy_cast_elements(lv, ty, cv, b, l, when);
    }
    const StreamShape   from   = stream_shape(*cv.operand().type);
    const StreamShape   to     = stream_shape(*cv.type);
    const StreamOperand source = stream_operand(cv.operand(), b);
    emit_where_fits(source.fits, b, l, [&] {
        if (from.fixed() && to.fixed() && inline_stream(to.bits, from.terms + to.terms, /*splits_bytes=*/false)) {
            fill_from_value(lv, ty, *cv.type, stream_operand_bits(source, b, l), b, l, when);
            return;
        }
        put_cast_operand(cv, source, b, l);
        const ir::Index fixed = int_const(to.bits, 64, b, l);
        fill_from_top(lv,
                      ty,
                      *cv.type,
                      b.binary(hir::Inst::Tag::Sub, b.stream_length(l), fixed, l),
                      is_four_state_operand(*cv.operand().type),
                      b,
                      l,
                      when);
    });
    return source.fits;
}

// The value of `cv`, a conversion that regroups_bits, for a packed or string type.
ir::Index Lowerer::lower_regrouped(const ConversionExpression& cv, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref ty = lower_type(*cv.type);
    if (is_string_ref(ty)) {
        return b.load(regrouped_place(cv, b).value, l);
    }
    if (const auto* sc = cv.operand().as_if<StreamingConcatenationExpression>()) {
        return lower_streaming_concat(*sc, ty, b, l);
    }
    const StreamShape from = stream_shape(*cv.operand().type);
    if (from.fixed() && inline_stream(from.bits, from.terms, /*splits_bytes=*/false)) {
        return b.convert(stream_operand_bits(stream_operand(cv.operand(), b), b, l), ty, false, l);
    }
    put_cast_operand(cv, stream_operand(cv.operand(), b), b, l);
    const auto      layout = module_.pool.layout(ty);
    const ir::Ref   raw    = make_int_type(layout.width, layout.domain == ir::Domain::Four);
    const ir::Index bits   = b.stream_get(int_const(0, 64, b, l), raw, l);
    b.stream_end(l);
    return b.convert(bits, ty, false, l);
}

// A temporary holding the value of `cv`, a conversion that regroups_bits, of a string or unpacked
// type, or the type's default where the operand has no value.
Lowerer::Checked<ir::Place> Lowerer::regrouped_place(const ConversionExpression& cv, hir::Builder& b) {
    const ir::SourceLoc l  = loc(cv);
    const ir::Ref       ty = lower_type(*cv.type);
    const ir::Place     temp =
      storage_class(ty) == StorageClass::Aggregate ? make_canonical_agg_temp(ty, b, l) : make_arg_temp(ty, b, l);
    const Fits fits = store_regrouped(temp, ty, cv, b, l);
    if (fits) {
        emit_unless(*fits, b, l, [&] { emit_default_init(temp, ty, b, l); });
    }
    return { temp, fits };
}

// The operands of a streaming target, in stream order.
std::vector<Lowerer::StreamItem> Lowerer::stream_items(const StreamingConcatenationExpression& sc) {
    std::vector<StreamItem> items;
    for (const auto& stream : sc.streams()) {
        const Expression& e = unwrap_lvalue_elem(*stream.operand);
        assert(e.kind != ExpressionKind::Streaming && "slang rejects a stream in a target (LRM A.10, item 52)");
        // `{>>{a[2:3]}}` takes the elements that `{>>{a with [2:3]}}` does.
        const auto*       select = e.as_if<RangeSelectExpression>();
        const bool        slice  = select != nullptr && is_unpacked_container(*select->value().type);
        const Expression* range  = slice ? &e : stream.withExpr;
        const Expression& whole  = slice ? select->value() : e;
        StreamItem        item{ .operand = &whole, .range = range, .checked = stream.withExpr != nullptr };
        if (range != nullptr) {
            const slang::ast::Type& ct = whole.type->getCanonicalType();
            item.shape                 = stream_shape(*ct.getArrayElementType());
            // A slice of a queue has only the elements that are in the queue.
            item.const_count = slice && ct.isQueue() ? std::nullopt : const_stream_range(*range);
            item.down        = is_descending(ct);
        } else {
            item.shape = stream_shape(*whole.type);
            assert(item.shape.written == slang::ast::Bitstream::isUnpackTarget(*whole.type));
        }
        if (item.checked) {
            find_range_uses(items, item);
        }
        items.push_back(std::move(item));
    }
    // A range can add or remove entries or objects, and with them bits that are already counted.
    const bool changes = std::ranges::any_of(items, [](const StreamItem& i) { return i.uses.changes; });
    for (StreamItem& item : items) {
        item.unpack_early |= changes && item.shape.held;
    }
    if (works_on_copies(items)) {
        // The copies are stored after the operands, so they have to get what every operand writes to an object.
        for (StreamItem& item : items) {
            item.unpack_early |= may_write_object(item);
        }
    }
    warn_range_calls(items);
    return items;
}

Lowerer::StreamShape Lowerer::stream_target_shape(std::span<const StreamItem> items, uint64_t slice) {
    StreamShape shape;
    for (const StreamItem& item : items) {
        shape += item.range != nullptr ? stream_range_shape(item.shape, item.const_count) : item.shape;
    }
    shape.terms += stream_reversal_terms(shape.bits, slice);
    shape.splits_bytes |= slice % 8 != 0;
    return shape;
}

// Binds the operands, all before any is written (bind_target). The position of a slice is an index
// like any other; only a `with` range is evaluated later (LRM 11.4.14.4).
void Lowerer::bind_stream_items(std::span<StreamItem> items, hir::Builder& b) {
    for (StreamItem& item : items) {
        if (item.target) {
            continue;
        }
        if (item.operand->type->isClass()) {
            // The object is written, and the handle is read, once.
            const ir::Place handle = make_arg_temp(lower_type(*item.operand->type), b, loc(*item.operand));
            b.write(handle, lower_expr(*item.operand, b), loc(*item.operand));
            item.target = AssignTarget{ .expr = item.operand, .storage = handle };
            continue;
        }
        const bool place = item.range != nullptr || is_unpacked_array(*item.operand);
        item.target      = place ? bind_place(*item.operand, b) : bind_target(*item.operand, b);
        if (item.range != nullptr && !item.checked) {
            lower_item_range(items, static_cast<size_t>(&item - items.data()), b, loc(*item.range));
        }
    }
}

// Adds to `size.need` the bits of the associative arrays and objects in what the place holds, and notes the first part
// that grows. What is in the elements of a queue or dynamic array that grows is part of what is left. With `size.left`
// this only checks that part (SizeCells::partly).
void Lowerer::measure_stream_place(ir::Place               lv,
                                   ir::Ref                 ty,
                                   const slang::ast::Type& t,
                                   const SizeCells&        size,
                                   hir::Builder&           b,
                                   ir::SourceLoc           l) {
    using T                       = hir::Inst::Tag;
    const StreamShape       shape = stream_shape(t);
    const slang::ast::Type& ct    = t.getCanonicalType();
    if (shape.grows && !ct.hasFixedRange() && !ct.isUnpackedStruct()) {
        const StreamGrowth growth = stream_growth(t);
        if (growth.partly && partly_filled(t)) {
            const ir::Index check = b.binary(T::Band,
                                             b.binary(T::Ne, size.left.get(b, l), int_const(0, 64, b, l), l),
                                             b.binary(T::Eq, size.grown.get(b, l), int_const(0, 1, b, l), l),
                                             l);
            emit_when(check, b, l, [&] { check_partly(lv, ty, t, size, b, l); });
        }
        note_stream_growth(growth, size, b, l);
        return;
    }
    if (!shape.held && !(shape.grows && stream_growth(t).partly)) {
        if (shape.grows) {
            note_stream_growth(stream_growth(t), size, b, l);
        }
        return;
    }
    if (ct.isClass()) {
        std::vector<ir::Place> refs;
        for (const SizeCell& c : kSizeCells) {
            refs.push_back((size.*c.cell).lv(b, l));
        }
        emit_object_op(ObjectStreams::Op::Measure, lv, ct.as<slang::ast::ClassType>(), refs, size.objects, b, l);
        return;
    }
    const ir::Type it = std::get<ir::Type>(module_.pool.get(ty));
    if (ct.isUnpackedStruct()) {
        const auto fields = module_.pool.struct_fields(it.fields_id);
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            const ir::Place member = b.member_select(lv, f->fieldIndex, ty, l);
            measure_stream_place(member, fields[f->fieldIndex].type, f->getType(), size, b, l);
        }
        return;
    }
    const slang::ast::Type& et      = *ct.getArrayElementType();
    const StreamShape       elem    = stream_shape(et);
    const auto              measure = [&](ir::Place e) { measure_stream_place(e, it.element, et, size, b, l); };
    if (ct.hasFixedRange()) {
        emit_elem_loop(lv, ty, b, l, measure);
        return;
    }
    const ir::Index entries = b.convert(b.container_size(lv, l), make_int_type(64, false), false, l);
    const ir::Index bits    = b.binary(T::Mul, entries, int_const(elem.bits, 64, b, l), l);
    size.need.set(b.binary(T::Add, size.need.get(b, l), bits, l), b, l);
    if (elem.held && it.kind != ir::Type::Kind::Assoc) {
        emit_elem_loop(lv, ty, b, l, measure);
    } else if (elem.held) {
        emit_entry_loop(lv, ty, b, l, measure);
    } else if (elem.grows) {
        emit_when(b.binary(T::Ne, entries, int_const(0, 64, b, l), l), b, l, [&] {
            note_stream_growth(stream_growth(et), size, b, l);
        });
    }
}

// Something of `growth` is met, which takes what is left if it is the first.
void Lowerer::note_stream_growth(const StreamGrowth& growth, const SizeCells& size, hir::Builder& b, ir::SourceLoc l) {
    const ir::Index none = b.binary(hir::Inst::Tag::Eq, size.grown.get(b, l), int_const(0, 1, b, l), l);
    emit_when(none, b, l, [&] {
        size.extra.set(int_const(growth.extra, 64, b, l), b, l);
        size.unit.set(int_const(growth.unit, 64, b, l), b, l);
        size.grown.set(int_const(1, 1, b, l), b, l);
        if (growth.partly) {
            size.partly.set(int_const(1, 1, b, l), b, l);
        }
    });
}

Lowerer::SizeCells Lowerer::make_size_cells(ObjectWalk objects) {
    SizeCells size{ .objects = objects };
    for (const SizeCell& c : kSizeCells) {
        size.*c.cell = make_temp_cell(make_int_type(c.bits, false), c.name);
    }
    return size;
}

// Starts a walk with measure_stream_place, for something with `bits` bits of a fixed size.
void Lowerer::clear_size(const SizeCells& size, uint64_t bits, hir::Builder& b, ir::SourceLoc l) {
    for (const SizeCell& c : kSizeCells) {
        (size.*c.cell).set(int_const(c.cell == &SizeCells::need ? bits : 0, c.bits, b, l), b, l);
    }
}

// The growth of what `item` has without a walk of it.
Lowerer::StreamGrowth Lowerer::stream_growth_of(const StreamItem& item) {
    const slang::ast::Type& t = *item.operand->type;
    if (!item.shape.grows) {
        return {};
    }
    return stream_growth(item.range != nullptr ? *t.getCanonicalType().getArrayElementType() : t);
}

// measure_stream_place for one operand.
void Lowerer::measure_stream_item(const StreamItem& item, const SizeCells& size, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref           ty = lower_type(*item.operand->type);
    const slang::ast::Type& t  = *item.operand->type;
    if (item.range == nullptr) {
        if (!item.shape.held && !stream_growth_of(item).partly) {
            note_stream_growth(stream_growth(t), size, b, l);
            return;
        }
        measure_stream_place(item.value ? *item.value : std::get<ir::Place>(item.target->storage), ty, t, size, b, l);
        return;
    }
    const slang::ast::Type& et    = *t.getCanonicalType().getArrayElementType();
    const ir::Index         count = item.first ? *item.count : item.counted->count;
    if (!item.shape.held && !stream_growth_of(item).partly) {
        emit_when(b.binary(hir::Inst::Tag::Ne, count, int_const(0, 64, b, l), l), b, l, [&] {
            note_stream_growth(stream_growth(et), size, b, l);
        });
        return;
    }
    const ir::Place array = std::get<ir::Place>(item.target->storage);
    emit_count_loop(count, b, l, [&](ir::Index offset) {
        measure_stream_place(item.value ? range_value_element(item, offset, b, l)
                                        : stream_range_elem(array, ty, *item.first, offset, item.down, b, l),
                             std::get<ir::Type>(module_.pool.get(ty)).element,
                             et,
                             size,
                             b,
                             l);
    });
}

// Evaluates what the number of elements of the range of operand `k` depends on.
void Lowerer::lower_item_count(std::span<StreamItem> items, size_t k, hir::Builder& b) {
    StreamItem& item = items[k];
    if (item.counted) {
        return;
    }
    if (!item.bounds) {
        begin_range(item, b, loc(*item.range));
    }
    const Restore<RangeScope> scope(default_scope_.range, { &item, items, nullptr, default_scope_.copies });
    item.counted = lower_stream_count(*item.bounds, b);
}

// Evaluates the range of operand `k`, or what lower_item_count has left of it. It is an error of the
// run if it is not legal.
void Lowerer::lower_item_range(std::span<StreamItem> items, size_t k, hir::Builder& b, ir::SourceLoc l) {
    using T                        = hir::Inst::Tag;
    StreamItem&               item = items[k];
    const Restore<RangeScope> scope(default_scope_.range, { &item, items, nullptr, default_scope_.copies });
    if (!item.bounds) {
        begin_range(item, b, loc(*item.range));
        stream_left_bound(*item.bounds, b);
    }
    lower_item_count(items, k, b);
    const StreamRange range = place_stream_range(*item.bounds, *item.counted, b);
    const ir::Ref     wide  = make_int_type(b.type_of(range.first).width, false);
    item.first              = range.first;
    item.count              = range.count;
    if (!item.checked && !item.const_count) {
        std::tie(item.first, item.count) =
          cut_to_queue(range.first, item.counted->count, range.unknown, item.bounds->array, b, l);
        return;
    }
    if (!item.checked) {
        // A slice at an unknown position has no elements to write and still its size (LRM 7.4.5).
        const ir::Index nowhere = b.constant(module_.pool.put_int(wide, uint64_t{ 1 } << 48), l);
        item.first              = b.select(range.unknown, nowhere, range.first, l);
        item.count              = int_const(*item.const_count, 64, b, l);
        return;
    }
    ir::Index bad = range.bad;
    if (!item.operand->type->getCanonicalType().hasFixedRange()) {
        // The array is resized to hold the range.
        const auto      number = [&](uint64_t v) { return b.constant(module_.pool.put_int(wide, v), l); };
        const ir::Index end    = b.binary(T::Add, range.first, b.convert(range.count, wide, false, l), l);
        const ir::Index some   = b.binary(T::Ne, range.count, int_const(0, 64, b, l), l);
        const ir::Index after  = b.binary(T::Band, some, b.binary(T::SLt, number(uint64_t{ 1 } << 31), end, l), l);
        bad                    = b.binary(T::Bor, bad, b.convert(after, make_int_type(1, false), false, l), l);
    }
    fail_stream_if(bad, kBadStreamRange, item.range->sourceRange, b, l);
}

// Finds how many bits operand `k` takes beside those that are left, and whether something in it can take
// the latter. The position of a range is not evaluated here unless the size depends on it.
void Lowerer::size_stream_item(std::span<StreamItem> items, size_t k, hir::Builder& b, ir::SourceLoc l) {
    StreamItem& item = items[k];
    if (item.size) {
        return;
    }
    ir::Index bits = int_const(item.shape.bits, 64, b, l);
    if (item.range != nullptr) {
        if (!item.first && item.shape.held) {
            lower_item_range(items, k, b, l);
        } else if (!item.first) {
            lower_item_count(items, k, b);
            fail_stream_if(item.counted->bad, kBadStreamRange, item.range->sourceRange, b, l);
        }
        bits = b.binary(hir::Inst::Tag::Mul, item.first ? *item.count : item.counted->count, bits, l);
    }
    if (!item.shape.held && !item.can_grow()) {
        item.size = { .bits = bits };
        return;
    }
    const SizeCells size = make_size_cells({ .checked = item.operand->type->isClass() });
    clear_size(size, 0, b, l);
    size.need.set(bits, b, l);
    if (item.unpack_early && item.shape.held) {
        make_unpack_value(items, k, b, l); // it is filled later, with the entries that are counted here
    }
    measure_stream_item(item, size, b, l);
    if (item.shape.objects) {
        fail_stream_if(size.constant.get(b, l), kStreamConstant, item.operand->sourceRange, b, l);
    }
    item.size = { .bits  = size.need.get(b, l),
                  .grows = size.grown.get(b, l),
                  .extra = size.extra.get(b, l),
                  .unit  = size.unit.get(b, l) };
    if (item.shape.objects || item.shape.skipped) {
        item.size->cells = size;
    }
}

// Whether filling a variable of type `t` from a stream leaves a part of it as it was: which entries an
// associative array has, the bits of a union outside its first member, a handle, and what cannot be streamed.
bool Lowerer::stream_keeps_part(const slang::ast::Type& t) {
    if (const StreamShape shape = stream_shape(t); shape.objects || shape.skipped) {
        return true;
    }
    const slang::ast::Type& ct = t.getCanonicalType();
    if (ct.isAssociativeArray() || ct.isUnpackedUnion()) {
        return true;
    }
    if (ct.isUnpackedStruct()) {
        return std::ranges::any_of(ct.as<slang::ast::UnpackedStructType>().fields,
                                   [](const FieldSymbol* f) { return stream_keeps_part(f->getType()); });
    }
    return ct.hasFixedRange() && ct.isUnpackedArray() && stream_keeps_part(*ct.getArrayElementType());
}

// Gives `item` the value it will be assigned, in a temporary.
void Lowerer::unpack_early(std::span<StreamItem> items, size_t k, StreamSource& src, hir::Builder& b, ir::SourceLoc l) {
    StreamItem&             item = items[k];
    const slang::ast::Type& t    = *item.operand->type;
    const ir::Ref           ty   = lower_type(t);
    src.cursor().at.set(*item.at, b, l);
    src.cursor().rest.set(*item.rest, b, l);
    if (!item.value) {
        make_unpack_value(items, k, b, l);
    }
    fill_value(item, src, b, l);
    item.filled = true;
    if (default_scope_.copies) {
        mirror_item(item, *default_scope_.copies, int_const(0, 64, b, l), b, l);
    }
}

void Lowerer::fill_value(const StreamItem& item, StreamSource& src, hir::Builder& b, ir::SourceLoc l) {
    const slang::ast::Type& t  = *item.operand->type;
    const ir::Ref           ty = lower_type(t);
    if (item.range == nullptr) {
        if (std::holds_alternative<ir::Place>(item.target->storage)) {
            fill_from_stream(*item.value, ty, t, src, b, l);
        } else {
            b.write(*item.value, next_stream_bits(src, static_cast<uint32_t>(item.shape.bits), ty, b, l), l);
        }
        return;
    }
    const slang::ast::Type& et      = *t.getCanonicalType().getArrayElementType();
    const ir::Ref           element = std::get<ir::Type>(module_.pool.get(ty)).element;
    if (et.isIntegral()) {
        fill_elements(*item.value, *item.count, element, src, b, l);
        return;
    }
    emit_count_loop(*item.count, b, l, [&](ir::Index k) {
        fill_from_stream(range_value_element(item, k, b, l), element, et, src, b, l);
    });
}

// Makes the temporary for the value of `item`, which has what filling it keeps of the variable
// (stream_keeps_part). That of a range has its elements, in stream order.
void Lowerer::make_unpack_value(std::span<StreamItem> items, size_t k, hir::Builder& b, ir::SourceLoc l) {
    StreamItem&             item = items[k];
    const slang::ast::Type& t    = *item.operand->type;
    const ir::Ref           ty   = lower_type(t);
    if (item.range == nullptr) {
        item.value = make_arg_temp(ty, b, l);
        if (stream_keeps_part(t)) {
            emit_place_copy(*item.value, std::get<ir::Place>(item.target->storage), ty, b, l);
        }
    } else {
        const slang::ast::Type& et     = *t.getCanonicalType().getArrayElementType();
        const ir::Type          it     = std::get<ir::Type>(module_.pool.get(ty));
        const ir::Ref           values = dyn_array_type(it.element, it.elem_signed);
        item.value                     = make_arg_temp(values, b, l);
        b.dyn_array_new(
          *item.value, b.convert(*item.count, make_int_type(32, false), false, l), std::nullopt, values, l);
        if (stream_keeps_part(et)) {
            const ir::Place array = std::get<ir::Place>(item.target->storage);
            emit_count_loop(*item.count, b, l, [&](ir::Index at) {
                emit_place_copy(range_value_element(item, at, b, l),
                                stream_range_elem(array, ty, *item.first, at, item.down, b, l),
                                it.element,
                                b,
                                l);
            });
        }
    }
    if (item.shape.objects) {
        assert(default_scope_.copies && "an operand with objects is unpacked early only into copies");
        const ObjectCopies& copies = *default_scope_.copies;
        const TempCell      before = make_temp_cell(make_int_type(64, false), "stream_copies");
        before.set(count_copies(copies, b, l), b, l);
        for_each_value(item, b, l, [&](ir::Place value, ir::Ref type, const slang::ast::Type& of) {
            link_objects(value, type, of, copies.table, { .checked = t.isClass() }, b, l);
        });
        // An object copied only now has what the operands before this one write to it.
        for (const StreamItem& other : items) {
            if (other.filled) {
                mirror_item(other, copies, before.get(b, l), b, l);
            }
        }
    }
}

void Lowerer::unlink_value(const StreamItem& item, hir::Builder& b, ir::SourceLoc l) {
    for_each_value(item, b, l, [&](ir::Place value, ir::Ref type, const slang::ast::Type& t) {
        unlink_objects(value, type, t, default_scope_.copies->table, b, l);
    });
}

// The variable or part of one that is written for `part`, no concatenation.
ir::Place Lowerer::part_storage(const AssignTarget& part) {
    if (const auto* c = std::get_if<AssignTarget::StringChar>(&part.storage)) {
        return c->str;
    }
    if (const auto* c = std::get_if<AssignTarget::StringBits>(&part.storage)) {
        return c->str;
    }
    return std::get<ir::Place>(part.storage);
}

// Writes the value of `item`, or what `part` of it takes, to `at`: part_storage of `part`, or the same
// part of a copy. With `last_use`, nothing needs the value afterwards.
void Lowerer::store_part(const StreamItem&   item,
                         const AssignTarget& part,
                         uint32_t            offset,
                         ir::Place           at,
                         hir::Builder&       b,
                         ir::SourceLoc       l,
                         WriteWhen           when,
                         bool                last_use) {
    const ir::Ref ty = lower_type(*part.expr->type);
    if (item.range != nullptr) {
        store_stream_range(item, at, ty, nullptr, b, l, when);
        return;
    }
    if (item.shape.objects || item.shape.skipped) {
        store_written(at, *item.value, ty, *part.expr->type, b, l, when);
        return;
    }
    if (&part == &*item.target && std::holds_alternative<ir::Place>(part.storage)) {
        if (!last_use || storage_class(ty) != StorageClass::Container) {
            emit_agg_copy(at, *item.value, ty, b, l, when);
        } else if (when.at == ir::WriteWhen::Now && when.timing == nullptr) {
            b.write(at, ir::WriteFrom::move(*item.value), l);
        } else {
            copy_container(at, *item.value, b, l, when, /*last_use=*/true);
        }
        return;
    }
    AssignTarget to = part;
    if (auto* c = std::get_if<AssignTarget::StringChar>(&to.storage)) {
        c->str = at;
    } else if (auto* bits = std::get_if<AssignTarget::StringBits>(&to.storage)) {
        bits->str = at;
    } else {
        to.storage = at;
    }
    write_target(to, operand_bits(b.load(*item.value, l), offset, *part.expr->type, b, l), b, l, when);
}

// Assigns to `item` its value, or else the next bits of `src`.
void Lowerer::store_stream_item(const StreamItem& item,
                                StreamSource&     src,
                                hir::Builder&     b,
                                ir::SourceLoc     l,
                                WriteWhen         when) {
    const slang::ast::Type& t = *item.operand->type;
    if (item.checked && t.getCanonicalType().hasFixedRange()) {
        const StreamRange range{
            .first = *item.first, .count = *item.count, .bad = ir::kNoIndex, .unknown = ir::kNoIndex, .down = item.down
        };
        report_outside(range, t, *item.range, "only the elements inside it are assigned", b, l);
    }
    if (item.value) {
        if (item.shape.objects) {
            unlink_value(item, b, l);
        }
        for_each_part(*item.target, 0, [&](const AssignTarget& part, uint32_t offset) {
            store_part(item, part, offset, part_storage(part), b, l, when, /*last_use=*/true);
        });
        return;
    }
    if (src.in_buffer()) {
        src.cursor().at.set(*item.at, b, l);
        src.cursor().rest.set(*item.rest, b, l);
    }
    const ir::Ref ty = lower_type(t);
    if (item.range != nullptr) {
        store_stream_range(item, std::get<ir::Place>(item.target->storage), ty, &src, b, l, when);
    } else if (const auto* place = std::get_if<ir::Place>(&item.target->storage)) {
        fill_from_stream(*place, ty, t, src, b, l, when);
    } else {
        write_target(*item.target, next_stream_bits(src, static_cast<uint32_t>(item.shape.bits), ty, b, l), b, l, when);
    }
}

// Writes the elements of an array that a range names (LRM 11.4.14.4). A queue or dynamic array
// grows where the range needs it. An element outside the array takes its bits, which are dropped. The
// bits are those of `src`, or without one the value of `item`.
void Lowerer::store_stream_range(const StreamItem& item,
                                 ir::Place         lv,
                                 ir::Ref           ty,
                                 StreamSource*     src,
                                 hir::Builder&     b,
                                 ir::SourceLoc     l,
                                 WriteWhen         when) {
    using T = hir::Inst::Tag;
    if (const ir::Ref unbounded = without_bound(ty); unbounded != ty && item.checked) {
        // The bound applies once the elements are written (LRM 7.10.5). A range that ends within
        // it is written in place.
        const ir::Ref   wide  = make_int_type(b.type_of(*item.first).width, false);
        const uint64_t  most  = static_cast<uint64_t>(std::get<ir::Type>(module_.pool.get(ty)).left) + 1;
        const ir::Index bound = b.convert(int_const(most, 64, b, l), wide, false, l);
        const ir::Index end   = b.binary(T::Add, *item.first, b.convert(*item.count, wide, false, l), l);
        const ir::Index over  = b.binary(T::SLt, bound, end, l);
        const std::optional<StreamSource> start = src != nullptr ? std::optional(*src) : std::nullopt;
        emit_when(over, b, l, [&] {
            const ir::Place whole = make_arg_temp(unbounded, b, l);
            b.write(whole, ir::WriteFrom::copy(lv), l);
            store_stream_range(item, whole, unbounded, src, b, l, when);
            b.write(lv, ir::WriteFrom::copy(whole), l);
        });
        // A value's position is counted here, so the second form starts where the first did.
        if (src != nullptr) {
            *src = *start;
        }
        emit_when(b.binary(T::Eq, over, int_const(0, 1, b, l), l), b, l, [&] {
            write_stream_range(item, lv, ty, src, b, l, when);
        });
        return;
    }
    write_stream_range(item, lv, ty, src, b, l, when);
}

// store_stream_range for an array that takes the range as it is.
void Lowerer::write_stream_range(const StreamItem& item,
                                 ir::Place         lv,
                                 ir::Ref           ty,
                                 StreamSource*     src,
                                 hir::Builder&     b,
                                 ir::SourceLoc     l,
                                 WriteWhen         when) {
    using T                            = hir::Inst::Tag;
    const ir::Type          it         = std::get<ir::Type>(module_.pool.get(ty));
    const slang::ast::Type& ct         = item.operand->type->getCanonicalType();
    const slang::ast::Type& et         = *ct.getArrayElementType();
    const ir::Ref           wide       = make_int_type(b.type_of(*item.first).width, false);
    const auto              wide_const = [&](int64_t v) {
        const ir::Index bits = b.constant(module_.pool.put_int(make_int_type(64, false), static_cast<uint64_t>(v)), l);
        return b.convert(bits, wide, /*sign_extend=*/true, l);
    };
    const ir::Index first = *item.first;
    const ir::Index count = *item.count;
    const ir::Index some  = b.binary(T::Ne, count, int_const(0, 64, b, l), l);
    const ir::Index span  = b.binary(T::Sub, b.convert(count, wide, false, l), wide_const(1), l);

    if (item.checked && !ct.hasFixedRange()) { // a slice leaves the size alone
        const ir::Ref   i32  = make_int_type(32, false);
        const ir::Index size = b.convert(b.container_size(lv, l), wide, false, l);
        const ir::Index end  = b.binary(T::Add, b.binary(T::Add, first, span, l), wide_const(1), l);
        emit_when(b.binary(T::Band, some, b.binary(T::SLt, size, end, l), l), b, l, [&] {
            if (it.kind == ir::Type::Kind::DynArray) {
                b.dyn_array_new(lv, b.convert(end, i32, false, l), lv, ty, l);
                return;
            }
            const ir::Index more  = b.convert(b.binary(T::Sub, end, size, l), make_int_type(64, false), false, l);
            const bool      agg   = storage_class(it.element) == StorageClass::Aggregate;
            const ir::Place fresh = agg ? make_canonical_agg_temp(it.element, b, l) : make_arg_temp(it.element, b, l);
            emit_default_init(fresh, it.element, b, l);
            emit_count_loop(more, b, l, [&](ir::Index) { push_stream_element(lv, ty, fresh, it.element, b, l); });
        });
    }
    const auto elem = [&](ir::Index k) { return stream_range_elem(lv, ty, first, k, item.down, b, l); };
    if (src == nullptr) {
        emit_count_loop(count, b, l, [&](ir::Index k) {
            store_written(elem(k), range_value_element(item, k, b, l), it.element, et, b, l, when);
        });
        return;
    }
    const auto fill = [&](ir::Index k) { fill_from_stream(elem(k), it.element, et, *src, b, l, when); };
    if (src->in_buffer() && et.isIntegral() && when.at == ir::WriteWhen::Now && when.timing == nullptr) {
        if (it.kind != ir::Type::Kind::UnpackedArray) {
            // A queue or dynamic array takes its bits where its elements are.
            emit_when(some, b, l, [&] {
                const uint32_t  width = module_.pool.layout(it.element).width;
                const ir::Index at    = take_stream_elements(src->cursor(), count, width, b, l);
                b.stream_fill_run(lv, at, first, count, !src->four, l);
            });
            return;
        }
        // The elements of a fixed-size array are read into a temporary and assigned one by one,
        // each with the checks and wake-ups of a write.
        const ir::Ref   i32    = make_int_type(32, false);
        const ir::Ref   aty    = dyn_array_type(it.element, it.elem_signed);
        const ir::Place filled = make_arg_temp(aty, b, l);
        b.dyn_array_new(filled, b.convert(count, i32, false, l), std::nullopt, aty, l);
        fill_elements(filled, count, it.element, *src, b, l);
        emit_count_loop(count, b, l, [&](ir::Index k) {
            const ir::Place from = b.elem_select(filled, b.convert(k, i32, false, l), aty, l);
            assign_place(elem(k), b.load(from, l), b, l, when);
        });
        return;
    }
    if (src->in_buffer()) {
        emit_count_loop(count, b, l, fill);
        return;
    }
    for (uint64_t k = 0; k < *item.const_count; ++k) {
        fill(int_const(k, 64, b, l));
    }
}

// Takes the stream on top off the buffers, which it cannot stay on while other processes run, and
// returns its bits in arrays: whole words, and then single bits.
std::array<ir::Place, 2> Lowerer::hold_stream(bool four_state, hir::Builder& b, ir::SourceLoc l) {
    using T               = hir::Inst::Tag;
    const ir::Index len   = b.stream_length(l);
    const ir::Index words = b.binary(T::Srl, len, int_const(6, 64, b, l), l);
    const ir::Index whole = b.binary(T::Mul, words, int_const(64, 64, b, l), l);
    const auto      take  = [&](uint32_t width, ir::Index at, ir::Index count) {
        const ir::Ref   ty   = dyn_array_type(make_int_type(width, four_state), false);
        const ir::Place held = make_arg_temp(ty, b, l);
        b.dyn_array_new(held, b.convert(count, make_int_type(32, false), false, l), std::nullopt, ty, l);
        b.stream_fill(held, at, !four_state, l);
        return held;
    };
    const std::array<ir::Place, 2> held{ take(64, int_const(0, 64, b, l), words),
                                         take(1, whole, b.binary(T::Sub, len, whole, l)) };
    b.stream_end(l);
    return held;
}

// `{>>{...}} = rhs` / `{<<S{...}} = rhs`.
void Lowerer::store_stream_target(const StreamingConcatenationExpression& sc,
                                  const Expression&                       rhs_expr,
                                  hir::Builder&                           b,
                                  ir::SourceLoc                           l,
                                  WriteWhen                               when,
                                  const TimingControl*                    wait) {
    std::vector<StreamItem> items = stream_items(sc);
    unpack_expression(rhs_expr, items, sc, b, l, when, wait);
}

// The source is evaluated, then the operands that are not bound yet are bound, all before any is
// written. `wait` comes between the first two (LRM 9.4.5).
void Lowerer::unpack_expression(const Expression&                       rhs_expr,
                                std::span<StreamItem>                   items,
                                const StreamingConcatenationExpression& sc,
                                hir::Builder&                           b,
                                ir::SourceLoc                           l,
                                WriteWhen                               when,
                                const TimingControl*                    wait) {
    const auto*       nested = rhs_expr.as_if<StreamingConcatenationExpression>();
    const StreamShape given  = nested != nullptr ? stream_shape(*nested) : stream_shape(*rhs_expr.type);
    if (check_stream_target(sc, items, given)) {
        ir::Index bits;
        if (nested != nullptr) {
            bits = lower_streaming_concat(
              *nested, make_int_type(static_cast<uint32_t>(given.bits), is_four_state_stream(*nested)), b, l);
        } else {
            bits = stream_operand_bits(stream_operand(rhs_expr, b), b, l);
        }
        if (wait != nullptr) {
            lower_intra_timing(*wait, b, l);
        }
        bind_stream_items(items, b);
        unpack_value(bits, items, sc, b, l, when);
        return;
    }
    if (nested != nullptr) {
        build_stream(*nested, b, l);
    } else {
        const StreamOperand source = stream_operand(rhs_expr, b);
        b.stream_begin(l);
        put_stream_operand(source, { .by_handle = true }, b, l); // as a cast of it gives (docs/lrm/1003.md)
    }
    const bool four = nested != nullptr ? is_four_state_stream(*nested) : is_four_state_operand(*rhs_expr.type);
    if (wait != nullptr) {
        const std::array<ir::Place, 2> held = hold_stream(four, b, l);
        lower_intra_timing(*wait, b, l);
        b.stream_begin(l);
        for (const ir::Place part : held) {
            b.stream_put_place(part, l);
        }
    }
    bind_stream_items(items, b);
    unpack_buffer(items, sc, given, four, b, l, when);
}

// Refuses a source of the shape `given` whose size cannot be right for `sc`, and returns whether
// unpack_value takes it: every size is known, and the source is one value.
bool Lowerer::check_stream_target(const StreamingConcatenationExpression& sc,
                                  std::span<const StreamItem>             items,
                                  const StreamShape&                      given) {
    const uint64_t    slice = sc.getSliceSize();
    const StreamShape taken = stream_target_shape(items, slice);
    if (!given.fixed()) {
        return false;
    }
    if (given.bits < taken.bits) {
        illegal(E(111), std::string(kStreamTooShort));
    }
    if (taken.grows && !taken.may_grow && !taken.held && !taken.counted) {
        const auto         grower = std::ranges::find_if(items, [](const StreamItem& i) { return i.shape.grows; });
        const StreamGrowth growth = stream_growth(*grower->operand->type);
        const uint64_t     rest   = given.bits - taken.bits;
        if (rest != 0 && (rest < growth.extra || growth.unit == 0 || (rest - growth.extra) % growth.unit != 0)) {
            illegal(E(111), std::string(kStreamUneven));
        }
    }
    return taken.fixed() &&
           inline_stream(given.bits, given.terms + taken.terms, given.splits_bytes || taken.splits_bytes) &&
           taken.bits != 0 && (slice == 0 || taken.bits % slice == 0) &&
           std::ranges::none_of(items, [](const StreamItem& item) { return item.unpack_early; });
}

// Shifts each operand out of `all`.
void Lowerer::unpack_value(ir::Index                               all,
                           std::span<StreamItem>                   items,
                           const StreamingConcatenationExpression& sc,
                           hir::Builder&                           b,
                           ir::SourceLoc                           l,
                           WriteWhen                               when) {
    const uint32_t given = b.type_of(all).width;
    const auto     taken = static_cast<uint32_t>(stream_target_shape(items, sc.getSliceSize()).bits);
    // The leftmost bits (LRM 11.4.14.3).
    ir::Index bits = given == taken ? all : b.binary(hir::Inst::Tag::Srl, all, int_const(given - taken, 32, b, l), l);
    bits           = b.convert(bits, make_int_type(taken, b.type_of(all).four_state), false, l);
    if (sc.getSliceSize() > 0) {
        bits = b.stream_reverse(bits, static_cast<uint32_t>(sc.getSliceSize()), l);
    }
    for (size_t k = 0; k < items.size(); ++k) {
        if (items[k].checked) {
            lower_item_range(items, k, b, l);
        }
    }
    StreamSource src{ .from = StreamValue{ .value = bits, .pos = taken } };
    for (StreamItem& item : items) {
        store_stream_item(item, src, b, l, when);
    }
}

// Assigns `source`, of the shape `given`, to the operands of a target that is bound.
void Lowerer::unpack_stream(const AssignTarget::Stream& target,
                            const StreamOperand&        source,
                            const StreamShape&          given,
                            hir::Builder&               b,
                            ir::SourceLoc               l,
                            WriteWhen                   when) {
    std::vector<StreamItem> items = target.items;
    if (check_stream_target(*target.stream, items, given)) {
        unpack_value(stream_operand_bits(source, b, l), items, *target.stream, b, l, when);
        return;
    }
    b.stream_begin(l);
    put_stream_operand(source, { .by_handle = true }, b, l); // as a cast of it gives (docs/lrm/1003.md)
    // A value has no type of the source where the caller has assembled it.
    const auto* value = std::get_if<ir::Index>(&source.bits);
    const bool  four  = value != nullptr ? b.type_of(*value).four_state : is_four_state_operand(*source.type);
    unpack_buffer(items, *target.stream, given, four, b, l, when);
}

// Distributes the stream on top of the buffers over the operands, and pops it.
//
// The operands are laid out in stream order, each range evaluated as its operand is reached, and
// assigned once all are, so that an error leaves every one alone. An operand that a later range reads is
// given its value on the way (unpack_early, StreamReads.cpp).
//
// The first operand that grows takes what is left. What comes after it has to be known then: a later
// range is evaluated early if it reads neither that operand nor one after it, and no bits are set aside
// for another one (docs/LRM_NOTES.md).
//
// With `<<`, the bits of an operand depend on how many bits the stream has. Where a range reads
// how many, that cannot be known, so the stream is the whole source, and it is an error if
// something of it is left (docs/LRM_NOTES.md). Otherwise it is the leftmost bits of the source,
// as many as the operands take (LRM 11.4.14.3).
void Lowerer::unpack_buffer(std::span<StreamItem>                   items,
                            const StreamingConcatenationExpression& sc,
                            const StreamShape&                      given,
                            bool                                    four,
                            hir::Builder&                           b,
                            ir::SourceLoc                           l,
                            WriteWhen                               when) {
    using T                 = hir::Inst::Tag;
    const auto        slice = static_cast<uint32_t>(sc.getSliceSize());
    const StreamShape taken = stream_target_shape(items, slice);
    const ir::Index   zero  = int_const(0, 64, b, l);
    const auto fail = [&](ir::Index bad, std::string_view why) { fail_stream_if(bad, why, sc.sourceRange, b, l); };
    const auto add  = [&](ir::Index x, ir::Index y) { return b.binary(T::Add, x, y, l); };
    const auto both = [&](ir::Index x, ir::Index y) {
        const ir::Ref bit1 = make_int_type(1, false);
        return b.binary(T::Band, b.convert(x, bit1, false, l), b.convert(y, bit1, false, l), l);
    };
    if (when.at != ir::WriteWhen::Now && taken.objects) {
        // TODO: a class property as the target of a nonblocking assignment.
        unsupported(E(64), "nonblocking assignment to a class property is not supported");
    }
    const Restore<const Scope*>                written_in(stream_written_in_, sc.scope);
    const Restore<std::optional<ObjectCopies>> copies(default_scope_.copies, copy_for_ranges(items, b, l));

    const auto either = [&](std::optional<ir::Index> x, ir::Index y) { return x ? b.binary(T::Bor, *x, y, l) : y; };

    const bool exact =
      slice > 0 && std::ranges::any_of(items, [](const StreamItem& i) { return i.size_from.has_value(); });
    if (exact || (slice > 0 && taken.grows)) {
        b.stream_undo(b.stream_length(l), slice, l);
    } else if (slice > 0) {
        ir::Index                need = zero;
        std::optional<ir::Index> grown;
        for (size_t k = 0; k < items.size(); ++k) {
            size_stream_item(items, k, b, l);
            need = add(need, items[k].size->bits);
            if (items[k].can_grow()) {
                grown = either(grown, *items[k].size->grows);
            }
        }
        const ir::Index len = b.stream_length(l);
        fail(b.binary(T::ULt, len, need, l), kStreamTooShort);
        b.stream_undo(grown ? b.select(*grown, len, need, l) : need, slice, l);
    }

    const ir::Index          len   = b.stream_length(l);
    const bool               known = given.fixed() && taken.fixed();
    const auto               first = std::ranges::find_if(items, &StreamItem::can_grow) - items.begin();
    ir::Index                at    = zero;
    std::optional<ir::Index> grown;             // something has taken what is left
    const StreamItem*        starved = nullptr; // a range that nothing was set aside for
    StreamSource             src{ .from = make_stream_cursor(), .four = four };
    for (size_t k = 0; k < items.size(); ++k) {
        StreamItem& item = items[k];
        if (item.can_grow()) {
            for (size_t j = k + 1; j < items.size(); ++j) {
                if (!items[j].size_from || *items[j].size_from < k) {
                    size_stream_item(items, j, b, l);
                }
            }
        }
        if (item.checked && !item.first) {
            lower_item_range(items, k, b, l);
        }
        size_stream_item(items, k, b, l);
        ir::Index end  = add(at, item.size->bits);
        ir::Index rest = zero;
        if (item.can_grow()) {
            ir::Index need = end;
            for (const StreamItem& later : items.subspan(k + 1)) {
                need = later.size ? add(need, later.size->bits) : need;
            }
            const ir::Index grows = *item.size->grows;
            const ir::Index takes = grown ? both(grows, b.binary(T::Eq, *grown, int_const(0, 1, b, l), l)) : grows;
            fail(both(takes, b.binary(T::ULt, len, need, l)), kStreamTooShort);
            rest = b.select(takes, b.binary(T::Sub, len, need, l), zero, l);
            fail(stream_misfit(rest, *item.size->extra, *item.size->unit, b, l), kStreamUneven);
            if (item.size->cells) {
                const SizeCells& size  = *item.size->cells;
                const ir::Index  check = both(size.partly.get(b, l), b.binary(T::Ne, rest, zero, l));
                emit_when(check, b, l, [&] {
                    clear_size(size, 0, b, l);
                    size.left.set(rest, b, l);
                    measure_stream_item(item, size, b, l);
                    fail(size.misfit.get(b, l), kStreamUneven);
                    fail(size.constant.get(b, l), kStreamConstant);
                });
            }
            grown = either(grown, grows);
            end   = add(end, rest);
        }
        if (starved == nullptr && item.size_from && std::cmp_greater_equal(*item.size_from, first)) {
            starved = &item;
        }
        if (!known && (item.unpack_early || k + 1 == items.size())) {
            const ir::Index over = b.binary(T::ULt, len, end, l);
            if (starved != nullptr) {
                fail_stream_if(both(over, *grown), kStreamStarved, starved->range->sourceRange, b, l);
            }
            fail(over, kStreamTooShort);
        }
        item.at   = at;
        item.rest = rest;
        if (item.unpack_early) {
            unpack_early(items, k, src, b, l);
        }
        at = end;
    }
    if (exact) {
        fail(b.binary(T::Ne, len, at, l), kStreamLeftover);
    }
    for (const StreamItem& item : items) {
        store_stream_item(item, src, b, l, when);
    }
    if (default_scope_.copies) {
        store_copies(*default_scope_.copies, b, l);
    }
    b.stream_end(l);
}

} // namespace clotho::lower
