#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

// Static subscriptions notified along the instance hierarchy
// (docs/design/static-comb.md, "Direct notification"): a write reaches the
// processes subscribed to it within its instance, in a child it drives, and in
// the parent it drives, for any-change and edge subscriptions alike. Every
// expected string is iverilog 13's output for the same design.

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
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, tmp)) > 0) {
        out.append(buf, n);
    }
    std::fclose(tmp);
    return out;
}

void check_all_lowerings(std::string_view source, const std::string& expected) {
    CHECK(run_capture(source) == expected);
    CHECK(run_capture(source, { .thunk = false }) == expected);
    CHECK(run_capture(source, { .fuse = false, .thunk = false }) == expected);
}

} // namespace

TEST_CASE("notify: a write reaches a child, a sibling, and a grandchild's output its grandparent reads") {
    constexpr std::string_view src = R"(
        module inc(input logic [7:0] a, output logic [7:0] y);
            assign y = a + 8'd1;
        endmodule
        module dbl(input logic [7:0] a, output logic [7:0] y);
            inc i(.a(a), .y(y));
        endmodule
        module t;
            logic [7:0] r = 0;
            logic [7:0] y1, y2, y3, s;
            inc u1(.a(r),  .y(y1));
            inc u2(.a(y1), .y(y2));
            dbl u3(.a(y2), .y(y3));
            assign s = y3 ^ r;
            initial begin
                #1 $display("%0d %0d %0d %0d", y1, y2, y3, s);
                r = 8'd10;
                #1 $display("%0d %0d %0d %0d", y1, y2, y3, s);
                r = 8'd250;
                #1 $display("%0d %0d %0d %0d", y1, y2, y3, s);
            end
        endmodule
    )";
    check_all_lowerings(src, "1 2 3 3\n11 12 13 7\n251 252 253 7\n");
}

TEST_CASE("notify: one unit under two parents, and one signal fanned out to several children") {
    constexpr std::string_view src = R"(
        module leaf(input logic [3:0] a, output logic [3:0] y);
            assign y = ~a;
        endmodule
        module wa(input logic [3:0] a, output logic [3:0] y);
            leaf l(.a(a), .y(y));
        endmodule
        module wb(input logic [3:0] a, output logic [3:0] y);
            logic [3:0] m;
            assign m = a + 4'd2;
            leaf l(.a(m), .y(y));
        endmodule
        module t;
            logic [3:0] r = 0;
            logic [3:0] p, q, f1, f2;
            wa ua(.a(r), .y(p));
            wb ub(.a(r), .y(q));
            leaf k1(.a(r), .y(f1));
            leaf k2(.a(r), .y(f2));
            initial begin
                #1 $display("%h %h %h %h", p, q, f1, f2);
                r = 4'd5;
                #1 $display("%h %h %h %h", p, q, f1, f2);
            end
        endmodule
    )";
    check_all_lowerings(src, "f d f f\na 8 a a\n");
}

// Measured from #1: the net powers up x, and whether its x -> 0 at time zero is
// a negedge the child sees is one of the orders LRM 4.7 leaves open.
TEST_CASE("notify: edge subscriptions in a child see the edges of a value its parent computes") {
    constexpr std::string_view src = R"(
        module cnt(input logic clk, input logic en, output logic [7:0] p, output logic [7:0] n);
            initial begin p = 0; n = 0; end
            always @(posedge clk) if (en) p <= p + 8'd1;
            always @(negedge clk) n <= n + 8'd1;
        endmodule
        module t;
            logic clk = 0, gate = 1, en = 1;
            logic gclk;
            logic [7:0] p, n;
            integer dyn = 0, p0, n0;
            assign gclk = clk & gate;
            cnt c(.clk(gclk), .en(en), .p(p), .n(n));
            always #5 clk = ~clk;
            initial begin
                repeat (3) @(posedge c.clk) dyn = dyn + 1;
            end
            initial begin
                #1 p0 = p; n0 = n;
                #41 gate = 0;
                #20 gate = 1;
                #30 $display("%0d %0d %0d", p - p0, n - n0, dyn);
                $finish;
            end
        endmodule
    )";
    check_all_lowerings(src, "7 7 3\n");
}

TEST_CASE("notify: a child's output feeds its own subscription and its parent's register") {
    constexpr std::string_view src = R"(
        module q(input logic [7:0] d, output logic [7:0] y, output logic odd);
            assign y = d * 8'd3;
            always @* odd = y[0];
        endmodule
        module t;
            logic clk = 0;
            logic [7:0] r = 1, y;
            logic odd;
            integer k;
            q u(.d(r), .y(y), .odd(odd));
            always @(posedge clk) r <= r + y;
            initial begin
                for (k = 0; k < 4; k = k + 1) begin
                    #1 clk = 1; #1 clk = 0;
                    $display("%0d %0d %0d", r, y, odd);
                end
            end
        endmodule
    )";
    check_all_lowerings(src, "4 12 0\n16 48 0\n64 192 0\n0 0 0\n");
}
