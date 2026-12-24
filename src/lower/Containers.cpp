// Dynamic arrays, queues, associative arrays, array methods and streaming.

#include "lower/Lowerer.h"

namespace clotho::lower {

// `arr = new[n]` / `arr = new[n](src)` (LRM 7.5 / 7.5.1) construction into an
// already-lvalue-resolved dynamic-array handle `dst`: (re)allocate to `n`
// elements, each the element type's default (rt_dynarr_new), then for the
// copy-constructor form deep-copy the low `min(n, src.size())` from `src`
// and default-fill the rest (rt_dynarr_new_copy, dyn_array_new's `has_init`
// arm). `new[n]('{...}')` is a third shape: the pattern is a literal, not a
// copyable handle, so it allocates bare and fills element-wise instead.
// Shared by the statement-assignment form (lower_dyn_array_assign) and the
// declaration-initializer / handle-member-store form (emit_handle_member_copy
// -- an automatic, static, module-scope or class-property `T x = new[n]`),
// so a change to sizing / truncate / fill semantics cannot land in only one
// of them.
void Lowerer::emit_dyn_array_new_expr(ir::Place                             dst,
                                      const slang::ast::NewArrayExpression& na,
                                      ir::Ref                               aty,
                                      hir::Builder&                         b,
                                      ir::SourceLoc                         l) {
    const ir::Index   size = as_signed_number(lower_expr(na.sizeExpr(), b), *na.sizeExpr().type, b, l);
    const Expression* init = na.initExpr();
    if (init != nullptr && as_assignment_pattern(*init) != nullptr) {
        // `new[N]('{...}')`: allocate N default-filled, then store each
        // pattern element at its position (a shorter pattern leaves the tail
        // at the element default; a longer one is truncated to N). The init
        // is a literal, not a copyable handle.
        b.dyn_array_new(dst, size, std::nullopt, aty, l);
        emit_dyn_pattern_fill(dst, aty, *as_assignment_pattern(*init), b, l);
    } else if (init != nullptr) {
        b.dyn_array_new(dst, size, lower_lvalue(*init, b, Access::Read), aty, l);
    } else {
        b.dyn_array_new(dst, size, std::nullopt, aty, l);
    }
}

// Copy a FIXED-size unpacked array's `n` elements, in order, position-wise
// into an already-ALLOCATED (size >= n) dynamic-array handle `dst` (LRM
// 7.5.1's resizeable assignment `d = f`, both the statement-assignment
// and the declaration-initializer / handle-member-store form). The
// caller allocates first (dyn_array_new for a whole assign, an
// already-sized `new[N]` frame for a decl-init) -- this only fills.
// `src` may be ANY supported fixed-array rvalue shape (a variable, a
// constant-bounds or indexed slice); lower_array_operand resolves all
// three to an array lvalue.
void Lowerer::emit_fixed_array_into_dynarr(ir::Place         dst,
                                           const Expression& src,
                                           ir::Ref           dst_ty,
                                           uint32_t          n,
                                           hir::Builder&     b,
                                           ir::SourceLoc     l) {
    emit_fixed_place_into_dynarr(dst, lower_array_operand(src, b), lower_type(*src.type), dst_ty, n, b, l);
}

// The fill of emit_fixed_array_into_dynarr from an array place already lowered.
void Lowerer::emit_fixed_place_into_dynarr(ir::Place     dst,
                                           ir::Place     src_lv,
                                           ir::Ref       src_ty,
                                           ir::Ref       dst_ty,
                                           uint32_t      n,
                                           hir::Builder& b,
                                           ir::SourceLoc l) {
    const ir::Type st  = std::get<ir::Type>(module_.pool.get(src_ty));
    const ir::Type dt  = std::get<ir::Type>(module_.pool.get(dst_ty));
    const ir::Ref  i32 = make_int_type(32, false);
    for (uint32_t k = 0; k < n; ++k) {
        const ir::Place dst_el = b.elem_select(dst, b.constant(module_.pool.put_int(i32, k), l), dst_ty, l);
        const ir::Place src_el = b.elem_select(src_lv, elem_coord_const(st, k, b, l), src_ty, l);
        emit_agg_copy(dst_el, src_el, dt.element, hir::Inst::Tag::Store, b, l);
    }
}

// `dst = src` for a dynamic array or queue `dst` of type `dst_ty` and a fixed-size array
// place `src` of type `src_ty`: the whole assignment of LRM 7.5.1 and 7.10.2, which gives
// `dst` the array's size. Place to place, for a formal's copy-out; the expression form
// is lower_dyn_array_assign / emit_handle_member_copy.
void Lowerer::emit_fixed_place_into_container(ir::Place     dst,
                                              ir::Ref       dst_ty,
                                              ir::Place     src_lv,
                                              ir::Ref       src_ty,
                                              hir::Builder& b,
                                              ir::SourceLoc l) {
    const ir::Type st  = std::get<ir::Type>(module_.pool.get(src_ty));
    const auto     n   = static_cast<uint32_t>((st.left <= st.right ? st.right - st.left : st.left - st.right) + 1);
    const ir::Ref  i32 = make_int_type(32, false);
    if (std::get<ir::Type>(module_.pool.get(dst_ty)).kind == ir::Type::Kind::Queue) {
        const ir::Type  qt   = std::get<ir::Type>(module_.pool.get(dst_ty));
        const ir::Ref   daty = dyn_array_type(qt.element, qt.elem_signed);
        const ir::Place tmp  = make_arg_temp(daty, b, l);
        b.dyn_array_new(tmp, b.constant(module_.pool.put_int(i32, n), l), std::nullopt, daty, l);
        emit_fixed_place_into_dynarr(tmp, src_lv, src_ty, daty, n, b, l);
        b.queue_copy_dynarr(dst, tmp, dst_ty, l);
        return;
    }
    b.dyn_array_new(dst, b.constant(module_.pool.put_int(i32, n), l), std::nullopt, dst_ty, l);
    emit_fixed_place_into_dynarr(dst, src_lv, src_ty, dst_ty, n, b, l);
}

// The same for the expression `src`, a fixed-size array variable or slice, as the actual
// of an input formal.
void Lowerer::emit_fixed_array_into_container(ir::Place         dst,
                                              ir::Ref           dst_ty,
                                              const Expression& src,
                                              hir::Builder&     b,
                                              ir::SourceLoc     l) {
    emit_fixed_place_into_container(dst, dst_ty, lower_array_operand(src, b), lower_type(*src.type), b, l);
}

// Copy a FIXED-size unpacked array's elements, in order, into a queue
// handle `dst` (LRM 7.10.2's whole assignment from a fixed array). No
// direct runtime path exists (rt_queue_append_range only walks an
// rt_queue source); stage through a temp dynamic array of the same
// element type/size -- emit_fixed_array_into_dynarr, the exact fill the
// dynamic-array-target case uses -- and reuse queue_copy_dynarr, the
// already-proven dynarr -> queue path. `dst` is cleared inside
// queue_copy_dynarr's runtime call, matching every other whole-queue
// assignment source.
void Lowerer::emit_fixed_array_into_queue(ir::Place         dst,
                                          const Expression& src,
                                          ir::Ref           queue_ty,
                                          hir::Builder&     b,
                                          ir::SourceLoc     l) {
    const auto&   fty = src.type->getCanonicalType().as<slang::ast::FixedSizeUnpackedArrayType>();
    const auto      n    = static_cast<uint32_t>(fty.range.width());
    const ir::Type  qt   = std::get<ir::Type>(module_.pool.get(queue_ty));
    const ir::Ref   daty = dyn_array_type(qt.element, qt.elem_signed);
    const ir::Place tmp  = make_arg_temp(daty, b, l);
    const ir::Ref   i32  = make_int_type(32, false);
    b.dyn_array_new(tmp, b.constant(module_.pool.put_int(i32, n), l), std::nullopt, daty, l);
    emit_fixed_array_into_dynarr(tmp, src, daty, n, b, l);
    b.queue_copy_dynarr(dst, tmp, queue_ty, l);
}

// Whole dynamic-array assignment (LRM 7.5): `arr = new[n]` / `arr = new[n](src)`
// (allocate + optional element copy) or `arr = other` (deep copy). Element
// writes (`arr[i] = x`) are ordinary Stores over an ElemSelect and do not
// reach here.
ir::Place Lowerer::lower_dyn_array_assign(const AssignmentExpression& a, hir::Builder& b) {
    const ir::SourceLoc l   = loc(a);
    const ir::Place     dst = lower_lvalue(a.left(), b, Access::Write);
    const ir::Ref       aty = lower_type(*a.left().type);
    if (a.isNonBlocking()) {
        // `d <= other` (LRM 7.5, 10.4.2): a container's value is a heap handle,
        // so there is no plane-shaped shadow to stage into. The Active region
        // deep-copies the source into a staging handle and the NBA region moves
        // that into the live one -- HandleCopyNb, shared with queues and
        // associative arrays.
        if (is_dyn_array(a.right()) && is_struct_lvalue_shape(unwrap_conversion(a.right()))) {
            b.handle_copy_nb(dst, lower_lvalue(unwrap_conversion(a.right()), b, Access::Read), aty, l);
            return dst;
        }
        if (as_assignment_pattern(a.right()) != nullptr || a.right().kind == ExpressionKind::NewArray) {
            // `d <= '{e0, e1, ...}` / `d <= new[n]` / `d <= new[n](src)`
            // (confirmed against a real design: uvm_id_register's
            // `id_register_value <= '{'ha0, 'ha1, ...}` in reg_dut.sv,
            // nonblocking-assigning a pattern literal straight into a
            // dynamic array). Neither shape is a copyable handle -- a
            // pattern literal fills element-by-element and `new[n]`
            // allocates -- so, unlike the plain-variable case above,
            // there is no existing handle to stage. Build the value into
            // a FRESH temp handle at Active-region time (the exact
            // blocking-assignment machinery below, redirected at the
            // scratch handle instead of `dst`), then feed that temp
            // through the same HandleCopyNb the plain-variable case
            // uses: the NBA-region commit is a cheap handle move either
            // way, whether the Active-region side built it in place or
            // deep-copied it. Mirrors materialize_queue_rvalue's
            // "materialize into a temp, then move" shape for a queue.
            const ir::Place tmp = make_arg_temp(aty, b, l);
            if (as_assignment_pattern(a.right()) != nullptr) {
                emit_agg_store(tmp, aty, a.right(), hir::Inst::Tag::Store, b, l);
            } else {
                emit_dyn_array_new_expr(tmp, a.right().as<slang::ast::NewArrayExpression>(), aty, b, l);
            }
            b.handle_copy_nb(dst, tmp, aty, l);
            return dst;
        }
        unsupported("nonblocking assignment to a dynamic array is only supported from another "
                    "dynamic-array variable, a `'{...}` literal, or `new[n]`");
    }
    emit_dyn_array_store(dst, aty, a.right(), b, l);
    return dst;
}

// The BLOCKING half of a whole-container store, `dst = rhs`, split out of the
// three lower_*_assign paths so a SYNTHESIZED store reaches exactly the same
// rules with no AssignmentExpression to hand them. Two callers need that: a
// randsequence production returning a container (LRM 18.17.7), whose `return`
// has an expression and a frame slot but no assignment node, and the once-only
// copy-in of a container argument to an interleaved production (18.17.5).
//
// The nonblocking halves stay with their statements: an NBA stages a handle and
// commits it in the NBA region, which no synthesized store wants.
//
// (`emit_handle_member_copy` covers the neighbouring DECLARATION-INITIALIZER
// form. It is deliberately not folded in here: it treats `new[N]` as
// construction rather than assignment and refuses the pattern / conditional
// sources these accept, so the two are not interchangeable.)
void Lowerer::emit_container_store(ir::Place dst, ir::Ref ty, const Expression& rhs, hir::Builder& b, ir::SourceLoc l) {
    switch (std::get<ir::Type>(module_.pool.get(ty)).kind) {
        case ir::Type::Kind::DynArray:
            emit_dyn_array_store(dst, ty, rhs, b, l);
            return;
        case ir::Type::Kind::Queue:
            emit_queue_store(dst, ty, rhs, b, l);
            return;
        case ir::Type::Kind::Assoc:
            emit_assoc_store(dst, ty, rhs, b, l);
            return;
        default:
            internal_error("internal: whole-container store on a non-container type");
    }
}

void Lowerer::emit_dyn_array_store(ir::Place         dst,
                                   ir::Ref           aty,
                                   const Expression& rhs_expr,
                                   hir::Builder&     b,
                                   ir::SourceLoc     l) {
    // `d = '{e0, e1, ...}` (LRM 10.9): the source is an assignment-pattern
    // literal, not another handle — materialize it element-wise rather than
    // deep-copying a handle (emit_handle_literal_init allocates + stores).
    if (as_assignment_pattern(rhs_expr) != nullptr) {
        emit_agg_store(dst, aty, rhs_expr, hir::Inst::Tag::Store, b, l);
        return;
    }
    if (rhs_expr.kind == ExpressionKind::NewArray) {
        emit_dyn_array_new_expr(dst, rhs_expr.as<slang::ast::NewArrayExpression>(), aty, b, l);
        return;
    }
    if (unwrap_conversion(rhs_expr).kind == ExpressionKind::Streaming) {
        // `d = {>>{...}}` (LRM 11.4.14): sized to the stream's element count,
        // then filled in stream order.
        std::vector<StreamChunk> chunks;
        collect_stream_chunks(unwrap_conversion(rhs_expr).as<StreamingConcatenationExpression>(), chunks, b, l);
        stream_fill_dynarr(dst, chunks, aty, b, l);
        return;
    }
    const Expression& rhs = unwrap_conversion(rhs_expr);
    if (is_queue(rhs)) {
        // `d = q` (LRM 7.5.1's resizeable assignment): allocate to the
        // queue's RUNTIME size() and deep-copy, ring-indexed source into
        // linear destination -- rt_dynarr_assign_queue, the mirror of
        // rt_queue_assign_dynarr (queue = dynamic array). materialize_queue_rvalue
        // resolves ANY queue rvalue shape (a variable, a slice, a
        // concatenation) to a handle lvalue, matching the plain-dynarr
        // fallback below.
        b.dyn_array_copy_queue(dst, materialize_queue_rvalue(rhs, b), aty, l);
        return;
    }
    if (is_unpacked_array(rhs)) {
        // `d = f` (LRM 7.5.1's resizeable assignment): a FIXED-size
        // unpacked array's element count is a COMPILE-TIME constant,
        // unlike a queue's runtime size() -- allocate to that count bare
        // (default-filled, like `new[n]` with no init source), then copy
        // position-wise.
        const auto&   fty = rhs.type->getCanonicalType().as<slang::ast::FixedSizeUnpackedArrayType>();
        const auto    n   = static_cast<uint32_t>(fty.range.width());
        const ir::Ref i32 = make_int_type(32, false);
        b.dyn_array_new(dst, b.constant(module_.pool.put_int(i32, n), l), std::nullopt, aty, l);
        emit_fixed_array_into_dynarr(dst, rhs, aty, n, b, l);
        return;
    }
    // arr = other: deep copy the source handle (value semantics).
    b.dyn_array_copy(dst, lower_lvalue(rhs_expr, b, Access::Read), aty, l);
}

// Store each element of an assignment-pattern literal into an already-allocated
// dynamic array `dst` at its positional coordinate. Used for `new[N]('{...}')`
// where the array is sized to N and the pattern fills the low elements; a
// replicated pattern (`'{M{x}}`) expands its single stored copy M times.
void Lowerer::emit_dyn_pattern_fill(ir::Place                                          dst,
                                    ir::Ref                                            aty,
                                    const slang::ast::AssignmentPatternExpressionBase& pat,
                                    hir::Builder&                                      b,
                                    ir::SourceLoc                                      l) {
    const ir::Type t     = std::get<ir::Type>(module_.pool.get(aty));
    const auto     elems = pat.elements();
    const uint32_t n     = static_cast<uint32_t>(elems.size());
    const uint32_t reps =
      pat.kind == ExpressionKind::ReplicatedAssignmentPattern
        ? static_cast<uint32_t>(const_uint(pat.as<ReplicatedAssignmentPatternExpression>().count(),
                                           "an assignment-pattern replication count (LRM 10.9.1)"))
        : 1;
    for (uint32_t k = 0; k < n * reps; ++k) {
        const ir::Index idx = b.constant(module_.pool.put_int(make_int_type(32, false), k), l);
        emit_agg_store(b.elem_select(dst, idx, aty, l), t.element, *elems[k % n], hir::Inst::Tag::Store, b, l);
    }
}

// A dynamic-array built-in method used as an rvalue or statement (LRM 7.5).
// The receiver arrives as arguments()[0], like a string method.
ir::Operand Lowerer::lower_dyn_array_method(std::string_view      name,
                                            const CallExpression& call,
                                            hir::Builder&         b,
                                            ir::SourceLoc         l) {
    const ir::Place arr = lower_lvalue(*call.arguments()[0], b, method_access(name));
    const ir::Ref   aty = lower_type(*call.arguments()[0]->type);
    if (name == "size") {
        return b.convert(b.dyn_array_size(arr, aty, l), lower_type(*call.type), call.type->isSigned(), l);
    }
    if (name == "delete") {
        return b.dyn_array_delete(arr, aty, l);
    }
    if (name == "reverse") {
        return b.dyn_array_reverse(arr, aty, l);
    }
    if (name == "sort" || name == "rsort") {
        return lower_array_sort(name, call, arr, arr, b, l);
    }
    if (name == "shuffle") {
        return b.dyn_array_shuffle(arr, aty, l);
    }
    if (is_locator_method(name) || is_reduction_method(name)) {
        return lower_array_iter_method(name, call, arr, b, l);
    }
    // TODO: `map` (LRM 7.12.5).
    unsupported("dynamic array method '" + std::string(name) + "' is not supported");
}

// The LRM 7.12.1 array locator methods. All ten return a queue: of elements,
// or of `int` indices for the `_index` forms. `find*` require a `with` clause;
// min/max/unique take one optionally.
bool Lowerer::is_locator_method(std::string_view name) {
    return name == "find" || name == "find_index" || name == "find_first" || name == "find_first_index" ||
           name == "find_last" || name == "find_last_index" || name == "min" || name == "max" ||
           name == "unique" || name == "unique_index";
}

// The LRM 7.12.3 array reduction methods, which fold the array to one scalar.
bool Lowerer::is_reduction_method(std::string_view name) {
    return name == "sum" || name == "product" || name == "and" || name == "or" || name == "xor";
}

// The LRM 7.12.2 array ordering methods, which mutate the array in place.
bool Lowerer::is_ordering_method(std::string_view name) {
    return name == "reverse" || name == "sort" || name == "rsort" || name == "shuffle";
}

// A built-in method whose receiver is a container: a dynamic array (LRM 7.5), a
// queue (7.10.2), an associative array (7.9), or any of them carrying a 7.12
// manipulation method. The receiver arrives as arguments()[0] and the name
// carries no '$', like a string method. nullopt when the call is something
// else, so the rvalue, statement and lvalue paths can each fall through to
// their own next case. A user subroutine is never a container method, whatever
// its first argument.
std::optional<ir::Operand> Lowerer::lower_container_method(const CallExpression& call,
                                                           hir::Builder&         b,
                                                           ir::SourceLoc         l) {
    const std::string_view name = call.getSubroutineName();
    if (!call.isSystemCall() || name.empty() || name[0] == '$' || call.arguments().empty()) {
        return std::nullopt;
    }
    const Expression& recv = *call.arguments()[0];
    if (method_access(name) == Access::Write) {
        check_method_receiver_modifiable(name, recv);
    }
    if (is_dyn_array(recv)) {
        return lower_dyn_array_method(name, call, b, l);
    }
    if (is_queue(recv)) {
        return lower_queue_method(name, call, b, l);
    }
    if (is_assoc(recv)) {
        return lower_assoc_method(name, call, b, l);
    }
    // LRM 7.12 allows the manipulation methods on any unpacked array, and a
    // fixed-size one reaches none of the dispatches above: it has no handle,
    // so it is not a container in clotho's sense. Dispatched by name here, on
    // the path every caller shares, so it does not surface as "system call
    // used where a user subroutine was expected".
    if (is_unpacked_array(recv) &&
        (is_locator_method(name) || is_reduction_method(name) || is_ordering_method(name))) {
        return lower_fixed_array_method(name, call, b, l);
    }
    return std::nullopt;
}

// A locator (LRM 7.12.1), ordering (7.12.2) or reduction (7.12.3) method on a
// fixed-size unpacked array. 7.12 applies to "any unpacked array" and 7.12.2
// says so in as many words ("fixed or dynamically sized"). What a fixed
// receiver adds is that its indices are its DECLARED range rather than
// 0 .. n-1, which DeclIndexMap threads through both shapes below.
//
// The locator and reduction families read the receiver in place: they already
// walk it with elem_select, whose index is a declared-range coordinate for a
// fixed array (ir::ElemSelect), so the map is all they need.
//
// The ordering family borrows the dynamic-array implementations whole rather
// than growing a second copy of any of them: the elements are mirrored into a
// temporary dynamic array in declared-address order, reordered THERE, and
// copied back. That keeps a fixed receiver on the one implementation of each
// ordering method, including Fisher-Yates over the same process RNG stream.
// Only the `with` clause of a sort is evaluated on the array itself.
ir::Operand Lowerer::lower_fixed_array_method(std::string_view      name,
                                              const CallExpression& call,
                                              hir::Builder&         b,
                                              ir::SourceLoc         l) {
    const Expression& recv = *call.arguments()[0];
    const ir::Place   arr  = lower_lvalue(recv, b, method_access(name));
    if (is_locator_method(name) || is_reduction_method(name)) {
        return lower_array_iter_method(name, call, arr, b, l);
    }
    return lower_fixed_array_order(name, call, arr, b, l);
}

// reverse / sort / rsort / shuffle (LRM 7.12.2) on a fixed-size unpacked
// array, run over a mirror dynamic array (see lower_fixed_array_method).
ir::Operand Lowerer::lower_fixed_array_order(std::string_view      name,
                                             const CallExpression& call,
                                             ir::Place             arr,
                                             hir::Builder&         b,
                                             ir::SourceLoc         l) {
    const Expression&  recv = *call.arguments()[0];
    const DeclIndexMap map  = decl_index_map(recv);
    const ir::Ref      aty  = lower_type(*recv.type);
    const ir::Type     at   = std::get<ir::Type>(module_.pool.get(aty));
    // The mirror is a real dynamic array, so its element has to be one a
    // dynamic array admits. A fixed array's element type is one, bar any shape
    // guard_container_element still refuses, which this call then names.
    guard_container_element(
      recv.type->getArrayElementType()->getCanonicalType(), at.element, "fixed-size array ordering");

    const ir::Ref mty = dyn_array_type(at.element, at.elem_signed);
    const ir::Ref i32 = make_int_type(32, false);

    const ir::Place mirror = make_arg_temp(mty, b, l);
    b.dyn_array_new(mirror, iconst(i32, map.fixed_count, b, l), std::nullopt, mty, l);
    emit_fixed_mirror_copy(arr, aty, mirror, mty, map, /*to_mirror=*/true, b, l);

    if (name == "reverse") {
        b.dyn_array_reverse(mirror, mty, l);
    } else if (name == "shuffle") {
        b.dyn_array_shuffle(mirror, mty, l);
    } else {
        lower_array_sort(name, call, arr, mirror, b, l);
    }

    emit_fixed_mirror_copy(arr, aty, mirror, mty, map, /*to_mirror=*/false, b, l);
    b.dyn_array_delete(mirror, mty, l);
    return arr;
}

// Copy a fixed-size array's elements into the ordering mirror in
// declared-address order (mirror position p <- declared index
// first + step * p), or copy the reordered result back out. 7.12.2 reorders
// "the elements of the array", and for a fixed array that sequence is its
// declared one: leftmost index first, so a descending `int q[7:3]` puts index
// 7 at position 0 and sorts toward index 3.
void Lowerer::emit_fixed_mirror_copy(ir::Place           arr,
                                     ir::Ref             aty,
                                     ir::Place           mirror,
                                     ir::Ref             mty,
                                     const DeclIndexMap& map,
                                     bool                to_mirror,
                                     hir::Builder&       b,
                                     ir::SourceLoc       l) {
    using T                  = hir::Inst::Tag;
    const ir::Ref   er       = std::get<ir::Type>(module_.pool.get(aty)).element;
    const ir::Ref   i32      = make_int_type(32, false);
    const TempCell  pos      = make_temp_cell(i32, "fxord_pos");
    const ir::Place pos_lv   = pos.lv(b, l);
    const ir::Index pos_init = iconst(i32, 0, b, l);
    b.store(pos_lv, pos_init, l);

    b.open_region();
    const ir::Index      at    = b.load(pos.lv(b, l), l);
    const ir::Index      count = iconst(i32, map.fixed_count, b, l);
    const ir::Index      pred  = b.binary(T::SLt, at, count, l);
    const ir::ExtraSlice cond  = b.close_region();

    b.open_region();
    const ir::Index p    = b.load(pos.lv(b, l), l);
    const ir::Place in_a = b.elem_select(arr, decl_index_at(map, p, i32, b, l), aty, l);
    const ir::Place in_m = b.elem_select(mirror, p, mty, l);
    const ir::Place dst  = to_mirror ? in_m : in_a;
    const ir::Place src  = to_mirror ? in_a : in_m;
    emit_agg_copy(dst, src, er, T::Store, b, l);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Place slot = pos.lv(b, l);
    const ir::Index cur  = b.load(pos.lv(b, l), l);
    const ir::Index one  = iconst(i32, 1, b, l);
    const ir::Index next = b.binary(T::Add, cur, one, l);
    b.store(slot, next, l);
    const ir::ExtraSlice step = b.close_region();
    b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
}

// An aggregate element on its way from a fixed-size array into a result
// queue. The runtime copies rt_elem_ops::stride bytes from the pointer handed
// over, and that stride comes from the CANONICAL aggregate image; a fixed
// array of scalar-element sub-arrays has flat storage whose leaf slots may be
// independently z-widened, so its element image is a different size and
// handing its pointer over would make the runtime read the wrong byte count.
// Stage those through a canonical temp, exactly as
// lower_container_element_value does for a pushed actual; a struct-bearing
// element is already canonical and needs no copy.
ir::Place Lowerer::canonical_elem_ptr(ir::Place elem, ir::Ref er, hir::Builder& b, ir::SourceLoc l) {
    if (contains_struct_ref(er)) {
        return elem;
    }
    const ir::Place temp = make_canonical_agg_temp(er, b, l);
    emit_agg_copy(temp, elem, er, hir::Inst::Tag::Store, b, l);
    return temp;
}

// `item.index` inside a `with` clause (LRM 7.12.4): the current iteration's
// index. slang resolves the user's chosen index-method name to this builtin
// and hands over the iterator variable as the receiver, so the binding is
// found by symbol identity rather than by name.
std::optional<ir::Index> Lowerer::lower_iterator_index(const CallExpression& call, hir::Builder& b, ir::SourceLoc l) {
    const auto& args = call.arguments();
    if (args[0]->kind != ExpressionKind::NamedValue) {
        return std::nullopt;
    }
    const slang::ast::Symbol& sym = args[0]->as<ValueExpressionBase>().symbol;
    if (sym.kind != slang::ast::SymbolKind::Iterator) {
        return std::nullopt;
    }
    if (args.size() > 1 &&
        const_uint(*args[1], "the dimension argument of an iterator index method (LRM 7.12.1)") != 1) {
        // TODO: `item.index(d)` for d > 1 needs multidimensional array
        // manipulation methods, which need multidimensional dynamic arrays.
        unsupported("the iterator index method is only supported for dimension 1");
    }
    for (size_t k = iter_stack_.size(); k-- > 0;) {
        if (iter_stack_[k].var == &sym) {
            const ir::Index cur  = b.load(iter_stack_[k].index.lv(b, l), l);
            const ir::Ref   i32  = make_int_type(32, false);
            const ir::Index decl = decl_index_at(iter_stack_[k].map, cur, i32, b, l);
            return b.convert(decl, lower_type(*call.type), call.type->isSigned(), l);
        }
    }
    unsupported("the iterator index method is only supported inside its own `with` clause");
}

// The type of a dynamic array of `element`. `elem_signed` is part of it: the runtime sorts and
// prints by it.
ir::Ref Lowerer::dyn_array_type(ir::Ref element, bool elem_signed) {
    ir::Type t;
    t.kind        = ir::Type::Kind::DynArray;
    t.element     = element;
    t.elem_signed = elem_signed;
    return module_.pool.put(ir::Item{ t });
}

// Read the number of elements of `arr`, the receiver of `call`, and declare the iterator.
//
// An array of fixed size differs from the others in two ways: its number of elements is a
// constant, and the indices it reports are those of its declared range. The walk counts
// positions from 0 for every array.
Lowerer::ElementWalk Lowerer::open_element_walk(const CallExpression& call,
                                                ir::Place             arr,
                                                hir::Builder&         b,
                                                ir::SourceLoc         l) {
    const Expression& recv           = *call.arguments()[0];
    const auto&       sci            = std::get<CallExpression::SystemCallInfo>(call.subroutine);
    const auto [iter_expr, iter_var] = sci.getIteratorInfo();
    const ir::Ref     aty            = lower_type(*recv.type);
    const ir::Ref     i32            = make_int_type(32, false);
    const ElementWalk w{ .arr       = arr,
                         .type      = aty,
                         .elem      = std::get<ir::Type>(module_.pool.get(aty)).element,
                         .map       = decl_index_map(recv),
                         .iter_var  = iter_var,
                         .iter_expr = iter_expr,
                         .idx       = make_temp_cell(i32, "arrm_idx"),
                         .bound     = make_temp_cell(i32, "arrm_bound") };
    const ir::Index   size =
      w.map.fixed ? iconst(i32, w.map.fixed_count, b, l)
                  : b.convert(is_queue(recv) ? b.queue_size(arr, aty, l) : b.dyn_array_size(arr, aty, l), i32, true, l);
    b.store(w.bound.lv(b, l), size, l);
    if (iter_var != nullptr) {
        declare_storage(iter_var->as<slang::ast::VariableSymbol>(), /*force_frame*/ true);
    }
    return w;
}

// The index that a method reports for position `k` (LRM 7.12.1, 7.12.4).
ir::Index Lowerer::walk_decl_index(const ElementWalk& w, ir::Index k, hir::Builder& b, ir::SourceLoc l) {
    return decl_index_at(w.map, k, make_int_type(32, false), b, l);
}

// The place of the element at position `k`. An elem_select takes the declared index.
ir::Place Lowerer::walk_element(const ElementWalk& w, ir::Index k, hir::Builder& b, ir::SourceLoc l) {
    return b.elem_select(w.arr, walk_decl_index(w, k, b, l), w.type, l);
}

void Lowerer::bind_walk_element(const ElementWalk& w, ir::Index k, hir::Builder& b, ir::SourceLoc l) {
    if (w.iter_var == nullptr) {
        return;
    }
    const ir::Place dst = value_lvalue(*w.iter_var, b, l);
    emit_agg_copy(dst, walk_element(w, k, b, l), w.elem, hir::Inst::Tag::Store, b, l);
}

// The value of the clause for the element at `k`, which the iterator is bound to, or without
// a clause the element. A string key can be a place in the iterator, so it has to be stored
// before the iterator is bound to another element.
ir::Index Lowerer::walk_key(const ElementWalk& w, ir::Index k, hir::Builder& b, ir::SourceLoc l) {
    return w.iter_expr != nullptr ? lower_expr(*w.iter_expr, b) : b.load(walk_element(w, k, b, l), l);
}

// Emit `body` for each position of the walk, in order, with the iterator and `item.index`
// bound to it.
void Lowerer::emit_element_walk(const ElementWalk&                    w,
                                const std::function<void(ir::Index)>& body,
                                hir::Builder&                         b,
                                ir::SourceLoc                         l) {
    using T               = hir::Inst::Tag;
    const ir::Ref   i32   = make_int_type(32, false);
    const ir::Place start = w.idx.lv(b, l);
    b.store(start, iconst(i32, 0, b, l), l);
    iter_stack_.push_back(IterBinding{ .var = w.iter_var, .index = w.idx, .map = w.map });

    b.open_region();
    const ir::Index      cur  = b.load(w.idx.lv(b, l), l);
    const ir::Index      pred = b.binary(T::SLt, cur, b.load(w.bound.lv(b, l), l), l);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    const ir::Index k = b.load(w.idx.lv(b, l), l);
    bind_walk_element(w, k, b, l);
    body(k);
    const ir::ExtraSlice each = b.close_region();

    b.open_region();
    const ir::Place slot = w.idx.lv(b, l);
    const ir::Index at   = b.load(w.idx.lv(b, l), l);
    b.store(slot, b.binary(T::Add, at, iconst(i32, 1, b, l), l), l);
    const ir::ExtraSlice step = b.close_region();
    b.loop(cond, pred, each, step, /*bottom_test*/ false, l);
    iter_stack_.pop_back();
}

// A locator (LRM 7.12.1) or reduction (7.12.3) method on a dynamic array or
// queue, together with the `with` iterator clause both families share.
//
// All fifteen lower to one IR loop over the container rather than to a runtime
// helper the way the ordering methods do. The clause is arbitrary lowered IR,
// so it has to be evaluated in the frontend anyway — and going through the
// ordinary expression path is what makes a 4-state, wide, real or string
// element work with no per-element-type comparator in the runtime. The
// receiver handle and the element count are read once on entry: resizing the
// container from inside the clause is undefined per 7.12, same as mutating the
// array a foreach walks.
//
// A locator fills a fresh queue temp and returns its handle; a reduction folds
// into an accumulator at the result type's width, so a `byte` sum wraps like
// the LRM's worked example (7.12.3) rather than widening.
ir::Operand Lowerer::lower_array_iter_method(std::string_view      name,
                                             const CallExpression& call,
                                             ir::Place             arr,
                                             hir::Builder&         b,
                                             ir::SourceLoc         l) {
    using T                          = hir::Inst::Tag;
    const Expression& recv           = *call.arguments()[0];
    const auto&       sci            = std::get<CallExpression::SystemCallInfo>(call.subroutine);
    const Expression* const iter_expr      = sci.getIteratorInfo().first;

    // The key is the clause's value, or the element itself when the clause is omitted
    // (7.12.1: "as if a with(item) clause were specified"), and an unpacked struct or
    // array has no ordering, no bit-exact dedup compare and no fold.
    const slang::ast::Type& kty = iter_expr != nullptr ? *iter_expr->type : *recv.type->getArrayElementType();
    if (ir::types::is_by_address(module_.pool, lower_type(kty))) {
        // 7.12.1: "the relational operators shall be defined for the type of the
        // expression"; 7.12.3 reductions apply to "any unpacked array of integral values".
        illegal("array method '" + std::string(name) +
                "' needs a `with` clause whose value can be compared: the relational operators are not "
                "defined for an unpacked struct or array (LRM 7.12.1, 7.12.3)");
    }
    const ir::Ref   i32   = make_int_type(32, false);
    const ir::Ref   bit1  = make_int_type(1, false);
    const ir::Index one1  = b.constant(module_.pool.put_int(bit1, 1), l);
    const ir::Index zero1 = b.constant(module_.pool.put_int(bit1, 0), l);

    const ElementWalk w = open_element_walk(call, arr, b, l);
    // The element at k in the form queue_push wants. An aggregate one must be a
    // CANONICAL image, which a fixed-size receiver's flat storage may not be
    // (canonical_elem_ptr); a queue's or dynamic array's element already is one.
    const auto push_val = [&](ir::Index k) -> ir::Operand {
        if (w.map.fixed && is_agg_abi_ref(w.elem)) {
            return canonical_elem_ptr(walk_element(w, k, b, l), w.elem, b, l);
        }
        return read(walk_element(w, k, b, l), w.elem, b, l);
    };

    const bool              key_real = kty.isFloating();
    const bool              key_str  = kty.getCanonicalType().isString();
    const bool              indexed  = name.ends_with("_index");
    const bool              is_red   = is_reduction_method(name);
    const bool              minmax   = name == "min" || name == "max";
    const bool              uniq     = name == "unique" || name == "unique_index";
    const ir::Ref           rty      = lower_type(*call.type);

    std::optional<ir::Place> res;
    TempCell  acc;
    if (is_red) {
        // The fold's identity, so a one-element array reduces to that element:
        // 0 for sum / or / xor, 1 for product, all ones for and. An EMPTY array
        // does not yield the identity though -- see the return below.
        acc                      = make_temp_cell(rty, "arrm_acc");
        const ir::Index seed     = b.constant(module_.pool.put_int(rty, name == "product" ? 1 : 0), l);
        const ir::Place acc_lv   = acc.lv(b, l);
        const ir::Index acc_init = name == "and" ? b.unary(T::Bnot, seed, l) : seed;
        b.store(acc_lv, acc_init, l);
    } else {
        res = make_arg_temp(rty, b, l);
        b.queue_delete(*res, std::nullopt, rty, l);
    }

    TempCell best, have, key_cell, dup, scan;
    if (minmax) {
        // `best` is only read once `have` is set, so it needs no initializer.
        best = make_temp_cell(lower_type(kty), "arrm_best");
        have = make_temp_cell(bit1, "arrm_have");
        b.store(have.lv(b, l), zero1, l);
    }
    if (uniq) {
        key_cell = make_temp_cell(lower_type(kty), "arrm_key");
        dup      = make_temp_cell(bit1, "arrm_dup");
        scan     = make_temp_cell(i32, "arrm_scan");
    }

    const auto visit = [&](ir::Index k) {
        if (is_red) {
            const T         op      = name == "sum"       ? T::Add
                                      : name == "product" ? T::Mul
                                      : name == "and"     ? T::Band
                                      : name == "or"      ? T::Bor
                                                          : T::Bxor;
            const ir::Index v       = walk_key(w, k, b, l);
            const ir::Place acc_lv  = acc.lv(b, l);
            const ir::Index acc_now = b.load(acc.lv(b, l), l);
            const ir::Index widened = b.convert(v, rty, call.type->isSigned(), l);
            const ir::Index folded  = b.binary(op, acc_now, widened, l);
            b.store(acc_lv, folded, l);
        } else if (minmax) {
            const ir::Index key        = walk_key(w, k, b, l);
            const bool      key_signed = kty.isSigned();
            const T         ord        = name == "min" ? (key_real ? T::FLt : (key_signed ? T::SLt : T::ULt))
                                                       : (key_real ? T::FGt : (key_signed ? T::SGt : T::UGt));
            const ir::Index better     = b.binary(ord, key, b.load(best.lv(b, l), l), l);
            const ir::Index first      = b.unary(T::Lnot, b.load(have.lv(b, l), l), l);
            // A tie keeps the earlier element: 7.12.1 returns just one of them, and
            // an x-bearing 4-state compare is not a definite 1, so it loses too.
            b.open_region();
            b.store(have.lv(b, l), one1, l);
            b.store(best.lv(b, l), key, l);
            b.queue_delete(*res, std::nullopt, rty, l);
            b.queue_push(*res, push_val(k), /*front=*/false, rty, l);
            const ir::ExtraSlice take_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice skip_r = b.close_region();
            b.cond(b.binary(T::Lor, first, better, l), take_r, skip_r, l);
        } else if (uniq) {
            // An element is unique when no earlier element yields the same key, so
            // the first of each duplicate group survives (7.12.1 leaves the
            // returned order unrelated to the array's). The scan re-evaluates the
            // clause instead of caching keys in a second heap queue: 7.12 already
            // makes a clause with side effects unpredictable.
            const ir::Place key_lv  = key_cell.lv(b, l);
            const ir::Index key_val = walk_key(w, k, b, l);
            b.store(key_lv, key_val, l);
            b.store(dup.lv(b, l), zero1, l);
            const ir::Place scan_lv   = scan.lv(b, l);
            const ir::Index scan_init = b.constant(module_.pool.put_int(i32, 0), l);
            b.store(scan_lv, scan_init, l);

            b.open_region();
            const ir::Index      at    = b.load(scan.lv(b, l), l);
            const ir::Index      spred = b.binary(T::SLt, at, b.load(w.idx.lv(b, l), l), l);
            const ir::ExtraSlice scond = b.close_region();

            b.open_region();
            const ir::Index j        = b.load(scan.lv(b, l), l);
            iter_stack_.back().index = scan;
            bind_walk_element(w, j, b, l);
            const ir::Index other    = walk_key(w, j, b, l);
            iter_stack_.back().index = w.idx;
            // Integral keys dedup bit-exactly (===), which is also how slang's own
            // constant evaluation of unique() dedups; a real or string key has no
            // x/z to distinguish.
            const T         eq   = key_real ? T::FEq : (key_str ? T::Eq : T::CaseEq);
            const ir::Index same = b.binary(eq, other, b.load(key_cell.lv(b, l), l), l);
            b.open_region();
            b.store(dup.lv(b, l), one1, l);
            const ir::ExtraSlice mark_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice nomark_r = b.close_region();
            b.cond(same, mark_r, nomark_r, l);
            const ir::ExtraSlice sbody = b.close_region();

            b.open_region();
            const ir::Index scan_at   = b.load(scan.lv(b, l), l);
            const ir::Index scan_one  = b.constant(module_.pool.put_int(i32, 1), l);
            const ir::Index next_scan = b.binary(T::Add, scan_at, scan_one, l);
            b.store(scan.lv(b, l), next_scan, l);
            const ir::ExtraSlice sstep = b.close_region();
            b.loop(scond, spred, sbody, sstep, /*bottom_test*/ false, l);

            b.open_region();
            b.queue_push(*res, indexed ? walk_decl_index(w, k, b, l) : push_val(k), /*front=*/false, rty, l);
            const ir::ExtraSlice keep_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice drop_r = b.close_region();
            b.cond(b.unary(T::Lnot, b.load(dup.lv(b, l), l), l), keep_r, drop_r, l);
        } else {
            // find / find_index / find_first* / find_last*: the clause is a
            // predicate. find_last keeps only the newest match by clearing first;
            // find_first stops the walk.
            const ir::Index p = lower_predicate(*iter_expr, b);
            b.open_region();
            if (name.starts_with("find_last")) {
                b.queue_delete(*res, std::nullopt, rty, l);
            }
            b.queue_push(*res, indexed ? walk_decl_index(w, k, b, l) : push_val(k), /*front=*/false, rty, l);
            if (name.starts_with("find_first")) {
                b.break_(l);
            }
            const ir::ExtraSlice hit_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice miss_r = b.close_region();
            b.cond(p, hit_r, miss_r, l);
        }
    };
    emit_element_walk(w, visit, b, l);

    if (!is_red) {
        return *res;
    }
    // An empty array reduces to 0, not to the fold's identity -- LRM 7.12.3 does
    // not say, and Verilator answers 0 for all five, including `product` and
    // `and` (docs/LRM_NOTES.md, note 8).
    const ir::Index n     = b.load(w.bound.lv(b, l), l);
    const ir::Index empty = b.binary(T::Eq, n, b.constant(module_.pool.put_int(i32, 0), l), l);
    const ir::Index zero  = b.constant(module_.pool.put_int(rty, 0), l);
    const ir::Index total = b.load(acc.lv(b, l), l);
    return b.select(empty, zero, total, l);
}

// Element address for a variable-size array (dynamic array or queue) index
// over the handle lvalue `base`. Handles the queue `$` selector (q[$] is the
// last element, index size-1; size-1 == -1 selects the OOB default on an
// empty queue).
ir::Place Lowerer::var_elem_select(const ElementSelectExpression& es,
                                   ir::Place                      base,
                                   hir::Builder&                  b,
                                   ir::SourceLoc                  l) {
    const ir::Ref arr_ty = lower_type(*es.value().type);
    if (is_queue(es.value()) && es.selector().type->isUnbounded()) {
        const ir::Ref   i32  = make_int_type(32, false);
        const ir::Index size = b.queue_size(base, arr_ty, l);
        const ir::Index idx  = b.binary(hir::Inst::Tag::Sub, size, b.constant(module_.pool.put_int(i32, 1), l), l);
        return b.elem_select(base, idx, arr_ty, l);
    }
    const ir::Place sel = b.elem_select(base, lower_index(es.selector(), b), arr_ty, l);
    // The select carries the extent of what was indexed, so a bounds report
    // can underline `grid[a]` under the `[b]` of `grid[a][b]` rather than
    // guess the width from the array's name.
    b.set_end(sel, to_source_loc(es.value().sourceRange.end()));
    return sel;
}

// A key operand of `a[k]` / `exists(k)` / `delete(k)`: an ordinary value for an
// integral, class-handle or string key (the backend normalizes the plane), and an
// LVALUE for an unpacked struct / array key (P0/P1), or a bare queue / dynamic
// array / associative array key itself (P2/P3) — none of these has a plane
// value, so the backend walks its storage / handle directly. A non-lvalue
// aggregate key (a `'{...}` pattern) is staged into a canonical temp of the
// key type first; a non-lvalue queue key (a literal, a slice, a concatenation)
// reuses the same materializing handle temp any other queue-typed rvalue gets.
ir::Operand Lowerer::lower_assoc_key(const Expression& key, ir::Ref assoc_ty, hir::Builder& b, ir::SourceLoc l) {
    const ir::Type at = std::get<ir::Type>(module_.pool.get(assoc_ty));
    if (at.right != 0) {
        // LRM 7.8.1: a wildcard index is any integral value, its numeric value
        // alone distinguishing the entry. The key is normalized to a fixed 64-bit
        // big-endian form (assoc_key_info), which keeps every value of a key up
        // to 64 bits distinct and merges every representation of one value, as
        // the LRM asks. A wider key would be truncated, so two different values
        // with equal low 64 bits would be one entry.
        //
        // TODO: a wildcard index wider than 64 bits. Needs a value-canonical
        // variable-length key (the 64-bit form for a value below 2^64, a longer
        // form that sorts after it above), and the traversal methods decode keys
        // back through it.
        const uint32_t width = static_cast<uint32_t>(key.type->getBitWidth());
        if (width > 64) {
            throw LowerError{ ErrorReason::Unsupported,
                              std::format("a wildcard [*] index of {} bits is not supported: only an index "
                                          "of at most 64 bits keeps distinct values distinct",
                                          width),
                              to_source_span(key.sourceRange) };
        }
        return lower_expr(key, b); // wildcard [*]: any integral value
    }
    const auto     kr = static_cast<ir::Ref>(at.fields_id);
    const ir::Type kt = std::get<ir::Type>(module_.pool.get(kr));
    if (kt.kind == ir::Type::Kind::Queue) {
        return materialize_queue_rvalue(key, b);
    }
    if (kt.kind == ir::Type::Kind::DynArray || kt.kind == ir::Type::Kind::Assoc) {
        const Expression& src = unwrap_conversion(key);
        if (is_struct_lvalue_shape(src)) {
            return lower_lvalue(src, b, Access::Read);
        }
        // TODO: a non-lvalue dynamic-array / associative-array key expression
        // (a literal, a slice, an in-place call result) — needs the same
        // materializing temp construction materialize_queue_rvalue gives a
        // queue key, written for a dynamic-array / assoc handle instead of a
        // queue's ring.
        unsupported("a non-variable dynamic-array / associative-array key expression "
                    "is not supported");
    }
    if (!is_agg_abi_ref(kr)) {
        // LRM 7.8.4: the index expression is cast to the index type, and a 4-state
        // expression with an x or z bit is an invalid index (7.8.6). slang does the cast
        // with implicit conversions around the expression, which to a 2-state or a narrower
        // type drop such a bit, and the backend can only see the key it is handed. An
        // expression that could lose one is evaluated once and cast here, and the key is
        // all-x if it had a bit, so the backend finds it invalid as it does a 4-state
        // key of the index type.
        std::vector<const ConversionExpression*> casts;
        const Expression*                         index = &key;
        while (index->kind == ExpressionKind::Conversion && index->as<ConversionExpression>().isImplicit()) {
            casts.push_back(&index->as<ConversionExpression>());
            index = &casts.back()->operand();
        }
        const auto drops_unknown = [](const ConversionExpression* c) {
            return !c->type->isFourState() || c->type->getBitWidth() < c->operand().type->getBitWidth();
        };
        if (!index->type->isIntegral() || !index->type->isFourState() ||
            std::none_of(casts.begin(), casts.end(), drops_unknown)) {
            return lower_expr(key, b);
        }
        const ir::SourceLoc kl      = loc(key);
        ir::Index           value   = lower_expr(*index, b);
        const ir::Index     unknown = b.unary(hir::Inst::Tag::IsUnknown, value, kl);
        for (auto it = casts.rbegin(); it != casts.rend(); ++it) {
            const ConversionExpression& c = **it;
            const bool propagated         = c.conversionKind == ConversionKind::Propagated;
            value                         = coerce(value,
                           *c.operand().type,
                           lower_type(*c.type),
                           b,
                           kl,
                           propagated ? c.type->isSigned() : c.operand().type->isSigned());
        }
        const auto    width = static_cast<uint32_t>(key.type->getBitWidth());
        const ir::Ref four  = make_int_type(width, true);
        const ir::Index all_x = b.constant(svint_to_ref(slang::SVInt::createFillX(width, false), four), kl);
        return b.select(unknown, all_x, b.convert(value, four, false, kl), kl);
    }
    const Expression& src = unwrap_conversion(key);
    if (is_struct_lvalue_shape(src)) {
        return lower_lvalue(src, b, Access::Read);
    }
    const ir::Place temp = make_canonical_agg_temp(kr, b, l);
    emit_agg_store(temp, kr, src, hir::Inst::Tag::Store, b, l);
    return temp;
}

// Element address for an associative array (LRM 7.8): `a[key]` over the handle lvalue
// `base`. The operation that uses the place looks the entry up, and may do so more than
// once (`a[k] += f()`), while the index is evaluated once (LRM 11.4.1). So a key the IR has
// no value for is copied here, and nothing can change it before the last look-up.
ir::Place Lowerer::var_assoc_select(const ElementSelectExpression& es,
                                    ir::Place                      base,
                                    hir::Builder&                  b,
                                    ir::SourceLoc                  l) {
    const ir::Ref aty = lower_type(*es.value().type);
    const ir::Operand key = capture_assoc_key(lower_assoc_key(es.selector(), aty, b, l), aty, b, l);
    return b.assoc_select(base, key, aty, l);
}

// `key` itself where it is a value; a copy of it where it is storage a variable owns: a
// string, whose value is a pointer to the variable's, or an aggregate or container.
ir::Operand Lowerer::capture_assoc_key(ir::Operand key, ir::Ref assoc_ty, hir::Builder& b, ir::SourceLoc l) {
    const ir::Type at = std::get<ir::Type>(module_.pool.get(assoc_ty));
    if (at.right != 0) {
        return key; // a wildcard index is integral
    }
    const auto kr = static_cast<ir::Ref>(at.fields_id);
    if (is_string_ref(kr)) {
        const ir::Index* text = std::get_if<ir::Index>(&key);
        if (text == nullptr || b.tag(*text) != hir::Inst::Tag::Load) {
            return key; // a string the expression built, or an array of strings
        }
        const ir::Place copy = make_arg_temp(kr, b, l);
        b.store(copy, *text, l);
        return b.load(copy, l);
    }
    if (!is_agg_abi_ref(kr) && !is_handle_ref(kr)) {
        return key;
    }
    const ir::Place copy = is_agg_abi_ref(kr) ? make_canonical_agg_temp(kr, b, l) : make_arg_temp(kr, b, l);
    emit_agg_copy(copy, std::get<ir::Place>(key), kr, hir::Inst::Tag::Store, b, l);
    return copy;
}

// Materialize a queue-typed rvalue into a handle place. A plain queue
// variable / queue-returning call already has a handle place and is returned
// as-is (no copy). A non-lvalue queue value — an assignment pattern '{...}, a
// concatenation {q, e}, or a slice q[a:b] (LRM 7.10.4) — is built element-wise
// into a fresh temp queue handle (cleared first, so a re-triggered process
// reuses the same slot) and that temp's place is returned. The temp never
// aliases a source, so a self-referential `q = {q, e}` is safe.
ir::Place Lowerer::materialize_queue_rvalue(const Expression& expr, hir::Builder& b) {
    const Expression&   e = unwrap_conversion(expr);
    const ir::SourceLoc l = loc(e);
    if (e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue ||
        e.kind == ExpressionKind::Call ||
        // A queue that IS an element or a member of something -- a nested queue
        // element, a struct member, a class property -- already has a handle
        // lvalue, so it needs no temp either.
        e.kind == ExpressionKind::ElementSelect || e.kind == ExpressionKind::MemberAccess) {
        return lower_lvalue(e, b, Access::Read);
    }
    // The temp holds the expression's whole value, so its type is unbounded even where
    // slang types the expression with a bounded target's type: the consumer that stores
    // it applies its own bound, once, and reports an overflow once with the full count
    // (docs/LRM_NOTES.md, note 6).
    ir::Type temp_ty = std::get<ir::Type>(module_.pool.get(lower_type(*expr.type)));
    temp_ty.left     = 0;
    const ir::Ref   qty = module_.pool.put(ir::Item{ temp_ty });
    const ir::Place tmp = make_arg_temp(qty, b, l);
    b.queue_delete(tmp, std::nullopt, qty, l);
    append_queue_pieces(tmp, e, qty, b, l);
    return tmp;
}

// Append the element pieces of a queue-valued rvalue `e` onto the dst handle:
// a slice (append the source's [a:b] range), or the operands of a
// concatenation / elements of an assignment pattern — each either a whole
// queue (spliced in via a full-range append) or a single element (pushed to
// the back). A queue-typed piece is itself materialized first (nested slice /
// concat).
void Lowerer::append_queue_pieces(ir::Place dst, const Expression& e, ir::Ref qty, hir::Builder& b, ir::SourceLoc l) {
    if (e.kind == ExpressionKind::RangeSelect) {
        const auto& rs = e.as<RangeSelectExpression>();
        if (!is_queue(rs.value())) {
            // Structurally unreachable: slang types a RangeSelectExpression as
            // a queue only when its OWN base already is one
            // (SelectExpressions.cpp: `if (isQueue) result->type = Queue...`,
            // decided before any dynamic-array-specific path runs). A
            // dynamic-array slice `da[a:b]` (LRM 7.10.4) instead types as a
            // FixedSizeUnpackedArrayType with constant bounds, so it never
            // reaches a queue-typed consumer at all (see is_unpacked_array /
            // is_dyn_array in lower_range_select for that separate, still
            // unimplemented shape). Kept as defense in depth against that
            // binder guarantee changing.
            internal_error("internal: slice of a non-queue base flowed into queue lowering");
        }
        const ir::Place src = materialize_queue_rvalue(rs.value(), b);
        // `$` in any bound (LRM 7.10.4, e.g. `q[1:$]`, `q[0:$-1]`) resolves
        // against THIS slice's source queue -- see the UnboundedLiteral case
        // in lower_expr. Scoped around both forms below: the Simple bounds
        // AND an indexed form's base index can equally spell `$`.
        const Restore<std::optional<QueueDollarCtx>> dollar_guard(queue_dollar_, QueueDollarCtx{ src, qty });
        // The bounds keep their own signedness and width, and an x or z bit in one makes the
        // slice empty (LRM 7.10.1, 11.8.3): see lower_queue_bounds.
        // NOTE: DELIBERATE DEVIATION from LRM 7.4.5, "The size of the part-select or slice shall
        // be constant"; 7.10.1 exempts only a queue's `Q[a:b]`. An indexed queue slice
        // `q[i +: n]` takes a runtime `n` too (docs/LRM_NOTES.md, note 60): it is the slice
        // `q[i : i+n-1]`, well defined for any `n`, and rejecting it would break designs that run.
        const auto [lo, hi] = lower_queue_bounds(rs, b);
        b.queue_append_range(dst, src, lo, hi, qty, l);
        return;
    }
    if (e.kind == ExpressionKind::Streaming) {
        // `q = {>>{...}}` (LRM 11.4.14): the stream's bits divide into whole
        // elements, pushed back in stream order.
        std::vector<StreamChunk> chunks;
        collect_stream_chunks(e.as<StreamingConcatenationExpression>(), chunks, b, l);
        stream_fill_queue(dst, chunks, qty, b, l);
        return;
    }
    const auto* pat = as_assignment_pattern(e);
    if (pat == nullptr && e.kind != ExpressionKind::Concatenation) {
        // TODO: other queue rvalue sources (an unpacked-array cast, a
        // replication concat, etc.).
        unsupported("queue assignment from this expression is not supported");
    }
    const std::span<const Expression* const> pieces =
      pat != nullptr ? pat->elements() : e.as<ConcatenationExpression>().operands();
    // A full-queue append: lo = 0, hi = INT64_MAX (runtime-clamped to len-1).
    const ir::Ref   i64   = make_int_type(64, false);
    const ir::Index lo0   = b.constant(module_.pool.put_int(i64, 0), l);
    const ir::Index hiEnd = b.constant(module_.pool.put_int(i64, static_cast<uint64_t>(INT64_MAX)), l);
    // A CONCATENATION operand is either one element or an array whose
    // elements splice in (LRM 10.10 / 11.4.12): `{q, e}` flattens q's own
    // elements, one array-typed operand contributing many. Which one an
    // operand is follows from its type against the target's ELEMENT type,
    // not from whether it is a queue: slang binds an operand that is
    // assignable to the element type as one element (converted to exactly
    // that type) and only otherwise as a splice source, and its evaluator
    // tells them apart by `elemType.isEquivalent(op->type)`. For a queue of
    // queues (`IQ q0[$]`, `IQ` = `int[$]`), `{q0, mk(2)}`'s `mk(2)` is an
    // `int[$]` -- a queue, but exactly one ELEMENT of q0. Splicing it read
    // the inner queue's int buffer through the OUTER container's
    // queue-handle-sized stride, so the copy kernel took a heap pointer for
    // an inner queue's length and asked for hundreds of TiB.
    //
    // A PATTERN element is always one element, regardless of its own type:
    // `'{a, b}` specifies exactly one value per outer element (LRM 5.11 /
    // 7.10.2), so `'{1,2}` in `'{'{1,2}, '{3,4}}` is one inner queue to push.
    const slang::ast::Type* concat_elem_ty = pat == nullptr ? e.type->getArrayElementType() : nullptr;
    for (const Expression* op : pieces) {
        const bool splices = concat_elem_ty != nullptr && !concat_elem_ty->isEquivalent(*op->type);
        if (splices && is_queue(*op)) {
            b.queue_append_range(dst, materialize_queue_rvalue(*op, b), lo0, hiEnd, qty, l);
            continue;
        }
        if (splices && (is_dyn_array(*op) || op->type->getCanonicalType().isUnpackedArray())) {
            // A dynamic-array / unpacked-array operand splices its elements
            // (LRM 11.4.12), but rt_queue_append_range only walks an rt_queue
            // source; the frontend would otherwise push the whole aggregate as
            // one (garbage) scalar element.
            unsupported("concatenation of a dynamic array / unpacked array into a queue "
                        "is not supported");
        }
        // A single element operand.
        b.queue_push(dst, lower_container_element_value(*op, qty, b, l), /*front=*/false, qty, l);
    }
}

// Whole-queue assignment (LRM 7.10): `q = other` deep-copies the source
// handle; a concatenation ({q, e}), assignment pattern ('{...}), or slice
// (q[a:b]) is materialized element-wise into a temp and then deep-copied in.
// Element writes (`q[i] = x`) are ordinary Stores over an ElemSelect and do
// not reach here.
ir::Place Lowerer::lower_queue_assign(const AssignmentExpression& a, hir::Builder& b) {
    const ir::SourceLoc l   = loc(a);
    const ir::Place     dst = lower_lvalue(a.left(), b, Access::Write);
    const ir::Ref       qty = lower_type(*a.left().type);
    const Expression&   rhs = unwrap_conversion(a.right());
    if (a.isNonBlocking()) {
        // Source-shape refusals come FIRST, as they do on the blocking path, so
        // a nonblocking assignment from an unsupported source still names the
        // source rather than the region.
        if (is_dyn_array(rhs)) {
            if (!is_plain_handle_place(rhs)) {
                unsupported("queue assignment from this dynamic-array expression is not supported");
            }
            // TODO: nonblocking q <= d whole copy from a dynamic array (needs
            // a dynarr-source staging path in the NBA region).
            unsupported("nonblocking queue assignment from a dynamic array is not supported");
        }
        if (is_unpacked_array(rhs)) {
            // TODO: nonblocking q <= f whole copy from a fixed array (needs
            // a fixed-array-source staging path in the NBA region, same gap
            // as the dynamic-array source above).
            unsupported("nonblocking queue assignment from a fixed-size array is not supported");
        }
        // Whole-queue NBA: stage a deep copy now, move it into dst in the NBA
        // region (LRM 10.4.2). The target is a module signal (task/process
        // NBA is module-signal-only; function NBA is rejected above).
        b.handle_copy_nb(dst, materialize_queue_rvalue(a.right(), b), qty, l);
        return dst;
    }
    emit_queue_store(dst, qty, a.right(), b, l);
    return dst;
}

// A source shape a container deep copy can address directly: a named variable,
// a hierarchical reference, or a struct member. Not an element select or a call
// result, neither of which the dynarr-into-queue runtime path can take.
bool Lowerer::is_plain_handle_place(const Expression& e) {
    return e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue ||
           e.kind == ExpressionKind::MemberAccess;
}

void Lowerer::emit_queue_store(ir::Place         dst,
                               ir::Ref           qty,
                               const Expression& rhs_expr,
                               hir::Builder&     b,
                               ir::SourceLoc     l) {
    // q = d: whole dynamic-array-into-queue copy (LRM 7.10). The source is an
    // rt_dynarr handle, not an rt_queue, so it takes its own runtime path
    // (feeding a dynarr handle to rt_queue_assign reads past the struct and
    // runs away). An empty source clears the queue to size 0.
    const Expression& rhs = unwrap_conversion(rhs_expr);
    if (is_dyn_array(rhs)) {
        if (!is_plain_handle_place(rhs)) {
            // TODO: queue = <dynamic-array rvalue> where the source is not a
            // plain variable (a call result, slice, etc.) — needs the source
            // materialized into a temp dynarray handle first.
            unsupported("queue assignment from this dynamic-array expression is not supported");
        }
        b.queue_copy_dynarr(dst, lower_lvalue(rhs, b, Access::Read), qty, l);
        return;
    }
    if (is_unpacked_array(rhs)) {
        // q = f: whole fixed-array-into-queue copy (LRM 7.10.2). `f`'s
        // element count is a compile-time constant, unlike a dynamic
        // array or another queue's runtime size().
        emit_fixed_array_into_queue(dst, rhs, qty, b, l);
        return;
    }
    b.queue_copy(dst, materialize_queue_rvalue(rhs_expr, b), qty, l);
}

// Whole-associative-array assignment (LRM 7.9): `a = other` deep-copies the
// source map (the pattern default included — it is part of the value), and
// `a = '{...}` rebuilds it from a literal (7.9.11). Element writes (`a[k] = x`)
// are ordinary Stores over an AssocSelect and do not reach here.
ir::Place Lowerer::lower_assoc_assign(const AssignmentExpression& a, hir::Builder& b) {
    const ir::SourceLoc l   = loc(a);
    const ir::Place     dst = lower_lvalue(a.left(), b, Access::Write);
    const ir::Ref       aty = lower_type(*a.left().type);
    if (a.isNonBlocking()) {
        if (as_assignment_pattern(a.right()) != nullptr) {
            // TODO: a `'{key:value}` / `'{default:v}` literal on the right of a
            // nonblocking assignment. The literal builds its entries in place
            // rather than deep-copying a handle, so staging it needs a temp map
            // first. Must be refused BEFORE the blocking path below, which would
            // otherwise silently apply the literal as a BLOCKING assignment.
            unsupported("nonblocking assignment of a literal into an associative array is "
                        "not supported");
        }
        if (!is_assoc_source_place(a.right())) {
            unsupported("associative array assignment from a non-variable value is not supported");
        }
        // `a <= other` (LRM 7.9, 10.4.2): staged deep copy in the Active region,
        // moved into the live map in the NBA region -- the same HandleCopyNb a
        // queue and a dynamic array take.
        b.handle_copy_nb(dst, lower_lvalue(a.right(), b, Access::Read), aty, l);
        return dst;
    }
    emit_assoc_store(dst, aty, a.right(), b, l);
    return dst;
}

// LRM 7.9 admits a variable, a call result or a literal as an associative-array
// source. A "variable" here is any PLACE holding one, not just a named one: an
// assoc that lives in a struct member, an array element, a container element or
// a class property is equally a handle lvalue, and the deep copy reaches it
// through the same resolver.
bool Lowerer::is_assoc_source_place(const Expression& e) {
    return is_assoc(e) && (is_struct_lvalue_shape(e) || e.kind == ExpressionKind::Call);
}

void Lowerer::emit_assoc_store(ir::Place         dst,
                               ir::Ref           aty,
                               const Expression& rhs_expr,
                               hir::Builder&     b,
                               ir::SourceLoc     l) {
    if (as_assignment_pattern(rhs_expr) != nullptr) {
        emit_assoc_literal_init(dst, aty, unwrap_conversion(rhs_expr), hir::Inst::Tag::Store, b, l);
        return;
    }
    if (!is_assoc_source_place(rhs_expr)) {
        // TODO: an associative-array source that is none of those three shapes.
        // LRM 7.9 defines no other whole-array value, so this is a defensive
        // guard rather than a known gap.
        unsupported("associative array assignment from a non-variable value is not supported");
    }
    b.assoc_copy(dst, lower_lvalue(rhs_expr, b, Access::Read), aty, l);
}

// One element value on its way into a container, in the form the backend wants:
// an ordinary value for a scalar / string / handle element, and an LVALUE
// for an aggregate element, which crosses the rt_queue_* ABI as a pointer to its
// storage image. A non-lvalue aggregate actual (a `'{...}` pattern) is staged
// into a canonical aggregate temp first -- the same shape an aggregate
// associative-array key takes (lower_assoc_key).
ir::Operand Lowerer::lower_container_element_value(const Expression& val,
                                                   ir::Ref           container_ty,
                                                   hir::Builder&     b,
                                                   ir::SourceLoc     l) {
    const ir::Ref er = std::get<ir::Type>(module_.pool.get(container_ty)).element;
    if (value_cat(er) == ValueCat::handle) {
        // A nested container element crosses as a pointer to ITS handle, which the
        // runtime then deep-copies. A queue value that is not already a handle
        // lvalue (a '{...} pattern, a concatenation, a slice) materializes into a
        // temp handle first, exactly as a whole-queue assignment source does.
        if (std::get<ir::Type>(module_.pool.get(er)).kind == ir::Type::Kind::Queue) {
            // A dynamic / fixed array converting to the inner queue type is a
            // different handle (or no handle) at run time: it needs the
            // array-into-queue copy, not a read of its storage as an rt_queue.
            const Expression& arr = unwrap_conversion(val);
            if (is_dyn_array(arr) || is_unpacked_array(arr)) {
                const ir::Place tmp = make_arg_temp(er, b, l);
                b.queue_delete(tmp, std::nullopt, er, l);
                emit_queue_store(tmp, er, val, b, l);
                return tmp;
            }
            return materialize_queue_rvalue(val, b);
        }
        const Expression& src = unwrap_conversion(val);
        if (!is_struct_lvalue_shape(src) && src.kind != ExpressionKind::Call) {
            // TODO: a non-variable dynamic-array element value (`new[n]` / a
            // pattern), which needs the dynamic-array twin of
            // materialize_queue_rvalue.
            unsupported("this dynamic-array value as a container element is not supported");
        }
        return lower_lvalue(src, b, Access::Read);
    }
    if (!is_agg_abi_ref(er)) {
        return lower_expr(val, b);
    }
    const Expression& src = unwrap_conversion(val);
    // The element crosses the rt_* ABI as a pointer to a CANONICAL aggregate
    // image, because that is the layout `rt_elem_ops::stride` was computed from.
    // A struct-bearing actual already has that layout; a plain (scalar-element)
    // array signal has FLAT storage whose element slot may be independently
    // z-widened, so its image is a different size and handing its pointer over
    // would make the runtime copy the wrong byte count. Stage those through a
    // canonical temp, exactly as a by-value array argument does
    // (build_call_args), and let a non-lvalue actual take the same path.
    if (is_struct_lvalue_shape(src) && contains_struct_ref(er)) {
        return lower_lvalue(src, b, Access::Read);
    }
    const ir::Place temp = make_canonical_agg_temp(er, b, l);
    if (is_struct_lvalue_shape(src)) {
        emit_agg_copy(temp, lower_lvalue(src, b, Access::Read), er, hir::Inst::Tag::Store, b, l);
    } else {
        emit_agg_store(temp, er, src, hir::Inst::Tag::Store, b, l);
    }
    return temp;
}

// What a container or string built-in method does to its receiver (LRM 6.16, 7.9, 7.10, 7.12).
Access Lowerer::method_access(std::string_view name) {
    const bool writes = name == "push_back" || name == "push_front" || name == "pop_back" || name == "pop_front" ||
                        name == "insert" || name == "delete" || name == "reverse" || name == "sort" ||
                        name == "rsort" || name == "shuffle" || name == "new" || name == "putc" || name == "itoa" ||
                        name == "hextoa" || name == "octtoa" || name == "bintoa" || name == "realtoa";
    return writes ? Access::Write : Access::Read;
}

// LRM 13.5.2: "When the formal argument is declared as a const ref, the subroutine cannot
// alter the variable, and an attempt to do so shall generate a compiler error", and a
// `const` variable takes no write either (LRM 6.20.6). A method that writes its receiver
// is such an attempt. slang checks assignments and arguments, not receivers.
void Lowerer::check_method_receiver_modifiable(std::string_view name, const Expression& recv) {
    for_each_written_place(recv, [&](const WrittenPlace& p) {
        const auto* var = p.symbol.as_if<slang::ast::VariableSymbol>();
        if (var == nullptr || !var->flags.has(slang::ast::VariableFlags::Const)) {
            return;
        }
        // An instance constant, one with no initializer, is assigned in its class's
        // constructor (LRM 8.19).
        if (var->kind == SymbolKind::ClassProperty && var->getInitializer() == nullptr && fn_ctx_ != nullptr &&
            fn_ctx_->sym != nullptr && fn_ctx_->sym->flags.has(slang::ast::MethodFlags::Constructor)) {
            return;
        }
        illegal("method '" + std::string(name) + "' modifies '" + std::string(var->name) +
                "', which is const (LRM 13.5.2, 6.20.6)");
    });
}

// A queue built-in method used as an rvalue or statement (LRM 7.10.2). The
// receiver arrives as arguments()[0], like a string / dynamic-array method.
ir::Operand Lowerer::lower_queue_method(std::string_view      name,
                                        const CallExpression& call,
                                        hir::Builder&         b,
                                        ir::SourceLoc         l) {
    const auto&     args = call.arguments();
    const ir::Place q    = lower_lvalue(*args[0], b, method_access(name));
    const ir::Ref   qty  = lower_type(*args[0]->type);
    if (name == "size") {
        return b.convert(b.queue_size(q, qty, l), lower_type(*call.type), call.type->isSigned(), l);
    }
    if (name == "push_back" || name == "push_front") {
        return b.queue_push(q, lower_container_element_value(*args[1], qty, b, l), name == "push_front", qty, l);
    }
    if (name == "pop_back" || name == "pop_front") {
        return b.queue_pop(q, name == "pop_front", qty, l);
    }
    if (name == "insert") {
        const ir::Index idx  = lower_index(*args[1], b);
        const ir::Operand elem = lower_container_element_value(*args[2], qty, b, l);
        return b.queue_insert(q, idx, elem, qty, l);
    }
    if (name == "delete") {
        // q.delete() clears all; q.delete(i) removes one element.
        if (args.size() > 1) {
            return b.queue_delete(q, lower_index(*args[1], b), qty, l);
        }
        return b.queue_delete(q, std::nullopt, qty, l);
    }
    if (name == "reverse") {
        return b.queue_reverse(q, qty, l);
    }
    if (name == "sort" || name == "rsort") {
        return lower_array_sort(name, call, q, q, b, l);
    }
    if (name == "shuffle") {
        return b.queue_shuffle(q, qty, l);
    }
    if (is_locator_method(name) || is_reduction_method(name)) {
        return lower_array_iter_method(name, call, q, b, l);
    }
    // TODO: `map` (LRM 7.12.5).
    unsupported("queue method '" + std::string(name) + "' is not supported");
}

// An associative-array built-in method used as an rvalue or statement (LRM
// 7.9). The receiver arrives as arguments()[0]. Keys are lowered as ordinary
// value expressions (normalized in the backend).
ir::Index Lowerer::lower_assoc_method(std::string_view      name,
                                      const CallExpression& call,
                                      hir::Builder&         b,
                                      ir::SourceLoc         l) {
    const auto&     args = call.arguments();
    const ir::Place a    = lower_lvalue(*args[0], b, method_access(name));
    const ir::Ref   aty  = lower_type(*args[0]->type);
    if (name == "num" || name == "size") {
        return b.convert(b.assoc_num(a, aty, l), lower_type(*call.type), call.type->isSigned(), l);
    }
    if (name == "exists") {
        return b.convert(b.assoc_exists(a, lower_assoc_key(*args[1], aty, b, l), aty, l),
                         lower_type(*call.type),
                         call.type->isSigned(),
                         l);
    }
    if (name == "delete") {
        // a.delete() clears all; a.delete(k) removes one entry.
        if (args.size() > 1) {
            return b.assoc_delete(a, lower_assoc_key(*args[1], aty, b, l), aty, l);
        }
        return b.assoc_delete(a, std::nullopt, aty, l);
    }
    if (name == "first" || name == "last" || name == "next" || name == "prev") {
        using Step            = hir::Builder::AssocStep;
        const Step      step  = name == "first"  ? Step::First
                                : name == "last" ? Step::Last
                                : name == "next" ? Step::Next
                                                 : Step::Prev;
        const ir::Index found = lower_assoc_traverse(a, unwrap_lvalue_elem(*args[1]), step, aty, b, l);
        return b.convert(found, lower_type(*call.type), call.type->isSigned(), l);
    }
    // TODO: find/find_index/min/max/unique/sum reduction & locator methods
    // (need iterator-clause lowering, shared with the queue/dynarr gap above),
    // and `map` (LRM 7.12.5).
    unsupported("associative array method '" + std::string(name) + "' is not supported");
}

// One first / last / next / prev call. The key travels in a cell of the index type, and
// the argument is read and assigned around the call like any variable, once its selects
// have been evaluated once. The argument is a `ref` (LRM 7.9.4-7.9.7), so an entry it
// names is allocated before the call, found key or not (LRM 7.8.7).
ir::Index Lowerer::lower_assoc_traverse(ir::Place               a,
                                        const Expression&       arg,
                                        hir::Builder::AssocStep step,
                                        ir::Ref                 aty,
                                        hir::Builder&           b,
                                        ir::SourceLoc           l) {
    using T           = hir::Inst::Tag;
    using Step        = hir::Builder::AssocStep;
    const ir::Type at = std::get<ir::Type>(module_.pool.get(aty));
    assert(at.right == 0 && "slang rejects a traversal of a wildcard index");
    const auto         kr        = static_cast<ir::Ref>(at.fields_id);
    const AssignTarget target    = bind_place(arg, b);
    const TempCell     key       = make_temp_cell(kr, "assoc_key");
    const bool         allocates = names_assoc_entry(arg);
    const auto         assign    = [&] { write_target_from(target, key.lv(b, l), *arg.type, b, l); };

    if (allocates || step == Step::Next || step == Step::Prev) {
        emit_agg_copy(key.lv(b, l), std::get<ir::Place>(target.storage), kr, T::Store, b, l);
    }
    if (allocates) {
        assign();
    }
    const ir::Index found = b.assoc_traverse(a, key.lv(b, l), step, aty, l);
    b.open_region();
    assign();
    const ir::ExtraSlice hit = b.close_region();
    b.open_region();
    const ir::ExtraSlice miss = b.close_region();
    b.cond(b.convert(found, make_int_type(1, false), false, l), hit, miss, l);
    return found;
}

// Lower a fixed-width RHS streaming concatenation (LRM §11.4.14).
// `>>` (sliceSize==0): plain left-to-right concat, no reorder.
// `<<` (sliceSize>0): concatenate, then reverse the order of sliceSize-bit
// blocks (rightmost block becomes the MSB of the result).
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
        if (value_cat(ty) != ValueCat::scalar || module_.pool.is_float(ty)) {
            // TODO: a string / real / heap-handle leaf in a bitstream (LRM
            // 11.4.14 restricts streams to bit-stream types anyway).
            unsupported("streaming a non-integral aggregate leaf is not supported");
        }
        return b.load(lv, l);
    }
    return parts.size() == 1 ? parts[0] : b.concat(parts, l);
}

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
            unsupported("streaming concatenation `with` clause is not supported");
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
    if (value_cat(ct.element) != ValueCat::scalar || module_.pool.is_float(ct.element)) {
        // TODO: a real / aggregate / nested-container element (LRM 11.4.14
        // allows any bit-stream type). Each needs its own per-element
        // serialization inside the element loop, and a real is not a
        // bit-stream type at all.
        unsupported("streaming a container whose elements are not integral or string is not supported");
    }
    return module_.pool.layout(ct.element).width;
}

