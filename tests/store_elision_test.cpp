// Store elision: a blocking store whose only waiter is the group making it
// needs no wake service, and a variable one group alone names lives in that
// group's activation (compute_store_elision, docs/design/store-elision.md).
//
// Both are as-if, so every case must print the same with either gate off, and
// under the lowerings they interact with: the coroutine group path (`thunk`
// off) holds the scheduled flag on its own, `regions` off removes the guards
// that rule a group out, and `fuse` off makes every process its own group.
//
// The cases and their expected output were written from the LRM by an author
// who knew nothing of the implementation, and each was checked against Icarus
// Verilog 13 (2026-11-24), which agrees on every one.

#include <cstdio>
#include <string>
#include <string_view>

#include <doctest/doctest.h>
#include <unistd.h>

#include "Lower.h"
#include "ir/Jit.h"
#include "ir/SimConfig.h"

using namespace clotho;

namespace {

std::string run_capture(std::string_view source, ir::SimulationConfig config = {}) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));

    ir::run_jit(*r.module, nullptr, config);

    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);

    std::string out;
    std::rewind(tmp);
    char   buf[4096];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);
    return out;
}

void check_elision(std::string_view source, const std::string& expected) {
    CHECK(run_capture(source) == expected);
    CHECK(run_capture(source, { .self_wake_elision = false }) == expected);
    CHECK(run_capture(source, { .privatize = false }) == expected);
    CHECK(run_capture(source, { .self_wake_elision = false, .privatize = false }) == expected);
    CHECK(run_capture(source, { .thunk = false }) == expected);
    CHECK(run_capture(source, { .regions = false }) == expected);
    CHECK(run_capture(source, { .fuse = false, .thunk = false }) == expected);
}

} // namespace

TEST_CASE("store elision: loop counter star") {
    // Loop counters integer i in named blocks of two always @* (bit reversal + popcount).
    // LRM 6.21, 9.3.4, 9.4.2, 9.4.2.2 (index variable on LHS and RHS reads are in @*; i changes only while
    // executing), 23.6, 4.5.
    check_elision(R"(
module top;
  reg [7:0] a;
  reg [7:0] r;
  reg [3:0] pc;
  always @* begin : rev
    integer i;
    int nr;
    nr = nr + 1;
    for (i = 0; i < 8; i = i + 1) r[i] = a[7-i];
  end
  always @* begin : pop
    integer i;
    pc = 0;
    for (i = 0; i < 8; i = i + 1) pc = pc + a[i];
  end
  initial begin
    #1 a = 8'h01;
    #1 $display("a=%h r=%b pc=%0d rev.i=%0d pop.i=%0d nr=%0d", a, r, pc, top.rev.i, top.pop.i, top.rev.nr);
    a = 8'hA6;
    #1 $display("a=%h r=%b pc=%0d rev.i=%0d pop.i=%0d nr=%0d", a, r, pc, top.rev.i, top.pop.i, top.rev.nr);
    a = 8'hF0;
    #1 $display("a=%h r=%b pc=%0d rev.i=%0d pop.i=%0d nr=%0d", a, r, pc, top.rev.i, top.pop.i, top.rev.nr);
    a = 8'hFF;
    #1 $display("a=%h r=%b pc=%0d rev.i=%0d pop.i=%0d nr=%0d", a, r, pc, top.rev.i, top.pop.i, top.rev.nr);
    a = 8'hFF;
    #1 $display("a=%h r=%b pc=%0d rev.i=%0d pop.i=%0d nr=%0d", a, r, pc, top.rev.i, top.pop.i, top.rev.nr);
    a = 8'h00;
    #1 $display("a=%h r=%b pc=%0d rev.i=%0d pop.i=%0d nr=%0d", a, r, pc, top.rev.i, top.pop.i, top.rev.nr);
    $finish;
  end
endmodule
)",
                  R"(a=01 r=10000000 pc=1 rev.i=8 pop.i=8 nr=1
a=a6 r=01100101 pc=4 rev.i=8 pop.i=8 nr=2
a=f0 r=00001111 pc=4 rev.i=8 pop.i=8 nr=3
a=ff r=11111111 pc=8 rev.i=8 pop.i=8 nr=4
a=ff r=11111111 pc=8 rev.i=8 pop.i=8 nr=4
a=00 r=00000000 pc=0 rev.i=8 pop.i=8 nr=5
)");
}

TEST_CASE("store elision: activation counter") {
    // Static activation counter + history shift register in a named block of always @(a), read inside and via
    // top.blk.n. LRM 6.21 (block variables default static), 6.8 (int default 0, 4-state default x), 9.3.4 ("leaving or
    // entering blocks shall not affect the values"), 9.4.2 (no event without a value change), 23.6.
    check_elision(R"(
module top;
  reg [1:0] a;
  always @(a) begin : blk
    int n;
    reg [3:0] hist;
    n = n + 1;
    hist = {hist[2:0], a[0]};
    $display("in  a=%0d n=%0d hist=%b", a, n, hist);
  end
  initial begin
    #1 a = 0;
    #1 $display("out n=%0d hist=%b", top.blk.n, top.blk.hist);
    a = 1;
    #1 a = 1;
    #1 a = 2;
    #1 a = 3;
    #1 $display("out n=%0d hist=%b", top.blk.n, top.blk.hist);
    $finish;
  end
endmodule
)",
                  R"(in  a=0 n=1 hist=xxx0
out n=1 hist=xxx0
in  a=1 n=2 hist=xx01
in  a=2 n=3 hist=x010
in  a=3 n=4 hist=0101
out n=4 hist=0101
)");
}

