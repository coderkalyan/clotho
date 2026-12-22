#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

void DesignEmitter::report_comb_fuse_stat() const {
    const auto all = mod_.processes();
    uint64_t   counts[static_cast<size_t>(CombFuse::Count)] = {};
    uint64_t   always = 0, singleton_eligible = 0;
    for (uint32_t k = 0; k < all.size(); ++k) {
        if (all[k].activation != Activation::Always) {
            continue;
        }
        ++always;
        const CombFuse v = facts_.processes[k].comb_fuse;
        counts[static_cast<size_t>(v)]++;
        if (v == CombFuse::Eligible && sched_state_.groups[sched_state_.group_of[k]].size() == 1) {
            ++singleton_eligible;
        }
    }
    std::fprintf(stderr,
                 "comb-fuse: %llu/%llu always procs eligible (%llu unfused singletons); "
                 "excluded: not-simple=%llu edge=%llu impure=%llu call=%llu nba=%llu "
                 "write=%llu read!sens=%llu\n",
                 (unsigned long long)counts[static_cast<size_t>(CombFuse::Eligible)],
                 (unsigned long long)always, (unsigned long long)singleton_eligible,
                 (unsigned long long)counts[static_cast<size_t>(CombFuse::NotSimpleAlways)],
                 (unsigned long long)counts[static_cast<size_t>(CombFuse::EdgeSensitive)],
                 (unsigned long long)counts[static_cast<size_t>(CombFuse::ImpureOp)],
                 (unsigned long long)counts[static_cast<size_t>(CombFuse::HasCall)],
                 (unsigned long long)counts[static_cast<size_t>(CombFuse::NbaWrite)],
                 (unsigned long long)counts[static_cast<size_t>(CombFuse::UnsupportedWrite)],
                 (unsigned long long)counts[static_cast<size_t>(CombFuse::ReadOutsideSens)]);
    if (!sched_state_.comb_group_sizes.empty()) {
        uint64_t members = 0, mx = 0;
        for (const uint32_t s : sched_state_.comb_group_sizes) {
            members += s;
            mx = std::max<uint64_t>(mx, s);
        }
        std::fprintf(stderr, "comb-fuse: %zu comb groups, %llu members (max %llu): ",
                     sched_state_.comb_group_sizes.size(), (unsigned long long)members,
                     (unsigned long long)mx);
        std::vector<uint32_t> sorted(sched_state_.comb_group_sizes.begin(), sched_state_.comb_group_sizes.end());
        std::sort(sorted.rbegin(), sorted.rend());
        for (size_t i = 0; i < sorted.size() && i < 24; ++i) {
            std::fprintf(stderr, "%u ", sorted[i]);
        }
        std::fprintf(stderr, "%s\n", sorted.size() > 24 ? "..." : "");
        std::fprintf(stderr,
                     "comb-fuse: %u gated members, %u left out for want of a trigger bit (per unit)\n",
                     sched_state_.comb_gated,
                     sched_state_.comb_evicted);
    }
}

} // namespace clotho::ir::backend
