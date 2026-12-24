#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module and capture stdout (mirrors event_test.cpp). The interface /
// modport behavior exercised below is defined by LRM 25; iverilog 13 has no
// SystemVerilog interface support (it rejects an interface port at parse time).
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

// Lower and return the rendered diagnostics; ok must be false (a rejected design).
std::string reject(std::string_view source) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    return r.diagnostic_text();
}

} // namespace

// A modport port shares the interface instance's storage with the enclosing
// interface: the producer drives it, the consumer reads it, both across module
// boundaries with no copy process. The consumer lags the producer by one
// posedge (the producer's NBA to data/valid commits after both blocks sample).
TEST_CASE("modport port shares storage across modules") {
    const std::string out = run_capture(R"(
        interface simple_bus;
          logic       clk;
          logic [7:0] data;
          logic       valid;
          modport master (output data, output valid, input clk);
          modport slave  (input  data, input  valid, input clk);
        endinterface

        module producer(simple_bus.master p);
          always @(posedge p.clk) begin
            p.data  <= p.data + 8'd1;
            p.valid <= 1'b1;
          end
        endmodule

        module consumer(simple_bus.slave s);
          always @(posedge s.clk) begin
            if (s.valid) $display("got=%0d", s.data);
          end
        endmodule

        module top;
          simple_bus bus();
          producer u_p(bus);
          consumer u_c(bus);
          initial begin bus.clk = 0; bus.data = 8'd0; bus.valid = 0; end
          always #5 bus.clk = ~bus.clk;
          initial #52 $finish;
        endmodule
    )");
    CHECK(out == "got=1\ngot=2\ngot=3\ngot=4\n");
}

// An interface subroutine reached through a modport `import`, an array of
// interfaces (per-element storage), and modport input/output directions.
// Each worker resolves w.sum() to its own interface instance's function.
TEST_CASE("interface subroutine, array, and directions") {
    const std::string out = run_capture(R"(
        interface ibus;
          logic [7:0] a, b;
          function automatic int sum(); return a + b; endfunction
          modport mp (input a, output b, import sum);
        endinterface

        module worker(ibus.mp w);
          always @(w.a) begin
            w.b = w.a + 8'd1;
            $display("worker a=%0d b=%0d sum=%0d", w.a, w.b, w.sum());
          end
        endmodule

        module top;
          ibus bus[2]();
          worker w0(bus[0]);
          worker w1(bus[1]);
          initial begin
            bus[0].a = 8'd10;
            bus[1].a = 8'd20;
            #1;
            $display("top b0=%0d b1=%0d", bus[0].b, bus[1].b);
            $finish;
          end
        endmodule
    )");
    CHECK(out ==
          "worker a=10 b=11 sum=21\n"
          "worker a=20 b=21 sum=41\n"
          "top b0=11 b1=21\n");
}

// An unrestricted (no-modport) interface port resolves member references
// directly to the interface instance's own signals — no ModportPort proxy.
TEST_CASE("unrestricted interface port") {
    const std::string out = run_capture(R"(
        interface ibus;
          logic [7:0] data;
          logic       valid;
        endinterface

        module producer(ibus p);
          initial begin p.data = 8'd7; p.valid = 1'b1; end
        endmodule

        module top;
          ibus bus();
          producer u_p(bus);
          initial begin
            #1 $display("data=%0d valid=%0d", bus.data, bus.valid);
            $finish;
          end
        endmodule
    )");
    CHECK(out == "data=7 valid=1\n");
}

// Two modules driving one interface net from different instance scopes is an
// ordinary multi-driver WHOLE-NET conflict (LRM 6.6.1): each `assign` stages
// its value into its own driver slot regardless of which scope discovered
// it, and a resolver process (attributed to no single scope, since its slots
// now come from more than one) folds them exactly as it would for two
// same-scope drivers -- a definite winner when only one drives, X where two
// disagree.
TEST_CASE("multiple continuous drivers on an interface net resolve across scopes") {
    const std::string out = run_capture(R"(
        interface nbus; wire [7:0] d; endinterface
        module drv1(nbus b); assign b.d = 8'd1; endmodule
        module drv2(nbus b); assign b.d = 8'd2; endmodule
        module top;
          nbus bus();
          drv1 u1(bus);
          drv2 u2(bus);
          initial #1 begin $display("d=%b", bus.d); $finish; end
        endmodule
    )");
    // 8'd1 = 0000_0001, 8'd2 = 0000_0010: bits 0 and 1 disagree (fold to x),
    // every other bit agrees at 0.
    CHECK(out == "d=000000xx\n");
}

// A modport expression port that renames a whole interface signal
// (`.clean(raw)`, LRM 25.5.3) shares that signal's storage: writing p.clean
// writes raw.
TEST_CASE("modport rename expression port") {
    const std::string out = run_capture(R"(
        interface ibus;
          logic [7:0] raw;
          modport mp (output .clean(raw));
        endinterface
        module leaf(ibus.mp p);
          initial p.clean = 8'd5;
        endmodule
        module top;
          ibus bus();
          leaf l(bus);
          initial #1 begin $display("%0d", bus.raw); $finish; end
        endmodule
    )");
    CHECK(out == "5\n");
}

// A modport expression port over a bit sub-range (`.lo(raw[3:0])`) maps to
// part of a signal, not a whole one; Clotho does not lower it as a sub-lvalue
// yet, so it must reject rather than silently write the whole signal.
TEST_CASE("modport part-select expression port fails loudly") {
    const std::string diag = reject(R"(
        interface ibus;
          logic [7:0] raw;
          modport mp (output .lo(raw[3:0]));
        endinterface
        module leaf(ibus.mp p);
          initial p.lo = 4'd7;
        endmodule
        module top;
          ibus bus();
          leaf l(bus);
          initial #1 begin $display("%0h", bus.raw); $finish; end
        endmodule
    )");
    CHECK(diag.find("modport expression port") != std::string::npos);
}

// -- Virtual interfaces (LRM 25.9) --
//
// A handle is the address of one elaborated instance's runtime context record; a
// member reached through it is that instance's state base plus the member's
// def-local field index. iverilog has no interface support at all, so every
// expectation below is pinned to the LRM (Verilator agrees on the ones it runs).

// The minimal end-to-end shape: bind a handle to an instance, write a member
// through it, and see the write on the instance itself.
TEST_CASE("virtual interface: bind, write and read a member") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic [7:0] d;
            logic       req;
        endinterface
        module top;
            ibus bus();
            virtual ibus vif;
            initial begin
                vif = bus;
                vif.d = 8'hA5;
                #1;
                $display("%h %h", bus.d, vif.d);
                vif.req = 1'b1;
                #1;
                $display("%b", bus.req);
            end
        endmodule
    )");
    CHECK(out == "a5 a5\n1\n");
}

// A write through a handle has to wake the waiters of the instance it names --
// the bound instance's own wait buckets, not the ones of whichever instance the
// access was compiled against. Both a blocking write and a nonblocking one.
TEST_CASE("virtual interface: a write through a handle wakes the instance's waiters") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic clk;
            logic [7:0] d;
        endinterface
        module top;
            ibus bus();
            virtual ibus vif;
            initial begin
                bus.clk = 0;
                vif = bus;
                #1 vif.clk = 1;
                #1 vif.d = 8'h3c;
                #2 $finish;
            end
            always @(posedge bus.clk) $display("posedge %0t", $time);
            always @(bus.d)           $display("d %h %0t", bus.d, $time);
        endmodule
    )");
    CHECK(out == "posedge 1\nd 3c 2\n");
}

// One handle variable naming different instances at different times, which is
// the whole point of the construct (LRM 25.9: "A single virtual interface
// variable can thus represent different interface instances").
// LRM 25.9, 9.4.2: a whole struct or array assigned through a handle changes that instance's
// variable, and a wait through a handle sees a change made through either.
TEST_CASE("virtual interface: a whole copy wakes the waiters of the written instance") {
    CHECK(run_capture(R"(
typedef struct { int x; int y; } s_t;
interface ifc;
  s_t s; int arr[2]; int ns, na;
  always @(s.x) ns++;
  always @(arr[0]) na++;
endinterface
module top;
  ifc i0(), i1();
  virtual ifc v, w;
  s_t s; int arr[2]; int ws, wa;
  initial begin
    v = i1; w = i0;
    #1 i0.ns = 0; i1.ns = 0; i0.na = 0; i1.na = 0;
    fork
      forever begin @(w.s.x); ws++; end
      forever begin @(w.arr[0]); wa++; end
    join_none
    #1 s.x = 1; arr[0] = 1; v.s = s; v.arr = arr;
    #1 $display("%0d %0d %0d %0d %0d %0d", i0.ns, i1.ns, i0.na, i1.na, ws, wa);
    i0.s = s; i0.arr = arr;
    #1 $display("%0d %0d %0d %0d %0d %0d", i0.ns, i1.ns, i0.na, i1.na, ws, wa);
    s.x = 2; arr[0] = 2; w.s = s; w.arr = arr;
    #1 $display("%0d %0d %0d %0d %0d %0d", i0.ns, i1.ns, i0.na, i1.na, ws, wa);
    $finish(0);
  end
endmodule
)") == "0 1 0 1 0 0\n1 1 1 1 1 1\n2 1 2 1 2 2\n");
}

TEST_CASE("virtual interface: one handle, several instances") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        module top;
            ibus a(), b();
            virtual ibus vif;
            initial begin
                vif = a; vif.d = 8'h11;
                vif = b; vif.d = 8'h22;
                #1 $display("%h %h", a.d, b.d);
            end
        endmodule
    )");
    CHECK(out == "11 22\n");
}

