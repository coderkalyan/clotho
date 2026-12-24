#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module and capture stdout (mirrors dynamic_array_test.cpp).
// Expectations are cross-checked against iverilog (the LRM 7.4.5 oracle).
std::string run_capture(std::string_view source) {
    const LowerResult r = lower_text(source);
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
    return out;
}

} // namespace

// Regression: a variable index into a fixed-size unpacked array (a "memory")
// had no bounds guard at all -- an out-of-range write walked off the array's
// flat storage and corrupted adjacent global state (SIGSEGV), and the same
// gap applied to a nonblocking write (which stages a raw destination pointer
// into a deferred record replayed unconditionally in the NBA region). Verified
// vs iverilog 13 (ivtest memidxrng/memport_bs/array_lval_select{1,2}).

TEST_CASE("out-of-range nonblocking write to a fixed-size unpacked array is a no-op, "
         "in-bounds writes still land") {
    constexpr std::string_view src = R"(
        module m;
            reg mem[3:0];
            integer i;
            initial begin
                for (i = 0; i < 255; i = i + 1) mem[i] <= 1'b1;
                #1;
                $display("%b %b %b %b", mem[0], mem[1], mem[2], mem[3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1 1 1\n");
}

// LRM 7.4.5 / Table 7-1: an out-of-range read of an unpacked array of a 2-state
// element yields 0 in every element, so it compares equal to zeros. Feeding an
// element from a 4-state source that is z makes the compiler keep the array in
// the packed (must/may) layout; the default image must follow the element's
// domain and not that layout. Oracle: the LRM clause and Table 7-1.
TEST_CASE("a whole-element read past a 2-state array yields zeros even when its slots are packed") {
    constexpr std::string_view src = R"(
        module m;
            typedef bit [7:0] arr_t [4];
            logic [7:0] zsrc;
            bit   [7:0] g [3][4];
            arr_t       k, zeros;
            int         i;
            initial begin
                zsrc = 8'bz;
                g[0][0] = zsrc;
                zeros = '{0, 0, 0, 0};
                i = 7;
                k = g[i];
                $display("%b %b", k == zeros, k != zeros);
                i = -1;
                k = g[i];
                $display("%b %b", k == zeros, k != zeros);
                i = 1;
                k = g[i];
                $display("%b", k == zeros);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 0\n1 0\n1\n");
}
