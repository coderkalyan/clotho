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

// -- directives hidden in `define inside ignored branches (LRM 22.6) ---

TEST_CASE("conditional directives inside a `define do not end an ignored branch") {
    ScratchDir dir;
    const auto top = dir.write("top.sv", R"(
module t;
  initial begin
`ifdef NONE
`define M1 `else
    $display("wrong 1");
`define M2 `elsif NONE
    $display("wrong 2");
`define M3 1 \
  `else
    $display("wrong 3");
`define M4 1 // trailing \
  `endif
    $display("wrong 4");
`ifdef INNER
`define M5 `endif
    $display("wrong 5");
`endif
`define M6
`else
    $display("taken else");
`endif
    $display("done");
  end
endmodule
)");
    CHECK(run_args({ top.string() }) == "taken else\ndone\n");
}

// -- directive names in `ifdef / `elsif / `ifndef (LRM 22.6) ------------

TEST_CASE("`ifdef and `elsif treat compiler directive names as undefined") {
    ScratchDir dir;
    const auto top = dir.write("top.sv", R"(
module t;
  initial begin
`ifdef __LINE__
    $display("bad line");
`elsif __FILE__
    $display("bad file");
`elsif (define || __LINE__)
    $display("bad expr");
`else
    $display("none");
`endif
`ifndef __LINE__
    $display("no line");
`endif
`ifndef __FILE__
    $display("no file");
`endif
`ifdef __slang__
    $display("builtin");
`endif
`define USER_MACRO 1
`ifdef USER_MACRO
    $display("user");
`endif
  end
endmodule
)");
    CHECK(run_args({ top.string() }) == "none\nno line\nno file\nbuiltin\nuser\n");
}

// -- `__FILE__` stability across later `line directives (LRM 22.12) ----

TEST_CASE("`__FILE__ survives later `line directives") {
    ScratchDir dir;
    const auto top = dir.write("top.sv", R"(
module t;
  initial begin
`line 1 "inner.v" 1
    $display("%s %0d", `__FILE__, `__LINE__);
`line 20 "outer.v" 2
    $display("%s %0d", `__FILE__, `__LINE__);
`line 100 "third.v" 0
    $display("%s %0d", `__FILE__, `__LINE__);
`line 200 "a_much_longer_virtual_filename_beyond_sso.v" 0
    $display("%s %0d", `__FILE__, `__LINE__);
  end
endmodule
)");
    CHECK(run_args({ top.string() }) ==
          "inner.v 1\nouter.v 20\nthird.v 100\na_much_longer_virtual_filename_beyond_sso.v 200\n");
}

// -- invalid directive arguments (LRM 22.8, 22.9) -----------------------

