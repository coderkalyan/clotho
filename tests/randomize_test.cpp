#include <doctest/doctest.h>

#include <fmt/format.h>

#include <cstdio>
#include <string>
#include <string_view>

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

// -- std::randomize with a constraint block (LRM 18.12.1) ---------------------

// "Random" describes a variable, and a name only selects one: whatever name reaches an
// argument's variable when the constraints are solved is that random variable, and every
// other variable is state (LRM_NOTES 162).
TEST_CASE("a name in the block of std::randomize is the argument whose variable it reaches") {
    constexpr std::string_view src = R"(
        module m;
            int v, w, k = 1, a[4];
            bit ok;
            class C;
                int x;
                function bit other(C h); return std::randomize(x) with { h.x > 5; }; endfunction
                function bit own(); return std::randomize(x) with { this.x > 5; }; endfunction
                function bit formal(int x); return std::randomize(this.x) with { this.x > x; this.x < x + 3; }; endfunction
            endclass
            C c = new, d = new;
            function automatic bit refs(ref int r, ref int s);
                return std::randomize(r) with { s > 5; r < 9; r > 5; };
            endfunction
            function automatic bit const_ref(const ref int r);
                return std::randomize(v) with { r > 100; r < 103; };
            endfunction
            function automatic bit copy(input int r);
                return std::randomize(v) with { r > 100; };
            endfunction
            initial begin
                v = 0; ok = refs(v, v); $display("%0d %0d", ok, v inside {[6:8]});
                v = 0; ok = refs(v, w); $display("%0d %0d", ok, v);
                ok = c.own(); $display("%0d %0d", ok, c.x > 5);
                c.x = 0; ok = c.other(c); $display("%0d %0d", ok, c.x > 5);
                c.x = 1; ok = c.other(d); $display("%0d %0d", ok, c.x);
                ok = c.formal(5); $display("%0d %0d", ok, c.x inside {[6:7]});
                ok = const_ref(v); $display("%0d %0d", ok, v inside {[101:102]});
                v = 4; ok = copy(v); $display("%0d %0d", ok, v);
                ok = std::randomize(a[1]) with { a[k] > 5; a[k] < 9; }; $display("%0d %0d", ok, a[1] inside {[6:8]});
                ok = std::randomize(a[k]) with { a[1] > 50; a[k] < 53; }; $display("%0d %0d", ok, a[1] inside {[51:52]});
                k = 2; a[1] = 7; ok = std::randomize(a[1]) with { a[k] > 5; }; $display("%0d %0d", ok, a[1]);
                ok = std::randomize(a[k], a[1]) with { a[2] == 3; a[1] == 4; }; $display("%0d %0d %0d", ok, a[2], a[1]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1\n0 0\n1 1\n1 1\n0 1\n1 1\n1 1\n0 4\n1 1\n1 1\n0 7\n1 3 4\n");
}

// The arguments are the set of random variables (18.11): a variable given twice, or a whole
// array with an element of it, is one.
TEST_CASE("arguments of std::randomize that are one variable are one variable of its block") {
    constexpr std::string_view src = R"(
        module m;
            int v, w, b[3], q[$] = '{0, 0, 0};
            logic [31:0] g[$] = '{0, 0, 0};
            bit ok;
            function automatic bit differ(ref int r, ref int s);
                return std::randomize(r, s) with { r != s; };
            endfunction
            initial begin
                ok = std::randomize(v, v) with { v < 3; v >= 0; }; $display("%0d %0d", ok, v inside {[0:2]});
                v = 7; ok = differ(v, v); $display("%0d %0d", ok, v);
                ok = differ(v, w); $display("%0d %0d", ok, v != w);
                ok = std::randomize(b, b[1]) with { b[1] == 5; b[0] == b[1] + 1; }; $display("%0d %0d %0d", ok, b[0], b[1]);
                g[2] = 'x; // the old value of an argument is not read
                ok = std::randomize(g, g[1]) with { foreach (g[i]) g[i] < 4; }; $display("%0d %0d", ok, g[2] < 4);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1\n0 7\n1 1\n1 6 5\n1 1\n");
}

// Storage decides, however it is named: a hierarchical name, a field of a packed struct
// reached through a `ref`, a union member of the same type, or `ref` ports on one variable.
TEST_CASE("the block of std::randomize reads an argument's storage under any name") {
    constexpr std::string_view src = R"(
        typedef struct packed { bit [3:0] kind; bit [3:0] len; } hdr_t;
        module sub(ref int r, ref int s);
            initial begin
                bit ok;
                #1;
                ok = std::randomize(r) with { s == 6; }; $display("%0d %0d", ok, r);
                ok = std::randomize(r, s) with { r != s; }; $display("%0d", ok);
            end
        endmodule
        module m;
            int g, v, shared;
            hdr_t h;
            bit [3:0] n;
            union { int a; int b; } u;
            bit ok;
            sub ports(shared, shared);
            function automatic bit field(ref hdr_t r, ref bit [3:0] s);
                return std::randomize(r, s) with { r.kind == 3; s == r.kind + 1; };
            endfunction
            initial begin
                g = 0; ok = std::randomize(g) with { m.g > 0; m.g < 2; }; $display("%0d %0d", ok, g);
                ok = std::randomize(g, v) with { m.g > 3; m.g < v; v < 6; }; $display("%0d %0d %0d", ok, g, v);
                ok = std::randomize(g) with { m.g inside {[7:7]}; $countones(m.g) == 3; }; $display("%0d %0d", ok, g);
                ok = field(h, n); $display("%0d %0d %0d", ok, h.kind, n);
                ok = std::randomize(u.a) with { u.b == 7; }; $display("%0d %0d", ok, u.a);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1\n1 4 5\n1 7\n1 3 4\n1 7\n1 6\n0\n");
}

// A read that reaches part of an argument, or an argument as another type or wider than a
// constraint takes, is never read as state: the run stops.
TEST_CASE("std::randomize stops where its block reaches part of an argument") {
    const auto stops = [](std::string_view design) {
        const test::DesignRun run = test::run_design_captured(design);
        CHECK_MESSAGE(run.err.find("reaches an argument of std::randomize()") != std::string::npos, run.err);
    };
    stops("module m; union { int i; bit [7:0] b; } u;"
          " initial void'(std::randomize(u.i) with { u.b == 7; }); endmodule");
    stops("module m; bit [127:0] w; function automatic bit f(ref bit [127:0] r);"
          " return std::randomize(r) with { r[0] == 1; }; endfunction initial void'(f(w)); endmodule");
    stops("module m; int d[] = new[2]; initial void'(std::randomize(d) with { m.d.size() == 2; }); endmodule");
}

// An input or output port is another variable than its connection (LRM 23.3.3), though the
// two may be stored as one: a name of the block reads the variable it names, which is the
// argument only if it is that variable or a `ref` to it.
TEST_CASE("the block of std::randomize takes a value port for a variable of its own") {
    constexpr std::string_view names = R"(
        interface ifc; int v; endinterface
        module pin(input int i, output int o);
            virtual ifc vif;
            function automatic void go(input int want);
                bit ok;
                ok = std::randomize(o) with { o == want; };
                $display("%0d %0d", ok, o);
            endfunction
        endmodule
        module two(input int i);
            int unused;
            pin leaf(.i(i), .o(unused));
        endmodule
        module gen(input int cur, output int next);
            bit ok;
            initial begin next = 3; #1; ok = std::randomize(next) with { next == cur + 1; }; $display("%0d %0d", ok, next); end
        endmodule
        module m;
            int v, w, count, out;
            bit ok;
            ifc i0();
            virtual ifc vi = i0;
            two t(.i(v));
            gen g(.next(count), .cur(count));
            pin p(.i(w), .o(out));
            initial begin
                v = 3; w = 3; i0.v = 7; p.vif = i0; #2;
                ok = std::randomize(v) with { t.leaf.i == 9; }; $display("%0d %0d", ok, v);
                ok = std::randomize(v) with { v == t.i + 4 && w == 3 && vi.v == 7; }; $display("%0d %0d", ok, v);
                p.go(out + 1);
                p.o = 0; p.vif.v = 5; ok = std::randomize(w) with { w == p.i + p.vif.v; }; $display("%0d %0d", ok, w);
            end
        endmodule
    )";
    CHECK(run_capture(names) == "1 4\n0 3\n1 7\n1 1\n1 8\n");
}

