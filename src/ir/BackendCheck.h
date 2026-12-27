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
#include "ir/plan/VcdPlan.h"

namespace clotho::ir {

// Why the backend does not run a design.
struct BackendError {
    BackendError(ErrorReason reason, Code code, std::string message, SourceSpan span = {})
      : reason(reason)
      , code(code)
      , message(std::move(message))
      , span(span) {}

    ErrorReason reason;
    Code        code;
    std::string message;
    // Invalid for a whole-design refusal, which has no construct to point at.
    SourceSpan span;
};

// Why one construct is not run, before it has a location.
struct Refusal {
    Code        code;
    std::string message;
};

// The first construct refused, or nullopt. `vcd` is plan_vcd(m).
[[nodiscard]] std::optional<BackendError> check_backend(const Module& m, const std::optional<VcdPlan>& vcd);

// Why `task` ($readmem, $writemem or $fread) cannot access a memory. `named` is the type of
// its target and `loaded` that of the array it accesses, which differ for a slice. `in_agg`
// says that the target lies in aggregate storage.
[[nodiscard]] std::optional<Refusal> mem_target_refusal(const InternPool& pool,
                                                        const char*       task,
                                                        Ref               named,
                                                        Ref               loaded,
                                                        bool              in_agg);

// The type a DPI open array sees of the actual `a`, whose place has type `placed`: a slice's own.
[[nodiscard]] Ref dpi_actual_type(const Ir& ir, Index a, Ref placed);

// Why an actual of type `actual` cannot be passed to a DPI open array of `elem` (LRM 35.5.6.1).
[[nodiscard]] std::optional<Refusal> dpi_open_array_refusal(const InternPool& pool, Ref actual, DpiCType elem);

} // namespace clotho::ir
