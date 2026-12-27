// What `$dumpvars` writes (LRM 21.7), in the order it writes it: the rows of the dump's
// header and the number of each dump variable. The emitter builds its registration table from
// these, and check_backend refuses the dump for what `refusal` says.

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ir/Module.h"

namespace clotho::ir {

// Opens the scope of a module instance.
struct VcdModule {
    std::string name;
};

// Opens a named block, subroutine, generate block or package.
struct VcdScope {
    DumpScope::Kind kind;
    std::string     name;
};

struct VcdEndScope {};

// A port that shares its target's variable.
struct VcdAlias {
    std::reference_wrapper<const InstanceScope::Alias> alias;
};

// A signal the dump writes.
struct VcdVar {
    Signal sig;
    // The number of its first dump variable.
    uint32_t index;
    // Registered for the aliases of it, with no `$var` line of its own.
    bool hidden;
};

using VcdStep = std::variant<VcdModule, VcdScope, VcdEndScope, VcdAlias, VcdVar>;

struct VcdPlan {
    // The number of each signal's first dump variable, -1 for a signal with none. An array has
    // one variable an element.
    std::vector<int32_t> index;
    // For each scope that numbers a variable, its id and the first number.
    std::vector<std::pair<uint32_t, uint32_t>> scope_first;
    std::vector<VcdStep>                       steps;
    // Why the dump cannot be written, for the first signal that it cannot.
    std::optional<std::string> refusal;
};

// The plan of the dump of `m`, or nullopt if no task of `m` controls a dump.
[[nodiscard]] std::optional<VcdPlan> plan_vcd(const Module& m);

} // namespace clotho::ir
