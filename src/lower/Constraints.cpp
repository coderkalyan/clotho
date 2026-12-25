// Constraint blocks (LRM 18.5): the model of a class, and the code of one solve.
//
// This file alone calls crv::Builder. A class with constraint blocks has one model, of the
// blocks of its whole chain: its variables are the `rand` variables that a constraint reads,
// and its inputs stand for the largest subexpressions without random variables, which the
// generated code evaluates in each call, each in an `attempt` region of its own. A fault in
// one, or an x or z bit in its value, leaves the input without a value (LRM 18.5.12, 18.3).
//
// An expression is translated through ordinary lowering: it is lowered into a scratch
// builder in which the random variables are stand-ins, and the HIR that gives is turned
// into nodes of the model. Widths, signs and conversions are therefore decided where those
// of any other expression are.

#include "lower/Lowerer.h"

#include <crv.hpp>

#include <slang/ast/Constraints.h>

namespace clotho::lower {

namespace {

// Local slots from here on are the stand-ins of the scratch builder. Nothing emits them.
constexpr uint32_t kStandIn = 1u << 30;

void put_u32(std::string& out, uint32_t v) {
    for (int k = 0; k < 4; ++k) {
        out.push_back(static_cast<char>((v >> (8 * k)) & 0xff));
    }
}

void put_u64(std::string& out, uint64_t v) {
    put_u32(out, static_cast<uint32_t>(v));
    put_u32(out, static_cast<uint32_t>(v >> 32));
}

void put_name(std::string& out, std::string_view name) {
    out.append(name);
    out.push_back('\0');
}

} // namespace

// The blocks of the chain of `clt`, the base's first: one for each name, the declaration of
// the most derived class that has the name (LRM 18.5.2). A name keeps the position that its
// first declaration gave it, so the positions of a base hold in every class derived from it.
std::vector<const slang::ast::ConstraintBlockSymbol*> Lowerer::constraint_blocks(const slang::ast::ClassType& clt) {
    std::vector<const slang::ast::ClassType*> chain;
    for (const slang::ast::ClassType* k = &clt; k != nullptr; k = base_class_of(*k)) {
        chain.push_back(k);
    }
    std::vector<const slang::ast::ConstraintBlockSymbol*> blocks;
    ankerl::unordered_dense::map<std::string_view, size_t> at;
    for (auto k = chain.rbegin(); k != chain.rend(); ++k) {
        for (const slang::ast::Symbol& member : (*k)->members()) {
            const slang::ast::Symbol* sym = &member;
            while (sym->kind == SymbolKind::TransparentMember) {
                sym = &sym->as<slang::ast::TransparentMemberSymbol>().wrapped;
            }
            const auto* block = sym->as_if<slang::ast::ConstraintBlockSymbol>();
            // A class's own members only: an inherited one is wrapped as a member too.
            if (block == nullptr || block->getParentScope() != static_cast<const slang::ast::Scope*>(*k)) {
                continue;
            }
            const auto [it, fresh] = at.try_emplace(block->name, blocks.size());
            if (fresh) {
                blocks.push_back(block);
            } else {
                blocks[it->second] = block;
            }
        }
    }
    return blocks;
}

// Translates the constraints of one class into a model, emitting into `out` the code that
// gives the inputs their values.
class ConstraintBuilder final : public ConstraintScope {
public:
    // A node of the model and its width.
    struct Term {
        crv::Expr expr;
        uint32_t  width;
    };

    ConstraintBuilder(Lowerer& lowerer, const std::vector<Lowerer::RandProp>& props, hir::Builder& out)
      : l_(lowerer)
      , props_(props)
      , out_(out)
      , scratch_builder_(lowerer.module_) {
        scratch = &scratch_builder_;
        vars.resize(props.size());
        for (uint32_t k = 0; k < props.size(); ++k) {
            prop_index_.emplace(props[k].sym, k);
        }
    }

    // The variable of each random variable that some constraint reads.
    std::vector<std::optional<crv::Variable>> vars;

    void block(const slang::ast::ConstraintBlockSymbol& block) {
        const crv::BlockId id = model_.block();
        ++blocks_;
        const slang::ast::Constraint& body = block.getConstraints();
        // A block without a body, a `pure` one or an unfinished prototype, is empty
        // (LRM 18.5.1).
        if (!body.bad()) {
            items(body, id, block.name);
        }
    }

