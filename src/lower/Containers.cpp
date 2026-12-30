// Dynamic arrays, queues, associative arrays and array methods.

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
Lowerer::Fits Lowerer::emit_dyn_array_new_expr(ir::Place                             dst,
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
        // is a literal, not a copyable handle, and is built apart as any literal
        // is (emit_handle_literal_init).
        const ir::Place build = make_arg_temp(aty, b, l);
        b.dyn_array_new(build, size, std::nullopt, aty, l);
        const Fits fits = emit_dyn_pattern_fill(build, aty, *as_assignment_pattern(*init), b, l);
        emit_where_fits(fits, b, l, [&] { b.container_move(dst, build, l); });
        return fits;
    }
    if (init != nullptr) {
        b.dyn_array_new(dst, size, lower_lvalue(*init, b, Access::Read), aty, l);
    } else {
        b.dyn_array_new(dst, size, std::nullopt, aty, l);
    }
    return {};
}

// Store the `n` elements of the fixed-size array place `src_lv`, in order, into the dynamic
// array place `dst`, which has that many.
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
    // Element by element in the code for a few, and in a loop for more: the code of the first
    // grows with the array.
    constexpr uint32_t kUnrolled = 8;
    const auto         copy      = [&](ir::Index at, ir::Index from) {
        emit_agg_copy(b.elem_select(dst, at, dst_ty, l), b.elem_select(src_lv, from, src_ty, l), dt.element, b, l);
    };
    if (n <= kUnrolled) {
        for (uint32_t k = 0; k < n; ++k) {
            copy(b.constant(module_.pool.put_int(i32, k), l), elem_coord_const(st, k, b, l));
        }
        return;
    }
    const DeclIndexMap map{ .first = st.left, .step = st.left <= st.right ? 1 : -1 };
    emit_count_loop(int_const(n, 64, b, l), b, l, [&](ir::Index k) {
        const ir::Index at = b.convert(k, i32, false, l);
        copy(at, decl_index_at(map, at, i32, b, l));
    });
}

// `dst = src` for a dynamic array or queue `dst` of type `dst_ty` and a fixed-size array
// place `src` of type `src_ty`: the whole assignment of LRM 7.5.1 and 7.10.2, which gives
// `dst` the array's size.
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
        b.container_copy(dst, tmp, l);
        return;
    }
    b.dyn_array_new(dst, b.constant(module_.pool.put_int(i32, n), l), std::nullopt, dst_ty, l);
    emit_fixed_place_into_dynarr(dst, src_lv, src_ty, dst_ty, n, b, l);
}

// The same for the expression `src`, a fixed-size array variable or slice. Its indices are
// evaluated before `dst` changes, which they can read.
Lowerer::Fits Lowerer::emit_fixed_array_into_container(ir::Place         dst,
                                                       ir::Ref           dst_ty,
                                                       const Expression& src,
                                                       hir::Builder&     b,
                                                       ir::SourceLoc     l) {
    const Checked<ir::Place> from = lower_array_operand(src, b);
    emit_where_fits(
      from.fits, b, l, [&] { emit_fixed_place_into_container(dst, dst_ty, from.value, lower_type(*src.type), b, l); });
    return from.fits;
}

// Whole dynamic-array assignment (LRM 7.5): `arr = new[n]` / `arr = new[n](src)`
// (allocate + optional element copy) or `arr = other` (deep copy). Element
// writes (`arr[i] = x`) are ordinary Stores over an ElemSelect and do not
// reach here.
ir::Place Lowerer::lower_dyn_array_assign(const AssignmentExpression& a, hir::Builder& b, WriteWhen when) {
    const ir::SourceLoc l   = loc(a);
    const ir::Place     dst = lower_lvalue(a.left(), b, Access::Write);
    const ir::Ref       aty = lower_type(*a.left().type);
    if (a.isNonBlocking()) {
        lower_container_nba(a.right(), dst, aty, b, l, when);
        return dst;
    }
    // The store writes `dst` only where its value fits.
    static_cast<void>(emit_dyn_array_store(dst, aty, a.right(), b, l));
    return dst;
}

