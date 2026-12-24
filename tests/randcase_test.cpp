#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module and capture stdout (mirrors sysfunc_test.cpp / case_test.cpp).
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

// A zero-weight branch is never taken, and when every weight is zero no branch
// runs at all (LRM 18.16). The optional all-zero warning is not emitted.
TEST_CASE("randcase zero weights") {
    constexpr std::string_view src = R"(
        module m;
            int x, i, miss;
            initial begin
                x = 99;
                randcase
                    0 : x = 1;
                    0 : x = 2;
                endcase
                $display("all zero x=%0d", x);
                for (i = 0; i < 200; i++) begin
                    randcase
                        0 : x = 5;
                        7 : x = 6;
                    endcase
                    if (x != 6) miss++;
                end
                $display("zero arm taken %0d times", miss);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "all zero x=99\nzero arm taken 0 times\n");
}

// Zero total at 64 bits: no branch runs and, as for a narrow sum, no draw is taken
// from the process stream, so the value after the randcase is the one without it.
// Oracle: 18.16 ("no branch is taken"); the draw count is the contract of
// docs/design/randsequence.md section 12.
TEST_CASE("randcase with an all-zero wide sum takes no branch and no draw") {
    constexpr std::string_view src = R"(
        module m;
            longint unsigned z;
            int              x, r0, r1, r2;
            initial begin
                z  = 0;
                x  = 99;
                r0 = $urandom(7);
                r1 = $urandom;
                r0 = $urandom(7);
                randcase
                    z : x = 1;
                    z : x = 2;
                endcase
                r2 = $urandom;
                $display("x=%0d same=%0d", x, r1 == r2);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "x=99 same=1\n");
}

// A sum of at most 32 bits takes exactly one draw, the same one $urandom_range
// (sum - 1, 0) takes: the wide path must not move a narrow randcase's stream
// (docs/design/randsequence.md section 12). The randcase here picks branch 2 or
// 1 from the same draw as the range call, so both leave the stream in one state.
TEST_CASE("randcase over a narrow sum draws once") {
    constexpr std::string_view src = R"(
        module m;
            int x, r0, r1, r2, t;
            initial begin
                r0 = $urandom(11);
                randcase
                    8'd3 : x = 1;
                    8'd5 : x = 2;
                endcase
                r1 = $urandom;
                r0 = $urandom(11);
                t  = $urandom_range(7, 0);
                r2 = $urandom;
                $display("%0d %0d", r1 == r2, x == (t < 3 ? 1 : 2));
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1\n");
}
