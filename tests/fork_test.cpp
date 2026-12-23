#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"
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

// Several designs run side by side, so their lines interleave: compare the lines as a sorted
// set. Every line carries its time.
void check_sorted_lines(const std::string& out, std::vector<std::string> want) {
    std::vector<std::string> got;
    for (size_t begin = 0; begin < out.size();) {
        const size_t end = out.find('\n', begin);
        got.push_back(out.substr(begin, end - begin));
        begin = end == std::string::npos ? out.size() : end + 1;
    }
    std::sort(got.begin(), got.end());
    std::sort(want.begin(), want.end());
    CHECK(got == want);
}

} // namespace

// fork … join (LRM 9.3.2), V1. Values cross-checked against Icarus Verilog 13.
// Child execution order among same-instant children is LRM-unspecified; Clotho
// runs them in source order, so the deterministic checks below assume that.

TEST_CASE("fork: zero-time children all run before the join completes") {
    const std::string out = run_capture(R"(
        module t;
          initial begin
            fork
              $display("A");
              $display("B");
            join
            $display("done");
          end
        endmodule
    )");
    CHECK(out == "A\nB\ndone\n");
}

TEST_CASE("fork: parent blocks until the last child finishes") {
    // B finishes at 5, A at 10; join resumes the parent at 10.
    const std::string out = run_capture(R"(
        module t;
          initial begin
            fork
              begin #10 $display("A@%0t", $time); end
              begin #5  $display("B@%0t", $time); end
            join
            $display("done@%0t", $time);
          end
        endmodule
    )");
    CHECK(out == "B@5\nA@10\ndone@10\n");
}

TEST_CASE("fork: event-controlled children write shared parent variables") {
    const std::string out = run_capture(R"(
        module t;
          logic [7:0] a = 0, b = 0;
          logic clk = 0;
          always #5 clk = ~clk;
          initial begin
            fork
              begin @(posedge clk) a = 8'd11; end
              begin @(posedge clk) b = 8'd22; end
            join
            $display("a=%0d b=%0d t=%0t", a, b, $time);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "a=11 b=22 t=5\n");
}

TEST_CASE("fork: join serializes reuse across loop iterations") {
    // Each iteration blocks at the join, so children never overlap: the bounded
    // static ring holds (docs/design/processes.md).
    const std::string out = run_capture(R"(
        module t;
          logic [7:0] a = 0, b = 0;
          initial begin
            for (int i = 0; i < 3; i = i + 1) begin
              fork
                a = a + 8'd1;
                b = b + 8'd2;
              join
            end
            $display("a=%0d b=%0d", a, b);
          end
        endmodule
    )");
    CHECK(out == "a=3 b=6\n");
}