// The whole operation set LRM 25.9 allows on the variable itself: assignment
// from an instance, from another handle and from null; `==` / `!=` against each.
TEST_CASE("virtual interface: null, identity and assignment") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        module top;
            ibus a(), b();
            virtual ibus v1, v2;
            initial begin
                $display("%0d %0d", v1 == null, v1 != null);
                v1 = a; v2 = a;
                $display("%0d %0d", v1 == v2, v1 == b);
                v2 = b;
                $display("%0d", v1 == v2);
                v2 = v1;
                $display("%0d", v1 == v2);
                v1 = null;
                $display("%0d %0d", v1 == null, v1 == v2);
            end
        endmodule
    )");
    CHECK(out == "1 0\n1 0\n0\n1\n1 0\n");
}

// A handle is a plane word, so it rides every storage class unchanged: a class
// property initialized from a `new()` argument (the LRM 25.9 SBusTransactor
// shape) and an unpacked array of handles.
TEST_CASE("virtual interface: class property, constructor argument and array") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        class Drv;
            virtual ibus bus;
            function new(virtual ibus b); bus = b; endfunction
            task drive(logic [7:0] v); bus.d = v; endtask
        endclass
        module top;
            ibus s[1:2] ();
            virtual ibus arr[1:2];
            Drv t[1:2];
            initial begin
                arr[1] = s[1]; arr[2] = s[2];
                t[1] = new(arr[1]);
                t[2] = new(arr[2]);
                t[1].drive(8'h0a);
                t[2].drive(8'h0b);
                #1 $display("%h %h", s[1].d, s[2].d);
            end
        endmodule
    )");
    CHECK(out == "0a 0b\n");
}

// An event declared in the interface is a handle word in the instance's state, so
// it needs no virtual-interface machinery of its own: reading it through the
// handle yields the bound instance's event object, and triggering it wakes a
// waiter that named the instance directly.
TEST_CASE("virtual interface: trigger an interface event through a handle") {
    const std::string out = run_capture(R"(
        interface ibus; event e; endinterface
        module top;
            ibus bus();
            virtual ibus vif;
            initial begin
                vif = bus;
                fork
                    begin @(bus.e) $display("woken %0t", $time); end
                    begin #1 -> vif.e; end
                join_any
                #1 $finish;
            end
        endmodule
    )");
    CHECK(out == "woken 1\n");
}

// A modport-qualified handle (LRM 25.9: the modport is part of the type) reaches
// the interface's own storage behind the modport port, so it shares it with
// everything else that names the instance.
TEST_CASE("virtual interface: modport-qualified handle") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic [7:0] d;
            modport mp (output d);
        endinterface
        module top;
            ibus bus();
            virtual ibus.mp vif;
            initial begin
                vif = bus;
                vif.d = 8'h5a;
                #1 $display("%h", bus.d);
            end
        endmodule
    )");
    CHECK(out == "5a\n");
}

// Two parameterizations are distinct types (LRM 25.9), and each handle reaches
// its own definition's layout -- the parameter is part of the interface's type,
// so the two do not share a state struct.
TEST_CASE("virtual interface: parameterized interfaces") {
    const std::string out = run_capture(R"(
        interface pbus #(parameter WIDTH = 8);
            logic [WIDTH-1:0] d;
        endinterface
        module top;
            pbus #(16) p16();
            pbus #(32) p32();
            virtual pbus #(16) v16;
            virtual pbus #(32) v32;
            initial begin
                v16 = p16; v32 = p32;
                v16.d = 16'hbeef;
                v32.d = 32'hdeadbeef;
                #1 $display("%h %h", p16.d, p32.d);
            end
        endmodule
    )");
    CHECK(out == "beef deadbeef\n");
}

// LRM 25.9: "Attempting to use a null virtual interface shall result in a fatal
// run-time error." Out of process because the report ends the run.
TEST_CASE("virtual interface: a null handle dereference is a located fatal") {
    constexpr std::string_view src = "interface ibus;\n"
                                     "    logic [7:0] d;\n"
                                     "endinterface\n"
                                     "module top;\n"
                                     "    ibus bus();\n"
                                     "    virtual ibus vif;\n"
                                     "    initial begin\n"
                                     "        $display(\"before\");\n"
                                     "        vif.d = 8'h1;\n"
                                     "        $display(\"after\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out == "before\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("fatal: use of a null virtual interface") != std::string::npos);
    CHECK(run.err.find("source:9:9") != std::string::npos);
}

// An event control through a handle parks a frame-resident node on the member's
// waiter list in the instance the handle names -- the intrusive list the event
// objects use, so there is no capacity to size and no bucket to pick. Retargeting
// the handle between waits moves which instance is watched.
TEST_CASE("virtual interface: an event control through a handle") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic clk;
            logic [7:0] d;
        endinterface
        module top;
            ibus a(), b();
            virtual ibus vif;
            initial begin
                a.clk = 0; b.clk = 0;
                forever #1 begin a.clk = ~a.clk; b.clk = ~b.clk; end
            end
            initial begin
                vif = a;
                @(posedge vif.clk) $display("pos %0t", $time);
                vif = b;
                @(negedge vif.clk) $display("neg %0t", $time);
                @(vif.d)           $display("d %h %0t", vif.d, $time);
                $finish;
            end
            initial #6 b.d = 8'h09;
        endmodule
    )");
    CHECK(out == "pos 1\nneg 2\nd 09 6\n");
}

// The level form: the reads collector sees only the HANDLE variable, so the
// members are gathered separately and each parks on its own instance.
TEST_CASE("virtual interface: a level wait on a member") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        module top;
            ibus bus();
            virtual ibus vif;
            initial begin
                vif = bus;
                wait(vif.d == 8'h5);
                $display("woken %0t", $time);
            end
            initial #3 bus.d = 8'h5;
        endmodule
    )");
    CHECK(out == "woken 3\n");
}

// An event control over an EXPRESSION of members (LRM 9.4.2) cannot become a
// continuous net: that net's process would read the handle before it was assigned
// and freeze onto one instance. Desugared instead into the shape a `wait` already
// uses -- sample, park on each member, re-evaluate -- so it retargets with the
// handle.
TEST_CASE("virtual interface: an event control on a member expression") {
    const std::string out = run_capture(R"(
        interface ibus; logic a, b; endinterface
        module top;
            ibus bus();
            virtual ibus vif;
            initial begin
                vif = bus;
                @(vif.a & vif.b);
                $display("changed %0t", $time);
            end
            initial begin #1 bus.a = 1; #1 bus.b = 1; end
        endmodule
    )");
    CHECK(out == "changed 2\n");
}

