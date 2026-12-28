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
    if (!sc.isFixedSize()) {
        // The operand width(s) are runtime values (a queue / dynamic array /
        // string operand somewhere in the stream), so the generic stream
        // cannot be built as one compile-time-width concat + resize the way
        // the fixed-size path below does. Share the runtime walk the
        // string/queue/dynamic-array destinations already use below
        // (collect_stream_chunks / walk_stream_granules) and assemble a
        // fixed-width value from it (stream_to_fixed); `with` clauses stay
        // refused inside collect_stream_chunks.
        std::vector<StreamChunk> chunks;
        collect_stream_chunks(sc, chunks, b, l, /*dyn_slice_ok=*/true);
        return stream_to_fixed(chunks, sc, target_ty, b, l);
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

// Flatten `sc` into destination-order chunks.
void Lowerer::collect_stream_chunks(const StreamingConcatenationExpression& sc,
                                    std::vector<StreamChunk>&               out,
                                    hir::Builder&                           b,
                                    ir::SourceLoc                           l,
                                    bool                                    dyn_slice_ok) {
    for (const auto& stream : sc.streams()) {
        if (stream.withExpr) {
            unsupported(E(104), "streaming concatenation `with` clause is not supported");
        }
    }
    if (sc.isFixedSize()) {
        const bool four = is_four_state_stream(sc);
        const auto w = static_cast<uint32_t>(sc.getBitstreamWidth());
        out.push_back({ .kind  = StreamChunk::Kind::Fixed,
                        .value = lower_streaming_concat(sc, make_int_type(w, four), b, l),
                        .width = w });
        return;
    }
    if (sc.getSliceSize() > 0 && !dyn_slice_ok) {
        // TODO: `{<<S{...}}` over a dynamically sized stream fed to a
        // string / queue / dynamic-array destination (LRM 11.4.14.2): which
        // block a bit lands in depends on the total width, so the reversal
        // needs the whole stream materialized first, and each of those three
        // destinations below only ever consumes one granule at a time, never
        // holding the whole stream. A fixed-size destination does not have
        // this problem (stream_to_fixed computes each bit's final position
        // directly, with no intermediate buffer) and passes
        // dyn_slice_ok=true, so this guard no longer applies there.
        unsupported(E(105), "slice size on a dynamically-sized streaming concatenation is not supported");
    }
    for (const auto& stream : sc.streams()) {
        const Expression& e = *stream.operand;
        if (e.kind == ExpressionKind::Streaming) {
            collect_stream_chunks(e.as<StreamingConcatenationExpression>(), out, b, l);
            continue;
        }
        const Expression& u = unwrap_conversion(e);
        if (is_assoc(u)) {
            // TODO: stream an associative array, a bit-stream type (LRM 6.24.3),
            // element by element in index-sorted order (11.4.14.1).
            unsupported(E(106), "streaming an associative-array operand is not supported (LRM 11.4.14.1)");
        }
        if (is_string_expr(u)) {
            out.push_back({ .kind = StreamChunk::Kind::Str, .value = lower_expr(u, b) });
            continue;
        }
        if (is_queue(u) || is_dyn_array(u)) {
            const ir::Ref  cty = lower_type(*u.type);
            const ir::Type ct  = std::get<ir::Type>(module_.pool.get(cty));
            StreamChunk    c{ .kind = StreamChunk::Kind::Elems, .elems = lower_lvalue(u, b, Access::Read), .ty = cty };
            if (storage_class(ct.element) == StorageClass::String) {
                c.elem_is_str = true;
            } else {
                c.width = stream_granule_width(ct);
            }
            out.push_back(c);
            continue;
        }
        if (is_agg_bitstream_operand(u)) {
            if (u.type->isFixedSize()) {
                // A fixed unpacked aggregate still has one packed serialization.
                out.push_back(
                  { .kind  = StreamChunk::Kind::Fixed,
                    .value = serialize_agg_lvalue(lower_lvalue(u, b, Access::Read), lower_type(*u.type), b, l),
                    .width = static_cast<uint32_t>(u.type->getBitstreamWidth()) });
            } else {
                // A dynamic array / queue / string member somewhere inside:
                // no one packed width, so flatten the aggregate's own leaves
                // into chunks the same way the loop above flattens sc's
                // operands (collect_agg_stream_chunks).
                collect_agg_stream_chunks(lower_lvalue(u, b, Access::Read), lower_type(*u.type), out, b, l);
            }
            continue;
        }
        out.push_back({ .kind  = StreamChunk::Kind::Fixed,
                        .value = lower_expr(u, b),
                        .width = static_cast<uint32_t>(u.type->getBitstreamWidth()) });
    }
}

// The aggregate analogue of collect_stream_chunks's per-operand loop above:
// flatten a dynamically-sized unpacked aggregate lvalue (a struct or fixed
// array with a queue / dynamic array / string member somewhere inside) into
// destination-order chunks, recursing through fixed-size UnpackedArray /
// Struct layers (the only ones that can still contain a dynamic member) and
// pushing one chunk per leaf. Only reached once collect_stream_chunks has
// already established the aggregate is not fixed size, so a leaf's own
// sub-aggregate is never itself dynamic without eventually bottoming out at
// a queue / dynamic array / string leaf.
void Lowerer::collect_agg_stream_chunks(ir::Place                 lv,
                                        ir::Ref                   ty,
                                        std::vector<StreamChunk>& out,
                                        hir::Builder&             b,
                                        ir::SourceLoc             l) {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
    if (t.kind == ir::Type::Kind::UnpackedArray) {
        const uint32_t n = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
        for (uint32_t k = 0; k < n; ++k) {
            const int32_t coord =
              t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k);
            const ir::Index idx = b.constant(
              module_.pool.put_int(make_int_type(32, false), static_cast<uint64_t>(static_cast<int64_t>(coord))), l);
            collect_agg_stream_chunks(b.elem_select(lv, idx, ty, l), t.element, out, b, l);
        }
        return;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        const auto fields = module_.pool.struct_fields(t.fields_id);
        for (uint32_t i = 0; i < fields.size(); ++i) {
            collect_agg_stream_chunks(b.member_select(lv, i, ty, l), fields[i].type, out, b, l);
        }
        return;
    }
    if (t.kind == ir::Type::Kind::Assoc) {
        // TODO: stream an associative-array member (LRM 6.24.3, 11.4.14.1), as for
        // an associative-array operand (collect_stream_chunks).
        unsupported(E(106), "streaming an associative-array aggregate member is not supported (LRM 11.4.14.1)");
    }
    if (t.kind == ir::Type::Kind::Queue || t.kind == ir::Type::Kind::DynArray) {
        StreamChunk c{ .kind = StreamChunk::Kind::Elems, .elems = lv, .ty = ty };
        if (storage_class(t.element) == StorageClass::String) {
            c.elem_is_str = true;
        } else {
            c.width = stream_granule_width(t);
        }
        out.push_back(c);
        return;
    }
    if (storage_class(ty) == StorageClass::String) {
        out.push_back({ .kind = StreamChunk::Kind::Str, .value = b.load(lv, l) });
        return;
    }
    if (storage_class(ty) != StorageClass::Plane || module_.pool.is_float(ty)) {
        // Mirrors serialize_agg_lvalue's own guard for the fixed-size case.
        unsupported(E(103), "streaming a non-integral aggregate leaf is not supported");
    }
    out.push_back({ .kind = StreamChunk::Kind::Fixed, .value = b.load(lv, l), .width = module_.pool.layout(ty).width });
}

