#include <doctest/doctest.h>

#include <cstdio>
#include <regex>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

struct Run {
    int         code = 0;
    std::string out;
    std::string err;
};

std::string read_all(std::FILE* f) {
    std::fflush(f);
    std::rewind(f);
    std::string text;
    char        buf[512];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        text.append(buf, n);
    }
    return text;
}

// Run `source` under `cfg`, with what it writes to stdout and stderr.
Run run_captured(std::string_view source, const ir::SimulationConfig& cfg) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);
    std::FILE* out = std::tmpfile();
    std::FILE* err = std::tmpfile();
    REQUIRE(out != nullptr);
    REQUIRE(err != nullptr);
    std::fflush(stdout);
    std::fflush(stderr);
    const int saved_out = dup(fileno(stdout));
    const int saved_err = dup(fileno(stderr));
    dup2(fileno(out), fileno(stdout));
    dup2(fileno(err), fileno(stderr));
    Run run;
    run.code = ir::run_jit(*r.module, nullptr, cfg, {}, loc_resolver(r));
    std::fflush(stdout);
    std::fflush(stderr);
    dup2(saved_out, fileno(stdout));
    dup2(saved_err, fileno(stderr));
    close(saved_out);
    close(saved_err);
    run.out = read_all(out);
    run.err = read_all(err);
    std::fclose(out);
    std::fclose(err);
    return run;
}

// Two instances of one unit's comb block, each woken by its own input: two wake
// slots that hold the unit's one entry. Each `#1` ends a time step, so under
// stress the steps alternate between the two compilations of the entry.
constexpr std::string_view kChain = R"(
module inc(input logic [7:0] a, output logic [7:0] y);
    always_comb y = a + 8'd1;
endmodule
module top;
    logic [7:0] x = 0;
    logic [7:0] y0, y1;
    inc u0(.a(x), .y(y0));
    inc u1(.a(y0), .y(y1));
    initial begin
        for (int i = 0; i < 6; i++) begin
            x = i * 5;
            #1 $display("%0d %0d %0d", x, y0, y1);
        end
        $finish;
    end
endmodule
)";

// Two instances of one unit's clocked block on one clock net, which their ports
// merge with (LRM 23.3.3.7): one schedule group of two rows, which a dispatcher
// in root runs (scheduler-rules.md S10). The only other thunk is the continuous
// assignment driving the net. Each clock edge is a time step of its own, so under
// stress the edges alternate between the two compilations.
constexpr std::string_view kRows = R"(
module cnt(input wire clk, input wire [7:0] step);
    logic [7:0] r = 8'd0;
    always @(posedge clk) r <= r + step;
endmodule
module top;
    logic clk_r = 0;
    wire  clk = clk_r;
    cnt c0(.clk(clk), .step(8'd1));
    cnt c1(.clk(clk), .step(8'd3));
    initial begin
        for (int i = 0; i < 6; i++) begin
            #5 clk_r = 1;
            #5 clk_r = 0;
            $display("%0d %0d", c0.r, c1.r);
        end
        $finish;
    end
endmodule
)";

} // namespace

TEST_CASE("tier-up: comb thunks swapped at every time step compute what the first compilation does") {
    ir::SimulationConfig cfg;
    cfg.tier_up_after  = 0;
    cfg.tier_up_stress = true;
    cfg.stats |= static_cast<uint32_t>(ir::Stat::TierUp);
    const Run run = run_captured(kChain, cfg);
    CHECK(run.code == 0);
    // y = a + 1 through each instance (LRM 9.2.2.2, 11.4.3), sampled a step after x is set.
    CHECK(run.out == "0 1 2\n5 6 7\n10 11 12\n15 16 17\n20 21 22\n25 26 27\n");
    // The swap happened: the recompiled entry went into the instances' slots at the
    // first boundary, and later boundaries alternated the compilations.
    std::smatch m;
    REQUIRE_MESSAGE(std::regex_search(run.err, m, std::regex(R"(installed after step 1 in (\d+) slots)")), run.err);
    CHECK(std::stoul(m[1]) >= 2);
    REQUIRE_MESSAGE(std::regex_search(run.err, m, std::regex(R"(tier-up: (\d+) alternations)")), run.err);
    CHECK(std::stoul(m[1]) >= 1);
}

TEST_CASE("tier-up: a swap after some time steps leaves the output alone") {
    ir::SimulationConfig cfg;
    cfg.tier_up_after = 2;
    const Run run     = run_captured(kChain, cfg);
    CHECK(run.code == 0);
    CHECK(run.out == "0 1 2\n5 6 7\n10 11 12\n15 16 17\n20 21 22\n25 26 27\n");
    // Whether the compile finished before the run did, nothing more is said.
    CHECK(run.err == run_captured(kChain, {}).err);
}

TEST_CASE("tier-up: a dispatcher of several rows is swapped with its rows") {
    ir::SimulationConfig cfg;
    cfg.tier_up_after  = 0;
    cfg.tier_up_stress = true;
    cfg.stats |= static_cast<uint32_t>(ir::Stat::TierUp);
    const Run run = run_captured(kRows, cfg);
    CHECK(run.code == 0);
    // Each posedge adds the instance's step to its register (LRM 9.4.2, 10.4.2),
    // read after the following negedge.
    CHECK(run.out == "1 3\n2 6\n3 9\n4 12\n5 15\n6 18\n");
    // Two slots were repointed at the first boundary: the continuous assignment's
    // entry and the dispatcher, which runs both rows.
    std::smatch m;
    REQUIRE_MESSAGE(std::regex_search(run.err, m, std::regex(R"(installed after step 1 in (\d+) slots)")), run.err);
    CHECK(std::stoul(m[1]) == 2);
}
