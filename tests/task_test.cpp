#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "Refusal.h"
#include "Subprocess.h"

using namespace clotho;
using test::Captured;
using test::check_rejected;
using test::count_of_text;
using test::reject;
using test::run_capture;
using test::run_capture_both;

// A task blocks on @(posedge): the caller resumes only after the edge fires.
TEST_CASE("task blocks on an event control") {
    constexpr std::string_view src = R"(
        module m;
            logic clk;
            task automatic wait_n(input int k);
                for (int i = 0; i < k; i++) @(posedge clk);
            endtask
            initial begin
                clk = 0;
                wait_n(3);
                $display("woke t=%0d", $time);
            end
            initial #100 $finish;
            initial forever #5 clk = ~clk;
        endmodule
    )";
    // posedges at t=5,15,25; the third wakes the caller.
    CHECK(run_capture(src) == "woke t=25\n");
}

TEST_CASE("ref of a string: the instances of one module each alias their own actual") {
    // Two instances run one lowering of the function and of the task. The guard of a
    // `ref` formal that a forwarded string store resolves in the prologue names the
    // access it guards, so the instances' code is the same (it named an instruction
    // left over from lowering another body: found by twin mode, and caught by
    // verify_shared_code once a design instantiates the module twice). Each shape is
    // a module of its own, because what the guard named depended on what was lowered
    // before it. Oracle: LRM 13.5.2 (a ref formal is the actual itself), checked
    // against the output of main's binary.
    constexpr std::string_view src = R"(
        module mf;
            function automatic void f(ref string s);
                s = {s, " world"};
            endfunction
            string t;
            initial begin
                t = "hello";
                f(t);
                $display("%s", t);
            end
        endmodule
        module mt;
            string s;
            task automatic app(ref string a);
                a = {a, "!"};
            endtask
            initial begin
                s = "hi";
                app(s);
                $display("%s", s);
            end
        endmodule
        module top;
            mf a();
            mf b();
            mt c();
            mt d();
        endmodule
    )";
    // A child process, which resolves source locations as the CLI does: the guard's
    // site record carries the line it names, and `run_capture` has no resolver, so
    // every site there reads "<unknown>" and two lowerings cannot differ.
    CHECK(test::run_design_subprocess(src) == "hello world\nhello world\nhi!\nhi!\n");
}

// -- Guarded gaps: must fail loudly (PRINCIPLES.md), not silently miscompile. --