// `lhs <= rhs` and its timed forms onto a queue, dynamic array or associative array (LRM
// 10.4.2), whose value is one update that owns a copy. A variable or element of the target's
// type, whatever its bound, is copied from. A call result of that type, and the queue built for
// a concatenation, a pattern, a slice or a stream, are temporaries that the update takes. Any
// other source is first assigned to a temporary, as a blocking assignment does it.
void Lowerer::lower_container_nba(const Expression& rhs,
                                  ir::Place         dst,
                                  ir::Ref           ty,
                                  hir::Builder&     b,
                                  ir::SourceLoc     l,
                                  WriteWhen         when) {
    const Expression& src       = unwrap_conversion(rhs);
    const bool        same_type = without_bound(lower_type(*src.type)) == without_bound(ty);
    if (same_type && (is_plain_handle_place(src) || src.kind == ExpressionKind::ElementSelect)) {
        copy_container(dst, lower_lvalue(src, b, Access::Read), b, l, when);
        return;
    }
    const bool builds_queue =
      is_queue(src) && (src.kind == ExpressionKind::Concatenation || src.kind == ExpressionKind::RangeSelect ||
                        src.kind == ExpressionKind::Streaming || as_assignment_pattern(src) != nullptr);
    const Checked<ir::Place> from = same_type && src.kind == ExpressionKind::Call
                                      ? Checked<ir::Place>{ lower_lvalue(src, b, Access::Read), {} }
                                    : same_type && builds_queue ? materialize_queue_rvalue(rhs, b)
                                                                : sample_value(rhs, ty, b, l);
    emit_where_fits(from.fits, b, l, [&] { copy_container(dst, from.value, b, l, when, /*last_use=*/true); });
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
Lowerer::Fits Lowerer::emit_container_store(Dest              dest,
                                            ir::Place         dst,
                                            ir::Ref           ty,
                                            const Expression& rhs,
                                            hir::Builder&     b,
                                            ir::SourceLoc     l) {
    Fits fits;
    switch (std::get<ir::Type>(module_.pool.get(ty)).kind) {
        case ir::Type::Kind::DynArray:
            fits = emit_dyn_array_store(dst, ty, rhs, b, l);
            break;
        case ir::Type::Kind::Queue:
            fits = emit_queue_store(dst, ty, rhs, b, l);
            break;
        case ir::Type::Kind::Assoc:
            emit_assoc_store(dst, ty, rhs, b, l);
            break;
        default:
            internal_error("internal: whole-container store on a non-container type");
    }
    // A new destination holds no value to keep.
    if (fits && dest == Dest::New) {
        emit_unless(*fits, b, l, [&] { b.container_delete(dst, l); });
    }
    return fits;
}

Lowerer::Fits Lowerer::emit_dyn_array_store(ir::Place         dst,
                                            ir::Ref           aty,
                                            const Expression& rhs_expr,
                                            hir::Builder&     b,
                                            ir::SourceLoc     l) {
    if (is_array_concat(rhs_expr)) {
        return store_queue_rvalue(dst, rhs_expr, b, l);
    }
    // `d = '{e0, e1, ...}` (LRM 10.9): the source is an assignment-pattern
    // literal, not another handle — materialize it element-wise rather than
    // deep-copying a handle (emit_handle_literal_init allocates + stores).
    if (as_assignment_pattern(rhs_expr) != nullptr) {
        return emit_checked_store(Dest::Existing, dst, aty, rhs_expr, b, l);
    }
    if (rhs_expr.kind == ExpressionKind::NewArray) {
        return emit_dyn_array_new_expr(dst, rhs_expr.as<slang::ast::NewArrayExpression>(), aty, b, l);
    }
    if (const auto* cast = unwrap_conversion(rhs_expr).as_if<ConversionExpression>();
        cast != nullptr && is_dyn_array(*cast)) {
        return store_regrouped(dst, aty, *cast, b, l);
    }
    const Expression& rhs = unwrap_conversion(rhs_expr);
    if (is_queue(rhs)) {
        // `d = q` (LRM 7.5.1's resizeable assignment). materialize_queue_rvalue
        // resolves ANY queue rvalue shape (a variable, a slice, a
        // concatenation) to a handle lvalue, matching the plain-dynarr
        // fallback below.
        return store_queue_rvalue(dst, rhs, b, l);
    }
    if (is_unpacked_array(rhs)) {
        // `d = f` (LRM 7.5.1's resizeable assignment).
        return emit_fixed_array_into_container(dst, aty, rhs, b, l);
    }
    // arr = other: deep copy the source handle (value semantics).
    b.container_copy(dst, lower_lvalue(rhs_expr, b, Access::Read), l);
    return {};
}

// Store each element of an assignment-pattern literal into an already-allocated
// dynamic array `dst` at its positional coordinate. Used for `new[N]('{...}')`
// where the array is sized to N and the pattern fills the low elements; a
// replicated pattern (`'{M{x}}`) expands its single stored copy M times.
Lowerer::Fits Lowerer::emit_dyn_pattern_fill(ir::Place                                          dst,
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
    Fits fits;
    for (uint32_t k = 0; k < n * reps; ++k) {
        const ir::Index idx = b.constant(module_.pool.put_int(make_int_type(32, false), k), l);
        const Fits      element =
          emit_checked_store(Dest::New, b.elem_select(dst, idx, aty, l), t.element, *elems[k % n], b, l);
        fits = both_fit(fits, element, b, l);
    }
    return fits;
}

// A dynamic-array built-in method used as an rvalue or statement (LRM 7.5).
// The receiver arrives as arguments()[0], like a string method.
ir::Operand Lowerer::lower_dyn_array_method(std::string_view      name,
                                            const CallExpression& call,
                                            hir::Builder&         b,
                                            ir::SourceLoc         l) {
    const ir::Place arr = lower_lvalue(*call.arguments()[0], b, method_access(name));
    if (name == "size") {
        return b.convert(b.container_size(arr, l), lower_type(*call.type), call.type->isSigned(), l);
    }
    if (name == "delete") {
        return b.container_delete(arr, l);
    }
    if (name == "reverse") {
        return b.container_reverse(arr, l);
    }
    if (name == "sort" || name == "rsort") {
        return lower_array_sort(name, call, arr, arr, b, l);
    }
    if (name == "shuffle") {
        return b.container_shuffle(arr, l);
    }
    if (is_locator_method(name) || is_reduction_method(name)) {
        return lower_array_iter_method(name, call, arr, b, l);
    }
    // TODO: `map` (LRM 7.12.5).
    unsupported(E(90), "dynamic array method '" + std::string(name) + "' is not supported");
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
        b.container_reverse(mirror, l);
    } else if (name == "shuffle") {
        b.container_shuffle(mirror, l);
    } else {
        lower_array_sort(name, call, arr, mirror, b, l);
    }

    emit_fixed_mirror_copy(arr, aty, mirror, mty, map, /*to_mirror=*/false, b, l);
    b.container_delete(mirror, l);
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
    b.assign(pos_lv, pos_init, l);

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
    emit_agg_copy(dst, src, er, b, l);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Place slot = pos.lv(b, l);
    const ir::Index cur  = b.load(pos.lv(b, l), l);
    const ir::Index one  = iconst(i32, 1, b, l);
    const ir::Index next = b.binary(T::Add, cur, one, l);
    b.assign(slot, next, l);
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
    emit_agg_copy(temp, elem, er, b, l);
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
        const_uint(*args[1], "the dimension argument of an iterator index method (LRM 7.12.4)") != 1) {
        // LRM 7.12.4: an array method iterator visits dimension 1 only, so it
        // has no index for any other dimension.
        cur_range_ = call.sourceRange;
        illegal(E(91), "the iterator index method is only valid for dimension 1 (LRM 7.12.4)");
    }
    for (size_t k = iter_stack_.size(); k-- > 0;) {
        if (iter_stack_[k].var == &sym) {
            const ir::Index cur  = b.load(iter_stack_[k].index.lv(b, l), l);
            const ir::Ref   i32  = make_int_type(32, false);
            const ir::Index decl = decl_index_at(iter_stack_[k].map, cur, i32, b, l);
            return b.convert(decl, lower_type(*call.type), call.type->isSigned(), l);
        }
    }
    unsupported(E(92), "the iterator index method is only supported inside its own `with` clause");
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
      w.map.fixed ? iconst(i32, w.map.fixed_count, b, l) : b.convert(b.container_size(arr, l), i32, true, l);
    b.assign(w.bound.lv(b, l), size, l);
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
    emit_agg_copy(dst, walk_element(w, k, b, l), w.elem, b, l);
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
    b.assign(start, iconst(i32, 0, b, l), l);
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
    b.assign(slot, b.binary(T::Add, at, iconst(i32, 1, b, l), l), l);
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
        illegal(E(93),
                "array method '" + std::string(name) +
                  "' needs a `with` clause whose value can be compared: the relational operators are not "
                  "defined for an unpacked struct or array (LRM 7.12.1, 7.12.3)");
    }
    if ((name == "min" || name == "max" || name == "unique" || name == "unique_index") && !kty.isNumeric() &&
        !kty.getCanonicalType().isString()) {
        // LRM 7.12.1: min, max, unique and unique_index require relational operators
        // (<, >, ==), which are not defined for class handles (8.4), chandles, events
        // or virtual interfaces.
        cur_range_ = iter_expr != nullptr ? iter_expr->sourceRange : call.sourceRange;
        illegal(E(93),
                "array method '" + std::string(name) +
                  "' needs a `with` clause whose value has relational operators defined (LRM 7.12.1)");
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
        // The first element starts the fold: LRM 7.12.3 returns the operator applied to all
        // the elements, which for one element is that element. The zero is read only by the
        // empty-array return below; a non-empty array overwrites it on its first element.
        acc = make_temp_cell(rty, "arrm_acc");
        b.assign(acc.lv(b, l), b.constant(module_.pool.put_int(rty, 0), l), l);
    } else {
        res = make_arg_temp(rty, b, l);
        b.container_delete(*res, l);
    }

    TempCell best, have, key_cell, dup, scan;
    if (minmax) {
        // `best` is only read once `have` is set, so it needs no initializer.
        best = make_temp_cell(lower_type(kty), "arrm_best");
        have = make_temp_cell(bit1, "arrm_have");
        b.assign(have.lv(b, l), zero1, l);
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
            const ir::Index first   = b.binary(T::Eq, k, b.constant(module_.pool.put_int(i32, 0), l), l);
            b.assign(acc_lv, b.select(first, widened, folded, l), l);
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
            b.assign(have.lv(b, l), one1, l);
            b.assign(best.lv(b, l), key, l);
            b.container_delete(*res, l);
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
            b.assign(key_lv, key_val, l);
            b.assign(dup.lv(b, l), zero1, l);
            const ir::Place scan_lv   = scan.lv(b, l);
            const ir::Index scan_init = b.constant(module_.pool.put_int(i32, 0), l);
            b.assign(scan_lv, scan_init, l);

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
            b.assign(dup.lv(b, l), one1, l);
            const ir::ExtraSlice mark_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice nomark_r = b.close_region();
            b.cond(same, mark_r, nomark_r, l);
            const ir::ExtraSlice sbody = b.close_region();

            b.open_region();
            const ir::Index scan_at   = b.load(scan.lv(b, l), l);
            const ir::Index scan_one  = b.constant(module_.pool.put_int(i32, 1), l);
            const ir::Index next_scan = b.binary(T::Add, scan_at, scan_one, l);
            b.assign(scan.lv(b, l), next_scan, l);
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
                b.container_delete(*res, l);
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
    // An empty array reduces to 0 -- LRM 7.12.3 does not say, and Verilator answers
    // 0 for all five, including `product` and `and` (docs/LRM_NOTES.md, note 8).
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
        const ir::Index size = b.container_size(base, l);
        const ir::Index idx  = b.binary(hir::Inst::Tag::Sub, size, b.constant(module_.pool.put_int(i32, 1), l), l);
        return b.elem_select(base, idx, arr_ty, l);
    }
    // Inside a slice bound of another queue, or the index of a random one in a constraint, `$` is
    // the last index of this one (LRM 6.20.7). Elsewhere, as in `q[s[$-1]]` outside a constraint,
    // `$` with operators is refused, since a write to `$+1` has to append (#164).
    std::optional<Restore<std::optional<QueueDollarCtx>>> dollar;
    if (is_queue(es.value()) && queue_dollar_) {
        dollar.emplace(queue_dollar_, QueueDollarCtx{ base, arr_ty });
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
                              E(94),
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
        return materialize_queue_rvalue(key, b).value;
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
        unsupported(E(95),
                    "a non-variable dynamic-array / associative-array key expression "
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
    emit_agg_store(Dest::New, temp, kr, src, b, l);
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
        b.assign(copy, *text, l);
        return b.load(copy, l);
    }
    if (!is_agg_abi_ref(kr) && !is_handle_ref(kr)) {
        return key;
    }
    const ir::Place copy = is_agg_abi_ref(kr) ? make_canonical_agg_temp(kr, b, l) : make_arg_temp(kr, b, l);
    emit_agg_copy(copy, std::get<ir::Place>(key), kr, b, l);
    return copy;
}

