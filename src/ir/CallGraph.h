// The call graph of a frozen Module: one typed edge list per function and process. A closure is
// a seed set, the edge kinds it follows and a direction.

#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "ir/Module.h"

namespace clotho::ir {

using EdgeMask = uint8_t;

enum EdgeKind : EdgeMask {
    kDirect      = 1 << 0, // Call, TaskCall
    kVirtualHead = 1 << 1, // CallVirtual, TaskCallVirtual: VirtualCallInfo::func only
    kVirtualAll  = 1 << 2, // every override the receiver's static class can dispatch to (LRM 8.20, 8.26)
    kForkChild   = 1 << 3, // Fork
    kStrobe      = 1 << 4, // StrobePend
    kReactive    = 1 << 5, // ReactivePend
    kMonitor     = 1 << 6, // MonitorSet
    kDpiExport   = 1 << 7, // from a DPI import to every export, which its C code can call
};

// The bodies handed to the Postponed or Reactive region.
inline constexpr EdgeMask kPend = kStrobe | kReactive;

// The edges a body states outright. A virtual call contributes its static target, which need not
// be the body that runs.
inline constexpr EdgeMask kStaticCalls = kDirect | kVirtualHead | kForkChild;

// Every body a call or fork can run.
inline constexpr EdgeMask kCalls = kDirect | kVirtualAll | kForkChild;

class CallGraph {
public:
    explicit CallGraph(const Module& mod);

    // Appends the targets of the body's edges in `mask`: instruction order, duplicates kept.
    void callees(FunctionId from, EdgeMask mask, std::vector<FunctionId>& out) const;
    void callees(const Process& from, EdgeMask mask, std::vector<FunctionId>& out) const;

    bool has_edge(FunctionId from, EdgeMask mask) const;
    bool has_edge(const Process& from, EdgeMask mask) const;

    // Functions reachable from `seeds` over edges in `mask`, seeds included.
    std::vector<bool> reach(std::vector<FunctionId> seeds, EdgeMask mask) const;

    // Functions from which a seed is reachable over edges in `mask`, seeds included.
    std::vector<bool> reached_by(std::span<const FunctionId> seeds, EdgeMask mask) const;

private:
    struct Edge {
        FunctionId to;
        EdgeKind   kind;
    };

    // Bodies are numbered functions first, then processes.
    size_t                body_of(const Process& p) const;
    std::span<const Edge> edges(size_t body) const;
    void                  append(size_t body, EdgeMask mask, std::vector<FunctionId>& out) const;

    const Module&         mod_;
    std::vector<Edge>     edges_;
    std::vector<uint32_t> first_; // per body, its first edge; one past the last body ends the list
};

} // namespace clotho::ir
