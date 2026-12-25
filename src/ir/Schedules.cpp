// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "ir/Schedules.h"

#include <array>

namespace clotho::ir {

bool schedules_event(const Module& m, const Ir& ir, Index i) {
    switch (ir.tag(i)) {
        case Inst::Tag::Fork:
        case Inst::Tag::StoreNb:
        case Inst::Tag::StoreNbDelay:
        case Inst::Tag::StoreNbEvent:
        case Inst::Tag::StoreNbGated:
        case Inst::Tag::HandleCopyNb:
        case Inst::Tag::EventTriggerNb:
        case Inst::Tag::EventTriggerNbEvent:
        case Inst::Tag::EventTriggerNbDelayed:
            return true;
        case Inst::Tag::Store: {
            // A clocking drive (LRM 14.16), which stores its pending flag.
            const Index dst = ir.payload(i).binary.l;
            if (ir.tag(dst) == Inst::Tag::Signal) {
                return m.signal(ir.payload(dst).signal).clocking_pend;
            }
            return ir.tag(dst) == Inst::Tag::IfaceSignal &&
                   m.signal(ir.extra_data<IfaceMember>(ir.payload(dst).op_extra.extra).signal.rep).clocking_pend;
        }
        default:
            return false;
    }
}

CallerKind caller_of(const Process& p) {
    if (p.spawn_root) {
        return CallerKind::Allowed;
    }
    if (p.event_net) {
        return CallerKind::EventControl;
    }
    switch (p.activation) {
        case Activation::PreInit:
            return CallerKind::StaticInit;
        case Activation::Preponed:
            return CallerKind::Sampling;
        case Activation::Observed:
            return CallerKind::Observed;
        case Activation::ReNba:
            return CallerKind::ClockDrive;
        case Activation::Final:
            return CallerKind::Final;
        default:
            // Every remaining shape is a continuous driver: an `assign`, a net-declaration
            // assignment, a gate, a port copy, a wire resolver.
            return CallerKind::Continuous;
    }
}

const CallerDesc& describe(CallerKind kind) {
    static constexpr std::array<CallerDesc, 9> kDescs{ {
      { "an initial or always procedure", false },
      { "a static variable initializer", false },
      { "an assertion sampling process", false },
      { "a process that evaluates a property or samples a covergroup", false },
      { "a clocking block drive", false },
      { "a `final` block", false },
      { "a continuous assignment", false },
      { "an event control expression", true },
      { "a $strobe / $monitor body, which runs in the Postponed region", false },
    } };
    return kDescs[static_cast<size_t>(kind)];
}

} // namespace clotho::ir
