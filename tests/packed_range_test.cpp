// Packed ranges other than [N-1:0]: reversed ([0:7]), non-zero aligned
// ([15:8]), and negative ([-1:-8]) declared ranges, across constant and
// runtime bit selects, part selects, indexed part selects, and their lvalue
// forms. Every expected string was cross-checked against Icarus Verilog
// (iverilog v13) as the oracle.

#include <doctest/doctest.h>

#include <format>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"
#include "ir/Codegen.h"
#include "ir/Jit.h"

#include <llvm/Support/raw_ostream.h>

using namespace clotho;
using test::reject;
using test::run_capture;

// Narrow indices exercise the offset widening: an unsigned index must
// zero-extend (7 stays 7) and a signed index must sign-extend (-3 stays -3)
// before the range-normalization subtraction.
TEST_CASE("narrow unsigned and signed runtime indices agree with iverilog") {
    constexpr std::string_view src = R"(
        module t;
            logic [0:7]        big;
            logic [-1:-8]      neg;
            logic [2:0]        j;
            logic signed [3:0] sj;
            initial begin
                big = 8'hA5; neg = 8'h5A;
                j = 3'd6;   $display("nu %b", big[j]);
                j = 3'd7;   $display("nu2 %b", big[j]);
                sj = -4'sd3; $display("ns %b", neg[sj]);
                sj = -4'sd8; $display("ns2 %b", neg[sj]);
                sj = -4'sd6; $display("nips %h", neg[sj +: 3]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "nu 0\nnu2 1\nns 0\nns2 0\nnips 6\n");
}

// LRM 11.5.1: a dynamic bit/part select out of the vector bounds reads x and
// writes nothing; a partially out-of-range select applies the rule bit-by-bit;
// an x/z index is wholly out of range. All lines cross-checked against iverilog.
TEST_CASE("out-of-bounds dynamic selects read x and write nothing (LRM 11.5.1)") {
    constexpr std::string_view src = R"(
        module t;
            logic [7:0] v;
            logic [3:0] p;
            logic       b;
            logic [3:0] xi;
            integer     i;
            initial begin
                // Reads: fully / partially out of range yield x.
                v = 8'hA5;
                i = 9;  b = v[i];      $display("%b", b);        // x
                i = -1; b = v[i];      $display("%b", b);        // x
                i = 6;  p = v[i +: 4]; $display("%b", p);        // xx10 (v[7:6]=10)
                i = 20; p = v[i +: 4]; $display("%b", p);        // xxxx
                i = -2; p = v[i +: 4]; $display("%b", p);        // 01xx (v[1:0]=01)
                // Writes: out-of-range bits are not modified.
                v = 8'hFF; i = 9;  v[i]      = 1'b0; $display("%h", v);  // ff
                v = 8'h00; i = 6;  v[i +: 4] = 4'hF; $display("%h", v);  // c0
                v = 8'h33; i = 20; v[i +: 4] = 4'hF; $display("%h", v);  // 33
                // An x/z index is wholly out of range: read x, write no-op.
                xi = 4'bxx01;
                v = 8'hA5; p = v[xi +: 4];         $display("%b", p);    // xxxx
                v = 8'h5A; v[xi +: 4] = 4'hF;      $display("%h", v);    // 5a
            end
        endmodule
    )";
    CHECK(run_capture(src) == "x\nx\nxx10\nxxxx\n01xx\nff\nc0\n33\nxxxx\n5a\n");
}

// The out-of-bounds rule also applies to nonblocking writes: the deferred merge
// must mask off the out-of-range bits. Cross-checked against iverilog.
TEST_CASE("out-of-bounds nonblocking writes affect only in-range bits") {
    constexpr std::string_view src = R"(
        module t;
            logic [7:0] v;
            integer     i;
            initial begin
                v = 8'hFF; i = 9;  v[i]      <= 1'b0;  #1 $display("%h", v);  // ff
                v = 8'h00; i = 6;  v[i +: 4] <= 4'hF;  #1 $display("%h", v);  // c0
                v = 8'h33; i = 20; v[i +: 4] <= 4'hF;  #1 $display("%h", v);  // 33
            end
        endmodule
    )";
    CHECK(run_capture(src) == "ff\nc0\n33\n");
}

// Wide (>64-bit) constants built during lowering (repeat counters, ++ step,
// unary-minus zero) used to read out of bounds in InternPool::put_int and
// produce garbage planes. Cross-checked against iverilog.
TEST_CASE("wide-typed lowering constants: repeat, ++, unary minus") {
    constexpr std::string_view src = R"(
        module t;
            logic [95:0]  w;
            logic [127:0] v;
            integer n;
            initial begin
                w = 96'h3;
                n = 0;
                repeat (w) n = n + 1;
                $display("rep %0d", n);
                for (v = 128'hFFFF_FFFF_FFFF_FFFF_FFFF; v < 128'hFFFF_FFFF_FFFF_FFFF_FFFF + 3; v++)
                    $display("v %h %h", v[127:64], v[63:0]);
                v = 128'h1;
                v = -v;
                $display("neg %h %h", v[127:64], v[63:0]);
                w = -96'h5;
                $display("neg2 %h %h", w[95:64], w[63:0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "rep 3\n"
          "v 000000000000ffff ffffffffffffffff\n"
          "v 0000000000010000 0000000000000000\n"
          "v 0000000000010000 0000000000000001\n"
          "neg ffffffffffffffff ffffffffffffffff\n"
          "neg2 ffffffff fffffffffffffffb\n");
}

// LRM 11.5.1: a write through a select "shall only affect the bits that are in
// range", so a constant part-select or packed-struct member stacked on a
// dynamic element select writes its own bits and leaves the rest of the element
// alone, blocking, nonblocking and in a function local alike. Oracle: the flat
// bit layout (element k of width W occupies bits [k*W+W-1:k*W]); iverilog
// rejects the nested spelling, and its flattened equivalent (`a[i*8 +: 4] = 0`)
// agrees on every line.
TEST_CASE("a constant part-select under a dynamic select writes only its bits (LRM 11.5.1)") {
    constexpr std::string_view src = R"(
        module t;
            typedef struct packed { logic [3:0] hi; logic [3:0] lo; } s_t;
            typedef struct packed { bit [3:0] hi; bit [3:0] lo; } bs_t;
            logic [3:0][7:0] a;
            bit   [3:0][7:0] b;
            logic [1:0][7:0] m [2];
            s_t   [3:0]      sa;
            bs_t  [3:0]      bsa;
            int i, k;
            function automatic logic [31:0] f(int k);
                logic [3:0][7:0] loc;
                loc = '1;
                loc[k][3:0] = 4'h0;
                return loc;
            endfunction
            function automatic bit [31:0] g(int k);
                bit [3:0][7:0] loc;
                loc = '1;
                loc[k][7:4] = 4'h0;
                return loc;
            endfunction
            initial begin
                a = '1;   i = 1; a[i][3:0] = 4'h0;   $display("%h %h", a, a[i][3:0]);
                a = '1;   i = 2; a[i][6:5] = 2'b00;  $display("%h", a);
                b = '1;   i = 3; b[i][7:4] = 4'h5;   $display("%h", b);
                sa = '1;  i = 2; sa[i].lo = 4'h0;    $display("%h", sa);
                bsa = '1; i = 0; bsa[i].hi = 4'h0;   $display("%h", bsa);
                $display("%h %h", f(2), g(1));
                a = '1; b = '1; i = 1;
                a[i][3:0] <= 4'h0;
                b[i][7:4] <= 4'h0;
                #1 $display("%h %h", a, b);
                // An element of a memory, and a delayed nonblocking write.
                m[0] = '1; m[1] = '1; k = 1; i = 0;
                m[k][i][3:0] = 4'h0;
                $display("%h %h", m[0], m[1]);
                m[0] = '1; m[1] = '1;
                m[k][i][7:4] <= 4'h0;
                #1 $display("%h %h", m[0], m[1]);
                a = '1; i = 1;
                a[i][3:0] <= #1 4'h0;
                #2 $display("%h", a);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "fffff0ff 0\n"
          "ff9fffff\n"
          "5fffffff\n"
          "fff0ffff\n"
          "ffffff0f\n"
          "fff0ffff ffff0fff\n"
          "fffff0ff ffff0fff\n"
          "ffff fff0\n"
          "ffff ff0f\n"
          "fffff0ff\n");
}

