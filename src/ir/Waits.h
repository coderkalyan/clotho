// Where a thread can wait: the language's rules, whatever the backend can lower.

#pragma once

#include "ir/Analysis.h"
#include "ir/CallGraph.h"
#include "ir/Module.h"

namespace clotho::ir {

// Fills BodyFacts::parks for every function and process of `facts`, and ProcessFacts::wait_sites
// and ::live_across. `facts` has one entry per process and function of `m`.
void find_waits(const Module& m, const CallGraph& calls, DesignFacts& facts);

} // namespace clotho::ir
