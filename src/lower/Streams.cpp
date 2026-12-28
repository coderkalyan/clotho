// Streaming concatenations: pack and unpack (LRM 11.4.14).

#include "lower/Lowerer.h"

namespace clotho::lower {

// Whether an expression is a whole unpacked aggregate (fixed array / unpacked
// struct) used as a bitstream operand — it has no flat load, so it serializes
// to a concatenation of its leaf bits (LRM 11.4.14 / §11.2.2).
bool Lowerer::is_agg_bitstream_operand(const Expression& e) const {
    return is_agg_abi_type(*e.type);
}

// Serialize a whole unpacked aggregate lvalue to a packed bit-value: a
// left-to-right concatenation of its leaf values (declaration / declared-range
// order, first element/field at the MSB, per LRM 11.4.14.2 / 7.2.1). The
// element / field bit widths sum to $bits of the aggregate.
ir::Index Lowerer::serialize_agg_lvalue(ir::Place lv, ir::Ref ty, hir::Builder& b, ir::SourceLoc l) {
    const ir::Type         t = std::get<ir::Type>(module_.pool.get(ty));
    std::vector<ir::Index> parts;
    if (t.kind == ir::Type::Kind::UnpackedArray) {
        const uint32_t n = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
        for (uint32_t k = 0; k < n; ++k) {
            const int32_t coord =
              t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k);
            const ir::Index idx = b.constant(
              module_.pool.put_int(make_int_type(32, false), static_cast<uint64_t>(static_cast<int64_t>(coord))), l);
            parts.push_back(serialize_agg_lvalue(b.elem_select(lv, idx, ty, l), t.element, b, l));
        }
    } else if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        const auto fields = module_.pool.struct_fields(t.fields_id);
        for (uint32_t i = 0; i < fields.size(); ++i) {
            parts.push_back(serialize_agg_lvalue(b.member_select(lv, i, ty, l), fields[i].type, b, l));
        }
    } else {
        if (storage_class(ty) != StorageClass::Plane || module_.pool.is_float(ty)) {
            // TODO: a string / real / heap-handle leaf in a bitstream (LRM
            // 11.4.14 restricts streams to bit-stream types anyway).
            unsupported(E(103), "streaming a non-integral aggregate leaf is not supported");
        }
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
    if (!sc.isFixedSize() || sc.getBitstreamWidth() > kMaxInlineStreamBits) {
        return stream_to_fixed(sc, target_ty, b, l);
    }
    for (const auto& stream : sc.streams()) {
        if (stream.withExpr) {
            unsupported(E(104), "streaming concatenation `with` clause is not supported");
        }
    }

    // Build the generic stream: concatenate operands left-to-right.
    // A nested streaming concat has void type (slang creates it with getVoidType()),
    // so detect it and supply the concrete target type derived from bitstream width.
    const bool             is_four_outer = module_.pool.layout(target_ty).domain == ir::Domain::Four;
    std::vector<ir::Index> parts;
    for (const auto& stream : sc.streams()) {
        const Expression& operand = *stream.operand;
        if (operand.kind == ExpressionKind::Streaming) {
            const auto&   inner = operand.as<StreamingConcatenationExpression>();
            const ir::Ref inner_ty = make_int_type(static_cast<uint32_t>(inner.getBitstreamWidth()), is_four_outer);
            parts.push_back(lower_streaming_concat(inner, inner_ty, b, l));
        } else if (is_agg_bitstream_operand(operand)) {
            // A whole unpacked array / struct operand serializes to its leaf
            // bit-concatenation (LRM 11.4.14); it has no flat load.
            parts.push_back(serialize_agg_lvalue(
              lower_lvalue(unwrap_conversion(operand), b, Access::Read), lower_type(*operand.type), b, l));
        } else {
            parts.push_back(lower_expr(operand, b));
        }
    }
    ir::Index raw = parts.size() == 1 ? parts[0] : b.concat(parts, l);

    const uint64_t W = sc.getBitstreamWidth();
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

// One element's bit width in a container the stream reads or fills, and the
// guard for an element shape that has no flat width.
uint32_t Lowerer::stream_granule_width(const ir::Type& ct) {
    if (storage_class(ct.element) != StorageClass::Plane || module_.pool.is_float(ct.element)) {
        // TODO: a real / aggregate / nested-container element (LRM 11.4.14
        // allows any bit-stream type). Each needs its own per-element
        // serialization inside the element loop, and a real is not a
        // bit-stream type at all.
        unsupported(E(103), "streaming a container whose elements are not integral or string is not supported");
    }
    return module_.pool.layout(ct.element).width;
}

// A stream is 4-state if any operand is, at any depth of nesting (LRM 11.4.14). slang types a
// nested stream as void, so its operands are asked.
static bool is_four_state_stream(const StreamingConcatenationExpression& sc) {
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
        if (stream.withExpr) {
            unsupported(E(104), "streaming concatenation `with` clause is not supported");
        }
        const Expression& e = *stream.operand;
        if (e.kind == ExpressionKind::Streaming) {
            const auto& inner = e.as<StreamingConcatenationExpression>();
            if (inner.isFixedSize() && inner.getBitstreamWidth() <= kMaxInlineStreamBits) {
                const ir::Ref ty =
                  make_int_type(static_cast<uint32_t>(inner.getBitstreamWidth()), is_four_state_stream(inner));
                parts.push_back({ .value = lower_streaming_concat(inner, ty, b, l) });
            } else {
                parts.push_back(
                  { .nested = stream_parts(inner, b, l), .slice = static_cast<uint32_t>(inner.getSliceSize()) });
            }
            continue;
        }
        const Expression& u = unwrap_conversion(e);
        if (is_assoc(u)) {
            // TODO: stream an associative array, a bit-stream type (LRM 6.24.3),
            // element by element in index-sorted order (11.4.14.1).
            unsupported(E(106), "streaming an associative-array operand is not supported (LRM 11.4.14.1)");
        }
        if (!is_string_expr(u) && (is_queue(u) || is_dyn_array(u) || is_agg_bitstream_operand(u))) {
            parts.push_back({ .place = lower_lvalue(u, b, Access::Read), .ty = lower_type(*u.type) });
        } else {
            parts.push_back({ .value = lower_expr(u, b) });
        }
    }
    return parts;
}

