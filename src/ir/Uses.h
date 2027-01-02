// How a body's instructions name signals, for the passes that ask what a body uses.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "ir/Ir.h"

namespace clotho::ir {

// Calls fn(operand, signal) for each operand of `i` that is a signal or a select of one, other
// than the operand `i` is itself a select of: the user of the select stands for that one.
template<class Fn>
void for_each_signal_use(const Ir& ir, Index i, Fn&& fn) {
    ir.for_each_operand(i, [&](Index op) {
        if (op == select_base(ir, i)) {
            return;
        }
        const Index root = lvalue_root(ir, op).root;
        if (ir.tag(root) == Inst::Tag::Signal) {
            fn(op, static_cast<uint32_t>(ir.payload(root).signal));
        }
    });
}

// Whether the layout handles of virtual interface members count as signals.
enum class LayoutNames : bool { Skip, Count };

// Whether a handle that Ir::rebased visits names a signal.
constexpr bool names_signal(HandleFamily family, LayoutNames layouts) {
    return family == HandleFamily::Signal || (layouts == LayoutNames::Count && family == HandleFamily::Layout);
}

// Given to Ir::rebased, whose switch lists every tag, counts into `count` each naming of a
// signal, in instructions and side tables alike, and appends a signal to `named` when its count
// leaves zero.
class SignalNames final : public HandleMapper {
public:
    SignalNames(LayoutNames layouts, std::vector<uint32_t>& count, std::vector<uint32_t>& named)
      : layouts_(layouts)
      , count_(count)
      , named_(named) {}

    uint32_t map(HandleFamily family, uint32_t handle) override {
        if (names_signal(family, layouts_) && count_[handle]++ == 0) {
            named_.push_back(handle);
        }
        return handle;
    }

private:
    LayoutNames            layouts_;
    std::vector<uint32_t>& count_;
    std::vector<uint32_t>& named_;
};

// Finds the signals that a body names other than by a Signal instruction: in a wait edge, an
// event trigger of an intra-assignment control or of a `->>`, a virtual interface member.
class SideTableSignals {
public:
    SideTableSignals(size_t nsignals, LayoutNames layouts);

    // Starts over for bodies of `nsignals` signals.
    void reset(size_t nsignals);

    // The signals `ir` names in a side table, each once, in the order first named. Valid until
    // the next call.
    const std::vector<uint32_t>& of(const Ir& ir);

private:
    LayoutNames           layouts_;
    std::vector<uint32_t> direct_; // per signal, its Signal instructions; all zero between calls
    std::vector<uint32_t> total_;  // per signal, every naming of it; all zero between calls
    std::vector<uint32_t> named_;
    std::vector<uint32_t> found_;
};

} // namespace clotho::ir
