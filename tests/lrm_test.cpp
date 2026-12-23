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
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "KnownList.h"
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

// Whether `err` holds anything but the notice of a $finish. Clotho reports a failed
// assertion, a `unique` violation and every other run-time problem on stderr, in words the
// LRM leaves to the tool, so no expected output can hold them.
bool reports_problem(std::string_view err) {
    while (!err.empty()) {
        const std::string_view line = err.substr(0, err.find('\n'));
        if (line.find(": $finish called at ") == std::string_view::npos) {
            return true;
        }
        err.remove_prefix(std::min(line.size() + 1, err.size()));
    }
    return false;
}

// Why the design does not print `expected` and end normally, or empty when it does. It is
// lowered here too, not only in the process that runs it, because the suite's checks of
// every lowered design (Twin.h, ConfigMatrix.h) are installed here. A known failure is not:
// its bug may end the process that lowers it.
std::string output_failure(const fs::path& design, std::string_view expected, bool known) {
    if (!known) {
        const LowerResult r = lower_design(design);
        if (!r.ok) {
            return "rejected:\n" + r.diagnostic_text();
        }
    }
    const test::DesignRun run  = test::run_design_captured(read_file(design));
    const int             code = test::design_exit_code(run);
    if (code == 0 && run.out == expected && !reports_problem(run.err)) {
        return {};
    }
    // A design that never stopped printing has megabytes of output.
    constexpr size_t shown = 4000;
    return std::format("exit status {}\nexpected:\n{}\ngot:\n{}\nstderr:\n{}",
                       code,
                       expected,
                       run.out.substr(0, shown),
                       run.err.substr(0, shown));
}