// Puts what the place holds into the stream (LRM 11.4.14.1): the elements of an array from
// its left bound, the members of a struct in declaration order.
void Lowerer::put_stream_place(ir::Place lv, ir::Ref ty, hir::Builder& b, ir::SourceLoc l) {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
    switch (t.kind) {
        case ir::Type::Kind::UnpackedArray:
        case ir::Type::Kind::Queue:
        case ir::Type::Kind::DynArray:
            emit_elem_loop(lv, ty, b, l, [&](ir::Place elem) { put_stream_place(elem, t.element, b, l); });
            return;
        case ir::Type::Kind::Assoc:
            // TODO: stream an associative-array member or element (LRM 6.24.3,
            // 11.4.14.1), as for an associative-array operand (stream_parts).
            unsupported(E(106), "streaming an associative-array aggregate member is not supported (LRM 11.4.14.1)");
        default:
            break;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        const auto fields = module_.pool.struct_fields(t.fields_id);
        for (uint32_t i = 0; i < fields.size(); ++i) {
            put_stream_place(b.member_select(lv, i, ty, l), fields[i].type, b, l);
        }
        return;
    }
    const StorageClass cls = storage_class(ty);
    if (cls != StorageClass::String && (cls != StorageClass::Plane || module_.pool.is_float(ty))) {
        // Mirrors serialize_agg_lvalue's own guard.
        unsupported(E(103), "streaming a non-integral aggregate leaf is not supported");
    }
    b.stream_put(b.load(lv, l), l);
}