// LRM 11.5.1: a select is invalid when its address is out of bounds or has an x
// or z bit, and then reads x (0 for 2-state) and writes nothing. In a nested
// select `a[i][j]` every level is such an address, so an invalid OUTER index
// invalidates the whole access, whatever the inner index is. Oracle: the
// flattened spelling `a[i*8 + j]`, which iverilog accepts: for an x, a high or a
// negative `i` it reads x / xx and writes nothing, and for a valid one it sets
// bit 19 (00080000).
TEST_CASE("a nested select with an invalid outer index reads x and writes nothing (LRM 11.5.1)") {
    constexpr std::string_view src = R"(
        module t;
            logic [3:0][7:0]      a;
            bit   [3:0][7:0]      b;
            logic [1:0][3:0][1:0] c;
            logic [1:0] ix;
            int i, j, ii, jj, kk;
            initial begin
                // An x outer index.
                a = 32'h5A5A5A5A; b = 32'h5A5A5A5A; ix = 2'bx; j = 3;
                $display("%b %b %b %b", a[ix][j], a[ix][j +: 2], b[ix][j], b[ix][j +: 2]);
                a[ix][j] = 1'b0;  a[ix][j +: 2] = 2'b00;
                b[ix][j] = 1'b1;  b[ix][j +: 2] = 2'b11;
                $display("%h %h", a, b);
                a[ix][j] <= 1'b0;  a[ix][j +: 2] <= 2'b00;
                b[ix][j] <= 1'b1;  b[ix][j +: 2] <= 2'b11;
                #1 $display("%h %h", a, b);
                // An outer index past either end.
                a = 32'hFFFFFFFF; b = 32'h0;
                i = 4;  $display("%b %b %b", a[i][j], a[i][j +: 2], b[i][j]);
                i = -1; $display("%b %b %b", a[i][j], a[i][j +: 2], b[i][j]);
                i = 4;  a[i][j] = 1'b0; b[i][j] = 1'b1;
                i = -1; a[i][j] = 1'b0; b[i][j] = 1'b1;
                $display("%h %h", a, b);
                // A valid outer index is unaffected.
                a = 0; i = 2; a[i][j] = 1'b1;
                $display("%h %b %b", a, a[i][j], a[i][j +: 2]);
                // Three levels: the outermost one is the invalid one.
                c = '1; ii = 2; jj = 1; kk = 0;
                $display("%b", c[ii][jj][kk]);
                c[ii][jj][kk] = 1'b0;
                $display("%h", c);
                ii = 1; c[ii][jj][kk] = 1'b0;
                $display("%h", c);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "x xx 0 00\n"
          "5a5a5a5a 5a5a5a5a\n"
          "5a5a5a5a 5a5a5a5a\n"
          "x xx 0\n"
          "x xx 0\n"
          "ffffffff 00000000\n"
          "00080000 1 01\n"
          "x\n"
          "ffff\n"
          "fbff\n");
}

// LRM 11.5.1: an out-of-bounds index reads x (0 for 2-state) and writes nothing,
// so what is compared is the index VALUE, at its own width and signedness: a
// 64-bit index of 2**32 + 1 is not bit 1, and neither is one whose offset
// arithmetic (`i * 8`, `u - right`) lands in range only by wrapping 32 bits. A
// window that straddles the container keeps the bits that are in range. Oracle:
// the LRM text (iverilog truncates the index to 32 bits and wraps the stride, as
// Clotho did).
TEST_CASE("a packed select index is compared at its own width, not truncated or wrapped (LRM 11.5.1)") {
    constexpr std::string_view src = R"(
        module t;
            logic [7:0]      v;
            bit   [7:0]      bv;
            logic [15:8]     mid;
            logic [3:0][7:0] a;
            logic [-1:-8]    neg;
            longint unsigned lu;
            longint          ls;
            int              i;
            int unsigned     u;
            initial begin
                // A 64-bit index: 2**32 + 1 and -(2**32 - 1) are both 1 modulo 2**32.
                v = 8'hFF; bv = 8'hFF; lu = 64'h1_0000_0001; ls = -64'sd4294967295;
                $display("%b %b %b %b", v[lu], bv[lu], v[ls], bv[ls]);
                v[lu] = 1'b0; bv[ls] = 1'b0; v[ls +: 4] = 4'h0; bv[lu +: 4] = 4'h0;
                $display("%h %h", v, bv);
                $display("%b %b", v[lu +: 4], bv[ls +: 4]);
                v[lu] <= 1'b0; bv[ls +: 2] <= 2'b00;
                #1 $display("%h %h", v, bv);
                // In range through a 64-bit index, and windows that straddle or miss [15:8].
                lu = 4; ls = 14; mid = 8'hA5;
                $display("%b %b", v[lu], mid[ls]);
                ls = 6;  $display("%b", mid[ls +: 4]);
                ls = 8;  $display("%b", mid[ls +: 4]);
                ls = -1; $display("%b %b", mid[ls], mid[ls +: 4]);
                // 2**29 + 1 elements of 8 bits is 2**32 + 8 bits: not element 1.
                a = 32'hDDCCBBAA; i = 536870913;
                $display("%h", a[i]);
                a[i] = 8'h00; a[i] <= 8'h00;
                #1 $display("%h", a);
                // 4294967289 is not in [-1:-8], though 4294967289 + 8 wraps to 1.
                neg = 8'h5A; u = 32'hFFFF_FFF9;
                $display("%b", neg[u]);
                neg[u] = 1'b0;
                $display("%h", neg);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "x 0 x 0\n"
          "ff ff\n"
          "xxxx 0000\n"
          "ff ff\n"
          "1 0\n"
          "01xx\n"
          "0101\n"
          "x xxxx\n"
          "xx\n"
          "ddccbbaa\n"
          "x\n"
          "5a\n");
}

