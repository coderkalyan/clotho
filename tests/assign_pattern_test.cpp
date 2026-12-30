#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"

using namespace clotho;
using test::Captured;
using test::count_of_text;
using test::reject;
using test::run_capture;
using test::run_capture_both;

// Assignment patterns `'{...}` (LRM 10.9): positional (Simple), keyed
// (Structured: member / index / default), and replicated. Packed operands
// lower to a concatenation of the ordered elements (`lower_packed_pattern`);
// unpacked structs/arrays decompose to per-leaf stores (`emit_agg_store`).
//
// Expected values are pinned against verilator. A keyed pattern over a *descending*
// packed array or integer type lists its elements by ascending index, so Clotho and
// slang's constant evaluation both reverse them (docs/LRM_NOTES.md, note 11), exercised
// by the descending cases below.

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
// treating an x/z base as invalid (docs/lrm/4.md, LRM 7.4.5).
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
// reproduce the plain per-element truncated values. A member of another width than its
// source element is illegal (10.9, docs/lrm/12.md); Clotho accepts it and truncates or extends.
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
    // A queue with as many elements as the pattern is a legal source (docs/lrm/12.md); it is
    // refused until #349 is fixed. slang rejects this at binding time ("lvalue assignment patterns cannot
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
    // An aggregate value element needs a per-leaf store per entry.
    CHECK(reject(R"(
        module m;
            typedef struct { int x; byte y; } p;
            p a[int] = '{1:'{x:1, y:2}};
            initial $display("%0d", a[1].x);
        endmodule
    )").find("aggregate value element") != std::string::npos);
}

// The LRM leaves open whether a target's index or the right side is evaluated first (10.4.1,
// 10.4.2), and in which order the elements of a pattern are (10.9). Clotho's choice, documented
// at Lowerer::lower_whole_assign, is the right side before the target, and elements left to
// right: a function called by a target's index or by a later element does not change what was
// read before it. This case guards that choice.
TEST_CASE("assignment: the right side is read before the target's index and before later elements run") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int x; int y; } P;
            typedef struct { P p; int k; } R;
            typedef struct { string s; int k; } S;
            P a, kept [2];
            R r;
            S s;
            int arr [2], mat [2][2];
            string t, names [2], table_ [int];
            function automatic int clobber();
                a = '{8, 9};
                arr = '{8, 9};
                t = "new";
                return 1;
            endfunction
            function automatic void reset();
                a = '{1, 2};
                arr = '{1, 2};
                t = "old";
            endfunction
            initial begin
                reset(); kept[clobber()] = a;
                $display("%0d %0d", kept[1].x, kept[1].y);
                reset(); kept[clobber()] <= a;
                #1 $display("%0d %0d", kept[1].x, kept[1].y);
                reset(); names[clobber()] = t;
                $display("%s", names[1]);
                reset(); table_[clobber()] = t;
                $display("%s", table_[1]);
                reset(); r = '{a, clobber()};
                $display("%0d %0d %0d", r.p.x, r.p.y, r.k);
                reset(); s = '{t, clobber()};
                $display("%s %0d", s.s, s.k);
                reset(); mat = '{arr, '{clobber(), 7}};
                $display("%0d %0d %0d %0d", mat[0][0], mat[0][1], mat[1][0], mat[1][1]);
            end
        endmodule
    )") == "1 2\n1 2\nold\nold\n1 2 1\nold 1\n1 2 1 7\n");
}