    // The bytes that the CrvSolve instruction holds (crv_model_global reads them).
    std::string finish(std::string_view class_name) {
        crv::Finished finished = model_.finish();
        if (!finished.model) {
            l_.internal_error("internal: the model of a class's constraints: " + finished.error);
        }
        std::string out;
        put_u32(out, static_cast<uint32_t>(finished.model->size()));
        out.append(reinterpret_cast<const char*>(finished.model->data()), finished.model->size());
        put_u32(out, variables_);
        put_u32(out, blocks_);
        put_name(out, class_name);
        put_u32(out, static_cast<uint32_t>(constraints_.size()));
        for (const auto& [span, name] : constraints_) {
            put_u64(out, static_cast<uint64_t>(span.start));
            put_u64(out, static_cast<uint64_t>(span.end));
            put_name(out, name);
        }
        return out;
    }

    std::optional<ir::Index> input(const Expression& e, hir::Builder& b) override {
        if (&b != scratch || !e.type->isIntegral() || reads_random(e) || l_.fold_const(e, Lowerer::Fold::Runtime)) {
            return std::nullopt;
        }
        const uint32_t      width = e.type->getBitWidth();
        const bool          four  = e.type->isFourState();
        const ir::SourceLoc l     = l_.loc(e);
        const Term          term{ variable(width, e).expr, width };
        emit_input(e, variables_ - 1);
        return stand_in(term, l_.make_int_type(width, four), l);
    }

    std::optional<ir::Place> variable_place(const slang::ast::ValueSymbol& vs, hir::Builder& b) override {
        const auto it = prop_index_.find(&vs);
        if (&b != scratch || it == prop_index_.end()) {
            return std::nullopt;
        }
        const uint32_t          k  = it->second;
        const slang::ast::Type& ty = vs.getType().getCanonicalType();
        if (!ty.isIntegral()) {
            refuse(vs, "a constraint on a rand array is not supported");
        }
        if (props_[k].cyclic) {
            refuse(vs, "a constraint on a randc variable is not supported");
        }
        if (!vars[k]) {
            const uint32_t width = ty.getBitWidth();
            check_width(width, vs);
            if (const auto* et = ty.as_if<slang::ast::EnumType>()) {
                std::vector<crv::Range> values;
                for (const slang::SVInt& v : l_.rand_enum_values(*et)) {
                    const uint64_t bits = *v.getRawPtr() & mask(width);
                    values.push_back({ bits, bits });
                }
                vars[k] = model_.variable_in(width, values);
            } else {
                vars[k] = model_.variable(width);
            }
            ++variables_;
        }
        const auto local = kStandIn + static_cast<uint32_t>(standins_.size());
        standins_.push_back(Term{ vars[k]->expr, ty.getBitWidth() });
        return scratch->local(local, l_.lower_type(vs.getType()), to_source_loc(vs.location));
    }

private:
    static uint64_t mask(uint32_t width) {
        return width >= 64 ? ~uint64_t{ 0 } : (uint64_t{ 1 } << width) - 1;
    }

    template<class Node>
    [[noreturn]] void refuse(const Node& node, std::string why) {
        if constexpr (std::is_base_of_v<slang::ast::Symbol, Node>) {
            l_.cur_range_ = slang::SourceRange{ node.location, node.location + node.name.size() };
        } else {
            l_.cur_range_ = node.sourceRange;
        }
        l_.unsupported(std::move(why));
    }

    template<class Node>
    void check_width(uint32_t width, const Node& node) {
        if (width > 64) {
            refuse(node, "a constraint over a vector wider than 64 bits is not supported");
        }
    }

    template<class Node>
    crv::Variable variable(uint32_t width, const Node& node) {
        check_width(width, node);
        ++variables_;
        return model_.variable(width);
    }

    ir::Index stand_in(Term term, ir::Ref type, ir::SourceLoc l) {
        const auto local = kStandIn + static_cast<uint32_t>(standins_.size());
        standins_.push_back(term);
        return scratch->load(scratch->local(local, type, l), l);
    }

    ir::Index word(uint64_t v, ir::SourceLoc l) {
        return out_.constant(l_.module_.pool.put_int(l_.make_int_type(64, false), v), l);
    }