// Why `r` is not a rejection of illegal code at `line` alone, or empty when it is. A
// construct Clotho does not implement is refused whether it is legal or not, so only an
// error that says the code is illegal counts. The rest of the design is legal, so an error
// on any other line is wrong.
std::string rejection_failure(const LowerResult& r, uint32_t line) {
    if (r.ok) {
        return "accepted";
    }
    const bool rejected = std::ranges::all_of(r.diagnostics, [&](const Diagnostic& d) {
        return d.severity != Severity::Error ||
               (d.reason == ErrorReason::Illegal && d.span.valid() && r.sources->resolve(d.span.start).line == line);
    });
    return rejected ? std::string()
                    : std::format("not rejected for illegal code on line {} alone:\n{}", line, r.diagnostic_text());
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
std::string design_failure(const fs::path& design, bool known = false) {
    fs::path   expected = design;
    fs::path   illegal  = design;
    const bool prints   = fs::exists(expected.replace_extension(".expected"));
    const bool rejects  = fs::exists(illegal.replace_extension(".illegal"));
    if (prints == rejects) {
        return "needs either a .expected or a .illegal file";
    }
    if (prints) {
        return output_failure(design, read_file(expected), known);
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

// Whether `r` is a refusal of a construct Clotho does not implement, and nothing else.
bool refused(const LowerResult& r) {
    return !r.ok && std::ranges::all_of(r.diagnostics, [](const Diagnostic& d) {
        return d.severity != Severity::Error || d.reason == ErrorReason::Unsupported;
    });
}

// The designs Clotho fails, by <feature>/<name>: `refused` for a construct it does not
// implement, which it must refuse, and `bug` for anything else.
using KnownFailures = std::map<std::string, test::known_list::Entry>;

const KnownFailures& known_failures() {
    static const KnownFailures known =
      test::known_list::parse(read_file(fs::path(CLOTHO_TEST_DIR) / "lrm" / "known-failures.txt"),
                              "lrm/known-failures.txt",
                              { "bug", "refused" });
    return known;
}

// What is wrong with a design that failed with `failure` (empty: it passed), given whether
// it is listed as a known failure. A listed design that passes is an error, so that an
// entry is deleted with its bug.
std::string verdict(const std::string& failure, bool known) {
    if (known) {
        return failure.empty() ? "passes, but tests/lrm/known-failures.txt lists it: delete the entry" : "";
    }
    return failure;
}

void check_design(const fs::path& design) {
    INFO(design.string());
    const std::string name  = (design.parent_path().filename() / design.stem()).generic_string();
    const auto        entry = known_failures().find(name);
    const bool        known = entry != known_failures().end();
    std::string       failure;
    // The checks of every lowered design report by throwing, which must not end the loop.
    try {
        failure = design_failure(design, known);
        if (known && entry->second.category == "refused") {
            CHECK_MESSAGE((failure.empty() || refused(lower_design(design))),
                          "listed as refused, but fails in another way:\n"
                            << failure);
        }
    } catch (const std::exception& e) {
        failure = e.what();
    }
    const std::string problem = verdict(failure, known);
    CHECK_MESSAGE(problem.empty(), problem);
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
    for (const fs::directory_entry& entry : fs::directory_iterator(fs::path(CLOTHO_TEST_DIR) / "lrm")) {
        INFO(entry.path().string());
        CHECK((entry.is_directory() || entry.path().extension() != ".sv"));
    }
    for (const fs::path& file : suite_files()) {
        INFO(file.string());
        const fs::path ext    = file.extension();
        fs::path       design = file;
        CHECK((ext == ".sv" || ext == ".expected" || ext == ".illegal"));
        CHECK(fs::exists(design.replace_extension(".sv")));
    }
}

TEST_CASE("lrm runner: a known failure must be a design and must fail") {
    for (const auto& [name, entry] : known_failures()) {
        INFO("known-failures.txt line ", entry.line, ": ", name);
        CHECK(fs::exists(fs::path(CLOTHO_TEST_DIR) / "lrm" / (name + ".sv")));
        CHECK((entry.reason.starts_with("#") || entry.reason.starts_with("TODO: ")));
    }
    CHECK_FALSE(refused(lower_text("module t;\nendmodule\n")));
    LowerResult r = lower_text("module t;\n  initial a = 1;\nendmodule\n");
    CHECK_FALSE(refused(r));
    for (Diagnostic& d : r.diagnostics) {
        d.reason = ErrorReason::Unsupported;
    }
    CHECK(refused(r));
    CHECK(verdict("", false).empty());
    CHECK_FALSE(verdict("wrong output", false).empty());
    CHECK(verdict("wrong output", true).empty());
    CHECK_FALSE(verdict("", true).empty());
}

// Judges the design `text` with the given files beside it.
bool passes(std::string_view text, std::optional<std::string> expected, std::optional<std::string> illegal) {
    const fs::path dir = fs::temp_directory_path() / clotho::test::detail::unique_stem();
    fs::create_directories(dir);
    const auto write = [&](const char* name, std::string_view content) {
        std::ofstream(dir / name, std::ios::binary) << content;
    };
    write("t.sv", text);
    if (expected) {
        write("t.expected", *expected);
    }
    if (illegal) {
        write("t.illegal", *illegal);
    }
    const bool passed = design_failure(dir / "t.sv").empty();
    fs::remove_all(dir);
    return passed;
}

TEST_CASE("lrm runner: a design passes only with its output, status 0 and a silent stderr") {
    const auto prints_hi = [](std::string_view rest) {
        return passes(std::format("module t;\n  class C; int x; endclass\n  C c;\n  initial begin $display(\"hi\"); {} "
                                  "end\nendmodule\n",
                                  rest),
                      "hi\n",
                      {});
    };
    CHECK(prints_hi(""));
    CHECK(prints_hi("$finish;"));
    CHECK_FALSE(prints_hi("$display(\"ho\");"));
    CHECK_FALSE(prints_hi("assert (0);"));
    CHECK_FALSE(prints_hi("$warning(\"w\");"));
    CHECK_FALSE(prints_hi("priority case (2'd3) 2'd0: ; endcase"));
    CHECK_FALSE(prints_hi("c.x = 1;"));
}

TEST_CASE("lrm runner: an illegal design passes only when rejected at its line and nowhere else") {
    constexpr std::string_view undeclared = "module t;\n  int a;\n  initial a = b;\nendmodule\n";
    CHECK(passes(undeclared, {}, "clause: 6.10\nline: 3\n"));
    CHECK_FALSE(passes(undeclared, {}, "clause: 6.10\nline: 2\n"));
    CHECK_FALSE(passes("module t;\n  int c = d;\n  int a = b;\nendmodule\n", {}, "clause: 6.10\nline: 3\n"));
    // Legal, with a warning on the named line.
    CHECK_FALSE(passes("module t;\n  logic [3:0] a = 8'hff;\nendmodule\n", {}, "clause: 6.10\nline: 2\n"));

    LowerResult r = lower_text(undeclared);
    CHECK(rejection_failure(r, 3).empty());
    for (const ErrorReason other :
         { ErrorReason::Unsupported, ErrorReason::DisabledByDefault, ErrorReason::Internal, ErrorReason::Invocation }) {
        for (Diagnostic& d : r.diagnostics) {
            d.reason = other;
        }
        CHECK_FALSE(rejection_failure(r, 3).empty());
    }
}

TEST_CASE("lrm runner: a design needs one file that says what it does") {
    constexpr std::string_view silent = "module t;\nendmodule\n";
    CHECK(passes(silent, "", {}));
    CHECK_FALSE(passes(silent, {}, {}));
    CHECK_FALSE(passes(silent, "", "clause: 6.10\nline: 1\n"));
}

TEST_CASE("lrm runner: a .illegal file names a clause and a line") {
    CHECK(illegal_line("clause: 6.10\nline: 3\n") == 3);
    CHECK_FALSE(illegal_line("line: 3\n").has_value());
    CHECK_FALSE(illegal_line("clause: 6.10\n").has_value());
    CHECK_FALSE(illegal_line("clause: 6.10\nline: 3, 4\n").has_value());
}

} // namespace lrm_test
