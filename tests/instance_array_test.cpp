#include <doctest/doctest.h>

#include <set>
#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "ir/Jit.h"
#include "ir/Module.h"

using namespace clotho;
using test::run_capture;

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

// Each array element is a distinct instance with its own flattened signal
// path, named <array>[<index>] using the declared (not canonical) index.
TEST_CASE("descending instance array elements flatten under <name>[<index>]") {
    const LowerResult r = lower_text(R"(
        module inv(input a, output y);
            assign y = ~a;
        endmodule
        module m;
            wire [2:0] g_in;
            wire [2:0] o;
            inv u[2:0](.a(g_in), .y(o));
        endmodule
    )", nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());

    const std::set<std::string> names = signal_names(*r.module);
    CHECK(names.contains("u[0].a"));
    CHECK(names.contains("u[1].a"));
    CHECK(names.contains("u[2].a"));
    CHECK(names.contains("u[0].y"));
    CHECK(names.contains("u[1].y"));
    CHECK(names.contains("u[2].y"));
}

// An ascending range (`[0:2]`, left < right) still names elements by their
// declared source index, not canonical position — the array's declared
// numbering direction must not leak an off-by-reversal into element names.
TEST_CASE("ascending instance array keeps declared indices in element names") {
    const LowerResult r = lower_text(R"(
        module inv(input a, output y);
            assign y = ~a;
        endmodule
        module m;
            wire [2:0] g_in;
            wire [2:0] o;
            inv u[0:2](.a(g_in), .y(o));
        endmodule
    )", nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());

    const std::set<std::string> names = signal_names(*r.module);
    CHECK(names.contains("u[0].a"));
    CHECK(names.contains("u[1].a"));
    CHECK(names.contains("u[2].a"));
}

// A non-zero-based range (`[5:2]`) must keep the user's declared bounds in
// the flattened names, not renumber from 0.
TEST_CASE("non-zero-based instance array range keeps declared bounds in names") {
    const LowerResult r = lower_text(R"(
        module inv(input a, output y);
            assign y = ~a;
        endmodule
        module m;
            wire [3:0] g_in;
            wire [3:0] o;
            inv u[5:2](.a(g_in), .y(o));
        endmodule
    )", nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());

    const std::set<std::string> names = signal_names(*r.module);
    CHECK(names.contains("u[5].a"));
    CHECK(names.contains("u[4].a"));
    CHECK(names.contains("u[3].a"));
    CHECK(names.contains("u[2].a"));
    CHECK_FALSE(names.contains("u[0].a"));
    CHECK_FALSE(names.contains("u[1].a"));
}

// Multidimensional instance arrays (`foo u [1:0][1:0] (...)`) nest one nested
// InstanceArraySymbol per extra dimension in slang; each leaf still flattens
// to a unique path carrying every dimension's declared index.
TEST_CASE("multidimensional instance array flattens each leaf with all indices") {
    const LowerResult r = lower_text(R"(
        module inv(input a, output y);
            assign y = ~a;
        endmodule
        module m;
            wire g_in;
            inv u[1:0][1:0](.a(g_in));
        endmodule
    )", nullptr, ir::SystemAccess::Off, false, /*as_written=*/true);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());

    const std::set<std::string> names = signal_names(*r.module);
    CHECK(names.contains("u[0][0].a"));
    CHECK(names.contains("u[0][1].a"));
    CHECK(names.contains("u[1][0].a"));
    CHECK(names.contains("u[1][1].a"));
}

