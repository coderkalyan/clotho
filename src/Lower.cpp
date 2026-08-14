#include "Lower.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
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
#include <slang/diagnostics/AnalysisDiags.h>
#include <slang/diagnostics/DeclarationsDiags.h>
#include <slang/diagnostics/DiagnosticEngine.h>
#include <slang/diagnostics/LookupDiags.h>
#include <slang/diagnostics/TextDiagnosticClient.h>
#include <slang/driver/Driver.h>
#include <slang/numeric/Time.h>
#include <slang/syntax/AllSyntax.h>
#include <slang/syntax/SyntaxTree.h>
#include <slang/text/SourceManager.h>
#include <slang/util/SmallVector.h>

#include "SourceMap.h"
#include "Sva.h"
#include "ir/Builder.h"
#include "runtime/Format.h"

namespace clotho {

namespace {

using namespace slang::ast;

// Raised when lowering meets a construct Clotho does not implement. Caught at the
// top level and turned into a Diagnostic.
//
// The location travels as a span, not as text prepended to `message`: a
// structured consumer needs the range, and a renderer can add the "file:line:col:"
// prefix itself. `message` is therefore the bare complaint, with no location in it.
struct LowerError {
    std::string    message;
    ir::SourceSpan span;
};

// Resolve an interface modport-port proxy to the interface instance's own
// storage symbol. A modport (LRM 25.5) exposes each interface signal through a
// distinct ModportPortSymbol whose `internalSymbol` is the underlying interface
// VariableSymbol/NetSymbol; a plain interface-port (`m(bus w); w.sig`) or direct
// hierarchical reference to the same signal already binds to that underlying
// symbol. Keying every reference on the canonical symbol makes interface storage
// shared for free — a modport read, a plain-port read, and a direct hierarchical
// read all map to one ir::Signal, with no cross-boundary copy process. The loop
// handles a modport re-exported through a nested interface's modport.
const ValueSymbol& canonical_value_symbol(const ValueSymbol& sym) {
    const ValueSymbol* cur = &sym;
    while (cur->kind == SymbolKind::ModportPort) {
        const ModportPortSymbol& mp   = cur->as<ModportPortSymbol>();
        const ValueSymbol*       next = nullptr;
        if (mp.internalSymbol != nullptr) {
            next = mp.internalSymbol->as_if<ValueSymbol>();
        } else if (const Expression* conn = mp.getConnectionExpr()) {
            // A modport expression port (`.name(expr)`, LRM 25.5.3): the port
            // maps to an explicit expression, not a direct internal symbol. A
            // plain rename (`.clean(raw)`) wraps a single whole signal that
            // shares storage, so follow it; a structural expression
            // (part-select / concat) maps to a bit sub-range with no single
            // canonical symbol and is rejected loudly in signal_of.
            if (conn->kind == ExpressionKind::NamedValue || conn->kind == ExpressionKind::HierarchicalValue) {
                next = &conn->as<ValueExpressionBase>().symbol;
            }
        }
        if (next == nullptr) {
            break;
        }
        cur = next;
    }
    return *cur;
}

// Femtoseconds in one unit of a time-scale value. Magnitude is 1/10/100 and the
// unit is a power-of-ten fraction of a second, so the result is a power of ten.
uint64_t tsv_to_fs(slang::TimeScaleValue v) {
    uint64_t fs_per_unit = 1;
    switch (v.unit) {
        case slang::TimeUnit::Femtoseconds:
            fs_per_unit = 1ULL;
            break;
        case slang::TimeUnit::Picoseconds:
            fs_per_unit = 1'000ULL;
            break;
        case slang::TimeUnit::Nanoseconds:
            fs_per_unit = 1'000'000ULL;
            break;
        case slang::TimeUnit::Microseconds:
            fs_per_unit = 1'000'000'000ULL;
            break;
        case slang::TimeUnit::Milliseconds:
            fs_per_unit = 1'000'000'000'000ULL;
            break;
        case slang::TimeUnit::Seconds:
            fs_per_unit = 1'000'000'000'000'000ULL;
            break;
    }

    return static_cast<uint64_t>(v.magnitude) * fs_per_unit;
}

// True iff `tc` is a real-valued `#delay` (LRM 3.14): a plain DelayControl whose
// amount expression is floating. Rise/fall/turn-off triples (Delay3) are rejected
// at lowering regardless, so a real one there needs no tick handling.
bool delay_is_real(const TimingControl* tc) {
    return tc != nullptr && tc->kind == TimingControlKind::Delay && tc->as<DelayControl>().expr.type->isFloating();
}

// Walks a procedural block body for any real (`#1.5`-style) delay: a `#delay`
// statement or an intra-assignment delay whose amount is floating. Existence-only
// (stops mattering once `found` is set), so it never needs to descend further,
// but a plain visitor is simplest.
struct RealDelayFinder : slang::ast::ASTVisitor<RealDelayFinder, VisitFlags::AllGood> {
    bool found = false;

    void handle(const slang::ast::TimedStatement& s) {
        if (delay_is_real(&s.timing)) {
            found = true;
        }
        visitDefault(s);
    }

    void handle(const slang::ast::AssignmentExpression& a) {
        if (delay_is_real(a.timingControl)) {
            found = true;
        }
        visitDefault(a);
    }
};

// True iff a subroutine's own body holds a real delay. A bodyless subroutine (a
// DPI import, an extern prototype, slang's built-in `std` methods) has no
// statement to bind, so it is skipped rather than forced.
bool subroutine_has_real_delay(const SubroutineSymbol& sub) {
    if (sub.flags.has(MethodFlags::DPIImport) || sub.flags.has(MethodFlags::Pure) || sub.getSyntax() == nullptr) {
        return false;
    }
    RealDelayFinder f;
    sub.getBody().visit(f);
    return f.found;
}

// True iff this scope (an instance body or one of its generate blocks — sharing
// the enclosing instance's timescale — or a package / `$unit` compilation unit)
// textually contains a real delay, in a procedural block, a subroutine body, an
// intra-assign, a continuous assign, a net declaration, or a gate primitive.
// Nested instances are opaque: they carry their own timescale and fold their own
// precision, so this stops at the instance boundary. A subroutine counts here
// because its delays are scaled by the scope that DECLARES it (LRM 3.14.2.3), so
// the rounding they need is this scope's precision, not any caller's.
bool scope_has_own_real_delay(const Scope& scope) {
    for (const Symbol& m : scope.members()) {
        switch (m.kind) {
            case SymbolKind::ProceduralBlock: {
                RealDelayFinder f;
                m.as<ProceduralBlockSymbol>().getBody().visit(f);
                if (f.found) {
                    return true;
                }
                break;
            }
            case SymbolKind::ContinuousAssign:
                if (delay_is_real(m.as<ContinuousAssignSymbol>().getDelay())) {
                    return true;
                }
                break;
            case SymbolKind::Net:
                if (delay_is_real(m.as<NetSymbol>().getDelay())) {
                    return true;
                }
                break;
            case SymbolKind::PrimitiveInstance:
                if (delay_is_real(m.as<PrimitiveInstanceSymbol>().getDelay())) {
                    return true;
                }
                break;
            case SymbolKind::Subroutine:
                if (subroutine_has_real_delay(m.as<SubroutineSymbol>())) {
                    return true;
                }
                break;
            case SymbolKind::ClassType:
                // A class method is a subroutine of the class scope, which
                // inherits this scope's timescale.
                if (scope_has_own_real_delay(m.as<slang::ast::ClassType>())) {
                    return true;
                }
                break;
            case SymbolKind::GenerateBlock: {
                const auto& gb = m.as<GenerateBlockSymbol>();
                if (!gb.isUninstantiated && scope_has_own_real_delay(gb)) {
                    return true;
                }
                break;
            }
            case SymbolKind::GenerateBlockArray:
                for (const GenerateBlockSymbol* e : m.as<GenerateBlockArraySymbol>().entries) {
                    if (!e->isUninstantiated && scope_has_own_real_delay(*e)) {
                        return true;
                    }
                }
                break;
            default:
                break;
        }
    }
    return false;
}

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

// Smallest child time unit (fs) reachable from a scope, descending into nested
// instances and through generate blocks/arrays (whose instances share the
// enclosing instance's timescale but may instantiate further modules).
// Uninstantiated generate branches contribute nothing.
uint64_t scope_min_tick_fs(const Scope& scope, bool& any_explicit) {
    uint64_t   min_fs   = 0;
    const auto consider = [&](uint64_t child) {
        if (child != 0 && (min_fs == 0 || child < min_fs)) {
            min_fs = child;
        }
    };
    for (const Symbol& m : scope.members()) {
        switch (m.kind) {
            case SymbolKind::Instance:
                consider(design_tick_fs(m.as<InstanceSymbol>(), any_explicit));
                break;
            case SymbolKind::GenerateBlock: {
                const auto& gb = m.as<GenerateBlockSymbol>();
                if (!gb.isUninstantiated) {
                    consider(scope_min_tick_fs(gb, any_explicit));
                }
                break;
            }
            case SymbolKind::GenerateBlockArray:
                for (const GenerateBlockSymbol* e : m.as<GenerateBlockArraySymbol>().entries) {
                    if (!e->isUninstantiated) {
                        consider(scope_min_tick_fs(*e, any_explicit));
                    }
                }
                break;
            default:
                break;
        }
    }

    return min_fs;
}

uint64_t design_tick_fs(const InstanceSymbol& inst, bool& any_explicit) {
    uint64_t   min_fs   = 0;
    const auto consider = [&](uint64_t f) {
        if (f != 0 && (min_fs == 0 || f < min_fs)) {
            min_fs = f;
        }
    };
    if (inst.getDefinition().timeScale.has_value()) {
        any_explicit = true;
    }
    if (const auto ts = inst.body.getTimeScale()) {
        consider(tsv_to_fs(ts->base));
        // A real delay in this module rounds to its precision, so the tick must
        // divide that precision. Only fold it when a real delay is actually
        // present, so integer-only designs keep the coarser minimum-unit tick.
        if (scope_has_own_real_delay(inst.body)) {
            consider(tsv_to_fs(ts->precision));
        }
    }
    consider(scope_min_tick_fs(inst.body, any_explicit));

    return min_fs;
}

// Smallest time *precision* (fs) across the design's effective timescales. This
// is the default %t time unit (LRM Table 20-3), distinct from the wheel tick,
// which tracks the smallest *unit*. Returns 0 if no scope has a timescale.
uint64_t design_min_precision_fs(const InstanceSymbol& inst) {
    uint64_t min_fs = 0;
    if (const auto ts = inst.body.getTimeScale()) {
        min_fs = tsv_to_fs(ts->precision);
    }
    for (const Symbol& m : inst.body.members()) {
        if (m.kind == SymbolKind::Instance) {
            const uint64_t child = design_min_precision_fs(m.as<InstanceSymbol>());
            if (child != 0 && (min_fs == 0 || child < min_fs)) {
                min_fs = child;
            }
        }
    }

    return min_fs;
}

// True iff a package / `$unit` scope declares anything whose body can carry
// time: a subroutine, or a class (whose methods are subroutines).
bool scope_declares_subroutine(const Scope& scope) {
    for (const Symbol& m : scope.members()) {
        switch (m.kind) {
            case SymbolKind::Subroutine:
            case SymbolKind::GenericClassDef:
                return true;
            case SymbolKind::ClassType:
                if (scope_declares_subroutine(m.as<slang::ast::ClassType>())) {
                    return true;
                }
                break;
            default:
                break;
        }
    }
    return false;
}

// Wheel-tick contribution of a package or `$unit` compilation unit. Such a scope
// sits outside the instance tree, so design_tick_fs never sees it -- yet a
// subroutine declared there scales its delays and its $time reads by THIS
// scope's timescale, not the caller's (LRM 3.14.2.3), so the tick has to divide
// that unit or the delay cannot be represented at all. Folds the same two terms
// a module does: the unit, plus the precision when a real delay is present.
//
// Gated on the scope actually declaring a subroutine. A package of types,
// parameters and variables reaches simulation without ever scaling a time value,
// and folding its (possibly much finer) unit would shrink the tick -- and with
// it the default %t unit -- for nothing.
uint64_t global_scope_tick_fs(const Scope& scope, bool& any_explicit) {
    const auto ts = scope.getTimeScale();
    if (!ts || !scope_declares_subroutine(scope)) {
        return 0;
    }
    any_explicit        = true;
    const uint64_t unit = tsv_to_fs(ts->base);
    const uint64_t prec = tsv_to_fs(ts->precision);
    return scope_has_own_real_delay(scope) && prec < unit ? prec : unit;
}

// Time-unit exponent (10^n seconds) of a power-of-ten femtosecond magnitude. A
// timescale value is always a power of ten, so the base-10 log is exact;
// fs = 10^(n+15) s, so the unit exponent is log10(fs) - 15.
int32_t fs_to_unit_exponent(uint64_t fs) {
    return static_cast<int32_t>(std::lround(std::log10(static_cast<double>(fs)))) - 15;
}

ir::SignalInfo::Direction direction_of(slang::ast::ArgumentDirection d) {
    switch (d) {
        case slang::ast::ArgumentDirection::In:
            return ir::SignalInfo::Direction::Input;
        case slang::ast::ArgumentDirection::Out:
            return ir::SignalInfo::Direction::Output;
        case slang::ast::ArgumentDirection::InOut:
            return ir::SignalInfo::Direction::Inout;
        case slang::ast::ArgumentDirection::Ref:
            return ir::SignalInfo::Direction::Internal;
    }

    return ir::SignalInfo::Direction::Internal;
}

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
// (parameters, genvars, other constants) carry no sensitivity and are skipped.
struct SensitivityCollector : ASTVisitor<SensitivityCollector, VisitFlags::AllGood> {
    using SigMap = ankerl::unordered_dense::map<const ValueSymbol*, ir::Signal>;

    const SigMap&                          sigmap;
    SensitivityMode                        mode;
    std::vector<ir::Signal>                reads;   // in first-seen order
    ankerl::unordered_dense::set<uint32_t> seen;    // dedup for `reads`
    ankerl::unordered_dense::set<uint32_t> written; // assignment targets / locals
    // User functions already descended into, so a function called from several
    // sites (or a recursive one) is walked at most once.
    ankerl::unordered_dense::set<const SubroutineSymbol*> entered;

    SensitivityCollector(const SigMap& m, SensitivityMode mode)
      : sigmap(m)
      , mode(mode) {}

    void record_read(const ValueSymbol& sym) {
        const auto it = sigmap.find(&canonical_value_symbol(sym));
        if (it == sigmap.end()) {
            return;
        }
        if (seen.insert(static_cast<uint32_t>(it->second)).second) {
            reads.push_back(it->second);
        }
    }

    void mark_written(const ValueSymbol& sym) {
        const auto it = sigmap.find(&canonical_value_symbol(sym));
        if (it != sigmap.end()) {
            written.insert(static_cast<uint32_t>(it->second));
        }
    }

    // Record the write target(s) of an lvalue: the base name is written, but any
    // selector expression on it (an index or a non-constant part-select bound) is
    // a read and is descended into.
    void record_write(const Expression& lhs) {
        switch (lhs.kind) {
            case ExpressionKind::NamedValue:
            case ExpressionKind::HierarchicalValue:
                mark_written(lhs.as<ValueExpressionBase>().symbol);
                break;
            case ExpressionKind::ElementSelect: {
                const ElementSelectExpression& es = lhs.as<ElementSelectExpression>();
                record_write(es.value());
                es.selector().visit(*this);
                break;
            }
            case ExpressionKind::RangeSelect: {
                const RangeSelectExpression& rs = lhs.as<RangeSelectExpression>();
                record_write(rs.value());
                rs.left().visit(*this);
                rs.right().visit(*this);
                break;
            }
            case ExpressionKind::Concatenation:
                for (const Expression* op : lhs.as<ConcatenationExpression>().operands()) {
                    record_write(*op);
                }
                break;
            case ExpressionKind::SimpleAssignmentPattern:
            case ExpressionKind::StructuredAssignmentPattern:
            case ExpressionKind::ReplicatedAssignmentPattern: {
                // `'{a, b} = rhs` (LRM 10.9): each pattern member is a write
                // target, same shape as a concatenation lvalue. Keyed/replicated
                // are illegal as an lvalue (rejected at lowering) but are walked
                // the same way here — sensitivity analysis is best-effort ahead
                // of that guard.
                const auto& pat = static_cast<const slang::ast::AssignmentPatternExpressionBase&>(lhs);
                for (const Expression* op : pat.elements()) {
                    record_write(*op);
                }
                break;
            }
            case ExpressionKind::Conversion:
                record_write(lhs.as<ConversionExpression>().operand());
                break;
            default:
                // An unrecognized lvalue shape: descend conservatively so any
                // reads inside it are still picked up.
                lhs.visit(*this);
                break;
        }
    }

    void handle(const NamedValueExpression& nv) {
        record_read(nv.symbol);
    }

    // A hierarchical read (`@* … = top.u1.sig`, LRM 23.6) makes the process
    // sensitive to the target instance's signal, same as a local read.
    void handle(const HierarchicalValueExpression& hv) {
        record_read(hv.symbol);
    }

    void handle(const AssignmentExpression& a) {
        a.right().visit(*this); // RHS: pure reads
        if (a.isCompound()) {
            // `a += b` reads its target too. In Comb mode the write below
            // subtracts it back out; in ImplicitEvent mode it stays sensitive.
            a.left().visit(*this);
        }
        record_write(a.left());
    }

    // Identifiers that appear only in a timing-control (wait / event / delay)
    // expression carry no sensitivity (9.2.2.2.1 (c), 9.4.2.2): skip the timing
    // control and walk only the controlled statement. Reachable only from
    // `always @*` (Comb procedures reject timing controls at elaboration).
    void handle(const TimedStatement& t) {
        t.stmt.visit(*this);
    }

    // A `fork` block's children are independent concurrent processes (LRM 9.3.2)
    // with their own sensitivity — their reads never wake the parent process, so
    // do not descend into them. A plain sequential block descends as usual.
    void handle(const BlockStatement& blk) {
        if (blk.blockKind == slang::ast::StatementBlockKind::Sequential) {
            visitDefault(blk);
        }
    }

    void handle(const UnaryExpression& u) {
        switch (u.op) {
            case UnaryOperator::Preincrement:
            case UnaryOperator::Postincrement:
            case UnaryOperator::Predecrement:
            case UnaryOperator::Postdecrement:
                // A ++/-- target is both read and written, so it drops out.
                record_write(u.operand());
                break;
            default:
                break;
        }
        visitDefault(u);
    }

    void handle(const VariableDeclStatement& d) {
        mark_written(d.symbol); // a block-local temporary, not an input
        visitDefault(d);
    }

    void handle(const ForLoopStatement& f) {
        for (const VariableSymbol* v : f.loopVars) {
            mark_written(*v);
        }
        visitDefault(f);
    }

    // A called subroutine's argument expressions are always sensitive. Its body
    // contributes only for a *function* under Comb rules (9.2.2.2.1): a function
    // may reference module signals directly, not only through its arguments, so
    // descend once into the callee body — the callee's formals / locals are not
    // module signals (not in sigmap), so they are ignored, while module signals
    // it reads / writes are recorded as usual. Task bodies never contribute
    // (9.2.2.2.1: "the contents of the tasks do not add anything"), and under
    // ImplicitEvent (@*) rules no callee body does (9.2.2.2.2).
    void handle(const CallExpression& c) {
        for (const Expression* arg : c.arguments()) {
            arg->visit(*this);
        }
        if (c.isSystemCall() || mode != SensitivityMode::Comb) {
            return;
        }
        const SubroutineSymbol* sub = std::get<0>(c.subroutine);
        if (sub != nullptr && sub->subroutineKind == SubroutineKind::Function && entered.insert(sub).second) {
            sub->getBody().visit(*this);
        }
    }
};

// Whether evaluating an expression is observable beyond its value: any call
// (a user function body may display or write module state; system calls like
// $display always are), an embedded assignment, or an increment / decrement.
// Decides whether a ?: arm may be evaluated eagerly — LRM 11.4.11 forbids
// evaluating the unchosen arm of a definite condition, but for a pure arm the
// extra evaluation is unobservable and keeps the branchless packed select.
struct EffectDetector : ASTVisitor<EffectDetector, VisitFlags::AllGood> {
    bool found = false;

    void handle(const CallExpression&) {
        found = true;
    }
    void handle(const AssignmentExpression&) {
        found = true;
    }
    void handle(const UnaryExpression& u) {
        switch (u.op) {
            case UnaryOperator::Preincrement:
            case UnaryOperator::Postincrement:
            case UnaryOperator::Predecrement:
            case UnaryOperator::Postdecrement:
                found = true;
                return;
            default:
                visitDefault(u);
        }
    }
};

bool has_observable_effect(const slang::ast::Expression& e) {
    EffectDetector d;
    e.visit(d);
    return d.found;
}

// Detects whether an expression reads any symbol in a given set (used to find
// frame-local / formal-argument references in an event operand).
struct LocalRefDetector : ASTVisitor<LocalRefDetector, VisitFlags::AllGood> {
    const ankerl::unordered_dense::map<const slang::ast::ValueSymbol*, uint32_t>* locals;
    bool                                                                          found = false;

    void check(const slang::ast::ValueSymbol& sym) {
        if (locals->contains(&sym)) {
            found = true;
        }
    }
    void handle(const NamedValueExpression& nv) {
        check(nv.symbol);
    }
    void handle(const HierarchicalValueExpression& hv) {
        check(hv.symbol);
    }
};

// Detects everything an assertion action block may not contain, for
// Lowerer::require_reactive_safe. File scope rather than a local struct: the
// statement whitelist below has to be a member template, and a local class may
// not have one ([temp.mem]).
struct ReactiveSafetyChecker : ASTVisitor<ReactiveSafetyChecker, VisitFlags::AllGood> {
    // Why a construct cannot appear in reactive code. Every rejection names one,
    // because "not supported" alone does not tell the reader which region is
    // missing and therefore what would have to be built.
    static constexpr std::string_view kWrongRegion =
      "every path that would wake it -- the timer wheel, a static subscription, a join "
      "record -- pushes onto the Active ring, so the body would resume in the wrong region";

    // The enclosing scope, for constant-folding a delay amount.
    const Scope* scope = nullptr;
    // The first offending construct, empty while the walk stays clean.
    std::string reason;

    void reject(std::string_view what, std::string_view why) {
        if (reason.empty()) {
            reason = std::string(what).append(" in an assertion action block is not supported: ").append(why);
        }
    }

    // True for a `#0` whose amount folds to a literal zero. LRM 4.4.2.7 makes that
    // legal in reactive code: it parks in Re-Inactive and is promoted back into
    // Reactive at the same instant, so it consumes no time and stays in the region
    // set the action block belongs to. Gated on the amount being zero rather than
    // on the construct being a delay, so `#5` and a run-time amount still fail --
    // both would resume through the wheel, which pushes onto the Active ring.
    bool is_zero_delay(const TimingControl& tc) const {
        if (tc.kind != TimingControlKind::Delay) {
            return false;
        }
        slang::ast::ASTContext     actx(*scope, slang::ast::LookupLocation::max);
        slang::ast::EvalContext    ectx(actx);
        const slang::ConstantValue cv = tc.as<DelayControl>().expr.eval(ectx);
        if (!cv.isInteger()) {
            return false;
        }
        const auto v = cv.integer().as<uint64_t>();

        return v.has_value() && *v == 0;
    }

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
                // A `fork` spawns processes that outlive the thunk.
                if (s.template as<BlockStatement>().blockKind != StatementBlockKind::Sequential) {
                    reject("a fork", kWrongRegion);
                }
                break;
            case StatementKind::ImmediateAssertion:
                if (s.template as<ImmediateAssertionStatement>().isDeferred) {
                    reject("a deferred immediate assertion",
                           "it matures in the Observed region, which reactive code is already "
                           "past, so the report would never be flushed");
                }
                break;
            case StatementKind::Timed: {
                const TimingControl& tc = s.template as<TimedStatement>().timing;
                if (tc.kind != TimingControlKind::Delay) {
                    reject("an event control", kWrongRegion);
                } else if (!is_zero_delay(tc)) {
                    reject("a nonzero delay", kWrongRegion);
                }
                break;
            }
            case StatementKind::Wait:
            case StatementKind::WaitOrder:
            case StatementKind::WaitFork:
                reject("a wait", kWrongRegion);
                break;
            case StatementKind::ForeverLoop:
                reject("a forever loop",
                       "it never returns, and a reactive body is resumed once and must run to "
                       "completion");
                break;
            case StatementKind::EventTrigger:
                reject("an event trigger", kWrongRegion);
                break;
            case StatementKind::Disable:
            case StatementKind::DisableFork:
                reject("a disable", kWrongRegion);
                break;
            default:
                reject("this statement", "clotho cannot prove it is zero-time, and reactive code must be");
                break;
        }
        visitDefault(s);
    }

    void handle(const AssignmentExpression& a) {
        // A plain `x <= y` is fine: LRM 4.4.2.8 gives the reactive region set its
        // own update region, and the backend commits it there (re_nba.commit).
        // An intra-assignment delay is not, even `= #0` -- the bare-`#0`
        // relaxation above is for a statement whose suspension the Re-Inactive
        // batch catches, whereas this one suspends inside the assignment's own
        // record.
        if (a.timingControl != nullptr) {
            reject("an intra-assignment delay", kWrongRegion);
        }
        visitDefault(a);
    }

    void handle(const CallExpression& c) {
        // A system task ($display / $error / ...) is zero-time by construction. A
        // user task is not -- it may hold a delay, and clotho does not trace the
        // body to find out. A user *function* needs no check at all: LRM 13.4.4
        // forbids a timing control in one, so calling it cannot consume time.
        if (c.subroutine.index() == 0 && std::get<0>(c.subroutine)->subroutineKind == SubroutineKind::Task) {
            reject("a task call",
                   "clotho does not trace the body, so it cannot prove the call consumes no "
                   "time");
        }
        // Arguments only, rather than visitDefault: a call's other child nodes are
        // the `with` constraint block of a randomize(), which is declarative and
        // holds no statement this walk has anything to say about.
        for (const Expression* arg : c.arguments()) {
            arg->visit(*this);
        }
    }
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

// Walks the elaborated AST of one top module into an ir::Module.
class Lowerer {
public:
    // `tick_fs` is the femtoseconds-per-wheel-tick (design-wide smallest time
    // unit), or 0 when no design unit set a timescale (unitless ticks).
    Lowerer(ir::Module& module, uint64_t tick_fs, ir::SystemAccess allow_system = ir::SystemAccess::Off)
      : module_(module)
      , tick_fs_(tick_fs)
      , allow_system_(allow_system) {}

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

    // Flatten one elaborated instance into the module under `prefix` (empty for
    // the top, "<inst>." per level below). In Collect: open this instance's
    // hierarchy scope, register its signals, recurse to collect children. In
    // Emit: `node` is this instance's already-built scope; lower its processes
    // and recurse. Repeated instantiations disambiguate for free — slang gives
    // each instance distinct ValueSymbols, so sigmap_ (keyed by symbol) maps
    // each to its own signal.
    void lower_instance(const InstanceSymbol& inst,
                        std::string_view      prefix,
                        Pass                  pass,
                        ir::InstanceScope*    node,
                        std::string_view      leaf_name) {
        if (prefix.empty() && pass == Pass::Collect) {
            module_.name = std::string(inst.name);
        }
        const std::string         self_prefix(prefix);
        const InstanceBodySymbol& body = inst.body;

        // A program (LRM 24) elaborates exactly like a module -- same scope, same
        // signals, same subroutines -- and differs only in how its procedures are
        // scheduled: an `initial` runs in the Reactive region, not the Active one.
        // So the whole instance path is reused and only this flag is threaded
        // through, read by lower_procedural_block.
        //
        // slang already enforces most of 24.3 for us: an `always` procedure, a
        // nested program declaration and a member of an anonymous program are all
        // rejected as "member not allowed in program declaration", and
        // instantiating a program inside a program is rejected outright.
        const bool is_program = inst.getDefinition().definitionKind == slang::ast::DefinitionKind::Program;
        if (is_program && !inst.getPortConnections().empty()) {
            // TODO: program ports. They would elaborate through wire_ports like a
            // module's, but a program's ports carry the clocking-block/skew
            // semantics of LRM 24.3 that nothing here implements, and an unchecked
            // port copy is an Active-region process feeding Reactive code. Refused
            // rather than silently given module semantics.
            fail("a `program` with ports is not supported (LRM 24.3)");
        }

        // Collect builds the scope node; Emit reuses the node Collect built.
        // A parent's children vector only grows during Collect (before this
        // child pops), so stacked pointers stay stable across that recursion;
        // by Emit the tree is frozen, so a child-node pointer is stable too.
        ir::InstanceScope* self = node;
        if (pass == Pass::Collect) {
            ir::InstanceScope fresh;
            fresh.id = module_.alloc_scope_id();
            // The scope-node name must be unique among an instance's children
            // and feeds the backend's per-instance symbol anchor
            // (@clotho.inst.<hier>): `node_rel_` carries the generate-block
            // segments (loop[i]/cond-block) since the enclosing instance node,
            // which folds no node of its own (see lower_generate_block), so two
            // instances of the same name in distinct generate entries do not
            // collide. `leaf_name` is the instance segment (its own name, or
            // arr[i] for an instance array).
            fresh.name     = node_rel_ + std::string(leaf_name);
            fresh.def_name = std::string(inst.getDefinition().name);
            if (scope_stack_.empty()) {
                top_scope_ = std::move(fresh);
                self       = &top_scope_;
            } else {
                scope_stack_.back()->children.push_back(std::move(fresh));
                self = &scope_stack_.back()->children.back();
            }
        }
        scope_stack_.push_back(self);
        // This instance's own members are named relative to it, so the
        // generate-path accumulator resets here and is restored after the walk.
        const std::string saved_node_rel = node_rel_;
        node_rel_.clear();

        // This instance's delay / $time multiplier: its time unit divided by the
        // wheel tick. Both are powers of ten and the unit is never finer than the
        // tick, so the ratio is an exact integer (LRM §3.14). `prec_over_tick_` is
        // the same for the module's precision — the tick divides the precision of
        // any module carrying a real delay (design_tick_fs folds it in), so a real
        // delay rounds to precision then scales by this to ticks. Both stay 1 in
        // unitless mode. Saved here so the post-recursion restore below (with
        // prefix_ / scope_) returns them to this level after a child runs.
        if (tick_fs_ != 0) {
            apply_time_scale(body);
        }
        const uint64_t self_mul = time_mul_;

        prefix_ = self_prefix;
        scope_  = &body;
        if (pass == Pass::Collect) {
            // Alias this instance's inout/ref port internals to their parent
            // connection signals BEFORE collect_signals registers them, so the
            // shared storage is set up when the child body's signals are created.
            build_inout_aliases(inst);
            collect_signals(body);
        }
        size_t child_cursor = 0;
        // Restored after the walk: a program's members lower under the flag, and
        // the module that instantiates it must not inherit it.
        const bool saved_in_program = in_program_;
        in_program_                 = is_program;
        lower_members(body, self_prefix, self_mul, pass, *self, child_cursor);
        in_program_ = saved_in_program;

        node_rel_ = saved_node_rel;
        scope_stack_.pop_back();
    }

    // Lower one top instance and its whole hierarchy, then emit the accumulated
    // declaration initializers as this Lowerer's pre-init process. finalize_preinit
    // runs here, per top, rather than inside lower_instance: a multi-top design
    // gives every top a "<name>." prefix, so gating on an empty prefix would drop
    // all initializers (each top gets its own Lowerer, so this covers each one).
    void lower_top(const InstanceSymbol& top, std::string_view prefix) {
        top_elided_ = prefix.empty();
        lower_instance(top, prefix, Pass::Collect, nullptr, top.name);
        // Between the passes: Collect has just enumerated every assertion and
        // said whether the design calls an LRM 20.12 control task, and the
        // scope tree it built is now frozen, so the control state can be
        // allocated into the right scope. Emit needs it to already exist --
        // both the monitors that read it and the tasks that write it lower
        // there, in an order neither can depend on.
        alloc_assert_control();
        // Classify reuses the scope tree Collect built (Emit has not yet moved
        // it out); it only reads node pointers to walk children in order.
        lower_instance(top, prefix, Pass::Classify, &top_scope_, top.name);
        lower_instance(top, prefix, Pass::Emit, &top_scope_, top.name);
        emit_wire_resolvers();
        // Before finalize_preinit, which closes the process the seeds go into.
        finalize_sva_history();
        finalize_preinit();
        finalize_sva_sampling();
        module_.add_top(std::move(top_scope_));
    }

    // Register the persistent state a package or the `$unit` compilation-unit
    // scope declares (LRM 6.8): a package/$unit variable has no instance
    // multiplicity, so it gets exactly one signal, shared by every top instance
    // that references it. Must run once, on a Lowerer of its own, before any
    // top's own Lowerer starts (see lower_compilation) so `sigmap()` can seed
    // every top's map with these symbols; its own declaration initializers land
    // in this Lowerer's PreInit process, so a package variable initializes
    // exactly once regardless of how many tops import it.
    void lower_globals(const Compilation& comp, const RootSymbol& root) {
        for (const PackageSymbol* pkg : comp.getPackages()) {
            collect_global_scope_signals(*pkg);
        }
        for (const CompilationUnitSymbol* unit : root.compilationUnits) {
            collect_global_scope_signals(*unit);
        }
        finalize_preinit();
    }

    const ankerl::unordered_dense::map<const ValueSymbol*, ir::Signal>& sigmap() const {
        return sigmap_;
    }

    // Seed this Lowerer's symbol->signal map with globally-shared entries
    // (package / $unit variables) collected by lower_globals, so references to
    // them resolve through the ordinary signal_of path with no special casing.
    void seed_signals(const ankerl::unordered_dense::map<const ValueSymbol*, ir::Signal>& seed) {
        for (const auto& [sym, sig] : seed) {
            sigmap_[sym] = sig;
        }
    }

    // Point this top's Lowerer at the shared globals Lowerer (the one
    // lower_globals ran on), so a package/$unit-scope subroutine call can
    // delegate its lowering there instead of duplicating it per top (see
    // function_id's is_global_subroutine check). `g` must outlive every call
    // made through this Lowerer.
    void set_globals(Lowerer* g) {
        globals_ = g;
    }

    // Point this Lowerer at the inference verdicts the analysis pass produced
    // (LRM 16.14.6). Null when the pass did not run -- lowering then only accepts
    // an explicit clocking event, which is a refusal rather than a wrong answer.
    // `clocks` must outlive every call made through this Lowerer.
    void set_inferred_clocks(const InferredClockMap* clocks) {
        inferred_clocks_ = clocks;
    }

    // Diagnostics for members this Lowerer recovered past, and whether it did so
    // at all. Drained by lower_compilation once the walk finishes.
    [[nodiscard]] std::span<const Diagnostic> recovered_diags() const {
        return diags_;
    }
    [[nodiscard]] bool poisoned() const {
        return poisoned_;
    }

private:
    // Lower the non-signal members of a scope (an instance body or a generate
    // block) into processes: continuous assigns, procedural blocks, child
    // instances, and nested generate constructs. `self_prefix` is the
    // hierarchical name prefix of `scope`; `self_mul` is the enclosing instance's
    // time multiplier, restored after a child instance recurses. Signals are
    // already registered by collect_signals, which walked the same generate tree.
    void lower_members(const Scope&       scope,
                       const std::string& self_prefix,
                       uint64_t           self_mul,
                       Pass               pass,
                       ir::InstanceScope& node,
                       size_t&            child_cursor) {
        // prefix_ / scope_ hold this level's values on entry to each iteration:
        // set by the caller and restored after any case that descends and changes
        // them, so signal-creating process lowering always sees this level. In
        // Collect only the structural cases (instances / generate constructs) do
        // work — signals were registered by collect_signals; behavioral members
        // lower in Emit. `child_cursor` walks this scope's node.children in the
        // order Collect pushed them, so Emit hands each recursion its own node.
        const bool emit = pass == Pass::Emit;
        // Continuous drivers (assign / net init / gate / port copy) run in both
        // Classify (record driver regions, detect multi-driver nets) and Emit
        // (store, routing resolved nets to slots); behavioral-only members
        // (procedural blocks, variable initializers) run in Emit alone.
        const bool driver_pass = pass != Pass::Collect;
        cur_pass_              = pass;
        for (const Symbol& m : scope.members()) {
            cur_range_ = slang::SourceRange{ m.location, m.location };
            switch (m.kind) {
                case SymbolKind::ContinuousAssign:
                    if (driver_pass)
                        recover([&] { lower_continuous_assign(m.as<ContinuousAssignSymbol>()); });
                    break;
                case SymbolKind::ProceduralBlock:
                    // Collect: register a hidden force_site signal per whole-var
                    // `force` target so writers gate in Emit (LRM 10.6.2), and
                    // enumerate the concurrent assertions / control tasks the
                    // block holds (LRM 20.12, see scan_assert_control).
                    if (pass == Pass::Collect) {
                        scan_force_targets(m.as<ProceduralBlockSymbol>().getBody());
                        scan_assert_control(m.as<ProceduralBlockSymbol>());
                    } else if (emit)
                        recover([&] { lower_procedural_block(m.as<ProceduralBlockSymbol>()); });
                    break;
                case SymbolKind::Variable:
                    // Storage was registered by collect_signals; here only a
                    // declaration initializer (LRM 6.8) needs lowering, into the
                    // pre-init process.
                    if (emit)
                        recover([&] { lower_var_initializer(m.as<VariableSymbol>()); });
                    break;
                case SymbolKind::Net:
                    // Storage was registered by collect_signals; a net declaration
                    // assignment (`wire w = expr`) is a continuous assignment.
                    if (driver_pass)
                        recover([&] { lower_net_initializer(m.as<NetSymbol>()); });
                    break;
                case SymbolKind::Instance: {
                    const InstanceSymbol& child = m.as<InstanceSymbol>();
                    // Emit wires ports after the child recurses: a connection's
                    // parent-side expression resolves against signals in this
                    // (parent) body. Recursion leaves prefix_ at the child level,
                    // so restore it before wiring.
                    ir::InstanceScope* child_node = driver_pass ? &node.children[child_cursor++] : nullptr;
                    // prec_over_tick_ is only changed by lower_instance and is the
                    // enclosing value here (unchanged since entry / last restore),
                    // so save it locally rather than threading a second param.
                    const uint64_t self_prec = prec_over_tick_;
                    lower_instance(child, self_prefix + std::string(child.name) + ".", pass, child_node, child.name);
                    prefix_         = self_prefix;
                    scope_          = &scope;
                    time_mul_       = self_mul;
                    prec_over_tick_ = self_prec;
                    if (driver_pass)
                        wire_ports(child);
                    break;
                }
                case SymbolKind::GenerateBlock: {
                    // A conditional/bare generate block elaborated to a single
                    // scope. An unmatched if/case branch is uninstantiated and
                    // contributes nothing (its body is not part of the design).
                    const auto& gb = m.as<GenerateBlockSymbol>();
                    if (!gb.isUninstantiated) {
                        // A generate block folds no scope node of its own, so its
                        // name segment accumulates into node_rel_ to keep the
                        // enclosed instances' node names unique (see
                        // lower_instance / lower_generate_block).
                        const std::string saved_node_rel = node_rel_;
                        node_rel_ += std::string(gb.getExternalName()) + ".";
                        lower_generate_block(
                          gb, self_prefix + gb.getExternalName() + ".", self_mul, pass, node, child_cursor);
                        node_rel_ = saved_node_rel;
                        prefix_   = self_prefix;
                        scope_    = &scope;
                    }
                    break;
                }
                case SymbolKind::GenerateBlockArray: {
                    // A loop generate: one entry block per genvar iteration, named
                    // <array>[<index>] so flattened signal paths stay unique.
                    const auto& ga = m.as<GenerateBlockArraySymbol>();
                    for (const GenerateBlockSymbol* e : ga.entries) {
                        if (e->isUninstantiated) {
                            continue;
                        }
                        const std::string saved_node_rel = node_rel_;
                        node_rel_ += gen_entry_name(ga, *e) + ".";
                        lower_generate_block(
                          *e, self_prefix + gen_entry_name(ga, *e) + ".", self_mul, pass, node, child_cursor);
                        node_rel_ = saved_node_rel;
                    }
                    prefix_ = self_prefix;
                    scope_  = &scope;
                    break;
                }
                case SymbolKind::PrimitiveInstance:
                    if (driver_pass)
                        recover([&] { lower_gate(m.as<PrimitiveInstanceSymbol>()); });
                    break;
                case SymbolKind::InstanceArray: {
                    // An array of instances — gate primitives (LRM 28.3.6) or
                    // modules/interfaces (LRM 23.3.6). Slang has already
                    // elaborated one leaf symbol per element with per-instance
                    // bit-sliced connections, so this only needs to walk to
                    // the leaves and lower each like its scalar counterpart.
                    lower_instance_array(
                      m.as<InstanceArraySymbol>(), self_prefix, scope, self_mul, pass, node, child_cursor);
                    prefix_   = self_prefix;
                    scope_    = &scope;
                    time_mul_ = self_mul;
                    break;
                }
                // Known-inert members: elaboration artifacts and declarations
                // that bear no simulation behavior of their own. Ports are wired
                // by wire_ports; parameters/types/genvars are resolved by slang;
                // subroutines lower on demand at call sites; statement blocks
                // lower with their enclosing procedure; elab system tasks were
                // already issued as elaboration diagnostics.
                case SymbolKind::Port:
                // Interface members with no simulation behavior of their own.
                // An interface body is walked when lower_instance recurses into
                // the interface instance; a Modport is a named view (LRM 25.5),
                // an InterfacePort/ModportPort is a reference proxy resolved at
                // use via canonical_value_symbol. Their signals are ordinary
                // Variable/Net members handled above and by collect_signals.
                case SymbolKind::Modport:
                case SymbolKind::InterfacePort:
                case SymbolKind::ModportPort:
                case SymbolKind::Parameter:
                case SymbolKind::TypeParameter:
                case SymbolKind::TypeAlias:
                // `typedef class C;` (LRM 6.18 / 8.27): pure elaboration-time name
                // binding, entirely resolved by slang's own forward-decl machinery
                // (ForwardingTypedefSymbol::addForwardDecl / checkType) before this
                // walk ever sees it. No type, value, or statement content of its
                // own -- the class it names lowers on demand like any other
                // ClassType, via lower_class_type's intern-first symbol-pointer
                // cache, which already treats a forward decl and its later full
                // definition as the same ClassType symbol.
                case SymbolKind::ForwardingTypedef:
                // A class declaration is a type, not a per-instance member: its
                // methods and object body lower on demand when a variable of the
                // class is declared / used (lower_class_type).
                case SymbolKind::ClassType:
                case SymbolKind::GenericClassDef:
                case SymbolKind::TransparentMember:
                case SymbolKind::Genvar:
                case SymbolKind::Subroutine:
                case SymbolKind::StatementBlock:
                case SymbolKind::WildcardImport:
                case SymbolKind::ExplicitImport:
                case SymbolKind::EmptyMember:
                case SymbolKind::ElabSystemTask:
                case SymbolKind::Specparam:
                case SymbolKind::DefParam:
                // A named `sequence` / `property` declaration is a template, not
                // a member with behavior of its own: nothing elaborates until it
                // is instantiated, and slang expands the body with the actual
                // arguments substituted at each use
                // (AssertionInstanceExpression::body), which src/Sva.cpp recurses
                // into. The declaration's own scope holds only formal argument
                // and local variable symbols, and collect_scope_signals descends
                // only into generate blocks, so there is no storage to register
                // for it either.
                case SymbolKind::Sequence:
                case SymbolKind::Property:
                // A `let` is the same kind of template, and an even simpler one:
                // slang expands a let call straight to the substituted
                // Expression rather than wrapping it in an
                // AssertionInstanceExpression (MiscExpressions.cpp:1023-1025), so
                // every use is already an ordinary expression by the time clotho
                // sees it, inside an assertion or out of one.
                case SymbolKind::LetDecl:
                    break;
                // An instance of a module the compilation was told to tolerate
                // not having (CompilationFlags::IgnoreUnknownModules, which the
                // language server's buffer entry point sets so that one file of
                // a design can be analysed on its own). slang deliberately
                // reports nothing for it, so refusing here would restate "the
                // rest of your design is not open" as "clotho does not
                // implement this" -- a false claim, and the loudest kind.
                //
                // Without that flag an unknown module is a genuine error slang
                // has already reported, and anything reaching here is a
                // construct clotho really does not handle, so it still fails.
                case SymbolKind::UninstantiatedDef:
                    if (!scope.getCompilation().hasFlag(slang::ast::CompilationFlags::IgnoreUnknownModules)) {
                        fail("unsupported module member kind=" + std::string(toString(m.kind)));
                    }
                    break;
                default:
                    // Anything else (gate primitives, specify blocks, checkers,
                    // nettype aliases, ...) may carry behavior; refusing loudly
                    // beats silently dropping it (see CLAUDE.md).
                    fail("unsupported module member kind=" + std::string(toString(m.kind)));
            }
        }
    }

    // Lower one generate block's members under `block_prefix`. Genvar values are
    // implicit localparams in the block scope, so const folding and parameter
    // reads resolve them once scope_ points at the block.
    void lower_generate_block(const GenerateBlockSymbol& block,
                              const std::string&         block_prefix,
                              uint64_t                   self_mul,
                              Pass                       pass,
                              ir::InstanceScope&         node,
                              size_t&                    child_cursor) {
        // A generate block gets no scope node of its own: its signals fold into
        // the enclosing instance's scope (with prefixed names), and any instances
        // it contains become children of that instance's node. So `node` /
        // `child_cursor` thread straight through.
        prefix_ = block_prefix;
        scope_  = &block;
        lower_members(block, block_prefix, self_mul, pass, node, child_cursor);
    }

    // Recurse through one (possibly multidimensional) array of instances —
    // gate primitives (LRM 28.3.6) or modules/interfaces (LRM 23.3.6). Slang
    // builds a nested InstanceArraySymbol per extra unpacked dimension (`foo
    // u[3][4] (...)`), each ultimately bottoming out at a leaf symbol that
    // already carries its own bit-sliced port/terminal connections — this
    // only walks to those leaves and lowers each like its scalar counterpart.
    // A module/interface leaf flattens under <array>[<index>], mirroring
    // generate-loop arrays (gen_entry_name); a gate leaf needs no hierarchy
    // bookkeeping of its own.
    void lower_instance_array(const InstanceArraySymbol& arr,
                              const std::string&         self_prefix,
                              const Scope&               parent_scope,
                              uint64_t                   self_mul,
                              Pass                       pass,
                              ir::InstanceScope&         node,
                              size_t&                    child_cursor) {
        const bool driver_pass = pass != Pass::Collect;
        for (const Symbol* elem : arr.elements) {
            switch (elem->kind) {
                case SymbolKind::InstanceArray:
                    lower_instance_array(
                      elem->as<InstanceArraySymbol>(), self_prefix, parent_scope, self_mul, pass, node, child_cursor);
                    break;
                case SymbolKind::PrimitiveInstance:
                    if (driver_pass)
                        lower_gate(elem->as<PrimitiveInstanceSymbol>());
                    break;
                case SymbolKind::Instance: {
                    const InstanceSymbol& child      = elem->as<InstanceSymbol>();
                    ir::InstanceScope*    child_node = driver_pass ? &node.children[child_cursor++] : nullptr;
                    const uint64_t        self_prec  = prec_over_tick_;
                    lower_instance(child,
                                   self_prefix + instance_array_element_name(child) + ".",
                                   pass,
                                   child_node,
                                   instance_array_element_name(child));
                    prefix_         = self_prefix;
                    scope_          = &parent_scope;
                    time_mul_       = self_mul;
                    prec_over_tick_ = self_prec;
                    if (driver_pass)
                        wire_ports(child);
                    break;
                }
                default:
                    // A checker instance array: checkers aren't lowered at
                    // all today, so fail the same way a lone one would.
                    fail("unsupported instance array element kind=" + std::string(toString(elem->kind)));
            }
        }
    }

    // Hierarchical-path segment for one instance-array element: <array>[<i0>]
    // [<i1>].... Mirrors slang's own hierarchical-path formatting (slang's
    // Symbol::getHierarchicalPath): arrayPath holds one canonical (always
    // zero-based) index per dimension, and adding each dimension's lower
    // bound recovers the source-code index regardless of whether that
    // dimension's range counts up or down.
    static std::string instance_array_element_name(const InstanceSymbol& elem) {
        std::string                                 name(elem.getArrayName());
        slang::SmallVector<slang::ConstantRange, 4> dims;
        elem.getArrayDimensions(dims);
        SLANG_ASSERT(dims.size() == elem.arrayPath.size());
        for (size_t i = 0; i < dims.size(); i++) {
            name += '[';
            name += std::to_string(int32_t(elem.arrayPath[i]) + dims[i].lower());
            name += ']';
        }
        return name;
    }

    // Hierarchical-path segment for one loop-generate entry: <array>[<index>].
    // The entry's own name is empty; the genvar value (its arrayIndex) supplies
    // the subscript.
    static std::string gen_entry_name(const GenerateBlockArraySymbol& array, const GenerateBlockSymbol& entry) {
        std::string name = array.getExternalName();
        if (entry.arrayIndex != nullptr) {
            name += '[';
            name += entry.arrayIndex->toString(slang::LiteralBase::Decimal, /*includeBase=*/false);
            name += ']';
        }
        return name;
    }

    // Source extent of the construct currently being lowered, tracked at the
    // statement / expression / member-declaration dispatch boundaries so an
    // unsupported-construct guard can point the user at the offending construct
    // without every one of the ~290 `fail` sites threading a location by hand.
    // A range rather than a point so a diagnostic can highlight the whole
    // construct; `cur_loc()` is the start, for the runtime banner helpers.
    slang::SourceRange cur_range_{};

    [[nodiscard]] slang::SourceLocation cur_loc() const {
        return cur_range_.start();
    }

    // Record a non-fatal finding. Shares the channel `recover` fills, so a
    // consumer sees analysis findings and recovered failures in walk order,
    // interleaved as encountered rather than sorted into two groups.
    //
    // Severity is fixed at the call site for now. The three severity policies of
    // design §3.4 (simulation / synthesis / lint) are the mechanism that will
    // re-rank these per consumer, and `DiagnosticOrigin::Analysis` is the field
    // they will key on -- a mismatch risk should be an error in a synthesis run
    // and a warning in a linter, without touching Clotho's own hard limits.
    void report(Severity sev, std::string code, std::string msg, ir::SourceSpan span) {
        diags_.push_back(Diagnostic{ .severity = sev,
                                     .origin   = DiagnosticOrigin::Analysis,
                                     .code     = std::move(code),
                                     .message  = std::move(msg),
                                     .span     = span });
    }

    [[noreturn]] void fail(std::string msg) {
        throw LowerError{ std::move(msg), to_source_span(cur_range_) };
    }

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
    //    builds into an `ir::Builder` local to its own lowering function and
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
        const std::optional<ir::Builder::Mark> pre = had_preinit ? std::optional{ preinit_->mark() } : std::nullopt;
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
            diags_.push_back(Diagnostic{ .severity = Severity::Error,
                                         .origin   = DiagnosticOrigin::Unsupported,
                                         .code     = "unsupported-construct",
                                         .message  = e.message,
                                         .span     = e.span });
            poisoned_ = true;
        }
    }

    ir::SourceLoc loc(const Expression& e) const {
        return to_source_loc(e.sourceRange.start());
    }
    ir::SourceLoc loc(const Statement& s) const {
        return to_source_loc(s.sourceRange.start());
    }

    // Lower an index expression, recording its full source extent alongside the
    // usual point. An index is the one operand a diagnostic wants to UNDERLINE
    // rather than point at -- `--sanitize=bounds` highlights the whole index the
    // user wrote -- and the extent is sparse in the IR, so only these get one.
    ir::Index lower_index(const Expression& e, ir::Builder& b) {
        const ir::Index i = lower_expr(e, b);
        b.set_end(i, to_source_loc(e.sourceRange.end()));
        return i;
    }

    // Full source extent of a symbol's declaring syntax, or a degenerate span at
    // its name location when it has none (a compiler-synthesized symbol). This is
    // what gives a process or a subroutine a real extent rather than a point.
    static ir::SourceSpan span_of(const Symbol& sym) {
        if (const slang::syntax::SyntaxNode* syn = sym.getSyntax(); syn != nullptr) {
            return to_source_span(syn->sourceRange());
        }
        const ir::SourceLoc l = to_source_loc(sym.location);

        return ir::SourceSpan{ l, l };
    }

    // The compile-time banner prefix "<file>:<line>: <task>" for a $finish /
    // $stop (LRM §20.2). The location is resolved here (the backend is
    // slang-free); the runtime appends " called at <time>".
    std::string finish_banner(const Expression& call, std::string_view task) const {
        const slang::SourceManager* sm = scope_->getCompilation().getSourceManager();
        const slang::SourceLocation sl = call.sourceRange.start();
        return std::string(sm->getFileName(sl)) + ":" + std::to_string(sm->getLineNumber(sl)) + ": " +
               std::string(task);
    }

    // Compile-time "<file>:<line>: " banner prefix at a source location. The
    // runtime appends the descriptive message and the simulation time (e.g.
    // rt_finish, rt_severity, the Observed-region case-violation report).
    std::string banner_at(slang::SourceLocation sl) const {
        const slang::SourceManager* sm = scope_->getCompilation().getSourceManager();
        return std::string(sm->getFileName(sl)) + ":" + std::to_string(sm->getLineNumber(sl)) + ": ";
    }

    // Banner for a unique/priority case or if violation, located at the statement.
    std::string case_banner(const CaseStatement& c) const {
        return banner_at(c.sourceRange.start());
    }

    // -- Types --

    ir::Ref lower_type(const slang::ast::Type& type) {
        const slang::ast::Type& ct = type.getCanonicalType();
        if (ct.isVoid()) {
            return module_.pool.void_type;
        }
        if (const auto* arr = ct.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
            // Fixed-size unpacked array (memory). Recurse on the element (a nested
            // unpacked array gives a multidimensional memory; otherwise an integral
            // element). Bounds come straight from the declared range.
            const slang::ConstantRange r = arr->range;
            if (r.left < 0 || r.right < 0) {
                // TODO: negative element-index bounds (e.g. arr[-1:1]). The ir Type
                // stores bounds as uint32; supporting them needs signed normalization
                // in the backend element-select. Rare in RTL memories.
                fail("unpacked array with negative index bounds is not supported");
            }
            if (arr->elementType.getCanonicalType().isEvent()) {
                // An event lowers to a 1-bit placeholder whose trigger state is a
                // separate static per-event timestamp, so an event under an array
                // dimension would declare fine but have no trigger/wait machinery
                // (every use already fails; the declaration must too).
                // TODO: event arrays (need per-element trigger state, LRM 15.5).
                fail("unpacked array of events is not supported");
            }
            ir::Type t;
            t.kind    = ir::Type::Kind::UnpackedArray;
            t.element = lower_type(arr->elementType);
            t.left    = static_cast<uint32_t>(r.left);
            t.right   = static_cast<uint32_t>(r.right);
            return module_.pool.put(ir::Item{ t });
        }
        if (const auto* da = ct.as_if<slang::ast::DynamicArrayType>()) {
            // Dynamic array (LRM 7.5): a heap-backed rt_dynarr handle. Phase 1
            // restricts the element to a POD scalar (integral or real) — a single
            // per-element slot; string / aggregate / nested variable-size elements
            // need per-element deinit/copy and are a documented follow-up.
            const slang::ast::Type& et = da->elementType.getCanonicalType();
            if (!et.isIntegral() && !et.isFloating() && !et.isString()) {
                // TODO: dynamic array of struct / array / nested dynamic-array /
                // queue / associative element. The rt_elem_ops runtime lifecycle
                // already supports nested containers; the remaining work is the
                // element-select lvalue plumbing (handle-element OOB semantics)
                // and, for aggregates, whole-element rvalue staging.
                fail("dynamic array element type is not supported (only integral / "
                     "real / string elements)");
            }
            ir::Type t;
            t.kind    = ir::Type::Kind::DynArray;
            t.element = lower_type(da->elementType);

            return module_.pool.put(ir::Item{ t });
        }
        if (const auto* qt = ct.as_if<slang::ast::QueueType>()) {
            // Queue (LRM 7.10): a heap-backed rt_queue ring handle. Phase-1
            // restricts the element to a POD scalar (integral or real), same as
            // dynamic arrays — managed elements need per-element lifecycle.
            const slang::ast::Type& et = qt->elementType.getCanonicalType();
            if (!et.isIntegral() && !et.isFloating() && !et.isString()) {
                // TODO: queue of struct / array / nested dynamic-array / queue /
                // associative element. The rt_elem_ops runtime lifecycle already
                // supports nested containers; the remaining work is the
                // element-select lvalue plumbing (handle-element OOB semantics)
                // and, for aggregates, whole-element rvalue staging.
                fail("queue element type is not supported (only integral / real / "
                     "string elements)");
            }
            ir::Type t;
            t.kind    = ir::Type::Kind::Queue;
            t.element = lower_type(qt->elementType);
            // maxBound is the `[$:N]` max index (0 == unbounded); stored in left.
            t.left = qt->maxBound;

            return module_.pool.put(ir::Item{ t });
        }
        if (const auto* aa = ct.as_if<slang::ast::AssociativeArrayType>()) {
            // Associative array (LRM 7.8/7.9): a heap-backed rt_assoc handle
            // (ankerl map + lazy sorted key index). The value element rides the
            // rt_elem_ops descriptor; keys reach the runtime as normalized
            // byte spans built in the backend (docs/design/dynamic-arrays.md
            // §4a). Value element supports integral / real / string and a
            // trivially-copyable (POD-leaf) unpacked struct / fixed array; the
            // a[k] read/write routes a string handle through the OOB sink and an
            // aggregate value through its per-leaf select path. Keys of every kind
            // are supported.
            const slang::ast::Type& et = aa->elementType.getCanonicalType();
            const ir::Ref           er = lower_type(aa->elementType);
            bool                    ok = et.isIntegral() || et.isFloating() || et.isString();
            if (!ok && is_agg_abi_ref(er)) {
                if (is_trivially_copyable(er)) {
                    ok = true;
                } else {
                    // TODO: an unpacked struct / array value with a string or
                    // nested-container leaf needs the kind-4 rt_elem_ops leaf table
                    // plus a per-leaf deep-copy a[k] path.
                    fail("associative array value element that is an unpacked struct "
                         "or array with a string or nested-container leaf is not "
                         "supported");
                }
            }
            if (!ok) {
                // TODO: associative array with a nested variable-size (queue /
                // dynamic / assoc) value element; class-handle values are excluded.
                fail("associative array value element type is not supported (only "
                     "integral / real / string / trivially-copyable unpacked struct "
                     "or array elements)");
            }
            ir::Type t;
            t.kind    = ir::Type::Kind::Assoc;
            t.element = er;
            if (aa->hasWildcardIndexType()) {
                // Wildcard index (`[*]`): keys are unsigned integral of arbitrary
                // size, normalized to a fixed 64-bit form. `fields_id` names a
                // canonical unsigned placeholder; `right` flags wildcard.
                t.right     = 1;
                t.fields_id = static_cast<uint32_t>(make_int_type(64, false, false));
            } else {
                const slang::ast::Type& kt = aa->indexType->getCanonicalType();
                if (kt.isClass()) {
                    // TODO: class-handle keys (LRM 7.8.3) — ordering is
                    // unspecified and entangles with class object lifetime.
                    fail("associative array with a class-handle key is not supported");
                }
                if (!kt.isIntegral() && !kt.isString()) {
                    fail("associative array key type is not supported (integral, "
                         "enum, packed, string, or wildcard [*])");
                }
                // Typed integral keys of any width normalize via the backend's
                // per-byte big-endian emit (wide keys included). String keys pass
                // their bytes through. Both are handled downstream.
                t.right     = 0;
                t.fields_id = static_cast<uint32_t>(lower_type(*aa->indexType));
            }

            return module_.pool.put(ir::Item{ t });
        }
        if (ct.isUnpackedArray()) {
            // TODO: associative arrays are handled above; any other unpacked
            // array kind reaching here is unhandled.
            fail("associative arrays are not supported");
        }
        if (ct.isString()) {
            return module_.pool.string_type;
        }
        if (ct.isFloating()) {
            // realtime is synonymous with real (LRM 6.12); both canonicalize to
            // the pool's real type.
            const auto& ft = ct.as<slang::ast::FloatingType>();
            return ft.floatKind == slang::ast::FloatingType::ShortReal ? module_.pool.shortreal_type
                                                                       : module_.pool.real_type;
        }
        if (ct.isStruct()) {
            // Checked ahead of the isIntegral() fallback below: PackedStructType
            // derives IntegralType in slang (LRM 7.2.1 - a packed struct is a
            // single bit-vector value), so without this branch a packed struct
            // would silently fall through to make_int_type and lose its field
            // identity (member access / assignment patterns need it; whole-
            // object declare/assign works either way since the storage is the
            // same bit-vector shape).
            if (const auto cached = struct_type_cache_.find(&ct); cached != struct_type_cache_.end()) {
                return cached->second;
            }

            const bool   is_packed = !ct.isUnpackedStruct();
            const Scope& body      = is_packed ? static_cast<const Scope&>(ct.as<slang::ast::PackedStructType>())
                                               : static_cast<const Scope&>(ct.as<slang::ast::UnpackedStructType>());
            std::vector<ir::FieldRow> fields;
            for (const auto& f : body.membersOfType<slang::ast::FieldSymbol>()) {
                if (!is_packed && f.getType().getCanonicalType().isEvent()) {
                    // Same as the array-of-event guard above: the member would
                    // declare as an inert 1-bit placeholder with no trigger state.
                    // TODO: event struct members (LRM 15.5).
                    fail("event struct member is not supported");
                }
                // Packed member: `bitOffset` is the field's bit position. Unpacked
                // member: addressed by declaration index (`fieldIndex`), no flat
                // offset — store the index so the field table is self-describing.
                fields.push_back(
                  { f.name, lower_type(f.getType()), is_packed ? static_cast<uint32_t>(f.bitOffset) : f.fieldIndex });
            }

            ir::Type t;
            t.kind      = ir::Type::Kind::Struct;
            t.is_signed = is_packed && ct.isSigned();
            t.is_packed = is_packed;
            // Packed: the whole-value scalar domain / width (shares PackedArray
            // layout; a packed struct with any 4-state member is wholly 4-state
            // per LRM 7.2.1, so the single domain is exact). Unpacked: element /
            // bounds are meaningless — each member's domain lives in its own
            // field-table type, so no flattened whole-struct domain exists; the
            // element stays void so no consumer can mistake it for one.
            t.element =
              is_packed ? (ct.isFourState() ? module_.pool.logic_type : module_.pool.bit_type) : module_.pool.void_type;
            t.left      = is_packed ? ct.getBitWidth() - 1 : 0;
            t.right     = 0;
            t.fields_id = module_.pool.intern_struct_fields(std::move(fields));

            const ir::Ref ref = module_.pool.put(ir::Item{ t });
            struct_type_cache_.emplace(&ct, ref);

            return ref;
        }
        if (ct.isPackedUnion()) {
            // A packed union (LRM 7.3.1) is a single bit-vector value whose members
            // all overlay the least-significant bits (every member is the same
            // width). Like a packed struct it derives IntegralType in slang, so this
            // branch must sit ahead of the isIntegral() fallback or the union loses
            // its field identity (member access needs it). Reuses Kind::Struct with
            // is_packed=true: every field sits at bit_offset 0, so the packed
            // member-select path (a constant PartSelect) produces correct
            // reads/writes with no backend changes. Unpacked unions are a separate,
            // larger change (overlapping aggregate storage) and stay loud-failed.
            const auto& ut = ct.as<slang::ast::PackedUnionType>();
            if (const auto cached = struct_type_cache_.find(&ct); cached != struct_type_cache_.end()) {
                return cached->second;
            }

            // A tagged packed union (LRM 7.3.2) is still a flat bit-vector, just
            // with the tag reserved in the high `tagBits` bits — slang's
            // getBitWidth() already includes them, and every member payload
            // still overlays the LSB (bit_offset 0), so the same flat path
            // lowers it. The tag high bits are set by the `tagged` setter /
            // member-write and tested by pattern matching (docs/design/
            // tagged-unions.md); a `void` member has no payload and lowers to a
            // void field placeholder that is never part-selected.
            std::vector<ir::FieldRow> fields;
            for (const auto& f : static_cast<const Scope&>(ut).membersOfType<slang::ast::FieldSymbol>()) {
                fields.push_back({ f.name, lower_type(f.getType()), 0 });
            }

            ir::Type t;
            t.kind      = ir::Type::Kind::Struct;
            t.is_signed = ct.isSigned();
            t.is_packed = true;
            t.is_union  = true;
            t.element   = ct.isFourState() ? module_.pool.logic_type : module_.pool.bit_type;
            t.left      = ct.getBitWidth() - 1;
            t.right     = 0;
            t.fields_id = module_.pool.intern_struct_fields(std::move(fields));

            const ir::Ref ref = module_.pool.put(ir::Item{ t });
            struct_type_cache_.emplace(&ct, ref);

            return ref;
        }
        if (ct.isUnpackedUnion()) {
            // An unpacked union (LRM 7.3) overlays members of possibly different
            // sizes at the same storage. LRM 7.3 does not fix a bit-level overlay
            // for the unpacked case (unlike the packed union of 7.3.1), so Clotho
            // picks the natural, hardware/verilator-matching one: a single flat
            // plane value sized to the widest member, every member overlaying the
            // least-significant bits. This lowers identically to a packed union
            // (Kind::Struct, is_packed, all field bit_offsets 0) — a member select
            // is a low part-select, a narrower member write leaves the high bits
            // untouched — and so reuses the whole packed value path (storage, NBA,
            // VCD, change detection) with no aggregate machinery. Members are
            // restricted to integral (packed) types: a real / string / unpacked
            // aggregate member has no flat-bit overlay and is gated loud.
            const auto& ut = ct.as<slang::ast::UnpackedUnionType>();
            if (const auto cached = struct_type_cache_.find(&ct); cached != struct_type_cache_.end()) {
                return cached->second;
            }

            std::vector<ir::FieldRow> fields;
            uint32_t                  max_width = 0;
            uint32_t                  nmembers  = 0;
            bool                      four      = false;
            for (const auto& f : static_cast<const Scope&>(ut).membersOfType<slang::ast::FieldSymbol>()) {
                ++nmembers;
                const slang::ast::Type& mt = f.getType().getCanonicalType();
                if (mt.isVoid()) {
                    // A tagged union (LRM 7.3.2) may carry a `void` member: no
                    // payload, only a tag encoding. Lowered as a void field
                    // placeholder that is never part-selected.
                    fields.push_back({ f.name, module_.pool.void_type, 0 });
                    continue;
                }
                if (!mt.isIntegral()) {
                    // TODO: unpacked-union member that is not a flat bit-vector
                    // (real / string / unpacked struct or array / dynamic array /
                    // queue / class) — no defined bit-level overlay (LRM 7.3). For
                    // a tagged union this is the Phase 3 gap (docs/design/
                    // tagged-unions.md).
                    fail("unpacked union member must be an integral type");
                }
                max_width = std::max<uint32_t>(max_width, mt.getBitWidth());
                four |= mt.isFourState();
                // Every member overlays the LSB (bit_offset 0).
                fields.push_back({ f.name, lower_type(f.getType()), 0 });
            }

            // A tagged unpacked union reserves high tag bits, laid out above the
            // widest member's payload — the same {tag, payload} bit layout a
            // packed tagged union gets from slang, synthesized here since the
            // unpacked union has no slang-dictated width. tagBits = ceil(log2 n).
            const uint32_t tag_bits =
              ut.isTagged && nmembers > 1 ? static_cast<uint32_t>(std::bit_width(nmembers - 1)) : 0;

            ir::Type t;
            t.kind      = ir::Type::Kind::Struct;
            t.is_packed = true;
            t.is_union  = true;
            t.element   = four ? module_.pool.logic_type : module_.pool.bit_type;
            t.left      = max_width + tag_bits - 1;
            t.right     = 0;
            t.fields_id = module_.pool.intern_struct_fields(std::move(fields));

            const ir::Ref ref = module_.pool.put(ir::Item{ t });
            struct_type_cache_.emplace(&ct, ref);

            return ref;
        }
        if (ct.isEvent()) {
            // Named event (LRM 15.5): no data value. Modeled as a 1-bit logic
            // placeholder signal whose only role is to own wait queues; the
            // trigger state lives in a separate per-event timestamp. See
            // docs/design/named-events.md.
            return module_.pool.logic_type;
        }
        if (ct.isCHandle()) {
            // chandle (LRM 6.14): an opaque pointer-width handle. Lowered as a
            // 2-state 64-bit value — the only legal operations are null /
            // assignment / equality (slang rejects arithmetic), all integer ops on
            // the handle bits. Enables DPI chandle args (marshaled to/from void*).
            return make_int_type(64, false, false);
        }
        if (ct.isClass()) {
            return lower_class_type(ct.as<slang::ast::ClassType>());
        }
        if (ct.isVirtualInterface()) {
            // TODO: virtual interface (LRM 25.9) — a runtime handle to an
            // interface instance. Needs a handle slot plus either static
            // single-binding resolution or a runtime-indexable subscribe path
            // for `@(vif.sig)`. See docs/design/interfaces.md (deferred).
            fail("virtual interface is not supported");
        }
        if (!ct.isIntegral()) {
            // TODO: string / class types.
            fail("unsupported non-integral type");
        }

        return make_int_type(ct.getBitWidth(), ct.isFourState(), ct.isSigned());
    }

    // Lower a class type (LRM 8) to a Kind::Class reference type. A class variable
    // holds a handle (a pointer, stored as a 2-state 64-bit value); the object body
    // layout is the property table, reused from the struct Field machinery but
    // NOMINAL (each class gets a fresh, never-deduped fields_id, so two structurally
    // identical classes — even two empty ones — never unify). Cached per ClassType
    // symbol; the class Ref is interned BEFORE its properties are lowered, so a
    // self-referential property (`class Node; Node next; endclass`) resolves through
    // the handle indirection with no fixpoint. See docs/design/classes.md.
    ir::Ref lower_class_type(const slang::ast::ClassType& clt) {
        if (const auto cached = class_type_cache_.find(&clt); cached != class_type_cache_.end()) {
            return cached->second;
        }
        // `semaphore` (LRM 15.3), `mailbox #(T)` (LRM 15.4), `process` (LRM 9.7)
        // and `std::weak_reference` (LRM 8.30) are built-in classes slang
        // synthesizes into the `std` package. Slang builds their *signatures* only
        // -- every method is a bodyless prototype whose semantics the simulator is
        // expected to supply -- so lowering one walks into a method with no
        // statements and no formals to bind, and used to die on an out-of-range
        // formal index instead of saying anything. Each needs a real runtime: a key
        // count plus a wait queue for a semaphore, a bounded FIFO with blocking
        // put/get/peek for a mailbox, per-process control for `process`.
        //
        // TODO: built-in std classes (semaphore / mailbox / process /
        // weak_reference) -- need the runtime support described above.
        if (const slang::ast::Scope* parent = clt.getParentScope();
            parent != nullptr && parent->asSymbol().kind == SymbolKind::Package && parent->asSymbol().name == "std") {
            fail("the built-in '" + std::string(clt.name) + "' class is not supported");
        }
        // Phase 3 features (docs/design/classes.md §2): guarded loud per CLAUDE.md.
        if (clt.isInterface) {
            // TODO: interface classes (`interface class` / `implements`) — M4.
            fail("interface classes are not supported");
        }
        // An abstract class (`virtual class`) is lowered normally (it can be a
        // handle type and a base); slang rejects a direct `new` on it (LRM 8.21),
        // and its pure-virtual slots are handled in compute_vtable.
        //
        // A parameterized class (`class C #(...)`, LRM 8.25) needs no special
        // handling: slang monomorphizes each `C#(args)` into a distinct, fully
        // parameter-substituted ClassType (genericClass points back to the generic
        // definition). Each specialization lowers here as an independent nominal
        // class — distinct members, methods (own FunctionIds), and static storage
        // (own ClassPropertySymbols → own signals), keyed per ClassType by
        // class_type_cache_. So a `genericClass != nullptr` specialization is just a
        // normal class from this point on.
        // Intern-first: reserve the field slot and build the class Ref before
        // lowering the base or properties, so a self-handle resolves via the cache.
        const uint32_t fid = module_.pool.reserve_struct_fields();
        ir::Type       t;
        t.kind      = ir::Type::Kind::Class;
        t.fields_id = fid;
        // Single inheritance (LRM 8.13): the object body lays the base's
        // properties FIRST (prefix layout), so an upcast is the same pointer and an
        // inherited property keeps its base-relative field index in every derived
        // class. `element` records the base-class Ref (Invalid for a root class);
        // the base is lowered first so its (already flattened) field table exists.
        ir::Ref base_ref = ir::Ref::Invalid;
        if (const slang::ast::Type* base = clt.getBaseClass()) {
            base_ref = lower_class_type(base->getCanonicalType().as<slang::ast::ClassType>());
        }
        t.element         = base_ref;
        const ir::Ref ref = module_.pool.put(ir::Item{ t });
        class_type_cache_.emplace(&clt, ref);

        std::vector<ir::FieldRow> fields;
        uint32_t                  idx = 0;
        // Copy the base's flattened property table as the prefix. The base's own
        // base chain is already flattened into its table by this same recursion,
        // so one level of copy suffices for arbitrary depth. Inherited props keep
        // their base-relative index (already in class_prop_index_ from lowering the
        // base), which prefix layout makes valid in this derived body too.
        if (base_ref != ir::Ref::Invalid) {
            const auto& bt = std::get<ir::Type>(module_.pool.get(base_ref));
            for (const ir::Field& bf : module_.pool.struct_fields(bt.fields_id)) {
                fields.push_back({ module_.pool.field_name(bf), bf.type, idx });
                ++idx;
            }
        }
        for (const auto& prop : clt.membersOfType<slang::ast::ClassPropertySymbol>()) {
            if (prop.lifetime == slang::ast::VariableLifetime::Static) {
                // A static property (LRM 8.9) is ONE slot shared across all
                // instances, not part of the per-object body — it gets persistent
                // module-signal storage (declare_static_prop), registered lazily on
                // first access. Skip it here.
                continue;
            }
            if (prop.randMode != slang::ast::RandMode::None) {
                // TODO: rand / randc properties and randomize() (Phase 3).
                fail("rand / randc class properties are not supported");
            }
            if (prop.getType().getCanonicalType().isEvent()) {
                // TODO: event class properties (LRM 15.5) — the property would
                // declare as an inert placeholder with no trigger state.
                fail("event class property is not supported");
            }
            class_prop_index_.emplace(&prop, idx);
            fields.push_back({ prop.name, lower_type(prop.getType()), idx });
            ++idx;
        }
        module_.pool.set_struct_fields(fid, std::move(fields));

        // Virtual dispatch (LRM 8.20): assign vtable slots and build the concrete
        // dispatch table for a polymorphic class (one with a virtual method in its
        // hierarchy). Non-polymorphic classes get no vtable (no object-body header).
        compute_vtable(clt, ref);

        return ref;
    }

    // True if `m` is a user-declared virtual method (LRM 8.20) — excludes slang's
    // built-in virtual `randomize` (MethodFlags::BuiltIn), not a dispatch target.
    static bool is_user_virtual(const slang::ast::SubroutineSymbol& m) {
        return m.isVirtual() && !m.flags.has(slang::ast::MethodFlags::BuiltIn);
    }

    // Canonical base class of `clt`, or null for a root class.
    static const slang::ast::ClassType* base_class_of(const slang::ast::ClassType& clt) {
        return clt.getBaseClass() != nullptr ? &clt.getBaseClass()->getCanonicalType().as<slang::ast::ClassType>()
                                             : nullptr;
    }

    // The pure-virtual prototype named `name` reachable in `clt`'s hierarchy (LRM
    // 8.21), or null. Used to build a stub for an abstract class's un-overridden
    // slot.
    static const slang::ast::MethodPrototypeSymbol* find_pure_proto(const slang::ast::ClassType& clt,
                                                                    std::string_view             name) {
        for (const slang::ast::ClassType* k = &clt; k != nullptr; k = base_class_of(*k)) {
            for (const auto& p : k->membersOfType<slang::ast::MethodPrototypeSymbol>()) {
                if (p.name == name && p.flags.has(slang::ast::MethodFlags::Pure)) {
                    return &p;
                }
            }
        }
        return nullptr;
    }

    // Assign vtable slots and register the dispatch table of a class (LRM 8.20/8.21).
    // Slots are keyed by method NAME per hierarchy (a base's virtuals take slots
    // 0..k-1; an override — including an implicit one, or the override of a pure
    // prototype whose `getOverride()` slang leaves null — reuses the base slot of the
    // same name; a newly-introduced virtual appends). Name-keying is what lets a pure
    // virtual (a MethodPrototypeSymbol, invisible to membersOfType<SubroutineSymbol>)
    // share a slot with its concrete overrides. The concrete table maps each slot to
    // the most-derived body of that name; a pure slot never overridden (only in an
    // abstract class) is filled by a prototype-built stub, which supplies the slot's
    // signature but is never executed (an abstract class is never `new`'d, so its
    // vtable is never materialized). Called after the base is lowered.
    void compute_vtable(const slang::ast::ClassType& clt, ir::Ref class_ref) {
        const slang::ast::ClassType* base  = base_class_of(clt);
        VtableSlots                  slots = base != nullptr ? class_vslot_[base] : VtableSlots{};
        uint32_t                     size  = static_cast<uint32_t>(slots.size());
        const auto                   introduce =
          [&](std::string_view name, slang::ast::SubroutineKind kind, const slang::ast::Type& ret, bool is_pure) {
              if (kind == slang::ast::SubroutineKind::Task && is_pure) {
                  // A pure virtual task's abstract-class slot would need a task-shaped
                  // (coroutine) stub, not the function stub build_pure_stub emits.
                  // TODO: pure virtual task.
                  fail("pure virtual task is not supported");
              }
              if (is_pure) {
                  // A pure slot's signature source is a stub (below); a non-scalar
                  // return would need the full aggregate/handle return ABI in that
                  // never-called stub. Guard until that is wired.
                  const ir::Ref rt = lower_type(ret);
                  if (is_agg_abi_ref(rt) || is_handle_ref(rt) || ret.getCanonicalType().isString()) {
                      // TODO: pure virtual method with a non-scalar return.
                      fail("pure virtual method with a non-scalar return is not supported");
                  }
              }
              if (!slots.contains(name)) {
                  slots.emplace(name, size++);
              }
          };
        for (const auto& m : clt.membersOfType<slang::ast::SubroutineSymbol>()) {
            if (is_user_virtual(m)) {
                introduce(m.name, m.subroutineKind, m.getReturnType(), /*is_pure=*/false);
            }
        }
        for (const auto& p : clt.membersOfType<slang::ast::MethodPrototypeSymbol>()) {
            if (p.isVirtual()) { // a pure (or extern) virtual prototype
                introduce(p.name, p.subroutineKind, p.getReturnType(), p.flags.has(slang::ast::MethodFlags::Pure));
            }
        }
        class_vslot_[&clt] = slots;
        if (size == 0) {
            return; // non-polymorphic: no vtable, no object-body header
        }
        // Fill each slot with the most-derived body of that name (an override is an
        // override regardless of its own `virtual` keyword — match by name).
        std::vector<ir::FunctionId> table(size);
        std::vector<bool>           filled(size, false);
        for (const slang::ast::ClassType* k = &clt; k != nullptr; k = base_class_of(*k)) {
            for (const auto& m : k->membersOfType<slang::ast::SubroutineSymbol>()) {
                const auto it = slots.find(m.name);
                if (it == slots.end() || filled[it->second]) {
                    continue;
                }
                table[it->second]  = function_id(m);
                filled[it->second] = true;
            }
        }
        // Un-overridden slots: a pure virtual in an abstract class. Fill with a
        // prototype-built stub (the slot's signature source).
        for (const auto& [name, s] : slots) {
            if (filled[s]) {
                continue;
            }
            if (!clt.isAbstract) {
                fail("concrete class has an unimplemented pure virtual method");
            }
            const auto* proto = find_pure_proto(clt, name);
            if (proto == nullptr) {
                fail("internal: pure virtual slot without a prototype");
            }
            table[s] = pure_stub_id(*proto);
        }
        module_.set_vtable(class_ref, std::move(table));
    }

    // The FunctionId of the never-executed stub for a pure virtual prototype (its
    // signature source; see compute_vtable). Cached per prototype.
    ir::FunctionId pure_stub_id(const slang::ast::MethodPrototypeSymbol& proto) {
        const auto it = pure_stub_.find(&proto);
        if (it != pure_stub_.end()) {
            return it->second;
        }
        const ir::FunctionId id = module_.reserve_function();
        pure_stub_[&proto]      = id;
        build_pure_stub(proto, id);
        return id;
    }

    // Build a bodiless stub matching a pure virtual's signature (this + formals ->
    // scalar return, LRM 8.21). The signature comes from the PROTOTYPE, not slang's
    // degenerate associated subroutine (null thisVar / returnValVar, empty args). It
    // returns X and is never called — it only supplies the CallVirtual FunctionType /
    // result type for a dispatch resolved to the pure method on an abstract handle.
    void build_pure_stub(const slang::ast::MethodPrototypeSymbol& proto, ir::FunctionId id) {
        const auto&             owner = proto.getParentScope()->asSymbol().as<slang::ast::ClassType>();
        std::vector<ir::Ref>    param_types;
        std::vector<ir::ArgDir> arg_dirs;
        std::vector<ir::Ref>    local_types;
        // `this` + each formal occupies a frame Local (index == param index), which
        // the backend's emit_copyin copies the parameter into — mirroring
        // build_function. The return Local follows.
        param_types.push_back(lower_class_type(owner)); // `this`
        arg_dirs.push_back(ir::ArgDir::In);
        local_types.push_back(param_types.back());
        for (const slang::ast::FormalArgumentSymbol* fa : proto.getArguments()) {
            const ir::Ref pt = lower_type(fa->getType());
            param_types.push_back(pt);
            arg_dirs.push_back(to_arg_dir(fa->direction));
            local_types.push_back(pt);
        }
        const bool          is_void     = proto.getReturnType().isVoid();
        const ir::Ref       return_type = is_void ? module_.pool.void_type : lower_type(proto.getReturnType());
        ir::Builder         b(module_.pool);
        const ir::SourceLoc el = to_source_loc(proto.location);
        if (is_void) {
            b.ret_void(el);
        } else {
            const uint32_t rl = static_cast<uint32_t>(local_types.size());
            local_types.push_back(return_type);
            const ir::Index rv = b.local(rl, return_type, el);
            b.unary(ir::Inst::Tag::Ret, b.unary(ir::Inst::Tag::Load, rv, el), el);
        }
        module_.set_function(id,
                             ir::Function{ .name        = std::string(proto.name) + ".pure",
                                           .return_type = return_type,
                                           .param_types = std::move(param_types),
                                           .arg_dirs    = std::move(arg_dirs),
                                           .local_types = std::move(local_types),
                                           .span        = span_of(proto),
                                           .ir          = b.finish() });
    }

    // The vtable slot of virtual method `sub` (LRM 8.20), looked up by name in the
    // slot map of its declaring class (walk out to the enclosing ClassType — a pure
    // method's degenerate subroutine nests under its prototype scope). The slot is
    // identical across the hierarchy, so any class containing the name works.
    uint32_t virtual_slot_of(const slang::ast::SubroutineSymbol& sub) {
        return class_vslot_.at(&declaring_class(sub)).at(sub.name);
    }

    // The class scope that declares method `sub` (walk out past a pure method's
    // prototype scope to the enclosing ClassType).
    static const slang::ast::ClassType& declaring_class(const slang::ast::SubroutineSymbol& sub) {
        const slang::ast::Scope* sc = sub.getParentScope();
        while (sc != nullptr && sc->asSymbol().kind != slang::ast::SymbolKind::ClassType) {
            sc = sc->asSymbol().getParentScope();
        }
        return sc->asSymbol().as<slang::ast::ClassType>();
    }

    // The FunctionId whose signature + return type describe a virtual dispatch to
    // `sub` (the CallVirtual/TaskCallVirtual `func`). A concrete method is its own
    // signature; a pure method's degenerate subroutine cannot be lowered, so its
    // prototype stub stands in. This is sourced here (not the receiver's vtable) so
    // it is available even while the receiver class's own vtable is mid-computation
    // — a virtual method whose body virtual-calls a sibling method of the same class.
    ir::FunctionId virtual_sig_id(const slang::ast::SubroutineSymbol& sub) {
        if (!sub.flags.has(slang::ast::MethodFlags::Pure)) {
            return function_id(sub);
        }
        const auto* proto = find_pure_proto(declaring_class(sub), sub.name);
        if (proto == nullptr) {
            fail("internal: pure virtual call without a prototype");
        }
        return pure_stub_id(*proto);
    }

    // True if `call` is a `super.method(...)` call (LRM 8.20): a super call binds
    // STATICALLY to the base method, bypassing virtual dispatch. slang lowers it
    // with a null `thisClass` (an implicit `this`), indistinguishable from a bare
    // in-method call at the AST level, so detect it syntactically: the callee name
    // is a scoped name whose left-most component is the `super` handle.
    static bool is_super_call(const slang::ast::CallExpression& call) {
        const slang::syntax::SyntaxNode* s = call.syntax;
        if (s == nullptr) {
            return false;
        }
        if (s->kind == slang::syntax::SyntaxKind::InvocationExpression) {
            s = s->as<slang::syntax::InvocationExpressionSyntax>().left;
        }
        while (s != nullptr && s->kind == slang::syntax::SyntaxKind::ScopedName) {
            s = s->as<slang::syntax::ScopedNameSyntax>().left;
        }
        return s != nullptr && s->kind == slang::syntax::SyntaxKind::SuperHandle;
    }

    // True if an expression's type is a fixed-size unpacked array (a memory).
    static bool is_unpacked_array(const slang::ast::Expression& e) {
        return e.type->getCanonicalType().as_if<slang::ast::FixedSizeUnpackedArrayType>() != nullptr;
    }

    static bool is_unpacked_array_type(const slang::ast::Type& t) {
        return t.getCanonicalType().as_if<slang::ast::FixedSizeUnpackedArrayType>() != nullptr;
    }

    // True if a type is an unpacked struct (aggregate storage; whole-object ops
    // decompose field-wise, distinct from a packed struct's flat bit-vector).
    static bool is_unpacked_struct(const slang::ast::Type& t) {
        return t.getCanonicalType().isUnpackedStruct();
    }

    // True if a type uses the by-pointer aggregate function-call ABI: any fixed
    // unpacked array or unpacked struct (mirrors the backend is_agg_abi). Distinct
    // from is_aggregate (struct-bearing only), which selects the storage model — a
    // plain array is by-pointer at the ABI but flat in module storage.
    static bool is_agg_abi_type(const slang::ast::Type& t) {
        const slang::ast::Type& ct = t.getCanonicalType();
        return ct.isUnpackedStruct() || ct.as_if<slang::ast::FixedSizeUnpackedArrayType>() != nullptr;
    }

    // True if a type contains an unpacked struct at any nesting depth (a bare
    // struct or an unpacked array whose leaf is one): it is backed by the
    // recursive aggregate model, so whole-object assignment / initialization
    // routes through the aggregate copy path, not the flat scalar/array path.
    static bool is_aggregate(const slang::ast::Type& t) {
        const slang::ast::Type& ct = t.getCanonicalType();
        if (ct.isUnpackedStruct()) {
            return true;
        }
        if (const auto* arr = ct.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
            // A fixed array over a queue / dynamic-array element also takes the
            // recursive aggregate model (its cells are heap handles needing
            // per-cell lifecycle), mirroring the backend's needs_agg_storage.
            const slang::ast::Type& et = arr->elementType.getCanonicalType();
            if (et.as_if<slang::ast::QueueType>() != nullptr || et.as_if<slang::ast::DynamicArrayType>() != nullptr) {
                return true;
            }
            return is_aggregate(arr->elementType);
        }
        return false;
    }

    // True if a type is a fixed-size unpacked array, dynamic array, queue, or
    // associative array: the remaining unpacked container shapes (scalar-element,
    // so not is_aggregate) whose declaration initializer must route through the
    // same element-wise / handle-aware emit_agg_store path as a struct-bearing
    // aggregate, rather than the plain scalar Store fallback (which mis-lowers a
    // `'{...}` or bare `{...}` literal, or a copy from another handle variable,
    // into a raw bit-blast over the container's handle/flat storage).
    static bool is_unpacked_container(const slang::ast::Type& t) {
        const slang::ast::Type& ct = t.getCanonicalType();
        return ct.as_if<slang::ast::FixedSizeUnpackedArrayType>() != nullptr ||
               ct.as_if<slang::ast::DynamicArrayType>() != nullptr ||
               ct.as_if<slang::ast::QueueType>() != nullptr ||
               ct.as_if<slang::ast::AssociativeArrayType>() != nullptr;
    }

    // Store a whole unpacked struct: one blocking store per member (the aggregate
    // has no flat value, so a whole-object copy decomposes field-wise). `lhs_base`
    // is the struct's lvalue; `sty` its interned Kind::Struct type. The RHS is
    // either a `'{...}` assignment pattern (per-field element expressions, already
    // in declaration order and type-converted by slang) or another struct lvalue
    // (member-by-member copy). Members are scalar (nested unpacked struct members
    // are guarded at lower_type), so each store is a plain scalar store.
    void emit_struct_store(ir::Index         lhs_base,
                           ir::Ref           sty,
                           const Expression& rhs,
                           ir::Inst::Tag     tag,
                           ir::Builder&      b,
                           ir::SourceLoc     l) {
        emit_agg_store(lhs_base, sty, rhs, tag, b, l);
    }

    static bool struct_has_field_defaults(const slang::ast::Type& t) {
        const slang::ast::Type& ct = t.getCanonicalType();
        if (!ct.isUnpackedStruct()) {
            return false;
        }
        for (const auto& f : ct.as<slang::ast::UnpackedStructType>().membersOfType<slang::ast::FieldSymbol>()) {
            if (f.getInitializer() != nullptr || struct_has_field_defaults(f.getType())) {
                return true;
            }
        }
        return false;
    }

    // Apply an unpacked struct type's field-level default initializers (see
    // struct_has_field_defaults) to `lhs`, for a variable declared with no
    // initializer of its own: one store per field that declares a default, in
    // declaration order, recursing into a nested struct field that has one of
    // its own. A field with no default (direct or nested) is left alone --
    // its storage already carries the plain power-on value (X / 0) the
    // backend's state initializer set, same as any other uninitialized
    // scalar. `sv_type` is the same struct as `sty`'s interned Kind::Struct
    // (needed alongside it: field initializer expressions and their real
    // types live on the slang AST, not the IR field table).
    void emit_struct_field_defaults(ir::Index               lhs,
                                    ir::Ref                 sty,
                                    const slang::ast::Type& sv_type,
                                    ir::Builder&            b,
                                    ir::SourceLoc           l) {
        const auto& ct  = sv_type.getCanonicalType().as<slang::ast::UnpackedStructType>();
        uint32_t    idx = 0;
        for (const auto& f : ct.membersOfType<slang::ast::FieldSymbol>()) {
            if (const Expression* init = f.getInitializer()) {
                const ir::Index fld_lv = b.member_select(lhs, idx, sty, l);
                const ir::Index rhs    = lower_expr(*init, b);
                if (f.getType().getCanonicalType().isString()) {
                    b.binary(ir::Inst::Tag::Store, fld_lv, rhs, l);
                } else {
                    b.binary(ir::Inst::Tag::Store, fld_lv, coerce(rhs, *init->type, lower_type(f.getType()), b, l), l);
                }
            } else if (struct_has_field_defaults(f.getType())) {
                emit_struct_field_defaults(
                  b.member_select(lhs, idx, sty, l), lower_type(f.getType()), f.getType(), b, l);
            }
            ++idx;
        }
    }

    // True if a type is, or (through unpacked-array nesting) contains, an
    // unpacked struct with a field-level default (struct_has_field_defaults).
    static bool aggregate_has_field_defaults(const slang::ast::Type& t) {
        const slang::ast::Type& ct = t.getCanonicalType();
        if (ct.isUnpackedStruct()) {
            return struct_has_field_defaults(ct);
        }
        if (const auto* arr = ct.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
            return aggregate_has_field_defaults(arr->elementType);
        }
        return false;
    }

    // Apply a struct-typed variable's field-level default initializers when
    // the variable itself has none (see struct_has_field_defaults /
    // emit_struct_field_defaults). An array of such a struct is a documented
    // follow-up: loud-guarded, not a silent no-op, since silently skipping it
    // would leave every element at its plain power-on value with the field
    // defaults dropped -- the exact bug this function exists to fix.
    void emit_var_field_defaults(const VariableSymbol& vs, ir::Index lv, ir::Builder& b, ir::SourceLoc l) {
        if (!aggregate_has_field_defaults(vs.getType())) {
            return;
        }
        if (is_unpacked_struct(vs.getType())) {
            emit_struct_field_defaults(lv, lower_type(vs.getType()), vs.getType(), b, l);
            return;
        }
        // TODO: an array of a struct with field-level defaults, and no array
        // initializer of its own -- each element needs the same per-field
        // defaulting emit_struct_field_defaults does for a bare struct.
        fail("an array of a struct with field-level default initializers, and no "
             "array initializer of its own, is not supported");
    }

    // Store a string literal into a fixed-size unpacked array of byte-shaped
    // elements (LRM 5.9: "A string literal can be assigned to an unpacked
    // array of bytes. If the size differs, it is left justified."). Character
    // 0 lands at the array's declared left bound, one element per character,
    // walking toward the right bound; a shorter string zero-pads the
    // remaining (rightmost) elements, a longer string's excess tail is
    // dropped. Unlike a `string`-typed object, an array element is not
    // string-terminated, so an embedded NUL byte is kept, not stripped.
    void emit_string_literal_array_store(ir::Index        lhs,
                                         ir::Ref          type,
                                         const ir::Type&  t,
                                         std::string_view text,
                                         ir::Inst::Tag    tag,
                                         ir::Builder&     b,
                                         ir::SourceLoc    l) {
        const uint32_t array_len = (t.left > t.right ? t.left - t.right : t.right - t.left) + 1;
        for (uint32_t k = 0; k < array_len; ++k) {
            const int32_t coord =
              t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k);
            const uint8_t   byte_val = k < text.size() ? static_cast<uint8_t>(text[k]) : 0;
            const ir::Index idx      = b.constant(
              module_.pool.put_int(make_int_type(32, false, true), static_cast<uint64_t>(static_cast<int64_t>(coord))),
              l);
            const ir::Index val = b.constant(module_.pool.put_int(t.element, byte_val), l);
            b.binary(tag, b.elem_select(lhs, idx, type, l), val, l);
        }
    }

    // Store an aggregate whole-object value into `lhs` (an aggregate lvalue of
    // type `type`), decomposing to per-leaf stores. RHS is a `'{...}` pattern
    // (per-field elements, recursed for aggregate members), a leaf value, or
    // another aggregate lvalue (member-by-member copy). A nonblocking store
    // samples each leaf's RHS now and commits per-leaf, which is whole-object NBA
    // semantics. Array-typed members are guarded (element-wise unroll is a
    // follow-up), so nesting is struct-through-struct here.
    void emit_agg_store(ir::Index         lhs,
                        ir::Ref           type,
                        const Expression& rhs,
                        ir::Inst::Tag     tag,
                        ir::Builder&      b,
                        ir::SourceLoc     l) {
        // By value, not by reference: InternPool::get hands back a reference into
        // its items_ vector, and interning anything (a constant index below, or a
        // type while lowering an element expression) push_backs onto that vector
        // and can reallocate it. Holding a reference across such a call is a
        // use-after-free -- ASan caught exactly that here, reading t.left/t.right
        // after the loop's put_int reallocated the pool. Type is a ~20-byte POD,
        // so the copy is free. Same reasoning as the struct_fields span re-fetch
        // below.
        const ir::Type t = std::get<ir::Type>(module_.pool.get(type));
        // A packed plane leaf — a packed vector or packed struct, including one
        // that is the element of an unpacked array recursed into here (`arr <=
        // '{default: 0}` over an array of packed structs). It is a flat plane
        // value, so lower the whole rhs — a `'{...}` pattern, a value, or an
        // lvalue — as that value and store it, rather than decomposing field-by-
        // field (the struct branch below is for UNPACKED structs only). slang
        // types the pattern as the packed target, so lower_expr yields its flat
        // bits. Only ValueCat::scalar: a handle (queue / dynamic array) or string
        // leaf keeps its own copy path below.
        if (value_cat(type) == ValueCat::scalar) {
            b.binary(tag, lhs, lower_expr(rhs, b), l);
            return;
        }
        const auto* pat = as_assignment_pattern(rhs);
        // A bare `{...}` concatenation literal targeting a queue / dynamic array /
        // fixed unpacked array is an unpacked-array concatenation (LRM 11.4.14),
        // not a packed bit-concat — slang already resolved the expression's own
        // type to the unpacked target, so it is positional like a `'{...}`
        // pattern and only differs in the element-span accessor.
        const bool is_concat_literal =
          pat == nullptr && rhs.kind == ExpressionKind::Concatenation && rhs.type->isUnpackedArray();
        if (t.kind == ir::Type::Kind::Assoc && pat != nullptr) {
            // An associative-array literal is keyed, never positional, so it has no
            // element list to walk (slang keeps the entries and the `default:` in
            // the structured pattern's own setters).
            emit_assoc_literal_init(lhs, type, rhs, tag, b, l);
            return;
        }
        if (pat != nullptr || is_concat_literal) {
            const auto     elems = pat != nullptr ? pat->elements() : rhs.as<ConcatenationExpression>().operands();
            const uint32_t reps =
              pat != nullptr && rhs.kind == ExpressionKind::ReplicatedAssignmentPattern
                ? static_cast<uint32_t>(const_uint(rhs.as<ReplicatedAssignmentPatternExpression>().count()))
                : 1;
            if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
                if (pat == nullptr) {
                    fail("unpacked concatenation literal into a struct is not supported");
                }
                // Re-fetch each row: lowering an element expression can intern a
                // new struct's field table, which invalidates a held
                // struct_fields span (see InternPool::struct_fields).
                const auto     nfields = module_.pool.struct_fields(t.fields_id).size();
                const uint32_t nelems  = static_cast<uint32_t>(elems.size());
                // A replicated pattern (`'{N{...}}`) stores only its per-repeat
                // item list in `elements()` (nelems < nfields) -- cycle through it
                // field-by-field, same as the array case's `elems[k % n]`. A
                // positional/structured pattern already has nelems == nfields, so
                // the modulo is a no-op there.
                for (uint32_t i = 0; i < nfields; ++i) {
                    const ir::Field f = module_.pool.struct_fields(t.fields_id)[i];
                    emit_agg_store(b.member_select(lhs, i, type, l), f.type, *elems[i % nelems], tag, b, l);
                }
                return;
            }
            if (t.kind == ir::Type::Kind::UnpackedArray) {
                const bool     keyed = pat != nullptr && rhs.kind == ExpressionKind::StructuredAssignmentPattern;
                const uint32_t n     = static_cast<uint32_t>(elems.size());
                const uint32_t lo    = std::min(t.left, t.right);
                for (uint32_t k = 0; k < n * reps; ++k) {
                    const int32_t coord =
                      keyed ? static_cast<int32_t>(lo + k)
                            : (t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k));
                    const ir::Index idx =
                      b.constant(module_.pool.put_int(make_int_type(32, false, true),
                                                      static_cast<uint64_t>(static_cast<int64_t>(coord))),
                                 l);
                    emit_agg_store(b.elem_select(lhs, idx, type, l), t.element, *elems[k % n], tag, b, l);
                }
                return;
            }
            if (t.kind == ir::Type::Kind::DynArray || t.kind == ir::Type::Kind::Queue) {
                emit_handle_literal_init(lhs, type, t, elems, reps, tag, b, l);
                return;
            }
            fail("'{...} assignment pattern over this aggregate is not supported");
        }
        if (value_cat(type) == ValueCat::handle) {
            // A queue / dynamic-array member: deep-copy from another handle
            // lvalue. A pattern / concat / slice source needs an element-wise
            // build (same follow-up as the top-level queue assignment).
            emit_handle_member_copy(lhs, rhs, type, tag, b, l);
            return;
        }
        if (is_leaf_ref(type)) {
            // A string leaf (a scalar plane leaf already returned at the top).
            b.binary(tag, lhs, lower_expr(rhs, b), l);
            return;
        }
        // Aggregate RHS: another struct/array lvalue, or an aggregate-returning
        // call (the callee writes into a caller temp — the Call's lvalue — which
        // this copies into the target).
        const Expression& src = unwrap_conversion(rhs);
        if (t.kind == ir::Type::Kind::UnpackedArray && src.kind == ExpressionKind::StringLiteral) {
            if (!is_leaf_ref(t.element) || module_.pool.is_float(t.element) ||
                module_.pool.layout(t.element).width != 8) {
                // TODO: string literal assigned to an unpacked array whose element
                // isn't an 8-bit byte -- LRM 5.9 only defines this for "an
                // unpacked array of bytes".
                fail("string literal assignment to an unpacked array of non-byte "
                     "elements is not supported");
            }
            emit_string_literal_array_store(lhs, type, t, src.as<StringLiteral>().getValue(), tag, b, l);
            return;
        }
        if (src.kind == ExpressionKind::Call) {
            const std::optional<ir::Index> cv = lower_user_call(src.as<CallExpression>(), b);
            if (!cv) {
                fail("aggregate assignment from a void call");
            }
            if (tag == ir::Inst::Tag::Store && is_trivially_copyable(type)) {
                b.agg_copy(lhs, *cv, type, l);
            } else {
                emit_agg_copy(lhs, *cv, type, tag, b, l);
            }
            return;
        }
        if (!is_struct_lvalue_shape(src)) {
            fail("unsupported unpacked struct rvalue (only '{...} patterns, struct "
                 "variables, and function results are supported)");
        }
        const ir::Index src_lv = lower_lvalue(src, b);
        // A blocking copy of a trivially copyable aggregate is a single memcpy
        // of the storage (the byte image is the value). A heap-owning leaf
        // (string / dynamic array / queue) must copy per-leaf (its stores
        // deep-copy); a nonblocking copy always decomposes per-leaf (it defers).
        if (tag == ir::Inst::Tag::Store && is_trivially_copyable(type)) {
            b.agg_copy(lhs, src_lv, type, l);
            return;
        }
        emit_agg_copy(lhs, src_lv, type, tag, b, l);
    }

    // Build a dynamic-array or queue handle from a flat positional element list
    // (an assignment-pattern or bare unpacked-concatenation literal, LRM 7.5 /
    // 7.10 / 11.4.14). A dynamic array is allocated to the element count and
    // stored element-wise; a queue has no bulk-allocate op, so it is cleared
    // (whole-handle assignment replaces, not appends) then rebuilt with
    // push_back. `reps` is the `'{N{...}}` replicated-pattern multiplier (1 for
    // a positional/keyed pattern or a bare concatenation, which has no repeat
    // form of its own).
    void emit_handle_literal_init(ir::Index                          lhs,
                                  ir::Ref                            type,
                                  const ir::Type&                    t,
                                  std::span<const Expression* const> elems,
                                  uint32_t                           reps,
                                  ir::Inst::Tag                      tag,
                                  ir::Builder&                       b,
                                  ir::SourceLoc                      l) {
        if (tag != ir::Inst::Tag::Store) {
            // TODO: nonblocking '{...}/concatenation literal into a queue or
            // dynamic array (needs a handle-aware NBA staging path — same gap as
            // the sibling top-level nonblocking dynamic-array/queue guards).
            fail("nonblocking assignment of a literal into a queue or dynamic array is not supported");
        }
        const uint32_t n     = static_cast<uint32_t>(elems.size());
        const uint32_t count = n * reps;
        if (t.kind == ir::Type::Kind::DynArray) {
            const ir::Index size = b.constant(module_.pool.put_int(make_int_type(32, false, false), count), l);
            b.dyn_array_new(lhs, size, lhs, /*has_init*/ false, type, l);
            for (uint32_t k = 0; k < count; ++k) {
                const ir::Index idx = b.constant(module_.pool.put_int(make_int_type(32, false, true), k), l);
                b.binary(ir::Inst::Tag::Store, b.elem_select(lhs, idx, type, l), lower_expr(*elems[k % n], b), l);
            }
            return;
        }
        b.queue_delete(lhs, lhs, /*has_idx*/ false, type, l);
        for (uint32_t k = 0; k < count; ++k) {
            b.queue_push(lhs, lower_expr(*elems[k % n], b), /*front*/ false, type, l);
        }
    }

    // Build an associative array from a `'{...}` literal (LRM 7.9.11): an optional
    // `default:` value that every absent key reads back, plus zero or more keyed
    // entries. Whole-array assignment replaces, so the old entries AND the old
    // default go first; the default is installed before the entries so an explicit
    // key is never overwritten by it.
    //
    // slang keeps neither in `elements()`: the entries are `indexSetters`, already
    // bound against the key and value types, and the default is `defaultSetter`,
    // which it binds SELF-DETERMINED — so `'{default: "hello"}` over a `string`
    // element arrives as a packed byte literal and has to be converted here. It
    // also rejects a positional or replicated pattern over an associative array
    // outright, so a keyed pattern is the only shape that arrives.
    void emit_assoc_literal_init(ir::Index         lhs,
                                 ir::Ref           type,
                                 const Expression& rhs,
                                 ir::Inst::Tag     tag,
                                 ir::Builder&      b,
                                 ir::SourceLoc     l) {
        if (tag != ir::Inst::Tag::Store) {
            // TODO: nonblocking '{...} literal into an associative array (needs the
            // handle-aware NBA staging path, the same gap as the queue / dynamic
            // array literal and the whole-assoc NBA guard).
            fail("nonblocking assignment of a literal into an associative array is not supported");
        }
        if (rhs.kind != ExpressionKind::StructuredAssignmentPattern) {
            // TODO: unreachable through slang today (it rejects a positional or
            // replicated pattern over an associative array); guarded rather than
            // silently dropped if that ever changes.
            fail("only a keyed '{key:value} / '{default:value} literal is supported for an "
                 "associative array");
        }
        const auto& sap = rhs.as<slang::ast::StructuredAssignmentPatternExpression>();
        if (!sap.memberSetters.empty() || !sap.typeSetters.empty()) {
            fail("member / type keys in an associative array literal are not supported");
        }
        const slang::ast::Type& elem = *rhs.type->getArrayElementType();
        if (!elem.isIntegral() && !elem.isFloating() && !elem.getCanonicalType().isString()) {
            // TODO: an aggregate value element needs the per-leaf emit_agg_store
            // path for each entry, not one scalar Store.
            fail("associative array literal with an aggregate value element is not supported");
        }
        b.assoc_reset(lhs, type, l);
        if (sap.defaultSetter != nullptr) {
            const ir::Index dv = lower_assoc_value(*sap.defaultSetter, elem, b, l);
            b.binary(ir::Inst::Tag::Store, b.assoc_default(lhs, type, l), dv, l);
        }
        for (const auto& setter : sap.indexSetters) {
            const ir::Index key = lower_expr(*setter.index, b);
            const ir::Index val = lower_assoc_value(*setter.expr, elem, b, l);
            b.binary(ir::Inst::Tag::Store, b.assoc_select(lhs, key, type, l), val, l);
        }
    }

    // One value of an associative-array literal, converted to the value element
    // type. A keyed value arrives already bound to it; the `default:` value does
    // not (slang binds it self-determined), so this applies the assignment-context
    // conversions LRM 6.16 / 10.9 would have: packed <-> string both ways, and the
    // ordinary integral / real coercion otherwise.
    ir::Index lower_assoc_value(const Expression&       e,
                                const slang::ast::Type& elem,
                                ir::Builder&            b,
                                ir::SourceLoc           l) {
        if (elem.getCanonicalType().isString()) {
            if (is_string_expr(e)) {
                return lower_expr(e, b);
            }
            if (e.kind == ExpressionKind::StringLiteral) {
                return b.constant(string_value_ref(e.as<StringLiteral>().getValue()), l);
            }
            if (!e.type->isIntegral()) {
                fail("unsupported associative array literal value for a string element");
            }
            return b.unary(ir::Inst::Tag::StrFromPacked, lower_expr(e, b), l);
        }
        if (is_string_expr(e)) {
            if (!elem.isIntegral()) {
                fail("unsupported string value in an associative array literal");
            }
            return b.str_to_packed(lower_expr(e, b), lower_type(elem), l);
        }
        return coerce(lower_expr(e, b), *e.type, lower_type(elem), b, l);
    }

    // Per-leaf copy of one aggregate lvalue into another (both of `type`),
    // recursing structs and (for a blocking copy) unrolling arrays. Reached only
    // for a string-containing aggregate or a nonblocking copy; a nonblocking
    // whole-array copy is guarded (element-wise deferral is a follow-up).
    void emit_agg_copy(ir::Index lhs, ir::Index rhs, ir::Ref type, ir::Inst::Tag tag, ir::Builder& b, ir::SourceLoc l) {
        const ir::Type t = std::get<ir::Type>(module_.pool.get(type));
        if (t.kind == ir::Type::Kind::UnpackedArray) {
            // A nonblocking copy decomposes to per-element StoreNb: each element
            // write into the array rides the backend's deferred array-NBA queue.
            const uint32_t n = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
            for (uint32_t e = 0; e < n; ++e) {
                const int32_t coord =
                  t.left <= t.right ? static_cast<int32_t>(t.left + e) : static_cast<int32_t>(t.left - e);
                const ir::Index idx =
                  b.constant(module_.pool.put_int(make_int_type(32, false, true),
                                                  static_cast<uint64_t>(static_cast<int64_t>(coord))),
                             l);
                emit_agg_copy(b.elem_select(lhs, idx, type, l), b.elem_select(rhs, idx, type, l), t.element, tag, b, l);
            }
            return;
        }
        if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
            const auto fields = module_.pool.struct_fields(t.fields_id);
            for (uint32_t i = 0; i < fields.size(); ++i) {
                emit_agg_copy(
                  b.member_select(lhs, i, type, l), b.member_select(rhs, i, type, l), fields[i].type, tag, b, l);
            }
            return;
        }
        if (value_cat(type) == ValueCat::handle) {
            if (tag != ir::Inst::Tag::Store) {
                // TODO: nonblocking copy of a queue / dynamic-array member
                // (needs a handle-aware NBA staging path).
                fail("nonblocking assignment to an aggregate with a queue / "
                     "dynamic array member is not supported");
            }
            if (t.kind == ir::Type::Kind::Queue) {
                b.queue_copy(lhs, rhs, type, l);
            } else if (t.kind == ir::Type::Kind::Assoc) {
                b.assoc_copy(lhs, rhs, type, l);
            } else {
                b.dyn_array_copy(lhs, rhs, type, l);
            }
            return;
        }
        b.binary(tag, lhs, b.unary(ir::Inst::Tag::Load, rhs, l), l);
    }

    // Deep-copy into a queue / dynamic-array member of an aggregate from an
    // aggregate-store RHS element: the member's slot in the RHS lvalue. Only a
    // handle-shaped source is supported (variable / member / element).
    void emit_handle_member_copy(ir::Index         lhs,
                                 const Expression& rhs,
                                 ir::Ref           type,
                                 ir::Inst::Tag     tag,
                                 ir::Builder&      b,
                                 ir::SourceLoc     l) {
        const ir::Type t = std::get<ir::Type>(module_.pool.get(type));
        if (tag != ir::Inst::Tag::Store) {
            // TODO: nonblocking copy of a queue / dynamic-array member.
            fail("nonblocking assignment to an aggregate with a queue / dynamic "
                 "array member is not supported");
        }
        const Expression& src = unwrap_conversion(rhs);
        const bool        src_is_handle_lvalue =
          src.kind == ExpressionKind::NamedValue || src.kind == ExpressionKind::HierarchicalValue ||
          src.kind == ExpressionKind::MemberAccess || src.kind == ExpressionKind::ElementSelect;
        if (!src_is_handle_lvalue) {
            // TODO: queue / dynamic-array member init from a '{...} pattern or
            // concatenation needs an element-wise build (dynamic-arrays doc
            // phase 4), same as the top-level queue assignment.
            fail("queue / dynamic array member assignment from a non-variable "
                 "value is not supported");
        }
        const ir::Index src_lv = lower_lvalue(src, b);
        if (t.kind == ir::Type::Kind::Queue) {
            b.queue_copy(lhs, src_lv, type, l);
        } else if (t.kind == ir::Type::Kind::Assoc) {
            b.assoc_copy(lhs, src_lv, type, l);
        } else {
            b.dyn_array_copy(lhs, src_lv, type, l);
        }
    }

    // Whole-object blocking copy of one aggregate lvalue into another, for a port
    // connection or net-declaration continuous copy (same fast/slow split as a
    // blocking `a = b`). A trivially copyable aggregate is one memcpy (AggCopy);
    // a heap-owning leaf forces the per-leaf deep copy.
    void emit_port_agg_copy(ir::Index dst, ir::Index src, ir::Ref ty, ir::Builder& b, ir::SourceLoc l) {
        if (is_trivially_copyable(ty)) {
            b.agg_copy(dst, src, ty, l);
        } else {
            emit_agg_copy(dst, src, ty, ir::Inst::Tag::Store, b, l);
        }
    }

    // Whether an expression is a whole unpacked-array lvalue (a named array, or a
    // member / element that is itself a whole array) — the source of a whole-array
    // memcpy copy, as opposed to a slice / element / pattern. A HierarchicalValue
    // names an array reached through an interface modport (`iface.arr`), which
    // canonical_value_symbol resolves to the interface's own storage.
    static bool is_whole_array_lvalue(const Expression& e) {
        if (e.type->getCanonicalType().as_if<slang::ast::FixedSizeUnpackedArrayType>() == nullptr) {
            return false;
        }
        switch (e.kind) {
            case ExpressionKind::NamedValue:
            case ExpressionKind::HierarchicalValue:
            case ExpressionKind::MemberAccess:
            case ExpressionKind::ElementSelect:
                return true;
            default:
                return false;
        }
    }

    // Storage/copy category of an interned IR type, driving whole-object and
    // aggregate-leaf dispatch. Exhaustive over every type kind, so a leaf that
    // needs special copy semantics (a heap-owning handle) can never silently
    // take the plane-store path.
    enum class ValueCat {
        scalar,    // plane / real / class-or-chandle word: copy = plane store
        string,    // rt_string handle: copy = deep string assign
        handle,    // dynamic array / queue handle: copy = deep runtime assign
        aggregate, // unpacked struct / fixed unpacked array: decomposes per leaf
    };
    ValueCat value_cat(ir::Ref type) const {
        const ir::Type t = std::get<ir::Type>(module_.pool.get(type));
        switch (t.kind) {
            case ir::Type::Kind::String:
                return ValueCat::string;
            case ir::Type::Kind::DynArray:
            case ir::Type::Kind::Queue:
            case ir::Type::Kind::Assoc:
                return ValueCat::handle;
            case ir::Type::Kind::UnpackedArray:
                return ValueCat::aggregate;
            case ir::Type::Kind::Struct:
                return t.is_packed ? ValueCat::scalar : ValueCat::aggregate;
            default:
                return ValueCat::scalar;
        }
    }

    // Whether an interned IR type is a scalar / string / real / handle leaf.
    bool is_leaf_ref(ir::Ref type) const {
        return value_cat(type) != ValueCat::aggregate;
    }

    // Whether an interned IR type contains an unpacked struct at any nesting depth
    // (backed by the recursive aggregate model; passed / returned by pointer).
    bool contains_struct_ref(ir::Ref type) const {
        const ir::Type t = std::get<ir::Type>(module_.pool.get(type));
        if (t.kind == ir::Type::Kind::UnpackedArray) {
            return contains_struct_ref(t.element);
        }
        return t.kind == ir::Type::Kind::Struct && !t.is_packed;
    }

    // Whether an interned IR type is an unpacked aggregate passed / returned by
    // pointer through the canonical aggregate ABI: any fixed unpacked array, or an
    // unpacked struct (mirrors the backend is_agg_abi). Broader than
    // contains_struct_ref, which is false for a plain scalar-element array.
    bool is_agg_abi_ref(ir::Ref type) const {
        const ir::Type t = std::get<ir::Type>(module_.pool.get(type));
        return t.kind == ir::Type::Kind::UnpackedArray || (t.kind == ir::Type::Kind::Struct && !t.is_packed);
    }

    // Whether a whole-object copy of the type may be a single memcpy of its
    // storage: no leaf owns a heap buffer (string / dynamic array / queue), so
    // duplicating the byte image duplicates the value. A class-handle leaf IS
    // trivially copyable — the pointer copy is the reference semantics.
    //
    // NOTE: distinct from trivial relocatability, which every value type here
    // has (no self-pointers): the runtime containers memcpy-MOVE elements
    // (ring growth, insert/delete shifts) even for heap-owning element types;
    // only memcpy DUPLICATION is what this predicate gates.
    bool is_trivially_copyable(ir::Ref type) const {
        switch (value_cat(type)) {
            case ValueCat::string:
            case ValueCat::handle:
                return false;
            case ValueCat::scalar:
                return true;
            case ValueCat::aggregate: {
                const ir::Type t = std::get<ir::Type>(module_.pool.get(type));
                if (t.kind == ir::Type::Kind::UnpackedArray) {
                    return is_trivially_copyable(t.element);
                }
                for (const ir::Field& f : module_.pool.struct_fields(t.fields_id)) {
                    if (!is_trivially_copyable(f.type)) {
                        return false;
                    }
                }
                return true;
            }
        }
        return false;
    }

    // A pattern/concatenation-lvalue element that is itself a variable_lvalue
    // needing a type inferred from context (observed for a nested assignment
    // pattern, e.g. the `'{a,b}` in `'{'{a,b}, c} = r`) arrives wrapped in an
    // AssignmentExpression -- the same shape slang uses for a system-task
    // output argument (see lower_lvalue's Assignment case) and an associative-
    // array first/last/next/prev key argument (lower_assoc_method). Unwrap
    // before dispatching on the element's own kind.
    static const Expression& unwrap_lvalue_elem(const Expression& e) {
        return e.kind == ExpressionKind::Assignment ? e.as<AssignmentExpression>().left() : e;
    }

    // Downcast to an assignment pattern (`'{...}`) base if the expression is one
    // of the three concrete pattern kinds. The base is abstract (no isKind), so
    // it cannot go through `as`/`as_if`; the kind check gates the static_cast.
    static const slang::ast::AssignmentPatternExpressionBase* as_assignment_pattern(const Expression& e) {
        switch (e.kind) {
            case ExpressionKind::SimpleAssignmentPattern:
            case ExpressionKind::StructuredAssignmentPattern:
            case ExpressionKind::ReplicatedAssignmentPattern:
                return static_cast<const slang::ast::AssignmentPatternExpressionBase*>(&e);
            default:
                return nullptr;
        }
    }

    ir::Index lower_packed_pattern(const Expression& expr, ir::Builder& b) {
        const ir::SourceLoc    l   = loc(expr);
        const auto*            pat = as_assignment_pattern(expr);
        const auto             es  = pat->elements();
        std::vector<ir::Index> parts;
        parts.reserve(es.size());
        for (const Expression* e : es) {
            parts.push_back(lower_expr(*e, b));
        }
        if (expr.kind == ExpressionKind::StructuredAssignmentPattern && expr.type->isPackedArray()) {
            const slang::ConstantRange r = expr.type->getFixedRange();
            if (r.left > r.right) {
                std::reverse(parts.begin(), parts.end());
            }
        }
        if (expr.kind == ExpressionKind::ReplicatedAssignmentPattern) {
            const uint64_t count = const_uint(expr.as<ReplicatedAssignmentPatternExpression>().count());
            return b.repl(b.concat(parts, l), static_cast<uint32_t>(count), l);
        }
        return b.concat(parts, l);
    }

    // 1-bit 4-state equality of two whole unpacked aggregates (struct or fixed
    // unpacked array): one AggEq node the backend expands per leaf, AND-reducing
    // the per-leaf `==` results with Land (the reduction carries LRM 11.4.5
    // X-propagation). Both operands must be aggregate lvalues (a '{...} pattern
    // compare is a follow-up); a heap-owning leaf (string is handled; queue /
    // dynamic array is guarded) is rejected.
    ir::Index lower_struct_eq(const Expression& lhs, const Expression& rhs, ir::Builder& b, ir::SourceLoc l) {
        const Expression& le = unwrap_conversion(lhs);
        const Expression& re = unwrap_conversion(rhs);
        // An aggregate lvalue: a variable / member / element, or a fixed
        // unpacked-array slice — a constant-bounds one is an ArrSlice lvalue, an
        // indexed one materializes into a temp (lower_array_operand).
        const auto agg_eq_operand = [](const Expression& e) {
            return is_struct_lvalue_shape(e) || (e.kind == ExpressionKind::RangeSelect && is_unpacked_array(e));
        };
        if (!agg_eq_operand(le) || !agg_eq_operand(re)) {
            fail("unpacked aggregate equality is only supported between aggregate variables");
        }
        const ir::Ref sty = lower_type(*lhs.type);
        guard_agg_eq_members(sty);
        return b.agg_eq(lower_array_operand(le, b), lower_array_operand(re, b), sty, l);
    }

    // Reject comparable-aggregate leaf shapes the backend AggEq expansion does
    // not cover. An unpacked-array member is walked element-wise (supported);
    // only a queue / dynamic-array leaf still needs the length+element compare.
    void guard_agg_eq_members(ir::Ref type) {
        const ir::Type t = std::get<ir::Type>(module_.pool.get(type));
        if (t.kind == ir::Type::Kind::Queue || t.kind == ir::Type::Kind::DynArray) {
            // A queue / dynamic-array leaf compares element-wise at runtime
            // (rt_container_eq); its element must be one the runtime handles.
            guard_container_p_element(t.element, /*sty=*/nullptr);
            return;
        }
        if (value_cat(type) == ValueCat::handle) {
            // TODO: equality of an aggregate with an associative-array / class
            // member (no ordered element walk yet).
            fail("equality of an aggregate with an associative-array member is not supported");
        }
        if (t.kind == ir::Type::Kind::UnpackedArray) {
            guard_agg_eq_members(t.element);
        }
        if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
            for (const auto& f : module_.pool.struct_fields(t.fields_id)) {
                guard_agg_eq_members(f.type);
            }
        }
    }

    // Strip an outer identity/struct Conversion wrapper slang may insert on a
    // struct-typed rvalue, exposing the underlying lvalue-shaped expression.
    static const Expression& unwrap_conversion(const Expression& e) {
        const Expression* cur = &e;
        while (cur->kind == ExpressionKind::Conversion) {
            cur = &cur->as<ConversionExpression>().operand();
        }
        return *cur;
    }

    // Whether an expression is an lvalue-shaped struct/array reference (a member-
    // by-member or whole-object copy source): a named variable, a select landing
    // on one, or an interface-modport member (a HierarchicalValue that
    // canonical_value_symbol resolves to the interface's own storage).
    static bool is_struct_lvalue_shape(const Expression& e) {
        switch (e.kind) {
            case ExpressionKind::NamedValue:
            case ExpressionKind::HierarchicalValue:
            case ExpressionKind::MemberAccess:
            case ExpressionKind::ElementSelect:
                return true;
            default:
                return false;
        }
    }

    // True if an expression's type is a dynamic array (LRM 7.5).
    static bool is_dyn_array(const slang::ast::Expression& e) {
        return e.type->getCanonicalType().as_if<slang::ast::DynamicArrayType>() != nullptr;
    }

    // True if an expression's type is a queue (LRM 7.10).
    static bool is_queue(const slang::ast::Expression& e) {
        return e.type->getCanonicalType().as_if<slang::ast::QueueType>() != nullptr;
    }

    // True if an expression's type is an associative array (LRM 7.8/7.9).
    static bool is_assoc(const slang::ast::Expression& e) {
        return e.type->getCanonicalType().as_if<slang::ast::AssociativeArrayType>() != nullptr;
    }

    // True if an expression is `a[k]` selecting an element out of an associative
    // array. Such an element's backend storage is the recursive aggregate image
    // in the map slot, which does not share a plain array signal's flat layout --
    // so a whole-array memcpy (AggCopy) between the two is invalid; the copy must
    // decompose per element (each element resolves the map slot and stores).
    static bool is_assoc_element_select(const slang::ast::Expression& e) {
        return e.kind == ExpressionKind::ElementSelect && is_assoc(e.as<slang::ast::ElementSelectExpression>().value());
    }

    // True if an expression is of the dynamic `string` type (LRM 6.16).
    static bool is_string_expr(const slang::ast::Expression& e) {
        return e.type->getCanonicalType().isString();
    }

    // True if an interned IR type is the string type, or an unpacked array whose
    // leaf element is.
    bool is_string_ref(ir::Ref ty) const {
        const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
        if (t.kind == ir::Type::Kind::UnpackedArray) {
            return is_string_ref(t.element);
        }
        return t.kind == ir::Type::Kind::String;
    }

    // True if an interned IR type is a dynamic array (LRM 7.5).
    bool is_dyn_array_ref(ir::Ref ty) const {
        return std::get<ir::Type>(module_.pool.get(ty)).kind == ir::Type::Kind::DynArray;
    }

    // True if an interned IR type is a heap-handle value type — a dynamic array,
    // queue, or associative array — which share the by-pointer, deep-copy
    // subroutine ABI.
    bool is_handle_ref(ir::Ref ty) const {
        const ir::Type::Kind k = std::get<ir::Type>(module_.pool.get(ty)).kind;
        return k == ir::Type::Kind::DynArray || k == ir::Type::Kind::Queue || k == ir::Type::Kind::Assoc;
    }

    // True if an expression is a dynamic array, queue, or associative array (a
    // heap handle).
    static bool is_handle_expr(const slang::ast::Expression& e) {
        const slang::ast::Type& ct = e.type->getCanonicalType();
        return ct.as_if<slang::ast::DynamicArrayType>() != nullptr || ct.as_if<slang::ast::QueueType>() != nullptr ||
               ct.as_if<slang::ast::AssociativeArrayType>() != nullptr;
    }

    // Intern a string literal's characters as a string constant. Every \0 byte
    // is dropped: a string object never contains one, and literal-to-string
    // assignment strips them (LRM 6.16).
    ir::Ref string_value_ref(std::string_view text) {
        std::string stripped;
        stripped.reserve(text.size());
        for (const char c : text) {
            if (c != '\0') {
                stripped += c;
            }
        }
        return module_.pool.put_value(module_.pool.string_type,
                                      { reinterpret_cast<const uint8_t*>(stripped.data()), stripped.size() });
    }

    // Intern a packed integer type of the given width / state / signedness.
    ir::Ref make_int_type(uint32_t width, bool is_four, bool is_signed) {
        const ir::Ref element = is_four ? module_.pool.logic_type : module_.pool.bit_type;
        if (width == 1 && !is_signed) {
            return element;
        }

        ir::Type vec;
        vec.kind      = ir::Type::Kind::PackedArray;
        vec.is_signed = is_signed;
        vec.element   = element;
        vec.left      = width - 1;
        vec.right     = 0;

        return module_.pool.put(ir::Item{ vec });
    }

    // Resize / convert an already-lowered rvalue of slang type `from` to the
    // interned target `to`. Integral-to-integral resizes; any real endpoint
    // picks the matching float conversion (assignment semantics: real ->
    // integral rounds half away from zero, LRM 6.12.1). Used where the
    // frontend coerces manually (port copies, call arguments, returns) rather
    // than through a slang-inserted Conversion.
    ir::Index coerce(ir::Index v, const slang::ast::Type& from, ir::Ref to, ir::Builder& b, ir::SourceLoc l) {
        const bool from_f = from.isFloating();
        const bool to_f   = module_.pool.is_float(to);
        if (to_f && from_f) {
            return b.float_cvt(ir::Inst::Tag::FResize, v, to, l);
        }
        if (to_f) {
            return b.float_cvt(ir::Inst::Tag::ItoF, v, to, l);
        }
        if (from_f) {
            return b.float_cvt(ir::Inst::Tag::FtoI, v, to, l);
        }
        return b.resize(v, to, l);
    }

    // Narrow/widen an already-loaded rvalue to its expression's own declared
    // type (LRM 6.3.1 domain conversion). A no-op for the ordinary
    // (domain-uniform) case; skipped for string/real, which have no domain
    // to narrow (a packed struct member is always integral, LRM 7.2.1) and
    // whose loaded value a plain Resize instruction rejects outright. Needed
    // because the backend's PartSelect/BitSelect type inference
    // (LlvmBackend.cpp compute_type) inherits the base signal's domain
    // uniformly — correct for an ordinary vector/array, wrong when the base
    // is a struct field whose own declared domain is narrower than its
    // struct's physical storage (LRM 6.11.2 forces the whole struct 4-state
    // if any member is).
    ir::Index narrow_to_declared(ir::Index v, const slang::ast::Type& declared, ir::Builder& b, ir::SourceLoc l) {
        if (declared.isString() || declared.isFloating()) {
            return v;
        }
        return b.resize(v, lower_type(declared), l);
    }

    // Intern an integer literal, preserving x/z bits. Slang stores a 4-state
    // SVInt as [value words][unknown words] with X=(val0,unk1), Z=(val1,unk1) —
    // the opposite val convention from the pool's VPI planes (X=(val1,xz1),
    // Z=(val0,xz1)). The unknown word IS the xz plane; the val plane is
    // value^unknown so the per-bit codes line up. 2-state literals take the fast
    // uint64 path.
    ir::Ref lower_int_literal(const IntegerLiteral& lit) {
        return svint_to_ref(lit.getValue(), lower_type(*lit.type));
    }

    // Convert a slang SVInt into a pooled IR constant of the given type.
    ir::Ref svint_to_ref(const slang::SVInt& v, ir::Ref ty) {
        const uint32_t width = v.getBitWidth();
        // Fast path: a known value that fits a machine word.
        if (!v.hasUnknown() && width <= 64) {
            return module_.pool.put_int(ty, v.as<uint64_t>().value_or(0));
        }

        // General path: pack the raw words into val / xz planes. A wide (>64-bit)
        // value heap-allocates even when fully known (e.g. a packed string literal
        // like a 96-bit "hello world!"), so the fast path above must not swallow it
        // via a 64-bit truncation. getRawPtr lays out value words, followed by the
        // unknown words only when hasUnknown.
        const uint32_t        words = (width + 63) / 64;
        const uint64_t*       raw   = v.getRawPtr();
        const bool            unk   = v.hasUnknown();
        std::vector<uint64_t> planes(static_cast<size_t>(words) * 2, 0);
        for (uint32_t i = 0; i < words; ++i) {
            planes[i]         = unk ? (raw[i] ^ raw[words + i]) : raw[i]; // val plane (VPI)
            planes[words + i] = unk ? raw[words + i] : 0;                 // xz plane (unknown)
        }

        const uint32_t       pb = ir::plane_bytes(width);
        std::vector<uint8_t> bytes(static_cast<size_t>(pb) * 2, 0);
        std::memcpy(bytes.data(), planes.data(), pb);
        std::memcpy(bytes.data() + pb, planes.data() + words, pb);

        return module_.pool.put_value(ty, bytes);
    }

    // Lower a slang compile-time constant (a resolved parameter value or a
    // folded constant-required expression) into a pooled IR constant.
    //
    // TODO: string/struct/array/enum constant parameters (depends on the
    // matching runtime types — see docs/TODO.md Tier 3).
    ir::Ref lower_constant(const slang::ConstantValue& cv, const slang::ast::Type& type) {
        // Real / shortreal parameters (LRM 6.20), including untyped
        // `parameter r = 5.7`, whose type slang resolves to real.
        if (cv.isReal()) {
            return module_.pool.put_real(lower_type(type), static_cast<double>(cv.real()));
        }
        if (cv.isShortReal()) {
            return module_.pool.put_real(lower_type(type), static_cast<double>(cv.shortReal()));
        }
        if (!cv.isInteger()) {
            fail("only integral and real constant parameters are supported");
        }
        return svint_to_ref(cv.integer(), lower_type(type));
    }

    // -- Signals --

    // Register the Variable members of a package or `$unit` scope as signals
    // (see lower_globals). Only `Variable` needs action here: nets can't
    // legally appear at this scope (LRM 26.2 / A.1.2), and every other member
    // kind (typedefs, parameters, functions/tasks, imports, classes, ...)
    // either folds at each reference or lowers lazily at its own call/use site
    // — including the slang-injected `std` package, whose class declarations
    // Clotho does not yet support but which no design can reference without
    // hitting that unsupported-type guard independently. `scope_` is set so
    // an initializer expression (ASTContext-driven constant fold, format-arg
    // eval, ...) has a scope to resolve against, matching every other
    // signal-collection path.
    void collect_global_scope_signals(const Scope& scope) {
        scope_ = &scope;
        for (const Symbol& m : scope.members()) {
            if (m.kind != SymbolKind::Variable) {
                continue;
            }
            const auto& vs = m.as<VariableSymbol>();
            cur_range_     = slang::SourceRange{ vs.location, vs.location };

            ir::SignalInfo info;
            info.name     = std::string(vs.name);
            info.loc      = to_source_loc(vs.location);
            info.type     = lower_type(vs.getType());
            info.is_event = vs.getType().isEvent();
            info.dir      = ir::SignalInfo::Direction::Internal;

            sigmap_[&vs] = register_signal(std::move(info));
            lower_var_initializer(vs);
        }
    }

    // For each inout/ref port of `inst`, alias the child-side internal symbol to
    // the parent connection's signal (LRM 23.3.3): both sides share one storage,
    // so no copy process is wired (wire_ports skips them). Phase 1 requires the
    // parent connection to be a whole signal (a single canonical net/variable);
    // a bit-select / part-select / concat connection has no single collapse target
    // and is rejected loud. An unconnected inout leaves the child net standalone.
    void build_inout_aliases(const InstanceSymbol& inst) {
        for (const PortConnection* pc : inst.getPortConnections()) {
            if (pc->port.kind != SymbolKind::Port) {
                continue;
            }
            const PortSymbol& p = pc->port.as<PortSymbol>();
            if (p.direction != slang::ast::ArgumentDirection::InOut &&
                p.direction != slang::ast::ArgumentDirection::Ref) {
                continue;
            }
            if (p.internalSymbol == nullptr) {
                continue;
            }
            const Expression* expr = pc->getExpression();
            if (expr == nullptr) {
                continue; // unconnected inout/ref: the child net stands alone
            }
            // slang may wrap the connection in an AssignmentExpression; the shared
            // net is the underlying value reference.
            const Expression& conn =
              expr->kind == ExpressionKind::Assignment ? expr->as<AssignmentExpression>().left() : *expr;
            if (conn.kind != ExpressionKind::NamedValue && conn.kind != ExpressionKind::HierarchicalValue) {
                // TODO: inout/ref port with a bit/part-select or concat connection
                // (per-bit collapse or resolved-net partial-driver slots).
                fail("inout/ref port with a non-whole-signal connection is not supported");
            }
            const ValueSymbol& parent      = canonical_value_symbol(conn.as<ValueExpressionBase>().symbol);
            inout_alias_[p.internalSymbol] = signal_of(parent);
        }
    }

    void collect_signals(const InstanceBodySymbol& body) {
        // First pass: record port directions by the symbol they back. Ports exist
        // only on the instance body, never inside a generate block.
        ankerl::unordered_dense::map<const Symbol*, ir::SignalInfo::Direction> port_dir;
        for (const Symbol& m : body.members()) {
            if (m.kind == SymbolKind::Port) {
                const PortSymbol& p = m.as<PortSymbol>();
                if (p.internalSymbol) {
                    port_dir[p.internalSymbol] = direction_of(p.direction);
                }
            }
        }

        collect_scope_signals(body, prefix_, &port_dir);
    }

    // Register the nets and variables of one scope as signals under `prefix`,
    // recursing through instantiated generate blocks/arrays (their nets carry the
    // block's name in the path). `port_dir`, present only for an instance body,
    // tags port-backed signals with their direction; generate-block signals are
    // always internal. Child instances are handled by lower_instance, not here.
    void collect_scope_signals(const Scope&                                                                  scope,
                               const std::string&                                                            prefix,
                               const ankerl::unordered_dense::map<const Symbol*, ir::SignalInfo::Direction>* port_dir) {
        for (const Symbol& m : scope.members()) {
            switch (m.kind) {
                case SymbolKind::Net:
                case SymbolKind::Variable: {
                    const ValueSymbol& vs = m.as<ValueSymbol>();
                    cur_range_            = slang::SourceRange{ vs.location, vs.location };

                    // An inout/ref port internal aliased to its parent connection
                    // (build_inout_aliases) shares that signal instead of getting
                    // its own storage — the collapse that makes both sides one net.
                    if (const auto ia = inout_alias_.find(&m); ia != inout_alias_.end()) {
                        sigmap_[&vs] = ia->second;
                        break;
                    }

                    ir::SignalInfo info;
                    if (m.kind == SymbolKind::Net) {
                        const NetSymbol& net = m.as<NetSymbol>();
                        // Modeled net kinds: wire/tri (+ uwire, single-driver
                        // per slang's MultipleUWireDrivers pass) resolve to X on
                        // conflict; wand/triand and wor/trior carry wired-AND /
                        // wired-OR resolution (net_resolve_tag); tri0/tri1 carry a
                        // resistive pull to 0 / 1 (net_pull_value); supply0/supply1
                        // carry a Supply-strength pull. All Z-default when undriven,
                        // except tri0/tri1/supply0/supply1 which pull to 0 / 1.
                        // TODO: trireg carries charge semantics clotho does not model.
                        switch (net.netType.netKind) {
                            case NetType::Wire:
                            case NetType::Tri:
                            case NetType::UWire:
                            case NetType::WAnd:
                            case NetType::TriAnd:
                            case NetType::WOr:
                            case NetType::TriOr:
                            case NetType::Tri0:
                            case NetType::Tri1:
                            case NetType::Supply0:
                            case NetType::Supply1:
                                break;
                            default:
                                fail("unsupported net type (only wire/tri/uwire/wand/wor/tri0/tri1/"
                                     "supply0/supply1 are modeled)");
                        }
                        if (net.getDelay() != nullptr) {
                            // TODO: net delay (`wire #5 w;`, LRM 28.16) — an
                            // inertial delay on every driver of the net; dropped
                            // today, so propagation would be instant.
                            fail("net delay is not supported");
                        }
                        info.is_net = true;
                    }
                    info.name     = prefix + std::string(vs.name);
                    info.loc      = to_source_loc(vs.location);
                    info.type     = lower_type(vs.getType());
                    info.is_event = vs.getType().isEvent();
                    info.dir      = ir::SignalInfo::Direction::Internal;
                    if (port_dir != nullptr) {
                        const auto found = port_dir->find(&m);
                        if (found != port_dir->end()) {
                            info.dir = found->second;
                        }
                    }
                    if (info.dir != ir::SignalInfo::Direction::Internal && info.is_event) {
                        // TODO: event ports (LRM 15.5) — needs cross-boundary
                        // event aliasing (Tier 2, docs/design/named-events.md).
                        fail("event ports are not supported");
                    }
                    if (info.dir != ir::SignalInfo::Direction::Internal && is_string_ref(info.type)) {
                        // TODO: string module ports (needs string-aware port
                        // copies and change propagation).
                        fail("string module ports are not supported");
                    }

                    const ir::Signal sig = register_signal(std::move(info));
                    sigmap_[&vs]         = sig;
                    if (m.kind == SymbolKind::Net) {
                        // A tri0/tri1 / supply0/supply1 net always needs a resolver
                        // so its pull can fill undriven bits — even with zero or one
                        // driver. Record it here (its home scope) so a driverless one
                        // still emits.
                        const NetType::NetKind nk = m.as<NetSymbol>().netType.netKind;
                        if (const std::optional<int> pull = net_pull_value(nk)) {
                            net_pull_[static_cast<uint32_t>(sig)] =
                              PullInfo{ *pull, cur_scope_id(), to_source_loc(vs.location), net_pull_strength(nk) };
                        }
                    }
                    break;
                }
                case SymbolKind::GenerateBlock: {
                    const auto& gb = m.as<GenerateBlockSymbol>();
                    if (!gb.isUninstantiated) {
                        collect_scope_signals(gb, prefix + gb.getExternalName() + ".", nullptr);
                    }
                    break;
                }
                case SymbolKind::GenerateBlockArray:
                    for (const GenerateBlockSymbol* e : m.as<GenerateBlockArraySymbol>().entries) {
                        if (!e->isUninstantiated) {
                            collect_scope_signals(
                              *e, prefix + gen_entry_name(m.as<GenerateBlockArraySymbol>(), *e) + ".", nullptr);
                        }
                    }
                    break;
                default:
                    break;
            }
        }
    }

    // Append a signal to the module and record it in the currently open
    // hierarchy scope. Every signal-creating path funnels through here so the
    // scope tree covers the signal table exactly. scope_stack_ is empty only on
    // the standalone Lowerer that registers package/$unit-scope state (globals;
    // see lower_globals) and package-scope function statics reached through it
    // (see function_id's is_global_subroutine delegation) — those signals
    // belong to no top's InstanceScope tree, and the backend already treats an
    // unclaimed signal as a flat root-level field (build_state_types).
    ir::Signal register_signal(ir::SignalInfo info) {
        const ir::Signal sig = module_.add_signal(std::move(info));
        if (!scope_stack_.empty()) {
            scope_stack_.back()->signals.push_back(sig);
        }

        return sig;
    }

    ir::Signal signal_of(const ValueSymbol& sym) {
        const ValueSymbol& csym = canonical_value_symbol(sym);
        if (csym.kind == SymbolKind::ModportPort) {
            // TODO: modport expression port with a structural connection
            // (`.name(sig[hi:lo])` or a concat, LRM 25.5.3) — maps to a bit
            // sub-range, not a whole signal, so it must lower as that
            // sub-lvalue. Plain renames resolve above.
            fail("modport expression port with a non-trivial connection "
                 "expression is not supported");
        }
        const auto it = sigmap_.find(&csym);
        if (it == sigmap_.end()) {
            fail("reference to unknown signal '" + std::string(csym.name) + "'");
        }

        return it->second;
    }

    // Register a procedural local variable (a for-loop control variable or a
    // block-local declaration) as backing signal storage, reusing the signal
    // machinery for its loads/stores. Idempotent.
    //
    // NOTE: this gives the local static, signal-like storage rather than true
    // per-entry automatic lifetime (12.7.1). That is correct for the
    // non-recursive, single-instance processes the simulator models today, and
    // matches how module variables are already handled.
    ir::Signal declare_local(const ValueSymbol& vs) {
        const auto it = sigmap_.find(&vs);
        if (it != sigmap_.end()) {
            return it->second;
        }

        ir::SignalInfo info;
        info.name = prefix_ + std::string(vs.name);
        info.loc  = to_source_loc(vs.location);
        info.type = lower_type(vs.getType());
        info.dir  = ir::SignalInfo::Direction::Internal;

        const ir::Signal sig = register_signal(std::move(info));
        sigmap_[&vs]         = sig;

        return sig;
    }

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

    // The multi-driver reducer for a net kind: wire/tri/uwire resolve to X on a
    // 0-vs-1 conflict; wand/triand fold wired-AND, wor/trior wired-OR (LRM 6.6).
    // Other kinds never reach here (collect_scope_signals rejects them).
    static ir::Inst::Tag net_resolve_tag(NetType::NetKind kind) {
        switch (kind) {
            case NetType::WAnd:
            case NetType::TriAnd:
                return ir::Inst::Tag::WandRes;
            case NetType::WOr:
            case NetType::TriOr:
                return ir::Inst::Tag::WorRes;
            default:
                // wire / tri / uwire, and tri0 / tri1 (whose drivers resolve as
                // wire before the pull fills undriven bits, net_pull_value).
                return ir::Inst::Tag::WireRes;
        }
    }

    // The resistive-pull value of a tri0 / tri1 net (LRM 6.6.4), or nullopt for a
    // net kind with no pull.
    static std::optional<int> net_pull_value(NetType::NetKind kind) {
        switch (kind) {
            case NetType::Tri0:
            case NetType::Supply0:
                return 0;
            case NetType::Tri1:
            case NetType::Supply1:
                return 1;
            default:
                return std::nullopt;
        }
    }

    // Strength level of a net kind's built-in pull: Supply (4) for supply0/1,
    // Pull (2) for tri0/1. Only meaningful when net_pull_value has a value.
    static uint8_t net_pull_strength(NetType::NetKind kind) {
        return (kind == NetType::Supply0 || kind == NetType::Supply1) ? 4 : 2;
    }

    // A driven region of a net: an unpacked-array element band crossed with a
    // packed bit range within one element. A packed (non-array) net uses the
    // single element band [0, 0]; a whole-element or whole-net driver uses the
    // full bit range [0, UINT32_MAX].
    struct NetRegion {
        uint64_t elem_lo, elem_hi; // linearized unpacked-element ordinals
        uint32_t bit_lo, bit_hi;   // packed bit range within one element
        bool     operator==(const NetRegion&) const = default;
    };

    static constexpr NetRegion kWholeNet{ 0, UINT64_MAX, 0, UINT32_MAX };

    // Record that `reg` of a net gained a continuous driver; fail on overlap
    // with a previously recorded driver. Two regions overlap iff their element
    // bands intersect AND their bit ranges intersect. Non-net symbols are
    // ignored (slang already rejects multiple continuous drivers on variables).
    void record_net_driver_region(const ValueSymbol& raw, const NetRegion& reg) {
        // Canonicalize first: a net driven through an interface modport output
        // (`assign p.sig = …`) arrives as a ModportPort proxy (kind != Net) that
        // would otherwise bypass driver tracking — the underlying interface net
        // still needs multi-driver detection.
        const ValueSymbol& sym = canonical_value_symbol(raw);
        if (sym.kind != SymbolKind::Net) {
            return;
        }
        const auto       net  = static_cast<uint32_t>(signal_of(sym));
        const NetSymbol& nsym = sym.as<NetSymbol>();
        // A tri0/tri1 net needs a resolver from its very first driver: a single
        // tri-state driver still pulls to 0/1 whenever it is off. Other kinds
        // resolve only once a second driver overlaps an existing one.
        const bool has_pull = net_pull_value(nsym.netType.netKind).has_value();
        auto&      regions  = net_driven_[net];
        bool       resolve  = has_pull;
        for (const NetRegion& p : regions) {
            if (reg.elem_lo <= p.elem_hi && p.elem_lo <= reg.elem_hi && reg.bit_lo <= p.bit_hi &&
                p.bit_lo <= reg.bit_hi) {
                // Emit routes every driver of a resolved net to its own slot and
                // folds them through the net-kind's reducer (wire -> X on
                // conflict, wand/wor -> wired-AND/OR), then applies any pull.
                resolve = true;
                break;
            }
        }
        if (resolve && resolved_nets_.insert(net).second) {
            net_resolve_op_[net] = net_resolve_tag(nsym.netType.netKind);
        }
        regions.push_back(reg);
    }

    // A whole-net driver (whole named net, dynamic select, port copy, net-decl
    // init): covers every element and every bit, so it conflicts with any other
    // driver of the same net.
    void record_net_driver_whole(const ValueSymbol& sym) {
        record_net_driver_region(sym, kWholeNet);
    }

    // Force a net to resolve through a resolver process even with a single driver
    // (a pullup/pulldown is a lone permanent driver whose value must still fold by
    // strength against any other driver). Mirrors the tri0/tri1 has_pull path.
    void force_net_resolved(ir::Signal net) {
        const auto net_u = static_cast<uint32_t>(net);
        if (resolved_nets_.insert(net_u).second) {
            net_resolve_op_[net_u] = ir::Inst::Tag::WireRes;
        }
    }

    // The root value symbol of an lvalue select chain, or null for shapes with
    // no single named root.
    static const ValueSymbol* lvalue_root(const Expression& e) {
        switch (e.kind) {
            case ExpressionKind::NamedValue:
            case ExpressionKind::HierarchicalValue:
                return &e.as<ValueExpressionBase>().symbol;
            case ExpressionKind::ElementSelect:
                return lvalue_root(e.as<ElementSelectExpression>().value());
            case ExpressionKind::RangeSelect:
                return lvalue_root(e.as<RangeSelectExpression>().value());
            case ExpressionKind::MemberAccess:
                return lvalue_root(e.as<MemberAccessExpression>().value());
            case ExpressionKind::Conversion:
                return lvalue_root(e.as<ConversionExpression>().operand());
            default:
                return nullptr;
        }
    }

    // An elaboration-time constant (parameter/localparam, enum member, genvar,
    // specparam) has a value but no signal storage. A whole reference folds at
    // the NamedValue case; a bit/part/element-select of one does not root at a
    // signal, so it must be folded rather than routed through signal_of.
    static bool is_elaboration_constant(const ValueSymbol& s) {
        switch (s.kind) {
            case SymbolKind::Parameter:
            case SymbolKind::EnumValue:
            case SymbolKind::Genvar:
            case SymbolKind::Specparam:
                return true;
            default:
                return false;
        }
    }

    // Fold a select whose base is an elaboration constant (e.g. `P[W-1:0]`,
    // LRM 11.2.1) into a constant. Returns nullopt when the base is signal-
    // backed (normal path) or when the select itself is not constant — e.g. a
    // runtime index into a constant array, which stays an unsupported gap
    // rather than a hard eval failure here.
    std::optional<ir::Index> try_lower_constant_select(const Expression& expr, ir::Builder& b, ir::SourceLoc l) {
        const ValueSymbol* root = lvalue_root(expr);
        if (root == nullptr || !is_elaboration_constant(*root)) {
            return std::nullopt;
        }
        slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
        slang::ast::EvalContext    ectx(actx);
        const slang::ConstantValue cv = expr.eval(ectx);
        if (cv.bad()) {
            return std::nullopt;
        }

        return b.constant(lower_constant(cv, *expr.type), l);
    }

    // Provide a select's base as an lvalue. A signal-backed base lowers the
    // usual way; a packed elaboration-constant base (a parameter with no
    // storage, indexed by a runtime value — e.g. `PMP_HARDWIRED[i]` with a
    // procedural loop variable in hazard3_pmp.v) is spilled into a fresh temp
    // cell so the runtime bit/part-select has something to read. A constant
    // select of such a base is already folded upstream by
    // try_lower_constant_select, so this path is the runtime-index case only.
    ir::Index select_base_lvalue(const Expression& base, ir::Builder& b, ir::SourceLoc l) {
        const ValueSymbol* root = lvalue_root(base);
        if (root != nullptr && is_elaboration_constant(*root) && base.type->getCanonicalType().isIntegral()) {
            slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
            slang::ast::EvalContext    ectx(actx);
            const slang::ConstantValue cv = base.eval(ectx);
            if (!cv.bad()) {
                const ir::Index tmp = make_arg_temp(lower_type(*base.type), b, l);
                b.binary(ir::Inst::Tag::Store, tmp, b.constant(lower_constant(cv, *base.type), l), l);
                return tmp;
            }
        }

        // A packed concatenation / replication has no lvalue root to address, so
        // a bit/part-select of it (`{a,b}[7:0]`, `{2{a}}[i]`) is spilled into a
        // fresh temp cell for the runtime select to read — same shape as the
        // elaboration-constant spill above. A fully-constant select folds
        // upstream (try_lower_constant_select), so this is the runtime case only.
        if ((base.kind == ExpressionKind::Concatenation || base.kind == ExpressionKind::Replication) &&
            base.type->getCanonicalType().isIntegral()) {
            const ir::Index tmp = make_arg_temp(lower_type(*base.type), b, l);
            b.binary(ir::Inst::Tag::Store, tmp, lower_expr(base, b), l);
            return tmp;
        }

        return lower_lvalue(base, b);
    }

    // Record the net-driver coverage of one continuous-assignment lvalue. A
    // concatenation drives each operand; any other rooted lvalue drives the
    // region computed by net_region_of.
    void record_net_driver(const Expression& lhs) {
        switch (lhs.kind) {
            case ExpressionKind::Concatenation:
                for (const Expression* op : lhs.as<ConcatenationExpression>().operands()) {
                    record_net_driver(*op);
                }
                return;
            case ExpressionKind::Conversion:
                record_net_driver(lhs.as<ConversionExpression>().operand());
                return;
            default:
                break;
        }
        const ValueSymbol* root = lvalue_root(lhs);
        if (root == nullptr || root->kind != SymbolKind::Net) {
            // Non-net or shapes rejected by lower_lvalue: nothing to track.
            return;
        }
        record_net_driver_region(*root, net_region_of(lhs, *root));
    }

    // Compute the driven region of a rooted continuous-assign lvalue: an
    // unpacked-array element band crossed with a packed bit range within one
    // element. Constant element-selects consume the outer unpacked dimensions
    // (so distinct constant indices are disjoint, and a partial select spans
    // the remaining dimensions); a trailing constant bit/part/member select
    // narrows the bit range. Any dynamic index or unsupported shape falls back
    // to the whole net, which conflicts with every other driver.
    NetRegion net_region_of(const Expression& lhs, const ValueSymbol& root) {
        // Collect select steps leaf-first, then reverse to root-first — the
        // order that consumes outer unpacked dimensions before inner packed bits
        // (`mem[i][bit]` nests the unpacked select below the packed one).
        slang::SmallVector<const Expression*, 4> steps;
        for (const Expression* cur = &lhs;;) {
            if (cur->kind == ExpressionKind::ElementSelect) {
                steps.push_back(cur);
                cur = &cur->as<ElementSelectExpression>().value();
            } else if (cur->kind == ExpressionKind::RangeSelect) {
                steps.push_back(cur);
                cur = &cur->as<RangeSelectExpression>().value();
            } else if (cur->kind == ExpressionKind::MemberAccess) {
                steps.push_back(cur);
                cur = &cur->as<MemberAccessExpression>().value();
            } else if (cur->kind == ExpressionKind::Conversion) {
                cur = &cur->as<ConversionExpression>().operand();
            } else {
                break;
            }
        }
        std::reverse(steps.begin(), steps.end());

        // Unpacked dimensions of the net, outermost first.
        slang::SmallVector<slang::ConstantRange, 4> dims;
        const slang::ast::Type*                     et = &root.getType().getCanonicalType();
        while (const auto* arr = et->as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
            dims.push_back(arr->range);
            et = &arr->elementType.getCanonicalType();
        }
        const size_t m = dims.size();

        // Suffix products: sp[k] = product of dim widths k..m-1, sp[m] = 1. Dim
        // k index p contributes p * sp[k+1] to the ordinal; a select consuming
        // t dims leaves an sp[t]-element band.
        std::vector<uint64_t> sp(m + 1, 1);
        for (size_t k = m; k-- > 0;) {
            sp[k] = sp[k + 1] * static_cast<uint64_t>(dims[k].width());
        }

        uint64_t base    = 0;
        size_t   t       = 0; // unpacked dims consumed so far
        uint32_t bit_lo  = 0;
        uint32_t bit_hi  = UINT32_MAX;
        bool     bit_set = false;
        for (const Expression* step : steps) {
            if (t < m) {
                if (step->kind != ExpressionKind::ElementSelect) {
                    return kWholeNet;
                }
                const std::optional<int32_t> c = try_const_int(step->as<ElementSelectExpression>().selector());
                if (!c) {
                    return kWholeNet;
                }
                base += static_cast<uint64_t>(dims[t].translateIndex(*c)) * sp[t + 1];
                ++t;
                continue;
            }
            // Trailing packed select(s) on the element. Constant selects compose:
            // each narrows within the sub-vector the previous select isolated
            // (`v[level][bit]` -> bit `level*W + i`), so the range accumulates
            // relative to the current window base (bit_lo). A non-constant select
            // cannot pin a static range and widens to the whole element (a
            // conservative reject downstream via packed_const).
            if (const auto br = packed_bit_range(*step)) {
                const uint32_t base_bit = bit_set ? bit_lo : 0;
                bit_lo                  = base_bit + br->first;
                bit_hi                  = base_bit + br->second;
            } else {
                bit_lo = 0;
                bit_hi = UINT32_MAX;
            }
            bit_set = true;
        }

        return NetRegion{ base, base + sp[t] - 1, bit_lo, bit_hi };
    }

    // Constant packed bit range of a trailing select on an element: a 1-bit
    // element-select -> one bit; a simple part-select -> [min, max]; a struct
    // member -> its declared field offset span (LRM 7.2.1). nullopt for a
    // dynamic or unsupported shape (the caller then covers the whole element).
    std::optional<std::pair<uint32_t, uint32_t>> packed_bit_range(const Expression& step) {
        switch (step.kind) {
            case ExpressionKind::ElementSelect: {
                const ElementSelectExpression& es = step.as<ElementSelectExpression>();
                // A constant element select of a packed vector (a 1-bit select) or
                // of a multi-dimensional packed array (a whole W-bit sub-vector at
                // stride W). `es.type` is the selected element's width — 1 for a
                // bit select, W for a sub-vector — so ordinal * W is its low bit.
                if (!es.value().type->isIntegral()) {
                    return std::nullopt;
                }
                if (const std::optional<int32_t> c = try_const_int(es.selector())) {
                    const auto w   = static_cast<uint32_t>(es.type->getBitWidth());
                    const auto ord = static_cast<uint32_t>(packed_range_of(es.value()).translateIndex(*c));
                    return std::make_pair(ord * w, ord * w + w - 1);
                }
                return std::nullopt;
            }
            case ExpressionKind::RangeSelect: {
                const RangeSelectExpression& rs = step.as<RangeSelectExpression>();
                if (!rs.value().type->isIntegral()) {
                    return std::nullopt;
                }
                // Element bit width (W): >1 for a multi-dim packed array slice, 1
                // for an ordinary vector. Bit offsets scale by W, mirroring
                // lower_range_select.
                const auto*    pa = rs.value().type->getCanonicalType().as_if<slang::ast::PackedArrayType>();
                const uint32_t w  = pa != nullptr ? static_cast<uint32_t>(pa->elementType.getBitWidth()) : 1;
                const slang::ConstantRange range = packed_range_of(rs.value());
                if (rs.getSelectionKind() == RangeSelectionKind::Simple) {
                    const std::optional<int32_t> left  = try_const_int(rs.left());
                    const std::optional<int32_t> right = try_const_int(rs.right());
                    if (!left || !right) {
                        return std::nullopt;
                    }
                    const auto a = static_cast<uint32_t>(range.translateIndex(*left)) * w;
                    const auto b = static_cast<uint32_t>(range.translateIndex(*right)) * w;
                    return std::make_pair(std::min(a, b), std::max(a, b) + w - 1);
                }
                // Indexed part-select (`+:` / `-:`, LRM 11.5.1) with a constant
                // base is a static bit range: the base element's offset (biased by
                // count-1 when the window extends away from the LSB end) scaled by
                // W, spanning count*W bits. A non-constant base is not slot-able.
                const std::optional<int32_t> base = try_const_int(rs.left());
                if (!base) {
                    return std::nullopt;
                }
                const auto    count = static_cast<uint32_t>(const_uint(rs.right()));
                const bool    down  = rs.getSelectionKind() == RangeSelectionKind::IndexedDown;
                const int32_t bias  = down == range.isDescending() ? static_cast<int32_t>(count) - 1 : 0;
                const auto    lo    = static_cast<uint32_t>(range.translateIndex(*base) - bias) * w;
                return std::make_pair(lo, lo + count * w - 1);
            }
            case ExpressionKind::MemberAccess: {
                const MemberAccessExpression& ma    = step.as<MemberAccessExpression>();
                const auto*                   field = ma.member.as_if<FieldSymbol>();
                if (field == nullptr) {
                    return std::nullopt;
                }
                const auto lsb = static_cast<uint32_t>(field->bitOffset);
                const auto msb = lsb + static_cast<uint32_t>(ma.type->getBitWidth()) - 1;
                return std::make_pair(lsb, msb);
            }
            default:
                return std::nullopt;
        }
    }

    // -- Multi-driver net resolution (LRM 6.6.1, wire/tri, no strengths) --
    //
    // A net that Classify found to have >= 2 overlapping drivers is "resolved":
    // Emit routes each of its drivers to a private full-width slot signal
    // (alloc_driver_slot) instead of storing the net directly, and
    // emit_wire_resolvers folds all the slots through WireRes into the net at the
    // end of lowering. A single-driver net is never in resolved_nets_ and keeps
    // the plain-store fast path untouched. V1 supports whole-net drivers only.

    // Whether an lvalue is a whole-net reference (the entire net, no element /
    // range / member select). A whole-net driver writes every bit of its slot,
    // so V1 resolution needs no per-bit undriven handling. A select of any kind
    // is a partial driver (deferred).
    static bool is_whole_net_lvalue(const Expression& e) {
        switch (e.kind) {
            case ExpressionKind::NamedValue:
            case ExpressionKind::HierarchicalValue:
                return true;
            case ExpressionKind::Conversion:
                return is_whole_net_lvalue(e.as<ConversionExpression>().operand());
            default:
                return false;
        }
    }

    // The resolved net an lvalue roots at, or nullopt when the net has a single
    // driver (the common case) or the lvalue does not root at a net.
    std::optional<ir::Signal> resolved_net_of(const Expression& lhs) {
        const ValueSymbol* root = lvalue_root(lhs);
        if (root == nullptr) {
            return std::nullopt;
        }
        const ValueSymbol& sym = canonical_value_symbol(*root);
        if (sym.kind != SymbolKind::Net) {
            return std::nullopt;
        }
        const auto net = signal_of(sym);
        if (!resolved_nets_.contains(static_cast<uint32_t>(net))) {
            return std::nullopt;
        }
        return net;
    }

    // Allocate a fresh full-width driver slot for one driver of resolved `net`
    // and register it (in the net's own scope) for the resolver to fold. Slots
    // power up like any signal; a tri-state driver writes its own Z, and a
    // driver that always writes the whole net leaves no undriven bits.
    // Allocate a fresh full-width slot for one driver of `net` (slot type == net
    // type, so a partial driver's slot still spans the whole net with z in its
    // undriven bits). Registered in the net's scope; cross-scope drivers fail.
    // Drive-strength level (LRM 28.11), ordered HighZ < Weak < Pull < Strong <
    // Supply; a default (unspecified) driver is Strong. Only these definite drive
    // strengths are modeled (charge strengths large/medium/small are trireg, not
    // supported). A strength is a compile-time constant threaded to the resolver.
    static uint8_t strength_level(const std::optional<slang::ast::DriveStrength>& s) {
        if (!s.has_value()) {
            return 3; // default Strong
        }
        switch (*s) {
            case slang::ast::DriveStrength::Supply:
                return 4;
            case slang::ast::DriveStrength::Strong:
                return 3;
            case slang::ast::DriveStrength::Pull:
                return 2;
            case slang::ast::DriveStrength::Weak:
                return 1;
            case slang::ast::DriveStrength::HighZ:
                return 0;
        }
        return 3;
    }

    // Pack a driver's (strength0, strength1) pair into one u16 for storage parallel
    // to its slot; high byte = strength0 (0-value drive), low byte = strength1.
    static uint16_t pack_strength(
      const std::pair<std::optional<slang::ast::DriveStrength>, std::optional<slang::ast::DriveStrength>>& ds) {
        return static_cast<uint16_t>((strength_level(ds.first) << 8) | strength_level(ds.second));
    }

    ir::Signal alloc_driver_slot(ir::Signal net, ir::SourceLoc l, uint16_t strength = 0x0303) {
        const auto net_u = static_cast<uint32_t>(net);
        const auto it    = resolved_scope_.find(net_u);
        if (it != resolved_scope_.end() && it->second != cur_scope_id()) {
            // The drivers of this net live in different instance scopes (e.g. a
            // shared interface net driven from two modules): the slots would span
            // scopes and the resolver could not address them uniformly.
            // TODO: cross-scope multiple drivers (LRM 6.6.1) — the slots and
            // resolver would need a shared home scope.
            fail("multiple drivers of a net across different scopes are not supported");
        }
        auto&          slots = resolved_slots_[net_u];
        ir::SignalInfo info;
        info.name             = std::string(module_.signal(net).name) + "$drv" + std::to_string(slots.size());
        info.type             = module_.signal(net).type;
        info.dir              = ir::SignalInfo::Direction::Internal;
        const ir::Signal slot = register_signal(std::move(info));
        slots.push_back(slot);
        resolved_strengths_[net_u].push_back(strength); // parallel to slots
        resolved_scope_[net_u] = cur_scope_id();
        resolved_loc_[net_u]   = l;
        return slot;
    }

    // An all-Z constant of `width` bits (VPI planes: val = 0, xz = 1 for every
    // bit). Used as the resolution identity in the undriven bits of a partial
    // driver's slot value.
    // A definite (2-state, z-free) all-0 or all-1 constant of `width` bits, in the
    // 4-state plane encoding. Used to inject a tri0/tri1 pull as a synthetic
    // Pull-strength driver into the strength fold.
    ir::Ref def_constant_ref(uint32_t width, bool one) {
        const uint32_t       pb = (width + 7) / 8;
        std::vector<uint8_t> bytes(2 * static_cast<size_t>(pb), 0); // xz plane = 0 (no z/x)
        if (one) {
            for (uint32_t bit = 0; bit < width; ++bit) {
                bytes[bit / 8] |= static_cast<uint8_t>(1u << (bit % 8)); // val plane = 1
            }
        }
        return module_.pool.put_value(make_int_type(width, /*is_four=*/true, /*is_signed=*/false), bytes);
    }

    ir::Ref z_constant_ref(uint32_t width) {
        const uint32_t       pb = (width + 7) / 8;
        std::vector<uint8_t> bytes(2 * static_cast<size_t>(pb), 0); // val plane = 0
        for (uint32_t bit = 0; bit < width; ++bit) {
            bytes[pb + bit / 8] |= static_cast<uint8_t>(1u << (bit % 8)); // xz plane = 1 (Z)
        }
        return module_.pool.put_value(make_int_type(width, /*is_four=*/true, /*is_signed=*/false), bytes);
    }

    // The full-width value one driver stages into its slot: for a whole-net
    // driver the driven value itself; for a constant packed partial driver
    // (`w[7:4] = ...`), the value placed at its bit range with Z — the
    // resolution identity — in every other bit, so the resolver folds each bit
    // only across the drivers that actually reach it. `driven` is the already-
    // lowered right-hand value. Shapes V2 cannot slot (dynamic index, unpacked
    // element, or a 2-state net that cannot hold the Z background) fail loudly.
    ir::Index build_driver_slot_value(ir::Signal        net,
                                      const Expression& left,
                                      ir::Index         driven,
                                      ir::Builder&      b,
                                      ir::SourceLoc     l) {
        const ValueSymbol* root = lvalue_root(left);
        if (root != nullptr && !root->getType().getCanonicalType().isIntegral()) {
            // A packed vector or packed struct is integral and folds directly;
            // an unpacked array / unpacked struct net has no single packed plane.
            // TODO: per-element slots + a per-element resolver for unpacked nets.
            fail("unpacked-array or unpacked-struct multiply-driven net is not supported");
        }
        const ir::Ref  net_ty = module_.signal(net).type;
        const uint32_t net_w  = module_.pool.layout(net_ty).width;
        if (is_whole_net_lvalue(left)) {
            return b.resize(driven, net_ty, l);
        }
        const NetRegion reg = root != nullptr ? net_region_of(left, *root) : kWholeNet;
        // A constant packed sub-range: one element band [0,0], a bounded bit
        // range strictly inside the net. Anything else (dynamic index, unpacked-
        // array element, whole-net via select) is not a slot-able partial.
        const bool packed_const = reg.elem_lo == 0 && reg.elem_hi == 0 && reg.bit_hi != UINT32_MAX &&
                                  reg.bit_lo <= reg.bit_hi && reg.bit_hi < net_w;
        if (!packed_const) {
            // TODO: dynamic-index / unpacked-array-element partial drivers (a
            // runtime-varying region needs a per-activation Z refill or a
            // per-element resolver).
            fail("dynamic or unpacked-array partial driver of a multiply-driven net is not supported");
        }
        if (module_.pool.layout(net_ty).domain != ir::Domain::Four) {
            // TODO: 2-state resolved nets have no Z to mark undriven bits, so a
            // partial driver cannot leave an identity background.
            fail("partial driver of a 2-state multiply-driven net is not supported");
        }
        const uint32_t  region_w = reg.bit_hi - reg.bit_lo + 1;
        const ir::Index rhs      = b.resize(driven, make_int_type(region_w, true, false), l);
        // Concatenation is MSB-first: { Z above the range, the value, Z below }.
        std::vector<ir::Index> parts;
        if (reg.bit_hi < net_w - 1) {
            parts.push_back(b.constant(z_constant_ref(net_w - 1 - reg.bit_hi), l));
        }
        parts.push_back(rhs);
        if (reg.bit_lo > 0) {
            parts.push_back(b.constant(z_constant_ref(reg.bit_lo), l));
        }
        return parts.size() == 1 ? parts.front() : b.concat(parts, l);
    }

    // Reject a concatenation (or conversion-wrapped) lvalue any of whose operands
    // drives a resolved net. Such an operand cannot route to a per-driver slot in
    // V1 (a concat driver spans several nets at once), so storing it directly
    // would race the resolver — fail loudly instead.
    void reject_concat_resolved_driver(const Expression& lhs) {
        switch (lhs.kind) {
            case ExpressionKind::Concatenation:
                for (const Expression* op : lhs.as<ConcatenationExpression>().operands()) {
                    reject_concat_resolved_driver(*op);
                }
                return;
            case ExpressionKind::Conversion:
                reject_concat_resolved_driver(lhs.as<ConversionExpression>().operand());
                return;
            default:
                if (resolved_net_of(lhs)) {
                    // TODO: split a concatenation driver into per-net slot stores.
                    fail("concatenation driver of a multiply-driven net is not supported");
                }
        }
    }

    // Emit one continuous-assign driver of a resolved net: stage its value (whole
    // net, or a constant packed sub-range with a Z background) into this driver's
    // slot, sensitive to the RHS reads.
    void emit_resolved_driver(ir::Signal                  net,
                              const AssignmentExpression& a,
                              const Expression&           left,
                              ir::Builder&                b,
                              ir::SourceLoc               l,
                              uint16_t                    strength = 0x0303) {
        const ir::Index  val  = build_driver_slot_value(net, left, lower_expr(a.right(), b), b, l);
        const ir::Signal slot = alloc_driver_slot(net, l, strength);
        b.binary(ir::Inst::Tag::Store, b.signal(slot, l), val, l);
        add_continuous_process(continuous_events(a), l, b);
    }

    // Fold every resolved net's driver slots through WireRes and store the
    // resolved value into the net. One self-starting process per net, sensitive
    // to all its slots; the net is written only here, so its readers wake on the
    // resolved value. Runs once per top after Emit, when every driver has
    // registered its slot.
    void emit_wire_resolvers() {
        // Every net that needs a resolver: the ones with >= 2 (or, for tri0/tri1,
        // >= 1) drivers, plus driverless tri0/tri1 nets that still pull to 0/1.
        std::vector<uint32_t> nets;
        nets.reserve(resolved_slots_.size() + net_pull_.size() + net_force_sites_.size());
        for (const auto& [net_u, slots] : resolved_slots_) {
            nets.push_back(net_u);
        }
        for (const auto& [net_u, pull] : net_pull_) {
            if (!resolved_slots_.contains(net_u)) {
                nets.push_back(net_u);
            }
        }
        // A forced net needs a resolver to inject its override even when it is
        // otherwise single-driver or undriven (an undriven forced net reverts to z
        // on release).
        for (const auto& [net_u, sites] : net_force_sites_) {
            if (!resolved_slots_.contains(net_u) && !net_pull_.contains(net_u)) {
                nets.push_back(net_u);
            }
        }
        std::sort(nets.begin(), nets.end()); // deterministic process order

        for (const uint32_t net_u : nets) {
            const ir::Signal                  net = static_cast<ir::Signal>(net_u);
            const auto                        si  = resolved_slots_.find(net_u);
            const std::span<const ir::Signal> slots =
              si != resolved_slots_.end() ? std::span<const ir::Signal>(si->second) : std::span<const ir::Signal>();
            const auto pi = net_pull_.find(net_u);

            const ir::SourceLoc l     = !slots.empty()          ? resolved_loc_[net_u]
                                        : pi != net_pull_.end() ? pi->second.loc
                                                                : ir::SourceLoc{ 0 };
            const uint32_t      scope = !slots.empty()          ? resolved_scope_[net_u]
                                        : pi != net_pull_.end() ? pi->second.scope
                                                                : ir::Process::no_scope;
            const ir::Inst::Tag op = net_resolve_op_.contains(net_u) ? net_resolve_op_[net_u] : ir::Inst::Tag::WireRes;

            // A net resolves through the strength-weighted fold when any driver
            // has a non-default (not Strong/Strong) drive strength; otherwise the
            // cheaper strengthless pairwise fold (WireRes / WandRes / WorRes).
            const auto                      st_it     = resolved_strengths_.find(net_u);
            const std::span<const uint16_t> strengths = st_it != resolved_strengths_.end()
                                                          ? std::span<const uint16_t>(st_it->second)
                                                          : std::span<const uint16_t>();
            const bool                      has_strength =
              std::any_of(strengths.begin(), strengths.end(), [](uint16_t s) { return s != 0x0303; });
            // A Supply pull (supply0/supply1) must beat a Strong driver, so it always
            // folds as a strength driver; a Pull pull (tri0/tri1) only when a real
            // driver carries an explicit strength (else the strengthless NetPull is
            // equivalent and cheaper).
            const bool supply_pull  = pi != net_pull_.end() && pi->second.strength >= 4;
            const bool use_strength = has_strength || supply_pull;

            const uint32_t net_w = module_.pool.layout(module_.signal(net).type).width;

            ir::Builder b(module_.pool);
            // Fold the driver slots (a driverless tri0/tri1 net seeds all-Z, so
            // the pull sees only Z and fills the whole net with its pull value).
            ir::Index acc;
            bool      pull_injected = false;
            if (slots.empty()) {
                acc = b.constant(z_constant_ref(net_w), l);
            } else if (use_strength) {
                if (op != ir::Inst::Tag::WireRes) {
                    // Wired-AND / wired-OR nets combine drivers by value, not by
                    // strength; mixing the two resolution models is not defined here.
                    // TODO: drive strengths on wand/wor nets (LRM 6.6.1-6.6.3).
                    fail("drive strengths on a wand/wor net are not supported");
                }
                std::vector<ir::Index> slot_vals;
                std::vector<uint16_t>  str_vec(strengths.begin(), strengths.end());
                slot_vals.reserve(slots.size() + 1);
                for (const ir::Signal s : slots) {
                    slot_vals.push_back(b.unary(ir::Inst::Tag::Load, b.signal(s, l), l));
                }
                if (pi != net_pull_.end()) {
                    // A tri0/tri1 (Pull) or supply0/supply1 (Supply) pull is a driver
                    // of 0 / 1 at its strength, so it must compete in the strength
                    // fold — a weaker driver loses to it — not just fill leftover Z as
                    // net_pull does. Inject it as a synthetic driver and skip the
                    // post-fold pull.
                    const bool    one = pi->second.value != 0;
                    const uint8_t str = pi->second.strength;
                    slot_vals.push_back(b.constant(def_constant_ref(net_w, one), l));
                    str_vec.push_back(one ? static_cast<uint16_t>(str)        // (highz0, strN)
                                          : static_cast<uint16_t>(str << 8)); // (strN, highz1)
                    pull_injected = true;
                }
                acc = b.strength_res(slot_vals, str_vec, l);
            } else {
                acc = b.unary(ir::Inst::Tag::Load, b.signal(slots[0], l), l);
                for (size_t k = 1; k < slots.size(); ++k) {
                    const ir::Index next = b.unary(ir::Inst::Tag::Load, b.signal(slots[k], l), l);
                    acc                  = b.binary(op, acc, next, l);
                }
            }
            if (pi != net_pull_.end() && !pull_injected) {
                acc = b.net_pull(acc, static_cast<uint32_t>(pi->second.value), l);
            }
            // Store the resolved driver fold, then overlay every active force site
            // (LRM 10.6.2). Net force writes the net storage in place at each site's
            // range [lo, hi], so unforced bits keep the fold and z is preserved (a
            // positioned store, not a bitwise mask). A released site (active === 0) is
            // skipped, so re-running the resolver reverts those bits to the fold. Each
            // site's active/val join the sensitivity so force apply and release re-run
            // this process.
            const auto                          fs_it = net_force_sites_.find(net_u);
            const std::span<const NetForceSite> sites = fs_it != net_force_sites_.end()
                                                          ? std::span<const NetForceSite>(fs_it->second)
                                                          : std::span<const NetForceSite>();
            b.binary(ir::Inst::Tag::Store, b.signal(net, l), acc, l);
            for (const NetForceSite& site : sites) {
                const ir::Index net_lv = (site.lo == 0 && site.hi == net_w - 1)
                                           ? b.signal(net, l)
                                           : b.part_select(b.signal(net, l), site.hi, site.lo, l);
                b.open_region();
                b.binary(ir::Inst::Tag::Store, net_lv, b.unary(ir::Inst::Tag::Load, b.signal(site.val, l), l), l);
                const ir::ExtraSlice then_r = b.close_region();
                b.open_region();
                const ir::ExtraSlice else_r = b.close_region();
                b.cond(site_is(site.active, 1, b, l), then_r, else_r, l);
            }

            std::vector<ir::WaitEvent> wait_events;
            wait_events.reserve(slots.size() + sites.size() * 2);
            for (const ir::Signal s : slots) {
                wait_events.push_back(ir::WaitEvent{ .signal = s, .edge = ir::Edge::Any });
            }
            for (const NetForceSite& site : sites) {
                wait_events.push_back(ir::WaitEvent{ .signal = site.active, .edge = ir::Edge::Any });
                wait_events.push_back(ir::WaitEvent{ .signal = site.val, .edge = ir::Edge::Any });
            }
            module_.add_process(ir::Process{ .activation  = ir::Activation::Always,
                                             .wait_events = std::move(wait_events),
                                             .self_start  = true,
                                             .span        = ir::SourceSpan{ l, l },
                                             .ir          = b.finish(),
                                             .scope       = scope });
        }
    }

    // -- Processes --

    void lower_continuous_assign(const ContinuousAssignSymbol& sym) {
        const uint16_t    strength = pack_strength(sym.getDriveStrength());
        const Expression& e        = sym.getAssignment();
        if (e.kind != ExpressionKind::Assignment) {
            fail("malformed continuous assignment");
        }
        const AssignmentExpression& a    = e.as<AssignmentExpression>();
        const Expression&           left = a.left();

        // `assign #d lhs = rhs;` carries an inertial net delay (LRM 10.3.3). Only a
        // single `#d` DelayControl is lowered; a rise/fall/turn-off triple selects
        // a per-transition delay Clotho has no representation for.
        const TimingControl* delay = sym.getDelay();
        if (delay != nullptr && delay->kind != TimingControlKind::Delay) {
            // TODO: continuous-assign rise/fall/turn-off (vector-net transition)
            // delays, LRM 10.3.3 / 28.16.
            fail("continuous assignment rise/fall/turn-off delays (assign #(a,b,c)) are "
                 "not supported");
        }

        if (cur_pass_ == Pass::Classify) {
            record_net_driver(left);
            return;
        }

        ir::Builder         b(module_.pool);
        const ir::SourceLoc l = to_source_loc(sym.location);
        if (const std::optional<ir::Signal> net = resolved_net_of(left)) {
            if (delay != nullptr) {
                // TODO: per-driver inertial delay before multi-driver net
                // resolution (LRM 10.3.3) — the resolver folds every driver's slot
                // with no per-driver timing.
                fail("delay on a multiply-driven (resolved) net is not supported");
            }
            // Multiply-driven net: this driver stages its value into its own
            // slot; the resolver folds every driver's slot (emit_wire_resolvers).
            emit_resolved_driver(*net, a, left, b, l, strength);
            return;
        }
        // A concatenation lvalue has no single root, so resolved_net_of misses
        // it; reject it loudly if an operand drives a resolved net rather than
        // silently storing past the resolver.
        reject_concat_resolved_driver(left);

        if (delay != nullptr) {
            // Only a whole integral scalar / packed net lvalue is lowered — the
            // deferred record is monomorphized per whole signal (like `x <= #d`),
            // so a select / concat / aggregate target has no record shape.
            // TODO: inertial delay on a bit/part-select, concat, or aggregate net.
            const bool whole_scalar =
              (left.kind == ExpressionKind::NamedValue || left.kind == ExpressionKind::HierarchicalValue) &&
              left.type->isIntegral() && !left.type->isUnpackedArray() && !is_aggregate(*left.type);
            if (!whole_scalar) {
                fail("continuous assignment delay is only supported for a whole integral "
                     "scalar target");
            }
            // The inertial decide compares both value planes as i64, so the net's
            // mm plane must fit 64 bits (a 4-state net packs must|may, halving the
            // usable width to 32).
            // TODO: inertial delay on a net wider than 64 value bits.
            const uint32_t width    = left.type->getBitWidth();
            const uint32_t mm_width = left.type->isFourState() ? 2 * width : width;
            if (mm_width > 64) {
                fail("inertial delay on a net wider than 64 value bits is not supported");
            }
            const ir::Index rhs   = lower_expr(a.right(), b);
            const ir::Index ticks = scaled_delay(delay->as<DelayControl>().expr, b);
            b.store_inertial_delay(lower_lvalue(left, b), rhs, ticks, l);
            add_continuous_process(continuous_events(e), l, b);
            return;
        }

        lower_assign(a, b);

        // A continuous assign is a process sensitive to the source elements of
        // its expression (LRM 4.9.1): every signal the RHS reads, plus any read
        // in an LHS selector (`assign mem[i] = x` is sensitive to i). A forced
        // variable's driver also wakes on force_site so release reverts to it.
        add_continuous_process(with_force_wake(continuous_events(e), left), l, b);
    }

    // The wait events of a continuous assignment: every signal its expression
    // reads, as an any-change wait (LRM 4.9.1). Unlike inferred (@*)
    // sensitivity, a written signal is NOT subtracted: a net that is both
    // driven and read is real combinational feedback (`assign y = a & y`) and
    // must stay sensitive. An empty list (constant RHS) yields a run-once
    // process, which is the required time-zero evaluation.
    //
    // A continuous assign is sensitive only to the operands of its RHS
    // expression (10.3.2), so a called function's argument expressions are
    // sensitive but signals the function reads internally are not — the
    // function-body contribution is an always_comb-only rule (9.2.2.2.2).
    // ImplicitEvent mode enforces that. Verified vs iverilog: with
    // `assign y = f(x)` where f reads module signal g, changing g alone does
    // not re-evaluate y.
    std::vector<ir::WaitEvent> continuous_events(const Expression& e) {
        std::vector<ir::WaitEvent> events;
        SensitivityCollector       c(sigmap_, SensitivityMode::ImplicitEvent);
        e.visit(c);
        for (const ir::Signal s : c.reads) {
            events.push_back(ir::WaitEvent{ .signal = s, .edge = ir::Edge::Any });
        }
        return events;
    }

    // Create the always-active, self-starting process every continuous
    // construct (continuous assign, net declaration assignment, port-connection
    // copy) lowers to: it evaluates once at time zero so it settles from
    // declaration-initialized values, then re-evaluates whenever a wait event
    // fires (LRM 4.9.1, 23.3.3).
    void add_continuous_process(std::vector<ir::WaitEvent> wait_events, ir::SourceLoc l, ir::Builder& b) {
        module_.add_process(ir::Process{ .activation  = ir::Activation::Always,
                                         .wait_events = std::move(wait_events),
                                         .self_start  = true,
                                         .span        = ir::SourceSpan{ l, l },
                                         .ir          = b.finish(),
                                         .scope       = cur_scope_id() });
    }

    // -- Procedural continuous assignment: force / release (LRM 10.6.2) --
    //
    // Whole-scalar variables (integral or real) and nets. Each forceable signal
    // carries a hidden 2-state i32 `force_site` signal (0 = not forced, else the
    // compile-time id of the active textual force site). Ordinary procedural /
    // continuous writes to the variable are gated `if (force_site === 0)`; a
    // `force` sets the site and writes unconditionally, plus arms a continuous
    // re-eval process that re-applies its RHS whenever the RHS changes (LRM's
    // continuous relationship); `release` clears the site and the value holds. Per
    // textual force site ids give last-force-wins: a superseded site's re-eval
    // process sees `force_site !== its id` and stops writing. Nets, bit/part/
    // element-selects, aggregates, and `assign`/`deassign` are guarded loud below.
    struct ForceInfo {
        ir::Signal site{ 0 };     // force_site, always allocated
        uint32_t   next_site = 0; // ids handed to textual force sites, 1-based
        // Second override layer: the procedural continuous `assign` statement (LRM
        // 10.6.1), priority below force and above ordinary procedural writes.
        // Present only when the variable is an `assign` target somewhere.
        bool       has_assign = false;
        ir::Signal assign_site{ 0 };
        uint32_t   next_assign = 0;
    };
    ankerl::unordered_dense::map<uint32_t, ForceInfo> forceable_;

    // One `force` of a net (LRM 10.6.2), whole or a constant bit/part-select. A net
    // has no procedural writers to gate; instead each force site contributes a
    // range [lo, hi] whose bits the net's resolver overlays with `val` while
    // `active` != 0 (emit_wire_resolvers). `val` is exactly range-wide. Per-site
    // (not a single net force_val) so disjoint partial forces coexist and each
    // releases independently.
    struct NetForceSite {
        ir::Signal active{ 0 }; // 2-state i32, 0 = inactive
        ir::Signal val{ 0 };    // (hi - lo + 1)-wide forced value
        uint32_t   lo = 0, hi = 0;
    };
    // Net handle -> its force sites (in registration order; the resolver blends
    // them in that order, exact for disjoint ranges).
    ankerl::unordered_dense::map<uint32_t, std::vector<NetForceSite>> net_force_sites_;
    // A `force` statement -> (net handle, index into net_force_sites_) so the Emit
    // lowering reuses the site the Collect scan created.
    ankerl::unordered_dense::map<const void*, std::pair<uint32_t, uint32_t>> stmt_force_site_;

    // The whole-scalar force/release target an lvalue names (variable or net), or
    // null for a shape Phase 1 does not handle (a select, a concat, an aggregate, a
    // string). Integral and real/shortreal scalars are handled — the force
    // machinery is type-generic (the value store is a plain lower_expr + Store; the
    // force_site state is always integral). A real net is illegal (slang rejects),
    // so a real target is always a variable. Sets `*is_net` when non-null.
    const ValueSymbol* force_target(const Expression& lhs, bool* is_net) {
        if (lhs.kind != ExpressionKind::NamedValue && lhs.kind != ExpressionKind::HierarchicalValue) {
            return nullptr;
        }
        const slang::ast::Type& t = lhs.type->getCanonicalType();
        if (!t.isIntegral() && !t.isFloating()) {
            return nullptr; // string / aggregate / unpacked / event / class
        }
        const ValueSymbol& sym = lhs.as<ValueExpressionBase>().symbol;
        if (is_net != nullptr) {
            *is_net = canonical_value_symbol(sym).kind == SymbolKind::Net;
        }
        return &sym;
    }

    // The whole-scalar VARIABLE an lvalue names (integral or real), or null for a
    // net / any other shape. Used by the `assign` layer (variables only) and the gate.
    const ValueSymbol* force_target_var(const Expression& lhs) {
        bool               is_net = false;
        const ValueSymbol* sym    = force_target(lhs, &is_net);
        return (sym != nullptr && !is_net) ? sym : nullptr;
    }

    // The ForceInfo for a signal already registered forceable, or null.
    ForceInfo* force_info_of(const ValueSymbol& sym) {
        const auto sit = sigmap_.find(&canonical_value_symbol(sym));
        if (sit == sigmap_.end()) {
            return nullptr;
        }
        const auto fit = forceable_.find(static_cast<uint32_t>(sit->second));
        return fit == forceable_.end() ? nullptr : &fit->second;
    }

    // Collect-pass scan: register the hidden per-target state for every `force` /
    // `assign` site in a procedural block, so writers/resolvers lowered later in
    // Emit see the target as forceable.
    void scan_force_targets(const Statement& body) {
        struct Scan : ASTVisitor<Scan, VisitFlags::AllGood> {
            Lowerer* self;
            void     handle(const ProceduralAssignStatement& s) {
                if (s.assignment.kind == ExpressionKind::Assignment) {
                    self->register_pca_site(s);
                }
                visitDefault(s);
            }
        };
        Scan v;
        v.self = this;
        body.visit(v);
    }

    // A hidden 2-state i32 state signal (`force_site` / `assign_site` / net force
    // `active`) that powers up to 0.
    ir::Signal new_pca_state(const char* tag, const ValueSymbol& sym) {
        ir::SignalInfo info;
        info.name = prefix_ + tag + "." + std::string(sym.name) + "." + std::to_string(temp_id_++);
        info.type = make_int_type(32, false, false);
        return register_signal(std::move(info));
    }

    // Route one force/assign statement to the variable or net registration path.
    void register_pca_site(const ProceduralAssignStatement& s) {
        const Expression&  lhs    = s.assignment.as<AssignmentExpression>().left();
        const ValueSymbol* root   = lvalue_root(lhs);
        const bool         is_net = root != nullptr && canonical_value_symbol(*root).kind == SymbolKind::Net;
        if (is_net) {
            if (s.isForce) {
                register_net_force_site(s, lhs, *root); // whole or const select
            }
            return; // `assign` on a net is illegal (slang rejects)
        }
        register_pca_target(lhs, s.isForce); // whole-scalar variable
    }

    // Register one net `force` site (whole net or a constant bit/part-select of it).
    // Allocates the site's `active` + range-wide `val` signals and marks the net for
    // resolution (emit_wire_resolvers overlays every active site). A dynamic /
    // non-constant select, or a concat, is left unregistered and guarded at lowering.
    void register_net_force_site(const ProceduralAssignStatement& s, const Expression& lhs, const ValueSymbol& root) {
        const auto sit = sigmap_.find(&canonical_value_symbol(root));
        if (sit == sigmap_.end()) {
            return; // hierarchical / not-yet-collected: guarded loud
        }
        const auto     net_u = static_cast<uint32_t>(sit->second);
        const uint32_t net_w = module_.pool.layout(module_.signal(sit->second).type).width;

        uint32_t lo = 0, hi = net_w - 1;
        if (lhs.kind != ExpressionKind::NamedValue && lhs.kind != ExpressionKind::HierarchicalValue) {
            const auto r = packed_bit_range(lhs);
            if (!r) {
                return; // dynamic / unsupported select: guarded loud at lowering
            }
            lo = r->first;
            hi = r->second;
        }
        NetForceSite site;
        site.active = new_pca_state("$force_active", root);
        site.lo     = lo;
        site.hi     = hi;
        ir::SignalInfo vinfo;
        vinfo.name = prefix_ + "$force_val." + std::string(root.name) + "." + std::to_string(temp_id_++);
        vinfo.type = make_int_type(hi - lo + 1, /*four_state=*/true, /*is_signed=*/false);
        site.val   = register_signal(std::move(vinfo));

        auto&          sites = net_force_sites_[net_u];
        const uint32_t idx   = static_cast<uint32_t>(sites.size());
        sites.push_back(site);
        stmt_force_site_[&s] = { net_u, idx };
        if (resolved_nets_.insert(net_u).second) {
            net_resolve_op_[net_u] = net_resolve_tag(canonical_value_symbol(root).as<NetSymbol>().netType.netKind);
        }
    }

    // Register a whole-scalar-VARIABLE `force` (is_force) or `assign` (!is_force)
    // target. force_site is allocated on first registration; assign_site is added
    // when the variable is an `assign` target.
    void register_pca_target(const Expression& lhs, bool is_force) {
        const ValueSymbol* sym = force_target_var(lhs);
        if (sym == nullptr) {
            return; // unsupported shape (net handled elsewhere): guarded loud
        }
        const auto sit = sigmap_.find(&canonical_value_symbol(*sym));
        if (sit == sigmap_.end()) {
            return; // not registered in this scope (hierarchical): guarded loud
        }
        const auto [it, inserted] = forceable_.try_emplace(static_cast<uint32_t>(sit->second));
        ForceInfo& fi             = it->second;
        if (inserted) {
            fi.site = new_pca_state("$force_site", *sym);
        }
        if (!is_force && !fi.has_assign) {
            fi.has_assign  = true;
            fi.assign_site = new_pca_state("$assign_site", *sym);
        }
    }

    // A continuous driver (module-level `assign`) of a forced variable must also
    // wake on `force_site` so that `release` (force_site -> 0) re-evaluates it and
    // reverts the variable to the driver's current value (LRM 10.6.2 reestablish).
    // Appends that wait event when `lhs`'s root is forceable; a no-op otherwise.
    std::vector<ir::WaitEvent> with_force_wake(std::vector<ir::WaitEvent> ev, const Expression& lhs) {
        if (const ValueSymbol* r = lvalue_root(lhs)) {
            if (ForceInfo* fi = force_info_of(*r)) {
                ev.push_back(ir::WaitEvent{ .signal = fi->site, .edge = ir::Edge::Any });
            }
        }
        return ev;
    }

    // Constant of the force_site signal's type (2-state i32).
    ir::Index site_const(uint32_t id, ir::Builder& b, ir::SourceLoc l) {
        return b.constant(module_.pool.put_int(make_int_type(32, false, false), id), l);
    }

    // `force_site === id` (CaseEq never yields x; the site is 2-state anyway).
    ir::Index site_is(ir::Signal site, uint32_t id, ir::Builder& b, ir::SourceLoc l) {
        return b.binary(
          ir::Inst::Tag::CaseEq, b.unary(ir::Inst::Tag::Load, b.signal(site, l), l), site_const(id, b, l), l);
    }

    // `not forced` and, if an assign layer exists, `not assigned` — the predicate
    // that lets an ordinary write / the assign-layer driver through. force > assign
    // > ordinary (LRM 10.6): ordinary is gated on both, the assign driver on force.
    ir::Index not_forced(const ForceInfo& fi, bool also_assign, ir::Builder& b, ir::SourceLoc l) {
        ir::Index pred = site_is(fi.site, 0, b, l);
        if (also_assign && fi.has_assign) {
            pred = b.binary(ir::Inst::Tag::Land, pred, site_is(fi.assign_site, 0, b, l), l);
        }
        return pred;
    }

    // An ordinary blocking/nonblocking write to a forced/assigned variable:
    // evaluate the RHS (side effects run regardless, LRM), then store only while
    // neither a force nor an assign is active.
    ir::Index gated_store(const AssignmentExpression& a, const ForceInfo& fi, ir::Builder& b) {
        const ir::SourceLoc l    = loc(a);
        const ir::Inst::Tag tag  = a.isNonBlocking() ? ir::Inst::Tag::StoreNb : ir::Inst::Tag::Store;
        const ir::Index     rhs  = lower_expr(a.right(), b);
        const ir::Index     pred = not_forced(fi, /*also_assign=*/true, b, l);
        b.open_region();
        b.binary(tag, lower_lvalue(a.left(), b, /*is_write=*/true), rhs, l);
        const ir::ExtraSlice then_r = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_r = b.close_region();
        b.cond(pred, then_r, else_r, l);
        return rhs;
    }

    // Common target resolution for force / assign / release / deassign: the whole
    // integral variable, with the shape and port guards. Fails loud on any shape
    // Phase 1 does not handle. `verb` names the statement in the diagnostic.
    // An input/inout-port variable is driven from outside via a port-copy
    // continuous process that is not force_site-aware, so release/deassign could
    // not reestablish the external driver (LRM 10.6). Internal vars and output
    // ports (driven inside, by a gated assign / procedural write) are handled.
    // TODO: force-wake port-copy drivers to lift this.
    bool is_externally_driven_port(const ValueSymbol& sym) {
        const ir::SignalInfo::Direction dir = module_.signals()[static_cast<uint32_t>(signal_of(sym))].dir;
        return dir == ir::SignalInfo::Direction::Input || dir == ir::SignalInfo::Direction::Inout;
    }

    const ValueSymbol* pca_target_var(const Expression& lhs, const char* verb) {
        const ValueSymbol* sym = force_target_var(lhs);
        if (sym == nullptr) {
            fail(std::string(verb) + " is only supported on a whole integral variable "
                                     "(LRM 10.6); nets, selects, and aggregates are not yet supported");
        }
        if (is_externally_driven_port(*sym)) {
            fail(std::string(verb) + " on an input or inout port variable is not supported");
        }
        return sym;
    }

    // Build a continuous re-eval process that stores `a.right()` into `v` while
    // `pred_fn(rb)` holds, sensitive to the RHS reads plus `extra` wait events.
    template<typename PredFn>
    void add_pca_reeval(const AssignmentExpression& a,
                        ir::Signal                  v,
                        ir::SourceLoc               l,
                        std::vector<ir::WaitEvent>  extra,
                        PredFn                      pred_fn) {
        ir::Builder     rb(module_.pool);
        const ir::Index pred = pred_fn(rb);
        rb.open_region();
        rb.binary(ir::Inst::Tag::Store, rb.signal(v, l), lower_expr(a.right(), rb), l);
        const ir::ExtraSlice then_r = rb.close_region();
        rb.open_region();
        const ir::ExtraSlice else_r = rb.close_region();
        rb.cond(pred, then_r, else_r, l);
        std::vector<ir::WaitEvent> ev = continuous_events(a.right());
        ev.insert(ev.end(), extra.begin(), extra.end());
        add_continuous_process(std::move(ev), l, rb);
    }

    void lower_proc_assign(const ProceduralAssignStatement& s, ir::Builder& b) {
        if (s.assignment.kind != ExpressionKind::Assignment) {
            fail("malformed force/assign statement");
        }
        const AssignmentExpression& a = s.assignment.as<AssignmentExpression>();
        const ir::SourceLoc         l = loc(s);

        if (s.isForce) {
            bool               is_net = false;
            const ValueSymbol* sym    = force_target(a.left(), &is_net);
            if (sym == nullptr && !stmt_force_site_.contains(&s)) {
                fail("force is only supported on a whole variable/net or a constant "
                     "bit/part-select of a net (LRM 10.6.2); a select of a variable, "
                     "a concatenation, and an aggregate are not yet supported");
            }
            if (is_net || stmt_force_site_.contains(&s)) {
                // Net force (LRM 10.6.2), whole or a constant bit/part-select: set the
                // site's `active` flag and range-wide `val`; the net's resolver
                // overlays those bits while active, and reverts on release
                // (emit_wire_resolvers). Track the RHS into `val` while active.
                const auto it = stmt_force_site_.find(&s);
                if (it == stmt_force_site_.end()) {
                    fail("force on a dynamic or non-constant net bit/part-select is not "
                         "supported (only a constant select, LRM 10.6.2)");
                }
                const auto [net_u, idx]   = it->second;
                const NetForceSite& site  = net_force_sites_[net_u][idx];
                const auto          net   = static_cast<ir::Signal>(net_u);
                const uint32_t      net_w = module_.pool.layout(module_.signal(net).type).width;
                const ir::Index     rhs   = lower_expr(a.right(), b);
                b.binary(ir::Inst::Tag::Store, b.signal(site.active, l), site_const(1, b, l), l);
                b.binary(ir::Inst::Tag::Store, b.signal(site.val, l), rhs, l);
                // Eager positioned apply so a same-instant read (`force n=v; if
                // (n===v)`) sees it — the resolver would otherwise update n one delta
                // later. The resolver re-affirms the same value when it runs.
                const ir::Index net_lv = (site.lo == 0 && site.hi == net_w - 1)
                                           ? b.signal(net, l)
                                           : b.part_select(b.signal(net, l), site.hi, site.lo, l);
                b.binary(ir::Inst::Tag::Store, net_lv, rhs, l);
                add_pca_reeval(a, site.val, l, {}, [&](ir::Builder& rb) { return site_is(site.active, 1, rb, l); });
                return;
            }
            ForceInfo* fip = force_info_of(*sym);
            if (fip == nullptr) {
                // The Collect scan registers every in-scope target; a cross-scope
                // (hierarchical) target works when its instance was elaborated before
                // the force was scanned, else it is not yet in sigmap here.
                fail("force on a target not elaborated before the force statement is "
                     "not supported (declare the instance before the forcing block)");
            }
            if (is_externally_driven_port(*sym)) {
                fail("force on an input or inout port variable is not supported");
            }
            // Variable force: highest priority. Apply now unconditionally, then track
            // the RHS while this site stays the active force (last-force-wins).
            ForceInfo&       fi = *fip;
            const uint32_t   id = ++fi.next_site;
            const ir::Signal v  = signal_of(*sym);
            b.binary(ir::Inst::Tag::Store, b.signal(fi.site, l), site_const(id, b, l), l);
            b.binary(ir::Inst::Tag::Store, b.signal(v, l), lower_expr(a.right(), b), l);
            add_pca_reeval(a, v, l, {}, [&](ir::Builder& rb) { return site_is(fi.site, id, rb, l); });
            return;
        }

        // Procedural continuous `assign` (LRM 10.6.1) — variables only.
        const ValueSymbol* sym = pca_target_var(a.left(), "procedural continuous assign");
        ForceInfo*         fip = force_info_of(*sym);
        if (fip == nullptr) {
            fail("procedural continuous assign on a hierarchical or cross-scope target "
                 "is not supported");
        }
        ForceInfo&       fi = *fip;
        const ir::Signal v  = signal_of(*sym);

        // Procedural continuous `assign` (LRM 10.6.1): overrides ordinary procedural
        // writes, is itself overridden by force. assign_site was allocated by the
        // scan. Apply now while not force-overridden, then track the RHS; the
        // re-eval also wakes on force_site so `release` reestablishes this assign.
        const uint32_t id = ++fi.next_assign;
        b.binary(ir::Inst::Tag::Store, b.signal(fi.assign_site, l), site_const(id, b, l), l);
        {
            const ir::Index pred = not_forced(fi, /*also_assign=*/false, b, l);
            b.open_region();
            b.binary(ir::Inst::Tag::Store, b.signal(v, l), lower_expr(a.right(), b), l);
            const ir::ExtraSlice then_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice else_r = b.close_region();
            b.cond(pred, then_r, else_r, l);
        }
        add_pca_reeval(a, v, l, { ir::WaitEvent{ .signal = fi.site, .edge = ir::Edge::Any } }, [&](ir::Builder& rb) {
            return rb.binary(
              ir::Inst::Tag::Land, site_is(fi.assign_site, id, rb, l), not_forced(fi, /*also_assign=*/false, rb, l), l);
        });
    }

    void lower_proc_deassign(const ProceduralDeassignStatement& s, ir::Builder& b) {
        const Expression&   lv     = s.lvalue;
        const ValueSymbol*  root   = lvalue_root(lv);
        const bool          is_net = root != nullptr && canonical_value_symbol(*root).kind == SymbolKind::Net;
        const ir::SourceLoc l      = loc(s);

        if (is_net) {
            if (!s.isRelease) {
                fail("deassign of a net is not legal (deassign applies to a variable's "
                     "procedural continuous assignment, LRM 10.6.1)");
            }
            release_net(lv, *root, b, l);
            return;
        }

        // Variable release / deassign.
        const ValueSymbol* sym = force_target_var(lv);
        if (sym == nullptr) {
            fail(std::string(s.isRelease ? "release" : "deassign") +
                 " is only supported on a whole variable/net or a constant bit/part-"
                 "select of a net (LRM 10.6)");
        }
        ForceInfo* fi = force_info_of(*sym);
        if (fi == nullptr) {
            // release/deassign of a variable never forced/assigned is a legal no-op
            // (LRM 10.6): no site state to clear, and the value already holds.
            return;
        }
        if (s.isRelease) {
            // Clear the force. Storing force_site services its wait queue and wakes
            // everything gated on it: a variable's active assign / continuous driver
            // reestablishes, otherwise the value holds (LRM 10.6.2).
            b.binary(ir::Inst::Tag::Store, b.signal(fi->site, l), site_const(0, b, l), l);
        } else if (fi->has_assign) {
            // deassign (LRM 10.6.1): end the procedural continuous assign; the value
            // holds. A never-assigned variable is a no-op (no assign_site).
            b.binary(ir::Inst::Tag::Store, b.signal(fi->assign_site, l), site_const(0, b, l), l);
        }
    }

    // `release net` / `release net[hi:lo]` (LRM 10.6.2): clear every active force
    // site of the net whose range is covered by the release range; the resolver
    // reverts those bits to the driver value. Whole-net release covers all sites.
    void release_net(const Expression& lv, const ValueSymbol& root, ir::Builder& b, ir::SourceLoc l) {
        const auto sit = sigmap_.find(&canonical_value_symbol(root));
        if (sit == sigmap_.end()) {
            return; // never registered (hierarchical): a release with no force is a no-op
        }
        const auto fs = net_force_sites_.find(static_cast<uint32_t>(sit->second));
        if (fs == net_force_sites_.end()) {
            return; // net never forced: no-op
        }
        const uint32_t net_w = module_.pool.layout(module_.signal(sit->second).type).width;
        uint32_t       rlo = 0, rhi = net_w - 1;
        if (lv.kind != ExpressionKind::NamedValue && lv.kind != ExpressionKind::HierarchicalValue) {
            const auto r = packed_bit_range(lv);
            if (!r) {
                fail("release of a dynamic or non-constant net bit/part-select is not "
                     "supported (only a constant select, LRM 10.6.2)");
            }
            rlo = r->first;
            rhi = r->second;
        }
        for (const NetForceSite& site : fs->second) {
            if (site.lo >= rlo && site.hi <= rhi) {
                b.binary(ir::Inst::Tag::Store, b.signal(site.active, l), site_const(0, b, l), l);
            }
        }
    }

    // A net declaration assignment (`wire w = expr;`) is a continuous assignment
    // (LRM 6.7.1 / 10.3.3), NOT a one-shot initialization like a variable's: slang
    // models it as the net's initializer expression rather than a separate
    // ContinuousAssignSymbol, so it is lowered here into the same kind of process a
    // bare `assign` produces. The initializer is already converted to the net type
    // by slang, so the store needs no extra resize.
    void lower_net_initializer(const NetSymbol& ns) {
        const Expression* init = ns.getInitializer();
        if (init == nullptr) {
            return;
        }
        if (cur_pass_ == Pass::Classify) {
            record_net_driver_whole(ns);
            return;
        }
        const bool resolved = resolved_nets_.contains(static_cast<uint32_t>(signal_of(ns)));
        if (is_aggregate(ns.getType())) {
            if (resolved) {
                // TODO: multi-driver resolution of an unpacked-aggregate net —
                // WireRes folds packed planes only.
                fail("multiple drivers on an aggregate net are not supported");
            }
            // A whole unpacked-struct / aggregate net initializer is a whole-object
            // continuous copy (one process on the source's sensitivity), the same
            // as a bare `assign n = ...` on a struct.
            ir::Builder         ab(module_.pool);
            const ir::SourceLoc al = loc(*init);
            emit_agg_store(value_lvalue(ns, ab, al), lower_type(ns.getType()), *init, ir::Inst::Tag::Store, ab, al);
            add_continuous_process(continuous_events(*init), to_source_loc(ns.location), ab);
            return;
        }
        ir::Builder         b(module_.pool);
        const ir::SourceLoc l = loc(*init);
        if (resolved) {
            // A net-declaration assignment is a whole-net driver: stage the
            // initializer into this driver's slot (emit_wire_resolvers folds it).
            const ir::Signal slot = alloc_driver_slot(signal_of(ns), l, pack_strength(ns.getDriveStrength()));
            b.binary(
              ir::Inst::Tag::Store, b.signal(slot, l), b.resize(lower_expr(*init, b), lower_type(ns.getType()), l), l);
            add_continuous_process(continuous_events(*init), to_source_loc(ns.location), b);
            return;
        }
        b.binary(ir::Inst::Tag::Store, value_lvalue(ns, b, l), lower_expr(*init, b), l);
        add_continuous_process(continuous_events(*init), to_source_loc(ns.location), b);
    }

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

    // Map a built-in three-state gate name to its TriGate; nullopt otherwise.
    static std::optional<TriGate> tristate_gate_of(std::string_view name) {
        if (name == "bufif1") {
            return TriGate{ .active_high = true, .invert = false };
        }
        if (name == "bufif0") {
            return TriGate{ .active_high = false, .invert = false };
        }
        if (name == "notif1") {
            return TriGate{ .active_high = true, .invert = true };
        }
        if (name == "notif0") {
            return TriGate{ .active_high = false, .invert = true };
        }

        return std::nullopt;
    }

    // Map a built-in gate primitive name to its GateOp; nullopt for primitives
    // outside the supported set.
    static std::optional<GateOp> gate_op_of(std::string_view name) {
        if (name == "and") {
            return GateOp::And;
        }
        if (name == "nand") {
            return GateOp::Nand;
        }
        if (name == "or") {
            return GateOp::Or;
        }
        if (name == "nor") {
            return GateOp::Nor;
        }
        if (name == "xor") {
            return GateOp::Xor;
        }
        if (name == "xnor") {
            return GateOp::Xnor;
        }
        if (name == "buf") {
            return GateOp::Buf;
        }
        if (name == "not") {
            return GateOp::Not;
        }

        return std::nullopt;
    }

    // Fold IR op for each gate type (XNOR folds with XOR, then inverts).
    static ir::Inst::Tag gate_fold_tag(GateOp op) {
        switch (op) {
            case GateOp::And:
            case GateOp::Nand:
                return ir::Inst::Tag::Band;
            case GateOp::Or:
            case GateOp::Nor:
            case GateOp::Buf:
            case GateOp::Not:
                return ir::Inst::Tag::Bor;
            case GateOp::Xor:
            case GateOp::Xnor:
                return ir::Inst::Tag::Bxor;
        }
        __builtin_unreachable();
    }

    static bool gate_inverted(GateOp op) {
        return op == GateOp::Nand || op == GateOp::Nor || op == GateOp::Not || op == GateOp::Xnor;
    }

    // Strip conversion wrappers whose operand is still a packed integral value.
    // Gate terminals are bound against 1-bit logic, so a `bit` net or a typedef'd
    // scalar arrives wrapped in a no-op (for our purposes) conversion.
    static const Expression& unwrap_conversions(const Expression& e) {
        const Expression* cur = &e;
        while (cur->kind == ExpressionKind::Conversion) {
            const Expression& op = cur->as<ConversionExpression>().operand();
            if (!op.type->isIntegral()) {
                break;
            }
            cur = &op;
        }

        return *cur;
    }

    // Resolve a select base to its packed module signal, if it is a (possibly
    // conversion-wrapped) plain signal reference. Only a width-preserving wrapper
    // keeps bit positions aligned with the underlying signal's storage; gate
    // instance arrays slice through such a converted view of the port expression.
    std::optional<ir::Signal> gate_select_base(const Expression& value) {
        const Expression& val = unwrap_conversions(value);
        if (val.kind != ExpressionKind::NamedValue ||
            val.type->getCanonicalType().getBitWidth() != value.type->getCanonicalType().getBitWidth()) {
            return std::nullopt;
        }
        const ValueSymbol& sym = val.as<NamedValueExpression>().symbol;
        if (sym.kind == SymbolKind::Parameter || !sigmap_.contains(&sym)) {
            return std::nullopt;
        }

        return signal_of(sym);
    }

    // Normalize a declared index into `value`'s packed range to an LSB-relative
    // bit position (translateIndex maps both descending and ascending ranges to
    // distance from the LSB end), so non-zero-based and ascending ranges resolve
    // correctly.
    std::optional<uint32_t> gate_select_bit(const Expression& value, const Expression& index) {
        const std::optional<int32_t> idx = try_const_int(index);
        if (!idx) {
            return std::nullopt;
        }
        const slang::ConstantRange r = value.type->getCanonicalType().getFixedRange();
        if (!r.containsPoint(*idx)) {
            return std::nullopt;
        }

        return static_cast<uint32_t>(r.translateIndex(*idx));
    }

    // Resolve a terminal expression to a static (signal, bit) location if it is a
    // plain scalar reference, a constant bit-select, or a constant 1-bit
    // part-select of a packed signal (gate instance arrays produce the latter).
    std::optional<GateTerm> gate_static_term(const Expression& e) {
        const Expression& base = unwrap_conversions(e);
        if (base.kind == ExpressionKind::NamedValue) {
            const ValueSymbol& sym = base.as<NamedValueExpression>().symbol;
            if (sym.kind == SymbolKind::Parameter || !sigmap_.contains(&sym)) {
                return std::nullopt;
            }
            if (base.type->getCanonicalType().getBitWidth() != 1) {
                return std::nullopt;
            }

            return GateTerm{ .sig = signal_of(sym), .bit = 0 };
        }
        if (base.kind == ExpressionKind::ElementSelect) {
            const ElementSelectExpression& es = base.as<ElementSelectExpression>();
            if (is_unpacked_array(es.value())) {
                return std::nullopt;
            }
            const auto sig = gate_select_base(es.value());
            const auto bit = sig ? gate_select_bit(es.value(), es.selector()) : std::nullopt;
            if (!bit) {
                return std::nullopt;
            }

            return GateTerm{ .sig = *sig, .bit = *bit };
        }
        if (base.kind == ExpressionKind::RangeSelect) {
            const RangeSelectExpression& rs = base.as<RangeSelectExpression>();
            if (rs.getSelectionKind() != RangeSelectionKind::Simple ||
                base.type->getCanonicalType().getBitWidth() != 1 || is_unpacked_array(rs.value())) {
                return std::nullopt;
            }
            const auto sig = gate_select_base(rs.value());
            const auto bit = sig ? gate_select_bit(rs.value(), rs.right()) : std::nullopt;
            if (!bit) {
                return std::nullopt;
            }

            return GateTerm{ .sig = *sig, .bit = *bit };
        }

        return std::nullopt;
    }

    // Lower one gate input terminal to a GateInput: a compile-time constant plane
    // code, a static 1-bit location, or (the general case, LRM 4.9.6) a synthesized
    // temp net continuously assigned from the expression.
    GateInput lower_gate_input(const Expression& e, std::string_view inst_name, uint32_t input_index) {
        // Constant fold first: literals, parameters, and constant expressions
        // (tie cells) melt into the gate at compile time. The terminal is bound
        // as 1-bit logic, so bit 0 of the folded value is the input; x and z both
        // fold to the X plane code (Z reads as X, LRM Table 28-3).
        {
            slang::ast::ASTContext     astCtx(*scope_, slang::ast::LookupLocation::max);
            slang::ast::EvalContext    evalCtx(astCtx);
            const slang::ConstantValue cv = e.eval(evalCtx);
            if (cv.isInteger()) {
                const slang::logic_t bit  = cv.integer()[0];
                const uint8_t        code = bit.isUnknown() ? 0b10 : (bit.value != 0 ? 0b11 : 0b00);

                return GateInput{ .const_code = code, .is_const = true };
            }
        }

        if (const auto term = gate_static_term(e)) {
            return GateInput{ .sig = term->sig, .bit = term->bit };
        }

        // Implicit continuous assign to an implicit net: temp = expr, sensitive
        // to the expression's reads, evaluated at time zero like any continuous
        // assign (mirrors lower_continuous_assign).
        ir::SignalInfo info;
        info.name            = prefix_ + "$gate" + std::to_string(temp_id_++) + "." + std::string(inst_name) + ".in" +
                               std::to_string(input_index);
        info.type            = module_.pool.logic_type;
        const ir::Signal tmp = module_.add_signal(std::move(info));

        ir::Builder         b(module_.pool);
        const ir::SourceLoc l = loc(e);
        b.binary(ir::Inst::Tag::Store, b.signal(tmp, l), b.resize(lower_expr(e, b), module_.pool.logic_type, l), l);

        std::vector<ir::WaitEvent> wait_events;
        SensitivityCollector       c(sigmap_, SensitivityMode::ImplicitEvent);
        e.visit(c);
        for (const ir::Signal s : c.reads) {
            wait_events.push_back(ir::WaitEvent{ .signal = s, .edge = ir::Edge::Any });
        }
        module_.add_process(ir::Process{ .activation  = ir::Activation::Always,
                                         .wait_events = std::move(wait_events),
                                         .self_start  = true,
                                         .span        = ir::SourceSpan{ l, l },
                                         .ir          = b.finish(),
                                         .scope       = cur_scope_id() });

        return GateInput{ .sig = tmp, .bit = 0 };
    }

    // Lower one gate output terminal. slang wraps each output connection in an
    // AssignmentExpression whose left() is the driven lvalue; only a static 1-bit
    // location on a 4-state signal is accepted (a gate can drive X, which a
    // 2-state slot cannot hold).
    GateTerm lower_gate_output(const Expression& conn) {
        if (conn.kind != ExpressionKind::Assignment) {
            fail("malformed gate output terminal");
        }
        const Expression& lhs = conn.as<AssignmentExpression>().left();
        if (!lhs.type->isFourState()) {
            // TODO: gate outputs on 2-state nets need an X-coercion policy.
            fail("gate output on a 2-state net is not supported");
        }
        const auto term = gate_static_term(lhs);
        if (!term) {
            // TODO: concatenation / part-select / unpacked-element gate output
            // lvalues (rare in netlists).
            fail("unsupported gate output terminal");
        }

        return *term;
    }

    // A pullup (drives constant 1) / pulldown (drives constant 0) source (LRM
    // 28.5): a lone permanent driver at pull strength (or an explicit strength),
    // lowered as a strength driver slot on its output net so it folds against any
    // real driver — a stronger driver wins, else the net holds the pull value.
    void lower_pull_source(const PrimitiveInstanceSymbol& gi, bool up) {
        const auto conns = gi.getPortConnections();
        if (conns.empty() || conns[0] == nullptr) {
            fail("malformed pullup/pulldown terminal");
        }
        // slang wraps the output terminal in an AssignmentExpression (lhs = source);
        // the driven net is its left().
        const Expression& out =
          conns[0]->kind == ExpressionKind::Assignment ? conns[0]->as<AssignmentExpression>().left() : *conns[0];
        // A pull source has no single canonical net for a bit/part-select target.
        if (out.kind != ExpressionKind::NamedValue && out.kind != ExpressionKind::HierarchicalValue) {
            // TODO: pullup/pulldown on a bit/part-select or concat target.
            fail("pullup/pulldown on a non-whole-net target is not supported");
        }
        const ValueSymbol& sym = canonical_value_symbol(out.as<ValueExpressionBase>().symbol);
        if (sym.kind != SymbolKind::Net) {
            fail("pullup/pulldown target must be a net");
        }
        if (cur_pass_ == Pass::Classify) {
            record_net_driver_whole(sym);
            force_net_resolved(signal_of(sym));
            return;
        }
        if (cur_pass_ != Pass::Emit) {
            return;
        }
        const ir::Signal    net = signal_of(sym);
        const ir::SourceLoc l   = to_source_loc(gi.location);
        const uint32_t      w   = module_.pool.layout(module_.signal(net).type).width;
        // Default pull strength (LRM 28.11) is Pull; an explicit strength overrides
        // the driven side. pullup drives only 1 (highz0), pulldown only 0 (highz1).
        const auto [ds0, ds1] = gi.getDriveStrength();
        const uint8_t driven =
          up ? (ds1 ? strength_level(ds1) : uint8_t{ 2 }) : (ds0 ? strength_level(ds0) : uint8_t{ 2 });
        const uint16_t   strength = up ? static_cast<uint16_t>(driven)       // (highz0, drivenN)
                                       : static_cast<uint16_t>(driven << 8); // (drivenN, highz1)
        ir::Builder      b(module_.pool);
        const ir::Signal slot = alloc_driver_slot(net, l, strength);
        b.binary(ir::Inst::Tag::Store, b.signal(slot, l), b.constant(def_constant_ref(w, up), l), l);
        // A permanent source: self-starting, never re-evaluated (empty sensitivity).
        add_continuous_process({}, l, b);
    }

    void lower_gate(const PrimitiveInstanceSymbol& gi) {
        const PrimitiveSymbol& prim = gi.primitiveType;
        if (prim.name == "pullup" || prim.name == "pulldown") {
            lower_pull_source(gi, prim.name == "pullup");
            return;
        }
        const auto op  = gate_op_of(prim.name);
        const auto tri = tristate_gate_of(prim.name);
        const bool supported_kind =
          prim.primitiveKind == PrimitiveSymbol::NInput || prim.primitiveKind == PrimitiveSymbol::NOutput;
        if (!tri && (!op || !supported_kind)) {
            // TODO: MOS / bidirectional switches and user-defined primitives.
            fail("gate primitive '" + std::string(prim.name) + "' is not supported");
        }
        const TimingControl* gate_delay = gi.getDelay();
        if (gate_delay != nullptr && gate_delay->kind != TimingControlKind::Delay) {
            // TODO: gate rise/fall/turn-off delay triples #(a,b,c) (LRM 28.16) —
            // needs the per-transition delay selection Clotho has no representation
            // for. A single #d delay is lowered below.
            fail("gate rise/fall/turn-off delays (#(a,b,c)) are not supported");
        }
        const uint16_t gate_strength = pack_strength(gi.getDriveStrength());

        const auto conns = gi.getPortConnections();
        if (conns.size() < 2) {
            // slang has already diagnosed a malformed terminal list.
            fail("malformed gate terminal list");
        }

        // NInput: terminal 0 is the output, the rest are inputs. NOutput (buf /
        // not): the last terminal is the input, the rest are outputs — one
        // independent process per output terminal. Fixed tri-state (bufif/notif):
        // terminal 0 is the output, terminals 1..2 are the data and control inputs.
        const bool n_output    = prim.primitiveKind == PrimitiveSymbol::NOutput;
        const auto input_span  = n_output ? conns.subspan(conns.size() - 1) : conns.subspan(1);
        const auto output_span = n_output ? conns.subspan(0, conns.size() - 1) : conns.subspan(0, 1);

        if (cur_pass_ == Pass::Classify) {
            // Record each output terminal as a continuous driver so a gate that
            // shares a net with another driver is detected (and rejected in Emit
            // until gate outputs join resolution).
            for (const Expression* out : output_span) {
                if (out->kind == ExpressionKind::Assignment) {
                    record_net_driver(out->as<AssignmentExpression>().left());
                }
            }
            return;
        }
        std::vector<GateInput> inputs;
        inputs.reserve(input_span.size());
        for (size_t i = 0; i < input_span.size(); ++i) {
            inputs.push_back(lower_gate_input(*input_span[i], gi.name, static_cast<uint32_t>(i)));
        }

        const ir::SourceLoc loc = to_source_loc(gi.location);
        for (const Expression* out : output_span) {
            // A gate output is always an AssignmentExpression (lower_gate_output
            // enforces this); its left() is the driven lvalue. When that lvalue is
            // a multiply-driven net, stage into a per-driver slot so the net's
            // resolver folds it against the other drivers, else store directly.
            const Expression& left = out->as<AssignmentExpression>().left();

            // Fold the gate value into this output's own builder / process (a
            // tri-state gate drives Z, so it never forces z to x like the
            // combinational fold does).
            ir::Builder                b(module_.pool);
            std::vector<ir::WaitEvent> wait_events;
            const ir::Index            val = tri ? gate_tristate_value(*tri, inputs[0], inputs[1], wait_events, b, loc)
                                                 : gate_folded_value(*op, inputs, wait_events, b, loc);

            if (const std::optional<ir::Signal> net = resolved_net_of(left)) {
                if (gate_delay != nullptr) {
                    // TODO: gate delay on a multiply-driven (resolved) net — the
                    // resolver folds every driver's slot with no per-driver timing
                    // (mirrors the resolved continuous-assign delay gap, LRM 28.16).
                    fail("gate delay on a multiply-driven (resolved) net is not supported");
                }
                emit_gate_resolved_driver(left, *net, val, std::move(wait_events), b, loc, gate_strength);
            } else {
                const GateTerm output = lower_gate_output(*out);
                if (gate_delay != nullptr && module_.pool.layout(module_.signal(output.sig).type).width != 1) {
                    // The inertial-delay store targets a whole signal; a gate driving
                    // one bit of a wider vector (`and #d (v[i], ...)`) has no whole-
                    // signal lvalue. TODO: bit-addressed gate output with a delay.
                    fail("gate delay is only supported for a whole scalar output");
                }
                emit_gate_as_process(output,
                                     val,
                                     std::move(wait_events),
                                     b,
                                     loc,
                                     gate_delay != nullptr ? &gate_delay->as<DelayControl>().expr : nullptr);
            }
        }
    }

    // lvalue for bit `bit` of `sig`: direct for a 1-bit signal, BitSelect for a
    // bit of a wider packed signal. Shared by gate input loads and output stores.
    ir::Index gate_bit_lvalue(ir::Signal sig, uint32_t bit, ir::Builder& b, ir::SourceLoc l) {
        ir::Index s = b.signal(sig, l);
        if (module_.pool.layout(module_.signal(sig).type).width == 1) {
            return s;
        }
        const ir::Ref u32 = make_int_type(32, false, false);
        return b.binary(ir::Inst::Tag::BitSelect, s, b.constant(module_.pool.put_int(u32, bit), l), l);
    }

    // Materialize one gate input terminal as its 1-bit logic value: a load of the
    // input signal bit, or a folded constant. Pool VPI encoding: val=may,
    // xz=may&~must (bytes: val-plane then xz-plane); an X const code is (val=1,
    // xz=1) and Z already folded to X at input lowering (LRM Table 28-3).
    ir::Index gate_input_value(const GateInput& in, ir::Builder& b, ir::SourceLoc l) {
        const ir::Ref logic1 = module_.pool.logic_type;
        if (!in.is_const) {
            return b.unary(ir::Inst::Tag::Load, gate_bit_lvalue(in.sig, in.bit, b, l), l);
        }
        switch (in.const_code & 3) {
            case 0b00:
                return b.constant(module_.pool.put_int(logic1, 0), l);
            case 0b11:
                return b.constant(module_.pool.put_int(logic1, 1), l);
            default: {
                const uint8_t xbytes[2] = { 0x01, 0x01 };
                return b.constant(module_.pool.put_value(logic1, { xbytes, 2 }), l);
            }
        }
    }

    // Collect the any-change sensitivity over a gate's unique non-const input
    // signals into `wait_events`.
    void collect_gate_sensitivity(std::span<const GateInput> inputs, std::vector<ir::WaitEvent>& wait_events) {
        ankerl::unordered_dense::set<uint32_t> seen;
        for (const GateInput& in : inputs) {
            if (!in.is_const && seen.insert(static_cast<uint32_t>(in.sig)).second) {
                wait_events.push_back(ir::WaitEvent{ .signal = in.sig, .edge = ir::Edge::Any });
            }
        }
    }

    // Fold the gate inputs with its binary operation into a 1-bit logic value and
    // collect the any-change sensitivity over the non-const input signals (into
    // `wait_events`). Shared by the direct-store path (emit_gate_as_process) and
    // the resolved-net driver path (emit_gate_resolved_driver).
    ir::Index gate_folded_value(GateOp                      op,
                                std::span<const GateInput>  inputs,
                                std::vector<ir::WaitEvent>& wait_events,
                                ir::Builder&                b,
                                ir::SourceLoc               l) {
        const ir::Ref logic1 = module_.pool.logic_type;

        std::optional<ir::Index> acc;
        const ir::Inst::Tag      fold = gate_fold_tag(op);
        for (const GateInput& in : inputs) {
            const ir::Index val = gate_input_value(in, b, l);
            acc                 = acc ? b.binary(fold, *acc, val, l) : val;
        }
        if (!acc) {
            // 0-input degenerate gate: output X.
            const uint8_t xbytes[2] = { 0x01, 0x01 };
            acc                     = b.constant(module_.pool.put_value(logic1, { xbytes, 2 }), l);
        }
        if (gate_inverted(op)) {
            acc = b.unary(ir::Inst::Tag::Bnot, *acc, l);
        } else if (inputs.size() == 1) {
            // A gate primitive never outputs z: a z input is treated as x (LRM
            // Table 28-3). Multi-input folds (Band/Bor/Bxor) and the inverting
            // Bnot already clear the z plane, but a single-input non-inverting
            // buf/and passes the loaded value through unchanged — so its z plane
            // survives and the resolver would mistake the driver for undriven.
            // AND with 1 forces z to x (a no-op the z-elision pass removes when
            // the input provably carries no z).
            acc = b.binary(ir::Inst::Tag::Band, *acc, b.constant(module_.pool.put_int(logic1, 1), l), l);
        }

        collect_gate_sensitivity(inputs, wait_events);
        return b.resize(*acc, logic1, l);
    }

    // Lower a three-state gate (bufif/notif, LRM 28.6, Table 28-5) to its 1-bit
    // output value. When the control is at the active level the data passes (buf)
    // or inverts (notif) to the output (a z data bit maps to X — Band-with-1 /
    // Bnot both clear z); at the inactive level the output is high-Z; an x/z
    // control yields X. The LRM's weak L/H results for an x/z control (0-or-z,
    // 1-or-z) collapse to X here: Clotho has no strength model, matching iverilog
    // on a plain wire (see LRM_NOTES.md 30).
    ir::Index gate_tristate_value(TriGate                     tg,
                                  const GateInput&            data,
                                  const GateInput&            ctrl,
                                  std::vector<ir::WaitEvent>& wait_events,
                                  ir::Builder&                b,
                                  ir::SourceLoc               l) {
        const ir::Ref   logic1    = module_.pool.logic_type;
        const ir::Index one       = b.constant(module_.pool.put_int(logic1, 1), l);
        const ir::Index zero      = b.constant(module_.pool.put_int(logic1, 0), l);
        const uint8_t   xbytes[2] = { 0x01, 0x01 };
        const ir::Index x_const   = b.constant(module_.pool.put_value(logic1, { xbytes, 2 }), l);
        const ir::Index z_const   = b.constant(z_constant_ref(1), l);

        const ir::Index data_v = gate_input_value(data, b, l);
        const ir::Index ctrl_v = gate_input_value(ctrl, b, l);
        const ir::Index passed =
          tg.invert ? b.unary(ir::Inst::Tag::Bnot, data_v, l) : b.binary(ir::Inst::Tag::Band, data_v, one, l);
        // Definite (===) tests: control exactly at the active / inactive level.
        const ir::Index active_lvl   = tg.active_high ? one : zero;
        const ir::Index inactive_lvl = tg.active_high ? zero : one;
        const ir::Index is_active    = b.binary(ir::Inst::Tag::CaseEq, ctrl_v, active_lvl, l);
        const ir::Index is_inactive  = b.binary(ir::Inst::Tag::CaseEq, ctrl_v, inactive_lvl, l);
        // active -> passed data; else inactive -> Z; else (control x/z) -> X.
        const ir::Index inner  = b.select(is_inactive, z_const, x_const, l);
        const ir::Index result = b.select(is_active, passed, inner, l);

        collect_gate_sensitivity(std::array<GateInput, 2>{ data, ctrl }, wait_events);
        return b.resize(result, logic1, l);
    }

    // Lower one gate output as a continuous-assign process: store the pre-folded
    // 1-bit value `val` to the output bit, subscribing to `wait_events`. A non-null
    // `delay_expr` (`and #d (...)`, LRM 28.16) makes the store inertial — the same
    // epoch-cancelled deferred record a delayed continuous assign uses (caller has
    // already guarded a whole-scalar output).
    void emit_gate_as_process(GateTerm                   output,
                              ir::Index                  val,
                              std::vector<ir::WaitEvent> wait_events,
                              ir::Builder&               b,
                              ir::SourceLoc              l,
                              const Expression*          delay_expr = nullptr) {
        const ir::Index lv = gate_bit_lvalue(output.sig, output.bit, b, l);
        if (delay_expr != nullptr) {
            b.store_inertial_delay(lv, val, scaled_delay(*delay_expr, b), l);
        } else {
            b.binary(ir::Inst::Tag::Store, lv, val, l);
        }
        add_continuous_process(std::move(wait_events), l, b);
    }

    // Lower one gate output that drives a multiply-driven (resolved) net: stage the
    // pre-folded 1-bit value `val` into this driver's own slot (whole net, or a
    // constant sub-range with a Z background) so the net's resolver folds it
    // against the other drivers — exactly like a resolved continuous assign
    // (emit_resolved_driver). `left` is the output lvalue.
    void emit_gate_resolved_driver(const Expression&          left,
                                   ir::Signal                 net,
                                   ir::Index                  val,
                                   std::vector<ir::WaitEvent> wait_events,
                                   ir::Builder&               b,
                                   ir::SourceLoc              l,
                                   uint16_t                   strength = 0x0303) {
        if (!left.type->isFourState()) {
            // Mirrors lower_gate_output: a gate can drive X, which a 2-state slot
            // cannot hold. TODO: gate outputs on 2-state nets need an X-coercion
            // policy (and build_driver_slot_value already rejects 2-state partials).
            fail("gate output on a 2-state net is not supported");
        }
        const ir::Index  slot_val = build_driver_slot_value(net, left, val, b, l);
        const ir::Signal slot     = alloc_driver_slot(net, l, strength);
        b.binary(ir::Inst::Tag::Store, b.signal(slot, l), slot_val, l);
        add_continuous_process(std::move(wait_events), l, b);
    }

    // Wire one child instance's ports to the parent. Each connection becomes a
    // copy process across the boundary, carrying inferred sensitivity so the value
    // propagates on change (it must not inherit the empty-wait-list gap of plain
    // continuous assigns). Both sides' signals are already registered: the child's
    // by the just-completed recursion, the parent's by this body's collect_signals.
    //
    // slang models a connection asymmetrically: an output yields a full
    // AssignmentExpression (sink = source, with width conversions baked in), while
    // an input yields the bare source rvalue to drive the child net with.
    void wire_ports(const InstanceSymbol& child) {
        for (const PortConnection* pc : child.getPortConnections()) {
            if (pc->port.kind == SymbolKind::InterfacePort) {
                // An interface port carries no value to copy: the interface
                // instance owns the storage and every reference to it (plain,
                // modport, or hierarchical) resolves to that shared ir::Signal
                // via canonical_value_symbol (LRM 25, docs/design/interfaces.md).
                // Nothing to wire here.
                continue;
            }
            if (pc->port.kind != SymbolKind::Port) {
                // TODO: any other non-value port kind.
                fail("unsupported port connection kind");
            }
            const PortSymbol& p = pc->port.as<PortSymbol>();
            if (p.direction == slang::ast::ArgumentDirection::InOut ||
                p.direction == slang::ast::ArgumentDirection::Ref) {
                // inout / ref ports share storage via build_inout_aliases (the child
                // internal net/var aliases the parent signal), so there is no
                // one-way copy to wire here — both sides already reference one
                // signal and any drivers fold through net resolution.
                continue;
            }
            if (p.internalSymbol == nullptr) {
                // TODO: a port with no internal net (e.g. an unnamed expression
                // port) — has no signal storage to copy to/from.
                fail("port without an internal net is not supported");
            }
            const Expression* expr = pc->getExpression();
            if (expr == nullptr) {
                // Unconnected port (LRM 23.3.2.7). An unconnected output discards
                // the child's driven value: nothing in the parent reads it, so emit
                // no copy process. An unconnected input leaves the child's internal
                // net with no driver, so it holds the undriven default from
                // init_state (z for a 4-state net per LRM 6.6, x for a variable,
                // 0 for 2-state). A port carrying an explicit default value
                // arrives here with a non-null expression, so a null expression
                // means there is genuinely nothing to drive.
                continue;
            }

            if (cur_pass_ == Pass::Classify) {
                // The connection is a continuous driver: an output drives the
                // parent-side lvalue, an input drives the whole child net.
                if (expr->kind == ExpressionKind::Assignment) {
                    record_net_driver(expr->as<AssignmentExpression>().left());
                } else {
                    record_net_driver_whole(p.internalSymbol->as<ValueSymbol>());
                }
                continue;
            }

            const ir::Signal           child_sig = signal_of(p.internalSymbol->as<ValueSymbol>());
            const ir::SourceLoc        l         = to_source_loc(p.location);
            ir::Builder                b(module_.pool);
            std::vector<ir::WaitEvent> sens;
            if (expr->kind == ExpressionKind::Assignment) {
                // Output: parent_target = child_net. slang gives an assignment whose
                // LHS is the parent target and whose RHS is an EmptyArgument
                // placeholder for the port value, so read the child net directly and
                // resize it to the target width. Wakes on the child net.
                const AssignmentExpression& a = expr->as<AssignmentExpression>();
                if (const std::optional<ir::Signal> net = resolved_net_of(a.left())) {
                    // The parent net has multiple drivers: stage this child's
                    // output (whole net, or a constant sub-range with a Z
                    // background) into its own slot; the resolver folds them.
                    if (is_aggregate(*a.left().type)) {
                        // TODO: aggregate driver of a multiply-driven net.
                        fail("aggregate driver of a multiply-driven net is not supported");
                    }
                    const ir::Ref   ty = lower_type(*a.left().type);
                    const ir::Index child_val =
                      coerce(b.unary(ir::Inst::Tag::Load, b.signal(child_sig, l), l), *a.right().type, ty, b, l);
                    const ir::Index  val  = build_driver_slot_value(*net, a.left(), child_val, b, l);
                    const ir::Signal slot = alloc_driver_slot(*net, l);
                    b.binary(ir::Inst::Tag::Store, b.signal(slot, l), val, l);
                    sens.push_back(ir::WaitEvent{ .signal = child_sig, .edge = ir::Edge::Any });
                    add_continuous_process(std::move(sens), l, b);
                    continue;
                }
                if (is_aggregate(*a.left().type) || is_unpacked_array_type(*a.left().type)) {
                    // A whole unpacked-struct / unpacked-array / aggregate port: the
                    // copy is a per-leaf (or memcpy) whole-object copy, not a scalar
                    // store. Port types are equivalent (LRM 23.3.3), so both sides
                    // share the recursive storage layout (a plain unpacked array is
                    // trivially copyable, so emit_port_agg_copy memcpy's it).
                    emit_port_agg_copy(
                      lower_lvalue(a.left(), b), b.signal(child_sig, l), lower_type(*a.left().type), b, l);
                } else if (a.left().kind == ExpressionKind::Concatenation) {
                    // Output connected to a concatenation target `.o({a,b})`:
                    // sample the child net once and scatter it MSB-first into the
                    // operands, the same destructure as `{a,b} = x` (store_concat).
                    reject_concat_resolved_driver(a.left());
                    const ir::Ref   ty = lower_type(*a.left().type);
                    const ir::Index val =
                      coerce(b.unary(ir::Inst::Tag::Load, b.signal(child_sig, l), l), *a.right().type, ty, b, l);
                    store_concat(a.left().as<ConcatenationExpression>(), val, ir::Inst::Tag::Store, b, l);
                } else {
                    const ir::Ref   ty  = lower_type(*a.left().type);
                    const ir::Index val = b.unary(ir::Inst::Tag::Load, b.signal(child_sig, l), l);
                    b.binary(
                      ir::Inst::Tag::Store, lower_lvalue(a.left(), b), coerce(val, *a.right().type, ty, b, l), l);
                }
                sens.push_back(ir::WaitEvent{ .signal = child_sig, .edge = ir::Edge::Any });
            } else {
                // Input: drive the child net from the source rvalue, resized to the
                // port width; wakes on the source's reads. The copy is a continuous
                // driver of the whole child-side net.
                if (resolved_nets_.contains(static_cast<uint32_t>(child_sig))) {
                    // The child net is driven both by this input copy (parent
                    // scope) and internally (child scope). Cross-scope resolution
                    // is not yet supported: the driver slots would span two scopes.
                    // TODO: cross-scope multi-driver resolution (input port + an
                    // internal driver of the same net).
                    fail("a net driven by both an input port and an internal driver is not supported");
                }
                const slang::ast::Type& itype = p.internalSymbol->as<ValueSymbol>().getType();
                const ir::Ref           ty    = lower_type(itype);
                if (is_aggregate(itype) || is_unpacked_array_type(itype)) {
                    // A whole unpacked-struct / unpacked-array / aggregate input
                    // port: whole-object copy of the source into the child net (a
                    // plain unpacked array memcpy's via emit_port_agg_copy).
                    const Expression& src = unwrap_conversion(*expr);
                    if (!is_struct_lvalue_shape(src)) {
                        // TODO: an aggregate port driven by a `'{...}` pattern / call
                        // (needs a materialized temp, like an aggregate call actual).
                        fail("aggregate/array port connection must be a variable");
                    }
                    emit_port_agg_copy(b.signal(child_sig, l), lower_lvalue(src, b), ty, b, l);
                } else {
                    b.binary(ir::Inst::Tag::Store,
                             b.signal(child_sig, l),
                             coerce(lower_expr(*expr, b), *expr->type, ty, b, l),
                             l);
                }
                collect_expr_reads(*expr, sens);
            }
            // A port connection is a continuous copy: evaluate at time zero so the
            // child sees the parent's declaration-initialized value even when the
            // parent signal never changes afterward (LRM 23.3.3).
            add_continuous_process(std::move(sens), l, b);
        }
    }

    // Append the sensitivity of an rvalue expression (each signal it reads, as an
    // any-change wait) to `out`. Mirrors collect_inferred_sensitivity for an
    // expression with no writes.
    void collect_expr_reads(const Expression& expr, std::vector<ir::WaitEvent>& out) {
        // A port connection is a continuous copy (LRM 23.3.3), so it follows the
        // continuous-assign sensitivity rule: function-internal reads do not
        // contribute (ImplicitEvent), only the expression's own operands and any
        // call arguments.
        SensitivityCollector c(sigmap_, SensitivityMode::ImplicitEvent);
        expr.visit(c);
        for (const ir::Signal s : c.reads) {
            if (c.written.contains(static_cast<uint32_t>(s))) {
                continue;
            }
            if (is_string_ref(module_.signal(s).type)) {
                // TODO: string signals in inferred sensitivity — string stores
                // skip wait-queue servicing, so the process would never
                // re-trigger.
                fail("string in inferred sensitivity is not supported");
            }
            out.push_back(ir::WaitEvent{ .signal = s, .edge = ir::Edge::Any });
        }
    }

    // The statement inside any sequential-block / single-statement-list wrappers.
    // A labelled statement (`ap: assert property ...`) is a StatementBlockSymbol,
    // so its statement arrives one or two layers down rather than bare.
    static const Statement& unwrap_blocks(const Statement& stmt) {
        const Statement* inner = &stmt;
        for (;;) {
            if (inner->kind == StatementKind::Block &&
                inner->as<BlockStatement>().blockKind == StatementBlockKind::Sequential) {
                inner = &inner->as<BlockStatement>().body;
            } else if (inner->kind == StatementKind::List && inner->as<StatementList>().list.size() == 1) {
                inner = inner->as<StatementList>().list[0];
            } else {
                return *inner;
            }
        }
    }

    void lower_procedural_block(const ProceduralBlockSymbol& sym) {
        // A concurrent assertion in this body may need the procedure's own event
        // control as its inferred clock (LRM 16.14.6), so publish it for
        // lower_concurrent_assertion. Cleared first, and set below only where the
        // control is actually peeled: a module-item assertion (the early return
        // just below) and an `initial` have no enclosing event control to inherit.
        // Procedural blocks do not nest, so this needs no save/restore -- the next
        // block clears it on entry.
        proc_timing_ = nullptr;

        // A module-item concurrent assertion is not a process of its own. slang
        // wraps it in ProceduralBlockSymbol(Always, isFromAssertion) purely to
        // give it somewhere to live (BlockSymbols.cpp), and lowering the statement
        // emits the monitor's clocked process instead. This wrapper must not also
        // become one: an `always` with no sensitivity is a forever loop, and one
        // whose body emitted nothing spins at time zero. A module-item IMMEDIATE
        // assertion gets the same wrapper and genuinely needs the process, so this
        // keys on the statement rather than on isFromAssertion alone.
        const Statement& item = unwrap_blocks(sym.getBody());
        if (sym.isFromAssertion && item.kind == StatementKind::ConcurrentAssertion) {
            ir::Builder b(module_.pool);
            lower_concurrent_assertion(item.as<slang::ast::ConcurrentAssertionStatement>(), b);
            return;
        }

        ir::Activation             activation = ir::Activation::Always;
        std::vector<ir::WaitEvent> wait_events;
        const Expression*          iff_guard = nullptr;

        if (sym.procedureKind == ProceduralBlockKind::Initial) {
            // LRM 24.3: a program's `initial` procedures execute in the Reactive
            // region, so every print they make lands after the Active-region work
            // of the same time slot. Same one-shot process either way -- only the
            // ring the backend seeds it onto differs.
            activation = in_program_ ? ir::Activation::Reactive : ir::Activation::Initial;
        } else if (sym.procedureKind == ProceduralBlockKind::Final) {
            // A `final` block runs once at simulation end (LRM 9.2.3). The backend
            // runs it, sensitivity-less, on both exit paths after every other
            // process settles. Lowered like an `initial` body; the zero-time
            // requirement (no timing controls) is checked after lowering below.
            activation = ir::Activation::Final;
        }

        // TODO: no non-sequential-behavior warning for `always_ff`. LRM 9.2.2.4
        // says tools should warn when the body does not represent sequential
        // logic, but slang's analysis library has no such diagnostic (unlike
        // inferred-latch / inferred-comb for the other two kinds), so nothing
        // surfaces it today. slang does enforce the hard 9.2.2.4 rules (exactly
        // one event control, no blocking timing controls).

        const Statement* body = &sym.getBody();

        // `always_comb` / `always_latch` infer sensitivity from the body's reads
        // minus its writes (9.2.2.2.1, legal because of the single-writer rule).
        // `always @*` carries an ImplicitEvent timing wrapping the body, inferred
        // under the subtly different 9.4.2.2 rules (see SensitivityMode).
        const bool comb =
          sym.procedureKind == ProceduralBlockKind::AlwaysComb || sym.procedureKind == ProceduralBlockKind::AlwaysLatch;
        bool infer = comb;

        // A top-level event control on an `always` is the process's sensitivity
        // list: collect its wait events here and lower the statement underneath.
        // On an `initial` the same syntax is a one-shot blocking wait (LRM 9.4):
        // hoisting it as sensitivity would run the statement unblocked at time
        // zero, so it is left in the body and lowers to a Wait through
        // lower_stmt's Timed case, exactly like a begin/end-wrapped body.
        if (activation == ir::Activation::Always && body->kind == StatementKind::Timed) {
            const TimedStatement& timed = body->as<TimedStatement>();
            if (timed.timing.kind == TimingControlKind::ImplicitEvent) {
                infer = true;
                body  = &timed.stmt;
            } else if (is_event_control(timed.timing)) {
                iff_guard    = collect_wait_events(timed.timing, wait_events);
                body         = &timed.stmt;
                proc_timing_ = &timed.timing;
            }
        }

        // An `always` is semantically a forever loop around its body (LRM 9.2.2).
        // Clotho models that loop implicitly when the body re-triggers on a
        // sensitivity list (event control above) or the block is combinational
        // (always_comb / always_latch / @*, inferred below). Any other `always` —
        // driven by a `#delay` or an internal `@`, or with no timing at all — has
        // no sensitivity to re-trigger it, so the forever loop must live in its
        // own body. A body with no internal timing control is a legal but
        // pathological zero-delay infinite loop (it hangs at time zero, as in any
        // simulator); we lower it faithfully rather than reject it.
        const bool looping = activation == ir::Activation::Always && !infer && wait_events.empty();

        ir::Builder b(module_.pool);
        if (looping) {
            lower_forever(*body, b);
        } else if (iff_guard != nullptr) {
            // `always @(ev iff C) BODY` — wake on `ev`, run the body only when the
            // guard holds at event time (LRM 9.4.2.3). Gating the already-lowered
            // body with `if (C)` is observably identical: the body is
            // side-effect-free when skipped and the block re-subscribes each pass.
            emit_guarded_body(*body, *iff_guard, b, to_source_loc(sym.location));
        } else {
            lower_stmt(*body, b);
        }
        // Inferred sensitivity is read from the body after lowering, so any
        // block-local declarations it touched are already registered in sigmap_.
        if (infer) {
            collect_inferred_sensitivity(
              *body, comb ? SensitivityMode::Comb : SensitivityMode::ImplicitEvent, wait_events);
        }
        // always_comb / always_latch evaluate once at time zero (LRM 9.2.2.2), so
        // they settle from declaration-initialized values. An `always @*` or an
        // explicit `@(...)` list is a plain sensitivity list that runs only when a
        // listed signal changes, matching Verilog, so it is left non-self-starting.
        const bool self_start =
          sym.procedureKind == ProceduralBlockKind::AlwaysComb || sym.procedureKind == ProceduralBlockKind::AlwaysLatch;
        ir::Ir body_ir = b.finish();
        // A `final` block is zero-time (LRM 9.2.3): it must not suspend. slang
        // rejects a time-consuming statement in a `final` at elaboration, so this
        // guard is defense in depth (CLAUDE.md: never silently accept an
        // unimplemented case) — reached only if that check ever regresses.
        if (activation == ir::Activation::Final) {
            for (size_t i = 0; i < body_ir.inst_count(); ++i) {
                const ir::Inst::Tag t = body_ir.tag(static_cast<ir::Index>(i));
                if (t == ir::Inst::Tag::Delay || t == ir::Inst::Tag::Wait) {
                    fail("timing control in a final block is not legal (LRM 9.2.3)");
                }
            }
        }
        module_.add_process(ir::Process{ .activation  = activation,
                                         .wait_events = std::move(wait_events),
                                         .self_start  = self_start,
                                         .span        = span_of(sym),
                                         .ir          = std::move(body_ir),
                                         .scope       = cur_scope_id() });
    }

    // True if `tc` is an @-style event control (the kinds usable as a process's
    // sensitivity), as opposed to a delay (#) or other timing. Only these are
    // consumed as sensitivity; everything else reaches lower_stmt's Timed case.
    static bool is_event_control(const TimingControl& tc) {
        switch (tc.kind) {
            case TimingControlKind::SignalEvent:
            case TimingControlKind::EventList:
            case TimingControlKind::ImplicitEvent:
                return true;
            default:
                return false;
        }
    }

    // Collect the signal events of a timing control into `out`, descending into
    // event lists (@(posedge clk or a or negedge rst)). Each SignalEventControl
    // contributes one wait event; an implicit (@*) or other control adds nothing.
    // Returns the `iff` guard expression (LRM 9.4.2.3) when the control carries
    // one, else null; the caller gates the wake on it. A guard is representable
    // only on a single-event control: on a multi-event list the woken process
    // cannot tell which event fired, so it cannot select the matching per-event
    // guard (the shared-wake engine carries no waking-source id).
    const Expression* collect_wait_events(const TimingControl& tc, std::vector<ir::WaitEvent>& out) {
        const Expression* iff      = nullptr;
        uint32_t          n_events = 0;
        collect_wait_events_impl(tc, out, iff, n_events);
        if (iff != nullptr && n_events > 1) {
            // TODO: per-event `iff` in a multi-event list needs waking-source
            // identification to pick the matching guard (or a synthesized
            // edge-and-guard net per event). Rare in practice.
            fail("iff qualifier on a multi-event control is not supported");
        }
        return iff;
    }

    // Recursive worker for collect_wait_events. Accumulates the single `iff`
    // guard seen (last wins; the multi-event validity check is on n_events) and
    // counts source SignalEvents so the caller can reject an unrepresentable
    // guarded list.
    void collect_wait_events_impl(const TimingControl&        tc,
                                  std::vector<ir::WaitEvent>& out,
                                  const Expression*&          iff,
                                  uint32_t&                   n_events) {
        switch (tc.kind) {
            case TimingControlKind::SignalEvent: {
                const SignalEventControl& ev = tc.as<SignalEventControl>();
                ++n_events;
                if (ev.iffCondition != nullptr) {
                    iff = ev.iffCondition;
                }
                const ir::Signal sig = event_signal(ev.expr);
                if (ev.edge == slang::ast::EdgeKind::BothEdges) {
                    // `edge` means posedge-or-negedge (LRM 9.4.2), not any change:
                    // an x<->z transition is neither and must not wake. Subscribe
                    // both edge buckets; the scheduled flag dedups a double wake.
                    out.push_back(ir::WaitEvent{ .signal = sig, .edge = ir::Edge::Positive });
                    out.push_back(ir::WaitEvent{ .signal = sig, .edge = ir::Edge::Negative });
                } else {
                    out.push_back(ir::WaitEvent{ .signal = sig, .edge = to_edge(ev.edge) });
                }
                break;
            }
            case TimingControlKind::EventList:
                for (const TimingControl* e : tc.as<EventListControl>().events) {
                    collect_wait_events_impl(*e, out, iff, n_events);
                }
                break;
            default:
                // ImplicitEvent (@*) and the like: no explicit signals to collect.
                break;
        }
    }

    // Build the inferred sensitivity of a combinational process body and append
    // it to `out`, each signal as a level-sensitive (any-change) wait. Under
    // Comb rules (always_comb / always_latch) signals the body writes are
    // subtracted (9.2.2.2.1 (b)); under ImplicitEvent (@*) rules a signal read
    // anywhere stays sensitive even if also written — LRM 9.4.2.2's example
    // makes `tmp1 = a & b; y = tmp1;` sensitive to tmp1, which another process
    // may legally write (@* permits multiple drivers).
    void collect_inferred_sensitivity(const Statement& body, SensitivityMode mode, std::vector<ir::WaitEvent>& out) {
        SensitivityCollector c(sigmap_, mode);
        body.visit(c);
        for (const ir::Signal s : c.reads) {
            if (mode == SensitivityMode::Comb && c.written.contains(static_cast<uint32_t>(s))) {
                continue;
            }
            if (is_string_ref(module_.signal(s).type)) {
                // TODO: string signals in inferred (@*) sensitivity — string
                // stores skip wait-queue servicing, so the process would
                // never re-trigger.
                fail("string in inferred combinational sensitivity is not supported");
            }
            out.push_back(ir::WaitEvent{ .signal = s, .edge = ir::Edge::Any });
        }
    }

    // Map a slang edge kind to the IR edge. Only None (a level wait) reaches the
    // default; BothEdges is expanded to two wait events by collect_wait_events.
    static ir::Edge to_edge(slang::ast::EdgeKind edge) {
        switch (edge) {
            case slang::ast::EdgeKind::PosEdge:
                return ir::Edge::Positive;
            case slang::ast::EdgeKind::NegEdge:
                return ir::Edge::Negative;
            default:
                return ir::Edge::Any;
        }
    }

    ir::Signal event_signal(const Expression& e) {
        if (is_string_expr(e)) {
            // TODO: waiting on a string change (needs string-aware wait-queue
            // servicing; string stores skip edge detection).
            fail("string in an event control is not supported");
        }
        if (e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue) {
            // Waiting on a hierarchical signal (`@(posedge top.dut.clk)`, LRM 23.6)
            // subscribes to the target instance's signal directly.
            return signal_of(e.as<ValueExpressionBase>().symbol);
        }
        // A non-simple event expression (struct/union member, array element,
        // bit/part-select, arithmetic): the wait engine subscribes by whole-signal
        // id and detects edges on the whole signal's LSB, so a sub-expression at a
        // nonzero bit offset cannot be watched directly. Synthesize a temp net
        // continuously assigned from the expression and subscribe to it: the net's
        // bit 0 is the expression's LSB (exact for edge detection) and its whole
        // word feeds the level `changed` compare. Costs one delta of latency vs. a
        // direct signal (the continuous process runs first) — identical to
        // hand-writing the intermediate `assign`.
        if (!e.type->isIntegral()) {
            // A real / aggregate / other non-integral event expression has no flat
            // packed net to extract onto; the temp-net store expects a scalar.
            fail("unsupported event expression (non-integral)");
        }
        return synth_event_net(e);
    }

    // Synthesize the temp net an expression event control subscribes to: a fresh
    // internal signal of the expression's type, driven by a self-starting
    // continuous process sensitive to the expression's reads (LRM 4.9.1).
    ir::Signal synth_event_net(const Expression& e) {
        // A synthesized event net is a module-level continuous process with no
        // frame. If the operand references a frame-local (a task/function formal
        // or automatic var, e.g. `@(posedge ack[p])` with `p` a task argument),
        // the lowered IR would embed a Tag::Local into a frameless process and
        // SIGSEGV in the backend. Reject loudly until frame-local event operands
        // are supported (would need the index value captured at wait time).
        if (fn_ctx_ != nullptr) {
            LocalRefDetector d;
            d.locals = &fn_ctx_->localmap;
            e.visit(d);
            if (d.found) {
                fail("event control on an expression that reads a local variable / "
                     "formal argument (e.g. a variable bit-select `@(posedge ack[p])` "
                     "inside a task) is not supported");
            }
        }
        const ir::Ref       ty  = lower_type(*e.type);
        const ir::Signal    tmp = declare_temp(ty, "event");
        const ir::SourceLoc l   = loc(e);

        ir::Builder b(module_.pool);
        b.binary(ir::Inst::Tag::Store, b.signal(tmp, l), b.resize(lower_expr(e, b), ty, l), l);
        add_continuous_process(continuous_events(e), l, b);
        return tmp;
    }

    // Lower an intra-body event control `@(...)` to a Wait instruction. A
    // multi-signal list (@(a or posedge b)) registers the process on every listed
    // (signal, edge) queue at once; it wakes when any of them fires.
    void lower_event_wait(const TimingControl& tc, ir::Builder& b, ir::SourceLoc l) {
        std::vector<ir::WaitEvent> events;
        const Expression*          iff = collect_wait_events(tc, events);
        if (events.empty()) {
            fail("intra-body event wait has no signal events");
        }
        std::vector<ir::WaitEdge> edges;
        edges.reserve(events.size());
        for (const ir::WaitEvent& e : events) {
            edges.push_back(ir::WaitEdge{ e.signal, static_cast<uint32_t>(e.edge) });
        }
        if (iff != nullptr) {
            emit_guarded_wait(edges, *iff, b, l);
        } else {
            b.wait(edges, l);
        }
    }

    // Lower `if (guard) body` as an entire process body: the `iff` qualifier on a
    // top-level sensitivity list (LRM 9.4.2.3). The guard predicate is evaluated
    // in the body's own scope, so it sees the event-time values.
    void emit_guarded_body(const Statement& body, const Expression& guard, ir::Builder& b, ir::SourceLoc l) {
        const ir::Index c = lower_predicate(guard, b);
        b.open_region();
        lower_stmt(body, b);
        const ir::ExtraSlice then_r = b.close_region();
        b.open_region();
        const ir::ExtraSlice else_r = b.close_region(); // empty
        b.cond(c, then_r, else_r, l);
    }

    // Lower an intra-body `@(ev iff C)` (LRM 9.4.2.3): re-wait until the edge
    // fires with the guard true at event time, `forever { @(ev); if (C) break; }`.
    // The guard is re-tested on every wake, so a fire with C false parks again.
    void emit_guarded_wait(const std::vector<ir::WaitEdge>& edges,
                           const Expression&                guard,
                           ir::Builder&                     b,
                           ir::SourceLoc                    l) {
        b.open_region();
        const ir::Index      lpred = true_const(b, l);
        const ir::ExtraSlice lcond = b.close_region();

        b.open_region();
        {
            b.wait(edges, l);
            const ir::Index c = lower_predicate(guard, b);
            b.open_region();
            b.break_(l);
            const ir::ExtraSlice then_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice else_r = b.close_region(); // empty
            b.cond(c, then_r, else_r, l);
        }
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::ExtraSlice step = b.close_region(); // empty

        b.loop(lcond, lpred, body, step, /*bottom_test*/ false, l);
    }

    // Emit the suspend for a blocking intra-assignment timing control
    // (`lhs = #d rhs` / `lhs = @e rhs` / `lhs = repeat(N) @e rhs`, LRM 9.4.5).
    // The caller has already sampled the RHS; this blocks the process on the
    // delay/event, after which the caller stores the sampled value. A repeat
    // event control waits for its child event N times (count evaluated once,
    // N <= 0 falls through with no wait). The nonblocking form is not routed
    // here — it needs a detached scheduled update (see lower_assign).
    void lower_intra_timing(const TimingControl& tc, ir::Builder& b, ir::SourceLoc l) {
        switch (tc.kind) {
            case TimingControlKind::Delay:
                b.unary(ir::Inst::Tag::Delay, scaled_delay(tc.as<DelayControl>().expr, b), l);
                return;
            case TimingControlKind::SignalEvent:
            case TimingControlKind::EventList:
                lower_event_wait(tc, b, l);
                return;
            case TimingControlKind::RepeatedEvent: {
                const RepeatedEventControl& rec = tc.as<RepeatedEventControl>();
                if (!is_event_control(rec.event)) {
                    fail("repeat intra-assignment timing requires an event control");
                }
                if (rec.expr.type->isFloating()) {
                    fail("repeat with a real count is not supported");
                }
                const ir::Ref    ty      = lower_type(*rec.expr.type);
                const TempCell bound   = make_temp_cell(ty, "repeat_bound");
                const TempCell counter = make_temp_cell(ty, "repeat_count");
                b.binary(ir::Inst::Tag::Store, bound.lv(b, l), b.resize(lower_expr(rec.expr, b), ty, l), l);
                b.binary(ir::Inst::Tag::Store, counter.lv(b, l), b.constant(module_.pool.put_int(ty, 0), l), l);

                b.open_region();
                const ir::Index      cur  = b.unary(ir::Inst::Tag::Load, counter.lv(b, l), l);
                const ir::Index      lim  = b.unary(ir::Inst::Tag::Load, bound.lv(b, l), l);
                const ir::Index      pred = b.binary(ir::Inst::Tag::Lt, cur, lim, l);
                const ir::ExtraSlice cond = b.close_region();

                b.open_region();
                lower_event_wait(rec.event, b, l);
                const ir::ExtraSlice body = b.close_region();

                b.open_region();
                const ir::Index sc  = b.unary(ir::Inst::Tag::Load, counter.lv(b, l), l);
                const ir::Index one = b.constant(module_.pool.put_int(ty, 1), l);
                b.binary(ir::Inst::Tag::Store, counter.lv(b, l), b.binary(ir::Inst::Tag::Add, sc, one, l), l);
                const ir::ExtraSlice step = b.close_region();

                b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
                return;
            }
            default:
                fail("unsupported intra-assignment timing control");
        }
    }

    // Resolve the target of `-> e` to the event's synthetic signal, verifying it
    // is an event (defensive — slang types the target as an event already).
    ir::Signal trigger_target(const Expression& target) {
        if (target.kind != ExpressionKind::NamedValue || !target.type->isEvent()) {
            // TODO: triggering an event element of an array / struct member, or an
            // event through a hierarchical / handle expression (Tier 2).
            fail("unsupported event trigger target");
        }
        return signal_of(target.as<NamedValueExpression>().symbol);
    }

    // Lower `-> e` / `->> e` / `->> #d e` (LRM 15.5.2, 15.5.4).
    void lower_event_trigger(const EventTriggerStatement& ev, ir::Builder& b) {
        const ir::Signal sig = trigger_target(ev.target);
        if (ev.timing != nullptr) {
            // Only `->>` carries a timing control (grammar), so a delayed trigger
            // is always nonblocking. A fixed delay `->> #d e` schedules a detached
            // wheel timer; the event-controlled form is not yet lowered.
            if (ev.timing->kind == slang::ast::TimingControlKind::Delay) {
                const Expression& amount = ev.timing->as<slang::ast::DelayControl>().expr;
                b.event_trigger_nb_delayed(sig, scaled_delay(amount, b), loc(ev));
                return;
            }
            // TODO: event-controlled nonblocking trigger (`->> @(x) e`,
            // `->> repeat(n) @(x) e`) — needs a detached one-shot event
            // subscription (docs/design/named-events.md, Tier 2 Form 2).
            fail("event-controlled nonblocking trigger ('->> @(...) e') is not supported");
        }
        if (ev.isNonBlocking) {
            b.event_trigger_nb(sig, loc(ev)); // `->> e`: wake in the NBA region
        } else {
            b.event_trigger(sig, loc(ev)); // `-> e`: wake now
        }
    }

    // If `e` is an `<event>.triggered` system-method call (LRM 15.5.3), return the
    // event operand; else nullptr. slang models the property as a system method
    // whose receiver is arguments()[0].
    const Expression* triggered_event(const Expression& e) {
        if (e.kind != ExpressionKind::Call) {
            return nullptr;
        }
        const CallExpression& call = e.as<CallExpression>();
        if (!call.isSystemCall() || call.getSubroutineName() != "triggered") {
            return nullptr;
        }
        if (call.arguments().empty() || !call.arguments()[0]->type->isEvent()) {
            return nullptr;
        }
        return call.arguments()[0];
    }

    // The OTHER `.triggered`. On a named sequence rather than an event, slang
    // models `s.triggered` and `s.matched` the same way -- a system method with
    // the sequence instance as arguments()[0] -- but they are a different feature
    // entirely: each reports on the attempts of THAT sequence, which would have to
    // be compiled to an automaton of its own and stepped beside the property
    // reading it. Returns the method name, or empty when the call is neither.
    //
    // Kept as one predicate because both refusal sites want the name in the
    // message: an assertion expression reaches reject_unsampled_call, and
    // everywhere else reaches lower_sysfunc.
    static std::string_view sequence_method(const CallExpression& call) {
        const std::string_view name = call.getSubroutineName();
        if (!call.isSystemCall() || (name != "triggered" && name != "matched")) {
            return {};
        }
        if (call.arguments().empty() || !call.arguments()[0]->type->isSequenceType()) {
            return {};
        }
        return name;
    }

    // NOTE: `wait(...)` is lowered by the general `lower_wait_stmt` below (from
    // the wait(expr) feature). It subsumes `wait(e.triggered)`: the read set of
    // the condition includes the event, so `-> e` wakes the wait and the
    // re-tested `.triggered` (stamped this instant) ends it.

    // -- Statements --

    void lower_stmt(const Statement& stmt, ir::Builder& b) {
        cur_range_ = stmt.sourceRange;
        switch (stmt.kind) {
            case StatementKind::List:
                for (const Statement* s : stmt.as<StatementList>().list) {
                    lower_stmt(*s, b);
                }
                break;
            case StatementKind::Block: {
                const BlockStatement& blk = stmt.as<BlockStatement>();
                if (blk.blockKind != StatementBlockKind::Sequential) {
                    lower_fork(blk, b);
                    break;
                }
                const bool named = blk.blockSymbol != nullptr && !blk.blockSymbol->name.empty();
                if (named) {
                    named_blocks_.push_back(blk.blockSymbol->name);
                }
                lower_stmt(blk.body, b);
                if (named) {
                    named_blocks_.pop_back();
                }
                break;
            }
            case StatementKind::Timed: {
                // A timing control nested inside a process body. A delay (#n) lowers
                // to a Delay instruction (suspend + reschedule on the timing wheel);
                // an event wait (@(edge sig)) lowers to a Wait instruction (suspend
                // on the signal's wait queue). Either way the body underneath runs
                // once the process resumes. (A process's top-level @(edge)
                // sensitivity is consumed in lower_procedural_block, not here.)
                const TimedStatement& timed = stmt.as<TimedStatement>();
                if (timed.timing.kind == TimingControlKind::Delay) {
                    const Expression& amount = timed.timing.as<DelayControl>().expr;
                    b.unary(ir::Inst::Tag::Delay, scaled_delay(amount, b), loc(stmt));
                } else if (is_event_control(timed.timing)) {
                    lower_event_wait(timed.timing, b, loc(stmt));
                } else {
                    fail("unsupported timing control inside a process body");
                }
                lower_stmt(timed.stmt, b);
                break;
            }
            case StatementKind::ExpressionStatement: {
                const Expression& e = stmt.as<ExpressionStatement>().expr;
                if (e.kind == ExpressionKind::Assignment) {
                    lower_assign(e.as<AssignmentExpression>(), b);
                } else if (e.kind == ExpressionKind::Call) {
                    lower_call(e.as<CallExpression>(), b);
                } else if (e.kind == ExpressionKind::UnaryOp) {
                    // A bare `i++;` / `--i;` statement: bump and discard the value.
                    lower_unary(e.as<UnaryExpression>(), b);
                } else if (e.kind == ExpressionKind::NewClass) {
                    // A bare `super.new(...)` statement (LRM 8.15). Base construction
                    // is emitted at the constructor's entry (build_function) from
                    // getBaseConstructorCall(), which is order-equivalent (slang
                    // requires super.new to be the first statement) and keeps the
                    // extends-arg / ctor-formal scope right. The body statement is a
                    // no-op marker.
                    if (!e.as<slang::ast::NewClassExpression>().isSuperClass) {
                        fail("unsupported expression statement");
                    }
                } else {
                    fail("unsupported expression statement");
                }
                break;
            }
            case StatementKind::Conditional:
                lower_conditional(stmt.as<ConditionalStatement>(), b);
                break;
            case StatementKind::Empty:
                break;
            case StatementKind::VariableDeclaration:
                lower_var_decl(stmt.as<VariableDeclStatement>().symbol, b);
                break;
            case StatementKind::Case:
                lower_case(stmt.as<CaseStatement>(), b);
                break;
            case StatementKind::PatternCase:
                lower_pattern_case(stmt.as<slang::ast::PatternCaseStatement>(), b);
                break;
            case StatementKind::RandCase:
                lower_randcase(stmt.as<slang::ast::RandCaseStatement>(), b);
                break;
            case StatementKind::ForLoop:
                lower_for(stmt.as<ForLoopStatement>(), b);
                break;
            case StatementKind::WhileLoop:
                lower_while(stmt.as<WhileLoopStatement>(), b);
                break;
            case StatementKind::ForeverLoop:
                lower_forever(stmt.as<ForeverLoopStatement>().body, b);
                break;
            case StatementKind::RepeatLoop:
                lower_repeat(stmt.as<RepeatLoopStatement>(), b);
                break;
            case StatementKind::DoWhileLoop:
                lower_do_while(stmt.as<DoWhileLoopStatement>(), b);
                break;
            case StatementKind::ForeachLoop:
                lower_foreach(stmt.as<ForeachLoopStatement>(), b);
                break;
            case StatementKind::ImmediateAssertion:
                lower_immediate_assertion(stmt.as<ImmediateAssertionStatement>(), b);
                break;
            case StatementKind::Break:
                b.break_(loc(stmt));
                break;
            case StatementKind::Continue:
                b.continue_(loc(stmt));
                break;
            case StatementKind::Return:
                lower_return(stmt.as<ReturnStatement>(), b);
                break;
            case StatementKind::EventTrigger:
                lower_event_trigger(stmt.as<EventTriggerStatement>(), b);
                break;
            case StatementKind::Wait:
                lower_wait_stmt(stmt.as<WaitStatement>(), b);
                break;
            case StatementKind::ProceduralAssign:
                lower_proc_assign(stmt.as<ProceduralAssignStatement>(), b);
                break;
            case StatementKind::ProceduralDeassign:
                lower_proc_deassign(stmt.as<ProceduralDeassignStatement>(), b);
                break;
            case StatementKind::ConcurrentAssertion:
                lower_concurrent_assertion(stmt.as<slang::ast::ConcurrentAssertionStatement>(), b);
                break;
            case StatementKind::Disable:
            case StatementKind::DisableFork:
                // TODO: disable — unwinding a suspended task coroutine and clearing
                // its wheel / wait-queue registrations is not modeled yet.
                fail("disable is not supported");
            default:
                fail("unsupported statement");
        }
    }

    // Lower `fork … join` (LRM 9.3.2). V1: `join` only, in a process context.
    // Each top-level child statement becomes its own fork-child coroutine; the
    // Fork op spawns them and suspends the parent until all complete.
    void lower_fork(const BlockStatement& blk, ir::Builder& b) {
        if (blk.blockKind != StatementBlockKind::JoinAll) {
            // TODO: join_any / join_none (V2) need a growable active ring — a
            // loop can spawn an unbounded number of concurrently-live children
            // (docs/design/fork-join.md).
            fail("fork..join_any / fork..join_none are not supported");
        }
        if (fn_ctx_ != nullptr) {
            // TODO: fork inside a task/function (V1 restriction). A child would
            // need to alias the enclosing subroutine's frame locals, not the
            // parent-signal path build_fork_child assumes.
            fail("fork..join inside a function or task is not supported");
        }

        // Children are the fork body's top-level statements (a StatementList),
        // or the single statement / empty body.
        std::vector<const Statement*> children;
        if (blk.body.kind == StatementKind::List) {
            for (const Statement* s : blk.body.as<StatementList>().list) {
                children.push_back(s);
            }
        } else if (blk.body.kind != StatementKind::Empty) {
            children.push_back(&blk.body);
        }
        if (children.empty()) {
            return; // `fork join` with no children: a no-op.
        }

        std::vector<ir::FunctionId> ids;
        ids.reserve(children.size());
        for (const Statement* c : children) {
            ids.push_back(build_fork_child(*c));
        }
        b.fork(ids, ir::ForkKind::Join, loc(blk));
    }

    ir::Index lower_predicate(const Expression& cond, ir::Builder& b) {
        const ir::SourceLoc l = loc(cond);
        if (is_string_expr(cond)) {
            const ir::Index len = b.unary(ir::Inst::Tag::StrLen, lower_expr(cond, b), l);
            return b.unary(ir::Inst::Tag::RedOr, len, l);
        }
        const ir::Index pred = lower_expr(cond, b);
        if (cond.type->isFloating()) {
            // A real condition is true iff nonzero — a definite 1-bit result
            // (reals carry no x/z).
            return b.binary(ir::Inst::Tag::FNe, pred, real_zero(cond, b, l), l);
        }
        return b.unary(ir::Inst::Tag::RedOr, pred, l);
    }

    // A loop condition (12.7) has the same truth value as an `if` condition
    // (12.4): true iff any bit is definitely 1. Reduce to a 1-bit predicate with
    // lower_predicate so a multi-bit or real condition is normalized here, not
    // left to the backend (which would emit a width-mismatched compare on the
    // native-width must plane, or route a real plane through must_of).
    ir::Index lower_loop_cond(const Expression& cond, ir::Builder& b) {
        return lower_predicate(cond, b);
    }

    // Whether the if/else-if chain rooted at `c` ends in an explicit `else`
    // (a non-`ConditionalStatement` at the bottom of the ifFalse spine). Used to
    // decide the priority-if no-match report: an explicit else always matches, so
    // a chain with one can never no-match. A `begin ... end`-nested inner `if` is
    // a BlockStatement, so it correctly counts as a final else (LRM 12.4.2).
    bool chain_has_final_else(const ConditionalStatement& c) const {
        const ConditionalStatement* cur = &c;
        while (cur->ifFalse != nullptr) {
            const auto* nested = cur->ifFalse->as_if<ConditionalStatement>();
            if (nested == nullptr) {
                return true;
            }
            cur = nested;
        }
        return false;
    }

    // Immediate assertion (LRM 16.3): assert / assume / cover. A true condition
    // runs the optional pass action. `assert`/`assume` (which check identically
    // for simulation, LRM 16.4.3) additionally run the `else` action on a false
    // condition, or emit the default failure report (error severity) when there
    // is none. `cover` has no fail action — a false condition does nothing; its
    // coverage count/report is deliberately unimplemented (see LRM_NOTES.md 17).
    // Emit one deferred assertion action (LRM 16.4): a single severity system
    // task ($error / $warning / $info), or the default $error when `action` is
    // null on a failing assert/assume. The report is rendered as a Severity node
    // with `defer` set (1 = observed `#0`, 2 = final), so the backend queues it
    // for the Observed / Postponed region; its arguments are lowered here and so
    // sampled at the Active-region execution point (LRM 16.4.1). Action shapes
    // Phase 1 does not defer are rejected loudly.
    void emit_deferred_action(const Statement*      action,
                              uint32_t              defer_mode,
                              bool                  is_fail,
                              slang::SourceLocation site,
                              ir::Builder&          b) {
        // A bare `assert #0 (e)` carries an empty action for the pass branch; a
        // missing branch is null. Either way there is no explicit action.
        const bool no_action = action == nullptr || action->kind == slang::ast::StatementKind::Empty;
        if (no_action) {
            // Only the fail branch of assert/assume has a default report; a
            // missing pass action (or cover) emits nothing.
            if (is_fail) {
                b.severity(static_cast<uint32_t>(ir::Severity::Error),
                           banner_at(site),
                           "assertion failed",
                           {},
                           to_source_loc(site),
                           defer_mode);
            }
            return;
        }
        const auto* es   = action->as_if<slang::ast::ExpressionStatement>();
        const auto* call = es != nullptr ? es->expr.as_if<CallExpression>() : nullptr;
        if (call == nullptr || !call->isSystemCall()) {
            // TODO: deferred action blocks that are a user task / void-function
            // call (LRM 16.4 allows any single subroutine) need a generic
            // deferred-call ABI (sample args now, invoke at maturation).
            fail("deferred assertion action block must be a single severity system "
                 "task ($error / $warning / $info) — Phase 1");
        }
        const std::string_view nm = call->getSubroutineName();
        ir::Severity           sev;
        if (nm == "$error") {
            sev = ir::Severity::Error;
        } else if (nm == "$warning") {
            sev = ir::Severity::Warning;
        } else if (nm == "$info") {
            sev = ir::Severity::Info;
        } else {
            // TODO: $fatal (terminates — needs the deferred $finish), and
            // $display / $write (stdout, no label) as deferred actions.
            fail("deferred assertion action '" + std::string(nm) +
                 "' is not supported (only $error / $warning / $info) — Phase 1");
        }
        std::string            fmt;
        std::vector<ir::Index> args;
        build_format(call->arguments(), fmt, args, b);
        b.severity(static_cast<uint32_t>(sev), banner_at(call->sourceRange.start()), fmt, args, loc(*call), defer_mode);
    }

    // Deferred immediate assertion (LRM 16.4): `assert/assume/cover #0` (observed,
    // matures in the Observed region) or `... final` (matures in the Postponed
    // region). The expression is evaluated here (Active region, as for a simple
    // immediate assertion); only the action is deferred. The backend's per-process
    // generation flush gives the glitch suppression (LRM 16.4.2). Phase 1 restricts
    // the action to a severity report and requires the assertion to sit directly in
    // a process body (a deferred assertion inside a function/task needs the caller
    // process's generation threaded through the call ABI).
    void lower_deferred_assertion(const ImmediateAssertionStatement& a, ir::Builder& b) {
        using AK = slang::ast::AssertionKind;
        if (fn_ctx_ != nullptr) {
            // TODO: thread the calling process's deferred-assertion generation
            // through the function/task ABI (LRM 16.4.1 short-circuit example).
            fail("deferred assertion inside a function / task is not supported — Phase 1");
        }
        const bool is_cover = a.assertionKind == AK::CoverProperty;
        if (a.assertionKind != AK::Assert && a.assertionKind != AK::Assume && !is_cover) {
            fail("only deferred assert / assume / cover are supported");
        }
        const uint32_t  defer_mode = a.isFinal ? 2u : 1u;
        const ir::Index pred       = lower_predicate(a.cond, b);

        b.open_region();
        emit_deferred_action(a.ifTrue, defer_mode, /*is_fail=*/false, a.sourceRange.start(), b);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        if (!is_cover) {
            emit_deferred_action(a.ifFalse, defer_mode, /*is_fail=*/true, a.sourceRange.start(), b);
        }
        const ir::ExtraSlice else_region = b.close_region();

        b.cond(pred, then_region, else_region, loc(a));
    }

    // The event inside `local` that came from the syntax node `want`, or null if
    // there is none. `local` is the event control of the procedure being lowered,
    // so the result is an AST node of THIS instance -- which is the whole reason
    // the inference verdict travels as syntax (see InferredClockMap).
    //
    // An event list is searched one level down: `always @(posedge clk or negedge
    // rst_n)` is the ordinary reset-flop shape, and 16.14.6 infers the one event
    // whose terms the body does not otherwise read -- usually `clk`, because the
    // body tests `rst_n`. There is no deeper nesting to search: an event list
    // cannot contain another.
    static const TimingControl* local_event_with_syntax(const TimingControl*             local,
                                                        const slang::syntax::SyntaxNode* want) {
        if (local == nullptr || want == nullptr) {
            return nullptr;
        }
        if (local->syntax == want) {
            return local;
        }
        if (local->kind == TimingControlKind::EventList) {
            for (const TimingControl* event : local->as<slang::ast::EventListControl>().events) {
                if (event->syntax == want) {
                    return event;
                }
            }
        }
        return nullptr;
    }

    // The first clocking event written *inside* a property or sequence body
    // (LRM 16.13.1, clock flow). A declaration may carry its own clock --
    //
    //     sequence s; @(posedge clk) a ##1 b; endsequence
    //     assert property (s);
    //
    // -- which puts the only clocking event the assertion has below the
    // AssertionInstanceExpression, where peeling the top of `propertySpec`
    // cannot see it.
    //
    // Hoisting one event out of the body is sound only because sva::lower
    // compares every Clocking node it walks against the event chosen here and
    // refuses any that is not structurally equivalent to it (Sva.cpp,
    // AssertionExprKind::Clocking). Two consequences follow. A body carrying two
    // different events still lands on the multiclock rejection, whichever of
    // them this picks. And a body carrying one event is uniformly clocked by it,
    // because every position with no event of its own inherits one from its
    // context, and the only two candidates -- this event and the assertion's --
    // are then the same event. The same sequence instantiated twice is one event
    // for the same reason: the comparison asks for equivalence, not identity.
    //
    // The walk descends exactly where sva::lower descends, and no further.
    // Over-collecting is the dangerous direction: an event lifted out of a
    // subtree the lowering never walks would clock the assertion with nothing
    // downstream left to check it against.
    static const TimingControl* body_clock(const AssertionExpr& expr) {
        using AEK = slang::ast::AssertionExprKind;
        switch (expr.kind) {
            case AEK::Clocking:
                return &expr.as<ClockingAssertionExpr>().clocking;
            case AEK::Simple: {
                // A named sequence or property use; slang hands back a `body`
                // that already has the actual arguments substituted.
                const auto& simple = expr.as<SimpleAssertionExpr>();
                if (simple.expr.kind != ExpressionKind::AssertionInstance) {
                    return nullptr;
                }
                return body_clock(simple.expr.as<AssertionInstanceExpression>().body);
            }
            case AEK::SequenceConcat: {
                for (const auto& element : expr.as<SequenceConcatExpr>().elements) {
                    if (const TimingControl* clocking = body_clock(*element.sequence)) {
                        return clocking;
                    }
                }
                return nullptr;
            }
            case AEK::SequenceWithMatch:
                return body_clock(expr.as<SequenceWithMatchExpr>().expr);
            case AEK::Binary: {
                const auto&          binary = expr.as<BinaryAssertionExpr>();
                const TimingControl* left   = body_clock(binary.left);
                return left != nullptr ? left : body_clock(binary.right);
            }
            case AEK::FirstMatch:
                return body_clock(expr.as<FirstMatchAssertionExpr>().seq);
            case AEK::StrongWeak:
                return body_clock(expr.as<StrongWeakAssertionExpr>().expr);
            case AEK::DisableIff:
                return body_clock(expr.as<DisableIffAssertionExpr>().expr);
            default:
                // Unary, Abort, Conditional, Case and Invalid: sva::lower refuses
                // each of them without walking an operand, so a clocking event
                // underneath one could never be checked against the choice made
                // here. Not descending keeps that impossible rather than unlikely.
                return nullptr;
        }
    }

    // The `disable iff` condition to hoist out of the body, or null.
    //
    // LRM 16.12 attaches the clause to a property_expr to yield a property_spec,
    // and a named property's declaration body IS a property_spec -- so `property
    // p; @(posedge clk) disable iff (rst) a |=> b; endproperty` carries a reset
    // that belongs to every assertion instantiating p. slang substitutes the
    // actuals into the body it hands back, so the condition arrives already in the
    // instantiation's terms and can be lifted verbatim.
    //
    // The soundness constraint is body_clock's, and so is the shape of the walk:
    // descend exactly where sva::lower descends, and no further. Over-collecting
    // is again the dangerous direction, and here it is worse than a missed
    // cross-check -- a `disable iff` under `and` or `until` would reset ONE
    // operand, and lifting it out would silently widen it to the whole assertion.
    // Not descending leaves that node where it is for sva::lower's DisableIff arm,
    // which refuses every clause it was not told about.
    //
    // Three kinds are walked and each is a step sva::lower's property() takes: a
    // Simple that is a property instance, into the substituted body; the Clocking
    // wrapper the declaration may carry above the clause; and the clause itself.
    // That is also the shape slang polices with diag::NestedDisableIff
    // (SimpleAssertionExpr::fromSyntax), so a clause reached this way is one slang
    // has already ruled legal where it stands.
    static const Expression* body_disable(const AssertionExpr& expr) {
        using AEK = slang::ast::AssertionExprKind;
        switch (expr.kind) {
            case AEK::DisableIff:
                return &expr.as<DisableIffAssertionExpr>().condition;
            case AEK::Clocking:
                return body_disable(expr.as<ClockingAssertionExpr>().expr);
            case AEK::Simple: {
                const auto& simple = expr.as<SimpleAssertionExpr>();
                if (simple.expr.kind != ExpressionKind::AssertionInstance) {
                    return nullptr;
                }
                return body_disable(simple.expr.as<AssertionInstanceExpression>().body);
            }
            default:
                return nullptr;
        }
    }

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

    // The control code one of the nine named tasks stands for (LRM 20.12's
    // equivalence table), or 0 for a name that is not one of them.
    static int32_t named_control_code(std::string_view name) {
        if (name == "$asserton") {
            return static_cast<int32_t>(AssertCtl::On);
        }
        if (name == "$assertoff") {
            return static_cast<int32_t>(AssertCtl::Off);
        }
        if (name == "$assertkill") {
            return static_cast<int32_t>(AssertCtl::Kill);
        }
        if (name == "$assertpasson") {
            return static_cast<int32_t>(AssertCtl::PassOn);
        }
        if (name == "$assertpassoff") {
            return static_cast<int32_t>(AssertCtl::PassOff);
        }
        if (name == "$assertfailon") {
            return static_cast<int32_t>(AssertCtl::FailOn);
        }
        if (name == "$assertfailoff") {
            return static_cast<int32_t>(AssertCtl::FailOff);
        }
        if (name == "$assertnonvacuouson") {
            return static_cast<int32_t>(AssertCtl::NonvacuousOn);
        }
        if (name == "$assertvacuousoff") {
            return static_cast<int32_t>(AssertCtl::VacuousOff);
        }

        return 0;
    }

    static bool is_assert_control_task(std::string_view name) {
        return name == "$assertcontrol" || named_control_code(name) != 0;
    }

    // Collect-pass scan of one procedural block: enumerate the concurrent
    // assertions in it, and notice whether it calls a control task. Both
    // answers must exist before Emit allocates any monitor state, and this is
    // the walk that already visits every block.
    //
    // Calls into user subroutines are followed, because `task off(); $assertoff;
    // endtask` is an ordinary way to write this and the call graph Emit lowers
    // is the same one. What a static call cannot reach -- a class method
    // arrived at only through a virtual dispatch -- is caught by the loud
    // refusal in lower_assert_control rather than silently losing the control.
    void scan_assert_control(const ProceduralBlockSymbol& blk) {
        struct Scan : ASTVisitor<Scan, VisitFlags::AllGood> {
            Lowerer*                                   self;
            const Symbol*                              owner = nullptr;
            const Symbol*                              label = nullptr;
            ankerl::unordered_dense::set<const Symbol*> entered;

            void handle(const slang::ast::BlockStatement& s) {
                const Symbol* saved = label;
                if (s.blockSymbol != nullptr) {
                    label = s.blockSymbol;
                }
                visitDefault(s);
                label = saved;
            }
            void handle(const slang::ast::ConcurrentAssertionStatement& s) {
                self->record_assert_site(s, owner, label);
                visitDefault(s);
            }
            void handle(const ImmediateAssertionStatement& s) {
                // Only whether one EXISTS: an immediate assertion is in the
                // default assertion_type set, and lower_assert_control refuses
                // rather than silently leaving it uncontrolled.
                self->immediate_assertion_seen_ = true;
                visitDefault(s);
            }
            void handle(const CallExpression& c) {
                if (c.subroutine.index() == 0) {
                    const SubroutineSymbol* sub = std::get<0>(c.subroutine);
                    // `entered` is recursion protection, not memoization: a
                    // subroutine reached twice has nothing new to say.
                    if (sub != nullptr && entered.insert(sub).second) {
                        sub->getBody().visit(*this);
                    }
                } else if (is_assert_control_task(c.getSubroutineName())) {
                    self->assert_control_used_ = true;
                }
                visitDefault(c);
            }
        };
        Scan v;
        v.self  = this;
        v.owner = &blk;
        blk.getBody().visit(v);
    }

    void record_assert_site(const slang::ast::ConcurrentAssertionStatement& s,
                            const Symbol*                                  owner,
                            const Symbol*                                  label) {
        site_of_[&s].push_back(static_cast<uint32_t>(sites_.size()));
        sites_.push_back(AssertSite{ .stmt   = &s,
                                     .scope  = cur_scope_id(),
                                     .kind   = s.assertionKind,
                                     .owner  = owner,
                                     .label  = label,
                                     .prefix = prefix_,
                                     .loc    = to_source_loc(s.sourceRange.start()) });
    }

    // The scope node with `id` under `root`. Walked once per assertion while
    // control state is allocated, so the linear search costs nothing measurable
    // and saves Collect from maintaining a parallel index as the tree grows.
    static ir::InstanceScope* find_scope_node(ir::InstanceScope& root, uint32_t id) {
        if (root.id == id) {
            return &root;
        }
        for (ir::InstanceScope& child : root.children) {
            if (ir::InstanceScope* hit = find_scope_node(child, id); hit != nullptr) {
                return hit;
            }
        }

        return nullptr;
    }

    // Allocate every assertion's control state, between Collect and Classify.
    // Collect has just finished, so the scope tree is complete and frozen -- a
    // node pointer taken DURING Collect would not have been, because a parent's
    // children vector reallocates as its later siblings are pushed. Nothing
    // runs at all unless Collect saw a control task, which is what leaves a
    // design without one emitting the signals it always did.
    void alloc_assert_control() {
        if (!assert_control_used_) {
            return;
        }
        const std::string saved_prefix = prefix_;
        for (uint32_t i = 0; i < sites_.size(); ++i) {
            AssertSite&        site = sites_[i];
            ir::InstanceScope* node = find_scope_node(top_scope_, site.scope);
            if (node == nullptr) {
                fail("internal: an assertion was enumerated outside the scope tree");
            }
            // Named by position in this table rather than by monitor id: the
            // monitor has no id yet (Emit hands those out), and an assertion
            // that later refuses to lower would leave a hole in that numbering.
            const std::string base = "sva.ctl" + std::to_string(i) + ".";
            scope_stack_.push_back(node);
            prefix_       = site.prefix;
            site.ctl.off  = new_monitor_state(base + "off", mask_type(1), site.loc);
            site.ctl.kill = new_monitor_state(base + "kill", mask_type(1), site.loc);
            site.ctl.poff = new_monitor_state(base + "poff", mask_type(1), site.loc);
            site.ctl.foff = new_monitor_state(base + "foff", mask_type(1), site.loc);
            site.ctl.lock = new_monitor_state(base + "lock", mask_type(1), site.loc);
            scope_stack_.pop_back();
        }
        prefix_ = saved_prefix;
    }

    // The control state of the assertion about to be lowered, or null when this
    // design calls no control task.
    const MonitorControl* control_for(const slang::ast::ConcurrentAssertionStatement& a) {
        if (!assert_control_used_) {
            return nullptr;
        }
        if (const auto it = site_of_.find(&a); it != site_of_.end()) {
            for (const uint32_t i : it->second) {
                if (sites_[i].scope == cur_scope_id()) {
                    return &sites_[i].ctl;
                }
            }
        }
        // Collect walks the same procedural blocks Emit lowers, so a miss means
        // the two disagree about what a block contains -- and the assertion
        // would silently ignore every control task aimed at it.
        fail("internal: this concurrent assertion was not enumerated for assertion control");
    }

    // At what hierarchy depth `target` names this assertion: 1 for the instance
    // the assertion sits in, 2 for that instance's parent, and so on; 0 for a
    // target that is nowhere above it. This is $dumpvars' `levels` counting
    // (LRM 21.7.1.3), which 20.12 adopts by reference.
    static uint32_t control_depth(const AssertSite& site, const Symbol& target) {
        // A label, or a named block the assertion sits in, is inside the
        // assertion's own instance, so it is depth 1.
        if (site.label == &target) {
            return 1;
        }
        uint32_t     depth = 1;
        const Scope* scope = site.owner->getParentScope();
        while (scope != nullptr) {
            const Symbol& sym = scope->asSymbol();
            if (&sym == &target) {
                return depth;
            }
            if (sym.kind != SymbolKind::InstanceBody) {
                scope = sym.getParentScope();
                continue;
            }
            // Leaving an instance is what a level counts. The target names the
            // InstanceSymbol rather than the body slang hangs the members off,
            // so the comparison steps across that pair.
            const InstanceSymbol* parent = sym.as<InstanceBodySymbol>().parentInstance;
            if (parent == nullptr) {
                return 0;
            }
            if (parent == &target) {
                return depth;
            }
            ++depth;
            scope = parent->getParentScope();
        }

        return 0;
    }

    // Whether any listed target names this assertion within `levels` of
    // hierarchy. 0 means the target scope and every level below it; N means N
    // levels starting at the target.
    static bool targets_cover(const AssertSite& site, const std::vector<const Symbol*>& targets, int32_t levels) {
        for (const Symbol* target : targets) {
            const uint32_t depth = control_depth(site, *target);
            if (depth != 0 && (levels == 0 || depth <= static_cast<uint32_t>(levels))) {
                return true;
            }
        }

        return false;
    }

    // LRM Table 20-7. `restrict` deliberately has no bit: it is a formal-only
    // directive with no simulation verdict, and 20.12 gives no directive_type
    // that selects one, so a control task never reaches it.
    static int32_t directive_bit(slang::ast::AssertionKind kind) {
        switch (kind) {
            case slang::ast::AssertionKind::Assert:
                return 1;
            case slang::ast::AssertionKind::CoverProperty:
            case slang::ast::AssertionKind::CoverSequence:
                return 2;
            case slang::ast::AssertionKind::Assume:
                return 4;
            default:
                return 0;
        }
    }

    // One of an assertion control task's integer arguments, constant-folded. A
    // non-constant one is refused rather than lowered: these arguments do not
    // feed the emitted code, they DECIDE it -- which of five bits are written,
    // in which assertions, over how much of the hierarchy. A run-time value
    // means a run-time dispatch over every assertion in scope, which is a
    // different mechanism rather than a wider version of this one.
    int32_t const_control_arg(const Expression& e, const char* what) {
        const std::optional<int32_t> value = try_const_int(e);
        if (!value.has_value()) {
            // TODO: non-constant assertion control arguments (LRM 20.12).
            fail("the " + std::string(what) +
                 " argument of an assertion control task must be a constant; only the "
                 "constant-argument subset of LRM 20.12 is supported");
        }

        return *value;
    }

    // A 1-bit control signal, written unconditionally.
    void store_control_bit(ir::Signal sig, bool set, ir::Builder& b, ir::SourceLoc l) {
        b.binary(ir::Inst::Tag::Store, b.signal(sig, l), set ? true_const(b, l) : zero_mask(1, b, l), l);
    }

    // The same, but holding its current value while the assertion is locked
    // (LRM 20.12 Lock). A select, never a branch: this is straight-line code in
    // whatever process the task was written in.
    void store_control_locked(const MonitorControl& ctl, ir::Signal sig, bool set, ir::Builder& b, ir::SourceLoc l) {
        const ir::Index want = set ? true_const(b, l) : zero_mask(1, b, l);
        b.binary(ir::Inst::Tag::Store,
                 b.signal(sig, l),
                 b.select(load_signal(ctl.lock, b, l), load_signal(sig, b, l), want, l),
                 l);
    }

    // One control task's effect on one assertion.
    void emit_control_write(const MonitorControl& ctl, AssertCtl code, ir::Builder& b, ir::SourceLoc l) {
        switch (code) {
            case AssertCtl::Lock:
                store_control_bit(ctl.lock, true, b, l);
                return;
            case AssertCtl::Unlock:
                store_control_bit(ctl.lock, false, b, l);
                return;
            case AssertCtl::On:
                store_control_locked(ctl, ctl.off, false, b, l);
                return;
            case AssertCtl::Off:
                store_control_locked(ctl, ctl.off, true, b, l);
                return;
            case AssertCtl::Kill:
                // Kill is Off plus an abandonment of what is already running,
                // and stays off until a subsequent On.
                store_control_locked(ctl, ctl.off, true, b, l);
                store_control_locked(ctl, ctl.kill, true, b, l);
                return;
            case AssertCtl::PassOn:
                store_control_locked(ctl, ctl.poff, false, b, l);
                return;
            case AssertCtl::PassOff:
                store_control_locked(ctl, ctl.poff, true, b, l);
                return;
            case AssertCtl::FailOn:
                store_control_locked(ctl, ctl.foff, false, b, l);
                return;
            case AssertCtl::FailOff:
                store_control_locked(ctl, ctl.foff, true, b, l);
                return;
            case AssertCtl::NonvacuousOn:
                // "Enable the pass action on NONVACUOUS success." Every pass a
                // monitor here reports is nonvacuous: report_pass is built out
                // of obligations that completed (emit_monitor's `matched`), and
                // an attempt whose antecedent never matched produces no verdict
                // bit at all rather than a vacuous one. The nonvacuous half is
                // therefore the whole of it, and this is exactly PassOn.
                store_control_locked(ctl, ctl.poff, false, b, l);
                return;
            case AssertCtl::VacuousOff:
                // "Stop the pass action on VACUOUS success" -- already the
                // behaviour, and not a gap: by the paragraph above no vacuous
                // success ever reaches an action block here, so there is nothing
                // to switch off and no bit worth carrying for it. Writing
                // PassOff instead would suppress the nonvacuous passes the LRM
                // is explicit about keeping.
                return;
        }
    }

    // $asserton / $assertoff / $assertkill, the four action tasks,
    // $assertnonvacuouson / $assertvacuousoff, and $assertcontrol (LRM 20.12).
    //
    // slang binds all ten through one AssertControlTask (its SystemTasks.cpp):
    // it has already checked the arity and resolved every trailing argument to
    // a scope or an assertion instance, rejecting anything else. So what
    // arrives here is a control code, the filters, and a target list that is
    // already a list of symbols.
    void lower_assert_control(std::string_view name, const CallExpression& call, ir::Builder& b) {
        const auto args = call.arguments();
        const bool full = name == "$assertcontrol";

        // LRM 20.12's defaults: every assertion type and every directive type.
        // The nine named tasks are defined as $assertcontrol(code, 15, 7,
        // levels, list) -- 15 rather than 31 because none of them affects an
        // `expect`, which is the bit 31 adds.
        int32_t code   = full ? 0 : named_control_code(name);
        int32_t atype  = full ? 31 : 15;
        int32_t dtype  = 7;
        int32_t levels = 0;
        size_t  first  = full ? 4 : 1;
        if (full) {
            code = const_control_arg(*args[0], "control_type");
            if (args.size() > 1) {
                atype = const_control_arg(*args[1], "assertion_type");
            }
            if (args.size() > 2) {
                dtype = const_control_arg(*args[2], "directive_type");
            }
            if (args.size() > 3) {
                levels = const_control_arg(*args[3], "levels");
            }
        } else if (!args.empty()) {
            levels = const_control_arg(*args[0], "levels");
        }

        if (code < static_cast<int32_t>(AssertCtl::Lock) || code > static_cast<int32_t>(AssertCtl::VacuousOff)) {
            fail("'" + std::string(name) + "' control_type " + std::to_string(code) +
                 " is not one of LRM Table 20-5's codes 1..11");
        }
        if (levels < 0) {
            fail("'" + std::string(name) + "' levels must not be negative");
        }
        if ((dtype & ~int32_t{ 7 }) != 0) {
            fail("'" + std::string(name) + "' directive_type " + std::to_string(dtype) +
                 " has bits LRM Table 20-7 does not define (1 assert, 2 cover, 4 assume)");
        }
        if ((atype & (32 | 64 | 128)) != 0) {
            // TODO: assertion control over unique / unique0 / priority violation
            // reporting (LRM Table 20-6, bits 32/64/128). Those are not
            // assertions with state of their own -- the check is emitted inline
            // at the `if` / `case` -- so gating them is a different mechanism.
            fail("'" + std::string(name) + "' over unique/unique0/priority violation checks is not supported");
        }
        if ((atype & (2 | 4 | 8 | 16)) != 0 && immediate_assertion_seen_) {
            // TODO: assertion control over immediate, deferred and `expect`
            // assertions (LRM Table 20-6, bits 2/4/8/16). They lower inline into
            // the process that holds them, with no per-assertion state for a
            // control task to write, so an enable would have to be threaded
            // through lower_immediate_assertion instead.
            fail("'" + std::string(name) +
                 "' over immediate assertions is not supported; select concurrent assertions alone with "
                 "$assertcontrol(<control_type>, 1, ...)");
        }

        std::vector<const Symbol*> targets;
        targets.reserve(args.size() - std::min(first, args.size()));
        for (size_t k = first; k < args.size(); ++k) {
            const auto* as = args[k]->as_if<slang::ast::ArbitrarySymbolExpression>();
            if (as == nullptr) {
                fail("'" + std::string(name) + "' trailing arguments must name a scope or an assertion");
            }
            targets.push_back(as->symbol.get());
        }

        if ((atype & 1) == 0) {
            // Every type this task selects is one the guards above already
            // proved absent from the design, so it names no assertion. Not a
            // silent drop: there is nothing here to control.
            return;
        }
        if (!assert_control_used_) {
            // Collect decides whether any control state exists, and it reaches a
            // task only through a procedural block or a call it can resolve
            // statically. One arriving here unannounced was reached some other
            // way, and there is nothing allocated for it to write.
            // TODO: assertion control from a class method reached only through a
            // virtual dispatch, or from any body scan_assert_control cannot
            // follow a call into.
            fail("'" + std::string(name) +
                 "' in this position is not supported: the control state of its target assertions is allocated "
                 "from the declaration walk, which never reached this call");
        }

        const ir::SourceLoc l = loc(call);
        for (const AssertSite& site : sites_) {
            if ((directive_bit(site.kind) & dtype) == 0) {
                continue;
            }
            // An empty list is the whole design (LRM 20.12: `$assertcontrol(OFF)`
            // uses the default values of every other argument), and then `levels`
            // has no scope to count from and does not apply.
            if (!targets.empty() && !targets_cover(site, targets, levels)) {
                continue;
            }
            emit_control_write(site.ctl, static_cast<AssertCtl>(code), b, l);
        }
    }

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
    void lower_concurrent_assertion(const slang::ast::ConcurrentAssertionStatement& a, ir::Builder&) {
        using AK  = slang::ast::AssertionKind;
        using AEK = slang::ast::AssertionExprKind;

        ir::AssertionKind kind;
        switch (a.assertionKind) {
            case AK::Assert:
                kind = ir::AssertionKind::Assert;
                break;
            case AK::Assume:
                kind = ir::AssertionKind::Assume;
                break;
            case AK::CoverProperty:
            case AK::CoverSequence:
                kind = ir::AssertionKind::Cover;
                break;
            case AK::Restrict:
                // Accepted, lowered, and then deliberately silent. `restrict`
                // constrains the input space a FORMAL tool may explore; LRM 16.12
                // gives it no simulation verdict at all, and slang enforces that
                // by rejecting an action block on one. Lowering it anyway is not
                // pointless: the property is bound, its roots are sampled, and a
                // shape libsva cannot handle is still refused here rather than
                // waved through. What emit_monitor then skips is the verdict, the
                // report and the action pend -- see the switch there.
                kind = ir::AssertionKind::Restrict;
                break;
            default:
                // `expect` by elimination: slang's AssertionKind has six members
                // and the five above are handled.
                // TODO: `expect` (LRM 16.17) suspends the enclosing process until
                // the property completes, so it needs a blocking wait driven from
                // the reactive region set -- a scheduler change rather than a
                // lowering one.
                fail("concurrent expect is not supported");
        }
        // `cover sequence` counts every MATCH of the sequence where `cover
        // property` counts the attempts that succeeded (LRM 16.12.6). Same
        // automaton, same SVA_COVER to libsva, so the distinction is carried
        // beside the kind and read only by the tally.
        const bool cover_matches = a.assertionKind == AK::CoverSequence;

        // Action blocks run in the Reactive region (LRM 4.4.2.6). The monitor
        // itself is an Observed process, and LRM 4.4.2.5 is explicit that a
        // property evaluated in Observed schedules its pass/fail code into
        // Reactive -- so each action becomes a zero-formal task that the verdict
        // pends (build_action_body / emit_action_pends). The trailing `;` of an
        // action-less assertion binds as an Empty statement rather than as
        // nothing, so an empty action is no action -- slang draws the same
        // distinction in its own `restrict` check.
        const auto is_action = [](const Statement* action) {
            return action != nullptr && action->kind != StatementKind::Empty;
        };
        const AssertionActions actions{ .pass = is_action(a.ifTrue) ? a.ifTrue : nullptr,
                                        .fail = is_action(a.ifFalse) ? a.ifFalse : nullptr };
        if (actions.pass != nullptr) {
            require_reactive_safe(*actions.pass);
        }
        if (actions.fail != nullptr) {
            require_reactive_safe(*actions.fail);
        }

        // Resolve the clocking event, in the order LRM 16.13/16.14.6 imply. An
        // explicit event at the top of the assertion wins. Failing that, one
        // written inside the property or sequence body flows out to the whole
        // assertion (16.13.1; see body_clock). Failing both, it is inferred from
        // the enclosing procedure (16.14.6): the analysis pass already decided
        // WHICH event control that is, and inferred_clocks_ carries that verdict
        // as a syntax node. Turning it back into a TimingControl is done here
        // rather than there, against `proc_timing_` -- the event control of the
        // procedure this Lowerer is lowering right now -- because the analysis
        // sees one instance body per group of duplicates and its AST would name
        // the wrong instance's clock signal (see InferredClockMap).
        //
        // Once resolved, an inferred or hoisted clock is a TimingControl exactly
        // like an explicit one, so everything below is unchanged by where it came
        // from. The one thing that is not: a clock hoisted out of the body leaves
        // its ClockingAssertionExpr in place, so sva::lower is told which event
        // became the assertion's and skips exactly that one.
        const slang::ast::AssertionExpr* body                   = &a.propertySpec;
        const TimingControl*             clocking               = nullptr;
        bool                             inference_untranslated = false;
        if (body->kind == AEK::Clocking) {
            const auto& wrapper = body->as<slang::ast::ClockingAssertionExpr>();
            clocking            = &wrapper.clocking;
            body                = &wrapper.expr;
        } else if ((clocking = body_clock(*body)) == nullptr && inferred_clocks_ != nullptr && a.syntax != nullptr) {
            const auto it = inferred_clocks_->find(a.syntax);
            if (it != inferred_clocks_->end() && it->second != nullptr) {
                clocking               = local_event_with_syntax(proc_timing_, it->second);
                inference_untranslated = clocking == nullptr;
            }
        }
        if (clocking == nullptr && inference_untranslated) {
            // slang inferred a clock that is not one of the events this procedure
            // waits on: a `default clocking` block, a `$inferred_clock` expansion,
            // or an event control buried in the body rather than leading it. Each
            // needs its own resolution path, and picking the procedure's event
            // control anyway would silently clock the assertion on the wrong edge.
            // TODO: default/global clocking (LRM 14.12) as an inferred assertion
            // clock; it is blocked behind clocking-block support generally.
            fail("the clocking event inferred for this assertion is not one the "
                 "enclosing procedure waits on");
        }
        if (clocking == nullptr) {
            // Unreachable for a well-formed design: slang's own analysis rejects
            // an assertion with neither an explicit nor an inferable clock
            // (diag::AssertionNoClock), and lowering never runs on a design that
            // errored. It still fails loudly rather than guessing, because the
            // table is only as complete as the analysis pass that filled it.
            fail("a concurrent assertion needs a clocking event, and none could be "
                 "inferred from its context");
        }
        if (clocking->kind != TimingControlKind::SignalEvent) {
            // TODO: multiclock assertions (LRM 16.13).
            fail("only a single-signal clocking event is supported");
        }
        const auto& event = clocking->as<SignalEventControl>();
        if (event.iffCondition != nullptr) {
            // TODO: `@(posedge clk iff cond)` as an assertion clock.
            fail("an `iff` qualifier on an assertion clock is not supported");
        }
        if (event.edge != slang::ast::EdgeKind::PosEdge && event.edge != slang::ast::EdgeKind::NegEdge) {
            // A level-sensitive or both-edge assertion clock does not delimit
            // cycles the way the automaton assumes.
            // TODO: `edge` and level-sensitive assertion clocks.
            fail("an assertion clock must be a posedge or a negedge");
        }

        // Peel the disable condition. LRM 16.15: it is deliberately NOT sampled,
        // so it is evaluated from live values while every other root reads the
        // sampled shadow.
        //
        // Two places may carry one, and LRM 16.12 makes them mutually exclusive:
        // "Nesting of disable iff clauses, explicitly or through property
        // instantiations, is not allowed". So there is no precedence to define and
        // none is invented here -- an assertion carrying its own clause while the
        // property it instantiates carries another is illegal, slang has already
        // diagnosed it (diag::NestedDisableIff), and clotho refuses the pair
        // rather than picking a winner. A reset condition is not something to
        // guess at, and either choice would be a semantics clotho made up.
        //
        // The declaration's clause is left standing in the tree exactly like a
        // hoisted clock, so sva::lower is told which node became the assertion's
        // reset and steps over that one alone.
        const Expression* disable = nullptr;
        if (body->kind == AEK::DisableIff) {
            const auto& wrapper = body->as<slang::ast::DisableIffAssertionExpr>();
            disable             = &wrapper.condition;
            body                = &wrapper.expr;
        }
        if (const Expression* declared = body_disable(*body); declared != nullptr) {
            if (disable != nullptr) {
                fail("an assertion and the named property it instantiates cannot both carry a "
                     "`disable iff`");
            }
            disable = declared;
        }

        const sva::Request request{
            .property = body,
            .disable  = disable,
            .clock    = clocking,
            .kind     = kind,
        };
        sva::Result lowered = sva::lower(request);
        if (!lowered.ok) {
            // A libsva rejection is a property of the source, so it is reported
            // against the offending sub-expression when one is named.
            slang::SourceRange where = a.sourceRange;
            if (lowered.blame != nullptr && lowered.blame->syntax != nullptr) {
                where = lowered.blame->syntax->sourceRange();
            }
            cur_range_ = where;
            fail(std::move(lowered.error));
        }

        ir::AssertionMonitor& monitor = lowered.monitor;
        monitor.clock                 = event_signal(event.expr);
        monitor.edge   = event.edge == slang::ast::EdgeKind::PosEdge ? ir::Edge::Positive : ir::Edge::Negative;
        monitor.span   = to_source_span(a.sourceRange);
        monitor.banner = banner_at(a.sourceRange.start());
        // Not round-tripped through libsva, which has one cover kind: the tally
        // is clotho's own choice and this is where the choice is recorded.
        monitor.cover_matches = cover_matches;

        // Shadow every variable the assertion samples, before anything reads one.
        sva_sample_roots(lowered);

        // The step is emitted from here as ordinary IR (see the section below),
        // so `monitor.roots` stays empty: it indexes instructions of a body the
        // monitor would own, and there is none -- the roots are ordinary values
        // inside the process emitted here.
        emit_monitor(lowered, monitor, static_cast<uint32_t>(module_.monitors.size()), actions, control_for(a));
        module_.monitors.push_back(std::move(monitor));
    }

    // The action blocks of one concurrent assertion (LRM 16.14), as slang
    // statements. Either may be absent. An absent fail action still reports: the
    // default failure message is the implicit fail action, so it takes the same
    // Reactive-region path rather than being emitted inline in the monitor.
    struct AssertionActions {
        const Statement* pass = nullptr;
        const Statement* fail = nullptr;
    };

    // An action block is pended into the Reactive region as a thunk (LRM 4.4.2.5)
    // and the drain resumes it exactly once. That makes zero-time-ness a
    // correctness requirement rather than a style rule: anything that suspends
    // would resume through a wake path that pushes onto the Active ring. Two
    // suspension-free cases the region set does handle are allowed through -- a
    // nonblocking assignment, which commits in Re-NBA (LRM 4.4.2.8), and a bare
    // `#0`, which LRM 4.4.2.7 parks in Re-Inactive and promotes back into
    // Reactive at the same instant.
    //
    // Whitelisted, not blacklisted. A statement kind not positively known to be
    // zero-time is refused -- CLAUDE.md forbids silently accepting a construct
    // that is not correctly lowered, and "the walker did not recognize it" is no
    // evidence that it is safe.
    void require_reactive_safe(const Statement& action) {
        ReactiveSafetyChecker checker;
        // Needed to constant-fold a delay amount, to tell `#0` from `#5`.
        checker.scope = scope_;
        action.visit(checker);
        if (!checker.reason.empty()) {
            fail(checker.reason);
        }
    }

    // Lower one action block into a synthetic zero-formal task, the same shape as
    // build_fork_child: a fresh, empty FnCtx, run in the *parent's* scope context
    // (scope_ / prefix_ / time_mul_ unchanged) so the body's references to the
    // enclosing module's signals still resolve. It takes no formals because there
    // is nothing to pass -- the verdict that pends it is the whole input.
    ir::FunctionId build_action_body(const Statement& body, std::string_view name) {
        const ir::FunctionId id = module_.reserve_function();

        FnCtx ctx;
        ctx.name_prefix = std::string(name) + ".";
        ctx.is_task     = true;
        FnCtx* saved    = fn_ctx_;
        fn_ctx_         = &ctx;
        std::vector<std::string_view> saved_blocks;
        saved_blocks.swap(named_blocks_);

        ir::Builder b(module_.pool);
        lower_stmt(body, b);
        const ir::SourceLoc el = loc(body);
        b.ret_void(el);

        module_.set_function(id,
                             ir::Function{ .name        = std::string(name),
                                           .return_type = module_.pool.void_type,
                                           .param_types = {},
                                           .arg_dirs    = {},
                                           .local_types = std::move(ctx.local_types),
                                           .is_task     = true,
                                           .ir          = b.finish() });
        named_blocks_.swap(saved_blocks);
        fn_ctx_ = saved;
        return id;
    }

    // The default failure report, as the same kind of zero-formal task an explicit
    // `else` becomes. An assertion with no action block still has a fail action --
    // this is it -- so both take one path into the Reactive region and the report
    // keeps its LRM 4.4.2.6 ordering against a user-written one.
    //
    // The severity is immediate (defer = 0) where the inline report used to be
    // deferred. Deferring bought glitch suppression (LRM 16.4.2) against a monitor
    // that could step several times in one time slot; an Observed process runs
    // exactly once per slot, so there is no second evaluation left to glitch
    // against, and a deferred report queued from Reactive would be flushing into
    // an Observed queue this slot has already drained.
    ir::FunctionId build_default_fail_body(const ir::AssertionMonitor& mon) {
        const ir::FunctionId id = module_.reserve_function();
        const ir::SourceLoc  l  = mon.span.start;

        ir::Builder b(module_.pool);
        b.severity(static_cast<uint32_t>(ir::Severity::Error), mon.banner, "assertion failed", {}, l, 0);
        b.ret_void(l);

        module_.set_function(id,
                             ir::Function{ .name        = "sva.fail",
                                           .return_type = module_.pool.void_type,
                                           .param_types = {},
                                           .arg_dirs    = {},
                                           .local_types = {},
                                           .is_task     = true,
                                           .ir          = b.finish() });
        return id;
    }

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
        // Which slots hold a live attempt. NOT derivable from `pending != 0`: an
        // attempt seeded into a cycle whose first letter does not hold is empty
        // immediately, and that is a FAILURE rather than an absent attempt.
        // Deriving occupancy from emptiness loses every such failure -- measured,
        // see ../libsva/test/backend.c:405-411.
        ir::Signal occupied{ 0 };
        // Per-attempt grouping (LRM_NOTES.md 40), `attempt_ring_size` bits wide
        // and all absent when that is 0. `tid[s]` is the set of attempts whose
        // antecedent threads sit in trigger state `s`, one bit per live attempt;
        // `oid[k]` is the attempt that seeded obligation slot `k`; `firedid`
        // carries a `|=>` match's attempt over to the cycle it seeds in; `idnow`
        // is the rotating one-hot id the attempt starting this cycle takes.
        std::vector<ir::Signal> tid;
        std::vector<ir::Signal> oid;
        ir::Signal              firedid{ 0 };
        ir::Signal              idnow{ 0 };
        // Attempts every obligation of which has passed so far, still waiting for
        // the attempt to be unable to raise another one. A pass is only the
        // attempt's once nothing of it is left running, and that can be a later
        // cycle than the one its last obligation matched in.
        ir::Signal passing{ 0 };
        // Match tally, for `cover property`.
        ir::Signal covered{ 0 };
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

    // A hidden monitor state signal, powering up to 0. Two-state throughout: a
    // state mask is a set, never a design value, so it has no x/z to carry.
    ir::Signal new_monitor_state(std::string name, ir::Ref type, ir::SourceLoc l) {
        ir::SignalInfo info;
        info.name = prefix_ + std::move(name);
        info.loc  = l;
        info.type = type;
        info.dir  = ir::SignalInfo::Direction::Internal;

        return register_signal(std::move(info));
    }

    ir::Ref mask_type(uint32_t width) {
        return make_int_type(width, /*is_four=*/false, /*is_signed=*/false);
    }

    // `id` indexes the module's monitor table, so two assertions in one instance
    // get distinct names. `ctl` is the assertion's LRM 20.12 control state,
    // already allocated before this pass began (see alloc_assert_control), or
    // null in a design that controls nothing.
    MonitorState alloc_monitor_state(const ir::AssertionMonitor& mon, uint32_t id, const MonitorControl* ctl) {
        const std::string   base = "sva." + std::to_string(id) + ".";
        const ir::SourceLoc l    = mon.span.start;

        MonitorState st;
        st.ctl = ctl;
        if (mon.has_trigger) {
            st.trigger = new_monitor_state(base + "trig", mask_type(mon.trigger.state_count), l);
            st.fired   = new_monitor_state(base + "fired", mask_type(1), l);
        }
        st.pending.reserve(mon.depth);
        for (uint32_t k = 0; k < mon.depth; ++k) {
            st.pending.push_back(
              new_monitor_state(base + "pend" + std::to_string(k), mask_type(mon.obligation.state_count), l));
        }
        st.occupied = new_monitor_state(base + "occ", mask_type(mon.depth), l);

        // The attempt-id ring, only when the antecedent can match twice in one
        // attempt and its longest match is bounded (attempt_ring_size).
        if (const uint32_t ring = attempt_ring_size(mon); ring != 0) {
            st.tid.reserve(mon.trigger.state_count);
            for (uint32_t s = 0; s < mon.trigger.state_count; ++s) {
                st.tid.push_back(new_monitor_state(base + "tid" + std::to_string(s), mask_type(ring), l));
            }
            st.oid.reserve(mon.depth);
            for (uint32_t k = 0; k < mon.depth; ++k) {
                st.oid.push_back(new_monitor_state(base + "oid" + std::to_string(k), mask_type(ring), l));
            }
            st.firedid = new_monitor_state(base + "fid", mask_type(ring), l);
            st.idnow   = new_monitor_state(base + "idn", mask_type(ring), l);
            st.passing = new_monitor_state(base + "pass", mask_type(ring), l);
        }
        if (mon.kind == ir::AssertionKind::Cover) {
            // Unsigned: a tally is never negative, and widening the 1-bit match
            // flag into a signed target would sign-extend it to -1 (a Resize takes
            // its signedness from the target type).
            st.covered = new_monitor_state(base + "cov", mask_type(32), l);
        }
        st.abort_seen.resize(mon.aborts.size());
        for (uint32_t i = 0; i < mon.aborts.size(); ++i) {
            // A `sync_` abort reads the Preponed sample at the edge and has
            // nothing to remember between ticks, so it gets no latch.
            if (!mon.aborts[i].sampled) {
                st.abort_seen[i] = new_monitor_state(base + "abrt" + std::to_string(i), mask_type(1), l);
            }
        }
        st.clkprev = new_monitor_state(base + "clk", mask_type(1), l);

        return st;
    }

    static bool row_is_zero(std::span<const uint64_t> row) {
        for (const uint64_t word : row) {
            if (word != 0) {
                return false;
            }
        }

        return true;
    }

    // Row `index` of a `words`-per-row bit-set table.
    static std::span<const uint64_t> table_row(const std::vector<uint64_t>& table, uint32_t index, uint32_t words) {
        return { table.data() + static_cast<size_t>(index) * words, words };
    }

    // Whether two bit-set rows share a member.
    static bool rows_intersect(std::span<const uint64_t> a, std::span<const uint64_t> b) {
        for (size_t w = 0; w < a.size() && w < b.size(); ++w) {
            if ((a[w] & b[w]) != 0) {
                return true;
            }
        }

        return false;
    }

    // The longest match of an automaton in cycles, or nullopt when it has none.
    // A Glushkov automaton has one state per letter occurrence and no epsilon
    // edges, so a match of length n visits exactly n states: the longest match is
    // the longest first -> last path, and a cycle on the way to a `last` state
    // means a match can end arbitrarily late (`b[=2]`, `a ##[1:$] b`).
    //
    // Relaxation rather than a DFS: `best[s]` is the longest path from `s` to a
    // last state, and a round that still improves after `state_count` of them can
    // only be walking a cycle. libsva caps state counts, so the cubic worst case
    // never bites.
    static std::optional<uint32_t> automaton_max_length(const ir::AssertionAutomaton& au) {
        const uint32_t n      = au.state_count;
        const auto     in_row = [](std::span<const uint64_t> row, uint32_t s) {
            return s / 64 < row.size() && (row[s / 64] & (uint64_t{ 1 } << (s % 64))) != 0;
        };

        std::vector<uint32_t> best(n, 0); // 0 = cannot reach a last state at all
        for (uint32_t round = 0; round <= n; ++round) {
            bool changed = false;
            for (uint32_t s = 0; s < n; ++s) {
                uint32_t                        cand = in_row(au.last, s) ? 1 : 0;
                const std::span<const uint64_t> row  = table_row(au.follow, s, au.words);
                for (uint32_t t = 0; t < n; ++t) {
                    if (in_row(row, t) && best[t] != 0) {
                        cand = std::max(cand, best[t] + 1);
                    }
                }
                if (cand > best[s]) {
                    best[s] = cand;
                    changed = true;
                }
            }
            if (!changed) {
                break;
            }
            if (round == n) {
                return std::nullopt; // still growing after n rounds: a cycle
            }
        }

        uint32_t longest = 0;
        for (uint32_t s = 0; s < n; ++s) {
            if (in_row(au.first, s)) {
                longest = std::max(longest, best[s]);
            }
        }

        return longest;
    }

    // Width of the attempt-id ring, or 0 when the monitor needs no per-attempt
    // grouping because every obligation is already an attempt of its own.
    //
    // LRM 16.12.1 starts an attempt every tick, and a ranged antecedent can match
    // more than once within ONE attempt, each match seeding its own obligation.
    // Both oracles give such an attempt a SINGLE verdict (LRM_NOTES.md 40): it
    // fails at its first failing obligation and passes only once every one of them
    // has passed. Telling those obligations apart needs the attempt behind them,
    // so every antecedent thread carries a one-hot attempt id.
    //
    // Two shapes need none of it, and both keep exactly the pre-existing state and
    // code. Without a trigger an attempt seeds one obligation and no more. With a
    // single-cycle antecedent (longest match 1) a thread dies in the cycle it
    // matches, so an attempt cannot match twice -- `req |=> ack`, the common
    // shape.
    //
    // TODO: an antecedent whose longest match is UNBOUNDED (`b[=2]`, `b[->2]`,
    // `a ##[1:$] b`) cannot size the ring, so its attempts stay ungrouped and it
    // keeps reporting per obligation -- LRM_NOTES.md 40's residue. Closing it
    // needs the trigger tracked per attempt over a dynamic thread list rather than
    // a fixed ring, which is the same wall libsva records in the
    // `UnsupportedAbortScope` TODO (../libsva/src/Glushkov.zig).
    static uint32_t attempt_ring_size(const ir::AssertionMonitor& mon) {
        if (!mon.has_trigger) {
            return 0;
        }
        const std::optional<uint32_t> reach = automaton_max_length(mon.trigger);
        if (!reach.has_value() || *reach <= 1) {
            return 0;
        }

        // An attempt is finished at most `reach + depth` cycles after it starts:
        // its last antecedent match ends by cycle `reach - 1`, `|=>` seeds one
        // cycle after that, and the obligation resolves within `depth`. One more
        // than that never hands a live attempt's id to a new one.
        return *reach + mon.depth + 1;
    }

    // Whether this root is evaluated from LIVE values rather than from the
    // Preponed shadows. Two things read live, and they are the same mechanism at
    // two scopes: the `disable iff` condition, which LRM 16.15 deliberately does
    // not sample, and the condition of an asynchronous abort, which LRM 16.12.7
    // evaluates "at the granularity of the simulation time step like disable
    // iff". The `sync_` abort forms sample like everything else.
    static bool root_reads_live(const ir::AssertionMonitor& mon, uint32_t root) {
        if (root == mon.reset_root) {
            return true;
        }
        for (const ir::AssertionAbort& abort : mon.aborts) {
            if (!abort.sampled && abort.root == root) {
                return true;
            }
        }

        return false;
    }

    // The obligation states from which the abort's scope is one step away, as a
    // compile-time row. libsva's reference arms an abort for an attempt when
    // advancing that attempt's live set with every guard satisfied would land
    // inside the abort's mask (../libsva/test/backend.c:194-204) -- the states it
    // COULD reach, not the ones it ends up in, because an abort covers both the
    // cycle its subtree is entered in and the cycle its last thread dies in, and
    // the live set has the subtree empty in both.
    //
    // That test transposes: `advance(cur, ~0)` is just the union of the follow
    // rows of `cur`'s members, so it meets the mask exactly when `cur` holds some
    // state whose follow row does -- one AND against a constant instead of a
    // whole advance per attempt.
    static std::vector<uint64_t> abort_arming_row(const ir::AssertionAutomaton& au, const ir::AssertionAbort& abort) {
        std::vector<uint64_t> row(au.words, 0);
        for (uint32_t s = 0; s < au.state_count; ++s) {
            if (rows_intersect(table_row(au.follow, s, au.words), abort.mask)) {
                row[s / 64] |= uint64_t{ 1 } << (s % 64);
            }
        }

        return row;
    }

    // One bit-set row as a single `bit [states-1:0]` constant. The tables arrive
    // as 64-bit words because that is libsva's C transport; an clotho value is
    // arbitrary-precision, so the row is one constant and never a word array.
    ir::Ref mask_const(std::span<const uint64_t> row, uint32_t states) {
        const ir::Ref ty = mask_type(states);
        if (states <= 64) {
            return module_.pool.put_int(ty, row.empty() ? 0 : row[0]);
        }
        // Two-state, so one plane, and both sides are little-endian words.
        std::vector<uint8_t> bytes(ir::plane_bytes(states), 0);
        std::memcpy(bytes.data(), row.data(), std::min<size_t>(bytes.size(), row.size() * sizeof(uint64_t)));

        return module_.pool.put_value(ty, bytes);
    }

    ir::Index zero_mask(uint32_t width, ir::Builder& b, ir::SourceLoc l) {
        return b.constant(mask_const({}, width), l);
    }

    ir::Index slot_mask(uint32_t bit, uint32_t width, ir::Builder& b, ir::SourceLoc l) {
        std::vector<uint64_t> row((width + 63) / 64, 0);
        row[bit / 64] = uint64_t{ 1 } << (bit % 64);

        return b.constant(mask_const(row, width), l);
    }

    ir::Index load_signal(ir::Signal sig, ir::Builder& b, ir::SourceLoc l) {
        return b.unary(ir::Inst::Tag::Load, b.signal(sig, l), l);
    }

    // Complement of a definite 2-state bit. Not Lnot: these bits are already
    // collapsed to 0/1, so there is no unknown left for Lnot to propagate.
    ir::Index bit_not(ir::Index v, ir::Builder& b, ir::SourceLoc l) {
        return b.binary(ir::Inst::Tag::Bxor, v, true_const(b, l), l);
    }

    // `mask != 0`, as a definite bit.
    ir::Index mask_any(ir::Index mask, ir::Builder& b, ir::SourceLoc l) {
        return b.unary(ir::Inst::Tag::RedOr, mask, l);
    }

    // Bit `bit` of a `width`-bit two-state mask, as a definite 1-bit value. Tested
    // rather than selected: Inst::Tag::BitSelect addresses storage and needs an
    // lvalue base, and every mask here is a computed value.
    ir::Index mask_bit(ir::Index mask, uint32_t bit, uint32_t width, ir::Builder& b, ir::SourceLoc l) {
        return mask_any(b.binary(ir::Inst::Tag::Band, mask, slot_mask(bit, width, b, l), l), b, l);
    }

    // A `width`-bit unsigned constant. Only ever used for small shift amounts, so
    // the low word is the whole value.
    ir::Index int_const(uint64_t v, uint32_t width, ir::Builder& b, ir::SourceLoc l) {
        const std::array<uint64_t, 1> row{ v };

        return b.constant(mask_const(row, width), l);
    }

    // One step of the one-hot attempt-id ring: rotate left by one, so the bit
    // walking off the top comes back in at the bottom.
    ir::Index rotl1(ir::Index v, uint32_t width, ir::Builder& b, ir::SourceLoc l) {
        const ir::Index up   = b.binary(ir::Inst::Tag::Sll, v, int_const(1, width, b, l), l);
        const ir::Index over = b.binary(ir::Inst::Tag::Srl, v, int_const(width - 1, width, b, l), l);

        return b.binary(ir::Inst::Tag::Bor, up, over, l);
    }

    // Store `value`, or hold, or reset. Three outcomes rather than two, because
    // the monitor runs every time slot now that it lives in Observed: no clocking
    // edge is not a cycle at all, so the state keeps what it holds; an edge with
    // the assertion disabled is LRM 16.15's reset (emitted_step's early return);
    // an edge with it enabled is the step. Selects rather than branches, so the
    // step stays straight-line.
    //
    // `active` already has the edge folded into it, so whenever the outer select
    // takes `value` the inner one is testing the enable alone.
    void store_gated(ir::Signal    sig,
                     ir::Index     value,
                     ir::Index     active,
                     ir::Index     edge,
                     uint32_t      width,
                     ir::Builder&  b,
                     ir::SourceLoc l) {
        b.binary(ir::Inst::Tag::Store,
                 b.signal(sig, l),
                 b.select(edge, b.select(active, value, zero_mask(width, b, l), l), load_signal(sig, b, l), l),
                 l);
    }

    // `advance`, transposed. libsva walks the live states and ORs in each one's
    // follow row; there is no run-time state set here, so this folds over every
    // state instead and selects that state's constant row by its own liveness
    // bit. A state with no successors contributes nothing and drops out at
    // compile time. See concurrent-assertions.md 7.2.
    ir::Index automaton_advance(const ir::AssertionAutomaton& au,
                                ir::Index                     current,
                                ir::Index                     satisfied,
                                ir::Builder&                  b,
                                ir::SourceLoc                 l) {
        const uint32_t  states = au.state_count;
        const ir::Index zero   = zero_mask(states, b, l);

        ir::Index next = zero;
        bool      any  = false;
        for (uint32_t s = 0; s < states; ++s) {
            const std::span<const uint64_t> row = table_row(au.follow, s, au.words);
            if (row_is_zero(row)) {
                continue;
            }
            const ir::Index taken =
              b.select(mask_bit(current, s, states, b, l), b.constant(mask_const(row, states), l), zero, l);
            next = any ? b.binary(ir::Inst::Tag::Bor, next, taken, l) : taken;
            any  = true;
        }

        return b.binary(ir::Inst::Tag::Band, next, satisfied, l);
    }

    // `satisfy`: the states whose guard holds under this cycle's root valuation.
    // Folds over guards rather than gathering per state -- that is what
    // guard_states is for. A cube is a compile-time literal list, so a guard's
    // contribution is a constant mask selected by a chain of ANDs over the root
    // bits. The reserved unsatisfiable cube carries no surviving state, so its
    // mask is zero and it folds away here along with every other unused guard.
    ir::Index automaton_satisfy(const ir::AssertionMonitor&   mon,
                                const ir::AssertionAutomaton& au,
                                std::span<const ir::Index>    roots,
                                ir::Builder&                  b,
                                ir::SourceLoc                 l) {
        const uint32_t  states = au.state_count;
        const ir::Index zero   = zero_mask(states, b, l);

        ir::Index sat = zero;
        bool      any = false;
        for (uint32_t g = 0; g < mon.cubes.size(); ++g) {
            const std::span<const uint64_t> row = table_row(au.guard_states, g, au.words);
            if (row_is_zero(row)) {
                continue;
            }
            const ir::Index          carriers = b.constant(mask_const(row, states), l);
            const ir::AssertionCube& cube     = mon.cubes[g];

            ir::Index holds{};
            bool      conjoined = false;
            for (uint32_t i = 0; i < cube.len; ++i) {
                const ir::AssertionLiteral& lit = mon.literals[cube.start + i];
                ir::Index                   bit = roots[lit.root];
                if (lit.negated) {
                    bit = bit_not(bit, b, l);
                }
                holds     = conjoined ? b.binary(ir::Inst::Tag::Band, holds, bit, l) : bit;
                conjoined = true;
            }
            // The empty cube is `true`, so its carriers are satisfied outright.
            const ir::Index add = conjoined ? b.select(holds, carriers, zero, l) : carriers;
            sat                 = any ? b.binary(ir::Inst::Tag::Bor, sat, add, l) : add;
            any                 = true;
        }

        return sat;
    }

    // Redirects assertion-expression operands to their Preponed shadows for the
    // extent of one atom. Scoped rather than a bare flag because lower_predicate
    // can fail() out of the middle of an expression.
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
            ir::Signal live{};
            // The $past gating expression deciding which ticks this ring advances
            // on (LRM 16.9.3), or null for the ungated ring. Part of the ring's
            // identity rather than a decoration on it: $past(v) and $past(v, 1, g)
            // count different ticks, so one ring per variable could answer at most
            // one of them.
            const Expression* gate = nullptr;
            // `gate` as a definite bit, evaluated once where the ring is created
            // and read again by the shift at the end of the body. Left zero and
            // unread on an ungated ring.
            ir::Index               gate_value{};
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
    };

    // Publishes the monitor's rings for the extent of its root evaluation. Scoped
    // for the same reason SampledScope is: eval_atom can fail() out of the middle
    // of an expression.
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

    // The sampled value functions of LRM 16.9.3. $past is the primitive; every
    // other one is a ring entry plus a comparison.
    static bool is_sampled_value_fn(std::string_view name) {
        return name == "$past" || name == "$sampled" || name == "$rose" || name == "$fell" || name == "$stable" ||
               name == "$changed";
    }

    ir::Signal sva_history_slot(ir::Signal live, const Expression* gate, uint32_t n, ir::Builder& b) {
        SvaHistory& hist = *sva_history_;

        size_t at = hist.rings.size();
        for (size_t i = 0; i < hist.rings.size(); i++) {
            if (hist.rings[i].live == live && hist.rings[i].gate == gate) {
                at = i;
                break;
            }
        }
        if (at == hist.rings.size()) {
            // Evaluated BEFORE the ring is appended, and `at` taken after: a gate
            // is an ordinary assertion boolean and may hold a $past of its own, so
            // evaluating one can append rings, and a half-built entry is exactly
            // what that growth would move.
            const ir::Index gate_value =
              gate != nullptr ? eval_atom(sva::Atom{ .expr = gate }, true, b) : ir::Index{};
            at = hist.rings.size();
            hist.rings.push_back(SvaHistory::Ring{ .live = live, .gate = gate, .gate_value = gate_value });
        }
        std::vector<ir::Signal>& entries = hist.rings[at].entries;

        while (entries.size() < n) {
            // Re-read the live info every round: register_signal can reallocate
            // the signal table, so a reference hoisted out of the loop would
            // dangle after the first entry.
            //
            // A gated ring is a second one over the same variable, so its name
            // carries which; an ungated ring keeps the name every monitor without
            // a gate already emits.
            ir::SignalInfo info;
            info.name = hist.base + "past." + module_.signal(live).name +
                        (gate != nullptr ? ".gate" + std::to_string(at) : std::string()) + "." +
                        std::to_string(entries.size());
            info.loc  = hist.loc;
            info.type = module_.signal(live).type;
            const ir::Signal entry = register_signal(std::move(info));
            entries.push_back(entry);
            sva_history_seeds_.emplace_back(live, entry);
        }

        return entries[n - 1];
    }

    // Store when `when` holds, hold otherwise. store_gated's sibling for state
    // that must survive `disable iff` rather than be reset by it.
    void store_when(ir::Signal sig, ir::Index value, ir::Index when, ir::Builder& b, ir::SourceLoc l) {
        b.binary(ir::Inst::Tag::Store, b.signal(sig, l), b.select(when, value, load_signal(sig, b, l), l), l);
    }

    // Advance every ring by one clock tick. Emitted at the very END of the monitor
    // body, and that placement is the whole correctness argument:
    //
    //  * The roots above have ALREADY READ the rings, so every read this cycle saw
    //    the PRE-shift contents -- $past(v) is the shadow from the previous tick,
    //    not this one. Shifting before evaluation would make ring[0] this tick's
    //    own shadow and leave every function here off by exactly one tick.
    //  * Within the shift, entries are copied in DESCENDING order so each is read
    //    before it is overwritten; stores in a process body are blocking, so an
    //    ascending copy would smear ring[0] through the whole ring.
    //
    // Gated on `edge` alone and deliberately NOT on `active`: LRM 16.9.3 counts
    // "the most recent strictly prior time step in which the clocking event
    // occurred", which a `disable iff` does not stop -- the same reason the
    // clkprev store is ungated. A time step with no clocking edge holds every
    // entry unchanged, and THAT is what makes this history per tick rather than
    // per time step.
    //
    // A ring carrying a $past gating expression advances on a SUBSET of those
    // ticks, because 16.9.3 counts the prior steps in which `ev iff gate` occurred
    // rather than the ones in which `ev` did. The gate therefore narrows the
    // condition that ring's stores select on and touches nothing else: the read
    // side is unchanged, and an entry the gate holds back keeps the value it
    // already had. Folded into the select rather than branched around, so the step
    // stays straight-line like the rest of it.
    void emit_history_shift(const SvaHistory& hist, ir::Index edge, ir::Builder& b, ir::SourceLoc l) {
        for (const SvaHistory::Ring& ring : hist.rings) {
            const ir::Index tick =
              ring.gate != nullptr ? b.binary(ir::Inst::Tag::Band, edge, ring.gate_value, l) : edge;
            for (size_t k = ring.entries.size(); k-- > 1;) {
                store_when(ring.entries[k], load_signal(ring.entries[k - 1], b, l), tick, b, l);
            }
            store_when(ring.entries[0], load_signal(sva_shadow_of(ring.live), b, l), tick, b, l);
        }
    }

    // "Definitely 1" / "definitely 0" of a value, each as a definite bit. A
    // 4-state -> 2-state resize is LRM 6.3.1's collapse (x/z drop to 0), so it
    // answers "definitely 1"; SystemVerilog's `!` is true only when every bit is
    // definitely 0, so the same collapse over Lnot answers "definitely 0".
    ir::Index def_one(ir::Index v, ir::Builder& b, ir::SourceLoc l) {
        return b.resize(v, module_.pool.bit_type, l);
    }
    ir::Index def_zero(ir::Index v, ir::Builder& b, ir::SourceLoc l) {
        return b.resize(b.unary(ir::Inst::Tag::Lnot, v, l), module_.pool.bit_type, l);
    }

    // $rose / $fell (LRM 16.9.3): did the bit move UP (resp. DOWN) the 4-state
    // edge order 0 < x/z < 1? Not a plain 0 -> 1 test -- x -> 1 IS a rise -- and
    // this is the same lattice the backend applies to @(posedge) in
    // emit_edge_facts (src/ir/LlvmBackend.cpp), reused rather than reinvented so
    // that an assertion edge and a procedural edge can never disagree.
    //
    // emit_edge_facts computes a rise as `!old_must && new_may && (!old_may ||
    // new_must)` over the must/may planes. With must = "definitely 1" and !may =
    // "definitely 0" that is exactly the form below, and the fall case is its
    // mirror image with the two ends of the order swapped.
    ir::Index edge_step(ir::Index old_v, ir::Index new_v, bool rising, ir::Builder& b, ir::SourceLoc l) {
        // `hi` is the end of the order being moved TOWARDS, `lo` the one moved
        // away from: a rise travels towards 1, a fall towards 0.
        const auto hi = [&](ir::Index v) { return rising ? def_one(v, b, l) : def_zero(v, b, l); };
        const auto lo = [&](ir::Index v) { return rising ? def_zero(v, b, l) : def_one(v, b, l); };

        // Moved iff the old value was not already at the far end, the new one is
        // not at the near end, and at least one of the two is definite -- that
        // last conjunct is what excludes x -> x, the only remaining pair whose
        // endpoints are indistinguishable.
        return b.binary(ir::Inst::Tag::Band,
                        b.binary(ir::Inst::Tag::Band, bit_not(hi(old_v), b, l), bit_not(lo(new_v), b, l), l),
                        b.binary(ir::Inst::Tag::Bor, lo(old_v), hi(new_v), l),
                        l);
    }

    // One sampled value function (LRM 16.9.3). All six read SAMPLED values, so
    // every one is built from the Preponed shadow and the per-tick history ring
    // and none of them touches live state.
    ir::Index lower_sampled_value(std::string_view name, const CallExpression& call, ir::Builder& b, ir::SourceLoc l) {
        if (sva_history_ == nullptr) {
            // LRM 16.9.3 also allows these in some procedural contexts, but
            // nothing samples there: with no clocking event there is no tick for
            // history to advance on, and no shadow to compare against.
            // TODO: sampled value functions outside a concurrent assertion, which
            // need a clock from `default clocking` (LRM 14.12) and a sampling
            // process keyed to it.
            fail(std::string(name) + " is only supported inside a concurrent assertion expression");
        }
        if (!sva_sampled_) {
            // The unsampled roots are the `disable iff` condition, which LRM 16.15
            // deliberately evaluates from live values, and an asynchronous abort's
            // condition, which LRM 16.12.7 puts on the same footing -- so there is
            // no sampled value underneath either for these to be built from.
            // TODO: sampled value functions in a `disable iff` or asynchronous
            // `accept_on` / `reject_on` condition.
            fail(std::string(name) + " is not supported in a `disable iff` or asynchronous `accept_on` / "
                                     "`reject_on` condition, which are evaluated from live values");
        }

        const auto args = call.arguments();

        // slang has already checked the argument counts and that a clocking
        // argument sits in the one position each function allows
        // (NonConstFuncs.cpp), so what is left here is refusing the shapes clotho
        // cannot honour yet.
        const bool   is_past   = name == "$past";
        const size_t clock_arg = is_past ? 3 : 1;
        if (args.size() > clock_arg && args[clock_arg]->kind == ExpressionKind::ClockingEvent) {
            // An explicit clocking argument gives the function its own tick
            // stream, independent of the assertion's: a second ring shifted by a
            // second edge, in a process that does not exist.
            // TODO: an explicit clocking argument on a sampled value function.
            fail("an explicit clocking argument on " + std::string(name) + " is not supported");
        }

        uint32_t          ticks = 1;
        const Expression* gate  = nullptr;
        if (is_past) {
            if (args.size() > 2 && args[2]->kind != ExpressionKind::EmptyArgument) {
                // LRM 16.9.3 reads $past(v, n, g) at "the kth strictly prior time
                // step in which the event ev iff g occurred", so the gate does not
                // pick a value out of the history -- it decides which ticks the
                // history counts at all. Carried down to the ring rather than
                // applied here, because it is the SHIFT that has to skip a tick.
                gate = args[2];
            }
            if (args.size() > 1 && args[1]->kind != ExpressionKind::EmptyArgument) {
                const std::optional<int32_t> n = try_const_int(*args[1]);
                if (!n.has_value() || *n < 1) {
                    // The ring is sized at compile time, so the tick count has to
                    // be one too. slang diagnoses a constant below 1 on its own;
                    // the non-constant case it leaves alone, and this catches both.
                    fail("the number of ticks on $past must be a positive constant");
                }
                ticks = static_cast<uint32_t>(*n);
            }
        }

        // The operand has to be a plain variable. Sampling is keyed by variable --
        // LRM 16.6 captures operands, not expressions -- so the shadow and the ring
        // are both per-signal, and an expression has nothing to hang history on.
        // The width guard is what makes the unwrap safe: only a width-preserving
        // wrapper leaves the shadow's value interchangeable with the call's.
        const Expression& operand = unwrap_conversions(*args[0]);
        const bool        plain =
          operand.kind == ExpressionKind::NamedValue &&
          operand.type->getCanonicalType().getBitWidth() == args[0]->type->getCanonicalType().getBitWidth() &&
          operand.as<NamedValueExpression>().symbol.kind != SymbolKind::Parameter &&
          sigmap_.contains(&operand.as<NamedValueExpression>().symbol);
        if (!plain) {
            // TODO: a sampled value function over an expression, which needs a
            // history entry per EXPRESSION, evaluated at the tick it belongs to
            // rather than resolved back to a variable.
            fail(std::string(name) + " is only supported on a plain variable reference");
        }
        const ir::Signal live   = signal_of(operand.as<NamedValueExpression>().symbol);
        const ir::Signal shadow = sva_shadow_of(live);

        // $sampled is the shadow itself: the value this variable had when the
        // current tick was sampled. No history, so deliberately no ring entry --
        // asking for one would deepen a ring that nothing shifts on its behalf.
        if (name == "$sampled") {
            return load_signal(shadow, b, l);
        }
        if (is_past) {
            return load_signal(sva_history_slot(live, gate, ticks, b), b, l);
        }

        // Every value change function compares this tick's sample against the
        // previous tick's, so they all need entry 0 of the ungated ring and
        // nothing deeper: LRM 16.9.3 gives a gating argument to $past alone.
        const ir::Index now  = load_signal(shadow, b, l);
        const ir::Index then = load_signal(sva_history_slot(live, nullptr, 1, b), b, l);

        if (name == "$stable" || name == "$changed") {
            // Case equality over the WHOLE value: LRM 16.9.3 asks whether the
            // sampled value changed, and an x bit that becomes a 1 is a change like
            // any other. `===` is the comparison that sees all four states and
            // still yields a definite bit.
            const ir::Index same = b.binary(ir::Inst::Tag::CaseEq, now, then, l);
            return name == "$stable" ? same : bit_not(same, b, l);
        }

        // $rose / $fell are LSB-only (LRM 16.9.3), so a multi-bit operand is
        // truncated to bit 0 -- as 4-state, because the edge order below needs to
        // tell x apart from 0 and 1.
        return edge_step(
          b.resize(then, module_.pool.logic_type, l), b.resize(now, module_.pool.logic_type, l), name == "$rose", b, l);
    }

    // A call in a sampled assertion expression would read live state: sampling
    // captures the variables an expression names (LRM 16.6), and clotho does not
    // trace a subroutine body to add what that body reads to the shadow set.
    //
    // The sampled value functions are the exception, and not a grudging one: they
    // are DEFINED over sampled values, and lower_sampled_value builds each from the
    // shadow and the history ring without reading live state at all. Their own
    // operand must be a plain variable reference -- rejected there when it is not
    // -- so declining to descend loses no call this would otherwise have caught.
    // TODO: trace called bodies so their reads are sampled too, which is also what
    // LRM 16.6's side-effect-freedom rule needs checking against
    // (concurrent-assertions.md 4).
    //
    // A sequence method reaches here too, and is called out by name: `.triggered`
    // is a call syntactically, but "what it reads would not be sampled" describes
    // nothing about it (concurrent-assertions.md 9.3).
    void reject_unsampled_call(const Expression& expr) {
        struct Finder : ASTVisitor<Finder, VisitFlags::AllGood> {
            bool                  found  = false;
            const CallExpression* method = nullptr;

            void handle(const CallExpression& call) {
                if (call.isSystemCall() && is_sampled_value_fn(call.getSubroutineName())) {
                    return;
                }
                if (method == nullptr && !sequence_method(call).empty()) {
                    method = &call;
                }
                found = true;
            }
        };
        Finder finder;
        expr.visit(finder);
        if (finder.method != nullptr) {
            // TODO: sequence methods (concurrent-assertions.md 9.3). Each needs
            // the named sequence stepped as an automaton of its own, whose match
            // this cycle becomes a root of the property reading it.
            fail("`." + std::string(sequence_method(*finder.method)) + "` on a named sequence is not supported");
        }
        if (finder.found) {
            fail("a function call in a concurrent assertion expression is not "
                 "supported: what it reads would not be sampled");
        }
    }

    // One atom as a definite 1-bit value. LRM 16.6 evaluates an SVA boolean at
    // full width and then interprets it exactly as an `if` condition, so this is
    // lower_predicate plus the unknown-is-false collapse.
    ir::Index eval_atom(const sva::Atom& atom, bool sampled, ir::Builder& b) {
        const ir::SourceLoc l = loc(*atom.expr);
        if (sampled) {
            reject_unsampled_call(*atom.expr);
            if (atom.match != nullptr) {
                reject_unsampled_call(*atom.match);
            }
        }

        ir::Index value{};
        {
            const SampledScope scope(*this, sampled);
            value = atom.match != nullptr ? eval_case_match(atom, b, l) : lower_predicate(*atom.expr, b);
        }
        if (atom.negated) {
            // Negation normal form puts `!` on the leaf, so the atom is the
            // negation of its own expression. Lnot of the reduced bit is exactly
            // SystemVerilog's `!`: true only when every bit is definitely 0, x
            // when the operand is unknown and no bit is definitely 1.
            value = b.unary(ir::Inst::Tag::Lnot, value, l);
        }

        // LRM 16.6: x and z are false. A 4-state -> 2-state resize is that
        // collapse (LRM 6.3.1 drops x/z to 0), and it also makes the bit definite,
        // which every select below needs -- an x condition would bitwise-merge its
        // arms rather than choose one.
        return b.resize(value, module_.pool.bit_type, l);
    }

    // `expr === match` for a `case` property item guard (LRM 16.12.17), which is
    // the one atom shape carrying two expressions instead of one.
    //
    // CaseEq and not Eq because 16.12.17 defers to the 12.5 matching rules, which
    // compare bit for bit and are x/z-sensitive -- the same comparison clotho's
    // own `case` statement lowering picks for CaseStatementCondition::Normal.
    //
    // The widening is clotho's to do: slang binds the case expression and each
    // item label as separate self-determined expressions and inserts no conversion
    // between them (CaseAssertionExpr::fromSyntax), so a label narrower than the
    // selector would otherwise compare short. The rule is common_case_type's --
    // widest operand, 4-state if either is, signed only if both are.
    ir::Index eval_case_match(const sva::Atom& atom, ir::Builder& b, ir::SourceLoc l) {
        const slang::ast::Type& sel   = *atom.expr->type;
        const slang::ast::Type& label = *atom.match->type;
        if (sel.isFloating() || label.isFloating()) {
            // As common_case_type: 12.5 matches with === semantics, which Table
            // 11-1 leaves undefined for reals.
            fail("a case property with a real selector or item label is not supported");
        }
        if (!sel.isIntegral() || !label.isIntegral()) {
            fail("a case property over a non-integral selector or item label is not supported");
        }
        const ir::Ref ty = make_int_type(std::max(sel.getBitWidth(), label.getBitWidth()),
                                         sel.isFourState() || label.isFourState(),
                                         sel.isSigned() && label.isSigned());
        return b.binary(ir::Inst::Tag::CaseEq,
                        b.resize(lower_expr(*atom.expr, b), ty, l),
                        b.resize(lower_expr(*atom.match, b), ty, l),
                        l);
    }

    // One boolean root as a definite 1-bit value, from the flat forest libsva
    // handed back. Operands always point backwards, so a plain recursive walk
    // terminates; a shared subterm costs a second evaluation, never a wrong one.
    ir::Index eval_root(const sva::Result& lowered, uint32_t node, bool sampled, ir::Builder& b, ir::SourceLoc l) {
        using Op                          = sva::Result::RootNode::Op;
        const sva::Result::RootNode& item = lowered.nodes[node];
        switch (item.op) {
            case Op::Const:
                return item.lhs != 0 ? true_const(b, l) : zero_mask(1, b, l);
            case Op::Atom:
                return eval_atom(lowered.atoms[item.lhs], sampled, b);
            case Op::And:
                return b.binary(ir::Inst::Tag::Band,
                                eval_root(lowered, item.lhs, sampled, b, l),
                                eval_root(lowered, item.rhs, sampled, b, l),
                                l);
            case Op::Or:
                return b.binary(ir::Inst::Tag::Bor,
                                eval_root(lowered, item.lhs, sampled, b, l),
                                eval_root(lowered, item.rhs, sampled, b, l),
                                l);
            case Op::Not:
                // Unreachable from clotho's own lowering: an SVA boolean is
                // three-valued, so `!` does not commute with the unknown-is-false
                // collapse and negation is pushed into the atom instead (Sva.cpp's
                // boolean(), concurrent-assertions.md 5.3). Complementing the
                // already-collapsed bit here would make `!a` true under x.
                // TODO: reachable only if libsva ever synthesizes a bnot of its
                // own; that needs the mutually-exclusive atom pair of 5.3.
                fail("internal: a negated assertion boolean reached code generation");
        }
        fail("internal: unknown assertion boolean node");
    }

    // One monitor: the hidden state it owns, plus the process that steps it once
    // per clock edge. The order below is emitted_step's
    // (../libsva/test/backend.c:147-201), which is differential-tested against
    // libsva's own reference. Two things are expressed differently because a code
    // generator has no run-time loop: a reset is a select on every store rather
    // than an early return, and the free-slot search is unrolled.
    void emit_monitor(const sva::Result&          lowered,
                      const ir::AssertionMonitor& mon,
                      uint32_t                    id,
                      const AssertionActions&     act,
                      const MonitorControl*       ctl) {
        // Does this directive say anything? `restrict` is the one that does not,
        // and that is the whole of its simulation semantics: LRM 16.12 defines it
        // as a constraint on the input space a FORMAL tool may explore and gives
        // it no verdict, which is why slang rejects an action block on one. So it
        // is lowered exactly like an assert -- the property is bound, its roots
        // are sampled, and a shape libsva cannot handle is still refused -- and
        // then reports nothing, pends nothing and tallies nothing. This is the one
        // place the subsystem accepts a construct and deliberately does nothing
        // with it; everywhere else that would be the silent drop CLAUDE.md
        // forbids.
        bool verdicts = false;
        switch (mon.kind) {
            case ir::AssertionKind::Assert:
            case ir::AssertionKind::Assume:
                verdicts = true;
                break;
            case ir::AssertionKind::Cover:
            case ir::AssertionKind::Restrict:
                break;
        }
        if (mon.depth == 0 || mon.obligation.state_count == 0 || (mon.has_trigger && mon.trigger.state_count == 0) ||
            mon.reset_root >= lowered.root_index.size()) {
            fail("internal: a concurrent assertion lowered to an empty automaton");
        }

        const MonitorState  st = alloc_monitor_state(mon, id, ctl);
        const ir::SourceLoc l  = mon.span.start;
        ir::Builder         b(module_.pool);

        // The action blocks, as zero-formal tasks the verdicts below pend into the
        // Reactive region. A cover has only a match action (LRM 16.12.6, and slang
        // rejects `cover ... else`); an assert / assume always has a fail action,
        // because with no `else` the default report is the implicit one. A restrict
        // has neither: no verdict, so nothing to hang a body on.
        std::optional<ir::FunctionId> pass_body;
        std::optional<ir::FunctionId> fail_body;
        if (act.pass != nullptr) {
            pass_body = build_action_body(*act.pass, "sva.pass");
        }
        if (verdicts) {
            fail_body = act.fail != nullptr ? build_action_body(*act.fail, "sva.fail") : build_default_fail_body(mon);
        }

        // The $past rings this monitor needs, filled in on demand while the roots
        // below are evaluated: a sampled value function reaches them through
        // sva_history_, and nothing else creates one.
        SvaHistory hist{ .base = "sva." + std::to_string(id) + ".", .loc = l };

        // Roots, one definite bit each. Every one reads the Preponed shadows of
        // the variables it names except the ones root_reads_live names: the
        // disable-iff condition, which LRM 16.15 deliberately does not sample
        // (concurrent-assertions.md 5.4), and an asynchronous abort's condition,
        // which is the same rule scoped to one property.
        std::vector<ir::Index> roots;
        roots.reserve(lowered.root_index.size());
        {
            const HistoryScope history(*this, &hist);
            for (uint32_t r = 0; r < lowered.root_index.size(); ++r) {
                roots.push_back(eval_root(lowered, lowered.root_index[r], !root_reads_live(mon, r), b, l));
            }
        }
        // The disable condition (LRM 16.15), and the clocking edge. The monitor
        // runs in the Observed region, which resumes every process it holds once
        // per time slot rather than subscribing them to net events (LlvmBackend's
        // emit_observed_run), so the edge is detected here instead of by a
        // sensitivity list: this slot's clock against the value it held at the
        // previous slot's Observed point. Taking it at the settled point is what
        // makes the monitor step once per cycle however many deltas the clock's
        // own driver needed to settle.
        const ir::Index clk_now = b.resize(load_signal(mon.clock, b, l), module_.pool.bit_type, l);
        const ir::Index clk_was = load_signal(st.clkprev, b, l);
        const ir::Index edge    = mon.edge == ir::Edge::Positive
                                    ? b.binary(ir::Inst::Tag::Band, clk_now, bit_not(clk_was, b, l), l)
                                    : b.binary(ir::Inst::Tag::Band, clk_was, bit_not(clk_now, b, l), l);
        // Ungated by the disable condition: clock history has to keep advancing
        // while the assertion is disabled, or re-enabling would see a stale edge.
        b.binary(ir::Inst::Tag::Store, b.signal(st.clkprev, l), clk_now, l);

        // $assertkill (LRM 20.12) abandons every attempt in flight, which is
        // precisely what LRM 16.15's reset already does -- so the request joins
        // the disable condition rather than clearing anything of its own, and
        // the two can never drift apart. It arrives as a latch because the task
        // runs in an arbitrary time slot while this is the only code that acts
        // on one: held until an edge, consumed by that edge, cleared by the same
        // one, so a request kills exactly one cycle. The clear is deliberately
        // ungated by anything but the edge, for the reason the abort latches
        // below are: a request must not survive the cycle it was served in.
        ir::Index disabled = roots[mon.reset_root];
        if (st.ctl != nullptr) {
            const ir::Index killed = load_signal(st.ctl->kill, b, l);
            disabled               = b.binary(ir::Inst::Tag::Bor, disabled, killed, l);
            b.binary(ir::Inst::Tag::Store,
                     b.signal(st.ctl->kill, l),
                     b.select(edge, zero_mask(1, b, l), killed, l),
                     l);
        }
        const ir::Index active = b.binary(ir::Inst::Tag::Band, bit_not(disabled, b, l), edge, l);

        std::vector<ir::Index> abort_cond(mon.aborts.size());
        for (uint32_t i = 0; i < mon.aborts.size(); ++i) {
            const ir::Index now = roots[mon.aborts[i].root];
            if (mon.aborts[i].sampled) {
                abort_cond[i] = now;
                continue;
            }
            abort_cond[i] = b.binary(ir::Inst::Tag::Bor, load_signal(st.abort_seen[i], b, l), now, l);
            // Consumed and cleared at every edge, enabled or not -- the window
            // belongs to the cycle, and a cycle the assertion is disabled for
            // discards it along with everything else. So the condition is tested
            // over (previous edge, this edge], with no gap and no double count.
            b.binary(ir::Inst::Tag::Store,
                     b.signal(st.abort_seen[i], l),
                     b.select(edge, zero_mask(1, b, l), abort_cond[i], l),
                     l);
        }

        const uint32_t  obl   = mon.obligation.state_count;
        const ir::Index sat_o = automaton_satisfy(mon, mon.obligation, roots, b, l);

        // Per-attempt grouping (LRM_NOTES.md 40). Width 0 switches it off and
        // every `group` branch below folds away, leaving the per-obligation path.
        const uint32_t ring  = attempt_ring_size(mon);
        const bool     group = ring != 0;

        // This cycle's attempt id: one bit rotating through the ring, so an id is
        // handed out again only long after its attempt finished. The signal powers
        // up to 0, which is no attempt at all, so the first one takes bit 0.
        ir::Index id_now;
        if (group) {
            const ir::Index held = load_signal(st.idnow, b, l);
            id_now               = b.select(mask_any(held, b, l), held, slot_mask(0, ring, b, l), l);
            store_gated(st.idnow, rotl1(id_now, ring, b, l), active, edge, ring, b, l);
        }

        // The trigger. An attempt starts every cycle, so its first-state mask is
        // folded in unconditionally; `fires` is this cycle's antecedent match.
        //
        // `trig_next` and `tid_next` outlive the block: a failing obligation
        // resolves its whole attempt, which means killing that attempt's remaining
        // antecedent threads too, and that cannot be known until the verdicts.
        ir::Index              fires = zero_mask(1, b, l);
        ir::Index              trig_next;
        ir::Index              fired_ids;
        std::vector<ir::Index> tid_next;
        if (mon.has_trigger) {
            const uint32_t  trig  = mon.trigger.state_count;
            const ir::Index sat_t = automaton_satisfy(mon, mon.trigger, roots, b, l);
            const ir::Index cur_t = load_signal(st.trigger, b, l);
            ir::Index start =
              b.binary(ir::Inst::Tag::Band, b.constant(mask_const(mon.trigger.first, trig), l), sat_t, l);
            if (st.ctl != nullptr) {
                // $assertoff stops attempts STARTING and lets the ones already
                // executing finish (LRM 20.12). For an implication an attempt
                // starts when its ANTECEDENT does, so the gate belongs on the
                // first states injected here and nowhere downstream: `stepped`
                // carries threads already part-way through a match, and the seed
                // below is one of those threads reaching its obligation.
                start = b.select(load_signal(st.ctl->off, b, l), zero_mask(trig, b, l), start, l);
            }
            const ir::Index stepped = automaton_advance(mon.trigger, cur_t, sat_t, b, l);
            const ir::Index next    = b.binary(ir::Inst::Tag::Bor, stepped, start, l);
            const ir::Index done =
              b.binary(ir::Inst::Tag::Band, next, b.constant(mask_const(mon.trigger.last, trig), l), l);
            fires     = mask_any(done, b, l);
            trig_next = next;

            if (group) {
                // Carry the attempt ids along the same edges the mask just took:
                // state `s` inherits every attempt sitting in a predecessor that
                // was live last cycle, and a first-state also takes the attempt
                // starting now. Two attempts meeting in one state is not a
                // conflict -- the state simply holds both bits, and both go on
                // matching. Gating by `next` drops the ones whose guard failed.
                tid_next.resize(trig);
                fired_ids = zero_mask(ring, b, l);
                for (uint32_t s = 0; s < trig; ++s) {
                    ir::Index acc = zero_mask(ring, b, l);
                    for (uint32_t p = 0; p < trig; ++p) {
                        const std::span<const uint64_t> row = table_row(mon.trigger.follow, p, mon.trigger.words);
                        if ((row[s / 64] & (uint64_t{ 1 } << (s % 64))) == 0) {
                            continue;
                        }
                        acc = b.binary(
                          ir::Inst::Tag::Bor,
                          acc,
                          b.select(
                            mask_bit(cur_t, p, trig, b, l), load_signal(st.tid[p], b, l), zero_mask(ring, b, l), l),
                          l);
                    }
                    if ((mon.trigger.first[s / 64] & (uint64_t{ 1 } << (s % 64))) != 0) {
                        acc = b.binary(ir::Inst::Tag::Bor, acc, id_now, l);
                    }
                    tid_next[s] = b.select(mask_bit(next, s, trig, b, l), acc, zero_mask(ring, b, l), l);

                    // Whose antecedent completed a match this cycle.
                    if ((mon.trigger.last[s / 64] & (uint64_t{ 1 } << (s % 64))) != 0) {
                        fired_ids = b.binary(ir::Inst::Tag::Bor, fired_ids, tid_next[s], l);
                    }
                }
            }
        }

        // An abort whose scope reaches the antecedent resolves at MATCH time --
        // the cycle the antecedent match ENDS, which for `|=>` is the cycle
        // BEFORE the obligation would be seeded. Reading the condition at seed
        // time instead would look at it one cycle late and lose the report
        // (diff_abort.sv's t=75 is exactly that cycle). So the match is consumed
        // here: it takes the abort's verdict and `fires` is forced low, which
        // suppresses the seed for both forms at once -- `|->` reads `fires`
        // directly and `|=>` reads it through `st.fired`.
        //
        // The attempt that has ALREADY been seeded is not this case: it is an
        // ordinary pending attempt, armed through the mask below because the
        // scope overlaps the obligation's first states. That is what discharges
        // `aa` at t=45, and there is no double count because the two are
        // mutually exclusive -- when this branch fires nothing is seeded.
        //
        // Nothing clears the trigger's own live threads, and it is worth saying
        // why rather than leaving it to be noticed: it would matter only if a
        // thread could still be part-way through the antecedent when the
        // condition fires, and libsva refuses that shape outright
        // (SVA_ERROR_UNSUPPORTED_ABORT_SCOPE) because those attempts each owe a
        // verdict that a union-tracked trigger cannot count. Every antecedent
        // that reaches here matches in one cycle, so there is never a thread to
        // kill. Lift that restriction and clearing the vector is the first thing
        // this needs.
        std::optional<ir::Index> trigger_matched;
        std::optional<ir::Index> trigger_failed;
        if (mon.has_trigger) {
            // Backwards: outermost last in the list, and an outer abort beats an
            // inner verdict landing in the same cycle (LRM 16.12.7).
            ir::Index claimed = zero_mask(1, b, l);
            for (uint32_t i = static_cast<uint32_t>(mon.aborts.size()); i-- > 0;) {
                if (!mon.aborts[i].covers_trigger) {
                    continue;
                }
                const ir::Index           fire = b.binary(ir::Inst::Tag::Band,
                                                          b.binary(ir::Inst::Tag::Band, fires, abort_cond[i], l),
                                                          bit_not(claimed, b, l),
                                                          l);
                std::optional<ir::Index>& into =
                  mon.aborts[i].effect == ir::AssertionAbortEffect::Accept ? trigger_matched : trigger_failed;
                into    = into.has_value() ? b.binary(ir::Inst::Tag::Bor, *into, fire, l) : fire;
                claimed = b.binary(ir::Inst::Tag::Bor, claimed, abort_cond[i], l);
            }
            if (trigger_matched.has_value() || trigger_failed.has_value()) {
                fires = b.binary(ir::Inst::Tag::Band, fires, bit_not(claimed, b, l), l);
            }
        }

        // Which slots each abort is armed for, taken from the live sets BEFORE
        // they advance -- see abort_arming_row for why that is the right instant.
        std::vector<ir::Index> arming(mon.aborts.size());
        for (uint32_t i = 0; i < mon.aborts.size(); ++i) {
            arming[i] = b.constant(mask_const(abort_arming_row(mon.obligation, mon.aborts[i]), obl), l);
        }
        std::vector<std::vector<ir::Index>> armed(mon.aborts.size(), std::vector<ir::Index>(mon.depth));

        // Advance every occupied slot. An unoccupied slot already holds 0 (a match
        // zeroes it, and a failure only fires once it is empty), so the guard is
        // belt-and-braces -- but it is what keeps that an invariant rather than an
        // assumption, and emitted_step has it.
        const ir::Index        occupied = load_signal(st.occupied, b, l);
        std::vector<ir::Index> pending(mon.depth);
        for (uint32_t k = 0; k < mon.depth; ++k) {
            const ir::Index current = load_signal(st.pending[k], b, l);
            const ir::Index busy    = mask_bit(occupied, k, mon.depth, b, l);
            for (uint32_t i = 0; i < mon.aborts.size(); ++i) {
                armed[i][k] = b.binary(
                  ir::Inst::Tag::Band, busy, mask_any(b.binary(ir::Inst::Tag::Band, current, arming[i], l), b, l), l);
            }
            const ir::Index stepped = automaton_advance(mon.obligation, current, sat_o, b, l);
            pending[k]              = b.select(busy, stepped, current, l);
        }

        // Seed. `|->` seeds on the trigger's own last cycle, `|=>` on the cycle
        // after (so it reads last cycle's `fired`), and a bare sequence starts an
        // attempt every cycle.
        ir::Index seeding = true_const(b, l);
        if (mon.has_trigger) {
            seeding = mon.overlap ? fires : load_signal(st.fired, b, l);
        } else if (st.ctl != nullptr) {
            // With no antecedent an attempt starts every cycle, so the seed IS
            // the start and takes the same $assertoff gate the trigger's first
            // states take above. With an antecedent it must NOT: seeding is then
            // an attempt already in flight reaching its obligation, and LRM
            // 20.12 lets that one run to its verdict.
            seeding = bit_not(load_signal(st.ctl->off, b, l), b, l);
        }
        const ir::Index seed =
          b.binary(ir::Inst::Tag::Band, b.constant(mask_const(mon.obligation.first, obl), l), sat_o, l);

        // Which attempt owns the obligation seeded this cycle. `|->` seeds from
        // this cycle's match and `|=>` from last cycle's, so the id rides the same
        // one-cycle carry `fired` does.
        //
        // A trigger-covering abort cannot interfere: libsva admits one only over
        // an antecedent whose every match is a single cycle, which is exactly the
        // shape attempt_ring_size leaves ungrouped.
        ir::Index seed_ids;
        if (group) {
            seed_ids = mon.overlap ? fired_ids : load_signal(st.firedid, b, l);
        }
        std::vector<ir::Index> oid_next(group ? mon.depth : 0);
        for (uint32_t k = 0; group && k < mon.depth; ++k) {
            oid_next[k] = load_signal(st.oid[k], b, l);
        }

        // The first free slot, unrolled: depth is a compile-time constant, so there
        // is no run-time search to make. A slot is always free -- depth is the
        // obligation's longest match, so an attempt holds its slot for at most
        // depth cycles and the verdicts below free it in the last of them, leaving
        // at most depth - 1 alive when this runs.
        //
        // A freshly seeded attempt is armed for any abort whose scope overlaps the
        // states it starts in, so an abort firing in the cycle an attempt starts
        // applies to that attempt.
        std::vector<bool> arms_on_seed(mon.aborts.size());
        for (uint32_t i = 0; i < mon.aborts.size(); ++i) {
            arms_on_seed[i] = rows_intersect(mon.obligation.first, mon.aborts[i].mask);
        }
        ir::Index live      = occupied;
        ir::Index all_taken = true_const(b, l);
        for (uint32_t k = 0; k < mon.depth; ++k) {
            const ir::Index busy      = mask_bit(occupied, k, mon.depth, b, l);
            const ir::Index free_here = b.binary(ir::Inst::Tag::Band, all_taken, bit_not(busy, b, l), l);
            const ir::Index pick      = b.binary(ir::Inst::Tag::Band, seeding, free_here, l);
            const ir::Index claim     = b.select(pick, slot_mask(k, mon.depth, b, l), zero_mask(mon.depth, b, l), l);

            pending[k] = b.select(pick, seed, pending[k], l);
            if (group) {
                oid_next[k] = b.select(pick, seed_ids, oid_next[k], l);
            }
            live      = b.binary(ir::Inst::Tag::Bor, live, claim, l);
            all_taken = b.binary(ir::Inst::Tag::Band, all_taken, busy, l);
            for (uint32_t i = 0; i < mon.aborts.size(); ++i) {
                if (arms_on_seed[i]) {
                    armed[i][k] = b.binary(ir::Inst::Tag::Bor, armed[i][k], pick, l);
                }
            }
        }

        // Aborts resolve an attempt early. After seeding, so one firing in the
        // cycle an attempt starts applies to that attempt, and before the verdicts
        // below, because resolving early is the whole point
        // (../libsva/test/backend.c:229-247). Three outcomes, and they are not the
        // monitor-wide reset's: a reject FAILS the attempt now, an accept
        // DISCHARGES it -- a pass, which an `else`-less assert reports nothing for
        // but a pass action block and a cover's tally both see -- and an abort
        // that does not resolve the whole attempt just clears its own states and
        // leaves the rest running, which is a reject under a disjunction killing
        // its own disjunct and no more. A reset does none of the three: it
        // abandons the attempt and leaves no verdict at all.
        //
        // `held` is threaded rather than re-read so that a slot an abort has taken
        // is out of play for every later abort and for the verdicts, the way
        // clearing `occupied` does it in the reference. Backwards over the list
        // again: outermost wins.
        std::vector<ir::Index>                held(mon.depth);
        std::vector<std::optional<ir::Index>> aborted_match(mon.depth);
        std::vector<std::optional<ir::Index>> aborted_fail(mon.depth);
        for (uint32_t k = 0; k < mon.depth; ++k) {
            held[k] = mask_bit(live, k, mon.depth, b, l);
        }
        for (uint32_t i = static_cast<uint32_t>(mon.aborts.size()); i-- > 0;) {
            const ir::AssertionAbort& abort = mon.aborts[i];
            // The states this abort does NOT name, for the partial clear.
            std::vector<uint64_t> spared(mon.obligation.words, 0);
            for (uint32_t s = 0; s < obl; ++s) {
                if ((abort.mask[s / 64] & (uint64_t{ 1 } << (s % 64))) == 0) {
                    spared[s / 64] |= uint64_t{ 1 } << (s % 64);
                }
            }
            const ir::Index keep_states = b.constant(mask_const(spared, obl), l);

            for (uint32_t k = 0; k < mon.depth; ++k) {
                const ir::Index fire = b.binary(
                  ir::Inst::Tag::Band, b.binary(ir::Inst::Tag::Band, abort_cond[i], armed[i][k], l), held[k], l);
                if (!abort.resolves_attempt) {
                    pending[k] =
                      b.select(fire, b.binary(ir::Inst::Tag::Band, pending[k], keep_states, l), pending[k], l);
                    continue;
                }
                std::optional<ir::Index>& into =
                  abort.effect == ir::AssertionAbortEffect::Accept ? aborted_match[k] : aborted_fail[k];
                into       = into.has_value() ? b.binary(ir::Inst::Tag::Bor, *into, fire, l) : fire;
                pending[k] = b.select(fire, zero_mask(obl, b, l), pending[k], l);
                held[k]    = b.binary(ir::Inst::Tag::Band, held[k], bit_not(fire, b, l), l);
            }
        }

        // Verdicts. Seeding before taking them is not incidental: under `|->` a
        // one-cycle consequent has to be able to discharge in the very cycle it was
        // created (../libsva/test/backend.c:187-188).
        const ir::Index        last = b.constant(mask_const(mon.obligation.last, obl), l);
        std::vector<ir::Index> matched(mon.depth);
        std::vector<ir::Index> failed(mon.depth);
        ir::Index              remaining = zero_mask(mon.depth, b, l);
        for (uint32_t k = 0; k < mon.depth; ++k) {
            const ir::Index done  = mask_any(b.binary(ir::Inst::Tag::Band, pending[k], last, l), b, l);
            const ir::Index empty = bit_not(mask_any(pending[k], b, l), b, l);

            matched[k] = b.binary(ir::Inst::Tag::Band, held[k], done, l);
            failed[k] =
              b.binary(ir::Inst::Tag::Band, held[k], b.binary(ir::Inst::Tag::Band, bit_not(done, b, l), empty, l), l);

            // Either verdict frees the slot; only a match has a vector left to
            // clear, since a failure is what an empty vector means.
            const ir::Index resolved = b.binary(ir::Inst::Tag::Bor, matched[k], failed[k], l);
            const ir::Index keep     = b.binary(ir::Inst::Tag::Band, held[k], bit_not(resolved, b, l), l);
            const ir::Index still    = b.select(keep, slot_mask(k, mon.depth, b, l), zero_mask(mon.depth, b, l), l);

            pending[k] = b.select(matched[k], zero_mask(obl, b, l), pending[k], l);
            remaining  = b.binary(ir::Inst::Tag::Bor, remaining, still, l);

            // An abort's verdict is the attempt's verdict, so it joins the slot's
            // own -- after `remaining`, which an aborted slot is already out of.
            if (aborted_match[k].has_value()) {
                matched[k] = b.binary(ir::Inst::Tag::Bor, matched[k], *aborted_match[k], l);
            }
            if (aborted_fail[k].has_value()) {
                failed[k] = b.binary(ir::Inst::Tag::Bor, failed[k], *aborted_fail[k], l);
            }
        }
        // A trigger-covering abort's verdict belongs to an attempt that never
        // reached a slot, so it rides alongside the per-slot ones.
        if (trigger_matched.has_value()) {
            matched.push_back(*trigger_matched);
        }
        if (trigger_failed.has_value()) {
            failed.push_back(*trigger_failed);
        }

        // `cover sequence` counts MATCHES, and the grouping below is about to fold
        // those into one verdict per attempt and drop the ones belonging to an
        // attempt that later failed. Its tally and its match action read this copy,
        // taken before any of that; `cover property` keeps reading `report_pass`
        // and is unchanged. Empty, and no copy made, for every other directive.
        std::vector<ir::Index> seq_matched;
        if (mon.cover_matches) {
            seq_matched = matched;
        }

        // Per-attempt resolution (LRM_NOTES.md 40). An attempt is ONE verdict over
        // every obligation its antecedent matches seeded: it fails at the first of
        // them to fail, and passes only once all of them have passed and it can
        // match no more. Ungrouped, each obligation is an attempt of its own and
        // these stay exactly `failed` and `matched`.
        std::vector<ir::Index> report_fail = failed;
        std::vector<ir::Index> report_pass = matched;
        if (group) {
            const uint32_t  trig = mon.trigger.state_count;
            const ir::Index none = zero_mask(ring, b, l);
            const auto      owns = [&](ir::Index id, ir::Index set) {
                return mask_any(b.binary(ir::Inst::Tag::Band, id, set, l), b, l);
            };

            // The attempts a failing obligation resolves this cycle.
            ir::Index failed_ids = none;
            for (uint32_t k = 0; k < mon.depth; ++k) {
                failed_ids = b.binary(ir::Inst::Tag::Bor, failed_ids, b.select(failed[k], oid_next[k], none, l), l);
            }
            const ir::Index survives = b.unary(ir::Inst::Tag::Bnot, failed_ids, l);

            // A failed attempt is finished. Its other obligations are abandoned --
            // a later one passing is not a pass of the attempt -- and so are the
            // antecedent threads that would have seeded more.
            for (uint32_t k = 0; k < mon.depth; ++k) {
                const ir::Index doomed = owns(oid_next[k], failed_ids);
                matched[k]             = b.binary(ir::Inst::Tag::Band, matched[k], bit_not(doomed, b, l), l);
                pending[k]             = b.select(doomed, zero_mask(obl, b, l), pending[k], l);
                remaining              = b.select(
                  doomed,
                  b.binary(
                    ir::Inst::Tag::Band, remaining, b.unary(ir::Inst::Tag::Bnot, slot_mask(k, mon.depth, b, l), l), l),
                  remaining,
                  l);
            }
            fired_ids      = b.binary(ir::Inst::Tag::Band, fired_ids, survives, l);
            ir::Index kept = zero_mask(trig, b, l);
            for (uint32_t s = 0; s < trig; ++s) {
                tid_next[s] = b.binary(ir::Inst::Tag::Band, tid_next[s], survives, l);
                kept =
                  b.binary(ir::Inst::Tag::Bor,
                           kept,
                           b.select(mask_any(tid_next[s], b, l), slot_mask(s, trig, b, l), zero_mask(trig, b, l), l),
                           l);
            }
            trig_next = b.binary(ir::Inst::Tag::Band, trig_next, kept, l);

            // What can still give an attempt a verdict after this cycle: an
            // antecedent thread of it still running, an obligation of it still
            // pending, or a match of it that seeds one next cycle. A pass waits for
            // all three to be clear, which is what makes a twice-matching attempt
            // report at its LATER obligation instead of its first.
            ir::Index live_ids = none;
            for (const ir::Index in_state : tid_next) {
                live_ids = b.binary(ir::Inst::Tag::Bor, live_ids, in_state, l);
            }
            if (!mon.overlap) {
                live_ids = b.binary(ir::Inst::Tag::Bor, live_ids, fired_ids, l);
            }
            for (uint32_t k = 0; k < mon.depth; ++k) {
                live_ids = b.binary(ir::Inst::Tag::Bor,
                                    live_ids,
                                    b.select(mask_bit(remaining, k, mon.depth, b, l), oid_next[k], none, l),
                                    l);
            }

            // One FAIL report per attempt, however many of its obligations fail in
            // this single cycle. A failure resolves the attempt on the spot, so it
            // never waits.
            ir::Index fclaim = none;
            for (uint32_t k = 0; k < mon.depth; ++k) {
                report_fail[k] = b.binary(ir::Inst::Tag::Band, failed[k], bit_not(owns(oid_next[k], fclaim), b, l), l);
                fclaim = b.binary(ir::Inst::Tag::Bor, fclaim, b.select(report_fail[k], oid_next[k], none, l), l);
            }

            // A pass is the attempt's only once nothing of it is left running, so
            // it is carried in `passing` rather than reported where it matched, and
            // fires in the cycle the attempt goes quiet. That is what defers a
            // twice-matching attempt's pass to its LATER obligation -- and to a
            // cycle later still when the antecedent could have matched again and
            // did not.
            ir::Index matched_ids = none;
            for (uint32_t k = 0; k < mon.depth; ++k) {
                matched_ids = b.binary(ir::Inst::Tag::Bor, matched_ids, b.select(matched[k], oid_next[k], none, l), l);
            }
            const ir::Index waiting =
              b.binary(ir::Inst::Tag::Band,
                       b.binary(ir::Inst::Tag::Bor, load_signal(st.passing, b, l), matched_ids, l),
                       survives,
                       l);
            const ir::Index settle =
              b.binary(ir::Inst::Tag::Band, waiting, b.unary(ir::Inst::Tag::Bnot, live_ids, l), l);

            // One verdict bit per attempt id now, not per slot: a settling pass may
            // belong to an attempt whose slot was freed cycles ago.
            report_pass.assign(ring, none);
            for (uint32_t i = 0; i < ring; ++i) {
                report_pass[i] = mask_bit(settle, i, ring, b, l);
            }

            for (uint32_t k = 0; k < mon.depth; ++k) {
                store_gated(st.oid[k], oid_next[k], active, edge, ring, b, l);
            }
            for (uint32_t s = 0; s < trig; ++s) {
                store_gated(st.tid[s], tid_next[s], active, edge, ring, b, l);
            }
            store_gated(st.firedid, fired_ids, active, edge, ring, b, l);
            store_gated(st.passing, b.binary(ir::Inst::Tag::Band, waiting, live_ids, l), active, edge, ring, b, l);
        }

        // The antecedent's own state, stored down here because a failing
        // obligation may just have killed the threads of the attempt it came from.
        if (mon.has_trigger) {
            store_gated(st.trigger, trig_next, active, edge, mon.trigger.state_count, b, l);
            store_gated(st.fired, group ? mask_any(fired_ids, b, l) : fires, active, edge, 1, b, l);
        }

        store_gated(st.occupied, remaining, active, edge, mon.depth, b, l);
        for (uint32_t k = 0; k < mon.depth; ++k) {
            store_gated(st.pending[k], pending[k], active, edge, obl, b, l);
        }

        // What a cover counts, and what its match action runs on. `cover property`
        // counts the ATTEMPTS that succeeded, so it reads the grouped verdict bits;
        // `cover sequence` counts MATCHES of the sequence, so it reads the per-slot
        // ones from before the grouping. The two coincide unless the antecedent can
        // match twice in one attempt, which is exactly the case grouping exists for.
        const std::vector<ir::Index>& hits = mon.cover_matches ? seq_matched : report_pass;

        if (mon.kind == ir::AssertionKind::Cover) {
            // A cover counts matches and never reports (LRM 16.12.6). More than one
            // attempt can complete in a cycle, so this is a sum and not a flag. Over
            // the verdict bits rather than the slots, because an accept discharging
            // a trigger-covering attempt is a match with no slot behind it.
            //
            // Per ATTEMPT, not per obligation, for `cover property`: a twice-matching
            // antecedent is one cover hit, and none at all when one of its obligations
            // failed. Both oracles count it that way (LRM_NOTES.md 40).
            ir::Index count = load_signal(st.covered, b, l);
            for (const ir::Index bit : hits) {
                count = b.binary(ir::Inst::Tag::Add, count, b.resize(bit, mask_type(32), l), l);
            }
            store_gated(st.covered, count, active, edge, 32, b, l);
        } else if (verdicts) {
            emit_action_pends(report_fail,
                              *fail_body,
                              active,
                              /*unlikely=*/true,
                              st.ctl != nullptr ? &st.ctl->foff : nullptr,
                              b,
                              l);
        }
        if (pass_body.has_value()) {
            // A cover's action block runs on a match (LRM 16.12.6) and an assert's
            // pass action on a pass (LRM 16.14.6) -- the same verdict bit either
            // way, so the same pend. A restrict never gets here: slang rejects an
            // action block on one.
            emit_action_pends(hits,
                              *pass_body,
                              active,
                              /*unlikely=*/false,
                              st.ctl != nullptr ? &st.ctl->poff : nullptr,
                              b,
                              l);
        }

        // Last in the body, after every root above has read the pre-shift rings.
        // See emit_history_shift: this ordering is what makes $past(v) the
        // previous tick's sample rather than this one's.
        emit_history_shift(hist, edge, b, l);

        module_.add_process(ir::Process{ .activation = ir::Activation::Observed,
                                         // Not a subscription: an Observed process is resumed once
                                         // per time slot, never woken by a net event. Kept as the
                                         // record of which event delimits this monitor's cycle --
                                         // it is what the edge detection above is derived from.
                                         .wait_events = { ir::WaitEvent{ .signal = mon.clock, .edge = mon.edge } },
                                         .self_start  = false,
                                         .span        = mon.span,
                                         .ir          = b.finish(),
                                         .scope       = cur_scope_id() });

        // A restrict is silent at the end of the trace too, for the same reason it
        // is silent during one: it has no verdict to drain. The kind is tested
        // rather than `verdicts` because a strong COVER's end-of-trace behaviour is
        // a separate question this change does not touch.
        if (mon.strength == ir::AssertionStrength::Strong && mon.kind != ir::AssertionKind::Restrict) {
            emit_monitor_finish(mon, st, act);
        }
    }

    // One pend per verdict bit: two attempts can resolve in the same cycle and
    // each is its own action-block execution (LRM 16.14.1). The body is scheduled
    // into the Reactive region rather than run here, because this monitor is an
    // Observed process and LRM 4.4.2.5 puts an assertion's pass/fail code in
    // Reactive -- which is also what orders a report after the same edge's Active
    // region $display, rather than racing it.
    //
    // `filter` is the assertion's LRM 20.12 pass/fail action suppression bit, or
    // null in a design that controls nothing. It gates the PEND and nothing
    // else, which is the whole of what 20.12 asks for: the automaton has
    // already stepped, every state store is upstream of this, and a cover's
    // tally is counted before it -- so an assertion whose reports are switched
    // off is still running, and still says so through everything but the
    // report. Gating `active` instead would freeze the monitor, which is what
    // $assertoff means and emphatically not what $assertfailoff does.
    void emit_action_pends(const std::vector<ir::Index>& verdict,
                           ir::FunctionId                body,
                           ir::Index                     active,
                           bool                          unlikely,
                           const ir::Signal*             filter,
                           ir::Builder&                  b,
                           ir::SourceLoc                 l) {
        // Hoisted: one load however many verdict bits share the filter.
        const ir::Index allow = filter != nullptr ? bit_not(load_signal(*filter, b, l), b, l) : ir::Index{};
        for (const ir::Index bit : verdict) {
            ir::Index take = b.binary(ir::Inst::Tag::Band, active, bit, l);
            if (filter != nullptr) {
                take = b.binary(ir::Inst::Tag::Band, take, allow, l);
            }

            b.open_region();
            b.reactive_pend(body, l);
            const ir::ExtraSlice then_region = b.close_region();

            b.open_region();
            const ir::ExtraSlice else_region = b.close_region();

            b.cond(take, then_region, else_region, l, unlikely);
        }
    }

    // End of trace (LRM 16.12.2), libsva's emitted_finish. A weak attempt that
    // never completed holds, so it reports nothing; a strong one is a failure. The
    // state teardown emitted_finish also does is dropped: a Final process runs
    // after every other process has settled and nothing reads the state again.
    //
    // The fail action runs here too, but lowered inline rather than pended: Final
    // is past the last time slot's Reactive drain, so a pend would queue a body
    // that nothing will ever resume -- exactly the silent drop CLAUDE.md forbids.
    // Inlining is sound precisely because require_reactive_safe proved the action
    // zero-time, so it needs no coroutine of its own.
    void emit_monitor_finish(const ir::AssertionMonitor& mon, const MonitorState& st, const AssertionActions& act) {
        const ir::SourceLoc l = mon.span.start;
        ir::Builder         b(module_.pool);

        const ir::Index occupied = load_signal(st.occupied, b, l);
        // The end-of-trace failure is a fail action like any other, so LRM
        // 20.12's FailOff suppresses it too. Hoisted out of the slot loop: one
        // load serves every attempt still pending.
        const ir::Index fail_ok =
          st.ctl != nullptr ? bit_not(load_signal(st.ctl->foff, b, l), b, l) : ir::Index{};

        // One report per ATTEMPT here too (LRM_NOTES.md 40). A strong attempt
        // still pending at the end of the trace owes ONE failure however many
        // obligations of it are unresolved, so slots sharing an attempt id
        // collapse -- the same grouping the per-cycle verdicts do, and reachable
        // by the same shape: a ranged antecedent that matched twice near the end.
        const uint32_t ring    = attempt_ring_size(mon);
        ir::Index      claimed = ring != 0 ? zero_mask(ring, b, l) : ir::Index{};
        for (uint32_t k = 0; k < mon.depth; ++k) {
            ir::Index held = mask_bit(occupied, k, mon.depth, b, l);
            if (st.ctl != nullptr) {
                held = b.binary(ir::Inst::Tag::Band, held, fail_ok, l);
            }
            if (ring != 0) {
                const ir::Index id  = load_signal(st.oid[k], b, l);
                const ir::Index dup = mask_any(b.binary(ir::Inst::Tag::Band, id, claimed, l), b, l);
                held                = b.binary(ir::Inst::Tag::Band, held, bit_not(dup, b, l), l);
                claimed = b.binary(ir::Inst::Tag::Bor, claimed, b.select(held, id, zero_mask(ring, b, l), l), l);
            }

            b.open_region();
            if (act.fail != nullptr) {
                lower_stmt(*act.fail, b);
            } else {
                b.severity(static_cast<uint32_t>(ir::Severity::Error), mon.banner, "assertion failed", {}, l, 0);
            }
            const ir::ExtraSlice then_region = b.close_region();

            b.open_region();
            const ir::ExtraSlice else_region = b.close_region();

            b.cond(held, then_region, else_region, l, /*unlikely=*/true);
        }

        module_.add_process(ir::Process{
          .activation = ir::Activation::Final, .span = mon.span, .ir = b.finish(), .scope = cur_scope_id() });
    }

    void lower_immediate_assertion(const ImmediateAssertionStatement& a, ir::Builder& b) {
        if (a.isDeferred || a.isFinal) {
            lower_deferred_assertion(a, b);
            return;
        }
        using AK            = slang::ast::AssertionKind;
        const bool is_cover = a.assertionKind == AK::CoverProperty;
        if (a.assertionKind != AK::Assert && a.assertionKind != AK::Assume && !is_cover) {
            // TODO: immediate restrict / expect (LRM 16.3) need a property engine;
            // concurrent cover (CoverSequence) needs SVA.
            fail("only immediate assert / assume / cover are supported");
        }
        const ir::Index pred = lower_predicate(a.cond, b);

        b.open_region();
        if (a.ifTrue != nullptr) {
            lower_stmt(*a.ifTrue, b);
        }
        const ir::ExtraSlice then_region = b.close_region();

        // False branch: cover does nothing; assert/assume run the else action or
        // the default failure report.
        b.open_region();
        if (!is_cover) {
            if (a.ifFalse != nullptr) {
                lower_stmt(*a.ifFalse, b);
            } else {
                b.severity(static_cast<uint32_t>(ir::Severity::Error),
                           banner_at(a.sourceRange.start()),
                           "assertion failed",
                           {},
                           loc(a));
            }
        }
        const ir::ExtraSlice else_region = b.close_region();

        b.cond(pred, then_region, else_region, loc(a));
    }

    void lower_conditional(const ConditionalStatement& c, ir::Builder& b) {
        // unique / unique0 / priority on `if` add the LRM 12.4.2 violation checks;
        // execution (ordered first-match) is identical to a plain if.
        //   - priority / unique: no-match report when no condition is true and the
        //     chain has no explicit final else (kind 0). unique0 stays silent.
        //   - unique / unique0: overlap report when >1 condition is true (kind 1).
        using Check = slang::ast::UniquePriorityCheck;
        if (c.check == Check::Unique || c.check == Check::Unique0) {
            lower_unique_if(c, b);
            return;
        }
        // priority (or the plain None case, which sets no flag): the lazy chain
        // with a no-match report threaded to its terminal.
        const bool report_no_match = c.check == Check::Priority && !chain_has_final_else(c);
        lower_if_chain(
          c, report_no_match, report_no_match ? banner_at(c.sourceRange.start()) : std::string{}, loc(c), b);
    }

    // One arm of a collected if / else-if chain: the arm's cond_predicate and the
    // statement it guards. The predicate is a span because `&&&` makes a
    // cond_predicate a list of AND-ed conditions, each either a plain boolean
    // expression or an `expr matches pattern` (LRM 12.4 / 12.6.2).
    struct IfArm {
        std::span<const ConditionalStatement::Condition> conds;
        const Statement*                                 body;
    };

    // Eager lowering for unique / unique0 `if` (LRM 12.4.2). The else-if spine is
    // collected into arms, every arm predicate is evaluated once up front (the
    // LRM permits any-order eager evaluation for unique/unique0 and requires
    // continuing past the first true condition to detect overlap), and the temps
    // are reused for the overlap check and the first-match dispatch. Mirrors the
    // case path (lower_case_unique) over if arms instead of case items.
    void lower_unique_if(const ConditionalStatement& c, ir::Builder& b) {
        using Check = slang::ast::UniquePriorityCheck;

        // Walk the ifFalse spine, collecting each same-series arm. The spine ends
        // at a null ifFalse (no final else) or a non-continuation statement (a
        // plain else body, a begin-end block, or a nested new-series if) — that
        // trailing statement becomes the final else.
        std::vector<IfArm>          arms;
        const Statement*            final_else = nullptr;
        const ConditionalStatement* cur        = &c;
        for (;;) {
            arms.push_back({ cur->conditions, &cur->ifTrue });
            if (cur->ifFalse == nullptr) {
                break;
            }
            const auto* nested = cur->ifFalse->as_if<ConditionalStatement>();
            if (nested == nullptr || nested->check != Check::None) {
                final_else = cur->ifFalse;
                break;
            }
            cur = nested;
        }

        // unique reports a no-match (no arm true, no final else); unique0 does not.
        const bool          no_match_report = c.check == Check::Unique && final_else == nullptr;
        const std::string   banner          = banner_at(c.sourceRange.start());
        const ir::SourceLoc rloc            = loc(c);

        std::vector<ir::Index> preds;
        preds.reserve(arms.size());
        for (const IfArm& arm : arms) {
            // Every arm's cond_predicate is evaluated once, up front — including any
            // pattern bindings and `&&&` filters. LRM 12.4.2 permits any-order eager
            // evaluation for unique/unique0 (overlap detection requires continuing
            // past the first true condition), and binding a non-selected arm's
            // pattern variables is harmless: each is a pure sub-value extraction read
            // only inside the arm its own predicate guards. Same discipline as
            // lower_pattern_case_checked.
            preds.push_back(lower_conditions(arm.conds, b, loc(*arm.conds.front().expr)));
        }

        emit_overlap_check(preds, banner, rloc, b);
        dispatch_if_arms(arms, 0, preds, final_else, no_match_report, banner, rloc, b);
    }

    // First-match dispatch for a unique/unique0 if, reusing the precomputed
    // predicate temps: arm k's body runs when preds[k] is the first true one. The
    // terminal (no arm true) runs the final else, else emits the no-match report
    // when requested (unique, no final else).
    void dispatch_if_arms(const std::vector<IfArm>&     arms,
                          size_t                        k,
                          const std::vector<ir::Index>& preds,
                          const Statement*              final_else,
                          bool                          no_match_report,
                          const std::string&            banner,
                          ir::SourceLoc                 rloc,
                          ir::Builder&                  b) {
        if (k == arms.size()) {
            if (final_else != nullptr) {
                lower_stmt(*final_else, b);
            } else if (no_match_report) {
                b.case_violation(banner, 0, rloc);
            }
            return;
        }
        b.open_region();
        lower_stmt(*arms[k].body, b);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        dispatch_if_arms(arms, k + 1, preds, final_else, no_match_report, banner, rloc, b);
        const ir::ExtraSlice else_region = b.close_region();

        b.cond(preds[k], then_region, else_region, loc(*arms[k].body));
    }

    // Lower an if / else-if chain. When `report_no_match` is set (a default-less
    // priority chain), the flag is threaded down the ifFalse spine and the
    // terminal else (reached only when no condition was true) emits a no-match
    // report at the chain's `rloc`. With the flag clear this is exactly the plain
    // nested-cond lowering (the nested ifFalse re-enters lower_conditional, which
    // handles its own check), so non-priority ifs are unaffected.
    void lower_if_chain(const ConditionalStatement& c,
                        bool                        report_no_match,
                        const std::string&          banner,
                        ir::SourceLoc               rloc,
                        ir::Builder&                b) {
        // `if (expr matches pattern)` (LRM 12.6.2), including `&&&` filters, which
        // slang models as additional conditions AND-ed together. The pattern's
        // bound variables are emitted into this region so the then-body sees them.
        const ir::Index pred = lower_conditions(c.conditions, b, loc(c));

        b.open_region();
        lower_stmt(c.ifTrue, b);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        if (c.ifFalse != nullptr) {
            const auto* nested = c.ifFalse->as_if<ConditionalStatement>();
            if (report_no_match && nested != nullptr && nested->check == slang::ast::UniquePriorityCheck::None) {
                // Continue the same priority series, carrying the flag to its end.
                lower_if_chain(*nested, report_no_match, banner, rloc, b);
            } else {
                lower_stmt(*c.ifFalse, b);
            }
        } else if (report_no_match) {
            b.case_violation(banner, 0, rloc);
        }
        const ir::ExtraSlice else_region = b.close_region();

        b.cond(pred, then_region, else_region, loc(c));
    }

    // A definite 1-bit `1`, used as the predicate for an omitted for-condition
    // or a `forever` loop.
    ir::Index true_const(ir::Builder& b, ir::SourceLoc l) {
        return b.constant(module_.pool.put_int(make_int_type(1, false, false), 1), l);
    }

    // A local declaration statement: register the variable's storage (a static
    // local's persistent Signal, a per-call frame Local, or a module Signal in a
    // process) and, if it has an initializer, store it. `force_frame` marks a loop
    // control variable, which is per-call regardless of the function's lifetime.
    void lower_var_decl(const VariableSymbol& vs, ir::Builder& b, bool force_frame = false) {
        declare_storage(vs, force_frame);
        if (is_static_local(vs, force_frame) &&
            (vs.getInitializer() != nullptr || aggregate_has_field_defaults(vs.getType()))) {
            // A static local's initializer (or struct field-level default) is
            // evaluated ONCE before time zero (LRM 13.4.2), not on each call —
            // register it in the run-once PreInit process, exactly like a
            // module-level static variable (its storage is likewise a persistent
            // signal, declare_static_local). A static initializer is a constant
            // expression, so it needs no function frame; clear fn_ctx_ so a stray
            // non-constant reference fails loudly rather than mis-resolving to a
            // frame local.
            FnCtx* saved = fn_ctx_;
            fn_ctx_      = nullptr;
            lower_var_initializer(vs);
            fn_ctx_ = saved;
            return;
        }
        if (const Expression* init = vs.getInitializer()) {
            const ir::SourceLoc l = loc(*init);
            if (is_aggregate(vs.getType()) || is_unpacked_container(vs.getType())) {
                emit_struct_store(value_lvalue(vs, b, l), lower_type(vs.getType()), *init, ir::Inst::Tag::Store, b, l);
            } else {
                b.binary(ir::Inst::Tag::Store, value_lvalue(vs, b, l), lower_expr(*init, b), l);
            }
        } else if (aggregate_has_field_defaults(vs.getType())) {
            // No initializer of its own, but the struct type declares field-level
            // defaults (LRM 7.2 / 8.8); apply them per call for a frame local.
            const ir::SourceLoc l = to_source_loc(vs.location);
            emit_var_field_defaults(vs, value_lvalue(vs, b, l), b, l);
        }
    }

    // Apply a module-level (static) variable's declaration initializer (LRM 6.8)
    // as a store in the run-once pre-init process. The store services no wait queue
    // (the backend suppresses servicing for a PreInit process), so initialization
    // generates no events and every Initial / Always process starts from the
    // settled value, before any of them run. A variable with no initializer of
    // its own, and whose struct type has no field-level defaults either, keeps
    // its power-on default (X / 0), set by the backend's init_state.
    void lower_var_initializer(const VariableSymbol& vs) {
        const Expression* init = vs.getInitializer();
        if (init == nullptr) {
            if (aggregate_has_field_defaults(vs.getType())) {
                if (!preinit_) {
                    preinit_.emplace(module_.pool);
                }
                ir::Builder&        b = *preinit_;
                const ir::SourceLoc l = to_source_loc(vs.location);
                emit_var_field_defaults(vs, value_lvalue(vs, b, l), b, l);
            }
            return;
        }
        if (!preinit_) {
            preinit_.emplace(module_.pool);
        }
        ir::Builder&        b = *preinit_;
        const ir::SourceLoc l = loc(*init);
        if (is_aggregate(vs.getType()) || is_unpacked_container(vs.getType())) {
            emit_struct_store(value_lvalue(vs, b, l), lower_type(vs.getType()), *init, ir::Inst::Tag::Store, b, l);
        } else {
            b.binary(ir::Inst::Tag::Store, value_lvalue(vs, b, l), lower_expr(*init, b), l);
        }
    }

    // Emit the accumulated declaration initializers as one run-once PreInit
    // process. Called once after the top instance and all its children are lowered;
    // a no-op when the design has no variable initializers.
    void finalize_preinit() {
        if (!preinit_) {
            return;
        }
        module_.add_process(ir::Process{ .activation = ir::Activation::PreInit, .ir = preinit_->finish() });
        preinit_.reset();
    }

    // Seed every $past ring entry with its variable's time-zero value, appended
    // to the declaration initializers so it runs in the same PreInit process,
    // after them.
    //
    // The ordering is what makes the value right, and all of it is already fixed:
    // PreInit applies declaration initializers, and the backend takes the initial
    // Preponed sample AFTER PreInit (LlvmBackend's emit_main), so reading the LIVE
    // variable here yields exactly what that first sample will capture. Appending
    // rather than prepending matters for the same reason -- a seed emitted before
    // `logic [3:0] v = 4'd7` would copy the power-up X instead of the 7.
    //
    // Called before finalize_preinit, which is what closes the process.
    void finalize_sva_history() {
        if (sva_history_seeds_.empty()) {
            return;
        }
        if (!preinit_) {
            preinit_.emplace(module_.pool);
        }
        ir::Builder& b = *preinit_;
        for (const auto& [live, entry] : sva_history_seeds_) {
            const ir::SourceLoc l = module_.signal(entry).loc;
            b.binary(ir::Inst::Tag::Store, b.signal(entry, l), b.unary(ir::Inst::Tag::Load, b.signal(live, l), l), l);
        }
        sva_history_seeds_.clear();
    }

    // -- Concurrent assertion sampling (LRM 16.5, 4.4.2.1) --
    //
    // An assertion expression reads SAMPLED values, and what is sampled is the
    // VARIABLE, not the expression: LRM 16.6 has an operand captured before the
    // expression is evaluated, so a capture is a plain copy with no operator in
    // it. One shadow per variable, shared by every assertion mentioning it and
    // copied by the single Preponed process finalize_sva_sampling emits.
    //
    // The shadow keeps the live signal's exact type -- full width, full 4-state.
    // Narrowing it to the one bit a boolean root needs would move operators into
    // the sampling region and read everything but the base live: `mem[i]` sampled
    // as a bit would resolve `i` at sample time rather than at evaluation time.
    // See docs/design/concurrent-assertions.md 4.
    ir::Signal sva_shadow_of(ir::Signal live) {
        const auto key = static_cast<uint32_t>(live);
        if (const auto it = sva_shadows_.find(key); it != sva_shadows_.end()) {
            return it->second;
        }

        // A shadow is per-instance state, so it belongs to the scope declaring the
        // variable -- which must be the scope lowering the assertion, because the
        // monitor process that reads the shadow is addressed through one scope
        // anchor and cannot reach across instances (the constraint
        // register_resolved_slot already enforces on a net driven from two scopes).
        // TODO: sample a variable declared outside the asserting instance (a
        // hierarchical reference, or a package / $unit variable). Needs the shadow
        // and its copy placed in the declaring scope and read across the boundary.
        if (scope_stack_.empty() ||
            std::ranges::find(scope_stack_.back()->signals, live) == scope_stack_.back()->signals.end()) {
            fail("a concurrent assertion may only sample variables of the instance "
                 "that declares it; a hierarchical or package reference is not "
                 "supported");
        }

        const ir::SignalInfo& live_info = module_.signal(live);
        // The copy is one whole-signal Load feeding one whole-signal Store, so the
        // type must have a flat plane value. LRM 16.6 explicitly contemplates
        // sampling an element of a dynamic array / queue / associative array, and
        // an unpacked aggregate would need a per-leaf copy.
        // TODO: sample an aggregate / container variable leaf-wise.
        if (live_info.is_event || value_cat(live_info.type) != ValueCat::scalar) {
            fail("a concurrent assertion may only sample a variable with a packed "
                 "value; a string, an event, an unpacked aggregate, and a dynamic "
                 "array / queue / associative array are not supported");
        }

        ir::SignalInfo info;
        info.name = "sva.shadow." + live_info.name;
        info.loc  = live_info.loc;
        info.type = live_info.type;
        // Left a variable (is_net stays false): nothing drives a shadow but the
        // sampling process, so it must neither take a net's undriven-z power-up nor
        // join net resolution.

        const ir::Signal shadow = register_signal(std::move(info));
        sva_shadows_.emplace(key, shadow);
        sva_shadow_pairs_.emplace_back(live, shadow);

        return shadow;
    }

    // Register a shadow for every variable the assertion's boolean roots read.
    // The roots root_reads_live names are skipped -- `disable iff` and the
    // asynchronous aborts read live values, so a variable appearing only there
    // needs no shadow and must not pay for one. Atom lowering resolves a read
    // through sva_shadow_of as well, so this pass is not what makes a shadow
    // exist -- it fixes the copy order to the source's atom order rather than to
    // the order the monitor happens to emit in.
    void sva_sample_roots(const sva::Result& lowered) {
        ankerl::unordered_dense::set<uint32_t> atoms;
        ankerl::unordered_dense::set<uint32_t> seen;
        std::vector<uint32_t>                  work;
        for (uint32_t r = 0; r < lowered.root_index.size(); r++) {
            if (!root_reads_live(lowered.monitor, r)) {
                work.push_back(lowered.root_index[r]);
            }
        }
        // Operands point backwards but may be shared, so a plain DFS would revisit
        // a common subterm once per parent.
        while (!work.empty()) {
            const uint32_t at = work.back();
            work.pop_back();
            if (!seen.insert(at).second) {
                continue;
            }
            const sva::Result::RootNode& n = lowered.nodes[at];
            switch (n.op) {
                case sva::Result::RootNode::Op::Atom:
                    atoms.insert(n.lhs);
                    break;
                case sva::Result::RootNode::Op::Const:
                    break;
                case sva::Result::RootNode::Op::Not:
                    work.push_back(n.lhs);
                    break;
                case sva::Result::RootNode::Op::And:
                case sva::Result::RootNode::Op::Or:
                    work.push_back(n.lhs);
                    work.push_back(n.rhs);
                    break;
            }
        }

        // Walked in atom order, so the shadow set is a function of the source
        // rather than of the traversal. A boolean leaf is an ordinary expression:
        // its operands are the variables sampled, and a function-internal read is
        // not an operand of it (the same rule continuous_events applies).
        for (uint32_t i = 0; i < lowered.atoms.size(); i++) {
            if (!atoms.contains(i) || lowered.atoms[i].expr == nullptr) {
                continue;
            }
            SensitivityCollector c(sigmap_, SensitivityMode::ImplicitEvent);
            lowered.atoms[i].expr->visit(c);
            if (lowered.atoms[i].match != nullptr) {
                // A `case` property guard reads both sides of its comparison.
                lowered.atoms[i].match->visit(c);
            }
            for (const ir::Signal s : c.reads) {
                sva_shadow_of(s);
            }
        }
    }

    // Emit the Preponed copy of every sampled variable as one synthesized process
    // (LRM 4.4.2.1: the sample is taken before any body of the time step runs, and
    // is equivalent to sampling the previous Postponed region). One process for the
    // whole top, like the PreInit pass: the copies are independent whole-signal
    // stores, so their order carries no meaning and one dispatch per step beats one
    // per scope. A design with no concurrent assertion registers no shadow and so
    // gets no process and no state at all.
    void finalize_sva_sampling() {
        if (sva_shadow_pairs_.empty()) {
            return;
        }
        ir::Builder b(module_.pool);
        for (const auto& [live, shadow] : sva_shadow_pairs_) {
            const ir::SourceLoc l = module_.signal(shadow).loc;
            b.binary(ir::Inst::Tag::Store, b.signal(shadow, l), b.unary(ir::Inst::Tag::Load, b.signal(live, l), l), l);
        }
        module_.add_process(ir::Process{ .activation = ir::Activation::Preponed, .ir = b.finish() });
        sva_shadow_pairs_.clear();
    }

    // for-loop. The initialization runs once in the enclosing region; the
    // condition, body, and step become the loop's three regions. An omitted
    // condition is a constant true (12.7.1); an X/Z condition exits (handled in
    // the backend via the definite-1 rule).
    void lower_for(const ForLoopStatement& f, ir::Builder& b) {
        // Init: declared loop vars and assignment initializers are mutually
        // exclusive. Either is lowered in source order so a later init may read
        // an earlier one (12.7.1).
        for (const VariableSymbol* vs : f.loopVars) {
            lower_var_decl(*vs, b, true);
        }
        for (const Expression* init : f.initializers) {
            lower_for_step(*init, b);
        }

        b.open_region();
        const ir::Index      pred = f.stopExpr != nullptr ? lower_loop_cond(*f.stopExpr, b) : true_const(b, loc(f));
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        lower_stmt(f.body, b);
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        for (const Expression* s : f.steps) {
            lower_for_step(*s, b);
        }
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body, step, /*bottom_test*/ false, loc(f));
    }

    // while-loop: a for-loop with no init and no step.
    void lower_while(const WhileLoopStatement& w, ir::Builder& b) {
        b.open_region();
        const ir::Index      pred = lower_loop_cond(w.cond, b);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        lower_stmt(w.body, b);
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::ExtraSlice step = b.close_region(); // empty

        b.loop(cond, pred, body, step, /*bottom_test*/ false, loc(w));
    }

    // do-while (12.7.1): like while, but the body runs once before the first
    // predicate test. The bottom_test flag makes the backend branch entry ->
    // body; `continue` still lands on the step block, which re-evaluates the
    // condition (empty step -> header).
    void lower_do_while(const DoWhileLoopStatement& d, ir::Builder& b) {
        b.open_region();
        const ir::Index      pred = lower_loop_cond(d.cond, b);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        lower_stmt(d.body, b);
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::ExtraSlice step = b.close_region(); // empty

        b.loop(cond, pred, body, step, /*bottom_test*/ true, loc(d));
    }

    void lower_wait_stmt(const WaitStatement& w, ir::Builder& b) {
        const ir::SourceLoc l = loc(w);

        // The wait sensitivity: every signal the condition reads, each as an
        // any-change (level) event. Fails loudly on a string operand (wait
        // queues are not string-aware — see collect_expr_reads).
        std::vector<ir::WaitEvent> reads;
        collect_expr_reads(w.cond, reads);
        std::vector<ir::WaitEdge> edges;
        edges.reserve(reads.size());
        for (const ir::WaitEvent& e : reads) {
            edges.push_back(ir::WaitEdge{ e.signal, static_cast<uint32_t>(e.edge) });
        }

        // forever { if (cond) break; @(reads); }
        b.open_region();
        const ir::Index      lpred = true_const(b, l);
        const ir::ExtraSlice lcond = b.close_region();

        b.open_region();
        {
            const ir::Index c = lower_predicate(w.cond, b);
            b.open_region();
            b.break_(l);
            const ir::ExtraSlice then_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice else_r = b.close_region(); // empty
            b.cond(c, then_r, else_r, l);
            b.wait(edges, l);
        }
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::ExtraSlice step = b.close_region(); // empty

        b.loop(lcond, lpred, body, step, /*bottom_test*/ false, l);

        lower_stmt(w.stmt, b);
    }

    // A forever loop around `body`: a constant-true Loop. Lowers both an
    // explicit `forever` statement's body and the implicit forever wrapping a
    // sensitivity-less `always` body (LRM 9.2.2), which has no separate AST
    // node. The body's own timing control (`#`/`@`) suspends each iteration;
    // without one this is the legal zero-delay infinite loop noted in
    // lower_procedural_block.
    void lower_forever(const Statement& body, ir::Builder& b) {
        b.open_region();
        const ir::Index      pred = true_const(b, loc(body));
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        lower_stmt(body, b);
        const ir::ExtraSlice body_region = b.close_region();

        b.open_region();
        const ir::ExtraSlice step = b.close_region(); // empty

        b.loop(cond, pred, body_region, step, /*bottom_test*/ false, loc(body));
    }

    // repeat-loop (12.7.2): runs the body N times, where N is the count
    // expression evaluated EXACTLY ONCE on entry. Lowers to the generic Loop with
    // a hidden counter and a hidden bound: `for (counter = 0; counter < bound;
    // counter++) body`. The count's own type (width + signedness) carries through
    // so a negative signed count yields zero iterations (0 < negative is false),
    // and an X/Z count yields zero iterations (the Lt predicate is non-definite-1,
    // which the backend's definite-1 loop rule treats as exit).
    void lower_repeat(const RepeatLoopStatement& r, ir::Builder& b) {
        const ir::SourceLoc l = loc(r);
        if (r.count.type->isFloating()) {
            // LRM 12.7.2: a real repeat count would round; not yet lowered.
            fail("repeat with a real count is not supported");
        }
        const ir::Ref ty = lower_type(*r.count.type);

        // Hidden bound holds the once-evaluated count; hidden counter starts at 0.
        // Both live in the enclosing region, like a for-loop's init, and both are
        // per-activation cells (a frame Local inside a subroutine) so a recursive
        // or concurrently-invoked task keeps its own count.
        const TempCell bound   = make_temp_cell(ty, "repeat_bound");
        const TempCell counter = make_temp_cell(ty, "repeat_count");
        b.binary(ir::Inst::Tag::Store, bound.lv(b, l), b.resize(lower_expr(r.count, b), ty, l), l);
        b.binary(ir::Inst::Tag::Store, counter.lv(b, l), b.constant(module_.pool.put_int(ty, 0), l), l);

        b.open_region();
        const ir::Index      cur  = b.unary(ir::Inst::Tag::Load, counter.lv(b, l), l);
        const ir::Index      lim  = b.unary(ir::Inst::Tag::Load, bound.lv(b, l), l);
        const ir::Index      pred = b.binary(ir::Inst::Tag::Lt, cur, lim, l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        lower_stmt(r.body, b);
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::Index step_cur = b.unary(ir::Inst::Tag::Load, counter.lv(b, l), l);
        const ir::Index one      = b.constant(module_.pool.put_int(ty, 1), l);
        const ir::Index next     = b.binary(ir::Inst::Tag::Add, step_cur, one, l);
        b.binary(ir::Inst::Tag::Store, counter.lv(b, l), next, l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
    }

    // foreach-loop (12.7.3): nested loops over an array's declared dimensions.
    // `loopDims` has one entry per bracketed slot the user wrote, in array-
    // dimension order (leftmost = outermost, matching "outer loops correspond
    // to lower cardinality indices"); a skipped slot (empty loop var) means
    // "no iteration over that dimension" per the LRM -- not a loop that runs
    // once, no loop at all, so it just advances to the next slot in the same
    // region. Dimension bounds come straight from slang (`LoopDim::range`),
    // valid for both packed and unpacked fixed-range dimensions alike, so no
    // separate walk of Clotho's own (unpacked-only) array Type is needed --
    // whatever indexing the body performs on the result is ordinary,
    // pre-existing ElemSelect/BitSelect lowering, untouched by this loop nest.
    void lower_foreach(const ForeachLoopStatement& f, ir::Builder& b) {
        lower_foreach_dim(f, 0, b);
    }

    void lower_foreach_dim(const ForeachLoopStatement& f, size_t dim, ir::Builder& b) {
        if (dim == f.loopDims.size()) {
            lower_stmt(f.body, b);
            return;
        }
        const ForeachLoopStatement::LoopDim& d = f.loopDims[dim];
        if (d.loopVar == nullptr) {
            lower_foreach_dim(f, dim + 1, b);
            return;
        }

        const ir::SourceLoc l = loc(f);
        declare_storage(*d.loopVar, /*force_frame*/ true);
        const ir::Ref   ty      = lower_type(d.loopVar->getType());
        const ir::Index iter_lv = value_lvalue(*d.loopVar, b, l);

        if (!d.range.has_value()) {
            // A runtime-sized dimension (string or dynamic array): snapshot the
            // length once and iterate 0..len-1 (0-based, matching StrGetc and
            // dynamic-array element addressing).
            if (is_string_expr(f.arrayRef)) {
                const ir::Index len = b.unary(ir::Inst::Tag::StrLen, lower_expr(f.arrayRef, b), l);
                lower_foreach_runtime_dim(f, dim, ty, iter_lv, len, b, l);
                return;
            }
            if (is_dyn_array(f.arrayRef)) {
                const ir::Index len = b.dyn_array_size(lower_lvalue(f.arrayRef, b), lower_type(*f.arrayRef.type), l);
                lower_foreach_runtime_dim(f, dim, ty, iter_lv, len, b, l);
                return;
            }
            if (is_queue(f.arrayRef)) {
                const ir::Index len = b.queue_size(lower_lvalue(f.arrayRef, b), lower_type(*f.arrayRef.type), l);
                lower_foreach_runtime_dim(f, dim, ty, iter_lv, len, b, l);
                return;
            }
            if (is_assoc(f.arrayRef)) {
                lower_foreach_assoc_dim(f, dim, ty, iter_lv, b, l);
                return;
            }
            fail("foreach over an unsupported runtime-sized dimension");
        }

        // Fixed-range dimension (packed or unpacked): iterate the declared
        // range directly, ascending or descending as declared (LRM's own
        // example iterates a `[5:1]` dimension 5 down to 1). The range is an
        // elaboration-time constant, so unlike a runtime count there is
        // nothing to snapshot.
        const slang::ConstantRange r         = *d.range;
        const bool                 ascending = r.left <= r.right;
        b.binary(ir::Inst::Tag::Store,
                 iter_lv,
                 b.constant(module_.pool.put_int(ty, static_cast<uint64_t>(static_cast<uint32_t>(r.left))), l),
                 l);

        b.open_region();
        const ir::Index cur = b.unary(ir::Inst::Tag::Load, iter_lv, l);
        const ir::Index lim =
          b.constant(module_.pool.put_int(ty, static_cast<uint64_t>(static_cast<uint32_t>(r.right))), l);
        const ir::Index      pred = b.binary(ascending ? ir::Inst::Tag::Le : ir::Inst::Tag::Ge, cur, lim, l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        lower_foreach_dim(f, dim + 1, b);
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::Index step_cur = b.unary(ir::Inst::Tag::Load, iter_lv, l);
        const ir::Index one      = b.constant(module_.pool.put_int(ty, 1), l);
        const ir::Index next     = b.binary(ascending ? ir::Inst::Tag::Add : ir::Inst::Tag::Sub, step_cur, one, l);
        b.binary(ir::Inst::Tag::Store, iter_lv, next, l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
    }

    // A runtime-sized foreach dimension (LRM 12.7.3: a `string` "is treated as a
    // dynamic array of bytes indexed from 0 to N-1"; a dynamic array likewise).
    // The bound `len` is snapshotted once on entry like a repeat-loop's count --
    // resizing the container mid-loop is undefined behavior per the LRM (same
    // clause), so one read is enough. 0-based, matching StrGetc / element
    // addressing.
    void lower_foreach_runtime_dim(const ForeachLoopStatement& f,
                                   size_t                      dim,
                                   ir::Ref                     ty,
                                   ir::Index                   iter_lv,
                                   ir::Index                   len,
                                   ir::Builder&                b,
                                   ir::SourceLoc               l) {
        const TempCell bound = make_temp_cell(ty, "foreach_bound");
        b.binary(ir::Inst::Tag::Store, bound.lv(b, l), b.resize(len, ty, l), l);
        b.binary(ir::Inst::Tag::Store, iter_lv, b.constant(module_.pool.put_int(ty, 0), l), l);

        b.open_region();
        const ir::Index      cur  = b.unary(ir::Inst::Tag::Load, iter_lv, l);
        const ir::Index      lim  = b.unary(ir::Inst::Tag::Load, bound.lv(b, l), l);
        const ir::Index      pred = b.binary(ir::Inst::Tag::Lt, cur, lim, l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        lower_foreach_dim(f, dim + 1, b);
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        const ir::Index step_cur = b.unary(ir::Inst::Tag::Load, iter_lv, l);
        const ir::Index one      = b.constant(module_.pool.put_int(ty, 1), l);
        b.binary(ir::Inst::Tag::Store, iter_lv, b.binary(ir::Inst::Tag::Add, step_cur, one, l), l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
    }

    // foreach over an associative-array dimension (LRM 7.9.3/12.7.3): iterate the
    // keys in ascending order, binding the loop variable `iter_lv` to each key.
    // `first(iter_lv)` seeds the min key; `next(iter_lv)` advances to the
    // successor. Each returns 1 while a key remains, 0 at the end.
    void lower_foreach_assoc_dim(const ForeachLoopStatement& f,
                                 size_t                      dim,
                                 ir::Ref /*ty*/,
                                 ir::Index     iter_lv,
                                 ir::Builder&  b,
                                 ir::SourceLoc l) {
        const ir::Ref    bit1 = make_int_type(1, false, false);
        const ir::Ref    aty  = lower_type(*f.arrayRef.type);
        const TempCell   ok   = make_temp_cell(bit1, "foreach_ok");
        using Step            = ir::Builder::AssocStep;
        b.binary(ir::Inst::Tag::Store,
                 ok.lv(b, l),
                 b.resize(b.assoc_traverse(lower_lvalue(f.arrayRef, b), iter_lv, Step::First, aty, l), bit1, l),
                 l);

        b.open_region();
        const ir::Index      pred = b.unary(ir::Inst::Tag::Load, ok.lv(b, l), l);
        const ir::ExtraSlice cond = b.close_region();

        b.open_region();
        lower_foreach_dim(f, dim + 1, b);
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        b.binary(ir::Inst::Tag::Store,
                 ok.lv(b, l),
                 b.resize(b.assoc_traverse(lower_lvalue(f.arrayRef, b), iter_lv, Step::Next, aty, l), bit1, l),
                 l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, pred, body, step, /*bottom_test*/ false, l);
    }

    // Storage for a hidden compiler temporary: a loop counter, a once-evaluated
    // bound, an iteration flag. Nothing in the source names one and nothing
    // outside the construct that made it can read it, so its only requirement is
    // one cell per *activation*.
    //
    // A descriptor rather than a ready-made lvalue Index because a loop's cond /
    // body / step are three separate instruction regions and each needs its own
    // leaf; `lv` re-emits one wherever it is wanted.
    struct TempCell {
        ir::Ref    type     = ir::Ref::Invalid;
        bool       is_local = false;
        uint32_t   local    = 0;
        ir::Signal sig{};

        ir::Index lv(ir::Builder& b, ir::SourceLoc l) const {
            return is_local ? b.local(local, type, l) : b.signal(sig, l);
        }
    };

    // Allocate one. Inside anything with a frame -- a task, a function, a fork
    // child, an action block -- it is a frame Local, which is what makes a
    // `repeat` correct in an automatic subroutine: recursive and concurrent
    // activations each get their own counter. Module-signal storage gave every
    // activation one shared cell, so a recursive `repeat (3)` two levels deep ran
    // 5 iterations instead of 39, and two forked calls to the same task clobbered
    // each other's count. A process has no frame and is single-activation, so
    // there the cell stays a module Signal and the emitted code is unchanged.
    TempCell make_temp_cell(ir::Ref type, std::string_view role) {
        if (fn_ctx_ != nullptr) {
            const auto idx = static_cast<uint32_t>(fn_ctx_->local_types.size());
            fn_ctx_->local_types.push_back(type);
            return TempCell{ .type = type, .is_local = true, .local = idx };
        }
        ir::SignalInfo info;
        info.name = prefix_ + "__" + std::string(role) + std::to_string(temp_id_++);
        info.type = type;
        info.dir  = ir::SignalInfo::Direction::Internal;

        return TempCell{ .type = type, .sig = register_signal(std::move(info)) };
    }

    // Register a hidden temporary that must be real module-signal storage rather
    // than a frame cell: a synthesized event net (synth_event_net) is the target
    // of its own continuous process and carries a wait queue, neither of which a
    // frame Local has. Unlike declare_local there is no source ValueSymbol, so
    // the name is synthesized.
    ir::Signal declare_temp(ir::Ref type, std::string_view role) {
        ir::SignalInfo info;
        info.name = prefix_ + "__" + std::string(role) + std::to_string(temp_id_++);
        info.type = type;
        info.dir  = ir::SignalInfo::Direction::Internal;

        return register_signal(std::move(info));
    }

    // A for_initialization assignment or a for_step (12.7.1, A.6.8): a simple
    // assignment, or a pre/post increment/decrement. Compound assignments and
    // function-call steps are not supported yet.
    void lower_for_step(const Expression& e, ir::Builder& b) {
        if (e.kind == ExpressionKind::Assignment) {
            lower_assign(e.as<AssignmentExpression>(), b);
            return;
        }
        if (e.kind == ExpressionKind::UnaryOp) {
            // A step discards the result; ++/-- lower via lower_unary (which
            // rejects any other unary operator, none of which are legal steps).
            lower_unary(e.as<UnaryExpression>(), b);
            return;
        }
        fail("unsupported for-step expression (only assignment and ++/-- are supported)");
    }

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
    };

    // `(* full_case *)` / `(* parallel_case *)`: a designer claim about the case
    // that Clotho can test, because it has the item values and the LRM's matching
    // rules in hand.
    //
    // These pragmas exist only to tell a synthesiser something the simulator
    // cannot see, which is exactly why they cause RTL-vs-netlist mismatch, and
    // Cummings' sharpest observation about them is that the divergence tracks the
    // optimisation benefit: "The full_case and parallel_case directives are
    // always most dangerous when they work!" So a lie here is a real defect, not
    // a style opinion, and it is silent in every simulator including this one.
    //
    // Deliberately checked against the SYNTHESIS fullness rule rather than the
    // simulation one (Sutherland 2005): "DC only considers 2-state values when
    // determining if all possible case expression values have been specified.
    // Logic values of X and Z are not considered." So an item carrying x/z
    // contributes NOTHING to coverage under `case`, which is what makes an
    // all-x default no help to fullness.
    //
    // Only ever reports what it can prove. A non-constant item, an
    // undecidably-wide selector or `case ... inside` all yield silence, never a
    // guess -- the whole value of this check is that a finding is trustworthy.
    // The case pragmas as bits, for the IR: bit 0 full_case, bit 1 parallel_case.
    // An attribute with no value means 1 (LRM 5.12), and `= 0` withdraws the claim.
    uint32_t case_pragma_bits(const CaseStatement& c) const {
        if (scope_ == nullptr) {
            return 0;
        }
        // `unique` / `priority` / `unique0` are the same two claims spelled as
        // keywords, and every tool maps them this way (yosys's parser, sv2v).
        using Check   = slang::ast::UniquePriorityCheck;
        uint32_t bits = 0;
        if (c.check == Check::Priority || c.check == Check::Unique) {
            bits |= 1u; // full_case
        }
        if (c.check == Check::Unique0 || c.check == Check::Unique) {
            bits |= 2u; // parallel_case
        }
        for (const slang::ast::AttributeSymbol* a : scope_->getCompilation().getAttributes(c)) {
            if (!a->getValue().isTrue()) {
                continue;
            }
            if (a->name == "full_case") {
                bits |= 1u;
            } else if (a->name == "parallel_case") {
                bits |= 2u;
            }
        }

        return bits;
    }

    void check_case_pragmas(const CaseStatement& c) {
        if (scope_ == nullptr) {
            return;
        }
        // Attribute lookup first: almost no case carries these, and bailing here
        // keeps the coverage expansion off the common path entirely.
        bool want_full     = false;
        bool want_parallel = false;
        for (const slang::ast::AttributeSymbol* a : scope_->getCompilation().getAttributes(c)) {
            // An attribute with no value means 1 (LRM 5.12), so `(* full_case *)`
            // and `(* full_case = 1 *)` are the same claim -- and `= 0` withdraws
            // it, which must not be reported against.
            if (!a->getValue().isTrue()) {
                continue;
            }
            if (a->name == "full_case") {
                want_full = true;
            } else if (a->name == "parallel_case") {
                want_parallel = true;
            }
        }
        if (!want_full && !want_parallel) {
            return;
        }
        // `inside` matching admits ranges and set membership, whose coverage is a
        // different computation; not attempted rather than approximated.
        if (c.condition == CaseStatementCondition::Inside) {
            return;
        }
        if (!c.expr.type->isIntegral()) {
            return;
        }
        uint32_t width = c.expr.type->getBitWidth();
        for (const CaseStatement::ItemGroup& item : c.items) {
            for (const Expression* e : item.expressions) {
                if (!e->type->isIntegral()) {
                    return;
                }
                width = std::max(width, e->type->getBitWidth());
            }
        }
        // The value space is enumerated directly, so cap it. 16 bits is 65536
        // patterns, which covers the selectors these pragmas actually appear on
        // (state registers, one-hot vectors, opcode fields); a wider one is
        // reported on by nothing rather than approximated.
        constexpr uint32_t max_width = 16;
        if (width == 0 || width > max_width) {
            return;
        }
        const size_t space = size_t{ 1 } << width;

        // Per value: how many items match it. Saturated at 2 -- the only
        // questions are "none" (not full) and "more than one" (not parallel).
        std::vector<uint8_t>    hits(space, 0);
        slang::ast::ASTContext  actx(*scope_, slang::ast::LookupLocation::max);
        slang::ast::EvalContext ectx(actx);

        for (const CaseStatement::ItemGroup& item : c.items) {
            for (const Expression* e : item.expressions) {
                const slang::ConstantValue cv = e->eval(ectx);
                if (cv.bad() || !cv.isInteger()) {
                    return; // Not decidable; say nothing.
                }
                const slang::SVInt v = cv.integer().resize(width);
                // Which bit positions this label leaves free. casez treats z (and
                // `?`) as don't-care, casex treats x as well; plain case treats
                // neither -- and an x/z bit there makes the label unmatchable by
                // the synthesis rule, so it covers nothing.
                std::vector<uint32_t> wild;
                bool                  dead = false;
                for (uint32_t bit = 0; bit < width; ++bit) {
                    const slang::logic_t l = v[static_cast<int32_t>(bit)];
                    if (!l.isUnknown()) {
                        continue;
                    }
                    const bool is_z = l.value == slang::logic_t::z.value;
                    switch (c.condition) {
                        case CaseStatementCondition::WildcardXOrZ:
                            wild.push_back(bit);
                            break;
                        case CaseStatementCondition::WildcardJustZ:
                            if (is_z) {
                                wild.push_back(bit);
                            } else {
                                dead = true;
                            }
                            break;
                        default:
                            dead = true;
                            break;
                    }
                }
                if (dead) {
                    continue;
                }
                // Base pattern with every wildcard bit cleared, then every
                // assignment of the wildcards enumerated over it.
                size_t base = 0;
                for (uint32_t bit = 0; bit < width; ++bit) {
                    const slang::logic_t l = v[static_cast<int32_t>(bit)];
                    if (!l.isUnknown() && l.value != 0) {
                        base |= size_t{ 1 } << bit;
                    }
                }
                const size_t combos = size_t{ 1 } << wild.size();
                for (size_t k = 0; k < combos; ++k) {
                    size_t value = base;
                    for (size_t w = 0; w < wild.size(); ++w) {
                        if ((k >> w) & 1U) {
                            value |= size_t{ 1 } << wild[w];
                        }
                    }
                    if (hits[value] < 2) {
                        ++hits[value];
                    }
                }
            }
        }

        size_t uncovered  = 0;
        size_t overlapped = 0;
        for (const uint8_t h : hits) {
            uncovered += h == 0 ? 1 : 0;
            overlapped += h > 1 ? 1 : 0;
        }

        // A default arm makes the case full by construction, so `full_case` is
        // merely redundant there rather than untrue -- nothing to report.
        if (want_full && c.defaultCase == nullptr && uncovered != 0) {
            report(Severity::Warning,
                   "full-case-not-full",
                   "(* full_case *) on a case that is not full: " + std::to_string(uncovered) + " of " +
                     std::to_string(space) +
                     " selector values match no item, so synthesis may implement them as don't-care while "
                     "simulation holds the previous value",
                   to_source_span(c.sourceRange));
        }
        if (want_parallel && overlapped != 0) {
            report(Severity::Warning,
                   "parallel-case-overlap",
                   "(* parallel_case *) on a case with overlapping items: " + std::to_string(overlapped) +
                     " selector values match more than one item, so synthesis may drop the priority "
                     "simulation gives them",
                   to_source_span(c.sourceRange));
        }
    }

    // The width/state/signedness all case_expressions are compared at: the
    // longest of the selector and every item label, four-state if any operand is,
    // signed only if all are (IEEE 1800-2023 12.5).
    CaseCompareType common_case_type(const CaseStatement& c) {
        // TODO: case with a real selector or label. LRM 12.5 defines matching
        // with === semantics, which Table 11-1 leaves undefined for reals
        // (iverilog compares with ==). Loud-fail until the semantics call.
        if (c.expr.type->isFloating()) {
            fail("case on a real selector is not supported");
        }
        for (const CaseStatement::ItemGroup& item : c.items) {
            for (const Expression* e : item.expressions) {
                if (e->type->isFloating()) {
                    fail("case with a real item label is not supported");
                }
            }
        }
        uint32_t width = c.expr.type->getBitWidth();
        bool     four  = c.expr.type->isFourState();
        bool     signd = c.expr.type->isSigned();
        for (const CaseStatement::ItemGroup& item : c.items) {
            for (const Expression* e : item.expressions) {
                width = std::max(width, e->type->getBitWidth());
                four  = four || e->type->isFourState();
                signd = signd && e->type->isSigned();
            }
        }

        return { make_int_type(width, four, signd), width, four };
    }

    // Whether a range bound is (possibly conversion-wrapped) the `$` literal.
    // slang's binder wraps an UnboundedLiteral operand in an implicit Conversion
    // to the range's common type, so the literal survives only as the
    // innermost operand -- peel every Conversion layer to find it.
    static bool is_unbounded_bound(const Expression& e) {
        const Expression* cur = &e;
        while (cur->kind == ExpressionKind::Conversion) {
            cur = &cur->as<ConversionExpression>().operand();
        }
        return cur->kind == ExpressionKind::UnboundedLiteral;
    }

    // Common compare type for `case ... inside` (12.5.4). As common_case_type,
    // but a range_list member may be a [lo:hi] ValueRangeExpression (itself
    // typed void) instead of a plain expression, so its bound types fold in
    // place of the range's own type. Tolerance ranges (`+/-`, `+%-`) and `$`
    // bounds guard loudly here (TODO: LRM 11.4.13 defines both, but neither
    // is exercised by ranged case-inside labels yet).
    CaseCompareType common_inside_type(const CaseStatement& c) {
        if (c.expr.type->isFloating()) {
            fail("case on a real selector is not supported");
        }
        uint32_t width = c.expr.type->getBitWidth();
        bool     four  = c.expr.type->isFourState();
        bool     signd = c.expr.type->isSigned();
        auto     fold  = [&](const Expression& e) {
            if (e.type->isFloating()) {
                fail("case with a real item label is not supported");
            }
            width = std::max(width, e.type->getBitWidth());
            four  = four || e.type->isFourState();
            signd = signd && e.type->isSigned();
        };
        for (const CaseStatement::ItemGroup& item : c.items) {
            for (const Expression* e : item.expressions) {
                if (e->kind != ExpressionKind::ValueRange) {
                    fold(*e);
                    continue;
                }
                const auto& vr = e->as<ValueRangeExpression>();
                if (vr.rangeKind != ValueRangeKind::Simple) {
                    // TODO: absolute/relative tolerance ranges (LRM 11.4.13).
                    fail("case ... inside tolerance ranges ('+/-' / '+%-') are not supported");
                }
                if (is_unbounded_bound(vr.left()) || is_unbounded_bound(vr.right())) {
                    // TODO: `$` range bound (lowest/highest value of the selector's type).
                    fail("case ... inside unbounded ('$') range bounds are not supported");
                }
                fold(vr.left());
                fold(vr.right());
            }
        }
        return { make_int_type(width, four, signd), width, four };
    }

    // Predicate for one case-inside range_list member (LRM 11.4.13 / 12.5.4).
    // A plain expression uses wildcard equality (`==?`): the case_expression is
    // the inside operator's definite left operand, so only the label's own x/z
    // bits are wildcards (WildEq already matches this exactly). A [lo:hi] range
    // tests inclusive membership with Ge/Le, ANDed -- an x/z bound or selector
    // makes the comparison ambiguous, which Land propagates as x rather than a
    // match, and b.cond already branches to else on anything but a definite 1.
    ir::Index lower_inside_label_pred(const Expression& label, ir::Index sel, ir::Ref ty, ir::Builder& b) {
        if (label.kind == ExpressionKind::ValueRange) {
            const auto&     vr = label.as<ValueRangeExpression>();
            const ir::Index lo = b.resize(lower_expr(vr.left(), b), ty, loc(vr.left()));
            const ir::Index hi = b.resize(lower_expr(vr.right(), b), ty, loc(vr.right()));
            const ir::Index ge = b.binary(ir::Inst::Tag::Ge, sel, lo, loc(label));
            const ir::Index le = b.binary(ir::Inst::Tag::Le, sel, hi, loc(label));
            return b.binary(ir::Inst::Tag::Land, ge, le, loc(label));
        }
        const ir::Index val = b.resize(lower_expr(label, b), ty, loc(label));
        return b.binary(ir::Inst::Tag::WildEq, sel, val, loc(label));
    }

    // OR of a case-inside item's range_list member predicates (12.5.4: a
    // case_item is matched when the inside operation returns 1'b1 for any of
    // its members). No dedup: 11.4.13 explicitly allows repeated/overlapping
    // members, so unlike case_dedup nothing is ever dropped here.
    ir::Index lower_inside_item_pred(const CaseStatement::ItemGroup& item, ir::Index sel, ir::Ref ty, ir::Builder& b) {
        ir::Index pred = lower_inside_label_pred(*item.expressions[0], sel, ty, b);
        for (size_t j = 1; j < item.expressions.size(); j++) {
            const Expression* e   = item.expressions[j];
            const ir::Index   one = lower_inside_label_pred(*e, sel, ty, b);
            pred                  = b.binary(ir::Inst::Tag::Lor, pred, one, loc(*e));
        }
        return pred;
    }

    // Lazy first-match chain for `case ... inside`, mirroring lower_case_item:
    // item k's range_list predicate guards its body, with the rest of the chain
    // (eventually the default) as the else branch, so labels not yet reached
    // are evaluated lazily.
    // Lazy first-match chain for `case ... inside`'s residual (range/wildcard)
    // items, mirroring lower_case_item -- but first tries find_switch_run at
    // every step, so a run of plain clean-constant singular labels between
    // range items still jump-tables instead of chaining one at a time.
    void lower_case_inside_item(const CaseStatement&                  c,
                                size_t                                k,
                                ir::Index                             sel,
                                ir::Ref                               ty,
                                uint32_t                              width,
                                uint32_t                              key_width,
                                const std::vector<std::vector<char>>& keep,
                                const slang::ast::ASTContext&         astCtx,
                                bool                                  report_viol,
                                ir::Builder&                          b) {
        if (k == c.items.size()) {
            if (c.defaultCase != nullptr) {
                lower_stmt(*c.defaultCase, b);
            } else if (report_viol) {
                b.case_violation(case_banner(c), 0, loc(c));
            }
            return;
        }

        if (std::optional<SwitchRun> run = find_switch_run(c, k, width, key_width, &keep, astCtx)) {
            if (run->arms.empty()) {
                lower_case_inside_item(c, k + run->len, sel, ty, width, key_width, keep, astCtx, report_viol, b);
                return;
            }
            const std::vector<ir::Builder::SwitchArmBuild> arms = lower_switch_arm_bodies(run->arms, b);
            b.open_region();
            lower_case_inside_item(c, k + run->len, sel, ty, width, key_width, keep, astCtx, report_viol, b);
            const ir::ExtraSlice default_region = b.close_region();
            // four-state is exactly `key_width != width`: the key encoding doubles
            // only for a 4-state selector.
            b.switch_(sel, arms, default_region, width, key_width != width ? 1u : 0u, case_pragma_bits(c), loc(c.expr));
            return;
        }

        const ir::Index pred = lower_inside_item_pred(c.items[k], sel, ty, b);

        b.open_region();
        lower_stmt(*c.items[k].stmt, b);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        lower_case_inside_item(c, k + 1, sel, ty, width, key_width, keep, astCtx, report_viol, b);
        const ir::ExtraSlice else_region = b.close_region();

        b.cond(pred, then_region, else_region, loc(*c.items[k].stmt));
    }

    // Eager overlap-checked lowering for unique/unique0 `case ... inside`
    // (mirrors lower_case_unique): every item's predicate is computed once up
    // front and shared by emit_overlap_check and dispatch_preds.
    void lower_case_inside_unique(const CaseStatement&          c,
                                  ir::Index                     sel,
                                  ir::Ref                       ty,
                                  uint32_t                      width,
                                  uint32_t                      key_width,
                                  const slang::ast::ASTContext& astCtx,
                                  bool                          no_match_report,
                                  ir::Builder&                  b) {
        std::vector<ir::Index> preds;
        preds.reserve(c.items.size());
        for (const CaseStatement::ItemGroup& item : c.items) {
            preds.push_back(lower_inside_item_pred(item, sel, ty, b));
        }
        emit_overlap_check(preds, case_banner(c), loc(c), b);
        dispatch_preds(c, 0, sel, width, key_width, astCtx, preds, no_match_report, b);
    }

    // `case ... inside` (12.5.4): set-membership matching via the inside
    // operator (11.4.13). A run of clean-constant singular labels jump-tables
    // via find_switch_run (shared with plain/casex/casez case); a range_list
    // member or the one-hot idiom's ElementSelect labels never form a run, so
    // those keep the existing predicate chain unchanged.
    void lower_case_inside(const CaseStatement& c, ir::Builder& b) {
        using Check = slang::ast::UniquePriorityCheck;
        const bool no_match_report =
          (c.check == Check::Priority || c.check == Check::Unique) && c.defaultCase == nullptr;
        const bool needs_overlap = c.check == Check::Unique || c.check == Check::Unique0;

        const CaseCompareType  ct        = common_inside_type(c);
        const ir::Ref          ty        = ct.ty;
        const uint32_t         key_width = ct.four ? 2 * ct.width : ct.width;
        const ir::Index        sel       = b.resize(lower_expr(c.expr, b), ty, loc(c.expr));
        slang::ast::ASTContext astCtx(*scope_, slang::ast::LookupLocation::max);

        if (needs_overlap) {
            lower_case_inside_unique(c, sel, ty, ct.width, key_width, astCtx, no_match_report, b);
            return;
        }
        const std::vector<std::vector<char>> keep = case_dedup(c, ct.width, astCtx);
        lower_case_inside_item(c, 0, sel, ty, ct.width, key_width, keep, astCtx, no_match_report, b);
    }

    // Priority-order case dedup (LRM 12.5). The first matching case_item wins,
    // so a later label that always evaluates identically to an earlier one is
    // dead -- its body can never run. A constant label's value is fixed, so a
    // later exact duplicate (=== at the common compare width) is always dead,
    // immune to any intervening side effect. Handles casez/casex too: an
    // identical label yields an identical match predicate regardless of its
    // wildcard bits.
    //
    // TODO: dedup non-constant duplicate labels (a repeated `k` / `a+b`). Only
    // safe when the label and every label between the two occurrences are
    // side-effect-free -- else an intervening f() or ++ could mutate the
    // variables it reads, or a conforming sim must still run the dropped label's
    // own effect (has_observable_effect + a pure-label memo cleared at any impure
    // label gates it). Dropped for now: rare, and the constant path is what the
    // downstream jump-table lowering needs.
    //
    // Skipped for unique/priority checks: a unique/unique0 overlap is a
    // reportable violation, so duplicate labels must survive for
    // lower_case_unique's predicate sum to detect them.
    //
    // `width` is the statement's single common compare width (from
    // common_case_type/common_inside_type) -- passed in rather than
    // re-derived here so this pass and find_switch_run's per-run key
    // extraction always agree on the same width as `sel`. A range_list
    // member (`case ... inside`, itself typed void) is skipped before eval:
    // it is never treated as a duplicate-constant candidate (a genuinely
    // repeated *range* is a missed dead-code opportunity, not a correctness
    // gap -- see find_switch_run, which never puts a range in a switch key
    // either).
    //
    // Returns keep[k][j] = whether item k's label j survives.
    std::vector<std::vector<char>> case_dedup(const CaseStatement&          c,
                                              uint32_t                      width,
                                              const slang::ast::ASTContext& astCtx) {
        std::vector<std::vector<char>> keep(c.items.size());
        for (size_t k = 0; k < c.items.size(); k++) {
            keep[k].assign(c.items[k].expressions.size(), 1);
        }
        if (c.check != slang::ast::UniquePriorityCheck::None) {
            return keep;
        }

        std::vector<slang::SVInt> seen_const;

        for (size_t k = 0; k < c.items.size(); k++) {
            const std::span<const Expression* const> exprs = c.items[k].expressions;
            for (size_t j = 0; j < exprs.size(); j++) {
                const Expression& e = *exprs[j];
                if (e.kind == ExpressionKind::ValueRange) {
                    continue;
                }
                slang::ast::EvalContext    ev(astCtx);
                const slang::ConstantValue cv = e.eval(ev);
                if (!cv.isInteger()) {
                    continue;
                }
                slang::SVInt v = cv.integer();
                if (v.getBitWidth() < width) {
                    v = v.extend(width, e.type->isSigned());
                }
                bool dup = false;
                for (const slang::SVInt& s : seen_const) {
                    if (exactlyEqual(s, v)) {
                        dup = true;
                        break;
                    }
                }
                if (dup) {
                    keep[k][j] = 0;
                } else {
                    seen_const.push_back(std::move(v));
                }
            }
        }
        return keep;
    }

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

    // Try to consume a maximal run of switch-eligible items starting at index
    // k (generalizes the old whole-statement-only build_switch_arms to a
    // sub-range, so one range/wildcard/non-constant item no longer disables
    // switch dispatch for the rest of the statement -- mirrors how rustc's
    // match lowering groups a maximal run of SwitchInt-compatible arms and
    // recurses into the "otherwise" branch for the rest).
    //
    // An item is eligible iff every label is a constant with no x/z bits
    // ("clean") -- the backend keys a clean value on its bare bits
    // ({may^must, must}), so this needs the packed key to fit 64 bits, checked
    // once for the whole statement via `key_width` (not per-run: a statement
    // too wide for a switch never forms any run at all, matching the old
    // whole-statement gate). The run stops at the first ineligible item; a
    // ValueRangeExpression label (`case ... inside`) always disqualifies its
    // item, so it always ends a run.
    //
    // Clean-and-constant is NOT enough on its own: casex/casez (CasexEq/
    // CasezEq, see lower_case_compare in LlvmBackend.cpp) wildcard on the
    // SELECTOR's own x/z bits too ("dc = a.z | b.z" etc., operand-symmetric),
    // which no fixed compile-time switch key can express -- an x/z selector
    // must still be able to match a clean casex/casez label, but a switch's
    // densified key makes any x/z selector land outside every case value.
    // WildEq (`case ... inside`'s singular labels) only wildcards the LABEL
    // operand, so a clean Inside label degenerates exactly to plain equality
    // and is switch-safe. So this is gated to Normal/Inside; casex/casez never
    // form a run (every call returns nullopt immediately), leaving their
    // existing chain-only lowering untouched.
    //
    // `keep`, when non-null (plain/priority dispatch), filters labels the
    // single whole-statement case_dedup pass already proved dead -- this
    // function never re-derives its own cross-item dedup in that mode, so a
    // duplicate straddling two different runs (or a run and a residual item)
    // is still resolved consistently by the one shared pass. When null
    // (unique/unique0 dispatch, which skips case_dedup so every item's label
    // survives for the overlap-check sum), a fresh set scoped to just this
    // call dedups keys for THIS run's own switch validity only: a duplicate
    // constant in an EARLIER run or residual item needs no cross-run
    // tracking, because that earlier item is always reached first by the
    // recursion regardless (dispatch skips a claimed key only because it
    // dispatches first, not because of any bookkeeping here) -- the overlap
    // itself is still reported by the separate, unconditional
    // emit_overlap_check pass over every item's own predicate, which this
    // function has no bearing on.
    //
    // Returns nullopt only when the run at k is empty (item k itself isn't
    // eligible). A non-nullopt run may still have empty `arms` (every label
    // in it deduped away, e.g. a run of items that all repeat an earlier
    // item's constant) -- callers must skip switch emission and recurse
    // directly at k + len in that case.
    std::optional<SwitchRun> find_switch_run(const CaseStatement&                  c,
                                             size_t                                k,
                                             uint32_t                              width,
                                             uint32_t                              key_width,
                                             const std::vector<std::vector<char>>* keep,
                                             const slang::ast::ASTContext&         astCtx) {
        if (key_width == 0 || key_width > 64 ||
            (c.condition != CaseStatementCondition::Normal && c.condition != CaseStatementCondition::Inside)) {
            return std::nullopt;
        }

        std::vector<SwitchArmPlan>             arms;
        ankerl::unordered_dense::set<uint64_t> local_seen; // only used when keep == nullptr.
        size_t                                 i = k;
        for (; i < c.items.size(); i++) {
            const CaseStatement::ItemGroup& item = c.items[i];
            std::vector<uint64_t>           keys;
            bool                            eligible = true;
            for (size_t j = 0; j < item.expressions.size(); j++) {
                const Expression* e = item.expressions[j];
                if (e->kind == ExpressionKind::ValueRange) {
                    eligible = false;
                    break;
                }
                if (keep != nullptr && !(*keep)[i][j]) {
                    continue; // already proven dead by the whole-statement case_dedup.
                }
                slang::ast::EvalContext    ev(astCtx);
                const slang::ConstantValue cv = e->eval(ev);
                if (!cv.isInteger() || cv.integer().hasUnknown()) {
                    eligible = false;
                    break;
                }
                slang::SVInt v = cv.integer();
                if (v.getBitWidth() < width) {
                    v = v.extend(width, e->type->isSigned());
                }
                const std::optional<uint64_t> u = v.as<uint64_t>();
                if (!u) {
                    eligible = false;
                    break;
                }
                if (keep != nullptr) {
                    // case_dedup already guarantees this key is unique statement-wide.
                    keys.push_back(*u);
                } else if (local_seen.insert(*u).second) {
                    keys.push_back(*u);
                }
            }
            if (!eligible) {
                break;
            }
            if (!keys.empty()) {
                arms.push_back({ std::move(keys), item.stmt });
            }
        }
        if (i == k) {
            return std::nullopt;
        }
        return SwitchRun{ i - k, std::move(arms) };
    }

    // Lower a switch run's surviving arms to region-backed SwitchArmBuilds,
    // shared by every chain flavor (Normal/casex/casez, case-inside,
    // unique/unique0 dispatch) that consumes a find_switch_run result.
    std::vector<ir::Builder::SwitchArmBuild> lower_switch_arm_bodies(const std::vector<SwitchArmPlan>& plan,
                                                                     ir::Builder&                      b) {
        std::vector<ir::Builder::SwitchArmBuild> arms;
        arms.reserve(plan.size());
        for (const SwitchArmPlan& ap : plan) {
            b.open_region();
            lower_stmt(*ap.body, b);
            const ir::ExtraSlice body = b.close_region();
            arms.push_back({ std::span<const uint64_t>(ap.keys), body });
        }
        return arms;
    }

    // A one-hot reverse-case plan: the base packed value and, per arm, the IR
    // bit position it selects and the body to run. `descending` picks Clz
    // (highest-bit priority) over Ctz (lowest-bit).
    struct OneHotPlan {
        const Expression*                                  base;
        std::vector<std::pair<uint64_t, const Statement*>> arms; // (IR bit, body)
        bool                                               descending;
        uint32_t                                           base_width;
    };

    // Detect the one-hot reverse-case idiom `case (1'b1)` where every arm is a
    // single-bit select `base[i]` of a common packed base with a constant index.
    // First arm in source order whose bit is a definite 1 wins (LRM 12.5). When
    // the arms' IR bit positions run monotonically -- ascending (lower Ctz) or
    // descending (Clz) -- source-order priority equals lowest/highest-set-bit
    // priority for ANY set-bit pattern, so it lowers to
    // `switch (ctz/clz(base)) { i_k -> arm_k }`: a jump table keyed on the
    // winning bit index (LLVM owns the table and permutes the arbitrary case
    // values). x/z bits are not definite 1, so they never match, matching `===`.
    //
    // TODO(unique): `unique`/`unique0 case (1'b1)` asserts one-hot (<= 1 bit
    // set), which makes ANY arm order safe (order is unobservable with one bit)
    // -- accept non-monotonic orders there once the unique/unique0 overlap
    // violation report lands (a TODO shared with the plain switch path).
    // TODO(repack): a non-monotonic plain case is not handled -- source-order
    // priority then differs from bit order under multiple simultaneous set bits.
    // A cheap gather re-packing the selected bits into source order (bit k =
    // base[i_k]) before Ctz would restore it; deferred (O(N) ops/eval, rare).
    std::optional<OneHotPlan> build_onehot_plan(const CaseStatement& c) {
        if (c.condition != CaseStatementCondition::Normal || c.check != slang::ast::UniquePriorityCheck::None) {
            return std::nullopt;
        }
        // Selector must be exactly the 1-bit constant 1.
        {
            slang::ast::ASTContext     ctx(*scope_, slang::ast::LookupLocation::max);
            slang::ast::EvalContext    ev(ctx);
            const slang::ConstantValue cv = c.expr.eval(ev);
            if (!cv.isInteger() || cv.integer().getBitWidth() != 1 || cv.integer().hasUnknown() ||
                cv.integer().as<uint64_t>().value_or(0) != 1) {
                return std::nullopt;
            }
        }

        const slang::ast::ValueSymbol*                     base_sym   = nullptr;
        const Expression*                                  base_expr  = nullptr;
        uint32_t                                           base_width = 0;
        std::vector<std::pair<uint64_t, const Statement*>> arms;
        for (const CaseStatement::ItemGroup& item : c.items) {
            if (item.expressions.size() != 1) {
                return std::nullopt; // grouped labels: fallback (see TODO(repack)).
            }
            const Expression& e = *item.expressions[0];
            if (e.kind != ExpressionKind::ElementSelect) {
                return std::nullopt;
            }
            const ElementSelectExpression& es = e.as<ElementSelectExpression>();
            if (es.value().kind != ExpressionKind::NamedValue) {
                return std::nullopt;
            }
            const slang::ast::ValueSymbol& sym = es.value().as<NamedValueExpression>().symbol;
            if (base_sym == nullptr) {
                base_sym   = &sym;
                base_expr  = &es.value();
                base_width = es.value().type->getBitWidth();
                if (base_width == 0 || !es.value().type->isIntegral()) {
                    return std::nullopt;
                }
            } else if (&sym != base_sym) {
                return std::nullopt; // arms must share one base signal.
            }
            if (!e.type->isIntegral() || e.type->getBitWidth() != 1) {
                return std::nullopt;
            }
            const std::optional<int32_t> decl = try_const_int(es.selector());
            if (!decl) {
                return std::nullopt;
            }
            const slang::ConstantRange range = packed_range_of(es.value());
            if (!range.containsPoint(*decl)) {
                return std::nullopt;
            }
            arms.push_back({ static_cast<uint64_t>(range.translateIndex(*decl)), item.stmt });
        }
        if (arms.size() < 2) {
            return std::nullopt;
        }

        // Monotonic in IR bit position: ascending -> Ctz, descending -> Clz.
        bool ascending = true, descending = true;
        for (size_t k = 1; k < arms.size(); k++) {
            ascending  = ascending && arms[k].first > arms[k - 1].first;
            descending = descending && arms[k].first < arms[k - 1].first;
        }
        if (!ascending && !descending) {
            return std::nullopt; // see TODO(unique) / TODO(repack).
        }
        return OneHotPlan{ base_expr, std::move(arms), !ascending, base_width };
    }

    void emit_onehot(const CaseStatement& c, const OneHotPlan& plan, ir::Builder& b) {
        const ir::Index base_val = lower_expr(*plan.base, b);
        ir::Index       selector = base_val;
        // Mask to the selected bits so a set base bit with no arm can't shadow a
        // higher-priority selected bit. Skipped when every base bit is an arm.
        if (plan.arms.size() != plan.base_width) {
            slang::SVInt       mask(plan.base_width, 0, false);
            const slang::SVInt one(plan.base_width, 1, false);
            for (const std::pair<uint64_t, const Statement*>& arm : plan.arms) {
                mask |= one.shl(static_cast<uint32_t>(arm.first));
            }
            const ir::Index mcst = b.constant(svint_to_ref(mask, lower_type(*plan.base->type)), loc(*plan.base));
            selector             = b.binary(ir::Inst::Tag::Band, base_val, mcst, loc(*plan.base));
        }
        const ir::Index key = b.unary(plan.descending ? ir::Inst::Tag::Clz : ir::Inst::Tag::Ctz, selector, loc(c.expr));

        std::vector<std::vector<uint64_t>>       keystore;
        std::vector<ir::Builder::SwitchArmBuild> arms;
        keystore.reserve(plan.arms.size());
        arms.reserve(plan.arms.size());
        for (const std::pair<uint64_t, const Statement*>& arm : plan.arms) {
            b.open_region();
            lower_stmt(*arm.second, b);
            const ir::ExtraSlice reg = b.close_region();
            keystore.push_back({ arm.first });
            arms.push_back({ std::span<const uint64_t>(keystore.back()), reg });
        }
        b.open_region();
        if (c.defaultCase != nullptr) {
            lower_stmt(*c.defaultCase, b);
        }
        const ir::ExtraSlice default_region = b.close_region();
        // key_width 0: the key here is a bit INDEX from ctz/clz, not the selector,
        // so its value space is not the thing fullness is asking about. A one-hot
        // case is full only if the selector is provably one-hot, which the switch
        // alone cannot say. Decline rather than answer the wrong question.
        b.switch_(key, arms, default_region, /*sel_width=*/0, /*sel_four=*/0, case_pragma_bits(c), loc(c.expr));
    }

    void lower_case(const CaseStatement& c, ir::Builder& b) {
        if (unwrap_conversion(c.expr).kind == ExpressionKind::TypeReference) {
            // type() case selector (LRM 6.23): a type reference is a compile-time
            // marker with no runtime value, so this resolves entirely at lowering
            // time via Type::isMatching, rather than through the packed-comparison
            // machinery below (which cannot represent a type-ref key). Not routed
            // through slang's own CaseStatement::getKnownBranch: that fold keys off
            // `c.expr`'s own (possibly Conversion-wrapped) ExpressionKind directly,
            // so a plain `case (type(x))` selector -- wrapped here just like any
            // other case selector -- would silently fail its TypeReference check.
            const slang::ast::Type& sel_ty = unwrap_conversion(c.expr).as<TypeReferenceExpression>().targetType;
            for (const auto& group : c.items) {
                for (const Expression* item : group.expressions) {
                    const Expression& ue = unwrap_conversion(*item);
                    if (ue.kind != ExpressionKind::TypeReference) {
                        fail("case statement over type() with a non-type() item is not supported");
                    }
                    if (ue.as<TypeReferenceExpression>().targetType.isMatching(sel_ty)) {
                        lower_stmt(*group.stmt, b);
                        return;
                    }
                }
            }
            if (c.defaultCase != nullptr) {
                lower_stmt(*c.defaultCase, b);
            }
            return;
        }
        if (is_string_expr(c.expr)) {
            // TODO: case over strings (labels compare with rt_string_cmp; the
            // common-type/resize machinery below is packed-only).
            fail("case statement over strings is not supported");
        }
        if (c.condition == CaseStatementCondition::Inside) {
            lower_case_inside(c, b);
            return;
        }
        check_case_pragmas(c);
        ir::Inst::Tag cmp;
        switch (c.condition) {
            case CaseStatementCondition::Normal:
                cmp = ir::Inst::Tag::CaseEq;
                break;
            case CaseStatementCondition::WildcardJustZ:
                cmp = ir::Inst::Tag::CasezEq;
                break;
            case CaseStatementCondition::WildcardXOrZ:
                cmp = ir::Inst::Tag::CasexEq;
                break;
            default:
                fail("unsupported case condition"); // unreachable: Inside handled above.
        }
        // unique / unique0 / priority (c.check) add the LRM 12.5.3 violation
        // checks; first-match execution is conforming for all of them.
        //   - no-match (priority or unique, no default): kind-0 report. unique0
        //     does NOT report no-match; a default can never no-match.
        //   - overlap (unique / unique0, >1 item matches): kind-1 report,
        //     detected by emit_overlap_check summing every item's own predicate
        //     unconditionally -- independent of how dispatch is structured, so
        //     a switch run's own key dedup (see find_switch_run) never needs to
        //     abandon the switch just because a duplicate constant exists
        //     somewhere in the statement.
        using Check = slang::ast::UniquePriorityCheck;
        const bool no_match_report =
          (c.check == Check::Priority || c.check == Check::Unique) && c.defaultCase == nullptr;
        const bool needs_overlap = c.check == Check::Unique || c.check == Check::Unique0;

        // The one-hot reverse-case idiom `case (1'b1)` over base[i] selects lowers
        // to ctz/clz + jump table (check==None only; unique/priority keep the
        // chain, see build_onehot_plan's TODO(unique)).
        if (std::optional<OneHotPlan> oh = build_onehot_plan(c)) {
            emit_onehot(c, *oh, b);
            return;
        }

        const CaseCompareType ct        = common_case_type(c);
        const ir::Ref         ty        = ct.ty;
        const uint32_t        key_width = ct.four ? 2 * ct.width : ct.width;
        // The selector is evaluated exactly once, up front (12.5 / 12.5.3).
        const ir::Index        sel = b.resize(lower_expr(c.expr, b), ty, loc(c.expr));
        slang::ast::ASTContext astCtx(*scope_, slang::ast::LookupLocation::max);

        // unique / unique0 need the eager overlap check; priority / plain use the
        // lazy first-match chain. Both segment switch-eligible runs internally
        // (find_switch_run), so a whole-statement all-clean-constant case still
        // reproduces one jump table as the degenerate single-run case.
        if (needs_overlap) {
            lower_case_unique(c, sel, cmp, ty, ct.width, key_width, astCtx, no_match_report, b);
            return;
        }
        const std::vector<std::vector<char>> keep = case_dedup(c, ct.width, astCtx);
        lower_case_item(c, 0, sel, cmp, ty, ct.width, key_width, keep, astCtx, no_match_report, b);
    }

    // Eager lowering for unique / unique0 (LRM 12.5.3). Unlike the lazy
    // first-match chain, every case_item predicate is evaluated once up front
    // (the LRM permits any-order eager evaluation for unique/unique0: the
    // case_expression is evaluated once before the items, items may be compared
    // in any order, and side effects "may cause nondeterministic results"). The
    // predicates are held in temps and reused for both the overlap check and the
    // first-match dispatch, so labels are never re-evaluated.
    //
    // Overlap: sum the 1-bit predicates; > 1 match is a uniqueness violation
    // (kind 1). The check is marked unlikely so the report stays off the hot
    // path. First-match dispatch and the no-match report (unique only) reuse the
    // temps and match the plain-case semantics exactly.
    void lower_case_unique(const CaseStatement&          c,
                           ir::Index                     sel,
                           ir::Inst::Tag                 cmp,
                           ir::Ref                       ty,
                           uint32_t                      width,
                           uint32_t                      key_width,
                           const slang::ast::ASTContext& astCtx,
                           bool                          no_match_report,
                           ir::Builder&                  b) {
        const size_t           n = c.items.size();
        std::vector<ir::Index> preds;
        preds.reserve(n);
        for (const CaseStatement::ItemGroup& item : c.items) {
            // A case_item's predicate is the OR of (selector <cmp> label) over its
            // labels; every item has at least one label. No dedup (a duplicate is
            // a reportable overlap, not a dead label).
            ir::Index pred{};
            bool      have = false;
            for (const Expression* e : item.expressions) {
                const ir::Index val = b.resize(lower_expr(*e, b), ty, loc(*e));
                const ir::Index one = b.binary(cmp, sel, val, loc(*e));
                pred                = have ? b.binary(ir::Inst::Tag::Lor, pred, one, loc(*e)) : one;
                have                = true;
            }
            preds.push_back(pred);
        }

        emit_overlap_check(preds, case_banner(c), loc(c), b);
        dispatch_preds(c, 0, sel, width, key_width, astCtx, preds, no_match_report, b);
    }

    // Emit the unique/unique0 overlap check (LRM 12.5.3 / 12.4.2) from precomputed
    // 1-bit predicate temps: sum them and, on an unlikely branch, report a kind-1
    // violation when more than one matched. The predicates are definite 2-state
    // (=== / a reduced if-condition never yields x), so the zero-extended 32-bit
    // sum is exact for any realistic arm count. Shared by the case and if paths.
    void emit_overlap_check(const std::vector<ir::Index>& preds,
                            const std::string&            banner,
                            ir::SourceLoc                 rloc,
                            ir::Builder&                  b) {
        const ir::Ref sumty = make_int_type(32, false, false);
        ir::Index     sum   = b.resize(preds[0], sumty, rloc);
        for (size_t k = 1; k < preds.size(); k++) {
            sum = b.binary(ir::Inst::Tag::Add, sum, b.resize(preds[k], sumty, rloc), rloc);
        }
        const ir::Index one_c   = b.constant(module_.pool.put_int(sumty, 1), rloc);
        const ir::Index overlap = b.binary(ir::Inst::Tag::Gt, sum, one_c, rloc);

        b.open_region();
        b.case_violation(banner, 1, rloc);
        const ir::ExtraSlice report_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice empty_region = b.close_region();
        b.cond(overlap, report_region, empty_region, rloc, /*unlikely=*/true);
    }

    // First-match dispatch for a unique/unique0 case, reusing the precomputed
    // predicate temps: item k's body runs when preds[k] is the first true one.
    // The terminal else (no item matched) runs the default, else emits the
    // no-match report when the caller requested it (unique, no default).
    //
    // Tries find_switch_run first, same as the plain/priority chain -- but
    // its switch is built fresh from `sel` (a switch case value has to be the
    // raw selector, not an equality-result boolean), never from `preds[k]`.
    // `preds` remains used only by the caller's emit_overlap_check; passing
    // `keep = nullptr` here means find_switch_run dedups a run's own keys
    // locally (unique/unique0 skip the whole-statement case_dedup, since a
    // dropped duplicate there would be a swallowed overlap violation) -- the
    // overlap itself is still reported by the separate, already-computed
    // `preds` sum regardless of which items a run's switch absorbs.
    void dispatch_preds(const CaseStatement&          c,
                        size_t                        k,
                        ir::Index                     sel,
                        uint32_t                      width,
                        uint32_t                      key_width,
                        const slang::ast::ASTContext& astCtx,
                        const std::vector<ir::Index>& preds,
                        bool                          no_match_report,
                        ir::Builder&                  b) {
        if (k == c.items.size()) {
            if (c.defaultCase != nullptr) {
                lower_stmt(*c.defaultCase, b);
            } else if (no_match_report) {
                b.case_violation(case_banner(c), 0, loc(c));
            }
            return;
        }

        if (std::optional<SwitchRun> run = find_switch_run(c, k, width, key_width, /*keep=*/nullptr, astCtx)) {
            if (run->arms.empty()) {
                dispatch_preds(c, k + run->len, sel, width, key_width, astCtx, preds, no_match_report, b);
                return;
            }
            const std::vector<ir::Builder::SwitchArmBuild> arms = lower_switch_arm_bodies(run->arms, b);
            b.open_region();
            dispatch_preds(c, k + run->len, sel, width, key_width, astCtx, preds, no_match_report, b);
            const ir::ExtraSlice default_region = b.close_region();
            // four-state is exactly `key_width != width`: the key encoding doubles
            // only for a 4-state selector.
            b.switch_(sel, arms, default_region, width, key_width != width ? 1u : 0u, case_pragma_bits(c), loc(c.expr));
            return;
        }

        b.open_region();
        lower_stmt(*c.items[k].stmt, b);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        dispatch_preds(c, k + 1, sel, width, key_width, astCtx, preds, no_match_report, b);
        const ir::ExtraSlice else_region = b.close_region();

        b.cond(preds[k], then_region, else_region, loc(*c.items[k].stmt));
    }

    // Emit the if-else chain for items[k..] into the current region: item k's
    // match test guards its body, with the rest of the chain (eventually the
    // default) as the else branch. Items are tested in textual order and the
    // first match wins; labels for items not yet reached are evaluated lazily,
    // inside the else regions, so they run only until a match is found.
    //
    // `report_viol` is set for a default-less priority/unique case: the terminal
    // else (reached only when no item matched) emits a no-match violation report
    // (LRM 12.5.3, kind 0). It is mutually exclusive with a default (a
    // default-less case has no default branch here). This is the lazy chain used
    // for priority / plain checks; unique/unique0 use the eager lower_case_unique.
    //
    // Tries find_switch_run at every step first: a run of clean-constant labels
    // jump-tables (generalizing the old whole-statement-only fast path to a
    // sub-range), with a non-constant/x-z-bearing item (or, for casex/casez,
    // any item at all -- see find_switch_run) falling through to the predicate
    // test below and recursing at k+1 as before.
    void lower_case_item(const CaseStatement&                  c,
                         size_t                                k,
                         ir::Index                             sel,
                         ir::Inst::Tag                         cmp,
                         ir::Ref                               ty,
                         uint32_t                              width,
                         uint32_t                              key_width,
                         const std::vector<std::vector<char>>& keep,
                         const slang::ast::ASTContext&         astCtx,
                         bool                                  report_viol,
                         ir::Builder&                          b) {
        if (k == c.items.size()) {
            if (c.defaultCase != nullptr) {
                lower_stmt(*c.defaultCase, b);
            } else if (report_viol) {
                b.case_violation(case_banner(c), 0, loc(c));
            }
            return;
        }

        if (std::optional<SwitchRun> run = find_switch_run(c, k, width, key_width, &keep, astCtx)) {
            if (run->arms.empty()) {
                lower_case_item(c, k + run->len, sel, cmp, ty, width, key_width, keep, astCtx, report_viol, b);
                return;
            }
            const std::vector<ir::Builder::SwitchArmBuild> arms = lower_switch_arm_bodies(run->arms, b);
            b.open_region();
            lower_case_item(c, k + run->len, sel, cmp, ty, width, key_width, keep, astCtx, report_viol, b);
            const ir::ExtraSlice default_region = b.close_region();
            // four-state is exactly `key_width != width`: the key encoding doubles
            // only for a 4-state selector.
            b.switch_(sel, arms, default_region, width, key_width != width ? 1u : 0u, case_pragma_bits(c), loc(c.expr));
            return;
        }

        const CaseStatement::ItemGroup& item = c.items[k];

        // Match predicate: OR of (selector <cmp> label) over the group's labels,
        // skipping labels dropped by case_dedup.
        ir::Index pred{};
        bool      have = false;
        for (size_t j = 0; j < item.expressions.size(); j++) {
            if (!keep[k][j]) {
                continue;
            }
            const Expression* e   = item.expressions[j];
            const ir::Index   val = b.resize(lower_expr(*e, b), ty, loc(*e));
            const ir::Index   one = b.binary(cmp, sel, val, loc(*e));
            pred                  = have ? b.binary(ir::Inst::Tag::Lor, pred, one, loc(*e)) : one;
            have                  = true;
        }
        if (!have) {
            // No surviving label (empty group, or every label deduped away): the
            // body is unreachable, so continue the chain in the current region.
            lower_case_item(c, k + 1, sel, cmp, ty, width, key_width, keep, astCtx, report_viol, b);
            return;
        }

        b.open_region();
        lower_stmt(*item.stmt, b);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        lower_case_item(c, k + 1, sel, cmp, ty, width, key_width, keep, astCtx, report_viol, b);
        const ir::ExtraSlice else_region = b.close_region();

        b.cond(pred, then_region, else_region, loc(*item.stmt));
    }

    // randcase (LRM 18.16): take one branch at random, weighted. Every weight is
    // evaluated exactly once and the sum is formed with unsigned addition at the
    // widest weight's precision -- 18.16 makes each summand unsigned, so a signed
    // weight is reinterpreted rather than sign-extended, and a sum that does not
    // fit that precision wraps. One $urandom_range draw in [0, sum-1] then picks
    // the first branch whose cumulative weight passes it, so a zero-weight branch
    // is never taken and an all-zero sum takes no branch at all (18.16 leaves the
    // warning for that case optional; Clotho does not emit one).
    void lower_randcase(const slang::ast::RandCaseStatement& rc, ir::Builder& b) {
        const ir::SourceLoc l = loc(rc);
        if (fn_ctx_ != nullptr) {
            // TODO: randcase inside a function/task/fork child/action block needs
            // the caller's RNG threaded through the call ABI (the $urandom gap).
            fail("randcase inside a function/task is not supported yet (no per-process RNG "
                 "in the call frame); use it directly in a process");
        }
        if (rc.items.empty()) {
            return;
        }

        uint32_t width = 1;
        for (const slang::ast::RandCaseStatement::Item& item : rc.items) {
            width = std::max(width, item.expr->type->getBitWidth());
        }
        if (width > 32) {
            // TODO: a wider sum needs the LRM's several-draw scheme, stitching
            // multiple $urandom_range results into one number (LRM 18.16).
            fail("randcase with a weight wider than 32 bits is not supported");
        }

        // The weight domain is 2-state: an x/z weight bit reads as 0, which is how
        // $urandom_range already treats its own operands (18.16 does not define a
        // 4-state weight).
        const ir::Ref          wty = make_int_type(width, false, false);
        std::vector<ir::Index> weights;
        weights.reserve(rc.items.size());
        for (const slang::ast::RandCaseStatement::Item& item : rc.items) {
            weights.push_back(b.resize(lower_expr(*item.expr, b), wty, loc(*item.expr)));
        }

        ir::Index sum = weights[0];
        for (size_t k = 1; k < weights.size(); k++) {
            sum = b.binary(ir::Inst::Tag::Add, sum, weights[k], l);
        }

        // The draw is guarded, not clamped: with a zero sum there is no branch to
        // take, and $urandom_range(-1, 0) would otherwise draw over the full range
        // (and consume a value from the process stream).
        const ir::Ref   u32  = make_int_type(32, false, false);
        const ir::Index zero = b.constant(module_.pool.put_int(wty, 0), l);
        b.open_region();
        const ir::Index draw = b.urandom_range(
          b.binary(ir::Inst::Tag::Sub, b.resize(sum, u32, l), b.constant(module_.pool.put_int(u32, 1), l), l),
          b.constant(module_.pool.put_int(u32, 0), l),
          l);
        lower_randcase_arm(rc, 0, zero, draw, weights, u32, b);
        const ir::ExtraSlice pick_region = b.close_region();
        b.open_region();
        const ir::ExtraSlice none_region = b.close_region();
        b.cond(b.binary(ir::Inst::Tag::Ne, sum, zero, l), pick_region, none_region, l);
    }

    // One arm of the randcase chain: item k runs when the draw is below its
    // cumulative weight and no earlier arm claimed it. The cumulative sums carry
    // the same wrapping unsigned precision as the total and are widened to 32 bits
    // only to meet the draw, which is below the total -- so the terminal else is
    // unreachable for a nonzero total.
    void lower_randcase_arm(const slang::ast::RandCaseStatement& rc,
                            size_t                               k,
                            ir::Index                            acc,
                            ir::Index                            draw,
                            const std::vector<ir::Index>&        weights,
                            ir::Ref                              u32,
                            ir::Builder&                         b) {
        if (k == weights.size()) {
            return;
        }
        const ir::SourceLoc l    = loc(*rc.items[k].stmt);
        const ir::Index     next = b.binary(ir::Inst::Tag::Add, acc, weights[k], l);
        const ir::Index     pred = b.binary(ir::Inst::Tag::Lt, draw, b.resize(next, u32, l), l);

        b.open_region();
        lower_stmt(*rc.items[k].stmt, b);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        lower_randcase_arm(rc, k + 1, next, draw, weights, u32, b);
        const ir::ExtraSlice else_region = b.close_region();

        b.cond(pred, then_region, else_region, l);
    }

    // -- System tasks --

    // Lower a $system shell-exec call (LRM §20.17.1), returning the i32 result
    // (the raw system() return). Shared by the task-statement and function-call
    // forms. Gated by allow_system_: Off refuses it at compile time (no exec
    // code is emitted); Const requires the command to constant-fold at
    // elaboration — which proves it cannot depend on any runtime input, since
    // plusargs / file contents / $random are not constant-evaluable; Full allows
    // a runtime-computed command. Default-off is a deliberate, security-motivated
    // deviation from LRM compliance (see LRM_NOTES.md).
    ir::Index lower_system_call(const CallExpression& call, ir::Builder& b) {
        const ir::SourceLoc l    = loc(call);
        const auto          args = call.arguments();
        if (args.size() > 1) {
            fail("$system expects at most one argument (a command string)");
        }
        if (allow_system_ == ir::SystemAccess::Off) {
            fail("$system requires --allow-system=const or --allow-system=full "
                 "(shell command execution is disabled by default)");
        }
        if (args.empty()) {
            // No-arg $system(): exec system(NULL). The command operand is an
            // unused empty-byte constant (has_arg = 0 tells the runtime to pass
            // NULL).
            const ir::Index empty = b.constant(module_.pool.put_int(make_int_type(8, false, false), 0), l);
            return b.system(empty, /*has_arg=*/0, l);
        }
        const Expression& cmd = *args[0];
        if (allow_system_ == ir::SystemAccess::Const) {
            slang::ast::ASTContext  actx(*scope_, slang::ast::LookupLocation::max);
            slang::ast::EvalContext ectx(actx);
            if (cmd.eval(ectx).bad()) {
                fail("$system with --allow-system=const requires a constant command "
                     "string; use --allow-system=full for a runtime-computed command");
            }
        }
        return b.system(lower_string_arg(cmd, b), /*has_arg=*/1, l);
    }

    void lower_call(const CallExpression& call, ir::Builder& b) {
        if (!call.isSystemCall()) {
            // A user subroutine invoked as a statement: a function (void, or a
            // non-void whose result is discarded) or a task enable. Lower for side
            // effects; lower_user_call routes a task to lower_task_call.
            lower_user_call(call, b);
            return;
        }
        const std::string_view name = call.getSubroutineName();
        // A string method used as a statement (s.putc(i, c); the others are
        // legal-but-pointless): lower for its effect, discard the value.
        if (!name.empty() && name[0] != '$' && !call.arguments().empty() && is_string_expr(*call.arguments()[0])) {
            lower_string_method(name, call, b);
            return;
        }
        // A container method as a statement (arr.delete(), push/pop/insert, a
        // manipulation method whose result is unused): lower for effect, discard
        // the value.
        if (lower_container_method(call, b, loc(call))) {
            return;
        }
        if (const char rx = display_radix(name, "$display")) {
            lower_display(call, /*newline=*/true, b, rx);
            return;
        }
        if (const char rx = display_radix(name, "$write")) {
            lower_display(call, /*newline=*/false, b, rx);
            return;
        }
        if (const char rx = display_radix(name, "$strobe")) {
            lower_strobe(call, b, rx, /*fd_arg=*/false);
            return;
        }
        if (const char rx = display_radix(name, "$fstrobe")) {
            lower_strobe(call, b, rx, /*fd_arg=*/true);
            return;
        }
        if (const char rx = display_radix(name, "$monitor")) {
            lower_monitor(call, b, rx, /*fd_arg=*/false);
            return;
        }
        if (const char rx = display_radix(name, "$fmonitor")) {
            lower_monitor(call, b, rx, /*fd_arg=*/true);
            return;
        }
        if (name == "$monitoron" || name == "$monitoroff") {
            b.monitor_enable(name == "$monitoron", loc(call));
            return;
        }
        if (const char rx = display_radix(name, "$fdisplay")) {
            lower_fdisplay(call, /*newline=*/true, b, rx);
            return;
        }
        if (const char rx = display_radix(name, "$fwrite")) {
            lower_fdisplay(call, /*newline=*/false, b, rx);
            return;
        }
        if (const char rx = display_radix(name, "$swrite")) {
            lower_sformat(call, /*is_sformat=*/false, b, rx);
            return;
        }
        if (name == "$sformat") {
            lower_sformat(call, /*is_sformat=*/true, b);
            return;
        }
        if (name == "$fclose") {
            if (call.arguments().size() != 1) {
                fail("$fclose requires a single file-descriptor argument");
            }
            b.fclose(lower_expr(*call.arguments()[0], b), loc(call));
            return;
        }
        if (name == "$fgets" || name == "$fgetc" || name == "$ungetc" || name == "$feof" || name == "$ftell" ||
            name == "$fseek" || name == "$rewind" || name == "$ferror" || name == "$fscanf" || name == "$sscanf" ||
            name == "$fread" || name == "$test$plusargs" || name == "$value$plusargs") {
            // File read / positioning / error / scan functions, and plusargs,
            // used in statement position: lower for the side effect (file
            // position, write-back) and drop the result.
            lower_sysfunc(call, b);
            return;
        }
        if (name == "$system") {
            // Task form: run the command, discard the return value.
            lower_system_call(call, b);
            return;
        }
        if (name == "$finish" || name == "$stop") {
            // Both end the simulation and exit. LRM §20.2 defines $stop as
            // suspending the run (vs $finish exiting to the OS) and mandates no
            // interactive mode; Clotho cannot resume a suspended run, so a
            // suspend-forever equals exit and the two are treated identically
            // apart from the banner's task name.
            //
            // The optional 0/1/2 argument selects the exit-message verbosity
            // (LRM Table 20-1); slang guarantees it is a constant, defaulting to
            // 1 when omitted. The runtime prints the banner (time + location) for
            // level >= 1.
            uint32_t level = 1;
            if (!call.arguments().empty()) {
                slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
                slang::ast::EvalContext    ectx(actx);
                const slang::ConstantValue cv = call.arguments()[0]->eval(ectx);
                if (cv.isInteger()) {
                    level = cv.integer().as<uint32_t>().value_or(1);
                }
            }
            b.finish(finish_banner(call, name), level, loc(call));
            return;
        }
        if (name == "$info" || name == "$warning" || name == "$error" || name == "$fatal") {
            lower_severity_task(call, name, b);
            return;
        }
        if (name == "$fflush") {
            // No-argument form flushes every open output buffer; the runtime reads
            // a 0 descriptor as "flush all" (LRM §21.3.6). The single-argument form
            // flushes one MCD / FD.
            ir::Index handle;
            if (call.arguments().empty()) {
                const ir::Ref u32 = make_int_type(32, false, false);
                handle            = b.constant(module_.pool.put_int(u32, 0), loc(call));
            } else {
                handle = lower_expr(*call.arguments()[0], b);
            }
            b.fflush(handle, loc(call));
            return;
        }
        if (name == "$printtimescale") {
            lower_printtimescale(call, b);
            return;
        }
        if (name == "$timeformat") {
            lower_timeformat(call, b);
            return;
        }
        if (name == "$readmemh" || name == "$readmemb") {
            lower_readmem(call, name == "$readmemh", b);
            return;
        }
        if (name == "$dumpfile") {
            // $dumpfile(name) (LRM §21.7.1.1): set the output path.
            if (call.arguments().size() != 1) {
                fail("$dumpfile requires one filename argument");
            }
            b.dump_file(lower_expr(*call.arguments()[0], b), loc(call));
            return;
        }
        if (name == "$dumpvars") {
            lower_dumpvars(call, b);
            return;
        }
        if (name == "$dumpoff") {
            b.dump_control(ir::Inst::Tag::DumpOff, loc(call));
            return;
        }
        if (name == "$dumpon") {
            b.dump_control(ir::Inst::Tag::DumpOn, loc(call));
            return;
        }
        if (name == "$dumpall") {
            b.dump_control(ir::Inst::Tag::DumpAll, loc(call));
            return;
        }
        if (name == "$dumpflush") {
            b.dump_control(ir::Inst::Tag::DumpFlush, loc(call));
            return;
        }
        if (name == "$dumplimit") {
            // $dumplimit(n) (LRM §21.7.1.5): cap the dump file at n bytes.
            if (call.arguments().size() != 1) {
                fail("$dumplimit requires one byte-count argument");
            }
            b.dump_limit(lower_expr(*call.arguments()[0], b), loc(call));
            return;
        }
        if (name == "$cast") {
            // Task form (LRM 6.24.2): performs the conditional assignment; the
            // success result is discarded (the failed-cast runtime fatal is a
            // documented follow-up — see lower_sysfunc). Shares the function logic.
            (void)lower_sysfunc(call, b);
            return;
        }
        if (is_assert_control_task(name)) {
            // LRM 20.12. slang registers all ten names on one AssertControlTask,
            // so the arity and the shape of every argument are already checked.
            lower_assert_control(name, call, b);
            return;
        }
        fail("unsupported system task '" + std::string(name) + "'");
    }

    // $dumpvars (LRM §21.7.1.3). Phase 0 supports only the whole-design form:
    // $dumpvars, $dumpvars(0), or $dumpvars(0, <top>...) whose listed scopes are
    // exactly the design's top-module instances (so the request equals the whole
    // design). A level > 0 limits hierarchy depth and any other scope / variable
    // argument selects a subset; both are deferred (docs/VCD.md, sparse dumping) and
    // loud-fail rather than dumping the wrong set.
    void lower_dumpvars(const CallExpression& call, ir::Builder& b) {
        const auto args = call.arguments();
        if (!args.empty()) {
            const std::optional<int32_t> level = try_const_int(*args[0]);
            if (!level.has_value() || *level != 0) {
                fail("$dumpvars with a nonzero level is not supported (whole-design dump only)");
            }
            if (args.size() > 1) {
                const auto                             tops = scope_->getCompilation().getRoot().topInstances;
                std::vector<const slang::ast::Symbol*> listed;
                for (size_t k = 1; k < args.size(); ++k) {
                    const auto* as = args[k]->as_if<slang::ast::ArbitrarySymbolExpression>();
                    if (as == nullptr || as->symbol->kind != slang::ast::SymbolKind::Instance) {
                        fail("$dumpvars of a scope/variable subset is not supported (whole-design dump only)");
                    }
                    bool is_top = false;
                    for (const slang::ast::InstanceSymbol* t : tops) {
                        if (t == as->symbol.get()) {
                            is_top = true;
                            break;
                        }
                    }
                    if (!is_top) {
                        fail("$dumpvars of a non-top scope is not supported (whole-design dump only)");
                    }
                    listed.push_back(as->symbol.get());
                }
                // The list must cover every top, else the whole-design dump would be
                // a superset of what was requested.
                for (const slang::ast::InstanceSymbol* top : tops) {
                    bool covered = false;
                    for (const slang::ast::Symbol* l : listed) {
                        if (l == top) {
                            covered = true;
                            break;
                        }
                    }
                    if (!covered) {
                        fail("$dumpvars must list every top module to dump the whole design");
                    }
                }
            }
        }
        b.dump_vars(loc(call));
    }

    // $readmemh / $readmemb (LRM §21.4): load a file into an unpacked-array memory.
    // Forms: (file, mem), (file, mem, start), (file, mem, start, finish). The memory
    // must be a whole unpacked array (a plain name or hierarchical reference); the
    // filename is a string literal, string-typed expression, or integral value
    // holding packed ASCII (LRM §21.4), and the optional address bounds are general
    // runtime values.
    void lower_readmem(const CallExpression& call, bool hex, ir::Builder& b) {
        const auto args = call.arguments();
        if (args.size() < 2 || args.size() > 4) {
            fail("$readmem requires 2 to 4 arguments");
        }
        // slang (post-8.0) binds the memory as a system-task output argument: an
        // AssignmentExpression whose left side is the target lvalue, the same
        // shape a user task's output actual has. Unwrap to the target.
        const Expression* mem_arg = args[1];
        if (mem_arg->kind == ExpressionKind::Assignment) {
            mem_arg = &mem_arg->as<AssignmentExpression>().left();
        }
        const Expression& mem = *mem_arg;
        const auto*       vsb = mem.as_if<slang::ast::ValueExpressionBase>();
        if (vsb == nullptr || mem.type->getCanonicalType().as_if<slang::ast::FixedSizeUnpackedArrayType>() == nullptr) {
            // TODO: a sliced memory target (mem[a:b]) or a multidimensional slice.
            fail("$readmem target must be a whole unpacked-array memory");
        }
        const ir::Signal target     = signal_of(vsb->symbol);
        const ir::Index  filename   = lower_expr(*args[0], b);
        ir::Index        start      = filename; // placeholder; unused unless has_start
        ir::Index        finish     = filename;
        const bool       has_start  = args.size() >= 3;
        const bool       has_finish = args.size() >= 4;
        if (has_start) {
            start = lower_expr(*args[2], b);
        }
        if (has_finish) {
            finish = lower_expr(*args[3], b);
        }
        b.read_mem(target, filename, start, finish, hex, has_start, has_finish, loc(call));
    }

    // $timeformat(units, precision, suffix, min_width): set the %t format for all
    // later %t specifiers (LRM §20.4.3). units / precision / min_width are general
    // runtime rvalues; the suffix must be a string literal.
    void lower_timeformat(const CallExpression& call, ir::Builder& b) {
        const auto args = call.arguments();
        // The no-argument form resets to the defaults; slang accepts it but
        // Clotho's runtime default is already seeded at startup, so it is unused
        // in practice. Require the full four-argument form for now.
        // TODO: the zero-argument $timeformat resets to the LRM default values.
        if (args.size() != 4) {
            fail("$timeformat requires four arguments (units, precision, suffix, min_width)");
        }

        // The suffix must be a literal string: dynamic string values have no
        // runtime representation yet, so only a compile-time literal is passed to
        // the runtime as (ptr, len).
        // TODO: a non-literal suffix (a string variable / expression) needs full
        // dynamic string support, which Clotho lacks.
        const Expression* suffix = args[2];
        while (suffix->kind == ExpressionKind::Conversion) {
            suffix = &suffix->as<ConversionExpression>().operand();
        }
        if (suffix->kind != ExpressionKind::StringLiteral) {
            fail("$timeformat suffix must be a string literal");
        }

        const ir::Index units     = lower_expr(*args[0], b);
        const ir::Index precision = lower_expr(*args[1], b);
        const ir::Index min_width = lower_expr(*args[3], b);
        b.timeformat(units, precision, suffix->as<StringLiteral>().getValue(), min_width, loc(call));
    }

    // $printtimescale [hier]: print "Time scale of (<path>) is <unit> / <prec>"
    // for a scope (LRM §21.3.1.2). With no argument the scope is the calling
    // module; the timescale and path are compile-time constants, so this folds to
    // a literal $display.
    void lower_printtimescale(const CallExpression& call, ir::Builder& b) {
        // TODO: a hierarchical-name argument selects another scope's timescale;
        // resolving it needs cross-hierarchy lookup, which Clotho lacks.
        if (!call.arguments().empty()) {
            fail("$printtimescale with a scope argument is not supported");
        }
        const auto ts = scope_->getTimeScale();
        if (!ts) {
            // TODO: a scope with no timescale prints the simulator default; Clotho
            // has no unitless $printtimescale text yet.
            fail("$printtimescale requires a timescale");
        }
        const std::string text = "Time scale of (" + instance_path() + ") is " + ts->toString();
        b.display(text, /*newline=*/true, {}, loc(call));
    }

    // Lower a #delay amount, scaled from the module's time unit to wheel ticks.
    // The unit multiplier is a compile-time constant; widen to 64 bits and
    // multiply so a large unit (e.g. seconds against fs precision) cannot
    // overflow the amount's declared width. An integer delay times the unit is
    // always an exact multiple of the tick (LRM §3.14), so no rounding is needed.
    ir::Index scaled_delay(const Expression& amount, ir::Builder& b) {
        const ir::SourceLoc l   = loc(amount);
        const ir::Ref       u64 = make_int_type(64, false, false);

        // Real (fractional) delay (LRM 3.14 / 22.7): round to this module's time
        // precision, then scale to ticks. The wheel tick is the design-wide GCD of
        // all units and every real-bearing module's precision (design_tick_fs), so
        // unit/precision and precision/tick are both exact integers and the tick
        // grid represents the rounded value exactly. Constant-fold below collapses
        // a literal `#1.5` to a single tick constant; a runtime real delay costs
        // one round (FtoI, half away from zero — LRM 6.12.1) and an integer
        // multiply. time_mul_ == unit/precision * prec_over_tick_, so recover the
        // unit/precision factor by division.
        if (amount.type->isFloating()) {
            const ir::Index rv             = lower_expr(amount, b);
            const uint64_t  unit_over_prec = prec_over_tick_ != 0 ? time_mul_ / prec_over_tick_ : 1;
            ir::Index       scaled         = rv;
            if (unit_over_prec > 1) {
                const ir::Index m =
                  b.constant(module_.pool.put_real(module_.pool.real_type, static_cast<double>(unit_over_prec)), l);
                scaled = b.binary(ir::Inst::Tag::FMul, rv, m, l);
            }
            ir::Index ticks = b.float_cvt(ir::Inst::Tag::FtoI, scaled, u64, l);
            if (prec_over_tick_ > 1) {
                const ir::Index m = b.constant(module_.pool.put_int(u64, prec_over_tick_), l);
                ticks             = b.binary(ir::Inst::Tag::Mul, ticks, m, l);
            }
            return ticks;
        }

        const ir::Index v = lower_expr(amount, b);
        if (time_mul_ <= 1) {
            return v;
        }
        const ir::Index mul = b.constant(module_.pool.put_int(u64, time_mul_), l);

        return b.binary(ir::Inst::Tag::Mul, b.resize(v, u64, l), mul, l);
    }

    // Lower a string-valued system-task argument (a $fopen filename / mode, a
    // $sscanf source). slang types these as the dynamic `string` type, wrapping a
    // string literal in a string conversion; strip those conversions to recover
    // the packed byte vector (byte 0 = last character) whenever the underlying
    // value is packed. A genuine dynamic-string value is lowered to its rt_string
    // handle — the backend (spill_ascii_arg / $readmem / $dumpfile) reads its
    // bytes in natural order via rt_string_data/len, so both forms are accepted.
    ir::Index lower_string_arg(const Expression& expr, ir::Builder& b) {
        const Expression* e = &expr;
        while (e->kind == ExpressionKind::Conversion && e->type->getCanonicalType().isString()) {
            e = &e->as<ConversionExpression>().operand();
        }
        return lower_expr(*e, b);
    }

    // Count the non-suppressed conversions in a $fscanf / $sscanf format literal,
    // rejecting unsupported conversion characters. Mirrors the runtime scanner: a
    // leading '*' suppresses (consumes no arg), an optional field width follows,
    // then the conversion char. Blocks %f/%e/%g (no reals) and %v/%m/%t/%u/%z.
    size_t count_scan_conversions(std::string_view fmt) {
        size_t n = 0;
        for (size_t i = 0; i < fmt.size(); ++i) {
            if (fmt[i] != '%') {
                continue;
            }
            ++i;
            if (i >= fmt.size()) {
                break;
            }
            if (fmt[i] == '%') {
                continue;
            }
            bool suppress = false;
            if (fmt[i] == '*') {
                suppress = true;
                ++i;
            }
            while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') {
                ++i;
            }
            if (i >= fmt.size()) {
                break;
            }
            switch (fmt[i]) {
                case 'd':
                case 'o':
                case 'b':
                case 'h':
                case 'x':
                case 'c':
                case 's':
                    break;
                default:
                    // TODO: %f/%e/%g need real support; %v/%m/%t/%u/%z unimplemented.
                    fail(std::string("$fscanf / $sscanf conversion %") + fmt[i] + " is not supported");
            }
            if (!suppress) {
                ++n;
            }
        }
        return n;
    }

    // Lower $fscanf / $sscanf (LRM §21.3.4): the source is the first argument (an
    // FD for $fscanf, a string for $sscanf), the format is the second (a string
    // literal), and the rest are output lvalues, one per conversion.
    ir::Index lower_scanf(const CallExpression& call, bool is_sscanf, ir::Builder& b, ir::SourceLoc l) {
        const auto args = call.arguments();
        if (args.size() < 2) {
            fail("$fscanf / $sscanf requires a source and a format string");
        }
        const Expression* fmt_e = args[1];
        while (fmt_e->kind == ExpressionKind::Conversion) {
            fmt_e = &fmt_e->as<ConversionExpression>().operand();
        }
        if (fmt_e->kind != ExpressionKind::StringLiteral) {
            // TODO: a runtime (non-literal) format string needs dynamic string support.
            fail("$fscanf / $sscanf format must be a string literal");
        }
        const std::string_view fmt      = fmt_e->as<StringLiteral>().getValue();
        const size_t           want     = count_scan_conversions(fmt);
        const auto             out_args = args.subspan(2);
        if (out_args.size() != want) {
            fail("$fscanf / $sscanf has " + std::to_string(want) + " conversion(s) but " +
                 std::to_string(out_args.size()) + " output argument(s)");
        }
        // The source lowers as a value (FD) or a packed string ($sscanf).
        const ir::Index        source = is_sscanf ? lower_string_arg(*args[0], b) : lower_expr(*args[0], b);
        std::vector<ir::Index> outs;
        outs.reserve(out_args.size());
        for (const Expression* a : out_args) {
            outs.push_back(lower_lvalue(*a, b));
        }
        return b.scanf(source, is_sscanf, fmt, outs, l);
    }

    // An enum member in declaration order: its constant value and source name.
    struct EnumMember {
        slang::SVInt     value;
        std::string_view name;
    };

    // Collect an enum type's members in declaration order (LRM 6.19: the order
    // the methods first/last/next/prev/name walk). Every member value is a clean
    // compile-time constant of the base type.
    std::vector<EnumMember> enum_members(const slang::ast::EnumType& et) {
        std::vector<EnumMember> members;
        for (const slang::ast::EnumValueSymbol& ev : et.values()) {
            members.push_back({ ev.getValue().integer(), ev.name });
        }
        return members;
    }

    // An enum's name table for `enum_name`: each member's value as its must-plane
    // bytes plus its source name. The value buffers must outlive the builder call,
    // so they travel with the rows; `valbufs` is reserved up front so the spans in
    // `rows` never dangle behind a reallocation.
    struct EnumNameTable {
        std::vector<std::vector<uint8_t>>     valbufs;
        std::vector<ir::Builder::EnumNameRow> rows;
    };

    EnumNameTable enum_name_table(const slang::ast::EnumType& et) {
        // Each member value becomes its must-plane bytes ((width+7)/8), so a base
        // wider than 64 bits round-trips; the runtime byte-compares.
        const std::vector<EnumMember> members = enum_members(et);
        const uint32_t                width   = et.bitWidth;
        const uint32_t                vbytes  = (width + 7) / 8;
        const uint32_t                words   = (width + 63) / 64;
        EnumNameTable                 tbl;
        tbl.valbufs.reserve(members.size());
        tbl.rows.reserve(members.size());
        for (const EnumMember& m : members) {
            const slang::SVInt&   v      = m.value;
            const uint64_t*       raw    = v.getRawPtr();
            const bool            unk    = v.hasUnknown();
            const uint32_t        vwords = (static_cast<uint32_t>(v.getBitWidth()) + 63) / 64;
            std::vector<uint64_t> vplane(std::max(words, vwords), 0);
            for (uint32_t i = 0; i < vwords; ++i) {
                // VPI aval (must plane): value bits, with unknown bits cleared.
                vplane[i] = unk ? (raw[i] ^ raw[vwords + i]) : raw[i];
            }
            std::vector<uint8_t> vb(vbytes, 0);
            std::memcpy(vb.data(), vplane.data(), vbytes);
            tbl.valbufs.push_back(std::move(vb));
            tbl.rows.push_back({ std::span<const uint8_t>(tbl.valbufs.back()), m.name });
        }
        return tbl;
    }

    // Lower an enum method (LRM 6.19.2-6.19.5). The receiver is arguments()[0].
    ir::Index lower_enum_method(std::string_view            name,
                                const slang::ast::EnumType& et,
                                const CallExpression&       call,
                                ir::Builder&                b,
                                ir::SourceLoc               l) {
        const std::vector<EnumMember> members = enum_members(et);
        const ir::Ref                 base_ty = lower_type(et);

        // num(): the member count (LRM 6.19.4), an int, independent of the value.
        if (name == "num") {
            return b.constant(module_.pool.put_int(lower_type(*call.type), members.size()), l);
        }
        // first()/last(): the first/last member value (LRM 6.19.5), constant.
        if (name == "first") {
            return b.constant(svint_to_ref(members.front().value, base_ty), l);
        }
        if (name == "last") {
            return b.constant(svint_to_ref(members.back().value, base_ty), l);
        }

        // name() (LRM 6.19.2): the source name of the matching member, or "" if
        // the value is not a member. Delegated to a runtime scan of a per-type
        // member table (a string result rules out a frontend select).
        if (name == "name") {
            // `.name()` yields "" for a non-member value (LRM 6.19.2), so no
            // format fallback — that is `%p`'s rule, not this method's.
            const EnumNameTable tbl = enum_name_table(et);
            return b.enum_name(lower_expr(*call.arguments()[0], b), tbl.rows,
                               /*fmt_fallback=*/false, l);
        }

        // next(N)/prev(N) (LRM 6.19.5): the Nth member after/before the current
        // one in declaration order, wrapping. N is an optional constant (default
        // 1); a non-member receiver yields X (matches iverilog; LRM leaves it
        // undefined). Lowered as a branchless packed select chain over the member
        // set — an integer select, so any base width works.
        if (name == "next" || name == "prev") {
            int64_t step = 1;
            if (call.arguments().size() >= 2) {
                slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
                slang::ast::EvalContext    ectx(actx);
                const slang::ConstantValue cv = call.arguments()[1]->eval(ectx);
                if (!cv.isInteger()) {
                    // TODO: a runtime (non-constant) step needs value->index lookup
                    // plus modular index arithmetic; rare, so reject for now.
                    fail("enum next/prev with a non-constant step is not supported");
                }
                step = cv.integer().as<int64_t>().value_or(0);
            }

            const int64_t num   = static_cast<int64_t>(members.size());
            const int64_t delta = (name == "next") ? step : -step;
            const auto    wrap  = [num](int64_t k) { return ((k % num) + num) % num; };

            const ir::Index recv = lower_expr(*call.arguments()[0], b);
            // Default (no member matched): X of the base type (2-state base cannot
            // hold X, so it degrades to 0 via svint_to_ref's must plane).
            ir::Index res = b.constant(svint_to_ref(et.isFourState ? slang::SVInt::createFillX(et.bitWidth, et.isSigned)
                                                                   : slang::SVInt(et.bitWidth, 0, et.isSigned),
                                                    base_ty),
                                       l);
            for (size_t i = members.size(); i-- > 0;) {
                const ir::Index memberc = b.constant(svint_to_ref(members[i].value, base_ty), l);
                const ir::Index targetc = b.constant(
                  svint_to_ref(members[static_cast<size_t>(wrap(static_cast<int64_t>(i) + delta))].value, base_ty), l);
                const ir::Index eq = b.binary(ir::Inst::Tag::CaseEq, recv, memberc, l);
                res                = b.select(eq, targetc, res, l);
            }
            return res;
        }

        fail("enum method '" + std::string(name) + "' is not supported");
    }

    std::string format_typename(const slang::ast::Type& type) {
        const slang::ast::Type& t = type.getCanonicalType();

        // Non-default signing suffix (LRM 20.6.1 rule b).
        const auto signing = [](const slang::ast::Type& ty, bool default_signed) -> std::string {
            if (ty.isSigned() == default_signed) {
                return "";
            }
            return ty.isSigned() ? " signed" : " unsigned";
        };
        const auto range_str = [](slang::ConstantRange r) {
            return "[" + std::to_string(r.left) + ":" + std::to_string(r.right) + "]";
        };

        if (const auto* st = t.as_if<slang::ast::ScalarType>()) {
            // Predefined 1-bit types; default unsigned.
            const char* base = st->scalarKind == slang::ast::ScalarType::Bit   ? "bit"
                               : st->scalarKind == slang::ast::ScalarType::Reg ? "reg"
                                                                               : "logic";
            return base + signing(*st, false);
        }
        if (const auto* it = t.as_if<slang::ast::PredefinedIntegerType>()) {
            using K          = slang::ast::PredefinedIntegerType::Kind;
            const char* base = it->integerKind == K::Int        ? "int"
                               : it->integerKind == K::Byte     ? "byte"
                               : it->integerKind == K::ShortInt ? "shortint"
                               : it->integerKind == K::LongInt  ? "longint"
                               : it->integerKind == K::Integer  ? "integer"
                                                                : "time";
            return base + signing(*it, slang::ast::PredefinedIntegerType::isDefaultSigned(it->integerKind));
        }
        if (const auto* pa = t.as_if<slang::ast::PackedArrayType>()) {
            // Collect the packed dimensions outermost-first down to the base
            // scalar; the whole vector's signing sits between base and dims.
            std::string             dims;
            const slang::ast::Type* cur = pa;
            while (const auto* p = cur->as_if<slang::ast::PackedArrayType>()) {
                dims += range_str(p->range);
                cur = &p->elementType.getCanonicalType();
            }
            const auto* base = cur->as_if<slang::ast::ScalarType>();
            if (base == nullptr) {
                // A packed array of enum / struct — unsupported base.
                fail("$typename of this packed type is not supported");
            }
            const char* name = base->scalarKind == slang::ast::ScalarType::Bit   ? "bit"
                               : base->scalarKind == slang::ast::ScalarType::Reg ? "reg"
                                                                                 : "logic";
            return name + signing(*pa, false) + dims;
        }
        if (const auto* ua = t.as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
            // Unpacked dimension: a "$" placeholder for the anonymous array name
            // (rule d), then the range (LRM: "logic[7:0]$[0:9]").
            return format_typename(ua->elementType) + "$" + range_str(ua->range);
        }
        if (t.isFloating()) {
            const auto& ft = t.as<slang::ast::FloatingType>();
            return ft.floatKind == slang::ast::FloatingType::ShortReal  ? "shortreal"
                   : ft.floatKind == slang::ast::FloatingType::RealTime ? "realtime"
                                                                        : "real";
        }
        if (t.isString()) {
            return "string";
        }
        // enum / struct / union / class / interface / dynamic array / queue /
        // associative array / chandle / event — Clotho does not lower these, so
        // it cannot vouch for their $typename string.
        fail("$typename of this type is not supported");
    }

    // Classify a $countbits control-bit argument (LRM 20.9): a constant 1-bit
    // value naming which 4-state value that control tallies. A non-constant
    // control is rejected (it would need a runtime class-mask select).
    uint32_t count_control_class(const Expression& ctrl) {
        slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
        slang::ast::EvalContext    ectx(actx);
        const slang::ConstantValue cv = ctrl.eval(ectx);
        if (!cv.isInteger()) {
            fail("$countbits control bit must be a constant 0/1/x/z");
        }
        const slang::logic_t bit = cv.integer()[0];
        if (bit.value == slang::logic_t::X_VALUE) {
            return ir::CountX;
        }
        if (bit.value == slang::logic_t::Z_VALUE) {
            return ir::CountZ;
        }
        return bit.value != 0 ? ir::CountOne : ir::CountZero;
    }

    // Runtime lowering for the utility bit-query functions (LRM 20.9; $bits on a
    // dynamic string per 20.6.2) when the operand is not constant. A constant
    // operand folds in slang and never reaches here.
    ir::Index lower_bit_query(std::string_view      name,
                              const CallExpression& call,
                              ir::Builder&          b,
                              const ir::SourceLoc   l) {
        const auto    args = call.arguments();
        const ir::Ref i32  = make_int_type(32, false, true);

        // $bits: the only non-constant operand Clotho stores is a dynamic
        // string, whose bit count is 8 per current character (LRM 6.16, 20.6.2).
        // A fixed-size operand would have const-folded above; any other dynamic
        // type (queue / dynamic array / class handle) is unsupported storage.
        if (name == "$bits") {
            if (args.size() != 1 || !is_string_expr(*args[0])) {
                fail("$bits of a non-constant, non-string operand is not supported");
            }
            const ir::Index len   = b.unary(ir::Inst::Tag::StrLen, lower_expr(*args[0], b), l);
            const ir::Index eight = b.constant(module_.pool.put_int(i32, 8), l);
            return b.resize(b.binary(ir::Inst::Tag::Mul, len, eight, l), lower_type(*call.type), l);
        }

        // The 20.9 counting family. The first argument is the counted value;
        // $countbits additionally carries constant control-bit arguments naming
        // which 4-state values to tally.
        const ir::Index val = lower_expr(*args[0], b);

        // $onehot / $onehot0 / $isunknown carry their qualifier in the tag.
        if (name == "$onehot") {
            return b.resize(b.unary(ir::Inst::Tag::OneHot, val, l), lower_type(*call.type), l);
        }
        if (name == "$onehot0") {
            return b.resize(b.unary(ir::Inst::Tag::OneHot0, val, l), lower_type(*call.type), l);
        }
        if (name == "$isunknown") {
            return b.resize(b.unary(ir::Inst::Tag::IsUnknown, val, l), lower_type(*call.type), l);
        }

        uint32_t mask = ir::CountOne; // $countones counts definite-1 bits
        if (name == "$countbits") {
            mask = 0;
            for (size_t k = 1; k < args.size(); ++k) {
                mask |= count_control_class(*args[k]);
            }
        }
        return b.resize(b.count_bits(val, mask, l), lower_type(*call.type), l);
    }

    // Lower a system function call used as an rvalue (e.g. `$time`). User function
    // calls are not yet supported.
    ir::Index lower_sysfunc(const CallExpression& call, ir::Builder& b) {
        if (!call.isSystemCall()) {
            fail("user function calls are not supported");
        }
        const std::string_view name = call.getSubroutineName();
        const ir::SourceLoc    l    = loc(call);

        // Sampled value functions (LRM 16.9.3). Dispatched ahead of everything
        // else because they are the one family that must NOT lower their operand
        // as an ordinary expression: each reads a shadow or a history ring.
        if (is_sampled_value_fn(name)) {
            return lower_sampled_value(name, call, b, l);
        }

        // String built-in methods (s.len(), s.substr(i,j), ...) arrive as system
        // calls whose receiver is arguments()[0]; their names carry no '$'.
        if (!name.empty() && name[0] != '$' && !call.arguments().empty() && is_string_expr(*call.arguments()[0])) {
            return lower_string_method(name, call, b);
        }

        // `item.index` inside a `with` clause reaches here as a builtin method on
        // the iterator variable, whose type may itself be a container -- so it is
        // resolved ahead of the container dispatch below.
        if (!name.empty() && name[0] != '$' && !call.arguments().empty() && name == "index") {
            if (const std::optional<ir::Index> v = lower_iterator_index(call, b, l)) {
                return *v;
            }
        }

        // Dynamic-array (LRM 7.5), queue (7.10.2) and associative-array (7.9)
        // built-in methods, plus the 7.12 manipulation methods on any of them.
        if (const std::optional<ir::Index> v = lower_container_method(call, b, l)) {
            return *v;
        }

        // Enum methods (LRM 6.19.2-6.19.5) arrive the same way, with an enum-typed
        // receiver as arguments()[0].
        if (!name.empty() && name[0] != '$' && !call.arguments().empty()) {
            const slang::ast::Type& rct = call.arguments()[0]->type->getCanonicalType();
            if (const auto* et = rct.as_if<slang::ast::EnumType>()) {
                return lower_enum_method(name, *et, call, b, l);
            }
        }

        // `e.triggered` (LRM 15.5.3): 1-bit "triggered this time step" property.
        if (const Expression* ev = triggered_event(call)) {
            return b.event_triggered(event_signal(*ev), l);
        }

        // `<sequence>.triggered` (see sequence_method): the same spelling on a
        // sequence instead of an event, and a different feature. Refused here by
        // name, because "unsupported system function 'triggered'" below would send
        // the reader looking for a missing built-in rather than a missing feature.
        // `.matched` cannot reach this point -- slang rejects it outside an
        // assertion expression -- but it is named the same way where it can.
        // TODO: sequence methods (concurrent-assertions.md 9.3).
        if (const std::string_view method = sequence_method(call); !method.empty()) {
            fail("`." + std::string(method) + "` on a named sequence is not supported");
        }

        if (fn_ctx_ != nullptr && !fn_ctx_->is_task && (name == "$time" || name == "$stime" || name == "$realtime")) {
            // A function is a plain callable with no wheel pointer in its ABI, so
            // it cannot read the simulation clock. Reject rather than emit a
            // SimTime that would dereference a stale wheel. A task is a coroutine
            // and does carry the wheel, so $time is allowed there.
            // TODO: thread the wheel into the function ABI to support this.
            fail("$time / $stime / $realtime inside a function is not supported");
        }

        // $time: 64-bit, scaled to the calling module's time unit (LRM §20.3.1).
        // $stime: same value truncated to the low 32 bits (LRM §20.3.2). The
        // backend divides the wheel tick by time_mul_ (1 when unitless) to scale
        // the finest-precision clock down to the module unit; $stime resizes the
        // result to its 32-bit return type.
        if (name == "$time") {
            return b.sim_time(time_mul_, l);
        }
        if (name == "$stime") {
            return b.resize(b.sim_time(time_mul_, l), lower_type(*call.type), l);
        }

        // The seed operand of a $dist_* (an output arg, slang §hasOutputArgs) is
        // wrapped as Assignment{left = seed, right = EmptyArgument} — the same
        // placeholder shape slang uses for output ports. $random's seed is a
        // plain value arg. Reach the underlying seed lvalue in both cases.
        const auto seed_lvalue_expr = [](const Expression& a) -> const Expression& {
            const Expression& inner = a.kind == ExpressionKind::Assignment ? a.as<AssignmentExpression>().left() : a;
            return unwrap_conversion(inner);
        };

        // A $dist_* / seeded-$random result is a packed {seed:32, draw:32} i64.
        // Store the updated seed back to the inout `seed` lvalue and yield the
        // signed draw. Shared by $random(seed) and every $dist_* (LRM §20.15).
        const auto seed_writeback = [&](const Expression& seed_arg, ir::Index packed) -> ir::Index {
            const ir::Ref   i32s    = make_int_type(32, false, true);
            const ir::Index sh32    = b.constant(module_.pool.put_int(make_int_type(64, false, false), 32u), l);
            const ir::Index seed_lv = lower_lvalue(seed_lvalue_expr(seed_arg), b);
            b.binary(
              ir::Inst::Tag::Store, seed_lv, b.resize(b.binary(ir::Inst::Tag::Srl, packed, sh32, l), i32s, l), l);
            return b.resize(packed, i32s, l);
        };

        // $random (LRM §20.15.1): a 32-bit signed PRNG draw. The plain form
        // returns the next value of the simulator's global random stream; the
        // seeded form `$random(seed)` is rtl_dist_uniform(seed, INT32_MIN,
        // INT32_MAX), lowered through the shared DistCall path so its inout-seed
        // writeback matches $dist_*.
        if (name == "$random") {
            if (call.arguments().empty()) {
                return b.random(l);
            }
            const Expression&              seed_arg = *call.arguments()[0];
            const ir::Ref                  i32s     = make_int_type(32, false, true);
            const ir::Index                lo       = b.constant(module_.pool.put_int(i32s, 0x80000000ull), l);
            const ir::Index                hi       = b.constant(module_.pool.put_int(i32s, 0x7fffffffull), l);
            const std::array<ir::Index, 3> args{ lower_expr(seed_lvalue_expr(seed_arg), b), lo, hi };
            return seed_writeback(seed_arg, b.dist_call(ir::DistOp::Uniform, args, l));
        }

        // $dist_* (LRM §20.15.2): the IEEE reference distributions, each with an
        // inout `seed` first argument and 1-2 distribution parameters. The
        // rtl_dist_* algorithms are mandated verbatim, so the stream is
        // byte-identical to any conforming tool for a given seed.
        struct DistSpec {
            const char* nm;
            ir::DistOp  op;
            size_t      nparam;
        };
        static constexpr DistSpec kDists[] = {
            { "$dist_uniform", ir::DistOp::Uniform, 2 },         { "$dist_normal", ir::DistOp::Normal, 2 },
            { "$dist_exponential", ir::DistOp::Exponential, 1 }, { "$dist_poisson", ir::DistOp::Poisson, 1 },
            { "$dist_chi_square", ir::DistOp::ChiSquare, 1 },    { "$dist_t", ir::DistOp::StudentT, 1 },
            { "$dist_erlang", ir::DistOp::Erlang, 2 },
        };
        for (const DistSpec& d : kDists) {
            if (name != d.nm) {
                continue;
            }
            const auto argv = call.arguments();
            if (argv.size() != d.nparam + 1) {
                fail(std::string(d.nm) + " requires a seed and " + std::to_string(d.nparam) + " parameter(s)");
            }
            std::vector<ir::Index> args;
            args.reserve(argv.size());
            // The seed (arg 0) is read as a bare integer lvalue; the distribution
            // parameters keep any value conversion slang inserted.
            args.push_back(lower_expr(seed_lvalue_expr(*argv[0]), b));
            for (size_t k = 1; k < argv.size(); ++k) {
                args.push_back(lower_expr(*argv[k], b));
            }
            return seed_writeback(*argv[0], b.dist_call(d.op, args, l));
        }

        // $urandom / $urandom_range (LRM §18.13): the per-process RNG lives in
        // the process's coroutine frame, so these are only legal in a process
        // context. A function/task body has no frame RNG (threading the caller's
        // RNG through the call ABI is future work — tracked in docs/TODO.md).
        if (name == "$urandom") {
            if (fn_ctx_ != nullptr) {
                fail("$urandom inside a function/task is not supported yet (no per-process "
                     "RNG in the call frame); call it directly from a process");
            }
            if (call.arguments().empty()) {
                return b.urandom(l);
            }
            return b.urandom_seeded(lower_expr(*call.arguments()[0], b), l);
        }
        if (name == "$urandom_range") {
            if (fn_ctx_ != nullptr) {
                fail("$urandom_range inside a function/task is not supported yet (no per-process "
                     "RNG in the call frame); call it directly from a process");
            }
            const auto argv = call.arguments();
            if (argv.empty() || argv.size() > 2) {
                fail("$urandom_range requires one or two arguments (maxval [, minval])");
            }
            const ir::Index maxv = lower_expr(*argv[0], b);
            const ir::Index minv = argv.size() == 2
                                     ? lower_expr(*argv[1], b)
                                     : b.constant(module_.pool.put_int(make_int_type(32, false, false), 0), l);
            return b.urandom_range(maxv, minv, l);
        }

        // $signed / $unsigned (LRM §20.10): reinterpret the self-determined
        // argument with the opposite signedness, preserving its size and value
        // bits. slang gives `call.type` the argument's width with the new sign;
        // a same-width resize leaves the bits untouched but tags the result type
        // so downstream widening sign- vs zero-extends correctly.
        if (name == "$signed" || name == "$unsigned") {
            if (call.arguments().size() != 1) {
                fail("$signed / $unsigned expects exactly one argument");
            }
            return b.resize(lower_expr(*call.arguments()[0], b), lower_type(*call.type), l);
        }

        // $clog2 (LRM §20.8.1): ceil(log2(arg)) with the argument treated as
        // unsigned and $clog2(0) == 0; the result is a 32-bit integer. slang's
        // constant evaluator implements clog2, so a constant argument (the
        // common `$clog2(PARAM)` / literal usage) folds to a pooled literal here.
        if (name == "$clog2") {
            if (call.arguments().size() != 1) {
                fail("$clog2 expects exactly one argument");
            }
            slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
            slang::ast::EvalContext    ectx(actx);
            const slang::ConstantValue cv = call.eval(ectx);
            if (cv.isInteger()) {
                return b.constant(svint_to_ref(cv.integer(), lower_type(*call.type)), l);
            }
            // A non-constant argument lowers to a runtime count-leading-zeros
            // (Clog2). The argument is self-determined and treated as unsigned
            // (LRM §20.8.1); its own width bounds the result.
            return b.unary(ir::Inst::Tag::Clog2, lower_expr(*call.arguments()[0], b), l);
        }

        // Utility query / bit-counting system functions (LRM 20.6, 20.9). Each
        // is a compile-time constant for a fixed-size operand: slang's constant
        // evaluator folds $bits / $countones / $countbits / $onehot / $onehot0 /
        // $isunknown to a literal (e.g. $bits queries the operand's type, never
        // its value), so the common constant-arg usage costs nothing at
        // runtime. Only a non-constant (runtime signal / dynamic string)
        // argument reaches the IR lowering.
        if (name == "$bits" || name == "$countones" || name == "$countbits" || name == "$onehot" ||
            name == "$onehot0" || name == "$isunknown") {
            slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
            slang::ast::EvalContext    ectx(actx);
            const slang::ConstantValue cv = call.eval(ectx);
            if (cv.isInteger()) {
                return b.constant(svint_to_ref(cv.integer(), lower_type(*call.type)), l);
            }
            return lower_bit_query(name, call, b, l);
        }

        // $size (LRM 20.7): const-folds in slang for a fixed-size array; a runtime
        // queue / dynamic array cannot fold and reaches here — it is exactly the
        // collection's .size() (the sole/first dimension is 0..len-1).
        if (name == "$size" && !call.arguments().empty()) {
            slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
            slang::ast::EvalContext    ectx(actx);
            const slang::ConstantValue cv = call.eval(ectx);
            if (cv.isInteger()) {
                return b.constant(svint_to_ref(cv.integer(), lower_type(*call.type)), l);
            }
            const Expression& arr = *call.arguments()[0];
            if (is_dyn_array(arr)) {
                return b.resize(
                  b.dyn_array_size(lower_lvalue(arr, b), lower_type(*arr.type), l), lower_type(*call.type), l);
            }
            if (is_queue(arr)) {
                return b.resize(
                  b.queue_size(lower_lvalue(arr, b), lower_type(*arr.type), l), lower_type(*call.type), l);
            }
            // TODO: $size(coll, dim) on a multidimensional dynamic collection.
            fail("$size of this operand is not supported");
        }

        // Remaining array query functions (LRM 20.7): $dimensions /
        // $unpacked_dimensions / $left / $right / $low / $high / $increment.
        // Each is a pure type/bounds query, so slang folds it to a 32-bit
        // constant for a fixed-size operand (the only kind these reach here for)
        // — including the optional dimension argument, an out-of-range dimension
        // (folds to 'x), and arbitrary packed/unpacked nesting. A non-constant
        // result is only possible for a dynamically-sized operand, which Clotho
        // does not lower for these queries yet ($size has its own runtime path
        // above).
        if (name == "$dimensions" || name == "$unpacked_dimensions" || name == "$left" || name == "$right" ||
            name == "$low" || name == "$high" || name == "$increment") {
            slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
            slang::ast::EvalContext    ectx(actx);
            const slang::ConstantValue cv = call.eval(ectx);
            if (cv.isInteger()) {
                return b.constant(svint_to_ref(cv.integer(), lower_type(*call.type)), l);
            }
            fail("array query function on a dynamically-sized operand is not supported");
        }

        // $isunbounded (LRM 20.6.1): 1 if the operand is the unbounded literal
        // `$` or a parameter whose value is `$`, else 0. slang leaves the
        // argument unevaluated and answers from its type / the referenced
        // ParameterSymbol's value, so the call always folds to a 1-bit constant.
        // The sole non-integer result is a hierarchical operand, which slang
        // refuses to constant-evaluate.
        if (name == "$isunbounded") {
            slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
            slang::ast::EvalContext    ectx(actx);
            const slang::ConstantValue cv = call.eval(ectx);
            if (cv.isInteger()) {
                return b.constant(svint_to_ref(cv.integer(), lower_type(*call.type)), l);
            }
            // TODO: $isunbounded of a hierarchical reference (LRM 20.6.1). Needs a
            // constant-evaluation context that resolves across instances.
            fail("$isunbounded of a hierarchical reference is not supported");
        }

        // TODO: $typename (LRM 20.6.1). slang folds it to a string, but its type
        // $typename (LRM 20.6.1): the operand's resolved type name as a string
        // constant. Clotho formats the type itself (format_typename) rather than
        // trusting slang's Type::toString, so it emits only names for the type
        // kinds it actually lowers and controls the exact LRM format. The
        // argument's self-determined type is named; the type is resolved during
        // elaboration but never evaluated.
        if (name == "$typename") {
            if (call.arguments().size() != 1) {
                fail("$typename expects exactly one argument");
            }
            return b.constant(string_value_ref(format_typename(*call.arguments()[0]->type)), l);
        }

        // $cast(dest, source) (LRM 6.24.2 / 8.16): a dynamic, run-time-checked cast.
        // Returns 1 and assigns on success, else returns 0 and leaves dest unchanged.
        // Tier 1: numeric and enum destinations (a class-handle down-cast needs a
        // runtime type identity — Tier 2, guarded below). The task-form runtime
        // fatal on a failed cast is a documented follow-up (only a bare-statement
        // enum/class $cast that actually fails would observe it; the sv-tests and
        // the common `if(!$cast(...))` function form do not).
        if (name == "$cast") {
            if (call.arguments().size() != 2) {
                fail("$cast expects exactly two arguments");
            }
            const Expression&       dest_expr = *call.arguments()[0];
            const Expression&       src_expr  = *call.arguments()[1];
            const slang::ast::Type& dt        = dest_expr.type->getCanonicalType();
            if (dt.isClass() || dt.isCHandle()) {
                // TODO: $cast of a class handle (dynamic down-cast) — needs a runtime
                // per-object type identity (Tier 2).
                fail("$cast of a class handle is not supported");
            }
            const ir::Ref   dest_ty = lower_type(*dest_expr.type);
            const ir::Index dst     = lower_lvalue(dest_expr, b);
            const ir::Index conv    = coerce(lower_expr(src_expr, b), *src_expr.type, dest_ty, b, l);
            const ir::Ref   bit1    = make_int_type(1, false, false);
            if (const auto* et = dt.as_if<slang::ast::EnumType>()) {
                // Enum destination (LRM 6.19.3): succeed only if the value is a legal
                // member. valid = OR over members of (conv === member).
                ir::Index       valid = b.constant(module_.pool.put_int(bit1, 0), l);
                const ir::Index one   = b.constant(module_.pool.put_int(bit1, 1), l);
                for (const EnumMember& m : enum_members(*et)) {
                    const ir::Index mc = b.constant(svint_to_ref(m.value, dest_ty), l);
                    const ir::Index eq = b.binary(ir::Inst::Tag::CaseEq, conv, mc, l);
                    valid              = b.select(eq, one, valid, l);
                }
                // Assign the value on success; keep the current dest on failure.
                const ir::Index cur = b.unary(ir::Inst::Tag::Load, dst, l);
                b.binary(ir::Inst::Tag::Store, dst, b.select(valid, conv, cur, l), l);
                const ir::Ref   int_ty = lower_type(*call.type);
                const ir::Index int1   = b.constant(svint_to_ref(slang::SVInt(32, 1, true), int_ty), l);
                const ir::Index int0   = b.constant(svint_to_ref(slang::SVInt(32, 0, true), int_ty), l);
                return b.select(valid, int1, int0, l);
            }
            // Numeric destination: a value cast always succeeds (LRM 6.24.2).
            b.binary(ir::Inst::Tag::Store, dst, conv, l);
            return b.constant(svint_to_ref(slang::SVInt(32, 1, true), lower_type(*call.type)), l);
        }

        // $fopen (LRM §21.3): one argument opens a multichannel descriptor (MCD)
        // for writing; two arguments open a single file descriptor (FD) with the
        // given C stdio mode string. The name / mode lower to packed-ASCII vectors
        // the backend spills to byte buffers, like $readmem's filename.
        if (name == "$fopen") {
            const auto args = call.arguments();
            if (args.empty() || args.size() > 2) {
                fail("$fopen expects one or two arguments");
            }
            const ir::Index fname = lower_string_arg(*args[0], b);
            if (args.size() == 2) {
                return b.fopen_fd(fname, lower_string_arg(*args[1], b), l);
            }
            return b.fopen_mcd(fname, l);
        }

        // $system (LRM §20.17.1) in expression position: return its i32 result.
        if (name == "$system") {
            return lower_system_call(call, b);
        }

        // $fgetc / $ungetc / $feof / $ftell / $fseek / $rewind (LRM §21.3): file
        // read / positioning functions, each returning a 32-bit integer. Operands
        // (a descriptor, plus a character or offset) are plain integer rvalues in
        // call order.
        if (name == "$fgetc" || name == "$feof" || name == "$ftell" || name == "$rewind" || name == "$ungetc" ||
            name == "$fseek") {
            ir::Inst::Tag tag;
            size_t        want;
            if (name == "$fgetc") {
                tag  = ir::Inst::Tag::Fgetc;
                want = 1;
            } else if (name == "$feof") {
                tag  = ir::Inst::Tag::Feof;
                want = 1;
            } else if (name == "$ftell") {
                tag  = ir::Inst::Tag::Ftell;
                want = 1;
            } else if (name == "$rewind") {
                tag  = ir::Inst::Tag::Rewind;
                want = 1;
            } else if (name == "$ungetc") {
                tag  = ir::Inst::Tag::Ungetc;
                want = 2;
            } else {
                tag  = ir::Inst::Tag::Fseek;
                want = 3;
            }
            const auto args = call.arguments();
            if (args.size() != want) {
                fail(std::string(name) + " expects " + std::to_string(want) + " argument(s)");
            }
            std::vector<ir::Index> vals;
            vals.reserve(args.size());
            for (const Expression* a : args) {
                vals.push_back(lower_expr(*a, b));
            }
            if (want == 1) {
                return b.unary(tag, vals[0], l);
            }
            if (want == 2) {
                return b.binary(tag, vals[0], vals[1], l);
            }
            return b.fseek(vals[0], vals[1], vals[2], l);
        }

        // $fgets(str, fd) (LRM §21.3.4): read a line into the packed-vector lvalue
        // `str`, returning the character count. `str` is an output argument.
        if (name == "$fgets") {
            const auto args = call.arguments();
            if (args.size() != 2) {
                fail("$fgets expects two arguments (str, fd)");
            }
            const ir::Index dst = lower_lvalue(*args[0], b);
            const ir::Index fd  = lower_expr(*args[1], b);
            return b.fgets(dst, fd, l);
        }

        // $ferror(fd, str) (LRM §21.3.6): write the descriptor's error message into
        // the string lvalue `str`, returning the error code.
        if (name == "$ferror") {
            const auto args = call.arguments();
            if (args.size() != 2) {
                fail("$ferror expects two arguments (fd, str)");
            }
            const ir::Index fd  = lower_expr(*args[0], b);
            const ir::Index dst = lower_lvalue(*args[1], b);
            return b.ferror(dst, fd, l);
        }

        // $fscanf(fd, fmt, args) / $sscanf(str, fmt, args) (LRM §21.3.4).
        if (name == "$fscanf" || name == "$sscanf") {
            return lower_scanf(call, name == "$sscanf", b, l);
        }

        // $test$plusargs(str) (LRM §21.6): nonzero iff a command-line plusarg's
        // prefix matches `str`. `str` must be a compile-time string literal for
        // now (a runtime / integral-variable string argument, which the LRM
        // also allows, is a documented gap — matches $fscanf/$sscanf's own
        // literal-format-string requirement above).
        if (name == "$test$plusargs") {
            const auto args = call.arguments();
            if (args.size() != 1) {
                fail("$test$plusargs expects one argument");
            }
            const Expression* e = args[0];
            while (e->kind == ExpressionKind::Conversion) {
                e = &e->as<ConversionExpression>().operand();
            }
            if (e->kind != ExpressionKind::StringLiteral) {
                // TODO: a runtime (non-literal) plusarg-string argument.
                fail("$test$plusargs argument must be a string literal");
            }
            return b.test_plusargs(e->as<StringLiteral>().getValue(), l);
        }

        // $value$plusargs(user_string, var) (LRM §21.6). `user_string` must be
        // a compile-time string literal of the form "plusarg_string%[0-9]*conv"
        // for now (a runtime user_string, which the LRM's own ieee1364_example
        // exercises via a `pstring` variable, is a documented gap). Supported
        // conversions: d/o/b/h/x/s; %e/%f/%g need real support (the same gap
        // as $fscanf/$sscanf's own %f/%e/%g, see count_scan_conversions).
        if (name == "$value$plusargs") {
            const auto args = call.arguments();
            if (args.size() != 2) {
                fail("$value$plusargs expects two arguments (user_string, var)");
            }
            const Expression* e = args[0];
            while (e->kind == ExpressionKind::Conversion) {
                e = &e->as<ConversionExpression>().operand();
            }
            if (e->kind != ExpressionKind::StringLiteral) {
                // TODO: a runtime (non-literal) user_string argument.
                fail("$value$plusargs user_string must be a string literal");
            }
            const std::string_view us  = e->as<StringLiteral>().getValue();
            const size_t           pct = us.rfind('%');
            if (pct == std::string_view::npos) {
                fail("$value$plusargs user_string must end in a %conversion");
            }
            size_t i = pct + 1;
            while (i < us.size() && us[i] >= '0' && us[i] <= '9') {
                ++i; // "leading 0 forms" (LRM §21.6) — no width semantics here.
            }
            if (i >= us.size() || i + 1 != us.size()) {
                fail("$value$plusargs user_string must end in a %[0-9]*<conv>");
            }
            const char conv = static_cast<char>(std::tolower(static_cast<unsigned char>(us[i])));
            switch (conv) {
                case 'd':
                case 'o':
                case 'b':
                case 'h':
                case 'x':
                case 's':
                    break;
                default:
                    // TODO: %e/%f/%g need real support.
                    fail(std::string("$value$plusargs conversion %") + us[i] + " is not supported");
            }
            const std::string_view prefix = us.substr(0, pct);
            const ir::Index        dst    = lower_lvalue(*args[1], b);
            return b.value_plusargs(dst, prefix, conv, l);
        }

        // $sformatf(fmt, args) (LRM §21.3.3): format into a new string value.
        if (name == "$sformatf") {
            return lower_sformatf(call, b);
        }

        // $fread(target, fd[, start[, count]]) (LRM §21.3.4): binary read into a
        // single vector or a whole unpacked-array memory. The memory form (like
        // $readmem) takes optional start-address and element-count bounds.
        if (name == "$fread") {
            const auto args = call.arguments();
            if (args.size() < 2 || args.size() > 4) {
                fail("$fread requires 2 to 4 arguments");
            }
            // slang (post-8.0) binds the target as a system-task output argument;
            // unwrap the AssignmentExpression to the lvalue (see lower_lvalue).
            const Expression* target_arg = args[0];
            if (target_arg->kind == ExpressionKind::Assignment) {
                target_arg = &target_arg->as<AssignmentExpression>().left();
            }
            const Expression& target = *target_arg;
            if (is_unpacked_array(target)) {
                const auto* vsb = target.as_if<slang::ast::ValueExpressionBase>();
                if (vsb == nullptr) {
                    // TODO: a sliced memory target (mem[a:b]).
                    fail("$fread memory target must be a whole unpacked-array memory");
                }
                const ir::Signal mem       = signal_of(vsb->symbol);
                const ir::Index  fd        = lower_expr(*args[1], b);
                const bool       has_start = args.size() >= 3;
                const bool       has_count = args.size() >= 4;
                ir::Index        start     = fd; // placeholder unless present
                ir::Index        cnt       = fd;
                if (has_start) {
                    start = lower_expr(*args[2], b);
                }
                if (has_count) {
                    cnt = lower_expr(*args[3], b);
                }
                return b.fread_mem(fd, mem, start, cnt, has_start, has_count, l);
            }
            if (args.size() != 2) {
                fail("$fread into a scalar variable takes exactly two arguments");
            }
            const ir::Index dst = lower_lvalue(target, b);
            const ir::Index fd  = lower_expr(*args[1], b);
            return b.fread_word(dst, fd, l);
        }

        // Real conversion functions (LRM §20.5). Constant contexts never reach
        // here — slang folds them.
        if (name == "$rtoi" || name == "$itor" || name == "$realtobits" || name == "$bitstoreal" ||
            name == "$shortrealtobits" || name == "$bitstoshortreal") {
            if (call.arguments().size() != 1) {
                fail(std::string(name) + " expects exactly one argument");
            }
            // slang has converted the argument to the function's formal type
            // (real / shortreal / 64- or 32-bit vector), so only the result
            // conversion is lowered here.
            const ir::Index v = lower_expr(*call.arguments()[0], b);
            if (name == "$rtoi") {
                // Truncates toward zero — unlike assignment conversion, which
                // rounds (LRM 20.5 vs 6.12.1).
                return b.float_cvt(ir::Inst::Tag::FtoITrunc, v, lower_type(*call.type), l);
            }
            if (name == "$itor") {
                return b.float_cvt(ir::Inst::Tag::ItoF, v, lower_type(*call.type), l);
            }
            // The four bit-pattern reinterpretations.
            return b.float_cvt(ir::Inst::Tag::FBitcast, v, lower_type(*call.type), l);
        }

        // Real math functions (LRM §20.8.2, Table 20-4): each matches the
        // equivalent C math library function. slang converts every argument to
        // real. Constant contexts fold in slang and never reach here.
        {
            static constexpr std::pair<std::string_view, ir::RealMathOp> kMath[] = {
                { "$ln", ir::RealMathOp::Ln },       { "$log10", ir::RealMathOp::Log10 },
                { "$exp", ir::RealMathOp::Exp },     { "$sqrt", ir::RealMathOp::Sqrt },
                { "$pow", ir::RealMathOp::Pow },     { "$floor", ir::RealMathOp::Floor },
                { "$ceil", ir::RealMathOp::Ceil },   { "$sin", ir::RealMathOp::Sin },
                { "$cos", ir::RealMathOp::Cos },     { "$tan", ir::RealMathOp::Tan },
                { "$asin", ir::RealMathOp::Asin },   { "$acos", ir::RealMathOp::Acos },
                { "$atan", ir::RealMathOp::Atan },   { "$atan2", ir::RealMathOp::Atan2 },
                { "$hypot", ir::RealMathOp::Hypot }, { "$sinh", ir::RealMathOp::Sinh },
                { "$cosh", ir::RealMathOp::Cosh },   { "$tanh", ir::RealMathOp::Tanh },
                { "$asinh", ir::RealMathOp::Asinh }, { "$acosh", ir::RealMathOp::Acosh },
                { "$atanh", ir::RealMathOp::Atanh },
            };
            for (const auto& [fname, op] : kMath) {
                if (name != fname) {
                    continue;
                }
                const bool two =
                  op == ir::RealMathOp::Pow || op == ir::RealMathOp::Atan2 || op == ir::RealMathOp::Hypot;
                const auto args = call.arguments();
                if (args.size() != (two ? 2u : 1u)) {
                    fail(std::string(name) + " expects " + (two ? "two arguments" : "one argument"));
                }
                std::vector<ir::Index> vals;
                for (const Expression* a : args) {
                    vals.push_back(lower_expr(*a, b));
                }
                return b.real_math(op, vals, l);
            }
        }

        // $realtime (LRM §20.3.3): the raw wheel tick count as a real, divided
        // by the unit multiplier so the fractional part below the module time
        // unit survives ($time's round-to-unit does not apply).
        if (name == "$realtime") {
            const ir::Index ticks = b.float_cvt(ir::Inst::Tag::ItoF, b.sim_time(1, l), module_.pool.real_type, l);
            if (time_mul_ <= 1) {
                return ticks;
            }
            const ir::Index mul =
              b.constant(module_.pool.put_real(module_.pool.real_type, static_cast<double>(time_mul_)), l);
            return b.binary(ir::Inst::Tag::FDiv, ticks, mul, l);
        }
        fail("unsupported system function '" + std::string(name) + "'");
    }

    // Lower a built-in string method call (LRM 6.16.x). slang models these as
    // system subroutines with the receiver as arguments()[0]. Read-only methods
    // take the receiver as an rvalue; putc mutates it in place through its
    // lvalue.
    ir::Index lower_string_method(std::string_view name, const CallExpression& call, ir::Builder& b) {
        const ir::SourceLoc l    = loc(call);
        const auto          args = call.arguments();
        const auto          recv = [&] { return lower_expr(*args[0], b); };
        using T                  = ir::Inst::Tag;

        if (name == "len") {
            return b.unary(T::StrLen, recv(), l);
        }
        if (name == "getc" && args.size() == 2) {
            return b.binary(T::StrGetc, recv(), lower_index(*args[1], b), l);
        }
        if (name == "toupper") {
            return b.unary(T::StrUpper, recv(), l);
        }
        if (name == "tolower") {
            return b.unary(T::StrLower, recv(), l);
        }
        if (name == "compare" && args.size() == 2) {
            return b.binary(T::StrCmp, recv(), lower_expr(*args[1], b), l);
        }
        if (name == "icompare" && args.size() == 2) {
            return b.binary(T::StrICmp, recv(), lower_expr(*args[1], b), l);
        }
        if (name == "substr" && args.size() == 3) {
            const ir::Index s = recv();
            const ir::Index i = lower_expr(*args[1], b);
            const ir::Index j = lower_expr(*args[2], b);
            return b.str_substr(s, i, j, l);
        }
        if (name == "putc" && args.size() == 3) {
            const ir::Index str = lower_lvalue(*args[0], b);
            const ir::Index idx = lower_index(*args[1], b);
            return b.str_putc(str, idx, lower_expr(*args[2], b), l);
        }
        if (name == "atoi") {
            return b.unary(T::StrAtoi, recv(), l);
        }
        if (name == "atohex") {
            return b.unary(T::StrAtohex, recv(), l);
        }
        if (name == "atooct") {
            return b.unary(T::StrAtooct, recv(), l);
        }
        if (name == "atobin") {
            return b.unary(T::StrAtobin, recv(), l);
        }
        if (name == "atoreal") {
            return b.unary(T::StrAtoreal, recv(), l);
        }
        if (name == "itoa" && args.size() == 2) {
            const ir::Index str = lower_lvalue(*args[0], b);
            return b.binary(T::StrItoa, str, lower_expr(*args[1], b), l);
        }
        if (name == "hextoa" && args.size() == 2) {
            const ir::Index str = lower_lvalue(*args[0], b);
            return b.binary(T::StrHextoa, str, lower_expr(*args[1], b), l);
        }
        if (name == "octtoa" && args.size() == 2) {
            const ir::Index str = lower_lvalue(*args[0], b);
            return b.binary(T::StrOctoa, str, lower_expr(*args[1], b), l);
        }
        if (name == "bintoa" && args.size() == 2) {
            const ir::Index str = lower_lvalue(*args[0], b);
            return b.binary(T::StrBintoa, str, lower_expr(*args[1], b), l);
        }
        if (name == "realtoa" && args.size() == 2) {
            const ir::Index str = lower_lvalue(*args[0], b);
            return b.binary(T::StrRealtoa, str, lower_expr(*args[1], b), l);
        }
        fail("string method '" + std::string(name) + "' is not supported");
    }

    // Build the combined format string and value-arg list of a $display-family
    // task from `format_args` (the arguments after any leading descriptor). A
    // string-literal argument contributes its text verbatim (its %-specifiers pull
    // from following value args, SV-style); a bare value argument not covered by an
    // earlier specifier gets a default `%0d` (or `%s` for a string object).
    // Hierarchical path of the instance / generate scope currently being lowered
    // ("top.u1.blk"): the flattened prefix, with the elided single-top name
    // restored.
    std::string instance_path() const {
        std::string path = top_elided_ ? module_.name : std::string();
        if (!prefix_.empty()) {
            if (!path.empty()) {
                path += '.';
            }
            path.append(prefix_, 0, prefix_.size() - 1);
        }
        return path;
    }

    // Hierarchical name of the scope invoking the statement currently being
    // lowered (LRM §21.2.1.5 %m): the instance path plus the enclosing
    // subroutine and named begin blocks. Static per lowering site, because
    // instances are flattened per-instance and subroutine bodies are lowered
    // per defining instance.
    std::string hier_name() const {
        std::string path = instance_path();
        if (fn_ctx_ != nullptr && !fn_ctx_->name_prefix.empty()) {
            path += '.';
            path.append(fn_ctx_->name_prefix, 0, fn_ctx_->name_prefix.size() - 1);
        }
        for (const std::string_view nb : named_blocks_) {
            path += '.';
            path += nb;
        }
        return path;
    }

    std::string lib_cell_name() const {
        return "work." + scope_stack_.back()->def_name;
    }

    // Validate one non-%% specifier parsed from a display format literal and
    // return its lowercase conversion char. Everything the engine does not
    // implement fails loudly here, so the runtime renderer only ever sees legal
    // specifiers (LRM §21.2.1.1: an undefined specifier is an error).
    char check_specifier(const clotho::FormatSpec& spec) {
        if (!spec.ok) {
            fail("incomplete format specifier in display format");
        }
        if (spec.width_overflow) {
            fail("format field width is out of range");
        }
        const char conv = static_cast<char>(spec.conv | 0x20);
        switch (conv) {
            case 'd':
            case 'h':
            case 'x':
            case 'o':
            case 'b':
            case 'c':
            case 's':
            case 't':
            case 'm':
            case 'l':
                break;
            case 'u':
            case 'z':
                if (spec.has_width || spec.left_justify) {
                    fail("%u / %z output is unformatted; width and justification do not apply");
                }
                break;
            case 'e':
            case 'f':
            case 'g':
                // Real conversions take the full C formatting specification
                // (LRM §21.2.1.2 Table 21-2), including a precision.
                return conv;
            case 'v':
                // %v prints a per-bit strength descriptor (e.g. St0 / Pu1 / HiZ,
                // LRM §21.2.1.4). It needs a runtime per-bit strength on the net —
                // the 120-value strength model — which Clotho does not keep: drive
                // strengths are resolved away at the resolver into a plain 4-state
                // value. A Strong/HiZ approximation would be silently wrong (the
                // conformance tests probe exactly the Pull/Weak prefixes), so %v
                // stays loud until the strength model lands (docs/TODO.md).
                fail("%v (net signal strength) is not supported");
            case 'p':
                // %p renders an aggregate as an assignment pattern (LRM §21.2.1.6);
                // build_format expands it at lower time into `'{...}` text plus a
                // per-leaf spec. Only the bare form is supported (a width / flags on
                // the whole pattern is not modeled).
                if (spec.has_width || spec.has_prec || spec.left_justify) {
                    fail("%p does not take a field width, precision, or justification");
                }
                break;
            default:
                fail(std::string("undefined format specifier '%") + spec.conv + "' (LRM 21.2.1.1)");
        }
        if (spec.has_prec) {
            fail("a format precision is only defined for real specifiers (%e / %f / %g)");
        }
        return conv;
    }

    // Copy one string-literal argument into `fmt`, validating every specifier,
    // splicing %m as literal text, and appending each argument-consuming
    // conversion char to `pending`.
    void append_format_literal(std::string& fmt, std::string_view text, std::vector<char>& pending) {
        for (size_t i = 0; i < text.size();) {
            if (text[i] != '%') {
                fmt += text[i++];
                continue;
            }
            const clotho::FormatSpec spec = clotho::parse_format_spec(text.substr(i + 1));
            if (spec.ok && spec.conv == '%') {
                fmt += "%%";
                i += 2;
                continue;
            }
            const char conv = check_specifier(spec);
            if (conv == 'm' || conv == 'l') {
                // %m / %l consume no argument; both are static at lower time
                // (the invoking scope's hierarchical name, or its library.cell),
                // so splice the text in directly (width-padded).
                std::string name = conv == 'm' ? hier_name() : lib_cell_name();
                if (spec.has_width && name.size() < spec.width) {
                    if (spec.left_justify) {
                        name.append(spec.width - name.size(), ' ');
                    } else {
                        name.insert(0, spec.width - name.size(), ' ');
                    }
                }
                fmt += name;
            } else {
                fmt.append(text, i, 1 + spec.len);
                pending.push_back(conv);
            }
            i += 1 + spec.len;
        }
    }

    // Expand a %p operand (LRM §21.2.1.6) into assignment-pattern text plus its
    // per-leaf value args. An unpacked array / struct renders `'{e0, e1, ...}`
    // recursively; the clause's four named singular cases (tagged union, plain
    // union, packed struct, enum) render through expand_p_packed; anything else is
    // an integral / real leaf. The slang type is threaded alongside the lowered one
    // because taggedness, member names, and enum membership live only in the AST —
    // `ir::Type` keeps a tagged union indistinguishable from a plain packed union
    // by design (docs/design/tagged-unions.md).
    void expand_p_arg(const Expression& arg, std::string& frag, std::vector<ir::Index>& args, ir::Builder& b) {
        const ir::Ref           ty        = lower_type(*arg.type);
        const ir::Type::Kind    k         = std::get<ir::Type>(module_.pool.get(ty)).kind;
        const bool              container = k == ir::Type::Kind::Queue || k == ir::Type::Kind::DynArray;
        const slang::ast::Type& sty       = *arg.type;
        const ir::SourceLoc     l         = loc(arg);
        if (!is_agg_abi_ref(ty) && !container) {
            // A singular operand: take it as an rvalue, so an arbitrary expression
            // (a call, a concat) works and not just an addressable variable.
            if (expand_p_packed(lower_expr(arg, b), sty, frag, args, b, l)) {
                return;
            }
            frag += "%0d";
            args.push_back(lower_expr(arg, b));
            return;
        }
        expand_p_lvalue(lower_lvalue(unwrap_conversion(arg), b), ty, &sty, frag, args, b, l);
    }

    // Guard the element type of a `%p`'d queue / dynamic array: the runtime
    // formatter renders integral (width <= 64), real, and string leaves; a
    // wider or nested-aggregate element is a documented follow-up (a non-POD
    // element is already rejected in lower_type).
    // A tagged-union element is refused rather than rendered flat: the runtime
    // container descriptor carries no member names, so it could only print the raw
    // bit-vector where LRM 21.2.1.6 requires `tag:value`. `sty` is the container's
    // slang type when known.
    void guard_container_p_element(ir::Ref elem, const slang::ast::Type* sty) {
        if (sty != nullptr) {
            const slang::ast::Type* et = sty->getCanonicalType().getArrayElementType();
            if (et != nullptr && et->isTaggedUnion()) {
                // TODO: %p of a queue / dynamic array of tagged unions (needs the
                // per-member name table threaded into rt_container_format_p).
                fail("%p of a queue / dynamic array of tagged unions is not supported");
            }
        }
        const ir::Type e = std::get<ir::Type>(module_.pool.get(elem));
        if (e.kind == ir::Type::Kind::String || module_.pool.is_float(elem)) {
            return;
        }
        if (value_cat(elem) == ValueCat::scalar) {
            if (module_.pool.layout(elem).width > 64) {
                // TODO: %p of a queue / dynamic array element wider than 64 bits
                // (the runtime plane extraction is single-word).
                fail("%p of a queue / dynamic array element wider than 64 bits is not supported");
            }
            return;
        }
        // TODO: %p of a queue / dynamic array of nested aggregate / handle
        // elements (needs recursive runtime rendering).
        fail("%p of a queue / dynamic array with a nested aggregate element is not supported");
    }

    // The Scope side of a union type, whose members carry the names and payload
    // widths `%p` and the LRM 11.9 check need. Type itself does not derive Scope, so
    // the cast goes through the concrete union type.
    static const Scope& union_scope(const slang::ast::Type& ct) {
        return ct.isPackedUnion() ? static_cast<const Scope&>(ct.as<slang::ast::PackedUnionType>())
                                  : static_cast<const Scope&>(ct.as<slang::ast::UnpackedUnionType>());
    }

    // Bits [lsb, lsb+width(fty)) of the packed rvalue `v`, as a value of type
    // `fty`. Used to walk a packed struct / union member without needing an lvalue,
    // so a `%p` operand may be any expression and not just an addressable variable.
    ir::Index packed_slice(ir::Index v, uint32_t lsb, ir::Ref fty, ir::Builder& b, ir::SourceLoc l) {
        ir::Index x = v;
        if (lsb != 0) {
            const ir::Index sh = b.constant(module_.pool.put_int(make_int_type(32, false, false), lsb), l);
            x                  = b.binary(ir::Inst::Tag::Srl, v, sh, l);
        }
        return b.resize(x, fty, l);
    }

    // Render a singular (packed) operand under `%p` from its rvalue, for the four
    // cases LRM 21.2.1.6 names explicitly. Returns false for anything else, which
    // the caller renders as an ordinary integral / real leaf.
    bool expand_p_packed(ir::Index               v,
                         const slang::ast::Type& sty,
                         std::string&            frag,
                         std::vector<ir::Index>& args,
                         ir::Builder&            b,
                         ir::SourceLoc           l) {
        const slang::ast::Type& ct = sty.getCanonicalType();
        if (ct.isTaggedUnion()) {
            // "In the case of a tagged union, it shall print "tag:value" along with
            // the currently valid element." Which member that is only the run-time
            // tag knows, so this is the one %p shape that renders in the runtime
            // rather than expanding to literal text here.
            std::vector<ir::Builder::TaggedFmtRow> rows;
            for (const auto& f : union_scope(ct).membersOfType<FieldSymbol>()) {
                const slang::ast::Type& mt = f.getType();
                rows.push_back(
                  { f.name, mt.isVoid() ? 0u : static_cast<uint32_t>(mt.getBitWidth()) });
            }
            frag += "%s";
            args.push_back(b.tagged_fmt_p(v, module_.pool.layout(lower_type(sty)).width,
                                          union_tag_bits(ct), rows, l));
            return true;
        }
        if (ct.isPackedUnion() || ct.isUnpackedUnion()) {
            // "For unions, only the first declared elements shall be printed." Every
            // member overlays the LSBs, so the first one is the low bits of the flat
            // value. (An unpacked union lands here too: Clotho gives it the same flat
            // representation, LRM_NOTES.md note 24.)
            for (const auto& f : union_scope(ct).membersOfType<FieldSymbol>()) {
                const slang::ast::Type& mt = f.getType();
                frag += "'{";
                frag += f.name;
                frag += ':';
                expand_p_scalar(packed_slice(v, 0, lower_type(mt), b, l), mt, frag, args, b, l);
                frag += "}";
                return true;
            }
            return false; // a member-less union cannot occur, but do not assume it
        }
        if (ct.isStruct()) {
            // "A packed structure data type shall print its value as an assignment
            // pattern with named elements. Each element shall be printed under one of
            // these rules" — so a nested packed struct / union / enum member recurses.
            // (Only the packed form reaches here; an unpacked struct is an aggregate
            // and took the lvalue path.)
            frag += "'{";
            bool first = true;
            for (const auto& f : static_cast<const Scope&>(ct.as<slang::ast::PackedStructType>())
                                   .membersOfType<FieldSymbol>()) {
                if (!first) {
                    frag += ", ";
                }
                first                      = false;
                const slang::ast::Type& mt = f.getType();
                frag += f.name;
                frag += ':';
                expand_p_scalar(packed_slice(v, static_cast<uint32_t>(f.bitOffset), lower_type(mt), b, l),
                                mt, frag, args, b, l);
            }
            frag += "}";
            return true;
        }
        if (ct.isEnum()) {
            // "An enumerated data type shall print its value as an enumeration name
            // if the value is valid for that type. Otherwise the value shall print
            // according to the base type of the enumeration" — the fallback the
            // runtime applies when no member matches.
            frag += "%s";
            const EnumNameTable tbl = enum_name_table(ct.as<slang::ast::EnumType>());
            args.push_back(b.enum_name(v, tbl.rows, /*fmt_fallback=*/true, l));
            return true;
        }
        return false;
    }

    // A `%p` element that is already an rvalue: one of the four named singular
    // cases, else the ordinary integral / real leaf.
    void expand_p_scalar(ir::Index               v,
                         const slang::ast::Type& sty,
                         std::string&            frag,
                         std::vector<ir::Index>& args,
                         ir::Builder&            b,
                         ir::SourceLoc           l) {
        if (expand_p_packed(v, sty, frag, args, b, l)) {
            return;
        }
        frag += module_.pool.is_float(lower_type(sty)) ? "%g" : "'h%0h";
        args.push_back(v);
    }

    // `sty`, when non-null, is the slang type matching `ty`; it is threaded down so
    // a nested tagged union / packed struct / plain union / enum leaf can be
    // rendered per LRM 21.2.1.6 (none of which `ir::Type` can distinguish). Null
    // only where the slang type is genuinely unavailable, which falls back to the
    // plain integral leaf.
    void expand_p_lvalue(ir::Index               lv,
                         ir::Ref                 ty,
                         const slang::ast::Type* sty,
                         std::string&            frag,
                         std::vector<ir::Index>& args,
                         ir::Builder&            b,
                         ir::SourceLoc           l) {
        const ir::Type t = std::get<ir::Type>(module_.pool.get(ty));
        if (t.kind == ir::Type::Kind::UnpackedArray) {
            const slang::ast::Type* est =
              sty != nullptr ? &sty->getCanonicalType().as<slang::ast::FixedSizeUnpackedArrayType>().elementType
                             : nullptr;
            frag += "'{";
            const uint32_t n = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
            for (uint32_t k = 0; k < n; ++k) {
                if (k != 0) {
                    frag += ", ";
                }
                const int32_t coord =
                  t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k);
                const ir::Index idx =
                  b.constant(module_.pool.put_int(make_int_type(32, false, true),
                                                  static_cast<uint64_t>(static_cast<int64_t>(coord))),
                             l);
                expand_p_lvalue(b.elem_select(lv, idx, ty, l), t.element, est, frag, args, b, l);
            }
            frag += "}";
            return;
        }
        if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
            // `'{field:val, ...}` — LRM 21.2.1.6 requires the member names for an
            // unpacked struct ("an assignment pattern with named elements"); the leaf
            // radix and white space it leaves implementation-defined (LRM_NOTES.md).
            frag += "'{";
            const auto fields = module_.pool.struct_fields(t.fields_id);
            // Field order is declaration order on both sides, so the slang members
            // line up with the lowered field table index for index.
            std::vector<const slang::ast::Type*> mts;
            if (sty != nullptr) {
                for (const auto& f : static_cast<const Scope&>(
                       sty->getCanonicalType().as<slang::ast::UnpackedStructType>())
                                       .membersOfType<FieldSymbol>()) {
                    mts.push_back(&f.getType());
                }
            }
            for (uint32_t i = 0; i < fields.size(); ++i) {
                if (i != 0) {
                    frag += ", ";
                }
                frag += module_.pool.field_name(fields[i]);
                frag += ':';
                expand_p_lvalue(b.member_select(lv, i, ty, l), fields[i].type,
                                i < mts.size() ? mts[i] : nullptr, frag, args, b, l);
            }
            frag += "}";
            return;
        }
        if (t.kind == ir::Type::Kind::Queue || t.kind == ir::Type::Kind::DynArray) {
            // A queue / dynamic-array leaf renders at runtime over its live element
            // count (LRM 21.2.1.6), spliced in as a `%s` string argument.
            guard_container_p_element(t.element, sty);
            frag += "%s";
            args.push_back(b.container_fmt_p(lv, ty, l));
            return;
        }
        if (value_cat(ty) != ValueCat::scalar) {
            // TODO: %p of a string leaf (needs the element string rendering path).
            fail("%p of a string aggregate leaf is not supported");
        }
        // A singular leaf. With the slang type in hand this may still be one of LRM
        // 21.2.1.6's named cases (a nested tagged union, packed struct, plain union,
        // or enum); otherwise it is an integral / real leaf.
        const ir::Index v = b.unary(ir::Inst::Tag::Load, lv, l);
        if (sty != nullptr) {
            expand_p_scalar(v, *sty, frag, args, b, l);
            return;
        }
        frag += module_.pool.is_float(ty) ? "%g" : "'h%0h";
        args.push_back(v);
    }

    // Offset of the first `%p` in `fmt` that is a real conversion, skipping any
    // `%%` escape. `%%p` is a literal percent followed by the letter p, so its
    // `%p` substring must not be spliced over — doing so both corrupts the escape
    // and leaves the actual specifier behind for the runtime formatter to reject.
    // Fragments already spliced for earlier `%p` args never contain a bare `%p`,
    // so scanning from the start always lands on the pending one.
    static size_t find_p_spec(std::string_view fmt) {
        for (size_t i = 0; i + 1 < fmt.size(); ++i) {
            if (fmt[i] != '%') {
                continue;
            }
            if (fmt[i + 1] == '%') {
                ++i; // consume the escape, so its second % cannot start a match
                continue;
            }
            if (fmt[i + 1] == 'p') {
                return i;
            }
        }
        return std::string::npos;
    }

    void build_format(std::span<const Expression* const> format_args,
                      std::string&                       fmt,
                      std::vector<ir::Index>&            args,
                      ir::Builder&                       b,
                      char                               default_conv = 'd') {
        // Conversion chars (lowercase) of specifiers seen but not yet matched to
        // a value arg, in order (FIFO). Needed so a `%t` argument can be scaled
        // to ticks and a string object checked against %s.
        std::vector<char> pending;
        size_t            next = 0; // front of `pending`

        for (const Expression* arg : format_args) {
            if (arg->kind == ExpressionKind::EmptyArgument) {
                // An empty argument (adjacent commas) displays one space
                // (LRM §21.2.1).
                fmt += ' ';
                continue;
            }
            // A string-literal argument (SV-style) contributes format text, even
            // when width-converted; unwrap conversions to see the literal. A
            // literal that an earlier specifier is still waiting on is a value
            // argument instead ($display("%s", "hi") prints hi; oracle-matched).
            const Expression* lit = arg;
            while (lit->kind == ExpressionKind::Conversion) {
                lit = &lit->as<ConversionExpression>().operand();
            }
            if (lit->kind == ExpressionKind::StringLiteral && next >= pending.size()) {
                append_format_literal(fmt, lit->as<StringLiteral>().getValue(), pending);
            } else {
                const bool str  = is_string_expr(*arg);
                const bool fl   = arg->type->isFloating();
                char       conv = str ? 's' : (fl ? 'g' : default_conv);
                if (next < pending.size()) {
                    conv = pending[next++]; // consumed by an earlier specifier
                } else if (fl) {
                    // Bare real: the "default decimal format" (LRM §21.2.1.1)
                    // is unpinned for reals; %#g (6 significant digits,
                    // trailing zeros kept) matches iverilog byte for byte, per
                    // the oracle policy.
                    fmt += "%#g";
                } else {
                    // Bare value default: the task's radix, auto-sized
                    // (LRM §21.2.1.1); a string object formats as a string.
                    fmt += '%';
                    fmt += str ? 's' : default_conv;
                }
                if (conv == 'p') {
                    // Expand the aggregate operand into `'{...}` text plus a per-leaf
                    // value spec (LRM §21.2.1.6), splicing it in place of the `%p`
                    // token. The leaf args are pushed here, in the same order the
                    // spliced specs appear, so positional matching stays correct.
                    std::string frag;
                    expand_p_arg(*arg, frag, args, b);
                    if (const size_t pos = find_p_spec(fmt); pos != std::string::npos) {
                        fmt.replace(pos, 2, frag);
                    }
                    continue;
                }
                if (str && conv != 's') {
                    // TODO: %d/%h/... of a string object (would need the packed
                    // reinterpretation of its characters).
                    fail("a string argument to $display/$write requires %s");
                }
                const ir::SourceLoc al = loc(*arg);
                const bool          real_conv =
                  conv == 'e' || conv == 'E' || conv == 'f' || conv == 'F' || conv == 'g' || conv == 'G';
                ir::Index v = lower_expr(*arg, b);
                if (fl && !real_conv) {
                    switch (conv) {
                        case 'd':
                            // A real under %d prints its rounded integer value
                            // (LRM 6.12.1 conversion; matches iverilog).
                            v = b.float_cvt(ir::Inst::Tag::FtoI, v, make_int_type(64, false, true), al);
                            break;
                        case 't':
                            break; // scale_to_ticks below has the real path
                        default:
                            // %h / %o / %b / %c take integral operands only
                            // (LRM 21.2.1.1).
                            fail(std::string("%") + conv + " with a real argument is not supported");
                    }
                } else if (!fl && real_conv) {
                    // An integral argument under %e/%f/%g converts to real
                    // (LRM 6.12.1) so the runtime formats one representation.
                    v = b.float_cvt(ir::Inst::Tag::ItoF, v, module_.pool.real_type, al);
                }
                if (conv == 't') {
                    v = scale_to_ticks(*arg, v, b);
                }
                args.push_back(v);
            }
        }
        if (next < pending.size()) {
            fail("display format has more format specifiers than arguments (LRM 21.2.1.1)");
        }
    }

    // Match a display-family task name against `base` plus an optional radix
    // suffix ($displayb / $writeh / ...); returns the bare-argument default
    // conversion ('d' for the plain name, the suffix's radix otherwise) or 0
    // when the name does not match (LRM §21.2.1.1).
    static char display_radix(std::string_view name, std::string_view base) {
        if (!name.starts_with(base)) {
            return 0;
        }
        const std::string_view rest = name.substr(base.size());
        if (rest.empty()) {
            return 'd';
        }
        if (rest == "b" || rest == "o" || rest == "h") {
            return rest[0];
        }
        return 0;
    }

    // Lower $display / $write: format the arguments and write to standard output.
    // Build the $display-style message from `msg_args` and emit a severity report
    // (LRM 20.10 / 16.3) at `level`. Non-terminating; $fatal adds a finish after.
    void emit_severity(ir::Severity                       level,
                       const std::string&                 banner,
                       std::span<const Expression* const> msg_args,
                       const CallExpression&              call,
                       ir::Builder&                       b) {
        std::string            fmt;
        std::vector<ir::Index> args;
        build_format(msg_args, fmt, args, b);
        b.severity(static_cast<uint32_t>(level), banner, fmt, args, loc(call));
    }

    // Lower a severity system task: $info / $warning / $error / $fatal (LRM
    // 20.10). Each renders an optional $display-style message tail. $fatal's first
    // argument is the $finish verbosity level (a constant 0/1/2), the rest the
    // message; it reports, then terminates via $finish(level).
    void lower_severity_task(const CallExpression& call, std::string_view name, ir::Builder& b) {
        const std::string banner = banner_at(call.sourceRange.start());
        const auto        args   = call.arguments();
        if (name == "$fatal") {
            uint32_t                           level = 1;
            std::span<const Expression* const> msg   = args;
            if (!args.empty()) {
                slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
                slang::ast::EvalContext    ectx(actx);
                const slang::ConstantValue cv = args[0]->eval(ectx);
                if (cv.isInteger()) {
                    level = cv.integer().as<uint32_t>().value_or(1);
                }
                msg = args.subspan(1);
            }
            emit_severity(ir::Severity::Fatal, banner, msg, call, b);
            b.finish(finish_banner(call, "$fatal"), level, loc(call));
            return;
        }
        const ir::Severity sev = name == "$info"      ? ir::Severity::Info
                                 : name == "$warning" ? ir::Severity::Warning
                                                      : ir::Severity::Error;
        emit_severity(sev, banner, args, call, b);
    }

    void lower_display(const CallExpression& call, bool newline, ir::Builder& b, char default_conv) {
        std::string            fmt;
        std::vector<ir::Index> args;
        build_format(call.arguments(), fmt, args, b, default_conv);
        b.display(fmt, newline, args, loc(call));
    }

    // Lower $strobe / $strobeb / $strobeo / $strobeh (LRM 21.2.2): unlike
    // $display, the argument list is not evaluated here — it is compiled into
    // a synthesized task (build_strobe_body) whose body evaluates it, run once
    // at the Postponed region of the current time step (LRM: "That time is the
    // end of the current simulation time, when all the simulation events have
    // occurred for that simulation time, just before simulation time is
    // advanced"). The call site just pends that task.
    void lower_strobe(const CallExpression& call, ir::Builder& b, char default_conv, bool fd_arg) {
        if (fn_ctx_ != nullptr && !fn_ctx_->is_task) {
            // A function is a plain callable with no wheel pointer in its ABI
            // (the same restriction as $time / $realtime, see lower_sysfunc)
            // and no coroutine frame to ramp the deferred body's task-call
            // record through.
            // TODO: threading the wheel into the function ABI (the $time TODO
            // in lower_sysfunc) would lift this too, but $strobe additionally
            // needs a record slot to ramp its deferred body, which currently
            // only exists on a coroutine (record_slot() anchors on
            // coro_begin_) — a plain function has neither.
            fail("$strobe inside a function is not supported (no wheel in the ABI)");
        }
        const ir::FunctionId fid =
          build_deferred_body(call.arguments(), default_conv, loc(call), fd_arg, /*monitor=*/false);
        b.strobe_pend(fid, loc(call));
    }

    // Lower $monitor / $monitorb/o/h and $fmonitor (LRM 21.2.2): register a single
    // persistent monitor. Unlike $strobe (fire-once), the monitor body re-runs at
    // the Postponed region of EVERY subsequent time step and prints only when its
    // rendered output changed (runtime change-detection, rt_monitor_emit). A new
    // $monitor replaces the previous; $monitoron/$monitoroff enable/disable.
    void lower_monitor(const CallExpression& call, ir::Builder& b, char default_conv, bool fd_arg) {
        if (fn_ctx_ != nullptr && !fn_ctx_->is_task) {
            fail("$monitor inside a function is not supported (no wheel in the ABI)");
        }
        const ir::FunctionId fid =
          build_deferred_body(call.arguments(), default_conv, loc(call), fd_arg, /*monitor=*/true);
        b.monitor_set(fid, loc(call));
    }

    // Lower $fdisplay / $fwrite (LRM §21.3.3): the first argument is the
    // destination descriptor (an MCD or FD); the rest form the message.
    void lower_fdisplay(const CallExpression& call, bool newline, ir::Builder& b, char default_conv) {
        const auto args_in = call.arguments();
        if (args_in.empty()) {
            fail("$fdisplay / $fwrite requires a file-descriptor argument");
        }
        const ir::Index        fd = lower_expr(*args_in[0], b);
        std::string            fmt;
        std::vector<ir::Index> args;
        build_format(args_in.subspan(1), fmt, args, b, default_conv);
        b.fdisplay(fd, fmt, newline, args, loc(call));
    }

    // Lower $sformat / $swrite (LRM §21.3.3): render the trailing arguments like
    // $write and store the result into the destination string lvalue (the first
    // argument). $sformat's format (its second argument) must be a string literal;
    // $swrite takes $write-style interleaved literals and values.
    void lower_sformat(const CallExpression& call, bool is_sformat, ir::Builder& b, char default_conv = 'd') {
        const auto args = call.arguments();
        if (args.empty()) {
            fail("$sformat / $swrite requires a destination string argument");
        }
        if (is_sformat) {
            if (args.size() < 2) {
                fail("$sformat requires a format-string argument");
            }
            const Expression* fmt = args[1];
            while (fmt->kind == ExpressionKind::Conversion) {
                fmt = &fmt->as<ConversionExpression>().operand();
            }
            if (fmt->kind != ExpressionKind::StringLiteral) {
                // TODO: a runtime (non-literal) $sformat format string needs
                // dynamic string support, which Clotho lacks.
                fail("$sformat format must be a string literal");
            }
        }
        const ir::Index        dst = lower_lvalue(*args[0], b);
        std::string            fmt;
        std::vector<ir::Index> values;
        build_format(args.subspan(1), fmt, values, b, default_conv);
        b.sformat(dst, fmt, values, loc(call));
    }

    // Lower $sformatf (LRM §21.3.3): render like $sformat but yield a new string
    // value. The format (first argument) must be a string literal, like $sformat.
    ir::Index lower_sformatf(const CallExpression& call, ir::Builder& b) {
        const auto args = call.arguments();
        if (args.empty()) {
            fail("$sformatf requires a format-string argument");
        }
        const Expression* fa = args[0];
        while (fa->kind == ExpressionKind::Conversion) {
            fa = &fa->as<ConversionExpression>().operand();
        }
        if (fa->kind != ExpressionKind::StringLiteral) {
            // TODO: a runtime (non-literal) $sformatf format string needs
            // dynamic format parsing, which Clotho lacks.
            fail("$sformatf format must be a string literal");
        }
        std::string            fmt;
        std::vector<ir::Index> values;
        build_format(args, fmt, values, b);
        return b.sformatf(fmt, values, loc(call));
    }

    // Scale a %t argument from its module's time unit to design ticks: the runtime
    // converts ticks -> fs -> the $timeformat unit independent of the caller's
    // timescale (LRM §20.4.3). A value in module units times this instance's
    // time-unit multiplier yields ticks; the result is widened to 64 bits so the
    // runtime reads the full tick count.
    ir::Index scale_to_ticks(const Expression& arg, ir::Index v, ir::Builder& b) {
        const ir::SourceLoc l   = loc(arg);
        const ir::Ref       u64 = make_int_type(64, false, false);
        if (arg.type->isFloating()) {
            // A real (realtime) argument scales in the real domain, then rounds
            // to the nearest tick (FtoI rounds half away from zero); only
            // sub-tick fraction is lost, which the tick-based %t renderer
            // cannot represent anyway.
            ir::Index scaled = v;
            if (time_mul_ > 1) {
                const ir::Index mul =
                  b.constant(module_.pool.put_real(module_.pool.real_type, static_cast<double>(time_mul_)), l);
                scaled = b.binary(ir::Inst::Tag::FMul, v, mul, l);
            }
            return b.float_cvt(ir::Inst::Tag::FtoI, scaled, u64, l);
        }
        const ir::Index w = b.resize(v, u64, l);
        if (time_mul_ <= 1) {
            return w;
        }
        const ir::Index mul = b.constant(module_.pool.put_int(u64, time_mul_), l);
        return b.binary(ir::Inst::Tag::Mul, w, mul, l);
    }

    // Reject the one nonblocking-assignment target a subroutine (task or function)
    // cannot stage: a frame local or formal argument (both live in localmap). These
    // have no module-signal storage, and nba_target in the backend only walks to a
    // Signal root, so there is no shadow to defer the write into. A module signal,
    // static local, or unpacked-array element is fine: nba_classify walks subroutine
    // bodies, so a signal gets shadow storage and an array element defers through the
    // global runtime queue exactly as it does from a process.
    void check_subroutine_nba_target(const Expression& lhs) {
        switch (lhs.kind) {
            case ExpressionKind::Concatenation:
                for (const Expression* op : lhs.as<ConcatenationExpression>().operands()) {
                    check_subroutine_nba_target(*op);
                }
                return;
            case ExpressionKind::Conversion:
                check_subroutine_nba_target(lhs.as<ConversionExpression>().operand());
                return;
            case ExpressionKind::ElementSelect:
                check_subroutine_nba_target(lhs.as<ElementSelectExpression>().value());
                return;
            case ExpressionKind::RangeSelect:
                check_subroutine_nba_target(lhs.as<RangeSelectExpression>().value());
                return;
            case ExpressionKind::MemberAccess:
                check_subroutine_nba_target(lhs.as<MemberAccessExpression>().value());
                return;
            case ExpressionKind::NamedValue: {
                const ValueSymbol& vs = lhs.as<NamedValueExpression>().symbol;
                if (fn_ctx_->localmap.contains(&vs)) {
                    // TODO: nonblocking assignment to a subroutine local / formal argument.
                    fail("nonblocking assignment to a subroutine-local variable is not supported");
                }
                return;
            }
            default:
                // TODO: an unrecognized nonblocking lvalue shape inside a subroutine.
                fail("unsupported nonblocking-assignment target in a subroutine");
        }
    }

    // Lower an assignment. Returns the raw stored value (the RHS as written,
    // before LHS-type truncation) so an assignment used as an rvalue (LRM 11.3.1,
    // `y = (x = 5)`) can recover its value; the caller truncates to the LHS type.
    // Statement callers discard the return.
    ir::Index lower_assign(const AssignmentExpression& a, ir::Builder& b) {
        // Gate ordinary writes to a forced variable (LRM 10.6.2). Only a whole-var
        // write is gated in Phase 1; a select-write to a force target, or a
        // compound update, is guarded loud.
        if (const ValueSymbol* root = lvalue_root(a.left())) {
            if (ForceInfo* fi = force_info_of(*root)) {
                if (force_target_var(a.left()) == nullptr) {
                    fail("assignment to a bit/part/element-select of a force-target "
                         "variable is not supported (Phase 2)");
                }
                if (a.isCompound()) {
                    fail("compound assignment to a force-target variable is not supported");
                }
                return gated_store(a, *fi, b);
            }
        }
        if (a.left().type->isEvent()) {
            // `e2 = e1` (merge) / `e = null` (LRM 15.5.5): event variables are
            // handles; assignment aliases the underlying sync object. Tier 2 —
            // needs event reference semantics (docs/design/named-events.md).
            fail("event assignment is not supported");
        }
        if (a.isNonBlocking() && a.left().kind == ExpressionKind::MemberAccess &&
            a.left().as<MemberAccessExpression>().member.kind == SymbolKind::ClassProperty) {
            // TODO: nonblocking assignment to a class property. The aggregate NBA
            // staging path shadows a signal's storage, but an object body is a heap
            // block with no per-object shadow (docs/design/classes.md §8).
            fail("nonblocking assignment to a class property is not supported");
        }
        if (const auto* pat = as_assignment_pattern(a.left())) {
            // `'{a, b, c} = rhs` (LRM 10.9): a positional assignment-pattern
            // lvalue. Must be intercepted ahead of the is_aggregate /
            // is_unpacked_array dispatch below -- a.left().type mirrors
            // whatever aggregate/packed type slang assigned the pattern, which
            // would otherwise misroute into the ordinary whole-object paths and
            // hit lower_lvalue's default case (a pattern has no single address).
            if (a.left().kind != ExpressionKind::SimpleAssignmentPattern) {
                // "the positional notation shall be required" — a keyed or
                // replicated pattern is illegal as an lvalue.
                fail("keyed or replicated assignment pattern is not supported as an "
                     "lvalue");
            }
            if (a.isCompound()) {
                fail("compound assignment to an assignment-pattern lvalue is not "
                     "legal SystemVerilog");
            }
            if (a.timingControl != nullptr) {
                // TODO: intra-assignment timing control on a pattern lvalue.
                fail("intra-assignment timing control on an assignment-pattern "
                     "lvalue is not supported");
            }
            const ir::Inst::Tag tag = a.isNonBlocking() ? ir::Inst::Tag::StoreNb : ir::Inst::Tag::Store;
            return lower_pattern_assign(*pat, a.right(), tag, b, loc(a));
        }
        if (is_aggregate(*a.left().type)) {
            // Whole unpacked-struct assignment: decompose to per-member stores
            // (blocking or nonblocking). Each member commits independently, which
            // is whole-struct NBA semantics.
            const ir::SourceLoc l = loc(a);
            if (a.isCompound()) {
                fail("compound assignment to an unpacked struct is not supported");
            }
            if (a.timingControl != nullptr) {
                fail("intra-assignment timing control (#/@ on an assignment) is not supported");
            }
            const ir::Inst::Tag tag = a.isNonBlocking() ? ir::Inst::Tag::StoreNb : ir::Inst::Tag::Store;
            emit_struct_store(lower_lvalue(a.left(), b), lower_type(*a.left().type), a.right(), tag, b, l);
            return true_const(b, l);
        }
        if (a.isCompound()) {
            return lower_compound_assign(a, b);
        }
        if (a.timingControl != nullptr) {
            // Intra-assignment timing (LRM 9.4.5): sample the RHS now, suspend on
            // the delay/event, then store the sampled value. The blocking form is a
            // pure reorder over the existing Delay/Wait suspends — the sampled RHS
            // is an SSA value live across the suspend, which CoroSplit spills into
            // the process frame. The nonblocking form (`<= #d`) must not block the
            // process and instead schedules a detached future update; that needs
            // scheduler infrastructure not present yet.
            if (a.isNonBlocking()) {
                // Nonblocking form: sample now, do not block, commit after the
                // timing via a detached scheduled store. Only a whole scalar target
                // (integral or real) is lowered — the record is monomorphized per
                // whole signal — so selects / concats / aggregates (needing the
                // masked/array record path) fail loud, a documented follow-up
                // (docs/design/intra-assignment-timing.md). A real rides its IEEE
                // pattern through the same narrow record (intra_pack_mm).
                const bool whole_scalar =
                  (a.left().kind == ExpressionKind::NamedValue || a.left().kind == ExpressionKind::HierarchicalValue) &&
                  (a.left().type->isIntegral() || a.left().type->isFloating()) && !a.left().type->isUnpackedArray();
                if (!whole_scalar) {
                    fail("nonblocking intra-assignment timing is only supported for a whole "
                         "integral or real scalar target");
                }
                const TimingControl& tc = *a.timingControl;
                if (tc.kind == TimingControlKind::Delay) {
                    const Expression& delay_expr = tc.as<DelayControl>().expr;
                    // A compile-time `#0` nonblocking assignment is identical to a plain
                    // `<= ` — the update lands in the current instant's NBA region — so
                    // lower it as a normal NBA. This keeps update ordering to a signal
                    // uniform with its other NBAs (LRM 10.4.2, statement-execution order:
                    // last written wins) via the one block-commit path, instead of
                    // splitting the same signal across block-commit and the deferred
                    // record path (whose commit order is fixed, not execution order).
                    slang::ast::ASTContext     ectx(*scope_, slang::ast::LookupLocation::max);
                    slang::ast::EvalContext    ev(ectx);
                    const slang::ConstantValue cv = delay_expr.eval(ev);
                    if (cv.isInteger()) {
                        const auto v = cv.integer().as<uint64_t>();
                        if (v && *v == 0) {
                            const ir::Index val0 = lower_expr(a.right(), b);
                            b.binary(ir::Inst::Tag::StoreNb, lower_lvalue(a.left(), b, /*is_write=*/true), val0,
                                     loc(a));
                            return val0;
                        }
                    }
                    const ir::Index val   = lower_expr(a.right(), b);
                    const ir::Index delay = scaled_delay(delay_expr, b);
                    b.store_nb_delay(lower_lvalue(a.left(), b, /*is_write=*/true), val, delay, loc(a));
                    return val;
                }
                // Event / repeat-event form: `x <= @e y` / `x <= repeat(N) @e y`.
                // Sample the value (and N) now; store after N occurrences of the
                // trigger edge. Only a single (signal, edge) trigger is lowered.
                if (a.left().type->isFloating()) {
                    // TODO: real target on the event form of intra-assignment timing
                    // (the delay form works via intra_pack_mm; the event arm/fire path
                    // has a real-value gap).
                    fail("nonblocking intra-assignment event timing on a real target is "
                         "not supported");
                }
                const TimingControl* evt   = &tc;
                ir::Index            count = ir::Index{};
                if (tc.kind == TimingControlKind::RepeatedEvent) {
                    const RepeatedEventControl& rec = tc.as<RepeatedEventControl>();
                    if (rec.expr.type->isFloating()) {
                        fail("repeat with a real count is not supported");
                    }
                    evt   = &rec.event;
                    count = lower_expr(rec.expr, b);
                } else {
                    // Plain `@e` waits for one occurrence.
                    count = b.constant(module_.pool.put_int(make_int_type(32, false, false), 1), loc(a));
                }
                if (!is_event_control(*evt)) {
                    fail("nonblocking intra-assignment requires a delay or event control");
                }
                std::vector<ir::WaitEvent> events;
                if (collect_wait_events(*evt, events) != nullptr) {
                    // TODO: `iff` on a nonblocking intra-assignment event trigger —
                    // the deferred-record path (store_nb_event) has no guard hook.
                    fail("iff qualifier on a nonblocking intra-assignment event is not supported");
                }
                if (events.size() != 1) {
                    // TODO: a multi-signal trigger `@(a or b)` needs the record on
                    // several trigger lists with first-fire-wins removal.
                    fail("nonblocking intra-assignment multi-signal event trigger is not supported");
                }
                const ir::Index val = lower_expr(a.right(), b);
                b.store_nb_event(lower_lvalue(a.left(), b, /*is_write=*/true),
                                 val,
                                 count,
                                 events[0].signal,
                                 static_cast<uint32_t>(events[0].edge),
                                 loc(a));
                return val;
            }
            const bool string_lhs =
              is_string_expr(a.left()) || (a.left().kind == ExpressionKind::ElementSelect &&
                                           is_string_expr(a.left().as<ElementSelectExpression>().value()));
            if (string_lhs || is_unpacked_array(a.left())) {
                // TODO: intra-assignment timing on a string / whole-array target —
                // the string/array store paths evaluate the LHS before the RHS, so
                // reordering them across the suspend needs care.
                fail("intra-assignment timing on a string or array target is not supported");
            }
            const ir::Index rhs = lower_expr(a.right(), b);
            lower_intra_timing(*a.timingControl, b, loc(a));
            if (a.left().kind == ExpressionKind::Concatenation) {
                store_concat(a.left().as<ConcatenationExpression>(), rhs, ir::Inst::Tag::Store, b, loc(a));
                return rhs;
            }
            b.binary(ir::Inst::Tag::Store, lower_lvalue(a.left(), b, /*is_write=*/true), rhs, loc(a));
            return rhs;
        }
        if (a.isNonBlocking() && fn_ctx_ != nullptr) {
            // A subroutine (task or function) runs in its caller's time step; an NBA
            // stages into the target signal's shadow and commits in that instant's
            // NBA region (the backend's nba_classify scans subroutine bodies). A
            // function is legal here per LRM 13.4.4 ("nonblocking assignments ...
            // shall be allowed inside a function") — it schedules the update and
            // returns immediately, no time consumed. slang rejects the one illegal
            // case upstream (a module-signal NBA from a constant function). Only
            // module-signal targets have a shadow, so reject the rest.
            check_subroutine_nba_target(a.left());
        }
        if (is_dyn_array(a.left())) {
            if (a.isNonBlocking()) {
                // TODO: nonblocking assignment to a dynamic array (needs a
                // handle-aware NBA staging path; the per-signal shadow is
                // plane-shaped).
                fail("nonblocking assignment to a dynamic array is not supported");
            }
            return lower_dyn_array_assign(a, b);
        }
        if (is_queue(a.left())) {
            return lower_queue_assign(a, b);
        }
        if (is_assoc(a.left())) {
            if (a.isNonBlocking()) {
                // TODO: nonblocking assignment to an associative array (needs a
                // handle-aware NBA staging path).
                fail("nonblocking assignment to an associative array is not supported");
            }
            return lower_assoc_assign(a, b);
        }
        if (is_unpacked_array(a.left())) {
            // A whole blocking copy of one trivially copyable plain array into
            // another plain array is a single memcpy of the storage (AggCopy). A
            // nonblocking copy, a `'{...}` pattern, a string-literal assignment,
            // or a slice on either side decomposes per element: each leaf store
            // into an array element rides the backend's deferred array-NBA queue
            // (nba_classify_ir) for the NBA case. A string array (heap-owning
            // elements) is still unsupported.
            const ir::Ref       ty        = lower_type(*a.left().type);
            const Expression&   src       = unwrap_conversion(a.right());
            const ir::Inst::Tag tag       = a.isNonBlocking() ? ir::Inst::Tag::StoreNb : ir::Inst::Tag::Store;
            const bool          whole_lhs = is_whole_array_lvalue(a.left());
            if (is_indexed_array_slice(a.left())) {
                // `a[i +: n] = rhs` / `<= rhs`: the target positions are runtime
                // indices, so there is no anchored slice lvalue to store through.
                // Resolve the RHS to an array lvalue of the slice's type and copy it
                // in position-wise; an out-of-range position drops its write (LRM
                // 7.4.5), the same as an ordinary `a[i] = v`.
                emit_indexed_slice_copy(a.left().as<RangeSelectExpression>(),
                                        array_copy_source(a.left(), src, ty, b, loc(a)),
                                        /*into_slice=*/true, tag, b, loc(a));
                return true_const(b, loc(a));
            }
            if (!a.isNonBlocking() && whole_lhs && is_trivially_copyable(ty) && is_whole_array_lvalue(src) &&
                !is_assoc_element_select(a.left()) && !is_assoc_element_select(src)) {
                b.agg_copy(lower_lvalue(a.left(), b), lower_lvalue(src, b), ty, loc(a));
                return true_const(b, loc(a));
            }
            if (as_assignment_pattern(src)) {
                // `mem = '{...}`: element-wise store of the (slang-ordered) pattern
                // into a scalar-element unpacked array (`is_aggregate` routes an
                // array of aggregates through emit_struct_store instead).
                emit_agg_store(lower_lvalue(a.left(), b), ty, src, tag, b, loc(a));
                return true_const(b, loc(a));
            }
            if (src.kind == ExpressionKind::StringLiteral) {
                // `mem = "literal"` (LRM 5.9): same element-wise store as the
                // '{...} pattern case above.
                emit_agg_store(lower_lvalue(a.left(), b), ty, src, tag, b, loc(a));
                return true_const(b, loc(a));
            }
            const bool slice_src = src.kind == ExpressionKind::RangeSelect && is_unpacked_array(src);
            if (is_trivially_copyable(ty) && (is_whole_array_lvalue(src) || slice_src)) {
                // Array-to-array copy where a fast memcpy does not apply: a
                // nonblocking copy, or a slice on either side (a constant-bounds
                // ArrSlice lvalue, or an indexed slice materialized into a temp).
                // Per-element, element-order (position k of dst <- position k of
                // the source), reading the source through a staging temp when the
                // two may overlap. A single-memcpy deferred record for the NBA
                // whole-array case is the perf follow-up in PERFORMANCE.md.
                emit_agg_copy(
                  lower_lvalue(a.left(), b), array_copy_source(a.left(), src, ty, b, loc(a)), ty, tag, b, loc(a));
                return true_const(b, loc(a));
            }
            if (src.kind == ExpressionKind::Call && is_trivially_copyable(ty)) {
                // `arr = f(...)`: the callee returns its result into a canonical
                // aggregate temp (the call result lvalue); copy it into the array
                // target element-wise (a flat / narrowed target is not memcpy-
                // compatible with the canonical result — the same layout hazard the
                // by-value argument path handles). Blocking and nonblocking both
                // decompose per element.
                const std::optional<ir::Index> cv = lower_user_call(src.as<CallExpression>(), b);
                if (!cv) {
                    fail("whole-array assignment from a void call");
                }
                emit_agg_copy(lower_lvalue(a.left(), b), *cv, ty, tag, b, loc(a));
                return true_const(b, loc(a));
            }
            // TODO: whole-array copy of a string array (heap-owning elements) —
            // element-wise deep copy.
            fail("whole unpacked array assignment is not supported");
        }
        // s[i] = c writes one character in place; out-of-range or a zero byte is
        // a no-op (LRM 6.16.2). The LHS element is byte-typed, so detect it via
        // the selected base.
        if (a.left().kind == ExpressionKind::ElementSelect &&
            is_string_expr(a.left().as<ElementSelectExpression>().value())) {
            if (a.isNonBlocking()) {
                // TODO: nonblocking assignment to strings (needs a string-aware
                // NBA staging path).
                fail("nonblocking assignment to a string is not supported");
            }
            const ElementSelectExpression& es  = a.left().as<ElementSelectExpression>();
            const ir::Index                str = lower_lvalue(es.value(), b);
            const ir::Index                idx = lower_index(es.selector(), b);
            const ir::Index                chr = lower_expr(a.right(), b);
            b.str_putc(str, idx, chr, loc(a));
            return chr;
        }
        if (is_string_expr(a.left()) && a.isNonBlocking()) {
            // TODO: nonblocking assignment to strings (needs a string-aware NBA
            // staging path; the per-signal shadow is plane-shaped).
            fail("nonblocking assignment to a string is not supported");
        }
        if (a.isNonBlocking() && a.left().kind == ExpressionKind::ElementSelect &&
            is_queue(a.left().as<ElementSelectExpression>().value())) {
            // TODO: nonblocking assignment to a queue element (needs a
            // handle-aware NBA staging path; the per-signal shadow is
            // plane-shaped and cannot reach the heap ring buffer).
            fail("nonblocking assignment to a queue element is not supported");
        }
        // StoreNb gets correct two-phase NBA semantics in the backend: the RHS is
        // sampled here in the active region and committed in the NBA update region.
        // Intra-assignment timing (`<= #5`) is still rejected above, so the deferred
        // update always lands in the current instant's NBA region.
        const ir::Inst::Tag tag = a.isNonBlocking() ? ir::Inst::Tag::StoreNb : ir::Inst::Tag::Store;
        const ir::Index     rhs = lower_expr(a.right(), b);
        if (a.left().kind == ExpressionKind::Concatenation) {
            store_concat(a.left().as<ConcatenationExpression>(), rhs, tag, b, loc(a));
            return rhs;
        }
        // A tagged-union member write needs no special case: LRM 11.9 forbids it
        // from moving the tag (only a whole-value `tagged` expression does that), so
        // it is an ordinary narrowing store over the member's part-select, guarded
        // against the current tag inside lower_member_lvalue.
        b.binary(tag, lower_lvalue(a.left(), b, /*is_write=*/true), rhs, loc(a));
        return rhs;
    }

    // Whole dynamic-array assignment (LRM 7.5): `arr = new[n]` / `arr = new[n](src)`
    // (allocate + optional element copy) or `arr = other` (deep copy). Element
    // writes (`arr[i] = x`) are ordinary Stores over an ElemSelect and do not
    // reach here.
    ir::Index lower_dyn_array_assign(const AssignmentExpression& a, ir::Builder& b) {
        const ir::SourceLoc l   = loc(a);
        const ir::Index     dst = lower_lvalue(a.left(), b);
        const ir::Ref       aty = lower_type(*a.left().type);
        // `d = '{e0, e1, ...}` (LRM 10.9): the source is an assignment-pattern
        // literal, not another handle — materialize it element-wise rather than
        // deep-copying a handle (emit_handle_literal_init allocates + stores).
        if (as_assignment_pattern(a.right()) != nullptr) {
            emit_agg_store(dst, aty, a.right(), ir::Inst::Tag::Store, b, l);
            return dst;
        }
        if (a.right().kind == ExpressionKind::NewArray) {
            const auto&       na   = a.right().as<slang::ast::NewArrayExpression>();
            const ir::Index   size = lower_expr(na.sizeExpr(), b);
            const Expression* init = na.initExpr();
            if (init != nullptr && as_assignment_pattern(*init) != nullptr) {
                // `new[N]('{...}')`: allocate N default-filled, then store each
                // pattern element at its position (a shorter pattern leaves the tail
                // at the element default; a longer one is truncated to N). The init
                // is a literal, not a copyable handle.
                b.dyn_array_new(dst, size, dst, /*has_init*/ false, aty, l);
                emit_dyn_pattern_fill(dst, aty, *as_assignment_pattern(*init), b, l);
            } else if (init != nullptr) {
                b.dyn_array_new(dst, size, lower_lvalue(*init, b), /*has_init*/ true, aty, l);
            } else {
                b.dyn_array_new(dst, size, dst, /*has_init*/ false, aty, l);
            }
            return dst;
        }
        // arr = other: deep copy the source handle (value semantics).
        b.dyn_array_copy(dst, lower_lvalue(a.right(), b), aty, l);
        return dst;
    }

    // Store each element of an assignment-pattern literal into an already-allocated
    // dynamic array `dst` at its positional coordinate. Used for `new[N]('{...}')`
    // where the array is sized to N and the pattern fills the low elements; a
    // replicated pattern (`'{M{x}}`) expands its single stored copy M times.
    void emit_dyn_pattern_fill(ir::Index                                          dst,
                               ir::Ref                                            aty,
                               const slang::ast::AssignmentPatternExpressionBase& pat,
                               ir::Builder&                                       b,
                               ir::SourceLoc                                      l) {
        const ir::Type t     = std::get<ir::Type>(module_.pool.get(aty));
        const auto     elems = pat.elements();
        const uint32_t n     = static_cast<uint32_t>(elems.size());
        const uint32_t reps =
          pat.kind == ExpressionKind::ReplicatedAssignmentPattern
            ? static_cast<uint32_t>(const_uint(pat.as<ReplicatedAssignmentPatternExpression>().count()))
            : 1;
        for (uint32_t k = 0; k < n * reps; ++k) {
            const ir::Index idx = b.constant(module_.pool.put_int(make_int_type(32, false, true), k), l);
            emit_agg_store(b.elem_select(dst, idx, aty, l), t.element, *elems[k % n], ir::Inst::Tag::Store, b, l);
        }
    }

    // A dynamic-array built-in method used as an rvalue or statement (LRM 7.5).
    // The receiver arrives as arguments()[0], like a string method.
    ir::Index lower_dyn_array_method(std::string_view      name,
                                     const CallExpression& call,
                                     ir::Builder&          b,
                                     ir::SourceLoc         l) {
        const ir::Index arr = lower_lvalue(*call.arguments()[0], b);
        const ir::Ref   aty = lower_type(*call.arguments()[0]->type);
        if (name == "size") {
            return b.resize(b.dyn_array_size(arr, aty, l), lower_type(*call.type), l);
        }
        if (name == "delete") {
            return b.dyn_array_delete(arr, aty, l);
        }
        if (name == "reverse") {
            return b.dyn_array_reverse(arr, aty, l);
        }
        if (name == "sort" || name == "rsort") {
            guard_ordering_sort(name, call);
            return b.dyn_array_sort(arr, name == "rsort", aty, l);
        }
        if (name == "shuffle") {
            guard_shuffle();
            return b.dyn_array_shuffle(arr, aty, l);
        }
        if (is_locator_method(name) || is_reduction_method(name)) {
            return lower_array_iter_method(name, call, arr, b, l);
        }
        // TODO: sort/rsort `with` clause (LRM 7.12.2), and 4-state / wide sort.
        fail("dynamic array method '" + std::string(name) + "' is not supported");
    }

    // Loud guard for shuffle() (LRM 7.12.2): the per-process RNG lives in the
    // process coroutine frame (LRM 18.13), so it is only legal directly in a
    // process — a function/task body has no frame RNG (same restriction as
    // $urandom; threading the caller RNG through the call ABI is future work).
    void guard_shuffle() {
        if (fn_ctx_ != nullptr) {
            fail("shuffle inside a function/task is not supported yet (no per-process RNG "
                 "in the call frame); call it directly from a process");
        }
    }

    // Loud guard for the array ordering methods sort()/rsort() (LRM 7.12.2): the
    // V1 comparator handles a 2-state integral (width <= 64) or real element and
    // no `with` clause. 4-state ordering (x/z placement is LRM-unspecified), wide
    // elements, and a keyed `with` comparator are documented follow-ups.
    void guard_ordering_sort(std::string_view name, const CallExpression& call) {
        const auto& sci = std::get<CallExpression::SystemCallInfo>(call.subroutine);
        if (sci.getIteratorInfo().first != nullptr) {
            fail("'" + std::string(name) + "' with a `with` clause is not supported");
        }
        const slang::ast::Type* et = call.arguments()[0]->type->getArrayElementType();
        const slang::ast::Type& ec = et->getCanonicalType();
        const bool ok = ec.isFloating() || (ec.isIntegral() && !ec.isFourState() && ec.getBitWidth() <= 64);
        if (!ok) {
            fail("'" + std::string(name) + "' is only supported for a 2-state integral (width <= 64) or real element");
        }
    }

    // The LRM 7.12.1 array locator methods. All ten return a queue: of elements,
    // or of `int` indices for the `_index` forms. `find*` require a `with` clause;
    // min/max/unique take one optionally.
    static bool is_locator_method(std::string_view name) {
        return name == "find" || name == "find_index" || name == "find_first" || name == "find_first_index" ||
               name == "find_last" || name == "find_last_index" || name == "min" || name == "max" ||
               name == "unique" || name == "unique_index";
    }

    // The LRM 7.12.3 array reduction methods, which fold the array to one scalar.
    static bool is_reduction_method(std::string_view name) {
        return name == "sum" || name == "product" || name == "and" || name == "or" || name == "xor";
    }

    // The LRM 7.12.2 array ordering methods, which mutate the array in place.
    static bool is_ordering_method(std::string_view name) {
        return name == "reverse" || name == "sort" || name == "rsort" || name == "shuffle";
    }

    // A built-in method whose receiver is a container: a dynamic array (LRM 7.5), a
    // queue (7.10.2), an associative array (7.9), or any of them carrying a 7.12
    // manipulation method. The receiver arrives as arguments()[0] and the name
    // carries no '$', like a string method. nullopt when the call is something
    // else, so the rvalue, statement and lvalue paths can each fall through to
    // their own next case.
    std::optional<ir::Index> lower_container_method(const CallExpression& call, ir::Builder& b, ir::SourceLoc l) {
        const std::string_view name = call.getSubroutineName();
        if (name.empty() || name[0] == '$' || call.arguments().empty()) {
            return std::nullopt;
        }
        const Expression& recv = *call.arguments()[0];
        if (is_dyn_array(recv)) {
            return lower_dyn_array_method(name, call, b, l);
        }
        if (is_queue(recv)) {
            return lower_queue_method(name, call, b, l);
        }
        if (is_assoc(recv)) {
            return lower_assoc_method(name, call, b, l);
        }
        // LRM 7.12 allows the manipulation methods on any unpacked array, and a
        // fixed-size one reaches none of the dispatches above. Refused by name
        // here, on the path every caller shares, so it does not surface as
        // "system call used where a user subroutine was expected".
        // TODO: array manipulation methods on a fixed-size unpacked array. Needs
        // declared-range index mapping -- an `_index` result and the iterator index
        // are declared indices, not 0-based offsets.
        if (is_unpacked_array(recv) &&
            (is_locator_method(name) || is_reduction_method(name) || is_ordering_method(name))) {
            fail("array method '" + std::string(name) + "' on a fixed-size unpacked array is not supported");
        }
        return std::nullopt;
    }

    // An active `with` iterator clause (LRM 7.12 / 7.12.4): the element variable
    // slang created for the clause, and the cell holding the index that the
    // clause's `item.index` reads. A stack, so a nested clause resolves to the
    // innermost binding, and so the inner dedup scan of unique() can retarget the
    // index without disturbing the outer one.
    struct IterBinding {
        const slang::ast::ValueSymbol* var = nullptr;
        TempCell                       index;
    };
    std::vector<IterBinding> iter_stack_;

    // `item.index` inside a `with` clause (LRM 7.12.4): the current iteration's
    // index. slang resolves the user's chosen index-method name to this builtin
    // and hands over the iterator variable as the receiver, so the binding is
    // found by symbol identity rather than by name.
    std::optional<ir::Index> lower_iterator_index(const CallExpression& call, ir::Builder& b, ir::SourceLoc l) {
        const auto& args = call.arguments();
        if (args[0]->kind != ExpressionKind::NamedValue) {
            return std::nullopt;
        }
        const slang::ast::Symbol& sym = args[0]->as<ValueExpressionBase>().symbol;
        if (sym.kind != slang::ast::SymbolKind::Iterator) {
            return std::nullopt;
        }
        if (args.size() > 1 && const_uint(*args[1]) != 1) {
            // TODO: `item.index(d)` for d > 1 needs multidimensional array
            // manipulation methods, which need multidimensional dynamic arrays.
            fail("the iterator index method is only supported for dimension 1");
        }
        for (size_t k = iter_stack_.size(); k-- > 0;) {
            if (iter_stack_[k].var == &sym) {
                const ir::Index cur = b.unary(ir::Inst::Tag::Load, iter_stack_[k].index.lv(b, l), l);
                return b.resize(cur, lower_type(*call.type), l);
            }
        }
        fail("the iterator index method is only supported inside its own `with` clause");
    }

    // A locator (LRM 7.12.1) or reduction (7.12.3) method on a dynamic array or
    // queue, together with the `with` iterator clause both families share.
    //
    // All fifteen lower to one IR loop over the container rather than to a runtime
    // helper the way the ordering methods do. The clause is arbitrary lowered IR,
    // so it has to be evaluated in the frontend anyway — and going through the
    // ordinary expression path is what makes a 4-state, wide, real or string
    // element work with no per-element-type comparator in the runtime. The
    // receiver handle and the element count are read once on entry: resizing the
    // container from inside the clause is undefined per 7.12, same as mutating the
    // array a foreach walks.
    //
    // A locator fills a fresh queue temp and returns its handle; a reduction folds
    // into an accumulator at the result type's width, so a `byte` sum wraps like
    // the LRM's worked example (7.12.3) rather than widening.
    ir::Index lower_array_iter_method(std::string_view      name,
                                      const CallExpression& call,
                                      ir::Index             arr,
                                      ir::Builder&          b,
                                      ir::SourceLoc         l) {
        using T                          = ir::Inst::Tag;
        const Expression& recv           = *call.arguments()[0];
        const auto&       sci            = std::get<CallExpression::SystemCallInfo>(call.subroutine);
        const auto [iter_expr, iter_var] = sci.getIteratorInfo();

        const bool      queue = is_queue(recv);
        const ir::Ref   aty   = lower_type(*recv.type);
        const ir::Ref   i32   = make_int_type(32, false, true);
        const ir::Ref   bit1  = make_int_type(1, false, false);
        const ir::Index one1  = b.constant(module_.pool.put_int(bit1, 1), l);
        const ir::Index zero1 = b.constant(module_.pool.put_int(bit1, 0), l);

        // 0 .. size-1, with the count snapshotted like a foreach bound.
        const TempCell  idx   = make_temp_cell(i32, "arrm_idx");
        const TempCell  bound = make_temp_cell(i32, "arrm_bound");
        const ir::Index size  = queue ? b.queue_size(arr, aty, l) : b.dyn_array_size(arr, aty, l);
        b.binary(T::Store, bound.lv(b, l), b.resize(size, i32, l), l);
        b.binary(T::Store, idx.lv(b, l), b.constant(module_.pool.put_int(i32, 0), l), l);

        if (iter_var != nullptr) {
            declare_storage(iter_var->as<slang::ast::VariableSymbol>(), /*force_frame*/ true);
        }

        // The key is the clause's value, or the element itself when the clause is
        // omitted -- 7.12.1 defines the bare form as "as if a with(item) clause
        // were specified". A find* predicate reduces the same clause to one bit.
        const auto elem_at = [&](ir::Index k) { return b.unary(T::Load, b.elem_select(arr, k, aty, l), l); };
        const auto bind    = [&](ir::Index k) {
            if (iter_var != nullptr) {
                b.binary(T::Store, value_lvalue(*iter_var, b, l), elem_at(k), l);
            }
        };
        const auto key_of = [&](ir::Index k) {
            return iter_expr != nullptr ? lower_expr(*iter_expr, b) : elem_at(k);
        };

        const slang::ast::Type& kty = iter_expr != nullptr ? *iter_expr->type : *recv.type->getArrayElementType();
        const bool              key_real = kty.isFloating();
        const bool              key_str  = kty.getCanonicalType().isString();
        const bool              indexed  = name.ends_with("_index");
        const bool              is_red   = is_reduction_method(name);
        const bool              minmax   = name == "min" || name == "max";
        const bool              uniq     = name == "unique" || name == "unique_index";
        const ir::Ref           rty      = lower_type(*call.type);

        ir::Index res{};
        TempCell  acc;
        if (is_red) {
            // The fold's identity, so a one-element array reduces to that element:
            // 0 for sum / or / xor, 1 for product, all ones for and. An EMPTY array
            // does not yield the identity though -- see the return below.
            acc                  = make_temp_cell(rty, "arrm_acc");
            const ir::Index seed = b.constant(module_.pool.put_int(rty, name == "product" ? 1 : 0), l);
            b.binary(T::Store, acc.lv(b, l), name == "and" ? b.unary(T::Bnot, seed, l) : seed, l);
        } else {
            res = make_arg_temp(rty, b, l);
            b.queue_delete(res, res, /*has_idx=*/false, rty, l);
        }

        TempCell best, have, key_cell, dup, scan;
        if (minmax) {
            // `best` is only read once `have` is set, so it needs no initializer.
            best = make_temp_cell(lower_type(kty), "arrm_best");
            have = make_temp_cell(bit1, "arrm_have");
            b.binary(T::Store, have.lv(b, l), zero1, l);
        }
        if (uniq) {
            key_cell = make_temp_cell(lower_type(kty), "arrm_key");
            dup      = make_temp_cell(bit1, "arrm_dup");
            scan     = make_temp_cell(i32, "arrm_scan");
        }

        iter_stack_.push_back(IterBinding{ .var = iter_var, .index = idx });

        b.open_region();
        const ir::Index      cur   = b.unary(T::Load, idx.lv(b, l), l);
        const ir::Index      lpred = b.binary(T::Lt, cur, b.unary(T::Load, bound.lv(b, l), l), l);
        const ir::ExtraSlice cond  = b.close_region();

        b.open_region();
        const ir::Index k = b.unary(T::Load, idx.lv(b, l), l);
        bind(k);
        if (is_red) {
            const T     op = name == "sum"  ? T::Add
                             : name == "product" ? T::Mul
                             : name == "and"     ? T::Band
                             : name == "or"      ? T::Bor
                                                 : T::Bxor;
            const ir::Index v = key_of(k);
            b.binary(T::Store,
                     acc.lv(b, l),
                     b.binary(op, b.unary(T::Load, acc.lv(b, l), l), b.resize(v, rty, l), l),
                     l);
        } else if (minmax) {
            const ir::Index key    = key_of(k);
            const T         ord    = name == "min" ? (key_real ? T::FLt : T::Lt) : (key_real ? T::FGt : T::Gt);
            const ir::Index better = b.binary(ord, key, b.unary(T::Load, best.lv(b, l), l), l);
            const ir::Index first  = b.unary(T::Lnot, b.unary(T::Load, have.lv(b, l), l), l);
            // A tie keeps the earlier element: 7.12.1 returns just one of them, and
            // an x-bearing 4-state compare is not a definite 1, so it loses too.
            b.open_region();
            b.binary(T::Store, have.lv(b, l), one1, l);
            b.binary(T::Store, best.lv(b, l), key, l);
            b.queue_delete(res, res, /*has_idx=*/false, rty, l);
            b.queue_push(res, elem_at(k), /*front=*/false, rty, l);
            const ir::ExtraSlice take_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice skip_r = b.close_region();
            b.cond(b.binary(T::Lor, first, better, l), take_r, skip_r, l);
        } else if (uniq) {
            // An element is unique when no earlier element yields the same key, so
            // the first of each duplicate group survives (7.12.1 leaves the
            // returned order unrelated to the array's). The scan re-evaluates the
            // clause instead of caching keys in a second heap queue: 7.12 already
            // makes a clause with side effects unpredictable.
            b.binary(T::Store, key_cell.lv(b, l), key_of(k), l);
            b.binary(T::Store, dup.lv(b, l), zero1, l);
            b.binary(T::Store, scan.lv(b, l), b.constant(module_.pool.put_int(i32, 0), l), l);

            b.open_region();
            const ir::Index      at    = b.unary(T::Load, scan.lv(b, l), l);
            const ir::Index      spred = b.binary(T::Lt, at, b.unary(T::Load, idx.lv(b, l), l), l);
            const ir::ExtraSlice scond = b.close_region();

            b.open_region();
            const ir::Index j        = b.unary(T::Load, scan.lv(b, l), l);
            iter_stack_.back().index = scan;
            bind(j);
            const ir::Index other    = key_of(j);
            iter_stack_.back().index = idx;
            // Integral keys dedup bit-exactly (===), which is also how slang's own
            // constant evaluation of unique() dedups; a real or string key has no
            // x/z to distinguish.
            const T         eq   = key_real ? T::FEq : (key_str ? T::Eq : T::CaseEq);
            const ir::Index same = b.binary(eq, other, b.unary(T::Load, key_cell.lv(b, l), l), l);
            b.open_region();
            b.binary(T::Store, dup.lv(b, l), one1, l);
            const ir::ExtraSlice mark_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice nomark_r = b.close_region();
            b.cond(same, mark_r, nomark_r, l);
            const ir::ExtraSlice sbody = b.close_region();

            b.open_region();
            const ir::Index next_scan =
              b.binary(T::Add, b.unary(T::Load, scan.lv(b, l), l), b.constant(module_.pool.put_int(i32, 1), l), l);
            b.binary(T::Store, scan.lv(b, l), next_scan, l);
            const ir::ExtraSlice sstep = b.close_region();
            b.loop(scond, spred, sbody, sstep, /*bottom_test*/ false, l);

            b.open_region();
            b.queue_push(res, indexed ? k : elem_at(k), /*front=*/false, rty, l);
            const ir::ExtraSlice keep_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice drop_r = b.close_region();
            b.cond(b.unary(T::Lnot, b.unary(T::Load, dup.lv(b, l), l), l), keep_r, drop_r, l);
        } else {
            // find / find_index / find_first* / find_last*: the clause is a
            // predicate. find_last keeps only the newest match by clearing first;
            // find_first stops the walk.
            const ir::Index p = lower_predicate(*iter_expr, b);
            b.open_region();
            if (name.starts_with("find_last")) {
                b.queue_delete(res, res, /*has_idx=*/false, rty, l);
            }
            b.queue_push(res, indexed ? k : elem_at(k), /*front=*/false, rty, l);
            if (name.starts_with("find_first")) {
                b.break_(l);
            }
            const ir::ExtraSlice hit_r = b.close_region();
            b.open_region();
            const ir::ExtraSlice miss_r = b.close_region();
            b.cond(p, hit_r, miss_r, l);
        }
        const ir::ExtraSlice body = b.close_region();

        b.open_region();
        b.binary(T::Store,
                 idx.lv(b, l),
                 b.binary(T::Add, b.unary(T::Load, idx.lv(b, l), l), b.constant(module_.pool.put_int(i32, 1), l), l),
                 l);
        const ir::ExtraSlice step = b.close_region();

        b.loop(cond, lpred, body, step, /*bottom_test*/ false, l);
        iter_stack_.pop_back();

        if (!is_red) {
            return res;
        }
        const ir::Index n     = b.unary(T::Load, bound.lv(b, l), l);
        const ir::Index empty = b.binary(T::Eq, n, b.constant(module_.pool.put_int(i32, 0), l), l);
        return b.select(empty, b.constant(module_.pool.put_int(rty, 0), l), b.unary(T::Load, acc.lv(b, l), l), l);
    }

    // Element address for a variable-size array (dynamic array or queue) index
    // over the handle lvalue `base`. Handles the queue `$` selector (q[$] is the
    // last element, index size-1; size-1 == -1 selects the OOB default on an
    // empty queue).
    ir::Index var_elem_select(const ElementSelectExpression& es, ir::Index base, ir::Builder& b, ir::SourceLoc l) {
        const ir::Ref arr_ty = lower_type(*es.value().type);
        if (is_queue(es.value()) && es.selector().type->isUnbounded()) {
            const ir::Ref   i32  = make_int_type(32, false, true);
            const ir::Index size = b.queue_size(base, arr_ty, l);
            const ir::Index idx  = b.binary(ir::Inst::Tag::Sub, size, b.constant(module_.pool.put_int(i32, 1), l), l);
            return b.elem_select(base, idx, arr_ty, l);
        }
        const ir::Index sel = b.elem_select(base, lower_index(es.selector(), b), arr_ty, l);
        // The select carries the extent of what was indexed, so a bounds report
        // can underline `grid[a]` under the `[b]` of `grid[a][b]` rather than
        // guess the width from the array's name.
        b.set_end(sel, to_source_loc(es.value().sourceRange.end()));
        return sel;
    }

    // Element address for an associative array (LRM 7.8): `a[key]` over the
    // handle lvalue `base`. The key is lowered as an ordinary value expression;
    // the backend normalizes it and resolves get_ptr (read) / put_ptr (write).
    ir::Index var_assoc_select(const ElementSelectExpression& es, ir::Index base, ir::Builder& b, ir::SourceLoc l) {
        const ir::Ref aty = lower_type(*es.value().type);
        return b.assoc_select(base, lower_expr(es.selector(), b), aty, l);
    }

    // Materialize a queue-typed rvalue into a handle lvalue Index. A plain queue
    // variable / queue-returning call already has a handle lvalue and is returned
    // as-is (no copy). A non-lvalue queue value — an assignment pattern '{...}, a
    // concatenation {q, e}, or a slice q[a:b] (LRM 7.10.4) — is built element-wise
    // into a fresh temp queue handle (cleared first, so a re-triggered process
    // reuses the same slot) and that temp's lvalue is returned. The temp never
    // aliases a source, so a self-referential `q = {q, e}` is safe.
    ir::Index materialize_queue_rvalue(const Expression& expr, ir::Builder& b) {
        const Expression&   e = unwrap_conversion(expr);
        const ir::SourceLoc l = loc(e);
        if (e.kind == ExpressionKind::NamedValue || e.kind == ExpressionKind::HierarchicalValue ||
            e.kind == ExpressionKind::Call) {
            return lower_lvalue(e, b);
        }
        const ir::Ref   qty = lower_type(*expr.type);
        const ir::Index tmp = make_arg_temp(qty, b, l);
        b.queue_delete(tmp, tmp, /*has_idx=*/false, qty, l);
        append_queue_pieces(tmp, e, qty, b, l);
        return tmp;
    }

    // Append the element pieces of a queue-valued rvalue `e` onto the dst handle:
    // a slice (append the source's [a:b] range), or the operands of a
    // concatenation / elements of an assignment pattern — each either a whole
    // queue (spliced in via a full-range append) or a single element (pushed to
    // the back). A queue-typed piece is itself materialized first (nested slice /
    // concat).
    void append_queue_pieces(ir::Index dst, const Expression& e, ir::Ref qty, ir::Builder& b, ir::SourceLoc l) {
        if (e.kind == ExpressionKind::RangeSelect) {
            const auto& rs = e.as<RangeSelectExpression>();
            if (!is_queue(rs.value())) {
                // TODO: slice of a dynamic array yields a queue (LRM 7.10.4); its
                // source handle is an rt_dynarr, not the rt_queue that
                // rt_queue_append_range walks. Guarded here because the assignment
                // path reaches this before lower_range_select's own guard.
                fail("slice of a dynamic array is not supported");
            }
            if (rs.getSelectionKind() != RangeSelectionKind::Simple) {
                // TODO: indexed part-select slice q[i +: n] of a queue (runtime
                // base makes the first index non-constant, but the range op takes
                // runtime bounds already — only the width/direction plumbing is
                // missing).
                fail("indexed part-select slice of a queue is not supported");
            }
            const ir::Index src = materialize_queue_rvalue(rs.value(), b);
            b.queue_append_range(dst, src, lower_expr(rs.left(), b), lower_expr(rs.right(), b), qty, l);
            return;
        }
        const auto* pat = as_assignment_pattern(e);
        if (pat == nullptr && e.kind != ExpressionKind::Concatenation) {
            // TODO: other queue rvalue sources (an unpacked-array cast, a
            // replication concat, etc.).
            fail("queue assignment from this expression is not supported");
        }
        const std::span<const Expression* const> pieces =
          pat != nullptr ? pat->elements() : e.as<ConcatenationExpression>().operands();
        // A full-queue append: lo = 0, hi = INT64_MAX (runtime-clamped to len-1).
        const ir::Ref   i64   = make_int_type(64, false, true);
        const ir::Index lo0   = b.constant(module_.pool.put_int(i64, 0), l);
        const ir::Index hiEnd = b.constant(module_.pool.put_int(i64, static_cast<uint64_t>(INT64_MAX)), l);
        for (const Expression* op : pieces) {
            if (is_queue(*op)) {
                b.queue_append_range(dst, materialize_queue_rvalue(*op, b), lo0, hiEnd, qty, l);
                continue;
            }
            if (is_dyn_array(*op) || op->type->getCanonicalType().isUnpackedArray()) {
                // A dynamic-array / unpacked-array operand splices its elements
                // (LRM 11.4.12), but rt_queue_append_range only walks an rt_queue
                // source; the frontend would otherwise push the whole aggregate as
                // one (garbage) scalar element.
                fail("concatenation of a dynamic array / unpacked array into a queue "
                     "is not supported");
            }
            // A single element operand.
            b.queue_push(dst, lower_expr(*op, b), /*front=*/false, qty, l);
        }
    }

    // Whole-queue assignment (LRM 7.10): `q = other` deep-copies the source
    // handle; a concatenation ({q, e}), assignment pattern ('{...}), or slice
    // (q[a:b]) is materialized element-wise into a temp and then deep-copied in.
    // Element writes (`q[i] = x`) are ordinary Stores over an ElemSelect and do
    // not reach here.
    ir::Index lower_queue_assign(const AssignmentExpression& a, ir::Builder& b) {
        const ir::SourceLoc l   = loc(a);
        const ir::Index     dst = lower_lvalue(a.left(), b);
        const ir::Ref       qty = lower_type(*a.left().type);
        // q = d: whole dynamic-array-into-queue copy (LRM 7.10). The source is an
        // rt_dynarr handle, not an rt_queue, so it takes its own runtime path
        // (feeding a dynarr handle to rt_queue_assign reads past the struct and
        // runs away). An empty source clears the queue to size 0.
        const Expression& rhs = unwrap_conversion(a.right());
        if (is_dyn_array(rhs)) {
            if (rhs.kind != ExpressionKind::NamedValue && rhs.kind != ExpressionKind::HierarchicalValue) {
                // TODO: queue = <dynamic-array rvalue> where the source is not a
                // plain variable (a call result, slice, etc.) — needs the source
                // materialized into a temp dynarray handle first.
                fail("queue assignment from this dynamic-array expression is not supported");
            }
            if (a.isNonBlocking()) {
                // TODO: nonblocking q <= d whole copy from a dynamic array (needs
                // a dynarr-source staging path in the NBA region).
                fail("nonblocking queue assignment from a dynamic array is not supported");
            }
            b.queue_copy_dynarr(dst, lower_lvalue(rhs, b), qty, l);
            return dst;
        }
        const ir::Index src = materialize_queue_rvalue(a.right(), b);
        if (a.isNonBlocking()) {
            // Whole-queue NBA: stage a deep copy now, move it into dst in the NBA
            // region (LRM 10.4.2). The target is a module signal (task/process
            // NBA is module-signal-only; function NBA is rejected above).
            b.queue_copy_nb(dst, src, qty, l);
            return dst;
        }
        b.queue_copy(dst, src, qty, l);
        return dst;
    }

    // Whole-associative-array assignment (LRM 7.9): `a = other` deep-copies the
    // source map (the pattern default included — it is part of the value), and
    // `a = '{...}` rebuilds it from a literal (7.9.11). Element writes (`a[k] = x`)
    // are ordinary Stores over an AssocSelect and do not reach here.
    ir::Index lower_assoc_assign(const AssignmentExpression& a, ir::Builder& b) {
        const ir::SourceLoc l   = loc(a);
        const ir::Index     dst = lower_lvalue(a.left(), b);
        const ir::Ref       aty = lower_type(*a.left().type);
        if (as_assignment_pattern(a.right()) != nullptr) {
            emit_assoc_literal_init(dst, aty, unwrap_conversion(a.right()), ir::Inst::Tag::Store, b, l);
            return dst;
        }
        const bool src_is_var = is_assoc(a.right()) && (a.right().kind == ExpressionKind::NamedValue ||
                                                        a.right().kind == ExpressionKind::HierarchicalValue ||
                                                        a.right().kind == ExpressionKind::Call);
        if (!src_is_var) {
            // TODO: associative-array assignment from any other rvalue shape (there
            // is none in LRM 7.9 beyond a variable, a call result and a literal).
            fail("associative array assignment from a non-variable value is not supported");
        }
        b.assoc_copy(dst, lower_lvalue(a.right(), b), aty, l);
        return dst;
    }

    // A queue built-in method used as an rvalue or statement (LRM 7.10.2). The
    // receiver arrives as arguments()[0], like a string / dynamic-array method.
    ir::Index lower_queue_method(std::string_view name, const CallExpression& call, ir::Builder& b, ir::SourceLoc l) {
        const auto&     args = call.arguments();
        const ir::Index q    = lower_lvalue(*args[0], b);
        const ir::Ref   qty  = lower_type(*args[0]->type);
        if (name == "size") {
            return b.resize(b.queue_size(q, qty, l), lower_type(*call.type), l);
        }
        if (name == "push_back" || name == "push_front") {
            return b.queue_push(q, lower_expr(*args[1], b), name == "push_front", qty, l);
        }
        if (name == "pop_back" || name == "pop_front") {
            return b.queue_pop(q, name == "pop_front", qty, l);
        }
        if (name == "insert") {
            return b.queue_insert(q, lower_index(*args[1], b), lower_expr(*args[2], b), qty, l);
        }
        if (name == "delete") {
            // q.delete() clears all; q.delete(i) removes one element.
            if (args.size() > 1) {
                return b.queue_delete(q, lower_index(*args[1], b), /*has_idx*/ true, qty, l);
            }
            return b.queue_delete(q, q, /*has_idx*/ false, qty, l);
        }
        if (name == "reverse") {
            return b.queue_reverse(q, qty, l);
        }
        if (name == "sort" || name == "rsort") {
            guard_ordering_sort(name, call);
            return b.queue_sort(q, name == "rsort", qty, l);
        }
        if (name == "shuffle") {
            guard_shuffle();
            return b.queue_shuffle(q, qty, l);
        }
        if (is_locator_method(name) || is_reduction_method(name)) {
            return lower_array_iter_method(name, call, q, b, l);
        }
        // TODO: sort/rsort `with` clause (LRM 7.12.2), and 4-state / wide sort.
        fail("queue method '" + std::string(name) + "' is not supported");
    }

    // An associative-array built-in method used as an rvalue or statement (LRM
    // 7.9). The receiver arrives as arguments()[0]. Keys are lowered as ordinary
    // value expressions (normalized in the backend); first/last/next/prev take
    // their key argument by ref (an lvalue output), which slang may wrap in an
    // AssignmentExpression.
    ir::Index lower_assoc_method(std::string_view name, const CallExpression& call, ir::Builder& b, ir::SourceLoc l) {
        const auto&     args = call.arguments();
        const ir::Index a    = lower_lvalue(*args[0], b);
        const ir::Ref   aty  = lower_type(*args[0]->type);
        if (name == "num" || name == "size") {
            return b.resize(b.assoc_num(a, aty, l), lower_type(*call.type), l);
        }
        if (name == "exists") {
            return b.resize(b.assoc_exists(a, lower_expr(*args[1], b), aty, l), lower_type(*call.type), l);
        }
        if (name == "delete") {
            // a.delete() clears all; a.delete(k) removes one entry.
            if (args.size() > 1) {
                return b.assoc_delete(a, lower_expr(*args[1], b), /*has_key*/ true, aty, l);
            }
            return b.assoc_delete(a, a, /*has_key*/ false, aty, l);
        }
        if (name == "first" || name == "last" || name == "next" || name == "prev") {
            const slang::ast::Expression* karg = args[1];
            if (karg->kind == slang::ast::ExpressionKind::Assignment) {
                karg = &karg->as<AssignmentExpression>().left();
            }
            const ir::Index key_lv = lower_lvalue(*karg, b);
            using Step             = ir::Builder::AssocStep;
            const Step step        = name == "first"  ? Step::First
                                     : name == "last" ? Step::Last
                                     : name == "next" ? Step::Next
                                                      : Step::Prev;
            return b.resize(b.assoc_traverse(a, key_lv, step, aty, l), lower_type(*call.type), l);
        }
        // TODO: find/find_index/min/max/unique/sum reduction & locator methods
        // (need iterator-clause lowering, shared with the queue/dynarr gap above).
        fail("associative array method '" + std::string(name) + "' is not supported");
    }

    // Compound assignment `lhs op= rhs` (LRM 11.4.1, always blocking). slang has
    // rewritten a.right() into `BinaryExpression(LValueReference, rhs, op)` with
    // width/sign/conversion already resolved, so lowering it after binding the
    // LHS lvalue yields `op(load(lhs), rhs)`. The LHS lvalue is evaluated exactly
    // once and reused for the embedded LValueReference (single-evaluation, so
    // `mem[i++] += 1` bumps i once).
    ir::Index lower_compound_assign(const AssignmentExpression& a, ir::Builder& b) {
        const ir::SourceLoc l = loc(a);
        if (a.left().kind == ExpressionKind::Concatenation) {
            // TODO: compound assignment to a concatenation lvalue ({a,b} += x).
            // Needs the LValueReference to read the concat and store_concat to
            // scatter the result.
            fail("compound assignment to a concatenation is not supported");
        }
        if (is_string_expr(a.left()) || (a.left().kind == ExpressionKind::ElementSelect &&
                                         is_string_expr(a.left().as<ElementSelectExpression>().value()))) {
            // TODO: compound assignment to a string / string element (the lvalue
            // path below is packed-only; a string char write uses str_putc).
            fail("compound assignment to a string is not supported");
        }
        // A compound assignment reads then writes the same member, so one guard
        // covers both; the write wording is the more specific of the two.
        const ir::Index                lv    = lower_lvalue(a.left(), b, /*is_write=*/true);
        const std::optional<ir::Index> saved = compound_lv_;
        compound_lv_                         = lv;
        const ir::Index rhs                  = lower_expr(a.right(), b);
        compound_lv_                         = saved;
        b.binary(ir::Inst::Tag::Store, lv, rhs, l);
        return rhs;
    }

    // Distribute a value across a concatenation lvalue, `{a, b, c} = rhs` (LRM
    // §11.4.12). The leftmost operand takes the most-significant slice; operand
    // widths partition the RHS bits. Lowered to one store per operand: the slice
    // is `rhs >> offset` truncated to the operand width via resize (the upper bits
    // are discarded by the narrowing store). The RHS is sampled once by the caller,
    // so a nonblocking concat assignment keeps single-evaluation semantics.
    void store_concat(const ConcatenationExpression& cc,
                      ir::Index                      rhs,
                      ir::Inst::Tag                  tag,
                      ir::Builder&                   b,
                      ir::SourceLoc                  l) {
        store_concat_ops(cc.operands(), rhs, tag, b, l);
    }

    // Shared slice-and-scatter loop for a packed concatenation lvalue (LRM
    // §11.4.12) and a positional assignment-pattern lvalue over a packed
    // right-hand side (LRM 10.9, see store_pattern below): the RHS's bits
    // divide MSB-first by each operand's own width — for a packed struct or
    // vector, field/element declaration order already equals concatenation
    // order, so a pattern lvalue over one needs no separate structural walk.
    // A nested concat or (positional-only) pattern operand recurses.
    void store_concat_ops(std::span<const Expression* const> ops,
                          ir::Index                          rhs,
                          ir::Inst::Tag                      tag,
                          ir::Builder&                       b,
                          ir::SourceLoc                      l) {
        uint32_t offset = 0;
        for (size_t k = ops.size(); k-- > 0;) {
            const Expression& op = unwrap_lvalue_elem(*ops[k]);
            if (is_string_expr(op)) {
                fail("string operand in an lvalue concatenation is not supported");
            }
            ir::Index chunk = rhs;
            if (offset != 0) {
                const ir::Index sh = b.constant(module_.pool.put_int(make_int_type(32, false, false), offset), l);
                chunk              = b.binary(ir::Inst::Tag::Srl, rhs, sh, l);
            }
            const ir::Index val = b.resize(chunk, lower_type(*op.type), l);
            if (op.kind == ExpressionKind::Concatenation) {
                store_concat(op.as<ConcatenationExpression>(), val, tag, b, l);
            } else if (const auto* nested = as_assignment_pattern(op)) {
                if (op.kind != ExpressionKind::SimpleAssignmentPattern) {
                    fail("keyed or replicated assignment pattern is not supported as an "
                         "lvalue");
                }
                store_concat_ops(nested->elements(), val, tag, b, l);
            } else {
                b.binary(tag, lower_lvalue(op, b, /*is_write=*/true), val, l);
            }
            offset += op.type->getBitWidth();
        }
    }

    ir::Index lower_pattern_assign(const slang::ast::AssignmentPatternExpressionBase& pat,
                                   const Expression&                                  rhs_expr,
                                   ir::Inst::Tag                                      tag,
                                   ir::Builder&                                       b,
                                   ir::SourceLoc                                      l) {
        if (is_queue(rhs_expr) || is_dyn_array(rhs_expr) || is_assoc(rhs_expr)) {
            fail("assignment-pattern lvalue from a queue, dynamic array, or "
                 "associative array right-hand value is not supported");
        }
        const ir::Ref rty = lower_type(*rhs_expr.type);
        if (!is_agg_abi_ref(rty)) {
            // Packed struct or plain bit vector: field/element order already
            // equals concatenation order (see store_concat_ops above).
            store_concat_ops(pat.elements(), lower_expr(rhs_expr, b), tag, b, l);
            return true_const(b, l);
        }
        const Expression& src = unwrap_conversion(rhs_expr);
        if (!is_struct_lvalue_shape(src)) {
            // TODO: an aggregate-returning call / rvalue concatenation as the
            // pattern-lvalue source — needs a caller temp the way the by-value
            // call ABI already provides for other whole-aggregate consumers.
            fail("assignment-pattern lvalue from a non-variable right-hand value is "
                 "not supported");
        }
        store_pattern(pat, lower_lvalue(src, b), rty, tag, b, l);
        return true_const(b, l);
    }

    // Distribute the elements of an unpacked aggregate rvalue (addressed by
    // `rhs_addr`) across a positional assignment-pattern lvalue, one struct
    // member / array element per pattern member (LRM 10.9). The right-hand
    // element is addressed once per member (elem_select/member_select), not
    // re-evaluated, so a nonblocking pattern assignment samples once.
    void store_pattern(const slang::ast::AssignmentPatternExpressionBase& pat,
                       ir::Index                                          rhs_addr,
                       ir::Ref                                            rhs_ty,
                       ir::Inst::Tag                                      tag,
                       ir::Builder&                                       b,
                       ir::SourceLoc                                      l) {
        const ir::Type rt    = std::get<ir::Type>(module_.pool.get(rhs_ty));
        const auto     elems = pat.elements();
        if (rt.kind == ir::Type::Kind::Struct) {
            const auto fields = module_.pool.struct_fields(rt.fields_id);
            if (elems.size() != fields.size()) {
                fail("assignment-pattern lvalue element count does not match the "
                     "right-hand struct's member count");
            }
            for (uint32_t i = 0; i < fields.size(); ++i) {
                store_pattern_elem(
                  unwrap_lvalue_elem(*elems[i]), b.member_select(rhs_addr, i, rhs_ty, l), fields[i].type, tag, b, l);
            }
            return;
        }
        // UnpackedArray — the only other is_agg_abi_ref shape.
        const uint32_t n = (rt.left >= rt.right ? rt.left - rt.right : rt.right - rt.left) + 1;
        if (elems.size() != n) {
            fail("assignment-pattern lvalue element count does not match the "
                 "right-hand array's size");
        }
        for (uint32_t k = 0; k < n; ++k) {
            const int32_t coord =
              rt.left <= rt.right ? static_cast<int32_t>(rt.left + k) : static_cast<int32_t>(rt.left - k);
            const ir::Index idx = b.constant(
              module_.pool.put_int(make_int_type(32, false, true), static_cast<uint64_t>(static_cast<int64_t>(coord))),
              l);
            store_pattern_elem(
              unwrap_lvalue_elem(*elems[k]), b.elem_select(rhs_addr, idx, rhs_ty, l), rt.element, tag, b, l);
        }
    }

    void store_pattern_elem(const Expression& member,
                            ir::Index         rhs_elem_addr,
                            ir::Ref           elem_ty,
                            ir::Inst::Tag     tag,
                            ir::Builder&      b,
                            ir::SourceLoc     l) {
        if (const auto* nested = as_assignment_pattern(member)) {
            if (member.kind != ExpressionKind::SimpleAssignmentPattern) {
                fail("keyed or replicated assignment pattern is not supported as an "
                     "lvalue");
            }
            store_pattern(*nested, rhs_elem_addr, elem_ty, tag, b, l);
            return;
        }
        if (member.kind == ExpressionKind::Concatenation) {
            store_concat(
              member.as<ConcatenationExpression>(), b.unary(ir::Inst::Tag::Load, rhs_elem_addr, l), tag, b, l);
            return;
        }
        if (is_string_expr(member) || value_cat(elem_ty) == ValueCat::string ||
            value_cat(elem_ty) == ValueCat::handle) {
            // TODO: string / queue / dynamic-array / associative-array element in
            // an assignment-pattern lvalue.
            fail("string or queue/dynamic-array/associative-array element in an "
                 "assignment-pattern lvalue is not supported");
        }
        if (is_agg_abi_ref(elem_ty)) {
            const ir::Index dst = lower_lvalue(member, b);
            if (tag == ir::Inst::Tag::Store && is_trivially_copyable(elem_ty)) {
                b.agg_copy(dst, rhs_elem_addr, elem_ty, l);
            } else {
                emit_agg_copy(dst, rhs_elem_addr, elem_ty, tag, b, l);
            }
            return;
        }
        const ir::Index val = b.resize(b.unary(ir::Inst::Tag::Load, rhs_elem_addr, l), lower_type(*member.type), l);
        b.binary(tag, lower_lvalue(member, b), val, l);
    }

    // -- Expressions --

    // Lower a fixed-width RHS streaming concatenation (LRM §11.4.14).
    // `>>` (sliceSize==0): plain left-to-right concat, no reorder.
    // `<<` (sliceSize>0): concatenate, then reverse the order of sliceSize-bit
    // blocks (rightmost block becomes the MSB of the result).
    // Whether an expression is a whole unpacked aggregate (fixed array / unpacked
    // struct) used as a bitstream operand — it has no flat load, so it serializes
    // to a concatenation of its leaf bits (LRM 11.4.14 / §11.2.2).
    bool is_agg_bitstream_operand(const Expression& e) const {
        return is_agg_abi_type(*e.type);
    }

    // Serialize a whole unpacked aggregate lvalue to a packed bit-value: a
    // left-to-right concatenation of its leaf values (declaration / declared-range
    // order, first element/field at the MSB, per LRM 11.4.14.2 / 7.2.1). The
    // element / field bit widths sum to $bits of the aggregate.
    ir::Index serialize_agg_lvalue(ir::Index lv, ir::Ref ty, ir::Builder& b, ir::SourceLoc l) {
        const ir::Type         t = std::get<ir::Type>(module_.pool.get(ty));
        std::vector<ir::Index> parts;
        if (t.kind == ir::Type::Kind::UnpackedArray) {
            const uint32_t n = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
            for (uint32_t k = 0; k < n; ++k) {
                const int32_t coord =
                  t.left <= t.right ? static_cast<int32_t>(t.left + k) : static_cast<int32_t>(t.left - k);
                const ir::Index idx =
                  b.constant(module_.pool.put_int(make_int_type(32, false, true),
                                                  static_cast<uint64_t>(static_cast<int64_t>(coord))),
                             l);
                parts.push_back(serialize_agg_lvalue(b.elem_select(lv, idx, ty, l), t.element, b, l));
            }
        } else if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
            const auto fields = module_.pool.struct_fields(t.fields_id);
            for (uint32_t i = 0; i < fields.size(); ++i) {
                parts.push_back(serialize_agg_lvalue(b.member_select(lv, i, ty, l), fields[i].type, b, l));
            }
        } else {
            if (value_cat(ty) != ValueCat::scalar || module_.pool.is_float(ty)) {
                // TODO: a string / real / heap-handle leaf in a bitstream (LRM
                // 11.4.14 restricts streams to bit-stream types anyway).
                fail("streaming a non-integral aggregate leaf is not supported");
            }
            return b.unary(ir::Inst::Tag::Load, lv, l);
        }
        return parts.size() == 1 ? parts[0] : b.concat(parts, l);
    }

    ir::Index lower_streaming_concat(const StreamingConcatenationExpression& sc,
                                     ir::Ref                                 target_ty,
                                     ir::Builder&                            b,
                                     ir::SourceLoc                           l) {
        if (!sc.isFixedSize()) {
            fail("streaming concatenation with dynamically-sized operands is not supported");
        }
        for (const auto& stream : sc.streams()) {
            if (stream.withExpr) {
                fail("streaming concatenation `with` clause is not supported");
            }
        }

        // Build the generic stream: concatenate operands left-to-right.
        // A nested streaming concat has void type (slang creates it with getVoidType()),
        // so detect it and supply the concrete target type derived from bitstream width.
        const bool             is_four_outer = module_.pool.layout(target_ty).domain == ir::Domain::Four;
        std::vector<ir::Index> parts;
        for (const auto& stream : sc.streams()) {
            const Expression& operand = *stream.operand;
            if (operand.kind == ExpressionKind::Streaming) {
                const auto&   inner = operand.as<StreamingConcatenationExpression>();
                const ir::Ref inner_ty =
                  make_int_type(static_cast<uint32_t>(inner.getBitstreamWidth()), is_four_outer, false);
                parts.push_back(lower_streaming_concat(inner, inner_ty, b, l));
            } else if (is_agg_bitstream_operand(operand)) {
                // A whole unpacked array / struct operand serializes to its leaf
                // bit-concatenation (LRM 11.4.14); it has no flat load.
                parts.push_back(
                  serialize_agg_lvalue(lower_lvalue(unwrap_conversion(operand), b), lower_type(*operand.type), b, l));
            } else {
                parts.push_back(lower_expr(operand, b));
            }
        }
        ir::Index raw = parts.size() == 1 ? parts[0] : b.concat(parts, l);

        const uint64_t W = sc.getBitstreamWidth();
        const uint64_t S = sc.getSliceSize();

        // sliceSize > 0: '<<' — reverse the order of the stream's S-bit blocks
        // (block i covers bits [min((i+1)*S,W)-1 : i*S]; block 0, the
        // rightmost, lands at the MSB). One StreamReverse node; the backend
        // owns the per-plane block permutation.
        if (S > 0) {
            raw = b.stream_reverse(raw, static_cast<uint32_t>(S), l);
        }

        // Widen if the target is wider than the stream (LRM §11.4.14: zero-fill
        // on the right, i.e. stream occupies the MSBs of the result).
        const uint32_t target_w = module_.pool.layout(target_ty).width;
        if (target_w > static_cast<uint32_t>(W)) {
            const uint32_t         pad      = target_w - static_cast<uint32_t>(W);
            const bool             is_four  = module_.pool.layout(target_ty).domain == ir::Domain::Four;
            const ir::Ref          pad_ty   = make_int_type(pad, is_four, false);
            const ir::Index        zero_pad = b.constant(module_.pool.put_int(pad_ty, 0), l);
            std::vector<ir::Index> widened  = { raw, zero_pad };
            raw                             = b.concat(widened, l);
        }

        return b.resize(raw, target_ty, l);
    }

    // Lower an expression as an rvalue, returning the SSA value index.
    ir::Index lower_expr(const Expression& expr, ir::Builder& b) {
        cur_range_            = expr.sourceRange;
        const ir::SourceLoc l = loc(expr);
        switch (expr.kind) {
            case ExpressionKind::IntegerLiteral:
                return b.constant(lower_int_literal(expr.as<IntegerLiteral>()), l);
            case ExpressionKind::NullLiteral:
                // `null` for a chandle (LRM 6.14) is the empty handle, value 0.
                // slang types the literal as NullType (not chandle), so lower a
                // 64-bit 0 in the chandle representation directly; a surrounding
                // conversion to chandle (also i64) is a width-preserving no-op.
                // (Class / event null handles are separate and not lowered here.)
                return b.constant(module_.pool.put_int(make_int_type(64, false, false), 0), l);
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
                slang::ast::ASTContext     actx(*scope_, slang::ast::LookupLocation::max);
                slang::ast::EvalContext    ectx(actx);
                const slang::ConstantValue cv = expr.eval(ectx);
                if (!cv.isInteger()) {
                    fail("non-integral string literal");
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
                if (expr.type->isEvent()) {
                    // A named event has no data value; the legal forms (`@(e)`,
                    // `-> e`, `e.triggered`) resolve the event symbol directly and
                    // never reach this value path. This catches the Tier-2 handle
                    // forms — `e2 = e1` merge, `e == null` — which need event
                    // reference semantics (docs/design/named-events.md).
                    fail("event used as a value is not supported (event assignment / "
                         "comparison / null)");
                }
                if (sym.kind == SymbolKind::Parameter) {
                    const ParameterSymbol& p = sym.as<ParameterSymbol>();
                    return b.constant(lower_constant(p.getValue(), p.getType()), l);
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
                    fail("whole unpacked array read is not supported");
                }
                if (is_aggregate(*expr.type)) {
                    // A whole unpacked struct has no flat value: reads are only
                    // supported where they decompose field-wise (assignment,
                    // equality). A general rvalue context ($display, a by-value
                    // argument, a concat operand) would need a by-value struct ABI.
                    fail("unpacked struct as a whole-value rvalue is not supported here");
                }
                return b.unary(ir::Inst::Tag::Load, value_lvalue(sym, b, l), l);
            }
            case ExpressionKind::LValueReference: {
                // slang rewrites a compound assignment's RHS into
                // `BinaryExpression(LValueReference, rhs, op)`; the reference
                // stands for the LHS already lowered once by lower_compound_assign
                // (LRM 11.4.1 single-evaluation).
                if (!compound_lv_.has_value()) {
                    fail("LValueReference outside a compound assignment");
                }
                const ir::Index v = b.unary(ir::Inst::Tag::Load, *compound_lv_, l);
                // A no-op for every lvalue shape except a struct member
                // narrower than its struct's own physical domain (see the
                // MemberAccess case above) — cheap enough to apply generically
                // rather than special-case the one shape that needs it.
                return narrow_to_declared(v, *expr.type, b, l);
            }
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
                if (is_string_expr(expr)) {
                    // TODO: ?: over strings (needs a string-aware select; lower to a
                    // Cond with a string temp).
                    fail("conditional operator (?:) over strings is not supported");
                }
                // Condition (pattern-aware, incl. `&&&` filters) lowered once up
                // front — LRM 11.4.11 single-evaluation — and shared by both
                // dispatch paths. `x matches pat ? a : b` binds the pattern's
                // variables here, so the arms below see them.
                const ir::Index pred = lower_conditions(c.conditions, b, l);
                // An arm whose evaluation is observable must not run unless
                // chosen (LRM 11.4.11: a definite condition evaluates only its
                // arm; an ambiguous one evaluates both and blends). Pure arms
                // keep the branchless packed select — evaluating the unchosen
                // arm is then unobservable.
                if (has_observable_effect(c.left()) || has_observable_effect(c.right())) {
                    return lower_lazy_conditional(c, pred, b);
                }
                const ir::Index a  = lower_expr(c.left(), b);
                const ir::Index bb = lower_expr(c.right(), b);
                return b.select(pred, a, bb, l);
            }
            case ExpressionKind::Concatenation: {
                std::vector<ir::Index> parts;
                for (const Expression* op : expr.as<ConcatenationExpression>().operands()) {
                    parts.push_back(lower_expr(*op, b));
                }
                return b.concat(parts, l);
            }
            case ExpressionKind::Replication: {
                const ReplicationExpression& r     = expr.as<ReplicationExpression>();
                const uint64_t               count = const_uint(r.count());
                return b.repl(lower_expr(r.concat(), b), static_cast<uint32_t>(count), l);
            }
            case ExpressionKind::ElementSelect: {
                const ElementSelectExpression& es = expr.as<ElementSelectExpression>();
                if (is_string_expr(es.value())) {
                    // s[i] reads the byte at i, 0 when out of range — identical to
                    // getc (LRM 6.16.3).
                    const ir::Index str = b.unary(ir::Inst::Tag::Load, lower_lvalue(es.value(), b), l);
                    return b.binary(ir::Inst::Tag::StrGetc, str, lower_index(es.selector(), b), l);
                }
                if (auto c = try_lower_constant_select(expr, b, l)) {
                    return *c;
                }
                const ir::Index base = select_base_lvalue(es.value(), b, l);
                const ir::Index sel =
                  is_assoc(es.value()) ? var_assoc_select(es, base, b, l)
                  : is_unpacked_array(es.value()) || is_dyn_array(es.value()) || is_queue(es.value())
                    ? var_elem_select(es, base, b, l)
                    : lower_packed_element_lvalue(es, base, b, l);
                const ir::Index v = b.unary(ir::Inst::Tag::Load, sel, l);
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
                    fail("whole unpacked array read is not supported");
                }
                const ir::Index base = select_base_lvalue(rs.value(), b, l);
                const ir::Index v    = b.unary(ir::Inst::Tag::Load, lower_range_select(rs, base, b, l), l);
                // See narrow_to_declared (e.g. `x.b[7:4]`).
                return narrow_to_declared(v, *expr.type, b, l);
            }
            case ExpressionKind::MemberAccess: {
                // The backend's PartSelect/BitSelect type inference
                // (LlvmBackend.cpp compute_type) inherits the BASE signal's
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
                if (auto c = try_lower_constant_select(expr, b, l)) {
                    return *c;
                }
                const MemberAccessExpression& ma = expr.as<MemberAccessExpression>();
                if (const auto* param = ma.member.as_if<slang::ast::ParameterSymbol>()) {
                    // A parameterized class's value parameter accessed via an instance
                    // (`obj.param`, LRM 8.5): a compile-time constant of the
                    // specialization, independent of the object. slang cannot fold
                    // `obj.param` (obj is a runtime handle), so fold it here.
                    return b.constant(lower_constant(param->getValue(), *ma.type), l);
                }
                const ir::Index v = b.unary(ir::Inst::Tag::Load, lower_member_lvalue(ma, b, l), l);
                return narrow_to_declared(v, *ma.type, b, l);
            }
            case ExpressionKind::Conversion: {
                const ConversionExpression& cv       = expr.as<ConversionExpression>();
                const bool                  to_str   = is_string_expr(expr);
                const bool                  from_str = is_string_expr(cv.operand());
                if (to_str && from_str) {
                    return lower_expr(cv.operand(), b); // identity
                }
                if (to_str) {
                    // A literal folds at compile time (its \0 bytes dropped);
                    // anything else is the runtime integral -> string cast
                    // (bytes MSB-first, zero bytes removed, LRM 6.16).
                    if (cv.operand().kind == ExpressionKind::StringLiteral) {
                        return b.constant(string_value_ref(cv.operand().as<StringLiteral>().getValue()), l);
                    }
                    if (!cv.operand().type->isIntegral()) {
                        fail("unsupported conversion to string");
                    }
                    return b.unary(ir::Inst::Tag::StrFromPacked, lower_expr(cv.operand(), b), l);
                }
                if (from_str) {
                    // string -> packed integral: characters pack MSB-first,
                    // right-justified to the target width (LRM 6.16).
                    if (!expr.type->isIntegral()) {
                        fail("unsupported conversion from string");
                    }
                    return b.str_to_packed(lower_expr(cv.operand(), b), lower_type(*expr.type), l);
                }
                if (cv.conversionKind == ConversionKind::StreamingConcat) {
                    return lower_streaming_concat(
                      cv.operand().as<StreamingConcatenationExpression>(), lower_type(*expr.type), b, l);
                }
                if (is_handle_expr(cv.operand()) && !expr.type->getCanonicalType().isUnpackedArray()) {
                    // TODO: bit-stream cast from a dynamic array / queue to a
                    // packed type (LRM 6.24.2) -- needs an element-wise pack of
                    // the runtime handle's heap contents, not a plain integer
                    // coerce/resize (which silently produced the wrong value
                    // for a variable operand, and crashed for a call operand's
                    // temporary return handle).
                    fail("bit-stream cast from a dynamic array or queue to a packed type is not supported");
                }
                return coerce(lower_expr(cv.operand(), b), *cv.operand().type, lower_type(*expr.type), b, l);
            }
            case ExpressionKind::Call: {
                const CallExpression& call = expr.as<CallExpression>();
                if (call.isSystemCall()) {
                    return lower_sysfunc(call, b);
                }
                const std::optional<ir::Index> v = lower_user_call(call, b);
                if (!v) {
                    fail("void function call used as an expression");
                }
                return *v;
            }
            case ExpressionKind::NewClass:
                return lower_new_class(expr.as<slang::ast::NewClassExpression>(), b);
            case ExpressionKind::Assignment: {
                // Assignment used as an rvalue (`y = (x += 1)`, `y = (x = 5)`). Its
                // value is the LHS after the store, truncated to the LHS type (LRM
                // 11.3.1) — not the raw RHS. A string target yields the assigned
                // handle unchanged.
                const AssignmentExpression& a = expr.as<AssignmentExpression>();
                const ir::Index             v = lower_assign(a, b);
                return is_string_expr(a.left()) ? v : b.resize(v, lower_type(*a.left().type), l);
            }
            case ExpressionKind::SimpleAssignmentPattern:
            case ExpressionKind::StructuredAssignmentPattern:
            case ExpressionKind::ReplicatedAssignmentPattern:
                return lower_packed_pattern(expr, b);
            default:
                fail("unsupported expression kind=" + std::string(slang::ast::toString(expr.kind)));
        }
    }

    ir::Index lower_unary(const UnaryExpression& u, ir::Builder& b) {
        const ir::SourceLoc l = loc(u);
        using U               = slang::ast::UnaryOperator;
        using T               = ir::Inst::Tag;
        // Increment/decrement (LRM 11.4.2): `i = i +/- 1`, LHS evaluated once.
        // Handled before lowering the operand as an rvalue so the lvalue's
        // selectors are not evaluated twice. Pre returns the new value, post the
        // old; slang has already resolved the operand's width/type.
        if (u.op == U::Preincrement || u.op == U::Postincrement || u.op == U::Predecrement ||
            u.op == U::Postdecrement) {
            const bool      inc = u.op == U::Preincrement || u.op == U::Postincrement;
            const bool      pre = u.op == U::Preincrement || u.op == U::Predecrement;
            const ir::Index lv  = lower_lvalue(u.operand(), b);
            const ir::Index cur = b.unary(T::Load, lv, l);
            if (u.operand().type->isFloating()) {
                // ++ / -- on a real add / subtract 1.0 (LRM 11.4.2).
                const ir::Index one = b.constant(module_.pool.put_real(lower_type(*u.operand().type), 1.0), l);
                const ir::Index nv  = b.binary(inc ? T::FAdd : T::FSub, cur, one, l);
                b.binary(T::Store, lv, nv, l);
                return pre ? nv : cur;
            }
            const ir::Index one = b.constant(module_.pool.put_int(lower_type(*u.operand().type), 1), l);
            const ir::Index nv  = b.binary(inc ? T::Add : T::Sub, cur, one, l);
            b.binary(T::Store, lv, nv, l);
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
                    // Table 11-1); slang rejects them upstream.
                    fail("unsupported unary operator on a real operand");
            }
        }
        switch (u.op) {
            case U::BitwiseNot:
                return b.unary(T::Bnot, op, l);
            case U::LogicalNot:
                if (is_string_expr(u.operand())) {
                    fail("logical negation of a string is not legal (LRM Table 11-1)");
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
                return op;
            case U::Minus: {
                const ir::Index zero = b.constant(module_.pool.put_int(lower_type(*u.type), 0), l);
                return b.binary(T::Sub, zero, op, l);
            }
            default:
                fail("unsupported unary operator");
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
    ir::Index lower_short_circuit(const BinaryExpression& bin, ir::Builder& b) {
        using T                 = ir::Inst::Tag;
        using B                 = slang::ast::BinaryOperator;
        const ir::SourceLoc l   = loc(bin);
        const ir::Ref       bit = make_int_type(1, true, false);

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
            const ir::Index one = b.constant(module_.pool.put_int(bit, 1), l);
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
                fail("unsupported short-circuit operator"); // unreachable: see call site.
        }

        b.open_region();
        ir::Index rhs = lower_expr(bin.right(), b);
        if (bin.right().type->isFloating()) {
            rhs = b.binary(T::FNe, rhs, real_zero(bin.right(), b, l), l);
        }
        const ir::Index      combined    = b.binary(combine_tag, lhs, rhs, l);
        const ir::ExtraSlice then_region = b.close_region();

        b.open_region();
        const ir::Index      dom         = b.constant(module_.pool.put_int(bit, dom_val), l);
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
    ir::Index lower_lazy_conditional(const ConditionalExpression& c, ir::Index pred, ir::Builder& b) {
        using T                 = ir::Inst::Tag;
        const ir::SourceLoc l   = loc(c);
        const ir::Ref       bit = make_int_type(1, true, false);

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
        const ir::Index      blend    = b.select(pred, xa, xb, l);
        const ir::ExtraSlice x_region = b.close_region();

        const ir::Index      inner       = b.select_lazy(is_false, f_region, fv, x_region, blend, l);
        const ir::ExtraSlice else_region = b.close_region();

        return b.select_lazy(is_true, t_region, tv, else_region, inner, l);
    }

    // A 0.0 constant of the operand's float type, for predicates.
    ir::Index real_zero(const Expression& operand, ir::Builder& b, ir::SourceLoc l) {
        return b.constant(module_.pool.put_real(lower_type(*operand.type), 0.0), l);
    }

    // Binary operator with real operands. slang has inserted all LRM 11.3.1 /
    // 11.8.2 conversions, so both operands share one float type here (except a
    // logical operand, which converts to its own truth value first).
    ir::Index lower_real_binary(const BinaryExpression& bin, ir::Index lhs, ir::Index rhs, ir::Builder& b) {
        const ir::SourceLoc l = loc(bin);
        using B               = slang::ast::BinaryOperator;
        using T               = ir::Inst::Tag;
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
            default:
                // %, bitwise, shifts, ===, ==? are illegal on reals (LRM Table
                // 11-1); slang rejects them upstream.
                fail("unsupported binary operator on real operands");
        }
    }

    ir::Index lower_binary(const BinaryExpression& bin, ir::Builder& b) {
        using B = slang::ast::BinaryOperator;
        using T = ir::Inst::Tag;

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

        // Unpacked aggregate equality (LRM 7.2, 11.2.2, 11.4.5): a whole struct /
        // fixed unpacked array value cannot be loaded, so `==` / `!=` reduce to a
        // per-leaf comparison. The leaf Eq results fold with Land (X propagates:
        // any definite mismatch is 0, else X if any leaf is X, else 1); `!=`
        // negates that reduction. slang wraps each operand in a bitstream
        // Conversion, so the aggregate type is on the unwrapped operand.
        if ((bin.op == B::Equality || bin.op == B::Inequality) &&
            (is_unpacked_struct(*unwrap_conversion(bin.left()).type) ||
             unwrap_conversion(bin.left()).type->getCanonicalType().as_if<slang::ast::FixedSizeUnpackedArrayType>() !=
               nullptr ||
             is_queue(unwrap_conversion(bin.left())) || is_dyn_array(unwrap_conversion(bin.left())))) {
            // A whole queue / dynamic-array compare (LRM 11.2.2) also reduces to a
            // per-element walk with §11.4.5 x-propagation; the AggEq expansion
            // dispatches the handle leaf to the runtime element compare.
            const ir::SourceLoc l = loc(bin);
            const ir::Index acc = lower_struct_eq(unwrap_conversion(bin.left()), unwrap_conversion(bin.right()), b, l);
            return bin.op == B::Equality ? acc : b.unary(ir::Inst::Tag::Lnot, acc, l);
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
                fail("type() is only supported in an equality comparison with another type()");
            }
            const bool matches = bin.left().as<TypeReferenceExpression>().targetType.isMatching(
              bin.right().as<TypeReferenceExpression>().targetType);
            const bool result = (bin.op == B::Equality || bin.op == B::CaseEquality) ? matches : !matches;
            return b.constant(module_.pool.put_int(make_int_type(1, false, false), result ? 1 : 0), loc(bin));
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
                    return b.binary(T::Lt, lhs, rhs, l);
                case B::LessThanEqual:
                    return b.binary(T::Le, lhs, rhs, l);
                case B::GreaterThan:
                    return b.binary(T::Gt, lhs, rhs, l);
                case B::GreaterThanEqual:
                    return b.binary(T::Ge, lhs, rhs, l);
                default:
                    fail("unsupported binary operator on strings");
            }
        }
        if (bin.left().type->isFloating() || bin.right().type->isFloating()) {
            return lower_real_binary(bin, lhs, rhs, b);
        }

        switch (bin.op) {
            case B::Add:
                return b.binary(T::Add, lhs, rhs, l);
            case B::Subtract:
                return b.binary(T::Sub, lhs, rhs, l);
            case B::Multiply:
                return b.binary(T::Mul, lhs, rhs, l);
            case B::Divide:
                return b.binary(T::Div, lhs, rhs, l);
            case B::Mod:
                return b.binary(T::Mod, lhs, rhs, l);
            case B::Power:
                return b.binary(T::Pow, lhs, rhs, l);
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
                return b.binary(T::Ge, lhs, rhs, l);
            case B::GreaterThan:
                return b.binary(T::Gt, lhs, rhs, l);
            case B::LessThanEqual:
                return b.binary(T::Le, lhs, rhs, l);
            case B::LessThan:
                return b.binary(T::Lt, lhs, rhs, l);
            case B::LogicalShiftLeft:
            case B::ArithmeticShiftLeft:
                return b.binary(T::Sll, lhs, rhs, l);
            case B::LogicalShiftRight:
                return b.binary(T::Srl, lhs, rhs, l);
            case B::ArithmeticShiftRight:
                return b.binary(T::Sra, lhs, rhs, l);
            default:
                fail("unsupported binary operator");
        }
    }

    // The `inside` set-membership operator (LRM 11.4.13): `sel inside { m0, m1, … }`
    // is 1'b1 if any member matches, 1'bx if some comparison is x with no definite
    // match, else 1'b0 — exactly a logical-OR reduction of the per-member
    // predicates. slang has already widened the left operand and every member (and
    // range bound) to a common comparison type (bindMembershipExpressions ->
    // contextDetermined), so the compares are width-matched.
    ir::Index lower_inside(const InsideExpression& e, ir::Builder& b) {
        const ir::SourceLoc l = loc(e);
        if (is_string_expr(e.left())) {
            // TODO: string-typed `inside` — members would need string comparison,
            // not the integral WildEq / relational ops used here.
            fail("inside operator over string operands is not supported");
        }
        if (e.left().type->isFloating()) {
            // TODO: real `inside` — members need the float compare ops (FEq / FGe /
            // FLe), not the integral WildEq / Ge / Le used here (LRM 11.4.13; reals
            // carry no x/z, so it reduces to == / >= && <=).
            fail("inside operator over real operands is not supported");
        }
        // One InsideSet node carries the whole set; member operands are still
        // evaluated in source order. A `[lo:hi]` range tests
        // `sel >= lo && sel <= hi`; a singular member uses ==? wildcard
        // equality, where only the member's own x/z bits are wildcards
        // (LRM 11.4.13), which is exactly WildEq's right-operand-wildcards
        // semantics.
        const ir::Ref          ty  = lower_type(*e.left().type);
        const ir::Index        sel = lower_expr(e.left(), b);
        std::vector<ir::Index> values;
        std::vector<ir::Index> ranges;
        for (const Expression* m : e.rangeList()) {
            if (m->kind == ExpressionKind::ValueRange) {
                const auto& vr = m->as<ValueRangeExpression>();
                if (vr.rangeKind != ValueRangeKind::Simple) {
                    // TODO: tolerance ranges (`[c +/- d]`, `[c +%- d]`, LRM 11.4.13).
                    fail("inside operator tolerance ranges are not supported");
                }
                if (vr.left().type->isUnbounded() || vr.right().type->isUnbounded()) {
                    // TODO: unbounded `$` range bounds (`[lo:$]` / `[$:hi]`).
                    fail("inside operator unbounded ($) range bounds are not supported");
                }
                ranges.push_back(b.resize(lower_expr(vr.left(), b), ty, loc(vr.left())));
                ranges.push_back(b.resize(lower_expr(vr.right(), b), ty, loc(vr.right())));
                continue;
            }
            if (m->type->getCanonicalType().isUnpackedArray()) {
                // TODO: an unpacked-array set member (`sel inside {arr}`) matches any
                // element (LRM 11.4.13 array unwrap); needs runtime element iteration.
                fail("inside operator with an unpacked-array set member is not supported");
            }
            values.push_back(b.resize(lower_expr(*m, b), ty, loc(*m)));
        }
        return b.inside_set(sel, values, ranges, l);
    }

    // Build the lvalue for a part-select over an already-lowered base lvalue: a
    // constant `[msb:lsb]` slice, or a runtime-base indexed slice `[off +: w]` /
    // `[off -: w]` (width constant, base a runtime value). Shared by the rvalue and
    // lvalue paths so a read and a write of the same shape lower identically.
    ir::Index lower_range_select(const RangeSelectExpression& rs, ir::Index base, ir::Builder& b, ir::SourceLoc l) {
        if (is_queue(rs.value())) {
            // A queue slice `q[a:b]` (LRM 7.10.4) yields a new queue: materialize
            // the source range into a fresh temp handle (usable in any rvalue
            // position — assignment RHS, method receiver, argument).
            return materialize_queue_rvalue(rs, b);
        }
        if (is_dyn_array(rs.value())) {
            // TODO: dynamic-array slice `a[a:b]` (LRM 7.10.4) also yields a queue;
            // the source handle is an rt_dynarr, not an rt_queue, so it needs a
            // dynarr-source variant of the element-range append.
            fail("slice of a dynamic array is not supported");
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
                fail("indexed part-select slice of an unpacked array is only supported as a "
                     "whole-slice copy source or target, an equality operand, or a "
                     "subroutine argument");
            }
            if (is_aggregate(*rs.value().type)) {
                // TODO: slice of an array whose element is an unpacked struct /
                // heap handle (recursive aggregate storage) — the ArrSlice
                // pre-advance is a flat-storage elem_idx step.
                fail("slice of an unpacked array with aggregate elements is not supported");
            }
            const std::optional<int32_t> lo = try_const_int(rs.left());
            if (!lo) {
                fail("expected constant unpacked-array slice bounds");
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
            const std::optional<int32_t> left  = try_const_int(rs.left());
            const std::optional<int32_t> right = try_const_int(rs.right());
            if (!left || !right) {
                fail("expected constant part-select bounds");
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
        const auto      count = static_cast<uint32_t>(const_uint(rs.right()));
        const bool      down  = rs.getSelectionKind() == RangeSelectionKind::IndexedDown;
        const int32_t   bias  = down == range.isDescending() ? static_cast<int32_t>(count) - 1 : 0;
        const ir::Index off   = lower_packed_offset(rs.left(), range, bias, b, l, w);
        return b.dyn_part_select(base, off, count * w, l);
    }

    // Whether an expression is an indexed part-select slice `a[i +: n]` / `a[i -: n]`
    // of a fixed unpacked array (LRM 7.4.5): the element count is constant but the
    // base coordinate is a runtime value, so — unlike a constant-bounds slice — the
    // selected elements have no compile-time storage positions.
    static bool is_indexed_array_slice(const Expression& e) {
        return e.kind == ExpressionKind::RangeSelect && is_unpacked_array(e) &&
               e.as<RangeSelectExpression>().getSelectionKind() != RangeSelectionKind::Simple;
    }

    // The parity guards the constant-bounds slice applies, for the indexed form: an
    // unpacked-struct / heap-handle element needs the recursive aggregate element
    // copy, and a string element needs a deep copy per element.
    void guard_indexed_array_slice(const RangeSelectExpression& rs) {
        if (is_aggregate(*rs.value().type)) {
            // TODO: indexed slice of an array of unpacked structs / handles (the
            // same gap the constant-bounds form has).
            fail("slice of an unpacked array with aggregate elements is not supported");
        }
        if (!is_trivially_copyable(lower_type(*rs.type))) {
            // TODO: indexed slice of a string-element array (per-element deep copy).
            fail("slice of an unpacked array with string elements is not supported");
        }
    }

    // The declared-range coordinate of 0-based position `pos` of an unpacked array
    // type, as a constant index: position 0 is the array's own left bound, walking
    // toward its right bound for either endianness.
    ir::Index elem_coord_const(const ir::Type& t, uint32_t pos, ir::Builder& b, ir::SourceLoc l) {
        const int32_t coord = t.left <= t.right ? static_cast<int32_t>(t.left) + static_cast<int32_t>(pos)
                                                : static_cast<int32_t>(t.left) - static_cast<int32_t>(pos);
        return b.constant(
          module_.pool.put_int(make_int_type(32, false, true), static_cast<uint64_t>(static_cast<int64_t>(coord))), l);
    }

    // Copy between an indexed part-select slice `rs` and an array lvalue `other` of
    // the slice's own type, one position at a time; `into_slice` picks the
    // direction (a write to the slice, or a read out of it).
    //
    // Positions run in the base array's declaration order (its left bound first),
    // so position `pos` selects the base coordinate plus a compile-time delta: an
    // ascending range walks up and a descending one down, and the `-:` form starts
    // n-1 positions before the base. The base expression is lowered ONCE (LRM
    // 11.5.1 evaluates it in a self-determined context, so a call in the index runs
    // once), widened to 32 bits in its own signedness and 4-state-ness the way
    // lower_packed_offset does: an x/z base then poisons every position's index,
    // which is LRM 7.4.5's "any bit x or z -> the index shall be invalid", and the
    // two's-complement wrap of a negative coordinate lands out of range under the
    // unsigned bound compare (or back in range for a negative-bound array, which is
    // also correct).
    //
    // Each position is an ordinary ElemSelect, so the LRM 7.4.5 out-of-range rule
    // applies per position: a read past the bound yields the element default (x for
    // 4-state, 0 for 2-state, Table 7-1) and a write there is dropped, leaving a
    // partially out-of-range slice positionally correct rather than shifted.
    void emit_indexed_slice_copy(const RangeSelectExpression& rs,
                                 ir::Index                    other,
                                 bool                         into_slice,
                                 ir::Inst::Tag                tag,
                                 ir::Builder&                 b,
                                 ir::SourceLoc                l) {
        guard_indexed_array_slice(rs);
        const ir::Ref  arr_ty   = lower_type(*rs.value().type);
        const ir::Ref  slice_ty = lower_type(*rs.type);
        const ir::Type at       = std::get<ir::Type>(module_.pool.get(arr_ty));
        const ir::Type st       = std::get<ir::Type>(module_.pool.get(slice_ty));
        const auto     n        = static_cast<uint32_t>(const_uint(rs.right()));
        const bool     down     = rs.getSelectionKind() == RangeSelectionKind::IndexedDown;
        const bool     asc      = at.left <= at.right;

        const ir::Index     arr_lv = lower_lvalue(rs.value(), b);
        const ir::SourceLoc il     = loc(rs.left());
        const ir::Ref       idx_ty = make_int_type(32, rs.left().type->isFourState(), rs.left().type->isSigned());
        const ir::Index     base   = b.resize(lower_expr(rs.left(), b), idx_ty, il);
        for (uint32_t pos = 0; pos < n; ++pos) {
            const auto    p     = static_cast<int32_t>(pos);
            const auto    last  = static_cast<int32_t>(n - 1);
            const int32_t delta = asc ? (down ? p - last : p) : (down ? -p : last - p);
            ir::Index     idx   = base;
            if (delta != 0) {
                idx = b.binary(
                  ir::Inst::Tag::Add,
                  base,
                  b.constant(module_.pool.put_int(idx_ty, static_cast<uint64_t>(static_cast<int64_t>(delta))), il),
                  il);
            }
            b.set_end(idx, to_source_loc(rs.left().sourceRange.end()));
            const ir::Index sel = b.elem_select(arr_lv, idx, arr_ty, l);
            b.set_end(sel, to_source_loc(rs.value().sourceRange.end()));
            const ir::Index oth = b.elem_select(other, elem_coord_const(st, pos, b, l), slice_ty, l);
            if (into_slice) {
                emit_agg_copy(sel, oth, at.element, tag, b, l);
            } else {
                emit_agg_copy(oth, sel, at.element, tag, b, l);
            }
        }
    }

    // An indexed part-select slice read as a whole: copy it position-wise into a
    // fresh temp array of the slice's own type and hand back the temp's lvalue, so
    // every whole-slice consumer (copy source, equality operand, by-value argument)
    // sees an ordinary array lvalue. The temp is a per-call frame Local inside a
    // subroutine and a module signal in a process (make_canonical_agg_temp), which
    // also makes it memcpy-compatible with a canonical aggregate formal.
    ir::Index materialize_indexed_slice(const RangeSelectExpression& rs, ir::Builder& b, ir::SourceLoc l) {
        const ir::Index temp = make_canonical_agg_temp(lower_type(*rs.type), b, l);
        emit_indexed_slice_copy(rs, temp, /*into_slice=*/false, ir::Inst::Tag::Store, b, l);
        return temp;
    }

    // An unpacked-array operand as an array lvalue: a variable / member / element or
    // a constant-bounds slice already is one; an indexed part-select slice is
    // materialized into a temp first. Read contexts only — a write target must go
    // through emit_indexed_slice_copy, or it would land in the temp.
    ir::Index lower_array_operand(const Expression& e, ir::Builder& b) {
        if (is_indexed_array_slice(e)) {
            return materialize_indexed_slice(e.as<RangeSelectExpression>(), b, loc(e));
        }
        return lower_lvalue(e, b);
    }

    // Any supported unpacked-array rvalue as an array lvalue of type `ty`, for a
    // consumer that can only read through an anchored array (the indexed-slice
    // write path). An lvalue shape passes straight through; a `'{...}` pattern, a
    // string literal, a call result, or an indexed slice is staged in a temp of
    // `ty`. The staging stores are always BLOCKING: the temp is a private cell
    // holding the value as evaluated now, and it is the copy OUT of it that the
    // caller may defer (LRM 10.4.2 evaluates a nonblocking RHS at execution time).
    ir::Index array_rvalue_lvalue(const Expression& src, ir::Ref ty, ir::Builder& b, ir::SourceLoc l) {
        if (is_indexed_array_slice(src)) {
            return materialize_indexed_slice(src.as<RangeSelectExpression>(), b, l);
        }
        if (is_whole_array_lvalue(src) || (src.kind == ExpressionKind::RangeSelect && is_unpacked_array(src))) {
            return lower_lvalue(src, b);
        }
        if (!is_trivially_copyable(ty)) {
            // TODO: staging a string-element array rvalue (per-element deep copy).
            fail("unpacked-array slice assignment from a string-element array is not supported");
        }
        if (as_assignment_pattern(src) != nullptr || src.kind == ExpressionKind::StringLiteral) {
            const ir::Index temp = make_canonical_agg_temp(ty, b, l);
            emit_agg_store(temp, ty, src, ir::Inst::Tag::Store, b, l);
            return temp;
        }
        if (src.kind == ExpressionKind::Call) {
            const std::optional<ir::Index> cv = lower_user_call(src.as<CallExpression>(), b);
            if (!cv) {
                fail("unpacked-array slice assignment from a void call");
            }
            return *cv;
        }
        // TODO: a concatenation / streaming rvalue as an array slice source (the
        // same by-value array read gap the general rvalue path has).
        fail("unsupported source for an unpacked-array slice assignment");
    }

    // Whether an expression is an unpacked-array lvalue shape a copy can read
    // directly: a whole array (variable / member / element) or any slice of one.
    static bool is_array_lvalue_shape(const Expression& e) {
        return is_whole_array_lvalue(e) || (e.kind == ExpressionKind::RangeSelect && is_unpacked_array(e));
    }

    // Whether a whole-array / slice copy from `src` into `dst` may overlap in
    // storage: both are selects rooted at the same variable, so an element-wise copy
    // could read a position it has already written. LRM 10.4.1 evaluates the
    // right-hand side and then assigns, so `a[1:3] = a[0:2]` must see the source's
    // pre-assignment values; the caller stages it in a temp when this is true.
    // Conservative by design: a same-root pair that cannot actually overlap (say
    // `a[0:1] = a[2:3]`) only pays one extra copy.
    bool array_copy_may_overlap(const Expression& dst, const Expression& src) {
        const ValueSymbol* dr = lvalue_root(dst);
        const ValueSymbol* sr = lvalue_root(src);
        if (dr == nullptr || sr == nullptr) {
            return false;
        }
        return &canonical_value_symbol(*dr) == &canonical_value_symbol(*sr);
    }

    // The source of a whole-array / slice copy into `dst`, as an array lvalue of
    // `ty`: an overlapping lvalue source is staged in a temp first, everything else
    // (a `'{...}` pattern, a call result, an indexed slice) is already a private
    // temp built by array_rvalue_lvalue.
    ir::Index array_copy_source(const Expression& dst,
                                const Expression& src,
                                ir::Ref           ty,
                                ir::Builder&      b,
                                ir::SourceLoc     l) {
        const ir::Index lv = array_rvalue_lvalue(src, ty, b, l);
        if (is_indexed_array_slice(src) || !is_array_lvalue_shape(src) || !array_copy_may_overlap(dst, src)) {
            return lv;
        }
        const ir::Index temp = make_canonical_agg_temp(ty, b, l);
        emit_agg_copy(temp, lv, ty, ir::Inst::Tag::Store, b, l);
        return temp;
    }

    // Lower an element select on a packed value to its lvalue index. A 1-bit
    // element (ordinary vector `v[i]`) is a BitSelect. A wide element (a
    // multi-dim packed array `a[i]`, LRM 7.4.5) selects the whole W-wide element
    // k at flat bits [k*W .. k*W+W-1], so it is a W-wide part-select whose low
    // bit is the normalized element offset scaled by W. Nested selects compose
    // for free: the result type slang assigns to `a[i]` carries the inner range,
    // which a further select indexes the same way (part-select-of-part-select).
    ir::Index lower_packed_element_lvalue(const ElementSelectExpression& es,
                                          ir::Index                      base,
                                          ir::Builder&                   b,
                                          ir::SourceLoc                  l) {
        const auto w = static_cast<uint32_t>(es.type->getBitWidth());
        if (w == 1) {
            return b.binary(ir::Inst::Tag::BitSelect, base, packed_bit_index(es, b, l), l);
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
    uint32_t union_tag_bits(const slang::ast::Type& ct) {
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
    // (docs/design/tagged-unions.md).
    ir::Index lower_tagged_union_set(const slang::ast::TaggedUnionExpression& tu, ir::Builder& b) {
        const ir::SourceLoc     l        = loc(tu);
        const slang::ast::Type& ct       = tu.type->getCanonicalType();
        const auto              lay      = module_.pool.layout(lower_type(*tu.type));
        const bool              four     = lay.domain == ir::Domain::Four;
        const uint32_t          tag_bits = union_tag_bits(ct);
        const auto&             field    = tu.member.as<FieldSymbol>();
        const uint32_t          member_w = static_cast<uint32_t>(field.getType().getBitWidth());

        std::vector<ir::Index> parts;
        if (tag_bits != 0) {
            parts.push_back(
              b.constant(module_.pool.put_int(make_int_type(tag_bits, four, false), field.fieldIndex), l));
        }
        if (const uint32_t gap_w = lay.width - tag_bits - member_w; gap_w != 0) {
            parts.push_back(
              b.constant(four ? svint_to_ref(slang::SVInt::createFillX(gap_w, false), make_int_type(gap_w, true, false))
                              : module_.pool.put_int(make_int_type(gap_w, false, false), 0),
                         l));
        }
        if (member_w != 0) {
            parts.push_back(b.resize(lower_expr(*tu.valueExpr, b), make_int_type(member_w, four, false), l));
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
    void check_union_tag(const MemberAccessExpression& ma,
                         const FieldSymbol&            field,
                         ir::Index                     base,
                         bool                          is_write,
                         ir::Builder&                  b,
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
        const ir::Index tagv =
          b.unary(ir::Inst::Tag::Load, b.part_select(base, lay.width - 1, lay.width - tag_bits, l), l);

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
        b.tagged_check(tagv, field.fieldIndex, is_write, field.name, names, l);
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
    // which is rejected loud. See docs/design/tagged-unions.md.
    // `cmp` is the 2-bit comparison op the enclosing case keyword selects (LRM
    // 12.6.1): CaseEq (`case` / `if` / `?:`, exact 4-state), CasezEq (`casez`,
    // z wildcard), or CasexEq (`casex`, x/z wildcard). It governs every bit
    // comparison the pattern generates — the tag compare and each Constant leaf.
    ir::Index lower_pattern(const slang::ast::Pattern& pat,
                            ir::Index                  subject,
                            const slang::ast::Type&    sty,
                            ir::Inst::Tag              cmp,
                            ir::Builder&               b,
                            ir::SourceLoc              l) {
        using PK = slang::ast::PatternKind;
        switch (pat.kind) {
            case PK::Wildcard:
                return true_const(b, l);
            case PK::Variable: {
                // `.name` — bind the pattern variable to the whole subject.
                const auto& var = pat.as<slang::ast::VariablePattern>().variable;
                declare_storage(var, /*force_frame*/ true);
                const ir::Index slot = value_lvalue(var, b, l);
                b.binary(ir::Inst::Tag::Store, slot, b.resize(subject, lower_type(var.getType()), l), l);
                return true_const(b, l);
            }
            case PK::Constant: {
                // A constant expression: the subject matches when equal under the
                // case keyword's comparison (exact `===` for `case`; z/x wildcarded
                // for casez/casex). An x subject under `case` then fails to match.
                const auto&     cp = pat.as<slang::ast::ConstantPattern>();
                const ir::Ref   ty = lower_type(sty);
                const ir::Index cv = b.resize(lower_expr(cp.expr, b), ty, l);
                return b.binary(cmp, subject, cv, l);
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
                    const ir::Ref   tt   = make_int_type(tag_bits, four, false);
                    const ir::Index sh =
                      b.constant(module_.pool.put_int(make_int_type(32, false, false), lay.width - tag_bits), l);
                    const ir::Index tagv = b.resize(b.binary(ir::Inst::Tag::Srl, subject, sh, l), tt, l);
                    const ir::Index idx  = b.constant(module_.pool.put_int(tt, tp.member.fieldIndex), l);
                    tag_pred             = b.binary(cmp, tagv, idx, l);
                }
                if (tp.valuePattern == nullptr) {
                    return tag_pred; // void member: tag match is the whole test.
                }
                const slang::ast::Type& mt      = tp.member.getType();
                const ir::Index         payload = b.resize(subject, lower_type(mt), l);
                const ir::Index sub_pred = lower_pattern(*tp.valuePattern, payload, mt.getCanonicalType(), cmp, b, l);
                return b.binary(ir::Inst::Tag::Land, tag_pred, sub_pred, l);
            }
            case PK::Structure: {
                // `'{field: pat, ...}` — every field's nested pattern must match.
                if (sty.isUnpackedStruct()) {
                    // TODO: structure pattern over an unpacked struct (aggregate
                    // subject has no flat value to shift/extract from). Phase 2.1.
                    fail("structure pattern over an unpacked struct is not supported");
                }
                const auto& sp  = pat.as<slang::ast::StructurePattern>();
                ir::Index   acc = true_const(b, l);
                for (const auto& fp : sp.patterns) {
                    const slang::ast::Type& ft = fp.field->getType();
                    const ir::Index         sh = b.constant(
                      module_.pool.put_int(make_int_type(32, false, false), static_cast<uint32_t>(fp.field->bitOffset)),
                      l);
                    const ir::Index fv = b.resize(b.binary(ir::Inst::Tag::Srl, subject, sh, l), lower_type(ft), l);
                    acc                = b.binary(
                      ir::Inst::Tag::Land, acc, lower_pattern(*fp.pattern, fv, ft.getCanonicalType(), cmp, b, l), l);
                }
                return acc;
            }
            default:
                fail("unsupported pattern");
        }
    }

    // The bit-comparison op for a pattern-case keyword (LRM 12.6.1). `if` / `?:`
    // matching is always exact (CaseEq) — no casez/casex form exists there.
    static ir::Inst::Tag pattern_cmp(CaseStatementCondition cond) {
        switch (cond) {
            case CaseStatementCondition::WildcardJustZ:
                return ir::Inst::Tag::CasezEq;
            case CaseStatementCondition::WildcardXOrZ:
                return ir::Inst::Tag::CasexEq;
            default:
                return ir::Inst::Tag::CaseEq;
        }
    }

    // AND-reduce the predicates of a cond_predicate's conditions (LRM 12.4 /
    // 12.6): each condition is either a plain boolean expression or an
    // `expr matches pattern`. Pattern variables bound by an earlier condition are
    // visible to later conditions (the `&&&` filter form) and the guarded body,
    // so bindings are emitted left to right into the current region.
    // Templated over the Condition type: ConditionalStatement::Condition and
    // ConditionalExpression::Condition are distinct nested structs with the same
    // { expr, pattern } shape (the `if` and `?:` forms), so one body serves both.
    template<typename Cond>
    ir::Index lower_conditions(std::span<const Cond> conds, ir::Builder& b, ir::SourceLoc l) {
        ir::Index acc  = ir::Index{};
        bool      have = false;
        for (const auto& cond : conds) {
            ir::Index p;
            if (cond.pattern != nullptr) {
                p = lower_pattern(*cond.pattern,
                                  lower_expr(*cond.expr, b),
                                  cond.expr->type->getCanonicalType(),
                                  ir::Inst::Tag::CaseEq,
                                  b,
                                  l);
            } else {
                p = lower_predicate(*cond.expr, b);
            }
            acc  = have ? b.binary(ir::Inst::Tag::Land, acc, p, l) : p;
            have = true;
        }
        return acc;
    }

    // `case (expr) matches` (LRM 12.6): a first-match chain of pattern items,
    // each an `item.pattern [ &&& filter ] : stmt`. Lowered as a nested if/else
    // over the shared subject value (evaluated once), mirroring the plain-case
    // priority chain. unique/priority overlap/no-match reporting for pattern
    // case is a follow-up (guarded in the dispatcher).
    void lower_pattern_case(const slang::ast::PatternCaseStatement& c, ir::Builder& b) {
        using Check = slang::ast::UniquePriorityCheck;
        if (c.condition == CaseStatementCondition::Inside) {
            // `case (x) matches inside` is not valid SV (matches and inside are
            // mutually exclusive case forms); defend anyway.
            fail("case ... matches inside is not supported");
        }
        if (is_aggregate(*c.expr.type)) {
            // TODO: pattern case over an unpacked (aggregate) subject — no flat
            // value to extract sub-values from (Phase 2.1).
            fail("pattern case over an unpacked aggregate subject is not supported");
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
    // optional `&&& filter`, binding the pattern's variables as a side effect.
    ir::Index lower_pattern_item_pred(const slang::ast::PatternCaseStatement&            c,
                                      const slang::ast::PatternCaseStatement::ItemGroup& item,
                                      ir::Index                                          subject,
                                      ir::Builder&                                       b,
                                      ir::SourceLoc                                      l) {
        ir::Index pred =
          lower_pattern(*item.pattern, subject, c.expr.type->getCanonicalType(), pattern_cmp(c.condition), b, l);
        if (item.filter != nullptr) {
            // `&&& filter` — evaluated after the pattern's bindings are in scope.
            pred = b.binary(ir::Inst::Tag::Land, pred, lower_predicate(*item.filter, b), l);
        }
        return pred;
    }

    void lower_pattern_case_item(const slang::ast::PatternCaseStatement& c,
                                 size_t                                  k,
                                 ir::Index                               subject,
                                 ir::Builder&                            b) {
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
    void lower_pattern_case_checked(const slang::ast::PatternCaseStatement& c, ir::Index subject, ir::Builder& b) {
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
    void dispatch_pattern_preds(const slang::ast::PatternCaseStatement& c,
                                size_t                                  k,
                                const std::vector<ir::Index>&           preds,
                                bool                                    no_match_report,
                                const std::string&                      banner,
                                ir::SourceLoc                           rloc,
                                ir::Builder&                            b) {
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
    // `is_write` only selects the wording of the LRM 11.9 diagnostic (see
    // check_union_tag); the guard itself is identical for a read and a write.
    ir::Index lower_member_lvalue(const MemberAccessExpression& ma, ir::Builder& b, ir::SourceLoc l,
                                  bool is_write = false) {
        if (const auto* prop = ma.member.as_if<slang::ast::ClassPropertySymbol>()) {
            if (prop->lifetime == slang::ast::VariableLifetime::Static) {
                // `obj.static_prop` (LRM 8.9): the shared slot, not the object body.
                // Evaluate the object expression for any side effects (it may be a
                // call), then discard it and address the shared signal.
                (void)lower_expr(ma.value(), b);
                return b.signal(declare_static_prop(*prop), l);
            }
            // `obj.prop` (LRM 8.4): load the object handle (a value), then a
            // handle-deref + field select rooted at the object body. The base
            // handle is an rvalue (the pointer), not the slot's lvalue.
            const ir::Index handle = lower_expr(ma.value(), b);
            return class_member_lvalue(
              handle, *prop, lower_type(*ma.value().type), b, l, to_source_span(ma.value().sourceRange));
        }
        const auto* field = ma.member.as_if<FieldSymbol>();
        if (field == nullptr) {
            // TODO: non-field member access (interface modports, ...) — not lowered.
            fail("unsupported member access");
        }
        // A packed or unpacked union member sits at bit_offset 0 (all members
        // overlay the LSB), so it flows to the flat part-select path below — an
        // unpacked union lowers to the same flat plane value as a packed union
        // (max member width / domain), just with possibly-different member widths.
        const ir::Index base = lower_lvalue(ma.value(), b);
        // Every tagged-union member access — read, write, ref argument, force,
        // $fread target — funnels through here, so this is the one place the LRM
        // 11.9 tag check has to be planted.
        check_union_tag(ma, *field, base, is_write, b, l);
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

    // Lower an expression as an lvalue, returning the lvalue index (no Load).
    ir::Index lower_lvalue(const Expression& expr, ir::Builder& b, bool is_write = false) {
        const ir::SourceLoc l = loc(expr);
        switch (expr.kind) {
            case ExpressionKind::Assignment:
                // slang (post-8.0) binds a system-task output argument ($fgets,
                // $sformat, $*scanf, ... destinations) as an AssignmentExpression
                // whose left side is the target lvalue, the same shape a user
                // task's output actual has. Unwrap to the target.
                return lower_lvalue(expr.as<AssignmentExpression>().left(), b);
            case ExpressionKind::NamedValue:
            case ExpressionKind::HierarchicalValue:
                // A hierarchical lvalue (`top.u1.sig = …`, LRM 23.6) writes the
                // target instance's signal; the resolved symbol goes through the
                // ordinary signal path (selects below recurse to this base).
                return value_lvalue(expr.as<ValueExpressionBase>().symbol, b, l);
            case ExpressionKind::ElementSelect: {
                const ElementSelectExpression& es   = expr.as<ElementSelectExpression>();
                const ir::Index                base = lower_lvalue(es.value(), b);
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
                const ir::Index              base = lower_lvalue(rs.value(), b);
                return lower_range_select(rs, base, b, l);
            }
            case ExpressionKind::MemberAccess:
                return lower_member_lvalue(expr.as<MemberAccessExpression>(), b, l, is_write);
            case ExpressionKind::Call:
                // A dynamic-array / queue-returning call is an lvalue: its result
                // handle (allocated by the backend) is read by an assignment /
                // .size() / element access / foreach. Others are not lvalues.
                if (is_handle_expr(expr)) {
                    const CallExpression& call = expr.as<CallExpression>();
                    // A locator method (LRM 7.12.1) returns a queue, and its
                    // handle is reached the same way -- but it is a system call,
                    // which lower_user_call refuses.
                    if (const std::optional<ir::Index> v = lower_container_method(call, b, l)) {
                        return *v;
                    }
                    const std::optional<ir::Index> v = lower_user_call(call, b);
                    if (!v) {
                        fail("handle-returning call used as an lvalue produced no value");
                    }
                    return *v;
                }
                fail("unsupported assignment target kind=Call");
            default:
                fail("unsupported assignment target kind=" + std::string(slang::ast::toString(expr.kind)));
        }
    }

    // Evaluate a constant integer expression (a literal, a parameter reference,
    // or any constant-foldable expression over them, e.g. `W-1` or `W*2`).
    // Folded with slang against the current instance scope so parameterized
    // widths, replication counts and part-select bounds resolve to a value.
    uint64_t const_uint(const Expression& e) {
        slang::ast::ASTContext     astCtx(*scope_, slang::ast::LookupLocation::max);
        slang::ast::EvalContext    evalCtx(astCtx);
        const slang::ConstantValue cv = e.eval(evalCtx);
        if (!cv.isInteger()) {
            fail("expected a constant integer");
        }
        return cv.integer().as<uint64_t>().value_or(0);
    }

    // Constant-fold an integer expression against the current scope; nullopt
    // when it is non-constant (a runtime index) or holds X/Z bits.
    std::optional<int32_t> try_const_int(const Expression& e) {
        slang::ast::ASTContext     astCtx(*scope_, slang::ast::LookupLocation::max);
        slang::ast::EvalContext    evalCtx(astCtx);
        const slang::ConstantValue cv = e.eval(evalCtx);
        if (!cv.isInteger()) {
            return std::nullopt;
        }
        return cv.integer().as<int32_t>();
    }

    // -- Packed-select index normalization --
    //
    // The IR models every packed type as [width-1:0] (make_int_type), so a
    // select index written against the declared range ([0:7], [15:8],
    // [-1:-8], ...) must be translated to a zero-based LSB offset before
    // BitSelect / PartSelect / DynPartSelect (LRM 11.5): a little-endian
    // range [l:r] maps index i to i - r, a big-endian range to r - i.

    // Declared range of the packed value a select indexes into. Taken from
    // slang's type so nested selects use whatever coordinates slang assigned
    // to the inner select's result.
    static slang::ConstantRange packed_range_of(const Expression& value) {
        return value.type->getCanonicalType().getFixedRange();
    }

    // Lower a packed-select index to its 32-bit zero-based LSB offset, minus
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
    ir::Index lower_packed_offset(const Expression&    idx,
                                  slang::ConstantRange range,
                                  int32_t              bias,
                                  ir::Builder&         b,
                                  ir::SourceLoc        l,
                                  uint32_t             stride = 1) {
        if (const std::optional<int32_t> c = try_const_int(idx)) {
            const auto off = static_cast<uint32_t>((range.translateIndex(*c) - bias) * static_cast<int32_t>(stride));
            return b.constant(module_.pool.put_int(make_int_type(32, false, false), off), l);
        }
        // The normalization arithmetic is attributed to the index expression, not
        // to the select `l` sits on: this offset IS the index as far as everything
        // downstream can see, so a diagnostic that points at it (--sanitize=bounds
        // puts its caret here) must point at what the user wrote inside the
        // brackets rather than at the vector being indexed.
        const ir::SourceLoc il     = loc(idx);
        const ir::Ref       off_ty = make_int_type(32, idx.type->isFourState(), idx.type->isSigned());
        const ir::Index     v      = b.resize(lower_expr(idx, b), off_ty, il);
        ir::Index           off;
        if (range.isDescending()) {
            const int32_t sub = range.right + bias; // off = idx - right - bias
            off = sub == 0 ? v
                           : b.binary(ir::Inst::Tag::Sub,
                                      v,
                                      b.constant(module_.pool.put_int(off_ty, static_cast<uint32_t>(sub)), il),
                                      il);
        } else {
            // Big-endian: off = (right - bias) - idx.
            off = b.binary(ir::Inst::Tag::Sub,
                           b.constant(module_.pool.put_int(off_ty, static_cast<uint32_t>(range.right - bias)), il),
                           v,
                           il);
        }
        // The extent goes on whatever instruction the backend will report, which
        // is the offset's final value.
        const ir::Index result =
          stride == 1 ? off
                      : b.binary(ir::Inst::Tag::Mul, off, b.constant(module_.pool.put_int(off_ty, stride), il), il);
        b.set_end(result, to_source_loc(idx.sourceRange.end()));
        return result;
    }

    // Normalized bit offset for a 1-bit element select on a packed value.
    // Wide (multi-dim packed array) elements go through
    // lower_packed_element_lvalue, which part-selects instead of bit-selecting;
    // this is only ever reached for a 1-bit result.
    ir::Index packed_bit_index(const ElementSelectExpression& es, ir::Builder& b, ir::SourceLoc l) {
        return lower_packed_offset(es.selector(), packed_range_of(es.value()), 0, b, l);
    }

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
        // The return variable's Local index / type (valid iff has_ret_local).
        uint32_t ret_local     = 0;
        ir::Ref  ret_type      = ir::Ref::Invalid;
        bool     has_ret_local = false;
        // Name qualifier (e.g. "f.") prepended to a static local's signal name so
        // same-named statics in different functions stay distinct.
        std::string name_prefix;
        // True while lowering a task body (a coroutine): unlike a function, timing
        // controls and $time are allowed.
        bool is_task = false;
        // Class method context (valid iff has_this): `this` is spliced as frame
        // Local 0, `this_class` is its Kind::Class handle type. A bare property
        // reference inside the body roots at this Local (value_lvalue).
        bool     has_this   = false;
        uint32_t this_local = 0;
        ir::Ref  this_class = ir::Ref::Invalid;
    };

    // Get (creating if needed) the frame Local index for a function-local symbol.
    uint32_t fn_local(const ValueSymbol& vs) {
        const auto it = fn_ctx_->localmap.find(&vs);
        if (it != fn_ctx_->localmap.end()) {
            return it->second;
        }
        const auto idx = static_cast<uint32_t>(fn_ctx_->local_types.size());
        fn_ctx_->local_types.push_back(lower_type(vs.getType()));
        fn_ctx_->localmap[&vs] = idx;

        return idx;
    }

    // A static-lifetime function local: it persists across calls (LRM 13.4.2), so
    // it gets persistent module-signal storage, initialized once at time zero —
    // not the per-call frame. Named with the function qualifier to avoid clashes.
    ir::Signal declare_static_local(const ValueSymbol& vs) {
        const auto it = sigmap_.find(&vs);
        if (it != sigmap_.end()) {
            return it->second;
        }
        ir::SignalInfo info;
        info.name            = prefix_ + fn_ctx_->name_prefix + std::string(vs.name);
        info.loc             = to_source_loc(vs.location);
        info.type            = lower_type(vs.getType());
        info.dir             = ir::SignalInfo::Direction::Internal;
        const ir::Signal sig = register_signal(std::move(info));
        sigmap_[&vs]         = sig;

        return sig;
    }

    // A static class property (LRM 8.9): ONE slot shared across every instance of
    // the class (and its derived classes), not part of the per-object body. Like a
    // static function local — persistent module-signal storage, keyed by the
    // property symbol, class-qualified name — but resolved wherever the property is
    // referenced (`obj.p`, `C::p`, or a bare `p` in a method). Registered lazily on
    // first access; its initializer (if any) runs once at time zero via the PreInit
    // process (LRM 8.9.2), like a module-level static variable.
    ir::Signal declare_static_prop(const slang::ast::ClassPropertySymbol& prop) {
        const auto it = sigmap_.find(&prop);
        if (it != sigmap_.end()) {
            return it->second;
        }
        std::string cls;
        if (const slang::ast::Scope* sc = prop.getParentScope()) {
            cls = std::string(sc->asSymbol().name) + "::";
        }
        const ir::Ref  pty = lower_type(prop.getType());
        ir::SignalInfo info;
        info.name            = prefix_ + cls + std::string(prop.name);
        info.loc             = to_source_loc(prop.location);
        info.type            = pty;
        info.dir             = ir::SignalInfo::Direction::Internal;
        const ir::Signal sig = register_signal(std::move(info));
        sigmap_[&prop]       = sig;

        // Queue the initializer once (this is the first-access path). A non-scalar
        // initializer is deferred loud — most static-property initializers are
        // constants / parameters.
        if (const Expression* init = prop.getInitializer()) {
            if (is_aggregate(prop.getType()) || is_unpacked_container(prop.getType())) {
                // TODO: aggregate / container static-property initializer (per-leaf
                // PreInit store, or the container literal build).
                fail("aggregate or container static class property initializer is not supported");
            }
            if (!preinit_) {
                preinit_.emplace(module_.pool);
            }
            ir::Builder&        pb = *preinit_;
            const ir::SourceLoc il = loc(*init);
            pb.binary(
              ir::Inst::Tag::Store, pb.signal(sig, il), coerce(lower_expr(*init, pb), *init->type, pty, pb, il), il);
        }
        return sig;
    }

    // True if `vs` is a static-lifetime function local (persistent storage). A
    // loop control variable is always treated as per-call (force_frame), since its
    // value is reset by the loop initialization on every entry regardless.
    bool is_static_local(const VariableSymbol& vs, bool force_frame) const {
        return fn_ctx_ != nullptr && !force_frame && vs.lifetime == slang::ast::VariableLifetime::Static;
    }

    // Ensure storage exists for a procedural local declaration / loop variable.
    // Outside a function: a module Signal. Inside a function: a persistent Signal
    // for a static local, else a per-call frame Local.
    void declare_storage(const VariableSymbol& vs, bool force_frame) {
        if (fn_ctx_ != nullptr && !is_static_local(vs, force_frame) &&
            vs.getType().getCanonicalType().as_if<slang::ast::FixedSizeUnpackedArrayType>()) {
            if (!is_trivially_copyable(lower_type(vs.getType()))) {
                // TODO: a string / heap-handle-element array frame local (per-element
                // init/deinit in the frame — the "unpacked arrays of string" gap).
                fail("string- or handle-element unpacked array as a function local is "
                     "not supported");
            }
            // A trivially copyable fixed array is a per-call frame Local with the
            // canonical aggregate storage mirror (build_frame_layout). A static-
            // lifetime array local keeps persistent module-memory storage below.
        }
        if (fn_ctx_ == nullptr) {
            declare_local(vs);
        } else if (is_static_local(vs, force_frame)) {
            declare_static_local(vs);
        } else {
            fn_local(vs);
        }
    }

    // The lvalue leaf for a value-symbol reference: a function-frame Local if the
    // symbol is one of the current function's locals, else a module Signal (which
    // a function may also reference directly). signal_of fails loudly if unknown.
    ir::Index value_lvalue(const ValueSymbol& vs, ir::Builder& b, ir::SourceLoc l) {
        if (sva_sampled_) {
            // Inside a sampled assertion atom (LRM 16.5): an assertion expression
            // reads the value each variable held before this time step's updates,
            // so every operand resolves to its Preponed shadow rather than the live
            // slot. signal_of is the only path taken here -- an assertion is never
            // lowered inside a function, so a frame local cannot reach this, and a
            // `this`-relative property fails loudly there rather than silently
            // reading live state.
            return b.signal(sva_shadow_of(signal_of(vs)), l);
        }
        // A static class property is shared storage (never a frame local or `this`
        // member), whether referenced bare in a method, as `C::p`, or `p` in a
        // static method. Resolve it to its shared signal before any frame/this path.
        if (const auto* prop = vs.as_if<slang::ast::ClassPropertySymbol>()) {
            if (prop->lifetime == slang::ast::VariableLifetime::Static) {
                return b.signal(declare_static_prop(*prop), l);
            }
        }
        if (fn_ctx_ != nullptr) {
            const auto it = fn_ctx_->localmap.find(&vs);
            if (it != fn_ctx_->localmap.end()) {
                return b.local(it->second, fn_ctx_->local_types[it->second], l);
            }
            if (fn_ctx_->has_this) {
                if (const auto* prop = vs.as_if<slang::ast::ClassPropertySymbol>()) {
                    // A bare property reference inside a method (implicit `this`):
                    // load the `this` handle (Local 0) and select the property.
                    const ir::Index handle =
                      b.unary(ir::Inst::Tag::Load, b.local(fn_ctx_->this_local, fn_ctx_->this_class, l), l);
                    return class_member_lvalue(handle, *prop, fn_ctx_->this_class, b, l);
                }
            }
        }

        return b.signal(signal_of(vs), l);
    }

    void lower_return(const ReturnStatement& r, ir::Builder& b) {
        if (fn_ctx_ == nullptr) {
            fail("return statement outside of a function");
        }
        const ir::SourceLoc l = loc(r);
        if (r.expr != nullptr) {
            if (!fn_ctx_->has_ret_local) {
                fail("return with a value in a void function");
            }
            // An aggregate / whole-array result's Ret operand is the returned
            // object's lvalue (the backend copies its storage out through the
            // return out-param).
            if (is_agg_abi_ref(fn_ctx_->ret_type)) {
                const Expression& src = unwrap_conversion(*r.expr);
                if (!is_struct_lvalue_shape(src)) {
                    // TODO: return of a `'{...}` pattern / call result / slice —
                    // materialize into a temp first.
                    fail("aggregate return of a non-lvalue expression is not supported");
                }
                b.unary(ir::Inst::Tag::Ret, lower_lvalue(src, b), l);
                return;
            }
            // A dynamic-array result is returned as its handle lvalue; the backend
            // deep-copies it into the caller's result handle (LRM 13.4 value return).
            if (is_handle_ref(fn_ctx_->ret_type)) {
                b.unary(ir::Inst::Tag::Ret, lower_lvalue(*r.expr, b), l);
                return;
            }
            // A string result needs no width resize (slang already converted).
            const ir::Index v = lower_expr(*r.expr, b);
            b.unary(ir::Inst::Tag::Ret,
                    is_string_ref(fn_ctx_->ret_type) ? v : coerce(v, *r.expr->type, fn_ctx_->ret_type, b, l),
                    l);
        } else if (fn_ctx_->has_ret_local) {
            // `return;` in a non-void function yields the current function-var value:
            // an aggregate / whole array / dynamic array yields its lvalue (copied
            // out by the backend), else the loaded value.
            if (is_agg_abi_ref(fn_ctx_->ret_type)) {
                b.unary(ir::Inst::Tag::Ret, ret_var_ref(*fn_ctx_, l, b), l);
                return;
            }
            const ir::Index rv = ret_var_ref(*fn_ctx_, l, b);
            b.unary(ir::Inst::Tag::Ret, is_handle_ref(fn_ctx_->ret_type) ? rv : b.unary(ir::Inst::Tag::Load, rv, l), l);
        } else {
            b.ret_void(l);
        }
    }

    // True for a subroutine declared directly in a package or `$unit` scope
    // (LRM 6.8's "no instance multiplicity" applies to these exactly as it
    // does to a variable): walks up from the subroutine's declaring scope,
    // stopping at the first Package/CompilationUnit (global) or InstanceBody
    // (module-scope, possibly through an intervening generate block).
    static bool is_global_subroutine(const SubroutineSymbol& sub) {
        const Scope* s = sub.getParentScope();
        while (s != nullptr) {
            switch (s->asSymbol().kind) {
                case SymbolKind::Package:
                case SymbolKind::CompilationUnit:
                    return true;
                case SymbolKind::InstanceBody:
                    return false;
                default:
                    s = s->asSymbol().getParentScope();
            }
        }
        return false;
    }

    // Resolve a subroutine (function or task) to a FunctionId, lowering its body
    // on first reference. The id is reserved before the body is built so a
    // recursive call resolves it. A package/$unit-scope subroutine has no
    // instance multiplicity (LRM 6.8): delegate its whole lowering to the
    // shared globals_ Lowerer instead of duplicating it (and any static
    // local's storage) per top instance.
    // The DPI-C C type of a formal / return type (LRM 35.5.6): a by-value scalar
    // for the small named types, else the by-pointer chunk-array form (BitVec /
    // LogicVec) for a packed vector. nullopt for a type Clotho does not marshal
    // (string, chandle, open array, unpacked aggregate) — the caller loud-fails
    // those. Never returns Void.
    static std::optional<ir::DpiCType> dpi_ctype(const slang::ast::Type& type) {
        const slang::ast::Type& ct = type.getCanonicalType();
        if (ct.isFloating()) {
            return ct.as<slang::ast::FloatingType>().floatKind == slang::ast::FloatingType::ShortReal
                     ? ir::DpiCType::Shortreal
                     : ir::DpiCType::Real;
        }
        if (ct.isPredefinedInteger()) {
            switch (ct.as<slang::ast::PredefinedIntegerType>().integerKind) {
                case slang::ast::PredefinedIntegerType::Byte:
                    return ir::DpiCType::Byte;
                case slang::ast::PredefinedIntegerType::ShortInt:
                    return ir::DpiCType::Shortint;
                case slang::ast::PredefinedIntegerType::Int:
                    return ir::DpiCType::Int;
                case slang::ast::PredefinedIntegerType::LongInt:
                    return ir::DpiCType::Longint;
                default:
                    // `integer` (4-state 32) / `time` (2-state 64): the vec form.
                    return ct.isFourState() ? ir::DpiCType::LogicVec : ir::DpiCType::BitVec;
            }
        }
        if (ct.isScalar()) {
            return ct.isFourState() ? ir::DpiCType::LogicScalar : ir::DpiCType::BitScalar;
        }
        if (ct.isCHandle()) {
            return ir::DpiCType::Chandle; // opaque void*
        }
        if (ct.isString()) {
            return ir::DpiCType::String; // char*
        }
        if (ct.isIntegral()) {
            // A packed vector / packed struct / enum: the svBitVecVal /
            // svLogicVecVal chunk-array form (slang has already checked it is a
            // legal DPI arg type via isValidForDPIArg).
            return ct.isFourState() ? ir::DpiCType::LogicVec : ir::DpiCType::BitVec;
        }
        return std::nullopt; // chandle, string, unpacked array / struct, ...
    }

    // Lower a DPI-C import (LRM 35) into the reserved slot. There is no IR body:
    // the backend emits an external C declaration keyed on the linkage name and
    // marshals each scalar argument at the call site (lower_dpi_call). PoC scope:
    // import functions, `input` arguments, scalar-mapped types only — everything
    // else loud-fails with a TODO (see docs/design/dpi-c.md).
    void build_dpi_import(const SubroutineSymbol& sub, ir::FunctionId id) {
        if (sub.subroutineKind == SubroutineKind::Task) {
            // TODO: DPI import tasks (LRM 35.5.5) — can consume time via disable;
            // the native boundary is coroutine-shaped. Import functions only.
            fail("DPI import tasks are not supported");
        }
        // `context` (LRM 35.5.3) is accepted and lowered identically to a plain
        // import: its purpose is to let the C call exported SV functions (and
        // svScope APIs), which Clotho's export thunks already service against the
        // single flat design-state global — no scope tracking needed for a single
        // instance. (The svScope C API — svGetScope/svSetScope — is not provided;
        // C that calls it gets an unresolved-symbol error, the deferred piece.)

        // A DPI import has no body, so slang leaves returnValVar null even for a
        // non-void function; decide void-ness from the declared return type.
        ir::DpiCType ret_ct = ir::DpiCType::Void;
        ir::Ref      ret_ty = module_.pool.void_type;
        if (!sub.getReturnType().isVoid()) {
            const auto c = dpi_ctype(sub.getReturnType());
            if (!c.has_value() || *c == ir::DpiCType::BitVec || *c == ir::DpiCType::LogicVec) {
                // A DPI return must be a "small value" (LRM 35.5.5): slang already
                // rejects a packed-array return, so a vec here is defensive. string
                // / chandle returns are the deferred marshal.
                fail("DPI return type is not a supported scalar type (only "
                     "byte/shortint/int/longint/real/shortreal/bit/logic)");
            }
            ret_ct = *c;
            ret_ty = lower_type(sub.getReturnType());
        }

        std::vector<ir::Ref>      param_types;
        std::vector<ir::ArgDir>   arg_dirs;
        std::vector<ir::DpiCType> arg_cts;
        std::vector<ir::DpiCType> arg_elem_cts;
        for (const FormalArgumentSymbol* fa : sub.getArguments()) {
            if (fa->direction == slang::ast::ArgumentDirection::Ref) {
                // DPI-C has no `ref` formals (slang rejects DPIRefArg); guard
                // defensively in case a future slang change lets one through.
                fail("DPI ref arguments are not supported");
            }
            // Open array (LRM 35.5.6.2): an unsized `[]` formal arrives as an
            // svOpenArrayHandle. The element's own DpiCType is recorded separately;
            // the bounds/storage come from the actual at each call.
            if (const auto* oa = fa->getType().getCanonicalType().as_if<slang::ast::DPIOpenArrayType>()) {
                // input / output / inout all supported: the C reads (input/inout) and
                // writes (output/inout) elements through svGet/PutArrElem. The backend
                // marshals in before the call and back out after (or, for a named-
                // scalar zero-copy element, the C writes the design array directly).
                build_dpi_open_array_arg(*oa, to_arg_dir(fa->direction), param_types, arg_dirs, arg_cts, arg_elem_cts);
                continue;
            }
            const auto c = dpi_ctype(fa->getType());
            if (!c.has_value()) {
                // multi-dim open array / unpacked aggregate — deferred.
                fail("DPI argument type is not supported (scalar, packed vector, "
                     "chandle, string, 1-D open array only; not "
                     "multi-dim-open-array/unpacked)");
            }
            if (*c == ir::DpiCType::String && fa->direction != slang::ast::ArgumentDirection::In) {
                // TODO: output / inout string. The C writes an unbounded NUL-
                // terminated char* back and DPI gives no size contract, so there is
                // no safe fixed buffer — deferred (see docs/design/dpi-c.md).
                fail("DPI output/inout string arguments are not supported");
            }
            // input / output / inout: the direction drives the C ABI (by value vs
            // by pointer) in declare_dpi_import / lower_dpi_call. build_call_args
            // already makes the caller temp + CopyOutArg for a non-In direction.
            param_types.push_back(lower_type(fa->getType()));
            arg_dirs.push_back(to_arg_dir(fa->direction));
            arg_cts.push_back(*c);
            arg_elem_cts.push_back(ir::DpiCType::Void);
        }

        // The C linkage name is the import's c_identifier, or the SV name when
        // omitted (LRM 35.5.4). slang does not store it on the symbol — read it
        // off the syntax node.
        std::string cid(sub.name);
        if (const auto* syn = sub.getSyntax()) {
            if (const auto* d = syn->as_if<slang::syntax::DPIImportSyntax>()) {
                if (d->c_identifier) {
                    cid = std::string(d->c_identifier.valueText());
                }
            }
        }

        // Emit a trivial void Ret so the (never-lowered) Ir is well-formed for the
        // whole-function scans in the backend (nba shadow, ptr-arg signals).
        ir::Builder         b(module_.pool);
        const ir::SourceLoc el = to_source_loc(sub.location);
        b.ret_void(el);

        // Mirror param_types into local_types (formal k == Local k), the invariant
        // every whole-function analysis assumes (e.g. compute_may_z joins param_z
        // into local_z). The backend never materializes these — lower_function
        // early-returns for a DPI import — so they are phantom slots.
        std::vector<ir::Ref> local_types = param_types;

        module_.set_function(id,
                             ir::Function{ .name                = std::string(sub.name),
                                           .return_type         = ret_ty,
                                           .param_types         = std::move(param_types),
                                           .arg_dirs            = std::move(arg_dirs),
                                           .local_types         = std::move(local_types),
                                           .is_dpi              = true,
                                           .is_pure             = sub.flags.has(MethodFlags::Pure),
                                           .extern_name         = std::move(cid),
                                           .dpi_arg_ctypes      = std::move(arg_cts),
                                           .dpi_ret_ctype       = ret_ct,
                                           .dpi_arg_elem_ctypes = std::move(arg_elem_cts),
                                           .span                = span_of(sub),
                                           .ir                  = b.finish() });
    }

    // Classify a 1-D DPI open-array formal (LRM 35.5.6.2). Records DpiCType::OpenArray
    // in arg_cts and the element's own DpiCType in arg_elem_cts; param_types gets the
    // element's lowered type (a phantom slot — the backend reads the actual's array
    // type at each call, but the whole-function scans want a benign non-handle Ref).
    // 1-D, with a marshalable element (named scalar / packed bit / packed logic), in
    // any direction; everything else loud-fails.
    void build_dpi_open_array_arg(const slang::ast::DPIOpenArrayType& oa,
                                  ir::ArgDir                          dir,
                                  std::vector<ir::Ref>&               param_types,
                                  std::vector<ir::ArgDir>&            arg_dirs,
                                  std::vector<ir::DpiCType>&          arg_cts,
                                  std::vector<ir::DpiCType>&          arg_elem_cts) {
        const slang::ast::Type& elem = oa.elementType.getCanonicalType();
        if (elem.isUnpackedArray() || elem.getCanonicalType().as_if<slang::ast::DPIOpenArrayType>()) {
            // TODO: multi-dimensional open array (element itself an array). Deferred —
            // the descriptor + marshal are 1-D only.
            fail("DPI multi-dimensional open-array arguments are not supported");
        }
        const auto ec = dpi_ctype(elem);
        // V1 elements: the named integers (Byte/Shortint/Int/Longint — zero-copy,
        // Clotho's narrow element storage is already a contiguous C array) and packed
        // bit/logic vectors (marshalled via rt_dpi_pack_arr_*). Scalar bit/logic, real,
        // string, chandle elements are deferred (docs/design/dpi-c.md).
        const bool ok = ec.has_value() &&
                        (*ec == ir::DpiCType::Byte || *ec == ir::DpiCType::Shortint || *ec == ir::DpiCType::Int ||
                         *ec == ir::DpiCType::Longint || *ec == ir::DpiCType::BitVec || *ec == ir::DpiCType::LogicVec);
        if (!ok) {
            fail("DPI open-array element type is not supported (byte/shortint/int/"
                 "longint or packed bit/logic vector only)");
        }
        // Any element width is supported: <= 64 bits marshals through the
        // autovectorized C runtime (1 word for <= 32, 2 for 33..64), wider elements
        // through inline LLVM IR (native iW/i2W ops) at the call site.
        param_types.push_back(lower_type(elem));
        arg_dirs.push_back(dir);
        arg_cts.push_back(ir::DpiCType::OpenArray);
        arg_elem_cts.push_back(*ec);
    }

    // Collect `export "DPI-C"` directives (LRM 35.5): for each, force-lower the SV
    // function and record a DpiExport so the backend emits its C-callable thunk.
    // slang resolves the export -> subroutine binding and the c_identifier
    // (Compilation::getDPIExports). Scope: functions; input/output/inout scalar /
    // chandle / real / packed-vector args; input string args; scalar/chandle/real/
    // void return. Deferred (loud-fail): string return (returned-char* lifetime),
    // output/inout string, open-array/unpacked args, tasks. Public: called by
    // lower_compilation.
public:
    void collect_dpi_exports(const slang::ast::Compilation& comp) {
        for (const auto& ex : comp.getDPIExports()) {
            const SubroutineSymbol& sub = *ex.subroutine;
            if (sub.subroutineKind == SubroutineKind::Task) {
                // TODO: exported tasks — need the timing wheel + coroutine driving
                // from C (docs/design/dpi-c.md).
                fail("DPI export tasks are not supported");
            }
            ir::DpiCType ret_ct = ir::DpiCType::Void;
            if (!sub.getReturnType().isVoid()) {
                const auto c = dpi_ctype(sub.getReturnType());
                if (!c.has_value() || *c == ir::DpiCType::BitVec || *c == ir::DpiCType::LogicVec ||
                    *c == ir::DpiCType::String) {
                    // slang rejects a packed-array return; a string return is deferred
                    // (the returned char* would dangle past the thunk).
                    fail("DPI export return type is not supported "
                         "(scalar/chandle/real; string return is deferred)");
                }
                ret_ct = *c;
            }
            std::vector<ir::DpiCType> arg_cts;
            std::vector<ir::ArgDir>   arg_dirs;
            for (const FormalArgumentSymbol* fa : sub.getArguments()) {
                if (fa->direction == slang::ast::ArgumentDirection::Ref) {
                    fail("DPI export ref arguments are not supported");
                }
                const auto c = dpi_ctype(fa->getType());
                if (!c.has_value()) {
                    fail("DPI export argument type is not supported "
                         "(open-array / unpacked aggregate)");
                }
                if (*c == ir::DpiCType::String && fa->direction != slang::ast::ArgumentDirection::In) {
                    // TODO: output / inout string (unbounded C-written char*).
                    fail("DPI export output/inout string arguments are not supported");
                }
                arg_cts.push_back(*c);
                arg_dirs.push_back(to_arg_dir(fa->direction));
            }
            const ir::FunctionId id = function_id(sub); // force-lower the SV function
            module_.dpi_exports.push_back(
              ir::DpiExport{ id, std::string(ex.cIdentifier), std::move(arg_cts), std::move(arg_dirs), ret_ct });
        }
    }

private:
    // Point the delay / $time multipliers at `scope`'s effective timescale. A
    // `#5` written there means 5 of that scope's time units (LRM 3.14.2), so the
    // unit multiplier is unit/tick; a real delay first rounds to the scope's
    // precision, hence precision/tick. Both ratios are exact integers: the tick
    // is the design-wide GCD of every unit and of every precision that a real
    // delay rounds to (design_tick_fs / global_scope_tick_fs), and every
    // timescale value is a power of ten. Callers guard on tick_fs_ != 0; unitless
    // mode leaves both at 1 and scales nothing.
    void apply_time_scale(const Scope& scope) {
        const auto ts   = scope.getTimeScale();
        time_mul_       = ts ? tsv_to_fs(ts->base) / tick_fs_ : 1;
        prec_over_tick_ = ts ? tsv_to_fs(ts->precision) / tick_fs_ : 1;
    }

    ir::FunctionId function_id(const SubroutineSymbol& sub) {
        if (globals_ != nullptr && this != globals_ && is_global_subroutine(sub)) {
            const Scope* saved_scope = globals_->scope_;
            globals_->scope_         = sub.getParentScope();
            const ir::FunctionId id  = globals_->function_id(sub);
            globals_->scope_         = saved_scope;
            return id;
        }

        const auto cached = fnmap_.find(&sub);
        if (cached != fnmap_.end()) {
            return cached->second;
        }
        if (sub.flags.has(MethodFlags::DPIImport)) {
            const ir::FunctionId id = module_.reserve_function();
            fnmap_[&sub]            = id;
            build_dpi_import(sub, id);
            return id;
        }
        const bool is_task = sub.subroutineKind == SubroutineKind::Task;
        for (const FormalArgumentSymbol* fa : sub.getArguments()) {
            const auto dir = fa->direction;
            if (dir == slang::ast::ArgumentDirection::Ref) {
                // ref / const ref (LRM 13.5.2): the formal aliases the actual's live
                // storage through a passed pointer (see build_function / build_task
                // and the backend ref ABI). Supported for packed integral formals
                // (scalar / packed vector) and dynamic arrays (the handle pointer is
                // aliased directly).
                const auto& ct = fa->getType().getCanonicalType();
                if (!ct.isIntegral() && ct.as_if<slang::ast::DynamicArrayType>() == nullptr) {
                    // TODO: ref of unpacked array / struct / string / real — needs a
                    // handle pass or offset plumbing, not the packed-slot pointer ABI.
                    fail("ref arguments are only supported for packed integral types "
                         "and dynamic arrays");
                }
                continue;
            }
            if (dir != slang::ast::ArgumentDirection::In && fa->getType().getCanonicalType().isString()) {
                // TODO: output / inout string formals (the copy-out path passes
                // plane pointers, not string handles).
                fail("output/inout string arguments are not supported");
            }
        }

        const ir::FunctionId id = module_.reserve_function();
        fnmap_[&sub]            = id;
        // A delay written inside a subroutine is in the time units of the scope
        // that DECLARES it, not the one that calls it (LRM 3.14.2.3) -- and the
        // same for a $time read in its body. The body is lowered once and shared
        // by every call site (fnmap_ above), so this is not merely more correct
        // but the only self-consistent choice: scaled by the caller, at most one
        // caller could ever be right. Scope::getTimeScale walks out to the
        // enclosing module / package / compilation unit, so a class method picks
        // up its declaring unit's scale too.
        const uint64_t saved_mul  = time_mul_;
        const uint64_t saved_prec = prec_over_tick_;
        if (tick_fs_ != 0) {
            if (const Scope* decl = sub.getParentScope()) {
                apply_time_scale(*decl);
            }
        }
        if (is_task) {
            build_task(sub, id);
        } else {
            build_function(sub, id);
        }
        time_mul_       = saved_mul;
        prec_over_tick_ = saved_prec;

        return id;
    }

    // Map a slang argument direction to the IR direction.
    static ir::ArgDir to_arg_dir(slang::ast::ArgumentDirection dir) {
        switch (dir) {
            case slang::ast::ArgumentDirection::In:
                return ir::ArgDir::In;
            case slang::ast::ArgumentDirection::Out:
                return ir::ArgDir::Out;
            case slang::ast::ArgumentDirection::InOut:
                return ir::ArgDir::Inout;
            case slang::ast::ArgumentDirection::Ref:
                return ir::ArgDir::Ref;
            default:
                return ir::ArgDir::In;
        }
    }

    // Splice the implicit `this` handle of a class method (LRM 8.11) as frame Local
    // 0. Called at the start of build_function / build_task before the real formals,
    // so `this` occupies Local 0 and every real formal / return var shifts up. A
    // free subroutine (thisVar == nullptr) is a no-op. `this` is an In pointer passed
    // by value (reference semantics): it must NOT take the aggregate copy-in, and
    // does not — a class handle is a scalar i64, routed through the scalar-arg ABI.
    void splice_this(const SubroutineSymbol&  sub,
                     std::vector<ir::Ref>&    param_types,
                     std::vector<ir::ArgDir>& arg_dirs) {
        if (sub.thisVar == nullptr) {
            return;
        }
        const ir::Ref hty = lower_type(sub.thisVar->getType());
        param_types.push_back(hty);
        arg_dirs.push_back(ir::ArgDir::In);
        fn_ctx_->this_local = fn_local(*sub.thisVar);
        fn_ctx_->has_this   = true;
        fn_ctx_->this_class = hty;
    }

    // The lvalue of a class property `prop` reached through an object handle value
    // `handle_val` (the loaded i64 pointer bits of a class of type `class_ref`):
    // dereference the handle to the object body, then a MemberSelect on the
    // property's field index. Shared by member access (`obj.prop`) and a bare
    // property reference inside a method (rooted at `this`).
    //
    // `handle_span` locates the object expression itself when the source spells
    // one out. The backend's null-handle guard underlines it, so pointing at
    // `obj` rather than at the whole `obj.prop` is what makes the fatal name the
    // handle that was null. An implicit `this` has no such span; the diagnostic
    // then falls back to `l` (the property reference).
    ir::Index class_member_lvalue(ir::Index                 handle_val,
                                  const slang::ast::Symbol& prop,
                                  ir::Ref                   class_ref,
                                  ir::Builder&              b,
                                  ir::SourceLoc             l,
                                  ir::SourceSpan            handle_span = {}) {
        const ir::Index body = b.handle_deref(handle_val, class_ref, handle_span.valid() ? handle_span.start : l);
        if (handle_span.end != ir::SourceLoc{ 0 }) {
            b.set_end(body, handle_span.end);
        }
        return b.member_select(body, class_prop_index_.at(&prop), class_ref, l);
    }

    // Lower one task body into the reserved slot. Like build_function, but the task
    // is void and becomes a coroutine: the backend emits the parameter copy-in /
    // copy-out (output / inout pass by pointer) and the completion handshake, so
    // here we only allocate a frame Local per formal (index k == formal position)
    // and lower the body. Every path ends in a void Ret, which the backend turns
    // into the copy-out + caller-resume epilogue.
    void build_task(const SubroutineSymbol& sub, ir::FunctionId id) {
        FnCtx ctx;
        ctx.name_prefix = std::string(sub.name) + ".";
        ctx.is_task     = true;
        FnCtx* saved    = fn_ctx_;
        fn_ctx_         = &ctx;
        std::vector<std::string_view> saved_blocks;
        saved_blocks.swap(named_blocks_);
        ir::Builder             b(module_.pool);
        std::vector<ir::Ref>    param_types;
        std::vector<ir::ArgDir> arg_dirs;

        // A class method (LRM 8.11): splice the implicit `this` handle as formal 0,
        // before the real formals, so they (and the return var) keep formal k ==
        // Local k with `this` at Local 0.
        splice_this(sub, param_types, arg_dirs);

        // Allocate the formals' frame Locals first so formal k maps to Local k (the
        // backend's prologue / epilogue rely on this). No Arg copy is emitted: the
        // backend copies parameters in (and output / inout back out) per direction.
        for (const FormalArgumentSymbol* fa : sub.getArguments()) {
            param_types.push_back(lower_type(fa->getType()));
            arg_dirs.push_back(to_arg_dir(fa->direction));
            fn_local(*fa);
        }

        lower_stmt(sub.getBody(), b);

        // Fall-through return: the void Ret drives the backend's copy-out epilogue.
        const ir::SourceLoc el = to_source_loc(sub.location);
        b.ret_void(el);

        module_.set_function(id,
                             ir::Function{ .name        = std::string(sub.name),
                                           .return_type = module_.pool.void_type,
                                           .param_types = std::move(param_types),
                                           .arg_dirs    = std::move(arg_dirs),
                                           .local_types = std::move(ctx.local_types),
                                           .is_task     = true,
                                           .span        = span_of(sub),
                                           .ir          = b.finish() });
        named_blocks_.swap(saved_blocks);
        fn_ctx_ = saved;
    }

    // Lower one `fork` child statement (LRM 9.3.2) into a synthetic argument-less
    // fork-child task: a coroutine spawned at the fork, whose completion decrements
    // the shared join record. Mirrors build_task, but takes a bare Statement (no
    // formals) and runs in the *parent's* scope context (scope_ / prefix_ /
    // time_mul_ unchanged) so the child's references to parent variables resolve to
    // the parent's signals, while the child's own declared locals get per-spawn
    // frame slots (value_lvalue: localmap first, then signal_of). Returns the
    // reserved FunctionId.
    ir::FunctionId build_fork_child(const Statement& body) {
        const ir::FunctionId id = module_.reserve_function();

        FnCtx ctx;
        ctx.name_prefix = "fork.child.";
        ctx.is_task     = true;
        FnCtx* saved    = fn_ctx_;
        fn_ctx_         = &ctx;
        std::vector<std::string_view> saved_blocks;
        saved_blocks.swap(named_blocks_);

        ir::Builder b(module_.pool);
        lower_stmt(body, b);
        const ir::SourceLoc el = loc(body);
        b.ret_void(el);

        module_.set_function(id,
                             ir::Function{ .name          = "fork.child",
                                           .return_type   = module_.pool.void_type,
                                           .param_types   = {},
                                           .arg_dirs      = {},
                                           .local_types   = std::move(ctx.local_types),
                                           .is_task       = true,
                                           .is_fork_child = true,
                                           .ir            = b.finish() });
        named_blocks_.swap(saved_blocks);
        fn_ctx_ = saved;
        return id;
    }

    // Lower a `$strobe` argument list (LRM 21.2.2) into a synthetic zero-formal
    // deferred-print task: same shape as build_fork_child (a fresh, empty
    // FnCtx; runs in the *parent's* scope context — scope_ / prefix_ /
    // time_mul_ unchanged — so a reference to the caller's own module signals
    // still resolves), but the body is a $display built from `args`, not a
    // statement. The fresh, never-populated localmap is what makes this safe
    // without a separate eligibility check: any argument referencing the
    // caller's own automatic local, formal, or `this` misses that lookup
    // (value_lvalue) and falls through to signal_of, which fails loudly on a
    // symbol never registered as a persistent signal — storage the deferred
    // body, resumed after the caller's own activation may have ended, cannot
    // reach anyway. Returns the reserved FunctionId; the call site pends it.
    // Synthesize the deferred-print body task for $strobe / $fstrobe / $monitor /
    // $fmonitor. The task is zero-formal: it evaluates the argument list at the
    // Postponed region and prints it. `fd_arg` (for $f* forms) makes args[0] the
    // destination descriptor and args[1..] the message; `monitor` routes the print
    // through the change-detecting monitor emit (else a plain display/fdisplay).
    ir::FunctionId build_deferred_body(std::span<const Expression* const> args,
                                       char                               default_conv,
                                       ir::SourceLoc                      l,
                                       bool                               fd_arg,
                                       bool                               monitor) {
        const ir::FunctionId id = module_.reserve_function();

        FnCtx ctx;
        ctx.name_prefix = monitor ? "monitor." : "strobe.";
        ctx.is_task     = true;
        FnCtx* saved    = fn_ctx_;
        fn_ctx_         = &ctx;
        std::vector<std::string_view> saved_blocks;
        saved_blocks.swap(named_blocks_);

        ir::Builder b(module_.pool);
        // $display / $strobe target the standard-output MCD (descriptor 1); the $f*
        // forms carry an explicit descriptor as the first argument.
        ir::Index desc = b.constant(svint_to_ref(slang::SVInt(32, 1, true), make_int_type(32, false, true)), l);
        if (fd_arg) {
            if (args.empty()) {
                fail("$fstrobe / $fmonitor requires a file-descriptor argument");
            }
            desc = lower_expr(*args[0], b);
            args = args.subspan(1);
        }
        std::string            fmt;
        std::vector<ir::Index> fargs;
        build_format(args, fmt, fargs, b, default_conv);
        if (monitor) {
            b.monitor_emit(desc, fmt, fargs, l);
        } else if (fd_arg) {
            b.fdisplay(desc, fmt, /*newline=*/true, fargs, l);
        } else {
            b.display(fmt, /*newline=*/true, fargs, l);
        }
        b.ret_void(l);

        module_.set_function(id,
                             ir::Function{ .name        = monitor ? "monitor" : "strobe",
                                           .return_type = module_.pool.void_type,
                                           .param_types = {},
                                           .arg_dirs    = {},
                                           .local_types = std::move(ctx.local_types),
                                           .is_task     = true,
                                           .ir          = b.finish() });
        named_blocks_.swap(saved_blocks);
        fn_ctx_ = saved;
        return id;
    }

    // The return variable's lvalue: the per-call frame Local (fresh each call).
    ir::Index ret_var_ref(FnCtx& ctx, ir::SourceLoc l, ir::Builder& b) {
        return b.local(ctx.ret_local, ctx.ret_type, l);
    }

    // Lower one function body into the reserved slot. (Ir has no default ctor and
    // is not assignable, so every field is built locally and the Function is
    // constructed once, at the end.)
    void build_function(const SubroutineSymbol& sub, ir::FunctionId id) {
        const bool    is_void     = sub.returnValVar == nullptr;
        const ir::Ref return_type = is_void ? module_.pool.void_type : lower_type(sub.returnValVar->getType());

        FnCtx ctx;
        ctx.name_prefix = std::string(sub.name) + ".";
        FnCtx* saved    = fn_ctx_;
        fn_ctx_         = &ctx;
        std::vector<std::string_view> saved_blocks;
        saved_blocks.swap(named_blocks_);
        ir::Builder             b(module_.pool);
        std::vector<ir::Ref>    param_types;
        std::vector<ir::ArgDir> arg_dirs;

        // A class method (LRM 8.11): splice the implicit `this` handle as formal 0.
        splice_this(sub, param_types, arg_dirs);

        // Allocate a frame Local per formal (formal k == Local k), like build_task.
        // The backend copies parameters into these Locals at entry (emit_copyin) and
        // copies output / inout formals back at each return (emit_copyout); a ref
        // formal's Local is redirected to the passed actual pointer. No IR-level Arg
        // copy is emitted for any direction. An aggregate formal is passed by pointer
        // and copied into its Local by the backend's aggregate copy-in.
        for (const FormalArgumentSymbol* fa : sub.getArguments()) {
            if (is_agg_abi_type(fa->getType()) && fa->direction != slang::ast::ArgumentDirection::Ref) {
                // An aggregate output / inout formal (LRM 13.5): the backend copies
                // the frame Local back through the passed pointer at each return. A
                // struct-bearing actual passes its own storage pointer directly; a
                // plain array actual passes a canonical caller temp that
                // build_call_args copies back into the actual after the call.
                if (!is_trivially_copyable(lower_type(fa->getType()))) {
                    // TODO: by-value copy of a string-containing aggregate (needs a
                    // per-leaf deep copy of the storage, not a memcpy).
                    fail("by-value pass of a string-containing aggregate is not supported");
                }
            }
            param_types.push_back(lower_type(fa->getType()));
            arg_dirs.push_back(to_arg_dir(fa->direction));
            fn_local(*fa);
        }

        if (!is_void) {
            if (is_agg_abi_type(sub.returnValVar->getType()) && !is_trivially_copyable(return_type)) {
                // TODO: by-value return of a string-containing aggregate / array.
                fail("by-value return of a string-containing aggregate is not supported");
            }
            ctx.has_ret_local = true;
            ctx.ret_type      = return_type;
            // The implicit return variable is fresh per call even for a static
            // (non-automatic) function: an unassigned return path yields X (LRM
            // 13.4.2 makes a static function's *named* locals persist, but iverilog
            // resets the function-name return variable each call -- a scalar
            // returns X, a handle returns an empty container). A frame Local gets
            // exactly that (init_frame X-fills scalars / empties handles per call);
            // persisting it would leak the prior call's value on the unwritten path.
            ctx.ret_local = fn_local(*sub.returnValVar);
        }

        // A constructor constructs its base part first (LRM 8.15), before the body:
        // implicitly (no-arg), via `extends B(args)`, or via an explicit `super.new`
        // (all three surface through getBaseConstructorCall()). Emit it here, in the
        // constructor's own frame, where any base-arg that references a ctor formal
        // is in scope. slang requires super.new to be the first statement, so
        // entry-emission is order-equivalent; the body's super.new is a no-op.
        if (sub.flags.has(slang::ast::MethodFlags::Constructor) && sub.thisVar != nullptr) {
            const auto& clt = sub.thisVar->getType().getCanonicalType().as<slang::ast::ClassType>();
            if (clt.getBaseClass() != nullptr) {
                const ir::SourceLoc bl = to_source_loc(sub.location);
                const ir::Index     handle =
                  b.unary(ir::Inst::Tag::Load, b.local(fn_ctx_->this_local, fn_ctx_->this_class, bl), bl);
                emit_base_construction(clt, handle, b, bl);
            }
        }

        lower_stmt(sub.getBody(), b);

        // Fall-through return: yields the function variable (X if never assigned).
        // An aggregate result's Ret operand is its lvalue (the backend copies its
        // storage out through the trailing return out-param), not a loaded value.
        const ir::SourceLoc el = to_source_loc(sub.location);
        if (is_void) {
            b.ret_void(el);
        } else if (is_agg_abi_type(sub.returnValVar->getType())) {
            b.unary(ir::Inst::Tag::Ret, ret_var_ref(ctx, el, b), el);
        } else {
            // A dynamic-array/queue/assoc result is returned as its handle lvalue
            // (the backend deep-copies it out); mirrors the explicit-`return;` path
            // in lower_return. Without this a queue return lowers to Ret(Load(handle)),
            // an uninitialized-lvalue read that SIGSEGVs in emit_handle_assign.
            const ir::Index rv = ret_var_ref(ctx, el, b);
            b.unary(ir::Inst::Tag::Ret, is_handle_ref(ctx.ret_type) ? rv : b.unary(ir::Inst::Tag::Load, rv, el), el);
        }

        module_.set_function(id,
                             ir::Function{ .name        = std::string(sub.name),
                                           .return_type = return_type,
                                           .param_types = std::move(param_types),
                                           .arg_dirs    = std::move(arg_dirs),
                                           .local_types = std::move(ctx.local_types),
                                           .span        = span_of(sub),
                                           .ir          = b.finish() });
        named_blocks_.swap(saved_blocks);
        fn_ctx_ = saved;
    }

    // Lower a class `new` expression (LRM 8.7): allocate + power-on the object body
    // (ClassNew yields the handle), then run the constructor with the fresh handle
    // spliced as `this`. Yields the object handle (a 2-state 64-bit value). A
    // default (implicit) constructor with no initializers has no constructorCall
    // and only the power-on defaults apply.
    ir::Index lower_new_class(const slang::ast::NewClassExpression& nc, ir::Builder& b) {
        const ir::SourceLoc l = loc(nc);
        // super.new is handled at the constructor's entry (build_function) and
        // no-op'd as a statement, so it never reaches here as an rvalue.
        const auto& clt = nc.type->getCanonicalType().as<slang::ast::ClassType>();
        if (clt.isAbstract) {
            // An abstract class cannot be instantiated (LRM 8.21). slang already
            // rejects this; guard for defense in depth (CLAUDE.md).
            fail("cannot instantiate an abstract (virtual) class");
        }
        const ir::Ref   class_ref = lower_type(*nc.type);
        const ir::Index handle    = b.class_new(class_ref, l);
        // Non-static property default initializers run at construction, in
        // declaration order, BEFORE any constructor body (LRM 8.8). slang attaches
        // them to the property (not the constructor body); apply the whole
        // inheritance chain's defaults here, base-first, up front. Constructor
        // bodies then run via emit_ctor_call.
        emit_class_property_inits(clt, handle, class_ref, b);
        const SubroutineSymbol*            ctor = nullptr;
        std::span<const Expression* const> actuals;
        if (const Expression* cc = nc.constructorCall()) {
            const CallExpression& call = cc->as<CallExpression>();
            ctor                       = std::get<0>(call.subroutine);
            actuals                    = call.arguments();
        }
        emit_ctor_call(clt, ctor, actuals, handle, b, l);
        return handle;
    }

    // Run class `clt`'s constructor `ctor` (may be null) against object `handle`
    // with the given actual argument expressions (LRM 8.7). A non-null ctor is
    // called directly; its OWN base construction is emitted at its entry (implicit)
    // or by its body's `super.new` — not here. A null ctor (the class declares no
    // `new`) still constructs the class's base, since a ctor-less class contributes
    // its base construction plus its property defaults (the latter already applied
    // at allocation). Mutually recursive with emit_base_construction.
    void emit_ctor_call(const slang::ast::ClassType&       clt,
                        const SubroutineSymbol*            ctor,
                        std::span<const Expression* const> actuals,
                        ir::Index                          handle,
                        ir::Builder&                       b,
                        ir::SourceLoc                      l) {
        if (ctor == nullptr) {
            // No constructor: only the base part needs constructing. A ctor-less
            // class cannot take constructor arguments.
            emit_base_construction(clt, handle, b, l);
            return;
        }
        const ir::FunctionId id      = function_id(*ctor); // splices `this` as formal 0
        const auto           formals = ctor->getArguments();
        if (formals.size() != actuals.size()) {
            fail("constructor argument count mismatch");
        }
        std::vector<CopyOutArg> outs;
        std::vector<ir::Index>  args = build_call_args(formals, actuals, outs, b, l);
        args.insert(args.begin(), handle);
        b.call(id, args, l); // the constructor is void
        emit_call_copyouts(outs, b, l);
    }

    // Construct the base-class part of an object during class `clt`'s construction
    // (LRM 8.15), for the IMPLICIT / `extends B(args)` cases — an explicit
    // `super.new` handles itself via the statement path. Runs the base constructor
    // against the same `handle`. Emitted either at a constructor's entry (where an
    // `extends`-arg referencing a ctor formal is in scope) or from emit_ctor_call
    // when recursing through a ctor-less class (whose base args are context-free).
    void emit_base_construction(const slang::ast::ClassType& clt, ir::Index handle, ir::Builder& b, ir::SourceLoc l) {
        const slang::ast::Type* base = clt.getBaseClass();
        if (base == nullptr) {
            return;
        }
        const auto&       base_clt  = base->getCanonicalType().as<slang::ast::ClassType>();
        const Expression* base_call = clt.getBaseConstructorCall();
        // Both an explicit `super.new(args)` (a NewClassExpression) and an
        // `extends B(args)` clause (a CallExpression) carry the base constructor +
        // actual args; extract the underlying call uniformly. The args may
        // reference this constructor's formals (in scope at its entry).
        if (base_call != nullptr) {
            const CallExpression* cc = nullptr;
            if (base_call->kind == ExpressionKind::NewClass) {
                if (const Expression* inner = base_call->as<slang::ast::NewClassExpression>().constructorCall()) {
                    cc = &inner->as<CallExpression>();
                }
            } else if (base_call->kind == ExpressionKind::Call) {
                cc = &base_call->as<CallExpression>();
            }
            if (cc != nullptr) {
                emit_ctor_call(base_clt, std::get<0>(cc->subroutine), cc->arguments(), handle, b, l);
                return;
            }
            // `super.new()` to a ctor-less base: fall through to no-arg construction.
        }
        // Implicit no-arg base construction (base's own defaults applied already).
        emit_ctor_call(base_clt, base_clt.getConstructor(), {}, handle, b, l);
    }

    // Apply a class's non-static property default initializers to a freshly-new'd
    // object `handle` (LRM 8.8): a store per property that has an initializer, in
    // declaration order. Lowered in the enclosing context (the `new` site), so an
    // initializer that references `this` or another property fails loudly via
    // signal_of — a documented V1 gap (most initializers are constants / params).
    void emit_class_property_inits(const slang::ast::ClassType& clt,
                                   ir::Index                    handle,
                                   ir::Ref                      class_ref,
                                   ir::Builder&                 b) {
        // Base-class defaults first (LRM 8.8 / 8.13 declaration order runs the base
        // part before the derived part). `class_ref` stays the *derived* (allocated)
        // type so class_member_lvalue derefs the full body; an inherited property's
        // prefix index (class_prop_index_) then addresses the right slot.
        if (const slang::ast::Type* base = clt.getBaseClass()) {
            emit_class_property_inits(base->getCanonicalType().as<slang::ast::ClassType>(), handle, class_ref, b);
        }
        for (const auto& prop : clt.membersOfType<slang::ast::ClassPropertySymbol>()) {
            // A static property is not per-object: it has one shared slot,
            // initialized once at time zero in PreInit (declare_static_prop), not on
            // every `new`.
            if (prop.lifetime == slang::ast::VariableLifetime::Static) {
                continue;
            }
            const Expression* init = prop.getInitializer();
            if (init == nullptr) {
                continue;
            }
            const ir::SourceLoc il = loc(*init);
            const ir::Index     lv = class_member_lvalue(handle, prop, class_ref, b, il);
            if (prop.getType().getCanonicalType().isString()) {
                b.binary(ir::Inst::Tag::Store, lv, lower_expr(*init, b), il);
            } else {
                b.binary(ir::Inst::Tag::Store,
                         lv,
                         coerce(lower_expr(*init, b), *init->type, lower_type(prop.getType()), b, il),
                         il);
            }
        }
    }

    // Lower a user function call: the actuals (resized to the parameter types)
    // become a `call`. Returns the result value, or nullopt for a void function.
    std::optional<ir::Index> lower_user_call(const CallExpression& call, ir::Builder& b) {
        if (call.subroutine.index() != 0) {
            fail("system call used where a user subroutine was expected");
        }
        const SubroutineSymbol& sub = *std::get<0>(call.subroutine);
        // A class method (LRM 8.11): resolve the `this` object handle, spliced as
        // arg 0 (the callee splices it as formal 0). An explicit receiver
        // (`obj.method()`) is call.thisClass(); a bare in-method call uses `this`.
        const std::optional<ir::Index> this_val = resolve_method_this(call, sub, b);
        if (sub.subroutineKind == SubroutineKind::Task) {
            // A task is a statement, never a value; it blocks the caller until done.
            lower_task_call(call, sub, b, this_val);
            return std::nullopt;
        }
        const bool is_virtual = this_val && is_user_virtual(sub) && !is_super_call(call);
        // Resolve (and lazily lower) a direct callee up front — this also surfaces
        // formal-side guards (e.g. ref-arg restrictions) before arg marshaling. A
        // virtual call instead sources its callee from the vtable below, never
        // function_id(sub), which would lower slang's degenerate pure subroutine.
        const ir::FunctionId direct_id = is_virtual ? ir::FunctionId{} : function_id(sub);

        const auto formals = sub.getArguments();
        const auto actuals = call.arguments();
        if (formals.size() != actuals.size()) {
            fail("function argument count mismatch");
        }
        const ir::SourceLoc     l = loc(call);
        std::vector<CopyOutArg> outs;
        std::vector<ir::Index>  args = build_call_args(formals, actuals, outs, b, l);
        if (this_val) {
            args.insert(args.begin(), *this_val);
        }
        // A virtual method invoked through an object handle dispatches dynamically
        // (LRM 8.20), except a `super.method()` call, which binds statically to the
        // base method. The receiver's static class type selects the vtable layout.
        ir::Index c;
        if (is_virtual) {
            // Receiver's static class type selects the vtable layout: an explicit
            // receiver (`obj.f()`) is call.thisClass(); a bare in-method call (`f()`)
            // dispatches through the enclosing method's own `this`.
            const ir::Ref recv =
              call.thisClass() != nullptr ? lower_type(*call.thisClass()->type) : fn_ctx_->this_class;
            c = b.call_virtual(virtual_sig_id(sub), virtual_slot_of(sub), recv, args, l);
        } else {
            c = b.call(direct_id, args, l);
        }
        // Output / inout formals copy back to their actuals after the call (a
        // function is zero-time, so this is the same instant as the call).
        emit_call_copyouts(outs, b, l);

        // A DPI import has no returnValVar even when non-void, so key the result
        // on the declared return type (void == no value). Uses the slang type, not
        // the lowered Function record, which is not yet set during a recursive
        // call (build_function sets the slot only after lowering its body).
        return sub.getReturnType().isVoid() ? std::nullopt : std::optional<ir::Index>(c);
    }

    // Lower a task enable (LRM 13.3). The backend drives the task coroutine and
    // blocks the caller until it completes. Argument passing (13.5) is shared with
    // function calls: build_call_args prepares each operand and records output /
    // inout copy-backs, emit_call_copyouts applies them after the call.
    void lower_task_call(const CallExpression&    call,
                         const SubroutineSymbol&  sub,
                         ir::Builder&             b,
                         std::optional<ir::Index> this_val = std::nullopt) {
        // A virtual task invoked through a handle dispatches dynamically (LRM 8.20),
        // like a virtual function but over the task (coroutine) ABI. A pure virtual
        // task is guarded (compute_vtable), so a virtual-task callee always has a
        // concrete signature — function_id(sub) is only skipped to mirror the
        // function path's vtable sourcing.
        const bool           is_virtual = this_val && is_user_virtual(sub) && !is_super_call(call);
        const ir::FunctionId id         = is_virtual ? ir::FunctionId{} : function_id(sub);
        const auto           formals    = sub.getArguments();
        const auto           actuals    = call.arguments();
        if (formals.size() != actuals.size()) {
            fail("task argument count mismatch");
        }
        for (const FormalArgumentSymbol* fa : formals) {
            if (is_agg_abi_ref(lower_type(fa->getType()))) {
                // TODO: aggregate / whole-array task argument (by-pointer copy-in,
                // plus copy-out for output / inout). The task coroutine ABI does not
                // yet marshal aggregates by pointer; only functions do (declare_task
                // has no aggregate param shape), so guard loud to avoid a silent
                // ABI mismatch.
                fail("unpacked struct / whole-array task argument is not supported");
            }
        }
        const ir::SourceLoc     l = loc(call);
        std::vector<CopyOutArg> outs;
        std::vector<ir::Index>  args = build_call_args(formals, actuals, outs, b, l);
        if (this_val) {
            args.insert(args.begin(), *this_val);
        }
        if (is_virtual) {
            const ir::Ref recv =
              call.thisClass() != nullptr ? lower_type(*call.thisClass()->type) : fn_ctx_->this_class;
            b.task_call_virtual(virtual_sig_id(sub), virtual_slot_of(sub), recv, args, l);
        } else {
            b.task_call(id, args, l);
        }
        emit_call_copyouts(outs, b, l);
    }

    // Resolve the `this` object handle for a possible method call (LRM 8.11). An
    // explicit receiver (`obj.method()`) is call.thisClass(); a bare in-method call
    // (`method()`) uses the enclosing method's `this` Local. Returns nullopt for a
    // free subroutine (no thisVar).
    std::optional<ir::Index> resolve_method_this(const CallExpression&   call,
                                                 const SubroutineSymbol& sub,
                                                 ir::Builder&            b) {
        if (call.thisClass() != nullptr) {
            return lower_expr(*call.thisClass(), b);
        }
        // A bare in-method call to an instance method uses the enclosing `this`. A
        // pure virtual has a null thisVar (slang's degenerate rep) yet is still an
        // instance method, so a virtual callee also takes this path (a free function
        // has neither a thisVar nor virtualness).
        if (sub.thisVar == nullptr && !is_user_virtual(sub)) {
            return std::nullopt;
        }
        if (fn_ctx_ == nullptr || !fn_ctx_->has_this) {
            fail("class method call without an object handle is not supported");
        }
        const ir::SourceLoc l = loc(call);
        return b.unary(ir::Inst::Tag::Load, b.local(fn_ctx_->this_local, fn_ctx_->this_class, l), l);
    }

    // One output / inout argument's copy-back record: the caller temp holding the
    // formal's value, the actual lvalue to write at completion, and the types to
    // coerce across (formal -> actual).
    struct CopyOutArg {
        ir::Index               temp;
        const Expression*       actual;
        ir::Ref                 actual_ty;
        const slang::ast::Type* formal_ty;
        // A whole-array output / inout formal passed via a canonical temp: the
        // copy-back is a layout-converting element-wise emit_agg_copy (temp ->
        // actual), not a scalar plane store. `agg_ty` is the temp's aggregate type.
        bool    is_agg = false;
        ir::Ref agg_ty = ir::Ref::Invalid;
    };

    // Build the call-argument operands for a user function / task (LRM 13.5): an
    // input passes a value resized to the formal; a ref passes the actual's lvalue;
    // an output / inout uses a fresh caller temp (copied in from the actual for
    // inout) the backend passes by pointer. Each output / inout is recorded in
    // `outs` for copy-out after the call. Shared by function and task calls — the
    // copy-in / copy-out semantics are identical and delicate to correctness.
    std::vector<ir::Index> build_call_args(std::span<const FormalArgumentSymbol* const> formals,
                                           std::span<const Expression* const>           actuals,
                                           std::vector<CopyOutArg>&                     outs,
                                           ir::Builder&                                 b,
                                           ir::SourceLoc                                l) {
        std::vector<ir::Index> args;
        args.reserve(formals.size());
        for (size_t i = 0; i < formals.size(); ++i) {
            const auto dir = formals[i]->direction;
            // A DPI open-array formal (LRM 35.5.6.2): pass the actual array's lvalue
            // leaf. The backend builds the svOpenArray descriptor from the actual's
            // array type at the call site. lower_type would fail on DPIOpenArrayType,
            // so intercept before it. Input-only (guarded in build_dpi_open_array_arg).
            if (formals[i]->getType().getCanonicalType().as_if<slang::ast::DPIOpenArrayType>()) {
                const Expression* actual = actuals[i];
                if (actual->kind == ExpressionKind::Assignment) {
                    actual = &actual->as<AssignmentExpression>().left();
                }
                args.push_back(lower_lvalue(unwrap_conversion(*actual), b));
                continue;
            }
            const ir::Ref pty = lower_type(formals[i]->getType());
            if (contains_struct_ref(pty)) {
                // A struct-bearing aggregate actual passes by pointer (its lvalue);
                // its storage is already the canonical aggregate mirror, so the same
                // pointer serves an In copy-in and an output / inout copy-out (the
                // callee writes the frame Local back through it at return — no
                // caller temp or CopyOutArg). slang wraps an output / inout actual
                // in an AssignmentExpression; unwrap to the bound lvalue.
                if (!is_trivially_copyable(pty)) {
                    fail("by-value pass of a string-containing aggregate is not supported");
                }
                const Expression* actual = actuals[i];
                if (actual->kind == ExpressionKind::Assignment) {
                    actual = &actual->as<AssignmentExpression>().left();
                }
                const Expression& src = unwrap_conversion(*actual);
                if (!is_struct_lvalue_shape(src)) {
                    // TODO: a `'{...}` / call aggregate actual — materialize a temp.
                    fail("aggregate argument must be a variable");
                }
                args.push_back(lower_lvalue(src, b));
                continue;
            }
            if (is_agg_abi_ref(pty)) {
                // A plain (flat-stored) fixed unpacked array actual. A flat module
                // array may be may-z-narrowed (z-elided) smaller than the callee's
                // canonical aggregate formal, so materialize a canonical aggregate
                // temp and pass it by pointer: copy the actual into it element-wise
                // (layout-converting) for In / Inout, and copy the callee-written
                // temp back into the actual after the call for Out / Inout.
                if (!is_trivially_copyable(pty)) {
                    fail("by-value pass of a string- or handle-element array is not supported");
                }
                const Expression* actual = actuals[i];
                if (actual->kind == ExpressionKind::Assignment) {
                    actual = &actual->as<AssignmentExpression>().left();
                }
                const Expression& src = unwrap_conversion(*actual);
                const bool        array_lvalue =
                  is_struct_lvalue_shape(src) || (src.kind == ExpressionKind::RangeSelect && is_unpacked_array(src));
                if (!array_lvalue) {
                    // TODO: a `'{...}` / call array actual — build the temp from the
                    // pattern / call result directly.
                    fail("whole-array argument must be a variable or slice");
                }
                const ir::Index temp = make_canonical_agg_temp(pty, b, l);
                if (dir != slang::ast::ArgumentDirection::Out) {
                    // An indexed slice fills the temp position-wise (it has no
                    // anchored lvalue to copy from); anything else copies whole.
                    if (is_indexed_array_slice(src)) {
                        emit_indexed_slice_copy(src.as<RangeSelectExpression>(), temp,
                                                /*into_slice=*/false, ir::Inst::Tag::Store, b, l);
                    } else {
                        emit_agg_copy(temp, lower_lvalue(src, b), pty, ir::Inst::Tag::Store, b, l);
                    }
                }
                if (dir != slang::ast::ArgumentDirection::In) {
                    outs.push_back(CopyOutArg{ temp, &src, pty, actual->type, /*is_agg=*/true, pty });
                }
                args.push_back(temp);
                continue;
            }
            // A dynamic-array actual passes one handle lvalue for every direction:
            // the callee deep-copies it in (input / inout), copies its frame handle
            // back out (output / inout), or aliases it (ref). No caller temp — the
            // actual is always a whole handle. slang wraps an output / inout actual
            // in an AssignmentExpression; unwrap to the bound lvalue.
            if (is_handle_ref(pty)) {
                const Expression* actual = actuals[i];
                if (actual->kind == ExpressionKind::Assignment) {
                    actual = &actual->as<AssignmentExpression>().left();
                }
                args.push_back(lower_lvalue(*actual, b));
                continue;
            }
            if (dir == slang::ast::ArgumentDirection::Ref) {
                args.push_back(lower_ref_actual(*actuals[i], b));
                continue;
            }
            if (dir == slang::ast::ArgumentDirection::In) {
                // A string actual passes as-is (no width to resize to); the callee's
                // copy-in gives value semantics.
                args.push_back(is_string_ref(pty) ? lower_expr(*actuals[i], b)
                                                  : coerce(lower_expr(*actuals[i], b), *actuals[i]->type, pty, b, l));
                continue;
            }
            // slang models an output / inout actual as an AssignmentExpression whose
            // left side is the caller lvalue; unwrap it to the bound expression.
            const Expression* actual = actuals[i];
            if (actual->kind == ExpressionKind::Assignment) {
                actual = &actual->as<AssignmentExpression>().left();
            }
            const ir::Index temp = make_arg_temp(pty, b, l);
            if (dir == slang::ast::ArgumentDirection::InOut) {
                // Copy-in: temp = (parameter type) actual.
                b.binary(ir::Inst::Tag::Store, temp, coerce(lower_expr(*actual, b), *actual->type, pty, b, l), l);
            }
            args.push_back(temp);
            outs.push_back(CopyOutArg{ temp, actual, lower_type(*actual->type), &formals[i]->getType() });
        }
        return args;
    }

    // Copy each output / inout temp back to its actual after the call: actual =
    // (actual type) temp. Reuses the normal store path so width conversion and
    // complex actual lvalues (bit / part selects) work.
    void emit_call_copyouts(const std::vector<CopyOutArg>& outs, ir::Builder& b, ir::SourceLoc l) {
        for (const CopyOutArg& oc : outs) {
            if (oc.is_agg && is_indexed_array_slice(*oc.actual)) {
                // An indexed-slice output / inout actual: write the callee-written
                // temp back position-wise, since the actual has no anchored lvalue.
                // An out-of-range position drops its write (LRM 7.4.5).
                emit_indexed_slice_copy(oc.actual->as<RangeSelectExpression>(), oc.temp,
                                        /*into_slice=*/true, ir::Inst::Tag::Store, b, l);
                continue;
            }
            const ir::Index dst = lower_lvalue(*oc.actual, b);
            if (oc.is_agg) {
                // A whole-array output / inout: copy the callee-written temp back
                // into the actual element-wise (layout-converting), the reverse of
                // the copy-in above.
                emit_agg_copy(dst, oc.temp, oc.agg_ty, ir::Inst::Tag::Store, b, l);
                continue;
            }
            const ir::Index tv = b.unary(ir::Inst::Tag::Load, oc.temp, l);
            b.binary(ir::Inst::Tag::Store, dst, coerce(tv, *oc.formal_ty, oc.actual_ty, b, l), l);
        }
    }

    // A legal ref actual (LRM 13.5.2) Clotho supports: a whole variable, or a whole
    // element of an unpacked array (`arr[i]`, possibly nested). Each is one complete
    // `{ i(2W), iW }` slot, so the backend passes its slot pointer. slang already
    // rejects a packed bit/part-select as a ref actual ("only variables, class
    // properties, and members of unpacked structs and arrays are allowed"); an
    // unpacked-struct member needs struct support, still unimplemented.
    bool is_whole_ref_actual(const Expression& a) {
        switch (a.kind) {
            case ExpressionKind::NamedValue:
            case ExpressionKind::HierarchicalValue:
                return true;
            case ExpressionKind::ElementSelect: {
                // Only an unpacked-array element is a whole slot; a select of a
                // packed value is a bit/part-select (a partial ref, unsupported).
                const auto& es = a.as<ElementSelectExpression>();
                return is_unpacked_array(es.value()) && is_whole_ref_actual(es.value());
            }
            default:
                return false;
        }
    }

    // Lower a ref actual (LRM 13.5.2) to its lvalue leaf: the backend passes one
    // pointer to the actual's slot (a scalar's slot, or one array-element slot) and
    // the callee aliases it live.
    ir::Index lower_ref_actual(const Expression& actual, ir::Builder& b) {
        const Expression* a = &actual;
        // slang may wrap a ref actual in an AssignmentExpression (as for out/inout);
        // unwrap to the bound lvalue.
        if (a->kind == ExpressionKind::Assignment) {
            a = &a->as<AssignmentExpression>().left();
        }
        if (!is_whole_ref_actual(*a)) {
            // TODO: ref actual that is a packed bit/part-select or unpacked-struct
            // member (needs sub-slot offset plumbing / struct support).
            fail("ref argument actual must be a whole variable or unpacked-array element");
        }
        return lower_lvalue(*a, b);
    }

    // A fresh, anonymous storage cell for an output / inout call argument, returned
    // as an lvalue leaf. Inside a function / task caller it is a per-call frame
    // Local; in a process it is a module Signal (a process has no frame). The same
    // lvalue Index is reused for copy-in, the call operand, and copy-out.
    ir::Index make_arg_temp(ir::Ref type, ir::Builder& b, ir::SourceLoc l) {
        if (fn_ctx_ != nullptr) {
            const auto idx = static_cast<uint32_t>(fn_ctx_->local_types.size());
            fn_ctx_->local_types.push_back(type);
            return b.local(idx, type, l);
        }
        ir::SignalInfo info;
        info.name = prefix_ + "__taskarg" + std::to_string(task_temp_seq_++);
        info.type = type;
        info.dir  = ir::SignalInfo::Direction::Internal;
        return b.signal(register_signal(std::move(info)), l);
    }

    // A fresh canonical-aggregate array temp for a by-value whole-array actual: a
    // per-call frame Local inside a function / task (which build_frame_layout gives
    // canonical aggregate storage), or a force_agg module Signal in a process
    // (whose flat storage would otherwise be may-z-narrowed). Either way its layout
    // is memcpy-compatible with the callee's canonical aggregate formal.
    ir::Index make_canonical_agg_temp(ir::Ref type, ir::Builder& b, ir::SourceLoc l) {
        if (fn_ctx_ != nullptr) {
            const auto idx = static_cast<uint32_t>(fn_ctx_->local_types.size());
            fn_ctx_->local_types.push_back(type);
            return b.local(idx, type, l);
        }
        ir::SignalInfo info;
        info.name      = prefix_ + "__aggarg" + std::to_string(task_temp_seq_++);
        info.type      = type;
        info.dir       = ir::SignalInfo::Direction::Internal;
        info.force_agg = true;
        return b.signal(register_signal(std::move(info)), l);
    }

    ir::Module& module_;
    // Scope tree of the top instance this Lowerer walks, handed to the module in
    // lower_top. scope_stack_ tracks the path from the top to the instance
    // currently being lowered; register_signal records into its back().
    ir::InstanceScope               top_scope_;
    std::vector<ir::InstanceScope*> scope_stack_;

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
    // Continuous-driver coverage per net signal: the closed regions already
    // driven, checked for overlap by record_net_driver_region (NetRegion defined
    // in the net-driver-tracking section).
    ankerl::unordered_dense::map<uint32_t, std::vector<NetRegion>> net_driven_;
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
    // Net signals Classify found to have >= 2 overlapping continuous drivers, so
    // Emit routes every driver to a slot and emit_wire_resolvers folds them.
    ankerl::unordered_dense::set<uint32_t> resolved_nets_;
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
    ankerl::unordered_dense::map<uint32_t, ir::Inst::Tag> net_resolve_op_;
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
    // True when flattened paths omit the single top instance's name (the
    // single-top case); %m and $printtimescale re-prepend module_.name.
    bool top_elided_ = false;
    // True while lowering the members of a `program` instance (LRM 24), so an
    // `initial` inside one becomes a Reactive process. Saved/restored per
    // instance in lower_instance.
    bool in_program_ = false;
    // Names of the named begin blocks enclosing the statement currently being
    // lowered, outermost first; they extend the %m hierarchical name (LRM
    // §21.2.1.5). Saved/cleared around subroutine body lowering: a body is
    // built at its first call site, whose block nesting is not the body's.
    std::vector<std::string_view> named_blocks_;
    // Femtoseconds per wheel tick (design-wide smallest time unit); 0 == unitless.
    uint64_t tick_fs_ = 0;
    // $system shell-exec access tier (LRM §20.17.1). Off rejects $system at
    // compile time; Const requires a constant-folding command string; Full
    // allows a runtime-computed command. See lower_call / the $system branch.
    ir::SystemAccess allow_system_ = ir::SystemAccess::Off;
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
    // Monotonic counter naming hidden compiler temporaries backed by a module
    // signal (a synthesized event net, a force site, a gate input, and the loop
    // cells of a process, which has no frame to put them in) so their flattened
    // signal names stay unique.
    uint32_t temp_id_ = 0;
    // Subroutine -> its lowered FunctionId, so each function is lowered once and
    // shared across call sites (and a recursive call resolves its own id).
    // Package/$unit-scope subroutines never populate this map directly on a
    // per-top Lowerer — function_id delegates those to globals_ instead, so a
    // package function called from multiple top instances still gets exactly
    // one FunctionId and one copy of any static local's storage.
    ankerl::unordered_dense::map<const SubroutineSymbol*, ir::FunctionId> fnmap_;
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
    // Virtual dispatch (LRM 8.20/8.21). class_vslot_: a polymorphic class -> its
    // method NAME -> vtable slot map (inheriting the base's numbering, extended with
    // the class's own virtuals). Name-keyed so a pure virtual (a
    // MethodPrototypeSymbol) shares a slot with its concrete overrides. pure_stub_:
    // a pure prototype -> the FunctionId of its never-executed signature stub. Both
    // filled by compute_vtable / pure_stub_id.
    using VtableSlots = ankerl::unordered_dense::map<std::string_view, uint32_t>;
    ankerl::unordered_dense::map<const slang::ast::ClassType*, VtableSlots>                class_vslot_;
    ankerl::unordered_dense::map<const slang::ast::MethodPrototypeSymbol*, ir::FunctionId> pure_stub_;
    // The shared Lowerer that owns package/$unit-scope subroutine bodies (see
    // set_globals / function_id). Null on the shared Lowerer itself and on any
    // Lowerer built without one (e.g. tests that lower a single module with no
    // packages in play).
    Lowerer* globals_ = nullptr;
    // Inference verdicts for concurrent assertions (see set_inferred_clocks).
    // Null when nothing populated it.
    const InferredClockMap* inferred_clocks_ = nullptr;
    // The event control of the procedure currently being lowered, or null when it
    // has none. Set by lower_procedural_block; read by lower_concurrent_assertion
    // to resolve an inferred clock inside the instance being lowered.
    const TimingControl* proc_timing_ = nullptr;
    // The function currently being lowered, or null when lowering a process. Drives
    // local-vs-signal name resolution and `return` handling.
    FnCtx* fn_ctx_ = nullptr;
    // The LHS lvalue of the compound assignment currently being lowered, read by
    // the LValueReferenceExpression slang embeds in its rewritten RHS. Null
    // outside a compound assignment.
    std::optional<ir::Index> compound_lv_;
    // Monotonic counter naming anonymous output / inout task-argument temps created
    // in a process body (where temps are module signals, not frame locals).
    uint32_t task_temp_seq_ = 0;
    // Accumulates static variable declaration initializers (LRM 6.8) across the
    // whole instance hierarchy into one run-once pre-init process, finalized at the
    // end of the top instance. Lazily engaged: absent when no initializer exists.
    std::optional<ir::Builder> preinit_;
    // Live signal -> its Preponed shadow. LRM 16.5: assertion expressions read
    // sampled values, and what is sampled is the VARIABLE, not the expression.
    ankerl::unordered_dense::map<uint32_t, ir::Signal> sva_shadows_;
    // In creation order, so the sampling process copies them deterministically.
    std::vector<std::pair<ir::Signal, ir::Signal>> sva_shadow_pairs_;
    // Set while lowering one sampled assertion atom, so value_lvalue resolves
    // through sva_shadow_of. Scoped by SampledScope, never assigned bare.
    bool sva_sampled_ = false;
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
    // Set once any member was abandoned. The module is still returned -- it is
    // analysable, and that is what --emit=check wants -- but it is missing
    // behaviour, so it MUST NOT reach codegen. lower_compilation turns this into
    // LowerResult::ok == false, which is the gate.
    bool poisoned_ = false;
};

// Map slang's severity scale onto Clotho's. slang's Ignored never reaches here (an
// ignored diagnostic is not reported at all) and its Fatal collapses onto Error:
// Clotho has no "stop the world" tier, since a lowering guard that cannot continue
// throws instead.
Severity to_severity(slang::DiagnosticSeverity s) {
    switch (s) {
        case slang::DiagnosticSeverity::Ignored:
        case slang::DiagnosticSeverity::Note:
            return Severity::Note;
        case slang::DiagnosticSeverity::Warning:
            return Severity::Warning;
        case slang::DiagnosticSeverity::Error:
        case slang::DiagnosticSeverity::Fatal:
            return Severity::Error;
    }

    return Severity::Error;
}

// Normalize a slang diagnostic (and its note chain) into Clotho's shape. The
// caller attaches `rendered` — slang's own pretty text — separately, because that
// only exists once the engine has actually issued the item.
Diagnostic from_slang(const slang::DiagnosticEngine& engine, const slang::Diagnostic& d) {
    Diagnostic out;
    out.origin   = DiagnosticOrigin::Frontend;
    out.severity = to_severity(engine.getSeverity(d.code, d.location));
    out.code     = std::string(engine.getOptionName(d.code));
    out.message  = engine.formatMessage(d);
    // Prefer the primary highlighted range; fall back to a point at the reported
    // location for a diagnostic that carries no range.
    if (d.ranges.empty()) {
        const ir::SourceLoc at = to_source_loc(d.location);
        out.span               = ir::SourceSpan{ at, at };
    } else {
        out.span = to_source_span(d.ranges.front());
    }
    for (const slang::Diagnostic& note : d.notes) {
        Diagnostic n = from_slang(engine, note);
        // A note's own mapped severity is not meaningful — it is context for its
        // parent, so it always presents as a note.
        n.severity = Severity::Note;
        out.notes.push_back(std::move(n));
    }

    return out;
}

// Map slang's default severities onto Clotho's, in two clearly separate parts.
//
// THE FLOOR comes first and is not policy. Each promotion here exists because
// Clotho's own representation cannot express the alternative, so relaxing one
// would not produce a more permissive mode -- it would produce a miscompile that
// silently drops a driver, a declaration or a method body. No policy may move
// these, which is precisely why they are not reachable from the enum.
//
// THE POLICY follows, and holds only what genuinely differs by semantics. Today
// that is the inferred-latch / inferred-comb pair: legal and faithfully
// simulatable, so a warning under Sim, and the thing a synthesis run most wants
// to fail on. `AlwaysWithoutTimingControl` looks like it belongs there but does
// not -- downgrading it is Clotho's reading of LRM 9.2.2.1 (a deadlock, not an
// error) backed by lowering the construct faithfully, so it holds under every
// semantics.
//
// `policy` is passed rather than threaded from the CLI because there is one
// value: the selector arrives with the second one, and adding Synth is then an
// enumerator, an arm below, and one parameter -- not surgery on this function.
// `partial` says the compilation is known to be missing modules it instantiates,
// which makes one specific family of findings unsound; see below.
//
// NOT here, and deliberately: a width warning for an explicitly-sized literal
// whose declared width differs from the assignment target but whose VALUE still
// fits. `wire [2:0] foo = 4'b0000;` is silent in clotho and a WIDTHTRUNC in
// verilator. slang recomputes the right-hand width with constants sized to the
// minimum needed to represent them (ConversionExpression.cpp:729-737), so the
// 4-bit literal has an effective width of 1 and nothing fires. A precise check
// is available -- `IntegerLiteral::isDeclaredUnsized` separates `4'b0000` from
// the `logic [3:0] a = 1;` idiom slang's comment is protecting, and verilator
// stays quiet on the unsized form too -- and it was still declined: no
// information is lost by the conversion, and one fewer place where clotho and
// slang disagree about what the same source means is worth more than the
// finding. Revisit only with evidence of a real bug it would have caught.
void apply_severity_policy(slang::DiagnosticEngine& engine, DiagnosticPolicy policy, bool partial) {
    // ---- Invariant across policies: representation limits, one compliance
    // ---- reading, and one noise judgment. None of these vary by semantics. ----

    // LRM 6.5 / 10.3.2 both use normative "shall be an error" for a variable
    // driven by more than one continuous assignment, or by a mix of continuous
    // and procedural assignments -- slang defaults these to warnings. Clotho's
    // signal model has one driver per variable slot with no multi-driver
    // resolution, so keeping the default severity would mean one of the
    // conflicting drivers is silently dropped instead of the design rejected.
    engine.setSeverity(slang::diag::MixedVarAssigns, slang::DiagnosticSeverity::Error);
    engine.setSeverity(slang::diag::MultipleContAssigns, slang::DiagnosticSeverity::Error);
    // A name redeclared in the same scope: slang also defaults this to a warning
    // and silently keeps one declaration. Clotho's symbol table has no "last one
    // wins" rule, so promote rather than silently favoring whichever declaration
    // slang's lookup resolves to.
    engine.setSeverity(slang::diag::Redefinition, slang::DiagnosticSeverity::Error);
    engine.setSeverity(slang::diag::RedefinitionDifferentType, slang::DiagnosticSeverity::Error);
    // An out-of-block member declaration (extern method / prototype) whose
    // implementation is never found in the parent scope: slang defaults this to a
    // warning and elaborates the design without the body. Clotho would then lower
    // a call to a member with no lowered implementation.
    engine.setSeverity(slang::diag::MemberImplNotFound, slang::DiagnosticSeverity::Error);
    // slang rejects a timing-control-free `always` as a hard error, but LRM
    // 9.2.2.1 only describes it as a simulation deadlock, and Clotho lowers it
    // faithfully (see lower_procedural_block). A compliance decision, not a
    // preference, so it does not vary by policy.
    engine.setSeverity(slang::diag::AlwaysWithoutTimingControl, slang::DiagnosticSeverity::Warning);

    // The unused-parameter pair, silenced. CheckUnused is on for every run, and
    // on real parameterised RTL this one finding drowns the rest: measured on
    // hazard3, 718 of 722 unused findings are unused parameters, against three
    // genuinely dead nets/variables. That is not a defect rate -- threading a
    // config parameter set through every module and using the subset each needs
    // IS the idiom -- so the check reports a pattern rather than a problem, at a
    // volume that buries the three findings that matter. Not a semantic question,
    // hence here rather than in the policy below. Re-enable per design with
    // `-Wunused-parameter`, which reaches slang's engine through the forwarded
    // driver options.
    engine.setSeverity(slang::diag::UnusedParameter, slang::DiagnosticSeverity::Ignored);
    engine.setSeverity(slang::diag::UnusedPackageParameter, slang::DiagnosticSeverity::Ignored);

    // ---- A partial design: one buffer, its dependencies absent. ----
    //
    // With CompilationFlags::IgnoreUnknownModules the instances of absent
    // modules survive as UninstantiatedDefSymbol, and slang binds their port
    // connections as ordinary expressions. So a net wired to a missing
    // submodule reads as USED -- which is sound, the connection really is a use
    // -- but never as DRIVEN, because nothing tells slang which of those ports
    // is an output.
    //
    // That splits the unused family cleanly in two, and only one half survives.
    // Measured on hazard3_core.v opened alone: 98 undriven-net and 10
    // undriven-port, every one of them an artifact of the other 20 files not
    // being open, against zero false unused-net. Reporting them would be the
    // server inventing 108 problems; the cost of silencing them is a genuinely
    // undriven net in a self-contained file going unreported, which is the
    // right direction to err (§7 of docs/design/lsp.md).
    if (partial) {
        engine.setSeverity(slang::diag::UndrivenNet, slang::DiagnosticSeverity::Ignored);
        engine.setSeverity(slang::diag::UndrivenPort, slang::DiagnosticSeverity::Ignored);
        engine.setSeverity(slang::diag::UnassignedVariable, slang::DiagnosticSeverity::Ignored);
    }

    // ---- Policy: what the chosen semantics judges differently. ----

    switch (policy) {
        case DiagnosticPolicy::Sim:
            // LRM 9.2.2.2 / 9.2.2.3 recommend tools warn when a comb / latch
            // procedure's behavior does not match its declared kind. slang keeps
            // both in its off-by-default "extra" group, so enable them -- as
            // warnings, because an inferred latch simulates exactly as written.
            engine.setSeverity(slang::diag::InferredLatch, slang::DiagnosticSeverity::Warning);
            engine.setSeverity(slang::diag::InferredComb, slang::DiagnosticSeverity::Warning);
            break;
    }
}

LowerResult lower_compilation(slang::ast::Compilation&       comp,
                              std::shared_ptr<SourceContext> ctx,
                              Timings*                       timings,
                              ir::SystemAccess               allow_system,
                              bool                           partial = false) {
    LowerResult result;
    // Attached first so EVERY return path below carries it: `sources` is documented
    // as never null, and there are a dozen early returns.
    if (ctx->empty()) {
        ctx->borrow_source_manager(comp.getSourceManager());
    }
    result.sources = std::move(ctx);

    // Front end: getAllDiagnostics forces full elaboration; getRoot resolves the
    // design hierarchy. Both are slang work.
    const auto                  t_fe      = std::chrono::steady_clock::now();
    const slang::Diagnostics&   diags     = comp.getAllDiagnostics();
    const slang::SourceManager* sm        = comp.getSourceManager();
    bool                        has_error = false;
    // The analysis pass runs inside the diagnostics block below, but one thing it
    // produces -- the LRM 16.14.6 clock inference verdicts -- is read much later,
    // by the assertion lowering, so the table it fills is declared out here. The
    // AnalysisManager itself is NOT: the table holds only syntax nodes, which the
    // SyntaxTree owns, so nothing in it outlives the manager's arena and the
    // analysis results are still freed as soon as their diagnostics are harvested.
    InferredClockMap inferred_clocks;
    if (sm != nullptr) {
        slang::DiagnosticEngine engine(*sm);
        auto                    client = std::make_shared<slang::TextDiagnosticClient>();
        engine.addClient(client);
        apply_severity_policy(engine, DiagnosticPolicy::Sim, partial);
        // Issue each diagnostic on its own so the text client's buffer holds
        // exactly one item's pretty rendering (snippet + caret) when we harvest it.
        // A diagnostic mapped to Ignored produces no report, hence the empty check.
        const auto harvest = [&](const slang::Diagnostic& d) {
            client->clear();
            engine.issue(d);
            if (client->empty()) {
                return;
            }
            Diagnostic out = from_slang(engine, d);
            out.rendered   = client->getString();
            result.diagnostics.push_back(std::move(out));
        };
        for (const slang::Diagnostic& d : diags) {
            harvest(d);
        }
        // Post-elaboration analysis (dataflow): inferred-latch/comb checks,
        // blocking-task-in-comb errors, and multi-driver checks (9.2.2.2). Only
        // run on an error-free design — analysis assumes a valid AST.
        //
        // CheckUnused / CheckShadow are on unconditionally, as warnings. They are
        // deliberately NOT gated on the command or the severity policy: an unused
        // signal is unused whether you are simulating or synthesising, so it is
        // not a semantic question, and a finding that only appears under `lint`
        // is a finding most runs never see. Both are cheap -- the analysis walk
        // already happens for the dataflow checks above. The unused-PARAMETER
        // pair is silenced in apply_severity_policy; see the reason there.
        if (engine.getNumErrors() == 0) {
            comp.freeze();
            slang::analysis::AnalysisOptions aopts;
            aopts.flags = slang::analysis::AnalysisFlags::CheckUnused | slang::analysis::AnalysisFlags::CheckShadow;
            slang::analysis::AnalysisManager analysis(aopts);
            // Clock inference (LRM 16.14.6) runs as a side effect of analysing
            // each assertion, and its result is reachable only through the
            // AnalyzedAssertion slang builds for it -- so it is captured as the
            // pass runs rather than queried afterwards, which would mean
            // rediscovering each assertion's containing symbol to key the lookup.
            // A listener may be called concurrently, but only when the manager was
            // given a thread pool; this one was not, so every callback lands on
            // this thread and the map needs no lock.
            //
            // Both sides are recorded as syntax, and the manager's own AST is not
            // retained: see InferredClockMap for why an AST-keyed table would be
            // both incomplete and wrong across duplicated instance bodies. Two
            // elaborations of one source that disagree poison the entry (null), so
            // the ambiguity surfaces as a refusal instead of a coin flip.
            analysis.addListener([&](const slang::analysis::AnalyzedAssertion& aa) {
                const auto* stmt = std::get_if<const ConcurrentAssertionStatement*>(&aa.astNode);
                if (stmt == nullptr || (*stmt)->syntax == nullptr || aa.procedure == nullptr) {
                    return;
                }
                const TimingControl* clk = aa.procedure->getInferredClock();
                if (clk == nullptr || clk->syntax == nullptr) {
                    return;
                }
                const auto [slot, fresh] = inferred_clocks.try_emplace((*stmt)->syntax, clk->syntax);
                if (!fresh && slot->second != clk->syntax) {
                    slot->second = nullptr;
                }
            });
            analysis.analyze(comp);
            for (const slang::Diagnostic& d : analysis.getDiagnostics()) {
                harvest(d);
            }
            comp.unfreeze();
        }
        has_error = engine.getNumErrors() > 0;
    }
    if (has_error) {
        if (timings != nullptr) {
            timings->frontend_ms += ms_since(t_fe);
        }
        return result;
    }

    const RootSymbol& root = comp.getRoot();
    if (timings != nullptr) {
        timings->frontend_ms += ms_since(t_fe);
    }

    // A compilation unit with no top-level module/interface/program instance
    // (e.g. a package-only file) is not an elaboration error -- LRM
    // elaboration (§23.3) resolves whatever top instances exist; nothing
    // obligates a compilation unit to declare any. It simply has nothing to
    // simulate: globals (package / $unit-scope declarations) still lower
    // below so --emit=ir can show them and package-scope errors are still
    // caught, but the loop over root.topInstances runs zero times and the
    // resulting module carries no processes or per-instance signals.

    // Analysis: walk the elaborated AST into clotho IR. The wheel tick is the
    // design's smallest time unit; if no design unit set a timescale, time stays
    // unitless (one tick == one time unit) and nothing is scaled.
    //
    // Multiple top-level modules are each implicitly instantiated once and
    // elaborated into the one flat design (LRM 3.11, 23.3.1): independent name
    // hierarchies sharing one global timeline, with no port connections between
    // them. They flatten into a single Module — signals share the state buffer
    // but never connect. Precision/unit are the minimum across all tops (the
    // global time precision, LRM 3.14.2), so the wheel tick is computed over the
    // whole set, not a single root.
    const auto t_an         = std::chrono::steady_clock::now();
    auto       module       = std::make_unique<ir::Module>();
    bool       any_explicit = false;
    uint64_t   prec_fs      = 0;
    uint64_t   min_prec_fs  = 0;
    for (const InstanceSymbol* top : root.topInstances) {
        const uint64_t p = design_tick_fs(*top, any_explicit);
        if (p != 0 && (prec_fs == 0 || p < prec_fs)) {
            prec_fs = p;
        }
        const uint64_t mp = design_min_precision_fs(*top);
        if (mp != 0 && (min_prec_fs == 0 || mp < min_prec_fs)) {
            min_prec_fs = mp;
        }
    }
    // Packages and `$unit` sit outside the instance tree but declare subroutines
    // the design calls, and those bodies scale by their OWN timescale, so their
    // units join the GCD too (global_scope_tick_fs).
    const auto fold_global = [&](const Scope& scope) {
        const uint64_t p = global_scope_tick_fs(scope, any_explicit);
        if (p != 0 && (prec_fs == 0 || p < prec_fs)) {
            prec_fs = p;
        }
        if (const auto ts = scope.getTimeScale(); ts && scope_declares_subroutine(scope)) {
            const uint64_t mp = tsv_to_fs(ts->precision);
            if (min_prec_fs == 0 || mp < min_prec_fs) {
                min_prec_fs = mp;
            }
        }
    };
    for (const PackageSymbol* pkg : comp.getPackages()) {
        fold_global(*pkg);
    }
    for (const CompilationUnitSymbol* unit : root.compilationUnits) {
        fold_global(*unit);
    }
    const uint64_t tick_fs = any_explicit ? prec_fs : 0;

    // %t needs the real tick size (fs). In unitless mode (no `timescale anywhere)
    // a tick is one second, matching the seconds base the LRM and iverilog use
    // when no scale is set. The default %t time unit is the smallest design
    // precision (LRM Table 20-3), falling back to the tick when unitless.
    constexpr uint64_t fs_per_second = 1'000'000'000'000'000ULL;
    module->tick_fs                  = prec_fs == 0 ? fs_per_second : prec_fs;
    module->timeformat_units         = fs_to_unit_exponent(min_prec_fs == 0 ? module->tick_fs : min_prec_fs);

    // A single top keeps the bare (prefix-less) signal paths the rest of the
    // pipeline expects. With several tops, each top's instance name (== its
    // module name, LRM 23.3.1) prefixes its flattened paths so they stay unique.
    // Each top gets a fresh Lowerer: their bodies share no symbols (no inter-top
    // ports), so per-Lowerer instance/hierarchy state needs not — and must not —
    // be shared. Package / $unit-scope variables are the one exception (LRM 6.8:
    // no instance multiplicity, so one signal must serve every top that
    // references it): a dedicated Lowerer registers them once, up front, and its
    // symbol->signal entries seed every top's own map below.
    const bool single = root.topInstances.size() == 1;
    if (!root.topInstances.empty()) {
        module->top_name = std::string(root.topInstances[0]->name); // DPI svScope name
        if (!single) {
            module->name = std::string(root.topInstances[0]->name);
        }
    }
    if (!single && !comp.getDPIExports().empty()) {
        // A context export runs in a specific instance's scope (svScope, LRM
        // 35.5.3); with several tops there is no single design-state root to bind
        // the thunk to. Deferred with the rest of svScope.
        result.diagnostics.push_back(Diagnostic{ .severity = Severity::Error,
                                                 .origin   = DiagnosticOrigin::Rejected,
                                                 .code     = "multi-top-dpi-export",
                                                 .message  = "DPI export in a multi-top design is not supported" });
        return result;
    }
    bool poisoned = false;
    try {
        Lowerer globals(*module, tick_fs, allow_system);
        globals.lower_globals(comp, root);

        for (const InstanceSymbol* top : root.topInstances) {
            const std::string prefix = single ? std::string() : std::string(top->name) + ".";
            Lowerer           lw(*module, tick_fs, allow_system);
            lw.seed_signals(globals.sigmap());
            lw.set_globals(&globals);
            lw.set_inferred_clocks(&inferred_clocks);
            lw.lower_top(*top, prefix);
            // Exported functions (single-top only, guarded above) resolve in this
            // top's scope — module-scope functions via `lw`, $unit/package via the
            // shared `globals` delegation in function_id.
            if (single) {
                lw.collect_dpi_exports(comp);
            }
            const std::span<const Diagnostic> recovered = lw.recovered_diags();
            result.diagnostics.insert(result.diagnostics.end(), recovered.begin(), recovered.end());
            poisoned = poisoned || lw.poisoned();
        }
        const std::span<const Diagnostic> global_diags = globals.recovered_diags();
        result.diagnostics.insert(result.diagnostics.end(), global_diags.begin(), global_diags.end());
        poisoned = poisoned || globals.poisoned();
    } catch (const LowerError& e) {
        // A structural failure (an instance, generate block or instance array),
        // which the member walk deliberately does not recover from because
        // continuing would misalign the scope tree. No module is produced.
        result.diagnostics.push_back(Diagnostic{ .severity = Severity::Error,
                                                 .origin   = DiagnosticOrigin::Unsupported,
                                                 .code     = "unsupported-construct",
                                                 .message  = e.message,
                                                 .span     = e.span });
        return result;
    }
    if (timings != nullptr) {
        timings->analysis_ms += ms_since(t_an);
    }

    // The module is handed back even when poisoned: it is missing the behaviour of
    // every member that failed, so it must never be simulated or emitted, but it
    // IS analysable and that is exactly what --emit=check consumes. `ok` is the
    // gate, and it is the only thing standing between a poisoned module and
    // codegen — see main.cpp and run_design.
    result.module = std::move(module);
    result.ok     = !poisoned;

    return result;
}

} // namespace

LowerResult lower_files(std::span<const std::string_view> paths, Timings* timings, ir::SystemAccess allow_system) {
    const auto t_parse = std::chrono::steady_clock::now();

    // One SourceManager shared across every tree so the Compilation's diagnostics
    // resolve file/line locations for all files (SLANG.md §4). It is heap-allocated
    // and handed to the SourceContext so it OUTLIVES this call: an ir::SourceLoc is
    // only decodable against the manager that minted it, and this used to be a
    // stack local, which is why locations were unresolvable after lowering.
    auto                  ctx    = std::make_shared<SourceContext>();
    auto                  sm     = std::make_unique<slang::SourceManager>();
    slang::SourceManager& sm_ref = *sm;
    ctx->adopt_source_manager(std::move(sm));

    // `comp` stays on the stack: it holds the syntax trees, which reference the
    // manager, so it must die BEFORE the context that owns the manager. Returning
    // from this function destroys it first, which is the order we need.
    slang::ast::Compilation comp;
    for (const std::string_view path : paths) {
        auto tree = slang::syntax::SyntaxTree::fromFile(path, sm_ref);
        if (!tree) {
            LowerResult result;
            result.sources = ctx;
            result.diagnostics.push_back(
              Diagnostic{ .severity = Severity::Error,
                          .origin   = DiagnosticOrigin::Driver,
                          .code     = "cannot-read-source",
                          .message  = "cannot read '" + std::string(path) + "': " + std::string(tree.error().second) });
            return result;
        }
        comp.addSyntaxTree(*tree);
    }
    if (timings != nullptr) {
        timings->frontend_ms += ms_since(t_parse);
    }

    return lower_compilation(comp, std::move(ctx), timings, allow_system);
}

LowerResult lower_file(std::string_view path, Timings* timings, ir::SystemAccess allow_system) {
    return lower_files({ &path, 1 }, timings, allow_system);
}

LowerResult lower_driver(std::unique_ptr<slang::driver::Driver> driver,
                         Timings*                               timings,
                         ir::SystemAccess                       allow_system) {
    const auto t_parse = std::chrono::steady_clock::now();

    // The Driver owns source loading (incl. `-f` command files, `-y`/`-v`
    // libraries, globbing), the SourceManager, and the option Bag; we consume the
    // Compilation it produces and keep Clotho's own diagnostic rendering in
    // lower_compilation (SLANG.md §14). Both the Driver (which owns the
    // SourceManager) and the Compilation are handed to the SourceContext so
    // locations stay resolvable after this call returns.
    auto                   ctx = std::make_shared<SourceContext>();
    slang::driver::Driver& dr  = *driver;

    LowerResult result;
    if (!dr.processOptions()) {
        // The Driver prints the specific option / missing-file errors itself.
        ctx->adopt_driver(std::move(driver));
        result.sources = ctx;
        result.diagnostics.push_back(Diagnostic{ .severity = Severity::Error,
                                                 .origin   = DiagnosticOrigin::Driver,
                                                 .code     = "bad-command-line",
                                                 .message  = "command-line or source-loading error" });
        return result;
    }

    // Merge every source file into one compilation unit so `` `define `` macros
    // and `$unit` declarations are shared across files (LRM 3.12). Set before
    // parseAllSources, which is where the SourceLoader consumes it.
    dr.options.singleUnit = true;
    if (!dr.parseAllSources()) {
        ctx->adopt_driver(std::move(driver));
        result.sources = ctx;
        result.diagnostics.push_back(Diagnostic{ .severity = Severity::Error,
                                                 .origin   = DiagnosticOrigin::Driver,
                                                 .code     = "parse-failed",
                                                 .message  = "failed to parse one or more source files" });
        return result;
    }

    std::unique_ptr<slang::ast::Compilation> comp = dr.createCompilation();
    slang::ast::Compilation&                 cr   = *comp;
    // Order matters: the context destroys the Compilation before the Driver, and
    // the Driver (hence its SourceManager) last. adopt_driver also points the
    // context's resolver at the Driver's manager.
    ctx->adopt_driver(std::move(driver));
    ctx->adopt_compilation(std::move(comp));
    if (timings != nullptr) {
        timings->frontend_ms += ms_since(t_parse);
    }

    return lower_compilation(cr, std::move(ctx), timings, allow_system);
}

LowerResult lower_sources(std::span<const std::string_view> args, Timings* timings, ir::SystemAccess allow_system) {
    auto                   driver = std::make_unique<slang::driver::Driver>();
    slang::driver::Driver& dr     = *driver;
    dr.addStandardArgs();

    // Driver's parseCommandLine treats argv[0] as the program name and needs
    // null-terminated C strings; copy the views and prepend a placeholder.
    std::vector<std::string> owned(args.begin(), args.end());
    std::vector<const char*> argv;
    argv.reserve(owned.size() + 1);
    argv.push_back("clotho");
    for (const std::string& a : owned) {
        argv.push_back(a.c_str());
    }

    if (!dr.parseCommandLine(static_cast<int>(argv.size()), argv.data())) {
        // The Driver prints the specific CLI errors itself; report the failure the
        // same way lower_driver reports a bad option set.
        auto        ctx = std::make_shared<SourceContext>();
        LowerResult result;
        ctx->adopt_driver(std::move(driver));
        result.sources = ctx;
        result.diagnostics.push_back(Diagnostic{ .severity = Severity::Error,
                                                 .origin   = DiagnosticOrigin::Driver,
                                                 .code     = "bad-command-line",
                                                 .message  = "command-line or source-loading error" });
        return result;
    }
    return lower_driver(std::move(driver), timings, allow_system);
}

LowerResult lower_text(std::string_view source, Timings* timings, ir::SystemAccess allow_system) {
    const auto t_parse = std::chrono::steady_clock::now();

    // `SyntaxTree::fromText` uses slang's process-wide default SourceManager, so
    // there is nothing to own here — the context borrows it. The Compilation is
    // still adopted so its syntax trees outlive the call alongside it.
    auto                     ctx  = std::make_shared<SourceContext>();
    auto                     comp = std::make_unique<slang::ast::Compilation>();
    slang::ast::Compilation& cr   = *comp;
    cr.addSyntaxTree(slang::syntax::SyntaxTree::fromText(source));
    ctx->borrow_source_manager(cr.getSourceManager());
    ctx->adopt_compilation(std::move(comp));
    if (timings != nullptr) {
        timings->frontend_ms += ms_since(t_parse);
    }

    return lower_compilation(cr, std::move(ctx), timings, allow_system);
}

LowerResult lower_buffer(std::string_view path,
                         std::string_view text,
                         Timings*         timings,
                         ir::SystemAccess allow_system) {
    const auto t_parse = std::chrono::steady_clock::now();

    // A manager per call, owned by the context. slang's SourceManager is
    // append-only -- assignBuffer throws on a path it has already seen and there
    // is no removeBuffer -- so a manager reused across revisions would either
    // throw on the second keystroke or grow without bound. Rebuilding it costs
    // the file cache, which is worth nothing here: there is exactly one buffer.
    auto  sm     = std::make_unique<slang::SourceManager>();
    auto  buffer = sm->assignText(path, text);
    auto  ctx    = std::make_shared<SourceContext>();
    auto& sm_ref = *sm;

    // IgnoreUnknownModules only. NOT CompilationFlags::LintMode, despite the
    // name and despite it looking like the flag for exactly this: LintMode
    // makes Scope::isUninstantiated() return true for EVERY scope
    // (slang Scope.cpp:150-153), and slang skips diagnostics in uninstantiated
    // code -- which silently deletes the whole unused/unassigned family, the
    // findings an editor most wants. Measured: with LintMode, `wire [2:0] foo`
    // assigned and never read reported nothing at all.
    slang::ast::CompilationOptions copts;
    copts.flags |= slang::ast::CompilationFlags::IgnoreUnknownModules;
    slang::Bag options;
    options.set(copts);

    auto                     comp = std::make_unique<slang::ast::Compilation>(options);
    slang::ast::Compilation& cr   = *comp;
    cr.addSyntaxTree(slang::syntax::SyntaxTree::fromBuffer(buffer, sm_ref, options));

    // Manager first, then the compilation: the context destroys them in reverse
    // declaration order, and the syntax trees point into the manager's buffers.
    ctx->adopt_source_manager(std::move(sm));
    ctx->adopt_compilation(std::move(comp));
    if (timings != nullptr) {
        timings->frontend_ms += ms_since(t_parse);
    }

    return lower_compilation(cr, std::move(ctx), timings, allow_system, /*partial=*/true);
}

ir::LocResolver loc_resolver(const LowerResult& result) {
    return [&result](ir::SourceSpan span) {
        const SourcePosition pos = result.sources->resolve(span.start);
        // The underline needs an end on the SAME line to have a width; a span
        // that runs onto the next line degrades to a bare caret.
        const SourcePosition end = result.sources->resolve(span.end);
        return ir::SourceText{
            .where      = result.sources->render(span.start),
            .line       = result.sources->line_text(span.start),
            .line_no    = pos.line,
            .column     = pos.column,
            .end_column = end.valid && end.line == pos.line ? end.column : pos.column,
        };
    };
}

} // namespace clotho
