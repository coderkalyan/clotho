#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Capture.h"
#include "Lower.h"
#include "Subprocess.h"

using namespace clotho;
using test::check_rejected;
using test::run_capture;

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

TEST_CASE("$cast to an enum checks the source value before converting it (LRM 6.24.2)") {
    // Oracle: LRM-derived. A value is valid when it lies within the enumeration values, in its own
    // type: 5, the x bits, and 257 (a wider source whose low bits are a member) are not, while 1
    // and 1.0 are the member B. A failed function-form $cast answers 0 and leaves the destination.
    CHECK(run_capture(R"(
        module m;
            typedef enum bit [1:0] {A, B} two_t;
            two_t e; int ok;
            initial begin
                e = A; ok = $cast(e, 5); $display("5: %0d %0d", ok, e);
                e = A; ok = $cast(e, 1'bx); $display("1'bx: %0d %0d", ok, e);
                e = A; ok = $cast(e, 2'bx1); $display("2'bx1: %0d %0d", ok, e);
                e = A; ok = $cast(e, 16'd257); $display("257: %0d %0d", ok, e);
                e = A; ok = $cast(e, 8'd1); $display("1: %0d %0d", ok, e);
                e = A; ok = $cast(e, 1.0); $display("1.0: %0d %0d", ok, e);
                e = A; ok = $cast(e, 1.5); $display("1.5: %0d %0d", ok, e);
            end
        endmodule
    )") == "5: 0 0\n"
           "1'bx: 0 0\n"
           "2'bx1: 0 0\n"
           "257: 0 0\n"
           "1: 1 1\n"
           "1.0: 1 1\n"
           "1.5: 0 0\n");
}

TEST_CASE("$cast to an enum: the source sign and domain, a member gap, and another enum type") {
    // Oracle: LRM-derived. The signed member -2 holds bits 10, so an int -2 is that member and
    // -1 is not. A 4-state base rejects a z bit, and a 2-state base rejects an x bit. A gap
    // in the values is not a member, so 2 is one and 9'd10 (which narrows to 2 in 3 bits) is not.
    CHECK(run_capture(R"(
        module m;
            typedef enum logic [1:0] {LA, LB} four_t;
            typedef enum bit signed [1:0] {NA = -2, NB = 1} sgn_t;
            typedef enum bit [2:0] {G0 = 0, G2 = 2, G4 = 4} gap_t;
            typedef enum bit [1:0] {X0, X1} other_t;
            typedef enum bit [1:0] {A, B} two_t;
            four_t f; sgn_t sg; gap_t g; other_t o; two_t e; int ok, si;
            initial begin
                f = LA; ok = $cast(f, 2'b1z); $display("z: %0d %0d", ok, f);
                f = LA; ok = $cast(f, 2'b01); $display("LB: %0d %0d", ok, f);
                sg = NA; si = -1; ok = $cast(sg, si); $display("-1: %0d %0d", ok, sg);
                sg = NB; si = -2; ok = $cast(sg, si); $display("-2: %0d %0d", ok, sg);
                g = G0; ok = $cast(g, 2); $display("gap 2: %0d %0d", ok, g);
                g = G0; ok = $cast(g, 9'd10); $display("gap 10: %0d %0d", ok, g);
                o = X1; ok = $cast(e, o); $display("other: %0d %0d", ok, e);
            end
        endmodule
    )") == "z: 0 0\n"
           "LB: 1 1\n"
           "-1: 0 -2\n"
           "-2: 1 -2\n"
           "gap 2: 1 2\n"
           "gap 10: 0 0\n"
           "other: 1 1\n");
}

TEST_CASE("$cast to an enum: array element, queue element, class property and packed struct part") {
    // Oracle: LRM-derived. A failed cast leaves its destination as it was; a valid one stores
    // the member.
    CHECK(run_capture(R"(
        module m;
            typedef enum bit [1:0] {A, B} two_t;
            typedef struct packed { logic [1:0] pad; two_t t; } ws_t;
            class C; two_t p; endclass
            two_t arr [2];
            two_t q [$];
            ws_t s;
            C c;
            int ok;
            initial begin
                arr[0] = A; arr[1] = B;
                ok = $cast(arr[1], 5); $display("arr: %0d %0d %0d", ok, arr[0], arr[1]);
                ok = $cast(arr[0], 1); $display("arr 1: %0d %0d", ok, arr[0]);
                q.push_back(A); q.push_back(B);
                ok = $cast(q[0], 2'b11); $display("queue: %0d %0d", ok, q[0]);
                ok = $cast(q[1], 1); $display("queue 1: %0d %0d", ok, q[1]);
                c = new; c.p = A;
                ok = $cast(c.p, 2); $display("class: %0d %0d", ok, c.p);
                ok = $cast(c.p, 1); $display("class 1: %0d %0d", ok, c.p);
                s = '0;
                ok = $cast(s.t, 3); $display("part: %0d %0d", ok, s.t);
                ok = $cast(s.t, 1); $display("part 1: %0d %0d", ok, s.t);
            end
        endmodule
    )") == "arr: 0 0 1\n"
           "arr 1: 1 1\n"
           "queue: 0 0\n"
           "queue 1: 1 1\n"
           "class: 0 0\n"
           "class 1: 1 1\n"
           "part: 0 0\n"
           "part 1: 1 1\n");
}

TEST_CASE("$cast task form to an enum with a source outside the values is a run-time error") {
    // Oracle: LRM-derived (6.24.2: "a run-time error occurs, and the destination variable is
    // left unchanged").
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            typedef enum bit [1:0] {A, B} two_t;
            two_t e;
            initial begin
                e = B;
                $display("before %0d", e);
                $cast(e, 5);
                $display("after");
            end
        endmodule
    )");

    CHECK(run.out == "before 1\n");
    CHECK(test::design_exit_code(run) != 0);
    CHECK(run.err.find("$cast: the source is not assignment compatible with the destination") != std::string::npos);
}

TEST_CASE("void'($cast(...)) is the function form: a failed cast answers 0 and reports nothing") {
    // Oracle: LRM-derived. 13.4.1 lets a call's value be discarded by a cast to void, and 6.24.2
    // says a function-form $cast "will never issue a run-time or compile-time error".
    const test::DesignRun run = test::run_design_captured(R"(
        module m;
            typedef enum {red, green} color_t;
            color_t c = green;
            initial begin
                void'($cast(c, 10));
                $display("%0d", c);
                void'($cast(c, 0));
                $display("%0d", c);
            end
        endmodule
    )");

    CHECK(run.out == "1\n0\n");
    CHECK(test::design_exit_code(run) == 0);
    CHECK(run.err.find("FATAL") == std::string::npos);
}

// LRM 6.19.5.3, 6.19.5.4: enum next() and prev() name their formal argument N, so
// callers may pass it by name; unknown or extra named arguments remain errors.
TEST_CASE("enum next() and prev() accept named argument N and reject wrong names") {
    CHECK(run_capture(R"(
        module m;
            typedef enum {A, B, C, D} e_t;
            localparam e_t P = B.next(.N(2));
            e_t v;
            initial begin
                v = B;
                $display("%0d %0d %0d", v.next(.N(2)), v.prev(.N(2)), P);
            end
        endmodule
    )") == "3 3 3\n");

    const test::DesignRun wrong_name = test::run_design_captured(R"(
        module m;
            typedef enum {A, B} e_t;
            e_t v = A;
            initial $display("%0d", v.next(.M(1)));
        endmodule
    )");
    CHECK(test::design_exit_code(wrong_name) != 0);
    CHECK(wrong_name.err.find("does not exist") != std::string::npos);

    const test::DesignRun extra_arg = test::run_design_captured(R"(
        module m;
            typedef enum {A, B} e_t;
            e_t v = A;
            initial $display("%0d", v.next(.N(1), .N(2)));
        endmodule
    )");
    CHECK(test::design_exit_code(extra_arg) != 0);
    CHECK(extra_arg.err.find("named argument not allowed") != std::string::npos);
}
