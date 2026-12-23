// The LRM suites (tests/lrm/README.md): small designs written from the LRM alone, each
// with the output it must print or the line it must be rejected at.

#include <doctest/doctest.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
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

// Through the driver, as `clotho` lowers a file: it makes errors of some warnings that
// the other entry points leave as warnings.
LowerResult lower_design(const fs::path& design) {
    const std::string      path   = design.string();
    const std::string_view args[] = { path };
    return lower_sources(args);
}

// The first report of $warning, $error, $fatal or a failed assertion in `err`, or empty.
// Its text is the tool's own (LRM 20.10), so no expected output can hold it.
std::string_view severity_report(std::string_view err) {
    while (!err.empty()) {
        const std::string_view line = err.substr(0, err.find('\n'));
        if (line.starts_with("WARNING: ") || line.starts_with("ERROR: ") || line.starts_with("FATAL: ")) {
            return line;
        }
        err.remove_prefix(std::min(line.size() + 1, err.size()));
    }
    return {};
}

// Why the design does not print `expected` and end normally, or empty when it does. It is
// lowered here too, not only in the process that runs it, because the suite's checks of
// every lowered design (Twin.h, ConfigMatrix.h) are installed here.
std::string output_failure(const fs::path& design, std::string_view expected) {
    const LowerResult r = lower_design(design);
    if (!r.ok) {
        return "rejected:\n" + r.diagnostic_text();
    }
    const test::DesignRun run  = test::run_design_captured(read_file(design));
    const int             code = test::design_exit_code(run);
    if (code == 0 && run.out == expected && severity_report(run.err).empty()) {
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

// The number on the `line:` line of a .illegal file, which must also have a `clause:` line.
std::optional<uint32_t> illegal_line(std::string_view text) {
    constexpr std::string_view key = "\nline: ";
    const std::string          all = "\n" + std::string(text) + "\n";
    const size_t               at  = all.find(key);
    if (at == std::string::npos || all.find("\nclause: ") == std::string::npos) {
        return std::nullopt;
    }
    uint32_t   line = 0;
    const auto end  = std::from_chars(all.data() + at + key.size(), all.data() + all.size(), line);
    return end.ec == std::errc() && *end.ptr == '\n' ? std::optional(line) : std::nullopt;
}

// Why the design fails, or empty when it does as its .expected or .illegal file says.
std::string design_failure(const fs::path& design) {
    fs::path   expected = design;
    fs::path   illegal  = design;
    const bool prints   = fs::exists(expected.replace_extension(".expected"));
    const bool rejects  = fs::exists(illegal.replace_extension(".illegal"));
    if (prints == rejects) {
        return "needs either a .expected or a .illegal file";
    }
    if (prints) {
        return output_failure(design, read_file(expected));
    }
    const std::string violation = read_file(illegal);
    const auto        line      = illegal_line(violation);
    if (!line) {
        return "the .illegal file needs a `clause: ` and a `line: ` line";
    }
    const std::string failure = rejection_failure(lower_design(design), *line);
    return failure.empty() ? failure : violation + failure;
}

std::vector<fs::path> suite_files() {
    std::vector<fs::path> out;
    for (const fs::directory_entry& suite : fs::directory_iterator(fs::path(CLOTHO_TEST_DIR) / "lrm")) {
        if (suite.is_directory()) {
            for (const fs::directory_entry& file : fs::directory_iterator(suite)) {
                out.push_back(file.path());
            }
        }
    }
    std::ranges::sort(out);
    return out;
}

void check_design(const fs::path& design) {
    INFO(design.string());
    std::string failure;
    // The checks of every lowered design report by throwing, which must not end the loop.
    try {
        failure = design_failure(design);
    } catch (const std::exception& e) {
        failure = e.what();
    }
    CHECK_MESSAGE(failure.empty(), failure);
}

TEST_CASE("lrm: every design prints or is rejected as the LRM says") {
    if (const char* only = std::getenv("CLOTHO_LRM_DESIGN"); only != nullptr && *only != '\0') {
        check_design(only);
        return;
    }
    for (const fs::path& file : suite_files()) {
        if (file.extension() == ".sv") {
            check_design(file);
        }
    }
}

TEST_CASE("lrm runner: every file of a suite is a design or belongs to one") {
    for (const fs::path& file : suite_files()) {
        INFO(file.string());
        const fs::path ext    = file.extension();
        fs::path       design = file;
        CHECK((ext == ".sv" || ext == ".expected" || ext == ".illegal"));
        CHECK(fs::exists(design.replace_extension(".sv")));
    }
}

TEST_CASE("lrm runner: a design passes only with its output, status 0 and no severity report") {
    const fs::path design = fs::temp_directory_path() / (clotho::test::detail::unique_stem() + ".sv");
    const auto     fails  = [&](std::string_view body, std::string_view expected) {
        std::ofstream(design, std::ios::binary) << "module t;\n  initial begin " << body << " end\nendmodule\n";
        return !output_failure(design, expected).empty();
    };
    CHECK_FALSE(fails("$display(\"hi\");", "hi\n"));
    CHECK_FALSE(fails("$display(\"hi\"); $finish;", "hi\n"));
    CHECK(fails("$display(\"hi\");", "ho\n"));
    CHECK(fails("$display(\"hi\"); $fatal(1);", "hi\n"));
    CHECK(fails("$display(\"hi\"); assert (0);", "hi\n"));
    fs::remove(design);
}

TEST_CASE("lrm runner: a rejection counts only for an error of illegal code on the named line") {
    LowerResult r = lower_text("module t;\n  int a;\n  initial a = b;\nendmodule\n");
    CHECK(rejection_failure(r, 3).empty());
    CHECK_FALSE(rejection_failure(r, 2).empty());
    for (Diagnostic& d : r.diagnostics) {
        d.origin = DiagnosticOrigin::Unsupported;
    }
    CHECK_FALSE(rejection_failure(r, 3).empty());

    // A warning on the named line is no rejection, whether or not another line has an error.
    CHECK_FALSE(rejection_failure(lower_text("module t;\n  logic [3:0] a = 8'hff;\nendmodule\n"), 2).empty());
    CHECK_FALSE(
      rejection_failure(lower_text("module t;\n  logic [3:0] a = 8'hff;\n  int c = b;\nendmodule\n"), 2).empty());
}

TEST_CASE("lrm runner: a .illegal file names a clause and a line") {
    CHECK(illegal_line("clause: 6.10\nline: 3\n") == 3);
    CHECK_FALSE(illegal_line("line: 3\n").has_value());
    CHECK_FALSE(illegal_line("clause: 6.10\n").has_value());
    CHECK_FALSE(illegal_line("clause: 6.10\nline: 3, 4\n").has_value());
}

} // namespace lrm_test
