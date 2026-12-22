#include "ir/NeverZ.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <vector>

namespace clotho::ir {

namespace {

// A signal that code compiled for more than one signal reaches by address. That code has one
// layout for all of them, the one of a signal that can hold z.
bool reached_by_shared_code(const Module& m, const DesignFacts& facts, uint32_t i) {
    const SignalInfo& s = m.signals()[i];
    // An output, inout or ref actual: the callee addresses whatever its callers pass.
    if (facts.ptr_arg[i] || s.force_agg) {
        return true;
    }
    // A member some virtual interface names (LRM 25.9).
    if (facts.vif_reachable[i]) {
        return true;
    }
    // The storage a child's port is bound to: the child's code is the same whatever binds it.
    const bool array = std::get<Type>(m.pool.get(s.type)).kind == Type::Kind::UnpackedArray;
    return i < m.port_bound.size() && m.port_bound[i] != 0 && !s.is_event && !array;
}

} // namespace

void mark_never_z(Module& m, const DesignFacts& facts, bool elide) {
    const auto nsig = static_cast<uint32_t>(m.signals().size());
    assert(facts.may_z.size() == nsig && "the facts are of this module");
    std::vector<bool> may_z(nsig, true);
    for (uint32_t i = 0; elide && i < nsig; ++i) {
        may_z[i] = facts.may_z[i] || reached_by_shared_code(m, facts, i);
    }
    // The instances of a unit share its code: what one of them may hold, all may.
    for (const std::vector<Signal>& set : facts.unit_twins) {
        const bool any = std::ranges::any_of(set, [&](Signal s) { return may_z[static_cast<uint32_t>(s)]; });
        for (const Signal s : set) {
            may_z[static_cast<uint32_t>(s)] = any;
        }
    }
    for (uint32_t i = 0; i < nsig; ++i) {
        const auto s = static_cast<Signal>(i);
        m.set_signal_type(s, m.pool.with_z(m.signal(s).type, may_z[i]));
    }
}

} // namespace clotho::ir
