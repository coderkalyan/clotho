#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

// Unbased unsized literals '0/'1/'x/'z (LRM 5.7.1): the single bit fills the
// whole context-determined width. Expectations cross-checked against Icarus
// Verilog.

namespace {

// JIT-run a module and capture stdout (mirrors display_test.cpp).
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

// Based unsized literals whose high-order digit is x or z (LRM 5.7.1): "Unsized
// unsigned literal constants where the high-order bit is unknown (X or x) or
// high-impedance (Z or z) shall be extended to the size of the expression
// containing the literal constant", with x or z rather than zeros. Without that
// the literal stops at 32 bits and the rest of a wider context reads 0. slang
// owns the extension (patches/slang-unsized-xz-extend.patch), for the AST Clotho
// lowers and for every value it folds. Expectations are the LRM text; Icarus
// Verilog 13 agrees except where noted.

// The literal takes the size of the expression around it (LRM 11.8.1): the other
// operand of a comparison or bitwise operator, the arms of `?:`, a cast, a call
// argument. Self-determined it is still 32 bits.
TEST_CASE("unsized based x/z literal takes the size of its expression") {
    CHECK(run_capture(R"(
        module m;
            logic [63:0] v = 64'bz;
            function automatic logic [63:0] id(input logic [63:0] a);
                return a;
            endfunction
            initial begin
                $display("%b %b %b", 64'bz === 'bz, 64'bx === 'bx, v === 'bz);
                $display("%h", 'hx3 | 64'h0);
                $display("%h", 1'b1 ? 'hz : 40'h0);
                $display("%h", 64'('hx3));
                $display("%h", id('bx));
                $display("%h", 'bx);
            end
        endmodule
    )") == "1 1 1\n"
           "xxxxxxxxxxxxxxx3\n"
           "zzzzzzzzzz\n"
           "xxxxxxxxxxxxxxx3\n"
           "xxxxxxxxxxxxxxxx\n"
           "xxxxxxxx\n");
}

// A port connection is an assignment-like context (LRM 10.8), so an unsized x or z
// literal connected to a port wider than 32 bits fills the port. Icarus Verilog 13
// is not followed: it warns "Padding 68 high bits of the port" and zero-pads them.
TEST_CASE("an unsized x or z literal connected to a wide port fills the port") {
    CHECK(run_capture(R"(
        module sub(input logic [99:0] in, output logic [99:0] o);
            assign o = in;
        endmodule
        module m;
            logic [99:0] o1, o2;
            sub s1(.in('bx), .o(o1));
            sub s2(.in('hz), .o(o2));
            initial #1 $display("%h %h", o1, o2);
        endmodule
    )") == "xxxxxxxxxxxxxxxxxxxxxxxxx zzzzzzzzzzzzzzzzzzzzzzzzz\n");
}

// An untyped parameter whose value is unsized takes an implementation-dependent
// width of at least 32 bits (LRM 6.20.2), although `'1` alone is one bit wide in
// a self-determined context (5.7.1). docs/LRM_NOTES.md note 45.
TEST_CASE("an untyped parameter set to '1 is at least 32 bits of ones") {
    const std::string out = run_capture(R"(
        module m;
            parameter P = '1;
            initial $display("%0d %h", $bits(P), P);
        endmodule
    )");
    CHECK(out == "32 ffffffff\n");
}
