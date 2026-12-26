#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "Subprocess.h"

#include <slang/syntax/AllSyntax.h>
#include <slang/syntax/SyntaxTree.h>

using namespace clotho;
using test::reject;
using test::run_capture;

// Constrained randomization, step 1: everything reachable without a solver
// (docs/design/constrained-randomization.md). Every case below was scored against
// Verilator 5.050, which implements a usable subset; iverilog 13 cannot run any of
// it, so where Verilator declines the behaviour is pinned to the LRM text and the
// comment says so.
//
// Draws are run-stable (a process seeds from its index, an object from one draw of
// its creating thread), but no test pins their values: each asserts the property
// under test, computed in the design so the expected stdout stays exact.

// -- 6. Random stability (LRM 18.14.2) --------------------------------------

// Two runs of one design draw the same values. The values themselves are not
// checked: the stream is clotho's own, as LRM 18.13 leaves the algorithm
// unspecified, exactly as for $urandom.
TEST_CASE("the per-object stream is reproducible run to run (LRM 18.14.2)") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                rand bit [15:0] a;
                rand bit [15:0] b;
            endclass
            initial begin
                automatic C c = new();
                for (int i = 0; i < 3; i++) begin
                    void'(c.randomize());
                    $display("%0d %0d", c.a, c.b);
                end
            end
        endmodule
    )";
    const std::string first = run_capture(src);
    CHECK(first == run_capture(src));
    CHECK(first.find('\n') != std::string::npos);
}

