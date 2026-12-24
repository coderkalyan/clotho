// The call graph of a frozen Module: one typed edge list per function and process. A closure is
// a seed set, the edge kinds it follows and a direction.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <ankerl/unordered_dense.h>

#include "ir/Module.h"

namespace clotho::ir {

struct VirtualCallInfo;

// The bodies a virtual call can dispatch to. Slot numbers are per inheritance hierarchy and
// interface method indices are per method name, so the receiver's static class selects the
// descriptors that count.
class Dispatch {
public:
    explicit Dispatch(const Module& mod);

    // Appends each body once.
    void targets(const VirtualCallInfo& vci, std::vector<FunctionId>& out) const;

private:
    uint32_t type_id(Ref class_ref) const;

    const Module&                                                         mod_;
    ankerl::unordered_dense::map<uint32_t, uint32_t>                      type_ids_;
    ankerl::unordered_dense::map<uint32_t, std::vector<const ClassDesc*>> subclasses_;
    ankerl::unordered_dense::map<uint32_t, std::vector<const ClassDesc*>> implementers_;
};

// A set of edge kinds is the bitwise or of its members.
enum class EdgeKind : uint8_t {
    Direct      = 1 << 0, // Call, TaskCall
    VirtualHead = 1 << 1, // CallVirtual, TaskCallVirtual: VirtualCallInfo::func only
    VirtualAll  = 1 << 2, // every override the receiver's static class can dispatch to (LRM 8.20, 8.26)
    ForkChild   = 1 << 3, // Fork
    Strobe      = 1 << 4, // StrobePend
    Reactive    = 1 << 5, // ReactivePend
    Monitor     = 1 << 6, // MonitorSet
    DpiExport   = 1 << 7, // from a DPI import to every export, which its C code can call

    // The bodies handed to the Postponed or Reactive region.
    Pend = Strobe | Reactive,

    // The edges a body states outright. A virtual call contributes its static target, which
    // need not be the body that runs.
    StaticCalls = Direct | VirtualHead | ForkChild,

    // Every body a call or fork can run.
    Calls = Direct | VirtualAll | ForkChild,
};

constexpr EdgeKind operator|(EdgeKind a, EdgeKind b) {
    return static_cast<EdgeKind>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
}

// Whether the two sets share a kind.
constexpr bool intersects(EdgeKind a, EdgeKind b) {
    return (static_cast<uint8_t>(a) & static_cast<uint8_t>(b)) != 0;
}

class CallGraph {
public:
    explicit CallGraph(const Module& mod);

    // Appends the targets of the body's edges in `mask`: instruction order, duplicates kept.
    void callees(FunctionId from, EdgeKind mask, std::vector<FunctionId>& out) const;
    void callees(const Process& from, EdgeKind mask, std::vector<FunctionId>& out) const;

    // Functions reachable from `seeds` over edges in `mask`, seeds included.
    std::vector<bool> reach(std::vector<FunctionId> seeds, EdgeKind mask) const;

    // Functions from which a seed is reachable over edges in `mask`, seeds included.
    std::vector<bool> reached_by(std::span<const FunctionId> seeds, EdgeKind mask) const;

private:
    struct Edge {
        FunctionId to;
        EdgeKind   kind;
    };

    // Bodies are numbered functions first, then processes.
    size_t                body_of(const Process& p) const;
    std::span<const Edge> edges(size_t body) const;
    void                  append(size_t body, EdgeKind mask, std::vector<FunctionId>& out) const;

    const Module&         mod_;
    std::vector<Edge>     edges_;
    std::vector<uint32_t> first_; // per body, its first edge; one past the last body ends the list
};

} // namespace clotho::ir
