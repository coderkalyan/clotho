// The record of each instance: what the code that instances of a unit share must look up,
// because it differs between them. And its ports: what code that writes a signal needs of the
// signal's waiters, dumping and staging.

#pragma once

#include <array>
#include <cassert>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "ir/Module.h"
#include "ir/plan/InstanceTree.h"
#include "ir/plan/StateLayout.h"
#include "ir/plan/StorageLayout.h"

namespace clotho::ir {

// What records and ports are made of.
enum class Cell : uint8_t { Int32, Int64, Pointer };

constexpr Extent cell_extent(Cell cell) {
    return cell == Cell::Int32 ? Extent{ 4, 4 } : cell == Cell::Int64 ? Extent{ 8, 8 } : kWordExtent;
}

// The kinds of design-wide number a signal can have. TrigPos + e is that of edge e.
enum class IdFamily : uint32_t { Inertial, TrigPos, TrigNeg, TrigAny };
inline constexpr uint32_t kIdFamilies = 4;
inline constexpr uint32_t no_id       = ~0u;

// What one signal needs in its port. Edges are by Edge.
struct PortFacts {
    std::array<bool, 3>           sta{}; // has a static waiter list
    std::array<bool, 3>           dyn{}; // has a dynamic waiter bucket
    std::array<bool, kIdFamilies> id{};
    bool                          dumped = false;
    // A store to it dirties a collector card, which code that reaches it through a binding
    // finds here: the card depends on where the bound signal lies.
    bool card = false;
    // It holds containers of handles, whose flag bytes such code finds here too.
    bool flag = false;
    // Bound to ports of other instances, or a member a handle reaches in another instance: code
    // that reaches it must find one layout whichever signal it is.
    bool                          uniform = false;
    uint32_t                      shadow  = 0; // how many staging fields
    uint32_t                      wake    = 0; // its own wake mask (PortLayout::mask_sta...)
};

inline constexpr uint32_t no_port_elem = ~0u;

// Each member is the position of a cell, or no_port_elem.
struct PortLayout {
    uint32_t          index = 0; // in PortPlan::layouts()
    std::vector<Cell> cells;
    Extent            extent; // of fields()

    std::array<uint32_t, kIdFamilies> id = [] {
        std::array<uint32_t, kIdFamilies> none;
        none.fill(no_port_elem);
        return none;
    }();
    uint32_t                vcd      = no_port_elem;
    uint32_t                card     = no_port_elem; // the address of the card byte
    uint32_t                flag     = no_port_elem; // the address of the first container flag byte
    uint32_t                shadow   = no_port_elem; // the first
    uint32_t                n_shadow = 0;
    std::array<uint32_t, 3> sta{ no_port_elem, no_port_elem, no_port_elem };
    struct Dynamic {
        uint32_t base = no_port_elem;
        uint32_t len  = no_port_elem;
        uint32_t cap  = no_port_elem;
    };
    std::array<Dynamic, 3>  dyn;
    std::array<uint32_t, 3> vif{ no_port_elem, no_port_elem, no_port_elem };
    // Bits: e=static, 3+e=dynamic, 6+e=`<= @` trigger, 9=dumped, 10+e=handle waiters.
    uint32_t                  mask      = no_port_elem;
    static constexpr uint32_t mask_sta  = 0;
    static constexpr uint32_t mask_dyn  = 3;
    static constexpr uint32_t mask_trig = 6;
    static constexpr uint32_t mask_vcd  = 9;
    static constexpr uint32_t mask_vif  = 10; // handle waiters, by edge
    // The wake bits some signal has, and those every signal has, over all signals that code
    // using this layout can reach.
    uint32_t need = ~0u;
    uint32_t all  = 0;

    FieldLayout fields() const;
    // Whether it has the waiter list of a handle for any edge.
    bool handle_waits() const {
        return std::ranges::any_of(vif, [](uint32_t elem) { return elem != no_port_elem; });
    }
};

class PortPlan {
public:
    // `facts` is by signal. `dumps` says whether the design dumps at all. Without `join_wake`,
    // code assumes nothing of the wake bits.
    PortPlan(const Module&              mod,
             const InstanceTree&        tree,
             const StateLayout&         state,
             std::span<const PortFacts> facts,
             bool                       dumps,
             bool                       join_wake);

    std::span<const PortLayout> layouts() const {
        return layouts_;
    }
    // Null for a signal without a port.
    const PortLayout* of(Signal sig) const {
        const Place& place = places_[static_cast<uint32_t>(sig)];
        return place.layout == none ? nullptr : &layouts_[place.layout];
    }
    // Which of its record's ports is the signal's.
    uint32_t position(Signal sig) const {
        return places_[static_cast<uint32_t>(sig)].position;
    }
    // The ports in the record of an instance with this StateLayout region, by layout.
    std::span<const uint32_t> of_region(uint32_t region) const {
        return of_region_[region];
    }

private:
    static constexpr uint32_t none = ~0u;
    struct Place {
        uint32_t layout   = none;
        uint32_t position = none;
    };