// Every value of a call comes from the generator of the object it was called on (LRM 18.14.3),
// the contained objects included. Here the child holding x is a different object in each call, so
// the values of x agree only if the parent's generator, which both calls seed alike, gives them.
TEST_CASE("a constrained contained object takes its values from the generator of the called object") {
    CHECK(run_capture(R"(
        module t;
          class C; rand bit [31:0] x; constraint c { x[0] == 0; } endclass
          class P; rand C c; endclass
          initial begin
            P p; C a, b; bit [31:0] v1, v2;
            p = new; a = new; b = new;
            a.srandom(1); b.srandom(2);
            p.srandom(9); p.c = a; void'(p.randomize()); v1 = a.x;
            p.srandom(9); p.c = b; void'(p.randomize()); v2 = b.x;
            $display("%0d", v1 == v2);
          end
        endmodule
    )") == "1\n");
}

// The solve of a constrained contained object leaves that object's generator as it was: its
// state is the parent's call's to draw from, so a second call seeded alike gives the same values.
TEST_CASE("a solve leaves the generator of a contained object as it was") {
    CHECK(run_capture(R"(
        module t;
          class C; rand bit [31:0] x; rand bit [31:0] u; constraint c { x < 32'hf0000000; } endclass
          class P; rand C c; rand bit [7:0] y; function new; c = new; endfunction endclass
          initial begin
            P a; string before_s, after_s; bit [31:0] x1, u1;
            a = new;
            a.srandom(7); before_s = a.c.get_randstate(); void'(a.randomize()); after_s = a.c.get_randstate();
            x1 = a.c.x; u1 = a.c.u;
            $display("child state kept: %0d", before_s == after_s);
            a.srandom(7); void'(a.randomize());
            $display("same seed, same values: %0d", a.c.x == x1 && a.c.u == u1);
          end
        endmodule
    )") == "child state kept: 1\nsame seed, same values: 1\n");
}

// std::randomize uses the generator of the process (LRM 18.12), so the state of the object it
// names is unchanged by a solve.
TEST_CASE("std::randomize of a constrained object leaves the object's generator as it was") {
    CHECK(run_capture(R"(
        module t;
          class C; rand bit [31:0] x; constraint c { x < 32'hf0000000; } endclass
          initial begin
            C a; string s; int r;
            a = new; s = a.get_randstate();
            r = std::randomize(a);
            $display("%0d %0d", r, s == a.get_randstate());
          end
        endmodule
    )") == "1 1\n");
}

// -- std::randomize with class handles (LRM 18.12) ----------------------------

// An element of an unpacked array is an argument (LRM 6.24.3, 18.12; LRM_NOTES
// 162). Its index is that of the call, also when a hook changes the variable that gave it,
// and an element of a static array leaves the array's other elements to the object.
TEST_CASE("std::randomize selects an element argument at the call") {
    constexpr std::string_view src = R"(
        module m;
            int i;
            bit [63:0] a [2];
            class C;
                static rand bit [63:0] s [3];
                function void pre_randomize(); i = 1; endfunction
            endclass
            initial begin
                automatic C c = new();
                void'(std::randomize(i, a[i])); // the i of the call, without a handle too
                $display("%0d %0d", a[0] != 0, a[1] != 0);
                a = '{0, 0};
                i = 0;
                void'(std::randomize(a[i], c));
                $display("%0d %0d", a[0] != 0, a[1] != 0);
                C::s = '{0, 0, 0};
                void'(std::randomize(C::s[0], c));
                $display("%0d %0d %0d", C::s[0] != 0, C::s[1] != 0, C::s[2] != 0);
                i = 2;
                C::s = '{0, 0, 0};
                void'(std::randomize(C::s[i], c));
                $display("%0d %0d %0d", C::s[0] != 0, C::s[1] != 0, C::s[2] != 0);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 0\n1 0\n1 1 1\n1 1 1\n");
}

// Clotho accepts a property reached through a handle, which 18.12 does not provide for
// (docs/LRM_NOTES.md, note 162). Only that property changes, and no hook runs.
TEST_CASE("std::randomize takes a property through a handle") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                bit [63:0] addr, other = 5;
                function void pre_randomize(); other = 6; endfunction
            endclass
            initial begin
                automatic C c = new();
                automatic int ok = std::randomize(c.addr);
                $display("%0d %0d %0d", ok, c.addr != 0, c.other);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1 5\n");
}

// The index of an argument can make a call of its own, which is separate from the
// one it is an argument of.
TEST_CASE("std::randomize inside an argument of std::randomize") {
    constexpr std::string_view src = R"(
        module m;
            class C; rand bit [63:0] v; endclass
            C h, inner;
            bit g;
            bit [63:0] a [2];
            initial begin
                h = new();
                inner = new();
                for (int k = 0; k < 3; k++) begin
                    a = '{0, 0};
                    h.v = 0;
                    inner.v = 0;
                    void'(std::randomize(a[std::randomize(g, inner)], h));
                    $display("%0d %0d %0d %0d", a[0] != 0, a[1] != 0, h.v != 0, inner.v != 0);
                end
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 1 1 1\n0 1 1 1\n0 1 1 1\n");
}

// -- Constraint blocks: what the solver evaluates --------------------------------

// A nonrandom part of a constraint is evaluated as an expression is: an operand or arm that
// is not selected is not evaluated, so its index out of range is no error.
TEST_CASE("an unselected operand inside a nonrandom part of a constraint does not fault") {
    CHECK(run_capture(R"(
        module m;
            class C;
                rand bit x, y;
                bit a[2] = '{1, 1};
                int k = 5;
                constraint c { x == (k < 2 && a[k]); y == (k < 2 ? a[k] : 1'b1); }
            endclass
            initial begin
                automatic C o = new();
                $display("%0d %0d %0d", o.randomize(), o.x, o.y);
            end
        endmodule
    )") == "1 0 1\n");
}

#if !defined(_WIN32)
// What Clotho says when a constraint cannot be evaluated (LRM 18.5.12): the block and the
// source line of the item. A call without a solution says nothing.
TEST_CASE("an invalid constraint is reported with its block and item") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class D;
                rand bit [3:0] x;
                constraint none { x == 1; x == 2; }
            endclass
            class C;
                rand bit [3:0] x;
                bit [3:0] n = 0;
                constraint bad { x != 0;
                                 x % n == 0; }
            endclass
            initial begin
                automatic D d = new();
                automatic C c = new();
                $display("%0d", d.randomize());
                $display("%0d", c.randomize());
            end
        endmodule
    )");
    CHECK(run.out == "0\n0\n");
    CHECK(run.err.find("block 'bad' of class C cannot be evaluated") != std::string::npos);
    CHECK(run.err.find("x % n == 0;") != std::string::npos);
    CHECK(run.err.find("block 'none'") == std::string::npos);
}

// A null handle that a false side of `||` does not discard is an evaluation error of its block
// (LRM 18.5.12): the call returns 0, and the report names the block and the item.
TEST_CASE("a null handle that a false side of || does not discard is reported with its block") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class H;
                int v = 1;
            endclass
            class C;
                rand bit [3:0] y;
                H h;
                bit t = 0;
                constraint guard { (h.v == 1) || t; }
            endclass
            initial begin
                automatic C c = new();
                c.y = 7;
                $display("%0d %0d", c.randomize(), c.y);
            end
        endmodule
    )");
    CHECK(run.out == "0 7\n");
    CHECK(run.err.find("block 'guard' of class C cannot be evaluated") != std::string::npos);
    CHECK(run.err.find("(h.v == 1) || t;") != std::string::npos);
}
#endif

// An x or z operand that a state expression reads, or a zero divisor in it, is an evaluation error
// whatever operators or casts lie over it: only `&&`, `||`, `->` and an unselected arm of `?:`
// discard an error (LRM 18.3, 18.5.12, 11.3.5). Each call below leaves y at 7 unless it is solved.
TEST_CASE("an x or a zero divisor inside a state expression is an evaluation error") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class Cast;
                rand bit [3:0] y;
                int n = 0;
                constraint c { y == int'(10 / n); }
            endclass
            class Logic;
                rand bit [3:0] y;
                logic [3:0] l = 4'bxx01;
                constraint c { y == int'(l); }
            endclass
            class Count;
                rand bit [3:0] y, z;
                logic [3:0] l = 4'bxx01;
                constraint c { y == $countones(l) + z * 0; }
            endclass
            class Mask;
                rand bit [3:0] y;
                logic [3:0] l = 4'bxx01;
                constraint c { (l & 4'b0011) == 1; y == 1; }
            endclass
            class StateDiv;
                rand bit [3:0] y;
                int k = 5, z = 0;
                constraint c { int'(k / z) == 0; y == 3; }
            endclass
            class StateCast;
                rand bit [3:0] y;
                logic [3:0] s;
                constraint c { int'(s) == 0; y == 3; }
            endclass
            class StateMask;
                rand bit [3:0] y;
                logic [3:0] s;
                constraint c { (s & 4'h0) == 0; y == 3; }
            endclass
            class Wide;
                rand bit [3:0] y;
                bit [79:0] w = 0;
                constraint c { (10 / w) != 2; y == 3; }
            endclass
            class Masked;
                rand bit [3:0] y;
                int n = 0;
                constraint c { (n == 0) || (int'(10 / n) == 1); y == 3; }
            endclass
            class MaskedOr;
                rand bit [3:0] y;
                bit s = 0;
                logic [3:0] l = 4'bxx01;
                constraint c { (!s || int'(l) == 1); y == 3; }
            endclass
            class MaskedAnd;
                rand bit [3:0] y;
                bit s = 0;
                logic [3:0] l = 4'bxx01;
                constraint c { (s && int'(l) == 1) == 0; y == 3; }
            endclass
            class UnmaskedAnd;
                rand bit [3:0] y;
                bit s = 1;
                logic [3:0] l = 4'bxx01;
                constraint c { (s && int'(l) == 1) == 0; y == 3; }
            endclass
            class WideBits;
                rand bit [3:0] y;
                logic [79:0] w = {1'bx, 69'd0, 10'd5};
                constraint c { y == int'(w[3:0]); }
            endclass
            class WideX;
                rand bit [3:0] y;
                logic [79:0] w = {1'bx, 69'd0, 10'd5};
                constraint c { y == int'(w); }
            endclass
            class WideDiv;
                rand bit [3:0] y;
                bit [79:0] w = 80'd5;
                constraint c { (10 / w) == 2; y == 3; }
            endclass
            initial begin
                automatic Cast c1 = new; automatic Logic c2 = new; automatic Count c3 = new;
                automatic Mask c4 = new; automatic StateDiv c5 = new; automatic StateCast c6 = new;
                automatic StateMask c7 = new; automatic Wide c8 = new; automatic Masked c9 = new;
                automatic MaskedOr c10 = new; automatic MaskedAnd c11 = new;
                automatic UnmaskedAnd c12 = new; automatic WideBits c13 = new; automatic WideDiv c14 = new;
                automatic WideX c15 = new;
                c1.y = 7; $display("cast %0d %0d", c1.randomize(), c1.y);
                c2.y = 7; $display("logic %0d %0d", c2.randomize(), c2.y);
                c3.y = 7; $display("count %0d %0d", c3.randomize(), c3.y);
                c4.y = 7; $display("mask %0d %0d", c4.randomize(), c4.y);
                c5.y = 7; $display("state div %0d %0d", c5.randomize(), c5.y);
                c6.y = 7; $display("state cast %0d %0d", c6.randomize(), c6.y);
                c7.y = 7; $display("state mask %0d %0d", c7.randomize(), c7.y);
                c8.w = 0; c8.y = 7; $display("wide div %0d %0d", c8.randomize(), c8.y);
                c9.y = 7; $display("masked or-left %0d %0d", c9.randomize(), c9.y);
                c10.y = 7; $display("masked or %0d %0d", c10.randomize(), c10.y);
                c11.y = 7; $display("masked and %0d %0d", c11.randomize(), c11.y);
                c12.y = 7; $display("unmasked and %0d %0d", c12.randomize(), c12.y);
                c13.y = 7; $display("wide bits %0d %0d", c13.randomize(), c13.y);
                c14.y = 7; $display("wide divisor %0d %0d", c14.randomize(), c14.y);
                c15.y = 7; $display("wide x %0d %0d", c15.randomize(), c15.y);
            end
        endmodule
    )");
    CHECK(run.out == "cast 0 7\n"
                     "logic 0 7\n"
                     "count 0 7\n"
                     "mask 0 7\n"
                     "state div 0 7\n"
                     "state cast 0 7\n"
                     "state mask 0 7\n"
                     "wide div 0 7\n"
                     "masked or-left 1 3\n"
                     "masked or 1 3\n"
                     "masked and 1 3\n"
                     "unmasked and 0 7\n"
                     "wide bits 1 5\n"
                     "wide divisor 1 3\n"
                     "wide x 0 7\n");
}

// $bits and the array query functions do not read the value of their operand (LRM 20.6.2, 20.7), so
// a constraint may name a random variable in one: its width, size or dimensions are constants. A
// state operand with x bits is not read either, so no x is an error there.
TEST_CASE("a query of an operand does not read its value in a constraint") {
    CHECK(run_capture(R"(
        module m;
            class Bits;
                rand bit [7:0] x;
                constraint c { x < $bits(x); }
            endclass
            class Size;
                rand bit [7:0] x;
                rand bit [3:0] a[2];
                constraint c { x < $size(a); }
            endclass
            class Dims;
                rand bit [7:0] x;
                rand bit [3:0] a[2];
                constraint c { x == $unpacked_dimensions(a); }
            endclass
            class StateBits;
                rand bit [3:0] y;
                logic [3:0] w;
                constraint c { y == $bits(w); }
            endclass
            initial begin
                automatic Bits b = new;
                automatic Size s = new;
                automatic Dims d = new;
                automatic StateBits t = new;
                automatic int ok;
                ok = b.randomize();
                $display("bits %0d %0d", ok, b.x < 8);
                ok = s.randomize();
                $display("size %0d %0d", ok, s.x < 2);
                ok = d.randomize();
                $display("dims %0d %0d", ok, d.x);
                ok = t.randomize();
                $display("state bits %0d %0d", ok, t.y);
            end
        endmodule
    )") == "bits 1 1\nsize 1 1\ndims 1 1\nstate bits 1 4\n");
}

// The error of a state read fails the call even where the other alternative could hold, and the
// variable keeps its value.
TEST_CASE("a null handle read beside a random alternative fails the call and keeps the variable") {
    CHECK(run_capture(R"(
        module t;
          class V; bit v; endclass
          class C; rand int y; V h; constraint k { (h.v == 1) || (y == 3); } endclass
          class D; rand int y; V h; constraint k { !((h.v == 1) && (y == 3)); } endclass
          initial begin
            C c = new; D d = new; int r;
            c.y = 7; r = c.randomize(); $display("%0d %0d", r, c.y);
            d.y = 7; r = d.randomize(); $display("%0d %0d", r, d.y);
          end
        endmodule
    )") == "0 7\n0 7\n");
}

TEST_CASE("an out-of-range index beside a random alternative fails the call and keeps the variable") {
    CHECK(run_capture(R"(
        module t;
          class C; rand int y; bit a[4]; int k; constraint q { (a[k] == 1) || (y == 3); } endclass
          initial begin
            C c = new; int r;
            c.y = 7; c.k = 9; r = c.randomize(); $display("%0d %0d", r, c.y);
          end
        endmodule
    )") == "0 7\n");
}

TEST_CASE("a byte with a signed range is solved within it") {
    CHECK(run_capture(R"(
        module t;
          class C; rand byte x; constraint k { x > -5; x < -1; } endclass
          initial begin
            C c = new; bit [3:0] seen; int r;
            for (int i = 0; i < 300; i++) begin
              r = c.randomize();
              if (r) seen[c.x + 4] = 1;
            end
            $display("%b", seen);
          end
        endmodule
    )") == "0111\n");
}

// `x;` is `x != 0` and `!x;` is `x == 0`.
TEST_CASE("a variable alone as a constraint is nonzero, and its negation is zero") {
    CHECK(run_capture(R"(
        module t;
          class C; rand bit [1:0] x; constraint k { x; } endclass
          class D; rand bit [1:0] x; constraint k { !x; } endclass
          initial begin
            C c = new; D d = new; bit [3:0] seen; int r;
            for (int i = 0; i < 200; i++) begin
              r = c.randomize();
              if (r) seen[c.x] = 1;
            end
            $display("%b", seen);
            r = d.randomize(); $display("%0d %0d", r, d.x);
          end
        endmodule
    )") == "1110\n1 0\n");
}

// A shift by the width or more gives zero, so the 4-bit result is 0 for n >= 4.
TEST_CASE("a shift by the width or more is zero in a constraint") {
    CHECK(run_capture(R"(
        module t;
          class C; rand bit [2:0] n; rand bit [3:0] d; constraint k { d == 4'd1 << n; } endclass
          initial begin
            C c = new; int bad = 0; int r;
            for (int i = 0; i < 400; i++) begin
              r = c.randomize();
              if (r != 1 || c.d != (4'd1 << c.n)) bad++;
            end
            $display("bad %0d", bad);
          end
        endmodule
    )") == "bad 0\n");
}

// A rand variable of a base class, held by a contained handle, is solved under the constraint of
// its derived class.
TEST_CASE("a derived class's constraint on a base variable applies through a contained handle") {
    CHECK(run_capture(R"(
        module t;
          class Base; rand bit [7:0] x; endclass
          class Derived extends Base; constraint k { x == 200; } endclass
          class Outer; rand Base b; endclass
          initial begin
            Outer o = new; Derived d = new; int r;
            o.b = d; r = o.randomize(); $display("%0d %0d", r, d.x);
          end
        endmodule
    )") == "1 200\n");
}

// randc cycles through its values while the constraint is satisfiable; a call the constraint
// refuses keeps the cycle's value.
TEST_CASE("a randc variable under a constraint cycles its values and keeps them when refused") {
    CHECK(run_capture(R"(
        module t;
          class C; randc bit [1:0] c; rand bit [3:0] x; int lim; constraint k { x == lim; } endclass
          initial begin
            C o = new; bit [3:0] seen; int r; int ok = 1;
            o.lim = 5;
            for (int i = 0; i < 4; i++) begin
              r = o.randomize();
              if (r != 1) ok = 0;
              seen[o.c] = 1;
            end
            $display("%0d %b", ok, seen);
            o.lim = 99; r = o.randomize(); $display("%0d", r);
          end
        endmodule
    )") == "1 1111\n0\n");
}

// A static constraint and its prototype must agree on `static`.
TEST_CASE("a static constraint whose prototype is not static is an error at its declaration") {
    const LowerResult r = lower_text(R"(
        class C;
          rand int v;
          extern constraint c;
        endclass
        static constraint C::c { v == 2; }
        module top; endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find("mismatch of 'static'") != std::string::npos, r.diagnostic_text());
}

TEST_CASE("a static constraint that overrides a non-static pure one is an error") {
    const LowerResult r = lower_text(R"(
        virtual class C;
          rand int v;
          pure constraint c;
        endclass
        class D extends C;
          static constraint c { v == 6; }
        endclass
        module top; endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find("mismatch of 'static'") != std::string::npos, r.diagnostic_text());
}

// An input reads only the arm its condition chooses: an x in the other arm is not an error.
TEST_CASE("a constraint input reads only the arm its condition chooses") {
    CHECK(run_capture(R"(
        module m;
          class C; rand int y; int s; logic [3:0] w; constraint k { y == (s ? 1 : w); } endclass
          initial begin
            C c = new; int r;
            c.s = 1; c.w = 4'bxxxx; r = c.randomize(); $display("%0d %0d", r, c.y);
            c.s = 0; c.y = 9; r = c.randomize(); $display("%0d %0d", r, c.y);
          end
        endmodule
    )") == "1 1\n0 9\n");
}

// A select tests only the bits it reads: an x bit outside the selected one is not an error.
TEST_CASE("a bit select of a constraint input tests only the bit it reads") {
    CHECK(run_capture(R"(
        module m;
          class C; rand int y; logic [3:0] v; constraint k { y == v[3]; } endclass
          class D; rand int y; logic [3:0] v; constraint k { y == v[3]; } endclass
          initial begin
            C c = new; D d = new; int r;
            c.v = 4'b0xx1; r = c.randomize(); $display("%0d %0d", r, c.y);
            d.v = 4'bx001; d.y = 9; r = d.randomize(); $display("%0d %0d", r, d.y);
          end
        endmodule
    )") == "1 0\n0 9\n");
}

// A divisor that is zero makes the input unknown, so the call fails.
TEST_CASE("a divisor of zero in a constraint input fails the call") {
    CHECK(run_capture(R"(
        module m;
          class C; rand int y; int d; constraint k { y == 8 / d; } endclass
          class E; rand int y; int d; constraint k { y == 8 % d; } endclass
          initial begin
            C c = new; E e = new; int r;
            c.d = 0; c.y = 9; r = c.randomize(); $display("%0d %0d", r, c.y);
            c.d = 2; r = c.randomize(); $display("%0d %0d", r, c.y);
            e.d = 0; e.y = 9; r = e.randomize(); $display("%0d %0d", r, e.y);
          end
        endmodule
    )") == "0 9\n1 4\n0 9\n");
}

// A constant with an x bit fails a call that reads it. A query of it reads no value.
TEST_CASE("a constant with an x bit fails a call that reads it, but not a query of it") {
    CHECK(run_capture(R"(
        module m;
          localparam logic [3:0] P = 4'bx;
          class C; rand int y; constraint k { y == P; } endclass
          class D; rand int y; constraint k { y == $countones(P); } endclass
          class E; rand int y; constraint k { y == $bits(P); } endclass
          initial begin
            C c = new; D d = new; E e = new; int r;
            c.y = 9; r = c.randomize(); $display("%0d %0d", r, c.y);
            d.y = 9; r = d.randomize(); $display("%0d %0d", r, d.y);
            e.y = 9; r = e.randomize(); $display("%0d %0d", r, e.y);
          end
        endmodule
    )") == "0 9\n0 9\n1 4\n");
}

// A compare of whole aggregates reads each element, and only scalar reads are tested for x, so a
// compare with a 4-state element is refused. A two-state compare is not.
TEST_CASE("a comparison of whole arrays with 4-state elements is refused in a constraint") {
    const LowerResult refused = lower_text(R"(
        class C; rand bit y; logic a[2] = '{1'bx, 1'b1}; logic b[2] = '{1'b1, 1'b0};
          constraint c { !(a == b); } endclass
        module top; C c = new; endmodule
    )");
    CHECK_FALSE(refused.ok);
    CHECK_MESSAGE(refused.diagnostic_text().find("whole arrays or structs with 4-state members") != std::string::npos,
                  refused.diagnostic_text());
    const LowerResult two_state = lower_text(R"(
        class C; rand bit y; bit a[2] = '{1'b1, 1'b1}; bit b[2] = '{1'b1, 1'b0};
          constraint c { !(a == b); } endclass
        module top; C c = new; endmodule
    )");
    CHECK(two_state.ok);
}

// A chain of additions is one sum for the solver: a budget over eight variables is solved on each
// call, and never ends the run at the solver's limit (the nested sums of a chain did).
TEST_CASE("a chain of additions over eight variables is solved on every call") {
    CHECK(run_capture(R"(
        module t;
          class C;
            rand bit [15:0] a, b, c, d, e, f, g, h;
            constraint k { 32'(a) + b + c + d + e + f + g + h <= 65535; }
          endclass
          initial begin
            automatic C o = new;
            int ok = 0;
            repeat (1000) begin
              if (o.randomize() == 1 && 32'(o.a) + o.b + o.c + o.d + o.e + o.f + o.g + o.h <= 65535) ok++;
            end
            $display("%0d", ok);
          end
        endmodule
    )") == "1000\n");
}

// The solutions of a constraint are chosen uniformly (LRM 18.5.9): with `!s || d == 0` there are 5
// legal combinations, so s == 1 has probability 1/5. Choosing s first, then d, would give 1/2.
TEST_CASE("the solutions of a constraint are chosen uniformly, not variable by variable") {
    CHECK(run_capture(R"(
        module t;
          class C;
            rand bit s;
            rand bit [1:0] d;
            constraint k { !s || d == 0; }
          endclass
          initial begin
            automatic C c = new;
            int ones = 0;
            repeat (5000) begin
              void'(c.randomize());
              ones += c.s;
            end
            $display("%0d", ones > 800 && ones < 1200);
          end
        endmodule
    )") == "1\n");
}

// The constraints of a contained object are solved with those of its container (LRM 18.4, 18.5.8).
// An inner constraint that cannot hold fails the call, and then no variable of either object changes.
TEST_CASE("the constraints of a contained object are solved with its container's") {
    CHECK(run_capture(R"(
        module t;
          class Inner;
            rand bit [7:0] v;
            int lim;
            constraint k { v == lim; }
          endclass
          class Outer;
            rand Inner i;
            rand bit [7:0] x;
            constraint k { x == 5; }
          endclass
          initial begin
            automatic Outer o = new;
            automatic int ok;
            o.i = new;
            o.i.lim = 200;
            ok = o.randomize();
            $display("%0d %0d %0d", ok, o.i.v, o.x);
            o.i.lim = 300;
            o.x = 77;
            o.i.v = 9;
            ok = o.randomize();
            $display("%0d %0d %0d", ok, o.i.v, o.x);
          end
        endmodule
    )") == "1 200 5\n0 9 77\n");
}

// An x in a state variable that a constraint reads is an evaluation error (LRM 18.3, 18.5.12): the
// call returns 0 and leaves the random variable as it was, with a report.
TEST_CASE("an x state variable that a constraint reads is an evaluation error") {
    const test::DesignRun run = test::run_design_captured(R"(
        module t;
          class C;
            rand bit [3:0] a;
            logic [3:0] s;
            constraint k { a == s; }
          endclass
          initial begin
            automatic C c = new;
            automatic int ok;
            c.s = 4'bxxxx;
            c.a = 7;
            ok = c.randomize();
            $display("%0d %0d", ok, c.a);
          end
        endmodule
    )");
    CHECK(run.out == "0 7\n");
    CHECK(!run.err.empty());
}

// Signed division truncates toward zero, and `>>>` keeps the sign (LRM 11.4.3, 11.4.10): the
// solutions of `s / 4'sd2 == -4'sd1` are -3 and -2, and those of `(s >>> 1) == -4'sd1` are -2 and -1.
TEST_CASE("signed division and arithmetic shift over random operands") {
    CHECK(run_capture(R"(
        module t;
          class D;
            rand bit signed [3:0] s;
            constraint k { s / 4'sd2 == -4'sd1; }
          endclass
          class S;
            rand bit signed [3:0] s;
            constraint k { (s >>> 1) == -4'sd1; }
          endclass
          initial begin
            automatic D d = new;
            automatic S t = new;
            bit seen_d[16];
            bit seen_s[16];
            repeat (300) begin
              void'(d.randomize());
              seen_d[d.s & 4'hf] = 1;
              void'(t.randomize());
              seen_s[t.s & 4'hf] = 1;
            end
            $write("div:");
            foreach (seen_d[i]) if (seen_d[i]) $write(" %0d", i);
            $write("\nshift:");
            foreach (seen_s[i]) if (seen_s[i]) $write(" %0d", i);
            $write("\n");
          end
        endmodule
    )") == "div: 13 14\nshift: 14 15\n");
}

// randomize with arguments makes only the variables it names random (LRM 18.11): y is state, so a
// constraint on it holds for the value y has. With y = 2, x takes 0 and 1 and no larger value.
TEST_CASE("randomize with an argument makes only the variables it names random") {
    CHECK(run_capture(R"(
        module t;
          class C;
            rand bit [2:0] x, y;
            constraint k { x < y; }
            function int go();
              return randomize(x);
            endfunction
          endclass
          initial begin
            automatic C c = new;
            bit seen[8];
            automatic int ok;
            c.y = 2;
            repeat (1000) begin
              ok = c.go();
              seen[c.x] = 1;
            end
            $display("%0d %0d %0d %0d", seen[0], seen[1], seen[2] || seen[3], c.y);
          end
        endmodule
    )") == "1 1 0 2\n");
}

// A static constraint, an extern static one and a pure static one, each overridden by a static block
// (LRM 18.5.10), each fix the variable of an object of its class.
TEST_CASE("legal static constraints fix the value of their variable") {
    CHECK(run_capture(R"(
        module t;
          class S1;
            rand bit [3:0] v;
            static constraint k { v == 5; }
          endclass
          class S2;
            rand bit [3:0] v;
            extern static constraint k;
          endclass
          static constraint S2::k { v == 6; }
          virtual class P;
            rand bit [3:0] v;
            pure static constraint k;
          endclass
          class Q extends P;
            static constraint k { v == 7; }
          endclass
          initial begin
            automatic S1 a = new;
            automatic S2 b = new;
            automatic Q q = new;
            automatic int r;
            r = a.randomize();
            $display("s1 %0d %0d", r, a.v);
            r = b.randomize();
            $display("s2 %0d %0d", r, b.v);
            r = q.randomize();
            $display("pure %0d %0d", r, q.v);
          end
        endmodule
    )") == "s1 1 5\ns2 1 6\npure 1 7\n");
}

// An unsupported constraint of a base class is refused when a derived class is built, although
// only the derived class is constructed (LRM 18.5.1).
TEST_CASE("an unsupported constraint of a base class is refused when only a derived class is built") {
    const std::string err = reject(R"(module m;
        class B;
          rand bit [3:0] x;
          constraint k { soft x == 1; }
        endclass
        class D extends B;
        endclass
        initial begin
          automatic D d = new();
        end
    endmodule
    )");
    CHECK(err.find("soft constraints are not supported") != std::string::npos);
}

// An x in a parameter is a 4-state value in a constraint, which is an evaluation error (LRM 18.3,
// 18.5.12): the call returns 0, the variable keeps its value, and the error is reported.
TEST_CASE("an x parameter in a constraint is an evaluation error") {
    const test::DesignRun run = test::run_design_captured(R"(
        module t;
            localparam logic [3:0] P = 4'bx;
            class C;
                rand bit [3:0] a;
                constraint k { a == P; }
            endclass
            C c;
            int ok;
            initial begin
                c = new;
                ok = c.randomize();
                $display("returned %0d, a=%0d", ok, c.a);
            end
        endmodule
    )");
    CHECK(run.out == "returned 0, a=0\n");
    CHECK(!run.err.empty());
}

// An enum whose named constants all hold x or z has no value to give a random variable (LRM 18.3,
// 18.4.2): randomize leaves it alone, and a constraint reads it as a state value. The x that
// `v == A` reads follows from state alone, so only a state term can discard it (LRM 18.5.12).
TEST_CASE("an enum with no 2-state constant is left alone by randomize and read as state") {
    CHECK(run_capture(R"(
        module m;
            typedef enum logic [1:0] {A = 2'bxx} e;
            class Plain;
                rand e v;
                rand bit [1:0] w;
            endclass
            class Masked;
                rand e v;
                rand bit [1:0] w;
                bit s = 0;
                constraint c { w == 3; (!s || v == A); }
            endclass
            class Mixed;
                rand e v;
                rand bit [1:0] w;
                constraint c { w == 3 || v == A; }
            endclass
            class Unmasked;
                rand e v;
                constraint c { v == A; }
            endclass
            class Equal;
                rand e v;
                rand bit [1:0] w;
                constraint c { w == v; }
            endclass
            class Randc;
                randc e r;
            endclass
            initial begin
                automatic Plain p = new;
                automatic Masked r = new;
                automatic Mixed m = new;
                automatic Unmasked u = new;
                automatic Equal q = new;
                automatic Randc c = new;
                automatic int ok;
                ok = p.randomize();
                $display("plain %0d", ok);
                ok = r.randomize();
                $display("masked %0d %0d", ok, r.w);
                m.w = 0;
                ok = m.randomize();
                $display("mixed %0d %0d", ok, m.w);
                ok = u.randomize();
                $display("unmasked %0d", ok);
                ok = q.randomize();
                $display("equal %0d", ok);
                ok = c.randomize();
                $display("randc %0d", ok);
            end
        endmodule
    )") == "plain 1\nmasked 1 3\nmixed 0 0\nunmasked 0\nequal 0\nrandc 1\n");
}

// Clotho's choice (the LRM does not say): a division by a random zero that a connective
// masks excludes nothing (LRM 11.4.7, 11.4.11), and other combinations are solutions.
TEST_CASE("a division by a random zero that a connective masks excludes nothing") {
    CHECK(run_capture(R"(
        module t;
          class P;
            rand bit [1:0] a, b;

            function void show(string name);
              bit seen[4][4];
              repeat (1000) if (this.randomize() == 1) seen[a][b] = 1;
              $write("%s:", name);
              foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
              $write("\n");
            endfunction
          endclass

          class And extends P;
            constraint c { !(b != 0 && a / b == 1); }
          endclass

          class Or extends P;
            constraint c { b == 0 || a / b == 1; }
          endclass

          class Conditional extends P;
            constraint c { b == 0 ? a == 3 : a / b == 1; }
          endclass

          And n;
          Or o;
          Conditional q;

          initial begin
            n = new;
            o = new;
            q = new;
            n.show("&&");
            o.show("||");
            q.show("?:");
          end
        endmodule
    )") == "&&: 00 01 02 03 10 12 13 20 21 23 30 31\n||: 00 10 11 20 22 30 32 33\n?:: 11 22 30 32 33\n");
}

// The same choice: !E is an error, so b is never 0.
TEST_CASE("negation does not turn an evaluation error into a solution") {
    CHECK(run_capture(R"(
        module t;
          class C;
            rand bit [1:0] a, b;
            constraint c { !(a / b == 0); }
          endclass

          C c;
          bit seen[4][4];
          bit failed;

          initial begin
            c = new;
            repeat (1000) begin
              if (c.randomize() != 1) failed = 1;
              seen[c.a][c.b] = 1;
            end
            $display("failed: %0d", failed);
            $write("ab:");
            foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
            $write("\n");
          end
        endmodule
    )") == "failed: 0\nab: 11 21 22 31 32 33\n");
}

// The same choice, of a remainder (LRM 11.4.3).
TEST_CASE("a remainder by a random zero is not a solution and does not fail the call") {
    CHECK(run_capture(R"(
        module t;
          class C;
            rand bit [1:0] a, b;
            constraint c { a % b == a; }
          endclass

          C c;
          bit seen[4][4];
          bit failed;

          initial begin
            c = new;
            repeat (1000) begin
              if (c.randomize() != 1) failed = 1;
              seen[c.a][c.b] = 1;
            end
            $display("failed: %0d", failed);
            $write("ab:");
            foreach (seen[i, j]) if (seen[i][j]) $write(" %0d%0d", i, j);
            $write("\n");
          end
        endmodule
    )") == "failed: 0\nab: 01 02 03 12 13 23\n");
}

// A constraint input that faults leaves the attempt it is computed in, not the randomize() call:
// the call goes on in its session, which a fault must not end (attempt in backend/Sanitizers.cpp).
TEST_CASE("a fault in a constraint input leaves its attempt, and the randomize call goes on") {
    CHECK(run_capture(R"(
        module t;
          class C;
            rand bit x, y;
            bit a[2] = '{1, 1};
            int k = 5;
            constraint c { x == (k < 2 && a[k]); y == (k < 2 ? a[k] : 1'b1); }
            function int go(); return randomize(x, y); endfunction
          endclass

          initial begin
            automatic C o = new();
            repeat (3) $display("%0d %0d %0d", o.go(), o.x, o.y);
          end
        endmodule
    )") == "1 0 1\n1 0 1\n1 0 1\n");
}

// `this.x` in a constraint is the object's own variable, in a block of the class or of a base
// class, where `this` is the object the block constrains.
TEST_CASE("this.x in a constraint is the object's own variable") {
    CHECK(run_capture(R"(
        module t;
          class B;
            rand bit [3:0] x;
            constraint lo { this.x < 5; }
          endclass

          class D extends B;
            rand bit [3:0] y;
            int s = 3;
            constraint k { this.y == this.x + 1; this.y != s; }
          endclass

          D d;
          bit failed;
          bit seen[16];

          initial begin
            d = new;
            repeat (300) begin
              if (d.randomize() != 1 || d.x >= 5 || d.y != d.x + 1 || d.y == 3) failed = 1;
              seen[d.x] = 1;
            end
            $display("failed: %0d", failed);
            $write("seen:");
            foreach (seen[i]) if (seen[i]) $write(" %0d", i);
            $write("\n");
          end
        endmodule
    )") == "failed: 0\nseen: 0 1 3 4\n");
}

// The bit-vector functions over random variables are solved as LRM 20.9 gives their values.
TEST_CASE("$countones, $onehot and $onehot0 of random variables are solved") {
    CHECK(run_capture(R"(
        module t;
          class A;
            rand bit [3:0] v;
            constraint c { $countones(v) == 2; }
          endclass

          class B;
            rand bit [3:0] o;
            constraint c { $onehot(o); }
          endclass

          class Z;
            rand bit [2:0] z;
            constraint c { $onehot0(z); }
          endclass

          A a;
          B b;
          Z z;
          bit failed;
          bit sa[16], sb[16], sz[16];

          initial begin
            a = new; b = new; z = new;
            repeat (300) begin
              if (a.randomize() != 1 || $countones(a.v) != 2) failed = 1;
              if (b.randomize() != 1 || !$onehot(b.o)) failed = 1;
              if (z.randomize() != 1 || !$onehot0(z.z)) failed = 1;
              sa[a.v] = 1; sb[b.o] = 1; sz[z.z] = 1;
            end
            $display("failed: %0d", failed);
            $write("A:"); foreach (sa[i]) if (sa[i]) $write(" %0d", i); $write("\n");
            $write("B:"); foreach (sb[i]) if (sb[i]) $write(" %0d", i); $write("\n");
            $write("Z:"); foreach (sz[i]) if (sz[i]) $write(" %0d", i); $write("\n");
          end
        endmodule
    )") == "failed: 0\nA: 3 5 6 9 10 12\nB: 1 2 4 8\nZ: 0 1 2 4\n");
}

// -- 7. The refusal surface --------------------------------------------------

// Each construct that the solver does not support is a compile error at its own line,
// whether or not the class is randomized, so that no constraint is dropped silently
// (PRINCIPLES.md).
TEST_CASE("unsupported constraint forms are compile errors at their line") {
    const auto refused = [](std::string_view item, std::string_view message) {
        const std::string err =
          reject(std::string("module m;\n"
                             "  class N; rand int v; endclass\n"
                             "  class C;\n"
                             "    rand bit [3:0] x, y; rand N h; int q[$]; randc bit [1:0] r;\n"
                             "    rand bit [3:0] a[2]; static rand bit [3:0] s; rand bit [64:0] w; int st[2]; bit kk; string str;\n"
                             "    constraint k { ") +
                 std::string(item) +
                 " }\n    function bit f(); return 1; endfunction\n  endclass\n"
                 "  initial begin automatic C c = new(); end\nendmodule\n");
        CAPTURE(item);
        CHECK(err.find(message) != std::string::npos);
        CHECK(err.find(":6:") != std::string::npos);
    };
    refused("soft x == 1;", "soft constraints are not supported");
    refused("x dist {1 := 1, 2 := 2};", "dist constraints are not supported");
    refused("solve x before y; x < y;", "solve ... before is not supported");
    refused("disable soft x;", "disable soft is not supported");
    refused("x inside {1, 2};", "inside in a constraint is not supported");
    refused("x -> y == 1;", "-> constraints are not supported");
    refused("if (x == 1) y == 2;", "if and else constraints are not supported");
    refused("foreach (a[i]) a[i] < 4;", "foreach constraints are not supported");
    refused("unique { x, y };", "unique constraints are not supported");
    refused("x == (y ** 2);", "** in a constraint is not supported");
    refused("x == f();", "a function call in a constraint is not supported");
    refused("$clog2(x) == 2;", "a function call in a constraint is not supported");
    refused("$isunknown(x) == 0;", "a function call in a constraint is not supported");
    refused("$countbits(x, 1'b1) == 2;", "a function call in a constraint is not supported");
    refused("x == st[kk ? 0 : 1];", "this expression is not supported in a constraint");
    refused("str == \"ab\";", "'string' type is not valid in a constraint expression");
    refused("r < 3;", "a randc variable in a constraint is not supported");
    refused("s < 3;", "a static rand variable in a constraint is not supported");
    refused("h.v == x;", "a constraint that reads a rand variable through a handle is not supported");
    refused("a[0] == 1;", "a random array in a constraint is not supported");
    refused("x == a[y];", "a random index in a constraint is not supported");
    refused("x[y] == 1;", "a random index in a constraint is not supported");
    refused("w == 1;", "a constraint over a vector wider than 64 bits is not supported");

    CHECK(reject(R"(
        module m;
            class C;
                rand bit [3:0] x;
            endclass
            initial begin automatic C c = new(); void'(c.randomize() with { x > 4; }); end
        endmodule
    )")
            .find("inline constraints on randomize() are not supported") != std::string::npos);

    CHECK(reject(R"(
        module m;
            class C;
                rand bit [3:0] x;
            endclass
            initial begin automatic C c = new(); c.constraint_mode(0); end
        endmodule
    )")
            .find("constraint_mode is not supported") != std::string::npos);
}

// LRM 18.6.1 and 18.6.3: a randomize() call assigns the variables, also when a
// declaration initializer makes it, so what only the call reaches (a static rand
// variable, a static a hook uses) is initialized before it and not after.
TEST_CASE("statics that only randomize() reaches are initialized ahead of an initializer that calls it") {
    constexpr std::string_view src = R"(
        package p;
            class P;
                static int lim = 10;
                int got;
                function void pre_randomize(); got = lim; lim++; endfunction
            endclass
            function automatic int f(); P c = new; void'(c.randomize()); return c.got; endfunction
            int v = f();
        endpackage
        module m;
            class C;
                static rand bit [3:0] x = 7;
                static int log[$] = '{1, 2};
                int got;
                function void post_randomize();
                    static int calls = 10;
                    log.push_back(3);
                    got = calls++;
                endfunction
            endclass
            int drawn;
            function automatic int g();
                C c = new;
                void'(c.randomize());
                drawn = C::x;
                return c.got;
            endfunction
            int v = g();
            initial $display("%0d %0d %0d %0d %0d", p::v, p::P::lim, v, C::log.size(), drawn == C::x);
        endmodule
    )";
    CHECK(run_capture(src) == "10 11 10 3 1\n");
}

// A constraint block is bound the way a method body is, so it may reference a property
// declared later in the class (LRM 8.6, 18.5).
TEST_CASE("a constraint block may reference a property declared later in the class") {
    CHECK(run_capture(R"(
        module m;
            class C;
                constraint q { x > 14; }
                rand bit [3:0] x;
            endclass
            initial begin
                automatic C c = new();
                $display("%0d %0d", c.randomize(), c.x);
            end
        endmodule
    )") == "1 15\n");
}

// LRM 11.4.11, Table 11-2, A.8.3, A.1.10: the second operand of `?:` is a full
// expression, so it accepts `->` even inside a constraint, while a trailing `->`
// after the third operand stays with the constraint parser (or binds looser than
// `?:` outside a constraint).
TEST_CASE("-> inside the second operand of ?: in a constraint (LRM 11.4.11)") {
    using namespace slang::syntax;

    auto parse_constraint_item = [](std::string_view item) {
        std::string src = "class C; rand bit [1:0] a, b, c, d, e, f; constraint k { ";
        src += item;
        src += " } endclass\nmodule t; endmodule\n";
        auto tree = SyntaxTree::fromText(src);
        INFO(src);
        REQUIRE(tree->diagnostics().empty());
        const auto& unit = tree->root().as<CompilationUnitSyntax>();
        REQUIRE(unit.members.size() == 2);
        const auto& cls = unit.members[0]->as<ClassDeclarationSyntax>();
        const auto& con = cls.items.back()->as<ConstraintDeclarationSyntax>();
        REQUIRE(con.block->items.size() == 1);
        return std::pair{ std::move(tree), con.block->items[0] };
    };

    SUBCASE("second operand holds ->") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 -> c==1 : d==1;");
        REQUIRE((item->kind == SyntaxKind::ExpressionConstraint));
        const auto& cond = item->as<ExpressionConstraintSyntax>().expr->as<ConditionalExpressionSyntax>();
        CHECK((cond.left->kind == SyntaxKind::LogicalImplicationExpression));
        CHECK((cond.right->kind == SyntaxKind::EqualityExpression));
    }

    SUBCASE("nested ?: in second operand holds ->") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 ? c==1 -> d==1 : e==1 : f==1;");
        REQUIRE((item->kind == SyntaxKind::ExpressionConstraint));
        const auto& outer = item->as<ExpressionConstraintSyntax>().expr->as<ConditionalExpressionSyntax>();
        REQUIRE((outer.left->kind == SyntaxKind::ConditionalExpression));
        const auto& inner = outer.left->as<ConditionalExpressionSyntax>();
        CHECK((inner.left->kind == SyntaxKind::LogicalImplicationExpression));
        CHECK((inner.right->kind == SyntaxKind::EqualityExpression));
        CHECK((outer.right->kind == SyntaxKind::EqualityExpression));
    }

    SUBCASE("nested ?: in second operand followed by ->") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 ? c==1 : d==1 -> e==1 : f==1;");
        REQUIRE((item->kind == SyntaxKind::ExpressionConstraint));
        const auto& outer = item->as<ExpressionConstraintSyntax>().expr->as<ConditionalExpressionSyntax>();
        REQUIRE((outer.left->kind == SyntaxKind::LogicalImplicationExpression));
        CHECK((outer.left->as<BinaryExpressionSyntax>().left->kind == SyntaxKind::ConditionalExpression));
        CHECK((outer.right->kind == SyntaxKind::EqualityExpression));
    }

    SUBCASE("-> outside ?: stays an implication constraint") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 : c==1 -> d==1;");
        REQUIRE((item->kind == SyntaxKind::ImplicationConstraint));
        const auto& imp = item->as<ImplicationConstraintSyntax>();
        CHECK((imp.left->kind == SyntaxKind::ConditionalExpression));
        CHECK((imp.constraints->kind == SyntaxKind::ExpressionConstraint));
    }

    SUBCASE("nested ?: in third operand holds -> in its second operand") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 : c==1 ? d==1 -> e==1 : f==1;");
        REQUIRE((item->kind == SyntaxKind::ExpressionConstraint));
        const auto& outer = item->as<ExpressionConstraintSyntax>().expr->as<ConditionalExpressionSyntax>();
        REQUIRE((outer.right->kind == SyntaxKind::ConditionalExpression));
        const auto& inner = outer.right->as<ConditionalExpressionSyntax>();
        CHECK((inner.left->kind == SyntaxKind::LogicalImplicationExpression));
        CHECK((inner.right->kind == SyntaxKind::EqualityExpression));
    }

    SUBCASE("nested ?: in third operand followed by -> stays an implication constraint") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 : c==1 ? d==1 : e==1 -> f==1;");
        REQUIRE((item->kind == SyntaxKind::ImplicationConstraint));
        const auto& imp = item->as<ImplicationConstraintSyntax>();
        REQUIRE((imp.left->kind == SyntaxKind::ConditionalExpression));
        CHECK((imp.left->as<ConditionalExpressionSyntax>().right->kind == SyntaxKind::ConditionalExpression));
    }

    SUBCASE("-> in second operand and outside ?:") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 -> c==1 : d==1 -> e==1;");
        REQUIRE((item->kind == SyntaxKind::ImplicationConstraint));
        const auto& imp = item->as<ImplicationConstraintSyntax>();
        REQUIRE((imp.left->kind == SyntaxKind::ConditionalExpression));
        CHECK((imp.left->as<ConditionalExpressionSyntax>().left->kind == SyntaxKind::LogicalImplicationExpression));
    }

    SUBCASE("?: with -> inside an implication constraint body") {
        auto [tree, item] = parse_constraint_item("a==1 -> b==1 ? c==1 -> d==1 : e==1;");
        REQUIRE((item->kind == SyntaxKind::ImplicationConstraint));
        const auto& rhs = item->as<ImplicationConstraintSyntax>().constraints->as<ExpressionConstraintSyntax>();
        REQUIRE((rhs.expr->kind == SyntaxKind::ConditionalExpression));
        CHECK((rhs.expr->as<ConditionalExpressionSyntax>().left->kind == SyntaxKind::LogicalImplicationExpression));
    }

    SUBCASE("same expression in an if with an event trigger statement") {
        constexpr std::string_view src  = R"(
            module t;
                event e;
                bit a, b, c, d;
                initial begin
                    if (a == 1 ? b == 1 -> c == 1 : d == 1)
                        -> e;
                end
            endmodule
        )";
        auto                       tree = SyntaxTree::fromText(src);
        REQUIRE(tree->diagnostics().empty());
        const auto& mod  = tree->root().as<ModuleDeclarationSyntax>();
        const auto& init = mod.members[2]->as<ProceduralBlockSyntax>();
        const auto& seq  = init.statement->as<BlockStatementSyntax>();
        const auto& stmt = seq.items[0]->as<ConditionalStatementSyntax>();
        const auto& pred = stmt.predicate->conditions[0]->as<ConditionalPatternSyntax>();
        REQUIRE((pred.expr->kind == SyntaxKind::ConditionalExpression));
        CHECK((pred.expr->as<ConditionalExpressionSyntax>().left->kind == SyntaxKind::LogicalImplicationExpression));
        CHECK((stmt.statement->kind == SyntaxKind::BlockingEventTriggerStatement));
    }

    SUBCASE("<-> in second operand still parses") {
        auto [tree, item] = parse_constraint_item("a==1 ? b==1 <-> c==1 : d==1;");
        REQUIRE((item->kind == SyntaxKind::ExpressionConstraint));
        const auto& cond = item->as<ExpressionConstraintSyntax>().expr->as<ConditionalExpressionSyntax>();
        CHECK((cond.left->kind == SyntaxKind::LogicalEquivalenceExpression));
    }
}

// A rand property of a type step 1 cannot draw (LRM 18.3 / 18.4), one case per kind,
// is refused at the property, naming the property and its type.
TEST_CASE("rand properties of an undrawable type are refused at the property") {
    const char* const decls[] = {
        "rand real r;", "rand int q[];", "rand int q[$];", "rand int q[string];", "rand struct { int a; } s;",
    };
    for (const char* decl : decls) {
        CAPTURE(decl);
        const std::string err = reject(std::string("module m;\n  class C;\n    ") + decl +
                                       "\n  endclass\n  initial begin automatic C c = new(); end\nendmodule\n");
        CHECK(err.find("rand property") != std::string::npos);
        CHECK(err.find("is not supported") != std::string::npos);
        CHECK(err.find(":3:") != std::string::npos);
    }
}

// A class with an unsupported constraint first reached from a class method built only for
// the method table (here `A.f`, virtual) is refused by the stub rule, not by an error: the
// method compiles to a warning and dies at run time if called. Pins today's behaviour until
// the stub rule is removed (#147).
TEST_CASE("a refused constraint reached inside a stubbed method is a warning and a run-time fatal") {
    const LowerResult r = lower_text(R"(
        module m;
            class C;
                rand bit [3:0] x;
                constraint k { soft x > 4; }
            endclass
            class A;
                virtual function void f();
                    C c = new();
                    void'(c.randomize());
                endfunction
            endclass
            initial begin automatic A a = new(); end
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    CHECK(r.diagnostic_text().find("soft constraints are not supported") != std::string::npos);
}

// The remaining legal-but-unimplemented rand surface, each loud and each carrying
// a TODO at its guard.
TEST_CASE("unimplemented rand forms are refused, each by its own message") {
    CHECK(reject(R"(
        module m;
            class C;
                randc bit [15:0] x;
            endclass
            initial begin automatic C c = new(); void'(c.randomize()); end
        endmodule
    )")
            .find("randc wider than 8 bits is not supported") != std::string::npos);
}

// LRM 18.13.4 / 18.13.5 on an object: a state captured and restored replays the same
// draws, an object seeded alike draws alike, and the string is the 64 hex digits the
// process form gives. Also through a base handle to a derived class. Oracle: the LRM
// contract (the string's format is implementation-defined); iverilog 13 has no classes
// with randomize.
TEST_CASE("object randstate round-trips") {
    constexpr std::string_view src = R"(
        module m;
            class C; rand bit [31:0] v; endclass
            class D extends C; rand bit [7:0] w; endclass
            initial begin
                C c = new();
                C b;
                D d = new();
                string s, t;
                bit [31:0] x, y, z;
                s = c.get_randstate();
                void'(c.randomize()); x = c.v;
                c.set_randstate(s);
                void'(c.randomize()); y = c.v;
                b = d;
                t = b.get_randstate();
                void'(b.randomize()); z = d.v;
                b.set_randstate(t);
                void'(b.randomize());
                $display("%0d %0d %0d", s.len(), x == y, z == d.v);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "64 1 1\n");
}

// An object owns a generator iff its class can be the receiver of randomize, srandom,
// get_randstate or set_randstate (docs/LRM_NOTES.md note 63), rand property or not. So the
// pair works on a class with no rand member, srandom seeds it reproducibly, and it works
// through a base handle to a derived object. Oracle: LRM 18.13.3-18.13.5, 18.14.
TEST_CASE("object randstate and srandom on a class with no rand property") {
    constexpr std::string_view src = R"(
        module m;
            class B; int x; endclass
            class D extends B; int y; endclass
            initial begin
                B b = new();
                D d = new();
                B h;
                string s, t, u, v;
                b.srandom(5); s = b.get_randstate();
                b.srandom(9); t = b.get_randstate();
                b.srandom(5); u = b.get_randstate();
                b.set_randstate(t); v = b.get_randstate();
                h = d;
                h.srandom(3); s = h.get_randstate();
                d.srandom(7); d.srandom(3); t = d.get_randstate();
                h.srandom(4); h.set_randstate(t);
                $display("%0d %0d %0d %0d", u.len(), v == b.get_randstate(), s == t, h.get_randstate() == t);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "64 1 1 1\n");
}

// A class nothing calls randomize / srandom / get_randstate / set_randstate on keeps no
// generator and draws nothing from the creating thread at `new`; one that is used that way
// draws exactly one value (docs/design/constrained-randomization.md section 9.1).
TEST_CASE("only a class used for randomization draws from the creating thread at new") {
    constexpr std::string_view src = R"(
        module m;
            class Free; int x; endclass
            class Used; int x; endclass
            initial begin
                Free f;
                Used u;
                int a, b, c, r;
                r = $urandom(11); a = $urandom;
                r = $urandom(11); f = new(); b = $urandom;
                r = $urandom(11); u = new(); u.srandom(1); c = $urandom;
                $display("%0d %0d", a == b, a == c);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 0\n");
}

// LRM 18.8: the nonvoid query form of rand_mode() only accepts singular variables.
TEST_CASE("rand_mode() query rejects non-singular variables (LRM 18.8)") {
    const LowerResult arr = lower_text(R"(
        class C; rand bit [3:0] a [2]; endclass
        module top;
            C p = new;
            initial $display("%0d", p.a.rand_mode());
        endmodule
    )");
    CHECK_FALSE(arr.ok);
    CHECK_MESSAGE(arr.diagnostic_text().find("singular") != std::string::npos, arr.diagnostic_text());
    CHECK_MESSAGE(arr.diagnostic_text().find("unsupported-construct") == std::string::npos, arr.diagnostic_text());

    const LowerResult sarr = lower_text(R"(
        class C; static rand bit [3:0] a [2]; endclass
        module top;
            initial $display("%0d", C::a.rand_mode());
        endmodule
    )");
    CHECK_FALSE(sarr.ok);
    CHECK_MESSAGE(sarr.diagnostic_text().find("singular") != std::string::npos, sarr.diagnostic_text());

    CHECK(run_capture(R"(
        class C;
            rand bit [3:0] a [2];
            rand bit [3:0] x;
        endclass
        module top;
            C p = new;
            initial begin
                p.a.rand_mode(0);
                p.x.rand_mode(0);
                $display("%0d", p.x.rand_mode());
            end
        endmodule
    )") == "0\n");
}