TEST_CASE("store elision: always comb static") {
    // Static counter in a named block of always_comb, including the implicit time-0 run. LRM 9.2.2.2 (time-zero
    // trigger), 9.2.2.2.1 (a)/(b) (block-local and written variables excluded from sensitivity), 6.21, 9.3.4, 23.6.
    check_elision(R"(
module top;
  logic [3:0] a, y;
  always_comb begin : cb
    int n;
    n = n + 1;
    y = a + n[3:0];
  end
  initial begin
    #1 $display("t=%0t n=%0d y=%b", $time, top.cb.n, y);
    a = 3;
    #1 $display("t=%0t n=%0d y=%b", $time, top.cb.n, y);
    a = 3;
    #1 $display("t=%0t n=%0d y=%b", $time, top.cb.n, y);
    a = 7;
    #1 $display("t=%0t n=%0d y=%b", $time, top.cb.n, y);
    $finish;
  end
endmodule
)",
                  R"(t=1 n=1 y=xxxx
t=2 n=2 y=0101
t=3 n=2 y=0101
t=4 n=3 y=1010
)");
}

TEST_CASE("store elision: hier wait nested") {
    // Nested named block local top.p.blk.tmp waited on by @(...) and wait(...) from other procedures. LRM 9.3.4, 23.6
    // (nested named-block hierarchy), 9.4.2 (event on value change only), 9.4.3 (wait level-sensitive), 4.4.2.3 (#0 ->
    // Inactive orders the two same-time prints), 4.5.
    check_elision(R"(
module top;
  reg [3:0] d;
  always @(d) begin : p
    begin : blk
      reg [3:0] tmp;
      tmp = d ^ 4'hF;
    end
  end
  initial forever @(top.p.blk.tmp) $display("t=%0t chg tmp=%h", $time, top.p.blk.tmp);
  initial begin
    wait (top.p.blk.tmp == 4'h0) #0 $display("t=%0t wait done tmp=%h", $time, top.p.blk.tmp);
  end
  initial begin
    #1 d = 1;
    #1 d = 3;
    #1 d = 3;
    #1 d = 15;
    #1 d = 14;
    #1 $display("final tmp=%h", top.p.blk.tmp);
    $finish;
  end
endmodule
)",
                  R"(t=1 chg tmp=e
t=2 chg tmp=c
t=4 chg tmp=0
t=4 wait done tmp=0
t=5 chg tmp=1
final tmp=1
)");
}

TEST_CASE("store elision: star own temps") {
    // always @* reading the temporaries it assigns (LRM 9.4.2.2 Example 2) with activation count and external waiters
    // on the temps. LRM 9.4.2.2 (Example 2: tmp1/tmp2 are in the implicit list; y, LHS only, is not), 9.4.2, 4.3, 4.5.
    check_elision(R"(
module top;
  reg [3:0] din;
  reg tmp1, tmp2, y;
  int act, w1, w2;
  always @* begin
    act = act + 1;
    tmp1 = din[3] & din[2];
    tmp2 = din[1] & din[0];
    y = tmp1 | tmp2;
  end
  always @(tmp1) w1 = w1 + 1;
  always @(tmp2) w2 = w2 + 1;
  initial begin
    #1 din = 4'b0000;
    #1 $display("t=%0t act=%0d w1=%0d w2=%0d y=%b", $time, act, w1, w2, y);
    din = 4'b1100;
    #1 $display("t=%0t act=%0d w1=%0d w2=%0d y=%b", $time, act, w1, w2, y);
    din = 4'b1111;
    #1 $display("t=%0t act=%0d w1=%0d w2=%0d y=%b", $time, act, w1, w2, y);
    din = 4'b0111;
    #1 $display("t=%0t act=%0d w1=%0d w2=%0d y=%b", $time, act, w1, w2, y);
    din = 4'b0111;
    #1 $display("t=%0t act=%0d w1=%0d w2=%0d y=%b", $time, act, w1, w2, y);
    din = 4'b0110;
    #1 $display("t=%0t act=%0d w1=%0d w2=%0d y=%b", $time, act, w1, w2, y);
    $finish;
  end
endmodule
)",
                  R"(t=2 act=1 w1=1 w2=1 y=0
t=3 act=2 w1=2 w2=1 y=1
t=4 act=3 w1=2 w2=2 y=1
t=5 act=4 w1=3 w2=2 y=1
t=6 act=4 w1=3 w2=2 y=1
t=7 act=5 w1=3 w2=3 y=0
)");
}

