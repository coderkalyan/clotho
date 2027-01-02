#include "ir/plan/ProcessPlan.h"

#include <algorithm>

namespace clotho::ir {
namespace {

// The reason the instruction `i`, a ProcessFacts::shape_blocker, keeps today's lowering from
// making its process a thunk.
ThunkReason blocker_reason(const Ir& ir, Index i) {
    switch (const Inst::Tag t = ir.tag(i)) {
        case Inst::Tag::Fork:
            return ThunkReason::Fork;
        case Inst::Tag::Severity:
            return ThunkReason::DeferredReport;
        case Inst::Tag::NamedBlock:
        case Inst::Tag::DisableRemote:
            return ThunkReason::RemoteDisable;
        case Inst::Tag::Store:
        case Inst::Tag::AggCopy:
            return ThunkReason::SelfWrite;
        default:
            if (tag_info(t).calls) {
                return ThunkReason::TaskCall;
            }
            return tag_info(t).suspends ? ThunkReason::BodyWait : ThunkReason::BodyOp;
    }
}

} // namespace

ProcessPlan::ProcessPlan(const Module& m, const DesignFacts& facts, const DesignQueries& queries, bool thunks) {
    const auto all = m.processes();
    plans_.resize(all.size());
    for (uint32_t k = 0; k < all.size(); ++k) {
        const Process&      p    = all[k];
        const ProcessFacts& pf   = facts.processes[k];
        ProcPlan&           plan = plans_[k];
        if (!pf.simple_always) {
            if (p.activation != Activation::Always) {
                plan.reason = ThunkReason::NotAlways;
            } else if (p.wait_events.empty()) {
                plan.reason = ThunkReason::NoEventList;
            } else {
                plan.reason = blocker_reason(p.ir, pf.shape_blocker);
                plan.at     = pf.shape_blocker;
            }
            continue;
        }
        if (queries.proc_needs_thread(p)) {
            plan.reason = ThunkReason::NeedsThread;
            continue;
        }
        plan.no_thread = true;
        // A body that draws a random number needs a frame for the stream, and a named event has
        // a waiter list of its own. Such a net is an ordinary continuous process.
        const bool draws = queries.proc_draws_rng(k);
        if (p.event_net && !draws && std::ranges::none_of(p.wait_events, [&](const WaitEvent& w) {
                return w.handle != kNoWaitHandle || w.inst != kNoWaitHandle || m.signal(w.signal).is_event;
            })) {
            plan.reason = ThunkReason::EventNet;
        } else if (!thunks) {
            plan.reason = ThunkReason::ThunksOff;
        } else if (p.reactive_home) {
            // A thunk's handle cannot be tagged both as a thunk and as reactive.
            plan.reason = ThunkReason::ReactiveHome;
        } else if (draws) {
            plan.reason = ThunkReason::DrawsRng;
        } else {
            plan.reason = ThunkReason::Thunk;
        }
    }
}

} // namespace clotho::ir
