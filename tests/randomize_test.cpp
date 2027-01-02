#include <doctest/doctest.h>

#include <fmt/format.h>

#include <cstdio>
#include <format>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "Capture.h"
#include "Lower.h"
#include "Refusal.h"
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

// A name that may be an argument is random, save in a top-level constraint where a random
// variable is refused, as in an index: it is state there (docs/lrm/995.md). Each refused
// constraint takes another translation, and the others are unchanged by it.
TEST_CASE("std::randomize reads a possible argument as state where a random one is refused") {
    CHECK(run_capture(R"(
        module t;
          int a[3] = '{0, 1, 2}, b[3] = '{7, 8, 9}, ok;
          initial begin
            ok = std::randomize(a[0]) with {
              foreach (a[i]) if (i == 1) b[a[i]] == 8;
              foreach (a[i]) if (i == 2) b[a[i]] == 9;
              foreach (a[i]) if (i == 2) b[a[i]] > 0;
              foreach (a[i]) if (i == 2) b[a[i]] < 100;
              foreach (a[i]) if (i == 0) a[i] == 4;
            };
            $display("%0d %0d", ok, a[0]);
            a = '{0, 1, 2};
            ok = std::randomize(a[0]) with {
              foreach (a[i]) if (i == 1) b[a[i]] == a[0] - 2;
              a[0] < 100;
            };
            $display("%0d %0d", ok, a[0]);
          end
        endmodule
    )") == "1 4\n1 10\n");
}

// An argument that only names which may be it mention, and turn out not to be it, is drawn
// as one that no constraint mentions.
TEST_CASE("std::randomize draws an argument that no name turns out to be") {
    CHECK(run_capture(R"(
        module t;
          int a[2], k, ok, drawn;
          initial begin
            repeat (8) begin
              a = '{7, 7};
              ok = std::randomize(a[0], a[1]) with { a[k] == 3; };
              drawn += ok == 1 && a[0] == 3 && a[1] != 7;
            end
            $display("%0d", drawn);
          end
        endmodule
    )") == "8\n");
}

// 18.12, 18.4: an argument is a variable, or a whole element or member of one. None of these forms
// is reported. Two members of a union are arguments of one call unless the same variable, members and
// constant indices lead to it: an index that is not a constant is not compared, however it is written.
TEST_CASE("std::randomize takes elements and members of variables without a diagnostic") {
    const LowerResult r = lower_text(R"(
        package k; int v; endpackage
        module m;
            typedef struct { int f; int a[2]; } s_t;
            typedef union { int a; int b; } u_t;
            typedef union packed { int a; int b; } p_t;
            class B; int x; endclass
            class C extends B;
                static int y;
                static s_t ss;
                static u_t sus[2];
                static int sj;
                u_t us[2];
                int z, j;
                function int f(); return std::randomize(this.z, super.x, this.y); endfunction
                function int g(); return std::randomize(us[j].a, us[this.j].b); endfunction
            endclass
            s_t s;
            u_t u, w, us[2], uu[2][2];
            p_t p;
            int d[] = new [2], q[$] = '{ 1, 2 }, as[string], i, j;
            C h = new, hs[2], none;
            function int next(); return i++; endfunction
            initial begin
                void'(std::randomize(s.f, s.a[1], u.b, w.a, us[0].b, us[1].a));
                void'(std::randomize(us[i].b, us[j].a, p, d[0], q[1], as["a"], h, hs[0]));
                void'(std::randomize(us[next()].a, us[next()].b));
                void'(std::randomize(us[i++].a, us[i++].b));
                void'(std::randomize(us[$urandom_range(1)].a, us[$urandom_range(1)].b));
                void'(std::randomize(k::v, C::y));
                void'(std::randomize(h.y, none.ss.f, hs[1].ss.a[0]));
                void'(std::randomize(C::sus[0].a, h.sus[1].b));
                void'(std::randomize(us[i].a, us[i].b));
                void'(std::randomize(us[i + 1].a, us[i + 1].b));
                void'(std::randomize(us[m.i].a, us[i].b));
                void'(std::randomize(C::sus[C::sj].a, C::sus[h.sj].b));
                void'(std::randomize(uu[1][i].a, uu[1][i].b, uu[0][1].a, uu[1][1].b));
            end
        endmodule
    )");
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    // The design also has variables that are never read, which are reported.
    CHECK_MESSAGE(
      std::ranges::none_of(r.diagnostics,
                           [](const Diagnostic& d) { return d.message.find("randomize") != std::string::npos; }),
      r.diagnostic_text());
}

// Two arguments within one member of a union are legal (18.12, 6.24.3). Lowering supports no union
// with a structure in it, so only the absence of a diagnostic about the arguments is checked.
TEST_CASE("std::randomize takes two members of one structure in a union") {
    const LowerResult r = lower_text(R"(
        module m;
            union { struct { int f; int g; } s; int b; } u;
            initial void'(std::randomize(u.s.f, u.s.g));
        endmodule
    )");
    CHECK_MESSAGE(r.diagnostic_text().find("std::randomize") == std::string::npos, r.diagnostic_text());
}

// Each line of the block is one call that 18.12 or 18.4 makes an error.
TEST_CASE("std::randomize refuses what is not a variable of the scope or a member or element of one") {
    constexpr std::string_view          head  = R"(
        interface I; int v; struct { int f; } s; endinterface
        module m;
            typedef union { int a; int b; } u_t;
            class C;
                int x; int a[2]; C h; struct { int f; } s;
                u_t u;
                static u_t sus[2];
            endclass
            C h = new;
            I vi();
            virtual I vif = vi;
            u_t u, us[2], uu[2][2], ud[], um[string];
            struct { u_t u; } s;
            union packed { int a; int b; } p;
            int a[2], i;
            initial begin
)";
    const std::vector<std::string_view> calls = {
        "std::randomize(h.a[0])",
        "std::randomize(h.s.f)",
        "std::randomize(vif.s.f)",
        "std::randomize(vi.v)",
        "std::randomize(m.i)",
        "std::randomize(p.a)",
        "std::randomize(a[1][0])",
        "std::randomize(a[0][3:0])",
        "std::randomize(a[0:1])",
        "std::randomize(us[1].a, us[0 + 1].b)",
        "std::randomize(ud[1].a, ud[0 + 1].b)",
        "std::randomize(um[\"a\"].a, um[\"a\"].b)",
        "std::randomize(us[1'b1].a, us[1].b)",
        "std::randomize(uu[1][0].a, uu[1'b1][2'd0].b)",
        "std::randomize(C::sus[1].a, h.sus[1].b)",
        "std::randomize(s.u.a, i, s.u.b)",
    };
    std::string src(head);
    for (const std::string_view call : calls) {
        src += std::format("void'({});\n", call);
    }
    src += "end\nendmodule\n";
    const LowerResult r = lower_text(src);
    CHECK(!r.ok);
    const auto first = static_cast<uint32_t>(std::ranges::count(head, '\n')) + 1;
    for (size_t i = 0; i < calls.size(); i++) {
        CAPTURE(calls[i]);
        CHECK_MESSAGE(std::ranges::count_if(r.diagnostics,
                                            [&](const Diagnostic& d) {
                                                return d.message.find("randomize a local variable and assign it") !=
                                                         std::string::npos &&
                                                       r.sources->resolve(d.span.start).line == first + i;
                                            }) == 1,
                      r.diagnostic_text());
    }
}

// `this.u` is the property `u` (18.12), so these are two members of one union.
TEST_CASE("std::randomize refuses two members of a union property named with and without this") {
    const LowerResult r = lower_text(R"(
        module m;
            typedef union { int a; int b; } u_t;
            class C;
                u_t u;
                function int f(); return std::randomize(this.u.a, u.b); endfunction
            endclass
            C h = new;
            initial void'(h.f());
        endmodule
    )");
    CHECK(!r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find("randomize a local variable and assign it") != std::string::npos,
                  r.diagnostic_text());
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

// The bounds of a member of a set compare in their own types, so constant ones can be wider than the solver's
// vectors, and state ones as wide as these, beside a member that reads a random variable.
TEST_CASE("a range of a set whose value is not random is one term of any width") {
    CHECK(run_capture(R"(
        module m;
            localparam bit [99:0] P = 8, LO = 7, HI = 9;
            class C;
                rand bit x;
                constraint c { (P inside {[LO:HI]}) -> x == 1; }
            endclass
            class D;
                bit [63:0] w, lo = 64'h8000_0000_0000_0007, hi = 64'h8000_0000_0000_0009;
                rand bit [63:0] x;
                constraint c { w inside {[lo:hi], x}; x != 0; }
            endclass
            initial begin
                automatic C c = new;
                automatic D d = new;
                $display("%0d %0d", c.randomize(), c.x);
                d.w = 64'h8000_0000_0000_0008;
                $display("%0d %0d", d.randomize(), d.x != d.w);
                d.w = 100;
                $display("%0d %0d", d.randomize(), d.x);
            end
        endmodule
    )") == "1 1\n1 1\n1 100\n");
}

#if !defined(_WIN32)
TEST_CASE("an invalid constraint of std::randomize is reported as of the call") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            bit [3:0] x;
            logic [3:0] u;
            initial $display("%0d", std::randomize(x) with { x == u; });
        endmodule
    )");
    CHECK(run.out == "0\n");
    CHECK(run.err.find("block 'with' of std::randomize() cannot be evaluated") != std::string::npos);
}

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

// A cast of a stream is an integral expression (LRM 11.4.14, 18.3). The last block of three bits is
// a short one.
TEST_CASE("a cast of a stream in a constraint") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                rand bit [15:0] a, b;
                rand bit [7:0] v;
                bit [15:0] state = 16'h1234;
                constraint c { b == 16'(shortint'({<<8{a}})); a == state; byte'({<<3{v}}) == 8'h55; }
            endclass
            initial begin
                automatic C c = new();
                $display("%0d %h %b", c.randomize(), c.b, c.v);
            end
        endmodule
    )");
    CHECK(run.out == "1 3412 01101010\n");
}

// The iteration that a report names is counted from the start of the loop's run, so an inner
// foreach counts from 0 again in each iteration of the outer one.
TEST_CASE("an evaluation error in a nested foreach reports the iteration of the inner loop") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                rand int x;
                int q[$] = '{1, 2};
                int r[$] = '{1, 0};
                constraint c { foreach (q[i]) foreach (r[j]) (i == 1) -> x == 5 / r[j]; }
            endclass
            initial begin
                automatic C c = new();
                $display("%0d", c.randomize());
            end
        endmodule
    )");
    CHECK(run.out == "0\n");
    CHECK(run.err.find("block 'c' of class C cannot be evaluated in iteration 1 of its foreach") != std::string::npos);
}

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

// A compare of whole aggregates reads each element, and only scalar reads are tested for x, so a
// compare with a 4-state element is refused. A two-state compare is not.
TEST_CASE("a comparison of whole arrays with 4-state elements is refused in a constraint") {
    const LowerResult refused = lower_text(R"(
        class C; rand bit y; logic a[2] = '{1'bx, 1'b1}; logic b[2] = '{1'b1, 1'b0};
          constraint c { !(a == b); } endclass
        module top; C c = new; endmodule
    )");
    const Diagnostic& d =
      clotho::test::check_error(refused, ErrorReason::Unsupported, "whole arrays or structs with 4-state members");
    CHECK(d.code == "E0417");
    const LowerResult two_state = lower_text(R"(
        class C; rand bit y; bit a[2] = '{1'b1, 1'b1}; bit b[2] = '{1'b1, 1'b0};
          constraint c { !(a == b); } endclass
        module top; C c = new; endmodule
    )");
    CHECK(two_state.ok);
}