TEST_CASE("store elision: clock sampled temp monitor") {
    // Module-level reg tmp written twice per activation of always @*, sampled by always @(posedge clk) q <= tmp,
    // observed by $monitor. LRM 9.4.2.2, 4.9.3/10.4.1 (blocking), 4.9.4 & 4.6(b) (NBA), 9.4.2 (posedge table 9-2: x->0
    // is not posedge), 21.2.3 ($monitor end-of-step, single line per step). The author's version also monitored $time,
    // which hits the docs/TODO.md gap "$monitor with $time or %t in its arguments"; this one drops it, and iverilog 13
    // prints exactly the remaining columns.
    check_elision(R"(
module top;
  reg clk;
  reg [3:0] din, tmp, out, q;
  always @* begin
    tmp = din + 4'd1;
    out = tmp << 1;
    tmp = tmp + 4'd8;
  end
  always @(posedge clk) q <= tmp;
  initial $monitor("din=%0d tmp=%0d out=%0d q=%0d", din, tmp, out, q);
  initial begin
    #1 clk = 0;
    #1 din = 3;
    #1 clk = 1;
    #1 clk = 0; din = 5;
    #1 clk = 1;
    #1 din = 5;
    #1 din = 7; clk = 0;
    #1 $finish;
  end
endmodule
)",
                  R"(din=x tmp=x out=x q=x
din=3 tmp=12 out=8 q=x
din=3 tmp=12 out=8 q=12
din=5 tmp=14 out=12 q=12
din=5 tmp=14 out=12 q=14
din=7 tmp=0 out=0 q=14
)");
}

TEST_CASE("store elision: strobe temp") {
    // Module-level temp that is reset to 0 at the end of every activation; $display mid-activation vs $strobe
    // end-of-step, no other reader. LRM 9.4.2.2, 21.2.2 ($strobe at end of time step), 4.6(a), 9.4.2.
    check_elision(R"(
module top;
  reg [3:0] din, tmp, r;
  always @* begin
    tmp = din;
    $display("t=%0t disp tmp=%0d", $time, tmp);
    $strobe("t=%0t strobe tmp=%0d r=%0d", $time, tmp, r);
    tmp = tmp + 4'd1;
    r = tmp;
    tmp = 0;
  end
  initial begin
    #1 din = 2;
    #1 din = 9;
    #1 din = 9;
    #1 $finish;
  end
endmodule
)",
                  R"(t=1 disp tmp=2
t=1 strobe tmp=0 r=3
t=2 disp tmp=9
t=2 strobe tmp=0 r=10
)");
}

TEST_CASE("store elision: glitch wakeup") {
    // Zero-width glitch t = 1; t = 0; from 0: other waiters (@(posedge t), @(negedge t), one-shot @(t)) must wake;
    // self-only waiters (always @(trig or posedge u), always @* reading v) must not re-run. LRM 9.4.2 + Table 9-2 (0->1
    // posedge, 1->0 negedge are detected events), 4.3 (every change of state is an update event), 4.5 (update ->
    // schedule sensitive processes), 9.4.2.2.
    check_elision(R"(
module top;
  bit t, u, v, w;
  bit [1:0] trig;
  int pos_cnt, neg_cnt, any_once, self_cnt, star_cnt;
  // writer of t: glitches t 0->1->0 once per activation
  always @(trig) begin
    t = 1;
    t = 0;
  end
  always @(posedge t) pos_cnt = pos_cnt + 1;
  always @(negedge t) neg_cnt = neg_cnt + 1;
  initial begin @(t); any_once = any_once + 1; end
  // u: the only waiter on u is its own writer
  always @(trig or posedge u) begin
    self_cnt = self_cnt + 1;
    u = 1;
    u = 0;
  end
  // v: read inside @*, so v is in its own implicit list
  always @* begin
    star_cnt = star_cnt + 1;
    v = 1;
    v = 0;
    w = v | trig[0];
  end
  initial begin
    #1 trig = 1;
    #1 $display("pos=%0d neg=%0d any_once=%0d self=%0d star=%0d t=%b u=%b v=%b w=%b", pos_cnt, neg_cnt, any_once, self_cnt, star_cnt, t, u, v, w);
    trig = 2;
    #1 trig = 3;
    #1 trig = 3;
    #1 $display("pos=%0d neg=%0d any_once=%0d self=%0d star=%0d t=%b u=%b v=%b w=%b", pos_cnt, neg_cnt, any_once, self_cnt, star_cnt, t, u, v, w);
    $finish;
  end
endmodule
)",
                  R"(pos=1 neg=1 any_once=1 self=1 star=1 t=0 u=0 v=0 w=1
pos=3 neg=3 any_once=1 self=3 star=3 t=0 u=0 v=0 w=1
)");
}

