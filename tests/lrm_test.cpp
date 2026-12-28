// The LRM suites (tests/lrm/README.md): small designs written from the LRM alone, each
// with the output it must print or the line it must be rejected at.

#include <doctest/doctest.h>

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ConfigMatrix.h"
#include "KnownList.h"
#include "Lower.h"
#include "Subprocess.h"
#include "TraceCheck.h"

namespace lrm_test {

namespace fs = std::filesystem;
using namespace clotho;
using clotho::test::detail::read_file;

// How a design fared. The kind of a failure decides which entry of known-failures.txt,
// if any, excuses it.
enum class Kind {
    Pass,
    Refused,    // every error of its lowering is a construct Clotho does not implement
    Wrong,      // anything else than what the file beside the design says
    Crashed,    // the process that compiled or ran it ended abnormally
    SuiteCheck, // an exception in the runner's process, as the suite's checks report
    BadTest,    // the files beside the design do not say what it does
};

struct Outcome {
    Kind        kind = Kind::Pass;
    std::string detail; // why it did not pass
};

std::string_view kind_name(Kind kind) {
    switch (kind) {
        case Kind::Pass:
            return "passes";
        case Kind::Refused:
            return "refused";
        case Kind::Wrong:
            return "wrong result";
        case Kind::Crashed:
            return "crashed";
        case Kind::SuiteCheck:
            return "failed a check of the suite";
        case Kind::BadTest:
            return "bad test";
    }
    return "?";
}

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

// The kind of a lowering that did not end as the design's file says.
Kind lowering_failure(const test::Lowering& l) {
    const bool refusal =
      !l.ok && !l.errors.empty() && std::ranges::all_of(l.errors, [](const test::Lowering::Error& e) {
          return e.reason == ErrorReason::Unsupported;
      });
    return refusal ? Kind::Refused : Kind::Wrong;
}

// Passes when `l` is a rejection of illegal code at `line` alone. A construct Clotho
// does not implement is refused whether it is legal or not, so only an error that says
// the code is illegal counts. The rest of the design is legal, so an error on any other
// line is wrong.
Outcome judge_rejection(const test::Lowering& l, uint32_t line) {
    if (l.ok) {
        return { Kind::Wrong, "accepted" };
    }
    const bool rejected = !l.errors.empty() && std::ranges::all_of(l.errors, [&](const test::Lowering::Error& e) {
        return e.reason == ErrorReason::Illegal && e.line == line;
    });
    if (rejected) {
        return {};
    }
    return { lowering_failure(l), std::format("not rejected for illegal code on line {} alone:\n{}", line, l.text) };
}

// A design that never stopped printing has megabytes of output.
constexpr size_t shown = 4000;

// Whether a design may report a problem on stderr: only if a .warns file says so.
enum class Reports { None, Allowed, Required };

// Passes when the run of a design prints `expected`, ends normally and reports a problem
// as `reports` says.
Outcome judge_run(const test::DesignRun& run, std::string_view expected, Reports reports = Reports::None) {
    const int  code    = test::design_exit_code(run);
    const bool problem = reports_problem(run.err);
    const bool err_ok  = reports == Reports::Allowed || problem == (reports == Reports::Required);
    if (code == 0 && run.out == expected && err_ok) {
        return {};
    }
    return { test::design_crashed(run) ? Kind::Crashed : Kind::Wrong,
             std::format("exit status {}\nexpected:\n{}\ngot:\n{}\nstderr:\n{}",
                         code,
                         expected,
                         run.out.substr(0, shown),
                         run.err.substr(0, shown)) };
}

// A child that never started says nothing about the design, so no entry may excuse it.
void require_started(const test::DesignRun& run) {
    if (run.status == -1 || test::design_exit_code(run) == 127) {
        throw std::runtime_error("cannot start a child process");
    }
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
    return end.ec == std::errc() && *end.ptr == '\n' && line != 0 ? std::optional(line) : std::nullopt;
}

// What the `report:` line of a .warns file says, which must also have a `clause:` line.
std::optional<Reports> reports_of(std::string_view text) {
    const std::string all = "\n" + std::string(text) + "\n";
    if (all.find("\nclause: ") == std::string::npos) {
        return std::nullopt;
    }
    if (all.find("\nreport: required\n") != std::string::npos) {
        return Reports::Required;
    }
    return all.find("\nreport: allowed\n") != std::string::npos ? std::optional(Reports::Allowed) : std::nullopt;
}

// Judges the design by the files beside it. It is lowered in this
// process, where the suite's checks of every lowered design (Twin.h, ConfigMatrix.h) are
// installed, unless `child` names the mode of the test binary (Subprocess.h) to lower it
// in: the bug of a known failure may end the process that compiles it.
Outcome judge_files(const fs::path& design, std::string_view child) {
    fs::path   expected = design;
    fs::path   illegal  = design;
    fs::path   warns    = design;
    const bool prints   = fs::exists(expected.replace_extension(".expected"));
    const bool rejects  = fs::exists(illegal.replace_extension(".illegal"));
    if (prints == rejects) {
        return { Kind::BadTest, "needs either a .expected or a .illegal file" };
    }
    const std::string             violation = rejects ? read_file(illegal) : std::string();
    const std::optional<uint32_t> line      = illegal_line(violation);
    if (rejects && !line) {
        return { Kind::BadTest, "the .illegal file needs a `clause: ` and a `line: ` line" };
    }
    const bool                   may_report = fs::exists(warns.replace_extension(".warns"));
    const std::optional<Reports> reports    = may_report ? reports_of(read_file(warns)) : Reports::None;
    if (!reports || (may_report && rejects)) {
        return { Kind::BadTest,
                 "a .warns file belongs beside a .expected file and needs a `clause: ` line and "
                 "`report: allowed` or `report: required`" };
    }

    test::Lowering lowering;
    if (child.empty()) {
        lowering = test::summarize(lower_design(design));
    } else {
        const test::DesignRun run = test::run_mode_captured(child, design);
        require_started(run);
        std::optional<test::Lowering> reported = test::reported_lowering(run);
        if (!reported) {
            return { Kind::Crashed,
                     std::format("the compiler ended abnormally, exit status {}\nstderr:\n{}",
                                 test::design_exit_code(run),
                                 run.err.substr(0, shown)) };
        }
        lowering = std::move(*reported);
    }

    if (rejects) {
        Outcome outcome = judge_rejection(lowering, *line);
        if (outcome.kind != Kind::Pass) {
            outcome.detail.insert(0, violation);
        }
        return outcome;
    }
    if (!lowering.ok) {
        return { lowering_failure(lowering), "rejected:\n" + lowering.text };
    }
    fs::path              args = design;
    const std::string     env  = fs::exists(args.replace_extension(".args")) ? "CLOTHO_TEST_ARGS=" + args.string() : "";
    const test::DesignRun run  = test::run_design_captured(read_file(design), env);
    require_started(run);
    return judge_run(run, read_file(expected), *reports);
}

// The outcome `judgment` returns, or a failed check of the suite when it throws: the
// checks report by throwing, which must not end the loop over the designs.
template<class Judgment>
Outcome caught(Judgment&& judgment) {
    try {
        return judgment();
    } catch (const std::exception& e) {
        return { Kind::SuiteCheck, e.what() };
    }
}

Outcome judge(const fs::path& design, std::string_view child = {}) {
    return caught([&] { return judge_files(design, child); });
}

// The files of the suite in `dir`, sorted.
std::vector<fs::path> files_in(const fs::path& dir) {
    std::vector<fs::path> out;
    for (const fs::directory_entry& file : fs::directory_iterator(dir)) {
        out.push_back(file.path());
    }
    std::ranges::sort(out);
    return out;
}

std::vector<fs::path> suite_files() {
    std::vector<fs::path> out;
    for (const fs::directory_entry& suite : fs::directory_iterator(fs::path(CLOTHO_TEST_DIR) / "lrm")) {
        if (suite.is_directory()) {
            const std::vector<fs::path> files = files_in(suite);
            out.insert(out.end(), files.begin(), files.end());
        }
    }
    std::ranges::sort(out);
    return out;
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

// What is wrong, given how a design fared and the category known-failures.txt lists it
// under (empty: not listed), or empty when nothing is. A listed design that passes is an
// error, so that an entry is deleted with its bug.
std::string verdict(const Outcome& outcome, std::string_view listed) {
    if (listed.empty()) {
        return outcome.kind == Kind::Pass ? std::string()
                                          : std::format("{}:\n{}", kind_name(outcome.kind), outcome.detail);
    }
    if (outcome.kind == Kind::Pass) {
        return "passes, but tests/lrm/known-failures.txt lists it: delete the entry";
    }
    const bool excused = listed == "refused" ? outcome.kind == Kind::Refused
                                             : outcome.kind == Kind::Wrong || outcome.kind == Kind::Crashed;
    return excused ? std::string()
                   : std::format("listed as {}, but {}:\n{}", listed, kind_name(outcome.kind), outcome.detail);
}

void check_design(const fs::path& design) {
    INFO(design.string());
    const std::string      name  = (design.parent_path().filename() / design.stem()).generic_string();
    const auto             entry = known_failures().find(name);
    const std::string_view listed =
      entry == known_failures().end() ? std::string_view() : std::string_view(entry->second.category);

    // The known lists of the config matrix and the trace check name a design, not the
    // one test case that judges them all.
    const std::string subject = "lrm/" + name;
    test::config_matrix::begin_subject(subject);
    test::trace_check::begin_subject(subject);
    const Outcome outcome = judge(design, listed.empty() ? std::string_view() : test::lower_design_flag);
    // An entry of theirs can be stale only if the design passed unlisted: otherwise they
    // may not have seen all of it.
    const bool passed = listed.empty() && outcome.kind == Kind::Pass;
    test::config_matrix::end_subject(passed);
    test::trace_check::end_subject(passed);

    const std::string problem = verdict(outcome, listed);
    CHECK_MESSAGE(problem.empty(), problem);
}

// The designs to judge: the design or the suite directory CLOTHO_LRM_DESIGN names, or
// every design when it is unset or empty.
std::vector<fs::path> selected_designs() {
    const char* const only = std::getenv("CLOTHO_LRM_DESIGN");
    if (only != nullptr && *only != '\0' && !fs::is_directory(only)) {
        return { only };
    }
    std::vector<fs::path> files = only != nullptr && *only != '\0' ? files_in(only) : suite_files();
    std::erase_if(files, [](const fs::path& file) { return file.extension() != ".sv"; });
    return files;
}

TEST_CASE("lrm: every design prints or is rejected as the LRM says") {
    const std::vector<fs::path> designs = selected_designs();
    REQUIRE(!designs.empty());
    for (const fs::path& design : designs) {
        // doctest does not print the INFO of a test case that crashes, so the last of
        // these lines says which design did.
        std::puts(design.string().c_str());
        std::fflush(stdout);
        check_design(design);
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
        CHECK((ext == ".sv" || ext == ".expected" || ext == ".illegal" || ext == ".warns" || ext == ".args"));
        CHECK(fs::exists(design.replace_extension(".sv")));
    }
}

TEST_CASE("lrm runner: a known failure names a design and where it is tracked") {
    for (const auto& [name, entry] : known_failures()) {
        INFO("known-failures.txt line ", entry.line, ": ", name);
        CHECK(fs::exists(fs::path(CLOTHO_TEST_DIR) / "lrm" / (name + ".sv")));
        CHECK((entry.reason.starts_with("#") || entry.reason.starts_with("TODO: ")));
    }
}

TEST_CASE("lrm runner: a listing excuses only the failure it names") {
    using enum Kind;
    const auto accepts = [](Kind kind, std::string_view listed) { return verdict({ kind, "why" }, listed).empty(); };
    CHECK(accepts(Pass, ""));
    for (const Kind kind : { Refused, Wrong, Crashed, SuiteCheck, BadTest }) {
        CHECK_FALSE(accepts(kind, ""));
    }
    CHECK(accepts(Refused, "refused"));
    for (const Kind kind : { Pass, Wrong, Crashed, SuiteCheck, BadTest }) {
        CHECK_FALSE(accepts(kind, "refused"));
    }
    CHECK(accepts(Wrong, "bug"));
    CHECK(accepts(Crashed, "bug"));
    for (const Kind kind : { Pass, Refused, SuiteCheck, BadTest }) {
        CHECK_FALSE(accepts(kind, "bug"));
    }
}

// A directory holding the design t.sv and the given files beside it.
struct Scratch {
    fs::path dir = fs::temp_directory_path() / clotho::test::detail::unique_stem();

    Scratch(std::string_view                  text,
            const std::optional<std::string>& expected,
            const std::optional<std::string>& illegal,
            const std::optional<std::string>& warns = {}) {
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
        if (warns) {
            write("t.warns", *warns);
        }
    }
    ~Scratch() {
        fs::remove_all(dir);
    }
    Scratch(const Scratch&)            = delete;
    Scratch& operator=(const Scratch&) = delete;

    fs::path design() const {
        return dir / "t.sv";
    }
};

// How the design `text` with the given files fares, lowered as an unlisted design is and
// as a listed one is, which must agree.
Kind judged(std::string_view           text,
            std::optional<std::string> expected,
            std::optional<std::string> illegal,
            std::optional<std::string> warns = {}) {
    const Scratch scratch(text, expected, illegal, warns);
    const Outcome outcome = judge(scratch.design());
    INFO(outcome.detail);
    CHECK(judge(scratch.design(), test::lower_design_flag).kind == outcome.kind);
    return outcome.kind;
}

TEST_CASE("lrm runner: a design passes only with its output, status 0 and a silent stderr") {
    const auto prints_hi = [](std::string_view rest) {
        return judged(std::format("module t;\n  class C; int x; endclass\n  C c;\n  initial begin $display(\"hi\"); {} "
                                  "end\nendmodule\n",
                                  rest),
                      "hi\n",
                      {});
    };
    CHECK(prints_hi("") == Kind::Pass);
    CHECK(prints_hi("$finish;") == Kind::Pass);
    CHECK(prints_hi("$display(\"ho\");") == Kind::Wrong);
    CHECK(prints_hi("assert (0);") == Kind::Wrong);
    CHECK(prints_hi("$warning(\"w\");") == Kind::Wrong);
    CHECK(prints_hi("priority case (2'd3) 2'd0: ; endcase") == Kind::Wrong);
    CHECK(prints_hi("c.x = 1;") == Kind::Wrong);
}

TEST_CASE("lrm runner: an illegal design passes only when rejected at its line and nowhere else") {
    constexpr std::string_view undeclared = "module t;\n  int a;\n  initial a = b;\nendmodule\n";
    constexpr std::string_view twice      = "module t;\n  int c = d;\n  int a = b;\nendmodule\n";
    CHECK(judged(undeclared, {}, "clause: 6.10\nline: 3\n") == Kind::Pass);
    CHECK(judged(undeclared, {}, "clause: 6.10\nline: 2\n") == Kind::Wrong);
    CHECK(judged(twice, {}, "clause: 6.10\nline: 3\n") == Kind::Wrong);
    // Legal, with a warning on the named line.
    CHECK(judged("module t;\n  logic [3:0] a = 8'hff;\nendmodule\n", {}, "clause: 6.10\nline: 2\n") == Kind::Wrong);
    // Rejected, where the design is to print.
    CHECK(judged(undeclared, "", {}) == Kind::Wrong);

    test::Lowering l = test::summarize(lower_text(undeclared));
    CHECK(judge_rejection(l, 3).kind == Kind::Pass);
    for (const ErrorReason other : { ErrorReason::DisabledByDefault, ErrorReason::Internal, ErrorReason::Invocation }) {
        for (test::Lowering::Error& e : l.errors) {
            e.reason = other;
        }
        CHECK(judge_rejection(l, 3).kind == Kind::Wrong);
    }

    // A refusal is one only when every error is, in this process or reported by a child.
    l = test::summarize(lower_text(twice));
    REQUIRE(l.errors.size() == 2);
    l.errors[0].reason = ErrorReason::Unsupported;
    CHECK(judge_rejection(l, 3).kind == Kind::Wrong);
    l.errors[1].reason = ErrorReason::Unsupported;
    CHECK(judge_rejection(l, 3).kind == Kind::Refused);
    const auto reported = test::reported_lowering({ .out = test::lowering_report(l), .err = {}, .status = 0 });
    REQUIRE(reported.has_value());
    CHECK(lowering_failure(*reported) == Kind::Refused);
}

TEST_CASE("lrm runner: a design needs one file that says what it does") {
    constexpr std::string_view silent = "module t;\nendmodule\n";
    CHECK(judged(silent, "", {}) == Kind::Pass);
    CHECK(judged(silent, {}, {}) == Kind::BadTest);
    CHECK(judged(silent, "", "clause: 6.10\nline: 1\n") == Kind::BadTest);
    CHECK(judged(silent, {}, "line: 1\n") == Kind::BadTest);
}

TEST_CASE("lrm runner: a thrown check and an aborted child are not wrong results") {
    CHECK(caught([]() -> Outcome { throw std::runtime_error("check"); }).kind == Kind::SuiteCheck);

    const Scratch scratch("module t;\nendmodule\n", "", {});
    // The child that compiles a design, then the child that runs one.
    CHECK(judge(scratch.design(), test::abort_flag).kind == Kind::Crashed);
    CHECK(judge_run(test::run_mode_captured(test::abort_flag, scratch.design()), "").kind == Kind::Crashed);
}

TEST_CASE("lrm runner: a .warns file lets or makes a design report a problem") {
    constexpr std::string_view silent = "module t;\n  initial $display(\"hi\");\nendmodule\n";
    constexpr std::string_view reporting =
      "module t;\n  initial begin $display(\"hi\"); $warning(\"w\"); end\nendmodule\n";
    constexpr std::string_view fatal    = "module t;\n  initial begin $display(\"hi\"); $fatal; end\nendmodule\n";
    const std::string          allowed  = "clause: 7.4.5\nreport: allowed\n";
    const std::string          required = "clause: 7.10.5\nreport: required\n";
    CHECK(judged(silent, "hi\n", {}, allowed) == Kind::Pass);
    CHECK(judged(reporting, "hi\n", {}, allowed) == Kind::Pass);
    CHECK(judged(silent, "hi\n", {}, required) == Kind::Wrong);
    CHECK(judged(reporting, "hi\n", {}, required) == Kind::Pass);
    // The output and the exit status count as for any other design.
    CHECK(judged(reporting, "ho\n", {}, required) == Kind::Wrong);
    CHECK(judged(fatal, "hi\n", {}, allowed) == Kind::Wrong);

    CHECK(judged(silent, "hi\n", {}, "report: allowed\n") == Kind::BadTest);
    CHECK(judged(silent, "hi\n", {}, "clause: 7.4.5\nreport: maybe\n") == Kind::BadTest);
    CHECK(judged(silent, {}, "clause: 6.10\nline: 1\n", allowed) == Kind::BadTest);
}

TEST_CASE("lrm runner: a .illegal file names a clause and a line") {
    CHECK(illegal_line("clause: 6.10\nline: 3\n") == 3);
    CHECK_FALSE(illegal_line("line: 3\n").has_value());
    CHECK_FALSE(illegal_line("clause: 6.10\n").has_value());
    CHECK_FALSE(illegal_line("clause: 6.10\nline: 3, 4\n").has_value());
    CHECK_FALSE(illegal_line("clause: 6.10\nline: 0\n").has_value());
}

} // namespace lrm_test