// A constraint over a vector wider than 64 bits is refused. The sum of two 64-bit operands compared
// with a 65-bit constant is such a constraint, though its solutions exist (2^64).
TEST_CASE("a constraint over a vector wider than 64 bits is refused") {
    const LowerResult refused = lower_text(R"(
        class C; rand bit [63:0] a, b; constraint k { a + b == 65'h1_0000_0000_0000_0000; } endclass
        module top; C c = new; endmodule
    )");
    const Diagnostic& d =
      clotho::test::check_error(refused, ErrorReason::Unsupported, "a constraint over a vector wider than 64 bits");
    CHECK(d.code == "E0416");
}

// A compare of whole dynamic arrays or queues is refused like one of fixed arrays when an element has a
// 4-state value: each element is read, and a read of x is an evaluation error (LRM 18.3).
TEST_CASE("a comparison of dynamic arrays and queues with 4-state elements is refused in a constraint") {
    const LowerResult dyn = lower_text(R"(
        class C; rand bit y; logic a[] = '{1'bx, 1'b1}; logic b[] = '{1'b1, 1'b0};
          constraint c { a != b; } endclass
        module top; C c = new; endmodule
    )");
    const Diagnostic& dyn_error =
      clotho::test::check_error(dyn, ErrorReason::Unsupported, "whole arrays or structs with 4-state members");
    CHECK(dyn_error.code == "E0417");
    const LowerResult queue = lower_text(R"(
        class C; rand bit y; logic q1[$] = '{1'bx}; logic q2[$] = '{1'b1};
          constraint c { q1 != q2; } endclass
        module top; C c = new; endmodule
    )");
    const Diagnostic& queue_error =
      clotho::test::check_error(queue, ErrorReason::Unsupported, "whole arrays or structs with 4-state members");
    CHECK(queue_error.code == "E0417");
    const LowerResult fixed_elements = lower_text(R"(
        class C; rand bit y; logic q1[$][2]; logic q2[$][2];
          constraint c { q1 == q2; } endclass
        module top; C c = new; endmodule
    )");
    CHECK_FALSE(fixed_elements.ok);
    const LowerResult two_state = lower_text(R"(
        class C; rand bit y; bit q1[$] = '{1'b1}; bit q2[$] = '{1'b1};
          constraint c { q1 == q2; } endclass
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

// An unsupported constraint of a base class is refused when a derived class is built, although
// only the derived class is constructed (LRM 18.5.1).
TEST_CASE("an unsupported constraint of a base class is refused when only a derived class is built") {
    const LowerResult r = lower_text(R"(module m;
        class B;
          rand bit [3:0] x;
          function bit [3:0] f(); return 1; endfunction
          constraint k { x == f(); }
        endclass
        class D extends B;
        endclass
        initial begin
          automatic D d = new();
        end
    endmodule
    )");
    const Diagnostic& d =
      clotho::test::check_error(r, ErrorReason::Unsupported, "a function call in a constraint is not supported");
    CHECK(d.code == "E0407");
}

// A virtual method that calls randomize() reaches the class's randomization body through the
// call, so the body is built inside the method's lowering. A refusal in the class's constraint
// is an error at the constraint: the method does not become a run-time fatal stub, and the
// body is not left without code.
TEST_CASE("an unsupported constraint is an error at the constraint when a virtual method calls randomize()") {
    const LowerResult r = lower_text(R"(module t;
  class P; rand bit [7:0] s, t; constraint c { solve s before t; } endclass
  class B; virtual function int f(); return 0; endfunction endclass
  class M extends B; P d; virtual function int f(); return d.randomize(); endfunction endclass
  M m = new;
  initial $display("hi");
endmodule
)");
    const Diagnostic& d =
      clotho::test::check_error(r, ErrorReason::Unsupported, "solve ... before is not supported");
    CHECK(d.code == "E0405");
    CHECK(d.rendered.find(":2:") != std::string::npos);
    CHECK(r.diagnostic_text().find("fatal stub") == std::string::npos);
}

// Two virtual methods that call randomize() of one class reach its body once, so the refusal is
// reported once, at the constraint.
TEST_CASE("an unsupported constraint is reported once when two virtual methods call randomize()") {
    const LowerResult r = lower_text(R"(module t;
  class P; rand bit [7:0] s, t; constraint c { solve s before t; } endclass
  class B;
    virtual function int f(); return 0; endfunction
    virtual function int g(); return 0; endfunction
  endclass
  class M extends B;
    P d;
    virtual function int f(); return d.randomize(); endfunction
    virtual function int g(); return d.randomize(); endfunction
  endclass
  M m = new;
  initial $display("hi");
endmodule
)");
    clotho::test::check_error(r, ErrorReason::Unsupported, "solve ... before is not supported");
    CHECK(std::ranges::count_if(r.diagnostics, [](const Diagnostic& d) {
              return d.message.find("solve ... before is not supported") != std::string::npos;
          }) == 1);
}

// A refused constraint that a derived class inherits is reported once, not once per class that
// inherits it: each class lowers the base's constraint, and each lowering records the refusal.
TEST_CASE("an unsupported constraint of a base class is reported once across its derived classes") {
    const LowerResult r = lower_text(R"(module t;
  class P; rand bit [7:0] s; function bit [7:0] f(); return 1; endfunction constraint c { s == f(); } endclass
  class D1 extends P; endclass
  class D2 extends P; endclass
  class D3 extends P; endclass
  D1 d1 = new; D2 d2 = new; D3 d3 = new;
  initial begin void'(d1.randomize()); void'(d2.randomize()); void'(d3.randomize()); end
endmodule
)");
    clotho::test::check_error(r, ErrorReason::Unsupported, "a function call in a constraint is not supported");
    CHECK(std::ranges::count_if(r.diagnostics, [](const Diagnostic& d) {
              return d.message.find("a function call in a constraint is not supported") != std::string::npos;
          }) == 1);
}

// The same refused constraint of a package class, reached from two tops, is reported once.
TEST_CASE("an unsupported constraint of a package class is reported once across two tops") {
    const LowerResult r = lower_text(R"(package k;
  class P; rand bit [7:0] s, t; constraint c { solve s before t; } endclass
  class M; P d; virtual function int f(); return d.randomize(); endfunction endclass
endpackage
module t1; k::M m = new; initial $display("a"); endmodule
module t2; k::M m = new; initial $display("b"); endmodule
)");
    clotho::test::check_error(r, ErrorReason::Unsupported, "solve ... before is not supported");
    CHECK(std::ranges::count_if(r.diagnostics, [](const Diagnostic& d) {
              return d.message.find("solve ... before is not supported") != std::string::npos;
          }) == 1);
}

// Refusals of different constraints, each in its own class, are all reported: the dedupe is by place.
TEST_CASE("refusals of different constraints in different classes are each reported once") {
    const LowerResult r = lower_text(R"(module t;
  class P; rand bit [7:0] s; function bit [7:0] f(); return 1; endfunction constraint c { s == f(); } endclass
  class Q; rand bit [7:0] s, t; constraint c { solve s before t; } endclass
  class D extends P; endclass
  class E extends Q; endclass
  D d = new; E e = new;
  initial begin void'(d.randomize()); void'(e.randomize()); end
endmodule
)");
    for (const std::string_view needle : { std::string_view{ "a function call in a constraint is not supported" },
                                           std::string_view{ "solve ... before is not supported" } }) {
        CAPTURE(needle);
        clotho::test::check_error(r, ErrorReason::Unsupported, needle);
        CHECK(std::ranges::count_if(
                r.diagnostics, [&](const Diagnostic& d) { return d.message.find(needle) != std::string::npos; }) == 1);
    }
}

// Two refused constraint blocks of one class are each reported at their own block.
TEST_CASE("refusals of two constraint blocks of one class are each reported once") {
    const LowerResult r = lower_text(R"(module t;
  class P; rand bit [7:0] s, t;
    function bit [7:0] f(); return 1; endfunction
    constraint a { s == f(); }
    constraint b { solve s before t; }
  endclass
  class D extends P; endclass
  D d = new;
  initial void'(d.randomize());
endmodule
)");
    for (const std::string_view needle : { std::string_view{ "a function call in a constraint is not supported" },
                                           std::string_view{ "solve ... before is not supported" } }) {
        CAPTURE(needle);
        clotho::test::check_error(r, ErrorReason::Unsupported, needle);
        CHECK(std::ranges::count_if(
                r.diagnostics, [&](const Diagnostic& d) { return d.message.find(needle) != std::string::npos; }) == 1);
    }
}

