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
