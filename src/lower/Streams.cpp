// Streaming concatenations: pack (LRM 11.4.14.1, 11.4.14.2). Taking a stream apart is in
// StreamUnpack.cpp.

#include "lower/Lowerer.h"

namespace clotho::lower {

// Whether an expression is a whole unpacked aggregate (fixed array / unpacked
// struct) used as a bitstream operand — it has no flat load, so it serializes
// to a concatenation of its leaf bits (LRM 11.4.14 / §11.2.2).
bool Lowerer::is_agg_bitstream_operand(const Expression& e) const {
    return is_agg_abi_type(*e.type);
}

const slang::ast::Type& Lowerer::first_union_member(const slang::ast::Type& ct) {
    const auto& members = static_cast<const Scope&>(ct.as<slang::ast::UnpackedUnionType>());
    return members.membersOfType<FieldSymbol>().begin()->getType();
}

// Whether `ct` is an unpacked union that a stream takes the first member of. It takes no tagged one
// (LRM 11.4.14.1), and an object can hold any.
bool Lowerer::is_streamed_union(const slang::ast::Type& ct) {
    return ct.isUnpackedUnion() && !ct.isTaggedUnion() && !first_union_member(ct).isFloating();
}

// The bits of an unpacked union that are in a stream. Every member is at its least significant
// end (lower_type).
ir::Place Lowerer::union_stream_bits(ir::Place lv, const slang::ast::Type& ct, hir::Builder& b, ir::SourceLoc l) {
    return b.part_select(lv, first_union_member(ct).getBitWidth() - 1, 0, l);
}

// What a stream takes from an unpacked union: the value of its first member (LRM 11.4.14.1).
ir::Index Lowerer::union_stream_value(ir::Place lv, const slang::ast::Type& ct, hir::Builder& b, ir::SourceLoc l) {
    return b.convert(b.load(union_stream_bits(lv, ct, b, l), l), lower_type(first_union_member(ct)), false, l);
}

Lowerer::StreamShape Lowerer::stream_shape(const slang::ast::Type& t) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (ct.isIntegral()) {
        return { .bits = ct.getBitWidth(), .written = true, .terms = 1 };
    }
    if (ct.isString()) {
        return { .grows = true, .written = true };
    }
    if (ct.isClass()) {
        return { .may_grow = true, .held = true, .objects = true };
    }
    if (ct.isUnpackedArray() && !ct.hasFixedRange()) {
        // An associative array is never resized (docs/LRM_NOTES.md), and neither is an array whose
        // new elements would take no bits, as handles do not: an unpack makes no objects (LRM
        // 11.4.14.3). A string in an element can still take what is left.
        const StreamShape elem = stream_shape(*ct.getArrayElementType());
        if (!elem.written && !elem.objects) {
            return { .skipped = true };
        }
        const bool grows = elem.written && !ct.isAssociativeArray() && (elem.bits != 0 || elem.grows);
        return { .grows    = grows,
                 .may_grow = !grows && (elem.grows || elem.may_grow),
                 .held     = !grows || elem.objects,
                 .objects  = elem.objects,
                 .written  = elem.written,
                 .skipped  = elem.skipped };
    }
    if (ct.isUnpackedArray()) {
        StreamShape shape = stream_shape(*ct.getArrayElementType());
        shape.bits *= ct.getFixedRange().width();
        shape.terms *= ct.getFixedRange().width();
        return shape;
    }
    if (is_streamed_union(ct)) {
        return stream_shape(first_union_member(ct));
    }
    if (ct.isUnpackedStruct()) {
        StreamShape shape;
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            shape += stream_shape(f->getType());
        }
        return shape;
    }
    // A member that cannot be streamed, of an object (put_stream_place).
    return { .skipped = true };
}

bool Lowerer::bits_always_there(const Expression& e) {
    if (const auto* stream = e.as_if<StreamingConcatenationExpression>()) {
        return std::ranges::none_of(stream->streams(), [](const auto& s) {
            return s.withExpr != nullptr ||
                   (s.operand->kind != ExpressionKind::Streaming && streams_objects(*s.operand->type));
        });
    }
    const auto& cast = e.as<ConversionExpression>();
    if (cast.conversionKind != ConversionKind::BitstreamCast) {
        return true;
    }
    const Expression& from  = cast.operand();
    const auto*       bits  = from.as_if<StreamingConcatenationExpression>();
    const bool        fixed = bits != nullptr ? bits->isFixedSize() : stream_shape(*from.type).fixed();
    return fixed && stream_shape(*cast.type).fixed();
}