// Through a `ref`, two variables are told apart by where they are stored, so a port shares no
// storage with a variable that reaches a `ref` formal or port by any route.
TEST_CASE("the block of std::randomize tells a ref's variable from a port connected to it") {
    constexpr std::string_view src = R"(
        package pk;
            function automatic void f(const ref int r, ref int v);
                bit ok = std::randomize(v) with { r == 9; };
                $display("%0d %0d", ok, v);
            endfunction
        endpackage
        class C;
            function new(const ref int r, ref int v);
                pk::f(r, v);
            endfunction
        endclass
        class V;
            function new(int x);
            endfunction
        endclass
        module pin(input int i);
        endmodule
        module by_port(ref int r);
            bit ok;
            initial begin
                #2; ok = std::randomize(r) with { m.p5.i == 9; }; $display("%0d %0d", ok, r);
            end
        endmodule
        module m;
            int a1, a2, a3, a4, a5, a6, a7, a8, a9, w, alone = 3; // only a production passes `alone`
            bit ok;
            C c;
            assign w = a1;
            pin p1(.i(a1)), p2(.i(a2)), p3(.i(a3)), p4(.i(a4)), p5(.i(a5));
            pin p6(.i(a6)), p7(.i(a7)), p8(.i(a8)), p9(.i(a9));
            class Extends extends C(p6.i, a6);
            endclass
            class Defaulted;
                function new(const ref int r = p7.i);
                    pk::f(r, a7);
                endfunction
            endclass
            class Implicit extends Defaulted;
            endclass
            function automatic int number(const ref int r);
                pk::f(r, a8);
                return 0;
            endfunction
            class Nested extends V(number(p8.i));
            endclass
            Extends extended;
            Implicit implicit;
            Nested nested;
            by_port b(.r(a5));
            function automatic void argument(ref int r);
                ok = std::randomize(r) with { p1.i == 9; }; $display("%0d %0d", ok, r);
            endfunction
            function automatic void by_default(const ref int r = p3.i);
                pk::f(r, a3);
            endfunction
            function automatic void itself(ref int r);
                ok = std::randomize(a1) with { r == 9; }; $display("%0d %0d", ok, a1);
            endfunction
            initial begin
                a1 = 3; a2 = 3; a3 = 3; a4 = 3; a5 = 3; a6 = 3; a7 = 3; a8 = 3; a9 = 3; #1;
                pk::f(p1.i, a1);
                pk::f(w, a1);
                argument(a1);
                c = new(p2.i, a2);
                by_default();
                extended = new;
                implicit = new;
                nested = new;
                randsequence(main)
                    main : through(alone) { pk::f(p9.i, a9); };
                    void through(const ref int r) : { pk::f(r, a4); };
                endsequence
                #2 itself(a1);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "0 3\n0 3\n0 3\n0 3\n0 3\n0 3\n0 3\n0 3\n0 3\n0 3\n0 3\n1 9\n");

    // The only block of a design may be an argument of a base class's constructor.
    constexpr std::string_view in_base = R"(
        module by_port(ref int r);
        endmodule
        module m;
            int v, w;
            by_port b(.r(v));
            class V;
                function new(int ok);
                    $display("%0d %0d", ok, w);
                endfunction
            endclass
            class W extends V(std::randomize(w) with { b.r == 3; w == 4; });
            endclass
            W h;
            initial begin
                v = 3;
                h = new;
            end
        endmodule
    )";
    CHECK(run_capture(in_base) == "1 4\n");
}

