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

// A synchronous drive assigns its signal in the Re-NBA region of its clocking event (LRM
// 14.16), so a force in effect then overrides it (10.6.2), whenever the drive statement ran.
// A release reestablishes nothing: the drive happened once (14.16.2), and the variable holds
// the forced value until it is assigned again.
TEST_CASE("force: overrides a clocking block drive that matures while it is in effect") {
    CHECK(run_capture_finish(R"(
module t;
  bit clk = 0;
  logic [7:0] v = 0;
  always #5 clk = ~clk;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial begin
    @(cb);
    force v = 8'hAA;
    cb.v <= 8'd1;
    #1 $display("%0d", v);
    release v;
    @(cb);
    #1 $display("%0d", v);
    cb.v <= 8'd2;
    force v = 8'hBB;
    @(cb);
    #1 $display("%0d", v);
    cb.v <= 8'd3;
    release v;
    @(cb);
    #1 $display("%0d", v);
    $finish;
  end
endmodule
)") == "170\n170\n187\n3\n");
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
  int held, changed;
  initial begin
    force C::s = 32'd7;
    force C::k = 4'd9;
    repeat (16) if (c.randomize() && C::s == 7 && C::k == 9) held++;
    release C::s;
    release C::k;
    repeat (16) if (c.randomize() && (C::s != 7 || C::k != 9)) changed++;
    $display("%0d %0d", held, changed != 0);
    $finish;
  end
endmodule
)") == "16 1\n");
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

// A delayed continuous assignment (`assign #5 v = a`) commits its value from the
// timing wheel straight into the variable, and the commit carries no force gate, so
// the value landed over an active force: v=1 at 15 where the force taken at 12 holds
// z until the release at 20 (LRM 10.6.2; iverilog 13 holds z). What the release then
// does is not settled either: 10.6.2 says it "shall reestablish that assignment and
// schedule a reevaluation in the continuous assignment's scheduling region", and
// 10.3.3 delays an assignment's update by its delay. Refused rather than guessed.
// A net with a delayed driver is unaffected: its driver stores into a slot that the
// resolver folds under the force.
TEST_CASE("a delayed continuous assignment to a forced variable is rejected") {
    constexpr std::string_view src = R"(
        module m;
            logic a, v;
            assign #5 v = a;
            initial begin force v = 1'bz; release v; end
        endmodule)";
    CHECK(lower_error(src).find("continuous assignment delay on a force-target variable") != std::string::npos);
}

// A gate output on a variable (LRM 10.3: "Variables can only be driven by one continuous
// assignment or by one primitive output") stored with no force gate, delayed or not, so its
// value landed over an active force (`and g (y, a, b)`, b=1 at 13, force y=z at 11: y=1 at 13
// where the force holds z) and a release did not restore it (y stayed z, not the gate's 1).
// Refused rather than gated: 10.6.2 lists what a force on a variable overrides ("a procedural
// assignment, continuous assignment or an assign procedural continuous assignment") and which
// driver a release reestablishes ("a continuous assignment"), and names no primitive output in
// either, so what a release does with the gate is open. iverilog 13 refuses a primitive driving
// a variable at all, so there is no oracle. The same gate on a NET is exact: the resolver folds
// it under the force.
TEST_CASE("a gate or switch output on a forced variable is rejected") {
    for (const std::string_view gate : { "and g (y, a, b);",
                                         "and #3 g (y, a, b);",
                                         "bufif1 g (y, a, b);",
                                         "nmos g (y, a, b);",
                                         "buf g (z, y, a);",
                                         "not #2 g (y, z, a);" }) {
        const std::string src = "module m; logic a, b, y, z;\n " + std::string(gate) +
                                "\n initial begin force y = 1'bz; release y; end endmodule";
        const std::string err = lower_error(src);
        CHECK_MESSAGE(
          err.find("a gate or switch output on a force-target variable") != std::string::npos, err, " for ", gate);
    }
    // The input side of a gate is no driver of the variable, and a net output is no variable.
    const LowerResult input_side = lower_text(R"(
        module m; logic a, b, y; wire z;
            and g (z, a, y);
            initial begin force y = 1'b1; release y; force z = 1'b0; release z; end
        endmodule)");
    CHECK_MESSAGE(input_side.ok, input_side.diagnostic_text());
}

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

// LRM 10.6.2: releasing a bit or part of a forced range frees only those bits, the
// rest stay forced. A force site is released as a unit, so executing a release
// that overlaps an ACTIVE site without covering all of it stops the run with a
// diagnostic, instead of releasing all of it (or none: `force bus = ..; release
// bus[0];` read 1111 where iverilog 13 prints 1110). A release that covers the
// site, misses it or meets a site that is not forced at that moment is exact, as
// before: the overlap below is a force that happens after the release.
TEST_CASE("release of part of an active forced range stops the run") {
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            logic [3:0] in = 4'b0;
            wire [3:0] bus = in;
            initial begin
                #1 force bus[3:2] = 2'b11;
                #1 release bus[3:2];
                $display("ok %b", bus);
                #1 force bus[2:1] = 2'b11;
                #1 release bus[2:1];
                $display("again %b", bus);
                #1 force bus = 4'b1111;
                #1 release bus[0];
                $display("not reached %b", bus);
                $finish;
            end
        endmodule)");
    CHECK(run.out == "ok 0000\nagain 0000\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("release of part of an active force is not supported") != std::string::npos);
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

// The refusals that rest on knowing every force site, reached through a force ahead of the
// instance: a delayed continuous assignment and a gate output on the forced variable.
TEST_CASE("force: a hierarchical force ahead of its instance still refuses a delayed assign or a gate") {
    const std::string delayed = lower_error(R"(
        module sub(input logic a); logic v; assign #5 v = a; endmodule
        module tb; initial force s.v = 1'b0; sub s(1'b1); endmodule)");
    CHECK(delayed.find("continuous assignment delay on a force-target variable") != std::string::npos);

    const std::string gate = lower_error(R"(
        module sub(input logic a, b); logic y; and g (y, a, b); endmodule
        module tb; initial force s.y = 1'b0; sub s(1'b1, 1'b1); endmodule)");
    CHECK(gate.find("a gate or switch output on a force-target variable") != std::string::npos);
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