// A constraint the solver supports is unchanged by a virtual method calling randomize() of its class.
TEST_CASE("a supported constraint is solved for a virtual method that calls randomize()") {
    CHECK(run_capture(R"(module t;
  class P; rand bit [7:0] s; constraint c { s < 4; } endclass
  class B; virtual function int f(); return 0; endfunction endclass
  class M extends B;
    P d = new;
    virtual function int f(); return d.randomize(); endfunction
  endclass
  M m = new;
  initial begin
    int ok = m.f();
    $display("%0d %0d", ok, m.d.s < 4);
  end
endmodule
)") == "1 1\n");
}

// A query of a type reads no value (LRM 20.6.2), so `$bits` of a random variable in a foreach
// body does not make it a variable of the constraint, however wide it is.
TEST_CASE("a query operand in a foreach body reads no random variable") {
    CHECK(run_capture(R"(module t;
  class C; rand bit [99:0] w; rand bit [7:0] x; int q[$] = {1, 2};
    constraint c { foreach (q[i]) x != $bits(w) + q[i]; x > 100; x < 104; }
  endclass
  C c = new;
  initial begin
    int ok = c.randomize();
    $display("%0d %0d", ok, c.x);
  end
endmodule
)") == "1 103\n");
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

// -- 7. The refusal surface --------------------------------------------------

TEST_CASE("a cast in a constraint of an object without random variables is state (docs/lrm/1004.md)") {
    CHECK(run_capture(R"(
        module t;
            class S; static rand bit [7:0] r; byte a = 7; endclass
            class C; S s = new; rand int n; constraint k { n == byte'(s); } endclass
            C c = new;
            initial begin automatic int ok = c.randomize(); $display("%0d %0d", ok, c.n); end
        endmodule
    )") == "1 7\n");
}

TEST_CASE("a constraint over the bits of its own object is refused (docs/lrm/1004.md)") {
    const LowerResult r = lower_text(R"(
        module m;
            class C; rand bit [7:0] a; constraint k { $countones(this) == 3; } endclass
            initial begin automatic C c = new(); void'(c.randomize()); end
        endmodule
    )");
    CHECK(clotho::test::check_error(r, ErrorReason::Unsupported, "the bits of an object").code == "E0409");
}

// Each construct that the solver does not support is a compile error at its own line,
// whether or not the class is randomized, so that no constraint is dropped silently.
// An index with such a call is not shown to be the receiver's, so the name is state, which a
// constraint reads without calling a function.
TEST_CASE("a name with a function call in an index is state, where the call is refused") {
    for (const char* item : { "x == local::a[f()].y", "local::a[f()].q.size() == 2",
                              "foreach (local::a[f()].q[i]) local::a[f()].q[i] == 1" }) {
        const std::string design = std::string(R"(
            class C; rand bit [7:0] x, y; rand bit [7:0] q[$]; endclass
            module m;
                C a[2];
                function int f(); return 0; endfunction
                initial void'(a[f()].randomize() with { )") +
                                   item + "; }); endmodule";
        CHECK(reject(design.c_str()).find("a function call in a constraint is not supported") != std::string::npos);
    }
}

// Legal code whatever the two names refer to; what it does where they are one object is not
// defined, so only that it compiles is checked.
TEST_CASE("an index that is not shown to be the receiver's is accepted") {
    CHECK(lower_text(R"(
        class C; rand bit [7:0] x; endclass
        class H;
            int k;
            C a[2];
            function void run();
                void'(a[this.k].randomize() with { local::a[k + 0].x == 5; });
            endfunction
        endclass
        module m;
            initial begin automatic H h = new; h.run(); end
        endmodule)")
            .ok);
}

TEST_CASE("unsupported constraint forms are compile errors at their line") {
    const auto refused = [](std::string_view item,
                            std::string_view message,
                            std::string_view code,
                            ErrorReason      reason = ErrorReason::Unsupported) {
        const LowerResult r = lower_text(
          std::string(
            "module m;\n"
            "  class N; rand int v; rand int q[$]; endclass class P; int v; endclass\n"
            "  class C;\n"
            "    rand bit [3:0] x, y; rand N h; int q[$]; randc bit [1:0] r; rand int dyn[]; rand int dq[$];\n"
            "    rand bit [3:0] a[2]; static rand bit [3:0] s; rand bit [64:0] w; int st[2]; int sm[2][2]; bit kk; "
            "string str; P ps[2]; rand "
            "bit signed [3:0] sg; int sv; int unsigned us; logic [3:0] la[2]; logic [3:0] lq[$]; real rv;\n"
            "    static rand bit [3:0] sa[2]; rand N hs[2]; rand bit [64:0] wa[2]; rand bit [3:0] m[2][2]; static rand "
            "int sd[]; int aa[int]; int am[2][int]; typedef bit [3:0] A2[2];\n"
            "    constraint k { ") +
          std::string(item) +
          " }\n    function bit f(); return 1; endfunction\n  endclass\n"
          "  initial begin automatic C c = new(); end\nendmodule\n");
        CAPTURE(item);
        const Diagnostic& d = clotho::test::check_error(r, reason, message);
        CHECK(d.code == code);
        CHECK(d.rendered.find(":7:") != std::string::npos);
    };
    refused("solve x before y; x < y;", "solve ... before is not supported", "E0405");
    refused("x inside {[(kk ? 5 : 9) +/- 1.5]};",
            "a tolerance range with `?:`, a logical operator or a reduction in A or B needs an integral tolerance, "
            "and a relative one operands of at most 53 bits",
            "E0405");
    refused("if (rv) y == 2;", "a constraint over a value that is not integral is not supported", "E0413");
    const std::string_view takes_reals = "a tolerance range with a random operand needs an integral tolerance, and "
                                         "a relative one operands of at most 53 bits";
    refused("x inside {[y +/- 1.5]};", takes_reals, "E0405");
    refused("x inside {[y +%- 2.5]};", takes_reals, "E0405");
    refused("us inside {[y +%- 64'd2]};", takes_reals, "E0405");
    refused("x == f();", "a function call in a constraint is not supported", "E0407");
    refused("$clog2(x) == 2;", "a function call in a constraint is not supported", "E0407");
    refused("$isunknown(x) == 0;", "a function call in a constraint is not supported", "E0407");
    refused("$countbits(x, 1'b1) == 2;", "a function call in a constraint is not supported", "E0407");
    refused("x == st[kk ? 0 : 1];", "this expression is not supported in a constraint", "E0415");
    refused("a[kk inside {1'b1}] == 1;", "this expression is not supported in a constraint", "E0415");
    refused("foreach (a[i]) a[(i inside {0, kk}) ? 1 : 0] == 1;",
            "this expression is not supported in a constraint",
            "E0415");
    refused("y == (x matches 1 ? 1 : 2);", "a pattern in a constraint is not supported", "E0408");
    refused("y == (kk matches 1 ? 1 : 2);", "a pattern in a constraint is not supported", "E0408");
    refused("r < 3;", "a randc variable in a constraint is not supported", "E0410");
    refused("s < 3;", "a static rand variable in a constraint is not supported", "E0411");
    refused("h.v == x;", "a constraint that reads a rand variable through a handle is not supported", "E0409");
    for (const std::string_view bits :
         { "$countones(h) == 3;", "$bits(h) == 3;", "int'(h) == 3;", "int'({>>{h}}) == 3;" }) {
        refused(
          bits, "the bits of an object that can have a random variable are not supported in a constraint", "E0409");
    }
    refused("a == a;", "a whole random array in a constraint is not supported", "E0412");
    // A random index of a packed value or an associative array.
    refused("x[y] == 1;", "a random index in a constraint is not supported", "E0412");
    refused("aa[y] == 1;", "a random index in a constraint is not supported", "E0412");
    // What a `foreach` iterates is named by constant selects (18.5.7.1).
    refused(
      "foreach (m[y][i]) m[y][i] < x;", "a foreach over an array selected by a random index is not supported", "E0412");
    // A handle is no operand beside a random variable (18.3).
    refused("hs[y] != null;",
            "an operand of a constraint that is a handle may not depend on a random variable",
            "E0418",
            ErrorReason::Illegal);
    refused("m[0] == m[1];", "a whole random array in a constraint is not supported", "E0412");
    refused("wa[0] == 1;", "a constraint over a vector wider than 64 bits is not supported", "E0416");
    refused("unique {x, sa[0]};", "a static rand variable in a constraint is not supported", "E0411");
    refused("unique {a[y], x, a[x]};",
            "a unique constraint with more than one item that has a random index is not supported",
            "E0412");
    const std::string_view associative = "a constraint over an associative array is not supported";
    refused("aa.sum() == 1;", associative, "E0412");
    refused("am.sum() with (1) == 1;", associative, "E0412");
    // An array that the call computes before the solve may read nothing that the solve chooses.
    const std::string_view computed = "an array in a constraint that is computed from a random variable, a "
                                      "reduction or `inside` is not supported";
    refused("x == (y == 1 ? st : st).sum();", computed, "E0412");
    refused("a.sum() with ((item > 0 ? st : st).sum()) == 1;", computed, "E0412");
    refused("x == (st.sum() > 0 ? st : st).sum();", computed, "E0412");
    refused("x == (sv inside {1} ? st : st).product();", computed, "E0412");
    refused("x inside {aa};", associative, "E0412");
    refused("x inside {am};", associative, "E0412");
    refused("x inside {A2'{4'd1, 4'd3}};", "an array written as a pattern in a constraint is not supported", "E0412");
    refused("x inside {(y == 1 ? st : st)};", computed, "E0412");
    refused("x inside {(st.sum() > 0 ? st : st)};", computed, "E0412");
    refused("unique {aa};", associative, "E0412");
    refused("unique {am};", associative, "E0412");
    const std::string_view part_of = "a unique constraint that lists a non-random array or slice with a part of it";
    refused("unique {st, st[0]};", part_of, "E0412");
    refused("unique {st[kk], st};", part_of, "E0412");
    refused("unique {st[0:0], st[0]};", part_of, "E0412");
    refused("unique {st[0:1], st[1:1]};", part_of, "E0412");
    refused("unique {sm, sm[0]};", part_of, "E0412");
    refused("unique {sm[kk], sm[kk][0]};", part_of, "E0412");
    // A state element that is listed with its array is checked as any other operand is.
    refused("unique {st, st[f()]};", "a function call in a constraint is not supported", "E0407");
    refused(
      "unique {st, st[h.v]};", "a constraint that reads a rand variable through a handle is not supported", "E0409");
    refused("sa.sum() == 4'd1;", "a static rand variable in a constraint is not supported", "E0411");
    refused("m[sv inside {1}].sum() == 1;", "this expression is not supported in a constraint", "E0415");
    const std::string_view slice = "a constraint over a slice is supported only for a fixed array, with constant "
                                   "bounds inside it";
    refused("unique {a[x +: 1], y};", slice, "E0412");
    refused("lq.sum() with (1) == lq[0:1].sum();", slice, "E0412");
    refused("st[sv +: 1].sum() == 1;", slice, "E0412");
    refused("x inside {st[sv +: 1]};", slice, "E0412");
    refused("x inside {lq[0:1]};", slice, "E0412");
    refused("unique {st, st[y]};", part_of, "E0412");
    const std::string_view query = "a query that reads a random variable to give its answer is not supported in a "
                                   "constraint";
    refused("sv == $size(lq, y);", query, "E0412");
    refused("sv == $size(str, y);", query, "E0412");
    refused("sv == $size(dyn, y);", query, "E0412");
    // A cast of a random value to a string is computed to be queried.
    refused("sv == $size(string'(y));", query, "E0412");
    refused("sv == $bits(string'(y));", query, "E0412");
    refused("sv == $size(string'(a[1]));", query, "E0412");
    // The bits of a handle are counted from its object.
    refused("sv == $bits(ps[y]);", query, "E0412");
    // What a query reads is checked as outside one, also where no random variable of the object
    // is in it.
    const std::string_view through = "a constraint that reads a rand variable through a handle is not supported";
    refused("sv == $size(m, h.v);", through, "E0409");
    refused("sv == $size(am[h.v]);", through, "E0409");
    refused("sv == $size(st, h.q.size());", through, "E0409");
    refused("foreach (hs[i]) sv == $size(st, hs[i].v);", through, "E0409");
    refused("sv == $size(st, (sv === 1) + 1);", "4-state operators are illegal", "E0418", ErrorReason::Illegal);
    refused("x == st[sv inside {st}];",
            "an index with a reduction or `inside` over an array is not supported in a constraint",
            "E0412");
    refused("x inside {st[st.sum()]};",
            "an index with a reduction or `inside` over an array is not supported in a constraint",
            "E0412");
    const std::string_view wide = "a constraint over a vector wider than 64 bits is not supported";
    refused("wa.sum() == 1;", wide, "E0416");
    refused("x inside {wa};", wide, "E0416");
    refused("unique {wa};", wide, "E0416");
    refused("sa[0] == x;", "a static rand variable in a constraint is not supported", "E0411");
    refused("foreach (sa[i]) x != i;", "a static rand variable in a constraint is not supported", "E0411");
    refused("foreach (hs[i]) hs[i].v < 4;",
            "a constraint that reads a rand variable through a handle is not supported",
            "E0409");
    refused("sd[0] == 1;", "a static rand variable in a constraint is not supported", "E0411");
    refused("sd.size() == 1;", "a static rand variable in a constraint is not supported", "E0411");
    refused("foreach (sd[i]) x != i;", "a static rand variable in a constraint is not supported", "E0411");
    refused("w == 1;", "a constraint over a vector wider than 64 bits is not supported", "E0416");
    {
        const LowerResult r = lower_text(R"(module m;
  class C; rand bit [3:0] x; string str; constraint k { str == "ab"; } endclass
  initial begin automatic C c = new(); end
endmodule
)");
        CHECK(r.diagnostic_text().find("'string' type is not valid in a constraint expression") != std::string::npos);
    }

    {
        const LowerResult r = lower_text(R"(module m;
  class C; randc bit [1:0] ca[2]; constraint k { foreach (ca[i]) ca[i] < 2; } endclass
  initial begin automatic C c = new(); end
endmodule
)");
        const Diagnostic& d =
          clotho::test::check_error(r, ErrorReason::Unsupported, "randc is supported on an integral property only");
        CHECK(d.code == "E0220");
    }

    // The block of std::randomize() (LRM 18.12.1) gets the verdicts a class block gets.
    const auto in_scope = [](std::string_view item, ErrorReason reason, std::string_view message) {
        const std::string r = std::string("module m;\n"
                                          "  int k, st[2]; bit [3:0] a[2], b[2];\n"
                                          "  initial void'(std::randomize(k, a, b) with { ") +
                              std::string(item) + " });\nendmodule\n";
        CAPTURE(item);
        CHECK(clotho::test::check_error(lower_text(r), reason, message).rendered.find(":3:") != std::string::npos);
    };
    // An array of which only an element is an argument is neither a random array nor state,
    // for a random index to choose from.
    {
        const LowerResult r = lower_text(R"(module m;
  int k, t[2][2];
  initial void'(std::randomize(k, t[1][0]) with { t[k][0] == 1; });
endmodule
)");
        clotho::test::check_error(r, ErrorReason::Unsupported, "an array or struct that holds an argument");
    }
    in_scope("a == b;",
             ErrorReason::Illegal,
             "a comparison of a whole array or struct that holds a random variable is illegal");
    in_scope("m.a == b;",
             ErrorReason::Illegal,
             "a comparison of a whole array or struct that holds a random variable is illegal");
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

// LRM 18.4.2: randc is for integral properties, so a dynamic array or queue of them is refused at the
// property, as a fixed array is (E0220).
TEST_CASE("randc on a dynamic array or queue is refused at the property (LRM 18.4.2)") {
    for (const char* decl : { "randc int d[];", "randc int q[$];" }) {
        CAPTURE(decl);
        const LowerResult r = lower_text(std::string("module m;\n  class C;\n    ") + decl +
                                         "\n  endclass\n  initial begin automatic C c = new(); end\nendmodule\n");
        const Diagnostic& d =
          clotho::test::check_error(r, ErrorReason::Unsupported, "randc is supported on an integral");
        CHECK(d.code == "E0220");
    }
}

// A random dynamic array reached through a handle is one of another object (LRM 18.4): its size is not
// read as state.
TEST_CASE("the size method of a rand array reached through a handle is refused in a constraint") {
    const LowerResult r = lower_text(R"(
        module m;
            class D; rand int dyn[]; endclass
            class C; D h; rand int x; constraint k { x == h.dyn.size(); } endclass
            module top; C p = new; endmodule
        endmodule
    )");
    CHECK(clotho::test::check_error(r, ErrorReason::Unsupported, "through a handle").code == "E0409");
}

// What a constraint may not do with a rand dynamic array or queue: read one of another object, or
// use the size of one of class handles.
TEST_CASE("a use of a rand dynamic array or queue that nothing solves is refused in a constraint") {
    const std::pair<std::string_view, std::string_view> cases[] = {
        { "h.d.size() == 3;", "E0409" },
        { "h.d[0] == 3;", "E0409" },
        { "foreach (h.d[i]) y != i;", "E0409" },
        { "rh.d.sum() == 3;", "E0409" },
        { "y inside {rh.d};", "E0409" },
        { "unique {y, rh.d};", "E0409" },
        // The size of an array of handles is random too.
        { "hd.size() == 1;", "E0412" },
        // Through a rand handle the array is a random variable of another object, whose size
        // may be chosen with it (18.5.8).
        { "$size(rh.d) == 3;", "E0409" },
        { "$high(hd[0].d) == 3;", "E0409" },
        // A query reads the number of elements of the array it is given, and of no part of one.
        { "$size(q[1:$]) == 3;", "E0412" },
        { "$size(q[y+:2]) == 2;", "E0412" },
        { "y == $bits(q[0:$-1]) / 32;", "E0412" },
        { "$size(rh.q[1:$]) == 3;", "E0412" },
        { "$bits(S'{q, 1}) == 64;", "E0412" },
    };
    for (const auto& [item, code] : cases) {
        const LowerResult r = lower_text(std::string(R"(
            module m;
                typedef struct { int q[$]; int n; } S;
                class D; rand int d[]; rand int q[$]; rand D hd[]; endclass
                class B; rand int d[]; rand int q[$]; rand D hd[]; endclass
                class C extends B; D h = new; rand D rh = new; rand int y; constraint k { )") +
                                         std::string(item) + R"( } endclass
                initial begin automatic C p = new; p.d.rand_mode(0); void'(p.randomize()); end
            endmodule
        )");
        CAPTURE(item);
        CHECK(clotho::test::check_error(r, ErrorReason::Unsupported, "not supported").code == code);
    }
}

// The arrays of a base class take their sizes and elements from the constraints of a derived one, and
// the handles of an array are state.
TEST_CASE("a derived class constrains the rand arrays of its base") {
    CHECK(run_capture(R"(
        module m;
            class D; int v = 7; endclass
            class B; rand int d[]; rand int q[$]; rand D hd[]; function new(); hd = '{ D::new }; endfunction endclass
            class C extends B;
                rand int y;
                constraint k { d.size() == 3; q.size() == 2; foreach (d[i]) d[i] == i + 2; q[0] == hd[0].v;
                               q[1] == q[0] + d.size(); hd[0] != null; y == q[1] + $size(hd) - $size(hd); }
            endclass
            initial begin
                automatic C p = new;
                $write("%0d", p.randomize());
                $display(" %p %p %0d", p.d, p.q, p.y);
            end
        endmodule
    )") == "1 '{2, 3, 4} '{7, 10} 10\n");
}

// The arms of a long if-else chain that uses sizes are alike: none reads an element, and no state
// makes a guard of them false. The chain stays one constraint, which the solver can choose an arm of.
TEST_CASE("a long if-else chain over sizes solves") {
    CHECK(run_capture(R"(
        module m;
            class C;
                rand bit [6:0] op;
                rand bit [15:0] a, b;
                rand bit [7:0] d[];
                constraint ops { op <= 16; }
                constraint arms {
                    if (op == 0) { d.size() == 1; a + b == 5; } else
                    if (op == 1) { d.size() == 2; a + b == 8; } else
                    if (op == 2) { d.size() == 3; a + b == 11; } else
                    if (op == 3) { d.size() == 4; a + b == 14; } else
                    if (op == 4) { d.size() == 5; a + b == 17; } else
                    if (op == 5) { d.size() == 6; a + b == 20; } else
                    if (op == 6) { d.size() == 7; a + b == 23; } else
                    if (op == 7) { d.size() == 1; a + b == 26; } else
                    if (op == 8) { d.size() == 2; a + b == 29; } else
                    if (op == 9) { d.size() == 3; a + b == 32; } else
                    if (op == 10) { d.size() == 4; a + b == 35; } else
                    if (op == 11) { d.size() == 5; a + b == 38; } else
                    if (op == 12) { d.size() == 6; a + b == 41; } else
                    if (op == 13) { d.size() == 7; a + b == 44; } else
                    if (op == 14) { d.size() == 1; a + b == 47; } else
                    if (op == 15) { d.size() == 2; a + b == 50; } else
                    { d.size() == 3; a + b == 53; }
                }
                constraint sizes { d.size() <= 8; foreach (d[i]) d[i] < a + 1; }
            endclass
            initial begin
                automatic C c = new;
                int bad;
                repeat (50)
                    if (!c.randomize() || c.a + c.b != 16'(c.op * 3 + 5) ||
                        c.d.size() != (c.op == 16 ? 3 : c.op % 7 + 1))
                        bad++;
                $display("%0d", bad);
            end
        endmodule
    )") == "0\n");
}

// Clotho does not choose sizes that wait for each other, each for elements of the other's array, also
// where each size has constraints of its own.
TEST_CASE("array sizes that wait for each other are not supported") {
    const char* const cases[] = {
        "a.size() == b[0]; b.size() == a[0];",
        "a.size() == 2; b.size() == 2; foreach (a[i]) a[i] < b.size(); foreach (b[i]) b[i] < a.size();",
        "foreach (a[i]) b.size() == 2; foreach (b[i]) c.size() == 2; foreach (c[i]) a.size() == 2;",
    };
    for (const char* const items : cases) {
        const LowerResult r = lower_text(std::string(R"(
            module m;
                class C; rand int a[], b[], c[]; constraint k { )") +
                                         items + R"( } endclass
                initial begin automatic C p = new; void'(p.randomize()); end
            endmodule
        )");
        CAPTURE(items);
        CHECK(clotho::test::check_error(r, ErrorReason::Unsupported, "wait for each other").code == "E0419");
    }
}

// The class and an inline block are each checked alone when compiled, so a cycle of sizes with
// a part in each is found when the call runs.
TEST_CASE("array sizes that wait for each other through an inline block fail the call") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                rand int a[], b[];
                constraint k { a.size() == 2; b.size() == 2; foreach (a[i]) a[i] < b.size(); }
            endclass
            initial begin
                automatic C c = new;
                $display("%0d", c.randomize() with { foreach (b[i]) b[i] < a.size(); });
            end
        endmodule
    )");
    CHECK(run.out == "0\n");
    CAPTURE(run.err);
    CHECK(run.err.find("array sizes that wait for each other are not supported") != std::string::npos);
}

size_t occurrences(std::string_view text, std::string_view word) {
    size_t n = 0;
    for (size_t at = text.find(word); at != std::string_view::npos; at = text.find(word, at + word.size())) {
        ++n;
    }
    return n;
}

#if !defined(_WIN32)
// The solver chooses among all the sizes the constraints allow, and stops the run on one above the limit.
TEST_CASE("a size above the limit stops the run with the array and the constraint") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class Packet; rand int data[]; constraint c { data.size() > 20000000; data.size() < 20000010; } endclass
            initial begin
                automatic Packet p = new;
                void'(p.randomize());
                $display("not reached");
            end
        endmodule
    )");
    CHECK(run.out.empty());
    CHECK(run.err.find("chosen for the rand array 'data' is above the limit of 16777216 elements") !=
          std::string::npos);
    CHECK(run.err.find("data.size() > 20000000;") != std::string::npos);
}

// An order of 32 values, x[i] < x[j] for 64 pairs that follow no pattern. Exact draws would have
// to count the ways that meet it, which none does: each call gets values that are only roughly
// equally likely.
std::vector<std::pair<uint32_t, uint32_t>> uneven_pairs() {
    std::set<std::pair<uint32_t, uint32_t>>    seen;
    std::vector<std::pair<uint32_t, uint32_t>> pairs;
    uint32_t                                   state = 1;
    const auto                                 next  = [&] {
        state = (state * 1103515245 + 12345) % (1U << 31);
        return (state >> 16) % 32;
    };
    while (pairs.size() < 64) {
        const uint32_t a = next();
        const uint32_t b = next();
        if (a != b && seen.insert(std::minmax(a, b)).second) {
            pairs.emplace_back(std::min(a, b), std::max(a, b));
        }
    }
    return pairs;
}

// Those pairs as constraints of their own.
std::string uneven_order() {
    std::string order;
    for (const auto& [low, high] : uneven_pairs()) {
        order += std::format("x[{}] < x[{}]; ", low, high);
    }
    return order;
}

// The declaration of the arrays `low` and `high`, which hold them.
std::string uneven_arrays() {
    std::string low;
    std::string high;
    for (const auto& [a, b] : uneven_pairs()) {
        low += std::format("{}{}", low.empty() ? "" : ", ", a);
        high += std::format("{}{}", high.empty() ? "" : ", ", b);
    }
    return std::format("int low[64] = '{{{}}}; int high[64] = '{{{}}};", low, high);
}

constexpr std::string_view kUneven = "the values meet the constraints but are not equally likely";

// How often a warning about class `name` is in `err`.
size_t warnings(const std::string& err, std::string_view name) {
    return occurrences(err, std::format("warning: randomize() of class {}: {}\n", name, kUneven));
}

// How many warnings are located in line `line` of the source.
size_t at_line(const std::string& err, int line) {
    return occurrences(err, std::format("\nsource:{}:", line));
}

// The values of an approximate result are stored, and the run goes on. The warning is at the
// call and names five constraints, each once however many iterations of a foreach it has.
TEST_CASE("an approximate result of the solver is stored and warned about at its call") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                rand bit [31:0] x[32];
                rand bit [31:0] low[8];
                constraint order { )" + uneven_order() + R"( foreach (low[i]) low[i] < x[0]; }
            endclass
            initial begin
                automatic C c = new;
                $display("%0d", c.randomize());
                $display("%0d", c.randomize(null));
            end
        endmodule
    )");
    CHECK(run.out == "1\n1\n");
    CHECK(test::design_exit_code(run) == 0);
    CAPTURE(run.err);
    CHECK(warnings(run.err, "C") == 1);
    CHECK(occurrences(run.err, "warning:") == 1);
    CHECK(at_line(run.err, 10) == 1);
    CHECK(run.err.find("note: hardest to meet: block 'order' at source:6:") != std::string::npos);
    CHECK(occurrences(run.err, "block 'order' at source:6:") == 5);
    // 64 pairs and the foreach, of which five are named.
    CHECK(run.err.find(", 60 more") != std::string::npos);
    CHECK(run.err.find("sizes") == std::string::npos);
}

TEST_CASE("an approximate result is warned about once for each call and class") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class B;
                rand bit [31:0] x[32];
                constraint order { )" + uneven_order() + R"( }
            endclass
            class D extends B; endclass
            function void draw(B b);
                void'(b.randomize());
            endfunction
            initial begin
                automatic B b = new;
                automatic D d = new;
                repeat (3) draw(b);
                repeat (2) draw(d);
                repeat (2) void'(b.randomize());
                void'(b.randomize());
            end
        endmodule
    )");
    CAPTURE(run.err);
    CHECK(warnings(run.err, "B") == 3);
    CHECK(warnings(run.err, "D") == 1);
    CHECK(at_line(run.err, 9) == 2);
    CHECK(at_line(run.err, 16) == 1);
    CHECK(at_line(run.err, 17) == 1);
}

// Each solve is warned about at the innermost randomize() call: one in a pre_randomize at that
// line, and what the call around it solves afterwards at its own. The objects a call reaches
// through rand handles are warned about at that call.
TEST_CASE("an approximate result is warned about at its own call among nested calls and objects") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class Leaf;
                rand bit [31:0] x[32];
                constraint order { )" + uneven_order() + R"( }
            endclass
            class Own extends Leaf;
                Leaf aside = new;
                function void pre_randomize();
                    void'(aside.randomize());
                endfunction
            endclass
            class Top;
                rand Leaf a = new, b = new;
                Leaf aside = new;
                function void pre_randomize();
                    void'(aside.randomize());
                endfunction
            endclass
            initial begin
                automatic Own own = new;
                automatic Top top = new;
                $display("%0d", own.randomize());
                $display("%0d", top.randomize());
                $display("%0d", std::randomize(top));
                $display("%0d %0d", top.a.randomize(null), top.b.randomize(null));
            end
        endmodule
    )");
    CHECK(run.out == "1\n1\n1\n1 1\n");
    CAPTURE(run.err);
    CHECK(warnings(run.err, "Leaf") == 4);
    CHECK(warnings(run.err, "Own") == 1);
    CHECK(at_line(run.err, 10) == 1); // Own's pre_randomize
    CHECK(at_line(run.err, 17) == 1); // Top's, once for both calls of Top
    CHECK(at_line(run.err, 23) == 1); // own itself
    CHECK(at_line(run.err, 24) == 1); // top.a and top.b
    CHECK(at_line(run.err, 25) == 1); // and again from std::randomize
}

// The constraint of a foreach is named once however many of its iterations miss, with one of
// them.
TEST_CASE("an approximate result names the constraint of a foreach with an iteration") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                rand bit [31:0] x[32];
                )" + uneven_arrays() + R"(
                constraint order { foreach (low[k]) x[low[k]] < x[high[k]]; }
            endclass
            initial begin
                automatic C c = new;
                $display("%0d %0d", c.randomize(), c.randomize(null));
            end
        endmodule
    )");
    CHECK(run.out == "1 1\n");
    CAPTURE(run.err);
    CHECK(warnings(run.err, "C") == 1);
    CHECK(occurrences(run.err, "block 'order' at source:6:") == 1);
    CHECK(run.err.find(" in iteration ") != std::string::npos);
    CHECK(run.err.find(" more") == std::string::npos);
}

