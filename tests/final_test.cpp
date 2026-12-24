#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"

using namespace clotho;
using test::run_capture;

// What the LRM leaves to the tool (9.2.3, 20.2): the order of final procedures, and the rest of
// time zero after a $finish in a declaration initializer. tests/lrm/final_procedures has the
// LRM's own rules.

// The second instance's initializer must not start once the first has finished
// the simulation; the first one to run prints once.
TEST_CASE("a second initializer does not run after $finish in the first") {
    CHECK(run_capture(R"(
        module m;
            function int f();
                $display("initializer ran");
                $finish(0);
                return 1;
            endfunction
            int v = f();
        endmodule
        module top;
            m a();
            m b();
        endmodule
    )") == "initializer ran\n");
}

// LRM 6.8 and 20.2: the initial procedure never starts after a $finish in an
// initializer; 9.2.3: the final procedure still runs once.
TEST_CASE("final runs once after $finish in a declaration initializer") {
    CHECK(run_capture(R"(
        module top;
            function int f();
                $finish(0);
                return 1;
            endfunction
            int v = f();
            initial $display("initial ran");
            final $display("final ran");
        endmodule
    )") == "final ran\n");
}

// 9.2.3 asks for an "arbitrary but deterministic sequential order". Clotho runs the final
// procedures of a module in source order.
TEST_CASE("multiple final blocks run in source order") {
    CHECK(run_capture(R"(
        module m;
            final $display("final A");
            final $display("final B");
            final $display("final C");
        endmodule
    )") == "final A\nfinal B\nfinal C\n");
}