Lowerer::StreamShape Lowerer::stream_range_shape(StreamShape element, std::optional<uint64_t> count) {
    element.bits *= count.value_or(0);
    element.terms *= count.value_or(0);
    element.counted = !count;
    element.may_grow |= element.grows;
    element.grows = false; // where the range is empty
    element.held &= count != 0;
    return element;
}

Lowerer::StreamShape Lowerer::stream_shape(const StreamingConcatenationExpression& sc) {
    StreamShape shape;
    for (const auto& stream : sc.streams()) {
        const Expression& e = *stream.operand;
        StreamShape       part;
        if (e.kind == ExpressionKind::Streaming) {
            part = stream_shape(e.as<StreamingConcatenationExpression>());
        } else if (stream.withExpr != nullptr) {
            part = stream_range_shape(stream_shape(*e.type->getCanonicalType().getArrayElementType()),
                                      const_stream_range(*stream.withExpr));
        } else {
            part = stream_shape(*e.type);
        }
        shape += part;
    }
    shape.terms += stream_reversal_terms(shape.bits, sc.getSliceSize());
    shape.splits_bytes |= sc.getSliceSize() % 8 != 0;
    return shape;
}

namespace {

// The array a `with` range selects from.
const Expression& stream_range_array(const Expression& range) {
    return range.kind == ExpressionKind::ElementSelect ? range.as<ElementSelectExpression>().value()
                                                       : range.as<RangeSelectExpression>().value();
}

} // namespace

bool is_descending(const slang::ast::Type& array) {
    const slang::ast::Type& ct = array.getCanonicalType();
    return ct.hasFixedRange() && ct.getFixedRange().left > ct.getFixedRange().right;
}

std::optional<uint64_t> Lowerer::const_stream_range(const Expression& range) {
    if (range.kind == ExpressionKind::ElementSelect) {
        return 1;
    }
    const auto&                  rs    = range.as<RangeSelectExpression>();
    const std::optional<int32_t> right = try_const_int(rs.right());
    if (!right) {
        return std::nullopt;
    }
    if (rs.getSelectionKind() != RangeSelectionKind::Simple) {
        return *right >= 0 ? std::optional<uint64_t>(static_cast<uint64_t>(*right)) : std::nullopt;
    }
    const std::optional<int32_t> left = try_const_int(rs.left());
    if (!left) {
        return std::nullopt;
    }
    const bool    down  = is_descending(*rs.value().type);
    const int64_t count = (down ? int64_t{ *left } - *right : int64_t{ *right } - *left) + 1;
    return static_cast<uint64_t>(std::max<int64_t>(count, 0)); // reversed bounds select nothing
}

ir::Index Lowerer::lower_stream_bound(const Expression& bound, const StreamBounds& bounds, hir::Builder& b) {
    const Expression&             whole = stream_range_array(bounds.range);
    std::optional<QueueDollarCtx> dollar;
    if (is_queue(whole)) {
        dollar = QueueDollarCtx{ .src = bounds.array, .qty = lower_type(*whole.type), .count = {}, .in_range = &whole };
    }
    return lower_select_bound(bound, dollar, b, loc(bounds.range));
}

ir::Index Lowerer::stream_left_bound(StreamBounds& bounds, hir::Builder& b) {
    if (bounds.left == ir::kNoIndex) {
        const auto* select = bounds.range.as_if<ElementSelectExpression>();
        bounds.left        = lower_stream_bound(
          select != nullptr ? select->selector() : bounds.range.as<RangeSelectExpression>().left(), bounds, b);
    }
    return bounds.left;
}

