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

// Whether a path begins with `prefix`: certainly, or only where the values of some of its
// indexes are equal when the call runs.
enum class Match { No, IfIndexes, Yes };

// Two indexes that the code does not show to be equal, nor to be different constants, and
// whose values the run can compare.
bool may_be_equal(const Expression& a, const Expression& b, const Symbol& scope) {
    const auto comparable = [](const Expression& e) { return e.type->isIntegral() || e.type->isString() || e.type->isUnbounded(); };
    slang::ast::EvalContext context(scope);
    return comparable(a) && comparable(b) && !(a.eval(context) && b.eval(context));
}

Match match(const Path& path, const Path& prefix, const Symbol& scope) {
    if (path.root != prefix.root || path.steps.size() < prefix.steps.size()) {
        return Match::No;
    }
    Match found = Match::Yes;
    for (size_t k = 0; k < prefix.steps.size(); ++k) {
        const Step& a = path.steps[k];
        const Step& b = prefix.steps[k];
        if (a.index() != b.index()) {
            return Match::No;
        }
        if (const auto* member = std::get_if<const Symbol*>(&a)) {
            if (*member != std::get<const Symbol*>(b)) {
                return Match::No;
            }
            continue;
        }
        const Expression& x = *std::get<const Expression*>(a);
        const Expression& y = *std::get<const Expression*>(b);
        if (!same_index(x, y, scope, true)) {
            if (!may_be_equal(x, y, scope)) {
                return Match::No;
            }
            found = Match::IfIndexes;
        }
    }
    return found;
}

bool starts_with(const Path& path, const Path& prefix, const Symbol& scope) {
    return match(path, prefix, scope) == Match::Yes;
}

// Whether the path goes through a handle, which can be another name of what some other
// path reaches.
bool through_handle(const Path& path) {
    // A property as the first step of the caller's own object is reached through no handle.
    for (size_t k = path.root == nullptr ? 1 : 0; k < path.steps.size(); ++k) {
        const auto* member = std::get_if<const Symbol*>(&path.steps[k]);
        if (member != nullptr && (*member)->kind == SymbolKind::ClassProperty) {
            return true;
        }
    }
    return false;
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
    if (scope.call != nullptr) {
        return { &symbol, NameReach::Other };
    }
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
    if (scope.call != nullptr) {
        return PropertyName{ prop, NameReach::Other };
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

namespace {

std::optional<size_t> argument_at(const Expression& e, const RandScope& scope);

// Whether an index on the path reads an argument, which no index of an argument may (18.4).
bool indexed_by_argument(const Path& path, const RandScope& scope) {
    for (const Step& step : path.steps) {
        const auto* index = std::get_if<const Expression*>(&step);
        if (index == nullptr) {
            continue;
        }
        bool reads = false;
        auto scan  = slang::ast::makeVisitor([&](auto& v, const std::derived_from<Expression> auto& n) {
            reads |= argument_at(n, scope).has_value();
            v.visitDefault(n);
        });
        (*index)->visit(scan);
        if (reads) {
            return true;
        }
    }
    return false;
}

} // namespace

namespace {

// The arguments that `e`, as a whole, is or may be, of the kind `wanted`.
void arguments_at(const Expression& e, const RandScope& scope, Match wanted, auto&& found) {
    // A converted argument is a value of its own, though an index spelled with one selects
    // what the argument does.
    if (e.kind == ExpressionKind::Conversion) {
        return;
    }
    const std::optional<Path> path = path_of(e);
    if (!path || (wanted == Match::IfIndexes && through_handle(*path))) {
        return;
    }
    for (size_t k = 0; k < scope.arguments.size(); ++k) {
        const std::optional<Path> argument = path_of(*scope.arguments[k]);
        if (argument && path->steps.size() == argument->steps.size() &&
            match(*path, *argument, *scope.call) == wanted && !indexed_by_argument(*path, scope)) {
            found(k, *path, *argument);
        }
    }
}

std::optional<size_t> argument_at(const Expression& e, const RandScope& scope) {
    std::optional<size_t> first;
    arguments_at(e, scope, Match::Yes, [&](size_t k, const auto&...) { first = first.value_or(k); });
    return first;
}

// The arguments that `e` is in or is, of the kind `wanted`, the outermost first.
std::vector<ArgumentName> arguments_around(const Expression& e, const RandScope& scope, Match wanted) {
    std::vector<const Expression*>                          chain{ &e };
    std::vector<const slang::ast::ElementSelectExpression*> selects;
    while (const auto* select = chain.back()->as_if<slang::ast::ElementSelectExpression>()) {
        if (!select->value().type->isUnpackedArray()) {
            break;
        }
        selects.push_back(select);
        chain.push_back(&select->value());
    }
    std::ranges::reverse(selects);
    std::ranges::reverse(chain);
    std::vector<ArgumentName> found;
    for (size_t k = 0; k < chain.size(); ++k) {
        arguments_at(*chain[k], scope, wanted, [&](size_t argument, const Path& path, const Path& of) {
            ArgumentName& name = found.emplace_back(ArgumentName{
              argument, chain[k], { selects.begin() + static_cast<std::ptrdiff_t>(k), selects.end() }, {} });
            for (size_t s = 0; s < path.steps.size(); ++s) {
                if (const auto* index = std::get_if<const Expression*>(&path.steps[s])) {
                    name.indexes.push_back({ *index, std::get<const Expression*>(of.steps[s]) });
                }
            }
        });
    }
    return found;
}

} // namespace

std::optional<ArgumentName> argument_named(const Expression& e, const RandScope& scope) {
    std::vector<ArgumentName> found = arguments_around(e, scope, Match::Yes);
    return found.empty() ? std::nullopt : std::optional(std::move(found.front()));
}

std::vector<ArgumentName> arguments_possibly_named(const Expression& e, const RandScope& scope) {
    return arguments_around(e, scope, Match::IfIndexes);
}

bool names_variable(const Expression& e) {
    return path_of(e).has_value();
}

namespace {

// Whether a value of `e` has its parts in it: a handle, as `this`, only refers to them.
bool holds_parts(const Expression& e) {
    return e.type->isUnpackedArray() || e.type->isUnpackedStruct() || e.type->isUnpackedUnion();
}

} // namespace

bool holds_argument(const Expression& e, const RandScope& scope) {
    const std::optional<Path> path = path_of(e);
    return path && holds_parts(e) && std::ranges::any_of(scope.arguments, [&](const Expression* a) {
               const std::optional<Path> argument = path_of(*a);
               return argument && argument->steps.size() > path->steps.size() &&
                      starts_with(*argument, *path, *scope.call);
           });
}

std::vector<size_t> arguments_in(const Expression& e, const RandScope& scope) {
    std::vector<size_t>       found;
    const std::optional<Path> path = path_of(e);
    for (size_t k = 0; path && k < scope.arguments.size(); ++k) {
        const std::optional<Path> argument = path_of(*scope.arguments[k]);
        if (argument && (argument->steps.size() == path->steps.size() || holds_parts(e)) &&
            starts_with(*argument, *path, *scope.call)) {
            found.push_back(k);
        }
    }
    return found;
}

} // namespace clotho::lower