    // attempt { v = e; if (v has no x or z bit) put(number, v) }
    void emit_input(const Expression& e, uint32_t number) {
        const ir::SourceLoc l = l_.loc(e);
        out_.open_region();
        ir::Index           v = l_.lower_expr(e, out_);
        const ir::ValueType t = out_.type_of(v);
        const auto          put = [&] {
            const ir::Index bits = out_.convert(v, l_.make_int_type(64, false), false, l);
            const std::array<ir::Operand, 2> args{ word(number, l), bits };
            out_.rand_ctl(ir::RandOp::CrvPut, args, l);
        };
        if (t.four_state) {
            const ir::Index unknown = out_.unary(hir::Inst::Tag::IsUnknown, v, l);
            out_.open_region();
            v = out_.to_two(v, l_.make_int_type(t.width, false), l);
            put();
            const ir::ExtraSlice known = out_.close_region();
            out_.open_region();
            const ir::ExtraSlice none = out_.close_region();
            out_.cond(out_.unary(hir::Inst::Tag::Lnot, unknown, l), known, none, l);
        } else {
            put();
        }
        out_.attempt(out_.close_region(), l);
    }

    // Whether `e` reads a random variable of the object.
    bool reads_random(const Expression& e) {
        bool found = false;
        auto scan  = slang::ast::makeVisitor(
          [&](auto&, const slang::ast::NamedValueExpression& n) { found |= prop_index_.contains(&n.symbol); },
          [&](auto& v, const slang::ast::MemberAccessExpression& m) {
              if (const auto* base = m.value().template as_if<slang::ast::NamedValueExpression>()) {
                  found |= base->symbol.name == "this" && prop_index_.contains(&m.member);
                  if (prop_index_.contains(&base->symbol) && base->type->isClass()) {
                      refuse(m, "a constraint that reads a random variable through a rand handle is not supported");
                  }
              }
              v.visitDefault(m);
          },
          [&](auto& v, const slang::ast::CallExpression& c) {
              refuse(c, "a function call in a constraint is not supported");
              v.visitDefault(c);
          });
        e.visit(scan);
        return found;
    }

    void items(const slang::ast::Constraint& c, crv::BlockId block, std::string_view name) {
        using slang::ast::ConstraintKind;
        const auto range = [&] { return c.syntax != nullptr ? c.syntax->sourceRange() : slang::SourceRange{}; };
        switch (c.kind) {
            case ConstraintKind::List:
                for (const slang::ast::Constraint* item : c.as<slang::ast::ConstraintList>().list) {
                    items(*item, block, name);
                }
                return;
            case ConstraintKind::Expression: {
                const auto& ec = c.as<slang::ast::ExpressionConstraint>();
                if (ec.isSoft) {
                    l_.cur_range_ = range();
                    l_.unsupported("soft constraints are not supported");
                }
                const Term t = truth(term(ec.expr), ec.expr);
                (void)model_.constraint(block, t.expr);
                constraints_.emplace_back(to_source_span(c.syntax != nullptr ? range() : ec.expr.sourceRange), name);
                return;
            }
            default:
                l_.cur_range_ = range();
                l_.unsupported("this form of constraint is not supported");
        }
    }

    Term truth(Term t, const Expression& e) {
        if (t.width == 1) {
            return t;
        }
        check_width(t.width, e);
        return { model_.not_equal(t.expr, model_.constant(t.width, 0)), 1 };
    }

    // The node of an expression of a constraint.
    Term term(const Expression& e) {
        if (e.kind == ExpressionKind::BinaryOp) {
            const auto&                        bin = e.as<slang::ast::BinaryExpression>();
            const slang::ast::BinaryOperator op  = bin.op;
            using slang::ast::BinaryOperator;
            if (op == BinaryOperator::LogicalAnd || op == BinaryOperator::LogicalOr ||
                op == BinaryOperator::LogicalImplication || op == BinaryOperator::LogicalEquivalence) {
                const Term x = truth(term(bin.left()), bin.left());
                const Term y = truth(term(bin.right()), bin.right());
                switch (op) {
                    case BinaryOperator::LogicalAnd:
                        return { model_.logical_and(x.expr, y.expr), 1 };
                    case BinaryOperator::LogicalOr:
                        return { model_.logical_or(x.expr, y.expr), 1 };
                    case BinaryOperator::LogicalImplication:
                        return { model_.implies(x.expr, y.expr), 1 };
                    default:
                        return { model_.equivalent(x.expr, y.expr), 1 };
                }
            }
        }
        if (e.kind == ExpressionKind::UnaryOp &&
            e.as<slang::ast::UnaryExpression>().op == slang::ast::UnaryOperator::LogicalNot) {
            const Expression& operand = e.as<slang::ast::UnaryExpression>().operand();
            return { model_.logical_not(truth(term(operand), operand).expr), 1 };
        }
        if (e.type == nullptr || !e.type->isIntegral()) {
            refuse(e, "a constraint over a value that is not integral is not supported");
        }
        if (!reads_random(e) && !l_.fold_const(e, Lowerer::Fold::Runtime)) {
            const uint32_t width = e.type->getBitWidth();
            const Term     t{ variable(width, e).expr, width };
            emit_input(e, variables_ - 1);
            return t;
        }
        const Lowerer::Restore<ConstraintScope*> scope(l_.constraint_scope_, this);
        const ir::Index                          root = l_.lower_expr(e, *scratch);
        return translate(root, e);
    }