// The edge qualifiers and the `iff` gate on an event control over an expression of
// members (LRM 9.4.2, 9.4.2.3, 25.9): an edge is detected on the least
// significant bit of the expression, a plain change on any bit, and `iff` is
// evaluated when the expression changes, so a change it suppresses is not an
// event and a change of what it reads is no event either. Each waiter logs the
// times it woke. The same waiters over plain module variables are the
// pre-existing synthesized-net path; its trace on this stimulus is the one
// expected here (iverilog 13 agrees on the waiters without `iff`, which it does
// not parse; the `iff` ones were worked out from 9.4.2.3).
TEST_CASE("virtual interface: an edge or an iff on an event control over member expressions") {
    const std::string out = run_capture(R"(
        interface ifc; logic a = 0, b = 0, en = 0; logic [3:0] v = 4'b0000; endinterface
        module top;
            ifc i();
            virtual ifc vi;
            string and_pos, and_neg, v_iff, v2_iff, v0_iff;
            initial begin
                vi = i;
                fork
                    forever begin @(posedge (vi.a & vi.b)); and_pos = {and_pos, $sformatf("%0t ", $time)}; end
                    forever begin @(negedge (vi.a & vi.b)); and_neg = {and_neg, $sformatf("%0t ", $time)}; end
                    forever begin @(vi.v iff vi.en); v_iff = {v_iff, $sformatf("%0t ", $time)}; end
                    forever begin @(edge vi.v[2] iff vi.en); v2_iff = {v2_iff, $sformatf("%0t ", $time)}; end
                    forever begin @(posedge (vi.v & 4'b0001) iff vi.en); v0_iff = {v0_iff, $sformatf("%0t ", $time)}; end
                join_none
                #1 i.a = 1;
                #1 i.b = 1;
                #1 i.en = 1;
                #1 i.v = 4'b0100;
                #1 i.v = 4'b0000;
                #1 i.en = 0;
                #1 i.v = 4'b0100;
                #1 i.en = 1;
                #1 i.v = 4'b0100;
                #1 i.v = 4'b0101;
                #1 i.a = 0;
                #1 i.b = 0; i.a = 1;
                #1 i.b = 1;
                #1;
                $display("and_pos: %s", and_pos);
                $display("and_neg: %s", and_neg);
                $display("v_iff: %s", v_iff);
                $display("v2_iff: %s", v2_iff);
                $display("v0_iff: %s", v0_iff);
            end
        endmodule
    )");
    CHECK(out == "and_pos: 2 13 \nand_neg: 11 \nv_iff: 4 5 10 \nv2_iff: 4 5 \nv0_iff: 10 \n");
}

// An event list over expressions of members (LRM 9.4.2.1, 25.9) is the OR of its terms, in
// either order, and a term over an expression is a change of its value, so a write that
// leaves `a & b` alone is no event. A property can sit in the same list.
// iverilog 13 gave `2 3 4 5 7` for each waiter on the plain-signal analog of the first design;
// it parses neither a virtual interface nor a class, so the mixed list is LRM-derived.
// Before: refused ("an event control on an expression through a virtual interface").
TEST_CASE("virtual interface: an event list over member expressions") {
    SUBCASE("two member terms, in either order") {
        const std::string out = run_capture(R"(
            interface ifc; logic a = 0, b = 0, c = 0; endinterface
            module top;
              ifc i();
              virtual ifc vi;
              string x1, x2;
              initial begin
                vi = i;
                fork
                  forever begin @(vi.a & vi.b or vi.c) x1 = {x1, $sformatf("%0t ", $time)}; end
                  forever begin @(vi.c or vi.a & vi.b) x2 = {x2, $sformatf("%0t ", $time)}; end
                join_none
                #1 i.a = 1;
                #1 i.b = 1;
                #1 i.c = 1;
                #1 i.a = 0;
                #1 i.a = 1;
                #1 i.c = 1;
                #1 i.c = 0;
                #1 $display("x1: %s", x1);
                $display("x2: %s", x2);
              end
            endmodule
        )");
        CHECK(out == "x1: 2 3 4 5 7 \nx2: 2 3 4 5 7 \n");
    }
    SUBCASE("a member expression and a class property") {
        const std::string out = run_capture(R"(
            interface ifc; logic a = 0, b = 0; endinterface
            typedef struct { int f; } s_t;
            class C; s_t s; endclass
            module top;
              ifc i();
              virtual ifc vi = i;
              C obj = new;
              string log;
              initial begin
                fork
                  forever begin @(vi.a & vi.b or obj.s.f) log = {log, $sformatf("%0t ", $time)}; end
                join_none
                #1 i.a = 1;
                #1 i.b = 1;
                #1 obj.s.f = 1;
                #1 i.b = 0;
                #1 obj.s.f = 1;
                #1 $display("%s", log);
              end
            endmodule
        )");
        CHECK(out == "2 3 4 \n");
    }
}

// A term's edge is the edge of the least significant bit of its expression and its `iff` is
// its own, evaluated when the term changes (LRM 9.4.2, 9.4.2.3): the posedge of `a & b` at 2
// is suppressed by `en`, and a change of `en` is no event. LRM-derived; iverilog parses no
// `iff`. Before: refused.
TEST_CASE("virtual interface: an edge or an iff on a term of an event list") {
    const std::string out = run_capture(R"(
        interface ifc; logic a = 0, b = 0, en = 0, c = 1; endinterface
        module top;
          ifc i();
          virtual ifc vi;
          string log;
          initial begin
            vi = i;
            fork
              forever begin @(posedge (vi.a & vi.b) iff vi.en or negedge vi.c) log = {log, $sformatf("%0t ", $time)}; end
            join_none
            #1 i.a = 1;
            #1 i.b = 1;
            #1 i.a = 0;
            #1 i.en = 1;
            #1 i.a = 1;
            #1 i.c = 0;
            #1 i.c = 1;
            #1 i.a = 0;
            #1 i.a = 1;
            #1 $display("%s", log);
          end
        endmodule
    )");
    CHECK(out == "5 6 9 \n");
}

// A process's own sensitivity list over members cannot be a static subscription either: it
// names an instance only once the handle is read, so it stays in the body. Each term is a
// member by itself here, so the edges are those of the members. LRM-derived. Before: refused.
TEST_CASE("virtual interface: a process's sensitivity list over members") {
    const std::string out = run_capture(R"(
        interface ifc; logic clk = 0, rst_n = 1; endinterface
        module top;
          ifc i();
          virtual ifc vi = i;
          int n = 0;
          string log;
          always @(posedge vi.clk or negedge vi.rst_n) begin n++; log = {log, $sformatf("%0t ", $time)}; end
          initial begin
            #1 i.clk = 1;
            #1 i.clk = 0;
            #1 i.rst_n = 0;
            #1 i.clk = 1;
            #1 $display("n=%0d at %s", n, log);
          end
        endmodule
    )");
    CHECK(out == "n=3 at 1 3 4 \n");
}

// The same member through two handles is two places, one in each instance: an expression
// over `v0.a` and `v1.a` has to park on both, in a lone control, in a list, in `wait` and in
// `always @*`. Each waiter used to park on the first handle's instance only, so the change of
// `i1.a` woke none of them. LRM-derived.
TEST_CASE("virtual interface: the members of two handles in one expression park on their own instances") {
    SUBCASE("a lone control, a wait and always @*") {
        const std::string out = run_capture(R"(
            interface ifc; logic a = 0; endinterface
            module top;
              ifc i0(), i1();
              virtual ifc v0 = i0, v1 = i1;
              logic y = 0;
              string ex, wt;
              always @* y = v0.a & v1.a;
              initial begin
                i0.a = 1;
                fork
                  begin @(v0.a & v1.a) ex = $sformatf("expr at %0t", $time); end
                  begin wait (v0.a && v1.a) wt = $sformatf("wait at %0t", $time); end
                join_none
                #1 i1.a = 1;
                #1 $display("%s | %s | y=%b", ex, wt, y);
              end
            endmodule
        )");
        CHECK(out == "expr at 1 | wait at 1 | y=1\n");
    }
    SUBCASE("a list") {
        const std::string out = run_capture(R"(
            interface ifc; logic a = 0, b = 0; endinterface
            module top;
              ifc i0(), i1();
              virtual ifc v0 = i0, v1 = i1;
              string ex;
              initial begin
                i0.a = 1;
                fork
                  begin @(v0.a & v1.a or v0.b) ex = $sformatf("list at %0t", $time); end
                join_none
                #1 i1.a = 1;
                #1 $display("%s", ex);
              end
            endmodule
        )");
        CHECK(out == "list at 1\n");
    }
}

// LRM 25.9: "Attempting to use a null virtual interface shall result in a fatal run-time
// error." An explicit control evaluates its expression where the wait begins, so a null
// handle in a term of a list is that fatal at the wait (1 s), as for a lone term. Out of
// process because the report ends the run.
TEST_CASE("virtual interface: a null handle in an event list term is a located fatal") {
    constexpr std::string_view src = "interface ifc; logic a = 0, b = 0; endinterface\n"
                                     "module top;\n"
                                     "    ifc i();\n"
                                     "    virtual ifc vi;\n"
                                     "    initial begin\n"
                                     "        $display(\"before\");\n"
                                     "        #1 @(vi.a & vi.b or vi.a);\n"
                                     "        $display(\"UNREACHABLE\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out == "before\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("fatal: use of a null virtual interface") != std::string::npos);
    CHECK(run.err.find("the handle names no interface instance at 1 s") != std::string::npos);
    CHECK(run.err.find("source:7:14") != std::string::npos);
}

// Refused for now (docs/TODO.md): a list mixing a virtual-interface member expression with a
// signal or an event, and `->> @(m) e` / `x <= @(m) y` over a member. Both used to be
// accepted: the list never woke on the member, the others never woke at all.
TEST_CASE("virtual interface: a member mixed with a signal in a list, or over a detached control, is refused") {
    const std::string decls = "interface ifc; logic a, b; endinterface\n"
                              "module top; ifc i(); virtual ifc vi = i; logic d; event e; int x, y;\n";
    const auto refused = [&](std::string_view body, std::string_view message) {
        const LowerResult r = lower_text(decls + "initial begin " + std::string(body) + " end endmodule");
        INFO(body);
        CHECK_FALSE(r.ok);
        CHECK(r.diagnostic_text().find(message) != std::string::npos);
    };
    refused("@(vi.a & vi.b or d);", "an event list mixing a class-property or virtual-interface member");
    refused("->> @(vi.a) e;", "over a class-property or virtual-interface member is not supported yet");
    refused("x <= @(vi.a & vi.b) y;", "over a class-property or virtual-interface member is not supported yet");
}

// Table 9-2 on the least significant bit of a member expression, x and z included: a
// posedge is 0 to 1, x or z and x or z to 1, a negedge the mirror image, `edge` either,
// and a change between x and z is none of them. iverilog 13 gives the same classes on
// a variable's bit select.
TEST_CASE("virtual interface: the edges of a member bit follow Table 9-2") {
    const std::string out = run_capture(R"(
        interface ifc; logic [3:0] v = 4'b0000; endinterface
        module top;
            ifc i();
            virtual ifc vi;
            string pos, neg, any;
            initial begin
                vi = i;
                fork
                    forever begin @(posedge vi.v[0]); pos = {pos, $sformatf("%0t ", $time)}; end
                    forever begin @(negedge vi.v[0]); neg = {neg, $sformatf("%0t ", $time)}; end
                    forever begin @(edge vi.v[0]); any = {any, $sformatf("%0t ", $time)}; end
                join_none
                #1 i.v = 4'b0001;
                #1 i.v = 4'b0000;
                #1 i.v = 4'b000x;
                #1 i.v = 4'b000z;
                #1 i.v = 4'b0001;
                #1 i.v = 4'b000x;
                #1 i.v = 4'b0000;
                #1 i.v = 4'b000z;
                #1 i.v = 4'b0000;
                #1 i.v = 4'b0000;
                #1;
                $display("pos: %s", pos);
                $display("neg: %s", neg);
                $display("edge: %s", any);
            end
        endmodule
    )");
    CHECK(out == "pos: 1 3 5 8 \nneg: 2 6 7 9 \nedge: 1 2 3 5 6 7 8 9 \n");
}

// An interface subroutine reached through a handle (LRM 25.7) is lowered ONCE for
// the definition, with the handle as formal 0, and addresses its signals through
// the instance that names. Two handles on twin instances must therefore drive
// their own instances, and a blocking task must suspend on its own instance's
// signals.
TEST_CASE("virtual interface: a subroutine call through a handle") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic [7:0] d;
            task automatic drive(input logic [7:0] v); d = v; #1 d = d + 1; endtask
            function automatic int getd(); return d; endfunction
        endinterface
        module top;
            ibus a(), b();
            virtual ibus v1, v2;
            initial begin
                v1 = a; v2 = b;
                v1.drive(8'h10);
                v2.drive(8'h20);
                $display("a=%h b=%h peek=%0d/%0d", a.d, b.d, v1.getd(), v2.getd());
            end
        endmodule
    )");
    CHECK(out == "a=11 b=21 peek=17/33\n");
}

// A bare call to a sibling subroutine of the same interface, from inside such a
// body, is a call on the SAME instance: the context travels on as arg 0.
TEST_CASE("virtual interface: a sibling call keeps the instance") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic [7:0] d;
            function automatic void poke(input logic [7:0] v); d = v; endfunction
            task automatic seq(); poke(8'hAA); #1 poke(8'hBB); endtask
        endinterface
        module top;
            ibus a(), b();
            virtual ibus v2;
            initial begin v2 = b; v2.seq(); $display("a=%h b=%h", a.d, b.d); end
        endmodule
    )");
    CHECK(out == "a=xx b=bb\n");
}