TEST_CASE("foreach over the bits of an argument of std::randomize reads none of them") {
    constexpr std::string_view src = R"(
        module m;
            class C;
                bit [7:0] v, w;
                function void go();
                    bit ok = std::randomize(v, w) with { foreach (v[i]) v[i] == (i % 2 == 0); w == ~v; };
                    $display("%0d %b %b", ok, v, w);
                endfunction
            endclass
            C c = new;
            bit [3:0] n;
            function automatic bit through(ref bit [3:0] r);
                return std::randomize(r) with { foreach (r[i]) r[i] == (i < 2); };
            endfunction
            initial begin
                bit ok;
                c.go();
                ok = through(n); $display("%0d %b", ok, n);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 01010101 10101010\n1 0011\n");
}

// `local::` appears only within an inline constraint block (LRM A.10 footnote 48).
TEST_CASE("local:: among the arguments of randomize is an error") {
    for (const std::string_view call :
         { "std::randomize(local::x)", "std::randomize(a[local::x])", "o.randomize(local::x)" }) {
        CAPTURE(call);
        const LowerResult r = lower_text("class C; rand int x; endclass module m; int x, a[2]; C o = new;"
                                         " initial void'(" +
                                         std::string(call) + "); endmodule");
        clotho::test::check_error(r, ErrorReason::Illegal, "not allowed here");
    }
}

