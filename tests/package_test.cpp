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
