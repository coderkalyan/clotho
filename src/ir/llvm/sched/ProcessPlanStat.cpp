#include <array>
#include <cstdio>

#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

void DesignEmitter::report_process_plan_stat() const {
    constexpr std::array<const char*, static_cast<size_t>(ThunkReason::Count)> names = {
        "thunk",      "event-net",    "not-always",    "no-event-list",   "task-call",
        "fork",       "body-wait",    "body-op",       "deferred-report", "remote-disable",
        "self-write", "needs-thread", "reactive-home", "draws-rng",       "thunks-off",
    };
    std::array<uint64_t, names.size()> reasons = {};
    std::array<uint64_t, 4>            sites   = {}; // by WaitSites
    uint64_t                           live    = 0;
    for (uint32_t k = 0; k < mod_.processes().size(); ++k) {
        const ProcessFacts& pf = facts_.processes[k];
        ++reasons[static_cast<size_t>(plan_->of(k).reason)];
        ++sites[static_cast<size_t>(pf.wait_sites)];
        const bool one = pf.wait_sites == WaitSites::One || pf.wait_sites == WaitSites::InCallee;
        live += one && pf.live_across ? 1 : 0;
    }
    std::fprintf(stderr, "process-plan: %zu processes:", mod_.processes().size());
    for (size_t r = 0; r < names.size(); ++r) {
        std::fprintf(stderr, " %s=%llu", names[r], (unsigned long long)reasons[r]);
    }
    std::fprintf(stderr,
                 "\nprocess-plan: wait sites: never=%llu one=%llu in-callee=%llu several=%llu; "
                 "live across the one wait: %llu\n",
                 (unsigned long long)sites[static_cast<size_t>(WaitSites::Never)],
                 (unsigned long long)sites[static_cast<size_t>(WaitSites::One)],
                 (unsigned long long)sites[static_cast<size_t>(WaitSites::InCallee)],
                 (unsigned long long)sites[static_cast<size_t>(WaitSites::Several)],
                 (unsigned long long)live);
}

} // namespace clotho::ir::backend
