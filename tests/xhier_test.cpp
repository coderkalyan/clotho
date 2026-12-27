#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "ir/Jit.h"

using namespace clotho;
using test::run_capture;

// Cross-hierarchy references (LRM 23.6): a name qualified by an instance path
// reads or writes the signal in that instance. All values cross-checked against
// Icarus Verilog 13.

TEST_CASE("bit-select inout connection fails loudly") {
    const LowerResult r = lower_text(R"(
        module leaf(inout wire b);
          assign b = 1'b1;
        endmodule
        module top;
          wire [3:0] bus;
          leaf u(bus[0]);
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("non-whole-signal connection") != std::string::npos);
}

// defparam (LRM 23.10.1). An implicitly typed parameter takes the type of its
// final value (LRM 6.20.2), and slang keeps a defparam'd one at its original
// initializer's type, so a defparam that changes that type is refused.

TEST_CASE("defparam: a real value onto an implicitly typed integer parameter is refused") {
    // ivtest pr1907192: aborted on an assertion; built without assertions it
    // compared the real held in an int-typed constant.
    const LowerResult r = lower_text(R"(
        module lower;
          parameter lwrval = 4;
          initial if (lwrval != 6.0) $display("FAILED"); else $display("PASSED");
        endmodule
        module top;
          defparam dut.lwrval = 6.5;
          lower dut();
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find("a defparam gives parameter 'lwrval' a value of type 'real'") !=
                    std::string::npos,
                  r.diagnostic_text());
}

TEST_CASE("defparam: a narrower value is refused even where only a width reads it") {
    // By LRM 6.20.2 `w` becomes a 3-bit unsigned value; slang keeps it a 32-bit
    // int. No expression references `w` at run time, only a declaration's range.
    const LowerResult r = lower_text(R"(
        module lower;
          parameter w = 4;
          wire [w-1:0] x = '1;
          initial #1 $display("%b", x);
        endmodule
        module top;
          defparam dut.w = 3'b101;
          lower dut();
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find("a defparam gives parameter 'w' a value of type") != std::string::npos,
                  r.diagnostic_text());
}

