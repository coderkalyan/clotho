#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Lower.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

// Event controls over an expression: `@(posedge v[0])`, `@(m[i])`, `@(s.x)`,
// `@(a | b)`, `@(edge v[3])`.
//
// LRM 9.4: the simulation event is "a change of value of an expression" (an
// implicit event), and 15.5.3 says an event expression "is only reevaluated on a
// change to an operand in the expression". So the expression is re-evaluated at
// every update of any operand, at the moment of that update. An event occurs
// when that re-evaluation changes the result: any change for a non-edge
// control, Table 9-2 on the result's LSB for an edge control (9.4.2).
//
// Each update is performed in the order it was created (4.6 b), 10.4.2):
//  - a blocking assignment updates at once;
//  - a plain NBA updates when it executes in the NBA region;
//  - a timed NBA (`<= #d`, `<= @e`) updates when its delay expires or its event
//    occurs (9.4.5, 15.5.1).
// Updates of DIFFERENT variables are performed in that order as well. So with
// a=1, b=0 `a <= 0; b <= 1;` takes `a | b` through 1 -> 0 -> 1 (an event), while
// `b <= 1; a <= 0;` takes it through 1 -> 1 -> 1 (no event).
//
// Conventions used by every design below:
//  - A waiter is a counter like `always @(posedge v[0]) n++;`. A woken process
//    is not waiting until it resumes, so it counts at most once per pass of
//    updates, but it counts if ANY single re-evaluation in the pass matched.
//    Two different processes each wake on their own matching update.
//  - Blocking writes inside one process do not let the woken counters run
//    between them. NBAs are performed in the NBA region, and the Active region
//    (where the woken counters run) is drained before it, so a counter woken by
//    a blocking write has already counted and re-armed when the NBAs land.
//  - Starting values come from declaration initializers (10.5), so no waiter
//    sees them. A synthesized expression value may still settle at time 0, so
//    every counter is reset at #1 and stimulus starts at t >= 2. No time-0
//    race, and no 4.7 race between stimulus and waiters.
//  - The reports are `$display` calls placed at later times than the stimulus
//    they report on.
//  - iverilog 13 evaluates expression waits once per pass (or loses a blocking
//    glitch altogether), so it disagrees with the LRM on several cases below.
//    Each comment says where. The LRM value is what is checked.

namespace {

// JIT-run a design that ends via $finish and return its stdout (as in
// nba_update_order_test.cpp). Lowering here as well is what reports a broken
// source.
std::string run_capture_finish(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    return test::run_design_subprocess(source);
}

} // namespace

// -- Controls: these hold with or without the fix -----------------------------

// LRM 9.4, 9.4.2, 15.5.3. Single updates, one per time step, so there is one
// evaluation per pass. Each operand form is written once at t=2 and back at
// t=3. v[0] 0->1 is a posedge, then 1->0 is not. mm[2] changes both times, and
// `a | b` goes 1 -> 0 (a cleared) then 0 -> 1 (b set), a change both times.
// iverilog 13 agrees.
TEST_CASE("expression waits: single updates and separate time steps") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] v = 0;
            bit mm [0:3];
            logic a = 1, b = 0;
            int np = 0, nm = 0, nab = 0;
            always @(posedge v[0]) np++;
            always @(mm[2]) nm++;
            always @(a | b) nab++;
            initial begin
                #1 np = 0; nm = 0; nab = 0;
                #1 v[0] <= 1; mm[2] <= 1; a <= 0;
                #1 $display("[%0t] np=%0d nm=%0d nab=%0d", $time, np, nm, nab);
                v[0] <= 0; mm[2] <= 0; b <= 1;
                #1 $display("[%0t] np=%0d nm=%0d nab=%0d", $time, np, nm, nab);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[3] np=1 nm=1 nab=1\n[4] np=1 nm=2 nab=2\n");
}

// -- 1. Blocking writes to an operand -----------------------------------------