// A member some handle nonblocking-writes leaves the per-signal block shadow (one
// slot per signal, which two handles naming twin instances would collide in) for
// the deferred-record path, whose record carries the destination resolved at
// statement-execution time. Execution order still decides the winner.
TEST_CASE("virtual interface: a nonblocking write through a handle") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        module top;
            ibus a(), b();
            virtual ibus v1, v2;
            initial begin
                v1 = a; v2 = b;
                v1.d <= 8'h11;
                v2.d <= 8'h22;
                a.d  <= 8'h33;
                #1 $display("a=%h b=%h", a.d, b.d);
            end
        endmodule
    )");
    CHECK(out == "a=33 b=22\n");
}

// A clocking block reached through a handle (LRM 25.9.1 / 25.9.2): the clockvar
// read resolves against the sampled storage of the instance the handle names, and
// a synchronous drive lands in that instance's Re-NBA region.
TEST_CASE("virtual interface: a clocking block through a handle") {
    const std::string out = run_capture(R"(
        interface ibus(input bit clk);
            logic [7:0] d, q;
            clocking cb @(posedge clk); input q; output d; endclocking
        endinterface
        module top;
            bit clk = 0;
            ibus a(clk), b(clk);
            virtual ibus v1, v2;
            always #1 clk = ~clk;
            initial begin
                v1 = a; v2 = b;
                @(posedge clk);
                v1.cb.d <= 8'h1;
                v2.cb.d <= 8'h2;
                @(posedge clk);
                // A clockvar read returns the value sampled at the last clocking
                // event, so each handle must reach its own instance's sample.
                $display("q=%h/%h", v1.cb.q, v2.cb.q);
                @(posedge clk);
                $display("a=%h b=%h", a.d, b.d);
                $finish;
            end
            initial begin a.q = 8'h55; b.q = 8'h66; end
        endmodule
    )");
    CHECK(out == "q=55/66\na=01 b=02\n");
}

// With no instance of the interface anywhere, the handle is null for the whole run
// and every access through it is a run-time fatal. A design that never executes the
// access is still legal, so this is a warning at compile time, not a refusal.
TEST_CASE("virtual interface: a member of an uninstantiated interface is a fatal") {
    const test::DesignRun run = test::run_design_captured(R"(
        interface ibus; logic [7:0] d; endinterface
        module top;
            virtual ibus vif;
            initial begin
                $display("before");
                vif.d = 8'h1;
                $display("after");
            end
        endmodule
    )");
    CHECK(run.err.find("use of a null virtual interface") != std::string::npos);
    // The write never happens, and nothing after it runs.
    CHECK(run.out == "before\n");
}

// A signal declared inside a GENERATE block of the interface is still a field of
// the instance's own state struct -- a generate block is not a separate instance --
// so a handle reaches it like any other member. It cannot be found by name in the
// body's member list, though, so the representative is located by its position,
// which is identical across instances of one definition.
TEST_CASE("virtual interface: a generate-block member through a handle") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic [7:0] d;
            for (genvar i = 0; i < 2; i++) begin : g logic [7:0] e; end
        endinterface
        module top;
            ibus a(), b();
            virtual ibus v1, v2;
            initial begin
                v1 = a; v2 = b;
                v1.g[0].e = 8'h11;
                v2.g[1].e = 8'h22;
                $display("%h/%h %h/%h", a.g[0].e, a.g[1].e, b.g[0].e, b.g[1].e);
            end
        endmodule
    )");
    CHECK(out == "11/xx xx/22\n");
}

// An interface instantiated INSIDE the interface a handle names is a separate
// instance: a separate state struct and a separate context record, which the
// handle's record says nothing about. Resolving the member by type alone would
// find the nested instance's own signal and then read it off the outer instance's
// record -- the wrong layout off the wrong base, which used to be a segfault.
TEST_CASE("virtual interface: a member of a nested interface instance is refused") {
    const std::string diag = reject(R"(
        interface inner; logic [7:0] d; endinterface
        interface outer; inner i(); logic [7:0] e; endinterface
        module top;
            outer o();
            virtual outer vif;
            initial begin vif = o; vif.i.d = 8'h3; end
        endmodule
    )");
    CHECK(diag.find("a separate instance the handle does not name") != std::string::npos);
}

// A nonblocking write inside an interface subroutine reached through a handle is a
// write through a handle, even though the statement names a bare member: the
// instance is the one formal 0 named. It has to take the deferred-record path like
// any other handle write, or it stages into the representative's block shadow and
// commits into the wrong instance.
TEST_CASE("virtual interface: a nonblocking write inside a subroutine through a handle") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic [7:0] d;
            task automatic put(input logic [7:0] x); d <= x; endtask
        endinterface
        module top;
            ibus a(), b();
            virtual ibus v1, v2;
            initial begin
                v1 = a; v2 = b;
                v1.put(8'h11);
                v2.put(8'h22);
                #1 $display("a=%h b=%h", a.d, b.d);
            end
        endmodule
    )");
    CHECK(out == "a=11 b=22\n");
}

// An event member is woken through its own object's intrusive list, not through
// the member's signal wait buckets, and the object lives in the instance the handle
// names. Waiting on it has to park on that object -- parking on the vif waiter list
// instead never woke at all, because `-> vif.e` fires the object.
TEST_CASE("virtual interface: waiting on an event member through a handle") {
    const std::string out = run_capture(R"(
        interface ibus; event e; endinterface
        module top;
            ibus a(), b();
            virtual ibus v1, v2;
            initial begin
                v1 = a; v2 = b;
                fork begin @(v2.e); $display("b at %0t", $time); end join_none
                #1 -> v1.e;
                #1 -> v2.e;
                #1 $display("done");
            end
        endmodule
    )");
    // Only b's event wakes it, at 2 -- not a's at 1.
    CHECK(out == "b at 2\ndone\n");
}

// The run-time null report names what was actually null. A virtual interface is
// bound to an elaborated instance, not constructed with `new`, so the class-handle
// wording would misdirect.
TEST_CASE("virtual interface: a null handle reports as an interface, not a class") {
    const test::DesignRun run = test::run_design_captured(R"(
        interface ibus; logic [7:0] d; endinterface
        module top;
            ibus a();
            virtual ibus v;
            initial begin v = a; v = null; $display("before"); v.d = 8'h1; end
        endmodule
    )");
    CHECK(run.err.find("use of a null virtual interface") != std::string::npos);
    CHECK(run.err.find("names no interface instance") != std::string::npos);
    CHECK(run.err.find("(LRM 25.9)") != std::string::npos);
    CHECK(run.err.find("class handle") == std::string::npos);
    CHECK(run.out == "before\n");
}

// The UVM driver shape (easyUVM driver.sv:26): the handle is a CLASS PROPERTY and
// the nonblocking write executes inside a class task. The target is the interface
// SIGNAL the handle names (LRM 25.9), not the property, so the write stages like
// any other NBA -- the guard used to walk past the handle access to the handle's
// own storage class and refuse this as "a class property".
//
// The timing is the point (LRM 10.4.2): a reader in the same time step, after the
// task returned, still sees the old values; the update commits in that instant's
// NBA region, which is what wakes the negedge watcher at time 0.
TEST_CASE("virtual interface: a nonblocking write in a class task lands in the NBA region") {
    const std::string out = run_capture(R"(
        interface ibus; logic valid; logic [31:0] A; endinterface
        class drv;
            virtual ibus vif;
            task put();
                vif.valid <= 1'b0;
                vif.A <= 'x;
            endtask
        endclass
        module top;
            ibus bus();
            drv d;
            initial begin
                bus.valid = 1'b1; bus.A = 32'd5;
                d = new; d.vif = bus;
                d.put();
                $display("same-step %b %h", bus.valid, bus.A);
            end
            // 1 -> 0 is the only negedge here (x -> 1 above is a posedge), so this
            // wakes exactly when the staged write commits -- still time 0.
            initial @(negedge bus.valid) $display("committed %b %h %0t", bus.valid, bus.A, $time);
        endmodule
    )");
    CHECK(out == "same-step 1 00000005\ncommitted 0 xxxxxxxx 0\n");
}

