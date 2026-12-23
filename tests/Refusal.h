// Checks that a design is refused for the right reason, for the tests of rules
// where illegal code and a gap in Clotho are easy to confuse.

#pragma once

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>

#include "Lower.h"

namespace clotho::test {

// The first error of `r` whose message holds `needle` stops the design for `reason`,
// and is reported under that reason's tag. slang's own errors carry a tag of Clotho's
// only when they report a gap. Returns that error.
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
    if (error->origin != DiagnosticOrigin::Frontend || reason == ErrorReason::Unsupported) {
        CHECK(error->rendered.find("[" + std::string(error_tag(reason)) + "]") != std::string::npos);
    }

    return *error;
}

} // namespace clotho::test
