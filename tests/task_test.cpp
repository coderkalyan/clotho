#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module and return everything it wrote to stdout. Tasks under test are
// driven from `initial` blocks that report with $display, so the captured text is
// the observable behavior (mirrors function_test.cpp). Behavior was cross-checked
// against Icarus Verilog while developing these cases.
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

// $time is readable inside a task (it carries the wheel, unlike a function).
TEST_CASE("$time inside a task reads the live clock") {
    constexpr std::string_view src = R"(
        module m;
            task automatic report;
                #7 $display("t=%0d", $time);
            endtask
            initial report;
        endmodule
    )";
    CHECK(run_capture(src) == "t=7\n");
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
    CHECK(reject(src).find("subroutine-local variable") != std::string::npos);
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

// LRM 3.14.2.3: a delay inside a subroutine is expressed in the time units of
// the scope that DECLARES the subroutine, never the one that calls it. The body
// is lowered once and shared by every call site, so scaling it by the caller
// would leave at most one caller correct -- here the package task's `#5` is 5 ns
// even though the only caller measures time in microseconds. `$time` read in the
// body follows the same scope, and the caller's own `$time` still reports in the
// caller's units (5 ns rounds to 0 us). Cross-checked against Icarus Verilog.
TEST_CASE("a package task's delay and $time use the declaring scope's timescale") {
    const std::string out = run_capture(R"(`timescale 1ns/1ns
        package p;
            task automatic w5; #5; $display("task %0d", $time); endtask
        endpackage
        `timescale 1us/1ns
        module m;
            import p::*;
            initial begin w5(); $display("caller %0d", $time); end
        endmodule
    )");
    CHECK(out == "task 5\ncaller 0\n");
}

// The same package task called from two modules with different timescales. Both
// wake at the same absolute instant (5 ns), and each caller reports it in its
// own units -- 0 in microseconds, 5000 in picoseconds. This is the case the
// caller-scaled lowering could not express at all.
TEST_CASE("one package task serves callers of different timescales") {
    const std::string out = run_capture(R"(`timescale 1ns/1ns
        package p;
            task automatic w5; #5; endtask
        endpackage
        `timescale 1us/1ns
        module mu; import p::*; initial begin w5(); $display("us %0d", $time); end endmodule
        `timescale 1ps/1ps
        module mp; import p::*; initial begin w5(); $display("ps %0d", $time); end endmodule
    )");
    CHECK(out.find("us 0\n") != std::string::npos);
    CHECK(out.find("ps 5000\n") != std::string::npos);
}

// A real delay rounds to the precision of the scope that declares the code
// running it (LRM 22.7). Inside a task that is the task's own scope, so the
// wheel tick has to divide that precision -- the tick computation reads
// subroutine bodies for real delays, not just procedural blocks. #1.5 in a
// 1ns/1ps module is 1500 ps, and $time in that module rounds it to 2 ns.
TEST_CASE("a real delay inside a task rounds to the declaring scope's precision") {
    const std::string out = run_capture(R"(`timescale 1ns/1ps
        module m;
            task automatic w; #1.5; endtask
            initial begin w(); $display("%0d %0t", $time, $time); end
        endmodule
    )");
    CHECK(out == "2 2000\n");
}

// LRM 13.5, 4.9.7: the copy-out is a blocking assignment, made at the return. Note 127 in
// docs/LRM_NOTES.md.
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
           "'{} '{1}\n"
           "'{4} '{4, 3}\n"
           "0 7\n"
           "'{} '{8}\n"
           "3 0 9\n"
           "2 '{5, 60, 61, 8}\n");
}

// LRM 13.5, 9.6.3: a killed process does not reach the return.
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
            q_t qq[$]; int b[$:2], u[$];
            function automatic void two(output int x, output int y); x = 1; y = 2; endfunction
            function automatic void grow(output int o[$]);
                qq.push_front({}); qq.push_front({}); o = {1, 2, 3};
            endfunction
            function automatic void gone(output int o[$]);  qq = {}; o = {4}; endfunction
            function automatic void one(output int o[$]);   o.push_back(1); endfunction
            function automatic q_t  both(output int o[$]);  o = {1, 2}; return o; endfunction
            function automatic void entry(output int o[$]); $display("%0d", aa.num()); o = {1}; endfunction
            function automatic void same(inout int x[$], inout int y[$]); x.push_back(1); y.push_back(2); endfunction
            initial begin
                i = 3; two(i, a[i]);       $display("%0d %0d %0d", i, a[1], a[3]);
                u = {9}; qq.push_back(u); u.push_back(9); qq.push_back(u); u = {};
                grow(qq[1]);               $display("%0d %0d %0d %0d", qq[0].size(), qq[1].size(), qq[2].size(), qq[3].size());
                gone(qq[1]);               $display("%0d", qq.size());
                entry(aa["k"]);            $display("%0d %0d", aa.num(), aa["k"].size());
                b = both(u);               $display("%p %p", b, u);
                u = {8, 9}; one(u); one(u); $display("%p", u);
                u = {0}; same(u, u);       $display("%p", u);
            end
        endmodule
    )") == "1 2 0\n"
           "0 3 1 2\n"
           "0\n"
           "0\n"
           "1 1\n"
           "'{1, 2} '{1, 2}\n"
           "'{1}\n"
           "'{0, 2}\n");
}

// LRM 7.10.5: no element past a bound is kept, at any depth.
TEST_CASE("copy-out: a bound of the actual or of its elements cuts off what does not fit") {
    CHECK(run_capture(R"(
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
    )") == "'{'{1, 2}}\n"
           "'{'{1, 2}}\n"
           "'{'{1, 2}}\n"
           "'{1, 2}\n"
           "'{'{1, 2}}\n"
           "'{'{1, 2}}\n"
           "'{1, 2, 3}\n"
           "'{9, 2, 3}\n"
           "'{1, 2, 3}\n");
}

// LRM 9.6.2 leaves the results open. As for a scalar or a string: an inout has the value it had at
// the call, and an output a default value.
TEST_CASE("disable of a task skips its container copy-out") {
    CHECK(run_capture(R"(
        module m;
            int q[$] = {1}, d[] = '{2, 3}, k[int] = '{4: 5};
            task automatic t(output int o[$], inout int i[], inout int a[int]);
                o = {7, 8}; i = new[9]; a[6] = 6;
                #20 o = {};
            endtask
            initial begin
                t(q, d, k);
                $display("%0t %p %p %p", $time, q, d, k);
            end
            initial #2 disable t;
        endmodule
    )") == "2 '{} '{2, 3} '{4:5}\n");
}
