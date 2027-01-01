#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Lower.h"
#include "Refusal.h"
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

// Writes through a virtual interface handle (LRM 25.9) are writes of the member of
// the instance the handle names, so a force of that member overrides them (LRM
// 10.6.2). iverilog 13 does not parse virtual interfaces; each expected output is
// iverilog's on the same design with every `vb.` written as the instance's name.

// A package class method writing through its handle: lowered by the package's
// Lowerer, not the top's that forces the member.
TEST_CASE("force: suppresses a package class's write through a virtual interface") {
    constexpr std::string_view src = R"(
        interface bus;
            logic [7:0] q = 0;
        endinterface
        package pkg;
            class driver;
                virtual bus vb;
                function new(virtual bus h);
                    vb = h;
                endfunction
                task put(input logic [7:0] v);
                    vb.q <= v;
                endtask
            endclass
        endpackage
        module top;
            import pkg::*;
            bus b();
            initial begin
                static driver d = new(b);
                d.put(8'd5);
                force b.q = 8'hAA;
                #1 $display("q=%0d", b.q);
                d.put(8'd6);
                #1 $display("q=%0d", b.q);
                release b.q;
                d.put(8'd7);
                #1 $display("q=%0d", b.q);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "q=170\nq=170\nq=7\n");
}

// An interface more than one top instantiates, with a member one top forces: every
// instance of the type carries the state, so the other top's writes, through a handle
// and directly, land in its own unforced instance. Matches iverilog 13 on the same
// design with the handle accesses written as `b.`.
TEST_CASE("force: an interface member forced under one top, written under another") {
    constexpr std::string_view src = R"(
        interface bus;
            logic [7:0] q = 0;
            logic [7:0] r = 0;
        endinterface
        module top1;
            bus b();
            initial begin
                b.q <= 8'd1;
                force b.q = 8'hAA;
                #1 $display("top1 q=%0d", b.q);
            end
        endmodule
        module top2;
            bus b();
            virtual bus vb;
            initial begin
                vb = b;
                vb.q <= 8'd5;
                b.r <= 8'd6;
                #2 $display("top2 q=%0d r=%0d", b.q, b.r);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "top1 q=170\ntop2 q=5 r=6\n");
}

// A class static property is a variable (LRM 8.9), so a force overrides its writes
// until the release (LRM 10.6.2), and a procedural `assign` overrides them until the
// deassign (10.6.1), however a write names it: by the class or through an object
// handle. No oracle: iverilog 13 does not parse `C::s` as a force target; the expected
// values follow from 10.6.1 and 10.6.2.
TEST_CASE("force: a class static property, written by name and through a handle") {
    constexpr std::string_view src = R"(
        class C;
            static logic [7:0] s = 0;
            function void put(input logic [7:0] v);
                this.s = v;
            endfunction
            static function void set(input logic [7:0] v);
                s = v;
            endfunction
        endclass
        module top;
            C c = new;
            initial begin
                C::s = 8'd3;
                force C::s = 8'hAA;
                C::s = 8'd4;
                c.s = 8'd5;
                c.put(8'd6);
                c.s += 8'd1;
                C::set(8'd2);
                C::s <= 8'd3;
                #1 $display("s=%0d", C::s);
                release C::s;
                c.s = 8'd7;
                $display("s=%0d", C::s);
                assign C::s = 8'h55;
                c.s = 8'd8;
                #1 $display("s=%0d", C::s);
                deassign C::s;
                c.s += 8'd1;
                $display("s=%0d", C::s);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "s=170\ns=7\ns=85\ns=86\n");
}

// A declaration assignment is a procedural assignment (LRM 10.5), so a force in effect
// overrides it (10.6.2), here one its own initializer's function call made. `z` reads `y`
// before any process runs, initialized after it in declaration order, as iverilog does.
TEST_CASE("force: overrides the declaration initializer of the variable it forces") {
    CHECK(run_capture_finish(R"(
module t;
  int y = f();
  int z = y;
  function automatic int f();
    force y = 9;
    return 1;
  endfunction
  initial begin
    $display("%0d %0d", y, z);
    if (y == 77) force y = 9;
    $finish;
  end
endmodule
)") == "9 9\n");
}

// The order of static initializers is the tool's choice. Clotho initializes package variables
// before class statics, and a static that another initializer reads ahead of that reader. A
// `force` of the static changes neither.
TEST_CASE("force: a class static starts with its initializer's value") {
    CHECK(run_capture_finish(R"(
        package p;
          int x = 5;
          function int f(); return x + 1; endfunction
          class C;
            static int forced = f();
            static int plain = f();
          endclass
        endpackage
        module top;
          initial begin
            $display("%0d %0d", p::C::forced, p::C::plain);
            force p::C::forced = 9;
            #1 $display("%0d %0d", p::C::forced, p::C::plain);
          end
        endmodule
    )") == "6 6\n9 6\n");
    CHECK(run_capture_finish(R"(
        package p;
          class C;
            static function int next(); static int id = 10; id++; return id; endfunction
            static function int peek(); return kept.n; endfunction
            static function int kept(); static int n = 20; return n; endfunction
          endclass
          int first = C::next();
          int peeked = C::peek();
        endpackage
        module top;
          initial begin
            $display("%0d %0d %0d", p::first, p::C::next(), p::peeked);
            force p::C::next.id = 50;
            force p::C::kept.n = 60;
            #1 $display("%0d %0d", p::C::next(), p::C::peek());
          end
        endmodule
    )") == "11 12 20\n50 60\n");
}

// randomize() assigns the random variables of an object, and a static one is shared by every
// instance (LRM 18.4), so a force of it overrides the assignment (10.6.2). `rand` draws a
// value and `randc` takes the next of its permutation (18.4.2).
TEST_CASE("force: overrides randomize() of a static rand or randc property") {
    CHECK(run_capture_finish(R"(
class C;
  static rand bit [31:0] s;
  static randc bit [3:0] k;
endclass
module t;
  C c = new;
  int held, drawn, stepped;
  initial begin
    force C::s = 32'd7;
    force C::k = 4'd9;
    repeat (16) if (c.randomize() && C::s == 7 && C::k == 9) held++;
    release C::s;
    release C::k;
    repeat (16) if (c.randomize()) begin
      if (C::s != 7) drawn++;
      if (C::k != 9) stepped++;
    end
    $display("%0d %0d %0d", held, drawn != 0, stepped != 0);
    $finish;
  end
endmodule
)") == "16 1 1\n");
}

// A variable that a continuous assignment copies to an output port is held like any other
// (LRM 10.6.1, 10.6.2), whatever writes it and through however many copies it reaches the
// port, in each instance on its own. The `force` is in the module that declares the variable.
TEST_CASE("force: holds a variable that is copied to an output port") {
    CHECK(run_capture_finish(R"(
module writes(output logic [7:0] o);
  logic [7:0] s;
  event e;
  assign o = s;
  task automatic put();
    s = 8'd7;
  endtask
  initial begin
    s = 8'd1;
    force s = 8'd9;
    s = 8'd2;
    s <= 8'd3;
    s <= #1 8'd4;
    s <= @(e) 8'd5;
    put();
    #1 ->e;
    #1 $display("writes %0d %0d", s, o);
    release s;
    s = 8'd6;
    #1 $display("writes %0d %0d", s, o);
  end
endmodule

module between(output logic [7:0] o);
  writes u(o);
endmodule

module assigned(output logic [7:0] o);
  logic [7:0] s;
  assign o = s;
  initial begin
    #10 assign s = 8'd9;
    s = 8'd2;
    s <= 8'd3;
    #1 $display("assign %0d %0d", s, o);
    deassign s;
    s = 8'd6;
    #1 $display("assign %0d %0d", s, o);
  end
endmodule

module chain(output logic [7:0] o);
  logic [7:0] a, b;
  assign b = a;
  assign o = b;
  initial begin
    #20 force a = 8'd9;
    a = 8'd2;
    #1 $display("chain %0d %0d %0d", a, b, o);
    release a;
    a = 8'd6;
    #1 $display("chain %0d %0d %0d", a, b, o);
  end
endmodule

module comb(input logic [7:0] i, output logic [7:0] o);
  logic [7:0] s;
  always_comb s = i;
  assign o = s;
  initial begin
    #31 force s = 8'd9;
    #2 $display("comb %0d %0d", s, o);
    release s;
    #2 $display("comb %0d %0d", s, o);
  end
endmodule

module one_of_two(input logic en, output logic [7:0] o);
  logic [7:0] s;
  assign o = s;
  initial begin
    #40 if (en) force s = 8'd9;
    s = 8'd2;
  end
endmodule

module t;
  logic [7:0] a, b, c, d, e, f, i = 8'd1;
  between u1(a);
  assigned u2(b);
  chain u3(c);
  comb u4(i, d);
  one_of_two u5(1'b1, e);
  one_of_two u6(1'b0, f);
  initial begin
    #32 i = 8'd2;
    #2 i = 8'd5;
    #7 $display("ports %0d %0d %0d %0d %0d %0d", a, b, c, d, e, f);
    $finish;
  end
endmodule
)") == "writes 9 9\nwrites 6 6\nassign 9 9\nassign 6 6\nchain 9 9 9\nchain 6 6 6\ncomb 9 9\ncomb 5 5\n"
       "ports 6 6 6 5 9 2\n");
}

// A forced or procedurally assigned variable that drives an output port holds that variable
// alone (LRM 10.6): a write through a virtual interface handle (25.9) to the member of
// another instance updates it, however it is made.
TEST_CASE("force: a held variable on an interface member's port leaves the other instances free") {
    CHECK(run_capture_finish(R"(
interface I;
  logic v;
endinterface

module forced(output logic o);
  logic s;
  assign o = s;
  initial force s = 1'b1;
endmodule

module assigned(output logic o);
  logic s;
  assign o = s;
  initial assign s = 1'b1;
endmodule

class driver;
  virtual I h;
  function new(virtual I x);
    h = x;
  endfunction
  function void set(logic x);
    h.v = x;
  endfunction
  function void later(logic x);
    h.v <= x;
  endfunction
endclass

module t;
  I a(), b(), c();
  forced f(a.v);
  assigned g(b.v);
  initial begin
    virtual I h;
    driver d;
    h = c;
    d = new(c);
    #1 h.v = 1'b0;
    $display("%b %b %b", a.v, b.v, c.v);
    h.v <= 1'b1;
    #1 $display("%b %b %b", a.v, b.v, c.v);
    h.v <= #1 1'b0;
    #2 $display("%b %b %b", a.v, b.v, c.v);
    d.set(1'b1);
    $display("%b %b %b", a.v, b.v, c.v);
    d.later(1'b0);
    #1 $display("%b %b %b", a.v, b.v, c.v);
    $finish;
  end
endmodule
)") == "1 1 0\n1 1 1\n1 1 0\n1 1 1\n1 1 0\n");
}

// A `ref` port is the variable it is connected to (LRM 23.3.3.2), so a `force` or `assign` of
// the port holds that variable, and only it: an interface member, among its instances, or a
// package variable through two ports.
TEST_CASE("force: of a ref port holds the variable it is connected to") {
    CHECK(run_capture_finish(R"(
interface I;
  logic v;
endinterface

package p;
  logic x = 1'b0;
endpackage

module forces(ref logic r);
  initial force r = 1'b1;
endmodule

module assigns(ref logic r);
  initial assign r = 1'b1;
endmodule

module through(ref logic r);
  forces u(r);
endmodule

module t;
  I a(), b(), c();
  forces f(a.v);
  assigns g(b.v);
  through k(p::x);
  initial begin
    virtual I h;
    #1 h = a;
    h.v = 1'b0;
    h.v <= 1'b0;
    h = b;
    h.v = 1'b0;
    h.v <= #1 1'b0;
    h = c;
    h.v = 1'b0;
    p::x = 1'b0;
    p::x <= 1'b0;
    #2 $display("%b %b %b %b", a.v, b.v, c.v, p::x);
    h.v <= 1'b1;
    #1 $display("%b %b %b %b", a.v, b.v, c.v, p::x);
    $finish;
  end
endmodule
)") == "1 1 0 1\n1 1 1 1\n");
}

// As above, where the `ref` port that says a member is forced is under a later top than a
// write of another instance's member.
TEST_CASE("force: of a ref port under one top, and a handle write under another") {
    CHECK(run_capture_finish(R"(
interface I;
  logic v;
endinterface

module forces(ref logic r);
  initial force r = 1'b1;
endmodule

module first;
  I a();
  initial begin
    virtual I h;
    h = a;
    #1 h.v = 1'b0;
    $display("first %b", a.v);
    h.v <= 1'b1;
    #1 $display("first %b", a.v);
  end
endmodule

module second;
  I b();
  forces f(b.v);
  initial begin
    virtual I h;
    h = b;
    #3 h.v = 1'b0;
    h.v <= 1'b0;
    #1 $display("second %b", b.v);
  end
endmodule
)") == "first 0\nfirst 1\nsecond 1\n");
}

// Releasing a variable a continuous assignment drives reestablishes the assignment (LRM
// 10.6.2), however the assignment names it: as a member of an assignment pattern (10.9),
// an operand of a stream (11.4.14) or, through an object handle, a static property (8.9).
TEST_CASE("force: a release reestablishes a continuous assignment, however it names the variable") {
    CHECK(run_capture_finish(R"(
class C;
  static logic [7:0] s;
endclass
module t;
  typedef struct { int a; int b; } pair_t;
  typedef struct packed { logic [3:0] a; logic [3:0] b; } nibbles_t;
  pair_t p = '{1, 2};
  nibbles_t q = 8'h12;
  logic [3:0] m, n;
  logic [15:0] w = 16'h0102;
  logic [7:0] u, v, y = 1;
  int x, z;
  C c = new;
  assign '{x, z} = p;
  assign {>>{u, v}} = w;
  assign c.s = y;
  assign nibbles_t'{m, n} = q;
  initial begin
    #1 force x = 9;
    force m = 4'd9;
    force u = 8'd9;
    force C::s = 8'd9;
    p = '{3, 4};
    w = 16'h0304;
    y = 8'd2;
    q = 8'h34;
    #1 $display("%0d %0d %0d %0d %0d %0d %0d", x, z, u, v, C::s, m, n);
    release x;
    release m;
    release u;
    release C::s;
    #1 $display("%0d %0d %0d %0d %0d %0d %0d", x, z, u, v, C::s, m, n);
    $finish;
  end
endmodule
)") == "9 4 9 4 9 9 4\n3 4 3 4 2 3 4\n");
}

// Each member of an assignment-pattern lvalue is assigned (LRM 10.9), so a forced one
// keeps its value while the others take theirs (10.6.2), blocking or nonblocking, also
// beside a nonblocking assignment naming the variable itself.
TEST_CASE("force: a forced member of an assignment-pattern lvalue keeps its value") {
    CHECK(run_capture_finish(R"(
module t;
  typedef struct { int a; int b; } pair_t;
  pair_t p = '{1, 2};
  int x = 0, y = 0;
  initial begin
    force x = 7;
    '{x, y} = p;            $display("%0d %0d", x, y);
    p = '{3, 4};
    x <= 5;
    '{x, y} <= p;
    #1                      $display("%0d %0d", x, y);
    release x;
    '{x, y} = p;            $display("%0d %0d", x, y);
    p = '{8, 9};
    x <= 5;
    '{x, y} <= p;
    #1                      $display("%0d %0d", x, y);
    $finish;
  end
endmodule
)") == "7 2\n7 4\n3 4\n8 9\n");
}

// A force suppresses an update wherever the statement stands (LRM 10.6.2): in a branch
// inside a loop, as all a procedure does after its event, and through a virtual
// interface handle (25.9).
TEST_CASE("force: a forced variable written in a branch in a loop, last in a body and through a handle") {
    CHECK(run_capture_finish(R"(
interface bus;
  logic [7:0] q = 0;
endinterface
module t;
  bus b();
  virtual bus vb = b;
  logic [7:0] x = 0;
  event go;
  always @go x = 8'd9;
  task automatic write_odd();
    for (int i = 3; i < 6; i++) begin
      if (i[0]) begin
        x = 8'(i);
        vb.q = 8'(i);
      end
    end
  endtask
  initial begin
    #1 force x = 8'd1;
    force b.q = 8'd2;
    write_odd();
    -> go;
    #1 $display("%0d %0d", x, b.q);
    release x;
    release b.q;
    write_odd();
    $display("%0d %0d", x, b.q);
    -> go;
    #1 $display("%0d", x);
    $finish;
  end
endmodule
)") == "1 2\n5 5\n9\n");
}

// A procedural `assign` in a task that nothing calls takes no effect (LRM 10.6.1), also
// when a block forces its target.
TEST_CASE("force: a forced variable a task's uncalled procedural assign names") {
    CHECK(run_capture_finish(R"(
module t;
  int x;
  task tk; assign x = 5; endtask
  initial begin
    if ($test$plusargs("tk")) tk;
    force x = 1; release x; x = 2;
    $display("%0d", x);
    $finish;
  end
endmodule
)") == "2\n");
}

// release of a variable never forced is a legal no-op (LRM 10.6.2).
TEST_CASE("release: never-forced variable is a no-op") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] a;
            initial begin
                a = 8'd5;
                release a;
                #1 $display("a=%0d", a);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "a=5\n");
}

// -- Loud guards (the remaining force/assign gaps) --

// A port connection is "a continuous assignment from a local output expression to an outside
// net or variable" (LRM 4.9.6), so a force on the variable it drives overrides it and a release
// reestablishes it (LRM 10.6.2), like `assign v = child_net;`. The copy stored with no force
// gate and never woke on the force site: a child change landed over the force (a=1 at 14: v=1
// at 14 where the force of 12 holds z) and a release did not restore it (v stayed z). The
// child's own delay (`assign #5 y = a` in the child) is no different: the force is on the
// parent's variable, the copy is undelayed. Oracle: iverilog 13, byte-identical.
TEST_CASE("force: a variable an output port copies into takes the force, and the copy after release") {
    constexpr std::string_view change_under_force = R"(
        module sub(input logic a, output logic y);
            assign y = a;
        endmodule
        module m;
            logic a, v;
            sub u(.a(a), .y(v));
            always @(v) $display("%0t chg v=%b", $time, v);
            initial begin
                a = 0;
                #12 force v = 1'bz;
                #2 a = 1;
                #4 $strobe("%0t s v=%b", $time, v);
                #2 release v;
                #1 $strobe("%0t s v=%b", $time, v);
                #1 $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(change_under_force) == "0 chg v=0\n12 chg v=z\n18 s v=z\n20 chg v=1\n21 s v=1\n");

    constexpr std::string_view delayed_child = R"(
        module sub(input logic a, output logic y);
            assign #5 y = a;
        endmodule
        module m;
            logic a, v;
            sub u(.a(a), .y(v));
            always @(v) $display("%0t chg v=%b", $time, v);
            initial begin
                a = 0;
                #10 a = 1;
                #2 force v = 1'bz;
                #6 $strobe("%0t s v=%b", $time, v);
                #2 release v;
                #1 $strobe("%0t s v=%b", $time, v);
                #1 $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(delayed_child) == "5 chg v=0\n12 chg v=z\n18 s v=z\n20 chg v=1\n21 s v=1\n");

    // Only the release: the change landed before the force, and the force was released after
    // the child last changed, so nothing wakes the copy but the release itself.
    constexpr std::string_view release_only = R"(
        module sub(input logic a, output logic y);
            assign y = a;
        endmodule
        module m;
            logic a, v;
            sub u(.a(a), .y(v));
            always @(v) $display("%0t chg v=%b", $time, v);
            initial begin
                a = 0;
                #10 a = 1;
                #2 force v = 1'bz;
                #6 $strobe("%0t s v=%b", $time, v);
                #2 release v;
                #1 $strobe("%0t s v=%b", $time, v);
                #1 $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(release_only) == "0 chg v=0\n10 chg v=1\n12 chg v=z\n18 s v=z\n20 chg v=1\n21 s v=1\n");
}

// LRM 10.6.2, 11.5.1: a chain of constant selects refers to fixed bits of a net,
// through packed dimensions, members and ranges of either direction.
TEST_CASE("force: a chain of constant selects of a net forces and releases the bits it names") {
    CHECK(run_capture_finish(R"(
module top;
  typedef struct packed {logic [3:0] hi; logic [3:0] lo;} pair_t;
  typedef struct packed {logic [3:0] op; pair_t arg; logic [3:0] tail;} ins_t;
  typedef union packed {logic [7:0] b; pair_t p;} u_t;
  wire [1:0][1:0][3:0] m;
  wire ins_t n;
  wire u_t u;
  wire pair_t [1:0] a;
  wire [0:1][0:3] b;
  wire [4:11] c;
  wire [0:3][3:0] q;
  assign m = 16'h0;
  assign n = 16'h0;
  assign u = 8'h0;
  assign a = 16'h0;
  assign b = 8'h0;
  assign c = 8'h0;
  assign q = 16'h0;
  initial begin
    force m[1][0][2] = 1'b1;
    force m[0][1] = 4'ha;
    force n.arg.hi[1] = 1'b1;
    force n.arg[0] = 1'b1;
    force u.p.hi[2:1] = 2'b11;
    force a[1].lo[3] = 1'b1;
    force b[1][0] = 1'b1;
    force c[4 +: 3] = 3'b001;
    force c[11 -: 2] = 2'b10;
    force q[2 +: 2] = 8'h5a;
    #1 $display("%h %h %h %h %h %h %h", m, n, u, a, b, c, q);
    release m[1][0];
    release n.arg;
    release u.b[6];
    release a[1];
    release c[4:6];
    release q[2];
    $display("%h %h %h %h %h %h %h", m, n, u, a, b, c, q);
    $finish;
  end
endmodule
)") == "04a0 0210 60 0800 08 22 005a\n00a0 0000 20 0000 08 02 000a\n");
}

// LRM 10.6.2: a force takes the bits it names from the forces before it, and a
// release frees the bits it names, which take their drivers' value; the rest stay
// forced and keep following their right-hand side.
TEST_CASE("force: overlapping forces and releases of parts of them act on each bit") {
    CHECK(run_capture_finish(R"(
module top;
  logic [7:0] x = 8'hff;
  logic [3:0] y = 4'h0;
  logic [199:0] d = '0;
  wire [7:0] w;
  wire [199:0] z;
  assign w = 8'h00;
  assign z = d;
  initial begin
    force w = x;
    #1 $display("%h", w);
    force w[5:2] = y;
    #1 $display("%h", w);
    x = 8'h55;
    y = 4'h6;
    #1 $display("%h", w);
    release w[3:0];
    $display("%h", w);
    x = 8'haa;
    y = 4'h9;
    #1 $display("%h", w);
    release w[7:6];
    $display("%h", w);
    force z = '1;
    release z[131:4];
    #1 $display("%h", z);
    d = {100{2'b10}};
    #1 $display("%h", z);
    release z[199:100];
    #1 $display("%h", z);
    $finish;
  end
endmodule
)") == "ff\nc3\n59\n50\na0\n20\n"
       "fffffffffffffffff00000000000000000000000000000000f\n"
       "fffffffffffffffffaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaf\n"
       "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaf\n");
}

// LRM 11.5.1: a write outside the range of a select's base has no effect, so of
// a force reaching past a net, or past an element of one, only the bits that
// exist are forced, with the bits of the value that belong to them.
TEST_CASE("force: only the bits of a net select that exist are forced") {
    CHECK(run_capture_finish(R"(
module top;
  int calls = 0;
  function logic [1:0] f();
    calls++;
    return 2'b11;
  endfunction
  wire [7:0] hi, lo, off;
  wire [0:7] up;
  wire [1:0][7:0] p;
  wire [3:0] a [2];
  assign hi = 8'hff;
  assign lo = 8'hff;
  assign off = 8'hff;
  assign up = 8'hff;
  assign p = 16'h0;
  initial begin
    force hi[9:6] = 4'b0001;
    force lo[1:-2] = 4'b0110;
    force up[6:9] = 4'b0110;
    force p[0][9:6] = 4'hf;
    force off[9:8] = f();
    force p[2] = {4{f()}};
    force off[1'bx] = 1'b0;
    force a[2] = {2{f()}};
    release off[9:8];
    release a[2];
    #1 $display("%h %h %h %h %h %b %b %0d", hi, lo, off, up, p, a[0], a[1], calls);
    release hi[7:6];
    release lo[3:-4];
    release up;
    release p[0];
    $display("%h %h %h %h", hi, lo, up, p);
    $finish;
  end
endmodule
)") == "7f fd ff fd 00c0 zzzz zzzz 3\nff ff ff 0000\n");
}

// LRM 10.6.2: bits, parts and members of the elements of an unpacked net, and of
// a net of an unpacked struct, while its drivers keep driving the rest: an
// assignment, a declaration's, the ports of an instance and of an array of them.
TEST_CASE("force: a part of an unpacked net is forced over its drivers") {
    CHECK(run_capture_finish(R"(
module drv(output [7:0] o, input [7:0] i);
  assign o = i;
endmodule
module top;
  typedef struct packed {logic [3:0] hi; logic [3:0] lo;} pair_t;
  typedef struct {logic [7:0] a; logic [7:0] b;} us_t;
  logic [7:0] d = 8'h00;
  wire [7:0] v [2];
  wire pair_t p [0:1];
  wire us_t s;
  wire [7:0] m [2][3];
  wire [7:0] o [3];
  assign v[0] = d;
  assign v[1] = d;
  assign p[0] = d;
  assign p[1] = d;
  assign s.a = d;
  drv u (s.b, d);
  drv us [2] (o[0:1], d);
  drv u2 (o[2], d);
  task show;
    $display("%h %h %h %h %h %h | %h %h %h", v[0], v[1], p[0], p[1], s.a, s.b, o[0], o[1], o[2]);
  endtask
  always @(v[0]) $display("v0 %h", v[0]);
  initial begin
    #1 force v[0][7:6] = 2'b01;
    force v[1][3] = 1'b1;
    force p[1].hi[1] = 1'b1;
    force s.a[1] = 1'b1;
    force m[1][2][4] = 1'b1;
    force o[1][7:4] = 4'hf;
    force o[2] = 8'h99;
    #1 show;
    $display("%b %b %b", m[1][2], m[1][1], m[0][2]);
    d = 8'h05;
    #1 show;
    release v[1];
    release p[1].hi;
    release s.a;
    release o;
    #1 show;
    $finish;
  end
endmodule
)") == "v0 00\nv0 40\n"
       "40 08 00 20 02 00 | 00 f0 99\n"
       "zzz1zzzz zzzzzzzz zzzzzzzz\n"
       "v0 45\n"
       "45 0d 05 25 07 05 | 05 f5 99\n"
       "45 05 05 05 05 05 | 05 05 05\n");
}

// The resolver of an unpacked net builds the net's whole value, which for a large
// one the stack does not hold.
TEST_CASE("force: a bit of a large unpacked net") {
    CHECK(run_capture_finish(R"(
module top;
  logic [31:0] d = 5;
  wire [31:0] s [600000];
  assign s[3] = d;
  initial begin
    force s[1][7] = 1'b1;
    #1 d = 6;
    #1 $display("%h %b", s[3], s[1]);
    $finish;
  end
endmodule
)") == "00000006 zzzzzzzzzzzzzzzzzzzzzzzz1zzzzzzz\n");
}

// LRM 10.6.2, 10.3.3: with a net delay or a delayed driver, the bits a release
// frees take their drivers' value and the others stay forced.
TEST_CASE("force: a release of part of a forced net with a delay") {
    CHECK(run_capture_finish(R"(
module top;
  logic [7:0] d = 8'h00;
  wire [7:0] #5 w = d;
  wire [7:0] #5 n;
  assign n = d;
  initial begin
    #10 force w[3:0] = 4'hf;
    force n[3:0] = 4'hf;
    $display("%h %h", w, n);
    #1 d = 8'h55;
    #10 $display("%h %h", w, n);
    d = 8'haa;
    #1 release w[1:0];
    release n[1:0];
    $display("%h %h", w, n);
    #10 $display("%h %h", w, n);
    release w;
    release n;
    $display("%h %h", w, n);
    $finish;
  end
endmodule
)") == "0f 0f\n5f 5f\n5d 5e\nae ae\naa aa\n");
}

// LRM 10.6.2, 23.3.3: a force of, and an output port onto, a 2-state member of a
// 4-state net.
TEST_CASE("force: a 2-state member of a net takes a force and a port") {
    CHECK(run_capture_finish(R"(
module src (output logic o, input logic i);
  assign o = i;
endmodule
module top;
  logic [1:0] d = 2'b00;
  logic a = 1'b1;
  wire struct packed {bit b; logic l;} s, t;
  wire struct packed {bit [3:0] b; logic [3:0] l;} r;
  assign s = d;
  assign r = 8'h00;
  src u (.o(t.b), .i(a));
  initial begin
    #1 $display("%b %b", t, t.b);
    force s.b = 1'b1;
    force r.b = 5;
    #1 $display("%b %h", s, r);
    d = 2'b01;
    a = 1'b0;
    #1 $display("%b %b", s, t);
    release s.b;
    force t.b = 1'b1;
    #1 $display("%b %b", s, t);
    release t.b;
    $display("%b", t);
    $finish;
  end
endmodule
)") == "1z 1\n10 50\n11 0z\n01 1z\n0z\n");
}

// `force a = '{..}` of a whole unpacked net array registered a force site as wide as
// ONE element, so it forced element 0 with a garbled value and left the rest
// (a=0xx1 xxxx where the LRM gives 0011 0101). iverilog 13 asserts on it. The
// target is refused, like a force of a select of an unpacked array.
TEST_CASE("force of a whole unpacked net array is rejected") {
    const std::string err = lower_error(R"(
        module m;
            wire [3:0] a [0:1];
            initial begin
                #1 force a = '{4'h3, 4'h5};
                #1 release a;
            end
        endmodule)");
    CHECK(err.find("force is only supported on a whole variable/net") != std::string::npos);
}

// A force ahead of the instance it names is known when the instance's delayed drivers are
// lowered, so it holds their updates too.
TEST_CASE("force: a hierarchical force ahead of its instance holds a delayed assign and gate") {
    CHECK(run_capture_finish(R"(
        module sub(input logic a); logic v, y; assign #5 v = a; and #5 g (y, a, a); endmodule
        module tb;
            logic a = 1'b1;
            initial begin
                #1 force s.v = 1'b0; force s.y = 1'b0;
                #9 $display("%b%b", s.v, s.y);
                release s.v; release s.y;
                #1 $display("%b%b", s.v, s.y);
                $finish;
            end
            sub s(a);
        endmodule)") == "00\n11\n");
}

// A force into another top-level module is a cross-top hierarchical reference, which each top
// lowering its own signals cannot resolve (docs/TODO.md): refused, saying so, never lost.
TEST_CASE("force: a target in another top-level module is rejected") {
    for (const std::string_view order : { "module t1; logic a = 1; logic v; assign v = a; endmodule\n"
                                          "module t2; initial begin #1 force t1.v = 1'b0; release t1.v; end endmodule",
                                          "module t2; initial begin #1 force t1.v = 1'b0; release t1.v; end endmodule\n"
                                          "module t1; logic a = 1; logic v; assign v = a; endmodule" }) {
        const std::string err = lower_error(order);
        CHECK_MESSAGE(err.find("cross-top hierarchical reference") != std::string::npos, err);
    }
}

// A `force` inside a task or function is not seen by the scan of the procedural blocks that
// registers the force sites. A net site is registered per force statement, so a net forced in
// a subroutine has none, even when a procedural block forces the same net; a variable is
// forceable when some block forces it, so a variable forced only in a subroutine is not.
// Each is refused with the message that says so rather than run with the force lost
// (docs/TODO.md "`force` inside a task or function"). No oracle: the LRM allows the force
// anywhere a statement is.
TEST_CASE("force: a force inside a task or function that no procedural block registers is rejected") {
    for (const std::string_view src :
         { "module m; logic v; task automatic t(); force v = 1'b0; endtask initial t(); endmodule",
           "module m; logic v; function automatic void f(); force v = 1'b0; endfunction initial f(); endmodule",
           "module m; wire w; task automatic t(); force w = 1'b0; endtask initial t(); endmodule",
           "module m; wire w; task automatic t(); force w = 1'b0; endtask\n"
           "initial begin t(); force w = 1'b1; release w; end endmodule" }) {
        const std::string err = lower_error(src);
        CHECK_MESSAGE(err.find("inside a task or function") != std::string::npos, err, " for ", src);
    }
}

// The boundary of that refusal: a variable that a procedural block also forces is forceable, so
// the force inside the task is exact. LRM 10.6.2: the force holds 0 until the release, which
// reestablishes the continuous assignment (a=1).
TEST_CASE("force: a variable forced in a task and in a procedural block takes both") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 1, v;
            assign v = a;
            task automatic t(); force v = 1'b0; endtask
            initial begin
                #1 t();
                #1 $display("v=%b", v);
                release v;
                #1 $display("v=%b", v);
                $finish;
            end
            initial begin #10 force v = 1'b1; release v; end
        endmodule)";
    CHECK(run_capture_finish(src) == "v=0\nv=1\n");
}

// LRM 10.6.2, 6.3.1: the member takes and keeps values of its own type, bit, with the struct
// forced or not.
TEST_CASE("force: a 2-state member of a 4-state packed struct is written before and after") {
    CHECK(run_capture_finish(R"(
module t;
  struct packed { logic [3:0] a; bit [3:0] b; } s;
  logic [3:0] c;
  initial begin
    s = 8'h12;
    s.b = 5;            $display("%h", s);
    {s.b, c} = 8'h34;   $display("%h %h", s, c);
    {s.b, c} += 1;      $display("%h %h", s, c);
    force s = 8'h77;
    s.b = 1; {s.b, c} = 8'h29; $display("%h %h", s, c);
    release s;
    s.b = 1;            $display("%h", s);
    $finish;
  end
endmodule
)") == "15\n13 4\n13 5\n77 9\n71\n");
}

// LRM 10.6.1, 10.6.2: each operand of a concatenation is overridden and released on its own,
// and the force executed last has each variable and bit.
TEST_CASE("force: the operands of a forced concatenation are overridden and released one by one") {
    CHECK(run_capture_finish(R"(
module top;
  logic [3:0] a, b;
  logic [7:0] x = 8'h12, y = 8'h34;
  wire [3:0] w;
  wire v;
  assign w = 4'b0000;
  assign v = 1'b0;

  initial begin
    force {a, b} = x;
    force b = 4'h7;
    x = 8'h56;
    #1 $display("%h %h", a, b);
    force {b, a} = y;
    y = 8'h89;
    x = 8'hab;
    #1 $display("%h %h", a, b);
    release b;
    y = 8'hcd;
    #1 $display("%h %h", a, b);

    force {w[3:2], v, w[1:0]} = 5'b11111;
    #1 $display("%b %b", w, v);
    force w[2:1] = 2'b00;
    #1 $display("%b %b", w, v);
    release {w[1:0], v};
    #1 $display("%b %b", w, v);
    release {w[3:2]};
    #1 $display("%b %b", w, v);
    $finish;
  end
endmodule
)") == "5 7\n9 8\nd 8\n1111 1\n1001 1\n1000 0\n0000 0\n");
}

// LRM 10.6.2: a force overrides an `assign`, and a release reestablishes the `assign` that
// is active on the variable, operand by operand.
TEST_CASE("force: a release reestablishes the assign of a concatenation") {
    CHECK(run_capture_finish(R"(
module top;
  logic [3:0] p, q;
  logic [7:0] x = 8'h12;

  initial begin
    force p = 4'hf;
    assign {p, q} = x;
    #1 $display("%h %h", p, q);
    x = 8'h34;
    #1 $display("%h %h", p, q);
    release p;
    #1 $display("%h %h", p, q);
    force {p, q} = 8'h99;
    x = 8'h56;
    #1 $display("%h %h", p, q);
    release {p, q};
    #1 $display("%h %h", p, q);
    deassign {p, q};
    x = 8'h78;
    #1 $display("%h %h", p, q);
    $finish;
  end
endmodule
)") == "f 2\nf 4\n3 4\n9 9\n5 6\n5 6\n");
}

// LRM 10.6: the right-hand side of one statement is evaluated once when it executes, before
// a target is written, and once for each change while a target is still held.
TEST_CASE("force: the right-hand side of a concatenation is evaluated once for all of it") {
    CHECK(run_capture_finish(R"(
module top;
  logic [3:0] a = 4'h1, b = 4'h2;
  logic [7:0] x = 8'h12;
  int calls = 0;
  function automatic logic [7:0] f(input logic [7:0] v);
    calls++;
    return v;
  endfunction

  initial begin
    force {a, b} = {b, 4'h0};
    $display("%h %h", a, b);
    #1 force {a, b} = f(x);
    #1 $display("%h %h %0d", a, b, calls);
    x = 8'h34;
    #1 $display("%h %h %0d", a, b, calls);
    release a;
    x = 8'h56;
    #1 $display("%h %h %0d", a, b, calls);
    release b;
    x = 8'h78;
    #1 $display("%h %h %0d", a, b, calls);
    assign {a, b} = f(x);
    #1 $display("%h %h %0d", a, b, calls);
    x = 8'h9a;
    #1 $display("%h %h %0d", a, b, calls);
    $finish;
  end
endmodule
)") == "2 0\n1 2 1\n3 4 2\n3 6 3\n3 6 3\n7 8 4\n9 a 5\n");
}

// Each instance holds its own force of its concatenation.
TEST_CASE("force: a concatenation in two instances of a module") {
    CHECK(run_capture_finish(R"(
module sub (input logic [7:0] x, input logic frees);
  logic [3:0] a, b;
  initial begin
    force {a, b} = x;
    #2 if (frees) release a;
  end
endmodule
module top;
  logic [7:0] x = 8'h12, y = 8'h34;
  sub u (.x(x), .frees(1'b1));
  sub v (.x(y), .frees(1'b0));
  initial begin
    #1 $display("%h%h %h%h", u.a, u.b, v.a, v.b);
    #2 x = 8'h56;
    y = 8'h78;
    #1 $display("%h%h %h%h", u.a, u.b, v.a, v.b);
    $finish;
  end
endmodule
)") == "12 34\n16 78\n");
}

// LRM 13.3.1, 13.4.2, 10.6.2: a formal of a static task or function is a static
// variable, so it may appear on the right-hand side of `force` and procedural `assign`.
TEST_CASE("force: static subroutine formal on the right-hand side") {
    // Issue #1110: static task formal.
    CHECK(run_capture_finish(R"(
        module top;
          logic [7:0] x = 1;
          task f(logic [7:0] k); force x = k; endtask
          initial begin force x = 2; f(9); #1 $display("%0d", x); end
        endmodule
    )") == "9\n");

    // Reentry updates the static formal, so the active force tracks the new value.
    CHECK(run_capture_finish(R"(
        module top;
          logic [7:0] x = 1;
          task f(bit do_force, logic [7:0] k); if (do_force) force x = k; endtask
          initial begin
            force x = 2;
            f(1, 9);
            #1 $display("%0d", x);
            f(0, 4);
            #1 $display("%0d", x);
          end
        endmodule
    )") == "9\n4\n");

    // Static function, output formal, wide vector, 4-state, packed struct, and wait.
    CHECK(run_capture_finish(R"(
        module top;
          typedef struct packed { logic [3:0] a; logic [3:0] b; } s_t;
          logic [7:0] x = 1, y = 0, z = 0;
          logic [127:0] w = 0;
          logic [3:0] ps = 0;
          function void ff(logic [7:0] k); force x = k; endfunction
          task fout(output logic [7:0] k); k = 8'b10xz_0101; force y = k; endtask
          task fwait(logic [7:0] k); force z = k; #2 k = 5; #2 $display("in %0d", z); endtask
          task fwide(logic [127:0] k); force w = k; endtask
          task fstruct(s_t k); force ps = k.a; endtask
          task fnever(logic [7:0] k); force x = k; endtask
          initial begin
            force x = 2; force y = 2; force z = 2; force w = 2; force ps = 2;
            ff(9);
            fout(z);
            fwait(7);
            fwide(128'h1234_5678_9abc_def0_0000_0000_0000_0009);
            fstruct('{4'd6, 4'd3});
            if (0) fnever(99);
            #1 $display("%0d %b %0h %0d", x, y, w, ps);
          end
        endmodule
    )") == "in 5\n9 10xz0101 123456789abcdef00000000000000009 6\n");

    // Procedural continuous `assign` on a static task formal.
    CHECK(run_capture_finish(R"(
        module top;
          logic [7:0] x = 1;
          task f(logic [7:0] k); assign x = k; endtask
          initial begin if (x == 99) assign x = 2; f(9); #1 $display("%0d", x); end
        endmodule
    )") == "9\n");

    // Package static task formal.
    CHECK(run_capture_finish(R"(
        package p;
          logic [7:0] x = 1;
          task f(logic [7:0] k); force x = k; endtask
        endpackage
        module top;
          initial begin force p::x = 2; p::f(9); #1 $display("%0d", p::x); end
        endmodule
    )") == "9\n");

    // Interface array called through a virtual interface (two instances).
    CHECK(run_capture_finish(R"(
        interface ifc;
          logic [7:0] m = 0, n = 1;
          initial if (m == 99) force n = 5;
          task fo(logic [7:0] k); force n = k; endtask
        endinterface
        module top;
          ifc arr[2]();
          virtual ifc v;
          initial begin
            v = arr[0]; v.fo(3);
            v = arr[1]; v.fo(7);
            #1 $display("%0d %0d", arr[0].n, arr[1].n);
          end
        endmodule
    )") == "3 7\n");
}

// A `ref` port connected to an input port variable is that variable (LRM 23.3.3.2), so a force
// through it is one of an input port, which is refused (#1626). It never reaches the variable
// the input port is connected to, which the port assigns (LRM 4.9.6).
TEST_CASE("force: of a ref port on an input port variable is rejected") {
    const std::string err = lower_error(R"(
        module forces(ref int p);
            initial force p = 99;
        endmodule
        module m(input int i);
            forces f(i);
        endmodule
        module t;
            int v = 1;
            m x(v);
        endmodule)");
    CHECK(err.find("force on an input or inout port variable is not supported") != std::string::npos);
}
