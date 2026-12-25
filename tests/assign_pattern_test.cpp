#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"

using namespace clotho;
using test::reject;
using test::run_capture;

// Assignment patterns `'{...}` (LRM 10.9): positional (Simple), keyed
// (Structured: member / index / default), and replicated. Packed operands
// lower to a concatenation of the ordered elements (`lower_packed_pattern`);
// unpacked structs/arrays decompose to per-leaf stores (`emit_agg_store`).
//
// Expected values are pinned against verilator; it diverges from slang only on a
// keyed pattern over a *descending* packed array, where slang mis-folds the
// element order. Clotho reverses it to correct that (docs/LRM_NOTES.md, note 11),
// exercised by the descending cases below.

TEST_CASE("nonblocking packed-array pattern commits whole value") {
    CHECK(run_capture(R"(
        module m;
            logic [1:0][31:0] q;
            logic clk;
            initial begin
                clk = 0;
                #1 clk = 1;
                #1 $display("%h", q);
            end
            always @(posedge clk) q <= '{default: 32'hA};
        endmodule
    )") == "0000000a0000000a\n");
}

// ---------------------------------------------------------------------------
// Whole fixed unpacked-array operations (LRM 7.4.5 / 11.2.2): nonblocking
// whole-array copy + pattern, whole-array equality, and array slices. iverilog
// supports none of these (rejects whole-array `<=`, `==`, and slices); all
// value expectations below are cross-checked against verilator 5.048.
// ---------------------------------------------------------------------------

TEST_CASE("nonblocking whole unpacked-array copy commits deferred (swap idiom)") {
    // b <= a and a <= b in one block both read OLD values -> the arrays swap.
    CHECK(run_capture(R"(
        module m;
            logic [7:0] a [0:3];
            logic [7:0] b [0:3];
            logic clk = 0;
            int i;
            always #5 clk = ~clk;
            always @(posedge clk) begin
                b <= a;
                a <= b;
            end
            initial begin
                for (i = 0; i < 4; i++) begin a[i] = i + 1; b[i] = 8'hF0 + i; end
                @(posedge clk); #1;
                $display("%0d %0d %0d %0d %0h %0h %0h %0h",
                    a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3]);
                $finish;
            end
        endmodule
    )") == "240 241 242 243 1 2 3 4\n");
}