// A keyed pattern over an integer type selects bits as it does over a packed array: index n-1 is the
// MSB (LRM 7.4.1, 10.9.1). The run-time value and the constant value (slang folds it at elaboration)
// must agree, so both are checked. A keyed pattern over an ascending range keeps index 0 at the MSB.
TEST_CASE("keyed pattern over an integer type fills bits from the MSB (LRM 7.4.1)") {
    constexpr std::string_view src = R"(
        module m;
            localparam integer P = '{31:1, default:0};
            localparam logic [31:0] R = '{31:1, default:0};
            integer i;
            int j;
            byte b;
            longint l;
            logic [31:0] w;
            logic [0:3] asc;
            initial begin
                i = '{31:1, default:0};
                j = '{31:1, default:0};
                b = '{7:1, default:0};
                l = '{63:1, default:0};
                w = '{31:1, default:0};
                asc = '{0:1, default:0};
                $display("%h %h %h %h %h %h", i, j, b, l, w, R);
                i = '{0:1, 30:1, default:0};
                $display("%h %h", P, i);
                $display("%b", asc);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "80000000 80000000 80 8000000000000000 80000000 80000000\n"
                              "80000000 40000001\n"
                              "1000\n");
}

// LRM 10.9.1: an index key names the element with that index, whichever way the range runs, in a
// constant as at run time.
TEST_CASE("index keys of a constant array with a descending range name the elements") {
    CHECK(run_capture(R"(
        module m;
            localparam int Q[1:0] = '{0:1, 1:2};
            localparam int A[0:1] = '{0:1, 1:2};
            localparam int N[1:0][0:1] = '{0:'{0:1, 1:2}, 1:'{0:3, 1:4}};
            int q[1:0] = '{0:1, 1:2};
            typedef union packed { logic [7:0] b; logic [1:0][3:0] n; } u_t;
            u_t u = '{7:1, default:0};
            if (Q[0] == 1) initial $display("%0d %0d %0d %0d", Q[0], Q[1], q[0], q[1]);
            initial #1 $display("%0d %0d %0d %0d %0d %0d %h", A[0], A[1], N[0][0], N[0][1], N[1][0], N[1][1], u);
        endmodule
    )") == "1 2 1 2\n1 2 1 2 3 4 80\n");
}

// A constant function gives a pattern the sign of its type, as run time does (LRM 10.9).
TEST_CASE("a pattern of a signed type is signed in a constant function") {
    CHECK(run_capture(R"(
        module m;
            function automatic int f(); byte v = '{7:1, default:0}; return v; endfunction
            function automatic int g(); shortint v = '{16{1'b1}}; return v; endfunction
            function automatic int h(); bit [7:0] v = '{default:1}; return v; endfunction
            localparam int F = f(), G = g(), H = h();
            initial $display("%0d %0d %0d %0d %0d %0d", F, f(), G, g(), H, h());
        endmodule
    )") == "-128 -128 -1 -1 255 255\n");
}

// LRM 6.21, 10.4.2: a nonblocking assignment to an automatic variable or to an
// element of a dynamically sized array is illegal as an element of a pattern too.
TEST_CASE("nonblocking pattern assignment rejects a queue element and an automatic variable") {
    CHECK(reject(R"(
        module m;
            typedef struct { int x, y; } s_t;
            s_t v;
            int q[$] = '{1};
            int b;
            initial '{q[0], b} <= v;
        endmodule)")
            .find("dynamically sized") != std::string::npos);
    CHECK(reject(R"(
        module m;
            typedef struct { int x, y; } s_t;
            s_t v;
            initial begin
                automatic int a;
                int b;
                '{a, b} <= v;
            end
        endmodule)")
            .find("automatic variable") != std::string::npos);
}

