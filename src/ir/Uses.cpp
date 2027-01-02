#include "ir/Uses.h"

namespace clotho::ir {
SideTableSignals::SideTableSignals(size_t nsignals, LayoutNames layouts)
  : layouts_(layouts) {
    reset(nsignals);
}

void SideTableSignals::reset(size_t nsignals) {
    direct_.assign(nsignals, 0);
    total_.assign(nsignals, 0);
}

const std::vector<uint32_t>& SideTableSignals::of(const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        const auto i = static_cast<Index>(k);
        if (ir.tag(i) == Inst::Tag::Signal) {
            ++direct_[static_cast<uint32_t>(ir.payload(i).signal)];
        }
    }
    named_.clear();
    SignalNames names(layouts_, total_, named_);
    (void)ir.rebased(names);
    found_.clear();
    for (const uint32_t h : named_) {
        if (total_[h] > direct_[h]) {
            found_.push_back(h);
        }
        total_[h] = 0;
    }
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        const auto i = static_cast<Index>(k);
        if (ir.tag(i) == Inst::Tag::Signal) {
            direct_[static_cast<uint32_t>(ir.payload(i).signal)] = 0;
        }
    }

    return found_;
}

} // namespace clotho::ir
