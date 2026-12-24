#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module and return everything it wrote to stdout. The functions under
// test are exercised from an `initial` block that reports results with $display,
// so the captured text is the observable behavior (mirrors case_test.cpp).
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

// Lower and return the rendered diagnostics; ok must be false (a rejected design).
std::string reject(std::string_view source) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    return r.diagnostic_text();
}

} // namespace

// A combinational process re-triggers when a signal read INSIDE a called function
// changes — sensitivity descends into the callee body (13.4, 9.2.2.2).
TEST_CASE("always_comb sensitivity includes signals read inside a function") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a, g, y;
            function [7:0] f(input [7:0] x); f = x + g; endfunction
            always_comb y = f(a);
            initial begin
                a = 8'd1; g = 8'd10; #1; $display("%0d", y);
                g = 8'd20; #1; $display("%0d", y);
                a = 8'd5; #1; $display("%0d", y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "11\n21\n25\n");
}

// A continuous assign is sensitive only to the operands of its RHS (LRM 10.3.2);
// the function-body contribution is an always_comb-only rule (9.2.2.2.2). So the
// same `f(a)` reading module signal g does NOT re-evaluate y when g alone
// changes — only a change to the argument a does. Contrast the always_comb case
// above (11/21/25). Verified vs iverilog.
TEST_CASE("continuous assign is not sensitive to signals read inside a function") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a, g, y;
            function [7:0] f(input [7:0] x); f = x + g; endfunction
            assign y = f(a);
            initial begin
                a = 8'd1; g = 8'd10; #1; $display("%0d", y);
                g = 8'd20; #1; $display("%0d", y);
                a = 8'd5; #1; $display("%0d", y);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "11\n11\n25\n");
}

// A static local with an initializer needs once-at-time-zero initialization,
// which is not modeled; reject it rather than re-init on every call.
// A static local's initializer runs once before time zero (LRM 13.4.2), not per
// call: the counter persists and increments across calls; an automatic local
// re-inits each call.
TEST_CASE("static local initializer runs once at time zero") {
    constexpr std::string_view src = R"(
        module m;
            function int counter();
                static int c = 100;
                c = c + 1;
                return c;
            endfunction
            function automatic int fresh();
                int a = 5;
                a = a + 1;
                return a;
            endfunction
            initial begin
                $display("%0d %0d %0d", counter(), counter(), counter());
                $display("%0d %0d", fresh(), fresh());
            end
        endmodule
    )";
    CHECK(run_capture(src) == "101 102 103\n6 6\n");
}

// Short-circuit `&&` / `||` must not evaluate the right operand when the left
// already decides the result, so a side-effecting call is skipped (LRM 11.3.5,
// 11.4.7). The function announces every call, making evaluation observable.
TEST_CASE("&& and || short-circuit a side-effecting right operand") {
    constexpr std::string_view src = R"(
        module m;
            function automatic bit f(input bit x);
                $display("f");
                return x;
            endfunction
            bit a, b, r;
            initial begin
                a = 0; b = 1;
                r = a && f(b); $display("r=%b", r);
                a = 1;
                r = a && f(b); $display("r=%b", r);
                r = a || f(b); $display("r=%b", r);
                a = 0;
                r = a || f(b); $display("r=%b", r);
            end
        endmodule
    )";
    // a=0: && skips f. a=1: && calls f. a=1: || skips f. a=0: || calls f.
    CHECK(run_capture(src) == "r=0\nf\nr=1\nr=1\nf\nr=1\n");
}