// A non-lvalue aggregate actual (a `'{...}` pattern, or a struct-returning
// function call) bound to a whole-struct / whole-array INPUT port used to be
// refused outright ("aggregate/array port connection must be a variable"):
// wire_ports required an lvalue-shaped source to copy from directly. Fixed by
// staging a non-lvalue source into a fresh canonical temp first
// (agg_input_actual), the same machinery an aggregate function-call argument
// already uses -- LRM 23.3.3 makes a port connection a continuous copy
// exactly like a value-typed call argument, so the same staging applies. An
// lvalue-shaped actual (the common case) still passes straight through with
// no extra copy.
TEST_CASE("non-lvalue aggregate actual bound to an input port") {
    SUBCASE("a '{...} struct literal") {
        constexpr std::string_view src = R"(
            typedef struct { int a; int b; } struct_t;
            module child(input struct_t s, output int sum);
                assign sum = s.a + s.b;
            endmodule
            module m;
                int r;
                child c(.s('{1, 2}), .sum(r));
                initial begin
                    #1; $display("sum=%0d", r);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "sum=3\n");
    }
    SUBCASE("a '{...} unpacked-array literal") {
        constexpr std::string_view src = R"(
            module child(input logic [7:0] wv [0:1], output logic [7:0] rv [0:1]);
                assign rv[0] = wv[0] + 8'd1;
                assign rv[1] = wv[1] + 8'd2;
            endmodule
            module m;
                logic [7:0] rv[0:1];
                child c(.wv('{8'h10, 8'h20}), .rv(rv));
                initial begin
                    #1; $display("rv0=%h rv1=%h", rv[0], rv[1]);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "rv0=11 rv1=22\n");
    }
    SUBCASE("a struct-returning function call") {
        constexpr std::string_view src = R"(
            typedef struct { int a; int b; } struct_t;
            function struct_t make(int x, int y);
                make.a = x; make.b = y;
            endfunction
            module child(input struct_t s, output int sum);
                assign sum = s.a + s.b;
            endmodule
            module m;
                int r;
                child c(.s(make(3, 4)), .sum(r));
                initial begin
                    #1; $display("sum=%0d", r);
                end
            endmodule
        )";
        CHECK(run_capture(src) == "sum=7\n");
    }
}

// LRM 23.3.3.5: each instance takes a part-select of a packed connection, the
// right-hand indices taking the rightmost one and the rightmost dimension
// varying first. The dimensions differ in size and direction.
TEST_CASE("a packed connection is split over a multidimensional instance array") {
    CHECK(run_capture(R"(
        module copy(input logic [7:0] d, output logic [7:0] q);
            assign q = d;
        endmodule
        module top;
            logic [95:0] d = 96'hbbaa99887766554433221100;
            wire  [95:0] q;
            logic [5:0]  in = 6'b001011;
            wire  [5:0]  y;
            copy u[1:0][0:2][2:1](d, q);
            not n[0:2][1:0](y, in);
            initial #1 begin
                $display("%h%h%h%h%h%h", u[1][0][2].d, u[1][0][1].d, u[1][1][2].d, u[1][1][1].d,
                         u[1][2][2].d, u[1][2][1].d);
                $display("%h%h%h%h%h%h", u[0][0][2].d, u[0][0][1].d, u[0][1][2].d, u[0][1][1].d,
                         u[0][2][2].d, u[0][2][1].d);
                $display("%h %b", q, y);
            end
        endmodule
    )") == "bbaa99887766\n554433221100\nbbaa99887766554433221100 110100\n");
}

// LRM 23.3.3.5 and 28.3.6 go by bit length, so every integral type is split, not
// only a packed array.
TEST_CASE("a connection of any integral type is split over an instance array") {
    CHECK(run_capture(R"(
        module copy8(input logic [7:0] d, output logic [7:0] q);
            assign q = d;
        endmodule
        typedef struct packed { logic [15:0] a, b; } pair_t;
        typedef union packed { int i; pair_t p; } word_t;
        typedef enum logic [15:0] { E = 16'h99aa } e_t;
        module top;
            int        i = 32'h11223344;
            integer    g = 32'h55667788;
            pair_t     s = 32'h01020304;
            word_t     u = 32'h05060708;
            e_t        e = E;
            byte       b = 8'hbc;
            time       t = 64'h0123456789abcdef;
            pair_t [1:0] sa = 64'hfedcba9876543210;
            int        ia [2] = '{32'ha1a2a3a4, 32'hb1b2b3b4};
            int        oi;
            pair_t     os;
            logic [7:0] y;
            copy8 ci[3:0](i, oi);
            copy8 cg[3:0](g, os);
            copy8 cs[1:0][0:1](s);
            copy8 cu[3:0](u);
            copy8 ce[1:0](e);
            copy8 ct[7:0](t);
            copy8 ca[7:0](sa);
            copy8 cia[1:0][3:0](ia);
            not n[7:0](y, b);
            initial #1 begin
                $display("%h%h%h%h %h %h", ci[3].d, ci[2].d, ci[1].d, ci[0].d, oi, os);
                $display("%h%h%h%h %h%h%h%h", cg[3].d, cg[2].d, cg[1].d, cg[0].d,
                         cs[1][0].d, cs[1][1].d, cs[0][0].d, cs[0][1].d);
                $display("%h%h%h%h %h%h %h", cu[3].d, cu[2].d, cu[1].d, cu[0].d, ce[1].d, ce[0].d, y);
                $display("%h%h%h%h%h%h%h%h", ct[7].d, ct[6].d, ct[5].d, ct[4].d,
                         ct[3].d, ct[2].d, ct[1].d, ct[0].d);
                $display("%h%h%h%h%h%h%h%h", ca[7].d, ca[6].d, ca[5].d, ca[4].d,
                         ca[3].d, ca[2].d, ca[1].d, ca[0].d);
                $display("%h%h %h%h", cia[1][3].d, cia[1][0].d, cia[0][3].d, cia[0][0].d);
            end
        endmodule
    )") == "11223344 11223344 55667788\n55667788 01020304\n05060708 99aa 43\n"
            "0123456789abcdef\nfedcba9876543210\na1a4 b1b4\n");
}