// Evaluates `m` of `[p +: m]` and `[p -: m]`, both bounds of `[a:b]`, and nothing of `[i]`. A range
// that selects nothing is legal. A negative count and an unknown bound are not (docs/LRM_NOTES.md).
Lowerer::StreamCount Lowerer::lower_stream_count(StreamBounds& bounds, hir::Builder& b) {
    using T                = hir::Inst::Tag;
    const ir::SourceLoc l  = loc(bounds.range);
    const auto*         rs = bounds.range.as_if<RangeSelectExpression>();
    if (rs == nullptr) {
        return { .count = int_const(1, 64, b, l), .bad = int_const(0, 1, b, l) };
    }
    const bool      simple = rs->getSelectionKind() == RangeSelectionKind::Simple;
    const ir::Index left   = simple ? stream_left_bound(bounds, b) : ir::kNoIndex;
    bounds.right           = lower_stream_bound(rs->right(), bounds, b);
    const ir::Index span   = select_span(*rs, is_descending(*rs->value().type), left, bounds.right, b);
    // Wide enough for the number of elements and for 2^32.
    const uint32_t  wide     = std::max(b.type_of(span).width, 64u) + 1;
    const ir::Index distance = b.convert(span, make_int_type(wide, b.type_of(span).four_state), true, l);
    const uint32_t  width    = b.type_of(distance).width;
    const ir::Ref   two      = make_int_type(width, false);
    const ir::Ref   u64      = make_int_type(64, false);
    const ir::Ref   bit1     = make_int_type(1, false);
    const auto      number   = [&](uint64_t v) { return b.constant(module_.pool.put_int(two, v), l); };
    const ir::Index unknown  = b.unary(T::IsUnknown, distance, l);
    const ir::Index size     = b.binary(T::Add, b.convert(distance, two, true, l), number(1), l);
    const ir::Index negative = b.convert(b.binary(T::SLt, size, number(0), l), bit1, false, l);
    // No array has this many elements.
    const ir::Index large  = b.binary(T::SLt, number(uint64_t{ 1 } << 32), size, l);
    const auto      either = [&](ir::Index x, ir::Index y) { return b.binary(T::Bor, x, y, l); };
    ir::Index       bad    = either(b.convert(unknown, bit1, false, l), b.convert(large, bit1, false, l));
    if (!simple) {
        bad = either(bad, negative); // reversed bounds select nothing, but no count is negative
    }
    const ir::Index none = either(bad, negative);
    const ir::Index count =
      b.select(none, b.constant(module_.pool.put_int(u64, 0), l), b.convert(size, u64, false, l), l);
    return { .count = count, .bad = bad };
}

// A bound of the position that is unknown, and an index below 0 of a queue or dynamic array, are not
// legal.
Lowerer::StreamRange Lowerer::place_stream_range(StreamBounds& bounds, const StreamCount& count, hir::Builder& b) {
    using T                       = hir::Inst::Tag;
    const ir::SourceLoc     l     = loc(bounds.range);
    const slang::ast::Type& array = *stream_range_array(bounds.range).type;
    const bool              down  = is_descending(array);
    ir::Index               at    = stream_left_bound(bounds, b);
    if (const auto* rs = bounds.range.as_if<RangeSelectExpression>()) {
        assert(bounds.right != ir::kNoIndex && "lower_stream_count comes first");
        const auto [from, to] = select_ends(*rs, at, bounds.right, b);
        // A descending array is streamed from the high index down.
        at = rs->getSelectionKind() != RangeSelectionKind::Simple && down ? to : from;
    }
    const uint32_t  width   = std::max(b.type_of(at).width, 64u) + 1;
    const ir::Ref   two     = make_int_type(width, false);
    const ir::Ref   bit1    = make_int_type(1, false);
    const ir::Index wide    = b.convert(at, make_int_type(width, b.type_of(at).four_state), true, l);
    const ir::Index first   = b.convert(wide, two, true, l);
    const ir::Index unknown = b.binary(T::Bor, count.bad, b.convert(b.unary(T::IsUnknown, wide, l), bit1, false, l), l);
    ir::Index       bad     = unknown;
    if (!array.getCanonicalType().hasFixedRange()) {
        // Every element selected has an index that such an array can have.
        const ir::Index zero  = b.constant(module_.pool.put_int(two, 0), l);
        const ir::Index below = b.convert(b.binary(T::SLt, first, zero, l), bit1, false, l);
        const ir::Index some  = b.binary(T::Ne, count.count, int_const(0, 64, b, l), l);
        bad                   = b.binary(T::Bor, bad, b.binary(T::Band, below, some, l), l);
    }
    return { .first   = first,
             .count   = b.select(bad, int_const(0, 64, b, l), count.count, l),
             .bad     = bad,
             .unknown = unknown,
             .down    = down };
}

Lowerer::StreamRange Lowerer::lower_stream_range(const Expression& range, ir::Place array, hir::Builder& b) {
    StreamBounds bounds{ .range = range, .array = array };
    stream_left_bound(bounds, b);
    const StreamCount count = lower_stream_count(bounds, b);
    return place_stream_range(bounds, count, b);
}