TEST_CASE("a constraint of the class beside an inline block is not named as an iteration") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                rand bit [31:0] x[32];
                constraint order { )" + uneven_order() + R"( }
            endclass
            initial begin
                automatic C c = new;
                $display("%0d", c.randomize() with { 1; });
            end
        endmodule
    )");
    CHECK(run.out == "1\n");
    CAPTURE(run.err);
    CHECK(warnings(run.err, "C") == 1);
    CHECK(run.err.find("hardest to meet: block 'order' at source:5:") != std::string::npos);
    CHECK(run.err.find(" in iteration ") == std::string::npos);
}

// A call that returns 0 stores nothing (LRM 18.6.3), so it says nothing of its values, and the
// call that succeeds later from the same place still warns. Here `l` has its values before `n`
// is found to have none.
TEST_CASE("a call that fails is not warned about, though an object of it was solved") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class L;
                rand bit [31:0] x[32];
                constraint order { )" + uneven_order() + R"( }
            endclass
            class N;
                rand bit [3:0] y;
                bit z;
                constraint c { y > 3; z -> y < 2; }
            endclass
            class T;
                rand L l = new;
                rand N n = new;
            endclass
            initial begin
                automatic T t = new;
                for (int i = 0; i < 2; i++) begin
                    t.n.z = i == 0;
                    $display("%0d", t.randomize());
                    $fdisplay(32'h8000_0002, "after call %0d", i);
                end
            end
        endmodule
    )");
    CHECK(run.out == "0\n1\n");
    CAPTURE(run.err);
    CHECK(warnings(run.err, "L") == 1);
    CHECK(run.err.find("after call 0") < run.err.find("warning: randomize() of class L"));
}