// A string destination takes whole bytes only.
void Lowerer::check_stream_byte_multiple(uint32_t w) {
    if (w % 8 != 0) {
        // TODO: LRM 11.4.14 rounds a string destination up to whole bytes
        // (slang: width = ceil(bits / 8)), so the leftover bits need their pad
        // side pinned down against the LRM text before this can be more than a
        // guess.
        unsupported(E(107),
                    "streaming a " + std::to_string(w) +
                      "-bit operand into a string is not supported (not a whole number of bytes)");
    }
}

// Build the stream into a string value (LRM 11.4.14): a string destination is
// byte-granular, so each chunk appends a whole number of bytes, most
// significant first. A whole string operand appends in one concat -- which is
// what makes `s = {>>{string_q}}` the join it looks like, at one runtime call
// per element instead of per byte.
ir::Index Lowerer::stream_to_string(std::span<const StreamChunk> chunks, hir::Builder& b, ir::SourceLoc l) {
    const TempCell  out    = make_temp_cell(module_.pool.string_type, "stream_str");
    const ir::Place out_lv = out.lv(b, l);
    const ir::Index empty  = b.constant(string_value_ref(""), l);
    b.assign(out_lv, empty, l);
    const auto append_str = [&](ir::Index sv) {
        const std::array<ir::Index, 2> parts{ b.load(out.lv(b, l), l), sv };
        const ir::Place                dst    = out.lv(b, l);
        const ir::Index                joined = b.concat(parts, l);
        b.assign(dst, joined, l);
    };
    const auto append_packed = [&](ir::Index v, uint32_t w) {
        check_stream_byte_multiple(w);
        b.str_write(hir::Inst::Tag::StrAppendPacked, out.lv(b, l), v, l);
    };
    for (const StreamChunk& c : chunks) {
        switch (c.kind) {
            case StreamChunk::Kind::Fixed:
                append_packed(c.value, c.width);
                break;
            case StreamChunk::Kind::Str:
                append_str(c.value);
                break;
            case StreamChunk::Kind::Elems:
                // Checked before the loop is emitted, so the diagnostic names
                // the element width rather than appearing mid-body.
                if (!c.elem_is_str) {
                    check_stream_byte_multiple(c.width);
                }
                emit_elem_loop(*c.elems, c.ty, b, l, [&](ir::Place elem) {
                    const ir::Index v = b.load(elem, l);
                    if (c.elem_is_str) {
                        append_str(v);
                    } else {
                        append_packed(v, c.width);
                    }
                });
                break;
        }
    }
    return b.load(out.lv(b, l), l);
}