TEST_CASE("defparam check: a localparam computed by a function using %= simulates") {
    // No defparam here. slang's constant evaluation of `x %= 2` returns a value
    // whose width and signedness differ from the localparam's type, which an
    // earlier check on the value refused (ivtest cfunc_assign_op_vec). Icarus
    // Verilog 13 prints "1 1".
    CHECK(run_capture(R"(
        module top;
          function integer mod2(input integer x);
            x %= 2;
            mod2 = x;
          endfunction
          function integer mod2b(input integer x);
            mod2b = x % 2;
          endfunction
          localparam a = mod2(5);
          localparam b = mod2b(5);
          initial $display("%0d %0d", a, b);
        endmodule
    )") == "1 1\n");
}

// LRM 23.10.1: a defparam in or under an element of an instance array takes
// effect there, and so does a bind directive, which is found the same way.
TEST_CASE("defparam and bind inside the elements of an instance array") {
    CHECK(run_capture(R"(
        module leaf #(parameter int P = 0);
        endmodule
        module chk;
          int v = 7;
        endmodule
        module holder #(parameter int Q = 3);
          leaf own();
          defparam own.P = Q;
          if (1) begin : g
            leaf l();
            defparam l.P = Q + 1;
          end
          bind own chk c();
        endmodule
        module nest;
          holder #(8) h[0:1][2:0]();
        endmodule
        module top;
          holder h[1:0]();
          if (1) begin : g
            nest n[1:0]();
          end
          initial #1 begin
            $display("%0d %0d %0d %0d", h[0].own.P, h[0].g.l.P, h[1].own.P, h[1].g.l.P);
            $display("%0d %0d %0d", g.n[0].h[0][0].own.P, g.n[1].h[1][2].g.l.P, h[1].own.c.v);
          end
        endmodule
    )") == "3 4 3 4\n8 9 7\n");
}

// The same clause: a defparam under one element of an instance array may not
// change a parameter in another.
TEST_CASE("a defparam that reaches another element of its instance array is an error") {
    const LowerResult r = lower_text(R"(
        module leaf #(parameter int P = 0);
        endmodule
        module holder;
          leaf l();
          defparam top.h[0].l.P = 8;
        endmodule
        module top;
          holder h[1:0]();
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find("cannot change a parameter value outside that hierarchy") !=
                    std::string::npos,
                  r.diagnostic_text());
}

// An inout port that is a select of its net (`module m(io[1:0])`, LRM 23.2.2.1)
// connects those bits only, but an alias shares the connection's storage with the
// whole net, so it would put a 2-bit signal under all 4 bits.
TEST_CASE("an inout port that is a select of its net fails loudly") {
    const LowerResult r = lower_text(R"(
        module leaf(io[1:0]);
          inout [3:0] io;
        endmodule
        module top;
          wire [1:0] w;
          leaf u(w);
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("select port expression") != std::string::npos);
}

// An inout port and the net it connects share one storage, and a port that is not
// as wide as its net has none in common with it: LRM 23.3.3 makes the connection
// of the bits they share a transistor, the rest of the wider side unconnected, and
// aliasing put the whole port over the net's slot. A 64-bit port on a 1-bit net
// wrote past it, onto the variables declared next to it (ivtest br_gh127b/e).
TEST_CASE("an inout port connected to a net of another width fails loudly") {
    SUBCASE("a wider port, with variables beside the net it used to overwrite") {
        const LowerResult r = lower_text(R"(
            module drv(inout [63:0] p);
              assign p = 64'h1;
            endmodule
            module top;
              wire w;
              logic [7:0] v_post = 8'h22;
              wire  [7:0] n = 8'h5a;
              drv d(w);
              initial #1 $display("%h %h", v_post, n);
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("net of another width (64 and 1 bits)") != std::string::npos);
    }
    SUBCASE("a narrower port") {
        const LowerResult r = lower_text(R"(
            module drv(inout [1:0] p);
              assign p = 2'b01;
            endmodule
            module top;
              wire [2:0] v;
              drv d(v);
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("net of another width (2 and 3 bits)") != std::string::npos);
    }
}

// LRM 23.2.2.1 Example 4 and Example 6: two ports of one module bound to one
// internal net. The two nets they connect become one net, which an alias (one
// target per internal net) cannot express: the second port used to replace the
// first, leaving one of the nets unconnected.
TEST_CASE("two inout ports bound to one internal net fail loudly") {
    SUBCASE("implicit ports (a, a)") {
        const LowerResult r = lower_text(R"(
            module id(a, a);
              inout a;
            endmodule
            module top;
              wire b, c;
              id i1(b, c);
              assign b = 1'b0;
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("two inout/ref ports bound to one net") != std::string::npos);
    }
    SUBCASE("explicitly named ports (.p(i), .q(i))") {
        const LowerResult r = lower_text(R"(
            module same_port(.p(i), .q(i));
              inout i;
            endmodule
            module top;
              wire b, c;
              same_port u(.p(b), .q(c));
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("two inout/ref ports bound to one net") != std::string::npos);
    }
}

// Port coercion (LRM 23.3.3.1: a port "declared as input (output) but used as an
// output (input) or inout may be coerced to inout"). Clotho copies the value across
// an input or output port and coerces only under --allow-port-coercion, and only a
// port whose coercion the design could observe: an input the module drives, or an
// output whose net has other drivers while the module reads it. Expected values from
// the LRM (a coerced port is one net with its connection); iverilog 13, which always
// coerces, prints the same.
namespace {

LowerResult lower_coerced(std::string_view source) {
    return lower_text(source, nullptr, ir::SystemAccess::Off, /*allow_port_coercion=*/true);
}

std::string run_coerced(std::string_view source) {
    const LowerResult r = lower_coerced(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    return test::capture_stdout([&] { ir::run_jit(*r.module); });
}

constexpr std::string_view kInputDrivenInside = R"(
    module m(input a); assign a = 1'b1; endmodule
    module top; wire w; m u(w); initial #1 $display("%b", w); endmodule
)";

constexpr std::string_view kOutputReadWhileDriven = R"(
    module m(output o); assign o = 1'b0; wire r = o; endmodule
    module top; wire w; assign w = 1'b1; m u(w); initial #1 $display("w=%b m sees %b", w, u.r); endmodule
)";

} // namespace

TEST_CASE("an input port the module drives is refused unless coercion is allowed") {
    const LowerResult r = lower_text(kInputDrivenInside);
    CHECK_FALSE(r.ok);
    const std::string text = r.diagnostic_text();
    CHECK(text.find("input port 'a' is driven from inside the module") != std::string::npos);
    CHECK(text.find("--allow-port-coercion") != std::string::npos);
    // slang's own warning says Clotho coerced the port, which it did not.
    CHECK(text.find("coerced to 'inout'") == std::string::npos);
    // With the flag the two nets are one net: the module's driver reaches `w`.
    CHECK(run_coerced(kInputDrivenInside) == "1\n");
}

// Not a gap: coercion is an operator opt-in, so the tag must not send the user to
// the list of unimplemented constructs. Oracle: issue #34.
TEST_CASE("the port-coercion refusal is not tagged as an unsupported construct") {
    for (const std::string_view src : { kInputDrivenInside, kOutputReadWhileDriven }) {
        const LowerResult r = lower_text(src);
        REQUIRE_FALSE(r.ok);
        const auto refusal =
          std::ranges::find_if(r.diagnostics, [](const Diagnostic& d) { return d.severity == Severity::Error; });
        REQUIRE(refusal != r.diagnostics.end());
        CHECK(refusal->reason == ErrorReason::DisabledByDefault);
        CHECK(refusal->code == "disabled-by-default");
        CHECK(r.diagnostic_text().find("[unsupported-construct]") == std::string::npos);
    }
}

TEST_CASE("an output port read by its module while its net has other drivers is refused unless coercion is allowed") {
    const LowerResult r = lower_text(kOutputReadWhileDriven);
    CHECK_FALSE(r.ok);
    const std::string text = r.diagnostic_text();
    CHECK(text.find("output port 'o' is read inside the module while its net has other drivers") != std::string::npos);
    CHECK(text.find("--allow-port-coercion") != std::string::npos);
    CHECK(text.find("coerced to 'inout'") == std::string::npos);
    // Coerced, the module's `0` and the parent's `1` resolve on one net it reads too.
    CHECK(run_coerced(kOutputReadWhileDriven) == "w=x m sees x\n");
}

TEST_CASE("ports whose coercion changes nothing are accepted by default") {
    // A bus of output ports (LRM 23.3.3.2), a module that reads an output nobody else
    // drives, a module that only drives an output the parent also drives, and an
    // unconnected input the module drives: none can tell a copy from one net.
    constexpr std::string_view src      = R"(
        module drv(input en, input v, output o); assign o = en ? v : 1'bz; endmodule
        module rd(output o); assign o = 1'b1; wire r = o; endmodule
        module wr(output o); assign o = 1'b0; endmodule
        module un(input a); assign a = 1'b1; endmodule
        module top;
            reg e1 = 1, e2 = 0;
            wire bus, w2, w3;
            assign w3 = 1'b1;
            drv a(e1, 1'b1, bus);
            drv b(e2, 1'b0, bus);
            rd  c(w2);
            wr  d(w3);
            un  e();
            initial #1 $display("bus=%b w2=%b w3=%b c.r=%b e.a=%b", bus, w2, w3, c.r, e.a);
        endmodule
    )";
    const std::string          expected = "bus=1 w2=1 w3=x c.r=1 e.a=1\n";
    CHECK(run_capture(src) == expected);
    CHECK(run_coerced(src) == expected);
}

TEST_CASE("coercion covers non-ANSI ports and every instance") {
    constexpr std::string_view src = R"(
        module m(a); input a; assign a = 1'b1; endmodule
        module top; wire w, x; m u(w); m v(x); initial #1 $display("%b%b", w, x); endmodule
    )";
    const LowerResult          r   = lower_text(src);
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("input port 'a' is driven from inside the module") != std::string::npos);
    CHECK(run_coerced(src) == "11\n");
}