// An x/z left operand is ambiguous, not decisive, so the right operand is still
// evaluated and the full 3-valued result is produced (LRM 11.4.7 requires the
// second operand only when the first is definitively false / true).
TEST_CASE("&& and || evaluate the right operand on an x/z left") {
    constexpr std::string_view src = R"(
        module m;
            function automatic logic f(input logic x);
                $display("f");
                return x;
            endfunction
            logic a, r;
            initial begin
                a = 1'bx;
                r = a && f(1'b0); $display("r=%b", r);
                r = a && f(1'b1); $display("r=%b", r);
                r = a || f(1'b1); $display("r=%b", r);
                r = a || f(1'b0); $display("r=%b", r);
            end
        endmodule
    )";
    // Every branch evaluates f (a is x). x&&0=0, x&&1=x, x||1=1, x||0=x.
    CHECK(run_capture(src) == "f\nr=0\nf\nr=x\nf\nr=1\nf\nr=x\n");
}

// `->` is short-circuit like `&&`/`||` (LRM 11.3.5's list is &&, ||, ->, ?:):
// a definite-false left makes the implication definitely true without
// evaluating the right operand. `<->` is deliberately absent from that list
// -- LRM 11.4.7 requires each operand "evaluated exactly once" -- so it always
// calls the side-effecting right operand (docs/LRM_NOTES.md, note 14). iverilog
// does not implement ->'s short-circuit (evaluates the right operand
// unconditionally).
TEST_CASE("-> short-circuits but <-> always evaluates its right operand") {
    constexpr std::string_view src = R"(
        module m;
            function automatic bit f(input bit x);
                $display("f");
                return x;
            endfunction
            bit a, r;
            initial begin
                a = 0;
                r = a -> f(1); $display("r=%b", r); // false -> skip f, r=1
                a = 1;
                r = a -> f(0); $display("r=%b", r); // true -> call f, r=0
                a = 1;
                r = a <-> f(0); $display("r=%b", r); // <-> always calls f, r=0
                a = 0;
                r = a <-> f(0); $display("r=%b", r); // <-> always calls f, r=1
            end
        endmodule
    )";
    CHECK(run_capture(src) == "r=1\nf\nr=0\nf\nr=0\nf\nr=1\n");
}

// An x/z left operand is ambiguous for `->` too, so the right operand is
// still evaluated (mirrors the &&/|| case above).
TEST_CASE("-> evaluates the right operand on an x/z left") {
    constexpr std::string_view src = R"(
        module m;
            function automatic logic f(input logic x);
                $display("f");
                return x;
            endfunction
            logic a, r;
            initial begin
                a = 1'bx;
                r = a -> f(1'b0); $display("r=%b", r);
                r = a -> f(1'b1); $display("r=%b", r);
            end
        endmodule
    )";
    // x->0 = x (ambiguous: could be 0->0=1 or 1->0=0); x->1 = 1 (dominated).
    CHECK(run_capture(src) == "f\nr=x\nf\nr=1\n");
}

// LRM 11.4.11: a definite ?: condition evaluates only the chosen arm; an
// ambiguous (x/z) condition evaluates BOTH arms and blends them bit by bit
// per Table 11-20. The side-effecting function makes evaluation observable.
// Verified against iverilog 13.
TEST_CASE("?: evaluates one arm on a definite condition, both on x") {
    constexpr std::string_view src = R"##(
        module m;
            function automatic logic [1:0] f(input logic [1:0] v);
                $display("f(%b)", v);
                return v;
            endfunction
            logic c;
            logic [1:0] r;
            initial begin
                c = 1; r = c ? f(2'b01) : f(2'b10); $display("r=%b", r);
                c = 0; r = c ? f(2'b01) : f(2'b10); $display("r=%b", r);
                c = 1'bx;
                r = c ? f(2'b01) : f(2'b10); $display("r=%b", r);
                r = c ? f(2'b11) : f(2'b11); $display("r=%b", r);
            end
        endmodule
    )##";
    CHECK(run_capture(src) == "f(01)\nr=01\nf(10)\nr=10\n"
                              "f(01)\nf(10)\nr=xx\nf(11)\nf(11)\nr=11\n");
}

// The same clause, for an arm that is PURE but can trap. Deciding which arms may be
// speculated used to be a blacklist of three AST node kinds (a call, an assignment,
// an increment), so every one of these read like a pure expression, was evaluated on
// both arms, and killed the simulation from the arm the condition had ruled out. The
// predicate is a whitelist now, so an unlisted shape merely takes the branching path
// (lower/Lowerer.h's SpeculationScan).
TEST_CASE("?: does not evaluate a trapping arm the condition rules out") {
    SUBCASE("null class-handle property") {
        constexpr std::string_view src = R"##(
            module m;
                class C; int x = 7; endclass
                initial begin
                    C h;
                    $display("%0d", (h == null) ? -1 : h.x);
                    h = new();
                    $display("%0d", (h == null) ? -1 : h.x);
                end
            endmodule
        )##";
        CHECK(run_capture(src) == "-1\n7\n");
    }
    SUBCASE("non-active tagged-union member (LRM 11.9)") {
        constexpr std::string_view src = R"##(
            module m;
                typedef union tagged packed { int a; int b; } u_t;
                logic sel;
                initial begin
                    u_t u;
                    u   = tagged a 3;
                    sel = 1;
                    // Reading `u.b` while the tag says `a` is an LRM 11.9 violation
                    // and a located fatal, so the arm must not run.
                    $display("%0d", sel ? u.a : u.b);
                end
            endmodule
        )##";
        CHECK(run_capture(src) == "3\n");
    }
    SUBCASE("null virtual interface (LRM 25.9)") {
        constexpr std::string_view src = R"##(
            interface bus_if; logic [3:0] d; endinterface
            module m;
                bus_if b();
                virtual bus_if v;
                initial begin
                    b.d = 4'h5;
                    $display("%0d", (v == null) ? 4'hf : v.d);
                    v = b;
                    $display("%0d", (v == null) ? 4'hf : v.d);
                end
            endmodule
        )##";
        CHECK(run_capture(src) == "15\n5\n");
    }
}

// ---------------------------------------------------------------------------
// Whole unpacked arrays through the function/task ABI (LRM 13.4/13.5): by-value
// arguments (value semantics), array return, and array frame locals. iverilog
// rejects whole-array arguments; values cross-checked against verilator 5.048.
// ---------------------------------------------------------------------------

// A subroutine variable declared without `automatic` has STATIC lifetime (LRM
// 13.4.2), so the frontend gives it a module signal rather than a frame slot --
// and a plain scalar-leaf array signal keeps FLAT `[N x slot]` storage, not the
// canonical aggregate mirror a frame local always gets. The result copy-out used
// to resolve the returned object through the aggregate GEP path unconditionally,
// which dereferences a null root type for a flat place: the compiler segfaulted
// with no diagnostic at all. Every array-return case above returns an
// `automatic` local, which is why none of them reached it.
TEST_CASE("fixed array returned from a static function local") {
    CHECK(run_capture(R"(
        typedef int intarr_t [0:1];
        module m;
            function intarr_t mk();
                intarr_t r;
                r[0] = 7; r[1] = 8;
                return r;
            endfunction
            intarr_t o;
            initial begin
                static intarr_t d = mk();
                o = mk();
                $display("assign %p", o);
                $display("declinit %p", d);
            end
        endmodule
    )") == "assign '{7, 8}\n"
           "declinit '{7, 8}\n");
}

// The flat and canonical images are NOT interchangeable, so the copy-out cannot
// simply memcpy the mirror's byte count over flat storage. A flat element slot is
// may-z analysed per signal while an aggregate leaf's is fixed by its type, and
// they disagree in both directions: a never-z `logic [7:0]` array is `[2 x
// { i16 }]` against the canonical `[2 x { i16, i8 }]` (a memcpy would read four
// bytes past the signal), and a 2-state array the analysis cannot prove z-free is
// `[2 x { i64, i32 }]` against the canonical `[2 x { i32 }]` (a memcpy would take
// the first element's low half as the whole array). Both shapes convert per
// element instead.
TEST_CASE("fixed array return converts a may-z-narrowed element slot") {
    CHECK(run_capture(R"(
        module m;
            typedef logic [7:0] larr_t [0:1];
            typedef int iarr_t [0:1];
            logic signed [31:0] zsrc;
            function larr_t mkl();
                larr_t r;
                r[0] = 8'hA5; r[1] = 8'h3C;
                return r;
            endfunction
            function iarr_t mki();
                iarr_t r;
                r[0] = zsrc; r[1] = 9;
                return r;
            endfunction
            larr_t lo;
            iarr_t io;
            initial begin
                zsrc = 32'bz;
                lo = mkl();
                io = mki();
                $display("nz4 %0h %0h", lo[0], lo[1]);
                $display("mayz2 %0d %0d", io[0], io[1]);
            end
        endmodule
    )") == "nz4 a5 3c\n"
           "mayz2 0 9\n");
}

// Flat storage flattens every dimension into one run of leaves while the mirror
// nests one ArrayType per dimension. The two are the same bytes in the same
// row-major order, which is what lets one copy serve both shapes.
TEST_CASE("multidimensional fixed array returned from a static local") {
    CHECK(run_capture(R"(
        module m;
            typedef int m2_t [0:1][0:1];
            typedef int m3_t [0:1][0:1][0:1];
            function m2_t mk2(); m2_t r; r[0][0] = 1; r[1][1] = 4; return r; endfunction
            function m3_t mk3(); m3_t r; r[0][0][0] = 5; r[1][1][1] = 6; return r; endfunction
            m2_t a2; m3_t a3;
            initial begin
                a2 = mk2(); a3 = mk3();
                $display("d2 %p", a2);
                $display("d3 %p", a3);
            end
        endmodule
    )") == "d2 '{'{1, 0}, '{0, 4}}\n"
           "d3 '{'{'{5, 0}, '{0, 0}}, '{'{0, 0}, '{0, 6}}}\n");
}

// $time / $stime / $realtime inside a plain function (LRM 20.3). A function is
// not a coroutine and carries no wheel parameter, but the wheel is a module
// global (clotho.wheel) that every body binds, so a function reads the clock
// exactly as a task does. $time rounds the tick count to the time unit of the
// scope that DECLARES the function -- 1ns here -- while $realtime keeps the
// sub-unit fraction. The inner $display runs during argument evaluation, so it
// precedes the caller's line. Cross-checked against iverilog.
TEST_CASE("$time / $stime / $realtime inside a function read the live clock") {
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module m;
            function automatic longint unsigned stamp();
                $display("fn t=%0d st=%0d rt=%0.3f", $time, $stime, $realtime);
                return $time;
            endfunction
            initial begin
                #5   $display("ret=%0d", stamp());
                #2.5 $display("ret=%0d", stamp());
            end
        endmodule
    )");
    CHECK(out == "fn t=5 st=5 rt=5.000\nret=5\n"
                 "fn t=8 st=8 rt=7.500\nret=8\n");
}

