#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include <unistd.h>

#include "Lower.h"
#include "ir/Jit.h"
#include "ir/SimConfig.h"

using namespace clotho;

// A combinational value its readers need only under a guard is computed only when
// the guard holds (docs/design/eager-values.md, "Sinking"). That must not change
// what any reader sees: a producer that sat idle while its readers did not need it
// has to catch up the moment they do, from the inputs as they are then. Each case
// drives a design through the transitions where that could go wrong and expects
// what the LRM gives for the design as written: the value of a combinational
// process is its function of the current inputs once the time step settles
// (LRM 4.7, 10.3, 9.2.2.2).

namespace {

std::string capture(int fd, auto&& body) {
    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);
    std::fflush(stdout);
    std::fflush(stderr);
    const int saved = dup(fd);
    dup2(fileno(tmp), fd);
    body();
    std::fflush(stdout);
    std::fflush(stderr);
    dup2(saved, fd);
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

// What the design prints.
std::string run(std::string_view source) {
    return capture(STDOUT_FILENO, [&] {
        const LowerResult r = lower_text(source);
        REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
        ir::run_jit(*r.module);
    });
}

// What `--stat=eager` prints for the design.
std::string stat(std::string_view source) {
    return capture(STDERR_FILENO, [&] {
        const LowerResult r =
          lower_text(source, nullptr, ir::SystemAccess::Off, false, false, static_cast<uint32_t>(ir::Stat::Eager));
        REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    });
}

bool has(const std::string& out, std::string_view text) {
    return out.find(text) != std::string::npos;
}

} // namespace

TEST_CASE("sink: a value that stayed idle while its reader did not need it catches up") {
    const std::string design = R"(
        module m(input logic [7:0] a, input logic [1:0] op, output logic [7:0] y);
            logic [3:0] cnt;
            always @* begin
                cnt = 4'd0;
                for (int i = 0; i < 8; i++) cnt = cnt + {3'd0, a[i]};
            end
            always @* begin
                case (op)
                    2'd0:    y = a;
                    2'd1:    y = {4'd0, cnt};
                    default: y = 8'hff;
                endcase
            end
        endmodule
        module tb;
            logic [7:0] a;
            logic [1:0] op;
            wire  [7:0] y;
            m dut(.*);
            initial begin
                a = 8'b1011_0110; op = 2'd0;
                #1 $display("%h", y);
                op = 2'd1;
                #1 $display("%h", y);
                a = 8'hff;
                #1 $display("%h", y);
                op = 2'd2;
                #1 $display("%h", y);
                op = 2'd1;
                #1 $display("%h", y);
                a = 8'h01; op = 2'd2;
                #1;
                op = 2'd1;
                #1 $display("%h", y);
                a = 8'h03;
                #1 $display("%h", y);
                $finish;
            end
        endmodule
    )";
    // popcount(b6) = 5, popcount(ff) = 8, then 1 after the idle change, then 2.
    CHECK(run(design) == "b6\n05\n08\nff\n08\n01\n02\n");
    CHECK(has(stat(design), "eager: sink unit m: 1 process(es) gated"));
}

TEST_CASE("sink: a chain of values follows its last reader's guard") {
    const std::string design = R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y);
            logic [7:0] t, u;
            assign t = a + b;
            assign u = t ^ a;
            always @* begin
                if (s) y = u;
                else   y = 8'h00;
            end
        endmodule
        module tb;
            logic [7:0] a, b;
            logic       s;
            wire  [7:0] y;
            m dut(.*);
            initial begin
                a = 8'd3; b = 8'd4; s = 1'b0;
                #1 $display("%h", y);
                s = 1'b1;
                #1 $display("%h", y);
                a = 8'd5;
                #1 $display("%h", y);
                s = 1'b0;
                #1 $display("%h", y);
                a = 8'd1; b = 8'd1; s = 1'b1;
                #1 $display("%h", y);
                $finish;
            end
        endmodule
    )";
    // u = (a + b) ^ a: 7^3 = 4, 9^5 = c, 2^1 = 3.
    CHECK(run(design) == "00\n04\n0c\n00\n03\n");
    CHECK(has(stat(design), "eager: sink unit m: 2 process(es) gated"));
}

TEST_CASE("sink: an unknown predicate takes the else side and the value still catches up") {
    const std::string design = R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y);
            logic [7:0] t;
            assign t = a + b;
            always @* begin
                if (s) y = t;
                else   y = 8'h55;
            end
        endmodule
        module tb;
            logic [7:0] a, b;
            logic       s;
            wire  [7:0] y;
            m dut(.*);
            initial begin
                a = 8'd1; b = 8'd2; s = 1'bx;
                #1 $display("%h", y);
                s = 1'b1;
                #1 $display("%h", y);
                s = 1'bz;
                #1 $display("%h", y);
                a = 8'd4;
                #1 $display("%h", y);
                s = 1'b1;
                #1 $display("%h", y);
                $finish;
            end
        endmodule
    )";
    // LRM 12.4: an if on x or z takes the else side.
    CHECK(run(design) == "55\n03\n55\n55\n06\n");
}