// Reports a range that selects elements which a fixed-size array does not have, and goes on (LRM
// 11.4.14.4).
void Lowerer::report_outside(const StreamRange&      r,
                             const slang::ast::Type& array,
                             const Expression&       range,
                             std::string_view        effect,
                             hir::Builder&           b,
                             ir::SourceLoc           l) {
    using T                = hir::Inst::Tag;
    const auto    bounds   = array.getCanonicalType().getFixedRange();
    const ir::Ref wide     = make_int_type(b.type_of(r.first).width, false);
    const auto    constant = [&](int64_t v) {
        const ir::Index bits = b.constant(module_.pool.put_int(make_int_type(64, false), static_cast<uint64_t>(v)), l);
        return b.convert(bits, wide, /*sign_extend=*/true, l);
    };
    const ir::Index span = b.binary(T::Sub, b.convert(r.count, wide, false, l), constant(1), l);
    const ir::Index last = b.binary(r.down ? T::Sub : T::Add, r.first, span, l);
    const ir::Index low  = r.down ? last : r.first;
    const ir::Index high = r.down ? r.first : last;
    const ir::Index out  = b.binary(T::Bor,
                                    b.binary(T::SLt, low, constant(bounds.lower()), l),
                                    b.binary(T::SLt, constant(bounds.upper()), high, l),
                                    l);
    const ir::Index some = b.binary(T::Ne, r.count, int_const(0, 64, b, l), l);
    emit_when(
      b.binary(T::Band, some, out, l),
      b,
      l,
      [&] {
          emit_report(b,
                      static_cast<uint32_t>(ir::Severity::Error),
                      banner_at(range.sourceRange.start()),
                      "the range of a streaming `with` is partly outside the array, and " + std::string(effect) +
                        " (LRM 11.4.14.4)",
                      {},
                      l,
                      /*defer=*/0,
                      ir::FaultKind::NoElement);
      },
      /*unlikely=*/true);
}

// The range of a source operand. One that is not legal ends the simulation.
Lowerer::StreamRange Lowerer::lower_legal_range(const Expression& range, ir::Place array, hir::Builder& b) {
    const ir::SourceLoc l = loc(range);
    const StreamRange   r = lower_stream_range(range, array, b);
    fail_stream_if(r.bad, kBadStreamRange, range.sourceRange, b, l);
    const slang::ast::Type& type = *stream_range_array(range).type;
    if (type.getCanonicalType().hasFixedRange()) {
        report_outside(r, type, range, "the elements outside it have the default value", b, l);
    }
    return r;
}

// The element `offset`, a 64-bit value, after the one at index `first` in stream order.
ir::Place Lowerer::stream_range_elem(ir::Place     array,
                                     ir::Ref       array_ty,
                                     ir::Index     first,
                                     ir::Index     offset,
                                     bool          down,
                                     hir::Builder& b,
                                     ir::SourceLoc l) {
    const ir::Ref   wide = make_int_type(b.type_of(first).width, false);
    const ir::Index at   = b.convert(offset, wide, false, l);
    return b.elem_select(array, b.binary(down ? hir::Inst::Tag::Sub : hir::Inst::Tag::Add, first, at, l), array_ty, l);
}

// Serialize what a place holds to a packed bit-value: a left-to-right concatenation of its leaf
// values (declaration / declared-range order, first element/field at the MSB, per LRM 11.4.14.2 /
// 7.2.1). Its type has a fixed size.
ir::Index Lowerer::serialize_place(ir::Place lv, const slang::ast::Type& t, hir::Builder& b, ir::SourceLoc l) {
    const slang::ast::Type& ct = t.getCanonicalType();
    const ir::Ref           ty = lower_type(t);
    std::vector<ir::Index>  parts;
    if (is_streamed_union(ct)) {
        return union_stream_value(lv, ct, b, l);
    }
    if (ct.isUnpackedArray()) {
        const ir::Type at = std::get<ir::Type>(module_.pool.get(ty));
        for (uint32_t k = 0; k < ct.getFixedRange().width(); ++k) {
            const ir::Place elem = b.elem_select(lv, elem_coord_const(at, k, b, l), ty, l);
            parts.push_back(serialize_place(elem, *ct.getArrayElementType(), b, l));
        }
    } else if (ct.isUnpackedStruct()) {
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            if (stream_shape(f->getType()).bits != 0) {
                parts.push_back(serialize_place(b.member_select(lv, f->fieldIndex, ty, l), f->getType(), b, l));
            }
        }
    } else {
        return b.load(lv, l);
    }
    return parts.size() == 1 ? parts[0] : b.concat(parts, l);
}

