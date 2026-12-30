// Taking a stream apart: a stream assigned to one variable (LRM 11.4.14), and a streaming
// concatenation as the target of an assignment (11.4.14.3, 11.4.14.4).

#include "lower/Lowerer.h"

namespace clotho::lower {

static constexpr std::string_view kStreamTooShort =
  "streaming assignment source is narrower than its target (LRM 11.4.14.3)";
static constexpr std::string_view kStreamUneven =
  "the bits left for a dynamically sized streaming target do not fill whole elements (LRM 11.4.14.4)";
static constexpr std::string_view kStreamLeftover =
  "the source of a `<<` streaming assignment has more bits than its target takes, and a `with` range in the target "
  "reads its size from the same stream; assign exactly the bits to unpack (LRM 11.4.14.4)";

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
    b.assign(slot, b.binary(T::Add, at, bits, l), l);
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
    const slang::ast::Type& ct  = t.getCanonicalType();
    const ir::Type          it  = std::get<ir::Type>(module_.pool.get(ty));
    const StorageClass      cls = storage_class(ty);
    if (when.at != hir::When::Now && (cls == StorageClass::String || cls == StorageClass::Container)) {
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
    if (ct.isUnpackedUnion()) {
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
    b.assign(slot, left, l);

    if (text) {
        const ir::Index empty = b.constant(string_value_ref(""), l);
        b.assign(lv, empty, l);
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
        const ir::Place again = src.cursor().rest.lv(b, l);
        b.assign(again, rest, l);
        fill_growing(whole, unbounded, t, src, b, l);
        b.container_copy(lv, whole, l);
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
    put_stream_operand(source, b, l);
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
        if (when.at == hir::When::Now && when.timing == nullptr) {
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
                      cv.operand().type->isFourState(),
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

// Whether `a` and `b`, each a variable or a part of one, may be the same storage. Unlike
// may_share_storage this is about the variable that holds the part, and not about the handles it is
// reached through: a property of an object or a member of an interface is a variable of its own.
bool Lowerer::may_be_one_place(const Expression& a, const Expression& b) {
    struct Holder {
        const slang::ast::Symbol* symbol    = nullptr;
        bool                      interface = false; // a member of what a virtual interface refers to

        // A static property is a variable like any other.
        bool property() const {
            const auto* p = symbol->as_if<slang::ast::ClassPropertySymbol>();
            return p != nullptr && p->lifetime != slang::ast::VariableLifetime::Static;
        }
        // Whether other names can reach it: it has a port or modport, or is one, or lies in an
        // interface and is not named through it here.
        bool exposed() const {
            const auto* variable = symbol->as_if<slang::ast::VariableSymbol>();
            if (variable == nullptr) {
                return true;
            }
            const auto* body = symbol->getParentScope()->asSymbol().as_if<slang::ast::InstanceBodySymbol>();
            const bool  in_interface =
              body != nullptr && body->getDefinition().definitionKind == slang::ast::DefinitionKind::Interface;
            return variable->getFirstPortBackref() != nullptr || (in_interface && !interface);
        }
    };
    const auto holder = [](const Expression& of) -> Holder {
        for (const Expression* e = &of;;) {
            switch (e->kind) {
                case ExpressionKind::NamedValue:
                case ExpressionKind::HierarchicalValue:
                    return { &e->as<ValueExpressionBase>().symbol };
                case ExpressionKind::ElementSelect:
                    e = &e->as<ElementSelectExpression>().value();
                    break;
                case ExpressionKind::RangeSelect:
                    e = &e->as<RangeSelectExpression>().value();
                    break;
                case ExpressionKind::Conversion:
                    e = &e->as<ConversionExpression>().operand();
                    break;
                case ExpressionKind::MemberAccess: {
                    const auto& ma = e->as<MemberAccessExpression>();
                    if (ma.value().type->getCanonicalType().isVirtualInterface()) {
                        return { &ma.member, true };
                    }
                    if (ma.member.kind == SymbolKind::ClassProperty) {
                        return { &ma.member };
                    }
                    e = &ma.value();
                    break;
                }
                default:
                    return {};
            }
        }
    };
    const Holder x = holder(a);
    const Holder y = holder(b);
    if (x.symbol == nullptr || y.symbol == nullptr || x.symbol == y.symbol) {
        return true;
    }
    const auto ref = [](const Holder& h) {
        const auto* value = h.symbol->as_if<ValueSymbol>();
        return value != nullptr && SpeculationScan::is_ref_formal(*value);
    };
    if (ref(x) || ref(y)) {
        return true;
    }
    if (x.property() && y.property()) {
        return false;
    }
    if (x.interface || y.interface) {
        const Holder& member = x.interface ? x : y;
        const Holder& other  = x.interface ? y : x;
        // Each instance has symbols of its own for the same member.
        return member.exposed() || (!other.property() && other.exposed()) ||
               (other.interface && member.symbol->name == other.symbol->name);
    }
    return !x.property() && !y.property() &&
           may_be_one_variable(x.symbol->as<ValueSymbol>(), y.symbol->as<ValueSymbol>());
}

// Whether evaluating the bounds of `range` can read what `operand` names.
bool Lowerer::range_may_read(const Expression& range, const Expression& operand) {
    if (const auto* parts = operand.as_if<slang::ast::ConcatenationExpression>()) {
        return std::ranges::any_of(parts->operands(),
                                   [&](const Expression* part) { return range_may_read(range, *part); });
    }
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
        std::ranges::any_of(reads.places, [&](const Expression* e) { return may_be_one_place(*e, operand); })) {
        return true;
    }
    static const MethodOverrides no_overrides;
    CalleeReads called = callee_reads(range, waited_props_ != nullptr ? waited_props_->overrides : no_overrides);
    std::erase_if(called.vif, [](const VifRead& read) { return !read.in_callee; }); // those are among the places
    return may_read_storage(called, operand);
}

// The operands of a streaming target, in stream order.
std::vector<Lowerer::StreamItem> Lowerer::stream_items(const StreamingConcatenationExpression& sc) {
    std::vector<StreamItem> items;
    for (const auto& stream : sc.streams()) {
        const Expression& e = unwrap_lvalue_elem(*stream.operand);
        assert(e.kind != ExpressionKind::Streaming && "slang rejects a stream in a target (LRM A.10, item 52)");
        // `{>>{a[i +: 2]}}` takes the elements that `{>>{a with [i +: 2]}}` does.
        const bool        slice = is_positional_array_slice(e);
        const Expression* range = slice ? &e : stream.withExpr;
        const Expression& whole = slice ? e.as<RangeSelectExpression>().value() : e;
        StreamItem        item{ .operand = &whole, .range = range, .checked = stream.withExpr != nullptr };
        if (range != nullptr) {
            const slang::ast::Type& ct = whole.type->getCanonicalType();
            item.shape                 = stream_shape(*ct.getArrayElementType());
            item.const_count           = const_stream_range(*range);
            item.down                  = ct.hasFixedRange() && ct.getFixedRange().left > ct.getFixedRange().right;
            for (StreamItem& before : items) {
                const bool reads = !slice && range_may_read(*range, *before.operand);
                before.read_early |= reads;
                item.sized_by_stream |= reads && (!item.const_count || item.shape.entries);
            }
        } else {
            item.shape = stream_shape(*whole.type);
        }
        items.push_back(std::move(item));
    }
    return items;
}

// Binds the operands, all before any is written (bind_target). The position of a slice is an index
// like any other; only a `with` range is evaluated later (LRM 11.4.14.4).
void Lowerer::bind_stream_items(std::span<StreamItem> items, hir::Builder& b) {
    for (StreamItem& item : items) {
        if (item.target) {
            continue;
        }
        const bool place = item.range != nullptr || is_unpacked_array(*item.operand);
        item.target      = place ? bind_place(*item.operand, b) : bind_target(*item.operand, b);
        if (item.range != nullptr && !item.checked) {
            lower_item_range(item, b, loc(*item.range));
        }
    }
}

// Adds to `layout.need` the bits of the associative arrays in what the place holds, and notes the
// first part that grows. The elements of a queue or dynamic array are replaced, so what is in them
// does not count.
void Lowerer::measure_stream_place(ir::Place               lv,
                                   ir::Ref                 ty,
                                   const slang::ast::Type& t,
                                   const StreamLayout&     layout,
                                   hir::Builder&           b,
                                   ir::SourceLoc           l) {
    using T                 = hir::Inst::Tag;
    const StreamShape shape = stream_shape(t);
    if (!shape.entries) {
        if (shape.grows) {
            note_stream_growth(stream_growth(t), layout, b, l);
        }
        return;
    }
    const slang::ast::Type& ct = t.getCanonicalType();
    const ir::Type          it = std::get<ir::Type>(module_.pool.get(ty));
    if (ct.isUnpackedStruct()) {
        const auto fields = module_.pool.struct_fields(it.fields_id);
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            const ir::Place member = b.member_select(lv, f->fieldIndex, ty, l);
            measure_stream_place(member, fields[f->fieldIndex].type, f->getType(), layout, b, l);
        }
        return;
    }
    const slang::ast::Type& et      = *ct.getArrayElementType();
    const StreamShape       elem    = stream_shape(et);
    const auto              measure = [&](ir::Place e) { measure_stream_place(e, it.element, et, layout, b, l); };
    if (it.kind != ir::Type::Kind::Assoc) {
        emit_elem_loop(lv, ty, b, l, measure);
        return;
    }
    const ir::Index entries = b.convert(b.container_size(lv, l), make_int_type(64, false), false, l);
    const ir::Index bits    = b.binary(T::Mul, entries, int_const(elem.bits, 64, b, l), l);
    layout.need.set(b.binary(T::Add, layout.need.get(b, l), bits, l), b, l);
    if (elem.entries) {
        emit_entry_loop(lv, ty, b, l, measure);
    } else if (elem.grows) {
        emit_when(b.binary(T::Ne, entries, int_const(0, 64, b, l), l), b, l, [&] {
            note_stream_growth(stream_growth(et), layout, b, l);
        });
    }
}

// Something of `growth` is met, which takes what is left if it is the first.
void Lowerer::note_stream_growth(const StreamGrowth& growth,
                                 const StreamLayout& layout,
                                 hir::Builder&       b,
                                 ir::SourceLoc       l) {
    const ir::Index none = b.binary(hir::Inst::Tag::Eq, layout.grown.get(b, l), int_const(0, 1, b, l), l);
    emit_when(none, b, l, [&] {
        layout.extra.set(int_const(growth.extra, 64, b, l), b, l);
        layout.unit.set(int_const(growth.unit, 64, b, l), b, l);
        layout.grown.set(int_const(1, 1, b, l), b, l);
    });
}

// Evaluates the range of `item`, and returns whether it is not legal.
ir::Index Lowerer::lower_item_range(StreamItem& item, hir::Builder& b, ir::SourceLoc l) {
    using T                 = hir::Inst::Tag;
    const StreamRange range = lower_stream_range(*item.range, std::get<ir::Place>(item.target->storage), b);
    const ir::Ref     wide  = make_int_type(b.type_of(range.first).width, false);
    const ir::Ref     bit1  = make_int_type(1, false);
    ir::Index         first = range.first;
    ir::Index         count = range.count;
    ir::Index         bad   = range.bad;
    if (!item.checked) {
        // A slice at an unknown position has no elements to write and still its size (LRM 7.4.5).
        const ir::Index nowhere = b.constant(module_.pool.put_int(wide, uint64_t{ 1 } << 48), l);
        first                   = b.select(range.bad, nowhere, first, l);
        count                   = int_const(*item.const_count, 64, b, l);
        bad                     = int_const(0, 1, b, l);
    } else if (!item.operand->type->getCanonicalType().hasFixedRange()) {
        // The array is resized to hold the range.
        const auto      number = [&](uint64_t v) { return b.constant(module_.pool.put_int(wide, v), l); };
        const ir::Index end    = b.binary(T::Add, first, b.convert(count, wide, false, l), l);
        const ir::Index after  = b.convert(b.binary(T::SLt, number(uint64_t{ 1 } << 31), end, l), bit1, false, l);
        bad                    = b.binary(T::Bor, bad, after, l);
    }
    item.first = make_temp_cell(wide, "stream_first");
    item.count = make_temp_cell(make_int_type(64, false), "stream_count");
    item.first.set(first, b, l);
    item.count.set(count, b, l);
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
    using T            = hir::Inst::Tag;
    const ir::Ref bit1 = make_int_type(1, false);
    for (size_t k = from; k < items.size(); ++k) {
        StreamItem&     item  = items[k];
        const ir::Index start = layout.need.get(b, l);
        // Where the operand begins, after what an operand before it takes of what is left.
        const bool      after = k > layout.first_growing;
        const ir::Index share = layout.share.get(b, l);
        const ir::Index begin =
          after ? b.binary(T::Add, start, b.select(layout.grown.get(b, l), share, int_const(0, 64, b, l), l), l)
                : start;
        const ir::Index rest = after ? b.select(layout.grown.get(b, l), int_const(0, 64, b, l), share, l) : share;

        ir::Index bad  = int_const(0, 1, b, l);
        ir::Index bits = int_const(item.shape.bits, 64, b, l);
        if (item.range != nullptr) {
            if (item.checked && !item.placed) {
                bad = lower_item_range(item, b, l);
            }
            bits = b.binary(T::Mul, item.count.get(b, l), bits, l);
        }
        layout.need.set(b.binary(T::Add, start, bits, l), b, l);
        if (item.shape.entries || item.shape.grows) {
            measure_stream_item(item, layout, b, l);
        }

        const auto try_item = [&] {
            if (!item.read_early) {
                return;
            }
            if (k >= layout.first_growing) {
                layout.late.set(b.binary(T::Bor, layout.late.get(b, l), layout.grown.get(b, l), l), b, l);
            }
            src.cursor().at.set(begin, b, l);
            src.cursor().rest.set(rest, b, l);
            b.stream_trial_begin(l);
            store_stream_item(item, src, b, l, {});
            b.stream_trial_end(l);
        };
        if (item.range == nullptr) {
            try_item();
            continue;
        }
        const ir::Index fits  = b.binary(T::ULe, layout.need.get(b, l), b.stream_length(l), l);
        const ir::Index legal = b.select(bad, int_const(0, 1, b, l), int_const(1, 1, b, l), l);
        layout.legal.set(legal, b, l);
        emit_when(b.binary(T::Band, legal, b.convert(fits, bit1, false, l), l), b, l, [&] {
            try_item();
            place_stream_items(items, k + 1, layout, src, b, l);
        });
        return;
    }
}

// measure_stream_place for one operand.
void Lowerer::measure_stream_item(const StreamItem&   item,
                                  const StreamLayout& layout,
                                  hir::Builder&       b,
                                  ir::SourceLoc       l) {
    const ir::Ref           ty = lower_type(*item.operand->type);
    const slang::ast::Type& t  = *item.operand->type;
    if (item.range == nullptr) {
        if (!item.shape.entries) {
            note_stream_growth(stream_growth(t), layout, b, l);
            return;
        }
        measure_stream_place(std::get<ir::Place>(item.target->storage), ty, t, layout, b, l);
        return;
    }
    const slang::ast::Type& et    = *t.getCanonicalType().getArrayElementType();
    const ir::Index         count = item.count.get(b, l);
    if (!item.shape.entries) {
        emit_when(b.binary(hir::Inst::Tag::Ne, count, int_const(0, 64, b, l), l), b, l, [&] {
            note_stream_growth(stream_growth(et), layout, b, l);
        });
        return;
    }
    const ir::Place array = std::get<ir::Place>(item.target->storage);
    emit_count_loop(count, b, l, [&](ir::Index offset) {
        measure_stream_place(stream_range_elem(array, ty, item.first.get(b, l), offset, item.down, b, l),
                             std::get<ir::Type>(module_.pool.get(ty)).element,
                             et,
                             layout,
                             b,
                             l);
    });
}

// Finds how many bits the operands take, what every range is and what grows, with
// place_stream_items. The operands a range can read are given their new values while it runs, wake
// nothing, and have their old ones back afterwards.
void Lowerer::try_stream_items(std::span<StreamItem> items,
                               const StreamLayout&   layout,
                               hir::Builder&         b,
                               ir::SourceLoc         l) {
    std::vector<std::pair<const AssignTarget*, ir::Place>> saved;
    for (const StreamItem& item : items) {
        if (!item.read_early) {
            continue;
        }
        const ir::Ref   ty = lower_type(*item.operand->type);
        const ir::Place old =
          storage_class(ty) == StorageClass::Aggregate ? make_canonical_agg_temp(ty, b, l) : make_arg_temp(ty, b, l);
        if (const auto* place = std::get_if<ir::Place>(&item.target->storage)) {
            emit_place_copy(old, *place, ty, b, l);
        } else {
            b.assign(old, read_target(*item.target, b, l), l);
        }
        saved.emplace_back(&*item.target, old);
    }
    layout.need.set(int_const(0, 64, b, l), b, l);
    layout.legal.set(int_const(1, 1, b, l), b, l);
    if (layout.first_growing != items.size()) {
        layout.grown.set(int_const(0, 1, b, l), b, l);
        layout.late.set(int_const(0, 1, b, l), b, l);
    }
    StreamSource src{ .from = make_stream_cursor(), .trial = true, .four = layout.four };
    place_stream_items(items, 0, layout, src, b, l);
    if (saved.empty()) {
        return;
    }
    b.stream_trial_begin(l);
    for (const auto& [target, old] : saved) {
        if (const auto* place = std::get_if<ir::Place>(&target->storage)) {
            emit_place_copy(*place, old, lower_type(*target->expr->type), b, l);
        } else {
            write_target(*target, b.load(old, l), b, l);
        }
    }
    b.stream_trial_end(l);
}

void Lowerer::store_stream_item(StreamItem& item, StreamSource& src, hir::Builder& b, ir::SourceLoc l, WriteWhen when) {
    const ir::Ref           ty = lower_type(*item.operand->type);
    const slang::ast::Type& t  = *item.operand->type;
    if (item.range != nullptr) {
        store_stream_range(item, std::get<ir::Place>(item.target->storage), ty, src, b, l, when);
    } else if (const auto* place = std::get_if<ir::Place>(&item.target->storage)) {
        fill_from_stream(*place, ty, t, src, b, l, when);
    } else {
        write_target(*item.target, next_stream_bits(src, static_cast<uint32_t>(item.shape.bits), ty, b, l), b, l, when);
    }
}

// Writes the elements of an array that a range names (LRM 11.4.14.4). A queue or dynamic array
// grows where the range needs it. An element outside the array takes its bits, which are dropped.
void Lowerer::store_stream_range(StreamItem&   item,
                                 ir::Place     lv,
                                 ir::Ref       ty,
                                 StreamSource& src,
                                 hir::Builder& b,
                                 ir::SourceLoc l,
                                 WriteWhen     when) {
    using T = hir::Inst::Tag;
    if (const ir::Ref unbounded = without_bound(ty); unbounded != ty && item.checked) {
        // The bound applies once the elements are written (LRM 7.10.5). A range that ends within
        // it is written in place.
        const ir::Ref   wide  = item.first.type;
        const uint64_t  most  = static_cast<uint64_t>(std::get<ir::Type>(module_.pool.get(ty)).left) + 1;
        const ir::Index bound = b.convert(int_const(most, 64, b, l), wide, false, l);
        const ir::Index end =
          b.binary(T::Add, item.first.get(b, l), b.convert(item.count.get(b, l), wide, false, l), l);
        const ir::Index    over  = b.binary(T::SLt, bound, end, l);
        const StreamSource start = src;
        emit_when(over, b, l, [&] {
            const ir::Place whole = make_arg_temp(unbounded, b, l);
            b.container_copy(whole, lv, l);
            store_stream_range(item, whole, unbounded, src, b, l, when);
            b.container_copy(lv, whole, l);
        });
        // A value's position is counted here, so the second form starts where the first did.
        src = start;
        emit_when(b.binary(T::Eq, over, int_const(0, 1, b, l), l), b, l, [&] {
            StreamItem within = item;
            write_stream_range(within, lv, ty, src, b, l, when);
        });
        return;
    }
    write_stream_range(item, lv, ty, src, b, l, when);
}

// store_stream_range for an array that takes the range as it is.
void Lowerer::write_stream_range(StreamItem&   item,
                                 ir::Place     lv,
                                 ir::Ref       ty,
                                 StreamSource& src,
                                 hir::Builder& b,
                                 ir::SourceLoc l,
                                 WriteWhen     when) {
    using T                            = hir::Inst::Tag;
    const ir::Type          it         = std::get<ir::Type>(module_.pool.get(ty));
    const slang::ast::Type& ct         = item.operand->type->getCanonicalType();
    const slang::ast::Type& et         = *ct.getArrayElementType();
    const ir::Ref           wide       = item.first.type;
    const auto              wide_const = [&](int64_t v) {
        const ir::Index bits = b.constant(module_.pool.put_int(make_int_type(64, false), static_cast<uint64_t>(v)), l);
        return b.convert(bits, wide, /*sign_extend=*/true, l);
    };
    const auto      first = [&] { return item.first.get(b, l); };
    const ir::Index count = item.count.get(b, l);
    const ir::Index some  = b.binary(T::Ne, count, int_const(0, 64, b, l), l);
    const ir::Index span  = b.binary(T::Sub, b.convert(count, wide, false, l), wide_const(1), l);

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
            emit_count_loop(more, b, l, [&](ir::Index) { push_stream_element(lv, ty, fresh, it.element, b, l); });
        });
    }
    if (item.checked && !src.trial && ct.hasFixedRange()) {
        const StreamRange range{ .first = first(), .count = count, .bad = ir::kNoIndex, .down = item.down };
        report_outside(range, ct, *item.range, "only the elements inside it are assigned", b, l);
    }
    const auto elem = [&](ir::Index k) { return stream_range_elem(lv, ty, first(), k, item.down, b, l); };
    const auto fill = [&](ir::Index k) { fill_from_stream(elem(k), it.element, et, src, b, l, when); };
    if (src.in_buffer() && et.isIntegral() && when.at == hir::When::Now && when.timing == nullptr) {
        if (it.kind != ir::Type::Kind::UnpackedArray) {
            // A queue or dynamic array takes its bits where its elements are.
            emit_when(some, b, l, [&] {
                const uint32_t  width = module_.pool.layout(it.element).width;
                const ir::Index at    = take_stream_elements(src.cursor(), count, width, b, l);
                b.stream_fill_run(lv, at, first(), count, !src.four, l);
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
        put_stream_operand(source, b, l);
    }
    const bool four = nested != nullptr ? is_four_state_stream(*nested) : rhs_expr.type->isFourState();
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
    const StreamShape taken = stream_shape(sc);
    const uint64_t    slice = sc.getSliceSize();
    if (!given.fixed()) {
        return false;
    }
    if (given.bits < taken.bits) {
        illegal(E(111), std::string(kStreamTooShort));
    }
    if (taken.grows && !taken.may_grow && !taken.entries && !taken.counted) {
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
           std::ranges::none_of(items, [](const StreamItem& item) { return item.read_early; });
}

// Shifts each operand out of `all`.
void Lowerer::unpack_value(ir::Index                               all,
                           std::span<StreamItem>                   items,
                           const StreamingConcatenationExpression& sc,
                           hir::Builder&                           b,
                           ir::SourceLoc                           l,
                           WriteWhen                               when) {
    const uint32_t given = b.type_of(all).width;
    const auto     taken = static_cast<uint32_t>(stream_shape(sc).bits);
    // The leftmost bits (LRM 11.4.14.3).
    ir::Index bits = given == taken ? all : b.binary(hir::Inst::Tag::Srl, all, int_const(given - taken, 32, b, l), l);
    bits           = b.convert(bits, make_int_type(taken, b.type_of(all).four_state), false, l);
    if (sc.getSliceSize() > 0) {
        bits = b.stream_reverse(bits, static_cast<uint32_t>(sc.getSliceSize()), l);
    }
    for (StreamItem& item : items) {
        if (item.checked) {
            fail_stream_if(lower_item_range(item, b, l), kBadStreamRange, item.range->sourceRange, b, l);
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
    put_stream_operand(source, b, l);
    // A value has no type of the source where the caller has assembled it.
    const auto* value = std::get_if<ir::Index>(&source.bits);
    const bool  four  = value != nullptr ? b.type_of(*value).four_state : source.type->isFourState();
    unpack_buffer(items, *target.stream, given, four, b, l, when);
}

// Distributes the stream on top of the buffers over the operands, and pops it.
//
// Every size is found first, and an error in one leaves all the operands alone (but see
// unpack_in_order). Where a size depends on another one that is found from it, find_stream_layout
// searches.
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
    const ir::Ref     u64   = make_int_type(64, false);
    const ir::Ref     bit1  = make_int_type(1, false);
    const StreamShape taken = stream_shape(sc);
    const auto        k     = [&](uint64_t v) { return int_const(v, 64, b, l); };
    const auto        slice = static_cast<uint32_t>(sc.getSliceSize());
    const auto fail = [&](ir::Index bad, std::string_view why) { fail_stream_if(bad, why, sc.sourceRange, b, l); };

    const auto growing = std::ranges::find_if(
      items, [](const StreamItem& i) { return (i.shape.grows || i.shape.may_grow) && i.const_count != 0; });
    const bool early    = std::ranges::any_of(items, [](const StreamItem& i) { return i.read_early; });
    const bool late     = std::any_of(growing, items.end(), [](const StreamItem& i) { return i.read_early; });
    const bool may_grow = growing != items.end();
    const bool computed = taken.entries || taken.counted || taken.may_grow || early;
    const bool exact = slice > 0 && std::ranges::any_of(items, [](const StreamItem& i) { return i.sized_by_stream; });
    if (early && slice > 0) {
        b.stream_undo(exact || taken.grows ? b.stream_length(l) : stream_extent(items, sc, b, l), slice, l);
    }
    if (early && !may_grow && when.at == hir::When::Now && when.timing == nullptr) {
        unpack_in_order(items, sc, exact, four, b, l);
        return;
    }
    const ir::Index len = b.stream_length(l);
    // The slices of an array at an unknown position have no elements, and still their size.
    const bool ranges = std::ranges::any_of(items, [](const StreamItem& i) { return i.range != nullptr; });

    StreamLayout layout{ .need          = make_temp_cell(u64, "stream_need"),
                         .share         = make_temp_cell(u64, "stream_share"),
                         .legal         = make_temp_cell(bit1, "stream_legal"),
                         .four          = four,
                         .first_growing = static_cast<size_t>(growing - items.begin()) };
    if (may_grow) {
        layout.grown = make_temp_cell(bit1, "stream_grown");
        layout.late  = make_temp_cell(bit1, "stream_late");
        layout.extra = make_temp_cell(u64, "stream_extra");
        layout.unit  = make_temp_cell(u64, "stream_unit");
        layout.extra.set(k(0), b, l);
        layout.unit.set(k(0), b, l);
    }
    layout.share.set(k(0), b, l);
    if (late) {
        find_stream_layout(items, layout, sc, b, l);
    } else if (computed || ranges || may_grow) {
        try_stream_items(items, layout, b, l);
    } else {
        layout.need.set(k(taken.bits), b, l);
    }
    const ir::Index need = layout.need.get(b, l);
    if (!given.fixed() || computed || ranges) {
        fail(b.binary(T::ULt, len, need, l), kStreamTooShort);
    }
    if (ranges) {
        fail(b.binary(T::Eq, layout.legal.get(b, l), int_const(0, 1, b, l), l), kBadStreamRange);
    }
    ir::Index used = need;
    if (may_grow) {
        const ir::Index grown = layout.grown.get(b, l);
        const ir::Index rest  = b.select(grown, b.binary(T::Sub, len, need, l), k(0), l);
        fail(stream_misfit(rest, layout.extra.get(b, l), layout.unit.get(b, l), b, l), kStreamUneven);
        layout.share.set(rest, b, l);
        used = b.select(grown, len, need, l);
    }
    if (exact) {
        fail(b.binary(T::Ne, len, used, l), kStreamLeftover);
    }
    if (slice > 0 && !early) {
        b.stream_undo(used, slice, l);
    }
    StreamSource src{ .from = make_stream_cursor(), .four = four };
    src.cursor().at.set(k(0), b, l);
    src.cursor().rest.set(layout.share.get(b, l), b, l);
    for (StreamItem& item : items) {
        store_stream_item(item, src, b, l, when);
    }
    b.stream_end(l);
}

// How many bits of the source the operands of a `<<` target take, where no range reads how many:
// all of them if something grows.
ir::Index Lowerer::stream_extent(std::span<StreamItem>                   items,
                                 const StreamingConcatenationExpression& sc,
                                 hir::Builder&                           b,
                                 ir::SourceLoc                           l) {
    using T              = hir::Inst::Tag;
    const ir::Ref u64    = make_int_type(64, false);
    const bool    grower = stream_shape(sc).may_grow;
    StreamLayout  layout{ .need = make_temp_cell(u64, "stream_need"), .share = {}, .legal = {}, .first_growing = 0 };
    if (grower) {
        layout.grown = make_temp_cell(make_int_type(1, false), "stream_grown");
        layout.extra = make_temp_cell(u64, "stream_extra");
        layout.unit  = make_temp_cell(u64, "stream_unit");
        layout.grown.set(int_const(0, 1, b, l), b, l);
    }
    layout.need.set(int_const(0, 64, b, l), b, l);
    for (StreamItem& item : items) {
        ir::Index bits = int_const(item.shape.bits, 64, b, l);
        if (item.range != nullptr) {
            // The position alone may read the stream, and is evaluated in its turn.
            const bool measured = !item.const_count || item.shape.entries;
            if (item.checked && measured) {
                fail_stream_if(lower_item_range(item, b, l), kBadStreamRange, item.range->sourceRange, b, l);
                item.placed = true;
            }
            const ir::Index count = measured ? item.count.get(b, l) : int_const(*item.const_count, 64, b, l);
            bits                  = b.binary(T::Mul, count, bits, l);
            if (!measured && item.shape.grows && *item.const_count != 0) {
                note_stream_growth(
                  stream_growth(*item.operand->type->getCanonicalType().getArrayElementType()), layout, b, l);
            } else if (measured && item.shape.grows && !item.shape.entries) {
                measure_stream_item(item, layout, b, l);
            }
        }
        layout.need.set(b.binary(T::Add, layout.need.get(b, l), bits, l), b, l);
        if (item.shape.entries) {
            measure_stream_item(item, layout, b, l);
        }
    }
    const ir::Index len  = b.stream_length(l);
    const ir::Index need = layout.need.get(b, l);
    fail_stream_if(b.binary(T::ULt, len, need, l), kStreamTooShort, sc.sourceRange, b, l);
    return grower ? b.select(layout.grown.get(b, l), len, need, l) : need;
}

// Assigns the operands one after another, and evaluates each range when those before it have their
// new values (LRM 11.4.14.4). No operand takes what the others leave, so no size has to be known
// before its turn. An error leaves the operands before it assigned. If `exact`, it is an error for
// the operands to leave bits of the stream.
void Lowerer::unpack_in_order(std::span<StreamItem>                   items,
                              const StreamingConcatenationExpression& sc,
                              bool                                    exact,
                              bool                                    four,
                              hir::Builder&                           b,
                              ir::SourceLoc                           l) {
    using T                = hir::Inst::Tag;
    const ir::Ref   u64    = make_int_type(64, false);
    const ir::Index len    = b.stream_length(l);
    const auto      expect = [&](ir::Index bits) {
        fail_stream_if(b.binary(T::ULt, len, bits, l), kStreamTooShort, sc.sourceRange, b, l);
    };
    // The bits of the operands to come, as far as the types and constant ranges give them.
    uint64_t later = stream_shape(sc).bits;
    expect(int_const(later, 64, b, l));
    const StreamLayout layout{ .need          = make_temp_cell(u64, "stream_need"),
                               .share         = {},
                               .legal         = {},
                               .four          = four,
                               .first_growing = items.size() };
    StreamSource       src{ .from = make_stream_cursor(), .four = four };
    src.cursor().at.set(int_const(0, 64, b, l), b, l);
    src.cursor().rest.set(int_const(0, 64, b, l), b, l);
    for (StreamItem& item : items) {
        later -= item.shape.bits * (item.range != nullptr ? item.const_count.value_or(0) : 1);
        if (item.checked && !item.placed) {
            fail_stream_if(lower_item_range(item, b, l), kBadStreamRange, item.range->sourceRange, b, l);
        }
        if (item.range != nullptr || item.shape.entries) {
            const ir::Index one  = int_const(item.shape.bits, 64, b, l);
            const ir::Index bits = item.range != nullptr ? b.binary(T::Mul, item.count.get(b, l), one, l) : one;
            layout.need.set(b.binary(T::Add, src.cursor().at.get(b, l), bits, l), b, l);
            if (item.shape.entries) {
                measure_stream_item(item, layout, b, l);
            }
            expect(b.binary(T::Add, layout.need.get(b, l), int_const(later, 64, b, l), l));
        }
        store_stream_item(item, src, b, l, {});
    }
    if (exact) {
        fail_stream_if(b.binary(T::ULt, src.cursor().at.get(b, l), len, l), kStreamLeftover, sc.sourceRange, b, l);
    }
    b.stream_end(l);
}

// Finds the sizes where a range after an operand that grows reads what that one moves. The operand
// takes the most that leaves the others what they need (docs/LRM_NOTES.md). Each size is tried, so
// a range is evaluated once for each.
void Lowerer::find_stream_layout(std::span<StreamItem>                   items,
                                 const StreamLayout&                     layout,
                                 const StreamingConcatenationExpression& sc,
                                 hir::Builder&                           b,
                                 ir::SourceLoc                           l) {
    using T            = hir::Inst::Tag;
    const ir::Ref bit1 = make_int_type(1, false);
    const auto    k    = [&](uint64_t v) { return int_const(v, 64, b, l); };
    const auto    flag = [&](bool v) { return int_const(v ? 1 : 0, 1, b, l); };
    const auto    both = [&](ir::Index x, ir::Index y) {
        return b.binary(T::Band, b.convert(x, bit1, false, l), b.convert(y, bit1, false, l), l);
    };
    const auto either = [&](ir::Index x, ir::Index y) {
        return b.binary(T::Bor, b.convert(x, bit1, false, l), b.convert(y, bit1, false, l), l);
    };
    const auto      no  = [&](ir::Index x) { return b.binary(T::Eq, b.convert(x, bit1, false, l), flag(false), l); };
    const ir::Index len = b.stream_length(l);
    // The operands without a range take the same bits whatever is unpacked.
    layout.need.set(k(stream_shape(sc).bits), b, l);
    layout.grown.set(flag(false), b, l);
    for (const StreamItem& item : items) {
        if (item.range == nullptr && item.shape.entries) {
            measure_stream_item(item, layout, b, l);
        }
    }
    const ir::Index least = layout.need.get(b, l);
    fail_stream_if(b.binary(T::ULt, len, least, l), kStreamTooShort, sc.sourceRange, b, l);

    const TempCell first = make_temp_cell(bit1, "stream_first_try");
    const TempCell more  = make_temp_cell(bit1, "stream_more");
    const TempCell found = make_temp_cell(bit1, "stream_found");
    first.set(flag(true), b, l);
    more.set(flag(true), b, l);
    found.set(flag(false), b, l);

    b.open_region();
    const ir::Index      pred = more.get(b, l);
    const ir::ExtraSlice cond = b.close_region();

    // What the operands need depends on the share only if one that the share moves is read. The
    // first try has a share of none and finds what grows, and the largest share is tried next.
    b.open_region();
    try_stream_items(items, layout, b, l);
    const ir::Index need  = layout.need.get(b, l);
    const ir::Index end   = b.binary(T::Add, need, layout.share.get(b, l), l);
    const ir::Index fills = both(no(first.get(b, l)), b.binary(T::Eq, end, len, l));
    const ir::Index fits  = b.convert(b.binary(T::ULe, need, len, l), bit1, false, l);
    const ir::Index moved = both(layout.grown.get(b, l), layout.late.get(b, l));
    found.set(both(b.select(moved, fills, fits, l), layout.legal.get(b, l)), b, l);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Index again = first.get(b, l);
    const ir::Index share = layout.share.get(b, l);
    const ir::Index extra = layout.extra.get(b, l);
    const ir::Index none  = b.binary(T::Eq, layout.unit.get(b, l), k(0), l);
    const ir::Index unit  = b.select(none, k(1), layout.unit.get(b, l), l);
    const ir::Index spare = b.binary(T::Sub, len, least, l);
    const ir::Index units = b.binary(T::Mul, b.binary(T::UDiv, b.binary(T::Sub, spare, extra, l), unit, l), unit, l);
    const ir::Index top   = b.select(b.binary(T::ULt, spare, extra, l), k(0), b.binary(T::Add, extra, units, l), l);
    const ir::Index less =
      b.select(b.binary(T::ULt, share, b.binary(T::Add, extra, unit, l), l), k(0), b.binary(T::Sub, share, unit, l), l);
    layout.share.set(b.select(layout.grown.get(b, l), b.select(again, top, less, l), k(0), l), b, l);
    const ir::Index smaller =
      both(both(layout.grown.get(b, l), layout.late.get(b, l)), either(again, b.binary(T::Ne, share, k(0), l)));
    more.set(both(smaller, no(found.get(b, l))), b, l);
    first.set(flag(false), b, l);
    const ir::ExtraSlice step = b.close_region();
    b.loop(cond, pred, body, step, /*bottom_test=*/false, l);

    fail_stream_if(no(found.get(b, l)),
                   "no number of bits of the streaming assignment source is what the `with` ranges in its "
                   "target ask for (LRM 11.4.14.3, 11.4.14.4)",
                   sc.sourceRange,
                   b,
                   l);
}

} // namespace clotho::lower