// LRM 11.5.1: a part-select that is partially out of range "shall, when read,
// return x for the bits that are out of range and shall, when written, only
// affect the bits that are in range"; a wholly out-of-range one reads x and
// changes nothing. 2-state reads give 0 for the missing bits. A constant window
// is checked against the vector it selects from, the element for `a[i][11:8]`.
// Oracle: the LRM text and the flat bit layout; iverilog accepts the vector
// forms and agrees on the reads (xxxx xx11 11xx) and on the writes (ff, bf, fd).
TEST_CASE("a constant part-select outside its vector reads x and writes only the bits inside (LRM 11.5.1)") {
    constexpr std::string_view src = R"(
        module t;
            logic [7:0]      v;
            bit   [7:0]      bv;
            logic [3:0][7:0] a;
            int              i;
            function automatic logic [7:0] f();
                logic [7:0] loc;
                loc = 8'hFF; loc[9:6] = 4'b1010;
                return loc;
            endfunction
            initial begin
                v = 8'hFF; bv = 8'hFF;
                $display("%b %b %b", v[11:8], v[9:6], v[1:-2]);
                $display("%b %b %b", bv[11:8], bv[9:6], bv[1:-2]);
                v[11:8] = 4'h0;
                $display("%h", v);
                v[9:6] = 4'b1010;
                $display("%h", v);
                v = 8'hFF; v[1:-2] = 4'b0110;
                $display("%h", v);
                bv[11:8] = 4'h0; bv[9:6] = 4'b1010;
                $display("%h", bv);
                v = 8'hFF; v[9:6] <= 4'b1010; v[11:8] <= 4'h0;
                #1 $display("%h", v);
                $display("%h", f());
                // An element index past the end, and a window past the end of its element.
                a = '1; i = 1;
                $display("%b %b", a[5], a[i][11:8]);
                a[5] = 8'h00; a[i][11:8] = 4'h0;
                $display("%h", a);
                a[i][9:6] = 4'b1010;
                $display("%h", a);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "xxxx xx11 11xx\n"
          "0000 0011 1100\n"
          "ff\n"
          "bf\n"
          "fd\n"
          "bf\n"
          "bf\n"
          "bf\n"
          "xxxxxxxx xxxx\n"
          "ffffffff\n"
          "ffffbfff\n");
}

// LRM 11.5.1: a bit-select whose address has an x or z bit is invalid: it reads
// x (0 for 2-state) and writes nothing, also on a vector one bit wide, where the
// select covers the whole storage. Oracle: iverilog (x, no-op).
TEST_CASE("a constant x index into a one-bit vector reads x and writes nothing (LRM 11.5.1)") {
    constexpr std::string_view src = R"(
        module t;
            localparam PX = 1'bx;
            localparam PZ = 1'bz;
            logic [0:0] v1;
            bit   [0:0] b1;
            logic [7:0] v8;
            initial begin
                v1 = 1'b1; b1 = 1'b1; v8 = 8'hFF;
                $display("%b %b %b %b", v1[PX], v1[PZ], b1[PX], v8[PX]);
                v1[PX] = 1'b0; b1[PZ] = 1'b0; v8[PX] = 1'b0;
                $display("%b %b %h", v1, b1, v8);
                v1[PX] <= 1'b0; b1[PX] <= 1'b0;
                #1 $display("%b %b", v1, b1);
                $display("%b %b", v1[0], b1[0]);
                v1[0] = 1'b0; $display("%b", v1);
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "x x 0 x\n"
          "1 1 ff\n"
          "1 1\n"
          "1 1\n"
          "0\n");
}

// LRM 20.7: a dimension number that is only known at run time. It counts as the number it
// is, whatever its width and sign; a dimension the operand does not have, a variable-sized
// one past the first (20.7.1) and an associative one without an integral index give x.
TEST_CASE("array query functions (LRM 20.7): a run-time dimension number") {
    constexpr std::string_view src = R"(
        module sub;
            int f [3][4];
        endmodule
        module t;
            sub u();
            string s = "abc";
            bit dd [][3];
            int as [string][3];
            int aw [*];
            int ia [3][string];
            integer n;
            bit b;
            real r;
            int i = 1;
            bit signed [1:0] neg;
            logic [69:0] big;
            `define SHOW(x, n) $display("%0d %0d %0d %0d %0d %0d", $left(x, n), \
                $right(x, n), $low(x, n), $high(x, n), $increment(x, n), $size(x, n))
            initial begin
                dd = new [5];
                for (n = 1; n <= 2; n++) begin
                    `SHOW(s, n);
                    `SHOW(dd, n);
                    `SHOW(as, n);
                    `SHOW(aw, n);
                    `SHOW(ia, n);
                end
                b = 0; $display("%0d", $size(dd, b));
                neg = -2; $display("%0d", $size(dd, neg));
                big = {1'b1, 69'd1}; $display("%0d", $size(dd, big));
                $display("%0d %0d %0d", $size(aw, 2), $dimensions(u.f), $unpacked_dimensions(u.f));
                // The number is evaluated even where no dimension can answer.
                $display("%0d %0d", $size(r, i++), i);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 2 0 2 -1 3\n"
                              "0 4 0 4 -1 5\n"
                              "x x x x x x\n"
                              "x x x x x x\n"
                              "0 2 0 2 -1 3\n"
                              "x x x x x x\n"
                              "0 2 0 2 -1 3\n"
                              "0 2 0 2 -1 3\n"
                              "31 0 0 31 1 32\n"
                              "x x x x x x\n"
                              "x\nx\nx\n"
                              "32 3 2\n"
                              "x 2\n");
}

