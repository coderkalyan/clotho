// Rank order: the active region dispatches the statically subscribed groups it
// has ready in topological rank, not first-woken-first (SimulationConfig::rank_order,
// docs/design/rank-order.md).
//
// The order of active-region events is open (LRM 4.7), so values must agree with
// the gate off; what rank order guarantees beyond that is that a consumer whose
// producer is ready in the same drain runs after it, once.

#include <cstdio>
#include <string>
#include <string_view>

#include <doctest/doctest.h>
#include <unistd.h>

#include "Lower.h"
#include "ir/Jit.h"
#include "ir/SimConfig.h"

using namespace clotho;

namespace {

std::string run_capture(std::string_view source, ir::SimulationConfig config = {}) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);

    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(tmp), fileno(stdout));

    ir::run_jit(*r.module, nullptr, config);

    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);

    std::string out;
    std::rewind(tmp);
    char   buf[4096];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);
    return out;
}

} // namespace

TEST_CASE("rank order: a consumer ready with its producer runs once, after it") {
    // Each clock edge commits r1 then r2. r1's commit wakes the consumer, r2's
    // the producer of its other input. First-woken-first runs the consumer on a
    // stale b and again once b changes (8 runs over 4 edges, which iverilog 13
    // also prints); by rank the producer runs first and the consumer once per
    // edge. Values are the same either way.
    static const char* src = R"(
module top;
  reg clk = 0;
  reg [7:0] r1 = 0, r2 = 0;
  reg [7:0] b, c;
  int cruns = 0;
  always @(r2) b = r2 + 1;
  always @(r1 or b) begin
    cruns = cruns + 1;
    c = r1 + b;
  end
  always @(posedge clk) begin
    r1 <= r1 + 1;
    r2 <= r2 + 2;
  end
  initial begin
    repeat (4) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("r1=%0d r2=%0d b=%0d c=%0d", r1, r2, b, c);
    $display("cruns=%0d", cruns);
    $finish;
  end
endmodule
)";
    CHECK(run_capture(src) == "r1=4 r2=8 b=9 c=13\ncruns=4\n");
    CHECK(run_capture(src, { .thunk = false }) == "r1=4 r2=8 b=9 c=13\ncruns=4\n");
    CHECK(run_capture(src, { .rank_order = false }) == "r1=4 r2=8 b=9 c=13\ncruns=8\n");
}
