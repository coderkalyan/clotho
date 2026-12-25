#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"

using namespace clotho;
using test::check_rejected;
using test::run_capture;

// -- kill and disable of suspended threads, and KILLED by disable (LRM 9.6.2, 9.7) ------
//
// LRM-pinned (iverilog 13 has no process class). 9.7: "The kill() function forcibly
// terminates the given process ... All such processes shall be terminated before kill()
// returns."

// 9.6.2: a disable that lands on a suspended thread is taken when it is resumed.
TEST_CASE("process: a disable that lands while a thread is suspended is taken when it resumes") {
    const std::string out = run_capture(R"(
        module t;
          process p;
          int n = 0;
          initial begin
            begin : B
              p = process::self();
              p.suspend();
              n = 1;
            end
            $display("after B at %0t n=%0d", $time, n);
          end
          initial begin
            #5 disable B;
            #5 p.resume();
          end
        endmodule
    )");
    CHECK(out == "after B at 10 n=0\n");
}

// LRM 9.6.2: a function may disable a block that did not call it. The task is lowered before
// the function, whose body must not see its coroutine.
TEST_CASE("process: a function disables a block in a design with a task") {
    const std::string out = run_capture(R"(
        module t;
          task tick(); #1; endtask
          function void stop(); disable blk; endfunction
          initial begin : blk
            #10 $display("never");
          end
          initial begin
            tick();
            #4 stop();
            #20 $display("done at %0t", $time);
          end
        endmodule
    )");
    CHECK(out == "done at 25\n");
}

// LRM 9.6.3: "The disable construct terminates a process when applied to the named block or
// statement being executed by the process." A fork branch that is directly the task enable
// is such a process. A branch that has not reached the task yet is not executing it, and
// the disable has no effect on it (9.6.2: a block not currently executing).
TEST_CASE("process: a fork branch that is a task enable ends KILLED when the task is disabled") {
    const std::string out = run_capture(R"(
        module t;
          process h[2];
          task automatic tk(int k); h[k] = process::self(); #50 $display("tk %0d done at %0t", k, $time); endtask
          initial begin
            fork
              tk(0);
              begin #5 tk(1); end
            join_none
            #1 disable tk;
            #10 $display("h0=%s h1=%s", h[0].status().name(), h[1].status().name());
          end
        endmodule
    )");
    CHECK(out == "h0=KILLED h1=WAITING\ntk 1 done at 55\n");
}

// LRM 9.6.2: a disable terminates the activity of the block, and 9.7 reads KILLED for a process
// so terminated; a suspended process is not exempt. The thread is terminated when the disable
// runs, as a kill terminates it: status KILLED and await returns at once, not at a resume.
TEST_CASE("process: a disable ends a suspended thread at once") {
    const std::string out = run_capture(R"(
        module t;
          process p, c;
          initial begin : I
            p = process::self();
            #10 $display("I ran");
          end
          initial begin
            fork begin : C c = process::self(); #10 $display("C ran"); end join_none
            #2 p.suspend();
            c.suspend();
            #20 disable I;
            disable C;
            $display("p=%s c=%s at %0t", p.status().name(), c.status().name(), $time);
            p.await();
            c.await();
            wait fork;
            $display("awaited at %0t", $time);
          end
        endmodule
    )");
    CHECK(out == "p=KILLED c=KILLED at 22\nawaited at 22\n");
}

// -- `wait fork` (LRM 9.6.1) ---------------------------------------------------

// `wait fork` stays refused inside an assertion action block, and for an identity
// reason rather than a region one: the block runs on the monitor process's thread.
TEST_CASE("process: wait fork is refused in an assertion action block") {
    check_rejected("module t; bit clk, a, b;"
                   " ap: assert property (@(posedge clk) a |=> b) else wait fork;"
                   " endmodule",
                   "the descendants it would wait for are the monitor process's");
}

// -- srandom / get_randstate / set_randstate (LRM 9.7, 18.14) -------------------

// Verilator-scored for the shape (it implements all three), though the state STRING
// is implementation-defined and so is not compared with Verilator's: what is pinned
// is the contract -- a state captured and restored replays the same draws, and the
// same seed reproduces the same stream.
TEST_CASE("process: randstate round-trips and srandom is reproducible") {
    const std::string out = run_capture(R"(
        module t;
          process p;
          string st;
          int a, b, c;
          initial begin
            p = process::self();
            p.srandom(7);
            a  = $urandom();
            st = p.get_randstate();
            b  = $urandom();
            p.set_randstate(st);
            c  = $urandom();
            p.srandom(7);
            $display("len=%0d replay=%0d reseed=%0d", st.len(), b == c, $urandom() == a);
          end
        endmodule
    )");
    CHECK(out == "len=64 replay=1 reseed=1\n");
}