// LRM 9.4, 9.4.2 Table 9-2, 15.5.3. A blocking write updates at once, so
// `v[0] = 1; v[0] = 0;` in one process is a posedge and then a negedge of
// v[0]. The posedge waiter wakes on the first update and the negedge waiter on
// the second, one count each. The any-change waiter on v[3:2] sees nothing
// (np=1 nn=1 nc=0). Then `v[3:2] = 3; v[3:2] = 0;` changes v[3:2] and returns
// it: the waiter wakes on the first update and counts once (nc=1); v[0] is
// untouched. The last step writes bits whose values no waiter looks at
// (v[1] and v[7:4]): nothing changes. iverilog 13 prints np=0 nn=0 nc=0 on all
// three lines: it never sees the glitch.
TEST_CASE("blocking writes: a bit or part select glitched within one process") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] v = 0;
            int np = 0, nn = 0, nc = 0;
            always @(posedge v[0]) np++;
            always @(negedge v[0]) nn++;
            always @(v[3:2]) nc++;
            initial begin
                #1 np = 0; nn = 0; nc = 0;
                #1 v[0] = 1; v[0] = 0;
                #1 $display("[%0t] np=%0d nn=%0d nc=%0d v=%0d", $time, np, nn, nc, v);
                v[3:2] = 2'b11; v[3:2] = 2'b00;
                #1 $display("[%0t] np=%0d nn=%0d nc=%0d v=%0d", $time, np, nn, nc, v);
                v[1] = 1; v[1] = 0; v[7:4] = 4'hf; v[7:4] = 4'h0;
                #1 $display("[%0t] np=%0d nn=%0d nc=%0d v=%0d", $time, np, nn, nc, v);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[3] np=1 nn=1 nc=0 v=0\n"
                                     "[4] np=1 nn=1 nc=1 v=0\n"
                                     "[5] np=1 nn=1 nc=1 v=0\n");
}

// -- 2. NBAs on a bit-select operand ------------------------------------------

// LRM 4.6 b), 9.4.2 Table 9-2, 15.5.3. Waiters on bit selects of an 8-bit v:
// posedge/negedge/any-change of v[0] and `edge v[3]`. Each update of v
// re-evaluates the selects.
//  - `v[0] <= 1; v[0] <= 0;` v[0] 0->1->0: np, nn, nc each 1; v[3] untouched.
//  - `v <= 1; v <= 0;` the same through whole-variable writes: np=2 nn=2 nc=2.
//  - `v <= 8; v <= 0;` v[0] untouched. v[3] goes 0->1->0: `edge v[3]` counts
//    once (ne=1); the v[0] counters stay.
//  - `v <= 2; v <= 6; v <= 0;` bits 0 and 3 are 0 throughout: no event.
// iverilog 13 prints all zeros on all four lines.
TEST_CASE("NBAs: a bit-select waiter sees the intermediate value") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] v = 0;
            int np = 0, nn = 0, nc = 0, ne = 0;
            always @(posedge v[0]) np++;
            always @(negedge v[0]) nn++;
            always @(v[0]) nc++;
            always @(edge v[3]) ne++;
            initial begin
                #1 np = 0; nn = 0; nc = 0; ne = 0;
                #1 v[0] <= 1; v[0] <= 0;
                #1 $display("[%0t] np=%0d nn=%0d nc=%0d ne=%0d v=%0d", $time, np, nn, nc, ne, v);
                v <= 1; v <= 0;
                #1 $display("[%0t] np=%0d nn=%0d nc=%0d ne=%0d v=%0d", $time, np, nn, nc, ne, v);
                v <= 8; v <= 0;
                #1 $display("[%0t] np=%0d nn=%0d nc=%0d ne=%0d v=%0d", $time, np, nn, nc, ne, v);
                v <= 2; v <= 6; v <= 0;
                #1 $display("[%0t] np=%0d nn=%0d nc=%0d ne=%0d v=%0d", $time, np, nn, nc, ne, v);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[3] np=1 nn=1 nc=1 ne=0 v=0\n"
                                     "[4] np=2 nn=2 nc=2 ne=0 v=0\n"
                                     "[5] np=2 nn=2 nc=2 ne=1 v=0\n"
                                     "[6] np=2 nn=2 nc=2 ne=1 v=0\n");
}

