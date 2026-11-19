#include <doctest/doctest.h>

#include <string>
#include <string_view>

#include "Lower.h"
#include "Subprocess.h"
#include "ir/Jit.h"

using namespace clotho;

// Several nonblocking assignments (NBAs) to one variable in one time step.
//
// LRM 4.6 b): "NBAs shall be performed in the order the statements were
// executed", and each one is its own update event: 4.5's execute_region updates
// the object and schedules evaluation of every process sensitive to it. So an
// intermediate value is a real value change. A process waiting on an edge or a
// value change of the variable has to be woken by it even when the final value
// equals the starting one. Applying only the last value would be wrong.
//
// Conventions used by every design below:
//  - A waiter is a counter like `always @(posedge a) np++;`. A woken process is
//    no longer waiting until it resumes, so it counts at most once per NBA pass.
//    It counts once if ANY single update in the pass matches (posedge per
//    Table 9-2, any change for `@(a)`).
//  - 4.5 lets woken processes run after all updates of a pass, so nothing here
//    depends on whether a woken process observes an intermediate value.
//  - Starting values come from declaration initializers. Those happen before any
//    procedure starts (10.5), so no waiter sees them. Stimulus starts at t >= 1,
//    after every `always` has armed at time 0, so there is no time-0 race.
//  - Every wait names a whole variable. An edge wait uses the variable's LSB
//    (9.4.2).

namespace {

// JIT-run a design that ends via $finish and return its stdout (as in
// intra_assign_test.cpp). Lowering here as well is what reports a broken source.
std::string run_capture_finish(std::string_view source) {
    const LowerResult r = lower_text(source);
    REQUIRE_MESSAGE(r.ok, r.diagnostic_text());
    REQUIRE(r.module != nullptr);

    return test::run_design_subprocess(source);
}

// A 1-bit `a` declared by `decl`, with posedge, negedge and any-change counters
// armed at time 0. `stimulus` (module items) drives `a` at t >= 1. The report at
// t=10 comes after all of it has settled.
std::string edge_counter_design(std::string_view decl, std::string_view stimulus) {
    std::string s = R"(
        module m;
            )";
    s += decl;
    s += R"(
            int np = 0, nn = 0, nc = 0;
            always @(posedge a) np++;
            always @(negedge a) nn++;
            always @(a) nc++;
            )";
    s += stimulus;
    s += R"(
            initial begin #10 $display("np=%0d nn=%0d nc=%0d a=%b", np, nn, nc, a); $finish; end
        endmodule)";
    return s;
}

} // namespace

// -- Controls: these hold with or without the fix --------------------------

// LRM 4.6 b), 9.4.2 Table 9-2. Two NBAs in different time steps are two NBA
// passes. The first (0->1) is a posedge and the second (1->0) a negedge, and
// each pass wakes the any-change waiter. Two NBAs with the same value: 0->1 is
// a posedge, then 1->1 changes nothing. A single NBA: one posedge. iverilog 13
// agrees.
TEST_CASE("NBA control cases: separate time steps, repeated value, single NBA") {
    SUBCASE("two NBAs in different time steps") {
        CHECK(run_capture_finish(edge_counter_design("logic a = 0;", "initial begin #1 a <= 1; #1 a <= 0; end")) ==
              "np=1 nn=1 nc=2 a=0\n");
    }
    SUBCASE("second NBA repeats the first value") {
        CHECK(run_capture_finish(edge_counter_design("logic a = 0;", "initial begin #1 a <= 1; a <= 1; end")) ==
              "np=1 nn=0 nc=1 a=1\n");
    }
    SUBCASE("single NBA") {
        CHECK(run_capture_finish(edge_counter_design("logic a = 0;", "initial #1 a <= 1;")) == "np=1 nn=0 nc=1 a=1\n");
    }
}

// -- The glitch: intermediate NBA values are events ---------------------------