// Lower a fixed-width RHS streaming concatenation (LRM §11.4.14).
// `>>` (sliceSize==0): plain left-to-right concat, no reorder.
// `<<` (sliceSize>0): concatenate, then reverse the order of sliceSize-bit
// blocks (rightmost block becomes the MSB of the result).
ir::Index Lowerer::lower_streaming_concat(const StreamingConcatenationExpression& sc,
                                          ir::Ref                                 target_ty,
                                          hir::Builder&                           b,
                                          ir::SourceLoc                           l) {
    const StreamShape shape = stream_shape(sc);
    if (!shape.fixed() || !inline_stream(shape.bits, shape.terms, shape.splits_bytes)) {
        return stream_to_fixed(sc, target_ty, b, l);
    }
    check_stream_width(sc, module_.pool.layout(target_ty).width, b, l);

    // Build the generic stream: concatenate operands left-to-right.
    // A nested streaming concat has void type (slang creates it with getVoidType()),
    // so detect it and supply the concrete target type derived from bitstream width.
    const bool             is_four_outer = module_.pool.layout(target_ty).domain == ir::Domain::Four;
    std::vector<ir::Index> parts;
    each_stream_operand(
      sc,
      b,
      [&](const StreamingConcatenationExpression& inner) {
          const auto bits = static_cast<uint32_t>(stream_shape(inner).bits);
          if (bits != 0) {
              parts.push_back(lower_streaming_concat(inner, make_int_type(bits, is_four_outer), b, l));
          }
      },
      [&](const StreamOperand& operand) { parts.push_back(stream_operand_bits(operand, b, l)); },
      [&](const StreamOperand& array, const StreamRange& range, const Expression& bounds) {
          const slang::ast::Type& elem = *array.type->getCanonicalType().getArrayElementType();
          for (uint64_t k = 0; k < *const_stream_range(bounds) && stream_shape(elem).bits != 0; ++k) {
              const ir::Index at = int_const(k, 64, b, l);
              const ir::Place place =
                stream_range_elem(array.place(), lower_type(*array.type), range.first, at, range.down, b, l);
              parts.push_back(serialize_place(place, elem, b, l));
          }
      });
    ir::Index raw = parts.size() == 1 ? parts[0] : b.concat(parts, l);

    const uint64_t W = shape.bits;
    const uint64_t S = sc.getSliceSize();

    // sliceSize > 0: '<<' — reverse the order of the stream's S-bit blocks
    // (block i covers bits [min((i+1)*S,W)-1 : i*S]; block 0, the
    // rightmost, lands at the MSB). One StreamReverse node; the backend
    // owns the per-plane block permutation.
    if (S > 0) {
        raw = b.stream_reverse(raw, static_cast<uint32_t>(S), l);
    }

    // Widen if the target is wider than the stream (LRM §11.4.14: zero-fill
    // on the right, i.e. stream occupies the MSBs of the result).
    const uint32_t target_w = module_.pool.layout(target_ty).width;
    if (target_w > static_cast<uint32_t>(W)) {
        const uint32_t         pad      = target_w - static_cast<uint32_t>(W);
        const bool             is_four  = module_.pool.layout(target_ty).domain == ir::Domain::Four;
        const ir::Ref          pad_ty   = make_int_type(pad, is_four);
        const ir::Index        zero_pad = b.constant(module_.pool.put_int(pad_ty, 0), l);
        std::vector<ir::Index> widened  = { raw, zero_pad };
        raw                             = b.concat(widened, l);
    }

    return b.convert(raw, target_ty, false, l);
}

// Whether the bits of a value of type `t` can be x or z. An object can hold any members.
bool Lowerer::is_four_state_operand(const slang::ast::Type& t) {
    return t.isFourState() || stream_shape(t).objects;
}

// A stream is 4-state if any operand is, at any depth of nesting (LRM 11.4.14). slang types a
// nested stream as void, so its operands are asked.
bool Lowerer::is_four_state_stream(const StreamingConcatenationExpression& sc) {
    return std::ranges::any_of(sc.streams(), [](const auto& stream) {
        const Expression& e = *stream.operand;
        return e.kind == ExpressionKind::Streaming
                 ? is_four_state_stream(e.template as<StreamingConcatenationExpression>())
                 : is_four_state_operand(*e.type);
    });
}