namespace {

// Whether `e`, stripped of implicit conversions, names a queue that is stored somewhere: a
// variable, or an element or member of one, a nested queue or a class property included.
bool is_stored_queue(const Expression& e) {
    return e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue ||
           e.kind == ExpressionKind::ElementSelect || e.kind == ExpressionKind::MemberAccess;
}

} // namespace

// Assigns to `dst` the queue that materialize_queue_rvalue gives for `rhs`: a stored queue is
// copied, and a result or a temporary, which has no further use, is moved.
Lowerer::Fits Lowerer::store_queue_rvalue(ir::Place dst, const Expression& rhs, hir::Builder& b, ir::SourceLoc l) {
    const Checked<ir::Place> from = materialize_queue_rvalue(rhs, b);
    emit_where_fits(from.fits, b, l, [&] {
        if (is_stored_queue(unwrap_conversion(rhs))) {
            b.container_copy(dst, from.value, l);
        } else {
            b.container_move(dst, from.value, l);
        }
    });
    return from.fits;
}

// Materialize a queue-typed rvalue into a handle place. A plain queue
// variable / queue-returning call already has a handle place and is returned
// as-is (no copy). A non-lvalue queue value — an assignment pattern '{...}, a
// concatenation {q, e}, or a slice q[a:b] (LRM 7.10.4) — is built element-wise
// into a fresh temp queue handle (cleared first, so a re-triggered process
// reuses the same slot) and that temp's place is returned. The temp never
// aliases a source, so a self-referential `q = {q, e}` is safe.
Lowerer::Checked<ir::Place> Lowerer::materialize_queue_rvalue(const Expression& expr, hir::Builder& b) {
    const Expression&   e = unwrap_conversion(expr);
    const ir::SourceLoc l = loc(e);
    if (is_stored_queue(e) || e.kind == ExpressionKind::Call) {
        return { lower_lvalue(e, b, Access::Read), {} };
    }
    // The temp holds the expression's whole value, so its type is unbounded even where
    // slang types the expression with a bounded target's type: the consumer that stores
    // it applies its own bound, once, and reports an overflow once with the full count
    // (docs/LRM_NOTES.md, note 6).
    // A concatenation can be of a dynamic or fixed-size array type too.
    const ir::Ref   qty = expr.type->isQueue() ? without_bound(lower_type(*expr.type)) : element_queue_type(*expr.type);
    const ir::Place tmp = make_arg_temp(qty, b, l);
    if (const auto* cast = e.as_if<ConversionExpression>()) {
        const Fits fits = store_regrouped(tmp, qty, *cast, b, l);
        if (fits) {
            emit_unless(*fits, b, l, [&] { b.container_delete(tmp, l); });
        }
        return { tmp, fits };
    }
    b.container_delete(tmp, l);
    const Fits fits = append_queue_pieces(tmp, e, qty, b, l);
    return { tmp, fits };
}

