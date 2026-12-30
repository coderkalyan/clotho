#include "lower/RandNames.h"

#include "lower/Lowerer.h"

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
    bool              cut = false; // the expression goes on past `steps`
};

bool is_shared(const ClassPropertySymbol& prop) {
    return prop.lifetime == slang::ast::VariableLifetime::Static;
}

bool is_this_variable(const Symbol& symbol) {
    const slang::ast::Scope* scope = symbol.getParentScope();
    if (scope == nullptr) {
        return false;
    }
    const auto* sub = scope->asSymbol().as_if<slang::ast::SubroutineSymbol>();
    return sub != nullptr && sub->thisVar == &symbol;
}

// The path of `e` as far as it can be followed, or nullopt where `e` begins with no
// variable. It is cut before an index that may select something else each time it is
// evaluated: one with a call that is refused, or with an assignment.
std::optional<Path> spelled(const Expression& e) {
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
            return Path{ is_this_variable(*symbol) ? nullptr : symbol, {} };
        }
        case ExpressionKind::MemberAccess: {
            const auto& access = e.as<slang::ast::MemberAccessExpression>();
            if (const auto* prop = access.member.as_if<ClassPropertySymbol>(); prop != nullptr && is_shared(*prop)) {
                return Path{ prop, {} };
            }
            std::optional<Path> path = spelled(access.value());
            if (path && !path->cut) {
                path->steps.emplace_back(&access.member);
            }
            return path;
        }
        case ExpressionKind::ElementSelect: {
            const auto&         select = e.as<slang::ast::ElementSelectExpression>();
            std::optional<Path> path   = spelled(select.value());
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
            if (!path || path->cut) {
                return path;
            }
            if (calls) {
                path->cut = true;
                return path;
            }
            path->steps.emplace_back(&select.selector());
            return path;
        }
        case ExpressionKind::Conversion: {
            const auto& conversion = e.as<slang::ast::ConversionExpression>();
            return conversion.isImplicit() ? spelled(conversion.operand()) : std::nullopt;
        }
        default:
            return std::nullopt;
    }
}

// The path of `e`, or nullopt where it cannot be followed to its end.
std::optional<Path> path_of(const Expression& e) {
    std::optional<Path> path = spelled(e);
    return path && !path->cut ? path : std::nullopt;
}

bool starts_with(const Path& path, const Path& prefix, const Symbol& scope);

// Whether two indexes select one element: constants of one value, one variable, or one
// operator on such operands; anything else where the two are written alike.
bool same_index(const Expression& a, const Expression& b, const Symbol& scope) {
    slang::ast::EvalContext    context(scope);
    const slang::ConstantValue x = a.eval(context);
    const slang::ConstantValue y = b.eval(context);
    if (x || y) {
        // Constants of one value, whatever their type: integers of any width among them.
        return x && y && (x.isInteger() && y.isInteger() ? bool(x.integer() == y.integer()) : x == y);
    }
    // A variable is one however it is spelled, as `k` and `this.k` are.
    if (const std::optional<Path> p = path_of(a), q = path_of(b); p && q) {
        return p->steps.size() == q->steps.size() && starts_with(*p, *q, scope);
    }
    if (a.kind != b.kind) {
        return false;
    }
    switch (a.kind) {
        case ExpressionKind::Conversion:
            return a.type->isMatching(*b.type) && same_index(a.as<slang::ast::ConversionExpression>().operand(),
                                                             b.as<slang::ast::ConversionExpression>().operand(),
                                                             scope);
        case ExpressionKind::UnaryOp: {
            const auto& u = a.as<slang::ast::UnaryExpression>();
            const auto& v = b.as<slang::ast::UnaryExpression>();
            return u.op == v.op && !slang::ast::OpInfo::isLValue(u.op) && same_index(u.operand(), v.operand(), scope);
        }
        case ExpressionKind::BinaryOp: {
            const auto& u = a.as<slang::ast::BinaryExpression>();
            const auto& v = b.as<slang::ast::BinaryExpression>();
            return u.op == v.op && same_index(u.left(), v.left(), scope) && same_index(u.right(), v.right(), scope);
        }
        default:
            return a.isEquivalentTo(b);
    }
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
          return same_index(*std::get<const Expression*>(a), *std::get<const Expression*>(b), scope);
      });
}

// The path of the object of an inline block in the caller, if its receiver has one.
std::optional<Path> receiver_path(const RandScope& scope) {
    return scope.receiver == nullptr ? std::optional(Path{}) : path_of(*scope.receiver);
}

enum class Under { No, Itself, Below, Unknown };

// Where `e` is with respect to the object of an inline block.
Under under_object(const Expression& e, const RandScope& scope) {
    const std::optional<Path> path = spelled(e);
    if (!path) {
        return Under::No;
    }
    if (path->root == scope.object) {
        return path->steps.empty() ? Under::Itself : Under::Below;
    }
    if (path->cut) {
        // It may be the receiver where it agrees with it as far as both can be followed.
        std::optional<Path> object = scope.receiver == nullptr ? std::optional(Path{}) : spelled(*scope.receiver);
        if (!object) {
            return Under::No;
        }
        Path known = *path;
        known.steps.resize(std::min(known.steps.size(), object->steps.size()));
        object->steps.resize(known.steps.size());
        return starts_with(known, *object, *scope.object) ? Under::Unknown : Under::No;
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
        case Under::Unknown:
            return PropertyName{ prop, NameReach::Unknown };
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
