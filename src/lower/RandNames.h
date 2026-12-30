#pragma once

#include <optional>

namespace slang::ast {
class CallExpression;
class ClassPropertySymbol;
class ClassType;
class Expression;
class Symbol;
} // namespace slang::ast

// Whose variable a name in a constraint block is (LRM 18.3, 18.7.1), decided by the code
// alone: no address is compared when the design runs. This is the one place that decides it.
namespace clotho::lower {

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

// Whether the code shows that two indexes select one element: constants of one value and
// variables that are one, however spelled, under the same operations, or else expressions
// that are written alike.
bool same_index(const slang::ast::Expression& a, const slang::ast::Expression& b, const slang::ast::Symbol& scope);

// The class property that `symbol`, written bare, names in a block of `scope`.
PropertyName property_name(const slang::ast::ClassPropertySymbol& symbol, const RandScope& scope);

// The class property that `e` names, by a simple name or as a member of an object, if it
// names one.
std::optional<PropertyName> property_name(const slang::ast::Expression& e, const RandScope& scope);

// Whether `e` is the object of an inline block: the receiver of its call, or the variable
// that stands for it. What the block reads through it is read of that object, also where
// the receiver has changed since the call began.
bool is_block_object(const slang::ast::Expression& e, const RandScope& scope);

} // namespace clotho::lower