// Whether a value of type `t`, of a fixed size, has a member that cannot be x or z.
static bool holds_two_state(const slang::ast::Type& t) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (ct.isUnpackedArray()) {
        return holds_two_state(*ct.getArrayElementType());
    }
    if (ct.isUnpackedStruct()) {
        return std::ranges::any_of(ct.as<slang::ast::UnpackedStructType>().fields,
                                   [](const FieldSymbol* f) { return holds_two_state(f->getType()); });
    }
    return !ct.isFourState();
}

// One operand that is no stream itself, evaluated.
Lowerer::StreamOperand Lowerer::stream_operand(const Expression& e, hir::Builder& b) {
    const StreamShape shape = stream_shape(*e.type);
    if (e.type->isIntegral() || is_string_expr(e)) {
        // A packed variable is read where it is stored.
        if (e.kind == ExpressionKind::NamedValue && e.type->isIntegral() &&
            e.as<slang::ast::NamedValueExpression>().symbol.kind == SymbolKind::Variable) {
            return { .bits = lower_lvalue(e, b, Access::Read), .type = e.type };
        }
        return { .bits = lower_expr(e, b), .type = e.type };
    }
    if (e.type->isClass()) {
        // A cast to a base class can change which members count (ObjectWalk::by_handle).
        const ir::Place handle = make_arg_temp(lower_type(*e.type), b, loc(e));
        b.assign(handle, lower_expr(e, b), loc(e));
        return with_copies({ .bits = handle, .type = e.type }, b, loc(e));
    }
    const Expression& u = unwrap_conversion(e);
    if (const auto* cast = u.as_if<ConversionExpression>()) {
        const Expression& from = cast->operand();
        // Between types of fixed size, a cast keeps the bits as they are unless it drops x and z.
        if (from.kind != ExpressionKind::Streaming && shape.fixed() && stream_shape(*from.type).fixed() &&
            (!from.type->isFourState() || !holds_two_state(*u.type))) {
            return stream_operand(from, b);
        }
        const Checked<ir::Place> built = regrouped_place(*cast, b);
        return { .bits = built.value, .type = u.type, .fits = built.fits };
    }
    if (const slang::ast::Type& ct = u.type->getCanonicalType(); is_streamed_union(ct)) {
        const slang::ast::Type& member = first_union_member(ct);
        return { .bits = b.convert(lower_expr(u, b), lower_type(member), false, loc(u)), .type = &member };
    }
    const Checked<ir::Place> place = lower_agg_eq_operand(u, b);
    return with_copies({ .bits = place.value, .type = u.type, .fits = place.fits }, b, loc(u));
}

// The bits of an operand whose type has a fixed size.
ir::Index Lowerer::stream_operand_bits(const StreamOperand& operand, hir::Builder& b, ir::SourceLoc l) {
    if (const auto* value = std::get_if<ir::Index>(&operand.bits)) {
        return *value;
    }
    return serialize_place(operand.place(), *operand.type, b, l);
}

// Calls `leaf` with the place and types of each integral value, string, class handle and value that
// cannot be streamed that what the place `lv`, of IR type `ty`, holds gives a stream, in stream order (LRM 11.4.14.1):
// the elements of an array from its left bound, or in index order, and the members of a struct in declaration order.
// `array` can take a fixed array, queue or dynamic array of integral elements whole, by returning true.
template<typename Leaf, typename Array>
void Lowerer::walk_stream_place(ir::Place               lv,
                                ir::Ref                 ty,
                                const slang::ast::Type& t,
                                hir::Builder&           b,
                                ir::SourceLoc           l,
                                const Leaf&             leaf,
                                const Array&            array) {
    const slang::ast::Type& ct    = t.getCanonicalType();
    const ir::Type          it    = std::get<ir::Type>(module_.pool.get(ty));
    const StreamShape       shape = stream_shape(ct);
    if (!shape.written && !shape.objects) {
        leaf(lv, ty, ct); // reported once for all that is in it
    } else if (is_streamed_union(ct)) {
        // A leaf is a variable, and not a part of one.
        const ir::Ref   member = lower_type(first_union_member(ct));
        const ir::Place value  = make_arg_temp(member, b, l);
        b.assign(value, union_stream_value(lv, ct, b, l), l);
        leaf(value, member, first_union_member(ct));
    } else if (ct.isUnpackedArray()) {
        const slang::ast::Type& et = *ct.getArrayElementType();
        const auto each = [&](ir::Place elem) { walk_stream_place(elem, it.element, et, b, l, leaf, array); };
        if (it.kind == ir::Type::Kind::Assoc) {
            emit_entry_loop(lv, ty, b, l, each);
        } else if (!et.isIntegral() || !array(lv)) {
            emit_elem_loop(lv, ty, b, l, each);
        }
    } else if (ct.isUnpackedStruct()) {
        const auto fields = module_.pool.struct_fields(it.fields_id);
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            walk_stream_place(
              b.member_select(lv, f->fieldIndex, ty, l), fields[f->fieldIndex].type, f->getType(), b, l, leaf, array);
        }
    } else {
        leaf(lv, ty, ct);
    }
}