// How many `g`-bit granules the stream yields, as a runtime value. Only a
// dynamic array needs it (it is allocated to size, not pushed onto).
ir::Index Lowerer::stream_granule_count(std::span<const StreamChunk> chunks,
                                        uint32_t                     g,
                                        hir::Builder&                b,
                                        ir::SourceLoc                l) {
    using T           = hir::Inst::Tag;
    const ir::Ref i32 = make_int_type(32, false);
    ir::Index     total{};
    // A character is 8 bits (LRM 11.4.14), so n characters are 8n bits: 8n / g granules of g bits.
    const auto granules_of_chars = [&](ir::Index chars) {
        const ir::Index bits = b.binary(T::Mul, chars, b.constant(module_.pool.put_int(i32, 8), l), l);
        return b.binary(T::UDiv, bits, b.constant(module_.pool.put_int(i32, g), l), l);
    };
    for (const StreamChunk& c : chunks) {
        ir::Index add{};
        if (c.kind == StreamChunk::Kind::Str) {
            add = granules_of_chars(b.convert(b.unary(T::StrLen, c.value, l), i32, true, l));
        } else if (c.kind == StreamChunk::Kind::Fixed) {
            add = b.constant(module_.pool.put_int(i32, c.width / g), l);
        } else if (c.elem_is_str) {
            // A string per element: only the run can add the lengths up.
            const TempCell  acc      = make_temp_cell(i32, "stream_cnt");
            const ir::Place acc_lv   = acc.lv(b, l);
            const ir::Index acc_init = b.constant(module_.pool.put_int(i32, 0), l);
            b.assign(acc_lv, acc_init, l);
            emit_elem_loop(*c.elems, c.ty, b, l, [&](ir::Place elem) {
                const ir::Index len =
                  granules_of_chars(b.convert(b.unary(T::StrLen, b.load(elem, l), l), i32, true, l));
                const ir::Place slot = acc.lv(b, l);
                const ir::Index cur  = b.load(acc.lv(b, l), l);
                const ir::Index next = b.binary(T::Add, cur, len, l);
                b.assign(slot, next, l);
            });
            add = b.load(acc.lv(b, l), l);
        } else {
            const ir::Index size  = b.container_size(*c.elems, l);
            const ir::Index count = b.convert(size, i32, true, l);
            const ir::Index per   = b.constant(module_.pool.put_int(i32, c.width / g), l);
            add                   = b.binary(T::Mul, count, per, l);
        }
        total = total == ir::Index{} ? add : b.binary(T::Add, total, add, l);
    }
    return total == ir::Index{} ? b.constant(module_.pool.put_int(i32, 0), l) : total;
}

