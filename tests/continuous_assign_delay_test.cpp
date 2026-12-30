#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Lower.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a design that ends via $finish and return its stdout. The simulation
// gets a process of its own (Subprocess.h explains why $finish cannot share
// the runner's); lowering here as well is what reports a broken source.
std::string run_capture_finish(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    return test::run_design_subprocess(source);
}

std::string lower_error(std::string_view source) {
    const LowerResult r = lower_text(source);
    return r.ok ? std::string{} : r.diagnostic_text();
}

} // namespace

// LRM 9.4.1: a delay that evaluates to an unknown value "shall be interpreted as
// zero delay". 10.3.3 does not repeat it for a continuous assignment's delay, which
// takes the same delay_value (see scaled_delay), so any x or z bit zeroes it: with
// `D = 4'b1x01` the assignments below waited 9 and now update in the same instant
// (the NBA region of t=10, seen at t=11), as a delay of 0 does. A net-declaration
// assignment (`wire #D w = a`) is one too. Byte-identical to iverilog 13.
TEST_CASE("inertial CA delay: a delay with an x or z bit is a zero delay") {
    constexpr std::string_view src = R"(
        `timescale 1ns/1ns
        module m;
            localparam logic [3:0] D = 4'b1x01;
            logic [3:0] dx = 4'b1x01;
            logic a;
            wire wa, wv;
            assign #D  wa = a;
            assign #dx wv = a;
            wire #D wd = a;
            initial begin
                a = 0;
                #10 a = 1;
                #1  $display("t=%0t wa=%b wv=%b wd=%b", $time, wa, wv, wd);
                #30 $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "t=11 wa=1 wv=1 wd=1\n");
}

// LRM 10.3.3: the target is not written before the first delayed value arrives, so a member
// keeps its default (7.2.2), and the bits of a net that the assignment drives are x while the
// others are z (6.5).
TEST_CASE("inertial CA delay: a select or concatenation target keeps its value until the first delivery") {
    CHECK(run_capture_finish(R"(
module m;
  typedef struct { logic [3:0] a = 4'h9; logic [3:0] b; } pair_t;
  pair_t p;
  logic [7:0] x = 8'h12;
  logic [3:0] c, d;
  wire [3:0] w;
  assign #5 p.a = 4'h0;
  assign #5 w[2:1] = x[1:0];
  assign #5 {c, d} = x;
  initial begin
    #1 $display("%h %b %h%h", p.a, w, c, d);
    #5 $display("%h %b %h%h", p.a, w, c, d);
    $finish;
  end
endmodule
)") == "9 zxxz xx\n0 z10z 12\n");
}

// LRM 10.3.3 steps a to d, over the whole right-hand side: a pulse shorter than the delay
// does not arrive, and each new value restarts the delay. The delay is inertial for every
// type of value, so for a stream of targets, an array and a structure with a string and a
// real member too.
TEST_CASE("inertial CA delay: a short pulse does not reach a stream, array or structure target") {
    CHECK(run_capture_finish(R"(
module m;
  typedef struct { int n; string s; real r; } rec_t;
  logic [7:0] x = 8'h12;
  logic [3:0] hi, lo;
  logic [3:0] v [2], src [2] = '{1, 2};
  rec_t st, ss = '{1, "a", 1.5};
  int v_events = 0, s_events = 0, hi_events = 0;
  assign #5 {>>{hi, lo}} = x;
  assign #5 v = src;
  assign #5 st = ss;
  always @(v[0]) v_events++;
  always @(st.s) s_events++;
  always @(hi) hi_events++;
  task show;
    $display("%0d %h%h %p %p", $time, hi, lo, v, st);
  endtask
  initial begin
    #6 show;
    x = 8'hff; src[0] = 9; ss.s = "zz";
    #3 x = 8'h12; src[0] = 1; ss.s = "a";
    #10 show;
    x = 8'h34; ss.r = 2.5;
    #3 x = 8'h56; src[1] = 7; ss.n = 2;
    #4 show;
    #2 show;
    $display("%0d %0d %0d", v_events, s_events, hi_events);
    $finish;
  end
endmodule
)") == "6 12 '{1, 2} '{n:1, s:\"a\", r:1.5}\n"
       "19 12 '{1, 2} '{n:1, s:\"a\", r:1.5}\n"
       "26 12 '{1, 2} '{n:1, s:\"a\", r:1.5}\n"
       "28 56 '{1, 7} '{n:2, s:\"a\", r:2.5}\n"
       "1 1 2\n");
}

// LRM 10.3.3 step b: a change of an operand that leaves the value as it was does not restart
// the delay, whatever the type of the value.
TEST_CASE("inertial CA delay: an unchanged string, real or structure does not restart the delay") {
    CHECK(run_capture_finish(R"(
module m;
  typedef struct { logic [3:0] x; real r; } pair_t;
  function automatic pair_t f(input int v);
    pair_t made;
    made.x = v > 0 ? 4'd1 : 4'd0;
    made.r = 2.0;
    return made;
  endfunction
  function automatic string g(input int v);
    return v > 0 ? "y" : "n";
  endfunction
  int i = 0;
  pair_t p;
  string s;
  real r;
  assign #10 p = f(i);
  assign #10 s = g(i);
  assign #10 r = i > 0 ? 3.5 : 0.5;
  initial begin
    #20 i = 1;
    #4 i = 2;
    #5 $display("%h %s %.1f", p.x, s, r);
    #2 $display("%h %s %.1f", p.x, s, r);
    $finish;
  end
endmodule
)") == "0 n 0.5\n1 y 3.5\n");
}

// A net declaration assignment is a continuous assignment (LRM 10.3.1): its delay applies to
// an unpacked net too.
TEST_CASE("inertial CA delay: an unpacked net, and an element of one") {
    CHECK(run_capture_finish(R"(
module m;
  logic [3:0] a = 4'h5;
  wire struct { logic [3:0] x; logic [3:0] y; } #5 sn = '{4'h1, 4'h2};
  wire [3:0] el [2];
  assign #5 el[1] = a;
  initial begin
    #1 $display("%h%h %h", sn.x, sn.y, el[1]);
    #5 $display("%h%h %h", sn.x, sn.y, el[1]);
    $finish;
  end
endmodule
)") == "xx x\n12 5\n");
}

// The same for an unpacked array net, from a pattern and from a variable.
TEST_CASE("inertial CA delay: an unpacked array net declaration assignment") {
    CHECK(run_capture_finish(R"(
module m;
  logic [3:0] src [2] = '{4'h5, 4'h6};
  wire [3:0] #5 p [2] = '{4'h1, 4'h2};
  wire [3:0] #5 q [2] = src;
  initial begin
    #1 $display("%p %p", p, q);
    #5 $display("%p %p", p, q);
    src[1] = 4'h7;
    #3 $display("%p", q);
    #3 $display("%p", q);
    $finish;
  end
endmodule
)") == "'{x, x} '{x, x}\n'{1, 2} '{5, 6}\n'{5, 6}\n'{5, 7}\n");
}

// LRM 10.3.3 b, c for the types that are compared by their value: a class handle, a virtual
// interface, a union and a structure holding them. An evaluation that changes nothing does
// not restart the delay, and a return to the target's value schedules nothing.
TEST_CASE("inertial CA delay: handles and unions are compared by value") {
    CHECK(run_capture_finish(R"(
interface bus; int v = 7; endinterface
module m;
  class C; int v; function new(int x); v = x; endfunction endclass
  typedef union { logic [7:0] a; logic [3:0] b; } un_t;
  typedef struct { C h; virtual bus i; } pair_t;
  bus b1(), b2();
  C one, two, h, o;
  pair_t p, po;
  un_t u, uo;
  virtual bus vi, vo;
  assign #5 o = h;
  assign #5 po = p;
  assign #5 uo = u;
  assign #5 vo = vi;
  initial begin
    one = new(1); two = new(2); b1.v = 3; b2.v = 4;
    #10 h = one; p = '{one, b1}; u.a = 8'h11; vi = b1;
    repeat (3) #2 begin h = one; p = '{one, b1}; u.a = 8'h11; vi = b1; end
    #0 $display("%0d %0d %h %0d", o.v, po.h.v, uo.a, vo.v);
    #4 $display("%0d %0d %h %0d", o.v, po.h.v, uo.a, vo.v);
    h = two; p = '{two, b2}; u.a = 8'h22; vi = b2;
    #2 h = one; p = '{one, b1}; u.a = 8'h11; vi = b1;
    #4 $display("%0d %0d %h %0d", o.v, po.h.v, uo.a, vo.v);
    $finish;
  end
endmodule
)") == "1 1 11 3\n1 1 11 3\n1 1 11 3\n");
}

// LRM 10.3.3 b to d: an array concatenation of the wrong size (7.6) gives no value, so it
// schedules nothing, and an update already pending arrives.
TEST_CASE("inertial CA delay: a concatenation of the wrong size schedules nothing") {
    CHECK(run_capture_finish(R"(
module m;
  int q [$] = '{8, 9};
  int o [2];
  assign #5 o = {q};
  initial begin
    #2 q = '{1};
    #5 $display("%p", o);
    $finish;
  end
endmodule
)") == "'{8, 9}\n");
}

// LRM 10.3.3 c, 28.16: a delay of zero is inertial too, so an update that is released and then
// descheduled in the same time step is not made.
TEST_CASE("inertial CA delay: a zero delay drops a descheduled update") {
    CHECK(run_capture_finish(R"(
module m;
  logic i, a, sel [2];
  wire #0 n;
  string si, s;
  int d = 0;
  assign #0 a = i;
  assign #(d) sel[1] = i;
  assign #0 s = si;
  assign n = i;
  initial begin
    i = 1; si = "one";
    #10 i = 0; si = "zero";
    #0 i = 1; si = "one";
    #5 $display("%b %b %b %s", a, sel[1], n, s);
    $finish;
  end
endmodule
)") == "1 1 1 one\n");
}

// Each instance has its own delay and its own pending value.
TEST_CASE("inertial CA delay: a concatenation and an array target in two instances") {
    CHECK(run_capture_finish(R"(
module sub #(parameter int D = 1) (input logic [7:0] x);
  logic [3:0] a, b;
  logic [3:0] m [2], n [2];
  assign #D {a, b} = x;
  assign m = '{x[7:4], x[3:0]};
  assign #D n = m;
endmodule
module top;
  logic [7:0] x = 8'h12, y = 8'h34;
  sub #(3) u (.x(x));
  sub #(6) v (.x(y));
  initial begin
    #4 $display("%h%h %h%h %p %p", u.a, u.b, v.a, v.b, u.n, v.n);
    #3 $display("%h%h %h%h %p %p", u.a, u.b, v.a, v.b, u.n, v.n);
    $finish;
  end
endmodule
)") == "12 xx '{1, 2} '{x, x}\n12 34 '{1, 2} '{3, 4}\n");
}

// The delayed store has no force gate (LRM 10.6.2), for any operand of the target.
TEST_CASE("inertial CA delay: a force of an operand of the target is rejected") {
    const std::string err = lower_error(R"(
        module m; logic a, b; logic [1:0] x; assign #5 {a, b} = x; initial force b = 1'b0; endmodule)");
    CHECK(err.find("continuous assignment delay on a force-target variable") != std::string::npos);
}

// TODO: a delayed value whose size is computed, which the hidden signals do not hold.
TEST_CASE("inertial CA delay: a stream of dynamically sized operands into a stream is rejected") {
    const std::string err = lower_error(R"(
        module m; byte q [$]; logic [7:0] a, b; assign #5 {>>{a, b}} = {<<{q}}; endmodule)");
    CHECK(err.find("dynamically sized operands") != std::string::npos);
}
