#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Capture.h"
#include "Lower.h"
#include "Subprocess.h"
#include "ir/Module.h"

using namespace clotho;
using test::reject;
using test::run_capture;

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

// LRM 25.9 again, for a port that some instance connects: its address is read from the
// instance's record, and a null handle names none.
TEST_CASE("virtual interface: a null handle to a connected port is a located fatal") {
    for (const std::string_view member : { "r", "io" }) {
        CAPTURE(member);
        const std::string src = "interface ibus(ref int r, inout wire io);\n"
                                "endinterface\n"
                                "module top;\n"
                                "    int x;\n"
                                "    wire w;\n"
                                "    ibus bus(x, w);\n"
                                "    virtual ibus vif;\n"
                                "    initial begin\n"
                                "        $display(\"before\");\n"
                                "        $display(vif." + std::string(member) + ");\n"
                                "        $display(\"after\");\n"
                                "    end\n"
                                "endmodule\n";

        const test::DesignRun run = test::run_design_captured(src);

        CHECK(run.out == "before\n");
        CHECK(test::design_exit_code(run) != 0);
        CHECK(run.err.find("fatal: use of a null virtual interface") != std::string::npos);
        CHECK(run.err.find("source:10:") != std::string::npos);
    }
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

// LRM 9.2.2.2.1: an always_comb does not wait for what it writes, so a later write of the
// member by another process does not run it again, whether the member stands in a
// concatenation or in a stream.
TEST_CASE("virtual interface: an always_comb does not wait for a member it writes through a stream") {
    for (const std::string_view target : { "{v.a}", "{>>{v.a}}" }) {
        const std::string out = run_capture(std::string(R"(
            interface ifc; logic [7:0] a, y; endinterface
            module top;
              ifc i();
              virtual ifc v = i;
              logic [7:0] c;
              int runs;
              function automatic logic [7:0] member(bit take);
                virtual ifc h;
                if (take) h = v;
                return h.a;
              endfunction
              function automatic void count(); runs++; endfunction
              always_comb begin )") + std::string(target) +
                                            R"( = v.y; c = member(1); count(); end
              initial begin
                int was;
                i.y = 0;
                #1 i.y = 1;
                #1 was = runs;
                i.a = 9;
                #1 $display("%0d %0d", runs - was, i.a);
              end
            endmodule
        )");
        CHECK_MESSAGE(out == "0 9\n", target, " printed ", out);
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

// LRM 25.9: what a design connects to an instance is no part of a handle's type. `b0` and `b1`
// differ in an open port and in a driver of `w`.
TEST_CASE("virtual interface: instances with different connections") {
    CHECK(run_capture(R"(
        interface ifc(inout wire io);
          logic req;
          wire w;
          assign w = req;
          logic [7:0] m [2];
        endinterface
        module dut(ifc i); assign i.w = 1'bz; endmodule
        module top;
          wire ww;
          ifc b0(.io()), b1(.io(ww));
          dut d(b0);
          virtual ifc v;
          initial begin
            v = b0; v.req = 1; v.m[1] <= 5;
            v = b1; v.req = 0; v.m[1] <= 9;
            #1 $display("%b %b %b %b %0d %0d", b0.req, b1.req, b0.w, b1.w, b0.m[1], b1.m[1]);
          end
        endmodule
    )") == "1 0 1 0 5 9\n");
}

// LRM 14.13, 25.9. `y` connects one net to two ports, so it samples fewer nets than `x`, and
// its samples have other widths in the same order.
TEST_CASE("virtual interface: instances that sample different nets") {
    CHECK(run_capture(R"(
        interface bus(input logic clk, inout wire a, inout wire b, inout wire [31:0] w);
          int n = 0;
          clocking cb @(posedge clk); input a, b, w; endclocking
        endinterface
        module top;
          logic c = 0;
          wire p = 1, q = 0;
          wire [31:0] w = 5;
          bus x(.clk(c), .a(p), .b(q), .w(w));
          bus y(.clk(c), .a(p), .b(p), .w(w));
          virtual bus v = x;
          initial begin
            v.n = 1;
            #5 c = 1;
            #1 $display("%0d %b %b %0d %b %b %0d", x.n, x.cb.a, x.cb.b, x.cb.w, y.cb.a, y.cb.b, y.cb.w);
          end
        endmodule
    )") == "1 1 0 5 1 1 5\n");
}

// Module::vif_slots holds, for each member used through a handle, what the member is in each
// instance: the signal a port is connected to there. `a` and `b` of `y` are one net, those of
// `x` are two.
TEST_CASE("virtual interface: a member is what each instance connects to it") {
    const LowerResult r = lower_buffer("m.sv", R"(
        interface ifc(inout wire a, inout wire b); endinterface
        module top;
          wire p, q;
          ifc y(.a(p), .b(p));
          ifc x(.a(p), .b(q));
          virtual ifc v = y;
          initial $display(v.a, v.b);
        endmodule
    )");
    REQUIRE(r.ok);
    // By instance, in the order of the scope ids.
    const auto signals = [&](std::string_view member) {
        std::vector<std::pair<uint32_t, ir::Signal>> targets;
        for (const ir::VifSlot& slot : r.module->vif_slots) {
            if (slot.member == member) {
                for (const ir::VifSlot::Target& t : slot.targets) {
                    targets.emplace_back(t.scope, t.signal);
                }
            }
        }
        std::ranges::sort(targets);
        std::vector<ir::Signal> out;
        for (const auto& [scope, signal] : targets) {
            out.push_back(signal);
        }
        return out;
    };
    const std::vector<ir::Signal> a = signals("a");
    const std::vector<ir::Signal> b = signals("b");
    REQUIRE(a.size() == 2);
    REQUIRE(b.size() == 2);
    CHECK(a[0] == a[1]);
    CHECK(b[0] == a[0]);
    CHECK(b[1] != a[0]);
}

// LRM 23.3.3, 25.9: a port read through a handle is what is connected to that instance, so
// `always_comb` and `@*`, which follow members read through a handle (docs/lrm/1013.md),
// run again when it changes. `open` leaves its inout port unconnected.
TEST_CASE("virtual interface: inferred sensitivity to a connected port") {
    CHECK(run_capture(R"(
        interface ifc(inout wire n, ref int r);
          logic d = 'z;
          assign n = d;
        endinterface
        module top;
          logic a = 0, b = 0;
          int x = 1, y = 2, z = 3;
          wire na = a, nb = b;
          ifc i0(.n(na), .r(x)), i1(.n(nb), .r(y)), open(.n(), .r(z));
          virtual ifc v0 = i0, v1 = i1, vo = open;
          logic c0, c1, co;
          int s0, s1, so;
          always_comb c0 = v0.n;
          always @* c1 = v1.n;
          always_comb co = vo.n;
          always_comb s0 = v0.r;
          always @* s1 = v1.r;
          always_comb so = vo.r;
          initial begin
            // One net changes at a time, so a process that follows another instance's
            // net is not woken by chance.
            #1 a = 1;
            #1 $display("%b %b %b", c0, c1, co);
            b = 1;
            #1 $display("%b %b %b", c0, c1, co);
            vo.d = 1;
            #1 $display("%b %b %b", c0, c1, co);
            x = 10; y = 11; z = 12;
            #1 $display("%0d %0d %0d", s0, s1, so);
            v1.r = 20; vo.r = 30;
            #1 $display("%0d %0d %0d", s0, s1, so);
          end
        endmodule
    )") == "1 0 z\n1 1 z\n1 1 1\n10 11 12\n10 20 30\n");
}

// A member read behind a test of its handle is not evaluated while the handle is null (LRM
// 11.3.5), so nothing is fatal (25.9). The process waits on the handle, and follows the
// member once an instance is assigned, in each instance of the module.
TEST_CASE("virtual interface: inferred sensitivity through a handle that is null") {
    const std::string out = run_capture(R"(
        interface ifc; logic s = 0; endinterface
        module sub #(parameter int D = 0);
            ifc i();
            virtual ifc v;
            int y;
            logic a, z;
            always_comb if (v != null) y = v.s ? 2 : 1; else y = 0;
            always_comb a = v != null && v.s;
            always @* z = v != null && v.s;
            initial begin
                #(1 + D) $display("%0d %b", y, a);
                #2 v = i;
                #2 $display("%0d %b %b", y, a, z);
                #2 i.s = 1;
                #2 $display("%0d %b %b", y, a, z);
                #2 v = null;
                #2 $display("%0d %b %b", y, a, z);
            end
        endmodule
        module top;
            sub #(0) first();
            sub #(100) second();
        endmodule
    )");
    const std::string one = "0 0\n1 0 0\n2 1 1\n0 0 0\n";
    CHECK(out == one + one);
}

// An explicit control through a null handle is a use of it (LRM 25.9): fatal at the wait,
// for a member by itself as for a term of a list.
TEST_CASE("virtual interface: an event control on a member through a null handle is a located fatal") {
    for (const std::string control : { "@(vi.a)", "@(posedge vi.a)" }) {
        INFO(control);
        const std::string src = "interface ifc; logic a = 0; endinterface\n"
                                "module top;\n"
                                "    ifc i();\n"
                                "    virtual ifc vi;\n"
                                "    initial begin\n"
                                "        $display(\"before\");\n"
                                "        #1 " +
                                control +
                                ";\n"
                                "        $display(\"UNREACHABLE\");\n"
                                "    end\n"
                                "endmodule\n";

        const test::DesignRun run = test::run_design_captured(src);

        CHECK(run.out == "before\n");
        CHECK(test::design_exit_code(run) != 0);
        CHECK(run.err.find("fatal: use of a null virtual interface") != std::string::npos);
        CHECK(run.err.find("source:7:") != std::string::npos);
    }
}

// An initializer the body does not execute reads nothing through its class handle (LRM
// 12.4), so waiting for what it would read is no use of a null handle (8.4).
TEST_CASE("virtual interface: an initializer behind a guard reached through a null class handle") {
    const std::string out = run_capture(R"(
        interface ifc; logic [7:0] data; endinterface
        class Agent; virtual ifc vif; endclass
        module top;
            ifc bus();
            Agent ag;
            logic en = 0;
            logic [7:0] q;
            always_comb begin
                q = 0;
                if (en) begin
                    automatic logic [7:0] d = ag.vif.data;
                    q = d;
                end
            end
            initial begin
                #1 ag = new; ag.vif = bus; bus.data = 8'h42; en = 1;
                #1 $display("%h", q);
            end
        endmodule
    )");
    CHECK(out == "42\n");
}

// An inferred sensitivity list is no evaluation: a handle's index that has an effect takes
// it as often as the body evaluates it (LRM 7.9, 9.2.2.2.1).
TEST_CASE("virtual interface: an initializer's handle index takes its effect once") {
    const std::string out = run_capture(R"(
        interface ifc; int a; endinterface
        module top;
            ifc i0();
            virtual ifc vs[5];
            int aa[int], k, go;
            initial begin
                foreach (vs[i]) vs[i] = i0;
                for (int i = 1; i < 5; i++) aa[i] = i;
                #1 go = 1;
                #1 $display("%0d", k);
            end
            always_comb if (go != 0) begin automatic int t = vs[aa.next(k)].a; end
        endmodule
    )");
    CHECK(out == "1\n");
}

// A parameter read through a virtual interface (LRM 25.9, 25.10) never changes, so there is
// nothing of it to wait on.
TEST_CASE("virtual interface: a parameter read in an inferred sensitivity") {
    const std::string out = run_capture(R"(
        interface ifc; parameter int W = 4; endinterface
        module top;
            ifc i0();
            virtual ifc v = i0;
            int k = 1, y, z;
            always_comb y = v.W + k;
            always_comb begin automatic int t = v.W; z = t + k; end
            initial begin
                #1 k = 2;
                #1 $display("%0d %0d", y, z);
            end
        endmodule
    )");
    CHECK(out == "6 6\n");
}

// LRM 9.2.2.2.1: `always_comb` is sensitive to what a function called in it reads, a
// function of the interface a virtual interface names included, and what it reads is the
// member of the instance the handle holds: a change in another instance does not run the
// block. `always @*` does not follow a called function's reads (9.2.2.2.2).
TEST_CASE("virtual interface: always_comb follows the reads of a function called through a handle") {
    constexpr std::string_view src = R"(
        interface I;
          int a, b;
          function int get(); return a; endfunction
          function int sum(); return a + b; endfunction
          function automatic int init(); int t = a; return t; endfunction
        endinterface
        module m;
          I i0(), i1();
          virtual I v = i0;
          virtual I nv;
          int y1, y2, y3, y4, y5, y6, s, runs;
          function int wrap(); return v.get(); endfunction
          function int by_formal(virtual I x); return x.a; endfunction
          always_comb begin runs++; y1 = v.get(); end
          always_comb y2 = v.sum();
          always_comb y3 = v.init();
          always_comb y4 = (nv != null) ? nv.get() : -1;
          always_comb y5 = wrap();
          always_comb y6 = by_formal(v);
          always @* s = v.get();
          task show();
            #1 $display("%0d %0d %0d %0d %0d %0d %0d %0d", y1, y2, y3, y4, y5, y6, s, runs);
          endtask
          initial begin
            i1.a = 7;
            show();
            i0.a = 3; show();
            i0.b = 10; show();
            v = i1; show();
            i1.a = 8; show();
            nv = i0; show();
            i0.a = 4; show();
          end
        endmodule
    )";
    CHECK(run_capture(src) == "0 0 0 -1 0 0 0 1\n"
                              "3 3 3 -1 3 3 0 2\n"
                              "3 13 3 -1 3 3 0 2\n"
                              "7 7 7 -1 7 7 7 3\n"
                              "8 8 8 -1 8 8 7 4\n"
                              "8 8 8 3 8 8 7 4\n"
                              "8 8 8 4 8 8 7 4\n");
}

// -- Subroutines through virtual interfaces (LRM 25.9) --
//
// "Once a virtual interface has been initialized, all the components of the underlying
// interface instance are directly available to the virtual interface via the dot notation": a
// subroutine called through a handle is the instance's own, with everything in it.

// `%m` (LRM 21.2.1.5) says which instance each call ran in. A class in `$unit`, a module and
// the interface's own task all call, on instances of an array of handles, of a handle in a
// class, under a generate block and inside another interface.
TEST_CASE("virtual interface: a subroutine runs in the instance the handle refers to, whoever calls") {
    CHECK(run_capture(R"(
        interface bus;
          string got;
          task put(int k); #1 got = {got, $sformatf("%0d", k)}; $display("%m %0d", k); endtask
          function string read(); return got; endfunction
          task twice(int k); put(k); put(k + 1); endtask
        endinterface
        interface box; bus in0(); bus in1(); endinterface
        class env;
          virtual bus h;
          virtual bus hs [2];
          task run(virtual bus v); v.put(1); h.put(2); foreach (hs[i]) hs[i].put(3 + i); $display("class %s", h.read()); endtask
        endclass
        module top;
          bus a(); bus b(); bus c();
          box x();
          if (1) begin : g bus d(); end
          virtual bus v;
          virtual bus arr [3];
          env e = new;
          initial begin
            arr = '{a, b, c}; e.h = b; e.hs = '{c, a};
            e.run(a);
            foreach (arr[i]) arr[i].put(5);
            v = a;
            fork v.twice(6); #0 v = c; join
            v.put(8);
            v = x.in1; v.put(9);
            v = g.d; v.put(1); $display("read %s", v.read());
            $display("%s %s %s %s %s %0d", a.got, b.got, c.got, x.in1.got, g.d.got, x.in0.got.len());
          end
        endmodule
    )") == "top.a.put 1\ntop.b.put 2\ntop.c.put 3\ntop.a.put 4\nclass 2\n"
           "top.a.put 5\ntop.b.put 5\ntop.c.put 5\n"
           "top.a.put 6\ntop.a.put 7\ntop.c.put 8\ntop.x.in1.put 9\ntop.g.d.put 1\nread 1\n"
           "14567 25 358 9 1 0\n");
}

// Constructs that belong to an instance. In order: a `disable` of the enclosing block (LRM
// 9.6.2), a covergroup's sample (19.8), a string concatenation, `$strobe` and
// `$monitor` (21.2), a `disable` of a block in another task, and a randsequence (18.17).
TEST_CASE("virtual interface: the constructs of a subroutine act on the instance the handle refers to") {
    CHECK(run_capture(R"(
        interface ifc;
          int s = 0, n = 0, q = 0;
          string t = "";
          covergroup cg; coverpoint q { bins b[] = {[0:3]}; } endgroup
          cg c = new;
          task once(); begin : one s++; disable one; s = 0; end endtask
          function void sample_q(int k); q = k; c.sample(); endfunction
          function void append(); t = {t, "x"}; endfunction
          function void report(); $strobe("strobe %m %0d", s); endfunction
          task watch(); $monitor("monitor %0d", s); endtask
          task spin(); begin : blk forever #2 n++; end n += 100; endtask
          task stop(); disable spin.blk; endtask
          task add(int k); randsequence (m) m : { n += k; }; endsequence endtask
        endinterface
        module top;
          ifc a(); ifc b();
          virtual ifc v, w;
          initial begin
            v = b; w = a;
            v.once(); $display("%0d %0d", a.s, b.s);
            v.sample_q(0); v.sample_q(1); w.sample_q(2);
            $display("%0.1f %0.1f", a.c.get_inst_coverage(), b.c.get_inst_coverage());
            v.append(); $display("[%s][%s]", a.t, b.t);
            v.report(); b.s = 7;
            #1 v.watch();
            #1 b.s = 8; a.s = 9;
            #1 $monitoroff;
            fork v.spin(); w.spin(); #5 v.stop(); #9 w.stop(); join
            v.add(1000);
            $display("%0d %0d %0t", a.n, b.n, $time);
          end
        endmodule
    )") == "0 1\n25.0 50.0\n[][x]\nstrobe top.b.report 7\nmonitor 7\nmonitor 8\n104 1102 12\n");
}

// The time unit of a subroutine is its interface's (LRM 3.14.2.3), whoever calls it.
TEST_CASE("virtual interface: a delay in a subroutine is in the interface's time unit") {
    CHECK(run_capture(R"(
        `timescale 10ns/1ns
        interface bus; task pause(); #5; endtask endinterface
        `timescale 1ns/1ns
        module top;
          bus b();
          virtual bus v = b;
          initial begin v.pause(); $display("%0d", $time); end
        endmodule
    )") == "50\n");
}

// Each instance has its static variables (LRM 13.4.2), two of one name in one function too. A
// function of an interface nobody instantiates is called through a handle that is null for the
// whole run, behind a test of the handle.
TEST_CASE("virtual interface: statics, and calls that no instance takes") {
    CHECK(run_capture(R"(
        interface ifc;
          int n;
          function int f(int k = 1); static int s = 100; begin static int s = 5; s++; n = s; end s += k; return s; endfunction
        endinterface
        interface none; int x; task put(); x = 1; endtask endinterface
        module top;
          ifc a(); ifc b();
          virtual ifc v;
          virtual none u;
          int r;
          initial begin
            v = a; r = v.f(); $write("%0d %0d ", r, a.n); r = v.f(2); $write("%0d %0d ", r, a.n);
            v = b; r = v.f(); $write("%0d %0d ", r, b.n); r = a.f(); $write("%0d %0d", r, a.n);
            $display;
            if (u != null) u.put();
            $display("done");
          end
        endmodule
    )") == "101 6 103 7 101 6 104 8\ndone\n");
}

// A parameter and a port are the instance's too.
TEST_CASE("virtual interface: a subroutine reads its instance's parameter and port") {
    CHECK(run_capture(R"(
        interface bus #(int W = 8)(input logic clk);
          function int w(); return W; endfunction
          task tick(); @(posedge clk); $display("%m %0d %0t", W, $time); endtask
        endinterface
        module top;
          logic c0 = 0, c1 = 0, c2 = 0;
          bus #(4) a(c0); bus #(16) b(c1); bus #(4) c(c2);
          virtual bus #(4) v = a;
          virtual bus #(16) u = b;
          initial #3 c0 = 1;
          initial #5 c1 = 1;
          initial #7 c2 = 1;
          initial begin
            fork v.tick(); u.tick(); join
            $display("%0d %0d", v.w(), u.w());
            v = c; v.tick();
          end
        endmodule
    )") == "top.a.tick 4 3\ntop.b.tick 16 5\n4 16\ntop.c.tick 4 7\n");
}

// LRM 25.9, 27. A subroutine in a generate block, or one that disables a block of a nested
// interface instance, is the instance's own too.
TEST_CASE("virtual interface: a disable under a generate block or in a nested interface") {
    CHECK(run_capture(R"(
        interface inner; int n = 0; task spin(); begin : blk repeat (10) #2 n++; end endtask endinterface
        interface outer;
          inner i();
          int m = 0;
          if (1) begin : g
            task spin(); begin : blk repeat (10) #2 m++; end endtask
            task stop(); disable spin.blk; disable i.spin.blk; endtask
          end
        endinterface
        module top;
          outer a(); outer b();
          virtual outer v = a;
          initial begin
            fork a.g.spin(); b.g.spin(); a.i.spin(); b.i.spin(); #5 v.g.stop(); join
            $display("%0d %0d %0d %0d", a.m, b.m, a.i.n, b.i.n);
          end
        endmodule
    )") == "2 10 2 10\n");
}

// A handle call from a module with two instances, which run one code.
TEST_CASE("virtual interface: each instance of a module calls on its own interface") {
    CHECK(run_capture(R"(
        interface bus; int x = 0; task put(int k); x = k; $display("%m %0d", k); endtask endinterface
        module drv(bus p, input int k);
          virtual bus v;
          initial begin v = p; #k v.put(k); end
        endmodule
        module top;
          bus a(); bus b();
          drv da(a, 1); drv db(b, 2);
          initial #3 $display("%0d %0d", a.x, b.x);
        endmodule
    )") == "top.a.put 1\ntop.b.put 2\n1 2\n");
}

// LRM 8.20, 25.9. A virtual method's virtual interface argument is the instance passed.
TEST_CASE("virtual interface: an argument of a virtual method") {
    CHECK(run_capture(R"(
        interface ifc; logic a = 0; function logic get(); return a; endfunction endinterface
        class base; virtual function logic g(virtual ifc x); return 0; endfunction endclass
        class M extends base; virtual function logic g(virtual ifc x); return x.get() & x.a; endfunction endclass
        module top;
          ifc i(); ifc j();
          M m = new;
          base h = m;
          initial begin i.a = 1; $display("%0d %0d", h.g(i), h.g(j)); end
        endmodule
    )") == "1 0\n");
}

// LRM 9.6.2, 25.9. The targets run by their instance's name, as processes and as called tasks,
// and only the handle reaches the `disable`.
TEST_CASE("virtual interface: a disable in a subroutine ends what runs in the handle's instance") {
    CHECK(run_capture(R"(
        interface ifc;
          int n = 0, m = 0, k = 0;
          initial begin : gen forever #2 m++; end
          task spin(); begin : blk repeat (10) #2 n++; end n += 100; endtask
          task count(); repeat (10) #2 k++; endtask
          task stop(); disable spin.blk; disable count; disable gen; endtask
        endinterface
        module top;
          ifc a(); ifc b();
          virtual ifc v = a;
          initial begin
            fork a.spin(); a.count(); b.spin(); #5 v.stop(); join
            #5 $display("%0d %0d %0d %0d %0d", a.n, a.k, b.n, a.m, b.m);
            $finish(0);
          end
        endmodule
    )") == "102 2 110 2 12\n");
}

TEST_CASE("virtual interface: a call through a null handle is a located fatal") {
    constexpr std::string_view src = "interface ibus;\n"
                                     "    task put(int k); $display(\"in put\"); endtask\n"
                                     "endinterface\n"
                                     "module top;\n"
                                     "    ibus bus();\n"
                                     "    virtual ibus vif;\n"
                                     "    initial begin\n"
                                     "        $display(\"before\");\n"
                                     "        vif.put(1);\n"
                                     "        $display(\"after\");\n"
                                     "    end\n"
                                     "endmodule\n";

    const test::DesignRun run = test::run_design_captured(src);

    CHECK(run.out == "before\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("fatal: use of a null virtual interface") != std::string::npos);
    CHECK(run.err.find("source:9:") != std::string::npos);
}

// Only the subroutines a handle call names are compiled for every instance: one Clotho cannot
// simulate stops the design when a process calls it, and not otherwise. A class method that
// nothing calls warns instead, as for a direct call.
TEST_CASE("virtual interface: an unsupported subroutine is refused only when it is called") {
    const auto design = [](const std::string& calls) {
        return R"(
            interface ifc;
              logic [7:0] x;
              function void bad(); string s; $sformat(s, "%v", x); endfunction
              function void outer(); bad(); endfunction
              function void good(); x = 1; endfunction
            endinterface
            package p;
              class never;
                virtual ifc v;
                virtual function void unused(); v.outer(); endfunction
              endclass
            endpackage
            class built;
              virtual ifc v;
              virtual function void unused(); v.bad(); endfunction
              virtual function void used(); v.good(); endfunction
            endclass
            module top;
              ifc a(); ifc b();
              virtual ifc v = a;
              built h = new;
              initial begin h.v = a; h.used(); )" +
               calls + R"( $display("%0d", a.x); end
            endmodule)";
    };
    CHECK(run_capture(design("v.good();")) == "1\n");
    CHECK(reject(design("v.bad();")).find("%v (net signal strength) is not supported") != std::string::npos);
    CHECK(reject(design("h.unused(); v.outer();")).find("%v (net signal strength) is not supported") !=
          std::string::npos);

    // The method that nothing calls stops the run when it does run after all.
    const test::DesignRun run = test::run_design_captured(design("h.unused();"));
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("%v (net signal strength) is not supported") != std::string::npos);
}

// LRM 13.4.4: a call through a handle is certain to schedule when every body it can run is.
TEST_CASE("virtual interface: a final block cannot call a function that schedules an event") {
    const auto design = [](const std::string& assign) {
        return "interface ifc; int x; function void set(); x " + assign + R"( 1; endfunction endinterface
            module top;
              ifc a(); ifc b();
              virtual ifc v = a;
              final begin v.set(); $display("%0d", a.x); end
            endmodule)";
    };
    CHECK(run_capture(design("=")) == "1\n");
    CHECK(reject(design("<=")).find("is called from a `final` block") != std::string::npos);
}

// The handle refers to the outer instance, whose storage is not the nested one's.
TEST_CASE("virtual interface: a subroutine of a nested interface instance is refused") {
    CHECK(reject(R"(
        interface bus; int y; function void set(); y = 1; endfunction endinterface
        interface box; bus in0(); endinterface
        module top;
          box a();
          virtual box v = a;
          initial v.in0.set();
        endmodule
    )")
            .find("a separate instance the handle does not name") != std::string::npos);
}

// LRM 13.4.1, 13.4.2, 25.9: a static interface function that calls itself
// through a virtual interface shares its implicit return variable across calls.
TEST_CASE("virtual interface: recursive static function shares its return variable") {
    CHECK(run_capture(R"(
        interface ifc;
          function int f(int d, virtual ifc o);
            f = d;
            if (d > 0) void'(o.f(d - 1, o));
          endfunction
        endinterface
        module top;
          ifc a();
          virtual ifc v = a;
          initial $display("%0d", v.f(3, v));
        endmodule
    )") == "0\n");

    // Indirect recursion through a helper function.
    CHECK(run_capture(R"(
        interface ifc;
          function int helper(int d, virtual ifc o);
            return o.f(d - 1, o);
          endfunction
          function int f(int d, virtual ifc o);
            f = d;
            if (d > 0) void'(helper(d, o));
          endfunction
        endinterface
        module top;
          ifc a();
          virtual ifc v = a;
          initial $display("%0d", v.f(3, v));
        endmodule
    )") == "0\n");

    // Two instances and an array of instances: each instance shares only its own return variable.
    CHECK(run_capture(R"(
        interface ifc;
          function int f(int d, virtual ifc next, virtual ifc back);
            f = d;
            if (d > 0) void'(next.f(d - 1, back, next));
          endfunction
          function int never(virtual ifc o);
            never = 7;
            if (0) void'(o.never(o));
          endfunction
        endinterface
        module top;
          ifc arr[2]();
          virtual ifc va = arr[0], vb = arr[1];
          initial $display("%0d %0d", va.f(3, vb, va), va.f(0, vb, va));
        endmodule
    )") == "1 0\n");
}

// `always_comb` follows a member read through a handle (docs/lrm/1013.md), in the block or
// in a function through a local handle, though a top on either side of the block's
// declares the instance, and though the block's own top has an instance too.
TEST_CASE("virtual interface: always_comb follows a member of an instance under another top") {
    CHECK(run_capture(R"(
        interface bus; int n = 0; endinterface
        package p; virtual bus v; endpackage
        module user #(parameter int T = 1);
          bus own();
          int direct, local_handle;
          function automatic int get();
            virtual bus h = p::v;
            return h == null ? -1 : h.n;
          endfunction
          always_comb direct = p::v == null ? -1 : p::v.n;
          always_comb local_handle = get();
          initial begin
            #T $display("%m %0d %0d", direct, local_handle);
            #20 $display("%m %0d %0d", direct, local_handle);
          end
        endmodule
        module a_top; user #(1) u(); endmodule
        module m_top; bus b(); initial begin p::v = b; #10 b.n = 7; end endmodule
        module z_top; user #(2) u(); endmodule
    )") == "a_top.u 0 0\nz_top.u 0 0\na_top.u 7 7\nz_top.u 7 7\n");
}

// Clotho warns that a handle is always null when the design has no instance of its interface.
// An instance counts wherever it is: under a later top, or under the only one while a class or
// an initializer that uses the handle is lowered first.
TEST_CASE("virtual interface: the warning that no instance exists is given only when none does") {
    const auto warns = [](std::string_view src) {
        const LowerResult r = lower_text(src);
        REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
        return r.diagnostic_text().find("no instance of interface 'ifc' exists") != std::string::npos;
    };
    CHECK_FALSE(warns(R"(
        interface ifc; int n = 0; endinterface
        package p; class H; static virtual ifc v; endclass endpackage
        module t1; initial begin #1; $display("%0d", p::H::v.n); end endmodule
        module t2; ifc a(); initial p::H::v = a; endmodule
    )"));
    CHECK_FALSE(warns(R"(
        interface ifc; int n = 0; endinterface
        class T;
          rand int x; virtual ifc v;
          function void post_randomize(); v.n++; endfunction
        endclass
        T first = new;
        int ok = first.randomize();
        module top; ifc b(); initial first.v = b; endmodule
    )"));
    CHECK(warns(R"(
        interface ifc; int n = 0; endinterface
        package p; class H; static virtual ifc v; endclass endpackage
        module top; initial if (p::H::v != null) $display("%0d", p::H::v.n); endmodule
    )"));
}

// LRM 23.3.1, 25.9: two top modules each calling through their own handle run
// the subroutine on their own instances; slang attaches the shared placeholder
// body to whichever top declared the virtual type first.
TEST_CASE("virtual interface: calls through handles in two top modules") {
    CHECK(run_capture(R"(
        interface ifc;
          int k = 0;
          function void f(); k++; endfunction
        endinterface
        module t1;
          ifc a();
          virtual ifc v = a;
          initial begin v.f(); $display("t1 %0d", a.k); end
        endmodule
        module t2;
          ifc b();
          virtual ifc v = b;
          initial begin #1 v.f(); $display("t2 %0d", b.k); end
        endmodule
    )") == "t1 1\nt2 1\n");

    // Two instances, an array of instances, a waiting task, a handle that changes
    // during the call, a nested call, and a first top that only declares the handle type.
    CHECK(run_capture(R"(
        interface ifc;
          int k = 0;
          function void inc(int d); k += d; endfunction
          task bump_and_wait(int d);
            inc(d);
            #2;
            k += 10;
          endtask
        endinterface
        module t1;
          ifc a();
          virtual ifc v = a;
          initial begin #10 $display("t1 %0d", a.k); end
        endmodule
        module t2;
          ifc b[2]();
          virtual ifc v;
          initial begin
            v = b[0];
            fork
              v.bump_and_wait(1);
              begin #1 v = b[1]; v.inc(3); end
            join
            #5 $display("t2 %0d %0d", b[0].k, b[1].k);
          end
        endmodule
    )") == "t2 11 3\nt1 0\n");

    // One top calls directly across a subroutine that never runs through a handle.
    CHECK(run_capture(R"(
        interface ifc;
          int k = 0;
          function void f(); k++; endfunction
          function void never(); k += 99; endfunction
        endinterface
        module t1;
          ifc a();
          virtual ifc v = a;
          initial begin v.f(); $display("t1 %0d", a.k); end
        endmodule
        module t2;
          ifc b();
          virtual ifc v = b;
          initial begin #1 v.f(); if (0) v.never(); $display("t2 %0d", b.k); end
        endmodule
    )") == "t1 1\nt2 1\n");
}

// LRM 25.3, 25.9, 23.9: a virtual method of a class declared in an interface runs on
// the instance that constructed the object, not the virtual interface placeholder.
TEST_CASE("virtual interface: virtual method of a class declared in an interface") {
    // Issue #1113.
    CHECK(run_capture(R"(
        interface ifc;
          int id = 0;
          class K; virtual function int g(); return id; endfunction endclass
          K cur = new;
        endinterface
        module top;
          ifc a();
          virtual ifc v = a;
          initial begin a.id = 7; $display("%0d", v.cur.g()); end
        endmodule
    )") == "7\n");

    // Two instances, an array of instances, subclass override, and a task that waits
    // while the handle changes.
    CHECK(run_capture(R"(
        interface ifc;
          int id = 0;
          class K;
            virtual function int g(); return id; endfunction
            virtual task show(); #2 $display("t %0d %m", id); endtask
          endclass
          class K2 extends K;
            virtual function int g(); return id + 100; endfunction
          endclass
          K2 k2 = new;
          K cur;
          initial cur = k2;
        endinterface
        module top;
          ifc arr[2]();
          virtual ifc v;
          initial begin
            arr[0].id = 3;
            arr[1].id = 8;
            #1;
            v = arr[0];
            $display("g0 %0d", v.cur.g());
            fork
              v.cur.show();
              begin #1 v = arr[1]; $display("g1 %0d", v.cur.g()); end
            join
          end
        endmodule
    )") == "g0 103\ng1 108\nt 3 top.arr[0].K::show\n");

    // A class in an interface extending a base class declared outside it.
    CHECK(run_capture(R"(
        class B;
          virtual function int g(); return 1; endfunction
        endclass
        interface ifc;
          int id = 0;
          class K extends B;
            virtual function int g(); return id + 10; endfunction
          endclass
          K cur = new;
        endinterface
        module top;
          ifc a();
          virtual ifc v = a;
          B bh;
          initial begin a.id = 7; bh = v.cur; $display("%0d %0d", v.cur.g(), bh.g()); end
        endmodule
    )") == "17 17\n");

    // Calling through a handle with a never-called virtual method that uses %m.
    CHECK(run_capture(R"(
        interface ifc;
          class K;
            virtual function void g(); $display("%m"); endfunction
            virtual function void never(); $display("never %m"); endfunction
          endclass
          K cur = new;
        endinterface
        module top;
          ifc a();
          virtual ifc v = a;
          initial v.cur.g();
        endmodule
    )") == "top.a.K::g\n");
}

// LRM 25.9: an interface instance and a virtual interface that leave an inline struct, union or
// enum type parameter at its default have one type when all earlier parameters match. Explicit
// types stay distinct from the default and from each other.
TEST_CASE("virtual interface: inline struct, union and enum type parameter defaults match") {
    CHECK(run_capture(R"(
        interface I #(type T = struct { int a; });
            T v;
        endinterface
        interface J #(type T = enum { A, B });
            T v;
        endinterface
        interface K #(type T = union { int a; logic [31:0] b; });
            T v;
        endinterface
        interface P #(int N = 4, type T = struct { logic [N-1:0] a; });
            T v;
        endinterface
        interface A #(type T = struct packed { int a; } [1:0]);
            T v;
        endinterface
        interface L;
            localparam type U = struct { int a; };
            U v;
        endinterface
        module top;
            I i(); virtual I vi1, vi2;
            J j(); virtual J vj1, vj2;
            K k(); virtual K vk1, vk2;
            P #(4) p4(); virtual P #(4) vp4;
            A a(); virtual A va;
            L l(); virtual L vl;
            initial begin
                vi1 = i; vi2 = vi1; vi2.v.a = 7;
                vj1 = j; vj2 = vj1; vj2.v = vj2.v.next();
                vk1 = k; vk2 = vk1; vk2.v.a = 9;
                vp4 = p4; vp4.v.a = 4'h5;
                va = a; va.v[0].a = 11;
                vl = l; vl.v.a = 13;
                $display("%0d %0d %0d %0h %0d %0d",
                         i.v.a, j.v, k.v.a, p4.v.a, a.v[0].a, l.v.a);
            end
        endmodule
    )") == "7 1 9 5 11 13\n");

    // An explicit type that looks identical to the default stays distinct.
    CHECK(reject(R"(
        interface I #(type T = struct { int a; }); T v; endinterface
        module top;
            typedef struct { int a; } s_t;
            I i(); virtual I #(s_t) vi;
            initial vi = i;
        endmodule
    )").find("cannot be assigned") != std::string::npos);

    CHECK(reject(R"(
        interface J #(type T = enum { A, B }); T v; endinterface
        module top;
            J j(); virtual J #(enum { A, B }) vj;
            initial vj = j;
        endmodule
    )").find("cannot be assigned") != std::string::npos);

    CHECK(reject(R"(
        interface K #(type T = union { int a; logic [31:0] b; }); T v; endinterface
        module top;
            typedef union { int a; logic [31:0] b; } u_t;
            K k(); virtual K #(u_t) vk;
            initial vk = k;
        endmodule
    )").find("cannot be assigned") != std::string::npos);

    // Two distinct explicit types stay distinct, and differing earlier parameters stay distinct.
    CHECK(reject(R"(
        interface I #(type T = struct { int a; }); T v; endinterface
        module top;
            typedef struct { int a; } s1_t;
            typedef struct { int a; } s2_t;
            I #(s1_t) i(); virtual I #(s2_t) vi;
            initial vi = i;
        endmodule
    )").find("cannot be assigned") != std::string::npos);

    CHECK(reject(R"(
        interface P #(int N = 4, type T = struct { logic [N-1:0] a; }); T v; endinterface
        module top;
            P #(4) p4(); virtual P #(8) vp8;
            initial vp8 = p4;
        endmodule
    )").find("cannot be assigned") != std::string::npos);
}

// A class's randomization bodies are built once the module's interface instances are known, as
// its ordinary methods are: a module-scope handle to the class must not make a read of a virtual
// interface in a hook or a constraint fail (LRM 18.6.2, 18.5).
TEST_CASE("virtual interface: a hook without a constraint reads the instance behind the handle") {
    CHECK(run_capture(R"(
        interface I;
          logic [3:0] v = 4'd4;
        endinterface
        module t;
          I i();
          class C;
            virtual I vi;
            rand int y;
            int z;
            function void pre_randomize();
              z = int'(vi.v);
            endfunction
          endclass
          C c;
          initial begin
            c = new;
            c.vi = i;
            $display("%0d %0d", c.randomize(), c.z);
          end
        endmodule
    )") == "1 4\n");
}

TEST_CASE("virtual interface: a constraint reads the instance behind a module-scope handle") {
    CHECK(run_capture(R"(
        interface I;
          logic [3:0] v = 4'b0100;
        endinterface
        module t;
          I i();
          class C;
            virtual I vi;
            rand int y;
            constraint c { y == vi.v; }
          endclass
          C c = new;
          initial begin
            c.vi = i;
            $display("%0d %0d", c.randomize(), c.y);
          end
        endmodule
    )") == "1 4\n");
}

// LRM 25.7, 13.5.3: a call through a modport uses the default argument values
// from the modport prototype, evaluated in the interface at each call.
TEST_CASE("modport: imported subroutine uses prototype default argument in interface scope") {
    CHECK(run_capture(R"(
        interface bus #(int INIT = 7);
            int k = INIT;
            modport mp (import function int echo(int x = k));
            function int echo(int x = 1);
                return x;
            endfunction
        endinterface
        module user #(int D = 1) (bus.mp p);
            int k = 99;
            initial begin
                #D $display("%0d %0d", p.echo(), p.echo(5));
                #3 $display("%0d", p.echo());
            end
        endmodule
        module top;
            bus #(7) b1();
            bus #(10) b2();
            user #(1) u1(.p(b1));
            user #(2) u2(.p(b2));
            initial #3 b1.k = 8;
        endmodule
    )") == "7 5\n10 5\n8\n10\n");

    // A default on the interface declaration alone does not satisfy a call through a prototype without one.
    CHECK(reject(R"(
        interface bus;
            modport mp (import function int pick(int x));
            function int pick(int x = 1);
                return x;
            endfunction
        endinterface
        module user (bus.mp p);
            initial $display("%0d", p.pick());
        endmodule
        module top;
            bus b();
            user u(.p(b));
        endmodule
    )")
            .find("too few arguments") != std::string::npos);
}