TEST_CASE("invalid `default_nettype and `unconnected_drive arguments report one error") {
    ScratchDir dir;

    SUBCASE("default_nettype supply0") {
        const auto        top = dir.write("dn_supply.sv", "`default_nettype supply0\nmodule t;\nendmodule\n");
        const std::string tp  = top.string();
        std::vector<std::string_view> views = { tp };
        const LowerResult             r     = lower_sources(views);
        CHECK_FALSE(r.ok);
        const std::string diag = r.diagnostic_text();
        CHECK_MESSAGE(diag.find("expected net type specifier") != std::string::npos, diag);
        CHECK_MESSAGE(diag.find("expected a declaration name") == std::string::npos, diag);
    }

    SUBCASE("default_nettype missing at newline does not swallow module") {
        const auto                    top   = dir.write("dn_missing.sv", "`default_nettype\nmodule t;\nendmodule\n");
        const std::string             tp    = top.string();
        std::vector<std::string_view> views = { tp };
        const LowerResult             r     = lower_sources(views);
        CHECK_FALSE(r.ok);
        const std::string diag = r.diagnostic_text();
        CHECK_MESSAGE(diag.find("expected net type specifier") != std::string::npos, diag);
        CHECK_MESSAGE(diag.find("expected a declaration name") == std::string::npos, diag);
    }

    SUBCASE("unconnected_drive supply1") {
        const auto        top = dir.write("ud_supply.sv", "`unconnected_drive supply1\nmodule t;\nendmodule\n");
        const std::string tp  = top.string();
        std::vector<std::string_view> views = { tp };
        const LowerResult             r     = lower_sources(views);
        CHECK_FALSE(r.ok);
        const std::string diag = r.diagnostic_text();
        CHECK_MESSAGE(diag.find("expected pull1 or pull0 strength") != std::string::npos, diag);
        CHECK_MESSAGE(diag.find("expected a declaration name") == std::string::npos, diag);
    }

    SUBCASE("valid default_nettype wire still compiles") {
        const auto top = dir.write("dn_wire.sv", R"(
`default_nettype wire
module t;
  initial $display("ok");
endmodule
)");
        CHECK(run_args({ top.string() }) == "ok\n");
    }

    SUBCASE("default_nettype bad arg on same line as module still parses module") {
        const auto        top = dir.write("dn_same_line.sv", "`default_nettype supply0 module t;\nendmodule\n");
        const std::string tp  = top.string();
        std::vector<std::string_view> views = { tp };
        const LowerResult             r     = lower_sources(views);
        CHECK_FALSE(r.ok);
        const std::string diag = r.diagnostic_text();
        CHECK_MESSAGE(diag.find("expected net type specifier") != std::string::npos, diag);
        CHECK_MESSAGE(diag.find("expected a declaration name") == std::string::npos, diag);
    }
}

// -- comments inside stringified macro text (LRM 5.2, 22.5.1) -----------

TEST_CASE("comments inside macro stringify text leave a space") {
    ScratchDir dir;
    const auto top = dir.write("top.sv", R"(
`define BLOCK `"a/* comment */b`"
`define LINE `"a// comment \
b`"
`define TRIPLE `"""a/* comment */b`"""
`define ARG(x) `"x`"
module t;
  initial begin
    $display(`BLOCK);
    $display(`LINE);
    $display(`TRIPLE);
    $display(`ARG(p/* c */q));
  end
endmodule
)");
    CHECK(run_args({ top.string() }) == "a b\na b\na b\np q\n");
}

// -- `__LINE__` in multi-line macro usages (LRM 22.13, 22.2) ------------

TEST_CASE("`__LINE__ in macro text expands to the last line of the usage") {
    ScratchDir dir;
    const auto top = dir.write("top.sv", R"(
`define SHOW(x) $display("text %0d, arg %0d", `__LINE__, x)
`define INNER `__LINE__
`define OUTER(x) $display("nested %0d, arg %0d", `INNER, x)
module t;
  initial begin
    `SHOW(
      `__LINE__
    );
    `OUTER(
      `__LINE__
    );
    `SHOW(`__LINE__);
  end
endmodule
)");
    CHECK(run_args({ top.string() }) == "text 9, arg 8\nnested 12, arg 11\ntext 13, arg 13\n");
}

TEST_CASE("`__LINE__ in a macro default argument expands to the last line of the usage") {
    ScratchDir dir;
    const auto top = dir.write("top.sv", R"(
`define DEF(x = `__LINE__) x
`define INNER `__LINE__
`define DEF2(x = `INNER) x
`define TWO(a, b = `__LINE__) $display("two %0d %0d", a, b)
module t;
  initial begin
    $display("empty %0d", `DEF(
    ));
    $display("nested %0d", `DEF2(
    ));
    $display("actual %0d", `DEF(
      `__LINE__
    ));
    `TWO(
      1
    );
    `TWO(`__LINE__,
    );
  end
endmodule
)");
    CHECK(run_args({ top.string() }) == "empty 9\nnested 11\nactual 13\ntwo 1 17\ntwo 18 19\n");
}

TEST_CASE("backslash line after a completed macro definition is not absorbed") {
    // IEEE 1800-2023 22.5.1: the newline ends `define EMPTY, so a following backslash
    // line is parsed outside the macro definition and reported as a misplaced macro
    // operator instead of absorbing the rest of the file into EMPTY.
    const LowerResult empty_then_bs = lower_text("`define EMPTY\n"
                                                 "\\\n"
                                                 "module m; initial $display(\"OK\"); endmodule\n");
    CHECK(!empty_then_bs.ok);
    CHECK(empty_then_bs.diagnostic_text().find("macro operators may only be used within a macro definition") !=
          std::string::npos);
    CHECK(empty_then_bs.diagnostic_text().find("no top-level modules") == std::string::npos);

    const LowerResult define_after_bs = lower_text("`define EMPTY\n"
                                                   "\\\n"
                                                   "`define BAR 1\n"
                                                   "module m; initial $display(\"%0d\", `BAR); endmodule\n");
    CHECK(!define_after_bs.ok);
    CHECK(define_after_bs.diagnostic_text().find("macro operators may only be used within a macro definition") !=
          std::string::npos);
    CHECK(define_after_bs.diagnostic_text().find("unknown macro") == std::string::npos);

    // Real continuations at the end of a macro line still continue the definition.
    CHECK(test::run_capture(R"(
`define EMPTY_CONT \
1
`define TWOCONT \
\
4
module m;
  initial $display("%0d %0d", `EMPTY_CONT, `TWOCONT);
endmodule
)") == "1 4\n");
}
