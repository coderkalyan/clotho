// The call graph of a frozen Module: one typed edge list per function and process. A closure is
// a seed set, the edge kinds it follows and a direction.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "ir/Module.h"

namespace clotho::ir {

// A set of edge kinds is the bitwise or of its members.
enum class EdgeKind : uint8_t {
    Direct      = 1 << 0, // Call, TaskCall
    VirtualHead = 1 << 1, // CallVirtual, TaskCallVirtual: VirtualCallInfo::func only
    VirtualAll  = 1 << 2, // every body the virtual slot or interface slot can hold (LRM 8.20, 8.26)
    ForkChild   = 1 << 3, // Fork
    Pend        = 1 << 4, // StrobePend, ReactivePend
    Monitor     = 1 << 5, // MonitorSet
    DpiExport   = 1 << 6, // from a DPI import to every export, which its C code can call

    // The edges a body states outright. A virtual call contributes its static target, which
    // need not be the body that runs.
    StaticCalls = Direct | VirtualHead | ForkChild,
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

    bool has_edge(FunctionId from, EdgeKind mask) const;
    bool has_edge(const Process& from, EdgeKind mask) const;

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