// The same where the solve that chose the sizes was approximate and the last one finds no
// values.
TEST_CASE("a call that fails after an approximate choice of sizes is not warned about") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class S;
                rand bit [31:0] x[32];
                rand bit [7:0] q[];
                constraint order { )" + uneven_order() + R"( }
                constraint sizes { q.size() > 0; q.size() < 4; foreach (q[i]) { q[i] > 5; q[i] < 3; } }
            endclass
            initial begin
                automatic S s = new;
                $display("%0d %0d", s.randomize(), s.q.size());
            end
        endmodule
    )");
    CHECK(run.out == "0 0\n");
    CAPTURE(run.err);
    CHECK(run.err.find("found no solution") != std::string::npos);
    CHECK(warnings(run.err, "S") == 0);
}

// The solve that chooses the sizes of arrays can be approximate too (LRM 18.5.7.1).
TEST_CASE("an approximate choice of array sizes is warned about with the sizes") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class S;
                rand bit [31:0] x[32];
                rand bit [7:0] q[];
                constraint order { )" + uneven_order() + R"( }
                constraint sizes { q.size() > 0; q.size() < 4; foreach (q[i]) q[i] < 10; }
            endclass
            initial begin
                automatic S s = new;
                $display("%0d %0d", s.randomize(), s.q.size() >= 1 && s.q.size() <= 3);
            end
        endmodule
    )");
    CHECK(run.out == "1 1\n");
    CAPTURE(run.err);
    CHECK(warnings(run.err, "S") == 1);
    CHECK(at_line(run.err, 11) == 1);
    CHECK(run.err.find("note: with the sizes chosen first: q = ") != std::string::npos);
}

// Where a false guard lets a constraint through at compile time, sizes that wait for each other
// are found when the call solves.
TEST_CASE("array sizes that wait for each other in a call fail it with their constraints") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                bit g = 1;
                rand bit [3:0] a[$:2], b[$:2];
                constraint c1 { (g || b[0] == 1) -> b.size() == a[0]; }
                constraint c0 { a.size() > 0; }
                constraint c2 { foreach (b[i]) a.size() > b[i]; }
            endclass
            initial begin
                automatic C p = new;
                $display("%0d %0d %0d", p.randomize(), p.a.size(), p.b.size());
            end
        endmodule
    )");
    CHECK(run.out == "0 0 0\n");
    CHECK(run.err.find("array sizes that wait for each other are not supported") != std::string::npos);
    CHECK(run.err.find("constraint c1") != std::string::npos);
    CHECK(run.err.find(":8:") != std::string::npos);
}

// A call that fails after sizes were chosen says which (LRM 18.5.7.1).
TEST_CASE("a failure after the sizes are chosen names them") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C;
                rand int a[], q[$];
                constraint c { a.size() == 2; q.size() == 1; foreach (a[i]) a[i] == q[0] && a[i] != q[0]; }
            endclass
            initial begin
                automatic C p = new;
                $display("%0d %0d", p.randomize(), p.a.size());
            end
        endmodule
    )");
    CHECK(run.out == "0 0\n");
    CHECK(run.err.find("with the sizes chosen first: a = 2 q = 1") != std::string::npos);
}
#endif