TEST_CASE("sink: a value with two readers in different processes is computed for either") {
    const std::string design = R"(
        module m(input logic [7:0] a, b, input logic s, r, output logic [7:0] y1, y2);
            logic [7:0] t;
            assign t = a + b;
            always @* begin
                if (s) y1 = t;
                else   y1 = 8'h00;
            end
            always @* begin
                if (r) y2 = ~t;
                else   y2 = 8'h00;
            end
        endmodule
        module tb;
            logic [7:0] a, b;
            logic       s, r;
            wire  [7:0] y1, y2;
            m dut(.*);
            initial begin
                a = 8'd1; b = 8'd1; s = 1'b0; r = 1'b0;
                #1 $display("%h %h", y1, y2);
                s = 1'b1;
                #1 $display("%h %h", y1, y2);
                r = 1'b1;
                #1 $display("%h %h", y1, y2);
                s = 1'b0;
                #1 $display("%h %h", y1, y2);
                a = 8'd4;
                #1 $display("%h %h", y1, y2);
                r = 1'b0; s = 1'b1;
                #1 $display("%h %h", y1, y2);
                $finish;
            end
        endmodule
    )";
    // t = a + b: 2, then 5 after a changes; ~t = fd, then fa.
    CHECK(run(design) == "00 00\n02 00\n02 fd\n00 fd\n00 fa\n05 00\n");
}

TEST_CASE("sink: the guard and the value change in one time step") {
    const std::string design = R"(
        module m(input logic [7:0] a, input logic s, output logic [7:0] y);
            logic [7:0] t;
            assign t = a * 8'd3;
            always @* begin
                if (s) y = t;
                else   y = 8'h00;
            end
        endmodule
        module tb;
            logic [7:0] a;
            logic       s;
            wire  [7:0] y;
            m dut(.*);
            initial begin
                a = 8'd1; s = 1'b0;
                #1 $display("%h", y);
                s = 1'b1; a = 8'd5;
                #1 $display("%h", y);
                a = 8'd6; s = 1'b0;
                #1 $display("%h", y);
                s = 1'b1;
                #1 $display("%h", y);
                $finish;
            end
        endmodule
    )";
    // 5 * 3 = f, then idle through a = 6 and caught up: 6 * 3 = 12.
    CHECK(run(design) == "00\n0f\n00\n12\n");
}

TEST_CASE("sink: the right side of && is computed only when the left is true") {
    const std::string design = R"(
        module m(input logic [7:0] a, input logic s, output logic y);
            logic [7:0] t;
            assign t = a - 8'd1;
            assign y = s && (t == 8'd4);
        endmodule
        module tb;
            logic [7:0] a;
            logic       s;
            wire        y;
            m dut(.*);
            initial begin
                a = 8'd5; s = 1'b0;
                #1 $display("%b", y);
                s = 1'b1;
                #1 $display("%b", y);
                a = 8'd6;
                #1 $display("%b", y);
                s = 1'b0; a = 8'd5;
                #1 $display("%b", y);
                s = 1'b1;
                #1 $display("%b", y);
                $finish;
            end
        endmodule
    )";
    CHECK(run(design) == "0\n1\n0\n0\n1\n");
}

TEST_CASE("sink: a ternary with an unknown predicate still merges both arms") {
    const std::string design = R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y);
            logic [7:0] t;
            assign t = a + b;
            assign y = s ? t : 8'h00;
        endmodule
        module tb;
            logic [7:0] a, b;
            logic       s;
            wire  [7:0] y;
            m dut(.*);
            initial begin
                a = 8'h00; b = 8'h00; s = 1'bx;
                #1 $display("%b", y);
                a = 8'h0f;
                #1 $display("%b", y);
                s = 1'b1;
                #1 $display("%b", y);
                s = 1'b0;
                #1 $display("%b", y);
                $finish;
            end
        endmodule
    )";
    // LRM 11.4.11, Table 11-20: with an unknown predicate the arms are merged bit by
    // bit, a bit both arms agree on kept and the others x.
    CHECK(run(design) == "00000000\n0000xxxx\n00001111\n00000000\n");
    // The value is read only in the first arm, so it is computed when the predicate
    // is not definitely 0.
    CHECK(has(stat(design), "eager: sink unit m: 1 process(es) gated"));
}

TEST_CASE("sink: each arm of a ternary is computed when its side can be taken") {
    const std::string design = R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y);
            logic [7:0] t1, t2;
            assign t1 = a + b;
            assign t2 = a - b;
            assign y  = s ? t1 : t2;
        endmodule
        module tb;
            logic [7:0] a, b;
            logic       s;
            wire  [7:0] y;
            m dut(.*);
            initial begin
                a = 8'd5; b = 8'd3; s = 1'b1;
                #1 $display("%b", y);
                s = 1'b0;
                #1 $display("%b", y);
                a = 8'd9;
                #1 $display("%b", y);
                s = 1'b1;
                #1 $display("%b", y);
                s = 1'bx;
                #1 $display("%b", y);
                a = 8'd1;
                #1 $display("%b", y);
                s = 1'b0;
                #1 $display("%b", y);
                $finish;
            end
        endmodule
    )";
    // t1 = a + b, t2 = a - b: 8; 2; 6 after a changes while the second arm is taken;
    // 12 once the first is taken again; then with s unknown the arms merge bit by bit
    // (LRM 11.4.11): 0c with 06, and 04 with fe; last t2 = fe.
    CHECK(run(design) == "00001000\n00000010\n00000110\n00001100\n0000x1x0\nxxxxx1x0\n11111110\n");
    CHECK(has(stat(design), "eager: sink unit m: 2 process(es) gated"));
}

TEST_CASE("sink: a value every reader needs is left alone") {
    const std::string design = R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y);
            logic [7:0] t;
            assign t = a + b;
            always @* begin
                if (s) y = t;
                else   y = t + 8'd1;
            end
        endmodule
    )";
    CHECK(has(stat(design), "eager: sink unit m: 0 process(es) gated"));
}
