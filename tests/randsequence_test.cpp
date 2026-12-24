#include <doctest/doctest.h>

#include <algorithm>

#include <cstdio>
#include <format>
#include <string>
#include <string_view>

#include "Lower.h"
#include "PosixIo.h"
#include "ir/Jit.h"

using namespace clotho;

namespace {

// JIT-run a module and capture stdout (mirrors randcase_test.cpp).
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

// Confirm lowering fails loudly for an unsupported construct.
std::string lower_error(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_FALSE(r.ok);
    return r.diagnostic_text();
}

} // namespace

// LRM 18.17.7 Example 2: `repeat(5) C` declares a SCALAR `int C`, so every
// iteration writes the one slot and the readable value is the last; and only one
// arm of an if-else writes its element, the other keeping its default (18.17.7
// calls a slot for a production that was not generated "undefined").
TEST_CASE("randsequence result slots follow syntactic appearance (LRM 18.17.7)") {
    constexpr std::string_view src = R"(
        module m;
            int cnt; bit cond;
            initial begin
                for (int k = 0; k < 2; k++) begin
                    cond = k[0];
                    randsequence( A )
                        void A  : A1 A2 ;
                        void A1 : { cnt = 1; } repeat(5) C
                                  { $display("c=%0d", C); } ;
                        void A2 : if (cond) D(5) else D(20)
                                  { $display("d1=%0d d2=%0d", D[1], D[2]); } ;
                        int C   : { cnt = cnt + 1; return cnt; } ;
                        int D (int prm) : { return prm; } ;
                    endsequence
                end
                $finish;
            end
        endmodule
    )";
    // `{ cnt = 1; }` reruns each activation, so both give c=6: the scalar slot holds
    // the fifth (last) iteration's value, not five separate ones.
    CHECK(run_capture(src) == "c=6\nd1=0 d2=20\nc=6\nd1=5 d2=0\n");
}

// A rule weight wider than 32 bits takes the same stitched draw as randcase's
// (LRM 18.16, whose weight rules 18.17.1 shares). The weights 3 << 40 and 1 << 40
// have no bit below bit 40, so a weight or draw truncated to 32 bits would take
// neither rule; an omitted weight is the 32-bit literal 1 and folds into the
// 64-bit sum without shifting it measurably. Oracle: 18.17.1's weight rule;
// iverilog 13 has no randsequence.
TEST_CASE("randsequence rule weights wider than 32 bits (LRM 18.17.1)") {
    constexpr std::string_view src = R"(
        module m;
            longint unsigned w;
            int a, d;
            initial begin
                w = 64'd1 << 40;
                for (int i = 0; i < 4000; i++) begin
                    randsequence( first )
                        first : add := (3 * w) | dec := w ;
                        add : { a++; };
                        dec : { d++; };
                    endsequence
                end
                $display("%0d %0d", a + d, a > 2800 && a < 3200);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "4000 1\n");
}

// The pick takes one draw from a sum of at most 32 bits, as before, and none for a
// zero sum of any width (docs/design/randsequence.md section 12). Draw counts are
// read off the process stream: a draw taken after $urandom(seed) leaves the next
// value fixed, so equal values mean equal counts.
TEST_CASE("randsequence rule pick draws once, and not at all for a zero wide sum") {
    constexpr std::string_view src = R"(
        module m;
            longint unsigned z;
            int a, r0, r1, r2, r3, r4, t;
            initial begin
                z  = 0;
                r0 = $urandom(5);
                r1 = $urandom;
                r0 = $urandom(5);
                randsequence( first )
                    first : one := 3 | two := 5 ;
                    one : { a = 1; };
                    two : { a = 2; };
                endsequence
                r2 = $urandom;
                r0 = $urandom(5);
                t  = $urandom_range(7, 0);
                r3 = $urandom;
                r0 = $urandom(5);
                randsequence( first )
                    first : one := z | two := z ;
                    one : { a = 8; };
                    two : { a = 9; };
                endsequence
                r4 = $urandom;
                // `a` still holds the first pick: the zero-sum sequence ran no rule.
                $display("%0d %0d %0d", r2 == r3, a == (t < 3 ? 1 : 2), r1 == r4);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "1 1 1\n");
}

// LRM 18.17.7 over 18.17.5: an interleaved production's rule holds its implicit
// result variables from the unit that writes one to the unit that reads it, with
// the other sequence's units in between. They live in the driver's frame and reach
// `step` by reference, since `step` is entered once per unit.
TEST_CASE("randsequence rand join operands may pass values within their own rules") {
    constexpr std::string_view src = R"(
        module m;
            string s;
            initial begin
                randsequence( T )
                    T : rand join (1.0) P Q ;
                    P : V V { s = {s, $sformatf("P%0d%0d ", V[1], V[2])}; } ;
                    Q : W { s = {s, $sformatf("Q%0d ", W)}; } ;
                    int V : { return 3; } ;
                    int W : { return 9; } ;
                endsequence
                $display("%s", s);
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "P33 Q9 \n");
}

// LRM 18.17.7 puts no restriction on a production's return type. A container result
// reaches its rule variable through the same whole-container deep copy an ordinary
// assignment applies.
TEST_CASE("randsequence productions may return containers (LRM 18.17.7)") {
    constexpr std::string_view src = R"(
        module m;
            typedef int q_t[$];
            typedef int d_t[];
            typedef int a_t[string];
            int n;
            initial begin
                randsequence( T )
                    void T : P D A { $display("%p %p %p", P, D, A); } ;
                    q_t P : { q_t z = {1, 2, 3}; return z; } ;
                    d_t D : { d_t z = new[2]; z[0] = 7; z[1] = 8; return z; } ;
                    a_t A : { a_t z; z["k"] = 9; return z; } ;
                endsequence
                randsequence( U )
                    void U : Q Q { $display("%p %p", Q[1], Q[2]); } ;
                    q_t Q : { q_t z; n++; z = {n, n * 10}; return z; } ;
                endsequence
                $finish;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "'{1, 2, 3} '{7, 8} '{\"k\":9}\n'{1, 10} '{2, 20}\n");
}