// The full easyUVM reset loop: forever { clear; @(posedge vif.rst); } forked from
// the module. Each pass stages its writes in the instant it executes, so the
// values dirtied between reset edges are clean again one step after the edge.
TEST_CASE("virtual interface: the UVM reset loop clears signals on each reset edge") {
    const std::string out = run_capture(R"(
        interface ibus; logic rst; logic valid; logic [31:0] A; endinterface
        class drv;
            virtual ibus vif;
            task reset_signals();
                forever begin
                    vif.valid <= '0;
                    vif.A <= 'x;
                    @(posedge vif.rst);
                end
            endtask
        endclass
        module top;
            ibus bus();
            drv d;
            initial begin
                bus.rst = 0; bus.valid = 1'b1; bus.A = 32'hdeadbeef;
                d = new; d.vif = bus;
                fork d.reset_signals(); join_none
                #1 $display("t1 %b %h", bus.valid, bus.A);
                bus.valid = 1'b1; bus.A = 32'h55;
                #1 bus.rst = 1;
                #1 $display("t3 %b %h", bus.valid, bus.A);
                $finish;
            end
        endmodule
    )");
    CHECK(out == "t1 0 xxxxxxxx\nt3 0 xxxxxxxx\n");
}

// One handle, retargeted between the write's execution and the NBA region: the
// update lands on the instance the handle named WHEN THE STATEMENT EXECUTED
// (LRM 10.4.2 evaluates now, defers only the update; 25.9 says which instance),
// exactly as the record path bakes the destination in at staging time.
TEST_CASE("virtual interface: a retargeted handle does not move a staged write") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        class drv;
            virtual ibus vif;
            task put(input logic [7:0] x); vif.d <= x; endtask
        endclass
        module top;
            ibus a(), b();
            drv m;
            initial begin
                a.d = 8'h05; b.d = 8'h06;
                m = new; m.vif = a;
                m.put(8'h11);
                m.vif = b;
                m.put(8'h22);
                #1 $display("a=%h b=%h", a.d, b.d);
            end
        endmodule
    )");
    CHECK(out == "a=11 b=22\n");
}

// Select forms through the handle in a class task: a whole vector member, a bit
// select and a part select of one, and an element of an unpacked-array member.
// Each stages its own record with the positioned value and write mask, so the
// two selects of `v` merge and the untouched bits keep their old value.
TEST_CASE("virtual interface: nonblocking selects through a handle in a class task") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic [15:0] v, w;
            logic [7:0] arr[4];
        endinterface
        class drv;
            virtual ibus vif;
            task go();
                vif.w <= 16'habcd;
                vif.v[0] <= 1'b1;
                vif.v[11:8] <= 4'h7;
                vif.arr[2] <= 8'h9a;
            endtask
        endclass
        module top;
            ibus bus();
            drv d;
            initial begin
                bus.v = 16'h0; bus.arr[2] = 8'h00;
                d = new; d.vif = bus;
                d.go();
                #1 $display("%h %h %h", bus.v, bus.w, bus.arr[2]);
            end
        endmodule
    )");
    CHECK(out == "0701 abcd 9a\n");
}

// A modport-typed handle nonblocking-writes like the plain-typed one: the modport
// symbol canonicalizes to the same interface signal.
TEST_CASE("virtual interface: a nonblocking write through a modport-typed handle") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic [7:0] d;
            modport mp(output d);
        endinterface
        class drv;
            virtual ibus.mp vif;
            task put(); vif.d <= 8'h5a; endtask
        endclass
        module top;
            ibus bus();
            drv m;
            initial begin
                m = new; m.vif = bus;
                m.put();
                #1 $display("%h", bus.d);
            end
        endmodule
    )");
    CHECK(out == "5a\n");
}

// A blocking and a nonblocking write to the same member in one time step
// (LRM 10.4.2): the blocking one lands immediately, the nonblocking one was
// scheduled at ITS execution and commits in the NBA region, so it wins the step.
TEST_CASE("virtual interface: blocking and nonblocking writes to one member in one step") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        class drv;
            virtual ibus vif;
            task mix();
                vif.d <= 8'h42;
                vif.d = 8'h13;
            endtask
        endclass
        module top;
            ibus bus();
            drv m;
            initial begin
                m = new; m.vif = bus;
                m.mix();
                $display("active %h", bus.d);
                #1 $display("after %h", bus.d);
            end
        endmodule
    )");
    CHECK(out == "active 13\nafter 42\n");
}

// The split the misnamed diagnostic hid: a nonblocking write THROUGH the handle
// targets an interface signal and works (above); a nonblocking write TO the
// handle property targets class storage and is the real class-property NBA gap
// (legal SV -- LRM 6.21 bans only continuous forms on a non-static property --
// but an object body has no per-object NBA shadow). The refusal must name the
// property, and only fire for it.
TEST_CASE("virtual interface: NBA to the handle property itself is the class-property gap") {
    const std::string diag = reject(R"(
        interface ibus; logic [7:0] d; endinterface
        class drv;
            virtual ibus vif;
        endclass
        module top;
            ibus bus();
            drv m;
            initial begin
                m = new;
                m.vif <= bus;
            end
        endmodule
    )");
    CHECK(diag.find("nonblocking assignment to a class property is not supported") !=
          std::string::npos);
}

// Intra-assignment timing on a nonblocking write through a handle (LRM 9.4.5 +
// 25.9). The deferred record carries the destination pointer and the instance
// context the handle resolved to AT ARM TIME, which is LRM 10.4.2's rule and not
// an optimization: "If variable_lvalue requires an evaluation, such as an index
// expression, class handle, or virtual interface reference, it shall be evaluated
// at the same time as the expression on the right-hand side."
//
// Two instances, the handle pointing at the second: the update must land in the
// second and leave the first untouched. Not expressible against iverilog (no
// interface support at all), so this is derived from 10.4.2 -- and it is the
// assertion the old refusal existed to make unnecessary, because the wrong answer
// (committing into the representative instance) is silent.
TEST_CASE("virtual interface: intra-assignment delay commits into the handle's instance") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        module top;
            ibus b0(); ibus b1();
            virtual ibus vif;
            initial begin
                b0.d = 8'h00;
                b1.d = 8'h00;
                vif  = b1;
                #1 vif.d <= #5 8'ha5;
                #4 $display("t=%0t b0=%h b1=%h", $time, b0.d, b1.d);
                #2 $display("t=%0t b0=%h b1=%h", $time, b0.d, b1.d);
                $finish;
            end
        endmodule
    )");
    CHECK(out == "t=5 b0=00 b1=00\nt=7 b0=00 b1=a5\n");
}

// The wake goes with the value. A vif member is a scalar with real edge semantics
// (`@(posedge b1.d)` is legal, unlike `@(posedge mem[i])`), so the commit cannot
// wake level-only the way the array path does -- it wakes PER RECORD under the
// instance context the record captured. The waiter on the written instance fires
// once, at the deferred instant; the waiter on the twin never fires.
TEST_CASE("virtual interface: intra-assignment delay wakes only the written instance") {
    const std::string out = run_capture(R"(
        interface ibus; logic d; endinterface
        module top;
            ibus b0(); ibus b1();
            virtual ibus vif;
            initial begin
                b0.d = 1'b0;
                b1.d = 1'b0;
                vif  = b1;
                #1 vif.d <= #5 1'b1;
                #20 $finish;
            end
            always @(posedge b1.d) $display("t=%0t posedge b1", $time);
            always @(posedge b0.d) $display("t=%0t posedge b0", $time);
        endmodule
    )");
    CHECK(out == "t=6 posedge b1\n");
}

// The event form takes the same pointer-carrying record as the delay form: the
// countdown changes when the update lands, not where.
TEST_CASE("virtual interface: intra-assignment event commits into the handle's instance") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        module top;
            ibus b0(); ibus b1();
            virtual ibus vif;
            logic clk = 0;
            always #5 clk = ~clk;
            initial begin
                b0.d = 8'h00;
                b1.d = 8'h00;
                vif  = b1;
                #1 vif.d <= repeat(2) @(posedge clk) 8'h3c;
                #10 $display("t=%0t b0=%h b1=%h", $time, b0.d, b1.d);
                #12 $display("t=%0t b0=%h b1=%h", $time, b0.d, b1.d);
                $finish;
            end
        endmodule
    )");
    CHECK(out == "t=11 b0=00 b1=00\nt=23 b0=00 b1=3c\n");
}

