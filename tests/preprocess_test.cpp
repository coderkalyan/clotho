#include <doctest/doctest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

namespace fs = std::filesystem;

// A scratch directory that writes source files to disk (slang's Driver loads
// files from disk, and `` `include `` search needs real paths) and removes them
// on destruction.
struct ScratchDir {
    fs::path root;
    ScratchDir()
      : root(fs::temp_directory_path() /
             fs::path(test::detail::unique_stem())) {
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::create_directories(root);
    }
    ~ScratchDir() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    // Write `contents` to `rel` (creating parent dirs) and return the full path.
    fs::path write(const fs::path& rel, std::string_view contents) const {
        const fs::path p = root / rel;
        fs::create_directories(p.parent_path());
        std::ofstream(p) << contents;
        return p;
    }
};

// Lower via the slang-Driver entry (source files + preprocessor flags exactly
// as the CLI passes them), JIT, and capture stdout. Mirrors run_capture in the
// backend tests.
std::string run_args(const std::vector<std::string>& args) {
    std::vector<std::string_view> views(args.begin(), args.end());
    const LowerResult             r = lower_sources(views);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    return test::capture_stdout([&] { ir::run_jit(*r.module, nullptr, {}, {}); });
}

} // namespace

// -- `+define` / `-D` macro predefines (LRM 22.5.1) ---------------------

TEST_CASE("command-line define selects an `ifdef branch") {
    ScratchDir dir;
    const auto top = dir.write("top.sv", R"(
module m;
  initial begin
`ifdef FOO
    $display("foo_on");
`else
    $display("foo_off");
`endif
  end
endmodule
)");
    const std::string tp = top.string();

    SUBCASE("-D form") { CHECK(run_args({"-DFOO", tp}) == "foo_on\n"); }
    SUBCASE("+define+ form") { CHECK(run_args({"+define+FOO", tp}) == "foo_on\n"); }
    SUBCASE("undefined") { CHECK(run_args({tp}) == "foo_off\n"); }
}

TEST_CASE("command-line define carries a value") {
    ScratchDir dir;
    const auto top = dir.write("top.sv", R"(
module m;
  initial $display("w=%0d", `WIDTH);
endmodule
)");
    const std::string tp = top.string();
    CHECK(run_args({"-DWIDTH=12", tp}) == "w=12\n");
    CHECK(run_args({"+define+WIDTH=9", tp}) == "w=9\n");
}

// -- `+incdir` / `-I` include search dirs (LRM 22.4) --------------------

TEST_CASE("include dir resolves a `include from a search path") {
    ScratchDir dir;
    dir.write("inc/defs.svh", "localparam int K = 7;\n");
    const auto top = dir.write("top.sv", R"(
module m;
`include "defs.svh"
  initial $display("k=%0d", K);
endmodule
)");
    const std::string tp     = top.string();
    const std::string incdir = (dir.root / "inc").string();
    CHECK(run_args({"-I" + incdir, tp}) == "k=7\n");
    CHECK(run_args({"+incdir+" + incdir, tp}) == "k=7\n");
}

TEST_CASE("include without a matching search dir fails loudly") {
    ScratchDir dir;
    const auto top = dir.write("top.sv", R"(
module m;
`include "missing.svh"
  initial $display("unreachable");
endmodule
)");
    const std::string             tp    = top.string();
    std::vector<std::string_view> views = {tp};
    const LowerResult             r     = lower_sources(views);
    CHECK_FALSE(r.ok);
}

// -- single compilation unit (LRM 3.12) ---------------------------------

