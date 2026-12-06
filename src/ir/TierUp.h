#pragma once

// A recompile of the design's thunk entries and dispatchers within a run, swapped
// in at a time-step boundary (docs/design/TIERING.md, "Swapping code").

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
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
                                          const SimulationConfig&            config);

    // Waits for a compile still running when the run ended.
    ~TierUp();

    TierUp(const TierUp&)            = delete;
    TierUp& operator=(const TierUp&) = delete;

    // rt_run_config::step_hook, with this as its argument. On the sim thread.
    static void step(void* self);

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
           const SimulationConfig&            config);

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