// docs/LRM_NOTES.md note 252: a query on an associative dimension returns integer, but a
// 4-state value of the index type where that is wider than 32 bits.
TEST_CASE("array query functions (LRM 20.7): the result type of an associative dimension") {
    constexpr std::string_view src = R"(
        module t;
            int w [longint];
            int m [byte];
            integer n = 1;
            initial begin
                $display("%0d %0d %0d %0d", $low(w), $high(w, n), $low(m), $bits($high(w)));
                w[-5] = 1;
                w[64'sd1099511627776] = 1;
                $display("%0d %0d %0d %0d", $low(w), $high(w, n), $right(w), $size(w));
                $display("%0d %0d %0d", $typename($low(m)) == "integer", $increment(m), $bits($low(m, n)));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "x x x 64\n"
                              "-5 1099511627776 9223372036854775807 2\n"
                              "1 -1 32\n");
}

// docs/LRM_NOTES.md note 252: with a number only known at run time, the type over an
// unsigned index wider than 32 bits still holds the bounds of the other dimensions.
TEST_CASE("array query functions (LRM 20.7): a run-time number on a fixed dimension under a wide index") {
    constexpr std::string_view src = R"(
        module t;
            int a [longint unsigned][-3:3];
            int n = 2;
            initial $display("%0d %0d %0d", $left(a, n), $increment(a, n), $left(a, n) < 0);
        endmodule
    )";
    CHECK(run_capture(src) == "-3 -1 1\n");
}

// A constant function and the running design give one value of one width.
TEST_CASE("array query functions (LRM 20.7): a constant function answers as at run time") {
    constexpr std::string_view src = R"(
        module t;
            function automatic logic [79:0] f(int n);
                int a [longint][3];
                return {8'hAA, $size(a, n)};
            endfunction
            localparam logic [79:0] C2 = f(2), C9 = f(9);
            int two = 2, nine = 9;
            initial begin
                $display("%h %h", C2, C9);
                $display("%h %h", f(two), f(nine));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "00aa0000000000000003 00aaxxxxxxxxxxxxxxxx\n"
                              "00aa0000000000000003 00aaxxxxxxxxxxxxxxxx\n");
}

// LRM 20.7 (docs/LRM_NOTES.md, note 981): a query on a variable is a constant only if the
// outermost dimension of its first argument is fixed, whatever the number and function.
TEST_CASE("array query functions (LRM 20.7): a constant query of a variable-sized operand is an error") {
    for (const std::string_view call : { "$size(aw, 2)",
                                         "$size(q, 5)",
                                         "$size(q, 2)",
                                         "$size(dd, 2)",
                                         "$size(ai, 2)",
                                         "$dimensions(dd)",
                                         "$size(s)" }) {
        CAPTURE(call);
        const LowerResult r = lower_text(std::format(
          "module t; int aw[*]; int q[$]; int dd[][3]; int ai[int][3]; string s; localparam X = {}; endmodule",
          call));
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("not allowed in a constant expression") != std::string::npos);
    }
}

// The elements and inner dimensions of an operand with a fixed outermost dimension do not
// matter, and a query on a constant is a constant.
TEST_CASE("array query functions (LRM 20.7): which queries are constants") {
    constexpr std::string_view src = R"(
        interface bus_if; endinterface
        module t;
            class C; endclass
            string names [3];
            C cs [4];
            string s2 [2][5];
            event e [3];
            chandle h [4];
            virtual bus_if v [5];
            int f2 [3][];
            int dd [][3];
            int ai [int][3];
            localparam int P [] = '{1, 2};
            typedef int T [3][];
            localparam int N1 = $size(names), N2 = $size(cs), N3 = $size(s2, 2);
            localparam int N4 = $size(e), NH = $size(h), NV = $size(v);
            localparam int N7 = $size(f2), NP = $size(P), NT = $size(T);
            localparam integer NX = $size(f2, 5);
            // How many dimensions a string element adds is #816.
            localparam integer NA = $dimensions(names);
            initial begin
                dd = new [3];
                $display("%0d %0d %0d %0d %0d %0d", N1, N2, N3, N4, NH, NV);
                $display("%0d %0d %0d %0d", N7, NP, NT, NX);
                $display("%0d %0d %0d %0d", $size(dd, 2), $size(ai, 2), $dimensions(dd), $unpacked_dimensions(dd));
            end
        endmodule
    )";
    CHECK(run_capture(src) == "3 4 5 3 4 5\n3 2 3 x\n3 3 3 2\n");
}

// In a constant function an answer the type gives evaluates no operand, as at run time.
TEST_CASE("array query functions (LRM 20.7): a constant function evaluates the operand as run time does") {
    constexpr std::string_view src = R"(
        module t;
            function automatic int f();
                int q[$][$];
                int i = 0;
                int s = $left(q[i++]);
                return i;
            endfunction
            localparam int C = f();
            initial $display("%0d %0d", C, f());
        endmodule
    )";
    CHECK(run_capture(src) == "0 0\n");
}

// LRM 20.7: the return type is integer. A constant number types the call the same way in
// a branch that a constant rules out as in any other.
TEST_CASE("array query functions (LRM 20.7): the type does not depend on whether the branch is taken") {
    constexpr std::string_view src = R"(
        module t;
            int w [longint unsigned][-3:3];
            localparam Z = 0;
            int z = 0;
            initial $display("%0d %0d", $bits(Z ? $left(w, 2) : 5), $bits(z ? $left(w, 2) : 5));
        endmodule
    )";
    CHECK(run_capture(src) == "32 32\n");
}

// The `iff` guard (LRM 9.4.2.3) must be honored, not dropped: a posedge with the
// guard false does not run the body, one with it true does. (This construct was
// formerly rejected; it is now lowered as `always @(ev) if (cond) body`.)
TEST_CASE("iff qualifier on an event control gates the body, not dropped") {
    constexpr std::string_view src = R"(
        module t;
            logic clk = 0, en = 0;
            always @(posedge clk iff en) $display("tick");
            initial begin
                en = 0; clk = 1; #1 clk = 0; #1;   // guard false: no tick
                en = 1; clk = 1; #1 clk = 0; #1;   // guard true: tick
            end
        endmodule
    )";
    CHECK(run_capture(src) == "tick\n");
}

TEST_CASE("behavior-bearing members are rejected, not dropped") {
    constexpr std::string_view specify = R"(
        module m(input a, output b);
            assign b = a;
            specify (a => b) = 5; endspecify
        endmodule
        module t;
            reg a; wire b;
            m u(a, b);
        endmodule
    )";
    CHECK(reject(specify).find("SpecifyBlock") != std::string::npos);
}

