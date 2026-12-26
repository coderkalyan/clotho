#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"

using namespace clotho;
using test::run_capture;

// $strobe / $strobeb / $strobeo / $strobeh per LRM §21.2.2: unlike $display,
// both evaluating the arguments and printing them are deferred to the
// Postponed region of the current time step, just before simulation time
// advances. Expectations are cross-checked against Icarus Verilog 13, which
// (like Clotho) rejects an automatic-lifetime argument at compile time.

// The three time functions are all excluded, in any position. Oracle: Icarus
// Verilog 13.
TEST_CASE("$monitor ignores $stime and $realtime arguments") {
    CHECK(run_capture(R"(
        module m;
          reg [3:0] a = 0;
          initial begin
            $monitor("stime=%0d rt=%0t a=%0d", $stime, $realtime, a);
            #1 a = 1; #2; #1 a = 2;
            #1 $finish;
          end
        endmodule
    )") == "stime=0 rt=0 a=0\nstime=1 rt=1 a=1\nstime=4 rt=4 a=2\n");
}

// With no argument but time, the monitor prints once, when it is armed. Oracle:
// Icarus Verilog 13.
TEST_CASE("$monitor of only $time prints once") {
    CHECK(run_capture(R"(
        module m;
          initial begin
            $monitor("only time %0t", $time);
            #1; #1;
            #1 $finish;
          end
        endmodule
    )") == "only time 0\n");
}

// $fmonitor takes the same change detection as $monitor. Oracle: Icarus Verilog 13.
TEST_CASE("$fmonitor ignores a changing $time argument") {
    CHECK(run_capture(R"(
        module m;
          reg [3:0] a = 0;
          initial begin
            $fmonitor(1, "t=%0t a=%0d", $time, a);
            #1 a = 1;
            #2;
            #1 a = 2;
            #1 $finish;
          end
        endmodule
    )") == "t=0 a=0\nt=1 a=1\nt=4 a=2\n");
}

// LRM 9.7, 21.2. In a design that uses process control the body of a $monitor or $strobe has a
// process of its own, whose saved random state reproduces the body's draw.
TEST_CASE("$monitor and $strobe in a design that uses process control") {
    CHECK(run_capture(R"(
        module m;
          logic q = 0;
          function automatic int again(logic v);
            process p = process::self();
            string s = p.get_randstate();
            int first = int'($urandom);
            p.set_randstate(s);
            return first == int'($urandom);
          endfunction
          initial wait fork;
          initial begin
            $strobe("s %0d", again(q));
            $monitor("m %b %0d", q, again(q));
            #1 q = 1;
            #1 $finish(0);
          end
        endmodule
    )") == "s 1\nm 0 1\nm 1 1\n");
}

// LRM 21.2.3. A $monitor call with no arguments sets up no list, so the active list runs on,
// with or without the empty parentheses.
TEST_CASE("a $monitor without arguments leaves the active list running") {
    CHECK(run_capture(R"(
        module m;
          int a;
          initial begin
            $monitor("a=%0d", a);
            #1 $monitor;
            #1 a = 1;
            #1 $finish(0);
          end
        endmodule
    )") == "a=0\na=1\n");
    CHECK(run_capture(R"(
        module m;
          int a;
          initial begin
            $monitor("a=%0d", a);
            #1 $monitor();
            #1 a = 1;
            #1 $finish(0);
          end
        endmodule
    )") == "a=0\na=1\n");
}

// LRM 21.2.3. The monitor flag is on at the beginning of simulation, and only $monitoron and
// $monitoroff change it. So $monitoroff before any list keeps the list silent until $monitoron,
// which displays it at once.
TEST_CASE("$monitoroff before the first $monitor silences the list until $monitoron") {
    CHECK(run_capture(R"(
        module m;
          int a;
          initial begin
            $monitoroff;
            $monitor("%0t early %0d", $time, a);
            #1 a = 1;
            #1 $monitoron;
            $display("after on");
            #1 $finish(0);
          end
        endmodule
    )") == "2 early 1\nafter on\n");
}

// LRM 21.2.3. A $monitor set up while the flag is off displays nothing until $monitoron, and the
// $monitoron display is the list's first.
TEST_CASE("a $monitor set up while the flag is off displays at $monitoron") {
    CHECK(run_capture(R"(
        module m;
          int a;
          initial begin
            $monitoroff;
            $monitor("%0d: a=%0d", $time, a);
            #10 $monitoron;
            #10 $finish(0);
          end
        endmodule
    )") == "10: a=0\n");
}

// LRM 21.2.3. A call to $monitoron displays the list immediately after it is invoked, whatever the
// values are, and the end-of-step display does not repeat values that the call has displayed.
TEST_CASE("$monitoron displays at once and not again at the end of the step") {
    CHECK(run_capture(R"(
        module top;
          int a = 1;
          initial begin
            $monitor("a=%0d", a);
            #1 $monitoroff;
            #1 $monitoron;
            $display("after");
            #1 $finish(0);
          end
        endmodule
    )") == "a=1\na=1\nafter\n");
}

// LRM 21.2.3. Each call to $monitoron displays, including a call while the flag is already on and a
// call with no list. A change after a display in the same step displays at the end of the step.
TEST_CASE("each $monitoron displays, and a later change in the step displays again") {
    CHECK(run_capture(R"(
        module m;
          int a = 1;
          initial begin
            $monitor("a=%0d", a);
            #1 $monitoron;
            $monitoron;
            #1 $monitoroff;
            #1 $monitoron;
            $display("after");
            a = 2;
            #1 $finish(0);
          end
        endmodule
    )") == "a=1\na=1\na=1\na=1\nafter\na=2\n");
    CHECK(run_capture(R"(
        module m;
          initial begin
            $monitoron;
            $display("no list");
            #1 $finish(0);
          end
        endmodule
    )") == "no list\n");
}

// LRM 21.2.3. $monitoron displays the list's arguments as they are at the call, including a
// function call among them.
TEST_CASE("$monitoron displays a list whose argument calls a function") {
    CHECK(run_capture(R"(
        module m;
          int a;
          function automatic int twice();
            return 2 * a;
          endfunction
          initial begin
            $monitor("twice %0d", twice());
            #1 a = 3;
            #1 $monitoron;
            $display("after");
            #1 $finish(0);
          end
        endmodule
    )") == "twice 0\ntwice 6\ntwice 6\nafter\n");
}

// LRM 21.2.3. $monitoron displays at once from any process, including an always block that is lowered
// without a coroutine of its own.
TEST_CASE("$monitoron in an always block displays at once") {
    CHECK(run_capture(R"(
        module m;
          logic go = 0;
          int a = 1;
          initial $monitor("a=%0d", a);
          always @(go) $monitoron;
          initial begin
            #1 go = 1;
            #1 $finish(0);
          end
        endmodule
    )") == "a=1\na=1\n");
}
