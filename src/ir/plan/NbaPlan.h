// Where the value of a nonblocking assignment waits for the NBA region.

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "ir/Analysis.h"
#include "ir/Ir.h"
#include "ir/Module.h"
#include "ir/ZLeaves.h"

namespace clotho::ir {

enum class NbaRoute : uint8_t {
    None, // no undelayed nonblocking assignment
    // An optimization of records: a second copy of the storage, which later updates overwrite.
    // Staging is a store to an address known at compile time, and so is the commit. The shadows
    // are emptied before the log and in no order. Two things still see that: an event control on
    // an expression over the variable, and one that an earlier of two updates satisfies.
    Shadow,
    // A record in the log of updates holds the value and the address it goes to. The log is
    // performed in order, so records serve every target. An update that waits for a delay or an
    // event (LRM 9.4.5) is one from the start, and joins the log when it is created.
    Record,
};

// The nonblocking assignments to one leaf (ZLeaves) of a signal, taken together.
struct NbaLeaf {
    NbaRoute route = NbaRoute::None;
    // One of them writes only some bits, and which ones is known only at run time.
    bool partial       = false;
    bool run_time_bits = false;
};

// Updates are performed in the order their assignments were executed (LRM 10.4.2), whatever they
// write. The order of two variables shows where an edge of one releases an update or triggers an
// event, so a variable that such an event control reads is not staged in the shadow.
// All updates of a leaf wait in one place: the route is the leaf's, never one assignment's.
class NbaPlan {
public:
    NbaPlan(const Module& m, const DesignFacts& facts);

    std::span<const NbaLeaf> of(Signal sig) const {
        const ZLeaves::Range r = leaves_.signal(sig);
        return std::span(plan_).subspan(r.first, r.count);
    }
    // The leaf the target `lv` of an assignment in `body` is or lies in, by its position in `of`.
    uint32_t leaf_of(const Ir& body, Index lv) const;
    // How many positions a member of type `type` takes in `of`.
    uint32_t leaf_count(Ref type) const {
        return leaves_.count(type);
    }
    // DesignFacts::releasing.
    bool releases(Signal sig) const {
        return facts_.releasing[static_cast<uint32_t>(sig)];
    }
    // Appends to `key` all that the code of an assignment to the signal depends on here.
    // Instances that assign to different signals share code only if this is the same.
    void add_staging(Signal sig, std::vector<uint64_t>& key) const;

private:
    void scan(const Module& m, const DesignFacts& facts, const Ir& body);
    void join_instances(const Module& m, const DesignFacts& facts);

    ZLeaves              leaves_;
    std::vector<NbaLeaf> plan_; // by leaf
    const DesignFacts&   facts_;
};

// The selects between a variable and a part of it.
struct SelectShape {
    bool element       = false; // of an array
    bool partial       = false; // bits of a packed value
    bool run_time_bits = false; // at a position known only at run time; any single bit counts
};
SelectShape select_shape(const Ir& body, Index lv);

} // namespace clotho::ir
