// The x/z audit (SimulationConfig::xz_audit, docs/design/never-x-inference.md): the
// generated code checks the value sweep's claim that a value carries no x / no z where
// the value is computed, and a failed claim ends the run as an internal error.
//
// The designs below each route x (or z) through a construct whose power-on value or
// out-of-range read no IR store shows the sweep. Expected output is LRM-derived (the
// clause is cited per case). Each runs in a child process so that, in a build where
// the audit is on (CLOTHO_EXTRA_ASSERTS), a claim the design breaks fails the case
// that ran it instead of ending the test runner.

#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Subprocess.h"

using namespace clotho;

namespace {

void check_run(std::string_view source, std::string_view expected) {
    const test::DesignRun run = test::run_design_captured(source);
    INFO("stderr: ", run.err);
    CHECK(test::design_exit_code(run) == 0);
    CHECK(run.out == expected);
}

} // namespace

TEST_CASE("x/z audit: a return variable left unassigned returns x") {
    // LRM 13.4.1 / 6.8 Table 6-7: the implicit return variable starts at x.
    check_run(R"(
        module top;
            function automatic logic [3:0] f(input bit a);
                if (a) f = 4'd1;
            endfunction
            logic [3:0] s = 4'd0;
            initial begin
                s = f(1'b0); $display("%b", s);
                s = f(1'b1); $display("%b", s);
            end
        endmodule
    )",
              "xxxx\n0001\n");
}

TEST_CASE("x/z audit: an output formal left unassigned copies x out") {
    // LRM 13.5 / 6.8 Table 6-7: the formal starts at x and is copied out on return.
    check_run(R"(
        module top;
            task automatic t(output logic [3:0] o);
            endtask
            function automatic void f(output logic [3:0] o);
            endfunction
            logic [3:0] a = 4'd0, b = 4'd0;
            initial begin
                t(a); f(b);
                $display("%b %b", a, b);
            end
        endmodule
    )",
              "xxxx xxxx\n");
}

TEST_CASE("x/z audit: a select outside its vector reads x") {
    // LRM 11.5.1: an out-of-range bit-select reads x, and the out-of-range bits of an
    // indexed part-select read x.
    check_run(R"(
        module top;
            logic [7:0] v = 8'h00;
            int i = 9, j = 6;
            logic       b = 1'b0;
            logic [3:0] p = 4'd0;
            initial begin
                b = v[i];
                p = v[j +: 4];
                $display("%b %b", b, p);
            end
        endmodule
    )",
              "x xx00\n");
}

TEST_CASE("x/z audit: a member default initializes only its member") {
    // LRM 7.2.2: the member default sets `a`; `b` keeps its type default x.
    check_run(R"(
        typedef struct { logic [3:0] a = 4'd1; logic [3:0] b; } s_t;
        module top;
            s_t s;
            logic [3:0] o = 4'd0;
            initial begin
                o = s.b;
                $display("%b %b", s.a, o);
            end
        endmodule
    )",
              "0001 xxxx\n");
}

TEST_CASE("x/z audit: a write through a virtual interface reaches the member") {
    // LRM 25.9: the handle names the instance's own member, which then holds x, then z.
    check_run(R"(
        interface ifc;
            logic [3:0] v = 4'd0;
        endinterface
        module top;
            ifc inst();
            virtual ifc vi;
            logic [3:0] o = 4'd0;
            initial begin
                vi = inst;
                vi.v = 4'bxxxx; o = inst.v; $display("%b", o);
                vi.v = 4'bzzzz; o = inst.v; $display("%b", o);
            end
        endmodule
    )",
              "xxxx\nzzzz\n");
}

