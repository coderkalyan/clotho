// Lowering entry points: drive slang, run the Lowerer, check and report.

#include "lower/Lowerer.h"

#include <slang/diagnostics/AllDiags.h>
#include <slang/diagnostics/JsonDiagnosticClient.h>
#include <slang/parsing/Lexer.h>
#include <slang/parsing/Parser.h>
#include <slang/parsing/Preprocessor.h>

#include <functional>

#include "ir/CallGraph.h"
#include "ir/Schedules.h"
#include "ir/Verify.h"
namespace clotho {

namespace {

using namespace lower;

// Twin mode's state (Lower.h). `g_in_twin` is set exactly while a twin design is
// lowered, which keeps that lowering from twinning itself.
TwinCheck g_twin_check;
TwinStats g_twin_stats;
bool      g_in_twin = false;

// Config-matrix mode's check (Lower.h), called by the public entry points that can
// replay their inputs.
DesignCheck g_design_check;

void check_design(const LowerResult& result, const LowerInputs& inputs) {
    if (g_design_check) {
        g_design_check(result, inputs);
    }
}

void twin_check_design(slang::ast::Compilation& comp, ir::SystemAccess allow_system, bool allow_port_coercion);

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

// Constructs the LRM makes illegal -- "shall be an error", "shall not", or no
// derivation from the Annex A grammar -- that slang accepts with a warning for
// compatibility with other tools. Clotho rejects source the LRM rejects.
// Most are errors by default in slang's own driver (driver/CompatSettings.cpp),
// which `clotho run` reports through, but not in a fresh engine (lower_text), so
// every entry point gets them from here.
constexpr slang::DiagCode kIllegalWarnings[] = {
    // LRM 6.5 / 10.3.2 both use normative "shall be an error" for a variable
    // driven by more than one continuous assignment, or by a mix of continuous
    // and procedural assignments. Clotho's signal model has one driver per
    // variable slot with no multi-driver resolution, so keeping slang's severity
    // would also mean one of the conflicting drivers is silently dropped.
    slang::diag::MixedVarAssigns,
    slang::diag::MultipleContAssigns,
    // A name redeclared in the same scope: slang silently keeps one declaration.
    slang::diag::Redefinition,
    slang::diag::RedefinitionDifferentType,
    slang::diag::DuplicateDefinition, // 3.13
    // An out-of-block member declaration (extern method / prototype) whose
    // implementation is never found: slang elaborates the design without the body.
    slang::diag::MemberImplNotFound,            // 8.24
    slang::diag::BadProceduralForce,            // 10.6
    slang::diag::UnknownSystemName,             // A.9.3
    slang::diag::ConcatWithStringInt,           // 6.16
    slang::diag::EnumRangeLiteral,              // 6.19.2
    slang::diag::EmptyUdpPort,                  // A.5.4
    slang::diag::LifetimeForPrototype,          // A.2.6
    slang::diag::InvalidPulseStyle,             // 30.7.4.1
    slang::diag::ImplicitNamedPortTypeMismatch, // 23.3.2.3
    slang::diag::SplitDistWeightOp,             // A.1.10
    slang::diag::DPIPureTask,                   // 35.5.1.3
    slang::diag::SpecifyPathConditionExpr,      // 30.4.4.1
    slang::diag::SolveBeforeDisallowed,         // A.1.10
    slang::diag::DynamicNotProcedural,          // 6.21
    slang::diag::NonstandardStringConcat,       // 6.16
    slang::diag::MisplacedTrailingSeparator,    // A.1.3
    slang::diag::QualifiersOnOutOfBlock,        // 8.24
    slang::diag::InitializerRequired,           // 6.3.2
    slang::diag::PackageImportInClass,          // A.10
    slang::diag::ForeachCallExpr,               // 12.7.3
    slang::diag::NonstandardHierarchicalCross,  // A.2.11
    slang::diag::NonstandardInside,             // A.8.3
    slang::diag::BareAssociativePattern,        // A.6.7.1
    slang::diag::DigitsLeadingUnderscore,       // 5.7.1
    slang::diag::RefArgAutomaticFunc,           // 13.5.2
    slang::diag::NonstandardConstraintBlock,    // A.1.10
    slang::diag::FormatEmptyArg,                // 21.2.1.1
    slang::diag::ClockVarTargetAssign,          // 14.16.2
    slang::diag::CrossIdentInBinsof,            // 19.6
    slang::diag::RefArgForkJoin,                // 9.3.2
    slang::diag::CannotIndexScalar,             // 11.5.1
    slang::diag::RangeSelectReversed,           // 11.5.1
    slang::diag::VirtualArgNameMismatch,        // 8.20
    slang::diag::ParameterDoesNotExist,         // 23.10.2.2
    slang::diag::MissingFormatSpecifier,        // 21.2.1.1
};

// Legal source slang elaborates differently from the LRM, warning as it does.
// Accepting it would simulate something other than what was written.
constexpr slang::DiagCode kGapWarnings[] = {
    slang::diag::DuplicateDefparam, // LRM 23.10.1: the last defparam wins; slang keeps the first. #114
    slang::diag::ProtectedEnvelope, // LRM 34: slang drops the envelope's contents.
    // LRM 18.3 allows a string operand that depends on no random variable.
    slang::diag::StringConstraintExpr,
};

// slang's errors for legal code: source it rejects, and its implementation limits.
constexpr slang::DiagCode kGapErrors[] = {
    slang::diag::DimensionIndexInvalid,          // LRM 20.7: an out-of-range dimension returns 'x. #167
    slang::diag::AssignmentPatternLValueDynamic, // LRM 10.9: the count is checked at run time. #349
    slang::diag::PackedTypeTooLarge,
    slang::diag::ValueExceedsMaxBitWidth,
    slang::diag::EnumValueCountExceeded,
    slang::diag::ArrayDimTooLarge,
    slang::diag::ObjectTooLarge,
    slang::diag::LiteralSizeTooLarge,
    slang::diag::ConstEvalExceededMaxCallDepth,
    slang::diag::ConstEvalExceededMaxSteps,
    slang::diag::ConstEvalExceededMaxSize,
    slang::diag::MaxInstanceDepthExceeded,
    slang::diag::MaxInstanceArrayExceeded,
    slang::diag::MaxGenerateStepsExceeded,
    slang::diag::ParseTreeTooDeep,
    slang::diag::ExceededMaxIncludeDepth,
};

bool is_gap(slang::DiagCode code) {
    return std::ranges::contains(kGapWarnings, code) || std::ranges::contains(kGapErrors, code);
}

// The tag as it ends the message of a slang diagnostic that reports a gap.
std::string gap_suffix() {
    return " [" + std::string(error_tag(ErrorReason::Unsupported)) + "]";
}

// Why an error of slang's stops the design. slang's errors are illegal code, but for
// the gaps above and what the command line causes.
ErrorReason slang_reason(const slang::Diagnostic& d) {
    // An implementation limit can be a note under the error it causes.
    if (is_gap(d.code) || std::ranges::any_of(d.notes, is_gap, &slang::Diagnostic::code)) {
        return ErrorReason::Unsupported;
    }
    if (d.code == slang::diag::InvalidTopModule || d.code == slang::diag::CouldNotOpenIncludeFile) {
        return ErrorReason::Invocation;
    }
    // A warning that is not the LRM's error is one only because `-Werror` says so.
    // MultipleAlwaysAssigns (LRM 9.2.2.2) is an error by default in slang's driver
    // alone (see apply_severity_policy).
    if (slang::getDefaultSeverity(d.code) == slang::DiagnosticSeverity::Warning &&
        d.code != slang::diag::MultipleAlwaysAssigns && !std::ranges::contains(kIllegalWarnings, d.code)) {
        return ErrorReason::Invocation;
    }

    return ErrorReason::Illegal;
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
    if (out.severity == Severity::Error) {
        out.reason = slang_reason(d);
        if (out.reason == ErrorReason::Unsupported) {
            out.code = std::string(error_tag(ErrorReason::Unsupported));
            if (out.message.ends_with(gap_suffix())) {
                out.message.resize(out.message.size() - gap_suffix().size());
            }
        }
    }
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

    // slang rejects a timing-control-free `always` as a hard error, but LRM
    // 9.2.2.1 only describes it as a simulation deadlock, and Clotho lowers it
    // faithfully (see lower_procedural_block). A compliance decision, not a
    // preference, so it does not vary by policy.
    engine.setSeverity(slang::diag::AlwaysWithoutTimingControl, slang::DiagnosticSeverity::Warning);

    for (const slang::DiagCode code : kIllegalWarnings) {
        engine.setSeverity(code, slang::DiagnosticSeverity::Error);
    }
    // NOTE: SeqNoMatch stays a warning although LRM 16.12.22 forbids a degenerate
    // sequence as a property: slang reports it for sequences that can match, such
    // as `(a ##[1:$] b) intersect (c ##[1:2] d)`, whose lengths meet at 2 and 3.
    // NOTE: Three more stay warnings, as common idioms Clotho simulates as
    // written. StaticInitializerMustBeExplicit (6.21): `int i = 0;` in an initial
    // block. MultipleAlwaysAssigns (9.2.2.2): an FPGA power-on value set by an
    // initial block for an always_ff variable. UnsizedInConcat (11.4.12): `{'0, x}`,
    // whose `'0` is one bit wide in a self-determined context (5.7.1).

    for (const slang::DiagCode code : kGapWarnings) {
        engine.setSeverity(code, slang::DiagnosticSeverity::Error);
    }
    // The tag goes into slang's own message, so its text and JSON carry it.
    const auto tag_gap = [&](slang::DiagCode code) {
        engine.setMessage(code, std::string(engine.getMessage(code)) + gap_suffix());
    };
    std::ranges::for_each(kGapWarnings, tag_gap);
    std::ranges::for_each(kGapErrors, tag_gap);

    // The unused-parameter pair, silenced. CheckUnused is on for every run, and
    // on real parameterised RTL this one finding drowns the rest: measured on
    // hazard3, 718 of 722 unused findings are unused parameters, against three
    // genuinely dead nets/variables. That is not a defect rate -- threading a
    // config parameter set through every module and using the subset each needs
    // IS the idiom -- so the check reports a pattern rather than a problem, at a
    // volume that buries the three findings that matter. Not a semantic question,
    // hence here rather than in the policy below. NOTE: this runs after the
    // user's `-W` options (style_of), so it holds against `-Wunused-parameter`.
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
    // right direction to err.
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

// Why a signal's type has no VCD representation, or nullptr when it has one.
//
// VCD's $var forms carry a scalar, a vector, a `real` and an `event` (LRM 21.7.2)
// -- everything with a fixed-width value image. A string, a heap container
// (queue / dynamic array / associative array), an unpacked struct/union and a
// class handle have none: `layout()` reports width 0 for all but the handle (64,
// the pointer), so a $var written from the layout alone declares a 1-bit signal
// aliased to the container's ring pointer, dumps a heap address, or -- for an
// aggregate, whose storage is a recursive mirror with no leaf slot type -- reads a
// null slot pointer and crashes. All three were silent before this check.
//
// TODO: an unpacked struct / array of structs could dump as one $var per leaf.
// A container has no fixed-width form at all: its size changes during the run,
// which VCD cannot express.
const char* vcd_unrepresentable(const ir::InternPool& pool, ir::Ref type) {
    ir::Ref leaf = type;
    while (std::get<ir::Type>(pool.get(leaf)).kind == ir::Type::Kind::UnpackedArray) {
        leaf = std::get<ir::Type>(pool.get(leaf)).element;
    }
    const ir::Type& t = std::get<ir::Type>(pool.get(leaf));
    switch (t.kind) {
        case ir::Type::Kind::String:
            return "string";
        case ir::Type::Kind::Queue:
            return "queue";
        case ir::Type::Kind::DynArray:
            return "dynamic array";
        case ir::Type::Kind::Assoc:
            return "associative array";
        case ir::Type::Kind::Class:
            return "class handle";
        case ir::Type::Kind::Struct:
            return t.is_packed ? nullptr : "unpacked struct";
        default:
            return nullptr;
    }
}

// Refuse a whole-design $dumpvars that would have to dump a signal with no VCD
// form. Walks exactly the set the backend registers (each top's scope tree, in
// order), so it neither misses a dumped signal nor rejects one that is never
// dumped -- a package-scope variable belongs to no instance scope, for instance.
//
// A signal with no source location (SourceLoc{0}: a static function's implicit
// return variable, declare_static_return) is skipped rather than reported:
// naming it in a diagnostic would point at no source. Storage the compiler adds
// is in no scope's list (register_hidden_signal), so the walk never sees it.
void check_vcd_scope(const ir::Module& m, const ir::InstanceScope& sc, std::vector<Diagnostic>& out) {
    for (const ir::Signal sig : sc.signals) {
        const ir::SignalInfo& info = m.signal(sig);
        if (info.name.empty() || info.is_event || info.loc == ir::SourceLoc{ 0 }) {
            continue;
        }
        const char* what = vcd_unrepresentable(m.pool, info.type);
        if (what == nullptr) {
            continue;
        }
        out.push_back(LowerError{ ErrorReason::Unsupported,
                                  "$dumpvars cannot dump '" + info.name + "': " + what + " has no VCD representation",
                                  ir::SourceSpan{ info.loc, info.loc } }
                        .diagnostic());
    }
    for (const ir::InstanceScope& child : sc.children) {
        check_vcd_scope(m, child, out);
    }
}

// LRM 13.4.4: a function may schedule an event that cannot become active until after it has
// returned -- by a nonblocking assignment, `->>`, a clocking drive or `fork … join_none`
// (ir/Schedules.h) -- and calling one is allowed "provided that the thread calling the
// function is created by an initial procedure, always procedure, or fork block from one of
// those procedures and in a context in which a side effect is allowed", with an error at
// compile time or run time otherwise.
//
// The offending pair is (scheduling body, calling context) and neither half can see the
// other -- a function is lowered once and knows nothing of its callers -- so it is answered
// here, once, over the whole lowered call graph. A call that reaches a scheduling statement
// whatever path it takes is a compile-time error at the call. One that only may is accepted,
// and marked for the backend to stop the run at the statement if it is reached.

// Which functions reach a statement matching a predicate on every path, a call of one being
// certain to when every body it can run is.
class Certain {
public:
    using Direct = std::function<bool(const ir::Ir&, ir::Index)>;

    Certain(const ir::Module&        m,
            const ir::CallGraph&     calls,
            ir::EdgeKind             followed,
            const Direct&            direct,
            const std::vector<bool>& may)
      : followed_(followed)
      , direct_(direct)
      , function_(m.function_count(), ir::SourceLoc{ 0 })
      , set_(calls.set_count(), ir::SourceLoc{ 0 }) {
        // Per set a body calls, how many of its members are yet to be certain, and the
        // functions that call it; per function, the sets it is in.
        const auto                         nfn = static_cast<uint32_t>(m.function_count());
        std::vector<uint32_t>              waiting(calls.set_count(), 0);
        std::vector<std::vector<uint32_t>> callers(calls.set_count());
        std::vector<std::vector<uint32_t>> member_of(nfn);
        std::vector<bool>                  met(calls.set_count(), false);
        const auto                         meet = [&](const ir::CallSite& s) {
            if (!ir::intersects(s.kind, followed) || met[s.set]) {
                return;
            }
            met[s.set]                               = true;
            const std::span<const ir::FunctionId> to = calls.targets(s);
            waiting[s.set]                           = static_cast<uint32_t>(to.size());
            for (const ir::FunctionId t : to) {
                member_of[static_cast<uint32_t>(t)].push_back(s.set);
            }
        };
        for (uint32_t f = 0; f < nfn; ++f) {
            for (const ir::CallSite& s : calls.sites(static_cast<ir::FunctionId>(f))) {
                meet(s);
                if (ir::intersects(s.kind, followed)) {
                    callers[s.set].push_back(f);
                }
            }
        }
        for (const ir::Process& p : m.processes()) {
            std::ranges::for_each(calls.sites(p), meet);
        }
        // Only a function that may reach one is walked, and again when a set it calls
        // becomes certain. Each becomes certain once, so this ends.
        std::vector<uint32_t> work;
        std::vector<bool>     queued(nfn, false);
        for (uint32_t f = 0; f < nfn; ++f) {
            if (may[f]) {
                work.push_back(f);
                queued[f] = true;
            }
        }
        for (size_t k = 0; k < work.size(); ++k) {
            const uint32_t f = work[k];
            queued[f]        = false;
            if (function_[f] != ir::SourceLoc{ 0 }) {
                continue;
            }
            const ir::Ir& ir = m.function(static_cast<ir::FunctionId>(f)).ir;
            const Walk    w  = walk(ir, calls.sites(static_cast<ir::FunctionId>(f)), ir.root());
            if (!w.certain) {
                continue;
            }
            function_[f] = w.site;
            for (const uint32_t s : member_of[f]) {
                if (--waiting[s] != 0) {
                    continue;
                }
                set_[s] = w.site;
                for (const uint32_t c : callers[s]) {
                    if (!queued[c] && function_[c] == ir::SourceLoc{ 0 }) {
                        queued[c] = true;
                        work.push_back(c);
                    }
                }
            }
        }
    }

    // The statement a call at `s` is certain to reach, or SourceLoc{0}.
    ir::SourceLoc call(const ir::CallSite& s) const {
        return set_[s.set];
    }

    // The statement `ir`, whose call sites are `sites`, is certain to reach itself, without
    // a call, or SourceLoc{0}.
    ir::SourceLoc own(const ir::Ir& ir) const {
        const Walk w = walk(ir, {}, ir.root());
        return w.certain ? w.site : ir::SourceLoc{ 0 };
    }

private:
    struct Walk {
        bool          certain     = false; // every path reaches one before it leaves
        bool          leaves      = false; // some path may leave the body first
        bool          leaves_loop = false; // some path may `break` or `continue` first
        ir::SourceLoc site        = ir::SourceLoc{ 0 };

        void take_exits(const Walk& other) {
            leaves      = leaves || other.leaves;
            leaves_loop = leaves_loop || other.leaves_loop;
        }
    };

    // Two regions of which one runs.
    static Walk both(Walk a, const Walk& b) {
        a.certain = a.certain && b.certain;
        a.take_exits(b);
        return a;
    }

    Walk walk(const ir::Ir& ir, std::span<const ir::CallSite> sites, std::span<const ir::Index> region) const {
        Walk out;
        for (const ir::Index i : region) {
            // Reached on every path through the region so far.
            const bool sure  = !out.leaves && !out.leaves_loop;
            const auto reach = [&](ir::SourceLoc site) {
                out.certain = true;
                out.site    = site;
                return out;
            };
            if (sure && direct_(ir, i)) {
                return reach(ir.loc(i));
            }
            const ir::Inst::Payload& p = ir.payload(i);
            switch (ir.tag(i)) {
                case ir::Inst::Tag::Call:
                case ir::Inst::Tag::TaskCall:
                case ir::Inst::Tag::CallVirtual:
                case ir::Inst::Tag::TaskCallVirtual:
                    for (auto s = std::ranges::lower_bound(sites, i, {}, &ir::CallSite::at);
                         s != sites.end() && s->at == i;
                         ++s) {
                        if (sure && ir::intersects(s->kind, followed_) && call(*s) != ir::SourceLoc{ 0 }) {
                            return reach(call(*s));
                        }
                    }
                    break;
                case ir::Inst::Tag::Ret:
                case ir::Inst::Tag::Finish:
                case ir::Inst::Tag::Disable:
                case ir::Inst::Tag::DisableRemote:
                case ir::Inst::Tag::DisableAbort:
                    out.leaves = true;
                    break;
                case ir::Inst::Tag::Break:
                case ir::Inst::Tag::Continue:
                    out.leaves_loop = true;
                    break;
                case ir::Inst::Tag::Cond: {
                    const auto r   = ir.extra_data<ir::Regions>(p.op_extra.extra);
                    const Walk arm = both(walk(ir, sites, ir.region(r.then_)), walk(ir, sites, ir.region(r.else_)));
                    if (sure && arm.certain) {
                        return reach(arm.site);
                    }
                    out.take_exits(arm);
                    break;
                }
                case ir::Inst::Tag::SelectLazy: {
                    const auto r   = ir.extra_data<ir::SelectLazy>(p.op_extra.extra);
                    const Walk arm = both(walk(ir, sites, ir.region(r.then_)), walk(ir, sites, ir.region(r.else_)));
                    if (sure && arm.certain) {
                        return reach(arm.site);
                    }
                    out.take_exits(arm);
                    break;
                }
                case ir::Inst::Tag::Switch: {
                    // The default counts as an arm, and an empty one reaches nothing.
                    const auto     info      = ir.extra_data<ir::SwitchInfo>(p.op_extra.extra);
                    Walk           arms      = walk(ir, sites, ir.region(info.default_));
                    constexpr auto kArmWords = sizeof(ir::SwitchArm) / sizeof(uint32_t);
                    for (size_t k = 0; k < ir.region(info.arms).size(); k += kArmWords) {
                        const auto at = static_cast<ir::ExtraIndex>(static_cast<size_t>(info.arms.start) + k);
                        arms          = both(arms, walk(ir, sites, ir.region(ir.extra_data<ir::SwitchArm>(at).body)));
                    }
                    if (sure && arms.certain) {
                        return reach(arms.site);
                    }
                    out.take_exits(arms);
                    break;
                }
                case ir::Inst::Tag::NamedBlock: {
                    const Walk body = walk(ir, sites, ir.region(ir.extra_data<ir::BlockInfo>(p.extra).body));
                    if (sure && body.certain) {
                        return reach(body.site);
                    }
                    out.take_exits(body);
                    break;
                }
                case ir::Inst::Tag::Loop: {
                    const auto info = ir.extra_data<ir::LoopInfo>(p.extra);
                    // The test runs at least once, or first the body does (`do`); the
                    // body of any other loop may never run.
                    const Walk first = walk(ir, sites, ir.region(info.bottom_test != 0 ? info.body : info.cond));
                    if (sure && first.certain) {
                        return reach(first.site);
                    }
                    out.leaves = out.leaves || first.leaves || walk(ir, sites, ir.region(info.body)).leaves ||
                                 walk(ir, sites, ir.region(info.step)).leaves;
                    break;
                }
                default:
                    break;
            }
        }
        return out;
    }

    ir::EdgeKind               followed_;
    Direct                     direct_;
    std::vector<ir::SourceLoc> function_;
    std::vector<ir::SourceLoc> set_;
};

// An error at `at`, where `kind` calls a function that schedules an event at `site` (or does
// so itself, when the two are one).
void report_bad_spawn(ir::CallerKind kind, ir::SourceLoc at, ir::SourceLoc site, std::vector<Diagnostic>& out) {
    Diagnostic d = LowerError{
        ErrorReason::Illegal,
        "a function that schedules an event (nonblocking assignment, `->>`, clocking drive or "
        "fork..join_none; LRM 13.4.4) is called from " +
          std::string(ir::describe(kind).name) + ", which is not a thread of an initial or always procedure",
        ir::SourceSpan{ at, at }
    }.diagnostic();
    if (site != at) {
        d.notes.push_back(Diagnostic{ .severity = Severity::Note,
                                      .origin   = DiagnosticOrigin::Lowering,
                                      .code     = std::string(error_tag(ErrorReason::Illegal)),
                                      .message  = "the event is scheduled here",
                                      .span     = ir::SourceSpan{ site, site } });
    }
    out.push_back(std::move(d));
}

// The one pass over LRM 13.4.4: report every certain violation, and mark in `m` every body
// that the run must check.
//
// Exporting through DPI a subroutine that forks is refused whatever calls it: LRM 13.4.4
// judges the thread that makes a call, and C called from an initial procedure carries that
// thread into an export, while Clotho enters an export with no thread to fork from (#336).
//
// `classes_complete` is false for a module whose lowering failed, where a class may lack its
// descriptor and no virtual call is judged.
void check_spawn_roots(ir::Module& m, bool classes_complete, std::vector<Diagnostic>& out) {
    const ir::EdgeKind followed =
      classes_complete ? ir::EdgeKind::Direct | ir::EdgeKind::VirtualAll : ir::EdgeKind::Direct;
    // A call of any kind, and what C code entered from one can call.
    const ir::EdgeKind reaching  = followed | ir::EdgeKind::ForkChild | ir::EdgeKind::DpiExport;
    const auto         is_fork   = [](const ir::Ir& ir, ir::Index i) { return ir.tag(i) == ir::Inst::Tag::Fork; };
    const auto         schedules = [&](const ir::Ir& ir, ir::Index i) { return ir::schedules_event(m, ir, i); };
    const auto         first_at  = [](const ir::Ir& ir, const auto& pred) -> std::optional<ir::Index> {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            if (pred(ir, static_cast<ir::Index>(k))) {
                return static_cast<ir::Index>(k);
            }
        }
        return std::nullopt;
    };

    // The functions with a scheduling statement (a fork counts). Without one no call can
    // schedule, and only the `fork` a process writes itself is left.
    std::vector<ir::FunctionId> events;
    std::vector<ir::FunctionId> forks;
    for (uint32_t f = 0; f < m.function_count(); ++f) {
        const ir::Ir& ir = m.function(static_cast<ir::FunctionId>(f)).ir;
        if (first_at(ir, schedules)) {
            events.push_back(static_cast<ir::FunctionId>(f));
            if (first_at(ir, is_fork)) {
                forks.push_back(static_cast<ir::FunctionId>(f));
            }
        }
    }
    const bool forking_process = std::ranges::any_of(m.processes(), [&](const ir::Process& p) {
        return ir::caller_of(p) != ir::CallerKind::Allowed && first_at(p.ir, is_fork).has_value();
    });
    if (events.empty() && !forking_process) {
        return;
    }

    const ir::CallGraph     calls{ m, classes_complete };
    const std::vector<bool> may_event = calls.reached_by(events, reaching);
    const std::vector<bool> may_fork  = calls.reached_by(forks, reaching);
    const Certain           certain_event(m, calls, followed, schedules, may_event);
    const Certain           certain_fork(m, calls, followed, is_fork, may_fork);
    // Forbidden bodies' callees, from which the statements to check are reached.
    std::vector<ir::FunctionId> entered;

    // Judges the calls of one forbidden body: reports the first that is certain to
    // schedule, else says whether one may, and notes what it enters.
    const auto judge = [&](std::span<const ir::CallSite> sites, ir::CallerKind kind, bool& refused) {
        const bool               forks_only = ir::describe(kind).forks_only;
        const Certain&           certain    = forks_only ? certain_fork : certain_event;
        const std::vector<bool>& may        = forks_only ? may_fork : may_event;
        bool                     any        = false;
        for (const ir::CallSite& s : sites) {
            if (!ir::intersects(s.kind, followed)) {
                continue;
            }
            if (certain.call(s) != ir::SourceLoc{ 0 }) {
                report_bad_spawn(kind, s.loc, certain.call(s), out);
                refused = true;
                return false;
            }
            for (const ir::FunctionId t : calls.targets(s)) {
                if (may[static_cast<uint32_t>(t)]) {
                    any = true;
                    entered.push_back(t);
                }
            }
        }
        return any;
    };

    for (size_t k = 0; k < m.processes().size(); ++k) {
        const ir::Process&   p    = m.processes()[k];
        const ir::CallerKind kind = ir::caller_of(p);
        if (kind == ir::CallerKind::Allowed) {
            continue;
        }
        // A `final` block can hold a `fork` of its own. Its other statements are not
        // calls, and the synthesized processes store nonblocking.
        const bool writes_fork = first_at(p.ir, is_fork).has_value();
        if (writes_fork) {
            if (const ir::SourceLoc site = certain_fork.own(p.ir); site != ir::SourceLoc{ 0 }) {
                report_bad_spawn(kind, site, site, out);
                continue;
            }
        }
        bool       refused = false;
        const bool may     = judge(calls.sites(p), kind, refused);
        if (!refused && (may || writes_fork)) {
            m.set_process_caller(k, kind);
            if (writes_fork) {
                m.set_process_checks_schedule(k);
            }
        }
    }
    // Bodies that are not processes and have no calling thread at all. A $strobe /
    // $monitor body runs in Postponed, where LRM 4.4.2.9 forbids a value change. An action
    // block (ReactivePend) is NOT here: it is reactive code of the assertion's own thread
    // and may schedule.
    std::vector<bool> judged(m.function_count(), false);
    const auto        deferred_bodies = [&](std::span<const ir::CallSite> sites) {
        for (const ir::CallSite& s : sites) {
            if (!ir::intersects(s.kind, ir::EdgeKind::Strobe | ir::EdgeKind::Monitor)) {
                continue;
            }
            const ir::FunctionId body = calls.targets(s).front();
            if (judged[static_cast<uint32_t>(body)]) {
                continue;
            }
            judged[static_cast<uint32_t>(body)] = true;
            bool refused                        = false;
            if (judge(calls.sites(body), ir::CallerKind::Postponed, refused)) {
                m.set_function_caller(body, ir::CallerKind::Postponed);
            }
        }
    };
    for (const ir::Process& p : m.processes()) {
        deferred_bodies(calls.sites(p));
    }
    for (uint32_t f = 0; f < m.function_count(); ++f) {
        deferred_bodies(calls.sites(static_cast<ir::FunctionId>(f)));
    }

    const std::vector<bool> run = calls.reach(std::move(entered), reaching);
    for (const ir::FunctionId f : events) {
        if (run[static_cast<uint32_t>(f)]) {
            m.set_function_checks_schedule(f);
        }
    }

    const std::vector<ir::FunctionId> export_forks =
      calls.reaching(forks, ir::EdgeKind::Direct | ir::EdgeKind::VirtualHead);
    for (const ir::DpiExport& ex : m.dpi_exports) {
        const ir::FunctionId seed = export_forks[static_cast<uint32_t>(ex.func)];
        if (seed != ir::kNoFunction) {
            const ir::Ir&       ir   = m.function(seed).ir;
            const ir::SourceLoc site = ir.loc(*first_at(ir, is_fork));
            out.push_back(LowerError{ ErrorReason::Unsupported,
                                      "exporting through DPI a subroutine that forks a process is not supported: "
                                      "an export runs with no thread the process could belong to",
                                      ir::SourceSpan{ site, site } }
                            .diagnostic());
        }
    }
}

// The body of lower_compilation. `diag_engine` is null exactly when the
// compilation has no source manager. Otherwise `client` is attached to it and
// renders each slang item.
LowerResult lower_design(slang::ast::Compilation&                            comp,
                         std::shared_ptr<SourceContext>                      ctx,
                         slang::DiagnosticEngine*                            diag_engine,
                         const std::shared_ptr<slang::TextDiagnosticClient>& client,
                         Timings*                                            timings,
                         ir::SystemAccess                                    allow_system,
                         bool                                                partial,
                         bool                                                allow_port_coercion,
                         uint32_t                                            stats,
                         bool                                                as_written) {
    // (allow_port_coercion reaches each Lowerer below.)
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
    bool                        has_error = false;
    // The analysis pass runs inside the diagnostics block below, but one thing it
    // produces -- the LRM 16.14.6 clock inference verdicts -- is read much later,
    // by the assertion lowering, so the table it fills is declared out here. The
    // AnalysisManager itself is NOT: the table holds only syntax nodes, which the
    // SyntaxTree owns, so nothing in it outlives the manager's arena and the
    // analysis results are still freed as soon as their diagnostics are harvested.
    InferredClockMap inferred_clocks;
    // One id per class for the whole design, shared by every Lowerer below (see
    // ClassIds).
    ClassIds class_ids;
    // Design-wide interface-class registry (LRM 8.26), shared for the same reason:
    // one interface must get one bitmap bit and one interface method name one table
    // index across the whole design, whichever top's Lowerer sees it first.
    IfaceIds iface_ids;
    // Design-wide virtual interface registry, shared by every Lowerer below.
    VifDefs vif_defs;
    if (diag_engine != nullptr) {
        slang::DiagnosticEngine& engine = *diag_engine;
        apply_severity_policy(engine, DiagnosticPolicy::Sim, partial);
        // slang's "$cast will always fail" warning is WRONG in the presence of
        // interface classes. Its condition is "both are class types and neither is
        // assignment compatible with the other" (SystemTasks.cpp:622-625), which is
        // exactly LRM 8.26.5's legal diagonal cast between two interface handles that
        // a common implementer satisfies -- `$cast(get_ref, put_ref)` in the LRM's own
        // example, which clotho lowers to the run-time implements test. Reporting it
        // would tell the user to delete correct code. Dropped when either operand type
        // is an interface class; every other DynamicCastConst is still reported.
        const auto wrong_iface_cast_warning = [](const slang::Diagnostic& d) {
            if (d.code != slang::diag::DynamicCastConst) {
                return false;
            }
            for (const slang::Diagnostic::Arg& a : d.args) {
                const auto* custom = std::get_if<slang::Diagnostic::CustomArgType>(&a);
                if (custom == nullptr) {
                    continue;
                }
                const auto* const* ty = std::any_cast<const slang::ast::Type*>(&custom->second);
                if (ty == nullptr) {
                    continue;
                }
                const slang::ast::Type& canon = (*ty)->getCanonicalType();
                if (canon.isClass() && canon.as<slang::ast::ClassType>().isInterface) {
                    return true;
                }
            }
            return false;
        };
        // `--top` naming something that is not a module makes slang also report
        // that the design has no top at all. That is the same mistake said twice,
        // and the second sentence only buries the one that names the culprit.
        const bool invalid_top = std::ranges::any_of(
          diags, [](const slang::Diagnostic& d) { return d.code == slang::diag::InvalidTopModule; });
        // Issue each diagnostic on its own so the text client's buffer holds
        // exactly one item's pretty rendering (snippet + caret) when we harvest it.
        // A diagnostic mapped to Ignored produces no report, hence the empty check.
        const auto harvest = [&](const slang::Diagnostic& d) {
            if (wrong_iface_cast_warning(d)) {
                return;
            }
            if (invalid_top && d.code == slang::diag::NoTopModules) {
                return;
            }
            client->clear();
            engine.issue(d);
            if (client->empty()) {
                return;
            }
            Diagnostic out = from_slang(engine, d);
            out.rendered   = client->getString();
            // A gap is reported under its tag alone: a `-W` name beside it would
            // suggest that an option lifts it.
            if (out.reason == ErrorReason::Unsupported) {
                const std::string option = " [-W" + std::string(engine.getOptionName(d.code)) + "]";
                if (const size_t at = out.rendered.find(option); at != std::string::npos) {
                    out.rendered.erase(at, option.size());
                }
            }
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
                // LRM 23.3.3.1 port coercion: slang says "coerced to 'inout'", which Clotho does
                // not do, and flags every net with a port driver beside another driver.
                // Lowerer::needs_port_coercion decides, and says it in its own words.
                if (d.code == slang::diag::InputPortCoercion || d.code == slang::diag::OutputPortCoercion) {
                    continue;
                }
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

    // `-G NAME=value`: slang applies a simple-name override to every top with a
    // parameter of that name and says nothing when none has one, and it does not
    // skip a localparam. The LRM has no command-line override; the nearest rule is 6.20.4
    // (a localparam cannot be modified by defparam or an instance parameter value
    // assignment; 23.10 makes a body parameter local when the module has a parameter
    // port list), which the override follows. Either way the run would not be the design
    // asked for, so both are errors, as an unknown name is in iverilog (`-P`). A dotted
    // name is a defparam path, which slang resolves and reports itself.
    bool bad_override = false;
    for (const std::string& opt : comp.getOptions().paramOverrides) {
        const std::string_view whole(opt);
        const size_t           eq   = whole.find('=');
        const std::string_view name = whole.substr(0, eq);
        if (eq == std::string_view::npos || name.empty() || !std::ranges::all_of(name, [](char c) {
                return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
            })) {
            continue;
        }
        bool        found = false;
        std::string local_in;
        for (const InstanceSymbol* top : root.topInstances) {
            for (const auto& p : top->getDefinition().parameters) {
                if (p.name != name) {
                    continue;
                }
                found = true;
                if (p.isLocalParam && local_in.empty()) {
                    local_in = std::string(top->name);
                }
            }
        }
        std::string msg;
        if (!found) {
            msg = "-G " + std::string(name) + ": no top-level module has a parameter named '" + std::string(name) + "'";
        } else if (!local_in.empty()) {
            msg = "-G " + std::string(name) + ": '" + std::string(name) + "' is a localparam of top '" + local_in +
                  "', which cannot be overridden (LRM 6.20.4)";
        }
        if (!msg.empty()) {
            bad_override = true;
            result.diagnostics.push_back(Diagnostic{ .severity = Severity::Error,
                                                     .origin   = DiagnosticOrigin::Driver,
                                                     .reason   = ErrorReason::Invocation,
                                                     .code     = "bad-param-override",
                                                     .message  = std::move(msg) });
        }
    }
    if (bad_override) {
        return result;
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
    // units join the GCD too (global_scope_tick_fs). A `$unit` with no time scale
    // of its own takes the default only once the rest of the design is known to
    // be timed (effective_time_scale), so it is folded in a second pass.
    const auto fold_global = [&](const Scope& scope, bool timed) {
        const auto ts = effective_time_scale(scope, timed);
        if (!ts || !scope_declares_subroutine(scope)) {
            return;
        }
        any_explicit     = true;
        const uint64_t p = global_scope_tick_fs(scope, *ts);
        if (prec_fs == 0 || p < prec_fs) {
            prec_fs = p;
        }
        const uint64_t mp = tsv_to_fs(ts->precision);
        if (min_prec_fs == 0 || mp < min_prec_fs) {
            min_prec_fs = mp;
        }
    };
    for (const PackageSymbol* pkg : comp.getPackages()) {
        fold_global(*pkg, false);
    }
    for (const CompilationUnitSymbol* unit : root.compilationUnits) {
        fold_global(*unit, false);
    }
    if (any_explicit) {
        for (const CompilationUnitSymbol* unit : root.compilationUnits) {
            if (!unit->getTimeScale()) {
                fold_global(*unit, true);
            }
        }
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
    bool poisoned  = false;
    bool dumps_vcd = false;
    // Design-wide: can any event variable be retargeted (LRM 15.5.5)? If not, every
    // event names one object for the run and a sensitivity list may be hoisted to a
    // static subscription, which is the fast path. If so, event sensitivity has to
    // stay in the body so each pass re-reads the handle -- a static subscription is
    // issued once from the seed loop and can never move. A `ref` / `output` event
    // formal counts: the callee can retarget the caller's variable.
    struct EventMergeScan : slang::ast::ASTVisitor<EventMergeScan, slang::ast::VisitFlags::AllGood> {
        bool found = false;
        void handle(const slang::ast::AssignmentExpression& a) {
            found = found || a.left().type->isEvent();
            visitDefault(a);
        }
        void handle(const slang::ast::FormalArgumentSymbol& fa) {
            found = found || (fa.direction != slang::ast::ArgumentDirection::In &&
                              fa.getType().getCanonicalType().isEvent());
            visitDefault(fa);
        }
    };
    EventMergeScan merge_scan;
    root.visit(merge_scan);
    const bool events_merge = merge_scan.found;
    // Design-wide: which class properties does some `@` or `wait` in the design wait
    // on, and with which edges (LRM 9.4.2 / 9.4.3)? Each one's object body carries a
    // hidden change-notifier event per waited edge, and the answer has to be complete
    // BEFORE the first class is laid out -- lower_class_type runs on demand from the
    // first reference anywhere under any top, which can precede the `@` that needs
    // the notifier. A design that waits on no property gets an empty table and every
    // class body, every store and every descriptor stays byte-identical.
    WaitedProps waited_props;
    // What a virtual call can run, for the scan to follow one (CalleeReadScan).
    collect_method_overrides(comp, root, waited_props.overrides);
    WaitPropScan wait_prop_scan;
    wait_prop_scan.out = &waited_props;
    root.visit(wait_prop_scan);
    // The design-wide change notifiers the scan asked for: declared by `globals`
    // below, read by every Lowerer.
    SharedNotifiers shared_notifiers;
    // Which classes own an RNG though they declare no rand property (LRM 18.14.2):
    // the receivers of randomize / srandom / get_randstate / set_randstate. The
    // class-side calls are found by walking every class body, which the AST visit
    // alone does not reach for a generic class's specializations.
    RngClasses      rng_classes;
    RngReceiverScan rng_scan;
    rng_scan.out = &rng_classes;
    root.visit(rng_scan);
    // Whether the design calls $dumpvars anywhere (instance, package or class),
    // known before anything lowers (Lowerer::set_design_dumps_vcd).
    struct DumpvarsScan : slang::ast::ASTVisitor<DumpvarsScan, slang::ast::VisitFlags::AllGood> {
        bool found = false;
        void handle(const slang::ast::CallExpression& call) {
            found = found || (call.isSystemCall() && call.getSubroutineName() == "$dumpvars");
            visitDefault(call);
        }
    };
    DumpvarsScan dumpvars_scan;
    root.visit(dumpvars_scan);
    for (const PackageSymbol* pkg : comp.getPackages()) {
        pkg->visit(dumpvars_scan);
    }
    {
        std::vector<const ClassType*> all_classes;
        for (const PackageSymbol* pkg : comp.getPackages()) {
            collect_class_types(*pkg, all_classes);
        }
        for (const CompilationUnitSymbol* unit : root.compilationUnits) {
            collect_class_types(*unit, all_classes);
        }
        for (const InstanceSymbol* top : root.topInstances) {
            collect_class_types(top->body, all_classes);
        }
        for (const ClassType* cls : all_classes) {
            cls->visit(rng_scan);
            cls->visit(dumpvars_scan);
        }
    }
    UnitOwners unit_owners;
    ForeignCalls foreign_calls;
    // Every variable a force / procedural assign targets, before anything lowers:
    // each instance gets its state before any write of it lowers, under any top.
    PcaTargets pca_targets;
    Lowerer::scan_pca_targets(root, pca_targets);
    if (root.topInstances.size() > 1) {
        collect_foreign_calls(root, foreign_calls);
    }
    try {
        Lowerer globals(*module, *result.sources, tick_fs, allow_system);
        globals.set_events_merge(events_merge);
        globals.set_design_dumps_vcd(dumpvars_scan.found);
        globals.set_class_ids(&class_ids);
        globals.set_iface_ids(&iface_ids);
        globals.set_vif_defs(&vif_defs);
        globals.set_pca_targets(&pca_targets);
        globals.set_waited_props(&waited_props);
        globals.set_shared_notifiers(&shared_notifiers);
        globals.set_rng_classes(&rng_classes);
        globals.set_unit_owners(&unit_owners);
        globals.set_foreign_calls(&foreign_calls);
        globals.lower_globals(comp, root);

        std::optional<LowerError> port_needs_flag;
        for (const InstanceSymbol* top : root.topInstances) {
            const std::string prefix = single ? std::string() : std::string(top->name) + ".";
            Lowerer           lw(*module, *result.sources, tick_fs, allow_system);
            lw.set_allow_port_coercion(allow_port_coercion);
            lw.set_merge_ports(!as_written && !partial);
            lw.seed_signals(globals.sigmap());
            lw.set_globals(&globals);
            lw.set_class_ids(&class_ids);
            lw.set_iface_ids(&iface_ids);
            lw.set_vif_defs(&vif_defs);
            lw.set_pca_targets(&pca_targets);
            lw.set_events_merge(events_merge);
            lw.set_design_dumps_vcd(dumpvars_scan.found);
            lw.set_waited_props(&waited_props);
            lw.set_shared_notifiers(&shared_notifiers);
            lw.set_rng_classes(&rng_classes);
            lw.set_unit_owners(&unit_owners);
            lw.set_foreign_calls(&foreign_calls);
            lw.set_inferred_clocks(&inferred_clocks);
            lw.lower_top(*top, prefix);
            // Exported functions resolve in the scope that owns them: the scopes this top
            // walked (its own instances) through `lw`, whose lowered bodies address its own
            // instance state, and the $unit/package ones, which have no instance
            // multiplicity, through the shared `globals` delegation in function_id --
            // so only the first top collects them.
            lw.collect_dpi_exports(comp, /*collect_globals=*/top == root.topInstances.front());
            const std::span<const Diagnostic> recovered = lw.recovered_diags();
            result.diagnostics.insert(result.diagnostics.end(), recovered.begin(), recovered.end());
            poisoned  = poisoned || lw.poisoned();
            dumps_vcd = dumps_vcd || lw.dumps_vcd();
            if (!port_needs_flag) {
                port_needs_flag = lw.port_needs_flag();
            }
        }
        if (port_needs_flag) {
            throw LowerError{ *port_needs_flag };
        }
        if (root.topInstances.empty()) {
            // No top module at all (an interface-only file bound into a package,
            // e.g. uvm-examples/apb_protocol_monitor): the loop above never runs, so
            // nothing would otherwise collect the design's $unit/package DPI exports
            // -- collect_dpi_exports's own "only the first top admits globals" rule
            // has no top to piggyback on. globals.function_id needs no delegation
            // here (globals_ is never set on the globals Lowerer itself), so this
            // reaches build_reserved_body directly, exactly as the per-top delegation
            // path above does.
            globals.collect_dpi_exports(comp, /*collect_globals=*/true);
        }
        // Any package/$unit class-method body still queued (a design with no top
        // instance, or a body the last top's own drain queued) builds now, and the
        // stub warnings it may recover with land before the diagnostics are
        // collected just below.
        globals.finalize_globals();
        const std::span<const Diagnostic> global_diags = globals.recovered_diags();
        result.diagnostics.insert(result.diagnostics.end(), global_diags.begin(), global_diags.end());
        poisoned  = poisoned || globals.poisoned();
        dumps_vcd = dumps_vcd || globals.dumps_vcd();
        // Which interface instances a virtual interface handle can name: every
        // elaborated instance whose body has the same type (definition plus
        // parameter values, LRM 25.9) as some `virtual` declaration's placeholder.
        // The set is design-wide and only complete now, after every top: an
        // instance under one top can be handed to a class the next top constructs.
        for (const VifInstance& inst : vif_defs.insts) {
            const auto type = std::ranges::find_if(
              vif_defs.wanted, [&](const slang::ast::InstanceBodySymbol* w) { return inst.body->hasSameType(*w); });
            if (type != vif_defs.wanted.end()) {
                module->vif_scopes.push_back(
                  { .scope = inst.scope, .type = static_cast<uint32_t>(type - vif_defs.wanted.begin()) });
            }
        }
        // Interface classes (LRM 8.26): the two design-wide extents every
        // descriptor's interface regions are sized to. Only complete now, after
        // every top -- one top can declare an interface a class under the next one
        // implements -- and both stay zero for a design that declares none, which is
        // what keeps such a design's descriptors bit-identical (see docs/design/classes.md).
        module->iface_count      = static_cast<uint32_t>(iface_ids.ids.size());
        module->iface_slot_count = static_cast<uint32_t>(iface_ids.slots.size());
    } catch (const LowerError& e) {
        // A structural failure (an instance, generate block or instance array),
        // which the member walk deliberately does not recover from because
        // continuing would misalign the scope tree. No module is produced.
        result.diagnostics.push_back(e.diagnostic());
        return result;
    }
    // The frontend's output is a design of units; the backend still consumes
    // the flat module, so flatten expands the units back into one
    // (docs/design/modular-compilation.md).
    {
        std::vector<uint32_t>       unit_specs;
        std::unique_ptr<ir::Design> design =
          ir::partition(*module, unit_owners.attribution, ir::stat_on(stats, ir::Stat::Units) ? &unit_specs : nullptr);
        if (ir::stat_on(stats, ir::Stat::Units)) {
            std::fputs(ir::describe_sharing(*design, unit_specs).c_str(), stderr);
        }
        ir::alias_copies(*design);
        // A poisoned module is still analysed (`lint`), and a partial one is an
        // editor's view of one file: both want every process and event control as
        // written.
        if (!as_written && !poisoned && !partial) {
            ir::remove_unread_processes(*design);
            ir::prune_self_waits(*design);
            const bool eager_stat = ir::stat_on(stats, ir::Stat::Eager);
            if (eager_stat) {
                std::fputs(ir::describe_eager(*design).c_str(), stderr);
            }
            std::string sunk;
            ir::sink_eager(*design, eager_stat ? &sunk : nullptr);
            std::fputs(sunk.c_str(), stderr);
        }
        module = ir::flatten(std::move(*design));
    }
    // The dump has to represent every declared signal, and the answer needs the
    // whole design, so it is checked here rather than at the $dumpvars call.
    if (dumps_vcd) {
        const size_t before = result.diagnostics.size();
        for (const ir::InstanceScope& top : module->tops()) {
            check_vcd_scope(*module, top, result.diagnostics);
        }
        poisoned = poisoned || result.diagnostics.size() != before;
    }
    // Same reason, one level up: which callers may reach a function that schedules
    // an event is a whole-call-graph question (LRM 13.4.4).
    {
        const size_t before = result.diagnostics.size();
        check_spawn_roots(*module, !poisoned, result.diagnostics);
        poisoned = poisoned || result.diagnostics.size() != before;
    }
    if (timings != nullptr) {
        timings->analysis_ms += ms_since(t_an);
    }

    // The module is handed back even when poisoned: it is missing the behaviour of
    // every member that failed, so it must never be simulated or emitted, but it
    // IS analysable and that is exactly what `clotho lint` consumes. `ok` is the
    // gate, and it is the only thing standing between a poisoned module and
    // codegen — see the `ok` checks in main() (src/main.cpp).
    result.module = std::move(module);
    result.ok     = !poisoned;

    return result;
}

// How the frontend's text client is configured for one run. A default style is
// what an editor or a test wants: plain text, every field on.
struct DiagStyle {
    // The client that renders every item; null makes a plain one. It must be
    // fresh: slang binds a client to one engine for good, and the Driver's own
    // client already belongs to the Driver's engine.
    std::shared_ptr<slang::TextDiagnosticClient> client;
    // Whether a Clotho item names its code, as slang names a warning's option
    // (`--diag-option`).
    bool show_code = true;
    // The Driver's own engine, which `processOptions` configured with `-W`, `-Werror`,
    // `--error-limit`, `--suppress-warnings` and `--waiver-file`; the design's
    // diagnostics go through it so those options reach them. Null: a fresh engine, for an
    // entry that has no Driver.
    slang::DiagnosticEngine* engine = nullptr;
    // The Driver's `--diag-json` client, or null. slang's own items reach it through
    // `engine`; Clotho's are reported into it by hand (render_through_client).
    slang::DiagnosticClient* json = nullptr;
    // What the `-W` options themselves drew (an unknown warning name), to be shown with
    // the design's diagnostics.
    slang::Diagnostics option_diags;
};

// Whether the Driver's text client colours what it formats. The decision is
// slang's (`--color-diagnostics`, else a terminal on stderr), made inside the
// Driver and held in a client that cannot be asked, so ask by formatting one
// item and looking for an escape.
bool driver_colours(slang::TextDiagnosticClient& driver_client) {
    const slang::Diagnostic   original(slang::DiagCode{}, slang::SourceLocation::NoLocation);
    slang::ReportedDiagnostic probe(original);
    probe.location         = slang::SourceLocation::NoLocation;
    probe.formattedMessage = "probe";
    probe.severity         = slang::DiagnosticSeverity::Error;
    driver_client.clear();
    driver_client.report(probe);
    const bool coloured = driver_client.getString().contains("\x1b[");
    driver_client.clear();

    return coloured;
}

// A client set up as the Driver's is: colour, then every `--diag-*` option, with
// slang's own defaults where the option is unset. Mirrors what
// slang::driver::Driver::processOptions applies to its client.
DiagStyle style_of(slang::driver::Driver& dr) {
    const slang::driver::Driver::Options& o = dr.options;

    DiagStyle style;
    style.client = std::make_shared<slang::TextDiagnosticClient>();
    slang::TextDiagnosticClient& c = *style.client;
    c.showColors(driver_colours(*dr.textDiagClient));
    c.showColumn(o.diagColumn.value_or(true));
    c.setColumnUnit(o.diagColumnUnit.value_or(slang::ColumnUnit::Display));
    c.showLocation(o.diagLocation.value_or(true));
    c.showSourceLine(o.diagSourceLine.value_or(true));
    c.showOptionName(o.diagOptionName.value_or(true));
    c.showIncludeStack(o.diagIncludeStack.value_or(true));
    c.showMacroExpansion(o.diagMacroExpansion.value_or(true));
    c.showAbsPaths(o.diagAbsPaths.value_or(false));
    c.showHierarchyInstance(o.diagHierarchy.value_or(slang::ShowHierarchyPathOption::Auto));
    style.show_code = o.diagOptionName.value_or(true);

    // Every warning shows unless the user says otherwise, as when Clotho had an engine
    // of its own: `-Weverything` goes first, so the user's `-W` options narrow it, and
    // `-Werror` and `--suppress-warnings` apply on top. A fresh engine had no error
    // limit, so the Driver's default of 20 is lifted unless `--error-limit` asks for one.
    // setWarningOptions rebuilds the severity table from the current one, and Clotho's
    // own severity policy is applied after this (apply_severity_policy), so no `-W`
    // option can demote a promotion it makes.
    //
    // The Driver makes a few warnings errors by default (driver/CompatSettings.cpp)
    // that the LRM defines as legal, so their baseline goes back to a warning here,
    // before the user's options: `-Werror=range-oob` still makes one an error. A
    // fresh engine (lower_text) has them as warnings already.
    //  - LRM 11.5.1: a bit-select out of bounds reads x (0 for a 2-state value), a
    //    part-select reads x for each bit out of range, and a write changes only the
    //    bits in range.
    //  - Leftover arguments of $sformat / $sformatf. 21.2.1.1 displays an argument
    //    with no format specification in the default format, and 21.3.3 gives
    //    $sformat $display's specifiers without saying what becomes of an argument
    //    the format does not consume. Read as $display does it, which the runtime
    //    formatter implements (docs/LRM_NOTES.md, note 77).
    for (const slang::DiagCode code : { slang::diag::IndexOOB, slang::diag::RangeOOB, slang::diag::RangeWidthOOB,
                                        slang::diag::FormatTooManyArgs }) {
        dr.diagEngine.setBaselineSeverity(code, slang::DiagnosticSeverity::Warning);
    }
    std::vector<std::string> warning_options{ "everything" };
    warning_options.insert(warning_options.end(), o.warningOptions.begin(), o.warningOptions.end());
    style.option_diags = dr.diagEngine.setWarningOptions(warning_options);
    if (!o.errorLimit.has_value()) {
        dr.diagEngine.setErrorLimit(0);
    }
    style.engine = &dr.diagEngine;
    style.json   = dr.jsonDiagClient.get();

    return style;
}

slang::DiagnosticSeverity to_slang_severity(Severity s) {
    switch (s) {
        case Severity::Note:
            return slang::DiagnosticSeverity::Note;
        case Severity::Warning:
            return slang::DiagnosticSeverity::Warning;
        case Severity::Error:
            return slang::DiagnosticSeverity::Error;
    }

    return slang::DiagnosticSeverity::Error;
}

// Render one Clotho-origin item, then its notes, through the same text client
// slang's own items use, so a refusal gets the same location, source line and
// caret, and the same colour and `--diag-*` settings, as a slang error.
void render_through_client(const Diagnostic&           d,
                           const slang::SourceManager& sm,
                           slang::TextDiagnosticClient& client,
                           bool                         show_code,
                           slang::DiagnosticClient*     json,
                           std::string&                 out) {
    std::string message = d.message;
    if (show_code && !d.code.empty()) {
        message += " [" + d.code + "]";
    }
    // A location inside a macro expansion has no line of its own; slang's text
    // client wants the spelling site, as its engine passes for its own items.
    slang::SourceLocation          at = slang::SourceLocation::NoLocation;
    std::vector<slang::SourceRange> ranges;
    if (d.span.valid()) {
        at = sm.getFullyOriginalLoc(to_slang_location(d.span.start));
        // The IR span's end is SourceLoc{0} for a bare point; a one-character
        // range would underline nothing the caret does not already show.
        if (d.span.end != ir::SourceLoc{ 0 } && d.span.end != d.span.start) {
            const slang::SourceLocation end = sm.getFullyOriginalLoc(to_slang_location(d.span.end));
            if (end.buffer() == at.buffer() && end.offset() > at.offset()) {
                ranges.emplace_back(at, end);
            }
        }
    }

    const slang::Diagnostic     original(slang::DiagCode{}, at);
    slang::ReportedDiagnostic   reported(original);
    reported.location         = at;
    reported.ranges           = ranges;
    reported.formattedMessage = message;
    reported.severity         = to_slang_severity(d.severity);
    client.clear();
    client.report(reported);
    out += client.getString();
    client.clear();
    if (json != nullptr) {
        json->report(reported);
    }

    for (const Diagnostic& note : d.notes) {
        render_through_client(note, sm, client, show_code, json, out);
    }
}

// The lowered module satisfies the IR's typing rules (ir/Verify.h): the backend
// asserts what these rules state and repairs none of it. A module the frontend
// gave up on is half built, so only a usable one is checked.
void assert_well_typed([[maybe_unused]] const LowerResult& result) {
    if (result.ok && result.module != nullptr) {
        ir::assert_well_typed(*result.module, loc_resolver(result));
    }
}

LowerResult lower_compilation(slang::ast::Compilation&       comp,
                              std::shared_ptr<SourceContext> ctx,
                              Timings*                       timings,
                              ir::SystemAccess               allow_system,
                              bool                           partial             = false,
                              DiagStyle                      style               = {},
                              bool                           allow_port_coercion = false,
                              uint32_t                       stats               = 0,
                              bool                           as_written          = false,
                              const LateCheck&               late_check          = {}) {
    const slang::SourceManager* const sm = comp.getSourceManager();
    if (sm == nullptr) {
        LowerResult bare = lower_design(comp,
                                        std::move(ctx),
                                        nullptr,
                                        nullptr,
                                        timings,
                                        allow_system,
                                        partial,
                                        allow_port_coercion,
                                        stats,
                                        as_written);
        assert_well_typed(bare);

        return bare;
    }

    slang::DiagnosticEngine own_engine(*sm);
    slang::DiagnosticEngine& engine = style.engine != nullptr ? *style.engine : own_engine;
    if (style.client == nullptr) {
        style.client = std::make_shared<slang::TextDiagnosticClient>();
    }
    engine.addClient(style.client);
    // What the options themselves drew comes first, as the Driver's would.
    std::vector<Diagnostic> option_items;
    for (const slang::Diagnostic& d : style.option_diags) {
        style.client->clear();
        engine.issue(d);
        if (!style.client->empty()) {
            Diagnostic item = from_slang(engine, d);
            item.rendered   = style.client->getString();
            if (item.severity == Severity::Error) {
                item.reason = ErrorReason::Invocation;
            }
            option_items.push_back(std::move(item));
        }
    }
    LowerResult result = lower_design(comp,
                                      std::move(ctx),
                                      &engine,
                                      style.client,
                                      timings,
                                      allow_system,
                                      partial,
                                      allow_port_coercion,
                                      stats,
                                      as_written);
    result.diagnostics.insert(result.diagnostics.begin(), std::make_move_iterator(option_items.begin()),
                              std::make_move_iterator(option_items.end()));
    assert(std::ranges::all_of(
      result.diagnostics, [](const Diagnostic& d) { return d.severity != Severity::Error || d.reason.has_value(); }));
    assert_well_typed(result);

    if (late_check && result.ok && result.module != nullptr) {
        std::vector<Diagnostic> found = late_check(*result.module);
        std::ranges::move(found, std::back_inserter(result.diagnostics));
    }

    // slang's own items arrive rendered (lower_design harvests them one by one).
    // What is left is Clotho's: lowering guards, post-lowering checks and the
    // driver notices. Items the driver already printed are not rendered again.
    for (Diagnostic& d : result.diagnostics) {
        if (d.rendered.empty() && !d.reported) {
            render_through_client(d, *sm, *style.client, style.show_code, style.json, d.rendered);
        }
    }

    if (g_twin_check && !g_in_twin && !partial && result.ok && result.module != nullptr) {
        twin_check_design(comp, allow_system, allow_port_coercion);
    }
    return result;
}

// Twin mode: lower `comp`'s design again with each of its tops instantiated twice
// and hand it to the installed check (Lower.h). The second compilation reuses the
// first's syntax trees and options and adds one wrapper module, the only top:
//
//     module __clotho_twin; t t (); t __twin_t (); endmodule
//
// with its ports open (an input, output or inout port may be, and slang already
// refuses a top with an interface or `ref` port). Whatever keeps that form from being
// the same design (`$root.t`, a `timescale` the wrapper cannot inherit) skips the
// design, and the reason is counted.
void twin_check_design(slang::ast::Compilation& comp, ir::SystemAccess allow_system, bool allow_port_coercion) {
    using namespace slang::ast;
    constexpr std::string_view wrapper = "__clotho_twin";
    const auto                 skip    = [](std::string why) { ++g_twin_stats.skipped[std::move(why)]; };

    const slang::SourceManager* const sm = comp.getSourceManager();
    if (sm == nullptr) {
        return skip("no source manager");
    }
    const auto tops = comp.getRoot().topInstances;
    if (tops.empty()) {
        return skip("no top-level module");
    }
    std::string                     text;
    std::optional<slang::TimeScale> scale;
    for (size_t k = 0; k < tops.size(); ++k) {
        const InstanceSymbol& top = *tops[k];
        const bool plain = !top.name.empty() && std::ranges::all_of(top.name, [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
        });
        if (!plain) {
            return skip("a top's name needs escaping");
        }
        if (!scale) {
            scale = top.body.getTimeScale();
        }
    }
    if (scale) {
        text += "`timescale " + scale->base.toString() + " / " + scale->precision.toString() + "\n";
    }
    text += "module " + std::string(wrapper) + ";\n";
    // The first copy of a top keeps its module's name, so a hierarchical name that
    // reaches a top (`t.x`, which finds the wrapper's child by upward lookup) still
    // resolves; the second is named for the copy.
    for (size_t k = 0; k < tops.size(); ++k) {
        const std::string def(tops[k]->body.getDefinition().name);
        text += "  " + def + " " + def + " ();\n";
        text += "  " + def + " __twin_" + def + " ();\n";
    }
    text += "endmodule\n";

    CompilationOptions opts = comp.getOptions();
    opts.topModules.clear();
    opts.topModules.emplace(wrapper);
    opts.paramOverrides.clear();
    slang::Bag bag;
    bag.set(opts);
    auto twin = std::make_unique<Compilation>(bag);
    for (const auto& tree : comp.getSyntaxTrees()) {
        twin->addSyntaxTree(tree);
    }
    // The manager is the one the original's trees were read into, which this
    // compilation shares; slang only hands out a const view of it.
    twin->addSyntaxTree(slang::syntax::SyntaxTree::fromText(text, const_cast<slang::SourceManager&>(*sm), "twin"));
    auto ctx = std::make_shared<SourceContext>();
    ctx->borrow_source_manager(sm);
    Compilation& twin_comp = *twin;
    ctx->adopt_compilation(std::move(twin));

    // The twin is not itself twinned.
    struct InTwin {
        InTwin() { g_in_twin = true; }
        ~InTwin() { g_in_twin = false; }
    } in_twin;
    const LowerResult lowered =
      lower_compilation(twin_comp, std::move(ctx), nullptr, allow_system, false, {}, allow_port_coercion, 0);
    if (!lowered.ok || lowered.module == nullptr) {
        const auto bad = std::ranges::find_if(lowered.diagnostics, [](const Diagnostic& d) { return d.severity == Severity::Error; });
        if (bad != lowered.diagnostics.end() && std::getenv("CLOTHO_TWIN_VERBOSE") != nullptr) {
            std::fprintf(stderr, "twin skipped: %s [%s]\n", bad->message.c_str(), bad->code.c_str());
        }
        // The reason is the diagnostic's text with the names it quotes stripped, so
        // designs that fail alike count together.
        std::string why = bad == lowered.diagnostics.end() ? std::string("error") : bad->message;
        for (size_t open = why.find('\''); open != std::string::npos; open = why.find('\'', open + 3)) {
            const size_t close = why.find('\'', open + 1);
            if (close == std::string::npos) {
                break;
            }
            why.replace(open + 1, close - open - 1, "_");
        }
        return skip("the twin form does not elaborate: " + why);
    }
    if (g_twin_check(lowered) == TwinVerdict::Checked) {
        ++g_twin_stats.twinned;
    } else {
        skip("the backend refuses the twin form");
    }
}

// The language version of a design whose command line names none: IEEE 1800-2023,
// the standard Clotho implements (docs/TODO.md). slang's own default is 1800-2017,
// under which a 2023 construct such as std::weak_reference is an error.
constexpr slang::LanguageVersion kLanguageVersion = slang::LanguageVersion::v1800_2023;

// The options of an entry point that has no Driver to build them, as a Driver
// with no `--std` builds them here.
slang::Bag source_options(slang::bitmask<slang::ast::CompilationFlags> flags = slang::ast::CompilationFlags::None) {
    slang::parsing::PreprocessorOptions pre;
    pre.languageVersion = kLanguageVersion;
    slang::parsing::LexerOptions lex;
    lex.languageVersion = kLanguageVersion;
    slang::parsing::ParserOptions parse;
    parse.languageVersion = kLanguageVersion;
    slang::ast::CompilationOptions comp;
    comp.languageVersion = kLanguageVersion;
    comp.flags |= flags;
    slang::Bag options;
    options.set(pre);
    options.set(lex);
    options.set(parse);
    options.set(comp);
    return options;
}

} // namespace

LowerResult lower_files(std::span<const std::string_view> paths,
                        Timings*                          timings,
                        ir::SystemAccess                  allow_system,
                        bool                              allow_port_coercion) {
    const auto t_parse = std::chrono::steady_clock::now();

    // One SourceManager shared across every tree so the Compilation's diagnostics
    // resolve file/line locations for all files. It is heap-allocated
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
    const slang::Bag        options = source_options();
    slang::ast::Compilation comp(options);
    for (const std::string_view path : paths) {
        auto tree = slang::syntax::SyntaxTree::fromFile(path, sm_ref, options);
        if (!tree) {
            LowerResult result;
            result.sources = ctx;
            result.diagnostics.push_back(
              Diagnostic{ .severity = Severity::Error,
                          .origin   = DiagnosticOrigin::Driver,
                          .reason   = ErrorReason::Invocation,
                          .code     = "cannot-read-source",
                          .message  = "cannot read '" + std::string(path) + "': " + std::string(tree.error().second) });
            return result;
        }
        comp.addSyntaxTree(*tree);
    }
    if (timings != nullptr) {
        timings->frontend_ms += ms_since(t_parse);
    }

    LowerResult result = lower_compilation(comp, std::move(ctx), timings, allow_system, false, {}, allow_port_coercion);
    check_design(result,
                 LowerInputs{ .entry               = LowerInputs::Entry::Files,
                              .args                = paths,
                              .allow_system        = allow_system,
                              .allow_port_coercion = allow_port_coercion });
    return result;
}

LowerResult lower_driver(std::unique_ptr<slang::driver::Driver> driver,
                         Timings*                               timings,
                         ir::SystemAccess                       allow_system,
                         PathPrefixMap                          path_prefix_map,
                         bool                                   allow_port_coercion,
                         uint32_t                               stats,
                         bool                                   as_written,
                         LateCheck                              late_check) {
    const auto t_parse = std::chrono::steady_clock::now();

    // The Driver owns source loading (incl. `-f` command files, `-y`/`-v`
    // libraries, globbing), the SourceManager, and the option Bag; we consume the
    // Compilation it produces and keep Clotho's own diagnostic rendering in
    // lower_compilation. Both the Driver (which owns the
    // SourceManager) and the Compilation are handed to the SourceContext so
    // locations stay resolvable after this call returns.
    auto ctx = std::make_shared<SourceContext>();
    ctx->set_path_prefix_map(std::move(path_prefix_map));
    slang::driver::Driver& dr  = *driver;

    // `--std` overrides this in processOptions; without it slang would take its own
    // default.
    dr.languageVersion = kLanguageVersion;

    LowerResult result;
    if (!dr.processOptions()) {
        // The Driver printed the specific option / missing-file errors itself, so
        // this notice carries the failure without saying it a second time.
        ctx->adopt_driver(std::move(driver));
        result.sources = ctx;
        result.diagnostics.push_back(Diagnostic{ .severity = Severity::Error,
                                                 .origin   = DiagnosticOrigin::Driver,
                                                 .reason   = ErrorReason::Invocation,
                                                 .code     = "bad-command-line",
                                                 .message  = "command-line or source-loading error",
                                                 .reported = true });
        return result;
    }

    // Merge every source file into one compilation unit so `` `define `` macros
    // and `$unit` declarations are shared across files (LRM 3.12). Set before
    // parseAllSources, which is where the SourceLoader consumes it.
    dr.options.singleUnit = true;
    if (!dr.parseAllSources()) {
        // Likewise: parseAllSources prints each load error before it fails.
        ctx->adopt_driver(std::move(driver));
        result.sources = ctx;
        result.diagnostics.push_back(Diagnostic{ .severity = Severity::Error,
                                                 .origin   = DiagnosticOrigin::Driver,
                                                 .reason   = ErrorReason::Invocation,
                                                 .code     = "parse-failed",
                                                 .message  = "failed to parse one or more source files",
                                                 .reported = true });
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

    // The design's diagnostics are rendered the way the Driver renders its own, so
    // colour and `--diag-source`, `--diag-column`, `--diag-location`, ... apply to
    // them alike.
    result = lower_compilation(cr,
                               std::move(ctx),
                               timings,
                               allow_system,
                               /*partial=*/false,
                               style_of(dr),
                               allow_port_coercion,
                               stats,
                               as_written,
                               late_check);
    // `--diag-json`: the Driver closes the array and writes the file, or prints it to
    // stdout for `-`. Its own text client has collected the same items a second time;
    // emptied, so the Driver prints none of it and the caller's rendering is the text.
    if (dr.options.diagJson.has_value()) {
        dr.textDiagClient->clear();
        (void)dr.reportDiagnostics(/*quiet=*/true);
    }
    return result;
}

LowerResult lower_sources(std::span<const std::string_view> args,
                          Timings*                          timings,
                          ir::SystemAccess                  allow_system,
                          bool                              allow_port_coercion) {
    auto                   driver = std::make_unique<slang::driver::Driver>();
    slang::driver::Driver& dr     = *driver;
    dr.addStandardArgs();
    // The Driver colours when stderr is a terminal. This entry point takes plain
    // argument lists (tests, tools) and must give plain text unless the list asks
    // for colour with `--color-diagnostics`, which parseCommandLine applies after.
    dr.textDiagClient->showColors(false);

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
                                                 .reason   = ErrorReason::Invocation,
                                                 .code     = "bad-command-line",
                                                 .message  = "command-line or source-loading error",
                                                 .reported = true });
        return result;
    }
    LowerResult result = lower_driver(std::move(driver), timings, allow_system, {}, allow_port_coercion);
    check_design(result,
                 LowerInputs{ .entry               = LowerInputs::Entry::Sources,
                              .args                = args,
                              .allow_system        = allow_system,
                              .allow_port_coercion = allow_port_coercion });
    return result;
}

LowerResult lower_text(std::string_view source,
                       Timings*         timings,
                       ir::SystemAccess allow_system,
                       bool             allow_port_coercion,
                       bool             as_written,
                       uint32_t         stats) {
    const auto t_parse = std::chrono::steady_clock::now();

    // `SyntaxTree::fromText` uses slang's process-wide default SourceManager, so
    // there is nothing to own here — the context borrows it. The Compilation is
    // still adopted so its syntax trees outlive the call alongside it.
    auto                     ctx  = std::make_shared<SourceContext>();
    const slang::Bag         options = source_options();
    auto                     comp    = std::make_unique<slang::ast::Compilation>(options);
    slang::ast::Compilation& cr      = *comp;
    cr.addSyntaxTree(slang::syntax::SyntaxTree::fromText(source, options));
    ctx->borrow_source_manager(cr.getSourceManager());
    ctx->adopt_compilation(std::move(comp));
    if (timings != nullptr) {
        timings->frontend_ms += ms_since(t_parse);
    }

    LowerResult result =
      lower_compilation(cr, std::move(ctx), timings, allow_system, false, {}, allow_port_coercion, stats, as_written);
    check_design(result,
                 LowerInputs{ .entry               = LowerInputs::Entry::Text,
                              .text                = source,
                              .allow_system        = allow_system,
                              .allow_port_coercion = allow_port_coercion });
    return result;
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
    const slang::Bag options = source_options(slang::ast::CompilationFlags::IgnoreUnknownModules);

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

void set_twin_check(TwinCheck check) {
    g_twin_check = std::move(check);
}

const TwinStats& twin_stats() {
    return g_twin_stats;
}

void set_design_check(DesignCheck check) {
    g_design_check = std::move(check);
}

} // namespace clotho

