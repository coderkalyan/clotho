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

// The bits of an unpacked union that are in a stream. Every member is at its least significant
// end (lower_type).
ir::Place Lowerer::union_stream_bits(ir::Place lv, const slang::ast::Type& ct, hir::Builder& b, ir::SourceLoc l) {
    return b.part_select(lv, first_union_member(ct).getBitWidth() - 1, 0, l);
}

Lowerer::StreamShape Lowerer::stream_shape(const slang::ast::Type& t) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (ct.isIntegral()) {
        return { .bits = ct.getBitWidth() };
    }
    if (ct.isString() || ct.isQueue() || ct.kind == SymbolKind::DynamicArrayType) {
        return { .grows = true };
    }
    if (ct.isAssociativeArray()) {
        return { .grows = stream_shape(*ct.getArrayElementType()).grows, .entries = true };
    }
    if (ct.isUnpackedArray()) {
        StreamShape shape = stream_shape(*ct.getArrayElementType());
        shape.bits *= ct.getFixedRange().width();
        return shape;
    }
    if (ct.isUnpackedUnion()) {
        return stream_shape(first_union_member(ct));
    }
    if (ct.isUnpackedStruct()) {
        StreamShape shape;
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            const StreamShape member = stream_shape(f->getType());
            shape.bits += member.bits;
            shape.grows |= member.grows;
            shape.entries |= member.entries;
        }
        return shape;
    }
    // TODO: a class object, whose members are streamed in turn (LRM 11.4.14.1). slang rejects
    // the other types.
    unsupported(E(103), "streaming a class object is not supported");
}

Lowerer::StreamShape Lowerer::stream_shape(const StreamingConcatenationExpression& sc) {
    StreamShape shape;
    for (const auto& stream : sc.streams()) {
        const Expression& e = *stream.operand;
        StreamShape       part;
        if (e.kind == ExpressionKind::Streaming) {
            part = stream_shape(e.as<StreamingConcatenationExpression>());
        } else if (stream.withExpr != nullptr) {
            part                                = stream_shape(*e.type->getCanonicalType().getArrayElementType());
            const std::optional<uint64_t> count = const_stream_range(*stream.withExpr);
            part.bits *= count.value_or(0);
            part.counted = !count;
        } else {
            part = stream_shape(*e.type);
        }
        shape.bits += part.bits;
        shape.grows |= part.grows;
        shape.entries |= part.entries;
        shape.counted |= part.counted;
    }
    return shape;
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
    const slang::ast::Type& array = rs.value().type->getCanonicalType();
    const bool              down  = array.hasFixedRange() && array.getFixedRange().left > array.getFixedRange().right;
    const int64_t           count = (down ? int64_t{ *left } - *right : int64_t{ *right } - *left) + 1;
    return count >= 0 ? std::optional<uint64_t>(static_cast<uint64_t>(count)) : std::nullopt;
}

