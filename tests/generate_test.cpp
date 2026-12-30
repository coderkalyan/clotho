#include <doctest/doctest.h>

#include <set>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "ir/Module.h"

using namespace clotho;

namespace {

// All flattened signal names in the lowered module.
std::set<std::string> signal_names(const ir::Module& m) {
    std::set<std::string> names;
    for (const ir::SignalInfo& s : m.signals()) {
        names.insert(s.name);
    }
    return names;
}

} // namespace

// 27.4: each loop entry is a distinct scope; its nets flatten under a
// subscripted hierarchical path so repeated bodies stay unique.
TEST_CASE("for-generate flattens each entry under a subscripted prefix") {
    const LowerResult r = lower_text(R"(
        module m;
            genvar i;
            generate
                for (i = 0; i < 2; i = i + 1) begin : g
                    wire [3:0] x;
                    assign x = i;
                end
            endgenerate
        endmodule
    )", nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());

    const std::set<std::string> names = signal_names(*r.module);
    CHECK(names.contains("g[0].x"));
    CHECK(names.contains("g[1].x"));
}

// A generate block instantiating a module flattens the child below the block's
// hierarchical prefix.
TEST_CASE("a module instance inside a for-generate flattens under the block") {
    const LowerResult r = lower_text(R"(
        module inv(input a, output y);
            assign y = ~a;
        endmodule
        module m(input g_in, output [1:0] o);
            genvar i;
            generate
                for (i = 0; i < 2; i = i + 1) begin : g
                    inv u(.a(g_in), .y(o[i]));
                end
            endgenerate
        endmodule
    )", nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());

    const std::set<std::string> names = signal_names(*r.module);
    CHECK(names.contains("g[0].u.a"));
    CHECK(names.contains("g[0].u.y"));
    CHECK(names.contains("g[1].u.a"));
    CHECK(names.contains("g[1].u.y"));
}

// An instance array nested inside a generate block flattens under both the
// block's prefix and the array's own per-element subscript (LRM 23.3.6 +
// 27.4 composed).
TEST_CASE("an instance array inside a generate block flattens under both prefixes") {
    const LowerResult r = lower_text(R"(
        module inv(input a, output y);
            assign y = ~a;
        endmodule
        module m(input [3:0] g_in, output [3:0] o);
            genvar i;
            generate
                if (1) begin : g
                    inv u[3:0](.a(g_in), .y(o));
                end
            endgenerate
        endmodule
    )", nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());

    const std::set<std::string> names = signal_names(*r.module);
    for (int i = 0; i < 4; i++) {
        CHECK(names.contains("g.u[" + std::to_string(i) + "].a"));
        CHECK(names.contains("g.u[" + std::to_string(i) + "].y"));
    }
}

// LRM A.8.4, A.9.3: a constant expression may select a parameter through downward
// generate blocks, while references through module instances or upward paths stay illegal.
TEST_CASE("constant expression accepts parameter inside generate block and rejects instance path") {
    CHECK(test::run_capture(R"(
        module top;
            if (1) begin : a
                localparam W = 5;
                if (1) begin : b
                    localparam V = 3;
                end
            end
            for (genvar i = 1; i < 3; i++) begin : g
                localparam W = i * 4;
            end
            logic [a.W-1:0] x;
            logic [g[2].W-1:0] y;
            logic [a.b.V-1:0] z;
            initial $display("%0d %0d %0d", $bits(x), $bits(y), $bits(z));
        endmodule
    )") == "5 8 3\n");

    const LowerResult bad_inst = lower_text(R"(
        module child; localparam W = 4; endmodule
        module top;
            child u();
            logic [u.W-1:0] x;
        endmodule
    )");
    CHECK_FALSE(bad_inst.ok);
    CHECK(bad_inst.diagnostic_text().find("by hierarchical name is not allowed in a constant expression") !=
          std::string::npos);

    const LowerResult bad_upward = lower_text(R"(
        module top;
            if (1) begin : a localparam W = 4; end
            logic [top.a.W-1:0] x;
        endmodule
    )");
    CHECK_FALSE(bad_upward.ok);
    CHECK(bad_upward.diagnostic_text().find("by hierarchical name is not allowed in a constant expression") !=
          std::string::npos);
}
