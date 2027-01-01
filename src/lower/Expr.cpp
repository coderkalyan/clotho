// Expressions, selects, patterns and lvalues.

#include "lower/Lowerer.h"
#include "lower/RandNames.h"

#include <slang/ast/ValuePath.h>

namespace clotho::lower {

// The value of `operand` converted to `to`, as an assignment or a cast converts it (LRM 6.16,
// 6.24.1, 10.7). `sign_extend` tells how a narrower integral value is extended.
ir::Index Lowerer::lower_converted(const Expression&       operand,
                                   const slang::ast::Type& to,
                                   bool                    sign_extend,
                                   hir::Builder&           b,
                                   ir::SourceLoc           l) {
    return convert_lowered(lower_expr(operand, b), operand, to, sign_extend, b, l);
}

// Convert `v`, the value of `operand` already lowered, to `to`. The caller lowers the
// operand once and may test `v` before it converts (lower_cast).
ir::Index Lowerer::convert_lowered(ir::Index               v,
                                   const Expression&       operand,
                                   const slang::ast::Type& to,
                                   bool                    sign_extend,
                                   hir::Builder&           b,
                                   ir::SourceLoc           l) {
    const bool to_str   = to.isString();
    const bool from_str = is_string_expr(operand);
    if (to_str && from_str) {
        return v; // identity
    }
    if (to_str) {
        // A literal folds at compile time (its \0 bytes dropped);
        // anything else is the runtime integral -> string cast
        // (bytes MSB-first, zero bytes removed, LRM 6.16).
        if (operand.kind == ExpressionKind::StringLiteral) {
            return b.constant(string_value_ref(operand.as<StringLiteral>().getValue()), l);
        }
        assert(operand.type->isIntegral() && "a cast from another type regroups_bits");
        return b.unary(hir::Inst::Tag::StrFromPacked, v, l);
    }
    if (from_str) {
        // string -> packed integral: characters pack MSB-first,
        // right-justified to the target width (LRM 6.16).
        assert(to.isIntegral() && "a cast to another type regroups_bits");
        return b.str_to_packed(v, lower_type(to), l);
    }
    return coerce(v, *operand.type, lower_type(to), b, l, sign_extend);
}

// Lower an expression as an rvalue, returning the SSA value index.
ir::Index Lowerer::lower_expr(const Expression& expr, hir::Builder& b) {
    if (constraint_scope_ != nullptr) {
        if (const std::optional<ir::Index> v = constraint_scope_->input(expr, b)) {
            return *v;
        }
    }
    const std::optional<ir::Place> unpacked = range_place(expr, Access::Read, b);
    const ir::Index                v =
      unpacked ? narrow_to_declared(b.load(*unpacked, loc(expr)), *expr.type, b, loc(expr)) : lower_expr_value(expr, b);
    if (constraint_scope_ != nullptr) {
        constraint_scope_->read(expr, v, b);
    }
    if (expr.type == nullptr || !expr.type->isIntegral()) {
        if (park_reads_ != nullptr) {
            record_park_read(expr, v, b);
        }
        return v;
    }
    const ir::ValueType have = b.type_of(v);
    if (have.is_string || have.is_real || have.four_state == expr.type->isFourState()) {
        return v;
    }
    const ir::SourceLoc l = loc(expr);
    const ir::Ref       t = make_int_type(have.width, expr.type->isFourState());

    return expr.type->isFourState() ? b.to_four(v, t, l) : b.to_two(v, t, l);
}

ir::Index Lowerer::lower_expr_value(const Expression& expr, hir::Builder& b) {
    cur_range_            = expr.sourceRange;
    const ir::SourceLoc l = loc(expr);
    // A packed value is one LLVM integer, so no expression may be wider than one holds.
    // Declarations are checked as their types lower; this catches what only an
    // expression makes, a concatenation or replication of values that each fit.
    if (expr.type != nullptr && expr.type->isIntegral()) {
        check_value_width(expr.type->getBitWidth(), expr.type->isFourState(), expr.sourceRange);
    }
    switch (expr.kind) {
        case ExpressionKind::IntegerLiteral:
            return b.constant(lower_int_literal(expr.as<IntegerLiteral>()), l);
        case ExpressionKind::NullLiteral:
            // `null` for a chandle (LRM 6.14) is the empty handle, value 0.
            // slang types the literal as NullType (not chandle), so lower a
            // 64-bit 0 in the chandle representation directly; a surrounding
            // conversion to chandle (also i64) is a width-preserving no-op.
            // (Class / event null handles are separate and not lowered here.)
            return b.constant(module_.pool.put_int(make_int_type(64, false), 0), l);
        case ExpressionKind::UnbasedUnsizedIntegerLiteral:
            // '0/'1/'x/'z (LRM 5.7.1): the single bit fills the whole
            // context-determined width. slang has already propagated the
            // type and getValue() returns the SVInt sized+filled per the
            // table (setAllOnes / createFillX / createFillZ).
            return b.constant(
              svint_to_ref(expr.as<UnbasedUnsizedIntegerLiteral>().getValue(), lower_type(*expr.type)), l);
        case ExpressionKind::RealLiteral:
            // An IEEE-754 double (LRM 5.7.2); a shortreal literal arrives as
            // a cast around this, handled by the Conversion case.
            return b.constant(module_.pool.put_real(lower_type(*expr.type), expr.as<RealLiteral>().getValue()), l);
        case ExpressionKind::TimeLiteral:
            // A realtime value slang has already scaled to the scope's time
            // unit (LRM 5.8); precision rounding applies only in delay
            // contexts, which reject reals for now.
            return b.constant(module_.pool.put_real(lower_type(*expr.type), expr.as<TimeLiteral>().getValue()), l);
        case ExpressionKind::StringLiteral: {
            // In a string-typed context the literal is a string constant with
            // its \0 bytes dropped (LRM 6.16).
            if (is_string_expr(expr)) {
                return b.constant(string_value_ref(expr.as<StringLiteral>().getValue()), l);
            }
            // Otherwise a string literal is a packed array of 8-bit ASCII bytes
            // (LRM 5.9); as an integral rvalue it is that packed value. slang
            // folds it to an SVInt of the literal's 8*N-bit type; the
            // surrounding conversion resizes it to the assignment context.
            const slang::ConstantValue cv = fold_const(expr, Fold::Required);
            if (!cv.isInteger()) {
                // A string literal is a packed array of bytes, and slang folds it to an integer.
                internal_error("internal: a string literal that does not fold to an integer");
            }
            return b.constant(svint_to_ref(cv.integer(), lower_type(*expr.type)), l);
        }
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue: {
            // A hierarchical reference (`top.u1.sig`, LRM 23.6) resolves to the
            // same ValueSymbol a local name would; slang's whole-design
            // elaboration binds it to the target instance's symbol, so once all
            // signals are collected (the two-pass lowering below) it flows
            // through the ordinary signal_of path.
            const ValueSymbol& sym = expr.as<ValueExpressionBase>().symbol;
            if (const ir::Operand* arg = earlier_arg(sym)) {
                if (const auto* value = std::get_if<ir::Index>(arg)) {
                    return *value;
                }
            }
            // An event is a plane-typed handle value (LRM 15.5.5), so it needs
            // no special case here: `e2 = e1` merges by copying the handle,
            // `e == null` is an identity compare, and passing one is a scalar
            // copy. See docs/design/events.md.
            if (sym.kind == SymbolKind::Parameter) {
                const ParameterSymbol& p = sym.as<ParameterSymbol>();
                return b.constant(lower_param_constant(p, p.getType()), l);
            }
            if (sym.kind == SymbolKind::EnumValue) {
                // An enum member (LRM 6.19) is a named compile-time constant of
                // the enum's base type; slang computes its value (auto-increment
                // or explicit). The enum type itself lowers as its base integer
                // (lower_type), so the member is just that base-typed constant.
                const EnumValueSymbol& ev = sym.as<EnumValueSymbol>();
                return b.constant(lower_constant(ev.getValue(), ev.getType()), l);
            }
            if (is_unpacked_array(expr)) {
                // TODO: reading a whole unpacked array as a value (array copy,
                // passing a memory by value). Only element reads are supported.
                unsupported(E(155), "whole unpacked array read is not supported");
            }
            if (is_aggregate(*expr.type)) {
                // A whole unpacked struct has no flat value: reads are only
                // supported where they decompose field-wise (assignment,
                // equality). A general rvalue context ($display, a by-value
                // argument, a concat operand) would need a by-value struct ABI.
                unsupported(E(156), "unpacked struct as a whole-value rvalue is not supported here");
            }
            // The object of an inline block, evaluated where a process waits.
            if (const std::optional<const Expression*> object = block_object(sym)) {
                return *object != nullptr ? lower_expr(**object, b) : implicit_this(b, l).first;
            }
            // `this` in a default argument value is the handle of the object the
            // subroutine is called on (LRM 8.11, 13.5.3), which the caller's frame
            // does not hold. slang binds it to a `this` it declares itself: the
            // subroutine's, or the class's for a default on an `extern` prototype.
            if (default_scope_.this_object && default_scope_.this_object->names_this &&
                slang::ast::ValuePath::isThisHandle(expr)) {
                return default_scope_.this_object->handle;
            }
            return b.load(value_lvalue(sym, b, l), l);
        }
        case ExpressionKind::LValueReference: {
            // slang rewrites a compound assignment's RHS into
            // `BinaryExpression(LValueReference, rhs, op)`; the reference
            // stands for the LHS already bound once by lower_compound_assign
            // (LRM 11.4.1 single-evaluation).
            if (compound_target_ == nullptr) {
                // slang makes an LValueReference only inside a compound assignment's
                // right-hand side, and lower_compound_rhs binds it first.
                internal_error("internal: an LValueReference outside a compound assignment");
            }
            const ir::Index v = read_target(*compound_target_, b, l);
            // A no-op for every lvalue shape except a struct member
            // narrower than its struct's own physical domain (see the
            // MemberAccess case above) — cheap enough to apply generically
            // rather than special-case the one shape that needs it.
            return narrow_to_declared(v, *expr.type, b, l);
        }
        case ExpressionKind::EmptyArgument:
            // slang's placeholder for an output port's value on the right of its
            // connection assignment (lower_port_output); an empty $display
            // argument is consumed by the format lowering and never reaches here.
            if (!port_value_.has_value()) {
                unsupported(E(157), "empty argument outside an output port connection");
            }
            return *port_value_;
        case ExpressionKind::UnaryOp:
            return lower_unary(expr.as<UnaryExpression>(), b);
        case ExpressionKind::BinaryOp:
            return lower_binary(expr.as<BinaryExpression>(), b);
        case ExpressionKind::Inside:
            return lower_inside(expr.as<InsideExpression>(), b);
        case ExpressionKind::TaggedUnion:
            return lower_tagged_union_set(expr.as<slang::ast::TaggedUnionExpression>(), b);
        case ExpressionKind::ConditionalOp: {
            const ConditionalExpression& c = expr.as<ConditionalExpression>();
            // Condition (pattern-aware, incl. `&&&` filters) lowered once up
            // front — LRM 11.4.11 single-evaluation — and shared by both
            // dispatch paths. `x matches pat ? a : b` binds the pattern's
            // variables here, so the arms below see them.
            const ir::Index pred = lower_conditions(c.conditions, b, l);
            // An arm that is not safe to speculate must not run unless chosen
            // (LRM 11.4.11: a definite condition evaluates only its arm; an
            // ambiguous one evaluates both and blends). A speculation-safe arm
            // keeps the branchless select — evaluating the unchosen arm is then
            // unobservable.
            // An input lowers only the arm that is chosen, so an error in the other arm is not an error of the
            // input (LRM 11.4.11). An arm with no read may still hold a constant error, so the speculation
            // check does not decide this.
            if (!is_speculation_safe(c.left()) || !is_speculation_safe(c.right()) ||
                (constraint_scope_ != nullptr && constraint_scope_->in_input())) {
                return lower_lazy_conditional(c, pred, b);
            }
            const ir::Index a  = lower_expr(c.left(), b);
            const ir::Index bb = lower_expr(c.right(), b);
            return select_arms(*c.type, pred, a, bb, b, l);
        }
        case ExpressionKind::Concatenation: {
            std::vector<ir::Index> parts;
            for (const Expression* op : expr.as<ConcatenationExpression>().operands()) {
                parts.push_back(lower_expr(*op, b));
            }
            return b.concat(parts, l);
        }
        case ExpressionKind::Replication: {
            const ReplicationExpression& r = expr.as<ReplicationExpression>();
            // A runtime multiplier is legal when the result is a string (LRM 11.4.12.2:
            // "In the case of string replication, a non-constant multiplier is allowed";
            // 6.16 Table 6-9: "not required to be a constant expression"). A packed
            // result needs a constant multiplier (11.4.12.1) and stays refused below; slang
            // types the expression, so String-ness is its decision, not a syntax pattern.
            // The remaining demands bind at run time: a zero multiplier yields the empty
            // string (6.16), a negative or x/z multiplier is an illegal value and a located
            // fatal (rt_string_repl / rt_string_repl_invalid).
            if (is_string_expr(expr)) {
                const ir::Index text  = lower_expr(r.concat(), b);
                const ir::Index times = as_signed_number(lower_expr(r.count(), b), *r.count().type, b, l);
                return b.binary(hir::Inst::Tag::StrRepl, text, times, l);
            }
            const uint64_t count = const_uint(
              r.count(), "a replication multiplier with a packed result (LRM 11.4.12.1: the "
                         "result's width is the multiplier times the operand's width, so it "
                         "must be known at elaboration; only a string result may carry a "
                         "runtime multiplier)");
            return b.repl(lower_expr(r.concat(), b), static_cast<uint32_t>(count), l);
        }
        case ExpressionKind::ElementSelect: {
            const ElementSelectExpression& es = expr.as<ElementSelectExpression>();
            if (is_string_expr(es.value())) {
                // s[i] reads the byte at i, 0 when out of range — identical to
                // getc (LRM 6.16.3).
                const ir::Index str = b.load(lower_lvalue(es.value(), b, Access::Read), l);
                return b.binary(hir::Inst::Tag::StrGetc, str, lower_string_index(es.selector(), b), l);
            }
            if (auto c = try_lower_constant_select(expr, b, l)) {
                return *c;
            }
            const ir::Place base = select_base_lvalue(es.value(), b, l);
            const ir::Place sel  = is_assoc(es.value()) ? var_assoc_select(es, base, b, l)
                                   : is_unpacked_array(es.value()) || is_dyn_array(es.value()) || is_queue(es.value())
                                     ? var_elem_select(es, base, b, l)
                                     : lower_packed_element_lvalue(es, base, b, l);
            const ir::Index v    = b.load(sel, l);
            // See narrow_to_declared / the MemberAccess case below: a
            // no-op except when `es` selects into a struct field
            // narrower-domain than its struct's own physical storage
            // (e.g. `x.b[3]` where `b` is 2-state inside an otherwise
            // 4-state struct `x`).
            return narrow_to_declared(v, *expr.type, b, l);
        }
        case ExpressionKind::RangeSelect: {
            const RangeSelectExpression& rs = expr.as<RangeSelectExpression>();
            if (auto c = try_lower_constant_select(expr, b, l)) {
                return *c;
            }
            if (is_unpacked_array(expr)) {
                // A fixed unpacked-array slice as a general by-value rvalue
                // (concat operand, $display %p, by-value argument). Supported
                // slice contexts (copy / equality / lvalue target) intercept
                // before this Load path; a raw value read needs a by-value
                // array ABI (same follow-up as a whole-array read).
                unsupported(E(155), "whole unpacked array read is not supported");
            }
            const ir::Place base = select_base_lvalue(rs.value(), b, l);
            const ir::Index v    = b.load(lower_range_select(rs, base, b, l), l);
            // See narrow_to_declared (e.g. `x.b[7:4]`).
            return narrow_to_declared(v, *expr.type, b, l);
        }
        case ExpressionKind::MemberAccess: {
            // The backend's PartSelect/BitSelect type inference
            // (ir/llvm/Inst.cpp compute_type) inherits the BASE signal's
            // domain, since an ordinary vector/array is domain-uniform
            // throughout. A struct is the one aggregate where a field's
            // own declared domain can be narrower than the whole (mixed)
            // struct's forced-4-state storage (LRM 6.11.2) — so a 2-state
            // field (or a further bit/range-select into one, above) read
            // off 4-state storage must be explicitly narrowed back to its
            // declared type here (LRM 6.3.1 conversion), or downstream
            // consumers that trust the declared type (e.g. an arithmetic
            // operand) see a width/domain mismatch. A no-op when the
            // field's own domain already matches the struct's (a packed
            // struct member is always integral, LRM 7.2.1, so
            // narrow_to_declared's string/real skip never triggers here —
            // used anyway for uniformity with its ElementSelect/RangeSelect
            // siblings above).
            if (const auto opt = cover_option_ref(expr)) {
                return lower_cover_option_read(expr.as<MemberAccessExpression>(), *opt, b);
            }
            if (auto c = try_lower_constant_select(expr, b, l)) {
                return *c;
            }
            const MemberAccessExpression& ma = expr.as<MemberAccessExpression>();
            if (const auto* param = ma.member.as_if<slang::ast::ParameterSymbol>()) {
                // A parameterized class's value parameter accessed via an instance
                // (`obj.param`, LRM 8.5): a compile-time constant of the
                // specialization, independent of the object. slang cannot fold
                // `obj.param` (obj is a runtime handle), so fold it here. The handle is
                // still evaluated for its side effects (LRM 11.3.5).
                (void)lower_expr(ma.value(), b);
                return b.constant(lower_param_constant(*param, *ma.type), l);
            }
            const ir::Index v = b.load(lower_member_lvalue(ma, b, l, Access::Read), l);
            return narrow_to_declared(v, *ma.type, b, l);
        }
        case ExpressionKind::ArbitrarySymbol: {
            // An interface instance named where a virtual interface is expected
            // (`vif = bus;`, `vif = bus.mp;`, `new(bus)`, LRM 25.9). slang types
            // it as a virtual interface with isRealIface set and hands over the
            // real InstanceSymbol; the value is that instance's identity.
            const Symbol& sym = *expr.as<ArbitrarySymbolExpression>().symbol;
            if (!expr.type->getCanonicalType().isVirtualInterface() ||
                sym.kind != SymbolKind::Instance) {
                unsupported(E(158), "unsupported symbol reference in an expression");
            }
            return b.iface_ref(iface_scope_of(sym.as<InstanceSymbol>()), l);
        }
        case ExpressionKind::Conversion: {
            const ConversionExpression& cv = expr.as<ConversionExpression>();
            if (cv.isConstCast && sva_sampled_ && in_assertion(b) && reads_current_value()) {
                // A const cast has its argument's CURRENT value, also where a past one
                // is taken (LRM 16.5.1), so a sampled value function inside it starts
                // from the current tick.
                const SampledScope                   current(*this, false);
                const Restore<std::vector<PastStep>> steps(sva_past_steps_, {});
                const Restore<const slang::ast::CallExpression*> function(sva_history_->sampled_call, nullptr);
                return lower_expr(expr, b);
            }
            if (regroups_bits(cv)) {
                return lower_regrouped(cv, b, l);
            }
            // A Propagated conversion is slang's record of LRM 11.8.2 step 3
            // pushing an operator's result type down onto a context-determined
            // operand, so it extends under the propagated type; every other
            // kind (Implicit assignment, Explicit cast, BitstreamCast) is
            // assignment-shaped and extends under the operand's own sign.
            const bool propagated = cv.conversionKind == ConversionKind::Propagated;
            // `$` acts as `size() - 1` written in its place (LRM 7.10.4): -1 on an empty queue
            // stays -1 at any width.
            const bool sign = propagated && !cv.operand().type->isUnbounded() ? expr.type->isSigned()
                                                                              : is_signed_index(*cv.operand().type);
            return lower_converted(cv.operand(), *expr.type, sign, b, l);
        }
        case ExpressionKind::Call:
            return ir::place_as_value(lower_call_result(expr.as<CallExpression>(), b));
        case ExpressionKind::NewClass:
            return lower_new_class(expr.as<slang::ast::NewClassExpression>(), b);
        case ExpressionKind::NewCovergroup:
            return lower_new_covergroup(expr.as<slang::ast::NewCovergroupExpression>(), b);
        case ExpressionKind::CopyClass:
            return lower_copy_class(expr.as<slang::ast::CopyClassExpression>(), b);
        case ExpressionKind::Assignment: {
            // Assignment used as an rvalue (`y = (x += 1)`, `y = (x = 5)`). Its
            // value has the type of the left-hand side (LRM 11.3.6).
            const AssignmentExpression& a = expr.as<AssignmentExpression>();
            return narrow_to_declared(ir::place_as_value(lower_assign(a, b)), *a.left().type, b, l);
        }
        case ExpressionKind::SimpleAssignmentPattern:
        case ExpressionKind::StructuredAssignmentPattern:
        case ExpressionKind::ReplicatedAssignmentPattern:
            return lower_packed_pattern(expr, b);
        case ExpressionKind::UnboundedLiteral: {
            // `$` in a queue's index or range bounds is its last index, size() - 1, known
            // only at run time (LRM 7.10.1). A fixed array's `$` is its declared bound, which
            // slang folds. The caller sets queue_dollar_ to the queue being selected from.
            if (!queue_dollar_.has_value()) {
                unsupported(E(159), "'$' is not supported in this context");
            }
            const ir::Ref   i32  = make_int_type(32, false);
            const QueueDollarCtx& queue = *queue_dollar_;
            const ir::Index size = queue.count                 ? b.convert(*queue.count, i32, false, l)
                                   : queue.in_range != nullptr ? container_size_of(*queue.in_range, queue.src, b, l)
                                                               : b.container_size(queue.src, l);
            return b.binary(hir::Inst::Tag::Sub, size, b.constant(module_.pool.put_int(i32, 1), l), l);
        }
        case ExpressionKind::MinTypMax:
            // LRM 11.11: slang picked the member `-T min|typ|max` names (typ by
            // default); the others are not evaluated.
            return lower_expr(expr.as<slang::ast::MinTypMaxExpression>().selected(), b);
        default:
            unsupported(E(160), "unsupported expression kind=" + std::string(slang::ast::toString(expr.kind)));
    }
}

ir::Index Lowerer::lower_unary(const UnaryExpression& u, hir::Builder& b) {
    const ir::SourceLoc l = loc(u);
    using U               = slang::ast::UnaryOperator;
    using T               = hir::Inst::Tag;
    // Increment/decrement (LRM 11.4.2): `i = i +/- 1`, LHS evaluated once.
    // Handled before lowering the operand as an rvalue so the lvalue's
    // selectors are not evaluated twice. Pre returns the new value, post the
    // old; slang has already resolved the operand's width/type.
    if (u.op == U::Preincrement || u.op == U::Postincrement || u.op == U::Predecrement ||
        u.op == U::Postdecrement) {
        const bool      inc = u.op == U::Preincrement || u.op == U::Postincrement;
        const bool      pre = u.op == U::Preincrement || u.op == U::Predecrement;
        const slang::ast::Type& type   = *u.operand().type;
        const ir::Ref           ty     = lower_type(type);
        const bool              real   = type.isFloating();
        const AssignTarget      target = bind_target(u.operand(), b);
        const ir::Index         cur    = narrow_to_declared(read_target(target, b, l), type, b, l);
        // ++ / -- on a real add / subtract 1.0 (LRM 11.4.2).
        const ir::Index one = b.constant(real ? module_.pool.put_real(ty, 1.0) : module_.pool.put_int(ty, 1), l);
        const ir::Index nv  = b.binary(real ? (inc ? T::FAdd : T::FSub) : (inc ? T::Add : T::Sub), cur, one, l);
        // A force drops the update and not the expression's value (LRM 10.6.2): the read
        // already saw the forced value, so post yields it and pre yields it plus one.
        write_target(target, nv, b, l);
        return pre ? nv : cur;
    }
    const ir::Index op = lower_expr(u.operand(), b);
    if (u.operand().type->isFloating()) {
        switch (u.op) {
            case U::Plus:
                return op;
            case U::Minus:
                return b.unary(T::FNeg, op, l);
            case U::LogicalNot:
                // !r is r == 0.0: a definite 1-bit result (LRM 11.4.7 with
                // real operands has no ambiguity — reals carry no x/z).
                return b.binary(T::FEq, op, real_zero(u.operand(), b, l), l);
            default:
                // Bitwise / reduction operators are illegal on reals (LRM
                // Table 11-1); slang rejects them upstream, so none arrives.
                internal_error("internal: a bitwise or reduction operator on a real operand");
        }
    }
    switch (u.op) {
        case U::BitwiseNot:
            return b.unary(T::Bnot, op, l);
        case U::LogicalNot:
            if (is_string_expr(u.operand())) {
                // Illegal: LRM Table 11-1 restricts logical operators to
                // integral/real/shortreal, and Table 6-9 defines no logical
                // operators on strings (docs/lrm/17.md).
                // TODO: fix upstream in slang — Type::isBooleanConvertible
                // whitelists StringType, so UnaryLogicalNot binds with no
                // diagnostic and reaches us.
                // Table 11-1: "! Unary logical negation operator: Integral, real, shortreal".
                illegal(E(161), "logical negation of a string is not legal (LRM Table 11-1)");
            }
            return b.unary(T::Lnot, op, l);
        case U::BitwiseAnd:
            return b.unary(T::RedAnd, op, l);
        case U::BitwiseOr:
            return b.unary(T::RedOr, op, l);
        case U::BitwiseXor:
            return b.unary(T::RedXor, op, l);
        case U::BitwiseNand:
            return b.unary(T::Bnot, b.unary(T::RedAnd, op, l), l);
        case U::BitwiseNor:
            return b.unary(T::Bnot, b.unary(T::RedOr, op, l), l);
        case U::BitwiseXnor:
            return b.unary(T::Bnot, b.unary(T::RedXor, op, l), l);
        case U::Plus:
            // LRM 11.4.3 (inferred ruling, docs/lrm/986.md): unary +
            // yields all x when any operand bit is x or z, as 0 + op does.
            if (!b.type_of(op).four_state) {
                return op;
            }
            return b.binary(T::Add, b.constant(module_.pool.put_int(lower_type(*u.type), 0), l), op, l);
        case U::Minus: {
            const ir::Index zero = b.constant(module_.pool.put_int(lower_type(*u.type), 0), l);
            return b.binary(T::Sub, zero, op, l);
        }
        default:
            // ++ / -- returned above, and every other UnaryOperator has an arm.
            internal_error("internal: unhandled unary operator");
    }
}

// Short-circuit `&&` / `||` / `->` (LRM 11.3.5, 11.4.7 — the LRM's own
// short-circuit list is exactly these three plus `?:`; `<->` is
// deliberately absent, see lower_binary). The left operand is always
// evaluated; the right operand is evaluated only in the Select's
// then-branch, taken when the left has not already fixed the result. A
// definite left operand short-circuits (`&&` on a false left -> 0, `||`
// on a true left -> 1, `->` on a false left -> 1 — LRM 11.4.7: `a -> b` is
// `!a || b`, so a false `a` makes it true without needing `b`); an x/z
// left is ambiguous, so the right operand is still evaluated and the full
// 3-valued Land/Lor/Limplies computes the merged result.
ir::Index Lowerer::lower_short_circuit(const BinaryExpression& bin, hir::Builder& b) {
    using T                 = hir::Inst::Tag;
    using B                 = slang::ast::BinaryOperator;
    const ir::SourceLoc l   = loc(bin);
    // A real operand reduces to a 2-state truth bit (FNe) below.
    const ir::Ref bit = make_int_type(1, false);

    // A real operand reduces to its own definite truth bit (!= 0.0, reals
    // carry no x/z) before the integer machinery below (LRM 11.4.7).
    ir::Index lhs = lower_expr(bin.left(), b);
    if (bin.left().type->isFloating()) {
        lhs = b.binary(T::FNe, lhs, real_zero(bin.left(), b, l), l);
    }

    // Predicate is a definite 2-state bit: 1 iff the right operand must still
    // be evaluated. `&&` and `->` both skip when the left is logically false
    // (all bits a definite 0) -- `->`'s skip condition is "!left is definite
    // true", which is the same "left is exactly 0" test `&&` already uses.
    // `||` skips when the left is logically true (its reduction is a definite
    // 1). Case-equality (===) yields a definite bit even for an x/z left, so
    // the backend can branch on it directly.
    const ir::Ref lhs_ty        = bin.left().type->isFloating() ? bit : lower_type(*bin.left().type);
    const bool    skip_on_false = bin.op == B::LogicalAnd || bin.op == B::LogicalImplication;
    ir::Index     pred;
    if (skip_on_false) {
        const ir::Index zero = b.constant(module_.pool.put_int(lhs_ty, 0), l);
        pred                 = b.unary(T::Lnot, b.binary(T::CaseEq, lhs, zero, l), l);
    } else {
        const ir::Index ror = b.unary(T::RedOr, lhs, l);
        const ir::Index one = b.constant(module_.pool.put_int(make_int_type(1, b.type_of(ror).four_state), 1), l);
        pred                = b.unary(T::Lnot, b.binary(T::CaseEq, ror, one, l), l);
    }

    // Skipped-branch dominant value and the not-skipped combine op differ per
    // operator: `&&` -> 0 / Land, `||` -> 1 / Lor, `->` -> 1 / Limplies (a
    // false left forces true without needing the right operand at all).
    uint32_t dom_val;
    T        combine_tag;
    switch (bin.op) {
        case B::LogicalAnd:
            dom_val     = 0;
            combine_tag = T::Land;
            break;
        case B::LogicalOr:
            dom_val     = 1;
            combine_tag = T::Lor;
            break;
        case B::LogicalImplication:
            dom_val     = 1;
            combine_tag = T::Limplies;
            break;
        default:
            internal_error("internal: not a short-circuit operator"); // unreachable: see call site.
    }

    b.open_region();
    ir::Index rhs = lower_expr(bin.right(), b);
    if (bin.right().type->isFloating()) {
        rhs = b.binary(T::FNe, rhs, real_zero(bin.right(), b, l), l);
    }
    const ir::Index      combined    = b.binary(combine_tag, lhs, rhs, l);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    // The skipped branch's value has the domain of the combined one.
    const ir::Ref        dom_ty      = make_int_type(1, b.type_of(combined).four_state);
    const ir::Index      dom         = b.constant(module_.pool.put_int(dom_ty, dom_val), l);
    const ir::ExtraSlice else_region = b.close_region();

    return b.select_lazy(pred, then_region, combined, else_region, dom, l);
}

// Lazy `?:` for an observable arm (LRM 11.4.11): a definite-true condition
// evaluates only the first expression, definite-false only the second, and
// an ambiguous (x/z) condition evaluates BOTH and blends them bit by bit
// (Table 11-20 — exactly what an eager Select with an unknown condition
// computes). Built as two nested SelectLazy: the outer branches on
// definite-true, its else branches on definite-false, and the innermost
// else region re-lowers both arms eagerly. Case-equality on the 1-bit
// predicate yields the definite branch bits.
// `pred` is the already-lowered 1-bit condition (computed once by the caller,
// pattern-aware) — LRM 11.4.11 requires the condition to be evaluated once.
ir::Index Lowerer::lower_lazy_conditional(const ConditionalExpression& c, ir::Index pred, hir::Builder& b) {
    using T                 = hir::Inst::Tag;
    const ir::SourceLoc l   = loc(c);
    // The condition's own domain: a 2-state one compares against 2-state constants.
    const ir::Ref bit = make_int_type(1, b.type_of(pred).four_state);

    const ir::Index one     = b.constant(module_.pool.put_int(bit, 1), l);
    const ir::Index zero    = b.constant(module_.pool.put_int(bit, 0), l);
    const ir::Index is_true = b.binary(T::CaseEq, pred, one, l);

    b.open_region();
    const ir::Index      tv       = lower_expr(c.left(), b);
    const ir::ExtraSlice t_region = b.close_region();

    b.open_region();
    const ir::Index is_false = b.binary(T::CaseEq, pred, zero, l);

    b.open_region();
    const ir::Index      fv       = lower_expr(c.right(), b);
    const ir::ExtraSlice f_region = b.close_region();

    b.open_region();
    const ir::Index      xa       = lower_expr(c.left(), b);
    const ir::Index      xb       = lower_expr(c.right(), b);
    const ir::Index      blend    = select_arms(*c.type, pred, xa, xb, b, l);
    const ir::ExtraSlice x_region = b.close_region();

    const ir::Index      inner       = b.select_lazy(is_false, f_region, fv, x_region, blend, l);
    const ir::ExtraSlice else_region = b.close_region();

    return b.select_lazy(is_true, t_region, tv, else_region, inner, l);
}

// The backend's select merges the arms of an ambiguous condition by the value's
// representation, and a handle looks like an integer there. A handle has no bits
// to combine: equal arms give that handle, and others the Table 7-1 value, null
// (LRM 11.4.11).
ir::Index Lowerer::select_arms(const slang::ast::Type& type,
                               ir::Index               pred,
                               ir::Index               a,
                               ir::Index               bb,
                               hir::Builder&           b,
                               ir::SourceLoc           l) {
    using T = hir::Inst::Tag;
    if (!type.isHandleType() || !b.type_of(pred).four_state) {
        return b.select(pred, a, bb, l);
    }
    const ir::Ref   handle   = make_int_type(b.type_of(a).width, b.type_of(a).four_state);
    const ir::Index null     = b.constant(module_.pool.put_int(handle, 0), l);
    const ir::Index is_true  = b.binary(T::CaseEq, pred, bit_like(pred, 1, b, l), l);
    const ir::Index is_false = b.binary(T::CaseEq, pred, bit_like(pred, 0, b, l), l);
    // Unless the condition is true, `bb` is the answer both when it is false and
    // when the two handles are equal.
    const ir::Index keep = b.binary(T::Lor, is_false, b.binary(T::CaseEq, a, bb, l), l);
    return b.select(is_true, a, b.select(keep, bb, null, l), l);
}

// A 0.0 constant of the operand's float type, for predicates.
ir::Index Lowerer::real_zero(const Expression& operand, hir::Builder& b, ir::SourceLoc l) {
    return b.constant(module_.pool.put_real(lower_type(*operand.type), 0.0), l);
}

// Binary operator with real operands. slang has inserted all LRM 11.3.1 /
// 11.8.2 conversions, so both operands share one float type here (except a
// logical operand, which converts to its own truth value first).
ir::Index Lowerer::lower_real_binary(const BinaryExpression& bin, ir::Index lhs, ir::Index rhs, hir::Builder& b) {
    const ir::SourceLoc l = loc(bin);
    using B               = slang::ast::BinaryOperator;
    using T               = hir::Inst::Tag;
    switch (bin.op) {
        case B::Add:
            return b.binary(T::FAdd, lhs, rhs, l);
        case B::Subtract:
            return b.binary(T::FSub, lhs, rhs, l);
        case B::Multiply:
            return b.binary(T::FMul, lhs, rhs, l);
        case B::Divide:
            return b.binary(T::FDiv, lhs, rhs, l);
        case B::Power:
            return b.binary(T::FPow, lhs, rhs, l);
        case B::Equality:
            return b.binary(T::FEq, lhs, rhs, l);
        case B::Inequality:
            return b.binary(T::FNe, lhs, rhs, l);
        case B::GreaterThan:
            return b.binary(T::FGt, lhs, rhs, l);
        case B::GreaterThanEqual:
            return b.binary(T::FGe, lhs, rhs, l);
        case B::LessThan:
            return b.binary(T::FLt, lhs, rhs, l);
        case B::LessThanEqual:
            return b.binary(T::FLe, lhs, rhs, l);
        case B::LogicalAnd:
        case B::LogicalOr: {
            // Each real operand reduces to its own truth value (!= 0.0,
            // definite); an integral operand keeps its planes and the
            // backend's Land/Lor X rules apply to it alone.
            const ir::Index lp =
              bin.left().type->isFloating() ? b.binary(T::FNe, lhs, real_zero(bin.left(), b, l), l) : lhs;
            const ir::Index rp =
              bin.right().type->isFloating() ? b.binary(T::FNe, rhs, real_zero(bin.right(), b, l), l) : rhs;
            return b.binary(bin.op == B::LogicalAnd ? T::Land : T::Lor, lp, rp, l);
        }
        case B::LogicalEquivalence: {
            // Real operand reduction mirrors LogicalAnd/LogicalOr above.
            // <-> does not short-circuit (LRM 11.3.5), so lhs/rhs here are
            // already the eagerly lowered operands lower_binary passed in.
            const ir::Index lp =
              bin.left().type->isFloating() ? b.binary(T::FNe, lhs, real_zero(bin.left(), b, l), l) : lhs;
            const ir::Index rp =
              bin.right().type->isFloating() ? b.binary(T::FNe, rhs, real_zero(bin.right(), b, l), l) : rhs;
            return b.binary(T::Lequiv, lp, rp, l);
        }
        case B::CaseEquality:
        case B::CaseInequality:
            // Table 11-1: "=== !== Binary case equality operators: Any except real and
            // shortreal". slang accepts them on reals with a warning.
            illegal(E(162), "case equality on a real operand is not legal (LRM Table 11-1)");
        default:
            // %, bitwise, shifts and ==? are illegal on reals (LRM Table 11-1), and slang
            // rejects them upstream, so none arrives.
            internal_error("internal: a binary operator on real operands that slang rejects");
    }
}

namespace {

const Expression* unwrap_implicit_int_to_float(const Expression& e) {
    if (e.kind == ExpressionKind::Conversion && e.type->isFloating()) {
        const auto& cv = e.as<ConversionExpression>();
        if (cv.isImplicit() && cv.operand().type->isIntegral() && cv.operand().type->isFourState()) {
            return &cv.operand();
        }
    }
    return nullptr;
}

} // namespace

// Compare a floating value with a 4-state integral operand (LRM 11.4.4, 11.4.5,
// inferred ruling in docs/LRM_NOTES.md note 98). Relational operators return
// 1'bx if any integral bit is x or z; == and != return 1'bx only if some
// assignment of the unknown bits equals the floating value (so 1.5 == 4'b000x
// is 0 and 1.0 == 4'b000x is x).
ir::Index Lowerer::lower_real_int_cmp(hir::Inst::Tag tag,
                                      ir::Index      fv,
                                      ir::Ref        fty,
                                      ir::Index      iv,
                                      bool           int_signed,
                                      hir::Builder&  b,
                                      ir::SourceLoc  l) {
    using T                 = hir::Inst::Tag;
    const ir::ValueType ity = b.type_of(iv);
    if (!ity.four_state) {
        return b.binary(tag, fv, b.float_cvt(int_signed ? T::SItoF : T::UItoF, iv, fty, l), l);
    }
    const ir::Ref   log1  = make_int_type(1, true);
    const ir::Index x_bit = b.constant(svint_to_ref(slang::SVInt::createFillX(1, false), log1), l);
    const ir::Index unk   = b.unary(T::IsUnknown, iv, l);
    const ir::Index iv_f  = b.float_cvt(int_signed ? T::SItoF : T::UItoF, iv, fty, l);
    const ir::Index cmp   = b.convert(b.binary(tag, fv, iv_f, l), log1, false, l);
    if (tag != T::FEq && tag != T::FNe) {
        return b.select(unk, x_bit, cmp, l);
    }
    const ir::Ref   i_2s     = make_int_type(ity.width, false);
    const ir::Ref   i_4s     = make_int_type(ity.width, true);
    const ir::Index f_int    = b.float_cvt(T::FtoITrunc, fv, i_2s, l);
    const ir::Index exact    = b.binary(T::FEq, b.float_cvt(int_signed ? T::SItoF : T::UItoF, f_int, fty, l), fv, l);
    const ir::Index matches  = b.binary(T::WildEq, b.convert(f_int, i_4s, false, l), iv, l);
    const ir::Index def_bit  = b.constant(module_.pool.put_int(log1, tag == T::FNe ? 1 : 0), l);
    return b.select(unk, b.select(exact, b.select(matches, x_bit, def_bit, l), def_bit, l), cmp, l);
}

ir::Index Lowerer::lower_binary(const BinaryExpression& bin, hir::Builder& b) {
    using B = slang::ast::BinaryOperator;
    using T = hir::Inst::Tag;

    // Short-circuit logical operators: the right operand must not be
    // evaluated when the left already decides the result, so its side
    // effects (a function call) do not occur (LRM 11.3.5, 11.4.7). `<->`
    // is deliberately excluded -- LRM 11.3.5 lists only &&, ||, ->, and
    // ?: as short-circuiting; <-> "shall be evaluated exactly once" per
    // operand, so it falls through to the eager path below like any other
    // binary op (see the LogicalEquivalence case further down).
    if (bin.op == B::LogicalAnd || bin.op == B::LogicalOr || bin.op == B::LogicalImplication) {
        return lower_short_circuit(bin, b);
    }

    // Unpacked aggregate equality (LRM 7.2, 11.2.2, 11.4.5, Table 11-1): a
    // whole struct / fixed unpacked array / queue / dynamic array / associative
    // array value cannot be loaded, so every equality-family operator reduces to
    // one AggEq node, `==` or `===` by its mode, which the backend expands by
    // recursion over the type. slang wraps
    // each operand in a bitstream Conversion, so the aggregate type is on the
    // unwrapped operand.
    if (bin.op == B::Equality || bin.op == B::Inequality || bin.op == B::CaseEquality ||
        bin.op == B::CaseInequality) {
        const Expression&  ule     = unwrap_conversion(bin.left());
        const bool         is_case = bin.op == B::CaseEquality || bin.op == B::CaseInequality;
        const ir::AggEqMode mode   = is_case ? ir::AggEqMode::Case : ir::AggEqMode::Logical;
        const bool          agg_operand =
          is_assoc(ule) || is_unpacked_struct(*ule.type) ||
          ule.type->getCanonicalType().as_if<slang::ast::FixedSizeUnpackedArrayType>() != nullptr ||
          is_queue(ule) || is_dyn_array(ule);
        if (agg_operand) {
            const ir::SourceLoc l = loc(bin);
            ir::Index           acc;
            if (is_assoc(ule)) {
                const Expression& re  = unwrap_conversion(bin.right());
                const ir::Ref     sty = lower_type(*ule.type);
                guard_agg_eq_members(sty, mode);
                acc = b.agg_eq(lower_lvalue(ule, b, Access::Read), lower_lvalue(re, b, Access::Read), sty, mode, l);
            } else {
                acc = lower_struct_eq(ule, unwrap_conversion(bin.right()), mode, b, l);
            }
            return (bin.op == B::Equality || bin.op == B::CaseEquality) ? acc : b.unary(hir::Inst::Tag::Lnot, acc, l);
        }
    }

    if (bin.left().kind == ExpressionKind::TypeReference || bin.right().kind == ExpressionKind::TypeReference) {
        // type(a) == type(b) (LRM 6.23): a type reference is a compile-time
        // marker, not a value -- slang restricts this expression kind to
        // exactly this position (an equality/case-equality comparison with
        // another type reference) and to a case-statement selector/item
        // (handled separately in lower_case), so both operands are
        // guaranteed TypeReference here; mirrors slang's own constant fold
        // in BinaryExpression::evalImpl.
        if (bin.left().kind != ExpressionKind::TypeReference || bin.right().kind != ExpressionKind::TypeReference ||
            (bin.op != B::Equality && bin.op != B::Inequality && bin.op != B::CaseEquality &&
             bin.op != B::CaseInequality)) {
            // slang binds a type reference only as an operand of an equality
            // comparison with another type reference.
            internal_error("internal: a type() operand outside an equality comparison with another type()");
        }
        const bool matches = bin.left().as<TypeReferenceExpression>().targetType.isMatching(
          bin.right().as<TypeReferenceExpression>().targetType);
        const bool result = (bin.op == B::Equality || bin.op == B::CaseEquality) ? matches : !matches;
        return b.constant(module_.pool.put_int(make_int_type(1, false), result ? 1 : 0), loc(bin));
    }

    if (bin.left().type->isFloating() || bin.right().type->isFloating()) {
        std::optional<hir::Inst::Tag> cmp;
        hir::Inst::Tag                flipped{};
        switch (bin.op) {
            case B::Equality:
                cmp = flipped = T::FEq;
                break;
            case B::Inequality:
                cmp = flipped = T::FNe;
                break;
            case B::LessThan:
                cmp     = T::FLt;
                flipped = T::FGt;
                break;
            case B::LessThanEqual:
                cmp     = T::FLe;
                flipped = T::FGe;
                break;
            case B::GreaterThan:
                cmp     = T::FGt;
                flipped = T::FLt;
                break;
            case B::GreaterThanEqual:
                cmp     = T::FGe;
                flipped = T::FLe;
                break;
            default:
                break;
        }
        if (cmp) {
            const Expression* li = unwrap_implicit_int_to_float(bin.left());
            const Expression* ri = unwrap_implicit_int_to_float(bin.right());
            if (li && !ri) {
                const ir::Index iv = lower_expr(*li, b);
                return lower_real_int_cmp(flipped,
                                          lower_expr(bin.right(), b),
                                          lower_type(*bin.right().type),
                                          iv,
                                          li->type->isSigned(),
                                          b,
                                          loc(bin));
            }
            if (ri && !li) {
                const ir::Index fv = lower_expr(bin.left(), b);
                return lower_real_int_cmp(
                  *cmp, fv, lower_type(*bin.left().type), lower_expr(*ri, b), ri->type->isSigned(), b, loc(bin));
            }
        }
    }

    const ir::SourceLoc l   = loc(bin);
    const ir::Index     lhs = lower_expr(bin.left(), b);
    const ir::Index     rhs = lower_expr(bin.right(), b);

    if (is_string_expr(bin.left()) || is_string_expr(bin.right())) {
        // slang's implicit conversions make both operands string here. Only
        // comparisons apply to strings; ===/!== degenerate to ==/!= since a
        // string carries no X/Z (LRM 6.16.9).
        switch (bin.op) {
            case B::Equality:
            case B::CaseEquality:
                return b.binary(T::Eq, lhs, rhs, l);
            case B::Inequality:
            case B::CaseInequality:
                return b.binary(T::Ne, lhs, rhs, l);
            case B::LessThan:
                return b.binary(T::ULt, lhs, rhs, l);
            case B::LessThanEqual:
                return b.binary(T::ULe, lhs, rhs, l);
            case B::GreaterThan:
                return b.binary(T::UGt, lhs, rhs, l);
            case B::GreaterThanEqual:
                return b.binary(T::UGe, lhs, rhs, l);
            case B::Add:
                // slang accepts `s1 + s2` as a non-standard string concatenation. Table
                // 11-1: "+ - * / ** Binary arithmetic operators: Integral, real, shortreal";
                // Table 6-9 lists no arithmetic operator for strings.
                illegal(E(163), "the + operator is not legal on string operands (LRM Table 11-1, 6.16)");
            default:
                // Only comparison, concatenation and replication apply to a
                // string (LRM 6.16); slang rejects the rest upstream.
                internal_error("internal: a binary operator on string operands that slang rejects");
        }
    }
    if (bin.left().type->isFloating() || bin.right().type->isFloating()) {
        return lower_real_binary(bin, lhs, rhs, b);
    }

    // The operands of an ordered compare, a division, a remainder and a shift share
    // one type (LRM 11.8.1; slang converts them), and its signedness picks the
    // opcode. The exponent of `**` is self-determined and has its own.
    const bool left_signed = bin.left().type->isSigned();
    if (constraint_scope_ != nullptr && (bin.op == B::Divide || bin.op == B::Mod)) {
        constraint_scope_->divisor(bin.right(), rhs, b);
    }
    switch (bin.op) {
        case B::Add:
            return b.binary(T::Add, lhs, rhs, l);
        case B::Subtract:
            return b.binary(T::Sub, lhs, rhs, l);
        case B::Multiply:
            return b.binary(T::Mul, lhs, rhs, l);
        case B::Divide:
            return b.binary(left_signed ? T::SDiv : T::UDiv, lhs, rhs, l);
        case B::Mod:
            return b.binary(left_signed ? T::SMod : T::UMod, lhs, rhs, l);
        case B::Power:
            return b.pow(lhs, rhs, left_signed, bin.right().type->isSigned(), l);
        case B::BinaryAnd:
            return b.binary(T::Band, lhs, rhs, l);
        case B::BinaryOr:
            return b.binary(T::Bor, lhs, rhs, l);
        case B::BinaryXor:
            return b.binary(T::Bxor, lhs, rhs, l);
        case B::BinaryXnor:
            return b.binary(T::Bxnor, lhs, rhs, l);
        case B::Equality:
            return b.binary(T::Eq, lhs, rhs, l);
        case B::Inequality:
            return b.binary(T::Ne, lhs, rhs, l);
        case B::CaseEquality:
            return b.binary(T::CaseEq, lhs, rhs, l);
        case B::CaseInequality:
            // !== is the strict inequality: logical negation of the always-known
            // === result.
            return b.unary(T::Lnot, b.binary(T::CaseEq, lhs, rhs, l), l);
        case B::WildcardEquality:
            return b.binary(T::WildEq, lhs, rhs, l);
        case B::WildcardInequality:
            // !=? is the logical negation of ==? (X-propagating, so Lnot keeps
            // x as x).
            return b.unary(T::Lnot, b.binary(T::WildEq, lhs, rhs, l), l);
        case B::LogicalEquivalence:
            // <-> does not short-circuit (LRM 11.3.5); both integral
            // operands are already the eagerly lowered lhs/rhs.
            return b.binary(T::Lequiv, lhs, rhs, l);
        case B::GreaterThanEqual:
            return b.binary(left_signed ? T::SGe : T::UGe, lhs, rhs, l);
        case B::GreaterThan:
            return b.binary(left_signed ? T::SGt : T::UGt, lhs, rhs, l);
        case B::LessThanEqual:
            return b.binary(left_signed ? T::SLe : T::ULe, lhs, rhs, l);
        case B::LessThan:
            return b.binary(left_signed ? T::SLt : T::ULt, lhs, rhs, l);
        case B::LogicalShiftLeft:
        case B::ArithmeticShiftLeft:
            return b.binary(T::Sll, lhs, rhs, l);
        case B::LogicalShiftRight:
            return b.binary(T::Srl, lhs, rhs, l);
        case B::ArithmeticShiftRight:
            // `>>>` replicates the sign bit only of a signed operand (LRM 11.4.10).
            return b.binary(left_signed ? T::Sra : T::Srl, lhs, rhs, l);
        default:
            // The three short-circuit operators returned at the top of this
            // function, and the other 25 BinaryOperator enumerators each have an
            // arm above, so this is an invariant rather than a gap.
            internal_error("internal: unhandled binary operator");
    }
}

// One comparison of the `inside` left operand against a singular member value
// (LRM 11.4.13): "the inside operator uses the equality (==) operator on
// nonintegral expressions ... Integral expressions use the wildcard equality
// (==?) operator so that an x or z bit in a VALUE IN THE SET is treated as a
// do-not-care". WildEq's wildcards are its right operand's, which is exactly
// that asymmetry; a real has no x/z, so it compares with plain FEq, and so does
// a string (content equality, LRM 6.16.9), which carries none either.
ir::Index Lowerer::inside_leaf_eq(ir::Index               sel,
                                  ir::Index               val,
                                  const slang::ast::Type& vt,
                                  ir::Ref                 ty,
                                  bool                    real,
                                  hir::Builder&           b,
                                  ir::SourceLoc           l) {
    if (vt.isString()) {
        return b.binary(hir::Inst::Tag::Eq, sel, val, l);
    }
    if (real) {
        return b.binary(hir::Inst::Tag::FEq, sel, coerce(val, vt, ty, b, l), l);
    }
    return b.binary(hir::Inst::Tag::WildEq, sel, b.convert(val, ty, false, l), l);
}

// A FIXED-SIZE unpacked-array member of an `inside` set, as an OR over its
// elements. 11.4.13 traverses "by descending into the array until reaching a
// singular value", so an element that is itself an array dimension recurses.
// The element count is static here and the elements are ordinary addressable
// storage, so this unrolls rather than looping.
ir::Index Lowerer::inside_fixed_array_pred(ir::Place               base,
                                           const slang::ast::Type& arr,
                                           ir::Index               sel,
                                           ir::Ref                 ty,
                                           bool                    real,
                                           hir::Builder&           b,
                                           ir::SourceLoc           l) {
    using T                      = hir::Inst::Tag;
    const ir::Ref           aty  = lower_type(arr);
    const ir::Type          at   = std::get<ir::Type>(module_.pool.get(aty));
    const slang::ast::Type& et   = *arr.getArrayElementType();
    const bool              nest = et.getCanonicalType().isUnpackedArray();
    const uint32_t          n    = (at.left >= at.right ? at.left - at.right : at.right - at.left) + 1;
    const ir::Ref           i32  = make_int_type(32, false);
    ir::Index               acc{};
    for (uint32_t k = 0; k < n; ++k) {
        // Element k in DECLARED index coordinates, as every other fixed-array
        // element walk builds them (write_pattern_from).
        const int32_t coord =
          at.left <= at.right ? static_cast<int32_t>(at.left + k) : static_cast<int32_t>(at.left - k);
        const ir::Index idx =
          b.constant(module_.pool.put_int(i32, static_cast<uint64_t>(static_cast<int64_t>(coord))), l);
        const ir::Place elv = b.elem_select(base, idx, aty, l);
        const ir::Index one = nest ? inside_fixed_array_pred(elv, et, sel, ty, real, b, l)
                                   : inside_leaf_eq(sel, b.load(elv, l), et, ty, real, b, l);
        acc                 = k == 0 ? one : b.binary(T::Lor, acc, one, l);
    }
    return acc;
}

// A QUEUE or DYNAMIC-ARRAY member of an `inside` set: the same OR, but its
// element count is a runtime value, so it walks (`q.size()` snapshotted like a
// foreach bound) and folds into a cell. LRM 11.4.13's own example is a queue
// member: `ex inside {1, 2, array}` with `int array[$] = '{3,4,5}`.
ir::Index Lowerer::inside_container_pred(const Expression& m,
                                         ir::Index         sel,
                                         ir::Ref           ty,
                                         bool              real,
                                         hir::Builder&     b,
                                         ir::SourceLoc     l) {
    using T                    = hir::Inst::Tag;
    const slang::ast::Type& et = *m.type->getArrayElementType();
    if (et.getCanonicalType().isUnpackedArray() || is_agg_abi_type(et.getCanonicalType())) {
        // TODO: descend into a non-singular element of a variable-size member
        // (11.4.13 traverses until it reaches a singular value). The fixed-size
        // member above recurses; doing it here needs the walk nested inside
        // itself, one loop per dimension.
        unsupported(E(164),
                    "inside operator with a queue or dynamic-array member whose elements are "
                    "not singular is not supported");
    }
    const ir::Ref   aty      = lower_type(*m.type);
    const ir::Place arr      = lower_lvalue(m, b, Access::Read);
    const ir::Ref   i32      = make_int_type(32, false);
    const ir::Ref   log1     = make_int_type(1, true);
    const TempCell  hit      = make_temp_cell(log1, "inside_hit");
    const TempCell  idx      = make_temp_cell(i32, "inside_idx");
    const TempCell  bound    = make_temp_cell(i32, "inside_n");
    const ir::Index size     = b.container_size(arr, l);
    const ir::Place hit_lv   = hit.lv(b, l);
    const ir::Index hit_init = b.constant(module_.pool.put_int(log1, 0), l);
    b.assign(hit_lv, hit_init, l);
    const ir::Place bound_lv  = bound.lv(b, l);
    const ir::Index bound_val = b.convert(size, i32, true, l);
    b.assign(bound_lv, bound_val, l);
    const ir::Place idx_lv   = idx.lv(b, l);
    const ir::Index idx_init = b.constant(module_.pool.put_int(i32, 0), l);
    b.assign(idx_lv, idx_init, l);

    b.open_region();
    const ir::Index      cur  = b.load(idx.lv(b, l), l);
    const ir::Index      lim  = b.load(bound.lv(b, l), l);
    const ir::Index      pred = b.binary(T::SLt, cur, lim, l);
    const ir::ExtraSlice cond = b.close_region();

    // No early exit on a match: the comparisons are side-effect-free, and
    // 11.4.13 makes the set's order of evaluation nondeterministic anyway, so
    // the full OR reduction is the cheaper shape (no branch per element) and
    // gives the same answer, x propagation included.
    b.open_region();
    const ir::Index elem     = b.load(b.elem_select(arr, b.load(idx.lv(b, l), l), aty, l), l);
    const ir::Place hit_slot = hit.lv(b, l);
    const ir::Index seen     = b.load(hit.lv(b, l), l);
    const ir::Index match    = inside_leaf_eq(sel, elem, et, ty, real, b, l);
    const ir::Index hit_any  = b.binary(T::Lor, seen, match, l);
    b.assign(hit_slot, hit_any, l);
    const ir::ExtraSlice body = b.close_region();

    b.open_region();
    const ir::Place idx_slot = idx.lv(b, l);
    const ir::Index sc       = b.load(idx.lv(b, l), l);
    const ir::Index one      = b.constant(module_.pool.put_int(i32, 1), l);
    const ir::Index next     = b.binary(T::Add, sc, one, l);
    b.assign(idx_slot, next, l);
    const ir::ExtraSlice step = b.close_region();

    b.loop(cond, pred, body, step, /*bottom_test=*/false, l);
    return b.load(hit.lv(b, l), l);
}

// An ASSOCIATIVE-ARRAY member of an `inside` set: the same OR over its elements,
// walked by key. LRM 11.4.13 traverses an unpacked array member "by descending
// into the array until reaching a singular value", and the traversal of an
// associative array is the first / next key walk of 7.9.4-7.9.5 -- not the index
// loop the ordered containers share -- so this is the shape `foreach` over one
// uses (lower_foreach_assoc_dim). Like its siblings it takes no early exit: the
// comparisons are side-effect-free and the order of evaluation is
// nondeterministic (11.4.13), so the full OR reduction gives the same answer,
// x propagation included.
ir::Index Lowerer::inside_assoc_pred(const Expression& m,
                                     ir::Index         sel,
                                     ir::Ref           ty,
                                     bool              real,
                                     hir::Builder&     b,
                                     ir::SourceLoc     l) {
    using T                    = hir::Inst::Tag;
    const slang::ast::Type& et = *m.type->getArrayElementType();
    if (et.getCanonicalType().isUnpackedArray() || is_agg_abi_type(et.getCanonicalType())) {
        // TODO: descend into a non-singular element, as for a queue or dynamic
        // array member (inside_container_pred).
        unsupported(E(165),
                    "inside operator with an associative-array member whose elements are "
                    "not singular is not supported");
    }
    const ir::Ref   aty  = lower_type(*m.type);
    const ir::Ref   log1 = make_int_type(1, true);
    const ir::Place arr  = lower_lvalue(m, b, Access::Read);
    const TempCell  hit  = make_temp_cell(log1, "inside_hit");
    hit.set(b.constant(module_.pool.put_int(log1, 0), l), b, l);
    emit_entry_loop(arr, aty, b, l, [&](ir::Place entry) {
        const ir::Index seen  = hit.get(b, l);
        const ir::Index match = inside_leaf_eq(sel, b.load(entry, l), et, ty, real, b, l);
        hit.set(b.binary(T::Lor, seen, match, l), b, l);
    });
    return hit.get(b, l);
}

// The lowest or highest value of the comparison type `ty` as a constant. LRM
// 11.4.13: a `$` bound "shall represent the lowest or highest value for the type
// of the expression on the left-hand side". That expression has been converted
// to the common type every compare here runs in (bindMembershipExpressions
// propagates it), so the extreme is that type's own, and comparing with it holds
// for every definite selector -- which is how slang folds a `$` side as well.
ir::Index Lowerer::type_extreme(ir::Ref ty, bool is_signed, bool high, hir::Builder& b, ir::SourceLoc l) {
    const uint32_t width = module_.pool.layout(ty).width;
    slang::SVInt   v(width, 0, false);
    if (high) {
        v.setAllOnes();
        if (is_signed) {
            v = v.lshr(1);
        }
    } else if (is_signed) {
        v = slang::SVInt(width, 1, false).shl(width - 1);
    }

    return b.constant(svint_to_ref(v, ty), l);
}

// Both operands, and so their product, have at most the 53 bits of the significand of a real.
bool Lowerer::divides_in_integers(const slang::ast::Type& a, const slang::ast::Type& b) {
    return std::max(a.getBitWidth(), b.getBitWidth()) <= 53;
}

// The low and high operands of one `inside` range over an integral selector, at
// the common type `ty` (see InsideBounds).
//
// [A +/- B] is [A - type(A)'(B) : A + type(A)'(B)] and [A +%- B] is
// [A - type(A)'(A*B/100.0) : A + type(A)'(A*B/100.0)] (LRM 11.4.13); "the bounds
// are always considered as [low_bound:high_bound], swapping the two resulting
// values as necessary", and "for real to integral conversions of the tolerance,
// truncation occurs instead of rounding". B is self-determined, so its own type decides how it
// becomes the tolerance. A*B is the product of its operand types (an integer one
// when both are integral, at the wider of the two) and only then a real, which
// is the order the expression is written in.
ir::Index Lowerer::inside_integral_tol(const ValueRangeExpression& vr, ir::Index a_int, hir::Builder& b) {
    using T                      = hir::Inst::Tag;
    const ir::SourceLoc l        = loc(vr);
    const auto&         at       = *vr.leftType;
    const ir::Ref       a_ty     = lower_type(at);
    const bool          a_signed = at.isSigned();
    const Expression&   bx       = vr.right();
    const ir::Index     bv       = lower_expr(bx, b);
    if (vr.rangeKind == ValueRangeKind::AbsoluteTolerance) {
        return bx.type->isFloating() ? b.float_cvt(T::FtoITrunc, bv, a_ty, loc(bx))
                                     : b.convert(bv, a_ty, bx.type->isSigned(), loc(bx));
    }
    const ir::Ref real_ty = module_.pool.real_type;
    ir::Index     scaled;
    if (bx.type->isFloating()) {
        // LRM Table 11-1: A*B uses B's floating type (shortreal stays shortreal)
        // before dividing by 100.0 in real.
        const ir::Ref   mul_ty = lower_type(*bx.type);
        const ir::Index ar     = b.float_cvt(a_signed ? T::SItoF : T::UItoF, a_int, mul_ty, l);
        scaled                 = b.float_cvt(T::FResize, b.binary(T::FMul, ar, bv, l), real_ty, l);
    } else {
        // LRM 11.8.1, 11.8.2: A*B uses the common sign of A and B when widening both.
        const bool      c_signed = a_signed && bx.type->isSigned();
        const uint32_t  w        = std::max(at.getBitWidth(), bx.type->getBitWidth());
        const ir::Ref   common   = make_int_type(w, at.isFourState() || bx.type->isFourState());
        const ir::Index prod =
          b.binary(T::Mul, b.convert(a_int, common, c_signed, l), b.convert(bv, common, c_signed, loc(bx)), l);
        // A product of up to 53 bits is exact as a real, and its quotient by 100.0 is a whole
        // number or at least 1/100 from one, further than a real below 2^47 is rounded. So its
        // truncation is the integer division, which also a constraint over a random A can do.
        if (divides_in_integers(at, *bx.type)) {
            // At least 8 bits, so that 100 is a number of the type.
            const uint32_t  dw  = std::max(w, 8U);
            const ir::Ref   two = make_int_type(dw, false);
            ir::Index       p   = b.convert(prod, make_int_type(dw, b.type_of(prod).four_state), c_signed, l);
            if (b.type_of(p).four_state) {
                p = b.to_two(p, two, l); // an x or z bit is 0 in a real (LRM 6.12.2)
            }
            const ir::Index hundred = b.constant(module_.pool.put_int(two, 100), l);
            return b.convert(b.binary(c_signed ? T::SDiv : T::UDiv, p, hundred, l), a_ty, c_signed, l);
        }
        scaled = b.float_cvt(c_signed ? T::SItoF : T::UItoF, prod, real_ty, l);
    }
    const ir::Index hundred = b.constant(module_.pool.put_real(real_ty, 100.0), l);
    return b.float_cvt(T::FtoITrunc, b.binary(T::FDiv, scaled, hundred, l), a_ty, l);
}

Lowerer::InsideBounds Lowerer::inside_range_bounds(const ValueRangeExpression& vr,
                                                   const Expression&           a,
                                                   ir::Ref                     ty,
                                                   bool                        is_signed,
                                                   hir::Builder&               b) {
    using T               = hir::Inst::Tag;
    const ir::SourceLoc l = loc(vr);
    if (vr.rangeKind == ValueRangeKind::Simple) {
        const auto bound = [&](const Expression& e, bool high) {
            return is_unbounded_bound(e) ? type_extreme(ty, is_signed, high, b, loc(e))
                                         : b.convert(lower_expr(e, b), ty, is_signed, loc(e));
        };
        const ir::Index lo = bound(a, false);
        const ir::Index hi = bound(vr.right(), true);

        return { lo, hi };
    }

    const auto&        at     = *vr.leftType;
    const ir::Index    a_int  = b.convert(lower_expr(a, b), lower_type(at), at.isSigned(), loc(a));
    const InsideBounds bounds = tolerance_bounds(vr, a_int, b);

    return { b.convert(bounds.lo, ty, is_signed, l), b.convert(bounds.hi, ty, is_signed, l) };
}

// The bounds of a tolerance range over an integral A, in the type of A (LRM 11.4.13: "the
// resulting type of the range is always the same type as A"): the difference and the sum wrap
// there, and are swapped as that type orders them.
Lowerer::InsideBounds Lowerer::tolerance_bounds(const ValueRangeExpression& vr, ir::Index a_int, hir::Builder& b) {
    using T                = hir::Inst::Tag;
    const ir::SourceLoc l  = loc(vr);
    const ir::Index     tol  = inside_integral_tol(vr, a_int, b);
    const ir::Index     lo0  = b.binary(T::Sub, a_int, tol, l);
    const ir::Index     hi0  = b.binary(T::Add, a_int, tol, l);
    const ir::Index     swap = b.binary(vr.leftType->isSigned() ? T::SLt : T::ULt, hi0, lo0, l);

    return { b.select(swap, hi0, lo0, l), b.select(swap, lo0, hi0, l) };
}

// One `inside` range over a REAL selector: `sel >= lo && sel <= hi`, inclusive
// at both ends; an inverted range is empty and matches nothing, which falls out
// of the conjunction (LRM 11.4.13). A `$` side bounds nothing: Table 11-1 defines
// the relationals on reals, and slang folds the side as always true. A tolerance
// range's bounds are A -/+ the tolerance in either order, the "swapping" of
// 11.4.13 being the choice of which one the selector is compared against first;
// done as two conjunctions so a real needs no select.
ir::Index Lowerer::inside_real_range_pred(const ValueRangeExpression& vr, ir::Index sel, ir::Ref rty, hir::Builder& b) {
    using T               = hir::Inst::Tag;
    const ir::SourceLoc l = loc(vr);
    const Expression&   a = vr.left();
    if (vr.rangeKind == ValueRangeKind::Simple) {
        std::optional<ir::Index> above;
        std::optional<ir::Index> below;
        if (!is_unbounded_bound(a)) {
            above = b.binary(T::FGe, sel, coerce(lower_expr(a, b), *a.type, rty, b, loc(a)), l);
        }
        if (!is_unbounded_bound(vr.right())) {
            below = b.binary(T::FLe, sel, coerce(lower_expr(vr.right(), b), *vr.right().type, rty, b, loc(vr.right())), l);
        }
        if (above && below) {
            return b.binary(T::Land, *above, *below, l);
        }
        if (!above && !below) {
            // slang rejects a range with `$` at both ends (ValueRangeUnbounded).
            internal_error("internal: an inside range with no bound");
        }
        return above ? *above : *below;
    }

    const Expression& bx   = vr.right();
    const auto&       at   = *vr.leftType;
    const ir::Index   base = coerce(lower_expr(a, b), *a.type, rty, b, loc(a));
    if (at.isIntegral()) {
        // The bounds are of A's type also where the value is real (LRM 11.4.13).
        const ir::Index    a_int  = b.float_cvt(T::FtoITrunc, base, lower_type(at), loc(a));
        const InsideBounds bounds = tolerance_bounds(vr, a_int, b);
        const T            to     = at.isSigned() ? T::SItoF : T::UItoF;
        const ir::Index    ge     = b.binary(T::FGe, sel, b.float_cvt(to, bounds.lo, rty, l), l);

        return b.binary(T::Land, ge, b.binary(T::FLe, sel, b.float_cvt(to, bounds.hi, rty, l), l), l);
    }
    const ir::Index bv  = coerce(lower_expr(bx, b), *bx.type, rty, b, loc(bx));
    ir::Index       tol = bv;
    if (vr.rangeKind == ValueRangeKind::RelativeTolerance) {
        const ir::Index hundred = b.constant(module_.pool.put_real(rty, 100.0), l);
        tol                     = b.binary(T::FDiv, b.binary(T::FMul, base, bv, l), hundred, l);
    }
    const ir::Index lo0 = b.binary(T::FSub, base, tol, l);
    const ir::Index hi0 = b.binary(T::FAdd, base, tol, l);
    const ir::Index fwd = b.binary(T::Land, b.binary(T::FGe, sel, lo0, l), b.binary(T::FLe, sel, hi0, l), l);
    const ir::Index rev = b.binary(T::Land, b.binary(T::FGe, sel, hi0, l), b.binary(T::FLe, sel, lo0, l), l);

    return b.binary(T::Lor, fwd, rev, l);
}

// The `inside` set-membership operator (LRM 11.4.13): `sel inside { m0, m1, … }`
// is 1'b1 if any member matches, 1'bx if some comparison is x with no definite
// match, else 1'b0 — exactly a logical-OR reduction of the per-member
// predicates. slang has already widened the left operand and every member (and
// range bound) to a common comparison type (bindMembershipExpressions ->
// contextDetermined), so the compares are width-matched.
//
// Integral members and ranges ride one InsideSet instruction. A member that
// needs its own control flow -- an unpacked array, whose elements are
// traversed -- and every member of a REAL set, whose compares are the float
// ops rather than InsideSet's integral ones, build their own predicate and
// fold in with Lor. That reorders those members ahead of the instruction's,
// which 11.4.13 allows outright ("the order of evaluation of the expressions
// and ranges is nondeterministic").
ir::Index Lowerer::lower_inside(const InsideExpression& e, hir::Builder& b) {
    using T               = hir::Inst::Tag;
    const ir::SourceLoc l = loc(e);
    // An unpacked-array member: traversed down to its singular elements
    // (11.4.13). `ty` and `real` only matter to a non-string element.
    const auto array_member = [&](const Expression& m, ir::Index sel, ir::Ref ty, bool real) {
        if (is_assoc(m)) {
            return inside_assoc_pred(m, sel, ty, real, b, l);
        }

        return is_unpacked_array(m)
                 ? inside_fixed_array_pred(lower_lvalue(m, b, Access::Read), *m.type, sel, ty, real, b, l)
                 : inside_container_pred(m, sel, ty, real, b, l);
    };
    if (is_string_expr(e.left())) {
        // A string set (LRM 11.4.13; uvm_reg_field::needs_update is
        // `get_access() inside {"RO","RC","RS"}`): per-member equality and, for
        // a range, the two lexicographic relationals, folded with Lor. The
        // backend's Eq / Ge / Le over string operands are already the content
        // compares `==` and `<=` lower to (LRM 6.16.9), so no new instruction.
        const ir::Index sel = lower_expr(e.left(), b);
        ir::Index       acc{};
        bool            have = false;
        const auto      fold = [&](ir::Index p) {
            acc  = have ? b.binary(T::Lor, acc, p, l) : p;
            have = true;
        };
        for (const Expression* m : e.rangeList()) {
            if (m->kind == ExpressionKind::ValueRange) {
                const auto& vr = m->as<ValueRangeExpression>();
                if (vr.rangeKind != ValueRangeKind::Simple) {
                    // slang binds a tolerance range only over numeric bounds, which
                    // 11.4.13 defines the arithmetic of, so no string reaches one.
                    internal_error("internal: a tolerance range over strings");
                }
                // A `$` side bounds nothing, as for a number (inside_real_range_pred).
                std::optional<ir::Index> above;
                std::optional<ir::Index> below;
                if (!is_unbounded_bound(vr.left())) {
                    above = b.binary(T::UGe, sel, lower_expr(vr.left(), b), l);
                }
                if (!is_unbounded_bound(vr.right())) {
                    below = b.binary(T::ULe, sel, lower_expr(vr.right(), b), l);
                }
                if (!above && !below) {
                    internal_error("internal: an inside range with no bound");
                }
                fold(above && below ? b.binary(T::Land, *above, *below, l) : (above ? *above : *below));
                continue;
            }
            if (m->type->getCanonicalType().isUnpackedArray()) {
                fold(array_member(*m, sel, ir::Ref::Invalid, false));
                continue;
            }
            fold(b.binary(T::Eq, sel, lower_expr(*m, b), l));
        }
        if (!have) {
            internal_error("internal: an inside set with no members");
        }
        return acc;
    }
    // A real set compares at `real`: a shortreal widens exactly (LRM 6.12.2),
    // and 11.4.13's relational range test is defined for reals (Table 11-1).
    const bool      real = e.left().type->isFloating();
    const ir::Ref   ty   = real ? module_.pool.real_type : lower_type(*e.left().type);
    const ir::Index sel =
      real ? coerce(lower_expr(e.left(), b), *e.left().type, ty, b, l) : lower_expr(e.left(), b);

    std::vector<ir::Index> values;
    std::vector<ir::Index> ranges;
    ir::Index              acc{};
    bool                   have_acc = false;
    const auto             fold     = [&](ir::Index p) {
        acc      = have_acc ? b.binary(T::Lor, acc, p, l) : p;
        have_acc = true;
    };

    for (const Expression* m : e.rangeList()) {
        if (m->kind == ExpressionKind::ValueRange) {
            const auto& vr = m->as<ValueRangeExpression>();
            if (real) {
                fold(inside_real_range_pred(vr, sel, ty, b));
                continue;
            }
            const InsideBounds bounds = inside_range_bounds(vr, vr.left(), ty, e.left().type->isSigned(), b);
            ranges.push_back(bounds.lo);
            ranges.push_back(bounds.hi);
            continue;
        }
        if (m->type->getCanonicalType().isUnpackedArray()) {
            fold(array_member(*m, sel, ty, real));
            continue;
        }
        if (real) {
            fold(inside_leaf_eq(sel, lower_expr(*m, b), *m->type, ty, real, b, l));
            continue;
        }
        values.push_back(b.convert(lower_expr(*m, b), ty, e.left().type->isSigned(), loc(*m)));
    }
    if (!values.empty() || !ranges.empty()) {
        fold(b.inside_set(sel, values, ranges, e.left().type->isSigned(), l));
    }
    if (!have_acc) {
        // A range_list has at least one value_range (A.8.3), and every shape of
        // one either lands in the instruction or folds its own predicate.
        internal_error("internal: an inside set with no members");
    }
    return acc;
}

ir::Operand Lowerer::lower_call_result(const CallExpression& call, hir::Builder& b) {
    if (call.isSystemCall()) {
        return lower_sysfunc(call, b);
    }
    const std::optional<ir::Operand> v = lower_user_call(call, b);
    if (!v) {
        // LRM 13.4.1: "Function calls may be used as expressions unless of type
        // void, which are statements"; LRM 13.5: "Tasks and void functions are
        // called as statements within procedural blocks".
        illegal(E(166),
                "void function call used as an expression: only a nonvoid function call "
                "is an operand (LRM 13.4.1, 13.5)");
    }
    return *v;
}

ir::Place Lowerer::lower_call_place(const CallExpression& call, hir::Builder& b) {
    return std::get<ir::Place>(lower_call_result(call, b));
}

ir::Operand Lowerer::read(ir::Place place, ir::Ref type, hir::Builder& b, ir::SourceLoc l) {
    if (ir::types::is_by_address(module_.pool, type)) {
        return place;
    }
    return b.load(place, l);
}

// Build the lvalue for a part-select over an already-lowered base lvalue: a
// constant `[msb:lsb]` slice, or a runtime-base indexed slice `[off +: w]` /
// `[off -: w]` (width constant, base a runtime value). Shared by the rvalue and
// lvalue paths so a read and a write of the same shape lower identically.
ir::Place Lowerer::lower_range_select(const RangeSelectExpression& rs,
                                      ir::Place                    base,
                                      hir::Builder&                b,
                                      ir::SourceLoc                l) {
    if (is_queue(rs.value())) {
        // A queue slice `q[a:b]` (LRM 7.10.4) yields a new queue: materialize
        // the source range into a fresh temp handle (usable in any rvalue
        // position — assignment RHS, method receiver, argument).
        return materialize_queue_rvalue(rs, b).value;
    }
    if (is_dyn_array(rs.value())) {
        // A dynamic-array slice (LRM 7.4.5/7.5.1 -- `da[a:b]`, `da[i +: n]`,
        // `da[i -: n]`) types as a FixedSizeUnpackedArrayType, never a queue
        // (slang forces QueueType only when the base being sliced already is
        // one); `$` and a runtime BASE in the `a:b` form are queue-only (slang
        // requires both bounds literal-constant there), but the indexed forms'
        // base index may be runtime, matching a fixed array. Its storage is
        // handle-indirect (rt_dynarr{data,len}, heap, relocatable) rather than
        // flat/address-indexed, so even the constant-bounds form has no
        // storage-anchored sub-array to point at -- it can never become an
        // ArrSlice, and is materialized position-wise like the fixed array's
        // runtime-indexed form (emit_indexed_slice_copy handles both shapes).
        return materialize_indexed_slice(rs, b, l);
    }
    if (is_unpacked_array(rs.value())) {
        // Fixed-size unpacked array slice (LRM 7.4.5 `busB = busA[7:6]`, "a
        // slice name of an unpacked array is an unpacked array"). Element
        // storage is address-indexed, so this is an ArrSlice lvalue (a
        // position-0-anchored sub-array), not a packed part-select. The
        // per-element copy / eq / store paths consume it; a whole-slice
        // by-value read is still guarded upstream.
        if (rs.getSelectionKind() != RangeSelectionKind::Simple) {
            // An indexed part-select slice has no storage-anchored sub-array to
            // point at (its first element's position is a runtime value), so it
            // never becomes an ArrSlice: the supported contexts expand it
            // position-wise instead (materialize_indexed_slice for a read,
            // emit_indexed_slice_copy for a write). Reaching here means some
            // other consumer asked for it as a plain lvalue.
            unsupported(E(167),
                        "indexed part-select slice of an unpacked array is only supported as a "
                        "whole-slice copy source or target, an equality operand, a "
                        "subroutine argument, or a %p argument");
        }
        if (is_aggregate(*rs.value().type)) {
            // TODO: slice of an array whose element is an unpacked struct /
            // heap handle: the backend takes no slice inside recursive
            // aggregate storage.
            unsupported(E(168), "slice of an unpacked array with aggregate elements is not supported");
        }
        const std::optional<int32_t> lo = try_const_int(rs.left(), Fold::Required);
        if (!lo) {
            // slang requires constant bounds in a range select of a fixed array and
            // evaluates them; failing to fold them again is a bug.
            internal_error("internal: an unpacked-array slice bound that does not fold to a constant");
        }
        const slang::ConstantRange base_range =
          rs.value().type->getCanonicalType().as<slang::ast::FixedSizeUnpackedArrayType>().range;
        // Storage position of the slice's first element (its left bound) in
        // the base array: coordinate `left` maps to position 0 at the base's
        // own left bound (the backend's element normalization), for either
        // endianness.
        const uint32_t first_pos = base_range.left <= base_range.right
                                     ? static_cast<uint32_t>(*lo - base_range.left)
                                     : static_cast<uint32_t>(base_range.left - *lo);
        return b.arr_slice(base, lower_type(*rs.type), first_pos, l);
    }
    // A range select on a multi-dim packed array picks whole W-wide elements
    // (LRM 7.4.6): both bounds and the width scale by the element width W.
    // W is 1 for an ordinary vector, leaving the bit-select math unchanged.
    const auto*                pa    = rs.value().type->getCanonicalType().as_if<slang::ast::PackedArrayType>();
    const uint32_t             w     = pa != nullptr ? static_cast<uint32_t>(pa->elementType.getBitWidth()) : 1;
    const slang::ConstantRange range = packed_range_of(rs.value());
    if (rs.getSelectionKind() == RangeSelectionKind::Simple) {
        const std::optional<int32_t> left  = try_const_int(rs.left(), Fold::Required);
        const std::optional<int32_t> right = try_const_int(rs.right(), Fold::Required);
        if (!left || !right) {
            // slang requires constant part-select bounds and evaluates them.
            internal_error("internal: a part-select bound that does not fold to a constant");
        }
        // translateIndex puts the left bound at the higher LSB offset for
        // either endianness (slang has already checked the select's
        // direction matches the declared range). Scaled by W: the top
        // element's high bit is `tl*W + W-1`, the bottom element's low bit
        // is `tr*W`.
        const auto msb = static_cast<uint32_t>(range.translateIndex(*left)) * w + (w - 1);
        const auto lsb = static_cast<uint32_t>(range.translateIndex(*right)) * w;
        return b.part_select(base, msb, lsb, l);
    }
    // Indexed part-select: the element count is a constant (LRM 11.5.1) and
    // the base is a runtime value in declared-range coordinates. The IR
    // carries the low-bit LSB offset: the translated base element offset
    // (minus count-1 when the selection extends away from the LSB end — `-:`
    // on a little-endian range, `+:` on a big-endian one) scaled by W. An
    // out-of-range or X/Z base is bounds-checked in the backend per LRM
    // 11.5.1 (out-of-range read -> X, write -> no-op; a fully-out-of-range
    // W-wide window fills X / no-ops as a whole).
    const auto      count = static_cast<uint32_t>(
      const_uint(rs.right(), "an indexed part-select width (LRM 11.5.1)"));
    const bool      down  = rs.getSelectionKind() == RangeSelectionKind::IndexedDown;
    const int32_t   bias  = down == range.isDescending() ? static_cast<int32_t>(count) - 1 : 0;
    // LRM 11.5.1: an indexed part-select whose base is constant too is a constant
    // part-select. Inside the vector it lowers as one, so the driver analysis can
    // pin the bits it drives; a window that reaches outside keeps the bounds-
    // checked dynamic form.
    if (const std::optional<int32_t> c = try_const_int(rs.left())) {
        const int64_t lsb = (int64_t{ range.translateIndex(*c) } - bias) * w;
        const int64_t msb = lsb + int64_t{ count } * w - 1;
        if (lsb >= 0 && msb < static_cast<int64_t>(rs.value().type->getBitWidth())) {
            return b.part_select(base, static_cast<uint32_t>(msb), static_cast<uint32_t>(lsb), l);
        }
    }
    const ir::Index off = lower_packed_offset(rs.left(), range, bias, b, l, w);
    return b.dyn_part_select(base, off, count * w, l);
}

// Whether an expression is an indexed part-select slice `a[i +: n]` / `a[i -: n]`
// of a fixed unpacked array (LRM 7.4.5): the element count is constant but the
// base coordinate is a runtime value, so — unlike a constant-bounds slice — the
// selected elements have no compile-time storage positions.
bool Lowerer::is_indexed_array_slice(const Expression& e) {
    return e.kind == ExpressionKind::RangeSelect && is_unpacked_array(e) &&
           e.as<RangeSelectExpression>().getSelectionKind() != RangeSelectionKind::Simple;
}

// Whether a range-select's BASE is a dynamic array (LRM 7.4.5/7.5.1): unlike a
// fixed unpacked array, a dynamic array's storage is handle-indirect
// (rt_dynarr{data,len}, heap, relocatable), so even its CONSTANT-bounds
// (`Simple`) form has no storage-anchored sub-array to point at -- every
// selection kind expands position-wise (emit_indexed_slice_copy), never
// becomes an ArrSlice.
bool Lowerer::is_dynarr_slice(const Expression& e) {
    return e.kind == ExpressionKind::RangeSelect && is_dyn_array(e.as<RangeSelectExpression>().value());
}

// Whether a range-select has no anchored sub-array lvalue and must instead be
// read/written position-wise: an indexed part-select of a fixed array (runtime
// base), or ANY slice of a dynamic array (constant-bounds included).
bool Lowerer::is_positional_array_slice(const Expression& e) {
    return is_indexed_array_slice(e) || is_dynarr_slice(e);
}

// The parity guards the constant-bounds slice applies, for the indexed form: an
// unpacked-struct / heap-handle element needs the recursive aggregate element
// copy, and a string element needs a deep copy per element.
void Lowerer::guard_indexed_array_slice(const RangeSelectExpression& rs) {
    if (is_aggregate(*rs.value().type)) {
        // TODO: indexed slice of an array of unpacked structs / handles (the
        // same gap the constant-bounds form has).
        unsupported(E(168), "slice of an unpacked array with aggregate elements is not supported");
    }
}

// The declared-range coordinate of 0-based position `pos` of an unpacked array
// type, as a constant index: position 0 is the array's own left bound, walking
// toward its right bound for either endianness.
ir::Index Lowerer::elem_coord_const(const ir::Type& t, uint32_t pos, hir::Builder& b, ir::SourceLoc l) {
    const int64_t index = ir::types::array_index(t, pos);
    return b.constant(module_.pool.put_int(make_int_type(32, false), static_cast<uint64_t>(index)), l);
}

// Copy between a positional array slice `rs` (see is_positional_array_slice)
// and an array lvalue `other` of the slice's own type, one position at a time;
// `into_slice` picks the direction (a write to the slice, or a read out of it).
// Two shapes reach here:
//  - An indexed part-select `a[i +: n]` / `a[i -: n]` of EITHER a fixed or a
//    dynamic array (LRM 11.5.1, extended to a dynamic array by 7.5.1): `i` may
//    be a runtime value, `n` a compile-time constant.
//  - A dynamic array's CONSTANT-bounds `a[a:b]` (LRM 7.4.5) -- only reachable
//    when the base is a dynamic array; a fixed array's own constant-bounds
//    form is a live, zero-copy ArrSlice view instead and never reaches here.
//    Both bounds are already constant (slang requires it off a non-queue
//    base -- `$` and a runtime bound there are queue-only), so no runtime
//    index arithmetic is needed at all: position `pos` is simply `lo + pos`.
//
// For the indexed form, positions run in the base array's declaration order
// (its left bound first), so position `pos` selects the base coordinate plus a
// compile-time delta: an ascending range walks up and a descending one down,
// and the `-:` form starts n-1 positions before the base. A dynamic array has
// no declared range to be descending IN (LRM 7.5.1: always 0-based ascending),
// so `asc` is forced true there. The base expression is lowered ONCE (LRM
// 11.5.1 evaluates it in a self-determined context, so a call in the index runs
// once), widened to 32 bits in its own signedness and 4-state-ness the way
// lower_packed_offset does: an x/z base then poisons every position's index,
// which is LRM 7.4.5's "any bit x or z -> the index shall be invalid", and the
// two's-complement wrap of a negative coordinate lands out of range under the
// unsigned bound compare (or back in range for a negative-bound array, which is
// also correct).
//
// Each position is an ordinary ElemSelect, so the LRM 7.4.5/7.5 out-of-range
// rule applies per position: a read past the bound yields the element default
// (x for 4-state, 0 for 2-state, Table 7-1) and a write there is dropped,
// leaving a partially out-of-range slice positionally correct rather than
// shifted.
void Lowerer::emit_indexed_slice_copy(const RangeSelectExpression& rs,
                                      ir::Place                    other,
                                      bool                         into_slice,
                                      hir::Builder&                b,
                                      ir::SourceLoc                l,
                                      WriteWhen                    when) {
    guard_indexed_array_slice(rs);
    const bool     simple   = rs.getSelectionKind() == RangeSelectionKind::Simple;
    const bool     dynarr   = is_dyn_array(rs.value());
    if (simple && !dynarr) {
        internal_error("internal: a fixed array's constant-bounds slice has a live ArrSlice "
                       "view and should never reach position-wise copy");
    }
    const ir::Ref  arr_ty   = lower_type(*rs.value().type);
    const ir::Ref  slice_ty = lower_type(*rs.type);
    const ir::Type at       = std::get<ir::Type>(module_.pool.get(arr_ty));
    const ir::Type st       = std::get<ir::Type>(module_.pool.get(slice_ty));
    const ir::Place     arr_lv   = lower_lvalue(rs.value(), b, into_slice ? Access::Write : Access::Read);
    const ir::SourceLoc il  = loc(rs.left());

    uint32_t  n;
    ir::Ref   idx_ty;
    ir::Index base;
    if (simple) {
        const std::optional<int32_t> lo = try_const_int(rs.left(), Fold::Required);
        const std::optional<int32_t> hi = try_const_int(rs.right(), Fold::Required);
        if (!lo || !hi) {
            // slang requires constant bounds in a range select of a dynamic array
            // (LRM 7.4.5: "The size of the part-select or slice shall be constant";
            // only a queue slice takes run-time bounds, 7.10) and evaluates them.
            internal_error("internal: a dynamic-array slice bound that does not fold to a constant");
        }
        n      = static_cast<uint32_t>(*hi - *lo + 1);
        idx_ty = make_int_type(32, false);
        base   = b.constant(module_.pool.put_int(idx_ty, static_cast<uint64_t>(static_cast<int64_t>(*lo))), il);
    } else {
        n = static_cast<uint32_t>(const_uint(rs.right(), "an indexed part-select width (LRM 11.5.1)"));
        // LRM 7.4.5 compares the base index as the VALUE it holds, so it keeps
        // its own width: it extends by its own signedness, then is retyped
        // signed two bits wider, where adding a position's delta cannot wrap
        // (a 64-bit base of 2**32 + 1 is not 1, nor 2**32 - 1 plus one 0).
        const auto    w        = std::max(static_cast<uint32_t>(rs.left().type->getBitWidth()), 32u) + 2;
        const bool    four     = rs.left().type->isFourState();
        const ir::Ref extended = make_int_type(w, four);
        idx_ty                 = make_int_type(w, four);
        // Extended by the index's own signedness; the offset is then a signed quantity
        // whatever the index is (same width, so no instruction).
        base = b.convert(lower_expr(rs.left(), b), extended, rs.left().type->isSigned(), il);
    }
    const bool down = rs.getSelectionKind() == RangeSelectionKind::IndexedDown;
    const bool asc  = dynarr || at.left <= at.right;
    for (uint32_t pos = 0; pos < n; ++pos) {
        ir::Index     idx   = base;
        int32_t       delta = static_cast<int32_t>(pos);
        if (!simple) {
            const auto last = static_cast<int32_t>(n - 1);
            delta            = asc ? (down ? delta - last : delta) : (down ? -delta : last - delta);
        }
        if (delta != 0) {
            // put_int zero-extends past 64 bits, so a negative delta is subtracted.
            const auto step = static_cast<uint64_t>(delta > 0 ? int64_t{ delta } : -int64_t{ delta });
            idx             = b.binary(delta > 0 ? hir::Inst::Tag::Add : hir::Inst::Tag::Sub,
                                       base,
                                       b.constant(module_.pool.put_int(idx_ty, step), il),
                                       il);
        }
        b.set_end(idx, to_source_loc(rs.left().sourceRange.end()));
        const ir::Place sel = b.elem_select(arr_lv, idx, arr_ty, l);
        b.set_end(sel, to_source_loc(rs.value().sourceRange.end()));
        const ir::Place oth = b.elem_select(other, elem_coord_const(st, pos, b, l), slice_ty, l);
        if (into_slice) {
            emit_agg_copy(sel, oth, at.element, b, l, when);
        } else {
            emit_agg_copy(oth, sel, at.element, b, l, when);
        }
    }
}

// A positional array slice (see is_positional_array_slice) read as a whole:
// copy it position-wise into a fresh temp array of the slice's own type and
// hand back the temp's lvalue, so every whole-slice consumer (copy source,
// equality operand, by-value argument) sees an ordinary array lvalue. The
// temp is a per-call frame Local inside a subroutine and a module signal in
// a process (make_canonical_agg_temp), which also makes it memcpy-compatible
// with a canonical aggregate formal.
ir::Place Lowerer::materialize_indexed_slice(const RangeSelectExpression& rs, hir::Builder& b, ir::SourceLoc l) {
    const ir::Place temp = make_canonical_agg_temp(lower_type(*rs.type), b, l);
    emit_indexed_slice_copy(rs, temp, /*into_slice=*/false, b, l);
    return temp;
}

// An unpacked-array operand as an array lvalue: a variable / member / element
// or a fixed array's own constant-bounds slice already is one; a positional
// slice (a fixed array's indexed part-select, or any slice of a dynamic
// array) is materialized into a temp first. Read contexts only — a write
// target must go through emit_indexed_slice_copy, or it would land in the temp.
Lowerer::Checked<ir::Place> Lowerer::lower_array_operand(const Expression& e, hir::Builder& b) {
    if (is_positional_array_slice(e)) {
        return { materialize_indexed_slice(e.as<RangeSelectExpression>(), b, loc(e)), {} };
    }
    if (e.kind == ExpressionKind::ConditionalOp && is_agg_abi_type(*e.type)) {
        const ir::SourceLoc l    = loc(e);
        const ir::Ref       ty   = lower_type(*e.type);
        const ir::Place     temp = make_canonical_agg_temp(ty, b, l);
        const Fits          fits = emit_checked_store(Dest::New, temp, ty, e, b, l);
        return { temp, fits };
    }
    if (e.kind == ExpressionKind::Conversion) {
        return lower_conversion_place(e, b);
    }
    return { lower_lvalue(e, b, Access::Read), {} };
}

// The place of an unpacked value read through a conversion.
Lowerer::Checked<ir::Place> Lowerer::lower_conversion_place(const Expression& expr, hir::Builder& b) {
    const ir::SourceLoc l       = loc(expr);
    const Expression&   e       = unwrap_conversion(expr);
    const ir::Ref       ty      = lower_type(*expr.type);
    const auto          kind_of = [&](ir::Ref t) { return std::get<ir::Type>(module_.pool.get(t)).kind; };
    if (const auto* cast = e.as_if<ConversionExpression>()) {
        const Checked<ir::Place> built   = regrouped_place(*cast, b);
        const ir::Ref            cast_ty = lower_type(*cast->type);
        if (is_agg_abi_ref(ty) || kind_of(ty) == kind_of(cast_ty)) {
            return built;
        }
        // The cast gives another kind of array, whose elements are assigned to the kind
        // asked for (LRM 7.5.1, 7.10.2).
        const ir::Place temp = make_arg_temp(ty, b, l);
        if (is_handle_ref(cast_ty)) {
            b.container_copy(temp, built.value, l);
        } else {
            emit_fixed_place_into_container(temp, ty, built.value, cast_ty, b, l);
        }
        return { temp, built.fits };
    }
    if (is_agg_abi_ref(ty) || kind_of(ty) == kind_of(lower_type(*e.type))) {
        return lower_agg_eq_operand(e, b);
    }
    const ir::Place temp = make_arg_temp(ty, b, l);
    const Fits      fits = emit_container_store(Dest::New, temp, ty, expr, b, l);
    return { temp, fits };
}

// The indices that a constant select of an element, or of consecutive ones, names.
std::optional<std::pair<int64_t, int64_t>> Lowerer::const_select(const Expression& select) {
    if (const auto* element = select.as_if<ElementSelectExpression>()) {
        const std::optional<int32_t> at = try_const_int(element->selector());
        return at ? std::optional(std::pair<int64_t, int64_t>{ *at, *at }) : std::nullopt;
    }
    const auto*                  rs    = select.as_if<RangeSelectExpression>();
    const std::optional<int32_t> left  = rs != nullptr ? try_const_int(rs->left()) : std::nullopt;
    const std::optional<int32_t> right = left ? try_const_int(rs->right()) : std::nullopt;
    if (!right) {
        return std::nullopt;
    }
    return selected_bounds(rs->getSelectionKind(), *left, *right);
}

std::pair<int64_t, int64_t> Lowerer::selected_bounds(RangeSelectionKind kind, int64_t left, int64_t right) {
    switch (kind) {
        case RangeSelectionKind::Simple:
            return { std::min(left, right), std::max(left, right) };
        case RangeSelectionKind::IndexedUp:
            return { left, left + right - 1 };
        case RangeSelectionKind::IndexedDown:
            return { left - right + 1, left };
    }
    std::unreachable();
}

// What `select`, one of a PlacePath, selects from.
static const Expression& selected_value(const Expression& select) {
    if (const auto* element = select.as_if<ElementSelectExpression>()) {
        return element->value();
    }
    if (const auto* range = select.as_if<RangeSelectExpression>()) {
        return range->value();
    }
    return select.as<MemberAccessExpression>().value();
}

Lowerer::PlacePath Lowerer::place_path(const Expression& of) {
    PlacePath  path;
    const auto rooted = [&](const slang::ast::Symbol& symbol, bool interface, const Expression* handle) {
        const auto* value = symbol.as_if<ValueSymbol>();
        path.symbol       = value != nullptr ? &canonical_value_symbol(*value) : &symbol;
        path.interface    = interface;
        path.handle       = handle;
        std::ranges::reverse(path.selects);
        return path;
    };
    for (const Expression* e = &of;;) {
        switch (e->kind) {
            case ExpressionKind::NamedValue:
            case ExpressionKind::HierarchicalValue:
                return rooted(e->as<ValueExpressionBase>().symbol, false, nullptr);
            case ExpressionKind::ElementSelect:
                path.selects.push_back(e);
                e = &e->as<ElementSelectExpression>().value();
                break;
            case ExpressionKind::RangeSelect:
                path.selects.push_back(e);
                e = &e->as<RangeSelectExpression>().value();
                break;
            case ExpressionKind::Conversion:
                path.selects.clear(); // the parts of what it gives are not those of its operand
                e = &e->as<ConversionExpression>().operand();
                break;
            case ExpressionKind::MemberAccess: {
                const auto& ma = e->as<MemberAccessExpression>();
                if (ma.value().type->getCanonicalType().isVirtualInterface()) {
                    return rooted(ma.member, true, &ma.value());
                }
                if (ma.member.kind == SymbolKind::ClassProperty) {
                    return rooted(ma.member, false, &ma.value());
                }
                path.selects.push_back(e);
                e = &ma.value();
                break;
            }
            default:
                return {};
        }
    }
}

// Compares two paths from the same variable, level by level. The constant evaluator has the same rule
// (`mayOverlap` in patches/slang-stream-operands.patch).
Lowerer::Common Lowerer::common_part(const PlacePath& x, const PlacePath& y) {
    bool certain = true;
    for (size_t k = 0; k < std::min(x.selects.size(), y.selects.size()); ++k) {
        const Expression&       a    = *x.selects[k];
        const Expression&       b    = *y.selects[k];
        const slang::ast::Type& from = selected_value(a).type->getCanonicalType();
        // The bits that the rest of each path selects from here.
        const auto bits = [&](const PlacePath& path) {
            return flat_bits(from, std::span(path.selects).subspan(k), Fold::Runtime);
        };
        const auto  fixed = [](const NetBits& p) { return p.kind == NetBits::Kind::Fixed; };
        const auto* m     = a.as_if<MemberAccessExpression>();
        const auto* n     = b.as_if<MemberAccessExpression>();
        if (m != nullptr && n != nullptr && m->member.name == n->member.name) {
            continue;
        }
        if (m != nullptr && n != nullptr && from.isUnpackedUnion()) {
            // Members of an unpacked union share its storage, in a way that no clause defines (LRM 7.3).
            const NetBits p = bits(x);
            const NetBits q = bits(y);
            return certain && fixed(p) && fixed(q) && p.overlaps(q) ? Common::Part : Common::Unknown;
        }
        if (m != nullptr && n != nullptr && !from.isPackedUnion()) {
            return Common::None;
        }
        const bool elements = a.kind == ExpressionKind::ElementSelect && b.kind == ExpressionKind::ElementSelect;
        if (from.isIntegral() && !elements) {
            const NetBits p = bits(x);
            const NetBits q = bits(y);
            if (!p.overlaps(q)) {
                return Common::None;
            }
            return certain && fixed(p) && fixed(q) ? Common::Part : Common::Unknown;
        }
        const auto i = const_select(a);
        const auto j = const_select(b);
        if (i && j && (i->second < j->first || j->second < i->first)) {
            return Common::None;
        }
        certain = certain && i && j;
        if (!elements) {
            break; // the range is the last select of its path
        }
        // Whichever elements they are, what is apart in one is apart in the variable.
    }
    return certain ? Common::Part : Common::Unknown;
}

// Whether the variable that `whole` is a part of can have the one that `part` is a part of in it, by their types.
// A variable here is what a `ref` can stand for: bits, characters and slices are parts of one.
bool Lowerer::can_hold(const Expression& whole, const Expression& part) {
    const auto variable = [](const Expression& e) {
        const Expression* found = &e;
        for (const Expression* at = &e;;) {
            const Expression* from = nullptr;
            if (const auto* conversion = at->as_if<ConversionExpression>()) {
                from = &conversion->operand();
            } else if (at->kind == ExpressionKind::ElementSelect || at->kind == ExpressionKind::RangeSelect ||
                       at->kind == ExpressionKind::MemberAccess) {
                from = &selected_value(*at);
            } else {
                return found;
            }
            const slang::ast::Type& type = from->type->getCanonicalType();
            // The members of a union share their storage.
            if (at->kind == ExpressionKind::Conversion || at->kind == ExpressionKind::RangeSelect ||
                type.isIntegral() || type.isString() || type.isUnpackedUnion()) {
                found = from;
            }
            at = from;
        }
    };
    return type_holds(lower_type(*variable(whole)->type), lower_type(*variable(part)->type));
}

// Whether `a` and `b`, each a variable or a part of one, may have a part in common. This is about the
// variable that holds them, and not about the handles it is reached through: a property of an object
// or a member of an interface is a variable of its own. Where it cannot be told, they may:
//
//   - either names no variable (a concatenation, a value);
//   - both are rooted at one variable, modport names seen through (LRM 25.5), and no members or
//     constant indices keep them apart;
//   - the same where both come from one declaration, of a property or of something in an interface:
//     which object or instance a handle refers to is not known, and slang has a symbol for each
//     instance;
//   - either is a `ref` formal (13.5.2) or a `ref` port (23.3.3.2), which has a type equivalent to that of
//     the variable it stands for;
//   - for Sharing::OneStorage, either is another port, whose variable or net can be its connection's
//     storage (23.3.3).
//
// A port is not what is declared beside it, unless that is a port as well.
bool Lowerer::may_overlap(const Expression& a, const Expression& b, Sharing sharing) {
    const PlacePath x = place_path(a);
    const PlacePath y = place_path(b);
    if (x.symbol == nullptr || y.symbol == nullptr) {
        return true;
    }
    if (x.symbol == y.symbol ||
        ((x.property() || x.interface || y.interface) && x.symbol->getSyntax() == y.symbol->getSyntax())) {
        return common_part(x, y) != Common::None;
    }
    const auto port = [&](const PlacePath& p, bool by_ref) {
        const auto* value = p.symbol->as_if<ValueSymbol>();
        const auto* back  = value != nullptr ? value->getFirstPortBackref() : nullptr;
        return back != nullptr && (!by_ref || back->port->direction == slang::ast::ArgumentDirection::Ref);
    };
    const bool by_ref = sharing == Sharing::OneVariable;
    // By reference, one can only be the other, or a part of it, if their types allow it.
    if (by_ref && !can_hold(a, b) && !can_hold(b, a)) {
        return false;
    }
    if (SpeculationScan::is_ref_formal(*x.symbol) || SpeculationScan::is_ref_formal(*y.symbol)) {
        return true;
    }
    const bool x_port = port(x, by_ref);
    const bool y_port = port(y, by_ref);
    return !x.property() && !y.property() && (x_port || y_port) &&
           !(x_port != y_port && x.symbol->getParentScope() == y.symbol->getParentScope());
}

ir::Index Lowerer::lower_select_bound(const Expression&             bound,
                                      std::optional<QueueDollarCtx> dollar,
                                      hir::Builder&                 b,
                                      ir::SourceLoc                 l) {
    const Restore<std::optional<QueueDollarCtx>> guard(queue_dollar_, dollar ? dollar : queue_dollar_);
    const ir::Index                              v    = lower_expr(bound, b);
    const ir::ValueType                          type = b.type_of(v);
    const ir::Ref                                wide = make_int_type(std::max(type.width, 32u) + 2, type.four_state);
    return b.convert(v, wide, is_signed_index(*bound.type), l);
}

ir::Index Lowerer::select_span(const RangeSelectExpression& rs,
                               bool                         descending,
                               ir::Index                    left,
                               ir::Index                    right,
                               hir::Builder&                b) {
    const ir::SourceLoc l = loc(rs);
    if (rs.getSelectionKind() != RangeSelectionKind::Simple) {
        const ir::ValueType m   = b.type_of(right);
        const ir::Ref       ty  = make_int_type(m.width, m.four_state);
        const ir::Index     one = b.constant(module_.pool.put_int(ty, 1), l);
        return b.binary(hir::Inst::Tag::Sub, right, one, l);
    }
    const ir::ValueType x    = b.type_of(left);
    const ir::ValueType y    = b.type_of(right);
    const ir::Ref       ty   = make_int_type(std::max(x.width, y.width), x.four_state || y.four_state);
    const ir::Index     from = b.convert(left, ty, true, l);
    const ir::Index     to   = b.convert(right, ty, true, l);
    return b.binary(hir::Inst::Tag::Sub, descending ? from : to, descending ? to : from, l);
}

std::pair<ir::Index, ir::Index> Lowerer::select_ends(const RangeSelectExpression& rs,
                                                     ir::Index                    left,
                                                     ir::Index                    right,
                                                     hir::Builder&                b) {
    if (rs.getSelectionKind() == RangeSelectionKind::Simple) {
        return { left, right };
    }
    const ir::SourceLoc l    = loc(rs);
    const ir::ValueType p    = b.type_of(left);
    const ir::ValueType m    = b.type_of(right);
    const ir::Ref       ty   = make_int_type(std::max(p.width, m.width), p.four_state || m.four_state);
    const ir::Index     base = b.convert(left, ty, true, l);
    const ir::Index     span = select_span(rs, false, ir::kNoIndex, b.convert(right, ty, true, l), b);
    if (rs.getSelectionKind() == RangeSelectionKind::IndexedUp) {
        return { base, b.binary(hir::Inst::Tag::Add, base, span, l) };
    }
    return { b.binary(hir::Inst::Tag::Sub, base, span, l), base };
}

// Lower an element select on a packed place. A 1-bit
// element (ordinary vector `v[i]`) is a BitSelect. A wide element (a
// multi-dim packed array `a[i]`, LRM 7.4.5) selects the whole W-wide element
// k at flat bits [k*W .. k*W+W-1], so it is a W-wide part-select whose low
// bit is the normalized element offset scaled by W. Nested selects compose
// for free: the result type slang assigns to `a[i]` carries the inner range,
// which a further select indexes the same way (part-select-of-part-select).
ir::Place Lowerer::lower_packed_element_lvalue(const ElementSelectExpression& es,
                                               ir::Place                      base,
                                               hir::Builder&                  b,
                                               ir::SourceLoc                  l) {
    const auto w = static_cast<uint32_t>(es.type->getBitWidth());
    if (w == 1) {
        return b.bit_select(base, packed_bit_index(es, b, l), l);
    }
    const slang::ConstantRange range = packed_range_of(es.value());
    if (const std::optional<int32_t> c = try_const_int(es.selector())) {
        const auto lsb = static_cast<uint32_t>(range.translateIndex(*c)) * w;
        return b.part_select(base, lsb + w - 1, lsb, l);
    }
    const ir::Index off = lower_packed_offset(es.selector(), range, 0, b, l, w);
    return b.dyn_part_select(base, off, w, l);
}

// Number of high tag bits a tagged union (LRM 7.3.2) reserves. For a packed
// union slang computes it (`tagBits`); for an unpacked union Clotho
// synthesizes the same `ceil(log2 n)` layout. Zero for a non-tagged union or
// a single-member tagged union (no discriminant needed).
uint32_t Lowerer::union_tag_bits(const slang::ast::Type& ct) {
    if (ct.isPackedUnion()) {
        return ct.as<slang::ast::PackedUnionType>().tagBits;
    }
    const auto& ut = ct.as<slang::ast::UnpackedUnionType>();
    if (!ut.isTagged) {
        return 0;
    }
    uint32_t n = 0;
    for (const auto& f : static_cast<const Scope&>(ut).membersOfType<slang::ast::FieldSymbol>()) {
        (void)f;
        ++n;
    }
    return n > 1 ? static_cast<uint32_t>(std::bit_width(n - 1)) : 0;
}

// Lower a `tagged Member (value)` union setter (LRM 7.3.2), the only
// expression that assigns a tagged union as a whole value. Builds the flat
// bit-vector `{tag, gap, payload}` MSB-to-LSB by concatenation: the member's
// `fieldIndex` in the high `tagBits` bits, the payload in the low bits, and
// the bits between (present only for a member narrower than the widest, or a
// `void` member with no payload) taking the union's power-on default — x for
// a 4-state union, 0 for 2-state. This mirrors slang's own const-eval
// (`type->getDefaultValue()` then overlay tag/payload), so a runtime setter
// and a folded parameter of the same expression produce identical bits
// (docs/design/data-model.md).
ir::Index Lowerer::lower_tagged_union_set(const slang::ast::TaggedUnionExpression& tu, hir::Builder& b) {
    const ir::SourceLoc     l        = loc(tu);
    const slang::ast::Type& ct       = tu.type->getCanonicalType();
    const auto              lay      = module_.pool.layout(lower_type(*tu.type));
    const bool              four     = lay.domain == ir::Domain::Four;
    const uint32_t          tag_bits = union_tag_bits(ct);
    const auto&             field    = tu.member.as<FieldSymbol>();
    const uint32_t          member_w = static_cast<uint32_t>(field.getType().getBitWidth());

    std::vector<ir::Index> parts;
    if (tag_bits != 0) {
        parts.push_back(b.constant(module_.pool.put_int(make_int_type(tag_bits, four), field.fieldIndex), l));
    }
    if (const uint32_t gap_w = lay.width - tag_bits - member_w; gap_w != 0) {
        parts.push_back(b.constant(four
                                     ? svint_to_ref(slang::SVInt::createFillX(gap_w, false), make_int_type(gap_w, true))
                                     : module_.pool.put_int(make_int_type(gap_w, false), 0),
                                   l));
    }
    if (member_w != 0) {
        parts.push_back(b.convert(lower_expr(*tu.valueExpr, b), make_int_type(member_w, four), false, l));
    }
    return b.concat(parts, l);
}

// Guard one tagged-union member access against the union's current tag (LRM
// 11.9): "Members of tagged unions can be read or assigned using the usual dot
// notation. Such accesses are completely type-checked, i.e., the value read or
// assigned shall be consistent with the current tag. In general, this can
// require a run-time check. An attempt to read or assign a value whose type is
// inconsistent with the tag results in a run-time error."
//
// So a member write does NOT retag: LRM 7.3.2 says "the tag and value can only
// be updated together consistently using a statically type-checked tagged union
// expression", and 11.9's own example calls `i1.Add = '{19, 4, 3};` legal "only
// if the instruction variable i1 currently has tag Add". The whole-value
// `tagged` setter (lower_tagged_union_set) remains the only way the tag moves.
//
// `base` is the union's already-computed lvalue, so nothing is re-evaluated.
// Emits nothing when no tag value can disagree: a plain (untagged) union, or a
// single-member tagged union, whose one member is always the active one.
void Lowerer::check_union_tag(const MemberAccessExpression& ma,
                              const FieldSymbol&            field,
                              ir::Place                     base,
                              Access                        access,
                              hir::Builder&                 b,
                              ir::SourceLoc                 l) {
    const slang::ast::Type& ct = ma.value().type->getCanonicalType();
    if (!ct.isTaggedUnion()) {
        return;
    }
    const uint32_t tag_bits = union_tag_bits(ct);
    if (tag_bits == 0) {
        return;
    }
    const auto lay = module_.pool.layout(lower_type(*ma.value().type));
    // The tag is the high `tag_bits` of the flat value; read it off the same
    // lvalue the member select is about to use.
    const ir::Index tagv = b.load(b.part_select(base, lay.width - 1, lay.width - tag_bits, l), l);

    // Member names in tag order (a field's tag value IS its fieldIndex), so the
    // report can name whichever tag the union turns out to hold. Both union types
    // derive Scope, but Type itself does not, so the cast goes through the
    // concrete type.
    const Scope& sc = ct.isPackedUnion()
                        ? static_cast<const Scope&>(ct.as<slang::ast::PackedUnionType>())
                        : static_cast<const Scope&>(ct.as<slang::ast::UnpackedUnionType>());
    std::vector<std::string_view> names;
    for (const auto& f : sc.membersOfType<FieldSymbol>()) {
        names.push_back(f.name);
    }
    b.tagged_check(tagv, field.fieldIndex, access == Access::Write, field.name, names, l);
}

// Lower a pattern (LRM 12.6) against a subject rvalue `subject` of type `sty`,
// returning a 1-bit match predicate and, as a side effect, binding any
// `PatternVarSymbol`s the pattern introduces (storing the matched sub-value
// into the variable's slot). Bindings are emitted eagerly into the current
// region — a pattern variable is read only in the arm that the predicate
// guards, so an unconditional store of a pure sub-value is harmless. The
// subject is a flat rvalue: sub-values are extracted by shift/resize (low
// bits = resize, a field/tag at offset = Srl then resize), so this works for
// packed structs and tagged unions but not an unpacked (aggregate) subject,
// which is rejected loud.
// `cmp` is the 2-bit comparison op the enclosing case keyword selects (LRM
// 12.6.1): CaseEq (`case` / `if` / `?:`, exact 4-state), CasezEq (`casez`,
// z wildcard), or CasexEq (`casex`, x/z wildcard). It governs every bit
// comparison the pattern generates — the tag compare and each Constant leaf.
ir::Index Lowerer::lower_pattern(const slang::ast::Pattern& pat,
                                 ir::Index                  subject,
                                 const slang::ast::Type&    sty,
                                 hir::Inst::Tag             cmp,
                                 hir::Builder&              b,
                                 ir::SourceLoc              l) {
    using PK = slang::ast::PatternKind;
    switch (pat.kind) {
        case PK::Wildcard:
            return true_const(b, l);
        case PK::Variable: {
            // `.name` — bind the pattern variable to the whole subject.
            const auto& var = pat.as<slang::ast::VariablePattern>().variable;
            box_if_captured(var, /*force_frame=*/true, b);
            declare_storage(var, /*force_frame*/ true);
            const ir::Place slot = value_lvalue(var, b, l);
            b.assign(slot, b.convert(subject, lower_type(var.getType()), var.getType().isSigned(), l), l);
            return true_const(b, l);
        }
        case PK::Constant: {
            // A constant expression: the subject matches when equal under the
            // case keyword's comparison (exact `===` for `case`; z/x wildcarded
            // for casez/casex). An x subject under `case` then fails to match.
            // Keep the pattern's 4-state type so x and z bits in the constant
            // survive against a 2-state subject (LRM 12.6).
            const auto&     cp   = pat.as<slang::ast::ConstantPattern>();
            const bool      four = sty.isIntegral() && (sty.isFourState() || cp.expr.type->isFourState());
            const ir::Ref   ty   = sty.isIntegral() ? make_int_type(sty.getBitWidth(), four) : lower_type(sty);
            const ir::Index lhs  = b.convert(subject, ty, sty.isSigned(), l);
            const ir::Index cv   = b.convert(lower_expr(cp.expr, b), ty, sty.isSigned(), l);
            return b.binary(cmp, lhs, cv, l);
        }
        case PK::Tagged: {
            // `tagged Member [pat]` — the tag must equal the member's index,
            // then (if present) the nested pattern must match the payload.
            const auto&    tp       = pat.as<slang::ast::TaggedPattern>();
            const uint32_t tag_bits = union_tag_bits(sty);
            ir::Index      tag_pred = true_const(b, l);
            if (tag_bits != 0) {
                const auto      lay  = module_.pool.layout(lower_type(sty));
                const bool      four = lay.domain == ir::Domain::Four;
                const ir::Ref   tt   = make_int_type(tag_bits, four);
                const ir::Index sh =
                  b.constant(module_.pool.put_int(make_int_type(32, false), lay.width - tag_bits), l);
                const ir::Index tagv = b.convert(b.binary(hir::Inst::Tag::Srl, subject, sh, l), tt, false, l);
                const ir::Index idx  = b.constant(module_.pool.put_int(tt, tp.member.fieldIndex), l);
                tag_pred             = b.binary(cmp, tagv, idx, l);
            }
            if (tp.valuePattern == nullptr) {
                return tag_pred; // void member: tag match is the whole test.
            }
            const slang::ast::Type& mt      = tp.member.getType();
            const ir::Index         payload  = b.convert(subject, lower_type(mt), mt.isSigned(), l);
            const ir::Index sub_pred = lower_pattern(*tp.valuePattern, payload, mt.getCanonicalType(), cmp, b, l);
            return b.binary(hir::Inst::Tag::Land, tag_pred, sub_pred, l);
        }
        case PK::Structure: {
            // `'{field: pat, ...}` — every field's nested pattern must match.
            if (sty.isUnpackedStruct()) {
                // TODO: structure pattern over an unpacked struct (aggregate
                // subject has no flat value to shift/extract from). Phase 2.1.
                unsupported(E(169), "structure pattern over an unpacked struct is not supported");
            }
            const auto& sp  = pat.as<slang::ast::StructurePattern>();
            ir::Index   acc = true_const(b, l);
            for (const auto& fp : sp.patterns) {
                const slang::ast::Type& ft = fp.field->getType();
                const ir::Index         sh = b.constant(
                  module_.pool.put_int(make_int_type(32, false), static_cast<uint32_t>(fp.field->bitOffset)), l);
                const ir::Index fv =
                  b.convert(b.binary(hir::Inst::Tag::Srl, subject, sh, l), lower_type(ft), ft.isSigned(), l);
                acc = b.binary(
                  hir::Inst::Tag::Land, acc, lower_pattern(*fp.pattern, fv, ft.getCanonicalType(), cmp, b, l), l);
            }
            return acc;
        }
        default:
            // slang's other pattern kind is Invalid, which only an error leaves.
            internal_error("internal: an invalid pattern kind");
    }
}

// The bit-comparison op for a pattern-case keyword (LRM 12.6.1). `if` / `?:`
// matching is always exact (CaseEq) — no casez/casex form exists there.
hir::Inst::Tag Lowerer::pattern_cmp(CaseStatementCondition cond) {
    switch (cond) {
        case CaseStatementCondition::WildcardJustZ:
            return hir::Inst::Tag::CasezEq;
        case CaseStatementCondition::WildcardXOrZ:
            return hir::Inst::Tag::CasexEq;
        default:
            return hir::Inst::Tag::CaseEq;
    }
}

// `case (expr) matches` (LRM 12.6): a first-match chain of pattern items,
// each an `item.pattern [ &&& filter ] : stmt`. Lowered as a nested if/else
// over the shared subject value (evaluated once), mirroring the plain-case
// priority chain. unique/priority overlap/no-match reporting for pattern
// case is a follow-up (guarded in the dispatcher).
void Lowerer::lower_pattern_case(const slang::ast::PatternCaseStatement& c, hir::Builder& b) {
    using Check = slang::ast::UniquePriorityCheck;
    if (c.condition == CaseStatementCondition::Inside) {
        // `case (x) matches inside` has no derivation from the grammar (A.6.7: matches
        // and inside are separate case forms), so slang's parser never builds it.
        internal_error("internal: a pattern case with the inside condition");
    }
    if (is_aggregate(*c.expr.type)) {
        // TODO: pattern case over an unpacked (aggregate) subject — no flat
        // value to extract sub-values from (Phase 2.1).
        unsupported(E(170), "pattern case over an unpacked aggregate subject is not supported");
    }
    const ir::Index subject = lower_expr(c.expr, b);
    if (c.check == Check::None) {
        // Plain first-match: the lazy chain binds each item's pattern vars
        // only when its item is reached.
        lower_pattern_case_item(c, 0, subject, b);
        return;
    }
    lower_pattern_case_checked(c, subject, b);
}

// Compute a pattern item's match predicate (tag/field tests) AND-ed with its
// optional `&&& filter`, binding the pattern's variables as a side effect. The
// filter is evaluated only when the pattern has not already failed (LRM 12.4's
// left-to-right `&&&` short-circuit, lower_cond_and), so a guard in the pattern
// protects a filter that would trap on a non-matching subject.
ir::Index Lowerer::lower_pattern_item_pred(const slang::ast::PatternCaseStatement&            c,
                                           const slang::ast::PatternCaseStatement::ItemGroup& item,
                                           ir::Index                                          subject,
                                           hir::Builder&                                      b,
                                           ir::SourceLoc                                      l) {
    ir::Index pred =
      lower_pattern(*item.pattern, subject, c.expr.type->getCanonicalType(), pattern_cmp(c.condition), b, l);
    if (item.filter != nullptr) {
        // `&&& filter` — evaluated after the pattern's bindings are in scope.
        pred = lower_cond_and(pred, [&] { return lower_predicate(*item.filter, b); }, b, l);
    }
    return pred;
}

void Lowerer::lower_pattern_case_item(const slang::ast::PatternCaseStatement& c,
                                      size_t                                  k,
                                      ir::Index                               subject,
                                      hir::Builder&                           b) {
    const ir::SourceLoc l = loc(c);
    if (k == c.items.size()) {
        if (c.defaultCase != nullptr) {
            lower_stmt(*c.defaultCase, b);
        }
        return;
    }
    const ir::Index pred = lower_pattern_item_pred(c, c.items[k], subject, b, l);

    b.open_region();
    lower_stmt(*c.items[k].stmt, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    lower_pattern_case_item(c, k + 1, subject, b);
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(pred, then_region, else_region, l);
}

// unique / unique0 / priority pattern case (LRM 12.6 → 12.5.3): every item's
// predicate is evaluated once up front (the LRM permits any-order eager
// evaluation and requires continuing past the first match to detect overlap),
// then the temps drive the overlap check and the first-match dispatch —
// mirroring lower_case_unique over pattern items. Binding all items' pattern
// vars up front is harmless (pure sub-value extraction, each read only in its
// own arm).
void Lowerer::lower_pattern_case_checked(const slang::ast::PatternCaseStatement& c,
                                         ir::Index                               subject,
                                         hir::Builder&                           b) {
    using Check                = slang::ast::UniquePriorityCheck;
    const ir::SourceLoc l      = loc(c);
    const std::string   banner = banner_at(c.sourceRange.start());
    const bool          no_match_report =
      (c.check == Check::Priority || c.check == Check::Unique) && c.defaultCase == nullptr;
    const bool needs_overlap = c.check == Check::Unique || c.check == Check::Unique0;

    std::vector<ir::Index> preds;
    preds.reserve(c.items.size());
    for (const auto& item : c.items) {
        preds.push_back(lower_pattern_item_pred(c, item, subject, b, l));
    }
    if (needs_overlap) {
        emit_overlap_check(preds, banner, l, b);
    }
    dispatch_pattern_preds(c, 0, preds, no_match_report, banner, l, b);
}

// First-match dispatch for a checked pattern case, reusing the precomputed
// predicates: item k's body runs when preds[k] is the first true one. The
// terminal runs the default, else emits the no-match report when requested
// (priority / unique with no default).
void Lowerer::dispatch_pattern_preds(const slang::ast::PatternCaseStatement& c,
                                     size_t                                  k,
                                     const std::vector<ir::Index>&           preds,
                                     bool                                    no_match_report,
                                     const std::string&                      banner,
                                     ir::SourceLoc                           rloc,
                                     hir::Builder&                           b) {
    if (k == c.items.size()) {
        if (c.defaultCase != nullptr) {
            lower_stmt(*c.defaultCase, b);
        } else if (no_match_report) {
            b.case_violation(banner, 0, rloc);
        }
        return;
    }
    b.open_region();
    lower_stmt(*c.items[k].stmt, b);
    const ir::ExtraSlice then_region = b.close_region();

    b.open_region();
    dispatch_pattern_preds(c, k + 1, preds, no_match_report, banner, rloc, b);
    const ir::ExtraSlice else_region = b.close_region();

    b.cond(preds[k], then_region, else_region, rloc);
}

// Struct/union member select (LRM 7.2.1 / 7.3): a packed struct or union is
// a flat bit-vector, so `x.field` is exactly a constant part-select at the
// field's declared bit offset (0 for every union member — all members
// overlay the LSB) — the same IR shape (PartSelect over the base lvalue)
// as a plain `vec[msb:lsb]`, so it reuses the backend's existing
// partial-write / NBA-shadow machinery with no backend changes. Nested
// struct member access (`x.outer.inner`) composes for free: the base
// lvalue is itself a part-select, and part-select-of-a-part-select
// already works (the same shape a multi-dimensional packed select uses).
// `access` continues down to the base and selects the wording of the LRM 11.9
// diagnostic (see check_union_tag); the guard itself is identical for both.
ir::Place Lowerer::lower_member_lvalue(const MemberAccessExpression& ma,
                                       hir::Builder&                 b,
                                       ir::SourceLoc                 l,
                                       Access                        access) {
    if (ma.value().type->getCanonicalType().isVirtualInterface()) {
        check_assertion_handle_read(b);
        // `vif.sig` (LRM 25.9): the member of whichever instance the handle
        // names. slang resolved `ma.member` against a cached placeholder body,
        // so it names WHICH member; the representative names where in a
        // definition's state that member sits.
        const ir::Index                 handle = lower_expr(ma.value(), b);
        const std::optional<ir::Signal> rep =
          vif_member_signal(ma.member, vif_named_body(ma.value()),
                            "'" + std::string(ma.member.name) + "'");
        if (!rep) {
            return vif_null_place(*ma.type, b, l);
        }
        return b.iface_signal(handle, *rep, l);
    }
    if (const auto* prop = ma.member.as_if<slang::ast::ClassPropertySymbol>()) {
        if (prop->lifetime == slang::ast::VariableLifetime::Static) {
            // `obj.static_prop` (LRM 8.9): the shared slot, not the object body.
            // Evaluate the object expression for any side effects (it may be a
            // call), then discard it and address the shared signal.
            (void)lower_expr(ma.value(), b);
            return value_lvalue(*prop, b, l);
        }
        // `obj.prop` (LRM 8.4): load the object handle (a value), then a
        // handle-deref + field select rooted at the object body. The base
        // handle is an rvalue (the pointer), not the slot's lvalue.
        const ir::Index handle = lower_expr(ma.value(), b);
        return class_member_lvalue(
          handle, *prop, lower_type(*ma.value().type), b, l, to_source_span(ma.value().sourceRange));
    }
    if (const auto* param = ma.member.as_if<slang::ast::ParameterSymbol>()) {
        // `obj.param` as the base of a select or member access (LRM 8.5): the
        // value is the specialization's constant, independent of the object, so
        // it is read from the parameter's own constant table. The handle is
        // evaluated for its side effects and never dereferenced.
        (void)lower_expr(ma.value(), b);
        return b.signal(const_table_signal(*param), l);
    }
    const auto* field = ma.member.as_if<FieldSymbol>();
    if (field == nullptr) {
        // TODO: non-field member access (interface modports, ...) — not lowered.
        unsupported(E(171), "unsupported member access");
    }
    // A packed or unpacked union member sits at bit_offset 0 (all members
    // overlay the LSB), so it flows to the flat part-select path below — an
    // unpacked union lowers to the same flat plane value as a packed union
    // (max member width / domain), just with possibly-different member widths.
    const ir::Place base = lower_lvalue(ma.value(), b, access);
    // Every tagged-union member access — read, write, ref argument, force,
    // $fread target — funnels through here, so this is the one place the LRM
    // 11.9 tag check has to be planted.
    check_union_tag(ma, *field, base, access, b, l);
    // An unpacked struct is an aggregate: the member is addressed by field
    // index (MemberSelect -> struct GEP), not a bit range. A packed struct/union
    // (and an unpacked union) is a flat bit-vector, so the member is a constant
    // part-select.
    if (ma.value().type->getCanonicalType().isUnpackedStruct()) {
        return b.member_select(base, field->fieldIndex, lower_type(*ma.value().type), l);
    }
    const auto lsb = static_cast<uint32_t>(field->bitOffset);
    const auto msb = lsb + static_cast<uint32_t>(ma.type->getBitWidth()) - 1;
    return b.part_select(base, msb, lsb, l);
}

// Lower an expression as an lvalue: the place it names (no load).
ir::Place Lowerer::lower_lvalue(const Expression& expr, hir::Builder& b, Access access) {
    if (constraint_scope_ != nullptr) {
        if (const std::optional<ir::Place> p = constraint_scope_->lvalue(expr, b)) {
            return *p;
        }
    }
    if (const std::optional<ir::Place> p = range_place(expr, access, b)) {
        return *p;
    }
    const ir::SourceLoc l = loc(expr);
    switch (expr.kind) {
        case ExpressionKind::Assignment:
            // slang (post-8.0) binds a system-task output argument ($fgets,
            // $sformat, $*scanf, ... destinations) as an AssignmentExpression
            // whose left side is the target lvalue, the same shape a user
            // task's output actual has. Unwrap to the target.
            return lower_lvalue(expr.as<AssignmentExpression>().left(), b, access);
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue: {
            const ValueSymbol& sym = expr.as<ValueExpressionBase>().symbol;
            if (sym.kind == SymbolKind::ClassProperty) {
                if (const auto opt = try_lower_cover_option_lvalue(expr, b, access, l)) {
                    return *opt;
                }
            }
            // A hierarchical lvalue (`top.u1.sig = …`, LRM 23.6) writes the
            // target instance's signal; the resolved symbol goes through the
            // ordinary signal path (selects below recurse to this base).
            return value_lvalue(sym, b, l);
        }
        case ExpressionKind::ElementSelect: {
            const ElementSelectExpression& es = expr.as<ElementSelectExpression>();
            if (is_string_expr(es.value())) {
                // A character has no storage (LRM 6.16.2). A read copies it into a temp, with the
                // StrGetc an rvalue read uses; a write is bound by bind_target.
                if (access != Access::Read) {
                    unsupported(E(172), "a string character as this kind of assignment target is not supported");
                }
                const ir::Place chr = make_arg_temp(lower_type(*expr.type), b, l);
                const ir::Index str = b.load(lower_lvalue(es.value(), b, Access::Read), l);
                b.assign(chr, b.binary(hir::Inst::Tag::StrGetc, str, lower_string_index(es.selector(), b), l), l);
                return chr;
            }
            const ir::Place base = lower_lvalue(es.value(), b, access);
            if (is_assoc(es.value())) {
                return var_assoc_select(es, base, b, l);
            }
            if (is_unpacked_array(es.value()) || is_dyn_array(es.value()) || is_queue(es.value())) {
                return var_elem_select(es, base, b, l);
            }
            return lower_packed_element_lvalue(es, base, b, l);
        }
        case ExpressionKind::RangeSelect: {
            const RangeSelectExpression& rs   = expr.as<RangeSelectExpression>();
            const ir::Place              base = lower_lvalue(rs.value(), b, access);
            return lower_range_select(rs, base, b, l);
        }
        case ExpressionKind::MemberAccess: {
            const MemberAccessExpression& ma = expr.as<MemberAccessExpression>();
            if (ma.member.kind == SymbolKind::ClassProperty) {
                if (const auto opt = try_lower_cover_option_lvalue(expr, b, access, l)) {
                    return *opt;
                }
            }
            return lower_member_lvalue(ma, b, l, access);
        }
        case ExpressionKind::Call:
            // A dynamic-array / queue-returning call is an lvalue: its result
            // handle (allocated by the backend) is read by an assignment /
            // .size() / element access / foreach. Others are not lvalues.
            if (is_handle_expr(expr)) {
                return lower_call_place(expr.as<CallExpression>(), b);
            }
            // An aggregate-returning call is an lvalue for the same reason: the
            // callee writes its result through the caller-side out-param temp the
            // call allocates, and the call's value IS that temp's lvalue. Every
            // structural READ of an aggregate result needs exactly that -- `%p` of
            // it (LRM 21.2.1.6), a member select `f().m`, an element select
            // `f()[i]`, and LRM 13.4's `return f();`, which all route here. Lowered
            // once, so a call operand is evaluated exactly once. A WRITE never
            // arrives: slang rejects `f().m = v` as "expression is not assignable",
            // so no store can be silently discarded into the temp.
            if (is_agg_abi_type(*expr.type)) {
                cur_range_ = expr.sourceRange;
                return lower_call_place(expr.as<CallExpression>(), b);
            }
            unsupported(E(173), "unsupported assignment target kind=Call");
        case ExpressionKind::Conversion: {
            // An unpacked value read through a conversion. No conversion is a write target.
            if (access != Access::Read || !(is_handle_expr(expr) || is_agg_abi_type(*expr.type))) {
                unsupported(E(173), "unsupported assignment target kind=Conversion");
            }
            return lower_conversion_place(expr, b).value;
        }
        case ExpressionKind::Concatenation: {
            // An unpacked array concatenation read as a whole queue or dynamic array, as an
            // actual is (LRM 10.10): built in a temporary of its type.
            if (access != Access::Read || !(is_dyn_array(expr) || is_queue(expr))) {
                unsupported(E(173), "unsupported assignment target kind=Concatenation");
            }
            const ir::Ref   cty  = without_bound(lower_type(*expr.type));
            const ir::Place temp = make_arg_temp(cty, b, l);
            static_cast<void>(emit_container_store(Dest::New, temp, cty, expr, b, l));
            return temp;
        }
        case ExpressionKind::ConditionalOp: {
            // An aggregate `?:` in a position that structurally requires an
            // lvalue (LRM 11.4.11), for the same reason the aggregate call above
            // is one: the value has no plane representation, so a structural read
            // has to address storage. Staged into a canonical aggregate temp and
            // handed over as that temp's lvalue -- `%p` of it (LRM 21.2.1.6), a
            // member select `(c ? x : y).m`, an element select `(c ? x : y)[i]`,
            // an `==` operand. emit_agg_store owns the branch itself, so the arms
            // stay conditional even here, and the staging costs one temp in an
            // expression position that by definition has no destination of its
            // own to be written into.
            //
            // A WRITE never arrives: slang rejects a conditional as assignable
            // ("expression is not assignable"), exactly as it does `f().m = v`,
            // so no store can be silently discarded into the temp. Guarded
            // anyway, because silently writing a temp is the one failure mode
            // here that would produce no diagnostic at all.
            if (!is_agg_abi_type(*expr.type)) {
                unsupported(E(173), "unsupported assignment target kind=ConditionalOp");
            }
            if (access == Access::Write) {
                // slang rejects a conditional operator as a write target ("expression is
                // not assignable"), so none arrives.
                internal_error("internal: a conditional operator as a write target");
            }
            return lower_array_operand(expr, b).value;
        }
        default:
            unsupported(E(173), "unsupported assignment target kind=" + std::string(slang::ast::toString(expr.kind)));
    }
}

// Evaluate a constant integer expression (a literal, a parameter reference,
// or any constant-foldable expression over them, e.g. `W-1` or `W*2`).
// Folded with slang against the current instance scope so parameterized
// widths, replication counts and part-select bounds resolve to a value.
// `what` names the construct whose grammar demands the constant, so the
// refusal reads as a language rule, not a parse error.
uint64_t Lowerer::const_uint(const Expression& e, std::string_view what) {
    const slang::ConstantValue cv = fold_const(e, Fold::Required);
    if (!cv.isInteger()) {
        unsupported(E(174), std::string(what) + " must be a constant integer expression");
    }
    return cv.integer().as<uint64_t>().value_or(0);
}

// Fold an expression with slang. See Fold for what each mode allows.
slang::ConstantValue Lowerer::fold_const(const Expression& e, Fold mode, const slang::ast::ASTContext& astCtx) {
    if (mode == Fold::Runtime && has_user_call(e)) {
        return nullptr;
    }
    slang::ast::EvalContext evalCtx(astCtx);
    return e.eval(evalCtx);
}

slang::ConstantValue Lowerer::fold_const(const Expression& e, Fold mode) {
    const slang::ast::ASTContext astCtx(*scope_, slang::ast::LookupLocation::max);
    return fold_const(e, mode, astCtx);
}

// Constant-fold an integer expression against the current scope; nullopt
// when it is non-constant (a runtime index) or holds X/Z bits.
std::optional<int32_t> Lowerer::try_const_int(const Expression& e, Fold mode) {
    const slang::ConstantValue cv = fold_const(e, mode);
    if (!cv.isInteger()) {
        return std::nullopt;
    }
    return cv.integer().as<int32_t>();
}

// Declared range of the packed value a select indexes into. Taken from
// slang's type so nested selects use whatever coordinates slang assigned
// to the inner select's result.
slang::ConstantRange Lowerer::packed_range_of(const Expression& value) {
    return value.type->getCanonicalType().getFixedRange();
}

// Whether the offset arithmetic of lower_packed_offset, `(v - adj) * stride` for a
// descending range and `(adj - v) * stride` for an ascending one, is exact in 64
// bits for every value `v` of a `width`-bit index of either signedness: |v - adj|
// is below 2^33 and the stride at most 2^24. A wider index takes
// lower_wide_packed_offset.
static bool packed_offset_fits_i64(uint32_t width, uint32_t stride) {
    return width <= 32 && stride <= (uint32_t{ 1 } << 24);
}

// Lower a packed-select index to its 64-bit zero-based LSB offset, minus
// `bias` (0 for a bit select; width-1 when an indexed part-select's low
// bit sits below the translated base), then scaled by `stride` (the element
// bit width for a multi-dim packed array element/range select, 1 otherwise).
// A constant index folds to an immediate. A runtime index is widened by its
// own signedness (so a signed index into a negative-bound range resolves
// correctly) and keeps the source's 4-state-ness so an X/Z index still
// poisons the offset arithmetic instead of being silently coerced to a known
// value. The stride multiply is built in `off_ty` so it shares the offset's
// domain (a 4-state offset is physically wider than a 2-state constant, so a
// mismatched-domain Mul operand would be an invalid instruction).
//
// LRM 11.5.1 compares the index VALUE against the vector, so an offset is only
// built in 64 bits where that cannot wrap (packed_offset_fits_i64); a wider index
// takes lower_wide_packed_offset, and the backend checks what comes out of it.
ir::Index Lowerer::lower_packed_offset(const Expression&    idx,
                                       slang::ConstantRange range,
                                       int32_t              bias,
                                       hir::Builder&        b,
                                       ir::SourceLoc        l,
                                       uint32_t             stride) {
    if (const std::optional<int32_t> c = try_const_int(idx)) {
        const int64_t off = (int64_t{ range.translateIndex(*c) } - bias) * int64_t{ stride };
        return b.constant(module_.pool.put_int(make_int_type(64, false), static_cast<uint64_t>(off)), l);
    }
    const bool    descending = range.isDescending();
    const int64_t adj        = descending ? int64_t{ range.right } + bias : int64_t{ range.right } - bias;
    if (!packed_offset_fits_i64(static_cast<uint32_t>(idx.type->getBitWidth()), stride)) {
        return lower_wide_packed_offset(idx, descending, adj, b, stride);
    }
    // The normalization arithmetic is attributed to the index expression, not
    // to the select `l` sits on: this offset IS the index as far as everything
    // downstream can see, so a diagnostic that points at it (--sanitize=bounds
    // puts its caret here) must point at what the user wrote inside the
    // brackets rather than at the vector being indexed.
    const ir::SourceLoc il     = loc(idx);
    const ir::Ref       off_ty   = make_int_type(64, idx.type->isFourState());
    const ir::Index     v      = b.convert(lower_expr(idx, b), off_ty, idx.type->isSigned(), il);
    const auto          constant = [&](int64_t n) {
        return b.constant(module_.pool.put_int(off_ty, static_cast<uint64_t>(n)), il);
    };
    ir::Index off;
    if (descending) {
        // off = idx - right - bias
        off = adj == 0 ? v : b.binary(hir::Inst::Tag::Sub, v, constant(adj), il);
    } else {
        // Big-endian: off = (right - bias) - idx.
        off = b.binary(hir::Inst::Tag::Sub, constant(adj), v, il);
    }
    // The extent goes on whatever instruction the backend will report, which
    // is the offset's final value.
    const ir::Index result = stride == 1 ? off : b.binary(hir::Inst::Tag::Mul, off, constant(stride), il);
    b.set_end(result, to_source_loc(idx.sourceRange.end()));
    return result;
}

// lower_packed_offset for an index whose 64-bit arithmetic could wrap. The
// offset is computed in a signed type wide enough that nothing does, so the
// backend sees the true value and (select_index) decides it is out of range,
// or keeps it exact when it only straddles the vector.
ir::Index Lowerer::lower_wide_packed_offset(const Expression& idx,
                                            bool              descending,
                                            int64_t           adj,
                                            hir::Builder&     b,
                                            uint32_t          stride) {
    using T                  = hir::Inst::Tag;
    const ir::SourceLoc il   = loc(idx);
    const auto          w    = static_cast<uint32_t>(idx.type->getBitWidth());
    const bool          four = idx.type->isFourState();
    // |index - adj| < 2^(max(w, 32) + 1) and the stride scales it by less than
    // 2^bit_width(stride); one more bit is the sign.
    const uint32_t ew = std::max(64u, std::max(w, 32u) + 2 + static_cast<uint32_t>(std::bit_width(stride)));
    // The index extends by its own signedness, then is retyped signed (same
    // width, so no code): the offset is a signed quantity whatever the index is.
    const ir::Ref   off_ty = make_int_type(ew, four);
    const ir::Index v      = b.convert(lower_expr(idx, b), off_ty, idx.type->isSigned(), il);
    // put_int zero-extends past 64 bits, so only non-negative constants are built.
    const auto constant = [&](uint64_t n) { return b.constant(module_.pool.put_int(off_ty, n), il); };
    ir::Index  off;
    if (descending) {
        // off = v - adj
        off = adj == 0 ? v
              : adj > 0 ? b.binary(T::Sub, v, constant(static_cast<uint64_t>(adj)), il)
                        : b.binary(T::Add, v, constant(static_cast<uint64_t>(-adj)), il);
    } else {
        // off = adj - v
        off = adj >= 0 ? b.binary(T::Sub, constant(static_cast<uint64_t>(adj)), v, il)
                       : b.binary(T::Sub, constant(0), b.binary(T::Add, v, constant(static_cast<uint64_t>(-adj)), il), il);
    }
    const ir::Index result = stride == 1 ? off : b.binary(T::Mul, off, constant(stride), il);
    b.set_end(result, to_source_loc(idx.sourceRange.end()));
    return result;
}

// Normalized bit offset for a 1-bit element select on a packed value.
// Wide (multi-dim packed array) elements go through
// lower_packed_element_lvalue, which part-selects instead of bit-selecting;
// this is only ever reached for a 1-bit result.
ir::Index Lowerer::packed_bit_index(const ElementSelectExpression& es, hir::Builder& b, ir::SourceLoc l) {
    return lower_packed_offset(es.selector(), packed_range_of(es.value()), 0, b, l);
}

// The lvalue leaf for a value-symbol reference: a function-frame Local if the
// symbol is one of the current function's locals, else a module Signal (which
// a function may also reference directly). signal_of fails loudly if unknown.
ir::Place Lowerer::value_lvalue(const ValueSymbol& vs, hir::Builder& b, ir::SourceLoc l) {
    if (constraint_scope_ != nullptr) {
        if (const std::optional<ir::Place> p = constraint_scope_->variable_place(vs, b)) {
            return *p;
        }
    }
    // An earlier formal that a default argument value reads is the argument of the call
    // being lowered, ahead of the frame, which in a recursive call holds the same symbol.
    if (const ir::Operand* arg = earlier_arg(vs)) {
        if (const auto* place = std::get_if<ir::Place>(arg)) {
            return *place;
        }
        // A select or a method needs storage; lower_expr takes the value itself.
        const ir::Place temp = make_arg_temp(lower_type(vs.getType()), b, l);
        b.assign(temp, std::get<ir::Index>(*arg), l);
        return temp;
    }
    // An automatic variable keeps its current value in an assertion (reads_current_value).
    // One declared by a fork block lives in a box the assertion's process has no hold on
    // (LRM 16.14.6.1 has it saved), so it takes the sampled path and is refused there.
    const auto* var      = vs.as_if<slang::ast::VariableSymbol>();
    const bool  asserted = sva_sampled_ && in_assertion(b);
    const bool  current  = asserted && var != nullptr && var->lifetime == slang::ast::VariableLifetime::Automatic &&
                         reads_current_value() && !proc_fork_boxes_.contains(&vs);
    if (asserted && !current) {
        // Inside a sampled assertion atom (LRM 16.5): an assertion expression
        // reads the value each variable held before this time step's updates,
        // so every operand resolves to its Preponed shadow rather than the live
        // slot. signal_of is the only path taken here -- an assertion is never
        // lowered inside a function, so a frame local cannot reach this, and a
        // `this`-relative property fails loudly there rather than silently
        // reading live state.
        return b.signal(sva_sampled_signal(signal_of(vs)), l);
    }
    // A static class property is shared storage (never a frame local or `this`
    // member), whether referenced bare in a method, as `C::p`, or `p` in a
    // static method. Resolve it to its shared signal before any frame/this path.
    if (const auto* prop = vs.as_if<slang::ast::ClassPropertySymbol>()) {
        if (prop->lifetime == slang::ast::VariableLifetime::Static) {
            return b.signal(signal_of(*prop), l);
        }
    }
    if (default_scope_.this_object) {
        if (const auto* prop = vs.as_if<slang::ast::ClassPropertySymbol>()) {
            // A bare property reference in a default argument value or a property
            // initializer belongs to that context's object (current_object), ahead of
            // the frame path below, whose `this` is the enclosing method's.
            return class_member_lvalue(
              default_scope_.this_object->handle, *prop, default_scope_.this_object->cls, b, l);
        }
    }
    if (fn_ctx_ != nullptr) {
        // A captured automatic living in a GC box: every access in this activation
        // goes through the box, so the fork child that shares it sees the same
        // variable (LRM 9.3.2). Ahead of the frame path, which for a boxed FORMAL
        // still holds the ABI's copy-in slot.
        if (const auto bx = fn_ctx_->boxed.find(&vs); bx != fn_ctx_->boxed.end()) {
            return boxed_lvalue(bx->second, b, l);
        }
        const auto it = fn_ctx_->localmap.find(&vs);
        if (it != fn_ctx_->localmap.end()) {
            return b.local(it->second, fn_ctx_->local_types[it->second], l);
        }
        if (const auto* prop = vs.as_if<slang::ast::ClassPropertySymbol>()) {
            // A bare property reference inside a method (implicit `this`).
            if (const std::optional<ThisObject> object = current_object(b, l)) {
                return class_member_lvalue(object->handle, *prop, object->cls, b, l);
            }
        }
    }

    // A fork-scope declaration of a fork in a PROCESS body: its per-entry box lives
    // in a design-state signal because the parent has no frame. AFTER the frame path
    // above, so inside a fork CHILD -- which received the handle as a formal and has
    // a `boxed` entry of its own -- the child's own box wins.
    if (const auto fb = proc_fork_boxes_.find(&vs); fb != proc_fork_boxes_.end()) {
        return box_field_lvalue(b.load(b.signal(fb->second.sig, l), l), fb->second.cls, b, l);
    }

    if (is_const_table_symbol(vs)) {
        // An elaboration constant reached as an lvalue root: every fold-only
        // route (a constant select, a whole reference) resolved earlier, so
        // this reference genuinely needs an address. Materialize the value.
        return b.signal(const_table_signal(vs), l);
    }

    return b.signal(signal_of(vs), l);
}

// The Ret operand for an aggregate result. LRM 13.4 defines `return expr` as
// assigning `expr` to the function's implicit return variable and then
// returning that variable, and this follows the clause literally -- which is
// also what keeps `return` accepting exactly the rvalues an assignment
// accepts, no more and no less.
//
// An operand that already has anchored storage is returned IN PLACE, so the
// backend copies it at most once through the return out-param: a variable or a
// select (is_struct_lvalue_shape), and a call, whose result the callee already
// wrote into the caller-side out-param temp that is the call's lvalue. Staging
// either in the return variable first would copy twice.
//
// Everything else -- a `'{...}` pattern, a byte-array string literal -- has no
// storage of its own, so it is built by the ordinary aggregate assignment path
// directly INTO the return variable, whose frame storage already exists for
// the bare-`return;` path. That costs no temp and no extra copy, and it leaves
// emit_agg_store owning the diagnostic for any form assignment cannot lower
// either (an aggregate ternary, LRM 11.4.11).
ir::Place Lowerer::agg_return_operand(const Expression& src, hir::Builder& b, ir::SourceLoc l) {
    if (is_struct_lvalue_shape(src)) {
        return lower_lvalue(src, b, Access::Read);
    }
    if (src.kind == ExpressionKind::Call) {
        return lower_lvalue(src, b, Access::Read);
    }
    if (src.kind == ExpressionKind::RangeSelect) {
        // TODO: return an unpacked-array slice. Assignment already accepts one
        // as a whole-array source, so 13.4 equivalence wants this too, but the
        // gap is below the frontend: inside a subroutine the slice source and
        // the return variable are both canonical aggregate frame storage, and
        // the backend has no aggregate-element slice ("aggregate-element
        // unpacked-array slice not supported"). A plain `o = x[0:1]` between two
        // frame-local arrays hits the identical wall, so lowering a slice here
        // would only move the failure later. Refused with its own message so it
        // does not read as a struct diagnostic.
        unsupported(E(175), "return of an unpacked-array slice is not supported");
    }
    const ir::Place rv = ret_var_ref(*fn_ctx_, l, b);
    // A static function's cell only stages the value (ret_var_ref).
    emit_agg_store(fn_ctx_->ret_static ? Dest::New : Dest::Existing, rv, fn_ctx_->ret_type, src, b, l);
    return rv;
}

} // namespace clotho::lower