// The one interleaving shape that is deferred rather than built: an operand's own
// state would be an inner interleaving cursor chosen at its own plan time, not a
// fixed set of variables the driver can hoist. LRM 18.17.5 interleaves "to depth of
// 1", which does not describe nesting.
TEST_CASE("a nested randsequence rand join operand is refused by name") {
    CHECK(lower_error("module m; initial begin randsequence(T)\n"
                      " T : rand join P Q ; P : rand join R S ; Q : {} ; R : {} ; S : {} ;\n"
                      "endsequence end endmodule")
            .find("operand that is itself a rand join") != std::string::npos);
}

// A randsequence and its code blocks are anonymous scopes (LRM 18.17), so %m in a
// production names the scope the randsequence sits in. The productions are
// synthesized tasks, whose names once leaked as `top.randseq.first`. Neither
// Icarus Verilog 13 (no randsequence) nor Verilator 5.050 (`top.__Vrs0_first`)
// is an oracle here.
TEST_CASE("%m in a production code block names the enclosing scope") {
    CHECK(run_capture(R"(
        module top;
          initial begin : blk
            randsequence (main)
              main : first second;
              first : { $display("first %m"); };
              second : { $display("second %m"); };
            endsequence
          end
        endmodule
    )") == "first top.blk\nsecond top.blk\n");
}

TEST_CASE("rand join: a slice of a fixed array for a queue output is rejected") {
    const LowerResult r = lower_text(R"(
module t;
  typedef int iq[$];
  int fa[5], i = 1;
  initial randsequence(main)
    main : rand join a(fa[i+:2]) b;
    a(output iq o) : { o = '{7, 8}; };
    b : { i = 2; };
  endsequence
endmodule
)");
    CHECK_FALSE(r.ok);
    CHECK(r.diagnostic_text().find("a fixed-size array to an output or inout dynamic array or queue formal") !=
          std::string::npos);
}

// A production's code is part of the body that holds the randsequence, and may do no more than it.
TEST_CASE("a production passes no time where the body around it may not (13.4, 9.2.2.2.2, 9.2.3)") {
    for (const char* const body : {
           "function void f(); randsequence(m) m : { #1; }; endsequence endfunction initial f();",
           "function void f(); randsequence(m) m : { wait fork; }; endsequence endfunction initial f();",
           "function void f(); randsequence(m) m : { fork ; join }; endsequence endfunction initial f();",
           "function void f(); randsequence(m) m : { s.get(); }; endsequence endfunction initial f();",
           "function void f(); randsequence(m) m : { randsequence(n) n : { @e; }; endsequence }; "
           "endsequence endfunction initial f();",
           "always_comb randsequence(m) m : { #1; }; endsequence",
           "final randsequence(m) m : { #1; }; endsequence",
         }) {
        const LowerResult r = lower_text(std::format("module top; semaphore s = new(1); event e; {} endmodule", body));
        INFO(body);
        CHECK_FALSE(r.ok);
        CHECK(std::ranges::any_of(r.diagnostics, [](const Diagnostic& d) {
            return d.severity == Severity::Error && d.reason == ErrorReason::Illegal;
        }));
    }
}

// A fork-join_none block may hold anything, also inside a function (13.4.4).
TEST_CASE("a production passes time where the body around it may") {
    const LowerResult r = lower_text(R"(
        module top;
            function void f();
                randsequence(m) m : { fork #1; join_none }; endsequence
            endfunction
            initial begin
                f();
                randsequence(m) m : { #1; }; endsequence
            end
        endmodule
    )");
    CHECK_MESSAGE(r.ok, r.diagnostic_text());
}

// An always_ff counts the event controls of its productions with its own (9.2.2.4).
TEST_CASE("a randsequence in an always_ff has the procedure's one event control") {
    const LowerResult legal = lower_text(R"(
        module top;
            bit clk;
            int x;
            always_ff @(posedge clk) randsequence(m) m : { x <= x + 1; }; endsequence
        endmodule
    )");
    CHECK_MESSAGE(legal.ok, legal.diagnostic_text());

    const LowerResult second = lower_text(R"(
        module top;
            bit clk, other;
            always_ff @(posedge clk) randsequence(m) m : { @(posedge other); }; endsequence
        endmodule
    )");
    CHECK_FALSE(second.ok);
}

// Refused until an assertion in procedural code follows the control flow that reaches it.
TEST_CASE("a concurrent assertion in a production is rejected") {
    const LowerResult r = lower_text(R"(
        module top;
            bit clk;
            always @(posedge clk) randsequence(m) m : { assert property (0); }; endsequence
        endmodule
    )");
    CHECK_FALSE(r.ok);
}

// A fork around the randsequence is outside the scope of a production's formals (9.3.2).
TEST_CASE("a production uses its own ref formal inside a fork around the randsequence") {
    constexpr std::string_view src = R"(
        module m;
            int x = 7;
            initial begin
                fork
                    randsequence(s) s : p(x); p(ref int a) : { $display("%0d", a); }; endsequence
                join_none
                #1;
            end
        endmodule
    )";
    CHECK(run_capture(src) == "7\n");
}
