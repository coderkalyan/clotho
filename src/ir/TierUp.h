#pragma once

// A recompile of the whole design within a run, laid out by the run's own
// counters and swapped in at a time-step boundary by patching every function of
// the first compilation to jump to its copy (docs/design/TIERING.md, "Swapping
// code").

#include <array>
#include <atomic>
#include <cstdint>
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
    // Ready to run beside the design `jit` has linked, whose counter arrays it looks
    // up. `target` generates the recompile's code; `inputs` is every module's
    // unoptimized bitcode and coroutine parts. Null, with the reason on errs(), on a
    // host whose code it cannot patch, or when a lookup fails, which means the
    // backend did not define what it promised.
    static std::unique_ptr<TierUp> create(llvm::orc::LLJIT&                  jit,
                                          llvm::orc::JITTargetMachineBuilder target,
                                          RecompileInputs                    inputs,
                                          const feedback::Map&               map,
                                          const SimulationConfig&            config);

    // Stops a compile still running when the run ended, at the next module.
    ~TierUp();

    TierUp(const TierUp&)            = delete;
    TierUp& operator=(const TierUp&) = delete;

    // rt_run_config::step_hook, with this as its argument, on the sim thread.
    // Non-zero when it changed which code runs.
    static int32_t step(void* self);

private:
    // The jump written over the entry of one function of the first compilation,
    // and the bytes it replaces.
    struct Patch {
        uint8_t*               at = nullptr;
        std::array<uint8_t, 5> jump{};
        std::array<uint8_t, 5> original{};
    };

    enum class State : uint8_t { Waiting, Compiling, Installed, Off };

    TierUp(llvm::orc::LLJIT&                  jit,
           llvm::orc::JITTargetMachineBuilder target,
           RecompileInputs                    inputs,
           const feedback::Map&               map,
           const SimulationConfig&            config);

    // Snapshot the counters, then compile: on a thread of its own, or under stress
    // here, so the swap lands at this boundary.
    void start();
    // Compile every module into one JITDylib and pair each function of the first
    // compilation with its copy (patches_), or say why not (error_). Touches
    // nothing the design runs on.
    void compile();
    // Write each patch's jump (`on`) or its original bytes back.
    void set_patched(bool on);

    llvm::orc::LLJIT&                  jit_;
    llvm::orc::JITTargetMachineBuilder target_;
    RecompileInputs                    inputs_;
    const feedback::Map&               map_;
    std::vector<const uint64_t*>       counters_;
    feedback::Profile                  profile_;
    const uint64_t                     after_;
    const bool                         stress_;
    const bool                         stats_;
    // Compile threads (SimulationConfig::compile_jobs; 0 is the machine's).
    const unsigned jobs_;
    // The run's pipeline (SimulationConfig::o3), which the recompile uses too.
    const bool o3_;

    State             state_ = State::Waiting;
    uint64_t          steps_ = 0;
    std::thread       thread_;
    std::atomic<bool> done_{ false };
    // Set when the run ends: a compile still running skips the modules not started.
    std::atomic<bool> cancel_{ false };
    std::string       error_;
    double            compile_ms_ = 0.0;

    std::vector<Patch> patches_;
    // Functions the recompile defines; coroutine parts left on the first
    // compilation because their frames might differ.
    uint64_t functions_    = 0;
    uint64_t coro_kept_    = 0;
    bool     patched_      = false;
    uint64_t alternations_ = 0;
    // Under stress, the step whose boundary alternates the compilations next.
    uint64_t next_alternation_ = 0;
};

} // namespace clotho::ir
