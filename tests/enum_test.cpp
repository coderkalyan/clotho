#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

#include <cstdio>

using namespace clotho;

namespace {

// Run a design and capture its stdout (see two_state_test.cpp for the same
// redirect dance).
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

// Assert `source` is rejected with a diagnostic containing `needle`.
void check_rejected(std::string_view source, std::string_view needle) {
    const LowerResult r = lower_text(source);
    CHECK_FALSE(r.ok);
    CHECK_MESSAGE(r.diagnostic_text().find(needle) != std::string::npos, r.diagnostic_text());
}

} // namespace

// next(N)/prev(N) (LRM 6.19.5) walk declaration order with wrap; N is an
// optional constant step (default 1); a non-member receiver yields X. All
// values verified vs iverilog.
TEST_CASE("enum next / prev with wrap, step, and non-member") {
    const std::string out = run_capture(R"(
        module m;
          typedef enum logic [2:0] {A=1, B=3, C=6} e_t;
          e_t x;
          initial begin
            x = A; $display("%0d %0d", x.next(), x.prev());
            x = C; $display("%0d %0d", x.next(), x.prev());
            x = B; $display("%0d %0d", x.next(2), x.prev(2));
            x = A; $display("%0d %0d", x.next(0), x.next(4));
            x = e_t'(3'd2); $display("%0d", x.next());
          end
        endmodule
    )");
    CHECK(out == "3 6\n1 3\n1 6\n1 3\nx\n");
}

// -- Unsupported enum constructs fail loudly (never silently accepted) --

// Enum methods (.name/.next/.prev/.first/.last/.num, LRM 6.19.2-6.19.5) are not
// implemented; each must reject rather than silently mis-lower. slang models
// them as system subroutines, so they hit the unsupported-system-function guard.
// name() on a base type wider than 64 bits: the member table stores each value
// as its must-plane bytes and the runtime byte-compares, so any width works.
// Cross-checked against Icarus Verilog (A/B/C match, a non-member yields "").
TEST_CASE("enum name with a base type wider than 64 bits") {
    const std::string out = run_capture(R"(
        module m;
          typedef enum logic [95:0] {
            A = 96'hDEADBEEFCAFEBABE01234567,
            B = 96'h0000000000000000000000FF,
            C = 96'hFFFFFFFFFFFFFFFFFFFFFFFF
          } e_t;
          e_t e;
          initial begin
            e = A; $display("[%s]", e.name());
            e = B; $display("[%s]", e.name());
            e = C; $display("[%s]", e.name());
            e = e_t'(96'h123); $display("[%s]", e.name());
          end
        endmodule
    )");
    CHECK(out == "[A]\n[B]\n[C]\n[]\n");
}

// next(N) / prev(N) with a step known only at run time (LRM 6.19.5.3, 6.19.5.4): the
// Nth member after / before the current one, wrapping; N is an `int unsigned`, so it
// may exceed the member count, and a receiver that is no member gets the enum's
// default initial value (Table 6-7: 0 for a 2-state base, x for a 4-state one).
// Expected values from iverilog 13, which agrees on every line.
TEST_CASE("enum next / prev with a run-time step") {
    const std::string out = run_capture(R"(
        module m;
          typedef enum {A, B, C, D, E} e_t;
          typedef enum logic [2:0] {P=1, Q=3, R=6} f_t;
          e_t e, g, h;
          f_t f, k;
          int unsigned n;
          int j;
          initial begin
            e = B;
            for (n = 0; n < 7; n++) begin
              g = e.next(n); h = e.prev(n);
              $display("%0d %s %s", n, g.name(), h.name());
            end
            n = 32'hFFFFFFFF; g = e.next(n); h = e.prev(n); $display("max %s %s", g.name(), h.name());
            n = 32'hFFFFFFFE; g = e.next(n); h = e.prev(n); $display("max-1 %s %s", g.name(), h.name());
            j = 3; g = e.next(j + 1); h = e.prev(j - 1); $display("expr %s %s", g.name(), h.name());
            e = e_t'(7); n = 2; g = e.next(n); h = e.prev(n); $display("nonmember %0d %0d", g, h);
            f = Q; n = 2; k = f.next(n); $display("f next2 %0d", k);
            n = 1; k = f.prev(n); $display("f prev1 %0d", k);
            f = f_t'(3'd2); n = 1; k = f.next(n); $display("f nonmember %b", k);
          end
        endmodule
    )");
    CHECK(out ==
          "0 B B\n1 C A\n2 D E\n3 E D\n4 A C\n5 B B\n6 C A\n"
          "max B B\nmax-1 A C\nexpr A E\nnonmember 0 0\nf next2 1\nf prev1 1\nf nonmember xxx\n");
}

// A `chandle` carries no type identity -- it is an opaque pointer from foreign
// code -- so there is nothing to check a cast to one against. Loud, not silently
// mis-lowered (PRINCIPLES.md).
TEST_CASE("$cast: chandle destination rejected") {
    check_rejected(R"(
        module m;
          chandle c;
          initial begin int i; i = $cast(c, 0); end
        endmodule
    )",
                   "chandle is not supported");
}
