#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "Capture.h"
#include "Lower.h"
#include "PosixIo.h"
#include "Refusal.h"
#include "Subprocess.h"

using namespace clotho;
using test::check_rejected;
using test::run_capture;

namespace {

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

// fork … join inside a TASK body (LRM 9.3.2 with 13.4.2). slang itself rejects
// `join` / `join_any` inside a function, so a task is the only subroutine that can
// reach the lowering. Values cross-checked against Icarus Verilog 13.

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
TEST_CASE("fork: a function certain to fork, called from a non-procedural context, is rejected") {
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

// LRM 13.4.4: the error is at compile time or run time. It is given at compile time only
// where the statement is certain to be reached, so each of these runs: the clause restricts
// what is called, and nothing here schedules.
TEST_CASE("fork: a call that only might schedule, and does not, runs") {
    const std::string out = run_capture(R"(
        module t;
          int n = 0, a = 1;
          bit on = 0, clk = 0;
          function automatic void early();
            if (!on) return;
            n <= 1;
          endfunction
          class C;
            function new();
              if (!on) return;
              n <= 2;
            endfunction
          endclass
          function automatic void stop_if_bad();
            if (a != 1) $fatal(1, "bad");
          endfunction
          function automatic int guarded(int v);
            stop_if_bad();
            if (v > 1) n <= v;
            return v;
          endfunction
          function automatic int store(int v);
            n <= v;
            return v;
          endfunction
          function automatic bit might_fork();
            if (on) fork n = 3; join_none
            return 1;
          endfunction
          C c = new;
          wire [31:0] y = guarded(a);
          wire [31:0] z = 1'b0 ? store(a) : 5;
          covergroup cg @(posedge clk);
            coverpoint might_fork();
          endgroup
          cg cov = new;
          initial if (on) $strobe("%0d", store(a));
          always @(posedge clk) if (on) $strobe("%0d", store(a));
          initial begin #1 clk = 1; #1 $display("y=%0d z=%0d n=%0d", y, z, n); end
          final early();
        endmodule
    )");
    CHECK(out == "y=1 z=5 n=0\n");
}

// The net an event control over `g(x)` waits on is evaluated inside the write of `x`, here
// one that a `final` block's call makes. `g` is not called by that thread.
TEST_CASE("fork: an event control's function is not called by the thread that wrote its operand") {
    const std::string out = run_capture(R"(
        module t;
          bit err = 0;
          int x = 0, a = 0;
          function automatic int g(int v);
            if (v > 0) err <= 0;
            return v;
          endfunction
          function automatic int f(int v);
            x = v;
            if (v == 99) return g(v);
            return v;
          endfunction
          wire [31:0] y = f(a);
          initial forever begin @(g(x)); $display("woke x=%0d", x); end
          initial begin #1 a = 3; #1 $display("y=%0d err=%0d", y, err); end
        endmodule
    )");
    CHECK(out == "woke x=3\ny=3 err=0\n");
}

TEST_CASE("fork: a scheduling statement reached from a forbidden thread stops the run") {
    const auto run = clotho::test::run_design_captured(R"(module t;
  int n = 0, a = 0;
  function automatic int f(int v);
    if (v == 2) n <= v;
    return v;
  endfunction
  wire [31:0] y = f(a);
  initial begin #1 a = 1; #1 $display("a=%0d n=%0d", a, n); a = 2; #1 $display("not reached"); end
endmodule
)");
    CHECK(clotho::test::design_exit_code(run) != 0);
    CHECK(run.out == "a=1 n=0\n");
    CHECK_MESSAGE(run.err.find("reached in a function called from a continuous assignment") != std::string::npos,
                  run.err);
    CHECK_MESSAGE(run.err.find(":4:") != std::string::npos, run.err);
    CHECK_MESSAGE(run.err.find("at 2 s") != std::string::npos, run.err);
}

TEST_CASE("fork: a certain nonblocking assignment or trigger from a continuous assignment is rejected") {
    for (const char* statement : { "n <= v;", "->> e;" }) {
        CAPTURE(statement);
        clotho::test::check_error(lower_text("module t; int n; event e; function automatic int f(int v); " +
                                             std::string(statement) +
                                             " return v; endfunction wire [31:0] y = f(1); endmodule"),
                                  ErrorReason::Illegal,
                                  "called from a continuous assignment");
    }
}

// LRM 9.2.3: a final block holds only what a function may, so a nonblocking assignment or a
// trigger written in it is refused as one in a function called from it is: at compile time at
// its statement when certain, else at run time.
TEST_CASE("fork: a nonblocking assignment or trigger in a final block is judged like one in a function") {
    for (const char* statement : { "c <= 1;", "->> e;" }) {
        CAPTURE(statement);
        const LowerResult direct =
          lower_text("module t; int c; event e; final begin " + std::string(statement) + " end endmodule");
        const Diagnostic& d = clotho::test::check_error(direct, ErrorReason::Illegal, "is in a `final` block");
        CHECK(d.rendered.find("source:1:") != std::string::npos);
    }
    const LowerResult via_function =
      lower_text("module t; int c; function automatic void g(); c <= 1; endfunction final g(); endmodule");
    clotho::test::check_error(via_function, ErrorReason::Illegal, "is called from a `final` block");
}

TEST_CASE("fork: a final block's nonblocking assignment that is not reached runs") {
    const std::string out = run_capture(R"(
        module t;
          int c = 0;
          final begin if (c) c <= 1; $display("final c=%0d", c); end
        endmodule
    )");
    CHECK(out == "final c=0\n");
}

TEST_CASE("fork: a final block's nonblocking assignment reached at run time stops the run") {
    const auto run = clotho::test::run_design_captured(R"(module t;
  int c = 0;
  final begin if (c == 0) c <= 1; $display("not reached"); end
endmodule
)");
    CHECK(clotho::test::design_exit_code(run) != 0);
    CHECK(run.out.empty());
    CHECK(run.err.find("reached in a function called from a `final` block") != std::string::npos);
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

// The process that forks initializes a `fork` block's variables before it spawns a child
// (LRM 9.3.2), so an `@*` reads what their initializers read (9.4.2.2).
TEST_CASE("fork: a block item initializer is in the sensitivity of @*") {
    const std::string out = test::run_capture(R"(
        module m;
            int b = 0, y;
            always @* begin
                fork
                    automatic int t = b;
                    y = t;
                join
            end
            initial begin
                #1 b = 3;
                #1 $display("%0d", y);
            end
        endmodule
    )");
    CHECK(out == "3\n");
}
