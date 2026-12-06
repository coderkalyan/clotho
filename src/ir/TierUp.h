#pragma once

// A recompile of the design's thunk entries and dispatchers within a run, swapped
// in at a time-step boundary (docs/design/TIERING.md, "Swapping code").

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <llvm/ExecutionEngine/Orc/JITTargetMachineBuilder.h>
#include <llvm/ExecutionEngine/Orc/LLJIT.h>

#include "ir/LlvmBackend.h"

namespace clotho::ir {

class TierUp {
public:
    // Ready to run beside the design `jit` has linked: the wake table, the first
    // compilation of each of `entries` and each owner's counters looked up.
    // `target` generates the recompile's code; `bitcode` is every module's,
    // unoptimized. Null, with the reason on errs(), when a lookup fails, which
    // means the backend did not define what it promised.
    static std::unique_ptr<TierUp> create(llvm::orc::LLJIT&                  jit,
                                          llvm::orc::JITTargetMachineBuilder target,
                                          std::vector<ModuleBitcode>         bitcode,
                                          std::vector<SwapEntry>             entries,
                                          const feedback::Map&               map,
                                          const SimulationConfig&            config,
                                          spec::Design                       spec,
                                          const stability::Layout&           layout);

    // Waits for a compile still running when the run ended.
    ~TierUp();

    TierUp(const TierUp&)            = delete;
    TierUp& operator=(const TierUp&) = delete;

    // rt_run_config::step_hook, with this as its argument. On the sim thread.
    static void step(void* self);

    // Experiment: this run's stability sampler, for CLOTHO_SPEC_LIVE.
    void set_sampler(const stability::Sampler* sampler) {
        spec_sampler_ = sampler;
    }

private:
    // One `clotho.wake` slot (StateLayout's wake_ty).
    struct Slot {
        uint64_t word;
        void*    handle;
        void*    entry;
        void*    record;
    };
    static_assert(sizeof(Slot) == 32, "a wake slot is a word and three pointers");

    enum class State : uint8_t { Waiting, Compiling, Installed, Off };

    TierUp(llvm::orc::LLJIT&                  jit,
           llvm::orc::JITTargetMachineBuilder target,
           const feedback::Map&               map,
           const SimulationConfig&            config,
           const stability::Layout&           layout);

    // Snapshot the counters, then compile: on a thread of its own, or under
    // stress here, so the swap lands at this boundary.
    void start();
    // Compile every unit with an entry into one JITDylib and look the entries up
    // (new_), or say why not (error_). Touches nothing the design runs on.
    void compile();
    // Point every slot that holds a first-compilation entry at its recompile.
    void install();
    // Under stress: point the installed slots at the other compilation.
    void alternate();
    // Guard experiment (ir/SpecSites.h): on the sim thread, decide which sites
    // assume which value; at install, check memory still holds them; on a fire,
    // point every swapped slot back at its first compilation.
    void        plan_spec_sites();
    bool        check_spec_values();
    static void on_fire(void* self, uint32_t site);
    static void on_watch(void* self, uint32_t site);
    // The address each site reaches in each instance, or empty when one cannot be found.
    std::vector<const uint8_t*> site_addresses(uint32_t site);
    llvm::APInt                 read_value(const uint8_t* addr, uint32_t bits) const;

    llvm::orc::LLJIT&                  jit_;
    llvm::orc::JITTargetMachineBuilder target_;
    std::vector<ModuleBitcode>         bitcode_;
    std::vector<SwapEntry>             entries_;
    const feedback::Map&               map_;
    std::vector<const uint64_t*>       counters_;
    feedback::Profile                  profile_;
    const uint64_t                     after_;
    const bool                         stress_;
    const bool                         stats_;
    // Compile threads (SimulationConfig::compile_jobs; 0 is the machine's).
    const unsigned jobs_;
    // Speculation proof of concept (CLOTHO_SPEC_APPLY): what the recompile replaced,
    // and the steps and time after the install.
    const bool                            spec_apply_;
    SpecStats                             spec_;
    std::chrono::steady_clock::time_point install_t_{};
    std::chrono::steady_clock::time_point last_t_{};
    uint64_t                              install_steps_ = 0;

    spec::Design             spec_design_;
    const stability::Layout& spec_layout_;
    spec::Plan               spec_plan_;
    spec::Stats              spec_stats_;
    // Per speculated site: its addresses, for the check at install.
    std::unordered_map<uint32_t, std::vector<const uint8_t*>> spec_addrs_;
    uint64_t                                                  spec_fires_      = 0;
    uint32_t                                                  spec_first_fire_ = 0;
    uint64_t                                                  spec_fire_step_  = 0;
    bool                                                      spec_reverted_   = false;
    // Watch mode: per site, the first step its compare saw a different value (0: none).
    std::vector<uint64_t>      spec_watched_;
    const stability::Sampler* spec_sampler_ = nullptr;
    uint64_t             spec_watch_calls_ = 0;

    Slot*    slots_   = nullptr;
    uint64_t n_slots_ = 0;
    // Parallel to entries_: the first compilation's address and the recompile's.
    std::vector<void*> old_;
    std::vector<void*> new_;

    State             state_ = State::Waiting;
    uint64_t          steps_ = 0;
    std::thread       thread_;
    std::atomic<bool> done_{ false };
    // Set when the run ends: a compile still running skips the units not started.
    std::atomic<bool> cancel_{ false };
    std::string       error_;
    double            compile_ms_ = 0.0;

    // The slots install() repointed and the entry each holds (index into entries_).
    std::vector<std::pair<Slot*, size_t>> swapped_;
    bool                                  on_new_       = false;
    uint64_t                              alternations_ = 0;
};

} // namespace clotho::ir
