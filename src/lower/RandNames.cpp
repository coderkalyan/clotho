#include "lower/RandNames.h"

#include "lower/Lowerer.h"

#include <slang/ast/ValuePath.h>
#include <slang/ast/ASTVisitor.h>
#include <slang/ast/EvalContext.h>
#include <slang/ast/expressions/AssignmentExpressions.h>
#include <slang/ast/expressions/CallExpression.h>
#include <slang/ast/expressions/MiscExpressions.h>
#include <slang/ast/expressions/OperatorExpressions.h>
#include <slang/ast/expressions/SelectExpressions.h>
#include <slang/ast/symbols/ClassSymbols.h>
#include <slang/ast/symbols/MemberSymbols.h>
#include <slang/ast/symbols/SubroutineSymbols.h>
#include <slang/ast/symbols/VariableSymbols.h>
#include <slang/ast/types/AllTypes.h>

#include <algorithm>
#include <span>
#include <variant>
#include <vector>

namespace clotho::lower {
namespace {

using slang::ast::ClassPropertySymbol;
using slang::ast::Expression;
using slang::ast::ExpressionKind;
using slang::ast::Symbol;
using slang::ast::SymbolKind;

// A member, or the index of an element select.
using Step = std::variant<const Symbol*, const Expression*>;

// A variable as an expression spells it: its root, then what is selected from it. A null
// root is the caller's own object, so that `x` and `this.x` are one path.
struct Path {
    const Symbol*     root = nullptr;
    std::vector<Step> steps;
};

bool is_shared(const ClassPropertySymbol& prop) {
    return prop.lifetime == slang::ast::VariableLifetime::Static;
}

// The path of `e`, or nullopt where it is no variable: a call, or an index that may select
// something else each time it is evaluated, as one with a call that a constraint does not
// take or with an assignment.
std::optional<Path> path_of(const Expression& e) {
    switch (e.kind) {
        case ExpressionKind::NamedValue:
        case ExpressionKind::HierarchicalValue: {
            const Symbol* symbol = &e.as<slang::ast::ValueExpressionBase>().symbol;
            if (const auto* port = symbol->as_if<slang::ast::ModportPortSymbol>();
                port != nullptr && port->internalSymbol != nullptr) {
                symbol = port->internalSymbol;
            }
            if (const auto* prop = symbol->as_if<ClassPropertySymbol>(); prop != nullptr && !is_shared(*prop)) {
                return Path{ nullptr, { symbol } };
            }
            return Path{ slang::ast::ValuePath::isThisHandle(e) ? nullptr : symbol, {} };
        }
        case ExpressionKind::MemberAccess: {
            const auto& access = e.as<slang::ast::MemberAccessExpression>();
            if (const auto* prop = access.member.as_if<ClassPropertySymbol>(); prop != nullptr && is_shared(*prop)) {
                return Path{ prop, {} };
            }
            std::optional<Path> path = path_of(access.value());
            if (path) {
                path->steps.emplace_back(&access.member);
            }
            return path;
        }
        case ExpressionKind::ElementSelect: {
            const auto&         select = e.as<slang::ast::ElementSelectExpression>();
            std::optional<Path> path   = path_of(select.value());
            bool                calls  = false;
            auto                scan   = slang::ast::makeVisitor(
              [&](auto& v, const slang::ast::CallExpression& n) {
                  calls |= constraint_call(n) == ConstraintCall::Refused;
                  v.visitDefault(n);
              },
              [&](auto&, const slang::ast::AssignmentExpression&) { calls = true; },
              [&](auto& v, const slang::ast::UnaryExpression& n) {
                  calls |= slang::ast::OpInfo::isLValue(n.op);
                  v.visitDefault(n);
              });
            select.selector().visit(scan);
            if (!path || calls) {
                return std::nullopt;
            }
            path->steps.emplace_back(&select.selector());
            return path;
        }
        case ExpressionKind::Conversion: {
            const auto& conversion = e.as<slang::ast::ConversionExpression>();
            return conversion.isImplicit() ? path_of(conversion.operand()) : std::nullopt;
        }
        default:
            return std::nullopt;
    }
}

bool same_index(const Expression& a, const Expression& b, const Symbol& scope, bool whole);

// The variable that `e` is a name of, by itself or as a member of `this`, if it is one.
const Symbol* variable_of(const Expression& e) {
    if (e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue) {
        return &e.as<slang::ast::ValueExpressionBase>().symbol;
    }
    const auto* access = e.as_if<slang::ast::MemberAccessExpression>();
    return access != nullptr && slang::ast::ValuePath::isThisHandle(access->value()) ? &access->member : nullptr;
}

bool all_same(std::span<const Expression* const> a, std::span<const Expression* const> b, const Symbol& scope) {
    return std::ranges::equal(
      a, b, [&](const Expression* x, const Expression* y) { return same_index(*x, *y, scope, false); });
}

// Whether two indexes are shown to select one element. They have to be written alike, as
// isEquivalentTo says, with matching types at every level, save that a variable may be
// spelled with or without `this`. A constant is its value, of any type where it is the
// `whole` index.
bool same_index(const Expression& a, const Expression& b, const Symbol& scope, bool whole) {
    slang::ast::EvalContext    context(scope);
    const slang::ConstantValue x = a.eval(context);
    const slang::ConstantValue y = b.eval(context);
    if (x || y) {
        return x && y && (whole || a.type->isMatching(*b.type)) &&
               (x.isInteger() && y.isInteger() ? bool(x.integer() == y.integer()) : x == y);
    }
    if (!a.type->isMatching(*b.type)) {
        return false;
    }
    if (const Symbol* variable = variable_of(a)) {
        return variable == variable_of(b);
    }
    if (a.kind != b.kind) {
        return false;
    }
    const auto same = [&](const Expression& u, const Expression& v) { return same_index(u, v, scope, false); };
    switch (a.kind) {
        case ExpressionKind::Conversion:
            return same(a.as<slang::ast::ConversionExpression>().operand(),
                        b.as<slang::ast::ConversionExpression>().operand());
        case ExpressionKind::UnaryOp: {
            const auto& u = a.as<slang::ast::UnaryExpression>();
            const auto& v = b.as<slang::ast::UnaryExpression>();
            if (slang::ast::OpInfo::isLValue(u.op)) {
                break;
            }
            return u.op == v.op && same(u.operand(), v.operand());
        }
        case ExpressionKind::BinaryOp: {
            const auto& u = a.as<slang::ast::BinaryExpression>();
            const auto& v = b.as<slang::ast::BinaryExpression>();
            return u.op == v.op && same(u.left(), v.left()) && same(u.right(), v.right());
        }
        case ExpressionKind::Call: {
            const auto& u = a.as<slang::ast::CallExpression>();
            const auto& v = b.as<slang::ast::CallExpression>();
            // An iterator or a `with` clause is not taken apart.
            const auto plain = [](const slang::ast::CallExpression& call) {
                return call.isSystemCall() &&
                       std::holds_alternative<std::monostate>(std::get<1>(call.subroutine).extraInfo);
            };
            if (!plain(u) || !plain(v)) {
                break;
            }
            // Only a call that a constraint takes is one value for the same operands.
            return constraint_call(u) != ConstraintCall::Refused && u.getSubroutineName() == v.getSubroutineName() &&
                   all_same(u.arguments(), v.arguments(), scope);
        }
        case ExpressionKind::Concatenation:
            return all_same(a.as<slang::ast::ConcatenationExpression>().operands(),
                            b.as<slang::ast::ConcatenationExpression>().operands(),
                            scope);
        case ExpressionKind::Replication: {
            const auto& u = a.as<slang::ast::ReplicationExpression>();
            const auto& v = b.as<slang::ast::ReplicationExpression>();
            return same(u.count(), v.count()) && same(u.concat(), v.concat());
        }
        case ExpressionKind::ElementSelect: {
            const auto& u = a.as<slang::ast::ElementSelectExpression>();
            const auto& v = b.as<slang::ast::ElementSelectExpression>();
            return same(u.value(), v.value()) && same(u.selector(), v.selector());
        }
        case ExpressionKind::RangeSelect: {
            const auto& u = a.as<slang::ast::RangeSelectExpression>();
            const auto& v = b.as<slang::ast::RangeSelectExpression>();
            return u.getSelectionKind() == v.getSelectionKind() && same(u.value(), v.value()) &&
                   same(u.left(), v.left()) && same(u.right(), v.right());
        }
        case ExpressionKind::MemberAccess: {
            const auto& u = a.as<slang::ast::MemberAccessExpression>();
            const auto& v = b.as<slang::ast::MemberAccessExpression>();
            return &u.member == &v.member && same(u.value(), v.value());
        }
        case ExpressionKind::ConditionalOp: {
            const auto& u = a.as<slang::ast::ConditionalExpression>();
            const auto& v = b.as<slang::ast::ConditionalExpression>();
            if (u.conditions.size() != 1 || v.conditions.size() != 1 || u.conditions[0].pattern != nullptr ||
                v.conditions[0].pattern != nullptr) {
                break;
            }
            return same(*u.conditions[0].expr, *v.conditions[0].expr) && same(u.left(), v.left()) &&
                   same(u.right(), v.right());
        }
        default:
            break;
    }
    return a.isEquivalentTo(b);
}

bool starts_with(const Path& path, const Path& prefix, const Symbol& scope) {
    if (path.root != prefix.root || path.steps.size() < prefix.steps.size()) {
        return false;
    }
    return std::ranges::equal(
      std::span(path.steps).first(prefix.steps.size()), prefix.steps, [&](const Step& a, const Step& b) {
          if (a.index() != b.index()) {
              return false;
          }
          if (const auto* member = std::get_if<const Symbol*>(&a)) {
              return *member == std::get<const Symbol*>(b);
          }
          return same_index(*std::get<const Expression*>(a), *std::get<const Expression*>(b), scope, true);
      });
}

// The path of the object of an inline block in the caller, if its receiver has one.
std::optional<Path> receiver_path(const RandScope& scope) {
    return scope.receiver == nullptr ? std::optional(Path{}) : path_of(*scope.receiver);
}

enum class Under { No, Itself, Below };

// Where `e` is with respect to the object of an inline block.
Under under_object(const Expression& e, const RandScope& scope) {
    const std::optional<Path> path = path_of(e);
    if (!path) {
        return Under::No;
    }
    if (path->root == scope.object) {
        return path->steps.empty() ? Under::Itself : Under::Below;
    }
    const std::optional<Path> object = receiver_path(scope);
    if (!object || !starts_with(*path, *object, *scope.object)) {
        return Under::No;
    }
    return path->steps.size() == object->steps.size() ? Under::Itself : Under::Below;
}

} // namespace

ConstraintCall constraint_call(const slang::ast::CallExpression& call) {
    if (!call.isSystemCall()) {
        return ConstraintCall::Refused;
    }
    const std::string_view name = call.getSubroutineName();
    if (name == "$signed" || name == "$unsigned") {
        return ConstraintCall::Cast;
    }
    if (name == "$countones" || name == "$onehot" || name == "$onehot0") {
        return ConstraintCall::Count;
    }
    if (name == "size") {
        return ConstraintCall::Size;
    }
    if (Lowerer::is_query_sysfn(name)) {
        return ConstraintCall::Query;
    }
    return name == "$clog2" || Lowerer::is_pure_bitvec_sysfn(name) ? ConstraintCall::State : ConstraintCall::Refused;
}

std::optional<const Expression*> block_object(const Symbol& symbol) {
    const auto* variable = symbol.as_if<slang::ast::VariableSymbol>();
    if (variable == nullptr || !variable->flags.has(slang::ast::VariableFlags::RandomizeObject)) {
        return std::nullopt;
    }
    return variable->getInitializer();
}

PropertyName property_name(const ClassPropertySymbol& symbol, const RandScope& scope) {
    // A static property is one variable under whatever name. A bare name of the caller's
    // is the object's only where the object is the caller's own.
    bool own = !scope.inlined;
    if (!own && class_has(*scope.cls, symbol)) {
        const std::optional<Path> object = receiver_path(scope);
        own = is_shared(symbol) || (object && object->root == nullptr && object->steps.empty());
    }
    return { &symbol, own ? NameReach::Own : NameReach::Other };
}

std::optional<PropertyName> property_name(const Expression& e, const RandScope& scope) {
    if (const auto* named = e.as_if<slang::ast::NamedValueExpression>()) {
        const auto* prop = named->symbol.as_if<ClassPropertySymbol>();
        return prop != nullptr ? std::optional(property_name(*prop, scope)) : std::nullopt;
    }
    const auto* access = e.as_if<slang::ast::MemberAccessExpression>();
    const auto* prop   = access != nullptr ? access->member.as_if<ClassPropertySymbol>() : nullptr;
    if (prop == nullptr) {
        return std::nullopt;
    }
    if (!scope.inlined) {
        const auto* value = access->value().as_if<slang::ast::NamedValueExpression>();
        const bool  own   = value != nullptr && &value->symbol == scope.object;
        return PropertyName{ prop, own ? NameReach::Own : NameReach::Handle };
    }
    if (is_shared(*prop) && class_has(*scope.cls, *prop)) {
        return PropertyName{ prop, NameReach::Own };
    }
    switch (under_object(access->value(), scope)) {
        case Under::Itself:
            return PropertyName{ prop, NameReach::Own };
        case Under::Below:
            return PropertyName{ prop, NameReach::Handle };
        case Under::No:
            break;
    }
    return PropertyName{ prop, NameReach::Other };
}

bool is_block_object(const Expression& e, const RandScope& scope) {
    if (!scope.inlined) {
        return false;
    }
    if (const auto* named = e.as_if<slang::ast::NamedValueExpression>(); named && &named->symbol == scope.object) {
        return true;
    }
    return scope.receiver != nullptr && under_object(e, scope) == Under::Itself;
}

} // namespace clotho::lower