// An argument whose index is invalid is no variable to set, so the call returns 0 and assigns
// nothing; a new key of an associative array is a variable it creates (LRM_NOTES 162).
TEST_CASE("std::randomize with a block and an invalid argument index") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            int a[4], d[] = new[2], q[$], aa[int], k = 9, w = 7;
            int full[$:1] = '{1, 2};
            integer x = 'x;
            bit ok;
            initial begin
                ok = std::randomize(w, a[k]) with { w > 100; }; $display("%0d %0d", ok, w);
                ok = std::randomize(a[x]) with { w == 7; }; $display("%0d", ok);
                ok = std::randomize(d[2]) with { w == 7; }; $display("%0d", ok);
                ok = std::randomize(q[1]) with { w == 7; }; $display("%0d", ok);
                ok = std::randomize(full[2]) with { w == 7; }; $display("%0d", ok); // no room to append
                ok = std::randomize(full[1]) with { full[1] == 4; }; $display("%0d %0d", ok, full[1]);
                ok = std::randomize(aa[3]) with { aa[3] == 5; }; $display("%0d %0d %0d", ok, aa.size(), aa[3]);
            end
        endmodule
    )");
    CHECK(run.out == "0 7\n0\n0\n0\n0\n1 4\n1 1 5\n");
    CHECK_MESSAGE(run.err.find("the index of an argument is invalid") != std::string::npos, run.err);
}

// Each shape of argument is solved element by element, and keeps its size; a `ref` to an
// array argument is that array.
TEST_CASE("the block of std::randomize constrains arrays, members and enums") {
    constexpr std::string_view src = R"(
        typedef enum { RED, GREEN, BLUE } color_t;
        module m;
            int mt[2][3], rv[3:0], d[] = new[4], v, st[3] = '{1, 2, 3};
            struct { int f; int g[2]; } s;
            struct packed { bit [3:0] hi; bit [3:0] lo; } pk;
            color_t col;
            bit ok;
            function automatic bit by_ref(ref int r[]);
                return std::randomize(d) with { foreach (r[k]) r[k] == k; };
            endfunction
            initial begin
                ok = std::randomize(mt) with { foreach (mt[x, y]) mt[x][y] == x * 10 + y; }; $display("%0d %p", ok, mt);
                ok = std::randomize(rv) with { foreach (rv[k]) rv[k] == k; }; $display("%0d %0d %0d", ok, rv[3], rv[0]);
                ok = std::randomize(d) with { d[0] == 5; foreach (d[k]) if (k > 0) d[k] == d[k-1] + 1; };
                $display("%0d %p", ok, d);
                ok = std::randomize(s.f, s.g) with { s.f == 1; s.g[0] == 2; s.g[1] == s.g[0] + 1; };
                $display("%0d %0d %0d %0d", ok, s.f, s.g[0], s.g[1]);
                ok = std::randomize(col, pk) with { col != RED; col != BLUE; pk.hi == 3; pk.lo == pk.hi + 1; };
                $display("%0d %s %h", ok, col.name(), pk);
                ok = std::randomize(v) with { foreach (st[i]) v > st[i]; v < 5; }; $display("%0d %0d", ok, v);
                ok = by_ref(d); $display("%0d %p", ok, d);
                ok = std::randomize(mt[1]) with { foreach (mt[1][j]) mt[1][j] == 7 + j; }; $display("%0d %p", ok, mt[1]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 '{'{0, 1, 2}, '{10, 11, 12}}\n1 3 0\n1 '{5, 6, 7, 8}\n1 1 2 3\n1 GREEN 34\n"
                              "1 4\n1 '{0, 1, 2, 3}\n1 '{7, 8, 9}\n");
}

// The call writes its arguments, so a block that names one waits only for the state it reads.
TEST_CASE("an argument named in the block of std::randomize is not a read of the call") {
    constexpr std::string_view src = R"(
        module m;
            int b, x, y, d[] = new[3];
            int star, comb, arr;
            always @* begin
                star++;
                if (star < 20) void'(std::randomize(x) with { x > b; x < b + 5; });
            end
            always_comb begin
                comb++;
                if (comb < 20) void'(std::randomize(y) with { y > b; y < b + 5; });
            end
            always @* begin
                arr++;
                if (arr < 20) void'(std::randomize(d) with { foreach (d[i]) d[i] inside {[b : b + 100]}; });
            end
            initial begin
                #1 b = 10;
                #1 b = 20;
                #1 $display("%0d %0d %0d %0d %0d", star, comb, arr, x > b, y > b);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "2 3 2 1 1\n");
}

// A name that reaches an argument's variable where only state can stand, as an index or a
// size, is known only in the call, which stops.
TEST_CASE("std::randomize stops where its block reads an argument as state through another name") {
    const auto stops = [](std::string_view constraint) {
        const test::DesignRun run = test::run_design_captured(fmt::format(R"(
            module m;
                int k, a[4], d[] = new[2];
                function automatic bit f(ref int r, ref int e[]);
                    return std::randomize(k, d) with {{ {}; }};
                endfunction
                initial void'(f(k, d));
            endmodule
        )",
                                                                          constraint));
        CHECK_MESSAGE(run.err.find("reaches an argument of std::randomize()") != std::string::npos, run.err);
    };
    stops("a[r] == 1");
    stops("e.size() > 1");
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
          constraint k { soft x == 1; }
        endclass
        class D extends B;
        endclass
        initial begin
          automatic D d = new();
        end
    endmodule
    )");
    const Diagnostic& d = clotho::test::check_error(r, ErrorReason::Unsupported, "soft constraints are not supported");
    CHECK(d.code == "E0405");
}

