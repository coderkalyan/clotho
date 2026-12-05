// A saved feedback profile applied to a later compilation: it changes code layout
// only, it reaches every body of the design it came from, and a body that changed
// since gets nothing from it.
#include <doctest/doctest.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

std::string slurp(std::FILE* f) {
    std::rewind(f);
    std::string out;
    char        buf[512];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
    }
    return out;
}

struct RunOutput {
    std::string out;
    std::string err;
};

// Run `source` with `cfg`, capturing stdout and stderr.
RunOutput run(std::string_view source, const ir::SimulationConfig& cfg) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    std::FILE* out = std::tmpfile();
    std::FILE* err = std::tmpfile();
    REQUIRE(out != nullptr);
    REQUIRE(err != nullptr);
    std::fflush(stdout);
    std::fflush(stderr);
    const int saved_out = dup(fileno(stdout));
    const int saved_err = dup(fileno(stderr));
    dup2(fileno(out), fileno(stdout));
    dup2(fileno(err), fileno(stderr));
    ir::run_jit(*r.module, nullptr, cfg, {}, loc_resolver(r));
    std::fflush(stdout);
    std::fflush(stderr);
    dup2(saved_out, fileno(stdout));
    dup2(saved_err, fileno(stderr));
    close(saved_out);
    close(saved_err);
    RunOutput o{ slurp(out), slurp(err) };
    std::fclose(out);
    std::fclose(err);
    return o;
}

constexpr std::string_view kDesign = R"(
module m;
  bit clk;
  int a, b, n;
  always @(posedge clk) begin
    if (a % 3 == 0) b <= b + 1;
    else b <= b - 1;
  end
  always @(a) n = (a > 4) ? n + 1 : n;
  initial begin
    for (int i = 0; i < 20; i++) begin
      a = i;
      #1 clk = 1;
      #1 clk = 0;
    end
    $display("%0d %0d", b, n);
  end
endmodule
)";

} // namespace

TEST_CASE("feedback: a saved profile weights every body of its design and changes no output") {
    const std::string path =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".prof")).string();
    ir::SimulationConfig save;
    save.feedback_save    = path;
    const RunOutput plain = run(kDesign, save);

    ir::SimulationConfig use;
    use.feedback_use     = path;
    const RunOutput laid = run(kDesign, use);
    CHECK(laid.out == plain.out);
    CHECK(laid.err.find("0 changed since the profile, 0 not in it") != std::string::npos);
    CHECK(laid.err.find(" 0 bodies weighted") == std::string::npos);

    // One process gains a branch: its layout and so its fingerprint change, and the
    // profile no longer applies to it; the other bodies still match.
    std::string       edited(kDesign);
    const std::string from = "n = (a > 4) ? n + 1 : n;";
    edited.replace(edited.find(from), from.size(), "if (a > 4) n = n + 1; else if (a < 2) n = n + 2;");
    const RunOutput stale = run(edited, use);
    CHECK(stale.err.find("1 changed since the profile") != std::string::npos);
    std::remove(path.c_str());
}