TEST_CASE("nonblocking '{...} pattern to an unpacked array") {
    CHECK(run_capture(R"(
        module m;
            logic [7:0] a [0:3];
            logic clk = 0;
            always #5 clk = ~clk;
            always @(posedge clk) a <= '{8'd10, 8'd20, 8'd30, 8'd40};
            initial begin
                @(posedge clk); #1;
                $display("%0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
                $finish;
            end
        endmodule
    )") == "10 20 30 40\n");
}

TEST_CASE("nonblocking unpacked-array slice copy commits deferred") {
    CHECK(run_capture(R"(
        module m;
            logic [7:0] a [0:3];
            logic [7:0] b [0:3];
            logic clk = 0;
            int i;
            always #5 clk = ~clk;
            always @(posedge clk) a[1:2] <= b[1:2];
            initial begin
                for (i = 0; i < 4; i++) begin a[i] = i; b[i] = 8'hA0 + i; end
                @(posedge clk); #1;
                $display("%0d %0h %0h %0d", a[0], a[1], a[2], a[3]);
                $finish;
            end
        endmodule
    )") == "0 a1 a2 3\n");
}

// ---------------------------------------------------------------------------
// Indexed part-select slice of an unpacked array, `a[i +: n]` / `a[i -: n]`
// (LRM 7.4.5: "The size of the part-select or slice shall be constant, but the
// position can be variable"). Expanded position-wise at lower time, so every
// position is an ordinary element access and carries the clause's out-of-range
// rule on its own. iverilog rejects unpacked-array slices outright; the two
// deliberate choices Clotho makes here are judging each position on its own and
// treating an x/z base as invalid (docs/LRM_NOTES.md, note 5).
// ---------------------------------------------------------------------------

TEST_CASE("indexed unpacked-array slice in every supported context") {
    // Equality operand, nonblocking source and target, by-value / output / inout
    // subroutine argument, a slice of a struct's array member, a slice of a
    // multidimensional array's outer dimension, and a base expression evaluated
    // exactly once (LRM 11.5.1's self-determined context).
    CHECK(run_capture(R"(
        module m;
            typedef struct { logic [7:0] arr [0:5]; int tag; } s_t;
            logic [7:0] q  [0:7];
            logic [7:0] r2 [0:1];
            int         m4 [0:3][0:1];
            int         m2 [0:1][0:1];
            s_t         s;
            int i, calls = 0;
            function automatic int base_once(); calls = calls + 1; return 2; endfunction
            function automatic void f_in(logic [7:0] v [0:1]);
                $display("arg_in   %h %h", v[0], v[1]);
            endfunction
            function automatic void f_out(output logic [7:0] v [0:1]);
                v[0] = 8'h71; v[1] = 8'h72;
            endfunction
            function automatic void f_inout(inout logic [7:0] v [0:1]);
                v[0] = v[0] + 8'h1; v[1] = v[1] + 8'h2;
            endfunction
            initial begin
                for (int k = 0; k < 8; k++) q[k] = 8'h10 + k;
                for (int k = 0; k < 4; k++) begin m4[k][0] = k * 10; m4[k][1] = k * 10 + 1; end
                for (int k = 0; k < 6; k++) s.arr[k] = 8'h50 + k;
                i = 4; r2 = '{8'h14, 8'h15};
                $display("eq       %b %b", q[i +: 2] == r2, q[0 +: 2] == r2);
                i = 2; r2 <= q[i +: 2];
                q[6 +: 2] <= '{8'ha6, 8'ha7};
                #1 $display("nba      %h %h | %h %h", r2[0], r2[1], q[6], q[7]);
                i = 4; f_in(q[i +: 2]);
                i = 0; f_out(q[i +: 2]);
                $display("arg_out  %h %h", q[0], q[1]);
                i = 0; f_inout(q[i +: 2]);
                $display("arg_io   %h %h", q[0], q[1]);
                i = 3; r2 = s.arr[i +: 2];
                $display("member   %h %h", r2[0], r2[1]);
                i = 1; s.arr[i +: 2] = '{8'h61, 8'h62};
                $display("mem_wr   %h %h %h", s.arr[0], s.arr[1], s.arr[2]);
                i = 1; m2 = m4[i +: 2];
                $display("multidim %0d %0d %0d %0d", m2[0][0], m2[0][1], m2[1][0], m2[1][1]);
                i = 2; m4[i +: 2] = '{'{77, 78}, '{79, 80}};
                $display("md_wr    %0d %0d %0d %0d", m4[2][0], m4[2][1], m4[3][0], m4[3][1]);
                r2 = q[base_once() +: 2];
                $display("once     %h %h calls=%0d", r2[0], r2[1], calls);
            end
        endmodule
    )") == "eq       1 0\n"
           "nba      12 13 | a6 a7\n"
           "arg_in   14 15\n"
           "arg_out  71 72\n"
           "arg_io   72 74\n"
           "member   53 54\n"
           "mem_wr   50 61 62\n"
           "multidim 10 11 20 21\n"
           "md_wr    77 78 79 80\n"
           "once     12 13 calls=1\n");
}

// ---------------------------------------------------------------------------
// Assignment-pattern lvalue destructuring, `'{a, b, c} = rhs` / typed
// `U'{a, b, c} = rhs` (LRM 10.9). Positional only ("the positional notation
// shall be required" when a pattern is used as an lvalue). iverilog and
// verilator both reject the syntax outright. Clotho destructures *structurally*
// (element-for-element against the right-hand type), not as a flat bit-slice —
// the truncation test below pins that, since a flat-bit-concat reading would not
// reproduce the plain per-element truncated values.
// ---------------------------------------------------------------------------

TEST_CASE("assignment-pattern lvalue: typed pattern destructure") {
    CHECK(run_capture(R"(
        module m;
            typedef byte U [3];
            U A;
            byte x, y, z;
            initial begin
                A = '{10, 20, 30};
                U'{x, y, z} = A;
                $display("%0d %0d %0d", x, y, z);
            end
        endmodule
    )") == "10 20 30\n");
}

TEST_CASE("assignment-pattern lvalue: per-element width truncates like an ordinary assignment") {
    // A flat bit-concat reading of `'{a,b,c,d} = B` would take the top 32 bits
    // of a 128-bit concatenation of B's four 32-bit elements (~0), not each
    // element's low byte; Clotho destructures element for element, so each
    // target truncates its own element.
    CHECK(run_capture(R"(
        module m;
            byte a, b, c, d;
            int B [4];
            initial begin
                B = '{257, 258, 259, 260};
                '{a, b, c, d} = B;
                $display("%0d %0d %0d %0d", a, b, c, d);
            end
        endmodule
    )") == "1 2 3 4\n");
}

TEST_CASE("assignment-pattern lvalue: queue right-hand side is rejected") {
    // slang rejects this at binding time ("lvalue assignment patterns cannot
    // be assigned from dynamic arrays"), ahead of lower/Assign.cpp's own guard (kept
    // as defense in depth).
    CHECK_FALSE(reject(R"(
        module m;
            int a, b, c;
            int q [$];
            initial begin
                q = '{1, 2, 3};
                '{a, b, c} = q;
            end
        endmodule
    )").empty());
}

// An associative-array literal (LRM 7.9.11) builds the array through the
// container path; the shapes that path does not implement fail loudly instead of
// being dropped, which is how the initializer used to be lost silently.
TEST_CASE("associative array literal: unsupported shapes are rejected") {
    // A whole-array copy `a <= b` now stages through HandleCopyNb; a LITERAL right
    // -hand side still cannot, because it builds entries in place rather than
    // deep-copying a handle the NBA region can move.
    CHECK(reject("module m; int a[int]; initial a <= '{default:1}; endmodule")
            .find("nonblocking assignment of a literal into an associative array") !=
          std::string::npos);
    // An aggregate value element needs a per-leaf store per entry.
    CHECK(reject(R"(
        module m;
            typedef struct { int x; byte y; } p;
            p a[int] = '{1:'{x:1, y:2}};
            initial $display("%0d", a[1].x);
        endmodule
    )").find("aggregate value element") != std::string::npos);
}

// 4.9.3, 10.4.1: a blocking assignment computes its right-hand side with the values from
// before it writes, whatever the target and however the source is spelled.
TEST_CASE("a source that reads its own target sees the values from before the assignment") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } s_t;
            typedef struct { int q[$]; int f[2]; byte d[]; } h_t;
            typedef int pair_t[2];
            class C;
                s_t p = '{1, 2};
                function void swap(); p = '{p.b, p.a}; endfunction
            endclass
            s_t    s = '{1, 2}, sa[2] = '{'{1, 2}, '{3, 4}}, as[string];
            int    f[2] = '{1, 2}, x[2][4] = '{'{1, 2, 3, 4}, '{0, 0, 0, 0}}, y[$][];
            pair_t g = '{1, 2};
            h_t    h;
            int    d[] = '{1, 2, 3}, q[$] = '{1, 2}, aa[string];
            byte   bytes[] = '{1, 2, 3};
            int    c = 1;
            C      o;
            function automatic int first(); return f[0]; endfunction
            task automatic swapr(ref s_t r, ref s_t w); w = '{r.b, r.a}; endtask
            initial begin
                s = c ? '{s.b, s.a} : s;
                $display("%p", s);
                sa[0] = '{sa[0].b, sa[0].a};
                sa = '{sa[1], sa[0]};
                f = '{f[1], f[0]};
                g = pair_t'{g[1], g[0]};
                $display("%p %p %p", sa, f, g);
                f = '{first() + 1, first()};
                $display("%p", f);
                d = '{d[2], d[1], d[0]};
                $display("%p", d);
                d = new[3]('{d[2], d[1], d[0]});
                q = '{q[1], q[0]};
                $display("%p %p", d, q);
                aa = '{"a": 1, "b": 2};
                aa = '{"a": aa["b"], "b": aa["a"]};
                as["x"] = '{1, 2};
                as["x"] = '{as["x"].b, as["x"].a};
                $display("%p %p", aa, as);
                h.q = '{1, 2};
                h.f = '{3, 4};
                h.d = '{5, 6};
                h = '{'{h.q[1], h.q[0]}, '{h.f[1], h.f[0]}, '{h.d[1], h.d[0]}};
                $display("%p", h);
                bytes = {>>{bytes[1], bytes[2], bytes[0]}};
                $display("%p", bytes);
                x[0][1:2] = '{x[0][2], x[0][1]};
                $display("%p", x[0]);
                x[0][c +: 2] = '{x[0][c+1], x[0][c]};
                $display("%p", x[0]);
                begin
                    automatic int t0[] = '{0, 5, 6, 0};
                    y.push_back(t0);
                end
                y[0][1:2] = '{y[0][2], y[0][1]};
                $display("%p", y);
                begin
                    automatic int m[2][2] = '{'{1, 2}, '{3, 4}};
                    s = '{1, 2};
                    '{m[1], m[0]} = m;
                    '{s.b, s.a} = s;
                    $display("%p %p", m, s);
                end
                o = new;
                o.swap();
                s = '{1, 2};
                swapr(s, s);
                $display("%p %p", o.p, s);
            end
        endmodule
    )") == "'{a:2, b:1}\n"
           "'{'{a:3, b:4}, '{a:2, b:1}} '{2, 1} '{2, 1}\n"
           "'{3, 2}\n"
           "'{3, 2, 1}\n"
           "'{1, 2, 3} '{2, 1}\n"
           "'{\"a\":2, \"b\":1} '{\"x\":'{a:2, b:1}}\n"
           "'{q:'{2, 1}, f:'{4, 3}, d:'{6, 5}}\n"
           "'{2, 3, 1}\n"
           "'{1, 3, 2, 4}\n"
           "'{1, 2, 3, 4}\n"
           "'{'{0, 6, 5, 0}}\n"
           "'{'{3, 4}, '{1, 2}} '{a:2, b:1}\n"
           "'{a:2, b:1} '{a:2, b:1}\n");
}

// The same rule for a source that is a part of the target, a concatenation, the variable a
// function returns, and storage reached through a second class handle.
TEST_CASE("a part of the target, a return value and a second handle are read before the write") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; int b; } s_t;
            typedef int pair_t[2];
            class C;
                s_t p = '{1, 2};
                int d[] = '{1, 2, 3};
            endclass
            int d[] = '{1, 2, 3}, g[4][2] = '{'{1, 2}, '{3, 4}, '{5, 6}, '{7, 8}};
            function automatic pair_t swapped(); return '{d[1], d[0]}; endfunction
            function automatic s_t f(); f = '{1, 2}; return '{f.b, f.a}; endfunction
            function automatic pair_t h(int c); h = '{1, 2}; return c ? '{h[1], h[0]} : h; endfunction
            function automatic int shift(ref int r[]); r = r[1:2]; return 0; endfunction
            initial begin
                C o, other;
                s_t sa[2] = '{'{1, 2}, '{3, 4}};
                d = d[1:2];
                $display("%p", d);
                d = '{1, 2, 3};
                d = d[0 +: 2];
                $display("%p", d);
                d = '{1, 2, 3};
                d = swapped();
                $display("%p", d);
                d = '{1, 2, 3};
                d = g[d[0]];
                $display("%p", d);
                d = '{1, 2, 3};
                void'(shift(d));
                $display("%p", d);
                sa = {sa[1], sa[0]};
                $display("%p", sa);
                $display("%p %p", f(), h(1));
                o = new;
                other = o;
                o.p = '{other.p.b, other.p.a};
                '{o.p.b, o.p.a} = other.p;
                o.d = other.d[1:2];
                $display("%p %p", o.p, o.d);
                o.d = '{other.d[1], other.d[0]};
                $display("%p", o.d);
            end
        endmodule
    )") == "'{2, 3}\n"
           "'{1, 2}\n"
           "'{2, 1}\n"
           "'{3, 4}\n"
           "'{2, 3}\n"
           "'{'{a:3, b:4}, '{a:1, b:2}}\n"
           "'{a:2, b:1} '{2, 1}\n"
           "'{a:1, b:2} '{2, 3}\n"
           "'{3, 2}\n");
}