// LRM 4.6 b), 9.4.2 Table 9-2. `a <= 1; a <= 0;` from 0 makes two updates in
// order: 0->1 (posedge) and 1->0 (negedge). Each counter counts 1, the
// any-change waiter counts 1 (once per pass), and a ends at 0. iverilog 13
// agrees.
TEST_CASE("two NBAs in one begin-end: the intermediate posedge is observed") {
    CHECK(run_capture_finish(edge_counter_design("logic a = 0;", "initial begin #1 a <= 1; a <= 0; end")) ==
          "np=1 nn=1 nc=1 a=0\n");
}

// LRM 4.6 b), 9.4.2. Same as above, but the second NBA sits in the taken branch
// of an `if`. It is still the same process and executes second. iverilog 13
// agrees.
TEST_CASE("two NBAs in one process, second inside a taken if branch") {
    CHECK(run_capture_finish(edge_counter_design("logic a = 0;\n            logic c = 1;",
                                                 "initial begin #1 a <= 1; if (c) a <= 0; else a <= 1; end")) ==
          "np=1 nn=1 nc=1 a=0\n");
}

// LRM 4.6 b), 4.4.2.3, 4.5, 9.4.2. At t=2, P1 executes `a <= 1` in the Active
// region. P2's `#0` parks it in the Inactive region, which is drained before
// the NBA region, so P2's `a <= 0` executes after P1's NBA, deterministically.
// The NBA region then performs 0->1 then 1->0. iverilog 13 agrees.
TEST_CASE("NBAs from two processes in one time step apply in execution order") {
    CHECK(run_capture_finish(edge_counter_design("logic a = 0;",
                                                 "initial #2 a <= 1;\n"
                                                 "            initial begin #2; #0 a <= 0; end")) ==
          "np=1 nn=1 nc=1 a=0\n");
}

// LRM 4.6 b), 9.4.2. A loop stages four NBAs on an 8-bit b starting at 0:
// 0->1->2->3->0. The LSB goes 0->1 (posedge), 1->0, 0->1 (posedge), 1->0. Each
// waiter is woken in the pass and counts once: any change 1, posedge 1,
// negedge 1. b ends at 0. iverilog 13 agrees.
TEST_CASE("NBAs staged in a loop: intermediate values wake value and edge waiters") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] b = 0;
            int nc = 0, np = 0, nn = 0;
            always @(b) nc++;
            always @(posedge b) np++;
            always @(negedge b) nn++;
            initial begin
                #1 for (int i = 1; i <= 3; i++) b <= i;
                b <= 0;
            end
            initial begin #5 $display("nc=%0d np=%0d nn=%0d b=%0d", nc, np, nn, b); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "nc=1 np=1 nn=1 b=0\n");
}

// LRM 4.6 b), 9.4.2 (a non-edge implicit event is any change in value). On a
// 1-bit, an int and a 100-bit variable, each value leaves and returns to its
// start in one pass. The 100-bit change is only in bit 99, past the low 64
// bits. Each waiter counts 1. iverilog 13 agrees.
TEST_CASE("any-change waiters see a value that returns to its start, at several widths") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 0;
            int k = 5;
            logic [99:0] w = 0;
            int na = 0, nk = 0, nw = 0;
            always @(a) na++;
            always @(k) nk++;
            always @(w) nw++;
            initial begin
                #1 a <= 1; a <= 0;
                k <= 7; k <= 5;
                w <= {1'b1, 99'b0}; w <= '0;
            end
            initial begin #5 $display("na=%0d nk=%0d nw=%0d a=%0d k=%0d w=%0h", na, nk, nw, a, k, w); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "na=1 nk=1 nw=1 a=0 k=5 w=0\n");
}

