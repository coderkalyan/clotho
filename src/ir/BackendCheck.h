// Everything the LLVM backend refuses in a design, decided on a frozen Module before any code
// is emitted. A rule the emitter also has to know is a predicate here, which the check calls
// with what it reads from the IR and the emitter with the place it built. The emitter takes a
// refusal at such a site to be a bug of this check.

#pragma once

#include <optional>
#include <string>
#include <utility>

#include "Diagnostic.h"
#include "ir/Ir.h"
#include "ir/Module.h"

namespace clotho::ir {

// Why the backend does not run a design.
struct BackendError {
    BackendError(ErrorReason reason, std::string message, SourceSpan span = {})
      : reason(reason)
      , message(std::move(message))
      , span(span) {}

    ErrorReason reason;
    std::string message;
    // Invalid for a whole-design refusal, which has no construct to point at.
    SourceSpan span;
};

// The first construct refused, or nullopt. `m` has its storage decided: mark_never_z has set
// SignalInfo::force_agg.
[[nodiscard]] std::optional<BackendError> check_backend(const Module& m);

// Why `task` ($readmem, $writemem or $fread) cannot access a memory. `named` is the type of
// its target and `loaded` that of the array it accesses, which differ for a slice. `in_agg`
// says that the target lies in aggregate storage.
[[nodiscard]] std::optional<std::string> mem_target_refusal(const InternPool& pool,
                                                            const char*       task,
                                                            Ref               named,
                                                            Ref               loaded,
                                                            bool              in_agg);

// Why an actual of type `actual` cannot be passed to a DPI open array of `elem` (LRM 35.5.6.1).
[[nodiscard]] std::optional<std::string> dpi_open_array_refusal(const InternPool& pool, Ref actual, DpiCType elem);

// Why `$dumpvars` cannot write the variable `sig`, or nullopt if it writes it or leaves it out.
[[nodiscard]] std::optional<std::string> vcd_var_refusal(const Module& m, Signal sig);

} // namespace clotho::ir
