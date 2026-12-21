// Refusals of reactive-region code the backend cannot schedule, checked on a frozen Module
// before lowering.

#pragma once

#include <optional>
#include <string>

#include "ir/Module.h"

namespace clotho::ir {

// The message of the first construct refused, or nullopt. Such a refusal carries no source span.
[[nodiscard]] std::optional<std::string> check_reactive_code(const Module& m);

} // namespace clotho::ir
