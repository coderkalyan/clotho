// The branch feedback of a design (ir/Feedback.h): which counters its bodies have, and which body
// each Ir is. Instances of a unit run one body, so their Irs share its counters.

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "ir/DesignQueries.h"
#include "ir/Feedback.h"
#include "ir/Module.h"
#include "ir/plan/InstanceTree.h"

namespace clotho::ir {

class FeedbackPlan {
public:
    // A position in map().owners, and in the bodies of that.
    struct Place {
        uint32_t owner = 0;
        uint32_t body  = 0;
    };
    // A counter of an owner.
    struct Counter {
        uint32_t owner = 0;
        uint32_t slot  = 0;
    };
    // The schedule groups. One whose members run in turn, each from its start (`in_turn`), has one
    // counter for all of them.
    struct Groups {
        std::span<const std::vector<uint32_t>> members; // processes
        const std::vector<bool>&               in_turn;
        std::span<const uint32_t>              ordinals; // of each process in its unit
    };

    FeedbackPlan(const Module&                                 mod,
                 const InstanceTree&                           tree,
                 const DesignQueries&                          queries,
                 const Groups&                                 groups,
                 const std::function<std::string(SourceSpan)>& where);

    const feedback::Map& map() const {
        return map_;
    }
    feedback::Map take_map() {
        return std::move(map_);
    }

    // Null for a body that has nothing to count or report.
    const Place* of(const Ir* ir) const {
        const auto it = places_.find(ir);
        return it == places_.end() ? nullptr : &it->second;
    }
    const feedback::Body& body(const Place& place) const {
        return map_.owners[place.owner].bodies[place.body];
    }
    // An instance whose code the owner's is, or InstanceTree::none.
    uint32_t instance(uint32_t owner) const {
        return instances_[owner];
    }
    // The counter of a group's activations.
    std::optional<Counter> group(uint32_t g) const {
        return groups_[g];
    }

    // The counter of the branch that is the `ordinal`th the code generator adds at `inst`
    // (feedback::GenSite). The first lowering of a body makes it.
    Counter gen_site(const Place& place, Index inst, uint32_t ordinal, const std::function<std::string()>& where);

private:
    feedback::Map                                                             map_;
    std::vector<uint32_t>                                                     instances_; // by owner
    ankerl::unordered_dense::map<const Ir*, Place>                            places_;
    std::vector<std::optional<Counter>>                                       groups_;
    std::map<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t>, uint32_t>    gen_; // to the slot
};

} // namespace clotho::ir