// LRM 4.6 b), 9.4.2 Table 9-2. Three cases:
//  - 0->x is a posedge and x->0 a negedge.
//  - 1->1->1 changes nothing, so there are no events at all.
//  - From the default x (no initializer), x->1 is a posedge and 1->x a negedge.
// iverilog 13 agrees.
TEST_CASE("4-state intermediate NBA values follow Table 9-2") {
    SUBCASE("0 -> x -> 0: posedge then negedge") {
        CHECK(run_capture_finish(edge_counter_design("logic a = 0;", "initial begin #1 a <= 1'bx; a <= 0; end")) ==
              "np=1 nn=1 nc=1 a=0\n");
    }
    SUBCASE("1 -> 1 -> 1: no event at all") {
        CHECK(run_capture_finish(edge_counter_design("logic a = 1;", "initial begin #1 a <= 1; a <= 1; end")) ==
              "np=0 nn=0 nc=0 a=1\n");
    }
    SUBCASE("x -> 1 -> x: posedge then negedge") {
        CHECK(run_capture_finish(edge_counter_design("logic a;", "initial begin #1 a <= 1; a <= 1'bx; end")) ==
              "np=1 nn=1 nc=1 a=x\n");
    }
}

// LRM 4.6 b), 9.4.2 ("an edge shall be detected whenever negedge or posedge is
// detected"). A 0->1->0 pass at t=1 wakes `@(edge a)` once. A single 0->1 NBA
// at t=3 wakes it again. iverilog 13 agrees.
TEST_CASE("edge event control sees an intermediate NBA value") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 0;
            int ne = 0;
            always @(edge a) ne++;
            initial begin #1 a <= 1; a <= 0; #2 a <= 1; end
            initial begin
                #2 $display("[%0t] ne=%0d a=%b", $time, ne, a);
                #3 $display("[%0t] ne=%0d a=%b", $time, ne, a);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[2] ne=1 a=0\n[5] ne=2 a=1\n");
}

// LRM 4.4.2.3, 4.5, 4.6 b), 9.4.2. Timeline at t=1:
//  - The glitch process sets d=5, then clk 0->1. The flop wakes, samples d=5,
//    executes `q <= 5`, and re-arms on posedge clk.
//  - The glitch process's `#0` waits in the Inactive region, so the flop has
//    finished and re-armed before the process resumes. That ordering is forced.
//  - The process resumes: clk=0 (no posedge), d=0, clk=1. The flop wakes again
//    and executes `q <= 0`. d was set before that clk=1, so this is race-free
//    (4.7).
// The NBA region then performs q 0->5->0: `@(q)` counts 1, `@(posedge q)`
// (LSB 0->1) counts 1, the flop body ran twice, and q ends at its old value
// 0. iverilog 13 agrees.
TEST_CASE("a flop clocked twice in one time step exposes its intermediate output") {
    constexpr std::string_view src = R"(
        module m;
            logic clk = 0;
            logic [7:0] d = 0, q = 0;
            int nf = 0, nq = 0, npq = 0;
            always @(posedge clk) begin q <= d; nf++; end
            always @(q) nq++;
            always @(posedge q) npq++;
            initial begin
                #1 d = 5; clk = 1;
                #0 clk = 0; d = 0; clk = 1;
            end
            initial begin #5 $display("nf=%0d nq=%0d npq=%0d q=%0d", nf, nq, npq, q); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "nf=2 nq=1 npq=1 q=0\n");
}

