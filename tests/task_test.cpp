#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "Subprocess.h"

using namespace clotho;
using test::reject;
using test::run_capture;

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
    CHECK(u_res.diagnostic_text().find("unsupported-construct") != std::string::npos);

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