// An event is a 64-bit handle (docs/design/events.md), so it passes like any
// other scalar in every direction. LRM 15.5.5's own example is a task that triggers
// the caller's event through an `input` formal; `ref` retargets the caller's
// variable, as it does for a class handle.
TEST_CASE("an event passes as a subroutine argument in every direction") {
    SUBCASE("input: the callee triggers the caller's event") {
        CHECK(run_capture(R"(
            module m;
              event e; int n = 0;
              task automatic fire(event x); -> x; endtask
              initial forever begin @(e); n++; end
              initial begin #1 fire(e); #1 fire(e); #1 $display("n=%0d", n); end
            endmodule
        )") == "n=2\n");
    }
    SUBCASE("ref: the callee retargets the caller's variable") {
        CHECK(run_capture(R"(
            module m;
              event a, b; int nb = 0;
              task automatic point_at_b(ref event x); x = b; endtask
              initial forever begin @(b); nb++; end
              initial begin point_at_b(a); #1 -> a; #1 $display("nb=%0d", nb); end
            endmodule
        )") == "nb=1\n");
    }
    SUBCASE("output: the callee hands back a binding") {
        CHECK(run_capture(R"(
            module m;
              event src, got; int n = 0;
              task automatic give(output event x); x = src; endtask
              initial forever begin @(src); n++; end
              initial begin give(got); #1 -> got; #1 $display("n=%0d", n); end
            endmodule
        )") == "n=1\n");
    }
}

// Waiting on an event held in a call frame works too: the frontend lowers the
// formal's handle immediately before the Wait and the waiter parks on whatever
// object it names, so the caller's event wakes the callee.
TEST_CASE("a subroutine can wait on an event passed to it") {
    CHECK(run_capture(R"(
        module m;
            event e;
            task automatic w(event x); @(x); $display("woke t=%0t", $time); endtask
            initial w(e);
            initial #2 -> e;
        endmodule
    )") == "woke t=2\n");
}

// A task target ends EVERY activation of the task (LRM 9.6.2), whatever names it,
// and each caller resumes at the statement after its task-enabling statement —
// which is exactly what the ordinary epilogue already does, so the abort takes that
// epilogue with copy-out skipped. Oracle: iverilog.
TEST_CASE("disable of a task ends its activation and resumes the caller") {
    CHECK(run_capture(R"(
        module m;
            task slow;
                #100 $display("never at %0t", $time);
            endtask
            initial begin
                slow;
                $display("after slow at %0t", $time);
            end
            initial #5 disable slow;
        endmodule
    )") == "after slow at 5\n");
}

// LRM 9.6.2 ends "all activities enabled within the named block" (docs/design/processes.md), and
// the children a task forks are activity enabled within it, so they are activations of the
// task's target and end with it.
// A task whose body forked was refused ("the abort cannot claim that park") because the join
// parks it behind its children; they now end with it and release the join. Each case parks the
// task, or leaves a child running, where the `disable` lands. Oracle: iverilog 13.
TEST_CASE("disable of a task ends the children it forked, whatever the join kind") {
    SUBCASE("parked at a join") {
        CHECK(run_capture(R"(
            module m;
                task t;
                    fork
                        #10 $display("child a at %0t", $time);
                        #20 $display("child b at %0t", $time);
                    join
                    $display("never after join");
                endtask
                initial begin
                    t;
                    $display("t returned at %0t", $time);
                    #30 $display("end at %0t", $time);
                end
                initial #5 disable t;
            endmodule
        )") == "t returned at 5\nend at 35\n");
    }
    SUBCASE("past a join_any, with a sibling still running") {
        CHECK(run_capture(R"(
            module m;
                task t;
                    fork
                        #10 $display("child a at %0t", $time);
                        #20 $display("child b at %0t", $time);
                    join_any
                    $display("join_any done at %0t", $time);
                    #100 $display("never after delay");
                endtask
                initial begin
                    t;
                    $display("t returned at %0t", $time);
                    #30 $display("end at %0t", $time);
                end
                initial #15 disable t;
            endmodule
        )") == "child a at 10\njoin_any done at 10\nt returned at 15\nend at 45\n");
    }
    SUBCASE("past a join_none, with the task still running") {
        CHECK(run_capture(R"(
            module m;
                task t;
                    fork
                        #10 $display("child a at %0t", $time);
                    join_none
                    $display("forked at %0t", $time);
                    #20 $display("never after delay");
                endtask
                initial begin
                    t;
                    $display("t returned at %0t", $time);
                    #30 $display("end at %0t", $time);
                end
                initial #5 disable t;
            endmodule
        )") == "forked at 0\nt returned at 5\nend at 35\n");
    }
    // The child outlives the activation that forked it and is still activity enabled within
    // the task, as a join_none child of a named block is.
    SUBCASE("a join_none child after the task has returned") {
        CHECK(run_capture(R"(
            module m;
                task t;
                    fork
                        #10 $display("child a at %0t", $time);
                    join_none
                    $display("forked at %0t", $time);
                endtask
                initial begin
                    t;
                    $display("t returned at %0t", $time);
                    #30 $display("end at %0t", $time);
                end
                initial #5 disable t;
            endmodule
        )") == "forked at 0\nt returned at 0\nend at 30\n");
    }
    SUBCASE("a grandchild of a nested fork") {
        CHECK(run_capture(R"(
            module m;
                task t;
                    fork
                        begin
                            fork
                                #10 $display("grandchild at %0t", $time);
                            join
                            $display("never after inner join");
                        end
                    join
                    $display("never after join");
                endtask
                initial begin
                    t;
                    $display("t returned at %0t", $time);
                    #30 $display("end at %0t", $time);
                end
                initial #5 disable t;
            endmodule
        )") == "t returned at 5\nend at 35\n");
    }
    SUBCASE("parked at wait fork") {
        CHECK(run_capture(R"(
            module m;
                task t;
                    fork
                        #10 $display("child at %0t", $time);
                    join_none
                    wait fork;
                    $display("never after wait fork");
                endtask
                initial begin
                    t;
                    $display("t returned at %0t", $time);
                    #30 $display("end at %0t", $time);
                end
                initial #5 disable t;
            endmodule
        )") == "t returned at 5\nend at 35\n");
    }
    SUBCASE("a child parked on a #0 before its delay") {
        CHECK(run_capture(R"(
            module m;
                task t;
                    fork
                        begin #0; #10 $display("child at %0t", $time); end
                    join
                    $display("never after join");
                endtask
                initial begin
                    t;
                    $display("t returned at %0t", $time);
                end
                initial #5 disable t;
            endmodule
        )") == "t returned at 5\n");
    }
}

// Two activations of an automatic task, each parked at the join of its own fork: one `disable`
// ends both, children included (LRM 9.6.2, "all activations"). The callers resume in the same
// instant, so they are told apart by time. Oracle: iverilog 13.
TEST_CASE("disable of a task ends the forked children of every activation") {
    CHECK(run_capture(R"(
        module m;
            task automatic t(input integer id);
                fork
                    #10 $display("child of %0d at %0t", id, $time);
                join
                $display("never %0d", id);
            endtask
            initial begin
                t(1);
                #1 $display("caller 1 back, now %0t", $time);
            end
            initial begin
                #1 t(2);
                #2 $display("caller 2 back, now %0t", $time);
            end
            initial #5 disable t;
        endmodule
    )") == "caller 1 back, now 6\ncaller 2 back, now 7\n");
}

// Still refused: the children of a fork in a CALLEE are not activations of the task, and the
// caller parks behind that callee's activation.
TEST_CASE("disable of a task that calls a forking task is rejected") {
    constexpr std::string_view src = R"(
        module m;
            task inner; fork #5; join endtask
            task outer; inner(); endtask
            initial outer;
            initial #1 disable outer;
        endmodule
    )";
    CHECK(reject(src).find("cannot claim that park") != std::string::npos);
}

// A nonblocking assignment to a module signal from inside a task stages into the
// signal's shadow and commits in the caller instant's NBA region: the old value is
// still visible immediately after the call, the new value one delta later (LRM
// 13.3 / 10.4.2). Cross-checked against Icarus Verilog.
TEST_CASE("nonblocking assignment to a module signal in a task defers") {
    constexpr std::string_view src = R"(
        module m;
            reg [7:0] q;
            reg [7:0] seen;
            task set_q(input [7:0] v);
                begin
                    q <= v;
                    seen = q;
                end
            endtask
            initial begin
                q = 8'd10;
                #1 set_q(8'd99);
                $display("a q=%0d seen=%0d", q, seen);
                #1 $display("b q=%0d", q);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a q=10 seen=10\nb q=99\n");
}

// A nonblocking assignment to a module signal from inside a function is legal
// (LRM 13.4.4: "nonblocking assignments ... shall be allowed inside a function")
// and stages into the signal's shadow exactly like a task: the function returns
// immediately with the old value still live, the new value commits one delta
// later. iverilog rejects function NBA — a stale Verilog-2001 constraint the
// LRM lifted. Old q=0 mem[1]=0 right after the call; committed q=5 mem[1]=6
// after #1.
TEST_CASE("nonblocking assignment to a module signal in a function defers") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] q, mem [0:3];
            function automatic void f(input logic [7:0] v);
                q <= v;
                mem[1] <= v + 8'd1;
            endfunction
            initial begin
                q = 8'd0; mem[1] = 8'd0;
                f(8'd5);
                $display("t0 q=%0d mem1=%0d", q, mem[1]);
                #1 $display("t1 q=%0d mem1=%0d", q, mem[1]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "t0 q=0 mem1=0\nt1 q=5 mem1=6\n");
}

// The same signal NBA'd from a function in two instances stages into each
// instance's own shadow (per-instance ctx / def-relative block id): both counters
// advance independently.
TEST_CASE("nonblocking assignment from a function is per-instance") {
    constexpr std::string_view src = R"(
        module sub(input logic clk);
            logic [7:0] q;
            function automatic void bump(input logic [7:0] v); q <= v; endfunction
            initial q = 0;
            always @(posedge clk) bump(q + 8'd1);
        endmodule
        module m;
            logic clk = 0;
            sub a(clk); sub b(clk);
            always #1 clk = ~clk;
            initial begin
                repeat (6) @(posedge clk);
                #1 $display("a.q=%0d b.q=%0d", a.q, b.q);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a.q=6 b.q=6\n");
}

TEST_CASE("nonblocking assignment to a task output argument is rejected") {
    constexpr std::string_view src = R"(
        module m;
            reg [7:0] r;
            task t(output [7:0] o);
                o <= 8'd7;
            endtask
            initial t(r);
        endmodule
    )";
    CHECK(reject(src).find("subroutine formal") != std::string::npos);
}

// A nonblocking write to an unpacked-array element from a task defers through the
// global runtime queue, just as it does from a process: a runtime-indexed element
// plus byte-lane part-select (the picorv32 AXI write pattern) commits one delta
// later. Cross-checked against Icarus Verilog.
TEST_CASE("nonblocking write to an array element in a task defers") {
    constexpr std::string_view src = R"(
        module m;
            reg [31:0] mem [0:1];
            task wr(input i, input [31:0] v, input [3:0] strb);
                begin
                    if (strb[0]) mem[i][ 7: 0] <= v[ 7: 0];
                    if (strb[1]) mem[i][15: 8] <= v[15: 8];
                    if (strb[2]) mem[i][23:16] <= v[23:16];
                    if (strb[3]) mem[i][31:24] <= v[31:24];
                end
            endtask
            initial begin
                mem[0] = 32'h0;
                #1 wr(0, 32'hDEADBEEF, 4'b1010);
                $display("a %08x", mem[0]);
                #1 $display("b %08x", mem[0]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "a 00000000\nb de00be00\n");
}

TEST_CASE("a task with a 64-bit input formal does not overflow its frame") {
    // Regression: an i128 must|may plane spilled into the coroutine frame made
    // CoroSplit lay out fields past llvm.coro.size; the allocation must cover
    // the over-alignment slack (coro.size + coro.align) or the heap corrupts.
    const std::string out = run_capture(R"(
        module t;
            task automatic show(input reg [63:0] in);
                $display("%0d", in);
            endtask
            initial show(64'd42);
        endmodule
    )");
    CHECK(out == "42\n");
}

// LRM 13.5.2: a member of a static struct or union variable has static lifetime
// and may be passed to a `ref static` argument.
TEST_CASE("ref static accepts members of static structs and unions") {
    CHECK(run_capture(R"(
        module t;
            typedef struct { int a; int b; } inner_t;
            typedef struct { inner_t in; int b; } S;
            S s;
            S arr[2];
            task automatic set_val(ref static int r, input int v);
                r = v;
            endtask
            initial begin
                set_val(s.b, 11);
                set_val(s.in.b, 22);
                set_val(arr[1].b, 33);
                $display("%0d %0d %0d", s.b, s.in.b, arr[1].b);
            end
        endmodule
    )") == "11 22 33\n");

    // Clotho's lowerer does not lower ref to an unpacked union member, so verify
    // slang accepted it rather than rejecting it as automatic.
    const LowerResult u_res = lower_text(R"(
        module t;
            typedef union { int x; int b; } U;
            U u;
            task automatic tk(ref static int r); endtask
            initial tk(u.b);
        endmodule
    )");
    CHECK(clotho::test::reports_unsupported(u_res));

    const auto check_bad = [](std::string_view src) {
        const LowerResult r = lower_text(src);
        REQUIRE(!r.ok);
        CHECK(r.diagnostic_text().find("ref static") != std::string::npos);
    };
    check_bad(R"(
        module t;
            typedef struct { int b; } S;
            task automatic tk(ref static int r); endtask
            initial begin automatic S s; tk(s.b); end
        endmodule
    )");
    check_bad(R"(
        module t;
            typedef struct { int b; } S;
            S darr[];
            task automatic tk(ref static int r); endtask
            initial begin darr = new[1]; tk(darr[0].b); end
        endmodule
    )");
    check_bad(R"(
        module t;
            typedef struct { int d[]; } S;
            S s;
            task automatic tk(ref static int r); endtask
            initial begin s.d = new[1]; tk(s.d[0]); end
        endmodule
    )");
}

// Stock UVM gives `uvm_report`'s `verbosity` a default computed from `severity`. LRM 13.5.3
// makes that illegal, since a default is evaluated in the scope containing the subroutine
// declaration. Clotho takes a name that does not resolve there as the earlier formal of that
// name, warns, and reads the value of that argument in the call.
namespace {

// The warnings of `src`, which must lower, that are about a default reading an earlier formal.
size_t earlier_formal_warnings(const LowerResult& r) {
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    return static_cast<size_t>(std::ranges::count_if(r.diagnostics, [](const Diagnostic& d) {
        return d.severity == Severity::Warning && d.message.find("13.5.3") != std::string::npos;
    }));
}

} // namespace

TEST_CASE("a default that reads an earlier formal is accepted with a warning") {
    constexpr std::string_view src = R"(
        module t;
            function automatic int f(int severity, int verbosity = (severity == 1) ? 10 : 20);
                return verbosity;
            endfunction
            initial $display("%0d %0d %0d %0d", f(1), f(2), f(2, 7), f(.severity(1)));
        endmodule
    )";
    CHECK(earlier_formal_warnings(lower_text(src)) == 1);
    CHECK(run_capture(src) == "10 20 7 10\n");
}

TEST_CASE("a name that resolves outside the subroutine is not taken as the earlier formal") {
    // LRM 23.7: the first part of a dotted name may name a scope, here an instance and the top
    // module, under the name of a formal.
    constexpr std::string_view dotted = R"(
        module leaf;
            int x = 7;
        endmodule
        module t;
            typedef struct { int x; int w; } s_t;
            int w = 8;
            leaf s();
            function automatic int inst(s_t s, int b = s.x);
                return b;
            endfunction
            function automatic int top(s_t t, int b = t.w);
                return b;
            endfunction
            s_t v;
            initial begin
                v.x = 1;
                v.w = 2;
                $display("%0d %0d", inst(v), top(v));
            end
        endmodule
    )";
    CHECK(earlier_formal_warnings(lower_text(dotted)) == 0);
    CHECK(run_capture(dotted) == "7 8\n");

    constexpr std::string_view src = R"(
        package p;
            int w = 7;
        endpackage
        int u = 7;
        module t;
            import p::*;
            int a = 7;
            function automatic int f(int a, int b = a);
                return b;
            endfunction
            function automatic int imported(int w, int b = w);
                return b;
            endfunction
            function automatic int unit(int u, int b = u);
                return b;
            endfunction
            class Base;
                int z = 7;
            endclass
            class Derived extends Base;
                function int m(int z, int b = z);
                    return b;
                endfunction
            endclass
            Derived d = new;
            class C;
                function int m(int x, int y = x);
                    return y;
                endfunction
                int x = 9;
            endclass
            C c = new;
            initial $display("%0d %0d %0d %0d %0d", f(1), c.m(1), imported(1), unit(1), d.m(1));
        endmodule
    )";
    CHECK(earlier_formal_warnings(lower_text(src)) == 0);
    CHECK(run_capture(src) == "7 9 7 7 7\n");
}

TEST_CASE("an earlier formal in a default: named arguments out of order") {
    CHECK(run_capture(R"(
        module t;
            function automatic int f(int a, int b = a + 1, int c = 0);
                return a * 100 + b * 10 + c;
            endfunction
            initial $display("%0d", f(.c(5), .a(2)));
        endmodule
    )") == "235\n");
}

TEST_CASE("an earlier formal in a default: static and automatic subroutines, and chains") {
    CHECK(run_capture(R"(
        module t;
            function int stat(int a, int b = a * 2);
                return b;
            endfunction
            task show(int a, int b = a + 1, int c = b * 10 + a);
                $display("task %0d %0d %0d", a, b, c);
            endtask
            task automatic later(int a, int b = a);
                #a $display("later %0d %0d", a, b);
            endtask
            initial begin
                $display("static %0d %0d %0d", stat(3), stat(5), stat(1) * 100 + stat(2));
                show(1);
                show(2);
                show(1, 5);
                fork
                    later(1);
                    later(2);
                join
            end
        endmodule
    )") == "static 6 10 204\ntask 1 2 21\ntask 2 3 32\ntask 1 5 51\nlater 1 1\nlater 2 2\n");
}

TEST_CASE("an earlier formal in a default has the formal's type and its actual is evaluated once") {
    CHECK(run_capture(R"(
        module t;
            typedef int two_t[$:1];
            int n, got;
            int x = 5;
            int q[$] = '{1, 2, 3};
            string word = "ab";
            function string clear();
                word = "zz";
                return "";
            endfunction
            function automatic int bounded(two_t a, int n = a.size());
                return n;
            endfunction
            function automatic int kept(string s, string u = {clear(), s});
                return s == u;
            endfunction
            function int next();
                n++;
                return n;
            endfunction
            function int bump();
                x = 99;
                return 0;
            endfunction
            function automatic int narrow(byte a, int b = a);
                return b;
            endfunction
            function automatic int two_state(bit [3:0] a, int b = a);
                return b;
            endfunction
            function automatic int rounded(int a, int b = a);
                return b;
            endfunction
            function automatic int thrice(int a, int b = a, int c = a);
                return a * 100 + b * 10 + c;
            endfunction
            function automatic int held(int a, int b = bump() + a);
                return a == b; // the actual is read once, whatever bump() does to it
            endfunction
            initial begin
                $display("%0d %0d %0d", narrow(511), two_state(4'bx1x1), rounded(2.5));
                got = thrice(next());
                $display("%0d %0d", got, n);
                got = held(x);
                $display("%0d %0d", got, x);
                got = kept(word);
                $display("%0d %s %0d", got, word, bounded(q));
            end
        endmodule
    )") == "-1 5 3\n111 1\n1 99\n1 zz 2\n");
}

TEST_CASE("an earlier inout, ref or const ref formal in a default") {
    CHECK(run_capture(R"(
        module t;
            int x = 5;
            int arr[3] = '{10, 20, 30};
            int i;
            task automatic io(inout int a, input int b = a);
                a = a + 1;
                $display("io %0d %0d", a, b);
            endtask
            function automatic void by_ref(ref int a, input int b = a * 2);
                a = a + 1;
                $display("ref %0d %0d", a, b);
            endfunction
            function automatic int elem(const ref int a[3], input int k, input int b = a[k]);
                return b;
            endfunction
            function automatic int alias_of(int a, const ref int b = a);
                return b;
            endfunction
            function int bump();
                x = 99;
                return 0;
            endfunction
            function automatic int seen(ref int a, input int b = bump() ? a : a);
                return b;
            endfunction
            initial begin
                io(x);
                $display("x %0d", x);
                by_ref(arr[i++]);
                $display("arr %0d i %0d", arr[0], i);
                $display("elem %0d", elem(arr, 2));
                $display("alias %0d", alias_of(x + 1));
                $display("seen %0d", seen(x));
            end
        endmodule
    )") == "io 6 5\nx 6\nref 11 20\narr 11 i 1\nelem 30\nalias 7\nseen 99\n");
}

TEST_CASE("a default reads members, elements and methods of an earlier formal") {
    CHECK(run_capture(R"(
        module t;
            typedef struct { int x; int y; } pair_t;
            typedef int ints_t[3];
            typedef int queue_t[$];
            class Item;
                int val = 4;
                function int twice();
                    return val * 2;
                endfunction
            endclass
            function automatic int bits(logic [7:0] v, int hi = v[7:4], int b0 = v[0]);
                return hi * 10 + b0;
            endfunction
            function automatic int fields(pair_t p, int s = p.x + p.y);
                return s;
            endfunction
            function automatic int arrays(ints_t a, int first = a[0], int total = a.sum());
                return first * 100 + total;
            endfunction
            function automatic int queues(queue_t q, int k = 1, int n = q.size(),
                                          int s = q.sum with (item + k));
                return n * 100 + s;
            endfunction
            function automatic int strings(string s, int len = s.len(), string u = s.toupper());
                $display("%s", u);
                return len;
            endfunction
            function automatic int handles(Item h, int a = h.val, int b = h.twice());
                return a * 10 + b;
            endfunction
            function automatic real reals(real r, real h = r / 2.0);
                return h;
            endfunction
            initial begin
                pair_t p = '{x: 3, y: 4};
                Item   it = new;
                queue_t q = '{1, 2, 3};
                $display("%0d %0d", bits(8'hA5), fields(p));
                $display("%0d %0d", arrays('{5, 6, 7}), queues(q));
                $display("%0d", strings("abc"));
                $display("%0d %.2f", handles(it), reals(5.0));
            end
        endmodule
    )") == "101 7\n518 309\nABC\n3\n48 2.50\n");
}

TEST_CASE("an earlier formal in the default of a method or constructor argument") {
    CHECK(run_capture(R"(
        module t;
            class Base;
                int v;
                function new(int a = 3, int b = a * 2);
                    v = a * 100 + b;
                endfunction
                virtual function int m(int x, int y = x + 1);
                    return x * 10 + y;
                endfunction
                static function int s(int x, int y = x);
                    return x + y;
                endfunction
                extern function int e(int x, int y = x * 3);
                virtual task tk(int x, int y = x + 2);
                    $display("base task %0d %0d", x, y);
                endtask
            endclass
            function int Base::e(int x, int y);
                return y;
            endfunction
            class Derived extends Base;
                function int m(int x, int y = x + 5);
                    return x * 1000 + y;
                endfunction
                task tk(int x, int y = x + 7);
                    $display("derived task %0d %0d", x, y);
                endtask
            endclass
            class Plain extends Base;
            endclass
            class Forward extends Base;
                function new(int a);
                    super.new(a);
                endfunction
            endclass
            class Extends extends Base(7);
            endclass
            class Expanded extends Base;
                function new(default);
                    super.new(default);
                endfunction
            endclass
            initial begin
                Base     b = new(1);
                Base     c = new(1, 5);
                Derived  d = new;
                Plain    p = new;
                Forward  f = new(4);
                Extends  g = new;
                Expanded h = new(2);
                $display("%0d %0d %0d %0d %0d %0d %0d", b.v, c.v, p.v, f.v, g.v, h.v, d.v);
                b.tk(1);
                $display("%0d %0d %0d", b.m(1), Base::s(4), b.e(2));
                b = d;
                // LRM 8.20: the default is that of the handle's class; the body is the override's.
                $display("%0d %0d", b.m(1), d.m(1));
                b.tk(1);
                d.tk(1);
            end
        endmodule
    )") == "102 105 306 408 714 204 306\nbase task 1 3\n12 8 6\n1002 1006\nderived task 1 3\nderived task 1 8\n");
}

TEST_CASE("an earlier formal in a default: recursion and calls nested in a default") {
    CHECK(run_capture(R"(
        module t;
            function automatic int rec(int n, int own = n);
                if (n == 0) return own;
                return rec(n - 1) * 10 + own;
            endfunction
            function automatic int inner(int a, int c = a * 2);
                return c;
            endfunction
            function automatic int outer(int a, int b = inner(a + 1), int c = inner(a, a + b));
                return a * 10000 + b * 100 + c;
            endfunction
            initial $display("%0d %0d", rec(3), outer(1));
        endmodule
    )") == "123 10405\n");
}

TEST_CASE("an earlier formal in a default of a constant function call") {
    constexpr std::string_view src = R"(
        module t;
            function automatic int f(int a, int b = a + 1, int c = b * 10);
                return a * 1000 + b * 100 + c;
            endfunction
            function automatic int g(int a);
                return f(a + 1) + a;
            endfunction
            function int stat(int a, int b = a);
                return a + b;
            endfunction
            localparam int P = f(1);
            localparam int Q = g(1);
            localparam int R = stat(4);
            logic [f(0, 0):0] v;
            initial $display("%0d %0d %0d %0d", P, Q, R, $bits(v));
        endmodule
    )";
    CHECK(run_capture(src) == "1220 2331 8 1\n");
}

TEST_CASE("an earlier formal in a default of a DPI import") {
    CHECK(run_capture(R"(
        module t;
            import "DPI-C" function real ldexp(input real x, input int e = x);
            initial $display("%.1f %.1f", ldexp(3.0), ldexp(3.0, 1));
        endmodule
    )") == "24.0 6.0\n");
}

// A call is evaluated from many contexts, each of which finds the variables it reads.
TEST_CASE("calls that take a default reading an earlier formal, in the contexts of a call") {
    CHECK(run_capture(R"(
        module t;
            int a = 1;
            int comb, star;
            wire [31:0] net_y;
            function automatic int f(int x, int y = x + 1);
                return x * 10 + y;
            endfunction
            function int g(int x, int y = x + 1);
                return x * 10 + y;
            endfunction
            assign net_y = f(a) + g(a);
            always_comb comb = f(a) + g(a);
            always @* star = f(a) + g(a);
            initial begin
                #1 $display("%0d %0d", net_y, comb);
                a = 2;
                #1 $display("%0d %0d %0d", net_y, comb, star);
                a = 3;
                #1 fork
                    $display("fork %0d", g(a));
                join
            end
            initial wait (f(a) > 30) $display("woke %0d", a);
            initial @(g(a)) $display("changed %0d", g(a));
        endmodule
    )") == "24 24\nchanged 23\n46 46 46\nwoke 3\nfork 34\n");
}

TEST_CASE("an output or ref default that reads an earlier formal to select its target") {
    CHECK(run_capture(R"(
        module t;
            class C;
                int val;
            endclass
            C c = new;
            int arr[3] = '{10, 20, 30};
            task automatic put(int i, output int o = arr[i]);
                i = 0;
                o = 7;
            endtask
            task automatic add(int i, inout int io = arr[i]);
                i = 0;
                io += 100;
            endtask
            task automatic by_ref(int i, ref int r = arr[i]);
                r = 8;
            endtask
            task automatic member(C h, output int o = h.val);
                o = 9;
            endtask
            initial begin
                put(1);
                by_ref(2);
                member(c);
                $display("%0d %0d %0d %0d", arr[0], arr[1], arr[2], c.val);
                add(1);
                $display("%0d %0d", arr[0], arr[1]);
            end
        endmodule
    )") == "10 7 8 9\n10 107\n");
}

// The formals of a nested call are that call's, also where the outer call has formals of the
// same names.
TEST_CASE("a default that calls a subroutine whose default reads a formal of the same name") {
    CHECK(run_capture(R"(
        module t;
            int g = 5, z = 7, k = 5;
            class H;
                int v;
                static function int lvl(int sev, int v = sev * 100);
                    return sev + v;
                endfunction
                task report(int sev, int v = lvl(sev));
                    $display("task %0d %0d", sev, v);
                endtask
            endclass
            function automatic int by_ref(ref int a, input int c = a * 2);
                int other = 11;
                return a * 1000 + c;
            endfunction
            function automatic int outer(ref int a, input int b = by_ref(g));
                return b;
            endfunction
            function automatic int io(inout int a, input int c = a * 2);
                a++;
                return a * 1000 + c;
            endfunction
            function automatic int outer_io(inout int a, input int b = io(k));
                return b;
            endfunction
            function automatic int inner(int a, int c = a * 2);
                return a + c;
            endfunction
            function automatic int twice(int a, int b = inner(a + 1));
                return b;
            endfunction
            function automatic int len(string a, int c = a.len());
                $display("[%s]", a);
                return c;
            endfunction
            function automatic int outer_len(string a, int b = len({a, "xy"}));
                return b;
            endfunction
            function automatic int self(int a, int b = a, int c = a > 0 ? self(a - 1, , 0) : 0);
                return c * 10 + b;
            endfunction
            localparam int P = twice(1);
            H h = new;
            int r;
            initial begin
                $display("%0d %0d %0d", outer(z), twice(1), P);
                r = outer_io(z);
                $display("%0d k=%0d z=%0d", r, k, z);
                r = outer_len("ab");
                $display("%0d", r);
                h.report(1);
                $display("%0d", self(3));
            end
        endmodule
    )") == "5010 6 6\n6010 k=6 z=7\n[abxy]\n4\ntask 1 101\n23\n");
}

TEST_CASE("a fork child calls with a default that reads an earlier formal") {
    CHECK(run_capture(R"(
        module t;
            int g = 5, h = 6;
            task automatic by_value(int a, int n, int b = a + n);
                $display("v %0d %0d %0d", a, n, b);
                if (n > 0) fork
                    by_value(7, n - 1);
                join
            endtask
            task automatic by_ref(ref int a, input int n, input int b = a);
                $display("r %0d %0d %0d", a, n, b);
                if (n > 0) fork
                    by_ref(h, n - 1);
                join
            endtask
            initial begin
                by_value(1, 2);
                by_ref(g, 1);
            end
        endmodule
    )") == "v 1 2 3\nv 7 1 8\nv 7 0 7\nr 5 1 5\nr 6 0 6\n");
}

// Several calls that take one default, where each is waited on and watched.
TEST_CASE("waits and sensitivities over calls whose defaults read earlier formals and plain variables") {
    CHECK(run_capture(R"(
        module t;
            int arr[3] = '{1, 2, 3};
            int k = 1;
            int o1, o2;
            wire [31:0] w;
            function automatic int f(int i, int y = arr[i]);
                return y;
            endfunction
            function int g(int a, int b = a * 2);
                return b;
            endfunction
            always @* o1 = f(0) + f(1) + f(2);
            always_comb o2 = g(k) + g(k + 1);
            assign w = f(k) + g(k);
            initial @(f(0) + f(1)) $display("at %0d", $time);
            initial wait (f(0) + f(1) + f(2) == 51) $display("wait %0d", $time);
            initial $monitor("monitor %0d %0d", f(0) + f(1), g(k) + g(k + 1));
            initial begin
                #1 arr[1] = 20;
                #1 arr[2] = 30;
                #1 k = 2;
                #1 $strobe("strobe %0d", g(k) + g(k + 1));
                $display("%0d %0d %0d", o1, o2, w);
                #1 $finish;
            end
        endmodule
    )") == "monitor 3 6\nat 1\nmonitor 21 6\nwait 2\nmonitor 21 10\n51 10 34\nstrobe 10\n");
}

// A handle that a default passes on, and a call with such a default inside a function, leave
// nothing to find by the default's expression.
TEST_CASE("waits on a handle that a default passes on, and on a body that takes such a default") {
    CHECK(run_capture(R"(
        interface bus;
            int width = 0;
        endinterface
        module t;
            class C;
                int val;
            endclass
            C c = new, d = new;
            bus b1(), b2();
            virtual bus x = b1, y = b2;
            function automatic int passed(C h, C j = h);
                return j.val;
            endfunction
            function automatic int width(virtual bus h, virtual bus v = h);
                return v.width;
            endfunction
            function automatic int read(C h, int v = h.val);
                return v;
            endfunction
            function automatic int helper(C h);
                return read(h);
            endfunction
            int t1, t2, t3;
            initial begin wait (passed(c) + passed(d) == 7) t1 = $time; end
            initial begin wait (width(x) + width(y) == 7) t2 = $time; end
            initial begin wait (helper(c) + helper(d) == 7) t3 = $time; end
            initial begin
                #1 c.val = 3;
                #1 d.val = 4;
                #1 b1.width = 3;
                #1 b2.width = 4;
                #1 $display("%0d %0d %0d", t1, t2, t3);
                $finish;
            end
        endmodule
    )") == "2 4 2\n");
}

// A wait finds what a default reads by the default's expression, which the calls that take it
// share, so a default that reads an earlier formal and an object's state is refused there.
TEST_CASE("a call whose default reads an earlier formal and a property or interface member is not watched") {
    constexpr std::string_view decls   = R"(
        interface bus;
            int width;
        endinterface
        module t;
            class C;
                int val;
                event ev;
                function C me();
                    return this;
                endfunction
                function int get();
                    return val;
                endfunction
                function int own(int k, int y = val + k);
                    return y;
                endfunction
            endclass
            C c = new;
            C objs[2];
            bus b();
            virtual bus v = b;
            virtual bus vs[2];
            int o;
            wire [31:0] w;
            function automatic int handle(C h, int y = h.val); return y; endfunction
            function automatic int element(int i, int y = objs[i].val); return y; endfunction
            function automatic int cast(C h, int y = C'(h).val); return y; endfunction
            function automatic int result(C h, int y = h.me().val); return y; endfunction
            function automatic int method(C h, int y = h.get()); return y; endfunction
            function automatic int vif(virtual bus h, int y = h.width); return y; endfunction
            function automatic int vifs(int i, int y = vs[i].width); return y; endfunction
            function automatic bit trig(event e, bit y = e.triggered); return y; endfunction
            event evs[2];
            function automatic bit nth(int i, bit y = evs[i].triggered); return y; endfunction
            function automatic int picked(int i, virtual bus x = vs[i]); return x.width; endfunction
            function automatic int chosen(int i, virtual bus x = i == 0 ? vs[0] : vs[1]); return x.width; endfunction
            function automatic int passed(virtual bus h, virtual bus x = h); return x.width; endfunction
    )";
    const auto                 refused = [&](std::string_view use) {
        const std::string src  = std::string(decls) + std::string(use) + "\nendmodule\n";
        const std::string text = reject(src);
        CHECK_MESSAGE(text.find("has to be written out") != std::string::npos, use, text);
    };
    for (const std::string_view use : {
           // each context
           "initial wait (handle(c) == 1);",
           "initial @(handle(c));",
           "always @* o = handle(c);",
           "always_comb o = handle(c);",
           "assign w = handle(c);",
           "initial $monitor(handle(c));",
           "initial $strobe(handle(c));",
           // each way to the object, and several calls in one expression
           "initial wait (element(0) == 1 || element(1) == 1);",
           "initial @(element(0) + element(1));",
           "initial wait (vif(v) == 1 || vif(v) == 2);",
           "always @* o = element(0);",
           "always @* o = vifs(0);",
           "always_comb o = vifs(0);",
           "initial wait (c.own(1) == 1);",
           "initial wait (c.own(1) + c.own(2) == 1);",
           "initial wait (cast(c) == 1);",
           "initial wait (method(c) == 1);",
           "initial wait (trig(c.ev));",
           "initial $monitor(result(c));",
           "initial $monitor(cast(c));",
           "initial $monitor(element(0));",
           "initial $strobe(vifs(0));",
           "initial wait (nth(0));",
           "initial wait (picked(0) + picked(1) == 3);",
           "initial @(picked(0) + picked(1));",
           "initial wait (chosen(0) + chosen(1) == 3);",
         }) {
        refused(use);
    }
    // A virtual interface that is passed on as it is picks nothing.
    const std::string control = std::string(decls) + "initial wait (passed(v) == 1);\nendmodule\n";
    CHECK_MESSAGE(lower_text(control).ok, lower_text(control).diagnostic_text());
    // Outside a wait or a watch it is an ordinary call.
    CHECK(lower_text(std::string(decls) + "initial o = handle(c) + element(0) + vifs(0) + c.own(1);\nendmodule\n").ok);
}

TEST_CASE("what a default still cannot name of its own subroutine") {
    const auto refused = [](std::string_view decl, std::string_view what) {
        const std::string src  = "module t;\n  " + std::string(decl) + "\nendmodule\n";
        const std::string text = reject(src);
        CHECK_MESSAGE(text.find(what) != std::string::npos, src, text);
    };
    // Later formals, the formal itself and locals are in tests/lrm/tasks_and_arguments.
    // Nor does a method call find them, which may otherwise name what is declared later.
    refused("function int f(int b = q.size(), int q[$]); return b; endfunction", "used before its declaration");
    refused("function automatic int f(int b = l.len()); string l; return b; endfunction",
            "used before its declaration");
    // An output formal has no value while the arguments are evaluated.
    refused("task k(output int o, input int b = o); o = b; endtask", "cannot read the output formal");
    // A default reads an earlier formal; it cannot write one.
    // LRM 8.26.8: the default of an interface class method is a constant expression.
    refused("interface class I; pure virtual function int m(int x, int y = x); endclass",
            "used before its declaration");
    // Nor is a name that the containing scope declares only later the formal (LRM 6.21).
    refused("function int f(int a, int b = a); return b; endfunction\n  int a;", "used before its declaration");
    refused("typedef int q_t[$];\n"
            "  function int f(q_t q, int n = q.size(), int m = q[0]); return n + m; endfunction\n"
            "  q_t q;",
            "used before its declaration");
    refused("function int f(int a, int b = a++); return b; endfunction", "cannot write");
    refused("typedef struct { int x; } p_t;\n"
            "  function int f(p_t p, int b = (p.x = 1)); return b; endfunction",
            "cannot write");
    refused("function int f(int a[2], int b = a[0]++); return b; endfunction", "cannot write");
    refused("function int f(bit a, bit c, bit [1:0] b = ({a, c} = 0)); return b; endfunction", "cannot write");
    refused("function int f(int a, int b = $sscanf(\"3\", \"%d\", a)); return b; endfunction", "cannot write");
    refused("typedef int aa_t[int];\n"
            "  function int f(aa_t aa, int k, int b = aa.first(k)); return b; endfunction",
            "cannot write");
    refused("task k(int a, output int o = a); o = 1; endtask", "cannot write");
    refused("function automatic int f(ref int a, input int b = a++); return b; endfunction", "cannot write");
    refused("function int f(inout int a, input int b = (a = 1)); return b; endfunction", "cannot write");
    refused("function int f(int a, int b = (a = 3)); return b; endfunction", "cannot write");
    refused("function int g(output int o); o = 1; return 1; endfunction\n"
            "  function int f(int a, int b = g(a)); return b; endfunction",
            "cannot write");
    refused("typedef int q_t[$];\n  function int f(q_t q, int b = q.pop_front()); return b; endfunction",
            "cannot write");
    refused("task k(int a, inout int o = a); o++; endtask", "cannot write");
    refused("task automatic k(int a, ref int r = a); r++; endtask", "cannot write");
    refused("function automatic int g(ref int o); o = 1; return 1; endfunction\n"
            "  function automatic int f(int a, int b = g(a)); return b; endfunction",
            "cannot write");
}

// LRM 13.5.3: a default argument is evaluated in the scope containing the
// subroutine declaration, so it cannot see an enum label declared inline in
// the subroutine header. The body and qualified references still see it.
TEST_CASE("default argument does not see inline enum labels of its own subroutine") {
    CHECK(run_capture(R"(
        module t;
            localparam int GREEN = 7;
            typedef enum {A, B = 5} e_t;
            task show(input enum {RED, GREEN} c, input int n = GREEN);
                $display("task %0d %0d", n, GREEN);
            endtask
            function automatic int fn(input enum {RED, GREEN} c, input int n = GREEN);
                return n * 10 + int'(GREEN);
            endfunction
            task qual(input enum {RED, GREEN} c, input int n = qual.GREEN);
                $display("qual %0d", n);
            endtask
            task outer_enum(input e_t c, input int n = B);
                $display("outer %0d", n);
            endtask
            class C;
                localparam int GREEN = 9;
                function int m(input enum {RED, GREEN} c = m.RED, input int n = GREEN);
                    return n * 10 + int'(GREEN);
                endfunction
            endclass
            C obj;
            initial begin
                show(.c(show.RED));
                $display("fn %0d", fn(.c(fn.RED)));
                qual(.c(qual.RED));
                outer_enum(.c(A));
                obj = new;
                $display("cls %0d", obj.m());
            end
        endmodule
    )") == "task 7 1\nfn 71\nqual 1\nouter 5\ncls 91\n");

    const LowerResult bad_task = lower_text(R"(
        module t;
            task show(input enum {RED, GREEN} c, input int n = GREEN);
                $display("%0d", n);
            endtask
            initial show(.c(show.RED), .n(0));
        endmodule
    )");
    CHECK(!bad_task.ok);
    CHECK(bad_task.diagnostic_text().find("GREEN") != std::string::npos);

    const LowerResult bad_fn = lower_text(R"(
        module t;
            function automatic int f(input enum {RED, GREEN} c, input int n = GREEN);
                return n;
            endfunction
            initial $display("%0d", f(.c(f.RED), .n(0)));
        endmodule
    )");
    CHECK(!bad_fn.ok);
    CHECK(bad_fn.diagnostic_text().find("GREEN") != std::string::npos);

    const LowerResult bad_cls = lower_text(R"(
        module t;
            class C;
                function int m(input enum {RED, GREEN} c = m.RED, input int n = GREEN);
                    return n;
                endfunction
            endclass
            C obj = new;
            initial $display("%0d", obj.m(.n(0)));
        endmodule
    )");
    CHECK(!bad_cls.ok);
    CHECK(bad_cls.diagnostic_text().find("GREEN") != std::string::npos);
}

// LRM 13.5, 4.9.7: the copy-out is a blocking assignment, made at the return.
TEST_CASE("copy-out: an output goes to the object its actual names at the return, whatever its type") {
    CHECK(run_capture(R"(
        module m;
            typedef struct { int a; string s; } s_t;
            class C;
                int x; string s;
                int u[$]; int b[$:7]; int d[]; int k[string]; s_t t; int f[2];
            endclass
            C c, p, r;
            function automatic void fx(output int o);         c = r; o = 7;      endfunction
            function automatic void fs(output string o);      c = r; o = "t";    endfunction
            function automatic void fq(output int o[$]);      c = r; o = {1, 2}; endfunction
            function automatic void fd(output int o[]);       c = r; o = new[3]; endfunction
            function automatic void fk(output int o[string]); c = r; o["a"] = 4; endfunction
            function automatic void ft(output s_t o);         c = r; o = '{3, "z"}; endfunction
            function automatic void ff(output int o[2]);      c = r; o = '{6, 5}; endfunction
            function automatic void io(inout int o[$]);       c = r; o.push_back(9); endfunction
            initial begin
                p = new; r = new;
                c = p; fx(c.x);  $display("x %0d %0d", p.x, r.x);
                c = p; fs(c.s);  $display("s '%s' '%s'", p.s, r.s);
                c = p; fq(c.u);  $display("u %0d %0d", p.u.size(), r.u.size());
                c = p; fq(c.b);  $display("b %0d %0d", p.b.size(), r.b.size());
                c = p; fd(c.d);  $display("d %0d %0d", p.d.size(), r.d.size());
                c = p; fk(c.k);  $display("k %0d %0d", p.k.num(), r.k.num());
                c = p; ft(c.t);  $display("t %0d %0d", p.t.a, r.t.a);
                c = p; ff(c.f);  $display("f %0d %0d", p.f[1], r.f[1]);
                p.u = {5};
                c = p; io(c.u);  $display("io %p %p", p.u, r.u);
            end
        endmodule
    )") == "x 0 7\n"
           "s '' 't'\n"
           "u 0 2\n"
           "b 0 2\n"
           "d 0 3\n"
           "k 0 1\n"
           "t 0 3\n"
           "f 0 5\n"
           "io '{5} '{5, 9}\n");
}

TEST_CASE("copy-out: the index of an actual is evaluated at the return, and at the call for an inout") {
    CHECK(run_capture(R"(
        module m;
            int i, n, a[4], qq[4][$];
            function automatic int next(); n++; return n; endfunction
            function automatic void fi(output int o);     i = 2; o = 7;           endfunction
            function automatic void fio(inout int o);     i = 2; o = o + 1;       endfunction
            function automatic void fq(output int o[$]);  i = 2; o = {1};         endfunction
            function automatic void fqio(inout int o[$]); i = 2; o.push_back(3);  endfunction
            function automatic void fn(output int o);     n += 2; o = 9;          endfunction
            task automatic ti(output int o);     #10 o = 7;    endtask
            task automatic tq(output int o[$]);  #10 o = {8};  endtask
            initial begin
                i = 0; fi(a[i]);        $display("%0d %0d", a[0], a[2]);
                i = 0; a[0] = 10; fio(a[i]); $display("%0d %0d", a[0], a[2]);
                i = 0; fq(qq[i]);       $display("%p %p", qq[0], qq[2]);
                i = 0; qq[0] = {4}; fqio(qq[i]); $display("%p %p", qq[0], qq[2]);
                i = 1; fork ti(a[i]); #5 i = 3; join
                $display("%0d %0d", a[1], a[3]);
                i = 1; fork tq(qq[i]); #5 i = 3; join
                $display("%p %p", qq[1], qq[3]);
                n = 0; fn(a[next()]);   $display("%0d %0d %0d", n, a[1], a[3]);
                n = 0; a = '{5, 60, 7, 8}; fio(a[next()]); $display("%0d %p", n, a);
            end
        endmodule
    )") == "0 7\n"
           "10 11\n"
           "{} '{1}\n"
           "'{4} '{4, 3}\n"
           "0 7\n"
           "{} '{8}\n"
           "3 0 9\n"
           "2 '{5, 60, 61, 8}\n");
}

// LRM 13.5, 9.6.3, 9.7: a process ended by `disable fork` or `kill` does not reach the return.
TEST_CASE("copy-out: a task whose process is ended copies nothing out") {
    CHECK(run_capture(R"(
        module m;
            int v = 1, q[$] = {1}, d[] = '{1, 2};
            task automatic tv(output int o);    o = 7;         #10; endtask
            task automatic tq(output int o[$]); o = {7, 8, 9}; #10; endtask
            task automatic td(inout int o[]);   o = new[5];    #10; endtask
            always @(q.size()) $display("woke %0d", q.size());
            initial begin
                process p;
                fork tv(v); tq(q); td(d); join_none
                #5 disable fork;
                #10 $display("%0d %0d %0d", v, q.size(), d.size());
                fork begin p = process::self(); tq(q); end join_none
                #5 p.kill();
                #10 $display("%0d", q.size());
            end
        endmodule
    )") == "1 1 2\n"
           "1\n");
}

// The order of the copy-outs of one call is Clotho's choice: that of the formals.
TEST_CASE("copy-out: actuals inside containers, and formals that start or end as something else") {
    CHECK(run_capture(R"(
        module m;
            typedef int q_t[$];
            int i, a[4], aa[string][$];
            q_t qq[$]; int u[$];
            function automatic void two(output int x, output int y); x = 1; y = 2; endfunction
            function automatic void grow(output int o[$]);
                qq.push_front({}); qq.push_front({}); o = {1, 2, 3};
            endfunction
            function automatic void gone(output int o[$]);  qq = {}; o = {4}; endfunction
            function automatic void one(output int o[$]);   o.push_back(1); endfunction
            function automatic void entry(output int o[$]); $display("%0d", aa.num()); o = {1}; endfunction
            function automatic void same(inout int x[$], inout int y[$]); x.push_back(1); y.push_back(2); endfunction
            initial begin
                i = 3; two(i, a[i]);       $display("%0d %0d %0d", i, a[1], a[3]);
                u = {9}; qq.push_back(u); u.push_back(9); qq.push_back(u); u = {};
                grow(qq[1]);               $display("%0d %0d %0d %0d", qq[0].size(), qq[1].size(), qq[2].size(), qq[3].size());
                gone(qq[1]);               $display("%0d", qq.size());
                entry(aa["k"]);            $display("%0d %0d", aa.num(), aa["k"].size());
                u = {8, 9}; one(u); one(u); $display("%p", u);
                u = {0}; same(u, u);       $display("%p", u);
            end
        endmodule
    )") == "1 2 0\n"
           "0 3 1 2\n"
           "0\n"
           "0\n"
           "1 1\n"
           "'{1}\n"
           "'{0, 2}\n");
}

// LRM 7.10.5: no element past a bound is kept, at any depth.
TEST_CASE("copy-out: a bound of the actual or of its elements cuts off what does not fit") {
    const Captured c = run_capture_both(R"(
        module m;
            typedef int two_t[$:1];
            typedef int any_t[$];
            two_t a[$], c[$:3], d[], k[string], aa[int][$];
            int   u[$] = {1, 2, 3, 4, 5}, b[$:2];
            function automatic void fq(output any_t o[$]);      o.push_back({1, 2, 3, 4}); endfunction
            function automatic void fb(output any_t o[$:3]);    o.push_back({1, 2, 3, 4}); endfunction
            function automatic void fd(output any_t o[]);       o = new[1]; o[0] = {1, 2, 3, 4}; endfunction
            function automatic void fk(output any_t o[string]); o["x"] = {1, 2, 3, 4}; endfunction
            function automatic void io(inout any_t o[$]);       o[0] = {1, 2, 3, 4}; endfunction
            function automatic void in3(inout int o[$:2]);      $display("%p", o); o[0] = 9; endfunction
            function automatic void in5(inout int o[$:4]);      o = {1, 2, 3, 4, 5}; endfunction
            initial begin
                fq(a);     $display("%p", a);
                fb(c);     $display("%p", c);
                fd(d);     $display("%p", d);
                fk(k);     $display("%p", k["x"]);
                fq(aa[1]); $display("%p", aa[1]);
                a = {};    a.push_back({7}); io(a); $display("%p", a);
                in3(u);    $display("%p", u);
                in5(b);    $display("%p", b);
            end
        endmodule
    )");
    CHECK(c.out == "'{'{1, 2}}\n"
                   "'{'{1, 2}}\n"
                   "'{'{1, 2}}\n"
                   "'{1, 2}\n"
                   "'{'{1, 2}}\n"
                   "'{'{1, 2}}\n"
                   "'{1, 2, 3}\n"
                   "'{9, 2, 3}\n"
                   "'{1, 2, 3}\n");
    // Each of the eight assignments that cut something off warns.
    CHECK(count_of_text(c.err, "overflows") == 8);
}

// LRM 9.6.2 leaves the results of a disabled task open. Clotho gives an inout the value it had
// at the call, as for a scalar or a string; what an output gets is not checked.
TEST_CASE("disable of a task: a container inout keeps the value it had at the call") {
    CHECK(run_capture(R"(
        module m;
            int d[] = '{2, 3}, k[int] = '{4: 5};
            task automatic t(inout int i[], inout int a[int]);
                i = new[9]; a[6] = 6;
                #20;
            endtask
            initial begin
                t(d, k);
                $display("%0t %p %p", $time, d, k);
            end
            initial #2 disable t;
        endmodule
    )") == "2 '{2, 3} '{4:5}\n");
}

// LRM 7.10.5: the bound of a variable holds for what is written to it through a ref argument.
TEST_CASE("copy-out: an output through a ref argument is cut off at the bound of the variable") {
    CHECK(run_capture_both(R"(
        module m;
            int b[$:2], c[$:2], n;
            function automatic void f(output int o[$]);     o = {1, 2, 3, 4, 5}; endfunction
            function automatic void via(ref int r[$]);      f(r);                endfunction
            task automatic joined(ref int r[$]);
                randsequence(main)
                    main : rand join A(r) Z;
                    A(output int o[$]) : { o = {1, 2, 3, 4, 5}; };
                    Z : { n++; };
                endsequence
            endtask
            initial begin
                via(b);
                joined(c);
                $display("%p %p", b, c);
            end
        endmodule
    )")
            .out == "'{1, 2, 3} '{1, 2, 3}\n");
}
