// The LRM suites (tests/lrm/README.md): small designs written from the LRM alone, each
// with the output it must print or the line it must be rejected at.

#include <doctest/doctest.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Lower.h"
#include "SourceContext.h"
#include "Subprocess.h"

namespace lrm_test {

namespace fs = std::filesystem;
using namespace clotho;
using clotho::test::detail::read_file;

LowerResult lower_design(const fs::path& design) {
    const std::string      path    = design.string();
    const std::string_view paths[] = { path };
    return lower_files(paths);
}

// Why the design does not print `expected` and end normally, or empty when it does. It
// runs in a process of its own, so that one that crashes does not hide the rest.
std::string output_failure(const fs::path& design, std::string_view expected) {
    const LowerResult r = lower_design(design);
    if (!r.ok) {
        return "rejected:\n" + r.diagnostic_text();
    }
    const test::DesignRun run  = test::run_design_captured(read_file(design));
    const int             code = test::design_exit_code(run);
    if (code == 0 && run.out == expected) {
        return {};
    }
    return std::format("exit status {}\nexpected:\n{}\ngot:\n{}\nstderr:\n{}", code, expected, run.out, run.err);
}

// Why `r` is not a rejection of illegal code at `line`, or empty when it is. A construct
// Clotho does not implement is refused whether it is legal or not, so an `Unsupported`
// diagnostic does not count.
std::string rejection_failure(const LowerResult& r, uint32_t line) {
    if (r.ok) {
        return "accepted";
    }
    const bool rejected = std::ranges::any_of(r.diagnostics, [&](const Diagnostic& d) {
        return d.severity == Severity::Error && d.origin != DiagnosticOrigin::Unsupported && d.span.valid() &&
               r.sources->resolve(d.span.start).line == line;
    });
    return rejected ? std::string()
                    : std::format("no error for illegal code on line {}:\n{}", line, r.diagnostic_text());
}

// The number on the `line:` line of a .illegal file. The file's other line, `clause:`,
// is for the reader.
std::optional<uint32_t> illegal_line(std::string_view text) {
    constexpr std::string_view key = "\nline: ";
    const std::string          all = "\n" + std::string(text);
    const size_t               at  = all.find(key);
    if (at == std::string::npos || all.find("\nclause: ") == std::string::npos) {
        return std::nullopt;
    }
    uint32_t          line  = 0;
    const char* const first = all.data() + at + key.size();
    const auto        end   = std::from_chars(first, all.data() + all.size(), line);
    return end.ec == std::errc() ? std::optional(line) : std::nullopt;
}

std::vector<fs::path> sorted_entries(const fs::path& dir) {
    std::vector<fs::path> out;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        out.push_back(entry.path());
    }
    std::ranges::sort(out);
    return out;
}

void run_suite(const fs::path& dir) {
    for (const fs::path& file : sorted_entries(dir)) {
        fs::path   expected = file;
        fs::path   illegal  = file;
        const bool prints   = fs::exists(expected.replace_extension(".expected"));
        const bool rejects  = fs::exists(illegal.replace_extension(".illegal"));
        INFO(file.string());
        if (file.extension() != ".sv") {
            fs::path design = file;
            CHECK_MESSAGE((file == expected || file == illegal), "not a file of an LRM suite");
            CHECK_MESSAGE(fs::exists(design.replace_extension(".sv")), "has no design");
            continue;
        }
        if (prints == rejects) {
            FAIL_CHECK("needs either a .expected or a .illegal file");
            continue;
        }
        std::string failure;
        if (prints) {
            failure = output_failure(file, read_file(expected));
        } else if (const auto line = illegal_line(read_file(illegal))) {
            failure = rejection_failure(lower_design(file), *line);
        } else {
            failure = "the .illegal file needs a `clause: ` and a `line: ` line";
        }
        CHECK_MESSAGE(failure.empty(), failure);
    }
}

TEST_CASE("lrm: every design prints or is rejected as the LRM says") {
    if (const char* only = std::getenv("CLOTHO_LRM_SUITE"); only != nullptr && *only != '\0') {
        run_suite(only);
        return;
    }
    for (const fs::path& entry : sorted_entries(fs::path(CLOTHO_TEST_DIR) / "lrm")) {
        if (fs::is_directory(entry)) {
            run_suite(entry);
        }
    }
}

TEST_CASE("lrm runner: a rejection counts only for illegal code on the named line") {
    LowerResult r = lower_text("module t;\n  int a;\n  initial a = b;\nendmodule\n");
    CHECK(rejection_failure(r, 3).empty());
    CHECK_FALSE(rejection_failure(r, 2).empty());
    for (Diagnostic& d : r.diagnostics) {
        d.origin = DiagnosticOrigin::Unsupported;
    }
    CHECK_FALSE(rejection_failure(r, 3).empty());
    CHECK_FALSE(rejection_failure(lower_text("module t;\nendmodule\n"), 1).empty());
}

} // namespace lrm_test