    // The node of one instruction of the scratch builder.
    Term translate(ir::Index i, const Expression& at) {
        using T                      = hir::Inst::Tag;
        const T              tag     = scratch->tag(i);
        const ir::InstPayload payload = scratch->payload(i);
        if (tag == T::Load) {
            const ir::Index place = payload.unary;
            if (scratch->tag(place) == T::Local && scratch->payload(place).local.index >= kStandIn) {
                return standins_[scratch->payload(place).local.index - kStandIn];
            }
            refuse(at, "this expression is not supported in a constraint");
        }
        const uint32_t width = scratch->type_of(i).width;
        check_width(width, at);
        const auto lhs = [&] { return translate(payload.binary.l, at).expr; };
        const auto rhs = [&] { return translate(payload.binary.r, at).expr; };
        switch (tag) {
            case T::Constant: {
                const std::span<const uint8_t> bytes = l_.module_.pool.bytes(payload.ref);
                uint64_t                       value = 0;
                for (uint32_t k = 0; k < (width + 7) / 8; ++k) {
                    value |= static_cast<uint64_t>(bytes[k]) << (8 * k);
                }
                return { model_.constant(width, value & mask(width)), width };
            }
            case T::Add:
                return { model_.add(lhs(), rhs()), width };
            case T::Sub:
                return { model_.subtract(lhs(), rhs()), width };
            case T::Mul:
                return { model_.multiply(lhs(), rhs()), width };
            case T::UDiv:
                return { model_.divide_unsigned(lhs(), rhs()), width };
            case T::SDiv:
                return { model_.divide_signed(lhs(), rhs()), width };
            case T::UMod:
                return { model_.remainder_unsigned(lhs(), rhs()), width };
            case T::SMod:
                return { model_.remainder_signed(lhs(), rhs()), width };
            case T::Band:
                return { model_.and_(lhs(), rhs()), width };
            case T::Bor:
                return { model_.or_(lhs(), rhs()), width };
            case T::Bxor:
                return { model_.xor_(lhs(), rhs()), width };
            case T::Bxnor:
                return { model_.not_(model_.xor_(lhs(), rhs())), width };
            case T::Bnot:
                return { model_.not_(translate(payload.unary, at).expr), width };
            case T::Sll:
                return { model_.shift_left(lhs(), rhs()), width };
            case T::Srl:
                return { model_.shift_right(lhs(), rhs()), width };
            case T::Sra:
                return { model_.shift_right_signed(lhs(), rhs()), width };
            case T::Eq:
                return { model_.equal(lhs(), rhs()), 1 };
            case T::Ne:
                return { model_.not_equal(lhs(), rhs()), 1 };
            case T::ULt:
                return { model_.less(lhs(), rhs()), 1 };
            case T::ULe:
                return { model_.less_equal(lhs(), rhs()), 1 };
            case T::UGt: {
                const crv::Expr x = lhs();
                return { model_.less(rhs(), x), 1 };
            }
            case T::UGe: {
                const crv::Expr x = lhs();
                return { model_.less_equal(rhs(), x), 1 };
            }
            case T::SLt:
                return { model_.less_signed(lhs(), rhs()), 1 };
            case T::SLe:
                return { model_.less_equal_signed(lhs(), rhs()), 1 };
            case T::SGt: {
                const crv::Expr x = lhs();
                return { model_.less_signed(rhs(), x), 1 };
            }
            case T::SGe: {
                const crv::Expr x = lhs();
                return { model_.less_equal_signed(rhs(), x), 1 };
            }
            case T::Land:
            case T::Lor: {
                const Term x = truth(translate(payload.binary.l, at), at);
                const Term y = truth(translate(payload.binary.r, at), at);
                return { tag == T::Land ? model_.logical_and(x.expr, y.expr) : model_.logical_or(x.expr, y.expr), 1 };
            }
            case T::Lnot:
                return { model_.logical_not(truth(translate(payload.unary, at), at).expr), 1 };
            case T::ZExt:
            case T::SExt:
            case T::Trunc:
            case T::ToTwo:
            case T::ToFour: {
                const Term     x  = translate(payload.op_type.op, at);
                const uint32_t to = width;
                if (to == x.width) {
                    return x;
                }
                if (to < x.width) {
                    return { model_.truncate(x.expr, to), to };
                }
                return { tag == T::SExt ? model_.sign_extend(x.expr, to) : model_.zero_extend(x.expr, to), to };
            }
            default:
                refuse(at, "this expression is not supported in a constraint");
        }
    }