// A bit/part/indexed select of a parameter has no signal storage: a constant
// select folds (LRM 11.2.1), and a runtime index into a packed parameter spills
// the constant into a temp and selects at run time (hazard3_pmp.v PMP_HARDWIRED[i]
// with a procedural loop variable). Regression for "reference to unknown signal".
// Every line cross-checked against iverilog v13.
TEST_CASE("parameter bit/part/indexed selects agree with iverilog") {
    constexpr std::string_view src = R"(
        module t;
            parameter [15:0] P = 16'hBEEF;
            parameter        Q = 6;
            parameter [7:0]  R = 8'hB5;
            parameter [31:0] W = 32'hDEADBEEF;
            reg [3:0] ctr;
            integer i;
            initial begin
                $display("cbit %b %b", P[0], P[15]);
                $display("rng %h %h", P[7:0], P[11:4]);
                $display("ips %h", P[4 +: 8]);
                $display("qsel %b %h", Q[0], Q[2:0]);
                ctr = 4'd10; ctr = ctr - Q[2:0];   // the hazard3 muldiv shape
                $display("ctr %0d", ctr);
                for (i = 0; i < 8; i = i + 1) $write("%b", R[i]);       // runtime bit-select
                $write("\n");
                for (i = 0; i < 4; i = i + 1) $display("nib %h", W[8*i +: 8]); // runtime part-select
            end
        endmodule
    )";
    CHECK(run_capture(src) ==
          "cbit 1 1\n"
          "rng ef ee\n"
          "ips ee\n"
          "qsel 0 6\n"
          "ctr 4\n"
          "10101101\n"
          "nib ef\nnib be\nnib ad\nnib de\n");
}

namespace {

// The backend's raw IR (no optimizer) of the design as written, and the body of
// the first process in it.
std::string process_body(std::string_view source) {
    const LowerResult r = lower_text(source, nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    std::string              ir;
    llvm::raw_string_ostream os(ir);
    REQUIRE(ir::emit_llvm(*r.module, os, { .lower_coro = false }));
    const size_t at = ir.find("define ptr @m.p");
    REQUIRE(at != std::string::npos);
    return ir.substr(at, ir.find("\n}\n", at) - at);
}

size_t count_of(const std::string& hay, std::string_view needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + 1)) {
        ++n;
    }
    return n;
}

} // namespace

// constant indices are specialized in the backend. An in-range constant
// select is the plain form -- no bounds sequence, no `select i1 <constant>`, no
// branch on a constant verdict -- and an out-of-range one emits no access at all.
TEST_CASE("a constant select is settled at compile time, not by a bounds sequence") {
    const auto design = [](std::string_view extra) {
        return "module m;\n logic [31:0] a; bit [31:0] b; logic [255:0] w; logic [7:0] mem [0:3];\n"
               " logic r1, r2; logic [3:0] r4;\n initial begin\n a = 0; b = 0; w = 0; mem[1] = 0;\n"
               " a[5] = 1'b1; b[5] = 1'b1; w[200] = 1'b1; a[11:8] = 4'hf; w[130:70] = '1; mem[1][2] = 1'b1;\n"
               " r1 = a[7]; r2 = b[7]; r4 = a[19:16]; r4 = w[130:127]; mem[2] = mem[1];\n" +
               std::string(extra) + " end\nendmodule\n";
    };
    const std::string in_range = process_body(design(""));
    CHECK(in_range.find("select i1") == std::string::npos);
    CHECK(in_range.find("br i1 true") == std::string::npos);
    CHECK(in_range.find("valid.") == std::string::npos);
}

TEST_CASE("constant selects outside a vector or its element: reads give the default, writes do nothing") {
    CHECK(run_capture(R"(
        module t;
            localparam PX = 1'bx;
            localparam PZ = 1'bz;
            logic [7:0] v;
            bit   [7:0] b;
            logic [0:7] d;
            logic [7:0] r8;
            initial begin
                v = 8'hA5; b = 8'hA5; d = 8'hA5;
                $display("%b %b %b %b %b", v[8], v[-1], v[100], b[8], b[-1]);
                $display("%b %b %b %b", v[15:8], v[-1:-4], b[15:8], b[-1:-4]);
                $display("%b %b", d[8], d[-1]);
                v[8] = 1'b0; v[-1] = 1'b0; v[15:8] = 8'h00; v[-1:-4] = 4'h0;
                b[8] = 1'b0; b[-1] = 1'b0; b[15:8] = 8'h00; b[-1:-4] = 4'h0;
                $display("%h %h", v, b);
                v[8] <= 1'b0; v[15:8] <= 8'h00; b[-1] <= 1'b0; b[-1:-4] <= 4'h0;
                #1 $display("%h %h", v, b);
                $display("%b %b %b %b", v[9:6], v[1:-2], b[9:6], b[1:-2]);
                v[9:6] = 4'b0000; b[1:-2] = 4'b0000;
                $display("%h %h", v, b);
                v[9:6] <= 4'b1111; b[1:-2] <= 4'b1111;
                #1 $display("%h %h", v, b);
                $display("%b %b %b %b", v[6 +: 4], v[-2 +: 4], b[6 +: 4], b[-2 +: 4]);
                v[6 +: 4] = 4'b0101; b[-2 +: 4] = 4'b0101;
                $display("%h %h", v, b);
                $display("%b %b %b", v[PX], v[PZ], b[PX]);
                v[PX] = 1'b0; b[PZ] = 1'b0;
                v[PX] <= 1'b0; b[PX] <= 1'b0;
                #1 $display("%h %h", v, b);
                r8 = v[7:4]; $display("%h", r8);
            end
        endmodule
    )") == "x x x 0 0\n"
           "xxxxxxxx xxxx 00000000 0000\n"
           "x x\n"
           "a5 a5\n"
           "a5 a5\n"
           "xx10 01xx 0010 0100\n"
           "25 a4\n"
           "e5 a7\n"
           "xx11 01xx 0010 1100\n"
           "65 a5\n"
           "x x 0\n"
           "65 a5\n"
           "06\n");
}