TEST_CASE("store elision: midbody event") {
    // Mid-body event control @(x or y) after the procedure toggles x itself, and @(tmp) on the procedure's own
    // block-local static written hierarchically from outside. LRM 9.4.2 (only changes occurring while the process
    // waits), 4.9.3, 9.3.4, 6.21, 23.6 (hierarchical write to block local), 9.2.2.1.
    check_elision(R"(
module top;
  bit x, y;
  int iter;
  always begin : p
    int k;
    iter = iter + 1;
    x = ~x;
    k = k + 10;
    $display("t=%0t p iter=%0d x=%b k=%0d", $time, iter, x, k);
    @(x or y);
    $display("t=%0t p woke x=%b y=%b", $time, x, y);
    #2;
  end
  always begin : q
    int tmp;
    tmp = tmp + 1;
    @(tmp);
    $display("t=%0t q woke tmp=%0d", $time, tmp);
  end
  initial begin
    #3 top.q.tmp = 50;
    #1 top.q.tmp = 7;
    #1 y = 1;
    #1 x = 0;
    #2 top.q.tmp = 8;
    x = ~x;
    #3 $display("final iter=%0d x=%b k=%0d q.tmp=%0d", iter, x, top.p.k, top.q.tmp);
    $finish;
  end
endmodule
)",
                  R"(t=0 p iter=1 x=1 k=10
t=3 q woke tmp=50
t=4 q woke tmp=7
t=5 p woke x=1 y=1
t=7 p iter=2 x=1 k=20
t=8 p woke x=0 y=1
t=10 p iter=3 x=1 k=30
final iter=3 x=1 k=30 q.tmp=8
)");
}

TEST_CASE("store elision: shared temp two star") {
    // Two always @* blocks both writing (and reading) the module-level tmp, constructed so both always write the same
    // value (converges, race-free). LRM 9.4.2.2, 9.2.2.2.2 (always @* permits multiple writers), 4.5, 9.4.2 (same-value
    // write is not an event).
    check_elision(R"(
module top;
  reg a, b, c, d;
  reg tmp, ya, yb;
  int ca, cb;
  always @* begin : A
    ca = ca + 1;
    tmp = a & b;
    ya = tmp | c;
  end
  always @* begin : B
    cb = cb + 1;
    tmp = a & b;
    yb = tmp ^ d;
  end
  initial begin
    #1 a = 0;
    #1 $display("t=%0t ca=%0d cb=%0d tmp=%b ya=%b yb=%b", $time, ca, cb, tmp, ya, yb);
    c = 1;
    #1 $display("t=%0t ca=%0d cb=%0d tmp=%b ya=%b yb=%b", $time, ca, cb, tmp, ya, yb);
    d = 0;
    #1 $display("t=%0t ca=%0d cb=%0d tmp=%b ya=%b yb=%b", $time, ca, cb, tmp, ya, yb);
    b = 1;
    #1 $display("t=%0t ca=%0d cb=%0d tmp=%b ya=%b yb=%b", $time, ca, cb, tmp, ya, yb);
    a = 1;
    #1 $display("t=%0t ca=%0d cb=%0d tmp=%b ya=%b yb=%b", $time, ca, cb, tmp, ya, yb);
    c = 0;
    #1 $display("t=%0t ca=%0d cb=%0d tmp=%b ya=%b yb=%b", $time, ca, cb, tmp, ya, yb);
    $finish;
  end
endmodule
)",
                  R"(t=2 ca=1 cb=1 tmp=0 ya=x yb=x
t=3 ca=2 cb=1 tmp=0 ya=1 yb=x
t=4 ca=2 cb=2 tmp=0 ya=1 yb=0
t=5 ca=3 cb=3 tmp=0 ya=1 yb=0
t=6 ca=4 cb=4 tmp=1 ya=1 yb=1
t=7 ca=5 cb=4 tmp=1 ya=1 yb=1
)");
}

TEST_CASE("store elision: function temp") {
    // Function writing a module variable that is also the always @* block's temporary and reading a non-argument global
    // g; contrasted with always_comb calling a twin function. LRM 9.4.2.2 (subroutine-call arguments
    // included), 9.2.2.2.2 (@* sensitive only to arguments; always_comb to variables read in called
    // functions), 9.2.2.2.1 (b) (written vars excluded), 9.2.2.2 (time-0 run), 13.4.2 (static functions).
    check_elision(R"(
module top;
  reg [3:0] a, g, tmp, y, tmp2, y2;
  int act, act2;
  function [3:0] f(input [3:0] x);
    tmp = x + 4'd1;
    f = tmp + g;
  endfunction
  function [3:0] f2(input [3:0] x);
    tmp2 = x + 4'd1;
    f2 = tmp2 + g;
  endfunction
  always @* begin
    act = act + 1;
    tmp = a;
    y = f(tmp);
  end
  always_comb begin
    act2 = act2 + 1;
    y2 = f2(a);
  end
  initial begin
    #1 g = 3;
    #1 $display("act=%0d y=%0d tmp=%0d | act2=%0d y2=%0d tmp2=%0d", act, y, tmp, act2, y2, tmp2);
    a = 1;
    #1 $display("act=%0d y=%0d tmp=%0d | act2=%0d y2=%0d tmp2=%0d", act, y, tmp, act2, y2, tmp2);
    g = 4;
    #1 $display("act=%0d y=%0d tmp=%0d | act2=%0d y2=%0d tmp2=%0d", act, y, tmp, act2, y2, tmp2);
    a = 5;
    #1 $display("act=%0d y=%0d tmp=%0d | act2=%0d y2=%0d tmp2=%0d", act, y, tmp, act2, y2, tmp2);
    $finish;
  end
endmodule
)",
                  R"(act=0 y=x tmp=x | act2=2 y2=x tmp2=x
act=1 y=5 tmp=2 | act2=3 y2=5 tmp2=2
act=1 y=5 tmp=2 | act2=4 y2=6 tmp2=2
act=2 y=10 tmp=6 | act2=5 y2=10 tmp2=6
)");
}

