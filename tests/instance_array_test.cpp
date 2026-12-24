#include <doctest/doctest.h>

#include <cstdio>
#include <set>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module and capture everything it writes to stdout.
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

// A whole-array copy between two same-typed arrays whose z-elided slot layouts
// differ only in the z word's presence: the dest is may-z (assigned z elsewhere),
// this source is proven never-z. memcpy strides differ, so the copy is
// element-wise (mm word + a zero-filled dest z). `d = s` copies s wholesale, so
// the prior z in d[0] is overwritten (hand-verified; iverilog / 2-state verilator
// do not cleanly run a z-bearing whole-array copy).
TEST_CASE("whole-array copy between a may-z and a never-z array") {
    constexpr std::string_view src = R"(
        module m;
            logic [15:0] d [0:2];
            logic [15:0] s [0:2];
            initial begin
                s[0]=16'h1111; s[1]=16'h2222; s[2]=16'h3333;
                d[0]=16'hzzzz;
                d = s;
                #1 $display("%h %h %h", d[0], d[1], d[2]);
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1111 2222 3333\n");
}