TEST_CASE("a constant select hanging over its element writes only the element's bits, nonblocking too") {
    // The element, not the vector, is the container of `pk[2][..]` (LRM 11.5.1): a
    // bit inside the vector but outside the element is out of range. A signal whose
    // nonblocking sites are all constant part-selects commits a mask fixed at compile
    // time; it used to be the part-select's span clipped to the vector only, so the
    // bits of the neighbouring elements were committed from a stale shadow.
    CHECK(run_capture(R"(
        module t;
            logic [3:0][7:0] pk;
            bit   [3:0][7:0] pb;
            initial begin
                pk = 32'h44332211; pb = 32'h44332211;
                $display("%b %b %b %b", pk[2][3], pk[2][9], pk[2][-1], pb[2][9]);
                $display("%b %b %b", pk[2][15:8], pk[2][9:6], pb[2][9:6]);
                pk[2][9] = 1'b0; pk[2][-1] = 1'b0; pk[2][15:8] = 8'h00; pb[2][9] = 1'b0; pb[2][15:8] = 8'h00;
                $display("%h %h", pk, pb);
                pk[2][9:6] = 4'b1111; pb[2][9:6] = 4'b1111;
                $display("%h %h", pk, pb);
            end
        endmodule
    )") == "0 x x 0\n"
           "xxxxxxxx xx00 0000\n"
           "44332211 44332211\n"
           "44f32211 44f32211\n");
    CHECK(run_capture(R"(
        module t;
            bit   [3:0][7:0] pb;
            logic [3:0][7:0] pk;
            initial begin
                pb = 32'h44332211; pk = 32'h44332211;
                pb[3][-1:-3] <= 3'b000;
                pk[1][10:7] <= 4'b0000;
                #1 $display("%h %h", pb, pk);
                pk[0][3:2] <= 2'b11;
                #1 $display("%h", pk);
            end
        endmodule
    )") == "44332211 44332211\n"
           "4433221d\n");
}

// a dynamic select branches to a plain fast path when its index is known
// and in range, and the mask path runs only otherwise. The plain arm of a read and of
// a write has no clamp, no `select i1` and no compare of its own.
TEST_CASE("a dynamic select of storage shifted inline has a plain path and a masked one") {
    const std::string body = process_body(R"(
        module m;
          logic [31:0] a;
          bit   [31:0] b;
          int i;
          logic r;
          initial begin
            i = $urandom;
            r = a[i];
            b[i +: 4] = 4'hf;
            a[i] = 1'b1;
          end
        endmodule
    )");
    CHECK(count_of(body, "sel.plain") >= 3);
    CHECK(count_of(body, "sel.masked") >= 3);
    size_t at = body.find("sel.plain:");
    while (at != std::string::npos) {
        const size_t end = body.find("sel.masked:", at);
        REQUIRE(end != std::string::npos);
        const std::string arm = body.substr(at, end - at);
        CHECK_MESSAGE(arm.find("select i1") == std::string::npos, arm);
        CHECK_MESSAGE(arm.find("icmp") == std::string::npos, arm);
        at = body.find("sel.plain:", end);
    }
    // A select of constant index has no branch at all, and one of a very wide vector
    // leaves the in-range case to its runtime helper.
    CHECK(process_body("module m; logic [31:0] a; logic r; initial begin r = a[5]; a[7] = 1; end endmodule")
            .find("sel.plain") == std::string::npos);
}