TEST_CASE("store elision: generate instances") {
    // Loop temporaries in a module instantiated twice (u0, u1, different W) and in loop-generate scopes gen[0], gen[1],
    // all read hierarchically. LRM 23.6, 27.4 (named loop generate = array of generate block instances, separate
    // scopes), 27.3, 9.3.4, 6.21, 9.4.2.2.
    check_elision(R"(
module popc #(parameter W = 4) (input [W-1:0] in_v, output reg [3:0] cnt);
  always @* begin : pc
    integer i;
    int n;
    n = n + 1;
    cnt = 0;
    for (i = 0; i < W; i = i + 1) if (in_v[i]) cnt = cnt + 4'd1;
  end
endmodule

module top;
  reg [3:0] a;
  reg [7:0] b;
  wire [3:0] ca, cb;
  popc #(4) u0 (.in_v(a), .cnt(ca));
  popc #(8) u1 (.in_v(b), .cnt(cb));
  genvar g;
  for (g = 0; g < 2; g = g + 1) begin : gen
    reg [3:0] t;
    always @* begin : blk
      integer j;
      t = 0;
      for (j = 0; j <= g; j = j + 1) t = t + a;
    end
  end
  initial begin
    #1 a = 4'b1011; b = 8'hF0;
    #1 $display("ca=%0d cb=%0d u0.i=%0d u1.i=%0d u0.n=%0d u1.n=%0d", ca, cb, top.u0.pc.i, top.u1.pc.i, top.u0.pc.n, top.u1.pc.n);
    $display("gen0.t=%0d gen1.t=%0d gen0.j=%0d gen1.j=%0d", top.gen[0].t, top.gen[1].t, top.gen[0].blk.j, top.gen[1].blk.j);
    a = 4'b0001;
    #1 $display("ca=%0d cb=%0d u0.i=%0d u1.i=%0d u0.n=%0d u1.n=%0d", ca, cb, top.u0.pc.i, top.u1.pc.i, top.u0.pc.n, top.u1.pc.n);
    $display("gen0.t=%0d gen1.t=%0d gen0.j=%0d gen1.j=%0d", top.gen[0].t, top.gen[1].t, top.gen[0].blk.j, top.gen[1].blk.j);
    $finish;
  end
endmodule
)",
                  R"(ca=3 cb=4 u0.i=4 u1.i=8 u0.n=1 u1.n=1
gen0.t=11 gen1.t=6 gen0.j=1 gen1.j=2
ca=1 cb=4 u0.i=4 u1.i=8 u0.n=2 u1.n=1
gen0.t=1 gen1.t=2 gen0.j=1 gen1.j=2
)");
}

TEST_CASE("store elision: always ff local") {
    // Static counter and temp declared in a named block of always_ff, observed via $strobe of hierarchical names.
    // LRM 9.2.2.4, 6.21, 9.3.4, 23.6, 21.2.2, 4.9.4.
    check_elision(R"(
module top;
  bit clk;
  logic [3:0] d, q;
  always_ff @(posedge clk) begin : ff
    int n;
    logic [3:0] t;
    n = n + 1;
    t = d + n[3:0];
    q <= t;
  end
  always @(posedge clk) $strobe("t=%0t n=%0d t=%0d q=%0d", $time, top.ff.n, top.ff.t, q);
  initial begin
    #1 d = 1;
    #1 clk = 1;
    #1 clk = 0; d = 5;
    #1 clk = 1;
    #1 clk = 0;
    #1 clk = 1;
    #1 $display("end n=%0d t=%0d q=%0d", top.ff.n, top.ff.t, q);
    $finish;
  end
endmodule
)",
                  R"(t=2 n=1 t=2 q=2
t=4 n=2 t=7 q=7
t=6 n=3 t=8 q=8
end n=3 t=8 q=8
)");
}

TEST_CASE("store elision: prev state star") {
    // always @* with a block-local prev read before written (state across activations) and a static activation counter.
    // LRM 6.21, 9.3.4, 9.4.2.2 (prev is read, so in the list, but changes only while executing), 9.4.2, 23.6.
    check_elision(R"(
module top;
  reg [3:0] din, delta;
  always @* begin : ed
    reg [3:0] prev;
    int n;
    n = n + 1;
    delta = din - prev;
    $display("t=%0t act=%0d din=%0d prev=%0d delta=%0d", $time, n, din, prev, delta);
    prev = din;
  end
  initial begin
    #1 din = 3;
    #1 din = 7;
    #1 din = 7;
    #1 din = 2;
    #1 $display("outside prev=%0d n=%0d delta=%0d", top.ed.prev, top.ed.n, delta);
    $finish;
  end
endmodule
)",
                  R"(t=1 act=1 din=3 prev=x delta=x
t=2 act=2 din=7 prev=3 delta=4
t=4 act=3 din=2 prev=7 delta=11
outside prev=2 n=3 delta=11
)");
}