    Lowerer&                               l_;
    const std::vector<Lowerer::RandProp>&  props_;
    hir::Builder&                          out_;
    hir::Builder                           scratch_builder_;
    crv::Builder                           model_;
    ankerl::unordered_dense::map<const slang::ast::Symbol*, uint32_t> prop_index_;
    std::vector<Term>                      standins_;
    // The source extent and block name of each constraint, in the order they were made.
    std::vector<std::pair<ir::SourceSpan, std::string_view>> constraints_;
    uint32_t                                                 variables_ = 0;
    uint32_t                                                 blocks_    = 0;
};

// One solve of the constraints of `clt` for the object in `body`: give the values of this
// call to the runtime and solve. `active` says whether a random variable is random in this
// call (LRM 18.8, 18.11).
Lowerer::ConstraintSolve Lowerer::emit_constraint_solve(const slang::ast::ClassType&   clt,
                                                        const ClassRand&               rd,
                                                        ir::Place                      body,
                                                        ir::Ref                        class_ref,
                                                        ir::Index                      session,
                                                        const std::function<ir::Index(const RandProp&)>& active,
                                                        hir::Builder&                  b) {
    const ir::SourceLoc l   = to_source_loc(clt.location);
    const ir::Ref       u64 = make_int_type(64, false);
    const auto          word = [&](uint64_t v) { return b.constant(module_.pool.put_int(u64, v), l); };
    for (const slang::ast::ConstraintBlockSymbol* block : rd.blocks) {
        if (block->thisVar != nullptr) {
            fn_ctx_->localmap.emplace(block->thisVar, 0);
        }
    }
    b.rand_ctl(ir::RandOp::CrvBegin, {}, l);
    ConstraintBuilder model(*this, rd.props, b);
    for (const slang::ast::ConstraintBlockSymbol* block : rd.blocks) {
        const DeclScope decl(*this, static_cast<const slang::ast::Scope*>(block));
        model.block(*block);
    }
    ConstraintSolve solve;
    solve.variables.resize(rd.props.size());
    for (size_t k = 0; k < rd.props.size(); ++k) {
        if (!model.vars[k]) {
            continue;
        }
        const RandProp& p       = rd.props[k];
        const uint32_t  number  = model.vars[k]->index;
        solve.variables[k]      = number;
        const RandPlaces places = rand_places(p, rd, body, class_ref, b, l);
        const ir::Index  on     = active(p);
        b.open_region();
        const std::array<ir::Operand, 1> random{ word(number) };
        b.rand_ctl(ir::RandOp::CrvRandom, random, l);
        const ir::ExtraSlice chosen = b.close_region();
        b.open_region();
        const ir::Index     value = b.load(places.value, l);
        const ir::ValueType t     = b.type_of(value);
        const auto          put   = [&](ir::Index v) {
            const std::array<ir::Operand, 2> args{ word(number), b.convert(v, u64, false, l) };
            b.rand_ctl(ir::RandOp::CrvPut, args, l);
        };
        if (t.four_state) {
            const ir::Index unknown = b.unary(hir::Inst::Tag::IsUnknown, value, l);
            b.open_region();
            put(b.to_two(value, make_int_type(t.width, false), l));
            const ir::ExtraSlice known = b.close_region();
            b.open_region();
            const ir::ExtraSlice none = b.close_region();
            b.cond(b.unary(hir::Inst::Tag::Lnot, unknown, l), known, none, l);
        } else {
            put(value);
        }
        const ir::ExtraSlice given = b.close_region();
        b.cond(b.binary(hir::Inst::Tag::Ne, on, word(0), l), chosen, given, l);
    }
    for (size_t k = 0; k < rd.blocks.size(); ++k) {
        const std::array<ir::Operand, 2> args{ word(k), word(1) };
        b.rand_ctl(ir::RandOp::CrvEnable, args, l);
    }
    const std::array<ir::Operand, 2> args{ session, b.member_select(body, rd.rng_field, class_ref, l) };
    solve.ok = b.crv_solve(args, model.finish(clt.name), u64, l);
    return solve;
}

} // namespace clotho::lower