// Append the element pieces of a queue-valued rvalue `e` onto the dst handle:
// a slice (append the source's [a:b] range), or the operands of a
// concatenation / elements of an assignment pattern — each either a whole
// queue (spliced in via a full-range append) or a single element (pushed to
// the back). A queue-typed piece is itself materialized first (nested slice /
// concat).
Lowerer::Fits Lowerer::append_queue_pieces(ir::Place         dst,
                                           const Expression& e,
                                           ir::Ref           qty,
                                           hir::Builder&     b,
                                           ir::SourceLoc     l) {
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
        const Checked<ir::Place> source = materialize_queue_rvalue(rs.value(), b);
        const ir::Place          src    = source.value;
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
        return source.fits;
    }
    const auto* pat = as_assignment_pattern(e);
    if (pat == nullptr && e.kind != ExpressionKind::Concatenation) {
        // TODO: other queue rvalue sources (an unpacked-array cast, a
        // replication concat, etc.).
        unsupported(E(96), "queue assignment from this expression is not supported");
    }
    const std::span<const Expression* const> pieces =
      pat != nullptr ? pat->elements() : e.as<ConcatenationExpression>().operands();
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
    Fits                    fits;
    for (const Expression* op : pieces) {
        if (concat_elem_ty != nullptr && splices_elements(*op, *concat_elem_ty)) {
            const Fits spliced = append_array_elements(dst, qty, *op, *concat_elem_ty, b);
            fits               = both_fit(fits, spliced, b, l);
            continue;
        }
        // A single element operand.
        const Checked<ir::Operand> element = lower_container_element_value(*op, qty, b, l);
        b.queue_push(dst, element.value, /*front=*/false, qty, l);
        fits = both_fit(fits, element.fits, b, l);
    }
    return fits;
}

