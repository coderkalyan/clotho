// Whether the backend makes each process a thunk, a plain function, or a coroutine.

#pragma once

#include <cstdint>
#include <vector>

#include "ir/Analysis.h"
#include "ir/DesignQueries.h"
#include "ir/Ir.h"
#include "ir/Module.h"

namespace clotho::ir {

// Why a process is a thunk or a coroutine. The ones after EventNet make it a coroutine.
enum class ThunkReason : uint8_t {
    Thunk,
    // A thunk that drives an event net, evaluated inside the writes of its operands.
    EventNet,
    // Not an Activation::Always.
    NotAlways,
    // An `always` with no leading event list.
    NoEventList,
    // Any task call, whether or not the task can wait.
    TaskCall,
    // Any `fork`.
    Fork,
    // A wait anywhere but the leading event list.
    BodyWait,
    // Another op with TagInfo::blocks_thunk.
    BodyOp,
    // A deferred immediate assertion.
    DeferredReport,
    // A `disable` of a block from outside it, on either side.
    RemoteDisable,
    // A blocking write to a signal of its own event list.
    SelfWrite,
    // Calls a subroutine that acts on the thread running it.
    NeedsThread,
    // LRM 24.3.1.
    ReactiveHome,
    // Draws from a random stream of its own, which needs a frame.
    DrawsRng,
    // SimulationConfig::thunk is off.
    ThunksOff,
    // Count of reasons, for histogram sizing.
    Count,
};

struct ProcPlan {
    ThunkReason reason = ThunkReason::NotAlways;
    // The instruction that gave the reason, where one did.
    Index at = kNoIndex;
    // An `always` that may share a thread with others, or run with none: its body is simple,
    // and nothing it calls acts on the thread running it.
    bool no_thread = false;

    bool thunk() const {
        return reason == ThunkReason::Thunk || reason == ThunkReason::EventNet;
    }
};

class ProcessPlan {
public:
    // `thunks` is SimulationConfig::thunk. It leaves event nets as they are.
    ProcessPlan(const Module& m, const DesignFacts& facts, const DesignQueries& queries, bool thunks);

    // By index into Module::processes().
    const ProcPlan& of(uint32_t k) const {
        return plans_[k];
    }

private:
    std::vector<ProcPlan> plans_;
};

} // namespace clotho::ir
