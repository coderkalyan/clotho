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

// Whether `call` gives the same value wherever in the statement it is evaluated: a system
// function of the values or the sizes of its arguments.
bool repeats(const slang::ast::CallExpression& call) {
    if (!call.isSystemCall()) {
        return false;
    }
    const std::string_view name = call.getSubroutineName();
    return name == "size" || name == "$clog2" || Lowerer::is_query_sysfn(name) || Lowerer::is_pure_bitvec_sysfn(name);
}

// The path of `e`, or nullopt where it is no variable: a call, or an index that can
// select something else each time it is evaluated.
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
            return Path{ is_this_variable(*symbol) ? nullptr : symbol, {} };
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
                  calls |= !repeats(n);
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

// Whether two indexes select one element: constants of one value, or expressions that are
// written alike.
bool same_index(const Expression& a, const Expression& b, const Symbol& scope) {
    slang::ast::EvalContext    context(scope);
    const slang::ConstantValue x = a.eval(context);
    const slang::ConstantValue y = b.eval(context);
    if (x || y) {
        // Constants of one value, whatever their type: integers of any width among them.
        return x && y && (x.isInteger() && y.isInteger() ? bool(x.integer() == y.integer()) : x == y);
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
          return same_index(*std::get<const Expression*>(a), *std::get<const Expression*>(b), scope);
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

// Whether the object of an inline block has `prop`, as its own class or a base declares it.
bool declared_in_class(const ClassPropertySymbol& prop, const RandScope& scope) {
    const slang::ast::Symbol& owner = prop.getParentScope()->asSymbol();
    for (const slang::ast::Type* at = scope.cls; at != nullptr;) {
        const auto& cls = at->getCanonicalType().as<slang::ast::ClassType>();
        if (static_cast<const Symbol*>(&cls) == &owner) {
            return true;
        }
        at = cls.getBaseClass();
    }
    return false;
}

} // namespace

PropertyName property_name(const ClassPropertySymbol& symbol, const RandScope& scope) {
    // A static property is one variable under whatever name. A bare name of the caller's
    // is the object's only where the object is the caller's own.
    bool own = !scope.inlined;
    if (!own && declared_in_class(symbol, scope)) {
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
    if (is_shared(*prop) && declared_in_class(*prop, scope)) {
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