// Whether an item of an unpacked array concatenation of `element`s represents the elements of
// an array rather than one element (LRM 10.10).
bool Lowerer::splices_elements(const Expression& item, const slang::ast::Type& element) {
    return item.type->isUnpackedArray() && !item.type->isEquivalent(element);
}

// Appends the elements of the array `item` to the queue `dst`, from the left, those of an
// associative array in index order, each converted to `element`, the queue's element type
// (LRM 10.10, 10.8).
Lowerer::Fits Lowerer::append_array_elements(ir::Place               dst,
                                             ir::Ref                 qty,
                                             const Expression&       item,
                                             const slang::ast::Type& element,
                                             hir::Builder&           b) {
    const ir::SourceLoc l  = loc(item);
    const ir::Ref       er = std::get<ir::Type>(module_.pool.get(qty)).element;
    // What is left of a cast is one that regroups the bits, which is a value of its own.
    const Expression& array = unwrap_conversion(item);
    const ir::Ref     sty   = lower_type(*array.type);
    const ir::Type    st    = std::get<ir::Type>(module_.pool.get(sty));
    const Checked<ir::Place> whole = lower_agg_eq_operand(array, b);
    const ir::Place          src   = whole.value;
    if ((st.kind == ir::Type::Kind::Queue || st.kind == ir::Type::Kind::DynArray) && st.element == er) {
        // Every element: the upper bound is clamped to the last one.
        const ir::Ref   i64  = make_int_type(64, false);
        const ir::Index from = b.constant(module_.pool.put_int(i64, 0), l);
        const ir::Index to   = b.constant(module_.pool.put_int(i64, static_cast<uint64_t>(INT64_MAX)), l);
        b.queue_append_range(dst, src, from, to, qty, l);
        return whole.fits;
    }
    const slang::ast::Type& from = *array.type->getCanonicalType().getArrayElementType();
    const auto              push = [&](ir::Place elem) {
        ir::Operand value = elem;
        if (storage_class(er) == StorageClass::Container) {
            if (st.element != er) {
                const ir::Place copy = make_arg_temp(er, b, l);
                if (std::get<ir::Type>(module_.pool.get(st.element)).kind == ir::Type::Kind::UnpackedArray) {
                    emit_fixed_place_into_container(copy, er, elem, st.element, b, l);
                } else {
                    b.container_copy(copy, elem, l);
                }
                value = copy;
            }
        } else if (is_agg_abi_ref(er)) {
            // Into the layout `rt_elem_ops::stride` is computed from
            // (lower_container_element_value).
            const ir::Place copy = make_canonical_agg_temp(er, b, l);
            b.assign(copy, b.load(elem, l), l);
            value = copy;
        } else {
            ir::Index v = b.load(elem, l);
            if (element.isIntegral() || element.isFloating()) {
                v = coerce(v, from, er, b, l);
            }
            value = v;
        }
        b.queue_push(dst, value, /*front=*/false, qty, l);
    };
    if (st.kind == ir::Type::Kind::Assoc) {
        emit_entry_loop(src, sty, b, l, push);
    } else {
        emit_elem_loop(src, sty, b, l, push);
    }
    return whole.fits;
}