// LRM 4.6 b), 9.4.2. A bit-select or part-select NBA is an update of the whole
// variable, so `@(v)` sees every change and `@(posedge v)` sees the LSB of v.
// The cases:
//  - v[0] 0->1->0: v changes (nc+1) and its LSB has a posedge (np+1).
//  - v[3:2] 00->11->00: v changes (nc+1), LSB untouched (np+0).
//  - The same writes split across two processes, where the `#0` orders the
//    second NBA after the first (as in the two-process case).
//  - Overlapping slices from an `if` and a `case` in one process:
//    v[1:0] <= 01, then v[0] <= 0.
//  - Different slices of one variable, each written by both processes:
//    v[0] <= 1 and v[3:2] <= 11, then v[0] <= 0 and v[3:2] <= 00. That is
//    0 -> 1 -> 13 -> 12 -> 0: one pass, one wake of each waiter.
// v is 0 after every pass. iverilog 13 agrees.
TEST_CASE("bit- and part-select NBAs: intermediate values of the whole variable are events") {
    SUBCASE("one process") {
        constexpr std::string_view src = R"(
            module m;
                logic [7:0] v = 0;
                int nc = 0, np = 0;
                always @(v) nc++;
                always @(posedge v) np++;
                initial begin
                    #1 v[0] <= 1; v[0] <= 0;
                    #1 $display("[%0t] nc=%0d np=%0d v=%0d", $time, nc, np, v);
                    #1 v[3:2] <= 2'b11; v[3:2] <= 2'b00;
                    #1 $display("[%0t] nc=%0d np=%0d v=%0d", $time, nc, np, v);
                    $finish;
                end
            endmodule)";
        CHECK(run_capture_finish(src) == "[2] nc=1 np=1 v=0\n[4] nc=2 np=1 v=0\n");
    }
    SUBCASE("two processes, then two branches") {
        constexpr std::string_view src = R"(
            module m;
                logic [7:0] v = 0;
                logic c = 1;
                int nc = 0, np = 0;
                always @(v) nc++;
                always @(posedge v) np++;
                initial begin #1 v[0] <= 1; #2 v[3:2] <= 2'b11; end
                initial begin #1; #0 v[0] <= 0; #2; #0 v[3:2] <= 2'b00; end
                initial begin
                    #5 if (c) v[1:0] <= 2'b01; else v[1:0] <= 2'b10;
                    case (c)
                        1'b1: v[0] <= 1'b0;
                        default: v[0] <= 1'b1;
                    endcase
                end
                initial begin
                    #2 $display("[%0t] nc=%0d np=%0d v=%0d", $time, nc, np, v);
                    #2 $display("[%0t] nc=%0d np=%0d v=%0d", $time, nc, np, v);
                    #2 $display("[%0t] nc=%0d np=%0d v=%0d", $time, nc, np, v);
                    $finish;
                end
            endmodule)";
        CHECK(run_capture_finish(src) == "[2] nc=1 np=1 v=0\n[4] nc=2 np=1 v=0\n[6] nc=3 np=2 v=0\n");
    }
    SUBCASE("different slices, two processes") {
        constexpr std::string_view src = R"(
            module m;
                logic [7:0] v = 0;
                int nc = 0, np = 0;
                always @(v) nc++;
                always @(posedge v) np++;
                initial begin #1 v[0] <= 1; v[3:2] <= 2'b11; end
                initial begin #1; #0 v[0] <= 0; v[3:2] <= 2'b00; end
                initial begin #2 $display("nc=%0d np=%0d v=%0d", nc, np, v); $finish; end
            endmodule)";
        CHECK(run_capture_finish(src) == "nc=1 np=1 v=0\n");
    }
}

// LRM 4.6 b), 9.4.2, 10.4.2 (the lvalue index is evaluated when the NBA
// executes). With i=3, `v[i +: 2]` writes bits 4:3: 0 -> 0x18 -> 0, so v
// changes (nc 1) and the LSB is untouched (np 0). Then i=0 makes it write bits
// 1:0: 0->3->0, LSB posedge, so nc 2 and np 1. iverilog 13 agrees.
TEST_CASE("dynamic indexed part-select NBAs: intermediate value is an event") {
    constexpr std::string_view src = R"(
        module m;
            logic [7:0] v = 0;
            int i = 3;
            int nc = 0, np = 0;
            always @(v) nc++;
            always @(posedge v) np++;
            initial begin
                #1 v[i +: 2] <= 2'b11; v[i +: 2] <= 2'b00;
                #1 $display("[%0t] nc=%0d np=%0d v=%0d", $time, nc, np, v);
                i = 0;
                #1 v[i +: 2] <= 2'b11; v[i +: 2] <= 2'b00;
                #1 $display("[%0t] nc=%0d np=%0d v=%0d", $time, nc, np, v);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[2] nc=1 np=0 v=0\n[4] nc=2 np=1 v=0\n");
}