// LRM 18.14: the generator is PER PROCESS, so seeding through a handle reaches that
// thread's stream and not the caller's. Reseeding mid-flight changes what the target
// draws next, which is the whole point of the method.
TEST_CASE("process: srandom through a handle reseeds that thread") {
    const std::string out = run_capture(R"(
        module t;
          process w;
          int x1 = 0, x2 = 0;
          initial begin
            fork
              begin
                w = process::self();
                #1  x1 = $urandom();
                #10 x2 = $urandom();
              end
            join_none
            #5  w.srandom(99);
            #20 $display("changed=%0d", x1 != x2);
          end
        endmodule
    )");
    CHECK(out == "changed=1\n");
}

// Two threads seeded identically draw identical streams -- random stability per
// thread (LRM 18.14.1), reached here through the handle rather than at the fork.
TEST_CASE("process: two threads seeded alike draw alike") {
    const std::string out = run_capture(R"(
        module t;
          int u = 0, v = 0;
          initial begin
            fork
              begin process s = null; s = process::self(); s.srandom(1234); u = $urandom(); end
              begin process s = null; s = process::self(); s.srandom(1234); v = $urandom(); end
            join
            $display("equal=%0d", u == v);
          end
        endmodule
    )");
    CHECK(out == "equal=1\n");
}

