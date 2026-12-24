#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

// $strobe / $strobeb / $strobeo / $strobeh per LRM §21.2.2: unlike $display,
// both evaluating the arguments and printing them are deferred to the
// Postponed region of the current time step, just before simulation time
// advances. Expectations are cross-checked against Icarus Verilog 13, which
// (like Clotho) rejects an automatic-lifetime argument at compile time.

namespace {

// JIT-run a module and capture stdout (mirrors display_test.cpp).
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

} // namespace

// The three time functions are all excluded, in any position. Oracle: Icarus
// Verilog 13.
TEST_CASE("$monitor ignores $stime and $realtime arguments") {
    CHECK(run_capture(R"(
        module m;
          reg [3:0] a = 0;
          initial begin
            $monitor("stime=%0d rt=%0t a=%0d", $stime, $realtime, a);
            #1 a = 1; #2; #1 a = 2;
            #1 $finish;
          end
        endmodule
    )") == "stime=0 rt=0 a=0\nstime=1 rt=1 a=1\nstime=4 rt=4 a=2\n");
}

// With no argument but time, the monitor prints once, when it is armed. Oracle:
// Icarus Verilog 13.
TEST_CASE("$monitor of only $time prints once") {
    CHECK(run_capture(R"(
        module m;
          initial begin
            $monitor("only time %0t", $time);
            #1; #1;
            #1 $finish;
          end
        endmodule
    )") == "only time 0\n");
}

// $fmonitor takes the same change detection as $monitor. Oracle: Icarus Verilog 13.
TEST_CASE("$fmonitor ignores a changing $time argument") {
    CHECK(run_capture(R"(
        module m;
          reg [3:0] a = 0;
          initial begin
            $fmonitor(1, "t=%0t a=%0d", $time, a);
            #1 a = 1;
            #2;
            #1 a = 2;
            #1 $finish;
          end
        endmodule
    )") == "t=0 a=0\nt=1 a=1\nt=4 a=2\n");
}