// Puts what the place, of IR type `ty`, holds into the stream.
void Lowerer::put_stream_place(ir::Place               lv,
                               ir::Ref                 ty,
                               const slang::ast::Type& t,
                               ObjectWalk              objects,
                               hir::Builder&           b,
                               ir::SourceLoc           l) {
    walk_stream_place(
      lv,
      ty,
      t,
      b,
      l,
      [&](ir::Place leaf, ir::Ref, const slang::ast::Type& type) {
          if (type.isClass()) {
              emit_object_op(
                ObjectStreams::Op::Put, leaf, type.getCanonicalType().as<slang::ast::ClassType>(), {}, objects, b, l);
          } else if (type.isString()) {
              b.stream_put(b.load(leaf, l), l);
          } else if (type.isIntegral()) {
              b.stream_put_place(leaf, l);
          } else {
              report_unstreamed(ObjectStreams::Op::Put, type, b, l);
          }
      },
      [&](ir::Place whole) {
          b.stream_put_place(whole, l);
          return true;
      });
}

// Adds to `acc` the bits of `value`, a packed value or if `string` a string, that `mask` counts.
void Lowerer::add_value_bit_count(ir::Index       value,
                                  bool            string,
                                  uint32_t        mask,
                                  const TempCell& acc,
                                  hir::Builder&   b,
                                  ir::SourceLoc   l) {
    const auto add = [&](ir::Index bits) {
        const ir::Index term = b.count_bits(bits, mask, l);
        b.assign(acc.lv(b, l), b.binary(hir::Inst::Tag::Add, b.load(acc.lv(b, l), l), term, l), l);
    };
    if (string) {
        emit_stream_byte_loop(value, b, l, add);
    } else {
        add(value);
    }
}

// Adds to `acc` the bits that `mask` counts in what `operand` puts in a
// stream (LRM 20.9). `string` says that the operand is a string.
void Lowerer::add_bit_count(const StreamOperand& operand,
                            bool                 string,
                            uint32_t             mask,
                            const TempCell&      acc,
                            hir::Builder&        b,
                            ir::SourceLoc        l) {
    if (const auto* value = std::get_if<ir::Index>(&operand.bits)) {
        add_value_bit_count(*value, string, mask, acc, b, l);
        return;
    }
    walk_stream_place(
      operand.place(),
      lower_type(*operand.type),
      *operand.type,
      b,
      l,
      [&](ir::Place leaf, ir::Ref leaf_ty, const slang::ast::Type&) {
          add_value_bit_count(b.load(leaf, l), storage_class(leaf_ty) == StorageClass::String, mask, acc, b, l);
      },
      [](ir::Place) { return false; });
}

// Puts one operand into the stream. slang has checked the access to the members of an operand that is
// a class handle itself.
void Lowerer::put_stream_operand(const StreamOperand& operand, ObjectWalk objects, hir::Builder& b, ir::SourceLoc l) {
    if (const auto* value = std::get_if<ir::Index>(&operand.bits)) {
        b.stream_put(*value, l);
        return;
    }
    objects.checked = operand.type->isClass();
    put_stream_place(operand.place(), lower_type(*operand.type), *operand.type, objects, b, l);
}