// A finished activation leaves its thread's activation list before its frame is freed. The
// clocking block's sampler runs again at every step under one control block. Under extra asserts
// the scheduler checker reports a frame left on the list (R23.1).
TEST_CASE("process: a finished activation is on no activation list") {
    CHECK(run_capture(R"(
        module top;
          logic clk = 0, d = 0;
          always #5 clk = ~clk;
          clocking cb @(posedge clk); input d; endclocking
          initial begin
            fork #100; join_none
            disable fork;
            @(cb) $display("%b", cb.d);
            @(cb) $display("%b", cb.d);
            $finish(0);
          end
        endmodule
    )") == "0\n0\n");
}

// -- The process tree and its waiters (LRM 9.6.1, 9.6.3, 9.7) ---------------------------

// The example of 9.6.1: `wait fork` in the task returns when the immediate children of the
// process have ended, the ones the initial, the task and the function forked, while two
// grandchildren still run.
TEST_CASE("process: wait fork waits for immediate children, not their descendants") {
    CHECK(run_capture(R"(
        module t;
          initial begin
            fork
              fork #5; join_none
              #10;
            join_none
            wait fork;
            $display("wf %0d", $time);
          end
        endmodule
    )") == "wf 10\n");
    CHECK(run_capture(R"(
        module t;
          initial begin
            fork #1; #2; join_none
            do_test();
          end
          task do_test();
            fork
              #3; #4;
              fork #20 $display("d1 %0d", $time); #30 $display("d2 %0d", $time); join_none
            join_none
            do_sequence();
            wait fork;
            $display("wf %0d", $time);
          endtask
          function void do_sequence(); fork #5; #6; join_none endfunction
        endmodule
    )") == "wf 6\nd1 20\nd2 30\n");
}

// 9.6.1: a child that had ended before the `wait fork`, with a grandchild still running, is
// not waited for.
TEST_CASE("process: wait fork does not wait for the children of an ended child") {
    CHECK(run_capture(R"(
        module t;
          function void f(); fork fork #10 $display("g1 %0d", $time); join_none join_none endfunction
          task k(); fork fork #20 $display("g2 %0d", $time); join_none join_none #1; endtask
          initial begin f(); k(); #4 wait fork; $display("wf %0d", $time); end
        endmodule
    )") == "wf 5\ng1 10\ng2 20\n");
}

// 9.6.3: `disable fork` ends all descendants, "including descendants of subprocesses that have
// already terminated", which `wait fork` leaves running.
TEST_CASE("process: disable fork reaches the descendants wait fork does not wait for") {
    CHECK(run_capture(R"(
        module t;
          initial begin
            fork begin fork #100 $display("never"); join_none end join_none
            #1 wait fork;
            $display("wf %0d", $time);
            disable fork;
          end
        endmodule
    )") == "wf 1\n");
}

// 9.7: "calling kill() on a process in either the FINISHED or KILLED state will forcibly
// terminate any descendant subprocesses of that process".
TEST_CASE("process: kill on a finished process ends its descendants") {
    CHECK(run_capture(R"(
        module t;
          process p, c, g;
          initial begin
            fork begin
              p = process::self();
              fork begin
                c = process::self();
                fork begin g = process::self(); #10 $display("never"); end join_none
              end join_none
            end join_none
            fork #10 $display("sibling %0d", $time); join_none
            #1 p.kill();
            $display("%s %s %s", p.status().name(), c.status().name(), g.status().name());
          end
        endmodule
    )") == "FINISHED FINISHED KILLED\nsibling 10\n");
}

// The `initial`s of a program keep what they forked: the program ends it once all of them have
// ended (LRM 24.3), and `kill` on the handle of one that ended reaches it before that (9.7).
TEST_CASE("process: kill on an ended program initial ends its descendants") {
    CHECK(run_capture(R"(
        program pr;
          process p;
          initial begin p = process::self(); fork #10 $display("never"); join_none end
          initial begin #1 $display("%s", p.status().name()); p.kill(); #20 $display("done"); end
        endprogram
        module t; pr a(); endmodule
    )") == "FINISHED\ndone\n");
}

// A handle outlives its thread. 9.7 gives suspend and resume of an ended process no effect.
TEST_CASE("process: the handle of an ended process keeps working") {
    CHECK(run_capture(R"(
        module t;
          process h, a;
          initial begin
            fork h = process::self(); join_none
            #1 h.kill(); h.suspend(); h.resume(); h.await();
            $display("%s %0d", h.status().name(), $time);
            fork begin a = process::self(); fork #100 $display("never"); join_none end join_none
            #1 h = a; a = null;
            h.await();
            h.kill(); h.kill();
            $display("%s %0d", h.status().name(), $time);
          end
        endmodule
    )") == "FINISHED 1\nFINISHED 2\n");
}

// 9.7 `await` returns when the process ends, here one that has waited at an `expect` and then
// at `wait fork`, with and without children of its own.
TEST_CASE("process: await returns after its target used expect and wait fork") {
    CHECK(run_capture(R"(
        module t;
          bit clk;
          initial repeat (6) #5 clk = ~clk;
          process p, q;
          initial begin
            p = process::self();
            fork #30; join_none
            expect (@(posedge clk) 1'b1);
            wait fork;
            $display("p wf %0t", $time);
          end
          initial begin
            q = process::self();
            expect (@(posedge clk) 1'b1);
            wait fork;
            $display("q wf %0t", $time);
          end
          initial begin #1 q.await(); $display("q over %0t %s", $time, q.status().name()); end
          initial begin #1 p.await(); $display("p over %0t %s", $time, p.status().name()); end
        endmodule
    )") == "q wf 5\nq over 5 FINISHED\np wf 30\np over 30 FINISHED\n");
}

// A thread that leaves `await` or `wait fork` by `kill` or `disable` is not woken again by what
// it waited for, and the others waiting for the same thread still are.
TEST_CASE("process: a kill or disable ends a wait for another thread") {
    CHECK(run_capture(R"(
        module t;
          process target, killed, other;
          initial begin target = process::self(); #10; end
          initial begin killed = process::self(); #1 target.await(); $display("never"); end
          initial begin
            begin : b
              #1 target.await();
              $display("never");
            end
            $display("left b %0t", $time);
            #20 $display("done %0t", $time);
          end
          initial begin other = process::self(); #1 target.await(); $display("other %0t", $time); end
          initial begin
            fork #10; join_none
            begin : w
              wait fork;
              $display("never");
            end
            $display("left w %0t", $time);
            #20 $display("done %0t", $time);
          end
          initial begin
            #3 killed.kill();
            disable b;
            #1 disable w;
            #1 $display("%s", killed.status().name());
          end
        endmodule
    )") == "left b 3\nleft w 4\nKILLED\nother 10\ndone 23\ndone 24\n");
}

// 9.7: suspension does not end `await` or `wait fork`; a process whose wait is over while it is
// suspended goes on at `resume`.
TEST_CASE("process: a suspended process leaves await and wait fork when it is resumed") {
    CHECK(run_capture(R"(
        module t;
          process a, b;
          initial begin
            a = process::self();
            fork #5; join_none
            wait fork;
            $display("a %0t", $time);
          end
          initial begin b = process::self(); wait (a != null); a.await(); $display("b %0t", $time); end
          initial begin #1 a.suspend(); b.suspend(); #10 a.resume(); #10 b.resume(); end
        endmodule
    )") == "a 11\nb 21\n");
}