// A virtual method that calls randomize() reaches the class's randomization body through the
// call, so the body is built inside the method's lowering. A refusal in the class's constraint
// is an error at the constraint: the method does not become a run-time fatal stub, and the
// body is not left without code.
TEST_CASE("an unsupported constraint is an error at the constraint when a virtual method calls randomize()") {
    const LowerResult r = lower_text(R"(module t;
  class P; rand bit [7:0] s, t; constraint c { unique { s, t }; } endclass
  class B; virtual function int f(); return 0; endfunction endclass
  class M extends B; P d; virtual function int f(); return d.randomize(); endfunction endclass
  M m = new;
  initial $display("hi");
endmodule
)");
    const Diagnostic& d =
      clotho::test::check_error(r, ErrorReason::Unsupported, "unique constraints are not supported");
    CHECK(d.code == "E0405");
    CHECK(d.rendered.find(":2:") != std::string::npos);
    CHECK(r.diagnostic_text().find("fatal stub") == std::string::npos);
}

// Two virtual methods that call randomize() of one class reach its body once, so the refusal is
// reported once, at the constraint.
TEST_CASE("an unsupported constraint is reported once when two virtual methods call randomize()") {
    const LowerResult r = lower_text(R"(module t;
  class P; rand bit [7:0] s, t; constraint c { unique { s, t }; } endclass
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
    clotho::test::check_error(r, ErrorReason::Unsupported, "unique constraints are not supported");
    CHECK(std::ranges::count_if(r.diagnostics, [](const Diagnostic& d) {
              return d.message.find("unique constraints are not supported") != std::string::npos;
          }) == 1);
}

// A refused constraint that a derived class inherits is reported once, not once per class that
// inherits it: each class lowers the base's constraint, and each lowering records the refusal.
TEST_CASE("an unsupported constraint of a base class is reported once across its derived classes") {
    const LowerResult r = lower_text(R"(module t;
  class P; rand bit [7:0] s; constraint c { soft s == 1; } endclass
  class D1 extends P; endclass
  class D2 extends P; endclass
  class D3 extends P; endclass
  D1 d1 = new; D2 d2 = new; D3 d3 = new;
  initial begin void'(d1.randomize()); void'(d2.randomize()); void'(d3.randomize()); end
endmodule
)");
    clotho::test::check_error(r, ErrorReason::Unsupported, "soft constraints are not supported");
    CHECK(std::ranges::count_if(r.diagnostics, [](const Diagnostic& d) {
              return d.message.find("soft constraints are not supported") != std::string::npos;
          }) == 1);
}

// The same refused constraint of a package class, reached from two tops, is reported once.
TEST_CASE("an unsupported constraint of a package class is reported once across two tops") {
    const LowerResult r = lower_text(R"(package k;
  class P; rand bit [7:0] s, t; constraint c { unique { s, t }; } endclass
  class M; P d; virtual function int f(); return d.randomize(); endfunction endclass
endpackage
module t1; k::M m = new; initial $display("a"); endmodule
module t2; k::M m = new; initial $display("b"); endmodule
)");
    clotho::test::check_error(r, ErrorReason::Unsupported, "unique constraints are not supported");
    CHECK(std::ranges::count_if(r.diagnostics, [](const Diagnostic& d) {
              return d.message.find("unique constraints are not supported") != std::string::npos;
          }) == 1);
}

// Refusals of different constraints, each in its own class, are all reported: the dedupe is by place.
TEST_CASE("refusals of different constraints in different classes are each reported once") {
    const LowerResult r = lower_text(R"(module t;
  class P; rand bit [7:0] s; constraint c { soft s == 1; } endclass
  class Q; rand bit [7:0] s, t; constraint c { unique { s, t }; } endclass
  class D extends P; endclass
  class E extends Q; endclass
  D d = new; E e = new;
  initial begin void'(d.randomize()); void'(e.randomize()); end
endmodule
)");
    for (const std::string_view needle : { std::string_view{ "soft constraints are not supported" },
                                           std::string_view{ "unique constraints are not supported" } }) {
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
    constraint a { soft s == 1; }
    constraint b { unique { s, t }; }
  endclass
  class D extends P; endclass
  D d = new;
  initial void'(d.randomize());
endmodule
)");
    for (const std::string_view needle : { std::string_view{ "soft constraints are not supported" },
                                           std::string_view{ "unique constraints are not supported" } }) {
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

// Each construct that the solver does not support is a compile error at its own line,
// whether or not the class is randomized, so that no constraint is dropped silently
// (PRINCIPLES.md).
TEST_CASE("unsupported constraint forms are compile errors at their line") {
    const auto refused = [](std::string_view item, std::string_view message, std::string_view code) {
        const LowerResult r = lower_text(
          std::string(
            "module m;\n"
            "  class N; rand int v; endclass\n"
            "  class C;\n"
            "    rand bit [3:0] x, y; rand N h; int q[$]; randc bit [1:0] r; rand int dyn[]; rand int dq[$];\n"
            "    rand bit [3:0] a[2]; static rand bit [3:0] s; rand bit [64:0] w; int st[2]; bit kk; string str; rand "
            "bit signed [3:0] sg; int sv; int unsigned us; logic [3:0] la[2]; logic [3:0] lq[$]; real rv;\n"
            "    static rand bit [3:0] sa[2]; rand N hs[2]; rand bit [64:0] wa[2]; rand bit [3:0] m[2][2]; static rand "
            "int sd[];\n"
            "    constraint k { ") +
          std::string(item) +
          " }\n    function bit f(); return 1; endfunction\n  endclass\n"
          "  initial begin automatic C c = new(); end\nendmodule\n");
        CAPTURE(item);
        const Diagnostic& d = clotho::test::check_error(r, ErrorReason::Unsupported, message);
        CHECK(d.code == code);
        CHECK(d.rendered.find(":7:") != std::string::npos);
    };
    refused("soft x == 1;", "soft constraints are not supported", "E0405");
    refused("x dist {1 := 1, 2 := 2};", "dist constraints are not supported", "E0405");
    refused("solve x before y; x < y;", "solve ... before is not supported", "E0405");
    refused("disable soft x;", "disable soft is not supported", "E0405");
    refused("x inside {st};", "inside over an array, queue or string is not supported in a constraint", "E0405");
    refused("(4'd5 inside {la}) -> x == 3;",
            "inside over an array, queue or string is not supported in a constraint",
            "E0405");
    refused(
      "(x inside {la}) -> y == 3;", "inside over an array, queue or string is not supported in a constraint", "E0405");
    refused("y inside {lq};", "inside over an array, queue or string is not supported in a constraint", "E0405");
    refused("(kk ? 4'd5 : 4'd9) inside {[4'd8 +/- 4'd1]};", "a tolerance range in a constraint is not supported", "E0405");
    refused(
      "(kk ? 5 : 9) inside {st};", "inside over an array, queue or string is not supported in a constraint", "E0405");
    refused("x == 1 -> soft y == 2;", "soft constraints are not supported", "E0405");
    refused("if (x == 1) { unique {x, y}; }", "unique constraints are not supported", "E0405");
    refused("if (x == 1) y == 2; else x inside {st};",
            "inside over an array, queue or string is not supported in a constraint",
            "E0405");
    refused("if (rv) y == 2;", "a constraint over a value that is not integral is not supported", "E0413");
    refused(
      "(x inside {st}) || y == 1;", "inside over an array, queue or string is not supported in a constraint", "E0405");
    refused(
      "if (x inside {st}) y == 1;", "inside over an array, queue or string is not supported in a constraint", "E0405");
    refused("y inside {[0 : (x inside {st})]};",
            "inside over an array, queue or string is not supported in a constraint",
            "E0405");
    refused(
      "x == 1 -> x inside {st};", "inside over an array, queue or string is not supported in a constraint", "E0405");
    refused("if (x == 1) x inside {st}; else y == 2;",
            "inside over an array, queue or string is not supported in a constraint",
            "E0405");
    refused("x inside {[4 +/- 1]};", "a tolerance range in a constraint is not supported", "E0405");
    refused("(x inside {[4 +/- 1]}) == 1;", "a tolerance range in a constraint is not supported", "E0405");
    refused("y inside {[0 : (x inside {[4 +/- 1]})]};", "a tolerance range in a constraint is not supported", "E0405");
    refused(
      "if (x == 1) x inside {[4 +/- 1]}; else y == 2;", "a tolerance range in a constraint is not supported", "E0405");
    refused("foreach (st[i]) soft x == 1;", "soft constraints are not supported", "E0405");
    refused("unique { x, y };", "unique constraints are not supported", "E0405");
    refused("x == (y ** 2);", "** in a constraint is not supported", "E0406");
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
    refused("a == a;", "a whole random array in a constraint is not supported", "E0412");
    refused("x == a[y];", "a random index in a constraint is not supported", "E0412");
    refused("a[y] == 1;", "a random index in a constraint is not supported", "E0412");
    refused("foreach (st[i]) a[y] > i;", "a random index in a constraint is not supported", "E0412");
    refused("x[y] == 1;", "a random index in a constraint is not supported", "E0412");
    refused("x == a[a[0]];", "a random index in a constraint is not supported", "E0412");
    refused("foreach (a[i]) a[a[i]] == i;", "a random index in a constraint is not supported", "E0412");
    refused("m[0] == m[1];", "a whole random array in a constraint is not supported", "E0412");
    refused("wa[0] == 1;", "a constraint over a vector wider than 64 bits is not supported", "E0416");
    refused("x inside {a};", "inside over an array, queue or string is not supported in a constraint", "E0405");
    refused("a.sum() == 4'd1;", "a function call in a constraint is not supported", "E0407");
    refused("unique {a};", "unique constraints are not supported", "E0405");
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

    const auto scope = [](std::string_view call) {
        return reject(fmt::format("module m;\n  class C; rand int x; endclass\n"
                                  "  initial begin automatic C h = new(); automatic int d[]; automatic int v;\n"
                                  "    void'(std::{}); end\nendmodule\n",
                                  call));
    };
    const auto has = [](const std::string& err, std::string_view message) {
        CHECK_MESSAGE(err.find(message) != std::string::npos, err);
    };
    has(scope("randomize(h, v) with { v > 4; }"), "with a class handle argument are not supported");
    has(scope("randomize(d) with { d.size() == 3; }"), "size() of an array argument");
    has(scope("randomize(d) with { $size(d) == 3; }"), "size() of an array argument");
    has(scope("randomize(v[3]) with { v > 4; }"), "with a part of a packed value as argument");
    const auto block = [](std::string_view body) {
        return reject(fmt::format(
          "module m;\n  int a[2], b[2], aa[int], n[int][2]; int k; struct {{ int f; int g; }} s, t, r[int];\n"
          "  initial void'(std::{});\nendmodule\n",
          body));
    };
    has(block("randomize(s.f) with { s == t; }"), "reads a whole array or struct that may hold an argument");
    has(block("randomize(a[1]) with { a == b; }"), "reads a whole array or struct that may hold an argument");
    has(block("randomize(aa[1]) with { aa[k] == 0; }"), "other than as that element, by its own name");
    has(block("randomize(aa[k]) with { aa[k] == 0; }"), "whose key is not an integer constant");
    has(block("randomize(n[k][1]) with { k == 0; }"), "whose key is not an integer constant");
    has(block("randomize(r[k].f) with { k == 0; }"), "whose key is not an integer constant");
    has(block("randomize(aa[1], aa[2]) with { aa[1] == 1; }"), "where two arguments may be parts of one variable");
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

// What a constraint may not do with a rand dynamic array or queue: reduce it, take it as a set, read
// one of another object, or use the size of one of class handles.
TEST_CASE("a use of a rand dynamic array or queue that nothing solves is refused in a constraint") {
    const std::pair<std::string_view, std::string_view> cases[] = {
        { "d.sum() == 3;", "E0407" },
        { "y inside {d};", "E0405" },
        { "h.d.size() == 3;", "E0409" },
        { "h.d[0] == 3;", "E0409" },
        { "foreach (h.d[i]) y != i;", "E0409" },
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
    const Diagnostic& d = clotho::test::check_error(r, ErrorReason::Unsupported, "soft constraints are not supported");
    CHECK(d.code == "E0405");
    CHECK(d.rendered.find(":5:") != std::string::npos);
    CHECK(r.diagnostic_text().find("fatal stub") == std::string::npos);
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

// A name of the caller's that reaches a rand variable of the call is linked to it or, where
// it cannot be, stops the run: it is never read as a value the call is changing.
TEST_CASE("a name of the caller's that reaches a variable of the call stops the run where it cannot be linked") {
    const auto stops = [](std::string_view members, std::string_view call, std::string_view message) {
        const test::DesignRun run = test::run_design_captured(fmt::format(R"(
            module m;
                class Inner; rand int v; endclass
                class C;
                    {}
                    function int go(C c);
                        return {};
                    endfunction
                endclass
                initial begin
                    automatic C c = new;
                    $display("returned %0d", c.go(c));
                end
            endmodule
        )", members, call));
        CHECK_MESSAGE(run.out.empty(), run.out);
        CHECK_MESSAGE(run.err.find(message) != std::string::npos, run.err);
        CHECK(test::design_exit_code(run) == 1);
    };
    // A contained object takes part in the call.
    stops("rand int x; rand Inner e = new;",
          "c.randomize() with { x == c.e.v; }",
          "'v' is a rand variable of another object that this call randomizes");
    // The size and the elements of a dynamic array of the object, by a name of the caller's.
    stops("rand int q[$]; rand int x;",
          "randomize() with (x) { x == q.size(); }",
          "'q' is a rand variable of the object randomized");
    stops("rand int q[$]; rand int x; function new; q = '{1, 2}; endfunction",
          "randomize() with (x) { foreach (q[i]) x != q[i]; }",
          "'q' is a rand variable of the object randomized");
    stops("rand int q[$]; rand int x; function new; q = '{1, 2}; endfunction",
          "randomize() with (x) { x == q[0]; }",
          "'q' is a rand array of the object randomized");
    stops("randc bit [1:0] n; rand bit [1:0] x;",
          "randomize() with (x) { x == n; }",
          "'n' is a randc variable of the object randomized");
    // The size of an array of handles is random, though nothing chooses it.
    stops("rand Inner q[$]; rand int x;",
          "randomize() with (x) { x == q.size(); }",
          "'q' is a rand variable of the object randomized");
    // In an index only a state value can stand.
    stops("rand int i; rand int x; int a[2];",
          "randomize() with (x) { x == a[i]; }",
          "'i' is a rand variable of the object randomized");
    // A `ref` formal (13.5.2) reaches whatever variable it refers to.
    const auto through_ref = [&](std::string_view members,
                                 std::string_view formal,
                                 std::string_view actual,
                                 std::string_view block,
                                 std::string_view message) {
        stops(fmt::format(
                "{} function int f(ref {}); return randomize() with {{ {} }}; endfunction", members, formal, block),
              fmt::format("f({})", actual),
              message);
    };
    through_ref("rand int x; rand Inner e = new;",
                "int r",
                "c.e.v",
                "x == r;",
                "'r' is a rand variable of another object that this call randomizes");
    through_ref("rand int q[$]; rand int x; function new; q = '{1, 2}; endfunction",
                "int r",
                "q[1]",
                "x == r;",
                "'r' refers to an element of a rand dynamic array");
    through_ref(
      "rand int q[$]; rand int x;", "int r[$]", "q", "x == r.size();", "'r' is a rand variable of the object");
    through_ref("rand int q[$]; rand int x; function new; q = '{1, 2}; endfunction",
                "int r[$]",
                "q",
                "foreach (r[i]) x != r[i];",
                "'r' is a rand variable of the object randomized");
    through_ref(
      "static rand int s; rand int x;", "int r", "s", "x == r;", "static rand variable of the object randomized");
    through_ref("randc bit [1:0] n; rand bit [1:0] x;",
                "bit [1:0] r",
                "n",
                "x == r;",
                "'r' is a randc variable of the object randomized");
    through_ref("rand int i; rand int x; int a[2];",
                "int r",
                "i",
                "x == a[r];",
                "'r' is a rand variable of the object randomized");
    // An element of a queue that wraps in its buffer, and one of an object among many.
    through_ref("rand int q[$]; rand int x; function new; q = '{1, 2, 3, 4}; void'(q.pop_front()); "
                "q.push_back(5); endfunction",
                "int r",
                "q[3]",
                "x == r;",
                "'r' refers to an element of a rand dynamic array");
    through_ref("rand int x; rand Inner e[4]; function new; foreach (e[i]) e[i] = new; endfunction",
                "int r",
                "c.e[2].v",
                "x == r;",
                "'r' is a rand variable of another object that this call randomizes");
    // An array read whole.
    through_ref("rand int x; rand bit [3:0] a[2];",
                "bit [3:0] r[2]",
                "a",
                "x == $countones(r);",
                "'r' is a rand variable of the object randomized");
}

// The same names are the object's random variables where the object is the one randomized
// (LRM 18.7.1), and state where the call does not randomize it.
TEST_CASE("a name of the caller's that reaches a random variable of the object randomized is that variable") {
    CHECK(run_capture(R"(
        module m;
            class Inner; rand int v; endclass
            class C;
                rand int x, y, a[3];
                rand Inner e = new;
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
                // A variable that is not random in the call keeps its value, and so does a
                // contained object that the call leaves out.
                c.x.rand_mode(0);
                c.x = 3;
                ok = c.randomize() with { y == local::c.x + 1; };
                $display("%0d %0d %0d", ok, c.x, c.y);
                c.e.v = 5;
                c.x.rand_mode(1);
                ok = c.randomize(x) with { x == local::c.e.v; };
                $display("%0d %0d %0d", ok, c.x, c.e.v);
            end
        endmodule
    )") == "1 7 7\n1 9 9\n1 3 4\n1 5 5\n");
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