// Every kind of index a dynamic select can get, in 2-state and 4-state storage of
// narrow, two-word and three-word width: in range at and across word boundaries,
// partly out of range at either end, wholly outside, negative, x/z, by blocking and
// nonblocking writes. The 4-state lines agree with iverilog 13; it gives a 2-state
// vector x where LRM 11.5.1 says 0.
TEST_CASE("a dynamic select agrees with LRM 11.5.1 at every kind of index") {
    CHECK(run_capture(R"(
module t;
    logic [31:0]  a;
    bit   [31:0]  b;
    logic [129:0] c;
    bit   [129:0] d;
    logic [199:0] e;
    logic [3:0][7:0] pk;
    logic [7:0]   v8;
    integer       i, j;
    reg [3:0]     xi;
    integer       idx [0:9];
    integer       k;
    initial begin
        idx[0] = -33; idx[1] = -1; idx[2] = 0; idx[3] = 1; idx[4] = 31; idx[5] = 32; idx[6] = 63; idx[7] = 64; idx[8] = 129; idx[9] = 130;
        for (k = 0; k < 10; k = k + 1) begin
            i = idx[k];
            a = 32'hA5A5A5A5; b = 32'hA5A5A5A5; c = {130{1'b1}}; d = {130{1'b1}}; e = '0;
            $display("%0d: r %b %b %b %b %b", i, a[i], b[i], c[i], d[i], e[i]);
            a[i] = 1'b0; b[i] = 1'b0; c[i] = 1'b0; d[i] = 1'b0; e[i] = 1'bz;
            $display("%0d: w %h %h %h %h %h", i, a, b, c, d, e);
            $display("%0d: p %b %b %b %b", i, a[i +: 6], b[i +: 6], c[i +: 70], d[i -: 70]);
            a[i +: 6] = 6'b101101; b[i +: 6] = 6'b101101; c[i +: 70] = {6'bxz10xz, 64'h0123456789abcdef}; d[i -: 70] = {6'b110011, 64'hfedcba9876543210};
            $display("%0d: q %h %h %h %h", i, a, b, c, d);
            a = 0; b = 0; c = 0; d = 0;
            a[i] <= 1'b1; b[i +: 3] <= 3'b111; c[i] <= 1'b1; c[i +: 66] <= {66{1'b1}}; d[i -: 3] <= 3'b111;
            #1 $display("%0d: n %h %h %h %h", i, a, b, c, d);
        end
        // x and z indices
        a = 32'hA5A5A5A5; xi = 4'bx010;
        $display("%b %b %b", a[xi], a[xi +: 4], c[xi +: 70]);
        a[xi] = 1'b0; a[xi +: 4] = 4'h0; a[xi] <= 1'b0;
        #1 $display("%h", a);
        // a signed and a narrow index
        v8 = 8'hFF; begin : narrow
            reg signed [3:0] s; s = -2;
            $display("%b %b", v8[s], v8[s +: 4]);
            v8[s +: 4] = 4'h0; $display("%h", v8);
        end
    end
endmodule
    )") == "-33: r x 0 x 0 x\n"
           "-33: w a5a5a5a5 a5a5a5a5 3ffffffffffffffffffffffffffffffff 3ffffffffffffffffffffffffffffffff "
           "00000000000000000000000000000000000000000000000000\n"
           "-33: p xxxxxx 000000 1111111111111111111111111111111111111xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx "
           "0000000000000000000000000000000000000000000000000000000000000000000000\n"
           "-33: q a5a5a5a5 a5a5a5a5 3ffffffffffffffffffffffXXZ091a2b3 3ffffffffffffffffffffffffffffffff\n"
           "-33: n 00000000 00000000 0000000000000000000000001ffffffff 000000000000000000000000000000000\n"
           "-1: r x 0 x 0 x\n"
           "-1: w a5a5a5a5 a5a5a5a5 3ffffffffffffffffffffffffffffffff 3ffffffffffffffffffffffffffffffff "
           "00000000000000000000000000000000000000000000000000\n"
           "-1: p 00101x 001010 111111111111111111111111111111111111111111111111111111111111111111111x "
           "0000000000000000000000000000000000000000000000000000000000000000000000\n"
           "-1: q a5a5a5b6 a5a5a5b6 3ffffffffffffffXXZ091a2b3c4d5e6f7 3ffffffffffffffffffffffffffffffff\n"
           "-1: n 00000000 00000003 00000000000000001ffffffffffffffff 000000000000000000000000000000000\n"
           "0: r 1 1 1 1 0\n"
           "0: w a5a5a5a4 a5a5a5a4 3fffffffffffffffffffffffffffffffe 3fffffffffffffffffffffffffffffffe "
           "0000000000000000000000000000000000000000000000000Z\n"
           "0: p 100100 100100 1111111111111111111111111111111111111111111111111111111111111111111110 "
           "0000000000000000000000000000000000000000000000000000000000000000000000\n"
           "0: q a5a5a5ad a5a5a5ad 3ffffffffffffffXX0123456789abcdef 3ffffffffffffffffffffffffffffffff\n"
           "0: n 00000001 00000007 00000000000000003ffffffffffffffff 000000000000000000000000000000001\n"
           "1: r 0 0 1 1 0\n"
           "1: w a5a5a5a5 a5a5a5a5 3fffffffffffffffffffffffffffffffd 3fffffffffffffffffffffffffffffffd "
           "0000000000000000000000000000000000000000000000000Z\n"
           "1: p 010010 010010 1111111111111111111111111111111111111111111111111111111111111111111110 "
           "0100000000000000000000000000000000000000000000000000000000000000000000\n"
           "1: q a5a5a5db a5a5a5db 3ffffffffffffffXX02468acf13579bdf 3ffffffffffffffffffffffffffffffff\n"
           "1: n 00000002 0000000e 00000000000000007fffffffffffffffe 000000000000000000000000000000003\n"
           "31: r 1 1 1 1 0\n"
           "31: w 25a5a5a5 25a5a5a5 3ffffffffffffffffffffffff7fffffff 3ffffffffffffffffffffffff7fffffff "
           "000000000000000000000000000000000000000000Z0000000\n"
           "31: p xxxxx0 000000 1111111111111111111111111111111111111111111111111111111111111111111110 "
           "0111111111111111111111111111111100000000000000000000000000000000000000\n"
           "31: q a5a5a5a5 a5a5a5a5 3ffffffXXZ091a2b3c4d5e6f7ffffffff 3ffffffffffffffffffffffffcffb72ea\n"
           "31: n 80000000 80000000 000000001ffffffffffffffff80000000 0000000000000000000000000e0000000\n"
           "32: r x 0 1 1 0\n"
           "32: w a5a5a5a5 a5a5a5a5 3fffffffffffffffffffffffeffffffff 3fffffffffffffffffffffffeffffffff "
           "00000000000000000000000000000000000000000Z00000000\n"
           "32: p xxxxxx 000000 1111111111111111111111111111111111111111111111111111111111111111111110 "
           "0111111111111111111111111111111110000000000000000000000000000000000000\n"
           "32: q a5a5a5a5 a5a5a5a5 3ffffffXX0123456789abcdefffffffff 3ffffffffffffffffffffffff9ff6e5d4\n"
           "32: n 00000000 00000000 000000003ffffffffffffffff00000000 0000000000000000000000001c0000000\n"
           "63: r x 0 1 1 0\n"
           "63: w a5a5a5a5 a5a5a5a5 3ffffffffffffffff7fffffffffffffff 3ffffffffffffffff7fffffffffffffff "
           "0000000000000000000000000000000000Z000000000000000\n"
           "63: p xxxxxx 000000 xxx1111111111111111111111111111111111111111111111111111111111111111110 "
           "0111111111111111111111111111111111111111111111111111111111111111000000\n"
           "63: q a5a5a5a5 a5a5a5a5 XZ091a2b3c4d5e6f7ffffffffffffffff 3ffffffffffffffffcffb72ea61d950c8\n"
           "63: n 00000000 00000000 1ffffffffffffffff8000000000000000 00000000000000000e000000000000000\n"
           "64: r x 0 1 1 0\n"
           "64: w a5a5a5a5 a5a5a5a5 3fffffffffffffffeffffffffffffffff 3fffffffffffffffeffffffffffffffff "
           "000000000000000000000000000000000Z0000000000000000\n"
           "64: p xxxxxx 000000 xxxx111111111111111111111111111111111111111111111111111111111111111110 "
           "0111111111111111111111111111111111111111111111111111111111111111100000\n"
           "64: q a5a5a5a5 a5a5a5a5 X0123456789abcdefffffffffffffffff 3ffffffffffffffff9ff6e5d4c3b2a190\n"
           "64: n 00000000 00000000 3ffffffffffffffff0000000000000000 00000000000000001c000000000000000\n"
           "129: r x 0 1 1 0\n"
           "129: w a5a5a5a5 a5a5a5a5 1ffffffffffffffffffffffffffffffff 1ffffffffffffffffffffffffffffffff "
           "00000000000000000Z00000000000000000000000000000000\n"
           "129: p xxxxxx 000000 xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx0 "
           "0111111111111111111111111111111111111111111111111111111111111111111111\n"
           "129: q a5a5a5a5 a5a5a5a5 3ffffffffffffffffffffffffffffffff 33fedcba9876543210fffffffffffffff\n"
           "129: n 00000000 00000000 200000000000000000000000000000000 380000000000000000000000000000000\n"
           "130: r x 0 x 0 0\n"
           "130: w a5a5a5a5 a5a5a5a5 3ffffffffffffffffffffffffffffffff 3ffffffffffffffffffffffffffffffff "
           "00000000000000000Z00000000000000000000000000000000\n"
           "130: p xxxxxx 000000 xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx "
           "0111111111111111111111111111111111111111111111111111111111111111111111\n"
           "130: q a5a5a5a5 a5a5a5a5 3ffffffffffffffffffffffffffffffff 27fdb97530eca86421fffffffffffffff\n"
           "130: n 00000000 00000000 000000000000000000000000000000000 300000000000000000000000000000000\n"
           "x xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
           "a5a5a5a5\n"
           "x 11xx\n"
           "fc\n");
}

