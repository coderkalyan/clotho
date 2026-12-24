#include <doctest/doctest.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

// An input or output port the child definition allows to be bound has no storage
// of its own; the parent's signal, or a parent-owned temporary, is the storage
// (docs/design/modular-compilation.md, "The boundary"). Copy aliases then reach
// through such ports. These cases pin what a design observes across port
// connections of every kind. The expected outputs follow the LRM clauses each case
// cites and are cross-checked against iverilog 13 except where noted.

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

} // namespace

TEST_CASE("port alias: passthrough children chained between siblings and through a wrapper") {
    // LRM 23.3.3, 23.3.3.2: `assign o = i;` children feed one another, and one
    // passthrough has variable ports. The expectation is the LRM reading; iverilog
    // coerces the net-connected input variable port to inout and reads x
    // (DISAGREEMENTS.md, as in c04).
    const std::string out = run_capture(R"(
        module pass(input [7:0] i, output [7:0] o);
          assign o = i;
        endmodule
        module passv(input var logic [7:0] i, output logic [7:0] o);
          assign o = i;
        endmodule
        module inc(input [7:0] i, output [7:0] o);
          assign o = i + 8'd1;
        endmodule
        module wrap(input [7:0] i, output [7:0] o);
          pass p(.i(i), .o(o));
        endmodule
        module wrap2(input [7:0] i, output [7:0] o);
          wrap u(.i(i), .o(o));
        endmodule

        module tb;
          logic [7:0] s;
          wire [7:0] w1, w2, w3, w4;
          pass  p1(.i(s),  .o(w1));
          passv p2(.i(w1), .o(w2));
          inc   p3(.i(w2), .o(w3));
          wrap2 q (.i(w3), .o(w4));
          task show;
            $display("t=%0t s=%h w1=%h w2=%h w3=%h w4=%h q.i=%h deep=%h", $time, s, w1, w2, w3, w4, q.i, q.u.p.o);
          endtask
          initial begin
            #1 s = 8'h10;
            #1 show;
            s = 8'hff;
            #1 show;
            s = 8'bz;
            #1 show;
            $finish(0);
          end
        endmodule
    )");
    CHECK(out == "t=2 s=10 w1=10 w2=10 w3=11 w4=11 q.i=11 deep=11\n"
                 "t=3 s=ff w1=ff w2=ff w3=00 w4=00 q.i=00 deep=00\n"
                 "t=4 s=zz w1=zz w2=zz w3=xx w4=xx q.i=xx deep=xx\n");
}

TEST_CASE("port alias: outputs to a part-select and to concatenations of nets and variables") {
    // LRM 23.3.3.2, 23.3.3.3, 23.3.3: the other half of the part-selected net has
    // its own assign. Every bit has exactly one driver.
    const std::string out = run_capture(R"(
        module gen4(input [3:0] k, output [3:0] o);
          assign o = k;
        endmodule
        module gen8(input [7:0] k, output [7:0] o);
          assign o = k;
        endmodule
        module genv8(input [7:0] k, output logic [7:0] o);
          assign o = k;
        endmodule

        module tb;
          logic [3:0] k;
          logic [7:0] kk;
          wire [7:0] w;
          wire [2:0] x;
          wire [4:0] y;
          logic [3:0] vx, vy;
          assign w[7:4] = 4'ha;
          gen4  u1(.k(k),  .o(w[3:0]));
          gen8  u2(.k(kk), .o({x, y}));
          genv8 u3(.k(kk), .o({vx, vy}));
          task show;
            $display("t=%0t w=%h x=%h y=%h vx=%h vy=%h u1.o=%h u2.o=%h u3.o=%h", $time, w, x, y, vx, vy, u1.o, u2.o, u3.o);
          endtask
          initial begin
            #1 k = 4'h3; kk = 8'hb9;
            #1 show;
            k = 4'bz; kk = 8'h47;
            #1 show;
            $finish(0);
          end
        endmodule
    )");
    CHECK(out == "t=2 w=a3 x=5 y=19 vx=b vy=9 u1.o=3 u2.o=b9 u3.o=b9\n"
                 "t=3 w=az x=2 y=07 vx=4 vy=7 u1.o=z u2.o=47 u3.o=47\n");
}

TEST_CASE("port alias: passthrough children with net input ports") {
    // LRM 23.3.3, 23.3.3.2, 23.3.3.3: c08's chain and wrapper with every input
    // port a net; p2 keeps a variable output port written by a continuous
    // assignment. Single drivers.
    const std::string out = run_capture(R"(
        module pass(input [7:0] i, output [7:0] o);
          assign o = i;
        endmodule
        module passl(input logic [7:0] i, output logic [7:0] o);
          assign o = i;
        endmodule
        module inc(input [7:0] i, output [7:0] o);
          assign o = i + 8'd1;
        endmodule
        module wrap(input [7:0] i, output [7:0] o);
          pass p(.i(i), .o(o));
        endmodule
        module wrap2(input [7:0] i, output [7:0] o);
          wrap u(.i(i), .o(o));
        endmodule

        module tb;
          logic [7:0] s;
          wire [7:0] w1, w2, w3, w4;
          pass  p1(.i(s),  .o(w1));
          passl p2(.i(w1), .o(w2));
          inc   p3(.i(w2), .o(w3));
          wrap2 q (.i(w3), .o(w4));
          task show;
            $display("t=%0t s=%h w1=%h w2=%h w3=%h w4=%h q.i=%h deep=%h", $time, s, w1, w2, w3, w4, q.i, q.u.p.o);
          endtask
          initial begin
            #1 s = 8'h10;
            #1 show;
            s = 8'hff;
            #1 show;
            s = 8'bz;
            #1 show;
            $finish(0);
          end
        endmodule
    )");
    CHECK(out == "t=2 s=10 w1=10 w2=10 w3=11 w4=11 q.i=11 deep=11\n"
                 "t=3 s=ff w1=ff w2=ff w3=00 w4=00 q.i=00 deep=00\n"
                 "t=4 s=zz w1=zz w2=zz w3=xx w4=xx q.i=xx deep=xx\n");
}

