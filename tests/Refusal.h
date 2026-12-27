// Checks that a design is refused for the right reason, for the tests of rules
// where illegal code and a gap in Clotho are easy to confuse.

#pragma once

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>

#include "Lower.h"

namespace clotho::test {

// Whether `r` holds a diagnostic for something Clotho does not support.
inline bool reports_unsupported(const LowerResult& r) {
    return std::ranges::any_of(r.diagnostics, [](const Diagnostic& d) { return d.reason == ErrorReason::Unsupported; });
}

// The first error of `r` whose message holds `needle` stops the design for `reason`.
// Clotho's own is reported under a code. slang's carries a tag of Clotho's only when it
// reports something Clotho does not support. Returns that error.
inline const Diagnostic& check_error(const LowerResult& r, ErrorReason reason, std::string_view needle) {
    CHECK_FALSE(r.ok);
    const auto error = std::ranges::find_if(r.diagnostics, [&](const Diagnostic& d) {
        return d.severity == Severity::Error && d.message.find(needle) != std::string::npos;
    });
    REQUIRE_MESSAGE(error != r.diagnostics.end(), r.diagnostic_text());
    INFO(r.diagnostic_text());
    CHECK(error->reason == reason);
    if (reason != ErrorReason::Unsupported) {
        CHECK(error->rendered.find("[unsupported-construct]") == std::string::npos);
    }
    if (error->origin != DiagnosticOrigin::Frontend) {
        CHECK(error->code.starts_with("E"));
        CHECK(error->rendered.find("[" + error->code + "]") != std::string::npos);
    } else if (reason == ErrorReason::Unsupported) {
        CHECK(error->rendered.find("[unsupported-construct]") != std::string::npos);
    }

    return *error;
}

} // namespace clotho::test