// indices reach the backend as 64-bit offsets, extended by their own
// signedness, and a wider one is checked and treated as out of range. A 64-bit
// signed index of -1, INT64_MIN, 2**32 + 1 or -(2**32) - 2, an unsigned one of
// 2**63 + 3 or 2**64 - 3 (not a negative number), and 65- and 128-bit indices of
// either signedness whose value is small, huge or negative, into narrow and wide, 2-
// and 4-state vectors, for reads, blocking and nonblocking writes and indexed
// part-selects. The expected lines are LRM 11.5.1 worked from the index VALUE: none
// of these is in range but the small ones (iverilog 13 truncates a wide index and
// disagrees on them). The unsized literals 4294967296 and its negation keep their
// value (LRM 5.7.1: an unsized number that needs more than 32 bits has the width
// to represent it), which before IEEE 1800-2023 slang truncated to 0.
TEST_CASE("a packed select index of 64 bits or more is compared by its value, not its low bits") {
    CHECK(run_capture(R"(
module t;
    logic [31:0]  a;
    bit   [31:0]  b;
    logic [299:0] w;
    bit   [299:0] x;
    logic [7:0]   v;
    longint            li;
    longint unsigned   lu;
    logic [64:0]       u65;
    logic signed [64:0] s65;
    logic [127:0]      u128;
    logic signed [127:0] s128;
    int                k;
    longint            L [0:7];
    longint unsigned   U [0:7];
    initial begin
        a = 32'hA5A5A5A5; b = 32'hA5A5A5A5; w = {300{1'b1}}; x = {300{1'b1}}; v = 8'h3c;
        L[0] = 0; L[1] = 3; L[2] = -1; L[3] = 64'sh7fffffffffffffff; L[4] = -64'sh8000000000000000; L[5] = 4294967296 + 1; L[6] = -4294967296 - 2; L[7] = 299;
        U[0] = 0; U[1] = 3; U[2] = 64'hffffffffffffffff; U[3] = 64'h8000000000000000; U[4] = 64'h8000000000000003; U[5] = 64'h0000000100000001; U[6] = 64'hfffffffffffffffd; U[7] = 299;
        for (k = 0; k < 8; k = k + 1) begin
            li = L[k]; lu = U[k];
            $display("L%0d %b %b %b %b %b %b", k, a[li], b[li], w[li], x[li], a[li +: 4], w[li +: 70]);
            $display("U%0d %b %b %b %b %b %b", k, a[lu], b[lu], w[lu], x[lu], a[lu +: 4], w[lu +: 70]);
            a[li] = 1'b0; w[lu] = 1'b0; b[lu +: 4] = 4'h0; x[li +: 70] = 70'h0; a[lu +: 4] <= 4'h0; w[li] <= 1'b0;
            #1 $display("W%0d %h %h %h %h", k, a, b, w, x);
            a = 32'hA5A5A5A5; b = 32'hA5A5A5A5; w = {300{1'b1}}; x = {300{1'b1}};
        end
        u65 = 65'h1_0000_0000_0000_0003; s65 = -65'sd1; u128 = 128'h1_0000_0000_0000_0000_0000_0000_0000_0003 ; s128 = -128'sd5;
        $display("%b %b %b %b %b", v[u65], v[s65], v[u128], v[s128], v[u65 +: 4]);
        $display("%b %b %b", w[u128], w[s128], w[s128 +: 70]);
        u65 = 65'd5; s65 = 65'sd6; u128 = 128'd7; s128 = 128'sd1;
        $display("%b %b %b %b", v[u65], v[s65], v[u128], v[s128]);
        v[u128 +: 1] = 1'b0; $display("%h", v);
        v[u65] = 1'b1; v[s128] = 1'b1; $display("%h", v);
        u128 = 128'h8000_0000_0000_0000_0000_0000_0000_0001; v[u128] = 1'b0; v[s128 - 128'sd2] = 1'b0; $display("%h %b", v, v[u128]);
    end
endmodule
    )") == "L0 1 1 1 1 0101 1111111111111111111111111111111111111111111111111111111111111111111111\n"
           "U0 1 1 1 1 0101 1111111111111111111111111111111111111111111111111111111111111111111111\n"
           "W0 a5a5a5a0 a5a5a5a0 ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffe "
           "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffc00000000000000000\n"
           "L1 0 0 1 1 0100 1111111111111111111111111111111111111111111111111111111111111111111111\n"
           "U1 0 0 1 1 0100 1111111111111111111111111111111111111111111111111111111111111111111111\n"
           "W1 a5a5a585 a5a5a585 ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7 "
           "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffe000000000000000007\n"
           "L2 x 0 x 0 101x 111111111111111111111111111111111111111111111111111111111111111111111x\n"
           "U2 x 0 x 0 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
           "W2 a5a5a5a5 a5a5a5a5 fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff "
           "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffe00000000000000000\n"
           "L3 x 0 x 0 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
           "U3 x 0 x 0 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
           "W3 a5a5a5a5 a5a5a5a5 fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff "
           "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\n"
           "L4 x 0 x 0 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
           "U4 x 0 x 0 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
           "W4 a5a5a5a5 a5a5a5a5 fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff "
           "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\n"
           "L5 x 0 x 0 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
           "U5 x 0 x 0 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
           "W5 a5a5a5a5 a5a5a5a5 fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff "
           "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\n"
           "L6 x 0 x 0 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
           "U6 x 0 x 0 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n"
           "W6 a5a5a5a5 a5a5a5a5 fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff "
           "fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\n"
           "L7 x 0 1 1 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx1\n"
           "U7 x 0 1 1 xxxx xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx1\n"
           "W7 a5a5a5a5 a5a5a5a5 7ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff "
           "7ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\n"
           "x x 1 x xxxx\n"
           "1 x 11111111111111111111111111111111111111111111111111111111111111111xxxxx\n"
           "1 0 0 0\n"
           "3c\n"
           "3e\n"
           "3e x\n");
}

// LRM 11.5.1: "The first expression shall address a more significant bit than the
// second expression." A constant part-select written the other way round is refused,
// whichever entry point lowers the design (cli_test pins `clotho run`).
TEST_CASE("a constant part-select whose first bound is the less significant is refused (LRM 11.5.1)") {
    const std::string d = reject(R"(
        module t;
            logic [3:0] x = 4'b0101;
            initial $display("%b", x[0:3]);
        endmodule
    )");
    CHECK(d.find("is reversed") != std::string::npos);
}
