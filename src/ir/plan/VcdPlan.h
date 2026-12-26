// What `$dumpvars` writes (LRM 21.7), in the order it writes it: the rows of the dump's
// header and the number of each dump variable. The emitter builds its registration table from
// these, and check_backend decides from them which variables the dump cannot write.

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "ir/Module.h"

namespace clotho::ir {

struct VcdStep {
    enum class Kind : uint8_t {
        Module,   // opens the scope of a module instance
        Scope,    // opens a named block, subroutine, generate block or package
        EndScope, //
        Alias,    // a port that shares its target's variable
        Var,      // a signal
    };

    Kind                        kind;
    DumpScope::Kind             scope{}; // Scope
    std::string                 name{};  // Module, Scope
    const InstanceScope::Alias* alias = nullptr;
    Signal                      sig{ 0 }; // Var
    // Var: registered for the aliases of it, with no `$var` line of its own.
    bool hidden = false;
};

struct VcdPlan {
    // The number of each signal's first dump variable, -1 for a signal with none. An array has
    // one variable an element.
    std::vector<int32_t> index;
    // For each scope that numbers a variable, its id and the first number.
    std::vector<std::pair<uint32_t, uint32_t>> scope_first;
    std::vector<VcdStep>                       steps;
};

[[nodiscard]] VcdPlan plan_vcd(const Module& m);

} // namespace clotho::ir
