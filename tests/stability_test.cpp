#include <doctest/doctest.h>

#include <cstdio>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

// Value stability (docs/design/feedback.md, "Value stability"). Expected values
// are read from the designs: which signal changes at which clock edge.

namespace {

// Run a design sampling every `period` steps (each interval drawn around it)
// and return the report it wrote.
std::string report_of(std::string_view source, uint64_t period) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    const std::string path =
      (std::filesystem::temp_directory_path() / (clotho::test::detail::unique_stem() + ".st")).string();
    ir::SimulationConfig cfg;
    cfg.stability_report = path;
    cfg.stability_period = period;

    std::FILE* devnull = std::tmpfile();
    REQUIRE(devnull != nullptr);
    std::fflush(stdout);
    const int saved = dup(fileno(stdout));
    dup2(fileno(devnull), fileno(stdout));
    ir::run_jit(*r.module, nullptr, cfg, {}, loc_resolver(r));
    std::fflush(stdout);
    dup2(saved, fileno(stdout));
    close(saved);
    std::fclose(devnull);

    std::FILE* f = std::fopen(path.c_str(), "rb");
    REQUIRE_MESSAGE(f != nullptr, "the run wrote no stability report");
    std::string out;
    char        buf[512];
    size_t      n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
    }
    std::fclose(f);
    std::remove(path.c_str());
    return out;
}

struct Line {
    long        instances = -1;
    long        changes   = -1;
    std::string stable;
};

// The report's line for `signal`, which the test's design declares once. A key
// is named by its first instance's signal, which a child prefixes with its
// instance path (`a.n`).
std::optional<Line> line_of(const std::string& report, std::string_view signal) {
    std::istringstream in(report);
    std::string        text;
    while (std::getline(in, text)) {
        std::istringstream words(text);
        std::string        unit, name, k1, k2, k3;
        Line               l;
        if (!(words >> unit >> name >> k1 >> l.instances >> k2 >> l.changes >> k3 >> l.stable) || k1 != "instances") {
            continue;
        }
        const std::string dotted = "." + std::string(signal);
        if (name == signal || (name.size() > dotted.size() && name.ends_with(dotted))) {
            return l;
        }
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("stability: a constant signal is stable and a counter changes at every edge") {
    // Sampled at every step boundary: `t` takes a new value at each of the 200
    // posedges before the finish (times 5, 15, ..., 1995), each seen at the
    // boundary after its step; `c` is never written after its initializer.
    const std::string report = report_of(R"(
module top;
  logic       clk = 0;
  logic [7:0] c   = 8'd5;
  logic [7:0] t   = 8'd0;
  always #5 clk = ~clk;
  always @(posedge clk) t <= t + 8'd1;
  initial begin
    #2000 $display("%0d %0d", c, t);
    $finish;
  end
endmodule
)",
                                         1);
    CAPTURE(report);
    const std::optional<Line> c = line_of(report, "c");
    const std::optional<Line> t = line_of(report, "t");
    REQUIRE(c.has_value());
    REQUIRE(t.has_value());
    CHECK(c->changes == 0);
    CHECK(c->stable == "always");
    CHECK(t->changes == 200);
    // Whether a boundary follows the finishing step is the scheduler's business,
    // not the design's: only that `t` was still changing at the end is asked.
    CHECK(t->stable != "always");
}

TEST_CASE("stability: a unit's signal is stable only if every instance's is") {
    // Two instances of `leaf`: `a` never counts, `b` counts at every posedge, so
    // `n` changes in one instance and the key is not stable.
    const std::string report = report_of(R"(
module leaf(input logic clk, input logic en);
  logic [3:0] n = 4'd0;
  always @(posedge clk) if (en) n <= n + 4'd1;
  final $display("%0d", n);
endmodule
module top;
  logic clk = 0;
  always #5 clk = ~clk;
  leaf a(.clk(clk), .en(1'b0));
  leaf b(.clk(clk), .en(1'b1));
  initial #200 $finish;
endmodule
)",
                                         1);
    CAPTURE(report);
    const std::optional<Line> n = line_of(report, "n");
    REQUIRE(n.has_value());
    CHECK(n->instances == 2);
    CHECK(n->changes > 0);
    CHECK(n->stable != "always");
}

TEST_CASE("stability: jittered intervals see a pulse that a fixed phase could miss") {
    // `p` is 1 for one clock period (two steps) in every eight, so it is up for 2
    // of every 16 steps; sampled about every 16 steps at a fixed phase, every
    // sample could land where it is 0. Intervals drawn from 8 to 24 steps land in
    // the pulse with probability 1/8 each, over about 200 samples.
    const std::string report = report_of(R"(
module top;
  logic       clk = 0;
  logic [2:0] cnt = 3'd0;
  logic       p   = 1'b0;
  always #5 clk = ~clk;
  always @(posedge clk) begin
    cnt <= cnt + 3'd1;
    p   <= cnt == 3'd7;
  end
  initial begin
    #16000 $display("%0d", p);
    $finish;
  end
endmodule
)",
                                         16);
    CAPTURE(report);
    const std::optional<Line> p = line_of(report, "p");
    REQUIRE(p.has_value());
    CHECK(p->changes > 0);
}
