// Where the state of a design lies: a region for each instance, with the signals it defines, and
// one for the signals of no instance.

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "ir/DesignQueries.h"
#include "ir/Module.h"
#include "ir/plan/InstanceTree.h"
#include "ir/plan/StorageLayout.h"

namespace clotho::ir {

// The collector's dirty bytes: one, a card, for each 1 << kGcCardShift bytes of a region that
// holds a class handle, and one, a flag, for each 1 << kGcFlagShift bytes of a signal that holds
// a container of them. The backend checks both against the runtime's.
inline constexpr uint32_t kGcCardShift = 9;
inline constexpr uint32_t kGcFlagShift = 3;

// The fields are, in this order: the signals, the widest alignment first; the waiter-list heads
// of `@(edge vif.sig)` (LRM 25.9), each an event object; the cards; the flags.
struct StateRegion {
    static constexpr uint32_t none = ~0u;

    FieldLayout      fields;
    std::vector<Ref> types; // of the signals
    uint32_t         heads = 0;
    uint32_t         cards = none; // the field
    uint32_t         flags = none; // the field
    uint32_t         instance = none; // the first that has it
};

class StateLayout {
public:
    static constexpr uint32_t none = StateRegion::none;

    // `vif_wait` is DesignFacts::vif_wait. `unneeded` says of each signal whether its own
    // instance can do without storage for it. One that can hold a class handle keeps it: the
    // collector finds handles in state, and a store of one dirties a card.
    StateLayout(const Module&                           mod,
                const InstanceTree&                     tree,
                StorageLayout&                          storage,
                DesignQueries&                          queries,
                std::span<const std::array<bool, 3>>    vif_wait,
                std::span<const uint8_t>                unneeded);

    const StateRegion& root() const {
        return root_;
    }
    // Instances of one definition whose signals are stored alike have the same region, and so do
    // all the instances one type of virtual interface handle can name, whose region has a field
    // for every signal any of them has: code lowered for one instance of a region runs on
    // another, through a handle or as shared code.
    std::span<const StateRegion> regions() const {
        return regions_;
    }
    uint32_t region_of(uint32_t instance) const {
        return region_of_[instance];
    }

    // The signal's field in its region. One without storage has a number past the last field,
    // the same in each instance that has the region.
    uint32_t field(Signal sig) const {
        return places_[static_cast<uint32_t>(sig)].field;
    }
    bool stored(Signal sig) const {
        return places_[static_cast<uint32_t>(sig)].stored;
    }
    // The field of the waiter-list head for an edge, or none.
    uint32_t head(Signal sig, uint32_t edge) const {
        return places_[static_cast<uint32_t>(sig)].heads[edge];
    }
    // The first flag of the signal among its region's, or none.
    uint32_t flag(Signal sig) const {
        return places_[static_cast<uint32_t>(sig)].flag;
    }

private:
    struct Place {
        uint32_t                field  = none;
        bool                    stored = true;
        std::array<uint32_t, 3> heads{ none, none, none };
        uint32_t                flag = none;
    };

    std::vector<StateRegion> regions_;
    std::vector<uint32_t>    region_of_;
    StateRegion              root_;
    std::vector<Place>       places_;
};

} // namespace clotho::ir