TEST_CASE("x/z audit: a subroutine called through a virtual interface writes the instance it names") {
    // LRM 25.9: the handle names `b`, so `b.v` holds x, then z; `a.v` keeps 0.
    check_run(R"(
        interface ifc;
            logic [3:0] v = 4'd0;
            function automatic void setx(); v = 4'bxxxx; endfunction
            task automatic setz(); v = 4'bzzzz; endtask
        endinterface
        module top;
            ifc a();
            ifc b();
            virtual ifc vi;
            logic [3:0] oa = 4'd0, ob = 4'd0;
            initial begin
                vi = b;
                vi.setx(); oa = a.v; ob = b.v; $display("%b %b", oa, ob);
                vi.setz(); oa = a.v; ob = b.v; $display("%b %b", oa, ob);
            end
        endmodule
    )",
              "0000 xxxx\n0000 zzzz\n");
}

TEST_CASE("x/z audit: $readmemh into a frame local carries the file's z") {
    // LRM 21.4: a memory file may hold x and z digits. Found by review.
    check_run(R"(
        module t;
            logic [3:0] v;
            function automatic void load();
                logic [3:0] mem [2];
                $readmemh("/tmp/clotho-xz-audit-readmem.hex", mem);
                v = mem[0];
            endfunction
            initial begin
                integer fd;
                fd = $fopen("/tmp/clotho-xz-audit-readmem.hex", "w");
                $fwrite(fd, "z\n5\n");
                $fclose(fd);
                load();
                $display("v=%b", v);
            end
        endmodule
    )",
              "v=zzzz\n");
}

TEST_CASE("x/z audit: an element pushed into a queue keeps its z") {
    // LRM 7.10.2.7 / 7.6: push_back inserts the element, and the array copy out of
    // the queue copies it. Found by review.
    check_run(R"(
        module t;
            typedef logic [3:0] row_t [2];
            row_t q [$];
            row_t r;
            row_t f;
            logic [3:0] v;
            initial begin
                r[0] = 4'bz;
                r[1] = 4'h5;
                q.push_back(r);
                f = q[0];
                v = f[0];
                $display("v=%b", v);
            end
        endmodule
    )",
              "v=zzzz\n");
}

TEST_CASE("x/z audit: an override reached by virtual dispatch receives the caller's x and z") {
    // LRM 8.20 / 13.5.1: the override picked at run time gets a copy of the actual.
    // Found by review.
    check_run(R"(
        class A;
            virtual function logic [7:0] f(logic [7:0] a); return a; endfunction
        endclass
        class B extends A;
            virtual function logic [7:0] f(logic [7:0] a); return ~a; endfunction
        endclass
        module t;
            initial begin
                A o;
                B b;
                logic [7:0] v;
                b = new;
                o = b;
                v = o.f(8'b1x0z1x0z);
                $display("%b", v);
                o = new;
                v = o.f(8'b1x0z1x0z);
                $display("%b", v);
            end
        endmodule
    )",
              "0x1x0x1x\n1x0z1x0z\n");
}

TEST_CASE("x/z audit: an initializer that reads what it initializes reads the power-on x") {
    // LRM 6.8 / Table 6-7: the variable holds x until its initializer has run, and
    // LRM 6.21 for the automatic struct. Found by review.
    check_run(R"(
        module t;
            typedef struct { logic [3:0] a; } s_t;
            function automatic logic [3:0] f();
                s_t s = s;
                return s.a;
            endfunction
            logic [7:0] a = a + 8'h1;
            logic [3:0] b = 4'd0;
            initial begin
                b = f();
                $display("%b %b", a, b);
            end
        endmodule
    )",
              "xxxxxxxx xxxx\n");
}

// The report names the place, says whose bug it is, and ends the process with a
// nonzero status. No design can reach it (a sound analysis makes no claim a value
// breaks), so it is called directly, as the generated code would.
TEST_CASE("an x/z audit violation is reported with its location and ends the run") {
    const test::DesignRun run =
      test::detail::spawn_design("    q = a + b;", /*capture_err=*/true, /*env=*/{}, test::xz_audit_violation_flag);

    CHECK(test::design_exit_code(run) == 1);
    CHECK(run.out.empty());
    CHECK(run.err.find("design.sv:7:12") != std::string::npos);
    CHECK(run.err.find("7 |     q = a + b;\n") != std::string::npos);
}