// Whether `expr` is an unpacked array concatenation (LRM 10.10).
bool Lowerer::is_array_concat(const Expression& expr) {
    const Expression& e = unwrap_conversion(expr);
    return e.kind == ExpressionKind::Concatenation && e.type->isUnpackedArray();
}

// The unbounded queue type of the elements of `array`, an unpacked array type.
ir::Ref Lowerer::element_queue_type(const slang::ast::Type& array) {
    const slang::ast::Type& element = *array.getCanonicalType().getArrayElementType();
    ir::Type                t;
    t.kind        = ir::Type::Kind::Queue;
    t.element     = lower_type(element);
    t.elem_signed = element.isSigned();
    guard_container_element(element.getCanonicalType(), t.element, "queue");
    return module_.pool.put(ir::Item{ t });
}

// Whether `expr` is a concatenation of a fixed-size array type that has to be built as a queue
// first: it has a queue, dynamic or associative array item, whose number of elements only the
// run finds, or an array item whose elements are containers of another kind than the target's.
bool Lowerer::is_looped_concat(const Expression& expr) {
    if (!is_array_concat(expr)) {
        return false;
    }
    const auto&             concat  = unwrap_conversion(expr).as<ConcatenationExpression>();
    const slang::ast::Type& element = *concat.type->getCanonicalType().getArrayElementType();
    return is_unpacked_array(concat) && std::ranges::any_of(concat.operands(), [&](const Expression* item) {
               if (!splices_elements(*item, element)) {
                   return false;
               }
               const slang::ast::Type& from = *item->type->getCanonicalType().getArrayElementType();
               return !is_unpacked_array(*item) ||
                      (storage_class(lower_type(element)) == StorageClass::Container && !from.isEquivalent(element));
           });
}

// Copies the elements of the concatenation `expr`, one is_looped_concat accepts, into `dst`, a
// fixed-size array of type `type`. Returns whether there are as many as `dst` has. Where there
// are not, that is a run-time error and `dst` is left alone (LRM 10.10, 7.6).
ir::Index Lowerer::fill_from_concat(ir::Place dst, ir::Ref type, const Expression& expr, hir::Builder& b) {
    using T                  = hir::Inst::Tag;
    const ir::SourceLoc l    = loc(expr);
    const ir::Type      t    = std::get<ir::Type>(module_.pool.get(type));
    const uint32_t      n    = ir::types::array_dim(t);
    const ir::Ref       qty  = element_queue_type(*unwrap_conversion(expr).type);
    const Checked<ir::Place> all   = materialize_queue_rvalue(expr, b);
    const ir::Index          sized = holds_elements(all.value, n, b, l);
    emit_when(
      b.unary(T::Bnot, sized, l),
      b,
      l,
      [&] {
          emit_report(b,
                      static_cast<uint32_t>(ir::Severity::Error),
                      banner_at(expr.sourceRange.start()),
                      "the concatenation does not have as many elements as its fixed-size target (LRM 10.10)",
                      {},
                      l);
      },
      /*unlikely=*/true);
    const ir::Index fits = *both_fit(all.fits, sized, b, l);
    emit_when(fits, b, l, [&] { copy_elements_to_array(dst, type, all.value, qty, b, l); });
    return fits;
}

// Whether the queue or dynamic array at `from` has `n` elements.
ir::Index Lowerer::holds_elements(ir::Place from, uint32_t n, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref   i32  = make_int_type(32, false);
    const ir::Index size = b.convert(b.container_size(from, l), i32, false, l);
    return b.binary(hir::Inst::Tag::Eq, size, b.constant(module_.pool.put_int(i32, n), l), l);
}