// Flatten `sc` into destination-order chunks.
void Lowerer::collect_stream_chunks(const StreamingConcatenationExpression& sc,
                                    std::vector<StreamChunk>&               out,
                                    hir::Builder&                           b,
                                    ir::SourceLoc                           l,
                                    bool                                    dyn_slice_ok) {
    for (const auto& stream : sc.streams()) {
        if (stream.withExpr) {
            unsupported("streaming concatenation `with` clause is not supported");
        }
    }
    if (sc.isFixedSize()) {
        bool four = false;
        for (const auto& stream : sc.streams()) {
            four = four || stream.operand->type->isFourState();
        }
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
        unsupported("slice size on a dynamically-sized streaming concatenation is not supported");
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
            unsupported("streaming an associative-array operand is not supported (LRM 11.4.14.1)");
        }
        if (is_string_expr(u)) {
            out.push_back({ .kind = StreamChunk::Kind::Str, .value = lower_expr(u, b) });
            continue;
        }
        if (is_queue(u) || is_dyn_array(u)) {
            const ir::Ref  cty = lower_type(*u.type);
            const ir::Type ct  = std::get<ir::Type>(module_.pool.get(cty));
            StreamChunk    c{ .kind     = StreamChunk::Kind::Elems,
                              .elems    = lower_lvalue(u, b, Access::Read),
                              .ty       = cty,
                              .is_queue = ct.kind == ir::Type::Kind::Queue };
            if (value_cat(ct.element) == ValueCat::string) {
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
        unsupported("streaming an associative-array aggregate member is not supported (LRM 11.4.14.1)");
    }
    if (t.kind == ir::Type::Kind::Queue || t.kind == ir::Type::Kind::DynArray) {
        StreamChunk c{
            .kind = StreamChunk::Kind::Elems, .elems = lv, .ty = ty, .is_queue = t.kind == ir::Type::Kind::Queue
        };
        if (value_cat(t.element) == ValueCat::string) {
            c.elem_is_str = true;
        } else {
            c.width = stream_granule_width(t);
        }
        out.push_back(c);
        return;
    }
    if (value_cat(ty) == ValueCat::string) {
        out.push_back({ .kind = StreamChunk::Kind::Str, .value = b.load(lv, l) });
        return;
    }
    if (value_cat(ty) != ValueCat::scalar || module_.pool.is_float(ty)) {
        // Mirrors serialize_agg_lvalue's own guard for the fixed-size case.
        unsupported("streaming a non-integral aggregate leaf is not supported");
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
        unsupported("streaming a " + std::to_string(w) +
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
    b.store(out_lv, empty, l);
    const auto append_str = [&](ir::Index sv) {
        const std::array<ir::Index, 2> parts{ b.load(out.lv(b, l), l), sv };
        const ir::Place                dst    = out.lv(b, l);
        const ir::Index                joined = b.concat(parts, l);
        b.store(dst, joined, l);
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
                emit_stream_elem_loop(c, b, l, [&](ir::Place elem) {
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
    for (const StreamChunk& c : chunks) {
        ir::Index add{};
        if (c.kind == StreamChunk::Kind::Str) {
            add = b.convert(b.unary(T::StrLen, c.value, l), i32, true, l);
        } else if (c.kind == StreamChunk::Kind::Fixed) {
            add = b.constant(module_.pool.put_int(i32, c.width / g), l);
        } else if (c.elem_is_str) {
            // A string per element: only the run can add the lengths up.
            const TempCell  acc      = make_temp_cell(i32, "stream_cnt");
            const ir::Place acc_lv   = acc.lv(b, l);
            const ir::Index acc_init = b.constant(module_.pool.put_int(i32, 0), l);
            b.store(acc_lv, acc_init, l);
            emit_stream_elem_loop(c, b, l, [&](ir::Place elem) {
                const ir::Index len  = b.convert(b.unary(T::StrLen, b.load(elem, l), l), i32, true, l);
                const ir::Place slot = acc.lv(b, l);
                const ir::Index cur  = b.load(acc.lv(b, l), l);
                const ir::Index next = b.binary(T::Add, cur, len, l);
                b.store(slot, next, l);
            });
            add = b.load(acc.lv(b, l), l);
        } else {
            const ir::Index size  = c.is_queue ? b.queue_size(*c.elems, c.ty, l) : b.dyn_array_size(*c.elems, c.ty, l);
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
// counted first and stored by index (no push exists).
void Lowerer::stream_fill_dynarr(ir::Place                    dst,
                                 std::span<const StreamChunk> chunks,
                                 ir::Ref                      aty,
                                 hir::Builder&                b,
                                 ir::SourceLoc                l) {
    using T            = hir::Inst::Tag;
    const ir::Type at = std::get<ir::Type>(module_.pool.get(aty));
    const uint32_t g  = stream_granule_width(at);
    const ir::Ref  i32 = make_int_type(32, false);
    b.dyn_array_new(dst, stream_granule_count(chunks, g, b, l), std::nullopt, aty, l);
    const TempCell  idx      = make_temp_cell(i32, "stream_o");
    const ir::Place idx_lv   = idx.lv(b, l);
    const ir::Index idx_init = b.constant(module_.pool.put_int(i32, 0), l);
    b.store(idx_lv, idx_init, l);
    walk_stream_granules(chunks, g, at.element, b, l, [&](ir::Index v) {
        const ir::Index k = b.load(idx.lv(b, l), l);
        b.store(b.elem_select(dst, k, aty, l), v, l);
        const ir::Place slot = idx.lv(b, l);
        const ir::Index one  = b.constant(module_.pool.put_int(i32, 1), l);
        const ir::Index next = b.binary(T::Add, k, one, l);
        b.store(slot, next, l);
    });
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
        emit_report(b, static_cast<uint32_t>(ir::Severity::Fatal), banner_at(sc.sourceRange.start()),
                   "streaming concatenation source is wider than its fixed-size target (LRM 11.4.14)", {},
                   l);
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
    b.store(acc_lv, acc_init, l);
    const TempCell  pos      = make_temp_cell(i32, "stream_p");
    const ir::Place pos_lv   = pos.lv(b, l);
    const ir::Index pos_init = b.constant(module_.pool.put_int(i32, 0), l);
    b.store(pos_lv, pos_init, l);

    const ir::Ref bit_ty = make_int_type(1, four);
    walk_stream_granules(chunks, /*g=*/1, bit_ty, b, l, [&](ir::Index bit_v) {
        const ir::Index p       = b.load(pos.lv(b, l), l);
        const ir::Index new_pos = stream_reorder_pos(p, w, nfull, leftover, slice, b, l);
        const ir::Index at      = b.binary(T::Sub, b.constant(module_.pool.put_int(i32, tw - 1), l), new_pos, l);
        // Written as a bit, which keeps a z (LRM 11.4.14 only moves bits).
        b.store(b.bit_select(acc.lv(b, l), at, l), bit_v, l);
        const ir::Place pos_dst  = pos.lv(b, l);
        const ir::Index one      = b.constant(module_.pool.put_int(i32, 1), l);
        const ir::Index pos_next = b.binary(T::Add, p, one, l);
        b.store(pos_dst, pos_next, l);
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
                unsupported("nested slice size in a streaming assignment target is not supported");
            }
            bind_stream_targets(inner, targets, b);
        } else {
            targets.push_back(is_unpacked_array(d) ? bind_place(d, b) : bind_target(d, b));
        }
    }
}

// Scatter the trimmed source over one destination operand.
void Lowerer::unpack_stream_dest(const AssignTarget&  target,
                                 StreamUnpack&        u,
                                 hir::Inst::Tag       tag,
                                 hir::Builder&        b,
                                 ir::SourceLoc        l,
                                 const IntraNbTiming* nbt) {
    const Expression& d = *target.expr;
    if (is_string_expr(d) || is_queue(d) || is_dyn_array(d)) {
        if (nbt != nullptr) {
            // TODO: a string / queue / dynamic-array operand of an intra-timed
            // streaming target. The greedy destination is rebuilt in place from
            // the trimmed stream (it resizes a container, writes it, then fills
            // it), which is not one deferrable leaf store; it needs the deferred
            // record's owned-handle tail class
            // (docs/design/intra-assignment-timing.md, R3).
            unsupported("intra-assignment timing on a streaming target with a string, "
                        "queue or dynamic-array operand is not supported");
        }
        const uint32_t bits = u.dyn_taken ? 0 : u.dyn_bits;
        u.dyn_taken         = true;
        unpack_stream_dynamic_dest(target, bits, u, b, l);
        return;
    }
    if (is_agg_bitstream_operand(d)) {
        unpack_stream_agg(std::get<ir::Place>(target.storage), lower_type(*d.type), u, tag, b, l, nbt);
        return;
    }
    const ir::Ref   ty  = lower_type(*d.type);
    const ir::Index val = take_stream_bits(u, module_.pool.layout(ty).width, ty, b, l);
    write_target(target, val, b, l, tag, nbt);
}

// A fixed unpacked array / struct destination: the exact inverse of
// serialize_agg_lvalue, walking leaves in declared order.
void Lowerer::unpack_stream_agg(ir::Place            lv,
                                ir::Ref              ty,
                                StreamUnpack&        u,
                                hir::Inst::Tag       tag,
                                hir::Builder&        b,
                                ir::SourceLoc        l,
                                const IntraNbTiming* nbt) {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
    if (t.kind == ir::Type::Kind::UnpackedArray) {
        const uint32_t n = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
        for (uint32_t k = 0; k < n; ++k) {
            const int32_t coord =
              t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k);
            const ir::Index idx = b.constant(
              module_.pool.put_int(make_int_type(32, false), static_cast<uint64_t>(static_cast<int64_t>(coord))), l);
            unpack_stream_agg(b.elem_select(lv, idx, ty, l), t.element, u, tag, b, l, nbt);
        }
        return;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        const auto fields = module_.pool.struct_fields(t.fields_id);
        for (uint32_t i = 0; i < fields.size(); ++i) {
            unpack_stream_agg(b.member_select(lv, i, ty, l), fields[i].type, u, tag, b, l, nbt);
        }
        return;
    }
    if (value_cat(ty) != ValueCat::scalar || module_.pool.is_float(ty)) {
        // TODO: a string / real / handle leaf inside an unpacked destination,
        // the mirror of serialize_agg_lvalue's own guard.
        unsupported("unpacking a stream into a non-integral aggregate leaf is not supported");
    }
    store_leaf(tag, nbt, lv, take_stream_bits(u, module_.pool.layout(ty).width, ty, b, l), b, l);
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
        b.store(dst, b.constant(string_value_ref(""), l), l);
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
        b.container_reset(dst, cty, l);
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
        b.store(slot, chunk, l);
    }
}

// `{>>{...}} = rhs` / `{<<S{...}} = rhs`.
void Lowerer::store_stream_target(const StreamingConcatenationExpression& sc,
                                  const Expression&                       rhs_expr,
                                  ir::Index                               rhs,
                                  hir::Inst::Tag                          tag,
                                  hir::Builder&                           b,
                                  ir::SourceLoc                           l,
                                  const IntraNbTiming*                    nbt) {
    for (const auto& stream : sc.streams()) {
        if (stream.withExpr) {
            unsupported("streaming concatenation `with` clause is not supported");
        }
    }
    if (rhs_expr.kind == ExpressionKind::Streaming || !rhs_expr.type->isFixedSize() ||
        !rhs_expr.type->isBitstreamType()) {
        // TODO: a dynamically sized source (a queue / string / another stream on
        // the right). The bit count is then a runtime value, so the destination
        // widths cannot be resolved at lower time the way they are below.
        unsupported("streaming assignment from a dynamically-sized source is not supported");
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
        illegal("streaming assignment source is narrower than its target (LRM 11.4.14.3)");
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
            unsupported("slice size that does not divide a streaming assignment target is not supported");
        }
        u.src = b.stream_reverse(u.src, static_cast<uint32_t>(s), l);
    }
    std::vector<AssignTarget> targets;
    bind_stream_targets(sc, targets, b);
    for (const AssignTarget& target : targets) {
        unpack_stream_dest(target, u, tag, b, l, nbt);
    }
}

} // namespace clotho::lower
