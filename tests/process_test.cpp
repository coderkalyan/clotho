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
