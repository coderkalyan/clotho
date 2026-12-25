#pragma once

// Helpers for tests that run a design inside the test process and compare what it
// prints. A design that ends the process needs Subprocess.h instead.

#include <cstdio>
#include <span>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

namespace clotho::test {

// Calls `run` with stdout redirected to a file and returns what was written.
template <typename Run> std::string capture_stdout(Run&& run) {
    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));

    run();

    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);

    std::rewind(tmp);
    std::string out;
    char        buf[4096];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);
    return out;
}

// Runs `source`, which must compile, and returns its stdout.
inline std::string run_capture(std::string_view                  source,
                               const ir::SimulationConfig&       config   = {},
                               std::span<const std::string_view> plusargs = {}) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);
    return capture_stdout([&] { ir::run_jit(*r.module, nullptr, config, plusargs); });
}

// Checks that `source` is rejected and returns the diagnostics.
inline std::string reject(std::string_view source) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    return r.diagnostic_text();
}

// Checks that `source` is rejected with a diagnostic that contains `needle`.
inline void check_rejected(std::string_view source, std::string_view needle) {
    const std::string text = reject(source);
    CHECK_MESSAGE(text.find(needle) != std::string::npos, text);
}

} // namespace clotho::test
