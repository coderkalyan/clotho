// The call graph of a frozen Module: the call sites of each function and process, each with its
// kind and the set of bodies it can run. A virtual dispatch has one set however many sites make
// it. A closure is a seed set, the edge kinds it follows and a direction.

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "ir/Module.h"

namespace clotho::ir {

// A set of edge kinds is the bitwise or of its members.
enum class EdgeKind : uint8_t {
    Direct      = 1 << 0, // Call, TaskCall; a call through a virtual interface, every body it can run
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

// What running an instruction can do to the thread that runs it, besides go on.
enum class Stop : uint8_t {
    Run     = 1 << 0, // $finish, $stop, a fatal $fatal
    Thread  = 1 << 1, // `kill`, `$exit`
    Block   = 1 << 2, // `disable` of a block the thread may be in
    Suspend = 1 << 3, // `suspend`
};

// The one Stop `i` can do, or nothing.
std::optional<Stop> stop_of(const Ir& ir, Index i);

// No function.
inline constexpr FunctionId kNoFunction{ UINT32_MAX };

// One instruction of a body that can run other bodies, or one kind of them for a virtual call.
struct CallSite {
    Index     at; // the instruction; invalid for a DPI import's export edge
    SourceLoc loc;
    uint32_t  set; // CallGraph::targets
    EdgeKind  kind;
};

class CallGraph {
public:
    // Every class of a module whose lowering succeeded has a descriptor. In one that is
    // Module::incomplete, a virtual call on a class with none can run nothing.
    explicit CallGraph(const Module& mod);

    // The body's call sites, in instruction order.
    std::span<const CallSite> sites(FunctionId from) const;
    std::span<const CallSite> sites(const Process& from) const;

    // The number of target sets, which CallSite::set indexes.
    size_t set_count() const {
        return sets_.size();
    }

    // What a site can run.
    std::span<const FunctionId> targets(const CallSite& site) const;
    size_t                      set_size(uint32_t set) const {
        return sets_[set].count;
    }

    // The sets that hold `f`, once for each time they do.
    std::span<const uint32_t> sets_of(FunctionId f) const {
        return member_of_.at(static_cast<size_t>(f));
    }

    // Appends the targets of the body's edges in `mask`: instruction order, duplicates kept.
    void callees(FunctionId from, EdgeKind mask, std::vector<FunctionId>& out) const;
    void callees(const Process& from, EdgeKind mask, std::vector<FunctionId>& out) const;

    // Functions reachable from `seeds` over edges in `mask`, seeds included.
    std::vector<bool> reach(std::vector<FunctionId> seeds, EdgeKind mask) const;

    // Functions from which a seed is reachable over edges in `mask`, seeds included.
    std::vector<bool> reached_by(std::span<const FunctionId> seeds, EdgeKind mask) const;

    // Per function, a seed that running it may reach over calls in `mask`, or kNoFunction. A
    // seed reaches itself.
    std::vector<FunctionId> reaching(std::span<const FunctionId> seeds, EdgeKind mask) const;

private:
    // Per key, the values filed under it.
    template<class T>
    struct Grouped {
        std::vector<uint32_t> first; // per key, its first value; one past the last key ends the list
        std::vector<T>        values;

        std::span<const T> at(size_t key) const {
            return std::span{ values }.subspan(first[key], first[key + 1] - first[key]);
        }
    };

    // A function with a site of a set.
    struct Caller {
        uint32_t function;
        EdgeKind kind;
    };

    void build_reverse();

    // A slice of targets_.
    struct Set {
        uint32_t first;
        uint32_t count;
    };

    // Bodies are numbered functions first, then processes.
    size_t                    body_of(const Process& p) const;
    std::span<const CallSite> body_sites(size_t body) const;
    void                      append(size_t body, EdgeKind mask, std::vector<FunctionId>& out) const;

    const Module&           mod_;
    std::vector<CallSite>   sites_;
    std::vector<Set>        sets_;
    std::vector<FunctionId> targets_;
    std::vector<uint32_t>   first_; // per body, its first site; one past the last body ends the list

    // The graph read backwards. Nothing calls a process.
    Grouped<Caller>   callers_;   // per set
    Grouped<uint32_t> member_of_; // per function, the sets
};

// Walks the functions one body after another can run over the edges in `mask`, each function
// once per body however many paths lead to it, and a virtual call's targets expanded once. The
// marks are kept from one body to the next, so a walk costs what it visits.
class BodyWalk {
public:
    BodyWalk(const CallGraph& calls, EdgeKind mask);

    // Calls `visit` on each function a body with the sites `root` can run, until it returns
    // false.
    void from(std::span<const CallSite> root, const std::function<bool(FunctionId)>& visit);

private:
    void follow(std::span<const CallSite> sites);

    const CallGraph&        calls_;
    EdgeKind                mask_;
    uint32_t                walk_ = 0;
    std::vector<uint32_t>   seen_;     // per function, the last walk to reach it
    std::vector<uint32_t>   expanded_; // per target set, the last walk to expand it
    std::vector<FunctionId> pending_;
};

} // namespace clotho::ir
