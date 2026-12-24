// Gate and switch primitives (LRM 28): the processes they lower to, refusals, and delays that
// the designs of tests/lrm do not reach.

#include <doctest/doctest.h>

#include <cstdio>
#include <set>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// Lower and require success, returning the module. The structural checks below
// count the processes a gate lowers to, so by default the design is lowered as
// written (Lower.h, lower_text).
LowerResult lower_ok(std::string_view src, bool as_written = true) {
    LowerResult r = lower_text(src, nullptr, ir::SystemAccess::Off, false, as_written);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    return r;
}

// JIT-run a module and capture everything it writes to stdout.
std::string run_capture(std::string_view source) {
    const LowerResult r = lower_ok(source, false);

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

// -- Structural lowering checks --

TEST_CASE("two-input gate primitives lower to continuous-assign processes") {
    const LowerResult r = lower_ok(R"(
        module m;
            wire y0, y1, y2, y3, y4, y5;
            reg a, b;
            and  g0(y0, a, b);
            nand g1(y1, a, b);
            or   g2(y2, a, b);
            nor  g3(y3, a, b);
            xor  g4(y4, a, b);
            xnor g5(y5, a, b);
        endmodule
    )");
    const ir::Module& m = *r.module;

    // Each gate becomes one self-starting comb process.
    CHECK(m.processes().size() == 6);
    for (const ir::Process& p : m.processes()) {
        CHECK(p.activation == ir::Activation::Always);
        CHECK(p.self_start);
        CHECK(!p.wait_events.empty());
    }
}

TEST_CASE("multi-output buf and not lower to one process per output") {
    const LowerResult r = lower_ok(R"(
        module m;
            wire o0, o1, o2;
            reg a;
            buf g0(o0, o1, a);
            not g1(o2, a);
        endmodule
    )");
    const ir::Module& m = *r.module;

    // buf with 2 outputs = 2 processes; not = 1 process.
    CHECK(m.processes().size() == 3);
    for (const ir::Process& p : m.processes()) {
        CHECK(p.activation == ir::Activation::Always);
        CHECK(p.self_start);
    }
}

TEST_CASE("a complex gate input becomes an implicit continuous assign to a temp net") {
    const LowerResult r = lower_ok(R"(
        module m;
            wire y;
            reg a, b, c;
            reg [3:0] v;
            and g(y, a & b, c, v[1] | a, b);
        endmodule
    )");
    const ir::Module& m = *r.module;

    // 2 complex inputs -> 2 temp-net processes; 1 gate process = 3 total.
    CHECK(m.processes().size() == 3);
    size_t temps = 0;
    for (const ir::SignalInfo& s : m.signals()) {
        if (s.name.find("$gate") != std::string::npos) {
            ++temps;
        }
    }
    CHECK(temps == 2);
    for (const ir::Process& p : m.processes()) {
        CHECK(p.activation == ir::Activation::Always);
        CHECK(p.self_start);
        CHECK(!p.wait_events.empty());
    }
}

TEST_CASE("gate instance arrays lower one process per element") {
    const LowerResult r = lower_ok(R"(
        module m;
            wire [3:0] y;
            reg  [3:0] a, b;
            and g[3:0](y, a, b);
        endmodule
    )");
    CHECK(r.module->processes().size() == 4);
}

TEST_CASE("gates lower inside generate blocks and child instances") {
    const LowerResult r = lower_ok(R"(
        module sub(input a, input b, output y);
            and g(y, a, b);
        endmodule
        module m;
            wire y0, y1;
            reg a, b;
            genvar i;
            generate
                for (i = 0; i < 1; i = i + 1) begin : blk
                    or g(y0, a, b);
                end
            endgenerate
            sub u(a, b, y1);
        endmodule
    )");
    // 2 gate processes + port-copy processes for sub's ports.
    // At minimum the two gate processes must be present.
    size_t gate_procs = 0;
    for (const ir::Process& p : r.module->processes()) {
        if (p.self_start && !p.wait_events.empty()) {
            ++gate_procs;
        }
    }
    CHECK(gate_procs >= 2);
}

TEST_CASE("bidirectional pass switch primitives are reported as unsupported") {
    // Terminals are nets: tran-family inout terminals reject variables in slang
    // before clotho's own check would run. (bufif/notif, pullup/pulldown and the
    // MOS switches nmos/pmos/rnmos/rpmos/cmos/rcmos are now supported; only the
    // bidirectional family remains. slang classifies rtran/rtranif0/rtranif1 as
    // Fixed rather than BiDiSwitch, so all six have to be named explicitly.)
    for (const char* inst : { "tran g(y, a);",
                              "rtran g(y, a);",
                              "tranif0 g(y, a, b);",
                              "tranif1 g(y, a, b);",
                              "rtranif0 g(y, a, b);",
                              "rtranif1 g(y, a, b);" }) {
        const LowerResult r = lower_text("module m;\n wire y;\n wire a, b;\n " + std::string(inst) + "\nendmodule");
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(r.diagnostic_text().find("is not supported") != std::string::npos, r.diagnostic_text(), " for ", inst);
    }
}

// LRM 9.4.1: a delay that evaluates to an unknown value "shall be interpreted as
// zero delay". 28.16 does not repeat it for a gate delay, which takes the same
// delay_value (see scaled_delay), so any x or z bit zeroes it: `buf #D` with
// `D = 4'b1x01` waited 9 and now drives its output in the same instant (the NBA
// region of t=10, seen at t=11). Byte-identical to iverilog 13.
TEST_CASE("gate delay with an x or z bit is a zero delay") {
    const std::string out = run_capture(R"(
        `timescale 1ns/1ns
        module m;
            localparam logic [3:0] D = 4'b1x01;
            logic a; wire y;
            buf #D g (y, a);
            initial begin
                a = 0;
                #10 a = 1;
                #1 $display("t=%0t y=%b", $time, y);
                #30 $finish;
            end
        endmodule
    )");
    CHECK(out == "t=11 y=1\n");
}

TEST_CASE("gate delay on a bit-addressed output is reported as unsupported") {
    const LowerResult r = lower_text(R"(
        module m;
            wire [3:0] y;
            reg a, b;
            and #2 g(y[1], a, b);
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("whole scalar output") != std::string::npos);
}

// Guard: cmos shares the gate rise/fall/turn-off gap (LRM 28.16); its own path
// must reject the triple rather than lower only the first value.
TEST_CASE("cmos rise/fall/turn-off delay triples are reported as unsupported") {
    const LowerResult r = lower_text(R"(
        module m;
            wire y;
            reg d, nc, pc;
            cmos #(1,2) c (y, d, nc, pc);
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("rise/fall/turn-off") != std::string::npos);
}

TEST_CASE("gate drive strengths lower (resolution covered in net_resolution_test)") {
    const LowerResult r = lower_ok(R"(
        module m;
            wire y;
            reg a, b;
            and (weak0, weak1) g(y, a, b);
        endmodule
    )");
    CHECK(r.module->processes().size() == 1);

    const LowerResult ok = lower_ok(R"(
        module m;
            wire y;
            reg a, b;
            and (strong0, strong1) g(y, a, b);
        endmodule
    )");
    CHECK(ok.module->processes().size() == 1);
}

TEST_CASE("user-defined primitives are reported as unsupported") {
    const LowerResult r = lower_text(R"(
        primitive udp_and(output y, input a, input b);
            table
                1 1 : 1;
                0 ? : 0;
                ? 0 : 0;
            endtable
        endprimitive
        module m;
            wire y;
            reg a, b;
            udp_and g(y, a, b);
        endmodule
    )");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("is not supported") != std::string::npos);
}

// Module instance arrays (LRM 23.3.6) share InstanceArraySymbol with gate
// arrays in slang but elaborate to InstanceSymbol leaves; lower_instance_array
// dispatches each leaf kind to its own scalar lowering path.
TEST_CASE("module instance arrays lower one instance per element") {
    const LowerResult r = lower_text(R"(
        module sub(input a, output y);
            assign y = a;
        endmodule
        module m;
            wire [1:0] y;
            reg  [1:0] a;
            sub u[1:0](a, y);
        endmodule
    )", nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());

    std::set<std::string> names;
    for (const ir::SignalInfo& s : r.module->signals()) {
        names.insert(s.name);
    }
    CHECK(names.contains("u[0].a"));
    CHECK(names.contains("u[0].y"));
    CHECK(names.contains("u[1].a"));
    CHECK(names.contains("u[1].y"));
}

// LRM 28.13 / 28.14: a MOS switch passes the strength of its data input to its
// output, and a resistive one reduces it. Clotho has no strength on a net value,
// so a switch always drives strong; that is exact when nothing the strength could
// be compared with is there, or every strength involved orders as strong does.
// Every other design is refused instead of resolved wrongly (docs/LRM_NOTES.md
// note 38). Where iverilog 13 ran a source it printed the LRM's value in the
// comment (the refusals) or the value the accepted designs below check.
TEST_CASE("a MOS switch whose strength matters is refused, not resolved wrongly") {
    const auto refused = [](std::string_view body, std::string_view what) {
        const LowerResult r = lower_text("module m;\n" + std::string(body) + "\nendmodule");
        CHECK_FALSE(r.ok);
        CHECK_MESSAGE(r.diagnostic_text().find(what) != std::string::npos, r.diagnostic_text());
    };
    constexpr std::string_view mos = "MOS switch";
    // A data input driven weaker than strong: an assign, a net declaration
    // assignment (iverilog: b=1), a gate, a driver in a concatenation.
    refused("wire a, b;\n assign (strong1, weak0) a = 1'b0;\n nmos n(b, a, 1'b1);\n assign b = 1'b1;", mos);
    refused("wire (strong1, weak0) a = 1'b0;\n wire b;\n nmos n(b, a, 1'b1);\n assign b = 1'b1;", mos);
    refused("wire a, c;\n assign (strong1, weak0) a = 1'b0;\n cmos n(c, a, 1'b1, 1'b0);\n assign c = 1'b1;", mos);
    refused("wire a, b;\n buf (weak0, weak1) g(a, 1'b0);\n nmos n(b, a, 1'b1);\n assign b = 1'b1;", mos);
    refused("wire a, b, q;\n assign (weak1, weak0) {a, b} = 2'b00;\n nmos n(q, a, 1'b1);\n assign q = 1'b1;", mos);
    // An element of a net array is no static terminal, so its strength is unknown.
    refused(
      "wire a [0:1];\n assign (strong1, weak0) a[0] = 1'b0;\n wire b;\n nmos n(b, a[0], 1'b1);\n assign b = 1'b1;",
      mos);
    // A pulled data input: pullup, tri1, a bit of a tri1 vector.
    refused("wire w, q;\n pullup (w);\n pmos (q, w, 1'b0);\n buf (q, 1'b0);", mos);
    refused("tri1 w;\n wire q;\n nmos (q, w, 1'b1);\n assign q = 1'b0;", mos);
    refused("tri1 [1:0] v;\n wire q;\n nmos (q, v[1], 1'b1);\n assign q = 1'b0;", mos);
    // A weak input that reaches the switch through an inout port (iverilog: q=0)
    // or through another switch, resistive or not (iverilog: q=0).
    constexpr std::string_view inout_design = R"(
        module sub(inout io, inout q);
          nmos n(q, io, 1'b1);
        endmodule
        module m;
          tri1 w;
          wire q;
          sub s(w, q);
          assign q = 1'b0;
        endmodule)";
    const LowerResult          r_inout      = lower_text(inout_design);
    CHECK_FALSE(r_inout.ok);
    CHECK(r_inout.diagnostic_text().find(mos) != std::string::npos);
    refused("tri1 w;\n wire m, q;\n nmos n1(m, w, 1'b1);\n nmos n2(q, m, 1'b1);\n assign q = 1'b0;", mos);
    refused("wire c, r, q;\n assign c = 1'b1;\n rnmos rn(r, c, 1'b1);\n nmos n(q, r, 1'b1);\n assign q = 1'b0;", mos);
    // A resistive switch beside a driver that is not one (iverilog: 0).
    refused("wire c, r;\n assign c = 1'b1;\n rnmos (r, c, 1'b1);\n assign r = 1'b0;", "LRM 28.14");
    refused("reg d;\n wire r;\n rpmos (r, d, 1'b0);\n assign r = 1'b0;", "LRM 28.14");
    refused("wire c, r;\n assign c = 1'b1;\n rcmos g(r, c, 1'b1, 1'b0);\n assign r = 1'b0;", "LRM 28.14");
    // Resistive and nonresistive switches on one net do not order as strong does.
    refused("reg d;\n wire r;\n rnmos (r, d, 1'b1);\n nmos (r, d, 1'b1);", mos);
    // The same switch on a pulled net: pull strength against a reduced one.
    refused("reg d;\n tri1 r;\n rnmos (r, d, 1'b1);", mos);
}

// LRM 28.16: "When one delay value is given, then this value shall be used for all
// propagation delays", so `and #(3)` is `and #3`; slang binds it as a three-delay control
// with one value, which was refused as a "triple". The lines of the first gate delay test
// above and of the cmos delay test, byte-identical to iverilog 13 for the bare spelling.
TEST_CASE("a single gate delay value in parentheses is the same delay (LRM 28.16)") {
    for (const std::string_view spelling : { "#3", "#(3)" }) {
        const std::string gate = "module m; logic a, b; wire y;\n and " + std::string(spelling) +
                                 " (y, a, b);\n"
                                 R"( initial begin
                a=0; b=0;
                #1 $display("y=%b", y);
                a=1; b=1;
                #4 $display("y=%b", y);
                a=0;
                #4 $display("y=%b", y);
                a=1; #1 a=0;
                #4 $display("y=%b", y);
                $finish;
            end endmodule)";
        CHECK_MESSAGE(run_capture(gate) == "y=x\ny=1\ny=0\ny=0\n", spelling);
    }
    for (const std::string_view spelling : { "#5", "#(5)" }) {
        const std::string cmos = "module m; logic d, nc, pc, b; wire w;\n cmos " + std::string(spelling) +
                                 " c (w, d, nc, pc);\n assign w = b;\n"
                                 R"( initial begin
                d = 0; nc = 1; pc = 0; b = 1'bz;
                #1 $display("t=%0t w=%b", $time, w);
                #5 $display("t=%0t w=%b", $time, w);
                d = 1;
                #6 $display("t=%0t w=%b", $time, w);
                nc = 0; pc = 1;
                #6 $display("t=%0t w=%b", $time, w);
                b = 0;
                #1 $display("t=%0t w=%b", $time, w);
                nc = 1; pc = 0;
                #6 $display("t=%0t w=%b", $time, w);
                $finish;
            end endmodule)";
        CHECK_MESSAGE(run_capture(cmos) == "t=1 w=x\nt=6 w=0\nt=12 w=1\nt=18 w=z\nt=19 w=0\nt=25 w=x\n", spelling);
    }
}

// A real value scales as it does without the parentheses.
TEST_CASE("a real single gate delay value in parentheses is scaled like the bare one") {
    for (const std::string_view spelling : { "#1.5", "#(1.5)" }) {
        const std::string src = "`timescale 1ns/1ps\n module m; logic a; wire y;\n buf " + std::string(spelling) +
                                " g (y, a);\n"
                                " initial begin a = 0; #1 $display(\"%0.3f y=%b\", $realtime, y);\n"
                                " #1 $display(\"%0.3f y=%b\", $realtime, y); #1 $finish; end endmodule";
        CHECK_MESSAGE(run_capture(src) == "1.000 y=x\n2.000 y=0\n", spelling);
    }
}
