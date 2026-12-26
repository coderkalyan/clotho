#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"

using namespace clotho;
using test::run_capture;

// Unbased unsized literals '0/'1/'x/'z (LRM 5.7.1): the single bit fills the
// whole context-determined width. Expectations cross-checked against Icarus
// Verilog.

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

// LRM 5.7.1: an unsized number that requires more than 32 bits has at least the minimum width
// for its value, including a sign bit if signed. So an unsized signed based number with bit 31
// set is positive and 33 bits wide, and 'sh7fff_ffff (which fits 32 bits with its sign bit) is
// still 32. The decimal and octal forms follow the same rule, and so does a value above 64 bits.
TEST_CASE("an unsized signed based literal is positive and as wide as its value plus a sign bit") {
    const std::string out = run_capture(R"(
        module m;
            longint v;
            initial begin
                v = 'sh8000_0000;                        $display("%0d", v);
                $display("%0d", $bits('sh8000_0000));
                $display("%0d", -'sh8000_0000);
                $display("%0d", 'sh8000_0000 + 1);
                $display("%0d", $bits('sh7fff_ffff));
                $display("%0d", 'sh7fff_ffff);
                $display("%0d", 'sh1_0000_0000_0000_0000);
                $display("%0d", $bits('sd4294967295));
                $display("%0d", 'sd4294967295);
                $display("%0d", $bits('so37777777777));
                $display("%0d", 'so37777777777);
                $display("%0d", 'h8000_0000);
            end
        endmodule
    )");
    CHECK(out == "2147483648\n33\n-2147483648\n2147483649\n32\n2147483647\n"
                 "18446744073709551616\n33\n4294967295\n33\n4294967295\n2147483648\n");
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