// LRM 10.9.2: each member expression in a replicated structure pattern is evaluated in the
// assignment context of the member it fills, both at run time and in constant evaluation.
TEST_CASE("replicated structure pattern binds each repetition to its member type (LRM 10.9.2)") {
    CHECK(run_capture(R"(
        module t;
            typedef struct { int a; real b; } int_real_t;
            typedef struct { real a; int b; } real_int_t;
            typedef struct { byte a; int b; } byte_int_t;
            typedef struct { logic [7:0] a; logic [15:0] b; } narrow_wide_t;
            typedef struct { logic [15:0] a; string b; } bits_text_t;
            typedef struct { int a; real b; byte c; string d; } four_t;
            typedef struct { int a; int b; } pair_t;
            typedef struct packed { logic [7:0] a; logic [7:0] b; } ps_t;
            localparam int_real_t LP = '{2{3}};
            localparam real_int_t LR = '{2{2.5}};
            localparam byte_int_t LN = '{2{300}};
            localparam narrow_wide_t LW = '{2{'1}};
            localparam bits_text_t LS = '{2{"ab"}};
            int_real_t m;
            real_int_t r;
            byte_int_t n;
            narrow_wide_t w, w2;
            bits_text_t s;
            four_t q;
            pair_t p;
            ps_t ps;
            logic [7:0] x = 200, y = 100;
            int count = 0;
            function int f();
                count++;
                return count * 10;
            endfunction
            initial begin
                m = '{2{3}};
                r = '{2{2.5}};
                n = '{2{300}};
                w = '{2{'1}};
                s = '{2{"ab"}};
                w2 = '{2{x + y}};
                q = '{2{300, "ab"}};
                p = '{2{f()}};
                ps = '{2{8'h5a}};
                $display("m: %0d %0.1f %0d %0.1f", m.a, m.b, LP.a, LP.b);
                $display("r: %0.1f %0d %0.1f %0d", r.a, r.b, LR.a, LR.b);
                $display("n: %0d %0d %0d %0d", n.a, n.b, LN.a, LN.b);
                $display("w: %h %h %h %h", w.a, w.b, LW.a, LW.b);
                $display("s: %h %s %h %s", s.a, s.b, LS.a, LS.b);
                $display("w2: %h %h", w2.a, w2.b);
                $display("q: %0d %0.1f %0d %s", q.a, q.b, q.c, q.d);
                $display("p: %0d %0d %0d", p.a, p.b, count);
                $display("ps: %h %h", ps.a, ps.b);
            end
        endmodule
    )") == "m: 3 3.0 3 3.0\n"
           "r: 2.5 3 2.5 3\n"
           "n: 44 300 44 300\n"
           "w: ff ffff ff ffff\n"
           "s: 6162 ab 6162 ab\n"
           "w2: 2c 012c\n"
           "q: 300 24930.0 44 ab\n"
           "p: 10 20 2\n"
           "ps: 5a 5a\n");
}

// LRM 5.9, 13.5.1: a string literal is assigned to an array of bytes element by element, wherever
// the assignment comes from.
TEST_CASE("a string literal becomes a byte array as an argument, a result, a port and a queue element") {
    CHECK(run_capture(R"(
        module sub(input byte p [3]);
            initial #1 $display("%p", p);
        endmodule
        module t;
            typedef byte b2 [2];
            b2 q [$];
            function automatic void f(input byte v [2], input b2 w = "zz"); $display("%p %p", v, w); endfunction
            function automatic b2 r(); return "ok"; endfunction
            sub s(.p("abc"));
            initial begin
                b2 x;
                f("ok"); f("a", "bcd");
                x = r(); $display("%p", x);
                q.push_back("cd"); q.push_front("ab"); q.insert(1, "xy");
                $display("%p", q);
                q = '{"mn", "op"}; $display("%p", q);
            end
        endmodule
    )") == "'{111, 107} '{122, 122}\n'{97, 0} '{98, 99}\n'{111, 107}\n"
           "'{'{97, 98}, '{120, 121}, '{99, 100}}\n'{'{109, 110}, '{111, 112}}\n'{97, 98, 99}\n");
}

