#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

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

void check_rejected(std::string_view source, std::string_view needle) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find(needle) != std::string::npos, r.diagnostic_text());
}

} // namespace

// The `process` class (LRM 9.7). A thread's control block is native storage -- a
// static slot per process, a pooled record per fork child -- and a `process` handle
// is an ordinary class handle onto it. See docs/design/processes.md.
//
// ORACLE. iverilog 13 cannot parse the class at all (`process p;` is a syntax
// error), so it scores nothing here. Verilator 5.050 implements self / status /
// await / kill and object identity, and those cases were cross-checked against it;
// it does NOT implement suspend / resume (an explicit $error) and does not
// re-parent a finished thread's children, so those cases are pinned from the LRM
// text and say so per case.

// -- process::self() and identity (LRM 9.7) -----------------------------------

// Verilator-scored: `process::self()` twice in one thread compares equal. Clotho
// memoizes one object per control block to get this, because a class-handle `==` is
// a bare pointer compare (docs/design/processes.md).
TEST_CASE("process: self() is stable within a thread") {
    const std::string out = run_capture(R"(
        module t;
          process a, b;
          initial begin
            a = process::self();
            b = process::self();
            $display("same=%0d null=%0d", a == b, a == null);
          end
        endmodule
    )");
    CHECK(out == "same=1 null=0\n");
}

// Two different threads get two different handles: identity names the THREAD.
TEST_CASE("process: self() differs between threads") {
    const std::string out = run_capture(R"(
        module t;
          process p1, p2;
          initial begin
            fork
              begin p1 = process::self(); end
              begin p2 = process::self(); end
            join
            $display("distinct=%0d", p1 != p2);
          end
        endmodule
    )");
    CHECK(out == "distinct=1\n");
}

// -- process::status() (LRM 9.7) ----------------------------------------------

// Verilator-scored. RUNNING for the calling thread, WAITING for one parked in a
// blocking statement, FINISHED once it has completed. The state values are slang's
// synthesized enum: FINISHED=0, RUNNING=1, WAITING=2, SUSPENDED=3, KILLED=4.
TEST_CASE("process: status reports RUNNING, WAITING and FINISHED") {
    const std::string out = run_capture(R"(
        module t;
          process me, child;
          initial begin
            me = process::self();
            $display("self=%0d", me.status());
            fork
              begin child = process::self(); #10; end
            join_none
            #1 $display("parked=%0d", child.status());
            #20 $display("done=%0d", child.status());
          end
        endmodule
    )");
    CHECK(out == "self=1\nparked=2\ndone=0\n");
}

// A status enum prints through the ordinary enum-name path: slang's synthesized
// `state` is an ordinary int enum to clotho.
TEST_CASE("process: status().name() renders the enum member") {
    const std::string out = run_capture(R"(
        module t;
          initial begin
            process me = process::self();
            $display("%s", me.status().name());
          end
        endmodule
    )");
    // A static-lifetime declaration initializes in the PreInit process (LRM 6.21),
    // so `me` names that thread, which has finished by the time the body runs.
    CHECK(out == "FINISHED\n");
}

// -- process::await() (LRM 9.7) ----------------------------------------------

// Verilator-scored: await blocks until the target completes, and the target's side
// effects are visible when it returns.
TEST_CASE("process: await blocks until the target completes") {
    const std::string out = run_capture(R"(
        module t;
          process child;
          int n = 0;
          initial begin
            fork
              begin child = process::self(); #100 n = 7; end
            join_none
            #1 child.await();
            $display("t=%0t n=%0d status=%0d", $time, n, child.status());
          end
        endmodule
    )");
    CHECK(out == "t=100 n=7 status=0\n");
}

// Awaiting a thread that has already completed returns in the same instant: the
// wait is a loop around a status test, not an unconditional park.
TEST_CASE("process: await on a finished thread returns at once") {
    const std::string out = run_capture(R"(
        module t;
          process child;
          initial begin
            fork
              begin child = process::self(); #5; end
            join
            child.await();
            $display("t=%0t", $time);
          end
        endmodule
    )");
    CHECK(out == "t=5\n");
}

