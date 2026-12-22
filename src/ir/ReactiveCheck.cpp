#include "ir/ReactiveCheck.h"

#include <string_view>

#include "ir/DesignQueries.h"

namespace clotho::ir {

namespace {

// Mirrors ReactiveSafetyChecker (lower/Scans.cpp) on the IR.
std::optional<std::string> reactive_body_refusal(const std::string& where, const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        switch (ir.tag(static_cast<Index>(k))) {
            case Inst::Tag::StoreNbDelay:
            case Inst::Tag::StoreNbEvent:
            case Inst::Tag::StoreInertialDelay:
                // TODO: delayed/event NBA in Reactive (LRM 4.4.2.8 does not settle which slot's region commits it).
                return "a delayed or event-controlled nonblocking assignment in "
                       "reactive code (the action block of a concurrent assertion, "
                       "here in '" +
                       where + "') is not supported";
            case Inst::Tag::ExpectWait:
                return "an `expect` inside reactive code (the action block of a "
                       "concurrent assertion) is not supported: it blocks the "
                       "executing process until its property completes, and an "
                       "action block is a zero-time thunk the reactive drain "
                       "resumes exactly once";
            default:
                break;
        }
    }
    return std::nullopt;
}

// LRM 4.4.2.8. Resume-once processes may not suspend or stage NBAs.
std::optional<std::string> resume_once_refusal(DesignQueries&   queries,
                                               const Process&   p,
                                               std::string_view region,
                                               std::string_view what) {
    const Ir& ir = p.ir;
    if (queries.reaches_fork(p)) {
        // LRM 13.4.4.
        return "a fork in a " + std::string(region) + "-region process (" + std::string(what) + ") is not supported";
    }
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        switch (ir.tag(static_cast<Index>(k))) {
            case Inst::Tag::Delay:
            case Inst::Tag::Wait:
                // TODO: suspendable Observed/Re-NBA bodies.
                return "a timing control in a " + std::string(region) + "-region process (" + std::string(what) +
                       ") is not supported";
            case Inst::Tag::StoreNb:
            case Inst::Tag::StoreNbGated:
            case Inst::Tag::StoreNbDelay:
            case Inst::Tag::StoreNbEvent:
            case Inst::Tag::StoreInertialDelay:
            case Inst::Tag::EventTriggerNb:
            case Inst::Tag::EventTriggerNbDelayed:
                // LRM 4.4.2.8, 14.16.
                return "a nonblocking assignment in a " + std::string(region) + "-region process (" +
                       std::string(what) + ") is not supported";
            default:
                break;
        }
    }
    return std::nullopt;
}

} // namespace

std::optional<std::string> check_reactive_code(const Module& m) {
    DesignQueries queries{ m };
    queries.build_reactive_fns();
    for (size_t k = 0; k < m.function_count(); ++k) {
        if (queries.is_reactive_fn(static_cast<FunctionId>(k))) {
            const Function& f = m.function(static_cast<FunctionId>(k));
            if (auto refusal = reactive_body_refusal(f.name, f.ir)) {
                return refusal;
            }
        }
    }
    for (const Process& p : m.processes()) {
        std::optional<std::string> refusal;
        if (p.activation == Activation::Observed) {
            refusal = resume_once_refusal(queries, p, "Observed", "property evaluation, LRM 4.4.2.5");
        } else if (p.activation == Activation::ReNba) {
            refusal = resume_once_refusal(queries, p, "Re-NBA", "clocking block drives, LRM 4.4.2.8");
        }
        if (refusal) {
            return refusal;
        }
    }
    return std::nullopt;
}

} // namespace clotho::ir