// `q = {>>{...}}`: push the stream's granules onto an already-cleared queue
// handle (materialize_queue_rvalue owns the clear, as it does for `{q, e}`).
void Lowerer::stream_fill_queue(ir::Place                    dst,
                                std::span<const StreamChunk> chunks,
                                ir::Ref                      qty,
                                hir::Builder&                b,
                                ir::SourceLoc                l) {
    const ir::Type qt = std::get<ir::Type>(module_.pool.get(qty));
    const uint32_t g  = stream_granule_width(qt);
    walk_stream_granules(chunks, g, qt.element, b, l, [&](ir::Index v) {
        b.queue_push(dst, v, /*front=*/false, qty, l);
    });
}

// `d = {>>{...}}`: a dynamic array is sized then filled, so the granules are
// counted first and stored by index (no push exists). It is built aside and moved
// into `dst`, which the stream may read (`d = {>>{d, x}}`).
void Lowerer::stream_fill_dynarr(ir::Place                    dst,
                                 std::span<const StreamChunk> chunks,
                                 ir::Ref                      aty,
                                 hir::Builder&                b,
                                 ir::SourceLoc                l) {
    using T            = hir::Inst::Tag;
    const ir::Type at = std::get<ir::Type>(module_.pool.get(aty));
    const uint32_t g  = stream_granule_width(at);
    const ir::Ref  i32 = make_int_type(32, false);
    const ir::Place built = make_arg_temp(aty, b, l);
    b.dyn_array_new(built, stream_granule_count(chunks, g, b, l), std::nullopt, aty, l);
    const TempCell  idx      = make_temp_cell(i32, "stream_o");
    const ir::Place idx_lv   = idx.lv(b, l);
    const ir::Index idx_init = b.constant(module_.pool.put_int(i32, 0), l);
    b.assign(idx_lv, idx_init, l);
    walk_stream_granules(chunks, g, at.element, b, l, [&](ir::Index v) {
        const ir::Index k = b.load(idx.lv(b, l), l);
        b.assign(b.elem_select(built, k, aty, l), v, l);
        const ir::Place slot = idx.lv(b, l);
        const ir::Index one  = b.constant(module_.pool.put_int(i32, 1), l);
        const ir::Index next = b.binary(T::Add, k, one, l);
        b.assign(slot, next, l);
    });
    b.container_move(dst, built, l);
}