// Several threads awaiting one target are all woken by its completion: the waiter
// list is unbounded (frame-resident nodes), unlike a static wait bucket.
TEST_CASE("process: two threads await one target") {
    const std::string out = run_capture(R"(
        module t;
          process child;
          initial begin
            fork
              begin child = process::self(); #20; end
            join_none
            #1;
            fork
              begin child.await(); $display("A at %0t", $time); end
              begin child.await(); $display("B at %0t", $time); end
            join
            $display("both done at %0t", $time);
          end
        endmodule
    )");
    // Wake ORDER among threads released by one completion is unspecified (LRM 4.7
    // leaves the order of processes woken by one event arbitrary); the waiter list is
    // push-front, so clotho releases them in reverse link order. Assert the set and
    // the instant, not the order.
    CHECK(out.find("A at 20\n") != std::string::npos);
    CHECK(out.find("B at 20\n") != std::string::npos);
    CHECK(out.find("both done at 20\n") != std::string::npos);
}

// A task runs in its caller's thread (LRM 13.3), so an await inside one parks that
// thread and `process::self()` inside it names the caller, not the activation.
TEST_CASE("process: await and self inside a task name the calling thread") {
    const std::string out = run_capture(R"(
        module t;
          process child, seen;
          task automatic waiter(process p);
            seen = process::self();
            p.await();
          endtask
          initial begin
            process me = null;
            me = process::self();
            fork
              begin child = process::self(); #30; end
            join_none
            #1 waiter(child);
            $display("t=%0t caller=%0d", $time, seen == me);
          end
        endmodule
    )");
    CHECK(out == "t=30 caller=1\n");
}

// -- Refusals (the phases not yet implemented) --------------------------------

// Every method of LRM 9.7 is implemented, so what is pinned here is the shape of the
// surface rather than a gap: a `process` handle behaves like any other class handle,
// and the still-unimplemented std classes keep their own refusal
// (tests/class_test.cpp).
TEST_CASE("process: a handle is an ordinary class handle") {
    const std::string out = run_capture(R"(
        module t;
          class Holder;
            process p;
          endclass
          initial begin
            Holder h = new;
            $display("null=%0d", h.p == null);
            h.p = process::self();
            $display("set=%0d same=%0d", h.p != null, h.p == process::self());
          end
        endmodule
    )");
    CHECK(out == "null=1\nset=1 same=1\n");
}

// `process` is abstract in slang, so a user `new` is rejected before clotho sees it
// -- objects exist because threads do.
TEST_CASE("process: cannot be constructed with new") {
    check_rejected("module m; initial begin process p; p = new; end endmodule",
                   "cannot create instance of virtual class 'process'");
}

// -- process::kill() (LRM 9.7) and `disable fork` (LRM 9.6.3) ------------------

// Verilator-scored (5.050 prints `status=4 ticks=3` / `after ticks=3` for this
// exact source): a killed thread stops at once and reads KILLED immediately, before
// it has unwound -- the state is set where `kill` runs, not where the thread notices.
TEST_CASE("process: kill stops a thread and reports KILLED at once") {
    const std::string out = run_capture(R"(
        module t;
          process child;
          int ticks = 0;
          initial begin
            fork
              begin child = process::self(); forever begin #10; ticks++; end end
            join_none
            #35 child.kill();
            $display("status=%0d ticks=%0d", child.status(), ticks);
            #100 $display("after ticks=%0d", ticks);
          end
        endmodule
    )");
    CHECK(out == "status=4 ticks=3\nafter ticks=3\n");
}

