#include <doctest/doctest.h>

#include <cstdio>
#include <string>
#include <string_view>

#include <unistd.h>

#include "Lower.h"
#include "ir/SimConfig.h"

using namespace clotho;

// `--stat=eager` reports, per unit, which combinational values only some of their
// readers' paths need (docs/design/eager-values.md). It is a report: it changes
// nothing the design computes. The expected lines below come from the definition
// the report states, worked out by hand for each design before the analysis was
// written: a value is conditional when every read of it sits under a guard (an
// if/else arm, a case arm, a ternary arm or the right side of && / ||) and
// always when some read is unguarded or the guards of all its reads cover every
// path (both arms of an if, every arm and the default of a case).

namespace {

// The report `--stat=eager` prints for `source`, read from stderr.
std::string report(std::string_view source) {
    std::FILE* tmp = std::tmpfile();
    REQUIRE(tmp != nullptr);
    std::fflush(stderr);
    const int saved = dup(fileno(stderr));
    dup2(fileno(tmp), fileno(stderr));

    const LowerResult r =
      lower_text(source, nullptr, ir::SystemAccess::Off, false, false, static_cast<uint32_t>(ir::Stat::Eager));

    std::fflush(stderr);
    dup2(saved, fileno(stderr));
    close(saved);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());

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

bool has(const std::string& out, std::string_view line) {
    return out.find(line) != std::string::npos;
}

} // namespace

TEST_CASE("eager report: a value read only in one ternary arm is conditional") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y);
            logic [7:0] t;
            assign t = a + b;
            assign y = s ? t : 8'd0;
        endmodule
    )");
    CHECK(has(out, "eager: unit m: 1 conditional"));
    CHECK(has(out, "eager:   cond t "));
}

TEST_CASE("eager report: a value with an unguarded read is always needed") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y);
            logic [7:0] t;
            assign t = a + b;
            assign y = s ? t : (t ^ a);
        endmodule
    )");
    CHECK_FALSE(has(out, "eager:   cond t "));
    CHECK(has(out, "eager: unit m: 0 conditional, 1 always"));
}

TEST_CASE("eager report: reads in both arms of an if cover every path") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y);
            logic [7:0] t;
            assign t = a + b;
            always @* begin
                if (s) y = t;
                else   y = t + 8'd1;
            end
        endmodule
    )");
    CHECK_FALSE(has(out, "eager:   cond t "));
    CHECK(has(out, "eager: unit m: 0 conditional, 1 always"));
}

TEST_CASE("eager report: each value read in one arm of a case is conditional, one read in every arm is not") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, input logic [1:0] op, output logic [7:0] y);
            logic [7:0] t0, t1, t2;
            assign t0 = a + b;
            assign t1 = a - b;
            assign t2 = a ^ b;
            always @* begin
                case (op)
                    2'd0:    y = t0 ^ t2;
                    2'd1:    y = t1 ^ t2;
                    default: y = t2;
                endcase
            end
        endmodule
    )");
    CHECK(has(out, "eager:   cond t0 "));
    CHECK(has(out, "eager:   cond t1 "));
    CHECK_FALSE(has(out, "eager:   cond t2 "));
    CHECK(has(out, "eager: unit m: 2 conditional, 1 always"));
}

TEST_CASE("eager report: a value read in two arms is conditional on either") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, input logic [1:0] op, output logic [7:0] y);
            logic [7:0] t;
            assign t = a + b;
            always @* begin
                case (op)
                    2'd0:    y = t;
                    2'd1:    y = ~t;
                    default: y = 8'd0;
                endcase
            end
        endmodule
    )");
    CHECK(has(out, "eager:   cond t "));
}

TEST_CASE("eager report: a casez chain guards like nested ifs") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, input logic [1:0] op, output logic [7:0] y);
            logic [7:0] t0, t1;
            assign t0 = a + b;
            assign t1 = a - b;
            always @* begin
                casez (op)
                    2'b1?:   y = t0;
                    2'b01:   y = t1;
                    default: y = 8'd0;
                endcase
            end
        endmodule
    )");
    CHECK(has(out, "eager:   cond t0 "));
    CHECK(has(out, "eager:   cond t1 "));
}