    void join_wake_bits(const Module& mod, const InstanceTree& tree, std::span<const PortFacts> facts);

    std::vector<PortLayout>            layouts_;
    std::vector<Place>                 places_;
    std::vector<std::vector<uint32_t>> of_region_;
};

// The parts of a record, in order. What leads is what every body reads, and the ports of a
// definition are at the same place in the record of each of its units.
enum class RecordPart : uint8_t {
    FirstDump,       // the dump index of its first signal
    Shadow,          // its staging struct
    State,           // its state struct
    Block,           // for each process, the first of its nonblocking blocks
    WakeBase,        // its first wake slot
    Port,            // for each signal with one
    IfaceMethod,     // for each of its Module::vif_methods, its own body of the subroutine
    MemberBind,      // for each member of its type that some instance binds, kBindFields of them
    Bind,            // for each signal it imports, kBindFields of them
    FunctionRecord,  // for each function it imports, the record of the instance that has it
    Name,            // its path, a string handle
    DeferGeneration, // for each process (LRM 16.4.2)
    ProcessIndex,    // for each process
    Program,         // which program instance it is (LRM 24.3)
    Disable,         // for each disable target
    Cover,           // for each covergroup type
    SubroutineBlock, // for each function, the first of its nonblocking blocks
    Expect,          // for each `expect`, its queue
    DpiScope,        // for each context import (LRM 35.5.3)
};
inline constexpr size_t kRecordParts = static_cast<size_t>(RecordPart::DpiScope) + 1;

// Of one import: its storage, its owner's record and its port there. The last two are null
// where there is none.
enum class BindField : uint32_t { Storage, Record, Port };
inline constexpr uint32_t kBindFields = 3;

// Which of the RecordPart::Bind fields is `field` of import `k`.
constexpr uint32_t bind_field(uint32_t k, BindField field) {
    return kBindFields * k + static_cast<uint32_t>(field);
}

// Nothing for a port, which has a layout of its own.
constexpr std::optional<Cell> cell_of(RecordPart part) {
    switch (part) {
        case RecordPart::Port:
            return std::nullopt;
        case RecordPart::Shadow:
        case RecordPart::State:
        case RecordPart::IfaceMethod:
        case RecordPart::MemberBind:
        case RecordPart::Bind:
        case RecordPart::FunctionRecord:
        case RecordPart::Name:
        case RecordPart::Expect:
            return Cell::Pointer;
        case RecordPart::DeferGeneration:
            return Cell::Int64;
        case RecordPart::FirstDump:
        case RecordPart::Block:
        case RecordPart::WakeBase:
        case RecordPart::ProcessIndex:
        case RecordPart::Program:
        case RecordPart::Disable:
        case RecordPart::Cover:
        case RecordPart::SubroutineBlock:
        case RecordPart::DpiScope:
            return Cell::Int32;
    }
    assert(false && "a record part has a cell");
    return std::nullopt;
}

class RecordLayout {
public:
    using Counts = std::array<uint32_t, kRecordParts>;

    // `instance` is one that has the record. `ports`, a part of `plan`, has the layout of each port.
    RecordLayout(uint32_t instance, const Counts& counts, std::span<const uint32_t> ports, const PortPlan& plan);

    uint32_t count(RecordPart part) const {
        return counts_[static_cast<size_t>(part)];
    }
    uint32_t field(RecordPart part, uint32_t k = 0) const {
        assert(k < count(part) && "a field the record has");
        return first_[static_cast<size_t>(part)] + k;
    }
    const FieldLayout& fields() const {
        return fields_;
    }
    std::span<const uint32_t> ports() const {
        return ports_;
    }
    uint32_t instance() const {
        return instance_;
    }
    const Counts& counts() const {
        return counts_;
    }

private:
    uint32_t                  instance_ = 0;
    Counts                    counts_{};
    Counts                    first_{};
    std::span<const uint32_t> ports_;
    FieldLayout               fields_;
};

class RecordPlan {
public:
    // Which of the parts that not every design needs this one does.
    struct Uses {
        bool defer     = false;
        bool processes = false;
        bool program   = false;
    };

    // `owned` is how many processes each instance has, `methods` how many of
    // Module::vif_methods it is a target of. `ports` must outlive the plan.
    RecordPlan(const InstanceTree&       tree,
               const StateLayout&        state,
               const PortPlan&           ports,
               std::span<const uint32_t> owned,
               std::span<const uint32_t> methods,
               std::span<const uint32_t> members,
               const Uses&               uses);

    std::span<const RecordLayout> layouts() const {
        return layouts_;
    }
    // The layout of an instance's record, by its position in layouts().
    uint32_t of(uint32_t instance) const {
        return of_[instance];
    }

private:
    std::vector<RecordLayout> layouts_;
    std::vector<uint32_t>     of_;
};

} // namespace clotho::ir
