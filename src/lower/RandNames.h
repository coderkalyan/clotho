#pragma once

#include <ankerl/unordered_dense.h>

#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace slang::ast {
class CallExpression;
class Constraint;
class ClassPropertySymbol;
class ClassType;
class ElementSelectExpression;
class Expression;
class Symbol;
} // namespace slang::ast

// Whose variable a name in a constraint block is (LRM 18.3, 18.7.1), decided by the code
// alone: no address is compared when the design runs. This is the one place that decides it.
namespace clotho::lower {

// The top-level constraints of a std::randomize block, for names that may be arguments
// (arguments_possibly_named). Such a name is random, except in a constraint where Clotho
// refuses a random variable: the block is then translated again with it as state there.
struct ScopeItems {
    const slang::ast::Constraint* at = nullptr; // the one being translated
    // Those that have such a name, in this translation, and those where it is state.
    ankerl::unordered_dense::set<const slang::ast::Constraint*> possible, state;

    bool is_state() const {
        return state.contains(at);
    }

    // After a refusal: whether another translation can differ.
    bool retry() {
        if (!possible.contains(at) || !state.insert(at).second) {
            return false;
        }
        possible.clear();
        return true;
    }
};

// The block whose names are asked about.
struct RandScope {
    // What `this` names in the block: the `this` of a class's block, or the variable that
    // stands for the object in an inline one.
    const slang::ast::Symbol* object  = nullptr;
    bool                      inlined = false;
    // Of an inline block: the class of the handle it is called on, and the receiver of
    // the call, null for the caller's own object.
    const slang::ast::ClassType*  cls      = nullptr;
    const slang::ast::Expression* receiver = nullptr;
    // Of the block of a std::randomize call (18.12.1), which has no object: its arguments,
    // and a symbol of the scope of the call, to evaluate constant indexes in.
    const slang::ast::Symbol*                      call = nullptr;
    std::span<const slang::ast::Expression* const> arguments{};
    ScopeItems*                                    items = nullptr;
};

enum class NameReach {
    Own,    // a property of the object of the block
    Handle, // one reached through handles of the object's
    Other,  // one of the caller's, which the block reads as state
};

struct PropertyName {
    const slang::ast::ClassPropertySymbol* prop;
    NameReach                              reach;
};

// What a function call may be in a constraint. This is the one classification: what a block
// accepts, what it reads as state, and which calls an index of a name may hold follow it.
enum class ConstraintCall {
    Cast,    // $signed, $unsigned
    Count,   // $countones, $onehot, $onehot0: also of random variables
    Size,    // the size method of an array
    Query,   // of the type or declaration of its operand, which it does not read
    State,   // of state variables only
    Refused, // any other function
};
ConstraintCall constraint_call(const slang::ast::CallExpression& call);

// The receiver of the call where `symbol` stands for the object in an inline block, null
// where the receiver is `this`; nothing where `symbol` is any other variable.
std::optional<const slang::ast::Expression*> block_object(const slang::ast::Symbol& symbol);

// The class property that `symbol`, written bare, names in a block of `scope`.
PropertyName property_name(const slang::ast::ClassPropertySymbol& symbol, const RandScope& scope);

// The class property that `e` names, by a simple name or as a member of an object, if it
// names one.
std::optional<PropertyName> property_name(const slang::ast::Expression& e, const RandScope& scope);

// Whether `e` is the object of an inline block: the receiver of its call, or the variable
// that stands for it. What the block reads through it is read of that object, also where
// the receiver has changed since the call began.
bool is_block_object(const slang::ast::Expression& e, const RandScope& scope);

// The argument of std::randomize that `e` is, or selects an element of: the outermost such,
// so that two arguments of which one is in the other are one variable. A name is one of an
// argument only where the code shows it, also where the two turn out to be one variable
// when the call runs (see arguments_possibly_named).
struct ArgumentName {
    size_t argument;
    // The part of `e` that the argument is, or may be.
    const slang::ast::Expression* as;
    // The selects of `e` below the argument, the outermost dimension's first.
    std::vector<const slang::ast::ElementSelectExpression*> selects;
    // Each index on the way to `as`, with that of the argument at the same place, the
    // outermost first.
    std::vector<std::pair<const slang::ast::Expression*, const slang::ast::Expression*>> indexes;
};
std::optional<ArgumentName> argument_named(const slang::ast::Expression& e, const RandScope& scope);

// The arguments that `e` is, or is in, only where the values of some indexes are equal when
// the call runs, the outermost first. None of them goes through a handle.
std::vector<ArgumentName> arguments_possibly_named(const slang::ast::Expression& e, const RandScope& scope);

// Whether `e` as a whole is a name of a variable or of a part of one, by itself or with
// selects, and no other expression.
bool names_variable(const slang::ast::Expression& e);

// The arguments of std::randomize that are `e` as a whole or are in it, by their numbers.
std::vector<size_t> arguments_in(const slang::ast::Expression& e, const RandScope& scope);

// Whether `e` is an array or struct with an argument of std::randomize in it.
bool holds_argument(const slang::ast::Expression& e, const RandScope& scope);

} // namespace clotho::lower