// Leaves the stream of `sc` on top of the buffers. Each operand is evaluated and appended before
// the next one is evaluated (LRM 11.4.14.1). A function called there can use a stream of its own,
// which it takes off the buffers again.
void Lowerer::build_stream(const StreamingConcatenationExpression& sc, hir::Builder& b, ir::SourceLoc l) {
    const Restore<const Scope*> written_in(stream_written_in_, sc.scope);
    b.stream_begin(l);
    each_stream_operand(
      sc,
      b,
      [&](const StreamingConcatenationExpression& inner) {
          const StreamShape shape = stream_shape(inner);
          if (shape.fixed() && inline_stream(shape.bits, shape.terms, shape.splits_bytes)) {
              const ir::Ref ty = make_int_type(static_cast<uint32_t>(shape.bits), is_four_state_stream(inner));
              b.stream_put(lower_streaming_concat(inner, ty, b, l), l);
          } else {
              build_stream(inner, b, l);
              b.stream_join(l);
          }
      },
      [&](const StreamOperand& operand) { put_stream_operand(operand, {}, b, l); },
      [&](const StreamOperand& array, const StreamRange& range, const Expression&) {
          const slang::ast::Type& elem = *array.type->getCanonicalType().getArrayElementType();
          if (elem.isIntegral()) {
              b.stream_put_run(array.place(), range.first, range.count, l);
              return;
          }
          // An element that is not there has the value of a read outside the array (Table 7-1).
          const ir::Ref ty = lower_type(*array.type);
          emit_count_loop(range.count, b, l, [&](ir::Index k) {
              put_stream_place(stream_range_elem(array.place(), ty, range.first, k, range.down, b, l),
                               std::get<ir::Type>(module_.pool.get(ty)).element,
                               elem,
                               {},
                               b,
                               l);
          });
      });
    if (sc.getSliceSize() > 0) {
        b.stream_reorder(static_cast<uint32_t>(sc.getSliceSize()), l);
    }
}

// Ends the simulation where `bad` holds: an error in the sizes of a stream that only the run
// can find (LRM 11.4.14, 11.4.14.3). Nothing is assigned.
void Lowerer::fail_stream_if(ir::Index          bad,
                             std::string_view   message,
                             slang::SourceRange at,
                             hir::Builder&      b,
                             ir::SourceLoc      l) {
    emit_when(
      bad,
      b,
      l,
      [&] {
          const std::string banner = banner_at(at.start());
          emit_report(b,
                      static_cast<uint32_t>(ir::Severity::Fatal),
                      banner,
                      message,
                      {},
                      l,
                      /*defer=*/0,
                      ir::FaultKind::BadSize);
          b.finish(banner + "stream", 1, l);
      },
      /*unlikely=*/true);
}

// A stream wider than a target of `target_bits` is an error (LRM 11.4.14). One whose width only
// the run gives is on top of the buffers. Verilator truncates it.
void Lowerer::check_stream_width(const StreamingConcatenationExpression& sc,
                                 uint64_t                                target_bits,
                                 hir::Builder&                           b,
                                 ir::SourceLoc                           l) {
    constexpr std::string_view message =
      "streaming concatenation source is wider than its fixed-size target (LRM 11.4.14)";
    const StreamShape shape = stream_shape(sc);
    if (shape.bits > target_bits) {
        illegal(E(111), std::string(message));
    }
    if (!shape.fixed()) {
        const ir::Index limit = b.constant(module_.pool.put_int(make_int_type(64, false), target_bits), l);
        fail_stream_if(b.binary(hir::Inst::Tag::UGt, b.stream_length(l), limit, l), message, sc.sourceRange, b, l);
    }
}

// A fixed-width value from a stream whose width is known only when it runs, or which is
// too wide to build as one value on the way (LRM 11.4.14).
ir::Index Lowerer::stream_to_fixed(const StreamingConcatenationExpression& sc,
                                   ir::Ref                                 target_ty,
                                   hir::Builder&                           b,
                                   ir::SourceLoc                           l) {
    const uint32_t tw   = module_.pool.layout(target_ty).width;
    const bool     four = module_.pool.layout(target_ty).domain == ir::Domain::Four;
    build_stream(sc, b, l);
    check_stream_width(sc, tw, b, l);
    // Read as unsigned: the bits are not a number until the conversion to `target_ty`. A stream of
    // 2-state sources is read as one, which tells the analyses that it holds no x or z.
    const ir::Index at = b.constant(module_.pool.put_int(make_int_type(64, false), 0), l);
    const ir::Index v  = b.stream_get(at, make_int_type(tw, four && is_four_state_stream(sc)), l);
    b.stream_end(l);
    return b.convert(v, target_ty, false, l);
}

} // namespace clotho::lower
