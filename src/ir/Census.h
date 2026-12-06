#pragma once

// Steady-state census (experiment only, branch steady-census): which executed IR
// instructions compute values that never change over a window of the run.
//
// The backend gives every body of an owner (the code one unit holds) two u64
// counters per instruction: executions, and changes (for a value: executions
// whose value differed from the previous one at that site; for a store: executions
// that changed memory). Stores report the storage they changed, and loads and
// stores the storage they touch, by address, so a load's signal can be checked
// for changes the load site did not see. The host snapshots every counter at the
// first time-step boundary past each window start and reports after the run.
//
// Speculation proof of concept (same branch): the census writes the loads that
// fold and the stores that are redundant, with the loads' values
// (CLOTHO_CENSUS_SPEC). A later run tags those loads and stores while lowering
// (CLOTHO_SPEC_FILE), and with CLOTHO_SPEC_APPLY its tier-up recompile replaces
// the tagged loads with their values (apply_speculation).

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Ir.h"

namespace clotho::ir::census {

enum class ValKind : uint8_t {
    None,   // a statement: no value
    LValue, // a place derivation (signal, select): no code of its own
    Const,  // a value the lowering produced as an LLVM constant
    Unprof, // a value of a shape the census does not compare (string, aggregate)
    Prof,   // a profiled value
};

enum class BodyClass : uint8_t { Comb, Clocked, Other, Function };

struct InstInfo {
    Inst::Tag tag      = Inst::Tag{};
    ValKind   vk       = ValKind::None;
    bool      pure     = false;
    bool      is_load  = false;
    bool      is_store = false;
    // Lowering emitted a counter for it.
    bool counted = false;
    // Value operands, plus the result values of a select_lazy's arms and a loop's predicate.
    std::vector<uint32_t> deps;
    // A profiled value's parts (mm, z, fp as present): bit width each, and
    // whether the part is floating point (its global holds the bit pattern).
    std::vector<uint32_t> part_bits;
    std::vector<uint8_t>  part_fp;
};

struct Body {
    uint32_t              owner   = 0;
    uint8_t               kind    = 0; // 0 process, 1 function
    uint32_t              ordinal = 0;
    std::string           where;
    BodyClass             cls  = BodyClass::Other;
    bool                  swap = false; // a member of a group the tier-up swaps
    uint32_t              base = 0; // owner-relative index of instruction 0's count
    std::vector<InstInfo> insts;
};

struct Owner {
    std::string symbol;
    uint32_t    counters = 0;
};

struct Map {
    std::vector<Owner> owners;
    std::vector<Body>  bodies;
};

// A load or store site's id for the address hooks.
inline uint64_t site_id(uint32_t owner, uint32_t slot) {
    return (static_cast<uint64_t>(owner) << 32) | slot;
}

// The name of the global that holds part `k` of the last value instruction `inst`
// of census body `body` produced.
std::string value_global(uint32_t body, uint32_t inst, size_t k, uint32_t bits);

// Host side, all on the sim thread.
void arm(uint64_t t1, uint64_t t2, std::vector<uint64_t*> arrays, std::vector<uint32_t> sizes);
void step(void*); // rt_run_config::step_hook
// `lookup` finds a JIT symbol's address (null when absent), for the speculation
// file (env CLOTHO_CENSUS_SPEC).
std::string report(const Map& map, const std::function<const void*(const std::string&)>& lookup);

} // namespace clotho::ir::census

extern "C" void clotho_census_write(void* addr);
extern "C" void clotho_census_addr(uint64_t site, void* addr);
// Guard experiment: a guarded signal changed while its watch flag was set.
extern "C" void clotho_spec_fire(uint32_t key);
