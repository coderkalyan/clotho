// Whether a process can change, while it runs, something on its own sensitivity list. Processes
// that share a list run under one wake flag (fused groups and schedule groups), so a member
// that does would not wake the members that ran before it (LRM 9.4.2).

#pragma once

#include <vector>

#include "ir/CallGraph.h"
#include "ir/Module.h"

namespace clotho::ir {

// Per process of `m`, over its body and every body it can run: whether it may write a signal of
// its list, or trigger a named event while its list has one, other than by a nonblocking or
// delayed assignment. False is certain; true may not be, since any use of a signal that is not
// known to be a read counts. `candidates` selects the processes to answer for; the rest are
// false.
std::vector<bool> writes_own_list(const Module& m, const CallGraph& calls, const std::vector<bool>& candidates);

} // namespace clotho::ir