TEST_CASE("a port that needs coercion but cannot be coerced is an error with the flag") {
    SUBCASE("a variable connection") {
        const LowerResult r = lower_coerced(R"(
            module m(input a); assign a = 1'b1; endmodule
            module top; logic v; m u(v); endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("a variable cannot be connected to an inout port") != std::string::npos);
    }
    SUBCASE("a connection of another width") {
        const LowerResult r = lower_coerced(R"(
            module m(input [3:0] a); assign a = 4'b1; endmodule
            module top; wire [1:0] w; m u(w); endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("only supported for a port connected to a whole net of the same width") !=
              std::string::npos);
    }
    SUBCASE("a select connection") {
        const LowerResult r = lower_coerced(R"(
            module m(input a); assign a = 1'b1; endmodule
            module top; wire [3:0] w; m u(w[0]); endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find("only supported for a port connected to a whole net of the same width") !=
              std::string::npos);
    }
}

// The slices that do overlap are still the coercion case: two instances on one
// slice, overlapping part selects, and an assignment to the whole net. (A net's
// continuous drivers cannot be indexed at run time, which slang rejects, so there is
// no run-time slice to test; its region would be the whole net.)
TEST_CASE("overlapping drivers of an output port's net are a port coercion") {
    constexpr std::string_view msg  = "output port 'q' is read inside the module while its net has other drivers";
    constexpr std::string_view fifo = R"(
        module fifo (input [3:0] d, output [3:0] q);
            assign q = d;
            wire [3:0] r;
            assign r = ~q;
        endmodule
    )";
    SUBCASE("two instances on one slice") {
        const LowerResult r = lower_text(std::string(fifo) + R"(
            module top;
                wire [1:0][3:0] lo;
                fifo a (.d(4'h1), .q(lo[0]));
                fifo b (.d(4'h2), .q(lo[0]));
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find(msg) != std::string::npos);
    }
    SUBCASE("overlapping part selects") {
        const LowerResult r = lower_text(std::string(fifo) + R"(
            module top;
                wire [7:0] v;
                fifo a (.d(4'h1), .q(v[3:0]));
                assign v[4:2] = 3'b0;
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find(msg) != std::string::npos);
    }
    SUBCASE("an assignment to the whole net") {
        const LowerResult r = lower_text(std::string(fifo) + R"(
            module top;
                wire [1:0][3:0] lo;
                fifo a (.d(4'h1), .q(lo[0]));
                assign lo = 8'h0;
            endmodule
        )");
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find(msg) != std::string::npos);
    }
}

// Code outside every top calling into one (a `$unit` function's `top.f()`) is not
// shared with the top that declares it, and is refused instead of getting a copy of
// the callee's statics of its own.
TEST_CASE("xhier: a call into a top-level module from `$unit` code is refused") {
    const LowerResult r = lower_text(R"(
        function int g(); return top.f(); endfunction
        module top;
            function int f(); static int n = 0; n++; return n; endfunction
            initial $display("%0d", g());
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("from outside that module is not supported") != std::string::npos);
}

// LRM 23.10.1: a module may override a program's parameter with defparam.
// Other references from a module into a program stay illegal (LRM 24.3, 24.6, note 150).
TEST_CASE("defparam: a module may override a program parameter but not reference other items") {
    CHECK(run_capture(R"(
        program p #(parameter int N = 1);
          initial $display("N=%0d", N);
        endprogram
        program q;
          parameter int W = 4;
          initial $display("W=%0d", W);
        endprogram
        module top;
          p u();
          q v();
          defparam u.N = 7;
          defparam v.W = 8;
        endmodule
    )") == "N=7\nW=8\n");

    const LowerResult read_param = lower_text(R"(
        program p;
          parameter int W = 4;
        endprogram
        module top;
          p u();
          initial $display("%0d", u.W);
        endmodule
    )");
    CHECK_FALSE(read_param.ok);
    CHECK(read_param.diagnostic_text().find("program item") != std::string::npos);

    const LowerResult write_var = lower_text(R"(
        program p;
          int v = 1;
        endprogram
        module top;
          p u();
          initial u.v = 2;
        endmodule
    )");
    CHECK_FALSE(write_var.ok);
    CHECK(write_var.diagnostic_text().find("program item") != std::string::npos);

    const LowerResult defparam_var = lower_text(R"(
        program p;
          int v = 1;
        endprogram
        module top;
          p u();
          defparam u.v = 2;
        endmodule
    )");
    CHECK_FALSE(defparam_var.ok);
    CHECK(defparam_var.diagnostic_text().find("defparam") != std::string::npos);
}

// LRM 23.5: an extern module declaration matches the module by port name,
// position, and equivalent types (6.22.2), so packed/unpacked ranges may differ.
TEST_CASE("extern module accepts equivalent port types and rejects inequivalent ones") {
    CHECK(run_capture(R"(
        typedef logic [7:0] byte_l;
        extern module sub(input logic [7:0] a, input byte_l b, input logic [1:0] c [2:0]);
        module sub(input logic [0:7] a, input logic [0:7] b, input logic [0:1] c [0:2]);
          initial #1 $display("a=%h b=%h c=%h", a, b, c[0]);
        endmodule
        module top;
          logic [1:0] arr [2:0] = '{2'b10, 2'b01, 2'b11};
          sub u(8'hA1, 8'h5C, arr);
        endmodule
    )") == "a=a1 b=5c c=2\n");

    const LowerResult bad_width = lower_text(R"(
        extern module sub(input logic [7:0] a);
        module sub(input logic [3:0] a); endmodule
    )");
    CHECK_FALSE(bad_width.ok);
    CHECK(bad_width.diagnostic_text().find("does not match implementation") != std::string::npos);

    const LowerResult bad_sign = lower_text(R"(
        extern module sub(input logic [7:0] a);
        module sub(input logic signed [0:7] a); endmodule
    )");
    CHECK_FALSE(bad_sign.ok);
    CHECK(bad_sign.diagnostic_text().find("does not match implementation") != std::string::npos);

    const LowerResult bad_order = lower_text(R"(
        extern module sub(input logic a, input logic b);
        module sub(input logic b, input logic a); endmodule
    )");
    CHECK_FALSE(bad_order.ok);
    CHECK(bad_order.diagnostic_text().find("does not match implementation") != std::string::npos);
}

// LRM 23.10.2: a parameter in a named block or task may be redefined with defparam;
// a localparam in the same scope cannot.
TEST_CASE("defparam overrides parameter in named block and task but rejects localparam") {
    CHECK(run_capture(R"(
        module m;
          parameter int W = 1;
          initial begin : blk
            parameter int Q = W * 2;
          end
          task t();
            parameter int K = W + 10;
            $display("%0d", K);
          endtask
        endmodule
        module top;
          m #(5) u1();
          m u2();
          defparam u2.blk.Q = 9;
          defparam u2.t.K = 7;
          initial begin
            $display("%0d %0d", u1.blk.Q, u2.blk.Q);
            u1.t();
            u2.t();
          end
        endmodule
    )") == "10 9\n15\n7\n");

    const LowerResult bad_local = lower_text(R"(
        module m;
          initial begin : blk
            localparam int L = 1;
          end
        endmodule
        module top;
          m u();
          defparam u.blk.L = 9;
        endmodule
    )");
    CHECK_FALSE(bad_local.ok);
    CHECK(bad_local.diagnostic_text().find("localparam") != std::string::npos);
}