// Files are merged into one CU, so a macro defined in one file is visible in a
// later one. This is the chosen default (docs/TODO.md); under multi-unit it
// would be an undeclared-macro error.
TEST_CASE("macro defined in one file is visible in a later file (single unit)") {
    ScratchDir dir;
    const auto a = dir.write("a.sv", "`define SHARED 42\n");
    const auto b = dir.write("b.sv", R"(
module m;
  initial $display("s=%0d", `SHARED);
endmodule
)");
    CHECK(run_args({a.string(), b.string()}) == "s=42\n");
}

// -- mixed / defaulted time scales (LRM 3.14.2.2) -----------------------

// A design element with no time scale, in a design where another element has
// one, is rejected: nothing says what its delays mean. `--timescale` supplies
// that missing default, which is what `clotho --loose-timescale` turns on when
// the operator has not named one (src/main.cpp).
TEST_CASE("a design mixing timescaled and untimescaled elements needs a default") {
    ScratchDir dir;
    // Order matters: `singleUnit` carries a `timescale directive into later
    // files, so the un-annotated element has to come first to be un-annotated.
    const auto b = dir.write("b.sv", R"(
module b;
  initial begin #5; $display("b %0d", $time); end
endmodule
module top; a ai(); b bi(); endmodule
)");
    const auto a = dir.write("a.sv", R"(`timescale 1us/1ns
module a;
  initial begin #5; $display("a %0d", $time); end
endmodule
)");

    SUBCASE("rejected with no default") {
        const std::string             bp    = b.string();
        const std::string             ap    = a.string();
        std::vector<std::string_view> views = { bp, ap, "--top", "top" };
        const LowerResult             r     = lower_sources(views);
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(r.diagnostic_text().find("does not have a time scale defined") != std::string::npos,
                      r.diagnostic_text());
    }

    // Each scope reports $time in its own units: 5us in a, 5ns in b.
    SUBCASE("accepted with a default, which scales the un-annotated element") {
        CHECK(run_args({ b.string(), a.string(), "--top", "top", "--timescale=1ns/1ns" }) == "b 5\na 5\n");
    }
}

// -- `begin_keywords / typo recovery (LRM 22.14) -------------------------

TEST_CASE("reserved keywords from IEEE 1800-2023 are not recovered as typos under `begin_keywords") {
    auto check_no_typo = [](std::string_view decl) {
        std::string src = "`begin_keywords \"1364-2005\"\n";
        src += decl;
        src += "\n`end_keywords\nmodule t;\nendmodule\n";
        const LowerResult r = lower_text(src);
        INFO(src);
        CHECK_FALSE(r.ok);
        const std::string diag = r.diagnostic_text();
        INFO(diag);
        CHECK(diag.find("did you mean") == std::string::npos);
        CHECK(diag.find("member not allowed") == std::string::npos);
    };

    SUBCASE("interface / endinterface") {
        check_no_typo("interface bus; endinterface");
    }
    SUBCASE("package / endpackage") {
        check_no_typo("package p; endpackage");
    }
    SUBCASE("program / endprogram") {
        check_no_typo("program pr; endprogram");
    }
    SUBCASE("checker / endchecker") {
        check_no_typo("checker c; endchecker");
    }
    SUBCASE("clocking / endclocking") {
        check_no_typo("clocking cb; endclocking");
    }
    SUBCASE("property / endproperty") {
        check_no_typo("property p; endproperty");
    }
    SUBCASE("sequence / endsequence") {
        check_no_typo("sequence s; endsequence");
    }

    SUBCASE("non-keyword typos still report did you mean") {
        const LowerResult r = lower_text(R"(
            module m;
                alwasy @(posedge clk) begin end
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("did you mean 'always'") != std::string::npos);

        const LowerResult r2 = lower_text(R"(
            module m;
                property p;
                    1;
                endpropety
            endmodule
        )");
        CHECK_FALSE(r2.ok);
        CHECK(r2.diagnostic_text().find("did you mean 'endproperty'") != std::string::npos);
    }

    SUBCASE("endinterface is a legal identifier under 1364-2005") {
        CHECK(test::run_capture(R"(
`begin_keywords "1364-2005"
module m;
    reg endinterface;
    initial begin
        endinterface = 1'b1;
        $display("%0d", endinterface);
    end
endmodule
`end_keywords
        )") == "1\n");
    }
}