// LRM 9.4.5, 10.4.2, 4.6 b). `a <= #1 1; a <= #1 0;` at t=1 schedules both
// updates for the NBA region of t=2, still in execution order. So at t=2 a goes
// 0->1->0: one posedge (counted at t=2), one negedge, and a ends at 0. iverilog
// 13 agrees.
TEST_CASE("intra-assignment-delayed NBAs landing together keep their intermediate edge") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 0;
            int np = 0, nn = 0, tp = -1;
            always @(posedge a) begin np++; tp = $time; end
            always @(negedge a) nn++;
            initial #1 begin a <= #1 1; a <= #1 0; end
            initial begin #5 $display("np=%0d nn=%0d tp=%0d a=%b", np, nn, tp, a); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "np=1 nn=1 tp=2 a=0\n");
}

// LRM 9.4.5 ("a specified number of occurrences of an event"), 4.6 b), 4.5,
// 10.4.2. At t=1, `x <= repeat(2) @(posedge a) 8'd7` samples 7 and arms. At t=2
// a single NBA pass performs a 0->1 (1st posedge), 1->0, 0->1 (2nd posedge).
// The 2nd occurrence completes the count, so x's update is scheduled as an NBA
// update event of t=2. x becomes 7 at t=2 and changes once. Counting only the
// net 0->1 of the pass would leave x at 0 until a later posedge. iverilog 13
// agrees.
TEST_CASE("intra-assignment repeat event counts two posedges within one NBA pass") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 0;
            logic [7:0] x = 0;
            int nx = 0, tx = -1;
            initial #1 x <= repeat(2) @(posedge a) 8'd7;
            initial #2 begin a <= 1; a <= 0; a <= 1; end
            always @(x) begin nx++; tx = $time; end
            initial begin #5 $display("x=%0d nx=%0d tx=%0d a=%b", x, nx, tx, a); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "x=7 nx=1 tx=2 a=1\n");
}

// LRM 4.5, 9.4.5, 10.4.2. The update of x is created when the intra-assignment
// control matures, during a's NBA updates. It goes to the NBA region, which is
// taken only once Active is empty. So `always @(posedge a) xs = x` (woken in a's
// pass) runs first and reads x=0. iverilog 13 prints xs=7 (it applies x's update
// before the woken sampler runs). The LRM value is kept.
//
// TODO: Clotho commits the matured update in the region that matured it, as
// iverilog does (docs/TODO.md). Expected to fail until that is fixed.
TEST_CASE("an update matured by an NBA's event lands in a later NBA pass" * doctest::should_fail()) {
    constexpr std::string_view src = R"(
        module m;
            logic a = 0;
            logic [7:0] x = 0, xs = 8'hff;
            initial #1 x <= repeat(2) @(posedge a) 8'd7;
            initial #2 begin a <= 1; a <= 0; a <= 1; end
            always @(posedge a) xs = x;
            initial begin #5 $display("x=%0d xs=%0d", x, xs); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "x=7 xs=0\n");
}

// LRM 15.5.1 (`->> [ delay_or_event_control ] hierarchical_event_identifier`),
// 4.6 b), 9.4.2. Armed at t=1. At t=2 a goes 0->1->0 in one pass. The 0->1
// update is the posedge, which "creates a nonblocking assign update event"
// that triggers e in the NBA region of t=2. So `@(e)` counts 1 at t=2, even
// though a's net change over the pass is nothing. iverilog 13 cannot compile
// `->>` with an event control.
TEST_CASE("nonblocking event trigger waits on an intermediate NBA posedge") {
    constexpr std::string_view src = R"(
        module m;
            logic a = 0;
            event e;
            int ne = 0, te = -1;
            always @(e) begin ne++; te = $time; end
            initial #1 ->> @(posedge a) e;
            initial #2 begin a <= 1; a <= 0; end
            initial begin #5 $display("ne=%0d te=%0d a=%b", ne, te, a); $finish; end
        endmodule)";
    CHECK(run_capture_finish(src) == "ne=1 te=2 a=0\n");
}