TEST_CASE("store elision: same name scopes") {
    // Same local name i in sibling named blocks and a shadowing nested block; hierarchical writes from outside; upward
    // reference outer.i from the inner block. LRM 9.3.4 (named block = new scope), 23.6, 23.8 (upwards name
    // referencing), 6.21.
    check_elision(R"(
module top;
  reg [3:0] a;
  always @(a) begin : b1
    integer i;
    for (i = 0; i < a; i = i + 1) ;
  end
  always @(a) begin : b2
    integer i;
    for (i = 0; i < 2*a; i = i + 1) ;
  end
  always @(a) begin : outer
    integer i;
    i = a + 20;
    begin : inner
      integer i;
      i = a + 40;
      outer.i = outer.i + 1;
    end
  end
  initial begin
    #1 a = 3;
    #1 $display("b1.i=%0d b2.i=%0d outer.i=%0d inner.i=%0d", top.b1.i, top.b2.i, top.outer.i, top.outer.inner.i);
    top.b1.i = 100;
    top.outer.inner.i = 99;
    #1 $display("b1.i=%0d b2.i=%0d outer.i=%0d inner.i=%0d", top.b1.i, top.b2.i, top.outer.i, top.outer.inner.i);
    a = 4;
    #1 $display("b1.i=%0d b2.i=%0d outer.i=%0d inner.i=%0d", top.b1.i, top.b2.i, top.outer.i, top.outer.inner.i);
    $finish;
  end
endmodule
)",
                  R"(b1.i=3 b2.i=6 outer.i=24 inner.i=43
b1.i=100 b2.i=6 outer.i=24 inner.i=99
b1.i=4 b2.i=8 outer.i=25 inner.i=44
)");
}

TEST_CASE("store elision: intra assign delay") {
    // Blocking intra-assignment delay y = #2 a; inside always @*: input change during the delay is missed. LRM 4.9.3
    // (RHS sampled, process suspended, assignment on resume), 10.4.1, 9.4.2 (the process is not waiting at the @*
    // during the delay).
    check_elision(R"(
module top;
  reg [3:0] a, y;
  int n;
  always @* begin : blk
    n = n + 1;
    y = #2 a;
    $display("t=%0t blk n=%0d y=%0d a=%0d", $time, n, y, a);
  end
  initial begin
    #1 a = 1;
    #1 a = 2;
    #3 a = 3;
    #3 $display("final y=%0d n=%0d", y, n);
    $finish;
  end
endmodule
)",
                  R"(t=3 blk n=1 y=1 a=2
t=7 blk n=2 y=3 a=3
final y=3 n=2
)");
}

TEST_CASE("store elision: zero delay changes") {
    // Several changes of the input within one time slot separated by #0, each causing exactly one activation of an
    // always @* with a local loop counter. LRM 4.4.2.2/4.4.2.3 (Active before Inactive; #0 ->
    // Inactive), 4.5, 4.9.3, 9.4.2 (the same-value write is not an event), 9.4.2.2.
    check_elision(R"(
module top;
  reg [3:0] a, r;
  int n;
  always @* begin : blk
    integer i;
    n = n + 1;
    r = 0;
    for (i = 0; i < 4; i = i + 1) r = r | (a[i] << (3 - i));
    $display("t=%0t n=%0d a=%b r=%b i=%0d", $time, n, a, r, i);
  end
  initial begin
    #1 a = 4'b0001;
    #0 a = 4'b0011;
    #0 a = 4'b0011;
    #0 a = 4'b1000;
    #1 $display("end n=%0d r=%b", n, r);
    $finish;
  end
endmodule
)",
                  R"(t=1 n=1 a=0001 r=1000 i=4
t=1 n=2 a=0011 r=1100 i=4
t=1 n=3 a=1000 r=0001 i=4
end n=3 r=0001
)");
}

TEST_CASE("store elision: persist state no hier") {
    // Block-local sum and prev read before written in always @(a), observed only through variables the block writes (no
    // hierarchical reference). LRM 6.21, 6.8 (int default 0, reg default x), 9.3.4 (static, values kept across
    // entry/exit), 9.4.2 (same-value write is not an event), 4.9.3.
    check_elision(R"(
module top;
  reg [3:0] a;
  int total, nact;
  reg [3:0] last;
  reg rose;
  always @(a) begin : blk
    int sum;
    reg [3:0] prev;
    sum = sum + a;
    total = sum;
    last = prev;
    rose = (prev[0] === 1'b0) && a[0];
    nact = nact + 1;
    prev = a;
  end
  initial begin
    #1 a = 3;
    #1 $display("a=%0d total=%0d last=%0d rose=%b nact=%0d", a, total, last, rose, nact);
    a = 4;
    #1 $display("a=%0d total=%0d last=%0d rose=%b nact=%0d", a, total, last, rose, nact);
    a = 4;
    #1 $display("a=%0d total=%0d last=%0d rose=%b nact=%0d", a, total, last, rose, nact);
    a = 5;
    #1 $display("a=%0d total=%0d last=%0d rose=%b nact=%0d", a, total, last, rose, nact);
    a = 2;
    #1 $display("a=%0d total=%0d last=%0d rose=%b nact=%0d", a, total, last, rose, nact);
    $finish;
  end
endmodule
)",
                  R"(a=3 total=3 last=x rose=0 nact=1
a=4 total=7 last=3 rose=0 nact=2
a=4 total=7 last=3 rose=0 nact=2
a=5 total=12 last=4 rose=1 nact=3
a=2 total=14 last=5 rose=0 nact=4
)");
}