// R23 x S1 (docs/design/scheduler-rules.md). LRM-pinned: 9.7 has `kill` terminate the process,
// so an `always` parked at its leading event control, which Clotho subscribes to once (S1) instead of
// re-arming it, runs no more once killed. iverilog has no process class and Verilator cannot score an
// always. The kill force-wakes the parked always, whose loop had no abort poll after that park: the
// body ran once more and the always went on.
TEST_CASE("process: kill of an always parked at its static control stops it") {
    const std::string out = run_capture(R"(
        module t;
          process p;
          reg clk = 0;
          int n = 0;
          always @(posedge clk) begin
            p = process::self();
            n++;
            $display("body n=%0d", n);
          end
          initial begin
            #1 clk = 1;
            #1 clk = 0;
            #1 p.kill();
            #1 clk = 1;
            #1 clk = 0;
            #1 clk = 1;
            #10 $display("end n=%0d status=%0d", n, p.status());
          end
        endmodule
    )");
    CHECK(out == "body n=1\nend n=1 status=4\n");
}

// LRM-pinned: 9.7 kills "the given process and all its sub-processes", and 9.6.3
// spells out that descendants include those of children that already terminated.
// Verilator cannot score this -- its control block detaches a finished thread's
// children instead of re-parenting them -- so the expectation is the LRM text.
TEST_CASE("process: kill reaches a whole subtree") {
    const std::string out = run_capture(R"(
        module t;
          process child;
          initial begin
            fork
              begin
                child = process::self();
                fork
                  begin #200 $display("grandchild ran"); end
                join_none
                #400 $display("child ran");
              end
            join_none
            #35 child.kill();
            #500 $display("end t=%0t", $time);
          end
        endmodule
    )");
    CHECK(out == "end t=535\n");
}

// A thread parked inside a time-consuming task call is parked in an INNER frame, and
// the whole chain has to unwind: the innermost activation aborts at its poll, wakes
// its caller, and the caller aborts at its own. This is the case remote `disable`
// still refuses (`hard_park`), and it is why the control block carries an activation
// stack rather than one occupant slot.
TEST_CASE("process: kill unwinds a thread parked inside a task call") {
    const std::string out = run_capture(R"(
        module t;
          process deep;
          task automatic slow();
            #50 $display("task returned");
          endtask
          initial begin
            fork
              begin deep = process::self(); slow(); $display("body after task"); end
            join_none
            #5 deep.kill();
            #100 $display("end t=%0t status=%0d", $time, deep.status());
          end
        endmodule
    )");
    CHECK(out == "end t=105 status=4\n");
}

// Killing a parent that is parked at a `join` with a live child: the join record
// outlives the parent's frame (it is heap and reference-counted once a design has
// process control), so the child's epilogue cannot write through a freed frame.
// Under ASan this is the case that catches the ownership change being wrong.
TEST_CASE("process: kill a parent parked at a join") {
    const std::string out = run_capture(R"(
        module t;
          process parent;
          initial begin
            fork
              begin
                parent = process::self();
                fork
                  begin #500 $display("join child ran"); end
                join
                $display("parent past join");
              end
            join_none
            #10 parent.kill();
            #600 $display("end t=%0t", $time);
          end
        endmodule
    )");
    CHECK(out == "end t=610\n");
}

// Killing the calling thread ends it where the call is: nothing else would ever
// resume it to notice the mark, so the abort is taken directly.
TEST_CASE("process: kill of self ends the caller") {
    const std::string out = run_capture(R"(
        module t;
          initial begin
            process me = null;
            me = process::self();
            $display("before");
            me.kill();
            $display("after - unreachable");
          end
          initial #10 $display("other thread still runs");
        endmodule
    )");
    CHECK(out == "before\nother thread still runs\n");
}

// A kill of a thread that has already completed has no effect (the state is already
// terminal), and a second kill of a killed thread is likewise a no-op.
TEST_CASE("process: kill of a completed thread is a no-op") {
    const std::string out = run_capture(R"(
        module t;
          process child;
          initial begin
            fork
              begin child = process::self(); #5; end
            join
            child.kill();
            child.kill();
            $display("status=%0d t=%0t", child.status(), $time);
          end
        endmodule
    )");
    CHECK(out == "status=0 t=5\n");
}

