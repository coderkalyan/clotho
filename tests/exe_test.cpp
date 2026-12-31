// `clotho build` against `clotho run`: an executable must simulate exactly as
// the JIT does. For every example and SVA fixture, at both optimization tiers,
// the executable's stdout and exit status equal run's, and run's stderr is what
// build printed while compiling followed by what the executable printed.
//
// Every process runs from this test's working directory: both print source
// locations relative to the directory the design was compiled in.

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "Subprocess.h"

#if !defined(_WIN32)
#include <sys/wait.h>
#endif

namespace {

namespace fs = std::filesystem;

struct Output {
    int         code = -1;
    std::string out;
    std::string err;
};

// Run `command` (already quoted) with its streams captured in `dir`.
Output run(const std::string& command, const fs::path& dir) {
    const fs::path    out  = dir / "stdout.txt";
    const fs::path    err  = dir / "stderr.txt";
    const std::string full = std::format("{} > \"{}\" 2> \"{}\"", command, out.string(), err.string());
#if defined(_WIN32)
    // cmd.exe strips one pair of quotes around the whole line.
    const int status = std::system(("\"" + full + "\"").c_str());
    const int code   = status;
#else
    const int status = std::system(full.c_str());
    const int code   = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
    return { code, clotho::test::detail::read_file(out), clotho::test::detail::read_file(err) };
}

std::vector<fs::path> corpus() {
    const fs::path        tests = CLOTHO_TEST_DIR;
    std::vector<fs::path> designs;
    for (const fs::path& dir : { tests / ".." / "examples", tests / "sva" }) {
        for (const auto& entry : fs::directory_iterator(dir)) {
            const fs::path&   path = entry.path();
            const std::string name = path.filename().string();
            // The benchmarks run for seconds each and exercise nothing the rest do not.
            if ((path.extension() == ".v" || path.extension() == ".sv") && name.find("bench") == std::string::npos) {
                designs.push_back(path);
            }
        }
    }
    std::ranges::sort(designs);
    return designs;
}

void check_tier(std::string_view flags) {
    const fs::path dir = fs::temp_directory_path() / clotho::test::detail::unique_stem();
    fs::create_directories(dir);
#if defined(_WIN32)
    const fs::path exe = dir / "design.exe";
#else
    const fs::path exe = dir / "design";
#endif
    const std::vector<fs::path> designs = corpus();
    REQUIRE(designs.size() > 40);
    for (const fs::path& design : designs) {
        CAPTURE(design.string());
        const Output simulated = run(std::format("\"{}\" run {} \"{}\"", CLOTHO_EXE, flags, design.string()), dir);
        const Output built =
          run(std::format("\"{}\" build {} -o \"{}\" \"{}\"", CLOTHO_EXE, flags, exe.string(), design.string()), dir);
        REQUIRE(built.code == 0);
        CHECK(built.out.empty());
        const Output executed = run(std::format("\"{}\"", exe.string()), dir);
        CHECK(executed.code == simulated.code);
        CHECK(executed.out == simulated.out);
        CHECK(built.err + executed.err == simulated.err);
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}

} // namespace

TEST_CASE("executable: simulates as run does") {
    check_tier("");
}

TEST_CASE("executable: simulates as run does, optimized and bounds-checked") {
    check_tier("-O --sanitize=bounds");
}

// An ELF linker takes what follows `@@` in a symbol for its version, and symbols are named after
// what the design declares.
TEST_CASE("executable: names that differ after an @ stay apart") {
    const fs::path dir = fs::temp_directory_path() / clotho::test::detail::unique_stem();
    fs::create_directories(dir);
    const fs::path design = dir / "names.sv";
    std::ofstream(design) << R"(
class R; endclass
interface class I #(string S = ""); pure virtual function int f(); endclass
class C #(string S = "", int V = 0) extends R implements I #(S);
  virtual function int f(); return V; endfunction
endclass
module top;
  R r;
  C #("a@@b", 5) c;
  C #("a@@c", 5) d;
  C #("@") e = new; // Escaped, its symbol has the name of the next one's.
  C #("%40") f = new;
  I #("a@@b") i;
  task \t@@a ; #1 $display("a"); endtask
  task \t@@b ; #1 $display("b"); endtask
  initial begin
    int other, same;
    c = new; r = c; i = c;
    other = $cast(d, r);
    same = $cast(c, r);
    $display("%0d %0d %0d", other, same, i.f());
    if (e == null || f == null) $display("null");
    \t@@a ();
    \t@@b ();
  end
endmodule
)";
    const fs::path exe = dir / "names.exe";
    const Output   built =
      run(std::format("\"{}\" build -o \"{}\" \"{}\"", CLOTHO_EXE, exe.string(), design.string()), dir);
    REQUIRE_MESSAGE(built.code == 0, built.err);
    const Output executed = run(std::format("\"{}\"", exe.string()), dir);
    CHECK(executed.code == 0);
    CHECK(clotho::test::detail::unix_lines(executed.out) == "0 1 5\na\nb\n");
    std::error_code ec;
    fs::remove_all(dir, ec);
}