// LRM 7.4.5, 7.6, 10.4.1: a slice of a dynamic array of structures is assigned from every kind of
// source, which is read first. A position that does not exist takes no write.
TEST_CASE("a slice of a dynamic array of structures is an assignment target") {
    CHECK(run_capture(R"(
        module t;
            typedef struct { int x; string s; } S;
            S d [], f [2], g [2];
            bit c = 1;
            function automatic void show(); foreach (d[i]) $write("%0d%s ", d[i].x, d[i].s); $write("\n"); endfunction
            initial begin
                d = new[4];
                foreach (d[i]) d[i] = '{i, "a"};
                f = '{'{8, "f"}, '{9, "g"}};
                d[1:2] = d[0:1]; show();
                d[0:1] = f; show();
                d[2:3] = '{'{5, "p"}, '{6, "q"}}; show();
                d[0:1] = c ? d[2:3] : f; show();
                g = (d[2:3] = f); show(); $display("%0d%s", g[1].x, g[1].s);
                d[3:4] = f; show(); $display("%0d", d.size());
            end
        endmodule
    )") == "0a 0a 1a 3a \n8f 9g 1a 3a \n8f 9g 5p 6q \n5p 6q 5p 6q \n5p 6q 8f 9g \n9g\n5p 6q 8f 8f \n4\n");
}

// LRM 6.24.3: a cast between two arrays regroups their bits, so its operand is not its value.
TEST_CASE("a bit-stream cast between unpacked arrays as part of a value") {
    CHECK(run_capture(R"(
        module t;
            typedef byte X [4];
            typedef byte Y [2][2];
            Y    y = '{'{1, 2}, '{3, 4}};
            X    x;
            byte z [5];
            initial begin
                z = {X'(y), 8'd5};
                $display("%0d %0d %0d %0d %0d", z[0], z[1], z[2], z[3], z[4]);
                x <= X'(y);
                #1 $display("%0d %0d %0d %0d", x[0], x[1], x[2], x[3]);
                x = X'(Y'{y[1], y[0]});
                $display("%0d %0d %0d %0d", x[0], x[1], x[2], x[3]);
            end
        endmodule
    )") == "1 2 3 4 5\n1 2 3 4\n3 4 1 2\n");
}

TEST_CASE("a cast between structures with the same members is their value") {
    CHECK(run_capture(R"(
        module t;
            typedef struct { int a; byte b [2]; } S;
            typedef struct { int c; byte d [2]; } R;
            typedef struct { S s; int k; } N;
            S s, t2; R r = '{5, '{6, 7}}; N n;
            initial begin
                s <= S'(r);
                n = '{S'(r), 8};
                #1 $display("%p %p", s, n);
                t2 = S'(r); $display("%p", t2);
            end
        endmodule
    )") == "'{a:5, b:'{6, 7}} '{s:'{a:5, b:'{6, 7}}, k:8}\n'{a:5, b:'{6, 7}}\n");
}

// LRM 10.10, 10.8: an array item's elements join the result, each converted to the target's
// element type, a container element included.
TEST_CASE("the items of an unpacked array concatenation become elements of the target's type") {
    CHECK(run_capture(R"(
        module t;
            typedef int D [];
            typedef int Q [$];
            byte bq [$] = '{-1, 2};
            real rq [$] = '{2.5, -2.5};
            int g [2][2] = '{'{5, 6}, '{7, 8}};
            int q [$] = '{3};
            D dd [];
            Q qq [$];
            D one = '{9};
            int w [4];
            initial begin
                w = {bq, rq};
                $display("%p", w);
                dd = {g, q};
                dd = {dd, q};
                $display("%p", dd);
                qq = {g, q};
                $display("%p", qq);
                dd[0] = {dd[0], 1};
                dd = new[1](dd);
                qq.push_back(one);
                $display("%p %p", dd, qq[$]);
            end
        endmodule
    )") == "'{-1, 2, 3, -3}\n"
           "'{'{5, 6}, '{7, 8}, '{3}, '{3}}\n"
           "'{'{5, 6}, '{7, 8}, '{3}}\n"
           "'{'{5, 6, 1}} '{9}\n");
}

// LRM 10.10, 7.6: a concatenation with an item whose size only the run finds, and another
// number of elements than its fixed-size target has, is a run-time error that writes nothing.
TEST_CASE("an unpacked array concatenation of the wrong size leaves its fixed-size target alone") {
    const Captured r = run_capture_both(R"(
        module t;
            typedef int A [3];
            typedef struct { int f [2]; int k; } S;
            int d [] = '{1, 2};
            A a = '{7, 8, 9};
            A n = '{7, 8, 9};
            S s;
            int sl [4] = '{4, 4, 4, 4};
            int i = 1;
            function automatic void take(ref int r [3]); r = {d}; endfunction
            function automatic A make(); return {d}; endfunction
            function automatic A fit(); return {d, 3}; endfunction
            initial begin
                a = {d};
                n <= {d};
                s = '{f: {d, d}, k: 1};
                sl[1:2] = {d, 0};
                sl[i +: 3] = {d};
                take(a);
                #1 $display("%p %p %p %p", a, n, s.f, sl);
                $display("%p", make());
                a = fit();
                n <= {d, 3};
                sl[i +: 3] = {d, 5};
                #1 $display("%p %p %p", a, n, sl);
            end
        endmodule
    )");
    CHECK(r.out == "'{7, 8, 9} '{7, 8, 9} '{0, 0} '{4, 4, 4, 4}\n"
                   "'{0, 0, 0}\n"
                   "'{1, 2, 3} '{1, 2, 3} '{4, 1, 2, 5}\n");
    CHECK(count_of_text(r.err, "as many elements") == 7);
}

// LRM 10.10: an array concatenation is a value in every assignment-like context.
TEST_CASE("an unpacked array concatenation is an actual, a port connection and a member") {
    CHECK(run_capture(R"(
        module s(input int f [3]);
            initial #1 $display("port %p", f);
        endmodule
        module t;
            typedef int Q [$];
            int d [] = '{1, 2};
            int f [3];
            s u({d, 3});
            class C;
                int q [$];
                int g [3] = {d, 9};
            endclass
            function automatic void out(output int o [3], inout Q q); o = {q, 6}; q = {q, q}; endfunction
            initial begin
                C c = new;
                Q q = '{4, 5};
                c.q = {c.g, c.q, d};
                out(f, q);
                $display("%p %p %p %p", c.q, c.g, f, q);
            end
        endmodule
    )") == "'{1, 2, 9, 1, 2} '{1, 2, 9} '{4, 5, 6} '{4, 5, 4, 5}\nport '{1, 2, 3}\n");
}

// LRM 7.6, 6.21: an assignment of the wrong size does nothing, so a formal argument, a return
// value and a new queue element have the type's default, not what an earlier one had, and a
// delayed assignment writes nothing.
TEST_CASE("a concatenation of the wrong size leaves a new variable at its default") {
    const Captured r = run_capture_both(R"(
        module t;
            typedef int A [3];
            typedef A Q [$];
            typedef struct { int f [3]; } S;
            int d [] = '{1, 2};
            Q q;
            A a, x = '{7, 7, 7};
            bit c = 1;
            function automatic void show(A v); $write("%p ", v); endfunction
            function automatic void shows(S v); $write("%p ", v); endfunction
            function automatic A make(); return {d, 3}; endfunction
            initial begin
                repeat (2) begin
                    show({d, 3});
                    shows('{f: {d, 3}});
                    show(c ? {d, 3} : x);
                    q.push_back({d, 3});
                    $display("%p %p", make(), q[$]);
                    a = '{7, 7, 7};
                    a = #1 {d, 3};
                    $display("%p", a);
                    d = '{1, 2, 4, 5};
                end
            end
        endmodule
    )");
    CHECK(r.out == "'{1, 2, 3} '{f:'{1, 2, 3}} '{1, 2, 3} '{1, 2, 3} '{1, 2, 3}\n"
                   "'{1, 2, 3}\n"
                   "'{0, 0, 0} '{f:'{0, 0, 0}} '{0, 0, 0} '{0, 0, 0} '{0, 0, 0}\n"
                   "'{7, 7, 7}\n");
}