TEST_CASE("fork: nonblocking assigns from children commit") {
    const std::string out = run_capture(R"(
        module t;
          logic clk = 0; logic [7:0] q1 = 0, q2 = 0;
          always #5 clk = ~clk;
          initial begin
            fork
              repeat (2) @(posedge clk) q1 <= q1 + 8'd1;
              repeat (2) @(posedge clk) q2 <= q2 + 8'd2;
            join
            #1 $display("q1=%0d q2=%0d", q1, q2);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "q1=2 q2=4\n");
}

TEST_CASE("fork: single-child and empty forks") {
    const std::string out = run_capture(R"(
        module t;
          initial begin
            fork $display("solo"); join
            fork join
            $display("after");
          end
        endmodule
    )");
    CHECK(out == "solo\nafter\n");
}

// The two statically-sized structures a fork child reaches whose capacity used to
// ignore fork width entirely. Both overran silently: the wait bucket was sized by
// the PROCESS count (a width-4 fork already stored past the end and resumed a
// garbage handle), and the `#0` batch is a bump allocator with no bounds check.
// Values cross-checked against Icarus Verilog 13.

TEST_CASE("fork: children waiting on one edge fit the dynamic wait bucket") {
    // Eight children park on (clk, posedge) at the same instant. `wait_counts`
    // reserved `mod_.processes().size()` slots for ALL task waits together — three
    // here — so this stored four entries past the end of clotho.wait.clk.dyn.pos.
    // Blocking adds to one variable, so the total is order-independent.
    const std::string out = run_capture(R"(
        module t;
          bit clk = 0;
          int hits = 0;
          always #5 clk = ~clk;
          initial begin
            fork
              begin @(posedge clk); hits = hits + 1; end
              begin @(posedge clk); hits = hits + 1; end
              begin @(posedge clk); hits = hits + 1; end
              begin @(posedge clk); hits = hits + 1; end
              begin @(posedge clk); hits = hits + 1; end
              begin @(posedge clk); hits = hits + 1; end
              begin @(posedge clk); hits = hits + 1; end
              begin @(posedge clk); hits = hits + 1; end
            join
            $display("hits=%0d t=%0t", hits, $time);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "hits=8 t=5\n");
}

TEST_CASE("fork: children parked on #0 fit the inactive batch") {
    // Every child parks on the inactive (#0) batch at once, so the batch has to be
    // sized by fork width like the ring is. Overrunning it is silent: the push is a
    // bump store with no mask, and its guard is emitted only for a design that
    // forks.
    const std::string out = run_capture(R"(
        module t;
          int n = 0;
          initial begin
            fork
              #0 n = n + 1;
              #0 n = n + 1;
              #0 n = n + 1;
              #0 n = n + 1;
              #0 n = n + 1;
              #0 n = n + 1;
              #0 n = n + 1;
              #0 n = n + 1;
            join
            $display("n=%0d t=%0t", n, $time);
          end
        endmodule
    )");
    CHECK(out == "n=8 t=0\n");
}

// fork … join inside a TASK body (LRM 9.3.2 with 13.4.2). slang itself rejects
// `join` / `join_any` inside a function, so a task is the only subroutine that can
// reach the lowering. Values cross-checked against Icarus Verilog 13.

TEST_CASE("fork: join inside a task blocks the caller until the last child") {
    const std::string out = run_capture(R"(
        module t;
          logic [7:0] a = 0, b = 0;
          task run;
            fork
              begin #10 a = 8'd11; end
              begin #5  b = 8'd22; end
            join
            $display("a=%0d b=%0d t=%0t", a, b, $time);
          endtask
          initial begin
            run;
            $display("after t=%0t", $time);
          end
        endmodule
    )");
    CHECK(out == "a=11 b=22 t=10\nafter t=10\n");
}

TEST_CASE("fork: a task containing a fork survives concurrent activations") {
    // The ring-capacity case. One task body, three live activations at once, each
    // forking three children that all mature at the same instant: nine child
    // handles ready together, where counting child BODIES would have reserved
    // three (ensure_active_queue's derivation). Blocking adds to one variable, so
    // the total is order-independent and the check does not assume a child order.
    const std::string out = run_capture(R"(
        module t;
          int c = 0;
          task automatic bump;
            fork
              begin #5 c = c + 1; end
              begin #5 c = c + 10; end
              begin #5 c = c + 100; end
            join
          endtask
          initial begin
            fork
              bump;
              bump;
              bump;
            join
            $display("c=%0d t=%0t", c, $time);
          end
        endmodule
    )");
    CHECK(out == "c=333 t=5\n");
}

TEST_CASE("fork: a child reads and writes the enclosing task's formal and local") {
    // The capture path: `n` is a formal, `m` an automatic local, and both live only
    // in the task's frame. Each child takes them as ArgDir::Ref formals, so the
    // second child's write to `m` is visible to the task after the join.
    const std::string out = run_capture(R"(
        module t;
          task automatic show(input int n);
            int m;
            m = n * 2;
            fork
              begin #1 $display("child n=%0d m=%0d", n, m); end
              begin #2 m = m + 1; end
            join
            $display("after m=%0d t=%0t", m, $time);
          endtask
          initial show(3);
        endmodule
    )");
    CHECK(out == "child n=3 m=6\nafter m=7 t=2\n");
}

TEST_CASE("fork: one task's fork, two concurrent calls, children reading its formals") {
    // Multiple activations AND capture at once: each activation's children must see
    // their own frame's `d` and `v`, not the other's.
    const std::string out = run_capture(R"(
        module t;
          logic [7:0] x = 0, y = 0;
          task automatic inner(input int d, input logic [7:0] v);
            fork
              begin #(d)     x = x + v; end
              begin #(2 * d) y = y + v; end
            join
            $display("inner d=%0d t=%0t", d, $time);
          endtask
          initial begin
            fork
              inner(5, 8'd1);
              inner(2, 8'd16);
            join
            $display("x=%0d y=%0d t=%0t", x, y, $time);
          end
        endmodule
    )");
    CHECK(out == "inner d=2 t=4\ninner d=5 t=10\nx=17 y=17 t=10\n");
}

// What capture used to refuse, under `join`. The old ABI passed a pointer to a
// packed slot, so a `fork..join` child could capture only what that could carry (a
// packed integral or a dynamic array); a string, real, unpacked, queue or class
// handle was named and refused. The storage rule is now one GC box per captured
// variable for every join kind, so the repertoire is the declared type
// (docs/design/processes.md).
TEST_CASE("fork: a join child captures a non-integral task local") {
    const std::string out = run_capture(R"(
        module t;
          typedef struct { int a; string s; } pair_t;
          task automatic show;
            string  s = "hi";
            real    r = 1.5;
            pair_t  p = '{7, "in"};
            int     q[$];
            q.push_back(3);
            fork
              #1 $display("%s %0.1f %0d %s %0d", s, r, p.a, p.s, q[0]);
              #2 begin s = "bye"; r = 2.5; end
            join
            $display("after %s %0.1f", s, r);
          endtask
          initial show;
        endmodule
    )");
    CHECK(out == "hi 1.5 7 in 3\nafter bye 2.5\n");
}

// A bare property reference inside a method captures the METHOD'S `this`, not the
// property: value_lvalue re-roots such a reference at the `this` automatic, and that
// automatic is a real slang ValueSymbol living in the frame like any other, so it
// boxes and travels by exactly the same machinery. Refused outright before, for every
// join kind, because a handle was not one of the ref ABI's carryable types.
TEST_CASE("fork: a child reads and writes a class property through the implicit this") {
    const std::string out = run_capture(R"(
        module t;
          class C;
            int    v = 1;
            string n = "c";
            task go();
              fork
                #1 begin v = v + 10; $display("child v=%0d n=%s", v, n); end
                #2 $display("later v=%0d", v);
              join
              $display("after v=%0d", v);
            endtask
            task spawn();
              fork
                #3 $display("detached v=%0d this.n=%s", v, this.n);
              join_none
            endtask
          endclass
          initial begin
            C c;
            c = new();
            c.spawn();
            c.go();
            #5 $display("end v=%0d", c.v);
          end
        endmodule
    )");
    // `go`'s join holds the caller to t=2, so `after` precedes the detached child
    // `spawn` left on the wheel for t=3 -- which still runs, and still reads the same
    // object, after the activation that spawned it returned.
    CHECK(out ==
          "child v=11 n=c\n"
          "later v=11\n"
          "after v=11\n"
          "detached v=11 this.n=c\n"
          "end v=11\n");
}

// `disable fork` (LRM 9.6.3) and `wait fork` (LRM 9.6.1) both land with the
// `process` control blocks that carry the descendant set they need -- the behaviour
// is pinned in tests/process_test.cpp.
// What fork keeps here is the ring-bound reasoning the detaching kinds rest on.

// `disable` reaching INTO a detached child (LRM 9.6.2 × 9.3.2). A `join_none` child
// can outlive its parent, so its blocks are the case a single occupant slot could
// never have covered: the block keeps a list of the activations inside it, and one
// `disable` ends every one. Oracle: iverilog.
TEST_CASE("fork: a detached child's block can be disabled from another process") {
    CHECK(run_capture(R"(
        module t;
          initial begin
            fork
              begin : detached
                #10 $display("never at %0t", $time);
              end
            join_none
            $display("past join_none at %0t", $time);
          end
          initial #5 disable detached;
          initial #30 $finish;
        endmodule
    )") == "past join_none at 0\n");
}

// Two detached activations of one task, both inside the same block, ended by one
// statement -- both callers then run their own continuation.
TEST_CASE("fork: one disable ends the same block in every detached activation") {
    CHECK(run_capture(R"(
        module t;
          task worker;
            begin : blk
              #10 $display("never at %0t", $time);
            end
            $display("worker done at %0t", $time);
          endtask
          initial begin
            fork
              worker;
              worker;
            join_none
            $display("spawned at %0t", $time);
          end
          initial #5 disable t.worker.blk;
          initial #30 $finish;
        endmodule
    )") == "spawned at 0\nworker done at 5\nworker done at 5\n");
}

// fork … join_none / join_any (LRM 9.3.2). Values cross-checked against Icarus
// Verilog 13, except where noted: iverilog's vvp aborts on either kind inside an
// automatic task (vthread.cc:3793, of_JOIN_DETACH assertion), so those cases are
// pinned from the LRM instead. Same source-order caveat as above — iverilog runs
// same-instant children in the reverse order, which LRM 9.3.2 permits, so every
// check below is either order-independent or ordered by delay.

TEST_CASE("fork: join_none does not run its children at the fork") {
    // The whole point of join_none: the parent does not block, so it reaches its
    // next statement BEFORE any child body runs. Children start when it blocks.
    const std::string out = run_capture(R"(
        module t;
          initial begin
            fork
              $display("child");
            join_none
            $display("parent");
            #1 $display("end");
          end
        endmodule
    )");
    CHECK(out == "parent\nchild\nend\n");
}

TEST_CASE("fork: a join_none child outlives the parent that spawned it") {
    // The parent ends at time 0 with a child still parked on the wheel. The join
    // record cannot live in the parent's frame for this to work — it is heap and
    // reference-counted, and the child holds the last reference.
    const std::string out = run_capture(R"(
        module t;
          initial begin
            fork
              #5 $display("late@%0t", $time);
            join_none
            $display("gone@%0t", $time);
          end
        endmodule
    )");
    CHECK(out == "gone@0\nlate@5\n");
}

TEST_CASE("fork: join_none spawns an unbounded number of live children") {
    // A loop around a join_none accumulates children with no static bound — the
    // shape the whole capacity argument rests on (docs/design/processes.md). 100 of
    // them are live at one instant, well past the one-slot-per-process baseline.
    const std::string out = run_capture(R"(
        module t;
          int done = 0;
          task automatic kid;
            #1 done = done + 1;
          endtask
          initial begin
            for (int i = 0; i < 100; i = i + 1) begin
              fork
                kid;
              join_none
            end
            #10 $display("done=%0d", done);
          end
        endmodule
    )");
    CHECK(out == "done=100\n");
}

TEST_CASE("fork: unbounded join_none children all fit one signal's wait bucket") {
    // Every spawned child parks on the same (clk, posedge). The dynamic wait bucket
    // is sized statically, so an unbounded fork kind has to saturate its bound; a
    // per-activation count would have reserved one slot for the whole loop.
    const std::string out = run_capture(R"(
        module t;
          bit clk = 0;
          int hits = 0;
          always #5 clk = ~clk;
          task automatic kid;
            @(posedge clk);
            hits = hits + 1;
          endtask
          initial begin
            for (int i = 0; i < 40; i = i + 1) begin
              fork
                kid;
              join_none
            end
            repeat (3) @(posedge clk);
            $display("hits=%0d", hits);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "hits=40\n");
}

TEST_CASE("fork: join_any resumes on the first child and leaves the rest running") {
    const std::string out = run_capture(R"(
        module t;
          initial begin
            fork
              begin #10 $display("A@%0t", $time); end
              begin #5  $display("B@%0t", $time); end
              begin #20 $display("C@%0t", $time); end
            join_any
            $display("resumed@%0t", $time);
            #30 $display("end@%0t", $time);
          end
        endmodule
    )");
    CHECK(out == "B@5\nresumed@5\nA@10\nC@20\nend@35\n");
}

TEST_CASE("fork: join_any does not run the siblings it is not waiting for") {
    // Both children would complete without blocking. join_any must proceed on the
    // first one rather than running them all, or it is `join` with extra steps: n is
    // 1 at the display, not 2. Both children do the same thing, so the check does
    // not depend on which of them runs first.
    const std::string out = run_capture(R"(
        module t;
          int n = 0;
          initial begin
            fork
              n = n + 1;
              n = n + 1;
            join_any
            $display("n=%0d t=%0t", n, $time);
          end
        endmodule
    )");
    CHECK(out == "n=1 t=0\n");
}

TEST_CASE("fork: a second fork site does not disturb the first's live children") {
    // The join_any parent walks on to another fork while its `#9` sibling is still
    // live. A single record slot reused across sites would have the second fork's
    // init stomp the first's live count.
    const std::string out = run_capture(R"(
        module t;
          int a = 0, b = 0;
          initial begin
            fork
              begin #1 a = a + 1; end
              begin #9 a = a + 10; end
            join_any
            fork
              begin #2 b = b + 1; end
              begin #3 b = b + 2; end
            join
            #20 $display("a=%0d b=%0d t=%0t", a, b, $time);
          end
        endmodule
    )");
    CHECK(out == "a=11 b=3 t=24\n");
}

TEST_CASE("fork: join_none children reach the NBA region") {
    // A child the parent never waits for still stages into the NBA region — the
    // classify walk covers fork-child bodies regardless of join kind.
    const std::string out = run_capture(R"(
        module t;
          bit clk = 0;
          logic [7:0] q = 0;
          always #5 clk = ~clk;
          initial begin
            fork
              @(posedge clk) q <= q + 8'd3;
            join_none
            repeat (2) @(posedge clk);
            $display("q=%0d", q);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "q=3\n");
}

TEST_CASE("fork: join_none inside a task returns without blocking the caller") {
    // LRM-pinned: iverilog's vvp aborts on a detaching fork inside an automatic
    // task (of_JOIN_DETACH assertion), so it cannot oracle this. join_none never
    // blocks, so the task returns at time 0 and its child still fires at #2.
    const std::string out = run_capture(R"(
        module t;
          int n = 0;
          task automatic spawner;
            fork
              #2 n = n + 1;
            join_none
            $display("spawner returns@%0t", $time);
          endtask
          initial begin
            spawner;
            #5 $display("n=%0d@%0t", n, $time);
          end
        endmodule
    )");
    CHECK(out == "spawner returns@0\nn=1@5\n");
}

TEST_CASE("fork: join_any inside a task resumes it on the first completion") {
    // LRM-pinned for the same reason as above. The task resumes at #1 with n = 1;
    // its #6 sibling keeps running and has added 10 by #11.
    const std::string out = run_capture(R"(
        module t;
          int n = 0;
          task automatic pick;
            fork
              #1 n = n + 1;
              #6 n = n + 10;
            join_any
          endtask
          initial begin
            pick;
            $display("mid n=%0d@%0t", n, $time);
            #10 $display("end n=%0d@%0t", n, $time);
          end
        endmodule
    )");
    CHECK(out == "mid n=1@1\nend n=11@11\n");
}

// A detaching child capturing a task automatic. LRM 9.3.2 makes a reference to an
// enclosing scope's automatic a reference to THAT variable -- which is why the clause
// has to spell `automatic int k = j;` to get a copy -- so parent and child share one
// `k` and the child's write is visible to the parent. Copying at spawn would lose it.
// iverilog agrees on the sharing; Verilator copies and deviates.
//
// The storage is a per-variable GC box, which is what lets the child outlive the
// activation the variable was declared in.
TEST_CASE("fork: a join_none child shares the task automatic it captures") {
    const std::string out = run_capture(R"(
        module t;
          task automatic go;
            int k = 1;
            fork
              #1 k = k + 1;
            join_none
            #2 $display("parent k=%0d", k);
          endtask
          initial go;
        endmodule
    )");
    CHECK(out == "parent k=2\n");
}

TEST_CASE("fork: join_any children share the task automatic they capture") {
    const std::string out = run_capture(R"(
        module t;
          task automatic go;
            int k = 1;
            fork
              #1 k = k + 1;
              #2 k = k + 2;
            join_any
            $display("after join_any k=%0d", k);
            #3 $display("end k=%0d", k);
          endtask
          initial go;
        endmodule
    )");
    CHECK(out == "after join_any k=2\nend k=4\n");
}

TEST_CASE("fork: join_none in an assertion action block queues into Reactive") {
    // An action block is lowered as a task body and lives in the Reactive region, so
    // its join_none children have to be queued onto the REACTIVE ring, not the active
    // one (emit_region_push). The action block still observes none of the child's
    // effect -- n is 0 there and 1 once the child has run.
    const std::string out = run_capture(R"(
        module t;
          bit clk = 0;
          int n = 0;
          bit fail = 0;
          always #5 clk = ~clk;
          assert property (@(posedge clk) !fail)
            else begin
              fork
                n = n + 1;
              join_none
              $display("action@%0t n=%0d", $time, n);
            end
          initial begin
            #7 fail = 1;
            #10 $display("done n=%0d", n);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "action@15 n=0\ndone n=1\n");
}

// fork … join_none inside a FUNCTION (LRM 13.4.4: "fork-join_none constructs shall
// be allowed inside a function", and within one the children may hold anything a
// task may). `join` / `join_any` there are illegal SV and slang rejects them.
//
// Ordering is pinned from the LRM (9.3.2 Table 9-1: the children start when the
// calling THREAD next blocks or ends, not when the function returns) rather than
// from iverilog, which rejects a delay in such a child outright and runs delay-free
// ones at the fork. Verilator 5.050 --timing agrees with the values below.
TEST_CASE("fork: join_none in a function schedules children without blocking") {
    const std::string out = run_capture(R"(
        module t;
          int n = 0;
          function void spawn;
            fork
              n = n + 1;
              #5 n = n + 10;
            join_none
            $display("fn done n=%0d", n);
          endfunction
          initial begin
            spawn;
            $display("after call n=%0d@%0t", n, $time);
            #1 $display("mid n=%0d@%0t", n, $time);
            #10 $display("end n=%0d@%0t", n, $time);
          end
        endmodule
    )");
    CHECK(out == "fn done n=0\nafter call n=0@0\nmid n=1@1\nend n=11@11\n");
}

TEST_CASE("fork: join_none in a function called from a task") {
    const std::string out = run_capture(R"(
        module t;
          int n = 0;
          function void spawn;
            fork
              #2 n = n + 1;
            join_none
          endfunction
          task automatic go;
            spawn;
            #1 $display("task n=%0d@%0t", n, $time);
          endtask
          initial begin
            go;
            #5 $display("end n=%0d@%0t", n, $time);
          end
        endmodule
    )");
    CHECK(out == "task n=0@1\nend n=1@6\n");
}

// An `always_comb` IS an always procedure, so 13.4.4 allows it to reach a spawning
// function, and it spawns once per evaluation. The process stays on the thunk path
// (is_simple_always is syntactic on the process body and a Call is not a barrier),
// which is fine: a thunk has the state and wheel it needs and the rings are globals.
TEST_CASE("fork: join_none in a function called from always_comb") {
    const std::string out = run_capture(R"(
        module t;
          int a = 0;
          int n = 0;
          int y;
          function int bump(int x);
            fork
              #1 n = n + 1;
            join_none
            return x + 1;
          endfunction
          always_comb y = bump(a);
          initial begin
            #2 a = 1;
            #5 $display("y=%0d n=%0d@%0t", y, n, $time);
          end
        endmodule
    )");
    CHECK(out == "y=2 n=2@7\n");
}

TEST_CASE("fork: a loop of calls accumulates one live child per call") {
    const std::string out = run_capture(R"(
        module t;
          int n = 0;
          function void spawn;
            fork
              #3 n = n + 1;
            join_none
          endfunction
          initial begin
            for (int i = 0; i < 8; i++) begin
              spawn;
            end
            #1 $display("mid n=%0d", n);
            #10 $display("end n=%0d", n);
          end
        endmodule
    )");
    CHECK(out == "mid n=0\nend n=8\n");
}

// LRM 13.4.4: the child is scheduled as if a task had spawned it. LRM 9.6.2: a `disable` of
// a block that is not executing has no effect. The child is on B's disable list, and the
// function, lowered after it, must not poll the child's node.
TEST_CASE("fork: a function forks in a block that a disable names") {
    const std::string out = run_capture(R"(
        module t;
          int n;
          function void f();
            begin : B
              fork #10 n = 7; join_none
            end
          endfunction
          initial begin
            f();
            #20 disable f.B;
            $display("n=%0d at %0t", n, $time);
          end
        endmodule
    )");
    CHECK(out == "n=7 at 20\n");
}

// A child spawned inside a function belongs to the CALLING thread (its control
// block is the caller's, LRM 9.6.3's descendant relation), so the caller's
// `wait fork` and `disable fork` reach it with no extra plumbing.
TEST_CASE("fork: wait fork and disable fork reach a child spawned in a function") {
    const std::string waited = run_capture(R"(
        module t;
          int n = 0;
          function void spawn;
            fork
              #1 n = n + 1;
              #3 n = n + 1;
            join_none
          endfunction
          initial begin
            spawn;
            wait fork;
            $display("waited n=%0d@%0t", n, $time);
          end
        endmodule
    )");
    CHECK(waited == "waited n=2@3\n");

    const std::string killed = run_capture(R"(
        module t;
          int n = 0;
          function void spawn;
            fork
              #1 n = n + 1;
              #3 n = n + 1;
            join_none
          endfunction
          initial begin
            spawn;
            #2 disable fork;
            #5 $display("killed n=%0d@%0t", n, $time);
          end
        endmodule
    )");
    CHECK(killed == "killed n=1@7\n");
}

// A function's formals are exactly what LRM 13.4.4's own `watch_for_zero` example
// captures, and the function's frame is gone the moment it returns -- so this is the
// case that made copy-into-the-frame unworkable and the GC box necessary. The child
// runs after the call has returned and still reads the captured handle.
TEST_CASE("fork: a join_none child outlives the function whose local it captured") {
    const std::string out = run_capture(R"(
        module t;
          function void spawn(int k);
            fork
              #1 $display("child k=%0d", k);
            join_none
          endfunction
          initial begin
            spawn(3);
            $display("returned");
            #2 $display("end");
          end
        endmodule
    )");
    CHECK(out == "returned\nchild k=3\nend\n");
}

// 13.4.4's example itself, in the shape clotho can express today: a captured class
// HANDLE formal, read by the child two units after the function returned. The old ABI
// refused this twice over -- a detached child could not capture at all, and a handle
// was not one of the capturable types.
TEST_CASE("fork: a join_none child reads a captured class handle after the call returns") {
    const std::string out = run_capture(R"(
        class IntClass;
          int a = 5;
        endclass
        module t;
          function automatic bit watch(IntClass p);
            fork
              begin #2 $display("child a=%0d", p.a); end
            join_none
            return (p.a == 0);
          endfunction
          IntClass c;
          initial begin
            c = new;
            $display("ret=%0b", watch(c));
            #1 c.a = 9;
            #3 $display("end a=%0d", c.a);
          end
        endmodule
    )");
    CHECK(out == "ret=0\nchild a=9\nend a=9\n");
}

// A child whose ONLY reference to the enclosing activation is a bare call to a sibling
// method. `bump();` resolves against the enclosing `this` (resolve_method_this) without
// naming it, so neither the capture walk nor the box scan saw a reference: the walk
// only recognised `this` through a bare PROPERTY read, and install_capture_boxes
// early-returned on an empty candidate set. The child then lowered a call with no
// receiver and was refused ("class method call without an object handle"), which is
// what uvm_task_phase::execute does with `exec_task(comp, phase)`.
//
// `n` is read through the captured handle, so the assertion also pins that the child
// mutates the SAME object the caller holds, not a copy.
TEST_CASE("fork: a join_none child may call a sibling method on the captured this") {
    const std::string out = run_capture(R"(
        class W;
          int n;
          task automatic bump(); n++; endtask
          virtual function void go();
            fork
              begin #1 bump(); end
            join_none
          endfunction
        endclass
        module t;
          W w;
          initial begin
            w = new;
            w.go();
            $display("after go n=%0d", w.n);
            #2 $display("later n=%0d", w.n);
          end
        endmodule
    )");
    CHECK(out == "after go n=0\nlater n=1\n");
}

// LRM 9.3.2's own idiom, which is the case the whole model turns on. Without an
// explicit `automatic` copy the children share the loop variable, so all three read
// its final value -- iverilog prints `4 4 4` and slang warns about it by name
// (-Wfork-loop-var, "all loop iterations will see the same stale value"). Verilator
// prints `1 2 3`, which is the deviation this deliberately does not copy.
//
// In a process this already held, because a process local gets static signal-like
// storage; the point of the test is that it now holds in a TASK, where the variable
// really is frame-resident and the capture used to be refused outright.
TEST_CASE("fork: join_none children in a task share the loop variable") {
    const std::string out = run_capture(R"(
        module t;
          task automatic go;
            for (int j = 1; j <= 3; ++j)
              fork
                $write("%0d ", j);
              join_none
            #1 $display("| shared");
          endtask
          initial go;
        endmodule
    )");
    CHECK(out == "4 4 4 | shared\n");
}

// LRM 9.3.2's spawn-time initialization, which is the other half of V4:
//
//   "Variables declared in the block_item_declaration of a fork-join block shall be
//    initialized to their initialization value expression whenever execution enters
//    their scope and before any processes are spawned."
//
// The clause's own example, verbatim, and it exercises BOTH declaration positions at
// once -- which is why it is the case to pin. `k` is declared in the FORK's
// block_item_declaration, so it is initialized in the parent at each execution of the
// fork and each child sees its own value ("local copy, k, for each value of j"): 1, 2,
// 3. `m` is declared in a `begin ... end` NESTED in the fork, which is a different
// block, so it is initialized when that block is entered -- when the child body runs,
// after the loop -- and the clause states the answer in a comment of its own: "the
// value of m is 4".
//
// Verilator 5.050 prints `123` for `k`, agreeing on the fork-scope half, and `<m1>
// <m2><m3>` for `m`, which contradicts the clause's own comment; the value below is
// the clause's. iverilog 13 cannot oracle any of this -- it rejects the construct
// outright with "sorry: Overriding the default variable lifetime is not yet
// supported".
TEST_CASE("fork: LRM 9.3.2's own example initializes a fork-scope declaration at the spawn") {
    const std::string out = run_capture(R"(
        module t;
          initial
            for (int j = 1; j <= 3; ++j)
              fork
                automatic int k = j;
                #k $write("%0d", k);
                begin
                  automatic int m = j;
                  #(3 + j) $write("<m%0d>", m);
                end
              join_none
          initial #20 $display("|");
        endmodule
    )");
    CHECK(out == "123<m4><m4><m4>|\n");
}

// The three positions a loop variable can be read from, side by side, because the
// whole clause turns on their being different and a single implementation mistake
// collapses any two of them into one answer. This replaces the refusal that used to
// stand here (the guard read "LRM 9.3.2 initializes it at the spawn"), which refused
// the body-local form as well as the fork-scope one.
//
//   bare `j`        -- a reference to the enclosing automatic IS that one variable
//                      (9.3.2), so every child reads its final value: 444. This is the
//                      deliberate reading and it
//                      is NOT changed by spawn-time initialization.
//   fork-scope `k`  -- the clause's opt-in to a per-iteration copy: 123.
//   body-local `m`  -- a declaration of the CHILD's own block, entered when the child
//                      runs: 444, the clause's "the value of m is 4".
//
// The failure modes this catches, all of which look like a working feature:
// per-ACTIVATION rather than per-ENTRY storage for `k` prints 333 (one box written
// three times, every child reading the last value); treating the fork-scope
// declaration as a child-body-local prints 444; treating a body-local as fork-scope
// prints 123 for `m`, which is what Verilator does.
//
// Measured on Verilator 5.050 --timing: `444|123|123|` -- it agrees on the first two
// and conflates the third.
TEST_CASE("fork: a fork's own declaration, a child block's declaration and a bare capture differ") {
    const std::string out = run_capture(R"(
        module t;
          task automatic bare();
            for (int j = 1; j <= 3; ++j)
              fork
                #4 $write("%0d", j);
              join_none
            #9 $write("|");
          endtask
          task automatic fork_scope();
            for (int j = 1; j <= 3; ++j)
              fork
                automatic int k = j;
                #k $write("%0d", k);
              join_none
            #9 $write("|");
          endtask
          task automatic body_local();
            for (int j = 1; j <= 3; ++j)
              fork
                begin
                  automatic int m = j;
                  #m $write("%0d", m);
                end
              join_none
            #9 $display("|");
          endtask
          initial begin
            bare();
            fork_scope();
            body_local();
          end
        endmodule
    )");
    CHECK(out == "444|123|444|\n");
}

// The idiom Accellera UVM uses in three critical paths -- uvm_phase_hopper.svh:381,
// uvm_objection.svh:818 (a LABELLED fork) and uvm_sequencer_base.svh:855 -- reduced to
// its shape: a class-handle-typed fork-scope declaration copied from a formal, with the
// parent overwriting the source before either child runs. Each child must see the
// handle its own spawn captured.
//
// The label is the part an implementation misses silently: `fork : guard` carries its
// children as the body's top-level statements exactly as a bare fork does, so keying
// the split on blockKind (is_fork_block) is what keeps both on one path. Verilator
// 5.050 agrees with every line below.
TEST_CASE("fork: a class-handle fork-scope declaration captures the handle at the spawn") {
    const std::string out = run_capture(R"(
        class ph_t;
          int id;
          function new(int i); id = i; endfunction
        endclass
        module t;
          ph_t src;
          task automatic plain(ph_t p);
            fork
              automatic ph_t phase = p;
              begin #1 $display("plain id=%0d", phase.id); end
            join_none
          endtask
          task automatic labelled(ph_t p);
            fork : guard
              automatic ph_t phase = p;
              begin #2 $display("labelled id=%0d", phase.id); end
            join_none
          endtask
          initial begin
            src = new(7);
            plain(src);
            src = new(8);
            labelled(src);
            src = new(99);
            $display("parent overwrote src to %0d", src.id);
            #5 $display("|");
          end
        endmodule
    )");
    CHECK(out ==
          "parent overwrote src to 99\n"
          "plain id=7\n"
          "labelled id=8\n"
          "|\n");
}

// Everything a fork-scope initializer is allowed to read, in one fork. The last two
// are the clause's own carve-out:
//
//   "Within a fork-join_any or fork-join_none block, it shall be illegal to refer to
//    formal arguments passed by reference other than in the initialization value
//    expressions of variables declared in a block_item_declaration of the fork"
//
// so an `output` / `ref` formal is legal HERE and nowhere else in a detaching fork.
// It is implementable for the same reason it is legal: the initializer is evaluated in
// the PARENT at the fork, so no child-side access to the formal exists and the
// copy-out that a captured formal would lose is never in question. A child BODY
// using an output formal is boxed and copied back (the #74 cases below); one using a
// ref formal is still refused.
// Verilator 5.050 agrees with both lines.
TEST_CASE("fork: a fork-scope initializer reads signals, locals, formals, ref formals and this") {
    const std::string out = run_capture(R"(
        module t;
          int sig = 5;
          class C;
            int p = 3;
            task automatic go();
              fork
                automatic int fromthis = p;
                begin #4 $display("this p=%0d", fromthis); end
              join_none
            endtask
          endclass
          task automatic srcs(int inarg, output int o, ref int r);
            int loc = 20;
            o = 30;
            fork
              automatic int a = sig;
              automatic int b = loc;
              automatic int c = inarg;
              automatic int d = o;
              automatic int e = r;
              begin #3 $display("a=%0d b=%0d c=%0d d=%0d e=%0d", a, b, c, d, e); end
            join_none
          endtask
          C  cc;
          int oo, rr;
          initial begin
            cc = new();
            cc.go();
            rr = 40;
            srcs(10, oo, rr);
            sig = 0; rr = 0;
            #9 $display("|");
          end
        endmodule
    )");
    CHECK(out ==
          "a=5 b=20 c=10 d=30 e=40\n"
          "this p=3\n"
          "|\n");
}

// "Before any processes are spawned", made observable with a side effect. The
// initializer is a function call, so the count says both how many times it ran and
// when: three fork executions produce exactly three calls, and the parent already sees
// all three before any child body has run.
TEST_CASE("fork: a fork-scope initializer runs once per fork execution, in the parent") {
    const std::string out = run_capture(R"(
        module t;
          int calls = 0;
          function automatic int bump();
            calls++;
            return calls;
          endfunction
          task automatic go();
            for (int i = 0; i < 3; i++)
              fork
                automatic int seq = bump();
                begin #(seq) $display("child seq=%0d", seq); end
              join_none
            $display("parent after 3 forks: calls=%0d", calls);
          endtask
          initial begin
            go();
            #9 $display("|");
          end
        endmodule
    )");
    CHECK(out ==
          "parent after 3 forks: calls=3\n"
          "child seq=1\n"
          "child seq=2\n"
          "child seq=3\n"
          "|\n");
}

// One variable per ENTRY, shared by every child of that entry -- not a per-child copy.
// A write by one child is visible to the next, in both directions, which is what makes
// the box a variable rather than a value passed at the spawn.
//
// Second half: several declarations in one fork, a later initializer reading an earlier
// one. Declaration order decides it, per the clause's "whenever execution enters their
// scope": each box is registered and filled before the next declaration is reached, so
// `b = a + 1` reads the `a` just written.
TEST_CASE("fork: one shared variable per fork entry, and declarations initialize in order") {
    const std::string out = run_capture(R"(
        module t;
          task automatic sharing();
            fork
              automatic int s = 1;
              begin #1 s = 42; end
              begin #2 $display("sibling sees s=%0d", s); end
              begin #3 s = s + 1; end
              begin #4 $display("finally s=%0d", s); end
            join_none
          endtask
          task automatic multi(int j);
            fork
              automatic int a = j;
              automatic int b = a + 1;
              automatic int c = a + b;
              begin #5 $display("a=%0d b=%0d c=%0d", a, b, c); end
            join_none
          endtask
          initial begin
            sharing();
            multi(5);
            #9 $display("|");
          end
        endmodule
    )");
    CHECK(out ==
          "sibling sees s=42\n"
          "finally s=43\n"
          "a=5 b=6 c=11\n"
          "|\n");
}

// All three join kinds carry a fork-scope declaration, and the last case keeps V4's
// lifetime property: `outlive`'s activation has returned by the time its child reads
// `k`, so the box has to outlive the frame that made it. Verilator 5.050 agrees with
// every line, timestamps included.
TEST_CASE("fork: a fork-scope declaration works under join, join_any and join_none") {
    const std::string out = run_capture(R"(
        module t;
          task automatic j_none(int v);
            fork
              automatic int k = v;
              begin #1 $display("join_none k=%0d", k); end
            join_none
            $display("join_none parent returned");
          endtask
          task automatic j_any(int v);
            fork
              automatic int k = v;
              begin #2 $display("join_any first k=%0d", k); end
              begin #6 $display("join_any second k=%0d", k); end
            join_any
            $display("join_any parent resumed at %0t", $time);
          endtask
          task automatic j_all(int v);
            fork
              automatic int k = v;
              begin #1 $display("join a k=%0d", k); end
              begin #2 $display("join b k=%0d", k); end
            join
            $display("join parent resumed at %0t", $time);
          endtask
          task automatic outlive(int v);
            fork
              automatic int k = v;
              begin #3 $display("outlive k=%0d", k); end
            join_none
          endtask
          initial begin
            j_none(11);
            #5 j_any(22);
            #10 j_all(33);
            #5 outlive(44);
            $display("outlive caller returned at %0t", $time);
            #10 $display("|");
          end
        endmodule
    )");
    CHECK(out ==
          "join_none parent returned\n"
          "join_none k=11\n"
          "join_any first k=22\n"
          "join_any parent resumed at 7\n"
          "join_any second k=22\n"
          "join a k=33\n"
          "join b k=33\n"
          "join parent resumed at 19\n"
          "outlive caller returned at 24\n"
          "outlive k=44\n"
          "|\n");
}

// LRM 6.21 settles what 9.3.2 leaves to the other lifetime. `static` is precisely the
// modifier that opts OUT of per-entry initialization -- the keyword "shall be required
// when an initialization value is specified as part of a static variable's declaration
// to indicate the user's intent of executing that initialization only once at the
// beginning of simulation" -- so 9.3.2's "whenever execution enters their scope" is the
// rule `automatic` selects, and its "before any processes are spawned" is a rule about
// WHERE, satisfied for either lifetime by lowering in the parent at the fork.
//
// This first case engages neither reading: it has no initializer at all. What it does
// exercise is that a NAMED fork block is a hierarchical scope, so its own declaration
// stays reachable as `a.c.x` from another process. iverilog 13 and Verilator 5.050 both
// print `PASSED x=1`.
TEST_CASE("fork: a named fork's own declaration is reachable by hierarchical name") {
    const std::string out = run_capture(R"(
        module a;
          initial fork : c
            reg x;
          join
          initial begin a.c.x = 1'b1; $display("PASSED x=%b", a.c.x); end
        endmodule
    )");
    CHECK(out == "PASSED x=1\n");
}

// Once, before time zero -- NOT on every entry to the fork's scope. The fork sits in a
// loop and its child mutates the variable, so a per-entry re-initialization would print
// 101 and 201 three times instead of counting up. Both spellings are covered: `int n`
// in a module-scope fork, which is implicitly static (LRM 6.21), and the explicit
// `static` keyword inside a task. iverilog 13 and Verilator 5.050 agree line for line.
TEST_CASE("fork: a fork's static declaration initializes once, not on every entry") {
    const std::string out = run_capture(R"(
        module t;
          task go(int i);
            fork
              static int m = 200;
              begin m++; $display("task i=%0d m=%0d", i, m); end
            join
          endtask
          initial begin
            for (int i = 0; i < 3; i++)
              fork
                int n = 100;
                begin n++; $display("proc i=%0d n=%0d", i, n); end
              join
            for (int i = 0; i < 3; i++) go(i);
          end
        endmodule
    )");
    CHECK(out ==
          "proc i=0 n=101\n"
          "proc i=1 n=102\n"
          "proc i=2 n=103\n"
          "task i=0 m=201\n"
          "task i=1 m=202\n"
          "task i=2 m=203\n");
}

// The two lifetimes in ONE fork, so the distinction cannot be conflated again. Under
// `join` the loop makes it plain: `st` is one variable that survives every entry
// (101, 102, 103) while `au` is remade on each (101, 101, 101). Under `join_none` it is
// an aliasing question instead -- all three entries' children share the one `hits`, and
// each has its own `mine` -- and it is also what shows the static needs no capture box
// to outlive the activation that declared it. Verilator 5.050 agrees on all three; the
// `automatic` half is not compilable by iverilog 13 at all.
TEST_CASE("fork: a static and an automatic declaration in one fork keep their own lifetimes") {
    const std::string out = run_capture(R"(
        module t;
          task automatic in_task(int i);
            fork
              static    int st = 100;
              automatic int au = 100;
              begin st++; au++; $display("task i=%0d st=%0d au=%0d", i, st, au); end
            join
          endtask
          task automatic later(int j);
            fork
              static    int hits = 0;
              automatic int mine = j * 10;
              begin #j hits++; #5 $display("j=%0d mine=%0d hits=%0d", j, mine, hits); end
            join_none
          endtask
          initial begin
            for (int i = 0; i < 3; i++)
              fork
                static    int st = 100;
                automatic int au = 100;
                begin st++; au++; $display("proc i=%0d st=%0d au=%0d", i, st, au); end
              join
            for (int i = 0; i < 3; i++) in_task(i);
            later(1); later(2); later(3);
            #12 $display("|");
          end
        endmodule
    )");
    CHECK(out ==
          "proc i=0 st=101 au=101\n"
          "proc i=1 st=102 au=101\n"
          "proc i=2 st=103 au=101\n"
          "task i=0 st=101 au=101\n"
          "task i=1 st=102 au=101\n"
          "task i=2 st=103 au=101\n"
          "j=1 mine=10 hits=3\n"
          "j=2 mine=20 hits=3\n"
          "j=3 mine=30 hits=3\n"
          "|\n");
}

// A fork child using an `output` / `inout` formal or the return variable shares the
// activation's one variable (LRM 6.21), and the call's copy-out (LRM 13.5) passes what it holds
// at the return; a detached child's later write is lost. The designs run side by side, one
// `initial` each, so the times are the oracle's (#74, EXPECTED.md t01-t09; LRM 9.3.2, 13.5,
// 6.21, 13.4.1, 13.4.4, 9.6.2). Lines are compared as a sorted set: each carries its time.
// Not pinned (left open by the oracle): a child's view of the return variable after
// `return expr;`; the actuals of a disabled task (9.6.2), whose output is not printed.
TEST_CASE("fork: a child shares the output/inout formals and return variable of its subroutine") {
    const std::string out = run_capture(R"(
        module t;
          int a1;
          int a2;
          int a3;
          int a4;
          int a5;
          int a6;
          int a7;
          int x;
          int y;
          int c_a;
          int c_b;
          int c_d;
          // written by a join child before the return (output, inout)
          task automatic tj(output int o);
            o = 0;
            fork
              #1 o = 11;
            join
          endtask
          task automatic ib(inout int io);
            fork
              #1 io = io + 5;
            join
          endtask
          // a join_none child writes after the return: lost; reads see the formal, not the actual
          task automatic ln(output int o);
            o = 1;
            fork
              #5 begin
                o = 99;
                $display("join_none child wrote t=%0d", $time);
              end
            join_none
          endtask
          task automatic rd(output int o);
            o = 7;
            fork
              #2 $display("child t=%0d o=%0d", $time, o);
            join_none
          endtask
          task automatic ri(inout int io);
            fork
              #2 $display("join_none child t=%0d io=%0d", $time, io);
            join_none
          endtask
          // every way out of the task
          task automatic er(input bit early, output int o);
            o = 1;
            fork
              #1 o = 2;
            join
            if (early) return;
            o = 3;
          endtask
          task automatic el(output int o);
            o = 1;
            fork
              #5 begin
                o = 99;
                $display("late child wrote t=%0d", $time);
              end
            join_none
            return;
          endtask
          task automatic eb(output int o);
            o = 0;
            fork
              #1 o = 4;
            join_none
            begin : blk
              o = 1;
              disable blk;
              o = 2;
            end
            #3;
          endtask
          task automatic ed(output int o);
            o = 0;
            fork
              #5 $display("child of disabled task ran t=%0d", $time);
            join_none
            disable ed;
          endtask
          task automatic rec(input int n, output int o);
            int sub;
            o = n * 10;
            fork
              #(10 * n) $display("child n=%0d t=%0d o=%0d", n, $time, o);
            join_none
            if (n > 1) rec(n - 1, sub);
            fork
              #1 o += n;
            join
          endtask
          class C;
            int m;
            task automatic get(output int o);
              o = 1;
              fork
                #1 o = 2;
              join
            endtask
            task automatic getn(output int o);
              o = 5;
              fork
                #4 begin
                  o = 66;
                  m = o;
                  $display("late child wrote t=%0d", $time);
                end
              join_none
            endtask
            function void fget(output int o);
              o = 10;
              fork
                #1 begin
                  $display("fn child t=%0d o=%0d", $time, o);
                  o = 77;
                end
              join_none
            endfunction
          endclass
          // the function's return variable
          function automatic int f();
            f = 5;
            fork
              #1 $display("child1 t=%0d f=%0d", $time, f);
            join_none
            f = 6;
          endfunction
          function automatic int g();
            g = 1;
            fork
              begin
                #2;
                g = g + 100;
                $display("child2 t=%0d g=%0d", $time, g);
              end
            join_none
            g = 2;
          endfunction
          initial begin
            tj(a1);
            $display("join      t=%0d a=%0d", $time, a1);
          end
          initial begin
            ln(a2);
            $display("ret1 t=%0d a=%0d", $time, a2);
            #10;
            $display("late1 t=%0d a=%0d", $time, a2);
          end
          initial begin
            rd(a3);
            $display("ret t=%0d a=%0d", $time, a3);
            a3 = 100;
            #5;
            $display("end t=%0d a=%0d", $time, a3);
          end
          initial begin
            a4 = 40;
            ri(a4);
            a4 = 41;
            $display("ret2 t=%0d a=%0d", $time, a4);
            #5;
            $display("end t=%0d a=%0d", $time, a4);
          end
          initial begin
            a5 = 40;
            ib(a5);
            $display("ret1 t=%0d a=%0d", $time, a5);
          end
          initial begin
            er(1, a6);
            $display("tr early t=%0d a=%0d", $time, a6);
            er(0, a6);
            $display("tr late  t=%0d a=%0d", $time, a6);
            el(a6);
            $display("tl       t=%0d a=%0d", $time, a6);
            #10;
            $display("tl late  t=%0d a=%0d", $time, a6);
            eb(a6);
            $display("tb       t=%0d a=%0d", $time, a6);
            ed(a6);
            $display("td returned t=%0d", $time);
            #10;
            $display("end t=%0d", $time);
          end
          initial begin
            rec(3, a7);
            $display("ret t=%0d a=%0d", $time, a7);
            a7 = 0;
            #40;
            $display("end t=%0d a=%0d", $time, a7);
          end
          initial begin
            C c;
            c = new;
            c.get(c_a);
            $display("get  t=%0d a=%0d", $time, c_a);
            c.getn(c_b);
            $display("getn t=%0d b=%0d", $time, c_b);
            c.fget(c_d);
            $display("fget t=%0d d=%0d", $time, c_d);
            #10;
            $display("end  t=%0d a=%0d b=%0d d=%0d m=%0d", $time, c_a, c_b, c_d, c.m);
          end
          initial begin
            x = f();
            $display("x t=%0d x=%0d", $time, x);
            y = g();
            $display("y t=%0d y=%0d", $time, y);
            #10;
            $display("end t=%0d x=%0d y=%0d", $time, x, y);
          end
        endmodule
    )");
    check_sorted_lines(out,
                       { "join      t=1 a=11",
                         "ret1 t=0 a=1",
                         "join_none child wrote t=5",
                         "late1 t=10 a=1",
                         "ret t=0 a=7",
                         "child t=2 o=7",
                         "end t=5 a=100",
                         "ret2 t=0 a=41",
                         "join_none child t=2 io=40",
                         "end t=5 a=41",
                         "ret1 t=1 a=45",
                         "tr early t=1 a=2",
                         "tr late  t=2 a=3",
                         "tl       t=2 a=1",
                         "late child wrote t=7",
                         "tl late  t=12 a=1",
                         "tb       t=15 a=4",
                         "td returned t=15",
                         "end t=25",
                         "ret t=3 a=33",
                         "child n=1 t=10 o=11",
                         "child n=2 t=20 o=22",
                         "child n=3 t=30 o=33",
                         "end t=43 a=0",
                         "get  t=1 a=2",
                         "getn t=1 b=5",
                         "fget t=1 d=10",
                         "fn child t=2 o=10",
                         "late child wrote t=5",
                         "end  t=11 a=2 b=5 d=10 m=66",
                         "x t=0 x=6",
                         "y t=0 y=2",
                         "child1 t=1 f=6",
                         "child2 t=2 g=102",
                         "end t=10 x=6 y=2" });
}

// The box copies are type-aware (oracle t12, t13 of #74; LRM 13.5, 13.5.1, 6.21, 9.3.2): output
// containers, aggregates and strings written by a child before the return reach the actual and
// after it are lost; input formals and an inout's copied-in value are what the child sees.
// I0 is the initial value init_vals sets.
TEST_CASE("fork: output, inout and input formals of container, aggregate and string type") {
    constexpr std::string_view src = R"(
        package tp;
          typedef int q_t[$];
          typedef int d_t[];
          typedef int f_t[3];
          typedef int a_t[string];
          typedef struct {
            int a;
            int b;
          } s_t;
          function string line(q_t q, d_t d, f_t f, a_t a, s_t s, string str);
            string r;
            r = $sformatf("q=%0d:", q.size());
            foreach (q[i]) r = {r, $sformatf("%0d,", q[i])};
            r = {r, $sformatf(" d=%0d:", d.size())};
            foreach (d[i]) r = {r, $sformatf("%0d,", d[i])};
            r = {r, " f="};
            foreach (f[i]) r = {r, $sformatf("%0d,", f[i])};
            r = {r, $sformatf(" a=%0d:", a.size())};
            foreach (a[k]) r = {r, $sformatf("%s=%0d,", k, a[k])};
            r = {r, $sformatf(" s=%0d/%0d str=%s", s.a, s.b, str)};
            return r;
          endfunction
        endpackage
        module t12;
          import tp::*;
          q_t qv;
          d_t dv;
          f_t fv;
          a_t av;
          s_t sv;
          string strv;
          function void init_vals();
            qv = {1, 2};
            dv = new[2];
            dv[0] = 10;
            dv[1] = 11;
            fv = '{1, 2, 3};
            av.delete();
            av["x"] = 5;
            sv.a = 1;
            sv.b = 2;
            strv = "hi";
          endfunction
          task automatic wb_out(output q_t q, output d_t d, output f_t f, output a_t a, output s_t s, output string str);
            q = {1, 2};
            d = new[2];
            d[0] = 10;
            d[1] = 11;
            f = '{1, 2, 3};
            a.delete();
            a["x"] = 5;
            s.a = 1;
            s.b = 2;
            str = "hi";
            fork
              begin
                q.push_back(3);
                d = new[3](d);
                d[2] = 12;
                f[1] = 20;
                a["y"] = 6;
                s.b = 9;
                str = {str, "!"};
                #1;
              end
            join
          endtask
          task automatic wb_io(inout q_t q, inout d_t d, inout f_t f, inout a_t a, inout s_t s, inout string str);
            fork
              begin
                q.push_back(q[0] + q[1]);
                d = new[3](d);
                d[2] = d[0] + d[1];
                f[1] = f[0] + f[2];
                a["y"] = a["x"] + 1;
                s.b = s.a + s.b;
                str = {str, "!"};
                #1;
              end
            join
          endtask
          task automatic wa_out(output q_t q, output d_t d, output f_t f, output a_t a, output s_t s, output string str);
            q = {1, 2};
            d = new[2];
            d[0] = 10;
            d[1] = 11;
            f = '{1, 2, 3};
            a.delete();
            a["x"] = 5;
            s.a = 1;
            s.b = 2;
            str = "hi";
            fork
              begin
                #5;
                q.push_back(3);
                d = new[3](d);
                d[2] = 12;
                f[1] = 20;
                a["y"] = 6;
                s.b = 9;
                str = {str, "!"};
                $display("child out t=%0d %s", $time, line(q, d, f, a, s, str));
              end
            join_none
          endtask
          initial begin
            wb_out(qv, dv, fv, av, sv, strv);
            $display("wb_out t=%0d %s", $time, line(qv, dv, fv, av, sv, strv));
            init_vals();
            wb_io(qv, dv, fv, av, sv, strv);
            $display("wb_io t=%0d %s", $time, line(qv, dv, fv, av, sv, strv));
            wa_out(qv, dv, fv, av, sv, strv);
            $display("wa_out ret t=%0d %s", $time, line(qv, dv, fv, av, sv, strv));
            #10;
            $display("wa_out late t=%0d %s", $time, line(qv, dv, fv, av, sv, strv));
          end
        endmodule
        module t13;
          import tp::*;
          q_t qv;
          d_t dv;
          f_t fv;
          a_t av;
          s_t sv;
          string strv;
          function void init_vals();
            qv = {1, 2};
            dv = new[2];
            dv[0] = 10;
            dv[1] = 11;
            fv = '{1, 2, 3};
            av.delete();
            av["x"] = 5;
            sv.a = 1;
            sv.b = 2;
            strv = "hi";
          endfunction
          task automatic inp(input q_t q, input d_t d, input f_t f, input a_t a, input s_t s, input string str);
            fork
              begin
                #2;
                $display("child inp t=%0d %s", $time, line(q, d, f, a, s, str));
              end
            join_none
            q.push_back(99);
            d = new[1];
            d[0] = -1;
            f[0] = -1;
            a["z"] = 7;
            s.a = -1;
            str = "changed";
          endtask
          task automatic ioj(inout q_t q, inout d_t d, inout f_t f, inout a_t a, inout s_t s, inout string str);
            fork
              begin
                #1;
                $display("child ioj t=%0d %s", $time, line(q, d, f, a, s, str));
              end
            join
          endtask
          task automatic ion(inout q_t q, inout d_t d, inout f_t f, inout a_t a, inout s_t s, inout string str);
            fork
              begin
                #2;
                $display("child ion t=%0d %s", $time, line(q, d, f, a, s, str));
              end
            join_none
          endtask
          initial begin
            init_vals();
            inp(qv, dv, fv, av, sv, strv);
            $display("inp actual t=%0d %s", $time, line(qv, dv, fv, av, sv, strv));
            #5;
            init_vals();
            ioj(qv, dv, fv, av, sv, strv);
            $display("ioj ret t=%0d %s", $time, line(qv, dv, fv, av, sv, strv));
            ion(qv, dv, fv, av, sv, strv);
            qv.push_back(77);
            dv = new[1];
            dv[0] = -5;
            fv[0] = -5;
            av.delete();
            sv.a = -5;
            strv = "caller";
            $display("ion actual t=%0d %s", $time, line(qv, dv, fv, av, sv, strv));
            #5;
            $display("end t=%0d", $time);
          end
        endmodule
    )";
    const std::string i0 = "q=2:1,2, d=2:10,11, f=1,2,3, a=1:x=5, s=1/2 str=hi";
    check_sorted_lines(run_capture(src),
                       { "wb_out t=1 q=3:1,2,3, d=3:10,11,12, f=1,20,3, a=2:x=5,y=6, s=1/9 str=hi!",
                         "wb_io t=2 q=3:1,2,3, d=3:10,11,21, f=1,4,3, a=2:x=5,y=6, s=1/3 str=hi!",
                         "wa_out ret t=2 " + i0,
                         "child out t=7 q=3:1,2,3, d=3:10,11,12, f=1,20,3, a=2:x=5,y=6, s=1/9 str=hi!",
                         "wa_out late t=12 " + i0,
                         "inp actual t=0 " + i0,
                         "child inp t=2 q=3:1,2,99, d=1:-1, f=-1,2,3, a=2:x=5,z=7, s=-1/2 str=changed",
                         "child ioj t=6 " + i0,
                         "ioj ret t=6 " + i0,
                         "ion actual t=6 q=3:1,2,77, d=1:-5, f=-5,2,3, a=0: s=-5/2 str=caller",
                         "child ion t=8 " + i0,
                         "end t=11" });
}

// TODO(#141): a ref formal aliases the actual, so it needs a by-reference capture.
TEST_CASE("fork: a child body using a ref formal is rejected") {
    check_rejected(R"(
        module t;
          int x;
          task automatic tk(ref static int r);
            fork
              #1 r = 5;
            join_none
          endtask
          initial tk(x);
        endmodule
    )",
                   "the enclosing subroutine's ref argument 'r' is not supported");
}

// LRM 13.4.4 second paragraph: the calling thread must be created by an initial or
// always procedure, and an implementation "shall issue an error either at compile
// time or run time" otherwise. Each of these accepted the spawn silently before the
// check landed; the `final` one also leaked the record and the child frame.
TEST_CASE("fork: a spawning function called from a non-procedural context is rejected") {
    const auto spawner = R"(
          int n = 0;
          function int spawn;
            fork
              #1 n = n + 1;
            join_none
            return 1;
          endfunction
    )";

    const auto illegal = [&](const std::string& body, std::string_view needle) {
        clotho::test::check_error(
          lower_text("module t;" + std::string(spawner) + body + "\nendmodule"), ErrorReason::Illegal, needle);
    };
    illegal("int y = spawn();", "called from a static variable initializer");
    illegal("logic [31:0] z; assign z = spawn();", "called from a continuous assignment");
    illegal("final begin void'(spawn()); end", "called from a `final` block");
    illegal("initial $strobe(\"y=%0d\", spawn());", "called from a $strobe / $monitor body");
}

// C called from an initial procedure carries that thread into an export (LRM 13.4.4,
// 35.2.1), so refusing a forking export is a gap. TODO(#336)
TEST_CASE("fork: a forking function exported through DPI is unsupported") {
    const LowerResult r = lower_text(R"(
        module t;
          int n = 0;
          function int spawn;
            fork
              #1 n = n + 1;
            join_none
            return 1;
          endfunction
          export "DPI-C" function spawn;
        endmodule
    )");
    clotho::test::check_error(r, ErrorReason::Unsupported, "DPI");
}

// -- One instance of an automatic per entry to its scope (LRM 6.21) -------------
//
// "Variables declared in an automatic task, function, or block ... default to the
// lifetime of the call or block, and are initialized on each entry to the call or
// block", and "the lifetime of a scope enclosing any fork-join block includes the
// lifetime of the fork-join block". So a block entered again while the children it
// forked last time still run has two instances of its automatics alive, and each
// child keeps the one of the entry that forked it.
//
// iverilog 13 cannot oracle it: it refuses `automatic` in a static block and its vvp
// aborts on a detached child of an automatic task. Verilator 5.052 --timing agrees
// with the block-automatic and child-automatic cases below; it copies a bare loop
// variable at the fork, the deviation the loop-variable tests above already decline.

// The idiom the rule exists for. One variable for the activation, or one signal for
// the process, made every child print the last value: 2 2 2.
TEST_CASE("fork: each entry to a block gives its join_none child its own automatic") {
    const std::string out = run_capture(R"(
        module t;
          task automatic go;
            for (int i = 0; i < 3; i++) begin
              automatic int id = i;
              fork #(2 * id + 2) $write("t%0d ", id); join_none
            end
          endtask
          function automatic void spawn;
            for (int i = 0; i < 3; i++) begin
              automatic int id = i;
              fork #(id + 7) $write("f%0d ", id); join_none
            end
          endfunction
          initial begin
            for (int i = 0; i < 3; i++) begin
              automatic int id = i;
              fork #(2 * id + 1) $write("p%0d ", id); join_none
            end
            go();
            spawn();
            #10 $display("|");
          end
        endmodule
    )");
    CHECK(out == "p0 t0 p1 t1 p2 t2 f0 f1 f2 |\n");
}

// Within one entry the block and its child still share the one variable: what the
// child writes the block reads, and the next entry starts from its own initializer.
TEST_CASE("fork: a block and the child it forked share the automatic of that entry") {
    const std::string out = run_capture(R"(
        module t;
          initial begin
            for (int i = 0; i < 2; i++) begin
              automatic int acc = 10 * i;
              fork #1 acc += 1; join_none
              #2 $write("%0d ", acc);
            end
            $display("|");
          end
        endmodule
    )");
    CHECK(out == "1 11 |\n");
}

// A `for` loop's own variable is an automatic of the loop (LRM 12.7.1), one per
// execution of the loop statement. The first loop's children print at 3 and 4,
// while the second loop is running: they read the first loop's variable, which
// ended at 2, where one shared variable would have shown them the second loop's 0
// or 1.
TEST_CASE("fork: a loop executed again has a new loop variable") {
    const std::string body = R"(
            repeat (2) begin
              for (int i = 0; i < 2; i++) begin
                fork #3 $write("%0d@%0t ", i, $time); join_none
                #1;
              end
            end
            #5 $display("|");
    )";
    SUBCASE("in a process") {
        CHECK(run_capture("module t; initial begin " + body + " end endmodule") == "2@3 2@4 2@5 2@6 |\n");
    }
    SUBCASE("in a task") {
        CHECK(run_capture("module t; task automatic go; " + body + " endtask initial go(); endmodule") ==
              "2@3 2@4 2@5 2@6 |\n");
    }
}

// A `foreach` loop variable is captured like any other automatic; in a task it was
// refused. Each child reads it one time unit into its own iteration, which lasts two.
TEST_CASE("fork: a join_none child reads the foreach loop variable") {
    const std::string body = R"(
            foreach (a[i]) begin
              fork #1 $write("%0d ", i); join_none
              #2;
            end
            $display("|");
    )";
    SUBCASE("in a process") {
        CHECK(run_capture("module t; int a[3]; initial begin " + body + " end endmodule") == "0 1 2 |\n");
    }
    SUBCASE("in a task") {
        CHECK(run_capture("module t; int a[3]; task automatic go; " + body + " endtask initial go(); endmodule") ==
              "0 1 2 |\n");
    }
}

// A variable a pattern binds (LRM 12.6) is an automatic of the statement that
// matches, one per match.
TEST_CASE("fork: a join_none child reads the pattern variable of its own match") {
    const std::string out = run_capture(R"(
        module t;
          typedef union tagged { void Invalid; int Valid; } vi_t;
          task automatic go(vi_t u);
            if (u matches tagged Valid .x)
              fork #x $write("t%0d ", x); join_none
          endtask
          initial begin
            vi_t u;
            go(tagged Valid 2);
            go(tagged Valid 4);
            for (int i = 0; i < 2; i++) begin
              u = tagged Valid (2 * i + 1);
              if (u matches tagged Valid .x)
                fork #x $write("p%0d ", x); join_none
            end
            #6 $display("|");
          end
        endmodule
    )");
    CHECK(out == "p1 t2 p3 t4 |\n");
}

// A fork child is a body like any other: an automatic it declares belongs to it, one
// per child, and its own fork children capture it. In a task the first was one
// variable for every child of the activation (3 3 3), and the second was refused.
TEST_CASE("fork: a child's own automatic is the child's, and its children capture it") {
    const std::string out = run_capture(R"(
        module t;
          task automatic go;
            for (int j = 1; j <= 3; j++)
              fork
                automatic int k = j;
                begin
                  automatic int m = 0;
                  m += k;
                  #k $write("m%0d ", m);
                end
              join_none
          endtask
          initial begin
            go();
            fork
              begin
                #4;
                for (int i = 0; i < 2; i++) begin
                  automatic int v = i + 10;
                  fork #(v - 9) $write("v%0d ", v); join_none
                end
              end
            join_none
            #8 $display("|");
          end
        endmodule
    )");
    CHECK(out == "m1 m2 m3 v10 v11 |\n");
}

// A randsequence production is a body too (LRM 18.17): an automatic one of its code
// blocks declares is boxed where it is declared when a fork child there reads it.
TEST_CASE("fork: a child forked in a randsequence code block reads the block's automatic") {
    const std::string out = run_capture(R"(
        module t;
          initial begin
            randsequence (main)
              main : first second;
              first : { automatic int v = 5; fork #1 $write("%0d ", v); join_none };
              second : { automatic int v = 7; fork #2 $write("%0d ", v); join_none };
            endsequence
            #3 $display("|");
          end
        endmodule
    )");
    CHECK(out == "5 7 |\n");
}

// A static subroutine's formals are not yet statically allocated (#175), so a child using an
// output or inout one is refused rather than given per-call storage (LRM 13.3.1).
TEST_CASE("fork: a child body using a static subroutine's output formal is rejected") {
    check_rejected(R"(
        module t;
          int x;
          task tk(output int o);
            fork #1 o = 5; join_none
          endtask
          initial tk(x);
        endmodule
    )",
                   "of a static subroutine is not supported");
}

// A static function's return variable is one variable shared by every call (LRM 13.4.2), which
// a child reads directly: both children see the second call's value.
TEST_CASE("fork: children of two calls of a static function share its return variable") {
    const std::string out = run_capture(R"(
        module t;
          function int f(int v);
            f = v;
            fork #5 $display("child f=%0d", f); join_none
          endfunction
          initial begin
            void'(f(1));
            #1 void'(f(2));
            #10;
          end
        endmodule
    )");
    CHECK(out == "child f=2\nchild f=2\n");
}