// `disable fork` (LRM 9.6.3) ends every descendant of the calling thread and leaves
// the caller running -- the same walk as `kill`, with the root spared. LRM-pinned.
TEST_CASE("process: disable fork ends the descendants only") {
    const std::string out = run_capture(R"(
        module t;
          int n = 0, m = 0;
          initial begin
            fork
              begin forever begin #10 n++; end end
              begin forever begin #10 m++; end end
            join_none
            #35 disable fork;
            $display("at kill n=%0d m=%0d", n, m);
            #50 $display("later n=%0d m=%0d caller alive", n, m);
          end
        endmodule
    )");
    CHECK(out == "at kill n=3 m=3\nlater n=3 m=3 caller alive\n");
}

// `await` on a killed thread returns: KILLED is a completion as far as 9.7's await
// is concerned, which is also what keeps an awaiting thread from hanging forever.
TEST_CASE("process: await returns when the target is killed") {
    const std::string out = run_capture(R"(
        module t;
          process child;
          initial begin
            fork
              begin child = process::self(); #1000; end
            join_none
            fork
              begin #20 child.kill(); end
              begin #1 child.await(); $display("await returned at %0t status=%0d", $time, child.status()); end
            join
          end
        endmodule
    )");
    CHECK(out == "await returned at 20 status=4\n");
}

// LRM-pinned (9.7: a killed process "shall be terminated"; Verilator cannot score
// kill-an-awaiter -- its await is a plain join barrier). The regression this
// guards: `await` is a RETRY LOOP inside one instruction, so the abort poll
// lower_region emits after the instruction is never reached while the loop is
// parked. The killed awaiter was force-woken, unlinked, re-tested, re-parked -- and
// then ran its continuation when the target finished, minutes of simulated time
// after it was killed. It must never run again.
TEST_CASE("process: killing a thread parked in await terminates it") {
    const std::string out = run_capture(R"(
        module t;
          process aw, tg;
          int n = 0;
          initial begin
            fork
              begin tg = process::self(); #50; end
            join_none
            fork
              begin
                aw = process::self();
                tg.await();
                n  = 1;
                $display("killed awaiter ran at %0t", $time);
              end
            join_none
            #10 aw.kill();
            #60 $display("t=%0t n=%0d aw=%0d tg=%0d", $time, n, aw.status(), tg.status());
          end
        endmodule
    )");
    CHECK(out == "t=70 n=0 aw=4 tg=0\n");
}

// -- process::suspend() / resume() (LRM 9.7) -----------------------------------

// LRM-pinned: Verilator 5.050 refuses `suspend()` outright ($error), so it is no
// oracle for any of these. The rule being encoded is 9.7's own sentence about
// resume: "Calling resume on a process that was suspended while blocked on another
// condition shall re-sensitize the process ... If the wait condition is now true or
// the original delay has transpired, the process is scheduled onto the Active or
// Reactive region, so as to continue its execution in the current time step."
//
// So: a thread suspended while parked on a #20 does NOT run at 20, and the resume
// at 45 continues it AT 45.
TEST_CASE("process: a suspended thread does not run, and resume continues it now") {
    const std::string out = run_capture(R"(
        module t;
          process w;
          int n = 0;
          initial begin
            fork
              begin w = process::self(); #20 n = 1; $display("worker at %0t", $time); end
            join_none
            #5  w.suspend();
            #40 $display("t=%0t n=%0d status=%0d", $time, n, w.status());
            w.resume();
            #1  $display("t=%0t n=%0d status=%0d", $time, n, w.status());
          end
        endmodule
    )");
    CHECK(out == "t=45 n=0 status=3\nworker at 45\nt=46 n=1 status=0\n");
}