// -- 3. Unpacked array element ------------------------------------------------

// LRM 4.6 b), 9.4.2, 15.5.3, 10.4.2 (the lvalue index is evaluated when the
// NBA executes). mm = '{0, 1, 0, 0}, i=2, j=0. Waiters: posedge mm[2], negedge
// mm[2], and any change of mm[j].
//  - `mm[2] <= 1; mm[2] <= 0;` constant index: np=1 nn=1; mm[0] is untouched.
//  - `mm[i] <= 1; mm[i] <= 0;` variable index (i=2): np=2 nn=2.
//  - `j <= 1; j <= 0;` the index operand moves: mm[j] is mm[0]=0 -> mm[1]=1 ->
//    mm[0]=0, so the expression changes (nj=1).
//  - `j = 1; j = 0;` the same with blocking writes: nj=2.
//  - `j <= 2; j <= 3; j <= 0; mm[1] <= 0; mm[1] <= 1;` mm[j] reads 0 (mm[2],
//    mm[3], mm[0]) at every step, and mm[1] changes while j=0: no event.
// iverilog 13 agrees.
TEST_CASE("unpacked array element waits: constant index, variable index, moving index") {
    constexpr std::string_view src = R"(
        module m;
            bit mm [0:3] = '{0, 1, 0, 0};
            int i = 2, j = 0;
            int np = 0, nn = 0, nj = 0;
            always @(posedge mm[2]) np++;
            always @(negedge mm[2]) nn++;
            always @(mm[j]) nj++;
            initial begin
                #1 np = 0; nn = 0; nj = 0;
                #1 mm[2] <= 1; mm[2] <= 0;
                #1 $display("[%0t] np=%0d nn=%0d nj=%0d", $time, np, nn, nj);
                mm[i] <= 1; mm[i] <= 0;
                #1 $display("[%0t] np=%0d nn=%0d nj=%0d", $time, np, nn, nj);
                j <= 1; j <= 0;
                #1 $display("[%0t] np=%0d nn=%0d nj=%0d", $time, np, nn, nj);
                j = 1; j = 0;
                #1 $display("[%0t] np=%0d nn=%0d nj=%0d", $time, np, nn, nj);
                j <= 2; j <= 3; j <= 0; mm[1] <= 0; mm[1] <= 1;
                #1 $display("[%0t] np=%0d nn=%0d nj=%0d", $time, np, nn, nj);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[3] np=1 nn=1 nj=0\n"
                                     "[4] np=2 nn=2 nj=0\n"
                                     "[5] np=2 nn=2 nj=1\n"
                                     "[6] np=2 nn=2 nj=2\n"
                                     "[7] np=2 nn=2 nj=2\n");
}

// -- 4. Unpacked struct member ------------------------------------------------

// LRM 4.6 b), 9.4.2, 15.5.3. Waiters on `@(s.x)` (any change) and
// `@(posedge s.x)`, with s an unpacked struct.
//  - `s.x <= 1; s.x <= 0;` nc=1 np=1.
//  - `s.x = 1; s.x = 0;` blocking: nc=2 np=2.
//  - `s.y` written (NBA then blocking) and returned: x is untouched, no event.
//  - `s.x <= 1` and `s.x <= 0` in separate time steps (a control): each is
//    one pass, so nc=4 (+2) and np=3 (+1).
// iverilog 13 rejects unpacked structs, so there is no cross-check.
TEST_CASE("unpacked struct member waits see intermediate values") {
    constexpr std::string_view src = R"(
        module m;
            typedef struct { bit x; bit [3:0] y; } st_t;
            st_t s;
            int nc = 0, np = 0;
            always @(s.x) nc++;
            always @(posedge s.x) np++;
            initial begin
                #1 nc = 0; np = 0;
                #1 s.x <= 1; s.x <= 0;
                #1 $display("[%0t] nc=%0d np=%0d x=%0d", $time, nc, np, s.x);
                s.x = 1; s.x = 0;
                #1 $display("[%0t] nc=%0d np=%0d x=%0d", $time, nc, np, s.x);
                s.y <= 5; s.y <= 0; s.y = 3; s.y = 0;
                #1 $display("[%0t] nc=%0d np=%0d x=%0d", $time, nc, np, s.x);
                s.x <= 1;
                #1 s.x <= 0;
                #1 $display("[%0t] nc=%0d np=%0d x=%0d", $time, nc, np, s.x);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[3] nc=1 np=1 x=0\n"
                                     "[4] nc=2 np=2 x=0\n"
                                     "[5] nc=2 np=2 x=0\n"
                                     "[7] nc=4 np=3 x=0\n");
}