TEST_CASE("store elision: two instances state") {
    // Same module instantiated twice with a persistent block-local in each; instances driven by different sequences,
    // observed only through output ports. LRM 6.21, 9.3.4, 23.6/23.3 (each instance has its own scope, hence its own
    // storage), 9.4.2, 6.8.
    check_elision(R"(
module acc (input [3:0] a, output reg [7:0] total, output reg [3:0] last, output reg [3:0] diff);
  always @(a) begin : blk
    int sum;
    reg [3:0] prev;
    sum = sum + a;
    total = sum;
    last = prev;
    diff = a - prev;
    prev = a;
  end
endmodule

module top;
  reg [3:0] a0, a1;
  wire [7:0] t0, t1;
  wire [3:0] l0, l1, d0, d1;
  acc u0 (.a(a0), .total(t0), .last(l0), .diff(d0));
  acc u1 (.a(a1), .total(t1), .last(l1), .diff(d1));
  initial begin
    #1 a0 = 1; a1 = 10;
    #1 $display("u0 total=%0d last=%0d diff=%0d | u1 total=%0d last=%0d diff=%0d", t0, l0, d0, t1, l1, d1);
    a0 = 2;
    #1 $display("u0 total=%0d last=%0d diff=%0d | u1 total=%0d last=%0d diff=%0d", t0, l0, d0, t1, l1, d1);
    a1 = 7;
    #1 $display("u0 total=%0d last=%0d diff=%0d | u1 total=%0d last=%0d diff=%0d", t0, l0, d0, t1, l1, d1);
    a0 = 4; a1 = 15;
    #1 $display("u0 total=%0d last=%0d diff=%0d | u1 total=%0d last=%0d diff=%0d", t0, l0, d0, t1, l1, d1);
    $finish;
  end
endmodule
)",
                  R"(u0 total=1 last=x diff=x | u1 total=10 last=x diff=x
u0 total=3 last=1 diff=1 | u1 total=10 last=x diff=x
u0 total=3 last=1 diff=1 | u1 total=17 last=10 diff=13
u0 total=7 last=2 diff=2 | u1 total=32 last=7 diff=8
)");
}

TEST_CASE("store elision: nested loops module k") {
    // Nested loops with two block-local integers i, j in a named block, plus a module-level integer k used as loop
    // counter in one separate always @* only. LRM 9.4.2.2 (read variables including loop counters and condition
    // operands are in the list; own-process updates do not re-trigger), 6.21, 9.3.4, 4.9.3.
    check_elision(R"(
module top;
  integer a, b, c;
  integer s, kt, k;
  always @* begin : mat
    integer i, j;
    s = 0;
    for (i = 0; i < a; i = i + 1)
      for (j = 0; j < b; j = j + 1)
        s = s + i * 10 + j;
  end
  always @* begin
    kt = 0;
    for (k = 0; k < c; k = k + 1) kt = kt + k * c;
  end
  initial begin
    #1 a = 2;
    #1 b = 3;
    #1 c = 4;
    #1 $display("a=%0d b=%0d c=%0d s=%0d kt=%0d k=%0d", a, b, c, s, kt, k);
    a = 3;
    #1 $display("a=%0d b=%0d c=%0d s=%0d kt=%0d k=%0d", a, b, c, s, kt, k);
    b = 2;
    #1 $display("a=%0d b=%0d c=%0d s=%0d kt=%0d k=%0d", a, b, c, s, kt, k);
    c = 0;
    #1 $display("a=%0d b=%0d c=%0d s=%0d kt=%0d k=%0d", a, b, c, s, kt, k);
    c = 3; a = 1;
    #1 $display("a=%0d b=%0d c=%0d s=%0d kt=%0d k=%0d", a, b, c, s, kt, k);
    $finish;
  end
endmodule
)",
                  R"(a=2 b=3 c=4 s=36 kt=24 k=4
a=3 b=3 c=4 s=99 kt=24 k=4
a=3 b=2 c=4 s=63 kt=24 k=4
a=3 b=2 c=0 s=63 kt=0 k=0
a=1 b=2 c=3 s=1 kt=9 k=3
)");
}

