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

// Guard: only a whole integral scalar target is lowered; a bit/part-select
// target fails loud.
TEST_CASE("inertial CA delay: select target is rejected") {
    const std::string err = lower_error(R"(
        module m; logic a; logic [3:0] y; assign #5 y[2] = a; endmodule)");
    CHECK(err.find("whole integral scalar") != std::string::npos);
}
