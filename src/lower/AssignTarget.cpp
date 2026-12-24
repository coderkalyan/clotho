// Binding, reading and writing the target of an assignment (Lowerer::AssignTarget).

#include "lower/Lowerer.h"

namespace clotho::lower {

// Evaluates the index expressions of `target` once and binds the places they name, however many
// reads and writes follow (LRM 11.4.1, 11.4.2, 13.5).
Lowerer::AssignTarget Lowerer::bind_target(const Expression& target, hir::Builder& b) {
    if (is_positional_array_slice(target)) {
        return { &target, AssignTarget::Slice{ &target.as<RangeSelectExpression>() } };
    }
    if (target.kind == ExpressionKind::Concatenation) {
        AssignTarget::Concat concat{ &target.as<ConcatenationExpression>(), {} };
        // The leaf operands in source order; a nested concatenation recurses.
        const auto bind = [&](auto&& self, const ConcatenationExpression& cc) -> void {
            for (const Expression* e : cc.operands()) {
                const Expression& op = unwrap_lvalue_elem(*e);
                if (op.kind == ExpressionKind::Concatenation) {
                    self(self, op.as<ConcatenationExpression>());
                    continue;
                }
                if (is_string_expr(op)) {
                    illegal("a concatenation with a string operand is not legal as an lvalue: \"String "
                            "concatenation is not allowed on the left-hand side of an assignment\" (LRM 11.4.12.2)");
                }
                concat.leaves.emplace(&op, lower_lvalue(op, b, Access::Write));
            }
        };
        bind(bind, *concat.expr);
        return { &target, std::move(concat) };
    }
    if (target.kind == ExpressionKind::ElementSelect &&
        is_string_expr(target.as<ElementSelectExpression>().value())) {
        const auto&     es  = target.as<ElementSelectExpression>();
        const ir::Place str = lower_lvalue(es.value(), b, Access::Write);
        return { &target, AssignTarget::StringChar{ str, lower_index(es.selector(), b) } };
    }
    return { &target, lower_lvalue(target, b, Access::Write) };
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
    // One concatenation level: its operands' values, joined most significant first. A leaf is
    // narrowed to its declared type for the reason LValueReference narrows (narrow_to_declared).
    const auto read = [&](auto&& self, const ConcatenationExpression& cc) -> ir::Index {
        std::vector<ir::Index> parts;
        parts.reserve(cc.operands().size());
        for (const Expression* e : cc.operands()) {
            const Expression& op = unwrap_lvalue_elem(*e);
            parts.push_back(op.kind == ExpressionKind::Concatenation
                              ? self(self, op.as<ConcatenationExpression>())
                              : narrow_to_declared(b.load(concat->leaves.at(&op), l), *op.type, b, l));
        }
        return parts.size() == 1 ? parts.front() : b.concat(parts, l);
    };
    return read(read, *concat->expr);
}

// Assigns `value`, which is of the target's type, except where a force holds (LRM 10.6.2).
void Lowerer::write_target(const AssignTarget& target, ir::Index value, hir::Builder& b, ir::SourceLoc l) {
    using T = hir::Inst::Tag;
    if (const auto* place = std::get_if<ir::Place>(&target.storage)) {
        store_or_gate(
          pca_info_of_lvalue(*target.expr), T::Store, *place, in_lvalue_domain(*place, value, b, l), b, l);
    } else if (const auto* c = std::get_if<AssignTarget::StringChar>(&target.storage)) {
        // An index outside the string, or a zero byte, leaves it unchanged (LRM 6.16.2).
        b.str_putc(c->str, c->index, value, l);
    } else {
        const auto* concat = std::get_if<AssignTarget::Concat>(&target.storage);
        assert(concat != nullptr && "a slice of an array is not written as a value");
        store_concat(*concat->expr, value, T::Store, b, l, nullptr, &concat->leaves);
    }
}

// Assigns the variable `from` of type `type`, as a subroutine's output is (LRM 13.5).
void Lowerer::write_target_from(const AssignTarget&     target,
                                ir::Place               from,
                                const slang::ast::Type& type,
                                hir::Builder&           b,
                                ir::SourceLoc           l) {
    const ir::Ref from_ty = lower_type(type);
    const ir::Ref to_ty   = lower_type(*target.expr->type);
    if (is_handle_ref(from_ty)) {
        emit_container_place_copy(std::get<ir::Place>(target.storage), to_ty, from, from_ty, b, l);
        return;
    }
    if (!is_agg_abi_ref(from_ty)) {
        const ir::Index value = b.load(from, l);
        write_target(target, is_string_ref(to_ty) ? value : coerce(value, type, to_ty, b, l), b, l);
        return;
    }
    if (const auto* slice = std::get_if<AssignTarget::Slice>(&target.storage)) {
        // A position out of range takes no write (LRM 7.4.5).
        emit_indexed_slice_copy(*slice->expr, from, /*into_slice=*/true, hir::Inst::Tag::Store, b, l);
        return;
    }
    const ir::Place to = std::get<ir::Place>(target.storage);
    if (is_handle_ref(to_ty)) {
        // A dynamic array or queue takes the size of the array it is assigned (LRM 7.5.1, 7.10.2).
        emit_fixed_place_into_container(to, to_ty, from, from_ty, b, l);
    } else {
        emit_agg_copy(to, from, from_ty, hir::Inst::Tag::Store, b, l);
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