// An empty range is legal and a negative or unknown one is not (docs/LRM_NOTES.md).
Lowerer::StreamRange Lowerer::lower_stream_range(const Expression& range, ir::Place array, hir::Builder& b) {
    using T                   = hir::Inst::Tag;
    const ir::SourceLoc l     = loc(range);
    const bool          index = range.kind == ExpressionKind::ElementSelect;
    const Expression&   whole =
      index ? range.as<ElementSelectExpression>().value() : range.as<RangeSelectExpression>().value();
    const slang::ast::Type& ct   = whole.type->getCanonicalType();
    const bool              down = ct.hasFixedRange() && ct.getFixedRange().left > ct.getFixedRange().right;

    const Restore<std::optional<QueueDollarCtx>> dollar(queue_dollar_);
    if (is_queue(whole)) {
        queue_dollar_ = QueueDollarCtx{ array, lower_type(*whole.type) };
    }
    ir::Index from;
    ir::Index to;
    if (index) {
        const Expression& selector = range.as<ElementSelectExpression>().selector();
        const ir::Index   v        = lower_expr(selector, b);
        const ir::Ref     wide     = make_int_type(b.type_of(v).width + 1, b.type_of(v).four_state);
        from = to = b.convert(v, wide, selector.type->isUnbounded() || selector.type->isSigned(), l);
    } else {
        std::tie(from, to) = lower_queue_bounds(range.as<RangeSelectExpression>(), b);
    }
    // Wide enough for every bound and for the difference of two.
    const uint32_t  width  = std::max({ b.type_of(from).width, b.type_of(to).width, 64u }) + 1;
    const ir::Ref   four   = make_int_type(width, true);
    const ir::Ref   two    = make_int_type(width, false);
    const ir::Ref   u64    = make_int_type(64, false);
    const ir::Ref   bit1   = make_int_type(1, false);
    const auto      number = [&](uint64_t v) { return b.constant(module_.pool.put_int(two, v), l); };
    const ir::Index low    = b.convert(from, four, true, l);
    const ir::Index high   = b.convert(to, four, true, l);
    const bool simple  = !index && range.as<RangeSelectExpression>().getSelectionKind() == RangeSelectionKind::Simple;
    const bool swapped = down && simple; // `[7:4]` of a descending array
    const ir::Index distance = b.binary(T::Sub, swapped ? low : high, swapped ? high : low, l);
    const ir::Index unknown  = b.unary(T::IsUnknown, distance, l);
    const ir::Index size     = b.binary(T::Add, b.convert(distance, two, true, l), number(1), l);
    const ir::Index negative = b.binary(T::SLt, size, number(0), l);
    // No array has this many elements.
    const ir::Index large = b.binary(T::SLt, number(uint64_t{ 1 } << 32), size, l);
    const ir::Index bad =
      b.binary(T::Bor,
               b.convert(unknown, bit1, false, l),
               b.binary(T::Bor, b.convert(negative, bit1, false, l), b.convert(large, bit1, false, l), l),
               l);
    const ir::Index count =
      b.select(bad, b.constant(module_.pool.put_int(u64, 0), l), b.convert(size, u64, false, l), l);
    // A descending array is streamed from the high index down.
    return { .first = b.convert(down && !simple ? high : low, two, true, l), .count = count, .bad = bad, .down = down };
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
    if (ct.isUnpackedUnion()) {
        return b.load(union_stream_bits(lv, ct, b, l), l);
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
    if (!shape.fixed() || shape.bits == 0 || shape.bits > kMaxInlineStreamBits) {
        return stream_to_fixed(sc, target_ty, b, l);
    }
    check_stream_width(sc, module_.pool.layout(target_ty).width, b, l);

    // Build the generic stream: concatenate operands left-to-right.
    // A nested streaming concat has void type (slang creates it with getVoidType()),
    // so detect it and supply the concrete target type derived from bitstream width.
    const bool             is_four_outer = module_.pool.layout(target_ty).domain == ir::Domain::Four;
    std::vector<ir::Index> parts;
    for (const auto& stream : sc.streams()) {
        const Expression& operand = *stream.operand;
        if (operand.kind == ExpressionKind::Streaming) {
            const auto&    inner = operand.as<StreamingConcatenationExpression>();
            const uint64_t bits  = stream_shape(inner).bits;
            if (bits != 0) {
                parts.push_back(
                  lower_streaming_concat(inner, make_int_type(static_cast<uint32_t>(bits), is_four_outer), b, l));
            }
            continue;
        }
        if (stream.withExpr == nullptr && stream_shape(*operand.type).bits == 0) {
            continue;
        }
        const StreamPart part = stream_source_part(operand, b);
        if (stream.withExpr != nullptr) {
            const slang::ast::Type& elem  = *part.type->getCanonicalType().getArrayElementType();
            const StreamRange       range = lower_stream_range(*stream.withExpr, *part.place, b);
            for (uint64_t k = 0; k < *const_stream_range(*stream.withExpr) && stream_shape(elem).bits != 0; ++k) {
                const ir::Index at = int_const(k, 64, b, l);
                parts.push_back(serialize_place(
                  stream_range_elem(*part.place, lower_type(*part.type), range.first, at, range.down, b, l),
                  elem,
                  b,
                  l));
            }
        } else if (part.place) {
            // A whole unpacked array / struct has no flat load.
            parts.push_back(serialize_place(*part.place, *part.type, b, l));
        } else {
            parts.push_back(part.value);
        }
    }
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

// A stream is 4-state if any operand is, at any depth of nesting (LRM 11.4.14). slang types a
// nested stream as void, so its operands are asked.
bool Lowerer::is_four_state_stream(const StreamingConcatenationExpression& sc) {
    return std::ranges::any_of(sc.streams(), [](const auto& stream) {
        const Expression& e = *stream.operand;
        return e.kind == ExpressionKind::Streaming
                 ? is_four_state_stream(e.template as<StreamingConcatenationExpression>())
                 : e.type->isFourState();
    });
}

// The operands of `sc`, evaluated, in stream order. A nested stream that is re-ordered
// on its own and has no width to build a value at keeps its operands.
std::vector<Lowerer::StreamPart> Lowerer::stream_parts(const StreamingConcatenationExpression& sc,
                                                       hir::Builder&                           b,
                                                       ir::SourceLoc                           l) {
    std::vector<StreamPart> parts;
    for (const auto& stream : sc.streams()) {
        const Expression& e = *stream.operand;
        if (e.kind == ExpressionKind::Streaming) {
            const auto&       inner = e.as<StreamingConcatenationExpression>();
            const StreamShape shape = stream_shape(inner);
            if (shape.fixed() && shape.bits != 0 && shape.bits <= kMaxInlineStreamBits) {
                const ir::Ref ty = make_int_type(static_cast<uint32_t>(shape.bits), is_four_state_stream(inner));
                parts.push_back({ .value = lower_streaming_concat(inner, ty, b, l) });
            } else {
                parts.push_back(
                  { .nested = stream_parts(inner, b, l), .slice = static_cast<uint32_t>(inner.getSliceSize()) });
            }
            continue;
        }
        StreamPart part = stream_source_part(e, b);
        if (stream.withExpr != nullptr) {
            // The range is evaluated just before its array (LRM 11.4.14.4).
            part.range = lower_stream_range(*stream.withExpr, *part.place, b);
            fail_stream_if(part.range->bad,
                           "the range of a streaming `with` is negative or unknown (LRM 11.4.14.4)",
                           stream.withExpr->sourceRange,
                           b,
                           l);
        }
        parts.push_back(std::move(part));
    }
    return parts;
}

// One operand that is no stream itself, evaluated. A cast to an unpacked type regroups the bits of
// its operand and keeps them all (LRM 6.24.3), but one of a stream builds the variable it is
// assigned to, whose size can be another (11.4.14).
Lowerer::StreamPart Lowerer::stream_source_part(const Expression& e, hir::Builder& b) {
    const Expression* u = &e;
    (void)stream_shape(*e.type); // refuses a type that is not streamed yet
    while (u->kind == ExpressionKind::Conversion && !u->type->isIntegral() && !is_string_expr(*u)) {
        const Expression& from = u->as<ConversionExpression>().operand();
        if (from.kind == ExpressionKind::Streaming) {
            const ir::SourceLoc l    = loc(*u);
            const ir::Ref       ty   = lower_type(*u->type);
            const ir::Place     cast = storage_class(ty) == StorageClass::Aggregate ? make_canonical_agg_temp(ty, b, l)
                                                                                    : make_arg_temp(ty, b, l);
            store_stream(cast, ty, *u->type, from.as<StreamingConcatenationExpression>(), b, l);
            return { .place = cast, .type = u->type };
        }
        u = &from;
    }
    if (!is_string_expr(*u) && (is_queue(*u) || is_dyn_array(*u) || is_assoc(*u) || is_agg_bitstream_operand(*u))) {
        return { .place = lower_agg_eq_operand(*u, b), .type = u->type };
    }
    const ir::Index value = lower_expr(*u, b);
    if (const slang::ast::Type& ct = u->type->getCanonicalType(); ct.isUnpackedUnion()) {
        return { .value = b.convert(value, lower_type(first_union_member(ct)), false, loc(*u)) };
    }
    return { .value = value };
}

// Calls `leaf` with the place and IR type of each integral or string value that what the place `lv`, of IR
// type `ty`, holds gives a stream, in stream order (LRM 11.4.14.1): the elements of an array from
// its left bound, or in index order, and the members of a struct in declaration order. `array`
// can take a fixed array, queue or dynamic array of integral elements whole, by returning true.
template<typename Leaf, typename Array>
void Lowerer::walk_stream_place(ir::Place               lv,
                                ir::Ref                 ty,
                                const slang::ast::Type& t,
                                hir::Builder&           b,
                                ir::SourceLoc           l,
                                const Leaf&             leaf,
                                const Array&            array) {
    const slang::ast::Type& ct = t.getCanonicalType();
    const ir::Type          it = std::get<ir::Type>(module_.pool.get(ty));
    if (ct.isUnpackedUnion()) {
        leaf(union_stream_bits(lv, ct, b, l), ty);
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
        leaf(lv, ty);
    }
}

// Puts what the place, of IR type `ty`, holds into the stream.
void Lowerer::put_stream_place(ir::Place lv, ir::Ref ty, const slang::ast::Type& t, hir::Builder& b, ir::SourceLoc l) {
    walk_stream_place(
      lv,
      ty,
      t,
      b,
      l,
      [&](ir::Place leaf, ir::Ref) { b.stream_put(b.load(leaf, l), l); },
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

// Adds to `acc` the bits that `mask` counts in what `part`, an operand stream_source_part gave,
// puts in a stream (LRM 20.9). `string` says that the operand is a string.
void Lowerer::add_bit_count(const StreamPart& part,
                            bool              string,
                            uint32_t          mask,
                            const TempCell&   acc,
                            hir::Builder&     b,
                            ir::SourceLoc     l) {
    if (!part.place) {
        add_value_bit_count(part.value, string, mask, acc, b, l);
        return;
    }
    walk_stream_place(
      *part.place,
      lower_type(*part.type),
      *part.type,
      b,
      l,
      [&](ir::Place leaf, ir::Ref leaf_ty) {
          add_value_bit_count(b.load(leaf, l), storage_class(leaf_ty) == StorageClass::String, mask, acc, b, l);
      },
      [](ir::Place) { return false; });
}

void Lowerer::put_stream_parts(std::span<const StreamPart> parts, uint32_t slice, hir::Builder& b, ir::SourceLoc l) {
    for (const StreamPart& part : parts) {
        if (part.range) {
            // An element that is not there has the value of a read outside the array (Table 7-1).
            const ir::Ref           ty   = lower_type(*part.type);
            const slang::ast::Type& elem = *part.type->getCanonicalType().getArrayElementType();
            emit_count_loop(part.range->count, b, l, [&](ir::Index k) {
                put_stream_place(stream_range_elem(*part.place, ty, part.range->first, k, part.range->down, b, l),
                                 std::get<ir::Type>(module_.pool.get(ty)).element,
                                 elem,
                                 b,
                                 l);
            });
        } else if (part.place) {
            put_stream_place(*part.place, lower_type(*part.type), *part.type, b, l);
        } else if (part.value != ir::kNoIndex) {
            b.stream_put(part.value, l);
        } else {
            b.stream_begin(l);
            put_stream_parts(part.nested, part.slice, b, l);
            b.stream_join(l);
        }
    }
    if (slice > 0) {
        b.stream_reorder(slice, l);
    }
}

void Lowerer::build_stream(const StreamingConcatenationExpression& sc, hir::Builder& b, ir::SourceLoc l) {
    const std::vector<StreamPart> parts = stream_parts(sc, b, l);
    b.stream_begin(l);
    put_stream_parts(parts, static_cast<uint32_t>(sc.getSliceSize()), b, l);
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
    // Read as unsigned: the bits are not a number until the conversion to `target_ty`.
    const ir::Index at = b.constant(module_.pool.put_int(make_int_type(64, false), 0), l);
    const ir::Index v  = b.stream_get(at, make_int_type(tw, four), l);
    b.stream_end(l);
    return b.convert(v, target_ty, false, l);
}

// Build the stream into a string value (LRM 11.4.14): the stream is widened with zeros to
// whole bytes, and a zero byte is not part of the string (LRM 6.16).
ir::Index Lowerer::stream_to_string(const StreamingConcatenationExpression& sc, hir::Builder& b, ir::SourceLoc l) {
    const TempCell out = make_temp_cell(module_.pool.string_type, "stream_str");
    store_stream(out.lv(b, l), module_.pool.string_type, scope_->getCompilation().getStringType(), sc, b, l);
    return b.load(out.lv(b, l), l);
}

} // namespace clotho::lower