// LRM 11.4.14.2 block reversal, applied to one bit's position in a
// dynamically-sized stream: `p` (the bit's 0-based index in the
// un-reordered `>>`-order generic stream, 0 = MSB) maps to its index after
// reversing `slice`-bit blocks, counted from the stream's right (LSB) end,
// with a possibly-smaller final (leftmost) block (11.4.14.1's "no padding
// or truncation"). Identity when `slice == 0` (`>>`: no reordering).
// `nfull`/`leftover` are `w / slice` / `w % slice`, hoisted by the caller
// since neither depends on `p`.
ir::Index Lowerer::stream_reorder_pos(ir::Index     p,
                                      ir::Index     w,
                                      ir::Index     nfull,
                                      ir::Index     leftover,
                                      uint32_t      slice,
                                      hir::Builder& b,
                                      ir::SourceLoc l) {
    if (slice == 0) {
        return p;
    }
    using T             = hir::Inst::Tag;
    const ir::Ref   i32 = make_int_type(32, false);
    const ir::Index s   = b.constant(module_.pool.put_int(i32, slice), l);
    const ir::Index one = b.constant(module_.pool.put_int(i32, 1), l);
    // Distance from the stream's right (LSB) end -- blocks are formed
    // starting there (LRM 11.4.14.2) -- then which block `p` falls in and
    // its offset within that block.
    const ir::Index d   = b.binary(T::Sub, b.binary(T::Sub, w, one, l), p, l);
    const ir::Index blk      = b.binary(T::SDiv, d, s, l);
    const ir::Index r        = b.binary(T::SMod, d, s, l);
    const ir::Index blk_size = b.select(b.binary(T::Eq, blk, nfull, l), leftover, s, l);
    const ir::Index offset  = b.binary(T::Sub, b.binary(T::Sub, blk_size, one, l), r, l);
    // Preceding (lower-index) blocks are always full-size `s`, partial or
    // not, since only the highest-index block can be partial.
    return b.binary(T::Add, b.binary(T::Mul, blk, s, l), offset, l);
}

