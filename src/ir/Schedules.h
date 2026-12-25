// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// LRM 13.4.4: which statements schedule an event for after their function returns, and which
// threads may not reach one. The compile-time error and the run-time one are both decided
// from these.

#pragma once

#include <cstdint>
#include <vector>

#include "ir/Ir.h"
#include "ir/Module.h"

namespace clotho::ir {

// Whether instruction `i` itself schedules such an event: a nonblocking assignment, `->>`, a
// clocking drive or a `fork`. A blocking `->` acts at once (15.5.1; docs/LRM_NOTES.md, note
// 175).
bool schedules_event(const Module& m, const Ir& ir, Index i);

// Whether a thread that may not schedule is stopped at instruction `i`: in a function it
// calls, at any statement schedules_event names; in its own body, only at a `fork`. A `final`
// block's body is a function's (LRM 9.2.3), so the caller passes `in_function` for it.
bool forbidden_in(const Module& m, const Ir& ir, Index i, bool in_function);

struct CallerDesc {
    const char* name; // "a continuous assignment"
    // Only a `fork` is an error: whether 13.4.4 forbids the rest there is open (#351).
    bool forks_only;
};

const CallerDesc& describe(CallerKind kind);

// A call, or a statement, that breaks LRM 13.4.4 however the run goes.
struct ScheduleViolation {
    enum Reason : uint8_t {
        CertainCall,   // a thread that may not schedule is certain to
        ForkingExport, // a subroutine that forks is exported through DPI, unsupported (#336)
    };

    Reason     reason;
    CallerKind kind; // the thread that makes the call; Unset for an export
    SourceLoc  at;   // the call
    SourceLoc  site; // the statement that schedules, `at` itself when the thread writes it
};

// The one pass over LRM 13.4.4: returns every certain violation and marks in `m` what the
// run must check.
std::vector<ScheduleViolation> check_schedules(Module& m);

} // namespace clotho::ir