// LRM 3.14.2.3: the read is in the units of the scope that DECLARES the
// function, never the one that calls it -- the body is lowered once and shared
// by every call site (function_id), so scaling it by the caller would leave at
// most one caller correct. The package function reads nanoseconds while its
// caller, whose unit is microseconds, reads the same instant as 5000.
// Cross-checked against iverilog.
TEST_CASE("a package function's $time uses the declaring scope's timescale") {
    const std::string out = run_capture(R"(`timescale 1ns/1ns
        package p;
            function automatic longint unsigned now_ns; return $time; endfunction
        endpackage
        `timescale 1us/1ns
        module m;
            import p::*;
            initial begin #5000; $display("fn %0d caller %0d", now_ns(), $time); end
        endmodule
    )");
    CHECK(out == "fn 5000000 caller 5000\n");
}

// A class method is a function too, and its declaring scope is the class's
// enclosing package (Scope::getTimeScale walks out to it), so the method reads
// picoseconds while the calling module reads nanoseconds. Also covers the
// this-carrying ABI: the wheel is a global, not an added formal, so nothing about
// the call shape changes. Cross-checked against iverilog.
TEST_CASE("a class method reads $time in its declaring package's timescale") {
    const std::string out = run_capture(R"(`timescale 1ps/1ps
        package p;
            class C;
                function longint unsigned t(); return $time; endfunction
            endclass
        endpackage
        `timescale 1ns/1ps
        module m;
            import p::*;
            C c = new;
            initial begin #4; $display("method=%0d caller=%0d", c.t(), $time); end
        endmodule
    )");
    CHECK(out == "method=4000 caller=4\n");
}

// The construct that motivated the whole path: Accellera's uvm_queue.svh:189 is
// `virtual function T pop_back(); return queue.pop_back(); endfunction`. The
// returned expression is a queue-method call whose result is an aggregate, reached
// through a virtual method on a parameterized class, so it exercises the call arm
// of the lvalue path under the this-carrying ABI.
TEST_CASE("a uvm_queue-shaped class returns a struct from a queue pop") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int id; string nm; } item_t;
            class uvm_queue #(type T = int);
                T queue[$];
                function void push_back(T item); queue.push_back(item); endfunction
                virtual function T pop_back();  return queue.pop_back();  endfunction
                virtual function T pop_front(); return queue.pop_front(); endfunction
                function int size(); return queue.size(); endfunction
            endclass
            initial begin
                uvm_queue #(item_t) q = new();
                item_t first, second, x;
                first  = '{1, "alpha"};
                second = '{2, "beta"};
                q.push_back(first);
                q.push_back(second);
                x = q.pop_back();  $display("back %0d %s", x.id, x.nm);
                x = q.pop_front(); $display("front %0d %s", x.id, x.nm);
                $display("size %0d", q.size());
            end
        endmodule
    )") == "back 2 beta\nfront 1 alpha\nsize 0\n");
}

// LRM 13.4 defines `return expr` as assigning `expr` to the function's implicit
// return variable, so `return` accepts exactly the rvalues an assignment does --
// which now includes an aggregate `?:` (LRM 11.4.11). agg_return_operand needs no
// case of its own for it: the operand falls through to emit_agg_store, which
// branches and builds the selected arm straight into the return variable, so
// neither arm is staged anywhere first.
TEST_CASE("aggregate return of a conditional operator") {
    SUBCASE("a struct, both directions, other arm unevaluated") {
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; byte b; } st;
                int nt = 0, nf = 0;
                function automatic st ft(); nt++; return '{a:1, b:2}; endfunction
                function automatic st ff(); nf++; return '{a:3, b:4}; endfunction
                function automatic st pick(input bit c); return c ? ft() : ff(); endfunction
                initial begin
                    $display("%p nt=%0d nf=%0d", pick(1), nt, nf);
                    $display("%p nt=%0d nf=%0d", pick(0), nt, nf);
                end
            endmodule
        )") == "'{a:1, b:2} nt=1 nf=0\n'{a:3, b:4} nt=1 nf=1\n");
    }
    SUBCASE("a fixed unpacked array") {
        CHECK(run_capture(R"(
            module m;
                typedef int ai [0:2];
                ai p, q;
                function automatic ai pick(input bit c); return c ? p : q; endfunction
                initial begin
                    p = '{1, 2, 3};
                    q = '{4, 5, 6};
                    $display("%p %p", pick(1), pick(0));
                end
            endmodule
        )") == "'{1, 2, 3} '{4, 5, 6}\n");
    }
    SUBCASE("an ambiguous condition takes the Table 7-1 default") {
        CHECK(run_capture(R"(
            module m;
                typedef struct { int a; byte b; } st;
                st x, y;
                function automatic st pick(input logic c); return c ? x : y; endfunction
                initial begin
                    x = '{a:1, b:2};
                    y = '{a:3, b:4};
                    $display("%p", pick(1'bx));
                end
            endmodule
        )") == "'{a:0, b:0}\n");
    }
}

TEST_CASE("aggregate returns Clotho still refuses loudly") {
    // Bounding `return` by exactly what assignment supports is what makes the LRM
    // 13.4 equivalence honest, so the refusal below is the ASSIGNMENT path's own
    // diagnostic, reached because the return operand is staged through it.
    // Not a return-path limit: inside a subroutine the slice source and the return
    // variable are both canonical aggregate frame storage, and the backend has no
    // aggregate-element slice, so a plain `o = x[0:1]` between two frame locals
    // already fails the same way. Refused here with its own message rather than
    // lowering into a backend error.
    SUBCASE("an unpacked-array slice") {
        const std::string d = reject(R"(
            module m;
                typedef int a3 [0:2];
                typedef int a2 [0:1];
                function automatic a2 sl(); a3 x; x[0] = 1; return x[0:1]; endfunction
                initial $display("%p", sl());
            endmodule
        )");
        CHECK(d.find("return of an unpacked-array slice is not supported") != std::string::npos);
    }
}

// -- The implicit return variable of a static function --
//
// tests/lrm/functions tests the rule. Clotho gives the variable storage that outlives the call
// only where its entry value can be seen (`static_return_needs_storage`), and these designs reach
// each way it can be. Delete them with that analysis.

// A `return` inside a loop terminates the whole function, not just the iteration.
TEST_CASE("return inside a loop exits the function") {
    constexpr std::string_view src = R"(
        module m;
            function [3:0] lsb(input [7:0] v);
                integer i;
                lsb = 4'd8;
                for (i = 0; i < 8; i = i + 1)
                    if (v[i]) return i[3:0];
            endfunction
            initial $display("%0d %0d %0d",
                lsb(8'b0010_0000), lsb(8'b0000_0001), lsb(8'b0000_0000));
        endmodule
    )";
    CHECK(run_capture(src) == "5 0 8\n");
}

// Where the function lives decides the default lifetime (13.4.2): a module,
// interface, program or package function, and a $unit one, is static; a class
// method is always automatic (8.6), a static one too (8.10: "the lifetime of the
// method within the class", not of its variables); `automatic` and a module
// declared `automatic` make it automatic; `static` inside an automatic module
// brings it back. Each instance of a module has its own static storage.
TEST_CASE("the lifetime of a function decides whether its implicit return variable persists") {
    CHECK(run_capture(R"(
        package P;
            function int pg(int x); pg = pg + x; endfunction
        endpackage
        function int ug(int x); ug = ug + x; endfunction
        class C;
            function int cm(int x); cm = cm + x; endfunction
            static function int sm(int x); sm = sm + x; endfunction
        endclass
        interface ifc;
            function int ig(int x); ig = ig + x; endfunction
        endinterface
        module sub #(int D = 1);
            function int g(int x); g = g + x; endfunction
            initial begin
                int a, b;
                #D;
                a = g(1); b = g(1);
                $display("%m %0d %0d", a, b);
            end
        endmodule
        module automatic am;
            function int g(int x); g = g + x; endfunction
            function static int gs(int x); gs = gs + x; endfunction
            initial begin
                #3;
                $display("am g %0d %0d gs %0d %0d", g(5), g(5), gs(5), gs(5));
            end
        endmodule
        module m;
            ifc i();
            C c1 = new, c2 = new;
            sub #(1) s1();
            sub #(2) s2();
            am a();
            initial begin
                #4;
                $display("pkg %0d %0d | unit %0d %0d", P::pg(2), P::pg(2), ug(2), ug(2));
                $display("cm %0d %0d sm %0d %0d", c1.cm(5), c2.cm(5), C::sm(5), C::sm(5));
                $display("ifc %0d %0d", i.ig(5), i.ig(5));
            end
        endmodule
    )") == "m.s1 1 2\n"
           "m.s2 1 2\n"
           "am g 5 5 gs 5 10\n"
           "pkg 2 4 | unit 2 4\n"
           "cm 5 5 sm 5 5\n"
           "ifc 5 10\n");
}

// Every way the entry value can be seen: read before the write, a write on only
// some paths (a branch, a case with no default, a loop that may not run), a
// compound assignment, a part-select write that leaves the other bits, a nested
// assignment, and the function reached again through itself. Recursion shares the
// one variable (13.4.2), so the outer call finds what the inner one left: 0 here,
// where the automatic twin keeps its own and gives 2 + (1 + 0) = 3.
TEST_CASE("an implicit return variable whose entry value is observed persists") {
    CHECK(run_capture(R"(
        module m;
            function int cp(int x); cp += x; endfunction
            function int lp(int n); for (int i = 0; i < n; i++) lp = i; endfunction
            function int cs(int x); case (x) 0: cs = 10; 1: cs = 11; endcase endfunction
            function int dw(int x); do dw = dw + x; while (0); endfunction
            function bit [7:0] part(bit [7:0] x); part[3:0] = x[3:0]; part[7] = ~part[7]; endfunction
            function int nest(int x); if ((nest = x) > 100) nest = 0; endfunction
            function int rec(int n); rec = n; if (n > 0) begin int t; t = rec(n - 1); rec = rec + t; end endfunction
            function automatic int reca(int n);
                reca = n; if (n > 0) begin int t; t = reca(n - 1); reca = reca + t; end
            endfunction
            function logic [3:0] f4(logic en); if (en) f4 = 4'd9; endfunction
            initial begin
                $display("cp %0d %0d", cp(5), cp(5));
                $display("lp %0d %0d %0d", lp(3), lp(0), lp(2));
                $display("cs %0d %0d %0d", cs(0), cs(2), cs(1));
                $display("dw %0d %0d", dw(2), dw(2));
                $display("part %h %h %h", part(8'hA5), part(8'h3C), part(8'hF7));
                $display("nest %0d %0d", nest(7), nest(200));
                $display("rec %0d reca %0d", rec(2), reca(2));
                $display("f4 %b %b %b", f4(1'b0), f4(1'b1), f4(1'b0));
            end
        endmodule
    )") == "cp 5 10\n"
           "lp 2 2 1\n"
           "cs 10 10 11\n"
           "dw 2 4\n"
           "part 85 0c 87\n"
           "nest 7 0\n"
           "rec 0 reca 3\n"
           "f4 xxxx 1001 1001\n");
}

// An implicit return variable that is overwritten on every path before it is read
// is indistinguishable from a fresh one, which is what keeps these functions free
// of design-state storage; `return expr` hands the caller `expr` and does not
// write the variable (13.4.1: it "shall override any value assigned to the
// function name"), so `h(-1)` leaves what `h(5)` stored for the next call.
TEST_CASE("an implicit return variable overwritten before any read, and return expr") {
    CHECK(run_capture(R"(
        module m;
            function int w1(int x); w1 = x + 1; endfunction
            function int w2(int x); if (x > 0) w2 = 1; else w2 = 2; endfunction
            function int w3(int x); case (x) 0: w3 = 5; default: w3 = 6; endcase endfunction
            function int w4(int x); return x * 2; endfunction
            function int w5(int x); w5 = 0; for (int i = 0; i < x; i++) w5 = w5 + i; endfunction
            function int h(int x); if (x < 0) return 100; h = h + x; endfunction
            function int r(int x); return r + x; endfunction
            initial begin
                $display("%0d %0d | %0d %0d | %0d %0d | %0d %0d | %0d %0d",
                         w1(1), w1(1), w2(1), w2(0), w3(0), w3(9), w4(3), w4(3), w5(4), w5(4));
                $display("h %0d %0d %0d r %0d %0d", h(5), h(-1), h(5), r(5), r(5));
            end
        endmodule
    )") == "2 2 | 1 2 | 5 6 | 6 6 | 6 6\n"
           "h 5 100 10 r 5 5\n");
}