TEST_CASE("store elision: disable inner block") {
    // disable body of an inner named block inside a loop body (ends that iteration only) with $display of block-locals
    // from inside the always block over several activations. LRM 9.6.2 (disable of a named block terminates it;
    // execution resumes after the block, so the loop continues), 9.3.4, 6.21, 4.6(a), 9.4.2; the `int runs` local keeps
    // its count between activations.
    check_elision(R"(
module top;
  reg [7:0] a;
  always @(a) begin : outer
    integer i, hits, wsum;
    int runs;
    runs = runs + 1;
    hits = 0;
    wsum = 0;
    for (i = 0; i < 8; i = i + 1) begin : body
      if (!a[i]) disable body;
      hits = hits + 1;
      wsum = wsum + i;
    end
    $display("t=%0t runs=%0d a=%b i=%0d hits=%0d wsum=%0d", $time, runs, a, i, hits, wsum);
  end
  initial begin
    #1 a = 8'b00000101;
    #1 a = 8'b10000001;
    #1 a = 8'b10000001;
    #1 a = 8'hFF;
    #1 a = 8'h00;
    #1 $finish;
  end
endmodule
)",
                  R"(t=1 runs=1 a=00000101 i=8 hits=2 wsum=2
t=2 runs=2 a=10000001 i=8 hits=2 wsum=7
t=4 runs=3 a=11111111 i=8 hits=8 wsum=28
t=5 runs=4 a=00000000 i=8 hits=0 wsum=0
)");
}

TEST_CASE("store elision: always comb chain clocked") {
    // always_comb with block-local t and loop feeding a second always_comb, both sampled by always @(posedge clk) with
    // nonblocking assignments; only outputs are printed. LRM 9.2.2.2 (time-zero run, inferred
    // sensitivity), 9.2.2.2.1(a), 4.9.4, 4.4.2.4 (NBA), 4.5, 9.4.2 (posedge).
    check_elision(R"(
module top;
  bit clk;
  logic [3:0] a;
  logic [3:0] cnt, dbl, q_cnt, q_dbl;
  always_comb begin : pc
    int i;
    logic [3:0] t;
    t = 0;
    for (i = 0; i < 4; i = i + 1) t = t + a[i];
    cnt = t;
  end
  always_comb dbl = cnt << 1;
  always @(posedge clk) begin
    q_cnt <= cnt;
    q_dbl <= dbl;
  end
  initial begin
    #1 a = 4'd7;
    #1 $display("a=%0d cnt=%0d dbl=%0d q_cnt=%0d q_dbl=%0d", a, cnt, dbl, q_cnt, q_dbl);
    clk = 1;
    #1 $display("a=%0d cnt=%0d dbl=%0d q_cnt=%0d q_dbl=%0d", a, cnt, dbl, q_cnt, q_dbl);
    clk = 0; a = 4'd15;
    #1 $display("a=%0d cnt=%0d dbl=%0d q_cnt=%0d q_dbl=%0d", a, cnt, dbl, q_cnt, q_dbl);
    clk = 1;
    #1 $display("a=%0d cnt=%0d dbl=%0d q_cnt=%0d q_dbl=%0d", a, cnt, dbl, q_cnt, q_dbl);
    clk = 0; a = 4'd0;
    #1 $display("a=%0d cnt=%0d dbl=%0d q_cnt=%0d q_dbl=%0d", a, cnt, dbl, q_cnt, q_dbl);
    $finish;
  end
endmodule
)",
                  R"(a=7 cnt=3 dbl=6 q_cnt=x q_dbl=x
a=7 cnt=3 dbl=6 q_cnt=3 q_dbl=6
a=15 cnt=4 dbl=8 q_cnt=3 q_dbl=6
a=15 cnt=4 dbl=8 q_cnt=4 q_dbl=8
a=0 cnt=0 dbl=0 q_cnt=4 q_dbl=8
)");
}

TEST_CASE("store elision: static initializer") {
    // Block-local declaration initializers (static int n = 5;, static reg [3:0] m = 4'd9;) run once at time 0 then
    // read-modify-written per activation, in always @(a) and in always @*. LRM 6.21 (static initializer executes once
    // at the beginning of simulation; explicit `static` required when an initializer is given, `int svar2 = 2;` in a
    // procedural block is illegal), 6.8, 9.3.4, 9.4.2.2, 9.4.2.
    check_elision(R"(
module top;
  integer a;
  integer out, out2;
  reg [3:0] mo;
  always @(a) begin : blk
    static int n = 5;
    static reg [3:0] m = 4'd9;
    n = n + a;
    m = m - 1;
    out = n;
    mo = m;
  end
  always @* begin : blk2
    static int c = 100;
    c = c + a;
    out2 = c;
  end
  initial begin
    #1 a = 1;
    #1 $display("a=%0d out=%0d mo=%0d out2=%0d", a, out, mo, out2);
    a = 10;
    #1 $display("a=%0d out=%0d mo=%0d out2=%0d", a, out, mo, out2);
    a = 10;
    #1 $display("a=%0d out=%0d mo=%0d out2=%0d", a, out, mo, out2);
    a = 0;
    #1 $display("a=%0d out=%0d mo=%0d out2=%0d", a, out, mo, out2);
    $finish;
  end
endmodule
)",
                  R"(a=1 out=6 mo=8 out2=101
a=10 out=16 mo=7 out2=111
a=10 out=16 mo=7 out2=111
a=0 out=16 mo=6 out2=111
)");
}
