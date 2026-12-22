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

// Whether `p` forks, or calls something that does (LRM 13.4.4 allows a fork in a function).
// check_spawn_roots in the frontend reports the same shapes as errors. This is a second check.
bool reaches_fork(const Module& m, const CallGraph& calls, const Process& p) {
    const auto holds_fork = [](const Ir& body) {
        for (uint32_t k = 0; k < body.inst_count(); ++k) {
            if (body.tag(static_cast<Index>(k)) == Inst::Tag::Fork) {
                return true;
            }
        }
        return false;
    };
    if (holds_fork(p.ir)) {
        return true;
    }
    std::vector<FunctionId> seeds;
    calls.callees(p, EdgeKind::StaticCalls, seeds);
    const std::vector<bool> reached = calls.reach(std::move(seeds), EdgeKind::StaticCalls);
    for (size_t f = 0; f < reached.size(); ++f) {
        if (reached[f] && holds_fork(m.function(static_cast<FunctionId>(f)).ir)) {
            return true;
        }
    }
    return false;
}

// LRM 4.4.2.8. Resume-once processes may not suspend or stage NBAs.
std::optional<std::string> resume_once_refusal(const Module&    m,
                                               const CallGraph& calls,
                                               const Process&   p,
                                               std::string_view region,
                                               std::string_view what) {
    const Ir& ir = p.ir;
    if (reaches_fork(m, calls, p)) {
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
    const CallGraph         calls{ m };
    const std::vector<bool> reactive = DesignQueries::find_reactive_fns(m, calls);
    for (size_t k = 0; k < m.function_count(); ++k) {
        if (reactive[k]) {
            const Function& f = m.function(static_cast<FunctionId>(k));
            if (auto refusal = reactive_body_refusal(f.name, f.ir)) {
                return refusal;
            }
        }
    }
    for (const Process& p : m.processes()) {
        std::optional<std::string> refusal;
        if (p.activation == Activation::Observed) {
            refusal = resume_once_refusal(m, calls, p, "Observed", "property evaluation, LRM 4.4.2.5");
        } else if (p.activation == Activation::ReNba) {
            refusal = resume_once_refusal(m, calls, p, "Re-NBA", "clocking block drives, LRM 4.4.2.8");
        }
        if (refusal) {
            return refusal;
        }
    }
    return std::nullopt;
}

} // namespace clotho::ir