// LRM 4.6 b), 9.4.2. Two instances of one module, each glitching its own `a`
// (u1 at t=1, u2 at t=3). Each counts only its own posedge and negedge, so at
// t=2 u2 has seen nothing yet. iverilog 13 agrees.
TEST_CASE("per-instance NBA glitches are counted only by that instance") {
    constexpr std::string_view src = R"(
        module g #(parameter int T = 1);
            logic a = 0;
            int np = 0, nn = 0;
            always @(posedge a) np++;
            always @(negedge a) nn++;
            initial #T begin a <= 1; a <= 0; end
        endmodule

        module top;
            g #(1) u1();
            g #(3) u2();
            initial begin
                #2 $display("[%0t] u1=%0d/%0d u2=%0d/%0d", $time, u1.np, u1.nn, u2.np, u2.nn);
                #2 $display("[%0t] u1=%0d/%0d u2=%0d/%0d", $time, u1.np, u1.nn, u2.np, u2.nn);
                $finish;
            end
        endmodule)";
    CHECK(run_capture_finish(src) == "[2] u1=1/1 u2=0/0\n[4] u1=1/1 u2=1/1\n");
}

// LRM 4.4.2.8, 24.3, 4.6 b), 9.4.2. In program code the NBAs go to the Re-NBA
// region, still one update event each, in execution order. The program's
// waiters (Reactive region) see 0->1 (posedge) and 1->0 (negedge), and any
// change once. iverilog 13 agrees.
TEST_CASE("program-block NBAs (Re-NBA region) expose their intermediate value") {
    constexpr std::string_view src = R"(
        module t;
            p pi();
        endmodule

        program p;
            logic a = 0;
            int np = 0, nn = 0, nc = 0;
            initial forever @(posedge a) np++;
            initial forever @(negedge a) nn++;
            initial forever @(a) nc++;
            initial begin
                #1 a <= 1; a <= 0;
                #2 $display("np=%0d nn=%0d nc=%0d a=%b", np, nn, nc, a);
                $finish;
            end
        endprogram)";
    CHECK(run_capture_finish(src) == "np=1 nn=1 nc=1 a=0\n");
}

// -- Plain and timed NBAs to one variable in one NBA region ------------------
//
// The NBA region performs updates in the order they were created (4.6 b), and
// its explanation: events "entered in the event region in execution order" and
// "taken from the NBA region and performed in execution order as well"). A
// plain NBA creates its update when it executes (4.4.2.4). A timed one delays
// only the assignment (9.4.5): its update exists once the delay expires or the
// event occurs, as 15.5.1 spells out for `->>` ("creates a nonblocking assign
// update event in the time in which the delay control expires or the event
// control occurs").

// LRM 4.6 b), 4.4.2.3, 4.4.2.4, 9.4.5, 9.4.2. `a <= #1 1` executes at t=1, and
// its delay expires at t=2, in the Active region. The plain `a <= 0` runs after
// a `#0`, so in the Inactive region, after every Active event of t=2, including
// that expiry. So the timed update is created first under either reading of
// "created" (delay expired, or statement executed at t=1). The pass is 0->1
// (posedge) then 1->0 (negedge), any change once, and a ends where it started.
// A plain `a <= 0` straight from the Active region of t=2 is not tested: it
// would race the delay's expiry (4.7). iverilog 13 agrees.
TEST_CASE("a delayed NBA released at a time step precedes a plain NBA executed after it") {
    CHECK(run_capture_finish(edge_counter_design("logic a = 0;",
                                                 "initial #1 a <= #1 1;\n"
                                                 "            initial begin #2; #0 a <= 0; end")) ==
          "np=1 nn=1 nc=1 a=0\n");
}