// A self-suspend "takes place immediately" and the thread resumes at the statement
// after the call, which is what makes `suspend` a function rather than a task here.
TEST_CASE("process: a thread can suspend itself and be resumed by another") {
    const std::string out = run_capture(R"(
        module t;
          initial begin
            process me = null;
            me = process::self();
            fork
              begin #10 me.resume(); end
            join_none
            $display("before t=%0t", $time);
            me.suspend();
            $display("after t=%0t status=%0d", $time, me.status());
          end
        endmodule
    )");
    CHECK(out == "before t=0\nafter t=10 status=1\n");
}

// LRM 9.7: suspending a process that waits on a delay desensitizes it, so `w` does not run
// at 10 and continues at the resume. The function calls suspend() on another process. The
// fork branch is lowered before the function, whose body must not see its coroutine.
TEST_CASE("process: a function suspends another thread in a design that forks") {
    const std::string out = run_capture(R"(
        module t;
          process w;
          function void stop(); w.suspend(); endfunction
          initial begin w = process::self(); #10 $display("w at %0t", $time); end
          initial begin
            fork #1; join
            #4 stop();
            #20 w.resume();
          end
        endmodule
    )");
    CHECK(out == "w at 25\n");
}

// Suspending a completed thread has nothing to suspend, and resuming a thread that
// is not suspended is a no-op (LRM 9.7 says nothing about either, so the conservative
// reading is that neither changes a terminal or running state).
TEST_CASE("process: suspend and resume are no-ops on a completed thread") {
    const std::string out = run_capture(R"(
        module t;
          process child;
          initial begin
            fork
              begin child = process::self(); #5; end
            join
            child.suspend();
            child.resume();
            $display("status=%0d t=%0t", child.status(), $time);
          end
        endmodule
    )");
    CHECK(out == "status=0 t=5\n");
}

// -- kill and disable of suspended threads, and KILLED by disable (LRM 9.6.2, 9.7) ------
//
// LRM-pinned (iverilog 13 has no process class). 9.7: "The kill() function forcibly
// terminates the given process ... All such processes shall be terminated before kill()
// returns."

// A thread that suspended itself and is killed runs nothing after `suspend()`.
TEST_CASE("process: a thread killed while it is suspended by itself runs nothing more") {
    const std::string out = run_capture(R"(
        module t;
          process p;
          int n = 0;
          initial begin
            p = process::self();
            p.suspend();
            n = 1;
            #1 n = 2;
          end
          initial #22 begin
            p.kill();
            #5 $display("t=%0t n=%0d %s", $time, n, p.status().name());
          end
        endmodule
    )");
    CHECK(out == "t=27 n=0 KILLED\n");
}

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

// A thread suspended after its #10 expired is parked with no source; disable fork and
// kill must still end it, so that wait fork returns.
TEST_CASE("process: disable fork and kill end a thread suspended with its wake pending") {
    const std::string out = run_capture(R"(
        module t;
          process c, r;
          initial begin
            fork begin c = process::self(); #10 $display("c ran"); end join_none
            #2 c.suspend();
            #20 disable fork;
            wait fork;
            $display("wait fork at %0t, c %s", $time, c.status().name());
          end
          initial begin
            fork begin r = process::self(); #10 $display("r ran"); end join_none
            #2 r.suspend();
            #30 r.kill();
            wait fork;
            $display("wait fork at %0t, r %s", $time, r.status().name());
          end
        endmodule
    )");
    CHECK(out == "wait fork at 22, c KILLED\nwait fork at 32, r KILLED\n");
}

