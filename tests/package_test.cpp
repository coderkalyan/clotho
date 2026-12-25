#include <doctest/doctest.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

#include <cstdio>

using namespace clotho;

namespace {

// Writes `text` to a fresh temp file and returns its path; the file is removed
// by RAII on scope exit (same pattern as lower_test.cpp's multi-file case).
struct TempSource {
    std::filesystem::path path;
    explicit TempSource(std::string_view name, std::string_view text)
      : path(std::filesystem::temp_directory_path() / name) {
        std::ofstream(path) << text;
    }
    ~TempSource() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

} // namespace

// A package is compiled once and shared: two modules importing the same
// package resolve the same typedef/parameter/function, and multi-file
// compilation (package in one file, consumer in another) needs only the
// existing lower_files / shared-Compilation path.
TEST_CASE("package shared across files and across multiple importing modules") {
    TempSource pkg_file("clotho_pkg_test_pkg.sv", R"(
        package p;
            parameter int W = 8;
            typedef logic [7:0] byte_t;
            function automatic int double_it(int x);
                return x * 2;
            endfunction
        endpackage
    )");
    TempSource top_file("clotho_pkg_test_top.sv", R"(
        module m1;
            import p::*;
            byte_t b;
            initial begin
                b = 8'hFE;
                $display("m1 W=%0d b=%h double=%0d", W, b, double_it(4));
            end
        endmodule
        module m2;
            import p::*;
            initial $display("m2 W=%0d double=%0d", W, double_it(5));
        endmodule
    )");

    // .string(), not .native(): path::string_type is wstring on Windows.
    const std::string                     pkg_path{ pkg_file.path.string() };
    const std::string                     top_path{ top_file.path.string() };
    const std::array<std::string_view, 2> paths{ pkg_path, top_path };
    const LowerResult                     r = lower_files(paths);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);
    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));

    ir::run_jit(*r.module);

    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);

    std::rewind(tmp);
    std::string out;
    char        buf[256];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);

    CHECK(out == "m1 W=8 b=fe double=8\nm2 W=8 double=10\n");
}

// LRM 26.3: once a reference imports a wildcard symbol into a scope, a later
// declaration or explicit import from another package is reported there, not at the use.
TEST_CASE("wildcard import collision is reported at the later declaration") {
    const LowerResult direct = lower_text(R"(package p; int x; endpackage
module t;
  import p::*;
  initial x = 1;
  int x;
endmodule
)");
    REQUIRE(!direct.ok);
    CHECK(direct.diagnostic_text().find(":5:7: error: import of 'x' collides") != std::string::npos);

    const LowerResult nested = lower_text(R"(package p; int x; endpackage
module t;
  import p::*;
  if (1) begin : b
    initial x = 1;
  end
  int x;
endmodule
)");
    REQUIRE(!nested.ok);
    CHECK(nested.diagnostic_text().find(":7:7: error: import of 'x' collides") != std::string::npos);

    const LowerResult explicit_imp = lower_text(R"(package p; int c; endpackage
package q; int c; endpackage
module t;
  import q::*;
  initial $display(c);
  import p::c;
endmodule
)");
    REQUIRE(!explicit_imp.ok);
    CHECK(explicit_imp.diagnostic_text().find(":6:13: error: import of 'c' collides") != std::string::npos);

    // Legal: explicit import from the same package after a wildcard use (LRM 26.3).
    const LowerResult same_pkg = lower_text(R"(package p; int x = 7; endpackage
module t;
  import p::*;
  initial $display("%0d", x);
  import p::x;
endmodule
)");
    REQUIRE_MESSAGE(same_pkg.ok, same_pkg.diagnostic_text());
}

TEST_CASE("package initializers with repeated array-method iterator and pattern-var names") {
    constexpr std::string_view src = R"(
        package p;
            int a[3] = '{1, 2, 3};
            int item = 99;
            int s = a.sum with (item * 2);
            int t = a.sum with (item * 3);
            int u = a.sum(el) with (el * 4);
            int v = a.sum(el) with (el * 5);
            int x = 5;
            int y1 = x matches .y ? y : 0;
            int y2 = x matches .y ? y + 1 : 0;
        endpackage
        int ua[3] = '{1, 2, 3};
        int us = ua.sum with (item * 2);
        int ut = ua.sum with (item * 3);
        module top;
            initial begin
                $dumpfile("pkg_iter.vcd");
                $dumpvars;
                #1 $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d",
                            p::item, p::s, p::t, p::u, p::v, p::y1, p::y2, us, ut);
            end
        endmodule
    )";
    const LowerResult r = lower_text(src);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);
    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));

    ir::run_jit(*r.module);

    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);

    std::rewind(tmp);
    std::string out;
    char        buf[256];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);

    CHECK(out == "99 12 18 24 30 5 6 12 18\n");
    std::ifstream     vcd("pkg_iter.vcd");
    const std::string text((std::istreambuf_iterator<char>(vcd)), std::istreambuf_iterator<char>());
    CHECK(text.find("$scope module p $end") != std::string::npos);
    CHECK(text.find("item $end") != std::string::npos);
    CHECK(text.find("__item") == std::string::npos);
    CHECK(text.find("__el") == std::string::npos);
    CHECK(text.find("__y") == std::string::npos);
    CHECK(text.find(" s $end") != std::string::npos);
    CHECK(text.find(" t $end") != std::string::npos);
    std::filesystem::remove("pkg_iter.vcd");
}
