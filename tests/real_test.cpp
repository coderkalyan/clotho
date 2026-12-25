#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"

using namespace clotho;
using test::run_capture;

// End-to-end real / shortreal semantics (LRM 6.12, 11.x, 21.2). Every golden
// string here is cross-checked byte-for-byte against iverilog 12 unless a
// comment says otherwise.

namespace {

// Expect the frontend (or slang) to reject `source` with `needle` in the
// diagnostics.
void expect_reject(std::string_view source, std::string_view needle) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find(needle) != std::string::npos, r.diagnostic_text());
}

} // namespace

TEST_CASE("real literals, parameters, and display formats") {
    const std::string out = run_capture(R"(
        module t;
            real r;
            shortreal s;
            parameter real PI = 3.14159;
            parameter Q = 2.5; // untyped real parameter (LRM 6.20)
            initial begin
                r = 1.5;
                s = 0.25;
                $display("%g %g", r, s);
                $display("%g", PI);
                $display("%g", Q);
                $display("%f", 1.0 / 3.0);
                $display(2.0 ** -1);      // bare real: %g (LRM 21.2.1.1, 20.3.3)
                $display(1.6,, 0.0,, 1.5e10);
                $display(s);
                $display("%8.3f|", PI);   // C width/precision passthrough
                $display("%-8.2e|", 12345.0);
                $display("%e", 1e-3);
            end
        endmodule
    )");
    CHECK(out == "1.5 0.25\n3.14159\n2.5\n0.333333\n0.5\n1.6 0 1.5e+10\n0.25\n   3.142|\n1.23e+04|\n1.000000e-03\n");
}

TEST_CASE("real arithmetic and the LRM 11.4.3 power corners") {
    const std::string out = run_capture(R"(
        module t;
            real r;
            int  j;
            initial begin
                j = 2.0 ** -3'sb1 * 1000; // 0.5 * 1000
                $display("%0d", j);
                r = 9 ** 0.5;      $display("%g", r); // 3: int base converts to real
                r = 9.0 ** (1/2);  $display("%g", r); // 1: integer division truncates
                r = -3.0 ** 2.0;   $display("%g", r); // 9
                r = 7.5 + 2;       $display("%g", r); // mixed int/real converts
                r = -r;            $display("%g", r);
            end
        endmodule
    )");
    CHECK(out == "500\n3\n1\n9\n9.5\n-9.5\n");
}

TEST_CASE("real to integral conversion is exact at the target's width and signedness (LRM 6.12.1)") {
    // The real is rounded to the nearest integer, ties away from zero, and that
    // integer is assigned to the target: a value the target holds is exact (an
    // unsigned 64-bit above 2**63, an 80-bit signed), and one it does not keeps
    // its low bits (10.7). Expected values are the exact integers (iverilog gives
    // the same for the in-range ones).
    const std::string out = run_capture(R"(
        module t;
            real                r;
            longint unsigned    u64;
            longint             s64;
            logic [63:0]        l64;
            logic [79:0]        l80;
            logic signed [79:0] s80;
            integer             i32;
            initial begin
                r = 1.5e19;  u64 = r;  $display("%0d", u64);
                r = 9223372036854775808.0; u64 = r; $display("%0d", u64);
                r = 1e20;    l64 = r;  $display("%0d", l64);
                l80 = r;               $display("%0d", l80);
                r = -1e20;   s80 = r;  $display("%0d", s80);
                l80 = r;               $display("%0d", l80);
                r = -1e19;   s64 = r;  $display("%0d", s64);
                i32 = $rtoi(r * 10.0); $display("%0d", i32);
                r = 2.5;     s64 = r;  $display("%0d", s64);
                r = -2.5;    s80 = r;  $display("%0d", s80);
            end
        endmodule
    )");
    CHECK(out ==
          "15000000000000000000\n"
          "9223372036854775808\n"
          "7766279631452241920\n"
          "100000000000000000000\n"
          "-100000000000000000000\n"
          "1208825819614629174706176\n"
          "8446744073709551616\n"
          "-1661992960\n"
          "3\n"
          "-3\n");
}