TEST_CASE("eager report: the right operand of && is guarded by the left") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, input logic s, output logic y);
            logic [7:0] t;
            assign t = a + b;
            assign y = s && (|t);
        endmodule
    )");
    CHECK(has(out, "eager:   cond t "));
}

TEST_CASE("eager report: a value read unguarded only by a conditionally needed value is conditional too") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y);
            logic [7:0] t, u;
            assign t = a + b;
            assign u = t ^ a;
            assign y = s ? u : 8'd0;
        endmodule
    )");
    CHECK(has(out, "eager:   cond u "));
    CHECK(has(out, "eager:   cond t "));
    CHECK(has(out, "chain=1"));
    CHECK(has(out, "eager: unit m: 2 conditional, 0 always"));
}

TEST_CASE("eager report: a chain that ends in an unguarded read is always needed") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, output logic [7:0] y);
            logic [7:0] t, u;
            assign t = a + b;
            assign u = t ^ a;
            assign y = u ^ b;
        endmodule
    )");
    CHECK(has(out, "eager: unit m: 0 conditional, 2 always"));
}

TEST_CASE("eager report: a value only its own process reads is unread") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, output logic [7:0] y);
            logic [7:0] tmp;
            always @* begin
                tmp = a + 8'd1;
                y   = tmp ^ a;
            end
        endmodule
    )");
    CHECK(has(out, "eager: unit m: 0 conditional, 0 always, 1 unread"));
    CHECK(has(out, "eager:   unread tmp "));
}

TEST_CASE("eager report: a loop producer is marked as one") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, input logic s, output logic [3:0] y);
            logic [3:0] cnt;
            always @* begin
                cnt = 4'd0;
                for (int i = 0; i < 8; i++) cnt = cnt + {3'd0, a[i]};
            end
            assign y = s ? cnt : 4'd0;
        endmodule
    )");
    CHECK(has(out, "eager:   cond cnt "));
    CHECK(has(out, "loop=1"));
}

TEST_CASE("eager report: a value a process waits on without reading is always needed") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y, output logic z);
            logic [7:0] t;
            assign t = a + b;
            assign y = s ? t : 8'd0;
            always @(t) z = ~z;
            initial z = 0;
        endmodule
    )");
    CHECK_FALSE(has(out, "eager:   cond t "));
}

TEST_CASE("eager report: a signal two processes write is not analysed") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, input logic s, output logic [7:0] y);
            logic [7:0] t;
            always @* if (s) t = a;
            always @* if (!s) t = b;
            assign y = s ? t : 8'd0;
        endmodule
    )");
    CHECK_FALSE(has(out, "eager:   cond t "));
}

TEST_CASE("eager report: a clocked reader's conditional read is reported as such") {
    const std::string out = report(R"(
        module m(input logic clk, input logic en, input logic [7:0] a, b, output logic [7:0] q);
            logic [7:0] t;
            assign t = a + b;
            always @(posedge clk) if (en) q <= t;
        endmodule
    )");
    CHECK_FALSE(has(out, "eager:   cond t "));
    CHECK(has(out, "eager:   cond-clocked t "));
}

TEST_CASE("eager report: a child's output read in one arm of the parent is reported") {
    const std::string out = report(R"(
        module child(input logic [7:0] a, output logic [7:0] y);
            assign y = a + 8'd1;
        endmodule
        module m(input logic [7:0] a, input logic s, output logic [7:0] y);
            logic [7:0] cy;
            child c(.a(a), .y(cy));
            assign y = s ? cy : 8'd0;
        endmodule
    )");
    CHECK(has(out, "eager: unit m:"));
    CHECK(has(out, "eager:   cond-child cy "));
}

TEST_CASE("eager report: a design with nothing conditional prints a zero line, never a candidate") {
    const std::string out = report(R"(
        module m(input logic [7:0] a, b, output logic [7:0] y);
            assign y = a + b;
        endmodule
    )");
    CHECK(has(out, "eager: unit m: 0 conditional"));
    CHECK_FALSE(has(out, "eager:   cond"));
}