// -- 5. Several operands: updates of different variables are ordered ----------

// LRM 4.6 b), 9.4, 15.5.3. `a | b` starts at 1 (a=1, b=0). Each NBA is an
// update, performed in the order created, and the expression is re-evaluated
// at each.
//  - `a <= 0; b <= 1;`: 1 -> (0|0 = 0) -> (0|1 = 1). An event (n=1).
//  - `a <= 1; b <= 0;` from a=0, b=1: 1 -> (1|1) -> (1|0): no event (n=1).
//  - `b <= 1; a <= 0;` from a=1, b=0: 1 -> (1|1) -> (0|1): no event (n=1).
// The net change over each pass is nothing, so every count comes from the
// intermediate value. iverilog 13 evaluates the wait once per pass and prints
// n=0 on all three lines.
TEST_CASE("multi-operand expression: NBA order decides whether the result glitches") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 1, b = 0;
            int n = 0;
            always @(a | b) n++;
            initial begin
                #1 n = 0;
                #1 a <= 0; b <= 1;
                #1 $display("[%0t] n=%0d a=%b b=%b", $time, n, a, b);
                a <= 1; b <= 0;
                #1 $display("[%0t] n=%0d a=%b b=%b", $time, n, a, b);
                b <= 1; a <= 0;
                #1 $display("[%0t] n=%0d a=%b b=%b", $time, n, a, b);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[3] n=1 a=0 b=1\n[4] n=1 a=1 b=0\n[5] n=1 a=0 b=1\n");
}

// LRM 4.5, 4.6 b), 9.4, 15.5.3. One blocking and one NBA write per step. The
// blocking write updates at once in the Active region. The woken counter runs
// and re-arms there too, before the NBA region performs the other update. So
// each update is its own pass, and the result is deterministic.
//  - `a <= 0; b = 1;` from a=1, b=0: b=1 gives 1|1 (no change), then the NBA
//    gives 0|1 (no change). n=0.
//  - `a <= 1; b = 0;` from a=0, b=1: b=0 gives 0|0 (change), the counter
//    counts, then the NBA gives 1|0 (change). n=2.
//  - `b <= 1; a = 0;` from a=1, b=0: a=0 gives 0|0 (change), then the NBA
//    gives 0|1 (change). n=4.
// iverilog 13 agrees.
TEST_CASE("multi-operand expression: one blocking write and one NBA") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 1, b = 0;
            int n = 0;
            always @(a | b) n++;
            initial begin
                #1 n = 0;
                #1 a <= 0; b = 1;
                #1 $display("[%0t] n=%0d a=%b b=%b", $time, n, a, b);
                a <= 1; b = 0;
                #1 $display("[%0t] n=%0d a=%b b=%b", $time, n, a, b);
                b <= 1; a = 0;
                #1 $display("[%0t] n=%0d a=%b b=%b", $time, n, a, b);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[3] n=0 a=0 b=1\n[4] n=2 a=1 b=0\n[5] n=4 a=0 b=1\n");
}

// -- 6. An operand changes but the result does not -----------------------------

// LRM 9.4, 15.5.3. `a & b` with b=0 is 0 whatever a does, so re-evaluating
// after any update of a gives the same result: no event, for NBA glitches,
// blocking glitches and single updates alike. The control `@(a)` sees each of
// the four steps (t=2 NBA pair, t=3 blocking pair, t=4 and t=5 single updates),
// once per pass: na=4. iverilog 13 agrees.
TEST_CASE("an operand changes but the expression result does not") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 0, b = 0;
            int n = 0, na = 0;
            always @(a & b) n++;
            always @(a) na++;
            initial begin
                #1 n = 0; na = 0;
                #1 a <= 1; a <= 0;
                #1 a = 1; a = 0;
                #1 a <= 1;
                #1 a <= 0;
                #1 $display("n=%0d na=%0d a=%b b=%b", n, na, a, b);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "n=0 na=4 a=0 b=0\n");
}