TEST_CASE("port alias: a store-only process feeding an output through a copy alias stays") {
    // `seen` becomes a name of the parent's `s0` (the copy alias through the bound
    // output port), and the process storing into it must survive unread-logic
    // removal because another instance reads that storage.
    const std::string out = run_capture(R"(
        module leaf(input logic clk, output logic ev_seen);
          event e;
          logic seen = 0;
          always @(posedge clk) -> e;
          always @(e) seen = 1;
          assign ev_seen = seen;
        endmodule
        module tb;
          logic clk = 0;
          logic s0;
          leaf l0(.clk, .ev_seen(s0));
          always #5 clk = ~clk;
          initial begin #30 $display("%b", s0); $finish(0); end
        endmodule
    )");
    CHECK(out == "1\n");
}

TEST_CASE("port alias: instances of one child wake different waiter kinds on their bound outputs") {
    // LRM 23.3.3, 9.4.2 (Table 9-2), 10.4.2: four instances of one child write
    // their bound output ports with the same code. The parent waits on each bound
    // signal differently: a static posedge of bit 0 on `a`, an event control in a
    // procedure body on `b`, a static any-change waiter on `c`, nothing on `d`. No
    // instance has every kind, so every instance must wake its own waiters. The
    // clocks are offset so each print has its own time. The child's time-0 write
    // takes `a[0]` from x to 0 (negedge), the `@(b)` loop starts at 1 and `@(c)`
    // ignores time 0. `a` gives posedges at 0->1 and 2->3 only. Oracle: iverilog 13
    // output, verified.
    const std::string out = run_capture(R"(
        module cnt(input logic clk, output logic [7:0] q);
          initial q = 8'd0;
          always @(posedge clk) q <= q + 8'd1;
        endmodule

        module tb;
          logic ca = 0, cb = 0, cc = 0, cd = 0;
          logic [7:0] a, b, c, d;
          cnt ua(.clk(ca), .q(a));
          cnt ub(.clk(cb), .q(b));
          cnt uc(.clk(cc), .q(c));
          cnt ud(.clk(cd), .q(d));
          always #10 ca = ~ca;
          initial begin #2; forever #10 cb = ~cb; end
          initial begin #4; forever #10 cc = ~cc; end
          initial begin #6; forever #10 cd = ~cd; end
          always @(posedge a[0]) $display("t=%0t posedge a[0] a=%0d", $time, a);
          initial begin
            #1;
            forever begin
              @(b);
              $display("t=%0t b changed b=%0d", $time, b);
            end
          end
          always @(c) if ($time > 0) $display("t=%0t c changed c=%0d", $time, c);
          initial begin
            #80 $display("t=%0t a=%0d b=%0d c=%0d d=%0d", $time, a, b, c, d);
            $finish(0);
          end
        endmodule
    )");
    CHECK(out == "t=10 posedge a[0] a=1\n"
                 "t=12 b changed b=1\n"
                 "t=14 c changed c=1\n"
                 "t=32 b changed b=2\n"
                 "t=34 c changed c=2\n"
                 "t=50 posedge a[0] a=3\n"
                 "t=52 b changed b=3\n"
                 "t=54 c changed c=3\n"
                 "t=72 b changed b=4\n"
                 "t=74 c changed c=4\n"
                 "t=80 a=4 b=4 c=4 d=4\n");
}

TEST_CASE("port alias: only the second instance's bound output has a waiter") {
    // LRM 23.3.3, 9.4.2 (Table 9-2), 10.4.2: two instances of one child on one
    // clock. Nothing waits on the first instance's `x`. An event control in a
    // procedure body waits on `posedge y[1]` of the second instance's signal. The
    // waiter starts at 1, after the child's time-0 write. y[1] rises at 1->2 (t=30)
    // and 5->6 (t=110). It falls at 3->4 and holds through 2->3 and 6->7, so there
    // are no wakes then. Oracle: iverilog 13 output, verified.
    const std::string out = run_capture(R"(
        module cnt(input logic clk, output logic [7:0] q);
          initial q = 8'd0;
          always @(posedge clk) q <= q + 8'd1;
        endmodule

        module tb;
          logic clk = 0;
          logic [7:0] x, y;
          cnt u0(.clk(clk), .q(x));
          cnt u1(.clk(clk), .q(y));
          always #10 clk = ~clk;
          initial begin
            #1;
            forever begin
              @(posedge y[1]);
              $display("t=%0t posedge y[1] y=%0d", $time, y);
            end
          end
          initial begin
            #140 $display("t=%0t x=%0d y=%0d", $time, x, y);
            $finish(0);
          end
        endmodule
    )");
    CHECK(out == "t=30 posedge y[1] y=2\n"
                 "t=110 posedge y[1] y=6\n"
                 "t=140 x=7 y=7\n");
}