void Lowerer::put_stream_parts(std::span<const StreamPart> parts, uint32_t slice, hir::Builder& b, ir::SourceLoc l) {
    for (const StreamPart& part : parts) {
        if (part.place) {
            put_stream_place(*part.place, part.ty, b, l);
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

// How many `g`-bit pieces the stream on top holds, the last one filled out with zeros
// (LRM 11.4.14).
ir::Index Lowerer::stream_count(uint32_t g, hir::Builder& b, ir::SourceLoc l) {
    using T           = hir::Inst::Tag;
    const ir::Ref u64 = make_int_type(64, false);
    const auto    k   = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    return b.binary(T::UDiv, b.binary(T::Add, b.stream_length(l), k(g - 1), l), k(g), l);
}

// The bits of the `index`-th `g`-bit piece of the stream on top, as a value of type `ty`.
ir::Index Lowerer::stream_piece(ir::Index index, uint32_t g, ir::Ref ty, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref   u64 = make_int_type(64, false);
    const ir::Index at  = b.binary(hir::Inst::Tag::Mul, index, b.constant(module_.pool.put_int(u64, g), l), l);
    return b.stream_get(at, ty, l);
}

// Build the stream into a string value (LRM 11.4.14): the stream is widened with zeros to
// whole bytes, and a zero byte is not part of the string (LRM 6.16).
ir::Index Lowerer::stream_to_string(const StreamingConcatenationExpression& sc, hir::Builder& b, ir::SourceLoc l) {
    build_stream(sc, b, l);
    const TempCell  out    = make_temp_cell(module_.pool.string_type, "stream_str");
    const ir::Place out_lv = out.lv(b, l);
    const ir::Index empty  = b.constant(string_value_ref(""), l);
    b.assign(out_lv, empty, l);
    emit_count_loop(stream_count(8, b, l), b, l, [&](ir::Index k) {
        const ir::Index byte = stream_piece(k, 8, make_int_type(8, false), b, l);
        b.str_write(hir::Inst::Tag::StrAppendPacked, out.lv(b, l), byte, l);
    });
    b.stream_end(l);
    return b.load(out.lv(b, l), l);
}

// `q = {>>{...}}`: push the stream's elements onto an already-cleared queue
// handle (materialize_queue_rvalue owns the clear, as it does for `{q, e}`).
void Lowerer::stream_fill_queue(ir::Place                               dst,
                                const StreamingConcatenationExpression& sc,
                                ir::Ref                                 qty,
                                hir::Builder&                           b,
                                ir::SourceLoc                           l) {
    const ir::Type qt = std::get<ir::Type>(module_.pool.get(qty));
    const uint32_t g  = stream_granule_width(qt);
    build_stream(sc, b, l);
    emit_count_loop(stream_count(g, b, l), b, l, [&](ir::Index k) {
        b.queue_push(dst, stream_piece(k, g, qt.element, b, l), /*front=*/false, qty, l);
    });
    b.stream_end(l);
}

// `d = {>>{...}}`: a dynamic array is sized to the stream, then filled. It is built aside
// and moved into `dst`, which the stream may read (`d = {>>{d, x}}`).
void Lowerer::stream_fill_dynarr(ir::Place                               dst,
                                 const StreamingConcatenationExpression& sc,
                                 ir::Ref                                 aty,
                                 hir::Builder&                           b,
                                 ir::SourceLoc                           l) {
    const ir::Type at = std::get<ir::Type>(module_.pool.get(aty));
    const uint32_t g  = stream_granule_width(at);
    build_stream(sc, b, l);
    const ir::Place built = make_arg_temp(aty, b, l);
    const ir::Index size  = b.convert(stream_count(g, b, l), make_int_type(32, false), false, l);
    b.dyn_array_new(built, size, std::nullopt, aty, l);
    emit_count_loop(stream_count(g, b, l), b, l, [&](ir::Index k) {
        const ir::Index idx = b.convert(k, make_int_type(32, false), false, l);
        b.assign(b.elem_select(built, idx, aty, l), stream_piece(k, g, at.element, b, l), l);
    });
    b.stream_end(l);
    b.container_move(dst, built, l);
}

// Ends the simulation where `bad` holds: an error in the sizes of a stream that only the run
// can find (LRM 11.4.14, 11.4.14.3). Nothing is assigned.
void Lowerer::fail_stream_if(ir::Index                               bad,
                             std::string_view                        message,
                             const StreamingConcatenationExpression& sc,
                             hir::Builder&                           b,
                             ir::SourceLoc                           l) {
    b.open_region();
    {
        const std::string banner = banner_at(sc.sourceRange.start());
        emit_report(b,
                    static_cast<uint32_t>(ir::Severity::Fatal),
                    banner_at(sc.sourceRange.start()),
                    message,
                    {},
                    l,
                    /*defer=*/0,
                    ir::FaultKind::BadSize);
        b.finish(banner + "stream", 1, l);
    }
    const ir::ExtraSlice then_r = b.close_region();
    b.open_region();
    const ir::ExtraSlice else_r = b.close_region();
    b.cond(bad, then_r, else_r, l, /*unlikely=*/true);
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
    if (!sc.isFixedSize()) {
        // Verilator truncates here. The LRM calls a fixed-size target narrower than the
        // stream an error (11.4.14).
        const ir::Index limit = b.constant(module_.pool.put_int(make_int_type(64, false), tw), l);
        fail_stream_if(b.binary(hir::Inst::Tag::UGt, b.stream_length(l), limit, l),
                       "streaming concatenation source is wider than its fixed-size target (LRM 11.4.14)",
                       sc,
                       b,
                       l);
    }
    // Read as unsigned: the bits are not a number until the conversion to `target_ty`.
    const ir::Index at = b.constant(module_.pool.put_int(make_int_type(64, false), 0), l);
    const ir::Index v  = b.stream_get(at, make_int_type(tw, four), l);
    b.stream_end(l);
    return b.convert(v, target_ty, false, l);
}

ir::Index Lowerer::take_stream_bits(StreamUnpack& u, uint32_t w, ir::Ref ty, hir::Builder& b, ir::SourceLoc l) {
    const uint32_t lsb = u.pos - w;
    ir::Index      v   = u.src;
    if (lsb != 0) {
        const ir::Index sh = b.constant(module_.pool.put_int(make_int_type(32, false), lsb), l);
        v                  = b.binary(hir::Inst::Tag::Srl, u.src, sh, l);
    }
    u.pos = lsb;
    return b.convert(v, ty, false, l);
}

// The granule of the first dynamically sized destination in stream order, if
// there is one: the element width of a queue / dynamic array, 8 for a string.
std::optional<uint32_t> Lowerer::first_dynamic_dest_granule(const StreamingConcatenationExpression& sc) {
    for (const auto& stream : sc.streams()) {
        const Expression& e = *stream.operand;
        if (e.kind == ExpressionKind::Streaming) {
            if (auto g = first_dynamic_dest_granule(e.as<StreamingConcatenationExpression>())) {
                return g;
            }
            continue;
        }
        const Expression& u = unwrap_lvalue_elem(e);
        if (is_string_expr(u)) {
            return 8;
        }
        if (is_queue(u) || is_dyn_array(u)) {
            const ir::Type ct = std::get<ir::Type>(module_.pool.get(lower_type(*u.type)));
            return stream_granule_width(ct);
        }
    }
    return std::nullopt;
}

// Binds the operands of a streaming target, in stream order, all before any is written
// (bind_target). A nested stream adds its own.
void Lowerer::bind_stream_targets(const StreamingConcatenationExpression& sc,
                                  std::vector<AssignTarget>&              targets,
                                  hir::Builder&                           b) {
    for (const auto& stream : sc.streams()) {
        const Expression& d = unwrap_lvalue_elem(*stream.operand);
        if (d.kind == ExpressionKind::Streaming) {
            const auto& inner = d.as<StreamingConcatenationExpression>();
            if (inner.getSliceSize() > 0) {
                // TODO: a nested `{<<S{...}}` destination reverses only its own
                // slice of the stream, which needs a second trim + reversal.
                unsupported(E(108), "nested slice size in a streaming assignment target is not supported");
            }
            bind_stream_targets(inner, targets, b);
        } else {
            targets.push_back(is_unpacked_array(d) ? bind_place(d, b) : bind_target(d, b));
        }
    }
}

// Scatter the trimmed source over one destination operand.
void Lowerer::unpack_stream_dest(const AssignTarget& target,
                                 StreamUnpack&       u,
                                 hir::Builder&       b,
                                 ir::SourceLoc       l,
                                 WriteWhen           when) {
    const Expression& d = *target.expr;
    if (is_agg_bitstream_operand(d)) {
        unpack_stream_agg(std::get<ir::Place>(target.storage), lower_type(*d.type), u, b, l, when);
        return;
    }
    const ir::Ref   ty  = lower_type(*d.type);
    const ir::Index val = take_stream_bits(u, module_.pool.layout(ty).width, ty, b, l);
    write_target(target, val, b, l, when);
}

// A fixed unpacked array / struct destination: the exact inverse of
// serialize_agg_lvalue, walking leaves in declared order.
void Lowerer::unpack_stream_agg(ir::Place     lv,
                                ir::Ref       ty,
                                StreamUnpack& u,
                                hir::Builder& b,
                                ir::SourceLoc l,
                                WriteWhen     when) {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
    if (t.kind == ir::Type::Kind::UnpackedArray) {
        const uint32_t n = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
        for (uint32_t k = 0; k < n; ++k) {
            const int32_t coord =
              t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k);
            const ir::Index idx = b.constant(
              module_.pool.put_int(make_int_type(32, false), static_cast<uint64_t>(static_cast<int64_t>(coord))), l);
            unpack_stream_agg(b.elem_select(lv, idx, ty, l), t.element, u, b, l, when);
        }
        return;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        const auto fields = module_.pool.struct_fields(t.fields_id);
        for (uint32_t i = 0; i < fields.size(); ++i) {
            unpack_stream_agg(b.member_select(lv, i, ty, l), fields[i].type, u, b, l, when);
        }
        return;
    }
    if (storage_class(ty) != StorageClass::Plane || module_.pool.is_float(ty)) {
        // TODO: a string / real / handle leaf inside an unpacked destination,
        // the mirror of serialize_agg_lvalue's own guard.
        unsupported(E(103), "unpacking a stream into a non-integral aggregate leaf is not supported");
    }
    assign_place(lv, take_stream_bits(u, module_.pool.layout(ty).width, ty, b, l), b, l, when);
}

// The next `width` bits of the stream on top, as a value of type `ty`, moving `cursor` past
// them.
ir::Index Lowerer::read_stream(const TempCell& cursor, uint32_t width, ir::Ref ty, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref   u64   = make_int_type(64, false);
    const bool      four  = module_.pool.layout(ty).domain == ir::Domain::Four;
    const ir::Index bits  = b.stream_get(b.load(cursor.lv(b, l), l), make_int_type(width, four), l);
    const ir::Index value = b.convert(bits, ty, false, l);
    const ir::Place slot  = cursor.lv(b, l);
    const ir::Index at    = b.load(cursor.lv(b, l), l);
    const ir::Index step  = b.constant(module_.pool.put_int(u64, width), l);
    b.assign(slot, b.binary(hir::Inst::Tag::Add, at, step, l), l);
    return value;
}

// Fills a fixed-size unpacked array or struct from the stream on top, the elements of an array
// from its left bound and the members of a struct in declaration order.
void Lowerer::read_stream_place(ir::Place       lv,
                                ir::Ref         ty,
                                const TempCell& cursor,
                                hir::Builder&   b,
                                ir::SourceLoc   l,
                                WriteWhen       when) {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
    if (t.kind == ir::Type::Kind::UnpackedArray) {
        emit_elem_loop(lv, ty, b, l, [&](ir::Place elem) { read_stream_place(elem, t.element, cursor, b, l, when); });
        return;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        const auto fields = module_.pool.struct_fields(t.fields_id);
        for (uint32_t i = 0; i < fields.size(); ++i) {
            read_stream_place(b.member_select(lv, i, ty, l), fields[i].type, cursor, b, l, when);
        }
        return;
    }
    if (storage_class(ty) != StorageClass::Plane || module_.pool.is_float(ty)) {
        // TODO: a string / real / handle leaf inside an unpacked destination,
        // the mirror of serialize_agg_lvalue's own guard.
        unsupported(E(103), "unpacking a stream into a non-integral aggregate leaf is not supported");
    }
    assign_place(lv, read_stream(cursor, module_.pool.layout(ty).width, ty, b, l), b, l, when);
}

// Resizes a string, queue or dynamic array to `count` elements of `g` bits and fills it from
// the stream on top.
void Lowerer::read_stream_dynamic(const AssignTarget& target,
                                  ir::Index           count,
                                  const TempCell&     cursor,
                                  hir::Builder&       b,
                                  ir::SourceLoc       l) {
    const ir::Place dst = std::get<ir::Place>(target.storage);
    if (is_string_expr(*target.expr)) {
        const ir::Index empty = b.constant(string_value_ref(""), l);
        b.assign(dst, empty, l);
        emit_count_loop(count, b, l, [&](ir::Index) {
            const ir::Index byte = read_stream(cursor, 8, make_int_type(8, false), b, l);
            b.str_write(hir::Inst::Tag::StrAppendPacked, dst, byte, l);
        });
        return;
    }
    const ir::Ref  cty = lower_type(*target.expr->type);
    const ir::Type ct  = std::get<ir::Type>(module_.pool.get(cty));
    const uint32_t g   = stream_granule_width(ct);
    if (ct.kind == ir::Type::Kind::Queue) {
        b.container_reset(dst, l);
        emit_count_loop(count, b, l, [&](ir::Index) {
            b.queue_push(dst, read_stream(cursor, g, ct.element, b, l), /*front=*/false, cty, l);
        });
        return;
    }
    const ir::Ref i32 = make_int_type(32, false);
    b.dyn_array_new(dst, b.convert(count, i32, false, l), std::nullopt, cty, l);
    emit_count_loop(count, b, l, [&](ir::Index k) {
        const ir::Place slot  = b.elem_select(dst, b.convert(k, i32, false, l), cty, l);
        const ir::Index value = read_stream(cursor, g, ct.element, b, l);
        b.assign(slot, value, l);
    });
}

// `{>>{...}} = rhs` / `{<<S{...}} = rhs`.
void Lowerer::store_stream_target(const StreamingConcatenationExpression& sc,
                                  const Expression&                       rhs_expr,
                                  hir::Builder&                           b,
                                  ir::SourceLoc                           l,
                                  WriteWhen                               when) {
    using T = hir::Inst::Tag;
    for (const auto& stream : sc.streams()) {
        if (stream.withExpr) {
            unsupported(E(104), "streaming concatenation `with` clause is not supported");
        }
    }
    const Expression& src = unwrap_conversion(rhs_expr);
    const auto* nested = src.kind == ExpressionKind::Streaming ? &src.as<StreamingConcatenationExpression>() : nullptr;
    const bool  fixed =
      nested != nullptr ? nested->isFixedSize() : rhs_expr.type->isFixedSize() && rhs_expr.type->isBitstreamType();
    const auto src_w = static_cast<uint32_t>(!fixed              ? 0
                                             : nested != nullptr ? nested->getBitstreamWidth()
                                                                 : rhs_expr.type->getBitstreamWidth());
    const auto tgt_w = static_cast<uint32_t>(sc.getBitstreamWidth());
    const auto slice = static_cast<uint32_t>(sc.getSliceSize());
    // The element width of the dynamically sized target that takes what the others leave
    // (LRM 11.4.14.4), which must be whole elements of it.
    const std::optional<uint32_t> greedy = first_dynamic_dest_granule(sc);
    if (fixed && (src_w < tgt_w || (greedy && (src_w - tgt_w) % *greedy != 0))) {
        illegal(E(111), "streaming assignment source is narrower than its target (LRM 11.4.14.3)");
    }
    std::vector<AssignTarget> targets;
    if (fixed && !greedy && src_w <= kMaxInlineStreamBits && (slice == 0 || tgt_w % slice == 0)) {
        // Every size is known and the source is one value: shift each target out of it.
        const bool      four = nested != nullptr ? is_four_state_stream(*nested) : rhs_expr.type->isFourState();
        const ir::Index rhs  = nested != nullptr ? lower_streaming_concat(*nested, make_int_type(src_w, four), b, l)
                                                 : lower_expr(rhs_expr, b);
        // Take the leftmost tgt_w bits (LRM 11.4.14.3).
        StreamUnpack u{ .src = rhs, .pos = tgt_w };
        if (src_w > tgt_w) {
            const ir::Index sh = b.constant(module_.pool.put_int(make_int_type(32, false), src_w - tgt_w), l);
            u.src              = b.binary(T::Srl, rhs, sh, l);
        }
        u.src = b.convert(u.src, make_int_type(tgt_w, four), false, l);
        if (slice > 0) {
            u.src = b.stream_reverse(u.src, slice, l);
        }
        bind_stream_targets(sc, targets, b);
        for (const AssignTarget& target : targets) {
            unpack_stream_dest(target, u, b, l, when);
        }
        return;
    }

    // The source is evaluated, then the targets are bound, then the source is put into a
    // buffer, all before any target is written.
    std::vector<StreamPart> parts;
    uint32_t                inner_slice = 0;
    if (nested != nullptr) {
        parts       = stream_parts(*nested, b, l);
        inner_slice = static_cast<uint32_t>(nested->getSliceSize());
    } else if (!is_string_expr(src) && (is_queue(src) || is_dyn_array(src) || is_agg_bitstream_operand(src))) {
        parts.push_back({ .place = lower_lvalue(src, b, Access::Read), .ty = lower_type(*src.type) });
    } else {
        parts.push_back({ .value = lower_expr(rhs_expr, b) });
    }
    bind_stream_targets(sc, targets, b);
    b.stream_begin(l);
    put_stream_parts(parts, inner_slice, b, l);

    const ir::Ref u64    = make_int_type(64, false);
    const auto    number = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    if (!fixed) {
        fail_stream_if(b.binary(T::ULt, b.stream_length(l), number(tgt_w), l),
                       "streaming assignment source is narrower than its target (LRM 11.4.14.3)",
                       sc,
                       b,
                       l);
        if (greedy) {
            const ir::Index rest = b.binary(T::Sub, b.stream_length(l), number(tgt_w), l);
            fail_stream_if(b.binary(T::Ne, b.binary(T::UMod, rest, number(*greedy), l), number(0), l),
                           "the bits left for a dynamically sized streaming target do not fill whole "
                           "elements (LRM 11.4.14.4)",
                           sc,
                           b,
                           l);
        }
    }
    // Without a greedy target the leftmost tgt_w bits are the stream (LRM 11.4.14.3).
    if (!greedy) {
        b.stream_trim(tgt_w, l);
    }
    if (slice > 0) {
        b.stream_unreorder(slice, l);
    }

    const TempCell  cursor    = make_temp_cell(u64, "stream_at");
    const ir::Place cursor_lv = cursor.lv(b, l);
    b.assign(cursor_lv, number(0), l);
    bool taken = false;
    for (const AssignTarget& target : targets) {
        const Expression& d = *target.expr;
        if (is_string_expr(d) || is_queue(d) || is_dyn_array(d)) {
            if (when.at == hir::When::Nonblocking) {
                // TODO: a string / queue / dynamic-array operand of a nonblocking streaming
                // target. The destination is resized and then filled, which is not one
                // deferrable leaf store; a timed update needs the deferred record's
                // owned-handle tail class (docs/design/intra-assignment-timing.md, R3).
                unsupported(E(109),
                            "a nonblocking assignment to a streaming target with a string, queue or "
                            "dynamic-array operand is not supported");
            }
            const uint32_t g =
              is_string_expr(d) ? 8 : stream_granule_width(std::get<ir::Type>(module_.pool.get(lower_type(*d.type))));
            const ir::Index count =
              taken ? number(0)
                    : b.binary(T::UDiv, b.binary(T::Sub, b.stream_length(l), number(tgt_w), l), number(g), l);
            taken = true;
            read_stream_dynamic(target, count, cursor, b, l);
        } else if (is_agg_bitstream_operand(d)) {
            read_stream_place(std::get<ir::Place>(target.storage), lower_type(*d.type), cursor, b, l, when);
        } else {
            const ir::Ref ty = lower_type(*d.type);
            write_target(target, read_stream(cursor, module_.pool.layout(ty).width, ty, b, l), b, l, when);
        }
    }
    b.stream_end(l);
}

} // namespace clotho::lower
