// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// LRM 13.4.4: which statements schedule an event for after their function returns, and which
// threads may not reach one. The compile-time error and the run-time one are both decided
// from these.

#pragma once

#include <optional>

#include "ir/Ir.h"
#include "ir/Module.h"

namespace clotho::ir {

// Whether instruction `i` itself schedules such an event: a nonblocking assignment, `->>`, a
// clocking drive or a `fork`. A blocking `->` acts at once (15.5.1; docs/LRM_NOTES.md, note
// 175).
bool schedules_event(const Module& m, const Ir& ir, Index i);

// The kind of thread that runs `p`.
CallerKind caller_of(const Process& p);

struct CallerDesc {
    const char* name; // "a continuous assignment"
    // Only a `fork` is an error: whether 13.4.4 forbids the rest there is open (#351).
    bool forks_only;
};

const CallerDesc& describe(CallerKind kind);

} // namespace clotho::ir