// 9.7: KILLED is "via kill() or disable". A fork child ended by a disable of its block,
// of a block it was forked in, or an initial ended by a disable of its block.
TEST_CASE("process: a thread ended by a disable reads KILLED") {
    const std::string out = run_capture(R"(
        module t;
          process c, g, i1, k;
          initial begin : I1
            i1 = process::self();
            #100 $display("I1 never");
          end
          initial begin
            fork begin : C c = process::self(); #100 $display("C never"); end join_none
            begin : B
              fork begin g = process::self(); #100 $display("g never"); end join_none
              #50;
            end
            $display("after B at %0t", $time);
          end
          initial begin
            fork begin k = process::self(); #100; end join_none
            #1 disable I1;
            disable C;
            disable B;
            #1 $display("c=%s g=%s i1=%s k=%s", c.status().name(), g.status().name(),
                        i1.status().name(), k.status().name());
          end
        endmodule
    )");
    CHECK(out == "after B at 1\nc=KILLED g=KILLED i1=KILLED k=WAITING\n");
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

// LRM 9.6.3 and 9.7 name no exception for the thread that runs the disable: a thread that
// disables its own outermost block is terminated by a disable and reads KILLED.
TEST_CASE("process: a thread disabling its own outermost block reads KILLED") {
    const std::string out = run_capture(R"(
        module t;
          process a, b;
          initial begin : A
            a = process::self();
            #1 disable A;
            $display("never");
          end
          initial begin
            fork begin : B b = process::self(); #1 disable B; $display("never"); end join_none
            #3 $display("a=%s b=%s", a.status().name(), b.status().name());
          end
        endmodule
    )");
    CHECK(out == "a=KILLED b=KILLED\n");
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

// LRM-pinned. The barrier covers the whole subtree, not just immediate children: the
// grandchild here finishes last (150) and that is when `wait fork` returns.
TEST_CASE("process: wait fork blocks on the whole descendant set") {
    const std::string out = run_capture(R"(
        module t;
          initial begin
            fork
              begin #30 $display("child at %0t", $time); end
              begin #10 fork begin #40 $display("grandchild at %0t", $time); end join_none end
            join_none
            wait fork;
            $display("wait fork returned at %0t", $time);
          end
        endmodule
    )");
    CHECK(out == "child at 30\ngrandchild at 50\nwait fork returned at 50\n");
}

// With no live descendants the barrier is one pointer test and costs no suspend.
TEST_CASE("process: wait fork with nothing forked returns at once") {
    const std::string out = run_capture(R"(
        module t;
          initial begin
            #7 wait fork;
            $display("t=%0t", $time);
          end
        endmodule
    )");
    CHECK(out == "t=7\n");
}

// The same retry-loop hazard as the killed awaiter, on the other loop: `wait fork`
// re-tests `first_child == null` after every wake. Killing the waiter also kills its
// descendant, so the child list DOES go empty -- which is exactly what made this
// silent: the barrier was satisfied, the loop exited, and the killed thread ran its
// continuation. LRM 9.7 says it is terminated. LRM-pinned.
TEST_CASE("process: killing a thread parked in wait fork terminates it") {
    const std::string out = run_capture(R"(
        module t;
          process w;
          int n = 0;
          initial begin
            fork
              begin
                w = process::self();
                fork begin #50; end join_none
                wait fork;
                n = 1;
                $display("killed waiter ran at %0t", $time);
              end
            join_none
            #10 w.kill();
            #60 $display("t=%0t n=%0d w=%0d", $time, n, w.status());
          end
        endmodule
    )");
    CHECK(out == "t=70 n=0 w=4\n");
}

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

// Twin instances run one body (cli_test: --stat=unit-code), each with the control block
// and random stream of its own process: one kills itself and the other survives, and
// the streams are not the same stream.
TEST_CASE("process: twin instances keep their own control block and random stream") {
    const std::string out = run_capture(R"(
        module m(input int k, output int unsigned a);
          process p;
          initial begin
            p = process::self();
            #k;
            a = $urandom;
            if (k == 1) p.kill();
            #5 $display("%m survived %0d", k);
          end
        endmodule
        module t;
          int unsigned x0, x1;
          m m0(.k(1), .a(x0));
          m m1(.k(2), .a(x1));
          initial #20 $display("distinct=%0d", x0 != x1);
        endmodule
    )");
    CHECK(out == "t.m1 survived 2\ndistinct=1\n");
}