// LRM 11.4.14: "If the target represents a fixed-size variable that is
// narrower [...] than the stream, an error shall be generated." `w` is a
// run-time value here (the stream is dynamically sized), so the check --
// and the report -- happen at run time, the same shape as `mailbox`'s
// negative-bound check elsewhere in this file. Verilator 5.050
// instead truncates silently here (low bits kept, both directions, no
// diagnostic); the LRM's own worked example is unambiguous (`int j =
// {>>{a,b,c}};` with a,b,c a 32-bit `int` each, "error: j is 32 bits < 96
// bits"), so Clotho reports rather than matching Verilator.
void Lowerer::check_stream_fits_fixed(ir::Index                               w,
                                      uint32_t                                tw,
                                      const StreamingConcatenationExpression& sc,
                                      hir::Builder&                           b,
                                      ir::SourceLoc                           l) {
    using T             = hir::Inst::Tag;
    const ir::Ref   i32 = make_int_type(32, false);
    const ir::Index bad = b.binary(T::SGt, w, b.constant(module_.pool.put_int(i32, tw), l), l);
    b.open_region();
    {
        const std::string banner = banner_at(sc.sourceRange.start());
        emit_report(b,
                    static_cast<uint32_t>(ir::Severity::Fatal),
                    banner_at(sc.sourceRange.start()),
                    "streaming concatenation source is wider than its fixed-size target (LRM 11.4.14)",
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

// Build a fixed-width value from a dynamically-sized stream (LRM 11.4.14,
// 11.4.14.3): the operand widths are runtime values, so the generic stream
// is walked bit by bit (walk_stream_granules at granule size 1, shared with
// the string/queue/dynamic-array destinations above) rather than
// concatenated at compile time the way the fixed-size lower_streaming_concat
// above does. Each bit's final position folds in both the `<<` block
// reversal (stream_reorder_pos) and the left-align-into-target placement
// (LRM 11.4.14: narrower than a fixed target is padded with zero on the
// right, i.e. the stream occupies the target's MSBs) into one runtime shift
// amount, so no intermediate stream buffer is needed.
ir::Index Lowerer::stream_to_fixed(std::span<const StreamChunk>            chunks,
                                   const StreamingConcatenationExpression& sc,
                                   ir::Ref                                 target_ty,
                                   hir::Builder&                           b,
                                   ir::SourceLoc                           l) {
    using T              = hir::Inst::Tag;
    const ir::Ref  i32   = make_int_type(32, false);
    const uint32_t slice = static_cast<uint32_t>(sc.getSliceSize());
    const uint32_t tw    = module_.pool.layout(target_ty).width;
    const bool     four  = module_.pool.layout(target_ty).domain == ir::Domain::Four;

    const ir::Index w = stream_granule_count(chunks, /*g=*/1, b, l);
    check_stream_fits_fixed(w, tw, sc, b, l);
    ir::Index nfull{};
    ir::Index leftover{};
    if (slice > 0) {
        const ir::Index s = b.constant(module_.pool.put_int(i32, slice), l);
        nfull             = b.binary(T::SDiv, w, s, l);
        leftover          = b.binary(T::SMod, w, s, l);
    }

    // Accumulate in an unsigned width-`tw` type, as the fixed-size
    // lower_streaming_concat does: the bits are not a signed number until the
    // final conversion to `target_ty`.
    const ir::Ref   acc_ty   = make_int_type(tw, four);
    const TempCell  acc      = make_temp_cell(acc_ty, "stream_acc");
    const ir::Place acc_lv   = acc.lv(b, l);
    const ir::Index acc_init = b.constant(module_.pool.put_int(acc_ty, 0), l);
    b.assign(acc_lv, acc_init, l);
    const TempCell  pos      = make_temp_cell(i32, "stream_p");
    const ir::Place pos_lv   = pos.lv(b, l);
    const ir::Index pos_init = b.constant(module_.pool.put_int(i32, 0), l);
    b.assign(pos_lv, pos_init, l);

    const ir::Ref bit_ty = make_int_type(1, four);
    walk_stream_granules(chunks, /*g=*/1, bit_ty, b, l, [&](ir::Index bit_v) {
        const ir::Index p       = b.load(pos.lv(b, l), l);
        const ir::Index new_pos = stream_reorder_pos(p, w, nfull, leftover, slice, b, l);
        const ir::Index at      = b.binary(T::Sub, b.constant(module_.pool.put_int(i32, tw - 1), l), new_pos, l);
        // Written as a bit, which keeps a z (LRM 11.4.14 only moves bits).
        b.assign(b.bit_select(acc.lv(b, l), at, l), bit_v, l);
        const ir::Place pos_dst  = pos.lv(b, l);
        const ir::Index one      = b.constant(module_.pool.put_int(i32, 1), l);
        const ir::Index pos_next = b.binary(T::Add, p, one, l);
        b.assign(pos_dst, pos_next, l);
    });
    return b.convert(b.load(acc.lv(b, l), l), target_ty, false, l);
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
    if (is_string_expr(d) || is_queue(d) || is_dyn_array(d)) {
        if (when.at == hir::When::Nonblocking) {
            // TODO: a string / queue / dynamic-array operand of a nonblocking streaming
            // target. The greedy destination is rebuilt in place from the trimmed stream
            // (unpack_stream_dynamic_dest: it resizes a container, writes it, then fills
            // it), which is not one deferrable leaf store; a timed update needs the
            // deferred record's owned-handle tail class
            // (docs/design/intra-assignment-timing.md, R3).
            unsupported(E(109),
                        "a nonblocking assignment to a streaming target with a string, queue or "
                        "dynamic-array operand is not supported");
        }
        const uint32_t bits = u.dyn_taken ? 0 : u.dyn_bits;
        u.dyn_taken         = true;
        unpack_stream_dynamic_dest(target, bits, u, b, l);
        return;
    }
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

// The greedy destination: it takes every bit the fixed-size destinations left
// over (LRM 11.4.14.3), and a second one takes none.
void Lowerer::unpack_stream_dynamic_dest(const AssignTarget& target,
                                         uint32_t            bits,
                                         StreamUnpack&       u,
                                         hir::Builder&       b,
                                         ir::SourceLoc       l) {
    const ir::Place dst = std::get<ir::Place>(target.storage);
    if (is_string_expr(*target.expr)) {
        b.assign(dst, b.constant(string_value_ref(""), l), l);
        if (bits == 0) {
            return;
        }
        check_stream_byte_multiple(bits);
        // One call: the whole run of bytes is contiguous in the source.
        b.str_write(
          hir::Inst::Tag::StrAppendPacked, dst, take_stream_bits(u, bits, make_int_type(bits, false), b, l), l);
        return;
    }
    const ir::Ref   cty = lower_type(*target.expr->type);
    const ir::Type  ct  = std::get<ir::Type>(module_.pool.get(cty));
    const uint32_t  g   = stream_granule_width(ct);
    const uint32_t  n   = bits / g;
    if (ct.kind == ir::Type::Kind::Queue) {
        b.container_reset(dst, l);
        for (uint32_t k = 0; k < n; ++k) {
            b.queue_push(dst, take_stream_bits(u, g, ct.element, b, l), /*front=*/false, cty, l);
        }
        return;
    }
    const ir::Ref i32 = make_int_type(32, false);
    b.dyn_array_new(dst, b.constant(module_.pool.put_int(i32, n), l), std::nullopt, cty, l);
    for (uint32_t k = 0; k < n; ++k) {
        const ir::Index idx   = b.constant(module_.pool.put_int(i32, k), l);
        const ir::Place slot  = b.elem_select(dst, idx, cty, l);
        const ir::Index chunk = take_stream_bits(u, g, ct.element, b, l);
        b.assign(slot, chunk, l);
    }
}

// `{>>{...}} = rhs` / `{<<S{...}} = rhs`.
void Lowerer::store_stream_target(const StreamingConcatenationExpression& sc,
                                  const Expression&                       rhs_expr,
                                  ir::Index                               rhs,
                                  hir::Builder&                           b,
                                  ir::SourceLoc                           l,
                                  WriteWhen                               when) {
    for (const auto& stream : sc.streams()) {
        if (stream.withExpr) {
            unsupported(E(104), "streaming concatenation `with` clause is not supported");
        }
    }
    if (rhs_expr.kind == ExpressionKind::Streaming || !rhs_expr.type->isFixedSize() ||
        !rhs_expr.type->isBitstreamType()) {
        // TODO: a dynamically sized source (a queue / string / another stream on
        // the right). The bit count is then a runtime value, so the destination
        // widths cannot be resolved at lower time the way they are below.
        unsupported(E(110), "streaming assignment from a dynamically-sized source is not supported");
    }
    const auto src_w = static_cast<uint32_t>(rhs_expr.type->getBitstreamWidth());
    const auto tgt_w = static_cast<uint32_t>(sc.getBitstreamWidth());
    uint32_t   dyn   = 0;
    if (const auto g = first_dynamic_dest_granule(sc)) {
        // Round down: the leftover must divide into whole elements, and the
        // remainder stays unconsumed (slang does the same, `do not exceed
        // srcSize`).
        dyn = src_w > tgt_w ? ((src_w - tgt_w) / *g) * *g : 0;
    }
    const uint32_t used = tgt_w + dyn;
    if (used > src_w) {
        // 11.4.14.3: "if more bits are needed than are provided by the source
        // expression, an error shall be generated." slang rejects this when both
        // sides are fixed; a target with a dynamically sized operand reaches here.
        illegal(E(111), "streaming assignment source is narrower than its target (LRM 11.4.14.3)");
    }
    // Take the leftmost `used` bits: the low src_w - used are discarded.
    StreamUnpack u{ .src = rhs, .pos = used, .dyn_bits = dyn };
    if (src_w > used) {
        const ir::Index sh = b.constant(module_.pool.put_int(make_int_type(32, false), src_w - used), l);
        u.src              = b.binary(hir::Inst::Tag::Srl, rhs, sh, l);
    }
    u.src = b.convert(u.src, make_int_type(used, rhs_expr.type->isFourState()), false, l);
    if (const uint64_t s = sc.getSliceSize(); s > 0) {
        if (used % s != 0) {
            // TODO: `{<<S{...}}` where S does not divide the stream. slang's
            // unpack reorder puts the partial block FIRST (Bitstream::reOrder
            // with a non-zero unpackWidth), the opposite end from
            // Tag::StreamReverse's pack-direction slicing.
            unsupported(E(112), "slice size that does not divide a streaming assignment target is not supported");
        }
        u.src = b.stream_reverse(u.src, static_cast<uint32_t>(s), l);
    }
    std::vector<AssignTarget> targets;
    bind_stream_targets(sc, targets, b);
    for (const AssignTarget& target : targets) {
        unpack_stream_dest(target, u, b, l, when);
    }
}

} // namespace clotho::lower
