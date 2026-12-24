// Binding, reading and writing the target of an assignment (Lowerer::AssignTarget).

#include "lower/Lowerer.h"

namespace clotho::lower {

// The variable, or part of one, that `target` names.
Lowerer::AssignTarget Lowerer::bind_place(const Expression& target, hir::Builder& b) {
    return { &target, lower_lvalue(target, b, Access::Write) };
}

// Evaluates the index expressions of `target` once and binds the places they name, however many
// reads and writes follow (LRM 11.4.1, 11.4.2). Those of a Slice are left to its write.
//
// The operands of a concatenation or of an assignment pattern are all bound before any of them is
// written: in `{i, v[i]} = x` the index is the old `i` (LRM 4.9.3, "The values at the time the
// process resumes are used to determine the target(s)").
Lowerer::AssignTarget Lowerer::bind_target(const Expression& target, hir::Builder& b) {
    if (is_positional_array_slice(target)) {
        return { &target, AssignTarget::Slice{ &target.as<RangeSelectExpression>() } };
    }
    if (target.kind == ExpressionKind::Concatenation) {
        const auto&          ops = target.as<ConcatenationExpression>().operands();
        AssignTarget::Concat concat;
        concat.operands.reserve(ops.size());
        for (const Expression* e : ops) {
            const Expression& op = unwrap_lvalue_elem(*e);
            if (is_string_expr(op)) {
                illegal("a concatenation with a string operand is not legal as an lvalue: \"String "
                        "concatenation is not allowed on the left-hand side of an assignment\" (LRM 11.4.12.2)");
            }
            concat.operands.push_back(bind_target(op, b));
        }
        return { &target, std::move(concat) };
    }
    if (const auto* pattern = as_assignment_pattern(target)) {
        if (target.kind != ExpressionKind::SimpleAssignmentPattern) {
            illegal("a keyed or replicated assignment pattern is not legal as an lvalue: \"the positional "
                    "notation shall be required\" (LRM 10.9)");
        }
        AssignTarget::Concat concat;
        concat.operands.reserve(pattern->elements().size());
        for (const Expression* e : pattern->elements()) {
            const Expression& op  = unwrap_lvalue_elem(*e);
            if (op.type->isFloating()) {
                illegal("a real operand of an assignment pattern is not legal as an lvalue: \"each member "
                        "expression shall have a bit-stream data type\" (LRM 10.9)");
            }
            const ValueCat    cat = value_cat(lower_type(*op.type));
            if (cat == ValueCat::string || cat == ValueCat::handle) {
                // TODO: string / queue / dynamic-array / associative-array element in
                // an assignment-pattern lvalue.
                unsupported("string or queue/dynamic-array/associative-array element in an "
                            "assignment-pattern lvalue is not supported");
            }
            // bind_place refuses a slice whose indices bind_target would leave to its write.
            concat.operands.push_back(is_positional_array_slice(op) ? bind_place(op, b) : bind_target(op, b));
        }
        return { &target, std::move(concat) };
    }
    if (target.kind == ExpressionKind::ElementSelect &&
        is_string_expr(target.as<ElementSelectExpression>().value())) {
        const auto&     es  = target.as<ElementSelectExpression>();
        const ir::Place str = lower_lvalue(es.value(), b, Access::Write);
        return { &target, AssignTarget::StringChar{ str, lower_index(es.selector(), b) } };
    }
    return bind_place(target, b);
}

// The value `target` holds, which is of an integral, real or string type.
ir::Index Lowerer::read_target(const AssignTarget& target, hir::Builder& b, ir::SourceLoc l) {
    if (const auto* place = std::get_if<ir::Place>(&target.storage)) {
        return b.load(*place, l);
    }
    if (const auto* c = std::get_if<AssignTarget::StringChar>(&target.storage)) {
        return b.binary(hir::Inst::Tag::StrGetc, b.load(c->str, l), c->index, l);
    }
    const auto* concat = std::get_if<AssignTarget::Concat>(&target.storage);
    assert(concat != nullptr && "a slice of an array is not read as a value");
    std::vector<ir::Index> parts;
    parts.reserve(concat->operands.size());
    for (const AssignTarget& op : concat->operands) {
        const ir::Index v = read_target(op, b, l);
        // For the reason LValueReference narrows (narrow_to_declared).
        parts.push_back(
          std::holds_alternative<AssignTarget::Concat>(op.storage) ? v : narrow_to_declared(v, *op.expr->type, b, l));
    }
    return parts.size() == 1 ? parts.front() : b.concat(parts, l);
}

// Assigns `value`, which is of the target's type, except where a force holds (LRM 10.6.2).
// `tag` and `nbt` say when, as for store_leaf.
void Lowerer::write_target(const AssignTarget&  target,
                           ir::Index            value,
                           hir::Builder&        b,
                           ir::SourceLoc        l,
                           hir::Inst::Tag       tag,
                           const IntraNbTiming* nbt) {
    if (const auto* place = std::get_if<ir::Place>(&target.storage)) {
        store_or_gate(pca_info_of_lvalue(*target.expr), tag, *place, value, b, l, nbt);
        return;
    }
    if (const auto* c = std::get_if<AssignTarget::StringChar>(&target.storage)) {
        if (tag != hir::Inst::Tag::Store) {
            // TODO: nonblocking assignment to strings (needs a string-aware NBA staging path).
            throw LowerError{ ErrorReason::Unsupported,
                              "nonblocking assignment to a string is not supported",
                              to_source_span(target.expr->sourceRange) };
        }
        // An index outside the string, or a zero byte, leaves it unchanged (LRM 6.16.2).
        b.str_putc(c->str, c->index, value, l);
        return;
    }
    // The last operand takes the least significant bits (LRM 11.4.12).
    const auto* concat = std::get_if<AssignTarget::Concat>(&target.storage);
    assert(concat != nullptr && "a slice of an array is not written as a value");
    const auto& ops    = concat->operands;
    uint32_t    offset = 0;
    for (size_t k = ops.size(); k-- > 0;) {
        const slang::ast::Type& type = *ops[k].expr->type;
        const ir::Index         bits =
          offset == 0 ? value : b.binary(hir::Inst::Tag::Srl, value, int_const(offset, 32, b, l), l);
        write_target(ops[k], b.convert(bits, lower_type(type), type.isSigned(), l), b, l, tag, nbt);
        offset += type.getBitWidth();
    }
}

// Assigns the variable `from` of type `type`, as a subroutine's output is (LRM 13.5). `tag` and
// `nbt` say when, as for store_leaf; a container is assigned at once.
void Lowerer::write_target_from(const AssignTarget&     target,
                                ir::Place               from,
                                const slang::ast::Type& type,
                                hir::Builder&           b,
                                ir::SourceLoc           l,
                                hir::Inst::Tag          tag,
                                const IntraNbTiming*    nbt) {
    const ir::Ref from_ty = lower_type(type);
    const ir::Ref to_ty   = lower_type(*target.expr->type);
    if (is_handle_ref(from_ty)) {
        if (!is_handle_ref(to_ty)) {
            unsupported(std::string(kMixedArrayArgument));
        }
        assert(tag == hir::Inst::Tag::Store);
        emit_container_place_copy(std::get<ir::Place>(target.storage), to_ty, from, from_ty, b, l);
        return;
    }
    if (!is_agg_abi_ref(from_ty)) {
        const ir::Index value = b.load(from, l);
        write_target(target, is_string_ref(to_ty) ? value : coerce(value, type, to_ty, b, l), b, l, tag, nbt);
        return;
    }
    if (const auto* slice = std::get_if<AssignTarget::Slice>(&target.storage)) {
        assert(tag == hir::Inst::Tag::Store);
        // A position out of range takes no write (LRM 7.4.5).
        emit_indexed_slice_copy(*slice->expr, from, /*into_slice=*/true, hir::Inst::Tag::Store, b, l);
        return;
    }
    if (const auto* concat = std::get_if<AssignTarget::Concat>(&target.storage)) {
        write_pattern_from(*concat, from, type, b, l, tag, nbt);
        return;
    }
    const ir::Place to = std::get<ir::Place>(target.storage);
    if (is_handle_ref(to_ty)) {
        assert(tag == hir::Inst::Tag::Store);
        // A dynamic array or queue takes the size of the array it is assigned (LRM 7.5.1, 7.10.2).
        emit_fixed_place_into_container(to, to_ty, from, from_ty, b, l);
    } else {
        emit_agg_copy(to, from, from_ty, tag, b, l, nbt);
    }
}

// Assigns each member or element of the unpacked `from` to the target in its position (LRM
// 10.9.1, 10.9.2).
void Lowerer::write_pattern_from(const AssignTarget::Concat& pattern,
                                 ir::Place                   from,
                                 const slang::ast::Type&     type,
                                 hir::Builder&               b,
                                 ir::SourceLoc               l,
                                 hir::Inst::Tag              tag,
                                 const IntraNbTiming*        nbt) {
    const auto&             ops     = pattern.operands;
    const ir::Ref           from_ty = lower_type(type);
    const slang::ast::Type& ct      = type.getCanonicalType();
    if (const auto* st = ct.as_if<slang::ast::UnpackedStructType>()) {
        if (ops.size() != st->fields.size()) {
            illegal("assignment-pattern lvalue element count does not match the right-hand struct's "
                    "member count: \"Every member shall be covered\" (LRM 10.9.2)");
        }
        for (uint32_t i = 0; i < ops.size(); ++i) {
            write_target_from(ops[i], b.member_select(from, i, from_ty, l), st->fields[i]->getType(), b, l, tag, nbt);
        }
        return;
    }
    const auto& array = ct.as<slang::ast::FixedSizeUnpackedArrayType>();
    if (ops.size() != array.range.width()) {
        illegal("assignment-pattern lvalue element count does not match the right-hand array's size: "
                "\"The expressions shall match element for element\" (LRM 10.9.1)");
    }
    const ir::Type t = std::get<ir::Type>(module_.pool.get(from_ty));
    for (uint32_t i = 0; i < ops.size(); ++i) {
        write_target_from(
          ops[i], b.elem_select(from, elem_coord_const(t, i, b, l), from_ty, l), array.elementType, b, l, tag, nbt);
    }
}

// Assigns the result of a system task: a number or text for an integral target, whose low bits
// it takes, or text for a string or an array of byte.
void Lowerer::write_task_result(const AssignTarget& target, ir::Index value, hir::Builder& b, ir::SourceLoc l) {
    const slang::ast::Type& type = *target.expr->type;
    if (type.isString()) {
        write_target(target, value, b, l);
        return;
    }
    const ir::Ref ty = lower_type(type);
    if (!is_unpacked_array(*target.expr)) {
        write_target(target, b.convert(value, ty, /*sign_extend=*/false, l), b, l);
        return;
    }
    if (const auto* slice = std::get_if<AssignTarget::Slice>(&target.storage)) {
        const ir::Place text = make_canonical_agg_temp(ty, b, l);
        emit_string_array_store(text, ty, value, b, l);
        emit_indexed_slice_copy(*slice->expr, text, /*into_slice=*/true, hir::Inst::Tag::Store, b, l);
        return;
    }
    emit_string_array_store(std::get<ir::Place>(target.storage), ty, value, b, l);
}

// Assigns the result a system task left in `from`, only where its signed `result` is above
// `floor`: a task that read or found nothing assigns nothing.
void Lowerer::write_task_result_if_above(ir::Index           result,
                                         uint32_t            floor,
                                         const AssignTarget& target,
                                         ir::Place           from,
                                         hir::Builder&       b,
                                         ir::SourceLoc       l) {
    const ir::Index above = b.binary(hir::Inst::Tag::SGt, result, int_const(floor, 32, b, l), l);
    b.open_region();
    write_task_result(target, b.load(from, l), b, l);
    const ir::ExtraSlice then_r = b.close_region();
    b.open_region();
    const ir::ExtraSlice else_r = b.close_region();
    b.cond(above, then_r, else_r, l);
}

// Assigns the string `str` to a fixed-size unpacked array of byte by the rules for a literal
// (LRM 5.9, 21.3.3): from the left bound on, with zeros after the text and its excess dropped. A
// loop, because LLVM takes quadratic time over a long run of calls.
void Lowerer::emit_string_array_store(ir::Place lhs, ir::Ref type, ir::Index str, hir::Builder& b, ir::SourceLoc l) {
    using T               = hir::Inst::Tag;
    const ir::Type  t     = std::get<ir::Type>(module_.pool.get(type));
    const ir::Ref   i32   = make_int_type(32, false);
    const TempCell  pos   = make_temp_cell(i32, "text_pos");
    const TempCell  size  = make_temp_cell(i32, "text_size");
    const auto      load  = [&](const TempCell& cell) { return b.load(cell.lv(b, l), l); };
    const ir::Index chars = b.convert(b.unary(T::StrLen, str, l), i32, /*sign_extend=*/true, l);
    b.store(size.lv(b, l), chars, l);
    b.store(pos.lv(b, l), int_const(0, 32, b, l), l);

    b.open_region();
    const ir::Index      more = b.binary(T::SLt, load(pos), int_const(ir::types::array_dim(t), 32, b, l), l);
    const ir::ExtraSlice cond = b.close_region();

    b.open_region();
    const ir::Index left = b.constant(
      module_.pool.put_int(make_int_type(32, false), static_cast<uint64_t>(static_cast<int64_t>(t.left))), l);
    const ir::Index index   = b.binary(t.left <= t.right ? T::Add : T::Sub, left, load(pos), l);
    const ir::Place elem    = b.elem_select(lhs, index, type, l);
    const ir::Index in_text = b.binary(T::SLt, load(pos), load(size), l);
    b.open_region();
    b.store(elem, b.convert(b.binary(T::StrGetc, str, load(pos), l), t.element, false, l), l);
    const ir::ExtraSlice text_r = b.close_region();
    b.open_region();
    b.store(elem, b.constant(module_.pool.put_int(t.element, 0), l), l);
    const ir::ExtraSlice rest_r = b.close_region();
    b.cond(in_text, text_r, rest_r, l);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    b.store(pos.lv(b, l), b.binary(T::Add, load(pos), int_const(1, 32, b, l), l), l);
    const ir::ExtraSlice step = b.close_region();

    b.loop(cond, more, body, step, /*bottom_test=*/false, l);
}

} // namespace clotho::lower