TEST_CASE("real ?: follows the LRM 11.4.11 ambiguous-condition rule") {
    const std::string out = run_capture(R"(
        module t;
            real r;
            initial begin
                r = 1.5;
                $display("%g", r == 1.5 ? 10.0 : 20.0);
                $display("%g", (1'bx) ? 3.0 : 5.0); // unequal arms -> 0.0
                $display("%g", (1'bx) ? 4.0 : 4.0); // equal arms -> that value
            end
        endmodule
    )");
    CHECK(out == "10\n0\n4\n");
}

// A mixed real/integral `?:` used to reach the backend's integer-plane depth
// guard ("internal: integer plane of a real value") whenever one arm was not
// speculatable, because the lazy path's PHI merge only knew integer planes and
// string handles. iverilog 13 and Verilator 5.050 agree on all three lines.
TEST_CASE("a mixed real / integral ?: yields a real (LRM 11.4.11)") {
    const std::string out = run_capture(R"(
        module t;
            time et; real r; int i;
            initial begin
                i = 0;
                et = (i == 0) ? $realtime : et; // real arm + integral arm
                $display("et=%0t", et);
                r = (i == 0) ? 1.5 : i;         // real + int
                $display("r=%0g", r);
                r = (i == 1) ? i : 2.5;         // int + real
                $display("r2=%0g", r);
            end
        endmodule
    )");
    CHECK(out == "et=0\nr=1.5\nr2=2.5\n");
}

// LRM 11.4.11: "If both expressions are real, then the resulting type is real.
// If one expression is real and the other expression is shortreal or integral,
// the other expression is cast to real, and the resulting type is real. If one
// expression is shortreal and the other expression is integral, the integral
// expression is cast to shortreal, and the resulting type is shortreal."
// Every row runs twice: with two speculation-safe arms (the branchless packed
// select) and with a function-call arm, which `is_speculation_safe` refuses and
// so routes through `lower_lazy_conditional`'s SelectLazy merge. The last row
// pins the RESULT TYPE rather than the value: `(c ? 1 : 2.5) / 2` is 0.5 only
// if the chosen integral arm became 1.0, and 0 if it stayed an int.
TEST_CASE("the LRM 11.4.11 real promotion matrix over ?: arms") {
    const std::string out = run_capture(R"(
        module t;
            real r; shortreal s; time tm; longint li; int i; logic [3:0] q; bit c;
            function automatic real      fr(); return 7.25; endfunction
            function automatic shortreal fs(); return 7.25; endfunction
            function automatic int       fi(); return 3;    endfunction
            initial begin
                c = 1; i = 3; li = -5; tm = 40; q = 4'b10x1; s = 1.25;
                $display("%g %g", c ? 1.5 : i,   c ? i : 2.5);
                $display("%g %g", c ? 1.5 : s,   c ? s : 1.5);
                $display("%g %g", c ? s : i,     c ? i : s);
                $display("%g %g", c ? 1.5 : 2.5, c ? shortreal'(1.5) : shortreal'(2.5));
                $display("%g %g", c ? 1.5 : tm,  c ? 1.5 : li);
                $display("%g %g", c ? q : 1.5,   (i == 0) ? 1.5 : q); // x/z bits read as 0
                $display("%g %g", c ? fr() : i,  c ? fi() : 2.5);
                $display("%g %g", c ? fr() : shortreal'(2.5), c ? fs() : i);
                $display("%g %g", c ? fi() : fs(), c ? fr() : 2.5);
                $display("%g %g", c ? fr() : tm, c ? fr() : q);
                $display("%g", (i == 0) ? fr() : tm);
                $display("%g %g %g", (c ? 1 : 2.5) / 2, (c ? fi() : 2.5) / 2,
                                     (c ? 1 : shortreal'(2.5)) / 2);
            end
        endmodule
    )");
    CHECK(out == "1.5 3\n1.5 1.25\n1.25 3\n1.5 1.5\n1.5 1.5\n9 9\n7.25 3\n7.25 7.25\n"
                 "3 7.25\n7.25 7.25\n40\n0.5 1.5 0.5\n");
}

// The ambiguous-condition rule sees the PROMOTED arms, so `(1'bx) ? 3.0 : i`
// with i == 3 compares 3.0 against 3.0 and is logically equivalent. Table 11-20
// is defined for integral results only, so a non-equivalent real pair falls to
// the type default 0.0 — same reading as the string case, and what iverilog 13
// does. Verilator 5.050 instead returns the false arm here and is not an oracle
// for these three columns.
TEST_CASE("the ambiguous ?: rule applies after the real promotion") {
    const std::string out = run_capture(R"(
        module t;
            int i;
            function automatic real fr(); return 7.25; endfunction
            initial begin
                i = 3;
                $display("%g %g", (1'bx) ? fr() : 7.25, (1'bx) ? fr() : 5.0);
                $display("%g %g", (1'bx) ? 3.0 : i,     (1'bx) ? fr() : i);
                $display("%g %g", (1'bz) ? i : 3.0,     (1'bx) ? fr() : fr());
            end
        endmodule
    )");
    CHECK(out == "7.25 0\n3 0\n3 7.25\n");
}

// LRM 11.8.2: a real result converts a context-determined operand that is not real just
// before the operator, and the second operand of `**` is self-determined (11.4.3). A
// shortreal base therefore takes the real operator's path with its exponent converted to
// real. ** is left associative (Table 11-2). The integral widths of Table 11-21 are unchanged.
TEST_CASE("a shortreal ** operand of a real expression is a real power (LRM 11.8.2)") {
    const std::string out = run_capture(R"(
        module t;
            localparam real K = 1.0 + shortreal'(3.0) ** 2;
            real r;
            shortreal s = 3.0;
            int i = 3;
            longint big = 5;
            logic [7:0] u = 2;
            initial begin
                r = 1.0 + s ** 2;          $display("%g", r);
                r = 1.0 + s ** i;          $display("%g", r);
                r = 1.0 + s ** big;        $display("%g", r);
                r = 1.0 + (s ** 2) ** 2;   $display("%g", r);
                r = 1.0 + (2 ** s);        $display("%g", r);
                r = 1.0 + s ** 1 ** 2;     $display("%g", r);
                r = K;                     $display("%g", r);
                $display("%b %b", s ** 2 > 8.5, 1.0 + s ** 2 == 10.0);
                r = (s ** 2 > 8.0) ? 1.0 + s ** 2 : 2.0; $display("%g", r);
                r = 1 ? s ** 2 : 1.0;      $display("%g", r);
                r = 1.0 + (1 ? s ** 2 : 2); $display("%g", r);
                $display("%0d %0d", $bits(u ** 2), $bits(2 ** u));
            end
        endmodule
    )");
    CHECK(out == "10\n28\n244\n82\n9\n10\n10\n1 1\n10\n9\n10\n8 32\n");
}

// LRM 11.4.11: for a nonintegral result, arms that are logically equivalent give either one,
// and other arms give the Table 7-1 value of the result type, 0.0 for real. A constant ?: follows
// the same rule as the run-time one.
TEST_CASE("a constant ?: of real arms with an ambiguous condition follows LRM 11.4.11") {
    const std::string out = run_capture(R"(
        module t;
            localparam real A = 1'bx ? 3.0 : 3.0;
            localparam real B = 1'bx ? 3.0 : 4.0;
            localparam shortreal C = 1'bx ? shortreal'(2.5) : shortreal'(2.5);
            initial $display("%g %g %g", A, B, C);
        endmodule
    )");
    CHECK(out == "3 0 2.5\n");
}

TEST_CASE("%h / %o / %b / %x of a real round like %d, then format in that base") {
    // Table 21-1 gives %d/%h/%x/%o/%b a common integral operand, and LRM
    // 21.2.1.2 converts a real argument to it by the LRM 6.12.1 rule: round
    // half away from zero (NOT truncation -- 3.7 is 4, not 3). Only the base
    // differs, so all four print the same rounded value. Oracle-matched
    // against iverilog.
    const std::string out = run_capture(R"(
        module t;
            initial begin
                $display("%0d %0h %0o %0b", 3.7, 3.7, 3.7, 3.7);
                $display("%0d %0h", -3.7, -3.7);
                $display("%0d %0h %0x %0X %0H", 1e12, 1e12, 1e12, 1e12, 1e12);
            end
        endmodule
    )");
    // The rounded integer is a signed 64-bit value, so a negative prints as
    // its two's complement in the non-decimal bases, exactly as %d's operand
    // would. %x/%X are clotho's hex aliases for %h.
    CHECK(out == "4 4 4 100\n"
                 "-4 fffffffffffffffc\n"
                 "1000000000000 e8d4a51000 e8d4a51000 e8d4a51000 e8d4a51000\n");
}

TEST_CASE("real ++/-- steps by 1.0 in for loops") {
    // LRM 11.4.2: increment / decrement on a real adds / subtracts 1.0.
    const std::string out = run_capture(R"(
        module t;
            real r;
            initial begin
                for (r = 0.25; r < 3.0; r++)
                    $display("%g", r);
            end
        endmodule
    )");
    CHECK(out == "0.25\n1.25\n2.25\n");
}

// -- Rejections: illegal or unimplemented constructs fail loudly --

// A real `case` selector is supported: it matches by IEEE-754 equality
// (docs/LRM_NOTES.md, note 19), as the cases in case_test.cpp pin. What stays rejected is
// `casez` / `casex` over a real: 12.5.1's do-not-care positions are bit
// positions, and slang's binder refuses a non-integral selector for either
// keyword before clotho sees it. (iverilog 13 accepts it and treats it as a
// plain case; clotho follows slang's stricter reading, since a real has no bit
// to be a don't-care.)
TEST_CASE("casez / casex over a real is rejected") {
    expect_reject(R"(
        module m;
            real r;
            initial casez (r) 1.0: ; default: ; endcase
        endmodule
    )",
                  "invalid type 'real' for casez expression");
    expect_reject(R"(
        module m;
            real r;
            initial casex (r) 1.0: ; default: ; endcase
        endmodule
    )",
                  "invalid type 'real' for casex expression");
}

// Real (fractional) `#delay` (LRM 3.14 / 22.7): rounds to the module precision,
// then advances the wheel on the finer grid. Golden values cross-checked against
// iverilog 13 (1ns/1ps: constant and runtime real delays, a sub-precision delay
// that rounds to zero, and a half-ps that rounds away from zero).
TEST_CASE("real delays round to precision and advance time") {
    const std::string out = run_capture(R"(
        `timescale 1ns/1ps
        module m;
          real d;
          initial begin
            #1.5    $display("%0.4f", $realtime);
            #0.25   $display("%0.4f", $realtime);
            #1.005  $display("%0.4f", $realtime);
            #0.0004 $display("%0.4f", $realtime);
            d = 1.4995;
            #(d)    $display("%0.4f", $realtime);
          end
        endmodule
    )");
    CHECK(out == "1.5000\n1.7500\n2.7550\n2.7550\n4.2550\n");
}

// A real delay on a continuous assign (LRM 10.3.3) and an intra-assignment
// nonblocking delay (LRM 9.4.5) both round to precision and advance on the fine
// grid. Cross-checked against iverilog 13.
TEST_CASE("real delays on continuous and nonblocking assigns") {
    const std::string out = run_capture(R"(
        `timescale 1ns/1ps
        module m;
          logic [7:0] q; wire [7:0] w;
          assign #2.5 w = q;
          initial begin
            q = 8'hAA;
            q <= #1.5 8'h55;
            #1.0 $display("q=%h @%0.4f", q, $realtime);
            #1.0 $display("q=%h @%0.4f", q, $realtime);
            #5   $display("w=%h @%0.4f", w, $realtime);
          end
        endmodule
    )");
    CHECK(out == "q=aa @1.0000\nq=55 @2.0000\nw=55 @7.0000\n");
}

// Only the module carrying a real delay drops to its precision (1ps); an
// integer-only enclosing module keeps its coarse unit tick. Both times print
// exactly, confirming cross-timescale scaling onto the shared wheel.
TEST_CASE("real delay in a submodule, integer-only parent") {
    const std::string out = run_capture(R"(
        `timescale 1ns/1ps
        module sub;
          initial #1.5 $display("sub %0.4f", $realtime);
        endmodule
        module m;
          sub s();
          initial #3 $display("top %0.4f", $realtime);
        endmodule
    )");
    CHECK(out == "sub 1.5000\ntop 3.0000\n");
}

// A real delay (or %t time) whose tick count does not fit a 64-bit time cannot be
// represented, and the LRM does not say what it means. Clotho saturates it, so a
// huge delay never wraps into a small or negative one and fires early: a delay of
// 2**64 ns is 2**64 * 1000 ps, whose low 64 bits are 0, so it used to fire at
// once. Oracle: none; the expected output follows from that decision (no event
// fires before the finite ones at 15 and 35, and every unrepresentable time
// prints as the same saturated time of its own sign, a representable one does
// not; a negative time is negative, docs/LRM_NOTES.md note 40).
TEST_CASE("a real delay beyond 2**63 ticks saturates instead of wrapping into an early event") {
    const std::string out = run_capture(R"(
        `timescale 1ns/1ps
        module m;
          real big, neg, inf, zero, mid;
          string s1, s2, s3, s4;
          initial begin
            zero = 0.0;
            big  = 18446744073709551616.0;
            neg  = -18446744073709551616.0;
            inf  = 1.0 / zero;
            #5;
            fork
              begin #(big) $display("FAIL: delay 2**64 ns fired at %0t", $time); end
              begin #(neg) $display("FAIL: delay -2**64 ns fired at %0t", $time); end
              begin #(inf) $display("FAIL: delay +inf fired at %0t", $time); end
            join_none
            #10 $display("t=15");
            #20 $display("t=35");
            mid = 1.0e6;
            s1 = $sformatf("%0t", 1.0e30);
            s2 = $sformatf("%0t", big);
            s3 = $sformatf("%0t", neg);
            s4 = $sformatf("%0t", mid);
            $display("%0d %0d %0d", s1 == s2, s3 == $sformatf("-%s", s2), s4 == s1);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "t=15\nt=35\n1 1 0\n");
}

// A negative real delay rounds to the precision first, then reads as a 64-bit
// unsigned time like a negative integer delay (9.4.1), so -1.5 is 2**64 - 2 and
// never fires, while -0.4 rounds to 0 and fires at once. A NaN delay is 0
// (docs/LRM_NOTES.md note 56). Each holds for the delay control, the intra-
// assignment delay, the nonblocking intra-assignment delay and the continuous
// assignment delay. Oracle: iverilog 13 gives the same for every case here.
TEST_CASE("a negative or NaN real delay reads as an unsigned time after rounding") {
    const std::string out = run_capture(R"(
        `timescale 1ns/1ns
        module m;
          real n15, n04, nan, zero;
          logic a = 0, b = 0, c = 0, d = 0, e = 0, src = 0;
          integer t_n04 = -1, t_nan = -1, t_n15 = -1, t_a = -1, t_b = -1, t_c = -1;
          wire w1, w2, w3;
          assign #(n15) w1 = src;
          assign #(n04) w2 = src;
          assign #(nan) w3 = src;
          initial begin
            zero = 0.0; n15 = -1.5; n04 = -0.4; nan = zero / zero;
            #5;
            fork
              begin #(n15) t_n15 = $time; end
              begin #(n04) t_n04 = $time; end
              begin #(nan) t_nan = $time; end
              begin a = #(n04) 1; t_a = $time; end
              begin b = #(nan) 1; t_b = $time; end
              begin c = #(n15) 1; t_c = $time; end
            join_none
            d <= #(n15) 1;
            e <= #(nan) 1;
            src <= #(n04) 1;
            #10 $display("%0d %0d %0d %0d %0d %0d", t_n15, t_n04, t_nan, t_a, t_b, t_c);
            $display("%b%b%b %b%b%b %b%b%b", a, b, c, d, e, src, w1, w2, w3);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "-1 5 5 5 5 -1\n110 011 011\n");
}

// The same when the design tick is finer than the delaying module's precision:
// a delay of N ps is N * 1000 fs, and N = 18446744073709552 makes that
// 2**64 + 384, which wrapped to a delay of 384 fs. The count that saturates is the
// final one, not the real before the multiply.
TEST_CASE("a real delay saturates after the precision-to-tick multiply, not before it") {
    const std::string out = run_capture(R"(
        `timescale 1ns/1ps
        module sub;
          real r;
          initial begin
            r = 18446744073709.552;
            #(r) $display("FAIL: sub delay fired");
          end
        endmodule
        `timescale 1fs/1fs
        module m;
          sub s();
          initial begin
            #1000 $display("t=1000 fs");
            $finish;
          end
        endmodule
    )");
    CHECK(out == "t=1000 fs\n");
}

// A shortreal delay (and a shortreal %t operand) used to fail the LLVM verifier:
// the real-to-ticks path scaled and range-tested a float against double constants
// (`fmul float, double`, `fcmp oge float, double`). A shortreal widens exactly to
// real (LRM 6.12.2), so the amount is converted first and then follows the real
// path. 1ns/1ps takes the unit-over-precision multiply; 1ns/1ns does not.
// Cross-checked against iverilog 13.
TEST_CASE("a shortreal delay and %t operand widen to real before scaling to ticks") {
    const std::string out = run_capture(R"(
        `timescale 1ns/1ps
        module m;
          shortreal s;
          logic [7:0] q;
          initial begin
            s = 1.5;
            #(s) $display("%0.4f", $realtime);
            s = 0.25;
            #(s) $display("%0.4f", $realtime);
            s = 2.5;
            $display("%0t", s);
            q = 8'hAA;
            s = 0.5;
            q <= #(s) 8'h55;
            #0.25 $display("q=%h @%0.4f", q, $realtime);
            #0.5  $display("q=%h @%0.4f", q, $realtime);
          end
        endmodule
    )");
    CHECK(out == "1.5000\n1.7500\n2500\nq=aa @2.0000\nq=55 @2.5000\n");

    const std::string same_unit = run_capture(R"(
        `timescale 1ns/1ns
        module m;
          shortreal s;
          initial begin
            s = 3.0;
            #(s) $display("%0.4f", $realtime);
            $display("%0t", s);
          end
        endmodule
    )");
    CHECK(same_unit == "3.0000\n3\n");
}

// %c of a real prints the low 8 bits of its rounded integer (LRM 6.12.1 rounds half
// away from zero). Oracle: iverilog 13 ([B][\xBF][B]).
TEST_CASE("%c of a real is the rounded integer's character code") {
    CHECK(run_capture(R"(module m; initial $display("[%c][%c][%c]", 65.6, -65.4, 321.5); endmodule)") ==
          "[B][\xBF][B]\n");
}

// %u of a real transfers its IEEE 754 representation (LRM 21.2.1.1: the 2-value
// binary representation of the specified data), native endian, LSB word first:
// 64 bits for a real, 32 for a shortreal. Only a runtime format reaches it (slang
// rejects %u of a real in a literal one); iverilog 13 does not support it, so the
// bytes are the little-endian IEEE patterns the test builds with $bitstoreal.
TEST_CASE("%u of a real in a runtime format is its IEEE 754 bit pattern") {
    CHECK(run_capture(R"(
        module m;
            string f = "%u";
            string s;
            real r;
            shortreal sr;
            initial begin
                r = $bitstoreal(64'h0102030405060708);
                sr = $bitstoshortreal(32'h0a0b0c0d);
                s = $sformatf(f, r);
                $display("%0d %h", s.len(), {s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7]});
                s = $sformatf(f, sr);
                $display("%0d %h", s.len(), {s[0], s[1], s[2], s[3]});
            end
        endmodule
    )") == "8 0807060504030201\n4 0d0c0b0a\n");
}

// A runtime format with an operand wider than 64 bits under %f converts the whole
// value with one rounding (iverilog 13 agrees: 2**70; the third rounds the
// 53-bit boundary up where two roundings would not).
TEST_CASE("a wide operand under %f in a runtime format") {
    CHECK(run_capture(R"(
        module m;
            string f = "%f";
            logic [99:0] v = 100'd1 << 70;
            logic signed [99:0] n = -(100'sd1 << 70);
            logic [99:0] w = (100'd1 << 64) + (100'd1 << 11) + 1;
            initial begin
                $display("%s", $sformatf(f, v));
                $display("%s", $sformatf(f, n));
                $display("%s", $sformatf(f, w));
            end
        endmodule
    )") == "1180591620717411303424.000000\n-1180591620717411303424.000000\n18446744073709555712.000000\n");
}

TEST_CASE("real function arguments, returns, and recursion") {
    const std::string out = run_capture(R"(
        module t;
            real g;

            function real avg(input real a, input real b);
                return (a + b) / 2.0;
            endfunction

            function real fact(input real n);
                if (n <= 1.0) return 1.0;
                return n * fact(n - 1.0);
            endfunction

            function shortreal halve(input shortreal x);
                return x / 2.0;
            endfunction

            function int roundit(input real r);
                return r; // implicit real -> int rounds (LRM 6.12.1)
            endfunction

            initial begin
                $display("%g", avg(1.5, 2.5));
                $display("%g", fact(5.0));
                $display("%g", halve(7.0));
                $display("%0d", roundit(2.5));
                $display("%g", avg(3, 4)); // int actuals convert at the call
                g = avg(g, 8.0);           // module real through a function
                $display("%g", g);
            end
        endmodule
    )");
    CHECK(out == "2\n120\n3.5\n3\n3.5\n4\n");
}

TEST_CASE("real task formals: input, output, and inout copy in and out") {
    const std::string out = run_capture(R"(
        module t;
            real o, a;
            task automatic scale(input real in, output real out, inout real acc);
                out = in * 3.0;
                acc = acc + in;
            endtask
            initial begin
                a = 10.0;
                scale(1.25, o, a);
                $display("%g %g", o, a);
            end
        endmodule
    )");
    CHECK(out == "3.75 11.25\n");
}

TEST_CASE("a real task formal survives a timing suspend") {
    // The formal's frame slot (its 64-bit pattern) must live across the
    // coroutine suspend and resume.
    const std::string out = run_capture(R"(
        module t;
            task automatic later(input real v);
                #2 $display("%g", v * 2.0);
            endtask
            initial later(1.75);
        endmodule
    )");
    CHECK(out == "3.5\n");
}

// LRM 20.4.3: %t of a real rounds once, from its exact value.
TEST_CASE("%t of a real just below a tie rounds down") {
    CHECK(run_capture(R"(
        `timescale 1ns/1ns
        module t;
            initial begin
                $timeformat(-9, 0, " ns", 0);
                $display("%t|%t|%t|%t", 0.4999999, -0.4999999, 0.5, 1.5);
                $timeformat(-9, 3, " ns", 0);
                $display("%t|%t|%t", 1.2504999, 1.2506, -1.2505001);
                $timeformat(-15, 0, " fs", 0);
                $display("%t", 0.0000016);
            end
        endmodule
    )") == "0 ns|0 ns|1 ns|2 ns\n1.250 ns|1.251 ns|-1.251 ns\n2 fs\n");
}

// LRM 20.4.3: a call with a bad argument changes nothing, but its arguments are evaluated.
TEST_CASE("$timeformat with a bad precision still evaluates its other arguments") {
    CHECK(run_capture(R"(
        module t;
            int n = 0;
            function int bump(); n++; return 0; endfunction
            initial begin $timeformat(-9, -1, " bad", bump()); $display("%0d", n); end
        endmodule
    )") == "1\n");
}

// LRM 11.4.4, 11.4.5 (inferred ruling, note 98): comparing a real with a
// 4-state integer that contains x or z yields 1'bx for <, <=, >, >=, and
// yields 1'bx for == and != only when some value of the unknown bits equals
// the real. Covers both operand orders, signed/unsigned, >64 bits, shortreal,
// explicit casts, inside, and elaboration-time constants.
TEST_CASE("comparing a real with unknown bits") {
    const std::string out = run_capture(R"(
        module t;
            real r15 = 1.5, r1 = 1.0, rm1 = -1.0, rneg0 = -0.0;
            real rnan = 0.0 / 0.0, rinf = 1.0 / 0.0;
            real r2_64 = 18446744073709551616.0;
            real r2_127 = 170141183460469231731687303715884105728.0;
            shortreal sr15 = 1.5, sr1 = 1.0;
            logic [3:0] u_all = 4'bxxxx, u_lo = 4'b000x, u_z = 4'b000z, u_ok = 4'b0001;
            logic signed [3:0] s_all = 4'sbxxxx, s_m1 = 4'sb111x, s_lo = 4'sb000x;
            logic [79:0] w_u = {16'd0, 64'd0};
            logic signed [127:0] w_s = 128'sbx;
            logic [3:0] arr[2];

            localparam logic C_LT = (1.5 < 4'bxxxx), C_LE = (1.5 <= 4'b000x);
            localparam logic C_GT = (1.5 > 4'bxxxx), C_GE = (1.5 >= 4'b000x);
            localparam logic C_EQ_1 = (1.0 == 4'b000x), C_NE_1 = (1.0 != 4'b000x);
            localparam logic C_EQ_15 = (1.5 == 4'b000x), C_NE_15 = (1.5 != 4'b000x);
            localparam logic C_REV_LT = (4'b000x < 1.5), C_REV_EQ = (4'b000x == 1.0);
            localparam logic C_REV_NE = (4'b000x != 1.5);
            localparam logic C_S_M1 = (-1.0 == 4'sb111x), C_U_M1 = (-1.0 == 4'bxxxx);
            localparam logic C_W_EQ = (18446744073709551616.0 == 80'h0001_0000_0000_0000_000x);
            localparam logic C_W_NO = (18446744073709551616.0 == 80'h0002_0000_0000_0000_000x);
            localparam logic C_INS_NO = 1.5 inside {4'b000x};
            localparam logic C_INS_X = 1.0 inside {4'b000x};
            localparam logic C_INS_REV_NO = 4'b000x inside {1.5};
            localparam logic C_INS_REV_X = 4'b000x inside {1.0};
            localparam logic C_INS_RNG = 1.5 inside {[4'b000x : 4'd5]};
            localparam logic C_INS_RNG_F = 6.0 inside {[4'b000x : 4'd5]};
            localparam logic C_INS_EMP = 4'b00x1 inside {[9.0 : 1.0]};
            localparam logic C_INS_SR_NO = (shortreal'(1.5) == 4'b000x);
            localparam logic C_INS_SR_X = (shortreal'(1.0) == 4'b000x);

            initial begin
                w_u[64] = 1'b1; w_u[0] = 1'bx;
                arr[0] = 4'd2; arr[1] = 4'b000x;
                $display("rel %b%b%b%b %b%b%b%b",
                    r15 < u_all, r15 <= u_lo, r15 > u_all, r15 >= u_z,
                    C_LT, C_LE, C_GT, C_GE);
                $display("eq %b%b%b%b %b%b%b%b",
                    r1 == u_lo, r1 != u_lo, r15 == u_lo, r15 != u_lo,
                    C_EQ_1, C_NE_1, C_EQ_15, C_NE_15);
                $display("rev %b%b%b%b%b%b %b%b%b",
                    u_lo < r15, u_lo <= r15, u_lo > r15, u_lo >= r15,
                    u_lo == r1, u_lo != r15,
                    C_REV_LT, C_REV_EQ, C_REV_NE);
                $display("sgn %b%b%b%b %b%b",
                    rm1 == s_m1, rm1 == s_lo, rm1 == s_all, rm1 == u_all,
                    C_S_M1, C_U_M1);
                $display("sp %b%b%b%b%b%b",
                    rneg0 == u_lo, rnan == u_lo, rnan != u_lo,
                    rinf == u_lo, rnan < u_lo, r15 == real'(u_lo));
                $display("wide %b%b%b%b %b%b",
                    r2_64 == w_u, (r2_64 * 2.0) == w_u,
                    r2_127 == w_s, (-r2_127) == w_s,
                    C_W_EQ, C_W_NO);
                $display("sr %b%b%b%b %b%b",
                    sr15 == u_lo, sr1 == u_lo, sr15 < u_lo, sr1 == u_ok,
                    C_INS_SR_NO, C_INS_SR_X);
                $display("ins %b%b%b%b%b%b%b%b%b",
                    r15 inside {u_lo}, r1 inside {u_lo},
                    u_lo inside {r15}, u_lo inside {r1},
                    r15 inside {[u_lo : 4'd5]}, 6.0 inside {[u_lo : 4'd5]},
                    u_lo inside {[9.0 : 1.0]}, r15 inside {arr}, r1 inside {arr});
                $display("cins %b%b%b%b%b%b%b",
                    C_INS_NO, C_INS_X, C_INS_REV_NO, C_INS_REV_X,
                    C_INS_RNG, C_INS_RNG_F, C_INS_EMP);
            end
        endmodule
    )");
    CHECK(out ==
          "rel xxxx xxxx\n"
          "eq xx01 xx01\n"
          "rev xxxxx1 xx1\n"
          "sgn x0x0 x0\n"
          "sp x010x0\n"
          "wide x00x x0\n"
          "sr 0xx1 0x\n"
          "ins 0x0xx000x\n"
          "cins 0x0xx00\n");
}