// An array of rand handles is state, as a single handle is: randomize() assigns it no value (LRM 18.4),
// and a constraint reads what its elements refer to.
TEST_CASE("a constraint reads state through an array of rand handles") {
    CHECK(run_capture(R"(
        class P; int x = 3; endclass
        class C;
            rand P c[2];
            rand bit [3:0] v, w[2];
            constraint k { c[0] != null; v == c[1].x; foreach (c[i]) w[i] == c[i].x + i; }
            function new(); foreach (c[i]) c[i] = new; endfunction
        endclass
        module top;
            C p = new;
            initial if (p.randomize()) $display("v=%0d w=%0d %0d", p.v, p.w[0], p.w[1]);
        endmodule
    )") == "v=3 w=3 4\n");
}

// A query of a fixed-size random array, or of an array that is not random, reads its type or its
// size, not a value (LRM 20.6.2, 20.7).
TEST_CASE("queries of an array in a constraint read no value (LRM 20.7)") {
    CHECK(run_capture(R"(
        class C;
            rand int d[2];
            static rand int sd[];
            int st[];
            rand int x, y;
            constraint k { x == $size(d) + $bits(d[0]) + $high(d); y == $size(st) + $high(st) + $size(sd); }
        endclass
        module top;
            C p = new;
            initial begin
                p.st = new[3];
                C::sd = new[2];
                if (p.randomize()) $display("x=%0d y=%0d", p.x, p.y);
            end
        endmodule
    )") == "x=35 y=7\n");
}

// The same call may choose the number of elements of a rand array of another object, which every
// handle may reach (LRM 18.5.8), so a query of one is refused as its value would be.
TEST_CASE("a query of a rand array of another object is refused through any handle") {
    for (const char* members : { "D h; rand int x; constraint k { x == $size(h.d); }",
                                 "rand D h; rand int x; constraint k { x == $bits(h.d) / 32; }",
                                 "rand int d[]; C me; rand int x; constraint k { x == $size(me.d); }" }) {
        CAPTURE(members);
        const LowerResult r = lower_text(std::string("module m;\n class D; rand int d[]; rand D kids[]; "
                                                     "endclass\n class C; ") +
                                         members + " endclass\n C p = new;\nendmodule\n");
        CHECK(clotho::test::check_error(r, ErrorReason::Unsupported, "through a handle").code == "E0409");
    }
}

// Nothing chooses how many handles an array has, so the count of one of another object is state,
// through any handle and in every form.
TEST_CASE("the count of a rand array of handles of another object is state") {
    CHECK(run_capture(R"(
        class Agent; rand int id; endclass
        class Cfg; rand Agent agents[]; endclass
        class C;
            Cfg plain = new;
            rand Cfg cfg = new;
            rand int a, b, c, d, n;
            constraint k {
                a == plain.agents.size();
                b == cfg.agents.size();
                c == $size(plain.agents) * 10 + $high(cfg.agents);
                foreach (cfg.agents[i]) n > i;
                n < 8;
            }
        endclass
        module top;
            C p = new;
            initial begin
                p.plain.agents = new[3];
                p.cfg.agents = new[5];
                $write("%0d", p.randomize());
                $display(" %0d %0d %0d %0d", p.a, p.b, p.c, p.n > 4);
            end
        endmodule
    )") == "1 3 5 34 1\n");
}

// An element, a number of elements, a slice of an array that no call resizes and a slice of a
// fixed number of elements are queries that no choice of a size changes.
TEST_CASE("queries beside a random array in a constraint are accepted") {
    CHECK(run_capture(R"(
        class C;
            rand bit [7:0] q[$];
            static rand int sd[$];
            rand int d[];
            int st[$] = '{1, 2, 3};
            rand int f[4];
            rand int a, b;
            constraint k {
                q.size() == 4;
                a == $bits(q[0]) + $bits(q.size()) * 100 + $size(st[1:$]) * 10000;
                b == $size(sd[0:$]) + $size(f[0:1]) * 10 + $size(d[0:2]) * 100;
            }
        endclass
        module top;
            C p = new;
            initial begin
                C::sd = '{1, 2};
                $write("%0d", p.randomize());
                $display(" %0d %0d", p.a, p.b);
            end
        endmodule
    )") == "1 23208 322\n");
}

// A query that reads a type reads no value through any handle (LRM 20.6.2, 20.7).
TEST_CASE("queries of a type through a rand handle are accepted") {
    CHECK(run_capture(R"(
        class S; rand bit [7:0] x; rand bit f[4]; endclass
        class T; rand S s = new; rand int n; constraint c { n == $bits(s.x) * 10 + $size(s.f); } endclass
        module top;
            T t = new;
            initial begin
                $write("%0d", t.randomize());
                $display(" %0d", t.n);
            end
        endmodule
    )") == "1 84\n");
}

// In an index, `$` is the last element of the innermost queue that is being selected (LRM 6.20.7).
TEST_CASE("$ in an index of a random queue is of the queue it is written in") {
    CHECK(run_capture(R"(
        class C;
            int s[$] = '{3, 3, 2, 0, 1};
            rand int q[$];
            constraint k { q.size() == 3; q[s[$]] == 9; q[$] == 7; q[$ - 2] == 5; }
        endclass
        module top;
            C p = new;
            initial begin
                $write("%0d", p.randomize());
                $display(" %p", p.q);
            end
        endmodule
    )") == "1 '{5, 9, 7}\n");
    // In the index of another queue, `$` is of the inner one (LRM 6.20.7).
    CHECK(run_capture(R"(
        class C;
            int s[$] = '{0, 2, 0, 1, 0};
            rand int q[$];
            constraint k { q.size() == 3; q[s[$ - 1]] == 9; }
        endclass
        module top;
            C p = new;
            int a[$] = '{10, 11, 12};
            initial begin
                $write("%0d", p.randomize());
                $display(" %0d", p.q[1]);
                $display("%p %p", a[p.s[$-1]:$], a[a[$]-11:$]);
            end
        endmodule
    )") == "1 9\n'{11, 12} '{11, 12}\n");
}

// A query of a rand dynamic array or queue reads the size it has in the call, that which the
// constraints chose (LRM 18.5.7.1, 20.6.2, 20.7), and `$` in its index is its last element (7.10.4).
TEST_CASE("the queries of a rand dynamic array read the size the call chose") {
    CHECK(run_capture(R"(
        class C;
            rand int d[], q[$];
            rand int n;
            constraint k {
                d.size() == 3; q.size() == 2; q[$] == 9; q[$ - 1] == 8;
                n == $size(d) * 10 + $size(q) + $high(d) + $right(d, 1) + $bits(q);
                foreach (d[i]) d[i] == $size(d) + $high(d) + i;
            }
        endclass
        module top;
            C p = new;
            initial begin
                $write("%0d", p.randomize());
                $display(" %p %p %0d", p.d, p.q, p.n);
            end
        endmodule
    )") == "1 '{5, 6, 7} '{8, 9} 100\n");
    // Without `size()` a query chooses no size: the arrays keep theirs.
    CHECK(run_capture(R"(
        class C;
            rand int d[];
            rand int x;
            constraint k { x < $size(d); x == $high(d); }
        endclass
        module top;
            C p = new;
            initial begin
                p.d = new[5];
                $write("%0d", p.randomize());
                $display(" %0d %0d", p.d.size(), p.x);
            end
        endmodule
    )") == "1 5 4\n");
}

// A scalar that a model of the class names takes the value of the solve with no draw of its own: also
// where only a block that is off names it, and where only a constraint of a later solve does, after
// the sizes are chosen. Both are then free over their whole range.
TEST_CASE("a scalar only an off block or a later solve names still takes a value") {
    CHECK(run_capture(R"(
        class C;
            rand bit [1:0] x, y;
            rand bit [1:0] z;
            rand bit [1:0] d[];
            constraint off { x < 2; }
            constraint sizes { d.size() == 1; }
            constraint late { d[0] <= z; y == d[0]; }
        endclass
        module top;
            C p = new;
            initial begin
                bit [3:0] seen_x, seen_y, seen_z;
                int bad;
                p.off.constraint_mode(0);
                repeat (200) begin
                    if (!p.randomize() || p.d.size() != 1 || p.d[0] > p.z || p.y != p.d[0]) bad++;
                    seen_x[p.x] = 1;
                    seen_y[p.y] = 1;
                    seen_z[p.z] = 1;
                end
                $display("%0d %b %b %b", bad, seen_x, seen_y, seen_z);
                p.late.constraint_mode(0);
                seen_y = 0;
                seen_z = 0;
                repeat (200) begin
                    if (!p.randomize()) bad++;
                    seen_y[p.y] = 1;
                    seen_z[p.z] = 1;
                end
                $display("%0d %b %b", bad, seen_y, seen_z);
            end
        endmodule
    )") == "0 1111 1111 1111\n0 1111 1111\n");
}

// The queries of a fixed-size rand array of another object read its declaration, not a value.
TEST_CASE("size queries of a fixed rand array of another object are read as state") {
    CHECK(run_capture(R"(
        class D; rand int f[4]; rand int m[2][3]; endclass
        class C;
            D h = new;
            rand int x;
            constraint k { x == $size(h.f) * 100 + $high(h.f) * 10 + $size(h.m, 2); }
        endclass
        module top;
            C p = new;
            initial if (p.randomize()) $display("%0d", p.x);
        endmodule
    )") == "433\n");
}

// A rand property of a type step 1 cannot draw (LRM 18.3 / 18.4), one case per kind,
// is refused at the property, naming the property and its type.
TEST_CASE("rand properties of an undrawable type are refused at the property") {
    // Each refusal names its reason: the element type, or the nesting of arrays.
    const std::pair<const char*, const char*> decls[] = {
        { "rand real r;", "rand real properties are not supported" },
        { "rand real q[];", "rand real properties are not supported" },
        { "rand int q[$][2];", "an array inside a dynamic array or queue is not supported" },
        { "rand int d[][4];", "an array inside a dynamic array or queue is not supported" },
        { "rand int d[2][];", "a dynamic array or queue inside another array is not supported" },
        { "rand int q[string];", "rand properties of this type are not supported" },
        { "rand struct { int a; } s;", "rand properties of this type are not supported" },
    };
    for (const auto& [decl, reason] : decls) {
        CAPTURE(decl);
        const std::string err = reject(std::string("module m;\n  class C;\n    ") + decl +
                                       "\n  endclass\n  initial begin automatic C c = new(); end\nendmodule\n");
        CHECK(err.find("rand property") != std::string::npos);
        CHECK(err.find(reason) != std::string::npos);
        CHECK(err.find(":3:") != std::string::npos);
    }
}

// A class with an unsupported constraint first reached from a class method built only for
// the method table (here `A.f`, virtual) is an error at the constraint. The method is not a
// stub: a constraint form that is not supported is refused at its place, whichever body asks
// for the class's randomization.
TEST_CASE("a refused constraint reached inside a virtual method is an error at the constraint") {
    const LowerResult r = lower_text(R"(
        module m;
            class C;
                rand bit [3:0] x;
                constraint k { x > f(); } function bit [3:0] f(); return 4; endfunction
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
    const Diagnostic& d =
      clotho::test::check_error(r, ErrorReason::Unsupported, "a function call in a constraint is not supported");
    CHECK(d.code == "E0407");
    CHECK(d.rendered.find(":5:") != std::string::npos);
    CHECK(r.diagnostic_text().find("fatal stub") == std::string::npos);
}

// A static rand property is a random variable of every object (LRM 18.6.3), so one that cannot be
// randomized is refused at its declaration like one that is not static, in the class that declares it
// or a derived one, whether or not an object is ever randomized.
TEST_CASE("a static rand property that cannot be randomized is refused at its declaration") {
    for (const std::string_view decl : { "static rand real v;",
                                         "static rand int v[$][$];",
                                         "static randc bit [8:0] v;",
                                         "static randc bit [1:0] v[2];",
                                         "rand real v;",
                                         "randc bit [8:0] v;" }) {
        for (const std::string_view cls : { "B", "D" }) {
            CAPTURE(decl);
            CAPTURE(cls);
            const LowerResult r = lower_text(std::format("module m;\n  class B;\n    {}\n  endclass\n"
                                                         "  class D extends B; endclass\n"
                                                         "  initial begin automatic {} c = new(); end\nendmodule\n",
                                                         decl,
                                                         cls));
            const Diagnostic& d = clotho::test::check_error(r, ErrorReason::Unsupported, "rand property 'v'");
            CHECK(r.sources->resolve(d.span.start).line == 3);
        }
    }
}

// The refusal of a property is one diagnostic, whether a rand_mode call or the layout of its class
// reaches it.
TEST_CASE("a static rand property refused by rand_mode and by its class is reported once") {
    const LowerResult r = lower_text(R"(module m;
  class C; static randc bit [8:0] v; endclass
  initial C::v.rand_mode(0);
  initial begin automatic C c = new(); void'(c.randomize()); end
endmodule
)");
    const Diagnostic& d = clotho::test::check_error(r, ErrorReason::Unsupported, "rand property 'v'");
    CHECK(d.code == "E0220");
    CHECK(std::ranges::count_if(r.diagnostics, [](const Diagnostic& e) {
              return e.message.find("randc wider than 8 bits") != std::string::npos;
          }) == 1);
}

// The remaining legal-but-unimplemented rand surface, each loud and each carrying
// a TODO at its guard.
TEST_CASE("a query of a later dimension of a rand queue reads no size (LRM 20.7)") {
    const LowerResult r = lower_text(R"(module m;
  class C; rand int q[$]; rand int x;
    constraint c { q.size() == 2; x == $size(q, 2) + $high(q, 2) + $right(q, 2); }
  endclass
  initial begin automatic C c = new(); void'(c.randomize()); end
endmodule
)");
    CHECK(r.diagnostic_text().find("error:") == std::string::npos);
}

TEST_CASE("std::randomize with a block refuses a part of a union or packed value and a query of part of an array") {
    const auto lower = [](std::string_view call) {
        return lower_text("module m;\n"
                          "  typedef union { int a; int b; } u_t;\n"
                          "  typedef struct { u_t u; int k; } s_t;\n"
                          "  typedef struct { int d[]; int k; } h_t;\n"
                          "  class C; int x; endclass\n"
                          "  s_t s; h_t h; u_t us[2]; int q[$], aq[2][$], ok; C c, o;\n"
                          "  initial begin ok = std::randomize(" +
                          std::string(call) + "; end\nendmodule\n");
    };
    const auto refused = [&](std::string_view call, std::string_view message, std::string_view code) {
        CAPTURE(call);
        const LowerResult r = lower(call);
        const Diagnostic& d = clotho::test::check_error(r, ErrorReason::Unsupported, message);
        CHECK(d.code == code);
    };
    constexpr std::string_view part  = "a part of a packed value or a member of a union as argument";
    constexpr std::string_view query = "a query of part of a random dynamic array or queue";
    refused("s.u.b) with { s.u.b == 1; }", part, "E0222");
    refused("us[1].a) with { 1; }", part, "E0222");
    refused("q) with { q.size() == 6; $size(q[1:$]) == 1; }", query, "E0412");
    refused("h.d) with { h.d.size() == 6; $bits(h) > 0; }", query, "E0412");
    refused("aq[0]) with { aq[0].size() == 6; $bits(aq) > 0; }", query, "E0412");

    for (const std::string_view call : { "q) with { $size(q[1:$]) == 1; }",
                                         "q) with { q.size() == 6; $size(q) == 6; }",
                                         "q) with { q.size() == 6; $size(q, 2) == 32; }",
                                         "s.k) with { c != null -> s.k == c.x; }" }) {
        CAPTURE(call);
        CHECK(lower(call).diagnostic_text().find("error:") == std::string::npos);
    }
}

// A whole array or struct that holds an argument is random in part. It is refused however it
// is reached: by name, by a select, or in an index on the way to another value.
TEST_CASE("std::randomize with a block refuses a whole array or struct that holds an argument") {
    const auto lower = [](std::string_view call) {
        return lower_text("module m;\n"
                          "  typedef struct { bit [3:0] a; int d[]; } s_t;\n"
                          "  s_t s[2], t; bit [3:0] m[2][2], b[2], x; int ok;\n"
                          "  function int f(bit [3:0] v[2]); return v[0]; endfunction\n"
                          "  initial begin ok = std::randomize(" +
                          std::string(call) + "; end\nendmodule\n");
    };
    constexpr std::string_view whole = "a constraint that reads as a whole an array or struct that holds an argument";
    for (const std::string_view call : {
           "m[1][0]) with { $countones(m) == 3; }",
           "m[1][0]) with { $countones(m[1]) == 3; }",
           "m[1][0]) with { m[1] == b; }",
           "m[1][0]) with { x == f(m[1]); }",
           "m[1][0]) with { x == 0; int'({<<{m[1]}}) == 0; }",
           "m[1][0]) with { if ($countones(m[1]) == 8) x == 1; }",
           "s[1].a) with { $countones(s[1]) == 3; }",
           "s[1].a) with { s[1] == t; }",
           "m[1][0], x) with { s[$countones(m[1]) > 4].a == 0; }",
           "m[1][0], x) with { x == s[$countones(m[1]) > 4].d[0]; }",
           "m[1][0], x) with { x == $size(s[$countones(m[1]) > 4].d); }",
         }) {
        CAPTURE(call);
        const LowerResult r = lower(call);
        CHECK(clotho::test::check_error(r, ErrorReason::Unsupported, whole).code == "E0412");
    }
    CHECK(lower("m[1][0]) with { {m[1], 1'b0} == 0; }").diagnostic_text().find("in concatenation") !=
          std::string::npos);
    // A query of the whole reads none of its values.
    CHECK(lower("m[1][0]) with { m[1][0] < $bits(m[1]) + $size(m); }").diagnostic_text().find("error:") ==
          std::string::npos);
}

TEST_CASE("a class constraint may query a fixed dimension of a slice of a rand queue") {
    const LowerResult r = lower_text(R"(
        module m;
            class C;
                rand int q[$];
                constraint c { q.size() == 3; $size(q[1:$], 2) == 32; }
            endclass
            initial begin automatic C c = new(); void'(c.randomize()); end
        endmodule
    )");
    CHECK(r.diagnostic_text().find("error:") == std::string::npos);
}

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

// LRM 18.8 allows rand_mode on an element of an array; Clotho switches only whole properties, so an element
// is refused at the call, whether the array is dynamic, a queue or fixed, and whether the call is in its
// class, on another object or in a module.
TEST_CASE("rand_mode on an element of an array is refused at the call (LRM 18.8)") {
    const char* const calls[] = {
        "class C; rand int d[]; function void f(); d[0].rand_mode(0); endfunction endclass",
        "class C; rand int d[]; function void f(); this.d[1].rand_mode(1); endfunction endclass",
        "class C; rand int q[$]; function void f(); q[1].rand_mode(0); endfunction endclass",
        "class C; rand int a[2]; function void f(); a[0].rand_mode(0); endfunction endclass",
        "class C; rand int d[]; function int f(); return d[0].rand_mode(); endfunction endclass",
        "class C; rand int a[2][3]; function void f(); a[1][2].rand_mode(0); endfunction endclass",
        "class L; endclass class C; rand L h[]; function void f(); h[0].rand_mode(0); endfunction endclass",
        "class L; endclass class C; rand L h[2]; function void f(); this.h[1].rand_mode(0); endfunction endclass",
    };
    for (const char* call : calls) {
        CAPTURE(call);
        const std::string src = std::string("module m;\n  ") + call + "\n  C c = new;\n  initial c.f();\nendmodule\n";
        const LowerResult r   = lower_text(src);
        const Diagnostic& d =
          clotho::test::check_error(r, ErrorReason::Unsupported, "rand_mode is supported on a whole");
        CHECK(d.code == "E0225");
        CHECK(d.rendered.find(":2:") != std::string::npos);
    }
    // Another object's element, from a method of a class that holds it.
    const LowerResult other = lower_text(R"(
        module m;
            class C; rand int d[]; endclass
            class D;
                C c = new;
                function void g(); c.d[0].rand_mode(0); endfunction
            endclass
            initial begin D e = new; e.g(); end
        endmodule
    )");
    CHECK(clotho::test::check_error(other, ErrorReason::Unsupported, "rand_mode is supported on a whole").code ==
          "E0225");
    // In a module, the element is no longer the object-handle error (E0267).
    const LowerResult m = lower_text(R"(
        module m;
            class C; rand int d[]; endclass
            C c = new;
            initial c.d[0].rand_mode(0);
        endmodule
    )");
    const Diagnostic& d = clotho::test::check_error(m, ErrorReason::Unsupported, "rand_mode is supported on a whole");
    CHECK(d.code == "E0225");
}

// An element of an array of handles that is not `rand` has no mode: the call is for its object (LRM 18.8).
TEST_CASE("rand_mode on an element of a non-rand array of handles switches the object") {
    CHECK(run_capture(R"(
        class L; rand int v; endclass
        class C; L h[]; endclass
        module top;
            C c = new;
            initial begin
                c.h = new[2]; foreach (c.h[i]) c.h[i] = new;
                c.h[0].rand_mode(0);
                $display("%0d %0d", c.h[0].v.rand_mode(), c.h[1].v.rand_mode());
            end
        endmodule
    )") == "0 1\n");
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
    CHECK_MESSAGE(!clotho::test::reports_unsupported(arr), arr.diagnostic_text());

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

// -- Inline constraints (LRM 18.7) -------------------------------------------

// local:: followed by the receiver of the call, or a property in a method of the object,
// names the random variable, also where the block spells it as the caller does.
TEST_CASE("a name of the caller's that reaches a random variable of the object randomized is that variable") {
    CHECK(run_capture(R"(
        module m;
            class C;
                rand int x, y, a[3];
                function int linked();
                    return randomize() with (x) { x == y; y == 7; x == 7; };
                endfunction
                function int element(int k);
                    return randomize() with (x) { x == a[k]; a[k] == 9; };
                endfunction
            endclass
            initial begin
                automatic C c = new;
                automatic int ok = c.linked();
                $display("%0d %0d %0d", ok, c.x, c.y);
                ok = c.element(1);
                $display("%0d %0d %0d", ok, c.x, c.a[1]);
                // A variable that is not random in the call keeps its value.
                c.x.rand_mode(0);
                c.x = 3;
                ok = c.randomize() with { y == local::c.x + 1; };
                $display("%0d %0d %0d", ok, c.x, c.y);
            end
        endmodule
    )") == "1 7 7\n1 9 9\n1 3 4\n");
}

// A call on an object whose class has no constraint block has no solve of its own: what an
// earlier call with inline constraints chose is not stored again.
TEST_CASE("a call without a block draws its variables after one with a block") {
    CHECK(run_capture(R"(
        module m;
            class Plain; rand int x; endclass
            class Holder; rand Plain p = new; rand int x; endclass
            initial begin
                automatic Plain p = new;
                automatic Holder h = new;
                automatic bit same_p = 1, same_h = 1, same_n = 1;
                void'(p.randomize() with { x == 5; });
                void'(h.randomize() with { x == 5; });
                repeat (3) begin
                    void'(p.randomize(x));
                    same_n &= p.x == 5;
                    void'(p.randomize());
                    void'(h.randomize());
                    same_p &= p.x == 5;
                    same_h &= h.x == 5;
                end
                $display("%0d %0d %0d", same_p, same_h, same_n);
            end
        endmodule
    )") == "0 0 0\n");
}

// The values of a call without a block do not depend on the blocks of other calls in the
// design, and a randc variable that some block names keeps its cycle (LRM 18.4.2, 18.14.2).
TEST_CASE("a block elsewhere in the design leaves the values of other calls as they were") {
    const auto design = [](std::string_view elsewhere) {
        return run_capture(fmt::format(R"(
            module m;
                class C;
                    rand bit [15:0] x, a[3];
                    rand bit [15:0] d[];
                    rand C next;
                    function new(bit link = 1); d = new[2]; if (link) next = new(0); endfunction
                endclass
                class Cyclic; randc bit [1:0] n; bit [1:0] seen; endclass
                class Other; rand bit [15:0] y; endclass
                initial begin
                    automatic C c = new;
                    automatic Other o = new;
                    automatic Cyclic k = new;
                    automatic bit [3:0] seen = 0;
                    c.srandom(7);
                    repeat (3) begin
                        void'(c.randomize());
                        $display("%0d %p %p %0d", c.x, c.a, c.d, c.next.x);
                    end
                    repeat (4) begin
                        void'(k.randomize());
                        seen[k.n] = 1;
                    end
                    $display("%b", seen);
                    {}
                end
            endmodule
        )", elsewhere));
    };
    const std::string without = design("");
    CHECK(without == design("if ($test$plusargs(\"never\")) void'(o.randomize() with { y == local::c.x + local::c.a[0] + local::k.n; });"));
    CHECK(without == design("if ($test$plusargs(\"never\")) void'(c.randomize() with { d.size() == 2; x == 1; });"));
}

// Dispatch on a null receiver fails as it does without a block, before the block is read.
TEST_CASE("randomize() with on a null handle is the error of a null handle") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            class C; rand int x; int lim; endclass
            initial begin
                automatic C c = null, d = null;
                $display("returned %0d", c.randomize() with { x == local::d.lim; });
            end
        endmodule
    )");
    CHECK_MESSAGE(run.out.empty(), run.out);
    CHECK_MESSAGE(run.err.find("null") != std::string::npos, run.err);
    CHECK_MESSAGE(run.err.find("cannot be evaluated") == std::string::npos, run.err);
    CHECK(test::design_exit_code(run) != 0);
}

// A name that neither the object nor the caller has is reported for what the object lacks or
// hides (LRM 18.7), and the warning about a caller's variable of the same name is for a name
// that is the object's.
TEST_CASE("the messages about the names of an inline block say which lookup the name took") {
    const auto messages = [](std::string_view block) {
        const test::DesignRun run = test::run_design_captured(fmt::format(R"(
            module m;
                class K; local int hid = 1; endclass
                class Has; int z = 1; endclass
                class C;
                    rand int x; struct packed {{ int len; }} hdr; int arr[2]; K k = new; Has a = new;
                    int b = 3; int idx = 1;
                    static function int go(C o);
                        int two[2] = '{{5, 6}};
                        return o.randomize() with {{ x == two[local::idx]; }};
                    endfunction
                endclass
                C c = new;
                struct {{ int y; }} a;
                int b;
                initial $display("%0d", {});
            endmodule
        )",
                                                                          block));
        return run.err;
    };
    const auto call = [&](std::string_view constraint) {
        return messages(fmt::format("c.randomize() with {{ {}; }}", constraint));
    };
    const auto has = [](const std::string& err, std::string_view message) {
        CHECK_MESSAGE(err.find(message) != std::string::npos, err);
    };
    has(call("x == hdr.lenn"), "no member named 'lenn'");
    has(call("x == arr[k.hid]"), "'hid' is a local member of 'K'");
    has(messages("C::go(c)"), "invalid use of non-static class property 'idx'");
    has(call("x == b"), "randomize-var-shadow");
    const std::string fallback = call("x == a.y");
    CHECK_MESSAGE(fallback.find("randomize-var-shadow") == std::string::npos, fallback);
}

#if !defined(_WIN32)
// With a `with` block, a call with an argument that a write would not reach returns 0, says
// so and assigns nothing (LRM 18.12, 7.4.5; LRM_NOTES 162). A write to a new key of an
// associative array makes the entry (LRM 7.8.7), so such an argument is one the call sets.
TEST_CASE("std::randomize with a block sets only what a write reaches") {
    const test::DesignRun run = test::run_design_captured(R"(
        module top;
          typedef struct { logic [3:0] f; } key_t;
          int a[4], k, v, ok;
          logic [3:0] u;
          int one[string], rows[string][2], fixed_of_maps[2][string];
          int by_struct[key_t];
          int q[$:2];
          key_t key;

          initial begin
            k = 9;
            v = 5;
            ok = std::randomize(a[k], v) with { v == 3; };
            $display("fixed index %0d %0d", ok, v);
            ok = std::randomize(a[u], v) with { v == 3; };
            $display("unknown index %0d %0d", ok, v);
            ok = std::randomize(q[3], v) with { v == 3; };
            $display("queue index %0d %0d %0d", ok, v, q.size());
            ok = std::randomize(fixed_of_maps[k]["n"], v) with { v == 3; };
            $display("key below an index %0d %0d", ok, v);
            key.f = 4'bx;
            ok = std::randomize(by_struct[key], v) with { v == 3; };
            $display("unknown key %0d %0d %0d", ok, v, by_struct.num());
            ok = std::randomize(one["n"]) with { one["n"] > 3; one["n"] < 6; };
            $display("new key %0d %0d %0d", ok, one.num(), one["n"] inside {4, 5});
            ok = std::randomize(rows["n"][1]) with { rows["n"][1] == 5; };
            $display("element of a new key %0d %0d %0d", ok, rows.num(), rows["n"][1]);
            ok = std::randomize(rows["w"]) with { foreach (rows["w"][i]) rows["w"][i] == i + 1; };
            $display("array of a new key %0d %0d %0d", ok, rows["w"][0], rows["w"][1]);
            ok = std::randomize(fixed_of_maps[1]["n"]) with { fixed_of_maps[1]["n"] == 8; };
            $display("new key in an element %0d %0d", ok, fixed_of_maps[1]["n"]);
          end
        endmodule
    )");
    CHECK(run.out == "fixed index 0 5\n"
                     "unknown index 0 5\n"
                     "queue index 0 5 0\n"
                     "key below an index 0 5\n"
                     "unknown key 0 5 0\n"
                     "new key 1 1 1\n"
                     "element of a new key 1 1 5\n"
                     "array of a new key 1 1 2\n"
                     "new key in an element 1 8\n");
    CHECK(occurrences(run.err, "std::randomize() returns 0: an argument cannot be set") == 5);
}
#endif

// `$` and `default` stop at the values of the type that the left operand has by itself. Where
// an item makes the comparison wider and the operand can go past its type, that is warned
// about, also where it is an operation inside another that goes past it (18.5.3).
TEST_CASE("a set in a constraint warns where its values stop short of its left operand") {
    constexpr std::string_view kDollar  = "[-Wdollar-below-value]";
    constexpr std::string_view kDefault = "[-Wdefault-below-value]";
    const auto                 warnings = [](std::string_view constraint) {
        const LowerResult r = lower_text(std::string(R"(
            module m;
                typedef enum bit [3:0] {A, B, C} e_t;
                class C_;
                    rand bit [1:0] a, b;
                    rand bit s;
                    rand e_t e;
                    constraint c { )") + std::string(constraint) +
                                         R"( }
                endclass
                initial begin automatic C_ c = new; void'(c.randomize()); end
            endmodule
        )");
        REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
        return r.diagnostic_text();
    };
    for (const std::string_view wider :
         { "(a + b) inside {[4:$]};", "((a + b) | 2'b0) inside {[4:$]};", "(s ? a + b : a) inside {[4:$]};" }) {
        CAPTURE(wider);
        CHECK(occurrences(warnings(wider), kDollar) == 1);
    }
    CHECK(occurrences(warnings("((a + b) | 2'b0) dist {0 := 1, default :/ 1};"), kDefault) == 1);
    for (const std::string_view exact : { "a inside {[1:$]};",
                                          "(a & b) dist {0 := 1, default :/ 1};",
                                          "e inside {[B:$]};",
                                          "e dist {[B:$] := 1, default :/ 1};" }) {
        CAPTURE(exact);
        const std::string text = warnings(exact);
        CHECK_MESSAGE(text.find("below-value") == std::string::npos, text);
        CHECK_MESSAGE(text.find("-Wcomparison-mismatch") == std::string::npos, text);
    }
}

// Legal, as the variable is referenced (docs/lrm/1011.md), so refused as unsupported.
TEST_CASE("disable soft of some bits of a variable is refused") {
    for (const std::string_view operand : { std::string_view{ "v[0]" }, std::string_view{ "v[2:1]" } }) {
        CAPTURE(operand);
        const LowerResult r = lower_text(std::string("module t;\n"
                                                     "  class C; rand bit [3:0] v;\n"
                                                     "    constraint s { disable soft ") +
                                         std::string(operand) +
                                         "; }\n"
                                         "  endclass\n"
                                         "  initial begin automatic C c = new(); void'(c.randomize()); end\n"
                                         "endmodule\n");
        const Diagnostic& d =
          clotho::test::check_error(r, ErrorReason::Unsupported, "disable soft of some bits of a variable");
        CHECK(d.code == "E0405");
    }
}

// The solver does not ask which soft constraints can hold at some size (clotho#1501), so a
// class whose constraints use the size of a rand array takes none, nor a `disable soft`. The
// report is at the soft constraint and names a constraint that uses the size.
TEST_CASE("a soft constraint is refused in a class that chooses an array size") {
    for (const std::string_view item : { std::string_view{ "soft x == 1;" }, std::string_view{ "disable soft x;" } }) {
        CAPTURE(item);
        // The soft constraint is the base's, the size constraint the derived class's.
        const LowerResult r = lower_text(std::string("module t;\n"
                                                     "  class B; rand int x;\n"
                                                     "    constraint s { ") +
                                         std::string(item) +
                                         " }\n"
                                         "  endclass\n"
                                         "  class D extends B; rand int q[];\n"
                                         "    constraint n { q.size() < 3; }\n"
                                         "  endclass\n"
                                         "  initial begin automatic D d = new(); void'(d.randomize()); end\n"
                                         "endmodule\n");
        const Diagnostic& d =
          clotho::test::check_error(r, ErrorReason::Unsupported, "soft constraints are not supported where");
        CHECK(d.code == "E0405");
        CHECK(d.message.find("clotho#1501") != std::string::npos);
        CHECK(d.message.find(":6 uses that of 'q'") != std::string::npos);
        CHECK(d.rendered.find(":3:") != std::string::npos);
        // So is one of std::randomize, which chooses the size of its own argument.
        const LowerResult scope = lower_text(std::string("module t;\n"
                                                         "  initial begin\n"
                                                         "    int q[$], x;\n"
                                                         "    void'(std::randomize(q, x) with { q.size() < 3; ") +
                                             std::string(item) +
                                             " });\n"
                                             "  end\n"
                                             "endmodule\n");
        CHECK(
          clotho::test::check_error(scope, ErrorReason::Unsupported, "soft constraints are not supported where").code ==
          "E0405");
    }
}

// A handle of a base class can hold an object whose class chooses a size, which a call with
// inline soft constraints does not show: the call then reports and returns 0, leaving the
// variables as they were.
TEST_CASE("a soft constraint fails the call where an unseen derived class chooses an array size") {
    for (const std::string_view item : { std::string_view{ "soft x == 1;" }, std::string_view{ "disable soft x;" } }) {
        CAPTURE(item);
        const clotho::test::Captured r =
          clotho::test::run_capture_both(std::string("module t;\n"
                                                     "  class B; rand int x; endclass\n"
                                                     "  class D extends B; rand int q[];\n"
                                                     "    constraint n { q.size() < 3; }\n"
                                                     "  endclass\n"
                                                     "  initial begin\n"
                                                     "    automatic D d = new();\n"
                                                     "    automatic B b = d;\n"
                                                     "    d.x = 7;\n"
                                                     "    $display(\"%0d\", b.randomize() with { ") +
                                         std::string(item) +
                                         " });\n"
                                         "    $display(\"%0d %0d\", d.x, d.q.size());\n"
                                         "  end\n"
                                         "endmodule\n");
        CHECK(r.out == "0\n7 0\n");
        CHECK(r.err.find("soft constraints are not supported where randomize() chooses") != std::string::npos);
        CHECK(r.err.find("clotho#1501") != std::string::npos);
    }
}