// -- 7. Timed and plain NBAs on operands of one expression ---------------------

// LRM 4.6 b), 9.4.5, 15.5.1, 4.4.2.3, 15.5.3. `a | b` starts at 1 (a=1, b=0).
// `a <= #1 0` executes at t=2, so its update is created when the delay expires
// at t=3, in the Active region. The plain `b <= 1` runs after a `#0` (Inactive)
// at t=3, so it is created later. The NBA pass is a: 1|0 -> 0|0 (change), then
// b: 0|1 (change). One wake, n=1. iverilog 13 prints n=0.
TEST_CASE("a delayed NBA precedes a plain NBA on another operand of the same expression") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 1, b = 0;
            int n = 0;
            always @(a | b) n++;
            initial #1 n = 0;
            initial #2 a <= #1 0;
            initial begin #3; #0 b <= 1; end
            initial begin #5 $display("n=%0d a=%b b=%b", n, a, b); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "n=1 a=0 b=1\n");
}

// LRM 4.6 b), 9.4.5, 15.5.1, 4.4.2.3, 15.5.3. `a <= @(posedge c) 0` arms at
// t=2. At t=3, `c = 1` in the Active region makes the event occur, which creates
// a's update. The plain `b <= 1` runs after a `#0` (Inactive), so it is created
// later. The pass is a: 0|0 (change), then b: 0|1 (change). n=1.
// iverilog 13 prints n=2: it commits a's update as soon as c rises, in the
// Active region, so the two updates are separate passes.
TEST_CASE("an event-controlled NBA created in Active precedes a plain NBA executed after #0") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 1, b = 0, c = 0;
            int n = 0;
            always @(a | b) n++;
            initial #1 n = 0;
            initial #2 a <= @(posedge c) 0;
            initial #3 c = 1;
            initial begin #3; #0 b <= 1; end
            initial begin #5 $display("n=%0d a=%b b=%b", n, a, b); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "n=1 a=0 b=1\n");
}

// LRM 4.6 b), 9.4.5, 15.5.1, 4.4.2.3, 15.5.3. Same expression, reversed order.
// The plain `b <= 1` executes at t=3 in the Active region, so its update is
// created first. `c = 1` runs after a `#0` (Inactive), so a's event occurs
// later and its update is created second. Both are performed in the NBA
// region in that order: b: 1|1 (no change), then a: 0|1 (no change). n=0.
// iverilog 13 prints n=2: it commits a's update as soon as c rises, in the
// Inactive region, before the NBA region performs b's, so a: 0|0 (change) and
// then b: 0|1 (change) are two separate passes. The LRM value is kept.
TEST_CASE("a plain NBA precedes an event-controlled NBA created after #0 on another operand") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 1, b = 0, c = 0;
            int n = 0;
            always @(a | b) n++;
            initial #1 n = 0;
            initial #2 a <= @(posedge c) 0;
            initial #3 b <= 1;
            initial begin #3; #0 c = 1; end
            initial begin #5 $display("n=%0d a=%b b=%b", n, a, b); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "n=0 a=0 b=1\n");
}

// -- 8. Intra-assignment `repeat` event control on a selected operand ----------

