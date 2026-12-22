#include "ir/NeverZ.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <numeric>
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

// The signals in sets that must get one answer. One more member, `other`, stands for all
// storage whose type this pass does not decide, which has room for z.
class Groups {
public:
    explicit Groups(uint32_t nsig)
      : other(nsig)
      , parent_(nsig + 1) {
        std::iota(parent_.begin(), parent_.end(), 0u);
    }

    uint32_t find(uint32_t i) {
        while (parent_[i] != i) {
            parent_[i] = parent_[parent_[i]];
            i          = parent_[i];
        }
        return i;
    }

    void join(uint32_t a, uint32_t b) {
        parent_[find(a)] = find(b);
    }

    const uint32_t other;

private:
    std::vector<uint32_t> parent_;
};

// The member of `groups` whose storage the lvalue `lv` names, or names a part of.
uint32_t group_member(const Module& m, const Groups& groups, const Ir& ir, Index lv) {
    const Index root = lvalue_root(ir, lv).root;
    if (ir.tag(root) != Inst::Tag::Signal) {
        return groups.other;
    }
    const Signal s = ir.payload(root).signal;
    // An unpacked struct or a container has no domain of its own.
    return m.pool.layout(m.signal(s).type).domain == Domain::Four ? static_cast<uint32_t>(s) : groups.other;
}

void join_copies(const Module& m, const Ir& ir, Groups& groups) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        const auto  i = static_cast<Index>(k);
        const auto& p = ir.payload(i);
        if (ir.tag(i) == Inst::Tag::AggCopy) {
            groups.join(group_member(m, groups, ir, p.op_extra.op),
                        group_member(m, groups, ir, ir.extra_data<AggCopyInfo>(p.op_extra.extra).src));
        } else if (ir.tag(i) == Inst::Tag::Ret) {
            // An array is returned into the caller's temporary. A scalar is returned by
            // value: its operand is a load, which names no storage.
            groups.join(group_member(m, groups, ir, p.unary), groups.other);
        }
    }
}

} // namespace

void mark_never_z(Module& m, const DesignFacts& facts, bool elide) {
    const auto nsig = static_cast<uint32_t>(m.signals().size());
    assert(facts.may_z.size() == nsig && "the facts are of this module");
    std::vector<bool> may_z(nsig, true);
    if (elide) {
        Groups groups(nsig);
        for (const Process& p : m.processes()) {
            join_copies(m, p.ir, groups);
        }
        for (uint32_t f = 0; f < m.function_count(); ++f) {
            join_copies(m, m.function(static_cast<FunctionId>(f)).ir, groups);
        }
        // The instances of a unit share its code, which has one layout for all of them.
        for (const std::vector<Signal>& set : facts.unit_twins) {
            for (const Signal s : set) {
                groups.join(static_cast<uint32_t>(s), static_cast<uint32_t>(set.front()));
            }
        }
        std::vector<bool> group_z(nsig + 1, false);
        group_z[groups.find(groups.other)] = true;
        for (uint32_t i = 0; i < nsig; ++i) {
            if (facts.may_z[i] || reached_by_shared_code(m, facts, i)) {
                group_z[groups.find(i)] = true;
            }
        }
        for (uint32_t i = 0; i < nsig; ++i) {
            may_z[i] = group_z[groups.find(i)];
        }
    }
    for (uint32_t i = 0; i < nsig; ++i) {
        const auto s = static_cast<Signal>(i);
        m.set_signal_type(s, m.pool.with_z(m.signal(s).type, may_z[i]));
    }
}

} // namespace clotho::ir