// A write through a handle after the trigger of an event-controlled update to the same
// member commits after the update (LRM 4.6 b), 10.4.2; docs/design/intra-assignment-
// timing.md, "Order against plain NBAs"), in the instance the handle names, and a plain
// write to the twin instance is not disturbed by the pending record. The same holds
// when the update is a delayed one. Derived from the LRM clauses: iverilog 13 has no
// interface support.
TEST_CASE("virtual interface: a plain write after the trigger commits after a timed update") {
    SUBCASE("event control") {
        const std::string out = run_capture(R"(
            interface ibus; logic [7:0] d; endinterface
            module top;
                ibus b0(); ibus b1();
                virtual ibus vif;
                event e;
                initial begin
                    b0.d = 8'h00;
                    b1.d = 8'h00;
                    vif  = b1;
                    vif.d <= @e 8'h11;
                    #1;
                    -> e;
                    vif.d <= 8'h22;
                    b0.d  <= 8'h33;
                    #1 $display("b0=%h b1=%h", b0.d, b1.d);
                    $finish;
                end
            endmodule
        )");
        CHECK(out == "b0=33 b1=22\n");
    }
    SUBCASE("delay") {
        const std::string out = run_capture(R"(
            interface ibus; logic [7:0] d; endinterface
            module top;
                ibus b0(); ibus b1();
                virtual ibus vif;
                initial begin
                    b0.d = 8'h00;
                    b1.d = 8'h00;
                    vif  = b1;
                    vif.d <= #1 8'h11;
                    #1;
                    vif.d <= 8'h22;
                    b0.d  <= 8'h33;
                    #1 $display("b0=%h b1=%h", b0.d, b1.d);
                    $finish;
                end
            endmodule
        )");
        CHECK(out == "b0=33 b1=22\n");
    }
    // Nothing here names an instance hierarchically, so b0 and b1 are twins of one unit
    // with ids of their own for the member. The write through a handle must still find the
    // record the statement through the same handle armed.
    SUBCASE("event control, twins of one unit") {
        const std::string out = run_capture(R"(
            interface ibus; logic [7:0] d; endinterface
            module top;
                ibus b0(); ibus b1();
                virtual ibus v0, v1;
                event e;
                initial begin
                    v0 = b0;
                    v1 = b1;
                    v0.d = 8'h00;
                    v1.d = 8'h00;
                    v1.d <= @e 8'h11;
                    #1;
                    -> e;
                    v1.d <= 8'h22;
                    v0.d <= 8'h33;
                    #1 $display("b0=%h b1=%h", v0.d, v1.d);
                    $finish;
                end
            endmodule
        )");
        CHECK(out == "b0=33 b1=22\n");
    }
    SUBCASE("delay, twins of one unit") {
        const std::string out = run_capture(R"(
            interface ibus; logic [7:0] d; endinterface
            module top;
                ibus b0(); ibus b1();
                virtual ibus v0, v1;
                initial begin
                    v0 = b0;
                    v1 = b1;
                    v0.d = 8'h00;
                    v1.d = 8'h00;
                    v1.d <= #1 8'h11;
                    #1;
                    v1.d <= 8'h22;
                    v0.d <= 8'h33;
                    #1 $display("b0=%h b1=%h", v0.d, v1.d);
                    $finish;
                end
            endmodule
        )");
        CHECK(out == "b0=33 b1=22\n");
    }
}

// A record released while its own member commits -- here by the wake of the first of two
// updates that land in the same pass -- is an update created in the NBA region and commits
// in the next pass. The per-record wake of a member written through a handle pushed it onto
// the list being committed, which the commit then freed whole: the update was lost, and
// the pointer the loop read its records through could be the freed buffer of the list's
// reallocation. Derived from 15.5.1 and 4.6 b): iverilog 13 has no interface support.
TEST_CASE("virtual interface: an update released while its member commits is not lost") {
    const std::string out = run_capture(R"(
        interface ibus; logic d = 0; endinterface
        module top;
            ibus b0();
            virtual ibus vif;
            initial begin
                vif = b0;
                vif.d <= #1 1'b1;
                vif.d <= #1 1'b1;
                b0.d <= @(posedge b0.d) 1'b0;
                b0.d <= @(posedge b0.d) 1'b0;
                #3 $display("d=%0d", b0.d);
                $finish;
            end
        endmodule
    )");
    CHECK(out == "d=0\n");
}

// An unpacked struct member written through a handle (LRM 25.9, 10.4.2) -- a leaf, a
// whole struct, an element of an array of structs -- lands in the instance the handle
// names, wakes that instance's waiters, and agrees with the same write made by a
// hierarchical name. The backend classified such a member as an aggregate target but
// lowered the write to the array queue's record, under an id that names no queue: the
// value was silently dropped (a blocking write was not), and in a design with a second
// queue the record was replayed by the wrong commit. Derived from the LRM: iverilog 13
// has neither interfaces nor unpacked structs.
TEST_CASE("virtual interface: a nonblocking write to a struct member through a handle") {
    const std::string out = run_capture(R"(
        typedef struct { int a; int b; logic [7:0] c; } S_t;
        interface ibus; S_t s; S_t t; S_t sa[2]; bit hit; always @(s.b) hit = 1; endinterface
        module top;
            ibus a(), b();
            virtual ibus v1, v2;
            S_t src;
            initial begin
                v1 = a; v2 = b;
                src.a = 11; src.b = 12; src.c = 8'h5a;
                v1.s.b <= 7;
                v2.s.b <= 8;
                b.s.b  <= 9;
                a.t.b  <= 1;
                v1.t <= src;
                v2.sa[1].c <= 8'h33;
                #1 $display("s.b %0d %0d t %0d %0d %h sa %h hit %0d %0d",
                            a.s.b, b.s.b, a.t.a, a.t.b, a.t.c, b.sa[1].c, a.hit, b.hit);
            end
        endmodule
    )");
    CHECK(out == "s.b 7 9 t 11 12 5a sa 33 hit 1 1\n");
}