// LRM 9.4.5 ("a specified number of occurrences of an event"), 4.6 b), 9.4.2,
// 15.5.3. At t=1 `x <= repeat (2) @(posedge v[0]) 7` arms. At t=2 one pass
// takes v[0] 0->1 (1st posedge), 1->0, 0->1 (2nd posedge). The 2nd occurrence
// completes the count, so x becomes 7 at t=2 and changes once. The whole-
// variable form `v <= 1; v <= 0; v <= 1;` does the same. A single glitch
// 0->1->0 is one posedge: x stays 0. Posedges in separate time steps (t=2 and
// t=4) count too: x becomes 7 at t=4. iverilog 13 prints x=0 nx=0 tx=-1 for the
// first two; it agrees on the other two.
TEST_CASE("intra-assignment repeat on a bit select counts posedges within one pass") {
    SUBCASE("bit-select NBAs, two posedges in one pass") {
        constexpr std::string_view src = R"(
            module m;
                logic [7:0] v = 0, x = 0;
                int nx = 0, tx = -1;
                initial #1 x <= repeat (2) @(posedge v[0]) 8'd7;
                initial #2 begin v[0] <= 1; v[0] <= 0; v[0] <= 1; end
                always @(x) begin nx++; tx = $time; end
                initial begin #5 $display("x=%0d nx=%0d tx=%0d v=%0d", x, nx, tx, v); $finish; end
            endmodule)";
        CHECK(run_capture_finish(src) == "x=7 nx=1 tx=2 v=1\n");
    }
    SUBCASE("whole-variable NBAs, two posedges in one pass") {
        constexpr std::string_view src = R"(
            module m;
                logic [7:0] v = 0, x = 0;
                int nx = 0, tx = -1;
                initial #1 x <= repeat (2) @(posedge v[0]) 8'd7;
                initial #2 begin v <= 1; v <= 0; v <= 1; end
                always @(x) begin nx++; tx = $time; end
                initial begin #5 $display("x=%0d nx=%0d tx=%0d v=%0d", x, nx, tx, v); $finish; end
            endmodule)";
        CHECK(run_capture_finish(src) == "x=7 nx=1 tx=2 v=1\n");
    }
    SUBCASE("control: one posedge in the pass, count not reached") {
        constexpr std::string_view src = R"(
            module m;
                logic [7:0] v = 0, x = 0;
                int nx = 0, tx = -1;
                initial #1 x <= repeat (2) @(posedge v[0]) 8'd7;
                initial begin #2 v[0] <= 1; v[0] <= 0; end
                always @(x) begin nx++; tx = $time; end
                initial begin #5 $display("x=%0d nx=%0d tx=%0d v=%0d", x, nx, tx, v); $finish; end
            endmodule)";
        CHECK(run_capture_finish(src) == "x=0 nx=0 tx=-1 v=0\n");
    }
    SUBCASE("control: posedges in separate time steps") {
        constexpr std::string_view src = R"(
            module m;
                logic [7:0] v = 0, x = 0;
                int nx = 0, tx = -1;
                initial #1 x <= repeat (2) @(posedge v[0]) 8'd7;
                initial begin #2 v[0] <= 1; #1 v[0] <= 0; #1 v[0] <= 1; end
                always @(x) begin nx++; tx = $time; end
                initial begin #5 $display("x=%0d nx=%0d tx=%0d v=%0d", x, nx, tx, v); $finish; end
            endmodule)";
        CHECK(run_capture_finish(src) == "x=7 nx=1 tx=4 v=1\n");
    }
}

// -- 9. Two instances, each with its own expression wait -----------------------

// LRM 4.6 b), 9.4, 15.5.3. Two instances of one module, each with `@(a | b)`
// on its own a and b (1 and 0). u1 glitches at t=2 (T=1) and u2 at t=4 (T=3),
// each with `a <= 0; b <= 1;`. Each counts only its own glitch, so at t=3 u2
// has seen nothing and at t=5 each has counted one. iverilog 13 prints u1=0
// u2=0 on both lines.
TEST_CASE("per-instance expression waits count only that instance's glitch") {
    constexpr std::string_view src = R"(
        module g #(parameter int T = 1);
            logic a = 1, b = 0;
            int n = 0;
            always @(a | b) n++;
            initial begin #1 n = 0; #T; a <= 0; b <= 1; end
        endmodule

        module top;
            g #(1) u1();
            g #(3) u2();
            initial begin
                #3 $display("[%0t] u1=%0d u2=%0d", $time, u1.n, u2.n);
                #2 $display("[%0t] u1=%0d u2=%0d", $time, u1.n, u2.n);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[3] u1=1 u2=0\n[5] u1=1 u2=1\n");
}