// LRM 4.6 b), 4.4.2.3, 4.4.2.4, 9.4.5, 9.4.2. `a <= @(posedge b) 0` executes at
// t=1. Its time is unknown until b rises, so its update cannot be in any NBA
// region before then. At t=2 the plain `a <= 1` executes in the Active region.
// b rises after a `#0`, in the Inactive region, which is drained before NBA. So
// the event-controlled update is created second, and the pass is 0->1 (posedge)
// then 1->0 (negedge), any change once, a=0.
//
// iverilog 13 prints np=1 nn=0 nc=1 a=1: it commits the matured update right
// away when b rises (a is already 0 in the Inactive region), not in the NBA
// region, so only the plain 0->1 is an NBA update. The LRM value is kept. The
// opposite order would also follow from reading 4.6 b) literally as "order the
// statements executed" (t=1 before t=2). That reading cannot place an
// event-controlled update in a region before its event, so it is not used here.
TEST_CASE("a plain NBA precedes an event-controlled NBA matured later in the step") {
    CHECK(run_capture_finish(edge_counter_design("logic a = 0;\n            logic b = 0;",
                                                 "initial #1 a <= @(posedge b) 0;\n"
                                                 "            initial #2 a <= 1;\n"
                                                 "            initial begin #2; #0 b = 1; end")) ==
          "np=1 nn=1 nc=1 a=0\n");
}

// LRM 4.6 a) and b), 4.4.2.3, 4.4.2.4, 9.4.5, 9.4.2. In one begin-end at t=1,
// the plain `a <= 1` creates its update when it executes (Active). The next
// statement `a <= #0 0` executes after it (4.6 a), and its update cannot be
// created before that, whether the zero delay matures at once or via an
// Inactive hop (4.4.2.3). So in both readings the pass is 0->1 (posedge) then
// 1->0 (negedge): any change once, a=0. The reverse order would leave a=1.
// The mirrored `a <= #0 1; a <= 0;` is NOT tested: it is 1 then 0 if the #0
// update is created at once and 0 then 1 if it goes through Inactive, and the
// LRM does not say which. iverilog 13 prints np=1 nn=1 nc=1 a=0 for both.
TEST_CASE("a plain NBA followed by a #0 NBA applies in execution order") {
    CHECK(run_capture_finish(edge_counter_design("logic a = 0;", "initial #1 begin a <= 1; a <= #0 0; end")) ==
          "np=1 nn=1 nc=1 a=0\n");
}

// LRM 4.6 b), 4.4.2.3, 4.4.2.4, 9.4.5, 9.4.2. a starts at 1. `a <= @(posedge b)
// 0` arms at t=1. At t=2, b rises in the Active region, which creates the 1->0
// update. A plain `a <= 1` executes after a `#0` (Inactive), so it is created
// later. Both are in one NBA pass: 1->0 (negedge) then 0->1 (posedge), any
// change once, a=1. The net change over the pass is nothing, so every count
// comes from the intermediate value. Both readings of 4.6 b) give this order.
//
// iverilog 13 prints np=1 nn=1 nc=2 a=1: it commits the matured 1->0 in the
// Active region, so it and the plain 0->1 wake `@(a)` in separate passes. The
// LRM value is kept.
TEST_CASE("an event-controlled NBA's intermediate value is an event when the step ends at the start value") {
    CHECK(run_capture_finish(edge_counter_design("logic a = 1;\n            logic b = 0;",
                                                 "initial #1 a <= @(posedge b) 0;\n"
                                                 "            initial #2 b = 1;\n"
                                                 "            initial begin #2; #0 a <= 1; end")) ==
          "np=1 nn=1 nc=1 a=1\n");
}