// LRM 25.9, 10.4.2, 11.5.1. Only the instances named directly have a write to some bits.
TEST_CASE("virtual interface: a write to bits of a member and one through a handle are performed in order") {
    CHECK(run_capture(R"(
        interface ibus; logic [7:0] x; endinterface
        module top;
            ibus a(), b(), c();
            virtual ibus v, w;
            initial begin
                v = b; w = c;
                v.x <= 8'h55;
                b.x[3:0] <= 4'h7;
                c.x[3:0] <= 4'h7;
                w.x <= 8'h55;
                #1 $display("%h %h", b.x, c.x);
            end
        endmodule
    )") == "57 55\n");
}

// LRM 6.20.3, 25.9. A type parameter makes one member an `int` or a struct.
TEST_CASE("virtual interface: nonblocking writes through handles to two specializations of one interface") {
    CHECK(run_capture(R"(
        interface ibus #(type T = int); T m; endinterface
        module top;
            typedef struct { int a; logic [7:0] b; } P;
            ibus #(int) i();
            ibus #(P) p();
            virtual ibus #(int) vi;
            virtual ibus #(P) vp;
            initial begin
                vi = i; vp = p;
                vi.m <= 1;
                vp.m.a <= 2;
                vp.m.b[3:0] <= 4'h7;
                p.m.b <= 8'h50;
                p.m.b[0] <= 1'b1;
                #1 $display("%0d %0d %h", i.m, p.m.a, p.m.b);
            end
        endmodule
    )") == "1 2 51\n");
}

// LRM 9.4.2, 25.9. The handle's waiter hears the instance's nonblocking updates.
TEST_CASE("virtual interface: a nonblocking write to a struct member wakes a wait through a handle") {
    CHECK(run_capture(R"(
        interface ibus; typedef struct { int f; } S; S s; endinterface
        module top;
            ibus b();
            virtual ibus v = b;
            initial begin
                wait (v.s.f == 1) $display("whole");
                wait (v.s.f == 3) $display("part");
            end
            initial begin
                #1 b.s.f <= 1;
                #1 b.s.f[1] <= 1'b1;
                #1 $display("end");
            end
        endmodule
    )") == "whole\npart\nend\n");
}

// A whole string member written through a handle. Its type was not known to the
// classification that runs before lowering, which staged the write in a string record
// while counting the member as a scalar: nothing committed the record.
TEST_CASE("virtual interface: a nonblocking write to a string member through a handle") {
    const std::string out = run_capture(R"(
        interface ibus; string name; endinterface
        module top;
            ibus a(), b();
            virtual ibus v1, v2;
            initial begin
                v1 = a; v2 = b;
                v1.name <= "one";
                v2.name <= "two";
                #1 $display("%s %s", a.name, b.name);
            end
        endmodule
    )");
    CHECK(out == "one two\n");
}

// Several kinds of deferred write through handles to twin instances in one loop: a struct
// member and a whole queue. Each kind has its own record queue, so a record sent to the
// wrong one was read back as the other's shape (a crash in the JIT'd commit).
TEST_CASE("virtual interface: struct-member and whole-queue writes to twin instances") {
    const std::string out = run_capture(R"(
        typedef struct { int a; int b; } S_t;
        interface ibus; S_t s; int q[$]; endinterface
        module top;
            ibus b0(), b1();
            virtual ibus vifs[2];
            int src[$];
            initial begin
                vifs[0] = b0; vifs[1] = b1;
                src.push_back(5);
                foreach (vifs[i]) begin
                    vifs[i].s.a <= 7 + i;
                    vifs[i].q <= src;
                end
                #1 $display("b0 %0d %0d b1 %0d %0d", b0.s.a, b0.q.size(), b1.s.a, b1.q.size());
            end
        endmodule
    )");
    CHECK(out == "b0 7 1 b1 8 1\n");
}

// An interface with an unpacked struct member, instantiated twice, whose members are
// waited on and written through handles (LRM 25.9, 9.4.2). The backend made a storage
// type for each use of a struct, so the instances of one definition got state structs of
// their own and, with them, wait-list layouts of their own: a write through a handle ran
// the code lowered against the first instance on its twin's record, and jumped into
// garbage ("internal error"). The instances of a definition must lay out alike whatever
// their members are. Each subcase is the plain design plus struct members, so what the
// plain design prints is the oracle (iverilog 13 has neither interfaces nor unpacked
// structs). The first handle waits on the instance the backend lowers against, the
// second on its twin, and a direct waiter on the twin wakes with the second.
TEST_CASE("virtual interface: twin instances of an interface with an unpacked struct member") {
    constexpr std::string_view top = R"(
        module top;
            ibus u1(), u2();
            virtual ibus v1, v2, w, y;
            integer at1 = -1, at2 = -1, atd = -1;
            initial begin v1 = u1; #1; @(v1.mem[1]) at1 = $time; end
            initial begin v2 = u2; #1; @(v2.mem[1]) at2 = $time; end
            initial begin #1; @(u2.mem[1]) atd = $time; end
            initial begin
                #2; w = u2; w.mem[1] = 8'h11;
                #1; w = u1; w.mem[1] = 8'h22;
            end
            initial #4 $display("at %0d %0d %0d mem %h %h", at1, at2, atd, u1.mem[1], u2.mem[1]);
    )";
    const auto design = [&](std::string_view interface_text, std::string_view tail) {
        return std::string(interface_text) + std::string(top) + std::string(tail) + "endmodule\n";
    };
    const std::string plain = run_capture(design("interface ibus; logic [7:0] mem [0:3]; endinterface\n", ""));
    CHECK(plain == "at 3 2 2 mem 22 11\n");

    SUBCASE("a struct type declared in the interface") {
        CHECK(run_capture(design(R"(
            interface ibus;
                typedef struct { int a; } s_t;
                s_t s;
                logic [7:0] mem [0:3];
            endinterface
        )", R"(
            initial begin
                #5; y = u2; y.s.a = 7; u1.s.a = 3;
                #1 $display("s %0d %0d", u1.s.a, u2.s.a);
            end
        )")) == plain + "s 3 7\n");
    }
    SUBCASE("a struct type declared outside, members before the array, an array of structs") {
        CHECK(run_capture(design(R"(
            typedef struct { int a; logic [3:0] b; } t_t;
            interface ibus;
                t_t s;
                t_t sa [0:1];
                logic [7:0] mem [0:3];
            endinterface
        )", R"(
            initial begin
                #5; y = u2; y.s.a = 7; y.sa[1].b = 4'h9; u1.sa[0].a = 3;
                #1 $display("s %0d %h %0d", u2.s.a, u2.sa[1].b, u1.sa[0].a);
            end
        )")) == plain + "s 7 9 3\n");
    }
    SUBCASE("two struct members of different types, nested, with an array and a string inside") {
        CHECK(run_capture(design(R"(
            interface ibus;
                logic [7:0] mem [0:3];
                typedef struct { int a; } in_t;
                typedef struct { in_t i; logic [7:0] arr [0:1]; string name; } out_t;
                out_t o;
                in_t x;
            endinterface
        )", R"(
            initial begin
                #5; y = u2; y.o.i.a = 5; y.o.arr[1] = 8'h66; y.o.name = "two"; y.x.a = 9;
                #1 $display("o %0d %h %s x %0d / %0d", u2.o.i.a, u2.o.arr[1], u2.o.name, u2.x.a, u1.o.i.a);
            end
        )")) == plain + "o 5 66 two x 9 / 0\n");
    }
}

// Instances of one definition bound to different interface instances, nets and
// events, through a parent's own port too: each instance reaches what its own
// parent binds (LRM 23.3.3, 25.3), however many instances share the body.
TEST_CASE("ports: instances of one definition reach what their own parents bind") {
    const std::string out = run_capture(R"(
        interface bus_if;
            logic [7:0] data;
            logic       valid;
            modport s(input data, input valid);
            task automatic put(input logic [7:0] d);
                data  = d;
                valid = 1;
            endtask
        endinterface
        module consumer(bus_if.s b, output logic [7:0] seen);
            always @(b.data) seen = b.data + 1;
        endmodule
        module producer(bus_if b, input logic [7:0] base);
            virtual bus_if vb;
            initial begin
                vb = b;
                #1 b.put(base);
                #1 vb.data = base + 8'd2;
            end
        endmodule
        module pair(bus_if b, input logic [7:0] base, output logic [7:0] seen);
            producer p(.b(b), .base(base));
            consumer c(.b(b), .seen(seen));
        endmodule
        module leafio(inout wire [7:0] io, input logic [7:0] v, input logic en);
            assign io = en ? v : 8'bz;
        endmodule
        module midio(inout wire [7:0] io, input logic [7:0] v, input logic en);
            leafio l(.io(io), .v(v), .en(en));
        endmodule
        module evp(ref event e, output int n);
            initial n = 0;
            always @(e) n = n + 1;
        endmodule
        module top;
            bus_if b0();
            bus_if b1();
            logic [7:0] s0, s1;
            pair p0(.b(b0), .base(8'd10), .seen(s0));
            pair p1(.b(b1), .base(8'd40), .seen(s1));
            wire [7:0] w0, w1;
            logic e0 = 1, e1 = 0;
            midio m0(.io(w0), .v(8'd5), .en(e0));
            midio m1(.io(w1), .v(8'd6), .en(e1));
            midio m2(.io(w1), .v(8'd7), .en(e0));
            event x0, x1;
            int n0, n1;
            evp v0(.e(x0), .n(n0));
            evp v1(.e(x1), .n(n1));
            initial begin
                #3;
                $display("s0=%0d s1=%0d b0=%0d/%0b b1=%0d/%0b", s0, s1, b0.data, b0.valid, b1.data, b1.valid);
                $display("w0=%0d w1=%0d", w0, w1);
                ->x0;
                #1 ->x0;
                ->x1;
                #1 $display("n0=%0d n1=%0d", n0, n1);
            end
        endmodule
    )");
    CHECK(out == "s0=13 s1=43 b0=12/1 b1=42/1\nw0=5 w1=7\nn0=2 n1=1\n");
}

// A port copy of a block writes its child's port and reads the child's output,
// so the signals it reaches are another instance's, whose readers it must wake.
// Two instances of one block reach two different children, and each write must
// wake the reader in the child that block's own instance holds.
TEST_CASE("bindings: twin instances write the ports of their own children and wake their readers") {
    const std::string out = run_capture(R"(
        module child(input logic [7:0] d, output logic [7:0] q);
            assign q = d + 8'd1;
        endmodule
        module twin(input logic [7:0] x, output logic [7:0] y);
            logic [7:0] m;
            child c(.d(x), .q(m));
            assign y = m + 8'd100;
        endmodule
        module top;
            logic [7:0] x0 = 0, x1 = 0;
            wire [7:0] y0, y1;
            twin t0(.x(x0), .y(y0));
            twin t1(.x(x1), .y(y1));
            initial begin
                #1 $display("%0d %0d", y0, y1);
                x0 = 8'd5;
                #1 $display("%0d %0d", y0, y1);
                x1 = 8'd20;
                #1 $display("%0d %0d", y0, y1);
                x0 = 8'd6; x1 = 8'd21;
                #1 $display("%0d %0d", y0, y1);
            end
        endmodule
    )");
    CHECK(out == "101 101\n106 101\n106 121\n107 122\n");
}

// Hierarchical references from the twins of one block reach different targets:
// each writes the variable of its own child, whose continuous assignment must
// wake, and both add to one package variable, which belongs to no instance.
TEST_CASE("bindings: twin instances reach their own children and a package variable by name") {
    const std::string out = run_capture(R"(
        package p;
            logic [15:0] total = 0;
        endpackage
        module leaf;
            logic [7:0] v = 0;
            wire [7:0] dbl = v * 2;
        endmodule
        module holder(input logic [7:0] step);
            leaf l();
            initial begin
                #1 l.v = step;
                #2 l.v = l.v + step;
                #1 p::total = p::total + 16'(l.dbl);
            end
        endmodule
        module top;
            holder h0(.step(8'd1));
            holder h1(.step(8'd10));
            initial begin
                #2 $display("%0d %0d", h0.l.dbl, h1.l.dbl);
                #3 $display("%0d %0d %0d", h0.l.dbl, h1.l.dbl, p::total);
            end
        endmodule
    )");
    CHECK(out == "2 20\n4 40 44\n");
}

// LRM 25.9 does not restrict where a virtual interface variable lives, and a handle
// is one plain word, so a queue, a dynamic array and an associative array each hold
// one per element: a member read or write, a subroutine call and a pass to a formal
// all go through the element's word. The three instances differ, so a mixed-up handle
// shows in the values. Reading an element that does not exist yields the default,
// `null` (Table 7-1, 7.4.5, 7.8.6), and does not create it. Oracle: the text of
// LRM 25.9 and 7.4-7.10 (iverilog 13 has no interface support).
TEST_CASE("virtual interface: queue, dynamic array and associative array elements") {
    const std::string out = run_capture(R"(
        interface ibus;
            logic [7:0] d;
            task automatic put(input logic [7:0] v); d = v; #1 d = d + 1; endtask
            function automatic logic [7:0] get(); return d; endfunction
        endinterface
        module top;
            ibus a(), b(), c();
            virtual ibus q[$];
            virtual ibus da[];
            virtual ibus aa[string];
            task automatic drive(virtual ibus v, input logic [7:0] x);
                v.d = x;
            endtask
            initial begin
                q.push_back(a);
                q.push_back(b);
                da = new[3];
                da[1] = c;
                aa["a"] = a;
                aa["c"] = c;
                q[0].d  = 8'h11;
                da[1].d = 8'h33;
                drive(q[1], 8'h22);
                $display("%h %h %h", a.d, b.d, c.d);
                q[1].put(8'h40);
                aa["c"].put(8'h50);
                $display("%h %h %h", a.d, b.d, c.d);
                $display("%h %h", aa["a"].get(), da[1].get());
                $display("%0d %0d %0d %0d", da[0] == null, da[1] == c, q[0] == a, q[0] == b);
                $display("%0d %0d %0d", q[5] == null, aa["zz"] == null, aa.num());
                $display("%0d %0d", q.pop_front() == a, q.size());
                foreach (da[i]) if (da[i] != null) da[i].d = 8'(i) + 8'd100;
                $display("%0d", c.d);
            end
        endmodule
    )");
    CHECK(out == "11 22 33\n11 41 51\n11 51\n1 1 1 0\n1 1 2\n1 1\n101\n");
}

// An element is a handle value: copying a queue copies the words, so a write through
// the copy lands in the same instance, and the whole-container operations that move
// elements (reverse, insert, delete, element swap) move the handles with them.
// Oracle: LRM 25.9, 7.10.2 and 7.12.2 text.
TEST_CASE("virtual interface: container elements are copied and reordered as handles") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        module top;
            ibus a(), b();
            virtual ibus q[$], r[$], tmp;
            initial begin
                q.push_back(a);
                q.push_back(b);
                q.push_back(a);
                r = q;
                r[1].d = 8'h0b;
                q[2].d = 8'h0a;
                q[0].d = q[2].d + 8'd1;
                $display("%h %h", a.d, b.d);
                q[2] = null;
                q.reverse();
                $display("%0d %0d %0d", q[0] == null, q[1] == b, q[2] == a);
                tmp = q[1]; q[1] = q[2]; q[2] = tmp;
                $display("%0d %0d", q[1] == a, q[2] == b);
                q.insert(1, b);
                $display("%0d %0d %0d", q.size(), q[1] == b, q[3] == b);
                q.delete(0);
                $display("%0d %0d", q.size(), q[0] == b);
                q.delete();
                $display("%0d", q.size());
            end
        endmodule
    )");
    CHECK(out == "0b 0b\n1 1 1\n1 1\n4 1 1\n3 1\n0\n");
}

// The shapes a testbench builds on top of that: a queue of handles as a class
// property filled by a method and walked by a task, a mailbox of handles, a fixed
// array of handles reordered in place, and a function that returns an element.
// Oracle: LRM 25.9, 15.4 and 7.12.2 text.
TEST_CASE("virtual interface: handles in a class property queue, a mailbox and a fixed array") {
    const std::string out = run_capture(R"(
        interface ibus; logic [7:0] d; endinterface
        class Env;
            virtual ibus vifs[$];
            function void add(virtual ibus v); vifs.push_back(v); endfunction
            task poke(); foreach (vifs[i]) vifs[i].d = 8'(i + 1); endtask
            function virtual ibus pick(int i); return vifs[i]; endfunction
        endclass
        module top;
            ibus a(), b();
            virtual ibus pair[2], got, p;
            mailbox #(virtual ibus) mb = new;
            initial begin
                Env e = new;
                e.add(a); e.add(b);
                e.poke();
                $display("%0d %0d", a.d, b.d);
                got = b;
                mb.put(got);
                got = null;
                mb.get(got);
                got.d = 8'd9;
                $display("%0d", b.d);
                pair[0] = a; pair[1] = b;
                pair.reverse();
                pair[0].d = 8'd7;
                $display("%0d %0d", a.d, b.d);
                p = e.pick(0);
                p.d = 8'd5;
                $display("%0d %0d", a.d, p == a);
            end
        endmodule
    )");
    CHECK(out == "1 2\n9\n1 7\n5 1\n");
}

// LRM 25.9, 10.4.2. A handle names one specialization of the interface, whose members can have
// other types than those of the next.
TEST_CASE("nonblocking writes through handles to two specializations of an interface are kept apart") {
    CHECK(run_capture(R"(
        interface bus #(int W = 8);
          struct { logic [31:0] addr; logic [W-1:0] data; longint stamp; int id; } s;
          logic [W-1:0] m [2];
        endinterface
        class driver #(int W = 8);
          virtual bus #(W) vif;
          task send(logic [W-1:0] d, int i);
            vif.s.data <= d; vif.s.stamp <= 64'h1122334455667788; vif.s.id <= i; vif.m[i] <= ~d;
          endtask
        endclass
        module top;
          bus #(8) a(); bus #(32) b0(); bus #(32) b1();
          driver #(8) da = new; driver #(32) d0 = new, d1 = new;
          initial begin
            da.vif = a; d0.vif = b0; d1.vif = b1;
            da.send(8'h5a, 0); d0.send(32'h12345678, 1); d1.send(32'h89abcdef, 0);
            #1;
            $display("%h %h %0d %h", a.s.data, a.s.stamp, a.s.id, a.m[0]);
            $display("%h %h %0d %h", b0.s.data, b0.s.stamp, b0.s.id, b0.m[1]);
            $display("%h %h %0d %h", b1.s.data, b1.s.stamp, b1.s.id, b1.m[0]);
            d1.send(32'h0, 1); #1 $display("%h %h", b1.s.data, b1.m[1]);
          end
        endmodule
    )") == "5a 1122334455667788 0 a5\n12345678 1122334455667788 1 edcba987\n"
           "89abcdef 1122334455667788 0 76543210\n00000000 ffffffff\n");
}

// LRM 25.9: what a design connects to an instance is no part of the interface's type.
TEST_CASE("a handle's nonblocking write reaches an instance whether or not its net has a pullup") {
    CHECK(run_capture(R"(
        interface i2c; wire sda; logic oe; logic [3:0] m [2]; string s; assign sda = oe ? 1'b0 : 1'bz; endinterface
        module top;
          i2c bus0(); i2c bus1(); virtual i2c v;
          pullup (bus0.sda);
          initial begin
            v = bus0; v.oe <= 1; v.m[1] <= 3; v.s <= "a";
            #1 v = bus1; v.oe <= 1; v.m[1] <= 5; v.s <= "b"; v.m[0] <= #1 7;
            #2 $display("%b %0d %s, %b %0d %s %0d", bus0.sda, bus0.m[1], bus0.s, bus1.sda, bus1.m[1], bus1.s, bus1.m[0]);
          end
        endmodule
    )") == "0 3 a, 0 5 b 7\n");
}

// LRM 6.22: a type declared in the interface is another one in each instance. The handle's type is
// still the same (25.9).
TEST_CASE("a handle's nonblocking write reaches an instance whose signals have types local to it") {
    for (const std::string local : { "class K; int y; endclass K k;", "typedef struct { int a; } t_t; t_t k [$];" }) {
        const std::string out = run_capture(R"(
            interface ifc;
              )" + local + R"(
              string n; logic [7:0] m [2]; struct { logic [7:0] f; int g; } s;
            endinterface
            module top;
              ifc b0(); ifc b1(); virtual ifc v;
              initial begin
                v = b0; v.n <= "5"; v.s.f <= 6; v.m[1] <= 7;
                #1 v = b1; v.n <= "9"; v.s.f <= 10; v.m[1] <= 11;
                #1 $display("%s %0d %0d, %s %0d %0d", b0.n, b0.s.f, b0.m[1], b1.n, b1.s.f, b1.m[1]);
              end
            endmodule)");
        CHECK_MESSAGE(out == "5 6 7, 9 10 11\n", local << " gave " << out);
    }
}

// LRM 9.4.5, 10.4.2, 25.9.
TEST_CASE("a write to some bits through a handle goes with a timed write to another instance") {
    CHECK(run_capture(R"(
        interface bus; struct { logic [7:0] d; int id; } s; logic [7:0] m [2]; logic [7:0] x; endinterface
        module top;
          bus a(); bus b(); virtual bus v = a;
          initial begin
            v.s.d[3:0] <= 5; v.m[1][3:0] <= 5; v.x[3:0] <= 5;
            b.s.d <= #1 7; b.s.id <= #1 8; b.m[1] <= #1 9; b.x <= #1 10;
            #2 $display("%h %h %h, %h %0d %h %h", a.s.d, a.m[1], a.x, b.s.d, b.s.id, b.m[1], b.x);
          end
        endmodule
    )") == "x5 x5 x5, 07 8 09 0a\n");
}

// LRM 9.4.2, 25.9.
TEST_CASE("a write to one specialization of an interface wakes only the readers of its instance") {
    CHECK(run_capture(R"(
        interface bus #(int W = 8); logic [W-1:0] data; logic en; int n = 0; always @(posedge en) n++; endinterface
        module top;
          bus #(8) a(); bus #(40) b0(); bus #(40) b1(); int na, n0, n1;
          virtual bus #(8) va = a; virtual bus #(40) v = b1;
          always @(a.en) na++;
          always @(b0.en) n0++;
          always @(b1.en) n1++;
          initial begin
            a.en = 0; b0.en = 0; b1.en = 0;
            #1 na = 0; n0 = 0; n1 = 0;
            va.en <= 1;
            #1 $display("%0d %0d %0d, %0d %0d %0d", na, n0, n1, a.n, b0.n, b1.n);
            v.en <= 1;
            #1 $display("%0d %0d %0d, %0d %0d %0d", na, n0, n1, a.n, b0.n, b1.n);
          end
        endmodule
    )") == "1 0 0, 1 0 0\n1 0 1, 1 0 1\n");
}