// Copies the elements of the queue or dynamic array `from`, of type `from_ty`, into the
// fixed-size array `dst`, of type `type`, from its left bound. There are as many as `dst` has.
void Lowerer::copy_elements_to_array(ir::Place     dst,
                                     ir::Ref       type,
                                     ir::Place     from,
                                     ir::Ref       from_ty,
                                     hir::Builder& b,
                                     ir::SourceLoc l) {
    const ir::Type     t   = std::get<ir::Type>(module_.pool.get(type));
    const ir::Ref      i32 = make_int_type(32, false);
    const DeclIndexMap map{ .first = t.left, .step = t.left <= t.right ? 1 : -1 };
    emit_count_loop(int_const(ir::types::array_dim(t), 64, b, l), b, l, [&](ir::Index k) {
        const ir::Index at = b.convert(k, i32, false, l);
        emit_agg_copy(b.elem_select(dst, decl_index_at(map, at, i32, b, l), type, l),
                      b.elem_select(from, at, from_ty, l),
                      t.element,
                      b,
                      l);
    });
}

// Whole-queue assignment (LRM 7.10): `q = other` deep-copies the source
// handle; a concatenation ({q, e}), assignment pattern ('{...}), or slice
// (q[a:b]) is materialized element-wise into a temp and then deep-copied in.
// Element writes (`q[i] = x`) are ordinary Stores over an ElemSelect and do
// not reach here.
ir::Place Lowerer::lower_queue_assign(const AssignmentExpression& a, hir::Builder& b, WriteWhen when) {
    const ir::SourceLoc l   = loc(a);
    const ir::Place     dst = lower_lvalue(a.left(), b, Access::Write);
    const ir::Ref       qty = lower_type(*a.left().type);
    if (a.isNonBlocking()) {
        lower_container_nba(a.right(), dst, qty, b, l, when);
        return dst;
    }
    // The store writes `dst` only where its value fits.
    static_cast<void>(emit_queue_store(dst, qty, a.right(), b, l));
    return dst;
}

// A source shape a container deep copy can address directly: a named variable,
// a hierarchical reference, or a struct member. Not an element select or a call
// result, neither of which the dynarr-into-queue runtime path can take.
bool Lowerer::is_plain_handle_place(const Expression& e) {
    return e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue ||
           e.kind == ExpressionKind::MemberAccess;
}

Lowerer::Fits Lowerer::emit_queue_store(ir::Place         dst,
                                        ir::Ref           qty,
                                        const Expression& rhs_expr,
                                        hir::Builder&     b,
                                        ir::SourceLoc     l) {
    // q = d: whole dynamic-array-into-queue copy (LRM 7.10). An empty source
    // clears the queue to size 0.
    const Expression& rhs = unwrap_conversion(rhs_expr);
    if (is_dyn_array(rhs)) {
        if (!is_plain_handle_place(rhs)) {
            // TODO: queue = <dynamic-array rvalue> where the source is not a
            // plain variable (a call result, slice, etc.) — needs the source
            // materialized into a temp dynarray handle first.
            unsupported(E(96), "queue assignment from this dynamic-array expression is not supported");
        }
        b.container_copy(dst, lower_lvalue(rhs, b, Access::Read), l);
        return {};
    }
    if (is_unpacked_array(rhs)) {
        // q = f: whole fixed-array-into-queue copy (LRM 7.10.2).
        return emit_fixed_array_into_container(dst, qty, rhs, b, l);
    }
    if (const auto* cast = rhs.as_if<ConversionExpression>()) {
        return store_regrouped(dst, qty, *cast, b, l);
    }
    return store_queue_rvalue(dst, rhs_expr, b, l);
}

// Whole-associative-array assignment (LRM 7.9): `a = other` deep-copies the
// source map (the pattern default included — it is part of the value), and
// `a = '{...}` rebuilds it from a literal (7.9.11). Element writes (`a[k] = x`)
// are ordinary Stores over an AssocSelect and do not reach here.
ir::Place Lowerer::lower_assoc_assign(const AssignmentExpression& a, hir::Builder& b, WriteWhen when) {
    const ir::SourceLoc l   = loc(a);
    const ir::Place     dst = lower_lvalue(a.left(), b, Access::Write);
    const ir::Ref       aty = lower_type(*a.left().type);
    if (a.isNonBlocking()) {
        lower_container_nba(a.right(), dst, aty, b, l, when);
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
        emit_assoc_literal_init(dst, aty, unwrap_conversion(rhs_expr), b, l);
        return;
    }
    if (!is_assoc_source_place(rhs_expr)) {
        // TODO: an associative-array source that is none of those three shapes.
        // LRM 7.9 defines no other whole-array value, so this is a defensive
        // guard rather than a known gap.
        unsupported(E(99), "associative array assignment from a non-variable value is not supported");
    }
    b.container_copy(dst, lower_lvalue(rhs_expr, b, Access::Read), l);
}

