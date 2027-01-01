// Internal to the frontend: the Lowerer class and the AST helpers its files share.
// Only src/lower/*.cpp include this.

#pragma once

#include "Lower.h"
#include "lower/RandNames.h"

#include <algorithm>
#include <any>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <ankerl/unordered_dense.h>

#include <slang/analysis/AnalysisManager.h>
#include <slang/analysis/AnalyzedAssertion.h>
#include <slang/analysis/AnalyzedProcedure.h>
#include <slang/ast/ASTContext.h>
#include <slang/ast/ASTVisitor.h>
#include <slang/ast/Compilation.h>
#include <slang/ast/EvalContext.h>
#include <slang/ast/Expression.h>
#include <slang/ast/Patterns.h>
#include <slang/ast/Scope.h>
#include <slang/ast/SemanticFacts.h>
#include <slang/ast/Statement.h>
#include <slang/ast/TimingControl.h>
#include <slang/ast/expressions/AssertionExpr.h>
#include <slang/ast/expressions/AssignmentExpressions.h>
#include <slang/ast/expressions/CallExpression.h>
#include <slang/ast/expressions/ConversionExpression.h>
#include <slang/ast/expressions/LiteralExpressions.h>
#include <slang/ast/expressions/MiscExpressions.h>
#include <slang/ast/expressions/Operator.h>
#include <slang/ast/expressions/OperatorExpressions.h>
#include <slang/ast/expressions/SelectExpressions.h>
#include <slang/ast/statements/ConditionalStatements.h>
#include <slang/ast/statements/LoopStatements.h>
#include <slang/ast/statements/MiscStatements.h>
#include <slang/ast/symbols/AttributeSymbol.h>
#include <slang/ast/symbols/BlockSymbols.h>
#include <slang/ast/symbols/ClassSymbols.h>
#include <slang/ast/symbols/CompilationUnitSymbols.h>
#include <slang/ast/symbols/InstanceSymbols.h>
#include <slang/ast/symbols/MemberSymbols.h>
#include <slang/ast/symbols/ParameterSymbols.h>
#include <slang/ast/symbols/PortSymbols.h>
#include <slang/ast/symbols/SubroutineSymbols.h>
#include <slang/ast/symbols/ValueSymbol.h>
#include <slang/ast/symbols/VariableSymbols.h>
#include <slang/ast/types/AllTypes.h>
#include <slang/ast/types/NetType.h>
#include <slang/ast/types/Type.h>
#include <slang/ast/types/TypePrinter.h>
#include <slang/diagnostics/AnalysisDiags.h>
#include <slang/diagnostics/CompilationDiags.h>
#include <slang/diagnostics/DeclarationsDiags.h>
#include <slang/diagnostics/DiagnosticEngine.h>
#include <slang/diagnostics/LookupDiags.h>
#include <slang/diagnostics/SysFuncsDiags.h>
#include <slang/diagnostics/TextDiagnosticClient.h>
#include <slang/driver/Driver.h>
#include <slang/numeric/Time.h>
#include <slang/syntax/AllSyntax.h>
#include <slang/syntax/SyntaxTree.h>
#include <slang/text/SourceManager.h>
#include <slang/util/Function.h>
#include <slang/util/SmallVector.h>

#include "SourceMap.h"
#include "Sva.h"
#include "hir/Builder.h"
#include "ir/Partition.h"
#include "ir/TypeModel.h"
#include "runtime/Coverage.h"
#include "runtime/Format.h"

namespace clotho::lower {

// Whether class `type`, or a class it extends, declares `prop`.
bool class_has(const slang::ast::Type& type, const slang::ast::ClassPropertySymbol& prop);

using namespace slang::ast;

// Raised when lowering cannot go on with a construct, for the reason it states.
// Caught at a recovery point or at the top level and turned into a Diagnostic.
//
// The location travels as a span, not as text prepended to `message`: a
// structured consumer needs the range, and a renderer can add the "file:line:col:"
// prefix itself. `message` is therefore the bare complaint, with no location in it.
struct LowerError {
    LowerError(ErrorReason reason, Code code, std::string message, ir::SourceSpan span)
      : reason(reason)
      , code(code)
      , message(std::move(message))
      , span(span) {}

    ErrorReason    reason;
    Code           code;
    std::string    message;
    ir::SourceSpan span;
    // Declaration whose failure is cached and may be rethrown; recover prints
    // each declaration's error once while still marking the design poisoned.
    const Symbol* decl = nullptr;

    [[nodiscard]] Diagnostic diagnostic(Severity severity = Severity::Error) const {
        return Diagnostic{ .severity = severity,
                           .origin   = DiagnosticOrigin::Lowering,
                           .reason   = reason,
                           .code     = code.str(),
                           .message  = message,
                           .span     = span };
    }
};

const ValueSymbol& canonical_value_symbol(const ValueSymbol& sym);

uint64_t tsv_to_fs(slang::TimeScaleValue v);

bool delay_is_real(const TimingControl* tc);

// The one delay value a `#d` or `#(d)` on a net, continuous assignment or gate gives
// every transition: LRM 28.16, "When one delay value is given, then this value shall be
// used for all propagation delays". slang binds `#d` as a DelayControl and `#(d)` as a
// Delay3Control with no second or third value. Null for two or three values (a rise/fall/
// turn-off selection Clotho does not represent) and for a control that is no delay.
const Expression* single_delay_expr(const TimingControl& tc);

// The base of a design-wide scan that has to see every expression. A `default
// disable iff` condition (LRM 16.15) hangs off the scope that declares it and is
// a node of no member or assertion, so it is visited after the scope's members.
// A derived scan says `using ScopeConditionVisitor<Derived>::handle;`.
template<class Derived>
struct ScopeConditionVisitor : slang::ast::ASTVisitor<Derived, VisitFlags::AllGood> {
    void handle(const slang::ast::InstanceBodySymbol& body) {
        visit_scope(body);
    }
    void handle(const slang::ast::GenerateBlockSymbol& block) {
        visit_scope(block);
    }

private:
    template<class ScopeSymbol>
    void visit_scope(const ScopeSymbol& symbol) {
        this->visitDefault(symbol);
        const slang::ast::Scope& scope    = symbol;
        const auto&              declared = scope.getCompilation().getDefaultDisableMap();
        if (const auto it = declared.find(&scope); it != declared.end()) {
            it->second->visit(static_cast<Derived&>(*this));
        }
    }
};

// Walk everything a randsequence block can read. slang's generic ASTVisitor
// stops dead at RandSequenceStatement (it has neither visitExprs nor
// visitStmts) and RandSeqProductionSymbol::visitExprs deliberately skips code
// blocks, so the walk has to be spelled out.
template<typename V>
void visit_randseq(const slang::ast::RandSequenceStatement& rs, V& v) {
    using Prod = slang::ast::RandSeqProductionSymbol;
    for (const Prod* p : rs.productions) {
        if (p == nullptr) {
            continue;
        }
        for (const slang::ast::FormalArgumentSymbol* fa : p->arguments) {
            if (const slang::ast::Expression* dv = fa->getDefaultValue()) {
                dv->visit(v);
            }
        }
        p->visitExprs(v);
        for (const Prod::Rule& rule : p->getRules()) {
            for (const Prod::ProdBase* prod : rule.prods) {
                if (prod->kind != Prod::ProdKind::CodeBlock) {
                    continue;
                }
                if (const slang::ast::Statement* s = prod->as<Prod::CodeBlockProd>().block->tryGetStatement()) {
                    s->visit(v);
                }
            }
            if (rule.codeBlock) {
                if (const slang::ast::Statement* s = rule.codeBlock->block->tryGetStatement()) {
                    s->visit(v);
                }
            }
        }
    }
}

// The base of a scan of procedural code that decides where an automatic lives or
// how it is waited on. A fork or a wait in a randsequence code block counts as
// one anywhere else in the body, so every such scan derives from this and sees
// the same statements. A derived scan with a `handle` of its own says
// `using BodyVisitor<Derived>::handle;`.
template<class Derived>
struct BodyVisitor : slang::ast::ASTVisitor<Derived, VisitFlags::AllGood> {
    void handle(const slang::ast::RandSequenceStatement& rs) {
        visit_randseq(rs, static_cast<Derived&>(*this));
    }
};

// Walks a procedural block body for any real (`#1.5`-style) delay: a `#delay`
// statement or an intra-assignment delay whose amount is floating. Existence-only
// (stops mattering once `found` is set), so it never needs to descend further,
// but a plain visitor is simplest.
struct RealDelayFinder : slang::ast::ASTVisitor<RealDelayFinder, VisitFlags::AllGood> {
    bool found = false;

    void handle(const slang::ast::TimedStatement& s);

    void handle(const slang::ast::AssignmentExpression& a);
};

bool subroutine_has_real_delay(const SubroutineSymbol& sub);

// -- Waited-on class properties (LRM 9.4.2 / 9.4.3) --------------------------
//
// A class property is heap storage inside an object, not a signal, so it owns none
// of the per-signal wait machinery an `@` or a `wait` normally parks on. The three
// shapes below therefore all failed: `@p` in a method and `@(obj.p)` reported the
// property as an unknown signal, and `wait(p)` -- whose sensitivity is the read set
// of its condition, which contains no signal at all -- parked on an EMPTY event
// list and hung forever with no diagnostic.
//
// The fix gives such a property hidden `event`-typed sibling properties (its change
// notifiers, ir::ChangeNotify) and makes a store to it classify its own old -> new
// transition, exactly as a blocking store to a signal already does. These two
// resolvers decide which properties get them; the design-wide pre-pass and the
// wait lowering MUST agree, so both call these and nothing else.

// Whether a call to `randomize` is `std::randomize` (LRM 18.12), which acts on
// the variables named as its arguments, if any, and on no object.
bool is_scope_randomize(const slang::ast::CallExpression& call);

// The `pre_randomize` / `post_randomize` that `clt` runs: the nearest one a class
// of its chain declares, or null (LRM 18.6.2).
const slang::ast::SubroutineSymbol* find_rand_hook(const slang::ast::ClassType& clt, std::string_view name);

// The subroutine a call to a user subroutine names (subroutine index 0). slang
// resolves a hook call on a class declaring none to its own empty built-in; this
// is the inherited hook instead, where there is one. Every pass that follows a
// callee goes through here.
const slang::ast::SubroutineSymbol& called_subroutine(const slang::ast::CallExpression& call);

// The scoped name a call is made through, as written: `a.f`, `super.f`, `A::f`. The parentheses of
// the call are optional without arguments (LRM 13.5.5), so the call's syntax is the name itself or an
// invocation of it, and may be wrapped in parentheses. Null when the call is not made through one.
const slang::syntax::ScopedNameSyntax* callee_scoped_name(const slang::ast::CallExpression& call);

// Whether a call uses the object of the enclosing method (`this`, LRM 8.8): the one test every scan
// that decides whether a body needs `this` goes through. Also true for a bare built-in randomization
// method (`randomize()`, `rand_mode(0)`, `constraint_mode(0)`), and for `constraint_mode` naming a
// block with no receiver (LRM 18.9).
bool uses_implicit_object(const slang::ast::CallExpression& call);

const slang::ast::ClassPropertySymbol* instance_class_prop(const Expression& e);

// Whether `nv` is a default argument value's read of an earlier formal (note 264). It stands
// for that argument, which is walked as the call passes it, so a scan of the calling code
// passes it over: it is no variable there.
inline bool stands_for_argument(const NamedValueExpression& nv) {
    return nv.isEarlierArgument;
}

bool is_notified_container(const slang::ast::Type& ty);

bool is_notified_aggregate(const slang::ast::Type& ty);

// What the operation an lvalue is lowered for does to the place it names, which the LRM 11.9
// diagnostic of a tagged-union member on the way there says.
enum class Access : uint8_t {
    Read,
    Write,
};

// What a container built-in method does to its receiver (LRM 7.9 / 7.10 / 7.12).
Access method_access(std::string_view name);

// The target `e` stands for, which slang wraps in an assignment in some places.
const Expression& unwrap_lvalue_elem(const Expression& e);

// What a call does with the variable that is one of its arguments. Pass: the subroutine has it by reference.
enum class ArgumentUse { Read, Write, Change, Pass };
ArgumentUse argument_use(const slang::ast::CallExpression& call, size_t index);

// What a store to a property of this type can classify, and therefore which change
// notifiers the property may carry (LRM 9.4.2: "any change in the value").
enum class PropNotify : uint8_t {
    // Neither an old -> new word nor a mutation surface: an event (which has a
    // waiter list of its own), a covergroup handle. An unpacked struct, union or fixed
    // array is not this: its leaves are words, and is_notified_aggregate covers it.
    None,
    // The value IS one stored word, so a store compares old against new through
    // the same emit_edge_facts a signal store uses. Every integral type; the three
    // handle kinds whose value IS the handle (a class or interface-class handle,
    // LRM 8.4; a chandle, 6.14; a virtual interface, 25.9 -- each admitting only
    // assignment, `==`/`!=` and `null`, so identity is exactly what a condition
    // over one tests); and real / shortreal, whose IEEE-754 pattern is one 2-state
    // word (LRM 6.12: no x/z, hence nothing to classify beyond equality).
    Word,
    // The value is the string's CONTENT (LRM 6.16), not the rt_string handle, so
    // the store compares with rt_string_cmp. Two distinct handles over the same
    // characters are the same value and must fire nothing.
    String,
};

PropNotify prop_notify_kind(const slang::ast::Type& ty);

bool prop_has_edges(const slang::ast::Type& ty);

const slang::ast::ClassPropertySymbol* waited_class_prop(const Expression& e);

const slang::ast::ClassPropertySymbol* waited_container_prop(const Expression& e);

const slang::ast::ClassPropertySymbol* waited_aggregate_prop(const Expression& e);

const slang::ast::ClassPropertySymbol* level_waited_prop(const Expression& e);

// Whether `clt` is `std::weak_reference #(T)` itself (LRM 8.30), and the weak
// reference class in `clt`'s inheritance chain, itself included, or null.
bool is_weak_reference_class(const slang::ast::ClassType& clt);

const slang::ast::ClassType* weak_reference_base(const slang::ast::ClassType& clt);

// Whether `clt` is `std::semaphore` or a `std::mailbox #(T)` (LRM 15.3, 15.4).
bool is_sync_builtin_class(const slang::ast::ClassType& clt);

// Whether `clt` is `std::process` (LRM 9.7).
bool is_process_class(const slang::ast::ClassType& clt);

// Whether `ctor` is the implicit `new` of a class that says `extends B(default)`
// and writes none: its arguments are the superclass's and it does nothing but
// `super.new(default)` (LRM 8.17). slang gives it no body and no `this`.
bool is_implicit_default_ctor(const slang::ast::SubroutineSymbol& ctor);

// Whether `cgt` is declared in a class (LRM 19.4).
bool is_embedded(const slang::ast::CovergroupType& cgt);

// The base construction that is part of constructing a class (LRM 8.7, 8.13, 8.15,
// 8.17), however it is spelled. Lowering alone asks for it: the scans of called code
// follow written calls, so they do not see a base constructor that isn't written as
// one.
struct BaseConstruction {
    BaseConstruction()                                   = default;
    BaseConstruction(BaseConstruction&&)                 = default;
    BaseConstruction(const BaseConstruction&)            = delete;
    BaseConstruction& operator=(const BaseConstruction&) = delete;
    // Null for a class with no base.
    const slang::ast::ClassType* base = nullptr;
    // Null when the base declares no constructor; its own base construction follows.
    const slang::ast::SubroutineSymbol* ctor = nullptr;
    // One per formal of `ctor`.
    std::vector<const Expression*> actuals;
    // The references `default` stands for. `actuals` points into them.
    std::deque<slang::ast::NamedValueExpression> forwarded;
};

// `passed` is what `clt`'s constructor was given; only the implicit constructor of
// `extends B(default)` passes it on as it is.
BaseConstruction base_construction(const slang::ast::ClassType& clt, std::span<const Expression* const> passed);

// Whether `sub` is one of weak_reference's four built-in methods.
bool is_weak_reference_method(const slang::ast::SubroutineSymbol& sub);

// `e` as a call of `weak_reference::get()` (LRM 8.30.3), or null. An event control
// treats such a call as a read of the weak reference's referent, which is what it
// is, so `wait (w.get() == null)` parks on the referent's change notifier: 8.30.3
// names that wait as the way to learn that a weak reference has been cleared.
const CallExpression* weak_get_call(const Expression& e);

// Whether an expression reaches through a virtual interface handle anywhere. Such a place
// names an instance chosen at run time, which the signal-keyed wait engine cannot subscribe to.
bool reads_vif(const Expression& e);

// A virtual-interface member by itself: `vif.a`, not `vif.s.f` or `vif.a & vif.b`.
bool is_vif_member(const Expression& e);

// An event term that has a wait source of its own when it is alone in a control: a class
// property (its notifier, per edge), a `weak_reference::get()` (the referent's) and a
// virtual-interface member (its waiter list in the instance the handle names). An event is
// woken through its own object and is none of these.
bool lone_member_term(const Expression& e);

// Whether an event term reads a non-static class property or a virtual-interface member
// (an event is not one: it has its own wait object).
bool event_term_reads_member(const Expression& e);

// The terms of an event control in source order: its one term, or every term of its list.
void event_terms(const TimingControl& tc, std::vector<const SignalEventControl*>& out);

// Every class-property reference in an expression, whether or not it is notifiable.
// `wait` needs both halves: the notifiable ones become sensitivity, and the mere
// PRESENCE of a non-notifiable one is what turns an otherwise empty sensitivity
// from a silent permanent park into a loud failure (lower_wait_stmt).
struct ClassPropReadScan : slang::ast::ASTVisitor<ClassPropReadScan, VisitFlags::AllGood> {
    // Notifiable property references, in source order, deduped by expression node.
    std::vector<const Expression*> notifiable;
    // Any non-static class property was referenced, notifiable or not.
    bool any_prop = false;
    // A CONTAINER property was referenced. `wait` parks on its mutation notifier;
    // `@` refuses, because a mutation is not a change in value (LRM 9.4.2).
    bool any_container = false;
    // Event-typed property references, in source order. `wait` parks on the event
    // OBJECT the property names -- the thing `-> e` fires -- not on a notifier;
    // prop_notify_kind mints none for an event on purpose.
    std::vector<const Expression*> event_props;
    // Calls of `weak_reference::get()`, in source order. Each is a read of that weak
    // reference's referent and parks on its change notifier (weak_get_call).
    std::vector<const CallExpression*> weak_gets;

    void take(const Expression& e);

    void handle(const slang::ast::NamedValueExpression& e);
    void handle(const slang::ast::HierarchicalValueExpression& e);
    void handle(const MemberAccessExpression& ma);
    void handle(const CallExpression& call);
    void handle(const slang::ast::ElementSelectExpression& es);
    void handle(const VariableDeclStatement& d);

    // An event member or element of an aggregate class property, which `wait` parks on
    // like an event property (event_props).
    void take_event_place(const Expression& e);
};

bool box_can_notify(const slang::ast::Type& ty);

// Whether an instance class property of this type can carry a change notifier: a word,
// a string, a container or an aggregate (box_can_notify, and is_notified_aggregate).
bool prop_can_notify(const slang::ast::Type& ty);

// Every value symbol a `wait` condition names. The design-wide pre-pass uses it to
// decide which capture boxes are minted WITH a notifier; a symbol that turns out to
// be a signal or a class property is simply never asked about again.
struct WaitLocalScan : slang::ast::ASTVisitor<WaitLocalScan, VisitFlags::AllGood> {
    ankerl::unordered_dense::set<const slang::ast::ValueSymbol*>* out = nullptr;

    void handle(const slang::ast::NamedValueExpression& e);
    void handle(const slang::ast::HierarchicalValueExpression& e);
};

// The methods that override each virtual method of the design, and the methods that
// implement each method of an interface class: what a call bound to the key can run
// (LRM 8.20, 8.26). One step only; the override of an override is under its own key.
struct MethodOverrides {
    ankerl::unordered_dense::map<const SubroutineSymbol*, std::vector<const SubroutineSymbol*>> of;
};

void collect_method_overrides(const slang::ast::Compilation& comp,
                              const slang::ast::RootSymbol&  root,
                              MethodOverrides&               out);

// A handle as the wait can evaluate it where it parks: an expression of the waiting
// code's frame, or the waiter's own object, followed by properties to load from it. A null
// handle on the way parks on nothing.
struct HandleRef {
    struct Step {
        const slang::ast::ClassPropertySymbol* prop = nullptr;
        // The class the property is loaded through.
        const slang::ast::Type* object = nullptr;
        bool                    operator==(const Step&) const = default;
    };
    const Expression* base      = nullptr;
    bool              from_this = false;
    std::vector<Step> path;
    // For a handle of a class object a method runs on: its class, when not that of `base`.
    const slang::ast::Type* type = nullptr;

    bool known() const {
        return base != nullptr || from_this;
    }
    bool operator==(const HandleRef&) const = default;
};

// Whether `a` and `b` are certainly the same handle, each as the code that holds one expression can name it.
bool same_handle(const HandleRef& a, const HandleRef& b);

// A member of a virtual interface that a process waits on (LRM 25.9).
struct VifRead {
    // The handle whose instance is waited on. Unknown: the wait cannot evaluate the
    // handle, so the member is waited on in every instance of the interface.
    HandleRef                 handle;
    const slang::ast::Symbol* member = nullptr;
    // Read in the body of a called function.
    bool in_callee = false;
    // Named by itself, in a function of the interface the handle holds.
    bool bare = false;
    // The process writes nothing the handle expression reads, so the handle it evaluates
    // to after the body is the one the body read through
    // (SensitivityCollector::mark_stable_handles).
    bool stable_handle = false;
    // Read only in an initializer or a `with` clause of the process's own body.
    bool inner = false;
};

// Whether `array` is a fixed-size array whose left index is the higher one.
bool is_descending(const slang::ast::Type& array);

// The instance body `sym` is declared in, or null when it is local to a subroutine or a
// block of statements, or declared outside every instance.
const slang::ast::InstanceBodySymbol* declaring_body(const slang::ast::Symbol& sym);

// Add `read` unless a park on `reads` already covers it.
void add_vif_read(std::vector<VifRead>& reads, const VifRead& read);

// Where a walk for what a process reads is: in the waiting expression or process body
// itself, or in the body of a function it calls. Both walks that follow calls
// (SensitivityCollector, CalleeReadScan) take from here which instance a member of a
// virtual interface is waited on in (resolve). An extra wake is harmless to a `wait` or
// `@`, which test their expression again.
struct CalleeScope {
    // An inferred sensitivity, whose park is outside the scope of the body's locals.
    bool inferred  = false;
    bool in_callee = false;
    // Inside a function of an interface called as `handle.f()`: the body whose members
    // the function names by themselves, and the handle.
    const slang::ast::InstanceBodySymbol* iface = nullptr;
    HandleRef                             handle;
    // The object a method runs on.
    HandleRef self;
    // The formals the callee does not assign, each with its actual.
    std::vector<std::pair<const slang::ast::Symbol*, HandleRef>> bound;
    // The subroutines being walked, to end recursion.
    std::vector<const SubroutineSymbol*> active;

    // The scope of the body of `sub`, which `call` runs.
    CalleeScope enter(const CallExpression& call, const SubroutineSymbol& sub) const;
    // The handle `e`, an expression of this scope, as the wait can evaluate it.
    HandleRef resolve(const Expression& e) const;
    // The read of `ma`, a member through a virtual interface; nullopt for a member that
    // never changes or is an event.
    std::optional<VifRead> member(const MemberAccessExpression& ma) const;
    // The read of `sym`, when it is a member of `iface` named by itself.
    std::optional<VifRead> bare_member(const slang::ast::Symbol& sym) const;
    // Whether walking a body in this scope reads what walking it in `other` does.
    bool same_reads(const CalleeScope& other) const {
        return iface == other.iface && handle == other.handle && self == other.self && bound == other.bound;
    }

private:
    const Expression* evaluable(const Expression& h) const;
};

// The bodies a walk has entered, each in the scope it was walked in.
using EnteredBodies = std::vector<std::pair<const SubroutineSymbol*, CalleeScope>>;
// Add the pair unless one with the same reads is there, after widening `scope` for a body
// already walked in many.
bool enter_body(EnteredBodies& entered, const SubroutineSymbol& sub, CalleeScope& scope);
// Calls `visit` with each function body that a call of `sub` can run, in the scope it runs in, unless it has
// been entered: its own, and with `overrides` that of every method that can stand in for it (LRM 8.20). A DPI
// import, a pure virtual prototype and a built-in method have none.
void enter_bodies(EnteredBodies&                                                          entered,
                  const SubroutineSymbol&                                                 sub,
                  const CalleeScope&                                                      scope,
                  const MethodOverrides*                                                  overrides,
                  const std::function<void(const SubroutineSymbol&, const CalleeScope&)>& visit);

// What an `@` or `wait` expression depends on through the subroutines it calls. LRM
// 9.4.2: "Changing the value of object data members, aggregate elements, or the size
// of a dynamically sized array referenced by a method or function shall cause the
// event expression to be reevaluated." The body of each function the expression
// calls is walked, and of each function those call, and for a virtual method the
// bodies of every method that can stand in for it.
struct CalleeReads {
    // Instance class properties named in a callee body. The body can reach them
    // through any object, so each is waited on by its design-wide notifier
    // (ir::ChangeNotify::shared), not by an object's.
    std::vector<const slang::ast::ClassPropertySymbol*> props;
    // The built-in classes whose own state a built-in method reads: `mailbox #(T)`
    // (num, try_get, try_peek, try_put), `semaphore` (try_get), and in a callee body
    // `weak_reference #(T)` (get; at the top of the expression that one has the weak
    // reference's own notifier, weak_get_call).
    std::vector<const slang::ast::ClassType*> builtins;
    // Every other value a callee body names: a static property, a module or package
    // variable. Those that are signals are waited on as signals.
    std::vector<const slang::ast::ValueSymbol*> values;
    // Members read through a virtual interface, in the expression itself and in callees.
    std::vector<VifRead> vif;
    // The expression calls a method on an object, at its top or in a callee. Such an
    // expression cannot be evaluated outside the process that waits on it.
    bool method_call = false;
    // It takes the members of an object as bits, which can be any property of any class.
    bool objects = false;
    // The constraint_mode() calls at its top or in a callee. Its mode is not a change
    // event, so a process sensitive to one is refused (refuse_mode_read).
    std::vector<const CallExpression*> mode_calls;
};

struct CalleeReadScan : slang::ast::ASTVisitor<CalleeReadScan, VisitFlags::AllGood> {
    CalleeReads*           out       = nullptr;
    const MethodOverrides* overrides = nullptr;
    CalleeScope scope;
    // Bodies walked, so that one is walked once for each handle its interface's members
    // are read through, and recursion ends.
    EnteredBodies                                           entered;
    ankerl::unordered_dense::set<const slang::ast::Symbol*> seen;

    void enter(const SubroutineSymbol& sub, const CalleeScope& inner);
    void take(const slang::ast::Symbol& sym);

    // `release` and `deassign` read nothing of their target (LRM 9.2.2.2.1, 9.4.2.2).
    void handle(const slang::ast::ProceduralDeassignStatement&) {}

    void handle(const CallExpression& call);
    void handle(const StreamingConcatenationExpression& sc);
    void handle(const ConversionExpression& c);
    void handle(const slang::ast::NamedValueExpression& e);
    void handle(const slang::ast::HierarchicalValueExpression& e);
    void handle(const MemberAccessExpression& ma);
    void handle(const VariableDeclStatement& d);
    void handle(const slang::ast::AssignmentExpression& a);
    void handle(const slang::ast::UnaryExpression& u);
    // Members of interfaces the walked code writes.
    ankerl::unordered_dense::set<const slang::ast::Symbol*> written;
};

CalleeReads callee_reads(const Expression& e, const MethodOverrides& overrides);

// Calls `take` for each operand of `e` whose objects `e` takes as bits: of a stream (LRM 11.4.14.1), a bit-stream cast
// (6.24.3), an unpack (11.4.14.3), `$bits` (20.6.2) or a function that counts bits (20.9).
void each_object_operand(const Expression& e, const std::function<void(const Expression&)>& take);

// The block a call queries the mode of (LRM 18.9): a query of a named block, which slang binds as a
// built-in method or as a system call. The set form reads no mode, and rand_mode is not a block's
// (see refuse_mode_read). Null for any other call.
const ConstraintBlockSymbol* queried_block(const CallExpression& call);
// The block a constraint_mode call names (LRM 18.9) as arguments()[0], for a query and a set alike; null
// for any other call.
const ConstraintBlockSymbol* named_block(const CallExpression& call);

// Whether an event expression reads state that no wait source of its own covers, so that a
// process has to wait on it by sampling it (Lowerer::lower_sampled_event_wait): a class
// property or a virtual-interface member inside a larger expression, a weak reference's
// referent, a method called on an object, or what a subroutine it calls reads. A term that
// is lone_member_term, an event, and an expression over signals alone are not. The
// design-wide pre-pass and the lowering MUST agree on this, so both call it and nothing
// else; the fork-captured automatic is the one case the pre-pass cannot see.
bool event_expr_reads_heap(const Expression& e, const MethodOverrides& overrides);

// Which (class property, edge) pairs the whole design waits on. Design-wide because
// a class's object body must carry the notifiers BEFORE it is laid out, and
// lower_class_type runs on demand from the first reference under any top -- which
// can be lexically far from, or in another top than, the `@` that needs one.
// Modelled on EventMergeScan (the events_merge design-wide fact) in `lower`.
struct WaitedProps {
    struct Waited {
        // Bitmask over ir::Edge of the edges waited on.
        uint8_t edges = 0;
        // A container property: exactly one Any notifier, fired on mutation
        // rather than on a classified transition.
        bool container = false;
    };
    ankerl::unordered_dense::map<const slang::ast::ClassPropertySymbol*, Waited> props;
    // Every value symbol some `wait` condition in the design names. Consulted when a
    // capture box is minted (box_one_capture / emit_decl_box): a box whose
    // symbol is here carries a change notifier so the wait can be woken. A superset
    // of the symbols that end up boxed -- signals and class properties land here too
    // and are simply never asked about.
    ankerl::unordered_dense::set<const slang::ast::ValueSymbol*> locals;
    // The `std::weak_reference` specializations whose `get()` some `@` or `wait`
    // reads. Each lays out a change notifier beside its referent.
    ankerl::unordered_dense::set<const slang::ast::ClassType*> weak_classes;
    // The instance properties and built-in classes some `@` or `wait` reaches through
    // a subroutine it calls (CalleeReads::props, ::builtins). Each has a design-wide
    // notifier, numbered in the order met, which is `shared_order`.
    std::vector<const slang::ast::Symbol*>                  shared_order;
    ankerl::unordered_dense::set<const slang::ast::Symbol*> shared;
    // Some `@` or `wait` takes the members of an object as bits (CalleeReads::objects).
    bool objects = false;
    // Filled before the scan, which follows virtual calls through it.
    MethodOverrides overrides;

    void add_shared(const slang::ast::Symbol& sym);

    bool waits_local(const slang::ast::ValueSymbol& vs) const;

    bool waits_weak(const slang::ast::ClassType& weak) const;

    void add(const slang::ast::ClassPropertySymbol& prop, ir::Edge edge);

    void add_container(const slang::ast::ClassPropertySymbol& prop);

    bool contains(const slang::ast::ClassPropertySymbol& prop) const;

    bool has(const slang::ast::ClassPropertySymbol& prop, ir::Edge edge) const;

    bool is_container(const slang::ast::ClassPropertySymbol& prop) const;
};

// The pre-pass itself: every `@`/`wait` in the design, contributing the edges its
// operand's property needs. Runs once over the whole AST before any top is lowered.
struct WaitPropScan : BodyVisitor<WaitPropScan> {
    using BodyVisitor<WaitPropScan>::handle;

    WaitedProps* out = nullptr;

    void handle(const slang::ast::SignalEventControl& ev);

    void handle(const slang::ast::EventListControl& list);

    void handle(const slang::ast::WaitStatement& w);

    void handle(const slang::ast::TimedStatement& t);

    void note_callees(const Expression& e);

    // What a sampling wait over `e` needs laid out (Lowerer::lower_sampled_event_wait).
    void note_sampled(const Expression& e);
};

// The design-wide change notifiers (ir::ChangeNotify::shared): one hidden event per
// entry of WaitedProps::shared_order, declared by the globals Lowerer before any
// class is laid out and read by every Lowerer.
struct SharedNotifiers {
    struct Entry {
        uint32_t   index = ir::kNoNotify;
        ir::Signal signal{};
    };
    ankerl::unordered_dense::map<const slang::ast::Symbol*, Entry> of;
    // The one that every instance property fires, in place of its own, where some wait can depend
    // on any of them (WaitedProps::objects).
    std::optional<Entry> any_prop;
};

// The classes whose objects must own an RNG (LRM 18.14.2) though they declare no rand
// property: the static receiver class of every `randomize`, `srandom`, `get_randstate`
// and `set_randstate` call in the design. A base-typed handle may hold a derived
// object, so a class owns one when any class in its base chain is marked. Every other
// class keeps no generator and draws nothing at `new`. docs/LRM_NOTES.md note 63.
struct RngClasses {
    ankerl::unordered_dense::set<const ClassType*> marked;
    // Some class of the design declares a constraint block.
    bool constraints = false;
    // Some call of the design is constraint_mode (LRM 18.9).
    bool constraint_modes = false;
    // The classes that calls with inline constraints are made on (LRM 18.7).
    ankerl::unordered_dense::set<const ClassType*> inline_receivers;
    // The rand properties that some inline constraint block names, and those whose size() some
    // constraint uses, inline or of a class. The bodies of randomize() are compiled against
    // them, so they are complete before anything lowers; a call that finds one missing stops
    // the compiler.
    ankerl::unordered_dense::set<const slang::ast::Symbol*> inline_named;
    ankerl::unordered_dense::set<const slang::ast::Symbol*> sized;
    // A constraint_mode call through `super` or a class scope, in a method of a class that a class below it
    // replaces the name in (LRM 8.15, 18.5.2): those classes. The call is a run-time error in an object of one
    // of them, so only such a call is checked at run time (lower_constraint_mode_call).
    ankerl::unordered_dense::map<const CallExpression*, std::vector<const ClassType*>> replaced_below;
};

// Adds to `named` the rand properties that `c` names, and to `sized` those whose size() it uses.
void collect_constraint_props(const slang::ast::Constraint&                            c,
                              const RandScope&                                         scope,
                              ankerl::unordered_dense::set<const slang::ast::Symbol*>& named,
                              ankerl::unordered_dense::set<const slang::ast::Symbol*>& sized);

// The `super` and class-scope constraint_mode calls of the design (LRM 8.15, 8.23): in any body used or not, and in
// statements outside every class. Every class is visited, specializations included. Returns the first one the design
// makes illegal (E0420), or records in `out` the calls that a run-time check guards (RngClasses::replaced_below).
std::optional<LowerError> check_super_block_calls(const slang::ast::RootSymbol&                    root,
                                                  const slang::ast::Compilation&                   comp,
                                                  const std::vector<const slang::ast::ClassType*>& classes,
                                                  RngClasses&                                      out);

struct RngReceiverScan : slang::ast::ASTVisitor<RngReceiverScan, VisitFlags::AllGood> {
    RngClasses*                   out = nullptr;
    std::vector<const ClassType*> in_class;

    void handle(const slang::ast::CallExpression& call);

    void handle(const ClassType& cls);

    void handle(const slang::ast::ConstraintBlockSymbol& block);
};

void collect_class_types(const Scope& scope, std::vector<const ClassType*>& out);

// The class method declaring `vs` (through any blocks of its body) when `vs` is a
// static-lifetime variable declared there, else null.
const SubroutineSymbol* static_local_method(const ValueSymbol& vs);

bool scope_has_own_real_delay(const Scope& scope);

// Wheel-tick size (fs) for an instance subtree: the GCD (== minimum, since all
// timescale values are powers of ten) of every module's time *unit*, plus the
// time *precision* of every module that contains a real delay. Also reports
// whether any design unit set a timescale explicitly; the caller treats the
// result as unitless unless `any_explicit` is set, so a design with no directive
// keeps raw-tick time (LRM §3.14.2.3). Mirrors lower_instance's recursion over
// each scope's *effective* timescale (slang resolves inheritance / the default).
//
// Only a module with a real delay folds in its precision. With only integer
// delays every event is an exact multiple of its module's unit, so the precision
// terms never enter and the tick collapses to the minimum unit — identical to
// pre-real-delay behavior, keeping deadline magnitudes near the wheel's near-
// window (one revolution) instead of inflating them by unit/precision and
// spilling every timer into the O(log n) overflow heap. A real delay rounds to
// its module's precision (LRM 22.7), so folding that precision into the GCD makes
// the tick divide every real event time exactly while penalizing only designs
// (and only the modules) that actually use fractional delays.
uint64_t design_tick_fs(const InstanceSymbol& inst, bool& any_explicit);

uint64_t scope_min_tick_fs(const Scope& scope, bool& any_explicit);

uint64_t design_tick_fs(const InstanceSymbol& inst, bool& any_explicit);

uint64_t design_min_precision_fs(const InstanceSymbol& inst);

uint64_t source_min_precision_fs(const Compilation& comp);

bool scope_declares_subroutine(const Scope& scope);

uint64_t global_scope_tick_fs(const Scope& scope, const slang::TimeScale& ts);

std::optional<slang::TimeScale> effective_time_scale(const Scope& scope, bool timed);

int32_t fs_to_unit_exponent(uint64_t fs);

ir::SignalInfo::Direction direction_of(slang::ast::ArgumentDirection d);

// Which inferred-sensitivity rule set a SensitivityCollector walk applies. The
// LRM defines two that differ in how subroutine calls contribute (9.2.2.2.2):
//
// - Comb (`always_comb` / `always_latch`, 9.2.2.2.1): the bodies of called
//   functions contribute their reads and writes; the bodies of called tasks
//   contribute nothing (only the task's argument expressions do).
// - ImplicitEvent (`always @*`, 9.4.2.2, and continuous assigns / port copies):
//   no called subroutine body contributes anything; only the argument
//   expressions are sensitive. 9.2.2.2.2 makes the function-body contribution an
//   always_comb-only rule ("always_comb is sensitive to changes to variables
//   read within a function called within the procedure, whereas always @* is
//   sensitive to changes only to the arguments of such a function"); a
//   continuous assign responds to "an operand in the right-hand expression"
//   (10.3.2), and a function-internal read is not an operand of that expression.
enum class SensitivityMode : uint8_t {
    Comb,
    ImplicitEvent,
};



// What an inferred sensitivity reads that is not a signal of the module: members
// of a virtual interface (LRM 25.9, a signal of whichever instance the handle names)
// and non-static class properties (heap storage with a change notifier). A process's
// static subscription cannot name either, so a body that reads one waits in its own
// code (Lowerer::emit_inferred_park).
struct HandleReads {
    std::vector<VifRead>           vif;
    std::vector<const Expression*> props;

    bool any() const {
        return !vif.empty() || !props.empty();
    }
};

// Collects the reads and writes that build a process's inferred sensitivity
// (an `always_comb`, `always_latch`, `always @*`, or continuous assign): the
// signals the body reads to compute a result, and the ones it writes. Whether
// written signals are subtracted from the read set is decided at the use site:
// always_comb excludes them (9.2.2.2.1 (b)), while `always @*` keeps a signal
// that is read anywhere outside an lvalue base even if also written (9.4.2.2:
// only identifiers appearing *solely* as an assignment's left-hand side are
// excluded). Index/part-select expressions on a write target are themselves
// reads and are always kept (11.6, 9.2.2.2).
//
// The AST is walked rather than the lowered IR so reads are seen at the source
// level, before any temporaries the IR introduces. Symbols not in `sigmap`
// (genvars, enum members) carry no sensitivity and are skipped, as are
// parameters — a parameter is not a variable (9.2.2.2, 9.4.2.2), and one that a
// runtime index forced into storage (Lowerer::const_table_signal) is in `sigmap`
// but still never changes.
struct SensitivityCollector : ASTVisitor<SensitivityCollector, VisitFlags::AllGood> {
    using SigMap = ankerl::unordered_dense::map<const ValueSymbol*, ir::Signal>;

    const SigMap&                          sigmap;
    SensitivityMode                        mode;
    // The first query of a constraint block's mode that a process sensitive to this walk cannot
    // wake on (see handle(CallExpression)); null when there is none. The caller refuses it.
    const CallExpression*                  mode_read = nullptr;
    std::vector<ir::Signal>                reads;   // in first-seen order
    ankerl::unordered_dense::set<uint32_t> seen;    // dedup for `reads`
    ankerl::unordered_dense::set<uint32_t> written; // assignment targets / locals
    // Members that are the target of an assignment, through a handle or in a struct.
    ankerl::unordered_dense::set<const slang::ast::Symbol*> written_members;
    // What a call can change without an assignment to it: the object of a built-in method
    // that reorders or resizes, and a `ref` argument. A task's writes are not walked at all.
    ankerl::unordered_dense::set<const slang::ast::Symbol*> call_written;
    bool                                                    calls_task = false;
    void                                                    note_call_writes(const CallExpression& c);
    // The body being walked: the process's own, or a callee's.
    CalleeScope scope{ .inferred = true };
    // User functions already descended into, so a function called from several
    // sites (or a recursive one) is walked at most once for each handle.
    EnteredBodies entered;
    // Members read through a handle; see HandleReads.
    HandleReads handles;
    // Members of an interface that a function of it assigns by their own names.
    std::vector<VifRead> written_bare;
    // Members of interfaces written, through a handle or by name.
    ankerl::unordered_dense::set<const slang::ast::Symbol*> written_vif;

    // Creates a STATIC class property's module-signal storage and returns it
    // (Lowerer::declare_static_prop). That storage is minted LAZILY -- at the first
    // reference, or eagerly only for a property that has an initializer -- so a
    // sensitivity walk resolving through `sigmap` alone finds nothing for a
    // property this walk is the first to reach, and drops the read SILENTLY. For a
    // `wait` that is an empty event list, i.e. a permanent park (LRM 9.4.3) whose
    // existence depends on the order the enclosing bodies happen to be lowered in.
    // Resolving here rather than in a pre-pass is what keeps the two exactly in
    // step: the pre-pass would have to re-derive this walk's descent rules.
    // The same for a static local of a class method a hierarchical name reaches
    // before its body is built (Lowerer::declare_method_static). Both resolve
    // through Lowerer::signal_of.
    slang::function_ref<ir::Signal(const ValueSymbol&)> declare_static;

    SensitivityCollector(const SigMap&                                       m,
                         SensitivityMode                                     mode,
                         slang::function_ref<ir::Signal(const ValueSymbol&)> declare_static = {})
      : sigmap(m)
      , mode(mode)
      , declare_static(declare_static) {}

    std::optional<ir::Signal> lookup(const ValueSymbol& sym);

    // Walking a declaration initializer or a `with` clause. The class properties read
    // there wait for mark_stable_handles, and the functions entered from there are noted
    // apart (entered_inner).
    bool                           in_inner_expression = false;
    std::vector<const Expression*> inner_props;
    EnteredBodies                  entered_inner;

    // Set VifRead::stable_handle, once the whole body has been walked.
    void mark_stable_handles();

    void record_read(const ValueSymbol& sym);

    void mark_written(const ValueSymbol& sym);

    void record_write(const Expression& lhs);

    void read_value(const Expression& e, const ValueSymbol& sym);

    // `release` and `deassign` read nothing of their target (LRM 9.2.2.2.1, 9.4.2.2).
    void handle(const slang::ast::ProceduralDeassignStatement&) {}

    void handle(const NamedValueExpression& nv);

    void handle(const HierarchicalValueExpression& hv);

    void handle(const StreamingConcatenationExpression& sc);

    void handle(const ConversionExpression& c);

    void handle(const AssignmentExpression& a);

    void handle(const TimedStatement& t);

    void handle(const BlockStatement& blk);

    void handle(const UnaryExpression& u);

    void handle(const VariableDeclStatement& d);

    void handle(const ForLoopStatement& f);

    void handle(const CallExpression& c);

    void handle(const MemberAccessExpression& ma);

    // The object expression of a member read or written through a handle: a plain read
    // of the handle, except that `always_comb` adds nothing for a class object
    // (LRM 9.2.2.2.1: "References to class objects and method calls of class objects
    // do not add anything to the sensitivity list of an always_comb").
    void read_object(const Expression& obj);
};

// Whether an expression may be evaluated even when its value turns out not to
// be needed. The one consumer is the `?:` strategy choice: LRM 11.4.11 forbids
// evaluating the unchosen arm of a DEFINITE condition, but for a speculation-safe
// arm the extra evaluation is unobservable and keeps the branchless packed select.
//
// This is a WHITELIST, and the polarity is the whole point. It used to be a
// blacklist of three AST node kinds (a call, an embedded assignment, an
// increment / decrement), which fails OPEN: every construct clotho lowers to a
// trapping runtime check silently became a wrong answer at this one site. Five
// such traps exist and not one of them is a call, an assignment or an increment --
// a null class-handle deref (`(h == null) ? -1 : h.x` fataled), a null
// virtual-interface deref (Ir.h's IfaceSignal), a read of a non-active
// tagged-union member (LRM 11.9, rt_tagged_access), a read of a stale `ref`
// formal (LRM 13.5.2, rt_ref_stale), and `new src`'s virtual dispatch through a
// possibly-null source. A whitelist fails CLOSED instead: an unlisted kind merely
// takes the branching path, which is correct for every expression by construction
// (lower_lazy_conditional is the only LRM-exact path). So the cost of being
// conservative is one SelectLazy, and the cost of being wrong is a fatal on legal
// code.
//
// Deliberately SAFE, because each has an LRM-defined value and no trap: an
// out-of-range index into a fixed / dynamic array or queue (x, or the element
// default -- backend Guarded), a read of a missing associative-array key (the
// element default), integer divide / modulo by zero (all-x -- lower_divmod guards
// the divisor), real divide by zero (IEEE inf / NaN), and a string index out of
// range (0).
//
// The ambiguous-condition case is unaffected either way: LRM 11.4.11 Table 11-20
// requires BOTH arms there, and lower_lazy_conditional's x region evaluates both
// exactly as the eager select did.
struct SpeculationScan : ASTVisitor<SpeculationScan, VisitFlags::Expressions> {
    bool unsafe = false;

    // The generic hook. slang's ASTVisitor routes a node with no specific overload
    // through a templated handler, which is exactly what a whitelist needs: a
    // future ExpressionKind is unsafe until someone lists it. Children are visited
    // only after this node itself is cleared.
    template<typename T>
    void handle(const T& node) {
        if (unsafe) {
            return;
        }
        if constexpr (std::is_base_of_v<slang::ast::Expression, T>) {
            if (!node_safe(node)) {
                unsafe = true;
                return;
            }
        }
        visitDefault(node);
    }

    static bool node_safe(const slang::ast::Expression& e);

    static bool is_ref_formal(const slang::ast::Symbol& sym);

    static bool member_base_safe(const MemberAccessExpression& ma);
};

bool is_speculation_safe(const slang::ast::Expression& e);

// Whether an expression calls a user subroutine -- a function, a task or a class
// method, anything but a system function -- anywhere in its tree. The call's
// callee body is not part of the expression, so it is not walked.
struct UserCallScan : ASTVisitor<UserCallScan, VisitFlags::Expressions> {
    bool found = false;

    void handle(const CallExpression& call) {
        if (!call.isSystemCall()) {
            found = true;
            return;
        }
        visitDefault(call);
    }
};

bool has_user_call(const slang::ast::Expression& e);

// Whether evaluating `e` can do more than give its value: it has an assignment or a call that is not known to only
// read.
bool may_have_effect(const slang::ast::Expression& e);

// The module instance a scope depends on (its body, or the root for a scope outside
// every instance and package), or null for a package or `$unit` scope. See Scans.cpp.
const slang::ast::Scope* enclosing_instance_scope(const slang::ast::Scope* s);

// The scope whose unit holds what `scope` declares: its instance body, or else the
// package or `$unit` that declares it. Null for a scope in neither.
const slang::ast::Scope* unit_frame(const slang::ast::Scope* scope);

// `sym`'s path as its unit names it, which is what an import names it by: the
// scopes from `frame` (the scope `unit_frame` gives; its own segment is dropped)
// down to `sym`, or from the root when `frame` is null, as slang writes a
// hierarchical path. It differs from slang's in one respect: a class's segment
// is its name and the arguments of a specialization (LRM 8.25), each argument
// written as the type or value it is, qualified like the path, so that two
// specializations of one class never share a path and one specialization has the
// same path wherever it is reached. slang writes an argument that is a typedef
// declared in a generic class without the class's own arguments, and a class
// argument without its scope. See Scans.cpp.
std::string unit_path(const slang::ast::Symbol& sym, const slang::ast::Scope* frame);

// Whether the implicit return variable of a STATIC function (LRM 13.4.1, 13.4.2)
// has to be persistent storage. It keeps its value from call to call, but that is
// only observable if some call can see the value an earlier one left: the body
// reads it, or returns it, on a path that has not overwritten it first, or the
// function can be re-entered through its own body, where a nested call's value is
// what the outer one finds. A function that overwrites it on every path before
// any read, and cannot re-enter, behaves the same with a fresh cell per call, which
// costs nothing. Anything the analysis does not model counts as observable.
bool static_return_needs_storage(const slang::ast::SubroutineSymbol& sub);

// Detects whether an expression reads any symbol in a given set (used to find
// frame-local / formal-argument references in an event operand).
struct LocalRefDetector : ASTVisitor<LocalRefDetector, VisitFlags::AllGood> {
    const ankerl::unordered_dense::map<const slang::ast::ValueSymbol*, uint32_t>* locals;
    bool                                                                          found = false;

    void check(const slang::ast::ValueSymbol& sym);
    void handle(const NamedValueExpression& nv);
    void handle(const HierarchicalValueExpression& hv);
};

// Every value symbol an expression references. Used by BoxCandidateScan below, which
// needs the references of a fork child before any storage exists to filter them
// against.
struct ValueRefScan : BodyVisitor<ValueRefScan> {
    using BodyVisitor<ValueRefScan>::handle;

    ankerl::unordered_dense::set<const slang::ast::ValueSymbol*>* out;
    // Set when a bare non-static class property is referenced, i.e. a read through the
    // enclosing method's implicit `this`. Optional: only BoxCandidateScan cares.
    bool* implicit_this = nullptr;

    void handle(const VariableDeclStatement& d);

    void handle(const CallExpression& call);

    void handle(const NamedValueExpression& nv);
    void handle(const HierarchicalValueExpression& hv);

    void take(const slang::ast::ValueSymbol& sym);
};

// Whether `blk` is a fork of any join kind. A LABEL changes neither this nor the
// shape below: `fork : guard a; b; join` still carries its children as the body's
// top-level statements, so keying on blockKind is what keeps a labelled fork -- the
// shape uvm_objection.svh:818 uses -- on the same path as a bare one.
inline bool is_fork_block(const BlockStatement& blk) {
    return blk.blockKind == StatementBlockKind::JoinAll || blk.blockKind == StatementBlockKind::JoinAny ||
           blk.blockKind == StatementBlockKind::JoinNone;
}

// A fork body's top-level statements, in source order: the members of its
// StatementList, or the single statement, or nothing at all for an empty body.
// A callback rather than a returned vector because every caller walks it once.
template <typename F>
inline void for_each_fork_stmt(const BlockStatement& blk, F&& fn) {
    if (blk.body.kind == StatementKind::List) {
        for (const Statement* s : blk.body.as<StatementList>().list) {
            fn(*s);
        }
    } else if (blk.body.kind != StatementKind::Empty) {
        fn(blk.body);
    }
}

// Every symbol a fork child references anywhere in a body: the candidates for a
// capture box (docs/design/processes.md). Run over a body before it is lowered,
// because a boxed variable is boxed for every access, the ones before the `fork`
// included, and so has to be known when its declaration is reached.
//
// Deliberately an over-approximation: it collects every reference, a module signal,
// a static and a variable the child itself declares among them. What boxes is decided
// where the body's own formals are known (install_capture_boxes) and where one of its
// automatics is declared (box_if_captured), and neither is reached for a symbol that
// is not the body's own.
//
// EVERY fork kind, `join` included. The storage a capture needs is not a property of
// the join kind -- it is a property of the capture, and the fat `ArgDir::Ref` ABI could
// carry only a packed integral or a dynamic array, which is why `join` refused a
// string / real / unpacked / queue / handle local outright. `join`'s "the parent
// outlives every child" also has one real counterexample: `kill` on a joining parent
// (docs/design/processes.md), which left a child holding a pointer into a freed
// coroutine frame. One storage rule for all three kinds retires both problems, and
// costs nothing in a body whose forks capture nothing.
struct BoxCandidateScan : BodyVisitor<BoxCandidateScan> {
    using BodyVisitor<BoxCandidateScan>::handle;

    ankerl::unordered_dense::set<const slang::ast::ValueSymbol*> candidates;
    // A child reads a class property of the enclosing method through the implicit
    // `this`. The handle it needs is the method's own `this` automatic, which is not a
    // ValueSymbol this scan can name (it hangs off the SubroutineSymbol), so it travels
    // as a flag and install_capture_boxes resolves it against `sub.thisVar`.
    bool implicit_this = false;

    void handle(const BlockStatement& blk);
};

// Collects what a `fork` child body reads or writes out of the ENCLOSING
// subroutine's frame (LRM 9.3.2 with 13.4.2): a child is lowered into its own
// coroutine with its own frame, so every such symbol has to be passed in as a
// ref formal (lower_fork / build_fork_child). Deduped and kept in first-reference
// order, because that order IS the child's formal order.
//
// A bare property reference inside a class method captures the enclosing method's
// `this`, and nothing else: value_lvalue re-roots such a reference at the `this`
// automatic, so that automatic is the frame symbol the child needs. `this` is a real
// slang ValueSymbol (SubroutineSymbol::thisVar) living in localmap like any other
// automatic, so it is captured by exactly the same machinery -- an explicit `this.p`
// already arrived that way.
struct ForkCaptureDetector : BodyVisitor<ForkCaptureDetector> {
    using BodyVisitor<ForkCaptureDetector>::handle;

    const ankerl::unordered_dense::map<const slang::ast::ValueSymbol*, uint32_t>* locals;
    // Boxed captures are NOT in `locals`: a boxed declared local has no frame slot of
    // its own, precisely so nothing initializes the variable through a slot typed as
    // the box. They are still this frame's, so they still have to be captured.
    const ankerl::unordered_dense::set<const slang::ast::ValueSymbol*>* boxed = nullptr;
    // The enclosing method's `this` automatic, when there is one.
    const slang::ast::ValueSymbol*                                      this_var = nullptr;
    std::vector<const slang::ast::ValueSymbol*>                         captured;

    void check(const slang::ast::ValueSymbol& sym);
    void handle(const NamedValueExpression& nv);
    void handle(const HierarchicalValueExpression& hv);

    void handle(const VariableDeclStatement& d);

    void handle(const CallExpression& call);

};

// Detects everything an assertion action block may not contain, for
// Lowerer::require_reactive_safe and Lowerer::require_finish_inlinable. File
// scope rather than a local struct: the statement whitelist below has to be a
// member template, and a local class may not have one ([temp.mem]).
struct ReactiveSafetyChecker : ASTVisitor<ReactiveSafetyChecker, VisitFlags::AllGood> {
    // An action block is lowered TWICE, into two contexts that can run different
    // things, so this walk runs once per copy and is told which one it is looking
    // at. That split is the shape of the whole check: suspending used to
    // disqualify a construct outright, and now disqualifies it in one copy only.
    //
    //  * `Pended` is the copy a verdict hands to the Reactive region as its own
    //    coroutine (build_action_body, emit_action_pends). It MAY suspend. A
    //    parked coroutine records the region it parked from, and every wake path
    //    -- a static subscription, the timer wheel, a join record -- pushes the
    //    handle onto the ring that handle names rather than onto the Active one
    //    (emit_wake_push, src/ir/llvm/sched/Scheduler.cpp), so a body that blocks on an
    //    event comes back in Reactive. LRM 24.3.1 asks for exactly that, and asks
    //    it of the THREAD rather than of the wake site -- said there of the region
    //    set's other inhabitant, a program block, which clotho already runs this
    //    way; 4.4.2.6 makes an action block a thread of the same region set, and
    //    4.4.2.7 is the special case of it for `#0`.
    //
    //  * `Inlined` is the end-of-trace copy of the FAIL action, and only a STRONG
    //    property has one: LRM 16.12.2 makes an attempt the trace ended
    //    underneath a failure, and Final is past the last time slot's Reactive
    //    drain, so emit_monitor_finish lowers the action straight into a Final
    //    process instead of pending a body nothing would resume. That process is
    //    resumed exactly once and then destroyed (emit_run_once in
    //    ir/llvm/RootTables.cpp), and no later region exists to bring it back -- so a
    //    suspension there drops everything after it without a word.
    //
    // A nonblocking assignment and a nonblocking event trigger are the two
    // constructs that survive into the inlined copy while doing nothing there.
    // Both are correct rather than dropped: the region they would commit in is
    // past, and LRM 9.2.3 gives a `final` block the same deal, so an NBA cannot
    // commit there either.
    enum class Copy : uint8_t { Pended, Inlined };

    // Which of the two copies this walk is checking.
    Copy copy = Copy::Pended;
    // The first offending construct, empty while the walk stays clean.
    std::string reason;
    Code        code = internal_error_code;

    // Why a construct cannot appear in the copy being walked. Every rejection
    // names one, because "not supported" alone does not tell the reader what is
    // missing and therefore what would have to be built.

    // A suspension in the inlined copy. The remedy is spelled out because the
    // cause is not where the user is looking: the action block is fine, and it is
    // the property's STRENGTH that gives it a second home in Final.
    static constexpr std::string_view kFinalCopy =
      "a strong property makes an attempt still pending at the end of the trace a failure (LRM "
      "16.12.2), and that failure runs its action inside a `final` process, which is resumed "
      "exactly once and then destroyed -- so everything after the suspension would be dropped "
      "silently. Weaken the property or take the suspension out of the action block";

    void reject(Code rule, std::string_view what, std::string_view why);

    void suspends(std::string_view what);

    // Templated on the concrete leaf type rather than taking a plain
    // `const Statement&`: slang's visitDefault only descends from a final class,
    // so a base-typed parameter could not continue the walk.
    template<std::derived_from<Statement> T>
    void handle(const T& s) {
        switch (s.kind) {
            // Zero-time and side-effect-local: control flow, blocking assignment,
            // and the display / severity calls an action block is written with.
            case StatementKind::Empty:
            case StatementKind::List:
            case StatementKind::Conditional:
            case StatementKind::Case:
            case StatementKind::PatternCase:
            case StatementKind::ExpressionStatement:
            case StatementKind::VariableDeclaration:
            case StatementKind::Break:
            case StatementKind::Continue:
            case StatementKind::ForLoop:
            case StatementKind::RepeatLoop:
            case StatementKind::ForeachLoop:
            case StatementKind::WhileLoop:
            case StatementKind::DoWhileLoop:
            case StatementKind::ProceduralAssign:
            case StatementKind::ProceduralDeassign:
                break;
            case StatementKind::Block:
                // A fork is a suspension and nothing more. Not the region: the join
                // record parks the parent as a handle and its wake carries that
                // handle's region, and a child is resumed inline at the spawn
                // (lower_fork_inst), so a child never goes through a ring at all.
                // And no longer the frame either: an action block is lowered as a
                // task body, and a child now reaches the enclosing body's locals
                // through ref formals (lower_fork). What is left is the inlined
                // copy's missing second resume, which is what suspends() names.
                //
                // `join_none` is the exception: it never parks the parent, which
                // walks straight past the fork, so it is not a suspension at all.
                // Its children DO go through a ring (they are pushed rather than
                // resumed inline), but each carries its own home region, which is
                // exactly what the parked-handle tag is for.
                if (const auto bk = s.template as<BlockStatement>().blockKind;
                    bk != StatementBlockKind::Sequential && bk != StatementBlockKind::JoinNone) {
                    suspends("a fork");
                }
                break;
            case StatementKind::ImmediateAssertion:
                if (s.template as<ImmediateAssertionStatement>().isDeferred) {
                    reject(E(349),
                           "a deferred immediate assertion",
                           "it matures in the Observed region, which reactive code is already "
                           "past, so the report would never be flushed");
                }
                break;
            case StatementKind::Timed:
                // Both flavours park the body as a handle, so both wakes know to
                // come back into Reactive: an event control (`@(posedge clk)`, `@e`,
                // `@(a or b)`) through an ordinary signal subscription, a delay
                // through the wheel. LRM 24.3.1 says the region travels with the
                // THREAD rather than with the wake site, which is what this relies
                // on; 4.4.2.7 is the special case of it for `#0`.
                suspends(s.template as<TimedStatement>().timing.kind == TimingControlKind::Delay
                           ? "a delay"
                           : "an event control");
                break;
            case StatementKind::Wait:
                // `wait (cond)` lowers to a level-sensitive park on every signal the
                // condition reads (lower_wait_stmt) -- subscriptions like any other,
                // so the wake knows where to come back to. An already-true condition
                // does not suspend at all, but this cannot tell which, and the
                // pended copy allows both.
                suspends("a wait");
                break;
            case StatementKind::WaitOrder:
                // `wait_order` desugars to a park per stage (lower_wait_order), so
                // it suspends exactly like a `wait` and the pended copy allows it.
                suspends("a wait_order");
                break;
            case StatementKind::WaitFork:
                // Lowerable everywhere else (LRM 9.6.1), but not here, and for the
                // identity reason `disable fork` is refused below: an action block is
                // pended as a task body and runs on the MONITOR process's control
                // block, so the descendants it would wait for are the monitor's.
                reject(E(403),
                       "a wait fork",
                       "the descendants it would wait for are the monitor process's, not the "
                       "assertion's: an action block runs on the monitor's thread");
                break;
            case StatementKind::ForeverLoop:
                // Still refused, and still not a region matter -- but the old reason
                // (a reactive body is resumed once) is no longer why. A body may now
                // be resumed as often as it suspends; what it may not do is never
                // finish. With no timing control inside it, the drain that resumed
                // it never gets control back at all; with one, the activation never
                // completes, so its coroutine frame is never released -- and there
                // is one activation per verdict that pends it.
                reject(E(404),
                       "a forever loop",
                       "it never returns, so the region drain that resumed it never regains "
                       "control and the body's frame is never released");
                break;
            case StatementKind::EventTrigger:
                // Allowed, both spellings. Neither suspends the process that writes
                // it, so neither needs a region of its own: `-> e` fires now and its
                // waiters land on the rings their own handles name, and `->> e`
                // stages a pending trigger that Re-NBA fires (re_nba.commit) with
                // the drain re-settling the Active set afterwards, so a waiter woken
                // by either still runs inside this time slot.
                break;
            case StatementKind::Disable:
                // Not the region, and no longer a form problem either: a `disable`
                // suspends nothing, so no wake is involved, and the remote form does
                // not care where it runs -- it marks the activations on a target's
                // list and pushes their handles. Both copies of an action block are
                // ordinary bodies to it (the pended one a task body, the inlined one a
                // Final process), and a block the action block itself opens is on the
                // same list footing as one in a task. lower_disable still refuses what
                // it refuses everywhere else.
                break;
            case StatementKind::DisableFork:
                // Lowerable everywhere else (LRM 9.6.3, docs/design/processes.md
                // ), but not here, and the reason is identity rather than region: an
                // action block is not a thread of its own -- it is pended as a task
                // body and runs on the monitor process's control block -- so the
                // descendants it would end are the monitor's, which is not what the
                // statement means.
                reject(E(378),
                       "a disable fork",
                       "the descendants it would end are the monitor process's, not the "
                       "assertion's: an action block runs on the monitor's thread");
                break;
            default:
                // The whitelist's floor, and what it now asks. Suspending is no
                // longer disqualifying, so "clotho cannot prove it is zero-time" is
                // no longer the requirement: what is left is that every suspension
                // the body reaches must park somewhere a reactive region brings it
                // back from, and that the inlined copy reaches none at all. An
                // unrecognized statement kind may fail either, and "the walk did not
                // recognize it" is no evidence that it does not.
                if (copy == Copy::Inlined) {
                    reject(E(40), "a statement clotho cannot prove suspension-free", kFinalCopy);
                } else {
                    reject(E(354),
                           "this statement",
                           "clotho cannot tell whether it suspends, and a suspension is correct in "
                           "reactive code only where the wake that ends it names the region to come "
                           "back into");
                }
                break;
        }
        visitDefault(s);
    }

    void handle(const AssignmentExpression& a);

    void handle(const CallExpression& c);
};

// The verdict of LRM 16.14.6 clock inference, per concurrent assertion: which
// event control slang picked as the assertion's clock. Both sides are SYNTAX
// nodes, not AST nodes, and that is the whole point of the table.
//
// slang analyses an instance body once and skips every instance whose body is an
// exact duplicate of it (InstanceSymbol::getCanonicalBody), while clotho lowers
// each instance's own body -- distinct Statement and ValueSymbol objects per
// instance. So an AST-keyed table would miss for every duplicate, and its AST
// *values* would name the canonical instance's `clk` rather than this one's. The
// syntax is shared by construction, so keying and answering in syntax makes the
// verdict transferable, and the Lowerer re-resolves it against the procedure it
// is actually lowering (see lower_concurrent_assertion).
//
// A null value means "two elaborations of this same source disagreed": the
// verdict is then unusable and the assertion is refused rather than guessed at.
//
// Filled by lower_compilation from the analysis pass that already runs for the
// dataflow diagnostics, and read rather than recomputed: inference is a
// whole-procedure dataflow question -- 16.14.6 requires that no term of the
// candidate event appear anywhere else in the procedure -- so the
// statement-local walk a Lowerer does cannot answer it.
using InferredClockMap =
  ankerl::unordered_dense::map<const slang::syntax::SyntaxNode*, const slang::syntax::SyntaxNode*>;

class Lowerer;

// Design-wide class type ids (LRM 8.16). One id per slang ClassType, minted on
// demand: a class has one symbol per id, which is what a `$cast` compares, so the same class reached through two
// Lowerers
// -- which intern it as two nominal Refs (see class_type_cache_) -- must still
// answer with one id. Nothing orders or packs the ids, so minting one needs no
// view of the design beyond the class itself.
struct ClassIds {
    ankerl::unordered_dense::map<const slang::ast::ClassType*, uint32_t> ids;
    uint32_t                                                             next = 0;
    // IfaceClass::table_id, by declaration (class_decl_id) and methods (iface_methods).
    std::map<std::pair<uint32_t, std::vector<std::string_view>>, uint32_t> iface_tables;
    // The methods a handle of an interface class can call, in the order of ir::IfaceTable::methods.
    ankerl::unordered_dense::map<const slang::ast::ClassType*, std::vector<std::string_view>> iface_methods;
    // The ids of the declarations classes come from, by syntax or, for a built-in class, symbol.
    ankerl::unordered_dense::map<const void*, uint32_t> decls;
    uint32_t                                            next_decl = 0;
};

// The functions that streams call on objects (StreamObjects.cpp), shared by every Lowerer.
struct ObjectStreams {
    enum class Op : uint8_t {
        Put,     // appends the members to the stream on top of the buffers
        Measure, // adds their bits, and finds the first part that grows
        Fill,    // takes them from the stream
        Copy,    // makes a copy of the object and of those it refers to (Lowerer::ObjectCopies)
        Store,   // assigns to the members what a stream has written to those of the copy
        // Where a reference refers to a part of the object: gives `value` that part of the copy, or the reverse.
        ReadRef,
        WriteRef,
    };
    // What a function does. `type` is that of the reference of ReadRef and WriteRef.
    struct Kind {
        Op      op;
        bool    by_handle                      = false; // Lowerer::ObjectWalk::by_handle
        ir::Ref type                           = ir::Ref::Invalid;
        auto    operator<=>(const Kind&) const = default;
    };

    struct Function {
        Lowerer*                     lowerer;
        const slang::ast::ClassType* cls;
        ir::Ref                      ref;
        Kind                         kind;
        ir::FunctionId               id;
    };
    struct Target {
        ir::Ref        ref;
        ir::FunctionId function;
        uint32_t       depth;
    };
    struct Dispatcher {
        std::optional<ir::FunctionId>                              id;
        ir::Ref                                                    any_class = ir::Ref::Invalid;
        std::vector<Target>                                        classes;
        ankerl::unordered_dense::set<const slang::ast::ClassType*> known;
        // The classes of the handles that it is called on, by class_family (StreamObjects.cpp).
        ankerl::unordered_dense::set<const void*> roots;
    };

    std::map<Kind, Dispatcher>                                              dispatchers;
    std::map<std::pair<const slang::ast::ClassType*, Kind>, ir::FunctionId> functions;
    std::vector<Function>                                                   pending;
    // The classes and constructors that streams are in, and, for each class with hidden members that an object in a
    // stream has a handle of, the function that tells from which of them it can be streamed.
    std::vector<const slang::ast::Scope*>                  scopes;
    std::map<const slang::ast::ClassType*, ir::FunctionId> access;
    ir::Ref                                                copies = ir::Ref::Invalid; // the type of ObjectCopies::table
    std::optional<ir::FunctionId>                          find;                      // Lowerer::find_object
};

// The root instance whose hierarchy contains `scope` (a subroutine's, or the scope
// of a declaration), null when it sits in none: a package's or `$unit`'s.
const InstanceSymbol* owning_top(const slang::ast::Scope* scope);
const InstanceSymbol* owning_top(const slang::ast::SubroutineSymbol& sub);

// The tasks and functions one top-level module's instances declare and something
// outside that top calls by hierarchical name (LRM 23.7): `same.check_time()` in
// `top`. One body serves every caller, and the top that declares it lowers it, so
// its statics belong to that instance (LRM 13.4.2) whichever top reaches it first.
// A caller lowered before that top reserves the function and the owner fills it.
// Filled by collect_foreign_calls before any top is lowered and shared by every
// Lowerer, like UnitOwners.
struct ForeignCalls {
    struct Fn {
        ir::FunctionId id{};
        bool           reserved = false;
        bool           built    = false;
    };
    ankerl::unordered_dense::map<const slang::ast::SubroutineSymbol*, Fn> fns;
    // The keys of `fns` in the order the design names them, so the owner builds
    // them in the same order every run.
    std::vector<const slang::ast::SubroutineSymbol*> order;
};

// Every foreign call of a design with several tops. A design with one top has none
// a hierarchical name could make: it is the only top there is.
void collect_foreign_calls(const slang::ast::RootSymbol& root, ForeignCalls& out);

// Which unit declares what, for partition (ir/Partition.h). Shared by every
// Lowerer of one design, like ClassIds: the globals Lowerer registers the static
// units, each top's Collect pass registers its instance bodies, and every
// Lowerer attributes the functions and unscoped signals it creates.
struct UnitOwners {
    ir::Attribution attribution;
    // The unit an instance body, package or compilation unit declares.
    ankerl::unordered_dense::map<const slang::ast::Scope*, ir::Owner> scopes;
    // Import names already given, keyed "<owner kind>:<owner index>:<name>",
    // with how many times (own_function).
    ankerl::unordered_dense::map<std::string, uint32_t> names;
    // The variables of packages and `$unit` that have a signal (register_unit_signal).
    ankerl::unordered_dense::set<const slang::ast::Symbol*> unit_variables;
    // The signals of the statics whose declaration initializer is lowered or being lowered
    // (Lowerer::ensure_static_init). Unset until every top is collected: an initializer is
    // code, and none is lowered before that.
    std::optional<ankerl::unordered_dense::set<uint32_t>> initialized_statics;
    // The companion signals made so far (companion_signal), keyed
    // "<signal><suffix>".
    ankerl::unordered_dense::map<std::string, ir::Signal> companions;
    // Specializations (note_specialization). Dense ids, minted per canonical
    // body; an instance scope records its id and whether its body is a
    // duplicate slang did not visit; a (parent specialization, child ordinal)
    // pair names the specialization of that child.
    struct Spec {
        uint32_t spec      = 0;
        bool     duplicate = false;
    };
    ankerl::unordered_dense::map<const slang::ast::InstanceBodySymbol*, uint32_t> body_specs;
    ankerl::unordered_dense::map<uint32_t, Spec>                                  scope_specs;
    ankerl::unordered_dense::map<uint64_t, uint32_t>                              child_specs;

    uint32_t body_spec(const slang::ast::InstanceBodySymbol& body) {
        return body_specs.try_emplace(&body, static_cast<uint32_t>(body_specs.size())).first->second;
    }
};

// Design-wide registry backing virtual interfaces (LRM 25.9).
//
// slang resolves `vif.sig` against a PLACEHOLDER instance body it caches once per
// (interface definition, parameter values) -- never against a real elaborated
// instance -- so the member symbol a vif access hands over is in no `sigmap_`.
// `instances` records every real interface instance of the design, with its scope
// and its own members by name; a placeholder is matched to one of them by
// `InstanceBodySymbol::hasSameType`, which is exactly the LRM's type identity
// (same definition, all parameter values equal). That REPRESENTATIVE supplies the
// def-local field index; the handle supplies the instance.
//
// Design-wide, and shared by every Lowerer, because the interface is elaborated
// under one top while the class method that dereferences the handle may be
// lowered by another (a package-scope class body lowers on the shared Lowerer).
// One clockvar of an interface's clocking block, as reachable through a handle:
// the sampled storage a read yields and the two slots a synchronous drive writes
// (LRM 14.16). All three are ordinary per-instance signals in the interface's
// scope, so the handle addresses them like any other member.
struct VifClockVar {
    ir::Signal sampled{ 0 };
    ir::Signal drive_val{ 0 };
    ir::Signal drive_pend{ 0 };
    bool       drives = false;
};

class Lowerer;
class ConstraintBuilder;

// The constraint expression being lowered into a scratch builder, for translation into a
// model (Constraints.cpp): what lowering asks before it lowers an expression or a variable.
struct ConstraintScope {
    hir::Builder* scratch = nullptr;

    // The value in `scratch` that stands for `e`, whose value the model is given.
    virtual std::optional<ir::Index> input(const slang::ast::Expression& e, hir::Builder& b) = 0;
    // The place in `scratch` that stands for `vs`, a variable of the model.
    virtual std::optional<ir::Place> variable_place(const slang::ast::ValueSymbol& vs, hir::Builder& b) = 0;
    // The same for a place that `e` names: a random variable or an array.
    virtual std::optional<ir::Place> lvalue(const slang::ast::Expression& e, hir::Builder& b) = 0;
    // Called with the value `v` of each rvalue `e` that lowering makes in `b`.
    virtual void read(const slang::ast::Expression& e, ir::Index v, hir::Builder& b) = 0;
    // The number of elements `array` has where it is not the number it holds: a solve chooses it.
    virtual std::optional<ir::Index> element_count(const slang::ast::Expression& array, hir::Builder& b) = 0;
    // Called with the converted divisor `d` of `right`, the divisor of a `/` or `%` lowered in `b`.
    virtual void divisor(const slang::ast::Expression& right, ir::Index d, hir::Builder& b) = 0;
    // Whether an input is being lowered: its arms of `?:` are lowered only where they are chosen.
    virtual bool in_input() const = 0;

protected:
    ~ConstraintScope() = default;
};

struct VifInstance {
    const slang::ast::InstanceBodySymbol* body  = nullptr;
    uint32_t                              scope = 0;
    // The Lowerer that elaborated it, which lowers its subroutines.
    Lowerer* lowerer = nullptr;
    // Body-level signals by name, plus each clocking block's event under the
    // block's own name. Keys are OWNED strings because a clockvar's key is
    // qualified ("cb.d"): an unqualified one would collide with a body-level `d`
    // and silently hand back the live signal instead of the sampled one.
    ankerl::unordered_dense::map<std::string, ir::Signal>  members;
    ankerl::unordered_dense::map<std::string, VifClockVar> clockvars;
    // The same body-level members by SYMBOL, for a member found by its position
    // (a generate block's).
    ankerl::unordered_dense::map<const slang::ast::ValueSymbol*, ir::Signal> syms;
};

// A subroutine that a call through a handle names (LRM 25.9).
struct VifMethod {
    // The interface type, and the subroutine's position in it (member_ordinal_path).
    const slang::ast::InstanceBodySymbol* body = nullptr;
    std::vector<uint32_t>                 path;
    // What the calls are typed by (VirtualCallInfo::func). It never runs.
    ir::FunctionId signature{};
    // Some call of it is in a body that an unsupported construct cannot turn into a
    // run-time fatal stub, so the same construct in a target refuses the design.
    bool required = false;
    bool built    = false;
};

// Which storage of an interface member a handle access means.
enum class VifPart : uint8_t {
    Signal, // the signal the member declares, or a clocking block's event
    Sampled,
    DriveValue,
    DrivePending,
};

// A member reached through a handle: its slot in Module::vif_slots, and the signal of the
// first instance, which stands for the member's type.
struct VifRef {
    uint32_t   slot = 0;
    ir::Signal rep{};
};

// Every interface instance of the design. A handle can hold any of them, whichever top uses
// it (LRM 25.9), so a body that reads the list needs all of them. Collect adds each top's
// instances, and seal() ends that. Reading before it or adding after it is an internal error.
class VifInstances {
public:
    void add(VifInstance inst);
    void                         seal();
    std::span<const VifInstance> all() const;

private:
    std::vector<VifInstance> list_;
    bool                     sealed_ = false;
};

// The slot of `entries` for the item at `path` (member_ordinal_path) of the interface type
// `body`. Two uses through handles mean one item only when type and position match; `also`
// narrows that for entries that hold more than one thing per position.
template<class Entry, class Also>
std::optional<uint32_t> find_vif_item(const std::vector<Entry>&             entries,
                                      const slang::ast::InstanceBodySymbol& body,
                                      const std::vector<uint32_t>&          path,
                                      Also                                  also) {
    for (uint32_t k = 0; k < entries.size(); ++k) {
        const Entry& e = entries[k];
        if (e.path == path && e.body->hasSameType(body) && also(e)) {
            return k;
        }
    }
    return std::nullopt;
}

struct VifDefs {
    VifInstances instances;
    // Placeholder bodies named by a `virtual` declaration somewhere in the design.
    std::vector<const slang::ast::InstanceBodySymbol*> wanted;
    // By slot of Module::vif_methods.
    std::vector<VifMethod> methods;
    // By slot of Module::vif_slots: the member the slot is.
    struct Member {
        const slang::ast::InstanceBodySymbol* body = nullptr;
        std::vector<uint32_t>                 path; // member_ordinal_path
        VifPart                               part = VifPart::Signal;
    };
    std::vector<Member> members;
    // The slot each symbol and part was last found to have, so that an access need not
    // search `members`. Another placeholder's symbol for a member finds it there.
    ankerl::unordered_dense::map<std::pair<const slang::ast::Symbol*, VifPart>, uint32_t> slot_of;
    // How many bodies on the lowering stack can become run-time fatal stubs
    // (Lowerer::may_stub). Shared because a call chain crosses Lowerers.
    uint32_t stub_frames = 0;
    // Set while the targets that only stubbed bodies call are built: nothing lowered
    // then is needed, so all of it may be stubbed.
    bool stub_all = false;
};

// The ids handed to the textual `force` and procedural `assign` statements of one
// variable, 1-based: what its state signals hold while a statement owns it.
struct PcaSiteIds {
    uint32_t force  = 0;
    uint32_t assign = 0;
};

// Design-wide force / assign targets, shared by every Lowerer. The targets are found
// before anything lowers (scan_pca_targets), so every instance has its state
// (ir::SignalInfo::force) before any body that writes it is lowered, whichever top
// or Lowerer that body belongs to: a write through a handle may lower on the globals
// Lowerer.
//
// A variable's state lives beside it, in its own instance, and every instance of the
// variable's type under every top carries it (join_pca_targets): code shared between
// the instances then gates alike, and a virtual interface handle reaches the state of
// whichever instance it names at the same def-local position as the member.
//
// A `force` sets its site and writes unconditionally, plus arms a re-eval process that
// re-applies its RHS while its site stays active (last-force-wins); `release` clears the
// site and the value holds. A procedural `assign` (LRM 10.6.1) does the same one layer
// below: its writes are dropped while a `force` holds.
struct PcaTargets {
    // A member of an instance body some procedural block forces or assigns: every
    // instance of the body's type (hasSameType) gets state for the member at
    // `path` (member_ordinal_path). In scan order, so every instance appends its
    // states in the same order.
    struct Member {
        const slang::ast::InstanceBodySymbol* body;
        std::vector<uint32_t>                 path;
        bool                                  assign;
    };
    std::vector<Member> members;
    // A package, `$unit` or class-static variable some procedural block forces
    // or assigns: one instance, state allocated by the globals Lowerer.
    std::vector<std::pair<const slang::ast::ValueSymbol*, bool>> unscoped;
    // Flat signal -> the site ids handed out so far.
    ankerl::unordered_dense::map<uint32_t, PcaSiteIds> ids;
    // The internal variable of each `ref` port -> what it is connected to, whose storage it
    // shares (build_inout_aliases), under every top. Found with the targets.
    ankerl::unordered_dense::map<const Symbol*, const ValueSymbol*> shared_storage;

    // The variable whose storage `v` names, through any chain of `ref` ports.
    [[nodiscard]] const ValueSymbol& storage_of(const ValueSymbol& v) const;
};

// Walks the elaborated AST of one top module into an ir::Module.
class Lowerer : public hir::Storage {
public:
    // Whether the system function `name` gives a property of its operand's type or declaration
    // and does not read its value (LRM 20.6.2, 20.7).
    static bool is_query_sysfn(std::string_view name);
    // Whether the system function `name` computes a value from its arguments alone.
    static bool is_pure_bitvec_sysfn(std::string_view name);

    // The variable or net at the root of a chain of selects and members, or null when `e`
    // has no single named root.
    static const ValueSymbol* lvalue_root(const Expression& e);

    // `tick_fs` is the femtoseconds-per-wheel-tick (design-wide smallest time
    // unit), or 0 when no design unit set a timescale (unitless ticks).
    // `sources` shows the file names the simulation's banners print.
    Lowerer(ir::Module&          module,
            const SourceContext& sources,
            uint64_t             tick_fs,
            ir::SystemAccess     allow_system = ir::SystemAccess::Off)
      : module_(module)
      , tick_fs_(tick_fs)
      , allow_system_(allow_system)
      , sources_(sources) {}

    // Lowering runs the instance hierarchy twice. Signal registration must
    // precede body lowering across the *whole* design, not just up the tree:
    // a hierarchical reference (`top.u1.sig`, LRM 23.6) may point downward or
    // sideways to a signal whose instance is lowered later, and signal_of needs
    // it in sigmap_ already. So Collect walks the tree registering every signal
    // and building the scope tree; Emit walks it again lowering processes. The
    // two passes traverse identically, so per-scope signal order (and thus the
    // backend's state layout) is unchanged from a single interleaved pass.
    // Collect registers signals and builds the scope tree. Classify walks every
    // continuous driver (assign / net init / gate output / port copy) to detect
    // which nets gain multiple overlapping drivers (resolved_nets_), so Emit can
    // route those drivers to per-driver slots before it stores. Emit lowers the
    // behavioral members. All three traverse identically; only Collect creates
    // signals, so per-scope signal order (and the backend state layout) is
    // unchanged. A single-driver design does no work in Classify beyond the
    // driver-region bookkeeping it already did in Emit before.
    enum class Pass : uint8_t { Collect, Classify, Emit };

    void lower_instance(const InstanceSymbol& inst,
                        std::string_view      prefix,
                        Pass                  pass,
                        ir::InstanceScope*    node,
                        std::string_view      leaf_name);

    void collect_iface_members(const slang::ast::Scope& scope, VifInstance& rec, bool top_level);

    static std::vector<uint32_t> member_ordinal_path(const slang::ast::Symbol& m,
                                                     const slang::ast::Scope&  body);

    static const slang::ast::Symbol* symbol_at_path(const slang::ast::Scope&     body,
                                                    const std::vector<uint32_t>& path);

    void register_iface_instance(const slang::ast::InstanceBodySymbol& body, uint32_t scope);

    std::optional<VifClockVar> vif_clockvar(const slang::ast::ClockVarSymbol&     cv,
                                            const slang::ast::InstanceBodySymbol* named,
                                            std::string_view                      what);

    ir::Place vif_null_place(const slang::ast::Type& type, hir::Builder& b, ir::SourceLoc l);

    uint32_t iface_scope_of(const InstanceSymbol& inst);

    static const slang::ast::InstanceBodySymbol* vif_named_body(const Expression& handle);

    std::optional<VifRef> vif_member_signal(const slang::ast::Symbol&             member,
                                            const slang::ast::InstanceBodySymbol* named,
                                            std::string_view                      what);

    // The slot of `part` of `m`, a member of `placeholder`, made when first asked for. Nullopt
    // when no instance has it.
    std::optional<VifRef> vif_slot(const slang::ast::Symbol&             m,
                                   const slang::ast::InstanceBodySymbol& placeholder,
                                   VifPart                               part);
    // The signal of member `m` in one elaborated instance, at `path` in its body.
    std::optional<ir::Signal> vif_instance_signal(const VifInstance&           inst,
                                                  const slang::ast::Symbol&    m,
                                                  const std::vector<uint32_t>& path);
    std::optional<VifRef>     vif_read_rep(const VifRead& read);
    ir::Index lower_handle_ref(const HandleRef& handle, hir::Builder& b, ir::SourceLoc l);
    // The waits of `read` in an inferred sensitivity or a wait: its member in the
    // instance the handle holds (`recorded`, when the test took it), or in every
    // instance of the interface. `nullable`: a null handle parks on nothing.
    void push_vif_edges(const VifRead&             read,
                        std::optional<ir::Index>   recorded,
                        bool                       nullable,
                        hir::Builder&              b,
                        ir::SourceLoc              l,
                        std::vector<ir::WaitEdge>& edges);
    // The signals `read` may mean, for a process whose waits are signals alone.
    void add_vif_signals(const VifRead& read, std::vector<ir::WaitEvent>& out);

    std::optional<VifRef> vif_member_rep_quiet(const slang::ast::Symbol&             member,
                                               const slang::ast::InstanceBodySymbol* named);

    void collect_top(const InstanceSymbol& top, std::string_view prefix);

    void emit_top();

    // LRM 25.9. A call through a handle runs the body of the instance the handle names, so
    // every instance of the type gets its own body of each subroutine so called. Once every
    // top is lowered: until then a body can add a call.
    static void build_vif_targets(VifDefs& defs);

    // Ends the top that emit_top lowered, after build_vif_targets.
    void finish_top();

    void register_globals(const Compilation& comp, const RootSymbol& root);

    void init_globals(const Compilation& comp, const RootSymbol& root);

    void finalize_globals();

    void init_static_class_props(const Scope& scope);

    // The same for the package / `$unit` generics `top` specializes with a class one
    // of its modules declares: those belong to the module (is_global_scope), so the
    // globals pass skips them and this one runs them on the top that owns them.
    void init_local_class_specializations(const InstanceSymbol& top);

    void init_static_props_of(const std::vector<const ClassType*>& classes);

    const ankerl::unordered_dense::map<const ValueSymbol*, ir::Signal>& sigmap() const {
        return sigmap_;
    }

    void seed_signals(const ankerl::unordered_dense::map<const ValueSymbol*, ir::Signal>& seed);

    // Point this top's Lowerer at the shared globals Lowerer (the one
    // register_globals ran on), so a package/$unit-scope subroutine call can
    // delegate its lowering there instead of duplicating it per top (see
    // function_id's is_global_subroutine check). `g` must outlive every call
    // made through this Lowerer.
    void set_globals(Lowerer* g) {
        globals_ = g;
    }

    // The two numbers by which the parts of a solve, whose functions different Lowerers may
    // make, name the node `node` of a constraint, at `at` in the source: its offsets in its
    // buffer, and its index among the nodes of the design at those offsets, which copies that
    // slang makes of an operand, the uses of a macro and the specializations of a class share.
    // Neither holds a buffer number, which an edit of another file can shift: the code of a
    // unit does not depend on the rest of the design, so that its compiled object is found.
    std::pair<uint64_t, uint32_t> constraint_node(const void* node, slang::SourceRange at) {
        Lowerer& shared           = globals_ != nullptr ? *globals_ : *this;
        const auto [known, added] = shared.constraint_nodes_.try_emplace(node);
        if (added) {
            const uint64_t place = uint64_t{ at.start().offset() } << 32 | static_cast<uint32_t>(at.end().offset());
            known->second        = { place, shared.constraint_places_[place]++ };
        }
        return known->second;
    }

    // Point this Lowerer at the inference verdicts the analysis pass produced
    // (LRM 16.14.6). Null when the pass did not run -- lowering then only accepts
    // an explicit clocking event, which is a refusal rather than a wrong answer.
    // `clocks` must outlive every call made through this Lowerer.
    void set_inferred_clocks(const InferredClockMap* clocks) {
        inferred_clocks_ = clocks;
    }

    // Whether `--allow-port-coercion` is given (LRM 23.3.3.1).
    void set_allow_port_coercion(bool allow) {
        allow_port_coercion_ = allow;
    }

    // Whether input and output ports may hold no storage of their own
    // (bind_value_port): off for a design lowered as written.
    void set_merge_ports(bool merge) {
        merge_ports_ = merge;
    }

    // Point this Lowerer at the design-wide class id table. `ids` must outlive
    // every call made through this Lowerer.
    // Design-wide: some assignment can retarget an event variable, so no event's
    // handle is provably fixed. A static sensitivity subscription is issued once
    // from the seed loop and can never re-resolve, so with merging in the design an
    // event sensitivity list must be left in the body instead, where it re-reads
    // the handle on every pass (LRM 15.5.5: a re-armed wait uses the CURRENT
    // object; only an already-parked waiter stays where it is).
    void set_events_merge(bool v) {
        events_merge_ = v;
    }

    // Whether the design calls $dumpvars anywhere (DumpvarsScan), known before
    // anything lowers: a static subroutine's formals are declared as dumpable
    // variables only then, so a design that never dumps pays nothing for them.
    // `packages`: the variables of packages and `$unit` are dumped too.
    void set_design_dumps_vcd(bool v, bool packages) {
        design_dumps_vcd_      = v;
        design_dumps_packages_ = packages;
    }

    // Point this Lowerer at the design-wide waited-on-property table (WaitPropScan).
    // Shared for the same reason ClassIds is, and consulted at exactly one place:
    // lower_class_type, laying out a class's change notifiers.
    void set_rng_classes(const RngClasses* rc) {
        rng_classes_ = rc;
    }

    void set_waited_props(const WaitedProps* wp) {
        waited_props_ = wp;
    }

    // Point this Lowerer at the design-wide change notifiers. The globals Lowerer
    // fills the table (declare_shared_notifiers); every other one reads it.
    void set_shared_notifiers(SharedNotifiers* sn) {
        shared_notifiers_ = sn;
    }

    void set_object_streams(ObjectStreams* streams) {
        object_streams_ = streams;
    }

    static void build_object_streams(ObjectStreams& streams, std::span<Lowerer* const> lowerers);

    void set_class_ids(ClassIds* ids) {
        class_ids_ = ids;
    }

    // Point this Lowerer at the design-wide record of refused declarations (recover).
    void set_reported_decls(ankerl::unordered_dense::set<const Symbol*>* decls) {
        reported_decls_ = decls;
    }

    // Point this Lowerer at the design-wide unit ownership record (UnitOwners).
    void set_unit_owners(UnitOwners* owners) {
        owners_ = owners;
    }

    // Point this Lowerer at the design's foreign calls (ForeignCalls).
    void set_foreign_calls(ForeignCalls* calls) {
        foreign_ = calls;
    }

    // The record, for lower_design to hand to partition.
    const UnitOwners& unit_owners() const {
        return *owners_;
    }

    // Point this Lowerer at the design-wide virtual interface registry. `defs`
    // must outlive every call made through this Lowerer.
    void set_vif_defs(VifDefs* defs) {
        vif_defs_ = defs;
    }

    // Point this Lowerer at the design's force / assign state (PcaTargets).
    void set_pca_targets(PcaTargets* pca) {
        pca_ = pca;
    }

    // Find every variable a `force` / procedural `assign` in a procedural block of
    // the design targets, before anything lowers (PcaTargets).
    static void scan_pca_targets(const RootSymbol& root, PcaTargets& out);

    // Add `v` to the members or unscoped variables of `pca`. One not yet listed is added only if
    // `create`.
    static void note_pca_target(PcaTargets& pca, const ValueSymbol& v, bool assign, bool create);

    // Diagnostics for members this Lowerer recovered past, and whether it did so
    // at all. Drained by lower_compilation once the walk finishes.
    [[nodiscard]] std::span<const Diagnostic> recovered_diags() const {
        return diags_;
    }
    // The first port that only the missing --allow-port-coercion refuses. Raised once
    // every instance has passed, so a port that cannot be coerced is reported as that.
    [[nodiscard]] const std::optional<LowerError>& port_needs_flag() const {
        return port_needs_flag_;
    }
    [[nodiscard]] bool poisoned() const {
        return poisoned_;
    }

    // Whether this Lowerer lowered a $dumpvars. A whole-design dump has to be
    // able to represent every declared signal, and that is only answerable once
    // every top is lowered, so lower_compilation collects this and runs the
    // per-signal check itself (guard_vcd_representable).
    [[nodiscard]] bool dumps_vcd() const {
        return dumps_vcd_;
    }

private:
    void lower_members(const Scope&       scope,
                       const std::string& self_prefix,
                       uint64_t           self_mul,
                       Pass               pass,
                       ir::InstanceScope& node,
                       size_t&            child_cursor);

    void lower_generate_block(const GenerateBlockSymbol& block,
                              const std::string&         block_prefix,
                              uint64_t                   self_mul,
                              Pass                       pass,
                              ir::InstanceScope&         node,
                              size_t&                    child_cursor);

    void lower_instance_array(const InstanceArraySymbol& arr,
                              const std::string&         self_prefix,
                              const Scope&               parent_scope,
                              uint64_t                   self_mul,
                              Pass                       pass,
                              ir::InstanceScope&         node,
                              size_t&                    child_cursor);

    static std::string instance_array_element_name(const InstanceSymbol& elem, bool escape = false);

    static std::string gen_entry_name(const GenerateBlockArraySymbol& array,
                                      const GenerateBlockSymbol&      entry,
                                      bool                            escape = false);

    // Source extent of the construct currently being lowered, tracked at the
    // statement / expression / member-declaration dispatch boundaries so an
    // guard can point the user at the offending construct without every site
    // that raises an error threading a location by hand.
    // A range rather than a point so a diagnostic can highlight the whole
    // construct; `cur_loc()` is the start, for the runtime banner helpers.
    slang::SourceRange cur_range_{};

    [[nodiscard]] slang::SourceLocation cur_loc() const {
        return cur_range_.start();
    }

    void report(Severity sev, Code code, std::string msg, ir::SourceSpan span);

    // report(), once per source location, code and text: every instance of a
    // specialization lowers the same source once more, and a finding about that
    // source is one finding.
    void report_once(Severity sev, Code code, std::string msg, ir::SourceSpan span);

    // Each raises a LowerError at the current construct, named for its ErrorReason.
    [[noreturn]] void illegal(Code code, std::string msg);
    [[noreturn]] void unsupported(Code code, std::string msg);
    // `msg` names the flag that allows the construct.
    [[noreturn]] void disabled(Code code, std::string msg);
    // What an expression that names something in a module that was not found lowers to. slang
    // leaves it invalid and reports nothing under IgnoreUnknownModules.
    [[noreturn]] void unresolved_reference();
    // A bug in Clotho, which nothing may recover from: report it at the current construct
    // and abort. No design, legal or not, may reach one.
    [[noreturn]] void internal_error(std::string msg);

    // Refuse, at `where`, a value of `width` bits that no LLVM integer can hold
    // (ir::max_integer_bits; a 4-state value takes twice its width), which would
    // otherwise crash inside LLVM. LRM 6.9.1 and 7.4.1 let an implementation limit the
    // length of a vector or packed array, as long as the limit is at least 65536 bits.
    void check_value_width(uint32_t width, bool four_state, slang::SourceRange where);

    // Run one behavioural member's lowering, and on a guard failure record the
    // diagnostic and carry on with the next member instead of abandoning the
    // whole design. This is what turns "one error per invocation" into "every
    // error in the file", which is the difference between a compiler and an
    // editor backend.
    //
    // Safe here, and NOT safe in general, for three specific reasons:
    //
    //  * No walk state to restore. `prefix_`, `scope_`, `cur_pass_` and
    //    `prec_over_tick_` are written only by the structural cases
    //    (lower_instance / lower_generate_block / the Instance arm), never by a
    //    behavioural member, and `cur_range_` is reset at the top of every
    //    iteration of the member loop. So an abandoned member leaves the walk
    //    exactly where it was.
    //
    //  * No partial process. A procedural block, continuous assign or gate
    //    builds into an `hir::Builder` local to its own lowering function and
    //    appends the process only at the very end, so a throw discards the
    //    partial body wholesale.
    //
    //  * Except for `preinit_`, which every declaration initializer and every
    //    lazily-emitted static class property initializer SHARES across the
    //    scope. That one is rolled back explicitly, because leaving a
    //    half-emitted expression in it would at best emit dead instructions and
    //    at worst leave a region open — and Builder::finish() folds an unclosed
    //    region silently into the root body rather than complaining.
    //
    // Structural members are deliberately excluded by the caller: they recurse
    // and advance `child_cursor`, so recovering mid-recursion would misalign the
    // InstanceScope tree and mis-attribute every later member. That is silently
    // wrong analysis, strictly worse than the hard failure they keep.
    template<typename Fn>
    void recover(Fn&& fn) {
        const bool                             had_preinit = preinit_.has_value();
        const std::optional<hir::Builder::Mark> pre = had_preinit ? std::optional{ preinit_->mark() } : std::nullopt;
        try {
            fn();
        } catch (const LowerError& e) {
            if (had_preinit) {
                preinit_->rollback(*pre);
            } else if (preinit_.has_value()) {
                // The member created it and then failed, so everything in it is
                // that member's partial emission.
                preinit_.reset();
            }
            // The throw skipped the Block case's pops, so entries for the blocks
            // it was inside are still stacked. A stale entry would extend a later
            // %m and, worse, make a later `disable` believe it is inside a block
            // it is not (lower_disable searches this stack).
            named_blocks_.clear();
            if (e.decl == nullptr || reported_decls_->insert(e.decl).second) {
                diags_.push_back(e.diagnostic());
            }
            poisoned_ = true;
        }
    }

    ir::SourceLoc loc(const Expression& e) const;
    ir::SourceLoc loc(const Statement& s) const;

    ir::Index lower_index(const Expression& e, hir::Builder& b);
    // An index that is the argument of a built-in method, converted to the type `type` of the
    // formal as an assignment converts (LRM 10.7).
    ir::Index lower_index_as(const Expression& e, ir::Ref type, hir::Builder& b);
    // A character's index in a string: the `int` of getc and putc (LRM 6.16.2, 6.16.3), which
    // `s[i]` is equivalent to.
    ir::Index lower_string_index(const Expression& e, hir::Builder& b);

    // Whether an index of type `t` is read as signed. `$` is a signed `int`, -1 on an empty queue.
    static bool is_signed_index(const slang::ast::Type& t);

    // An operand the backend reads as a SIGNED number -- an index, a size, a count.
    // A signed value passes through, and the backend sign-extends it; an unsigned
    // one is zero-extended one bit past its width (at least to 64 bits first), so
    // that reading is exact and the top bit of an unsigned value is never taken for
    // a sign.
    ir::Index as_signed_number(ir::Index v, const slang::ast::Type& t, hir::Builder& b, ir::SourceLoc l);

    static ir::SourceSpan span_of(const Symbol& sym);

    std::string finish_banner(const Expression& call, std::string_view task) const;

    std::string banner_at(slang::SourceLocation sl) const;

    void emit_report(hir::Builder&               b,
                     uint32_t                    level,
                     const std::string&          where,
                     std::string_view            fmt,
                     std::span<const ir::FmtArg> args,
                     ir::SourceLoc               l,
                     uint32_t                    defer = 0,
                     ir::FaultKind               fault = ir::FaultKind::None);

    std::string case_banner(const CaseStatement& c) const;

    // -- Types --

    void guard_agg_key_leaves(const slang::ast::Type& kt, ir::Ref kr);

    void guard_container_element(const slang::ast::Type& et, ir::Ref er, std::string_view what);

    ir::Ref lower_type(const slang::ast::Type& type);

    // One `rand` / `randc` property of a class, as the generated body sees it.
    struct RandProp {
        const slang::ast::ClassPropertySymbol* sym = nullptr;
        // Its number among the variables of its kind, object or static: what an
        // argument of randomize() names it by (LRM 18.11) and, for an object
        // variable, its bit in the rand_mode words.
        uint32_t ordinal = 0;
        // The body fields holding the variable's value and, for `randc`, its
        // 256-bit already-used bitmap. None for a `static` property: one variable
        // for all instances (LRM 18.6.3), whose value, rand_mode flag and history
        // are signals (declare_static_prop, static_rand_state).
        struct Fields {
            uint32_t value   = 0;
            uint32_t history = 0;
        };
        std::optional<Fields> fields;
        // `randc` (LRM 18.4.2): cyclic over `randc_vals` values.
        bool     cyclic     = false;
        uint32_t randc_vals = 0;
    };
    // A class's rand block: the appended body fields plus the flattened rand-property
    // table of its whole inheritance chain. `present` is false for a class that
    // declares no rand property anywhere in its chain -- such a class carries no
    // block at all and its synthesized bodies are the trivial ones.
    // The bits of one object's body words that hold a mode: one per ordinal, set for an ordinal that is
    // off, so that zeroed storage starts on (rand_mode, LRM 18.8; constraint_mode, LRM 18.9). Only
    // object_mode and fill_mode_words know the layout.
    struct ModeWords {
        uint32_t field = 0; // the body field of the words
        uint32_t count = 0; // how many words; 0 when the class keeps none
    };
    // A constraint block of a class's chain, in chain order (constraint_blocks). A block's ordinal is its
    // position in the chain, which the blocks of a derived class keep (LRM 18.5.2). A static block has no
    // ordinal: its mode is one signal for all objects (LRM 18.5.10).
    struct RandBlock {
        const slang::ast::ConstraintBlockSymbol* symbol = nullptr;
        std::optional<uint32_t>                  ordinal;
    };
    struct ClassRand {
        bool                   present   = false;
        uint32_t               rng_field = 0;
        ModeWords              vars; // the rand_mode bits of the object's variables
        std::vector<RandProp>  props;
        std::vector<RandBlock> blocks;      // the constraint blocks of the chain
        ModeWords              block_modes; // the constraint_mode bits, when the design has constraint_mode calls
    };
    // What a solve can have of a random variable, or of its size.
    enum class Solved : uint8_t {
        Never,     // no solve of the call takes it
        InSession, // only a call with a session has a solve that does
        Maybe,     // a solve may have it, element by element
        Certain,   // each solve that succeeds has the scalar
    };
    // What the solves of a call can have of one variable.
    struct SolvedBy {
        Solved elements = Solved::Never;
        Solved size     = Solved::Never; // of a dynamic array or queue; never Certain
    };
    // A solve as emitted: whether it succeeded, and what it has of each of its variables.
    struct ConstraintSolve {
        ir::Index             ok{};
        std::vector<SolvedBy> variables;
    };
    // Whether `prop` is a random variable to a constraint, whose elements a solve gives values.
    // A handle or an array of handles is followed and assigned no value, and a type with no
    // value to take has none (LRM 18.4). This says nothing about the size of a dynamic array
    // or queue, which can be random where no element takes a value (has_chosen_count).
    bool is_rand_value(const slang::ast::ClassPropertySymbol& prop);
    // A variable of the object whose constraints are solved, at its index in ClassRand::props.
    struct ConstraintVariable {
        const slang::ast::Symbol* symbol = nullptr; // what a name of its own resolves to
        const slang::ast::Type*   type   = nullptr;
        std::string_view          name;
        slang::SourceLocation     location;       // where it is declared or given
        uint32_t                  key    = 0;     // in the runtime (rand_key)
        bool                      cyclic = false; // randc (LRM 18.4.2)
        bool                      shared = false; // static: one for all objects (18.6.3)
        // Whether a name of its own is a random variable of the solve (is_rand_value).
        bool value = false;
    };
    static std::vector<const slang::ast::ConstraintBlockSymbol*> constraint_blocks(const slang::ast::ClassType& clt);
    // The signal of each static constraint block's mode (static_constraint_state).
    ankerl::unordered_dense::map<const slang::ast::ConstraintBlockSymbol*, ir::Signal> constraint_off_;
    // Calls `emit` with the 2-state value of `v` in a region that runs where `v` has no x or z
    // bit (LRM 18.3, 18.5.12), or where the 64-bit flag `also` is not 0.
    void if_known(hir::Builder&                         b,
                  ir::Index                             v,
                  std::optional<ir::Index>              also,
                  ir::SourceLoc                         l,
                  const std::function<void(ir::Index)>& emit);
    // Gives the model variable `variable` the value `v`. A value with an x or z bit gives the
    // variable none: an evaluation error, which the solver reads as one.
    void             give_value(hir::Builder& b, ir::Index variable, ir::Index v, ir::SourceLoc l);
    // The operands of CrvRef but the value, each in 64 bits (rt_crv_ref).
    struct CrvRefOperands {
        ir::Index variable;
        ir::Index object;
        ir::Index key;
        ir::Index element;
        ir::Index size;
        ir::Index active;
    };
    // Says which random variable of the solve a variable of the model stands for, which
    // holds `held`.
    void emit_crv_ref(hir::Builder& b, const CrvRefOperands& of, ir::Index held, ir::SourceLoc l);
    struct TempCell;
    // A call with inline constraints (LRM 18.7), as the site that solves them with the
    // object's own has it.
    struct InlineCall {
        const slang::ast::Constraint* constraints = nullptr;
        RandScope                     names;          // whose a name in them is
        const TempCell*               self = nullptr; // holds the object called
        // The step of the object's $randomize that describes the parts of its class.
        std::function<void()> describe;
    };
    struct SolveInput;
    // Describes and solves (solve_until_done) the sources of `in` over its variables.
    ConstraintSolve solve_variables(const SolveInput& in, slang::function_ref<ir::Index()> solve, hir::Builder& b);
    // A source of one 32-bit draw. The object's own RNG inside a generated
    // `$randomize` (LRM 18.14.2), the calling thread's for `std::randomize`.
    using RandDraw = std::function<ir::Index()>;
    // A random variable as the code that assigns it after a solve has it.
    struct SolvedVariable {
        std::function<ir::Index()> session; // of the solve, 0 where the call has none
        ir::Index                  object;  // the runtime keeps its values under it
        uint32_t                   key  = 0;
        const slang::ast::Type*    type = nullptr;
        std::function<ir::Place()> place;
        SolvedBy                   solved; // what the solves of the call can have of it
    };
    // `query()` where `cond`, `otherwise` where not: as a question to the runtime that only a
    // call with a session asks.
    ir::Index emit_query_if(ir::Index                        cond,
                            slang::function_ref<ir::Index()> query,
                            ir::Index                        otherwise,
                            hir::Builder&                    b,
                            ir::SourceLoc                    l);
    // A dynamic array or queue whose size the solve chose takes it, and then the elements
    // take, one by one, the value of the solve where that had the element, and else a `draw`
    // (LRM 18.4). `unnamed` assigns a variable whose elements no solve takes.
    void            emit_assign_solved(const SolvedVariable&       var,
                                       const RandDraw&             draw,
                                       slang::function_ref<void()> unnamed,
                                       hir::Builder&               b,
                                       ir::SourceLoc               l);
    ConstraintSolve emit_constraint_solve(const slang::ast::ClassType&                     clt,
                                          const ClassRand&                                 rd,
                                          ir::Index                                        self,
                                          ir::Ref                                          class_ref,
                                          const std::function<ir::Index(const RandProp&)>& active,
                                          hir::Builder&                                    b,
                                          const InlineCall*                                call,
                                          std::optional<ir::Index>                         describing,
                                          slang::function_ref<ir::Index()>                 solve_step);
    struct ConstraintParts;
    // What the description of the parts of a solve names, for each variable: anywhere, and,
    // for a scalar, outside every foreach.
    struct NamedVariables {
        std::vector<bool> anywhere;
        std::vector<bool> certain;
    };
    NamedVariables describe_parts(const ConstraintParts& of, hir::Builder& b);
    // Runs `emit`, reporting what it refuses at the constraint block `block`, if there is one.
    void in_constraint_block(const slang::ast::ConstraintBlockSymbol* block,
                             hir::Builder&                            b,
                             slang::function_ref<void()>              emit);
    // Describes and solves until a solve takes every constraint, returning what the last
    // `solve` returned. `describe` emits the description of the parts, once; `may_repeat`
    // says that a solve may take only the sizes, for another to follow. Each solve begins
    // anew (RandOp::CrvBegin), save where `describing` holds: the code then only describes
    // its parts, for a solve that the call site runs, neither beginning nor solving one.
    ir::Index        solve_until_done(bool                             may_repeat,
                                      std::optional<ir::Index>         describing,
                                      slang::function_ref<void()>      describe,
                                      slang::function_ref<ir::Index()> solve,
                                      hir::Builder&                    b,
                                      ir::SourceLoc                    l);
    ConstraintScope* constraint_scope_ = nullptr;
    friend class ConstraintBuilder;
    friend void collect_constraint_props(const slang::ast::Constraint&,
                                         const RandScope&,
                                         ankerl::unordered_dense::set<const slang::ast::Symbol*>&,
                                         ankerl::unordered_dense::set<const slang::ast::Symbol*>&);
    // The bit rand_mode keeps for one variable (get_mode, set_mode).
    struct ModeBit {
        ir::Place word;
        ir::Ref   type;
        ir::Index bit;
    };
    // The places of one random variable (rand_places).
    struct RandPlaces {
        ir::Place                value;
        std::optional<ir::Place> history;
        ModeBit                  mode;
    };

    void bind_class_type(const slang::ast::ClassType& clt, ir::Ref ref);

    ir::Ref lower_class_type(const slang::ast::ClassType& clt);

    uint32_t reserve_change_notifiers(const slang::ast::ClassPropertySymbol& prop,
                                      ir::Ref                                class_ref,
                                      uint32_t                               prop_field,
                                      uint32_t                               next);

    void emit_change_notifier_fields(const slang::ast::ClassPropertySymbol& prop,
                                     std::vector<ir::FieldRow>&             fields,
                                     std::deque<std::string>&               names);

    RandProp admit_rand_prop(const slang::ast::ClassPropertySymbol& prop,
                             std::optional<uint32_t>                field,
                             uint32_t                               ordinal);

    static const char* rand_type_unsupported(const slang::ast::Type& ty);

    const char* randc_unsupported(const slang::ast::Type& ty);

    static const slang::ast::ClassPropertySymbol* whole_static_rand(const Expression& target);

    void require_randomizable(const slang::ast::ClassPropertySymbol& prop);

    // The bit of the object's words for `ordinal`, a number known only when the call runs.
    ModeBit object_mode(const ModeWords& words,
                        ir::Place        body,
                        ir::Ref          class_ref,
                        ir::Index        ordinal,
                        hir::Builder&    b,
                        ir::SourceLoc    l);
    // Sets every mode of the object's words on (`on` is 1) or off (`on` is 0): a new object starts on
    // (LRM 18.8, 18.9), and a constraint_mode call with no block sets them all (LRM 18.9).
    void    fill_mode_words(const ModeWords& words,
                            ir::Place        body,
                            ir::Ref          class_ref,
                            ir::Index        on,
                            hir::Builder&    b,
                            ir::SourceLoc    l);
    ModeBit static_mode(const slang::ast::ClassPropertySymbol& prop, hir::Builder& b, ir::SourceLoc l);
    ModeBit static_mode(const slang::ast::ConstraintBlockSymbol& block, hir::Builder& b, ir::SourceLoc l);
    // The mode of block `block` of the class's chain (LRM 18.9), a static block's in its signal.
    ModeBit constraint_mode_bit(const ClassRand& rd,
                                size_t           block,
                                ir::Place        body,
                                ir::Ref          class_ref,
                                hir::Builder&    b,
                                ir::SourceLoc    l);
    // The object's bit of the block at `position`, known only when the call runs; a static block has no
    // bit in the object.
    ModeBit    constraint_mode_at(const ClassRand& rd,
                                  ir::Place        body,
                                  ir::Ref          class_ref,
                                  ir::Index        position,
                                  hir::Builder&    b,
                                  ir::SourceLoc    l);
    ir::Signal static_constraint_state(const slang::ast::ConstraintBlockSymbol& block);
    // The receiver of a built-in class method: its explicit receiver, or the implicit `this`.
    std::pair<ir::Index, const slang::ast::ClassType*> builtin_receiver(const CallExpression& call,
                                                                        hir::Builder&         b,
                                                                        ir::SourceLoc         l);
    // The signal of the static member `decl` of a class, named `leaf` after its class's path (LRM 8.9),
    // of type `type`. Shared by every instance.
    ir::Signal register_static_member(const slang::ast::Symbol& decl,
                                      std::string_view          leaf,
                                      ir::Ref                   type,
                                      ir::SourceLoc             loc);
    ir::Index  lower_constraint_mode_call(const CallExpression& call, hir::Builder& b, ir::SourceLoc l);
    // The run-time error of a `super` or class-scope constraint_mode call in an object of one of `replacers`: a
    // report and a stop, taken only when the object's class is one of them or derived from one (LRM 8.15, 18.5.2).
    void       emit_replaced_fatal(ir::Index                                        object,
                                   const std::vector<const slang::ast::ClassType*>& replacers,
                                   const CallExpression&                            call,
                                   hir::Builder&                                    b,
                                   ir::SourceLoc                                    l);
    ir::Index  get_modes(const ModeBit& m, hir::Builder& b, ir::SourceLoc l);
    ir::Index  get_mode(const ModeBit& m, hir::Builder& b, ir::SourceLoc l);
    void       set_mode(const ModeBit& m, ir::Index on, hir::Builder& b, ir::SourceLoc l);
    RandPlaces rand_places(const RandProp&  p,
                           const ClassRand& rd,
                           ir::Place        body,
                           ir::Ref          class_ref,
                           hir::Builder&    b,
                           ir::SourceLoc    l);

    // The values a random variable of a type may take (LRM 18.3, 18.4): every value of an
    // integral type, the named constants of an enum that hold no x or z, or none, for an enum
    // with no such constant. A variable with none is not assigned by randomize(), and a
    // constraint reads it as a state value.
    struct RandDomain {
        enum class Kind : uint8_t { Full, List, None };
        Kind                      kind = Kind::Full;
        std::vector<slang::SVInt> values; // of List
    };
    RandDomain rand_domain(const slang::ast::Type& ty);

    ir::Signal static_rand_state(const slang::ast::ClassPropertySymbol& prop, bool history);

    ir::Ref word_array_type(uint32_t count);

    ir::Ref rng_state_type();

    ir::Ref lower_process_class(const slang::ast::ClassType& clt);

    ir::Ref lower_semaphore_class(const slang::ast::ClassType& clt);

    void register_sync_notifier(const slang::ast::ClassType& sync, ir::Ref class_ref);

    static bool is_sync_method(const slang::ast::SubroutineSymbol& sub);

    static bool is_sync_class(const slang::ast::ClassType& clt);

    ir::Ref lower_mailbox_class(const slang::ast::ClassType& clt);

    static uint32_t sync_body_fields(const slang::ast::ClassType& sync);

    void push_sync_body(const slang::ast::ClassType& sync, std::vector<ir::FieldRow>& fields);

    void emit_sync_ctor(const slang::ast::ClassType&       sync,
                        std::span<const Expression* const> actuals,
                        ir::Index                          handle,
                        ir::Ref                            class_ref,
                        slang::SourceLocation              where,
                        hir::Builder&                      b,
                        ir::SourceLoc                      l);

    ir::Ref lower_weak_class(const slang::ast::ClassType& clt);

    uint32_t weak_body_fields(const slang::ast::ClassType& weak) const;

    void push_weak_body(const slang::ast::ClassType& weak, ir::Ref class_ref, std::vector<ir::FieldRow>& fields);

    void emit_weak_ctor(std::span<const Expression* const> actuals,
                        ir::Index                          handle,
                        ir::Ref                            class_ref,
                        hir::Builder&                      b,
                        ir::SourceLoc                      l);

    std::pair<ir::Index, ir::Ref> builtin_receiver(const CallExpression& call, hir::Builder& b);

    ir::Index weak_notifier_handle(const CallExpression& get, hir::Builder& b);

    static bool is_process_method(const slang::ast::SubroutineSymbol& sub);

    static bool is_user_virtual(const slang::ast::SubroutineSymbol& m);

    static const slang::ast::ClassType* base_class_of(const slang::ast::ClassType& clt);

    uint32_t class_type_id(const slang::ast::ClassType& clt);

    uint32_t class_decl_id(const slang::ast::ClassType& clt);

    const std::vector<std::string_view>& iface_methods(const slang::ast::ClassType& iface);

    uint32_t iface_method_index(const slang::ast::ClassType& iface, std::string_view name);

    uint32_t iface_table_id(const slang::ast::ClassType& iface);

    std::vector<const slang::ast::ClassType*> iface_closure(const slang::ast::ClassType& clt);

    const slang::ast::MethodPrototypeSymbol* find_pure_proto(const slang::ast::ClassType& clt,
                                                             std::string_view             name);

    // A class's method NAME -> vtable slot map (LRM 8.20). Declared here, ahead of
    // compute_vtable and ensure_vtable, because it names ensure_vtable's return type
    // and a member alias is not visible in a signature above its own declaration.
    using VtableSlots = ankerl::unordered_dense::map<std::string_view, uint32_t>;

    void compute_vtable(const slang::ast::ClassType& clt, ir::Ref class_ref);

    std::vector<ir::IfaceTable> build_iface_tables(const slang::ast::ClassType&       clt,
                                                   const VtableSlots&                 slots,
                                                   const std::vector<ir::FunctionId>& table);

    ir::FunctionId pure_stub_id(const slang::ast::MethodPrototypeSymbol& proto);

    void build_pure_stub(const slang::ast::MethodPrototypeSymbol& proto, ir::FunctionId id);

    // A body for a function that is never run and gives a dispatched call its types:
    // `this_type`, if any, then `formals`, returning `result`.
    void build_signature_stub(ir::FunctionId                                           id,
                              const Symbol&                                            decl,
                              std::string                                              name,
                              std::optional<ir::Ref>                                   this_type,
                              std::span<const slang::ast::FormalArgumentSymbol* const> formals,
                              const slang::ast::Type&                                  result,
                              bool                                                     is_task);

    const VtableSlots& ensure_vtable(const slang::ast::ClassType& clt);

    uint32_t virtual_slot_of(const slang::ast::SubroutineSymbol& sub);

    static const slang::ast::ClassType& declaring_class(const slang::ast::SubroutineSymbol& sub);

    ir::FunctionId virtual_sig_id(const slang::ast::SubroutineSymbol& sub);

    static bool names_class_version(const slang::ast::CallExpression& call);

    static bool is_unpacked_array(const slang::ast::Expression& e);

    static bool is_unpacked_array_type(const slang::ast::Type& t);

    // The elements of an array of byte from its left bound, zeros included, as a string value
    // for %s.
    ir::Index byte_array_string(const Expression& e, hir::Builder& b);

    static bool is_unpacked_struct(const slang::ast::Type& t);

    static bool is_agg_abi_type(const slang::ast::Type& t);

    static bool is_aggregate(const slang::ast::Type& t);

    static bool is_unpacked_container(const slang::ast::Type& t);

    ir::Index   bit_like(ir::Index like, uint64_t value, hir::Builder& b, ir::SourceLoc l);
    static bool struct_has_field_defaults(const slang::ast::Type& t);

    void emit_struct_field_defaults(ir::Place               lhs,
                                    ir::Ref                 sty,
                                    const slang::ast::Type& sv_type,
                                    hir::Builder&           b,
                                    ir::SourceLoc           l);

    static bool aggregate_has_field_defaults(const slang::ast::Type& t);

    void emit_field_defaults(ir::Place lv, const slang::ast::Type& sv_type, hir::Builder& b, ir::SourceLoc l);

    void emit_string_array_store(ir::Place lhs, ir::Ref type, ir::Index str, hir::Builder& b, ir::SourceLoc l);

    // Storage for a hidden compiler temporary: a loop counter, a once-evaluated
    // bound, an iteration flag. Nothing in the source names one and nothing
    // outside the construct that made it can read it, so its only requirement is
    // one cell per *activation*.
    //
    // A descriptor rather than a ready-made place because a loop's cond /
    // body / step are three separate instruction regions and each needs its own
    // leaf; `lv` re-emits one wherever it is wanted.
    struct TempCell {
        ir::Ref    type     = ir::Ref::Invalid;
        bool       is_local = false;
        uint32_t   local    = 0;
        ir::Signal sig{};

        template<class Builder>
        ir::Place lv(Builder& b, ir::SourceLoc l) const {
            return is_local ? b.local(local, type, l) : b.signal(sig, l);
        }

        ir::Index get(hir::Builder& b, ir::SourceLoc l) const {
            return b.load(lv(b, l), l);
        }

        void set(ir::Index value, hir::Builder& b, ir::SourceLoc l) const {
            const ir::Place slot = lv(b, l);
            b.write(slot, value, l);
        }
    };

    // The condition under which a value is written: every unpacked array concatenation that
    // went into it has as many elements as its fixed-size array (fill_from_concat). Empty where
    // none can have another number.
    using Fits = std::optional<ir::Index>;

    // A value, or the place that holds one, and the condition under which it is written.
    template<typename T>
    struct [[nodiscard]] Checked {
        T    value;
        Fits fits;
    };

    Fits both_fit(Fits a, Fits c, hir::Builder& b, ir::SourceLoc l);

    // Runs `write` where `fits` holds, or always if it is empty.
    template<typename Write>
    void emit_where_fits(Fits fits, hir::Builder& b, ir::SourceLoc l, Write write) {
        if (fits) {
            emit_when(*fits, b, l, write);
        } else {
            write();
        }
    }

    Checked<ir::Index> lower_value(const Expression& expr, hir::Builder& b);

    ir::Index lower_byte_array(const slang::ast::StringLiteral& literal, ir::Ref type, hir::Builder& b);

    Checked<ir::Index> lower_pattern_value(const Expression& expr, hir::Builder& b);

    Checked<ir::Index> lower_container_value(const Expression& expr, hir::Builder& b);

    ir::Place hold_value(ir::Index v, ir::Ref type, hir::Builder& b, ir::SourceLoc l);

    void store_value(ir::Place lhs, ir::Index v, ir::Ref type, hir::Builder& b, ir::SourceLoc l, ir::WriteTime when);

    Checked<ir::Place> sample_value(const Expression& rhs, ir::Ref type, hir::Builder& b, ir::SourceLoc l);

    Checked<ir::Index> lower_whole_assign(const AssignmentExpression& a,
                                          hir::Builder&               b,
                                          ir::WriteTime               when,
                                          bool                        value_used);

    ir::Operand lower_blocking_intra(const AssignmentExpression& a, hir::Builder& b);

    void check_pattern_assign(const AssignmentExpression& a);

    // What a store leaves in its destination where it is skipped (Fits).
    enum class Dest : uint8_t {
        Existing, // a variable, which keeps its value (LRM 7.6)
        New,      // a new variable or temporary, which takes its type's default (LRM 6.21)
    };

    void emit_agg_store(Dest              dest,
                        ir::Place         lhs,
                        ir::Ref           type,
                        const Expression& rhs,
                        hir::Builder&     b,
                        ir::SourceLoc     l,
                        ir::WriteTime     when = {});

    // emit_agg_store for a caller that goes on to use what `lhs` holds, which also takes the
    // condition under which that is the value of `rhs`.
    [[nodiscard]] Fits emit_checked_store(Dest              dest,
                                          ir::Place         lhs,
                                          ir::Ref           type,
                                          const Expression& rhs,
                                          hir::Builder&     b,
                                          ir::SourceLoc     l,
                                          ir::WriteTime     when = {});

    const ConditionalExpression* as_agg_conditional(const Expression& rhs, ir::Ref type) const;

    bool conditions_may_be_ambiguous(std::span<const ConditionalExpression::Condition> conds);

    [[nodiscard]] Fits emit_agg_conditional(ir::Place                    lhs,
                                            ir::Ref                      type,
                                            const ConditionalExpression& c,
                                            hir::Builder&                b,
                                            ir::SourceLoc                l,
                                            ir::WriteTime                when);

    [[nodiscard]] Fits emit_agg_cond_ambiguous(ir::Place                    lhs,
                                               ir::Ref                      type,
                                               const slang::ast::Type&      sv_type,
                                               const ConditionalExpression& c,
                                               hir::Builder&                b,
                                               ir::SourceLoc                l,
                                               ir::WriteTime                when);

    void emit_agg_cond_elementwise(ir::Place               lhs,
                                   ir::Ref                 type,
                                   const slang::ast::Type& sv_type,
                                   ir::Place               ta,
                                   ir::Place               tb,
                                   hir::Builder&           b,
                                   ir::SourceLoc           l,
                                   ir::WriteTime           when);

    ir::Index agg_cond_elem_match(ir::Place a, ir::Place other, ir::Ref ety, hir::Builder& b, ir::SourceLoc l);

    void emit_table7_1_default(ir::Place               lv,
                               ir::Ref                 ty,
                               const slang::ast::Type& sv_type,
                               hir::Builder&           b,
                               ir::SourceLoc           l,
                               ir::WriteTime           when);

    [[nodiscard]] Fits emit_handle_literal_init(ir::Place                          lhs,
                                                ir::Ref                            type,
                                                const ir::Type&                    t,
                                                std::span<const Expression* const> elems,
                                                uint32_t                           reps,
                                                hir::Builder&                      b,
                                                ir::SourceLoc                      l);

    void emit_assoc_literal_init(ir::Place lhs, ir::Ref type, const Expression& rhs, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_assoc_value(const Expression& e, const slang::ast::Type& elem, hir::Builder& b, ir::SourceLoc l);

    // Copies the value at place `rhs` to place `lhs`, both of `type`. A blocking copy of an
    // aggregate is one instruction. A nonblocking one is a deferred store of each leaf.
    void emit_agg_copy(ir::Place     lhs,
                       ir::Place     rhs,
                       ir::Ref       type,
                       hir::Builder& b,
                       ir::SourceLoc l,
                       ir::WriteTime when = {});

    [[nodiscard]] Fits emit_handle_member_copy(ir::Place         lhs,
                                               const Expression& rhs,
                                               ir::Ref           type,
                                               hir::Builder&     b,
                                               ir::SourceLoc     l);

    static bool is_whole_array_lvalue(const Expression& e);

    using StorageClass = ir::types::StorageClass;
    // Exhaustive over every type kind, so that a leaf with its own way of being copied
    // cannot silently take the plane-store path.
    StorageClass storage_class(ir::Ref type) const {
        return ir::types::storage_class(module_.pool, type);
    }

    bool is_leaf_ref(ir::Ref type) const;

    bool contains_struct_ref(ir::Ref type) const;

    bool is_agg_abi_ref(ir::Ref type) const;

    static const slang::ast::AssignmentPatternExpressionBase* as_assignment_pattern(const Expression& e);

    ir::Index lower_packed_pattern(const Expression& expr, hir::Builder& b);

    Checked<ir::Place> lower_agg_eq_operand(const Expression& e, hir::Builder& b);

    ir::Index lower_struct_eq(const Expression& lhs,
                              const Expression& rhs,
                              ir::AggEqMode     mode,
                              hir::Builder&     b,
                              ir::SourceLoc     l);

    void guard_agg_eq_members(ir::Ref type, ir::AggEqMode mode);

    static const Expression& unwrap_conversion(const Expression& e);
    static bool              regroups_bits(const ConversionExpression& cv);
    static bool              same_members(const slang::ast::Type& a, const slang::ast::Type& b);
    static bool              varies_in_size(const slang::ast::Type& t);
    static bool              copies_elements(const ConversionExpression& cv);

    static bool is_struct_lvalue_shape(const Expression& e);

    static bool is_dyn_array(const slang::ast::Expression& e);

    static bool is_queue(const slang::ast::Expression& e);

    static bool is_assoc(const slang::ast::Expression& e);

    static bool is_assoc_element_select(const slang::ast::Expression& e);

    static bool names_assoc_entry(const slang::ast::Expression& e);

    static bool is_string_expr(const slang::ast::Expression& e);

    static bool is_string_nba_place(const Expression& e);

    bool is_string_ref(ir::Ref ty) const;

    bool is_dyn_array_ref(ir::Ref ty) const;

    bool is_handle_ref(ir::Ref ty) const;

    static bool is_handle_expr(const slang::ast::Expression& e);

    ir::Ref string_value_ref(std::string_view text);

    ir::Ref make_int_type(uint32_t width, bool is_four);

    // Whether an expression slang can fold is allowed to be folded, which depends
    // on what the site does with it.
    //
    // Required: the grammar demands a constant expression here (a part-select
    // bound, a replication count, a bin bound, a `$past` tick count, ...), so
    // slang has already diagnosed anything else, and a constant function call is
    // legal in it. LRM 13.4.3: "The execution of a constant function call has no
    // effect on the initial values of the variables used either at simulation
    // time or among multiple invocations of a function at elaboration time", so
    // slang's evaluation, every call on fresh variables, is the right one.
    //
    // Runtime: an ordinary run-time expression the lowering tries to specialize
    // when it happens to fold (a case label, a delay, a selector, a gate input).
    // A call to a user subroutine in it has to run each time the expression is
    // evaluated: it may read and write static variables, including its own
    // implicit return variable (LRM 13.4.2), and write module state. slang's
    // evaluator gives every call fresh variables and ignores the side effects,
    // so such an expression is never folded, and the site takes its run-time
    // path.
    enum class Fold : uint8_t { Required, Runtime };

    ir::Index coerce(ir::Index               v,
                     const slang::ast::Type& from,
                     ir::Ref                 to,
                     hir::Builder&           b,
                     ir::SourceLoc           l,
                     std::optional<bool>     sign_extend = std::nullopt);

    ir::Index narrow_to_declared(ir::Index v, const slang::ast::Type& declared, hir::Builder& b, ir::SourceLoc l);

    ir::Ref lower_int_literal(const IntegerLiteral& lit);

    ir::Ref svint_to_ref(const slang::SVInt& v, ir::Ref ty);

    ir::Ref lower_constant(const slang::ConstantValue& cv, const slang::ast::Type& type);

    // Refuses a defparam that gives an implicitly typed parameter a value of
    // another type (see the NOTE at the definition), recording the parameter in
    // refused_params_.
    void check_defparam_type(const slang::ast::DefParamSymbol& d);

    ir::Ref lower_param_constant(const slang::ast::ParameterSymbol& p, const slang::ast::Type& type);

    void append_svint_bytes(const slang::SVInt& src, ir::Ref ty, std::vector<uint8_t>& out);

    void append_const_image(const slang::ConstantValue& cv, ir::Ref ty, std::vector<uint8_t>& out);

    bool is_scalar_element(ir::Ref ty);

    void emit_const_seed(ir::Place                   lhs,
                         ir::Ref                     ty,
                         const slang::ast::Type&     sv_type,
                         const slang::ConstantValue& cv,
                         hir::Builder&               b,
                         ir::SourceLoc               l);

    // -- Signals --

    void register_global_scope_signals(const Scope& scope);

    void init_global_scope_signals(const Scope& scope);

    void build_inout_aliases(const InstanceSymbol& inst);

    enum class PortShare : uint8_t { Ok, SelectPort, OtherWidth, NotWholeSignal };
    static PortShare port_share(const PortSymbol& p, const Expression& conn);

    bool needs_port_coercion(const PortConnection& pc, const PortSymbol& p);

    void bind_value_port(const InstanceSymbol& inst, const PortConnection& pc, const PortSymbol& p);

    bool value_port_bindable(const InstanceSymbol& inst, const PortSymbol& p);

    const ValueSymbol* direct_port_target(const PortConnection& pc, const PortSymbol& p);

    ir::Signal port_temp(const PortSymbol& p);

    bool forced_member(const ValueSymbol& sym);

    bool net_is_read(const ValueSymbol& sym);

    bool port_driven_inside(const PortSymbol& p);

    bool other_driver_of(const Expression& own_target);

    void scan_net_uses();

    // The simulated net of one alias class: the net type Table 23-1 gives the
    // nets an inout port collapses, and the net that type (and its delay) is
    // taken from.
    struct SimNet {
        const NetType*   type;       // the simulated net's type, folded so far
        const NetSymbol* dominating; // the net `type` is that of
        const NetSymbol* owner;      // the net that declared the signal
    };

    void collapse_port_net(const PortConnection& pc, const NetSymbol& internal, const NetSymbol& external, ir::Signal target);

    void finalize_sim_nets();
    // An `interconnect` port has no net type of its own (LRM 6.6.8): a dump
    // gives that of the net it is merged with, final once finalize_sim_nets ran.
    void describe_interconnect_ports();

    // A net's own net delay (LRM 28.16): its single delay-value expression and the
    // multipliers of the time unit of the module that declares the net (LRM 3.14.1),
    // as time_mul_ / prec_over_tick_ hold them while that module is lowered.
    // emit_wire_resolvers lowers the delay after the whole top is walked, when the
    // unit of no one instance is current.
    struct NetDelay {
        const Expression* expr;
        uint64_t          time_mul;
        uint64_t          prec_over_tick;
    };

    // unsupported()'s text for a net delay of rise / fall / turn-off values.
    static constexpr std::string_view kNetDelayTriple =
      "net delay rise/fall/turn-off triples (wire #(a,b,c)) are not supported";

    NetDelay net_delay_of(const NetSymbol& net);

    ir::Index scaled_net_delay(const NetDelay& d, hir::Builder& b);

    static bool is_modeled_net_kind(NetType::NetKind kind);

    // unsupported()'s text for a net type is_modeled_net_kind refuses.
    static constexpr std::string_view kUnmodeledNetType =
      "unsupported net type (only wire/tri/uwire/wand/wor/tri0/tri1/supply0/supply1 are modeled)";

    NetType::NetKind simulated_kind(const NetSymbol& declared, ir::Signal net) const;

    void collect_signals(const InstanceBodySymbol& body);

    void collect_scope_signals(const Scope&                                                                  scope,
                               const std::string&                                                            prefix,
                               const ankerl::unordered_dense::map<const Symbol*, ir::SignalInfo::Direction>* port_dir);

    // `decl` is the variable the signal is declared as, or null for one the compiler adds.
    ir::Signal register_signal(ir::SignalInfo info, const Symbol* decl = nullptr);
    ir::Signal register_unit_signal(const Scope* scope, const Symbol* decl, ir::SignalInfo info);
    ir::Signal register_hidden_signal(ir::SignalInfo info);
    ir::Signal register_hidden_signal_in(ir::InstanceScope& node, ir::SignalInfo info);
    ir::Signal companion_signal(ir::Signal of, std::string_view suffix, ir::Ref type, bool is_net = false);

    ir::Signal signal_of(const ValueSymbol& sym);

    ir::Signal declare_local(const ValueSymbol& vs);

    // What the declaration of `sym` tells a dump beyond its IR type.
    static ir::types::VcdDecl vcd_decl_of(const ValueSymbol& sym);
    // Sets what every signal of a declared variable or net takes from `sym`,
    // declared in `decl`: SignalInfo::is_event, ::vcd and ::dump_scope.
    void describe_declaration(ir::SignalInfo& info, const ValueSymbol& sym, const Scope* decl);
    // The scopes below its instance that a variable declared in `decl` is dumped
    // in (SignalInfo::dump_scope), outermost first.
    std::vector<ir::DumpScope> dump_scope_of(const Scope*            decl,
                                             const slang::ast::Type& type,
                                             ir::types::VcdVarType   declared);
    uint32_t                   unnamed_block_ordinal(const slang::ast::StatementBlockSymbol& block);

    static bool is_const_table_symbol(const ValueSymbol& s);

    ir::Signal const_table_signal(const ValueSymbol& vs);

    // -- Net driver tracking --
    //
    // Each net's driven regions are recorded so a second overlapping driver
    // marks the net for resolution (resolved_nets_): Emit then routes every
    // whole-net driver to a slot and folds them (see the resolution section).
    // Coverage is tracked as an unpacked-array element band crossed with a
    // packed bit range, so genuinely disjoint drivers stay single-driver:
    // distinct constant elements (assign mem[0]=.., assign mem[1]=..) and
    // disjoint bits (assign w[0]=.., assign w[1]=..) never mark the net
    // resolved. Anything not provably disjoint (a dynamic index, a
    // whole-net/array driver) covers the whole net and so overlaps every other
    // driver. Procedural writes are not continuous drivers and are not tracked.

    static hir::Inst::Tag net_resolve_tag(NetType::NetKind kind);

    static std::optional<int> net_pull_value(NetType::NetKind kind);

    static uint8_t net_pull_strength(NetType::NetKind kind);

    // The bits of a net (or variable) that a chain of selects and members refers
    // to (LRM 11.5). Its bits are numbered as one vector: unpacked array elements
    // from the right bound of the range, unpacked struct members in declaration
    // order, and the bits of a packed value from the LSB.
    struct NetBits {
        enum class Kind : uint8_t {
            Fixed,   // exactly the bits [lo, lo + width)
            None,    // no bit: out of range, or an index with x or z (LRM 11.5.1)
            RunTime, // somewhere in [lo, lo + width): an index is not constant, or all of it is assumed
        };
        Kind     kind  = Kind::RunTime;
        uint64_t lo    = 0;
        uint64_t width = UINT64_MAX;
        // Low bits of the selected value that lie below the first bit that exists.
        uint32_t skip = 0;
        // With Fixed: the chain goes through a member of an unpacked union.
        bool through_union = false;

        [[nodiscard]] bool overlaps(const NetBits& o) const {
            return kind != Kind::None && o.kind != Kind::None && lo < o.lo + std::min(o.width, UINT64_MAX - o.lo) &&
                   o.lo < lo + std::min(width, UINT64_MAX - lo);
        }
    };

    // Somewhere in all of the net (NetBits' defaults).
    static NetBits whole_net() {
        return NetBits{};
    }

    void record_net_driver_region(const ValueSymbol& raw, const NetBits& reg);

    void record_net_driver_whole(const ValueSymbol& sym);

    void force_net_resolved(ir::Signal net);

    static bool is_elaboration_constant(const ValueSymbol& s);

    std::optional<ir::Index> try_lower_constant_select(const Expression& expr, hir::Builder& b, ir::SourceLoc l);

    ir::Place select_base_lvalue(const Expression& base, hir::Builder& b, ir::SourceLoc l);

    void record_net_driver(const Expression& lhs);

    // The bits of `root` that `lhs`, a chain of selects and members rooted at it,
    // refers to. `mode` is how an index is folded.
    NetBits net_bits(const Expression& lhs, const ValueSymbol& root, Fold mode = Fold::Required);

    NetBits flat_bits(const slang::ast::Type& type, std::span<const Expression* const> selects, Fold mode);

    // The place of bits [lo, lo + width) of `whole`, a value of `type`, numbered as
    // NetBits does. They lie within one packed leaf.
    ir::Place bits_place(ir::Place               whole,
                         const slang::ast::Type& type,
                         uint64_t                lo,
                         uint64_t                width,
                         hir::Builder&           b,
                         ir::SourceLoc           l);

    // -- Multi-driver net resolution (LRM 6.6.1, wire/tri, no strengths) --
    //
    // A net that Classify found to have >= 2 overlapping drivers is "resolved":
    // Emit routes each of its drivers to a private full-width slot signal
    // (alloc_driver_slot) instead of storing the net directly, and
    // emit_wire_resolvers resolves all the slots at once (WireRes / WandRes /
    // WorRes) into the net at the end of lowering. A single-driver net is never
    // in resolved_nets_ and keeps the plain-store fast path untouched. V1
    // supports whole-net drivers only.

    static bool is_whole_net_lvalue(const Expression& e);

    std::optional<ir::Signal> resolved_net_of(const Expression& lhs);

    static uint8_t strength_level(const std::optional<slang::ast::DriveStrength>& s);

    static uint16_t pack_strength(
      const std::pair<std::optional<slang::ast::DriveStrength>, std::optional<slang::ast::DriveStrength>>& ds);

    ir::Signal alloc_driver_slot(ir::Signal    net,
                                 ir::SourceLoc l,
                                 uint16_t      strength       = 0x0303,
                                 bool          program_driver = false);

    // The net symbol of each aliasing inout port -> the instance that declares
    // the port and the port's name there (alias_syms_).
    struct AliasSymbol {
        uint32_t    scope = 0;
        std::string port;
    };

    // A driver of `net` that goes through an aliasing port of the current
    // instance: the port, or null when the lvalue is anything else. Only a
    // whole integral net or a constant packed range of one qualifies; the
    // other shapes keep storing through the port directly (and fail loudly if
    // the net resolves, as they always have).
    const AliasSymbol* contribution_port(const Expression& left);

    // The aliasing port of the current instance that `net` is reached through, if
    // the whole net is one a driver can contribute to (a whole integral net).
    const AliasSymbol* contribution_port(const ValueSymbol& net);

    // The net a driver stages through a slot or a contribution: the resolved
    // net of `left`, or the net behind its aliasing port.
    std::optional<ir::Signal> driver_net_of(const Expression& left);

    // The signal one driver of `net` stores into: a contribution of the
    // current instance when `left` goes through an aliasing port, else a
    // fresh driver slot (alloc_driver_slot).
    ir::Signal driver_slot(ir::Signal        net,
                           const Expression& left,
                           ir::SourceLoc     l,
                           uint16_t          strength       = 0x0303,
                           bool              program_driver = false);

    // driver_slot for a driver already known to go through `port` (null: a fresh
    // slot).
    ir::Signal driver_slot_via(const AliasSymbol* port,
                               ir::Signal         net,
                               ir::SourceLoc      l,
                               uint16_t           strength       = 0x0303,
                               bool               program_driver = false);

    // Make a contribution of the instance `depth` levels down scope_stack_,
    // bound as Attribution::Contribution says, and return the signal its body
    // stores through.
    ir::Signal contribute(size_t            depth,
                          const std::string& port,
                          ir::Signal        net,
                          ir::SourceLoc     l,
                          uint16_t          strength,
                          bool              program_driver);

    // alloc_driver_slot for a slot that belongs to instance `scope`.
    ir::Signal alloc_slot_in(uint32_t scope, ir::Signal net, ir::SourceLoc l, uint16_t strength, bool program_driver);

    ir::InstanceScope* scope_node(uint32_t id);

    // The node of instance `id` in the tree of the top being lowered, or null when
    // the instance is another top's.
    ir::InstanceScope* find_node(uint32_t id);

    ir::Signal register_signal_in(ir::InstanceScope& node, ir::SignalInfo info);

    // The instance a declaration belongs to, whoever lowers it first: where the
    // storage it owns lives (a static local of a subroutine, a static class
    // property) and what names it. LRM 13.3.1 and 13.4.2 give each instance of a
    // module its own copy of a subroutine's statics, and 8.9 each class its own
    // properties, so a body reached from another instance (`a.f()` from the
    // parent) must not put them under the caller.
    struct Home {
        ir::InstanceScope* node = nullptr;
        // The flat name prefix of the declaring scope's instance.
        std::string instance_prefix;
        // The same, then the generate blocks between the instance and the scope.
        std::string prefix;
    };

    // The home of a declaration made in `decl`; none for a declaration of no
    // instance (a package's or `$unit`'s, which the globals Lowerer owns) and for
    // one of another top's instances, which this Lowerer cannot reach (a
    // hierarchical call across tops builds the callee's body under the caller's
    // top, and its statics stay with the caller as they always have).
    std::optional<Home> home_of(const Scope* decl);

    // The signal of the static variable `decl`, whose home is `home`. It belongs to the
    // home's instance or, for a package or `$unit`, to the unit that declares it, whichever
    // body reaches it first. Without either (a declaration of another top) it stays with the
    // instance being lowered.
    ir::Signal register_declared_signal(const std::optional<Home>& home, const Symbol& decl, ir::SignalInfo info);

    ir::Ref def_constant_ref(uint32_t width, bool one);

    ir::Ref z_constant_ref(uint32_t width);

    ir::Index build_driver_slot_value(ir::Signal        net,
                                      const Expression& left,
                                      ir::Index         driven,
                                      hir::Builder&     b,
                                      ir::SourceLoc     l);

    void reject_concat_resolved_driver(const Expression& lhs);

    // `left` is what the driver assigns, null for the whole net.
    void store_driver_slot(ir::Signal        net,
                           const Expression* left,
                           ir::Signal        slot,
                           ir::Index         val,
                           const Expression* delay_expr,
                           hir::Builder&     b,
                           ir::SourceLoc     l);

    void emit_resolved_driver(ir::Signal                  net,
                              const AssignmentExpression& a,
                              const Expression&           left,
                              hir::Builder&               b,
                              ir::SourceLoc               l,
                              uint16_t                    strength   = 0x0303,
                              const Expression*           delay_expr = nullptr);

    void emit_wire_resolvers();

    // -- MOS switch strength (LRM 28.13, 28.14) --
    //
    // A MOS switch passes the strength of its data input to its output, and a
    // resistive one reduces it. Clotho has no strength on a net's value, so every
    // switch drives strong. That is exact whenever no other driver or pull
    // competes with the switch's strength, or the strengths involved order the same
    // as strong does; check_mos_switch_strength refuses the rest. Classify records
    // what it needs (note_weak_driver, note_mos_switch); the verdict runs in Emit,
    // once Classify has seen every driver of the design.
    struct MosSwitch {
        // The net the switch drives, and the net its data input reads (empty for a
        // constant, a variable or an expression: those drive strong).
        ir::Signal                out;
        std::optional<ir::Signal> data;
        // The data input names a net in a shape the switch lowering reads as an
        // expression (an element of a net array): the strength it would pass is
        // then unknown.
        bool data_opaque;
        bool resistive;
        // Drivers the switch makes on `out`: 1, or 2 for a cmos (its two halves).
        uint32_t drivers;
    };
    // Per-switch and per-net results of the strength propagation over every
    // switch Classify recorded; built on first use by mos_strength().
    struct MosStrength {
        // Possible strength levels (a bit set, see Nets.cpp) of each switch's output,
        // parallel to mos_switches_.
        std::vector<uint8_t> levels;
        // Output net -> indices of the switches driving it.
        ankerl::unordered_dense::map<uint32_t, std::vector<uint32_t>> by_out;
    };

    void note_weak_driver(const Expression& lhs);

    std::optional<MosSwitch> mos_switch_info(const PrimitiveInstanceSymbol& gi);

    void note_mos_switch(const PrimitiveInstanceSymbol& gi);

    const MosStrength& mos_strength();

    void check_mos_switch_strength(const PrimitiveInstanceSymbol& gi, const Expression& out_left);

    ir::Index every_element(ir::Ref ty, ir::Index val, hir::Builder& b, ir::SourceLoc l);

    // -- Processes --

    void lower_continuous_assign(const ContinuousAssignSymbol& sym);

    // A hidden signal `name` + `suffix` of a delayed driver.
    ir::Signal delay_signal(const std::string& name, std::string_view suffix, ir::Ref type, ir::SourceLoc l);

    // The targets of `lhs` that a `force` can hold.
    std::vector<const Expression*> force_held_targets(const Expression& lhs);

    void write_defaults(std::span<const Expression* const> targets, hir::Builder& b, ir::SourceLoc l);

    template<typename Copy>
    void copy_delivered(ir::Index                          arrived,
                        std::span<const Expression* const> held,
                        hir::Builder&                      b,
                        ir::SourceLoc                      l,
                        Copy                               copy);

    template<typename Bind>
    void add_delayed_bits(const std::string&                 name,
                          hir::Builder&                      ib,
                          ir::Index                          value,
                          std::vector<ir::WaitEvent>         events,
                          const Expression&                  delay,
                          ir::SourceLoc                      l,
                          std::span<const Expression* const> held,
                          Bind                               bind);

    template<typename Bind>
    void add_delayed_assign(const Expression&                  rhs,
                            const slang::ast::Type&            type,
                            const Expression&                  delay,
                            ir::SourceLoc                      l,
                            std::span<const Expression* const> held,
                            Bind                               bind);

    std::vector<ir::WaitEvent> continuous_events(const Expression& e);

    void add_continuous_process(std::vector<ir::WaitEvent> wait_events,
                                ir::SourceLoc              l,
                                hir::Builder&              b,
                                bool                       reactive_home = false,
                                const hir::Builder*        stores        = nullptr);

    // -- Procedural continuous assignment: force / release (LRM 10.6.2) --
    //
    // Whole-scalar variables (integral or real) and nets. Variables carry their
    // state on their signals (ir::SignalInfo::force); nets carry theirs below.
    // Nets, bit/part/element-selects and aggregates are guarded loud below.
    PcaTargets  own_pca_;
    PcaTargets* pca_ = &own_pca_;

    // Force and release of a net (LRM 10.6.2). A net has no procedural writers to
    // gate; instead its resolver lays the forced bits over the value of its drivers
    // (emit_wire_resolvers, the one place that does). The forced state is kept for
    // each packed leaf of the net that a `force` statement reaches: the whole of a
    // packed net, or one element or member of an unpacked one.
    struct NetForceLeaf {
        uint64_t   lo    = 0; // first bit of the net, numbered as NetBits does
        uint32_t   width = 0;
        ir::Signal val{ 0 };    // `width`-wide: the value of the forced bits
        ir::Signal forced{ 0 }; // 2-state, at least 32 wide: bit i set while bit `lo + i` is forced
        ir::Signal owner{ 0 };  // 2-state i32 [width-1:0]: which statement forced each bit last
        ir::Signal bit{ 0 };    // 2-state i32: the counter of a loop over the bits
        ir::Signal found{ 0 };  // 2-state i32: whether a statement still owns a bit
        ir::Ref    owner_type{};
    };
    // One `force` statement of a net. Its id in `owner` is 1 + its index.
    struct NetForceSite {
        NetBits    bits;     // what its select refers to
        uint32_t   leaf = 0; // index into ForcedNet::leaves
        ir::Signal rhs{ 0 }; // `bits.width`-wide: its right-hand side as it was last evaluated
    };
    // A net with both a net delay (LRM 28.16) and a force site. The delay is the
    // drivers' and the force is the net's (LRM 10.6.2), so the delayed fold cannot
    // be stored into the net itself: it would land over an active force, and the
    // inertial store would take the forced value for the net's own. The resolver
    // keeps the delayed fold in `delayed` and lays the forced bits over it for the
    // net. `fold` is the latest undelayed fold: a release copies it into the freed bits
    // of `delayed`, so they take the drivers' value at once (release_net, LRM note 49).
    // Allocated with the net's first force site (register_net_force_site).
    struct NetDelayShadow {
        ir::Signal delayed{ 0 };
        ir::Signal fold{ 0 };
    };
    // A net with a `force` statement.
    struct ForcedNet {
        const slang::ast::Type*       type = nullptr; // of the net
        std::vector<NetForceSite>     sites;
        std::vector<NetForceLeaf>     leaves;
        std::optional<NetDelayShadow> delay; // with a net delay
    };
    // Keyed by net handle.
    ankerl::unordered_dense::map<uint32_t, ForcedNet> forced_nets_;
    // Net handle -> the zero-formal function that re-folds the net's drivers and
    // lays its forced bits over them. The resolver process calls it, and so does a
    // `release` of the net, so the net takes its driven value at once (LRM
    // 10.6.2) instead of when the resolver process next runs. A plain function,
    // not a task, because a release may sit in a function. Reserved on first
    // use, filled by emit_wire_resolvers.
    ankerl::unordered_dense::map<uint32_t, ir::FunctionId> net_resolver_fn_;

    ir::FunctionId net_resolver_fn(uint32_t net);
    // A net target of a `force` statement -> (net handle, index into ForcedNet::sites) so the
    // Emit lowering reuses the site the Classify scan (scan_force_targets) created, or
    // nullopt when the target's select has no bit of the net.
    ankerl::unordered_dense::map<const Expression*, std::optional<std::pair<uint32_t, uint32_t>>> target_force_site_;

    // The index in `forced.leaves` of the leaf of the net that holds bit `bit`,
    // made at the first force that reaches it.
    uint32_t force_leaf(ForcedNet& forced, ir::Signal net, uint64_t bit);

    // Bits [from, from + width) of `value`, a `value_width`-wide 4-state value.
    ir::Index value_bits(ir::Index     value,
                         uint32_t      value_width,
                         uint32_t      from,
                         uint32_t      width,
                         hir::Builder& b,
                         ir::SourceLoc l);

    // The part of `value`, assigned to a select of a net that is `select_width` wide,
    // that lands on the bits `bits` of the net (LRM 11.5.1).
    ir::Index landing_bits(ir::Index      value,
                           uint32_t       select_width,
                           const NetBits& bits,
                           hir::Builder&  b,
                           ir::SourceLoc  l);

    // A `leaf.forced` constant: bits [first, first + count) set and the others
    // clear with `inside`, the reverse without it.
    ir::Index forced_mask(const NetForceLeaf& leaf,
                          uint32_t            first,
                          uint32_t            count,
                          bool                inside,
                          hir::Builder&       b,
                          ir::SourceLoc       l);

    // `body(i)` for each i of [first, first + count), a loop at run time.
    template<typename Body>
    void for_each_bit(const NetForceLeaf& leaf,
                      uint32_t            first,
                      uint32_t            count,
                      Body                body,
                      hir::Builder&       b,
                      ir::SourceLoc       l);

    // For each bit i of [first, first + count) of `leaf` that is forced, bit i of
    // `dst()` takes bit i of `src()`; both give a place of the leaf's width.
    template<typename Dst, typename Src>
    void copy_forced_bits(const NetForceLeaf& leaf,
                          uint32_t            first,
                          uint32_t            count,
                          Dst                 dst,
                          Src                 src,
                          hir::Builder&       b,
                          ir::SourceLoc       l);

    // One target of a force, release, assign or deassign: the statement's whole target, or an
    // operand of a concatenation or streaming concatenation of targets.
    struct OverrideTarget {
        const Expression* expr;
        // For an operand, where its bits begin in the value the statement assigns.
        std::optional<uint32_t> at{};
    };

    // A target of one force or procedural `assign` statement, with what says whether the
    // statement still holds it.
    struct Override {
        struct Variable {
            ir::Signal signal{};
            ir::Signal state{}; // of the statement's layer, force or `assign`
            // For `assign`, the force state, which overrides it while it is not 0 (LRM 10.6.2).
            std::optional<ir::Signal> above{};
        };
        struct Net {
            uint32_t net  = 0; // handle
            uint32_t site = 0; // the statement's index in ForcedNet::sites
        };

        OverrideTarget target;
        // The statement's id: in Variable::state, or in the owners of a net's bits.
        uint32_t                    id = 0;
        std::variant<Variable, Net> where;
    };

    static std::vector<OverrideTarget> override_targets(const Expression& lhs);

    std::optional<Override> bind_force(const OverrideTarget& target);

    Override bind_procedural_assign(const OverrideTarget& target);

    ir::Index override_value(const AssignmentExpression&     a,
                             std::span<const OverrideTarget> targets,
                             hir::Builder&                   b,
                             ir::SourceLoc                   l);

    ir::Index override_bits(ir::Index value, const OverrideTarget& target, hir::Builder& b, ir::SourceLoc l);

    // The process that keeps the right-hand side of a force or procedural `assign` in the
    // targets the statement still holds.
    void add_override_reeval(const AssignmentExpression&     a,
                             std::span<const OverrideTarget> targets,
                             std::span<const Override>       overrides,
                             ir::SourceLoc                   l);

    const ValueSymbol* force_target(const Expression& lhs, bool* is_net);

    const ValueSymbol* force_target_var(const Expression& lhs);

    // The force / procedural `assign` state of `sym`'s signal, or nullopt when nothing can
    // hold it.
    std::optional<ir::ForceState> force_state_of(const ValueSymbol& sym);

    void scan_force_targets(const Statement& body);

    void alloc_unscoped_pca_states();

    void join_pca_targets();

    ir::Signal new_pca_state(const char* tag, ir::Signal target, ir::InstanceScope* node);

    void register_pca_site(const ProceduralAssignStatement& s);

    void register_net_force_site(const Expression& lhs, const ValueSymbol& root);

    static const MemberAccessExpression* vif_member_access(const Expression& lhs);

    ir::Index site_const(uint32_t id, hir::Builder& b, ir::SourceLoc l);

    // `state_lv`, when given, receives the lvalue of the state signal the predicate reads, for
    // the override mark of a store the predicate guards.
    ir::Index site_is(ir::Signal                site,
                      uint32_t                  id,
                      hir::Builder&             b,
                      ir::SourceLoc             l,
                      std::optional<ir::Place>* state_lv = nullptr);

    bool is_externally_driven_port(const ValueSymbol& sym);

    const ValueSymbol* pca_target_var(const Expression& lhs, const char* verb);

    void check_force_target_singular(const Expression& lhs, const char* verb);

    void lower_proc_assign(const ProceduralAssignStatement& s, hir::Builder& b);

    void lower_proc_deassign(const ProceduralDeassignStatement& s, hir::Builder& b);

    void release_variable(const Expression& lv, bool release, hir::Builder& b, ir::SourceLoc l);

    // Frees the bits of the net that `lv` refers to. Gives the net when it has to be
    // resolved again.
    std::optional<uint32_t> release_net(const Expression&  lv,
                                        const ValueSymbol& root,
                                        hir::Builder&      b,
                                        ir::SourceLoc      l);

    void lower_net_initializer(const NetSymbol& ns);

    // -- Gate primitives (LRM 28.4, 28.5) --
    //
    // Each gate instance lowers to a self-starting continuous-assign process:
    // the same comb-process path that handles `assign` statements. This reuses
    // the existing thunk elision, comb-fusion, and topo-sort infrastructure
    // with no dedicated gate evaluation engine.
    //
    // Non-trivial terminal expressions (not a plain signal reference or constant
    // bit-select) are first lowered to implicit nets via separate continuous
    // assigns (LRM 4.9.6), same as before.

    // Local gate types — not stored in the module; only used during lowering.
    enum class GateOp : uint8_t { And, Nand, Or, Nor, Xor, Xnor, Buf, Not };
    struct GateTerm {
        ir::Signal sig = ir::Signal{ 0 };
        uint32_t   bit = 0;
    };
    struct GateInput {
        ir::Signal sig        = ir::Signal{ 0 };
        uint32_t   bit        = 0;
        uint8_t    const_code = 0;
        bool       is_const   = false;
    };

    // A three-state gate (bufif/notif, LRM 28.6). `active_high` is the control
    // level that enables the driver (1 for bufif1/notif1, 0 for bufif0/notif0);
    // `invert` distinguishes notif (inverts the data) from bufif.
    struct TriGate {
        bool active_high = false;
        bool invert      = false;
    };

    static std::optional<TriGate> tristate_gate_of(std::string_view name);

    static std::optional<TriGate> mos_switch_of(std::string_view name);

    static std::optional<GateOp> gate_op_of(std::string_view name);

    static hir::Inst::Tag gate_fold_tag(GateOp op);

    static bool gate_inverted(GateOp op);

    static const Expression& unwrap_conversions(const Expression& e);

    std::optional<ir::Signal> gate_select_base(const Expression& value);

    // The bit of its signal that bit 0 of `term`, a select of a whole signal, is.
    std::optional<uint32_t> gate_select_bit(const Expression& term, const Expression& base, Fold mode);

    // `mode` is how a bit-select index is folded: Required for an output terminal
    // (a net_lvalue takes a constant_select, LRM A.8.5), Runtime for an input,
    // which is any expression. A part-select bound is always Required.
    std::optional<GateTerm> gate_static_term(const Expression& e, Fold mode);

    // The (signal, bit) a 1-bit constant select of a packed signal names through any
    // chain of selects and packed-struct members (LRM 7.2.1), which gate_static_term
    // does not follow. Output terminals only: the indexes fold as Required.
    std::optional<GateTerm> gate_packed_term(const Expression& lhs);

    GateInput lower_gate_input(const Expression& e, std::string_view inst_name, uint32_t input_index);

    GateTerm lower_gate_output(const Expression& conn);

    void lower_pull_source(const PrimitiveInstanceSymbol& gi, bool up);

    void lower_pull_terminal(const Expression& term, bool up, uint8_t level, ir::SourceLoc l);

    // `part` is the bit- or part-select of `net` a pullup / pulldown names, or null
    // for the whole net.
    void emit_pull_driver(const ValueSymbol& net,
                          const Expression*  part,
                          bool               up,
                          uint8_t            level,
                          ir::SourceLoc      l,
                          bool               program_driver);

    void lower_unconnected_drive(const PortSymbol& p, bool up, bool program_driver);

    void lower_cmos_switch(const PrimitiveInstanceSymbol& gi);

    void lower_gate(const PrimitiveInstanceSymbol& gi);

    ir::Place gate_bit_lvalue(ir::Signal sig, uint32_t bit, hir::Builder& b, ir::SourceLoc l);

    void check_gate_output_width(const Expression& left);

    ir::Index gate_output_value(const Expression& left, ir::Index val, hir::Builder& b, ir::SourceLoc l);

    ir::Index gate_input_value(const GateInput& in, hir::Builder& b, ir::SourceLoc l, bool pass_z = false);

    void collect_gate_sensitivity(std::span<const GateInput> inputs, std::vector<ir::WaitEvent>& wait_events);

    ir::Index gate_folded_value(GateOp                      op,
                                std::span<const GateInput>  inputs,
                                std::vector<ir::WaitEvent>& wait_events,
                                hir::Builder&               b,
                                ir::SourceLoc               l);

    ir::Index gate_tristate_value(TriGate                     tg,
                                  const GateInput&            data,
                                  const GateInput&            ctrl,
                                  std::vector<ir::WaitEvent>& wait_events,
                                  hir::Builder&               b,
                                  ir::SourceLoc               l,
                                  bool                        pass_z = false);

    void emit_gate_as_process(const Expression&          left,
                              GateTerm                   output,
                              ir::Index                  val,
                              std::vector<ir::WaitEvent> wait_events,
                              hir::Builder&              b,
                              ir::SourceLoc              l,
                              const Expression*          delay_expr = nullptr);

    void emit_gate_resolved_driver(const Expression&          left,
                                   ir::Signal                 net,
                                   ir::Index                  val,
                                   std::vector<ir::WaitEvent> wait_events,
                                   hir::Builder&              b,
                                   ir::SourceLoc              l,
                                   uint16_t                   strength   = 0x0303,
                                   const Expression*          delay_expr = nullptr);

    void wire_ports(const InstanceSymbol& child);

    void check_value_port_nets(const PortSymbol& p, const Expression& expr);

    // Returns the first constraint_mode query in `expr` that a process sensitive to it cannot wake on.
    const CallExpression* collect_expr_reads(const Expression& expr, std::vector<ir::WaitEvent>& out);

    ir::Index lower_port_output(const AssignmentExpression& a, ir::Index port_value, hir::Builder& b);

    static const Statement& unwrap_blocks(const Statement& stmt);

    static const Symbol* outermost_named_block(const Statement& body);

    void lower_procedural_block(const ProceduralBlockSymbol& sym);

    static bool is_event_control(const TimingControl& tc);

    const Expression* collect_wait_events(const TimingControl& tc, std::vector<ir::WaitEvent>& out);

    void collect_wait_events_impl(const TimingControl&        tc,
                                  std::vector<ir::WaitEvent>& out,
                                  const Expression*&          iff,
                                  uint32_t&                   n_events);

    void collect_inferred_sensitivity(const Statement&            body,
                                      SensitivityMode             mode,
                                      std::vector<ir::WaitEvent>& out,
                                      HandleReads*                handles = nullptr);

    static ir::Edge to_edge(slang::ast::EdgeKind edge);

    void push_prop_wait_events(const SignalEventControl&              ev,
                               const slang::ast::ClassPropertySymbol& prop,
                               std::vector<ir::WaitEvent>&            out);

    void refuse_container_event_control(const SignalEventControl& ev);

    bool event_expr_on_heap(const Expression& e);

    void refuse_detached_member_event(const TimingControl& tc);

    ir::Index prop_notifier_handle(const Expression&                      e,
                                   const slang::ast::ClassPropertySymbol& prop,
                                   ir::Edge                               edge,
                                   hir::Builder&                          b,
                                   bool                                   null_ok = false);

    // True when a `@(...)` on this expression needs a runtime event HANDLE rather
    // than a signal: it is event-typed but is not a plain reference to a declared
    // event variable. `@(ev[i])`, `@(obj.e)`, `@(s.e)` and `@(<formal>)` are the
    // cases; each names an object that no signal identifies.
    bool events_merge_ = false;
    bool design_dumps_vcd_      = false;
    bool design_dumps_packages_ = false;

    bool event_wait_needs_handle(const Expression& e);

    bool sensitivity_needs_handle(const TimingControl& tc);

    // Set while an INTRA-BODY wait is being collected: the builder its handle
    // expressions lower into. Null while a process's static sensitivity is
    // collected, which is what makes event_signal refuse a frame-held event there.
    hir::Builder* wait_builder_ = nullptr;
    // Set when a listed event was a member of a never-bound virtual interface:
    // the located LRM 25.9 run-time fatal just emitted replaces the wait, so an
    // empty event list is complete rather than malformed (lower_event_wait).
    bool wait_dead_ = false;


    ir::Signal event_signal(const Expression& e);

    ir::Signal synth_event_net(const Expression& e);

    uint32_t anon_local(ir::Ref type);

    // What a process waiting on an expression parks on (LRM 9.4.2, 9.4.3): `wait`'s
    // condition, and an event expression that is sampled (lower_sampled_event_wait).
    struct ExprWaitDeps {
        // Signals, each an any-change wait: those the expression names and those the
        // subroutines it calls name.
        std::vector<ir::WaitEvent> reads;
        // Members read through a virtual interface handle.
        std::vector<VifRead> vif_reads;
        // Class properties the expression names, by kind.
        ClassPropReadScan props;
        // Fork-captured automatics it names, each in a box with a notifier.
        std::vector<const ValueSymbol*> boxed;
        // A fork-captured automatic it names whose type has no notifier, or null.
        const ValueSymbol* unnotified_box = nullptr;
        // The expression names a property of a type with no notifier (a covergroup
        // handle) and nothing else that can wake a process waiting on it.
        bool unwakeable = false;
    };

    ExprWaitDeps expr_wait_deps(const Expression& e);

    struct ParkReads;


    // `vif` takes the members read through virtual interfaces; without it their signals in
    // every instance they may mean join `reads`.
    void add_callee_wait_events(const Expression&           e,
                                std::vector<ir::WaitEvent>& reads,
                                std::vector<VifRead>*       vif = nullptr);

    // Refuses a constraint_mode() call that a process is sensitive to (E0085): a change of the
    // mode does not wake the process. rand_mode() is not refused; it has the same gap (#1253).
    [[noreturn]] void refuse_mode_read(const CallExpression& call);
    // The overrides the callee walks use: the pre-pass's, once it has run.
    const MethodOverrides& method_overrides() const;

    void push_wait_edges(const ExprWaitDeps&        deps,
                         const ParkReads&           park,
                         hir::Builder&              b,
                         ir::SourceLoc              l,
                         std::vector<ir::WaitEdge>& edges);

    // Whether the event expression `e` is waited on by sampling it: it reads heap state
    // (event_expr_reads_heap, or a fork-captured automatic) and something can wake the
    // process that waits on it.
    bool event_expr_sampled(const Expression& e);

    // How an event control is waited on (LRM 9.4.2, 9.4.2.1).
    enum class EventWait : uint8_t {
        // No term is sampled, so each has a wait source of its own: a signal, an event, a
        // property or a member by itself, an expression over signals alone
        // (collect_wait_events). A sampled term that only calls a method beside a plain
        // one stays here as well (docs/TODO.md).
        Static,
        // At least one term is sampled and every other term reads heap state too, so one
        // loop samples them all (lower_sampled_event_wait).
        Sampled,
        // A sampled term that reads a class property or a virtual-interface member, beside
        // a signal or an event: refused for now. A wake does not say which registration
        // woke it, so the loop would lose what the plain term's own wait catches (a pulse
        // that reverts in its step, which is still an event, LRM 9.4.2).
        Mixed,
    };

    // `terms` receives the terms of a Sampled control in source order.
    EventWait classify_event_control(const TimingControl& tc, std::vector<const SignalEventControl*>* terms = nullptr);

    ir::Index sampled_event_hit(ir::Index            old,
                                ir::Index            cur,
                                ir::Ref              ty,
                                slang::ast::EdgeKind edge,
                                hir::Builder&        b,
                                ir::SourceLoc        l);

    void lower_sampled_event_wait(std::span<const SignalEventControl* const> members, hir::Builder& b, ir::SourceLoc l);

    void declare_shared_notifiers(const RootSymbol& root);

    const SharedNotifiers::Entry* shared_notifier(const slang::ast::Symbol& sym) const;

    void register_shared_notifier(const slang::ast::Symbol& sym, ir::Ref class_ref, uint32_t field, bool container);

    void lower_vif_clocking_drive(const MemberAccessExpression& ma, const AssignmentExpression& a, hir::Builder& b);

    void lower_event_wait(const TimingControl& tc, hir::Builder& b, ir::SourceLoc l);

    void lower_implicit_event_wait(const Statement& body, hir::Builder& b, ir::SourceLoc l);

    void emit_inferred_park(const Statement& body, SensitivityMode mode, hir::Builder& b, ir::SourceLoc l);

    void lower_inferred_loop(const Statement& body, bool comb, hir::Builder& b, ir::SourceLoc l);

    void lower_wait_order(const slang::ast::WaitOrderStatement& s, hir::Builder& b);

    void emit_guarded_body(const Statement& body, const Expression& guard, hir::Builder& b, ir::SourceLoc l);

    void emit_guarded_wait(const std::vector<ir::WaitEdge>& edges,
                           const Expression&                guard,
                           hir::Builder&                    b,
                           ir::SourceLoc                    l);

    void lower_intra_timing(const TimingControl& tc, hir::Builder& b, ir::SourceLoc l);

    ir::Signal trigger_target(const Expression& target);

    ir::Index event_handle(const Expression& e, hir::Builder& b);

    std::optional<uint64_t> const_repeat_count(const Expression& e);

    void lower_event_trigger(const EventTriggerStatement& ev, hir::Builder& b);

    const Expression* triggered_event(const Expression& e);

    static std::string_view sequence_method(const CallExpression& call);

    // NOTE: `wait(...)` is lowered by the general `lower_wait_stmt` below (from
    // the wait(expr) feature). It subsumes `wait(e.triggered)`: the read set of
    // the condition includes the event, so `-> e` wakes the wait and the
    // re-tested `.triggered` (stamped this instant) ends it.

    // -- Statements --

    void lower_stmt(const Statement& stmt, hir::Builder& b);

    void lower_disable(const slang::ast::DisableStatement& s, hir::Builder& b);

    void lower_fork(const BlockStatement& blk, hir::Builder& b);

    ir::Index lower_predicate(const Expression& cond, hir::Builder& b);

    ir::Index lower_loop_cond(const Expression& cond, hir::Builder& b);

    bool chain_has_final_else(const ConditionalStatement& c) const;

    void emit_deferred_action(const Statement*      action,
                              uint32_t              defer_mode,
                              bool                  is_fail,
                              slang::SourceLocation site,
                              hir::Builder&         b);

    void lower_deferred_assertion(const ImmediateAssertionStatement& a, hir::Builder& b);

    static const TimingControl* local_event_with_syntax(const TimingControl*             local,
                                                        const slang::syntax::SyntaxNode* want);

    static const TimingControl* body_clock(const AssertionExpr& expr);

    static const Expression* body_disable(const AssertionExpr& expr);

    // The `default disable iff` in effect in scope_ and the scope that declares
    // it, both null with none (LRM 16.15).
    struct DefaultDisable {
        const Expression*        condition = nullptr;
        const slang::ast::Scope* scope     = nullptr;
    };
    DefaultDisable default_disable() const;

    // -- Assertion control (LRM 20.12) ---------------------------------------
    //
    // `$assertoff` and its family name assertions Emit has not reached yet: a
    // `$assertoff(0, sub)` in the top's initial block covers monitors from an
    // instance whose members lower later in the very same pass, and
    // Module::monitors only fills in as Emit goes. So the addressing table
    // cannot be built from the monitor registry. Collect builds it instead --
    // that walk already visits every procedural block to find `force` targets
    // (scan_force_targets), so enumerating the assertions rides along for free,
    // and it settles the one question that has to be answered before any
    // monitor state is allocated: whether this design calls a control task at
    // all. A design that calls none allocates nothing here and emits exactly
    // the signals it emitted before any of this existed.
    //
    // What a control task writes is PER-ASSERTION state and not a global flag,
    // because 20.12 addresses assertions individually: `$asserton` on one scope
    // must not undo an `$assertoff` aimed at another.

    // The control state of one assertion: five 1-bit signals, all in NEGATIVE
    // logic, so every one of them powers up to 0 and 0 IS the LRM's power-up
    // state -- checking, reporting, unlocked. An active-high enable would have
    // to be preset to 1, and the monitor's own state deliberately has no
    // initializer machinery behind it ("All 2-state, so all power up to 0").
    struct MonitorControl {
        // Stop SEEDING new attempts (control types Off and Kill). This gates
        // the seed and nothing else: 20.12 is explicit that attempts already
        // executing are unaffected, so the advance, the verdicts, the state
        // stores and the reports must never read it.
        ir::Signal off{ 0 };
        // Abandon everything in flight (Kill). Held as a REQUEST rather than as
        // a level: the task runs in an arbitrary time slot and the monitor acts
        // only at its own clocking edge, so the request has to survive until
        // that edge -- where it joins `disable iff` in the reset term and is
        // cleared. Same latch, and for the same reason, as
        // MonitorState::abort_seen. Reusing the reset is what makes a kill
        // exactly the abandonment LRM 16.15 already specifies, rather than a
        // second clear that could drift from it.
        ir::Signal kill{ 0 };
        // Pass / fail action suppression (PassOn, PassOff, FailOn, FailOff).
        // Separate bits from `off` because they gate the ACTION BLOCK alone:
        // the automaton has already stepped by the time they are read, so a
        // suppressed report leaves a cover tally advancing behind it.
        ir::Signal poff{ 0 };
        ir::Signal foff{ 0 };
        // Lock / Unlock: while set, no control task may change any of the four
        // above. Every control write is therefore a select on this bit, and the
        // bit itself is the one thing written unconditionally -- Unlock has to
        // be able to escape a lock it is standing inside.
        ir::Signal lock{ 0 };
    };

    // One concurrent assertion, as the Collect walk found it.
    struct AssertSite {
        // Identity, for the Emit-side lookup. Two instances of one module get
        // their own InstanceBodySymbol and therefore their own bound Statement,
        // so `stmt` alone would do; the scope is carried anyway because it is
        // what a wrong answer here would silently alias, and it costs 4 bytes.
        const slang::ast::ConcurrentAssertionStatement* stmt  = nullptr;
        uint32_t                                        scope = ir::Process::no_scope;
        // Which directive it is, for $assertcontrol's directive_type filter
        // (LRM Table 20-7). Read from the AST because the monitor that would
        // otherwise carry it does not exist yet.
        slang::ast::AssertionKind kind = slang::ast::AssertionKind::Assert;
        // The procedural block the assertion sits in, and the innermost named
        // block between the two. Together they answer "does this target name
        // this assertion": a label makes a StatementBlockSymbol, which is what
        // `$assertoff(0, top.ap)` resolves to, and containment in a generate or
        // named block is found by walking up from the procedural block.
        const Symbol* owner = nullptr;
        const Symbol* label = nullptr;
        // Where the control state is allocated: the instance's signal-name
        // prefix, and a location to hang the hidden signals off.
        std::string    prefix;
        ir::SourceLoc  loc{};
        MonitorControl ctl;
    };

    // LRM Table 20-5's control_type codes. The nine named tasks are DEFINED by
    // 20.12 as $assertcontrol with one of these and a fixed assertion_type of
    // 15, so they lower through the same path rather than duplicating it.
    enum class AssertCtl : int32_t {
        Lock         = 1,
        Unlock       = 2,
        On           = 3,
        Off          = 4,
        Kill         = 5,
        PassOn       = 6,
        PassOff      = 7,
        FailOn       = 8,
        FailOff      = 9,
        NonvacuousOn = 10,
        VacuousOff   = 11,
    };

    static int32_t named_control_code(std::string_view name);

    static bool is_assert_control_task(std::string_view name);

    void scan_assert_control(const ProceduralBlockSymbol& blk);

    void scan_disable_targets(const Symbol& from);

    void register_disable_target(const Symbol* t, bool remote);

    void join_disable_targets();

    bool hard_park(const Statement& body);

    bool subroutine_parks(const SubroutineSymbol& sub);

    void flush_deferred_on_resume(hir::Builder& b, ir::SourceLoc l);

    bool design_virtual_forks(slang::ast::Compilation& comp);

    bool design_has_reports(slang::ast::Compilation& comp);

    bool task_flushes_reports();

    bool subroutine_reports(const SubroutineSymbol& sub);

    bool body_may_report(const Statement& body);

    bool design_virtual_parks(slang::ast::Compilation& comp);

    bool task_parks_unseen(const SubroutineSymbol& callee, bool direct);

    void record_assert_site(const slang::ast::ConcurrentAssertionStatement& s,
                            const Symbol*                                  owner,
                            const Symbol*                                  label);

    static ir::InstanceScope* find_scope_node(ir::InstanceScope& root, uint32_t id);

    void alloc_assert_control();

    const MonitorControl* control_for(const slang::ast::ConcurrentAssertionStatement& a);

    static uint32_t control_depth(const AssertSite& site, const Symbol& target);

    static bool targets_cover(const AssertSite& site, const std::vector<const Symbol*>& targets, int32_t levels);

    static int32_t directive_bit(slang::ast::AssertionKind kind);

    bool expect_seen() const;

    int32_t const_control_arg(const Expression& e, const char* what);

    void store_control_bit(ir::Signal sig, bool set, hir::Builder& b, ir::SourceLoc l);

    void store_control_locked(const MonitorControl& ctl, ir::Signal sig, bool set, hir::Builder& b, ir::SourceLoc l);

    void emit_control_write(const MonitorControl& ctl, AssertCtl code, hir::Builder& b, ir::SourceLoc l);

    void lower_assert_control(std::string_view name, const CallExpression& call, hir::Builder& b);

    // -- Concurrent assertions (LRM 16) --------------------------------------
    //
    // `assert property (@(posedge clk) disable iff (rst) a |=> b);`
    //
    // slang hands the whole thing over as one bound AssertionExpr with the
    // clocking event outermost and the disable condition just inside it (see
    // AssertionExpr::bind), so both wrappers are peeled here before the temporal
    // part goes to libsva. A module-item assertion arrives the same way: slang
    // wraps it in a ProceduralBlockSymbol(Always, isFromAssertion), so it reaches
    // this through lower_procedural_block -> lower_forever -> lower_stmt.
    //
    // What comes back is an ir::AssertionMonitor: two automata over interned
    // guard cubes, plus the obligation tracking a property needs. See
    // docs/design/concurrent-assertions.md.

    // The two hidden signals an `expect`'s STATEMENT needs from its monitor (LRM
    // 16.17), and the only part of MonitorState that leaves emit_monitor: the
    // monitor's state is allocated in there, while the statement that stores the
    // request is emitted by the caller into the executing process. Declared up here
    // rather than beside MonitorState because it appears in emit_expect_wait's
    // signature, which an in-class declaration cannot forward-reference.
    //
    // Both Signal{0} for every other directive, which is also what makes a misuse
    // loud rather than silent: storing into signal 0 is not a quiet no-op, it is a
    // write to a real signal, so the emptiness is checked where it is read.
    struct ExpectPorts {
        ir::Signal req{ 0 };
        ir::Signal busy{ 0 };
    };

    void lower_concurrent_assertion(const slang::ast::ConcurrentAssertionStatement& a, hir::Builder& b);

    void expect_shape_check(const ir::AssertionMonitor& monitor, const Expression* disable);

    void emit_expect_wait(uint32_t                                        id,
                          const ExpectPorts&                              ports,
                          const slang::ast::ConcurrentAssertionStatement& a,
                          hir::Builder&                                   b);

    // The action blocks of one concurrent assertion (LRM 16.14), as slang
    // statements. Either may be absent. An absent fail action still reports: the
    // default failure message is the implicit fail action, so it takes the same
    // Reactive-region path rather than being emitted inline in the monitor.
    struct AssertionActions {
        const Statement* pass = nullptr;
        const Statement* fail = nullptr;
    };

    void require_reactive_safe(const Statement& action);

    void require_finish_inlinable(const Statement& action);

    ir::FunctionId build_action_body(const Statement& body, std::string_view name,
                                     std::optional<uint32_t> expect_monitor = std::nullopt);

    ir::FunctionId build_default_fail_body(const ir::AssertionMonitor& mon);

    // -- The monitor step, as ordinary IR ------------------------------------
    //
    // libsva's per-cycle protocol (../libsva/src/Monitor.zig:27-47, with a
    // compiling reference implementation at ../libsva/test/backend.c) walks the
    // live states of an automaton. A code generator cannot: there is no run-time
    // state set to iterate, only constants. Every fold below is therefore
    // transposed onto something that IS compile-time -- the states, or the
    // interned guards -- so that each contributes a constant mask selected by one
    // bit. That transposition is the whole of concurrent-assertions.md 7.2.
    //
    // A mask over N automaton states is one `bit [N-1:0]` value. Clotho's values
    // are arbitrary-precision, so AssertionAutomaton::words is a transport detail
    // of libsva's C API and a row collapses to a single constant here.

    // The hidden state one monitor carries between cycles. All 2-state, so all
    // power up to 0 -- no attempt pending, no trigger in flight.
    struct MonitorState {
        // Trigger state mask. Only with an antecedent.
        ir::Signal trigger{ 0 };
        // Whether the trigger matched last cycle, for `|=>`. Only with one.
        ir::Signal fired{ 0 };
        // One obligation attempt per slot, `depth` of them.
        std::vector<ir::Signal> pending;
        // Which slots hold a live attempt: the ring's carrier for
        // ir::AssertionVerdict::Pending. NOT derivable from `pending != 0`: an
        // attempt seeded into a cycle whose first letter does not hold is empty
        // immediately, and that is a Fails rather than an absent attempt. Deriving
        // occupancy from emptiness loses every such failure -- measured, see
        // ../libsva/test/backend.c:405-411. This is why the lattice has three
        // members and not two.
        ir::Signal occupied{ 0 };
        // One count per obligation state, under AssertionTracking::Counted, and
        // empty under the ring. `pending` and `occupied` are the ring's and are
        // empty here instead: the two disciplines never coexist in one monitor.
        // Entry `s` is absent (Signal{0}) for a state that cannot carry an attempt
        // into the next cycle -- see counted_carries.
        std::vector<ir::Signal> counts;
        // Per-attempt identity, which gives an attempt one verdict
        // (LRM 16.12.7), `attempt_ring_size` bits wide and
        // all absent when that is 0. `tid[s]` is the set of attempts whose antecedent
        // threads sit in trigger state `s`, one bit per live attempt; `oid[k]` is the
        // set of attempts that seeded obligation slot `k`, which is a SET and not one
        // id because attempts whose antecedent matches end in the same cycle impose
        // the same obligation and share the slot -- while still being owed a verdict
        // each; `firedid` carries a `|=>` match's attempts over to the cycle they
        // seed in; `idnow` is the rotating one-hot id the attempt starting this cycle
        // takes.
        std::vector<ir::Signal> tid;
        std::vector<ir::Signal> oid;
        ir::Signal              firedid{ 0 };
        ir::Signal              idnow{ 0 };
        // Attempts every obligation of which has Held so far, still waiting for the
        // attempt to be unable to raise another one. Not a fourth lattice member:
        // the ATTEMPT is still Pending here, and this records that nothing of it has
        // Failed yet. A pass is only the attempt's once nothing of it is left
        // running, and that can be a later cycle than the one its last obligation
        // matched in.
        ir::Signal passing{ 0 };
        // Match tally, for `cover property`.
        ir::Signal covered{ 0 };
        // Attempt tally, for the same: the clocking edges an evaluation of the
        // property started on (not disabled, not $assertoff).
        ir::Signal attempts{ 0 };
        // -- `expect` only (LRM 16.17), both absent for every other directive. --
        //
        // The pending REQUEST: a process executing the statement sets it, and the
        // next clocking edge consumes it as the seed. This is what makes an
        // `expect` a one-shot without a second mechanism -- a bare sequence starts
        // an attempt every cycle, and gating the seed is exactly how $assertoff
        // stops that (see the seed in emit_monitor), so the request rides the same
        // gate from the other side. One bit and not a count: several processes
        // reaching the statement before the same edge are one cohort, because
        // attempts starting on one edge see one signal history and so owe one
        // verdict.
        //
        // Cleared only on an edge that really seeds. A request the disable
        // condition or an $assertoff held back is still owed an attempt, and
        // clearing it there would park the process forever.
        ir::Signal expect_req{ 0 };
        // Whether an attempt of this expect is in flight: set by the edge that
        // seeds one, cleared by the one that resolves it. Read by the STATEMENT,
        // not by the step -- it is what makes a second cohort's arrival refusable
        // (see lower_concurrent_assertion), which is what keeps the waiter queue
        // exactly the cohort of the next attempt to resolve.
        ir::Signal expect_busy{ 0 };
        // One per ASYNCHRONOUS abort, empty entry for a `sync_` one: whether its
        // condition has been seen high since the last clocking edge. An
        // asynchronous abort is read live and LRM 16.12.7 evaluates it at the
        // granularity of the simulation time step, so it can go high and fall
        // again strictly BETWEEN two ticks (`abx` in tests/sva/diff_abort.sv) --
        // which the step would otherwise never see, because the monitor runs
        // every time slot but only acts on an edge. Latching makes the condition
        // a property of the whole cycle rather than of its final instant.
        std::vector<ir::Signal> abort_seen;
        // The clock's value at the previous Observed evaluation. An Observed
        // process is resumed once per time slot rather than woken by a net event,
        // so the monitor detects its own clocking edge and needs one slot of
        // clock history to do it.
        ir::Signal clkprev{ 0 };
        // LRM 20.12 assertion control, or null when the design calls no control
        // task. Not allocated here like the rest: a control task can name an
        // assertion whose monitor Emit has not built yet, so the signals are
        // laid down before Emit starts and this only points at them
        // (alloc_assert_control).
        const MonitorControl* ctl = nullptr;
    };

    ir::Signal new_monitor_state(std::string name, ir::Ref type, ir::SourceLoc l);

    ir::Ref mask_type(uint32_t width);

    MonitorState alloc_monitor_state(const ir::AssertionMonitor& mon, uint32_t id, const MonitorControl* ctl);

    static bool row_is_zero(std::span<const uint64_t> row);

    static std::span<const uint64_t> table_row(const std::vector<uint64_t>& table, uint32_t index, uint32_t words);

    static bool rows_intersect(std::span<const uint64_t> a, std::span<const uint64_t> b);

    static uint32_t attempt_ring_size(const ir::AssertionMonitor& mon);

    static bool root_reads_live(const ir::AssertionMonitor& mon, uint32_t root);

    static std::vector<uint64_t> abort_arming_row(const ir::AssertionAutomaton& au, const ir::AssertionAbort& abort);

    ir::Ref mask_const(std::span<const uint64_t> row, uint32_t states);

    ir::Index zero_mask(uint32_t width, hir::Builder& b, ir::SourceLoc l);

    ir::Index slot_mask(uint32_t bit, uint32_t width, hir::Builder& b, ir::SourceLoc l);

    ir::Index load_signal(ir::Signal sig, hir::Builder& b, ir::SourceLoc l);

    ir::Index bit_not(ir::Index v, hir::Builder& b, ir::SourceLoc l);

    ir::Index mask_any(ir::Index mask, hir::Builder& b, ir::SourceLoc l);

    ir::Index mask_bit(ir::Index mask, uint32_t bit, uint32_t width, hir::Builder& b, ir::SourceLoc l);

    ir::Index mask_popcount(ir::Index mask, uint32_t width, hir::Builder& b, ir::SourceLoc l);

    ir::Index int_const(uint64_t v, uint32_t width, hir::Builder& b, ir::SourceLoc l);

    ir::Index rotl1(ir::Index v, uint32_t width, hir::Builder& b, ir::SourceLoc l);

    void store_gated(ir::Signal    sig,
                     ir::Index     value,
                     ir::Index     active,
                     ir::Index     edge,
                     uint32_t      width,
                     hir::Builder& b,
                     ir::SourceLoc l);

    ir::Index next_attempt_id(const MonitorState& st,
                              uint32_t            ring,
                              ir::Index           active,
                              ir::Index           edge,
                              hir::Builder&       b,
                              ir::SourceLoc       l);

    std::vector<ir::Index> advance_attempt_ids(const ir::AssertionMonitor& mon,
                                               const MonitorState&         st,
                                               uint32_t                    ring,
                                               ir::Index                   cur_t,
                                               ir::Index                   next,
                                               ir::Index                   id_now,
                                               ir::Index&                  fired,
                                               hir::Builder&               b,
                                               ir::SourceLoc               l);

    ir::Index automaton_advance(const ir::AssertionAutomaton& au,
                                ir::Index                     current,
                                ir::Index                     satisfied,
                                hir::Builder&                 b,
                                ir::SourceLoc                 l);

    ir::Index automaton_satisfy(const ir::AssertionMonitor&   mon,
                                const ir::AssertionAutomaton& au,
                                std::span<const ir::Index>    roots,
                                hir::Builder&                 b,
                                ir::SourceLoc                 l);

    // -- The verdict lattice -------------------------------------------------
    //
    // ir::AssertionVerdict named as the three values the step computes for one
    // attempt, and the single place the three are defined. Before `not` the lattice
    // was implicit and spread over four sites: the two masks taken here, the
    // occupancy bit that says an attempt exists at all, and the end-of-trace flush
    // where Pending finally resolves. Negation is what makes that untenable --
    // `not` maps Holds to Fails and Fails to Holds but Pending to Pending, so the
    // third member has to be a value rather than the absence of the other two.
    //
    // Ring and counted realise it differently and cannot share a type: a ring slot
    // holds one attempt, so each member is a 1-bit value, while a counted state
    // stands for however many attempts are sitting in it and each member is a
    // count. They agree on the lattice, not on its width -- see the counted
    // verdicts in emit_counted_step, which are `matches`, `failures` and the
    // surviving per-state counts in that order.
    struct AttemptVerdict {
        ir::Index holds{};
        ir::Index fails{};
        ir::Index pending{};
    };

    AttemptVerdict ring_verdict(ir::Index held, ir::Index states, ir::Index last, hir::Builder& b, ir::SourceLoc l);

    // -- The counted discipline ----------------------------------------------
    //
    // What an unbounded obligation needs, and what the ring cannot give it: no
    // bound on the obligation's longest match means no pool can be sized. The
    // obligation arrives DETERMINISED instead, so an attempt occupies exactly one
    // state, two attempts in one state have the same future, and the tracker
    // carries a COUNT per state rather than a state vector per attempt.
    //
    // The reference implementation is ../libsva/test/merge.zig's Subsets.run,
    // measured exhaustively against per-attempt ground truth over every 6- and
    // 8-cycle trace. Everything below is that algorithm with its live subset map
    // replaced by compile-time state slots.

    // Width of an attempt counter. See alloc_monitor_state for why 64 and why no
    // saturating add.
    static constexpr uint32_t counter_bits = 64;

    static bool counted_carries(const ir::AssertionAutomaton& au, uint32_t s);

    static bool row_has(const std::vector<uint64_t>& row, uint32_t s);

    static bool row_has_at(const std::vector<uint64_t>& table, size_t base, uint32_t s);

    // Run `body` exactly `count` times.
    //
    // The ring path unrolls its per-attempt work because `depth` is a compile-time
    // constant. A counted monitor's verdicts are a run-time COUNT instead: every
    // attempt waiting in one state resolves in the cycle that state resolves, and
    // how many were waiting is not known until the trace runs. So this is a real
    // loop -- the one part of the counted path that is not straight-line, and only
    // ever around reporting. The automaton step itself stays branch-free.
    template<typename Body>
    void repeat_verdict(ir::Index count, const Body& body, hir::Builder& b, ir::SourceLoc l) {
        const ir::Ref  ty  = mask_type(counter_bits);
        const TempCell rem = make_temp_cell(ty, "sva_verdicts");
        b.write(rem.lv(b, l), count, l);

        b.open_region();
        const ir::Index      cur  = b.load(rem.lv(b, l), l);
        const ir::Index      pred = b.binary(hir::Inst::Tag::Ne, cur, zero_mask(counter_bits, b, l), l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        body();
        const ir::ExtraSlice body_region = b.close_region();

        b.open_region();
        const ir::Index step_cur = b.load(rem.lv(b, l), l);
        const ir::Place dst      = rem.lv(b, l);
        const ir::Index next     = b.binary(hir::Inst::Tag::Sub, step_cur, int_const(1, counter_bits, b, l), l);
        b.write(dst, next, l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body_region, step, /*bottom_test=*/false, l);
    }

    void emit_counted_pends(ir::Index         count,
                            ir::FunctionId    body,
                            ir::Index         active,
                            const ir::Signal* filter,
                            hir::Builder&     b,
                            ir::SourceLoc     l);

    // Redirects assertion-expression operands to their Preponed shadows for the
    // extent of one atom. Scoped rather than a bare flag because lower_predicate
    // can throw a LowerError out of the middle of an expression.
    struct SampledScope {
        Lowerer& owner;
        bool     saved;

        SampledScope(Lowerer& lowerer, bool sampled)
          : owner(lowerer)
          , saved(lowerer.sva_sampled_) {
            owner.sva_sampled_ = sampled;
        }
        ~SampledScope() {
            owner.sva_sampled_ = saved;
        }
        SampledScope(const SampledScope&)            = delete;
        SampledScope& operator=(const SampledScope&) = delete;
    };

    // The $past history of one monitor: per sampled variable, a ring of that
    // variable's earlier sampled values.
    //
    // LRM 16.9.3 measures history in CLOCK TICKS -- a value change function
    // compares the sampled value against the one "from the most recent strictly
    // prior time step in which the clocking event occurred" -- while the Preponed
    // shadow is rewritten every TIME STEP. So the ring cannot live in the
    // sampling process, which has no idea where the ticks are; it is shifted by
    // the monitor, which runs per tick and already detects its own edge.
    //
    // Per MONITOR rather than per variable, which is correctness and not
    // convenience: $past(v) under `@(posedge a)` and under `@(posedge b)` name
    // different values, so a single shared ring per variable could answer at most
    // one of them. It also makes the read/shift order self-evident, because both
    // end up in one straight-line process body.
    struct SvaHistory {
        // One ring of earlier sampled values: entries[k] is the sample from k + 1
        // ADVANCES of this ring ago, so $past(v, n, ...) reads entries[n - 1] and
        // the length is the depth. Entries are created on demand, so it ends up as
        // the largest n the source asks of this ring -- a compile-time constant,
        // because a non-constant n is refused before one is ever requested.
        struct Ring {
            // What an advance stores: the Preponed shadow of `live`, or an entry of
            // another ring, whose history this one is then the history of
            // ($past of a $past).
            ir::Signal source{};
            // The $past gating expression deciding which ticks this ring advances
            // on (LRM 16.9.3), or null for the ungated ring. Part of the ring's
            // identity rather than a decoration on it: $past(v) and $past(v, 1, g)
            // count different ticks, so one ring per variable could answer at most
            // one of them.
            const Expression*       gate = nullptr;
            std::vector<ir::Signal> entries;
        };
        // In first-use order, so the emitted shift is a function of the source
        // rather than of a hash order. Found by a linear scan: a monitor holds as
        // many rings as the (variable, gate) pairs its sampled value functions
        // name, which is a handful.
        std::vector<Ring> rings;
        // Name prefix for the ring signals, and the location to blame them on.
        std::string   base;
        ir::SourceLoc loc;
        // Set while a root that is not sampled is evaluated (a disable or abort
        // condition), which carries no clock to the functions in it (LRM 16.9.3).
        bool unclocked_root = false;
        // The monitor's body. The rules of an assertion's expressions hold for code
        // lowered into it, and not for a function or an initializer that one of them
        // is the first to reach.
        const hir::Builder* body = nullptr;
        // Whether the assertion is queued by a procedure (reads_current_value).
        bool saves_values = false;
        bool expect       = false;
        // The outermost sampled value function whose operand is being lowered, or null.
        const CallExpression* sampled_call = nullptr;
    };

    // One step back in history: `ticks` advances of the rings gated by `gate`.
    struct PastStep {
        const Expression* gate  = nullptr;
        uint32_t          ticks = 1;
    };

    // Takes the sampled reads lowered within its extent one step further back.
    struct PastScope {
        Lowerer& owner;

        PastScope(Lowerer& lowerer, const Expression* gate, uint32_t ticks)
          : owner(lowerer) {
            owner.sva_past_steps_.push_back(PastStep{ .gate = gate, .ticks = ticks });
        }
        ~PastScope() {
            owner.sva_past_steps_.pop_back();
        }
        PastScope(const PastScope&)            = delete;
        PastScope& operator=(const PastScope&) = delete;
    };

    // Publishes the monitor's rings for the extent of its root evaluation. Scoped
    // for the same reason SampledScope is: eval_atom can throw a LowerError out of
    // the middle of an expression.
    struct HistoryScope {
        Lowerer&    owner;
        SvaHistory* saved;

        HistoryScope(Lowerer& lowerer, SvaHistory* hist)
          : owner(lowerer)
          , saved(lowerer.sva_history_) {
            owner.sva_history_ = hist;
        }
        ~HistoryScope() {
            owner.sva_history_ = saved;
        }
        HistoryScope(const HistoryScope&)            = delete;
        HistoryScope& operator=(const HistoryScope&) = delete;
    };

    static bool is_sampled_value_fn(std::string_view name);

    // What a sampled read of `live` reads: its Preponed shadow, taken back through the
    // $past steps in force.
    ir::Signal sva_sampled_signal(ir::Signal live);

    ir::Signal sva_history_slot(ir::Signal source, ir::Signal live, const Expression* gate, uint32_t n);

    void emit_history_shift(SvaHistory& hist, ir::Index edge, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_sampled_value(std::string_view name, const CallExpression& call, hir::Builder& b, ir::SourceLoc l);

    void reject_unsampled_call(const Expression& expr);

    ir::Index lower_sample(const Expression& expr, hir::Builder& b);

    // Whether `b` is the body of the monitor being emitted.
    bool in_assertion(const hir::Builder& b) const {
        return sva_history_ != nullptr && sva_history_->body == &b;
    }

    void check_assertion_handle_read(const hir::Builder& b);

    // LRM 16.5.1: a net's default sampled value is its type's, which sampled state
    // starts with, and not what the net reads at time 0. A variable's is what it holds then.
    bool defaults_to_type(ir::Signal live) const { return module_.signal(live).is_net; }

    static bool is_plain_variable(const Expression& expr);

    // Whether an automatic variable or a const cast that the monitor being emitted
    // reads is read at its current value.
    bool reads_current_value();

    ir::Index eval_atom(const sva::Atom& atom, bool sampled, hir::Builder& b);

    ir::Index eval_case_match(const sva::Atom& atom, hir::Builder& b, ir::SourceLoc l);

    ir::Index eval_root(const sva::Result& lowered, uint32_t node, bool sampled, hir::Builder& b, ir::SourceLoc l);

    ExpectPorts emit_monitor(const sva::Result&          lowered,
                             const ir::AssertionMonitor& mon,
                             uint32_t                    id,
                             const AssertionActions&     act,
                             const MonitorControl*       ctl,
                             // The scope declaring the default disable condition
                             // that disables `mon`, or null when none does.
                             const slang::ast::Scope* disable_scope);

    void emit_counted_step(const ir::AssertionMonitor& mon,
                           const MonitorState&         st,
                           // For expect_wake, which names the monitor whose waiters it
                           // drains. Unused by every other directive.
                           uint32_t                      id,
                           const AssertionActions&       act,
                           bool                          verdicts,
                           std::optional<ir::FunctionId> pass_body,
                           std::optional<ir::FunctionId> fail_body,
                           std::span<const ir::Index>    roots,
                           std::span<const ir::Index>    abort_cond,
                           ir::Index                     sat_o,
                           ir::Index                     active,
                           ir::Index                     edge,
                           SvaHistory&                   hist,
                           hir::Builder&                 b,
                           ir::SourceLoc                 l);

    void emit_counted_finish(const ir::AssertionMonitor& mon,
                             const MonitorState&         st,
                             const AssertionActions&     act,
                             hir::Builder&               b,
                             ir::SourceLoc               l);

    void emit_action_pends(const std::vector<ir::Index>& verdict,
                           ir::FunctionId                body,
                           ir::Index                     active,
                           bool                          unlikely,
                           const ir::Signal*             filter,
                           hir::Builder&                 b,
                           ir::SourceLoc                 l);

    ir::Index bare_seed_gate(const ir::AssertionMonitor& mon, const MonitorState& st, hir::Builder& b, ir::SourceLoc l);

    void emit_expect_step(const MonitorState& st,
                          uint32_t            id,
                          ir::Index           seeding,
                          ir::Index           active,
                          ir::Index           verdict,
                          ir::Index           wake,
                          hir::Builder&       b,
                          ir::SourceLoc       l);

    ir::Index any_verdict(const std::vector<ir::Index>& pass,
                          const std::vector<ir::Index>& fail,
                          hir::Builder&                 b,
                          ir::SourceLoc                 l);

    void emit_monitor_finish(const ir::AssertionMonitor& mon, const MonitorState& st, const AssertionActions& act);

    void emit_cover_attempt(const MonitorState& st, ir::Index active, ir::Index edge, hir::Builder& b, ir::SourceLoc l);

    void lower_immediate_assertion(const ImmediateAssertionStatement& a, hir::Builder& b);

    // -- Cover statistics (docs/design/functional-coverage.md, "Cover statements") --
    //
    // A `cover` site keeps its counts in hidden signals of its instance and files them at
    // the end of the run as an ir::Severity::Cover record (a Final process), which is
    // what the `--coverage` report lists. `fmt` names the site to the runtime: the
    // record's operation, its kind, an ordinal per instance, and its source location.
    ir::Signal  new_cover_counter(ir::SourceLoc l);
    void        bump_cover_counter(ir::Signal counter, hir::Builder& b, ir::SourceLoc l);
    std::string cover_site_fmt(char op, std::string_view kind, const std::string& banner, uint32_t ordinal) const;
    void        emit_cover_record(const std::string&          banner,
                                  const std::string&          fmt,
                                  std::span<const ir::Signal> counters,
                                  ir::SourceLoc               l,
                                  uint32_t                    defer,
                                  hir::Builder&               b);
    void        add_cover_report(const std::string&         banner,
                                 const std::string&         fmt,
                                 std::span<const ir::Signal> counters,
                                 ir::SourceSpan             span);

    void lower_conditional(const ConditionalStatement& c, hir::Builder& b);

    // One arm of a collected if / else-if chain: the arm's cond_predicate and the
    // statement it guards. The predicate is a span because `&&&` makes a
    // cond_predicate a list of AND-ed conditions, each either a plain boolean
    // expression or an `expr matches pattern` (LRM 12.4 / 12.6.2).
    struct IfArm {
        std::span<const ConditionalStatement::Condition> conds;
        const Statement*                                 body;
    };

    void lower_unique_if(const ConditionalStatement& c, hir::Builder& b);

    void dispatch_if_arms(const std::vector<IfArm>&     arms,
                          size_t                        k,
                          const std::vector<ir::Index>& preds,
                          const Statement*              final_else,
                          bool                          no_match_report,
                          const std::string&            banner,
                          ir::SourceLoc                 rloc,
                          hir::Builder&                 b);

    void lower_if_chain(const ConditionalStatement& c,
                        bool                        report_no_match,
                        const std::string&          banner,
                        ir::SourceLoc               rloc,
                        hir::Builder&               b);

    ir::Index true_const(hir::Builder& b, ir::SourceLoc l);

    void lower_var_decl(const VariableSymbol& vs, hir::Builder& b, bool force_frame = false);

    void emit_default_init(ir::Place lv, ir::Ref ty, hir::Builder& b, ir::SourceLoc l);

    void lower_var_initializer(const VariableSymbol& vs);

    const Expression* declaration_initializer(const VariableSymbol& vs);

    void finalize_preinit(uint32_t scope);

    void finalize_sva_history();

    ir::Signal sva_shadow_of(ir::Signal live);

    ir::Signal sampled_shadow_of(ir::Signal live, std::string_view what);

    void finalize_preponed();

    // -- Clocking blocks (LRM 14) --
    //
    // A clocking block is a process, not just a declaration: LRM 14.7 makes it
    // "both a declaration and an instance of that declaration ... one copy is
    // created for each instance of the block containing the declaration (like an
    // always procedure)".
    //
    // That process does two things at every clocking event, in this order: update
    // the sampled value of each input clockvar, then trigger the event named by the
    // block (LRM 14.13, 14.10). Both belong to the Observed region (LRM 4.4.2.5),
    // and putting them there is what makes the rest fall out with no new scheduler
    // machinery:
    //
    //  * An Observed body's stores are ordinary design writes, and the time-slot
    //    loop re-settles the active set after the Observed run (Backend's
    //    emit_active_run), so a process waiting on the block or on one of its
    //    clockvars runs in the first Active region after the Observed region --
    //    exactly what LRM 14.10 specifies for a clocking block event. `@(cb)`,
    //    `@(cb.sig)` and `@(posedge cb.sig)` are therefore ordinary waits on
    //    ordinary signals.
    //  * 14.13's ordering ("update its sampled values before triggering the
    //    clocking block event") is source order inside one body.
    //  * An input skew of `#1step` is "the signal's last value immediately before
    //    the corresponding clock edge" (14.4), which LRM 4.4.2.1 equates to a
    //    Preponed sample of this time step -- the shadow the assertion sampler
    //    already maintains. An explicit `#0` skew is sampled in Observed, which is
    //    where 14.4 puts it.
    //  * Re-entering Observed within one time slot must not resample a `#0` input
    //    (14.13). It cannot: the clock latch is advanced on the first pass, so the
    //    second sees no edge.
    //
    // A clockvar is its own storage, NOT an alias of the signal it samples -- the
    // opposite of a modport port, which canonical_value_symbol collapses onto the
    // underlying signal. Reading a clockvar yields the value sampled at the most
    // recent clocking event, which differs from the live signal for most of every
    // cycle. The storage is registered under the ClockVarSymbol in sigmap_, so
    // every read of `cb.sig` resolves through the ordinary signal_of path and
    // expression lowering needs no clocking-specific code at all.
    struct ClockVarState {
        const ClockVarSymbol* sym = nullptr;
        // The sampled value `cb.sig` reads, for an `input` or `inout` clockvar.
        // Zero for an `output`, which LRM 14.3 makes it illegal to read.
        ir::Signal sampled{ 0 };
        // Set for an explicit `#0` input skew, which samples the live signal in the
        // Observed region; cleared for `#1step` (the LRM 14.4 default), which
        // samples the Preponed shadow of the step before.
        bool zero_skew = false;
        // A synchronous drive (LRM 14.16) of an `output` or `inout` clockvar
        // executes without blocking and defers its drive to the clocking event, so
        // the drive statement writes the value it evaluated into `drive_val` and
        // raises `drive_pend`; the block's Re-NBA body consumes both. Zero for an
        // `input`.
        ir::Signal drive_val{ 0 };
        ir::Signal drive_pend{ 0 };
        // Whether this clockvar can be driven at all.
        bool drives = false;
    };

    struct ClockingBlockState {
        // The clocking block event of LRM 14.10, as a hidden one-bit signal the
        // Observed body toggles. A toggle rather than a named event because every
        // waiter is level-sensitive (`@(cb)` carries no edge -- slang rejects one
        // with ClockingBlockEventEdge), and one toggle per clocking event wakes
        // exactly the processes an event trigger would, through the wait queues
        // that already exist.
        ir::Signal event{ 0 };
        // One-slot history of the clocking signal, so the Observed body can detect
        // its own edge: it is resumed once per settled instant, never woken.
        ir::Signal clkprev{ 0 };
        // Set by the Observed body when the clocking event fired in this time slot
        // and cleared by the Re-NBA body, which is what makes a drive land in the
        // Re-NBA region OF THAT slot (LRM 14.16) rather than in every slot. Sticky
        // across a second Observed pass of the same slot, which sees no edge. Zero
        // when the block has no drivable clockvar.
        ir::Signal fired{ 0 };
        // Clockvars in declaration order.
        std::vector<ClockVarState> vars;
        // Whether any clockvar is drivable, i.e. whether the block needs `fired`
        // and a Re-NBA process at all.
        bool has_drives = false;
    };

    const SignalEventControl& clocking_event(const ClockingBlockSymbol& cb);

    static bool is_program_signal(const ValueSymbol& raw);

    static const ValueSymbol* program_clock_signal(const Expression& e);

    bool zero_input_skew(const ClockingBlockSymbol& cb, const ClockVarSymbol& cv);

    void check_output_skew(const ClockingBlockSymbol& cb, const ClockVarSymbol& cv);

    // Whether a clocking skew's delay (LRM 14.3) is an explicit `#0`. Refuses, as illegal,
    // a delay that is neither a time literal nor a constant that evaluates to a
    // non-negative integer.
    bool skew_delay_is_zero(const Expression& delay);

    void collect_clocking_block(const ClockingBlockSymbol& cb);

    void lower_clocking_block(const ClockingBlockSymbol& cb);

    void lower_clocking_drives(const ClockingBlockSymbol& cb);

    const ClockingBlockState& default_clocking_state();

    void lower_cycle_delay(const CycleDelayControl& cd, hir::Builder& b, ir::SourceLoc l);

    const ClockingBlockSymbol& global_clocking();

    const ClockingBlockSymbol* global_clock_call(const Expression& e);

    const TimingControl& clocking_event_of(const TimingControl& tc);

    void lower_clocking_drive(const ClockVarSymbol& cv, const AssignmentExpression& a, hir::Builder& b);

    const ClockingBlockState& clocking_state(const ClockingBlockSymbol& cb);

    void lower_for(const ForLoopStatement& f, hir::Builder& b);

    void lower_while(const WhileLoopStatement& w, hir::Builder& b);

    void lower_do_while(const DoWhileLoopStatement& d, hir::Builder& b);

    void lower_wait_stmt(const WaitStatement& w, hir::Builder& b);

    void lower_forever(const Statement& body, hir::Builder& b);

    void lower_repeat(const RepeatLoopStatement& r, hir::Builder& b);

    // What a `foreach` iterates, of a statement or of a constraint, and what it does in
    // each iteration.
    struct Foreach {
        const Expression&                              array;
        std::span<const ForeachLoopStatement::LoopDim> dims;
        slang::SourceRange                             range;
        ir::SourceLoc                                  loc;
        bool                                           may_break = false; // the body has a `break`
        std::function<void(hir::Builder&)>             body;
        // The number of elements of a runtime-sized first dimension, if not the container's size.
        std::optional<ir::Index> length{};
    };

    void lower_foreach(const ForeachLoopStatement& f, hir::Builder& b);

    void lower_foreach(const Foreach& f, hir::Builder& b);

    ir::Ref foreach_dim_ref(const Foreach& f, size_t dim);

    ir::Place foreach_base_lv(const Foreach& f, size_t dim, hir::Builder& b, ir::SourceLoc l);

    void lower_foreach_dim(const Foreach& f, size_t dim, hir::Builder& b);

    void lower_foreach_body(const Foreach& f, size_t dim, hir::Builder& b, ir::SourceLoc l);

    void lower_foreach_runtime_dim(const Foreach& f,
                                   size_t         dim,
                                   ir::Ref        ty,
                                   ir::Place      iter_lv,
                                   ir::Index      len,
                                   hir::Builder&  b,
                                   ir::SourceLoc  l);

    void lower_foreach_assoc_dim(const Foreach& f,
                                 size_t         dim,
                                 ir::Ref        ty,
                                 ir::Place      iter_lv,
                                 hir::Builder&  b,
                                 ir::SourceLoc  l);

    TempCell make_temp_cell(ir::Ref type, std::string_view role, bool force_agg = false);

    // What the park of a wait takes from the test before it (plan_park_reads).
    struct ParkRead {
        // The expression of the test whose value is taken.
        const Expression* at = nullptr;
        // Set when `at` is a handle of class `cls`: the park takes the change notifier in
        // field `field` of the object, and otherwise the value itself.
        ir::Ref  cls   = ir::Ref::Invalid;
        uint32_t field = 0;
        TempCell cell;
        // The test's lowering reached `at`, so the cell is written.
        bool taken = false;
    };
    struct ParkReads {
        std::vector<ParkRead> reads;
        // The body the test is being lowered into.
        const hir::Builder* body = nullptr;
    };
    // Set while a wait's test is lowered.
    ParkReads* park_reads_ = nullptr;

    ParkReads plan_park_reads(const ExprWaitDeps& deps);
    const Expression& waited_handle(const Expression& e) const;
    void      clear_park_reads(const ParkReads& park, hir::Builder& b, ir::SourceLoc l);
    void      record_park_read(const Expression& e, ir::Index value, hir::Builder& b);
    // The value taken from `at`, or nullopt when the park has to evaluate it. `field` tells
    // apart the notifiers taken from one handle: the reads of an inline block share it.
    std::optional<ir::Index> parked_read(const ParkReads&        park,
                                         const Expression*       at,
                                         hir::Builder&           b,
                                         ir::SourceLoc           l,
                                         std::optional<uint32_t> field = std::nullopt);

    // The user loops around the statement being lowered, within this body.
    struct LoopState {
        uint32_t depth = 0;
        // Set by a `break` out of a `foreach` over several dimensions, which leaves
        // the loops of the outer ones too (LRM 12.8). None for every other innermost
        // loop.
        std::optional<TempCell> exit_flag;

        LoopState enter() const {
            return { depth + 1, std::nullopt };
        }
    };

    ir::Signal declare_temp(ir::Ref type, std::string_view role);

    uint32_t next_temp_id();

    void lower_for_step(const Expression& e, hir::Builder& b);

    // The width/four-state/signedness a case's selector and labels are
    // compared at, plus the interned type built from them. Threading width/
    // four alongside `ty` lets every downstream user (case_dedup,
    // find_switch_run) share one computation instead of each re-deriving it
    // from `c.items` independently -- required once a sub-range of items
    // (a switch run) must key against the SAME width as the whole statement's
    // `sel`, not a possibly-narrower local recompute.
    struct CaseCompareType {
        ir::Ref  ty;
        uint32_t width;
        bool     four;
        bool     is_signed;
    };

    uint32_t case_pragma_bits(const CaseStatement& c) const;

    void check_case_pragmas(const CaseStatement& c);

    CaseCompareType common_case_type(const CaseStatement& c);

    static bool is_unbounded_bound(const Expression& e);

    // A range bound of `inside` / `case ... inside` as comparison operands in the
    // common type `ty` (LRM 11.4.13): a plain bound converted, `$` the lowest or
    // highest value of `ty`, and a tolerance range `[a +/- b]` / `[a +%- b]`
    // expanded to its low and high bounds, swapped if need be. `a` is the low bound or A as
    // bound for this comparison: vr.left(), or in a constraint the operand of the comparison
    // that the value and A make (SetMember::equality).
    struct InsideBounds {
        ir::Index lo;
        ir::Index hi;
    };

    ir::Index inside_integral_tol(const ValueRangeExpression& vr, ir::Index a_int, hir::Builder& b);

    // Whether the relative tolerance A*B/100 of integral operands of these types is an integer
    // division: the product is then exact also as a real.
    static bool divides_in_integers(const slang::ast::Type& a, const slang::ast::Type& b);

    InsideBounds tolerance_bounds(const ValueRangeExpression& vr, ir::Index a_int, hir::Builder& b);

    InsideBounds inside_range_bounds(
      const ValueRangeExpression& vr, const Expression& a, ir::Ref ty, bool is_signed, hir::Builder& b);

    // The same range over a real selector: `sel >= lo && sel <= hi` at `real`.
    ir::Index inside_real_range_pred(const ValueRangeExpression& vr, ir::Index sel, ir::Ref rty, hir::Builder& b);

    ir::Index type_extreme(ir::Ref ty, bool is_signed, bool high, hir::Builder& b, ir::SourceLoc l);

    ir::Index inside_assoc_pred(const Expression& m,
                                ir::Index         sel,
                                ir::Ref           ty,
                                bool              real,
                                hir::Builder&     b,
                                ir::SourceLoc     l);

    CaseCompareType common_inside_type(const CaseStatement& c);

    ir::Index lower_inside_label_pred(const Expression& label,
                                      ir::Index         sel,
                                      ir::Ref           ty,
                                      bool              is_signed,
                                      hir::Builder&     b);

    ir::Index match_any(std::span<const slang::ast::Expression* const>                labels,
                        slang::function_ref<ir::Index(const slang::ast::Expression&)> label_pred,
                        bool                                                          stop_at_match,
                        hir::Builder&                                                 b);

    ir::Index lower_inside_item_pred(const CaseStatement::ItemGroup& item,
                                     ir::Index                       sel,
                                     ir::Ref                         ty,
                                     bool                            is_signed,
                                     bool                            stop_at_match,
                                     hir::Builder&                   b);

    void lower_case_inside_item(const CaseStatement&                  c,
                                size_t                                k,
                                ir::Index                             sel,
                                ir::Ref                               ty,
                                bool                                  is_signed,
                                uint32_t                              width,
                                uint32_t                              key_width,
                                const std::vector<std::vector<char>>& keep,
                                const slang::ast::ASTContext&         astCtx,
                                bool                                  report_viol,
                                hir::Builder&                         b);

    void lower_case_inside_unique(const CaseStatement&          c,
                                  ir::Index                     sel,
                                  ir::Ref                       ty,
                                  bool                          is_signed,
                                  uint32_t                      width,
                                  uint32_t                      key_width,
                                  const slang::ast::ASTContext& astCtx,
                                  bool                          no_match_report,
                                  hir::Builder&                 b);

    void lower_case_inside(const CaseStatement& c, hir::Builder& b);

    static bool has_real_case_operand(const CaseStatement& c);

    ir::Index real_case_label_pred(const Expression& label, ir::Index sel, ir::Ref rty, hir::Builder& b);

    ir::Index real_case_item_pred(const CaseStatement::ItemGroup& item,
                                  ir::Index                       sel,
                                  ir::Ref                         rty,
                                  bool                            stop_at_match,
                                  hir::Builder&                   b);

    ir::Index string_case_label_pred(const Expression& label, ir::Index sel, hir::Builder& b);

    ir::Index string_case_item_pred(const CaseStatement::ItemGroup& item,
                                    ir::Index                       sel,
                                    bool                            stop_at_match,
                                    hir::Builder&                   b);

    void lower_case_string_item(const CaseStatement& c, size_t k, ir::Index sel, bool report_viol, hir::Builder& b);

    void lower_case_string(const CaseStatement& c, hir::Builder& b);

    void lower_case_real_item(const CaseStatement& c,
                              size_t               k,
                              ir::Index            sel,
                              ir::Ref              rty,
                              bool                 report_viol,
                              hir::Builder&        b);

    void lower_case_real(const CaseStatement& c, hir::Builder& b);

    std::vector<std::vector<char>> case_dedup(const CaseStatement&          c,
                                              uint32_t                      width,
                                              const slang::ast::ASTContext& astCtx);

    // One arm of a switch-lowered case: the constant clean key values selecting
    // it (already normalized to the common compare width) and the body to run.
    struct SwitchArmPlan {
        std::vector<uint64_t>        keys;
        const slang::ast::Statement* body;
    };

    // A maximal run of consecutive switch-eligible items starting at some
    // index k: `len` items are consumed (the caller continues at k + len),
    // and `arms` (which may be empty -- see find_switch_run) are the surviving
    // switch keys/bodies.
    struct SwitchRun {
        size_t                     len;
        std::vector<SwitchArmPlan> arms;
    };

    std::optional<SwitchRun> find_switch_run(const CaseStatement&                  c,
                                             size_t                                k,
                                             uint32_t                              width,
                                             uint32_t                              key_width,
                                             const std::vector<std::vector<char>>* keep,
                                             const slang::ast::ASTContext&         astCtx);

    std::vector<hir::Builder::SwitchArmBuild> lower_switch_arm_bodies(const std::vector<SwitchArmPlan>& plan,
                                                                      hir::Builder&                     b);

    // A one-hot reverse-case plan: the base packed value and, per arm, the IR
    // bit position it selects and the body to run. `descending` picks Clz
    // (highest-bit priority) over Ctz (lowest-bit).
    struct OneHotPlan {
        const Expression*                                  base;
        std::vector<std::pair<uint64_t, const Statement*>> arms; // (IR bit, body)
        bool                                               descending;
        uint32_t                                           base_width;
    };

    std::optional<OneHotPlan> build_onehot_plan(const CaseStatement& c);

    void emit_onehot(const CaseStatement& c, const OneHotPlan& plan, hir::Builder& b);

    void lower_case(const CaseStatement& c, hir::Builder& b);

    void lower_case_unique(const CaseStatement&          c,
                           ir::Index                     sel,
                           hir::Inst::Tag                cmp,
                           ir::Ref                       ty,
                           bool                          is_signed,
                           uint32_t                      width,
                           uint32_t                      key_width,
                           const slang::ast::ASTContext& astCtx,
                           bool                          no_match_report,
                           hir::Builder&                 b);

    void emit_overlap_check(const std::vector<ir::Index>& preds,
                            const std::string&            banner,
                            ir::SourceLoc                 rloc,
                            hir::Builder&                 b);

    void dispatch_preds(const CaseStatement&          c,
                        size_t                        k,
                        ir::Index                     sel,
                        uint32_t                      width,
                        uint32_t                      key_width,
                        const slang::ast::ASTContext& astCtx,
                        const std::vector<ir::Index>& preds,
                        bool                          no_match_report,
                        hir::Builder&                 b,
                        bool                          allow_switch = true);

    void lower_case_item(const CaseStatement&                  c,
                         size_t                                k,
                         ir::Index                             sel,
                         hir::Inst::Tag                        cmp,
                         ir::Ref                               ty,
                         bool                                  is_signed,
                         uint32_t                              width,
                         uint32_t                              key_width,
                         const std::vector<std::vector<char>>& keep,
                         const slang::ast::ASTContext&         astCtx,
                         bool                                  report_viol,
                         hir::Builder&                         b);

    void lower_randcase(const slang::ast::RandCaseStatement& rc, hir::Builder& b);

    // One weighted-choice draw: a value below the weight sum and the type it
    // carries, which is the type a cumulative weight is converted to for the compare.
    struct WeightDraw {
        ir::Index value;
        ir::Ref   type;
    };

    WeightDraw emit_weight_draw(ir::Index sum, uint32_t width, hir::Builder& b, ir::SourceLoc l);

    void lower_randcase_arm(const slang::ast::RandCaseStatement& rc,
                            size_t                               k,
                            ir::Index                            acc,
                            const WeightDraw&                    draw,
                            const std::vector<ir::Index>&        weights,
                            hir::Builder&                        b);

    // -- randsequence (LRM 18.17) --
    //
    // Each production becomes its own ir::Function; the grammar is NOT inlined,
    // because LRM 18.17.7's own GenQueue example is left-recursive and a recursive
    // production is the clause's stated way to loop. Every production of one
    // randsequence shares one signature, so any may call any other
    // (docs/design/randsequence.md):
    //
    //   randseq.<name>( <this>, output bit $abort, <output T $result>,
    //                   <declared formals>, <captures...> )
    //
    // `$abort` carries `break` (18.17.6) up the call chain: the production that
    // raises it returns at once, and every caller tests it after every production
    // call and returns in turn, so the whole block unwinds to the statement after
    // `endsequence`. `$result` carries a non-void production's `return expr`
    // (18.17.7) into the rule variable of the rule that generated it. Both are
    // `output` formals, so the backend's own copy-out epilogue delivers them and a
    // production that consumes time (a task) needs nothing extra. `return` itself
    // is just the production function's RetVoid, which is exactly 18.17.6's
    // "aborts the generation of the current production". `<captures>` are the
    // enclosing subroutine frame's symbols the block reads, passed by reference; a
    // process body has no frame and the list is empty, since a module signal
    // resolves directly from any body.
    using RsProd     = RandSeqProductionSymbol;
    using RsProdBase = RandSeqProductionSymbol::ProdBase;
    using RsProdItem = RandSeqProductionSymbol::ProdItem;
    using RsProdKind = RandSeqProductionSymbol::ProdKind;

    // Declared in full further down, next to the function lowering and the call
    // marshalling that fill them; named here because the randsequence helpers below
    // take them by reference.
    struct FnCtx;
    struct CopyOutArg;
    struct OpenBlock;

    struct RandSeqCtx {
        // Production -> the ir::Function it lowered to.
        ankerl::unordered_dense::map<const RsProd*, ir::FunctionId> ids;
        // Enclosing-frame symbols every production takes as a trailing formal, in
        // first-reference order -- that order IS the formal order. An ordinary frame
        // symbol goes by reference; one already living in a GC box (a detaching
        // fork captured it too) goes as its box HANDLE by value, exactly as a fork
        // child takes it.
        struct Capture {
            const ValueSymbol* sym;
            bool               boxed;
        };
        std::vector<Capture> captures;
        // The enclosing method's `this` automatic, spliced as formal 0 when the
        // block reads a class member.
        const ValueSymbol* this_var   = nullptr;
        ir::Ref            this_class = ir::Ref::Invalid;
        // Productions are coroutines exactly when the randsequence sits in one.
        bool is_task = false;
        // What the fork children inside the block's code reference (BoxCandidateScan):
        // every production body takes it as its FnCtx::fork_refs.
        ankerl::unordered_dense::set<const ValueSymbol*> fork_refs;
        // A production named as a `rand join` operand (LRM 18.17.5) additionally
        // gets two entry points, because interleaving has to advance a sequence one
        // depth-1 unit at a time and a plain call runs it to completion: `plan`
        // performs its rule draw and reports the chosen rule and that rule's unit
        // count, `step` generates one numbered unit of one numbered rule.
        struct Steps {
            ir::FunctionId plan;
            ir::FunctionId step;
        };
        ankerl::unordered_dense::map<const RsProd*, Steps> steps;
    };

    // Per-rule bookkeeping for LRM 18.17.7's implicit result variables.
    struct RandSeqRuleVars {
        // slang's synthesized variable for each non-void production the rule names.
        ankerl::unordered_dense::map<std::string_view, const VariableSymbol*> byname;
        // 1-based index of each syntactic production reference among the references
        // to the same production within this rule.
        ankerl::unordered_dense::map<const RsProdItem*, uint32_t> occ;
        // How many times each production is named -- one means the variable is a
        // scalar, more means it is a `[1:N]` array.
        ankerl::unordered_dense::map<const RsProd*, uint32_t> total;
    };

    void lower_randsequence(const RandSequenceStatement& rs, hir::Builder& b);

    void declare_capture_formals(const RandSeqCtx&        rs,
                                 FnCtx&                   ctx,
                                 std::vector<ir::Ref>&    param_types,
                                 std::vector<ir::ArgDir>& arg_dirs);

    void declare_rand_join_formals(const RsProd&            p,
                                   const RandSeqCtx&        rs,
                                   FnCtx&                   ctx,
                                   std::vector<ir::Ref>&    param_types,
                                   std::vector<ir::ArgDir>& arg_dirs);

    void push_capture_args(const RandSeqCtx& rs, std::vector<ir::Operand>& args, hir::Builder& b, ir::SourceLoc l);

    const RandSeqCtx& randseq_block(const RandSequenceStatement& rs);

    void check_rand_join_operand(const RsProd& p);

    static uint32_t rand_join_units(const RsProd::Rule& rule);

    void build_production(const RsProd& p, const RandSeqCtx& rs, ir::FunctionId id);

    void build_production_plan(const RsProd& p, const RandSeqCtx& rs, ir::FunctionId id);

    void build_production_step(const RsProd& p, const RandSeqCtx& rs, ir::FunctionId id);

    void gen_step_rules(const RandSeqCtx&             rs,
                        std::span<const RsProd::Rule> rules,
                        size_t                        r,
                        ir::Index                     rule_val,
                        ir::Place                     pos_lv,
                        ir::Ref                       i32,
                        hir::Builder&                 b);

    void gen_step_units(const RandSeqCtx&   rs,
                        const RsProd::Rule& rule,
                        uint32_t            u,
                        ir::Place           pos_lv,
                        ir::Ref             i32,
                        hir::Builder&       b);

    void gen_production(const RsProd& p, const RandSeqCtx& rs, hir::Builder& b);

    // LRM 18.17.1's weighted choice among a production's alternative rules, with
    // `emit(k, b)` producing whatever the k-th rule means to the caller: generating
    // it (gen_production) or just recording its index (build_production_plan, which
    // must draw at the same point so an interleaved production's stream matches a
    // plain one's).
    //
    // `randsequence` weights are exactly proportional, so their sum does not wrap
    // (docs/lrm/26.md). Until #685 is fixed, the sum is formed as for randcase (18.16):
    // unsigned summands at the widest weight's self-determined precision.
    //
    // Same weight domain, draw (emit_weight_draw) and zero-total rule as randcase: one draw
    // over the total, and no draw at all when the total is zero -- there is then no rule to
    // pick, and drawing would shift the stream.
    template<typename F>
    void gen_weighted_rules(const RsProd& p, std::span<const RsProd::Rule> rules, hir::Builder& b, F&& emit) {
        const ir::SourceLoc l = to_source_loc(p.location);

        // An omitted weight is the integer literal 1 (LRM 18.17.1), whose
        // self-determined precision is an integer's -- 32 bits. It has to fold into
        // the common width like any other summand: at the literal 1-bit minimum,
        // two default weights would sum to 0 and the production would generate
        // nothing.
        uint32_t width = 1;
        for (const RsProd::Rule& r : rules) {
            width = std::max(width, r.weightExpr != nullptr ? r.weightExpr->type->getBitWidth() : 32u);
        }
        const ir::Ref          wty = make_int_type(width, false);
        std::vector<ir::Index> weights;
        weights.reserve(rules.size());
        for (const RsProd::Rule& r : rules) {
            // "If no weight is specified, a production shall use a weight of 1"
            // (18.17.1). A written weight is evaluated on every activation, in rule
            // order, which is what lets it track design state.
            weights.push_back(r.weightExpr != nullptr
                                ? b.convert(lower_expr(*r.weightExpr, b), wty, false, loc(*r.weightExpr))
                                : b.constant(module_.pool.put_int(wty, 1), l));
        }
        ir::Index sum = weights[0];
        for (size_t k = 1; k < weights.size(); k++) {
            sum = b.binary(hir::Inst::Tag::Add, sum, weights[k], l);
        }

        const ir::Index zero = b.constant(module_.pool.put_int(wty, 0), l);
        b.open_region();
        const WeightDraw draw = emit_weight_draw(sum, width, b, l);
        gen_rule_arm(rules, 0, zero, draw, weights, b, emit);
        const ir::ExtraSlice pick_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice none_region = b.close_region();
        b.cond(b.binary(hir::Inst::Tag::Ne, sum, zero, l), pick_region, none_region, l);
    }

    // One arm of the rule-selection ladder, shaped exactly like randcase's.
    template<typename F>
    void gen_rule_arm(std::span<const RsProd::Rule> rules,
                      size_t                        k,
                      ir::Index                     acc,
                      const WeightDraw&             draw,
                      const std::vector<ir::Index>& weights,
                      hir::Builder&                 b,
                      F&                            emit) {
        if (k == weights.size()) {
            return;
        }
        const ir::SourceLoc l    = to_source_loc(rules[k].ruleBlock->location);
        const ir::Index     next = b.binary(hir::Inst::Tag::Add, acc, weights[k], l);
        const ir::Index     pred = b.binary(hir::Inst::Tag::ULt, draw.value, b.convert(next, draw.type, false, l), l);

        b.open_region();
        emit(k, b);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        gen_rule_arm(rules, k + 1, next, draw, weights, b, emit);
        const ir::ExtraSlice else_region = b.close_region();

        b.cond(pred, then_region, else_region, l);
    }

    void gen_rule(const RsProd::Rule& rule, const RandSeqCtx& rs, hir::Builder& b);

    RandSeqRuleVars rule_vars(const RsProd::Rule& rule, bool declare, hir::Builder& b);

    void gen_rand_join(const RsProd::Rule& rule, const RandSeqCtx& rs, const RandSeqRuleVars& vars, hir::Builder& b);

    // A boxed `output` / `inout` formal of a `rand join` operand: the driver's cell of
    // `type` the copy-out reads, and the cell holding the box of class `cls` the
    // units write.
    struct RandJoinBox {
        ir::Place cell;
        ir::Place handle;
        ir::Ref   cls;
        ir::Ref   type;
    };

    ir::Place bind_rand_join_formal(const FormalArgumentSymbol& fa,
                                    const Expression&           actual_expr,
                                    bool                        boxed,
                                    std::vector<CopyOutArg>&    outs,
                                    std::vector<RandJoinBox>&   unbox,
                                    hir::Builder&               b,
                                    ir::SourceLoc               l);

    static void rand_join_rule_vars(const RsProd& p, std::vector<const VariableSymbol*>& out);

    // The `rand join` length-bias expression, quantized to kRandJoinScale-ths and
    // clamped: LRM 18.17.5 constrains it to [0.0, 1.0] and defaults it to 0.5.
    static constexpr int64_t kRandJoinScale = 1024;

    ir::Index rand_join_bias(const RsProd::Rule& rule, ir::Ref i32, hir::Builder& b, ir::SourceLoc l);

    // One arm of the interleaving pick: advance operand k by a single unit.
    template<typename OpVec>
    void gen_rand_join_arm(const OpVec&                  ops,
                           size_t                        k,
                           ir::Index                     acc,
                           ir::Index                     draw,
                           const std::vector<ir::Index>& weights,
                           ir::Ref                       u32,
                           const RandSeqCtx&             rs,
                           const RandSeqRuleVars&        vars,
                           hir::Builder&                 b,
                           ir::SourceLoc                 l) {
        if (k == ops.size()) {
            return;
        }
        const ir::Index next = b.binary(hir::Inst::Tag::Add, acc, weights[k], l);
        const ir::Index pred = b.binary(hir::Inst::Tag::ULt, draw, next, l);

        b.open_region();
        gen_rand_join_step(ops[k], rs, vars, b, l);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        gen_rand_join_arm(ops, k + 1, next, draw, weights, u32, rs, vars, b, l);
        const ir::ExtraSlice else_region = b.close_region();

        b.cond(pred, then_region, else_region, l);
    }

    template<typename Op>
    void gen_rand_join_step(const Op&              op,
                            const RandSeqCtx&      rs,
                            const RandSeqRuleVars& vars,
                            hir::Builder&          b,
                            ir::SourceLoc          l) {
        const ir::Ref i32    = make_int_type(32, false);
        const auto    kconst = [&](int64_t v) { return b.constant(module_.pool.put_int(i32, v), l); };

        const RandSeqCtx::Steps& st = rs.steps.at(op.prod);
        std::vector<ir::Operand> args;
        if (rs.this_var != nullptr) {
            args.push_back(this_handle(b, l));
        }
        args.push_back(abort_lvalue(b, l));
        if (op.result) {
            args.push_back(op.result->lv(b, l));
        }
        args.push_back(b.load(op.rule_idx.lv(b, l), l));
        args.push_back(b.load(op.pos.lv(b, l), l));
        args.push_back(op.stop.lv(b, l));
        args.insert(args.end(), op.formals.begin(), op.formals.end());
        args.insert(args.end(), op.rulevars.begin(), op.rulevars.end());
        push_capture_args(rs, args, b, l);
        if (rs.is_task) {
            b.task_call(st.step, args, l);
        } else {
            b.call(st.step, args, l);
        }

        // Advance this sequence: one unit consumed, unless the production aborted
        // (LRM 18.17.6's `return`), in which case its remaining units are dropped
        // and the other sequences carry on.
        const ir::Place pos_lv = op.pos.lv(b, l);
        const ir::Index cur    = b.load(op.pos.lv(b, l), l);
        const ir::Index one    = kconst(1);
        const ir::Index next   = b.binary(hir::Inst::Tag::Add, cur, one, l);
        b.write(pos_lv, next, l);
        const ir::Index left     = b.load(op.nleft.lv(b, l), l);
        const ir::Index dec      = b.binary(hir::Inst::Tag::Sub, left, kconst(1), l);
        const ir::Place nleft_lv = op.nleft.lv(b, l);
        const ir::Index stopped  = b.unary(hir::Inst::Tag::RedOr, b.load(op.stop.lv(b, l), l), l);
        const ir::Index zero     = kconst(0);
        const ir::Index nleft    = b.select(stopped, zero, dec, l);
        b.write(nleft_lv, nleft, l);
        if (op.result) {
            // Only a production that actually returned a value wrote the slot, so
            // the rule variable is written exactly then; otherwise it keeps the type
            // default lower_var_decl gave it (LRM 18.17.7's "undefined value").
            b.open_region();
            const ir::Place place = result_slot(*op.item, *op.prod, vars, b, l);
            b.write(place, b.load(op.result->lv(b, l), l), l);
            const ir::ExtraSlice then_region = b.close_region();
            b.open_region();
            const ir::ExtraSlice else_region = b.close_region();
            b.cond(b.unary(hir::Inst::Tag::RedOr, b.load(op.stop.lv(b, l), l), l), then_region, else_region, l);
        }
        emit_abort_check(b, l);
    }

    static void count_rule_items(const RsProd::Rule& rule, RandSeqRuleVars& vars);

    void gen_prod(const RsProdBase& prod, const RandSeqCtx& rs, const RandSeqRuleVars& vars, hir::Builder& b);

    void gen_code_block(const RsProd::CodeBlockProd& cb, hir::Builder& b);

    void gen_case_prod(const RsProd::CaseProd& cp, const RandSeqCtx& rs, const RandSeqRuleVars& vars, hir::Builder& b);

    void gen_case_arm(const RsProd::CaseProd& cp,
                      size_t                  k,
                      ir::Index               sel,
                      ir::Ref                 ty,
                      bool                    signd,
                      const RandSeqCtx&       rs,
                      const RandSeqRuleVars&  vars,
                      hir::Builder&           b);

    void gen_prod_item(const RsProdItem& item, const RandSeqCtx& rs, const RandSeqRuleVars& vars, hir::Builder& b);

    void emit_result_copy(ir::Place place, ir::Place temp, ir::Ref ty, hir::Builder& b, ir::SourceLoc l);

    ir::Place abort_lvalue(hir::Builder& b, ir::SourceLoc l);

    void emit_abort_check(hir::Builder& b, ir::SourceLoc l);

    ir::Place result_slot(const RsProdItem&      item,
                          const RsProd&          target,
                          const RandSeqRuleVars& vars,
                          hir::Builder&          b,
                          ir::SourceLoc          l);

    // -- System tasks --

    ir::Index lower_system_call(const CallExpression& call, hir::Builder& b);

    void lower_call(const CallExpression& call, hir::Builder& b);

    void lower_dumpvars(const CallExpression& call, hir::Builder& b);

    void lower_readmem(const CallExpression& call, bool hex, bool write, hir::Builder& b);

    void lower_timeformat(const CallExpression& call, hir::Builder& b);

    void lower_printtimescale(const CallExpression& call, hir::Builder& b);
    std::optional<slang::TimeScale> argument_time_scale(const CallExpression& call, std::string& text);
    ir::Index lower_timescale_exponent(const CallExpression& call, bool precision, hir::Builder& b);

    ir::Index scaled_delay(const Expression& amount, hir::Builder& b);

    ir::Index saturating_ticks(ir::Index scaled, uint64_t tick_mul, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_string_arg(const Expression& expr, hir::Builder& b);

    ir::Index lower_address_arg(const Expression& expr, hir::Builder& b, bool write);

    // The array a $readmem / $fread loads or a $writemem writes (LRM 21.4, 21.3.4.4, 21.5),
    // as ReadMemInfo and FreadMemInfo name it: `target` the array lvalue, or the one an
    // indexed slice selects from, and `type` the array the task names. `slice_end` is the
    // last index of a slice of a queue, whose first is `slice_base`.
    struct MemTarget {
        std::optional<ir::Place> target{};
        ir::Ref                  type       = ir::Ref::Invalid;
        ir::Ref   base_type  = ir::Ref::Invalid;
        ir::Index slice_base = ir::kNoIndex;
        ir::Index slice_end  = ir::kNoIndex;
        uint32_t  slice      = ir::kMemSliceNone;
    };

    static bool is_mem_target_shape(const Expression& e);

    // `access` is what the task does with the array: a load writes it, a $writemem reads it.
    MemTarget lower_mem_target(const Expression& e, hir::Builder& b, Access access);

    void lower_queue_slice_target(const RangeSelectExpression& rs, MemTarget& t, hir::Builder& b, Access access);

    std::vector<char> scan_conversion_chars(std::string_view fmt);

    ir::Index lower_scanf(const CallExpression& call, bool is_sscanf, hir::Builder& b, ir::SourceLoc l);

    // An enum member in declaration order: its constant value and source name.
    struct EnumMember {
        slang::SVInt     value;
        std::string_view name;
    };

    std::vector<EnumMember> enum_members(const slang::ast::EnumType& et);

    // An enum's enumerators for a PrintKind::Enum node: each value as its three planes
    // (enum_name_table) plus its source name.
    struct EnumNameRow {
        std::vector<uint8_t> value;
        std::string_view     name;
    };

    std::vector<EnumNameRow> enum_name_table(const slang::ast::EnumType& et);

    ir::Index lower_enum_method(std::string_view            name,
                                const slang::ast::EnumType& et,
                                const CallExpression&       call,
                                hir::Builder&               b,
                                ir::SourceLoc               l);

    std::string format_typename(const slang::ast::Type& type);

    std::optional<uint32_t> count_control_class(const Expression& ctrl);

    ir::Index lower_bit_query(std::string_view      name,
                              const CallExpression& call,
                              hir::Builder&         b,
                              const ir::SourceLoc   l);

    // The dynamic array or queue whose number of elements `call` reads, and whether it does by the
    // size method (LRM 7.5.2, 7.10.2) and not by a query: `$size`, `$high` or `$right` of its first
    // dimension, which a dimension given at run time may be (20.7), or `$bits` of it (20.6.2).
    struct ElementCount {
        const Expression* array;
        bool              method;
    };
    // Whether the array query `call` asks about another dimension than the first, by a
    // constant (LRM 20.7).
    static bool                        queries_later_dimension(const CallExpression& call);
    static std::optional<ElementCount> element_count_of(const CallExpression& call);
    ir::Index bits_of_expr(const Expression& e, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_array_query(const CallExpression& call,
                                hir::Builder&         b,
                                const ir::SourceLoc   l);

    ir::Index bitstream_width(ir::Place lv, const slang::ast::Type& t, hir::Builder& b, ir::SourceLoc l);

    void emit_cast_fatal(const CallExpression& call, hir::Builder& b, ir::SourceLoc l);

    void emit_cast_fatal_unless(ir::Index valid, const CallExpression& call, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_cast(const CallExpression& call, hir::Builder& b, bool task_form);

    ir::Operand lower_sysfunc(const CallExpression& call, hir::Builder& b);

    // The result of a call, user or system, used as an expression (see hir::Builder::call).
    ir::Operand lower_call_result(const CallExpression& call, hir::Builder& b);

    // lower_call_result of a call that returns an aggregate or container: its place.
    ir::Place lower_call_place(const CallExpression& call, hir::Builder& b);

    // Read `place`, of type `type`, as an operand: the place itself for an aggregate or
    // container (ir::types::is_by_address), else the value a load produces.
    ir::Operand read(ir::Place place, ir::Ref type, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_string_method(std::string_view name, const CallExpression& call, hir::Builder& b);

    // A packed value whose tagged union tag names no member, or whose enum part is no member
    // of the enum, is not a value of the type ($cast, docs/LRM_NOTES.md note 76).
    bool      packed_needs_check(const slang::ast::Type& ct, bool enums);
    ir::Index packed_valid(ir::Index               v,
                           const slang::ast::Type& ct,
                           bool                    four,
                           bool                    enums,
                           hir::Builder&           b,
                           ir::SourceLoc           l);
    ir::Index enum_member_test(ir::Index                   v,
                               ir::Ref                     ty,
                               const slang::ast::EnumType& et,
                               hir::Builder&               b,
                               ir::SourceLoc               l);
    ir::Index enum_source_valid(ir::Index               sv,
                                const slang::ast::Type& st,
                                const slang::ast::Type& dt,
                                hir::Builder&           b,
                                ir::SourceLoc           l);
    ir::Index string_fits(ir::Index s, uint32_t width, hir::Builder& b, ir::SourceLoc l);

    // How the hierarchical name of the scope being lowered (LRM 21.2.1.3) is spelled.
    // Code that belongs to one instance starts the name with that instance's path and
    // reads it at run time (Inst::Tag::InstPath), so the code is the same in every
    // instance of its specialization; `text` is then what follows the path. Anywhere
    // else the whole name is static text: package and `$unit` code, which sits under
    // no instance, and a subroutine reached through a virtual interface, which serves
    // every instance.
    struct ScopeName {
        bool        in_instance = false;
        std::string text;
    };

    // A conversion of a display format that has not met its value argument yet
    // (build_format). `%m` of code in an instance brings its argument with it, the
    // instance path, so `bound` holds that operand and the call's own arguments skip it.
    struct PendingSpec {
        char      conv;
        ir::Index bound = ir::kNoIndex;
    };

    std::string instance_path() const;

    bool inside_instance() const;

    static std::string escape_sv_ident(std::string_view text);

    static std::string build_generate_path(const Scope* scope, bool escape);

    static std::string generate_path(const Scope* scope);

    // Unescaped generate-block path for signal prefixes and DPI scope names.
    static std::string plain_generate_path(const Scope* scope);

    ScopeName instance_scope() const;

    ScopeName hier_name() const;

    std::string lib_cell_name() const;

    static void append_escaped(std::string& fmt, std::string_view text);

    char check_specifier(const clotho::FormatSpec& spec);

    void append_format_literal(std::string&              fmt,
                               std::string_view          text,
                               std::vector<PendingSpec>& pending,
                               hir::Builder&             b);

    static const Scope& union_scope(const slang::ast::Type& ct);

    static std::optional<std::string_view> handle_p_name(const slang::ast::Type& ct);

    void append_print_desc(std::string& desc, const slang::ast::Type& sty);

    // A %p argument, evaluated: the operand of its format_p.
    struct PrintArg {
        ir::Operand value;
        ir::Ref     type;
        std::string desc;
    };
    PrintArg lower_print_arg(const Expression& arg, hir::Builder& b);

    void build_format(std::span<const Expression* const> format_args,
                      std::string&                       fmt,
                      std::vector<ir::FmtArg>&           args,
                      hir::Builder&                      b,
                      char                               default_conv   = 'd',
                      std::string_view                   lead_text      = {},
                      bool                               monitor        = false,
                      bool                               literal_values = false);

    static char display_radix(std::string_view name, std::string_view base);

    void emit_severity(ir::Severity                       level,
                       const std::string&                 banner,
                       std::span<const Expression* const> msg_args,
                       const CallExpression&              call,
                       hir::Builder&                      b);

    void lower_severity_task(const CallExpression& call, std::string_view name, hir::Builder& b);

    void lower_display(const CallExpression& call, bool newline, hir::Builder& b, char default_conv);

    void lower_strobe(const CallExpression& call, hir::Builder& b, char default_conv, bool fd_arg);

    void lower_monitor(const CallExpression& call, hir::Builder& b, char default_conv, bool fd_arg);

    void lower_fdisplay(const CallExpression& call, bool newline, hir::Builder& b, char default_conv);

    std::optional<std::string> const_format_text(const Expression& e);

    static std::string_view value_type_noun(const slang::ast::Type& t);

    ir::Index lower_dynamic_format(const Expression&                  fmt_expr,
                                   std::span<const Expression* const> value_args,
                                   size_t                             first_pos,
                                   std::vector<ir::FmtArg>&           args,
                                   hir::Builder&                      b,
                                   std::string_view                   who);

    void lower_sformat(const CallExpression& call, bool is_sformat, hir::Builder& b, char default_conv = 'd');

    ir::Index lower_sformatf(const CallExpression& call, hir::Builder& b);

    ir::Index scale_to_ticks(const Expression& arg, ir::Index v, hir::Builder& b);

    static bool intra_nb_target_path(const Expression& e);

    static bool intra_nb_target_supported(const Expression& e);

    ir::WriteTime lower_intra_nb_event(const AssignmentExpression& a, hir::Builder& b);

    ir::WriteTime lower_intra_nb_timing(const AssignmentExpression& a, hir::Builder& b);

    bool intra_nb_delay_is_const_zero(const Expression& delay_expr);

    ir::WriteTime lower_intra_nb_delay(const Expression& delay_expr, hir::Builder& b);

    void check_nba_target(const Expression& lhs);

    // `value_used` says that the caller reads the value of an unpacked struct or array
    // assignment.
    ir::Operand lower_assign(const AssignmentExpression& a, hir::Builder& b, bool value_used = false);

    [[nodiscard]] Fits emit_dyn_array_new_expr(ir::Place                             dst,
                                               const slang::ast::NewArrayExpression& na,
                                               ir::Ref                               aty,
                                               hir::Builder&                         b,
                                               ir::SourceLoc                         l);

    void emit_fixed_place_into_dynarr(ir::Place     dst,
                                      ir::Place     src_lv,
                                      ir::Ref       src_ty,
                                      ir::Ref       dst_ty,
                                      uint32_t      n,
                                      hir::Builder& b,
                                      ir::SourceLoc l);

    void emit_fixed_place_into_container(ir::Place     dst,
                                         ir::Ref       dst_ty,
                                         ir::Place     src_lv,
                                         ir::Ref       src_ty,
                                         hir::Builder& b,
                                         ir::SourceLoc l);

    [[nodiscard]] Fits emit_fixed_array_into_container(ir::Place         dst,
                                                       ir::Ref           dst_ty,
                                                       const Expression& src,
                                                       hir::Builder&     b,
                                                       ir::SourceLoc     l);

    ir::Place lower_dyn_array_assign(const AssignmentExpression& a, hir::Builder& b, ir::WriteTime when);

    // Assigns `rhs` to the queue, dynamic array or associative array `dst`, and returns the
    // condition under which it is written.
    [[nodiscard]] Fits emit_container_store(Dest              dest,
                                            ir::Place         dst,
                                            ir::Ref           ty,
                                            const Expression& rhs,
                                            hir::Builder&     b,
                                            ir::SourceLoc     l);

    [[nodiscard]] Fits emit_dyn_array_store(ir::Place         dst,
                                            ir::Ref           aty,
                                            const Expression& rhs_expr,
                                            hir::Builder&     b,
                                            ir::SourceLoc     l);

    [[nodiscard]] Fits emit_dyn_pattern_fill(ir::Place                                          dst,
                                             ir::Ref                                            aty,
                                             const slang::ast::AssignmentPatternExpressionBase& pat,
                                             hir::Builder&                                      b,
                                             ir::SourceLoc                                      l);

    ir::Operand lower_dyn_array_method(std::string_view      name,
                                       const CallExpression& call,
                                       hir::Builder&         b,
                                       ir::SourceLoc         l);

    void guard_ordering_sort(std::string_view name, const CallExpression& call);

    ir::Index iconst(ir::Ref ty, uint64_t v, hir::Builder& b, ir::SourceLoc l);

    // How an array-method receiver's iteration positions map to the indices the
    // LRM reports for them. Position `p` (0 .. count-1, walked in the order
    // 7.12.1 defines as leftmost-indexed element first) holds the element whose
    // declared index is `first + step * p`.
    //
    // A queue or dynamic array is 0-based ascending, so `first == 0 && step == 1`
    // and every expression built from the map collapses back to the position
    // itself -- which is why one path serves every receiver instead of two. A
    // fixed-size unpacked array carries its declared range: `int q[3:7]` puts
    // index 3 at position 0, and the DESCENDING `int q[7:3]` puts index 7 there,
    // because 7.12.1's first element is "closest to the leftmost indexed
    // element" -- the left bound, whichever side of the range it is.
    struct DeclIndexMap {
        int32_t first = 0;
        int32_t step  = 1;
        // Element count. Only meaningful (and only known at lower time) when the
        // receiver is fixed-size; the others query their handle.
        uint32_t fixed_count = 0;
        bool     fixed       = false;
    };

    static DeclIndexMap decl_index_map(const Expression& recv);
    static DeclIndexMap decl_index_map(const slang::ast::Type& type);

    ir::Index decl_index_at(const DeclIndexMap& m, ir::Index pos, ir::Ref i32, hir::Builder& b, ir::SourceLoc l);

    // One pass over the elements of the receiver of an array method (LRM 7.12), with the
    // `with` clause's iterator bound to each. The number of elements is read once.
    struct ElementWalk {
        ir::Place    arr;
        ir::Ref      type;
        ir::Ref      elem;
        DeclIndexMap map;
        // Null without a clause.
        const slang::ast::ValueSymbol* iter_var;
        const Expression*              iter_expr;
        TempCell                       idx, bound;
    };

    ElementWalk open_element_walk(const CallExpression& call, ir::Place arr, hir::Builder& b, ir::SourceLoc l);

    ir::Index walk_decl_index(const ElementWalk& w, ir::Index k, hir::Builder& b, ir::SourceLoc l);

    ir::Place walk_element(const ElementWalk& w, ir::Index k, hir::Builder& b, ir::SourceLoc l);

    void bind_walk_element(const ElementWalk& w, ir::Index k, hir::Builder& b, ir::SourceLoc l);

    ir::Index walk_key(const ElementWalk& w, ir::Index k, hir::Builder& b, ir::SourceLoc l);

    void emit_element_walk(const ElementWalk&                    w,
                           const std::function<void(ir::Index)>& body,
                           hir::Builder&                         b,
                           ir::SourceLoc                         l);

    ir::Ref dyn_array_type(ir::Ref element, bool elem_signed);

    ir::Place lower_array_sort(std::string_view      name,
                               const CallExpression& call,
                               ir::Place             arr,
                               ir::Place             sorted,
                               hir::Builder&         b,
                               ir::SourceLoc         l);

    static bool is_locator_method(std::string_view name);

    static bool is_reduction_method(std::string_view name);

    static bool is_ordering_method(std::string_view name);

    std::optional<ir::Operand> lower_container_method(const CallExpression& call, hir::Builder& b, ir::SourceLoc l);

    ir::Operand lower_fixed_array_method(std::string_view      name,
                                         const CallExpression& call,
                                         hir::Builder&         b,
                                         ir::SourceLoc         l);

    ir::Operand lower_fixed_array_order(std::string_view      name,
                                        const CallExpression& call,
                                        ir::Place             arr,
                                        hir::Builder&         b,
                                        ir::SourceLoc         l);

    void emit_fixed_mirror_copy(ir::Place           arr,
                                ir::Ref             aty,
                                ir::Place           mirror,
                                ir::Ref             mty,
                                const DeclIndexMap& map,
                                bool                to_mirror,
                                hir::Builder&       b,
                                ir::SourceLoc       l);

    ir::Place canonical_elem_ptr(ir::Place elem, ir::Ref er, hir::Builder& b, ir::SourceLoc l);

    // An active `with` iterator clause (LRM 7.12 / 7.12.4): the element variable
    // slang created for the clause, and the cell holding the index that the
    // clause's `item.index` reads. A stack, so a nested clause resolves to the
    // innermost binding, and so the inner dedup scan of unique() can retarget the
    // index without disturbing the outer one.
    struct IterBinding {
        const slang::ast::ValueSymbol* var = nullptr;
        TempCell                       index;
        // The receiver's declared-index map, so `item.index` reports the declared
        // index (LRM 7.12.4) and not the 0-based iteration position the cell holds.
        DeclIndexMap map;
    };
    std::vector<IterBinding> iter_stack_;

    std::optional<ir::Index> lower_iterator_index(const CallExpression& call, hir::Builder& b, ir::SourceLoc l);

    ir::Operand lower_array_iter_method(std::string_view      name,
                                        const CallExpression& call,
                                        ir::Place             arr,
                                        hir::Builder&         b,
                                        ir::SourceLoc         l);

    ir::Place var_elem_select(const ElementSelectExpression& es, ir::Place base, hir::Builder& b, ir::SourceLoc l);

    ir::Operand lower_assoc_key(const Expression& key, ir::Ref assoc_ty, hir::Builder& b, ir::SourceLoc l);

    ir::Operand capture_assoc_key(ir::Operand key, ir::Ref assoc_ty, hir::Builder& b, ir::SourceLoc l);

    ir::Place var_assoc_select(const ElementSelectExpression& es, ir::Place base, hir::Builder& b, ir::SourceLoc l);

    Checked<ir::Place> materialize_queue_rvalue(const Expression& expr, hir::Builder& b);

    [[nodiscard]] Fits store_queue_rvalue(ir::Place dst, const Expression& rhs, hir::Builder& b, ir::SourceLoc l);

    static bool is_array_concat(const Expression& expr);

    static bool splices_elements(const Expression& item, const slang::ast::Type& element);

    [[nodiscard]] Fits append_array_elements(ir::Place               dst,
                                             ir::Ref                 qty,
                                             const Expression&       item,
                                             const slang::ast::Type& element,
                                             hir::Builder&           b);

    ir::Ref element_queue_type(const slang::ast::Type& array);

    bool is_looped_concat(const Expression& expr);

    ir::Index fill_from_concat(ir::Place dst, ir::Ref type, const Expression& expr, hir::Builder& b);

    ir::Index holds_elements(ir::Place from, uint32_t n, hir::Builder& b, ir::SourceLoc l);

    void copy_elements_to_array(ir::Place     dst,
                                ir::Ref       type,
                                ir::Place     from,
                                ir::Ref       from_ty,
                                hir::Builder& b,
                                ir::SourceLoc l);

    [[nodiscard]] Fits append_queue_pieces(ir::Place         dst,
                                           const Expression& e,
                                           ir::Ref           qty,
                                           hir::Builder&     b,
                                           ir::SourceLoc     l);

    ir::Place lower_queue_assign(const AssignmentExpression& a, hir::Builder& b, ir::WriteTime when);

    void lower_container_nba(const Expression& rhs,
                             ir::Place         dst,
                             ir::Ref           ty,
                             hir::Builder&     b,
                             ir::SourceLoc     l,
                             ir::WriteTime     when);

    static bool is_plain_handle_place(const Expression& e);

    [[nodiscard]] Fits emit_queue_store(ir::Place         dst,
                                        ir::Ref           qty,
                                        const Expression& rhs_expr,
                                        hir::Builder&     b,
                                        ir::SourceLoc     l);

    ir::Place lower_assoc_assign(const AssignmentExpression& a, hir::Builder& b, ir::WriteTime when);

    bool is_assoc_source_place(const Expression& e);

    void emit_assoc_store(ir::Place dst, ir::Ref aty, const Expression& rhs_expr, hir::Builder& b, ir::SourceLoc l);

    Checked<ir::Operand> lower_container_element_value(const Expression& val,
                                                       ir::Ref           container_ty,
                                                       hir::Builder&     b,
                                                       ir::SourceLoc     l);

    ir::Operand lower_queue_method(std::string_view name, const CallExpression& call, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_assoc_method(std::string_view name, const CallExpression& call, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_assoc_traverse(ir::Place               a,
                                   const Expression&       arg,
                                   hir::Builder::AssocStep step,
                                   ir::Ref                 aty,
                                   hir::Builder&           b,
                                   ir::SourceLoc           l);

    ir::Index lower_compound_assign(const AssignmentExpression& a, hir::Builder& b);

    struct StreamItem;

    // What an assignment writes. bind_target evaluates the target expression, once, except for a
    // Slice; what follows reads and writes what it bound (AssignTarget.cpp).
    struct AssignTarget {
        // The operands of a concatenation or of an assignment pattern, in source order (LRM
        // 11.4.12, 10.9).
        struct Concat {
            std::vector<AssignTarget> operands;
        };
        // One character of a string (LRM 6.16.2, 6.16.3).
        struct StringChar {
            ir::Place str;
            ir::Index index;
        };
        // A slice of an array with no place of its own (is_positional_array_slice), whose
        // indices are evaluated when it is written.
        struct Slice {
            const RangeSelectExpression* expr;
        };
        // A bit or part of a string character (LRM 11.5.1 over 6.16.2). `chr` is a temp that
        // holds a copy of the character, and `bits` is the selected part of `chr`. The
        // character is copied into `chr` when the target is read or written, and a write stores
        // `chr` back into the string.
        struct StringBits {
            ir::Place str;
            ir::Index index;
            ir::Place chr;
            ir::Place bits;
        };
        // The operands of a streaming concatenation (LRM 11.4.14.3).
        struct Stream {
            const StreamingConcatenationExpression* stream;
            std::vector<StreamItem>                 items;
        };
        using Storage = std::variant<ir::Place, Concat, StringChar, Slice, StringBits, Stream>;

        const Expression* expr;
        Storage           storage;
    };

    // Whether `e` is a character of a string (LRM 6.16.2), or a bit or part select of one.
    static bool in_string_char(const slang::ast::Expression& e);

    AssignTarget bind_place(const Expression& target, hir::Builder& b);

    AssignTarget bind_target(const Expression& target, hir::Builder& b);

    // The bits of the string character that `target` selects, bound as a StringBits target.
    AssignTarget bind_string_bits(const Expression& target, hir::Builder& b);

    // The part of the character in `chr` that `e` selects: `chr` itself when `e` is the
    // character, otherwise the select applied to the part below it.
    ir::Place string_char_bits(const Expression& e, ir::Place chr, hir::Builder& b);

    ir::Index read_target(const AssignTarget& target, hir::Builder& b, ir::SourceLoc l);

    // The target of a delayed driver that no net resolver takes.
    struct DelayedTarget {
        // The lvalue, or null for a target that no `force` can hold.
        const Expression* lvalue;
        // Of the whole target. Void for a stream of targets that takes a stream as it is.
        const slang::ast::Type* type;
        // Whether `bind` gives a whole packed signal, which the delayed store can write.
        bool                                       whole;
        std::function<AssignTarget(hir::Builder&)> bind;
        // Where the delayed store of a whole signal is.
        ir::SourceLoc at;
    };
    // A value that `builder` has computed, on a change of one of `events`.
    struct DrivenValue {
        hir::Builder&              builder;
        ir::Index                  value;
        std::vector<ir::WaitEvent> events;
    };
    // The right-hand side of an assignment, or a gate's output value.
    using DelayedSource = std::variant<const Expression*, DrivenValue>;

    void add_delayed_driver(const DelayedTarget& target,
                            DelayedSource        source,
                            const Expression&    delay,
                            ir::SourceLoc        l);

    // The bits of `value` from `at` that an operand of type `type` of a concatenation takes.
    ir::Index operand_bits(ir::Index               value,
                           uint32_t                at,
                           const slang::ast::Type& type,
                           hir::Builder&           b,
                           ir::SourceLoc           l);

    void write_target(const AssignTarget& target,
                      ir::Index           value,
                      hir::Builder&       b,
                      ir::SourceLoc       l,
                      ir::WriteTime       when = {});

    void write_target_from(const AssignTarget&     target,
                           ir::Place               from,
                           const slang::ast::Type& type,
                           hir::Builder&           b,
                           ir::SourceLoc           l,
                           ir::WriteTime           when     = {},
                           bool                    last_use = false);

    void write_pattern_from(const AssignTarget::Concat& pattern,
                            ir::Place                   from,
                            const slang::ast::Type&     type,
                            hir::Builder&               b,
                            ir::SourceLoc               l,
                            ir::WriteTime               when);

    void write_task_result(const AssignTarget& target, ir::Index value, hir::Builder& b, ir::SourceLoc l);

    void write_task_result_if_above(ir::Index           result,
                                    uint32_t            floor,
                                    const AssignTarget& target,
                                    ir::Place           from,
                                    hir::Builder&       b,
                                    ir::SourceLoc       l);

    static bool is_packed_select(const Expression& e);

    ir::Ref value_temp_type(const Expression& actual);

    void check_scan_target(std::string_view task, char conv, const slang::ast::Type& type);

    ir::Ref text_temp_type(const Expression& actual);

    ir::Index lower_fgets(const Expression& actual, const Expression& fd_arg, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_compound_rhs(const AssignmentExpression& a, const AssignTarget& target, hir::Builder& b);

    Checked<ir::Index> lower_pattern_assign(const Expression&    target,
                                            const Expression&    rhs_expr,
                                            hir::Builder&        b,
                                            ir::SourceLoc        l,
                                            ir::WriteTime        when = {},
                                            const TimingControl* wait = nullptr);

    // -- Expressions --

    bool is_agg_bitstream_operand(const Expression& e) const;

    ir::Index serialize_place(ir::Place lv, const slang::ast::Type& t, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_streaming_concat(const StreamingConcatenationExpression& sc,
                                     ir::Ref                                 target_ty,
                                     hir::Builder&                           b,
                                     ir::SourceLoc                           l);

    // -- Streams built in a runtime buffer (LRM 11.4.14, runtime/Stream.cpp) --
    //
    // A stream whose width is known only when it runs, one too wide to build as a value,
    // and one that fills a string, queue or dynamic array is put into a buffer operand by
    // operand, re-ordered there, and read out by its destination.

    // The bits a type or a stream takes in a stream that do not depend on the run (LRM
    // 11.4.14.1), and what adds to them when it runs.
    struct StreamShape {
        uint64_t bits    = 0;
        bool     grows    = false; // holds a string, queue or dynamic array
        bool     may_grow = false; // or can hold one, in an entry or a range
        bool     held         = false; // holds an associative array or a class handle, whose bits the run gives
        bool     objects      = false; // holds a class handle
        bool     written      = false; // an unpack writes some of it, not only what a handle refers to
        bool     skipped      = false; // holds something that cannot be streamed, in an object
        bool     counted  = false; // has a `with` range whose size is computed
        bool     splits_bytes = false; // re-orders blocks that are not whole bytes
        // What building the bits as one value emits: a term per operand, element or member,
        // and those of each re-ordering (stream_reversal_terms).
        uint64_t terms = 0;

        bool fixed() const {
            return !grows && !may_grow && !held && !counted;
        }

        StreamShape& operator+=(const StreamShape& part) {
            bits += part.bits;
            terms += part.terms;
            grows |= part.grows;
            may_grow |= part.may_grow;
            held |= part.held;
            objects |= part.objects;
            written |= part.written;
            skipped |= part.skipped;
            counted |= part.counted;
            splits_bytes |= part.splits_bytes;
            return *this;
        }
    };

    // Whether a stream of a fixed size is built with integer operations, and not in a buffer.
    // Each term is an operation on the whole value, so the code grows with their product: up to
    // 1024 bits any stream is, and above that one of few terms, up to 32768 bits if it moves
    // whole bytes and 8192 if not, since reversing the bits of a wide value compiles slowly.
    static bool inline_stream(uint64_t bits, uint64_t terms, bool splits_bytes) {
        const uint64_t limit = splits_bytes ? 8192 : 32768;
        return bits != 0 && (bits <= 1024 || (bits <= limit && terms <= 16));
    }

    // The terms of re-ordering `bits` bits in blocks of `slice`: bits and whole bytes are
    // reversed as a whole, and other blocks are moved one by one.
    static uint64_t stream_reversal_terms(uint64_t bits, uint64_t slice) {
        if (slice == 0 || slice >= bits) {
            return 0;
        }
        return slice == 1 || slice % 8 == 0 ? 1 : (bits + slice - 1) / slice;
    }

    static StreamShape stream_shape(const slang::ast::Type& t);
    StreamShape        stream_shape(const StreamingConcatenationExpression& sc);
    // The shape of a range of `count` elements of the shape `element`, or of a computed number.
    static StreamShape stream_range_shape(StreamShape element, std::optional<uint64_t> count);

    static bool is_four_state_operand(const slang::ast::Type& t);
    static bool is_four_state_stream(const StreamingConcatenationExpression& sc);

    // The first member of an unpacked union, the one a stream takes (LRM 11.4.14.1).
    static const slang::ast::Type& first_union_member(const slang::ast::Type& ct);

    static bool is_streamed_union(const slang::ast::Type& ct);

    ir::Place union_stream_bits(ir::Place lv, const slang::ast::Type& ct, hir::Builder& b, ir::SourceLoc l);
    ir::Index union_stream_value(ir::Place lv, const slang::ast::Type& ct, hir::Builder& b, ir::SourceLoc l);

    // The elements a `with` range names (LRM 11.4.14.4), evaluated. `first` is the index of the
    // first in stream order, a signed number that may lie outside the array, and `count` their
    // number, a 64-bit value. `bad` holds where the range is not legal, and
    // `count` is 0 then. `unknown` holds where that is because a bound is unknown.
    struct StreamRange {
        ir::Index first;
        ir::Index count;
        ir::Index bad;
        ir::Index unknown;
        bool      down;
    };

    // A `with` range being evaluated: lower_stream_count evaluates what the number of elements
    // depends on, and place_stream_range what is left, each expression once.
    struct StreamBounds {
        const Expression& range;
        ir::Place         array;
        ir::Index         left  = ir::kNoIndex; // `a`, `p` or `i`
        ir::Index         right = ir::kNoIndex; // `b` or `m`
    };

    // The number of elements, a 64-bit value. `bad` holds where the bounds it depends on are not
    // legal, and `count` is 0 then.
    struct StreamCount {
        ir::Index count;
        ir::Index bad;
    };

    ir::Index lower_stream_bound(const Expression& bound, const StreamBounds& bounds, hir::Builder& b);

    // `a`, `p` or `i`, evaluated at the first call.
    ir::Index stream_left_bound(StreamBounds& bounds, hir::Builder& b);

    StreamCount lower_stream_count(StreamBounds& bounds, hir::Builder& b);

    // `count` is that of `bounds`.
    StreamRange place_stream_range(StreamBounds& bounds, const StreamCount& count, hir::Builder& b);

    // Evaluates a range whole, the left bound before the right one.
    StreamRange lower_stream_range(const Expression& range, ir::Place array, hir::Builder& b);

    // The size of a `with` range that is known without running it.
    std::optional<uint64_t> const_stream_range(const Expression& range);

    ir::Place stream_range_elem(ir::Place     array,
                                ir::Ref       array_ty,
                                ir::Index     first,
                                ir::Index     offset,
                                bool          down,
                                hir::Builder& b,
                                ir::SourceLoc l);

    static constexpr std::string_view kBadStreamRange =
      "the range of a streaming `with` is negative or unknown, or starts below index 0 (LRM 11.4.14.4)";

    StreamRange lower_legal_range(const Expression& range, ir::Place array, hir::Builder& b);

    void report_outside(const StreamRange&      r,
                        const slang::ast::Type& array,
                        const Expression&       range,
                        std::string_view        effect,
                        hir::Builder&           b,
                        ir::SourceLoc           l);

    // One operand, evaluated: a packed or string value, or the place of what has no value of its
    // own.
    struct StreamOperand {
        std::variant<ir::Index, ir::Place> bits;
        const slang::ast::Type*            type;
        Fits                               fits{}; // under which it is the operand's value

        ir::Place place() const {
            return std::get<ir::Place>(bits);
        }
    };

    StreamOperand stream_operand(const Expression& e, hir::Builder& b);

    ir::Index stream_operand_bits(const StreamOperand& operand, hir::Builder& b, ir::SourceLoc l);

    // Evaluates the operands of `sc` that have bits, from left to right, and passes each on before
    // the next is evaluated: `nested(sc)` gets a stream, `whole(operand)` a whole operand, and
    // `range(operand, range, bounds)` an array with its `with`, `bounds`.
    template<typename Nested, typename Whole, typename Range>
    void each_stream_operand(const StreamingConcatenationExpression& sc,
                             hir::Builder&                           b,
                             Nested                                  nested,
                             Whole                                   whole,
                             Range                                   range) {
        for (const auto& stream : sc.streams()) {
            const Expression& e = *stream.operand;
            if (e.kind == ExpressionKind::Streaming) {
                nested(e.as<StreamingConcatenationExpression>());
            } else if (stream.withExpr != nullptr) {
                const StreamOperand array = stream_operand(e, b);
                range(array, lower_legal_range(*stream.withExpr, array.place(), b), *stream.withExpr);
            } else if (const StreamShape shape = stream_shape(*e.type); !shape.fixed() || shape.bits != 0) {
                whole(stream_operand(e, b));
            }
        }
    }

    // The parts of ObjectCopies::table: each object followed by its copy, and the index in that list of each of them.
    struct CopyTable {
        ir::Place list;
        ir::Ref   list_type;
        ir::Place numbers;
        ir::Ref   numbers_type;
    };

    // The copies that an unpack works on until its ranges are evaluated.
    struct ObjectCopies {
        ir::Place                    table;
        const slang::ast::ClassType* cls; // one that a handle in the statement has
    };

    // How a stream takes the objects it meets.
    struct ObjectWalk {
        // The class of the handle says which members there are, as in a cast (LRM 6.24.3), and not
        // that of the object. All of them count, accessible or not.
        bool by_handle = false;
        // slang has checked the access to the members.
        bool checked = false;
        // In a function of object_streams_, whose formals say where the stream is.
        bool nested = false;
    };

    void put_stream_operand(const StreamOperand& operand, ObjectWalk objects, hir::Builder& b, ir::SourceLoc l);

    template<typename Leaf, typename Array>
    void walk_stream_place(ir::Place               lv,
                           ir::Ref                 ty,
                           const slang::ast::Type& t,
                           hir::Builder&           b,
                           ir::SourceLoc           l,
                           const Leaf&             leaf,
                           const Array&            array);

    void put_stream_place(ir::Place               lv,
                          ir::Ref                 ty,
                          const slang::ast::Type& t,
                          ObjectWalk              objects,
                          hir::Builder&           b,
                          ir::SourceLoc           l);

    void add_value_bit_count(ir::Index       value,
                             bool            string,
                             uint32_t        mask,
                             const TempCell& acc,
                             hir::Builder&   b,
                             ir::SourceLoc   l);

    void add_bit_count(const StreamOperand& operand,
                       bool                 string,
                       uint32_t             mask,
                       const TempCell&      acc,
                       hir::Builder&        b,
                       ir::SourceLoc        l);

    // Leaves the stream of `sc` on top of the buffers; the caller ends it.
    void build_stream(const StreamingConcatenationExpression& sc, hir::Builder& b, ir::SourceLoc l);

    // Loop over 0 to `count` - 1, a 64-bit value, calling `body(index)` in the body region.
    template<typename Body>
    void emit_count_loop(ir::Index count, hir::Builder& b, ir::SourceLoc l, Body body) {
        using T                  = hir::Inst::Tag;
        const ir::Ref   u64      = make_int_type(64, false);
        const TempCell  idx      = make_temp_cell(u64, "count_i");
        const TempCell  bound    = make_temp_cell(u64, "count_n");
        const ir::Place bound_lv = bound.lv(b, l);
        b.write(bound_lv, count, l);
        const ir::Place idx_lv   = idx.lv(b, l);
        const ir::Index idx_init = b.constant(module_.pool.put_int(u64, 0), l);
        b.write(idx_lv, idx_init, l);

        b.open_region();
        const ir::Index      cur  = b.load(idx.lv(b, l), l);
        const ir::Index      lim  = b.load(bound.lv(b, l), l);
        const ir::Index      pred = b.binary(T::ULt, cur, lim, l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        body(b.load(idx.lv(b, l), l));
        const ir::ExtraSlice body_r = b.close_region();

        b.open_region();
        const ir::Place slot = idx.lv(b, l);
        const ir::Index at   = b.load(idx.lv(b, l), l);
        const ir::Index one  = b.constant(module_.pool.put_int(u64, 1), l);
        const ir::Index next = b.binary(T::Add, at, one, l);
        b.write(slot, next, l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body_r, step, /*bottom_test*/ false, l);
    }

    // The order of a fixed array's elements in emit_elem_loop: from its left bound (the order of a
    // foreach or a stream), or from its lowest index (the draw order of a random array, LRM 18.4).
    enum class ElemWalk : uint8_t { Left, Lowest };

    // Loop over the elements of a fixed array, queue or dynamic array, one dimension of it, calling
    // `body(elem_lvalue, pos)`, or `body(elem_lvalue)`, inside the loop's body region, where `pos` is the
    // element's position in the walk, counted from 0. The bound is snapshotted once, like every other runtime-length
    // walk here (LRM 12.7.3 leaves a mid-loop resize undefined), and each region re-emits its own leaves (see
    // TempCell).
    template<typename Body>
    void emit_elem_loop(ir::Place     elems,
                        ir::Ref       ty,
                        hir::Builder& b,
                        ir::SourceLoc l,
                        Body          body,
                        ElemWalk      walk = ElemWalk::Left) {
        using T                   = hir::Inst::Tag;
        const ir::Type  t         = std::get<ir::Type>(module_.pool.get(ty));
        const bool      fixed     = t.kind == ir::Type::Kind::UnpackedArray;
        const ir::Ref   i32       = make_int_type(32, false);
        const TempCell  idx       = make_temp_cell(i32, "stream_i");
        const TempCell  bound     = make_temp_cell(i32, "stream_n");
        const ir::Index bound_val =
          fixed ? int_const(ir::types::array_dim(t), 32, b, l) : b.convert(b.container_size(elems, l), i32, true, l);
        const ir::Place bound_lv = bound.lv(b, l);
        b.write(bound_lv, bound_val, l);
        const ir::Place idx_lv   = idx.lv(b, l);
        const ir::Index idx_init = b.constant(module_.pool.put_int(i32, 0), l);
        b.write(idx_lv, idx_init, l);

        b.open_region();
        const ir::Index      cur  = b.load(idx.lv(b, l), l);
        const ir::Index      lim  = b.load(bound.lv(b, l), l);
        const ir::Index      pred = b.binary(T::SLt, cur, lim, l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        DeclIndexMap map{};
        if (fixed && walk == ElemWalk::Left) {
            map = DeclIndexMap{ .first = t.left, .step = t.left <= t.right ? 1 : -1 };
        } else if (fixed) {
            map = DeclIndexMap{ .first = std::min(t.left, t.right), .step = 1 };
        }
        const ir::Index pos  = b.load(idx.lv(b, l), l);
        const ir::Place elem = b.elem_select(elems, decl_index_at(map, pos, i32, b, l), ty, l);
        if constexpr (std::is_invocable_v<Body&, ir::Place, ir::Index>) {
            body(elem, pos);
        } else {
            body(elem);
        }
        const ir::ExtraSlice body_r = b.close_region();

        b.open_region();
        const ir::Place slot = idx.lv(b, l);
        const ir::Index sc   = b.load(idx.lv(b, l), l);
        const ir::Index one  = b.constant(module_.pool.put_int(i32, 1), l);
        const ir::Index next = b.binary(T::Add, sc, one, l);
        b.write(slot, next, l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body_r, step, /*bottom_test*/ false, l);
    }

    // Loop over the entries of the associative array `arr` of type `ty` in index order, calling
    // `body(elem_lvalue)` in the body region, which keeps the entries there are.
    template<typename Body>
    void emit_entry_loop(ir::Place arr, ir::Ref ty, hir::Builder& b, ir::SourceLoc l, Body body) {
        using Step            = hir::Builder::AssocStep;
        const ir::Type t      = std::get<ir::Type>(module_.pool.get(ty));
        const ir::Ref  bit1   = make_int_type(1, false);
        const ir::Ref  key_ty = t.right != 0 ? make_int_type(64, false) : static_cast<ir::Ref>(t.fields_id);
        const TempCell key    = make_temp_cell(key_ty, "entry_key");
        const TempCell more   = make_temp_cell(bit1, "entry_more");
        const auto     step   = [&](Step which) {
            const ir::Place slot = more.lv(b, l);
            b.write(slot, b.convert(b.assoc_traverse(arr, key.lv(b, l), which, ty, l), bit1, false, l), l);
        };
        step(Step::First);

        b.open_region();
        const ir::Index      pred = b.load(more.lv(b, l), l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        body(b.assoc_select(arr, read(key.lv(b, l), key_ty, b, l), ty, l));
        const ir::ExtraSlice body_r = b.close_region();

        b.open_region();
        step(Step::Next);
        const ir::ExtraSlice step_r = b.close_region();

        b.loop(cond, pred, body_r, step_r, /*bottom_test=*/false, l);
    }

    // Loop over the bytes of a string value, calling `body(byte)` with an 8-bit
    // value inside the body region (LRM 11.4.14: a string contributes 8*len bits,
    // byte 0 first).
    template<typename Body>
    void emit_stream_byte_loop(ir::Index str, hir::Builder& b, ir::SourceLoc l, Body body) {
        using T                   = hir::Inst::Tag;
        const ir::Ref   i32       = make_int_type(32, false);
        const ir::Ref   byte_ty   = make_int_type(8, false);
        const TempCell  idx       = make_temp_cell(i32, "stream_bi");
        const TempCell  bound     = make_temp_cell(i32, "stream_bn");
        const ir::Place bound_lv  = bound.lv(b, l);
        const ir::Index bound_val = b.convert(b.unary(T::StrLen, str, l), i32, true, l);
        b.write(bound_lv, bound_val, l);
        const ir::Place idx_lv   = idx.lv(b, l);
        const ir::Index idx_init = b.constant(module_.pool.put_int(i32, 0), l);
        b.write(idx_lv, idx_init, l);

        b.open_region();
        const ir::Index      cur  = b.load(idx.lv(b, l), l);
        const ir::Index      lim  = b.load(bound.lv(b, l), l);
        const ir::Index      pred = b.binary(T::SLt, cur, lim, l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        body(b.convert(b.binary(T::StrGetc, str, b.load(idx.lv(b, l), l), l), byte_ty, false, l));
        const ir::ExtraSlice body_r = b.close_region();

        b.open_region();
        const ir::Place slot = idx.lv(b, l);
        const ir::Index sc   = b.load(idx.lv(b, l), l);
        const ir::Index one  = b.constant(module_.pool.put_int(i32, 1), l);
        const ir::Index next = b.binary(T::Add, sc, one, l);
        b.write(slot, next, l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body_r, step, /*bottom_test*/ false, l);
    }

    // Runs `then` where `cond` holds.
    // Runs `then` where `cond` does not hold.
    template<typename Then>
    void emit_unless(ir::Index cond, hir::Builder& b, ir::SourceLoc l, Then then) {
        b.open_region();
        const ir::ExtraSlice then_r = b.close_region();
        b.open_region();
        then();
        const ir::ExtraSlice else_r = b.close_region();
        b.cond(cond, then_r, else_r, l);
    }

    template<typename Then>
    void emit_when(ir::Index cond, hir::Builder& b, ir::SourceLoc l, Then then, bool unlikely = false) {
        b.open_region();
        then();
        const ir::ExtraSlice then_r = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_r = b.close_region();
        b.cond(cond, then_r, else_r, l, unlikely);
    }

    void fail_stream_if(ir::Index          bad,
                        std::string_view   message,
                        slang::SourceRange at,
                        hir::Builder&      b,
                        ir::SourceLoc      l);

    ir::Index stream_to_fixed(const StreamingConcatenationExpression& sc,
                              ir::Ref                                 target_ty,
                              hir::Builder&                           b,
                              ir::SourceLoc                           l);

    void check_stream_width(const StreamingConcatenationExpression& sc,
                            uint64_t                                target_bits,
                            hir::Builder&                           b,
                            ir::SourceLoc                           l);

    // -- Taking the bits of a stream (StreamUnpack.cpp) --

    // One value, with the bits below `pos` left to take.
    struct StreamValue {
        ir::Index value;
        uint64_t  pos;
    };

    // The stream on top of the buffers: `at` holds the position of the next bit, and `rest` how
    // many bits the next string, queue or dynamic array takes, which are all that nothing else
    // takes (LRM 11.4.14.4).
    struct StreamCursor {
        TempCell at;
        TempCell rest;
    };

    StreamCursor make_stream_cursor();

    // Where the bits of a stream are taken from, first to last.
    struct StreamSource {
        std::variant<StreamValue, StreamCursor> from;
        // An x or z bit can be in the stream: a source of it is 4-state.
        bool four = true;
        ObjectWalk objects{};

        bool in_buffer() const {
            return std::holds_alternative<StreamCursor>(from);
        }

        const StreamCursor& cursor() const {
            return std::get<StreamCursor>(from);
        }
    };

    // The numbers of bits a type that grows can take beyond the fixed ones: none, or `extra` and
    // any number of whole units.
    struct StreamGrowth {
        uint64_t extra = 0;
        uint64_t unit  = 0;
        bool     partly = false; // it is a partly_filled array, whose size only a walk of its elements tells
    };

    StreamGrowth stream_growth(const slang::ast::Type& t);

    // Takes `count` elements of `width` bits off a buffer, and returns the position of the first.
    ir::Index take_stream_elements(const StreamCursor& cursor,
                                   ir::Index           count,
                                   uint64_t            width,
                                   hir::Builder&       b,
                                   ir::SourceLoc       l);

    // Appends the element at `element` to the queue `queue` of type `ty`.
    void push_stream_element(ir::Place     queue,
                             ir::Ref       ty,
                             ir::Place     element,
                             ir::Ref       element_ty,
                             hir::Builder& b,
                             ir::SourceLoc l);

    ir::Index next_stream_bits(StreamSource& src, uint32_t width, ir::Ref ty, hir::Builder& b, ir::SourceLoc l);

    void fill_elements(ir::Place     array,
                       ir::Index     count,
                       ir::Ref       element,
                       StreamSource& src,
                       hir::Builder& b,
                       ir::SourceLoc l);

    void fill_from_stream(ir::Place               lv,
                          ir::Ref                 ty,
                          const slang::ast::Type& t,
                          StreamSource&           src,
                          hir::Builder&           b,
                          ir::SourceLoc           l,
                          ir::WriteTime           when = {});

    // What the loops of measure_stream_item compute: an ItemSize.
    struct SizeCells {
        TempCell need{};
        TempCell grown{};
        TempCell extra{};
        TempCell unit{};
        // Used for a type that holds handles or what cannot be streamed:
        TempCell constant{}; // an object has a constant that the unpack would write
        TempCell partly{};   // the part that takes what is left is one of partly_filled
        // In a second walk, what is left. `misfit` is set if that part cannot take it. 0 in the first.
        TempCell   left{};
        TempCell   misfit{};
        ObjectWalk objects{};
    };

    // The variables of SizeCells, in the order in which ObjectStreams::Op::Measure takes them.
    struct SizeCell {
        TempCell SizeCells::* cell;
        uint32_t              bits;
        std::string_view      name;
    };
    static constexpr std::array<SizeCell, 8> kSizeCells{ {
      { &SizeCells::need, 64, "stream_need" },
      { &SizeCells::grown, 1, "stream_grown" },
      { &SizeCells::extra, 64, "stream_extra" },
      { &SizeCells::unit, 64, "stream_unit" },
      { &SizeCells::constant, 1, "stream_constant" },
      { &SizeCells::partly, 1, "stream_partly" },
      { &SizeCells::left, 64, "stream_left" },
      { &SizeCells::misfit, 1, "stream_misfit" },
    } };

    static bool partly_filled(const slang::ast::Type& t);

    template<typename Use>
    void walk_partly(ir::Place               lv,
                     ir::Ref                 ty,
                     const slang::ast::Type& t,
                     const TempCell&         left,
                     ObjectWalk              objects,
                     hir::Builder&           b,
                     ir::SourceLoc           l,
                     const Use&              use);

    void check_partly(ir::Place               lv,
                      ir::Ref                 ty,
                      const slang::ast::Type& t,
                      const SizeCells&        size,
                      hir::Builder&           b,
                      ir::SourceLoc           l);

    void fill_partly(ir::Place               lv,
                     ir::Ref                 ty,
                     const slang::ast::Type& t,
                     StreamSource&           src,
                     hir::Builder&           b,
                     ir::SourceLoc           l);

    void fill_growing(ir::Place               lv,
                      ir::Ref                 ty,
                      const slang::ast::Type& t,
                      StreamSource&           src,
                      hir::Builder&           b,
                      ir::SourceLoc           l);

    void store_stream(ir::Place                               lv,
                      ir::Ref                                 ty,
                      const slang::ast::Type&                 t,
                      const StreamingConcatenationExpression& sc,
                      hir::Builder&                           b,
                      ir::SourceLoc                           l,
                      ir::WriteTime                           when = {});

    void fill_from_value(ir::Place               lv,
                         ir::Ref                 ty,
                         const slang::ast::Type& t,
                         ir::Index               bits,
                         hir::Builder&           b,
                         ir::SourceLoc           l,
                         ir::WriteTime           when);

    void fill_from_top(ir::Place               lv,
                       ir::Ref                 ty,
                       const slang::ast::Type& t,
                       ir::Index               rest,
                       bool                    four,
                       hir::Builder&           b,
                       ir::SourceLoc           l,
                       ir::WriteTime           when);

    // Whether `rest` bits, which the other parts leave, are not what a part of the StreamGrowth
    // `extra` and `unit` can take.
    ir::Index stream_misfit(ir::Index rest, ir::Index extra, ir::Index unit, hir::Builder& b, ir::SourceLoc l);

    // -- Bit-stream casts (LRM 6.24.3) --
    //
    // A conversion that regroups_bits: its operand is put into a stream, which fills a variable of
    // the type of the cast. Unlike a stream assigned to a variable, it has to have the exact size.

    void put_cast_operand(const ConversionExpression& cv,
                          const StreamOperand&        source,
                          hir::Builder&               b,
                          ir::SourceLoc               l);

    [[nodiscard]] Fits copy_cast_elements(ir::Place                   lv,
                                          ir::Ref                     ty,
                                          const ConversionExpression& cv,
                                          hir::Builder&               b,
                                          ir::SourceLoc               l,
                                          ir::WriteTime               when);

    [[nodiscard]] Fits store_regrouped(ir::Place                   lv,
                                       ir::Ref                     ty,
                                       const ConversionExpression& cv,
                                       hir::Builder&               b,
                                       ir::SourceLoc               l,
                                       ir::WriteTime               when = {});

    ir::Index lower_regrouped(const ConversionExpression& cv, hir::Builder& b, ir::SourceLoc l);

    Checked<ir::Place> regrouped_place(const ConversionExpression& cv, hir::Builder& b);

    // -- Class handles in streams (StreamObjects.cpp) --

    void emit_object_op(ObjectStreams::Op            op,
                        ir::Place                    lv,
                        const slang::ast::ClassType& cls,
                        std::span<const ir::Place>   refs,
                        ObjectWalk                   objects,
                        hir::Builder&                b,
                        ir::SourceLoc                l);

    template<typename Use>
    void for_each_handle(ir::Place               lv,
                         ir::Ref                 ty,
                         const slang::ast::Type& t,
                         hir::Builder&           b,
                         ir::SourceLoc           l,
                         const Use&              use);

    ir::Index find_object(ir::Index     handle,
                          ir::Place     copies,
                          ir::Index     from,
                          bool          back,
                          hir::Builder& b,
                          ir::SourceLoc l);
    ir::Index find_copy(ir::Index handle, const ObjectCopies& copies, ir::SourceLoc l, hir::Builder& b);
    void      build_object_find();
    CopyTable copy_table(ir::Place table, hir::Builder& b, ir::SourceLoc l);
    void      add_copy(ir::Place table, ir::Index object, ir::Index made, hir::Builder& b, ir::SourceLoc l);

    void link_objects(ir::Place               lv,
                      ir::Ref                 ty,
                      const slang::ast::Type& t,
                      ir::Place               copies,
                      ObjectWalk              objects,
                      hir::Builder&           b,
                      ir::SourceLoc           l);
    void unlink_objects(ir::Place               lv,
                        ir::Ref                 ty,
                        const slang::ast::Type& t,
                        ir::Place               copies,
                        hir::Builder&           b,
                        ir::SourceLoc           l);
    void relink(ir::Place handle, ir::Place copies, bool back, hir::Builder& b, ir::SourceLoc l);

    void      emit_on_copies(ObjectStreams::Kind        kind,
                             const ObjectCopies&        copies,
                             std::span<const ir::Place> refs,
                             ir::Index                  from,
                             hir::Builder&              b,
                             ir::SourceLoc              l);
    ir::Index count_copies(const ObjectCopies& copies, hir::Builder& b, ir::SourceLoc l);

    void store_written(ir::Place               to,
                       ir::Place               from,
                       ir::Ref                 ty,
                       const slang::ast::Type& t,
                       hir::Builder&           b,
                       ir::SourceLoc           l,
                       ir::WriteTime           when = {});

    void copy_referenced(ir::Place     ref,
                         ir::Place     live,
                         ir::Place     mirror,
                         ir::Ref       type,
                         ir::Place     value,
                         bool          write,
                         hir::Builder& b,
                         ir::SourceLoc l);

    void report_object(ObjectStreams::Op op,
                       ir::Severity      severity,
                       std::string_view  what,
                       hir::Builder&     b,
                       ir::SourceLoc     l);

    void report_unstreamed(ObjectStreams::Op op, const slang::ast::Type& type, hir::Builder& b, ir::SourceLoc l);

    static const slang::ast::ClassType& class_in(const slang::ast::Type& t);

    uint32_t             stream_scope();
    std::vector<ir::Ref> object_op_types(ObjectStreams::Kind kind);
    ir::Ref              object_copies_type(ir::Ref any_class);
    ir::FunctionId       object_dispatcher(ObjectStreams::Kind kind, const slang::ast::ClassType& cls);
    ir::FunctionId       object_function(const slang::ast::ClassType& cls, ObjectStreams::Kind kind);
    ir::FunctionId       object_access(const slang::ast::ClassType& cls);
    void                 build_object_access(const slang::ast::ClassType& cls, ir::FunctionId id);
    void                 build_object_function(const ObjectStreams::Function& f);
    void note_constant(const ClassPropertySymbol& prop, ir::Index self, const TempCell& found, hir::Builder& b);
    const SubroutineSymbol* constructor_here() const;

    // The scope in which the stream or bit count being lowered is written. A default argument or an initializer is
    // lowered where it is evaluated, but the members it can take are those accessible where it is written
    // (LRM 11.4.14.1).
    const Scope* stream_written_in_ = nullptr;
    void         build_object_dispatcher(ObjectStreams::Kind kind);
    bool         add_object_classes();

    // -- Streaming concatenation as an assignment target: unpack (LRM 11.4.14.3) --
    //
    // slang leaves the RHS self-determined here (AssignmentExpression::fromComponents
    // returns before convertAssignment for a streaming target), so the source keeps
    // its own width: bits are consumed from its LEFT and any low bits the
    // destinations do not cover are discarded.

    // How many bits an operand takes. `grows` is whether something in it takes what is left as well, as
    // the StreamGrowth `extra` and `unit`. An associative array or a range can hold such a part or not, so
    // that is a value of the run. All but `bits` are empty where no part can grow.
    struct ItemSize {
        ir::Index                bits;
        std::optional<ir::Index> grows{};
        std::optional<ir::Index> extra{};
        std::optional<ir::Index> unit{};
        std::optional<SizeCells> cells{}; // where a second walk may be needed (SizeCells::partly)
    };

    // The places that the expression of a range reads or writes and that may overlap operands before it,
    // each with those. `written` are the operands that it may write.
    struct RangeUses {
        ankerl::unordered_dense::map<const Expression*, std::vector<size_t>> places;
        std::vector<size_t>                                                  written;
        bool changes = false; // it calls a subroutine or writes something, perhaps no operand
        // An operand in it whose objects it takes as bits, by a cast, a stream or a function that counts them.
        const Expression* objects       = nullptr;
        bool              writes_object = false; // it writes something that can be a part of an object
    };

    // One operand of the target. `range` names the elements it takes of the array `operand`, by a
    // `with` or as a slice with a computed position.
    struct StreamItem {
        const Expression* operand;
        const Expression* range;
        // An element outside the array is an error (LRM 11.4.14.4), as it is not for a slice.
        bool                    checked;
        StreamShape             shape{}; // of one element of a range
        std::optional<uint64_t> const_count{};
        bool                    down = false;
        RangeUses               uses{};
        // The last operand before this one that the number of bits its range takes may depend on.
        std::optional<size_t> size_from{};
        // Its value is needed before the operands are assigned.
        bool unpack_early = false;
        bool filled       = false; // `value` has its bits, in the code emitted so far

        // What the statement computes, in this order (bind_stream_items, unpack_buffer).
        std::optional<AssignTarget> target{};
        std::optional<StreamBounds> bounds{};
        std::optional<StreamCount>  counted{};
        // For each of `uses.written`, whether the range has written it (range_place).
        std::vector<TempCell> changed{};
        // Whether the range has written to an object, which then has what its copy has (Lowerer::store_copies).
        std::optional<TempCell>  objects_changed{};
        std::optional<ir::Index> first{}; // as in StreamRange
        std::optional<ir::Index> count{};
        std::optional<ItemSize>  size{};
        std::optional<ir::Index> at{};    // its first bit in the stream
        std::optional<ir::Index> rest{};  // the bits it takes beside `size.bits`
        std::optional<ir::Place> value{}; // for a range a dynamic array of the elements it names

        // What is written.
        const Expression& written() const {
            return range != nullptr ? *range : *operand;
        }

        // Whether something in it may take what is left.
        bool can_grow() const {
            return const_count != 0 && (shape.grows || shape.may_grow);
        }
    };

    std::vector<StreamItem> stream_items(const StreamingConcatenationExpression& sc);

    // The shape of a target of these operands. A slice of a queue takes only its elements, although a queue is
    // its type.
    static StreamShape stream_target_shape(std::span<const StreamItem> items, uint64_t slice);

    void bind_stream_items(std::span<StreamItem> items, hir::Builder& b);

    void measure_stream_place(ir::Place               lv,
                              ir::Ref                 ty,
                              const slang::ast::Type& t,
                              const SizeCells&        size,
                              hir::Builder&           b,
                              ir::SourceLoc           l);

    SizeCells make_size_cells(ObjectWalk objects);

    void clear_size(const SizeCells& size, uint64_t bits, hir::Builder& b, ir::SourceLoc l);

    StreamGrowth stream_growth_of(const StreamItem& item);

    void measure_stream_item(const StreamItem& item, const SizeCells& size, hir::Builder& b, ir::SourceLoc l);

    void note_stream_growth(const StreamGrowth& growth, const SizeCells& size, hir::Builder& b, ir::SourceLoc l);

    void lower_item_count(std::span<StreamItem> items, size_t k, hir::Builder& b);

    void lower_item_range(std::span<StreamItem> items, size_t k, hir::Builder& b, ir::SourceLoc l);

    void size_stream_item(std::span<StreamItem> items, size_t k, hir::Builder& b, ir::SourceLoc l);

    static bool stream_keeps_part(const slang::ast::Type& t);

    void make_unpack_value(std::span<StreamItem> items, size_t k, hir::Builder& b, ir::SourceLoc l);

    void unpack_early(std::span<StreamItem> items, size_t k, StreamSource& src, hir::Builder& b, ir::SourceLoc l);

    void fill_value(const StreamItem& item, StreamSource& src, hir::Builder& b, ir::SourceLoc l);

    static bool works_on_copies(std::span<const StreamItem> items);

    void store_copies(const ObjectCopies& copies, hir::Builder& b, ir::SourceLoc l);

    std::optional<ObjectCopies> copy_for_ranges(std::span<const StreamItem> items, hir::Builder& b, ir::SourceLoc l);

    // Calls `use` with the value of `item`, or each element of that of a range.
    template<typename Use>
    void for_each_value(const StreamItem& item, hir::Builder& b, ir::SourceLoc l, const Use& use) {
        const slang::ast::Type& t = *item.operand->type;
        if (item.range == nullptr) {
            use(*item.value, lower_type(t), t);
            return;
        }
        const slang::ast::Type& et = *t.getCanonicalType().getArrayElementType();
        emit_count_loop(
          *item.count, b, l, [&](ir::Index k) { use(range_value_element(item, k, b, l), lower_type(et), et); });
    }

    void unlink_value(const StreamItem& item, hir::Builder& b, ir::SourceLoc l);

    void mirror_item(const StreamItem&   item,
                     const ObjectCopies& copies,
                     ir::Index           from,
                     hir::Builder&       b,
                     ir::SourceLoc       l);

    static bool may_be_in_object(const Expression& place);

    static bool may_write_object(const StreamItem& item);

    Fits unchanged_objects(hir::Builder& b, ir::SourceLoc l);

    StreamOperand with_copies(StreamOperand operand, hir::Builder& b, ir::SourceLoc l);

    ir::Place range_view(ir::Place live, std::span<const size_t> which, hir::Builder& b, ir::SourceLoc l);

    static std::optional<ir::Index> object_of(ir::Place root, const hir::Builder& b);

    static ir::Place in_object(ir::Place root, ir::Index handle, hir::Builder& b, ir::SourceLoc l);

    // Calls `use` with each part of `target` that is not a concatenation, and where its lowest bit is in
    // the value of the whole, whose lowest is at `offset` (LRM 11.4.12).
    template<typename Use>
    static void for_each_part(const AssignTarget& target, uint32_t offset, const Use& use) {
        if (const auto* concat = std::get_if<AssignTarget::Concat>(&target.storage)) {
            for (const AssignTarget& operand : std::views::reverse(concat->operands)) {
                for_each_part(operand, offset, use);
                offset += static_cast<uint32_t>(operand.expr->type->getBitWidth());
            }
            return;
        }
        use(target, offset);
    }

    static ir::Place part_storage(const AssignTarget& part);

    void store_part(const StreamItem&   item,
                    const AssignTarget& part,
                    uint32_t            offset,
                    ir::Place           at,
                    hir::Builder&       b,
                    ir::SourceLoc       l,
                    ir::WriteTime       when,
                    bool                last_use = false);

    void store_stream_item(const StreamItem& item,
                           StreamSource&     src,
                           hir::Builder&     b,
                           ir::SourceLoc     l,
                           ir::WriteTime     when);

    void store_stream_range(const StreamItem& item,
                            ir::Place         lv,
                            ir::Ref           ty,
                            StreamSource*     src,
                            hir::Builder&     b,
                            ir::SourceLoc     l,
                            ir::WriteTime     when);

    void write_stream_range(const StreamItem& item,
                            ir::Place         lv,
                            ir::Ref           ty,
                            StreamSource*     src,
                            hir::Builder&     b,
                            ir::SourceLoc     l,
                            ir::WriteTime     when);

    // -- What the range of a `with` reads (StreamReads.cpp) --

    // Set while a range is evaluated.
    struct RangeScope {
        const StreamItem*           item = nullptr; // whose range it is
        std::span<const StreamItem> items{};
        const Expression*           current = nullptr; // the place that range_place is asked for
        std::optional<ObjectCopies> copies{};
    };

    struct SelectPath;
    struct Overlap;

    void find_range_uses(std::span<StreamItem> before, StreamItem& item);

    void begin_range(StreamItem& item, hir::Builder& b, ir::SourceLoc l);

    std::optional<TempCell> changed_in_range(size_t operand) const;

    void warn_range_calls(std::span<const StreamItem> items);

    std::optional<ir::Place> range_place(const Expression& e, Access access, hir::Builder& b);

    ir::Index container_size_of(const Expression& e, ir::Place live, hir::Builder& b, ir::SourceLoc l);
    ir::Index container_size_of(const Expression& e, hir::Builder& b, ir::SourceLoc l);

    std::optional<ir::Index> resized(ir::Place                   live,
                                     std::span<const size_t>     which,
                                     std::span<const StreamItem> items,
                                     hir::Builder&               b,
                                     ir::SourceLoc               l);

    static SelectPath select_path(ir::Place p, const hir::Builder& b);

    static ir::Place select_along(const SelectPath& path,
                                  size_t            from,
                                  size_t            to,
                                  ir::Place         base,
                                  hir::Builder&     b,
                                  ir::SourceLoc     l);

    std::optional<ir::Index> same_entry(ir::Place x, ir::Place y, hir::Builder& b, ir::SourceLoc l);

    bool is_ref_local(ir::Place variable, const hir::Builder& b) const;

    ir::Ref type_of_place(ir::Place p, const hir::Builder& b) const;

    void follow_selects(const SelectPath&     read,
                        Overlap               from,
                        bool                  several,
                        std::vector<Overlap>& out,
                        hir::Builder&         b,
                        ir::SourceLoc         l);

    void find_overlaps(const SelectPath&     read,
                       Overlap               from,
                       bool                  several,
                       std::vector<Overlap>& out,
                       hir::Builder&         b,
                       ir::SourceLoc         l);

    bool same_shape(ir::Ref a, ir::Ref b) const;

    ir::Index same_place(ir::Place x, ir::Place y, hir::Builder& b, ir::SourceLoc l);

    ir::Index position_in(ir::Ref array, ir::Index at, hir::Builder& b, ir::SourceLoc l);

    bool type_holds(ir::Ref type, ir::Ref part) const;

    template<typename Use>
    void emit_where_held(ir::Place ref, ir::Place array, hir::Builder& b, ir::SourceLoc l, const Use& use);

    template<typename Use>
    void find_ref_inside(ir::Place     ref,
                         ir::Place     live,
                         ir::Place     mirror,
                         ir::Ref       type,
                         hir::Builder& b,
                         ir::SourceLoc l,
                         const Use&    use);

    ir::Place range_value_element(const StreamItem& item, ir::Index number, hir::Builder& b, ir::SourceLoc l);

    ir::Place unpacked_place(ir::Place                   live,
                             std::span<const size_t>     which,
                             std::span<const StreamItem> items,
                             hir::Builder&               b,
                             ir::SourceLoc               l);

    bool check_stream_target(const StreamingConcatenationExpression& sc,
                             std::span<const StreamItem>             items,
                             const StreamShape&                      given);

    void unpack_value(ir::Index                               all,
                      std::span<StreamItem>                   items,
                      const StreamingConcatenationExpression& sc,
                      hir::Builder&                           b,
                      ir::SourceLoc                           l,
                      ir::WriteTime                           when);

    void unpack_buffer(std::span<StreamItem>                   items,
                       const StreamingConcatenationExpression& sc,
                       const StreamShape&                      given,
                       bool                                    four,
                       hir::Builder&                           b,
                       ir::SourceLoc                           l,
                       ir::WriteTime                           when);

    void unpack_stream(const AssignTarget::Stream& target,
                       const StreamOperand&        source,
                       const StreamShape&          given,
                       hir::Builder&               b,
                       ir::SourceLoc               l,
                       ir::WriteTime               when);

    void unpack_expression(const Expression&                       rhs_expr,
                           std::span<StreamItem>                   items,
                           const StreamingConcatenationExpression& sc,
                           hir::Builder&                           b,
                           ir::SourceLoc                           l,
                           ir::WriteTime                           when,
                           const TimingControl*                    wait = nullptr);

    void store_stream_target(const StreamingConcatenationExpression& sc,
                             const Expression&                       rhs_expr,
                             hir::Builder&                           b,
                             ir::SourceLoc                           l,
                             ir::WriteTime                           when = {},
                             const TimingControl*                    wait = nullptr);

    std::array<ir::Place, 2> hold_stream(bool four_state, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_converted(const Expression&       operand,
                              const slang::ast::Type& to,
                              bool                    sign_extend,
                              hir::Builder&           b,
                              ir::SourceLoc           l);
    ir::Index convert_lowered(ir::Index               v,
                              const Expression&       operand,
                              const slang::ast::Type& to,
                              bool                    sign_extend,
                              hir::Builder&           b,
                              ir::SourceLoc           l);

    // The value of `expr`. An integral expression is in the domain of its slang
    // type (LRM 6.3.1), whichever domain its lowering found it in: a system
    // function's result or a builtin method's return value is the usual case.
    ir::Index lower_expr(const Expression& expr, hir::Builder& b);
    ir::Index lower_expr_value(const Expression& expr, hir::Builder& b);

    ir::Index lower_unary(const UnaryExpression& u, hir::Builder& b);

    ir::Index lower_short_circuit(const BinaryExpression& bin, hir::Builder& b);

    ir::Index lower_lazy_conditional(const ConditionalExpression& c, ir::Index pred, hir::Builder& b);

    // `pred ? a : bb` over evaluated arms of type `type` (LRM 11.4.11).
    ir::Index select_arms(const slang::ast::Type& type,
                          ir::Index               pred,
                          ir::Index               a,
                          ir::Index               bb,
                          hir::Builder&           b,
                          ir::SourceLoc           l);

    ir::Index real_zero(const Expression& operand, hir::Builder& b, ir::SourceLoc l);

    ir::Index lower_real_binary(const BinaryExpression& bin, ir::Index lhs, ir::Index rhs, hir::Builder& b);

    ir::Index lower_real_int_cmp(hir::Inst::Tag tag,
                                 ir::Index      fv,
                                 ir::Ref        fty,
                                 ir::Index      iv,
                                 bool           int_signed,
                                 hir::Builder&  b,
                                 ir::SourceLoc  l);

    ir::Index lower_binary(const BinaryExpression& bin, hir::Builder& b);

    ir::Index inside_leaf_eq(ir::Index               sel,
                             ir::Index               val,
                             const slang::ast::Type& vt,
                             ir::Ref                 ty,
                             bool                    real,
                             hir::Builder&           b,
                             ir::SourceLoc           l);

    ir::Index inside_fixed_array_pred(ir::Place               base,
                                      const slang::ast::Type& arr,
                                      ir::Index               sel,
                                      ir::Ref                 ty,
                                      bool                    real,
                                      hir::Builder&           b,
                                      ir::SourceLoc           l);

    ir::Index inside_container_pred(const Expression& m,
                                    ir::Index         sel,
                                    ir::Ref           ty,
                                    bool              real,
                                    hir::Builder&     b,
                                    ir::SourceLoc     l);

    ir::Index lower_inside(const InsideExpression& e, hir::Builder& b);

    ir::Place lower_range_select(const RangeSelectExpression& rs, ir::Place base, hir::Builder& b, ir::SourceLoc l);

    static bool is_indexed_array_slice(const Expression& e);

    static bool is_dynarr_slice(const Expression& e);

    static bool is_positional_array_slice(const Expression& e);

    void guard_indexed_array_slice(const RangeSelectExpression& rs);

    ir::Index elem_coord_const(const ir::Type& t, uint32_t pos, hir::Builder& b, ir::SourceLoc l);

    void emit_indexed_slice_copy(const RangeSelectExpression& rs,
                                 ir::Place                    other,
                                 bool                         into_slice,
                                 hir::Builder&                b,
                                 ir::SourceLoc                l,
                                 ir::WriteTime                when = {});

    ir::Place materialize_indexed_slice(const RangeSelectExpression& rs, hir::Builder& b, ir::SourceLoc l);

    Checked<ir::Place> lower_array_operand(const Expression& e, hir::Builder& b);

    Checked<ir::Place> lower_conversion_place(const Expression& expr, hir::Builder& b);

    std::optional<std::pair<int64_t, int64_t>> const_select(const Expression& select);
    // The lowest and highest index of `[left:right]`, `[left +: right]` or `[left -: right]`.
    static std::pair<int64_t, int64_t> selected_bounds(slang::ast::RangeSelectionKind kind,
                                                       int64_t                        left,
                                                       int64_t                        right);

    // The variable that an expression names, or a part of, seen through a modport (LRM 25.5). `symbol` is null
    // for any other expression.
    struct PlacePath {
        const slang::ast::Symbol*      symbol    = nullptr;
        bool                           interface = false;   // a member of what a virtual interface refers to
        const Expression*              handle    = nullptr; // what a property or such a member is reached through
        std::vector<const Expression*> selects{};           // from the variable on

        // A static property is a variable like any other.
        bool property() const {
            const auto* p = symbol->as_if<slang::ast::ClassPropertySymbol>();
            return p != nullptr && p->lifetime != slang::ast::VariableLifetime::Static;
        }
    };

    static PlacePath place_path(const Expression& e);

    static std::optional<HandleRef> owner_of(const PlacePath& path, const CalleeScope& scope);

    // Whether two parts of one variable have a part in common: no, certainly, or only the run can tell.
    enum class Common : uint8_t { None, Part, Unknown };

    Common common_part(const PlacePath& x, const PlacePath& y);

    bool can_hold(const Expression& whole, const Expression& part);

    // What two names have to share for may_overlap: OneVariable, or OneStorage, which a port can have
    // with its connection although they are two variables.
    enum class Sharing : uint8_t { OneVariable, OneStorage };

    bool may_overlap(const Expression& a, const Expression& b, Sharing sharing);

    ir::Place lower_packed_element_lvalue(const ElementSelectExpression& es,
                                          ir::Place                      base,
                                          hir::Builder&                  b,
                                          ir::SourceLoc                  l);

    uint32_t union_tag_bits(const slang::ast::Type& ct);

    ir::Index lower_tagged_union_set(const slang::ast::TaggedUnionExpression& tu, hir::Builder& b);

    void check_union_tag(const MemberAccessExpression& ma,
                         const FieldSymbol&            field,
                         ir::Place                     base,
                         Access                        access,
                         hir::Builder&                 b,
                         ir::SourceLoc                 l);

    ir::Index lower_pattern(const slang::ast::Pattern& pat,
                            ir::Index                  subject,
                            const slang::ast::Type&    sty,
                            hir::Inst::Tag             cmp,
                            hir::Builder&              b,
                            ir::SourceLoc              l);

    static hir::Inst::Tag pattern_cmp(CaseStatementCondition cond);

    // One `&&&` step of a cond_predicate (LRM 12.4 / 12.6): `acc &&& next`.
    // Conjuncts are evaluated left to right and stop at the first false one,
    // the short-circuit `&&` has (lower_short_circuit): `next` is lowered only
    // in a SelectLazy branch taken unless `acc` is a definite 0, so a guard such
    // as `h != null &&& h.x` never dereferences a null `h`. An x/z `acc` does
    // not decide the result, so `next` still runs and the 3-valued Land merges
    // the two. A pattern conjunct binds its variables by slot stores, so a
    // binding made inside the branch runs only when its conjunct is reached and
    // is still visible to later conjuncts and to the guarded body.
    template<typename LowerNext>
    ir::Index lower_cond_and(ir::Index acc, LowerNext&& lower_next, hir::Builder& b, ir::SourceLoc l) {
        using T = hir::Inst::Tag;
        // Every conjunct predicate is 1 bit; case-equality against 0 is a
        // definite bit even for an x/z `acc`, so the backend branches on it.
        const ir::Index zero = b.constant(module_.pool.put_int(make_int_type(1, b.type_of(acc).four_state), 0), l);
        const ir::Index pred = b.unary(T::Lnot, b.binary(T::CaseEq, acc, zero, l), l);

        b.open_region();
        const ir::Index      combined    = b.binary(T::Land, acc, lower_next(), l);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        // The skipped branch's 0 has the domain of the combined value.
        const ir::Index dom = b.constant(module_.pool.put_int(make_int_type(1, b.type_of(combined).four_state), 0), l);
        const ir::ExtraSlice else_region = b.close_region();

        return b.select_lazy(pred, then_region, combined, else_region, dom, l);
    }

    // AND-reduce the predicates of a cond_predicate's conditions (LRM 12.4 /
    // 12.6), short-circuiting at the first false one (lower_cond_and): each
    // condition is either a plain boolean expression or an `expr matches
    // pattern`. Pattern variables bound by an earlier condition are visible to
    // later conditions (the `&&&` filter form) and the guarded body.
    // Templated over the Condition type: ConditionalStatement::Condition and
    // ConditionalExpression::Condition are distinct nested structs with the same
    // { expr, pattern } shape (the `if` and `?:` forms), so one body serves both.
    template<typename Cond>
    ir::Index lower_conditions(std::span<const Cond> conds, hir::Builder& b, ir::SourceLoc l) {
        const auto lower_one = [&](const Cond& cond) {
            if (cond.pattern != nullptr) {
                return lower_pattern(*cond.pattern,
                                     lower_expr(*cond.expr, b),
                                     cond.expr->type->getCanonicalType(),
                                     hir::Inst::Tag::CaseEq,
                                     b,
                                     l);
            }
            return lower_predicate(*cond.expr, b);
        };
        if (conds.empty()) {
            internal_error("internal: empty cond_predicate"); // slang guarantees at least one condition.
        }
        ir::Index acc = lower_one(conds.front());
        for (const auto& cond : conds.subspan(1)) {
            acc = lower_cond_and(acc, [&] { return lower_one(cond); }, b, l);
        }
        return acc;
    }

    void lower_pattern_case(const slang::ast::PatternCaseStatement& c, hir::Builder& b);

    ir::Index lower_pattern_item_pred(const slang::ast::PatternCaseStatement&            c,
                                      const slang::ast::PatternCaseStatement::ItemGroup& item,
                                      ir::Index                                          subject,
                                      hir::Builder&                                      b,
                                      ir::SourceLoc                                      l);

    void lower_pattern_case_item(const slang::ast::PatternCaseStatement& c,
                                 size_t                                  k,
                                 ir::Index                               subject,
                                 hir::Builder&                           b);

    void lower_pattern_case_checked(const slang::ast::PatternCaseStatement& c, ir::Index subject, hir::Builder& b);

    void dispatch_pattern_preds(const slang::ast::PatternCaseStatement& c,
                                size_t                                  k,
                                const std::vector<ir::Index>&           preds,
                                bool                                    no_match_report,
                                const std::string&                      banner,
                                ir::SourceLoc                           rloc,
                                hir::Builder&                           b);

    ir::Place lower_member_lvalue(const MemberAccessExpression& ma, hir::Builder& b, ir::SourceLoc l, Access access);

    ir::Place lower_lvalue(const Expression& expr, hir::Builder& b, Access access);

    uint64_t const_uint(const Expression& e, std::string_view what);

    // The one place Clotho asks slang to evaluate an expression. A bad value when
    // `e` is not constant, or when `mode` forbids folding it. The overload without
    // a context evaluates against the current scope; a caller folding many
    // expressions in one scope passes its own.
    slang::ConstantValue fold_const(const Expression& e, Fold mode);

    slang::ConstantValue fold_const(const Expression& e, Fold mode, const slang::ast::ASTContext& astCtx);

    std::optional<int32_t> try_const_int(const Expression& e, Fold mode = Fold::Runtime);

    // -- Packed-select index normalization --
    //
    // The IR models every packed type as [width-1:0] (make_int_type), so a
    // select index written against the declared range ([0:7], [15:8],
    // [-1:-8], ...) must be translated to a zero-based LSB offset before
    // BitSelect / PartSelect / DynPartSelect (LRM 11.5): a little-endian
    // range [l:r] maps index i to i - r, a big-endian range to r - i.

    static slang::ConstantRange packed_range_of(const Expression& value);

    ir::Index lower_packed_offset(const Expression&    idx,
                                  slang::ConstantRange range,
                                  int32_t              bias,
                                  hir::Builder&        b,
                                  ir::SourceLoc        l,
                                  uint32_t             stride = 1);

    // The same offset for an index whose arithmetic a 32-bit offset could wrap.
    ir::Index lower_wide_packed_offset(const Expression& idx,
                                       bool              descending,
                                       int64_t           adj,
                                       hir::Builder&     b,
                                       uint32_t          stride);

    ir::Index packed_bit_index(const ElementSelectExpression& es, hir::Builder& b, ir::SourceLoc l);

    // -- Functions --
    //
    // A function lowers to its own ir::Function (a real callable), not inlined.
    // Its body references parameters via Arg (copied into a Local at entry so the
    // body may mutate them), function-frame storage via Local, and module signals
    // via Signal; every path ends in a Ret. The backend emits one LLVM function
    // per ir::Function and calls it at each `call` site, so recursion and
    // `automatic` lifetime come from ordinary stack frames.

    // Build-time state for the function currently being lowered. Local indices are
    // handed out densely as formals / the return variable / body locals are seen;
    // `local_types` (parallel to the indices) becomes the Function's frame layout.
    struct FnCtx {
        // Value symbol -> frame Local index (automatic-lifetime locals only).
        ankerl::unordered_dense::map<const ValueSymbol*, uint32_t> localmap;
        // Storage type per Local index.
        std::vector<ir::Ref> local_types;
        // The return slot's Local index / type (valid iff has_ret_local): the
        // frame cell a `return` hands the caller its value through. For an
        // automatic function it is also the implicit return variable (LRM 13.4.1).
        // For a static one the implicit variable is ret_static instead and this
        // cell is only scratch, made on first use (ret_var_ref).
        uint32_t ret_local       = 0;
        ir::Ref  ret_type        = ir::Ref::Invalid;
        bool     has_ret_local   = false;
        bool     ret_local_ready = false;
        // The implicit return variable of a STATIC function: persistent
        // module-signal storage shared by every call (LRM 13.4.2). Unset for an
        // automatic function.
        std::optional<ir::Signal> ret_static;
        // Name qualifier (e.g. "f.") prepended to a static local's signal name so
        // same-named statics in different functions stay distinct.
        std::string name_prefix;
        // %m of a synthetic body that is not a scope of its own -- a fork child, a
        // $strobe or $monitor print, an assertion action block, a randsequence
        // production -- is that of the statement that created it (LRM 21.2.1.5:
        // the scope that invokes the task). Unset for a subroutine, whose own
        // name is part of its %m. Kept in the form hier_name gives, so the body
        // reads the creating instance's path at run time like the statement did.
        std::optional<ScopeName> invoking_scope;
        // True while lowering a task body (a coroutine): unlike a function, timing
        // controls and $time are allowed.
        bool is_task = false;
        // The formals of a static subroutine that a whole-design dump shows, each
        // with the signal that holds the value it dumps (declare_static_formal), in
        // formal order. The formal itself stays in its frame Local; the signal is
        // brought up to date by sync_formal_mirrors.
        std::vector<std::pair<const FormalArgumentSymbol*, ir::Signal>> formal_mirrors;
        // The subroutine this body belongs to, or null for a synthetic body (a fork
        // child, an action block, a print thunk). Read by hier_name for the classes a
        // method's %m passes through.
        const SubroutineSymbol* sym = nullptr;
        // The `disable` target id of the task this body is, or is a fork child of,
        // when some `disable` names that task. A fork child is an activation of the
        // task's target (LRM 9.6.2), and lower_disable tests it to spot LRM 9.6.2
        // example 4: a task, or a child it forked, naming the task as the target.
        uint32_t disable_target = ir::kNoDisableTarget;
        // Class method context (valid iff has_this): `this` is spliced as frame
        // Local 0, `this_class` is its Kind::Class handle type. A bare property
        // reference inside the body roots at this handle (value_lvalue -> this_handle).
        bool     has_this   = false;
        uint32_t this_local = 0;
        ir::Ref  this_class = ir::Ref::Invalid;
        // slang's own symbol for `this` (SubroutineSymbol::thisVar). It is an ordinary
        // automatic of this frame, which is what lets a fork child capture it; every
        // reader of the handle goes through this_handle so a BOXED `this` is read out
        // of its box rather than out of Local 0.
        const ValueSymbol* this_var = nullptr;
        // Captured automatics that live in a GC box rather than in the frame, so a
        // fork child can share them after this activation is gone (LRM 9.3.2,
        // docs/design/processes.md). Consulted by value_lvalue BEFORE localmap: a
        // boxed formal keeps its localmap entry, the ABI's copy-in slot, but every
        // access goes through the box.
        struct Boxed {
            uint32_t local; // frame Local holding the box handle
            ir::Ref  cls;   // the box's one-field synthetic class
        };
        ankerl::unordered_dense::map<const ValueSymbol*, Boxed> boxed;
        // Every symbol a fork child in this body references (BoxCandidateScan). An
        // automatic of this body found here is boxed where it is declared
        // (box_if_captured).
        ankerl::unordered_dense::set<const ValueSymbol*> fork_refs;
        // Boxed storage that is also read out of its frame Local: an `output` /
        // `inout` formal, which the backend copies out of the Local at return (LRM
        // 13.5), and the implicit return variable (LRM 13.4.1), which a bare
        // `return;` and the end of the body return. sync_capture_boxes copies each
        // box back into its Local before every exit that returns to the caller.
        std::vector<const ValueSymbol*> box_copy_back;
        const ValueSymbol*              boxed_return_var = nullptr;
        // Set while lowering a randsequence production body (LRM 18.17). The two
        // synthesized `output` formals: `$abort`, which a `break` with no enclosing
        // loop raises and every caller tests (18.17.6), and `$result`, which a
        // non-void production's `return expr` writes (18.17.7). See
        // docs/design/randsequence.md.
        bool     in_randseq         = false;
        uint32_t randseq_abort      = 0;
        bool     randseq_has_result = false;
        uint32_t randseq_result     = 0;
        ir::Ref  randseq_result_ty  = ir::Ref::Invalid;
        // Inside a `rand join` operand's `step` body only (LRM 18.17.5): the output
        // formal that reports "this production returned", so the driver stops
        // advancing it. `return` in a plain production body just ends the function;
        // in a step body it also has to end the production's remaining units.
        bool     randseq_has_stop = false;
        uint32_t randseq_stop     = 0;
    };

    // Inner storage type -> its capture-box class (box_class_type). Keyed
    // separately for the notified variant: a box whose symbol some `wait` reads
    // carries a hidden `$chg.$capture` event field (its change notifier), and the
    // two layouts must not share a Ref. The field names are not legal SV
    // identifiers, so they cannot collide with a property.
    static constexpr std::string_view                          kCaptureBoxField = "$capture";
    static constexpr std::string_view                          kCaptureBoxChg   = "$chg.$capture";
    ankerl::unordered_dense::map<ir::Ref, ir::Ref>             box_class_;
    ankerl::unordered_dense::map<ir::Ref, ir::Ref>             box_class_notified_;
    ankerl::unordered_dense::set<uint32_t>                     notified_box_refs_;

    // The box of a captured automatic of a PROCESS body, where there is no frame to
    // hold the handle (an initial/always block's own variables are design state, not
    // frame locals -- docs/design/garbage-collection.md 5.4). Keyed by the declared
    // symbol; in a subroutine the home is a frame slot and FnCtx::boxed carries it
    // instead. Consulted by value_lvalue after the frame path, which is why a fork
    // CHILD -- which has a frame of its own and receives the handle as a formal --
    // resolves through its own `boxed` entry rather than through this map.
    struct ProcForkBox {
        ir::Signal sig; // design-state signal holding the box handle
        ir::Ref    cls; // the box's one-field synthetic class
    };
    ankerl::unordered_dense::map<const ValueSymbol*, ProcForkBox> proc_fork_boxes_;
    // FnCtx::fork_refs for the procedural block being lowered, which has no FnCtx.
    ankerl::unordered_dense::set<const ValueSymbol*> proc_fork_refs_;

    ir::Ref box_class_type(ir::Ref inner);

    ir::Ref box_class_type_notified(ir::Ref inner, bool container);

    ir::Ref box_class_impl(ir::Ref inner, bool notified, bool container);

    ir::Ref box_class_for(const ValueSymbol& vs, ir::Ref inner);

    bool box_is_notified(ir::Ref cls) const;

    ir::Place box_field_lvalue(ir::Index handle, ir::Ref cls, hir::Builder& b, ir::SourceLoc l);

    ir::Place boxed_lvalue(const FnCtx::Boxed& bx, hir::Builder& b, ir::SourceLoc l);

    bool is_boxed_symbol(const ValueSymbol& vs) const;

    ir::Index boxed_notifier_handle(const ValueSymbol& vs, hir::Builder& b, ir::SourceLoc l);

    ir::Index this_handle(hir::Builder& b, ir::SourceLoc l);

    void install_capture_boxes(const SubroutineSymbol& sub, const Statement& body, hir::Builder& b);

    void box_one_capture(const ValueSymbol& vs, hir::Builder& b, ir::SourceLoc l);

    void box_formal_capture(const FormalArgumentSymbol& fa, hir::Builder& b, ir::SourceLoc l);

    [[noreturn]] void refuse_ref_capture(const FormalArgumentSymbol& fa);

    void sync_capture_boxes(hir::Builder& b, ir::SourceLoc l, bool with_return_var);

    void box_if_captured(const VariableSymbol& vs, bool force_frame, hir::Builder& b);

    void emit_decl_box(const VariableSymbol& vs, hir::Builder& b, ir::SourceLoc l);

    ir::Index capture_handle(const ValueSymbol& vs, hir::Builder& b, ir::SourceLoc l);

    // The static-lifetime locals `sub` declares through declaration statements, in
    // source order: the variables lower_var_decl gives persistent storage (a `for`
    // loop's own variables are per-call and are not among them).
    static std::vector<const VariableSymbol*> static_locals_of(const SubroutineSymbol& sub);

    // The statics of an interface's subroutine, declared with the interface
    // instance instead of at the first call (`collect`: Collect, which registers
    // the signals), and initialized in the instance's own PreInit segment (Emit).
    void declare_interface_statics(const SubroutineSymbol& sub, bool collect);

    // The storage of a static local of a class method, made ahead of its body: by a
    // hierarchical name that reaches it first, and for an initialized one by the
    // class's time-zero pass (init_static_props_of).
    ir::Signal declare_method_static(const SubroutineSymbol& sub, const VariableSymbol& vs);

    // The signal a dump shows for each dumped formal (declare_static_formal).
    ankerl::unordered_dense::map<const FormalArgumentSymbol*, ir::Signal> formal_mirror_sigs_;

    // An object handle paired with the class type that selects its layout: what
    // `this` means (current_object). Defined here, ahead of the member-function
    // signatures that name it.
    struct ThisObject {
        ir::Index handle;
        ir::Ref   cls;
        // Whether a written `this` means it, as in a default argument value (LRM 8.11,
        // 13.5.3). A property initializer may not write `this`.
        bool names_this = false;
    };

    // The earlier formals that a default argument value reads, each with its argument in the
    // call being lowered: the value passed, or the storage that holds it (bind_earlier_args).
    // A call has one or two at most, and an empty one allocates nothing.
    using EarlierArgs = std::vector<std::pair<const ValueSymbol*, ir::Operand>>;

    // What the names of a default argument value mean where it is lowered, in the caller's
    // code (LRM 13.5.3): the object, and the earlier arguments of the call. The object is
    // that of a property initializer too. Its indices belong to the builder it was made
    // for, so whatever builds another body clears it as a whole.
    struct DefaultScope {
        std::optional<ThisObject> this_object;
        EarlierArgs               earlier_args;
        // The argument is evaluated in the range of a `with` that the call is in.
        RangeScope range;
        // Those of the unpack being lowered.
        std::optional<ObjectCopies> copies{};
    };

    // The queue handle / type `$` resolves against while lowering a queue's index or
    // range bounds (`q[$+1]`, `q[a:$]`, `q[0:$-1]` -- LRM 7.10.1, 7.10.4).
    // `$` there stands for the queue's last valid index (size - 1), a RUNTIME
    // value, unlike a fixed/packed array's `$` (its declared high bound, a
    // constant folded earlier by slang). Scoped by Restore, never assigned bare.
    struct QueueDollarCtx {
        ir::Place                src;
        ir::Ref                  qty;
        std::optional<ir::Index> count; // else the queue's size, read at the `$`
        // In the range of a streaming target, the expression for the queue: an operand before the range
        // can have given it another size.
        const Expression* in_range = nullptr;
    };

    // What a select `[a:b]`, `[p +: m]`, `[p -: m]` or `[i]` names (LRM 11.5.1) is computed here for
    // queue slices and streaming `with` ranges alike.
    //
    // One bound, evaluated: two bits wider than it is, and than an `int`, so that the sum or
    // difference of two does not wrap. It keeps its value by its own signedness (LRM 11.8.3), and an
    // x or z bit stays in it. `dollar` is the queue selected from, for `$`, when it is one.
    ir::Index lower_select_bound(const Expression&             bound,
                                 std::optional<QueueDollarCtx> dollar,
                                 hir::Builder&                 b,
                                 ir::SourceLoc                 l);

    // The last index of a range select minus its first as the array is written: `b - a` of `[a:b]`,
    // `a - b` when the array is `descending`, and `m - 1` of the indexed forms, which do not take
    // `p`. `left` and `right` are the bounds as written.
    ir::Index select_span(const RangeSelectExpression& rs,
                          bool                         descending,
                          ir::Index                    left,
                          ir::Index                    right,
                          hir::Builder&                b);

    // `a` and `b` of `[a:b]`, and the lowest and highest index of the indexed forms.
    std::pair<ir::Index, ir::Index> select_ends(const RangeSelectExpression& rs,
                                                ir::Index                    left,
                                                ir::Index                    right,
                                                hir::Builder&                b);

    // The ends of a slice of a queue, for a read and a load alike.
    std::pair<ir::Index, ir::Index> lower_queue_bounds(const RangeSelectExpression& rs,
                                                       const QueueDollarCtx&        queue,
                                                       hir::Builder&                b);

    std::pair<ir::Index, ir::Index> cut_to_queue(ir::Index     first,
                                                 ir::Index     count,
                                                 ir::Index     unknown,
                                                 ir::Place     queue,
                                                 hir::Builder& b,
                                                 ir::SourceLoc l);

    // Restore a saved piece of Lowerer state when the scope exits — on the throwing
    // path too. A lowering failure is an exception that `recover` catches per member
    // and then keeps going, so a restore written after a call that can fail is
    // skipped exactly when it matters: `fn_ctx_` would keep pointing at build_task's
    // dead stack frame, and the next member's value_lvalue would search its localmap
    // and segfault (ivtest pr224a). Anything saved across a fail-capable call belongs
    // in one of these.
    template <typename T>
    class Restore {
    public:
        // Save `slot` and install `next` for the scope's lifetime.
        Restore(T& slot, T next) : slot_(slot), saved_(std::move(slot)) { slot_ = std::move(next); }
        // Save `slot` for callees that overwrite it in place (the time scale).
        explicit Restore(T& slot) : slot_(slot), saved_(slot) {}
        ~Restore() { slot_ = std::move(saved_); }
        Restore(const Restore&)            = delete;
        Restore& operator=(const Restore&) = delete;

    private:
        T& slot_;
        T  saved_;
    };

    // One entry of the named-block stack `disable` resolves against (declared in
    // full further down, next to the statement lowering that pushes it).
    struct OpenBlock;

    // The state every subroutine / action / fork-child body swaps: its own frame
    // context, a fresh named-block stack (a `disable` inside the body may only name
    // blocks the body itself opened), no procedure root — a body is built at its
    // first call site, whose enclosing procedure is not its own, so the 16.4.4
    // outermost-scope question has no answer here — a loop nesting depth of zero,
    // since a `break` in this body cannot bind to a loop outside it, and no deferred
    // assertions of its own to flush: a body that waits is a flush point of the
    // PROCESS that called it, which the body cannot name (see lower_task_call).
    // It also restores `cur_range_`, so a refusal the caller raises after the body is
    // lowered points at the caller's construct, not at the body's last one.
    class FnScope {
    public:
        FnScope(Lowerer& l, FnCtx* ctx)
          : ctx_(l.fn_ctx_, ctx)
          , blocks_(l.named_blocks_, {})
          , root_(l.proc_root_block_, nullptr)
          , loop_(l.loop_, {})
          , defers_(l.proc_defers_, false)
          , flushes_(l.proc_flushes_, false)
          , range_(l.cur_range_) {}

    private:
        Restore<FnCtx*>                 ctx_;
        Restore<std::vector<OpenBlock>> blocks_;
        Restore<const Symbol*>          root_;
        Restore<LoopState>              loop_;
        Restore<bool>                   defers_;
        Restore<bool>                   flushes_;
        Restore<slang::SourceRange>     range_;
    };

    // The names and time scale of the scope that declares a body being built, which
    // are not those of whatever scope reached it (LRM 3.14.2.3).
    class DeclScope {
    public:
        DeclScope(Lowerer& l, const Scope* decl)
          : scope_(l.scope_, decl)
          , mul_(l.time_mul_)
          , prec_(l.prec_over_tick_) {
            if (l.tick_fs_ != 0 && decl != nullptr) {
                l.apply_time_scale(*decl);
            }
        }

    private:
        Restore<const Scope*> scope_;
        Restore<uint64_t>     mul_;
        Restore<uint64_t>     prec_;
    };

    // The context of a synthesized method of the class `cls` (LRM 8.11): formal k is
    // Local k, `this` the first, and no other body's object or frame is visible.
    struct MethodFrame {
        MethodFrame(Lowerer& l, ir::Ref cls, std::initializer_list<ir::Ref> formals)
          : param_types{ cls }
          , no_default(l.default_scope_, {})
          , fn_scope(l, &ctx) {
            param_types.insert(param_types.end(), formals);
            ctx.local_types = param_types;
            ctx.has_this    = true;
            ctx.this_class  = cls;
        }

        std::vector<ir::Ref>                param_types;
        FnCtx                               ctx;
        Restore<DefaultScope>               no_default;
        FnScope                             fn_scope;
    };

    // The PreInit segment of the instance that declares a static, while the
    // lowering that declares it runs somewhere else. A subroutine body is built at
    // its first call site, which can be in another instance (`a.f()`), and a static
    // class property at its first access or at the end of the top; the open segment
    // belongs to whoever is being lowered, so the declaration initializer would
    // become code of that instance's unit and store into a neighbour's storage.
    // While one of these is alive and `home` is not the instance being lowered,
    // preinit_ is a segment of its own, which `commit` closes into a PreInit
    // process of `home` -- ahead of the caller's open segment, so the initializer
    // still runs before whatever first reads the static. Without `commit` (the
    // lowering failed) the segment is dropped. Inactive, and the open segment kept,
    // for a declaration of the instance being lowered and for one of no instance.
    class HomePreInit {
    public:
        HomePreInit(Lowerer& l, const std::optional<Home>& home);
        ~HomePreInit();
        HomePreInit(const HomePreInit&)            = delete;
        HomePreInit& operator=(const HomePreInit&) = delete;
        void commit();

    private:
        Lowerer&                   l_;
        uint32_t                   home_   = ir::Process::no_scope;
        bool                       active_ = false;
        // The caller's open segment, set aside while the home's is open.
        std::optional<hir::Builder> saved_;
    };

    uint32_t fn_local(const ValueSymbol& vs);

    std::string subroutine_static_prefix(const std::optional<Home>& home, const Scope* scope);

    ir::Signal declare_static_local(const ValueSymbol& vs);

    // The signal mirroring formal `fa` of the static subroutine `sub`, or nullopt
    // when neither a dump (static_formal_dumped) nor `force_mirror` (for a `force`
    // or procedural `assign` re-eval process, LRM 10.6.2, 13.3.1) requires one.
    std::optional<ir::Signal> declare_static_formal(const SubroutineSymbol&     sub,
                                                    const FormalArgumentSymbol& fa,
                                                    bool                        force_mirror = false);

    // Whether `fa`, a formal of `sub`, can be mirrored into a static signal.
    bool static_formal_mirrorable(const SubroutineSymbol& sub, const FormalArgumentSymbol& fa);

    // Whether a whole-design dump shows `fa`, a formal of `sub` (LRM 13.3.2,
    // 13.4.2: the formals of a static subroutine are static variables).
    bool static_formal_dumped(const SubroutineSymbol& sub, const FormalArgumentSymbol& fa);
    // Whether a static function's implicit return variable gets static storage
    // only so the design's dump lists it (LRM 13.4.1, 13.4.2, 21.7.1.2).
    bool static_return_dumped(const SubroutineSymbol& sub);

    // Copy each dumped formal's value into its signal, so a dump sampled while the
    // body is parked, or after it returned, sees what the body last wrote.
    void sync_formal_mirrors(hir::Builder& b, ir::SourceLoc l);

    ir::Signal declare_static_return(const SubroutineSymbol& sub);

    ir::Signal declare_static_prop(const slang::ast::ClassPropertySymbol& prop);

    // Lower the declaration initializer of `sym`, a static class property or a static local,
    // unless that is done: an initializer runs exactly once (LRM 6.21). `sig` is its signal.
    // Declaring a static only makes its storage, which registration needs too (a port
    // connected to it, a `force` of it). What names a class property or a static local of a
    // method gets the signal from signal_of, which calls this, so that the initializer runs
    // ahead of the use. Any other static local is initialized when its declaration is lowered,
    // or with the interface instance that has the subroutine.
    void ensure_static_init(const ValueSymbol& sym, ir::Signal sig);
    void lower_static_init(const ValueSymbol& sym, ir::Signal sig);
    void lower_static_prop_init(const slang::ast::ClassPropertySymbol& prop, ir::Signal sig);

    bool is_static_local(const VariableSymbol& vs, bool force_frame) const;

    void declare_storage(const VariableSymbol& vs, bool force_frame);

    ir::Place value_lvalue(const ValueSymbol& vs, hir::Builder& b, ir::SourceLoc l);

    ir::Place agg_return_operand(const Expression& src, hir::Builder& b, ir::SourceLoc l);

    void lower_break(const Statement& stmt, hir::Builder& b);

    void lower_return(const ReturnStatement& r, hir::Builder& b);

    static bool is_global_subroutine(const SubroutineSymbol& sub);

    static bool is_global_scope(const Scope* scope);

    static std::optional<ir::DpiCType> dpi_ctype(const slang::ast::Type& type);
    static bool                        is_dpi_result_type(const slang::ast::Type& type);
    static bool                        is_dpi_aggregate_type(const slang::ast::Type& type);

    void build_dpi_import(const SubroutineSymbol& sub, ir::FunctionId id);

    void build_dpi_open_array_arg(const slang::ast::DPIOpenArrayType& oa,
                                  ir::ArgDir                          dir,
                                  std::vector<ir::Ref>&               param_types,
                                  std::vector<ir::ArgDir>&            arg_dirs,
                                  std::vector<ir::DpiCType>&          arg_cts,
                                  std::vector<ir::DpiCType>&          arg_elem_cts);

    // The scope a DPI subroutine declared in `scope` belongs to (LRM 35.5.3, H.9.2:
    // the subroutine's fully qualified name minus its own), spelled as
    // ir::Function::dpi_scope spells it: free of the instance that holds it.
    static std::string dpi_scope_text(const Scope& scope);

    // One `export "DPI-C"` directive found in a scope: the subroutine it names, the
    // c_identifier it exports it as, and where the directive gives that name.
    struct DpiExportDecl {
        const SubroutineSymbol* sub;
        std::string             cid;
        slang::SourceRange      range;
    };

    // The export directives of `scope`, resolved to the subroutines they name. slang
    // resolves them too (Compilation::getDPIExports) but keeps one per c_identifier,
    // and only for the scopes it elaborates, which leaves out every instance whose
    // body duplicates an earlier one: a c_identifier exported from several scopes
    // (LRM 35.4) would arrive as its first scope alone. The directive is not a member
    // of the scope, so it is read from the syntax slang built the scope from.
    static void scan_dpi_exports(const Scope& scope, std::vector<DpiExportDecl>& out);

    // The directives of every scope this Lowerer walked, noted by lower_members as it
    // meets each scope and consumed by collect_dpi_exports.
    std::vector<DpiExportDecl> dpi_export_decls_;

    // Collect `export "DPI-C"` directives (LRM 35.5 / 35.8): for each, force-lower
    // the SV subroutine and record a DpiExport so the backend emits its C-callable
    // thunk. Scope: functions AND tasks; input/output/inout
    // scalar / chandle / real / packed-vector args; input string args;
    // scalar/chandle/real/void return. LRM 35.8 puts a task under exactly 35.7's
    // argument rules, so every guard below applies to one unchanged. Deferred
    // (loud-fail): string return (returned-char* lifetime), output/inout string,
    // open-array/unpacked args. Public: called by lower_compilation.
    //
    // Every top has its own Lowerer that only knows its own symbols, and instance
    // binding is baked into the lowered body (the backend addresses each signal
    // absolutely off that instance's own state global). So an export must be
    // collected by the Lowerer of the top containing it: the directives of the scopes
    // this Lowerer walked are its own, and `collect_globals` — true on exactly one
    // call — adds the $unit/package exports, which have no instance multiplicity
    // (LRM 6.8) and lower once through the shared globals Lowerer function_id
    // delegates to. A design with no elaborated top module at all (e.g. an
    // interface-only file bound into a package, LRM 23.4 -- a real shape, not a
    // degenerate one: uvm-examples/apb_protocol_monitor pairs uvm_pkg.sv with a
    // single top-less interface) still has $unit/package exports to collect, and the
    // caller collects them once through the globals Lowerer, since there is no
    // "first top" to piggyback the one-time collection on.
    //
    // One c_identifier may be exported from several scopes (LRM 35.4): each scope's
    // directive becomes a DpiExport of its own and the backend makes one thunk that
    // dispatches on the current scope (docs/design/dpi-c.md, "Scopes").
public:
    void collect_dpi_exports(const slang::ast::Compilation& comp, bool collect_globals);

    // The system functions whose first argument is taken as bits, those of an object included (LRM 20.6.2, 20.9).
    static bool takes_bits(std::string_view name) {
        return name == "$bits" || is_pure_bitvec_sysfn(name);
    }

    // Whether evaluating `e`, a stream or a conversion, always gives its bits. Taking those of an object or of a
    // `with` range can report an error or end the run, and so can a cast between sizes that only the run knows.
    static bool bits_always_there(const Expression& e);

    // Whether a stream of a value of the type takes the members of an object.
    static bool streams_objects(const slang::ast::Type& t) {
        return stream_shape(t).objects;
    }

    // Whether it takes nothing else, as of a handle or an array of handles.
    static bool streams_only_objects(const slang::ast::Type& t) {
        const StreamShape shape = stream_shape(t);
        return shape.objects && !shape.written;
    }

private:
    void apply_time_scale(const Scope& scope);

    // The slot in Module::vif_methods of `sub`, a subroutine of the interface type a
    // handle names.
    uint32_t vif_method(const CallExpression& call, const SubroutineSymbol& sub);

    // Lowers `inst`'s own body of method `method`, as a direct call of it would.
    // False when the body could not be lowered; the diagnostic says why.
    bool build_vif_target(uint32_t method, const VifInstance& inst);

    // Register the unit an instance body, package or compilation unit declares
    // (UnitOwners).
    void own_scope(const slang::ast::Scope& scope, ir::Owner owner);
    // Record the specialization `inst` elaborates (UnitOwners::Spec), from
    // Collect, once its scope is numbered and before it joins its parent.
    void note_specialization(const slang::ast::InstanceSymbol& inst, uint32_t scope);
    // The unit a symbol declared in `scope` belongs to: the nearest enclosing
    // registered scope's, else the glue unit's.
    ir::Owner owner_in(const slang::ast::Scope* scope) const;
    static std::string class_unit_name(const slang::ast::ClassType& cls);
    // Makes `scope` a unit of its own, without instances.
    ir::Owner own_static(const slang::ast::Scope& scope, std::string name) const;
    // The instance body of the unit a symbol declared in `scope` belongs to, when
    // that unit is an instance's: the frame its members' names are relative to
    // (unit_path). Null for a package's or `$unit`'s unit and the glue unit, whose
    // members are named from the root.
    const slang::ast::Scope* owner_frame(const slang::ast::Scope* scope) const;
    // `decl`'s path relative to the unit declaring it (unit_path): the name another
    // unit imports it by.
    std::string import_name(const slang::ast::Symbol& decl) const;
    // Attribute function `id` to the unit declaring `decl`, importable as
    // `decl`'s path relative to that unit followed by `suffix`.
    void own_function(ir::FunctionId id, const slang::ast::Symbol& decl, std::string_view suffix = {});
    // Attribute function `id` to `owner`, importable as `name`.
    void record_function(ir::FunctionId id, ir::Owner owner, std::string name);
    // Attribute covergroup type `idx` (Module::cover_types) to the unit declaring
    // `decl`, importable as `decl`'s path relative to that unit.
    void own_cover_type(uint32_t idx, const slang::ast::Symbol& decl);
    // `name` as an import name no other of its table (`table` tags it: "" for
    // functions) names in the unit `owner` is: the nth repeat takes `#n`.
    std::string unique_import_name(ir::Owner owner, std::string name, std::string_view table);
    // Attribute an unscoped signal to a unit (UnitOwners).
    void own_signal(ir::Signal sig, ir::Owner owner);

    // Append a process to the module, attributing a scope-less one to the unit
    // of the top this Lowerer lowers (UnitOwners).
    void add_process(ir::Process p);

    ir::FunctionId function_id(const SubroutineSymbol& sub);

    // `function_id` for a subroutine another top calls: the id every Lowerer shares.
    ir::FunctionId foreign_function_id(const SubroutineSymbol& sub, ForeignCalls::Fn& fn);

    // Build what other tops call that this top declares and nothing here called.
    void build_foreign_subroutines(const InstanceSymbol& top);

    // The return type `sub`'s function is reserved with: void for a task and a void
    // function, else its lowered return type.
    ir::Ref subroutine_return_type(const SubroutineSymbol& sub);

    void build_reserved_body(const SubroutineSymbol& sub, ir::FunctionId id);

    bool has_pending_bodies() const;

    void drain_pending_bodies();

    static bool is_vif_call(const CallExpression& call);

    static ir::ArgDir to_arg_dir(slang::ast::ArgumentDirection dir);

    // The interface body that declares `sub`, directly or in a generate block (LRM 25.7),
    // or null. A call through a handle reaches exactly these (LRM 25.9).
    static const slang::ast::InstanceBodySymbol* interface_of(const SubroutineSymbol& sub);

    void splice_this(const SubroutineSymbol&  sub,
                     std::vector<ir::Ref>&    param_types,
                     std::vector<ir::ArgDir>& arg_dirs);

    ir::Place class_member_lvalue(ir::Index                 handle_val,
                                  const slang::ast::Symbol& prop,
                                  ir::Ref                   class_ref,
                                  hir::Builder&             b,
                                  ir::SourceLoc             l,
                                  ir::SourceSpan            handle_span = {});

    bool may_stub(const SubroutineSymbol& sub) const;

    bool stub_eligible(const SubroutineSymbol& sub, ErrorReason reason) const;

    void emit_unsupported_body_stub(const SubroutineSymbol& sub,
                                    const LowerError&       e,
                                    hir::Builder&           b,
                                    hir::Builder::Mark      body_mark);

    void build_task(const SubroutineSymbol& sub, ir::FunctionId id);

    ir::FunctionId build_fork_child(const Statement&                    body,
                                    std::span<const ValueSymbol* const> captures,
                                    ir::ForkKind                        kind,
                                    const std::vector<OpenBlock>&       enclosing);

    ir::FunctionId build_deferred_body(std::span<const Expression* const> args,
                                       char                               default_conv,
                                       ir::SourceLoc                      l,
                                       bool                               fd_arg,
                                       bool                               monitor);

    // The frame cell a `return expr` stages an aggregate in and hands the caller.
    ir::Place ret_var_ref(FnCtx& ctx, ir::SourceLoc l, hir::Builder& b);

    // The function's implicit return variable (LRM 13.4.1): what a bare `return;`
    // and the end of the body hand the caller.
    ir::Place implicit_return_ref(FnCtx& ctx, ir::SourceLoc l, hir::Builder& b);

    void build_function(const SubroutineSymbol& sub, ir::FunctionId id);

    ir::Index lower_new_class(const slang::ast::NewClassExpression& nc, hir::Builder& b);

    void emit_object_rng_seed(const slang::ast::ClassType& clt,
                              ir::Index                    handle,
                              ir::Ref                      class_ref,
                              hir::Builder&                b,
                              ir::SourceLoc                l);

    ir::Index lower_copy_class(const slang::ast::CopyClassExpression& cc, hir::Builder& b);

    void emit_class_body_copy(const slang::ast::ClassType& clt,
                              ir::Index                    dst,
                              ir::Index                    src,
                              ir::Ref                      class_ref,
                              hir::Builder&                b,
                              ir::SourceLoc                l);

    ir::FunctionId copy_thunk_id(const slang::ast::ClassType& clt, ir::Ref class_ref);

    void build_copy_thunk(const slang::ast::ClassType& clt, ir::Ref class_ref, ir::FunctionId id);

    // -- Constrained randomization, step 1 (docs/design/constrained-randomization.md) --

    ir::FunctionId rand_body_id(const slang::ast::ClassType&                                                clt,
                                ir::Ref                                                                     class_ref,
                                ir::Ref                                                                     return_type,
                                ankerl::unordered_dense::map<const slang::ast::ClassType*, ir::FunctionId>& map);

    void drain_class_bodies();
    void ensure_class_bodies();

    void emit_rand_hook(const slang::ast::ClassType& clt,
                        std::string_view             name,
                        ir::Index                    self,
                        hir::Builder&                b,
                        ir::SourceLoc                l);

    void build_randomize_body(const slang::ast::ClassType& clt, ir::Ref class_ref, ir::FunctionId id);

    static bool is_rand_handle(const RandProp& p);
    // Whether the inline block of a call can make `prop` a random variable of its solve: the
    // scan of the design, the body of randomize() and the call site all ask this. A block that
    // names a randc or static variable is refused where it is translated.
    static bool block_can_randomize(const slang::ast::ClassPropertySymbol& prop);

    // Whether randomize() of this design has constraints to solve.
    bool design_solves() const {
        return rng_classes_ != nullptr && rng_classes_->constraints;
    }
    // Whether some call of the design is constraint_mode, so that the classes keep modes.
    bool design_modes() const {
        return rng_classes_ != nullptr && rng_classes_->constraint_modes;
    }

    // Whether an object of `clt` can be the one a call with inline constraints is made on, so
    // that the class takes the steps of such a call.
    bool receives_inline(const slang::ast::ClassType& clt) const {
        return rng_classes_ != nullptr && std::ranges::any_of(rng_classes_->inline_receivers, [&](const auto* cls) {
                   return &clt == cls || clt.isDerivedFrom(*cls) || clt.implements(*cls);
               });
    }
    // Emits the steps of a call over the objects of `session`, from the walk of them to
    // their post_randomize; who begins the session ends it, in the same body. `solve` returns an int, 0 where a
    // constraint cannot be met, or nothing where there is nothing to solve; `assign` emits what the call site assigns
    // itself, before the objects' variables. Returns that int, or 1.
    ir::Index      emit_rand_call(ir::Ref                                         any_ref,
                                  ir::Index                                       session,
                                  slang::function_ref<std::optional<ir::Index>()> solve,
                                  slang::function_ref<void()>                     assign,
                                  hir::Builder&                                   b,
                                  ir::SourceLoc                                   l);
    ir::FunctionId rand_driver(ir::Ref any_ref);

    ir::FunctionId rand_gather(ir::Ref any_ref);

    ir::FunctionId rand_finish(ir::Ref any_ref);
    // `$rand.solve(session) -> int`: between the two, the constraints of the objects
    // gathered. Only in a design that has constraints.
    ir::FunctionId rand_solve(ir::Ref any_ref);

    ir::FunctionId rand_check(ir::Ref any_ref);

    // A body that returns a value, of type `result`, ends with its own `ret`s.
    ir::FunctionId add_rand_glue(std::string          name,
                                 std::vector<ir::Ref> locals,
                                 hir::Builder&        b,
                                 ir::Ref              result = ir::Ref::Invalid,
                                 size_t               params = 1);

    void emit_rand_each(ir::Ref                          any_ref,
                        uint64_t                         step,
                        slang::function_ref<ir::Index()> next_object,
                        slang::function_ref<void()>      advance,
                        hir::Builder&                    b);

    void record_glue_function(ir::FunctionId id, std::string name);

    // Called with each element of a random array that is not an array itself.
    using RandLeafAction = slang::function_ref<void(ir::Place)>;

    // The dimensions of a random variable, outermost first, and the type of its elements. A dimension is
    // a fixed range, or no range for a dynamic array or queue, whose size is read at run time. A dynamic
    // one is the only dimension a random variable has (rand_type_unsupported refuses the rest).
    struct RandShape {
        struct Dim {
            const slang::ast::Type*             array = nullptr;
            std::optional<slang::ConstantRange> range; // empty for a dynamic array or queue
        };
        const slang::ast::Type* leaf = nullptr;
        std::vector<Dim>        dims;

        bool dynamic() const {
            return !dims.empty() && !dims.front().range;
        }
        // The elements of the fixed dimensions: 1 when there are none.
        uint64_t fixed_count() const {
            uint64_t n = 1;
            for (const Dim& d : dims) {
                if (d.range) {
                    n *= d.range->width();
                }
            }
            return n;
        }
    };

    static RandShape rand_shape(const slang::ast::Type& ty);

    // Whether `e` selects an element of an array that is a `rand` property.
    static bool is_rand_element(const Expression& e);

    ir::Place rand_element(ir::Place lv, const RandShape& shape, ir::Index k, hir::Builder& b, ir::SourceLoc l);

    // What the indexes of a select of a random variable give.
    struct RandElement {
        ir::Index number; // as rand_element counts the elements, in 64 bits, where `valid`
        ir::Index valid;  // every index is known and in range
        ir::Index held;   // what the element holds, 0 where the variable does not hold it or it is not read
        // An index has an x or z bit. Nothing where the types of all of them have none.
        std::optional<ir::Index> unknown{};
    };

    // The element of `lv`, of type `shape`, that `indexes` select, one for each dimension,
    // outermost first. A dynamic array or queue has `count` elements in this solve, in 64
    // bits, which need not be those it holds. What the element holds is read where `hold`.
    RandElement rand_element_at(ir::Place                  lv,
                                const RandShape&           shape,
                                std::span<const ir::Index> indexes,
                                std::optional<ir::Index>   count,
                                bool                       hold,
                                hir::Builder&              b,
                                ir::SourceLoc              l);

    // Call `act` with element `k` of `lv` if it is an element of the variable: each one of a fixed array, and
    // of a dynamic array or queue those it holds now. A hook may remove the element a handle path leads to
    // (LRM 18.6.2): then `act` is not called and that path is not reached.
    void emit_rand_element_if(ir::Place        lv,
                              const RandShape& shape,
                              ir::Index        k,
                              RandLeafAction   act,
                              hir::Builder&    b,
                              ir::SourceLoc    l);

    static uint32_t rand_key(uint32_t ordinal, bool shared);

    void emit_rand_assign(const RandProp&  p,
                          const ClassRand& rd,
                          ir::Place        body,
                          ir::Ref          class_ref,
                          hir::Builder&    b,
                          ir::SourceLoc    l);

    using RandElementAction = slang::function_ref<void(ir::Place, ir::Index, const slang::ast::Type&)>;

    void emit_rand_walk(ir::Place at, ir::Ref ty, RandLeafAction leaf, hir::Builder& b, ir::SourceLoc l);

    void for_each_rand_element(ir::Place               lv,
                               const slang::ast::Type& ty,
                               RandElementAction       act,
                               hir::Builder&           b,
                               ir::SourceLoc           l);

    void emit_rand_resize(ir::Place lv, const slang::ast::Type& ty, ir::Index size, hir::Builder& b, ir::SourceLoc l);

    void emit_rand_value(ir::Place               lv,
                         const slang::ast::Type& ty,
                         const RandDraw&         draw,
                         hir::Builder&           b,
                         ir::SourceLoc           l);

    std::optional<ir::Index> draw_rand_value(const slang::ast::Type& ty,
                                             const RandDraw&         draw,
                                             hir::Builder&           b,
                                             ir::SourceLoc           l);

    ir::Index emit_rand_scalar(const slang::ast::Type& ty,
                               ir::Ref                 target,
                               const RandDraw&         draw,
                               hir::Builder&           b,
                               ir::SourceLoc           l);

    ir::Index emit_rand_enum(std::span<const slang::SVInt> values,
                             ir::Ref                       target,
                             ir::Index                     draw,
                             hir::Builder&                 b,
                             ir::SourceLoc                 l);

    ir::Index rand_mode_on(const Expression& on_off, hir::Builder& b, ir::SourceLoc l);

    ir::Index emit_enum_pick(std::span<const slang::SVInt> values,
                             ir::Ref                       target,
                             ir::Index                     idx,
                             hir::Builder&                 b,
                             ir::SourceLoc                 l);

    void build_randops_body(const slang::ast::ClassType& clt, ir::Ref class_ref, ir::FunctionId id);

    void emit_ctor_call(const slang::ast::ClassType&       clt,
                        const SubroutineSymbol*            ctor,
                        std::span<const Expression* const> actuals,
                        ir::Index                          handle,
                        hir::Builder&                      b,
                        ir::SourceLoc                      l);

    void emit_construction_start(const slang::ast::ClassType&       clt,
                                 ir::Index                          handle,
                                 hir::Builder&                      b,
                                 ir::SourceLoc                      l,
                                 std::span<const Expression* const> passed = {});

    void emit_class_property_inits(const slang::ast::ClassType& clt, ir::Index handle, hir::Builder& b);

    // What `this` means where lowering stands (LRM 8.11): the object of the
    // innermost default argument value or property initializer, else the method's
    // own. Nullopt outside a class.
    std::optional<ThisObject> current_object(hir::Builder& b, ir::SourceLoc l);

    std::optional<ir::Index> lower_process_method(const CallExpression&   call,
                                                  const SubroutineSymbol& sub,
                                                  hir::Builder&           b);

    std::optional<ir::Index> lower_sync_method(const CallExpression&   call,
                                               const SubroutineSymbol& sub,
                                               hir::Builder&           b);

    std::optional<ir::Index> lower_mailbox_method(const CallExpression&   call,
                                                  const SubroutineSymbol& sub,
                                                  hir::Builder&           b);

    std::optional<ir::Index> lower_weak_method(const CallExpression&   call,
                                               const SubroutineSymbol& sub,
                                               hir::Builder&           b);

    void emit_mbx_message_arrived(ir::Place     get_head,
                                  ir::Place     get_tail,
                                  ir::Place     peek_head,
                                  ir::Place     peek_tail,
                                  hir::Builder& b,
                                  ir::SourceLoc l);

    // The park / retest / leave loop every blocking synchronization method shares:
    // take the fast path when `fast_ok` (nobody queued and the resource available),
    // otherwise park on the queue and re-test on each wake until this thread is the
    // head and `ready()` holds, then leave the queue -- handing off to the new head,
    // since one `put` can satisfy several waiters. The node stays linked across an
    // unsatisfied retest, which is what preserves arrival order.
    template<typename Ready>
    void emit_sync_park_loop(uint32_t                      site,
                             std::span<const ir::Place, 2> qwords_,
                             ir::Index                     queue_empty,
                             Ready&&                       ready,
                             bool                          require_head,
                             hir::Builder&                 b,
                             ir::SourceLoc                 l) {
        const std::array<ir::Place, 2> qw{ qwords_[0], qwords_[1] };
        const ir::Index                fast = b.binary(hir::Inst::Tag::Land, queue_empty, ready(), l);
        b.open_region();
        {
            b.open_region();
            const ir::Index      pred  = true_const(b, l);
            const ir::ExtraSlice lcond = b.close_region();
            b.open_region();
            {
                const ir::Index head = b.sync_wait(site, qw, l);
                // A consuming waiter proceeds only as its queue's head, which is
                // what preserves LRM 15.4.5 / 15.3.3 arrival order. A `peek` waiter
                // consumes nothing, so 15.4.7 unblocks it whenever a message is
                // there, whatever its position.
                const ir::Index mine = require_head ? b.binary(hir::Inst::Tag::Land, head, ready(), l) : ready();
                b.open_region();
                b.break_(l);
                const ir::ExtraSlice then_r = b.close_region();
                b.open_region();
                const ir::ExtraSlice else_r = b.close_region();
                b.cond(mine, then_r, else_r, l);
            }
            const ir::ExtraSlice body = b.close_region();
            b.open_region();
            const ir::ExtraSlice step = b.close_region();
            b.loop(lcond, pred, body, step, /*bottom_test=*/false, l);
            b.sync_ctl(ir::SyncOp::Leave, site, qw, l);
        }
        const ir::ExtraSlice slow = b.close_region();
        b.open_region();
        const ir::ExtraSlice fast_r = b.close_region();
        b.cond(fast, fast_r, slow, l);
    }

    std::optional<ir::Operand> lower_user_call(const CallExpression& call, hir::Builder& b);

    void lower_task_call(const CallExpression&    call,
                         const SubroutineSymbol&  sub,
                         hir::Builder&            b,
                         std::optional<ir::Index> this_val = std::nullopt);

    ir::Ref virtual_recv_class(const CallExpression& call);

    uint32_t iface_dispatch_index(ir::Ref recv, const slang::ast::SubroutineSymbol& sub);

    std::optional<ir::Index> resolve_method_this(const CallExpression&   call,
                                                 const SubroutineSymbol& sub,
                                                 hir::Builder&           b);

    std::optional<ThisObject> default_arg_recv(const SubroutineSymbol& sub, std::optional<ir::Index> this_val);

    std::pair<ir::Index, const slang::ast::ClassType*> implicit_this(hir::Builder& b, ir::SourceLoc l);

    const slang::ast::ClassType* class_of_ref(ir::Ref ref);

    ir::Index lower_randomize_call(const CallExpression& call, hir::Builder& b, ir::SourceLoc l);

    // `obj.randomize(...) with {...}` (LRM 18.7). `record` is the call's (rt_rand_call).
    ir::Index lower_inline_randomize(const CallExpression&                                call,
                                     const slang::ast::CallExpression::RandomizeCallInfo& info,
                                     const slang::ast::ClassType&                         clt,
                                     ir::Index                                            self,
                                     ir::Index                                            record,
                                     hir::Builder&                                        b,
                                     ir::SourceLoc                                        l);

    ir::Index lower_scope_randomize(const CallExpression&         call,
                                    const slang::ast::Constraint* block,
                                    hir::Builder&                 b,
                                    ir::SourceLoc                 l);
    // Solves `block` over the arguments of a std::randomize call (LRM 18.12.1), bound to
    // `places`, drawing from the generator at `rng`.
    ConstraintSolve emit_scope_solve(const slang::ast::Constraint&      block,
                                     std::span<const Expression* const> arguments,
                                     std::span<const ir::Place>         places,
                                     ir::Index                          session,
                                     ir::Place                          rng,
                                     hir::Builder&                      b,
                                     ir::SourceLoc                      l);
    ir::Index       emit_scope_block(std::span<const std::pair<const Expression*, AssignTarget>>       values,
                                     const slang::ast::Constraint&                                     block,
                                     ir::Index                                                         session,
                                     slang::function_ref<void(const Expression&, const AssignTarget&)> draw,
                                     hir::Builder&                                                     b,
                                     ir::SourceLoc                                                     l);

    ir::Index lower_rand_mode_call(const CallExpression& call, hir::Builder& b, ir::SourceLoc l);

    uint32_t rand_slot_of(const slang::ast::ClassType& clt, std::string_view slot);

    ir::FunctionId rand_slot_sig(const slang::ast::ClassType&                                                     clt,
                                 const ankerl::unordered_dense::map<const slang::ast::ClassType*, ir::FunctionId>& map);

    ir::FunctionId iface_rand_sig(ir::Ref iface_ref, bool ops);

    ir::Index emit_randops_dispatch(const slang::ast::ClassType& clt,
                                    ir::Index                    self,
                                    ir::Index                    op,
                                    ir::Index                    arg,
                                    hir::Builder&                b,
                                    ir::SourceLoc                l);

    ir::Index                emit_randomize_dispatch(const slang::ast::ClassType& clt,
                                                     ir::Index                    self,
                                                     ir::Index                    record,
                                                     uint64_t                     step,
                                                     hir::Builder&                b,
                                                     ir::SourceLoc                l);
    ir::Index                emit_call_record(std::vector<ir::Operand> names, hir::Builder& b, ir::SourceLoc l);

    std::optional<ir::Index> lower_builtin_class_method(const CallExpression&   call,
                                                        const SubroutineSymbol& sub,
                                                        hir::Builder&           b);
    // -- Functional coverage (LRM 19, docs/design/functional-coverage.md) -------
    //
    // A covergroup type lowers to a 64-bit 2-state handle, not a class: an
    // instance is runtime-owned storage that outlives the design, because LRM
    // 19.11.3 aggregates type coverage over instances the design has dropped, so
    // it must not be a collected object. Everything the frontend can decide -- the
    // coverpoints, the bin value sets, the resolved options -- becomes static model
    // data (ir::CoverType) the backend emits beside the design; everything that
    // depends on run-time values is a call into src/runtime/Coverage.h.
    //
    // The model is built lazily at the first `new` of a covergroup type rather than
    // from the declaration, because that is where the lowering context is right:
    // coverpoint expressions name signals of the enclosing instance or properties
    // of the enclosing object, and `new` for an embedded covergroup is required to
    // sit in the enclosing class's constructor (LRM 19.4).

    // A covergroup's own instance / type options, as far as this phase resolves
    // them. LRM 19.7 Table 19-1 for the instance set, 19.7.1 Table 19-3 for the
    // type set. `weight` is option.weight; `type_weight` is a covergroup's
    // type_option.weight, which only weights the group in $get_coverage (19.11.3).
    // `name` is the covergroup's option.name, and `comment` / `type_comment` are the
    // option.comment / type_option.comment of whichever level the setters belong to.
    struct CoverOpts {
        uint32_t                   weight         = 1;
        uint32_t                   type_weight    = 1;
        uint32_t                   type_goal      = 100;
        uint32_t                   goal           = 100;
        uint32_t                   at_least       = 1;
        int32_t                    auto_bin_max   = 64; // LRM Table 19-1's default
        bool                       per_instance   = false;
        bool                       detect_overlap = false;
        // Read back by `h.option.get_inst_coverage`; it changes no number.
        bool                       get_inst_coverage = false;
        std::optional<std::string> name;
        std::string                comment;
        std::string                type_comment;
    };

    // What one lowered covergroup declaration owns.
    struct CoverDecl {
        // Index into module_.cover_types.
        uint32_t type_idx = 0;
        // The generated sample body: `void(u64 handle)`, which evaluates every
        // coverpoint expression and hands each value to the coverage runtime.
        ir::FunctionId sample{};
        // The coverpoints in model order: the position a coverpoint-level method
        // (`h.cp.get_inst_coverage()`, `cg::cp::get_coverage()`) names its coverpoint by.
        std::vector<const slang::ast::CoverpointSymbol*> points;
        // The options the definition resolved to, for the covergroup and each coverpoint,
        // which the ones nothing assigns at run time are read back from.
        CoverOpts              group;
        std::vector<CoverOpts> point_opts;
    };

    // `h.option.f` / `h.cp.option.f` (LRM 19.7, 19.10): the covergroup handle, the
    // coverpoint (or the covergroup's own options) and the field.
    struct CoverOptRef {
        const Expression*                 handle = nullptr;
        const slang::ast::CovergroupType* cgt    = nullptr;
        uint32_t                          point    = RT_COVER_OPT_GROUP;
        bool                              is_type  = false;
        bool                              on_cross = false;
        std::string_view                  field;
    };

    std::optional<CoverOptRef> cover_option_struct(const Expression& e);

    std::optional<CoverOptRef> cover_option_ref(const Expression& e);

    ir::Index lower_cover_option_field(const CoverOptRef&      r,
                                       uint32_t                idx,
                                       ir::Index               h,
                                       std::string_view        field,
                                       const slang::ast::Type& field_type,
                                       hir::Builder&           b,
                                       ir::SourceLoc           l);

    std::optional<ir::Place> try_lower_cover_option_lvalue(const Expression& e,
                                                           hir::Builder&     b,
                                                           Access            access,
                                                           ir::SourceLoc     l);

    ir::Place materialize_cover_option(const CoverOptRef&      r,
                                       const slang::ast::Type& sty,
                                       hir::Builder&           b,
                                       ir::SourceLoc           l);

    ir::Index lower_cover_option_read(const MemberAccessExpression& ma, const CoverOptRef& r, hir::Builder& b);

    ir::Index lower_cover_option_write(const AssignmentExpression& a, const CoverOptRef& r, hir::Builder& b);

    // A number outside 64 bits of either signedness.
    using CoverWide = __int128;

    // The value space a coverpoint's bins live in: what `$` means, and how many
    // automatic bins 19.5.3 would create.
    struct CoverSpace {
        uint32_t width     = 0;
        bool     is_signed = false;
        bool     four      = false;
        uint64_t min       = 0;
        uint64_t max       = 0;
        // 2^width.
        CoverWide cardinality = 0;
    };

    // What kind of expression a folded value is: LRM 19.5 restricts the variables a
    // covergroup_expression may name, and an option value is not one.
    enum class CoverExpr : uint8_t { Covergroup, Option };

    int64_t cover_const(const Expression& e, const char* what, CoverExpr kind);

    // Raise illegal() when `e` names a variable a covergroup_expression may not.
    void require_covergroup_expression(const Expression& e, const char* what);

    std::string cover_const_string(const Expression& e, const char* what);

    CoverSpace cover_space_of(const slang::ast::Type& t);

    static uint64_t cover_cast(uint64_t v, const CoverSpace& s);

    // One value of a bins range list as written.
    struct CoverBound {
        bool unknown   = false; // x or z bits, or a NaN
        bool integer   = true;  // written as an integral value: not `$`, not a real
        bool is_signed = true;
        // The integers either side of the value; equal for an integral one.
        CoverWide floor = 0;
        CoverWide ceil  = 0;
    };

    CoverBound cover_bound(const Expression& e, const char* what, const CoverSpace& s);

    void warn_bin_value(const Expression& e, const CoverBound& b, const CoverSpace& s);

    static void cover_values_in_type(const CoverBound&            lo,
                                     const CoverBound&            hi,
                                     const CoverSpace&            s,
                                     std::vector<ir::CoverRange>& out);

    static void cover_merge_ranges(std::vector<ir::CoverRange>& rs, const CoverSpace& s);

    static void cover_remove_excluded(ir::CoverPoint& cp, const CoverSpace& s);

    static bool cover_le(uint64_t a, uint64_t b, const CoverSpace& s);

    static std::string cover_val_str(uint64_t v, const CoverSpace& s);

    std::vector<ir::CoverRange> cover_ranges_of(const slang::ast::CoverageBinSymbol& bin, const CoverSpace& space);

    static uint64_t cover_range_count(const std::vector<ir::CoverRange>& rs, const CoverSpace& s);

    static std::vector<uint64_t> cover_values_of(const std::vector<ir::CoverRange>& rs, const CoverSpace& s);

    void cover_expand_bin(const slang::ast::CoverageBinSymbol& bin,
                          const CoverSpace&                    space,
                          const CoverOpts&                     opts,
                          ir::CoverPoint&                      cp);

    void cover_auto_bins(const slang::ast::Type& type,
                         const CoverSpace&       space,
                         const CoverOpts&        opts,
                         ir::CoverPoint&         cp);

    void cover_apply_option(const slang::ast::CoverageOptionSetter& set, CoverOpts& opts);

    uint32_t cover_type_of(const slang::ast::CovergroupType& cgt);

    uint32_t build_cover_type(const slang::ast::CovergroupType& cgt);

    ir::CoverPoint cover_point_model(const slang::ast::CoverpointSymbol& cp, const CoverOpts& gopts,
                                     CoverOpts& resolved);

    void cover_report_overlaps(const std::vector<const slang::ast::CoverageBinSymbol*>& sources,
                               const CoverSpace&                                      space,
                               const ir::CoverPoint&                                  model);

    static const slang::ast::Type& cover_point_effective_type(const slang::ast::CoverpointSymbol& cp);

    std::string cover_group_name(const slang::ast::CovergroupType& cgt);

    ir::FunctionId build_cover_sample(const slang::ast::CovergroupType&                       cgt,
                                      uint32_t                                                type_idx,
                                      const std::vector<const slang::ast::CoverpointSymbol*>& points);

    void cover_event_process(const slang::ast::CovergroupType& cgt, uint32_t type_idx, ir::FunctionId sample);

    ir::Index lower_new_covergroup(const slang::ast::NewCovergroupExpression& nc, hir::Builder& b);

    static bool is_cover_method(const slang::ast::SubroutineSymbol& sub);

    ir::Index lower_cover_method(const slang::ast::CallExpression&   call,
                                 const slang::ast::SubroutineSymbol& sub,
                                 hir::Builder&                       b);

    static const Expression* cover_receiver(const slang::ast::CallExpression& call);

    const slang::ast::CovergroupType& cover_type_owning(const slang::ast::Scope& owner);

    // Cap on the bins one coverpoint may hold. The LRM sets no limit; enumerating
    // `bins b[] = {[0:$]}` on a 32-bit coverpoint would otherwise try to name four
    // billion of them.
    static constexpr uint64_t kCoverMaxBins = 1u << 16;

    // TODO: a dynamic array or queue bound to a fixed-size array formal (input or inout), and a
    // fixed-size array bound to an output or inout container formal (LRM 13.5 over 7.6). The
    // copy into the fixed-size side is an assignment whose sizes are compared at run time,
    // which is not lowered as a statement either ("whole unpacked array assignment").
    static constexpr std::string_view kMixedArrayArgument =
      "binding a dynamic array or queue to a fixed-size array formal, or a fixed-size array to an output "
      "or inout dynamic array or queue formal, is not supported";

    // One output / inout argument's copy-back record: the caller temp holding the
    // formal's value, the actual to assign it to at completion, and the formal's type.
    struct CopyOutArg {
        ir::Place               temp;
        const Expression*       actual;
        const slang::ast::Type* formal_ty;
        // default_scope_ where the actual was built: a default one is evaluated in the
        // scope of the subroutine's declaration then and now (LRM 13.5.3).
        DefaultScope scope;
        bool         only_if_changed = false; // a container, assigned if it differs
    };

    std::vector<ir::Operand> build_call_args(std::span<const FormalArgumentSymbol* const> formals,
                                             std::span<const Expression* const>           actuals,
                                             std::vector<CopyOutArg>&                     outs,
                                             hir::Builder&                                b,
                                             ir::SourceLoc                                l,
                                             const std::optional<ThisObject>&             recv = std::nullopt);

    // Adds to `bound` the earlier formals that the default value of `formals[i]` reads and
    // that it does not hold yet, `args` being the operands of the arguments before it.
    void               bind_earlier_args(std::span<const FormalArgumentSymbol* const> formals,
                                         std::span<const Expression* const>           actuals,
                                         std::span<ir::Operand>                       args,
                                         size_t                                       i,
                                         hir::Builder&                                b,
                                         ir::SourceLoc                                l,
                                         EarlierArgs&                                 bound);
    const ir::Operand* earlier_arg(const ValueSymbol& vs) const;

    Checked<ir::Place> agg_input_actual(const Expression& src, ir::Ref pty, hir::Builder& b, ir::SourceLoc l);

    void emit_call_copyouts(const std::vector<CopyOutArg>& outs, hir::Builder& b, ir::SourceLoc l);

    ir::Ref without_bound(ir::Ref type);

    bool passes_own_storage(std::span<const FormalArgumentSymbol* const> formals,
                            std::span<const Expression* const>           actuals,
                            size_t                                       i,
                            ir::Ref                                      formal_ty);

    static const Expression& argument_source(const Expression& actual);

    static bool selects_entry(const Expression& e);

    static bool is_dpi_import(const FormalArgumentSymbol& formal);

    bool import_may_take_storage(std::span<const FormalArgumentSymbol* const> formals,
                                 std::span<const Expression* const>           actuals,
                                 size_t                                       i);

    void emit_place_copy(ir::Place dst, ir::Place src, ir::Ref type, hir::Builder& b, ir::SourceLoc l);

    bool is_whole_ref_actual(const Expression& a);

    ir::Place lower_ref_actual(const Expression& actual, hir::Builder& b);

    ir::Place make_arg_temp(ir::Ref type, hir::Builder& b, ir::SourceLoc l);

    ir::Place make_canonical_agg_temp(ir::Ref type, hir::Builder& b, ir::SourceLoc l);

    // What hir::Builder::finish() needs of the body being lowered.
    ir::Place temporary(ir::Ref type, ir::Builder& mir, ir::SourceLoc loc) override;

    ir::Module& module_;
    // Scope tree of the top instance this Lowerer walks, handed to the module in
    // finish_top. scope_stack_ tracks the path from the top to the instance
    // currently being lowered; register_signal records into its back().
    ir::InstanceScope               top_scope_;
    std::vector<ir::InstanceScope*> scope_stack_;

    // register_signal's own inverse: Signal -> InstanceScope::id of the scope
    // that declared it. Absent for a package / $unit-scope signal (registered
    // by the standalone globals Lowerer, whose scope_stack_ is always empty --
    // see register_signal). sampled_shadow_of uses this to attach a shadow
    // beside the live signal it shadows, wherever that actually is, rather
    // than wherever the asserting scope happens to be.
    ankerl::unordered_dense::map<uint32_t, uint32_t> signal_scope_;
    // InstanceScope::id -> the flat signal-name prefix of that instance.
    ankerl::unordered_dense::map<uint32_t, std::string> scope_prefix_;
    // InstanceScope::id -> each aliasing port's target signal -> the port's
    // name in that instance (build_inout_aliases), for a contribution to find
    // the port of its parent that re-exports it (contribute).
    ankerl::unordered_dense::map<uint32_t, ankerl::unordered_dense::map<uint32_t, std::string>> alias_ports_;
    // A continuous driver naming such a symbol from its own instance drives
    // through the port (contribute).
    ankerl::unordered_dense::map<const Symbol*, AliasSymbol> alias_syms_;
    // The simulated net (LRM 23.3.3.7) of each signal some inout port aliases a
    // net onto, by signal id, folded as Collect meets the ports (collapse_port_net)
    // and final once Collect ends (finalize_sim_nets). A signal absent here is
    // reached through no inout port: its net type is the declared one.
    ankerl::unordered_dense::map<uint32_t, SimNet> sim_nets_;
    // The entries of Attribution::port_aliases of `interconnect` ports, whose
    // var_type is the simulated net's (describe_interconnect_ports).
    std::vector<size_t> interconnect_ports_;
    // report_once's keys.
    ankerl::unordered_dense::set<std::string>   reported_once_;
    ankerl::unordered_dense::set<const Symbol*>  own_reported_decls_;
    ankerl::unordered_dense::set<const Symbol*>* reported_decls_ = &own_reported_decls_;
    // "<InstanceScope::id>|<port>" -> contributions that instance has made
    // through the port (contribute).
    ankerl::unordered_dense::map<std::string, uint32_t> contribution_ordinals_;
    // (InstanceScope::id << 32 | net) -> driver slots that instance has made for
    // the net (alloc_driver_slot).
    ankerl::unordered_dense::map<uint64_t, uint32_t> scope_slots_;
    // Interface ports bound to an interface instance, as Collect meets them;
    // emit_top resolves each instance to its scope (ir::Attribution::iface_ports).
    struct PendingIfacePort {
        uint32_t                              scope = 0;
        std::string                           port;
        const slang::ast::InstanceBodySymbol* body = nullptr;
    };
    std::vector<PendingIfacePort> iface_ports_;

    // Scope id of the instance currently being lowered, for Process::scope;
    // no_scope outside any instance (the package/$unit Lowerer).
    uint32_t cur_scope_id() const {
        return scope_stack_.empty() ? ir::Process::no_scope : scope_stack_.back()->id;
    }
    // Scope of the instance body currently being lowered; used to fold constant
    // expressions (parameter references and arithmetic over them).
    const slang::ast::Scope* scope_ = nullptr;
    // Maps an elaborated value symbol to its module Signal handle.
    ankerl::unordered_dense::map<const ValueSymbol*, ir::Signal> sigmap_;
    // inout / ref port collapse (LRM 23.3.3): a child port's internal net/var
    // symbol aliased to the parent connection's signal (shared storage, no copy
    // process). Populated at Collect before the child's signals register, so
    // collect_scope_signals maps the internal symbol to the parent signal instead
    // of allocating fresh storage. Both sides then read/write one signal and
    // multi-driver resolution folds competing drivers.
    ankerl::unordered_dense::map<const Symbol*, ir::Signal> inout_alias_;
    // The variable output ports (LRM 23.2.2.2) whose declaration carries an
    // initializer, by the variable each declares. slang keeps that initializer on
    // the PortSymbol and not on the variable, so declaration_initializer finds it
    // here. Filled by collect_signals for every instance body.
    ankerl::unordered_dense::map<const Symbol*, const PortSymbol*> port_initializers_;
    // Continuous-driver coverage per net signal: the bits already driven, checked
    // for overlap by record_net_driver_region.
    ankerl::unordered_dense::map<uint32_t, std::vector<NetBits>> net_driven_;
    // Which lowering pass is running; the driver-producing members lower in both
    // Classify (record driver regions) and Emit (store / route), and branch on
    // this. Meaningful only inside lower_members and the driver functions.
    Pass cur_pass_ = Pass::Emit;
    // -- Assertion control (LRM 20.12), all filled by the Collect walk --
    //
    // Every concurrent assertion in this top, in the order Collect met them.
    // Populated whether or not the design controls anything, because whether it
    // does is only known once the whole walk has run; alloc_assert_control is
    // what turns the table into signals, and only then.
    std::vector<AssertSite> sites_;
    // Assertion statement -> indices into sites_. A vector because one bound
    // Statement could in principle serve two instances; the entry that matches
    // cur_scope_id() is this instance's.
    ankerl::unordered_dense::map<const slang::ast::ConcurrentAssertionStatement*, std::vector<uint32_t>> site_of_;
    // Whether any control task was seen. False means no control state exists,
    // and every monitor emits exactly what it emitted before 20.12 support.
    bool assert_control_used_ = false;
    // Whether the design contains an immediate / deferred assertion. A control
    // task selecting those types refuses rather than silently leaving them
    // running (see lower_assert_control).
    bool immediate_assertion_seen_ = false;
    // -- `disable` targets (LRM 9.6.2), filled by the Collect walk --
    //
    // Named block -> its ir::BlockInfo id. Membership is what makes the Block
    // case emit a NamedBlock region at all, so it has to be known before Emit
    // reaches the block, which is before the `disable` nested inside it. slang
    // gives every elaborated instance its own StatementBlockSymbol, so an id
    // already names one block in one instance (verified: two instances of one
    // module get L0 and L1) — the remote form needs no separate instance
    // dimension.
    ankerl::unordered_dense::map<const Symbol*, uint32_t> disable_targets_;
    // The 1-based position of each unnamed block that dump_scope_of has named,
    // among the unnamed blocks of the scope that holds it, in source order.
    ankerl::unordered_dense::map<const Symbol*, uint32_t> unnamed_block_ordinals_;
    // The instance bodies of each specialization this Lowerer collected, in
    // collection order (note_specialization); join_disable_targets finds a
    // target's twins in them.
    ankerl::unordered_dense::map<uint32_t, std::vector<const slang::ast::InstanceBodySymbol*>> spec_bodies_;
    // The subset some `disable` names from OUTSIDE the target — a sibling block or
    // another process. Only these carry the occupant bookkeeping the remote form
    // needs, so a V1-shaped design pays exactly what it did before.
    ankerl::unordered_dense::set<const Symbol*> disable_remote_;
    // The subset whose process also holds a deferred or procedural concurrent
    // assertion, so disabling it as the outermost scope has to drop that
    // procedure's pending reports (LRM 16.4.4 / 16.14.6.4).
    ankerl::unordered_dense::set<const Symbol*> disable_flushes_;
    // The subset that IS its own procedure's outermost scope, which is the only
    // place 16.4.4's flush applies. Recorded per target, not per procedure, so a
    // remote `disable` can answer the question about a procedure it is not in.
    ankerl::unordered_dense::set<const Symbol*> disable_roots_;
    // The subset that cannot have a single live occupant: a block inside a `fork`
    // child, or one declared in a subroutine body. Each activation is its own
    // occupant with its own frame, so the remote form refuses these.
    ankerl::unordered_dense::set<const Symbol*> disable_multi_;
    // Named blocks that enclose a `fork`, anywhere in their body. The forked children
    // are activity "enabled within" the block (LRM 9.6.2), so each child is an
    // activation of every enclosing targeted block (build_fork_child), and a `disable`
    // of one has to walk the list even from inside a single-activation process body.
    ankerl::unordered_dense::set<const Symbol*> disable_forked_;
    // Named blocks whose body calls a subroutine that forks. The children are not
    // lexically inside the block, so a `disable` cannot end them; refused.
    ankerl::unordered_dense::set<const Symbol*> disable_fork_via_call_;
    // Whether any user virtual method of the design forks (design_virtual_forks);
    // computed on first use.
    std::optional<bool> design_virtual_forks_;
    // Whether any user virtual task of the design can park (design_virtual_parks); computed on
    // first use.
    std::optional<bool> design_virtual_parks_;
    // Named blocks and tasks whose body can park in a way the abort cannot claim (a
    // time-consuming task call, a fork in a callee, an `expect`); see hard_park. The
    // remote form refuses one, the lexical form does not care -- it never leaves a
    // park behind.
    ankerl::unordered_dense::set<const Symbol*> disable_hard_;
    // Memoized "calling this can suspend the caller", see subroutine_parks.
    ankerl::unordered_dense::map<const SubroutineSymbol*, bool> sub_parks_;
    // The named block that is the current procedure's outermost scope, or null;
    // see outermost_named_block. Set per procedural block, read by lower_disable.
    const Symbol* proc_root_block_ = nullptr;
    // Whether the procedure being lowered holds a deferred immediate assertion. Then
    // every event control and wait statement in its own body is a flush point for the
    // reports it queued (LRM 16.4.2), and lower_event_wait / lower_wait_stmt say so.
    // Set per procedural block; false inside a subroutine body (FnScope).
    bool proc_defers_ = false;
    // Whether its own body holds a deferred assertion or a unique/priority statement,
    // whose pending reports an event control or wait statement in it flushes (LRM
    // 16.4.2). Unlike proc_defers_ it never refuses anything. Set per procedural block;
    // false inside a subroutine body (FnScope).
    bool proc_flushes_ = false;
    // Whether the design has a deferred assertion or a unique/priority statement
    // anywhere (design_has_reports); computed on first use.
    std::optional<bool> design_has_reports_;
    // Memoized "calling this can reach a deferred assertion or unique/priority statement", see
    // subroutine_reports.
    ankerl::unordered_dense::map<const SubroutineSymbol*, bool> sub_reports_;
    // Net signals Classify found to have >= 2 overlapping continuous drivers, so
    // Emit routes every driver to a slot and emit_wire_resolvers folds them.
    ankerl::unordered_dense::set<uint32_t> resolved_nets_;
    // Nets some driver can drive weaker than strong (an `assign`, net declaration
    // assignment or gate with an explicit weak or pull drive strength, a pullup /
    // pulldown), recorded by the Classify pass for check_mos_switch_strength.
    ankerl::unordered_dense::set<uint32_t> weak_driven_nets_;
    // Every MOS switch Classify saw, in source order, and the propagation result
    // over them (reset whenever one is added).
    std::vector<MosSwitch>     mos_switches_;
    std::optional<MosStrength> mos_strength_;
    // The subset of resolved_nets_ with at least one PROGRAM-side driver: a
    // driver lowered while in_program_ (a program's hierarchical `assign`, a
    // net declaration assignment, a `force`) or a wire_ports port copy for a
    // program child. LRM 24.3.2 puts "the driving and resolution of nets on the
    // other side of a program port connection" in the reactive region set, so
    // emit_wire_resolvers gives such a net a reactive-home resolver. Recorded
    // rather than derived because the resolver is built after every pass, long
    // after the flag that answers the question has been restored.
    ankerl::unordered_dense::set<uint32_t> program_driven_nets_;
    // Per resolved net: its per-driver slot signals (fold order), the scope id
    // the resolver process is attributed to, and a representative source loc.
    ankerl::unordered_dense::map<uint32_t, std::vector<ir::Signal>> resolved_slots_;
    // Per-net packed (strength0<<8 | strength1) for each driver slot, parallel to
    // resolved_slots_. A net any of whose slots is non-default (not 0x0303 / strong)
    // resolves through the strength-weighted StrengthRes fold instead of WireRes.
    ankerl::unordered_dense::map<uint32_t, std::vector<uint16_t>> resolved_strengths_;
    ankerl::unordered_dense::map<uint32_t, uint32_t>              resolved_scope_;
    ankerl::unordered_dense::map<uint32_t, ir::SourceLoc>         resolved_loc_;
    // Per resolved net: which reducer folds its slots (WireRes / WandRes /
    // WorRes), from the net kind (net_resolve_tag).
    ankerl::unordered_dense::map<uint32_t, hir::Inst::Tag> net_resolve_op_;
    // tri0 / tri1 nets: the resistive pull applied after the fold, and the home
    // scope / loc for the resolver (so even a driverless net emits one).
    struct PullInfo {
        int           value;
        uint32_t      scope;
        ir::SourceLoc loc;
        // Strength level of the pull (LRM 28.11): Pull (2) for tri0/tri1, Supply
        // (4) for supply0/supply1. A Supply pull always folds as a strength driver
        // (it must beat a Strong driver); a Pull pull only when some driver carries
        // an explicit strength (else the cheaper strengthless NetPull suffices).
        uint8_t strength;
    };
    ankerl::unordered_dense::map<uint32_t, PullInfo> net_pull_;
    // Nets declared with a plain net delay (`wire #5 w;`, no net_decl_assignment
    // — LRM 28.16), keyed by signal id, lowered lazily by emit_wire_resolvers once
    // every driver has registered its slot. Distinct from a delay embedded in a
    // net-declaration ASSIGNMENT (`wire #5 w = expr;`), which LRM 10.3.3 treats as
    // that one driver's own continuous-assign delay instead and lowers through
    // lower_net_initializer.
    ankerl::unordered_dense::map<uint32_t, NetDelay> net_delay_;
    // Hierarchical name prefix of the instance currently being lowered (e.g.
    // "u_alu.u_sub."); empty for the top. Prepended to every signal name created
    // while this instance's body is processed so flattened signals stay unique.
    std::string prefix_;
    // Generate-block name segments (loop[i]/cond-block, dot-terminated)
    // accumulated since the enclosing instance's scope node, which folds no node
    // of its own. Forms the leading part of a child instance's scope-node name so
    // two same-named instances in distinct generate entries get distinct anchors
    // (@clotho.inst.<hier>). Reset entering an instance, restored on exit.
    std::string node_rel_;
    std::string node_hier_rel_;
    // True when flattened paths omit the single top instance's name (the
    // single-top case); %m and $printtimescale re-prepend module_.name.
    bool top_elided_ = false;
    // True while lowering the members of a `program` instance (LRM 24), so an
    // `initial` inside one becomes a Reactive process. Saved/restored per
    // instance in lower_instance.
    bool in_program_ = false;
    // The named begin blocks enclosing the statement currently being lowered,
    // outermost first. They extend the %m hierarchical name (LRM §21.2.1.5), and
    // a `disable` resolves its target against them (LRM 9.6.2 — a lexically
    // enclosing target is the form V1 lowers, see docs/design/processes.md).
    // Saved/cleared around subroutine body lowering: a body is built at its first
    // call site, whose block nesting is not the body's — which is also what makes
    // "the target encloses me in the same unit" decidable from this stack alone.
    struct OpenBlock {
        const slang::ast::StatementBlockSymbol* sym;
        // ir::BlockInfo label when some `disable` targets this block, else
        // kNoBlockLabel: an untargeted block emits no instruction at all.
        uint32_t label;
        // True for a frame of the PARENT body that a fork child re-pushes so its
        // own `disable` can still find the target (build_fork_child). The child is
        // an activation of that block but not lexically inside a region of it, so
        // it leaves by aborting itself, and %m does not repeat the parent's name
        // (the child's invoking scope already carries it).
        bool inherited = false;
    };
    static constexpr uint32_t kNoBlockLabel = UINT32_MAX;
    std::vector<OpenBlock>    named_blocks_;
    // FnScope resets it: a `break` cannot bind to a loop outside its own body.
    // Read only by lower_break, which tells LRM 12.8's "innermost enclosing loop"
    // from 18.17.6's "otherwise, it terminates the randsequence block" by the depth.
    LoopState loop_;
    // The lowered function set of each randsequence statement (LRM 18.17). Keyed on
    // the statement: a production takes everything it reads as a formal, so its
    // body does not depend on which enclosing body generated the block.
    // Segmented, so a RandSeqCtx stays put while its production bodies are built:
    // a randsequence inside a code block of one of them inserts another.
    ankerl::unordered_dense::segmented_map<const RandSequenceStatement*, RandSeqCtx> randseq_;
    // Femtoseconds per wheel tick (design-wide smallest time unit); 0 == unitless.
    uint64_t tick_fs_ = 0;
    // $system shell-exec access tier (LRM §20.17.1). Off rejects $system at
    // compile time; Const requires a constant-folding command string; Full
    // allows a runtime-computed command. See lower_call / the $system branch.
    ir::SystemAccess allow_system_ = ir::SystemAccess::Off;
    const SourceContext& sources_;
    // Time-unit multiplier of the scope whose code is currently being lowered: a
    // delay is scaled up by this into ticks; $time is scaled (rounded) down by
    // it. Always 1 when unitless. Saved / restored around child-instance
    // recursion and around a subroutine body, whose scope is the one that
    // DECLARES it rather than the instance that calls it (LRM 3.14.2.3).
    uint64_t time_mul_ = 1;
    // Time-precision multiplier of that same scope: precision_fs / tick_fs. A
    // real delay rounds to the scope's precision then scales up by this into
    // ticks (time_mul_ == unit/precision * prec_over_tick_). Always 1 when
    // unitless. Saved / restored alongside time_mul_.
    uint64_t prec_over_tick_ = 1;
    // Ordinals naming hidden compiler temporaries backed by a module signal (a
    // synthesized event net, a force site, a gate input, a task-argument temp, an
    // unnamed clocking block, and the loop cells of a process, which has no frame
    // to put them in), counted per name prefix (prefix_, next_temp_id): every
    // instance and generate block numbers its own from 0, so the instances of one
    // specialization name their temporaries alike, and the prefix keeps the flat
    // names unique.
    ankerl::unordered_dense::map<std::string, uint32_t> temp_ids_;
    // Subroutine -> its lowered FunctionId, so each function is lowered once and
    // shared across call sites (and a recursive call resolves its own id).
    // Package/$unit-scope subroutines never populate this map directly on a
    // per-top Lowerer — function_id delegates those to globals_ instead, so a
    // package function called from multiple top instances still gets exactly
    // one FunctionId and one copy of any static local's storage.
    ankerl::unordered_dense::map<const SubroutineSymbol*, ir::FunctionId> fnmap_;
    // Covergroup type -> its model index and generated sample body (LRM 19).
    // Keyed on the CovergroupType symbol, so one declaration lowered once per
    // enclosing instance gets one entry per instance -- which is what makes the
    // model's coverpoint expressions belong to the right instance's signals.
    ankerl::unordered_dense::map<const slang::ast::CovergroupType*, CoverDecl>  cover_decls_;
    ankerl::unordered_dense::map<const slang::ast::CovergroupType*, LowerError> cover_failed_;
    // Bodies reserved by compute_vtable but not yet lowered, and the flag that says
    // to reserve rather than build. Set only while a vtable is being filled, which
    // is the one place a body build hangs off lowering a TYPE; every other
    // function_id call site is a statement or an expression, already a stable point.
    // Drained at a phase boundary by drain_pending_bodies.
    bool                                                                     defer_bodies_ = false;
    std::vector<std::pair<const SubroutineSymbol*, ir::FunctionId>>          body_pending_;
    // Body-build failure policy (see drain_pending_bodies): true while building
    // vtable-forced bodies, where an unsupported construct in a CLASS METHOD
    // compiles to a warning plus a run-time fatal stub instead of refusing the
    // design. False on the direct-call path, whose compile diagnostics stand.
    bool stub_unsupported_bodies_ = false;
    // Parameters a refused defparam targets (check_defparam_type, Collect pass):
    // their value is not of their type, so a reference to one is refused too.
    ankerl::unordered_dense::set<const slang::ast::ParameterSymbol*> refused_params_;
    // Canonical slang struct/union type -> its lowered ir::Ref, so a type used by
    // many variables (e.g. a bus of the same struct) interns its field table
    // once. The pool's own structural dedup can't do this: two independently
    // built field lists get different `fields_id`s and would never compare
    // equal, defeating InternPool::put's content-based dedup.
    ankerl::unordered_dense::map<const slang::ast::Type*, ir::Ref> struct_type_cache_;
    // Canonical slang ClassType -> its lowered Kind::Class ir::Ref. Separate from
    // struct_type_cache_ because a class is nominal (not deduped) and interned
    // before its properties, breaking self-reference cycles (see lower_class_type).
    ankerl::unordered_dense::map<const slang::ast::ClassType*, ir::Ref> class_type_cache_;
    // Class property symbol -> its declaration-order field index in the owning
    // class's property table (used to lower a member access to a MemberSelect).
    ankerl::unordered_dense::map<const slang::ast::Symbol*, uint32_t> class_prop_index_;
    // Design-wide waited-on class properties (WaitPropScan), or null on a standalone
    // Lowerer with no pre-pass -- which then lays out no notifier, so `@p` / `wait(p)`
    // fails loudly rather than parking on nothing.
    const WaitedProps* waited_props_ = nullptr;
    // The design-wide change notifiers, or null on a standalone Lowerer.
    SharedNotifiers* shared_notifiers_ = nullptr;
    const RngClasses*  rng_classes_  = nullptr;
    // (waited-on class property, ir::Edge) -> the object-body field index of its
    // hidden change-notifier event property (ir::ChangeNotify). Filled by
    // lower_class_type at the same time as class_prop_index_, and read by the wait
    // lowering to build `@(obj.<notifier>)`.
    ankerl::unordered_dense::map<const slang::ast::Symbol*, std::array<uint32_t, 3>> prop_notify_;
    // Virtual dispatch (LRM 8.20/8.21). class_vslot_: a class -> its method NAME ->
    // vtable slot map (inheriting the base's numbering, extended with
    // the class's own virtuals). Name-keyed so a pure virtual (a
    // MethodPrototypeSymbol) shares a slot with its concrete overrides. pure_stub_:
    // a pure prototype -> the FunctionId of its never-executed signature stub. Both
    // filled by compute_vtable / pure_stub_id.
    ankerl::unordered_dense::map<const slang::ast::ClassType*, VtableSlots>                class_vslot_;
    ankerl::unordered_dense::map<const slang::ast::MethodPrototypeSymbol*, ir::FunctionId> pure_stub_;
    // The reserved vtable slot name of a class's shallow-copy thunk (LRM 8.12). Not
    // a legal method name, so it cannot collide with a virtual method's slot.
    static constexpr std::string_view kCopySlot = "$copy";
    // Interface Ref -> the never-executed signature stub a randomization dispatch
    // through a handle of that interface uses (iface_rand_sig).
    ankerl::unordered_dense::map<ir::Ref, ir::FunctionId> iface_randomize_sig_;
    ankerl::unordered_dense::map<ir::Ref, ir::FunctionId> iface_randops_sig_;
    // Polymorphic class -> the FunctionId of its shallow-copy thunk (copy_thunk_id).
    ankerl::unordered_dense::map<const slang::ast::ClassType*, ir::FunctionId> copy_thunk_;
    // Constrained randomization, step 1 (docs/design/constrained-randomization.md).
    // The reserved vtable slots of a class's synthesized randomization entry points.
    // Neither is a legal method name, so neither can collide with a virtual method.
    // Both are reserved for EVERY class, so the slot number of each is one constant
    // per hierarchy exactly as kCopySlot's is.
    static constexpr std::string_view kRandomizeSlot = "$randomize";
    static constexpr std::string_view kRandOpsSlot   = "$randops";
    // `$randops` opcodes. `arg` is the seed for Srandom, the on/off bit for ModeAll,
    // `ordinal << 1 | on` for ModeOne and the ordinal for ModeQuery.
    static constexpr uint64_t kRandOpSrandom   = 0;
    static constexpr uint64_t kRandOpModeAll   = 1;
    static constexpr uint64_t kRandOpModeOne   = 2;
    static constexpr uint64_t kRandOpModeQuery = 3;
    // constraint_mode (LRM 18.9): ConAll takes the on bit, ConOne `position << 1 | on`, and
    // ConQuery the position of the block in the class's chain.
    static constexpr uint64_t kRandOpConAll   = 4;
    static constexpr uint64_t kRandOpConOne   = 5;
    static constexpr uint64_t kRandOpConQuery = 6;
    // The randstate pair (LRM 18.13.4, 18.13.5). The state is four 64-bit words and the
    // call returns one i64, so it crosses a word at a time: StateGet + k returns word k of
    // it, and StateSet + k stores `arg` into word k.
    static constexpr uint64_t kRandOpStateGet = 8;
    static constexpr uint64_t kRandOpStateSet = 12;
    // The `step` argument of `$randomize` (see build_randomize_body).
    static constexpr uint64_t                                             kRandStepStart      = 0;
    static constexpr uint64_t                                             kRandStepStartNamed = 1;
    static constexpr uint64_t                                             kRandStepVisit      = 2;
    static constexpr uint64_t                                             kRandStepAssign     = 3;
    static constexpr uint64_t                                             kRandStepPost       = 4;
    static constexpr uint64_t                                             kRandStepHolds      = 5;
    static constexpr uint64_t                                             kRandStepSolve      = 6;
    // The steps of a call with inline constraints, which the call site runs.
    static constexpr uint64_t kRandStepBind           = 7;  // give the session the object's generator
    static constexpr uint64_t kRandStepDescribe       = 8;  // describe the class's parts of the solve
    static constexpr uint64_t kRandStepSolveDescribed = 9;  // solve the parts described
    static constexpr uint64_t     kRandStepActive         = 10; // plus w: which of ordinals 32w.. are random
    // What `$randomize` compiled for a call with inline constraints returns for kRandStepBind,
    // the first step such a call asks. Any other body returns 0 or 1, as a call does.
    static constexpr uint64_t                                             kRandBound = 2;
    std::optional<ir::FunctionId> rand_driver_;
    std::optional<ir::FunctionId>                                         rand_gather_;
    std::optional<ir::FunctionId>                                         rand_finish_;
    std::optional<ir::FunctionId>                                         rand_check_;
    std::optional<ir::FunctionId>                                         rand_solve_;
    ankerl::unordered_dense::map<const slang::ast::ClassType*, ClassRand> class_rand_;
    // A rand property -> its rand ordinal. Design-wide like class_prop_index_ and
    // stable for the same reason: prefix layout gives an inherited property the same
    // ordinal in the base and in every class derived from it.
    ankerl::unordered_dense::map<const slang::ast::Symbol*, uint32_t> rand_ordinal_;
    // Class -> the FunctionIds of its two synthesized bodies. The ids are reserved by
    // compute_vtable and the bodies are built later, by drain_pending_bodies: a body
    // dispatches into the classes its `rand` handles point at, and with a cycle
    // (`rand A next`, or a mutual pair) one of those has no vtable numbering yet at
    // the point its holder is being laid out.
    ankerl::unordered_dense::map<const slang::ast::ClassType*, ir::FunctionId> randomize_fn_;
    ankerl::unordered_dense::map<const slang::ast::ClassType*, ir::FunctionId> randops_fn_;
    std::vector<std::pair<const slang::ast::ClassType*, ir::Ref>>              rand_pending_;
    // Classes whose shallow-copy thunk has an id (copy_thunk_id) and no body yet. The body
    // copies every field, and a class can be given its vtable while its own fields are still
    // being laid out: a property's type can need a class derived from it.
    std::vector<std::pair<const slang::ast::ClassType*, ir::Ref>> copy_pending_;
    // The built-in `process` class (LRM 9.7): the name of the hidden body field
    // holding the thread control-block pointer. Not a legal SV identifier, so it
    // cannot collide with a property name.
    static constexpr std::string_view kProcessCtlField = "$pcb";
    // The built-in `semaphore` class (LRM 15.3): the synthetic body's fields --
    // the key count and the two words of its FIFO wait queue. None is a legal SV
    // identifier, so none can collide with a property name.
    static constexpr std::string_view kSemKeysField = "$keys";
    static constexpr std::string_view kSemHeadField = "$getq.head";
    static constexpr std::string_view kSemTailField = "$getq.tail";
    static constexpr uint32_t         kSemKeys      = 0;
    static constexpr uint32_t         kSemQHead     = 1;
    static constexpr uint32_t         kSemQTail     = 2;
    // The built-in `std::weak_reference #(T)` class (LRM 8.30): the referent, and
    // after it the referent's change notifier when some `@` or `wait` in the design
    // reads `get()`.
    static constexpr std::string_view kWeakReferentField = "$referent";
    static constexpr std::string_view kWeakNotifyField   = "$chg.$referent";
    static constexpr uint32_t         kWeakReferent      = 0;
    static constexpr uint32_t         kWeakNotify        = 1;
    // The built-in `mailbox #(T)` class (LRM 15.4): the bound, the message FIFO,
    // and the three wait queues -- consuming `get` waiters, space-waiting `put`
    // waiters, and non-consuming `peek` waiters, which are woken as a set.
    static constexpr std::string_view kMbxBoundField    = "$bound";
    static constexpr std::string_view kMbxFifoField     = "$fifo";
    static constexpr std::string_view kMbxGetHeadField  = "$getq.head";
    static constexpr std::string_view kMbxGetTailField  = "$getq.tail";
    static constexpr std::string_view kMbxPutHeadField  = "$putq.head";
    static constexpr std::string_view kMbxPutTailField  = "$putq.tail";
    static constexpr std::string_view kMbxPeekHeadField = "$peekq.head";
    static constexpr std::string_view kMbxPeekTailField = "$peekq.tail";
    static constexpr uint32_t         kMbxBound         = 0;
    static constexpr uint32_t         kMbxFifo          = 1;
    static constexpr uint32_t         kMbxGetHead       = 2;
    static constexpr uint32_t         kMbxGetTail       = 3;
    static constexpr uint32_t         kMbxPutHead       = 4;
    static constexpr uint32_t         kMbxPutTail       = 5;
    static constexpr uint32_t         kMbxPeekHead      = 6;
    static constexpr uint32_t         kMbxPeekTail      = 7;
    // Wait-site ids for the SyncWait / SyncCtl pairs this Lowerer emits. Unique
    // design-wide, which is stricter than the backend needs (it keys one node per
    // site per body) and costs nothing.
    uint32_t sync_site_seq_ = 0;
    // Design-wide class type ids (LRM 8.16). Owned here so a standalone Lowerer
    // works; lower_compilation points every Lowerer at one shared table instead.
    ClassIds  own_class_ids_;
    ClassIds* class_ids_ = &own_class_ids_;
    ObjectStreams  own_object_streams_;
    ObjectStreams* object_streams_ = &own_object_streams_;
    // Unit ownership (UnitOwners). Owned so a standalone Lowerer works;
    // lower_compilation shares one across every Lowerer.
    UnitOwners  own_owners_;
    UnitOwners* owners_ = &own_owners_;
    // The subroutines other tops call (ForeignCalls); none for a standalone Lowerer.
    ForeignCalls  own_foreign_;
    ForeignCalls* foreign_ = &own_foreign_;
    // The unit a scope-less process this Lowerer creates belongs to: its top's,
    // once Collect has numbered the top scope; the glue unit's for the globals
    // Lowerer.
    ir::Owner process_owner_{ .kind = ir::Owner::Kind::Glue };
    // Design-wide virtual interface registry (see VifDefs). Owned here so a
    // standalone Lowerer works; lower_compilation shares one across every top.
    VifDefs  own_vif_defs_;
    VifDefs* vif_defs_ = &own_vif_defs_;
    // The shared Lowerer that owns package/$unit-scope subroutine bodies (see
    // set_globals / function_id). Null on the shared Lowerer itself and on any
    // Lowerer built without one (e.g. tests that lower a single module with no
    // packages in play).
    Lowerer* globals_ = nullptr;
    // What constraint_node has given, by node, and the number of nodes at each place; in the
    // shared Lowerer.
    ankerl::unordered_dense::map<const void*, std::pair<uint64_t, uint32_t>> constraint_nodes_;
    ankerl::unordered_dense::map<uint64_t, uint32_t>                         constraint_places_;
    // Inference verdicts for concurrent assertions (see set_inferred_clocks).
    // Null when nothing populated it.
    const InferredClockMap* inferred_clocks_ = nullptr;
    // Port coercion (LRM 23.3.3.1); see set_allow_port_coercion.
    bool allow_port_coercion_ = false;
    std::optional<LowerError> port_needs_flag_;
    // See set_merge_ports.
    bool merge_ports_ = true;
    // The ports build_inout_aliases coerced to inout: wire_ports copies nothing for them.
    ankerl::unordered_dense::set<const PortSymbol*> coerced_ports_;
    // The input and output ports bind_value_port bound to the parent's own signal:
    // wire_ports copies nothing for them. A port bound to a temporary keeps its copy.
    ankerl::unordered_dense::set<const PortSymbol*> bound_value_ports_;
    // Every write target in this top's hierarchy, by the value symbol it roots at, and
    // the instance body each one is written in.
    ankerl::unordered_dense::map<const slang::ast::ValueSymbol*, std::vector<const Expression*>> writes_;
    ankerl::unordered_dense::map<const Expression*, const slang::ast::InstanceBodySymbol*>       write_in_;
    // The prefix of the names under the top collect_top was given, empty when it is the only one.
    std::string top_prefix_;
    // Every value symbol this top's hierarchy reads somewhere (net_is_read), built on
    // the first question and valid for the top collect_top was given.
    const InstanceSymbol*                                        top_inst_      = nullptr;
    bool                                                         reads_scanned_ = false;
    ankerl::unordered_dense::set<const slang::ast::ValueSymbol*> read_syms_;
    // The event control of the procedure currently being lowered, or null when it
    // has none. Set by lower_procedural_block; read by lower_concurrent_assertion
    // to resolve an inferred clock inside the instance being lowered.
    const TimingControl* proc_timing_ = nullptr;
    // The function currently being lowered, or null when lowering a process. Drives
    // local-vs-signal name resolution and `return` handling.
    FnCtx* fn_ctx_ = nullptr;
    // The target the LValueReferenceExpression slang embeds in a compound assignment's
    // rewritten RHS reads. Null outside a compound assignment; scoped by Restore,
    // never assigned bare.
    const AssignTarget* compound_target_ = nullptr;
    // The value an output port's connection assigns, read by the EmptyArgument
    // slang leaves for it in the connection's right-hand side (lower_port_output).
    // Nullopt outside one; scoped by Restore, never assigned bare.
    std::optional<ir::Index> port_value_;
    // The queue `$` resolves against inside a queue's index or range bounds (see
    // QueueDollarCtx). Nullopt outside them; scoped by Restore, never assigned
    // bare.
    std::optional<QueueDollarCtx> queue_dollar_;
    // What `this` means where the frame's own does not (current_object). One is the
    // object under construction while a non-static property's DECLARATION
    // initializer is lowered, plus the allocated class type that selects its vtable
    // layout. LRM 8.7 runs those initializers as part of construction ("each
    // property defined in the class shall be initialized to its explicit default
    // value"), so `this` is in scope there and a bare `f()` in an initializer is an
    // ordinary method call. emit_class_property_inits can lower them at a `new` site
    // though, which has no method frame to carry `this` — and whose frame `this`, if
    // it has one, belongs to a DIFFERENT object. Nullopt outside a property
    // initializer; scoped by Restore, never assigned bare.
    //
    // A DEFAULT argument value has one too. LRM 13.5.3 binds it in the scope of the
    // subroutine DECLARATION, so an implicit `this` inside one names the CALL's
    // receiver, never the caller's own `this`. slang materializes an omitted actual
    // as the formal's cached default expression (CallExpression::bindArgs), which
    // build_call_args detects by pointer identity.
    //
    // One scope for both, so the innermost of the two wins: a `new` inside a default
    // value initializes the new object's properties against that object.
    // (ThisObject is defined next to class Restore, ahead of the member-function
    // signatures that name it.)
    DefaultScope default_scope_;
    // Accumulates the declaration initializers (LRM 6.8) of the instance being lowered
    // into a run-once pre-init process owned by that instance. lower_instance closes
    // it (finalize_preinit) before descending into a child and at the end of the
    // instance, so the flat process order keeps today's interleaving of a parent's
    // initializers with its children's. Whatever Collect / Classify and the code after
    // the walk append goes to the top's own processes. Lazily engaged.
    std::optional<hir::Builder> preinit_;
    // (Sampling scope id << 32 | live signal) -> its Preponed shadow. LRM 16.5:
    // assertion expressions read sampled values, and what is sampled is the
    // VARIABLE, not the expression.
    ankerl::unordered_dense::map<uint64_t, ir::Signal> sva_shadows_;
    // Per scope id, the shadows of other instances' signals it holds so far.
    ankerl::unordered_dense::map<uint32_t, uint32_t> sva_foreign_shadows_;
    // In creation order, so the sampling process copies them deterministically.
    std::vector<std::pair<ir::Signal, ir::Signal>> sva_shadow_pairs_;
    // Each clocking block (LRM 14) of the design, by its symbol. Filled in
    // Collect (storage, which must exist before any process reads it) and read in
    // Emit (the sample-and-trigger process, and `@(cb)`).
    ankerl::unordered_dense::map<const Symbol*, ClockingBlockState> clocking_;
    // The one-bit per-step latches the Preponed process clears: a clocking block's
    // "my event occurred in this time step" (LRM 14.11's `##0`, and the maturation
    // window of a synchronous drive).
    std::vector<ir::Signal> preponed_clears_;
    // Set while lowering one sampled assertion atom, so value_lvalue resolves
    // through sva_shadow_of. Scoped by SampledScope, never assigned bare.
    bool sva_sampled_ = false;
    // Set while an assertion written as a module item is lowered.
    bool module_item_assertion_ = false;
    // The $past steps a sampled read is under, outermost first. Scoped by PastScope.
    std::vector<PastStep> sva_past_steps_;
    // The $past history rings of the monitor being emitted right now, or null
    // outside one. Non-null is what makes a sampled value function legal at all:
    // LRM 16.9.3 defines history per CLOCK TICK, so these functions only mean
    // something where a clocking event delimits cycles. Scoped by HistoryScope.
    SvaHistory* sva_history_ = nullptr;
    // Every history ring entry paired with the variable it shadows, in creation
    // order, so finalize_sva_history can seed each with that variable's
    // time-zero value.
    std::vector<std::pair<ir::Signal, ir::Signal>> sva_history_seeds_;
    // Diagnostics from members that failed and were recovered past, in the order
    // the walk hit them. Drained by lower_compilation.
    std::vector<Diagnostic> diags_;
    // The ordinal, within its instance, of the assertion being lowered: what its state
    // signals are named by, so twin instances name them alike (the monitor id is
    // design-wide). `monitors_per_scope_` counts them, indexed by scope id.
    uint32_t              monitor_ordinal_ = 0;
    std::vector<uint32_t> monitors_per_scope_;
    // Set once any member was abandoned. The module is still returned -- it is
    // analysable, and `clotho lint` still wants it -- but it is missing
    // behaviour, so it MUST NOT reach codegen. lower_compilation turns this into
    // LowerResult::ok == false, which is the gate.
    bool poisoned_ = false;
    // Set when $dumpvars is lowered: the design asks for a whole-design VCD dump.
    bool dumps_vcd_ = false;
};

} // namespace clotho::lower