// One element value on its way into a container, in the form the backend wants:
// an ordinary value for a scalar / string / handle element, and an LVALUE
// for an aggregate element, which crosses the rt_queue_* ABI as a pointer to its
// storage image. A non-lvalue aggregate actual (a `'{...}` pattern) is staged
// into a canonical aggregate temp first -- the same shape an aggregate
// associative-array key takes (lower_assoc_key).
Lowerer::Checked<ir::Operand> Lowerer::lower_container_element_value(const Expression& val,
                                                                     ir::Ref           container_ty,
                                                                     hir::Builder&     b,
                                                                     ir::SourceLoc     l) {
    const ir::Ref er = std::get<ir::Type>(module_.pool.get(container_ty)).element;
    if (storage_class(er) == StorageClass::Container) {
        // A nested container element crosses as a pointer to ITS handle, which the
        // runtime then deep-copies.
        const ir::Type::Kind kind = std::get<ir::Type>(module_.pool.get(er)).kind;
        const Expression&    src  = unwrap_conversion(val);
        // An array of another kind converting to the element's type is another handle (or
        // no handle) at run time: it is assigned to a temporary of the element's kind, not
        // read as one.
        const bool other = kind == ir::Type::Kind::Queue      ? is_dyn_array(src) || is_unpacked_array(src)
                           : kind == ir::Type::Kind::DynArray ? is_queue(src) || is_unpacked_array(src)
                                                              : false;
        if (other || (kind == ir::Type::Kind::DynArray && is_array_concat(src))) {
            const ir::Place tmp  = make_arg_temp(er, b, l);
            const Fits      fits = emit_container_store(Dest::New, tmp, er, val, b, l);
            return { tmp, fits };
        }
        // A queue value that is not already a handle lvalue (a '{...} pattern, a
        // concatenation, a slice) materializes into a temp handle first, exactly as a
        // whole-queue assignment source does.
        if (kind == ir::Type::Kind::Queue) {
            const Checked<ir::Place> built = materialize_queue_rvalue(val, b);
            return { built.value, built.fits };
        }
        if (!is_struct_lvalue_shape(src) && src.kind != ExpressionKind::Call) {
            // TODO: a non-variable dynamic-array element value (`new[n]` / a
            // pattern), which needs the dynamic-array twin of
            // materialize_queue_rvalue.
            unsupported(E(100), "this dynamic-array value as a container element is not supported");
        }
        return { lower_lvalue(src, b, Access::Read), {} };
    }
    if (!is_agg_abi_ref(er)) {
        return { lower_expr(val, b), {} };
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
        return { lower_lvalue(src, b, Access::Read), {} };
    }
    const ir::Place temp = make_canonical_agg_temp(er, b, l);
    if (is_struct_lvalue_shape(src)) {
        emit_agg_copy(temp, lower_lvalue(src, b, Access::Read), er, b, l);
        return { temp, {} };
    }
    const Fits fits = emit_checked_store(Dest::New, temp, er, src, b, l);
    return { temp, fits };
}

// What a container built-in method does to its receiver (LRM 7.9 / 7.10 / 7.12).
Access method_access(std::string_view name) {
    const bool writes = name == "push_back" || name == "push_front" || name == "pop_back" || name == "pop_front" ||
                        name == "insert" || name == "delete" || name == "reverse" || name == "sort" ||
                        name == "rsort" || name == "shuffle" || name == "new";
    return writes ? Access::Write : Access::Read;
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
        return b.convert(b.container_size(q, l), lower_type(*call.type), call.type->isSigned(), l);
    }
    if (name == "push_back" || name == "push_front") {
        return b.queue_push(q, lower_container_element_value(*args[1], qty, b, l).value, name == "push_front", qty, l);
    }
    if (name == "pop_back" || name == "pop_front") {
        return b.queue_pop(q, name == "pop_front", qty, l);
    }
    // The index of insert() and delete() is an `integer` (LRM 7.10.2.2, 7.10.2.3).
    const auto index = [&] { return lower_index_as(*args[1], make_int_type(32, true), b); };
    if (name == "insert") {
        const ir::Index   idx  = index();
        const ir::Operand elem = lower_container_element_value(*args[2], qty, b, l).value;
        return b.queue_insert(q, idx, elem, qty, l);
    }
    if (name == "delete") {
        // q.delete() clears all; q.delete(i) removes one element.
        if (args.size() > 1) {
            return b.queue_delete(q, index(), qty, l);
        }
        return b.container_delete(q, l);
    }
    if (name == "reverse") {
        return b.container_reverse(q, l);
    }
    if (name == "sort" || name == "rsort") {
        return lower_array_sort(name, call, q, q, b, l);
    }
    if (name == "shuffle") {
        return b.container_shuffle(q, l);
    }
    if (is_locator_method(name) || is_reduction_method(name)) {
        return lower_array_iter_method(name, call, q, b, l);
    }
    // TODO: `map` (LRM 7.12.5).
    unsupported(E(101), "queue method '" + std::string(name) + "' is not supported");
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
        return b.convert(b.container_size(a, l), lower_type(*call.type), call.type->isSigned(), l);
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
        return b.container_delete(a, l);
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
    unsupported(E(102), "associative array method '" + std::string(name) + "' is not supported");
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
        emit_agg_copy(key.lv(b, l), std::get<ir::Place>(target.storage), kr, b, l);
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

} // namespace clotho::lower
